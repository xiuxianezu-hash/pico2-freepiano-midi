/*
 * status_led.h - ABrobot RP2350 Pico 2 USBA 板载双 LED 状态指示 (阶段 3B: 键盘反馈版)
 *
 * 硬件依据: ABrobot《主板原理图.pdf》
 *   - LED1  : WS2812_2020, DIN <- GPIO16 (经 R21 0R), VDD <- 3V3 (经 R22 0R), C21 100nF
 *   - LED5  : 单色 LED, 阳极 <- GPIO25 (经 R19 470R), 阴极 -> GND (高电平点亮)
 *
 * 分工:
 *   - WS2812 (GP16) : 键盘工作状况 + 输入/输出反馈, 用不同颜色与闪烁方式区分
 *   - LED5   (GP25) : 键盘按键瞬时信号, 有按键即亮, 无按键熄灭
 *
 * 颜色状态机 (优先级由高到低):
 *   0 ERROR         红快闪 4Hz   : 系统/USB 异常 (CPU 时钟错误等)
 *   1 KBD_FAULT     橙红快闪 6Hz : 键盘报告/枚举异常
 *   2 USB_OFF       红慢闪 1Hz   : USB MIDI 未挂载 Mac
 *   3 PARAM_CHANGED 紫色常亮     : F1~F12 演奏参数变更 (260ms)
 *   4 SUSTAIN_OFF   黄色常亮     : ESC 按下, 延音关闭期间
 *   5 NOTE_LEFT     绿色常亮     : 左手主键盘 CH1 按键 -> MIDI 输出 (220ms, 亮度随力度)
 *   6 NOTE_RIGHT    橙色常亮     : 右手小键盘 CH2 按键 -> MIDI 输出 (220ms, 亮度随力度)
 *   7 KBD_ONLINE    青色常亮     : 键盘已枚举在线, 待机
 *   8 KBD_ABSENT    蓝色常亮     : USB 已连, 键盘未接入
 *
 * 资源隔离:
 *   PIO-USB Host 固定使用 PIO0 SM0/SM1/SM2 (pio_usb_configuration.h 默认值);
 *   本模块显式使用 PIO1 SM0, 两者不共享 PIO 块与状态机, 无竞争。
 *
 * 线程/核心约定:
 *   - status_led_init() / status_led_tick() / status_led_notify_*() 仅 core0 调用
 *   - status_led_set_keyboard_signal() / status_led_set_sustain_off() 由 core1 调用,
 *     仅写原子字节
 */

#ifndef FREEPiano_STATUS_LED_H
#define FREEPiano_STATUS_LED_H

#include <Arduino.h>
#include <hardware/pio.h>
#include <hardware/clocks.h>
#include <stddef.h>
#include <stdio.h>

// ---------------- 硬件引脚与 PIO 资源 ----------------
#define STATUS_LED_PIN_WS2812   16        // LED1: WS2812-2020 DIN
#define STATUS_LED_PIN_KEYBOARD 25        // LED5: USER LED (与 LED_BUILTIN 相同)
#define STATUS_LED_PIO          pio1      // PIO-USB 占用 PIO0, 本模块固定用 PIO1
#define STATUS_LED_SM           0         // PIO1 状态机 0
#define STATUS_LED_FREQ_HZ      800000.0f // WS2812 标准 800 kHz
#define STATUS_LED_BRIGHT       36        // 基础亮度 0..255 (板载 2020 灯珠限亮, 约 14%)

// 事件保持时长 (ms)
#define STATUS_LED_NOTE_HOLD_MS 220       // NoteOn 输出后颜色保持 (便于肉眼识别)
#define STATUS_LED_PARAM_HOLD_MS 260      // F 键参数变更后紫色保持
#define STATUS_LED_FAULT_HOLD_MS 1200     // 键盘异常后橙红快闪保持
#define STATUS_LED_ERROR_HOLD_MS 1200     // 系统错误后红色快闪保持
#define STATUS_LED_TICK_MS      20        // 状态刷新周期

// ---------------- WS2812 PIO 程序 (pioasm 生成, 4 条指令) ----------------
// T1=2, T2=5, T3=3 -> 每 bit 10 个周期; 240 MHz / (800 kHz * 10) = 30.0
// 指令 0: out x,1 side 0 [2]
// 指令 1: jmp !x,3 side 1 [1]
// 指令 2: jmp 0    side 1 [4]
// 指令 3: nop      side 0 [4]
static const uint16_t fp_ws2812_instructions[4] = {
  0x6221, 0x1123, 0x1400, 0xa442
};

