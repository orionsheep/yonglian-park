// 场景内叠加层：路线带、我的位置、客流热区、地标名牌、河豚。挑选与画法照搬 engine/src/GuideOverlay.hpp。
// 区别：Mac 版读本帧主光线距离做遮挡；手机版每个顶点带 NDC 深度，用硬件深度缓冲（MSAA、tile 内存里）测两遍——
// 被挡住的部分按「透视淡影」画（同样 22% / 热区 55% / 河豚 45%），没挡住的正常画。名牌不做遮挡，始终可读。
#pragma once
#include "Camera.hpp"
#include "Nav.hpp"
#include "ShaderTypes.h"
#import <Metal/Metal.h>

namespace yl {
struct Sprite { float x, y, w, h; float pw, ph; };  // 图集像素矩形、名牌点尺寸
struct LabelAtlas {
 id<MTLTexture> tex; int w = 0, h = 0;
 std::vector<Sprite> sprites; std::vector<int> spriteOf;  // 每个地标的名牌（-1 无）
 int hot = -1, puffer = -1;                                // 选中地标；河豚五档的第一张
 std::vector<int> crowdChip; unsigned crowdVer = ~0u;
 id<MTLTexture> sheet;                                     // 豚鼓鼓精灵表（5 档 × 2 俯角行 × 12 方位列）
 int yaws = 12, pitches = 2, cell = 128; float pitchDeg[2] = {18, 48};
 float spriteRatio[5] = {1, 1, 1, 1, 1};                  // 精灵格里各档角色的高度比（同一机位）
 bool needsMips = false;
};
struct Mark { simd_float2 xy; float range; int priority; bool shown = true; };
struct Placed { int index; float x0, y0, x1, y1; };  // 画面比例坐标，点击用

struct Overlay {
 static constexpr float Meter = 1.f / 1.062f;
 static constexpr float Near = .25f;
 bool meHidden = false;
 std::vector<OverlayVert> depthVerts, flatVerts;
 std::vector<Placed> placed;
 std::vector<float> ground; unsigned routeVer = ~0u, crowdVer = ~0u;
 std::vector<F3> routePts; std::vector<float> routeS;
 std::vector<float> crowdZ;
 float meZ = -1;
 F3 e{}, f{}, r{}, dn{}; simd_float4 K{}; float W = 1, H = 1;

 float project(F3 q, simd_float2& out) const {
  F3 t = q - e; float z = simd_dot(f, t);
  if (z <= .3f) return -1;
  out = simd_float2{(K.z + K.x * simd_dot(r, t) / z) * W, (K.w + K.y * simd_dot(dn, t) / z) * H};
  return z;
 }
 static float ndc(float viewZ) { return viewZ > 0 ? Near / viewZ : 0; }  // 反向 Z、无穷远平面
 void quad(std::vector<OverlayVert>& v, simd_float2 p0, simd_float2 p1, simd_float2 t0, simd_float2 t1, simd_float4 tint, float kind, float z = 0) {
  OverlayVert a{p0, t0, tint, kind, z}, b{{p1.x, p0.y}, {t1.x, t0.y}, tint, kind, z}, c{p1, t1, tint, kind, z}, d{{p0.x, p1.y}, {t0.x, t1.y}, tint, kind, z};
  for (auto x : {a, b, c, a, c, d}) v.push_back(x);
 }

