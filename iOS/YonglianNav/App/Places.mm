#include "Places.h"
#include <cmath>
#include <algorithm>

namespace pl {
NSString* tabName(int t) { return @[@"景点打卡", @"住宿", @"水世界", @"餐饮/购物", @"游客中心", @"卫生间"][t]; }
NSString* tabSymbol(int t) { return @[@"camera.viewfinder", @"bed.double.fill", @"drop.fill", @"fork.knife", @"person.2.fill", @"figure.dress.line.vertical.figure"][t]; }

static NSString* text(id v) { return [v isKindOfClass:NSString.class] ? v : nil; }
static bool pair(id v, simd_double2* out) {
 if (![v isKindOfClass:NSArray.class] || [v count] < 2) return false;
 *out = simd_make_double2([v[0] doubleValue], [v[1] doubleValue]); return true;
}

int Places::find(NSString* name) const {
 if (!name) return -1;
 static NSDictionary* alias = @{@"木楝花下": @"牛岛", @"萌萌小兽岛": @"牛岛", @"萌宠乐园": @"肥米粒/萌宠乐园", @"永联水世界": @"水上乐园", @"无动力乐园": @"无动力设施"};
 NSString* n = alias[name] ?: name;
 int best = -1;
 for (int i = 0; i < int(spots.size()); i++)
  if ([spots[i].name isEqual:n]) { if (best < 0 || (spots[i].core && !spots[best].core)) best = i; }  // 重名时优先已建区
 return best;
}
bool Places::inTab(int i, int t) const {
 auto& p = spots[i];
 switch (t) {
  case Scenic: return [p.kind isEqual:@"景点"] && ![p.zone isEqual:@"水上乐园"];
  case Stay: return [p.kind isEqual:@"营地"];
  case Water: return [p.zone isEqual:@"水上乐园"] && ![p.kind isEqual:@"分区"];
  case Food: return [p.kind isEqual:@"餐饮"] || [p.name hasSuffix:@"餐厅"];
  case Visitor: return [p.kind isEqual:@"大门"] || [p.kind isEqual:@"停车场"];
  case Toilet: return [p.kind isEqual:@"公共卫生间"];
 }
 return false;
}

bool Places::load(NSString* dir, NSString** problem) {
 NSData* raw = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"guide/points.json"]];
 if (!raw) { *problem = @"缺少 guide/points.json"; return false; }
 NSDictionary* js = [NSJSONSerialization JSONObjectWithData:raw options:0 error:nil];
 NSArray* A = js[@"guideToWorld"];
 guideToWorld = {[A[0][0] doubleValue], [A[0][1] doubleValue], [A[0][2] doubleValue], [A[1][0] doubleValue], [A[1][1] doubleValue], [A[1][2] doubleValue]};
 std::vector<simd_double2> ll, ww;
 for (NSDictionary* p in js[@"points"]) {
  Spot s;
  s.ident = text(p[@"id"]) ?: @""; s.zone = text(p[@"zone"]); s.name = text(p[@"name"]) ?: @""; s.kind = text(p[@"kind"]) ?: @"景点"; s.desc = text(p[@"desc"]);
  if ([p[@"num"] isKindOfClass:NSNumber.class]) s.num = [p[@"num"] intValue];
  s.guide = simd_make_double2([p[@"x"] doubleValue], [p[@"y"] doubleValue]);
  if (!pair(p[@"world"], &s.world)) s.world = guideToWorld(s.guide);
  s.core = [p[@"core"] boolValue];
  simd_double2 g;
  if (pair(p[@"wgs84"], &g)) { s.geo = true; s.lng = g.x; s.lat = g.y; ll.push_back(g); ww.push_back(s.world); }
  spots.push_back(s);
 }
 geo = gn::fit(ll, ww, wgsToWorld);
 if (geo) worldToWgs = wgsToWorld.inv();

 // 小程序清单（与 i永联 小程序地图页同序）
 NSData* lr = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"miniapp/清单.json"]];
 NSArray* list = lr ? [NSJSONSerialization JSONObjectWithData:lr options:0 error:nil] : @[];
 std::vector<bool> listed(spots.size(), false);
 for (NSDictionary* x in list) {
  NSString* cat = x[@"cat"];
  int t = [@[@"景点打卡", @"住宿", @"水世界", @"餐饮/购物", @"游客中心", @"卫生间"] indexOfObject:cat];
  if (t < 0 || t >= TabCount || t == Toilet) continue;  // 卫生间按点位表逐个列出、按距离排序
  Entry e; e.name = x[@"name"]; e.tags = x[@"tags"] ?: @[];
  NSString* th = x[@"thumb"];
  if (th) e.thumb = [UIImage imageWithContentsOfFile:[dir stringByAppendingFormat:@"/miniapp/thumbs/%@", th]];
  e.spot = find(x[@"spot"] ?: e.name);
  if (e.spot >= 0) { listed[e.spot] = true; e.sub = placeOf(spots[e.spot]); }
  else e.sub = @"位置待补充（点位表里还没有）";
  tabs[t].push_back(e);
 }
 // 点位表补全：先已建区（有实景模型），再其他
 for (int pass = 0; pass < 2; pass++)
  for (int i = 0; i < int(spots.size()); i++) {
   if (listed[i] || spots[i].core != (pass == 0)) continue;
   for (int t = 0; t < TabCount; t++) if (inTab(i, t)) {
    Entry e; e.name = spots[i].name; e.sub = placeOf(spots[i]); e.tags = spots[i].core ? @[@"3D 实景"] : @[@"待航拍"]; e.spot = i;
    tabs[t].push_back(e);
   }
  }
 return true;
}

