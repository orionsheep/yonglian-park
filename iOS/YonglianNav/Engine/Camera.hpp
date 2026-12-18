// 相机：飞往导览点（二次贝塞尔 + 视线缓转）、到达后慢速环绕、导航跟随——逻辑照搬 engine/src/Pilot.hpp 的 flyTo / glide。
// 手机上把键鼠自由飞行换成地图式触控：单指拖动绕中心点转、双指捏合推拉、双指平移、双指旋转。导航中单指仅临时环顾，跟随位置始终由路线驱动。
#pragma once
#include "Park.hpp"
#include <algorithm>
#include <string>

namespace yl {
// 与 engine/metal/common.h 的 Lens 同义：眼点、右、下、前，内参（fx, fy, cx, cy，画面比例）
struct Lens { F3 eye, right, down, front; simd_float4 K; };
enum class GuideKind : int { Spot = 0, Zone = 1, Gate = 2, Free = 3, Overview = 4, Close = 5 };  // Close：贴近看人（调试 / 看客流）

struct Camera {
 static constexpr float rad = float(M_PI) / 180.f;
 // 与 engine/src/Movement.hpp Travel 一致的精细重建区
 static constexpr F3 lowerLimit{-420.f, -480.f, .144f}, upperLimit{460.f, 420.f, 218.f};
 const Park* park = nullptr;
 F3 position{60, -40, 80};
 float az = -35.6f, el = -38.f;   // 方位（度，0 指 +y，顺时针为正）、俯仰（向下为负）
 float fovy = 52.f, aspect = 9.f / 19.5f;
 // ---- 触控（地图式） ----
 F3 pivot{-15, 37, 1}; float distance = 120;
 bool userDriven = true;
 // ---- 导览飞行（Pilot::Flight） ----
 struct Flight { bool active = false, orbiting = false, orbitAfter = false; float t = 0, duration = 0; F3 a{}, b{}, c{}, focus{}; float az0 = 0, el0 = 0, turn = 0, spin = 0, radius = 0, height = 0, clock = 0; std::string label; } flight;
 // 两种看法：
 //  游览——高、开阔：地图式触控，景点机位更高更远；捏合缩放时俯仰随距离走（拉远趋向俯视，拉近趋向平视）
 //  导航——默认第一人称（人眼 1.6 m），也可退到身后跟随：level 0 第一人称 / 1 贴近 / 2 标准 / 3 抬高（连续值，捏合可调）；快到路口或终点自动抬高拉远看清路口；楼挡住视线就抬到能看见人
 struct Follow { bool active = false; F3 target{}; float heading = 0; float turnIn = 1e9f; float baseAz = 0, baseEl = 0; } follow;
 // 环顾只改变最终视线。回正目标跟着实时路向变化，不能冻结松手那一刻的航向。
 struct Glance {
  static constexpr float hold = 1.5f, duration = .8f;
  F2 offset{}, released{};
  float elapsed = 0;
  bool dragging = false;
  void drag(float dx, float dy) {
   dragging = true;
   offset.x = std::clamp(offset.x + dx * .19f, -120.f, 120.f);
   offset.y = std::clamp(offset.y - dy * .16f, -50.f, 55.f);
  }
  void release() {
   if (!dragging) return;
   dragging = false; elapsed = 0; released = offset;
  }
  void tick(float dt) {
   if (dragging || (released.x == 0 && released.y == 0)) return;
   elapsed += dt;
   if (elapsed >= hold + duration) { *this = {}; return; }
   if (elapsed > hold) offset = released * (1.f - Camera::smoother((elapsed - hold) / duration));
  }
 } glance;
 void resetGlance() {
  glance = {};
  if (follow.active) { az = follow.baseAz; el = follow.baseEl; }
 }
 float followLevel = 0.f;   // 0 第一人称（默认） / 1 贴近 / 2 标准 / 3 抬高
 std::string note; float noteLife = 0;

 static float sat(float x) { return std::clamp(x, 0.f, 1.f); }
 static F3 hv(F3 a) { return F3{a.x, a.y, 0}; }
 static F3 v3(float z) { return F3{0, 0, z}; }
 static float smoother(float u) { u = sat(u); return u * u * u * (u * (u * 6 - 15) + 10); }
 static F3 bezier(F3 a, F3 b, F3 c, float u) { float w = 1 - u; return a * (w * w) + b * (2 * u * w) + c * (u * u); }
 F3 forward() const { return F3{sinf(az * rad) * cosf(el * rad), cosf(az * rad) * cosf(el * rad), sinf(el * rad)}; }
 bool guided() const { return flight.active || flight.orbiting || follow.active; }