static const struct pio_program fp_ws2812_program = {
  .instructions = fp_ws2812_instructions,
  .length = 4,
  .origin = -1,
};

static inline pio_sm_config fp_ws2812_default_config(uint offset) {
  pio_sm_config c = pio_get_default_sm_config();
  sm_config_set_wrap(&c, offset + 0, offset + 3);
  sm_config_set_sideset(&c, 1, false, false);
  return c;
}

static inline void fp_ws2812_program_init(PIO pio, uint sm, uint offset,
                                          uint pin, float freq) {
  pio_gpio_init(pio, pin);
  pio_sm_set_consecutive_pindirs(pio, sm, pin, 1, true);

  pio_sm_config c = fp_ws2812_default_config(offset);
  sm_config_set_sideset_pins(&c, pin);
  sm_config_set_out_shift(&c, false, true, 24); // GRB, 先发高位
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);

  float div = clock_get_hz(clk_sys) / (freq * 10.0f);
  sm_config_set_clkdiv(&c, div);

  pio_sm_init(pio, sm, offset, &c);
  pio_sm_set_enabled(pio, sm, true);
}

// ---------------- 状态枚举与模块内变量 ----------------
typedef enum {
  FP_LED_MODE_USB_OFF = 0,      // 红慢闪: USB MIDI 未挂载 Mac
  FP_LED_MODE_KBD_FAULT,        // 橙红快闪: 键盘报告/枚举异常
  FP_LED_MODE_KBD_ABSENT,       // 蓝常亮: USB 已连, 键盘未接入
  FP_LED_MODE_KBD_ONLINE,       // 青常亮: 键盘在线待机
  FP_LED_MODE_NOTE_LEFT,        // 绿常亮: 左手主键盘 CH1 NoteOn
  FP_LED_MODE_NOTE_RIGHT,       // 橙常亮: 右手小键盘 CH2 NoteOn
  FP_LED_MODE_SUSTAIN_OFF,      // 黄常亮: ESC 延音关闭
  FP_LED_MODE_PARAM_CHANGED,    // 紫常亮: F1~F12 参数变更
  FP_LED_MODE_ERROR,            // 红快闪: 系统/USB 错误
} fp_led_mode_t;

static uint8_t  g_status_led_ready = 0;      // PIO 初始化是否成功
static uint8_t  g_status_led_offset = 0;
static uint32_t g_status_led_note_until = 0;
static uint8_t  g_status_led_note_ch = 0;    // 最近一次 NoteOn 通道 (0=左手, 1=右手)
static uint8_t  g_status_led_note_vel = 80;  // 最近一次 NoteOn 力度 (1..127)
static uint32_t g_status_led_param_until = 0;
static uint32_t g_status_led_fault_until = 0;
static uint32_t g_status_led_error_until = 0;
static uint32_t g_status_led_last_tick = 0;
static uint32_t g_status_led_force_until = 0;       // 串口自检强制模式到期时间
static fp_led_mode_t g_status_led_force_mode = FP_LED_MODE_USB_OFF;
static uint8_t  g_status_led_last_gr = 0xFF;     // 已写入 WS2812 的通道值, 避免无谓刷新
static uint8_t  g_status_led_last_rr = 0xFF;
static uint8_t  g_status_led_last_br = 0xFF;
static volatile uint8_t g_status_led_kbd_signal = 0; // core1 写, core0 读
static volatile uint8_t g_status_led_sustain_off = 0; // core1 写, core0 读

// ---------------- core1 调用: 上报键盘状态 ----------------
static inline void status_led_set_keyboard_signal(uint8_t active) {
  __atomic_store_n(&g_status_led_kbd_signal, active ? (uint8_t)1 : (uint8_t)0,
                   __ATOMIC_RELAXED);
}

static inline void status_led_set_sustain_off(uint8_t off) {
  __atomic_store_n(&g_status_led_sustain_off, off ? (uint8_t)1 : (uint8_t)0,
                   __ATOMIC_RELAXED);
}

// ---------------- core0 调用: 事件通知 ----------------
static inline void status_led_notify_note(uint8_t channel, uint8_t velocity) {
  g_status_led_note_ch = (uint8_t)(channel & 0x0F);
  g_status_led_note_vel = velocity ? velocity : 1;
  g_status_led_note_until = millis() + STATUS_LED_NOTE_HOLD_MS;
}

static inline void status_led_notify_param(void) {
  g_status_led_param_until = millis() + STATUS_LED_PARAM_HOLD_MS;
}

