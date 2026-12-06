// GPL-2.0-or-later. Actual-engine rapid resonance/stereo protection stimulus.
#include "Core.h"
#include <fstream>
#include <memory>
#include <iostream>
int main(int argc,char**argv){if(argc!=2)return 2;auto e=std::make_unique<xs::Engine>();e->setAssets(&xs::table::factoryBank());e->state=xs::defaults();e->state[xs::VoiceMode]=1;e->state[xs::Voices]=1;e->state[xs::Unison]=1;e->state[xs::Width]=1;e->state[23]=.5;e->reset(48000);for(int i=0;i<4;++i)e->note(48+i*4,true,.7f,i);std::ofstream out(argv[1],std::ios::binary);for(int i=0;i<96000;++i){if(i%8==0){e->set(22,.9+.1*(.5+.5*std::sin(2*xs::Pi*120*i/48000)));e->set(21,.01+.4*(.5+.5*std::sin(2*xs::Pi*7*i/48000)));}e->next();float pair[]={e->outputLeft(),e->outputRight()};if(!std::isfinite(pair[0])||!std::isfinite(pair[1]))return 1;out.write(reinterpret_cast<char*>(pair),8);}std::cout<<"PASS real rapid resonance/stereo stimulus\n";}
