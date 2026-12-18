#pragma once
// 场景内地标名牌，渲染线程用 Metal 直接画进三维画面：
// 和场景用同一个命令缓冲、同一个相机（ViewState::camera），所以拖动视角时名牌和地面严丝合缝，没有界面层的滞后。
// 名牌图案由主线程（GuideMap.hpp）画成图集交过来；这里只做投影、挑选（优先级 + 防重叠 + 距离）、近大远小和选中涟漪。
#include "Input.hpp"
#include <algorithm>
#include <cmath>
namespace yl {
struct GuideOverlay {
 id<MTLDevice> dev;
 id<MTLRenderPipelineState> pso;
 id<MTLSamplerState> sampler;
 id<MTLTexture> tex, blank, blankDepth, sheetTex;
 std::shared_ptr<const GuideLink::Sheet> sheet; unsigned sheetVer = 0;
 std::vector<float> faceAz;  // 每条豚鼓鼓当前面朝的方位（弧度），慢慢转向镜头  // blank：还没有图集时占位
 unsigned version = ~0u;
 std::shared_ptr<const GuideLink::Atlas> atlas;
 vector<float> ground;  // 每个地标脚下的地面/屋顶高度（向下探测一次）
 unsigned routeVer = ~0u, crowdVer = ~0u;
 vector<F3> routePts; vector<float> routeS;      // 路线按 2 m 重采样后贴地的点、累计长度（米）
 std::shared_ptr<const vector<GuideLink::Crowd>> crowd; vector<float> crowdZ;
 float meZ = -1; simd_float2 meAt{1e9f, 1e9f};
 struct Vert { simd_float2 pos, uv; simd_float4 tint; float kind, pad[3]; };
 static_assert(sizeof(Vert) == 48);  // kind 0 = 图集贴图，>=1 = 涟漪椭圆（小数部分为环宽）
 vector<Vert> verts;

