// Usage: warp-signalsmith input.wav output.wav timeFactor semitones
#include "signalsmith-stretch/signalsmith-stretch.h"
#include "wav16.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>
int main(int argc,char**argv){
 if(argc!=5){std::cerr<<"usage: warp-signalsmith input.wav output.wav timeFactor semitones\n";return 2;}
 Wav16 in; if(!in.read(argv[1])){std::cerr<<"failed to read WAV (16-bit PCM or 32-bit float)\n";return 1;}
 double time=std::atof(argv[3]); double semis=std::atof(argv[4]);
 if(!(time>0)){std::cerr<<"timeFactor must be > 0\n";return 2;}
 size_t outLen=(size_t)std::llround((double)in.length()*time);
 signalsmith::stretch::SignalsmithStretch<float> st;
 st.presetDefault(in.channels,(float)in.sampleRate);
 st.setTransposeSemitones((float)semis);
 struct Wrap{std::vector<std::vector<float>>* ch; float* operator[](int c){return (*ch)[c].data();}};
 Wav16 out; out.channels=in.channels; out.sampleRate=in.sampleRate; out.ch.assign(in.channels,std::vector<float>(outLen,0));
 Wrap iw{&in.ch}, ow{&out.ch};
 st.exact(iw,(int)in.length(),ow,(int)outLen);
 if(!out.write(argv[2])){std::cerr<<"failed to write WAV\n";return 1;}
 std::cout<<"signalsmith "<<in.length()<<" -> "<<outLen<<" samples\n"; return 0;}
