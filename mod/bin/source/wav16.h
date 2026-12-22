#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
struct Wav16{int channels=0;int sampleRate=0;std::vector<std::vector<float>> ch;
 size_t length() const {return ch.empty()?0:ch[0].size();}
 bool read(const char* path){
  FILE* f=fopen(path,"rb"); if(!f) return false;
  auto rd=[&](void* p,size_t n){return fread(p,1,n,f)==n;};
  char riff[4],wave[4]; uint32_t riffSize=0;
  if(!rd(riff,4)||!rd(&riffSize,4)||!rd(wave,4)||memcmp(riff,"RIFF",4)||memcmp(wave,"WAVE",4)){fclose(f);return false;}
  int fmt=0,bits=0; std::vector<uint8_t> data;
  while(true){char id[4];uint32_t sz=0; if(!rd(id,4)||!rd(&sz,4)) break;
   if(!memcmp(id,"fmt ",4)){std::vector<uint8_t> b(sz); if(!rd(b.data(),sz)){fclose(f);return false;}
    fmt=b[0]|b[1]<<8; channels=b[2]|b[3]<<8; sampleRate=b[4]|b[5]<<8|b[6]<<16|(uint32_t)b[7]<<24; bits=b[14]|b[15]<<8;
    if(sz%2) fseek(f,1,SEEK_CUR);
   } else if(!memcmp(id,"data",4)){data.resize(sz); if(!rd(data.data(),sz)){fclose(f);return false;} if(sz%2) fseek(f,1,SEEK_CUR);
   } else {fseek(f,sz+(sz%2),SEEK_CUR);} }
  fclose(f);
  if(channels<=0||sampleRate<=0||data.empty()) return false;
  size_t frames=0;
  if(fmt==1&&bits==16){frames=data.size()/(2*channels); ch.assign(channels,std::vector<float>(frames));
   for(size_t i=0;i<frames;i++) for(int c=0;c<channels;c++){int16_t v=(int16_t)(data[(i*channels+c)*2]|data[(i*channels+c)*2+1]<<8); ch[c][i]=v/32768.0f;}
  } else if(fmt==3&&bits==32){frames=data.size()/(4*channels); ch.assign(channels,std::vector<float>(frames));
   for(size_t i=0;i<frames;i++) for(int c=0;c<channels;c++){float v; memcpy(&v,&data[(i*channels+c)*4],4); ch[c][i]=v;}
  } else return false;
  return true;}
 bool write(const char* path) const {
  FILE* f=fopen(path,"wb"); if(!f) return false;
  uint32_t frames=(uint32_t)length(); uint32_t dataSize=frames*channels*2;
  auto wr=[&](const void* p,size_t n){return fwrite(p,1,n,f)==n;};
  auto u32=[&](uint32_t v){return wr(&v,4);}; auto u16=[&](uint16_t v){return wr(&v,2);};
  bool ok=wr("RIFF",4)&&u32(36+dataSize)&&wr("WAVE",4)&&wr("fmt ",4)&&u32(16)&&u16(1)&&u16(channels)&&u32(sampleRate)&&u32(sampleRate*channels*2)&&u16(channels*2)&&u16(16)&&wr("data",4)&&u32(dataSize);
  for(uint32_t i=0;ok&&i<frames;i++) for(int c=0;c<channels;c++){float v=ch[c][i]; if(v>1)v=1; if(v<-1)v=-1; int16_t s=(int16_t)(v*32767.0f); ok=wr(&s,2);}
  return fclose(f)==0&&ok;}
};
