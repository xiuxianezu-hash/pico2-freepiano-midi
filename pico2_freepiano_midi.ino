/*
 * Pico 2 (RP2350) USB Keyboard -> USB MIDI Converter
 * 1:1 复刻 FreePiano 2.2.2 默认键位 (freepiano.map)
 *   阶段 1: 80 条音符键映射 + ESC 延音
 *   阶段 2: F1~F12 演奏参数命令 (Group/KeySignature/Octshift/Velocity)
 *           详见 freepiano_params.h
 *   阶段 3: 板载双 LED 状态指示 (WS2812 颜色显示 USB 状态, GP25 显示键盘信号)
 *           详见 status_led.h
 *
 * USB 拓扑 (Pico 2 只有 1 套硬件 USB 控制器, 因此原生口 + PIO 虚拟口分工):
 *   - 原生 micro-USB 口 : USB MIDI Device (连 PC, 被 DAW / FreePiano 识别为 MIDI 输入)
 *   - PIO-USB Host 口   : GP12 = D+, GP13 = D- (ABrobot Pico 2 USBA 款 USB2 扩展口)
 *
 * 硬件接线 (对照 ABrobot《主板原理图.pdf》USB2 区域):
 *   GPIO12 -> USB2 D+ (pin3), GPIO13 -> USB2 D- (pin2)
 *   USB2 pin1 VCC -> VBUS, pin4 GND -> GND
 *   R24/R25 板载 NC; PIO-USB Host 建议 D+/D- 各加 15k 下拉到 GND
 *
 * 板载 LED (对照 ABrobot《主板原理图.pdf》):
 *   LED1 : WS2812-2020 RGB, DIN = GP16 (经 R21 0R) -> USB / 系统工作状态颜色指示
 *          PIO1 SM0 驱动 (与 PIO-USB 占用的 PIO0 完全隔离)
 *   LED5 : 单色 LED, GP25 (经 R19 470R) -> 键盘输入信号状态 (有按键即亮)
 *
 * Arduino IDE 板级设置 (必须):
 *   Board            : Raspberry Pi Pico 2
 *   CPU Speed        : 240 MHz  (PIO-USB 要求 120/240 MHz, 默认 150 MHz 不可用)
 *   USB Stack        : Adafruit TinyUSB
 *   Debug Port       : Serial
 *
 * 依赖库:
 *   - Adafruit TinyUSB Library (内置于 arduino-pico 核心, 或库管理器安装)
 *   - Pico PIO USB (sekigon-gonnoc/Pico-PIO-USB, >= 0.6.0, 支持 RP2350)
 *
 * 双核分工:
 *   core0 (setup/loop)    : 原生 USB MIDI Device, 消费 MIDI 事件队列并发送 USB MIDI 包
 *   core1 (setup1/loop1)  : PIO-USB Host 协议栈, HID 键盘报告差分 -> 入队
 */

#include <pio_usb.h>
#include <Adafruit_TinyUSB.h>
#include <string.h>
#include "freepiano_keymap.h"
#include "freepiano_params.h"
#include "status_led.h"
#include "t98_light.h"     // T98 逐键灯光驱动（走 PIO-USB Host 的厂商自定义接口）

// ---------------- 硬件与协议常量 ----------------
#define PIN_USB_HOST_DP   12      // ABrobot USBA 扩展口: D+ = GP12, D- = GP13 (必须连续, D- = D+ + 1)
#define HOST_RHPORT       1       // PIO-USB 挂载在 roothub port 1
#define MIDI_CABLE_NUM    0       // USB MIDI cable 0
#define MIDI_QUEUE_SIZE   128     // 必须是 2 的幂
#define MAX_ACTIVE_CODES  14      // 8 个 modifier + 6 个 keycode

#define HID_KBD_ESC       0x29    // freepiano.map L93: keydown ESC Sustain In_0 Release 0

// ---------------- USB 对象 ----------------
Adafruit_USBD_MIDI usb_midi;      // 原生 USB: MIDI Device
Adafruit_USBH_Host USBHost;       // PIO-USB: HID Host

// ---------------- 跨核单生产者单消费者队列 (core1 写, core0 读) ----------------
typedef struct {
  uint8_t status;   // MIDI status byte, 例如 0x90 | channel
  uint8_t d1;       // note number 或 controller number
  uint8_t d2;       // velocity 或 controller value
} midi_event_t;

static midi_event_t g_midi_queue[MIDI_QUEUE_SIZE];
static uint8_t g_q_head = 0;      // 仅 core1 写
static uint8_t g_q_tail = 0;      // 仅 core0 写

static bool midi_enqueue(uint8_t status, uint8_t d1, uint8_t d2) {
  uint8_t head = __atomic_load_n(&g_q_head, __ATOMIC_RELAXED);
  uint8_t next = (uint8_t)((head + 1) & (MIDI_QUEUE_SIZE - 1));
  if (next == __atomic_load_n(&g_q_tail, __ATOMIC_ACQUIRE)) {
    return false;                 // 队列满, 丢弃最新事件
  }
  g_midi_queue[head].status = status;
  g_midi_queue[head].d1 = d1;
  g_midi_queue[head].d2 = d2;
  __atomic_store_n(&g_q_head, next, __ATOMIC_RELEASE);
  return true;
}

