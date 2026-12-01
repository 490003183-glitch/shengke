using System;
using System.Drawing;
using System.Linq;
using System.IO;
using System.Collections.Generic;
using System.Windows.Forms;
using D = System.Collections.Generic.Dictionary<string,object>;

namespace Shengke {
partial class EditorForm {
    static readonly Cursor AutomationCursor = CreateEraseCursor();
    static Cursor CreateEraseCursor() {
        using(var drawing=new Bitmap(32,32)) using(var g=Graphics.FromImage(drawing))
        using(var shape=new System.Drawing.Drawing2D.GraphicsPath()) using(var data=new MemoryStream()) {
            g.SmoothingMode=System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            shape.AddPolygon(new[]{new Point(3,19),new Point(17,4),new Point(27,13),new Point(13,27),new Point(9,27)});
            g.FillPath(Brushes.White,shape); g.DrawPath(Pens.Black,shape); g.DrawLine(Pens.Gray,10,13,20,22);
            var dib=new BinaryWriter(data);
            const int colorSize=32*32*4,maskSize=32*4;
            dib.Write(40); dib.Write(32); dib.Write(64); dib.Write((ushort)1); dib.Write((ushort)32);
            dib.Write(0); dib.Write(colorSize+maskSize); dib.Write(0); dib.Write(0); dib.Write(0); dib.Write(0);
            for(int y=31;y>=0;y--) for(int x=0;x<32;x++) dib.Write(drawing.GetPixel(x,y).ToArgb());
            for(int y=31;y>=0;y--) for(int group=0;group<4;group++) {
                byte mask=0;
                for(int bit=0;bit<8;bit++) if(drawing.GetPixel(group*8+bit,y).A==0) mask|=(byte)(128>>bit);
                dib.Write(mask);
            }
            var cursor=new MemoryStream();
            var file=new BinaryWriter(cursor);
            file.Write((ushort)0); file.Write((ushort)2); file.Write((ushort)1);
            file.Write((byte)32); file.Write((byte)32); file.Write((byte)0); file.Write((byte)0);
            file.Write((ushort)4); file.Write((ushort)20); file.Write((int)data.Length); file.Write(22);
            file.Write(data.ToArray()); cursor.Position=0;
            return new Cursor(cursor);
        }
    }
    readonly Canvas loudnessPanel = new Canvas();
    double[] meterReading = new double[4];
    void ResetLoudness() {
        if (playing != null) playing.ResetLoudness();
        meterReading = new double[4];
        loudnessPanel.Invalidate();
    }
    void BuildLoudnessPanel() {
        loudnessPanel.Name = "LoudnessPanel";
        loudnessPanel.AccessibleName = "实时响度 LUFS";
        loudnessPanel.Dock = DockStyle.Right;
        loudnessPanel.Width = 88;
        loudnessPanel.BackColor = Studio.Ground;
        var reset = new StudioButton { Text = "重置", AccessibleName = "重置本次播放响度统计",
            Dock = DockStyle.Bottom, Height = 28, BackColor = Studio.ActionFill, ForeColor = Studio.Text };
        reset.Click += (s,e) => ResetLoudness();
        loudnessPanel.Padding = new Padding(7,0,7,7);
        loudnessPanel.Controls.Add(reset);
        loudnessPanel.Paint += (s,e) => {
            var g=e.Graphics;
            int w=loudnessPanel.Width, h=loudnessPanel.Height;
            Action<string,int,Font,Color> label=(t,y,font,color)=>Studio.Words(g,t,font,new Rectangle(2,y,w-4,22),color,ContentAlignment.MiddleCenter);
            label("响度",9,Studio.Strong,Studio.Text); label("LUFS",30,Studio.Small,Studio.Dim);
            bool spacious=h>=391;
            int top=spacious?68:58,height=Math.Max(24,h-(spacious?279:202));
            for(int i=0;i<6;i++) {
                int y=top+height*i/5;
                using(var pen=new Pen(Studio.Edge)) g.DrawLine(pen,7,y,49,y);
                Studio.Words(g,(-12*i).ToString(),Studio.Small,new Rectangle(53,y-8,33,17),Studio.Dim);
            }
            for(int i=0;i<2;i++) {
                bool ready=meterReading[0]>=(i==0?.4:3);
                double value=meterReading[i+1];
                var box=new Rectangle(13+i*20,top,12,height);
                using(var brush=new SolidBrush(Studio.TrackFill)) g.FillRectangle(brush,box);
                int pixels=!ready || double.IsInfinity(value) || double.IsNaN(value) ? 0 :
                          (int)Math.Round(height*Math.Max(0,Math.Min(1,(value+60)/60)));
                using(var brush=new SolidBrush(i==0? Studio.Mint:Color.CornflowerBlue))
                    g.FillRectangle(brush,box.Left,box.Bottom-pixels,box.Width,pixels);
            }
            for(int i=0;i<3;i++) {
                double value=meterReading[i+1];
                string shown=meterReading[0]<(i==1?3:.4)?"—":double.IsInfinity(value)||value < -120?"−∞":value.ToString("0.0");
                int y=top+height+(spacious?12:3)+i*(spacious?47:21);
                if(spacious) {
                    label(new[]{"瞬时 M","短时 S","累计 I"}[i],y,Studio.Small,Studio.Dim);
                    label(shown,y+17,Studio.Strong,i==0?Studio.Mint:i==1?Color.CornflowerBlue:Studio.Text);
                } else label(new[]{"瞬时 M ","短时 S ","累计 I "}[i]+shown,y,Studio.Small,Studio.Text);
            }
            if(spacious) label("本次播放",h-57,Studio.Small,Studio.Dim);
        };
    }
    static double GainPosition(double db) {
        return db<=0 ?.5*(Math.Max(-96,db)+96)/96 : .5+.5*Math.Min(18,db)/18;
    }
    static double GainAtPosition(double v) {
        v=Math.Max(0,Math.Min(1,v)); return v<=.5 ? -96*(1-2*v) : 36*(v-.5);
    }
    D envelopeDraft, envelopeNode;
    int envelopeLane;
    bool envelopeConsumed, envelopeDirty;
    D Envelope { get { return envelopeDraft ?? (st!=null && st.ContainsKey("volume") ? (D)st["volume"] : null); } }
    int EnvelopeY(double db,int lane) {
        int top=KeyHeight+RulerHeight;
        double laneHeight=(wave.Height-top)/(double)Math.Max(1,Ch);
        return top+(int)Math.Round(lane*laneHeight+5+(1-GainPosition(db))*Math.Max(1,laneHeight-10));
    }
    void DrawVolumeEnvelope(Graphics g) {
        var curve=Envelope;
        if (Frames==0 || curve==null || busy || wave.Height<KeyHeight+RulerHeight+24) return;
        var pts=CurvePoints(curve);
        using(var line=new Pen(Color.FromArgb(221,242,200,99),1.5f))
        using(var dot=new SolidBrush(Color.FromArgb(255,224,146))) {
            for(int lane=0;lane<Ch;lane++) {
                int x=AxisWidth,y=EnvelopeY(CurveValue(curve,FrameAt(x)),lane);
                foreach(var p in pts) {
                    int nx=Pixel(p.L("frame")); if(nx<AxisWidth) continue; if(nx>wave.Width) break;
                    int ny=EnvelopeY(p.N("value"),lane);
                    g.DrawLine(line,x,y,nx,ny);g.FillEllipse(dot,nx-3,ny-3,7,7);x=nx;y=ny;
                }
                g.DrawLine(line,x,y,wave.Width,EnvelopeY(CurveValue(curve,FrameAt(wave.Width)),lane));
                string display=CurveValue(curve,FrameAt(AxisWidth)).ToString("+0.0;-0.0;0.0");
                Studio.Words(g,"补偿 "+display+" dB",Studio.Small,new Rectangle(AxisWidth+4,EnvelopeY(CurveValue(curve,FrameAt(AxisWidth)),lane)-17,90,17),dot.Color);
            }
        }
    }
    void PreviewEnvelope() {
        Native.Call(J.Obj("cmd","volumeDraft","value",envelopeDraft.N("value"),"points",CurvePoints(envelopeDraft)));
        detailCache.Revision=overviewCache.Revision=-1;
        wave.Invalidate();overview.Invalidate();
    }
    bool BeginEnvelope(MouseEventArgs e) {
        int top=KeyHeight+RulerHeight;
        if(Frames<=0 || e.Button!=MouseButtons.Left || e.X<AxisWidth || e.Y<top || wave.Height<=top || Envelope==null) return false;
        bool erase=(ModifierKeys&Keys.Alt)!=0;
        int lane=Math.Max(0,Math.Min(Ch-1,(e.Y-top)*Ch/(wave.Height-top)));
        var sourceCurve=Envelope;
        var hit=CurvePoints(sourceCurve).FirstOrDefault(p=>Math.Abs(Pixel(p.L("frame"))-e.X)<=7 && Math.Abs(EnvelopeY(p.N("value"),lane)-e.Y)<=7);
        long frame=Math.Min(Frames-1,FrameAt(e.X));
        if(hit==null && (erase || Math.Abs(EnvelopeY(CurveValue(sourceCurve,frame),lane)-e.Y)>5)) {
            envelopeConsumed=erase;return erase;
        }
        st=(D)Native.Call("volumeBegin");
        envelopeDraft=(D)J.Parse(J.Json(st["volume"]));
        var pts=CurvePoints(envelopeDraft);
        envelopeNode=hit==null ? null : pts.FirstOrDefault(p=>p.L("frame")==hit.L("frame"));
        envelopeLane=lane;envelopeDirty=erase || envelopeNode==null;envelopeConsumed=true;
        if(erase) { pts.Remove(envelopeNode);envelopeNode=null; }
        else if(envelopeNode==null) {
            envelopeNode=J.Obj("frame",frame,"value",CurveValue(envelopeDraft,frame));
            pts.RemoveAll(p=>p.L("frame")==frame);
            pts.Add(envelopeNode);pts.Sort((a,b)=>a.L("frame").CompareTo(b.L("frame")));
        }
        wave.Capture=true;PreviewEnvelope();return true;
    }
    bool MoveEnvelope(MouseEventArgs e) {
        if(!envelopeConsumed) return false;
        if(envelopeNode==null || envelopeDraft==null || !wave.Capture) return true;
        var pts=CurvePoints(envelopeDraft);int i=pts.IndexOf(envelopeNode);
        long min=i==0?0:pts[i-1].L("frame")+1, max=i+1==pts.Count?Frames-1:pts[i+1].L("frame")-1;
        long frame=Math.Max(min,Math.Min(max,FrameAt(e.X)));
        int zero=EnvelopeY(-96,envelopeLane),high=EnvelopeY(18,envelopeLane);
        double db=Math.Round(GainAtPosition((zero-e.Y)/(double)Math.Max(1,zero-high)),2);
        if(frame!=envelopeNode.L("frame") || db!=envelopeNode.N("value")) {
            envelopeNode["frame"]=frame;envelopeNode["value"]=db;envelopeDirty=true;PreviewEnvelope();
        }
        return true;
    }
    bool FinishEnvelope() {
        if(!envelopeConsumed) return false;
        envelopeConsumed=false;wave.Capture=false;
        try {
            if(envelopeDraft!=null && envelopeDirty) {
                var command=J.Obj("cmd","volumeRender","value",envelopeDraft.N("value"),"points",CurvePoints(envelopeDraft));
                Work("应用音量补偿线",ct=>Native.Call(command), true);
                command["cmd"]="volumeFinish";st=(D)Native.Call(command);
            } else if(envelopeDraft!=null) Native.Call("volumeCancel");
        } finally {
            envelopeDraft=envelopeNode=null;envelopeDirty=false;
            Native.Call("volumeCancel");detailCache.Revision=overviewCache.Revision=-1;RefreshState();
        }
        return true;
    }
}
}
