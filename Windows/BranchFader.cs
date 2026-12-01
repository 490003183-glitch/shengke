using System;
using System.Drawing;
using System.Windows.Forms;

namespace Shengke {
sealed class BranchFader : Control {
    decimal value;
    float peak;
    public event EventHandler ValueChanged;
    public BranchFader() {
        DoubleBuffered = true;
        TabStop = true;
        AccessibleRole = AccessibleRole.Slider;
        SetStyle(ControlStyles.Selectable | ControlStyles.StandardDoubleClick, true);
    }
    public decimal Value {
        get { return value; }
        set {
            decimal next = Math.Round(Math.Max(-96,Math.Min(18,value)),2);
            if (this.value == next) return;
            this.value = next;
            Invalidate();
            if (ValueChanged != null) ValueChanged(this,EventArgs.Empty);
        }
    }
    public float Peak {
        set { peak = Math.Min(1,Math.Max(value,peak*.76f)); Invalidate(); }
    }
    double Position(decimal db) { return db <= 0 ? .5*(double)(db+96)/96 : .5+.5*(double)db/18; }
    void Slide(int y) {
        double p = Math.Min(1,Math.Max(0,1-(y-10.0)/Math.Max(1,Height-20)));
        Value = (decimal)(p <= .5 ? -96+192*p : 36*(p-.5));
    }
    protected override void OnPaint(PaintEventArgs e) {
        int h = Math.Max(1,Height-20), x=Width/2-4;
        e.Graphics.FillRectangle(Brushes.DimGray,x,10,3,h);
        e.Graphics.DrawLine(Pens.SlateGray,x-7,10+h/2,x+9,10+h/2);
        int y=10+(int)Math.Round((1-Position(value))*h);
        e.Graphics.FillRectangle(Brushes.LightSteelBlue,x-6,y-3,15,7);
        int meter=(int)Math.Round(h*Math.Max(0,1+20*Math.Log10(Math.Max(.0001,peak))/60));
        e.Graphics.FillRectangle(Brushes.MediumTurquoise,Width-8,10+h-meter,3,meter);
    }
    protected override void OnMouseDown(MouseEventArgs e) {
        base.OnMouseDown(e);
        if(e.Button==MouseButtons.Left) { Focus(); Capture=true; if(e.Clicks==2) Value=0; else Slide(e.Y); }
    }
    protected override void OnMouseMove(MouseEventArgs e) {
        base.OnMouseMove(e); if(Capture && e.Button==MouseButtons.Left) Slide(e.Y);
    }
    protected override void OnMouseUp(MouseEventArgs e) { base.OnMouseUp(e); Capture=false; }
    protected override void OnMouseWheel(MouseEventArgs e) {
        Value+= Math.Sign(e.Delta)*((ModifierKeys & Keys.Shift)!=0 ? .1m : 1m);
    }
    protected override void OnKeyDown(KeyEventArgs e) {
        if(e.KeyCode==Keys.Home) Value=0;
        else if(e.KeyCode==Keys.Up || e.KeyCode==Keys.Down) Value+=(e.KeyCode==Keys.Up?1:-1)*(e.Shift?.1m:1m);
        else { base.OnKeyDown(e); return; }
        e.Handled=true;
    }
}
}