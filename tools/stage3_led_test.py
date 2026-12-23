#!/usr/bin/env python3
"""
阶段 3B 端到端验证: 键盘工作状况 / 输入输出反馈颜色状态机 + macOS CoreMIDI 收包。

用法:
  python3 pico2_freepiano_midi/tools/stage3_led_test.py

检查项:
  1. 键盘在线待机: KBD_ONLINE(cyan), GP25 灭
  2. 左手主键盘 CH1 按键: NOTE_LEFT(green), GP25 亮, 亮度随力度, Mac 收 NoteOn
  3. 右手小键盘 CH2 按键: NOTE_RIGHT(orange), GP25 亮, Mac 收 NoteOn
  4. ESC 延音关闭: SUSTAIN_OFF(yellow) + CC64/CC123
  5. F3 参数变更: PARAM_CHANGED(magenta) 后自动回青
  6. 串口 L 自检强制颜色
"""
import ctypes
import time
import serial

core_midi = ctypes.CDLL('/System/Library/Frameworks/CoreMIDI.framework/CoreMIDI')
core_foundation = ctypes.CDLL('/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation')

c_void_p, c_uint32, c_int32, c_uint16, c_ubyte = (
    ctypes.c_void_p, ctypes.c_uint32, ctypes.c_int32,
    ctypes.c_uint16, ctypes.c_ubyte
)
MIDIReadProc = ctypes.CFUNCTYPE(None, c_void_p, c_void_p, c_void_p)

core_midi.MIDIClientCreate.argtypes = [c_void_p, c_void_p, c_void_p, ctypes.POINTER(c_void_p)]
core_midi.MIDIClientCreate.restype = c_int32
core_midi.MIDIGetNumberOfSources.argtypes = []
core_midi.MIDIGetNumberOfSources.restype = c_uint32
core_midi.MIDIGetSource.argtypes = [c_uint32]
core_midi.MIDIGetSource.restype = c_void_p
core_midi.MIDIInputPortCreate.argtypes = [c_void_p, c_void_p, MIDIReadProc, c_void_p, ctypes.POINTER(c_void_p)]
core_midi.MIDIInputPortCreate.restype = c_int32
core_midi.MIDIPortConnectSource.argtypes = [c_void_p, c_void_p, c_void_p]
core_midi.MIDIPortConnectSource.restype = c_int32
core_midi.MIDIClientDispose.argtypes = [c_void_p]
core_midi.MIDIPortDispose.argtypes = [c_void_p]
core_foundation.CFStringCreateWithCString.argtypes = [c_void_p, ctypes.c_char_p, ctypes.c_uint32]
core_foundation.CFStringCreateWithCString.restype = c_void_p
core_foundation.CFRelease.argtypes = [c_void_p]
core_foundation.CFRunLoopRunInMode.argtypes = [c_void_p, ctypes.c_double, ctypes.c_ubyte]
core_foundation.CFRunLoopRunInMode.restype = c_int32

midi_rx = []


def cfstr(s):
    return core_foundation.CFStringCreateWithCString(None, s.encode('utf-8'), 0x08000100)


@MIDIReadProc
def read_proc(pktlist_ptr, refcon, src_conn_refcon):
    num = c_uint32.from_address(pktlist_ptr).value
    p = pktlist_ptr + 4
    for _ in range(num):
        length = c_uint16.from_address(p + 8).value
        data = bytes((c_ubyte * length).from_address(p + 10)) if length else b''
        i = 0
        while i + 2 < len(data):
            st = data[i]
            if (st & 0x80) == 0:
                i += 1
                continue
            need = 2 if (st & 0xF0) in (0xC0, 0xD0) else 3
            if i + need > len(data):
                break
            midi_rx.append(data[i:i + need])
            i += need
        p += 10 + length


client = c_void_p()
n1 = cfstr('Pico2 Stage3B Verify')
assert core_midi.MIDIClientCreate(n1, None, None, ctypes.byref(client)) == 0
core_foundation.CFRelease(n1)
port = c_void_p()
n2 = cfstr('Pico2 Stage3B In')
assert core_midi.MIDIInputPortCreate(client, n2, read_proc, None, ctypes.byref(port)) == 0
core_foundation.CFRelease(n2)
nsrc = core_midi.MIDIGetNumberOfSources()
for i in range(nsrc):
    core_midi.MIDIPortConnectSource(port, core_midi.MIDIGetSource(i), None)
mode = cfstr('kCFRunLoopDefaultMode')


def pump(seconds):
    end = time.time() + seconds
    while time.time() < end:
        core_foundation.CFRunLoopRunInMode(mode, 0.02, True)


ser = serial.Serial('/dev/cu.usbmodem21101', 115200, timeout=0.05)


def drain_serial():
    out = b''
    while True:
        try:
            chunk = ser.read(4096)
        except Exception:
            break
        if not chunk:
            break
        out += chunk
    return out.decode('utf-8', 'replace')


