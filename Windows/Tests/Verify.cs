using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Windows.Forms;
using System.Collections.Generic;
using System.Threading;
using D = System.Collections.Generic.Dictionary<string, object>;
namespace Shengke
{
static class Verify
{
    static void Assert(bool ok, string name)
    {
        if (!ok)
            throw new Exception(name);
        Console.WriteLine("PASS " + name);
    }
    static object Invoke(EditorForm f, string name, params object[] args)
    {
        try
        {
            return typeof(EditorForm)
                .GetMethod(name, BindingFlags.Instance | BindingFlags.NonPublic)
                .Invoke(f, args);
        }
        catch (TargetInvocationException ex)
        {
            throw ex.InnerException;
        }
    }
    static D State()
    {
        return (D)Native.Call("state");
    }
    [STAThread]
    static int Main(string[] args)
    {
        if (args.Length == 3 && args[0] == "--worker")
        {
            D result;
            try
            {
                result = J.Obj("ok", Native.Call((D)J.Parse(File.ReadAllText(args[1]))));
            }
            catch (Exception ex)
            {
                result = J.Obj("error", ex.Message);
            }
            File.WriteAllText(args[2], J.Json(result));
            return 0;
        }
        try
        {
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
            Application.EnableVisualStyles();
            if (args.Length > 1 && args[1] == "--ui") Parity.Run(args[0], args.Skip(2).FirstOrDefault());
            else {
                Run(args[0], args.Skip(1).FirstOrDefault());
                Parity.Run(args[0], args.Skip(1).FirstOrDefault());
            }
            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex);
            return 1;
        }
    }
    static void Run(string dir, string vst)
    {
        Directory.CreateDirectory(dir);
        var ct = CancellationToken.None;
        string raw = Path.Combine(dir, "demo.f32");
        Native.Call("demo");
        Native.Call("select", "a", 0, "b", 96000);
        Native.Call("crop");
        Native.Call("export", "path", raw);
        var st = State();
        int rate = st.I("rate"), ch = st.I("ch");
        long frames = st.L("frames");
        Assert(frames == 96000, "core crop");
        string src = Path.Combine(dir, "回归 素材.wav");
        Runtime.Encode(raw, src, rate, ch, 1, 192000, ct);
        using (var form = new EditorForm(new string[0]))
        {
            form.Show();
            Application.DoEvents();
            var welcome = form.Controls.Find("Welcome", true).Single();
            Assert(welcome.Visible, "startup shows the file drop area");
            welcome.Controls.OfType<Button>().Single(b => b.Text == "打开示例").PerformClick();
            Assert(!welcome.Visible && State().L("frames") == 18L * 48000 && State().L("b") > State().L("a"),
                   "visible demo button loads selectable audio");
            var edit = (ToolStrip) typeof(EditorForm)
                           .GetField("editBar", BindingFlags.Instance | BindingFlags.NonPublic)
                           .GetValue(form);
            edit.Items.OfType<ToolStripButton>().Single(b => b.Text == "剪切").PerformClick();
            Assert(State().L("frames") < 18L * 48000, "toolbar cut changes the demo");
            edit.Items.OfType<ToolStripButton>().Single(b => b.Text == "撤销").PerformClick();
            Assert(State().L("frames") == 18L * 48000, "toolbar undo restores the demo");
            var quick = (ToolStrip) typeof(EditorForm)
                            .GetField("tools", BindingFlags.Instance | BindingFlags.NonPublic)
                            .GetValue(form);
            Assert(new[] { "识别 Key", "移调", "分路" }.All(
                       t => quick.Items.OfType<ToolStripButton>().Any(
                           b => b.Text == t && b.Placement == ToolStripItemPlacement.Main)),
                   "all three default quick tools are visible");
            Invoke(form, "OpenFile", src);
            Assert(State().L("frames") == frames, "GUI open Unicode WAV");
            Application.DoEvents();
            using (var screenshot = new System.Drawing.Bitmap(form.Width, form.Height))
            {
                form.DrawToBitmap(screenshot, new System.Drawing.Rectangle(0, 0, form.Width, form.Height));
                screenshot.Save(Path.Combine(dir, "editor.png"));
            }
            Invoke(form, "SelectFrames", 12000L, 24000L);
            Native.Call("cut");
            Assert(State().L("frames") < frames - 12000, "crossfade cut");
            Native.Call("undo");
            Assert(State().L("frames") == frames, "undo");
            Native.Call("redo");
            Native.Call("undo");
            Native.Call("copy");
            Native.Call("paste");
            Native.Call("undo");
            foreach (int kind in Enumerable.Range(1, 6))
            {
                Native.Call("effect", "kind", kind, "value", -3);
                Native.Call("undo");
            }
            Native.Call("gain", "db", 3, "fade", 15);
            Native.Call("undo");
            Native.Call("marker", "name", "测试");
            Assert(State().Rows("markers").Length == 1, "marker");
            Native.Call("undo");
            st = (D)Native.Call("analyse", "window", 1, "minimum", .5);
            Assert(st.Rows("keys").Length > 0, "QM analysis");
            var k = st.Rows("keys")[0];
            long splitAt=(k.L("a")+k.L("b"))/2;
            var automatic=(D)Native.Call("key","action","split","id",k.L("id"),"frame",splitAt);
            var second=automatic.Rows("keys").Single(x=>x.L("a")==splitAt);
            Assert(!k.B("confirmed") && !second.B("confirmed") && second.S("name")==k.S("name") &&
                second.N("confidence")==k.N("confidence"),"splitting an automatic detection retains confidence without confirming its key");
            var analysed=(D)Native.Call("analyse","window",1,"minimum",.5);
            Assert(analysed.Rows("keys").Any(x=>x.L("id")==second.L("id") && x.L("a")==splitAt),"re-analysis preserves manual split");
            var leftTarget=(D)Native.Call("key","action","target","id",k.L("id"),"target","+2");
            Assert(leftTarget.Rows("keys").Single(x=>x.L("id")==second.L("id")).S("target")=="","changing the left target leaves the right target independent");
            Native.Call("undo"); Native.Call("undo"); Native.Call("undo");
            foreach(long edge in new[]{k.L("a"),k.L("b")}) {
                bool rejected=false;
                try { Native.Call("key","action","split","id",k.L("id"),"frame",edge); }
                catch(InvalidOperationException) { rejected=true; }
                Assert(rejected && State().Rows("keys").Length==st.Rows("keys").Length,"reject zero-length Key split at "+edge);
            }
            Native.Call("key", "action", "confirm", "id", k.L("id"), "name", "C major", "a", k.L("a"), "b",
                        k.L("b"));
            Native.Call("key", "action", "target", "id", k.L("id"), "target", "+2");
            var inherited=((D)Native.Call("key","action","split","id",k.L("id"),"frame",splitAt)).Rows("keys")
                .Where(x=>x.L("id")==k.L("id") || x.L("a")==splitAt).ToArray();
            Assert(inherited.Length==2 && inherited.All(x=>x.B("confirmed") && x.S("target")==inherited[0].S("target") && x.S("target")!=""),
                "confirmed Key split inherits both original targets");
            Native.Call("key","action","confirm","id",inherited[1].L("id"),"name","D minor","a",splitAt,"b",k.L("b"));
            Assert(State().Rows("keys").Single(x=>x.L("id")==k.L("id")).S("name")=="C major","correcting the right Key leaves the left Key untouched");
            Native.Call("undo"); Native.Call("undo");
            Native.Call("stream");
            Assert(Native.sk_stream(2000, 2048, new float[2048 * ch]) == 2048, "streamed pitch preview");
            using (var done = new ManualResetEvent(false))
            {
                var source = new SourceSamples(rate, ch, 0, Math.Min(frames, rate / 4), false, null, false);
                Exception playbackError = null;
                using (var output = new Output(source, Runtime.DefaultSettings(), () => 0,
                                               ex =>
                                               {
                                                   playbackError = ex;
                                                   done.Set();
                                               }))
                {
                    for (int tick = 0; tick < 100 && !done.WaitOne(20); tick++)
                        Application.DoEvents();
                    Assert(done.WaitOne(0) && playbackError == null && source.Position == rate / 4,
                           "WASAPI default endpoint, muted streaming playback");
                }
                source.Close();
            }
            Native.Call("transpose", "mode", "pending");
            Assert(State().L("frames") == frames && State().Rows("keys").All(x => x.S("target") == ""),
                   "pitch commit");
            Native.Call("undo");
            Native.Call("key", "action", "delete", "id", k.L("id"));
            Native.Call("undo");
            Native.Call("saved");
            for (int i = 0; i < Runtime.Formats.Length; i++)
            {
                string dest = Path.Combine(dir, "保存-" + i + "." + Runtime.Ext[i]);
                Invoke(form, "WriteAudio", dest, i, 0L, frames, false);
                Assert(File.Exists(dest) && Runtime.Probe(dest, ct).I("channels") == ch,
                       "encode / decode " + Runtime.Formats[i]);
            }
            string fragment = Path.Combine(dir, "fragment.wav");
            Invoke(form, "WriteAudio", fragment, 0, 12000L, 24000L, true);
            var fragmentMeta = Runtime.Probe(fragment, ct);
            Assert(fragmentMeta.I("sample_rate") == 48000 && fragmentMeta.I("channels") == 2,
                   "48k stereo fragment");
            Invoke(form, "OpenFile", src);
            quick.Items.OfType<ToolStripButton>().Single(b => b.Text == "分路").PerformClick();
            Application.DoEvents();
            var branch = form.Controls.Find("BranchWorkspace", true).Single();
            Assert(branch.Visible && branch.FindForm() == form, "three tracks inside the main editor");
            using (var shot = new System.Drawing.Bitmap(form.Width, form.Height))
            {
                form.DrawToBitmap(shot, new System.Drawing.Rectangle(0, 0, form.Width, form.Height));
                shot.Save(Path.Combine(dir, "branch-ui.png"));
            }
            var apply = branch.Controls.OfType<FlowLayoutPanel>()
                            .SelectMany(p => p.Controls.OfType<Button>())
                            .Single(x => x.Text == "应用并返回");
            apply.PerformClick();
            Application.DoEvents();
            Assert(form.Controls.Find("BranchWorkspace", true).Length == 0 && State().L("frames") == frames,
                   "branch UI apply and return");
            Invoke(form, "SelectFrames", 1000L, 3000L);
            Invoke(form, "Change", "remove", new object[0]);
            Invoke(form, "Save", false);
            Assert(State().L("frames") < frames && !State().B("dirty"), "GUI overwrite with readback");
            File.SetLastWriteTimeUtc(src, DateTime.UtcNow.AddSeconds(-25));
            bool blocked = false;
            try
            {
                Invoke(form, "Save", false);
            }
            catch (IOException)
            {
                blocked = true;
            }
            Assert(blocked, "outside modification protection");
            Invoke(form, "NewFile");
            Assert(State().L("frames") == 0, "GUI close file");
            form.Close();
        }
        using (var tmp = new Scratch()) {
            string path = tmp.File("settings.json");
            File.WriteAllText(path + ".bak", J.Json(J.Obj("volume",37,"fade",80,"target","1=D")));
            File.WriteAllText(path, "{");
            Assert(Runtime.LoadSettings(path).I("volume")==37, "truncated settings recover from the saved backup");
            File.WriteAllText(path, J.Json(J.Obj("volume",9999,"fade",-5,"outMode",42,"quick",false,"target","1=F")));
            var recovered=Runtime.LoadSettings(path);
            Assert(recovered.I("volume")==37 && recovered.I("fade")==80 && recovered.I("outMode")==0 &&
                recovered.S("target")=="1=F","invalid settings are isolated while valid preferences survive");
            File.WriteAllText(path + ".bak", "null");
            File.WriteAllText(path, "[]");
            Assert(Runtime.LoadSettings(path).I("volume")==80,"unreadable settings and backup recover to startup defaults");
        }
        LiveChecks.Run(dir);
        ImportedFixtures.Run(dir);
        using (var tmp = new Scratch())
        {
            D track =
                J.Obj("mute", false, "solo", false, "value", 0, "points", new D[0], "effects", new D[0]);
            D muted = new D(track);
            muted["mute"] = true;
            string mixed = Path.Combine(dir, "mix.f32");
            Action<D[]> mix = tracks => Runtime.Worker(
                J.Obj("cmd", "mix", "input", raw, "output", mixed, "ch", ch, "rate", rate, "tracks", tracks),
                tmp, ct);
            mix(new[] { track, muted, muted });
            Assert(File.ReadAllBytes(raw).SequenceEqual(File.ReadAllBytes(mixed)),
                   "isolated three-track unity render");
            if (!string.IsNullOrEmpty(vst))
            {
                var options = (object[])Runtime.Worker(
                    J.Obj("cmd", "inspect", "path", vst, "rate", rate, "ch", ch), tmp, ct);
                var req = (D)options[0];
                req["cmd"] = "inspect";
                req["ch"] = ch;
                req["rate"] = rate;
                var fx = (D)((object[])Runtime.Worker(req, tmp, ct))[0];
                Assert(fx.Rows("parameters").Length > 0, "real VST3 parameter listing");
                var editReq=new D(fx);
                editReq["cmd"]="editPlugin"; editReq["ch"]=ch; editReq["rate"]=rate; editReq["closeAfterSeconds"]=.35;
                var edited=(D)((object[])Runtime.Worker(editReq,tmp,ct))[0];
                Assert(edited.S("state").Length>0 && edited.S("id")==fx.S("id"),"native VST3 editor saves component state");
                fx=edited;
                var fxTrack = new D(track);
                fxTrack["effects"] = new[] { fx };
                mix(new[] { muted, fxTrack, muted });
                Assert(new FileInfo(mixed).Length == new FileInfo(raw).Length &&
                           !File.ReadAllBytes(raw).SequenceEqual(File.ReadAllBytes(mixed)),
                       "real VST3 render and latency compensation");
            }
        }
    }
}

}
