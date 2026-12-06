const fs=require('fs');const rows=fs.readFileSync(process.argv[2],'utf8').trim().split(/\r?\n/).slice(1);
const by={};for(const r of rows){const m=r.match(/^(-?\d+),(.*),(\d+)$/);if(!m)continue;const c=m[1];let f=m[2].replace(/^"|"$/g,'').replace(/ @ .*$/,'');(by[c]??={});by[c][f]=(by[c][f]||0)+ +m[3];}
for(const c of process.argv.slice(3)){const t=by[c];if(!t)continue;const tot=Object.values(t).reduce((a,b)=>a+b,0);console.log('CASE',c,'samples',tot);
Object.entries(t).sort((a,b)=>b[1]-a[1]).slice(0,14).forEach(([f,n])=>console.log('  '+(100*n/tot).toFixed(1)+'% '+f.slice(0,90)));}
