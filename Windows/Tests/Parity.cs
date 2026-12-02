using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;
using D = System.Collections.Generic.Dictionary<string, object>;

namespace Shengke {
static class Parity {
    [DllImport("user32.dll")]
    static extern bool ShowWindow(IntPtr window, int mode);
    [DllImport("user32.dll")]
    static extern bool PrintWindow(IntPtr window, IntPtr dc, uint flags);
    [DllImport("user32.dll")]
    static extern IntPtr SendMessage(IntPtr window, int msg, IntPtr wp, IntPtr lp);
    static string captureDir;
    static void Check(bool ok, string message) {
        if (!ok)
            throw new Exception(message);
        Console.WriteLine("PASS " + message);
    }
    static bool RoundedFill(Control surface, Rectangle bounds) {
        using (var image = new Bitmap(surface.Width, surface.Height)) {
            surface.DrawToBitmap(image, surface.ClientRectangle);
            var outside = image.GetPixel(bounds.Left, bounds.Top);
            var face = image.GetPixel(bounds.Left + bounds.Width/2, bounds.Top + 3);
            return Math.Abs(outside.R-face.R) + Math.Abs(outside.G-face.G) + Math.Abs(outside.B-face.B) > 24;
        }
    }
    static D State() {
        return (D)Native.Call("state");
    }
    static T Field<T>(EditorForm f, string name) {
        return (T) typeof(EditorForm)
            .GetField(name, BindingFlags.Instance | BindingFlags.NonPublic)
            .GetValue(f);
    }
    static IEnumerable<Control> Desc(Control c) {
        foreach (Control child in c.Controls) {
            yield return child;
            foreach (var sub in Desc(child))
                yield return sub;
        }
    }
    static Button Button(Control root, string name) {
        return Desc(root).OfType<Button>().Single(b => b.Text == name && b.Visible);
    }
    static T Input<T>(Fields f, string name)
        where T : Control {
        return Desc(f.Content ?? (Control)f.Grid).OfType<T>().Single(c => c.AccessibleName == name);
    }
    static void Wait(Func<bool> done, string reason) {
        var clock = Stopwatch.StartNew();
        while (!done()) {
            Application.DoEvents();
            Thread.Sleep(10);
            if (clock.ElapsedMilliseconds > 16000)
                throw new TimeoutException(reason);
        }
    }
    static Rectangle Rect(Control c) {
        return c.RectangleToScreen(c.ClientRectangle);
    }
    static void VisibleControl(Control c) {
        Rectangle bounds = Rect(c);
        if (!c.Visible || bounds.Width <= 0 || bounds.Height <= 0)
            throw new Exception("Hidden " + c.Text);
        for (Control parent = c.Parent; parent != null; parent = parent.Parent)
            if (!Rect(parent).Contains(bounds))
                throw new Exception("Clipped " + (c.AccessibleName ?? c.Text) + " " + bounds + " in " +
                                    parent.GetType().Name + " " + Rect(parent));
    }
    static void Capture(Form f, string name) {
        ShowWindow(f.Handle, 5);
        f.Refresh();
        Application.DoEvents();
        using (var bmp = new Bitmap(f.Width, f.Height)) using (var g = Graphics.FromImage(bmp)) {
            var dc = g.GetHdc();
            try {
                if (!PrintWindow(f.Handle, dc, 2))
                    throw new Exception("PrintWindow " + name);
            } finally {
                g.ReleaseHdc(dc);
            }
            bmp.Save(Path.Combine(captureDir, name + ".png"));
        }
    }
    static void CheckDialog(Fields f, string name) {
        if (f.Content != null) {
            var controls = f.Content.Controls.Cast<Control>().ToArray();
            foreach (var c in controls) {
                VisibleControl(c);
                if (controls.Any(other => other != c && c.Bounds.IntersectsWith(other.Bounds)))
                    throw new Exception("Overlapping inputs: " + (c.AccessibleName ?? c.Text));
            }
        } else foreach (Control c in f.Grid.Controls) {
            VisibleControl(c);
            if (c is TableLayoutPanel)
                foreach (Control child in c.Controls)
                    VisibleControl(child);
            if (!(c is Label) && c.Width < 160)
                throw new Exception("Narrow input " + c.AccessibleName);
        }
        foreach (Control c in f.Actions.Controls)
            if (c.Visible) VisibleControl(c);
        foreach (Control c in f.Grid.Controls)
            if (Rect(c).IntersectsWith(Rect(f.Actions)))
                throw new Exception("Action row overlays fields");
        Check(Screen.FromControl(f).WorkingArea.Contains(f.Bounds), name + " all fields and actions fit (" +
                                                                        f.ClientSize.Width + " x " +
                                                                        f.ClientSize.Height + ")");
        Capture(f, name);
        using (var g = f.CreateGraphics()) Console.WriteLine("INFO " + name + " display DPI " + g.DpiX);
    }
    static void Modal<T>(Action open, string title, Action<T> drive)
        where T : Form {
        Exception failure = null;
        bool visited = false;
        using (var timer = new System.Windows.Forms.Timer { Interval = 50 }) {
            timer.Tick += (s, e) => {
                var dialog =
                    Application.OpenForms.OfType<T>().LastOrDefault(f => f.Text == title && f.Visible);
                if (dialog == null)
                    return;
                timer.Stop();
                visited = true;
                try {
                    drive(dialog);
                } catch (Exception ex) {
                    failure = ex;
                    dialog.Close();
                }
            };
            timer.Start();
            open();
            Wait(() => visited, "show " + title);
            if (failure == null)
                Wait(() => !Application.OpenForms.OfType<T>().Any(f => f.Text == title && f.Visible),
                     "close " + title);
        }
        if (failure != null)
            throw new Exception(title, failure);
        if (!visited)
            throw new Exception("Window did not open " + title);
    }
    [DllImport("user32.dll")]
    static extern bool PostMessage(IntPtr w,int msg,IntPtr wp,IntPtr lp);
    [DllImport("user32.dll")]
    static extern bool EnumThreadWindows(uint tid, WindowVisitor visitor, IntPtr data);
    [DllImport("kernel32.dll")]
    static extern uint GetCurrentThreadId();
    delegate bool WindowVisitor(IntPtr hwnd,IntPtr data);
    static void CheckOutsideDismiss(EditorForm form, Action open, int count, string label) {
        var outside = Field<Panel>(form,"header");
        for (int n=0;n<count;++n) {
            open();
            Application.DoEvents();
            ContextMenuStrip menu=null;
            EnumThreadWindows(GetCurrentThreadId(),delegate(IntPtr hwnd,IntPtr data) {
                var candidate=Control.FromHandle(hwnd) as ContextMenuStrip;
                if(candidate==null || !candidate.Visible) return true;
                menu=candidate;
                return false;
            },IntPtr.Zero);
            if(menu==null) throw new Exception("Popup did not open: "+label);
            IntPtr point=(IntPtr)((4<<16)|4);
            PostMessage(outside.Handle,0x201,(IntPtr)1,point);
            PostMessage(outside.Handle,0x202,IntPtr.Zero,point);
            Application.DoEvents();
            if(menu.Visible || menu.IsDisposed || form.IsDisposed) throw new Exception("Unsafe dismissal: "+label);
        }
        Check(true,label+" ("+count+" queued outside clicks)");
    }
    static void Mouse(Control c, int message, int x, int y, int buttons = 0) {
        SendMessage(c.Handle, message, (IntPtr)buttons, (IntPtr)((y << 16) | (x & 0xffff)));
    }
    static void RightClick(Control c, int x, int y) {
        Mouse(c, 0x204, x, y, 2);
        Mouse(c, 0x205, x, y);
    }
    static void LeftClick(Control c, int x, int y) {
        Mouse(c, 0x201, x, y, 1);
        Mouse(c, 0x202, x, y);
    }
    static void Enter(Control c) {
        c.Focus();
        SendMessage(c.Handle, 0x100, (IntPtr)Keys.Enter, IntPtr.Zero);
    }
    public static void Run(string dir, string vst) {
        captureDir = Path.Combine(dir, "ui-0.23.1");
        Directory.CreateDirectory(captureDir);
        for (int round=0;round<3;++round) {
            using (var closing=new EditorForm(new string[0])) {
                closing.Show();
                Application.DoEvents();
                var timer=Field<System.Windows.Forms.Timer>(closing,"clock");
                if(round==1) closing.Dispose(); else closing.Close();
                var until=Stopwatch.StartNew();
                while(until.ElapsedMilliseconds<145) { Application.DoEvents(); Thread.Sleep(5); }
                Check(!timer.Enabled && closing.IsDisposed,"closed editor releases canvas timer (round "+(round+1)+")");
            }
        }
        using (var f = new EditorForm(new[] { "--demo" })) {
            f.Show();
            f.Activate();
            Application.DoEvents();
            var quick = Field<ToolStrip>(f, "tools");
            Action<string> tool = name =>
                quick.Items.OfType<ToolStripButton>().Single(x => x.Text == name).PerformClick();
            var wave = Field<Canvas>(f, "wave");
            var side = Field<InspectorTabs>(f, "sidebar");
            var rate = State().I("rate");
            long frames = State().L("frames");
            // The test process owns the demo and keeps it inaudible.
            Field<ToolStrip>(f, "transport")
                .Items.OfType<ToolStripButton>()
                .Single(x => x.Text == "静音监听")
                .PerformClick();
            foreach (var size in new[] { new Size(860, 580), new Size(1280, 852) }) {
                f.Size = size;
                Application.DoEvents();
                var ranges = Button(side, "全选").Parent;
                foreach (Control c in ranges.Controls)
                    VisibleControl(c);
                Check(new[] { "识别 Key", "移调", "分路" }.All(
                          name => quick.Items[name] != null ||
                                  quick.Items.OfType<ToolStripButton>().Any(
                                      b => b.Text == name && b.Placement == ToolStripItemPlacement.Main)),
                      "accessible quick commands at " + size.Width);
                var header = Field<Panel>(f, "header");
                var overview = Field<Canvas>(f, "overview");
                var foot = Field<StatusStrip>(f, "footer");
                var transport = Field<ToolStrip>(f, "transport");
                Check(header.Top == 0 && header.Height == 74 && f.PointToClient(overview.PointToScreen(Point.Empty)).Y == 170 &&
                      overview.Height == 54 && f.PointToClient(wave.PointToScreen(Point.Empty)).Y == 236 &&
                      transport.Height == 88 && foot.Height == 30, "Mac editor section geometry at " + size.Width);
                Capture(f, "editor-" + size.Width);
            }
            CheckOutsideDismiss(f, () => RightClick(wave,wave.Width*3/4,wave.Height-25),24,"waveform context menu survives repeated outside clicks");
            var quickButton=quick.Items.OfType<ToolStripButton>().First();
            Point quickPoint=new Point(quickButton.Bounds.Left+quickButton.Width/2,quickButton.Bounds.Top+10);
            CheckOutsideDismiss(f,()=>RightClick(quick,quickPoint.X,quickPoint.Y),12,"toolbar context menu survives repeated outside clicks");
            var methods=BindingFlags.Instance | BindingFlags.NonPublic;
            int levelY=(int)typeof(EditorForm).GetMethod("EnvelopeY",methods).Invoke(f,new object[]{0.0,0});
            int ex=wave.Width*3/4;
            typeof(EditorForm).GetMethod("StartSound",methods).Invoke(f,new object[]{0L,frames,null,null,false,false,false});
            var liveSource=Field<SourceSamples>(f,"playing");
            Mouse(wave,0x201,ex,levelY,1);
            Mouse(wave,0x200,ex+13,levelY-10,1);
            Mouse(wave,0x202,ex+13,levelY-10);
            var envelope=(D)State()["volume"];
            Check(envelope.Rows("points").Length==1 && envelope.Rows("points")[0].N("value")>0 &&
                liveSource==Field<SourceSamples>(f,"playing"),"main waveform gesture commits while playback continues");
            Wait(()=>liveSource.Loudness[0]>=.4,"main LUFS meter during playback");
            Capture(f,"live-volume");
            Button(f,"重置").PerformClick();
            Check(liveSource.Loudness[0]<.4,"visible LUFS reset restarts integration during playback");
            typeof(EditorForm).GetMethod("Stop",methods).Invoke(f,null);
            Field<ToolStrip>(f,"editBar").Items.OfType<ToolStripButton>().Single(i=>i.Text=="撤销").PerformClick();
            Check(((D)State()["volume"]).Rows("points").Length==0,"undo one waveform gesture from the toolbar");
            var brand = (ToolStripMenuItem)f.MainMenuStrip.Items[0];
            var f10 = Message.Create(f.Handle, 0x100, (IntPtr)Keys.F10, IntPtr.Zero);
            f.PreProcessMessage(ref f10);
            Check(brand.DropDown.Visible && brand.DropDownItems.Cast<ToolStripItem>().Any(m => m.Text == "文件"),
                  "F10 opens the visible studio command menu");
            brand.HideDropDown();
            wave.Focus();
            Check(quick.Items.OfType<ToolStripButton>().All(b => RoundedFill(quick,b.Bounds)),
                  "three quick tools render separate rounded tiles");
            side.SelectedIndex = 1;
            var countBefore = State().Rows("markers").Length;
            Button(side,"添加标记").PerformClick();
            var cards = Field<FlowLayoutPanel>(f,"markerCards");
            Check(cards.Controls.Count == countBefore + 1, "marker page creates a card per position");
            var card = Button(cards, "标记 " + (countBefore + 1)).Parent;
            var menuButton = Desc(card).OfType<Button>().Single(c => c.AccessibleName == "标记菜单");
            CheckOutsideDismiss(f,()=>menuButton.PerformClick(),8,"marker context menu survives outside clicks");
            menuButton.PerformClick();
            var markMenu = card.ContextMenuStrip;
            Check(markMenu.Visible, "marker card exposes rename and delete through its menu");
            markMenu.Close();
            Modal<Fields>(() => markMenu.Items[0].PerformClick(),"重命名标记", d => {
                Input<TextBox>(d,"名称").Text = "副歌入口";
                Button(d,"确定").PerformClick();
            });
            var renamed = Button(cards,"副歌入口");
            renamed.PerformClick();
            Check(State().L("a") == State().Rows("markers").Single(m => m.S("name") == "副歌入口").L("frame"),
                  "renamed marker returns cursor to its exact frame");
            Capture(f, "markers");
            Desc(renamed.Parent).OfType<Button>().Single(c=>c.AccessibleName=="标记菜单").PerformClick();
            renamed.Parent.ContextMenuStrip.Items[1].PerformClick();
            Application.DoEvents();
            Check(cards.Controls.Count == countBefore, "delete removes only the chosen marker card");
            side.SelectedIndex = 0;
            var pickAll = Button(side,"全选");
            Check(RoundedFill(pickAll,pickAll.ClientRectangle), "inspector action has visibly rounded corners");
            var unitsBar = (SegmentBar)Button(side,"时间").Parent;
            Button(side,"样本").PerformClick();
            Check(unitsBar.SelectedButton.Text == "样本", "unit selector transfers active segment");
            Button(side,"时间").PerformClick();
            Button(side, "全选").PerformClick();
            Check(State().L("b") == frames && State().L("a") == 0, "select all");
            Button(side, "清除选区").PerformClick();
            Check(State().L("a") == State().L("b"), "clear selection");
            Field<TextBox>(f, "selA").Text = "00:00:01.250000";
            Field<TextBox>(f, "selB").Text = "00:00:02.500000";
            Button(side, "设置起止").PerformClick();
            Check(State().L("a") == rate * 1.25 && State().L("b") == rate * 2.5, "six-digit time entry");
            var length = Field<TextBox>(f, "length");
            length.Text = "00:00:00.500000";
            Enter(length);
            Check(State().L("b") == rate * 1.75, "editable selection length");
            Button(side, "样本").PerformClick();
            Check(Field<TextBox>(f, "selA").Text == ((long)(rate * 1.25)).ToString(), "selection frames");
            Button(side, "时间").PerformClick();
            var view = Field<ToolStrip>(f, "navigation");
            view.Items["fitSelection"].PerformClick();
            Check(State().N("span") < frames, "zoom to selection");
            view.Items.OfType<ToolStripButton>().Single(i => i.Text == "全曲").PerformClick();
            foreach (string label in new[] { "峰值归一化…", "音频设备与 I/O…" }) {
                Action open = () => {
                    if (label == "峰值归一化…")
                        Button(side, label).PerformClick();
                    else
                        ((ToolStripMenuItem)f.MainMenuStrip.Items[0]).DropDownItems.OfType<ToolStripMenuItem>()
                            .SelectMany(m => m.DropDownItems.OfType<ToolStripMenuItem>())
                            .Single(x => x.Text == label)
                            .PerformClick();
                };
                Modal<Fields>(open, label.TrimEnd('…'), d => {
                    CheckDialog(d, label == "峰值归一化…" ? "normalize" : "devices");
                    Button(d, "取消").PerformClick();
                });
            }
            side.SelectedIndex = 2;
            Func<long, int> pixel = at =>
                (int)typeof(EditorForm)
                    .GetMethod("Pixel", BindingFlags.Instance | BindingFlags.NonPublic)
                    .Invoke(f, new object[] { at });
            f.Size = new Size(860, 580);
            Application.DoEvents();
            Action newKey = () => RightClick(wave, pixel(9L * rate), 12);
            Modal<Fields>(newKey, "新建 Key 定义块", d => {
                Wait(() => Input<ProgressBar>(d, "参考调性识别").Value == 100, "reference guess");
                Check(Input<ComboBox>(d, "当前 Key").Text == "G major" && Button(d, "创建定义块").Enabled,
                      "detected key fills editable combo");
                CheckDialog(d, "key-create-small");
                Check(d.ClientSize == new Size(320,296) && Input<ComboBox>(d,"当前 Key").Width == 288 &&
                    Input<NumericUpDown>(d,"终点（秒）").Width == 194, "create Key matches source field geometry");
                var pin = wave.PointToScreen(new Point(pixel(9L*rate), 30));
                Check(d.FormBorderStyle == FormBorderStyle.None && d.Bounds.Left <= pin.X && d.Bounds.Right >= pin.X &&
                      Math.Min(Math.Abs(d.Top-pin.Y),Math.Abs(d.Bottom-pin.Y)) < 75,
                      "Key popover anchors to clicked lane in narrow editor");
                Input<ComboBox>(d, "当前 Key").Text = "1=C";
                Input<NumericUpDown>(d, "起点（秒）").Value = 0;
                Input<NumericUpDown>(d, "终点（秒）").Value = 6;
                Button(d, "创建定义块").PerformClick();
            });
            Check(State().Rows("keys").Any(k => k.L("b") == 6L * rate && k.S("name") == "C major"),
                  "create numbered key through lane");
            int splitX=pixel(2L*rate)+1;
            long splitFrame=(long)typeof(EditorForm).GetMethod("FrameAt",methods).Invoke(f,new object[]{splitX,false});
            long originalID=State().Rows("keys")[0].L("id");
            Modal<Fields>(()=>RightClick(wave,splitX,12),"修正 Key 与设置目标",d=>{
                VisibleControl(Button(d,"分割 Key 块"));
                VisibleControl(Button(d,"删除识别区"));
                CheckDialog(d,"key-split");
                Button(d,"分割 Key 块").PerformClick();
            });
            var parts=State().Rows("keys");
            Check(parts.Length==2 && parts[0].L("id")==originalID && parts[1].L("id")!=originalID &&
                parts[0].L("b")==splitFrame && parts[1].L("a")==splitFrame && parts[1].L("b")==6L*rate &&
                State().L("a")==splitFrame && State().L("frames")==frames,"right-click splits at exact frame and selects right block");
            var commands=Field<ToolStrip>(f,"editBar").Items.OfType<ToolStripButton>();
            commands.Single(i=>i.Text=="撤销").PerformClick();
            Check(State().Rows("keys").Length==1 && State().Rows("keys")[0].L("id")==originalID,"toolbar undo restores one original Key block");
            commands.Single(i=>i.Text=="重做").PerformClick();
            Check(State().Rows("keys")[1].L("id")==parts[1].L("id"),"toolbar redo preserves independent Key block identities");
            commands.Single(i=>i.Text=="撤销").PerformClick();
            Modal<Fields>(newKey, "新建 Key 定义块", d => Button(d, "取消").PerformClick());
            Check(State().Rows("keys").Length == 1, "cancel key creation");
            Modal<Fields>(newKey, "新建 Key 定义块", d => f.Activate());
            Check(State().Rows("keys").Length == 1, "leaving Key popover dismisses without committing");
            f.Size = new Size(1280, 852);
            side.SelectedIndex = 0;
            Mouse(wave, 0x201, pixel(rate * 2), 12, 1);
            Mouse(wave, 0x202, pixel(rate * 2), 12);
            Mouse(wave, 0x203, pixel(rate * 2), 12, 1);
            Mouse(wave, 0x202, pixel(rate * 2), 12);
            Check(side.SelectedIndex == 2 && State().L("b") == 6L * rate,
                  "double-click key opens inspector with selected range");
            Field<ComboBox>(f, "correction").Text = "D minor";
            Field<TextBox>(f, "keyEnd").Text = "00:00:05.500";
            Button(side, "确认 Key 与区间").PerformClick();
            Check(State().Rows("keys") [0].S("label") == "1=F" && State().L("b") == 5.5 * rate,
                  "sidebar correction and new selection extent");
            var keyPage = (ScrollableControl)Field<ComboBox>(f, "correction").Parent.Parent;
            keyPage.ScrollControlIntoView(Field<ComboBox>(f, "correction"));
            Capture(f, "key-sidebar");
            int boundary = pixel((long)(5.5 * rate));
            Mouse(wave, 0x201, boundary, 12, 1);
            Mouse(wave, 0x200, pixel(5L * rate), 12, 1);
            Mouse(wave, 0x202, pixel(5L * rate), 12);
            Check(Math.Abs(State().Rows("keys") [0].L("b") - 5L * rate) < rate / 30 &&
                      State().L("b") == State().Rows("keys") [0].L("b") &&
                      Field<SourceSamples>(f, "playing") != null,
                  "drag shared key boundary, select range and audition");
            long beforeDismiss = State().L("rev");
            Modal<Fields>(() => RightClick(wave, pixel(rate * 2), 12), "修正 Key 与设置目标", d => {
                var target = Input<TextBox>(d,"目标调号 / 半音");
                target.Focus();
                target.Text = "+3";
                var esc = Message.Create(target.Handle, 0x100, (IntPtr)Keys.Escape, IntPtr.Zero);
                target.PreProcessMessage(ref esc);
            });
            Check(beforeDismiss == State().L("rev"), "Escape dismisses a typed target without committing");
            Modal<Fields>(() => RightClick(wave, pixel(rate * 2), 12), "修正 Key 与设置目标", d => {
                Check(Input<ComboBox>(d, "当前 Key").Text == "1=F",
                      "target window shows current numbered key");
                CheckDialog(d, "key-target");
                var target = Input<TextBox>(d, "目标调号 / 半音");
                target.Focus();
                Check(d.ClientSize == new Size(320,360) && d.AcceptButton == Button(d,"设置目标") &&
                      target.Parent.Top == Button(d,"设置目标").Top && Input<ComboBox>(d,"当前 Key").Top == Button(d,"确认修正").Top,
                      "target and correction each have their own adjacent action and Return binding");
                target.Text = "1=XYZ";
                Check(!Button(d, "设置目标").Enabled, "reject invalid target before apply");
                Input<ComboBox>(d, "当前 Key").Text = "1=G";
                Button(d, "确认修正").PerformClick();
                Check(d.Visible && State().Rows("keys") [0].S("name") == "E minor",
                      "numbered correction preserves minor and keeps target open");
                Input<NumericUpDown>(d, "升降半音").Value = 2.5m;
                target.Focus();
                var enter = Message.Create(target.Handle, 0x100, (IntPtr)Keys.Return, IntPtr.Zero);
                target.PreProcessMessage(ref enter);
            });
            Check(State().Rows("keys") [0].S("target") == "+2.5", "fractional target stored");
            var pending = Button(f, "执行移调");
            Check(pending.Enabled, "overview pending-target command enabled");
            pending.PerformClick();
            Check(!State().Rows("keys").Any(k => k.S("target") != ""), "execute pending targets");
            Field<ToolStrip>(f, "editBar")
                .Items.OfType<ToolStripButton>()
                .Single(i => i.Text == "撤销")
                .PerformClick();
            long revision = State().L("rev");
            Modal<Fields>(() => tool("移调"), "执行转调", d => {
                var mode = Input<ComboBox>(d, "转调方式");
                var target = Input<ComboBox>(d, "目标 Key");
                var scope = Input<ComboBox>(d, "处理范围");
                var shift = Input<NumericUpDown>(d, "升降半音");
                var summary = Input<TextBox>(d, "处理计划");
                Button(d, "+").PerformClick();
                Check(shift.Value == 1, "one-semitone control");
                shift.Value = 1.25m;
                Check(summary.Text.Contains("+1.25"), "fractional transpose summary");
                Button(d, "试听 5 秒").PerformClick();
                Check(Field<SourceSamples>(f, "playing") != null && State().L("rev") == revision,
                      "preview uses output without commit");
                mode.SelectedIndex = 1;
                target.Text = "F# minor";
                Check(shift.Value == 2 && Button(d, "执行转调").Enabled, "uniform key shift");
                target.Text = "C major";
                Check(!Button(d, "执行转调").Enabled, "disable incompatible key modes");
                target.Text = "F# minor";
                mode.SelectedIndex = 2;
                Check(Button(d, "试听 5 秒").Enabled && summary.Text.Contains("1 个已确认区间"),
                      "confirmed segment plan");
                CheckDialog(d, "transpose");
                Check(d.ClientSize == new Size(550,456) && scope.Left == 160 && scope.Width == 366 &&
                      Button(d,"执行转调").Left == 380, "transpose sheet matches original sizes and action spacing");
                var execute = (StudioButton)Button(d,"执行转调");
                Check(execute.Primary && RoundedFill(execute,execute.ClientRectangle) &&
                      Button(d,"取消").Left < Button(d,"试听 5 秒").Left && Button(d,"试听 5 秒").Left < execute.Left,
                      "transpose footer orders cancel preview and rounded primary action");
                scope.SelectedIndex = 1;
                Check(!Button(d, "执行转调").Enabled, "uncovered whole-track plan disabled");
                scope.SelectedIndex = 0;
                Button(d, "执行转调").PerformClick();
            });
            Check(State().L("rev") != revision && State().L("frames") == frames,
                  "execute transposition preserving duration");
            var edit = Field<ToolStrip>(f, "editBar");
            edit.Items.OfType<ToolStripButton>().Single(i => i.Text == "撤销").PerformClick();
            Check(State().Rows("keys") [0].S("name") == "E minor", "undo transpose");
            long removedId = State().Rows("keys") [0].L("id");
            Modal<Fields>(() => RightClick(wave, pixel(2L * rate), 12), "修正 Key 与设置目标",
                          d => Button(d, "删除识别区").PerformClick());
            Check(State().Rows("keys").All(k => k.L("id") != removedId) && State().L("frames") == frames,
                  "delete definition only");
            edit.Items.OfType<ToolStripButton>().Single(i => i.Text == "撤销").PerformClick();
            Field<NumericUpDown>(f, "windowSize").Value = 4.5m;
            Button(side, "应用识别参数").PerformClick();
            Wait(() => !Field<bool>(f, "analysing"), "whole track analysis");
            Check(State().Rows("keys").Any(k => k.B("confirmed") && k.S("name") == "E minor"),
                  "analysis preserves confirmed region");
            tool("分路");
            Application.DoEvents();
            var branch = f.Controls.Find("BranchWorkspace", true).Single();
            var groups = Desc(branch).OfType<GroupBox>().OrderBy(g => g.Text).ToArray();
            foreach(var group in groups) {
                VisibleControl(Desc(group).OfType<StudioChoice>().Single(c=>c.AccessibleName=="自动化参数"));
                VisibleControl(Desc(group).OfType<Button>().Single(c=>c.Text=="编辑"));
            }
            Check(groups.Length==3,"effect editor and automation selectors are fully visible on all three tracks");
            var track = groups[0];
            var graph = Desc(track).OfType<Canvas>().Single();
            CheckOutsideDismiss(f,()=>RightClick(graph,graph.Width/3,graph.Height/2),12,"branch automation context menu survives outside clicks");
            var gain = Desc(track).OfType<NumericUpDown>().Single(x => x.AccessibleName == "轨道音量 dB");
            var pointEditor = branch.Controls.Find("BranchPointEditor", true).Single();
            var secondGraph = Desc(groups[1]).OfType<Canvas>().Single();
            LeftClick(secondGraph,secondGraph.Width/3,secondGraph.Height/2);
            Check(Desc(pointEditor).OfType<Label>().Any(l => l.Visible && l.Text == groups[1].Text) &&
                  Desc(pointEditor).OfType<NumericUpDown>().Count(n => n.Visible) == 2,
                  "selecting second track switches the shared point editor");
            LeftClick(graph,graph.Width/3,graph.Height/2);
            var nums = Desc(pointEditor).OfType<NumericUpDown>().Where(x => x.Visible).ToArray();
            var time = nums.Single(x => x.DecimalPlaces == 6);
            var value = nums.Single(x => x.DecimalPlaces == 4);
            gain.Value = -4;
            Check(Desc(track).OfType<BranchFader>().Single().Value == -4, "track gain and fader linked");
            var start = (decimal)State().L("a") / rate;
            time.Value = start + 1;
            value.Value = -12;
            Button(pointEditor, "写入节点").PerformClick();
            time.Value = start + 2;
            value.Value = -6;
            Button(pointEditor, "写入节点").PerformClick();
            gain.Value = -9;
            Check(value.Value == -6, "fader leaves automation independent");
            Button(pointEditor, "删除节点").PerformClick();
            time.Value = start + 3;
            value.Value = -6;
            Button(pointEditor, "写入节点").PerformClick();
            LeftClick(graph, graph.Width / 3, graph.Height / 2);
            Check(time.Value > start && time.Value < time.Maximum, "branch graph positions point editor");
            if (!string.IsNullOrEmpty(vst)) {
                Action addPlugin = () => Modal<Form>(() => Button(groups[1], "＋").PerformClick(), "插入 VST3 音频效果器", d => {
                    var search = Desc(d).OfType<TextBox>().Single();
                    search.Text = Path.GetFileNameWithoutExtension(vst);
                    var list = Desc(d).OfType<ListBox>().Single();
                    list.SelectedItem = list.Items.Cast<object>().Single(
                        item => ((string)item.GetType().GetField("Path").GetValue(item))
                                    .Equals(vst, StringComparison.OrdinalIgnoreCase));
                    Button(d, "插入").PerformClick();
                });
                addPlugin();
                var inserts = Desc(groups[1]).OfType<ComboBox>().Single(x => x.AccessibleName == "插入效果器");
                var parameter = Desc(groups[1]).OfType<ComboBox>().Single(x => x.AccessibleName == "自动化参数");
                int parametersPerInsert = parameter.Items.Count;
                addPlugin();
                Check(inserts.SelectedIndex == 1 && parametersPerInsert > 1 && parameter.Items.Count == parametersPerInsert,
                      "new insert selected and automation lists only its parameters");
                parameter.SelectedIndex = 1;
                inserts.SelectedIndex = 0;
                Check(parameter.SelectedIndex == 0, "changing insert releases the previous parameter curve");
                parameter.SelectedIndex = 1;
                Desc(groups[1]).OfType<CheckBox>().Single(c => c.Text == "旁通").Checked = true;
                Check(parameter.SelectedIndex == 1, "bypass retains the selected automation parameter");
                Check(inserts.Text.Contains("旁通"), "VST3 insert and bypass through branch UI");
                Button(groups[1], "−").PerformClick();
                Button(groups[1], "−").PerformClick();
                Check(!inserts.Enabled && inserts.Text == "未插入效果", "remove VST3 through branch UI");
            }
            int px = graph.Width / 4, px2 = graph.Width / 2, py = graph.Height / 2;
            Mouse(graph, 0x201, px, py, 1);
            Mouse(graph, 0x202, px, py);
            Mouse(graph, 0x201, px2, py, 1);
            Mouse(graph, 0x202, px2, py);
            Mouse(graph, 0x201, px, py, 1);
            Mouse(graph, 0x200, px2 + 45, py, 1);
            Mouse(graph, 0x202, px2 + 45, py);
            Check(time.Value < start + (time.Maximum - start) * .501m,
                  "automation drag constrained by next point");
            Capture(f, "branch");
            Desc(groups[0]).OfType<CheckBox>().Single(c => c.Text == "Solo").Checked = true;
            Button(branch, "从光标试听").PerformClick();
            Check(Field<SourceSamples>(f, "playing") != null, "branch playback from cursor");
            var playingBranch=Field<SourceSamples>(f,"playing");
            long oldPosition=playingBranch.Position;
            gain.Value=-3;
            Check(Field<SourceSamples>(f,"playing")==playingBranch && playingBranch.Position>=oldPosition,
                  "branch fader preserves the running playback position");
            Button(branch, "停止").PerformClick();
            long pre = State().L("rev");
            Button(branch, "应用并返回").PerformClick();
            Check(f.Controls.Find("BranchWorkspace", true).Length == 0 && State().L("rev") != pre &&
                      State().L("frames") == frames,
                  "branch apply once and preserve frame count");
            tool("分路");
            long beforeCancel = State().L("rev");
            Button(f.Controls.Find("BranchWorkspace", true).Single(), "取消并返回").PerformClick();
            Check(State().L("rev") == beforeCancel, "cancel branch leaves audio unchanged");
            Native.Call("saved");
        }
    }
}
}
