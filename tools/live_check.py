#!/usr/bin/env python3
"""Live listen: Pico 2 serial (HID keyboard reports) + macOS CoreMIDI input."""
import ctypes
import sys
import time
import serial

core_midi = ctypes.CDLL('/System/Library/Frameworks/CoreMIDI.framework/CoreMIDI')
core_foundation = ctypes.CDLL('/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation')
c_void_p, c_uint32, c_uint16, c_ubyte = ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint16, ctypes.c_ubyte
MIDIReadProc = ctypes.CFUNCTYPE(None, c_void_p, c_void_p, c_void_p)

core_midi.MIDIClientCreate.argtypes = [c_void_p, c_void_p, c_void_p, ctypes.POINTER(c_void_p)]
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
core_foundation.CFRelease.argtypes = [c_void_p]
core_foundation.CFStringGetCString.argtypes = [c_void_p, c_void_p, c_uint32, c_uint32]
core_foundation.CFStringGetCString.restype = c_ubyte
core_foundation.CFRunLoopRunInMode.argtypes = [c_void_p, ctypes.c_double, c_ubyte]
core_foundation.CFRunLoopRunInMode.restype = ctypes.c_int32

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

midi_rx = []
@MIDIReadProc
def read_proc(pktlist_ptr, refcon, src_conn_refcon):
    num = c_uint32.from_address(pktlist_ptr).value
    p = pktlist_ptr + 4
    for _ in range(num):
        length = c_uint16.from_address(p + 8).value
        data = bytes((c_ubyte * length).from_address(p + 10)) if length else b''
        midi_rx.append((time.time(), data.hex(' ')))
        p += 10 + length

client = c_void_p()
n1 = cfstr('Pico2 Live')
assert core_midi.MIDIClientCreate(n1, None, None, ctypes.byref(client)) == 0
core_foundation.CFRelease(n1)
n = core_midi.MIDIGetNumberOfSources()
print('CoreMIDI sources: %d' % n, flush=True)
for i in range(n):
    ep = core_midi.MIDIGetSource(i)
    print('  [%d] %s' % (i, prop_str(ep, 'name')), flush=True)
port = c_void_p()
n2 = cfstr('Pico2 Live In')
assert core_midi.MIDIInputPortCreate(client, n2, read_proc, None, ctypes.byref(port)) == 0
core_foundation.CFRelease(n2)
for i in range(n):
    core_midi.MIDIPortConnectSource(port, core_midi.MIDIGetSource(i), None)
mode = cfstr('kCFRunLoopDefaultMode')

ser = serial.Serial('/dev/cu.usbmodem21101', 115200, timeout=0.02)
ser.write(b'S\n')
ser.flush()
t0 = time.time()
DURATION = float(sys.argv[1]) if len(sys.argv) > 1 else 12.0
last_midi_idx = 0
lines = []
while time.time() - t0 < DURATION:
    core_foundation.CFRunLoopRunInMode(mode, 0.02, True)
    try:
        chunk = ser.read(4096)
    except Exception:
        chunk = b''
    if chunk:
        txt = chunk.decode('utf-8', 'replace')
        for line in txt.splitlines():
            if line.strip():
                lines.append(line.strip())
                print('[%5.2fs] SER: %s' % (time.time() - t0, line.strip()), flush=True)
    while last_midi_idx < len(midi_rx):
        ts, pkt = midi_rx[last_midi_idx]
        last_midi_idx += 1
        print('[%5.2fs] MIDI: %s' % (ts - t0, pkt), flush=True)

print('=== SUMMARY: %d serial lines, %d MIDI packets in %.0fs ===' % (len(lines), len(midi_rx), DURATION), flush=True)
ser.close()
core_midi.MIDIPortDispose(port)
core_midi.MIDIClientDispose(client)
core_foundation.CFRelease(mode)
