// Isolation helper: undo cut 3 (LFO feedback in four SSE sums) in a given ExpandedEngine.h,
// using the two template strings of apply-lfofb-edit.js (old, new) in reverse.
const fs=require('fs'),path=require('path');
const src=fs.readFileSync(path.join(__dirname,'apply-lfofb-edit.js'),'utf8');
const parts=src.split('`');if(parts.length!==5)throw new Error('expected 2 template strings');
const oldText=parts[1],newText=parts[3];
const f=process.argv[2];let e=fs.readFileSync(f,'utf8');const crlf=e.includes('\r\n');e=e.replace(/\r\n/g,'\n');
if(e.split(newText).length!==2)throw new Error('cut 3 text not found exactly once');
e=e.replace(newText,()=>oldText);
fs.writeFileSync(f,crlf?e.replace(/\n/g,'\r\n'):e);console.log('reverted cut 3');
