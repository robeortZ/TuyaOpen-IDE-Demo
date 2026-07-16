#include "tal_api.h"
#include "tkl_output.h"
#include "tal_cli.h"
#include "cJSON.h"
#include "netmgr.h"
#include "tuya_config.h"
#include "tuya_iot.h"
#include "tuya_iot_dp.h"
#include "tuya_authorize.h"
#include "board_com_api.h"
#include "board_pixel_api.h"
#include "board_buzzer_api.h"
#include "board_bmi220_api.h"
#include "tdl_button_manage.h"
#include "app_chat_bot.h"
#include "app_pixel_picture.h"
#include "app_pixel_slideshow.h"
#include "app_pixel_anim.h"
#include "app_pixel_gravity.h"
#include "app_pixel_idle.h"
#include "app_pixel_scroll_text.h"
#include "reset_netcfg.h"
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include "pixel_art/pixel_art_types.h"
#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
#include "netconn_wifi.h"
#endif
#if defined(ENABLE_LIBLWIP) && (ENABLE_LIBLWIP == 1)
#include "lwip_init.h"
#endif
#if defined(ENABLE_COMP_AI_AUDIO) && (ENABLE_COMP_AI_AUDIO == 1)
#include "ai_audio_player.h"
#endif
#include "pixel_art/resource/laughing_cat.h"
#include "pixel_art/resource/rolling_cat.h"
#include "pixel_art/resource/super_mario_kart_mario.h"
#include "pixel_art/resource/cute_cat_white.h"
#include "pixel_art/resource/smallbwop_bwop.h"
#include "pixel_art/resource/wander.h"
#include "pixel_art/resource/Italian_Beach.h"
#include "pixel_art/resource/Italian_Pixel_Art.h"
#include "pixel_art/resource/Nintendo_Mario.h"
#include "pixel_art/resource/Cat_Meme.h"

/***********************************************************
************************macro define************************
***********************************************************/

#define LED_PIXELS_TOTAL_NUM 1027
#define COLOR_RESOLUTION     1000u
#define BRIGHTNESS           0.05f // 10% brightness

/***********************************************************
***********************variable define**********************
***********************************************************/

static TDL_BUTTON_HANDLE g_button_a_handle = NULL;
static TDL_BUTTON_HANDLE g_button_b_handle = NULL;

static tuya_iot_client_t g_ai_client;
static tuya_iot_license_t g_license;

static PIXEL_HANDLE_T g_pixels_handle = NULL;
static THREAD_HANDLE g_pixels_thrd = NULL;
static volatile uint32_t g_animation_mode = 0;
static volatile bool g_animation_loop = false;
static volatile bool g_animation_running = false;
static volatile uint32_t g_pixel_art_index = 0;

// Pixel art animation registration system
#define MAX_PIXEL_ART_ANIMATIONS 16
static const pixel_art_t *g_registered_pixel_arts[MAX_PIXEL_ART_ANIMATIONS] = {NULL};
static uint32_t g_registered_pixel_art_count = 0;
#define EFFECT_ANIMATION_COUNT 9      // Number of effect animations (0-8)
#define SAND_PHYSICS_MODE      0xFFFF // Special mode for sand physics demo

// Sand physics system
#define MAX_SAND_PARTICLES 512 // 50% of 1024 total pixels
#define SAND_SPAWN_RATE_MS 100 // 10 particles per second (faster feeding)
#define MATRIX_WIDTH       32
#define MATRIX_HEIGHT      32
#define GRAVITY_SCALE      0.5f // Scale factor for gravity from accelerometer

typedef struct {
    float x;         // X position (0-31)
    float y;         // Y position (0-31)
    float vx;        // X velocity
    float vy;        // Y velocity
    uint8_t r, g, b; // Particle color
    bool active;     // Whether particle is active
} sand_particle_t;

static sand_particle_t g_sand_particles[MAX_SAND_PARTICLES];
static uint32_t g_last_sand_spawn_time = 0;
static bmi220_dev_t *g_bmi220_dev = NULL;
static bool g_sand_initialized = false;

/***********************************************************
********************function declaration********************
***********************************************************/

static void buzzer_demo_play_startup_melody(void);
static void pixel_art_register_animation(const pixel_art_t *art);
static void pixel_art_init_registrations(void);
static void buzzer_demo_init_buttons(void);
static void user_event_handler_on(tuya_iot_client_t *client, tuya_event_msg_t *event);
static bool user_network_check(void);
void app_pixel_anim_show_ai_picture(void);

static void pixel_led_animation_task(void *args);
static OPERATE_RET pixel_led_init(void);
static void __breathing_color_effect(void);
static void __running_light_effect(void);
static void __color_wave_effect(void);
static void __2d_wave_effect(void);
static void __snowflake_effect(void);
static void __breathing_circle_effect(void);
static void __ripple_effect(void);
static void __scan_animation_effect(void);
static void __scrolling_text_effect(void);
static void __pixel_art_effect(const pixel_art_t *art);
static void __sand_physics_effect(void);
static void sand_init_particle(sand_particle_t *particle);
static void sand_update_physics(void);
static void sand_render(void);

static void buzzer_button_a_cb(char *name, TDL_BUTTON_TOUCH_EVENT_E event, void *argc);
static void buzzer_button_b_cb(char *name, TDL_BUTTON_TOUCH_EVENT_E event, void *argc);

/**
 * @brief Present framebuffer with gravity rotation applied
 * @return none
 */
static void __pixel_present_fb(void)
{
    app_pixel_idle_overlay_framebuffer(g_animation_mode);
    app_pixel_gravity_fb_present(g_pixels_handle, BRIGHTNESS);
}

/**
 * @brief Set one matrix pixel in the gravity framebuffer
 * @param[in] x matrix x
 * @param[in] y matrix y
 * @param[in] color pixel color
 * @return none
 */
static void __pixel_fb_set_xy(uint32_t x, uint32_t y, const PIXEL_COLOR_T *color)
{
    app_pixel_gravity_fb_set_pixel_color((int16_t)x, (int16_t)y, color, COLOR_RESOLUTION, BRIGHTNESS);
}

/**
 * @brief Set one serpentine LED index in the gravity framebuffer
 * @param[in] led_index led index
 * @param[in] color pixel color
 * @return none
 */
static void __pixel_fb_set_led(uint32_t led_index, const PIXEL_COLOR_T *color)
{
    uint32_t x = 0;
    uint32_t y = 0;

    if (led_index >= (uint32_t)(MATRIX_WIDTH * MATRIX_HEIGHT)) {
        return;
    }

    y = led_index / MATRIX_WIDTH;
    if ((y % 2u) == 0u) {
        x = led_index % MATRIX_WIDTH;
    } else {
        x = MATRIX_WIDTH - 1u - (led_index % MATRIX_WIDTH);
    }
    __pixel_fb_set_xy(x, y, color);
}

/**
 * @brief Fill entire matrix in framebuffer with one color
 * @param[in] color pixel color
 * @return none
 */
static void __pixel_fb_fill(const PIXEL_COLOR_T *color)
{
    uint32_t x = 0;
    uint32_t y = 0;

    for (y = 0; y < MATRIX_HEIGHT; y++) {
        for (x = 0; x < MATRIX_WIDTH; x++) {
            __pixel_fb_set_xy(x, y, color);
        }
    }
}

/***********************************************************
***********************function define**********************
***********************************************************/

/**
 * @brief Register a pixel art animation
 */
