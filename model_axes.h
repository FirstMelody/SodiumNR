#pragma once
#include <DirectXPackedVector.h>
#include <array>
#include <vector>
#include <span>
#include <atomic>
#include <stdexcept>
#include <algorithm>

// Layout for the local 310.9.16 FP16 WEIGHTS_HT only. All offsets below
// are relative to named tensor payloads, never to executable image addresses.
namespace axes {
using namespace DirectX::PackedVector;
inline constexpr const char* names[]={
 "StyleSensitivity","ToneSensitivity","StructureSensitivity","SkinSensitivity","MaskSensitivity",
 "EncoderShallowQGain","EncoderDeepQGain","GlobalAttentionQGain","DecoderBroadQGain",
 "DecoderMediumQGain","DecoderEntryQGain","DecoderFineQGain","Skip512Gain","Skip256Gain",
 "Skip128Gain","Skip64Gain","FullLowGain","FullSourceGain","HistoryHeadGain",
 "VitFfnResidualGain","VitAttentionResidualGain","MidAttentionGain","LateAttentionGain",
 "DecoderSkipGain","RgbHeadGain","StyleOffset","ToneOffset","StructureOffset",
 "ChromaDirection","LumaDirection","NoiseDirection"};
constexpr unsigned count=std::size(names);
using Values=std::array<float,count>;
inline Values stock(){
  Values c{};
  std::fill_n(c.begin(),25,1.f);
  return c;
}
using Directions=std::array<std::array<float,3>,32>;
struct Edit {size_t offset;unsigned size,original,value;};
using Bytes=std::span<const unsigned char>;
template<class T> T read(Bytes data,size_t off){
  if(off>data.size() || sizeof(T)>data.size()-off)throw std::runtime_error("model bounds");
  T v;memcpy(&v,data.data()+off,sizeof v);return v;
}
inline std::vector<Edit> plan(Bytes data,const Values& c,const Directions* dirs){
  std::vector<Edit> edits;
  if(c==stock())return edits;
  for(unsigned i=0;i<count;i++)
    if(!(c[i]>=(i<25?0.f:-2.f) && c[i]<=2.f))throw std::runtime_error("axis range");
  if(data.size()!=147695410 || read<uint64_t>(data,0)!=data.size())throw std::runtime_error("size");
  std::map<std::string,Bytes> layers;
  for(size_t p=8;p<data.size();){
    auto n=read<uint64_t>(data,p);p+=8;
    if(!n||n>256||n>data.size()-p)throw std::runtime_error("key");
    std::string key((const char*)data.data()+p,n);p+=n;
    auto len=read<uint64_t>(data,p);p+=8;
    if(len<40||len>data.size()-p||read<uint64_t>(data,p)!=len||
       read<uint64_t>(data,p+8)!=len-40||read<unsigned>(data,p+16)!=1||
       !layers.emplace(key,data.subspan(p+20,len-40)).second)throw std::runtime_error("layer");
    p+=len;
  }
  if(layers.size()!=153)throw std::runtime_error("layout");
  auto layer=[&](int b,int l=0){
    return layers.at("block"+std::to_string(b)+".layer"+std::to_string(l)+".layer");
  };
  auto half=[](Bytes r,size_t x){return XMConvertHalfToFloat(read<HALF>(r,x));};
  auto put=[&](Bytes r,size_t x,float value,bool fp32=false){
    if(!std::isfinite(value)||std::abs(value)>65504)throw std::runtime_error("overflow");
    unsigned old=fp32?read<unsigned>(r,x):read<HALF>(r,x);
    unsigned next=XMConvertFloatToHalf(value);
    if(fp32)memcpy(&next,&value,4);
    if(next!=old)edits.push_back({size_t(r.data()-data.data())+x,fp32?4u:2u,old,next});
  };
  auto gain=[&](unsigned i,Bytes r,size_t x,int n=1){
    if(c[i]!=1)for(int j=0;j<n;j++,x+=2)put(r,x,half(r,x)*c[i]);
  };
  auto q=[&](unsigned i,int first,int last,int l,size_t x,int n){
    if(c[i]!=1)for(int b=first;b<=last;b++){
      auto r=layer(b,l);
      for(int j=0;j<n;j++)put(r,x+j*4,read<float>(r,x+j*4)*c[i],true);
    }
  };
  auto input=layer(0),output=layer(70);
  for(int j=0;j<32;j++){
    size_t x=8226+(j%8)*64+(j/8%2)*8+(j/16)*512;
    constexpr unsigned lanes[]={2,4,18,20,34};
    for(int i=0;i<5;i++)gain(i,input,x+lanes[i]);
    double offset=c[25]*half(input,x+2)/128.0+c[26]*half(input,x+4)+c[27]*half(input,x+18);
    for(int k=0;k<3;k++)if(c[28+k]!=0){
      if(!dirs)throw std::runtime_error("missing direction data");
      offset+=c[28+k]*(*dirs)[j][k];
    }
    if(offset!=0)put(input,x,float(half(input,x)+offset));
    size_t y=20784+(j/16)*512+(j/8%2)*4+(j/2%4)*16+(j%2)*2;
    gain(18,output,y+192);
    for(int k=0;k<3;k++)gain(24,output,y+k*64);
  }
  q(5,0,0,0,20576,1);q(5,1,4,0,19552,1);q(5,5,8,0,57504,2);q(5,9,14,0,180512,4);
  q(6,15,22,0,623136,8);q(6,23,30,2,917504,16);
  q(7,31,38,2,0,32);q(8,40,47,2,917504,16);
  q(9,48,48,0,754688,8);q(9,49,55,0,623136,8);q(10,56,56,0,213504,4);
  q(11,62,62,0,65792,2);q(11,63,65,0,57504,2);
  gain(12,layer(39),524288,512);gain(13,layer(48),492032,256);
  gain(14,layer(56),131328,128);gain(15,layer(62),36992,64);
  gain(16,output,8272,32);gain(17,output,8336,32);
  for(int b=31;b<=38;b++){
    gain(19,layer(b,1),4194304,1024);gain(20,layer(b,4),1048576,1024);
  }
  q(21,57,61,0,180512,4);q(22,66,66,0,21664,1);q(22,67,69,0,19552,1);
  gain(23,layer(66),10336,32);
  std::sort(edits.begin(),edits.end(),[](auto& a,auto& b){return a.offset<b.offset;});
  for(size_t i=1;i<edits.size();i++)if(edits[i-1].offset+edits[i-1].size>edits[i].offset)
    throw std::runtime_error("overlapping tensors");
  return edits;
}
}