static inline void status_led_notify_kbd_fault(void) {
  g_status_led_fault_until = millis() + STATUS_LED_FAULT_HOLD_MS;
}

static inline void status_led_notify_error(void) {
  g_status_led_error_until = millis() + STATUS_LED_ERROR_HOLD_MS;
}

// 串口自检: 强制指定颜色模式显示 duration_ms 后自动恢复
static inline void status_led_force(fp_led_mode_t m, uint32_t duration_ms) {
  g_status_led_force_mode = m;
  g_status_led_force_until = millis() + duration_ms;
  g_status_led_last_tick = 0; // 下次 tick 立即刷新
}

// 按亮度缩放输出单颗 WS2812 (数据顺序 GRB), gain 用于力度亮度调制 0..255
static inline void status_led_write_rgb(uint8_t r, uint8_t g, uint8_t b,
                                        uint8_t gain) {
  if (!g_status_led_ready) return;
  uint8_t bright = (uint8_t)(((uint16_t)STATUS_LED_BRIGHT * gain) / 255);
  uint8_t gr = (uint8_t)(((uint16_t)g * bright) / 255);
  uint8_t rr = (uint8_t)(((uint16_t)r * bright) / 255);
  uint8_t br = (uint8_t)(((uint16_t)b * bright) / 255);
  if (gr == g_status_led_last_gr && rr == g_status_led_last_rr &&
      br == g_status_led_last_br) return;
  g_status_led_last_gr = gr;
  g_status_led_last_rr = rr;
  g_status_led_last_br = br;
  uint32_t word = ((uint32_t)gr << 16) | ((uint32_t)rr << 8) | (uint32_t)br;
  pio_sm_put_blocking(STATUS_LED_PIO, STATUS_LED_SM, word << 8); // 高 24 位先发
}

static inline void status_led_write_rgb(uint8_t r, uint8_t g, uint8_t b) {
  status_led_write_rgb(r, g, b, 255);
}

// ---------------- core0 调用: 初始化 ----------------
static inline bool status_led_init(void) {
  pinMode(STATUS_LED_PIN_KEYBOARD, OUTPUT);
  digitalWrite(STATUS_LED_PIN_KEYBOARD, LOW);

  int offset = pio_add_program(STATUS_LED_PIO, &fp_ws2812_program);
  if (offset < 0) {
    g_status_led_ready = 0;
    return false;
  }
  pio_sm_claim(STATUS_LED_PIO, STATUS_LED_SM);
  g_status_led_offset = (uint8_t)offset;
  fp_ws2812_program_init(STATUS_LED_PIO, STATUS_LED_SM,
                         (uint)offset, STATUS_LED_PIN_WS2812,
                         STATUS_LED_FREQ_HZ);
  g_status_led_ready = 1;
  status_led_write_rgb(0, 0, 0); // 上电先灭灯
  return true;
}

// ---------------- core0 调用: 当前模式计算 ----------------
static inline fp_led_mode_t status_led_current_mode(uint8_t usb_mounted,
                                                    uint8_t kb_mounted,
                                                    uint32_t now) {
  if ((int32_t)(g_status_led_error_until - now) > 0)  return FP_LED_MODE_ERROR;
  if ((int32_t)(g_status_led_fault_until - now) > 0)  return FP_LED_MODE_KBD_FAULT;
  if (!usb_mounted)                                   return FP_LED_MODE_USB_OFF;
  if ((int32_t)(g_status_led_param_until - now) > 0)  return FP_LED_MODE_PARAM_CHANGED;
  if (__atomic_load_n(&g_status_led_sustain_off, __ATOMIC_RELAXED))
                                                      return FP_LED_MODE_SUSTAIN_OFF;
  if ((int32_t)(g_status_led_note_until - now) > 0) {
    return (g_status_led_note_ch == 1) ? FP_LED_MODE_NOTE_RIGHT
                                       : FP_LED_MODE_NOTE_LEFT;
  }
  return kb_mounted ? FP_LED_MODE_KBD_ONLINE : FP_LED_MODE_KBD_ABSENT;
}

