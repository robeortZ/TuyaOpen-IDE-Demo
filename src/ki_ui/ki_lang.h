/**
 * @file ki_lang.h
 * @brief Runtime Chinese / English UI language switch (default: Chinese).
 */

#ifndef __KI_LANG_H__
#define __KI_LANG_H__

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    KI_LANG_ZH = 0,
    KI_LANG_EN = 1,
} KI_LANG_E;

void      ki_lang_init(void);
void      ki_lang_set(KI_LANG_E lang);
KI_LANG_E ki_lang_get(void);
void      ki_lang_toggle(void);
bool      ki_lang_is_en(void);

#define KI_TR(zh, en) (ki_lang_is_en() ? (en) : (zh))

#ifdef __cplusplus
}
#endif

#endif /* __KI_LANG_H__ */
