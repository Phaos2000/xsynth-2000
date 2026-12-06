// GPL-2.0-or-later. Isolated cache-stride experiment; no production layout change.
#define NOMINMAX
#include "../port/Core.h"
#define xs inline_study
#include "../artifacts/unison-voice-stealing-review/inline-study/Core.h"
#undef xs
#define xs before_study
#include "../tests/pre-unison-architecture/Core.h"
#undef xs
#include <windows.h>
#include <chrono>
#include <memory>
#include <fstream>
#include <iostream>
template<class E>void init(E&e,int count,bool table=false){
 if(table){if constexpr(std::is_same_v<E,xs::Engine>){static const xs::table::Bank bank("artifacts/continuation-review/reader/prepared.p8rd");e.setAssets(&bank);}else if constexpr(std::is_same_v<E,inline_study::Engine>){static const inline_study::table::Bank bank("artifacts/continuation-review/reader/prepared.p8rd");e.setAssets(&bank);}else{static const before_study::table::Bank bank("artifacts/continuation-review/reader/prepared.p8rd");e.setAssets(&bank);}}
e.set(xs::VoiceMode,1);e.set(xs::Voices,1);e.set(xs::Unison,count/3.);e.set(xs::Detune,.6);e.set(23,.15);e.set(7,.5);e.set(21,.35);e.set(24,.4);e.set(25,.4);e.set(xs::RasterFirst,1);e.set(xs::RasterFirst+1,1);if(table)for(int o=0;o<2;++o){e.set(xs::oscParam(o,0),.5);e.set(xs::oscParam(o,1),(o?8:0)/65535.);e.set(xs::oscParam(o,3),.37);e.set(xs::oscParam(o,4),1);e.set(xs::oscParam(o,5),1);}e.reset(96000);for(int i=0;i<32/xs::UnisonCounts[count];++i)e.note(36+i,true,.7f,i);for(int i=0;i<4096;++i)e.next();}
template<class E>void bench(const char*name,int count,std::ofstream&csv,bool table=false){auto e=std::make_unique<E>();init(*e,count,table);for(int repeat=0;repeat<5;++repeat){ULONG64 a=0,b=0;QueryThreadCycleTime(GetCurrentThread(),&a);auto begin=std::chrono::steady_clock::now();double sum=0;for(int n=0;n<64000;++n)sum+=e->next();double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-begin).count();QueryThreadCycleTime(GetCurrentThread(),&b);csv<<name<<','<<(table?"BAND_MORPH":"RASTER")<<','<<xs::UnisonCounts[count]<<','<<repeat<<','<<us/1000<<','<<(b-a)/1000.<<','<<sum<<'\n';csv.flush();}}
int main(int argc,char**argv){if(argc!=2)return 2;DWORD_PTR mask=0,system=0;if(GetProcessAffinityMask(GetCurrentProcess(),&mask,&system)&&mask)SetThreadAffinityMask(GetCurrentThread(),mask&(~mask+1));std::cout<<"Default Engine="<<sizeof(xs::Engine)<<" Padded Engine="<<sizeof(inline_study::Engine)<<" bytes\n";std::ofstream csv(argv[1]);csv<<"renderer,source,unison,repeat,wall_us_per64,thread_cycles_per64,checksum\n";for(bool table:{false,true})for(int count=0;count<4;++count){bench<before_study::Engine>("frozen_before_extraction",count,csv,table);bench<xs::Engine>("extracted_default",count,csv,table);bench<inline_study::Engine>("cache_padded_voice",count,csv,table);}for(bool table:{false,true}){auto a=std::make_unique<xs::Engine>();auto b=std::make_unique<inline_study::Engine>();init(*a,3,table);init(*b,3,table);for(int n=0;n<100000;++n)if(a->next()!=b->next()){std::cerr<<"inline output mismatch\n";return 1;}}std::cout<<"PASS isolated cache-stride audio equality;120 timing rows, fixed thread affinity.\n";}