static inline const char *status_led_mode_name(fp_led_mode_t m) {
  switch (m) {
    case FP_LED_MODE_USB_OFF:       return "USB_OFF(red_slow)";
    case FP_LED_MODE_KBD_FAULT:     return "KBD_FAULT(orange_fast)";
    case FP_LED_MODE_KBD_ABSENT:    return "KBD_ABSENT(blue)";
    case FP_LED_MODE_KBD_ONLINE:    return "KBD_ONLINE(cyan)";
    case FP_LED_MODE_NOTE_LEFT:     return "NOTE_LEFT(green)";
    case FP_LED_MODE_NOTE_RIGHT:    return "NOTE_RIGHT(orange)";
    case FP_LED_MODE_SUSTAIN_OFF:   return "SUSTAIN_OFF(yellow)";
    case FP_LED_MODE_PARAM_CHANGED: return "PARAM_CHANGED(magenta)";
    case FP_LED_MODE_ERROR:         return "ERROR(red_fast)";
    default:                        return "UNKNOWN";
  }
}

static inline void status_led_format(char *buf, size_t n,
                                     uint8_t usb_mounted, uint8_t kb_mounted) {
  uint32_t now = millis();
  fp_led_mode_t m = status_led_current_mode(usb_mounted, kb_mounted, now);
  if ((int32_t)(g_status_led_force_until - now) > 0) m = g_status_led_force_mode;
  uint8_t sig = __atomic_load_n(&g_status_led_kbd_signal, __ATOMIC_RELAXED);
  snprintf(buf, n, "LED: ws2812=%s kbd_led=%s vel=%u pio=%s",
           status_led_mode_name(m),
           sig ? "ON(key_signal)" : "OFF",
           (unsigned)g_status_led_note_vel,
           g_status_led_ready ? "PIO1_SM0_OK" : "INIT_FAIL");
}

// ---------------- core0 调用: 周期刷新两颗灯 ----------------
static inline void status_led_tick(uint8_t usb_mounted, uint8_t kb_mounted) {
  uint32_t now = millis();
  if ((int32_t)(now - g_status_led_last_tick) < (int32_t)STATUS_LED_TICK_MS) return;
  g_status_led_last_tick = now;

  // LED5 (GP25): 键盘有按键信号即亮, 无信号熄灭
  uint8_t sig = __atomic_load_n(&g_status_led_kbd_signal, __ATOMIC_RELAXED);
  digitalWrite(STATUS_LED_PIN_KEYBOARD, sig ? HIGH : LOW);

  // LED1 (WS2812): 自检强制模式优先, 否则按优先级决定颜色
  fp_led_mode_t m = status_led_current_mode(usb_mounted, kb_mounted, now);
  if ((int32_t)(g_status_led_force_until - now) > 0) m = g_status_led_force_mode;
  switch (m) {
    case FP_LED_MODE_USB_OFF: {
      // 1 Hz 慢闪: 500ms 亮 / 500ms 灭
      bool on = ((now / 500) & 1) == 0;
      status_led_write_rgb(on ? 255 : 0, 0, 0);
      break;
    }
    case FP_LED_MODE_KBD_FAULT: {
      // 6 Hz 快闪: 83ms 亮 / 83ms 灭
      bool on = ((now / 83) & 1) == 0;
      status_led_write_rgb(on ? 255 : 0, on ? 80 : 0, 0);
      break;
    }
    case FP_LED_MODE_KBD_ABSENT:
      status_led_write_rgb(0, 0, 255);     // 蓝: USB 已连, 等待键盘
      break;
    case FP_LED_MODE_KBD_ONLINE:
      status_led_write_rgb(0, 255, 255);   // 青: 键盘在线待机
      break;
    case FP_LED_MODE_NOTE_LEFT: {
      // 绿: 左手主键盘 CH1, 亮度随力度 (140..255)
      uint8_t gain = (uint8_t)(140 + (g_status_led_note_vel * 115) / 127);
      status_led_write_rgb(0, 255, 0, gain);
      break;
    }
    case FP_LED_MODE_NOTE_RIGHT: {
      // 橙: 右手小键盘 CH2, 亮度随力度 (140..255)
      uint8_t gain = (uint8_t)(140 + (g_status_led_note_vel * 115) / 127);
      status_led_write_rgb(255, 140, 0, gain);
      break;
    }
    case FP_LED_MODE_SUSTAIN_OFF:
      status_led_write_rgb(255, 200, 0);   // 黄: ESC 延音关闭
      break;
    case FP_LED_MODE_PARAM_CHANGED:
      status_led_write_rgb(200, 0, 255);   // 紫: F 键参数变更
      break;
    case FP_LED_MODE_ERROR: {
      // 4 Hz 快闪: 125ms 亮 / 125ms 灭
      bool on = ((now / 125) & 1) == 0;
      status_led_write_rgb(on ? 255 : 0, 0, 0);
      break;
    }
    default:
      status_led_write_rgb(0, 0, 0);
      break;
  }
}

#endif // FREEPiano_STATUS_LED_H
