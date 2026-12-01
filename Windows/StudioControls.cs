using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace Shengke {
sealed class StudioProgress : ProgressBar {
    public StudioProgress() {
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint |
                 ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
    }
    protected override void WndProc(ref Message m) {
        base.WndProc(ref m);
        if (m.Msg == 0x402 || m.Msg == 0x403 || m.Msg == 0x405) Invalidate();
    }
    protected override void OnPaint(PaintEventArgs e) {
        e.Graphics.Clear(Parent == null ? Studio.Surface : Parent.BackColor);
        float h = Math.Min(8, Height), y = (Height-h)/2f;
        Studio.Round(e.Graphics,new RectangleF(0,y,Width,h),h/2,Studio.TrackFill,Color.Transparent);
        float width = Width * (Value-Minimum)/(float)Math.Max(1,Maximum-Minimum);
        Studio.Round(e.Graphics,new RectangleF(0,y,width,h),h/2,Studio.Mint,Color.Transparent);
    }
}
sealed class StudioCheck : CheckBox {
    protected override void OnPaint(PaintEventArgs e) {
        var g = e.Graphics;
        g.Clear(Parent == null ? Studio.Surface : Parent.BackColor);
        float scale = g.DpiX / 96f, size = 14 * scale, y = (Height - size) / 2;
        Studio.Round(g,new RectangleF(1,y,size,size),4*scale,
                     !Enabled ? Studio.Field : Checked ? Studio.Blue : Studio.ActionFill, Color.Transparent);
        if (Checked) using (var pen = new Pen(Enabled ? Color.White : Studio.Dim, 1.5f*scale)) {
            g.DrawLines(pen,new[] {new PointF(3*scale,y+size*.5f),new PointF(6*scale,y+size*.75f),
                                    new PointF(12*scale,y+size*.23f)});
        }
        int left = (int)Math.Ceiling(size)+3;
        Studio.Words(g,Text,Font,new Rectangle(left,0,Math.Max(1,Width-left),Height),Enabled ? Studio.Text : Studio.Dim);
        if (Focused && ShowFocusCues)
            ControlPaint.DrawFocusRectangle(g,new Rectangle(0,0,Width,Height),Studio.Dim,BackColor);
    }
}

// The flow panel retains native wheel, focus and keyboard scrolling. Its scrollbar is presented
// in the same narrow gutter as the Mac inspector, without taking space from the fields.
sealed class StudioScrollFrame : Panel {
    readonly ScrollableControl page;
    readonly Canvas rail = new Canvas { Width = 12, TabStop = false, AccessibleRole = AccessibleRole.ScrollBar,
                                        AccessibleName = "垂直滚动条", Cursor = Cursors.Default };
    bool arranging;
    int grab;
    public StudioScrollFrame(ScrollableControl content) {
        page = content;
        page.Dock = DockStyle.None;
        rail.BackColor = page.BackColor;
        Controls.Add(page);
        Controls.Add(rail);
        rail.BringToFront();
        page.Layout += (s,e) => Arrange();
        page.Scroll += (s,e) => rail.Invalidate();
        page.MouseWheel += (s,e) => rail.Invalidate();
        rail.Paint += (s,e) => {
            var thumb = Thumb();
            Studio.Round(e.Graphics, thumb, thumb.Width/2f, Color.FromArgb(119,121,127), Color.Transparent);
        };
        rail.MouseDown += (s,e) => {
            if (e.Button != MouseButtons.Left) return;
            var thumb = Thumb();
            if (!thumb.Contains(e.Location)) {
                ScrollTo(-page.AutoScrollPosition.Y + (e.Y < thumb.Top ? -page.ClientSize.Height : page.ClientSize.Height));
                return;
            }
            grab = e.Y - thumb.Top;
            rail.Capture = true;
        };
        rail.MouseMove += (s,e) => {
            if (rail.Capture) ScrollTo((int)Math.Round((e.Y-grab) * (double)Range() / Math.Max(1, rail.Height-Thumb().Height)));
        };
        rail.MouseUp += (s,e) => rail.Capture = false;
        rail.MouseWheel += (s,e) => ScrollTo(-page.AutoScrollPosition.Y - e.Delta / 120 * 48);
    }
    int Range() { return Math.Max(0, page.DisplayRectangle.Height - page.ClientSize.Height); }
    Rectangle Thumb() {
        int h = Math.Min(rail.Height, Math.Max(20, rail.Height * page.ClientSize.Height / Math.Max(1,page.DisplayRectangle.Height)));
        int y = (int)Math.Round((rail.Height-h) * (double)(-page.AutoScrollPosition.Y) / Math.Max(1, Range()));
        return new Rectangle(2,y,Math.Max(1,rail.Width-4),h);
    }
    void ScrollTo(int y) {
        page.AutoScrollPosition = new Point(0, Math.Max(0,Math.Min(Range(),y)));
        rail.Invalidate();
    }
    void Arrange() {
        if (arranging || page == null || ClientSize.Width <= 0) return;
        arranging = true;
        try {
            // Let WinForms decide whether the native bar is needed at this viewport height.
            int w = ClientSize.Width, h = ClientSize.Height;
            page.SetBounds(0,0,w + (page.VerticalScroll.Visible ? SystemInformation.VerticalScrollBarWidth-rail.Width : 0),h);
            bool show = page.VerticalScroll.Visible;
            page.Width = w + (show ? SystemInformation.VerticalScrollBarWidth-rail.Width : 0);
            rail.SetBounds(w-rail.Width,0,rail.Width,h);
            rail.Visible = show;
            rail.Invalidate();
        } finally { arranging = false; }
    }
    protected override void OnLayout(LayoutEventArgs e) { base.OnLayout(e); Arrange(); }
}

sealed class SegmentBar : TableLayoutPanel {
    public Button SelectedButton;
    public SegmentBar(int count) {
        RowCount = 1;
        ColumnCount = count;
        Padding = Margin = Padding.Empty;
        BackColor = Studio.Surface;
        DoubleBuffered = true;
        for (int i = 0; i < count; ++i)
            ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f / count));
    }
    public Button Add(string name, Action select) {
        var b = new StudioButton { Text = name, Margin = Padding.Empty, Dock = DockStyle.Fill,
                                   AccessibleRole = AccessibleRole.PageTab };
        Controls.Add(b, Controls.Count, 0);
        b.Click += (s, e) => select();
        b.KeyDown += (s, e) => {
            if (e.KeyCode != Keys.Left && e.KeyCode != Keys.Right) return;
            int to = (GetColumn(b) + (e.KeyCode == Keys.Right ? 1 : -1) + ColumnCount) % ColumnCount;
            var next = (Button)GetControlFromPosition(to, 0);
            next.Focus();
            next.PerformClick();
            e.SuppressKeyPress = true;
        };
        return b;
    }
    public void SelectIndex(int index) {
        SelectedButton = GetControlFromPosition(index, 0) as Button;
        foreach (Control child in Controls) child.Invalidate();
    }
    public void PaintTrack(Graphics g) {
        g.Clear(BackColor);
        Studio.Round(g, new RectangleF(.5f, 1, Width - 1, Height - 2), 6 * g.DpiX / 96f,
                     Studio.TrackFill, Color.Transparent);
        using (var pen = new Pen(Studio.Edge))
            foreach (Control c in Controls)
                if (c.Left > 0 && c != SelectedButton)
                    g.DrawLine(pen, c.Left, Height / 4, c.Left, Height * 3 / 4);
    }
    protected override void OnPaintBackground(PaintEventArgs e) { PaintTrack(e.Graphics); }
}

