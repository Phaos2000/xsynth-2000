#!/usr/bin/env python3
# Builds blind trials from middle_b_render output: for each changed scene, 6 trials,
# B (middle version) on X in 3 of them and on Y in the other 3 (shuffled, fixed seed).
# Writes 24-bit WAVs trial-NN-X/Y and KEY.csv (keep closed until the answers are in).
import sys,os,csv,random,wave,numpy as np
src,dst=sys.argv[1],sys.argv[2];os.makedirs(dst,exist_ok=True)
def readf(p):
    b=open(p,'rb').read();i=b.index(b'data')+8;return np.frombuffer(b[i:],dtype='<f4').reshape(-1,2)
def write24(p,x):
    x=np.clip(x,-1,1-2**-23);q=np.round(x*8388607).astype('<i4').reshape(-1)
    raw=np.zeros((q.size,3),np.uint8);raw[:,0]=q&255;raw[:,1]=(q>>8)&255;raw[:,2]=(q>>16)&255
    w=wave.open(p,'wb');w.setnchannels(2);w.setsampwidth(3);w.setframerate(48000);w.writeframes(raw.tobytes());w.close()
key=list(csv.DictReader(open(os.path.join(src,'key.csv'))))
rng=random.Random(20261206);rows=[];n=0
for k in key:
    if k['identical'].startswith('yes'):continue
    x=readf(os.path.join(src,k['scene']+'-X.wav'));y=readf(os.path.join(src,k['scene']+'-Y.wav'))
    a,b=(y,x) if k['X'].startswith('B') else (x,y)
    order=[True]*3+[False]*3;rng.shuffle(order)
    for t,bOnX in enumerate(order,1):
        n+=1;name=f"{k['scene']}-trial{t}"
        write24(os.path.join(dst,name+'-X.wav'),b if bOnX else a);write24(os.path.join(dst,name+'-Y.wav'),a if bOnX else b)
        rows.append((name,'B (middle)' if bOnX else 'A (every sample)','A (every sample)' if bOnX else 'B (middle)'))
with open(os.path.join(dst,'KEY.csv'),'w',newline='') as f:
    w=csv.writer(f);w.writerow(['trial','X','Y']);w.writerows(rows)
print(n,'trials')