static void pixel_art_register_animation(const pixel_art_t *art)
{
    if (art == NULL) {
        PR_ERR("Cannot register NULL pixel art");
        return;
    }

    if (g_registered_pixel_art_count >= MAX_PIXEL_ART_ANIMATIONS) {
        PR_ERR("Maximum pixel art animations (%d) reached", MAX_PIXEL_ART_ANIMATIONS);
        return;
    }

    g_registered_pixel_arts[g_registered_pixel_art_count] = art;
    g_registered_pixel_art_count++;
    PR_NOTICE("Registered pixel art animation %d (frames: %d)", g_registered_pixel_art_count - 1, art->frame_count);
}

/**
 * @brief Initialize all pixel art animation registrations
 */
static void pixel_art_init_registrations(void)
{
    // Register all pixel art animations
    pixel_art_register_animation(&laughing_cat);
    pixel_art_register_animation(&rolling_cat);
    pixel_art_register_animation(&super_mario_kart_mario);
    pixel_art_register_animation(&cute_cat_white);
    pixel_art_register_animation(&smallbwop_bwop);
    pixel_art_register_animation(&wander);
    pixel_art_register_animation(&Italian_Beach);
    pixel_art_register_animation(&Italian_Pixel_Art);
    pixel_art_register_animation(&Nintendo_Mario);
    pixel_art_register_animation(&Cat_Meme);

    PR_NOTICE("Registered %d pixel art animations", g_registered_pixel_art_count);
}

/**
 * @brief Play a startup melody to demonstrate the buzzer
 */
static void buzzer_demo_play_startup_melody(void)
{
    PR_NOTICE("Playing startup melody...");

    // Play a simple melody: C5 -> E5 -> G5 (C major chord)
    board_buzzer_play_note_duration(NOTE_C5, 200);
    tal_system_sleep(50);
    board_buzzer_play_note_duration(NOTE_E5, 200);
    tal_system_sleep(50);
    board_buzzer_play_note_duration(NOTE_G5, 400);
    tal_system_sleep(100);

    PR_NOTICE("Startup melody complete");
}

/**
 * @brief Switch animation task to AI picture display mode
 * @return none
 */
void app_pixel_anim_show_ai_picture(void)
{
    g_animation_mode = APP_PIXEL_ANIM_MODE_AI_PICTURE;
}

/**
 * @brief Get current animation mode
 * @return animation mode id
 */
uint32_t app_pixel_anim_get_mode(void)
{
    return g_animation_mode;
}

/**
 * @brief Set animation mode
 * @param[in] mode animation mode id
 * @return none
 */
void app_pixel_anim_set_mode(uint32_t mode)
{
    g_animation_mode = mode;
}

/**
 * @brief Present gravity framebuffer with idle overlay to the pixel matrix
 * @return none
 */
void app_pixel_frame_present(void)
{
    __pixel_present_fb();
}

/**
 * @brief Button A callback - switches between pixel art animations
 */
static void buzzer_button_a_cb(char *name, TDL_BUTTON_TOUCH_EVENT_E event, void *argc)
{
    app_pixel_idle_notify_activity();

    if (event == TDL_BUTTON_PRESS_SINGLE_CLICK || event == TDL_BUTTON_PRESS_DOUBLE_CLICK) {
        // Switch to next pixel art animation
        g_pixel_art_index = (g_pixel_art_index + 1) % g_registered_pixel_art_count;
        // Set animation mode to pixel art (starts after effect animations)
        g_animation_mode = EFFECT_ANIMATION_COUNT + g_pixel_art_index;
        PR_NOTICE("A Button: Changed to pixel art %d (mode %d)", g_pixel_art_index, g_animation_mode);
    } else if (event == TDL_BUTTON_LONG_PRESS_START) {
        uint32_t total_animations = EFFECT_ANIMATION_COUNT + g_registered_pixel_art_count;
        g_animation_mode = (g_animation_mode + 1) % total_animations;
        PR_NOTICE("A Button long press: animation mode %d", g_animation_mode);
    }
}

/**
 * @brief Button B callback - plays Twinkle Twinkle Little Star
 */
static void buzzer_button_b_cb(char *name, TDL_BUTTON_TOUCH_EVENT_E event, void *argc)
{
    app_pixel_idle_notify_activity();

    // Log ALL events to debug
    PR_NOTICE("B Button callback triggered! name=%s, event=%d", name ? name : "NULL", event);

    if (event == TDL_BUTTON_PRESS_SINGLE_CLICK) {
        PR_NOTICE("B Button: Single click detected");

        // First, test with a simple tone to verify buzzer works
        PR_NOTICE("B Button: Testing buzzer with simple tone");
        OPERATE_RET rt = board_buzzer_play_note_duration(NOTE_C5, 200);
        if (OPRT_OK != rt) {
            PR_ERR("Failed to play test tone: %d", rt);
            return;
        }
        tal_system_sleep(50);

        // Stop any currently playing sequence
        if (board_buzzer_is_sequence_playing()) {
            PR_NOTICE("B Button: Stopping existing sequence");
            board_buzzer_stop_sequence();
            tal_system_sleep(200);
        }

        // Play the full Twinkle Twinkle Little Star melody using the sequencer
        PR_NOTICE("B Button: Playing Twinkle Twinkle Little Star");
        rt = board_buzzer_play_twinkle_twinkle_little_star();
        if (OPRT_OK != rt) {
            PR_ERR("Failed to play Twinkle Twinkle Little Star: %d", rt);
        } else {
            PR_NOTICE("B Button: Twinkle Twinkle Little Star started successfully");
        }
    } else if (event == TDL_BUTTON_PRESS_DOUBLE_CLICK) {
        PR_NOTICE("B Button: Double click - stopping any playing sequence");
        if (board_buzzer_is_sequence_playing()) {
            board_buzzer_stop_sequence();
        }
        board_buzzer_stop();
    } else if (event == TDL_BUTTON_LONG_PRESS_START) {
        PR_NOTICE("B Button: Long press - starting sand physics demo");
        if (board_buzzer_is_sequence_playing()) {
            board_buzzer_stop_sequence();
        }
        board_buzzer_stop();

        // Switch to sand physics mode and reset sand state
        g_sand_initialized = false; // Reset sand state for fresh start
        g_animation_mode = SAND_PHYSICS_MODE;
        PR_NOTICE("B Button: Switched to sand physics mode");
    } else if (event == TDL_BUTTON_PRESS_DOWN) {
        PR_NOTICE("B Button: Press DOWN detected");
    } else if (event == TDL_BUTTON_PRESS_UP) {
        PR_NOTICE("B Button: Press UP detected");
    } else {
        PR_NOTICE("B Button: Unknown event type: %d", event);
    }
}

/**
 * @brief Initialize buttons and register callbacks
 */
