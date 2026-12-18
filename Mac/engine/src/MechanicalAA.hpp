#pragma once
#include "Wind.hpp"
#include "Radiance.hpp"
#define YL_LAYER 1
namespace yl {
struct MechanicalAA {
 id<MTLRenderPipelineState> tag;
 id<MTLDepthStencilState> zTest;
 TracePSO shade;
 Kernel clearLayer;
 Texture multisample,depth,history[2];
 ExposureGate gate{};
 U width=0,height=0,density=1;
 void init(SceneGPU& s,id<MTLLibrary> lib){
  auto&g=s.gpu;
  require([g.dev supportsTextureSampleCount:4],"This renderer requires 4-sample coverage");
  auto pd=[MTLRenderPipelineDescriptor new];
  pd.rasterSampleCount=4;
  pd.vertexFunction=[lib newFunctionWithName:@"motionVertex"];
  pd.fragmentFunction=[lib newFunctionWithName:@"motionID"];
  pd.colorAttachments[0].pixelFormat=MTLPixelFormatR32Uint;
  pd.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;
  pd.label=@"Steel and cabins · exact sample mask";
  NSError* err=nil;
  tag=[g.dev newRenderPipelineStateWithDescriptor:pd error:&err];if(!tag)die(pd.label,err);
  auto desc=[MTLDepthStencilDescriptor new];desc.depthCompareFunction=MTLCompareFunctionGreater;
  desc.depthWriteEnabled=YES;zTest=[g.dev newDepthStencilStateWithDescriptor:desc];
  clearLayer=g.kernel(lib,@"emptyGear");
  shade.init(s,lib,@"illuminateGear");
  MTLSamplePosition loc[4];
  [g.dev getDefaultSamplePositions:loc count:4];
  for(U j=0;j<4;j++)gate.xy[j]={loc[j].x,loc[j].y,0,0};
  U n=0;
  for(U i=0;i<s.items.size();i++){
   auto& mesh=s.mesh[s.items[i].meta.w];
   if(linkage(mesh)){
    require(n<22&&mesh.nf<(1u<<26)&&!s.usesMasks.at(s.items[i].meta.w),"Mechanical sample table");
    gate.instance[n++]={i,mesh.nf,mesh.baseF,0};
   }
  }
  require(n==22,"Need two machines and 20 cabins");
 }
 void resize(MetalCore&g,U w,U h,U quality){
  U dxy=(w*h<=3000000u&&quality>=Fine)?2u:1u;
  if(w==width&&h==height&&density==dxy)return;
  density=dxy;
  width=w;height=h;
  auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:w*density height:h*density mipmapped:NO];
  d.storageMode=MTLStorageModePrivate;d.textureType=MTLTextureType2DMultisample;d.sampleCount=4;
  d.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;
  multisample=[g.dev newTextureWithDescriptor:d];multisample.label=@"Physical coverage, 4 sites";
  d.pixelFormat=MTLPixelFormatDepth32Float;d.storageMode=MTLStorageModeMemoryless;d.usage=MTLTextureUsageRenderTarget;
  depth=[g.dev newTextureWithDescriptor:d];
  require(multisample&&depth,"No memory for sample geometry");
  depth.label=@"Steel reversed Z";
  for(int i=0;i<2;i++)history[i]=surface(g,w,h,MTLPixelFormatRGBA16Float,@"Suspended parts · premultiplied");
 }
 // Bound the entire swept volume. No dependence on the orientation of a spoke.
 bool region(const Frame& f,const Rig& rig){
  const auto& l=f.lens;
  F2 a={1,1},b={0,0},size={float(width),float(height)};
  for(int i=0;i<2;i++){
   F3 rel=(i?rig.mill.xyz:rig.wheel.xyz)-l.eye.xyz;
   float r=i?2.25f:18.97f;
   float z=simd_dot(l.front.xyz,rel);
   if(z+r<=f.geom.x)continue;
   if(z-r<=.01f){
    F2 view={simd_dot(rel,l.right.xyz),simd_dot(rel,l.down.xyz)};
    if(simd_length(view)>r+std::max(0.f,z+r)*simd_length(F2{.55f,.55f}/l.intrinsics.xy))continue;
    a={};b={1,1};break;
   }
   F2 center={simd_dot(rel,l.right.xyz),simd_dot(rel,l.down.xyz)};
   F2 s={r,r};
   // Camera-space sphere tangent roots for both sensor coordinates.
   F2 u=simd_max(F2{},center*center+(z*z-r*r));
   F2 t=F2{sqrtf(u.x),sqrtf(u.y)}*s;
   F2 p=l.intrinsics.zw+(center*z-t)*l.intrinsics.xy/(z*z-r*r);
   F2 q=l.intrinsics.zw+(center*z+t)*l.intrinsics.xy/(z*z-r*r);
   if(simd_any(p>F2{1,1})||simd_any(q<F2{}))continue;
   a=simd_min(p,a);b=simd_max(q,b);
  }
  if(simd_any(a>=b)){gate.shift={0,0,1,0};return false;}
  a=simd_max(F2{},F2{floorf(a.x*width),floorf(a.y*height)}-3.f);
  b=simd_min(size,F2{ceilf(b.x*width),ceilf(b.y*height)}+3.f);
  float s=std::clamp(floorf(simd_reduce_min((size*float(density))/(b-a))),float(density),f.tick.y==Maximum?4.f:3.f);
  gate.shift={a.x,a.y,s,float(density)};
  return true;
 }
 void raster(SceneGPU&s,Cmd cmd,const Frame& f,const Rig& rig){
  resize(s.gpu,f.pixels.x,f.pixels.y,f.tick.y);
  if(!region(f,rig))return;
  auto pass=[MTLRenderPassDescriptor renderPassDescriptor];
  auto a=pass.colorAttachments[0];a.texture=multisample;a.loadAction=MTLLoadActionClear;
  a.clearColor=MTLClearColorMake(0,0,0,0);a.storeAction=MTLStoreActionStore;
  auto z=pass.depthAttachment;z.texture=depth;z.loadAction=MTLLoadActionClear;z.clearDepth=0;z.storeAction=MTLStoreActionDontCare;
  auto e=[cmd renderCommandEncoderWithDescriptor:pass];
  e.label=@"Per-sample spoke, cabin and mill visibility";[e setRenderPipelineState:tag];[e setDepthStencilState:zTest];
  [e setVertexBuffer:s.vertices offset:0 atIndex:0];
  [e setVertexBuffer:s.itemBuffer offset:0 atIndex:1];
  [e setVertexBytes:&f length:sizeof(f) atIndex:2];
  [e setVertexBytes:&gate length:sizeof(gate) atIndex:3];
  for(U j=0;j<22;j++){
   auto q=gate.instance[j];U marker=(j+1u)<<26u;
   [e setVertexBytes:&q length:sizeof(q) atIndex:4];
   [e setFragmentBytes:&marker length:sizeof(marker) atIndex:0];
   [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:q.y*3 indexType:MTLIndexTypeUInt32 indexBuffer:s.indices indexBufferOffset:q.z*sizeof(Face)];
  }
  [e endEncoding];
 }
 void resolve(Radiance&r,Cmd cmd,const Frame& f,Samples& s,const Rig& rig){
  U k=f.tick.x&1u;
  auto e=[cmd computeCommandEncoder];e.label=@"Multisample visibility and radiance of the ride";
  [e setTexture:history[k] atIndex:16];
  if(gate.shift.w==0){
   dispatch(e,clearLayer,width,height);[e endEncoding];return;
  }
  shade.bind(e,r.s);
  [e setBytes:&f length:sizeof(f) atIndex:6];
  [e setBytes:&gate length:sizeof(gate) atIndex:7];
  [e setBytes:&rig length:sizeof(rig) atIndex:8];
  r.atlas.bind(e);
  [e setTexture:multisample atIndex:12];[e setTexture:history[1-k] atIndex:13];
  [e setTexture:s.depth[k] atIndex:14];[e setTexture:s.air atIndex:15];
  dispatch(e,shade.ps,width,height);[e endEncoding];
 }
};
}
