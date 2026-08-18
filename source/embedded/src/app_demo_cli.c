/**
 * @file app_demo_cli.c
 * @brief Serial CLI dispatcher for peripheral self-test demos
 * @version 1.2
 * @date 2026-08-13
 * @copyright Copyright (c) Tuya Inc.
 *
 * @note All demos are always linked. Switching calls previous demo's deinit
 *       to release GPIO / timer / PWM before the next init.
 */
#include "app_demo_cli.h"

#include "app_periph_config.h"
#include "app_dht11.h"
#include "app_buzzer.h"
#include "app_encoder.h"
#include "app_joystick.h"
#include "app_ldr.h"
#include "app_ds18b20.h"
#include "app_button.h"
#include "app_gpio_write.h"
#include "app_gpio_read.h"
#include "tal_api.h"
#include "tal_cli.h"

#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* ---------------------------------------------------------------------------
 * Type definitions
 * --------------------------------------------------------------------------- */
typedef OPERATE_RET (*demo_init_fn)(void);
typedef OPERATE_RET (*demo_once_fn)(void);
typedef void (*demo_deinit_fn)(void);

typedef struct {
    const char *name;
    const char *brief;
    const char *wiring;
    demo_init_fn init;
    demo_once_fn once;
    demo_deinit_fn deinit; /* release pins / timers / PWM */
} APP_DEMO_ENTRY_T;

/* ---------------------------------------------------------------------------
 * File scope variables
 * --------------------------------------------------------------------------- */
static const APP_DEMO_ENTRY_T *s_active = NULL;
static uint8_t s_inited = 0;

/* ---------------------------------------------------------------------------
 * Demo table (always compiled in)
 * --------------------------------------------------------------------------- */
