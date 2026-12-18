#pragma once
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>
#import <QuartzCore/QuartzCore.h>
#include "Renderer.hpp"
namespace yl{
// The only source for a game screenshot is the drawable immediately prior to present.
// The CPU never alters a pixel. The window and PNG both use sRGB.
struct Capture {
 U w=0,h=0,pitch=0;
 Buffer readback;
 string path;
 void encode(MetalCore&gpu,Cmd b,Texture t,const string&dst){
  path=dst;w=U(t.width);h=U(t.height);pitch=(w*4+255)&~255;
  require(t.pixelFormat==MTLPixelFormatBGRA8Unorm,"Need BGRA8 drawable");
  readback=gpu.alloc(size_t(pitch)*h);
  auto e=[b blitCommandEncoder];e.label=@"Save live drawable";
  [e copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
     sourceSize:MTLSizeMake(w,h,1) toBuffer:readback destinationOffset:0
     destinationBytesPerRow:pitch destinationBytesPerImage:size_t(pitch)*h];
  [e endEncoding];
 }
 void save()const{
  CGColorSpaceRef space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  auto mem=CGDataProviderCreateWithData(nullptr,readback.contents,size_t(pitch)*h,nullptr);
  CGImageRef pic=CGImageCreate(w,h,8,32,pitch,space,
   CGBitmapInfo(kCGBitmapByteOrder32Little)|CGBitmapInfo(kCGImageAlphaNoneSkipFirst),mem,nullptr,false,kCGRenderingIntentDefault);
  CGDataProviderRelease(mem);CGColorSpaceRelease(space);
  require(pic!=nullptr,"Cannot initialise sRGB image");
  NSURL *url=[NSURL fileURLWithPath:ns(path)];
  auto dest=CGImageDestinationCreateWithURL((__bridge CFURLRef)url,CFSTR("public.png"),1,nullptr);
  if(!dest){CGImageRelease(pic);throw std::runtime_error("Cannot write to "+path);}
  CGImageDestinationAddImage(dest,pic,nullptr);
  bool ok=CGImageDestinationFinalize(dest);
  CFRelease(dest);CGImageRelease(pic);
  require(ok,"PNG save failed "+path);
 }
};
}

