// 读手机版资产（ios/tools/convert.mm 输出）：park.bin 各段直接 mmap 成 MTLBuffer（零拷贝，文件页不算 App 脏内存），
// 纹理 ASTC 原样上传，分块与植被原型的 LOD 表来自 park.json。
#pragma once
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <simd/simd.h>
#include <vector>
#include <string>
#include <cmath>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include "ShaderTypes.h"

namespace yl {
using F3 = simd_float3; using F2 = simd_float2;
struct DrawSeg { uint32_t vbase, vcount, ibase, icount; };
struct Lod { uint32_t d0 = 0, dn = 0, c0 = 0, cn = 0, tris = 0; };
struct Tile { F3 lo, hi; bool blade; Lod lods[4]; };
struct Proto { F3 lo, hi; std::string role, name; Lod lods[4]; float dist[4]; uint32_t first, count; };

struct Park {
 id<MTLDevice> dev;
 id<MTLBuffer> vertices, indices, materials, instances;
 const DrawSeg* draws = nullptr; size_t drawCount = 0;
 const Inst* inst = nullptr; size_t instCount = 0;
 const __fp16 *hTop = nullptr, *hLow = nullptr;
 int hw = 0, hh = 0; float hx0 = 0, hy0 = 0, hstep = 1;
 std::vector<Tile> tiles;
 std::vector<Proto> protos;
 id<MTLTexture> bank[6] = {};   // 0..2 颜色（sRGB）1K/2K/4K，3..5 细节（xy 法线、粗糙度、高度）1K/2K/4K——和 Mac 引擎 Atlas 一样
 id<MTLTexture> giInner, giOuter, giSoil, cut;   // 引擎烘焙的环境光：两层方向体积（6 个面摞在 z 上）+ 地面
 F4 giInnerO, giInnerP, giInnerS, giOuterO, giOuterP, giOuterS, giSoilO, giSoilP, giSoilS;
 size_t mappedBytes = 0, textureBytes = 0;
 double loadSeconds = 0;

 static void need(bool q, const std::string& s) { if (!q) throw std::runtime_error(s); }
 static F3 v3(NSArray* a) { return F3{[a[0] floatValue], [a[1] floatValue], [a[2] floatValue]}; }
 static Lod lod(NSArray* a) { return {[a[0] unsignedIntValue], [a[1] unsignedIntValue], [a[3] unsignedIntValue], [a[4] unsignedIntValue], [a[2] unsignedIntValue]}; }

 // 一段文件 → 只读映射（MAP_PRIVATE 写时复制）；Metal 缓冲要求页对齐
 id<MTLBuffer> map(int fd, NSArray* sec, const void** cpu = nullptr) {
  size_t off = [sec[0] unsignedLongValue], n = [sec[1] unsignedLongValue];
  size_t page = size_t(getpagesize()), len = std::max(page, (n + page - 1) / page * page);
  need(off % page == 0, "park.bin 段没有页对齐");
  void* p = mmap(nullptr, len, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, off);
  need(p != MAP_FAILED, "mmap 失败");
  mappedBytes += len;
  if (cpu) *cpu = p;
  id<MTLBuffer> b = [dev newBufferWithBytesNoCopy:p length:len options:MTLResourceStorageModeShared | MTLResourceCPUCacheModeWriteCombined
                                     deallocator:^(void* mem, NSUInteger l) { munmap(mem, l); }];
  need(b != nil, "Metal 映射缓冲失败");
  return b;
 }
 NSData* heightData;
 void load(id<MTLDevice> d,NSString* dir){
  dev=d;need(d.supportsRaytracing,"本版本需要硬件光线追踪");
  hw=1760;hh=1800;hx0=-420;hy0=-480;hstep=.5;
  heightData=[NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"heights.bin"]];
  need(heightData.length==hw*hh*4,"高度图不完整"); hTop=(const __fp16*)heightData.bytes;hLow=hTop+hw*hh;
 }
 float sample(const __fp16* h, F2 xy) const {
  int x = int(std::floor((xy.x - hx0) / hstep)), y = int(std::floor((xy.y - hy0) / hstep));
  if (!h || x < 0 || y < 0 || x >= hw || y >= hh) return NAN;
  return float(h[size_t(y) * hw + x]);
 }
 // 最高面（屋顶、墙顶、桥面）；没有就当水面 0.3
 float top(F2 xy) const { float z = sample(hTop, xy); return std::isnan(z) ? .3f : z; }
 // 可站立面：从 prevZ+3 往下找（照 Pilot::groundNear）。两层高度图近似：最高面够得着就用它，否则用最低的朝上面
 float groundNear(F2 xy, float prevZ) const {
  float t = sample(hTop, xy), l = sample(hLow, xy);
  if (std::isnan(t)) return .3f;
  if (prevZ < -.5f) return std::isnan(l) ? t : l;
  if (t <= prevZ + 3.f) return t;
  return std::isnan(l) ? t : l;
 }
 // 02 白色拱桥 / 两段踏步与坡道。按移动版实例中心、桥轴和两侧各 17 级踏面中心插值。
 // 高度图下层是水，不能用它作为直接进入桥面时的落脚点。桥外仍用原勘测。
 static constexpr F2 archCenter{-.297f, 1.756f};
 static float archDeck(F2 xy) {
  F2 d = xy - archCenter;
  float u = fabsf(.99328f*d.x + .11575f*d.y);
  if (u > 6.15f || fabsf(.99328f*d.y - .11575f*d.x) > 1.91f) return NAN;
  constexpr float tread[] = {4.477f,4.433f,4.326f,4.183f,4.016f,3.831f,3.630f,3.420f,3.202f,
                             2.981f,2.759f,2.541f,2.330f,2.131f,1.951f,1.798f,1.688f,1.668f};
  float t = fmaxf(0.f, u/.3375f - .5f);
  if (t >= 17.f) return tread[17];
  int i = int(t);
  return tread[i] + (t-i)*(tread[i+1]-tread[i]);
 }
 float walkHeight(F2 xy, float prevZ, float pavement) const {
  float deck = archDeck(xy);
  if (std::isfinite(deck)) return deck;
  float z = groundNear(xy, prevZ);
  // 桥头有廊架，顶面与已勘测的通道相差一层时，沿通道通行。
  return std::isfinite(pavement) && fabsf(z - pavement) > 1.2f ? pavement : z;
 }
 float groundAt(F2 xy) const { return top(xy); }
 float groundBelow(F2 xy, float spread) const {
  float z = groundNear(xy, -1);
  for (F2 o : {F2{1, 0}, F2{-1, 0}, F2{0, 1}, F2{0, -1}}) z = std::min(z, groundNear(xy + o * spread, -1));
  return z;
 }
 id<MTLBuffer> drawsKeep, heightKeep[2];
};
}