static void buzzer_demo_init_buttons(void)
{
    OPERATE_RET rt = OPRT_OK;
    TDL_BUTTON_CFG_T button_cfg = {.long_start_valid_time = 2000, // 2 seconds for long press
                                   .long_keep_timer = 500,
                                   .button_debounce_time = 50,
                                   .button_repeat_valid_count = 2,
                                   .button_repeat_valid_time = 500};

    // Initialize A button
    rt = tdl_button_create(BUTTON_NAME_2, &button_cfg, &g_button_a_handle);
    if (OPRT_OK == rt) {
        tdl_button_event_register(g_button_a_handle, TDL_BUTTON_PRESS_SINGLE_CLICK, buzzer_button_a_cb);
        tdl_button_event_register(g_button_a_handle, TDL_BUTTON_PRESS_DOUBLE_CLICK, buzzer_button_a_cb);
        tdl_button_event_register(g_button_a_handle, TDL_BUTTON_LONG_PRESS_START, buzzer_button_a_cb);
        tdl_button_event_register(g_button_a_handle, TDL_BUTTON_PRESS_UP, buzzer_button_a_cb);
        PR_NOTICE("A button initialized");
    } else {
        PR_ERR("Failed to create A button: %d", rt);
    }

    // Initialize B button
    PR_NOTICE("Initializing B button with name: %s", BUTTON_NAME_3);
    rt = tdl_button_create(BUTTON_NAME_3, &button_cfg, &g_button_b_handle);
    if (OPRT_OK == rt) {
        PR_NOTICE("B button created successfully, handle: %p", g_button_b_handle);
        // Register all possible events to catch any button activity
        tdl_button_event_register(g_button_b_handle, TDL_BUTTON_PRESS_DOWN, buzzer_button_b_cb);
        tdl_button_event_register(g_button_b_handle, TDL_BUTTON_PRESS_UP, buzzer_button_b_cb);
        tdl_button_event_register(g_button_b_handle, TDL_BUTTON_PRESS_SINGLE_CLICK, buzzer_button_b_cb);
        tdl_button_event_register(g_button_b_handle, TDL_BUTTON_PRESS_DOUBLE_CLICK, buzzer_button_b_cb);
        tdl_button_event_register(g_button_b_handle, TDL_BUTTON_LONG_PRESS_START, buzzer_button_b_cb);
        PR_NOTICE("B button initialized and all events registered successfully");
    } else {
        PR_ERR("Failed to create B button '%s': %d", BUTTON_NAME_3, rt);
        PR_ERR("Make sure BUTTON_NAME_3 is registered in board_register_hardware()");
    }
}

/**
 * @brief Initialize pixel LED driver using BSP
 */
static OPERATE_RET pixel_led_init(void)
{
    OPERATE_RET rt = OPRT_OK;

    tal_system_sleep(100);
    rt = board_pixel_get_handle(&g_pixels_handle);
    if (OPRT_OK != rt) {
        PR_ERR("Failed to get pixel device handle: %d", rt);
        return rt;
    }

    PR_NOTICE("Pixel LED initialized: %d pixels", LED_PIXELS_TOTAL_NUM);
    return rt;
}

/**
 * @brief Breathing color effect
 */
static void __breathing_color_effect(void)
{
    if (g_pixels_handle == NULL) {
        return;
    }

    static const PIXEL_COLOR_T cCOLOR_ARR[] = {
        {.warm = 0, .cold = 0, .red = (uint32_t)(COLOR_RESOLUTION * BRIGHTNESS), .green = 0, .blue = 0},
        {.warm = 0, .cold = 0, .red = 0, .green = (uint32_t)(COLOR_RESOLUTION * BRIGHTNESS), .blue = 0},
        {.warm = 0, .cold = 0, .red = 0, .green = 0, .blue = (uint32_t)(COLOR_RESOLUTION * BRIGHTNESS)},
    };

    static uint32_t static_intensity = 0;
    static int32_t static_direction = 1;
    static uint32_t static_cycle_count = 0;
    static uint32_t static_color_index = 0;
    static bool animation_complete = false;
    static uint32_t max_cycles = 3;
    uint32_t step = 20;
    uint32_t color_num = 3;

    if (animation_complete && !g_animation_loop) {
        return;
    }

    if (animation_complete) {
        static_intensity = 0;
        static_direction = 1;
        static_cycle_count = 0;
        static_color_index = 0;
        animation_complete = false;
    }

    static_intensity += (static_direction * step);

    if (static_intensity >= COLOR_RESOLUTION) {
        static_intensity = COLOR_RESOLUTION;
        static_direction = -1;
    } else if (static_intensity <= 0) {
        static_intensity = 0;
        static_direction = 1;
        static_cycle_count++;
        static_color_index = (static_color_index + 1) % color_num;

        if (static_cycle_count >= max_cycles) {
            animation_complete = true;
        }
    }

    PIXEL_COLOR_T current_color = {0};
    current_color.red = (cCOLOR_ARR[static_color_index].red * static_intensity) / COLOR_RESOLUTION;
    current_color.green = (cCOLOR_ARR[static_color_index].green * static_intensity) / COLOR_RESOLUTION;
    current_color.blue = (cCOLOR_ARR[static_color_index].blue * static_intensity) / COLOR_RESOLUTION;

    app_pixel_gravity_fb_clear();
    __pixel_fb_fill(&current_color);
    __pixel_present_fb();
}

/**
 * @brief Running light effect
 */
static void __running_light_effect(void)
{
    if (g_pixels_handle == NULL) {
        return;
    }
    static const PIXEL_COLOR_T cCOLOR_ARR[] = {
        {.warm = 0, .cold = 0, .red = (uint32_t)(COLOR_RESOLUTION * BRIGHTNESS), .green = 0, .blue = 0},
        {.warm = 0, .cold = 0, .red = 0, .green = (uint32_t)(COLOR_RESOLUTION * BRIGHTNESS), .blue = 0},
        {.warm = 0, .cold = 0, .red = 0, .green = 0, .blue = (uint32_t)(COLOR_RESOLUTION * BRIGHTNESS)},
    };

    static uint32_t current_led = 1;
    static uint32_t cycle_count = 0;
    static uint32_t max_cycles = 1;
    static uint32_t color_index = 0;
    static uint32_t color_num = 3;
    static uint32_t color_change_interval = 50;
    static bool animation_complete = false;

    if (animation_complete && !g_animation_loop) {
        return;
    }

    if (animation_complete) {
        current_led = 1;
        cycle_count = 0;
        color_index = 0;
        animation_complete = false;
    }

    app_pixel_gravity_fb_clear();

    if ((current_led - 1) % color_change_interval == 0) {
        color_index = (color_index + 1) % color_num;
    }

    PIXEL_COLOR_T current_color = cCOLOR_ARR[color_index];
    __pixel_fb_set_led(current_led, &current_color);
    __pixel_present_fb();

    current_led++;
    if (current_led > 1023) {
        current_led = 1;
        cycle_count++;
        if (cycle_count >= max_cycles) {
            animation_complete = true;
        }
    }
}

/**
 * @brief Color wave effect
 */
static void __color_wave_effect(void)
{
    if (g_pixels_handle == NULL) {
        return;
    }
    static const PIXEL_COLOR_T cCOLOR_ARR[] = {
        {.warm = 0, .cold = 0, .red = (uint32_t)(COLOR_RESOLUTION * BRIGHTNESS), .green = 0, .blue = 0},
        {.warm = 0, .cold = 0, .red = 0, .green = (uint32_t)(COLOR_RESOLUTION * BRIGHTNESS), .blue = 0},
        {.warm = 0, .cold = 0, .red = 0, .green = 0, .blue = (uint32_t)(COLOR_RESOLUTION * BRIGHTNESS)},
    };

    static uint32_t wave_position = 0;
    static uint32_t cycle_count = 0;
    static uint32_t max_cycles = 2;
    static bool animation_complete = false;
    uint32_t wave_length = 20;
    uint32_t color_num = 3;

    if (animation_complete && !g_animation_loop) {
        return;
    }

    if (animation_complete) {
        wave_position = 0;
        cycle_count = 0;
        animation_complete = false;
    }

    app_pixel_gravity_fb_clear();

    for (uint32_t i = 0; i < wave_length; i++) {
        uint32_t led_pos = (wave_position + i) % LED_PIXELS_TOTAL_NUM;
        uint32_t color_index = (i * color_num) / wave_length;
        PIXEL_COLOR_T current_color = cCOLOR_ARR[color_index];
        __pixel_fb_set_led(led_pos, &current_color);
    }

    __pixel_present_fb();

    wave_position++;
    if (wave_position >= LED_PIXELS_TOTAL_NUM) {
        wave_position = 0;
        cycle_count++;
        if (cycle_count >= max_cycles) {
            animation_complete = true;
        }
    }
}

