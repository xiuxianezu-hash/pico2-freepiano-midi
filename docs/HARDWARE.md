# 硬件接线与状态指示手册

适用硬件：**ABrobot 树莓派 RP2350 开发板 USBA 款**（Pico 2 形态）
硬件依据：ABrobot 产品资料中心 `树莓派RP2350开发板USBA款资料/2.文档/主板原理图.pdf`
资料中心：<https://product.abrobot.club>

## 1. 硬件清单（BOM）

| 序 | 器件 | 规格 / 型号 | 用途 |
|---|---|---|---|
| 1 | 主控板 | ABrobot RP2350 Pico 2 USBA 款（RP2350，板载 USB-A 扩展口） | 协议转换主控 |
| 2 | USB 键盘 | 全速 USB HID 键盘（实测 Ajazz AK820 + 2.4G 接收器 `1A2C:8FFF`） | 按键输入 |
| 3 | USB-A 数据线 | USB-A 公对公或键盘自带接收器 | 连接键盘到 USB2 扩展口 |
| 4 | micro-USB 数据线 | 支持数据传输 | 原生口连电脑，输出 USB MIDI |
| 5 | 下拉电阻（若板载未焊） | 15 kΩ × 2 | USB2 D+ / D− 下拉到 GND |
| 6 | 限流 / 外部 5V（视键盘功耗） | 5 V ≥ 500 mA | USB-A VBUS 供电 |

> ABrobot USBA 款板上已引出 USB2 排针与 VBUS/5V 电路；若自行搭 PIO-USB Host 扩展口，则必须按第 3 节补齐 22 Ω 串阻与 15 kΩ 下拉。

## 2. USB 拓扑

Pico 2 / RP2350 **只有一套硬件 USB 控制器**，不能让原生口同时做 Device（MIDI 输出）与 Host（读键盘）。因此：

| 口 | 角色 | 对端 | 协议 |
|---|---|---|---|
| 原生 micro-USB | USB Device | Mac / PC | USB MIDI（Audio MIDI Streaming，class 1 / subclass 3）+ CDC 调试串口 |
| USB2 扩展口（GP12/GP13） | PIO-USB Host | USB 键盘 | USB HID（Boot 8 字节报告） |

实测 USB 枚举：

| 项 | 值 |
|---|---|
| USB VID / PID | `239A` / `CAFE`（Adafruit TinyUSB 复合设备） |
| bDeviceClass | `239`（IAD 复合设备） |
| 接口 | Audio Control(1/1)、MIDI Streaming(1/3)、CDC Comm(2)、CDC Data(10) |
| macOS CoreMIDI | 设备名 `Pico 2`，`offline=0`，Source uniqueID `3779368028` |
| 调试串口 | `/dev/cu.usbmodem21101`，115200 8N1 |

## 3. 引脚对照表

### 3.1 USB2 扩展口（对照 ABrobot《主板原理图.pdf》USB2 区域）

| USB2 排针 | 信号 | RP2350 GPIO | 说明 |
|---|---|---|---|
| pin 1 | VCC / VBUS | VBUS / 外部 5V | 键盘供电，**不要从 Pico 3V3 取电** |
| pin 2 | **D−** | **GPIO13** | 数据负，self-built 时串 22 Ω、经 15 kΩ 下拉 GND |
| pin 3 | **D+** | **GPIO12** | 数据正，self-built 时串 22 Ω、经 15 kΩ 下拉 GND |
| pin 4 | GND | GND | 必须与主控共地 |

固件常量：`#define PIN_USB_HOST_DP 12`，Host 端 D− = D+ + 1 = GP13（Pico-PIO-USB 要求 D+/D− 连续）。

> 开发初期曾按通用 Pico PIO-USB 例程假设 GP16/GP17，结果完全不枚举。查 ABrobot 原理图后确认 USB2 扩展口实为 **GP12(D+) / GP13(D−)**，改引脚后立即枚举成功。

### 3.2 板载 LED（对照 ABrobot《主板原理图.pdf》LED 区域）

