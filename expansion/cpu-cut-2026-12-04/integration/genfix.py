# Regenerate the frozen unshared-wave reference engine from the current port engine.
import sys
P,F=sys.argv[1],sys.argv[2]
def rd(p):return open(p,newline='').read()
def sub(s,a,b):
    assert s.count(a)==1,(a,s.count(a));return s.replace(a,b)
e=rd(P+'/ExpandedEngine.h')
e=sub(e,'#include "SharedNote.h"','#include "WaveSharingReferenceSharedNote.h"')
e=sub(e,'        sharedWaveControls|=waveChoice;\r\n' if '\r\n' in e else '        sharedWaveControls|=waveChoice;\n','')
e=sub(e,'bool commonDiscrete=waveChoice||','bool commonDiscrete=')
e=sub(e,'    const auto&controls=noteState?*noteState:v;','    const auto&controls=v;')
open(F+'/WaveSharingReference.h','w',newline='').write('// Frozen unshared-wave reference: generated from port/ExpandedEngine.h by\n// cpu-cut-2026-12-04/integration/genfix.py (wave sharing switched off).\n'+e)
s=rd(P+'/SharedNote.h')
nl='\r\n' if '\r\n' in s else '\n'
import re
s=re.sub(r'.*std::copy_n\(from\.waves,2,to\.waves\);std::copy_n\(from\.engines,2,to\.engines\);'+nl,'',s,count=1)
a=s.index('if(sharedWaveControls)ready=');b=s.index('else ready=ready&&!v.waves[o].remaining;}')
s=s[:a]+'ready=ready&&!v.waves[o].remaining;}'+s[b+len('else ready=ready&&!v.waves[o].remaining;}'):]
open(F+'/WaveSharingReferenceSharedNote.h','w',newline='').write(s)
