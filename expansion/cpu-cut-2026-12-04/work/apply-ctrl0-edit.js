// Stage-2 cut: no-route fast path in controlBase. Usage: node apply-ctrl0-edit.js <ExpandedEngine.h>
const fs=require('fs');const f=process.argv[2];let s=fs.readFileSync(f,'utf8').replace(/\r\n/g,'\n');
const anchor='    std::array<float,DestinationCount> destinations{},continuous{};\n    float sensitivity0=';
if(!s.includes(anchor))throw Error('anchor missing');if(s.includes('CPU cut 2026-12-05: no matrix routes'))throw Error('already applied');
const add=`    // CPU cut 2026-12-05: no matrix routes and no step tails. Between full
    // evaluations of the same prepare generation every value below except the
    // filter control is constant (choices, curves, depths, rates; pitch and
    // envelope-rate steps are zero), so only the filter recursion runs.
    // Bit-identical; any prepare() changes the generation and forces the full path.
    if(routeCount==0&&v.controlDestinations==0&&v.control&&!v.firstSample&&v.choicesGeneration==choicesGeneration){
      static const std::array<float,DestinationCount> none{};
      v.modSmoothing=false;
      float s0=v.selection[15]<0?velocitySensitivity[0]:v.egVelocity[0],s1=v.selection[19]<0?velocitySensitivity[1]:v.egVelocity[1];
      updateFilterControl(v,lfoSample,none,float(v.eg[0].value*(1-s0+s0*v.velocity)),float(v.eg[1].value*(1-s1+s1*v.velocity)));
      return;
    }
`;
s=s.replace(anchor,add+anchor);fs.writeFileSync(f,s.replace(/\n/g,'\r\n'));console.log('applied',f);
