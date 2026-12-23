/*
 * t98_light.h
 *
 * 狼途 LANGTU T98 RGB 键盘「逐键灯光」驱动（PIO-USB Host 侧）
 *
 * 背景：T98 的灯光不走标准 HID，而是键盘里的厂商自定义接口（MI_00，UsagePage 0xFF02 / Usage 0x0002）。
 * 该接口收 65 字节 Output 报告，帧格式（与 PC 端抓到的完全一致）：
 *     [0]=ReportID(00) [1..4]=AA 55 CC 33 [5]=CMD [6..64]=payload(59B)
 * 命令：
 *     0x0E 握手        0x07 灯效参数 payload = 17 04 03 00 07（亮度5/速度4/自定义）
 *     0x0B 提交（切自定义逐键灯效）
 *     0xF6..0xFB 六包逐键色表，每包 54 字节 = 18 组 RGB
 * 槽位：包号 = key_index / 18，槽号 = key_index % 18，颜色从 payload 第 0 字节起。
 *
 * 发送通道（按 Windows 上的等价行为）：
 *   主通道 tuh_hid_send_report()  → 走中断 OUT 端点，与 PC 端 WriteFile 完全同一条路
 *   备份通道 tuh_hid_set_report() → 走控制传输 Set_Report（个别固件只认这个）
 *   注意：中断 OUT 缓冲受 CFG_TUH_HID_EPOUT_BUFSIZE 限制，默认 64，装不下 65 字节，
 *        编译时需要 -DCFG_TUH_HID_EPOUT_BUFSIZE=65（本仓库 build.ps1 已带）。
 *
 * 双核约定：
 *   core1：t98l_on_mount() / t98l_tick() / t98l_on_unmount()
 *   core0：t98l_set_key() / t98l_clear_all()（只改 RAM 表并置脏，不碰 USB）
 */

#ifndef T98_LIGHT_H
#define T98_LIGHT_H

#include <stdint.h>
#include <string.h>
#include <Arduino.h>

#define T98L_PACKETS     6
#define T98L_SLOTS       18
#define T98L_COL_BYTES   (T98L_SLOTS * 3)                     /* 54 */
#define T98L_TABLE_LEN   (T98L_PACKETS * T98L_COL_BYTES)      /* 324 */
#define T98L_FRAME_LEN   65
#define T98L_FLUSH_MS    20
#define T98L_MAX_KEYIDX  103

/* 色表：core0 写、core1 读，单字节写原子，无需额外同步 */
static uint8_t t98l_table[T98L_TABLE_LEN];

static volatile bool     t98l_mounted   = false;
static volatile uint8_t  t98l_dev       = 0;
static volatile uint8_t  t98l_itf       = 0xFF;
static volatile bool     t98l_enter_req = false;
static volatile bool     t98l_dirty     = false;
static volatile uint32_t t98l_last_flush = 0;
static volatile int8_t   t98l_route     = 0;    /* 0=未试 1=中断OUT 2=控制传输 3=都失败 */
static volatile uint8_t  t98l_variant   = 0;    /* 0=发 65 字节(含前导 ReportID) 1=发 64 字节(从 AA 起) */

static void t98l_pack(uint8_t *buf, uint8_t cmd, const uint8_t *payload, uint8_t plen) {
  memset(buf, 0, T98L_FRAME_LEN);
  buf[0] = 0x00;                                  /* ReportID 0 */
  buf[1] = 0xAA; buf[2] = 0x55; buf[3] = 0xCC; buf[4] = 0x33;
  buf[5] = cmd;
  if (payload && plen) {
    if (plen > 59) plen = 59;
    memcpy(buf + 6, payload, plen);
  }
}

/* 发一帧：先中断 OUT，失败再控制传输 */
static bool t98l_send(uint8_t cmd, const uint8_t *payload, uint8_t plen) {
  if (!t98l_mounted) return false;
  uint8_t buf[T98L_FRAME_LEN];
  t98l_pack(buf, cmd, payload, plen);

  /* variant 1：去掉前导 ReportID，直接从 AA 55 CC 33 开始，共 64 字节 */
  uint8_t *p = (t98l_variant == 1) ? (buf + 1) : buf;
  uint16_t len = (t98l_variant == 1) ? (uint16_t)(T98L_FRAME_LEN - 1) : (uint16_t)T98L_FRAME_LEN;

  if (tuh_hid_send_report(t98l_dev, t98l_itf, 0, p, len)) {
    t98l_route = 1;
    return true;
  }
  if (tuh_hid_set_report(t98l_dev, t98l_itf, 0, HID_REPORT_TYPE_OUTPUT, p, len)) {
    t98l_route = 2;
    return true;
  }
  t98l_route = 3;
  return false;
}

/* 握手 + 灯效参数 + 切自定义逐键 */
static void t98l_enter_mode(void) {
  uint8_t zero[59];
  memset(zero, 0, sizeof(zero));
  const uint8_t p07[5] = { 0x17, 0x04, 0x03, 0x00, 0x07 };
  t98l_send(0x0E, zero, 59);
  delay(15);
  t98l_send(0x07, p07, 5);
  delay(15);
  t98l_send(0x0B, zero, 59);
  delay(15);
}

/* 下发整张色表（6 包） */
static void t98l_flush(void) {
  for (uint8_t p = 0; p < T98L_PACKETS; p++) {
    t98l_send((uint8_t)(0xF6 + p), t98l_table + p * T98L_COL_BYTES, T98L_COL_BYTES);
    delay(4);
  }
  t98l_last_flush = millis();
  t98l_dirty = false;
}

/* ─────────── core1 调用 ─────────── */

static void t98l_on_mount(uint8_t dev_addr, uint8_t instance) {
  t98l_dev = dev_addr;
  t98l_itf = instance;
  t98l_mounted = true;
  t98l_enter_req = true;
  t98l_route = 0;
  memset(t98l_table, 0, sizeof(t98l_table));
}

static void t98l_on_unmount(void) {
  t98l_mounted = false;
  t98l_dev = 0;
  t98l_itf = 0xFF;
  t98l_dirty = false;
  t98l_route = 0;
  memset(t98l_table, 0, sizeof(t98l_table));
}

static void t98l_tick(void) {
  if (!t98l_mounted) return;
  if (t98l_enter_req) {
    t98l_enter_req = false;
    t98l_enter_mode();
    t98l_flush();
    return;
  }
  if (!t98l_dirty) return;
  if ((uint32_t)(millis() - t98l_last_flush) < T98L_FLUSH_MS) return;
  t98l_flush();
}

/* ─────────── core0 调用（只改 RAM） ─────────── */

static void t98l_set_key(uint8_t key_index, uint8_t r, uint8_t g, uint8_t b) {
  if (key_index < 1 || key_index > T98L_MAX_KEYIDX) return;
  uint8_t packet = (uint8_t)(key_index / T98L_SLOTS);
  uint8_t slot   = (uint8_t)(key_index % T98L_SLOTS);
  if (packet >= T98L_PACKETS) return;
  int o = packet * T98L_COL_BYTES + slot * 3;
  t98l_table[o] = r;
  t98l_table[o + 1] = g;
  t98l_table[o + 2] = b;
  t98l_dirty = true;
}

static void t98l_clear_all(void) {
  memset(t98l_table, 0, sizeof(t98l_table));
  t98l_dirty = true;
}

static inline bool t98l_ready(void) { return t98l_mounted; }

#endif /* T98_LIGHT_H */
