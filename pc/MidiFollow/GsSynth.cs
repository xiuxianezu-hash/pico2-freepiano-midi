using System;
using System.Runtime.InteropServices;
using System.Text;

namespace MidiFollow
{
    /// <summary>
    /// 用 Windows 自带 MIDI 合成器发声（Microsoft GS Wavetable Synth），
    /// 音色接近钢琴，不引入任何第三方音频库。
    /// </summary>
    public sealed class GsSynth : IDisposable
    {
        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct MIDIOUTCAPS
        {
            public ushort wMid, wPid;
            public uint vDriverVersion;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string szPname;
            public ushort wTechnology, wVoices, wNotes, wChannelMask;
            public uint dwSupport;
        }

        [DllImport("winmm.dll")] static extern uint midiOutGetNumDevs();
        [DllImport("winmm.dll", CharSet = CharSet.Unicode)]
        static extern uint midiOutGetDevCaps(IntPtr id, out MIDIOUTCAPS caps, uint size);
        [DllImport("winmm.dll")] static extern uint midiOutOpen(out IntPtr h, uint deviceId, IntPtr cb, IntPtr inst, uint flags);
        [DllImport("winmm.dll")] static extern uint midiOutClose(IntPtr h);
        [DllImport("winmm.dll")] static extern uint midiOutReset(IntPtr h);
        [DllImport("winmm.dll")] static extern uint midiOutShortMsg(IntPtr h, uint msg);

        IntPtr _h;
        public string DeviceName { get; private set; } = "(未连接)";
        public bool IsOpen => _h != IntPtr.Zero;

        /// <summary>选一个合成器设备打开：优先名字里带 GS Wavetable / 钢琴 的，其次 0 号，最后 MIDI Mapper(-1)。</summary>
        public bool Open()
        {
            if (IsOpen) return true;

            uint n = midiOutGetNumDevs();
            int pick = -1;
            string pickName = null;
            for (uint i = 0; i < n; i++)
            {
                if (midiOutGetDevCaps((IntPtr)i, out var caps, (uint)Marshal.SizeOf<MIDIOUTCAPS>()) != 0) continue;
                string name = caps.szPname ?? "";
                if (pick < 0) { pick = (int)i; pickName = name; }
                if (name.Contains("GS Wavetable") || name.Contains("Wavetable") || name.Contains("Synth"))
                {
                    pick = (int)i; pickName = name;
                    break;
                }
            }

            uint id = pick >= 0 ? (uint)pick : unchecked((uint)-1);
            uint r = midiOutOpen(out _h, id, IntPtr.Zero, IntPtr.Zero, 0);
            if (r != 0)
            {
                r = midiOutOpen(out _h, unchecked((uint)-1), IntPtr.Zero, IntPtr.Zero, 0);
                if (r != 0) { _h = IntPtr.Zero; DeviceName = "(打开失败)"; return false; }
                pickName = "MIDI Mapper";
            }
            DeviceName = pickName ?? "MIDI Out";
            return true;
        }

        public void NoteOn(int note, int velocity, int channel = 0)
        {
            if (!IsOpen) return;
            uint msg = 0x90u | (uint)(channel & 0x0F) | ((uint)(note & 0x7F) << 8) | ((uint)(velocity & 0x7F) << 16);
            midiOutShortMsg(_h, msg);
        }

        public void NoteOff(int note, int channel = 0)
        {
            if (!IsOpen) return;
            uint msg = 0x80u | (uint)(channel & 0x0F) | ((uint)(note & 0x7F) << 8);
            midiOutShortMsg(_h, msg);
        }

        public void AllNotesOff()
        {
            if (!IsOpen) return;
            midiOutReset(_h);
        }

        public void Dispose()
        {
            if (!IsOpen) return;
            try { midiOutReset(_h); midiOutClose(_h); } catch { }
            _h = IntPtr.Zero;
        }
    }
}
