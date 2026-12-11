/* Minimal AI mode stub for the host UI harness. */
#ifndef __AI_MANAGE_MODE_H__
#define __AI_MANAGE_MODE_H__

typedef enum {
    TDL_BUTTON_PRESS_SINGLE_CLICK = 0,
    TDL_BUTTON_LONG_PRESS_START,
    TDL_BUTTON_PRESS_UP,
} TDL_BUTTON_TOUCH_EVENT_E;

int ai_mode_handle_key(TDL_BUTTON_TOUCH_EVENT_E event, void *arg);

#endif
