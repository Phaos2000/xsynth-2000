// GPL-2.0-or-later. Included inside Engine after fixed voice banks exist.
  static constexpr int DistortionSlots=2*MemberCapacity+8*XSYNTH_RETIRE_SLOTS;
  // Keep delay storage out of Voice's hot oscillator/filter cache lines.
  // Allocate once at engine construction, never in render/events/reset.
  mutable distortion::Storage<DistortionSlots> distortionBank;
  distortion::Control distortionControl;
  int distortionIndex(const Voice&v)const{
    auto address=reinterpret_cast<uintptr_t>(&v);
    auto locate=[&](const Voice*base,int count){auto first=reinterpret_cast<uintptr_t>(base);return address>=first&&address<first+sizeof(Voice)*count?int((address-first)/sizeof(Voice)):-1;};
    int index=locate(pool.data(),MemberCapacity);if(index>=0)return index;
    index=locate(topologyVoices.data(),MemberCapacity);if(index>=0)return MemberCapacity+index;
    for(int i=0;i<XSYNTH_RETIRE_SLOTS;++i){index=locate(retirePool[i].voices.data(),8);if(index>=0)return 2*MemberCapacity+i*8+index;}
    return -1;
  }
  void clearDistortion(Voice&v)const{int i=distortionIndex(v);if(i>=0)(*distortionBank)[i].clear();}
  void copyDistortion(Voice&to,const Voice&from)const{
    if(!distortionControl.live())return;int a=distortionIndex(to),b=distortionIndex(from);
    if(a>=0&&b>=0&&a!=b)(*distortionBank)[a]=(*distortionBank)[b];
  }
  void resetDistortion(){
    distortionControl.reset(sr,discrete(DistMode,state[DistMode]),effectiveDrive(state),state[DistMix],discrete(DistPlace,state[DistPlace]));
    for(auto&s:*distortionBank)s.clear();
  }
  void requestDistortion(){distortionControl.request(discrete(DistMode,state[DistMode]),effectiveDrive(state),state[DistMix],discrete(DistPlace,state[DistPlace]));}
  float distortedSample(Voice&v,float x)const{
    // Preserve Engine's existing logical-note fault retirement and counters.
    // A shaper must not conceal a nonfinite upstream filter/oscillator frame.
    if(!std::isfinite(x)){clearDistortion(v);return x;}
    int i=distortionIndex(v);return i<0?x:float((*distortionBank)[i].sample(x,distortionControl));
  }
  // CPU cut 2026-12-05: two members per SSE2 double register for the fold
  // modes. Same operations in the same order as distortion::process and
  // VoiceState::sample (no FMA, no reassociation), so every lane is bit-exact.
  // Anything else (other modes, mode fades, zero drive, non-finite input)
  // takes the original scalar path.
  static __m128d foldSin2(__m128d x){
    const __m128i n=_mm_cvtpd_epi32(_mm_mul_pd(x,_mm_set1_pd(0.31830988618379067154)));
    const __m128d nd=_mm_cvtepi32_pd(n);
    const __m128d r=_mm_sub_pd(_mm_sub_pd(x,_mm_mul_pd(nd,_mm_set1_pd(3.141592653589793116))),_mm_mul_pd(nd,_mm_set1_pd(1.2246467991473532e-16)));
    const __m128d z=_mm_mul_pd(r,r),z2=_mm_mul_pd(z,z),z4=_mm_mul_pd(z2,z2);
    auto c=[](double v){return _mm_set1_pd(v);};
    const __m128d t1=_mm_add_pd(c(-1./6),_mm_mul_pd(z,c(1./120)));
    const __m128d t2=_mm_mul_pd(z2,_mm_add_pd(c(-1./5040),_mm_mul_pd(z,c(1./362880))));
    const __m128d t3=_mm_mul_pd(z4,_mm_add_pd(_mm_add_pd(c(-1./39916800),_mm_mul_pd(z,c(1./6227020800.))),_mm_mul_pd(z2,c(-1./1307674368000.))));
    const __m128d poly=_mm_add_pd(_mm_add_pd(t1,t2),t3);
    const __m128d s=_mm_add_pd(r,_mm_mul_pd(_mm_mul_pd(r,z),poly));
    const __m128i odd=_mm_slli_epi64(_mm_shuffle_epi32(_mm_and_si128(n,_mm_set1_epi32(1)),_MM_SHUFFLE(1,1,0,0)),63);
    return _mm_xor_pd(s,_mm_castsi128_pd(odd));
  }
  static __m128d zap2(__m128d x){
    const __m128d magnitude=_mm_and_pd(x,_mm_castsi128_pd(_mm_set1_epi64x(0x7fffffffffffffffll)));
    return _mm_andnot_pd(_mm_cmplt_pd(magnitude,_mm_set1_pd(1e-20)),x);
  }
  template<int N>void distortedBatch(Voice**v,const float*in,float*out)const{
    auto&c=distortionControl;const int a=c.active,mode=c.mode[a];const auto&cfg=c.config[a];
    int index[N];bool fast=!c.fadeRemaining&&(mode==distortion::SineFold||mode==distortion::FeedbackFold||mode==distortion::SoftClip||mode==distortion::Harmonic)&&cfg.drive!=0;
    for(int i=0;i<N&&fast;++i){index[i]=distortionIndex(*v[i]);fast=index[i]>=0&&std::isfinite(in[i]);}
    if(!fast){for(int i=0;i<N;++i)out[i]=distortedSample(*v[i],in[i]);return;}
    distortion::History*h[4];double previous[4]{},input[4]{};
    for(int i=0;i<N;++i){auto&s=(*distortionBank)[index[i]];
      if(s.generation[a]!=c.generation[a]){s.history[a].clear(mode);s.generation[a]=c.generation[a];}
      h[i]=&s.history[a];previous[i]=h[i]->previous;input[i]=in[i];}
    const double color=cfg.drive>1?1:cfg.drive,mix=c.effectiveMix;const bool feedback=mode==distortion::FeedbackFold;
    for(int i=0;i<N;i+=2){
      const __m128d raw=_mm_loadu_pd(input+i);
      const __m128d x=_mm_min_pd(_mm_max_pd(raw,_mm_set1_pd(-32.)),_mm_set1_pd(32.));
      __m128d argument=_mm_mul_pd(_mm_set1_pd(cfg.k),x);
      if(feedback)argument=_mm_add_pd(argument,_mm_mul_pd(_mm_set1_pd(.5),_mm_loadu_pd(previous+i)));
      __m128d y;
      if(mode==distortion::SoftClip){const __m128d z=_mm_mul_pd(x,_mm_set1_pd(cfg.pre));y=_mm_div_pd(z,_mm_sqrt_pd(_mm_add_pd(_mm_set1_pd(1.),_mm_mul_pd(z,z))));}
      else if(mode==distortion::Harmonic){
        const __m128d u=_mm_min_pd(_mm_max_pd(_mm_mul_pd(x,_mm_set1_pd(1+3*cfg.drive)),_mm_set1_pd(-1.)),_mm_set1_pd(1.)),u2=_mm_mul_pd(u,u);
        const __m128d t3=_mm_sub_pd(_mm_mul_pd(_mm_mul_pd(_mm_mul_pd(_mm_set1_pd(4.),u),u),u),_mm_mul_pd(_mm_set1_pd(3.),u));
        const __m128d t5=_mm_add_pd(_mm_sub_pd(_mm_mul_pd(_mm_set1_pd(16.),_mm_mul_pd(_mm_mul_pd(u2,u2),u)),_mm_mul_pd(_mm_mul_pd(_mm_mul_pd(_mm_set1_pd(20.),u),u),u)),_mm_mul_pd(_mm_set1_pd(5.),u));
        y=_mm_add_pd(_mm_mul_pd(_mm_set1_pd(.5),t3),_mm_mul_pd(_mm_set1_pd(.5),t5));}
      else y=foldSin2(argument);
      if(feedback)_mm_storeu_pd(previous+i,zap2(y));
      __m128d wet=zap2(_mm_add_pd(x,_mm_mul_pd(_mm_sub_pd(y,x),_mm_set1_pd(color))));
      if(mix==0)wet=raw;else if(mix!=1)wet=_mm_add_pd(raw,_mm_mul_pd(_mm_sub_pd(wet,raw),_mm_set1_pd(mix)));
      alignas(16) double lanes[2];_mm_store_pd(lanes,wet);
      out[i]=float(lanes[0]);if(i+1<N)out[i+1]=float(lanes[1]);
    }
    if(feedback)for(int i=0;i<N;++i)h[i]->previous=previous[i];
  }
