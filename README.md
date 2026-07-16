# tuya-t5-pixel-tuya-t5-pixel-chat-picture

T5AI Pixel 智能像素屏固件：语音 AI 对话 + AI 生图 + 32×32 LED 矩阵展示。

硬件平台：`TUYA_T5AI_PIXEL` · 框架：`base` · 构建：`cd source/embedded && tos.py build`

---

## 功能清单

### 1. AI 语音与云端

| 功能 | 说明 |
|------|------|
| 语音对话 | 唤醒 → ASR → 云端 LLM → TTS 播放 |
| AI 生图 | 语音「生成 xxx 图片」→ 云端出图 → 存相册 → 像素屏显示 |
| 设备端 MCP | MQTT 连上后注册工具，云端可调用设备能力 |
| 配网 / 鉴权 | 涂鸦 IoT 绑定、UUID/AuthKey、Wi-Fi |

### 2. 像素屏文字

| 功能 | 说明 |
|------|------|
| 开机滚动字 | 默认 `Hi! it's TuyaOpen`，彩虹滚动 |
| 语音显示文字 | 「在屏幕上显示 xxx」→ 本地 ASR 或 MCP `pixel_display_text` |
| 中英混排 | ASCII 8×8 + 内置常用汉字约 256 字（16×16）；字库外汉字会被丢弃 |
| 字库扩展 | `source/embedded/tools/gen_cn_font.py` 可重新生成 `include/led_font_cn.h` |

### 3. AI 图片显示

| 功能 | 说明 |
|------|------|
| JPEG → 32×32 | 解码缩放后上屏 |
| BGR→RGB 修正 | 修正 TJpgDec 通道顺序，避免偏蓝 |
| 白底透明 | 近白像素不点亮，降低发热 |
| 单图模式 | 生图完成后立即显示当前图 |

### 4. AI 相册动画轮播（MCP）

| 功能 | 说明 |
|------|------|
| 做成动画 | 「把生成的图片做成动画」→ `pixel_picture_slideshow`（相册至少 2 张） |
| 单图特效播完再切下一张 | 每张图先播完当前特效，再进入下一张 |
| 换效果（不用记名） | 「换一种动画效果」→ `pixel_slideshow_cycle_effect` |

**轮播效果循环顺序：**

1. **像素雨**（默认）— 列错落下，雨丝扫过后露出图片  
2. **彩色涟漪** — 正弦水波 + 彩虹叠加  
3. **棋盘格（中心→外）** — 2×2 像素块翻转切换到下一张  
4. **棋盘格（外→内）** — 同上，扩散方向相反  

### 5. 本地动画 / 特效（按键切换）

| 模式 | 效果 |
|------|------|
| 0 | 滚动文字 |
| 1 | 呼吸变色 |
| 2 | 涟漪 |
| 3 | 2D 扩散波 |
| 4 | 雪花（6 重对称） |
| 5 | 列 / 行扫描 |
| 6 | 呼吸圆圈 |
| 7 | 跑马灯 |
| 8 | 颜色波浪（本地演示） |
| ≥9 | 内置像素画 GIF（马里奥、猫等约 10 套） |
| 沙盒 | 重力沙子物理演示 |

### 6. 传感器与按键交互

| 功能 | 说明 |
|------|------|
| BMI220 IMU | 重力感应，画面随姿态旋转对齐 |
| 沙子物理 | 加速度驱动沙粒运动（B 键长按） |
| 空闲时钟叠加 | 空闲时可叠加时钟 overlay |
| A 键 | 单击 / 双击切像素画；长按切全局动画模式 |
| B 键 | 单击播放《小星星》；双击停旋律；长按进入沙子模式 |
| 蜂鸣器 | 开机旋律 + 按键音效 |

### 7. 语音 MCP 工具

| 工具名 | 触发说法示例 |
|--------|--------------|
| `pixel_display_text` | 「在屏幕上显示 Hello / 你好」 |
| `pixel_picture_slideshow` | 「把生成的图片做成动画」 |
| `pixel_slideshow_cycle_effect` | 「换一种动画效果」 |

> 云端工作流需开启「设备端 MCP」。常用汉字可直接上屏；字库外汉字会被丢弃，可改写为常用词或 ASCII。

### 8. 已用硬件外设

- 32×32 WS2812 像素矩阵  
- 按键 OK / A / B  
- 音频（麦克风 + 喇叭）  
- LED 指示灯  
- BMI220 六轴 IMU  

### 9. 典型使用路径

```
开机 → 滚动欢迎语
  ↓
语音对话 / 生图 → 屏上显示 AI 图（白底透明）
  ↓
「做成动画」→ 像素雨等特效轮播相册
  ↓
「换一种效果」→ 涟漪 / 棋盘格 …
  ↓
按键 → 本地特效 / 像素画 / 沙子 / 音乐
```

---

## 工程布局

```
tuya-t5-pixel-tuya-t5-pixel-chat-picture/
├── .tuyaopen/              # IDE + AI metadata
│   ├── project.json
│   ├── status.json
│   └── architecture.json
├── source/
│   ├── embedded/           # 固件（tos.py build / flash）
│   └── miniapp/            # 面板小程序占位
├── tuyaopen.project.ini
└── README.md
```

## Surfaces

- **Embedded firmware** — `source/embedded/`。安装 TuyaOpen SDK 后用 `tos.py` 编译烧录。
- **Mini app (panel)** — `source/miniapp/`。可用 Tuya Panel App SDK 脚手架；见 `source/miniapp/README.md`。

## 构建与烧录

```bash
cd source/embedded
tos.py check
tos.py build
tos.py flash
```
