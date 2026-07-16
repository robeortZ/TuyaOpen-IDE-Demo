/**
 * @file app_pixel_scroll_text.h
 * @brief Scrolling rainbow text effect for the pixel matrix
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_PIXEL_SCROLL_TEXT_H__
#define __APP_PIXEL_SCROLL_TEXT_H__

#include "tuya_cloud_types.h"
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Max UTF-8 bytes for one scrolling message (ASCII + Chinese subset). */
#define APP_PIXEL_SCROLL_TEXT_MAX_LEN 96u

/**
 * @brief Show scrolling text on the pixel matrix (mode 0)
 * @param[in] text UTF-8 text; printable ASCII and built-in Chinese glyphs
 * @return OPRT_OK on success, OPRT_INVALID_PARM if empty after sanitization
 */
OPERATE_RET app_pixel_scroll_text_show(const char *text);

/**
 * @brief Try to parse a voice/ASR utterance into display text
 * @param[in] asr_utf8 ASR result string
 * @param[out] out display text buffer
 * @param[in] out_len output buffer size
 * @return true if utterance matches a display-on-screen command
 */
bool app_pixel_scroll_text_parse_asr_command(const char *asr_utf8, char *out, size_t out_len);

/**
 * @brief Parse ASR display intent and show scrolling text immediately
 * @param[in] asr_utf8 ASR result string
 * @return OPRT_OK if displayed, OPRT_COM_ERROR if not a display command
 */
OPERATE_RET app_pixel_scroll_text_handle_asr(const char *asr_utf8);

/**
 * @brief Try to handle an AI skill JSON payload for screen text display
 * @param[in] root skill JSON root object
 * @return OPRT_OK if handled, OPRT_COM_ERROR if not a display skill
 */
OPERATE_RET app_pixel_scroll_text_try_skill(cJSON *root);

/**
 * @brief Show the default boot welcome scrolling text
 * @return OPRT_OK on success
 */
OPERATE_RET app_pixel_scroll_text_show_default(void);

/**
 * @brief Render one frame of the scrolling text effect
 * @return none
 * @note Call from the pixel animation task only
 */
void app_pixel_scroll_text_render(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_PIXEL_SCROLL_TEXT_H__ */
