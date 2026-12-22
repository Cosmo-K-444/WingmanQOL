// Usage: warp-rubberband input.wav output.wav timeFactor semitones
#include "rubberband/rubberband/RubberBandStretcher.h"
#include "wav16.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>
int main(int argc,char**argv){
 if(argc!=5){std::cerr<<"usage: warp-rubberband input.wav output.wav timeFactor semitones\n";return 2;}
 Wav16 in; if(!in.read(argv[1])){std::cerr<<"failed to read WAV (16-bit PCM or 32-bit float)\n";return 1;}
 double time=std::atof(argv[3]); double semis=std::atof(argv[4]);
 if(!(time>0)){std::cerr<<"timeFactor must be > 0\n";return 2;}
 size_t outLen=(size_t)std::llround((double)in.length()*time);
 using namespace RubberBand;
 RubberBandStretcher rb((size_t)in.sampleRate,(size_t)in.channels,
   RubberBandStretcher::OptionProcessOffline|RubberBandStretcher::OptionEngineFiner|
   RubberBandStretcher::OptionWindowStandard|RubberBandStretcher::OptionTransientsCrisp|
   RubberBandStretcher::OptionDetectorCompound|RubberBandStretcher::OptionPhaseLaminar|
   RubberBandStretcher::OptionThreadingNever|RubberBandStretcher::OptionSmoothingOff|
   RubberBandStretcher::OptionFormantShifted|RubberBandStretcher::OptionPitchHighConsistency|
   RubberBandStretcher::OptionChannelsApart);
 rb.setTimeRatio(time); rb.setPitchScale(std::pow(2.0,semis/12.0)); rb.setExpectedInputDuration(in.length());
 std::vector<const float*> inPtr(in.channels); std::vector<std::vector<float>> outBuf(in.channels,std::vector<float>(outLen+8192,0));
 for(int c=0;c<in.channels;c++) inPtr[c]=in.ch[c].data();
 rb.study(inPtr.data(),in.length(),true); rb.process(inPtr.data(),in.length(),true);
 size_t got=0; while(got<outLen){int avail=rb.available(); if(avail<=0)break; size_t want=std::min<size_t>((size_t)avail,outLen-got);
  std::vector<float*> p(in.channels); for(int c=0;c<in.channels;c++)p[c]=outBuf[c].data()+got; got+=rb.retrieve(p.data(),want);}
 Wav16 out; out.channels=in.channels; out.sampleRate=in.sampleRate; out.ch.assign(in.channels,std::vector<float>(outLen,0));
 for(int c=0;c<in.channels;c++) for(size_t i=0;i<outLen;i++) out.ch[c][i]=outBuf[c][i];
 if(!out.write(argv[2])){std::cerr<<"failed to write WAV\n";return 1;}
 std::cout<<"rubberband-r3 "<<in.length()<<" -> "<<outLen<<" samples retrieved "<<got<<"\n"; return 0;}
