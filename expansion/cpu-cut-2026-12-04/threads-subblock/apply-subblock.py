#!/usr/bin/env python3
# Applies the sub-block worker-thread candidate to a port folder (in place).
# Every change is inside #ifdef XSYNTH_WORKER_THREADS or expands to the original
# expression without it, so a build without the option is unchanged.
import sys,re,os
P=sys.argv[1]
def edit(name,pairs):
    f=os.path.join(P,name);raw=open(f,newline='').read();crlf='\r\n' in raw;s=raw.replace('\r\n','\n')
    for old,new,count in pairs:
        n=s.count(old)
        if n!=count: sys.exit(f"{name}: expected {count} of {old[:70]!r}, found {n}")
        s=s.replace(old,new)
    open(f,'w',newline='').write(s.replace('\n','\r\n') if crlf else s)
E='ExpandedEngine.h'
MACROS='''#include "GroupRunner.h"
#ifdef XSYNTH_WORKER_THREADS
#include <atomic>
#if !defined(_MSC_VER)
#include <x86intrin.h>
#endif
#endif
// Worker-thread candidate: per-sample global values a member reads during
// rendering. On the serial path a member's frame is 0 and the engine fields are
// read exactly as before; inside a parallel sub-block frame k+1 holds sample k.
#ifdef XSYNTH_WORKER_THREADS
#define XS_LFO0(v) ((v).frame?blockFrames[(v).frame-1].lfo0:lfoValue)
#define XS_LFOV(v,l) ((v).frame?blockFrames[(v).frame-1].lfo[l]:lfoValues[l])
#define XS_DUALFRAMES(v) ((v).frame?blockFrames[(v).frame-1].dual:dualControlFrames)
#define XS_FAULTS faultCounter()
// Members and note groups are written by different threads: one cache line each.
#define XS_THREAD_ALIGN alignas(64)
#else
#define XS_LFO0(v) lfoValue
#define XS_LFOV(v,l) lfoValues[l]
#define XS_DUALFRAMES(v) dualControlFrames
#define XS_FAULTS numericalFaults
#define XS_THREAD_ALIGN
#endif
'''
edit(E,[
 ('  struct Voice {\n    float phase[2]{},highFilter[4]{};','  struct XS_THREAD_ALIGN Voice {\n    float phase[2]{},highFilter[4]{};',1),
 ('#include "DiscreteDiagnostics.h"\n','#include "DiscreteDiagnostics.h"\n'+MACROS,1),
 ('    std::array<std::array<float,2>,4> previousPulseDuty{{{{-1,-1}},{{-1,-1}},{{-1,-1}},{{-1,-1}}}};\n  };',
  '    std::array<std::array<float,2>,4> previousPulseDuty{{{{-1,-1}},{{-1,-1}},{{-1,-1}},{{-1,-1}}}};\n#ifdef XSYNTH_WORKER_THREADS\n    uint8_t frame=0;\n#endif\n  };',1),
 ('    if(v.control==0||v.modSmoothing){control(v,lfoValue);return;}','    if(v.control==0||v.modSmoothing){control(v,XS_LFO0(v));return;}',1),
 ('    control(v,lfoValue);\n','    control(v,XS_LFO0(v));\n',1),
 ('position[r.destination-42]+=(r.source==1?lfoSample:lfoValues[r.source-10])','position[r.destination-42]+=(r.source==1?lfoSample:XS_LFOV(v,r.source-10))',1),
 ('value+=(r.source==1?lfoSample:lfoValues[r.source-10])','value+=(r.source==1?lfoSample:XS_LFOV(v,r.source-10))',1),
 ('v.random,1,lfoValues[1],lfoValues[2],lfoValues[3]','v.random,1,XS_LFOV(v,1),XS_LFOV(v,2),XS_LFOV(v,3)',1),
 ('for(int l=1;l<4;++l)filterLfo+=lfoValues[l]','for(int l=1;l<4;++l)filterLfo+=XS_LFOV(v,l)',1),
 ('      float directPitch=lfoValue*lfoDepth*note.lfoPitch;for(int l=1;l<4;++l)directPitch+=lfoValues[l]',
  '      float directPitch=XS_LFO0(note)*lfoDepth*note.lfoPitch;for(int l=1;l<4;++l)directPitch+=XS_LFOV(note,l)',1),
 ('    float lfoDepth=std::max(0.f,1+note.mod[11]);float directPitch=lfoValue*lfoDepth*note.lfoPitch;for(int l=1;l<4;++l)directPitch+=lfoValues[l]',
  '    float lfoDepth=std::max(0.f,1+note.mod[11]);float directPitch=XS_LFO0(note)*lfoDepth*note.lfoPitch;for(int l=1;l<4;++l)directPitch+=XS_LFOV(note,l)',3),
 ('      if(!std::isfinite(sample)) { ++numericalFaults;','      if(!std::isfinite(sample)) { ++XS_FAULTS;',2),
])
edit('UnisonGroups.h',[('  struct Group {bool active=false,','  struct XS_THREAD_ALIGN Group {bool active=false,',1)])
edit('DualVcf.h',[
 ('    if(!filterRoute&&!dualControlFrames)return;','    if(!filterRoute&&!XS_DUALFRAMES(v))return;',1),
 ('void advanceSecondary(Voice&v){if(!filterRoute&&!dualControlFrames)return;','void advanceSecondary(Voice&v){if(!filterRoute&&!XS_DUALFRAMES(v))return;',1),
])
# Block machinery, inserted before the SIMD next().
BLOCK=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'EngineBlock.inc')).read()
edit(E,[('  float next() {\n    if(!groupLive||groupSize<4)return nextScalar();','  '+BLOCK.strip()+'\n  float next() {\n    if(!groupLive||groupSize<4)return nextScalar();',1)])
print('applied')
# Plugin: helper threads while the processor is active, and sub-block spans.
HERE=os.path.dirname(os.path.abspath(__file__))
f=os.path.join(P,'Plugin.cpp');s=open(f,newline='').read();crlf='\r\n' in s
if crlf:s=s.replace('\r\n','\n')
def once(old,new):
    global s
    if s.count(old)!=1: sys.exit('Plugin.cpp: expected 1, found %d of %r'%(s.count(old),old[:60]))
    s=s.replace(old,new)
