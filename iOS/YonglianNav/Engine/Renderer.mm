#define yl rtc
#include "../../Flagship/Core/FlagshipCore.hpp"
#undef yl
#include <atomic>
#import "Renderer.h"
#import <mach/mach.h>
#import <ImageIO/ImageIO.h>
#include <algorithm>

using namespace yl;
static constexpr int Frames = 3;
static constexpr int ShadowSize = 2048;

static simd_float4x4 rows(simd_float4 a, simd_float4 b, simd_float4 c, simd_float4 d) { return simd_transpose(simd_matrix(a, b, c, d)); }

@implementation ParkRenderer {
 MTKView* _view;
 id<MTLDevice> _dev; id<MTLCommandQueue> _queue;
 Park* _park; Camera* _cam; NavLink* _link;
 std::vector<Mark>* _marks; LabelAtlas* _atlas;
 id<MTLRenderPipelineState> _overlay;
 id<MTLBuffer> _overlayBuf[Frames];
 std::unique_ptr<fl::Core> _core;
 std::atomic<bool> _active;
 std::atomic<double> _gpuTime;
 dispatch_semaphore_t _inflight; int _frame;
 Overlay _overlayGeo;
 double _last, _fpsBase; int _fpsCount;
 RenderStats _stats;
 double _shaderCompileMs;
 id<MTLRenderPipelineState> _tungugu, _tunguguGhost;
 id<MTLBuffer> _tgMesh, _tgInst[Frames]; id<MTLTexture> _faces;
 struct TgLevel { uint32_t v0, vn, i0, in; } _tgLevels[5]; bool _tgOK;
 struct Batch { uint32_t first, count; uint32_t seg0, segn; bool cut; };
}

