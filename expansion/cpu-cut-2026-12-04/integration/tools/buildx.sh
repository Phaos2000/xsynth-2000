#!/bin/bash
HERE=/home/user/bp
# Cloud (Linux g++) build of an engine harness from a port folder.
# usage: build.sh <port-dir> <harness.cpp> <out-exe> [extra g++ flags...]
# GCC needs `={}` -> `=Voice{}` on Voice assignments and a non-Windows contentHash
# (FNV stand-in; harnesses never compare against real SHA-256 hashes): both are
# applied to a scratch copy only. Bit-exactness is always judged between two
# builds made by this same script, never against Windows/MSVC output.
set -e; E=${XS_E:-/home/user/xs/expansion}
P=$1; H=$2; O=$3; shift 3; W=${CLOUD_WORK:-/tmp/xs-cloud}; mkdir -p $W
S=$W/port-$(basename $O); rm -rf $S; mkdir -p $S; cp -r $P/. $S/
sed -i -E 's/(\bv|\*chosen|pool\[[^]]*\]|voice|target|incoming|r|w|member)=\{\}/\1=Voice{}/g' $S/ExpandedEngine.h $S/UnisonGroups.h
python3 - "$S/DocumentAssets.cpp" <<'PY'
import sys
p=sys.argv[1];s=open(p).read()
a=s.index('#ifndef NOMINMAX');b=s.index('namespace xs { namespace table {')
s=s[:a]+'#include <cstring>\nnamespace xs { namespace documentState {\nstd::array<uint8_t,32> contentHash(int n,int frames,const std::vector<float>&s){std::array<uint8_t,32>h{};uint64_t x=1469598103934665603ull^uint64_t(n)^(uint64_t(frames)<<32);for(float f:s){uint32_t b;std::memcpy(&b,&f,4);x=(x^b)*1099511628211ull;}for(int i=0;i<32;++i)h[i]=uint8_t(x>>((i%8)*8))^uint8_t(i);return h;}\n}}\n'+s[b:]
open(p,'w').write(s)
PY
T=$W/tests-$(basename $O); rm -rf $T; cp -r $E/tests $T; mkdir -p $T/support; cp $HERE/support/CpuAuditAffinity.h $T/support/
for f in $T/fixtures/WaveSharingReference.h $T/fixtures/WaveSharingReferenceSharedNote.h; do [ -f $f ] && sed -i -E "s/(\bv|\*chosen|pool\[[^]]*\]|voice|target|incoming|r|w|member)=\{\}/\1=Voice{}/g" $f; done
cp $H $T/
g++ -std=c++17 -O2 -DNOMINMAX -I$HERE -I$S -I$T -I$E -I$E/assets "$@" $T/$(basename $H) $S/DocumentAssets.cpp $S/FactoryAssets.cpp -o $O -lpthread
