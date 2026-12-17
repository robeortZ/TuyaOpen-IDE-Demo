/**
 * @file ki_lang.c
 * @brief Runtime Chinese / English language preference persisted in KV.
 */

#include "ki_lang.h"

#if !(defined(KI_QIANWEN_DEMO) && (KI_QIANWEN_DEMO >= 1))
#include "tal_api.h"
#endif

#define KI_KV_LANG "ki_lang"

static KI_LANG_E s_lang = KI_LANG_ZH;

void ki_lang_init(void)
{
    s_lang = KI_LANG_ZH;
#if !(defined(KI_QIANWEN_DEMO) && (KI_QIANWEN_DEMO >= 1))
    uint8_t *kv = NULL;
    size_t   kn = 0;
    if (tal_kv_get(KI_KV_LANG, &kv, &kn) == OPRT_OK && kv && kn >= 1) {
        s_lang = (kv[0] == (uint8_t)KI_LANG_EN) ? KI_LANG_EN : KI_LANG_ZH;
        tal_kv_free(kv);
    }
#endif
}

void ki_lang_set(KI_LANG_E lang)
{
    s_lang = (lang == KI_LANG_EN) ? KI_LANG_EN : KI_LANG_ZH;
#if !(defined(KI_QIANWEN_DEMO) && (KI_QIANWEN_DEMO >= 1))
    uint8_t v = (uint8_t)s_lang;
    (void)tal_kv_set(KI_KV_LANG, &v, 1);
#endif
}

KI_LANG_E ki_lang_get(void)
{
    return s_lang;
}

void ki_lang_toggle(void)
{
    ki_lang_set(s_lang == KI_LANG_EN ? KI_LANG_ZH : KI_LANG_EN);
}

bool ki_lang_is_en(void)
{
    return s_lang == KI_LANG_EN;
}
