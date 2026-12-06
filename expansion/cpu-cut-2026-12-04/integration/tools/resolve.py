# resolve.py <file> <spec.json>: spec = list per conflict: "i","w","iw","wi" or {"text": "..."}
import sys,json
f=sys.argv[1];spec=json.load(open(sys.argv[2]))
raw=open(f,newline='').read();crlf='\r\n' in raw;lines=raw.replace('\r\n','\n').split('\n')
out=[];i=0;k=0;mode=None;I=[];W=[]
while i<len(lines):
  l=lines[i]
  if l.startswith('<<<<<<< '):mode='i';I=[];W=[]
  elif l.startswith('=======') and mode=='i':mode='w'
  elif l.startswith('>>>>>>> ') and mode=='w':
    s=spec[k];k+=1;mode=None
    if isinstance(s,dict):out.extend(s['text'].split('\n'))
    else:
      for c in s:out.extend(I if c=='i' else W)
  elif mode=='i':I.append(l)
  elif mode=='w':W.append(l)
  else:out.append(l)
  i+=1
assert k==len(spec),(k,len(spec))
s='\n'.join(out)
open(f,'w',newline='').write(s.replace('\n','\r\n') if crlf else s)
print(f,'resolved',k)
