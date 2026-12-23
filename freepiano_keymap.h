/*
 * freepiano_keymap.h
 *
 * 1:1 复刻 FreePiano 2.2.2 官方默认键位文件 freepiano.map
 * 来源: freepiano_2.2.2.1_win32.zip -> freepiano/keymap/freepiano.map
 *
 * 重要概念澄清:
 *   USB HID Boot Keyboard 报告里传的是 HID Usage ID (Usage Page 0x07),
 *   不是 ASCII 码. 例如 'z' 的 ASCII = 0x7A, 但 HID Usage ID = 0x1D;
 *   Left Shift / Right Shift 在 modifier 字节中, 没有 ASCII 码.
 *   因此本表以 HID Usage ID 为键, 与 FreePiano 的物理按键一一对应.
 *
 * 通道与力度来源 (freepiano.map 第 3-6 行):
 *   Velocity In_0 80     -> 左手(主键盘)   NoteOn velocity = 80,  MIDI CH1 (0-based 0)
 *   Velocity In_1 100    -> 右手(小键盘区) NoteOn velocity = 100, MIDI CH2 (0-based 1)
 *   Sustain  In_0 127    -> 左手默认延音 CC64 = 127, 由 ESC 键切换
 *
 * MIDI 音符编号公式: note = (octave + 1) * 12 + semitone(C=0, C#=1, ..., B=11)
 *   C4 = 60 (中央 C)
 */

#ifndef FREEPIANO_KEYMAP_H
#define FREEPIANO_KEYMAP_H

#include <stdint.h>

#define FP_CH_LEFT   0   // In_0: 主键盘(左手伴奏)
#define FP_CH_RIGHT  1   // In_1: 数字小键盘 + 方向/编辑键(右手主旋律)
#define FP_VEL_LEFT  80
#define FP_VEL_RIGHT 100
#define FP_NO_MAP    0xFF

typedef struct {
  uint8_t hid;       // USB HID Usage ID (Keyboard/Keypad Page 0x07)
  uint8_t note;      // MIDI Note Number (0..127)
  uint8_t channel;   // 0 = In_0, 1 = In_1
  uint8_t velocity;  // 80 或 100
} fp_key_entry_t;

/*
 * 共 80 条音符映射, 与 freepiano.map 第 8~91 行逐行对应.
 * 注释格式为 "freepiano.map 行号: 原始行内容".
 */