/**
 * @brief 2D wave effect
 */
static void __2d_wave_effect(void)
{
    if (g_pixels_handle == NULL) {
        return;
    }
    static uint32_t static_cycle_count = 0;
    static float static_wave_radius = 0.0f;
    static float static_color_hue = 0.0f;
    static bool animation_complete = false;
    uint32_t max_cycles = 2;
    float max_radius = 23.0f;
    float wave_speed = 0.5f;

    if (animation_complete && !g_animation_loop) {
        return;
    }

    if (animation_complete) {
        static_cycle_count = 0;
        static_wave_radius = 0.0f;
        static_color_hue = 0.0f;
        animation_complete = false;
    }

    app_pixel_gravity_fb_clear();

    static_wave_radius += wave_speed;
    if (static_wave_radius > max_radius) {
        static_wave_radius = 0.0f;
        static_cycle_count++;
        if (static_cycle_count >= max_cycles) {
            animation_complete = true;
        }
    }

    static_color_hue += 2.0f;
    if (static_color_hue >= 360.0f) {
        static_color_hue = 0.0f;
    }

    for (uint32_t y = 0; y < 32; y++) {
        for (uint32_t x = 0; x < 32; x++) {
            float dx = (float)x - 15.5f;
            float dy = (float)y - 15.5f;
            float distance = sqrtf(dx * dx + dy * dy);

            if (distance <= static_wave_radius) {
                float distance_hue = (distance / max_radius) * 180.0f;
                float current_hue = static_color_hue - distance_hue;
                if (current_hue < 0.0f)
                    current_hue += 360.0f;

                PIXEL_COLOR_T color =
                    board_pixel_hsv_to_pixel_color(current_hue, 1.0f, 1.0f, BRIGHTNESS, COLOR_RESOLUTION);

                uint32_t led_index = board_pixel_matrix_coord_to_led_index(x, y);
                if (led_index < LED_PIXELS_TOTAL_NUM) {
                    __pixel_fb_set_xy(x, y, &color);
                }
            }
        }
    }

    __pixel_present_fb();
}

/**
 * @brief Snowflake effect
 */
static void __snowflake_effect(void)
{
    if (g_pixels_handle == NULL) {
        return;
    }
    static float angle = 0.0f;
    angle += 0.05f;

    app_pixel_gravity_fb_clear();

    for (uint32_t y = 0; y < 32; y++) {
        for (uint32_t x = 0; x < 32; x++) {
            float dx = (float)x - 15.5f;
            float dy = (float)y - 15.5f;
            float distance = sqrtf(dx * dx + dy * dy);
            float point_angle = atan2f(dy, dx) + angle;

            float snowflake = sinf(6.0f * point_angle) * 0.3f + 0.7f;
            float radius = 12.0f * snowflake;

            if (distance <= radius) {
                float intensity = 1.0f - (distance / radius) * 0.3f;
                PIXEL_COLOR_T color = {.red = (uint32_t)(COLOR_RESOLUTION * intensity * 0.9f * BRIGHTNESS),
                                       .green = (uint32_t)(COLOR_RESOLUTION * intensity * 0.9f * BRIGHTNESS),
                                       .blue = (uint32_t)(COLOR_RESOLUTION * intensity * 1.0f * BRIGHTNESS),
                                       .warm = 0,
                                       .cold = (uint32_t)(COLOR_RESOLUTION * intensity * 0.6f * BRIGHTNESS)};

                __pixel_fb_set_xy(x, y, &color);
            }
        }
    }

    __pixel_present_fb();
}

/**
 * @brief Breathing circle effect
 */
static void __breathing_circle_effect(void)
{
    if (g_pixels_handle == NULL) {
        return;
    }
    static float breath = 0.0f;
    breath += 0.1f;
    float radius = 6.0f + 4.0f * sinf(breath);

    app_pixel_gravity_fb_clear();

    for (uint32_t y = 0; y < 32; y++) {
        for (uint32_t x = 0; x < 32; x++) {
            float dx = (float)x - 15.5f;
            float dy = (float)y - 15.5f;
            float distance = sqrtf(dx * dx + dy * dy);

            if (distance <= radius) {
                float intensity = 1.0f - (distance / radius) * 0.5f;
                float hue = fmodf((breath * 0.5f + distance * 0.3f) * 60.0f, 360.0f);
                float saturation = 0.9f;
                float value = intensity;

                PIXEL_COLOR_T color =
                    board_pixel_hsv_to_pixel_color(hue, saturation, value, BRIGHTNESS, COLOR_RESOLUTION);

                __pixel_fb_set_xy(x, y, &color);
            }
        }
    }

    __pixel_present_fb();
}

/**
 * @brief Ripple effect
 */
static void __ripple_effect(void)
{
    if (g_pixels_handle == NULL) {
        return;
    }
    static float time = 0.0f;
    static float ripple_center_x = 16.0f, ripple_center_y = 16.0f;
    time += 0.2f;

    app_pixel_gravity_fb_clear();

    for (uint32_t y = 0; y < 32; y++) {
        for (uint32_t x = 0; x < 32; x++) {
            float dx = (float)x - ripple_center_x;
            float dy = (float)y - ripple_center_y;
            float distance = sqrtf(dx * dx + dy * dy);

            float ripple = sinf(distance * 0.8f - time * 2.0f) * 0.5f + 0.5f;

            if (ripple > 0.3f) {
                float intensity = (ripple - 0.3f) / 0.7f;
                PIXEL_COLOR_T color = {.red = (uint32_t)(COLOR_RESOLUTION * intensity * 0.1f * BRIGHTNESS),
                                       .green = (uint32_t)(COLOR_RESOLUTION * intensity * 0.6f * BRIGHTNESS),
                                       .blue = (uint32_t)(COLOR_RESOLUTION * intensity * 1.0f * BRIGHTNESS),
                                       .warm = 0,
                                       .cold = (uint32_t)(COLOR_RESOLUTION * intensity * 0.8f * BRIGHTNESS)};

                __pixel_fb_set_xy(x, y, &color);
            }
        }
    }

    __pixel_present_fb();
}

/**
 * @brief Scan animation effect
 */
static void __scan_animation_effect(void)
{
    if (g_pixels_handle == NULL) {
        return;
    }
    static uint32_t frame_count = 0;
    static uint32_t column_index = 0;
    static uint32_t row_index = 0;
    static bool column_phase = true;

    app_pixel_gravity_fb_clear();

    frame_count++;
    if (frame_count >= 10) {
        frame_count = 0;

        if (column_phase) {
            column_index++;
            if (column_index >= 32) {
                column_index = 0;
                column_phase = false;
            }
        } else {
            row_index++;
            if (row_index >= 32) {
                row_index = 0;
                column_phase = true;
            }
        }
    }

    if (column_phase) {
        PIXEL_COLOR_T red_color = {
            .red = (uint32_t)(COLOR_RESOLUTION * BRIGHTNESS), .green = 0, .blue = 0, .warm = 0, .cold = 0};
        for (uint32_t y = 0; y < 32; y++) {
            __pixel_fb_set_xy(column_index, y, &red_color);
        }
    } else {
        PIXEL_COLOR_T blue_color = {
            .red = 0, .green = 0, .blue = (uint32_t)(COLOR_RESOLUTION * BRIGHTNESS), .warm = 0, .cold = 0};
        for (uint32_t x = 0; x < 32; x++) {
            __pixel_fb_set_xy(x, row_index, &blue_color);
        }
    }

    __pixel_present_fb();
}

