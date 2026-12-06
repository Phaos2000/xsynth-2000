const fs=require("fs");const B=String.fromCharCode(92);
for(const f of ["REPORT.md","EXPERIMENTS.md"]){let t=fs.readFileSync(f,"utf8");t=t.replace(/work[\x00-\x1f]?uild-cap64/g,"work"+B+"build-cap64");
const bad=[...t].filter(c=>c.charCodeAt(0)<32&&c!="\n"&&c!="\r").length;console.log(f,"control chars",bad);fs.writeFileSync(f,t);}
