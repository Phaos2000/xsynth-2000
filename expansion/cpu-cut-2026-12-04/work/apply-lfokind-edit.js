// CPU cut 2026-12-05 (6th): memoise the per-sample discrete() lookups of the extra LFOs' shape and random kind.
// discrete() is a pure function of (id,value): a memo keyed on the exact input value is bit-identical.
const fs=require('fs');const f=process.argv[2];let s=fs.readFileSync(f,'utf8');const nl=s.includes('\r\n')?'\r\n':'\n';
const decl='  std::array<lfoMotion::Settings,4> lfoSettings{};';
const old1=' int lfoKind=index?discrete(lfoParam(index,3),state[lfoParam(index,3)]):this->lfoKind;';
const old2=' int randomKind=index?discrete(lfoParam(index,7),state[lfoParam(index,7)]):this->randomKind;';
const neu1=' int lfoKind=this->lfoKind,randomKind=this->randomKind;';
const neu2=' if(index){auto&kc=lfoKindCache[index];double a=state[lfoParam(index,3)],b=state[lfoParam(index,7)];if(!kc.valid||kc.shapeIn!=a){kc.shapeIn=a;kc.shape=discrete(lfoParam(index,3),a);}if(!kc.valid||kc.randomIn!=b){kc.randomIn=b;kc.random=discrete(lfoParam(index,7),b);}kc.valid=true;lfoKind=kc.shape;randomKind=kc.random;}';
for(const p of [decl,old1,old2])if(s.split(p).length!==2){console.error('pattern count wrong',p);process.exit(1);}
s=s.replace(decl,decl+nl+'  // CPU cut 2026-12-05: memo of discrete() for extra LFO shape/random kind (pure function, bit-identical).'+nl+'  struct LfoKindCache{double shapeIn=0,randomIn=0;int shape=0,random=0;bool valid=false;};'+nl+'  std::array<LfoKindCache,4> lfoKindCache{};');
s=s.replace(old1,neu1).replace(old2,neu2);fs.writeFileSync(f,s);console.log('applied');