/**
 * @brief Scrolling text effect (mode 0)
 */
static void __scrolling_text_effect(void)
{
    if (g_pixels_handle == NULL) {
        return;
    }

    app_pixel_scroll_text_render();
}

/**
 * @brief Render pixel art animation
 */
static void __pixel_art_effect(const pixel_art_t *art)
{
    if (g_pixels_handle == NULL || art == NULL) {
        return;
    }

    static uint32_t frame_index[MAX_PIXEL_ART_ANIMATIONS] = {0}; // Separate frame index for each pixel art
    static uint32_t frame_counter = 0;
    static int last_art_index = -1;
    const uint32_t frame_delay = 0; // Delay between frames (2 * 50ms = 100ms per frame) - faster animation

    // Find the art index in the registered array by comparing pointers
    int art_index = -1;
    for (uint32_t i = 0; i < g_registered_pixel_art_count; i++) {
        if (g_registered_pixel_arts[i] == art) {
            art_index = (int)i;
            break;
        }
    }

    if (art_index < 0) {
        PR_ERR("Pixel art not found in registered animations");
        return; // Unknown pixel art
    }

    // Reset frame index if switching to a different pixel art
    if (last_art_index != art_index) {
        frame_index[art_index] = 0;
        last_art_index = art_index;
    }

    // Get the appropriate frame index for this pixel art
    uint32_t current_frame_index = frame_index[art_index];

    // Clear framebuffer
    app_pixel_gravity_fb_clear();

    // Get current frame
    if (current_frame_index >= art->frame_count) {
        current_frame_index = 0;
    }

    const pixel_frame_t *frame = &art->frames[current_frame_index];
    const pixel_rgb_t *pixels = frame->pixels;

    // Render frame to LED matrix (32x32)
    for (uint32_t y = 0; y < frame->height && y < 32; y++) {
        for (uint32_t x = 0; x < frame->width && x < 32; x++) {
            uint32_t pixel_idx = y * frame->width + x;
            if (pixel_idx >= (frame->width * frame->height)) {
                continue;
            }

            const pixel_rgb_t *pixel = &pixels[pixel_idx];

            // Convert RGB (0-255) to COLOR_RESOLUTION scale with brightness
            // Note: LED hardware expects GRB order, so we swap red and green
            PIXEL_COLOR_T color = {0};
            color.red =
                (uint32_t)((pixel->g * COLOR_RESOLUTION * BRIGHTNESS) / 255); // Swap: red channel gets green data
            color.green =
                (uint32_t)((pixel->r * COLOR_RESOLUTION * BRIGHTNESS) / 255); // Swap: green channel gets red data
            color.blue = (uint32_t)((pixel->b * COLOR_RESOLUTION * BRIGHTNESS) / 255); // Blue stays the same

            // Convert 2D matrix coordinates to framebuffer
            __pixel_fb_set_xy(x, y, &color);
        }
    }

    __pixel_present_fb();

    // Advance to next frame
    frame_counter++;
    if (frame_counter >= frame_delay) {
        frame_counter = 0;
        current_frame_index++;
        if (current_frame_index >= art->frame_count) {
            // Always loop pixel art animations
            current_frame_index = 0;
        }

        // Update the appropriate frame index
        frame_index[art_index] = current_frame_index;
    }
}

/**
 * @brief Initialize a new sand particle at row 2 center
 */
static void sand_init_particle(sand_particle_t *particle)
{
    if (particle == NULL) {
        return;
    }

    // Spawn at row 2 (y=1, 0-indexed) at center (x=16)
    particle->x = (float)(MATRIX_WIDTH / 2); // Center: 16.0
    particle->y = 1.0f;                      // Row 2 (0-indexed)

    // Small random horizontal velocity
    particle->vx = ((float)(rand() % 5) - 2.0f) * 0.1f; // -0.2 to 0.2
    particle->vy = 0.0f;

    // Sand color (yellowish/brownish tones)
    uint8_t base = 180 + (rand() % 40); // 180-220
    particle->r = base;
    particle->g = base - 20 + (rand() % 20); // Slightly less red
    particle->b = 60 + (rand() % 20);        // Low blue

    particle->active = true;
}

/**
 * @brief Update sand particle physics based on BMI220 sensor data
 */
