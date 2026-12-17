/**
 * @file ki_chat.c
 * @brief Real chat screen: Tuya ASR user bubbles + streamed agent answers.
 *
 * Nothing here is a demo transcript. Text arrives from app_chat_bot's AI event
 * callback through ki_ui_chat_post(); the LVGL input pump drains that queue and
 * calls ki_chat_receive(). K5 is push-to-talk, the same hold-to-speak behaviour
 * as your_chat_bot.
 */

#include <stdio.h>
#include <string.h>

#include "ki_ui.h"
#include "ki_lang.h"
#include "ki_theme.h"
#include "ai_manage_mode.h"
#include "netmgr.h"

#define KI_CHAT_MAX_ROWS 18
#define KI_CHAT_BUBBLE_W 196

static lv_obj_t *s_scr;
static lv_obj_t *s_list;
static lv_obj_t *s_foot;
static lv_obj_t *s_empty;       /* shown only while the conversation is empty */
static lv_obj_t *s_ai_bubble;   /* bubble receiving the current AI stream */
static lv_obj_t *s_ai_label;
static lv_obj_t *s_name;        /* header title */
static lv_obj_t *s_state;       /* online / offline label */
static bool      s_talking;

static void chat_refresh_online(void)
{
    if (s_state == NULL) {
        return;
    }
    netmgr_status_e net = NETMGR_LINK_DOWN;
    netmgr_conn_get(NETCONN_AUTO, NETCONN_CMD_STATUS, &net);
    bool wifi = (net == NETMGR_LINK_UP);
    bool cloud = ki_ui_cloud_online();

    if (wifi && cloud) {
        lv_obj_set_style_text_color(s_state, ki_col(KI_C_GREEN), 0);
        lv_label_set_text(s_state, KI_TR("在线 · 云已连接", "Online · Connected"));
    } else if (wifi) {
        lv_obj_set_style_text_color(s_state, ki_col(KI_C_YELLOW), 0);
        lv_label_set_text(s_state, KI_TR("Wi-Fi 已连 · 云离线", "Wi-Fi OK · Cloud Off"));
    } else {
        lv_obj_set_style_text_color(s_state, ki_col(KI_C_RED), 0);
        lv_label_set_text(s_state, KI_TR("离线 · 未连网", "Offline · No Wi-Fi"));
    }
}

static void set_foot(const char *text);

