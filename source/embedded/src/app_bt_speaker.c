/**
 * @file app_bt_speaker.c
 * @brief Classic BT GAP discovery + A2DP Source + software SBC encoder for
 *        routing chatbot 16 kHz mono PCM audio to Bluetooth speakers (littleFUN, etc.).
 */

#include "app_bt_speaker.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "tal_api.h"
#include "tal_kv.h"
#include "tdl_audio_manage.h"

#include "components/bluetooth/bk_dm_bluetooth.h"
#include "components/bluetooth/bk_dm_bluetooth_types.h"
#include "components/bluetooth/bk_dm_bt_types.h"
#include "components/bluetooth/bk_dm_bt.h"
#include "components/bluetooth/bk_dm_gap_bt_types.h"
#include "components/bluetooth/bk_dm_gap_bt.h"
#include "components/bluetooth/bk_dm_a2dp_types.h"
#include "components/bluetooth/bk_dm_a2dp.h"
#include "modules/sbc_encoder.h"

/* Exported by Ethermind HCI layer in libbluetooth_host_dm_dual_ap.a */
extern uint16_t BT_hci_write_inquiry_mode(uint8_t inquiry_mode);
/* Restores Ethermind HCI RX callback after Tuya NimBLE BLE netcfg took over HCI. */
extern int hal_hci_driver_open(void);

/* Direct A2DP Source SBC media write API in libbluetooth_host_dm_dual_ap.a
 * (bk_bt_a2dp_source_write is a stub returning BK_ERR_BT_CMD_NOT_SUPPORT). */
extern uint16_t appl_a2dp_media_write_with_sbc_frame_head(uint8_t frame_count,
                                                          uint8_t *data,
                                                          uint16_t len);

#define SPK_BONDS_KV_KEY        "bt_spk_v1"
#define SPK_BONDS_MAGIC         0x53504B31u /* "SPK1" */
#define SPK_INQ_LEN_UNITS       6           /* ~7.7s */
#define SPK_CONNECT_TIMEOUT_MS  20000

/* 64 KB PCM ring buffer (~2.0s of 16 kHz 16-bit mono PCM) */
#define SPK_PCM_RING_SIZE       (64 * 1024)
#define SPK_PCM_HIGH_WATER      (16 * 1024) /* ~512ms backpressure threshold to absorb Wi-Fi/BT jitter */
#define SPK_PCM_PREBUF_BYTES    (3200)      /* ~100ms pre-buffer before starting burst */
#define SPK_PCM_PACKET_BYTES    (560)       /* ~17.5ms of 16kHz mono PCM per 6-frame SBC packet */
#define SPK_MIN_FREE_HEAP_BYTES (4 * 1024)  /* Emergency floor: pause A2DP TX only if internal SRAM < 4 KB to prevent HCI IPC malloc failure */
#define SPK_INPUT_RATE          16000u
#define SPK_MAX_SBC_FRAMES_PKT  6
#define SPK_PKT_BUF_SIZE        768

typedef struct {
    uint8_t bda[6];
    uint8_t has_key;
    uint8_t reserved;
    uint8_t link_key[16];
    char    name[APP_BT_SPK_NAME_LEN + 1];
} SPK_BOND_REC_T;

typedef struct {
    uint32_t       magic;
    uint8_t        count;
    uint8_t        reserved[3];
    SPK_BOND_REC_T entries[APP_BT_SPK_MAX_BONDS];
} SPK_BONDS_STORE_T;

typedef struct {
    uint8_t  bda[6];
    char     name[APP_BT_SPK_NAME_LEN + 1];
    uint32_t last_seen_ms;
    BOOL_T   name_requested;
} SPK_SCAN_ENTRY_T;

static MUTEX_HANDLE       s_lock = NULL;
static MUTEX_HANDLE       s_pcm_lock = NULL;
static THREAD_HANDLE      s_worker = NULL;
static THREAD_HANDLE      s_audio_thrd = NULL;

static SPK_SCAN_ENTRY_T   s_devs[APP_BT_SPK_MAX_DEVICES];
static uint16_t           s_dev_count = 0;
static SPK_BONDS_STORE_T  s_bonds;

static APP_BT_SPK_STATE_E s_state = APP_BT_SPK_STATE_IDLE;
static uint8_t            s_peer_bda[6];
static char               s_peer_name[APP_BT_SPK_NAME_LEN + 1];
static uint32_t           s_state_ts_ms = 0;

static BOOL_T             s_bt_stack_started = FALSE;
static BOOL_T             s_a2dp_inited = FALSE;
static BOOL_T             s_streaming = FALSE;
static BOOL_T             s_scan_wanted = FALSE;
static BOOL_T             s_discovering = FALSE;
static uint32_t           s_inq_start_ms = 0;
static uint32_t           s_inq_stop_ms = 0;
static uint32_t           s_last_name_req_ms = 0;

static BOOL_T             s_pending_connect = FALSE;
static BOOL_T             s_pending_reconnect = FALSE;
static volatile BOOL_T    s_low_heap_paused = FALSE;
static BOOL_T             s_pending_save_bonds = FALSE;
static uint8_t            s_pin_attempt = 0;

/* Boot auto-reconnect state for previously paired speakers */
static BOOL_T             s_autoconn_done = FALSE;
static BOOL_T             s_autoconn_pending = FALSE;
static uint32_t           s_autoconn_trigger_ms = 0;
static BOOL_T             s_autoconn_scanning = FALSE;
static BOOL_T             s_autoconn_connecting = FALSE;
static uint8_t            s_autoconn_retries = 0;

/* Negotiated A2DP SBC parameters (allocated in PSRAM to save internal SRAM) */
static SbcEncoderContext *s_sbc_ctx = NULL;
static BOOL_T             s_sbc_ready = FALSE;
static uint32_t           s_sbc_rate = 44100;
static uint8_t            s_sbc_channels = 2;
static uint16_t           s_a2dp_mtu = 672;
static uint8_t            s_volume = 80;

/* Ring buffer for incoming 16kHz 16-bit mono PCM */
static uint8_t           *s_pcm_ring = NULL;
static uint32_t           s_pcm_head = 0;
static uint32_t           s_pcm_tail = 0;
static uint32_t           s_pcm_count = 0;
static uint32_t           s_last_pcm_ms = 0;

static void __fmt_addr(const uint8_t bda[6], char *buf, size_t len)
{
    snprintf(buf, len, "%02X:%02X:%02X:%02X:%02X:%02X",
             bda[5], bda[4], bda[3], bda[2], bda[1], bda[0]);
}

static void __copy_utf8(char *dst, size_t dst_size, const uint8_t *src, size_t src_len)
{
    if (dst == NULL || dst_size == 0 || src == NULL || src_len == 0) {
        return;
    }
    size_t n = (src_len < dst_size - 1) ? src_len : (dst_size - 1);
    size_t out = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t c = src[i];
        if (c == 0) {
            break;
        }
        if (c < 0x20 || c == 0x7F) {
            continue;
        }
        dst[out++] = (char)c;
    }
    dst[out] = '\0';
}

static void __extract_eir_name(const uint8_t *eir, int eir_len, char *out, size_t out_size)
{
    int idx = 0;
    while (idx < eir_len) {
        uint8_t flen = eir[idx];
        if (flen == 0 || idx + 1 + flen > eir_len) {
            break;
        }
        uint8_t type = eir[idx + 1];
        if (type == BK_BT_EIR_TYPE_CMPL_LOCAL_NAME || type == BK_BT_EIR_TYPE_SHORT_LOCAL_NAME) {
            __copy_utf8(out, out_size, &eir[idx + 2], (size_t)(flen - 1));
            if (type == BK_BT_EIR_TYPE_CMPL_LOCAL_NAME && out[0] != '\0') {
                return;
            }
        }
        idx += 1 + flen;
    }
}

