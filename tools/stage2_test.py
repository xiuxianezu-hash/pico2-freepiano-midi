#!/usr/bin/env python3
"""
阶段 2 端到端验证: F1~F12 演奏参数命令 -> MIDI 音符变换 -> macOS CoreMIDI 收包。

用法:
  python3 pico2_freepiano_midi/tools/stage2_test.py

通过串口注入与真实键盘完全相同的 HID Boot 报告 (K/C 命令),
逐条核对固件参数快照与 Mac CoreMIDI 实际收到的 NoteOn 字节。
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

NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B']
midi_rx = []


def cfstr(s):
    return core_foundation.CFStringCreateWithCString(None, s.encode('utf-8'), 0x08000100)


def note_name(n):
    return '%s%d' % (NOTE_NAMES[n % 12], n // 12 - 1)


def decode_midi(data):
    if len(data) < 3:
        return 'raw'
    st, d1, d2 = data[0], data[1], data[2]
    kind, ch = st & 0xF0, (st & 0x0F) + 1
    if kind == 0x90 and d2 > 0:
        return 'NoteOn  ch=%d %s(%d) vel=%d' % (ch, note_name(d1), d1, d2)
    if kind == 0x80 or (kind == 0x90 and d2 == 0):
        return 'NoteOff ch=%d %s(%d)' % (ch, note_name(d1), d1)
    if kind == 0xB0:
        return 'CC      ch=%d ctrl=%d val=%d' % (ch, d1, d2)
    return 'raw'


@MIDIReadProc
def read_proc(pktlist_ptr, refcon, src_conn_refcon):
    num = c_uint32.from_address(pktlist_ptr).value
    p = pktlist_ptr + 4
    for _ in range(num):
        length = c_uint16.from_address(p + 8).value
        data = bytes((c_ubyte * length).from_address(p + 10)) if length else b''
        # macOS 驱动可能把多条 3 字节消息合进一个 MIDIPacket, 按 status 拆分
        i = 0
        while i + 2 < len(data):
            st = data[i]
            if (st & 0x80) == 0:
                i += 1
                continue
            kind = st & 0xF0
            need = 2 if kind in (0xC0, 0xD0) else 3
            if i + need > len(data):
                break
            midi_rx.append(data[i:i + need])
            i += need
        p += 10 + length


client = c_void_p()
n1 = cfstr('Pico2 Stage2 Verify')
assert core_midi.MIDIClientCreate(n1, None, None, ctypes.byref(client)) == 0
core_foundation.CFRelease(n1)
port = c_void_p()
n2 = cfstr('Pico2 Stage2 In')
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
    return out.decode('utf-8', 'replace').strip()


pump(0.6)
midi_rx.clear()      # 丢弃连接瞬间真实键盘的积压包
drain_serial()


# (串口命令, 期望收到的 NoteOn 字节列表或 None, 说明)
STEPS = [
    ('S',       None,           '初始参数'),
    ('C a t',   ['90 30 50'],   '基线: a -> C3(48) vel80'),
    ('K 3C t',  None,           'F3 KeySignature +1 (G调, +7半音)'),
    ('C a t',   ['90 37 50'],   '曲调+1: a -> G3(55)'),
    ('K 3E t',  None,           'F5 Octshift In_0 +1'),
    ('C a t',   ['90 43 50'],   '曲调+1 八度+1: a -> G4(67)'),
    ('K 42 t',  None,           'F9 Velocity In_0 +1 -> 81'),
    ('C a t',   ['90 43 51'],   '力度+1: vel=81'),
    ('K 3A t',  None,           'F1 Group +1 (切至 group 1 默认参数)'),
    ('C a t',   ['90 30 50'],   'group 1 独立参数: a -> C3 vel80'),
    ('K 3B t',  None,           'F2 Group -1 (回 group 0)'),
    ('C a t',   ['90 43 51'],   'group 0 参数恢复: G4 vel81'),
    ('K 40 t',  None,           'F7 Octshift In_1 +1'),
    ('K 44 t',  None,           'F11 Velocity In_1 +1 -> 101'),
    ('K 59 t',  ['91 4f 65'],   '右手 num1: 60+7+12=79(G5) vel101'),
    ('K 46 t',  None,           'PrintScreen Play (无 MIDI)'),
    ('K 47 t',  None,           'ScrollLock Record (无 MIDI)'),
    ('K 48 t',  None,           'Pause Menu (无 MIDI)'),
    ('K 3D t',  None,           'F4 KeySignature -1 -> 0'),
    ('K 3F t',  None,           'F6 Octshift In_0 -1 -> 0'),
    ('K 43 t',  None,           'F10 Velocity In_0 -1 -> 80'),
    ('K 41 t',  None,           'F8 Octshift In_1 -1 -> 0'),
    ('K 45 t',  None,           'F12 Velocity In_1 -1 -> 100'),
    ('C a t',   ['90 30 50'],   '全部复位: a -> C3 vel80'),
    ('K 59 t',  ['91 3c 64'],   '全部复位: num1 -> C4 vel100'),
]

passed = 0
failed = 0
for cmd, expect, desc in STEPS:
    start = len(midi_rx)
    ser.write((cmd + '\n').encode())
    ser.flush()
    pump(0.30)
    txt = drain_serial()
    notes = [pkt.hex(' ') for pkt in midi_rx[start:]
             if len(pkt) >= 3 and (pkt[0] & 0xF0) == 0x90 and pkt[2] > 0]
    ok = (notes == expect) if expect is not None else (len(notes) == 0)
    if ok:
        passed += 1
    else:
        failed += 1
    status = 'PASS' if ok else 'FAIL'
    print('[%s] %-10s %-42s' % (status, cmd, desc))
    for line in txt.splitlines():
        s = line.strip()
        if s.startswith(('FKEY ', 'PARAM: ', 'NoteOn ', 'STATUS: ')):
            print('       SER : %s' % s)
    for pkt in midi_rx[start:]:
        print('       MIDI: %-12s | %s' % (pkt.hex(' '), decode_midi(pkt)))
    if not ok:
        print('       EXPECT NoteOn: %s, GOT: %s' % (expect, notes))

print('\n=== RESULT: %d PASS, %d FAIL, %d MIDI packets total ==='
      % (passed, failed, len(midi_rx)))

ser.close()
core_midi.MIDIPortDispose(port)
core_midi.MIDIClientDispose(client)
core_foundation.CFRelease(mode)
