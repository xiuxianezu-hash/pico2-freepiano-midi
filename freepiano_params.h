/*
 * freepiano_params.h
 *
 * 阶段 2: 1:1 落实 FreePiano 2.2.2 官方默认键位 freepiano.map L95~L108
 * 的演奏参数命令。参数在 Pico 2 固件内直接作用于 MIDI 音符转换,
 * 不改变 USB 拓扑 (原生 USB MIDI Device + GP12/GP13 PIO-USB Host)。
 *
 * 命令来源 (freepiano.map 原文):
 *   L95  keydown F1          Group         Inc 1
 *   L96  keydown F2          Group         Dec 1
 *   L97  keydown F3          KeySignature  Inc 1
 *   L98  keydown F4          KeySignature  Dec 1
 *   L100 keydown F5          Octshift      0 Inc 1
 *   L101 keydown F6          Octshift      0 Dec 1
 *   L102 keydown F7          Octshift      1 Inc 1
 *   L103 keydown F8          Octshift      1 Dec 1
 *   L105 keydown F9          Velocity      In_0 Inc 1
 *   L106 keydown F10         Velocity      In_0 Dec 1
 *   L107 keydown F11         Velocity      In_1 Inc 1
 *   L108 keydown F12         Velocity      In_1 Dec 1
 *   L110 keydown PrintScreen Play
 *   L111 keydown ScrollLock  Record
 *   L112 keydown Pause       Menu
 *
 * 官方参数范围 (https://freepiano.tiwb.com/cn/docs/scripts/):
 *   KeySignature (曲调): -4 .. +7, 0=C, 五度圈, 主音相对 C 的半音数 = (7*k) mod 12
 *   Octshift     (八度): -4 .. +4, 每个输入通道独立
 *   Velocity     (力度): 0 .. 127, 每个输入通道独立
 *   Group        (分组): 默认布局仅 1 组; 本实现提供 4 组循环切换, 每组独立保存参数
 *
 * 跨核约定:
 *   g_fp_groups[] / g_fp_group_cur 仅 core1 读写;
 *   g_fp_params (32 位原子打包快照) core1 写、core0 读, 保证状态无撕裂。
 */

#ifndef FREEPIANO_PARAMS_H
#define FREEPIANO_PARAMS_H

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

#define FP_GROUP_COUNT   4
#define FP_SIG_MIN       (-4)
#define FP_SIG_MAX       7
#define FP_OCT_MIN       (-4)
#define FP_OCT_MAX       4
#define FP_VEL_MIN       1
#define FP_VEL_MAX       127

// freepiano.map L95~L112 功能键 HID Usage ID (Keyboard/Keypad Page 0x07)
#define HID_F1           0x3A
#define HID_F2           0x3B
#define HID_F3           0x3C
#define HID_F4           0x3D
#define HID_F5           0x3E
#define HID_F6           0x3F
#define HID_F7           0x40
#define HID_F8           0x41
#define HID_F9           0x42
#define HID_F10          0x43
#define HID_F11          0x44
#define HID_F12          0x45
#define HID_PRINTSCREEN  0x46
#define HID_SCROLLLOCK   0x47
#define HID_PAUSE        0x48

typedef struct {
  int8_t  key_signature;  // 曲调 -4..+7 (0=C)
  int8_t  octave[2];      // In_0 / In_1 八度 -4..+4
  uint8_t velocity[2];    // In_0 / In_1 力度 1..127
} fp_group_t;

typedef struct {
  uint8_t group;
  int8_t  key_signature;
  int8_t  octave[2];
  uint8_t velocity[2];
} fp_param_snapshot_t;

static fp_group_t g_fp_groups[FP_GROUP_COUNT] = {
  { 0, { 0, 0 }, { FP_VEL_LEFT, FP_VEL_RIGHT } },
  { 0, { 0, 0 }, { FP_VEL_LEFT, FP_VEL_RIGHT } },
  { 0, { 0, 0 }, { FP_VEL_LEFT, FP_VEL_RIGHT } },
  { 0, { 0, 0 }, { FP_VEL_LEFT, FP_VEL_RIGHT } }
};
static uint8_t g_fp_group_cur = 0;
static volatile uint32_t g_fp_params = 0;   // 32 位原子快照, 见位分配

