// GPL-2.0-or-later. ARP rev 7 geometry: logical coordinates below the 48 px header.
// One compact status strip, one 16-step expanded editing overlay. No step/lane pages.
// This file defines matching paint/hit bounds only; it does not enable a GUI.
#pragma once
#include "Layout.h"
#include "ArpEdit.h"
#ifdef _WIN32
#include "SelectorGeometry.h"
#endif
namespace xs::arpUi {
inline constexpr int TabGap=vcfTabs::Gap,TabW=56,TabRight=matrixGrid::HalfWidth+matrixGrid::FieldX[2]+matrixGrid::FieldWidth[2];
inline constexpr int TabCount=3,TabLeft=TabRight-TabCount*TabW-(TabCount-1)*TabGap;
constexpr Bounds tab(int i){return {TabLeft+i*(TabW+TabGap),MiddleRowBottom+vcfTabs::Y,TabW,vcfTabs::Height};}
constexpr Bounds tabHit(int i){auto b=tab(i);return {b.x-TabGap/2,b.y-TabGap/2,b.w+TabGap,b.h+TabGap};}
inline constexpr int OverlayShift=MiddleRowBottom-faceGrid::TopHeight;
inline constexpr Panel overlay{0,faceGrid::TopHeight,panels[11].w,panels[11].h+OverlayShift,"ARPEGGIATOR"};
constexpr Bounds overlayShell(){return faceGrid::shell(overlay);}
constexpr Bounds done(){auto b=tab(2);b.y-=OverlayShift;return b;}
// Declared optical centre in quarter-pixels: x495.25 in the rev 7 title band.
inline constexpr int TitleCenterQuarter=1981;
inline constexpr int Rows=17,CompactRows=6,Steps=16,RowStep=matrixGrid::RowStep,RowH=moduleGrid::SelectorHeight;
inline constexpr int CompactLabelY=matrixGrid::LabelY,EditorRow0=matrixGrid::FirstRow-11*RowStep;
inline constexpr int ColX=matrixGrid::FieldX[0],ColW=matrixGrid::FieldWidth[0];
inline constexpr int LaneX=matrixGrid::FieldX[1],LaneW=62; // declared lane-label span ends with the two 30 px arrows
inline constexpr int CellX=LaneX+LaneW+lfoTabs::Gap,CellW=(TabRight-CellX-(Steps-1)*lfoTabs::Gap)/Steps;
inline constexpr int CellGap=lfoTabs::Gap,CellPitch=CellW+CellGap,LaneH=2*RowStep-CellGap;
inline constexpr int GraphicInset=4,GraphicW=CellW-2*GraphicInset;
inline constexpr int SegmentGap=CellGap,SegmentCount=8,SegmentW=(GraphicW-(SegmentCount-1)*SegmentGap)/SegmentCount;
inline constexpr int CueRightInset=11,SelectorGutter=12; // selector::ArrowGutterWidth; same text/arrow split
inline constexpr int SlotW=(ColW-3*TabGap)/4,ArrowW=(LaneW-CellGap)/2,KeepW=ColW-2*ArrowW-2*CellGap;
inline constexpr int NudgeW=1,NudgeH=4,NudgeY=12,TieOverhang=GraphicInset;
inline constexpr uint32_t SegmentOff=0x282e36;
// The engine and ARPS still support up to 32 steps. The rev-7 editor
// has exactly 16 cells, so an extended imported pattern is not editable
// until the user explicitly chooses a future conversion or page design.
inline bool editablePattern(const arp::Pattern&p){return arp::edit::editablePattern(p);}
static_assert(Steps==arp::edit::EditorSteps);
inline constexpr const char* ExtendedPatternReason=
  "Pattern exceeds 16 steps; plays unchanged. Step editing is read-only.";
inline constexpr std::array<arp::Lane,8> Lanes={arp::Note,arp::Vel,arp::Gate,arp::Prob,arp::CondLane,arp::Ratch,arp::ModA,arp::ModB};
inline constexpr std::array<arp::Lane,5> CompactDetails={arp::Prob,arp::CondLane,arp::Ratch,arp::ModA,arp::ModB};
constexpr int compactRow(int k){return matrixGrid::row(k);}
constexpr int editRow(int k){return EditorRow0+k*RowStep;}
constexpr int cellX(int i){return CellX+i*CellPitch;}
constexpr int laneRow(int k){return editRow(1+2*k);}
constexpr Bounds settings(int row,bool editing){return {ColX,editing?editRow(row):compactRow(row),ColW,RowH};}
constexpr Bounds slot(int k,bool editing){return {ColX+k*(SlotW+TabGap),editing?editRow(7):compactRow(4),SlotW,RowH};}
constexpr Bounds arrow(int k,bool editing){return {(editing?ColX:LaneX)+k*(ArrowW+CellGap),editing?editRow(6):compactRow(0),ArrowW,RowH};}
constexpr Bounds keep(){return {ColX+2*(ArrowW+CellGap),editRow(6),KeepW,RowH};}
constexpr Bounds pattern(bool editing){return editing?settings(5,true):Bounds{CellX,compactRow(0),cellX(7)+CellW-CellX,RowH};}
constexpr Bounds now(){return {cellX(8),compactRow(0),TabRight-cellX(8),RowH};}
constexpr Bounds compactCell(int row,int step){return {cellX(step),compactRow(row),CellW,RowH};}
constexpr Bounds editStep(int step){return {cellX(step),editRow(0),CellW,RowH};}
constexpr Bounds editCell(int lane,int step){return {cellX(step),laneRow(lane),CellW,LaneH};}
constexpr Bounds laneLabel(int lane){return {LaneX,laneRow(lane)+matrixGrid::LabelToFieldGap,LaneW-SelectorGutter,matrixGrid::LabelHeight};}
constexpr Bounds laneLength(int lane){return {LaneX,laneRow(lane)+RowStep,LaneW,RowH};}
constexpr Bounds graphic(int lane,int step){return {cellX(step)+GraphicInset,laneRow(lane)+RowStep,GraphicW,RowH};}
constexpr Bounds segment(int lane,int step,int index){auto b=graphic(lane,step);return {b.x+index*(SegmentW+SegmentGap),b.y+1,SegmentW,b.h-2};}
constexpr int menuCueX(Bounds field){return field.x+field.w-CueRightInset;}
constexpr bool inside(Bounds b,int x,int y){return x>=b.x&&x<b.x+b.w&&y>=b.y&&y<b.y+b.h;}
// Native rows are shared by painted selectors and hit testing. Chord controls
// have no audited rev-7 placement yet and intentionally do not get coordinates.
struct ParameterField{int id,row;ControlKind kind;};
inline constexpr std::array<ParameterField,4> MainFields={{{ArpState,0,ControlKind::Selector},{ArpRate,1,ControlKind::Selector},{ArpOctaves,2,ControlKind::Selector},{ArpOrder,3,ControlKind::Selector}}};
inline constexpr std::array<ParameterField,4> FeelFields={{{ArpGate,12,ControlKind::Amount},{ArpSwing,13,ControlKind::Amount},{ArpChance,14,ControlKind::Amount},{ArpAccent,15,ControlKind::Amount}}};
// Assert audited native positions and exact repeated rulers, not approximate screenshots.
#ifdef _WIN32
static_assert(SelectorGutter==selector::ArrowGutterWidth);
#endif
static_assert(TabLeft==804&&tab(1).x==864&&tab(2).x==924&&TabRight==980);
static_assert(overlayShell().x==1&&overlayShell().y+faceGrid::HeaderHeight==190&&overlayShell().w==990&&overlayShell().h==377);
static_assert(done().y+faceGrid::HeaderHeight==191&&EditorRow0+faceGrid::HeaderHeight==221);
static_assert(compactRow(0)+faceGrid::HeaderHeight==441&&CompactLabelY+faceGrid::HeaderHeight==426);
static_assert(editRow(Rows-1)+RowH+faceGrid::HeaderHeight==559);
static_assert(CellX==214&&CellW==46&&cellX(15)+CellW==TabRight);
static_assert(GraphicW==38&&SegmentW==3&&SegmentCount*SegmentW+7*SegmentGap==GraphicW);
static_assert(SlotW==21&&slot(3,true).x+SlotW==ColX+ColW&&KeepW==32&&keep().x+KeepW==ColX+ColW);
static_assert(arrow(1,false).x==182&&arrow(1,false).x+ArrowW==LaneX+LaneW);
static_assert(pattern(false).w==382&&now().x==598&&now().w==382&&menuCueX(pattern(false))==585);
static_assert(menuCueX(settings(0,true))==115&&menuCueX(laneLength(0))==201&&laneLabel(0).x+laneLabel(0).w/2==175);
}
