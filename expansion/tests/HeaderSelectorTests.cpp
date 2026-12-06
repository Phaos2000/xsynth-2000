// GPL-2.0-or-later. Native header paint, scaled hit regions and selector isolation.
#include "Editor.h"
#include "Layout.h"
#include "PresetBrowser.h"
#include <filesystem>
#include <fstream>
#include <iostream>
static void check(bool ok,const char*msg){if(!ok)throw std::runtime_error(msg);}
static std::vector<uint32_t> capture(HWND w,int width,int height){
 BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=width;info.bmiHeader.biHeight=-height;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
 HDC dc=CreateCompatibleDC(nullptr);void*data=nullptr;auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&data,nullptr,0);check(dc&&bitmap&&data,"Capture allocation");auto old=SelectObject(dc,bitmap);SendMessageW(w,WM_PRINTCLIENT,WPARAM(dc),PRF_CLIENT);GdiFlush();auto p=static_cast<uint32_t*>(data);std::vector<uint32_t>result(p,p+width*height);SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);return result;
}
int main(int argc,char**argv){try{using namespace xs;check(argc==2,"Output folder argument");namespace fs=std::filesystem;fs::path out=fs::absolute(argv[1]);fs::create_directories(out);
 auto base=factory::initState();State state=base;int edits=0,gestures=0;Editor editor(nullptr);editor.read=[&]{return state;};editor.change=[&](int id,double value){state[id]=value;++edits;};editor.begin=editor.end=[&](int){++gestures;};editor.readProtect=[](){return true;};
 HWND parent=CreateWindowW(L"STATIC",L"Header geometry regression",WS_POPUP,0,0,1984,1136,nullptr,nullptr,nullptr,nullptr);auto w=editor.open(parent);check(w!=nullptr,"Native editor open");
 auto vcf=identityHeader::forPanel(panels[4]),lfo=identityHeader::forPanel(panels[7]);check(vcf.x==550&&vcf.y==4&&vcf.w==131&&vcf.h==14,"VCF bar geometry");check(lfo.x==12&&lfo.y==145&&lfo.w==119&&lfo.h==14,"LFO bar geometry");
 for(int i=0;i<2;++i){auto b=vcfTabs::bounds(i),h=vcfTabs::hit(i);check(b.x==684+22*i&&b.y==2&&b.w==18&&b.h==18,"Existing VCF button moved/resized");check(h.x==682+22*i&&h.y==0&&h.w==22&&h.h==22,"Existing VCF hit region changed");}
 for(int i=0;i<4;++i){auto b=lfoTabs::bounds(i);check(b.x==134+20*i&&b.y==143&&b.w==18&&b.h==18,"LFO header placement/dimensions");}
 check(vcf.x-(panels[4].x+faceGrid::ScrewInset+faceGrid::ScrewRadius)==3&&vcfTabs::bounds(0).x-vcf.x-vcf.w==3&&panels[4].x+panels[4].w-faceGrid::ScrewInset-faceGrid::ScrewRadius-(vcfTabs::bounds(1).x+18)==3,"VCF screw/bar/group spacing");
 check(lfo.x-(panels[7].x+faceGrid::ScrewInset+faceGrid::ScrewRadius)==3&&lfoTabs::bounds(0).x-lfo.x-lfo.w==3&&panels[7].x+panels[7].w-faceGrid::ScrewInset-faceGrid::ScrewRadius-(lfoTabs::bounds(3).x+18)==3,"LFO screw/bar/group spacing");
 std::ofstream csv(out/"header-geometry.csv");csv<<"theme,scale,vcf_bar_x,vcf_bar_y,vcf_bar_width,vcf_bar_height,lfo_bar_x,lfo_bar_y,lfo_bar_width,lfo_bar_height,clearance\n";size_t hits=0,proofs=0;
 for(int percent:{100,125,150,200}){double scale=percent/100.;int width=NativeWidth*percent/100,height=NativeHeight*percent/100;editor.resize(width,height);
  auto click=[&](int x,int y){SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));SendMessageW(w,WM_LBUTTONUP,0,MAKELPARAM(x,y));};
  for(unsigned material=0;material<theme::Count;++material){editor.setTheme(theme::Id(material));state=base;
   for(int i=0;i<4;++i){auto b=lfoTabs::pixelBounds(i,scale);
    for(POINT p:std::initializer_list<POINT>{{b.x,b.y},{b.x+b.w-1,b.y},{b.x,b.y+b.h-1},{b.x+b.w-1,b.y+b.h-1},{b.x+b.w/2,b.y+b.h/2}}){auto before=state;int count=edits,g=gestures;
     if(p.x==b.x&&p.y==b.y){auto other=lfoTabs::pixelBounds((i+1)%4,scale);click(other.x+other.w/2,other.y+other.h/2);SendMessageW(w,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(p.x,p.y));SendMessageW(w,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));}else click(p.x,p.y);
     check(state==before&&edits==count&&gestures==g,"Header identity click edited parameters");
     // Verify which LFO is selected by its existing Rate input path.
     state[lfoParam(i,4)]=0;state[lfoParam(i,0)]=.2;before=state;int x=int(std::round(36*scale)),y=int(std::round(247*scale));SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));SendMessageW(w,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x,y-int(std::round(10*scale))));SendMessageW(w,WM_LBUTTONUP,0,MAKELPARAM(x,y-int(std::round(10*scale))));check(state[lfoParam(i,0)]>.2,"Painted LFO edge selected wrong/no LFO");before[lfoParam(i,0)]=state[lfoParam(i,0)];check(state==before,"Header LFO Rate edit leaked");++hits;
    }
   }
   for(int i=0;i<2;++i){auto b=vcfTabs::hit(i);for(POINT p:std::initializer_list<POINT>{{b.x,b.y},{b.x+b.w-1,b.y+b.h-1},{b.x+b.w/2,b.y+b.h/2}}){auto before=state;int count=edits,g=gestures;click(int(std::round(p.x*scale)),int(std::round((p.y+48)*scale)));check(editor.selectedFilter==i&&state==before&&edits==count&&gestures==g,"VCF hit region/state changed");++hits;}}
   // An identity selection survives resize/theme changes and the old lower
   // tab position no longer selects a different LFO.
   auto last=lfoTabs::pixelBounds(3,scale);click(last.x+last.w/2,last.y+last.h/2);click(int(std::round(110*scale)),int(std::round(387*scale)));state[lfoParam(3,4)]=0;state[lfoParam(3,0)]=.2;int x=int(std::round(36*scale)),y=int(std::round(247*scale));SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));SendMessageW(w,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x,y-int(std::round(10*scale))));SendMessageW(w,WM_LBUTTONUP,0,MAKELPARAM(x,y-int(std::round(10*scale))));check(state[lfoParam(3,0)]>.2,"Old lower tab location changed selected LFO");
   state=base;editor.selectedFilter=0;auto first=lfoTabs::pixelBounds(0,scale);click(first.x+first.w/2,first.y+first.h/2);
   auto tag=std::string(theme::Names[material])+"-"+std::to_string(percent);check(editor.snapshot((out/("proof-"+tag+".png")).wstring().c_str(),percent,false),"Header proof PNG");auto image=capture(w,width,height);
   auto pixel=[&](double x,double y){return image[int(std::round((y+48)*scale))*width+int(std::round(x*scale))]&0xffffff;};
   for(int yy:{4,10,17}){check(pixel(682,yy)==pixel(725,yy)&&pixel(704,yy)==pixel(725,yy),"VCF bar bleeds into/behind selector group");++proofs;}
   for(int yy:{145,151,158})for(int xx:{132,153,173,193}){check(pixel(xx,yy)==pixel(213,yy),"LFO bar bleeds into/behind selector group");++proofs;}
   check(editor.snapshot((out/(tag+".png")).wstring().c_str(),percent,true),"Native themed PNG");csv<<theme::Names[material]<<','<<percent<<",550,4,131,14,12,145,119,14,3\n";
  }
 }
 editor.close();DestroyWindow(parent);std::cout<<"PASS "<<hits<<" native selector edge/hit/isolation checks, "<<proofs<<" no-bar-bleed pixel proofs, 24 native screenshots; 6 themes x100/125/150/200%; VCF hit regions exact and LFO selection/order preserved\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
