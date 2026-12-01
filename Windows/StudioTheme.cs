using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;
using System.Collections.Generic;

namespace Shengke
{
static class Studio
{
    public static readonly Color Ground = Color.FromArgb(19, 23, 28), Surface = Color.FromArgb(33, 37, 44),
                                 Bar = Color.FromArgb(28, 32, 38), Field = Color.FromArgb(44, 50, 58),
                                 Edge = Color.FromArgb(58, 65, 75), Text = Color.FromArgb(228, 234, 239),
                                 Dim = Color.FromArgb(166, 177, 188), Mint = Color.FromArgb(102, 222, 189),
                                 Tint = Color.FromArgb(40, 70, 65), Alert = Color.FromArgb(242, 125, 130);
    public static readonly Color ActionFill = Color.FromArgb(73, 76, 83), TrackFill = Color.FromArgb(48, 51, 58),
                                 InputFill = Color.FromArgb(25, 25, 29), Blue = Color.FromArgb(12, 124, 243);
    public static readonly Font Small = new Font("Microsoft YaHei UI", 8.25f),
                                Body = new Font("Microsoft YaHei UI", 9f),
                                Strong = new Font("Microsoft YaHei UI", 10f, FontStyle.Bold),
                                Title = new Font("Microsoft YaHei UI", 17f, FontStyle.Bold),
                                Brand = new Font("Microsoft YaHei UI", 13f, FontStyle.Bold),
                                BrandCaption = new Font("Segoe UI", 6.5f, FontStyle.Bold),
                                Mono = new Font("Consolas", 10f), Clock = new Font("Segoe UI Light", 16f);
    public static readonly StudioRenderer Renderer = new StudioRenderer();
    [System.Runtime.InteropServices.DllImport("dwmapi.dll")]
    static extern int DwmSetWindowAttribute(IntPtr window, int attribute, ref int value, int size);
    public static void DarkCaption(Form f)
    {
        Action apply = () =>
        {
            int value = 1;
            try
            {
                DwmSetWindowAttribute(f.Handle, 20, ref value, 4);
            }
            catch (DllNotFoundException)
            {
            }
        };
        if (f.IsHandleCreated)
            apply();
        else
            f.HandleCreated += (s, e) => apply();
    }
    public static GraphicsPath Outline(RectangleF rect, float radius)
    {
        var p = new GraphicsPath();
        float d = Math.Max(1, Math.Min(2 * radius, Math.Min(rect.Width, rect.Height)));
        p.AddArc(rect.Left, rect.Top, d, d, 180, 90);
        p.AddArc(rect.Right - d, rect.Top, d, d, 270, 90);
        p.AddArc(rect.Right - d, rect.Bottom - d, d, d, 0, 90);
        p.AddArc(rect.Left, rect.Bottom - d, d, d, 90, 90);
        p.CloseFigure();
        return p;
    }
    public static void Round(Graphics g, RectangleF rect, float radius, Color fill, Color stroke)
    {
        if (rect.Width < 1 || rect.Height < 1)
            return;
        using (var p = Outline(rect, radius))
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            if (fill.A > 0)
                using (var b = new SolidBrush(fill)) g.FillPath(b, p);
            if (stroke.A > 0)
                using (var pen = new Pen(stroke)) g.DrawPath(pen, p);
        }
    }
    public static void ClipCorners(Control control, int radius)
    {
        if (control.Width < 2 || control.Height < 2) return;
        var previous = control.Region;
        using (var path = Outline(new Rectangle(0, 0, control.Width, control.Height), radius))
            control.Region = new Region(path);
        if (previous != null) previous.Dispose();
    }
    public static void Words(Graphics g, string text, Font font, Rectangle bounds, Color ink,
                             ContentAlignment align = ContentAlignment.MiddleLeft)
    {
        var flags = TextFormatFlags.NoPrefix | TextFormatFlags.NoPadding | TextFormatFlags.SingleLine |
                    TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis;
        if (align == ContentAlignment.MiddleCenter)
            flags |= TextFormatFlags.HorizontalCenter;
        if (align == ContentAlignment.MiddleRight)
            flags |= TextFormatFlags.Right;
        TextRenderer.DrawText(g, text, font, bounds, ink, flags);
    }
    public static void Theme(Control c)
    {
        if (c is StudioButton || c is StudioChoice || c is StudioNumber || c is StudioInput || c is SegmentBar || c is PlanSummary)
            return;
        if (c is TextBoxBase || c is ListBox || c is ComboBox || c is NumericUpDown)
        {
            c.BackColor = Field;
            c.ForeColor = Text;
            if (c is TextBox)
                ((TextBox)c).BorderStyle = BorderStyle.FixedSingle;
            if (c is ListBox)
                ((ListBox)c).BorderStyle = BorderStyle.FixedSingle;
            if (c is ComboBox)
                ((ComboBox)c).FlatStyle = FlatStyle.Flat;
        }
        else if (c is Label || c is GroupBox || c is CheckBox)
        {
            c.ForeColor = Text;
        }
        else if (!(c is Canvas) && !(c is ToolStrip) && !(c is TrackBar))
        {
            c.BackColor = Surface;
            c.ForeColor = Text;
        }
        if (c is NumericUpDown || c is ComboBox)
            return;
        foreach (Control child in c.Controls)
            Theme(child);
    }
    public static Bitmap Glyph(string kind, Color ink, int size = 24)
    {
        Bitmap img = new Bitmap(size, size);
        using (var g = Graphics.FromImage(img))
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.ScaleTransform(size / 24f, size / 24f);
            DrawGlyph(g, kind, ink);
        }
        return img;
    }
    public static void DrawGlyph(Graphics g, string id, Color ink)
    {
        using (var p = new Pen(ink, 1.55f)) using (var b = new SolidBrush(ink))
        {
            p.StartCap = p.EndCap = LineCap.Round;
            p.LineJoin = LineJoin.Round;
            Action<float, float, float, float> line = (a, y, c, z) => g.DrawLine(p, a, y, c, z);
            Action<float[]> path = xy =>
            {
                var pts = new PointF[xy.Length / 2];
                for (int i = 0; i < pts.Length; i++)
                    pts[i] = new PointF(xy[i * 2], xy[i * 2 + 1]);
                g.DrawLines(p, pts);
            };
            switch (id)
            {
            case "wave":
                for (int i = 0; i < 7; i++)
                {
                    int h = new[] { 3, 6, 10, 6, 9, 5, 2 }[i];
                    line(3 + i * 3, 12 - h, 3 + i * 3, 12 + h);
                }
                break;
            case "open":
                path(new float[] { 3, 19, 3, 6, 9, 6, 11, 8, 20, 8, 20, 10 });
                path(new float[] { 3, 19, 6, 11, 22, 11, 19, 19, 3, 19 });
                break;
            case "save":
                g.DrawEllipse(p, 3, 3, 18, 18);
                path(new float[] { 7.5f, 12, 11, 15.5f, 17, 8.5f });
                break;
            case "copy":
                g.DrawRectangle(p, 8, 8, 12, 13);
                path(new float[] { 5, 16, 3, 16, 3, 3, 15, 3, 15, 5 });
                break;
            case "convert":
                g.DrawArc(p, 4, 4, 16, 16, 195, 135);
                g.DrawArc(p, 4, 4, 16, 16, 15, 135);
                path(new float[] { 20, 3, 20, 8, 15, 8 });
                path(new float[] { 4, 21, 4, 16, 9, 16 });
                break;
            case "undo":
            case "redo": {
                var s = g.Save();
                if (id == "redo")
                {
                    g.TranslateTransform(24, 0);
                    g.ScaleTransform(-1, 1);
                }
                path(new float[] { 9, 4, 3, 10, 9, 15 });
                line(4, 10, 13, 10);
                g.DrawArc(p, 8, 10, 12, 14, 270, 150);
                g.Restore(s);
                break;
            }
            case "cut":
                g.DrawEllipse(p, 3, 15, 6, 6);
                g.DrawEllipse(p, 15, 15, 6, 6);
                line(4, 3, 17, 16);
                line(20, 3, 7, 16);
                break;
            case "paste":
                g.DrawRectangle(p, 5, 5, 14, 16);
                g.DrawRectangle(p, 9, 3, 6, 4);
                line(9, 12, 15, 12);
                line(9, 16, 14, 16);
                break;
            case "delete":
                path(new float[] { 2, 12, 8, 5, 21, 5, 21, 19, 8, 19, 2, 12 });
                line(10, 9, 16, 15);
                line(16, 9, 10, 15);
                break;
            case "crop":
                path(new float[] { 6, 2, 6, 18, 22, 18 });
                path(new float[] { 2, 6, 18, 6, 18, 22 });
                break;
            case "in":
            case "out":
                path(new float[] {3,4,3,20,21,20});
                if (id == "in") path(new float[] {6,16,11,12,14,14,21,6});
                else path(new float[] {6,7,11,12,14,10,21,16});
                break;
            case "normalize":
                line(3, 3, 21, 3);
                line(3, 21, 21, 21);
                path(new float[] { 2, 12, 6, 12, 8, 8, 10, 16, 13, 6, 16, 15, 18, 12, 22, 12 });
                break;
            case "key":
                g.DrawRectangle(p, 3, 5, 18, 15);
                line(9, 13, 9, 20);
                line(15, 13, 15, 20);
                g.FillRectangle(b, 7, 5, 3, 8);
                g.FillRectangle(b, 14, 5, 3, 8);
                break;
            case "pitch":
                line(7, 5, 7, 20);
                path(new float[] { 3, 9, 7, 5, 11, 9 });
                line(17, 4, 17, 19);
                path(new float[] { 13, 15, 17, 19, 21, 15 });
                break;
            case "branch":
                for (int i = 0; i < 3; i++) {
                    int x = i == 1 ? 7 : 15, y = 5 + i*7;
                    line(3,y,x-2,y); line(x+2,y,21,y);
                    g.DrawEllipse(p,x-2,y-2,4,4);
                }
                break;
            case "zoomIn":
            case "zoomOut":
                g.DrawEllipse(p, 4, 3, 12, 12);
                line(15,14,21,20); line(7,9,13,9);
                if (id == "zoomIn") line(10,6,10,12);
                break;
            case "checked":
            case "unchecked":
                Round(g, new RectangleF(1,1,21,21), 5, id == "checked" ? Blue : TrackFill, Color.Transparent);
                if (id == "checked") path(new float[] {5,12,10,17,18,6});
                break;
            case "start":
                line(5, 5, 5, 19);
                g.FillPolygon(b, new[] { new Point(18, 4), new Point(7, 12), new Point(18, 20) });
                break;
            case "play":
                g.FillPolygon(b, new[] { new Point(6, 3), new Point(21, 12), new Point(6, 21) });
                break;
            case "pause":
                g.FillRectangle(b, 5, 4, 5, 16);
                g.FillRectangle(b, 14, 4, 5, 16);
                break;
            case "stop":
                g.FillRectangle(b, 5, 5, 14, 14);
                break;
            case "record":
                g.DrawEllipse(p, 3, 3, 18, 18);
                g.FillEllipse(b, 7, 7, 10, 10);
                break;
            case "loop":
                path(new float[] { 4, 13, 4, 7, 19, 7, 16, 4 });
                path(new float[] { 20, 11, 20, 17, 5, 17, 8, 20 });
                break;
            case "volume":
                path(new float[] { 3, 10, 7, 10, 12, 5, 12, 19, 7, 14, 3, 14, 3, 10 });
                g.DrawArc(p, 9, 6, 10, 12, 310, 100);
                g.DrawArc(p, 9, 3, 14, 18, 310, 100);
                break;
            case "plus":
                line(5, 12, 19, 12);
                line(12, 5, 12, 19);
                break;
            case "minus":
                line(5, 12, 19, 12);
                break;
            case "fit":
                path(new float[] { 3, 8, 3, 4, 8, 4 });
                path(new float[] { 16, 4, 21, 4, 21, 8 });
                path(new float[] { 21, 16, 21, 20, 16, 20 });
                path(new float[] { 8, 20, 3, 20, 3, 16 });
                line(7, 12, 17, 12);
                break;
            case "notes":
                g.DrawEllipse(p, 3, 3, 18, 18);
                line(12, 7, 12, 13);
                g.FillEllipse(b, 11, 15.5f, 2, 2);
                break;
            }
        }
    }
}
sealed class StudioRenderer : ToolStripProfessionalRenderer
{
    public StudioRenderer()
    {
        RoundedEdges = false;
    }
    protected override void OnRenderToolStripBackground(ToolStripRenderEventArgs e)
    {
        e.Graphics.Clear(e.ToolStrip.BackColor);
    }
    protected override void OnRenderToolStripBorder(ToolStripRenderEventArgs e)
    {
        using (var p = new Pen(Studio.Edge))
            e.Graphics.DrawLine(p, 0, e.ToolStrip.Height - 1, e.ToolStrip.Width, e.ToolStrip.Height - 1);
    }
    protected override void OnRenderButtonBackground(ToolStripItemRenderEventArgs e)
    {
        var b = e.Item as ToolStripButton;
        bool active = b != null && b.Checked && e.Item.Tag as string != "follow";
        bool play = e.Item.Tag as string == "play", quick = e.ToolStrip.Name == "quickTools";
        Color fill = play ? Studio.Mint : quick ? Studio.TrackFill : active ? Studio.Tint : Color.Transparent;
        if (e.Item.Enabled && (e.Item.Pressed || e.Item.Selected))
            fill = play ? ControlPaint.Light(Studio.Mint, .2f) : e.Item.Pressed ? Studio.ActionFill : Studio.Field;
        float scale = e.Graphics.DpiX / 96f;
        Studio.Round(e.Graphics, new RectangleF(.5f, 1, e.Item.Width - 1, e.Item.Height - 2),
                     (play ? 9 : quick ? 6 : 5) * scale, fill, Color.Transparent);
    }
    protected override void OnRenderMenuItemBackground(ToolStripItemRenderEventArgs e)
    {
        if (e.Item.Selected || e.Item.Pressed)
            Studio.Round(e.Graphics, new RectangleF(1, 1, e.Item.Width - 3, e.Item.Height - 2), 4,
                         Studio.Field, Color.Transparent);
    }
    protected override void OnRenderDropDownButtonBackground(ToolStripItemRenderEventArgs e)
    {
        if (e.Item.Enabled && (e.Item.Pressed || e.Item.Selected))
            Studio.Round(e.Graphics, new RectangleF(1, 2, e.Item.Width - 2, e.Item.Height - 4),
                         5 * e.Graphics.DpiX / 96f, e.Item.Pressed ? Studio.ActionFill : Studio.Field,
                         Color.Transparent);
    }
    protected override void OnRenderSeparator(ToolStripSeparatorRenderEventArgs e)
    {
        using (var p = new Pen(Studio.Edge))
        {
            if (e.Vertical)
                e.Graphics.DrawLine(p, e.Item.Width / 2, 8, e.Item.Width / 2, e.Item.Height - 8);
            else
                e.Graphics.DrawLine(p, 6, e.Item.Height / 2, e.Item.Width - 6, e.Item.Height / 2);
        }
    }
    protected override void OnRenderArrow(ToolStripArrowRenderEventArgs e)
    {
        e.ArrowColor = Studio.Dim;
        base.OnRenderArrow(e);
    }
    protected override void OnRenderImageMargin(ToolStripRenderEventArgs e) {}
    protected override void OnRenderItemText(ToolStripItemTextRenderEventArgs e)
    {
        e.TextColor = e.Item.Enabled ? e.Item.ForeColor : Color.FromArgb(118, 129, 140);
        base.OnRenderItemText(e);
    }
}
sealed class StudioButton : Button
{
    bool hover, pressed;
    public bool Primary, Plain, AlignLeft;
    sealed class AccessibleButton : ButtonBase.ButtonBaseAccessibleObject {
        readonly StudioButton button;
        public AccessibleButton(StudioButton owner) : base(owner) { button = owner; }
        public override void DoDefaultAction() { button.PerformClick(); }
        public override AccessibleStates State {
            get {
                var bar = button.Parent as SegmentBar;
                if (bar == null) return base.State;
                return base.State | AccessibleStates.Selectable |
                       (bar.SelectedButton == button ? AccessibleStates.Selected : AccessibleStates.None);
            }
        }
    }
    protected override AccessibleObject CreateAccessibilityInstance() {
        return Parent is SegmentBar ? new AccessibleButton(this) : base.CreateAccessibilityInstance();
    }
    protected override bool IsInputKey(Keys keyData) {
        if (Parent is SegmentBar && (keyData == Keys.Left || keyData == Keys.Right)) return true;
        return base.IsInputKey(keyData);
    }
    public StudioButton()
    {
        FlatStyle = FlatStyle.Flat;
        FlatAppearance.BorderSize = 0;
        UseVisualStyleBackColor = false;
        BackColor = Studio.ActionFill;
        ForeColor = Studio.Text;
        Cursor = Cursors.Hand;
        SetStyle(ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw,
                 true);
    }
    protected override void OnMouseEnter(EventArgs e)
    {
        base.OnMouseEnter(e);
        hover = true;
        Invalidate();
    }
    protected override void OnMouseLeave(EventArgs e)
    {
        base.OnMouseLeave(e);
        hover = false;
        pressed = false;
        Invalidate();
    }
    protected override void OnMouseDown(MouseEventArgs e)
    {
        base.OnMouseDown(e);
        pressed = true;
        Invalidate();
    }
    protected override void OnMouseUp(MouseEventArgs e)
    {
        base.OnMouseUp(e);
        pressed = false;
        Invalidate();
    }
    protected override void OnPaint(PaintEventArgs e)
    {
        var segment = Parent as SegmentBar;
        Color background = Parent == null ? Studio.Surface : Parent.BackColor;
        bool selected = segment != null && segment.SelectedButton == this;
        Color fill = Primary ? Studio.Mint : selected ? Studio.Blue : segment != null || Plain ? Color.Transparent : BackColor;
        if (!Enabled) fill = fill.A == 0 ? fill : Studio.TrackFill;
        else if (pressed || hover) fill = fill.A == 0 ? Studio.Field : ControlPaint.Light(fill, pressed ? .25f : .10f);
        if (segment != null) {
            var s = e.Graphics.Save();
            e.Graphics.TranslateTransform(-Left, -Top);
            segment.PaintTrack(e.Graphics);
            e.Graphics.Restore(s);
        } else e.Graphics.Clear(background);
        float scale = e.Graphics.DpiX / 96f;
        Studio.Round(e.Graphics, new RectangleF(.5f, 1, Width - 1, Height - 2), (Primary ? 9 : 5) * scale, fill,
                     Color.Transparent);
        int text = TextRenderer.MeasureText(Text, Font, Size.Empty, TextFormatFlags.NoPadding).Width;
        int image = Image == null ? 0 : Image.Width, gap = image > 0 && Text.Length > 0 ? 5 : 0;
        int x = AlignLeft ? 4 : Math.Max(4, (Width - Math.Min(Width - 8, text + image + gap)) / 2);
        if (Image != null)
        {
            int y = (Height - Image.Height) / 2;
            if (Enabled)
                e.Graphics.DrawImageUnscaled(Image, x, y);
            else
                ControlPaint.DrawImageDisabled(e.Graphics, Image, x, y, fill);
        }
        if (Text.Length > 0)
            Studio.Words(e.Graphics, Text, Font,
                         new Rectangle(x + image + gap, 0, Math.Max(1, Width - x - image - gap - 4), Height),
                         !Enabled ? Color.FromArgb(127, 130, 137) : Primary ? Studio.Ground : selected ? Color.White : ForeColor);
        if (Focused && ShowFocusCues)
            Studio.Round(e.Graphics, new RectangleF(2, 2, Width - 5, Height - 5), 4 * scale,
                         Color.Transparent, selected || Primary ? Color.White : Studio.Blue);
    }
    protected override void OnKeyDown(KeyEventArgs e) {
        if (e.KeyCode == Keys.Space) { pressed = true; Invalidate(); }
        base.OnKeyDown(e);
    }
    protected override void OnKeyUp(KeyEventArgs e) {
        if (e.KeyCode == Keys.Space) { pressed = false; Invalidate(); }
        base.OnKeyUp(e);
    }
}
sealed class InspectorTabs : Panel
{
    readonly Panel content = new Panel();
    readonly SegmentBar nav = new SegmentBar(3) { Dock = DockStyle.Top, Height = 27 };
    readonly List<Panel> pages = new List<Panel>();
    readonly List<Button> buttons = new List<Button>();
    int current;
    public event EventHandler SelectedIndexChanged, PageActivated;
    public int SelectedIndex
    {
        get {
            return current;
        }
        set {
            if (value < 0 || value >= pages.Count)
                return;
            current = value;
            for (int i = 0; i < pages.Count; i++)
            {
                pages[i].Visible = i == current;
            }
            nav.SelectIndex(current);
            if (SelectedIndexChanged != null)
                SelectedIndexChanged(this, EventArgs.Empty);
        }
    }
    public InspectorTabs()
    {
        BackColor = Studio.Surface;
        Padding = new Padding(12, 12, 12, 0);
        content.Dock = DockStyle.Fill;
        Controls.Add(content);
        var strip = new Panel { Dock = DockStyle.Top, Height = 36, BackColor = Studio.Surface };
        strip.Controls.Add(nav);
        Controls.Add(strip);
    }
    public void SetTitle(int index, string title) {
        buttons[index].Text = title;
    }
    public void AddPage(string name, Panel page)
    {
        int idx = pages.Count;
        var frame = new StudioScrollFrame(page) { Dock = DockStyle.Fill };
        pages.Add(frame);
        content.Controls.Add(frame);
        buttons.Add(nav.Add(name, () => {
            SelectedIndex = idx;
            if (PageActivated != null)
                PageActivated(this, EventArgs.Empty);
        }));
        SelectedIndex = current;
    }
}
}