| 板载灯 | 器件 | GPIO | 外围电路 | 职责 |
|---|---|---|---|---|
| LED1 | WS2812-2020 全彩 RGB | **GP16**（DIN，经 R21 0R；VDD 3V3 经 R22 0R；C21 100 nF） | 单线 800 kHz | 键盘连接 / 输入输出 9 态颜色反馈 |
| LED5 | 单色 LED（USER LED / `LED_BUILTIN`） | **GP25**（经 R19 470R 到 GND） | 高电平点亮 | 键盘按键瞬时信号：按下即亮、松开即灭 |

> 板上只有 LED1 支持变色；GP25 为单色灯，无法变色。因此颜色语义全部由 WS2812 承担，两灯形成「瞬时信号 + 状态语义」两级反馈。
> 注意：GP16 同时是 WS2812 DIN 与 PIO-USB 常用 D+ 引脚，本板 GP16 已被 LED1 占用，USB Host D+ 必须用 GP12，资源不冲突。

### 3.3 PIO 资源隔离

| 模块 | PIO 块 | 状态机 | 说明 |
|---|---|---|---|
| Pico-PIO-USB Host | PIO0 | SM0 / SM1 / SM2 | 库默认 `pio_usb_configuration.h` |
| WS2812 LED1 驱动 | **PIO1** | **SM0** | `status_led.h` 显式指定，内嵌 4 条 pioasm 指令 |

两模块不共享 PIO 块与状态机，实测键盘收发与 LED 变色共存无冲突。

## 4. 接线自查（连不上键盘时按序排查）

| 序 | 检查项 | 正确状态 | 出错表现 |
|---|---|---|---|
| 1 | 键盘插在 USB2 扩展口 | 不是插在连 Mac 的 micro-USB 口 | `kb_mounted=0`，无任何枚举 |
| 2 | GP12 → D+ / GP13 → D− | 极性不能反 | 完全不枚举 |
| 3 | D+ / D− 各 15 kΩ 下拉到 GND | 板载已焊或外接 | 漏下拉 → 检测不到插入 |
| 4 | USB-A VBUS 外部 5V 供电，GND 共地 | 5 V ≥ 500 mA | 键盘不工作 / 接收器灯不亮 |
| 5 | CPU Speed = 240 MHz | 不能是默认 150 MHz | PIO-USB 时钟错误，WS2812 红快闪 |
| 6 | 编译包含顺序 | `#include <pio_usb.h>` 在 `<Adafruit_TinyUSB.h>` 之前 | Host 栈未启用，MOUNT 回调不触发 |
| 7 | 键盘兼容性 | 全速 USB HID | 部分低价键盘 PIO-USB 兼容性差 |

## 5. 键盘 HID 适配说明

实测键盘为 **Ajazz AK820 2.4G 无线接收器 `VID=1A2C PID=8FFF`**，是一个 4 接口复合 HID 设备：

| 接口 | 描述符长度 | Keyboard Usage | 角色 |
|---|---|---|---|
| IF0 | 34 B | 否 | 私有配置 / 电池通道，每 5.5 s 推 64 B 包（`AA 55 CC 33 ...`） |
| **IF1** | **65 B** | **是** | **真正的标准键盘接口，发 8 字节 Boot 格式报告** |
| IF2 | 67 B | 否 | 辅助接口 |
| IF3 | 158 B | 是 | 多媒体键 |

关键适配点（固件已全部实现）：

1. 所有接口 `bInterfaceProtocol = 0`，`SET_PROTOCOL(Boot)` 被 TinyUSB 拒绝；不能靠 `tuh_hid_interface_protocol()` 判断键盘。
2. 固件扫描 HID 报告描述符中的 `05 01 09 06`（Generic Desktop / Keyboard）定位 IF1。
3. `mount_cb` 内调用 `tuh_hid_receive_report()` 会被 TinyUSB 拒绝（配置未完成），需在 `mount_cb` 返回后对所有接口启动中断 IN 接收，并按接口过滤解析。
4. 兼容 8 字节 Boot 报告与 9 字节（Report ID + 8 字节）报告；对 6 个 keycode 升序排序，避免报告槽位互换引起误触。
5. 按住琴键期间按 F 键变调/变八度不会卡音：`g_active_notes[]` 记录 NoteOn 实际发声音高，NoteOff 用记录值关闭。

## 6. WS2812 颜色状态表（优先级由高到低）