// Keep the native edit control for input methods, selection, shortcuts and accessibility.
sealed class StudioInput : Panel {
    readonly TextBox edit;
    public StudioInput(TextBox field) {
        edit = field;
        BackColor = Studio.InputFill;
        field.BorderStyle = BorderStyle.None;
        field.BackColor = BackColor;
        field.ForeColor = Studio.Text;
        Controls.Add(field);
        TabStop = false;
        Height = field.PreferredHeight + 8;
        DoubleBuffered = true;
        field.GotFocus += (s, e) => Invalidate();
        field.LostFocus += (s, e) => Invalidate();
    }
    protected override void OnLayout(LayoutEventArgs e) {
        base.OnLayout(e);
        if (edit == null) return;
        int pad = Math.Max(5, Font.Height / 3);
        edit.SetBounds(pad, Math.Max(1, (Height - edit.PreferredHeight) / 2), Math.Max(1, Width - pad * 2),
                       edit.PreferredHeight);
    }
    protected override void OnPaint(PaintEventArgs e) {
        e.Graphics.Clear(Parent == null ? Studio.Surface : Parent.BackColor);
        Studio.Round(e.Graphics, new RectangleF(.5f, .5f, Width - 1, Height - 1), 5 * e.Graphics.DpiX / 96f,
                     BackColor, ContainsFocus ? Studio.Blue : Studio.TrackFill);
    }
    protected override void OnMouseDown(MouseEventArgs e) { base.OnMouseDown(e); edit.Focus(); }
}