static const fp_key_entry_t FP_KEYMAP[] = {

  /* ===== 右手 / In_1 (freepiano.map L8~L34, 共 27 条) ===== */
  {0x50, 48, FP_CH_RIGHT, FP_VEL_RIGHT},  // L8 : key left     NoteOn 1 c3
  {0x51, 50, FP_CH_RIGHT, FP_VEL_RIGHT},  // L9 : key down     NoteOn 1 d3
  {0x4F, 52, FP_CH_RIGHT, FP_VEL_RIGHT},  // L10: key right    NoteOn 1 e3
  {0x52, 53, FP_CH_RIGHT, FP_VEL_RIGHT},  // L11: key up       NoteOn 1 f3
  {0x62, 55, FP_CH_RIGHT, FP_VEL_RIGHT},  // L12: key num0     NoteOn 1 g3
  {0x63, 57, FP_CH_RIGHT, FP_VEL_RIGHT},  // L13: key num.     NoteOn 1 a3
  {0x58, 59, FP_CH_RIGHT, FP_VEL_RIGHT},  // L14: key numenter NoteOn 1 b3
  {0x59, 60, FP_CH_RIGHT, FP_VEL_RIGHT},  // L15: key num1     NoteOn 1 c4
  {0x5A, 62, FP_CH_RIGHT, FP_VEL_RIGHT},  // L16: key num2     NoteOn 1 d4
  {0x5B, 64, FP_CH_RIGHT, FP_VEL_RIGHT},  // L17: key num3     NoteOn 1 e4
  {0x5C, 65, FP_CH_RIGHT, FP_VEL_RIGHT},  // L18: key num4     NoteOn 1 f4
  {0x5D, 67, FP_CH_RIGHT, FP_VEL_RIGHT},  // L19: key num5     NoteOn 1 g4
  {0x5E, 69, FP_CH_RIGHT, FP_VEL_RIGHT},  // L20: key num6     NoteOn 1 a4
  {0x5F, 71, FP_CH_RIGHT, FP_VEL_RIGHT},  // L21: key num7     NoteOn 1 b4
  {0x60, 72, FP_CH_RIGHT, FP_VEL_RIGHT},  // L22: key num8     NoteOn 1 c5
  {0x61, 74, FP_CH_RIGHT, FP_VEL_RIGHT},  // L23: key num9     NoteOn 1 d5
  {0x57, 76, FP_CH_RIGHT, FP_VEL_RIGHT},  // L24: key num+     NoteOn 1 e5
  {0x53, 77, FP_CH_RIGHT, FP_VEL_RIGHT},  // L25: key numlock  NoteOn 1 f5
  {0x54, 79, FP_CH_RIGHT, FP_VEL_RIGHT},  // L26: key num/     NoteOn 1 g5
  {0x55, 81, FP_CH_RIGHT, FP_VEL_RIGHT},  // L27: key num*     NoteOn 1 a5
  {0x56, 83, FP_CH_RIGHT, FP_VEL_RIGHT},  // L28: key num-     NoteOn 1 b5
  {0x4C, 84, FP_CH_RIGHT, FP_VEL_RIGHT},  // L29: key delete   NoteOn 1 c6
  {0x4D, 86, FP_CH_RIGHT, FP_VEL_RIGHT},  // L30: key end      NoteOn 1 d6
  {0x4E, 88, FP_CH_RIGHT, FP_VEL_RIGHT},  // L31: key pgdn     NoteOn 1 e6
  {0x49, 89, FP_CH_RIGHT, FP_VEL_RIGHT},  // L32: key insert   NoteOn 1 f6
  {0x4A, 91, FP_CH_RIGHT, FP_VEL_RIGHT},  // L33: key home     NoteOn 1 g6
  {0x4B, 93, FP_CH_RIGHT, FP_VEL_RIGHT},  // L34: key pgup     NoteOn 1 a6

  /* ===== 左手 / In_0 底排 (freepiano.map L36~L47, 共 12 条) ===== */
  {0xE1, 35, FP_CH_LEFT, FP_VEL_LEFT},    // L36: key shift    NoteOn 0 b1 (LShift, modifier bit1)
  {0x1D, 36, FP_CH_LEFT, FP_VEL_LEFT},    // L37: key z        NoteOn 0 c2
  {0x1B, 38, FP_CH_LEFT, FP_VEL_LEFT},    // L38: key x        NoteOn 0 d2
  {0x06, 40, FP_CH_LEFT, FP_VEL_LEFT},    // L39: key c        NoteOn 0 e2
  {0x19, 41, FP_CH_LEFT, FP_VEL_LEFT},    // L40: key v        NoteOn 0 f2
  {0x05, 43, FP_CH_LEFT, FP_VEL_LEFT},    // L41: key b        NoteOn 0 g2
  {0x11, 45, FP_CH_LEFT, FP_VEL_LEFT},    // L42: key n        NoteOn 0 a2
  {0x10, 47, FP_CH_LEFT, FP_VEL_LEFT},    // L43: key m        NoteOn 0 b2
  {0x36, 48, FP_CH_LEFT, FP_VEL_LEFT},    // L44: key ,        NoteOn 0 c3
  {0x37, 50, FP_CH_LEFT, FP_VEL_LEFT},    // L45: key .        NoteOn 0 d3
  {0x38, 52, FP_CH_LEFT, FP_VEL_LEFT},    // L46: key /        NoteOn 0 e3
  {0xE5, 53, FP_CH_LEFT, FP_VEL_LEFT},    // L47: key rshift   NoteOn 0 f3 (RShift, modifier bit5)

  /* ===== 左手 / In_0 ASD 排 (freepiano.map L49~L61, 共 13 条) ===== */
  {0x39, 47, FP_CH_LEFT, FP_VEL_LEFT},    // L49: key caps     NoteOn 0 b2
  {0x04, 48, FP_CH_LEFT, FP_VEL_LEFT},    // L50: key a        NoteOn 0 c3
  {0x16, 50, FP_CH_LEFT, FP_VEL_LEFT},    // L51: key s        NoteOn 0 d3
  {0x07, 52, FP_CH_LEFT, FP_VEL_LEFT},    // L52: key d        NoteOn 0 e3
  {0x09, 53, FP_CH_LEFT, FP_VEL_LEFT},    // L53: key f        NoteOn 0 f3
  {0x0A, 55, FP_CH_LEFT, FP_VEL_LEFT},    // L54: key g        NoteOn 0 g3
  {0x0B, 57, FP_CH_LEFT, FP_VEL_LEFT},    // L55: key h        NoteOn 0 a3
  {0x0D, 59, FP_CH_LEFT, FP_VEL_LEFT},    // L56: key j        NoteOn 0 b3
  {0x0E, 60, FP_CH_LEFT, FP_VEL_LEFT},    // L57: key k        NoteOn 0 c4
  {0x0F, 62, FP_CH_LEFT, FP_VEL_LEFT},    // L58: key l        NoteOn 0 d4
  {0x33, 64, FP_CH_LEFT, FP_VEL_LEFT},    // L59: key ;        NoteOn 0 e4
  {0x34, 65, FP_CH_LEFT, FP_VEL_LEFT},    // L60: key '        NoteOn 0 f4
  {0x28, 67, FP_CH_LEFT, FP_VEL_LEFT},    // L61: key enter    NoteOn 0 g4

  /* ===== 左手 / In_0 QWERT 排 (freepiano.map L63~L76, 共 14 条) ===== */
  {0x2B, 59, FP_CH_LEFT, FP_VEL_LEFT},    // L63: key tab      NoteOn 0 b3
  {0x14, 60, FP_CH_LEFT, FP_VEL_LEFT},    // L64: key q        NoteOn 0 c4
  {0x1A, 62, FP_CH_LEFT, FP_VEL_LEFT},    // L65: key w        NoteOn 0 d4
  {0x08, 64, FP_CH_LEFT, FP_VEL_LEFT},    // L66: key e        NoteOn 0 e4
  {0x15, 65, FP_CH_LEFT, FP_VEL_LEFT},    // L67: key r        NoteOn 0 f4
  {0x17, 67, FP_CH_LEFT, FP_VEL_LEFT},    // L68: key t        NoteOn 0 g4
  {0x1C, 69, FP_CH_LEFT, FP_VEL_LEFT},    // L69: key y        NoteOn 0 a4
  {0x18, 71, FP_CH_LEFT, FP_VEL_LEFT},    // L70: key u        NoteOn 0 b4
  {0x0C, 72, FP_CH_LEFT, FP_VEL_LEFT},    // L71: key i        NoteOn 0 c5
  {0x12, 74, FP_CH_LEFT, FP_VEL_LEFT},    // L72: key o        NoteOn 0 d5
  {0x13, 76, FP_CH_LEFT, FP_VEL_LEFT},    // L73: key p        NoteOn 0 e5
  {0x2F, 77, FP_CH_LEFT, FP_VEL_LEFT},    // L74: key [        NoteOn 0 f5
  {0x30, 79, FP_CH_LEFT, FP_VEL_LEFT},    // L75: key ]        NoteOn 0 g5
  {0x31, 81, FP_CH_LEFT, FP_VEL_LEFT},    // L76: key \        NoteOn 0 a5

  /* ===== 左手 / In_0 数字排 (freepiano.map L78~L91, 共 14 条) ===== */
  {0x35, 71, FP_CH_LEFT, FP_VEL_LEFT},    // L78: key `        NoteOn 0 b4
  {0x1E, 72, FP_CH_LEFT, FP_VEL_LEFT},    // L79: key 1        NoteOn 0 c5
  {0x1F, 74, FP_CH_LEFT, FP_VEL_LEFT},    // L80: key 2        NoteOn 0 d5
  {0x20, 76, FP_CH_LEFT, FP_VEL_LEFT},    // L81: key 3        NoteOn 0 e5
  {0x21, 77, FP_CH_LEFT, FP_VEL_LEFT},    // L82: key 4        NoteOn 0 f5
  {0x22, 79, FP_CH_LEFT, FP_VEL_LEFT},    // L83: key 5        NoteOn 0 g5
  {0x23, 81, FP_CH_LEFT, FP_VEL_LEFT},    // L84: key 6        NoteOn 0 a5
  {0x24, 83, FP_CH_LEFT, FP_VEL_LEFT},    // L85: key 7        NoteOn 0 b5
  {0x25, 84, FP_CH_LEFT, FP_VEL_LEFT},    // L86: key 8        NoteOn 0 c6
  {0x26, 86, FP_CH_LEFT, FP_VEL_LEFT},    // L87: key 9        NoteOn 0 d6
  {0x27, 88, FP_CH_LEFT, FP_VEL_LEFT},    // L88: key 0        NoteOn 0 e6
  {0x2D, 89, FP_CH_LEFT, FP_VEL_LEFT},    // L89: key -        NoteOn 0 f6
  {0x2E, 91, FP_CH_LEFT, FP_VEL_LEFT},    // L90: key =        NoteOn 0 g6
  {0x2A, 93, FP_CH_LEFT, FP_VEL_LEFT},    // L91: key back     NoteOn 0 a6
};

#define FP_KEYMAP_COUNT (sizeof(FP_KEYMAP) / sizeof(FP_KEYMAP[0]))

/* 查表: 命中返回指向表项的指针, 未命中返回 NULL */
static inline const fp_key_entry_t *fp_lookup(uint8_t hid_code) {
  for (uint16_t i = 0; i < FP_KEYMAP_COUNT; i++) {
    if (FP_KEYMAP[i].hid == hid_code) {
      return &FP_KEYMAP[i];
    }
  }
  return NULL;
}

#endif /* FREEPIANO_KEYMAP_H */
