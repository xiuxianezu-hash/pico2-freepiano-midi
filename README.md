# Pico 2 FreePiano USB MIDI Converter

基于 **Raspberry Pi Pico 2 (RP2350)** 的 USB 键盘 → USB MIDI 转换器，1:1 复刻 FreePiano 2.2.2 官方默认键位（`freepiano.map`）。

Pico 2 只有一套硬件 USB 控制器，因此采用**双 USB 口分工**：

- **原生 micro-USB 口**：USB MIDI Device，连电脑，被 macOS / Windows 识别为 MIDI 输入设备 `Pico 2`
- **PIO-USB Host 口（GP12/GP13）**：外接 USB 键盘，读取 HID 报告并转换成 MIDI 音符

```text
USB 键盘 ──[GP12 D+ / GP13 D-]── PIO-USB Host (core1)
                                        │ HID Boot 报告 (8 字节)
                                        ▼
                            FreePiano 80 键映射表 + 演奏参数层
                                        │ SPSC 原子队列 (跨核)
                                        ▼
                           USB MIDI Device (core0) ──[原生 USB]── Mac / DAW / FreePiano
```

## 功能特性

| 阶段 | 功能 | 说明 |
|---|---|---|
| 1 | 80 键音符映射 | 1:1 复刻 `freepiano.map` L8~L91，左手主键盘 CH1/vel80，右手小键盘 CH2/vel100 |
| 1 | ESC 延音 | `CC64` 延音切换 + `CC123` All Notes Off |
| 2 | F1~F12 演奏参数 | 分组 / 曲调变调 / 左右手八度 / 左右手力度，在固件内直接改变输出音高与力度 |
| 3 | 板载双 LED 反馈 | WS2812 9 态颜色反馈键盘连接与输入输出，GP25 单色灯指示按键瞬时信号 |
| 调试 | 串口 HID 注入 | 无需真实键盘即可注入键码，完整跑通 MIDI 链路 |

> **重要**：USB 键盘发的是 **HID Usage ID**（`a`=0x04、`z`=0x1D、小键盘 `1`=0x59），不是 ASCII 码（`a`=0x61）。映射表按 HID 键值建立，与 `freepiano.map` 逐行对应。

## 硬件速览

适用主板：**ABrobot 树莓派 RP2350 开发板 USBA 款**（Pico 2 形态，带 USB-A 扩展口与板载 WS2812）。

| 引脚 / 接口 | 用途 |
|---|---|
| GP12 | PIO-USB Host **D+**（USB2 扩展口 pin3） |
| GP13 | PIO-USB Host **D−**（USB2 扩展口 pin2） |
| GP16 | LED1 WS2812-2020 RGB DIN（USB / 键盘状态颜色） |
| GP25 | LED5 单色 LED，高电平亮（键盘按键信号） |
| 原生 micro-USB | USB MIDI Device → 电脑 |

完整的 BOM、原理图依据、接线注意、颜色状态表、PIO 资源隔离见 **[docs/HARDWARE.md](docs/HARDWARE.md)**。

## 目录结构

```text
pico2_freepiano_midi/
├── pico2_freepiano_midi.ino   # 主程序：双核分工、HID 差分、SPSC 队列、USB MIDI、串口命令
├── freepiano_keymap.h         # 80 条音符映射表（1:1 freepiano.map，附原始行号）
├── freepiano_params.h         # F1~F12 演奏参数层（4 组参数、32 位原子快照）
├── status_led.h               # WS2812 PIO1 SM0 驱动 + 9 态颜色机 + GP25 信号灯
├── tools/
│   ├── midi_monitor.py        # macOS CoreMIDI 设备枚举 + 串口注入 + 原始字节解析
│   ├── live_check.py          # 实时监听串口 HID 报告与 Mac MIDI 包
│   ├── stage2_test.py         # 阶段 2 参数变换端到端断言（25 项）
│   └── stage3_led_test.py     # 阶段 3 LED 状态机端到端断言（18 项）
└── docs/
    └── HARDWARE.md            # 硬件接线与状态指示手册
```

## 依赖与构建

| 依赖 | 版本 / 来源 |
|---|---|
| arduino-pico 核心 | 6.1.1（`rp2040:rp2040`，内置 Adafruit TinyUSB 3.7.7） |
| Pico PIO USB | `sekigon-gonnoc/Pico-PIO-USB` 0.7.3，安装到 `~/Documents/Arduino/libraries/Pico-PIO-USB` |
| 其他 | 无外部库；WS2812 PIO 指令内嵌于 `status_led.h` |

Arduino IDE 板级设置（**必须**）：

