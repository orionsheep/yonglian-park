#pragma once
#include "Radiance.hpp"
namespace yl {
struct Sensor {
 Kernel temporal,readout,meter;
 Texture films[2],gear;
 Buffer state;
 void init(MetalCore& gpu,id<MTLLibrary> lib){
  temporal=gpu.kernel(lib,@"accumulate");readout=gpu.kernel(lib,@"sensor");meter=gpu.kernel(lib,@"meter");
  require(meter.threadExecutionWidth==32,"Need hardware with 32-wide wavefronts");
  state=gpu.alloc(sizeof(F4));
  ((F4*)state.contents)[0]=F4{.104f,0.f,0.f,.104f};
 }
 void resize(MetalCore& gpu,U w,U h,U quality){
  if(w*h<=3000000u&&quality>=Fine){w*=2;h*=2;}
  films[0]=surface(gpu,w,h,MTLPixelFormatRGBA16Float,@"Accumulation A");
  films[1]=surface(gpu,w,h,MTLPixelFormatRGBA16Float,@"Accumulation B");
 }
 void integrate(Cmd b,const Frame& f,Samples& t,const Rig& rig,Buffer bends,Buffer items){
  U i=f.tick.x&1u;
  auto e=[b computeCommandEncoder];e.label=@"Reproject and expose";
  [e setBytes:&f length:sizeof f atIndex:6];
  [e setBytes:&rig length:sizeof(rig) atIndex:7];
  [e setBuffer:t.hits offset:0 atIndex:0];[e setBuffer:bends offset:0 atIndex:1];[e setBuffer:items offset:0 atIndex:2];
  [e setTexture:t.raw atIndex:0];[e setTexture:t.depth[i] atIndex:1];[e setTexture:films[1-i] atIndex:2];
  [e setTexture:t.depth[1-i] atIndex:3];[e setTexture:films[i] atIndex:4];
  dispatch(e,temporal,films[i].width,films[i].height);[e endEncoding];
  expose(b,f,t);
 }
 void expose(Cmd b,const Frame& f,Samples& t){
  U i=f.tick.x&1u;
  auto e=[b computeCommandEncoder];e.label=@"Exposure";
  [e setBytes:&f length:sizeof f atIndex:6];[e setBuffer:state offset:0 atIndex:7];
  [e setTexture:films[i] atIndex:0];[e setTexture:gear atIndex:2];[e setTexture:t.depth[i] atIndex:1];dispatch(e,meter,128,1,1,128,1);[e endEncoding];
 }
 void display(Cmd b,const Frame& f,Radiance&r,Texture target){
  auto e=[b computeCommandEncoder];e.label=@"AgX / sRGB";
  [e setBytes:&f length:sizeof f atIndex:6];[e setBuffer:state offset:0 atIndex:7];
  [e setTexture:films[f.tick.x&1u] atIndex:0];[e setTexture:target atIndex:1];[e setTexture:gear atIndex:2];[e setTexture:((f.tick.z&FilmDay)?r.atlas.dayView:r.atlas.tex[Atlas::View]) atIndex:10];
  dispatch(e,readout,f.pixels.x,f.pixels.y);[e endEncoding];
 }
};
inline vector<string> realtimeShaders(){auto a=daytime();a.push_back("wind.metal");a.push_back("sensor.metal");a.push_back("mechanical.metal");return a;}
}
