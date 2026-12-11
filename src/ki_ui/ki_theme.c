/**
 * @file ki_theme.c
 * @brief Warm daylight default + soft warm dark palette.
 */

#include "ki_theme.h"

uint32_t KI_C_PURPLE  = 0xE07A3D;
uint32_t KI_C_GREEN   = 0x3CB371;
uint32_t KI_C_YELLOW  = 0xE8B84A;
uint32_t KI_C_RED     = 0xE85A4F;
uint32_t KI_C_BG      = 0xF7F1E8;
uint32_t KI_C_RAIL    = 0xEFE6D9;
uint32_t KI_C_CARD    = 0xFFFFFF;
uint32_t KI_C_RAIL2   = 0xE8DFD0;
uint32_t KI_C_LINE    = 0xE0D5C4;
uint32_t KI_C_TEXT    = 0x2C2416;
uint32_t KI_C_DIM     = 0x8A7B6A;
uint32_t KI_C_FUR     = 0xF2A65A;
uint32_t KI_C_SEL     = 0xF3E0D0;
uint32_t KI_C_STATUS  = 0xE8955A;
uint32_t KI_C_USER_BUB = 0xD8F0E0;
uint32_t KI_C_USER_TXT = 0x1E4A32;
uint32_t KI_C_HEAD    = 0xDCEFE2;
uint32_t KI_C_HEAD_TXT = 0x1D4A33;
uint32_t KI_C_PANEL   = 0xEFE6D6;

static KI_THEME_MODE_E s_mode = KI_THEME_LIGHT;
static volatile int8_t s_req  = -1; /* -1 none, 0 light, 1 dark, 2 toggle */

static void apply_light(void)
{
    KI_C_PURPLE   = 0xE07A3D;
    KI_C_GREEN    = 0x3CB371;
    KI_C_YELLOW   = 0xE8B84A;
    KI_C_RED      = 0xE85A4F;
    KI_C_BG       = 0xF7F1E8;
    KI_C_RAIL     = 0xEFE6D9;
    KI_C_CARD     = 0xFFFFFF;
    KI_C_RAIL2    = 0xE8DFD0;
    KI_C_LINE     = 0xE0D5C4;
    KI_C_TEXT     = 0x2C2416;
    KI_C_DIM      = 0x8A7B6A;
    KI_C_FUR      = 0xF2A65A;
    KI_C_SEL      = 0xF3E0D0;
    KI_C_STATUS   = 0xE8955A;
    KI_C_USER_BUB = 0xD8F0E0;
    KI_C_USER_TXT = 0x1E4A32;
    KI_C_HEAD     = 0xDCEFE2;
    KI_C_HEAD_TXT = 0x1D4A33;
    KI_C_PANEL    = 0xEFE6D6;
}

static void apply_dark(void)
{
    /* Warm dark — brown/umber, not blue-black night. */
    KI_C_PURPLE   = 0xE8955A;
    KI_C_GREEN    = 0x4AD68A;
    KI_C_YELLOW   = 0xF0C45A;
    KI_C_RED      = 0xFF6B5A;
    KI_C_BG       = 0x1A1612;
    KI_C_RAIL     = 0x221C18;
    KI_C_CARD     = 0x2A241F;
    KI_C_RAIL2    = 0x26201B;
    KI_C_LINE     = 0x3A322C;
    KI_C_TEXT     = 0xF3EDE4;
    KI_C_DIM      = 0xA89888;
    KI_C_FUR      = 0xF2A65A;
    KI_C_SEL      = 0x3A2C22;
    KI_C_STATUS   = 0xC47840;
    KI_C_USER_BUB = 0x2F5C3F;
    KI_C_USER_TXT = 0xEAF7EE;
    KI_C_HEAD     = 0x27392D;
    KI_C_HEAD_TXT = 0xEAF7EE;
    KI_C_PANEL    = 0x1B1512;
}

void ki_theme_init(void)
{
    s_mode = KI_THEME_LIGHT;
    apply_light();
}

void ki_theme_set_mode(KI_THEME_MODE_E mode)
{
    s_mode = (mode == KI_THEME_DARK) ? KI_THEME_DARK : KI_THEME_LIGHT;
    if (s_mode == KI_THEME_DARK) {
        apply_dark();
    } else {
        apply_light();
    }
}

KI_THEME_MODE_E ki_theme_get_mode(void)
{
    return s_mode;
}

void ki_theme_toggle(void)
{
    ki_theme_set_mode(s_mode == KI_THEME_DARK ? KI_THEME_LIGHT : KI_THEME_DARK);
}

bool ki_theme_is_dark(void)
{
    return s_mode == KI_THEME_DARK;
}

void ki_theme_request(KI_THEME_MODE_E mode)
{
    s_req = (int8_t)mode;
}

void ki_theme_request_toggle(void)
{
    s_req = 2;
}

bool ki_theme_poll_request(void)
{
    int8_t r = s_req;
    if (r < 0) {
        return false;
    }
    s_req = -1;
    if (r == 2) {
        ki_theme_toggle();
    } else {
        ki_theme_set_mode((KI_THEME_MODE_E)r);
    }
    return true;
}