static void sand_update_physics(void)
{
    bmi220_sensor_data_t sensor_data = {0};
    float acc_x = 0.0f, acc_y = 0.0f;
    float gyr_x = 0.0f, gyr_y = 0.0f;

    /* Read sensor data if available */
    if (g_bmi220_dev != NULL && board_bmi220_is_ready(g_bmi220_dev)) {
        if (board_bmi220_read_data(g_bmi220_dev, &sensor_data) == OPRT_OK) {
            acc_x = sensor_data.acc_x;
            acc_y = sensor_data.acc_y;
            gyr_x = sensor_data.gyr_x;
            gyr_y = sensor_data.gyr_y;
        }
    }

    // Calculate gravity direction from accelerometer
    // Hardware orientation: X axis points to sky (vertical), Y axis is left-right (horizontal)
    // acc_x -> vertical tilt (up/down on screen, affects Y movement)
    // acc_y -> horizontal tilt (left/right on screen, affects X movement)
    // Screen coordinates: Y=0 is top, Y=31 is bottom (positive Y goes down)
    float gravity_x = -acc_y * GRAVITY_SCALE; // Y accelerometer affects X movement (left/right, inverted)
    float gravity_y = acc_x * GRAVITY_SCALE;  // X accelerometer affects Y movement (down is positive)

    // Add base gravity (always pull down - positive Y)
    float base_gravity = 0.15f; // Base downward gravity (positive Y goes down)
    gravity_y += base_gravity;

    // Add gyroscope influence for rotation effects
    // gyr_x -> rotation around X axis (affects Y movement)
    // gyr_y -> rotation around Y axis (affects X movement)
    float rotation_x = gyr_y * 0.01f; // Y gyro affects X movement
    float rotation_y = gyr_x * 0.01f; // X gyro affects Y movement

    // Create a grid to check for particle collisions (simple stacking)
    static bool particle_grid[MATRIX_WIDTH][MATRIX_HEIGHT] = {false};

    // First pass: Build collision grid from current positions (before movement)
    // Also ensure all active particles have valid positions
    for (uint32_t x = 0; x < MATRIX_WIDTH; x++) {
        for (uint32_t y = 0; y < MATRIX_HEIGHT; y++) {
            particle_grid[x][y] = false;
        }
    }

    for (uint32_t i = 0; i < MAX_SAND_PARTICLES; i++) {
        sand_particle_t *p = &g_sand_particles[i];
        if (!p->active) {
            continue;
        }

        // Ensure particle position is always valid before building grid
        if (p->x < 0.0f)
            p->x = 0.0f;
        if (p->x >= (MATRIX_WIDTH - 1.0f))
            p->x = (MATRIX_WIDTH - 1.0f);
        if (p->y < 0.0f)
            p->y = 0.0f;
        if (p->y >= (MATRIX_HEIGHT - 1.0f))
            p->y = (MATRIX_HEIGHT - 1.0f);

        int32_t px = (int32_t)(p->x + 0.5f);
        int32_t py = (int32_t)(p->y + 0.5f);
        if (px >= 0 && px < (int32_t)MATRIX_WIDTH && py >= 0 && py < (int32_t)MATRIX_HEIGHT) {
            particle_grid[px][py] = true;
        }
    }

    // Second pass: Update all particle positions with strict collision detection
    // Use a temporary grid to track new positions and prevent overlaps
    static bool temp_grid[MATRIX_WIDTH][MATRIX_HEIGHT] = {false};
    for (uint32_t x = 0; x < MATRIX_WIDTH; x++) {
        for (uint32_t y = 0; y < MATRIX_HEIGHT; y++) {
            temp_grid[x][y] = false;
        }
    }

    for (uint32_t i = 0; i < MAX_SAND_PARTICLES; i++) {
        sand_particle_t *p = &g_sand_particles[i];
        if (!p->active) {
            continue;
        }

        // Get current grid position
        int32_t old_px = (int32_t)(p->x + 0.5f);
        int32_t old_py = (int32_t)(p->y + 0.5f);

        // Clamp old position to bounds
        if (old_px < 0)
            old_px = 0;
        if (old_px >= (int32_t)MATRIX_WIDTH)
            old_px = MATRIX_WIDTH - 1;
        if (old_py < 0)
            old_py = 0;
        if (old_py >= (int32_t)MATRIX_HEIGHT)
            old_py = MATRIX_HEIGHT - 1;

        // Apply gravity from accelerometer
        p->vx += gravity_x + rotation_x;
        p->vy += gravity_y + rotation_y;

        // Add some friction
        p->vx *= 0.95f;
        p->vy *= 0.95f;

        // Limit velocity
        if (p->vx > 2.0f)
            p->vx = 2.0f;
        if (p->vx < -2.0f)
            p->vx = -2.0f;
        if (p->vy > 2.0f)
            p->vy = 2.0f;
        if (p->vy < -2.0f)
            p->vy = -2.0f;

        // Calculate new position
        float new_x = p->x + p->vx;
        float new_y = p->y + p->vy;

        // Boundary collision - strict bounds (0.0 to 31.0 inclusive)
        if (new_x < 0.0f) {
            new_x = 0.0f;
            p->vx = 0.0f;
        } else if (new_x >= (MATRIX_WIDTH - 1.0f)) {
            new_x = (MATRIX_WIDTH - 1.0f);
            p->vx = 0.0f;
        }

        // Top and bottom boundaries (0 is top, 31 is bottom)
        if (new_y < 0.0f) {
            new_y = 0.0f;
            p->vy = 0.0f;
        } else if (new_y >= (MATRIX_HEIGHT - 1.0f)) {
            new_y = (MATRIX_HEIGHT - 1.0f);
            p->vy = 0.0f;
        }

        // Calculate target grid position
        int32_t new_px = (int32_t)(new_x + 0.5f);
        int32_t new_py = (int32_t)(new_y + 0.5f);

        // Clamp grid coordinates to valid bounds
        if (new_px < 0)
            new_px = 0;
        if (new_px >= (int32_t)MATRIX_WIDTH)
            new_px = MATRIX_WIDTH - 1;
        if (new_py < 0)
            new_py = 0;
        if (new_py >= (int32_t)MATRIX_HEIGHT)
            new_py = MATRIX_HEIGHT - 1;

        // Check if there's a particle below (for stacking/falling) - priority check
        bool blocked_below = false;
        if (new_py < (MATRIX_HEIGHT - 1) && particle_grid[new_px][new_py + 1]) {
            // Blocked below - stop vertical movement
            blocked_below = true;
            p->vy = 0.0f;
            new_y = (float)new_py; // Snap to exact grid position above blocking particle
            new_py = (int32_t)(new_y + 0.5f);
            if (new_py < 0)
                new_py = 0;
            if (new_py >= (int32_t)MATRIX_HEIGHT)
                new_py = MATRIX_HEIGHT - 1;
        }

        // Check if target cell is occupied (prevent any overlap)
        bool can_move = true;
        if (particle_grid[new_px][new_py] && (new_px != old_px || new_py != old_py)) {
            // Target cell is occupied - can't move there
            can_move = false;

            // If blocked below, try to slide horizontally
            if (blocked_below) {
                if (p->vx < -0.1f && new_px > 0 && !particle_grid[new_px - 1][new_py]) {
                    // Can slide left
                    new_px = new_px - 1;
                    new_x = (float)new_px;
                    can_move = true;
                } else if (p->vx > 0.1f && new_px < (MATRIX_WIDTH - 1) && !particle_grid[new_px + 1][new_py]) {
                    // Can slide right
                    new_px = new_px + 1;
                    new_x = (float)new_px;
                    can_move = true;
                } else {
                    // Can't slide, stop horizontal movement
                    p->vx = 0.0f;
                }
            } else {
                // Not blocked below, but target is occupied - stop movement
                p->vx = 0.0f;
                p->vy = 0.0f;
            }
        }

        // Check if the new position would overlap with particles already moved this frame
        if (can_move && temp_grid[new_px][new_py]) {
            // Another particle already moved here this frame - can't move
            can_move = false;
            p->vx = 0.0f;
            p->vy = 0.0f;
        }

        // Update position if movement is allowed
        if (can_move) {
            p->x = new_x;
            p->y = new_y;
            // Mark this cell as occupied in temp grid
            temp_grid[new_px][new_py] = true;
        } else {
            // Keep current position, ensure it's valid
            if (p->x < 0.0f)
                p->x = 0.0f;
            if (p->x >= (MATRIX_WIDTH - 1.0f))
                p->x = (MATRIX_WIDTH - 1.0f);
            if (p->y < 0.0f)
                p->y = 0.0f;
            if (p->y >= (MATRIX_HEIGHT - 1.0f))
                p->y = (MATRIX_HEIGHT - 1.0f);
            // Mark old position in temp grid to prevent other particles from moving here
            temp_grid[old_px][old_py] = true;
        }

        // Final validation - ensure position is always valid
        if (p->x < 0.0f)
            p->x = 0.0f;
        if (p->x >= (MATRIX_WIDTH - 1.0f))
            p->x = (MATRIX_WIDTH - 1.0f);
        if (p->y < 0.0f)
            p->y = 0.0f;
        if (p->y >= (MATRIX_HEIGHT - 1.0f))
            p->y = (MATRIX_HEIGHT - 1.0f);
    }

    // Third pass: Rebuild collision grid from final positions (for next frame)
    for (uint32_t x = 0; x < MATRIX_WIDTH; x++) {
        for (uint32_t y = 0; y < MATRIX_HEIGHT; y++) {
            particle_grid[x][y] = false;
        }
    }

    for (uint32_t i = 0; i < MAX_SAND_PARTICLES; i++) {
        sand_particle_t *p = &g_sand_particles[i];
        if (!p->active) {
            continue;
        }

        // Ensure position is valid
        if (p->x < 0.0f)
            p->x = 0.0f;
        if (p->x >= (MATRIX_WIDTH - 1.0f))
            p->x = (MATRIX_WIDTH - 1.0f);
        if (p->y < 0.0f)
            p->y = 0.0f;
        if (p->y >= (MATRIX_HEIGHT - 1.0f))
            p->y = (MATRIX_HEIGHT - 1.0f);

        int32_t px = (int32_t)(p->x + 0.5f);
        int32_t py = (int32_t)(p->y + 0.5f);
        if (px >= 0 && px < (int32_t)MATRIX_WIDTH && py >= 0 && py < (int32_t)MATRIX_HEIGHT) {
            // If multiple particles end up in same cell, keep the first one, others stay in previous position
            if (!particle_grid[px][py]) {
                particle_grid[px][py] = true;
            } else {
                // Collision detected - keep particle in previous valid position
                // Find nearest empty cell or keep current if no empty cell nearby
                bool found = false;
                for (int32_t dy = -1; dy <= 1 && !found; dy++) {
                    for (int32_t dx = -1; dx <= 1 && !found; dx++) {
                        int32_t try_px = px + dx;
                        int32_t try_py = py + dy;
                        if (try_px >= 0 && try_px < (int32_t)MATRIX_WIDTH && try_py >= 0 &&
                            try_py < (int32_t)MATRIX_HEIGHT && !particle_grid[try_px][try_py]) {
                            p->x = (float)try_px;
                            p->y = (float)try_py;
                            particle_grid[try_px][try_py] = true;
                            found = true;
                        }
                    }
                }
                if (!found) {
                    // No empty cell found, keep previous position (already validated)
                    particle_grid[px][py] = true; // Mark as occupied anyway
                }
            }
        }
    }
}