static bool midi_dequeue(midi_event_t *ev) {
  uint8_t tail = __atomic_load_n(&g_q_tail, __ATOMIC_RELAXED);
  if (tail == __atomic_load_n(&g_q_head, __ATOMIC_ACQUIRE)) {
    return false;                 // 队列空
  }
  ev->status = g_midi_queue[tail].status;
  ev->d1 = g_midi_queue[tail].d1;
  ev->d2 = g_midi_queue[tail].d2;
  __atomic_store_n(&g_q_tail, (uint8_t)((tail + 1) & (MIDI_QUEUE_SIZE - 1)), __ATOMIC_RELEASE);
  return true;
}

// 组装 USB MIDI Event Packet (4 字节) 并发送到原生 USB MIDI Device
static void midi_send_packet(uint8_t status, uint8_t d1, uint8_t d2) {
  uint8_t packet[4];
  packet[0] = (uint8_t)((MIDI_CABLE_NUM << 4) | (status >> 4)); // Channel Voice: CIN = status 高 4 位
  packet[1] = status;
  packet[2] = d1;
  packet[3] = d2;
  usb_midi.writePacket(packet);
}

// ---------------- 键盘状态差分 ----------------
static uint8_t g_prev_codes[MAX_ACTIVE_CODES];
static int8_t  g_active_notes[MAX_ACTIVE_CODES];  // 与 g_prev_codes 一一对应的实际发声音高
static uint8_t g_prev_count = 0;
static bool g_sustain_down = false;

// core1 参数变更事件上报给 core0 打印
static volatile uint8_t g_param_evt = 0;   // 1=参数已改变, 2=Play/Record/Menu 内部命令
static volatile uint8_t g_param_key = 0;

// core1 状态上报给 core0 打印 (避免跨核调用 Serial)
static volatile uint8_t g_kb_event = 0;   // 0=无, 1=挂载, 2=卸载, 3=时钟错误, 4=报告长度错误
static volatile uint16_t g_kb_vid = 0;
static volatile uint16_t g_kb_pid = 0;
static volatile uint8_t g_kb_mounted = 0;
static volatile uint8_t g_kb_instance = 0xFF;  // 复合 HID 设备中真正的键盘接口号
static volatile uint8_t g_mount_seen = 0;      // 已挂载 HID 接口 bitmask
static volatile uint8_t g_dbg_if_proto[8] = {0};
static volatile uint16_t g_dbg_if_desclen[8] = {0};
static volatile uint8_t g_dbg_if_kbdusage[8] = {0};
static volatile uint8_t g_kb_dev_addr = 0;
static volatile uint8_t g_dbg_recv_ret[8] = {0}; // 各接口接收启动状态: 1=mount成功, 2=失败, 3=重试成功
static volatile uint8_t g_dbg_other_shown = 0;
static volatile uint8_t g_got_first_report = 0;
static volatile uint32_t g_last_recv_try = 0;

// core1 HID 枚举诊断上报给 core0 打印
static volatile uint8_t g_dbg_mount_evt = 0;    // 1=HID mount
static volatile uint8_t g_dbg_proto_evt = 0;    // 1=set_protocol_complete
static volatile uint8_t g_dbg_itf_proto = 0;
static volatile uint8_t g_dbg_setproto_ret = 0;
static volatile uint8_t g_dbg_proto_cb = 0;
static volatile uint16_t g_dbg_desc_len = 0;
static volatile uint16_t g_dbg_bad_len = 0;
static volatile uint8_t g_dbg_raw[32];
static volatile uint16_t g_dbg_raw_len = 0;
static volatile uint8_t g_dbg_raw_flag = 0;

// core1 收到的 HID 报告环形缓冲 (core1 写, core0 逐帧打印, 不丢帧)
#define DBG_RING_SIZE   8
static volatile uint8_t g_dbg_ring[DBG_RING_SIZE][8];
static volatile uint8_t g_dbg_w = 0;   // 仅 core1 写
static volatile uint8_t g_dbg_r = 0;   // 仅 core0 写

// 串口调试注入: core0 构造 8 字节 Boot 报告, core1 在 loop1 消费
// 注入报告与真实键盘报告走完全相同的 process_keyboard_report() 链路
static volatile uint8_t g_inject_report[8];
static volatile uint8_t g_inject_pending = 0;

static bool code_in_list(const uint8_t *list, uint8_t count, uint8_t code) {
  for (uint8_t i = 0; i < count; i++) {
    if (list[i] == code) return true;
  }
  return false;
}

/*
 * 解析 8 字节 HID Boot Keyboard 报告:
 *   report[0] : modifier bitmask (bit0=LCtrl .. bit7=RGUI)
 *   report[1] : reserved
 *   report[2..7] : 6 个同时按下的键的 HID Usage ID
 * 将 modifier 位展开为 0xE0..0xE7, 与 freepiano_keymap.h 中的 0xE1/0xE5 对齐.
 */
static uint8_t collect_active_codes(const uint8_t *report, uint8_t *out) {
  uint8_t n = 0;
  uint8_t mods = report[0];
  for (uint8_t bit = 0; bit < 8; bit++) {
    if (mods & (1 << bit)) {
      out[n++] = (uint8_t)(0xE0 + bit);
    }
  }
  // 6 个 keycode 升序排列, 保证同一按键集合在相邻帧中的表示唯一,
  // 避免报告槽内位置互换被误判为松开+重新按下
  uint8_t kcs[6];
  uint8_t kn = 0;
  for (uint8_t i = 0; i < 6; i++) {
    uint8_t kc = report[2 + i];
    if (kc >= 0x04) kcs[kn++] = kc;   // 0x00=无键, 0x01=ErrorRollOver, 0x02=POSTFail
  }
  for (uint8_t i = 1; i < kn; i++) {
    uint8_t key = kcs[i];
    int8_t j = (int8_t)i - 1;
    while (j >= 0 && kcs[j] > key) {
      kcs[j + 1] = kcs[j];
      j--;
    }
    kcs[j + 1] = key;
  }
  for (uint8_t i = 0; i < kn && n < MAX_ACTIVE_CODES; i++) out[n++] = kcs[i];
  return n;
}