def send(cmd, wait=0.06):
    ser.write((cmd + '\n').encode())
    ser.flush()
    pump(wait)
    return drain_serial()


def status_line():
    txt = send('S', 0.07)
    lines = [l.strip() for l in txt.splitlines() if l.strip().startswith('LED:')]
    return lines[-1] if lines else '<no LED line>'


pump(0.8)
midi_rx.clear()
boot = drain_serial()
if 'WS2812(GP16/PIO1_SM0)=OK' in boot:
    print('BOOT  WS2812(GP16/PIO1_SM0)=OK (startup log captured)')

PASS = 0
FAIL = 0


def check(name, cond, detail=''):
    global PASS, FAIL
    if cond:
        PASS += 1
        print('PASS  %-46s %s' % (name, detail))
    else:
        FAIL += 1
        print('FAIL  %-46s %s' % (name, detail))


def hex_rx(tail=8):
    return ' '.join('%02X' % x for pkt in midi_rx[-tail:] for x in pkt)


s0 = status_line()
check('idle: KBD_ONLINE(cyan), kbd_led=OFF',
      'KBD_ONLINE(cyan)' in s0 and 'kbd_led=OFF' in s0, s0)
check('idle: pio=PIO1_SM0_OK', 'pio=PIO1_SM0_OK' in s0, s0)

# 左手主键盘 CH1: a -> C3 vel80, 绿色
send('C a d', 0.06)
s1 = status_line()
check('CH1 key down: NOTE_LEFT(green), kbd_led=ON',
      'NOTE_LEFT(green)' in s1 and 'kbd_led=ON(key_signal)' in s1 and 'vel=80' in s1, s1)
check('CH1 key down: Mac received 90 30 50', b'\x90\x30\x50' in midi_rx, hex_rx())
send('C a u', 0.26)
s2 = status_line()
check('CH1 key up: back to KBD_ONLINE, kbd_led=OFF',
      'KBD_ONLINE(cyan)' in s2 and 'kbd_led=OFF' in s2, s2)
check('CH1 key up: Mac received 80 30 00', b'\x80\x30\x00' in midi_rx, hex_rx())

# 右手小键盘 CH2: num1 -> C4 vel100, 橙色
send('K 59 d', 0.06)
s3 = status_line()
check('CH2 key down: NOTE_RIGHT(orange), kbd_led=ON',
      'NOTE_RIGHT(orange)' in s3 and 'kbd_led=ON(key_signal)' in s3 and 'vel=100' in s3, s3)
check('CH2 key down: Mac received 91 3c 64', b'\x91\x3c\x64' in midi_rx, hex_rx())
send('K 59 u', 0.26)
s4 = status_line()
check('CH2 key up: back to KBD_ONLINE, kbd_led=OFF',
      'KBD_ONLINE(cyan)' in s4 and 'kbd_led=OFF' in s4, s4)
check('CH2 key up: Mac received 81 3c 00', b'\x81\x3c\x00' in midi_rx, hex_rx())

# ESC 延音关闭: 黄色
send('K 29 d', 0.06)
s5 = status_line()
check('ESC down: SUSTAIN_OFF(yellow)',
      'SUSTAIN_OFF(yellow)' in s5, s5)
check('ESC down: Mac received b0 40 00 + b0 7b 00',
      b'\xb0\x40\x00' in midi_rx and b'\xb0\x7b\x00' in midi_rx, hex_rx())
send('K 29 u', 0.06)
s6 = status_line()
check('ESC up: back to KBD_ONLINE',
      'KBD_ONLINE(cyan)' in s6, s6)
check('ESC up: Mac received b0 40 7f', b'\xb0\x40\x7f' in midi_rx, hex_rx())

# F3 参数变更: 紫色 -> 回青
send('K 3C t', 0.06)
s7 = status_line()
check('F3 param: PARAM_CHANGED(magenta)', 'PARAM_CHANGED(magenta)' in s7, s7)
pump(0.32)
s8 = status_line()
check('F3 param hold expired: KBD_ONLINE(cyan)', 'KBD_ONLINE(cyan)' in s8, s8)
send('K 3D t', 0.30)  # F4 恢复默认曲调

# 串口自检强制颜色
send('L 6 1000', 0.06)
s9 = status_line()
check('L 6 force: SUSTAIN_OFF(yellow)', 'SUSTAIN_OFF(yellow)' in s9, s9)
pump(1.10)
s10 = status_line()
check('L 6 expired: KBD_ONLINE(cyan)', 'KBD_ONLINE(cyan)' in s10, s10)

print('--- Mac CoreMIDI packets: %d ---' % len(midi_rx))
for pkt in midi_rx:
    print('  %s' % ' '.join('%02X' % b for b in pkt))
print('RESULT: %d PASS / %d FAIL' % (PASS, FAIL))