/**
 * @brief Render sand particles (no border)
 */
static void sand_render(void)
{
    if (g_pixels_handle == NULL) {
        return;
    }

    // Clear all pixels
    PIXEL_COLOR_T off_color = {0};
    tdl_pixel_set_single_color(g_pixels_handle, 0, LED_PIXELS_TOTAL_NUM, &off_color);

    // Render all active sand particles
    for (uint32_t i = 0; i < MAX_SAND_PARTICLES; i++) {
        sand_particle_t *p = &g_sand_particles[i];
        if (!p->active) {
            continue;
        }

        // Clamp position to valid range (full 32x32)
        int32_t px = (int32_t)(p->x + 0.5f);
        int32_t py = (int32_t)(p->y + 0.5f);

        if (px >= 0 && px < MATRIX_WIDTH && py >= 0 && py < MATRIX_HEIGHT) {
            uint32_t led_idx = board_pixel_matrix_coord_to_led_index((uint32_t)px, (uint32_t)py);
            if (led_idx < LED_PIXELS_TOTAL_NUM) {
                PIXEL_COLOR_T color = {0};
                // Note: LED hardware expects GRB order
                color.red = (uint32_t)((p->g * COLOR_RESOLUTION * BRIGHTNESS) / 255);
                color.green = (uint32_t)((p->r * COLOR_RESOLUTION * BRIGHTNESS) / 255);
                color.blue = (uint32_t)((p->b * COLOR_RESOLUTION * BRIGHTNESS) / 255);
                tdl_pixel_set_single_color(g_pixels_handle, led_idx, 1, &color);
            }
        }
    }

    tdl_pixel_dev_refresh(g_pixels_handle);
}

/**
 * @brief Sand physics effect - main function
 */
static void __sand_physics_effect(void)
{
    if (g_pixels_handle == NULL) {
        return;
    }

    // Initialize sand state on first entry
    if (!g_sand_initialized) {
        // Initialize all particles as inactive
        for (uint32_t i = 0; i < MAX_SAND_PARTICLES; i++) {
            g_sand_particles[i].active = false;
        }

        // Spawn initial 80 particles immediately
        uint32_t spawned = 0;
        for (uint32_t i = 0; i < MAX_SAND_PARTICLES && spawned < 80; i++) {
            sand_init_particle(&g_sand_particles[i]);
            spawned++;
        }

        g_last_sand_spawn_time = 0;
        g_sand_initialized = true;
        PR_NOTICE("Sand physics demo initialized with %d particles", spawned);
    }

    // Get current time (approximate using frame counter)
    static uint32_t frame_counter = 0;
    frame_counter++;
    uint32_t current_time = frame_counter * 1; // Approximate: 20ms per frame (faster)

    // Spawn new sand particles (3 per second = 1 every 333ms)
    if ((current_time - g_last_sand_spawn_time) >= SAND_SPAWN_RATE_MS) {
        // Find an inactive particle and spawn it
        for (uint32_t i = 0; i < MAX_SAND_PARTICLES; i++) {
            if (!g_sand_particles[i].active) {
                sand_init_particle(&g_sand_particles[i]);
                g_last_sand_spawn_time = current_time;
                break;
            }
        }
    }

    // Update physics
    sand_update_physics();

    // Render everything
    sand_render();
}

/**
 * @brief Pixel LED animation task thread
 */
static void pixel_led_animation_task(void *args)
{
    g_animation_running = true;
    PR_NOTICE("Pixel LED animation task started");

    while (g_animation_running) {
        uint32_t mode = g_animation_mode;

        app_pixel_gravity_update();
        mode = app_pixel_idle_poll(mode);

        switch (mode) {
        case 0:
            __scrolling_text_effect();
            break;
        case 1:
            __breathing_color_effect();
            break;
        case 2:
            __ripple_effect();
            break;
        case 3:
            __2d_wave_effect();
            break;
        case 4:
            __snowflake_effect();
            break;
        case 5:
            __scan_animation_effect();
            break;
        case 6:
            __breathing_circle_effect();
            break;
        case 7:
            __running_light_effect();
            break;
        case 8:
            __color_wave_effect();
            break;
        case SAND_PHYSICS_MODE:
            __sand_physics_effect();
            break;
        case APP_PIXEL_ANIM_MODE_AI_PICTURE:
            app_pixel_picture_render(g_pixels_handle);
            break;
        case APP_PIXEL_ANIM_MODE_AI_SLIDESHOW:
            app_pixel_slideshow_render(g_pixels_handle);
            break;
        default:
            // Handle pixel art animations (mode >= EFFECT_ANIMATION_COUNT)
            if (mode >= EFFECT_ANIMATION_COUNT && mode != SAND_PHYSICS_MODE) {
                uint32_t pixel_art_idx = mode - EFFECT_ANIMATION_COUNT;
                if (pixel_art_idx < g_registered_pixel_art_count) {
                    __pixel_art_effect(g_registered_pixel_arts[pixel_art_idx]);
                } else {
                    // Invalid pixel art index, reset to mode 0
                    g_animation_mode = 0;
                    continue;
                }
            } else {
                // Invalid animation mode, reset to mode 0
                g_animation_mode = 0;
                continue;
            }
            break;
        }
    }

    PR_NOTICE("Pixel LED animation task stopped");
    g_pixels_thrd = NULL;
}

/**
 * @brief Network status check for Tuya IoT client
 * @return true when network is up
 */
static bool user_network_check(void)
{
    netmgr_status_e status = NETMGR_LINK_DOWN;
    netmgr_conn_get(NETCONN_AUTO, NETCONN_CMD_STATUS, &status);
    return status != NETMGR_LINK_DOWN;
}

/**
 * @brief Tuya IoT event handler
 * @param[in] client IoT client
 * @param[in] event event message
 * @return none
 */