static const APP_DEMO_ENTRY_T s_demos[] = {
    {
        .name = "example_button",
        .brief = "External button toggles board LED",
        .wiring =
            "  外接按键 -> 板子(tuya-t5ai-core):\r\n"
            "    Signal / OUT -> P18 (GPIO18)\r\n"
            "    GND          -> GND\r\n"
            "    VCC(若有)    -> 3.3V\r\n"
            "  说明: 低有效(按下接地); 单击翻转板载 LED(GPIO9)\r\n"
            "  启动: example_button (上电默认)\r\n"
            "  占用: GPIO18 (切换/停止时释放按键; LED 由 iot 常驻)",
        .init = app_button_test_init,
        .once = app_button_test_once,
        .deinit = app_button_test_deinit,
    },
    {
        .name = "example_gpio_write",
        .brief = "GPIO output write/toggle",
        .wiring =
            "  GPIO 写 (输出):\r\n"
            "    默认脚 P19 — 可用 CLI: gpio_w pin <n> 或 example_gpio_write <n>\r\n"
            "    万用表/外接 LED(限流) 接到该脚与 GND 观察高低翻转\r\n"
            "  启动: example_gpio_write\r\n"
            "  占用: 当前输出脚 (切换/停止时释放)",
        .init = app_gpio_write_test_init,
        .once = app_gpio_write_test_once,
        .deinit = app_gpio_write_test_deinit,
    },
    {
        .name = "example_gpio_read",
        .brief = "GPIO input read",
        .wiring =
            "  GPIO 读 (输入上拉):\r\n"
            "    默认脚 P20 — 可用 CLI: gpio_r pin <n> 或 example_gpio_read <n>\r\n"
            "    悬空=HIGH; 对 GND 短接=LOW\r\n"
            "  启动: example_gpio_read\r\n"
            "  占用: 当前输入脚 (切换/停止时释放)",
        .init = app_gpio_read_test_init,
        .once = app_gpio_read_test_once,
        .deinit = app_gpio_read_test_deinit,
    },
    {
        .name = "example_ds18b20",
        .brief = "DS18B20 1-Wire temperature",
        .wiring =
            "  三线 DS18B20 -> 板子(tuya-t5ai-core):\r\n"
            "    VCC -> 3.3V\r\n"
            "    GND -> GND\r\n"
            "    DQ / DATA -> P7 (GPIO7)\r\n"
            "  说明: DQ 建议外接 4.7k 上拉到 3.3V (模块常已带)\r\n"
            "  启动: example_ds18b20\r\n"
            "  占用: GPIO7 + timer0 (切换/停止时释放)",
        .init = app_ds18b20_test_init,
        .once = app_ds18b20_test_once,
        .deinit = app_ds18b20_test_deinit,
    },
    {
        .name = "example_ldr",
        .brief = "Photoresistor LDR (AO)",
        .wiring =
            "  三线光敏模块 -> 板子(tuya-t5ai-core):\r\n"
            "    VCC -> 3.3V (勿接5V)\r\n"
            "    GND -> GND\r\n"
            "    AO / SIG -> P23 (GPIO23 / ADC0_CH3)\r\n"
            "  说明: AO 必须接 ADC; 上电时保持当前光照做 ambient 校准\r\n"
            "  启动: example_ldr\r\n"
            "  占用: ADC0 CH3 (切换/停止时释放)",
        .init = app_ldr_test_init,
        .once = app_ldr_test_once,
        .deinit = app_ldr_test_deinit,
    },
    {
        .name = "example_joystick",
        .brief = "Analog XY joystick VRx/VRy/SW",
        .wiring =
            "  模块 -> 板子(tuya-t5ai-core):\r\n"
            "    VCC / 5V丝印 -> 3.3V (勿接5V)\r\n"
            "    GND         -> GND\r\n"
            "    VRx         -> P24 (GPIO24 / ADC0_CH2)\r\n"
            "    VRy         -> P25 (GPIO25 / ADC0_CH1)\r\n"
            "    SW          -> P6  (GPIO6)\r\n"
            "  说明: VRx/VRy 必须 ADC; SW 普通 GPIO\r\n"
            "  启动: example_joystick\r\n"
            "  占用: ADC0 CH1/CH2 + GPIO6 (切换/停止时释放)",
        .init = app_joystick_test_init,
        .once = app_joystick_test_once,
        .deinit = app_joystick_test_deinit,
    },
    {
        .name = "example_encoder",
        .brief = "Rotary encoder CLK/DT/SW",
        .wiring =
            "  模块 -> 板子(tuya-t5ai-core):\r\n"
            "    + / VCC -> 3.3V\r\n"
            "    - / GND -> GND\r\n"
            "    CLK    -> P3 (GPIO3)\r\n"
            "    DT     -> P4 (GPIO4)\r\n"
            "    SW     -> P5 (GPIO5)\r\n"
            "  说明: 普通 GPIO 即可; 旋转看 position, 按下看 SW\r\n"
            "  启动: example_encoder\r\n"
            "  占用: GPIO3/4/5 (切换/停止时会反初始化释放)",
        .init = app_encoder_test_init,
        .once = app_encoder_test_once,
        .deinit = app_encoder_test_deinit,
    },
    {
        .name = "example_dht11",
        .brief = "DHT11 temperature & humidity",
        .wiring =
            "  模块 -> 板子(tuya-t5ai-core):\r\n"
            "    VCC  -> 3.3V\r\n"
            "    GND  -> GND\r\n"
            "    DATA -> P2 (GPIO2)\r\n"
            "  说明: DATA 一般模块自带上拉; 采样间隔 >= 2s\r\n"
            "  启动: example_dht11\r\n"
            "  占用: GPIO2 + timer0 (切换/停止时会反初始化释放)",
        .init = app_dht11_test_init,
        .once = app_dht11_test_once,
        .deinit = app_dht11_test_deinit,
    },
    {
        .name = "example_buzzer",
        .brief = "Passive buzzer (PWM melody)",
        .wiring =
            "  模块 -> 板子(tuya-t5ai-core):\r\n"
            "    信号/I/O -> P8 (GPIO8 / PWM6, 排针丝印 P8)\r\n"
            "    VCC(三线) -> 3.3V\r\n"
            "    GND      -> GND\r\n"
            "  说明: 必须用无源蜂鸣器; T5AI 固定 PWM6<->P8\r\n"
            "  启动: example_buzzer\r\n"
            "  占用: PWM6/P8 (切换/停止时会反初始化释放)",
        .init = app_buzzer_test_init,
        .once = app_buzzer_test_once,
        .deinit = app_buzzer_test_deinit,
    },
};

/* ---------------------------------------------------------------------------
 * Function implementations
 * --------------------------------------------------------------------------- */
/**
 * @brief Echo a single line to CLI (and log)
 * @param[in] s null-terminated string
 * @return none
 */
static void __demo_echo(const char *s)
{
    char buf[160];

    if (s == NULL) {
        return;
    }
    snprintf(buf, sizeof(buf), "%s", s);
    tal_cli_echo(buf);
    PR_NOTICE("%s", s);
}

/**
 * @brief Print a multi-line wiring block
 * @param[in] wiring wiring instruction text
 * @return none
 */
