// Isolation helper: remove cut 4 (no-route fast path) from a given ExpandedEngine.h, using the inserted text of apply-ctrl0-edit.js.
const fs=require('fs'),path=require('path');
const src=fs.readFileSync(path.join(__dirname,'apply-ctrl0-edit.js'),'utf8');
const parts=src.split('`');if(parts.length!==3)throw new Error('expected 1 template string');
const add=parts[1];const f=process.argv[2];let e=fs.readFileSync(f,'utf8');const crlf=e.includes('\r\n');e=e.replace(/\r\n/g,'\n');
if(e.split(add).length!==2)throw new Error('cut 4 text not found exactly once');
e=e.replace(add,()=>'');fs.writeFileSync(f,crlf?e.replace(/\n/g,'\r\n'):e);console.log('reverted cut 4');
