using System;
using System.IO;
using System.Collections.Generic;

namespace MidiFollow
{
    /// <summary>标准 MIDI 文件（SMF）解析：只取音符与时间，够跟弹用。</summary>
    public static class Smf
    {
        public sealed class Note
        {
            public int Number;      // MIDI 音高
            public int Velocity;
            public double StartMs;
            public double EndMs;
            public byte KeyIndex;   // -> T98 key_index，0 表示这个音没有对应键

            public double DurMs => EndMs - StartMs;
        }

        sealed class RawEvent
        {
            public long Tick;
            public byte Status;
            public byte D1, D2;
        }

        public static List<Note> Load(string path)
        {
            var bytes = File.ReadAllBytes(path);
            int pos = 0;
            if (ReadTag(bytes, ref pos) != "MThd") throw new InvalidDataException("不是 MIDI 文件（缺 MThd）");
            int hdrLen = ReadBE32(bytes, pos); pos += 4;
            pos += 2;                               // format
            int ntrks = ReadBE16(bytes, pos); pos += 2;
            int division = ReadBE16(bytes, pos); pos += 2;
            pos = 4 + 4 + hdrLen;                   // 跳到第一个 track

            var tracks = new List<List<RawEvent>>();
            var tempos = new List<(long tick, int us)>();   // (tick, 微秒每四分音符)

            for (int t = 0; t < ntrks && pos + 8 <= bytes.Length; t++)
            {
                string tag = ReadTag(bytes, ref pos);
                int len = ReadBE32(bytes, pos); pos += 4;
                int end = pos + len;
                if (tag != "MTrk") { pos = end; continue; }

                var evs = new List<RawEvent>();
                long tick = 0;
                byte running = 0;
                while (pos < end)
                {
                    // delta time（变长）
                    long delta = 0;
                    while (pos < end)
                    {
                        byte b = bytes[pos++];
                        delta = (delta << 7) | (b & 0x7F);
                        if ((b & 0x80) == 0) break;
                    }
                    tick += delta;

                    byte status = bytes[pos];
                    if (status == 0xFF)                     // meta
                    {
                        pos++;
                        byte type = bytes[pos++];
                        int mlen = 0;
                        while (pos < end)
                        {
                            byte b = bytes[pos++];
                            mlen = (mlen << 7) | (b & 0x7F);
                            if ((b & 0x80) == 0) break;
                        }
                        if (type == 0x51 && mlen == 3)
                        {
                            int us = (bytes[pos] << 16) | (bytes[pos + 1] << 8) | bytes[pos + 2];
                            tempos.Add((tick, us));
                        }
                        pos += mlen;
                        continue;
                    }
                    if (status == 0xF0 || status == 0xF7)   // sysex
                    {
                        pos++;
                        int slen = 0;
                        while (pos < end)
                        {
                            byte b = bytes[pos++];
                            slen = (slen << 7) | (b & 0x7F);
                            if ((b & 0x80) == 0) break;
                        }
                        pos += slen;
                        continue;
                    }
                    if (status >= 0x80) { running = status; pos++; }
                    else status = running;                  // running status

                    if (status == 0) break;

                    byte hi = (byte)(status & 0xF0);
                    int need = (hi == 0xC0 || hi == 0xD0) ? 1 : 2;
                    byte d1 = need >= 1 ? bytes[pos++] : (byte)0;
                    byte d2 = need >= 2 ? bytes[pos++] : (byte)0;
                    evs.Add(new RawEvent { Tick = tick, Status = status, D1 = d1, D2 = d2 });
                }
                tracks.Add(evs);
                pos = end;
            }

            // tick -> 毫秒（按 tempo 分段；文件里没有 tempo 就用 500ms/四分音符 = 120BPM）
            tempos.Sort((a, b) => a.tick.CompareTo(b.tick));
            if (tempos.Count == 0) tempos.Add((0, 500000));
            double ticksPerQ = (division & 0x8000) != 0 ? 0 : (division <= 0 ? 480 : division);  // SMPTE 先不支持

            double TickToMs(long tick)
            {
                double ms = 0;
                long prevTick = 0;
                int us = 500000;
                foreach (var tp in tempos)
                {
                    if (tp.tick >= tick) break;
                    ms += (tp.tick - prevTick) * us / 1000.0 / ticksPerQ;
                    prevTick = tp.tick;
                    us = tp.us;
                }
                ms += (tick - prevTick) * us / 1000.0 / ticksPerQ;
                return ms;
            }

            // 配对 note on/off（同 channel+note 用 FIFO，兼容重叠）
            var notes = new List<Note>();
            var open = new Dictionary<int, Queue<(long tick, int vel)>>();
            foreach (var evs in tracks)
            {
                foreach (var e in evs)
                {
                    byte hi = (byte)(e.Status & 0xF0);
                    int ch = e.Status & 0x0F;
                    if (hi == 0x90 && e.D2 > 0)
                    {
                        int key = ch * 128 + e.D1;
                        if (!open.TryGetValue(key, out var q)) open[key] = q = new Queue<(long, int)>();
                        q.Enqueue((e.Tick, e.D2));
                    }
                    else if (hi == 0x80 || (hi == 0x90 && e.D2 == 0))
                    {
                        int key = ch * 128 + e.D1;
                        if (open.TryGetValue(key, out var q) && q.Count > 0)
                        {
                            var (st, vel) = q.Dequeue();
                            double s = TickToMs(st), en = TickToMs(e.Tick);
                            if (en <= s) en = s + 30;
                            notes.Add(new Note
                            {
                                Number = e.D1,
                                Velocity = vel,
                                StartMs = s,
                                EndMs = en,
                                KeyIndex = (byte)(e.D1 < 128 ? NoteKeyMap.ToKeyIndex[e.D1] : 0)
                            });
                        }
                    }
                }
            }

            // 没有闭合的音（文件截断/多轨分离）：给个短尾巴，别丢
            foreach (var kv in open)
            {
                var q = kv.Value;
                int num = kv.Key % 128;
                while (q.Count > 0)
                {
                    var (st, vel) = q.Dequeue();
                    double s = TickToMs(st);
                    notes.Add(new Note
                    {
                        Number = num, Velocity = vel, StartMs = s, EndMs = s + 200,
                        KeyIndex = (byte)(num < 128 ? NoteKeyMap.ToKeyIndex[num] : 0)
                    });
                }
            }

            notes.Sort((a, b) => a.StartMs.CompareTo(b.StartMs));
            return notes;
        }

        static string ReadTag(byte[] b, ref int p)
        {
            if (p + 4 > b.Length) { p = b.Length; return ""; }
            string s = System.Text.Encoding.ASCII.GetString(b, p, 4);
            p += 4;
            return s;
        }

        static int ReadBE32(byte[] b, int p) =>
            (b[p] << 24) | (b[p + 1] << 16) | (b[p + 2] << 8) | b[p + 3];

        static int ReadBE16(byte[] b, int p) => (b[p] << 8) | b[p + 1];
    }
}
