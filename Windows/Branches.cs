using System;
using System.IO;
using System.Linq;
using System.Drawing;
using System.Diagnostics;
using System.Windows.Forms;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;
using D = System.Collections.Generic.Dictionary<string, object>;
namespace Shengke
{
partial class EditorForm
{
    class Plug
    {
        public string Path, Format;
        public override string ToString()
        {
            return Format + "    " + System.IO.Path.GetFileNameWithoutExtension(Path);
        }
    }
    static IEnumerable<Plug> FindPlug(string root, bool v3)
    {
        var found = new List<Plug>();
        if (!Directory.Exists(root))
            return found;
        var dirs = new Stack<string>();
        dirs.Push(root);
        while (dirs.Count != 0)
        {
            var dir = dirs.Pop();
            try
            {
                foreach (var path in Directory.EnumerateFileSystemEntries(dir))
                {
                    var attr = File.GetAttributes(path);
                    bool folder = (attr & FileAttributes.Directory) != 0;
                    string ext = Path.GetExtension(path);
                    if (ext.Equals(v3 ? ".vst3" : ".dll", StringComparison.OrdinalIgnoreCase))
                        found.Add(new Plug { Path = path, Format = v3 ? "VST3" : "VST2" });
                    else if (folder && (attr & FileAttributes.ReparsePoint) == 0)
                        dirs.Push(path);
                }
            }
            catch (UnauthorizedAccessException)
            {
            }
            catch (IOException)
            {
            }
        }
        return found;
    }
    void Plugins(Action<string> choose)
    {
        using (var f = new Form { Text = choose == null ? "插件列表" : "插入 VST3 音频效果器",
                                  Size = new Size(650, 490), StartPosition = FormStartPosition.CenterParent,
                                  Font = Font })
        {
            var list = new ListBox { Dock = DockStyle.Fill };
            var search = new TextBox { Dock = DockStyle.Top };
            var actions = new FlowLayoutPanel { Dock = DockStyle.Bottom, AutoSize = true };
            var title = new Label { Text = "搜索名称、格式或路径", AutoSize = true, Dock = DockStyle.Top };
            f.Controls.Add(list);
            f.Controls.Add(search);
            f.Controls.Add(title);
            f.Controls.Add(actions);
            string pf = Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),
                   common = Environment.GetFolderPath(Environment.SpecialFolder.CommonProgramFiles),
                   local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            List<Plug> all = null;
            Action filter = () =>
            {
                var words = search.Text.Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
                list.Items.Clear();
                foreach (var p in all.OrderBy(x => x.Path))
                    if (words.All(w => (p.Format + " " + p.Path)
                                           .IndexOf(w, StringComparison.CurrentCultureIgnoreCase) >= 0))
                        list.Items.Add(p);
            };
            Action refresh = () =>
            {
                all = FindPlug(Path.Combine(common, "VST3"), true)
                          .Concat(FindPlug(Path.Combine(local, @"Programs\Common\VST3"), true))
                          .ToList();
                if (choose == null)
                    foreach (var p in new[] { Path.Combine(pf, "VstPlugins"),
                                              Path.Combine(pf, @"Steinberg\VstPlugins"),
                                              Path.Combine(common, "VST2") })
                        all.AddRange(FindPlug(p, false));
                filter();
            };
            Action picked = () =>
            {
                var p = list.SelectedItem as Plug;
                if (p == null)
                    return;
                if (choose != null)
                {
                    choose(p.Path);
                    f.Close();
                }
                else
                {
                    string version =
                        File.Exists(p.Path) ? FileVersionInfo.GetVersionInfo(p.Path).FileVersion : "";
                    MessageBox.Show(f, p.Format + "   " + version + "\n" + p.Path, "插件信息");
                }
            };
            search.TextChanged += (s, e) => filter();
            list.DoubleClick += (s, e) => Safe(picked);
            Btn(actions, choose == null ? "查看信息" : "插入", picked);
            Btn(actions, "刷新", refresh);
            if (choose != null)
                Btn(actions, "浏览文件…",
                    () =>
                    {
                        using (var d = new OpenFileDialog {
                            Filter = "Windows VST3|*.vst3"
                        }) if (d.ShowDialog(f) == DialogResult.OK)
                        {
                            choose(d.FileName);
                            f.Close();
                        }
                    });
            refresh();
            Studio.DarkCaption(f);
            Studio.Theme(f);
            f.ShowDialog(this);
        }
    }
    static D Track(bool mute)
    {
        return J.Obj("faderDB", 0, "value", 0, "points", new List<D>(), "effects", new List<D>(), "mute", mute, "solo",
                     false);
    }
    Panel branchView;
    Action branchApply, branchPlay, branchLeave;
    long branchStart, branchCursor;
    Action branchTick, releaseBranch;
    static List<D> CurvePoints(D curve) {
        var points = curve["points"] as List<D>;
        if (points != null)
            return points;
        points = curve.Rows("points").ToList();
        curve["points"] = points;
        return points;
    }
    static double CurveValue(D curve, long at) {
        var points = CurvePoints(curve);
        if (points.Count == 0)
            return curve.N("value");
        var next = points.FirstOrDefault(p => p.L("frame") >= at);
        if (next == null)
            return points.Last().N("value");
        int i = points.IndexOf(next);
        if (i == 0 || next.L("frame") == at)
            return next.N("value");
        var prev = points[i - 1];
        double fraction = (at - prev.L("frame")) / (double)(next.L("frame") - prev.L("frame"));
        return prev.N("value") + fraction * (next.N("value") - prev.N("value"));
    }
    bool FinishBranchBeforeClosing()
    {
        if (branchView == null)
            return true;
        var choice = MessageBox.Show(this, "应用当前的分路设置？", "声刻", MessageBoxButtons.YesNoCancel,
                                     MessageBoxIcon.Question);
        if (choice == DialogResult.Cancel)
            return false;
        if (choice == DialogResult.Yes)
        {
            try
            {
                branchApply();
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, ex.Message);
                return false;
            }
        }
        else
            branchLeave();
        return true;
    }
    void Branches()
    {
        if (Frames == 0 || branchView != null || recording != null)
            return;
        if (analysing)
            Native.Call("analysisStop");
        Change("flush");
        Stop();
        long a = A == B ? 0 : A, b = A == B ? Frames : B;
        var tmp = new Scratch();
        var f = new Panel { Dock = DockStyle.Fill, Name = "BranchWorkspace", BackColor = Studio.Ground };
        try
        {
            var tracks = new[] { Track(false), Track(true), Track(true) };
            var editor = new FlowLayoutPanel { Dock = DockStyle.Fill, Padding = new Padding(10, 2, 8, 5),
                                               FlowDirection = FlowDirection.TopDown, WrapContents = false,
                                               AutoScroll = true };
            var actions = new FlowLayoutPanel { Dock = DockStyle.Bottom, AutoSize = true };
            var pointEditor = new Panel { Dock = DockStyle.Bottom, Height = 42, Name = "BranchPointEditor" };
            editor.BackColor = Studio.Ground;
            f.Controls.Add(new StudioScrollFrame(editor) { Dock = DockStyle.Fill });
            f.Controls.Add(pointEditor);
            f.Controls.Add(actions);
            string input = tmp.File("source.f32"), mixed = tmp.File("mix.f32");
            Native.Call("export", "a", a, "b", b, "path", input);
            double zoom = 1, start = 0;
            branchCursor = 0;
            var syncGains = new List<Action>();
            var graphs = new List<Canvas>();
            Action invalidate = () => {
                graphs.ForEach(g => g.Invalidate());
                syncGains.ForEach(sync => sync());
                positionClock.Invalidate();
            };
            bool rendered = false, prepared = false, closed = false;
            int generation = 0, activeGeneration = -1, mixRevision = 0;
            int rate = Rate, channels = Ch;
            var reloadTracks = new List<Action>();
            var debounce = new System.Windows.Forms.Timer { Interval = 180 };
            CancellationTokenSource refreshCancel = null;
            Func<D[]> mixControls = () => tracks.Select(t => J.Obj("mute", t.B("mute"), "solo", t.B("solo"),
                "faderDB", t.N("faderDB"), "value", t.N("value"), "points", CurvePoints(t))).ToArray();
            Action changed = () => {
                ++mixRevision;
                rendered = false;
                Native.Call("branchConfig", "tracks", mixControls());
                invalidate();
            };
            Func<Scratch,string[]> outputs = dir => new[] { dir.File("A.f32"),dir.File("B.f32"),dir.File("C.f32") };
            Func<string[],D> stemRequest = paths => (D)J.Parse(J.Json(J.Obj("cmd","stems","input",input,
                "outputs",paths,"rate",rate,"ch",channels,"tracks",tracks)));
            Action<string[]> installStems = paths => {
                Native.Call(prepared ? "branchReplace" : "branchOpen", "outputs",paths,
                    "a",a,"b",b,"tracks",mixControls());
                prepared = true;
            };
            debounce.Tick += async (sender,args) => {
                debounce.Stop();
                if (closed || !prepared) return;
                int revision = generation;
                var cancel = new CancellationTokenSource();
                refreshCancel = cancel;
                using (var cache = new Scratch()) {
                    try {
                        var paths = outputs(cache);
                        var request = stemRequest(paths);
                        await Task.Run(() => Runtime.Worker(request,cache,cancel.Token));
                        if (!closed && revision == generation) { installStems(paths); activeGeneration = revision; }
                    } catch (Exception ex) {
                        if (!closed && !cancel.IsCancellationRequested && revision == generation)
                            status.Text = "分路试听刷新失败   " + ex.Message;
                    } finally {
                        if (refreshCancel == cancel) refreshCancel = null;
                        cancel.Dispose();
                    }
                }
            };
            Action effectsChanged = () => {
                ++generation;
                if (refreshCancel != null) refreshCancel.Cancel();
                debounce.Stop();
                if (prepared) debounce.Start();
                changed();
            };
            changed();
            Action render = () =>
            {
                Stop();
                if (rendered)
                    return;
                Work("渲染分路", ct => Runtime.Worker(J.Obj("cmd", "mix", "input", input, "output", mixed,
                                                            "rate", Rate, "ch", Ch, "tracks", tracks),
                                                      tmp, ct));
                rendered = true;
            };
            Action preview = () =>
            {
                if (player != null)
                {
                    Stop();
                    return;
                }
                if (!prepared || activeGeneration != generation) {
                    debounce.Stop();
                    if (refreshCancel != null) refreshCancel.Cancel();
                    using (var cache = new Scratch()) {
                        var paths = outputs(cache);
                        var request = stemRequest(paths);
                        Work("准备分路试听", ct => Runtime.Worker(request,cache,ct));
                        installStems(paths);
                        activeGeneration = generation;
                    }
                }
                StartSound(branchCursor, b - a, null, null, false, false, true);
            };
            Action apply = () =>
            {
                render();
                st = (D)Native.Call("branch", "path", mixed, "rate", Rate, "ch", Ch);
                RefreshState();
                branchLeave();
            };
            foreach (int trackIndex in new[] { 0, 1, 2 })
            {
                int ix = trackIndex;
                var track = tracks[ix];
                var effects = (List<D>)track["effects"];
                var group = new TrackCard { Text = new[] { "A · 原声轨", "B · 效果轨", "C · 效果轨" }[ix],
                                           Width = 1020, Height = 150 };
                editor.Controls.Add(group);
                var left = new FlowLayoutPanel { Width = 295, Dock = DockStyle.Left, AutoScroll = true };
                var plot = new Canvas { Dock = DockStyle.Fill, BackColor = Color.FromArgb(32, 43, 53) };
                plot.SizeChanged += (s, e) => Studio.ClipCorners(plot, 6);
                graphs.Add(plot);
                var bottom = new FlowLayoutPanel { Dock = DockStyle.Fill, Visible = ix == 0, WrapContents = false,
                                                   Padding = new Padding(12, 5, 0, 0) };
                pointEditor.Controls.Add(bottom);
                Action refreshEditor = null;
                Action selectTrack = () => {
                    if (bottom.Visible) return;
                    foreach (Control other in pointEditor.Controls) other.Visible = other == bottom;
                    bottom.BringToFront();
                    if (refreshEditor != null) refreshEditor();
                };
                group.Enter += (s,e) => selectTrack();
                plot.MouseDown += (s,e) => selectTrack();
                group.Controls.Add(plot);
                group.Controls.Add(left);
                var mute = new StudioCheck { Text = "Mute", AutoSize = true, Checked = ix != 0 };
                var solo = new StudioCheck { Text = "Solo", AutoSize = true };
                left.Controls.Add(solo);
                left.Controls.Add(mute);
                mute.CheckedChanged += (s, e) =>
                {
                    track["mute"] = mute.Checked;
                    changed();
                };
                solo.CheckedChanged += (s, e) =>
                {
                    track["solo"] = solo.Checked;
                    changed();
                };
                var gain =
                    new StudioNumber { Minimum = -96, Maximum = 18,    DecimalPlaces = 2,
                                        Width = 80,    Increment = .5m, AccessibleName = "轨道音量 dB" };
                var fader = new BranchFader { Dock = DockStyle.Left, Width = 42, AccessibleName = "音量推子" };
                group.Controls.Add(fader);
                group.Controls.SetChildIndex(fader,1);
                left.SetFlowBreak(mute, true);
                left.Controls.Add(gain);
                var dbLabel = new Label { Text = "dB", AutoSize = true };
                left.Controls.Add(dbLabel);
                left.SetFlowBreak(dbLabel, true);
                bool syncGain = false;
                Action showGain = () => {
                    syncGain = true;
                    gain.Value = Math.Min(18, Math.Max(-96, (decimal)track.N("faderDB")));
                    fader.Value = gain.Value;
                    fader.Peak = playing == null ? 0 : playing.TrackPeaks[ix];
                    dbLabel.Text = gain.Value == -96 ? "−∞ dB" : "dB";
                    syncGain = false;
                };
                syncGains.Add(showGain);
                var fxlist = new StudioChoice { Width = 128, DropDownStyle = ComboBoxStyle.DropDownList,
                                                AccessibleName = "插入效果器" };
                left.Controls.Add(fxlist);
                var param = new StudioChoice { DropDownStyle = ComboBoxStyle.DropDownList, Width = 264, AccessibleName = "自动化参数" };
                var bypass = new StudioCheck { Text = "旁通", AutoSize = true, Enabled = false };
                Button removeEffect = null, editEffect = null;
                var curves = new List<D>();
                bool filling = false;
                D selectedPoint = null, grabbed = null;
                var val = new StudioNumber { DecimalPlaces = 4, Width = 96, Increment = .1m };
                var time = new StudioNumber { Minimum = (decimal)a / Rate,
                                               Maximum = (decimal)(b - 1) / Rate,
                                               Value = (decimal)a / Rate,
                                               DecimalPlaces = 6,
                                               Increment = .01m,
                                               Width = 94 };
                Func<D> curve = () => curves[Math.Max(0, param.SelectedIndex)];
                Func<double> low = () => param.SelectedIndex == 0 ? -96 : curve().N("min");
                Func<double> high = () => param.SelectedIndex == 0 ? 18 : curve().N("max");
                Action limits = () => {
                    selectedPoint = grabbed = null;
                    filling = true;
                    double min = low(), max = high();
                    val.Minimum = (decimal)Math.Max(-1e22, Math.Min(min, max));
                    val.Maximum = (decimal)Math.Min(1e22, Math.Max(min, max));
                    val.Value = Math.Max(val.Minimum,
                                         Math.Min(val.Maximum, (decimal)CurveValue(curve(), branchCursor)));
                    time.Value = (decimal)(a + branchCursor) / Rate;
                    filling = false;
                    plot.Invalidate();
                };
                Action refreshParameters = () => {
                    var previous = param.SelectedIndex >= 0 ? curves[param.SelectedIndex] : null;
                    curves.Clear();
                    param.Items.Clear();
                    curves.Add(track);
                    param.Items.Add("轨道音量 (dB)");
                    if (effects.Count > 0) {
                        var fx = effects[fxlist.SelectedIndex];
                        foreach (var p in fx.Rows("parameters")) {
                            curves.Add(p);
                            param.Items.Add(p.S("name") + " " + p.S("unit"));
                        }
                    }
                    param.SelectedIndex = Math.Max(0, curves.IndexOf(previous));
                };
                Action reload = () => {
                    filling = true;
                    int oldEffect = fxlist.SelectedIndex;
                    fxlist.Items.Clear();
                    foreach (var fx in effects)
                        fxlist.Items.Add((fx.B("bypass") ? "[旁通] " : "") + fx.S("name"));
                    fxlist.Enabled = effects.Count > 0;
                    if (effects.Count == 0) fxlist.Items.Add(ix == 0 ? "原声直通" : "未插入效果");
                    fxlist.SelectedIndex = Math.Min(fxlist.Items.Count-1,Math.Max(0,oldEffect));
                    editEffect.Enabled = bypass.Enabled = removeEffect.Enabled = effects.Count > 0;
                    bypass.Checked = effects.Count > 0 && effects[fxlist.SelectedIndex].B("bypass");
                    refreshParameters();
                    filling = false;
                    limits();
                };
                refreshEditor = limits;
                Action<string> insert = path =>
                {
                    var list = ((object[])Work("列出插件效果",
                                               ct => Runtime.Worker(J.Obj("cmd", "inspect", "path", path,
                                                                          "ch", Ch, "rate", Rate),
                                                                    tmp, ct), true))
                                   .Cast<D>()
                                   .ToArray();
                    if (list.Length == 0)
                        throw new InvalidOperationException("插件没有音频效果类别。");
                    int selected = 0;
                    if (list.Length > 1)
                        using (var dlg = new Fields("选择效果"))
                        {
                            var c = dlg.Choice("效果", list.Select(x => x.S("name")).ToArray(), 0);
                            dlg.OK();
                            if (dlg.ShowDialog(f) != DialogResult.OK)
                                return;
                            selected = c.SelectedIndex;
                        }
                    var req = new D(list[selected]);
                    req["cmd"] = "inspect";
                    req["ch"] = Ch;
                    req["rate"] = Rate;
                    var result = ((object[])Work("读取插件参数", ct => Runtime.Worker(req, tmp, ct), true))
                                     .Cast<D>()
                                     .First();
                    effects.Add(result);
                    reload();
                    fxlist.SelectedIndex = effects.Count - 1;
                    effectsChanged();
                };
                var addEffect = Btn(left, "＋", () => Plugins(insert));
                addEffect.AccessibleName = "插入插件";
                addEffect.Enabled = ix != 0;
                removeEffect = Btn(left, "−",
                        () =>
                        {
                            int idx = fxlist.SelectedIndex;
                            if (idx < 0)
                                return;
                            effects.RemoveAt(idx);
                            reload();
                            effectsChanged();
                        });
                removeEffect.AccessibleName = "移除插件";
                editEffect = Btn(left, "编辑", () => {
                    int index = fxlist.SelectedIndex;
                    var request = new D(effects[index]);
                    request["cmd"] = "editPlugin";
                    request["rate"] = rate;
                    request["ch"] = channels;
                    var result = ((object[])Work("编辑插件 · 关闭插件窗口后返回",
                        ct => Runtime.Worker(request,tmp,ct), true)).Cast<D>().Single();
                    effects[index] = result;
                    reload();
                    effectsChanged();
                });
                editEffect.AccessibleName = "打开插件原生编辑器";
                fxlist.SelectedIndexChanged += (s,e) => {
                    if (filling || effects.Count == 0 || fxlist.SelectedIndex < 0) return;
                    filling = true;
                    bypass.Checked = effects[fxlist.SelectedIndex].B("bypass");
                    refreshParameters();
                    filling = false;
                    limits();
                };
                bypass.CheckedChanged += (s,e) => {
                    if (filling || fxlist.SelectedIndex < 0 || effects.Count == 0) return;
                    effects[fxlist.SelectedIndex]["bypass"] = bypass.Checked;
                    reload();
                    effectsChanged();
                };
                foreach (var button in left.Controls.OfType<Button>())
                {
                    button.MinimumSize = Size.Empty;
                    button.AutoSize = false;
                    button.Size = new Size(36, 25);
                }
                left.SetFlowBreak(editEffect,true);
                left.Controls.Add(param);
                left.Controls.Add(bypass);
                left.Controls.SetChildIndex(bypass, left.Controls.GetChildIndex(dbLabel)+1);
                left.SetFlowBreak(dbLabel,false);
                left.SetFlowBreak(bypass,true);
                bottom.Controls.Add(new Label { Text = group.Text, Font = Studio.Strong, AutoSize = true });
                bottom.Controls.Add(new Label { Text = "时间（秒）", AutoSize = true });
                bottom.Controls.Add(time);
                bottom.Controls.Add(new Label { Text = "数值", AutoSize = true });
                bottom.Controls.Add(val);
                param.SelectedIndexChanged += (s, e) =>
                {
                    if (!filling && param.SelectedIndex >= 0)
                        limits();
                };
                Action<D, long, double> writePoint = (c, frame, value) => {
                    var pts = CurvePoints(c);
                    pts.RemoveAll(p => p.L("frame") == frame);
                    if (c != track && c.B("discrete"))
                        value = Math.Round(value);
                    var pt = J.Obj("frame", frame, "value", value);
                    pts.Add(pt);
                    pts.Sort((m, n) => m.L("frame").CompareTo(n.L("frame")));
                    if (c == curve())
                        selectedPoint = pt;
                };
                gain.ValueChanged += (s, e) => {
                    if (syncGain)
                        return;
                    track["faderDB"] = gain.Value;
                    changed();
                };
                fader.ValueChanged += (s, e) => {
                    if (!syncGain)
                        gain.Value = fader.Value;
                };
                Action curveChanged = () => { if (curve() == track) changed(); else effectsChanged(); };
                Action<bool> commitPoint = fromValue => {
                    var c = curve();
                    long frame = (long)Math.Round(time.Value * Rate) - a;
                    if (frame < 0 || frame >= b - a)
                        throw new ArgumentException("节点时间超出选区。");
                    double value = (double)val.Value;
                    if (c != track && c.B("discrete"))
                        value = Math.Round(value);
                    if ((c != track && !c.B("auto")) || (fromValue && CurvePoints(c).Count == 0))
                        c["value"] = value;
                    else {
                        if (selectedPoint != null)
                            CurvePoints(c).Remove(selectedPoint);
                        writePoint(c, frame, value);
                    }
                    branchCursor = frame;
                    curveChanged();
                };
                Btn(bottom, "写入节点", () => commitPoint(false));
                Action removePoint = () => {
                    if (selectedPoint != null)
                        CurvePoints(curve()).Remove(selectedPoint);
                    selectedPoint = grabbed = null;
                    curveChanged();
                };
                Btn(bottom, "删除节点", removePoint);
                foreach (var entry in new[] { time, val })
                    entry.KeyDown += (s, e) => {
                        if (e.KeyCode != Keys.Enter)
                            return;
                        Safe(() => commitPoint(s == val));
                        e.SuppressKeyPress = true;
                    };
                Func<long, int> xAt = frame =>
                    (int)Math.Max(-32000, Math.Min(32000, (frame - start) / (b - a) * zoom * plot.Width));
                Func<int, long> atX = x => Math.Max(
                    0, Math.Min(b - a - 1,
                                (long)Math.Round(start + (b - a) * x / (zoom * Math.Max(1, plot.Width)))));
                Func<double, int> yAt = v =>
                    (int)((1 - (curve() == track ? GainPosition(v) : (v - low()) / Math.Max(1e-10, high() - low()))) * (plot.Height - 10)) + 5;
                Func<int, double> atY = y => curve() == track ? GainAtPosition(1-(y-5)/(double)Math.Max(1,plot.Height-10)) : Math.Min(
                    high(),
                    Math.Max(low(), low() + (high() - low()) *
                                                (1 - (y - 5) / (double)Math.Max(1, plot.Height - 10))));
                Func<Point, D> nearest = p => CurvePoints(curve()).FirstOrDefault(
                    v => Math.Abs(xAt(v.L("frame")) - p.X) < 8 && Math.Abs(yAt(v.N("value")) - p.Y) < 8);
                Action<D> select = p => {
                    selectedPoint = p;
                    if (p != null)
                        branchCursor = p.L("frame");
                    time.Value = (decimal)(a + branchCursor) / Rate;
                    val.Value =
                        Math.Max(val.Minimum,
                                 Math.Min(val.Maximum, (decimal)(p == null ? CurveValue(curve(), branchCursor)
                                                                           : p.N("value"))));
                    invalidate();
                };
                var color = new[] { Studio.Mint, Color.CornflowerBlue, Color.SandyBrown }[ix];
                var waveCache = new PeakCache();
                plot.Paint += (s, e) =>
                {
                    if (param.SelectedIndex < 0 || plot.Width <= 0 || busy)
                        return;
                    if (waveCache.Revision != mixRevision || waveCache.Data == null || waveCache.Start != start ||
                        waveCache.Span != (b - a) / zoom || waveCache.Width != plot.Width) {
                        waveCache.Start = start;
                        waveCache.Span = (b - a) / zoom;
                        waveCache.Width = plot.Width;
                        waveCache.Revision = mixRevision;
                        waveCache.Data = new float[plot.Width * 2];
                        Native.sk_branch_peaks(ix, a, a + start, waveCache.Span, plot.Width, waveCache.Data);
                    }
                    var peaks = waveCache.Data;
                    float mid = plot.Height * .5f;
                    using (var pen = new Pen(Color.FromArgb(59, 101, 112))) for (int x = 0; x < plot.Width;
                                                                                 x++)
                        e.Graphics.DrawLine(pen, x, mid - peaks[x * 2] * mid, x,
                                            mid - peaks[x * 2 + 1] * mid);
                    int spacing = Math.Max(1, plot.Width / 4);
                    for (int x = 0; x < plot.Width; x += spacing)
                        TextRenderer.DrawText(e.Graphics, Timecode(a + atX(x), Rate), Studio.Small,
                                              new Point(x, 0), Studio.Dim);
                    if (curve() == track) {
                        int zero = yAt(0);
                        e.Graphics.DrawLine(Pens.SlateGray, 0, zero, plot.Width, zero);
                    }
                    var pts = CurvePoints(curve());
                    int lastX = 0, lastY = yAt(pts.Count == 0 ? curve().N("value") : pts[0].N("value"));
                    using (var line = new Pen(color, 2)) using (var dot = new SolidBrush(color)) {
                        foreach (var p in pts) {
                            int x = xAt(p.L("frame")), y = yAt(p.N("value"));
                            e.Graphics.DrawLine(line, lastX, lastY, x, y);
                            e.Graphics.FillEllipse(p == selectedPoint ? Brushes.White : dot, x - 3, y - 3, 7,
                                                   7);
                            lastX = x;
                            lastY = y;
                        }
                        e.Graphics.DrawLine(line, lastX, lastY, plot.Width, lastY);
                    }
                    long head = playing == null ? branchCursor : playing.Position;
                    e.Graphics.DrawLine(Pens.White, xAt(head), 0, xAt(head), plot.Height);
                };
                var nodeMenu = new ContextMenuStrip();
                var deleteNode = Item(nodeMenu.Items, "删除自动化节点", removePoint);
                Item(nodeMenu.Items, "清除当前参数的自动化", () => {
                    curve()["value"] = CurveValue(curve(), branchCursor);
                    CurvePoints(curve()).Clear();
                    selectedPoint = null;
                    curveChanged();
                });
                FormatMenu(nodeMenu);
                f.Disposed += (sender, args) => {
                    if (nodeMenu.Visible) nodeMenu.Close();
                    nodeMenu.Dispose();
                };
                plot.MouseDown += (s, e) =>
                    Safe(() =>
                         {
                             plot.Focus();

                             var p = nearest(e.Location);
                             if (e.Button == MouseButtons.Left && (ModifierKeys & Keys.Alt) != 0) {
                                 if (p != null) { select(p); removePoint(); }
                                 return;
                             }
                             branchCursor = atX(e.X);
                             select(p);
                             if (e.Button == MouseButtons.Right)
                             {
                                 deleteNode.Enabled = p != null;
                                 nodeMenu.Show(plot, e.Location);
                                 return;
                             }
                             if (e.Button != MouseButtons.Left)
                                 return;
                             if (p == null && Math.Abs(yAt(CurveValue(curve(),branchCursor))-e.Y) <= 8 && (curve() == track || curve().B("auto"))) {
                                 writePoint(curve(), branchCursor, atY(e.Y));
                                 curveChanged();
                                 select(selectedPoint);
                             }
                             grabbed = selectedPoint;
                             plot.Capture = grabbed != null;
                         });
                plot.MouseMove += (s, e) => {
                    if (grabbed == null || !plot.Capture)
                        return;
                    var pts = CurvePoints(curve());
                    int i = pts.IndexOf(grabbed);
                    if (i < 0)
                        return;
                    long lo = i == 0 ? 0 : pts[i - 1].L("frame") + 1;
                    long hi = i + 1 == pts.Count ? b - a - 1 : pts[i + 1].L("frame") - 1;
                    grabbed["frame"] = Math.Max(lo, Math.Min(hi, atX(e.X)));
                    double value = atY(e.Y);
                    grabbed["value"] = curve() != track && curve().B("discrete") ? Math.Round(value) : value;
                    curveChanged();
                    select(grabbed);
                };
                plot.MouseUp += (s, e) => {
                    grabbed = null;
                    plot.Capture = false;
                };
                plot.KeyDown += (s, e) => {
                    if (e.KeyCode == Keys.Delete || e.KeyCode == Keys.Back) {
                        removePoint();
                        e.Handled = true;
                    }
                };
                plot.MouseWheel += (s, e) =>
                {
                    double focus = atX(e.X);
                    if ((ModifierKeys & System.Windows.Forms.Keys.Shift) != 0)
                        start -= (b - a) / zoom * .1 * Math.Sign(e.Delta);
                    else
                    {
                        zoom = Math.Max(1, Math.Min(b - a, zoom * Math.Pow(1.4, e.Delta / 120.0)));
                        start = focus - (b - a) * e.X / (zoom * plot.Width);
                    }
                    start = Math.Max(0, Math.Min((b - a) * (1 - 1 / zoom), start));
                    invalidate();
                };
                reloadTracks.Add(() => {
                    mute.Checked = track.B("mute");
                    solo.Checked = track.B("solo");
                    reload();
                    showGain();
                });
                reload();
            }
            editor.SizeChanged += (s, e) =>
            {
                foreach (Control c in editor.Controls)
                    c.Width = Math.Max(760, editor.ClientSize.Width - 24);
            };
            var intro = new Panel { Dock = DockStyle.Top, Height = 60, Padding = new Padding(18,3,12,2) };
            var caption = new Label { Text = "分路处理 · A 原声 / B、C 效果轨", Font = Studio.Title,
                                      Dock = DockStyle.Top, Height = 32 };
            var hint = new Label { Text = "单击曲线加点 · 拖动调整 · Alt 点节点删除 · 滚轮缩放 · Shift 横移     B、C 默认静音",
                                   Font = Studio.Small, Dock = DockStyle.Fill, AutoEllipsis = true };
            intro.Controls.Add(hint);
            intro.Controls.Add(caption);
            f.Controls.Add(intro);
            actions.Padding = new Padding(12, 4, 12, 5);
            Btn(actions, "从光标试听", preview);
            Btn(actions, "停止", Stop);
            Btn(actions, "保存预制", () => SaveBranchPreset(tracks));
            Btn(actions, "加载预制", () => {
                if (LoadBranchPreset(tracks,tmp,rate,channels)) {
                    reloadTracks.ForEach(refresh => refresh());
                    effectsChanged();
                }
            });
            var cancelBranch = Btn(actions, "取消并返回", () => branchLeave());
            var applyBranch = Btn(actions, "应用并返回", apply);
            actions.Resize += (s, e) => {
                int free = actions.ClientSize.Width - actions.Padding.Horizontal - applyBranch.Width -
                    cancelBranch.Width - actions.Controls.Cast<Control>().Take(4).Sum(c => c.Width+c.Margin.Horizontal) - 20;
                cancelBranch.Margin = new Padding(Math.Max(3, free), 3, 3, 3);
            };
            Studio.Theme(f);
            f.BackColor = editor.BackColor = Studio.Ground;
            hint.ForeColor = Studio.Dim;
            foreach (Control group in editor.Controls)
                group.Margin = new Padding(2, 4, 4, 4);
            releaseBranch = () =>
            {
                closed = true;
                debounce.Stop();
                debounce.Dispose();
                if (refreshCancel != null) refreshCancel.Cancel();
                Stop();
                Native.Call("branchClose");
                branchTick = branchPlay = branchLeave = branchApply = releaseBranch = null;
                branchView = null;
                tmp.Dispose();
            };
            branchLeave = () =>
            {
                releaseBranch();
                workspace.Controls.Remove(f);
                f.Dispose();
                split.Visible = true;
                editBar.Parent.Visible = true;
                foreach (ToolStripMenuItem tab in appMenu.DropDownItems)
                    tab.Enabled = true;
                RefreshState();
                wave.Focus();
            };
            branchView = f;
            branchStart = a;
            branchTick = () => {
                foreach (var g in graphs) g.Cursor=(ModifierKeys & Keys.Alt)!=0 ? AutomationCursor : Cursors.Arrow;
                if (playing != null) invalidate();
            };
            tools.Enabled = false;
            branchPlay = preview;
            branchApply = apply;
            split.Visible = false;
            editBar.Parent.Visible = false;
            foreach (ToolStripMenuItem tab in appMenu.DropDownItems)
                tab.Enabled = tab.Text == "文件" || tab.Text == "帮助";
            workspace.Controls.Add(f);
            f.BringToFront();
            f.Show();
            UpdateTransport();
            status.Text =
                "分路处理   ·   单击曲线添加节点，拖动调整，右键删除或清除自动化，输入时间和数值后按回车";
        }
        catch
        {
            if (branchView != null && branchLeave != null)
                branchLeave();
            else
            {
                f.Dispose();
                tmp.Dispose();
            }
            throw;
        }
    }
}
}
