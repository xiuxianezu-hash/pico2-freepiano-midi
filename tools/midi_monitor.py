#!/usr/bin/env python3
"""
macOS CoreMIDI 设备发现 + 串口 HID 注入端到端 MIDI 验证工具。

用法:
  python3 pico2_freepiano_midi/tools/midi_monitor.py

功能:
  1) 枚举 macOS CoreMIDI 设备与输入端点 (含名称/厂商/型号/online 状态)
  2) 通过串口向 Pico 2 固件注入 HID Boot 键盘报告 (K/C/R 命令)
  3) 实时抓取 CoreMIDI 收到的原始 MIDI 字节并解析为 NoteOn/NoteOff/CC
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
core_midi.MIDIGetNumberOfDevices.argtypes = []
core_midi.MIDIGetNumberOfDevices.restype = c_uint32
core_midi.MIDIGetDevice.argtypes = [c_uint32]
core_midi.MIDIGetDevice.restype = c_void_p
core_midi.MIDIGetNumberOfSources.argtypes = []
core_midi.MIDIGetNumberOfSources.restype = c_uint32
core_midi.MIDIGetSource.argtypes = [c_uint32]
core_midi.MIDIGetSource.restype = c_void_p
core_midi.MIDIObjectGetStringProperty.argtypes = [c_void_p, c_void_p, ctypes.POINTER(c_void_p)]
core_midi.MIDIObjectGetStringProperty.restype = ctypes.c_int
core_midi.MIDIObjectGetIntegerProperty.argtypes = [c_void_p, c_void_p, ctypes.POINTER(c_uint32)]
core_midi.MIDIObjectGetIntegerProperty.restype = ctypes.c_int
core_midi.MIDIInputPortCreate.argtypes = [c_void_p, c_void_p, MIDIReadProc, c_void_p, ctypes.POINTER(c_void_p)]
core_midi.MIDIInputPortCreate.restype = ctypes.c_int
core_midi.MIDIPortConnectSource.argtypes = [c_void_p, c_void_p, c_void_p]
core_midi.MIDIPortConnectSource.restype = ctypes.c_int
core_midi.MIDIClientDispose.argtypes = [c_void_p]
core_midi.MIDIPortDispose.argtypes = [c_void_p]

core_foundation.CFStringCreateWithCString.argtypes = [c_void_p, ctypes.c_char_p, c_uint32]
core_foundation.CFStringCreateWithCString.restype = c_void_p
core_foundation.CFStringGetCString.argtypes = [c_void_p, c_void_p, c_uint32, c_uint32]
core_foundation.CFStringGetCString.restype = c_ubyte
core_foundation.CFRelease.argtypes = [c_void_p]
core_foundation.CFRunLoopRunInMode.argtypes = [c_void_p, ctypes.c_double, c_ubyte]
core_foundation.CFRunLoopRunInMode.restype = c_int32

NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B']


def cfstr(s):
    return core_foundation.CFStringCreateWithCString(None, s.encode('utf-8'), 0x08000100)


def prop_str(obj, key):
    k = cfstr(key)
    out = c_void_p()
    val = '<none>'
    if core_midi.MIDIObjectGetStringProperty(obj, k, ctypes.byref(out)) == 0 and out.value:
        buf = ctypes.create_string_buffer(512)
        core_foundation.CFStringGetCString(out, buf, 512, 0x08000100)
        val = buf.value.decode('utf-8', 'replace')
    core_foundation.CFRelease(k)
    if out.value:
        core_foundation.CFRelease(out)
    return val


def prop_int(obj, key):
    k = cfstr(key)
    out = c_uint32(0)
    core_midi.MIDIObjectGetIntegerProperty(obj, k, ctypes.byref(out))
    core_foundation.CFRelease(k)
    return out.value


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
        label = {64: 'Sustain', 123: 'AllNotesOff'}.get(d1, 'CC')
        return 'CC      ch=%d %s(%d)=%d' % (ch, label, d1, d2)
    return 'raw'


midi_rx = []


@MIDIReadProc
def read_proc(pktlist_ptr, refcon, src_conn_refcon):
    num = c_uint32.from_address(pktlist_ptr).value
    p = pktlist_ptr + 4
    for _ in range(num):
        length = c_uint16.from_address(p + 8).value
        data = bytes((c_ubyte * length).from_address(p + 10)) if length else b''
        midi_rx.append(data)
        p += 10 + length


client = c_void_p()
n1 = cfstr('Pico2 MIDI Verify')
assert core_midi.MIDIClientCreate(n1, None, None, ctypes.byref(client)) == 0
core_foundation.CFRelease(n1)

# 1) 枚举 CoreMIDI 设备
print('=== 1. macOS CoreMIDI Devices ===')
ndev = core_midi.MIDIGetNumberOfDevices()
print('MIDIGetNumberOfDevices: %d' % ndev)
for i in range(ndev):
    dev = core_midi.MIDIGetDevice(i)
    print('  Device[%d]: name=%s | manufacturer=%s | model=%s | offline=%d | uniqueID=%d'
          % (i, prop_str(dev, 'name'), prop_str(dev, 'manufacturer'),
             prop_str(dev, 'model'), prop_int(dev, 'offline'), prop_int(dev, 'uniqueID')))

print('=== 2. CoreMIDI Input Sources ===')
nsrc = core_midi.MIDIGetNumberOfSources()
print('MIDIGetNumberOfSources: %d' % nsrc)
for i in range(nsrc):
    ep = core_midi.MIDIGetSource(i)
    print('  Source[%d]: name=%s | manufacturer=%s | offline=%d | uniqueID=%d'
          % (i, prop_str(ep, 'name'), prop_str(ep, 'manufacturer'),
             prop_int(ep, 'offline'), prop_int(ep, 'uniqueID')))

port = c_void_p()
pname = cfstr('Pico2 Verify Input')
assert core_midi.MIDIInputPortCreate(client, pname, read_proc, None, ctypes.byref(port)) == 0
core_foundation.CFRelease(pname)
for i in range(nsrc):
    core_midi.MIDIPortConnectSource(port, core_midi.MIDIGetSource(i), None)

k_default_mode = cfstr('kCFRunLoopDefaultMode')


def pump(seconds):
    end = time.time() + seconds
    while time.time() < end:
        core_foundation.CFRunLoopRunInMode(k_default_mode, 0.05, True)


ser = serial.Serial('/dev/cu.usbmodem21101', 115200, timeout=0.05)
pump(0.4)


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


print('=== 3. Serial Injection -> CoreMIDI Reception ===')
print('SERIAL BOOT:', drain_serial() or '(no new output)')

# 覆盖: 左手自然音 / 左手低音 / 右手小键盘(ch2, vel100) / ESC 延音
cmds = ['S', 'C a t', 'K 1D t', 'C 1 t', 'K 59 t', 'K 29 t']
total = 0
for cmd in cmds:
    start = len(midi_rx)
    ser.write((cmd + '\n').encode())
    ser.flush()
    pump(0.30)
    txt = drain_serial()
    print('\nCMD: %s' % cmd)
    for line in txt.splitlines():
        if line.strip():
            print('  SER : %s' % line.strip())
    for pkt in midi_rx[start:]:
        print('  MIDI: %-12s | %s' % (pkt.hex(' '), decode_midi(pkt)))
    total += len(midi_rx) - start

pump(0.2)
print('\n=== RESULT: %d MIDI packets received by macOS CoreMIDI ===' % len(midi_rx))

ser.close()
core_midi.MIDIPortDispose(port)
core_midi.MIDIClientDispose(client)
core_foundation.CFRelease(k_default_mode)
