# T5 外设自测说明

板型：`tuya-t5ai-core`。上电默认 **`example_ds18b20`**。CLI：`ls` / `example_*` / `demo stop`（115200）。

默认项：`APP_DEMO_DEFAULT_NAME`（`include/app_periph_config.h`）。

```bash
cd source/embedded && tos.py build && tos.py flash
```

---

## 0. 涂鸦配网 / App 开关灯（`iot_init`，并行）

参考 `TuyaOpenSDK/apps/tuya_cloud/switch_demo`。上电调用 **`app_iot_init()`**，独立 yield 线程跑云端；切换 `example_*` / `demo stop` **不会停掉配网与 MQTT**。

| 项 | 说明 |
|---|---|
| 产品 | 平台「一路开关」类产品，标准 bool **DPID=1** |
| 灯 | 板载指示灯 **GPIO9**（TDL `led`）；可外接同脚负载或继电器 |
| 配网 | BLE + Wi-Fi AP（涂鸦 App） |
| 凭证 | UUID/AuthKey：板载授权或 `auth`；**PID 推荐串口设置**（KV 持久化） |

```text
pid                    # 查看当前 PID
pid <product_id>       # 写入 KV 并重启生效（8~16 位字母数字）
pid clear              # 清除 KV，下次用 tuya_config.h 默认值
switch on|off|status   # 本地+上报
iot_reset              # 解绑并重置配网（换 PID 后建议执行）
auth <uuid> <authkey>  # 仅当板子无授权时需要
```

换产品后：`pid <新PID>` → 重启 → `iot_reset` → App 用该产品重新配网。

---

## 1. DS18B20 温度（上电默认）

三线模块：

| 模块 | 开发板 |
|---|---|
| VCC | **3.3V** |
| GND | **GND** |
| DQ / DATA | **P7（GPIO7）** |

DQ 建议 4.7k 上拉到 3.3V（很多模块已带）。占用：GPIO7 + timer0。

```text
example_ds18b20
```

### 实测结果（已通过）

接线：VCC→3.3V，GND→GND，DQ→P7。室温约 27～28 °C，读数稳定、步进合理。

```text
ds18b20 scratch: BB 01 ... CRC=53 raw=443
ds18b20: temperature=27.68 C
ds18b20 scratch: BD 01 ... CRC=C0 raw=445
ds18b20: temperature=27.81 C
ds18b20 scratch: BE 01 ... CRC=05 raw=446
ds18b20: temperature=27.87 C
ds18b20 scratch: C2 01 ... CRC=8F raw=450
ds18b20: temperature=28.12 C
ds18b20 scratch: C4 01 ... CRC=1C raw=452
ds18b20: temperature=28.25 C
```

说明：`raw` 为 DS18B20 原始值（单位 1/16 °C），例如 `raw=443` → `443/16 ≈ 27.68 °C`。

若出现 `no presence`：检查电源/地/DQ，以及上拉电阻。

---

## 2. 光敏电阻 LDR

AO→**P23** → `example_ldr`

---

## 3. XY 摇杆

VRx→**P24**，VRy→**P25**，SW→**P6** → `example_joystick`

---

## 4. 旋转编码器

CLK→**P3**，DT→**P4**，SW→**P5** → `example_encoder`

---

## 5. DHT11

DATA→**P2** → `example_dht11`

---

## 6. 无源蜂鸣器

信号→**P8** → `example_buzzer`