- (instancetype)initWithView:(MTKView*)view park:(Park*)park camera:(Camera*)camera link:(NavLink*)link {
 if (!(self = [super init])) return nil;
 _view = view; _dev = view.device; _park = park; _cam = camera; _link = link; _labelsOn = YES;

 _overlayGeo.ribbon=true;view.framebufferOnly=NO;view.colorPixelFormat=MTLPixelFormatBGRA8Unorm;
 view.preferredFramesPerSecond=30;view.paused=YES;view.delegate=self;
 _inflight=dispatch_semaphore_create(2); _queue=[_dev newCommandQueue];
 _active=UIApplication.sharedApplication.applicationState==UIApplicationStateActive;
 [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(wake:) name:UIApplicationDidBecomeActiveNotification object:nil];
 [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(sleep:) name:UIApplicationWillResignActiveNotification object:nil];
 UILabel* msg=[[UILabel alloc]initWithFrame:view.bounds];msg.numberOfLines=0;msg.textAlignment=NSTextAlignmentCenter;msg.textColor=UIColor.whiteColor;msg.backgroundColor=[UIColor colorWithRed:.06 green:.16 blue:.16 alpha:1]; msg.text=@"永联农耕园 · Ultra";[view addSubview:msg];
 dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{@autoreleasepool{
  try{
   self->_core=std::make_unique<fl::Core>(self->_dev);
   self->_core->progress=[msg](const char* c){NSString* text=@(c);NSLog(@"%@",text);dispatch_async(dispatch_get_main_queue(),^{msg.text=[@"永联农耕园 · Ultra\n" stringByAppendingString:text];});};
   self->_core->foreground=[self]{while(!self->_active) [NSThread sleepForTimeInterval:.1];};
   self->_core->foreground();
   NSString* r=NSBundle.mainBundle.resourcePath;
   NSString* root=[r stringByAppendingPathComponent:@"park"];
   if(![NSFileManager.defaultManager fileExistsAtPath:[root stringByAppendingPathComponent:@"models.json"]])root=[NSSearchPathForDirectoriesInDomains(NSDocumentDirectory,NSUserDomainMask,YES).firstObject stringByAppendingPathComponent:@"park"];
   self->_core->open(root.UTF8String,[r stringByAppendingPathComponent:@"shaders"].UTF8String);
   dispatch_async(dispatch_get_main_queue(),^{[self buildPipelines];if(!self->_overlay){msg.text=@"导览层编译失败";return;} [msg removeFromSuperview];view.paused=NO;});
  }catch(const std::exception& ex){NSString* t=@(ex.what());NSLog(@"加载失败 %@",t);dispatch_async(dispatch_get_main_queue(),^{msg.text=t;});}
 }});
 return self;
}
-(void)wake:(NSNotification*)n{_active=true;}
-(void)sleep:(NSNotification*)n{_active=false;}
- (void)setMarks:(std::vector<Mark>*)marks atlas:(LabelAtlas*)atlas { _marks = marks; _atlas = atlas; }
// PNG → sRGB 纹理（预乘 alpha，带 mip）；多张同尺寸的图做成纹理数组
static id<MTLTexture> loadPNGs(id<MTLDevice> dev, id<MTLCommandQueue> q, NSArray<NSString*>* paths, NSString* label) {
 std::vector<CGImageRef> ims;
 for (NSString* p in paths) {
  CGImageSourceRef src = CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:p], nullptr);
  if (!src) return nil;
  CGImageRef im = CGImageSourceCreateImageAtIndex(src, 0, nullptr); CFRelease(src);
  if (!im) return nil;
  ims.push_back(im);
 }
 size_t W = CGImageGetWidth(ims[0]), H = CGImageGetHeight(ims[0]);
 MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm_sRGB width:W height:H mipmapped:YES];
 if (ims.size() > 1) { d.textureType = MTLTextureType2DArray; d.arrayLength = ims.size(); }
 d.usage = MTLTextureUsageShaderRead; d.storageMode = MTLStorageModeShared;
 id<MTLTexture> t = [dev newTextureWithDescriptor:d]; t.label = label;
 std::vector<uint8_t> px(W * H * 4);
 CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
 for (size_t k = 0; k < ims.size(); k++) {
  std::fill(px.begin(), px.end(), 0);
  CGContextRef c = CGBitmapContextCreate(px.data(), W, H, 8, W * 4, cs, kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
  CGContextDrawImage(c, CGRectMake(0, 0, W, H), ims[k]); CGContextRelease(c); CGImageRelease(ims[k]);
  [t replaceRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0 slice:k withBytes:px.data() bytesPerRow:W * 4 bytesPerImage:W * H * 4];
 }
 CGColorSpaceRelease(cs);
 id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
 [b generateMipmapsForTexture:t]; [b endEncoding]; [cb commit];
 return t;
}
- (void)loadCrowd:(NSString*)dir {
 NSDictionary* j = [NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"tungugu.json"]] ?: NSData.data options:0 error:nil];
 NSData* bin = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"tungugu.bin"]];
 NSArray* L = j[@"levels"];
 if (bin && L.count == 5) {
  _tgMesh = [_dev newBufferWithBytes:bin.bytes length:bin.length options:MTLResourceStorageModeShared]; _tgMesh.label = @"豚鼓鼓网格";
  uint32_t ioff = [j[@"indexOffset"] unsignedIntValue];
  for (int k = 0; k < 5; k++) _tgLevels[k] = {[L[k][@"vertex"] unsignedIntValue], [L[k][@"vertices"] unsignedIntValue], ioff / 2 + [L[k][@"index"] unsignedIntValue], [L[k][@"indices"] unsignedIntValue]};
  NSMutableArray* fp = [NSMutableArray array]; for (int k = 0; k < 5; k++) [fp addObject:[dir stringByAppendingFormat:@"/face_%d.png", k]];
  _faces = loadPNGs(_dev, _queue, fp, @"豚鼓鼓脸");
  for (int i = 0; i < Frames; i++) _tgInst[i] = [_dev newBufferWithLength:sizeof(PufferInst) * 64 options:MTLResourceStorageModeShared | MTLResourceCPUCacheModeWriteCombined];
  _tgOK = _faces && _tungugu && _tunguguGhost;
 }
 NSDictionary* sj = [NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"sprites.json"]] ?: NSData.data options:0 error:nil];
 if (_atlas && sj) {
  _atlas->sheet = loadPNGs(_dev, _queue, @[[dir stringByAppendingPathComponent:@"sprites.png"]], @"豚鼓鼓精灵表");
  _atlas->yaws = [sj[@"yaws"] intValue]; _atlas->cell = [sj[@"cell"] intValue];
  NSArray* P = sj[@"pitches"]; _atlas->pitches = int(P.count);
  for (int k = 0; k < 2 && k < int(P.count); k++) _atlas->pitchDeg[k] = [P[k] floatValue];
  for (int k = 0; k < 5 && k < int(L.count); k++) _atlas->spriteRatio[k] = [L[k][@"spriteRatio"] floatValue] ?: 1;
 }
 NSLog(@"豚鼓鼓：3D %@，精灵表 %@", _tgOK ? @"就绪" : @"缺失", _atlas && _atlas->sheet ? @"就绪" : @"缺失");
}
- (std::vector<Placed>)placed { return _overlayGeo.placed; }
- (RenderStats)stats { return _stats; }
-(void)setRenderScale:(float)s{}
- (void)buildPipelines {
 // 着色器：有预编译的 default.metallib 就用；没有（本机未装 Metal Toolchain）就在启动时从打包的源码编译（约 0.1–0.3 秒）
 id<MTLLibrary> lib = [_dev newDefaultLibrary];
 if (!lib || ![lib newFunctionWithName:@"displayFS"]) {
  NSBundle* B = NSBundle.mainBundle;
  NSString* src = [NSString stringWithContentsOfFile:[B pathForResource:@"Shaders" ofType:@"metal"] encoding:NSUTF8StringEncoding error:nil];
  NSString* hdr = [NSString stringWithContentsOfFile:[B pathForResource:@"ShaderTypes" ofType:@"h"] encoding:NSUTF8StringEncoding error:nil];
  src = [src stringByReplacingOccurrencesOfString:@"#include \"ShaderTypes.h\"" withString:hdr ?: @""];
  MTLCompileOptions* o = [MTLCompileOptions new];
  if (@available(iOS 18.0, *)) o.mathMode = MTLMathModeFast; else o.fastMathEnabled = YES;
  NSError* e = nil; double t0 = CACurrentMediaTime();
  lib = [_dev newLibraryWithSource:src options:o error:&e];
  NSLog(@"着色器运行时编译 %.0f ms%@", (CACurrentMediaTime() - t0) * 1000, lib ? @"" : [@"，失败：" stringByAppendingString:e.description]);
  _shaderCompileMs = (CACurrentMediaTime() - t0) * 1000;
 }

 MTLRenderPipelineDescriptor* p=[MTLRenderPipelineDescriptor new];
 p.vertexFunction=[lib newFunctionWithName:@"overlayVS"];p.fragmentFunction=[lib newFunctionWithName:@"overlayFS"];
 auto c=p.colorAttachments[0];c.pixelFormat=MTLPixelFormatBGRA8Unorm;c.blendingEnabled=YES;c.sourceRGBBlendFactor=c.sourceAlphaBlendFactor=MTLBlendFactorOne;c.destinationRGBBlendFactor=c.destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
 _overlay=[_dev newRenderPipelineStateWithDescriptor:p error:nil];
}
-(void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)s{}
- (void)drawInMTKView:(MTKView*)view {
 if(!_active||!_core||!_overlay)return;
 double now = CACurrentMediaTime();
 float dt = _last ? float(now - _last) : 1.f / 60; _last = now;
 if (!_fpsBase) _fpsBase = now;
 if (++_fpsCount, now - _fpsBase > .5) { _stats.fps = _fpsCount / (now - _fpsBase); _fpsCount = 0; _fpsBase = now; }
 _stats.frameMs = .9 * _stats.frameMs + .1 * dt * 1000;
 if (_beforeFrame) _beforeFrame(now, dt);
 CGSize size = view.drawableSize;
 if (size.width < 8 || size.height < 8) return;
 _cam->aspect = float(size.width / size.height);
 _cam->update(dt);
 dispatch_semaphore_wait(_inflight, DISPATCH_TIME_FOREVER);

 auto drawable=view.currentDrawable;if(!drawable){dispatch_semaphore_signal(_inflight);return;}
 _frame=(_frame+1)%Frames;
 auto L=_cam->lens();float px=size.width/view.bounds.size.width;
 _overlayGeo.meHidden = _cam->firstPerson();
 _overlayGeo.build(L, float(size.width), float(size.height), px, *_link, *_park, _marks ? *_marks : std::vector<Mark>(), _atlas, _labelsOn, now);
 size_t nd = _overlayGeo.depthVerts.size(), nf = _overlayGeo.flatVerts.size();
 size_t need = (nd + nf) * sizeof(OverlayVert);
 if (_overlayBuf[_frame].length < need) _overlayBuf[_frame] = [_dev newBufferWithLength:need * 2 options:MTLResourceStorageModeShared | MTLResourceCPUCacheModeWriteCombined];
 OverlayVert* ov = (OverlayVert*)_overlayBuf[_frame].contents;
 if (nd) memcpy(ov, _overlayGeo.depthVerts.data(), nd * sizeof(OverlayVert));
 if (nf) memcpy(ov + nd, _overlayGeo.flatVerts.data(), nf * sizeof(OverlayVert));

 id<MTLCommandBuffer> cb = _core->gpu.cmd();
 cb.label = @"帧";
 if (_atlas && _atlas->needsMips && _atlas->tex) {
  id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder]; [b generateMipmapsForTexture:_atlas->tex]; [b endEncoding]; _atlas->needsMips = false;
 }

 rtc::ViewState v{}; v.width=2*round(size.width/4);v.height=2*round(size.height/4);v.quality=Fine;v.motion=true;
 v.clock=fmod(now,3600.);v.ride=fmod(now,1024.);v.delta=dt;v.camera=fl::lensFor(_cam->position,_cam->az,_cam->el,_cam->fovy,_cam->aspect);
 if(_link->follow && _cam->follow.active)
  v.guideClearance=4.5f+1.5f*std::clamp(_cam->followLevel,0.f,1.f);
 _core->encode(cb,v,drawable.texture);
 MTLRenderPassDescriptor* rp=[MTLRenderPassDescriptor renderPassDescriptor];rp.colorAttachments[0].texture=drawable.texture;rp.colorAttachments[0].loadAction=MTLLoadActionLoad;rp.colorAttachments[0].storeAction=MTLStoreActionStore;
 auto enc=[cb renderCommandEncoderWithDescriptor:rp];
 if (nd + nf) {
  [enc setRenderPipelineState:_overlay];
  [enc setVertexBuffer:_overlayBuf[_frame] offset:0 atIndex:0];
  simd_float2 vs{float(size.width), float(size.height)};
  [enc setVertexBytes:&vs length:sizeof vs atIndex:1];
  [enc setFragmentTexture:(_atlas ? _atlas->tex : nil) atIndex:0];
  [enc setFragmentTexture:(_atlas ? _atlas->sheet : nil) atIndex:1];
  float one=1.f;
  auto& R=*_core->r;
  [enc setFragmentTexture:R.surfaces.depth[R.frame.tick.x&1] atIndex:2];
  simd_float4 info={vs.x,vs.y,L.K.x,L.K.y};[enc setFragmentBytes:&info length:sizeof info atIndex:1];

  [enc setFragmentBytes:&one length:4 atIndex:0];
  [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:nd+nf];
 }
 [enc endEncoding];[cb presentDrawable:drawable];
 [cb addCompletedHandler:^(id<MTLCommandBuffer> b){self->_gpuTime=(b.GPUEndTime-b.GPUStartTime)*1000;if(b.error)NSLog(@"GPU %@",b.error);dispatch_semaphore_signal(self->_inflight);}];[cb commit];
 _stats.cpuMs=(CACurrentMediaTime()-now)*1000;_stats.gpuMs=_gpuTime;_stats.footprintMB=fl::footprintMB();_stats.tris=_core->r->scene.expanded;_stats.instances=_core->load.instances;
}
@end