static lv_obj_t *add_avatar(lv_obj_t *row, uint32_t color)
{
    lv_obj_t *a = lv_obj_create(row);
    lv_obj_remove_style_all(a);
    lv_obj_set_size(a, 16, 16);
    lv_obj_set_style_radius(a, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(a, ki_col(color), 0);
    lv_obj_set_style_bg_opa(a, LV_OPA_COVER, 0);
    lv_obj_set_style_margin_left(a, 4, 0);
    lv_obj_set_style_margin_right(a, 4, 0);
    lv_obj_clear_flag(a, LV_OBJ_FLAG_SCROLLABLE);
    return a;
}

static lv_obj_t *add_row(uint8_t who, const char *text)
{
    if (s_empty) {
        lv_obj_add_flag(s_empty, LV_OBJ_FLAG_HIDDEN);
    }

    lv_obj_t *row = lv_obj_create(s_list);
    lv_obj_remove_style_all(row);
    lv_obj_set_width(row, KI_SCREEN_W - 12);
    lv_obj_set_height(row, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, who == KI_CHAT_USER ? LV_FLEX_ALIGN_END : LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_bottom(row, 4, 0);

    if (who == KI_CHAT_AI) {
        add_avatar(row, KI_C_FUR);
    }

    lv_obj_t *bub = lv_obj_create(row);
    lv_obj_remove_style_all(bub);
    lv_obj_set_width(bub, KI_CHAT_BUBBLE_W);
    lv_obj_set_height(bub, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(bub, ki_col(who == KI_CHAT_USER ? KI_C_USER_BUB : KI_C_CARD), 0);
    lv_obj_set_style_bg_opa(bub, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(bub, 9, 0);
    lv_obj_set_style_pad_all(bub, 6, 0);
    lv_obj_clear_flag(bub, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *l = lv_label_create(bub);
    lv_obj_set_style_text_font(l, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(l, ki_col(who == KI_CHAT_USER ? KI_C_USER_TXT : KI_C_TEXT), 0);
    lv_obj_set_style_text_line_space(l, 2, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, KI_CHAT_BUBBLE_W - 12);
    lv_label_set_text(l, text);

    if (who == KI_CHAT_USER) {
        add_avatar(row, KI_C_PURPLE);
    }

    if (who == KI_CHAT_AI) {
        s_ai_bubble = bub;
        s_ai_label  = l;
    } else {
        s_ai_bubble = NULL;
        s_ai_label  = NULL;
    }

    /* Keep the list bounded: drop the oldest exchange when it grows. */
    uint32_t n = lv_obj_get_child_count(s_list);
    if (n > KI_CHAT_MAX_ROWS) {
        lv_obj_t *oldest = lv_obj_get_child(s_list, 0);
        if (oldest == s_empty) {
            oldest = lv_obj_get_child(s_list, 1);
        }
        if (oldest && s_ai_bubble && lv_obj_get_parent(s_ai_bubble) == oldest) {
            s_ai_bubble = NULL;
            s_ai_label  = NULL;
        }
        if (oldest) {
            lv_obj_delete(oldest);
        }
    }

    lv_obj_scroll_to_view(row, LV_ANIM_ON);
    return l;
}

void ki_chat_receive(uint8_t who, const char *text, uint16_t len, bool new_bubble)
{
    (void)len;
    if (s_scr == NULL) {
        return;
    }

    if (who == KI_CHAT_DONE) {
        /* Agent stream closed. Keep the bubble on screen, just stop appending. */
        s_ai_bubble = NULL;
        s_ai_label  = NULL;
        set_foot(KI_TR("按住 K5 说话", "Hold K5 to talk"));
        return;
    }
    if (text == NULL) {
        return;
    }

    if (who == KI_CHAT_AI && !new_bubble && s_ai_label) {
        /* Streaming chunk: append to the current AI bubble. */
        const char *old = lv_label_get_text(s_ai_label);
        size_t old_len  = strlen(old);
        size_t add_len  = strlen(text);
        char  *buf      = lv_malloc(old_len + add_len + 1);
        if (buf == NULL) {
            return;
        }
        memcpy(buf, old, old_len);
        memcpy(buf + old_len, text, add_len + 1);
        lv_label_set_text(s_ai_label, buf);
        lv_free(buf);
        lv_obj_t *row = lv_obj_get_parent(s_ai_bubble);
        if (row) {
            lv_obj_scroll_to_view(row, LV_ANIM_OFF);
        }
        set_foot(KI_TR("回复中…", "Replying..."));
    } else {
        add_row(who, text);
        set_foot(who == KI_CHAT_USER ? KI_TR("识别完成，回答中…", "Recognized, replying...")
                                     : KI_TR("回复中…", "Replying..."));
    }
}

static void set_foot(const char *text)
{
    if (s_foot) {
        lv_label_set_text(s_foot, text);
    }
}

static void chat_on_enter(void)
{
    s_talking = false;
    if (s_name) {
        lv_label_set_text(s_name, KI_TR("Kiro 小狗", "Kiro Dog"));
    }
    if (s_empty) {
        lv_label_set_text(s_empty, KI_TR("还没有对话\n按住 K5 说话，松开发送",
                                         "No messages yet\nHold K5 to speak, release to send"));
    }
    set_foot(KI_TR("按住 K5 说话 · 旋钮翻看记录", "Hold K5 talk · Knob scroll"));
    chat_refresh_online();
    uint32_t n = lv_obj_get_child_count(s_list);
    if (n > 0) {
        lv_obj_scroll_to_view(lv_obj_get_child(s_list, (int32_t)n - 1), LV_ANIM_OFF);
    }
}

static void chat_on_tick(uint32_t now_ms)
{
    (void)now_ms;
    chat_refresh_online();
}

static void chat_on_event(const KI_EVENT_T *ev)
{
    /* Encoder rotation scrolls the conversation history. */
    if (ev->type == KI_EVT_ENCODER && s_list) {
        int32_t dy = (ev->delta > 0) ? 36 : -36;
        lv_obj_scroll_by(s_list, 0, dy, LV_ANIM_ON);
        return;
    }

    if (ev->type == KI_EVT_KEY_LONG && ev->id == KI_EVT_ID_ENC) {
        if (s_talking) {
            s_talking = false;
            ai_mode_handle_key(TDL_BUTTON_PRESS_SINGLE_CLICK, NULL);
        }
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }
    /* K1 is the global back key: chat -> dock. Cancels an open capture: HOLD's
     * single-click handler stops the players, resets the input and breaks the
     * cloud chat, so a half-spoken question is never sent. */
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == 0) {
        if (s_talking) {
            s_talking = false;
            ai_mode_handle_key(TDL_BUTTON_PRESS_SINGLE_CLICK, NULL);
            set_foot(KI_TR("按住 K5 说话 · 旋钮翻看记录", "Hold K5 talk · Knob scroll"));
        }
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == KI_EVT_ID_ENC) {
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }
    /* K5 / K6 (global confirm): push-to-talk in HOLD mode. The 700 ms long
     * press enters LISTEN; releasing the key ends the capture and sends the
     * question. A quick tap does nothing (the board emits LONG only after
     * the hold threshold). */
    if ((ev->id == 4 || ev->id == 5) && ev->type == KI_EVT_KEY_LONG) {
        if (!s_talking) {
            s_talking = true;
            set_foot(KI_TR("正在聆听… 松开发送", "Listening... Release to send"));
            ki_ui_ensure_hold_mode();
            ai_mode_handle_key(TDL_BUTTON_LONG_PRESS_START, NULL);
        }
        return;
    }
    if ((ev->id == 4 || ev->id == 5) && ev->type == KI_EVT_KEY_UP) {
        if (s_talking) {
            s_talking = false;
            set_foot(KI_TR("识别中…", "Recognizing..."));
            ai_mode_handle_key(TDL_BUTTON_PRESS_UP, NULL);
        }
        return;
    }
}

static void build_chat(void)
{
    s_scr = ki_ui_screen_create();
    ki_ui_status_bar(s_scr, KI_VIEW_CHAT);

    /* Header: avatar, name, state. */
    lv_obj_t *avatar = lv_obj_create(s_scr);
    lv_obj_remove_style_all(avatar);
    lv_obj_set_pos(avatar, 12, KI_STATUS_H + 8);
    lv_obj_set_size(avatar, 24, 24);
    lv_obj_set_style_radius(avatar, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(avatar, ki_col(0x2A2140), 0);
    lv_obj_set_style_bg_opa(avatar, LV_OPA_COVER, 0);

    lv_obj_t *face = lv_obj_create(avatar);
    lv_obj_remove_style_all(face);
    lv_obj_set_size(face, 14, 12);
    lv_obj_set_style_radius(face, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(face, ki_col(KI_C_FUR), 0);
    lv_obj_set_style_bg_opa(face, LV_OPA_COVER, 0);
    lv_obj_center(face);

    s_name = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_name, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_name, ki_col(KI_C_TEXT), 0);
    lv_label_set_text(s_name, KI_TR("Kiro 小狗", "Kiro Dog"));
    lv_obj_set_pos(s_name, 44, KI_STATUS_H + 7);

    s_state = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_state, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_state, ki_col(KI_C_DIM), 0);
    lv_label_set_text(s_state, KI_TR("检测连接…", "Checking..."));
    lv_obj_set_pos(s_state, 44, KI_STATUS_H + 22);

    lv_obj_t *line = lv_obj_create(s_scr);
    lv_obj_remove_style_all(line);
    lv_obj_set_pos(line, 8, KI_STATUS_H + 38);
    lv_obj_set_size(line, KI_SCREEN_W - 16, 1);
    lv_obj_set_style_bg_color(line, ki_col(KI_C_LINE), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);

    s_list = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_list);
    lv_obj_set_pos(s_list, 4, KI_STATUS_H + 42);
    lv_obj_set_size(s_list, KI_SCREEN_W - 8, KI_SCREEN_H - KI_STATUS_H - 42 - 22);
    lv_obj_set_scroll_dir(s_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(s_list, 2, 0);

    /* No fake transcript: this hint disappears with the first real message. */
    s_empty = lv_label_create(s_list);
    lv_obj_set_style_text_font(s_empty, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_empty, ki_col(KI_C_DIM), 0);
    lv_obj_set_width(s_empty, KI_SCREEN_W - 24);
    lv_obj_set_style_text_align(s_empty, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_empty, LV_LABEL_LONG_WRAP);
    lv_label_set_text(s_empty, "还没有对话\n按住 K5 说话，松开发送");

    s_foot = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_foot, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_foot, ki_col(KI_C_DIM), 0);
    lv_label_set_text(s_foot, "按住 K5 说话");
    lv_obj_set_width(s_foot, KI_SCREEN_W);
    lv_obj_set_style_text_align(s_foot, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_foot, 0, KI_SCREEN_H - 18);
}

static KI_VIEW_DESC_T s_desc = {
    .scr      = NULL,
    .title    = "聊天",
    .on_event = chat_on_event,
    .on_enter = chat_on_enter,
    .on_tick  = chat_on_tick,
};

void ki_chat_init(void)
{
    build_chat();
    s_desc.scr = s_scr;
    ki_ui_register(KI_VIEW_CHAT, &s_desc);
}
