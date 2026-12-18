#pragma once
#import <MetalKit/MetalKit.h>
#include "Overlay.hpp"

struct RenderStats {
 double cpuMs = 0, gpuMs = 0, fps = 0, frameMs = 0;
 size_t tris = 0, draws = 0, instances = 0, shadowTris = 0, puffers3D = 0, people = 0;
 double footprintMB = 0;
 float scale = 2;
};

@interface ParkRenderer : NSObject <MTKViewDelegate>
@property(nonatomic, copy) void (^beforeFrame)(double now, float dt);
@property(nonatomic, assign) BOOL labelsOn;
@property(nonatomic, readonly) RenderStats stats;
- (instancetype)initWithView:(MTKView*)view park:(yl::Park*)park camera:(yl::Camera*)camera link:(yl::NavLink*)link;
- (void)setMarks:(std::vector<yl::Mark>*)marks atlas:(yl::LabelAtlas*)atlas;
- (std::vector<yl::Placed>)placed;
- (void)setRenderScale:(float)scale;
- (void)loadCrowd:(NSString*)dir;   // 豚鼓鼓 3D 模型、脸部贴图、精灵表（<park>/crowd）
@end
