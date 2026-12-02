using System;
using System.IO;
using System.Linq;
using System.Drawing;
using System.Windows.Forms;
using System.Collections.Generic;
using System.Text;
using System.Text.RegularExpressions;
using NAudio.CoreAudioApi;
using D = System.Collections.Generic.Dictionary<string, object>;
namespace Shengke
{
partial class EditorForm
{
    static readonly string[] Notes12 = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    static readonly string[] Keys24 =
        Notes12.Select(n => n + " major").Concat(Notes12.Select(n => n + " minor")).ToArray();
    bool analysing;
    readonly Label analysisStatus = new Label { AutoSize = true };
    readonly ProgressBar keyProgress = new StudioProgress { Width = 230, Height = 8 };
    readonly Label planStatus = new Label { Width = 230, Height = 38 };
    readonly Label regionStatus = new Label { Width = 230, Height = 29 };
    readonly ComboBox correction = new StudioChoice();
    readonly TextBox keyStart = new TextBox(), keyEnd = new TextBox();
    readonly Label referenceStatus = new Label { AutoSize = true, ForeColor = Studio.Dim };
    Button confirmRegion, analyseButton, auditionButton;
    void ShowKeys() {
        sidebar.SelectedIndex = 2;
        if (!analysing) {
            windowSize.Value = (decimal)st.N("window");
            minimumSize.Value = (decimal)st.N("minimum");
        }
        if (Frames > 0 && !analysing && !st.B("analysed"))
            Analyse();
    }
    void RefreshKeyInspector() {
        var regions = st.Rows("keys");
        var k = regions.FirstOrDefault(x => x.L("id") == focusedKey);
        int pending = regions.Count(x => x.S("target") != "");
        planStatus.Text = "待执行 " + pending + " 个区间 · 默认 " + settings.S("target") +
                          Environment.NewLine + "右键 Key 块可分割、设置目标或删除识别区";
        correction.Enabled = keyStart.Enabled = keyEnd.Enabled = confirmRegion.Enabled = k != null;
        correction.Text = k == null ? "" : k.S("name");
        keyStart.Text = k == null ? "" : (k.L("a") / (double)Rate).ToString("F9");
        keyEnd.Text = k == null ? "" : (k.L("b") / (double)Rate).ToString("F9");
        regionStatus.Text =
            k == null ? "点击波形上方的调性区间"
                      : k.S("label") + " · " +
                            (k.B("confirmed") ? "已确认" : "识别置信度 " + k.N("confidence").ToString("P0"));
        keyList.SelectedIndex = k == null ? -1 : Array.IndexOf(regions, k);
    }
    static string KeyInput(string text) {
        return text.Trim().Replace("♯", "#").Replace("♭", "b").Replace("−", "-");
    }
    async void Analyse()
    {
        if (Frames == 0)
            return;
        sidebar.SelectedIndex = 2;
        if (analysing)
        {
            Native.Call("analysisStop");
            return;
        }
        decimal window = windowSize.Value, minimum = minimumSize.Value;
        analysing = true;
        analyseButton.Text = "取消识别";
        keyProgress.Value = 0;
        Native.Call("analysisBegin");
        try
        {
            await System.Threading.Tasks.Task.Run(
                () => Native.Call("analysisRun", "window", window, "minimum", minimum));
            while (busy && !IsDisposed)
                await System.Threading.Tasks.Task.Delay(50);
            if (IsDisposed)
                return;
            bool applied = (bool)Native.Call("analysisFinish");
            analysisStatus.Text = applied ? "识别完成" : "音频或标记已更改，请重新分析";
            st = (D)Native.Call("state");
            RefreshState();
        }
        catch (Exception ex)
        {
            if (!IsDisposed)
            {
                Native.Call("analysisStop");
                analysisStatus.Text = ex.Message;
            }
        }
        finally
        {
            analysing = false;
            if (!IsDisposed) {
                analyseButton.Text = "应用识别参数";
                keyProgress.Value = st.B("analysed") ? 100 : 0;
            }
        }
    }
    void Pending()
    {
        if (Frames == 0 || !st.Rows("keys").Any(k => k.S("target") != ""))
            return;
        st = Work("执行移调目标", ct => (D)Native.Call("transpose", "mode", "pending"));
        RefreshState();
    }
    void Transpose()
    {
        if (Frames == 0)
            return;
        Stop();
        if (analysing)
            Native.Call("analysisStop");
        using (var f = new Fields("执行转调", 550, 456)) {
            f.Caption(f.Text, 24, 14, 502, 38, Studio.Title);
            Func<string, string[], int, bool, ComboBox> picker = (label, items, y, editable) => {
                f.Caption(label, 24, y, 125, 28);
                return f.Place(Fields.KeyChoice(label, items, 0, editable), 160, y, 366, 28);
            };
            var scope = picker("处理范围", A < B ? new[] { "当前选区", "整曲" } : new[] { "整曲" }, 65, false);
            var style = picker("转调方式", new[] { "直接输入半音", "目标 Key · 统一升降，保留转调关系",
                               "各段统一到同一目标 Key" }, 109, false);
            var src = picker("参考原 Key", Keys24, 152, true);
            var dst = picker("目标 Key", Keys24, 193, true);
            f.Caption("升降半音", 24, 240, 125, 28);
            var shift = f.Place(Fields.Number("升降半音", 0, -24, 24), 160, 240, 94, 28);
            f.Step(shift, -1, 262, 240, 30);
            f.Step(shift, 1, 298, 240, 30);
            f.Caption("±24 半音，支持小数\n速度与时长保持不变", 350, 236, 176, 36, Studio.Small);
            var summary = f.Place(new PlanSummary { AccessibleName = "处理计划" }, 24, 294, 502, 74);
            Func<D> plan = () =>
                J.Obj("mode", new[] { "direct", "uniform", "normalize" }[style.SelectedIndex], "steps",
                      shift.Value, "source", KeyInput(src.Text), "target", KeyInput(dst.Text), "a",
                      scope.Text == "整曲" ? 0 : A, "b", scope.Text == "整曲" ? Frames : B);
            var cancel = f.Action("取消", f.Close);
            f.CancelButton = cancel;
            var apply = f.Action("执行转调", () => Safe(() => {
                                                 var j = plan();
                                                 j["cmd"] = "transpose";
                                                 st = Work("执行转调", ct => (D)Native.Call(j));
                                                 RefreshState();
                                                 f.Close();
                                             }));
            f.AcceptButton = apply;
            var preview =
                f.Action("试听 5 秒", () => Safe(() => {
                                          if (playing != null) {
                                              Stop();
                                              return;
                                          }
                                          var j = plan();
                                          StartSound(j.L("a"), Math.Min(j.L("b"), j.L("a") + 5L * Rate), j,
                                                     null, false, false);
                                      }));
            ((StudioButton)apply).Primary = true;
            f.Place(cancel, 24, 396, 146, 34);
            f.Place(preview, 202, 396, 146, 34);
            f.Place(apply, 380, 396, 146, 34);
            bool updating = false;
            Action update = () => {
                if (updating)
                    return;
                updating = true;
                try {
                    Stop();
                    int mode = style.SelectedIndex;
                    src.Enabled = mode == 1;
                    dst.Enabled = mode != 0;
                    shift.Enabled = mode == 0;
                    var req = plan();
                    req["cmd"] = "pitchInfo";
                    var ops = ((object[])Native.Call(req)).Cast<D>().ToArray();
                    apply.Enabled = preview.Enabled = ops.Length > 0;
                    if (ops.Length == 0)
                        summary.Text = "此范围已删除识别区，将跳过移调。";
                    else {
                        if (mode == 1)
                            shift.Value = (decimal)ops[0].N("steps");
                        summary.Text =
                            (mode == 0   ? "速度与时长保持不变，Ctrl+Z 一次撤销。"
                             : mode == 1 ? "统一升降，保留各段相对转调关系。"
                                         : ops.Length + " 个已确认区间分别转调。") +
                            Environment.NewLine +
                            string.Join(Environment.NewLine,
                                        ops.Select(op => Timecode(op.L("a"), Rate) + " → " +
                                                         Timecode(op.L("b"), Rate) + "  " +
                                                         op.N("steps").ToString("+0.00;-0.00;0.00") +
                                                         " 半音"));
                    }
                } catch (Exception ex) {
                    summary.Text = ex.Message;
                    apply.Enabled = preview.Enabled = false;
                } finally {
                    updating = false;
                }
            };
            Action dominant = () => {
                var req = plan();
                req["cmd"] = "dominant";
                string name = (string)Native.Call(req);
                src.Text = name == "未确定 Key" ? "" : name;
            };
            src.SelectedIndex = -1;
            dst.SelectedIndex = -1;
            dominant();
            dst.Text = src.Text == "" ? "C major" : src.Text;
            scope.SelectedIndexChanged += (s, e) => {
                dominant();
                update();
            };
            style.SelectedIndexChanged += (s, e) => update();
            shift.ValueChanged += (s, e) => update();
            src.TextChanged += (s, e) => update();
            dst.TextChanged += (s, e) => update();
            update();
            using (var timer = new System.Windows.Forms.Timer { Interval = 100 }) {
                timer.Tick += (s, e) => preview.Text = playing == null ? "试听 5 秒" : "停止试听";
                timer.Start();
                f.FormClosed += (s, e) => Stop();
                f.ShowDialog(this);
            }
        }
    }
    Fields keyPopover;
    void KeyDialog(D k, long at)
    {
        if (Frames == 0 || recording != null)
            return;
        if (analysing)
            Native.Call("analysisStop");
        Stop();
        long left = 0, right = Frames;
        if (k == null)
        {
            if (at >= Frames || KeyAt(at) != null)
                return;
            foreach (var n in st.Rows("keys"))
            {
                if (n.L("b") <= at)
                    left = Math.Max(left, n.L("b"));
                if (n.L("a") > at)
                    right = Math.Min(right, n.L("a"));
            }
        } else {
            left = k.L("a");
            right = k.L("b");
            focusedKey = k.L("id");
        }
        sidebar.SelectedIndex = 2;
        if (keyPopover != null) {
            keyPopover.Close();
            if (keyPopover != null) return;
        }
        var f = new Fields(k == null ? "新建 Key 定义块" : "修正 Key 与设置目标", 320, k == null ? 296 : 360);
        var timer = new System.Windows.Forms.Timer { Interval = 100 };
        try {
            long revision = st.L("rev");
            var name = Fields.KeyChoice("当前 Key", Keys24, 0, true);
            name.SelectedIndex = -1;
            name.Text = k == null ? "" : k.S("label");
            double max = Frames / (double)Rate;
            NumericUpDown a = null, b = null;
            if (k == null) {
                f.Caption("新建 Key 定义块", 16, 12, 288, 27, Studio.Brand);
                f.Caption("当前调号（不是移调目标）", 16, 47, 288, 22);
                f.Place(name, 16, 73, 288, 28);
                f.Caption("起点（秒）", 16, 109, 90, 28);
                f.Caption("终点（秒）", 16, 147, 90, 28);
                a = f.Place(Fields.Number("起点（秒）", left / (double)Rate, 0, max, 9, .01), 110, 109, 194, 28);
                b = f.Place(Fields.Number("终点（秒）", right / (double)Rate, 0, max, 9, .01), 110, 147, 194, 28);
            } else {
                f.Caption("当前 Key · 修正识别", 16, 57, 288, 24, Studio.Strong);
                f.Place(name, 16, 87, 180, 29);
            }
            bool detecting = false, closing = false;
            Action updateTarget = null;
            var cancel = f.Action("取消", f.Close);
            f.CancelButton = cancel;
            if (k == null) f.Place(cancel, 16, 250, 90, 30);
            var confirm =
                f.Action(k == null ? "创建定义块" : "确认修正",
                         () => Safe(() => {
                             if (st.L("rev") != revision) { f.Close(); return; }
                             Change("key", "action", k == null ? "create" : "confirm", "id",
                                    k == null ? 0 : k.L("id"), "a", k == null ? (long)Math.Round(a.Value * Rate) : k.L("a"), "b",
                                    k == null ? (long)Math.Round(b.Value * Rate) : k.L("b"), "name", KeyInput(name.Text));
                             if (k == null) {
                                 var created = KeyAt((long)Math.Round(a.Value * Rate));
                                 if (created != null)
                                     focusedKey = created.L("id");
                                 RefreshState();
                                 f.Close();
                             } else {
                                 revision = st.L("rev");
                                 k = st.Rows("keys").First(x => x.L("id") == focusedKey);
                                 name.Text = k.S("label");
                                 updateTarget();
                             }
                         }));
            f.AcceptButton = confirm;
            if (k == null) {
                f.Place(confirm, 172, 250, 132, 30);
                confirm.Enabled = false;
                name.TextChanged += (s, e) => confirm.Enabled = !detecting && name.Text.Trim().Length > 0;
                var progress = f.Place(new StudioProgress { AccessibleName = "参考调性识别" }, 16, 184, 288, 6);
                var status = f.Place(new Label { AccessibleName = "识别状态",
                                                Text = "正在识别点击位置之后的音频…" }, 16, 199, 288, 42);
                timer.Tick += (s, e) => progress.Value = Convert.ToInt32(Native.Call("guessProgress"));
                f.FormClosing += (s, e) => {
                    if (detecting) {
                        closing = true;
                        f.Enabled = false;
                        e.Cancel = true;
                        Native.Call("guessStop");
                    }
                };
                f.Shown += async (s, e) => {
                    detecting = true;
                    try
                    {
                        long end = Math.Min(right, at + 20L * Rate);
                        Native.Call("guessBegin", "a", at, "b", end);
                        timer.Start();
                        var result =
                            (string)await System.Threading.Tasks.Task.Run(() => Native.Call("guessRun"));
                        if (!closing && name.Text == "" && result != "未确定 Key")
                            name.Text = result;
                        status.Text = "参考结果：" + result + "。可手动选择当前调号。";
                        progress.Value = 100;
                    } catch (Exception ex) {
                        status.Text = ex.Message + " · 可手动输入当前调号。";
                    } finally {
                        timer.Stop();
                        detecting = false;
                        confirm.Enabled = name.Text.Trim().Length > 0;
                        if (closing)
                            f.Close();
                    }
                };
            } else {
                f.Place(confirm, 206, 87, 98, 29);
                f.Caption("转到目标 Key", 16, 133, 288, 24, Studio.Strong);
                var target = new TextBox { AccessibleName = "目标调号 / 半音",
                    Text = k.S("target") == "" ? settings.S("target") : k.S("target") };
                f.Place(new StudioInput(target), 16, 168, 180, 29);
                f.Caption("升降半音", 16, 209, 80, 29);
                var semis = f.Place(Fields.Number("升降半音", 0, -24, 24), 138, 209, 124, 29);
                semis.TextAlign = HorizontalAlignment.Center;
                f.Step(semis, -1, 98, 209, 32);
                f.Step(semis, 1, 270, 209, 34);
                var display = f.Caption("", 16, 250, 288, 40);
                display.AccessibleName = "目标预览";
                f.Caption("输入 1= 调号可记为默认；加减按半音调整。\n点「设置目标」确认，再统一执行移调。",
                          16, 305, 288, 40, Studio.Small);
                var set = f.Action("设置目标", () => Safe(() => {
                    if (st.L("rev") != revision) { f.Close(); return; }
                                                   string value = KeyInput(target.Text);
                                                   Change("key", "action", "target", "id", k.L("id"),
                                                          "target", value);
                                                   if (value.StartsWith("1=")) {
                                                       settings["target"] = value;
                                                       Runtime.SaveSettings(settings);
                                                   }
                                                   f.Close();
                                               }));
                f.Place(set, 206, 168, 98, 29);
                name.Enter += (s,e) => f.AcceptButton = confirm;
                target.Enter += (s,e) => f.AcceptButton = set;
                semis.Enter += (s,e) => f.AcceptButton = set;
                bool filling = false;
                updateTarget = () => {
                    if (filling)
                        return;
                    filling = true;
                    try {
                        var draft = (D)Native.Call("keyDraft", "id", k.L("id"), "name", KeyInput(name.Text),
                                                   "target", KeyInput(target.Text));
                        semis.Value = Math.Round((decimal)draft.N("steps"), 2);
                        display.Text = k.S("label") + " → " + draft.S("destination") + Environment.NewLine +
                                       "升降 " + semis.Value.ToString("+0.00;-0.00;0.00") +
                                       " 半音 · 执行后应用";
                        set.Enabled = true;
                    } catch (Exception ex) {
                        display.Text = ex.Message;
                        set.Enabled = false;
                    } finally {
                        filling = false;
                    }
                };
                semis.ValueChanged += (s, e) => {
                    if (!filling)
                        target.Text =
                            semis.Value.ToString("0.##", System.Globalization.CultureInfo.InvariantCulture);
                };
                target.TextChanged += (s, e) => updateTarget();
                name.TextChanged += (s, e) => updateTarget();
                updateTarget();
                var remove = f.Action("删除识别区", () => Safe(() => {
                                           if (st.L("rev") != revision) { f.Close(); return; }
                                           Change("key", "action", "delete", "id", k.L("id"));
                                           focusedKey = -1;
                                           RefreshState();
                                           f.Close();
                                       }));
                var splitKey = f.Action("分割 Key 块", () => Safe(() => {
                    if (st.L("rev") != revision) { f.Close(); return; }
                    Change("key","action","split","id",k.L("id"),"frame",at);
                    focusedKey = KeyAt(at).L("id");
                    RefreshState();
                    f.Close();
                }));
                splitKey.Enabled = at > left && at < right;
                tips.SetToolTip(splitKey, "在右键位置 " + PreciseTime(at) + " 分开，两段可独立设置");
                f.Place(splitKey, 16, 14, 140, 29);
                f.Place(remove, 164, 14, 140, 29);
                name.TabIndex = 0;
            }
            keyPopover = f;
            f.FormClosed += (s,e) => { keyPopover = null; timer.Dispose(); };
            f.ShowPopover(this, wave.PointToScreen(new Point(Math.Max(0,Math.Min(wave.Width-1,Pixel(at))), KeyHeight)));
        } catch {
            keyPopover = null;
            timer.Dispose();
            f.Dispose();
            throw;
        }
    }
    void Devices()
    {
        if (recording != null)
            throw new InvalidOperationException("请先停止录音。");
        Stop();
        using (var f = new Fields("音频设备与 I/O")) using (var enumerator = new MMDeviceEnumerator())
        {
            var updates = new List<Action>();
            var reload = new List<Action>();
            foreach (bool input in new[] { true, false })
            {
                string p = input ? "in" : "out", which = input ? "input" : "output",
                       side = input ? "录音" : "播放";
                var flow = input ? DataFlow.Capture : DataFlow.Render;
                var combo = f.Choice(side + "声卡", new[] { "系统默认" }, 0);
                var ids = new List<string>();
                var channels = new List<int>();
                var mode =
                    f.Choice(side + "模式", new[] { "自动", "单声道", "双声道" }, settings.I(p + "Mode"));
                var l = f.Num("左 / 单声道", settings.I(p + "L") + 1, 1, 64, 0);
                var r = f.Num("右声道", settings.I(p + "R") + 1, 1, 64, 0);
                Action refresh = () =>
                {
                    string selected = ids.Count > 0 && combo.SelectedIndex >= 0 ? ids[combo.SelectedIndex]
                                                                                : settings.S(which);
                    combo.Items.Clear();
                    ids.Clear();
                    channels.Clear();
                    combo.Items.Add("系统默认");
                    ids.Add("");
                    int defaultCh = 0;
                    try
                    {
                        using (var dev = Output.Device(flow, "")) defaultCh =
                            dev.AudioClient.MixFormat.Channels;
                    }
                    catch
                    {
                    }
                    channels.Add(defaultCh);
                    foreach (var dev in enumerator.EnumerateAudioEndPoints(flow, DeviceState.Active))
                        using (dev)
                        {
                            combo.Items.Add(dev.FriendlyName);
                            ids.Add(dev.ID);
                            channels.Add(dev.AudioClient.MixFormat.Channels);
                        }
                    int index = ids.IndexOf(selected);
                    if (index < 0)
                    {
                        combo.Items.Add("已断开设备");
                        ids.Add(selected);
                        channels.Add(0);
                        index = ids.Count - 1;
                    }
                    combo.SelectedIndex = index;
                };
                refresh();
                reload.Add(refresh);
                updates.Add(() =>
                            {
                                int i = combo.SelectedIndex;
                                int ch = channels[i];
                                if (ch > 0)
                                    Route.Validate(ch, (int)l.Value - 1, (int)r.Value - 1,
                                                   mode.SelectedIndex == 2 ||
                                                       (mode.SelectedIndex == 0 && ch >= 2));
                                settings[which] = ids[i];
                                settings[p + "Mode"] = mode.SelectedIndex;
                                settings[p + "L"] = (int)l.Value - 1;
                                settings[p + "R"] = (int)r.Value - 1;
                            });
            }
            f.Action("刷新设备", () => Safe(() => reload.ForEach(fn => fn())));
            f.Action("取消", f.Close);
            f.Action("应用", () => Safe(() =>
                                        {
                                            var old = new D(settings);
                                            try
                                            {
                                                updates.ForEach(fn => fn());
                                                Runtime.SaveSettings(settings);
                                            }
                                            catch
                                            {
                                                settings = old;
                                                throw;
                                            }
                                            f.Close();
                                        }));
            f.ShowDialog(this);
        }
    }
    Form notesWindow;
    void Notes()
    {
        if (notesWindow != null)
        {
            notesWindow.Close();
            return;
        }
        var form = new Form { Text = "使用建议",
                              Size = new Size(590, 460),
                              StartPosition = FormStartPosition.Manual,
                              Font = Font,
                              ShowInTaskbar = false,
                              FormBorderStyle = FormBorderStyle.SizableToolWindow };
        notesWindow = form;
        form.Location = PointToScreen(
            new Point(Math.Max(0, ClientSize.Width - form.Width - 6), menu.Height + tools.Height + 5));
        string file = Path.Combine(Runtime.Data, "使用建议.md"),
               attachments = Path.Combine(Runtime.Data, "使用建议附件");
        var text = new TextBox { Multiline = true, ScrollBars = ScrollBars.Vertical, Dock = DockStyle.Fill,
                                 AcceptsReturn = true, AllowDrop = true };
        var pictures = new FlowLayoutPanel { Height = 90, Dock = DockStyle.Bottom, AutoScroll = true };
        var label = new Label { Dock = DockStyle.Bottom, AutoSize = true, Text = file };
        form.Controls.Add(text);
        form.Controls.Add(pictures);
        form.Controls.Add(label);
        string header = "# 声刻 0.20.2 · 使用建议";
        text.Text = File.Exists(file) ? Regex.Replace(File.ReadAllText(file), @"\A# 声刻[^\r\n]*", header)
                                      : header + Environment.NewLine + Environment.NewLine;
        Action save = () => Runtime.Write(file, text.Text);
        Action previews = () =>
        {
            foreach (PictureBox p in pictures.Controls.OfType<PictureBox>().ToArray())
            {
                pictures.Controls.Remove(p);
                p.Image.Dispose();
                p.Dispose();
            }
            foreach (Match m in Regex.Matches(text.Text,
                                              @"!\[[^\]]*\]\(使用建议附件/([A-Za-z0-9_-]+\.png)\)"))
            {
                var path = Path.Combine(attachments, m.Groups[1].Value);
                if (File.Exists(path))
                    using (var img = Image.FromFile(path))
                    {
                        pictures.Controls.Add(new PictureBox { Image = new Bitmap(img),
                                                               SizeMode = PictureBoxSizeMode.Zoom,
                                                               Size = new Size(90, 65) });
                    }
            }
        };
        var timer = new System.Windows.Forms.Timer { Interval = 420 };
        timer.Tick += (s, e) =>
        {
            timer.Stop();
            Safe(() =>
                 {
                     save();
                     previews();
                 });
        };
        text.TextChanged += (s, e) =>
        {
            timer.Stop();
            timer.Start();
        };
        Action<Image> insert = img =>
        {
            Directory.CreateDirectory(attachments);
            string name = Guid.NewGuid().ToString("N") + ".png";
            img.Save(Path.Combine(attachments, name), System.Drawing.Imaging.ImageFormat.Png);
            text.SelectedText = "\r\n![图片](使用建议附件/" + name + ")\r\n";
        };
        text.KeyDown += (s, e) =>
        {
            if (e.Control && e.KeyCode == System.Windows.Forms.Keys.V)
            {
                if (Clipboard.ContainsImage())
                {
                    using (var img = Clipboard.GetImage()) insert(img);
                    e.SuppressKeyPress = true;
                }
                else if (Clipboard.ContainsFileDropList())
                {
                    foreach (string p in Clipboard.GetFileDropList())
                        try
                        {
                            using (var img = Image.FromFile(p)) insert(img);
                        }
                        catch (ArgumentException)
                        {
                        }
                    e.SuppressKeyPress = true;
                }
            }
        };
        text.DragEnter += (s, e) =>
        {
            if (e.Data.GetDataPresent(DataFormats.FileDrop))
                e.Effect = DragDropEffects.Copy;
        };
        text.DragDrop += (s, e) =>
        {
            foreach (var p in (string[])e.Data.GetData(DataFormats.FileDrop))
                if (Path.GetExtension(p).Equals(".md", StringComparison.OrdinalIgnoreCase))
                    text.AppendText("\r\n" + File.ReadAllText(p));
        };
        form.FormClosing += (s, e) =>
        {
            timer.Stop();
            try
            {
                save();
            }
            catch (Exception ex)
            {
                MessageBox.Show(form, ex.Message);
                e.Cancel = true;
            }
        };
        previews();
        form.FormClosed += (s, e) =>
        {
            notesWindow = null;
            timer.Dispose();
            foreach (PictureBox p in pictures.Controls)
                p.Image.Dispose();
        };
        form.Deactivate += (s, e) =>
        {
            if (!form.IsDisposed)
                form.BeginInvoke((Action)(() =>
                                          {
                                              if (!form.IsDisposed && !form.ContainsFocus)
                                                  form.Close();
                                          }));
        };
        Studio.DarkCaption(form);
        Studio.Theme(form);
        form.Show(this);
        text.Focus();
    }
}
}