sealed class StudioChoice : ComboBox {
    [DllImport("user32.dll")] static extern IntPtr FindWindowEx(IntPtr parent, IntPtr after, string type, string title);
    [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr window, int command);
    public StudioChoice() {
        FlatStyle = FlatStyle.Flat;
        ForeColor = Studio.Text;
        BackColor = Studio.InputFill;
    }
    protected override void OnResize(EventArgs e) { base.OnResize(e); Studio.ClipCorners(this, 5); }
    void SyncEdit() {
        if (!IsHandleCreated || DropDownStyle != ComboBoxStyle.DropDown) return;
        IntPtr edit = FindWindowEx(Handle, IntPtr.Zero, "Edit", null);
        if (edit != IntPtr.Zero) ShowWindow(edit, Enabled ? 5 : 0);
        Invalidate();
    }
    protected override void OnHandleCreated(EventArgs e) { base.OnHandleCreated(e); SyncEdit(); }
    protected override void OnEnabledChanged(EventArgs e) { base.OnEnabledChanged(e); SyncEdit(); }
    protected override void WndProc(ref Message m) {
        base.WndProc(ref m);
        if (m.Msg != 0x000f && m.Msg != 0x0318) return; // WM_PAINT, WM_PRINTCLIENT
        if (!IsHandleCreated || Width < 4) return;
        using (var g = m.Msg == 0x0318 && m.WParam != IntPtr.Zero ? Graphics.FromHdc(m.WParam) : CreateGraphics()) {
            float s = g.DpiX / 96f;
            int arrowWidth = SystemInformation.VerticalScrollBarWidth;
            Color fill = Enabled ? Studio.TrackFill : Studio.Field;
            if (DropDownStyle == ComboBoxStyle.DropDownList || !Enabled) {
                g.Clear(fill);
                Studio.Words(g, Text, Font, new Rectangle(7, 0, Math.Max(1, Width - arrowWidth - 11), Height),
                             Enabled ? ForeColor : Studio.Dim);
            }
            using (var brush = new SolidBrush(fill)) g.FillRectangle(brush, Width - arrowWidth - 1, 0, arrowWidth + 1, Height);
            using (var pen = new Pen(Enabled ? Studio.Text : Studio.Dim, 1.3f * s)) {
                float x = Width - arrowWidth / 2f - 1, y = Height / 2f;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.DrawLines(pen, new[] { new PointF(x - 3*s, y - s), new PointF(x, y + 2*s), new PointF(x + 3*s, y - s) });
            }
            Studio.Round(g, new RectangleF(.5f, .5f, Width - 1, Height - 1), 5*s, Color.Transparent,
                         ContainsFocus ? Studio.Blue : Studio.Edge);
        }
    }
}
sealed class PlanSummary : TextBox {
    public PlanSummary() {
        Multiline = ReadOnly = WordWrap = true;
        BorderStyle = BorderStyle.None;
        ForeColor = Studio.Dim;
        BackColor = Studio.Surface;
        Height = 74;
    }
    void UpdateBar() {
        if (Width < 10) return;
        int lines = TextRenderer.MeasureText(Text, Font, new Size(Width-4,int.MaxValue),
            TextFormatFlags.WordBreak | TextFormatFlags.TextBoxControl | TextFormatFlags.NoPadding).Height;
        var bars = lines > Height-4 ? ScrollBars.Vertical : ScrollBars.None;
        if (ScrollBars != bars) ScrollBars = bars;
    }
    protected override void OnTextChanged(EventArgs e) { base.OnTextChanged(e); UpdateBar(); }
    protected override void OnResize(EventArgs e) { base.OnResize(e); UpdateBar(); }
}