/* 按当前演奏参数计算实际 NoteOn 音高/力度, 并回写实际音高供松开时使用 */
static void emit_note_on(uint8_t hid_code, int8_t *out_actual_note) {
  const fp_key_entry_t *entry = fp_lookup(hid_code);
  if (entry == NULL) {
    if (out_actual_note != NULL) *out_actual_note = -1;
    return;
  }
  uint8_t actual_note = 0;
  uint8_t actual_vel = 0;
  fp_param_apply_note(entry->channel & 0x0F, entry->note, &actual_note, &actual_vel);
  uint8_t status = (uint8_t)(0x90 | (entry->channel & 0x0F));
  midi_enqueue(status, actual_note, actual_vel);
  if (out_actual_note != NULL) *out_actual_note = (int8_t)actual_note;
}

/* 松开时严格使用 NoteOn 当时记录的实际音高, 避免按住键期间变调/变八度导致卡音 */
static void emit_note_off(uint8_t hid_code, int8_t actual_note) {
  const fp_key_entry_t *entry = fp_lookup(hid_code);
  if (entry == NULL || actual_note < 0) return;
  uint8_t status = (uint8_t)(0x80 | (entry->channel & 0x0F));
  midi_enqueue(status, (uint8_t)actual_note, 0);
}

static int8_t find_active_note(const uint8_t *codes, const int8_t *notes,
                               uint8_t count, uint8_t code) {
  for (uint8_t i = 0; i < count; i++) {
    if (codes[i] == code) return notes[i];
  }
  return -1;
}

/* 处理 F1~F12 / PrintScreen / ScrollLock / Pause, 仅在 keydown 沿触发 */
static void handle_function_keys(const uint8_t *curr, uint8_t curr_count,
                                 const uint8_t *prev, uint8_t prev_count) {
  for (uint8_t i = 0; i < curr_count; i++) {
    uint8_t kc = curr[i];
    if (kc < HID_F1 || kc > HID_PAUSE) continue;
    if (code_in_list(prev, prev_count, kc)) continue;  // 只响应 keydown 沿
    uint8_t r = fp_param_apply_key(kc);
    if (r != 0) {
      g_param_key = kc;
      __atomic_store_n(&g_param_evt, r, __ATOMIC_RELEASE);
    }
  }
}

static void process_keyboard_report(const uint8_t *report, uint16_t len) {
  if (len != 8) {
    g_kb_event = 4;
    return;
  }

  // 把收到的 8 字节 HID Boot 报告写入环形缓冲供 core0 逐帧打印
  uint8_t w = __atomic_load_n(&g_dbg_w, __ATOMIC_RELAXED);
  uint8_t w_next = (uint8_t)((w + 1) & (DBG_RING_SIZE - 1));
  if (w_next != __atomic_load_n(&g_dbg_r, __ATOMIC_ACQUIRE)) {
    for (uint8_t i = 0; i < 8; i++) g_dbg_ring[w][i] = report[i];
    __atomic_store_n(&g_dbg_w, w_next, __ATOMIC_RELEASE);
  }

  uint8_t curr_codes[MAX_ACTIVE_CODES];
  int8_t  curr_notes[MAX_ACTIVE_CODES];
  uint8_t curr_count = collect_active_codes(report, curr_codes);

  // 松开的键 -> 按 NoteOn 记录的实际音高发 Note Off
  for (uint8_t i = 0; i < g_prev_count; i++) {
    if (!code_in_list(curr_codes, curr_count, g_prev_codes[i])) {
      emit_note_off(g_prev_codes[i], g_active_notes[i]);
    }
  }
  // 新按下的键 -> 按当前参数发 Note On; 仍按住的键沿用原音高
  for (uint8_t i = 0; i < curr_count; i++) {
    int8_t held = find_active_note(g_prev_codes, g_active_notes, g_prev_count, curr_codes[i]);
    if (held >= 0) {
      curr_notes[i] = held;
    } else {
      emit_note_on(curr_codes[i], &curr_notes[i]);
    }
  }

  // freepiano.map L93: keydown ESC Sustain In_0 Release 0
  // 默认 Sustain In_0 = 127; 按下 ESC 时关闭延音(0)并 All Notes Off, 松开恢复 127
  bool esc_now = code_in_list(curr_codes, curr_count, HID_KBD_ESC);
  if (esc_now != g_sustain_down) {
    g_sustain_down = esc_now;
    status_led_set_sustain_off(esc_now ? 1 : 0); // WS2812 黄色反馈延音关闭
    midi_enqueue((uint8_t)(0xB0 | FP_CH_LEFT), 64, esc_now ? 0 : 127);
    if (esc_now) {
      midi_enqueue((uint8_t)(0xB0 | FP_CH_LEFT), 123, 0); // All Notes Off (CC123)
    }
  }

  // F1~F12 等功能键: 必须在更新 g_prev_codes 之前做 keydown 沿判定
  handle_function_keys(curr_codes, curr_count, g_prev_codes, g_prev_count);

  memcpy(g_prev_codes, curr_codes, curr_count);
  memcpy(g_active_notes, curr_notes, curr_count);
  g_prev_count = curr_count;

  // 阶段 3: 键盘输入信号 -> GP25 单色 LED (core1 写原子标志, core0 驱动 GPIO)
  status_led_set_keyboard_signal(curr_count > 0 ? 1 : 0);
}