/*
 * 32 位快照位分配 (共 28 bit):
 *   bit  0.. 3 : key_signature + 4        (0..11, 表示 -4..+7)
 *   bit  4.. 7 : octave[0] + 4            (0..8,  表示 -4..+4)
 *   bit  8..11 : octave[1] + 4            (0..8,  表示 -4..+4)
 *   bit 12..18 : velocity[0]              (1..127)
 *   bit 19..25 : velocity[1]              (1..127)
 *   bit 26..27 : current group            (0..3)
 *   bit 28..31 : 保留
 */
static inline uint32_t fp_pack_params(uint8_t group,
                                      int8_t sig,
                                      int8_t oct0, int8_t oct1,
                                      uint8_t vel0, uint8_t vel1) {
  uint32_t v = 0;
  v |= ((uint32_t)(sig + 4) & 0x0F);
  v |= (((uint32_t)(oct0 + 4) & 0x0F) << 4);
  v |= (((uint32_t)(oct1 + 4) & 0x0F) << 8);
  v |= (((uint32_t)vel0 & 0x7F) << 12);
  v |= (((uint32_t)vel1 & 0x7F) << 19);
  v |= (((uint32_t)group & 0x03) << 26);
  return v;
}

static inline void fp_unpack_params(uint32_t v, fp_param_snapshot_t *out) {
  out->key_signature = (int8_t)((int)(v & 0x0F) - 4);
  out->octave[0]     = (int8_t)((int)((v >> 4) & 0x0F) - 4);
  out->octave[1]     = (int8_t)((int)((v >> 8) & 0x0F) - 4);
  out->velocity[0]   = (uint8_t)((v >> 12) & 0x7F);
  out->velocity[1]   = (uint8_t)((v >> 19) & 0x7F);
  out->group         = (uint8_t)((v >> 26) & 0x03);
}

static inline fp_param_snapshot_t fp_params_read(void) {
  fp_param_snapshot_t s;
  fp_unpack_params(__atomic_load_n(&g_fp_params, __ATOMIC_ACQUIRE), &s);
  return s;
}

static inline void fp_params_commit(void) {
  fp_group_t *g = &g_fp_groups[g_fp_group_cur];
  uint32_t packed = fp_pack_params(g_fp_group_cur, g->key_signature,
                                   g->octave[0], g->octave[1],
                                   g->velocity[0], g->velocity[1]);
  __atomic_store_n(&g_fp_params, packed, __ATOMIC_RELEASE);
}

static inline void fp_params_init(void) {
  g_fp_group_cur = 0;
  fp_params_commit();
}