 Lens lens() const {
  F3 f = forward(), r = simd_normalize(simd_cross(f, F3{0, 0, 1})), d = simd_cross(f, r);
  float fy = .5f / tanf(fovy * .5f * rad);
  return {position, r, d, f, simd_float4{fy / aspect, fy, .5f, .5f}};
 }
 // ---- 地图式触控 ----
 void syncFromPose() {  // 导览镜头 → 触控参数：中心点取视线与地面的交点
  F3 f = forward(); float ground = park ? park->groundNear(position.xy, -1) : 0;
  float t = f.z < -.05f ? (position.z - ground) / -f.z : 80.f;
  t = std::clamp(t, 8.f, 600.f);
  pivot = position + f * t; distance = t; userDriven = true;
 }
 void applyPivot() {
  F3 f = forward(); position = pivot - f * distance;
  float floorZ = (park ? park->top(position.xy) : 0) + 2.f;
  if (position.z < floorZ) position.z = floorZ;
 }
 void take() { glance = {}; if (guided()) { flight.active = flight.orbiting = follow.active = false; syncFromPose(); } }
 void rotate(float dx, float dy) {  // 点
  take(); az = std::remainder(az + dx * .25f, 360.f); el = std::clamp(el - dy * .2f, -88.f, -6.f); applyPivot();
 }
 void zoom(float scale) {
  take(); distance = std::clamp(distance / std::max(scale, .2f), 8.f, 1100.f);
  // 俯仰跟着距离走：近处 -24°（看得到远处），远处 -62°（看清平面布局）；每次捏合向目标靠一部分，手动调过的俯仰不会被一下拉走
  float u = sat(logf(distance / 20.f) / logf(1100.f / 20.f)), want = -(24.f + 38.f * u);
  el += (want - el) * std::min(1.f, fabsf(logf(std::max(scale, .2f))) * 2.5f);
  applyPivot();
 }
 // 导航时捏合：在三档之间连续调（张开 → 更贴近，合拢 → 更高）
 void lensZoom(float scale) {
  float tangent=tanf(fovy*.5f*rad)/std::clamp(scale,.1f,10.f);
  fovy=std::clamp(2.f*atanf(tangent)/rad,20.f,80.f);
 }
 void followZoom(float scale) {
  float level=followLevel+1.6f*log2f(tanf(fovy*.5f*rad)/tanf(26.f*rad))-1.6f*log2f(std::clamp(scale,.1f,10.f));
  followLevel=std::clamp(level,0.f,3.f);
  fovy=52.f; lensZoom(exp2f(-std::min(level,0.f)/1.6f));
 }
 int followPreset() const { return int(lrintf(followLevel)); }
 void cycleFollow() { resetGlance(); fovy=52.f; followLevel = float((followPreset() + 1) % 4); }
 bool deviceView=false;
 bool firstPerson() const { return deviceView || (follow.active && followLevel < .5f); }
 void twist(float radians) { take(); az = std::remainder(az - radians / rad, 360.f); applyPivot(); }
 void pan(float dx, float dy, float viewH) {  // 屏幕点位移 → 地面位移
  take();
  float k = distance * 2.f * tanf(fovy * .5f * rad) / std::max(viewH, 1.f);
  F3 r{cosf(az * rad), -sinf(az * rad), 0}, fw{sinf(az * rad), cosf(az * rad), 0};
  pivot -= r * dx * k; pivot += fw * dy * k;
  pivot.x = std::clamp(pivot.x, -900.f, 900.f); pivot.y = std::clamp(pivot.y, -900.f, 900.f);
  if (park) pivot.z = park->groundNear(pivot.xy, pivot.z);
  applyPivot();
 }
 void overview() {
  glance = {};
  flight.active = flight.orbiting = follow.active = false;
  pivot = F3{-15, 37, 1}; distance = 420; az = -35.6f; el = -54.f; applyPivot();
 }