// 推荐游线：导览图上的红色步行游线（导览图路线原始.json，按文件顺序首尾相接）+ 已建区实景精华线
void Places::buildRoutes(NSString* dir, const yl::NavSession& nav) {
 routes.clear();
 NSData* raw = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"guide/routes.json"]];
 NSArray* segs = raw ? [NSJSONSerialization JSONObjectWithData:raw options:0 error:nil] : @[];
 Route walk; walk.name = @"导览图推荐游线"; walk.note = @"按园区导览图上的红色步行游线，环园一圈"; walk.walk = true;
 for (NSDictionary* s in segs) {
  if (![s[@"kind"] isEqual:@"步行"]) continue;
  NSArray* P = s[@"points"];
  simd_double2 a = simd_make_double2([P[0][0] doubleValue], [P[0][1] doubleValue]), b = simd_make_double2([P.lastObject[0] doubleValue], [P.lastObject[1] doubleValue]);
  if (simd_length(b - a) < 40 && a.x > 900) continue;  // 图例里的示意线段
  for (NSArray* q in P) { auto w = guideToWorld(simd_make_double2([q[0] doubleValue], [q[1] doubleValue])); walk.line.push_back(simd_make_float2(float(w.x), float(w.y))); }
 }
 // 沿线经过的景点（离线 12 m 内），按沿线位置排序
 if (walk.line.size() > 1) {
  std::vector<float> cum{0};
  for (size_t i = 1; i < walk.line.size(); i++) cum.push_back(cum.back() + simd_length(walk.line[i] - walk.line[i - 1]));
  std::vector<std::pair<float, int>> hits;
  for (int k = 0; k < int(spots.size()); k++) {
   auto& p = spots[k]; if (!scenic(p) && ![p.kind isEqual:@"大门"]) continue;
   simd_float2 q = simd_make_float2(float(p.world.x), float(p.world.y));
   float best = 1e9f, at = 0;
   for (size_t i = 0; i + 1 < walk.line.size(); i++) {
    simd_float2 a = walk.line[i], d = walk.line[i + 1] - a; float L2 = simd_length_squared(d);
    float t = L2 > 0 ? std::clamp(simd_dot(q - a, d) / L2, 0.f, 1.f) : 0;
    float dd = simd_length(q - (a + d * t)); if (dd < best) { best = dd; at = cum[i] + t * sqrtf(L2); }
   }
   if (best < 12 / 1.062f) hits.push_back({at, k});
  }
  std::sort(hits.begin(), hits.end());
  for (auto& h : hits) walk.stops.push_back(h.second);
  walk.meters = cum.back() * gn::MeterPerUnit;
  routes.push_back(walk);
 }
 // 已建区实景精华线：北门进，农家乐园、牛岛、游乐区，西门出（全在 3D 实景区内）
 Route core; core.name = @"实景精华线"; core.note = @"全程在已航拍建模的区域，适合 3D 导览体验"; core.walk = true;
 for (NSString* n in @[@"北门", @"稻田餐厅", @"农家小院", @"牛岛", @"摩天轮", @"旋转木马", @"海盗船", @"飓风飞椅", @"孔雀园", @"白鹿园", @"西门"]) {
  int k = find(n); if (k >= 0) core.stops.push_back(k);
 }
 for (size_t i = 0; i + 1 < core.stops.size(); i++) {
  auto& a = spots[core.stops[i]]; auto& b = spots[core.stops[i + 1]];
  auto seg = nav.plan(a.world, b.world);
  for (size_t j = (i ? 1 : 0); j < seg.size(); j++) core.line.push_back(seg[j]);
 }
 for (size_t i = 1; i < core.line.size(); i++) core.meters += simd_length(core.line[i] - core.line[i - 1]) * gn::MeterPerUnit;
 if (core.stops.size() > 1) routes.insert(routes.begin(), core);
}

// 公开的 GCJ-02 加偏算法
static double tLat(double x, double y) {
 double r = -100 + 2 * x + 3 * y + .2 * y * y + .1 * x * y + .2 * sqrt(fabs(x));
 r += (20 * sin(6 * x * M_PI) + 20 * sin(2 * x * M_PI)) * 2 / 3; r += (20 * sin(y * M_PI) + 40 * sin(y / 3 * M_PI)) * 2 / 3;
 r += (160 * sin(y / 12 * M_PI) + 320 * sin(y * M_PI / 30)) * 2 / 3; return r;
}
static double tLng(double x, double y) {
 double r = 300 + x + 2 * y + .1 * x * x + .1 * x * y + .1 * sqrt(fabs(x));
 r += (20 * sin(6 * x * M_PI) + 20 * sin(2 * x * M_PI)) * 2 / 3; r += (20 * sin(x * M_PI) + 40 * sin(x / 3 * M_PI)) * 2 / 3;
 r += (150 * sin(x / 12 * M_PI) + 300 * sin(x / 30 * M_PI)) * 2 / 3; return r;
}
simd_double2 wgsToGcj(simd_double2 w) {
 const double a = 6378245.0, ee = 0.00669342162296594323;
 double dLat = tLat(w.x - 105, w.y - 35), dLng = tLng(w.x - 105, w.y - 35);
 double rad = w.y / 180 * M_PI, m = sin(rad); m = 1 - ee * m * m; double s = sqrt(m);
 dLat = (dLat * 180) / ((a * (1 - ee)) / (m * s) * M_PI); dLng = (dLng * 180) / (a / s * cos(rad) * M_PI);
 return simd_make_double2(w.x + dLng, w.y + dLat);
}
}