// ---------------- 串口调试命令解析 (core0) ----------------
static char g_cmd_buf[96];
static uint8_t g_cmd_len = 0;
static uint8_t g_sim_mod = 0;
static uint8_t g_sim_keys[6] = {0, 0, 0, 0, 0, 0};
static uint8_t g_pending_release = 0;   // 非阻塞 tap 待松开的 HID 键码, 0=无
static uint32_t g_release_at = 0;

// 灯光 play 时关掉逐帧打印, 避免串口刷屏拖慢 loop (Q0=详细, Q1=安静)
static volatile uint8_t g_quiet = 0;

static int hex_nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

static bool parse_hex_byte(const char *s, uint8_t *out) {
  int hi = hex_nibble(s[0]);
  int lo = hex_nibble(s[1]);
  if (hi < 0 || lo < 0) return false;
  *out = (uint8_t)((hi << 4) | lo);
  return true;
}

static char *next_token(char *p) {
  while (*p == ' ' || *p == '\t') p++;
  return p;
}

static void sim_flush(void) {
  uint8_t rep[8];
  rep[0] = g_sim_mod;
  rep[1] = 0;
  for (uint8_t i = 0; i < 6; i++) rep[2 + i] = g_sim_keys[i];
  for (uint8_t i = 0; i < 8; i++) g_inject_report[i] = rep[i];
  __atomic_store_n(&g_inject_pending, (uint8_t)1, __ATOMIC_RELEASE);
}

static void sim_set_key(uint8_t kc, bool down) {
  if (kc >= 0xE0 && kc <= 0xE7) {
    if (down) g_sim_mod |= (uint8_t)(1 << (kc - 0xE0));
    else      g_sim_mod &= (uint8_t)~(1 << (kc - 0xE0));
    return;
  }
  if (kc < 0x04) return;
  if (down) {
    for (uint8_t i = 0; i < 6; i++) if (g_sim_keys[i] == kc) return;
    for (uint8_t i = 0; i < 6; i++) {
      if (g_sim_keys[i] == 0) { g_sim_keys[i] = kc; return; }
    }
  } else {
    for (uint8_t i = 0; i < 6; i++) if (g_sim_keys[i] == kc) g_sim_keys[i] = 0;
  }
}

static uint8_t ascii_to_hid(char c) {
  if (c >= 'a' && c <= 'z') return (uint8_t)(0x04 + (c - 'a'));
  if (c >= 'A' && c <= 'Z') return (uint8_t)(0x04 + (c - 'A'));
  if (c >= '1' && c <= '9') return (uint8_t)(0x1E + (c - '1'));
  if (c == '0') return 0x27;
  if (c == ' ') return 0x2C;
  if (c == '\r' || c == '\n') return 0x28;
  return 0;
}

static char parse_action(const char *s) {
  if (s[0] == 'd' || s[0] == 'D') return 'd';
  if (s[0] == 'u' || s[0] == 'U') return 'u';
  return 't';
}

static void print_help(void) {
  Serial.println("=== Serial Debug Commands ===");
  Serial.println("  K <hid_hex> [d|u|t]       inject HID usage (e.g. K 04 t = 'a' tap)");
  Serial.println("  C <char> [d|u|t]          inject ASCII char (e.g. C a t, C 1 t)");
  Serial.println("  R <mod> <k1>..<k6>        inject full 8-byte boot report (7 hex bytes)");
  Serial.println("  S                         print status");
  Serial.println("  P                         print current FreePiano parameters");
  Serial.println("  ?                         print this help");
  Serial.println("Hint: C a t -> NoteOn ch=0 note=48 vel=80, then NoteOff");
  Serial.println("Stage2: K 3Ct (F3 keySig+1), K 3Et (F5 octL+1), K 42t (F9 velL+1)");
  Serial.println("Stage3: WS2812(GP16)=keyboard status/color, LED(GP25)=key signal");
  Serial.println("  L <mode> [ms]             force WS2812 color (default 3000ms):");
  Serial.println("                            0=red_slow 1=orange_fast 2=blue 3=cyan");
  Serial.println("                            4=green(L) 5=orange(R) 6=yellow 7=magenta 8=red_fast");
  Serial.println("  N <idx> <RRGGBB>          set one key light (idx 1..103), e.g. N 62 FF0000");
  Serial.println("  X                         all keys off");
  Serial.println("  Z                         re-enter T98 custom per-key light mode");
  Serial.println("  W <0|1>                   light frame variant: 0=65B(with report id) 1=64B(from AA)");
  Serial.println("  Q <0|1>                   quiet mode (1=stop per-report prints)");
}