static void __demo_echo_wiring(const char *wiring)
{
    char line[120];
    uint32_t i = 0;
    uint32_t n = 0;

    if (wiring == NULL) {
        return;
    }
    while (wiring[i] != '\0') {
        if (wiring[i] == '\r') {
            i++;
            continue;
        }
        if (wiring[i] == '\n') {
            line[n] = '\0';
            if (n > 0U) {
                __demo_echo(line);
            }
            n = 0;
            i++;
            continue;
        }
        if (n + 1U < sizeof(line)) {
            line[n++] = wiring[i];
        }
        i++;
    }
    if (n > 0U) {
        line[n] = '\0';
        __demo_echo(line);
    }
}

/**
 * @brief Print CLI usage
 * @return none
 */
static void __demo_print_usage(void)
{
    __demo_echo("Usage:");
    __demo_echo("  ls                          - 列出全部外设命令与接线摘要");
    __demo_echo("  example_<name>              - 启动外设 demo, 如 example_dht11");
    __demo_echo("  demo list|stop|status       - 详细接线 / 停止并释放 / 状态");
    __demo_echo("  help                        - 系统全部 CLI 命令");
}

/**
 * @brief Find demo entry by name
 * @param[in] name demo name
 * @return entry pointer or NULL
 */
static const APP_DEMO_ENTRY_T *__demo_find(const char *name)
{
    uint32_t i = 0;

    if (name == NULL) {
        return NULL;
    }
    for (i = 0; i < (sizeof(s_demos) / sizeof(s_demos[0])); i++) {
        if (strcmp(s_demos[i].name, name) == 0) {
            return &s_demos[i];
        }
    }
    return NULL;
}

/**
 * @brief Deinit active demo and clear selection
 * @return none
 */
static void __demo_stop_active(void)
{
    if (s_active == NULL) {
        return;
    }
    if (s_active->deinit != NULL) {
        s_active->deinit();
    }
    PR_NOTICE("demo: '%s' stopped, resources released", s_active->name);
    s_active = NULL;
}

/**
 * @brief Print all demos with wiring instructions
 * @return none
 */
static void __demo_cmd_list(void)
{
    uint32_t i = 0;
    char line[96];

    __demo_echo("=== Peripheral demos (先接线, 再输入命令名) ===");
    for (i = 0; i < (sizeof(s_demos) / sizeof(s_demos[0])); i++) {
        snprintf(line, sizeof(line), "[%s] %s", s_demos[i].name, s_demos[i].brief);
        __demo_echo(line);
        __demo_echo("Wiring:");
        __demo_echo_wiring(s_demos[i].wiring);
        __demo_echo("---");
    }
    if (s_active != NULL) {
        snprintf(line, sizeof(line), "Running: %s", s_active->name);
        __demo_echo(line);
    } else {
        __demo_echo("Running: (none)");
    }
}

/**
 * @brief Start a demo by name (deinit previous first)
 * @param[in] name demo name
 * @return none
 */
static void __demo_cmd_start(const char *name)
{
    const APP_DEMO_ENTRY_T *entry = NULL;
    OPERATE_RET rt = OPRT_OK;
    char line[96];

    if (name != NULL && (strcmp(name, "stop") == 0 || strcmp(name, "none") == 0)) {
        __demo_stop_active();
        __demo_echo("demo stopped");
        return;
    }

    entry = __demo_find(name);
    if (entry == NULL) {
        snprintf(line, sizeof(line), "Unknown demo '%s'. Use: help 或 demo list", name ? name : "");
        __demo_echo(line);
        __demo_print_usage();
        return;
    }

    if (s_active == entry) {
        snprintf(line, sizeof(line), "demo '%s' already running", entry->name);
        __demo_echo(line);
        return;
    }

    if (s_active != NULL) {
        snprintf(line, sizeof(line), "switching: release '%s' then start '%s'",
                 s_active->name, entry->name);
        __demo_echo(line);
    }
    __demo_stop_active();

    __demo_echo("Wiring reminder (启动前请确认已按此接线):");
    __demo_echo_wiring(entry->wiring);

    rt = entry->init();
    if (rt != OPRT_OK) {
        snprintf(line, sizeof(line), "demo '%s' init failed: %d", entry->name, (int)rt);
        __demo_echo(line);
        return;
    }

    s_active = entry;
    snprintf(line, sizeof(line), "demo '%s' started. stop: demo stop", entry->name);
    __demo_echo(line);
}

