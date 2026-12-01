using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Collections.Generic;
using System.Windows.Forms;
using D = System.Collections.Generic.Dictionary<string,object>;

namespace Shengke {
partial class EditorForm {
    internal static D BranchPreset(D[] tracks) {
        var rows = tracks.Select(t => J.Obj("mute",t.B("mute"),"solo",t.B("solo"),"faderDB",t.N("faderDB"),
            "effects",t.Rows("effects").Select(f => {
                var fx = new D(f);
                fx["format"]="VST3"; fx["identifier"]=f.S("id"); fx.Remove("id");
                fx["parameters"]=f.Rows("parameters").Select(p => {
                    var parameter=new D(p);
                    parameter.Remove("points"); parameter.Remove("auto");
                    parameter["automatable"]=p.B("auto");
                    return parameter;
                }).ToArray();
                return fx;
            }).ToArray())).ToArray();
        return J.Obj("format","shengke.branch-preset","version",2,"graph",J.Obj("version",4,"tracks",rows));
    }
    static double PresetNumber(D d,string key,double min,double max) {
        object raw=d[key];
        if(raw==null || raw is bool || raw is string) throw new InvalidDataException("预制数值无效。");
        double n=d.N(key);
        if(double.IsNaN(n) || double.IsInfinity(n) || n<min || n>max) throw new InvalidDataException("预制数值超出范围。");
        return n;
    }
    static double LegacyCurve(D d,double low,double high,long frames) {
        var pairs=(object[])d["points"];
        if(pairs.Length>100000) throw new InvalidDataException("自动化节点过多。");
        long previous=-1;
        foreach(object entry in pairs) {
            var pair=entry as object[];
            if(pair==null || pair.Length!=2) throw new InvalidDataException("自动化节点损坏。");
            var p=J.Obj("f",pair[0],"v",pair[1]);
            double frame=PresetNumber(p,"f",0,frames-1);
            PresetNumber(p,"v",low,high);
            if(frame!=Math.Floor(frame) || frame<=previous) throw new InvalidDataException("自动化节点顺序无效。");
            previous=(long)frame;
        }
        return PresetNumber(d,"value",low,high);
    }
    internal static D[] ReadBranchPreset(D file,D[] current) {
        int version=file.I("version");
        if(file.S("format")!="shengke.branch-preset" || (version!=1 && version!=2))
            throw new InvalidDataException("无法识别分路预制格式或版本。");
        long frames=version==1 ? file.L("frames") : 1;
        var graph=(D)file["graph"];
        var rows=graph.Rows("tracks");
        if(frames<1 || frames>1000000000000L || graph.I("version")<2 || graph.I("version")>4 || rows.Length!=3)
            throw new InvalidDataException("分路预制轨道数据无效。");
        var result=new D[3];
        for(int i=0;i<3;++i) {
            var row=rows[i];
            var effects=row.Rows("effects");
            if(effects.Length>64 || (i==0 && effects.Length!=0) || (version==2 && row.ContainsKey("gain")))
                throw new InvalidDataException("分路预制轨道设置无效。");
            var next=Track(row.B("mute"));
            next["solo"]=row.B("solo");
            next["faderDB"]=version==2 ? PresetNumber(row,"faderDB",-96,18) : LegacyCurve((D)row["gain"],-96,18,frames);
            var old=current[i].Rows("effects");
            for(int j=0;j<effects.Length;++j) {
                var f=effects[j];
                if(f.S("format")!="VST3") throw new InvalidDataException("Windows 无法载入此插件格式：" + f.S("format"));
                var fx=J.Obj("path",f.S("path"),"id",f.S("identifier"),"name",f.S("name"),"bypass",f.B("bypass"));
                foreach(var key in new[]{"state","controllerState"}) {
                    string encoded=f.ContainsKey(key)?f.S(key):"";
                    if(encoded.Length>96*1024*1024) throw new InvalidDataException("插件状态过大。");
                    if(encoded.Length!=0) Convert.FromBase64String(encoded);
                    fx[key]=encoded;
                }
                var parameters=f.Rows("parameters");
                if(parameters.Length>100000) throw new InvalidDataException("插件参数过多。");
                var match=j<old.Length && old[j].S("id")==fx.S("id") &&
                    string.Equals(old[j].S("path"),fx.S("path"),StringComparison.OrdinalIgnoreCase) ? old[j] : null;
                var prior=match==null ? new Dictionary<long,D>() : match.Rows("parameters").ToDictionary(p=>p.L("id"));
                fx["parameters"]=parameters.Select(p => {
                    double lo=PresetNumber(p,"min",-double.MaxValue,double.MaxValue),hi=PresetNumber(p,"max",lo,double.MaxValue);
                    if(lo==hi || version==2 && p.ContainsKey("curve")) throw new InvalidDataException("插件参数范围无效。");
                    long id=p.L("id");
                    var param=J.Obj("id",id,"name",p.S("name"),"unit",p.S("unit"),"min",lo,"max",hi,"discrete",p.B("discrete"),
                        "auto",p.B("automatable"),"value",version==2 ? PresetNumber(p,"value",lo,hi) : LegacyCurve((D)p["curve"],lo,hi,frames));
                    D previous;
                    param["points"]=prior.TryGetValue(id,out previous) && previous.N("min")==lo && previous.N("max")==hi
                        ? CurvePoints(previous).ToList() : new List<D>();
                    return param;
                }).ToArray();
                ((List<D>)next["effects"]).Add(fx);
            }
            result[i]=next;
        }
        return result;
    }
    static string PresetDir() {
        string path=Path.Combine(Runtime.Data,"分路预制"); Directory.CreateDirectory(path); return path;
    }
    void SaveBranchPreset(D[] tracks) {
        using(var dlg=new SaveFileDialog { Filter="声刻分路预制|*.skbranch",DefaultExt="skbranch",InitialDirectory=PresetDir() }) {
            if(dlg.ShowDialog(this)==DialogResult.OK)
                File.WriteAllText(dlg.FileName,J.Json(BranchPreset(tracks)),new UTF8Encoding(false));
        }
    }
    bool LoadBranchPreset(D[] tracks,Scratch tmp,int rate,int channels) {
        using(var dlg=new OpenFileDialog { Filter="声刻分路预制|*.skbranch",InitialDirectory=PresetDir() }) {
            if(dlg.ShowDialog(this)!=DialogResult.OK) return false;
            if(new FileInfo(dlg.FileName).Length>128L*1024*1024) throw new InvalidDataException("预制文件过大。");
            var rows=ReadBranchPreset((D)J.Parse(File.ReadAllText(dlg.FileName)),tracks);
            foreach(var fx in rows.SelectMany(t=>t.Rows("effects"))) {
                if(!File.Exists(fx.S("path")) && !Directory.Exists(fx.S("path")))
                    throw new FileNotFoundException("预制所需的插件未安装：" + fx.S("path"));
                var req=new D(fx); req["cmd"]="inspect"; req["rate"]=rate; req["ch"]=channels;
                var found=((object[])Work("检查预制插件",ct=>Runtime.Worker(req,tmp,ct), true)).Cast<D>();
                if(!found.Any(p=>p.S("id")==fx.S("id"))) throw new InvalidDataException("预制所需的插件类别不可用。");
            }
            for(int i=0;i<3;++i) {
                foreach(var key in new[]{"solo","mute","faderDB"}) tracks[i][key]=rows[i][key];
                var effects=(List<D>)tracks[i]["effects"];
                effects.Clear(); effects.AddRange(rows[i].Rows("effects"));
            }
            return true;
        }
    }
}
}