| 序 | 状态 | 颜色 / 效果 | 键盘工作状况 / 输入输出反馈 |
|---|---|---|---|
| 0 | ERROR | 红快闪 4 Hz（1.2 s） | 系统 / USB 异常（CPU 时钟错误等） |
| 1 | KBD_FAULT | 橙红快闪 6 Hz（1.2 s） | 键盘 HID 报告长度异常 |
| 2 | USB_OFF | 红慢闪 1 Hz | USB MIDI 未连接电脑 |
| 3 | PARAM_CHANGED | 紫色（260 ms） | F1~F12 演奏参数变更已生效 |
| 4 | SUSTAIN_OFF | 黄色常亮 | 按住 ESC、延音关闭期间 |
| 5 | **NOTE_LEFT** | **绿色（220 ms）** | **左手主键盘 CH1 按键 → MIDI 输出**，亮度随力度 |
| 6 | **NOTE_RIGHT** | **橙色（220 ms）** | **右手小键盘 CH2 按键 → MIDI 输出**，亮度随力度 |
| 7 | KBD_ONLINE | 青色常亮 | 键盘已枚举在线、待机 |
| 8 | KBD_ABSENT | 蓝色常亮 | USB 已连、键盘未接入 |

- 力度亮度调制：`140 + vel × 115 / 127`（基础亮度约 20~36 / 255，2020 灯珠限亮）。
- GP25 单色灯：core1 检出按键（真实键盘或串口注入）置原子标志，core0 每 20 ms 刷新，按下即亮、松开即灭。
- 串口自检命令 `L <0..8> [ms]`，默认 3000 ms 后自动恢复状态机：

| mode | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|---|
| 颜色 | 红慢闪 | 橙红快闪 | 蓝 | 青 | 绿（左手） | 橙（右手） | 黄（延音） | 紫（参数） | 红快闪 |

## 7. 构建与烧录环境

| 项 | 版本 / 值 |
|---|---|
| Arduino IDE + arduino-cli | 1.4.1 |
| arduino-pico 核心 | 6.1.1 |
| Adafruit TinyUSB（核心内置） | 3.7.7 |
| Pico PIO USB | 0.7.3（`~/Documents/Arduino/libraries/Pico-PIO-USB`） |
| 板级选项 | `rp2040:rp2040:rpipico2:freq=240,usbstack=tinyusb,dbgport=Serial` |
| 编译产物 | Flash 90796 B (2%) / RAM 35092 B (6%)，0 error |

macOS 烧录注意：`arduino-cli upload` 1200 bps 复位后板子进入 `RP2350 Boot`，但 UF2 盘可能不自动挂载（报 `No drive to deploy`）。此时用核心自带 `picotool` 直写：

```bash
python3 -c "import serial,time; s=serial.Serial('/dev/cu.usbmodem21101',1200,timeout=0.5); s.dtr=False; time.sleep(0.3); s.close()"
PICOTOOL=$(find ~/Library/Arduino15/packages/rp2040/tools/pqt-picotool -name picotool -type f | head -1)
"$PICOTOOL" load .build/pico2_freepiano_midi.ino.uf2 -f -x
```

## 8. 上电验收流程

1. 原 micro-USB 连 Mac，串口 115200 应见 `WS2812(GP16/PIO1_SM0)=OK`、`Keymap entries: 80`。
2. 键盘插入 USB2 扩展口，WS2812 由蓝转青，`S` 命令应见 `kb_mounted=1 vid=1A2C pid=8FFF`。
3. 按左手主键盘 `a` → WS2812 闪绿、GP25 亮、Mac 收 `90 30 50`；松开 → `80 30 00`、GP25 灭。
4. 按右手小键盘 `1` → WS2812 闪橙、Mac 收 `91 3c 64`。
5. 按 ESC → WS2812 黄、`b0 40 00` / `b0 7b 00`；松开恢复 `b0 40 7f`。
6. 按 F3 → WS2812 闪紫；再按 `a` → Mac 收 `90 37 50`（曲调 +1 = +7 半音）。
7. 在 Mac「音频 MIDI 设置 → MIDI 工作室」或 DAW / FreePiano 中选择 `Pico 2` 作为 MIDI 输入即可演奏。
