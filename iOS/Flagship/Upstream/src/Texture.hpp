#pragma once
#include "MetalCore.hpp"
namespace yl{
inline Texture fromRaw(MetalCore&g,const string&path,MTLPixelFormat format,unsigned bpp,unsigned x,unsigned y,unsigned z=1,MTLTextureType type=MTLTextureType2D){
 NSData *src=contents(path);
 size_t row=bpp*x;
 require(src.length==row*y*z,path+": unexpected texture data length");
 auto t=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:x height:y mipmapped:NO];
 t.textureType=type;
 if(type==MTLTextureType3D)t.depth=z;else if(type==MTLTextureType2DArray)t.arrayLength=z;
 t.storageMode=MTLStorageModeShared;t.usage=MTLTextureUsageShaderRead;
 Texture tex=[g.dev newTextureWithDescriptor:t];
 require(tex!=nil,"No texture memory "+path);tex.label=ns(path).lastPathComponent;
 if(type==MTLTextureType3D)[tex replaceRegion:MTLRegionMake3D(0,0,0,x,y,z) mipmapLevel:0 slice:0 withBytes:src.bytes bytesPerRow:row bytesPerImage:row*y];
 else for(unsigned i=0;i<z;i++)[tex replaceRegion:MTLRegionMake2D(0,0,x,y) mipmapLevel:0 slice:i withBytes:(const char*)src.bytes+i*row*y bytesPerRow:row bytesPerImage:0];
 return tex;
}
inline Texture dayTexture(MetalCore&g,string root){return fromRaw(g,root+"/daylight.rgba16",MTLPixelFormatRGBA16Float,8,512,256);}
inline Texture agxTexture(MetalCore&g,string root){return fromRaw(g,root+"/display.rgba16",MTLPixelFormatRGBA16Float,8,96,96,96,MTLTextureType3D);}
}