 // ---- Pilot::flyTo ----
 void flyTo(F2 world, GuideKind kind, const std::string& label, bool orbit) {
  glance = {}; follow.active = false;
  float slant = 70, pitch = 30, lift = 3;
  switch (kind) {
   // 游览机位：比导航高得多，能看到景点和周边（原来 70 m / 30° 偏低）
   case GuideKind::Spot: slant = 100; pitch = 38; lift = 3; break;
   case GuideKind::Zone: slant = 250; pitch = 48; lift = 0; break;
   case GuideKind::Gate: slant = 110; pitch = 34; lift = 2; break;
   case GuideKind::Free: slant = 140; pitch = 42; lift = 0; break;
   case GuideKind::Overview: slant = 260; pitch = 60; lift = 0; break;
   case GuideKind::Close: slant = 15; pitch = 20; lift = 1; break;
  }
  F3 from = position;
  bool wide = kind == GuideKind::Zone || kind == GuideKind::Free || kind == GuideKind::Overview;
  F3 focus{world.x, world.y, (wide ? park->groundBelow(world, 12.f) : park->groundAt(world)) + lift};
  F3 lo = lowerLimit + F3{1.5f, 1.5f, 0}, hi = upperLimit - F3{1.5f, 1.5f, 2.f};
  bool outside = focus.x < lo.x || focus.y < lo.y || focus.x > hi.x || focus.y > hi.y;
  if (outside) { slant = std::max(slant, 140.f); pitch = std::max(pitch, 35.f); }
  F3 toward = hv(focus - from);
  float heading = az;
  if (kind == GuideKind::Overview) heading = -35.6f;
  else if (simd_length(toward) > 12.f) heading = atan2f(toward.x, toward.y) / rad;
  F3 dir{sinf(heading * rad), cosf(heading * rad), 0};
  F3 end = focus - dir * (slant * cosf(pitch * rad)) + v3(slant * sinf(pitch * rad));
  // 手机版：区外目标也允许飞过去（园外只有粗模，抬高看全貌），范围放宽到全园
  F3 wideLo{-700, -700, .5f}, wideHi{700, 700, 400};
  end = simd_clamp(end, wideLo, wideHi);
  end.z = std::max(end.z, park->top(end.xy) + 3.f);
  for (int i = 0; i < 80 && park->top(end.xy) + 1.f > end.z; i++) end.z += 2.f;
  float dist = simd_distance(from, end);
  F3 mid = (from + end) * .5f;
  mid.z = std::min(wideHi.z, std::max(from.z, end.z) + std::min(90.f, .3f * dist));
  flight.active = true; flight.orbiting = false; flight.orbitAfter = orbit;
  flight.t = 0; flight.duration = 1.5f + 3.f * sat(sqrtf(dist / 450.f));
  flight.a = from; flight.b = mid; flight.c = end; flight.focus = focus;
  flight.az0 = az; flight.el0 = el; flight.turn = 0;
  flight.label = label.empty() ? std::string("目标") : label;
  userDriven = false;
  say("飞往 " + flight.label, flight.duration + .4f);
 }
 // 导航跟随：镜头在行人身后上方（Pilot::followTo）
 void followTo(F2 xy, float heading, float turnInMeters = 1e9f, float pavement = NAN) {
  if (!follow.active) { flight.active = flight.orbiting = false; follow.baseAz = az; follow.baseEl = el; }
  follow.active = true; follow.heading = heading; follow.turnIn = turnInMeters; userDriven = false;
  follow.target = F3{xy.x, xy.y, park->walkHeight(xy, follow.target.z > 0 ? follow.target.z : -1.f, pavement)};
 }
 void say(const std::string& s, float life) { note = s; noteLife = life; }
 void aimAt(F3 eye, float w) {
  F3 d = flight.focus - eye; float h = simd_length(hv(d));
  float azT = h > .01f ? atan2f(d.x, d.y) / rad : az, elT = atan2f(d.z, std::max(h, .01f)) / rad;
  flight.turn += std::remainder(azT - flight.az0 - flight.turn, 360.f);
  az = std::remainder(flight.az0 + flight.turn * w, 360.f);
  el = std::clamp(flight.el0 + (elT - flight.el0) * w, -89.f, 89.f);
 }
 void update(float dt) {
  if (follow.active) glance.tick(std::max(0.f, dt));
  dt = std::clamp(dt, .0001f, .137f);
  noteLife -= dt;
  if (follow.active) {
   float h = follow.heading * rad; F3 dir{sinf(h), cosf(h), 0};
   F3 t = follow.target;
   bool core = t.x >= lowerLimit.x && t.x <= upperLimit.x && t.y >= lowerLimit.y && t.y <= upperLimit.y;
   // 三档（身后距离、离地高度、看向前方多远）：贴近像人跟在身后，标准能看清前面几十米的路，抬高接近原来的视角
   // 第一人称：人眼 1.6 m，站在人的位置看前方 14 m 路面（往下约 7°），和走路时看到的一样
   const float B[4] = {0.f, 7.f, 13.f, 26.f}, U[4] = {1.6f, 3.2f, 6.5f, 17.f}, A[4] = {14.f, 14.f, 16.f, 9.f};
   float lv = std::clamp(followLevel, 0.f, 3.f); int i0 = std::min(2, int(lv)); float fr = lv - float(i0);
   float third = sat(lv);   // 第一人称 → 贴近之间，路口抬高、粗模区抬高、视线抬高逐渐生效
   float back = B[i0] + (B[i0 + 1] - B[i0]) * fr, up = U[i0] + (U[i0 + 1] - U[i0]) * fr, ahead = A[i0] + (A[i0 + 1] - A[i0]) * fr;
   // 快到路口 / 终点（40 m → 15 m）逐渐抬高拉远，看清怎么拐；过了路口自动落回
   float m = follow.turnIn / 1.062f;   // 米 → 引擎单位
   float turnK = sat((40.f - m) / 25.f) * (m > 1.5f ? 1.f : 0.f);
   back += 6.f * turnK * third; up += 6.f * turnK * third;
   if (!core) { back *= 1.f + .4f * third; up *= 1.f + .6f * third; }   // 精细区外只有粗模，抬高一点
   F3 eyeAt = t + F3{0, 0, 1.6f};
   F3 want = t - dir * back + F3{0, 0, up};
   // 第一人称贴地走（廊下、树下不能拿顶面当地面），其他档不低于顶面 2.5 m
   want.z = third < 1.f ? std::max(want.z, t.z + U[0]) : std::max(want.z, park->top(want.xy) + 2.5f);
   // 视线被楼挡住：沿「人 → 镜头」取样，哪里楼顶高过视线就把镜头抬到刚好越过（离人 3 m 内不算：人在廊下时看见的是廊顶）
   float need = 0;
   for (int k = 3; k <= 12; k++) {
    float u = float(k) / 12.f; F3 p = eyeAt + (want - eyeAt) * u;
    if (simd_length(hv(p - eyeAt)) < 3.f) continue;
    float over = park->top(p.xy) + 1.f - p.z;
    if (over > 0) need = std::max(need, over / u);
   }
   want.z += std::min(need, 40.f) * third;
   float k = 1.f - expf(-dt * (2.2f + 4.f * (1.f - third)));   // 第一人称跟得更紧，不然像被人拖着走
   position += (want - position) * k;
   // 在人眼档位锁定步行线上已经过避障的水平位置，保留朝向、眼高的阻尼。
   // 捏合过渡时连续释放约束，避免相机横切弯道或在切换时弹跳。
   float tether=1.f-smoother(sat(third*2.f));
   position.xy+=(t.xy-position.xy)*tether;
   // 上桥时眼高跟上坡度，向前看一小段，过拱顶时自然低头。环顾仍在此基础上叠加。
   float incline = 0;
   if (tether > 0.f) {
    float here = Park::archDeck(t.xy), next = Park::archDeck(t.xy + dir.xy*3.f);
    if (std::isfinite(here))
     position.z = std::max(position.z, here + 1.58f*tether);
    if (std::isfinite(here) || std::isfinite(next)) {
     float dz = (std::isfinite(next) ? next : 1.668f) - (std::isfinite(here) ? here : 1.668f);
     incline = .68f * tether * atan2f(dz,3.f) / rad;
    }
   }
   if (third >= 1.f || simd_length(want - position) > 4.f) position.z = std::max(position.z, park->top(position.xy) + 1.5f);   // 落到第一人称的途中、换档 / 拐弯时镜头移动途中也不穿进屋顶
   F3 look = follow.target + dir * ahead - position;
   float azT = atan2f(look.x, look.y) / rad, elT = atan2f(look.z, std::max(simd_length(hv(look)), .01f)) / rad;
   elT += incline;
   auto& a = follow.baseAz; auto& e = follow.baseEl;
   a = std::remainder(a + std::remainder(azT - a, 360.f) * k, 360.f);
   e = std::clamp(e + (elT - e) * k, -89.f, 89.f);
   az = std::remainder(a + glance.offset.x, 360.f);
   el = std::clamp(e + glance.offset.y, -89.f, 89.f);
  } else if (flight.active) {
   flight.t += dt;
   float s = sat(flight.t / flight.duration);
   F3 p = bezier(flight.a, flight.b, flight.c, smoother(s));
   p.z = std::max(p.z, park->top(p.xy) + 1.5f);
   position = p;
   aimAt(p, smoother(s / .8f));
   if (s >= 1.f) {
    flight.active = false; position = flight.c; say(flight.label, 3.f);
    if (flight.orbitAfter) {
     F3 off = hv(flight.c - flight.focus);
     flight.orbiting = true; flight.clock = 0; flight.radius = std::max(4.f, simd_length(off));
     flight.spin = atan2f(off.x, off.y) / rad; flight.height = flight.c.z;
    } else syncFromPose();
   }
  } else if (flight.orbiting) {
   flight.clock += dt;
   flight.spin = std::remainder(flight.spin + dt * 3.f * smoother(flight.clock / 3.f), 360.f);
   F3 p = flight.focus + F3{sinf(flight.spin * rad), cosf(flight.spin * rad), 0} * flight.radius;
   flight.height = std::max(flight.height, park->top(p.xy) + 2.5f);
   p.z = flight.height; position = p;
   aimAt(p, 1.f);
  }
 }
};
}
