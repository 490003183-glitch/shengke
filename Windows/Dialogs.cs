using System;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;
using System.Drawing;
using System.Globalization;
using System.Linq;
using System.Collections.Generic;
using D = System.Collections.Generic.Dictionary<string, object>;
namespace Shengke
{
class Fields : Form
{
    public readonly TableLayoutPanel Grid = new TableLayoutPanel();
    public readonly FlowLayoutPanel Actions = new FlowLayoutPanel();
    readonly Panel body = new Panel { Dock = DockStyle.Fill, AutoScroll = true };
    readonly int logicalWidth;
    Point? anchor;
    public readonly Panel Content;
    readonly int contentHeight;
    public Fields(string title, int width = 470, int height = 0)
    {
        logicalWidth = width;
        Studio.DarkCaption(this);
        Text = title;
        Font = new Font("Microsoft YaHei UI", 9);
        AutoScaleMode = AutoScaleMode.Dpi;
        AutoScaleDimensions = new SizeF(96, 96);
        ClientSize = new Size(width, 260);
        FormBorderStyle = FormBorderStyle.FixedDialog;
        MaximizeBox = false;
        MinimizeBox = false;
        StartPosition = FormStartPosition.CenterParent;
        ShowInTaskbar = false;
        Grid.AutoSize = true;
        Grid.Padding = new Padding(14);
        Grid.ColumnCount = 2;
        Grid.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        Grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        Grid.AutoSizeMode = AutoSizeMode.GrowAndShrink;
        Grid.Dock = DockStyle.Top;
        body.Controls.Add(Grid);
        Controls.Add(body);
        Actions.WrapContents = true;
        Actions.Dock = DockStyle.Bottom;
        Actions.FlowDirection = FlowDirection.RightToLeft;
        Actions.Padding = new Padding(6);
        Controls.Add(Actions);
        if (height > 0) {
            contentHeight = height;
            Grid.Visible = Actions.Visible = false;
            Content = new Panel { Size = new Size(width, height) };
            body.Controls.Add(Content);
        }
    }
    protected override void OnLoad(EventArgs e) {
        base.OnLoad(e);
        Studio.Theme(this);
        var accept = AcceptButton as StudioButton;
        if (accept != null && !accept.Primary) accept.BackColor = Studio.Blue;
        var owner = Owner;
        Rectangle screen = (anchor.HasValue ? Screen.FromPoint(anchor.Value) : Screen.FromControl(owner ?? this)).WorkingArea;
        var chrome = Size - ClientSize;
        float scale;
        using (var g = CreateGraphics()) scale = g.DpiX / 96f;
        int width = Math.Min((int)Math.Ceiling(logicalWidth * scale), screen.Width - chrome.Width);
        Actions.Width = width;
        Actions.Height = Actions.GetPreferredSize(new Size(width, 0)).Height;
        int height = contentHeight > 0 ? (int)Math.Ceiling(contentHeight * scale)
                                      : Grid.GetPreferredSize(new Size(width, 0)).Height + Actions.Height + 4;
        ClientSize = new Size(width, Math.Min(height, screen.Height - chrome.Height));
        Rectangle center = owner == null ? screen : owner.Bounds;
        int x = anchor.HasValue ? anchor.Value.X - Width/2 : center.Left + (center.Width - Width)/2;
        int y = anchor.HasValue ? anchor.Value.Y+4 : center.Top + (center.Height - Height)/2;
        if (anchor.HasValue && y + Height > screen.Bottom && anchor.Value.Y - 36 - Height >= screen.Top)
            y = anchor.Value.Y - 36 - Height;
        Location = new Point(Math.Max(screen.Left, Math.Min(screen.Right-Width, x)),
                             Math.Max(screen.Top, Math.Min(screen.Bottom-Height, y)));
        if (anchor.HasValue) Studio.ClipCorners(this, (int)Math.Round(10*scale));
    }
    bool PickerIsOpen() {
        return (Content ?? (Control)Grid).Controls.OfType<ComboBox>().Any(c => c.DroppedDown);
    }
    protected override bool ProcessDialogKey(Keys keyData) {
        if (anchor.HasValue && keyData == Keys.Escape && !PickerIsOpen()) {
            Close();
            return true;
        }
        return base.ProcessDialogKey(keyData);
    }
    public void ShowPopover(Form owner, Point location) {
        anchor = location;
        FormBorderStyle = FormBorderStyle.None;
        StartPosition = FormStartPosition.Manual;
        Padding = Content == null ? new Padding(2) : Padding.Empty;
        Deactivate += (s,e) => {
            if (!IsHandleCreated || Disposing) return;
            BeginInvoke((Action)(() => {
                if (!IsDisposed && Visible && !ContainsFocus && !PickerIsOpen())
                    Close();
            }));
        };
        Show(owner);
    }
    public T Place<T>(T item, int x, int y, int w, int h) where T : Control {
        Content.Controls.Add(item);
        item.AutoSize = false;
        item.SetBounds(x, y, w, h);
        return item;
    }
    public Label Caption(string text, int x, int y, int w, int h, Font font = null) {
        return Place(new Label { Text = text, Font = font ?? Studio.Body, TextAlign = ContentAlignment.MiddleLeft },
                     x, y, w, h);
    }
    public T Wide<T>(T item) where T : Control {
        int row = Grid.RowCount++;
        Grid.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        Grid.Controls.Add(item, 0, row);
        Grid.SetColumnSpan(item, 2);
        item.Anchor = AnchorStyles.Left | AnchorStyles.Right;
        return item;
    }
    public void Heading(string text) {
        Wide(new Label { Text = text, Font = Studio.Brand, AutoSize = true, Margin = new Padding(2, 6, 2, 7) });
    }
    public T Row<T>(string title, T item)
        where T : Control
    {
        int row = Grid.RowCount++;
        Grid.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        Grid.Controls.Add(new Label { Text = title, AutoSize = true, Anchor = AnchorStyles.Left,
                                      Margin = new Padding(3, 7, 14, 7) },
                          0, row);
        item.Anchor = AnchorStyles.Left | AnchorStyles.Right;
        Grid.Controls.Add(item, 1, row);
        item.AccessibleName = title;
        return item;
    }
    public TextBox Edit(string label, string text)
    {
        var edit = new TextBox { Text = text, AccessibleName = label };
        Row(label, new StudioInput(edit) { Width = 230 });
        return edit;
    }
    public ComboBox Choice(string label, string[] items, int selected, bool editable = false)
    {
        return Row(label, KeyChoice(label, items, selected, editable));
    }
    public static ComboBox KeyChoice(string label, string[] items, int selected, bool editable) {
        var c = new StudioChoice { DropDownStyle = editable ? ComboBoxStyle.DropDown : ComboBoxStyle.DropDownList,
                               Width = 230, AccessibleName = label };
        c.Items.AddRange(items);
        if (items.Length > 0)
            c.SelectedIndex = Math.Max(0, Math.Min(items.Length - 1, selected));
        return c;
    }
    public NumericUpDown Num(string label, double value, double min, double max, int places = 2,
                             double increment = 1)
    {
        return Row(label, Number(label, value, min, max, places, increment));
    }
    public static NumericUpDown Number(string label, double value, double min, double max,
                                       int places = 2, double increment = 1) {
        var n = new StudioNumber { Minimum = (decimal)min, Maximum = (decimal)max, DecimalPlaces = places,
                                    Increment = (decimal)increment, Width = 160, AccessibleName = label };
        n.Value = (decimal)Math.Min(max, Math.Max(min, value));
        return n;
    }
    public StudioButton Step(NumericUpDown value, int direction, int x, int y, int width) {
        var b = Place(new StudioButton { Text = direction < 0 ? "−" : "+",
                      AccessibleName = direction < 0 ? "降低一个半音" : "升高一个半音" }, x, y, width, 29);
        b.Click += (s,e) => value.Value = Math.Max(value.Minimum, Math.Min(value.Maximum, value.Value + direction));
        Action sync = () => b.Enabled = value.Enabled &&
            (direction < 0 ? value.Value > value.Minimum : value.Value < value.Maximum);
        value.ValueChanged += (s,e) => sync();
        value.EnabledChanged += (s,e) => sync();
        sync();
        return b;
    }
    public Button Action(string label, Action fn)
    {
        var b = new StudioButton { Text = label, AutoSize = true, MinimumSize = new Size(75, 29) };
        b.Click += (s, e) => fn();
        Actions.Controls.Add(b);
        return b;
    }
    public void OK(string label = "确定")
    {
        CancelButton = Action("取消", () => DialogResult = DialogResult.Cancel);
        AcceptButton = Action(label, () => DialogResult = DialogResult.OK);
    }
    public static string Ask(IWin32Window owner, string title, string label, string initial)
    {
        using (var f = new Fields(title))
        {
            var input = f.Edit(label, initial);
            f.OK();
            return f.ShowDialog(owner) == DialogResult.OK ? input.Text : null;
        }
    }
}
class Busy : Form
{
    public static T Work<T>(IWin32Window owner, string title, Func<CancellationToken, T> work)
    {
        using (var f = new Busy()) using (var cancel = new CancellationTokenSource()) using (
            var timer = new System.Windows.Forms.Timer())
        {
            f.Text = title;
            f.Font = new Font("Microsoft YaHei UI", 9);
            f.FormBorderStyle = FormBorderStyle.FixedDialog;
            f.ClientSize = new Size(365, 94);
            f.MaximizeBox = false;
            f.MinimizeBox = false;
            f.ShowInTaskbar = false;
            f.StartPosition = FormStartPosition.CenterParent;
            var bar = new ProgressBar { Left = 15, Top = 14, Width = 335, Height = 17,
                                        Style = ProgressBarStyle.Marquee };
            f.Controls.Add(bar);
            var button = new StudioButton { Text = "取消", Left = 267, Top = 44, Width = 83, Height = 30 };
            f.Controls.Add(button);
            bool finished = false;
            Exception error = null;
            T result = default(T);
            Action stop = () =>
            {
                button.Enabled = false;
                cancel.Cancel();
                Native.sk_cancel(1);
            };
            button.Click += (s, e) => stop();
            f.FormClosing += (s, e) =>
            {
                if (!finished)
                {
                    e.Cancel = true;
                    stop();
                }
            };
            timer.Interval = 120;
            timer.Tick += (s, e) =>
            {
                int n = Native.sk_progress();
                if (n > 0)
                {
                    bar.Style = ProgressBarStyle.Continuous;
                    bar.Value = Math.Min(100, n);
                }
            };
            f.Shown += async (s, e) =>
            {
                Native.sk_cancel(0);
                timer.Start();
                try
                {
                    result = await Task.Run(() => work(cancel.Token));
                }
                catch (Exception ex)
                {
                    error = ex;
                }
                finally
                {
                    timer.Stop();
                    finished = true;
                    f.Close();
                }
            };
            Studio.DarkCaption(f);
            Studio.Theme(f);
            f.ShowDialog(owner);
            Native.sk_cancel(0);
            if (cancel.IsCancellationRequested && error != null)
                throw new OperationCanceledException();
            if (error != null)
                throw error;
            return result;
        }
    }
}
class Canvas : Panel
{
    public Canvas()
    {
        DoubleBuffered = true;
        ResizeRedraw = true;
        TabStop = true;
    }
}
}
