using System;
using System.Windows.Forms;

namespace MidiFollow
{
    internal static class Program
    {
        [STAThread]
        static void Main(string[] args)
        {
            // 命令行自检：T98MidiFollow.exe --dump song.mid  → 只打印解析结果，不开界面
            if (args.Length >= 2 && args[0] == "--dump")
            {
                var notes = Smf.Load(args[1]);
                Console.WriteLine($"notes={notes.Count}  total={notes[notes.Count - 1].EndMs:F0}ms");
                for (int i = 0; i < notes.Count && i < 20; i++)
                {
                    var n = notes[i];
                    Console.WriteLine($"  {n.StartMs,8:F0}ms  note {n.Number,3}  key_index {n.KeyIndex,3}  '{NoteKeyMap.KeyNameByIndex[n.KeyIndex]}'");
                }
                return;
            }

            ApplicationConfiguration.Initialize();
            Application.Run(new MainForm());
        }
    }
}
