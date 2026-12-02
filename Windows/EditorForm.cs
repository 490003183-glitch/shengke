using System;
using System.IO;
using System.Text;
using System.Linq;
using System.Threading;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;
using System.Collections.Generic;
using System.Globalization;
using NAudio.CoreAudioApi;
using Microsoft.VisualBasic.FileIO;
using D = System.Collections.Generic.Dictionary<string, object>;

namespace Shengke
{
partial class EditorForm : Form
{
    readonly System.ComponentModel.Container popupMenus = new System.ComponentModel.Container();
    ContextMenuStrip waveActions, shortcutActions, markerActions;
    string selectedShortcut;
    int selectedMarker;
    D st, settings;
    string source = "", wrapper = "";
    int originalFormat = -1, bitrate = 192000, sourceBits;
    readonly MenuStrip menu = new MenuStrip();
    readonly ToolStripMenuItem appMenu = new ToolStripMenuItem("声刻 ▾") { AccessibleName = "应用菜单" };
    readonly ToolStrip tools = new ToolStrip(), transport = new ToolStrip();
    readonly StatusStrip footer = new StatusStrip();
    readonly ToolStripStatusLabel status = new ToolStripStatusLabel();
    readonly Canvas wave = new Canvas(), overview = new Canvas();
    readonly InspectorTabs sidebar = new InspectorTabs();
    readonly SplitContainer split = new SplitContainer();
    readonly Button[] peakHolds = new Button[2];
    readonly System.Windows.Forms.Timer clock = new System.Windows.Forms.Timer();
    readonly ComboBox units = new StudioChoice();
    readonly TextBox selA = new TextBox(), selB = new TextBox();
    readonly TextBox length = new TextBox();
    readonly ListBox keyList = new ListBox();
    readonly FlowLayoutPanel markerCards = new FlowLayoutPanel();
    D[] displayedMarkers = new D[0];
    int displayedMarkerRate;
    readonly NumericUpDown windowSize = new StudioNumber(), minimumSize = new StudioNumber();
    Output player, tonePlayer;
    SourceSamples playing;
    ToneSource tone;
    Recording recording;
    Scratch recScratch;
    long anchor, edgeID = -1, focusedKey = -1, requestedCursor = -1;
    bool edgeRight, dragSelect, inside, overviewDrag, busy, loop, muted;
    double amplitude = 1;
    float volume, holdL, holdR;
    Point down;
    long originalSize, originalStamp;
    long Frames
    {
        get {
            return st.L("frames");
        }
    }
    int Rate
    {
        get {
            return st.I("rate");
        }
    }
    int Ch
    {
        get {
            return st.I("ch");
        }
    }
    long A
    {
        get {
            return st.L("a");
        }
    }
    long B
    {
        get {
            return st.L("b");
        }
    }
    public EditorForm(string[] args)
    {
        Text = "声刻";
        Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        Font = new Font("Microsoft YaHei UI", 9);
        AutoScaleMode = AutoScaleMode.Dpi;
        StartPosition = FormStartPosition.CenterScreen;
        Width = 1280;
        Height = 800;
        MinimumSize = new Size(840, 510);
        KeyPreview = true;
        AllowDrop = true;
        settings = Runtime.Settings();
        volume = settings.I("volume") / 100f;
        st = (D)Native.Call("new");
        menu.Items.Add(appMenu);
        BuildMenu();
        tools.GripStyle = transport.GripStyle = ToolStripGripStyle.Hidden;
        tools.Padding = new Padding(5, 4, 5, 4);

        split.Dock = DockStyle.Fill;
        split.FixedPanel = FixedPanel.Panel2;
        split.Panel2MinSize = 0;
        split.Panel1.Controls.Add(wave);
        wave.Dock = DockStyle.Fill;
        wave.BackColor = Color.FromArgb(27, 36, 46);
        wave.Cursor = Cursors.IBeam;
        overview.Height = 52;
        overview.Dock = DockStyle.Top;
        overview.BackColor = Color.FromArgb(41, 52, 64);
        split.Panel1.Controls.Add(overview);
        split.Panel2.Controls.Add(sidebar);
        sidebar.Dock = DockStyle.Fill;
        BuildSidebar();
        footer.Items.Add(status);
        MainMenuStrip = menu;
        Shown += (s, e) =>
        {
            split.SplitterDistance = Math.Max(420, split.Width - 280);
            RefreshState();
            if (args.Length > 0)
            {
                if (args[0] == "--demo")
                    LoadDemo();
                else if (File.Exists(args[0]))
                    Safe(() => OpenFile(args[0]));
            }
        };
        SetupKnob();
        InitializePresentation();
        WatchDevices();
        WaveEvents();
        DragEnter += (s, e) =>
        {
            if (e.Data.GetDataPresent(DataFormats.FileDrop))
                e.Effect = DragDropEffects.Copy;
        };
        DragDrop += (s, e) =>
        {
            var f = (string[])e.Data.GetData(DataFormats.FileDrop);
            if (f != null && f.Length > 0)
                Safe(() => OpenFile(f[0]));
        };
        FormClosing += (s, e) =>
        {
            if (busy || recording != null)
            {
                e.Cancel = true;
                if (recording != null)
                    recording.Stop();
                return;
            }
            if (!ConfirmDiscard())
            {
                e.Cancel = true;
                return;
            }
            if (analysing)
                Native.Call("analysisStop");
            Stop();
            EndTone();
            Runtime.SaveSettings(settings);
        };
        Deactivate += (s, e) => EndTone();
        clock.Interval = 60;
        clock.Tick += (s, e) => {
            if (playing != null) { meterReading = playing.Loudness; loudnessPanel.Invalidate(); }
            if (shuttingDown || !wave.IsHandleCreated || wave.IsDisposed) return;
            var point=wave.PointToClient(Cursor.Position);
            if ((ModifierKeys & Keys.Alt)!=0 && wave.ClientRectangle.Contains(point) && point.Y>=KeyHeight+RulerHeight)
                wave.Cursor=AutomationCursor;
            else if (wave.Cursor==AutomationCursor) wave.Cursor=Cursors.IBeam;
            ScrollDrag();
            UpdateTransport();
            if (analysing) {
                keyProgress.Value = Convert.ToInt32(Native.Call("analysisProgress"));
                analysisStatus.Text = "分析中 " + keyProgress.Value + "% · 仍可选择和试听";
            }
            if (playing != null)
            {
                wave.Invalidate();
                Meter();
            }
        };
        clock.Start();
    }
    bool shuttingDown;
    protected override void Dispose(bool disposing)
    {
        if (disposing && !shuttingDown) {
            shuttingDown = true;
            clock.Stop();
            clock.Dispose();
            foreach (ContextMenuStrip popup in popupMenus.Components)
                if (popup.Visible) popup.Close();
            popupMenus.Dispose();
            if (releaseBranch != null) releaseBranch();
            if (playing != null || player != null) Stop();
            if (tonePlayer != null) { var output=tonePlayer; tone=null; tonePlayer=null; output.Dispose(); }
        }
        base.Dispose(disposing);
    }
    void PostAudioCallback(Action action)
    {
        if (shuttingDown || IsDisposed || !IsHandleCreated) return;
        try {
            BeginInvoke((Action)(() => {
                if (!shuttingDown && !IsDisposed) action();
            }));
        } catch (InvalidOperationException) {
            if (!shuttingDown && !IsDisposed && IsHandleCreated) throw;
        }
    }
    void Safe(Action a)
    {
        try
        {
            a();
        }
        catch (OperationCanceledException)
        {
        }
        catch (Exception ex)
        {
            MessageBox.Show(this, ex.Message, "声刻", MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
    }
    T Work<T>(string title, Func<CancellationToken, T> job, bool keepPlaying = false)
    {
        if (analysing)
            Native.Call("analysisStop");
        if (!keepPlaying) Stop();
        EndTone();
        busy = true;
        try
        {
            return Busy.Work(this, title, job);
        }
        finally
        {
            busy = false;
            wave.Invalidate();
            overview.Invalidate();
        }
    }
    void Change(string cmd, params object[] fields)
    {
        if (cmd == "pan" || cmd == "zoom" || cmd == "fit" || cmd == "view")
        {
            previousStart = st.N("start");
            previousSpan = st.N("span");
            previousView = true;
        }
        if (recording != null)
            throw new InvalidOperationException("请先停止录音。");
        if (cmd != "adjustGain") Stop();
        if (st.N("pendingDB") != 0 && cmd != "undo" && cmd != "adjustGain" && cmd != "select" &&
            cmd != "flush")
            Native.Call("flush");
        st = (D)Native.Call(cmd, fields);
        RefreshState();
    }
    void RefreshState()
    {
        Text = (st.B("dirty") ? "● " : "") + (source == "" ? "未命名" : Path.GetFileName(source)) +
               "  ·  声刻";
        status.Text = string.Format("{0:N0} Hz    {1}声道    {2:0.000000} 秒    {3:N0} 帧   {4}", Rate,
                                    Ch, Frames / (double)Rate, Frames, wrapper);
        bool samples = units.SelectedIndex == 1;
        selA.Text = samples ? A.ToString() : PreciseTime(A);
        selB.Text = samples ? B.ToString() : PreciseTime(B);
        length.Text = samples ? (B - A).ToString() : PreciseTime(B - A);
        sidebar.SetTitle(1, "标记 · " + st.Rows("markers").Length);
        RefreshMarkerCards();
        keyList.Items.Clear();
        foreach (var k in st.Rows("keys"))
            keyList.Items.Add(string.Format("{0:0.00}–{1:0.00}   {2}  {3}", k.L("a") / (double)Rate,
                                            k.L("b") / (double)Rate, k.S("name"), k.S("target")));
        RefreshKeyInspector();
        foreach (ToolStripMenuItem top in appMenu.DropDownItems)
            foreach (var mi in top.DropDownItems.OfType<ToolStripMenuItem>())
            {
                if (mi.Text == "撤销")
                    mi.Enabled = st.B("undo");
                if (mi.Text == "重做")
                    mi.Enabled = st.B("redo");
            }
        wave.Invalidate();
        overview.Invalidate();
        PositionKnob();
        RefreshPresentation();
    }
    ToolStripMenuItem MenuGroup(string s)
    {
        var t = new ToolStripMenuItem(s);
        appMenu.DropDownItems.Add(t);
        return t;
    }
    ToolStripMenuItem Item(ToolStripItemCollection c, string label, Action a, Keys key = Keys.None)
    {
        var i = new ToolStripMenuItem(label);
        i.Click += (s, e) => Safe(a);
        if (key != Keys.None)
            i.ShortcutKeys = key;
        c.Add(i);
        return i;
    }
    void BuildMenu()
    {
        var file = MenuGroup("文件").DropDownItems;
        Item(file, "打开音频…", Open, Keys.Control | Keys.O);
        Item(file, "写入并覆盖原文件", () => Save(false), Keys.Control | Keys.S);
        Item(file, "保存为副本…", () => Save(true), Keys.Control | Keys.Shift | Keys.S);
        Item(file, "删除源文件并保存为 WAV…", ReplaceByWav);
        Item(file, "导出选区…", ExportSelection);
        Item(file, "关闭文件", NewFile, Keys.Control | Keys.W);
        Item(file, "退出", Close);
        var edit = MenuGroup("编辑").DropDownItems;
        Item(edit, "撤销", () => Change("undo"), Keys.Control | Keys.Z);
        Item(edit, "重做", () => Change("redo"), Keys.Control | Keys.Shift | Keys.Z);
        Item(edit, "剪切", () => Change("cut"), Keys.Control | Keys.X);
        Item(edit, "复制", () => Change("copy"), Keys.Control | Keys.C);
        Item(edit, "粘贴", () => Change("paste"), Keys.Control | Keys.V);
        Item(edit, "删除", DeleteFocused);
        Item(edit, "裁剪到选区", () => Change("crop"));
        Item(edit, "全选", () => SelectFrames(0, Frames), Keys.Control | Keys.A);
        Item(edit, "插入静音…",
             () =>
             {
                 var v = Number("插入静音", "时长（秒）", 1, .001, 3600, 3);
                 if (v.HasValue)
                     Change("silence", "seconds", v.Value);
             });
        var fx = MenuGroup("处理").DropDownItems;
        Effects(fx);
        var view = MenuGroup("显示").DropDownItems;
        Item(view, "适合窗口", () => Change("fit"));
        Item(view, "放大", () => Zoom(2));
        Item(view, "缩小", () => Zoom(.5));
        Item(view, "振幅倍率…",
             () =>
             {
                 var v = Number("振幅倍率", "倍率", amplitude, .125, 32, 3);
                 if (v.HasValue)
                 {
                     amplitude = v.Value;
                     wave.Invalidate();
                 }
             });
        var t = MenuGroup("工具").DropDownItems;
        Item(t, "识别调性（Key）…", ShowKeys);
        Item(t, "执行转调…", Transpose);
        Item(t, "执行已设目标", Pending);
        Item(t, "分路处理…", Branches);
        Item(t, "添加标记…", AddMarker);
        Item(MenuGroup("插件").DropDownItems, "插件列表…", () => Plugins(null));
        Item(MenuGroup("工作流").DropDownItems, "管理工作流…",
             () =>
             {
                 using (var f = new Fields("管理工作流"))
                 {
                     f.Row("工作流", new Label { Text = "暂无工作流", AutoSize = true });
                     f.Action("关闭", f.Close);
                     f.ShowDialog(this);
                 }
             });
        Item(MenuGroup("设置").DropDownItems, "音频设备与 I/O…", Devices, Keys.Control | Keys.Oemcomma);
        Item(MenuGroup("帮助").DropDownItems, "使用建议…", Notes);
    }
    void Effects(ToolStripItemCollection list)
    {
        Item(list, "增益…",
             () =>
             {
                 using (var f = new Fields("音量与过渡"))
                 {
                     var gain = f.Num("增益（dB）", 0, -60, 24, 2);
                     var fade = f.Num("两端过渡（ms）", settings.N("fade"), 0, 5000, 2);
                     f.OK("应用");
                     if (f.ShowDialog(this) == DialogResult.OK)
                     {
                         settings["fade"] = fade.Value;
                         Runtime.SaveSettings(settings);
                         Change("gain", "db", gain.Value, "fade", fade.Value);
                     }
                 }
             });
        var names = new[] { "淡入", "淡出", "峰值归一化…", "静音", "倒放", "反相" };
        for (int i = 0; i < names.Length; i++)
        {
            int kind = i + 1;
            Item(list, names[i],
                 () =>
                 {
                     if (kind == 3)
                     {
                         Normalize();
                         return;
                     }
                     if (kind <= 2 && A == B)
                         return;
                     Change("effect", "kind", kind, "value", 0);
                 });
        }
    }
    double? Number(string title, string label, double initial, double min, double max, int decimals)
    {
        using (var f = new Fields(title))
        {
            var n = f.Num(label, initial, min, max, decimals);
            f.OK();
            return f.ShowDialog(this) == DialogResult.OK ? (double?)n.Value : null;
        }
    }
    void BuildToolbar()
    {
        tools.Items.Clear();
        foreach (var n in settings.S("quick").Split(','))
        {
            Action run = n == "识别 Key" ? (Action)ShowKeys
                         : n == "移调"   ? (Action)Transpose
                         : n == "分路"   ? (Action)Branches
                                         : null;
            if (run == null)
                continue;
            string name = n;
            var button = Command(tools, n,
                                 n == "识别 Key" ? "key"
                                 : n == "移调"   ? "pitch"
                                                 : "branch",
                                 () =>
                                 {
                                     if (Frames == 0)
                                         Open();
                                     if (Frames > 0)
                                         run();
                                 },
                                 true);
            button.Width = 44;
            button.Height = 44;
            button.Margin = new Padding(0, 0, 6, 0);
            button.Image.Dispose();
            button.Image = Studio.Glyph(n == "识别 Key" ? "key"
                                        : n == "移调"   ? "pitch"
                                                        : "branch",
                                        Studio.Mint, 20);
            button.ForeColor = Studio.Mint;
            button.MouseUp += (sender, e) =>
            {
                if (e.Button != MouseButtons.Right)
                    return;
                selectedShortcut = name;
                if (shortcutActions == null) {
                    shortcutActions = new ContextMenuStrip(popupMenus);
                    Item(shortcutActions.Items, "移除快捷按钮", () => {
                        settings["quick"] = string.Join(",",settings.S("quick").Split(',').Where(x => x != selectedShortcut));
                        Runtime.SaveSettings(settings);
                        BuildToolbar();
                    });
                    FormatMenu(shortcutActions);
                }
                shortcutActions.Show(tools, tools.PointToClient(Cursor.Position));
            };
        }
        var q = new ToolStripDropDownButton("＋");
        q.ShowDropDownArrow = false;
        foreach (var n in new[] { "识别 Key", "移调", "分路" })
        {
            var name = n;
            var i = Item(q.DropDownItems, n,
                         () =>
                         {
                             var a = settings.S("quick").Split(',').Where(x => x != "").ToList();
                             if (!a.Remove(name))
                                 a.Add(name);
                             settings["quick"] = string.Join(",", a);
                             Runtime.SaveSettings(settings);
                             BuildToolbar();
                         });
            i.Checked = settings.S("quick").Split(',').Contains(n);
        }
        q.ForeColor = Studio.Mint;
        q.ToolTipText = "自定义快捷工具";
        FormatMenu(q.DropDown);
        tools.Items.Add(q);
    }
    void BuildTransport()
    {
        Command(transport, "回到开头", "start", () => SelectFrames(0, 0));
        Command(transport, "播放 / 停止", "play", () => Play(false), false, true);
        Command(transport, "暂停 / 继续", "pause", Pause);
        Command(transport, "停止", "stop",
                () =>
                {
                    if (recording != null)
                        recording.Stop();
                    else
                        Stop();
                });
        Command(transport, "开始 / 停止录音", "record", Record);
        var repeat = Command(transport, "循环", "loop",
                             () =>
                             {});
        repeat.CheckOnClick = true;
        repeat.CheckedChanged += (s, e) => loop = repeat.Checked;
        transport.Items.Add(new ToolStripSeparator());
        positionClock.Size = new Size(240, 57);
        positionClock.BackColor = Studio.Surface;
        positionClock.Paint += DrawClock;
        transport.Items.Add(
            new ToolStripControlHost(positionClock) { AutoSize = false, Size = positionClock.Size });
        var slider = new StudioSlider {
            Minimum = 0, Maximum = 100, Value = settings.I("volume"), AutoSize = false,
            Width = 95,  Height = 30,   BackColor = Studio.Surface,   TickStyle = TickStyle.None
        };
        slider.AccessibleName = "监听音量";
        var monitor = new Panel { Size = new Size(105,51), BackColor = Studio.Surface };
        slider.SetBounds(0,4,105,28);
        var readout = new Label { Dock = DockStyle.Bottom, Height = 18, ForeColor = Studio.Dim,
                                  TextAlign = ContentAlignment.MiddleCenter, Font = Studio.Small };
        monitor.Controls.Add(slider);
        monitor.Controls.Add(readout);
        Action refreshLevel = () => readout.Text = muted ? "监听静音" : "监听 " + Db(slider.Value / 100f) + " dB";
        slider.ValueChanged += (s, e) =>
        {
            volume = slider.Value / 100f;
            settings["volume"] = slider.Value;
            refreshLevel();
        };
        transport.Items.Add(new ToolStripControlHost(monitor) { Alignment = ToolStripItemAlignment.Right,
                                      AutoSize = false, Size = monitor.Size, Margin = new Padding(3,0,3,0) });
        var mute = Command(transport, "静音监听", "volume", () => {});
        mute.Alignment = ToolStripItemAlignment.Right;
        mute.CheckOnClick = true;
        mute.CheckedChanged += (s,e) => { muted = mute.Checked; refreshLevel(); };
        refreshLevel();
        Meter();
    }
    void Meter()
    {
        levels.Invalidate();
        if (playing != null)
        {
            holdL = Math.Max(holdL, playing.Left);
            holdR = Math.Max(holdR, playing.Right);
        }
        for (int i = 0; i < peakHolds.Length; i++) {
            if (peakHolds[i] == null) continue;
            float value = i == 0 ? holdL : holdR;
            peakHolds[i].Text = Db(value);
            peakHolds[i].Visible = i == 0 || st == null || Ch != 1;
            peakHolds[i].ForeColor = value >= 1 ? Studio.Alert : Studio.Dim;
        }
    }
    static string Db(float p)
    {
        return p <= 0 ? "−∞" : (20 * Math.Log10(p)).ToString("0.0");
    }
    void Stop()
    {
        var p = player;
        player = null;
        if (p != null)
            p.Dispose();
        if (playing != null) { meterReading = playing.Loudness; playing.Close(); Native.Call("streamClose"); loudnessPanel.Invalidate(); }
        playing = null;
        wave.Invalidate();
    }
    void Pause()
    {
        if (player != null)
            player.Pause();
        else
            Play(false);
    }
    void Play(bool toEnd)
    {
        if (branchView != null)
        {
            branchPlay();
            return;
        }
        if (player != null)
        {
            Stop();
            return;
        }
        if (Frames == 0 || recording != null)
            return;
        StartSound(A, B > A && !toEnd ? B : Frames, null, null, loop, false);
    }
    void StartSound(long a, long b, D plan, string raw, bool repeat, bool fade, bool branchMix = false)
    {
        Stop();
        if (b <= a)
            return;
        if (raw == null && !branchMix)
        {
            var j = plan == null ? J.Obj() : new D(plan);
            j["cmd"] = "stream";
            Native.Call(j);
        }
        var src = new SourceSamples(Rate, Ch, a, b, repeat, raw, fade, branchMix);
        meterReading = new double[4]; loudnessPanel.Invalidate();
        playing = src;
        try
        {
            player = new Output(src, settings, () => muted ? 0 : volume,
                                ex =>
                                {
                                    if (!IsDisposed && IsHandleCreated)
                                        PostAudioCallback((Action)(() =>
                                                             {
                                                                 if (playing != src)
                                                                     return;
                                                                 Stop();
                                                                 if (ex != null)
                                                                     Safe(() =>
                                                                          { throw ex; });
                                                             }));
                                });
        }
        catch
        {
            Stop();
            throw;
        }
    }
    void EndTone()
    {
        if (tone != null)
            tone.Note = -1;
    }
    void StartTone(int note)
    {
        if (tone != null && tone.Note >= 0)
        {
            tone.Note = note;
            return;
        }
        if (tonePlayer != null)
        {
            tonePlayer.Dispose();
            tonePlayer = null;
        }
        var src = new ToneSource(48000, note);
        tone = src;
        tonePlayer = new Output(src, settings, () => muted ? 0 : volume,
                                ex =>
                                {
                                    if (!IsDisposed && IsHandleCreated)
                                        PostAudioCallback((Action)(() =>
                                                             {
                                                                 if (tone != src)
                                                                     return;
                                                                 tone = null;
                                                                 var p = tonePlayer;
                                                                 tonePlayer = null;
                                                                 if (p != null)
                                                                     p.Dispose();
                                                             }));
                                });
    }
    void Record()
    {
        if (recording != null)
        {
            recording.Stop();
            return;
        }
        Stop();
        EndTone();
        recScratch = new Scratch();
        try
        {
            recording = new Recording(recScratch.File("录音.wav"), settings,
                                      ex => PostAudioCallback(() => Safe(() => FinishRecording(ex))));
            status.Text = "正在录音 · 点击停止结束";
        }
        catch
        {
            recScratch.Dispose();
            recScratch = null;
            throw;
        }
    }
    void FinishRecording(Exception err)
    {
        var rec = recording;
        recording = null;
        rec.Dispose();
        var scratch = recScratch;
        recScratch = null;
        try
        {
            int n = settings.I("inMode") == 0 ? Math.Min(2, rec.Channels) : settings.I("inMode");
            int ch = Frames == 0 ? n : Ch;
            string pan = n == 1 ? "pan=mono|c0=c" + settings.I("inL")
                                : "pan=stereo|c0=c" + settings.I("inL") + "|c1=c" + settings.I("inR");
            string mix =
                n == ch ? pan : pan + (ch == 1 ? ",pan=mono|c0=0.5*c0+0.5*c1" : ",pan=stereo|c0=c0|c1=c0");
            st = Work("导入录音", ct =>
                                  {
                                      var raw = scratch.File("rec.f32");
                                      Runtime.FF(ct, "-i", rec.Path, "-af", mix, "-ar", Rate.ToString(),
                                                 "-c:a", "pcm_f32le", "-f", "f32le", raw);
                                      return (D)Native.Call("record", "ch", ch, "rate", Rate, "path", raw);
                                  });
            scratch.Dispose();
            RefreshState();
            if (err != null)
                throw err;
        }
        catch (Exception ex)
        {
            throw new IOException(ex.Message + (File.Exists(rec.Path) ? "\n录音保留在 " + rec.Path : ""));
        }
    }
    bool ConfirmDiscard()
    {
        if (!FinishBranchBeforeClosing())
            return false;
        if (!st.B("dirty"))
            return true;
        var r = MessageBox.Show(this, "保存当前音频的修改？", "声刻", MessageBoxButtons.YesNoCancel,
                                MessageBoxIcon.Question);
        if (r == DialogResult.Cancel)
            return false;
        if (r == DialogResult.No)
            return true;
        try
        {
            return Save(false);
        }
        catch (Exception ex)
        {
            MessageBox.Show(this, ex.Message);
            return false;
        }
    }
    void StampSource()
    {
        var f = new FileInfo(source);
        originalSize = f.Length;
        originalStamp = f.LastWriteTimeUtc.Ticks;
    }
    void VerifySource()
    {
        var f = new FileInfo(source);
        if (!f.Exists || f.Length != originalSize || f.LastWriteTimeUtc.Ticks != originalStamp)
            throw new IOException("源文件已在其他程序中更改，请保存为副本。");
    }
    void NewFile()
    {
        if (!ConfirmDiscard())
            return;
        demoDocument = false;
        Change("new");
        ResetLoudness();
        source = wrapper = "";
        originalFormat = -1;
        focusedKey = -1;
        RefreshState();
    }
    void Open()
    {
        using (var f = new OpenFileDialog {
            Filter = "音频文件|*.wav;*.wave;*.aif;*.aiff;*.flac;*.mp3;*.m4a;*.aac;*.ogg;*.ncm;*.qmc*;*." +
                     "mflac*;*.mgg*;*.kwm|所有文件|*.*"
        }) if (f.ShowDialog(this) == DialogResult.OK) OpenFile(f.FileName);
    }
    void OpenFile(string name)
    {
        if (recording != null || !ConfirmDiscard())
            return;
        var originalFile = new FileInfo(name);
        long sizeBefore = originalFile.Length, stampBefore = originalFile.LastWriteTimeUtc.Ticks;
        using (var tmp = new Scratch())
        {
            D meta = null, decoded = null;
            var result =
                Work("导入音频",
                     ct =>
                     {
                         decoded =
                             (D)Runtime.Worker(J.Obj("cmd", "decode", "path", name, "dir", tmp.Dir), tmp, ct);
                         string audio = decoded.S("path");
                         meta = Runtime.Probe(audio, ct);
                         int ch = meta.I("channels");
                         if (ch < 1 || ch > 2)
                             throw new InvalidDataException("声刻支持单声道和双声道音频。");
                         var pcm = decoded.ContainsKey("raw") ? decoded.S("raw") : tmp.File("audio.f32");
                         if (!decoded.ContainsKey("raw"))
                             Runtime.FF(ct, "-xerror", "-i", audio, "-map", "0:a:0", "-f", "f32le", "-c:a",
                                        "pcm_f32le", pcm);
                         ct.ThrowIfCancellationRequested();
                         originalFile.Refresh();
                         if (!originalFile.Exists || originalFile.Length != sizeBefore ||
                             originalFile.LastWriteTimeUtc.Ticks != stampBefore)
                             throw new IOException("导入期间源文件已变更，请重新打开。");
                         return (D)Native.Call("load", "path", pcm, "rate", meta.I("sample_rate"), "ch", ch);
                     });
            st = result;
            ResetLoudness();
            source = Path.GetFullPath(name);
            demoDocument = false;
            StampSource();
            wrapper = decoded.S("wrapper");
            originalFormat = Runtime.Format(meta, decoded.S("path"));
            sourceBits = 0;
            if (meta.ContainsKey("bits_per_raw_sample"))
                int.TryParse(meta.S("bits_per_raw_sample"), out sourceBits);
            int bit;
            bitrate =
                meta.ContainsKey("bit_rate") && int.TryParse(meta.S("bit_rate"), out bit) ? bit : 192000;
            focusedKey = -1;
            windowSize.Value = minimumSize.Value = 15;
            RefreshState();
        }
    }
    bool Save(bool copy)
    {
        if (branchView != null)
            branchApply();
        if (Frames == 0 || recording != null)
            return false;
        Change("flush");
        bool dialog = copy || source == "" || originalFormat < 0 || wrapper != "";
        string dest = source;
        int format = originalFormat;
        if (dialog)
        {
            using (var f = new SaveFileDialog())
            {
                f.Filter = string.Join("|", Runtime.Formats.Select((x, i) => x + "|*." + Runtime.Ext[i]));
                f.FilterIndex = format < 0 ? 1 : format + 1;
                f.AddExtension = true;
                f.FileName = source == "" ? "未命名" : Path.GetFileNameWithoutExtension(source) + "-副本";
                if (source != "")
                    f.InitialDirectory = Path.GetDirectoryName(source);
                if (f.ShowDialog(this) != DialogResult.OK)
                    return false;
                dest = f.FileName;
                format = f.FilterIndex - 1;
                if (!Path.GetExtension(dest).Equals("." + Runtime.Ext[format],
                                                    StringComparison.OrdinalIgnoreCase))
                    throw new IOException("文件扩展名与所选格式不一致。");
                if (source != "" && Same(dest, source))
                    throw new IOException("请给副本选择不同的文件名。");
            }
        }
        if (!dialog)
            VerifySource();
        WriteAudio(dest, format, 0, Frames, false);
        if (!copy && (!dialog || source == ""))
        {
            source = dest;
            wrapper = "";
            originalFormat = format;
            StampSource();
        }
        st = (D)Native.Call("saved");
        RefreshState();
        return true;
    }
    static bool Same(string a, string b)
    {
        return string.Equals(Path.GetFullPath(a), Path.GetFullPath(b), StringComparison.OrdinalIgnoreCase);
    }
    void WriteAudio(string dest, int format, long a, long b, bool fragment)
    {
        using (var tmp = new Scratch())
        {
            string ext = Path.GetExtension(dest);
            string pending =
                Path.Combine(Path.GetDirectoryName(dest), ".shengke-" + Guid.NewGuid().ToString("N") + ext);
            try
            {
                Work("写入并回读验证",
                     ct =>
                     {
                         var pcm = tmp.File("output.f32");
                         Native.Call("export", "path", pcm, "a", a, "b", b);
                         double seconds = (b - a) / (double)Rate, fade = Math.Min(.015, seconds / 2);
                         var filters = fragment ? new[] { "-af",
                                                          (Ch == 1 ? "pan=stereo|c0=c0|c1=c0," : "") +
                                                              "aresample=48000,afade=t=in:d=" + Inv(fade) +
                                                              ",afade=t=out:st=" + Inv(seconds - fade) +
                                                              ":d=" + Inv(fade),
                                                          "-ac",
                                                          "2",
                                                          "-ar",
                                                          "48000" }
                                                : new string[0];
                         if (!fragment && (format == 4 || format == 5))
                         {
                             int bits = format == originalFormat && sourceBits > 0 ? sourceBits : 24;
                             filters = filters
                                           .Concat(new[] { "-sample_fmt",
                                                           format == 5 ? (bits <= 16 ? "s16p" : "s32p")
                                                                       : (bits <= 16 ? "s16" : "s32") })
                                           .ToArray();
                         }
                         Runtime.Encode(pcm, pending, Rate, Ch, format, bitrate, ct, filters);
                         var probe = Runtime.Probe(pending, ct);
                         int expectedRate = fragment ? 48000 : Rate, expectedCh = fragment ? 2 : Ch;
                         if (probe.I("sample_rate") != expectedRate || probe.I("channels") != expectedCh)
                             throw new IOException("回读格式不匹配。");
                         var verify = tmp.File("verify.f32");
                         Runtime.FF(ct, "-xerror", "-i", pending, "-map", "0:a:0", "-f", "f32le", verify);
                         long expected = (long)Math.Round(seconds * expectedRate),
                              actual = new FileInfo(verify).Length / (4 * expectedCh);
                         int tol = (format == 6 || format == 7 || format == 8) ? 2048 : fragment ? 1 : 0;
                         if (Math.Abs(expected - actual) > tol || actual == 0)
                             throw new IOException("回读时长不匹配，已保留原文件。");
                         ct.ThrowIfCancellationRequested();
                         if (source != "" && Same(source, dest))
                             VerifySource();
                         if (File.Exists(dest))
                             File.Replace(pending, dest, null);
                         else
                             File.Move(pending, dest);
                         return true;
                     });
            }
            finally
            {
                if (File.Exists(pending))
                    File.Delete(pending);
            }
        }
    }
    static string Inv(double x)
    {
        return x.ToString("0.#########", CultureInfo.InvariantCulture);
    }
    void ReplaceByWav()
    {
        if (branchView != null)
            branchApply();
        if (source == "" || Frames == 0 || recording != null)
            return;
        string wav = Path.ChangeExtension(source, "wav");
        if (wrapper != "" && Same(source, wav))
            throw new IOException("请选择其他 WAV 文件名。");
        VerifySource();
        Change("flush");
        string stem =
            Path.Combine(Path.GetDirectoryName(source), Path.GetFileNameWithoutExtension(source) + "-转换");
        int suffix = 1;
        if (Same(wav, source) || File.Exists(wav))
        {
            wav = stem + ".wav";
            while (File.Exists(wav))
            {
                wav = stem + "-" + (++suffix) + ".wav";
            }
        }
        if (MessageBox.Show(this,
                            Same(wav, source) ? "将原文件写为 24-bit WAV？"
                                              : "回读验证通过后，将原文件移至回收站？",
                            "转存 WAV", MessageBoxButtons.OKCancel) != DialogResult.OK)
            return;
        WriteAudio(wav, 0, 0, Frames, false);
        VerifySource();
        if (!Same(wav, source))
            FileSystem.DeleteFile(source, UIOption.OnlyErrorDialogs, RecycleOption.SendToRecycleBin,
                                  UICancelOption.ThrowException);
        source = wav;
        StampSource();
        originalFormat = 0;
        wrapper = "";
        st = (D)Native.Call("saved");
        RefreshState();
    }
    void ExportSelection()
    {
        if (branchView != null)
            branchApply();
        if (A == B)
            return;
        Change("flush");
        using (var f = new SaveFileDialog {
            Filter = "WAV 48 kHz / 24-bit / 立体声|*.wav", FileName = FragmentName(), DefaultExt = "wav"
        }) if (f.ShowDialog(this) == DialogResult.OK) WriteAudio(f.FileName, 0, A, B, true);
    }
    string FragmentName()
    {
        return (source == "" ? "声刻" : Path.GetFileNameWithoutExtension(source)) + "-" +
               Math.Round(A * 1000.0 / Rate) + "-" + Math.Round(B * 1000.0 / Rate) + ".wav";
    }
    void SelectFrames(long a, long b)
    {
        Change("select", "a", Math.Min(a, b), "b", Math.Max(a, b));
    }
    void Zoom(double factor)
    {
        Change("zoom", "factor", factor, "at", A);
    }
    void DeleteFocused()
    {
        if (focusedKey >= 0)
        {
            Change("key", "action", "delete", "id", focusedKey);
            focusedKey = -1;
        }
        else
            Change("remove");
    }
    protected override bool ProcessCmdKey(ref Message msg, Keys keyData)
    {
        if (keyData == Keys.F10) {
            menu.Focus();
            appMenu.Select();
            appMenu.ShowDropDown();
            return true;
        }
        Control c = ActiveControl;
        while (c is ContainerControl && ((ContainerControl)c).ActiveControl != null)
            c = ((ContainerControl)c).ActiveControl;
        if (c is TextBoxBase || c is NumericUpDown || c is ComboBox)
            return base.ProcessCmdKey(ref msg, keyData);
        if (keyData == Keys.Space || keyData == (Keys.Space | Keys.Shift))
        {
            Safe(() => Play((keyData & Keys.Shift) != 0));
            return true;
        }
        if (keyData == Keys.P || keyData == Keys.Oemcomma)
        {
            Safe(Pause);
            return true;
        }
        if (branchView != null)
        {
            if (keyData == Keys.Escape)
            {
                Stop();
                return true;
            }
            return base.ProcessCmdKey(ref msg, keyData);
        }
        if (keyData == Keys.Delete)
        {
            Safe(DeleteFocused);
            return true;
        }
        bool handled = false;
        Safe(() => handled = HandleEditingKey(keyData));
        if (handled)
            return true;
        return base.ProcessCmdKey(ref msg, keyData);
    }
}
}