static void handle_command(char *cmd) {
  cmd = next_token(cmd);
  char op = cmd[0];
  if (op == '\0') return;
  char *arg = next_token(cmd + 1);

  if (op == '?' || op == '/') { print_help(); return; }

  if (op == 'K' || op == 'k' || op == 'C' || op == 'c') {
    bool by_hex = (op == 'K' || op == 'k');
    uint8_t kc = 0;
    if (by_hex) {
      if (!parse_hex_byte(arg, &kc)) {
        Serial.println("ERR: need 2-digit hex HID code, e.g. K 04 t");
        return;
      }
    } else {
      if (arg[0] == '\0' || (kc = ascii_to_hid(arg[0])) == 0) {
        Serial.println("ERR: unsupported ASCII char (use a-z, 0-9, space)");
        return;
      }
    }
    char act = parse_action(next_token(arg + (by_hex ? 2 : 1)));
    Serial.printf("INJECT hid=%02X action=%c\r\n", (unsigned)kc, act);
    // 先释放上一条尚未到时的 tap, 避免残留 NoteOn
    if (g_pending_release != 0) {
      sim_set_key(g_pending_release, false);
      sim_flush();
      g_pending_release = 0;
    }
    if (act == 'd') {
      sim_set_key(kc, true);  sim_flush();
    } else if (act == 'u') {
      sim_set_key(kc, false); sim_flush();
    } else {
      sim_set_key(kc, true);  sim_flush();
      g_pending_release = kc;
      g_release_at = millis() + 60;
    }
    return;
  }

  if (op == 'R' || op == 'r') {
    uint8_t rep[8];
    rep[1] = 0;
    for (uint8_t i = 0; i < 7; i++) {
      char *tok = next_token(arg);
      uint8_t *dst = (i == 0) ? &rep[0] : &rep[i + 1];
      if (tok[0] == '\0' || !parse_hex_byte(tok, dst)) {
        Serial.println("ERR: R needs 7 hex bytes: mod k1 k2 k3 k4 k5 k6");
        return;
      }
      while (tok[0] && tok[0] != ' ' && tok[0] != '\t') tok++;
      arg = tok;
    }
    for (uint8_t i = 0; i < 8; i++) g_inject_report[i] = rep[i];
    __atomic_store_n(&g_inject_pending, (uint8_t)1, __ATOMIC_RELEASE);
    Serial.println("INJECT raw boot report");
    return;
  }

  // ── 逐键灯光命令（给 PC 端 MidiFollow 程序用） ──
  if (op == 'N' || op == 'n') {
    char *tok = next_token(arg);
    int idx = atoi(tok);
    while (tok[0] && tok[0] != ' ' && tok[0] != '\t') tok++;
    tok = next_token(tok);
    uint32_t rgb = 0;
    bool ok = true;
    for (uint8_t i = 0; i < 6; i++) {
      int nib = hex_nibble(tok[i]);
      if (nib < 0) { ok = false; break; }
      rgb = (rgb << 4) | (uint32_t)nib;
    }
    if (!ok || idx < 1 || idx > T98L_MAX_KEYIDX) {
      Serial.println("ERR: N <key_index 1..103> <RRGGBB>, e.g. N 62 FF0000");
      return;
    }
    t98l_set_key((uint8_t)idx, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb);
    return;
  }

  if (op == 'X' || op == 'x') {
    t98l_clear_all();
    Serial.println("LIGHT: all off");
    return;
  }

  if (op == 'Z' || op == 'z') {
    __atomic_store_n(&t98l_enter_req, true, __ATOMIC_RELEASE);
    Serial.printf("LIGHT: re-enter custom mode (mounted=%u)\r\n", (unsigned)t98l_ready());
    return;
  }

  if (op == 'W' || op == 'w') {
    // 报文形态切换: W 0 = 65 字节(带前导 ReportID), W 1 = 64 字节(从 AA 起)
    int v = atoi(next_token(arg));
    t98l_variant = (v == 1) ? 1 : 0;
    __atomic_store_n(&t98l_enter_req, true, __ATOMIC_RELEASE);
    Serial.printf("LIGHT: variant=%u (0=65B 1=64B), 重新进入自定义灯效\r\n", (unsigned)t98l_variant);
    return;
  }

  if (op == 'Q' || op == 'q') {
    g_quiet = (atoi(next_token(arg)) == 0) ? 0 : 1;
    Serial.printf("QUIET=%u\r\n", (unsigned)g_quiet);
    return;
  }

  if (op == 'S' || op == 's') {
    Serial.printf("STATUS: midi_mounted=%u kb_mounted=%u vid=%04X pid=%04X keymap=%u sim_mod=%02X\r\n",
                  (unsigned)tud_mounted(), (unsigned)g_kb_mounted,
                  (unsigned)g_kb_vid, (unsigned)g_kb_pid,
                  (unsigned)FP_KEYMAP_COUNT, (unsigned)g_sim_mod);
    char pbuf[128];
    fp_param_format(pbuf, sizeof(pbuf));
    Serial.println(pbuf);
    status_led_format(pbuf, sizeof(pbuf),
                      tud_mounted() ? 1 : 0, g_kb_mounted);
    Serial.println(pbuf);
    Serial.printf("LIGHT: mounted=%u dev=%u itf=%u route=%u variant=%u\r\n",
                  (unsigned)t98l_ready(), (unsigned)t98l_dev, (unsigned)t98l_itf,
                  (unsigned)t98l_route, (unsigned)t98l_variant);
    return;
  }

  if (op == 'P' || op == 'p') {
    char pbuf[128];
    fp_param_format(pbuf, sizeof(pbuf));
    Serial.println(pbuf);
    return;
  }

  if (op == 'L' || op == 'l') {
    char *tok = next_token(arg);
    int mode = atoi(tok);
    if (mode < 0 || mode > 8) {
      Serial.println("ERR: L needs mode 0..8 (0=red_slow 1=orange_fast 2=blue 3=cyan 4=green 5=orange 6=yellow 7=magenta 8=red_fast)");
      return;
    }
    uint32_t dur = 3000;
    while (tok[0] && tok[0] != ' ' && tok[0] != '\t') tok++;
    tok = next_token(tok);
    if (tok[0] != '\0') {
      long ms = atol(tok);
      if (ms >= 100 && ms <= 10000) dur = (uint32_t)ms;
    }
    status_led_force((fp_led_mode_t)mode, dur);
    char lbuf[128];
    status_led_format(lbuf, sizeof(lbuf), tud_mounted() ? 1 : 0, g_kb_mounted);
    Serial.printf("LED FORCE mode=%d dur=%lums -> %s\r\n", mode, (unsigned long)dur, lbuf);
    return;
  }

  Serial.printf("ERR: unknown command '%c' (send ? for help)\r\n", op);
}