static int __find_bond_locked(const uint8_t bda[6])
{
    for (uint8_t i = 0; i < s_bonds.count && i < APP_BT_SPK_MAX_BONDS; i++) {
        if (memcmp(s_bonds.entries[i].bda, bda, 6) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static void __upsert_bond_locked(const uint8_t bda[6], const char *name, const uint8_t *link_key)
{
    int idx = __find_bond_locked(bda);
    SPK_BOND_REC_T rec;
    if (idx >= 0) {
        rec = s_bonds.entries[idx];
        if (idx > 0) {
            memmove(&s_bonds.entries[1], &s_bonds.entries[0],
                    sizeof(SPK_BOND_REC_T) * (size_t)idx);
            s_bonds.entries[0] = rec;
        }
        idx = 0;
    } else {
        uint8_t keep = (s_bonds.count < APP_BT_SPK_MAX_BONDS)
                           ? s_bonds.count
                           : (APP_BT_SPK_MAX_BONDS - 1);
        if (keep > 0) {
            memmove(&s_bonds.entries[1], &s_bonds.entries[0],
                    sizeof(SPK_BOND_REC_T) * (size_t)keep);
        }
        if (s_bonds.count < APP_BT_SPK_MAX_BONDS) {
            s_bonds.count++;
        }
        idx = 0;
        memset(&s_bonds.entries[0], 0, sizeof(SPK_BOND_REC_T));
        memcpy(s_bonds.entries[0].bda, bda, 6);
    }
    if (name != NULL && name[0] != '\0') {
        snprintf(s_bonds.entries[idx].name, sizeof(s_bonds.entries[idx].name), "%s", name);
    }
    if (link_key != NULL) {
        memcpy(s_bonds.entries[idx].link_key, link_key, 16);
        s_bonds.entries[idx].has_key = 1;
    }
    s_pending_save_bonds = TRUE;
}

static void __load_bonds(void)
{
    memset(&s_bonds, 0, sizeof(s_bonds));
    s_bonds.magic = SPK_BONDS_MAGIC;

    uint8_t *buf = NULL;
    size_t len = 0;
    if (tal_kv_get(SPK_BONDS_KV_KEY, &buf, &len) == OPRT_OK && buf != NULL) {
        if (len == sizeof(SPK_BONDS_STORE_T)) {
            SPK_BONDS_STORE_T *st = (SPK_BONDS_STORE_T *)buf;
            if (st->magic == SPK_BONDS_MAGIC && st->count <= APP_BT_SPK_MAX_BONDS) {
                memcpy(&s_bonds, st, sizeof(s_bonds));
                PR_NOTICE("[bt_spk] loaded %u saved speaker(s)", (unsigned)s_bonds.count);
            }
        }
        tal_kv_free(buf);
    }
}

static void __save_bonds_now(void)
{
    SPK_BONDS_STORE_T copy;
    tal_mutex_lock(s_lock);
    copy = s_bonds;
    s_pending_save_bonds = FALSE;
    tal_mutex_unlock(s_lock);

    tal_kv_set(SPK_BONDS_KV_KEY, (const uint8_t *)&copy, sizeof(copy));
}

static int __find_or_alloc_dev_locked(const uint8_t bda[6])
{
    for (uint16_t i = 0; i < s_dev_count; i++) {
        if (memcmp(s_devs[i].bda, bda, 6) == 0) {
            return (int)i;
        }
    }
    if (s_dev_count < APP_BT_SPK_MAX_DEVICES) {
        int idx = (int)s_dev_count++;
        memset(&s_devs[idx], 0, sizeof(SPK_SCAN_ENTRY_T));
        memcpy(s_devs[idx].bda, bda, 6);
        int bidx = __find_bond_locked(bda);
        if (bidx >= 0 && s_bonds.entries[bidx].name[0] != '\0') {
            snprintf(s_devs[idx].name, sizeof(s_devs[idx].name), "%s", s_bonds.entries[bidx].name);
        }
        return idx;
    }
    return -1;
}

static void __pcm_flush(void)
{
    if (s_pcm_lock == NULL) {
        return;
    }
    tal_mutex_lock(s_pcm_lock);
    s_pcm_head = 0;
    s_pcm_tail = 0;
    s_pcm_count = 0;
    tal_mutex_unlock(s_pcm_lock);
}

static void __sbc_configure(const bk_a2dp_mcc_t *mcc, uint16_t mtu)
{
    uint32_t rate = mcc->cie.sbc_codec.sample_rate;
    uint8_t ch_mode_in = mcc->cie.sbc_codec.channel_mode;
    uint8_t channels = (ch_mode_in == 8) ? 1 : 2;
    uint8_t ch_mode = 3; /* Joint Stereo default */
    uint8_t alloc_mode = (mcc->cie.sbc_codec.alloc_mode == 2) ? 1 : 0;
    uint8_t block_mode = 3;
    uint8_t rate_idx = 2;
    uint8_t subband = (mcc->cie.sbc_codec.subbands == 4) ? 0 : 1;
    uint8_t bitpool = mcc->cie.sbc_codec.bit_pool;

    if (rate != 16000 && rate != 32000 && rate != 44100 && rate != 48000) {
        rate = 44100;
    }
    if (bitpool < 2 || bitpool > 53) {
        bitpool = 35;
    }

    switch (ch_mode_in) {
    case 8:  ch_mode = 0; channels = 1; break; /* MONO */
    case 4:  ch_mode = 1; channels = 2; break; /* DUAL */
    case 2:  ch_mode = 2; channels = 2; break; /* STEREO */
    default: ch_mode = 3; channels = 2; break; /* JOINT STEREO */
    }

    switch (mcc->cie.sbc_codec.block_len) {
    case 4:  block_mode = 0; break;
    case 8:  block_mode = 1; break;
    case 12: block_mode = 2; break;
    default: block_mode = 3; break;
    }

    switch (rate) {
    case 16000: rate_idx = 0; break;
    case 32000: rate_idx = 1; break;
    case 48000: rate_idx = 3; break;
    default:    rate_idx = 2; break;
    }

    tal_mutex_lock(s_pcm_lock);
    if (s_sbc_ctx == NULL) {
        tal_mutex_unlock(s_pcm_lock);
        return;
    }
    memset(s_sbc_ctx, 0, sizeof(*s_sbc_ctx));
    sbc_encoder_init(s_sbc_ctx, (int32_t)rate, (int32_t)channels);
    sbc_encoder_ctrl(s_sbc_ctx, SBC_ENCODER_CTRL_CMD_SET_ALLOCATION_METHOD, alloc_mode);
    sbc_encoder_ctrl(s_sbc_ctx, SBC_ENCODER_CTRL_CMD_SET_BITPOOL, bitpool);
    sbc_encoder_ctrl(s_sbc_ctx, SBC_ENCODER_CTRL_CMD_SET_BLOCK_MODE, block_mode);
    sbc_encoder_ctrl(s_sbc_ctx, SBC_ENCODER_CTRL_CMD_SET_CHANNEL_MODE, ch_mode);
    sbc_encoder_ctrl(s_sbc_ctx, SBC_ENCODER_CTRL_CMD_SET_SAMPLE_RATE_INDEX, rate_idx);
    sbc_encoder_ctrl(s_sbc_ctx, SBC_ENCODER_CTRL_CMD_SET_SUBBAND_MODE, subband);

    s_sbc_rate = rate;
    s_sbc_channels = channels;
    s_a2dp_mtu = (mtu >= 128 && mtu <= SPK_PKT_BUF_SIZE) ? mtu : 672;
    s_sbc_ready = TRUE;
    long pcm_len = (long)s_sbc_ctx->pcm_length;
    tal_mutex_unlock(s_pcm_lock);

    PR_NOTICE("[bt_spk] SBC ready: rate=%lu ch=%u bitpool=%u pcm_len=%ld mtu=%u",
              (unsigned long)rate, (unsigned)channels, (unsigned)bitpool,
              pcm_len, (unsigned)s_a2dp_mtu);
}

static void __a2dp_cb(bk_a2dp_cb_event_t event, bk_a2dp_cb_param_t *param)
{
    if (param == NULL) {
        return;
    }

    switch (event) {
    case BK_A2DP_PROF_STATE_EVT:
        PR_NOTICE("[bt_spk] A2DP prof evt action=%u role=%u stat=%u",
                  (unsigned)param->a2dp_prof_stat.action,
                  (unsigned)param->a2dp_prof_stat.role,
                  (unsigned)param->a2dp_prof_stat.status);
        if (param->a2dp_prof_stat.action == 0 && param->a2dp_prof_stat.status == 0) {
            s_a2dp_inited = TRUE;
        }
        break;

    case BK_A2DP_AUDIO_SOURCE_CFG_EVT:
        __sbc_configure(&param->audio_source_cfg.mcc, param->audio_source_cfg.mtu);
        break;

    case BK_A2DP_CONNECTION_STATE_EVT: {
        char addr_str[20];
        __fmt_addr(param->conn_state.remote_bda, addr_str, sizeof(addr_str));
        PR_NOTICE("[bt_spk] A2DP conn state=%d peer=%s",
                  (int)param->conn_state.state, addr_str);

        if (param->conn_state.state == BK_A2DP_CONNECTION_STATE_CONNECTED) {
            BOOL_T cancel_inq = FALSE;
            tal_mutex_lock(s_lock);
            memcpy(s_peer_bda, param->conn_state.remote_bda, 6);
            s_state = APP_BT_SPK_STATE_CONNECTED;
            s_state_ts_ms = (uint32_t)tal_system_get_millisecond();
            s_scan_wanted = FALSE;
            s_autoconn_pending = FALSE;
            s_autoconn_scanning = FALSE;
            s_autoconn_connecting = FALSE;
            cancel_inq = s_discovering;
            __upsert_bond_locked(s_peer_bda, s_peer_name, NULL);
            tal_mutex_unlock(s_lock);

            if (cancel_inq) {
                bk_bt_gap_cancel_discovery();
            }
            __pcm_flush();
            /* Prevent Ethermind from dropping ACL into Sniff Mode after 5s idle,
             * which otherwise jams AVDTP L2CAP TX buffers on the next utterance.
             * Must pass non-zero sniff intervals even when sec=0 (disable). */
            bk_bt_gap_sniff_config sniff_cfg = {
                .sniff_max_interval = 800,
                .sniff_min_interval = 400,
                .sniff_attempt      = 4,
                .sniff_timeout      = 1,
            };
            bk_bt_gap_set_auto_sniff_policy(param->conn_state.remote_bda, 0, &sniff_cfg);
            bk_a2dp_media_ctrl(BK_A2DP_MEDIA_CTRL_START);
        } else if (param->conn_state.state == BK_A2DP_CONNECTION_STATE_DISCONNECTED) {
            tal_mutex_lock(s_lock);
            s_streaming = FALSE;
            if (!s_pending_connect) {
                if (s_state == APP_BT_SPK_STATE_CONNECTING) {
                    if (s_autoconn_connecting) {
                        s_autoconn_connecting = FALSE;
                        s_state = APP_BT_SPK_STATE_IDLE;
                        PR_NOTICE("[bt_spk] auto-reconnect: speaker unreachable, using onboard speaker");
                    } else {
                        s_state = APP_BT_SPK_STATE_FAILED;
                    }
                } else {
                    s_state = APP_BT_SPK_STATE_IDLE;
                }
                s_state_ts_ms = (uint32_t)tal_system_get_millisecond();
            }
            tal_mutex_unlock(s_lock);
            __pcm_flush();
        }
        break;
    }

    case BK_A2DP_AUDIO_STATE_EVT:
        PR_NOTICE("[bt_spk] A2DP audio state=%d", (int)param->audio_state.state);
        tal_mutex_lock(s_lock);
        s_streaming = (param->audio_state.state == BK_A2DP_AUDIO_STATE_STARTED) ? TRUE : FALSE;
        tal_mutex_unlock(s_lock);
        break;

    case BK_A2DP_MEDIA_CTRL_ACK_EVT:
        PR_NOTICE("[bt_spk] A2DP media ctrl cmd=%d ack=%d",
                  (int)param->media_ctrl_stat.cmd, (int)param->media_ctrl_stat.status);
        if (param->media_ctrl_stat.cmd == BK_A2DP_MEDIA_CTRL_START &&
            param->media_ctrl_stat.status == BK_A2DP_MEDIA_CTRL_ACK_SUCCESS) {
            tal_mutex_lock(s_lock);
            s_streaming = TRUE;
            tal_mutex_unlock(s_lock);
        }
        break;

    default:
        break;
    }
}

static void __bt_gap_cb(bk_gap_bt_cb_event_t event, bk_bt_gap_cb_param_t *param)
{
    if (param == NULL) {
        return;
    }

    switch (event) {
    case BK_BT_GAP_DISC_STATE_CHANGED_EVT:
        tal_mutex_lock(s_lock);
        if (param->disc_st_chg.state == BK_BT_GAP_DISCOVERY_STARTED) {
            s_discovering = TRUE;
        } else {
            s_discovering = FALSE;
            s_inq_stop_ms = (uint32_t)tal_system_get_millisecond();
        }
        tal_mutex_unlock(s_lock);
        break;

    case BK_BT_GAP_DISC_RES_EVT: {
        char name_buf[APP_BT_SPK_NAME_LEN + 1] = {0};
        for (int i = 0; i < param->disc_res.num_prop; i++) {
            bk_bt_gap_dev_prop_t *p = &param->disc_res.prop[i];
            if (p->val == NULL || p->len <= 0) {
                continue;
            }
            if (p->type == BK_BT_GAP_DEV_PROP_BDNAME) {
                __copy_utf8(name_buf, sizeof(name_buf), (const uint8_t *)p->val, (size_t)p->len);
            } else if (p->type == BK_BT_GAP_DEV_PROP_EIR && name_buf[0] == '\0') {
                __extract_eir_name((const uint8_t *)p->val, p->len, name_buf, sizeof(name_buf));
            }
        }

        BOOL_T is_new = FALSE;
        BOOL_T trigger_autoconn = FALSE;
        char auto_name[APP_BT_SPK_NAME_LEN + 1] = {0};
        tal_mutex_lock(s_lock);
        uint16_t prev = s_dev_count;
        int idx = __find_or_alloc_dev_locked(param->disc_res.bda);
        if (idx >= 0) {
            if (s_dev_count > prev) {
                is_new = TRUE;
            }
            s_devs[idx].last_seen_ms = (uint32_t)tal_system_get_millisecond();
            if (name_buf[0] != '\0') {
                snprintf(s_devs[idx].name, sizeof(s_devs[idx].name), "%s", name_buf);
            }
        }
        if (s_autoconn_scanning && s_state == APP_BT_SPK_STATE_IDLE && !s_pending_connect) {
            int bidx = __find_bond_locked(param->disc_res.bda);
            if (bidx >= 0) {
                s_autoconn_scanning = FALSE;
                s_autoconn_connecting = TRUE;
                memcpy(s_peer_bda, param->disc_res.bda, 6);
                if (name_buf[0] != '\0') {
                    snprintf(s_peer_name, sizeof(s_peer_name), "%s", name_buf);
                } else if (s_bonds.entries[bidx].name[0] != '\0') {
                    snprintf(s_peer_name, sizeof(s_peer_name), "%s", s_bonds.entries[bidx].name);
                } else {
                    __fmt_addr(param->disc_res.bda, s_peer_name, sizeof(s_peer_name));
                }
                snprintf(auto_name, sizeof(auto_name), "%s", s_peer_name);
                s_state = APP_BT_SPK_STATE_CONNECTING;
                s_streaming = FALSE;
                s_state_ts_ms = (uint32_t)tal_system_get_millisecond();
                s_pending_connect = TRUE;
                trigger_autoconn = TRUE;
            }
        }
        tal_mutex_unlock(s_lock);
        if (is_new) {
            char addr_str[20];
            __fmt_addr(param->disc_res.bda, addr_str, sizeof(addr_str));
            PR_NOTICE("[bt_spk] disc %s name='%s'", addr_str, name_buf);
        }
        if (trigger_autoconn) {
            PR_NOTICE("[bt_spk] auto-reconnect: found paired speaker '%s', connecting...", auto_name);
            bk_bt_gap_cancel_discovery();
        }
        break;
    }

    case BK_BT_GAP_READ_REMOTE_NAME_EVT:
        if (param->read_rmt_name.stat == BK_BT_STATUS_SUCCESS) {
            char name_buf[APP_BT_SPK_NAME_LEN + 1] = {0};
            __copy_utf8(name_buf, sizeof(name_buf), param->read_rmt_name.rmt_name,
                        strnlen((const char *)param->read_rmt_name.rmt_name, BK_BT_GAP_MAX_BDNAME_LEN));
            if (name_buf[0] != '\0') {
                tal_mutex_lock(s_lock);
                int idx = __find_or_alloc_dev_locked(param->read_rmt_name.bda);
                if (idx >= 0) {
                    snprintf(s_devs[idx].name, sizeof(s_devs[idx].name), "%s", name_buf);
                }
                tal_mutex_unlock(s_lock);
                char addr_str[20];
                __fmt_addr(param->read_rmt_name.bda, addr_str, sizeof(addr_str));
                PR_NOTICE("[bt_spk] remote name %s -> %s", addr_str, name_buf);
            }
        }
        break;

    case BK_BT_GAP_PIN_REQ_EVT: {
        bk_bt_pin_code_t pin;
        memset(pin, 0, sizeof(pin));
        const char *code = (s_pin_attempt == 0) ? "0000" : "1234";
        memcpy(pin, code, 4);
        bk_bt_gap_pin_reply(param->pin_req.bda, true, 4, pin);
        break;
    }

    case BK_BT_GAP_CFM_REQ_EVT:
        bk_bt_gap_ssp_confirm_reply(param->cfm_req.bda, true);
        break;

    case BK_BT_GAP_KEY_REQ_EVT:
        bk_bt_gap_ssp_passkey_reply(param->key_req.bda, true, 0);
        break;

    case BK_BT_GAP_LINK_KEY_REQ_EVT: {
        bk_bt_linkkey_storage_t lk;
        memset(&lk, 0, sizeof(lk));
        memcpy(lk.addr, param->link_key_req.bda, 6);
        uint8_t found = 0;

        tal_mutex_lock(s_lock);
        int idx = __find_bond_locked(param->link_key_req.bda);
        if (idx >= 0 && s_bonds.entries[idx].has_key) {
            memcpy(lk.link_key, s_bonds.entries[idx].link_key, 16);
            found = 1;
        }
        tal_mutex_unlock(s_lock);

        bk_bt_gap_linkkey_reply(found, &lk);
        break;
    }

    case BK_BT_GAP_LINK_KEY_NOTIF_EVT:
        tal_mutex_lock(s_lock);
        __upsert_bond_locked(param->link_key_notif.bda,
                             (memcmp(s_peer_bda, param->link_key_notif.bda, 6) == 0) ? s_peer_name : NULL,
                             param->link_key_notif.link_key);
        tal_mutex_unlock(s_lock);
        break;

    case BK_BT_GAP_AUTH_CMPL_EVT:
        if (param->auth_cmpl.stat != BK_BT_STATUS_SUCCESS) {
            if (param->auth_cmpl.stat == BK_BT_STATUS_PIN_MISSING ||
                param->auth_cmpl.stat == BK_BT_STATUS_AUTH_FAILURE) {
                tal_mutex_lock(s_lock);
                int idx = __find_bond_locked(param->auth_cmpl.bda);
                if (idx >= 0) {
                    s_bonds.entries[idx].has_key = 0;
                    s_pending_save_bonds = TRUE;
                }
                tal_mutex_unlock(s_lock);
                s_pin_attempt = (uint8_t)((s_pin_attempt + 1) & 1);
            }
        } else {
            s_pin_attempt = 0;
        }
        break;

    case BK_BT_GAP_SET_AUTO_SNIFF_CMPL_EVT:
        PR_NOTICE("[bt_spk] auto_sniff policy updated");
        break;

    default:
        break;
    }
}

static uint32_t __bt_event_cb(bt_event_enum_t event, void *param)
{
    if (event == BK_DM_BT_EVENT_INQUIRY_RESULT && param != NULL) {
        const uint8_t *addr = (const uint8_t *)param;
        BOOL_T trigger_autoconn = FALSE;
        char auto_name[APP_BT_SPK_NAME_LEN + 1] = {0};
        tal_mutex_lock(s_lock);
        int idx = __find_or_alloc_dev_locked(addr);
        if (idx >= 0) {
            s_devs[idx].last_seen_ms = (uint32_t)tal_system_get_millisecond();
        }
        if (s_autoconn_scanning && s_state == APP_BT_SPK_STATE_IDLE && !s_pending_connect) {
            int bidx = __find_bond_locked(addr);
            if (bidx >= 0) {
                s_autoconn_scanning = FALSE;
                s_autoconn_connecting = TRUE;
                memcpy(s_peer_bda, addr, 6);
                if (s_bonds.entries[bidx].name[0] != '\0') {
                    snprintf(s_peer_name, sizeof(s_peer_name), "%s", s_bonds.entries[bidx].name);
                } else {
                    __fmt_addr(addr, s_peer_name, sizeof(s_peer_name));
                }
                snprintf(auto_name, sizeof(auto_name), "%s", s_peer_name);
                s_state = APP_BT_SPK_STATE_CONNECTING;
                s_streaming = FALSE;
                s_state_ts_ms = (uint32_t)tal_system_get_millisecond();
                s_pending_connect = TRUE;
                trigger_autoconn = TRUE;
            }
        }
        tal_mutex_unlock(s_lock);
        if (trigger_autoconn) {
            PR_NOTICE("[bt_spk] auto-reconnect: matched paired speaker '%s', connecting...", auto_name);
            bk_bt_gap_cancel_discovery();
        }
    }
    return 0;
}

static void __ensure_ethermind_active(void)
{
    if (s_bt_stack_started) {
        return;
    }
    s_bt_stack_started = TRUE;
    PR_NOTICE("[bt_spk] re-initializing Ethermind dual-mode BT + A2DP Source");
    /* Tuya NimBLE sent HCI_Reset + a BLE-only HCI_Set_Event_Mask during netcfg,
     * masking out Classic BT inquiry/page events. Re-init Ethermind cleanly so
     * the controller gets the full BR/EDR + LE event mask and HCI RX callback.
     * Note: Do NOT call tuya_ble_deinit() because tkl_bluetooth deinit triggers
     * a heap guard assert; instead we wait >3s after MQTT connect so ble_mgr's
     * 3s monitor_timer has already stopped BLE advertising cleanly. */
    bk_bluetooth_deinit();
    tal_system_sleep(250);
    bk_err_t init_err = bk_bluetooth_init();
    PR_NOTICE("[bt_spk] bk_bluetooth_init ret=%d", (int)init_err);
    tal_system_sleep(200);

    bk_bt_gap_register_callback(__bt_gap_cb);
    bk_bt_gap_set_event_callback(__bt_event_cb);
    bk_bt_gap_set_local_name((uint8_t *)"T5 AI Chat", 10);
    bk_bt_gap_set_visibility(BK_BT_CONNECTABLE, BK_BT_NON_DISCOVERABLE);

    bk_bt_io_cap_t iocap = BK_BT_IO_CAP_NONE;
    bk_bt_gap_set_security_param(BK_BT_SP_IOCAP_MODE, &iocap, sizeof(iocap));
    bk_bt_pin_code_t empty_pin = {0};
    bk_bt_gap_set_pin(BK_BT_PIN_TYPE_VARIABLE, 0, empty_pin);

    bk_bt_a2dp_register_callback(__a2dp_cb);
    bt_err_t err = bk_bt_a2dp_source_init();
    if (err != BK_OK) {
        PR_ERR("[bt_spk] bk_bt_a2dp_source_init failed: %d", (int)err);
    }
    tal_system_sleep(250);
    uint16_t im_ret = BT_hci_write_inquiry_mode(2);
    PR_NOTICE("[bt_spk] BT_hci_write_inquiry_mode(2) ret=0x%04x", (unsigned)im_ret);
}

static void __worker_task(void *arg)
{
    (void)arg;

    for (;;) {
        tal_system_sleep(200);
        uint32_t now = (uint32_t)tal_system_get_millisecond();
        BOOL_T do_save = FALSE;
        BOOL_T do_conn = FALSE;
        BOOL_T do_reconn = FALSE;
        BOOL_T do_timeout_disc = FALSE;
        BOOL_T do_name = FALSE;
        BOOL_T do_inq = FALSE;
        BOOL_T need_activate = FALSE;
        uint8_t bda[6];
        uint8_t timeout_bda[6];
        uint8_t name_bda[6];

        tal_mutex_lock(s_lock);

        BOOL_T start_autoconn = FALSE;
        if (s_autoconn_pending && (int32_t)(now - s_autoconn_trigger_ms) >= 0) {
            s_autoconn_pending = FALSE;
            if (s_bonds.count > 0 && s_state == APP_BT_SPK_STATE_IDLE &&
                !s_scan_wanted && !s_pending_connect) {
                start_autoconn = TRUE;
            }
        }

        if ((s_scan_wanted || s_pending_connect || start_autoconn) && !s_bt_stack_started) {
            need_activate = TRUE;
        }
        tal_mutex_unlock(s_lock);

        if (need_activate) {
            __ensure_ethermind_active();
        }

        tal_mutex_lock(s_lock);

        if (start_autoconn && s_bonds.count > 0 && s_state == APP_BT_SPK_STATE_IDLE &&
            !s_scan_wanted && !s_pending_connect && !s_discovering) {
            s_autoconn_scanning = TRUE;
            s_discovering = TRUE;
            s_inq_start_ms = now;
            s_inq_stop_ms = now;
            do_inq = TRUE;
            PR_NOTICE("[bt_spk] auto-reconnect: scanning for %u paired speaker(s)",
                      (unsigned)s_bonds.count);
        }

        if (s_pending_save_bonds) {
            do_save = TRUE;
        }

        if (s_discovering && (now - s_inq_start_ms >= 12000)) {
            s_discovering = FALSE;
            s_inq_stop_ms = now;
        }

        /* If auto-reconnect discovery finished without finding a discoverable bonded speaker,
         * try one direct page-connect to the most recently paired speaker (handles speakers in
         * connectable-only Page Scan mode). */
        if (s_autoconn_scanning && !s_discovering && !do_inq) {
            s_autoconn_scanning = FALSE;
            if (s_state == APP_BT_SPK_STATE_IDLE && !s_pending_connect &&
                !s_scan_wanted && s_bonds.count > 0) {
                s_autoconn_connecting = TRUE;
                memcpy(s_peer_bda, s_bonds.entries[0].bda, 6);
                if (s_bonds.entries[0].name[0] != '\0') {
                    snprintf(s_peer_name, sizeof(s_peer_name), "%s", s_bonds.entries[0].name);
                } else {
                    __fmt_addr(s_bonds.entries[0].bda, s_peer_name, sizeof(s_peer_name));
                }
                s_state = APP_BT_SPK_STATE_CONNECTING;
                s_streaming = FALSE;
                s_state_ts_ms = now;
                s_pending_connect = TRUE;
                PR_NOTICE("[bt_spk] auto-reconnect: direct connect to last paired '%s'", s_peer_name);
            }
        }

        if (s_pending_reconnect && s_state == APP_BT_SPK_STATE_CONNECTED) {
            s_pending_reconnect = FALSE;
            memcpy(bda, s_peer_bda, 6);
            s_streaming = FALSE;
            s_state = APP_BT_SPK_STATE_CONNECTING;
            s_state_ts_ms = now + 1200;
            s_pending_connect = TRUE;
            do_reconn = TRUE;
        }

        if (s_pending_connect && (int32_t)(now - s_state_ts_ms) >= 450) {
            s_pending_connect = FALSE;
            s_discovering = FALSE;
            memcpy(bda, s_peer_bda, 6);
            do_conn = TRUE;
        }

        if (s_state == APP_BT_SPK_STATE_CONNECTING && !s_pending_connect &&
            (int32_t)(now - s_state_ts_ms) >= (int32_t)SPK_CONNECT_TIMEOUT_MS) {
            memcpy(timeout_bda, s_peer_bda, 6);
            do_timeout_disc = TRUE;
            if (s_autoconn_connecting) {
                if (s_autoconn_retries < 1) {
                    s_autoconn_retries++;
                    PR_NOTICE("[bt_spk] auto-reconnect timeout, resetting stale link and retrying...");
                    s_state_ts_ms = now + 1500;
                    s_pending_connect = TRUE;
                } else {
                    PR_NOTICE("[bt_spk] auto-reconnect timeout, staying on onboard speaker");
                    s_autoconn_connecting = FALSE;
                    s_state = APP_BT_SPK_STATE_IDLE;
                    s_state_ts_ms = now;
                }
            } else {
                PR_WARN("[bt_spk] A2DP connect timeout, cleaning up stale link");
                s_state = APP_BT_SPK_STATE_FAILED;
                s_state_ts_ms = now;
            }
        }

        if (s_scan_wanted && s_state != APP_BT_SPK_STATE_CONNECTING && !s_discovering) {
            if (now - s_last_name_req_ms >= 1400) {
                for (uint16_t i = 0; i < s_dev_count; i++) {
                    if (s_devs[i].name[0] == '\0' && !s_devs[i].name_requested) {
                        s_devs[i].name_requested = TRUE;
                        memcpy(name_bda, s_devs[i].bda, 6);
                        s_last_name_req_ms = now;
                        do_name = TRUE;
                        break;
                    }
                }
            }
            if (!do_name && (now - s_inq_stop_ms >= 2500)) {
                do_inq = TRUE;
                s_discovering = TRUE;
                s_inq_start_ms = now;
                s_inq_stop_ms = now;
            }
        }

        tal_mutex_unlock(s_lock);

        if (do_save) {
            __save_bonds_now();
        }
        if (do_reconn) {
            PR_WARN("[bt_spk] A2DP TX stalled, disconnecting to auto-recover...");
            __pcm_flush();
            bk_bt_a2dp_source_disconnect(bda);
        }
        if (do_timeout_disc) {
            bk_bt_a2dp_source_disconnect(timeout_bda);
        }
        if (do_name) {
            bk_bt_gap_read_remote_name(name_bda);
        }
        if (do_conn) {
            char addr_str[20];
            __fmt_addr(bda, addr_str, sizeof(addr_str));
            PR_NOTICE("[bt_spk] bk_bt_a2dp_source_connect -> %s", addr_str);
            bt_err_t err = bk_bt_a2dp_source_connect(bda);
            if (err != BK_OK) {
                PR_ERR("[bt_spk] a2dp_source_connect failed: %d", (int)err);
                tal_mutex_lock(s_lock);
                s_state = APP_BT_SPK_STATE_FAILED;
                s_state_ts_ms = (uint32_t)tal_system_get_millisecond();
                tal_mutex_unlock(s_lock);
            }
        }
        if (do_inq) {
            PR_NOTICE("[bt_spk] starting Classic BT discovery");
            bk_err_t err = bk_bt_gap_start_discovery(BK_BT_INQ_MODE_GENERAL_INQUIRY, SPK_INQ_LEN_UNITS, 0);
            if (err != BK_OK) {
                PR_WARN("[bt_spk] start_discovery err=%d", (int)err);
                tal_mutex_lock(s_lock);
                s_discovering = FALSE;
                tal_mutex_unlock(s_lock);
            }
        }
    }
}

/* Pull one 16-bit mono sample from ring buffer (returns 0 if empty). */
static int16_t __pcm_pop_sample_locked(void)
{
    if (s_pcm_count < 2) {
        return 0;
    }
    uint8_t lo = s_pcm_ring[s_pcm_tail];
    s_pcm_tail = (s_pcm_tail + 1) % SPK_PCM_RING_SIZE;
    uint8_t hi = s_pcm_ring[s_pcm_tail];
    s_pcm_tail = (s_pcm_tail + 1) % SPK_PCM_RING_SIZE;
    s_pcm_count -= 2;
    return (int16_t)(((uint16_t)hi << 8) | lo);
}

static void __audio_tx_task(void *arg)
{
    (void)arg;
    static int16_t s_frame_pcm[256]; /* up to 128 samples * 2 ch */
    static uint8_t s_pkt_buf[SPK_PKT_BUF_SIZE];

    int16_t prev_sample = 0;
    int16_t curr_sample = 0;
    uint32_t phase_fp = 0; /* 16.16 fixed-point phase in 16kHz input stream */
    BOOL_T burst_active = FALSE;
    uint32_t tx_start_ms = 0;
    uint64_t samples_sent = 0;
    uint32_t log_last_ms = 0;
    uint32_t log_pkts = 0;
    uint32_t log_bytes = 0;
    uint32_t log_errs = 0;
    uint32_t consec_errs = 0;
    uint32_t low_heap_ms = 0;
    uint32_t low_heap_log_ms = 0;
    uint16_t last_err = 0;
    uint32_t last_keepalive_ms = 0;
    BOOL_T logged_first_tx = FALSE;

    for (;;) {
        tal_mutex_lock(s_lock);
        BOOL_T active = (s_state == APP_BT_SPK_STATE_CONNECTED && s_streaming && s_sbc_ready);
        tal_mutex_unlock(s_lock);

        if (!active || s_pcm_ring == NULL || s_sbc_ctx == NULL) {
            burst_active = FALSE;
            logged_first_tx = FALSE;
            consec_errs = 0;
            low_heap_ms = 0;
            s_low_heap_paused = FALSE;
            tal_system_sleep(30);
            continue;
        }

        uint32_t now = (uint32_t)tal_system_get_millisecond();
        int free_heap = tal_system_get_free_heap_size();
        if (free_heap > 0 && free_heap < (int)SPK_MIN_FREE_HEAP_BYTES) {
            s_low_heap_paused = TRUE;
            if (low_heap_ms == 0) {
                low_heap_ms = now;
            }
            if (now - low_heap_log_ms >= 1000) {
                low_heap_log_ms = now;
                PR_WARN("[bt_spk] low internal SRAM (%d B < %u B), pausing A2DP TX",
                        free_heap, (unsigned)SPK_MIN_FREE_HEAP_BYTES);
            }
            if (now - low_heap_ms >= 1000) {
                __pcm_flush();
                low_heap_ms = now;
            }
            tal_system_sleep(20);
            tx_start_ms = (uint32_t)tal_system_get_millisecond();
            samples_sent = 0;
            continue;
        }
        s_low_heap_paused = FALSE;
        low_heap_ms = 0;

        tal_mutex_lock(s_pcm_lock);
        uint32_t avail = s_pcm_count;
        uint32_t last_ms = s_last_pcm_ms;
        uint32_t out_rate = s_sbc_rate;
        uint8_t out_ch = s_sbc_channels;
        uint32_t frame_samples = (s_sbc_ctx->pcm_length > 0 && s_sbc_ctx->pcm_length <= 128)
                                     ? (uint32_t)s_sbc_ctx->pcm_length
                                     : 128u;
        uint16_t mtu = s_a2dp_mtu;
        uint8_t vol = s_volume;
        tal_mutex_unlock(s_pcm_lock);

        /* Wait until we have audio (or send 200ms tail silence after audio stops). */
        if (avail < 64 && (now - last_ms > 200)) {
            burst_active = FALSE;
            log_pkts = 0;
            log_bytes = 0;
            log_errs = 0;
            /* Send 1 silent SBC frame every 1.5s to keep remote speaker out of Sniff Mode. */
            if (now - last_keepalive_ms >= 1500) {
                last_keepalive_ms = now;
                memset(s_frame_pcm, 0, sizeof(s_frame_pcm));
                tal_mutex_lock(s_pcm_lock);
                int32_t enc_len = sbc_encoder_encode(s_sbc_ctx, s_frame_pcm);
                if (enc_len > 0 && (uint32_t)enc_len <= SPK_PKT_BUF_SIZE) {
                    memcpy(s_pkt_buf, s_sbc_ctx->stream, (size_t)enc_len);
                }
                tal_mutex_unlock(s_pcm_lock);
                if (enc_len > 0 && (uint32_t)enc_len <= SPK_PKT_BUF_SIZE) {
                    appl_a2dp_media_write_with_sbc_frame_head(1, s_pkt_buf, (uint16_t)enc_len);
                }
            }
            tal_system_sleep(15);
            continue;
        }
        last_keepalive_ms = now;

        /* Pre-buffer ~100ms before starting a new burst so Wi-Fi/TTS jitter doesn't
         * immediately underrun and inject silence gaps. */
        if (!burst_active) {
            if (avail < SPK_PCM_PREBUF_BYTES && (now - last_ms < 60)) {
                tal_system_sleep(10);
                continue;
            }
            burst_active = TRUE;
            tx_start_ms = now;
            samples_sent = 0;
            log_last_ms = now;
            log_pkts = 0;
            log_bytes = 0;
            log_errs = 0;
        } else if (avail < SPK_PCM_PACKET_BYTES && (now - last_ms < 80)) {
            /* Mid-stream brief underrun: wait briefly for next decoded PCM chunk
             * instead of encoding zero-padded choppy frames. */
            tal_system_sleep(10);
            tx_start_ms = (uint32_t)tal_system_get_millisecond();
            samples_sent = 0;
            continue;
        }

        /* Fixed-point step: (SPK_INPUT_RATE << 16) / out_rate */
        uint32_t step_fp = (uint32_t)(((uint64_t)SPK_INPUT_RATE << 16) / out_rate);
        uint32_t pkt_len = 0;
        uint32_t frames_packed = 0;

        for (uint32_t f = 0; f < SPK_MAX_SBC_FRAMES_PKT; f++) {
            tal_mutex_lock(s_pcm_lock);
            for (uint32_t i = 0; i < frame_samples; i++) {
                phase_fp += step_fp;
                while (phase_fp >= 65536u) {
                    phase_fp -= 65536u;
                    prev_sample = curr_sample;
                    curr_sample = __pcm_pop_sample_locked();
                }
                int32_t frac = (int32_t)(phase_fp >> 8); /* 0..255 */
                int32_t interp = prev_sample + (((int32_t)(curr_sample - prev_sample) * frac) >> 8);
                int32_t scaled = (interp * (int32_t)vol) / 100;
                if (scaled > 32767) scaled = 32767;
                if (scaled < -32768) scaled = -32768;

                if (out_ch == 2) {
                    s_frame_pcm[i * 2]     = (int16_t)scaled;
                    s_frame_pcm[i * 2 + 1] = (int16_t)scaled;
                } else {
                    s_frame_pcm[i] = (int16_t)scaled;
                }
            }

            int32_t enc_len = sbc_encoder_encode(s_sbc_ctx, s_frame_pcm);
            if (enc_len > 0 && pkt_len + (uint32_t)enc_len <= mtu &&
                pkt_len + (uint32_t)enc_len <= SPK_PKT_BUF_SIZE) {
                memcpy(&s_pkt_buf[pkt_len], s_sbc_ctx->stream, (size_t)enc_len);
                pkt_len += (uint32_t)enc_len;
                frames_packed++;
            }
            tal_mutex_unlock(s_pcm_lock);
        }

        BOOL_T write_failed = FALSE;
        if (frames_packed > 0 && pkt_len > 0) {
            uint16_t wret = appl_a2dp_media_write_with_sbc_frame_head((uint8_t)frames_packed,
                                                                      s_pkt_buf,
                                                                      (uint16_t)pkt_len);
            if (!logged_first_tx) {
                logged_first_tx = TRUE;
                PR_NOTICE("[bt_spk] first A2DP write: ret=0x%04x frames=%lu len=%lu vol=%u avail=%lu",
                          (unsigned)wret, (unsigned long)frames_packed, (unsigned long)pkt_len,
                          (unsigned)vol, (unsigned long)avail);
            }
            if (wret != 0) {
                log_errs++;
                consec_errs++;
                last_err = wret;
                write_failed = TRUE;
            } else {
                consec_errs = 0;
                log_pkts++;
                log_bytes += pkt_len;
            }
            samples_sent += (uint64_t)frames_packed * frame_samples;
        }

        /* Deadline-based real-time pacing at out_rate Hz (zero cumulative drift). */
        uint32_t after_ms = (uint32_t)tal_system_get_millisecond();
        if (after_ms - log_last_ms >= 2000) {
            PR_NOTICE("[bt_spk] tx pkts=%lu bytes=%lu errs=%lu(last=0x%04x) ring=%lu heap=%d",
                      (unsigned long)log_pkts, (unsigned long)log_bytes,
                      (unsigned long)log_errs, (unsigned)last_err, (unsigned long)avail,
                      tal_system_get_free_heap_size());
            log_last_ms = after_ms;
            log_pkts = 0;
            log_bytes = 0;
            log_errs = 0;
        }

        if (write_failed) {
            if (consec_errs >= 20) {
                consec_errs = 0;
                tal_mutex_lock(s_lock);
                if (s_state == APP_BT_SPK_STATE_CONNECTED) {
                    s_pending_reconnect = TRUE;
                }
                tal_mutex_unlock(s_lock);
            }
            /* Back off 80ms when Ethermind reports transient OOM/busy (0x6605)
             * so L2CAP/HCI buffers can drain without exhausting internal SRAM. */
            tal_system_sleep(80);
            tx_start_ms = (uint32_t)tal_system_get_millisecond();
            samples_sent = 0;
            continue;
        }

        uint32_t target_ms = (uint32_t)((samples_sent * 1000ull) / out_rate);
        uint32_t elapsed_ms = after_ms - tx_start_ms;
        if (target_ms > elapsed_ms) {
            uint32_t sleep_ms = target_ms - elapsed_ms;
            if (sleep_ms > 50) {
                sleep_ms = 50;
            }
            tal_system_sleep(sleep_ms);
        } else if (elapsed_ms - target_ms > 100) {
            /* Resync clock if delayed by system jitter. */
            tx_start_ms = after_ms;
            samples_sent = 0;
        }
    }
}

static int __on_mqtt_connected(void *data)
{
    (void)data;
    if (s_lock == NULL) {
        return OPRT_OK;
    }
    tal_mutex_lock(s_lock);
    if (!s_autoconn_done && s_bonds.count > 0 &&
        s_state == APP_BT_SPK_STATE_IDLE && !s_scan_wanted && !s_pending_connect) {
        s_autoconn_done = TRUE;
        s_autoconn_pending = TRUE;
        s_autoconn_trigger_ms = (uint32_t)tal_system_get_millisecond() + 4500;
        PR_NOTICE("[bt_spk] MQTT connected, scheduling auto-reconnect for paired speaker");
    }
    tal_mutex_unlock(s_lock);
    return OPRT_OK;
}

BOOL_T tuya_bt_a2dp_play_pcm(const uint8_t *data, uint32_t len);
void tuya_bt_a2dp_play_stop(void);

OPERATE_RET app_bt_speaker_init(void)
{
    OPERATE_RET rt = OPRT_OK;

    if (s_lock == NULL) {
        TUYA_CALL_ERR_RETURN(tal_mutex_create_init(&s_lock));
    }
    if (s_pcm_lock == NULL) {
        TUYA_CALL_ERR_RETURN(tal_mutex_create_init(&s_pcm_lock));
    }
    if (s_pcm_ring == NULL) {
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
        s_pcm_ring = (uint8_t *)tal_psram_malloc(SPK_PCM_RING_SIZE);
#else
        s_pcm_ring = (uint8_t *)tal_malloc(SPK_PCM_RING_SIZE);
#endif
        if (s_pcm_ring == NULL) {
            PR_ERR("[bt_spk] PCM ring alloc failed");
            return OPRT_MALLOC_FAILED;
        }
    }
    if (s_sbc_ctx == NULL) {
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
        s_sbc_ctx = (SbcEncoderContext *)tal_psram_malloc(sizeof(SbcEncoderContext));
#else
        s_sbc_ctx = (SbcEncoderContext *)tal_malloc(sizeof(SbcEncoderContext));
#endif
        if (s_sbc_ctx == NULL) {
            PR_ERR("[bt_spk] SBC ctx alloc failed");
            return OPRT_MALLOC_FAILED;
        }
        memset(s_sbc_ctx, 0, sizeof(*s_sbc_ctx));
    }

    __load_bonds();

    /* Register external A2DP audio output router with TDL audio manager so PCM
     * playback automatically routes to the BT speaker whenever A2DP is streaming. */
    static const TDL_AUDIO_EXT_OUTPUT_T ext_out = {
        .play       = tuya_bt_a2dp_play_pcm,
        .stop       = tuya_bt_a2dp_play_stop,
        .volume_set = app_bt_speaker_set_volume,
    };
    tdl_audio_register_ext_output(&ext_out);

    /* Trigger auto-reconnect for previously paired speakers after network/MQTT is up,
     * so Tuya NimBLE BLE netcfg is never interrupted on unprovisioned boots. */
    tal_event_subscribe(EVENT_MQTT_CONNECTED, "bt_spk_auto", __on_mqtt_connected, SUBSCRIBE_TYPE_NORMAL);

    /* Defer Ethermind Classic BT + A2DP HCI handover until the user opens the
     * Bluetooth Speaker page, so Tuya NimBLE BLE netcfg works cleanly first. */
    if (s_worker == NULL) {
        THREAD_CFG_T cfg = {
            .stackDepth = 4096,
            .priority   = THREAD_PRIO_3,
            .thrdname   = "bt_spk_mgr",
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
            .psram_mode = 1,
#endif
        };
        tal_thread_create_and_start(&s_worker, NULL, NULL, __worker_task, NULL, &cfg);
    }
    if (s_audio_thrd == NULL) {
        THREAD_CFG_T cfg = {
            .stackDepth = 4096,
            .priority   = THREAD_PRIO_1,
            .thrdname   = "bt_a2dp_tx",
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
            .psram_mode = 1,
#endif
        };
        tal_thread_create_and_start(&s_audio_thrd, NULL, NULL, __audio_tx_task, NULL, &cfg);
    }

    PR_NOTICE("[bt_spk] A2DP Source speaker module initialized");
    return OPRT_OK;
}

void app_bt_speaker_scan_start(void)
{
    tal_mutex_lock(s_lock);
    s_autoconn_done = TRUE;
    s_autoconn_pending = FALSE;
    s_autoconn_scanning = FALSE;
    s_autoconn_connecting = FALSE;
    s_scan_wanted = TRUE;
    s_inq_stop_ms = 0;
    for (uint16_t i = 0; i < s_dev_count; i++) {
        if (s_devs[i].name[0] == '\0') {
            s_devs[i].name_requested = FALSE;
        }
    }
    tal_mutex_unlock(s_lock);
}

void app_bt_speaker_scan_stop(void)
{
    BOOL_T cancel = FALSE;
    tal_mutex_lock(s_lock);
    s_scan_wanted = FALSE;
    cancel = s_discovering;
    tal_mutex_unlock(s_lock);

    if (cancel) {
        bk_bt_gap_cancel_discovery();
    }
}

OPERATE_RET app_bt_speaker_connect(const uint8_t bda[6], const char *name)
{
    if (bda == NULL) {
        return OPRT_INVALID_PARM;
    }

    BOOL_T cancel_inq = FALSE;
    BOOL_T disconn_old = FALSE;
    uint8_t old_bda[6];

    tal_mutex_lock(s_lock);
    if (s_state == APP_BT_SPK_STATE_CONNECTED && memcmp(s_peer_bda, bda, 6) == 0) {
        tal_mutex_unlock(s_lock);
        return OPRT_OK;
    }
    if (s_state == APP_BT_SPK_STATE_CONNECTED ||
        s_state == APP_BT_SPK_STATE_CONNECTING ||
        s_state == APP_BT_SPK_STATE_FAILED) {
        disconn_old = TRUE;
        memcpy(old_bda, s_peer_bda, 6);
    }
    memcpy(s_peer_bda, bda, 6);
    if (name != NULL && name[0] != '\0') {
        snprintf(s_peer_name, sizeof(s_peer_name), "%s", name);
    } else {
        __fmt_addr(bda, s_peer_name, sizeof(s_peer_name));
    }
    s_state = APP_BT_SPK_STATE_CONNECTING;
    s_streaming = FALSE;
    s_state_ts_ms = (uint32_t)tal_system_get_millisecond() + (disconn_old ? 800u : 0u);
    s_pending_connect = TRUE;
    s_scan_wanted = FALSE;
    s_autoconn_done = TRUE;
    s_autoconn_pending = FALSE;
    s_autoconn_scanning = FALSE;
    s_autoconn_connecting = FALSE;
    cancel_inq = s_discovering;
    tal_mutex_unlock(s_lock);

    if (disconn_old) {
        bk_bt_a2dp_source_disconnect(old_bda);
    }
    if (cancel_inq) {
        bk_bt_gap_cancel_discovery();
    }
    return OPRT_OK;
}

OPERATE_RET app_bt_speaker_disconnect(void)
{
    uint8_t bda[6];
    BOOL_T was_active = FALSE;

    tal_mutex_lock(s_lock);
    was_active = (s_state == APP_BT_SPK_STATE_CONNECTED || s_state == APP_BT_SPK_STATE_CONNECTING);
    memcpy(bda, s_peer_bda, 6);
    s_state = APP_BT_SPK_STATE_IDLE;
    s_streaming = FALSE;
    s_pending_connect = FALSE;
    s_autoconn_done = TRUE;
    s_autoconn_pending = FALSE;
    s_autoconn_scanning = FALSE;
    s_autoconn_connecting = FALSE;
    tal_mutex_unlock(s_lock);

    __pcm_flush();
    if (was_active) {
        bk_bt_a2dp_source_disconnect(bda);
    }
    return OPRT_OK;
}

uint16_t app_bt_speaker_get_devices(APP_BT_SPK_DEV_T *out, uint16_t max_count)
{
    if (out == NULL || max_count == 0) {
        return 0;
    }
    uint16_t n = 0;
    tal_mutex_lock(s_lock);

    /* Include bonded speakers first so previously paired speakers appear immediately. */
    for (uint8_t i = 0; i < s_bonds.count && n < max_count; i++) {
        memcpy(out[n].bda, s_bonds.entries[i].bda, 6);
        if (s_bonds.entries[i].name[0] != '\0') {
            snprintf(out[n].name, sizeof(out[n].name), "%s", s_bonds.entries[i].name);
        } else {
            __fmt_addr(s_bonds.entries[i].bda, out[n].name, sizeof(out[n].name));
        }
        out[n].is_bonded = TRUE;
        out[n].is_connected = (s_state == APP_BT_SPK_STATE_CONNECTED &&
                               memcmp(s_peer_bda, out[n].bda, 6) == 0) ? TRUE : FALSE;
        n++;
    }

    for (uint16_t i = 0; i < s_dev_count && n < max_count; i++) {
        BOOL_T dup = FALSE;
        for (uint16_t j = 0; j < n; j++) {
            if (memcmp(out[j].bda, s_devs[i].bda, 6) == 0) {
                if (s_devs[i].name[0] != '\0') {
                    snprintf(out[j].name, sizeof(out[j].name), "%s", s_devs[i].name);
                }
                dup = TRUE;
                break;
            }
        }
        if (dup) {
            continue;
        }
        memcpy(out[n].bda, s_devs[i].bda, 6);
        if (s_devs[i].name[0] != '\0') {
            snprintf(out[n].name, sizeof(out[n].name), "%s", s_devs[i].name);
        } else {
            __fmt_addr(s_devs[i].bda, out[n].name, sizeof(out[n].name));
        }
        out[n].is_bonded = FALSE;
        out[n].is_connected = (s_state == APP_BT_SPK_STATE_CONNECTED &&
                               memcmp(s_peer_bda, out[n].bda, 6) == 0) ? TRUE : FALSE;
        n++;
    }

    tal_mutex_unlock(s_lock);
    return n;
}

void app_bt_speaker_get_status(APP_BT_SPK_STATUS_T *out)
{
    if (out == NULL) {
        return;
    }
    tal_mutex_lock(s_lock);
    out->state = s_state;
    out->streaming = s_streaming;
    out->scanning = s_scan_wanted || s_discovering;
    memcpy(out->peer_bda, s_peer_bda, 6);
    snprintf(out->peer_name, sizeof(out->peer_name), "%s", s_peer_name);
    out->sample_rate = s_sbc_rate;
    out->channels = s_sbc_channels;
    tal_mutex_unlock(s_lock);
}

void app_bt_speaker_set_volume(uint8_t vol_0_100)
{
    if (vol_0_100 > 100) {
        vol_0_100 = 100;
    }
    s_volume = vol_0_100;
}

/* =========================================================================
 * Weak hook implementations consumed by tdl_audio_manage.c
 * ========================================================================= */
BOOL_T tuya_bt_a2dp_play_pcm(const uint8_t *data, uint32_t len)
{
    if (data == NULL || len == 0 || s_pcm_ring == NULL || s_lock == NULL) {
        return FALSE;
    }

    uint32_t offset = 0;
    uint32_t wait_ms = 0;
    while (offset < len) {
        tal_mutex_lock(s_lock);
        BOOL_T connected = (s_state == APP_BT_SPK_STATE_CONNECTED && s_streaming && s_sbc_ready);
        tal_mutex_unlock(s_lock);

        if (!connected) {
            return FALSE;
        }

        /* Never stall svc_ai_player when A2DP TX is paused for low internal SRAM:
         * stalling the player blocks TCP socket reads, trapping lwIP RX pbufs in
         * internal SRAM and creating a feedback deadlock. */
        if (s_low_heap_paused) {
            return TRUE;
        }

        uint32_t chunk = len - offset;
        if (chunk > 2048) {
            chunk = 2048;
        }

        tal_mutex_lock(s_pcm_lock);
        if (s_pcm_count + chunk > SPK_PCM_HIGH_WATER &&
            s_pcm_count > 0 && wait_ms < 600) {
            /* Pace caller (svc_ai_player) to real-time 1x playback speed so
             * the MP3 decoder does not dump the whole clip and hit EOF early,
             * but cap wait at 600ms so a transient SRAM pause never deadlocks. */
            tal_mutex_unlock(s_pcm_lock);
            tal_system_sleep(10);
            wait_ms += 10;
            continue;
        }
        wait_ms = 0;

        uint32_t free_space = SPK_PCM_RING_SIZE - s_pcm_count;
        if (chunk > free_space) {
            uint32_t drop = chunk - free_space;
            drop = (drop + 1) & ~1u;
            if (drop > s_pcm_count) {
                drop = s_pcm_count;
            }
            s_pcm_tail = (s_pcm_tail + drop) % SPK_PCM_RING_SIZE;
            s_pcm_count -= drop;
        }

        uint32_t first = SPK_PCM_RING_SIZE - s_pcm_head;
        if (first > chunk) {
            first = chunk;
        }
        memcpy(&s_pcm_ring[s_pcm_head], data + offset, first);
        if (chunk > first) {
            memcpy(&s_pcm_ring[0], data + offset + first, chunk - first);
        }
        s_pcm_head = (s_pcm_head + chunk) % SPK_PCM_RING_SIZE;
        s_pcm_count += chunk;
        s_last_pcm_ms = (uint32_t)tal_system_get_millisecond();
        tal_mutex_unlock(s_pcm_lock);

        offset += chunk;
    }

    return TRUE;
}

void tuya_bt_a2dp_play_stop(void)
{
    /* Do NOT flush s_pcm_ring here: svc_ai_player calls tdl_audio_play_stop()
     * immediately upon MP3 EOF while up to ~256ms of audio is still buffered
     * for A2DP TX. Let __audio_tx_task drain the remaining PCM naturally. */
}

/* =========================================================================
 * Weak hook implementations consumed by ai_ui_chat_guided_wechat.c
 * ========================================================================= */
void guided_bt_spk_scan_start(void)
{
    app_bt_speaker_scan_start();
}

void guided_bt_spk_scan_stop(void)
{
    app_bt_speaker_scan_stop();
}

int guided_bt_spk_get_status(char *peer_name, size_t name_len, int *is_scanning)
{
    APP_BT_SPK_STATUS_T st;
    app_bt_speaker_get_status(&st);
    if (peer_name != NULL && name_len > 0) {
        snprintf(peer_name, name_len, "%s", st.peer_name);
    }
    if (is_scanning != NULL) {
        *is_scanning = st.scanning ? 1 : 0;
    }
    return (int)st.state; /* 0=IDLE, 1=CONNECTING, 2=CONNECTED, 3=FAILED */
}

int guided_bt_spk_get_devices(uint8_t bdas[][6], char names[][33], uint8_t flags[], int max_count)
{
    APP_BT_SPK_DEV_T list[APP_BT_SPK_MAX_DEVICES];
    uint16_t cap = (max_count < APP_BT_SPK_MAX_DEVICES) ? (uint16_t)max_count : APP_BT_SPK_MAX_DEVICES;
    uint16_t n = app_bt_speaker_get_devices(list, cap);
    for (uint16_t i = 0; i < n; i++) {
        memcpy(bdas[i], list[i].bda, 6);
        snprintf(names[i], 33, "%s", list[i].name);
        flags[i] = (uint8_t)((list[i].is_connected ? 1 : 0) | (list[i].is_bonded ? 2 : 0));
    }
    return (int)n;
}

void guided_bt_spk_connect(const uint8_t bda[6], const char *name)
{
    app_bt_speaker_connect(bda, name);
}

void guided_bt_spk_disconnect(void)
{
    app_bt_speaker_disconnect();
}
