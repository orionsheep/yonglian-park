#pragma once
#include "MetalCore.hpp"
#include <cmath>
namespace yl {
struct Waves {
 Kernel x,y;
 Texture map;
 Buffer coeff,work;
 void init(MetalCore&gpu,string data,id<MTLLibrary> lib,bool debug=false){
  coeff=gpu.mapped(data+"/wave.f32");
  constexpr size_t bytes=256*256*3*sizeof(F4);
  require(coeff.length==bytes,"wave spectrum missing or incomplete");
  work=gpu.alloc(bytes,true);
  auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:256 height:256 mipmapped:YES];
  desc.textureType=MTLTextureType2DArray;desc.arrayLength=3;desc.usage=MTLTextureUsageShaderWrite|MTLTextureUsageShaderRead;
  desc.storageMode=debug?MTLStorageModeShared:MTLStorageModePrivate;
  map=[gpu.dev newTextureWithDescriptor:desc];map.label=@"Gradient eta and capillary curvature";
  x=gpu.kernel(lib,@"waveX");y=gpu.kernel(lib,@"waveY");
 }
 void prepare(Cmd b,float t){
  auto e=[b computeCommandEncoder];e.label=@"Lake · inverse Fourier";
  float time=fmodf(t,180.f);
  [e setBuffer:coeff offset:0 atIndex:0];[e setBuffer:work offset:0 atIndex:1];
  [e setBytes:&time length:4 atIndex:2];
  [e setComputePipelineState:x];
  [e dispatchThreadgroups:MTLSizeMake(256,3,1) threadsPerThreadgroup:MTLSizeMake(128,1,1)];
  [e setComputePipelineState:y];
  [e setBuffer:work offset:0 atIndex:0];[e setTexture:map atIndex:0];
  [e dispatchThreadgroups:MTLSizeMake(256,3,1) threadsPerThreadgroup:MTLSizeMake(128,1,1)];
  [e endEncoding];
  auto gen=[b blitCommandEncoder];[gen generateMipmapsForTexture:map];[gen endEncoding];
 }
};
}