/**
 * @brief CLI handler: demo [list|stop|status|<name>]
 * @param[in] argc argument count
 * @param[in] argv argument vector
 * @return none
 */
static void __cli_demo(int argc, char *argv[])
{
    if (argc < 2) {
        __demo_print_usage();
        return;
    }

    if (strcmp(argv[1], "list") == 0 || strcmp(argv[1], "help") == 0) {
        __demo_cmd_list();
        return;
    }
    if (strcmp(argv[1], "status") == 0) {
        if (s_active != NULL) {
            char line[96];
            snprintf(line, sizeof(line), "Running: %s — %s", s_active->name, s_active->brief);
            __demo_echo(line);
            __demo_echo("Wiring:");
            __demo_echo_wiring(s_active->wiring);
        } else {
            __demo_echo("Running: (none). Use: help / demo list");
        }
        return;
    }
    if (strcmp(argv[1], "stop") == 0) {
        __demo_stop_active();
        __demo_echo("demo stopped");
        return;
    }

    __demo_cmd_start(argv[1]);
}

/**
 * @brief CLI: example_dht11
 * @param[in] argc unused
 * @param[in] argv unused
 * @return none
 */
static void __cli_example_dht11(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    __demo_cmd_start("example_dht11");
}

/**
 * @brief CLI: example_buzzer
 * @param[in] argc unused
 * @param[in] argv unused
 * @return none
 */
static void __cli_example_buzzer(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    __demo_cmd_start("example_buzzer");
}

/**
 * @brief CLI: example_encoder
 * @param[in] argc unused
 * @param[in] argv unused
 * @return none
 */
static void __cli_example_encoder(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    __demo_cmd_start("example_encoder");
}

/**
 * @brief CLI: example_joystick
 * @param[in] argc unused
 * @param[in] argv unused
 * @return none
 */
static void __cli_example_joystick(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    __demo_cmd_start("example_joystick");
}

/**
 * @brief CLI: example_ldr
 * @param[in] argc unused
 * @param[in] argv unused
 * @return none
 */
static void __cli_example_ldr(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    __demo_cmd_start("example_ldr");
}

/**
 * @brief CLI: example_ds18b20
 * @param[in] argc unused
 * @param[in] argv unused
 * @return none
 */
static void __cli_example_ds18b20(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    __demo_cmd_start("example_ds18b20");
}

/**
 * @brief CLI: example_button
 * @param[in] argc unused
 * @param[in] argv unused
 * @return none
 */
static void __cli_example_button(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    __demo_cmd_start("example_button");
}

/**
 * @brief CLI: example_gpio_write [pin]
 * @param[in] argc argc
 * @param[in] argv argv
 * @return none
 */
static void __cli_example_gpio_write(int argc, char *argv[])
{
    if (argc >= 2) {
        (void)app_gpio_write_set_pin((uint32_t)atoi(argv[1]));
    }
    __demo_cmd_start("example_gpio_write");
}

/**
 * @brief CLI: example_gpio_read [pin]
 * @param[in] argc argc
 * @param[in] argv argv
 * @return none
 */
static void __cli_example_gpio_read(int argc, char *argv[])
{
    if (argc >= 2) {
        (void)app_gpio_read_set_pin((uint32_t)atoi(argv[1]));
    }
    __demo_cmd_start("example_gpio_read");
}

static void __cli_ls(int argc, char *argv[]);

