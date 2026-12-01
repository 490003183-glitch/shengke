using System;
using System.Drawing;
using System.Windows.Forms;
using System.Linq;
using System.Collections.Generic;
using NAudio.CoreAudioApi;
using NAudio.CoreAudioApi.Interfaces;
namespace Shengke
{
sealed class EndpointChanges : IMMNotificationClient
{
    public Action<DataFlow, Role, string> DefaultChanged;
    public Action<string> Gone;
    public void OnDeviceStateChanged(string id, DeviceState state)
    {
        if (state != DeviceState.Active)
            Gone(id);
    }
    public void OnDeviceAdded(string id) {}
    public void OnDeviceRemoved(string id)
    {
        Gone(id);
    }
    public void OnDefaultDeviceChanged(DataFlow flow, Role role, string id)
    {
        DefaultChanged(flow, role, id);
    }
    public void OnPropertyValueChanged(string id, PropertyKey key) {}
}
partial class EditorForm
{
    readonly Canvas knob = new Canvas(), levels = new Canvas();
    readonly NumericUpDown fadeMS = new StudioNumber();
    readonly ToolTip tips = new ToolTip();
    double previousStart, previousSpan;
    bool previousView;
    MMDeviceEnumerator endpoints;
    EndpointChanges notifications;
    void WatchDevices()
    {
        try
        {
            endpoints = new MMDeviceEnumerator();
            notifications = new EndpointChanges();
            Action<Action> ui = fn =>
            {
                if (IsHandleCreated && !IsDisposed)
                    BeginInvoke(fn);
            };
            notifications.DefaultChanged = (flow, role, id) =>
            {
                if (role != Role.Multimedia)
                    return;
                ui(() =>
                   {
                       if (flow == DataFlow.Render && settings.S("output") == "")
                       {
                           Stop();
                           EndTone();
                       }
                       if (flow == DataFlow.Capture && settings.S("input") == "" && recording != null)
                           recording.Stop();
                   });
            };
            notifications.Gone = id => ui(() =>
                                          {
                                              if (player != null && player.DeviceID == id)
                                                  Stop();
                                              if (tonePlayer != null && tonePlayer.DeviceID == id)
                                                  EndTone();
                                              if (recording != null && recording.DeviceID == id)
                                                  recording.Stop();
                                          });
            endpoints.RegisterEndpointNotificationCallback(notifications);
            FormClosed += (s, e) =>
            {
                endpoints.UnregisterEndpointNotificationCallback(notifications);
                endpoints.Dispose();
            };
        }
        catch (System.Runtime.InteropServices.COMException)
        {
        }
    }
    void SetupKnob()
    {
        knob.Size = new Size(250, 40);
        knob.Cursor = Cursors.SizeNS;
        knob.BackColor = Color.FromArgb(31, 31, 31);
        Studio.ClipCorners(knob, 16);
        knob.Resize += (s, e) => Studio.ClipCorners(knob, 16);
        wave.Controls.Add(knob);
        fadeMS.Minimum = 0;
        fadeMS.Maximum = 5000;
        fadeMS.DecimalPlaces = 1;
        fadeMS.Value = (decimal)settings.N("fade");
        fadeMS.Width = 70;
        Studio.Theme(fadeMS);
        knob.Controls.Add(fadeMS);
        fadeMS.Location = new Point(150, (knob.Height - fadeMS.Height) / 2);
        tips.SetToolTip(knob, "选区增益（dB）· 滚轮或上下拖动，按 Shift 微调");
        tips.SetToolTip(fadeMS, "选区两端过渡时长（毫秒）");
        fadeMS.ValueChanged += (s, e) =>
        {
            settings["fade"] = fadeMS.Value;
            Runtime.SaveSettings(settings);
            if (st.N("pendingDB") != 0)
                Adjust(0);
        };
        knob.Paint += (s, e) =>
        {
            double db = st.N("pendingDB");
            e.Graphics.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            Studio.Round(e.Graphics, new RectangleF(1, 1, knob.Width - 3, knob.Height - 3), 16,
                         knob.BackColor, Color.FromArgb(175, Studio.Mint));
            e.Graphics.DrawEllipse(Pens.DimGray, 10, 8, 24, 24);
            double angle = (-90 + Math.Max(-1, Math.Min(1, db / 24)) * 135) * Math.PI / 180;
            using (var pen = new Pen(Color.Turquoise, 2)) e.Graphics.DrawLine(
                pen, 22, 20, 22 + (float)Math.Cos(angle) * 9, 20 + (float)Math.Sin(angle) * 9);
            Studio.Words(e.Graphics, db.ToString("+0.0;-0.0;0.0") + " dB", Studio.Mono,
                         new Rectangle(42,0,77,knob.Height), Studio.Text);
            Studio.Words(e.Graphics,"过渡",Studio.Small,new Rectangle(116,0,32,knob.Height),Studio.Dim);
            Studio.Words(e.Graphics,"ms",Studio.Small,new Rectangle(225,0,22,knob.Height),Studio.Dim);
        };
        int y = 0;
        knob.MouseDown += (s, e) =>
        {
            if (e.Button == MouseButtons.Left)
            {
                wave.Focus();
                y = e.Y;
                knob.Capture = true;
            }
        };
        knob.MouseUp += (s, e) => knob.Capture = false;
        knob.MouseMove += (s, e) =>
        {
            if (e.Button == MouseButtons.Left && knob.Capture && y != e.Y)
            {
                Safe(() => Adjust((y - e.Y) * ((ModifierKeys & Keys.Shift) != 0 ? .05 : .25)));
                y = e.Y;
            }
        };
        knob.MouseWheel += (s, e) =>
            Safe(() => Adjust(Math.Sign(e.Delta) * ((ModifierKeys & Keys.Shift) != 0 ? .1 : 1)));
        wave.SizeChanged += (s, e) => PositionKnob();
    }
    void Adjust(double delta)
    {
        Change("adjustGain", "delta", delta, "fade", settings.N("fade"));
    }
    void PositionKnob()
    {
        if (st == null)
            return;
        bool visible = B > A && Pixel(B) > 0 && Pixel(A) < wave.Width;
        knob.Visible = visible;
        if (!visible)
            return;
        int x = Math.Max(0, Math.Min(wave.Width - knob.Width, (Pixel(A) + Pixel(B)) / 2 - knob.Width / 2));
        knob.Location = new Point(x, KeyHeight + RulerHeight + 2);
        knob.Invalidate();
    }
    void SetupMeter()
    {
        levels.Size = new Size(216, 51);
        levels.BackColor = Studio.Surface;
        var host = new ToolStripControlHost(levels) { Alignment = ToolStripItemAlignment.Right,
            AutoSize = false, Size = levels.Size, Margin = new Padding(3, 0, 4, 0) };
        transport.Items.Add(host);
        for (int i = 0; i < 2; i++) {
            int channel = i;
            var peak = new StudioButton { Plain = true, Font = Studio.Small, ForeColor = Studio.Dim,
                Size = new Size(42, 17), Location = new Point(158, i*17),
                AccessibleName = i == 0 ? "重置左声道峰值" : "重置右声道峰值" };
            peak.Click += (s,e) => { if (channel == 0) holdL = 0; else holdR = 0; Meter(); };
            tips.SetToolTip(peak, peak.AccessibleName);
            levels.Controls.Add(peak);
            peakHolds[i] = peak;
        }
        levels.Paint += (s,e) => {
            using (var unlit = new SolidBrush(Studio.TrackFill)) {
            int lanes = st != null && Ch == 1 ? 1 : 2;
            for (int ch = 0; ch < lanes; ch++) {
                Studio.Words(e.Graphics, lanes == 1 ? "M" : ch == 0 ? "L" : "R", Studio.Small,
                             new Rectangle(0,ch*17,13,16),Studio.Dim);
                float sample = playing == null ? 0 : ch == 0 ? playing.Left : playing.Right;
                int lit = sample <= 0 ? 0 : (int)Math.Ceiling((20*Math.Log10(sample)+60)*24/60);
                for (int i = 0; i < 24; i++) {
                    var brush = i >= lit ? unlit : i >= 22 ? Brushes.OrangeRed : i >= 19 ? Brushes.Gold : Brushes.MediumAquamarine;
                    e.Graphics.FillRectangle(brush,14+i*6,4+ch*17,4,9);
                }
                e.Graphics.FillRectangle((ch == 0 ? holdL : holdR) >= 1 ? Brushes.OrangeRed : unlit,206,4+ch*17,5,9);
            }
            int y = lanes*17;
            Studio.Words(e.Graphics,"−60",Studio.Small,new Rectangle(0,y,36,16),Studio.Dim);
            Studio.Words(e.Graphics,"−12",Studio.Small,new Rectangle(92,y,36,16),Studio.Dim);
            Studio.Words(e.Graphics,"0 dBFS",Studio.Small,new Rectangle(171,y,44,16),Studio.Dim);
            }
        };
        Meter();
    }
    bool HandleEditingKey(Keys key)
    {
        switch (key)
        {
        case Keys.Escape:
            Stop();
            return true;
        case Keys.X:
            if (playing != null)
            {
                long pos = Math.Min(Frames, playing.Position);
                Stop();
                SelectFrames(pos, pos);
            }
            return true;
        case Keys.D3:
            Record();
            return true;
        case Keys.D4:
        case Keys.Control | Keys.L:
            foreach (var t in transport.Items.OfType<ToolStripButton>())
                if (t.Text == "循环")
                    t.Checked = !t.Checked;
            return true;
        case Keys.R:
            Zoom(.5);
            return true;
        case Keys.T:
            Zoom(2);
            return true;
        case Keys.Control | Keys.D0:
            Change("fit");
            return true;
        case Keys.Control | Keys.T:
            Change("crop");
            return true;
        case Keys.D:
        case Keys.G:
            if (B > A)
                Change("effect", "kind", key == Keys.D ? 1 : 2);
            return true;
        case Keys.M:
            AddMarker();
            return true;
        case Keys.E:
            if (previousView)
            {
                double a = previousStart, b = previousSpan;
                Change("view", "start", a, "span", b);
            }
            return true;
        case Keys.Q:
        case Keys.W:
            Change("pan", "delta", (key == Keys.Q ? A : B) - st.N("start") - st.N("span") / 2);
            return true;
        case Keys.Alt | Keys.Left:
        case Keys.Alt | Keys.Right:
            bool forward = key == (Keys.Alt | Keys.Right);
            var positions = st.Rows("markers").Select(m => m.L("frame"));
            var next = forward ? positions.Where(n => n > A).OrderBy(n => n)
                               : positions.Where(n => n < A).OrderByDescending(n => n);
            if (next.Any())
                SelectFrames(next.First(), next.First());
            return true;
        }
        return false;
    }
    void Normalize()
    {
        if (Frames == 0)
            return;
        using (var f = new Fields("峰值归一化"))
        {
            var db = f.Num("目标（dBFS）", -1, -96, 0, 2);
            long a = A == B ? 0 : A, b = A == B ? Frames : B;
            f.Action("试听 5 秒", () => Safe(() => StartSound(a, Math.Min(b, a + 5L * Rate),
                                                              J.Obj("normalize", db.Value, "a", a, "b", b),
                                                              null, false, false)));
            f.OK("应用");
            var result = f.ShowDialog(this);
            Stop();
            if (result == DialogResult.OK)
                Change("effect", "kind", 3, "value", db.Value);
        }
    }
}
}
