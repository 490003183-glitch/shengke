using System;
using System.IO;
using System.Linq;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;
using System.Globalization;
using System.Collections.Generic;
using D = System.Collections.Generic.Dictionary<string, object>;
namespace Shengke
{
partial class EditorForm
{
    static Color KeyColor(D key) {
        if (key.I("tonic") < 0)
            return Studio.Dim;
        double hue = (.54 + (key.I("tonic") + (key.B("minor") ? 12 : 0)) * .38196601125) % 1;
        Func<double, int> channel = shift => {
            double x = (shift + 6 * hue) % 6;
            return (int)Math.Round(240 * (1 - .62 * Math.Max(0, Math.Min(1, Math.Min(x, 4 - x)))));
        };
        return Color.FromArgb(channel(5), channel(3), channel(1));
    }
    long FrameAt(int x, bool full = false)
    {
        double a = full ? 0 : st.N("start"), len = full ? Frames : st.N("span");
        return Math.Max(
            0, Math.Min(Frames, (long)Math.Round(
                                    a + len * (full ? x : x - AxisWidth) /
                                            Math.Max(1, full ? overview.Width : wave.Width - AxisWidth))));
    }
    int Pixel(long n)
    {
        return (int)Math.Max(
            -32000,
            Math.Min(32000, AxisWidth + (n - st.N("start")) * (wave.Width - AxisWidth) / st.N("span")));
    }
    const int RulerHeight = 26;
    const int AxisWidth = 44;
    int KeyHeight
    {
        get {
            return sidebar.SelectedIndex == 2 || analysing || st.B("analysed") ||
                   st.Rows("keys").Length > 0? 30 : 0;
        }
    }
    D KeyAt(long frame)
    {
        return st.Rows("keys").FirstOrDefault(k => k.L("a") <= frame && frame < k.L("b"));
    }
    long selecting = -1;
    int dragX;
    bool panning;
    double panOrigin;
    string keyTip = "";
    void ScrollDrag() {
        if (!dragSelect || inside || !wave.Capture || busy)
            return;
        int outside = dragX < AxisWidth ? dragX - AxisWidth : Math.Max(0, dragX - wave.Width + 7);
        if (outside == 0)
            return;
        double fraction =
            Math.Max(-.08, Math.Min(.08, outside / (double)Math.Max(1, wave.Width - AxisWidth)));
        st = (D)Native.Call("pan", "delta", fraction * st.N("span"));
        selecting = FrameAt(dragX);
        wave.Invalidate();
        overview.Invalidate();
    }
    sealed class PeakCache
    {
        public long Revision = -1;
        public double Start, Span, Gain, Fade;
        public int Width;
        public float[] Data;
    }
    readonly PeakCache detailCache = new PeakCache(), overviewCache = new PeakCache();
    void DrawWave(Graphics g, Canvas canvas, bool full)
    {
        if (busy || st == null || canvas.Width <= 0)
            return;
        int w = canvas.Width, h = canvas.Height, top = full ? 0 : KeyHeight + RulerHeight;
        if (!full && Frames == 0)
        {
            TextRenderer.DrawText(g, "拖入音频文件，或点击「打开」", Font, canvas.ClientRectangle,
                                  Color.LightSteelBlue,
                                  TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
            return;
        }
        if (Frames == 0 || h <= top)
            return;
        double start = full ? 0 : st.N("start"), span = full ? Frames : st.N("span");
        int origin = full ? 0 : AxisWidth;
        int plotWidth = Math.Max(1, w - origin);
        var cache = full ? overviewCache : detailCache;
        if (cache.Data == null || cache.Revision != st.L("rev") || cache.Start != start ||
            cache.Span != span || cache.Width != plotWidth || cache.Gain != st.N("pendingDB") ||
            cache.Fade != settings.N("fade")) {
            cache.Data = new float[plotWidth * Ch * 2];
            Native.sk_peaks(start, span, plotWidth, cache.Data);
            cache.Revision = st.L("rev");
            cache.Start = start;
            cache.Span = span;
            cache.Width = plotWidth;
            cache.Gain = st.N("pendingDB");
            cache.Fade = settings.N("fade");
        }
        float[] peaks = cache.Data;
        if (!full)
        {
            using (var lane = new SolidBrush(Studio.Bar)) g.FillRectangle(lane, 0, 0, w, KeyHeight);
            if (KeyHeight > 0 && st.Rows("keys").Length == 0)
                Studio.Words(g, "Key 区间   ·   右键新建", Studio.Small,
                             new Rectangle(12, 0, w - 24, KeyHeight), Studio.Dim);
            foreach (var k in st.Rows("keys"))
            {
                int left = Pixel(k.L("a")), right = Pixel(k.L("b"));
                if (right < 0 || left > w)
                    continue;
                left = Math.Max(origin, left);
                right = Math.Min(w, right);
                var rect = new Rectangle(left + 1, 3, Math.Max(1, right - left - 2), KeyHeight - 6);
                Color accent = KeyColor(k);
                if (rect.Width < 2 || rect.Height < 2) continue;
                using (var path = Studio.Outline(rect, 4))
                using (var p = new Pen(k.L("id") == focusedKey ? Color.White : accent,
                                       k.L("id") == focusedKey ? 2 : 1)) {
                    g.SmoothingMode = SmoothingMode.AntiAlias;
                    using (var brush = new SolidBrush(Color.FromArgb(38, accent))) g.FillPath(brush, path);
                    if (k.N("confidence") < .35 && !k.B("confirmed"))
                        p.DashStyle = DashStyle.Dash;
                    g.DrawPath(p, path);
                }
                TextRenderer.DrawText(g, k.S("label") + (k.S("target") == "" ? "" : " → " + k.S("target")),
                                      Font, Rectangle.Inflate(rect, -3, 0), accent,
                                      TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis);
                if (k.B("confirmed"))
                    using (var line = new Pen(accent, 2))
                        g.DrawLine(line, left + 6, rect.Bottom - 3, Math.Min(right - 4, left + 26), rect.Bottom - 3);
            }
            g.SmoothingMode = SmoothingMode.None;
            bool samples = span < Rate * .01;
            double unit = samples ? 1 : Rate;
            double desired = span / unit / Math.Max(1, plotWidth / 108);
            var steps = new[] { .001, .002, .005, .01, .02, .05, .1,  .2,  .5,   1,   2,
                                5,    10,   15,   30,  60,  120, 300, 600, 1800, 3600 };
            double step = Math.Max(samples ? 1 : .001, steps.FirstOrDefault(s => s >= desired));
            if (desired > 3600)
                step = 3600 * Math.Ceiling(desired / 3600);
            for (double tick = Math.Ceiling(start / unit / step) * step; tick <= (start + span) / unit;
                 tick += step) {
                long frame = (long)Math.Round(tick * unit);
                int x = Pixel(frame);
                using (var grid = new Pen(Color.FromArgb(45, 52, 60))) g.DrawLine(grid, x, top - 6, x, h);
                string time = samples ? frame.ToString() : Timecode(frame, Rate);
                TextRenderer.DrawText(g, time, Studio.Small, new Point(x + 2, KeyHeight + 4),
                                      Color.LightGray);
            }
        }
        long aa = selecting >= 0 ? Math.Min(anchor, selecting) : A,
             bb = selecting >= 0 ? Math.Max(anchor, selecting) : B;
        if (bb > aa)
        {
            int a = (int)Math.Max(0, Math.Min(w, origin + (aa - start) * plotWidth / span)),
                b = (int)Math.Max(0, Math.Min(w, origin + (bb - start) * plotWidth / span));
            using (var brush = new SolidBrush(Color.FromArgb(88, 56, 132, 180)))
                g.FillRectangle(brush, a, top, Math.Max(0, b - a), h - top);
        }
        long firstSample = Math.Max(0, (long)Math.Floor(start) - 1);
        int nSamples = !full && span < plotWidth
                           ? (int)(Math.Min(Frames, (long)Math.Ceiling(start + span) + 2) - firstSample)
                           : 0;
        float[] exact = null;
        if (nSamples > 0) {
            exact = new float[nSamples * Ch * 2];
            Native.sk_peaks(firstSample, nSamples, nSamples, exact);
        }
        using (var pen = new Pen(full ? Color.FromArgb(120, 195, 195) : Color.FromArgb(100, 217, 207)))
        {
            for (int c = 0; c < (full ? 1 : Ch); c++) {
                pen.Color = full ? Color.FromArgb(76, 160, 149) : c == 0 ? Color.FromArgb(102, 207, 188) : Color.FromArgb(128, 175, 229);
                float channelH = (h - top) / (full ? 1f : Ch), mid = top + channelH * (c + .5f),
                      scale = Math.Max(1, channelH / 2 - 4) * (float)(full ? 1 : amplitude);
                g.SetClip(new RectangleF(0, top + c * channelH, w, channelH));
                g.DrawLine(Pens.SlateGray, origin, mid, w, mid);
                if (exact != null) {
                    var line = new PointF[nSamples];
                    for (int i = 0; i < nSamples; i++) {
                        var point = new PointF(Pixel(firstSample + i), mid - exact[(i * Ch + c) * 2] * scale);
                        line[i] = point;
                        if (span < 150)
                            using (var brush = new SolidBrush(pen.Color))
                                g.FillEllipse(brush, point.X - 2, point.Y - 2, 4, 4);
                    }
                    if (line.Length > 1)
                        g.DrawLines(pen, line);
                } else
                    for (int x = origin; x < w; x++) {
                        int i = ((x - origin) * Ch + c) * 2;
                        float y1 = mid - peaks[i] * scale, y2 = mid - peaks[i + 1] * scale;
                        if (full && Ch > 1) {
                            for (int ch = 1; ch < Ch; ch++) {
                                y1 = Math.Max(y1, mid - peaks[i + ch * 2] * scale);
                                y2 = Math.Min(y2, mid - peaks[i + ch * 2 + 1] * scale);
                            }
                        }
                        g.DrawLine(pen, x, y1, x, Math.Abs(y1 - y2) < 1 ? y2 + 1 : y2);
                    }
                if (!full)
                {
                    using (var axis = new SolidBrush(Studio.Bar))
                        g.FillRectangle(axis, 0, top + c * channelH, origin - 1, channelH);
                    string label = Ch == 1 ? "M" : c == 0 ? "L" : "R";
                    TextRenderer.DrawText(g, label, Font, new Point(3, (int)mid - 10), pen.Color);
                    string edge = (20 * Math.Log10(1 / amplitude)).ToString("0");
                    string half = (20 * Math.Log10(.5 / amplitude)).ToString("0");
                    string[] db = { edge, half, "−∞", half, edge };
                    for (int line = 0; line < 5; line++) {
                        float pos = top + c * channelH + 2 + line * (channelH - 18) / 4;
                        TextRenderer.DrawText(g, db[line], Studio.Small, new Point(20, (int)pos), Studio.Dim);
                    }
                }
                g.ResetClip();
            }
        }
        if (full)
        {
            int x = (int)(st.N("start") * w / Frames), width = Math.Max(2, (int)(st.N("span") * w / Frames));
            foreach (var m in st.Rows("markers")) {
                int marker = (int)(m.L("frame") * w / (double)Frames);
                using (var pen = new Pen(Color.FromArgb(105, Color.SandyBrown)))
                    g.DrawLine(pen, marker, 1, marker, h - 2);
            }
            Studio.Round(g, new RectangleF(x + .5f, .5f, Math.Min(w - 1 - x, width), h - 1), 5,
                         Color.Transparent, Color.FromArgb(156, Studio.Mint));
        }
        else
        {
            foreach (var m in st.Rows("markers"))
            {
                int x = Pixel(m.L("frame"));
                g.DrawLine(Pens.DarkOrange, x, top, x, h);
                TextRenderer.DrawText(g, m.S("name"), Font, new Point(x + 3, top + 2), Color.Orange);
            }
            if (bb > aa) {
                using (var pen = new Pen(Studio.Mint, 2)) foreach (long frame in new[] { aa, bb }) {
                    int x = Pixel(frame);
                    g.DrawLine(pen, x, top, x, h);
                    g.DrawLine(pen, x - 3, top + 3, x + 3, top + 3);
                }
            }
            if (edgeID >= 0 && requestedCursor >= 0)
                g.DrawLine(Pens.Gold, Pixel(requestedCursor), 0, Pixel(requestedCursor), h);
            int cursor = Pixel(playing == null ? aa : playing.Position);
            g.DrawLine(Pens.White, cursor, top, cursor, h);
            g.FillPolygon(Brushes.White, new[] { new Point(cursor - 4, top), new Point(cursor + 4, top),
                                                 new Point(cursor, top + 6) });
        }
    }
    void WaveEvents()
    {
        wave.Paint += (s, e) => { DrawWave(e.Graphics, wave, false); DrawVolumeEnvelope(e.Graphics); };
        overview.Paint += (s, e) => DrawWave(e.Graphics, overview, true);
        overview.MouseDown += (s, e) =>
        {
            overviewDrag = true;
            overview.Capture = true;
            Safe(() => PanOverview(e.X));
        };
        overview.MouseMove += (s, e) =>
        {
            if (overviewDrag)
                Safe(() => PanOverview(e.X));
        };
        overview.MouseUp += (s, e) =>
        {
            overviewDrag = false;
            overview.Capture = false;
        };
        wave.MouseWheel += (s, e) =>
            Safe(() =>
                 {
                     if ((ModifierKeys & Keys.Shift) != 0)
                         Change("pan", "delta", -Math.Sign(e.Delta) * st.N("span") * .15);
                     else
                         Change("zoom", "factor", Math.Pow(1.4, e.Delta / 120.0), "at", FrameAt(e.X));
                 });
        wave.MouseDown += (s, e) =>
            Safe(() =>
                 {
                     if (Frames == 0 || recording != null)
                         return;
                     wave.Focus();
                     if (BeginEnvelope(e)) return;
                     long at = FrameAt(e.X);
                     down = e.Location;
                     if (e.Y < KeyHeight)
                     {
                         if (e.X < AxisWidth)
                             return;
                         var k = KeyAt(at);
                         if (e.Button == MouseButtons.Right)
                         {
                             KeyDialog(k, at);
                             return;
                         }
                         foreach (var candidate in st.Rows("keys"))
                         {
                             bool right = Math.Abs(e.X - Pixel(candidate.L("b"))) <= 4;
                             if (right || Math.Abs(e.X - Pixel(candidate.L("a"))) <= 4)
                             {
                                 focusedKey = candidate.L("id");
                                 SelectFrames(candidate.L("a"), candidate.L("b"));
                                 edgeID = focusedKey;
                                 edgeRight = right;
                                 requestedCursor = at;
                                 wave.Capture = true;
                                 return;
                             }
                         }
                         if (k != null)
                         {
                             focusedKey = k.L("id");
                             SelectFrames(k.L("a"), k.L("b"));
                             if (e.Clicks >= 2)
                             {
                                 sidebar.SelectedIndex = 2;
                                 correction.Focus();
                             }
                         }
                         return;
                     }
                     focusedKey = -1;
                     if (e.Button == MouseButtons.Right)
                     {
                         if (B == A)
                             StartSound(at, Frames, null, null, false, false);
                         else
                             WaveMenu(e.Location);
                         return;
                     }
                     if (e.Button != MouseButtons.Left)
                         return;
                     Stop();
                     if (e.Clicks >= 2) {
                         SelectFrames(0, Frames);
                         return;
                     }
                     if ((ModifierKeys & Keys.Alt) != 0) {
                         panning = wave.Capture = true;
                         panOrigin = st.N("start");
                         return;
                     }
                     dragX = e.X;
                     dragSelect = true;
                     inside = false;
                     wave.Capture = true;
                     if (A < B && (ModifierKeys & Keys.Shift) != 0)
                         anchor = Math.Abs(at - A) < Math.Abs(at - B) ? B : A;
                     else if (A < B && Math.Abs(Pixel(A) - e.X) <= 5)
                         anchor = B;
                     else if (A < B && Math.Abs(Pixel(B) - e.X) <= 5)
                         anchor = A;
                     else if (A < at && at < B)
                     {
                         inside = true;
                         anchor = at;
                     }
                     else
                         anchor = at;
                     selecting = inside ? -1 : at;
                     wave.Invalidate();
                 });
        wave.MouseMove += (s, e) =>
            Safe(() =>
                 {
                     if (MoveEnvelope(e)) return;
                     long at = FrameAt(e.X);
                     dragX = e.X;
                     if (panning) {
                         st = (D)Native.Call("view", "start",
                                             panOrigin - (e.X - down.X) * st.N("span") /
                                                             Math.Max(1, wave.Width - AxisWidth),
                                             "span", st.N("span"));
                         wave.Invalidate();
                         overview.Invalidate();
                         return;
                     }
                     if (!dragSelect && e.Button == MouseButtons.None) {
                         var hover = e.Y < KeyHeight && e.X >= AxisWidth ? KeyAt(at) : null;
                         string tip = hover == null
                                          ? ""
                                          : hover.S("label") + " · " + hover.S("name") + Environment.NewLine +
                                                Timecode(hover.L("a"), Rate) + " – " +
                                                Timecode(hover.L("b"), Rate) + " · " +
                                                (hover.B("confirmed")
                                                     ? "已确认"
                                                     : "置信度 " + hover.N("confidence").ToString("P0")) +
                                                Environment.NewLine + "右键设置目标，拖动边界调整区间";
                         if (tip != keyTip) {
                             keyTip = tip;
                             tips.SetToolTip(wave, tip);
                         }
                     }
                     if (edgeID >= 0)
                     {
                         requestedCursor = Convert.ToInt64(
                             Native.Call("clampBoundary", "id", edgeID, "frame", at, "right", edgeRight));
                         wave.Invalidate();
                         return;
                     }
                     if (dragSelect)
                     {
                         if (inside && (Math.Abs(e.X - down.X) > SystemInformation.DragSize.Width / 2 ||
                                        Math.Abs(e.Y - down.Y) > SystemInformation.DragSize.Height / 2))
                         {
                             inside = dragSelect = false;
                             wave.Capture = false;
                             Change("flush");
                             using (var tmp = new Scratch())
                             {
                                 string path = tmp.File(FragmentName());
                                 WriteAudio(path, 0, A, B, true);
                                 var data = new DataObject();
                                 data.SetData(DataFormats.FileDrop, new[] { path });
                                 wave.DoDragDrop(data, DragDropEffects.Copy);
                             }
                             return;
                         }
                         if (!inside)
                         {
                             selecting = at;
                             wave.Invalidate();
                         }
                     }
                     else
                         wave.Cursor = e.Y < KeyHeight
                                           ? (st.Rows("keys").Any(k => Math.Abs(e.X - Pixel(k.L("a"))) <= 4 ||
                                                                       Math.Abs(e.X - Pixel(k.L("b"))) <= 4)
                                                  ? Cursors.SizeWE
                                                  : Cursors.Hand)
                                           : Cursors.IBeam;
                 });
        wave.MouseUp += (s, e) => Safe(
            () =>
            {
                if (FinishEnvelope()) return;
                wave.Capture = false;
                if (panning) {
                    panning = false;
                    return;
                }
                if (edgeID >= 0)
                {
                    long id = edgeID, at = FrameAt(e.X);
                    edgeID = -1;
                    requestedCursor = -1;
                    if (e.X != down.X)
                    {
                        Change("key", "action", "boundary", "id", id, "frame", at, "right", edgeRight);
                        var region = st.Rows("keys").FirstOrDefault(x => x.L("id") == id);
                        if (region == null)
                            return;
                        at = region.L(edgeRight ? "b" : "a");
                        if (at >= Frames)
                            return;
                        StartSound(
                            at, Math.Min(Frames, at + Rate),
                            J.Obj("mode", "direct", "steps", 0, "a", at, "b", Math.Min(Frames, at + Rate)),
                            null, false, true);
                    }
                    return;
                }
                if (dragSelect)
                {
                    dragSelect = false;
                    long at = FrameAt(e.X);
                    selecting = -1;
                    SelectFrames(anchor, inside || (Math.Abs(down.X - e.X) < 3 && anchor == FrameAt(down.X))
                                             ? anchor
                                             : at);
                    inside = false;
                }
            });
    }
    void PanOverview(int x)
    {
        double center = FrameAt(x, true);
        Change("pan", "delta", center - st.N("start") - st.N("span") / 2);
    }
    void WaveMenu(Point p)
    {
        if (waveActions == null) {
            waveActions = new ContextMenuStrip(popupMenus);
            Item(waveActions.Items, "试听选区", () => Play(false));
            Item(waveActions.Items, "剪切", () => Change("cut"));
            Item(waveActions.Items, "复制", () => Change("copy"));
            Item(waveActions.Items, "粘贴", () => Change("paste"));
            Item(waveActions.Items, "删除音频", () => Change("remove"));
            Item(waveActions.Items, "裁剪", () => Change("crop"));
            Effects(waveActions.Items);
            Item(waveActions.Items, "移调…", Transpose);
            Item(waveActions.Items, "分路…", Branches);
            FormatMenu(waveActions);
        }
        waveActions.Show(wave, p);
    }
    FlowLayoutPanel Page(string name)
    {

        var flow = new FlowLayoutPanel { Dock = DockStyle.Fill, AutoScroll = true,
                                         FlowDirection = FlowDirection.TopDown, WrapContents = false,
                                         Padding = new Padding(4, 10, 4, 8) };
        flow.Tag = "inspector";
        flow.BackColor = Studio.Surface;
        sidebar.AddPage(name, flow);
        return flow;
    }
    void AddSection(FlowLayoutPanel p, string text, string glyph = null, string detail = "")
    {
        if (glyph != null) {
            var section = new Panel { Size = new Size(230,29), Margin = new Padding(2,7,2,6),
                                      BackColor = Studio.Surface };
            section.Paint += (s,e) => {
                var saved = e.Graphics.Save();
                e.Graphics.TranslateTransform(0,8);
                e.Graphics.ScaleTransform(.60f,.60f);
                Studio.DrawGlyph(e.Graphics,glyph,Studio.Dim);
                e.Graphics.Restore(saved);
                Studio.Words(e.Graphics,text,Studio.Body,new Rectangle(21,3,125,25),Studio.Text);
                Studio.Words(e.Graphics,detail,Studio.Small,new Rectangle(147,3,81,25),Studio.Dim,ContentAlignment.MiddleRight);
                if (glyph == "branch") using (var pen = new Pen(Studio.Edge)) e.Graphics.DrawLine(pen,0,0,section.Width,0);
            };
            section.AccessibleName = text;
            p.Controls.Add(section);
            return;
        }
        var label = new Label { Text = text, AutoSize = true, Font = Studio.Strong, ForeColor = Studio.Text,
                                Margin = new Padding(2, 12, 2, 9) };
        p.Controls.Add(label);
    }
    void AddInspectorRow(FlowLayoutPanel p, string name, Control field)
    {
        var row = new Panel { Size = new Size(230, 31), Margin = new Padding(2, 1, 2, 1),
                              BackColor = Studio.Surface };
        row.Controls.Add(new Label { Text = name, ForeColor = Studio.Dim,
                                     TextAlign = ContentAlignment.MiddleLeft, Size = new Size(55, 27) });
        if (field is TextBox) {
            field.Font = Studio.Mono;
            field = new StudioInput((TextBox)field);
        }
        field.SetBounds(58, 2, 168, 25);
        row.Controls.Add(field);
        p.Controls.Add(row);
    }
    void Caption(FlowLayoutPanel p, string text)
    {
        p.Controls.Add(new Label { Text = text, AutoSize = true, Margin = new Padding(3, 8, 3, 3) });
    }
    FlowLayoutPanel Inline(FlowLayoutPanel p) {
        var row =
            new FlowLayoutPanel { Size = new Size(230, 34), WrapContents = false, Margin = new Padding(1) };
        p.Controls.Add(row);
        return row;
    }
    void Hint(FlowLayoutPanel p, string text) {
        p.Controls.Add(new Label { Text = text, AutoSize = true, MaximumSize = new Size(226, 0),
                                   Margin = new Padding(3, 4, 3, 7), ForeColor = Studio.Dim });
    }
    Button Btn(FlowLayoutPanel p, string text, Action fn) {
        var b = new StudioButton { Text = text, AutoSize = true, MinimumSize = new Size(90, 28) };
        Studio.Theme(b);
        if (p.Tag as string == "inspector")
        {
            b.AutoSize = false;
            b.Size = new Size(230, 30);
            b.Margin = new Padding(2, 3, 2, 3);
        }
        if (p.Width == 230 && p.WrapContents == false && p.FlowDirection == FlowDirection.LeftToRight) {
            b.AutoSize = false;
            b.MinimumSize = Size.Empty;
            b.Size = new Size(Math.Max(49, TextRenderer.MeasureText(text, b.Font).Width + 16), 28);
            b.Margin = new Padding(1);
        }
        b.Click += (s, e) => Safe(fn);
        p.Controls.Add(b);
        return b;
    }
    void BuildSidebar()
    {
        var p = Page("选区");
        AddSection(p, "时间选区","fit","全部声道");
        units.DropDownStyle = ComboBoxStyle.DropDownList;
        units.Items.AddRange(new[] { "时间（秒）", "样本帧" });
        units.SelectedIndex = 0;
        units.SelectedIndexChanged += (s, e) => RefreshState();
        var unitButtons = new SegmentBar(2) { Size = new Size(106, 26), Margin = new Padding(2, 0, 0, 7) };
        p.Controls.Add(unitButtons);
        unitButtons.Add("时间", () => units.SelectedIndex = 0);
        unitButtons.Add("样本", () => units.SelectedIndex = 1);
        unitButtons.SelectIndex(units.SelectedIndex);
        units.SelectedIndexChanged += (s, e) => unitButtons.SelectIndex(units.SelectedIndex);
        foreach (var box in new[] { selA, selB, length })
            box.TextAlign = HorizontalAlignment.Right;
        AddInspectorRow(p, "起点", selA);
        AddInspectorRow(p, "终点", selB);
        AddInspectorRow(p, "长度", length);
        Action setRange = () =>
        {
            long aa = ParsePosition(selA.Text), bb = ParsePosition(selB.Text);
            if (aa < 0 || bb < aa || bb > Frames)
                throw new ArgumentException("选区超出范围。");
            SelectFrames(aa, bb);
        };
        var ranges = Inline(p);
        Btn(ranges, "全选", () => SelectFrames(0, Frames));
        clearSelection = Btn(ranges, "清除选区", () => SelectFrames(A, A));
        clearSelection.Width = 67;
        var setEnds = Btn(ranges, "设置起止", setRange);
        setEnds.Margin = new Padding(23, 1, 1, 1);
        length.KeyDown += (s, e) => {
            if (e.KeyCode == Keys.Enter) {
                Safe(() => {
                    long start = ParsePosition(selA.Text), end = checked(start + ParsePosition(length.Text));
                    if (start < 0 || end < start || end > Frames)
                        throw new ArgumentException("选区超出范围。");
                    SelectFrames(start, end);
                });
                e.SuppressKeyPress = true;
            }
        };
        foreach (var box in new[] { selA, selB })
            box.KeyDown += (s, e) =>
            {
                if (e.KeyCode == Keys.Enter)
                {
                    Safe(setRange);
                    e.SuppressKeyPress = true;
                }
            };
        Hint(p, "时间支持时:分:秒.微秒，样本以帧为单位。按回车确认。");
        AddSection(p, "音量与处理","branch");
        selectionCard.BackColor = Studio.Tint;
        selectionCard.Size = new Size(230, 33);
        Studio.ClipCorners(selectionCard, 5);
        selectionCard.Resize += (s, e) => Studio.ClipCorners(selectionCard, 5);
        effectScope.ForeColor = Studio.Mint;
        effectScope.Dock = DockStyle.Fill;
        effectScope.TextAlign = ContentAlignment.MiddleLeft;
        effectScope.Padding = new Padding(10, 0, 0, 0);
        selectionCard.Controls.Add(effectScope);
        p.Controls.Add(selectionCard);
        Hint(p, "拖动波形上方的旋钮调整增益。过渡时间控制选区两端的平滑长度。");
        Hint(p, "拖出选区：WAV · 48 kHz · 24-bit · 立体声\n首尾自动加 15 ms 淡入淡出");
        var effects = Inline(p);
        Btn(effects, "静音", () => Change("effect", "kind", 4));
        Btn(effects, "倒放", () => Change("effect", "kind", 5));
        Btn(effects, "反相", () => Change("effect", "kind", 6));
        Hint(p, "音量修改可撤销 · Shift + 滚轮精调\n淡入 / 淡出需先选择范围。");
        Btn(p, "增益与过渡…",
            () =>
            {
                using (var m = new ContextMenuStrip())
                {
                    Effects(m.Items);
                    m.Items[0].PerformClick();
                }
            });
        Btn(p, "峰值归一化…", Normalize);
        AddSection(p, "导出选区");
        Btn(p, "导出选区…", ExportSelection);
        var marks = Page("标记");
        var markerHeader = Inline(marks);
        markerHeader.Controls.Add(new Label { Text = "标记列表", Font = Studio.Strong, AutoSize = false,
                        Size = new Size(134, 30), TextAlign = ContentAlignment.MiddleLeft });
        var addMark = Btn(markerHeader, "添加标记", AddMarker);
        addMark.Width = 82;
        Hint(marks, "播放时按 M 标记当前位置。\nAlt + ← / → 跳到前后标记。");
        markerCards.FlowDirection = FlowDirection.TopDown;
        markerCards.WrapContents = false;
        markerCards.AutoSize = true;
        markerCards.AutoSizeMode = AutoSizeMode.GrowAndShrink;
        markerCards.Margin = Padding.Empty;
        marks.Controls.Add(markerCards);
        Hint(marks, "临时定位标记，仅在本次编辑中使用。");
        var keys = Page("Key 识别");
        AddSection(keys, "调性识别与移调");
        keys.Controls.Add(planStatus);
        AddSection(keys, "参考音 · C4–B4");
        keys.Controls.Add(referenceStatus);
        var piano = new Canvas { Size = new Size(222, 70), BackColor = Studio.Surface };
        keys.Controls.Add(piano);
        piano.AccessibleName = "单八度参考音键盘";
        var held = -1;
        Action<int> press = key => {
            held = key;
            StartTone(key);
            piano.Invalidate();
        };
        Action release = () => {
            held = -1;
            EndTone();
            piano.Invalidate();
        };
        int[] white = { 0, 2, 4, 5, 7, 9, 11 }, black = { 1, 3, -1, 6, 8, 10 };
        Func<int, int, int> note = (x, y) =>
        {
            int w = piano.Width / 7;
            if (y < 43)
                for (int i = 0; i < 6; i++)
                    if (black[i] >= 0 && Math.Abs(x - (i + 1) * w) < 9)
                        return 60 + black[i];
            return 60 + white[Math.Max(0, Math.Min(6, x / w))];
        };
        piano.Paint += (s, e) =>
        {
            int w = piano.Width / 7;
            for (int i = 0; i < 7; i++)
            {
                Studio.Round(e.Graphics, new RectangleF(i*w+.5f, .5f, w-1, piano.Height-1), 3,
                             held == 60 + white[i] ? Studio.Mint : Color.FromArgb(225,230,232), Color.Transparent);
                Studio.Words(e.Graphics, "CDEFGAB"[i].ToString(), Font, new Rectangle(i*w, piano.Height-21,w,18),
                             Studio.Bar, ContentAlignment.MiddleCenter);
            }
            for (int i = 0; i < 6; i++)
                if (black[i] >= 0) {
                    Studio.Round(e.Graphics, new RectangleF((i+1)*w-9,0,18,43), 2,
                                 held == 60 + black[i] ? Color.SeaGreen : Studio.Ground, Color.Transparent);
                    TextRenderer.DrawText(e.Graphics, "CDEFGAB"[i] + "♯", Studio.Small,
                                          new Rectangle((i + 1) * w - 10, 24, 20, 15), Color.White,
                                          TextFormatFlags.NoPadding | TextFormatFlags.HorizontalCenter);
                }
        };
        piano.MouseDown += (s, e) => Safe(() => press(note(e.X, e.Y)));
        piano.MouseMove += (s, e) =>
        {
            if (e.Button == MouseButtons.Left && piano.ClientRectangle.Contains(e.Location))
                Safe(() => press(note(e.X, e.Y)));
        };
        piano.MouseUp += (s, e) => release();
        piano.MouseLeave += (s, e) => release();
        sidebar.SelectedIndexChanged += (s, e) => {
            release();
            PositionKnob();
            wave.Invalidate();
        };
        sidebar.PageActivated += (s, e) => {
            if (sidebar.SelectedIndex == 2)
                ShowKeys();
        };
        windowSize.DecimalPlaces = 2;
        windowSize.Increment = .5m;
        windowSize.Minimum = 1;
        windowSize.Maximum = 60;
        windowSize.Value = 15;
        minimumSize.Minimum = .5m;
        minimumSize.Maximum = 120;
        minimumSize.DecimalPlaces = 1;
        minimumSize.Value = 15;
        AddInspectorRow(keys, "窗口/秒", windowSize);
        AddInspectorRow(keys, "段长/秒", minimumSize);
        analyseButton = Btn(keys, "应用识别参数", Analyse);
        keys.Controls.Add(keyProgress);
        keys.Controls.Add(analysisStatus);
        analysisStatus.Text = "修改参数后点击应用";
        AddSection(keys, "选中区间 · 确认或修正");
        keys.Controls.Add(regionStatus);
        correction.Items.AddRange(Keys24);
        AddInspectorRow(keys, "当前 Key", correction);
        AddInspectorRow(keys, "起点/秒", keyStart);
        AddInspectorRow(keys, "终点/秒", keyEnd);
        confirmRegion = Btn(keys, "确认 Key 与区间", () => {
            long start = ParseSeconds(keyStart.Text), end = ParseSeconds(keyEnd.Text);
            Change("key", "action", "confirm", "id", focusedKey, "name", KeyInput(correction.Text), "a",
                   start, "b", end);
            SelectFrames(start, end);
        });
        auditionButton = Btn(keys, "从光标试听", () => {
            if (player != null)
                Stop();
            else
                StartSound(A, Frames, null, null, false, false);
        });
        Btn(keys, "执行移调目标", Pending);
        AddSection(keys, "调性区间");
        keyList.Size = new Size(220, 130);
        keys.Controls.Add(keyList);
        keyList.MouseClick += (s, e) => Safe(() =>
                                             {
                                                 int i = keyList.SelectedIndex;
                                                 if (i < 0)
                                                     return;
                                                 var k = st.Rows("keys")[i];
                                                 focusedKey = k.L("id");
                                                 SelectFrames(k.L("a"), k.L("b"));
                                             });
        Btn(keys, "修正 / 设置目标…",
            () => KeyDialog(st.Rows("keys").FirstOrDefault(k => k.L("id") == focusedKey), A));
        foreach (var page in new[] { p, marks, keys })
            foreach (Control c in page.Controls)
                if (c != selectionCard && !(c is Label))
                    Studio.Theme(c);
    }
    long ParsePosition(string text)
    {
        if (units.SelectedIndex == 1)
            return long.Parse(text);
        return ParseSeconds(text);
    }
    long ParseSeconds(string text) {
        decimal x = 0;
        foreach (var part in text.Split(':'))
            x = x * 60 + decimal.Parse(part);
        return checked((long)Math.Round(x * Rate));
    }
    void RefreshMarkerCards()
    {
        var rows = st.Rows("markers");
        if (displayedMarkerRate == Rate && rows.Length == displayedMarkers.Length &&
            rows.Select((m,i) => m.L("frame") == displayedMarkers[i].L("frame") &&
                                 m.S("name") == displayedMarkers[i].S("name")).All(same => same))
            return;
        displayedMarkerRate = Rate;
        displayedMarkers = rows;
        markerCards.SuspendLayout();
        try {
            while (markerCards.Controls.Count > 0) markerCards.Controls[0].Dispose();
            for (int i = 0; i < rows.Length; ++i) {
                int index = i;
                long frame = rows[i].L("frame");
                string name = rows[i].S("name");
                var card = new Panel { Size = new Size(234, 50), Margin = new Padding(2, 2, 2, 6),
                                       BackColor = Studio.TrackFill };
                card.Resize += (s,e) => Studio.ClipCorners(card, 5);
                Studio.ClipCorners(card, 5);
                card.Paint += (s,e) => {
                    using (var brush = new SolidBrush(Color.FromArgb(255,164,52)))
                        e.Graphics.FillPolygon(brush, new[] {new Point(9,17), new Point(19,17), new Point(19,32),
                                                            new Point(14,28), new Point(9,32)});
                };
                var jump = new StudioButton { Plain = true, AlignLeft = true, Text = name, AccessibleName = "跳到标记 " + name,
                                Location = new Point(22,3), Size = new Size(173,23), BackColor = Studio.TrackFill };
                var stamp = new Label { Text = PreciseTime(frame), Font = Studio.Small, ForeColor = Studio.Dim,
                                        Location = new Point(26,27), Size = new Size(158,19) };
                var more = new StudioButton { Plain = true, Text = "⋯", AccessibleName = "标记菜单",
                                              Location = new Point(199,10), Size = new Size(30,28) };
                card.Tag = index;
                if (markerActions == null) {
                    markerActions = new ContextMenuStrip(popupMenus);
                    markerActions.Opening += (sender, args) => {
                        Control owner = markerActions.SourceControl;
                        while (owner != null && owner.Parent != markerCards) owner = owner.Parent;
                        if (owner == null) { args.Cancel = true; return; }
                        selectedMarker = (int)owner.Tag;
                    };
                    Item(markerActions.Items, "重命名", () => {
                        int selected = selectedMarker;
                        var text = Fields.Ask(this,"重命名标记","名称",st.Rows("markers")[selected].S("name"));
                        if (text != null) Change("marker","index",selected,"name",text);
                    });
                    Item(markerActions.Items, "删除标记", () => Change("marker","index",selectedMarker));
                    FormatMenu(markerActions);
                }
                card.ContextMenuStrip = markerActions;
                jump.Click += (s,e) => Safe(() => SelectFrames(frame,frame));
                stamp.Click += (s,e) => jump.PerformClick();
                card.Click += (s,e) => jump.PerformClick();
                more.Click += (s,e) => markerActions.Show(more, new Point(0, more.Height));
                card.Controls.AddRange(new Control[] { jump, stamp, more });
                markerCards.Controls.Add(card);
            }
        } finally { markerCards.ResumeLayout(true); }
    }
    void AddMarker()
    {
        if (Frames == 0 || recording != null || busy)
            return;
        st = (D)Native.Call("marker", "frame", playing == null ? A : playing.Position, "name",
                            "标记 " + (st.Rows("markers").Length + 1));
        RefreshState();
    }
}
}
