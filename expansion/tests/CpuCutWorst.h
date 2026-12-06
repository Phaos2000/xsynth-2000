// GPL-2.0-or-later. Shared worst-case patch for the CPU-cut audit and sampler.
#pragma once
inline xs::State worstState(xs::table::Document&doc,int distortion){
 auto s=xs::defaults();
 s[xs::VoiceMode]=1;s[xs::VoicesExtension]=1;s[xs::Unison]=1;s[xs::Detune]=.6;s[xs::Width]=1;
 for(int o=0;o<2;++o){s[xs::oscParam(o,0)]=.5;s[xs::oscParam(o,1)]=(o?8:0)/65535.;s[xs::oscParam(o,3)]=.37;s[xs::oscParam(o,4)]=1;s[xs::oscParam(o,5)]=1;}
 s[xs::XMode]=.5;s[xs::XDepth]=.3;s[xs::MixerMode]=.4;s[7]=.5;
 s[21]=.45;s[22]=.6;s[28]=1;s[xs::VcfRoute]=.5;s[xs::VcfBCutoff]=.5;s[xs::VcfBResonance]=.5;s[xs::VcfBSlope]=1;s[xs::VcfBType]=2./3;
 s[xs::DistMode]=distortion/10.;s[xs::DistDrive]=1;s[xs::DistMix]=1;s[xs::DriveExtension]=.5;
 s[12]=.9;s[18]=.9;s[13]=.3;s[14]=.5;s[19]=.3;s[20]=.5;
 for(int l=0;l<4;++l){s[xs::lfoParam(l,0)]=.55+.1*l;s[xs::lfoParam(l,1)]=.03;s[xs::lfoParam(l,2)]=.2;s[xs::lfoFeature(l,0)]=.2;s[xs::lfoFeature(l,1)]=.3;s[xs::lfoFeature(l,2)]=.7;}
 auto route=[&](int slot,int source,int destination,double amount){
  if(source>10){s[xs::SourceExtensionFirst+slot]=(source-10)/3.;}else s[xs::matrixId(slot)]=source/10.;
  if(destination>=xs::LfoModifierDestinationFirst)doc.matrixTargets[slot]=uint8_t(destination);
  else if(destination==44||destination==45)s[xs::BFilterRouteFirst+slot]=(destination-43)/2.;
  else if(slot<6)s[xs::ExpandedDestinationFirst+slot]=(destination+1)/41.;
  else s[xs::matrixId(slot,1)]=destination/41.;
  s[xs::matrixId(slot,2)]=amount;
 };
 route(0,1,0,.55);route(1,3,8,.8);route(2,11,4,.8);route(3,12,9,.7);route(4,4,10,.7);route(5,13,6,.7);
 route(6,2,44,.75);route(7,1,41,.7);route(8,9,7,.7);route(9,11,48,.8);route(10,5,51,.7);route(11,12,26,.7);
 return s;
}
