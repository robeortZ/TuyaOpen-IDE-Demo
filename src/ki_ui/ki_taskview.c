/**
 * @file ki_taskview.c
 * @brief 千问办公 session detail: the session header plus a conversation.
 *
 * Opening the screen clears the home green dot (confirmed design: "打开详情即
 * 已读"). Holding K5 records a question; the ASR text of that hold goes to
 * 千问办公 through the BFF and only the office answer is shown here - the Tuya
 * agent's reply and TTS are cancelled by the app while this screen owns the
 * microphone.
 */

#include <stdio.h>
#include <string.h>

#include "ki_ui.h"
#include "ki_theme.h"
#include "ki_lang.h"
#include "ki_md.h"
#include "ki_tasks.h"
#include "ki_qianwen.h"
#include "ai_manage_mode.h"


#define KI_CARD_X 8
#define KI_CARD_Y (KI_STATUS_H + 4)
#define KI_CARD_W 304
#define KI_CARD_H 190

/* Two backgrounds: the title sits on a soft green band, the bubbles sit in a
 * warm beige well. Same-coloured title and answer boxes made the screen read
 * as one flat card. */
#define KI_HEAD_H 44
#define KI_CONV_X 5
#define KI_CONV_Y (KI_HEAD_H + 3)
#define KI_CONV_W (KI_CARD_W - 2 * KI_CONV_X)
#define KI_CONV_H (KI_CARD_H - KI_CONV_Y - 6)
#define KI_CONV_PAD 5
/* Rows stop short of the right edge so the thumb never covers a bubble. */
#define KI_CONV_INNER_W (KI_CONV_W - 2 * KI_CONV_PAD - 8)

#define KI_CONV_STEP 34 /* px per encoder detent */
#define KI_HINT_IDLE KI_TR("按住 K5 提问 · 旋钮翻看 · K1 返回", "Hold K5 Ask · Knob Scroll · K1 Back")

#define BUBBLE_MAX_W 246

static lv_obj_t *s_scr;
static lv_obj_t *s_card;
static lv_obj_t *s_head;
static lv_obj_t *s_line;
static lv_obj_t *s_thumb;
static lv_obj_t *s_name;
static lv_obj_t *s_meta;
static lv_obj_t *s_pill;
static lv_obj_t *s_pill_spin;
static lv_obj_t *s_pill_label;
static lv_obj_t *s_conv;
static lv_obj_t *s_hint;

static int          s_index = -1;
static int          s_seeded = -1;
static char         s_seeded_id[KI_QW_ID_LEN];
static uint32_t     s_seen_hist_ver;
static ki_qw_turn_t s_hist;
static uint8_t      s_last_state;
static lv_obj_t *s_status;   /* "正在聆听 / 识别中" row */
static lv_obj_t *s_thinking; /* pending answer row */
static bool      s_ptt;
static bool      s_wait_asr;
static uint32_t  s_wait_deadline;
static uint32_t  s_ask_start; /* when the current question was sent, 0 = idle */
static uint32_t  s_think_sec; /* seconds already shown in the pending row */
static uint32_t  s_hint_until; /* temporary hint text expires */
static int32_t   s_thumb_y = -1;
static int32_t   s_thumb_h = -1;

/* ---- scrolling ---- */