sealed class StudioNumber : NumericUpDown {
    public StudioNumber() {
        BorderStyle = BorderStyle.None;
        BackColor = Studio.InputFill;
        ForeColor = Studio.Text;
        foreach (Control child in Controls) {
            if (child is TextBox) continue;
            child.Paint += (s, e) => {
                var g = e.Graphics;
                g.Clear(Studio.TrackFill);
                g.SmoothingMode = SmoothingMode.AntiAlias;
                float mid = child.Width / 2f, h = child.Height;
                using (var pen = new Pen(Enabled ? Studio.Text : Studio.Dim, 1.3f)) {
                    foreach (int sign in new[] { -1, 1 }) {
                        float y = h * (sign < 0 ? .30f : .70f);
                        g.DrawLines(pen, new[] { new PointF(mid-3,y-sign), new PointF(mid,y+sign*2), new PointF(mid+3,y-sign) });
                    }
                }
            };
        }
    }
    protected override void OnResize(EventArgs e) { base.OnResize(e); Studio.ClipCorners(this, 4); }
}

// Draw over the native trackbar's custom-draw notification; the native thumb still handles input.
sealed class StudioSlider : TrackBar {
    [StructLayout(LayoutKind.Sequential)]
    struct Header { public IntPtr window, id; public int code; }
    [StructLayout(LayoutKind.Sequential)]
    struct Draw { public Header header; public int stage; public IntPtr dc; }
    [StructLayout(LayoutKind.Sequential)]
    struct NativeRect { public int left, top, right, bottom; }
    [DllImport("user32.dll")]
    static extern IntPtr SendMessage(IntPtr window, int message, IntPtr wParam, out NativeRect rect);
    protected override void WndProc(ref Message m) {
        if (m.Msg == 0x204e && m.LParam != IntPtr.Zero) { // reflected WM_NOTIFY
            var header = (Header)Marshal.PtrToStructure(m.LParam, typeof(Header));
            if (header.code == -12) { // NM_CUSTOMDRAW
                var draw = (Draw)Marshal.PtrToStructure(m.LParam, typeof(Draw));
                if (draw.stage == 1 && Orientation == Orientation.Horizontal) {
                    NativeRect thumb, channel;
                    SendMessage(Handle, 0x419, IntPtr.Zero, out thumb);
                    SendMessage(Handle, 0x41a, IntPtr.Zero, out channel);
                    using (var g = Graphics.FromHdc(draw.dc)) {
                        float s = g.DpiX / 96f, y = ClientSize.Height / 2f, x = (thumb.left + thumb.right) / 2f;
                        float left = channel.left, width = Math.Max(1, channel.right - left);
                        g.Clear(BackColor);
                        Studio.Round(g, new RectangleF(left,y-3*s,width,6*s), 3*s, Studio.ActionFill, Color.Transparent);
                        Studio.Round(g, new RectangleF(left,y-3*s,Math.Max(0,x-left),6*s), 3*s, Studio.Mint, Color.Transparent);
                        Studio.Round(g, new RectangleF(x-8*s,y-7*s,16*s,14*s), 7*s, Enabled ? Color.White : Studio.Dim,
                                     Focused && ShowFocusCues ? Studio.Blue : Color.Transparent);
                    }
                    m.Result = new IntPtr(4); // CDRF_SKIPDEFAULT
                    return;
                }
            }
        }
        base.WndProc(ref m);
    }
}

sealed class TrackCard : GroupBox {
    public TrackCard() {
        SetStyle(ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        Padding = new Padding(10, 4, 10, 6);
    }
    protected override void OnPaint(PaintEventArgs e) {
        e.Graphics.Clear(Parent == null ? Studio.Ground : Parent.BackColor);
        Studio.Round(e.Graphics, new RectangleF(.5f,.5f,Width-1,Height-1), 8 * e.Graphics.DpiX / 96f,
                     Studio.Surface, Color.Transparent);
        Studio.Words(e.Graphics, Text, Studio.Strong, new Rectangle(12,0,Width-24,Font.Height+5), Studio.Text);
    }
}
}