 GuideOverlay(id<MTLDevice> d, MTLPixelFormat format) : dev(d) {
  static const char* src = R"(
#include <metal_stdlib>
using namespace metal;
struct V { float2 pos, uv; float4 tint; float kind, dist, pad1, pad2; };
struct O { float4 p [[position]]; float2 uv; float4 tint; float kind; float dist; };
vertex O overlayVS(uint id [[vertex_id]], const device V* v [[buffer(0)]], constant float2& size [[buffer(1)]]) {
 V a = v[id]; O o;
 o.p = float4(a.pos / size * float2(2, -2) + float2(-1, 1), 0, 1);
 o.uv = a.uv; o.tint = a.tint; o.kind = a.kind; o.dist = a.dist; return o;
}
float hidden(O i, texture2d<float> depth) {                       // 被场景挡住：只留 22% 的「透视」淡影
 if (i.dist <= 0) return 1;
 float d = depth.read(uint2(i.p.xy)).x;
 return i.dist > d + .6 + d * .015 ? (i.kind > 2.5 && i.kind < 3.5 ? .55 : .22) : 1;  // 热区多在树冠下，透出多一些
}
fragment float4 overlayFS(O i [[stage_in]], texture2d<float> t [[texture(0)]], texture2d<float> depth [[texture(1)]], texture2d<float> sheet [[texture(2)]], sampler s [[sampler(0)]]) {
 if (i.kind > 5.5) {                                                // 脚下软影：让小豚鼓鼓「站」在地上
  float a = 1 - smoothstep(.15, 1., length(i.uv));
  return float4(0, 0, 0, 1) * a * a * i.tint.a * hidden(i, depth);
 }
 if (i.kind > 4.5) {                                                // 豚鼓鼓精灵（预乘 alpha）
  float4 c = sheet.sample(s, i.uv);
  float l = dot(c.rgb, float3(.299, .587, .114));
  c.rgb = mix(c.rgb, float3(l), .16) * float3(.94, .92, .87);      // 略降饱和、偏一点暖，跟实景的光色靠拢
  return c * i.tint.a * max(hidden(i, depth), .26);                 // 被屋檐、树冠挡住时只留淡影，不浮在顶上
 }
 if (i.kind < .5) return t.sample(s, i.uv) * i.tint.a * (i.dist > 0 ? max(hidden(i, depth), .45) : 1);  // 图集是预乘 alpha；河豚被挡住时半透明
 i.tint.a *= hidden(i, depth);
 if (i.kind > 1.5 && i.kind < 2.5) {                               // 路线：uv.x 为沿线距离（米），uv.y 横向 -1..1；tint.x 时间、tint.y 已走距离
  float ay = abs(i.uv.y), w = fwidth(ay) + 1e-4;
  bool done = i.uv.x < i.tint.y;
  float3 base = done ? float3(.62, .62, .6) : float3(.96, .42, .08);
  float3 edge = done ? float3(.35, .35, .34) : float3(.55, .16, .02);
  float3 c = mix(base, edge, smoothstep(.72 - w, .72, ay));
  float v = fract((i.uv.x - i.tint.x * 4.0) / 5.0);              // 每 5 m 一个箭头，4 m/s 向前流动
  float chev = abs(v - .5 - ay * .32);
  float arrow = done ? 0 : (1 - smoothstep(.07 - w * 2, .07, chev)) * (1 - smoothstep(.55, .62, ay));
  c = mix(c, float3(1), arrow);
  float a = (1 - smoothstep(1 - w, 1, ay)) * i.tint.w;
  return float4(c * a, a);
 }
 if (i.kind > 2.5 && i.kind < 3.5) {                               // 地面热区：uv.x 0 中心 ~ 1 边缘，柔和渐隐
  float a = i.tint.a * (1 - smoothstep(.15, 1, i.uv.x));
  return float4(i.tint.rgb * a, a);
 }
 if (i.kind > 3.5 && i.kind < 4.5) {                               // 圆点（人、我的位置）：白边
  float r2 = length(i.uv), w = fwidth(r2) + 1e-4;
  float a = (1 - smoothstep(1 - w, 1, r2)) * i.tint.a;
  float3 c = mix(i.tint.rgb, float3(1), smoothstep(.62 - w, .62, r2));
  return float4(c * a, a);
 }
 float r = length(i.uv), w = max(fwidth(r), 1e-4), edge = fract(i.kind);
 float a = smoothstep(1 - edge - w, 1 - edge, r) * (1 - smoothstep(1 - w, 1, r));
 return float4(i.tint.rgb, 1) * i.tint.a * a;
}
)";
  NSError* e = nil;
  id<MTLLibrary> lib = [dev newLibraryWithSource:@(src) options:nil error:&e];
  require(lib != nil, string("地标名牌着色器编译失败：") + (e ? e.localizedDescription.UTF8String : ""));
  MTLRenderPipelineDescriptor* d2 = [MTLRenderPipelineDescriptor new];
  d2.vertexFunction = [lib newFunctionWithName:@"overlayVS"];
  d2.fragmentFunction = [lib newFunctionWithName:@"overlayFS"];
  auto c = d2.colorAttachments[0];
  c.pixelFormat = format; c.blendingEnabled = YES;
  c.sourceRGBBlendFactor = c.sourceAlphaBlendFactor = MTLBlendFactorOne;
  c.destinationRGBBlendFactor = c.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
  pso = [dev newRenderPipelineStateWithDescriptor:d2 error:&e];
  require(pso != nil, "地标名牌管线创建失败");
  MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
  sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear; sd.mipFilter = MTLSamplerMipFilterLinear;
  sampler = [dev newSamplerStateWithDescriptor:sd];
  MTLTextureDescriptor* bd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:1 height:1 mipmapped:NO];
  blank = [dev newTextureWithDescriptor:bd]; uint32_t zero = 0;
  [blank replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&zero bytesPerRow:4];
  MTLTextureDescriptor* dd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Float width:1 height:1 mipmapped:NO];
  blankDepth = [dev newTextureWithDescriptor:dd]; float far = 1e9f;
  [blankDepth replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&far bytesPerRow:4];
 }

 void upload(Cmd b, std::shared_ptr<const GuideLink::Atlas> a) {
  atlas = a; tex = nil;
  if (!a || a->w <= 0 || a->h <= 0) return;
  MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:a->w height:a->h mipmapped:YES];
  td.usage = MTLTextureUsageShaderRead; td.storageMode = MTLStorageModeShared;
  tex = [dev newTextureWithDescriptor:td];
  [tex replaceRegion:MTLRegionMake2D(0, 0, a->w, a->h) mipmapLevel:0 withBytes:a->pixels.data() bytesPerRow:a->w * 4];
  auto blit = [b blitCommandEncoder]; [blit generateMipmapsForTexture:tex]; [blit endEncoding];  // 画面比图集小时缩小也清楚
 }

 void uploadSheet(Cmd b, std::shared_ptr<const GuideLink::Sheet> s) {
  sheet = s; sheetTex = nil;
  if (!s || s->w <= 0) return;
  MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:s->w height:s->h mipmapped:YES];
  td.usage = MTLTextureUsageShaderRead; td.storageMode = MTLStorageModeShared;
  sheetTex = [dev newTextureWithDescriptor:td];
  [sheetTex replaceRegion:MTLRegionMake2D(0, 0, s->w, s->h) mipmapLevel:0 withBytes:s->pixels.data() bytesPerRow:s->w * 4];
  auto blit = [b blitCommandEncoder]; [blit generateMipmapsForTexture:sheetTex]; [blit endEncoding];
 }
 void quad(simd_float2 p0, simd_float2 p1, simd_float2 t0, simd_float2 t1, simd_float4 tint, float kind, float dist = 0) {
  Vert a{p0, t0, tint, kind, {dist}}, bq{{p1.x, p0.y}, {t1.x, t0.y}, tint, kind, {dist}}, c{p1, t1, tint, kind, {dist}}, d{{p0.x, p1.y}, {t0.x, t1.y}, tint, kind, {dist}};
  for (auto v : {a, bq, c, a, c, d}) verts.push_back(v);
 }

 // 世界点投影到画面像素；返回深度（<=0 在身后）
 F3 e{}, f{}, r{}, dn{}; F4 K{}; float W = 1, H = 1;
 float project(F3 q, simd_float2& out) const {
  F3 t = q - e; float z = simd_dot(f, t);
  if (z <= .3f) return -1;
  out = simd_float2{(K.z + K.x * simd_dot(r, t) / z) * W, (K.w + K.y * simd_dot(dn, t) / z) * H};
  return z;
 }
 static constexpr float Meter = 1.f / 1.062f;  // 1 米合多少引擎单位（geo.json D距离校验）

 // 导航路线：先吸附到重建模型里真实的铺装面上，再生成地面距离场交给路径追踪器画进地表
 Texture __strong* paintMap = nullptr; RoutePaint* paint = nullptr;
 bool ribbon = getenv("YL_ROUTE_RIBBON") != nullptr;        // 旧画法（悬浮色带），对比用
 int snapped = 0;
 void prepareRoute(GuideLink& g, Pilot& p) {
  routePts.clear(); routeS.clear(); snapped = 0;
  if (paint) paint->style.z = 0;
  auto R = g.getRoute();
  if (!R || R->size() < 2) { if (paintMap) *paintMap = nil; return; }
  // 1 m 重采样
  vector<simd_float2> q; vector<simd_float2> tan;
  for (size_t i = 0; i + 1 < R->size(); i++) {
   simd_float2 a = (*R)[i], c = (*R)[i + 1];
   float L = simd_length(c - a); if (L < 1e-4f) continue;
   int n = std::max(1, int(std::ceil(L / Meter)));
   for (int k = 0; k < n; k++) { q.push_back(a + (c - a) * (float(k) / n)); tan.push_back((c - a) / L); }
  }
  q.push_back(R->back()); tan.push_back(tan.empty() ? simd_float2{1, 0} : tan.back());
  for (size_t i = 1; i + 1 < q.size(); i++) { simd_float2 t = q[i + 1] - q[i - 1]; float L = simd_length(t); if (L > 1e-4f) tan[i] = t / L; }
  // 2 横向勘测：沿法线 ±7 m 每 0.5 m 往下探一次，找模型里的铺装带，路线移到铺装带中间
  const float halfW = .8f * Meter, step = .5f * Meter; const int K = 14;
  vector<float> off(q.size(), 0), ok(q.size(), 0);
  bool surveyed = g.getSurvey() != nullptr;   // 路网已经来自模型勘测：不再横移（行人和地面线严格重合），只取高度
  for (size_t i = 0; i < q.size() && !surveyed; i++) {
   simd_float2 nrm{-tan[i].y, tan[i].x};
   int cls[2 * K + 1]; float zz;
   for (int k = -K; k <= K; k++) cls[k + K] = p.surfaceBelow(F2{q[i].x + nrm.x * k * step, q[i].y + nrm.y * k * step}, 7.f, zz);
   float bestCost = 1e9f, bestOff = 0;
   for (int k = 0; k <= 2 * K;) {
    if (cls[k] != 1) { k++; continue; }
    int j = k; while (j + 1 <= 2 * K && cls[j + 1] == 1) j++;
    float lo = (k - K) * step - step * .5f, hi = (j - K) * step + step * .5f, w = hi - lo, target;
    if (w < 7 * Meter) target = (lo + hi) * .5f;                               // 窄路：走中间
    else target = std::clamp(0.f, lo + halfW + .4f, hi - halfW - .4f);        // 广场：原位，别贴边
    float cost = fabsf(target);
    if (cost < bestCost) { bestCost = cost; bestOff = target; }
    k = j + 1;
   }
   if (bestCost < 6.5f * Meter) { off[i] = bestOff; ok[i] = 1; snapped++; }
  }
  // 3 平滑横移量：没吸到的点沿用前后吸到的值，再做两遍滑动平均，避免锯齿
  for (size_t i = 0; !surveyed && i < q.size(); i++) if (!ok[i]) {
   long a = long(i), b = long(i);
   while (a >= 0 && !ok[a]) a--; while (b < long(q.size()) && !ok[b]) b++;
   off[i] = a >= 0 && b < long(q.size()) ? (off[a] + off[b]) * .5f : a >= 0 ? off[a] : b < long(q.size()) ? off[b] : 0;
  }
  for (int pass = 0; pass < 3; pass++) {
   vector<float> o2(off.size());
   for (size_t i = 0; i < off.size(); i++) { float sum = 0; int n = 0; for (int d = -3; d <= 3; d++) { long j = long(i) + d; if (j >= 0 && j < long(off.size())) { sum += off[j]; n++; } } o2[i] = sum / n; }
   off.swap(o2);
  }
  off.front() = off.back() = 0;  // 起终点不动
  // 4 高度直接取新位置下的路面
  float z = -1, s = 0;
  for (size_t i = 0; i < q.size(); i++) {
   simd_float2 nrm{-tan[i].y, tan[i].x}, x = q[i] + nrm * off[i];
   float h; int c = p.surfaceBelow(F2{x.x, x.y}, 7.f, h);
   z = (c == 1 || c == 2) ? h : std::min(4.f, p.groundNear(F2{x.x, x.y}, z));
   if (!routePts.empty()) s += simd_length(x - simd_float2{routePts.back().x, routePts.back().y});
   routePts.push_back(F3{x.x, x.y, z}); routeS.push_back(s);
  }
  vector<float> zz(routePts.size());
  for (size_t i = 0; i < routePts.size(); i++) { float m = routePts[i].z; for (int d = -2; d <= 2; d++) { long j = long(i) + d; if (j >= 0 && j < long(routePts.size())) m = std::min(m, routePts[j].z); } zz[i] = m; }
  for (size_t i = 1; i < zz.size(); i++) zz[i] = std::min(zz[i], zz[i - 1] + .25f);
  for (size_t i = zz.size() - 1; i-- > 0;) zz[i] = std::min(zz[i], zz[i + 1] + .25f);
  for (size_t i = 0; i < routePts.size(); i++) routePts[i].z = zz[i] + (ribbon ? .25f : 0);
  int onPaved = 0; for (auto& r : routePts) { float h; onPaved += p.surfaceBelow(F2{r.x, r.y}, 7.f, h) == 1; }
  fprintf(stderr, "导航路线：%zu 点，%.0f%% 落在模型铺装面上%s\n", routePts.size(), 100.f * onPaved / std::max<size_t>(1, routePts.size()), surveyed ? "（路网来自模型勘测）" : "");
  buildPaint(halfW);
 }
 // 地面距离场：每个纹素存 (到中心线的有符号横距, 沿线距离, 中心线高度)，0.25 单位一格
 void buildPaint(float halfW) {
  if (!paintMap || !paint || routePts.size() < 2) return;
  simd_float2 lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};
  for (auto& q : routePts) { lo = simd_min(lo, q.xy); hi = simd_max(hi, q.xy); }
  float pad = halfW + 1.f; lo -= pad; hi += pad;
  float texel = .25f;
  while ((hi.x - lo.x) / texel > 4096 || (hi.y - lo.y) / texel > 4096) texel *= 1.5f;
  int Wd = int(std::ceil((hi.x - lo.x) / texel)), Ht = int(std::ceil((hi.y - lo.y) / texel));
  vector<simd_float4> px(size_t(Wd) * Ht, simd_float4{1e4f, 0, 0, 0});
  float R = halfW + .6f;
  for (size_t i = 0; i + 1 < routePts.size(); i++) {
   simd_float2 a = routePts[i].xy, c = routePts[i + 1].xy, d = c - a; float L2 = simd_dot(d, d); if (L2 < 1e-8f) continue;
   int x0 = std::max(0, int((std::min(a.x, c.x) - R - lo.x) / texel)), x1 = std::min(Wd - 1, int((std::max(a.x, c.x) + R - lo.x) / texel));
   int y0 = std::max(0, int((std::min(a.y, c.y) - R - lo.y) / texel)), y1 = std::min(Ht - 1, int((std::max(a.y, c.y) + R - lo.y) / texel));
   for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
    simd_float2 pnt{lo.x + (x + .5f) * texel, lo.y + (y + .5f) * texel};
    float t = std::clamp(simd_dot(pnt - a, d) / L2, 0.f, 1.f);
    simd_float2 pr = a + d * t; float dist = simd_length(pnt - pr);
    auto& o = px[size_t(y) * Wd + x];
    if (dist < fabsf(o.x)) {
     float sg = d.x * (pnt.y - a.y) - d.y * (pnt.x - a.x) < 0 ? -1.f : 1.f;
     o = simd_float4{sg * dist, routeS[i] + (routeS[i + 1] - routeS[i]) * t, routePts[i].z + (routePts[i + 1].z - routePts[i].z) * t, 0};
    }
   }
  }
  MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:Wd height:Ht mipmapped:NO];
  td.usage = MTLTextureUsageShaderRead; td.storageMode = MTLStorageModeShared;
  id<MTLTexture> t = [dev newTextureWithDescriptor:td];
  [t replaceRegion:MTLRegionMake2D(0, 0, Wd, Ht) mipmapLevel:0 withBytes:px.data() bytesPerRow:Wd * sizeof(simd_float4)];
  t.label = @"Route distance field";
  *paintMap = t;
  const char* glow = getenv("YL_ROUTE_GLOW");
  paint->box = simd_float4{lo.x, lo.y, 1.f / (Wd * texel), 1.f / (Ht * texel)};
  paint->style = simd_float4{halfW, 0, 1, glow ? float(atof(glow)) : .35f};
 }

 void drawRoute(double now, float done) {
  if (routePts.size() < 2) return;
  float halfW = .9f * Meter;  // 路线宽 1.8 m
  for (size_t i = 0; i + 1 < routePts.size(); i++) {
   F3 a = routePts[i], c = routePts[i + 1];
   // 近裁剪：一端在身后就截到相机前方
   float za = simd_dot(f, a - e), zc = simd_dot(f, c - e), nz = .6f;
   if (za < nz && zc < nz) continue;
   float sa = routeS[i], sc = routeS[i + 1];
   if (za < nz) { float t = (nz - za) / (zc - za); a = a + (c - a) * t; sa = sa + (sc - sa) * t; }
   if (zc < nz) { float t = (nz - zc) / (za - zc); c = c + (a - c) * t; sc = sc + (sa - sc) * t; }
   F3 dir = c - a; dir.z = 0; float L = simd_length(dir); if (L < 1e-4f) continue; dir /= L;
   F3 side{-dir.y, dir.x, 0};
   simd_float2 p0, p1, p2, p3;
   if (project(a - side * halfW, p0) <= 0 || project(a + side * halfW, p1) <= 0 ||
       project(c + side * halfW, p2) <= 0 || project(c - side * halfW, p3) <= 0) continue;
   simd_float4 tint{float(std::fmod(now, 1000.0)), done / Meter, 0, .92f};
   float ma = sa / Meter, mc = sc / Meter;  // 沿线距离用米
   float da = simd_length(a - e), dc = simd_length(c - e);
   Vert v0{p0, {ma, -1}, tint, 2, {da}}, v1{p1, {ma, 1}, tint, 2, {da}}, v2{p2, {mc, 1}, tint, 2, {dc}}, v3{p3, {mc, -1}, tint, 2, {dc}};
   for (auto v : {v0, v1, v2, v0, v2, v3}) verts.push_back(v);
  }
 }

 // 地面上的圆（世界半径 R），画成中心到边缘的扇形，uv.x 为半径比例
 void groundDisc(F3 c, float R, simd_float4 tint) {
  simd_float2 pc; if (project(c, pc) <= 0) return;
  float dc = simd_length(c - e);
  const int N = 36; simd_float2 prev{}; bool okPrev = false; float dPrev = 0;
  for (int k = 0; k <= N; k++) {
   float a = k * 2 * float(M_PI) / N; simd_float2 q; F3 rim = c + F3{cosf(a) * R, sinf(a) * R, 0};
   bool ok = project(rim, q) > 0; float dq = simd_length(rim - e);
   if (ok && okPrev) {
    Vert v0{pc, {0, 0}, tint, 3, {dc}}, v1{prev, {1, 0}, tint, 3, {dPrev}}, v2{q, {1, 0}, tint, 3, {dq}};
    for (auto v : {v0, v1, v2}) verts.push_back(v);
   }
   prev = q; okPrev = ok; dPrev = dq;
  }
 }
 void dot(F3 q, float worldR, float minPx, float maxPx, simd_float4 tint) {
  simd_float2 c; float z = project(q, c); if (z <= 0) return;
  float rp = std::clamp(K.x * W * worldR / z, minPx, maxPx);
  quad({c.x - rp, c.y - rp}, {c.x + rp, c.y + rp}, {-1, -1}, {1, 1}, tint, 4, simd_length(q - e));
 }
 static simd_float3 levelColor(float l) {  // 绿 -> 黄 -> 红
  simd_float3 g{.18f, .72f, .35f}, y{.98f, .76f, .12f}, r{.88f, .16f, .12f};
  return l < .5f ? g + (y - g) * (l * 2) : y + (r - y) * ((l - .5f) * 2);
 }
 static float hash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16; return (x & 0xffffff) / float(0x1000000); }

 // 园里的人 → 小豚鼓鼓：站在人所在的位置（园路上），朝行走方向；身边越挤越鼓越红。
 // 精灵表第 j 列 = 镜头在角色正面顺时针 j×30° 处；按人的朝向和镜头方位挑格，所以转视角、人转弯时都是真 3D 的样子
 void drawPeople(GuideLink& g, double now, float px, vector<GuideLink::Placed>& placed) {
  if (!sheet || !sheetTex) return;
  unsigned pv = g.peopleVersion.load();
  if (pv != peopleVer) { peopleVer = pv; people = g.getPeople(); }
  if (people && crowd) {
   struct P { simd_float2 foot; float S, depth, dist; int col, row, lv; float fade, sinP; };
   vector<P> ps; ps.reserve(people->size());
   const float Y = float(sheet->yaws), tall = 1.75f * Meter;    // 豚鼓鼓按真人身高 1.75 m 画
   const float cellTall = tall / .54f;                            // 精灵格里角色约占格高 54%
   for (size_t i = 0; i < people->size(); i++) {
    auto& q = (*people)[i];
    float gz = q.hot >= 0 && q.hot < int(crowdZ.size()) ? crowdZ[q.hot] : 0;
    F3 f{q.xy.x, q.xy.y, gz + .05f};
    simd_float2 fp; float z = project(f, fp);
    if (z <= .5f || z > 420 || fp.x < -.05f * W || fp.x > 1.05f * W || fp.y < -.05f * H || fp.y > 1.25f * H) continue;
    float S = K.y * H * cellTall / z;
    if (S < 5) continue;                                         // 太远了，一两个像素没有意义
    F3 toCam = e - f; float camAz = atan2f(toCam.y, toCam.x);
    float rel = std::remainder(q.heading - camAz, 6.2832f); if (rel < 0) rel += 6.2832f;
    int col = int(std::lround(rel / 6.2832f * Y)) % sheet->yaws;
    float pitch = atan2f(toCam.z, simd_length(simd_make_float2(toCam.x, toCam.y))) * 57.3f;
    ps.push_back({fp, S, z, simd_length(f + F3{0, 0, tall * .5f} - e), col, pitch < (sheet->pitch[0] + sheet->pitch[1]) * .5f ? 0 : 1, std::clamp(int(q.level * 5), 0, 4),
                  std::clamp((S - 5) / 14, .5f, 1.f), sinf(pitch / 57.3f)});   // 远处的小点淡一些，不抢画面
   }
   std::sort(ps.begin(), ps.end(), [](const P& a, const P& b) { return a.depth > b.depth; });  // 远的先画，近的盖住远的
   float cw = float(sheet->cell) / sheet->w, ch = float(sheet->cell) / sheet->h;
   for (auto& d : ps) {                                           // 先画全部影子，再画角色，免得影子压到前面的人
    if (d.S < 9) continue;
    float rx = d.S * .17f, ry = rx * std::max(.35f, d.sinP);
    quad({d.foot.x - rx, d.foot.y - ry}, {d.foot.x + rx, d.foot.y + ry}, {-1, -1}, {1, 1}, {0, 0, 0, .32f * d.fade}, 6, d.dist);
   }
   for (auto& d : ps) {
    float u0 = d.col * cw, v0 = (d.lv * sheet->pitches + d.row) * ch;
    simd_float2 p0{d.foot.x - d.S * .5f, d.foot.y - d.S * .78f}, p1{d.foot.x + d.S * .5f, d.foot.y + d.S * .22f};  // 精灵里脚在格高 78% 处
    quad(p0, p1, {u0, v0}, {u0 + cw, v0 + ch}, {1, 1, 1, d.fade}, 5, d.dist);
   }
  }
  // 名称牌：只挂在较挤、拥挤的点（或离得近的点）上方，只写档位，不写人数
  if (!crowd || !atlas || atlas->crowdChip.size() != crowd->size()) return;
  for (size_t i = 0; i < crowd->size(); i++) {
   auto& c = (*crowd)[i];
   F3 a{c.xy.x, c.xy.y, crowdZ[i] + 7.f};
   simd_float2 q; float z = project(a, q);
   if (z <= .5f || z > 520 || q.x < 0 || q.x > W || q.y < 0 || q.y > H) continue;
   float k = std::clamp(90.f / z, .7f, 1.f);
   if (c.level < .6f && k < .95f) continue;
   auto& t = atlas->sprites[atlas->crowdChip[i]];
   float w = t.pw * px * k, h = t.ph * px * k;
   simd_float2 c0{q.x - w * .5f, q.y - h}, c1{q.x + w * .5f, q.y};
   quad(c0, c1, {t.x / atlas->w, t.y / atlas->h}, {(t.x + t.w) / atlas->w, (t.y + t.h) / atlas->h}, {1, 1, 1, 1}, 0);
   if (c.mark >= 0) placed.push_back({c.mark, c0.x / W, c0.y / H, c1.x / W, c1.y / H});
  }
 }
 std::shared_ptr<const vector<GuideLink::Person>> people; unsigned peopleVer = 0;
 double lastPuff = 0;
 void drawCrowd(GuideLink& g, Pilot& p, double now) {
  unsigned cv = g.crowdVersion.load();
  if (cv != crowdVer) {
   crowdVer = cv; auto c = g.getCrowd();
   if (!crowd || !c || c->size() != crowd->size()) { crowdZ.clear(); if (c) for (auto& k : *c) crowdZ.push_back(p.groundBelow(F2{k.xy.x, k.xy.y}, k.radius * .4f)); }
   crowd = c;
  }
  if (!crowd) return;
  // 不画地面热区：拥挤程度由园路上豚鼓鼓的疏密、颜色和鼓起程度直接表现（drawPeople）
 }

 void drawMe(GuideLink& g, Pilot& p) {
  simd_float2 at{g.meX.load(), g.meY.load()};
  if (simd_length(at - meAt) > .5f) { meZ = std::min(4.f, p.groundNear(F2{at.x, at.y}, std::min(meZ, 2.f))); meAt = at; }
  F3 c{at.x, at.y, meZ + .2f};
  groundDisc(c, std::max(2.f, g.meAccuracy.load()), {.18f, .48f, .96f, .22f});  // 定位精度圈
  float h = g.meHeading.load() * float(M_PI) / 180;                              // 朝向扇形
  simd_float2 pc, pl, pr;
  F3 fwd{sinf(h), cosf(h), 0}, side{cosf(h), -sinf(h), 0};
  if (project(c, pc) > 0 && project(c + fwd * 7.f * Meter + side * 3.f * Meter, pl) > 0 && project(c + fwd * 7.f * Meter - side * 3.f * Meter, pr) > 0) {
   simd_float4 t{.18f, .48f, .96f, .55f};
   float dc = simd_length(c - e);
   Vert v0{pc, {0, 0}, t, 3, {dc}}, v1{pl, {1, 0}, t, 3, {dc}}, v2{pr, {1, 0}, t, 3, {dc}};
   for (auto v : {v0, v1, v2}) verts.push_back(v);
  }
  dot(F3{c.x, c.y, c.z + .4f}, .9f * Meter, 7.f, 16.f, {.12f, .45f, .95f, 1});
 }

 bool crowdShown = false;
 id<MTLTexture> depth;  // 本帧主光线命中距离（Samples::depth），用于遮挡
 void encode(Cmd b, id<MTLTexture> target, id<MTLTexture> sceneDepth, const Lens& cam, GuideLink& g, Pilot& p, double now) {
  depth = sceneDepth.width == target.width && sceneDepth.height == target.height ? sceneDepth : nil;
  if (!g.markSet.load()) return;
  unsigned sv = g.sheetVersion.load();
  if (sv != sheetVer) { sheetVer = sv; uploadSheet(b, g.getSheet()); }
  unsigned ver = g.atlasVersion.load();
  if (ver != version) { version = ver; upload(b, g.getAtlas()); }
  W = target.width; H = target.height;
  e = cam.eye.xyz; f = cam.front.xyz; r = cam.right.xyz; dn = cam.down.xyz; K = cam.intrinsics;
  verts.clear();
  bool ui = g.overlayOn.load();
  unsigned rv = g.routeVersion.load();
  if (rv != routeVer) { routeVer = rv; prepareRoute(g, p); }
  crowdShown = ui && g.crowdOn.load();
  if (crowdShown) drawCrowd(g, p, now);
  if (paint) { paint->style.y = g.routeDone.load(); paint->style.z = (routePts.size() >= 2 && ui && !ribbon) ? 1.f : 0.f; }
  if (ui && (ribbon || !paint)) drawRoute(now, g.routeDone.load());
  if (ui && g.meOn.load()) drawMe(g, p);
  bool on = g.labels.load() && ui && tex && atlas;
  if (!on) {  // 地标关了（L）河豚照样显示
   vector<GuideLink::Placed> pl;
   if (crowdShown) drawPeople(g, now, W / std::max(1.f, g.pointsWide.load()), pl);
   g.setPlaced(std::move(pl)); flush(b, target); return;
  }
  auto& M = g.marks;
  if (ground.size() != M.size()) { ground.clear(); for (auto m : M) ground.push_back(p.groundAt(F2{m.xy.x, m.xy.y})); }
  float px = W / std::max(1.f, g.pointsWide.load());  // 每个点对应的画面像素
  struct Cand { int i; float x, y, depth; };
  vector<Cand> cand;
  int hot = atlas->hot;
  vector<char> taken(M.size(), 0);  // 开客流时，有河豚的地标不再画名牌
  if (crowdShown && crowd) for (auto& c : *crowd) if (c.mark >= 0 && c.mark < int(M.size()) && c.mark != hot) taken[c.mark] = 1;
  for (int i = 0; i < int(M.size()); i++) {
   if (i >= int(atlas->spriteOf.size()) || atlas->spriteOf[i] < 0 || taken[i]) continue;
   F3 t = F3{M[i].xy.x, M[i].xy.y, ground[i] + .6f} - e;  // 针尖落在地面（屋顶）上方一点
   float z = simd_dot(f, t);
   if (z <= .5f || (z > M[i].range && i != hot)) continue;
   float u = K.z + K.x * simd_dot(r, t) / z, v = K.w + K.y * simd_dot(dn, t) / z;
   if (u < -.05f || u > 1.05f || v < -.05f || v > 1.1f) continue;
   cand.push_back({i, u * W, v * H, z});
  }
  // 优先级：选中 > 分区 > 大门 > 景点 > 设施；同级近的先放；与已放的重叠就不显示
  std::sort(cand.begin(), cand.end(), [&](const Cand& a, const Cand& c) {
   int pa = a.i == hot ? -1 : M[a.i].priority, pc = c.i == hot ? -1 : M[c.i].priority;
   return pa != pc ? pa < pc : a.depth < c.depth;
  });
  vector<simd_float4> boxes; vector<GuideLink::Placed> placed;
  struct Draw { int i; simd_float2 p0, p1; float alpha; };
  vector<Draw> draws;
  for (auto& c : cand) {
   if (draws.size() >= 48) break;
   auto& s = atlas->sprites[atlas->spriteOf[c.i]];
   float k = c.i == hot ? 1.08f : std::clamp(60.f / std::max(c.depth, 1.f), .72f, 1.f);  // 近大远小
   float w = s.pw * px * k, h = s.ph * px * k;
   simd_float2 p0{c.x - w * .5f, c.y - h}, p1{c.x + w * .5f, c.y};  // 图片底边 = 针尖
   simd_float4 test{p0.x + 4 * px, p0.y + 6 * px, p1.x - 4 * px, p1.y - 6 * px};
   bool clash = false;
   for (auto& q : boxes) if (test.x < q.z && q.x < test.z && test.y < q.w && q.y < test.w) { clash = true; break; }
   if (clash && c.i != hot) continue;
   boxes.push_back(test);
   float alpha = c.i == hot ? 1.f : std::clamp(1.3f - c.depth / M[c.i].range, .55f, 1.f);
   draws.push_back({c.i, p0, p1, alpha});
   placed.push_back({c.i, p0.x / W, p0.y / H, p1.x / W, p1.y / H});
  }
  // 先画选中处的涟漪（压扁成地面上的椭圆，1.6 秒一圈），再从远到近画名牌，近的盖住远的，选中的最上
  for (auto& d : draws) if (d.i == hot) {
   float ph = float(std::fmod(now, 1.6) / 1.6), ease = 1 - (1 - ph) * (1 - ph);
   float sc = .35f + 1.15f * ease, rx = 32 * px * sc, ry = 11 * px * sc;
   simd_float2 c{(d.p0.x + d.p1.x) * .5f, d.p1.y - 4 * px};
   quad({c.x - rx, c.y - ry}, {c.x + rx, c.y + ry}, {-1, -1}, {1, 1}, {172 / 255.f, 0, 0, .95f * (1 - ph)}, 1 + std::clamp(2.2f * px / rx, .02f, .5f));
  }
  std::stable_sort(draws.begin(), draws.end(), [&](const Draw& a, const Draw& c) {
   if ((a.i == hot) != (c.i == hot)) return c.i == hot;
   return a.p1.y < c.p1.y;  // 画面上方（远处）先画
  });
  for (auto& d : draws) {
   auto& s = atlas->sprites[atlas->spriteOf[d.i]];
   quad(d.p0, d.p1, {s.x / atlas->w, s.y / atlas->h}, {(s.x + s.w) / atlas->w, (s.y + s.h) / atlas->h}, {1, 1, 1, d.alpha}, 0);
  }
  if (crowdShown) drawPeople(g, now, px, placed);
  g.setPlaced(std::move(placed));
  flush(b, target);
 }
 void flush(Cmd b, id<MTLTexture> target) {
  if (verts.empty()) return;
  MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
  rp.colorAttachments[0].texture = target; rp.colorAttachments[0].loadAction = MTLLoadActionLoad; rp.colorAttachments[0].storeAction = MTLStoreActionStore;
  auto enc = [b renderCommandEncoderWithDescriptor:rp];
  enc.label = @"地标名牌";
  [enc setRenderPipelineState:pso];
  id<MTLBuffer> vb = [dev newBufferWithBytes:verts.data() length:verts.size() * sizeof(Vert) options:MTLResourceStorageModeShared];
  [enc setVertexBuffer:vb offset:0 atIndex:0];
  simd_float2 size{W, H};

  [enc setVertexBytes:&size length:sizeof size atIndex:1];
  [enc setFragmentTexture:tex ?: blank atIndex:0];
  [enc setFragmentTexture:depth ?: blankDepth atIndex:1];
  [enc setFragmentTexture:sheetTex ?: blank atIndex:2];
  [enc setFragmentSamplerState:sampler atIndex:0];
  [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:verts.size()];
  [enc endEncoding];
 }
};
}