```text
Board      : Raspberry Pi Pico 2
CPU Speed  : 240 MHz     (PIO-USB 要求 120/240 MHz，默认 150 MHz 不可用)
USB Stack  : Adafruit TinyUSB
Debug Port : Serial
```

命令行等价：

```bash
arduino-cli compile \
  --fqbn "rp2040:rp2040:rpipico2:freq=240,usbstack=tinyusb,dbgport=Serial" \
  --build-path .build .
```

烧录（macOS 下若 UF2 盘未自动挂载，用 picotool 直写）：

```bash
# 1200bps 触发 BOOTSEL
python3 -c "import serial,time; s=serial.Serial('/dev/cu.usbmodem21101',1200,timeout=0.5); s.dtr=False; time.sleep(0.3); s.close()"
PICOTOOL=$(find ~/Library/Arduino15/packages/rp2040/tools/pqt-picotool -name picotool -type f | head -1)
"$PICOTOOL" load .build/pico2_freepiano_midi.ino.uf2 -f -x
```

关键坑：

1. `#include <pio_usb.h>` **必须**排在 `<Adafruit_TinyUSB.h>` 之前，否则 `tusb_config_rp2040.h` 的 `__has_include` 检测不到、Host 栈不会启用。
2. CPU 必须 240 MHz，否则 PIO-USB 时钟报错。
3. PIO-USB Host 占 PIO0 的 SM0/SM1/SM2，WS2812 固定用 PIO1 SM0，两者完全隔离。

## 串口调试命令

串口 `/dev/cu.usbmodem21101`，115200 8N1。

| 命令 | 作用 | 示例 |
|---|---|---|
| `S` | 查看挂载状态、VID/PID、HID 接口、LED 状态 | `S` |
| `P` | 查看当前演奏参数（分组/曲调/八度/力度） | `P` |
| `K <hid_hex> [d\|u\|t]` | 注入 HID Usage ID（按下/松开/点按） | `K 04 t` → `a` |
| `C <char> [d\|u\|t]` | 用 ASCII 字符注入（自动转 HID 码） | `C a t`、`C 1 t` |
| `R <mod> <k1>..<k6>` | 注入完整 8 字节 Boot 报告 | `R 00 04 05 00 00 00 00` |
| `L <mode> [ms]` | 强制 WS2812 显示 0~8 号颜色自检，默认 3000 ms | `L 4 1000` |
| `?` | 打印全部帮助 | `?` |

## 按键映射概览

主键盘（左手，CH1，力度 80）：`shift=b1`、`z=c2` … `back=a6`，五排全为自然音。
小键盘与方向/编辑键区（右手，CH2，力度 100）：`left=c3` … `pgup=a6`。

| 键 | HID | 固件行为 |
|---|---|---|
| ESC | `29` | 延音关闭（`CC64=0` + `CC123`），松开恢复 `CC64=127` |
| F1 / F2 | `3A`/`3B` | 演奏分组 0~3 循环切换 |
| F3 / F4 | `3C`/`3D` | 曲调 KeySignature ±1（范围 -4~+7，五度圈） |
| F5 / F6 | `3E`/`3F` | 左手八度 ±12 半音（范围 -4~+4） |
| F7 / F8 | `40`/`41` | 右手八度 ±12 半音（范围 -4~+4） |
| F9 / F10 | `42`/`43` | 左手力度 ±1（1~127） |
| F11 / F12 | `44`/`45` | 右手力度 ±1（1~127） |
| PrintScreen / ScrollLock / Pause | `46`/`47`/`48` | FreePiano 内部 Play/Record/Menu，仅串口提示，不产生 MIDI |

完整 80 条逐行映射见 `freepiano_keymap.h`。

## 测试（macOS 实测通过）

```bash
python3 tools/midi_monitor.py       # CoreMIDI 设备列举 + 串口注入 + 原始 MIDI 字节解析
python3 tools/stage2_test.py        # 25 PASS / 0 FAIL：参数变换端到端断言
python3 tools/stage3_led_test.py    # 18 PASS / 0 FAIL：LED 状态机 + MIDI 收包
python3 tools/live_check.py 20      # 实时监听 20 秒串口 HID 报告与 Mac MIDI 包
```

运行自动化测试时请**暂停真实键盘按键**，避免并发按键混入抓包导致断言误判。

实测环境：macOS CoreMIDI 设备名 `Pico 2`（`offline=0`），USB VID/PID `239A:CAFE`，键为 Ajazz AK820 2.4G 接收器 `1A2C:8FFF`，固件占用 Flash 90796 B (2%) / RAM 35092 B (6%)。
