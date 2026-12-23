using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Windows.Forms;

namespace MidiFollow
{
    /// <summary>
    /// 跟弹灯提示主界面：
    ///   读 .mid → 按时间轴给 Pico 2 发「某个 key_index 亮什么颜色」→ Pico 转成 T98 的 6 包色表下发
    ///   同时在电脑上用 GS 波表合成器发声（只提示、不判定对错）
    /// </summary>
    public partial class MainForm : Form
    {
        // 颜色：即将要弹（暗蓝）/ 正在弹（亮绿）
        static readonly int ColorUpcoming = 0x104070;
        static readonly int ColorActive = 0x00FF66;

        readonly PicoLink _link = new PicoLink();
        readonly GsSynth _synth = new GsSynth();

        List<Smf.Note> _notes = new List<Smf.Note>();
        List<Smf.Note> _byStart = new List<Smf.Note>();
        List<Smf.Note> _byEnd = new List<Smf.Note>();
        int _iStart, _iEnd;
        double _totalMs;
        bool _playing;
        readonly Stopwatch _clock = new Stopwatch();

        readonly HashSet<int> _activeKeys = new HashSet<int>();
        readonly Dictionary<int, int> _litColors = new Dictionary<int, int>();

        public MainForm()
        {
            InitializeComponent();
        }

        // ───────── 生命周期 ─────────

        private void MainForm_Load(object sender, EventArgs e)
        {
            RefreshPorts();
            if (_synth.Open()) lblSynth.Text = "声音: " + _synth.DeviceName + "（电脑端发声）";
            else lblSynth.Text = "声音: 打开 MIDI 合成器失败（没有 Wavetable 设备时可忽略，灯照常亮）";
        }

        private void MainForm_FormClosing(object sender, FormClosingEventArgs e)
        {
            StopPlayback();
            _link.Dispose();
            _synth.Dispose();
        }

        // ───────── 串口 ─────────

        private void RefreshPorts()
        {
            var ports = _link.ListPorts();
            cmbPort.Items.Clear();
            foreach (var p in ports) cmbPort.Items.Add(p);
            if (cmbPort.Items.Count > 0) cmbPort.SelectedIndex = 0;
            lblLink.Text = ports.Length == 0 ? "没找到串口：先给 Pico 插上 USB，再点刷新" : "选择串口后点连接";
        }

        private void btnRefresh_Click(object sender, EventArgs e) => RefreshPorts();

        private void btnConnect_Click(object sender, EventArgs e)
        {
            if (_link.IsOpen)
            {
                _link.ClearAll();
                _link.Close();
                btnConnect.Text = "连接";
                lblLink.Text = "已断开";
                return;
            }
            if (cmbPort.SelectedItem == null) { lblLink.Text = "先选一个串口"; return; }
            string port = cmbPort.SelectedItem.ToString();
            if (!_link.Open(port)) { lblLink.Text = $"打开 {port} 失败（被别的程序占用？）"; return; }
            btnConnect.Text = "断开";
            lblLink.Text = $"已连接 {port}。{_link.ReadStatus()}".Replace("\r", "");
            _link.ClearAll();
        }

        private void btnTest_Click(object sender, EventArgs e)
        {
            if (!_link.IsOpen) { lblLink.Text = "先连接串口"; return; }
            _link.SetKey(62, 0xFF0000);       // F = key_index 62
            lblLink.Text = "F 键点红灯，3 秒后自动熄灭";
            tmrTest.Stop();
            tmrTest.Start();
        }

        private void tmrTest_Tick(object sender, EventArgs e)
        {
            tmrTest.Stop();
            _link.SetKey(62, 0x000000);
        }

        // ───────── 打开 MIDI ─────────

        private void btnOpen_Click(object sender, EventArgs e)
        {
            using var dlg = new OpenFileDialog
            {
                Filter = "MIDI 文件 (*.mid;*.midi)|*.mid;*.midi|所有文件 (*.*)|*.*",
                Title = "选择要跟弹的 MIDI 文件"
            };
            if (dlg.ShowDialog(this) != DialogResult.OK) return;

            try
            {
                _notes = Smf.Load(dlg.FileName);
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, "读 MIDI 失败：" + ex.Message, "出错", MessageBoxButtons.OK, MessageBoxIcon.Error);
                return;
            }

            StopPlayback();
            _byStart = new List<Smf.Note>(_notes);
            _byEnd = new List<Smf.Note>(_notes);
            _byEnd.Sort((a, b) => a.EndMs.CompareTo(b.EndMs));
            _iStart = _iEnd = 0;
            _totalMs = _notes.Count > 0 ? _notes[_notes.Count - 1].EndMs : 0;

            lblFile.Text = System.IO.Path.GetFileName(dlg.FileName) + $"（{_notes.Count} 个音符）";
            FillList();
            UpdateTimeLabel(0);
            lblTip.Text = MapTip();
        }