static void poll_serial(void) {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r' || c == '\n') {
      if (g_cmd_len > 0) {
        g_cmd_buf[g_cmd_len] = '\0';
        handle_command(g_cmd_buf);
        g_cmd_len = 0;
      }
    } else if (g_cmd_len < sizeof(g_cmd_buf) - 1) {
      g_cmd_buf[g_cmd_len++] = c;
    }
  }
}

// ---------------- core0: USB MIDI Device ----------------
void setup() {
  Serial.begin(115200);
  usb_midi.begin();
  fp_params_init();
  bool led_ok = status_led_init();

  Serial.println("Pico 2 FreePiano USB MIDI converter ready");
  Serial.printf("Keymap entries: %u (1:1 freepiano.map)\r\n", (unsigned)FP_KEYMAP_COUNT);
  Serial.printf("Status LEDs: WS2812(GP16/PIO1_SM0)=%s, KBD_LED(GP25)=ON\r\n",
                led_ok ? "OK" : "FAIL");
  print_help();
}

void loop() {
  poll_serial();

  // 阶段 3: 每 20ms 刷新双 LED 状态 (非阻塞)
  status_led_tick(tud_mounted() ? 1 : 0, g_kb_mounted);

  static uint32_t last_hb = 0;
  if ((uint32_t)(millis() - last_hb) >= 3000) {
    last_hb = millis();
    Serial.printf("HB: midi=%u kb=%u kb_if=%u first=%u vid=%04X pid=%04X mask=%02X\r\n",
                  (unsigned)tud_mounted(), (unsigned)g_kb_mounted,
                  (unsigned)g_kb_instance, (unsigned)g_got_first_report,
                  (unsigned)g_kb_vid, (unsigned)g_kb_pid, (unsigned)g_mount_seen);
    for (uint8_t i = 0; i < 8; i++) {
      if (g_mount_seen & (1 << i)) {
        Serial.printf("  IF%u: proto=%u desc_len=%u kbd_usage=%u recv=%u\r\n",
                      (unsigned)i, (unsigned)g_dbg_if_proto[i],
                      (unsigned)g_dbg_if_desclen[i], (unsigned)g_dbg_if_kbdusage[i],
                      (unsigned)g_dbg_recv_ret[i]);
      }
    }
  }

  // 打印 core1 上报的 F1~F12 参数变更事件
  uint8_t pevt = __atomic_exchange_n(&g_param_evt, (uint8_t)0, __ATOMIC_ACQUIRE);
  if (pevt == 1) {
    status_led_notify_param();  // WS2812 紫色提示参数变更
    char pbuf[128];
    fp_param_format(pbuf, sizeof(pbuf));
    Serial.printf("FKEY hid=%02X -> %s\r\n", (unsigned)g_param_key, pbuf);
  } else if (pevt == 2) {
    status_led_notify_param();
    Serial.printf("FKEY hid=%02X -> FreePiano internal command (Play/Record/Menu), no MIDI\r\n",
                  (unsigned)g_param_key);
  }

  if (!g_quiet && __atomic_exchange_n(&g_dbg_raw_flag, (uint8_t)0, __ATOMIC_ACQUIRE)) {
    uint16_t n = __atomic_load_n(&g_dbg_raw_len, __ATOMIC_RELAXED);
    uint16_t show = (n < 24) ? n : 24;
    Serial.printf("HID raw(len=%u):", (unsigned)n);
    for (uint16_t i = 0; i < show; i++) {
      Serial.printf(" %02X", (unsigned)g_dbg_raw[i]);
    }
    Serial.println();
  }

  // 非阻塞 tap 到时释放
  if (g_pending_release != 0 && (int32_t)(millis() - g_release_at) >= 0) {
    uint8_t kc = g_pending_release;
    g_pending_release = 0;
    sim_set_key(kc, false);
    sim_flush();
  }

  // 逐帧打印 core1 收到的 HID Boot 报告 (真实键盘与串口注入均经过这里)
  while (!g_quiet &&
         __atomic_load_n(&g_dbg_r, __ATOMIC_RELAXED) !=
         __atomic_load_n(&g_dbg_w, __ATOMIC_ACQUIRE)) {
    uint8_t r = __atomic_load_n(&g_dbg_r, __ATOMIC_RELAXED);
    Serial.printf("HID report: mod=%02X keys=%02X %02X %02X %02X %02X %02X\r\n",
                  (unsigned)g_dbg_ring[r][0],
                  (unsigned)g_dbg_ring[r][2], (unsigned)g_dbg_ring[r][3],
                  (unsigned)g_dbg_ring[r][4], (unsigned)g_dbg_ring[r][5],
                  (unsigned)g_dbg_ring[r][6], (unsigned)g_dbg_ring[r][7]);
    __atomic_store_n(&g_dbg_r, (uint8_t)((r + 1) & (DBG_RING_SIZE - 1)), __ATOMIC_RELEASE);
  }
  // freepiano.map L5: Sustain In_0 127 -> USB MIDI 挂载后由 core0 直接发送初始延音开
  // 直接发送而非入队, 保证队列严格为 core1 单生产者 / core0 单消费者
  static bool cc64_sent = false;
  if (!cc64_sent && tud_mounted()) {
    cc64_sent = true;
    midi_send_packet((uint8_t)(0xB0 | FP_CH_LEFT), 64, 127);
  }

  // 打印 core1 上报的 HID 枚举诊断
  if (__atomic_exchange_n(&g_dbg_mount_evt, (uint8_t)0, __ATOMIC_ACQUIRE)) {
    Serial.printf("HID mount: itf_proto=%u desc_len=%u setproto_ret=%u\r\n",
                  (unsigned)g_dbg_itf_proto, (unsigned)g_dbg_desc_len,
                  (unsigned)g_dbg_setproto_ret);
  }
  if (__atomic_exchange_n(&g_dbg_proto_evt, (uint8_t)0, __ATOMIC_ACQUIRE)) {
    Serial.printf("HID set_protocol_complete: proto=%u\r\n", (unsigned)g_dbg_proto_cb);
  }

  // 打印 core1 上报的状态事件
  uint8_t ev = g_kb_event;
  if (ev != 0) {
    g_kb_event = 0;
    switch (ev) {
      case 1:
        Serial.printf("HID Keyboard mounted: VID=%04X PID=%04X\r\n", g_kb_vid, g_kb_pid);
        break;
      case 2:
        Serial.println("HID Keyboard unmounted");
        status_led_set_keyboard_signal(0);
        break;
      case 3:
        status_led_notify_error();
        Serial.println("ERROR: CPU clock invalid for PIO-USB; set 120 or 240 MHz");
        break;
      case 4:
        status_led_notify_kbd_fault();
        Serial.printf("ERROR: HID report length=%u (expected 8, Boot Protocol failed)\r\n",
                      (unsigned)g_dbg_bad_len);
        break;
      default:
        break;
    }
  }

  // 消费队列, 发送 USB MIDI 包
  midi_event_t ev_midi;
  while (midi_dequeue(&ev_midi)) {
    midi_send_packet(ev_midi.status, ev_midi.d1, ev_midi.d2);
    // 仅 NoteOn 触发按键颜色反馈: 左手 CH1=绿, 右手 CH2=橙, 亮度随力度
    if ((ev_midi.status & 0xF0) == 0x90 && ev_midi.d2 > 0) {
      status_led_notify_note(ev_midi.status & 0x0F, ev_midi.d2);
    }
    if (g_quiet) continue;
    if ((ev_midi.status & 0xF0) == 0x90) {
      Serial.printf("NoteOn  ch=%u note=%u vel=%u\r\n",
                    (unsigned)(ev_midi.status & 0x0F),
                    (unsigned)ev_midi.d1, (unsigned)ev_midi.d2);
    } else if ((ev_midi.status & 0xF0) == 0x80) {
      Serial.printf("NoteOff ch=%u note=%u\r\n",
                    (unsigned)(ev_midi.status & 0x0F),
                    (unsigned)ev_midi.d1);
    } else if ((ev_midi.status & 0xF0) == 0xB0) {
      Serial.printf("CC      ch=%u ctrl=%u val=%u\r\n",
                    (unsigned)(ev_midi.status & 0x0F),
                    (unsigned)ev_midi.d1, (unsigned)ev_midi.d2);
    }
  }
}

