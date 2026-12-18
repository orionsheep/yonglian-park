#pragma once
#include "TracePSO.hpp"
#include "Atlas.hpp"
#include "Waves.hpp"
#include "Frame.hpp"
namespace yl {
inline vector<string> daytime(){
 return {"common.h","geometry.metal","masked.metal","sky.metal","camera.metal","surface.metal","ambient.metal","brdf.metal","day.metal","weather.metal","secondary.metal","spectrum.metal","lake.metal","air.metal","transport.metal"};
}
inline Texture surface(MetalCore&gpu,unsigned w,unsigned h,MTLPixelFormat pixel,NSString* label,bool shared=false){
 auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:pixel width:w height:h mipmapped:NO];
 d.storageMode=shared?MTLStorageModeShared:MTLStorageModePrivate;
 d.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite;
 Texture tex=[gpu.dev newTextureWithDescriptor:d];require(tex!=nil,"texture creation failed "+str(label));
 tex.label=label;return tex;
}
struct Samples {
 Buffer hits,visibility;
 Texture raw,depth[2],air;
 U width=0,height=0;
 void init(MetalCore&g,U w,U h,bool test=false){
  width=w;height=h;
  hits=g.alloc(size_t(w)*h*sizeof(HitPack),!test);hits.label=@"Survey intersection";
  visibility=g.alloc(size_t(w)*h*4,!test);visibility.label=@"Solar disc and contact";
  air=surface(g,(w+4)/5,(h+4)/5,MTLPixelFormatR16Float,@"Solar visibility integrated along eye ray");
  raw=surface(g,w,h,MTLPixelFormatRGBA16Float,@"HDR solar and indirect",test);
  for(int i=0;i<2;i++)depth[i]=surface(g,w,h,MTLPixelFormatR32Float,@"Distance",test);
 }
};
struct Radiance {
 SceneGPU&s;
 TracePSO primary,shadow,light,aerial;
 Waves waves;
 Texture routeMap,routeNone;RoutePaint routePaint{};
 Atlas atlas;
 Radiance(SceneGPU&scene):s(scene){}
 void init(id<MTLLibrary> lib){
  double t0=now();
  primary.init(s,lib,@"visibility");shadow.init(s,lib,@"incident");light.init(s,lib,@"integrate");aerial.init(s,lib,@"aerial");
  waves.init(s.gpu,s.dataRoot,lib);atlas.init(s.gpu,s.dataRoot);
  routeNone=surface(s.gpu,1,1,MTLPixelFormatRGBA32Float,@"No route",true);
  fprintf(stderr,"Transport ready %.3fs, compute thread limits %lu/%lu/%lu\n",now()-t0,primary.ps.maxTotalThreadsPerThreadgroup,shadow.ps.maxTotalThreadsPerThreadgroup,light.ps.maxTotalThreadsPerThreadgroup);
 }
 void stage(Cmd command,const Frame& f,Samples& target,int i){
  if(i==0){waves.prepare(command,f.clock.x);return;}
  if(i==3&&(f.tick.z&Aerial)){
   Comp e=[command computeCommandEncoder];e.label=@"Atmosphere";
   aerial.bind(e,s);[e setBytes:&f length:sizeof(f) atIndex:6];[e setBuffer:target.hits offset:0 atIndex:7];
   [e setTexture:target.air atIndex:15];dispatch(e,aerial.ps,(f.pixels.x+4)/5,(f.pixels.y+4)/5);[e endEncoding];
  }
  TracePSO *p=i==1?&primary:i==2?&shadow:&light;
  Comp e=[command computeCommandEncoder];
  e.label=p->ps.label;
  p->bind(e,s);
  [e setBytes:&f length:sizeof(f) atIndex:6];
  [e setBuffer:target.hits offset:0 atIndex:7];
  if(i>1)[e setBuffer:target.visibility offset:0 atIndex:8];
  if(i==3){
   [e setTexture:target.air atIndex:15];atlas.bind(e);[e setTexture:routeMap?routeMap:routeNone atIndex:16];[e setBytes:&routePaint length:sizeof(routePaint) atIndex:9];[e setTexture:waves.map atIndex:12];[e setTexture:target.raw atIndex:13];[e setTexture:target.depth[f.tick.x&1u] atIndex:14];
  }
  dispatch(e,p->ps,f.pixels.x,f.pixels.y);[e endEncoding];
 }
 void run(Cmd command,const Frame& f,Samples& target){
  for(int i=0;i<4;i++)stage(command,f,target,i);
 }
};
}
