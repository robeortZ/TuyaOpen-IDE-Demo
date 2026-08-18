# T5-peripherals-example

优信传感器外设 demo：每个外设独立源文件，用宏开关自测。

## 快速开始

1. 编译烧录后，串口 **115200** 进入 `tuya>` CLI
2. 上电默认跑 `example_ds18b20`；`ls` 可看全部命令与接线
3. 切换 demo 会自动反初始化上一外设并释放引脚/PWM/timer
4. 详细说明：[`source/embedded/doc/README.md`](source/embedded/doc/README.md)

```bash
cd source/embedded
tos.py build
tos.py flash
```

## Layout

```
T5-peripherals-example/
├── .tuyaopen/              # IDE + AI metadata
├── source/
│   ├── embedded/
│   │   ├── include/app_periph_config.h   # 各外设 ENABLE_TEST_* 宏
│   │   ├── src/app_*.c                   # 每外设一份驱动+自测
│   │   └── doc/README.md                 # 接线方法 + 串口日志
│   └── miniapp/
├── tuyaopen.project.ini
└── README.md
```

## Surfaces

- **Embedded firmware** — `source/embedded/`。详见 `source/embedded/doc/README.md`。
- **Mini app (panel)** — `source/miniapp/`。