static void scroll_thumb_update(void)
{
    if (s_thumb == NULL || s_conv == NULL) {
        return;
    }

    int32_t view   = KI_CONV_H - 2 * KI_CONV_PAD;
    int32_t top    = lv_obj_get_scroll_top(s_conv);
    int32_t bottom = lv_obj_get_scroll_bottom(s_conv);
    int32_t span   = top + bottom;

    if (span <= 2) {
        if (s_thumb_h != -1) {
            s_thumb_h = -1;
            s_thumb_y = -1;
            lv_obj_add_flag(s_thumb, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    int32_t h = view * view / (view + span);
    if (h < 20) {
        h = 20;
    }
    if (h > view) {
        h = view;
    }
    int32_t y = KI_CONV_Y + KI_CONV_PAD + (view - h) * top / span;

    if (h != s_thumb_h || y != s_thumb_y) {
        s_thumb_h = h;
        s_thumb_y = y;
        lv_obj_set_y(s_thumb, y);
        lv_obj_set_height(s_thumb, h);
        lv_obj_clear_flag(s_thumb, LV_OBJ_FLAG_HIDDEN);
    }
}

static void conv_scroll(int8_t delta)
{
    if (s_conv == NULL || delta == 0) {
        return;
    }
    /* Positive delta = content moves down = older messages come into view.
     * Same direction as the plain chat screen, so the knob feels identical. */
    int32_t dy = (delta > 0) ? KI_CONV_STEP : -KI_CONV_STEP;
    lv_obj_scroll_by_bounded(s_conv, 0, dy, LV_ANIM_OFF);
    scroll_thumb_update();
}

/* Is the reader already at the newest line? Answers then keep following the
 * tail; a reader who scrolled up is not yanked away from the history. */
static bool conv_at_end(void)
{
    return s_conv == NULL || lv_obj_get_scroll_bottom(s_conv) <= 2;
}

static void conv_to_end(void)
{
    if (s_conv == NULL) {
        return;
    }
    lv_obj_scroll_by_bounded(s_conv, 0, -4096, LV_ANIM_OFF);
    scroll_thumb_update();
}

static void hint_idle(void)
{
    if (s_hint) {
        lv_label_set_text(s_hint, KI_HINT_IDLE);
    }
}

static void hint_flash(const char *text, uint32_t hold_ms)
{
    if (s_hint == NULL) {
        return;
    }
    lv_label_set_text(s_hint, text);
    s_hint_until = lv_tick_get() + hold_ms;
}

/* ---- conversation bubbles ---- */

static lv_obj_t *bubble_row(void)
{
    lv_obj_t *row = lv_obj_create(s_conv);
    lv_obj_remove_style_all(row);
    lv_obj_set_width(row, KI_CONV_INNER_W);
    lv_obj_set_height(row, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_bottom(row, 4, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    return row;
}

static lv_obj_t *bubble_label(lv_obj_t *row, const char *text, bool user)
{
    lv_obj_t *l = lv_label_create(row);
    /* Question/answer text is arbitrary (ASR + model output), so it needs the
     * 12 px face that carries the full GB2312 set. */
    lv_obj_set_style_text_font(l, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(l, ki_col(user ? KI_C_USER_TXT : KI_C_TEXT), 0);
    lv_obj_set_style_text_line_space(l, 1, 0);
    lv_obj_set_style_bg_color(l, ki_col(user ? KI_C_USER_BUB : KI_C_CARD), 0);
    lv_obj_set_style_bg_opa(l, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(l, 8, 0);
    lv_obj_set_style_pad_all(l, 5, 0);
    lv_obj_set_style_pad_hor(l, 7, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(l, BUBBLE_MAX_W, 0);
    lv_label_set_text(l, text);
    lv_obj_align(l, user ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT, 0, 0);
    return l;
}

static lv_obj_t *bubble_add(const char *text, bool user)
{
    bool tail = conv_at_end();
    lv_obj_t *row = bubble_row();
    bubble_label(row, text, user);
    lv_obj_update_layout(s_conv); /* the new row's height is needed to scroll */
    if (tail) {
        lv_obj_scroll_to_view(row, LV_ANIM_OFF);
    }
    scroll_thumb_update();
    return row;
}

static void bubble_remove(lv_obj_t *row)
{
    if (row) {
        lv_obj_delete(row);
    }
}

/* Longest line in bytes * 7 px is close enough for CJK (3 bytes / 18 px) and
 * keeps one-line answers from stretching into a full-width card. */
static int md_guess_width(const char *md)
{
    int best = 0;
    int cur  = 0;
    for (const char *p = md; p && *p; p++) {
        if (*p == '\n') {
            if (cur > best) {
                best = cur;
            }
            cur = 0;
        } else if (*p != '\r') {
            cur++;
        }
    }
    if (cur > best) {
        best = cur;
    }
    int w = best * 7;
    if (w < 96) {
        w = 96;
    }
    if (w > BUBBLE_MAX_W) {
        w = BUBBLE_MAX_W;
    }
    return w;
}

/* 千问办公 answers arrive as Markdown; render them block by block inside a
 * card so the bubble keeps a single background behind every visual line. */
static lv_obj_t *bubble_md(const char *text, uint32_t color)
{
    bool tail = conv_at_end();
    lv_obj_t *row = bubble_row();
    lv_obj_set_width(row, md_guess_width(text));
    lv_obj_set_style_bg_color(row, ki_col(KI_C_CARD), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(row, 8, 0);
    lv_obj_set_style_pad_all(row, 6, 0);
    lv_obj_set_style_pad_hor(row, 8, 0);
    lv_obj_set_style_pad_row(row, 1, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    ki_md_render(row, text, KI_FONT_BODY, color);

    lv_obj_update_layout(s_conv);

    if (!tail) {
        /* The reader is somewhere in the history: do not move the viewport,
         * just say that something new arrived at the bottom. */
        hint_flash(KI_TR("新答复已到 · 旋钮向下翻看", "New reply · Scroll down"), 6000);
        scroll_thumb_update();
        return row;
    }

    /* A report is taller than the conversation box. LVGL's scroll_to_view
     * aligns a too-tall child to its end, which would drop the reader into the
     * last bullet, so scroll to the row's own content offset (heading). */
    if (lv_obj_get_height(row) > lv_obj_get_height(s_conv)) {
        int32_t y = lv_obj_get_y(row) - lv_obj_get_y(s_conv) - KI_CONV_PAD +
                    lv_obj_get_scroll_top(s_conv);
        lv_obj_scroll_to_y(s_conv, y, LV_ANIM_OFF);
    } else {
        lv_obj_scroll_to_view(row, LV_ANIM_OFF);
    }
    scroll_thumb_update();
    return row;
}

static void status_show(const char *text)
{
    if (s_status) {
        bubble_remove(s_status);
    }
    s_status = bubble_add(text, false);
    /* Local chrome string: use the small face, it is not covered by GB2312 L1. */
    lv_obj_set_style_text_font(lv_obj_get_child(s_status, 0), KI_FONT_SMALL, 0);
    /* Yellow on the beige well was washed out; the accent reads at both modes. */
    lv_obj_set_style_text_color(lv_obj_get_child(s_status, 0), ki_col(KI_C_PURPLE), 0);
}

static void status_clear(void)
{
    if (s_status) {
        bubble_remove(s_status);
        s_status = NULL;
    }
}

/* ---- header ---- */

static void render_header(void)
{
    const ki_task_t *t = ki_tasks_get(s_index);
    if (t == NULL) {
        return;
    }
    s_last_state = t->state;

    bool running = (t->state == KI_TASK_RUNNING);

    lv_label_set_text(s_name, t->name);

    char meta[128];
    const char *tail = running ? "" : (t->time[0] ? t->time : KI_TR("已完成", "Done"));
    if (t->agent[0]) {
        snprintf(meta, sizeof(meta), "%s · %s%s%s", KI_TR("千问办公", "Qwen"), t->agent,
                 tail[0] ? " · " : "", tail);
    } else {
        snprintf(meta, sizeof(meta), "%s%s%s", KI_TR("千问办公", "Qwen"), tail[0] ? " · " : "", tail);
    }
    lv_label_set_text(s_meta, meta);

    if (running) {
        lv_obj_clear_flag(s_pill, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_pill_label, KI_TR("处理中", "Running"));
    } else {
        lv_obj_add_flag(s_pill, LV_OBJ_FLAG_HIDDEN);
    }
}

static void seed_conversation(void)
{
    lv_obj_clean(s_conv);
    s_status        = NULL;
    s_thinking      = NULL;
    s_ask_start     = 0;
    s_think_sec     = 0;
    s_thumb_y       = -1;
    s_thumb_h       = -1;
    s_seen_hist_ver = ki_qianwen_history_version();

    const ki_task_t *t = ki_tasks_get(s_index);
    if (t) {
        snprintf(s_seeded_id, sizeof(s_seeded_id), "%s", t->id);
    } else {
        s_seeded_id[0] = '\0';
    }

    bool has_hist = t && ki_qianwen_get_history(t->id, &s_hist) &&
                    (s_hist.q[0] || s_hist.a[0] || s_hist.running);
    bool busy     = t && ki_qianwen_session_busy(t->id);

    if (has_hist) {
        if (s_hist.q[0]) {
            bubble_add(s_hist.q, true);
        }
        if (s_hist.a[0]) {
            bubble_md(s_hist.a, KI_C_TEXT);
        }
        if (s_hist.running || busy) {
            s_thinking  = bubble_add(KI_TR("千问办公处理中…", "Qwen is thinking..."), false);
            s_ask_start = lv_tick_get();
            s_think_sec = 0;
            lv_obj_set_style_text_color(lv_obj_get_child(s_thinking, 0), ki_col(KI_C_DIM), 0);
        }
    } else if (t && t->summary[0]) {
        bubble_md(t->summary, KI_C_TEXT);
    } else {
        bubble_add(KI_TR("按住 K5 说出你的问题，千问办公的结果会显示在这里。",
                         "Hold K5 to ask a question. Qwen's reply will appear here."),
                   false);
    }
    s_seeded = s_index;
}

/* ---- voice ---- */

static void voice_start(void)
{
    if (s_ptt || s_index < 0) {
        return;
    }
    s_ptt = true;
    status_show(KI_TR("正在聆听… 松开发送", "Listening... Release to send"));
    ki_ui_office_listen(true);
    /* HOLD mode: the 700 ms long press enters LISTEN; release ends capture. */
    ki_ui_ensure_hold_mode();
    ai_mode_handle_key(TDL_BUTTON_LONG_PRESS_START, NULL);
}

/* send = release ended the question (PRESS_UP uploads + sends);
 * !send = the screen is leaving, cancel the capture instead (HOLD's
 * single-click stops players, resets input, breaks the cloud chat). */
static void voice_stop(bool send)
{
    if (!s_ptt) {
        return;
    }
    s_ptt           = false;
    s_wait_asr      = send;
    s_wait_deadline = lv_tick_get() + 8000U;
    if (send) {
        status_show(KI_TR("识别中…", "Recognizing..."));
        /* Release ends the HOLD capture: drains the mic buffer and sends
         * AI_EVENT_END so the cloud finalises the ASR. */
        ai_mode_handle_key(TDL_BUTTON_PRESS_UP, NULL);
        /* Keep the office route armed until the cloud answers the ASR. */
        ki_ui_office_listen(true);
    } else {
        ai_mode_handle_key(TDL_BUTTON_PRESS_SINGLE_CLICK, NULL);
        ki_ui_office_listen(false);
    }
}

void ki_taskview_voice_text(const char *text)
{
    if (s_index < 0 || text == NULL || !text[0]) {
        return;
    }
    s_wait_asr = false;
    status_clear();
    bubble_add(text, true);
    conv_to_end(); /* the reader's own question is always worth showing */

    const ki_task_t *t = ki_tasks_get(s_index);
    ki_qianwen_ask(t ? t->id : "", text, (uint16_t)strlen(text));

    s_thinking  = bubble_add(KI_TR("千问办公处理中…", "Qwen is thinking..."), false);
    s_ask_start = lv_tick_get();
    s_think_sec = 0;
    lv_obj_set_style_text_color(lv_obj_get_child(s_thinking, 0), ki_col(KI_C_DIM), 0);
    ki_ui_office_listen(false);
}

void ki_taskview_voice_answer(const char *text, bool ok)
{
    if (s_thinking) {
        lv_obj_delete(s_thinking);
        s_thinking = NULL;
    }
    s_ask_start     = 0;
    s_seen_hist_ver = ki_qianwen_history_version();
    if (text == NULL || !text[0]) {
        return;
    }
    bubble_md(text, ok ? KI_C_TEXT : KI_C_RED);
}

bool ki_taskview_voice_busy(void)
{
    return s_ptt || s_wait_asr;
}

/* ---- view ---- */

/* Palette is read at build time by ki_theme's KI_C_* variables, so a theme
 * switch has to restate the chrome colours. */
static void apply_colors(void)
{
    if (s_scr == NULL) {
        return;
    }
    lv_obj_set_style_bg_color(s_card, ki_col(KI_C_CARD), 0);
    lv_obj_set_style_border_color(s_card, ki_col(KI_C_LINE), 0);
    lv_obj_set_style_bg_color(s_head, ki_col(KI_C_HEAD), 0);
    lv_obj_set_style_bg_color(s_line, ki_col(KI_C_LINE), 0);
    lv_obj_set_style_bg_color(s_conv, ki_col(KI_C_PANEL), 0);
    lv_obj_set_style_bg_color(s_thumb, ki_col(KI_C_DIM), 0);
    lv_obj_set_style_text_color(s_name, ki_col(KI_C_HEAD_TXT), 0);
    lv_obj_set_style_text_color(s_meta, ki_col(KI_C_DIM), 0);
    lv_obj_set_style_text_color(s_hint, ki_col(KI_C_DIM), 0);
    lv_obj_set_style_text_color(s_pill_label, ki_col(KI_C_PURPLE), 0);
    lv_obj_set_style_arc_color(s_pill_spin, ki_col(KI_C_LINE), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_pill_spin, ki_col(KI_C_PURPLE), LV_PART_INDICATOR);
    s_thumb_y = -1;
    s_thumb_h = -1;
}

static void taskview_on_enter(void)
{
    apply_colors();
    render_header();
    const ki_task_t *t = ki_tasks_get(s_index);
    bool same = t && s_seeded_id[0] && strcmp(s_seeded_id, t->id) == 0;
    if (!same || s_seen_hist_ver != ki_qianwen_history_version()) {
        seed_conversation();
    }
    s_hint_until = 0;
    hint_idle();
    scroll_thumb_update();
}

static void taskview_on_tick(uint32_t now)
{
    scroll_thumb_update();

    if (s_hint_until && (int32_t)(now - s_hint_until) > 0) {
        s_hint_until = 0;
        hint_idle();
    }

    const ki_task_t *t = ki_tasks_get(s_index);
    if (t && t->state != s_last_state) {
        render_header();
        if (t->state == KI_TASK_DONE) {
            ki_qianwen_fetch_history(t->id);
        }
    }

    uint32_t hv = ki_qianwen_history_version();
    if (t && hv != s_seen_hist_ver && !s_ptt && !s_wait_asr) {
        s_seen_hist_ver = hv;
        bool has = ki_qianwen_get_history(t->id, &s_hist);
        /* Avoid wiping an in-flight local "处理中" bubble before the answer lands. */
        if (has && (s_hist.a[0] || (!s_thinking && (s_hist.q[0] || s_hist.running)))) {
            seed_conversation();
        }
    }

    if (s_wait_asr && (int32_t)(now - s_wait_deadline) > 0) {
        s_wait_asr = false;
        status_clear();
        ki_ui_office_listen(false);
        bubble_add(KI_TR("没有听清，请按住 K5 再说一次。", "Didn't catch that. Hold K5 to try again."), false);
    }

    /* A 千问办公 task can run for a minute; keep the pending row honest so the
     * screen never looks frozen while the answer is still being fetched. */
    if (s_thinking && s_ask_start) {
        uint32_t sec = (now - s_ask_start) / 1000U;
        if (sec >= 4 && sec != s_think_sec) {
            char buf[48];
            s_think_sec = sec;
            snprintf(buf, sizeof(buf), KI_TR("千问办公处理中… %us", "Thinking... %us"), (unsigned)sec);
            lv_label_set_text(lv_obj_get_child(s_thinking, 0), buf);
        }
    }
}

static void taskview_on_event(const KI_EVENT_T *ev)
{
    /* Encoder rotation walks the conversation: answers are reports, far taller
     * than the well, so the history has to be reachable without a new gesture. */
    if (ev->type == KI_EVT_ENCODER) {
        conv_scroll(ev->delta);
        return;
    }

    if (ev->type == KI_EVT_KEY_LONG && ev->id == KI_EVT_ID_ENC) {
        voice_stop(false);
        ki_ui_show(KI_VIEW_DOCK);
        return;
    }
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == KI_EVT_ID_ENC) {
        voice_stop(false);
        ki_ui_show(KI_VIEW_HOME);
        return;
    }

    /* K1 is the global back key: task detail -> home. */
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == 0) {
        voice_stop(false);
        ki_ui_show(KI_VIEW_HOME);
        return;
    }
    /* K6 is the global confirm key: re-open the selected session (refresh). */
    if (ev->type == KI_EVT_KEY_DOWN && ev->id == 5) {
        if (s_index >= 0) {
            const ki_task_t *t = ki_tasks_get(s_index);
            if (t) {
                ki_qianwen_fetch_history(t->id);
            }
            seed_conversation();
            render_header();
        }
        return;
    }

    /* K5 is the voice key on the real board (physical key 5, index 4).
     * Push-to-talk: start on the long-press event, send on release. */
    if (ev->id == 4) {
        if (ev->type == KI_EVT_KEY_LONG) {
            voice_start();
        } else if (ev->type == KI_EVT_KEY_UP) {
            voice_stop(true);
        }
    }
    /* Other keys belong to the dog on the home screen. */
}

void ki_taskview_open(int index)
{
    if (index < 0 || index >= KI_TASK_MAX) {
        return;
    }
    s_index    = index;
    s_ptt      = false;
    s_wait_asr = false;
    ki_tasks_open(index); /* clear the green dot the moment it is opened */
    const ki_task_t *t = ki_tasks_get(index);
    if (t) {
        ki_qianwen_fetch_history(t->id);
    }
    if (s_scr) {
        render_header();
        bool same = t && s_seeded_id[0] && strcmp(s_seeded_id, t->id) == 0;
        if (!same || s_seen_hist_ver != ki_qianwen_history_version()) {
            seed_conversation();
        }
    }
}

static void build(void)
{
    s_scr = ki_ui_screen_create();
    ki_ui_status_bar(s_scr, KI_VIEW_TASK);

    s_card = ki_ui_card(s_scr, KI_CARD_X, KI_CARD_Y, KI_CARD_W, KI_CARD_H, KI_C_CARD, KI_C_LINE);
    /* The band keeps square bottom corners; clip_corner lets the card's own
     * rounded top cut it. */
    lv_obj_set_style_clip_corner(s_card, true, 0);

    s_head = lv_obj_create(s_card);
    lv_obj_remove_style_all(s_head);
    lv_obj_set_pos(s_head, 0, 0);
    lv_obj_set_size(s_head, KI_CARD_W, KI_HEAD_H);
    lv_obj_set_style_bg_color(s_head, ki_col(KI_C_HEAD), 0);
    lv_obj_set_style_bg_opa(s_head, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_head, LV_OBJ_FLAG_SCROLLABLE);

    s_line = lv_obj_create(s_card);
    lv_obj_remove_style_all(s_line);
    lv_obj_set_pos(s_line, 0, KI_HEAD_H);
    lv_obj_set_size(s_line, KI_CARD_W, 1);
    lv_obj_set_style_bg_color(s_line, ki_col(KI_C_LINE), 0);
    lv_obj_set_style_bg_opa(s_line, LV_OPA_COVER, 0);

    s_pill = lv_obj_create(s_card);
    lv_obj_remove_style_all(s_pill);
    lv_obj_set_pos(s_pill, 206, 5);
    lv_obj_set_size(s_pill, 92, 14);
    lv_obj_set_style_bg_opa(s_pill, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(s_pill, LV_OBJ_FLAG_SCROLLABLE);

    s_pill_spin = lv_spinner_create(s_pill);
    lv_obj_set_size(s_pill_spin, 10, 10);
    lv_obj_set_pos(s_pill_spin, 0, 2);
    lv_obj_set_style_arc_width(s_pill_spin, 2, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_pill_spin, 2, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_pill_spin, ki_col(KI_C_LINE), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_pill_spin, ki_col(KI_C_PURPLE), LV_PART_INDICATOR);
    lv_spinner_set_anim_params(s_pill_spin, 900, 60);

    s_pill_label = lv_label_create(s_pill);
    lv_obj_set_style_text_font(s_pill_label, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_pill_label, ki_col(KI_C_PURPLE), 0);
    lv_label_set_text(s_pill_label, "处理中");
    lv_obj_set_pos(s_pill_label, 14, 0);

    /* Title on the green band: dark green on light, light green on dark. */
    s_name = lv_label_create(s_card);
    lv_obj_set_style_text_font(s_name, KI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_name, ki_col(KI_C_HEAD_TXT), 0);
    lv_label_set_long_mode(s_name, LV_LABEL_LONG_DOT);
    lv_obj_set_width(s_name, 186); /* keep clear of the 处理中 pill at x=206 */
    lv_obj_set_pos(s_name, 10, 5);

    s_meta = lv_label_create(s_card);
    lv_obj_set_style_text_font(s_meta, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_meta, ki_col(KI_C_DIM), 0);
    lv_obj_set_pos(s_meta, 10, 25);

    s_conv = lv_obj_create(s_card);
    lv_obj_remove_style_all(s_conv);
    lv_obj_set_pos(s_conv, KI_CONV_X, KI_CONV_Y);
    lv_obj_set_size(s_conv, KI_CONV_W, KI_CONV_H);
    lv_obj_set_scroll_dir(s_conv, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_conv, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_color(s_conv, ki_col(KI_C_PANEL), 0);
    lv_obj_set_style_bg_opa(s_conv, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_conv, 6, 0);
    lv_obj_set_style_pad_all(s_conv, KI_CONV_PAD, 0);
    lv_obj_set_style_pad_row(s_conv, 0, 0);
    lv_obj_set_flex_flow(s_conv, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_conv, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    /* Thin "you are here" thumb: without it a knob-only scroll is invisible. */
    s_thumb = lv_obj_create(s_card);
    lv_obj_remove_style_all(s_thumb);
    lv_obj_set_pos(s_thumb, KI_CARD_W - 12, KI_CONV_Y);
    lv_obj_set_size(s_thumb, 3, 20);
    lv_obj_set_style_bg_color(s_thumb, ki_col(KI_C_DIM), 0);
    lv_obj_set_style_bg_opa(s_thumb, LV_OPA_60, 0);
    lv_obj_set_style_radius(s_thumb, LV_RADIUS_CIRCLE, 0);
    lv_obj_clear_flag(s_thumb, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_thumb, LV_OBJ_FLAG_HIDDEN);

    s_hint = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_hint, KI_FONT_SMALL, 0);
    lv_obj_set_style_text_color(s_hint, ki_col(KI_C_DIM), 0);
    lv_label_set_text(s_hint, KI_HINT_IDLE);
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_MID, 0, -4);
}

static KI_VIEW_DESC_T s_desc = {
    .scr      = NULL,
    .title    = "任务详情",
    .on_event = taskview_on_event,
    .on_enter = taskview_on_enter,
    .on_tick  = taskview_on_tick,
};

void ki_taskview_init(void)
{
    build();
    s_desc.scr = s_scr;
    ki_ui_register(KI_VIEW_TASK, &s_desc);
}
