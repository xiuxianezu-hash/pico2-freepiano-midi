namespace MidiFollow
{
    partial class MainForm
    {
        /// <summary>Required designer variable.</summary>
        private System.ComponentModel.IContainer components = null;

        /// <summary>Clean up any resources being used.</summary>
        protected override void Dispose(bool disposing)
        {
            if (disposing && (components != null)) components.Dispose();
            base.Dispose(disposing);
        }

        #region Windows Form Designer generated code

        private void InitializeComponent()
        {
            this.components = new System.ComponentModel.Container();
            this.btnOpen = new System.Windows.Forms.Button();
            this.lblFile = new System.Windows.Forms.Label();
            this.btnPlay = new System.Windows.Forms.Button();
            this.btnStop = new System.Windows.Forms.Button();
            this.lblTime = new System.Windows.Forms.Label();
            this.prgPlay = new System.Windows.Forms.ProgressBar();
            this.grpLink = new System.Windows.Forms.GroupBox();
            this.lblPort = new System.Windows.Forms.Label();
            this.cmbPort = new System.Windows.Forms.ComboBox();
            this.btnRefresh = new System.Windows.Forms.Button();
            this.btnConnect = new System.Windows.Forms.Button();
            this.btnTest = new System.Windows.Forms.Button();
            this.lblLink = new System.Windows.Forms.Label();
            this.grpPlay = new System.Windows.Forms.GroupBox();
            this.lblLookahead = new System.Windows.Forms.Label();
            this.numLookahead = new System.Windows.Forms.NumericUpDown();
            this.lblSynth = new System.Windows.Forms.Label();
            this.lvNotes = new System.Windows.Forms.ListView();
            this.colTime = new System.Windows.Forms.ColumnHeader();
            this.colNote = new System.Windows.Forms.ColumnHeader();
            this.colKey = new System.Windows.Forms.ColumnHeader();
            this.colState = new System.Windows.Forms.ColumnHeader();
            this.lblTip = new System.Windows.Forms.Label();
            this.tmrTick = new System.Windows.Forms.Timer(this.components);
            this.tmrTest = new System.Windows.Forms.Timer(this.components);
            this.grpLink.SuspendLayout();
            this.grpPlay.SuspendLayout();
            ((System.ComponentModel.ISupportInitialize)(this.numLookahead)).BeginInit();
            this.SuspendLayout();
            //
            // btnOpen
            //
            this.btnOpen.Location = new System.Drawing.Point(24, 16);
            this.btnOpen.Name = "btnOpen";
            this.btnOpen.Size = new System.Drawing.Size(112, 34);
            this.btnOpen.TabIndex = 0;
            this.btnOpen.Text = "打开 MIDI…";
            this.btnOpen.UseVisualStyleBackColor = true;
            this.btnOpen.Click += new System.EventHandler(this.btnOpen_Click);
            //
            // lblFile
            //
            this.lblFile.AutoEllipsis = true;
            this.lblFile.Location = new System.Drawing.Point(146, 24);
            this.lblFile.Name = "lblFile";
            this.lblFile.Size = new System.Drawing.Size(380, 20);
            this.lblFile.TabIndex = 1;
            this.lblFile.Text = "(未打开文件)";
            //
            // btnPlay
            //
            this.btnPlay.Location = new System.Drawing.Point(540, 14);
            this.btnPlay.Name = "btnPlay";
            this.btnPlay.Size = new System.Drawing.Size(96, 36);
            this.btnPlay.TabIndex = 2;
            this.btnPlay.Text = "▶ 播放";
            this.btnPlay.UseVisualStyleBackColor = true;
            this.btnPlay.Click += new System.EventHandler(this.btnPlay_Click);
            //
            // btnStop
            //
            this.btnStop.Location = new System.Drawing.Point(644, 14);
            this.btnStop.Name = "btnStop";
            this.btnStop.Size = new System.Drawing.Size(96, 36);
            this.btnStop.TabIndex = 3;
            this.btnStop.Text = "■ 停止";
            this.btnStop.UseVisualStyleBackColor = true;
            this.btnStop.Click += new System.EventHandler(this.btnStop_Click);
            //
            // lblTime
            //
            this.lblTime.Location = new System.Drawing.Point(752, 22);
            this.lblTime.Name = "lblTime";
            this.lblTime.Size = new System.Drawing.Size(200, 20);
            this.lblTime.TabIndex = 4;
            this.lblTime.Text = "0:00 / 0:00";
            //
            // prgPlay
            //
            this.prgPlay.Location = new System.Drawing.Point(24, 56);
            this.prgPlay.Maximum = 1000;
            this.prgPlay.Name = "prgPlay";
            this.prgPlay.Size = new System.Drawing.Size(930, 14);
            this.prgPlay.TabIndex = 5;
            //
            // grpLink
            //
            this.grpLink.Controls.Add(this.lblPort);
            this.grpLink.Controls.Add(this.cmbPort);
            this.grpLink.Controls.Add(this.btnRefresh);
            this.grpLink.Controls.Add(this.btnConnect);
            this.grpLink.Controls.Add(this.btnTest);
            this.grpLink.Controls.Add(this.lblLink);
            this.grpLink.Location = new System.Drawing.Point(24, 82);
            this.grpLink.Name = "grpLink";
            this.grpLink.Size = new System.Drawing.Size(470, 120);
            this.grpLink.TabIndex = 6;
            this.grpLink.TabStop = false;
            this.grpLink.Text = "Pico 2 连接（USB 串口）";
            //
            // lblPort
            //
            this.lblPort.Location = new System.Drawing.Point(12, 28);
            this.lblPort.Name = "lblPort";
            this.lblPort.Size = new System.Drawing.Size(44, 20);
            this.lblPort.TabIndex = 0;
            this.lblPort.Text = "串口";
            //
            // cmbPort
            //
            this.cmbPort.DropDownStyle = System.Windows.Forms.ComboBoxStyle.DropDownList;
            this.cmbPort.Location = new System.Drawing.Point(58, 24);
            this.cmbPort.Name = "cmbPort";
            this.cmbPort.Size = new System.Drawing.Size(120, 25);
            this.cmbPort.TabIndex = 1;
            //
            // btnRefresh
            //
            this.btnRefresh.Location = new System.Drawing.Point(184, 23);
            this.btnRefresh.Name = "btnRefresh";
            this.btnRefresh.Size = new System.Drawing.Size(56, 28);
            this.btnRefresh.TabIndex = 2;
            this.btnRefresh.Text = "刷新";
            this.btnRefresh.UseVisualStyleBackColor = true;
            this.btnRefresh.Click += new System.EventHandler(this.btnRefresh_Click);
            //
            // btnConnect
            //
            this.btnConnect.Location = new System.Drawing.Point(246, 23);
            this.btnConnect.Name = "btnConnect";
            this.btnConnect.Size = new System.Drawing.Size(80, 28);
            this.btnConnect.TabIndex = 3;
            this.btnConnect.Text = "连接";
            this.btnConnect.UseVisualStyleBackColor = true;
            this.btnConnect.Click += new System.EventHandler(this.btnConnect_Click);
            //
            // btnTest
            //
            this.btnTest.Location = new System.Drawing.Point(332, 23);
            this.btnTest.Name = "btnTest";
            this.btnTest.Size = new System.Drawing.Size(90, 28);
            this.btnTest.TabIndex = 4;
            this.btnTest.Text = "测试 F 键";
            this.btnTest.UseVisualStyleBackColor = true;
            this.btnTest.Click += new System.EventHandler(this.btnTest_Click);
            //
            // lblLink
            //
            this.lblLink.Location = new System.Drawing.Point(12, 58);
            this.lblLink.Name = "lblLink";
            this.lblLink.Size = new System.Drawing.Size(444, 52);
            this.lblLink.TabIndex = 5;
            this.lblLink.Text = "未连接";
            //
            // grpPlay
            //
            this.grpPlay.Controls.Add(this.lblLookahead);
            this.grpPlay.Controls.Add(this.numLookahead);
            this.grpPlay.Controls.Add(this.lblSynth);
            this.grpPlay.Location = new System.Drawing.Point(510, 82);
            this.grpPlay.Name = "grpPlay";
            this.grpPlay.Size = new System.Drawing.Size(444, 120);
            this.grpPlay.TabIndex = 7;
            this.grpPlay.TabStop = false;
            this.grpPlay.Text = "跟弹参数";
            //
            // lblLookahead
            //
            this.lblLookahead.Location = new System.Drawing.Point(12, 28);
            this.lblLookahead.Name = "lblLookahead";
            this.lblLookahead.Size = new System.Drawing.Size(104, 20);
            this.lblLookahead.TabIndex = 0;
            this.lblLookahead.Text = "提前提示(秒)";
            //
            // numLookahead
            //
            this.numLookahead.DecimalPlaces = 1;
            this.numLookahead.Increment = new decimal(new int[] { 1, 0, 0, 65536 });
            this.numLookahead.Location = new System.Drawing.Point(122, 24);
            this.numLookahead.Maximum = new decimal(new int[] { 30, 0, 0, 65536 });
            this.numLookahead.Name = "numLookahead";
            this.numLookahead.Size = new System.Drawing.Size(70, 25);
            this.numLookahead.TabIndex = 1;
            this.numLookahead.Value = new decimal(new int[] { 10, 0, 0, 65536 });
            //
            // lblSynth
            //
            this.lblSynth.Location = new System.Drawing.Point(12, 58);
            this.lblSynth.Name = "lblSynth";
            this.lblSynth.Size = new System.Drawing.Size(420, 52);
            this.lblSynth.TabIndex = 2;
            this.lblSynth.Text = "声音: 未初始化";
            //
            // lvNotes
            //
            this.lvNotes.Columns.AddRange(new System.Windows.Forms.ColumnHeader[] {
            this.colTime, this.colNote, this.colKey, this.colState});
            this.lvNotes.FullRowSelect = true;
            this.lvNotes.GridLines = true;
            this.lvNotes.Location = new System.Drawing.Point(24, 214);
            this.lvNotes.Name = "lvNotes";
            this.lvNotes.Size = new System.Drawing.Size(930, 342);
            this.lvNotes.TabIndex = 8;
            this.lvNotes.UseCompatibleStateImageBehavior = false;
            this.lvNotes.View = System.Windows.Forms.View.Details;
            //
            // colTime
            //
            this.colTime.Text = "时间";
            this.colTime.Width = 90;
            //
            // colNote
            //
            this.colNote.Text = "音符";
            this.colNote.Width = 110;
            //
            // colKey
            //
            this.colKey.Text = "对应键";
            this.colKey.Width = 260;
            //
            // colState
            //
            this.colState.Text = "key_index";
            this.colState.Width = 120;
            //
            // lblTip
            //
            this.lblTip.Location = new System.Drawing.Point(24, 566);
            this.lblTip.Name = "lblTip";
            this.lblTip.Size = new System.Drawing.Size(930, 40);
            this.lblTip.TabIndex = 9;
            this.lblTip.Text = "用法：插好 T98 到 Pico 的 USB-A 口 → 选串口连接 → 打开 .mid → 播放，键盘上会跟着亮。";
            //
            // tmrTick
            //
            this.tmrTick.Interval = 25;
            this.tmrTick.Tick += new System.EventHandler(this.tmrTick_Tick);
            //
            // tmrTest
            //
            this.tmrTest.Interval = 3000;
            this.tmrTest.Tick += new System.EventHandler(this.tmrTest_Tick);
            //
            // MainForm
            //
            this.AutoScaleDimensions = new System.Drawing.SizeF(7F, 17F);
            this.AutoScaleMode = System.Windows.Forms.AutoScaleMode.Font;
            this.ClientSize = new System.Drawing.Size(978, 614);
            this.Controls.Add(this.btnOpen);
            this.Controls.Add(this.lblFile);
            this.Controls.Add(this.btnPlay);
            this.Controls.Add(this.btnStop);
            this.Controls.Add(this.lblTime);
            this.Controls.Add(this.prgPlay);
            this.Controls.Add(this.grpLink);
            this.Controls.Add(this.grpPlay);
            this.Controls.Add(this.lvNotes);
            this.Controls.Add(this.lblTip);
            this.MinimumSize = new System.Drawing.Size(994, 653);
            this.Name = "MainForm";
            this.StartPosition = System.Windows.Forms.FormStartPosition.CenterScreen;
            this.Text = "T98 跟弹灯提示 · Pico 2 MIDI";
            this.FormClosing += new System.Windows.Forms.FormClosingEventHandler(this.MainForm_FormClosing);
            this.Load += new System.EventHandler(this.MainForm_Load);
            this.grpLink.ResumeLayout(false);
            this.grpPlay.ResumeLayout(false);
            ((System.ComponentModel.ISupportInitialize)(this.numLookahead)).EndInit();
            this.ResumeLayout(false);
        }

        #endregion

        private System.Windows.Forms.Button btnOpen;
        private System.Windows.Forms.Label lblFile;
        private System.Windows.Forms.Button btnPlay;
        private System.Windows.Forms.Button btnStop;
        private System.Windows.Forms.Label lblTime;
        private System.Windows.Forms.ProgressBar prgPlay;
        private System.Windows.Forms.GroupBox grpLink;
        private System.Windows.Forms.Label lblPort;
        private System.Windows.Forms.ComboBox cmbPort;
        private System.Windows.Forms.Button btnRefresh;
        private System.Windows.Forms.Button btnConnect;
        private System.Windows.Forms.Button btnTest;
        private System.Windows.Forms.Label lblLink;
        private System.Windows.Forms.GroupBox grpPlay;
        private System.Windows.Forms.Label lblLookahead;
        private System.Windows.Forms.NumericUpDown numLookahead;
        private System.Windows.Forms.Label lblSynth;
        private System.Windows.Forms.ListView lvNotes;
        private System.Windows.Forms.ColumnHeader colTime;
        private System.Windows.Forms.ColumnHeader colNote;
        private System.Windows.Forms.ColumnHeader colKey;
        private System.Windows.Forms.ColumnHeader colState;
        private System.Windows.Forms.Label lblTip;
        private System.Windows.Forms.Timer tmrTick;
        private System.Windows.Forms.Timer tmrTest;
    }
}