// ---------------- core1: PIO-USB Host ----------------
void setup1() {
  uint32_t cpu_hz = clock_get_hz(clk_sys);
  if (cpu_hz != 120000000UL && cpu_hz != 240000000UL) {
    g_kb_event = 3;
    while (1) delay(1);
  }

  pio_usb_configuration_t pio_cfg = PIO_USB_DEFAULT_CONFIG;
  pio_cfg.pin_dp = PIN_USB_HOST_DP;
  USBHost.configure_pio_usb(HOST_RHPORT, &pio_cfg);
  USBHost.begin(HOST_RHPORT);
}

void loop1() {
  USBHost.task();

  // T98 灯光: 攒表 → 20ms 内下发整张色表
  t98l_tick();

  // 若 mount 时中断 IN 未启动成功, 周期性补发接收请求
  if ((uint32_t)(millis() - g_last_recv_try) >= 1000) {
    g_last_recv_try = millis();
    for (uint8_t i = 0; i < 8; i++) {
      if ((g_mount_seen & (1 << i)) && g_dbg_recv_ret[i] != 1) {
        bool ok = tuh_hid_receive_report(g_kb_dev_addr, i);
        g_dbg_recv_ret[i] = ok ? 3 : 2;
      }
    }
  }

  // 消费 core0 串口注入的 HID Boot 报告 (与真实键盘走同一处理函数)
  if (__atomic_exchange_n(&g_inject_pending, (uint8_t)0, __ATOMIC_ACQUIRE)) {
    uint8_t rep[8];
    for (uint8_t i = 0; i < 8; i++) rep[i] = g_inject_report[i];
    process_keyboard_report(rep, 8);
  }
}