static inline int fp_clamp_int(int v, int lo, int hi) {
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

/*
 * 曲调 (KeySignature) -> 主音相对 C 的半音数, 按五度圈:
 *   -4=Ab(+8), -3=Eb(+3), -2=Bb(+10), -1=F(+5),
 *    0=C(+0), +1=G(+7), +2=D(+2), +3=A(+9),
 *   +4=E(+4), +5=B(+11), +6=F#(+6), +7=C#(+1)
 * 大调音阶为同一音程模式 [0,2,4,5,7,9,11] 的整体平移, 因此
 * 对基音做固定半音移调即可把 C 大调键位映射为目标调的大调音阶。
 */
static inline uint8_t fp_sig_semitones(int8_t sig) {
  int s = (7 * (int)sig) % 12;
  if (s < 0) s += 12;
  return (uint8_t)s;
}

/*
 * 应用一条功能键命令 (仅 keydown 沿调用, 运行于 core1)。
 * 返回:
 *   0 = 非功能键
 *   1 = 演奏参数已改变 (core0 应打印 PARAM 行)
 *   2 = FreePiano 软件内部命令 Play/Record/Menu, 不产生 MIDI
 */
static inline uint8_t fp_param_apply_key(uint8_t hid_code) {
  if (hid_code < HID_F1 || hid_code > HID_PAUSE) return 0;

  fp_group_t *g = &g_fp_groups[g_fp_group_cur];

  switch (hid_code) {
    case HID_F1:  // L95: Group Inc 1
      g_fp_group_cur = (uint8_t)((g_fp_group_cur + 1) % FP_GROUP_COUNT);
      fp_params_commit();
      return 1;

    case HID_F2:  // L96: Group Dec 1
      g_fp_group_cur = (uint8_t)((g_fp_group_cur + FP_GROUP_COUNT - 1) % FP_GROUP_COUNT);
      fp_params_commit();
      return 1;

    case HID_F3:  // L97: KeySignature Inc 1
      g->key_signature = (int8_t)fp_clamp_int((int)g->key_signature + 1, FP_SIG_MIN, FP_SIG_MAX);
      fp_params_commit();
      return 1;

    case HID_F4:  // L98: KeySignature Dec 1
      g->key_signature = (int8_t)fp_clamp_int((int)g->key_signature - 1, FP_SIG_MIN, FP_SIG_MAX);
      fp_params_commit();
      return 1;

    case HID_F5:  // L100: Octshift 0 Inc 1 (左手)
      g->octave[0] = (int8_t)fp_clamp_int((int)g->octave[0] + 1, FP_OCT_MIN, FP_OCT_MAX);
      fp_params_commit();
      return 1;

    case HID_F6:  // L101: Octshift 0 Dec 1 (左手)
      g->octave[0] = (int8_t)fp_clamp_int((int)g->octave[0] - 1, FP_OCT_MIN, FP_OCT_MAX);
      fp_params_commit();
      return 1;

    case HID_F7:  // L102: Octshift 1 Inc 1 (右手)
      g->octave[1] = (int8_t)fp_clamp_int((int)g->octave[1] + 1, FP_OCT_MIN, FP_OCT_MAX);
      fp_params_commit();
      return 1;

    case HID_F8:  // L103: Octshift 1 Dec 1 (右手)
      g->octave[1] = (int8_t)fp_clamp_int((int)g->octave[1] - 1, FP_OCT_MIN, FP_OCT_MAX);
      fp_params_commit();
      return 1;

    case HID_F9:  // L105: Velocity In_0 Inc 1
      g->velocity[0] = (uint8_t)fp_clamp_int((int)g->velocity[0] + 1, FP_VEL_MIN, FP_VEL_MAX);
      fp_params_commit();
      return 1;

    case HID_F10: // L106: Velocity In_0 Dec 1
      g->velocity[0] = (uint8_t)fp_clamp_int((int)g->velocity[0] - 1, FP_VEL_MIN, FP_VEL_MAX);
      fp_params_commit();
      return 1;

    case HID_F11: // L107: Velocity In_1 Inc 1
      g->velocity[1] = (uint8_t)fp_clamp_int((int)g->velocity[1] + 1, FP_VEL_MIN, FP_VEL_MAX);
      fp_params_commit();
      return 1;

    case HID_F12: // L108: Velocity In_1 Dec 1
      g->velocity[1] = (uint8_t)fp_clamp_int((int)g->velocity[1] - 1, FP_VEL_MIN, FP_VEL_MAX);
      fp_params_commit();
      return 1;

    case HID_PRINTSCREEN: // L110: Play
    case HID_SCROLLLOCK:  // L111: Record
    case HID_PAUSE:       // L112: Menu
      return 2;

    default:
      return 0;
  }
}

/* 把基音/基力度按当前曲调、八度、力度换算为实际 MIDI 值 */
static inline void fp_param_apply_note(uint8_t channel, uint8_t base_note,
                                       uint8_t *out_note, uint8_t *out_vel) {
  fp_param_snapshot_t s = fp_params_read();
  uint8_t idx = (channel <= FP_CH_RIGHT) ? channel : FP_CH_RIGHT;
  int n = (int)base_note + (int)fp_sig_semitones(s.key_signature) +
          (int)s.octave[idx] * 12;
  *out_note = (uint8_t)fp_clamp_int(n, 0, 127);
  *out_vel  = s.velocity[idx];
}

/* 格式化当前参数快照, 供 core0 串口打印 */
static inline void fp_param_format(char *buf, size_t cap) {
  fp_param_snapshot_t s = fp_params_read();
  snprintf(buf, cap,
           "PARAM: group=%u sig=%+d(tonic+%u) octL=%+d octR=%+d velL=%u velR=%u",
           (unsigned)s.group, (int)s.key_signature,
           (unsigned)fp_sig_semitones(s.key_signature),
           (int)s.octave[0], (int)s.octave[1],
           (unsigned)s.velocity[0], (unsigned)s.velocity[1]);
}

#endif /* FREEPIANO_PARAMS_H */
