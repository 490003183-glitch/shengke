using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Linq;
using System.Windows.Forms;

namespace Shengke
{
partial class EditorForm
{
    readonly Panel header = new Panel(), welcome = new Panel(), selectionCard = new Panel(),
                   workspace = new Panel();
    readonly Canvas identity = new Canvas(), positionClock = new Canvas();
    readonly Label documentName = new Label(), documentInfo = new Label(), effectScope = new Label();
    readonly ToolStrip editBar = new ToolStrip(), navigation = new ToolStrip();
    readonly Button welcomeOpen = new StudioButton(), welcomeDemo = new StudioButton();
    readonly ToolStripStatusLabel formatStatus = new ToolStripStatusLabel();
    Button writeOriginal, saveCopy, convertSource, executeTargets, clearSelection;
    bool demoDocument, followPlayhead = true;
    const int HeaderHeight = 74;
    static void LineAcross(Panel panel)
    {
        panel.Paint += (s, e) =>
        {
            using (var pen = new Pen(Studio.Edge))
                e.Graphics.DrawLine(pen, 0, panel.Height - 1, panel.Width, panel.Height - 1);
        };
    }
    static void FormatStrip(ToolStrip strip, int height, Color fill)
    {
        strip.Renderer = Studio.Renderer;
        strip.BackColor = fill;
        strip.ForeColor = Studio.Text;
        strip.GripStyle = ToolStripGripStyle.Hidden;
        strip.AutoSize = false;
        strip.Height = height;
        strip.Padding = new Padding(12, 0, 10, 0);
        strip.ImageScalingSize = new Size(20, 20);
        strip.Font = Studio.Body;
    }
    static void FormatMenu(ToolStrip strip)
    {
        strip.Renderer = Studio.Renderer;
        strip.BackColor = Studio.Bar;
        strip.ForeColor = Studio.Text;
        foreach (ToolStripItem item in strip.Items)
        {
            item.ForeColor = Studio.Text;
            var m = item as ToolStripDropDownItem;
            if (m != null && m.HasDropDownItems)
                FormatMenu(m.DropDown);
        }
    }
    Button SurfaceButton(string text, string glyph, Action fn, bool primary = false)
    {
        var b = new StudioButton { Text = text,
                                   AutoSize = false,
                                   Cursor = Cursors.Hand,
                                   FlatStyle = FlatStyle.Flat,
                                   Font = Studio.Body,
                                   Primary = primary,
                                   BackColor = primary ? Studio.Mint : Studio.ActionFill,
                                   ForeColor = primary ? Studio.Ground : Studio.Text,
                                   TextImageRelation = TextImageRelation.ImageBeforeText,
                                   TextAlign = ContentAlignment.MiddleCenter,
                                   Image = Studio.Glyph(glyph, primary ? Studio.Ground : Studio.Dim, 16),
                                   UseVisualStyleBackColor = false };
        b.FlatAppearance.BorderSize = primary ? 0 : 1;
        b.FlatAppearance.BorderColor = Studio.Edge;
        b.FlatAppearance.MouseOverBackColor =
            primary ? Color.FromArgb(143, 238, 209) : Color.FromArgb(55, 65, 73);
        b.Click += (s, e) => Safe(fn);
        return b;
    }
    void InitializeHeader()
    {
        header.Dock = DockStyle.Top;
        header.Height = HeaderHeight;
        header.BackColor = Studio.Surface;
        LineAcross(header);
        identity.Width = 178;
        identity.Dock = DockStyle.Left;
        identity.BackColor = Studio.Surface;
        identity.Paint += (s, e) =>
        {
            var g = e.Graphics;
            int y = (identity.Height - 40) / 2;
            Studio.Round(g, new RectangleF(17, y, 40, 40), 10, Studio.Tint, Color.Transparent);
            var saved = g.Save();
            g.TranslateTransform(24, y + 7);
            g.ScaleTransform(1.1f, 1.1f);
            Studio.DrawGlyph(g, "wave", Studio.Mint);
            g.Restore(saved);
            Studio.Words(g, "W A V E   S T U D I O", Studio.BrandCaption, new Rectangle(66, y + 24, 98, 16), Studio.Dim);
            using (var p = new Pen(Studio.Edge)) g.DrawLine(p, 177, y + 5, 177, y + 34);
        };
        var docs = new Panel { Dock = DockStyle.Fill, Padding = new Padding(18, 0, 4, 0) };
        documentName.Dock = DockStyle.Top;
        documentName.Height = 34;
        documentName.TextAlign = ContentAlignment.BottomLeft;
        documentName.AutoEllipsis = true;
        documentName.Font = Studio.Strong;
        documentName.ForeColor = Studio.Text;
        documentInfo.Dock = DockStyle.Top;
        documentInfo.Height = 23;
        documentInfo.ForeColor = Studio.Dim;
        documentInfo.AutoEllipsis = true;
        documentInfo.TextAlign = ContentAlignment.MiddleLeft;
        docs.Controls.Add(documentInfo);
        docs.Controls.Add(documentName);
        identity.Cursor = Cursors.Hand;
        identity.Click += (s, e) => Safe(Open);
        tips.SetToolTip(identity, "打开音频");
        var fileActions = new FlowLayoutPanel { Dock = DockStyle.Right, WrapContents = false,
                                                Padding = new Padding(0, 25, 0, 0) };
        writeOriginal = SurfaceButton("写入并覆盖原文件", "save", () => Save(false));
        saveCopy = SurfaceButton("保存为副本", "copy", () => Save(true));
        convertSource = SurfaceButton("删除源文件并保存为 WAV", "convert", ReplaceByWav);
        var notes = SurfaceButton("", "notes", Notes);
        ((StudioButton)notes).Plain = true;
        var buttons = new[] { writeOriginal, saveCopy, convertSource, notes };
        string[] labels = { "写入并覆盖原文件", "保存为副本", "删除源文件并保存为 WAV", "使用建议" };
        for (int i = 0; i < buttons.Length; i++) {
            buttons[i].Margin = new Padding(0, 0, 12, 0);
            buttons[i].AccessibleName = labels[i];
            tips.SetToolTip(buttons[i], labels[i]);
            fileActions.Controls.Add(buttons[i]);
        }
        Action arrange = () => {
            bool compact = header.Width < 1090;
            var widths = compact ? new[] { 38, 38, 38, 30 } : new[] { 156, 112, 202, 30 };
            fileActions.Width = compact ? widths.Sum() + 50 : 548;
            for (int i = 0; i < buttons.Length; i++) {
                buttons[i].Text = compact || i == 3 ? "" : labels[i];
                buttons[i].Size = new Size(widths[i], compact ? 29 : 25);
            }
        };
        header.Resize += (s, e) => arrange();
        arrange();
        tips.SetToolTip(convertSource, "保存为 WAV，验证后将源文件移入回收站");
        header.Controls.Add(docs);
        header.Controls.Add(tools);
        header.Controls.Add(identity);
        header.Controls.Add(fileActions);
    }
    void InitializePresentation()
    {
        BackColor = Studio.Ground;
        ForeColor = Studio.Text;
        Studio.DarkCaption(this);
        SuspendLayout();
        Controls.Clear();
        InitializeHeader();
        FormatMenu(menu);
        menu.Dock = DockStyle.None;
        menu.AutoSize = true;
        menu.Padding = Padding.Empty;
        menu.Location = new Point(62, 14);
        menu.BackColor = Studio.Surface;
        appMenu.Font = Studio.Brand;
        appMenu.Padding = new Padding(3, 0, 3, 0);
        appMenu.ToolTipText = "应用菜单 (F10)";
        menu.ShowItemToolTips = true;
        appMenu.DropDown.Font = Studio.Body;
        identity.Controls.Add(menu);
        tools.Dock = DockStyle.Right;
        tools.Name = "quickTools";
        tools.AutoSize = false;
        tools.Width = 193;
        FormatStrip(tools, HeaderHeight, Studio.Surface);
        tools.Padding = new Padding(1, 0, 2, 0);
        editBar.Dock = DockStyle.Fill;
        FormatStrip(editBar, 63, Studio.Bar);
        var ribbon = new Panel { Dock = DockStyle.Top, Height = 63, BackColor = Studio.Bar };
        ribbon.Controls.Add(editBar);
        editBar.Items.Add(
            new ToolStripLabel("空格 播放 / 停止  ·  , 暂停") { Alignment = ToolStripItemAlignment.Right,
                                                                ForeColor = Studio.Dim, Font = Studio.Small,
                                                                Overflow = ToolStripItemOverflow.AsNeeded });
        tools.LayoutStyle = ToolStripLayoutStyle.HorizontalStackWithOverflow;
        BuildEditBar();
        BuildToolbar();
        split.BackColor = Studio.Edge;
        split.SplitterWidth = 1;
        split.Panel1.BackColor = Studio.Ground;
        split.Panel2.BackColor = Studio.Surface;
        SetupWorkspace();
        SetupWelcome();
        var transportPanel = new Panel { Dock = DockStyle.Bottom, Height = 88, BackColor = Studio.Surface };
        FormatStrip(transport, 88, Studio.Surface);
        transport.Dock = DockStyle.Fill;
        transportPanel.Controls.Add(transport);
        footer.BackColor = Studio.Bar;
        footer.ForeColor = Studio.Dim;
        footer.Renderer = Studio.Renderer;
        footer.SizingGrip = false;
        footer.AutoSize = false;
        footer.Height = 30;
        footer.Padding = new Padding(15, 0, 15, 0);
        footer.Dock = DockStyle.Bottom;
        status.Spring = true;
        status.TextAlign = ContentAlignment.MiddleLeft;
        status.ForeColor = Studio.Dim;
        formatStatus.ForeColor = Studio.Dim;
        footer.Items.Add(formatStatus);
        workspace.Dock = DockStyle.Fill;
        workspace.Controls.Add(split);
        var content = new Panel { Dock = DockStyle.Fill };
        content.Controls.Add(workspace);
        BuildLoudnessPanel();
        content.Controls.Add(loudnessPanel);
        Controls.Add(content);
        Controls.Add(ribbon);
        Controls.Add(header);
        Controls.Add(transportPanel);
        Controls.Add(footer);
        BuildTransport();
        SetupMeter();
        SizeChanged += (s, e) =>
        {
            var meterHost = transport.Items.OfType<ToolStripControlHost>().FirstOrDefault(h => h.Control == levels);
            if (meterHost != null) meterHost.Visible = ClientSize.Width >= 980;
            positionClock.Width = ClientSize.Width < 980 ? 210 : 240;
            var host = transport.Items.OfType<ToolStripControlHost>().FirstOrDefault(x => x.Control ==
                                                                                          positionClock);
            if (host != null)
                host.Width = positionClock.Width;
        };
        ResumeLayout(true);
    }
    ToolStripButton Command(ToolStrip bar, string text, string glyph, Action action, bool stacked = false,
                            bool accent = false)
    {
        var b = new ToolStripButton(text, Studio.Glyph(glyph,
                                                       accent              ? Studio.Ground
                                                       : glyph == "record" ? Studio.Alert
                                                                           : Studio.Text,
                                                       stacked ? 20 : accent ? 17 : 20)) {
            ForeColor = Studio.Text,
            AutoSize = false,
            Width = stacked ? 46 : 38,
            Height = stacked ? 49 : 38,
            ImageScaling = ToolStripItemImageScaling.None,
            DisplayStyle = stacked ? ToolStripItemDisplayStyle.ImageAndText : ToolStripItemDisplayStyle.Image,
            TextImageRelation = TextImageRelation.ImageAboveText,
            Font = Studio.Small,
            ToolTipText = text,
            AccessibleName = text,
            Margin = new Padding(1, 0, 1, 0),
            Tag = glyph
        };
        if (accent)
            b.Width = 44;
        b.Click += (s, e) => Safe(action);
        bar.Items.Add(b);
        return b;
    }
    void BuildEditBar()
    {
        Command(editBar, "撤销", "undo", () => Change("undo"), true);
        Command(editBar, "重做", "redo", () => Change("redo"), true);
        editBar.Items.Add(new ToolStripSeparator());
        Command(editBar, "剪切", "cut", () => Change("cut"), true);
        Command(editBar, "复制", "copy", () => Change("copy"), true);
        Command(editBar, "粘贴", "paste", () => Change("paste"), true);
        Command(editBar, "删除", "delete", DeleteFocused, true);
        Command(editBar, "裁剪", "crop", () => Change("crop"), true);
        editBar.Items.Add(new ToolStripSeparator());
        Command(editBar, "淡入", "in", () => Change("effect", "kind", 1), true);
        Command(editBar, "淡出", "out", () => Change("effect", "kind", 2), true);
        Command(editBar, "归一化", "normalize", Normalize, true);
    }
    void SetupWorkspace()
    {
        var overviewHeader = new Panel { Dock = DockStyle.Top, Height = 31, Name = "overviewHeader",
                                         BackColor = Studio.Ground };
        executeTargets = SurfaceButton("执行移调", "pitch", Pending);
        executeTargets.Name = "executeTargets";
        executeTargets.Width = 108;
        executeTargets.Dock = DockStyle.Right;
        overviewHeader.Controls.Add(executeTargets);
        overviewHeader.Paint += (s, e) =>
        {
            Studio.Words(e.Graphics, "全局总览", Studio.Small, new Rectangle(15, 0, 120, 28), Studio.Dim);
            Studio.Words(e.Graphics, "滚轮随指针缩放 · 旋钮调音量 · 选区拖出 WAV", Studio.Small,
                         new Rectangle(150, 0,
                                       overviewHeader.Width - 165 -
                                           (executeTargets.Visible ? executeTargets.Width : 0),
                                       28),
                         Studio.Dim, ContentAlignment.MiddleRight);
        };
        overview.Height = 49;
        overview.BackColor = Color.FromArgb(26, 34, 39);
        wave.BackColor = Studio.Ground;
        navigation.Dock = DockStyle.Bottom;
        FormatStrip(navigation, 40, Studio.Bar);
        Command(navigation, "缩小", "zoomOut", () => Zoom(.5));
        Command(navigation, "放大", "zoomIn", () => Zoom(2));
        var all = new ToolStripButton("全曲");
        all.Click += (s, e) => Safe(() => Change("fit"));
        navigation.Items.Add(all);
        var selected = new ToolStripButton("选区") { Name = "fitSelection" };
        selected.Click += (s, e) => Safe(() => {
            if (B > A)
                Change("view", "start", A, "span", B - A);
        });
        navigation.Items.Add(selected);

        var amp = new ToolStripDropDownButton("振幅 1×") { Alignment = ToolStripItemAlignment.Right,
                                                           ForeColor = Studio.Text };
        foreach (var n in new[] { .25, .5, 1, 2, 4, 8, 16 })
        {
            double factor = n;
            Item(amp.DropDownItems, n + "×",
                 () =>
                 {
                     amplitude = factor;
                     amp.Text = "振幅 " + factor + "×";
                     wave.Invalidate();
                 });
        }
        FormatMenu(amp.DropDown);
        navigation.Items.Add(amp);
        var follow = new ToolStripButton("跟随播放") { Checked = true, CheckOnClick = true,
                                                       Alignment = ToolStripItemAlignment.Right,
                                                       ForeColor = Studio.Text, Tag = "follow",
                                                       ImageScaling = ToolStripItemImageScaling.None };
        Action checkMark = () => {
            var before = follow.Image;
            follow.Image = Studio.Glyph(follow.Checked ? "checked" : "unchecked", Studio.Text, 17);
            if (before != null) before.Dispose();
        };
        checkMark();
        follow.CheckedChanged += (s, e) => { followPlayhead = follow.Checked; checkMark(); };
        navigation.Items.Add(follow);
        split.Panel1.Controls.Clear();
        split.Panel1.Controls.Add(wave);
        var overviewFrame = new Panel { Name = "overviewFrame", Dock = DockStyle.Top, Height = 68,
                                        Padding = new Padding(16, 2, 16, 12), BackColor = Studio.Ground };
        overview.Dock = DockStyle.Fill;
        overview.Resize += (s, e) => Studio.ClipCorners(overview, 6);
        overviewFrame.Controls.Add(overview);
        split.Panel1.Controls.Add(overviewFrame);
        split.Panel1.Controls.Add(overviewHeader);
        split.Panel1.Controls.Add(navigation);
    }
    void SetupWelcome()
    {
        welcome.Name = "Welcome";
        welcome.Dock = DockStyle.Fill;
        welcome.BackColor = Studio.Ground;
        wave.Controls.Add(welcome);
        welcome.Paint += (s, e) =>
        {
            var g = e.Graphics;
            int w = welcome.Width, h = welcome.Height, cy = (h - 160) / 2;
            int mid = w / 2;
            Studio.Round(g, new RectangleF(mid - 30, cy - 4, 60, 60), 16, Studio.Tint, Color.Transparent);
            var saved = g.Save();
            g.TranslateTransform(mid - 18, cy + 8);
            g.ScaleTransform(1.5f, 1.5f);
            Studio.DrawGlyph(g, "wave", Studio.Mint);
            g.Restore(saved);
            Studio.Words(g, "直接从音频文件开始", Studio.Title, new Rectangle(0, cy + 68, w, 38), Studio.Text,
                         ContentAlignment.MiddleCenter);
            Studio.Words(g, "将音频拖到这里，或从电脑选择文件", Studio.Body,
                         new Rectangle(0, cy + 110, w, 23), Studio.Dim, ContentAlignment.MiddleCenter);
        };
        foreach (var b in new[] { welcomeOpen, welcomeDemo })
        {
            b.FlatStyle = FlatStyle.Flat;
            b.Cursor = Cursors.Hand;
            b.Size = new Size(115, 35);
            b.FlatAppearance.BorderColor = Studio.Edge;
            welcome.Controls.Add(b);
        }
        welcomeOpen.Text = "打开音频…";
        welcomeOpen.AccessibleName = "打开音频文件";
        welcomeOpen.BackColor = Studio.Mint;
        welcomeOpen.ForeColor = Studio.Ground;
        welcomeOpen.FlatAppearance.BorderSize = 0;
        welcomeOpen.Click += (s, e) => Safe(Open);
        welcomeDemo.Text = "打开示例";
        welcomeDemo.BackColor = Studio.Field;
        welcomeDemo.ForeColor = Studio.Text;
        welcomeDemo.Click += (s, e) => Safe(LoadDemo);
        welcome.Resize += (s, e) =>
        {
            int y = (welcome.Height - 160) / 2 + 148;
            welcomeOpen.Location = new Point(welcome.Width / 2 - 120, y);
            welcomeDemo.Location = new Point(welcome.Width / 2 + 5, y);
            welcome.Invalidate();
        };
    }
    void LoadDemo()
    {
        if (recording != null || !ConfirmDiscard())
            return;
        ResetLoudness();
        source = wrapper = "";
        originalFormat = -1;
        demoDocument = true;
        Change("demo");
        SelectFrames(3L * Rate, 6L * Rate);
    }
    string PreciseTime(long frame) {
        long us = (long)Math.Round((decimal)frame * 1000000 / Math.Max(1, Rate));
        return string.Format("{0:00}:{1:00}:{2:00}.{3:000000}", us / 3600000000L, us / 60000000 % 60,
                             us / 1000000 % 60, us % 1000000);
    }
    static string Timecode(long f, int rate)
    {
        double sec = Math.Max(0, f) / (double)Math.Max(1, rate);
        var t = TimeSpan.FromSeconds(sec);
        return string.Format("{0:00}:{1:00}:{2:00}.{3:000}", (int)t.TotalHours, t.Minutes, t.Seconds,
                             t.Milliseconds);
    }
    void DrawClock(object sender, PaintEventArgs e)
    {
        long frame = playing == null ? (branchView == null ? A : branchStart + branchCursor)
                                     : playing.Position + (branchView == null ? 0 : branchStart);
        string mode = recording != null ? "录音中"
                      : player != null  ? (player.IsPaused ? "已暂停" : "播放中")
                      : Frames == 0     ? "就绪"
                                        : "已停止";
        Studio.Words(e.Graphics, Timecode(frame, Rate), Studio.Clock,
                     new Rectangle(8, 1, positionClock.Width - 10, 35), Studio.Text);
        using (var b = new SolidBrush(recording != null ? Studio.Alert : Studio.Mint))
            e.Graphics.FillEllipse(b, 10, 43, 6, 6);
        Studio.Words(e.Graphics,
                     mode + (Frames == 0 ? ""
                             : B > A     ? " · 当前选区"
                                         : " · 从光标到末尾"),
                     Studio.Small, new Rectangle(23, 36, 187, 20), Studio.Dim);
    }
    void RefreshPresentation()
    {
        bool has = Frames > 0;
        documentName.Text = source != ""          ? Path.GetFileName(source)
                            : demoDocument && has ? "声刻 · 示例音频"
                            : has                 ? "未命名录音"
                                                  : "未打开音频";
        string format = source != "" && originalFormat >= 0 ? Runtime.Formats[originalFormat] : "PCM";
        documentInfo.Text =
            has ? Timecode(Frames, Rate) + " · " + format +
                      (source != "" && (originalFormat == 6 || originalFormat == 7 || originalFormat == 8)
                           ? " · " + Math.Round(bitrate / 1000.0) + " kbps"
                           : " · " + Rate / 1000.0 + " kHz")
                : "单文件音频编辑器";
        navigation.Items["fitSelection"].Enabled = B > A;
        if (clearSelection != null) clearSelection.Enabled = B > A;
        tools.Enabled = branchView == null;
        executeTargets.Visible = has && (analysing || st.B("analysed"));
        executeTargets.Enabled = !analysing && st.Rows("keys").Any(k => k.S("target") != "");
        foreach (ToolStripButton quick in tools.Items.OfType<ToolStripButton>())
            quick.Enabled = has && recording == null;
        if (demoDocument && has && source == "")
            Text = (st.B("dirty") ? "● " : "") + "示例音频  ·  声刻";
        writeOriginal.Enabled = saveCopy.Enabled = has;
        convertSource.Enabled = source.Length > 0 && has;
        var caption = split.Panel1.Controls["overviewHeader"];
        if (caption != null)
            caption.Visible = has;
        overview.Parent.Visible = overview.Visible = navigation.Visible = has;
        welcome.Visible = !has;
        if (!has)
            welcome.BringToFront();
        foreach (ToolStripButton b in editBar.Items.OfType<ToolStripButton>())
        {
            string key = b.Tag as string;
            b.Enabled = key == "undo"        ? st.B("undo")
                        : key == "redo"      ? st.B("redo")
                        : key == "paste"     ? st.B("clipboard")
                        : key == "normalize" ? has
                        : key == "delete"    ? A != B || focusedKey >= 0
                                             : A != B;
        }
        effectScope.Text = !has     ? "等待打开音频"
                           : A == B ? "处理整段     " + Timecode(Frames, Rate)
                                    : "处理选区     " + Timecode(B - A, Rate);
        selectionCard.BackColor = Color.FromArgb(42, 45, 51);
        effectScope.ForeColor = A == B ? Color.SandyBrown : Studio.Mint;
        formatStatus.Text = has ? Rate.ToString("N0") + " Hz   /   " + Ch + " CH" : "Windows x64";
        status.Text = has ? (A == B ? "滚轮随指针缩放，拖动波形建立选区"
                                    : "已选择 " + Timecode(B - A, Rate) + "   ·   可剪辑、试听或拖出 WAV")
                          : "就绪";
        positionClock.Invalidate();
        UpdateTransport();
    }
    void UpdateTransport()
    {
        if (branchTick != null)
            branchTick();
        int note = tone == null ? -1 : tone.Note;
        referenceStatus.Text =
            (note >= 60 && note < 72 ? Notes12[note - 60] + "4 · " +
                                           (440 * Math.Pow(2, (note - 69) / 12.0)).ToString("0.00") + " Hz"
                                     : "A4 = 440 Hz") +
            (muted ? " · 监听静音" : "");
        if (auditionButton != null)
            auditionButton.Text = playing == null ? "从光标试听" : "停止试听";
        foreach (var b in transport.Items.OfType<ToolStripButton>())
        {
            string key = b.Tag as string;
            if (key == "play")
            {
                b.ToolTipText = player == null ? "播放" : "停止播放";
            }
            if (key == "record")
            {
                b.Checked = recording != null;
                b.Enabled = branchView == null;
            }
            if (key == "loop" || key == "start")
                b.Enabled = branchView == null;
            if (key == "pause")
            {
                b.Enabled = player != null;
                b.Checked = player != null && player.IsPaused;
            }
            if (key == "stop") b.Visible = player != null || recording != null;
        }
        positionClock.Invalidate();
        if (branchView == null && followPlayhead && playing != null && !busy && recording == null &&
            Frames > 0)
        {
            long f = playing.Position;
            double start = st.N("start"), span = st.N("span");
            if (f < start || f > start + span)
            {
                st = (System.Collections.Generic.Dictionary<string, object>)Native.Call(
                    "view", "start", Math.Max(0, f - span * .15), "span", span);
                overview.Invalidate();
            }
        }
    }
}
}
