// GPL-2.0-or-later. Convert a reviewed authoring pack, including its matching
// audition text, to ARPS v1 single-slot templates. No pattern content is built in.
// Usage: node pack-arp-library.cjs patterns.json audition.txt new-output-dir
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const {createHash} = require('node:crypto');
const [source, audition, output] = process.argv.slice(2);
if (process.argv.length !== 5) throw Error('Expected source JSON, audition text and a new output directory');
const sum = value => createHash('sha256').update(value).digest('hex');
const lanes = ['trig','vel','gate','prob','cond','ratch','note','moda','modb'];
const dirs = ['FWD','REV','PEND','RAND'];
const orders = ['UP','DOWN','UP-DOWN','UP-DN INCL','DOWN-UP','AS PLAYED','RANDOM','RANDOM ONCE',
                'WALK','CONVERGE','DIVERGE','THUMB','PINKY','CHORD','SEQ'];
const octaves = ['UP','DOWN','UP-DOWN','ALTERNATE'];
const conditions = ['', 'R','1ST','!1ST','PRE','!PRE','FILL','!FILL','HELD','HARD'];
const velocities = ['PATTERN','PLAYED','MIX'];
const rates = {'1/4':1,'1/8':.5,'1/8T':1/3,'1/16':.25,'1/16T':1/6,'1/32':.125};
const columns = ['on','tie','vel','gate','prob','cond','a','b','ratch','ratchVel','ratchPitch',
                 'ratchProb','accent','slide','nudge','note','modA','modB'];
const ranges = [[0,1],[0,1],[1,127],[1,200],[0,100],[0,9],[1,16],[1,8],[1,8],[-100,100],
                [-12,12],[0,100],[0,1],[0,1],[-23,23],[-24,127],[-100,100],[-100,100]];
const input = fs.readFileSync(source);
const reference = fs.readFileSync(audition);
const rows = JSON.parse(input);
const lines = reference.toString('utf8').trim().split(/\r?\n/);
const result = [], manifest = [], names = new Set();
let cursor = 0, context = 'pack';
function check(test, message) { if (!test) throw Error(context + ': ' + message); }
function index(values, value) {
  const n = values.indexOf(value);
  check(n >= 0, 'unknown enum ' + value);
  return n;
}
function int(v, lo, hi) {
  check(Number.isInteger(v) && v >= lo && v <= hi,'out of bounds ' + v);
  return v;
}
function tokens(tag) {
  const line = lines[cursor++];
  check(line && line.startsWith(tag + ' '), 'expected ' + tag + ' at line ' + cursor);
  return line.slice(2).split(' ');
}
for (const row of rows) {
  context = row.name;
  check(typeof row.name === 'string' && row.name.trim() === row.name && row.name.length
        && [...row.name].length <= 24 && !names.has(row.name), 'invalid or duplicate name');
  names.add(row.name);
  const p = row.play;
  const order = index(orders,p.order), oct = int(p.octaves,1,4), oo = index(octaves,p.octOrder);
  const rate = rates[p.rate], velocity = index(velocities,p.velocity);
  check(rate !== undefined && p.gate >= .01 && p.gate <= 2 && p.swing >= .5 && p.swing <= .75, 'invalid play settings');
  const length = int(row.length,1,32);
  const head = tokens('P');
  const fields = [order,oct,oo,rate,p.gate,p.swing,length,row.keys.length,...row.keys];
  check(fields.every((v,i)=>Number(head[i]) === v), 'audition settings or keys differ');
  const metadata = head.slice(fields.length).join(' ').split('|');
  check(metadata.length === 3 && metadata[1] === row.category && metadata[2] === row.name, 'audition identity differs');
  const laneBytes = [...lanes.map(k=>int(row.laneLen[k] ?? 0,0,32)),...lanes.map(k=>index(dirs,row.laneDir[k] ?? 'FWD'))];
  const laneRow = tokens('L').map(Number);
  check(laneRow.length === 18 && laneBytes.every((v,i)=>v===laneRow[i]), 'audition lane map differs');
  check(row.steps.length === Math.max(length,...laneBytes.slice(0,9)), 'incomplete JSON steps');
  const data = Buffer.alloc(516);
  let n=0;
  const byte=v=>{data[n++]=v;};
  byte(length); laneBytes.forEach(byte);
  [1,order,oct,oo,velocity].forEach(byte);
  for (const v of [rate,p.gate,p.swing]) {data.writeFloatLE(v,n);n+=4;}
  let shadowedModA = 0;
  for(let i=0;i<32;++i) {
    const x=tokens('S').map(Number);
    check(x.length === 18,'incomplete audition step');
    ranges.forEach(([lo,hi],k)=>int(x[k],lo,hi));
    check(x[5] !== 1 || x[6] <= x[7], 'invalid ratio');
    const step=row.steps[i];
    if (step) {
      check(columns.every((k,j)=>(k==='cond' ? index(conditions,step[k]) : step[k]) === x[j]), 'step ' + (i+1) + ' differs');
      if (step.moda !== undefined && step.moda !== step.modA) ++shadowedModA;
    }
    byte(x[0] | (x[1]<<1) | (x[12]<<2) | (x[13]<<3));
    for(const j of [2,3,4,5,6,7,8,9,10,11,14,15,16,17]) byte(x[j]);
  }
  check(n === data.length, 'ARPS layout mismatch');
  result.push({name:row.name,category:row.category,author:row.author,tags:row.tags,arps1:data.toString('hex')});
  manifest.push({index:result.length,name:row.name,category:row.category,author:row.author,tags:row.tags,
                 keys:row.keys,steps:length,slotSha256:sum(data),shadowedModA});
}
check(rows.length > 0 && cursor === lines.length,'orphan rows or empty pack');
const factory = JSON.stringify(result) + '\n';
const inventory = {count:rows.length, sourceSha256:sum(input), auditionSha256:sum(reference), factorySha256:sum(factory),
                   patterns:manifest};
fs.mkdirSync(output);
fs.writeFileSync(path.join(output,'factory.json'),factory,{flag:'wx'});
fs.writeFileSync(path.join(output,'manifest.json'),JSON.stringify(inventory,null,2)+'\n',{flag:'wx'});
console.log(rows.length + ' patterns validated against the audition source. SHA256 ' + sum(factory));
