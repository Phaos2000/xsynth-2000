#ifdef XSYNTH_WORKER_THREADS
    // Candidate: render event-free spans of up to 64 samples per engine call.
    // A span ends before the next note event or parameter point; a parameter
    // that is interpolated every sample keeps the span at one sample, exactly
    // as the per-sample loop below applies it.
    float blockLeft[64],blockRight[64];
    for(int i=0;i<data.numSamples;) {
      if(active||eventReady)apply(i);
      int span=std::min(data.numSamples-i,64);
      if(eventReady)span=std::min(span,std::max(1,int(event.sampleOffset)-i));
      for(int q=0;q<active&&span>1;++q){const auto&lane=lanes[q];if(!lane.available)continue;
        if(lane.continuous&&lane.offset>lane.previousOffset)span=1;else span=std::min(span,std::max(1,lane.offset-i));}
      const int rendered=engine.nextBlock(blockLeft,blockRight,span);
      for(int k=0;k<rendered;++k,++i){
        float left=blockLeft[k],right=blockRight[k];protection.sample(left,right,left,right,protecting);silent&=left==0&&right==0;
        if(data.numOutputs>0 && data.outputs)
          for(int c=0;c<data.outputs[0].numChannels;++c) {
            float y=data.outputs[0].numChannels==1?(left+right)*.5f:c==0?left:right;
            if(data.symbolicSampleSize==kSample32) { if(data.outputs[0].channelBuffers32[c])data.outputs[0].channelBuffers32[c][i]=y; }
            else if(data.outputs[0].channelBuffers64[c])data.outputs[0].channelBuffers64[c][i]=y;
          }
      }
    }
#else
