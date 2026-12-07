// GPL-2.0-or-later. WAVE PROGRAMMER rulers. Every rectangle in the window is
// an equation of these constants; paint and hit-test use the same rectangles.
// Logical pixels at 100% scale. The layout rules, tokens and every declared
// exception are written down in docs/WAVE-PROGRAMMER-LAYOUT.md.
#pragma once
namespace xs::programmerGrid {
inline constexpr int Unit=4,Margin=12,Gutter=8,Column=48,Columns=12,Row=20,Pitch=Row+Gutter;
inline constexpr int Span=Columns*(Column+Gutter)-Gutter;          // 664
inline constexpr int Width=Margin+Span+Margin;                     // 688
// Zones, top to bottom; the same in every tab (only their contents change).
inline constexpr int TitleY=Margin,TargetY=TitleY+Pitch,StripY=TargetY+Pitch,CanvasY=StripY+Pitch;
// The canvas ends one gutter early so the controls sit two gutters (16) below
// it: space between groups is larger than space inside a group.
inline constexpr int CanvasH=9*Pitch+Row-Gutter;                   // 264
inline constexpr int ToolsY=CanvasY+CanvasH+2*Gutter,Command1Y=ToolsY+Pitch,Command2Y=Command1Y+Pitch,StatusY=Command2Y+Pitch;
inline constexpr int Height=StatusY+Row+Margin;                    // 492
inline constexpr int Inset=Margin;                                 // canvas inner padding
// Text tokens: text inside a 20 px well (controls, status, POS) is inset
// TextPad; canvas text starts at the canvas Inset. Readouts are two columns:
// the label at the inset, the value at ValueX.
inline constexpr int TextPad=6,ValueX=Margin+2*(Column+Gutter)+TextPad;   // 130: lines up with the text of column-2 controls
// Type: controls and status use ControlType px; the canvas (readouts, hints, chart
// labels) uses the larger CanvasType px so the panes read at a glance. The title
// is the hierarchy above both: four Units, leaving one Unit of nominal row air.
inline constexpr int ControlType=10,CanvasType=12,TitleType=Row-Unit;
// Frame strip: 24 cells of 20x16 with the 8 px gutter, plus a 4 px marker band.
inline constexpr int StripCells=24,CellW=20,CellH=16,MarkerH=Row-CellH;

struct Rect{int x=0,y=0,w=0,h=0;
  constexpr int right()const{return x+w;} constexpr int bottom()const{return y+h;}
  constexpr bool contains(int px,int py)const{return px>=x&&px<x+w&&py>=y&&py<y+h;}
  constexpr bool operator==(const Rect&o)const{return x==o.x&&y==o.y&&w==o.w&&h==o.h;}};
inline constexpr int columnX(int c){return Margin+c*(Column+Gutter);}
inline constexpr int spanW(int k){return k*(Column+Gutter)-Gutter;}
// A control spanning columns [c, c+k) in the row starting at y.
inline constexpr Rect cell(int c,int k,int y,int h=Row){return {columnX(c),y,spanW(k),h};}
inline constexpr Rect canvas(){return {Margin,CanvasY,Span,CanvasH};}
inline constexpr Rect plot(){return {Margin+Inset,CanvasY+Inset,Span-2*Inset,CanvasH-2*Inset};} // 640x240 at (24,108)
inline constexpr Rect stripCell(int i){return {Margin+i*(CellW+Gutter),StripY,CellW,CellH};}
inline constexpr Rect stripMarker(int i){return {Margin+i*(CellW+Gutter),StripY+CellH,CellW,MarkerH};}
// Title (4 columns) and the four tabs (2 columns each).
inline constexpr Rect title(){return cell(0,4,TitleY);}
inline constexpr Rect tab(int i){return cell(4+2*i,2,TitleY);}
// Target row: VCO1, VCO2, bank (2), table (6), Position readout (2).
inline constexpr Rect vco(int o){return cell(o,1,TargetY);}
inline constexpr Rect bank(){return cell(2,2,TargetY);}
inline constexpr Rect table(){return cell(4,6,TargetY);}
inline constexpr Rect position(){return cell(10,2,TargetY);}
inline constexpr Rect status(){return cell(0,12,StatusY);}
// Text lines inside the canvas (import report): one per 16 px from the inset.
inline constexpr int LineH=16;
inline constexpr Rect canvasLine(int i){return {Margin+Inset,CanvasY+Inset+i*LineH,Span-2*Inset,LineH};}
inline constexpr Rect canvasValue(int i){return {ValueX,CanvasY+Inset+i*LineH,Margin+Span-Inset-ValueX,LineH};}
// IMPORT overview (whole recording) on the plot's last two lines, its label on the line above.
inline constexpr int OverviewH=2*LineH;
// Frame stack: traces fill the plot below the readout lines; each trace is
// StackAmplitude-th of that height tall and the stack leans 1/StackLean of the plot width.
inline constexpr int StackAmplitude=6,StackLean=4;
// Periodic point mapping shared by paint and hit-test (§12.6): point i of n
// sits at x = plot.x + i*plot.w/n (the last point wraps to the first).
inline constexpr int pointX(int i,int n){return plot().x+int((long long)i*plot().w/n);}
inline int pointAt(int x,int n){int i=int(((long long)(x-plot().x)*n+plot().w/2)/plot().w);return i<0?0:i>=n?n-1:i;}
inline constexpr int levelY(double v){return plot().y+plot().h/2-int(v*(plot().h/2-1)+(v>=0?.5:-.5));}
inline constexpr double levelAt(int y){double v=double(plot().y+plot().h/2-y)/(plot().h/2-1);return v>1?1:v<-1?-1:v;}
// Scaled edges: an edge maps independently, widths are differences, so
// neighbouring controls never overlap or open gaps at fractional scales.
inline int scaled(int v,int dpi){return int(((long long)v*dpi+48)/96);}
inline Rect scaled(Rect r,int dpi){int x=scaled(r.x,dpi),y=scaled(r.y,dpi);return {x,y,scaled(r.right(),dpi)-x,scaled(r.bottom(),dpi)-y};}
static_assert(Span==664&&Width==688&&Height==492&&CanvasH==264&&ToolsY==376&&StatusY==460);
static_assert(plot().x==24&&plot().y==108&&plot().w==640&&plot().h==240&&plot().h==15*LineH);
static_assert(ValueX==130&&canvasValue(0).right()==plot().right());
static_assert(TitleType==4*Unit&&TitleType>CanvasType&&TitleType<Row);
static_assert(title()==Rect{12,12,216,20}&&title().right()+Gutter==tab(0).x);
static_assert(stripCell(StripCells-1).right()==Margin+Span);
}
