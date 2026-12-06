// CPU cut 2026-12-05 (5th): memoise the per-sample LFO delay/fade time conversion.
// lfoTime() is expm1(log(k)*n); with modifier routes it ran 2x per LFO per sample.
// Pure function of (input, sync, sample rate): cached result is bit-identical.
const fs=require('fs');const f=process.argv[2];let s=fs.readFileSync(f,'utf8');
const decl='  std::array<lfoMotion::Settings,4> lfoSettings{};';
const old='double delay=valueFor(0),fade=valueFor(1);motion.delay=motion.sync?lfoTimeBeats(delay):std::round(lfoTime(delay,0)*sr);motion.fade=motion.sync?lfoTimeBeats(fade):std::round(lfoTime(fade,1)*sr);';
const neu='double delay=valueFor(0),fade=valueFor(1);auto&tc=lfoTimeCache[index];'
 +'if(!tc.valid||tc.delayIn!=delay||tc.fadeIn!=fade||tc.sync!=motion.sync||tc.sr!=sr){tc.delayOut=motion.sync?lfoTimeBeats(delay):std::round(lfoTime(delay,0)*sr);tc.fadeOut=motion.sync?lfoTimeBeats(fade):std::round(lfoTime(fade,1)*sr);tc.delayIn=delay;tc.fadeIn=fade;tc.sync=motion.sync;tc.sr=sr;tc.valid=true;}'
 +'motion.delay=tc.delayOut;motion.fade=tc.fadeOut;';
if(s.split(decl).length!==2||s.split(old).length!==2){console.error('pattern count wrong');process.exit(1);}
s=s.replace(decl,decl+'\n  // CPU cut 2026-12-05: memo of lfoTime/lfoTimeBeats per LFO (pure function, bit-identical).\n  struct LfoTimeCache{double delayIn=0,fadeIn=0,sr=0;decltype(lfoMotion::Settings{}.delay) delayOut{},fadeOut{};decltype(lfoMotion::Settings{}.sync) sync{};bool valid=false;};\n  std::array<LfoTimeCache,4> lfoTimeCache{};');
s=s.replace(old,neu);fs.writeFileSync(f,s);console.log('applied');