        string MapTip()
        {
            int mapped = 0, unmapped = 0;
            foreach (var n in _notes) { if (n.KeyIndex > 0) mapped++; else unmapped++; }
            return $"共 {_notes.Count} 个音符：能点亮 {mapped} 个，超出键盘范围/黑键 {unmapped} 个（这些只出声不点灯）。";
        }

        void FillList()
        {
            lvNotes.BeginUpdate();
            lvNotes.Items.Clear();
            foreach (var n in _notes)
            {
                var it = new ListViewItem(TimeText(n.StartMs));
                it.SubItems.Add(NoteName(n.Number));
                it.SubItems.Add(n.KeyIndex > 0 ? $"' {NoteKeyMap.KeyNameByIndex[n.KeyIndex]}'".Replace("' ", "'" ) : "(无对应键)");
                it.SubItems.Add(n.KeyIndex.ToString());
                it.Tag = n;
                lvNotes.Items.Add(it);
            }
            lvNotes.EndUpdate();
        }

        // ───────── 播放 ─────────

        private void btnPlay_Click(object sender, EventArgs e)
        {
            if (_notes.Count == 0) { lblTip.Text = "先打开一个 MIDI 文件"; return; }
            if (_playing) { PauseOrResume(false); return; }

            if (!_link.IsOpen) lblTip.Text = "提示：串口没连，只有声音，键盘不会亮。";
            _synth.Open();
            _playing = true;
            btnPlay.Text = "⏸ 暂停";
            _clock.Restart();
            tmrTick.Start();
        }

        private void PauseOrResume(bool resume)
        {
            if (resume) { _clock.Start(); tmrTick.Start(); btnPlay.Text = "⏸ 暂停"; _playing = true; }
            else { _clock.Stop(); tmrTick.Stop(); btnPlay.Text = "▶ 播放"; _playing = false; }
        }

        private void btnStop_Click(object sender, EventArgs e)
        {
            StopPlayback();
            UpdateTimeLabel(0);
        }

        void StopPlayback()
        {
            _playing = false;
            tmrTick.Stop();
            _clock.Reset();
            btnPlay.Text = "▶ 播放";
            _iStart = _iEnd = 0;
            _activeKeys.Clear();
            _synth.AllNotesOff();
            _link.ClearAll();
            _litColors.Clear();
            prgPlay.Value = 0;
        }

        private void tmrTick_Tick(object sender, EventArgs e)
        {
            if (!_playing) return;
            double t = _clock.Elapsed.TotalMilliseconds;
            double lookahead = (double)numLookahead.Value * 1000.0;

            // 1) 该发的音：NoteOn
            while (_iStart < _byStart.Count && _byStart[_iStart].StartMs <= t)
            {
                var n = _byStart[_iStart++];
                _synth.NoteOn(n.Number, Math.Max(1, n.Velocity));
                if (n.KeyIndex > 0) _activeKeys.Add(n.KeyIndex);
            }
            // 2) 该收的音：NoteOff
            while (_iEnd < _byEnd.Count && _byEnd[_iEnd].EndMs <= t)
            {
                var n = _byEnd[_iEnd++];
                _synth.NoteOff(n.Number);
                if (n.KeyIndex > 0) _activeKeys.Remove(n.KeyIndex);
            }

            // 3) 点亮：正在弹的 + 提前窗口内即将弹的
            var want = new Dictionary<int, int>();
            foreach (var k in _activeKeys) want[k] = ColorActive;
            for (int i = _iStart; i < _byStart.Count; i++)
            {
                var n = _byStart[i];
                if (n.StartMs > t + lookahead) break;
                if (n.KeyIndex == 0) continue;
                if (!want.ContainsKey(n.KeyIndex)) want[n.KeyIndex] = ColorUpcoming;
            }

            // 4) 只发有变化的键
            foreach (var kv in want)
                if (!_litColors.TryGetValue(kv.Key, out int old) || old != kv.Value)
                {
                    _link.SetKey(kv.Key, kv.Value);
                    _litColors[kv.Key] = kv.Value;
                }
            var stale = new List<int>();
            foreach (var kv in _litColors) if (!want.ContainsKey(kv.Key)) stale.Add(kv.Key);
            foreach (var k in stale)
            {
                _link.SetKey(k, 0x000000);
                _litColors.Remove(k);
            }

            UpdateTimeLabel(t);

            if (t >= _totalMs + 500) StopPlayback();
        }

        void UpdateTimeLabel(double ms)
        {
            lblTime.Text = $"{TimeText(ms)} / {TimeText(_totalMs)}";
            if (_totalMs > 0)
                prgPlay.Value = Math.Min(1000, (int)(ms / _totalMs * 1000));
        }

        // ───────── 小工具 ─────────

        static string TimeText(double ms)
        {
            if (ms < 0) ms = 0;
            var ts = TimeSpan.FromMilliseconds(ms);
            return $"{(int)ts.TotalMinutes}:{ts.Seconds:00}.{ts.Milliseconds / 10}";
        }

        static readonly string[] PitchNames = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

        static string NoteName(int note)
        {
            if (note < 0 || note > 127) return "?";
            int octave = note / 12 - 1;
            return PitchNames[note % 12] + octave;
        }
    }
}
