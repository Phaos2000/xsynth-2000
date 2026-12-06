const fs=require('fs');
const rd=f=>fs.readFileSync(f,'utf8').replace(/\r\n/g,'\n'), wr=(f,s)=>fs.writeFileSync(f,s.replace(/\n/g,'\r\n'));
const rep=(s,a,b)=>{if(!s.includes(a))throw new Error('miss '+a.slice(0,40));return s.replace(a,b);};
let e=rd('ExpandedEngine.h');
e=rep(e,`    lfoModifierFeedback.fill(0);int count=0;bool pending=false;
    for(int i=0;i<renderEnd();++i)if(auto&v=pool[i];v.active&&!v.retiring){
      const auto&note=v.group>=0&&groups[v.group].noteShared?pool[v.group*groupSize]:v;++count;
      for(int field=0;field<16;++field){int id=LfoModifierDestinationFirst+field;float value=note.mod[id];lfoModifierFeedback[field]+=value;uint32_t bits;std::memcpy(&bits,&value,4);pending|=(note.controlDestinations&(uint64_t(1)<<id))!=0||(bits&0x7fffffffu)!=0;}
    }
    if(count)for(float&value:lfoModifierFeedback)value/=count;
    lfoModifierFeedback`,
`    // Four lanes per field group: each field keeps its own float sum in voice order, so the
    // sums and the division are bit-identical to the scalar loop this replaces.
    __m128 sum[4]{_mm_setzero_ps(),_mm_setzero_ps(),_mm_setzero_ps(),_mm_setzero_ps()};int count=0;bool pending=false;
    const __m128i magnitude=_mm_set1_epi32(0x7fffffff);__m128i nonzero=_mm_setzero_si128();
    for(int i=0;i<renderEnd();++i)if(auto&v=pool[i];v.active&&!v.retiring){
      const auto&note=v.group>=0&&groups[v.group].noteShared?pool[v.group*groupSize]:v;++count;
      const float*m=note.mod.data()+LfoModifierDestinationFirst;
      for(int q=0;q<4;++q){auto x=_mm_loadu_ps(m+4*q);sum[q]=_mm_add_ps(sum[q],x);nonzero=_mm_or_si128(nonzero,_mm_and_si128(_mm_castps_si128(x),magnitude));}
      pending|=(note.controlDestinations&LfoModifierMask)!=0;
    }
    if(count){auto c=_mm_set1_ps(float(count));for(int q=0;q<4;++q)sum[q]=_mm_div_ps(sum[q],c);}
    for(int q=0;q<4;++q)_mm_storeu_ps(lfoModifierFeedback.data()+4*q,sum[q]);
    pending|=_mm_movemask_epi8(_mm_cmpeq_epi32(nonzero,_mm_setzero_si128()))!=0xffff;
    lfoModifierFeedback`);
wr('ExpandedEngine.h',e);console.log('ok');