static void user_event_handler_on(tuya_iot_client_t *client, tuya_event_msg_t *event)
{
    PR_DEBUG("Tuya Event ID:%d(%s)", event->id, EVENT_ID2STR(event->id));

    switch (event->id) {
    case TUYA_EVENT_BIND_START:
        PR_INFO("Device bind start");
#if defined(ENABLE_COMP_AI_AUDIO) && (ENABLE_COMP_AI_AUDIO == 1)
        ai_audio_player_alert(AI_AUDIO_ALERT_NETWORK_CFG);
#endif
        break;
    case TUYA_EVENT_MQTT_CONNECTED:
        PR_INFO("Device MQTT connected");
        break;
    case TUYA_EVENT_RESET: {
        tuya_reset_type_t reset_type = (tuya_reset_type_t)event->value.asInteger;
        PR_INFO("Device reset:%d", reset_type);
    } break;
    case TUYA_EVENT_RESET_COMPLETE:
        PR_INFO("Device reset complete");
        tal_system_reset();
        break;
    case TUYA_EVENT_DP_RECEIVE_OBJ: {
        dp_obj_recv_t *dpobj = event->value.dpobj;
        tuya_iot_dp_obj_report(client, dpobj->devid, dpobj->dps, dpobj->dpscnt, 0);
    } break;
    case TUYA_EVENT_DP_RECEIVE_RAW: {
        dp_raw_recv_t *dpraw = event->value.dpraw;
        tuya_iot_dp_raw_report(client, dpraw->devid, &dpraw->dp, 3);
    } break;
    default:
        break;
    }
}

/**
 * @brief Main user function
 */
static void user_main(void)
{
    OPERATE_RET rt = OPRT_OK;
    netmgr_type_e net_type = 0;

#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
    cJSON_InitHooks(&(cJSON_Hooks){.malloc_fn = tal_psram_malloc, .free_fn = tal_psram_free});
#else
    cJSON_InitHooks(&(cJSON_Hooks){.malloc_fn = tal_malloc, .free_fn = tal_free});
#endif

    tal_log_init(TAL_LOG_LEVEL_DEBUG, 1024, (TAL_LOG_OUTPUT_CB)tkl_log_output);

    PR_NOTICE("==========================================");
    PR_NOTICE("Tuya T5AI Pixel AI Chat Picture");
    PR_NOTICE("==========================================");
    PR_NOTICE("Project name:        %s", PROJECT_NAME);
    PR_NOTICE("App version:         %s", PROJECT_VERSION);
    PR_NOTICE("Product ID:          %s", TUYA_PRODUCT_ID);
    PR_NOTICE("Platform board:      %s", PLATFORM_BOARD);
    PR_NOTICE("==========================================");

    tal_kv_init(&(tal_kv_cfg_t){
        .seed = "vmlkasdh93dlvlcy",
        .key  = "dflfuap134ddlduq",
    });
    tal_sw_timer_init();
    tal_workq_init();
    tal_time_service_init();
    tal_cli_init();
    tuya_authorize_init();
    reset_netconfig_start();

    if (OPRT_OK != tuya_authorize_read(&g_license)) {
        g_license.uuid = TUYA_OPENSDK_UUID;
        g_license.authkey = TUYA_OPENSDK_AUTHKEY;
        PR_WARN("Replace TUYA_OPENSDK_UUID / TUYA_OPENSDK_AUTHKEY before production use");
    }

    rt = tuya_iot_init(&g_ai_client, &(const tuya_iot_config_t){
                                       .software_ver = PROJECT_VERSION,
                                       .productkey   = TUYA_PRODUCT_ID,
                                       .uuid         = g_license.uuid,
                                       .authkey      = g_license.authkey,
                                       .event_handler = user_event_handler_on,
                                       .network_check = user_network_check,
                                   });
    if (rt != OPRT_OK) {
        PR_ERR("tuya_iot_init failed: %d", rt);
        return;
    }

#if defined(ENABLE_LIBLWIP) && (ENABLE_LIBLWIP == 1)
    TUYA_LwIP_Init();
#endif

#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
    net_type |= NETCONN_WIFI;
#endif
    netmgr_init(net_type);
#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
    netmgr_conn_set(NETCONN_WIFI, NETCONN_CMD_NETCFG, &(netcfg_args_t){.type = NETCFG_TUYA_BLE | NETCFG_TUYA_WIFI_AP});
#endif

    rt = board_register_hardware();
    if (OPRT_OK != rt) {
        PR_ERR("board_register_hardware failed: %d", rt);
        return;
    }
    PR_NOTICE("Hardware initialized");

    rt = app_chat_bot_init();
    if (OPRT_OK != rt) {
        PR_ERR("app_chat_bot_init failed: %d", rt);
        return;
    }
    PR_NOTICE("AI chat initialized");

    /* BMI220 (chip_id 0x26): board API + BMI260 config firmware */
    PR_NOTICE("Initializing BMI220 IMU...");
    tal_system_sleep(200);
    g_bmi220_dev = board_bmi220_get_handle();
    if (g_bmi220_dev != NULL) {
        if (!board_bmi220_is_ready(g_bmi220_dev)) {
            rt = board_bmi220_init(g_bmi220_dev);
            if (OPRT_OK != rt) {
                PR_WARN("BMI220 init failed: %d", rt);
                g_bmi220_dev = NULL;
            } else {
                PR_NOTICE("BMI220 initialized successfully");
            }
        } else {
            PR_NOTICE("BMI220 already initialized");
        }
    } else {
        PR_WARN("BMI220 handle is NULL");
    }
    app_pixel_gravity_init(g_bmi220_dev);
    app_pixel_idle_init();

    rt = board_buzzer_init();
    if (OPRT_OK != rt) {
        PR_ERR("board_buzzer_init failed: %d", rt);
        return;
    }

    buzzer_demo_init_buttons();
    tal_system_sleep(500);
    buzzer_demo_play_startup_melody();
    pixel_art_init_registrations();

    rt = pixel_led_init();
    if (OPRT_OK == rt) {
        app_pixel_scroll_text_show_default();
        THREAD_CFG_T thrd_param = {0};
        thrd_param.stackDepth = 1024 * 4;
        thrd_param.priority = THREAD_PRIO_2;
        thrd_param.thrdname = "pixel_anim";
        rt = tal_thread_create_and_start(&g_pixels_thrd, NULL, NULL, pixel_led_animation_task, NULL, &thrd_param);
        if (OPRT_OK != rt) {
            PR_ERR("Failed to start pixel animation thread: %d", rt);
        }
    }

    tuya_iot_start(&g_ai_client);
    reset_netconfig_check();

    PR_NOTICE("==========================================");
    PR_NOTICE("Ready: voice AI chat + AI picture on pixel");
    PR_NOTICE("  OK Button: AI chat (wake / hold / mode)");
    PR_NOTICE("  A Button: switch pixel art animations");
    PR_NOTICE("  A Long Press: cycle all effect animations");
    PR_NOTICE("  B Button: melody / sand physics demo");
    PR_NOTICE("==========================================");

    while (1) {
        tuya_iot_yield(&g_ai_client);
    }
}

/**
 * @brief main
 *
 * @param argc
 * @param argv
 * @return void
 */
#if OPERATING_SYSTEM == SYSTEM_LINUX
void main(int argc, char *argv[])
{
    user_main();
}
#else

/* Tuya thread handle */
static THREAD_HANDLE ty_app_thread = NULL;

/**
 * @brief  task thread
 *
 * @param[in] arg:Parameters when creating a task
 * @return none
 */
static void tuya_app_thread(void *arg)
{
    user_main();

    tal_thread_delete(ty_app_thread);
    ty_app_thread = NULL;
}

void tuya_app_main(void)
{
    THREAD_CFG_T thrd_param = {0};
    thrd_param.stackDepth = 1024 * 8;
    thrd_param.priority = THREAD_PRIO_1;
    thrd_param.thrdname = "tuya_app_main";
    tal_thread_create_and_start(&ty_app_thread, NULL, NULL, tuya_app_thread, NULL, &thrd_param);
}
#endif