 // 导航路线（照 engine/src/GuideOverlay.hpp prepareRoute / buildPaint）：1 m 重采样，高度取模型勘测里的路面，
 // 再生成地面距离场交给场景着色器，把路线像地面标线一样画进路面——被树、屋檐、行人自然挡住，受日照和树影，不悬空。
 // 距离场每纹素 8 B：x = 沿线距离（float 位），y = half2(到中心线的有符号横距, 中心线高度)；着色器里手动双线性
 std::vector<simd_uint2> paintPx; int paintW = 0, paintH = 0; unsigned paintVer = 0;
 RoutePaint paint{};
 bool ribbon = false;   // 旧画法（抬高的色带），对比用：启动参数 -YLRibbon 1
 void prepareRoute(const NavLink& g, const Park& p) {
  routePts.clear(); routeS.clear();
  auto& R = g.route;
  if (R.size() < 2) { paintPx.clear(); paintW = paintH = 0; paintVer++; return; }
  float z = -1, s = 0;
  for (size_t i = 0; i + 1 < R.size(); i++) {
   simd_float2 a = R[i], c = R[i + 1];
   float L = simd_length(c - a); if (L < 1e-4f) continue;
   // 桥上每级至少两段，避免长折线在桥顶切过踏步。
   F2 d = c - a;
   float t = std::clamp(simd_dot(Park::archCenter-a,d)/(L*L),0.f,1.f);
   bool nearArch = simd_distance(a+d*t,Park::archCenter) < 7.f;
   int n = std::max(1, int(std::ceil(L / (nearArch ? .14f : Meter))));
   for (int k = 0; k < n || (i + 2 == R.size() && k == n); k++) {
    simd_float2 q = a + (c - a) * (float(k) / n);
    float h=0; int cls = g.survey ? g.survey->at(q, &h) : 0;
    z = (cls == 1 || cls == 2 || cls == 5 || cls == 6 || cls == 7) ? h : std::min(4.f, p.groundNear(q, z));
    if (!routePts.empty()) s += simd_length(q - simd_float2{routePts.back().x, routePts.back().y});
    routePts.push_back(F3{q.x, q.y, z}); routeS.push_back(s);
   }
  }
  // 去尖峰（前后 2 点取最小）+ 坡度限制（每米最多升 0.25）：偶尔擦到栏杆顶、屋檐时不跟着爬上去
  std::vector<float> zz(routePts.size());
  for (size_t i = 0; i < routePts.size(); i++) {
   float m = routePts[i].z;
   for (int d = -2; d <= 2; d++) { long j = long(i) + d; if (j >= 0 && j < long(routePts.size())) m = std::min(m, routePts[j].z); }
   zz[i] = m;
  }
  for (size_t i = 1; i < zz.size(); i++) zz[i] = std::min(zz[i], zz[i - 1] + .25f);
  for (size_t i = zz.size() - 1; i-- > 0;) zz[i] = std::min(zz[i], zz[i + 1] + .25f);
  for (size_t i = 0; i < routePts.size(); i++) {
   // 已核准的踏步不能被平地去尖峰和坡度限制压低。
   float deck = Park::archDeck(routePts[i].xy);
   routePts[i].z = std::isfinite(deck) ? deck + (ribbon ? .19f : 0) : zz[i] + (ribbon ? .25f : 0);
  }
  if(!ribbon) buildPaint();
 }
 void buildPaint() {
  const float halfW = .8f * Meter;
  simd_float2 lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};
  for (auto& q : routePts) { lo = simd_min(lo, q.xy); hi = simd_max(hi, q.xy); }
  // 横向留够远景加宽（着色器里最多 2.5 倍）
  float R = halfW * 2.5f + .6f; lo -= R + .5f; hi += R + .5f;
  float texel = .25f;
  while ((hi.x - lo.x) * (hi.y - lo.y) / (texel * texel) > 1.6e6f) texel *= 1.15f;   // 上限约 160 万纹素（13 MB）
  paintW = int(std::ceil((hi.x - lo.x) / texel)); paintH = int(std::ceil((hi.y - lo.y) / texel));
  struct T { float lat, s, z; };
  std::vector<T> px(size_t(paintW) * paintH, T{1e4f, 0, 0});
  for (size_t i = 0; i + 1 < routePts.size(); i++) {
   simd_float2 a = routePts[i].xy, c = routePts[i + 1].xy, d = c - a; float L2 = simd_dot(d, d); if (L2 < 1e-8f) continue;
   int x0 = std::max(0, int((std::min(a.x, c.x) - R - lo.x) / texel)), x1 = std::min(paintW - 1, int((std::max(a.x, c.x) + R - lo.x) / texel));
   int y0 = std::max(0, int((std::min(a.y, c.y) - R - lo.y) / texel)), y1 = std::min(paintH - 1, int((std::max(a.y, c.y) + R - lo.y) / texel));
   for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
    simd_float2 pnt{lo.x + (x + .5f) * texel, lo.y + (y + .5f) * texel};
    float t = std::clamp(simd_dot(pnt - a, d) / L2, 0.f, 1.f);
    float dist = simd_length(pnt - (a + d * t));
    auto& o = px[size_t(y) * paintW + x];
    if (dist < fabsf(o.lat)) {
     float sg = d.x * (pnt.y - a.y) - d.y * (pnt.x - a.x) < 0 ? -1.f : 1.f;
     o = {sg * dist, routeS[i] + (routeS[i + 1] - routeS[i]) * t, routePts[i].z + (routePts[i + 1].z - routePts[i].z) * t};
    }
   }
  }
  paintPx.resize(px.size());
  for (size_t i = 0; i < px.size(); i++) {
   __fp16 h2[2] = {__fp16(std::clamp(px[i].lat, -6e4f, 6e4f)), __fp16(px[i].z)};
   uint32_t lz; memcpy(&lz, h2, 4); uint32_t sb; memcpy(&sb, &px[i].s, 4);
   paintPx[i] = simd_uint2{sb, lz};
  }
  paint.box = simd_float4{lo.x, lo.y, 1.f / texel, 0};
  paint.style = simd_float4{halfW, 0, 0, .35f};
  paintVer++;
 }
 void drawRoute(double now, float done) {
  if (routePts.size() < 2) return;
  float halfW = .9f * Meter * routeWidth;
  for (size_t i = 0; i + 1 < routePts.size(); i++) {
   F3 a = routePts[i], c = routePts[i + 1];
   float za = simd_dot(f, a - e), zc = simd_dot(f, c - e), nz = .6f;
   if (za < nz && zc < nz) continue;
   float sa = routeS[i], sc = routeS[i + 1];
   if (za < nz) { float t = (nz - za) / (zc - za); a = a + (c - a) * t; sa = sa + (sc - sa) * t; }
   if (zc < nz) { float t = (nz - zc) / (za - zc); c = c + (a - c) * t; sc = sc + (sa - sc) * t; }
   F3 dir = c - a; dir.z = 0; float L = simd_length(dir); if (L < 1e-4f) continue; dir /= L;
   F3 side{-dir.y, dir.x, 0};
   simd_float2 p0, p1, p2, p3;
   // 斜穿台阶时色带两边分别取高。
   auto edge = [](F3 v) {
    float deck = Park::archDeck(v.xy);
    if (std::isfinite(deck)) v.z = deck + .19f;
    return v;
   };
   // 桥面宽度有限。逐渐收窄远景加宽的线带，折点两段共享边沿。
   auto span = [&](size_t j, F3 pos) -> F3 {
    float dist = simd_distance(pos.xy, Park::archCenter);
    if (dist >= 11.f) return side * halfW;
    float k = Camera::smoother((11.f-dist)/4.f);
    float w = halfW + (std::min(.84f, halfW)-halfW)*k;
    if (j==0 || j+1==routePts.size()) return side*w;
    F2 tangent = routePts[j+1].xy - routePts[j-1].xy;
    if (simd_length_squared(tangent)<1e-8f) return side*w;
    F3 shared = simd_normalize(F3{-tangent.y,tangent.x,0});
    return (side + (shared-side)*k)*w;
   };
   F3 wa = span(i,a), wc = span(i+1,c);
   float z0 = project(edge(a - wa), p0), z1 = project(edge(a + wa), p1);
   float z2 = project(edge(c + wc), p2), z3 = project(edge(c - wc), p3);
   if (z0 <= 0 || z1 <= 0 || z2 <= 0 || z3 <= 0) continue;
   simd_float4 tint{float(std::fmod(now, 300.0)), done / Meter, 0, .92f};
   float ma = sa / Meter, mc = sc / Meter;
   OverlayVert v0{p0, {ma, -1}, tint, 2, ndc(z0)}, v1{p1, {ma, 1}, tint, 2, ndc(z1)}, v2{p2, {mc, 1}, tint, 2, ndc(z2)}, v3{p3, {mc, -1}, tint, 2, ndc(z3)};
   for (auto v : {v0, v1, v2, v0, v2, v3}) depthVerts.push_back(v);
  }
 }
 void groundDisc(F3 c, float R, simd_float4 tint) {
  simd_float2 pc; float zc = project(c, pc); if (zc <= 0) return;
  const int N = 36; simd_float2 prev{}; bool okPrev = false; float zPrev = 0;
  for (int k = 0; k <= N; k++) {
   float a = k * 2 * float(M_PI) / N; simd_float2 q; F3 rim = c + F3{cosf(a) * R, sinf(a) * R, 0};
   float zq = project(rim, q); bool ok = zq > 0;
   if (ok && okPrev) {
    OverlayVert v0{pc, {0, 0}, tint, 3, ndc(zc)}, v1{prev, {1, 0}, tint, 3, ndc(zPrev)}, v2{q, {1, 0}, tint, 3, ndc(zq)};
    for (auto v : {v0, v1, v2}) depthVerts.push_back(v);
   }
   prev = q; okPrev = ok; zPrev = zq;
  }
 }
 void dot(F3 q, float worldR, float minPx, float maxPx, simd_float4 tint) {
  simd_float2 c; float z = project(q, c); if (z <= 0) return;
  float rp = std::clamp(K.x * W * worldR / z, minPx, maxPx);
  quad(depthVerts, {c.x - rp, c.y - rp}, {c.x + rp, c.y + rp}, {-1, -1}, {1, 1}, tint, 4, ndc(z));
 }
 // ---------- 园里的人 → 豚鼓鼓（照搬 engine/src/GuideOverlay.hpp 的 drawPeople） ----------
 // 站在人所在的园路上、朝行走方向，身边越挤越鼓越红。近处（≤ Near3D）交给渲染器画真 3D 模型，远处用精灵表（按人的朝向与镜头方位挑格）；
 // 脚下都有软影；被树冠、屋檐挡住的部分只留淡影（叠加层 ghost 通道 / 3D 的 ghost 通道）
 std::vector<PufferInst> near3D;
 static constexpr float Near3D = 30.f;   // 约 32 m 内画 3D
 static constexpr int Max3D = 0;
 static float tallOf(int lv) { return 1.75f * (1 + .05f * lv) / float(gn::MeterPerUnit); }
 void drawPeople(const NavLink& g, const LabelAtlas* A) {
  near3D.clear();
  if (g.people.empty()) return;
  struct P { simd_float2 foot; F3 at; float S, depth, dist, heading, fade, sinP; int col, row, lv; };
  const int yaws = A ? A->yaws : 12; const float pitchMid = A ? (A->pitchDeg[0] + A->pitchDeg[1]) * .5f : 33;
  std::vector<P> ps; ps.reserve(g.people.size());
  for (auto& q : g.people) {
   if (q.z < -1e8f) continue;
   F3 f{q.xy.x, q.xy.y, q.z + .03f};
   simd_float2 fp; float z = project(f, fp);
   if (z <= .5f || z > 420 || fp.x < -.05f * W || fp.x > 1.05f * W || fp.y < -.05f * H || fp.y > 1.25f * H) continue;
   int lv = std::clamp(int(q.level * 5), 0, 4);
   float S = K.y * H * (tallOf(lv) / .48f) / z;  // 精灵格里 0 档角色占格高 48%（量过 sprites_0.png）
   if (S < 5) continue;  // 太远，一两个像素没有意义
   F3 toCam = e - f; float camAz = atan2f(toCam.y, toCam.x);
   float rel = std::remainder(q.heading - camAz, 6.2832f); if (rel < 0) rel += 6.2832f;
   int col = int(std::lround(rel / 6.2832f * yaws)) % yaws;
   float pitch = atan2f(toCam.z, simd_length(simd_make_float2(toCam.x, toCam.y))) * 57.3f;
   ps.push_back({fp, f, S, z, simd_length(f + F3{0, 0, tallOf(lv) * .5f} - e), q.heading, std::clamp((S - 5) / 14, .5f, 1.f), sinf(pitch / 57.3f),
                 col, pitch < pitchMid ? 0 : 1, lv});
  }
  // 最近的若干个画 3D
  std::vector<int> order(ps.size()); for (size_t i = 0; i < ps.size(); i++) order[i] = int(i);
  std::sort(order.begin(), order.end(), [&](int a, int b) { return ps[a].dist < ps[b].dist; });
  std::vector<char> is3D(ps.size(), 0);
  for (int i : order) {
   if (int(near3D.size()) >= Max3D || ps[i].dist > Near3D) break;
   auto& d = ps[i]; is3D[i] = 1;
   float fade = std::clamp((Near3D - d.dist) / 4.f, 0.f, 1.f);  // 3D 与精灵交接处用抖动淡入淡出（alpha-to-coverage）
   near3D.push_back({simd_make_float4(d.at, d.heading), {float(d.lv), fade, 0, 0}});
   if (fade < 1) is3D[i] = 2;
  }
  // 影子先画（远的先），再画精灵角色（远的先、近的盖住远的）
  std::sort(order.begin(), order.end(), [&](int a, int b) { return ps[a].depth > ps[b].depth; });
  for (int i : order) {
   auto& d = ps[i]; if (d.S < 9) continue;
   float rx = d.S * .17f, ry = rx * std::max(.35f, d.sinP);
   // 屏幕上的一块平面，深度取脚底往镜头拉近 0.8 m：脚前面的地面不会把影子下半截吃掉
   quad(depthVerts, {d.foot.x - rx, d.foot.y - ry}, {d.foot.x + rx, d.foot.y + ry}, {-1, -1}, {1, 1}, {0, 0, 0, .42f * d.fade}, 6, ndc(std::max(.5f, d.depth - .8f)));
  }
  if (!A || !A->sheet) return;
  float cw = float(A->cell) / A->sheet.width, ch = float(A->cell) / A->sheet.height;
  for (int i : order) {
   auto& d = ps[i]; if (is3D[i] == 1) continue;
   float fade = d.fade;
   if (is3D[i] == 2) fade *= 1 - std::clamp((Near3D - d.dist) / 4.f, 0.f, 1.f);
   float S = d.S / A->spriteRatio[d.lv];  // 精灵表各档同一机位、鼓起的角色在格里更高：除掉这个比例，显示高度 = 真人身高 tallOf(lv)
   float u0 = d.col * cw, v0 = (d.lv * A->pitches + d.row) * ch;
   simd_float2 p0{d.foot.x - S * .5f, d.foot.y - S * .78f}, p1{d.foot.x + S * .5f, d.foot.y + S * .22f};  // 精灵里脚在格高 78% 处
   quad(depthVerts, p0, p1, {u0, v0}, {u0 + cw, v0 + ch}, {1, 1, 1, fade}, 5, ndc(d.depth));
  }
 }
 // 统计点名牌：名称 + 档位（不写人数），只挂在较挤、拥挤的点或离得近的点上方；被挂牌的点让出自己的地标名牌
 std::vector<std::pair<int, simd_float2>> chips;  // 人流统计点序号、锚点（画面像素）
 void prepareChips(const NavLink& g, const Park& p, const LabelAtlas* A) {
  chips.clear();
  if (g.crowdVersion != crowdVer) { crowdVer = g.crowdVersion; crowdZ.clear(); for (auto& k : g.crowd) crowdZ.push_back(p.groundBelow(k.xy, k.radius * .4f)); }
  if (!A || A->crowdChip.size() != g.crowd.size() || crowdZ.size() != g.crowd.size()) return;
  for (size_t i = 0; i < g.crowd.size(); i++) {
   auto& c = g.crowd[i];
   F3 a{c.xy.x, c.xy.y, crowdZ[i] + 7.f};
   simd_float2 q; float z = project(a, q);
   if (z <= .5f || z > 520 || q.x < 0 || q.x > W || q.y < 0 || q.y > H) continue;
   float k = std::clamp(90.f / z, .7f, 1.f);
   if (c.level < .6f && k < .95f) continue;
   chips.push_back({int(i), q});
  }
 }
 void drawChips(const NavLink& g, const LabelAtlas& A, float px) {
  for (auto& [i, q] : chips) {
   auto& c = g.crowd[i];
   auto& t = A.sprites[A.crowdChip[i]];
   float w = t.pw * px, h = t.ph * px;
   simd_float2 c0{q.x - w * .5f, q.y - h}, c1{q.x + w * .5f, q.y};
   quad(flatVerts, c0, c1, {t.x / A.w, t.y / A.h}, {(t.x + t.w) / A.w, (t.y + t.h) / A.h}, {1, 1, 1, 1}, 0);
   if (c.mark >= 0) placed.push_back({c.mark, c0.x / W, c0.y / H, c1.x / W, c1.y / H});
  }
 }
 void drawMe(const NavLink& g, const Park& p) {
  simd_float2 at = g.me;
  meZ = p.walkHeight(at, meZ, g.pavement(at));
  F3 c{at.x, at.y, meZ + .2f};
  groundDisc(c, std::max(2.f, g.meAccuracy), {.18f, .48f, .96f, .22f});
  float h = g.meHeading * float(M_PI) / 180;
  simd_float2 pc, pl, pr;
  F3 fwd{sinf(h), cosf(h), 0}, side{cosf(h), -sinf(h), 0};
  float zc = project(c, pc), zl = project(c + fwd * 7.f * Meter + side * 3.f * Meter, pl), zr = project(c + fwd * 7.f * Meter - side * 3.f * Meter, pr);
  if (zc > 0 && zl > 0 && zr > 0) {
   simd_float4 t{.18f, .48f, .96f, .55f};
   OverlayVert v0{pc, {0, 0}, t, 3, ndc(zc)}, v1{pl, {1, 0}, t, 3, ndc(zl)}, v2{pr, {1, 0}, t, 3, ndc(zr)};
   for (auto v : {v0, v1, v2}) depthVerts.push_back(v);
  }
  dot(F3{c.x, c.y, c.z + .4f}, .9f * Meter, 7.f, 16.f, {.12f, .45f, .95f, 1});
 }

 float routeWidth = 1;
 // px：每个 UI 点合多少画面像素
 void build(const Lens& cam, float width, float height, float px, const NavLink& g, const Park& p, const std::vector<Mark>& M,
            const LabelAtlas* A, bool labelsOn, double now) {
  W = width; H = height;
  e = cam.eye; f = cam.front; r = cam.right; dn = cam.down; K = cam.K;
  depthVerts.clear(); flatVerts.clear(); placed.clear();
  if (g.routeVersion != routeVer) { routeVer = g.routeVersion; prepareRoute(g, p); }
  // 手机上画面小，路线离得远时加宽一些，保持可见
  routeWidth = std::clamp(simd_length(e - (routePts.empty() ? e : routePts.front())) / 120.f, 1.f, 2.2f);
  if (meHidden) routeWidth = .7f;   // 第一人称：路线就在脚下，画窄一些（1.1 m 宽），不压满路面
  paint.style.x = .9f * Meter * (meHidden ? .6f : 1.f);
  paint.style.y = g.routeDone; paint.style.z = (routePts.size() >= 2 && !ribbon) ? 1.f : 0.f;
  if (ribbon) drawRoute(now, g.routeDone);
  if (g.crowdOn) drawPeople(g, A); else near3D.clear();
  if (g.meOn && !meHidden) drawMe(g, p);   // 第一人称时自己就是镜头，不画定位标
  if (!A || !A->tex) return;
  if (ground.size() != M.size()) { ground.clear(); for (auto& m : M) ground.push_back(p.groundAt(m.xy)); }
  if (labelsOn) {
   int hot = A->hot;
   std::vector<char> taken(M.size(), 0);
   if (g.crowdOn) { prepareChips(g, p, A); for (auto& [i, q] : chips) { int m = g.crowd[i].mark; if (m >= 0 && m < int(M.size()) && m != hot) taken[m] = 1; } } else chips.clear();
   struct Cand { int i; float x, y, depth; };
   std::vector<Cand> cand;
   for (int i = 0; i < int(M.size()); i++) {
    if (i >= int(A->spriteOf.size()) || A->spriteOf[i] < 0 || taken[i] || (!M[i].shown && i != hot)) continue;
    F3 t = F3{M[i].xy.x, M[i].xy.y, ground[i] + .6f} - e;
    float z = simd_dot(f, t);
    if (z <= .5f || (z > M[i].range && i != hot)) continue;
    float u = K.z + K.x * simd_dot(r, t) / z, v = K.w + K.y * simd_dot(dn, t) / z;
    if (u < -.05f || u > 1.05f || v < -.05f || v > 1.1f) continue;
    cand.push_back({i, u * W, v * H, z});
   }
   std::sort(cand.begin(), cand.end(), [&](const Cand& a, const Cand& c) {
    int pa = a.i == hot ? -1 : M[a.i].priority, pc = c.i == hot ? -1 : M[c.i].priority;
    return pa != pc ? pa < pc : a.depth < c.depth;
   });
   std::vector<simd_float4> boxes;
   struct Draw { int i; simd_float2 p0, p1; float alpha; };
   std::vector<Draw> draws;
   for (auto& c : cand) {
    if (draws.size() >= 40) break;
    auto& s = A->sprites[A->spriteOf[c.i]];
    float k = c.i == hot ? 1.08f : std::clamp(60.f / std::max(c.depth, 1.f), .72f, 1.f);
    float w = s.pw * px * k, h = s.ph * px * k;
    simd_float2 p0{c.x - w * .5f, c.y - h}, p1{c.x + w * .5f, c.y};
    simd_float4 test{p0.x + 4 * px, p0.y + 6 * px, p1.x - 4 * px, p1.y - 6 * px};
    bool clash = false;
    for (auto& q : boxes) if (test.x < q.z && q.x < test.z && test.y < q.w && q.y < test.w) { clash = true; break; }
    if (clash && c.i != hot) continue;
    boxes.push_back(test);
    float alpha = c.i == hot ? 1.f : std::clamp(1.3f - c.depth / M[c.i].range, .55f, 1.f);
    draws.push_back({c.i, p0, p1, alpha});
    placed.push_back({c.i, p0.x / W, p0.y / H, p1.x / W, p1.y / H});
   }
   for (auto& d : draws) if (d.i == hot) {
    float ph = float(std::fmod(now, 1.6) / 1.6), ease = 1 - (1 - ph) * (1 - ph);
    float sc = .35f + 1.15f * ease, rx = 32 * px * sc, ry = 11 * px * sc;
    simd_float2 c{(d.p0.x + d.p1.x) * .5f, d.p1.y - 4 * px};
    quad(flatVerts, {c.x - rx, c.y - ry}, {c.x + rx, c.y + ry}, {-1, -1}, {1, 1}, {172 / 255.f, 0, 0, .95f * (1 - ph)}, 1 + std::clamp(2.2f * px / rx, .02f, .5f));
   }
   std::stable_sort(draws.begin(), draws.end(), [&](const Draw& a, const Draw& c) {
    if ((a.i == hot) != (c.i == hot)) return c.i == hot;
    return a.p1.y < c.p1.y;
   });
   for (auto& d : draws) {
    auto& s = A->sprites[A->spriteOf[d.i]];
    quad(flatVerts, d.p0, d.p1, {s.x / A->w, s.y / A->h}, {(s.x + s.w) / A->w, (s.y + s.h) / A->h}, {1, 1, 1, d.alpha}, 0);
   }
  }
  if (g.crowdOn && labelsOn) drawChips(g, *A, px);
 }
};
}
