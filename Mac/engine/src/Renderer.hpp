#pragma once
#include "Sensor.hpp"
#include "MechanicalAA.hpp"
namespace yl {
struct ViewState {
 Lens camera{};
 U width=1920,height=1080,quality=Fine;
 bool locked=false,cut=false,motion=true,inCabin=false;
 #if defined(YL_WINTER)
 bool film=true;
 #else
 bool film=false;
 #endif
 float ev=0,trim=0,clock=0,delta=1.f/60.f,ride=0;
};
struct Renderer {
 MetalCore&gpu;
 SceneGPU scene;
 Radiance light;
 Sensor sensor;
 Wind wind;
 MechanicalAA aa;
 Samples surfaces;
 id<MTLLibrary> lib;
 Frame frame{};
 bool reset=true,animated=false;
 float lastRide=-1.f;
 bool banked=false;
 Renderer(MetalCore&g,const string&data):gpu(g),scene(g,data),light(scene){}
 void start(const string&src){
  @autoreleasepool{
   lib=gpu.compile(src,realtimeShaders());
   light.init(lib);sensor.init(gpu,lib);scene.build();wind.init(scene,lib,true);aa.init(scene,lib);
  }
 }
 void prepare(const ViewState& v,bool tests=false){
  if(v.width!=surfaces.width||v.height!=surfaces.height){
   surfaces.init(gpu,v.width,v.height,tests);reset=true;
  }
  if(reset||v.quality!=frame.tick.y)sensor.resize(gpu,v.width,v.height,v.quality);
  if(v.cut||v.quality!=frame.tick.y||reset||v.film!=bool(frame.tick.z&FilmDay)){
   frame=newFrame(v.camera,v.width,v.height,v.quality);
   reset=false;
  }else {
   const auto&prev=frame.lens;
   float change=simd_length(prev.front.xyz-v.camera.front.xyz)+simd_length(prev.down.xyz-v.camera.down.xyz);
   change+=simd_length(prev.eye.xyz-v.camera.eye.xyz)*.024f+simd_length(prev.intrinsics-v.camera.intrinsics);
   float px=change/frame.optical.z;
   frame.clock.z=px;
   frame.tick.x++;
   frame.tick.w=(px<.0004f)?std::min(frame.tick.w+1,1024u):0;
   frame.phase.zw=frame.phase.xy;
   frame.previous=frame.lens;
   setupLens(frame,v.camera);
  }
  bool stillTime=frame.tick.w>0&&v.clock==frame.clock.x&&v.ride==lastRide&&v.motion==animated;
  frame.geom.z=stillTime?frame.geom.z+1.f:0.f;
  banked=frame.geom.z>=(v.quality==Maximum?192.f:96.f)&&v.locked==bool(frame.tick.z&FixedOptics);
  if(banked){
   --frame.tick.x;
   frame.optical.x=.104f+v.ev;frame.optical.y=v.trim;
   return;
  }
  frame.geom.w=v.inCabin?1.f:0.f;
  frame.phase.xy=jitter(frame.tick.x);
  frame.tick.z=qualityFeatures(v.quality)|SplitGear;
  if(v.locked)frame.tick.z|=FixedOptics;
  if(v.film)frame.tick.z|=FilmDay;
  if(!v.motion)frame.tick.z&=~U(Motion);
  frame.clock.x=v.clock;frame.clock.y=v.delta;frame.clock.w=(v.ride!=lastRide&&lastRide>=0.f)?1.f:0.f;
  frame.optical.x=.104f+v.ev;frame.optical.y=v.trim;
 }
 void geometry(Cmd b,const ViewState&v){
  if(v.motion||animated||lastRide!=v.ride){
   wind.prepare(scene,b,v.clock,v.ride,v.motion?1.f:0.f);animated=v.motion;lastRide=v.ride;
  }
 }
 void draw(Cmd b,const ViewState&v,Texture output){
  if(!banked){
   geometry(b,v);
   aa.raster(scene,b,frame,wind.rig);
   light.run(b,frame,surfaces);
   aa.resolve(light,b,frame,surfaces,wind.rig);
   sensor.gear=aa.history[frame.tick.x&1u];
   sensor.integrate(b,frame,surfaces,wind.rig,wind.bends,scene.itemBuffer);
  }else sensor.expose(b,frame,surfaces);
  sensor.display(b,frame,light,output);
 }
};
}