static cli_cmd_t s_demo_cmds[] = {
    {
        .name = "ls",
        .help = "列出全部外设 demo 命令与接线摘要",
        .func = __cli_ls,
    },
    {
        .name = "demo",
        .help = "demo list|stop|status | 管理 example_* ; 切换会反初始化上一外设",
        .func = __cli_demo,
    },
    {
        .name = "example_button",
        .help = "外接按键 | Signal->P18(低有效) 单击翻转板载LED | 上电默认",
        .func = __cli_example_button,
    },
    {
        .name = "example_gpio_write",
        .help = "GPIO写 | 默认P19; example_gpio_write [pin]; gpio_w pin/high/low/toggle",
        .func = __cli_example_gpio_write,
    },
    {
        .name = "example_gpio_read",
        .help = "GPIO读 | 默认P20上拉; example_gpio_read [pin]; gpio_r pin/status",
        .func = __cli_example_gpio_read,
    },
    {
        .name = "example_ds18b20",
        .help = "DS18B20温度 | 接线: VCC->3.3V GND->GND DQ->P7",
        .func = __cli_example_ds18b20,
    },
    {
        .name = "example_ldr",
        .help = "光敏电阻 | 接线: VCC->3.3V GND->GND AO->P23(ADC CH3)",
        .func = __cli_example_ldr,
    },
    {
        .name = "example_joystick",
        .help = "XY摇杆 | 接线: VCC->3.3V GND->GND VRx->P24 VRy->P25 SW->P6",
        .func = __cli_example_joystick,
    },
    {
        .name = "example_encoder",
        .help = "旋转编码器 | 接线: VCC->3.3V GND->GND CLK->P3 DT->P4 SW->P5",
        .func = __cli_example_encoder,
    },
    {
        .name = "example_dht11",
        .help = "DHT11温湿度 | 接线: VCC->3.3V, GND->GND, DATA->P2(GPIO2) | 占用GPIO2+timer0",
        .func = __cli_example_dht11,
    },
    {
        .name = "example_buzzer",
        .help = "无源蜂鸣器 | 接线: 信号->P8(GPIO8/PWM6), VCC->3.3V, GND->GND | 占用PWM6",
        .func = __cli_example_buzzer,
    },
};

/**
 * @brief CLI: ls — list all peripheral demo commands
 * @param[in] argc unused
 * @param[in] argv unused
 * @return none
 */
static void __cli_ls(int argc, char *argv[])
{
    uint32_t i = 0;
    char line[168];

    (void)argc;
    (void)argv;

    __demo_echo("=== Peripheral demo commands ===");
    for (i = 0; i < (sizeof(s_demo_cmds) / sizeof(s_demo_cmds[0])); i++) {
        snprintf(line, sizeof(line), "%-16s  %s",
                 s_demo_cmds[i].name,
                 s_demo_cmds[i].help ? s_demo_cmds[i].help : "");
        __demo_echo(line);
    }
    if (s_active != NULL) {
        snprintf(line, sizeof(line), "Running: %s", s_active->name);
        __demo_echo(line);
    } else {
        __demo_echo("Running: (none)");
    }
    __demo_echo("Tip: demo list 查看更详细接线; demo stop 停止并释放资源");
}

/**
 * @brief Register demo CLI commands and print usage hint
 * @return OPRT_OK on success
 * @note Call after tal_cli_init()
 */
OPERATE_RET app_demo_cli_init(void)
{
    int rt = 0;

    if (s_inited) {
        return OPRT_OK;
    }

    rt = tal_cli_cmd_register(s_demo_cmds, (uint8_t)(sizeof(s_demo_cmds) / sizeof(s_demo_cmds[0])));
    if (rt != OPRT_OK) {
        PR_ERR("demo cli: register failed %d", rt);
        return (OPERATE_RET)rt;
    }

    s_inited = 1;
    app_gpio_write_cli_register();
    app_gpio_read_cli_register();
    PR_NOTICE("========================================");
    PR_NOTICE("Peripheral demo CLI ready (115200)");
    PR_NOTICE("  ls                  - 列出全部外设命令");
    PR_NOTICE("  example_button      - 外接按键→翻转板载LED (上电默认)");
    PR_NOTICE("  example_gpio_write  - GPIO写(默认P19) gpio_w pin <n>");
    PR_NOTICE("  example_gpio_read   - GPIO读(默认P20) gpio_r pin <n>");
    PR_NOTICE("  example_ds18b20     - DS18B20");
    PR_NOTICE("  example_ldr         - 光敏电阻");
    PR_NOTICE("  example_joystick    - XY摇杆");
    PR_NOTICE("  example_encoder     - 旋转编码器");
    PR_NOTICE("  example_dht11       - DHT11");
    PR_NOTICE("  example_buzzer      - 蜂鸣器");
    PR_NOTICE("  demo stop           - 停止并释放当前外设");
    PR_NOTICE("========================================");

    /* Boot default — change APP_DEMO_DEFAULT_NAME in app_periph_config.h */
    if (APP_DEMO_DEFAULT_NAME[0] != '\0') {
        PR_NOTICE("boot default demo: %s", APP_DEMO_DEFAULT_NAME);
        __demo_cmd_start(APP_DEMO_DEFAULT_NAME);
    }
    return OPRT_OK;
}

/**
 * @brief Run one tick of the currently selected demo (from main loop)
 * @return none
 */
void app_demo_cli_poll(void)
{
    if (s_active != NULL && s_active->once != NULL) {
        (void)s_active->once();
    }
}
