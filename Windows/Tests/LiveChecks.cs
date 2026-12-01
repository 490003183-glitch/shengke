using System;
using System.Linq;
using System.IO;
using System.Collections.Generic;
using System.Threading;
using D = System.Collections.Generic.Dictionary<string,object>;

namespace Shengke {
static class LiveChecks {
    static void Check(bool ok,string label) { if(!ok) throw new Exception(label); Console.WriteLine("PASS "+label); }
    public static void Run(string dir) {
        const int rate=48000, count=rate*4;
        using(var tmp=new Scratch()) {
            var src=tmp.File("sine.f32"); var samples=new float[count];
            for(int i=0;i<count;i++) samples[i]=(float)(.2*Math.Sin(2*Math.PI*1000*i/rate));
            byte[] bytes=new byte[samples.Length*4];Buffer.BlockCopy(samples,0,bytes,0,bytes.Length);File.WriteAllBytes(src,bytes);
            Native.Call("load","path",src,"rate",rate,"ch",1);
            Native.Call("select","a",0,"b",count);
            Native.Call("stream");
            var chunk=new float[1024];
            Native.sk_stream(0,1024,chunk);
            var rev=((D)Native.Call("state")).L("rev");
            Native.Call("volumeBegin");
            var pts=new[]{J.Obj("frame",0,"value",-6)};
            Native.Call("volumeDraft","value",0,"points",pts);
            Native.sk_stream(1024,1024,chunk);
            Check(Math.Abs(chunk.Skip(600).Max()-.2*Math.Pow(10,-6.0/20))<.002,"live volume ramps on the existing stream");
            Native.Call("volumeRender","value",0,"points",pts);
            var after=(D)Native.Call("volumeFinish","value",0,"points",pts);
            Check(after.L("rev")!=rev && ((D)after["volume"]).Rows("points").Length==1,"volume gesture commits a single curve");
            var outFile=tmp.File("volume.f32");
            Native.Call("export","path",outFile,"a",0,"b",count);
            var actual=File.ReadAllBytes(outFile);
            Check(Math.Abs(BitConverter.ToSingle(actual,12*4)-samples[12]*Math.Pow(10,-.3))<.001,"export contains rendered volume envelope");
            var undo=(D)Native.Call("undo");
            Check(((D)undo["volume"]).Rows("points").Length==0,"one undo restores source without automation");
            Native.Call("streamClose");
            var meter=Native.sk_meter_new(rate,1);
            var reading=new double[4];
            try {
                Native.sk_meter_feed(meter,samples,count,reading);
                Check(reading[0]>=4 && reading.Skip(1).All(x=>x > -17.5 && x < -16.3),"LUFS M S I measure a calibrated mono 1 kHz sine");
                Native.sk_meter_reset(meter);Native.sk_meter_feed(meter,chunk,32,reading);
                Check(reading[0]<.01 && double.IsNegativeInfinity(reading[3]),"loudness reset clears integration");
            } finally { Native.sk_meter_free(meter); }
            Func<bool,D> track=m=>J.Obj("mute",m,"solo",false,"value",0,"points",new List<D>(),"faderDB",0,"effects",new List<D>());
            var tracks=new[]{track(false),track(true),track(true)};
            var paths=new[]{tmp.File("a.raw"),tmp.File("b.raw"),tmp.File("c.raw")};
            Runtime.Worker(J.Obj("cmd","stems","input",src,"outputs",paths,"rate",rate,"ch",1,"tracks",tracks),tmp,CancellationToken.None);
            Native.Call("branchOpen","a",0,"b",count,"outputs",paths,"tracks",tracks);
            try {
                var peaks=new float[3];
                Native.sk_branch_stream(2000,1024,chunk,peaks);
                tracks[0]["faderDB"]=-12;
                Native.Call("branchConfig","tracks",tracks);
                Native.sk_branch_stream(3024,1024,chunk,peaks);
                Check(Math.Abs(chunk.Skip(700).Max()-.2*Math.Pow(10,-.6))<.002 && peaks[1]==0,"live branch fader changes audio without restarting");
                ((List<D>)tracks[0]["points"]).Add(J.Obj("frame",50,"value",-8));
                var preset=(D)J.Parse(J.Json(EditorForm.BranchPreset(tracks)));
                var parsed=EditorForm.ReadBranchPreset(preset,tracks);
                Check(parsed[0].N("faderDB")==-12 && !J.Json(preset).Contains("points") && tracks[0].Rows("points").Length==1,"cross-platform preset stores static mix without song automation");
                ((D)preset["graph"]).Rows("tracks")[0]["faderDB"]=99;
                bool invalid=false;try { EditorForm.ReadBranchPreset(preset,tracks); } catch(InvalidDataException){invalid=true;}
                Check(invalid && tracks[0].N("faderDB")==-12,"out-of-range preset leaves current mix intact");
            } finally { Native.Call("branchClose"); }
        }
    }
}
}