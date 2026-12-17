English | [简体中文](./README_zh.md)

# Ki-Board AI Desktop Assistant

A desktop AI voice interactive terminal built on **TuyaOpen SDK** and **T5AI (BK7258)**. It integrates a 320×240 color LCD, 6 mechanical keys with per-key RGB LED guides, and a rotary encoder knob—delivering an animated desktop pet, AI voice chat, smart voice-driven Todo reminders, daily utilities, and classic mini-games.

## Key Features

- **Animated Desktop Pet**: Interactive mascot with blinking, breathing, tail wagging, spinning, jumping, and speech-bubble feedback.
- **AI Voice Chat**: Hold **K5** to talk (push-to-talk, release to send) with cloud ASR, streaming text replies, TTS playback, and music control.
- **Voice Todo & Timed Reminders**: Create, query, complete, or clear todos by voice (e.g. *"Remind me to order takeout at 6:30 PM"*), with automatic Chinese/24h time & countdown parsing and scheduled voice + bubble reminders.
- **Interactive Key LED Guides**: 7 RGB LEDs aligned with the mechanical keys for intuitive operation:
  - **K1 (White)**: Back / Exit
  - **K6 (Pink)**: Confirm / Toggle
  - **K5 (Green Blinking)**: Hold-to-talk voice prompt
- **Bilingual UI (ZH / EN)**: Defaults to Simplified Chinese; switch between Chinese and English anytime in **Dock → Settings → Language** (persisted in Flash).
- **Light & Dark Themes**: Toggle in Settings or via voice commands.
- **Built-in Apps & Mini-Games**:
  - Utilities: **Chat**, **Todo List**, **Weather** (cloud city & live conditions), **Calendar**
  - Games: **Snake**, **2048**, **8-Ball Pool** (solo hot-seat and dual-device AP/LAN multiplayer)

## Controls

| Input | Action |
|---|---|
| **Knob Rotate** | Navigate lists, scroll chat history, switch months, aim cue |
| **Knob Click / K6** | Confirm, toggle todo done, open selected item |
| **Knob Long Press** | Open / return to App Dock |
| **Hold K5** | Push-to-talk voice chat (release to send) |
| **K1** | Back / Exit current view |
| **K2 / K4 / K5 / K6** | Directional keys in games (Up / Left / Down / Right) |

## Hardware & Environment

- **SoC**: Tuya T5AI (BK7258)
- **Board**: `TUYA_T5AI_CORE` + Ki-Board expansion board
- **SDK**: TuyaOpen (`base` framework + LVGL v9)

## Build & Flash

```bash
# 1. Initialize TuyaOpen environment (from TuyaOpen repo root)
. ./export.sh

# 2. Build firmware
cd apps/ki-board-on-qianwen
tos.py build

# 3. Flash to device (replace with your serial port)
tyutool_cli write -d t5 -f dist/ki-board-on-qianwen_1.0.3/ki-board-on-qianwen_QIO_1.0.3.bin -p <serial_port>
```

## Getting Started

1. Power on the device and pair it using the **Tuya Smart App** (BLE / SoftAP).
2. On the Home screen, hold **K5** to chat or add a voice todo reminder.
3. Long-press the rotary knob to open the **Dock**, then open **Settings** to switch language, theme, volume, or re-pair Wi-Fi.
