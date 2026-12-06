# Union merge: ours=working tree (integration), theirs=T (wip), base=LCS(P=pc snapshot, M=main) per file.
import sys,subprocess,difflib,os
P,M,T=sys.argv[1:4];files=sys.argv[4:]
def show(c,f):
  r=subprocess.run(['git','show',f'{c}:{f}'],capture_output=True)
  return None if r.returncode else r.stdout.decode('utf-8','surrogateescape').replace('\r\n','\n')
for f in files:
  p,m,t=show(P,f),show(M,f),show(T,f)
  if t is None:continue
  if not os.path.exists(f):
    os.makedirs(os.path.dirname(f),exist_ok=True);open(f,'w',newline='').write(t);print('NEW',f);continue
  raw=open(f,newline='',encoding='utf-8',errors='surrogateescape').read();crlf='\r\n' in raw;o=raw.replace('\r\n','\n')
  if o==t:continue
  pl=(p or '').splitlines(True);ml=(m or '').splitlines(True)
  sm=difflib.SequenceMatcher(None,pl,ml,autojunk=False)
  base=''.join(''.join(pl[a:a+n]) for a,b,n in sm.get_matching_blocks())
  for name,txt in (('/tmp/lm_o',o),('/tmp/lm_b',base),('/tmp/lm_t',t)):open(name,'w',newline='',encoding='utf-8',errors='surrogateescape').write(txt)
  n=subprocess.run(['git','merge-file','-L','integration','-L','base','-L','wip','/tmp/lm_o','/tmp/lm_b','/tmp/lm_t']).returncode
  out=open('/tmp/lm_o',newline='',encoding='utf-8',errors='surrogateescape').read()
  open(f,'w',newline='',encoding='utf-8',errors='surrogateescape').write(out.replace('\n','\r\n') if crlf else out)
  if n:print(n,f)