// ---------------- TinyUSB Host 回调 (运行于 core1) ----------------
extern "C" {

void tuh_hid_mount_cb(uint8_t dev_addr, uint8_t instance,
                      uint8_t const *desc_report, uint16_t desc_len) {
  (void)desc_report;
  uint16_t vid = 0, pid = 0;
  tuh_vid_pid_get(dev_addr, &vid, &pid);
  g_kb_vid = vid;
  g_kb_pid = pid;

  uint8_t itf_protocol = tuh_hid_interface_protocol(dev_addr, instance);
  uint8_t idx = (instance < 8) ? instance : 7;
  g_kb_dev_addr = dev_addr;
  g_mount_seen |= (uint8_t)(1 << idx);
  g_dbg_if_proto[idx] = itf_protocol;
  g_dbg_if_desclen[idx] = desc_len;
  g_dbg_itf_proto = itf_protocol;
  g_dbg_desc_len = desc_len;

  // 扫描 HID 报告描述符, 查找 Usage Page(Generic Desktop=0x01) + Usage(Keyboard=0x06)
  // 不少复合键盘把 bInterfaceProtocol 置 0, 只能靠描述符识别键盘接口
  bool is_kbd = false;
  for (uint16_t i = 0; (uint16_t)(i + 3) < desc_len; i++) {
    if (desc_report[i] == 0x05 && desc_report[i + 1] == 0x01 &&
        desc_report[i + 2] == 0x09 && desc_report[i + 3] == 0x06) {
      is_kbd = true;
      break;
    }
  }
  g_dbg_if_kbdusage[idx] = is_kbd ? 1 : 0;

  // T98 灯光通道: 厂商自定义接口（UsagePage 0xFF02 / Usage 0x0002），只发 65 字节 Output 报告、不收按键报告
  bool is_t98_light = false;
  for (uint16_t i = 0; (uint16_t)(i + 2) < desc_len; i++) {
    if (desc_report[i] == 0x06 && desc_report[i + 1] == 0x02 && desc_report[i + 2] == 0xFF) {
      is_t98_light = true;
      break;
    }
  }
  if (is_t98_light && (vid == 0x1A2C) && (pid == 0x8FFF || pid == 0xA047) && !t98l_ready()) {
    t98l_on_mount(dev_addr, instance);
    g_dbg_recv_ret[idx] = 1;     // 该接口不启动接收，避免每秒重试刷屏
    __atomic_store_n(&g_dbg_mount_evt, (uint8_t)1, __ATOMIC_RELEASE);
    return;
  }

  if ((itf_protocol == HID_ITF_PROTOCOL_KEYBOARD || is_kbd) &&
      g_kb_instance == 0xFF) {
    g_kb_instance = instance;
    g_got_first_report = 0;
    // 键盘接口已枚举即视为在线, WS2812 可立即由蓝转青, 无需等第一帧按键报告
    g_kb_mounted = 1;
  }

  // 对所有 HID 接口启动接收 (其中只有键盘接口的报告会被解析为 MIDI)
  bool ok = tuh_hid_receive_report(dev_addr, instance);
  g_dbg_recv_ret[idx] = ok ? 1 : 2;
  g_last_recv_try = millis();
  __atomic_store_n(&g_dbg_mount_evt, (uint8_t)1, __ATOMIC_RELEASE);
}

void tuh_hid_set_protocol_complete_cb(uint8_t dev_addr, uint8_t instance, uint8_t protocol) {
  if (instance != g_kb_instance) return;
  g_dbg_proto_cb = protocol;
  __atomic_store_n(&g_dbg_proto_evt, (uint8_t)1, __ATOMIC_RELEASE);
  if (protocol == HID_PROTOCOL_BOOT) {
    g_kb_mounted = 1;
    g_kb_event = 1;
  }
  tuh_hid_receive_report(dev_addr, instance);
}

void tuh_hid_umount_cb(uint8_t dev_addr, uint8_t instance) {
  (void)dev_addr;
  (void)instance;
  t98l_on_unmount();          // 灯光通道断开时清空色表，重插后重新进入自定义灯效
  // 清空按键状态, 防止重新插入后残留 NoteOn
  memset(g_prev_codes, 0, sizeof(g_prev_codes));
  memset(g_active_notes, -1, sizeof(g_active_notes));
  g_prev_count = 0;
  g_sustain_down = false;
  status_led_set_keyboard_signal(0);
  g_kb_mounted = 0;
  g_kb_instance = 0xFF;
  g_mount_seen = 0;
  g_dbg_other_shown = 0;
  memset((void *)g_dbg_if_proto, 0, sizeof(g_dbg_if_proto));
  memset((void *)g_dbg_if_kbdusage, 0, sizeof(g_dbg_if_kbdusage));
  memset((void *)g_dbg_recv_ret, 0, sizeof(g_dbg_recv_ret));
  g_kb_event = 2;
}

void dump_raw_report(uint16_t len, uint8_t const *report) {
  g_dbg_bad_len = len;
  uint16_t n = (len < 32) ? len : 32;
  for (uint16_t i = 0; i < n; i++) g_dbg_raw[i] = report[i];
  __atomic_store_n(&g_dbg_raw_len, len, __ATOMIC_RELAXED);
  __atomic_store_n(&g_dbg_raw_flag, (uint8_t)1, __ATOMIC_RELEASE);
}

void tuh_hid_report_received_cb(uint8_t dev_addr, uint8_t instance,
                                uint8_t const *report, uint16_t len) {
  uint8_t idx = (instance < 8) ? instance : 7;
  if (instance == g_kb_instance) {
    g_got_first_report = 1;
    g_kb_mounted = 1;
    // 兼容 8 字节 Boot 报告与 9 字节 (Report ID=1 + 8 字节键码) 报告
    uint8_t const *kbd = report;
    uint16_t klen = len;
    if (len == 9 && report[0] == 1) {
      kbd = report + 1;
      klen = 8;
    }
    if (klen != 8) {
      dump_raw_report(len, report);
      g_kb_event = 4;
    } else {
      process_keyboard_report(kbd, 8);
    }
  } else if (g_dbg_other_shown < 4) {
    // 非键盘接口只打印最初几帧用于确认格式, 避免刷屏
    g_dbg_other_shown++;
    dump_raw_report(len, report);
  }
  if (!tuh_hid_receive_report(dev_addr, instance)) {
    g_dbg_recv_ret[idx] = 2;
  }
}

} // extern "C"