lines=s.split('\n');lines.insert(2,'#ifdef XSYNTH_WORKER_THREADS\n#include "GroupWorkers.h"\n#include <memory>\n#include <vector>\n#include <algorithm>\n#endif');s='\n'.join(lines)
ACT='  tresult PLUGIN_API setActive(TBool on) override {\n    wasPlaying = false;\n    protection.reset();\n    engine.reset(processSetup.sampleRate > 0 ? processSetup.sampleRate : 44100);\n'
once(ACT,open(os.path.join(HERE,'PluginWorkers.inc')).read()+ACT+'#ifdef XSYNTH_WORKER_THREADS\n    engine.attachWorkers(nullptr);workers.reset();\n    if(on){if(int helpers=workerHelpers()){workers=std::make_unique<xs::GroupWorkers>(helpers);engine.attachWorkers(workers.get());}}\n#endif\n')
a=s.index('    for(int i=0;i<data.numSamples;++i) {\n      if(active||eventReady)apply(i);')
b=s.index('    if(data.numOutputs>0 && data.outputs)data.outputs[0].silenceFlags',a)
LOOP=open(os.path.join(HERE,'PluginLoop.inc')).read()
# MORPH (integration line): its control tick runs every TickSamples samples inside
# the per-sample loop; a span then ends at the next tick and the tick runs first.
m=re.search(r'\n(      if\(morph\.isActive\(\)&&i%xs::morph::TickSamples==0\)\{[^\n]*)\n',s[a:b])
if m:
    L='      if(active||eventReady)apply(i);\n      int span=std::min(data.numSamples-i,64);\n'
    assert LOOP.count(L)==1
    LOOP=LOOP.replace(L,'      if(active||eventReady)apply(i);\n'+m.group(1)+'\n      int span=std::min(data.numSamples-i,64);\n      if(morph.isActive())span=std::min(span,xs::morph::TickSamples-i%xs::morph::TickSamples);\n')
s=s[:a]+LOOP+s[a:b]+'#endif\n'+s[b:]
if crlf:s=s.replace('\n','\r\n')
open(f,'w',newline='').write(s)
print('plugin applied')
