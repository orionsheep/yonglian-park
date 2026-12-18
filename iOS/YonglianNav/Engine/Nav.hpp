#include "CrowdDemo.hpp"
// 导航与客流。寻路、地图匹配、模拟步行照搬 engine/src/GuideNav.hpp（gn::Grid、GNService），去掉 AppKit 依赖；
// 定位改为 Core Location 直接喂入（见 App/MainViewController.mm 的定位部分），另加逐段转向提示（小程序「到这去」交给外部地图做的部分，这里园内自己做）。
#pragma once
#include "../../../engine/src/ParkRoadGrid.hpp"
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <CoreGraphics/CoreGraphics.h>
#import <QuartzCore/QuartzCore.h>
#include <simd/simd.h>
#include <vector>
#include <queue>
#include <cmath>
#include <algorithm>
#include <memory>
#include <string>
#include <functional>
#include <unordered_map>

namespace gn {
constexpr double MeterPerUnit = 1.062;  // 引擎单位 -> 米（geo.json D距离校验）

// ---------- 仿射与坐标换算（engine/src/GuideMap.hpp gm::Affine / gm::fit） ----------
struct Affine {
 double a = 1, b = 0, c = 0, d = 0, e = 1, f = 0;
 simd_double2 operator()(simd_double2 p) const { return simd_make_double2(a * p.x + b * p.y + c, d * p.x + e * p.y + f); }
 simd_double2 lin(simd_double2 p) const { return simd_make_double2(a * p.x + b * p.y, d * p.x + e * p.y); }
 double det() const { return a * e - b * d; }
 Affine inv() const { double k = 1 / det(); Affine r; r.a = e * k; r.b = -b * k; r.d = -d * k; r.e = a * k; r.c = -(r.a * c + r.b * f); r.f = -(r.d * c + r.e * f); return r; }
};
inline bool fit(const std::vector<simd_double2>& src, const std::vector<simd_double2>& dst, Affine& out) {
 size_t n = src.size(); if (n < 3 || dst.size() != n) return false;
 simd_double2 ms = 0, md = 0;
 for (size_t i = 0; i < n; i++) { ms += src[i]; md += dst[i]; }
 ms /= double(n); md /= double(n);
 double sxx = 0, sxy = 0, syy = 0, ux = 0, uy = 0, vx = 0, vy = 0;
 for (size_t i = 0; i < n; i++) { auto p = src[i] - ms, q = dst[i] - md; sxx += p.x * p.x; sxy += p.x * p.y; syy += p.y * p.y; ux += q.x * p.x; uy += q.x * p.y; vx += q.y * p.x; vy += q.y * p.y; }
 double D = sxx * syy - sxy * sxy;
 if (!(D > 1e-12 * sxx * syy)) return false;
 out.a = (ux * syy - uy * sxy) / D; out.b = (uy * sxx - ux * sxy) / D;
 out.d = (vx * syy - vy * sxy) / D; out.e = (vy * sxx - vx * sxy) / D;
 out.c = md.x - out.a * ms.x - out.b * ms.y; out.f = md.y - out.d * ms.x - out.e * ms.y;
 return true;
}

// ---------- 路面勘测（转换器离线做，照 engine/src/Pilot.hpp surveyGround）：每格类别与路面高度 ----------
// 1 铺装 / 桥面 / 栈道，2 草坪，3 建筑设施，4 水面，5 底色地面（parkGrass：模型没细分，有没有路看导览图），6 花坛田地泥滩，7 屋檐廊顶下贴着露天路的通道，0 模型没有信息（重建区外、占位地面）
struct Survey {
 float x0 = 0, y0 = 0, cell = .5f; int w = 0, h = 0;
 std::vector<uint8_t> cls; std::vector<__fp16> z;
 bool load(NSString* dir) {
  NSData* j = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"survey.json"]];
  NSData* b = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"survey.bin"]];
  if (!j || !b) return false;
  NSDictionary* m = [NSJSONSerialization JSONObjectWithData:j options:0 error:nil];
  x0 = [m[@"x0"] floatValue]; y0 = [m[@"y0"] floatValue]; cell = [m[@"cell"] floatValue]; w = [m[@"w"] intValue]; h = [m[@"h"] intValue];
  size_t n = size_t(w) * h; if (b.length != n * 3) return false;
  cls.assign((const uint8_t*)b.bytes, (const uint8_t*)b.bytes + n);
  z.resize(n); memcpy(z.data(), (const uint8_t*)b.bytes + n, n * 2);
  return true;
 }
 // 该点所在格的类别（0 = 范围外或没打到）与路面高度
 int at(simd_float2 p, float* zz = nullptr) const {
  int x = int(std::floor((p.x - x0) / cell)), y = int(std::floor((p.y - y0) / cell));
  if (x < 0 || y < 0 || x >= w || y >= h) return 0;
  size_t i = size_t(y) * w + x;
  if (zz) *zz = float(z[i]);
  return cls[i];
 }
};



// ---------- 客流（GuideNav.hpp 的统计点与模拟器） ----------
struct Hotspot { const char* name; float radiusM; int capacity; };
inline const std::vector<Hotspot>& hotspots() {
 static std::vector<Hotspot> h = {
  {"北门", 26, 260}, {"西门", 22, 160}, {"东门", 22, 140}, {"南门", 22, 120},
  {"摩天轮", 20, 120}, {"旋转木马", 15, 80}, {"海盗船", 15, 90}, {"碰碰车", 14, 70}, {"鬼城", 14, 60},
  {"海狮表演场", 30, 300}, {"动物表演场", 28, 260}, {"小浣熊餐厅", 16, 120}, {"稻田餐厅", 16, 120},
  {"海浪池", 38, 400}, {"漂流河", 30, 220}, {"儿童水寨", 24, 160}, {"嘟嘟小火车", 16, 80},
  {"萌兔", 14, 70}, {"永联戏楼", 20, 150}, {"马场", 26, 90},
 };
 return h;
}
inline int levelIndex(float level) { return std::clamp(int(level * 5), 0, 4); }
inline NSString* levelName(float level) { return @[@"空闲", @"较空", @"适中", @"较挤", @"拥挤"][levelIndex(level)]; }
}  // namespace gn

namespace yl {
// 渲染与导航之间的共享状态（全在主线程：MTKView 在主线程出帧）
struct NavLink {
 std::vector<simd_float2> route; unsigned routeVersion = 0; float routeDone = 0;
 bool meOn = false; simd_float2 me{0, 0}; float meHeading = 0, meAccuracy = 8;
 struct Crowd { simd_float2 xy; float radius, level; int count; int mark = -1; };
 std::vector<Crowd> crowd; unsigned crowdVersion = 0; bool crowdOn = false;
 // 园里的人（摄像头识别接入前由园路游客模拟代替）：heading 为行走方位（弧度，x 轴起逆时针），level 为身边拥挤度 0..1，z 为脚下地面
 struct Person { simd_float2 xy; float heading, level; int hot; float z; };
 std::vector<Person> people; unsigned peopleVersion = 0;
 bool follow = false;
 float pavement(simd_float2 xy) const {
  float z=NAN;
  int cls = survey ? survey->at(xy, &z) : 0;
  return cls == 1 || cls == 7 ? z : NAN;
 }
 const gn::Survey* survey = nullptr;   // 路面勘测（有则路线贴模型里的真实路面）
};

// 转向提示
struct Maneuver { float at; int turn; };  // at：沿线位置（引擎单位）；turn：-2 左后、-1 左、0 直行、1 右、2 右后、9 到达

struct NavSession {
 NavLink* link = nullptr;
 gn::Grid grid; bool gridOK = false; double gscale = .5;
 gn::Survey survey; bool surveyOK = false;
 // 有勘测时改用 0.5 单位的世界网格寻路（与勘测格同一格子，路线在真实路面的正中）；否则用导览图网格（约 1.19 单位，与导览图像素对齐）
 bool fine = false; float fx0 = 0, fy0 = 0, fcell = .5f;
 gn::Affine guideToWorld, worldToGuide, wgsToWorld, worldToWgs; bool geo = false;
 std::vector<simd_float2> route; std::vector<float> cum; std::vector<Maneuver> turns;
 bool navigating = false, simulated = false, arrived = false;
 double walked = 0, lastTick = 0, speed = 1.35 / gn::MeterPerUnit * 3;  // 模拟步行 1.35 m/s，演示 3 倍速
 float heading = 0; std::string targetName;
 simd_float2 target{0, 0};
 // 定位（Core Location）
 bool gpsLive = false; simd_float2 gpsWorld{0, 0}; float gpsAcc = 8, gpsHeading = 0; double gpsAt = 0;
 int reroutes = 0; double lastSearchMs = 0;

 bool load(NSString* guideDir) {
  gridOK = grid.load([guideDir stringByAppendingPathComponent:@"nav_cost.png"]);
  NSData* meta = [NSData dataWithContentsOfFile:[guideDir stringByAppendingPathComponent:@"nav_meta.json"]];
  if (meta) { NSDictionary* m = [NSJSONSerialization JSONObjectWithData:meta options:0 error:nil]; if (m[@"scale"]) gscale = [m[@"scale"] doubleValue]; }
  grid.scale = gscale;
 if(gridOK)grid.trunk.build(grid.w,grid.h,float(.63/gscale),[this](simd_double2 p){return p*gscale;});
  return gridOK;
 }
 // 模型勘测 + 导览图合成 0.5 单位世界网格的通行代价（模型里有的听模型，模型没细分的听导览图）：
 //  铺装 1（离路沿 1 格 3、2 格 2：走路中间，导览图的路同样）；屋檐 / 廊顶下贴着露天路的通道 4；花坛田地 60；建筑设施 60（筛选后禁行）；水面不可走；
 //  草坪 / 底色地面 / 无模型信息：导览图的园路、广场照用（模型漏建的路）；但离真实铺装 10 单位内的导览图园路记 8（导览图和模型错位几米，
 //  真路通的时候不走旁边草上那条影子路，真路断头时仍能沿它接上）；
 //  导览图草坪 / 树丛 / 屋顶在底色地面上记 25 / 25 / 40，只有导览图的地方记 25 / 40 / 60。须在 guideToWorld 设好之后调用
 void applySurvey(NSString* guideDir) {
  if (!gridOK || !(surveyOK = survey.load(guideDir))) { if(gridOK)grid.prepareGuide(); printf("导航：没有路面勘测，沿用导览图代价\n"); return; }
  const gn::Survey& S = survey; const gn::Grid G = grid;  // 导览图原始代价
  int W = S.w, H = S.h; size_t N = size_t(W) * H;
  std::vector<uint8_t> cost(N, 0), guidePath(N, 0), eave(N, 0);
  int paved = 0, fromGuide = 0;
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
   size_t i = size_t(y) * W + x; int k = S.cls[i];
   uint8_t c = 0;
   if (k == 1) { c = 1; paved++; }
   else if (k == 6) c = 60;   // 花坛、田、泥滩：和建筑一样，没别的路才穿
   else if (k == 7) c = 4;   // 檐下通道：能走，但露天的路优先
   else if (k == 3) {   // 建筑设施；导览图在这里画着路的记下来（勘测没认出来的檐下通道，下面再看离真路多远）
    c = 60;
    auto gw = worldToGuide(simd_make_double2(S.x0 + (x + .5) * S.cell, S.y0 + (y + .5) * S.cell)) * gscale;
    int g = G.at(int(std::floor(gw.x)), int(std::floor(gw.y))); eave[i] = g == 1 || g == 2;
   }
   else if (k == 4) c = 0;
   else {   // 草坪、底色地面、无模型信息：导览图上是路就按路（模型漏建的路，如阳光草坪东边的主游线）
    auto gw = worldToGuide(simd_make_double2(S.x0 + (x + .5) * S.cell, S.y0 + (y + .5) * S.cell)) * gscale;
    int g = G.at(int(std::floor(gw.x)), int(std::floor(gw.y)));
    if (g == 1 || g == 2) { c = uint8_t(g); guidePath[i] = 1; fromGuide++; }
    else if (k == 2 || k == 5) c = g == 40 ? 40 : 25;   // 模型说这里是地面：导览图的「水面 / 园外」也按草地算
    else c = g == 8 ? 25 : g == 20 ? 40 : g == 40 ? 60 : uint8_t(g);   // 只有导览图：草坪、树丛也比照模型区加价
   }
   cost[i] = c;
  }
  // 到「非铺装」的距离（路沿加价）与到真实铺装的距离（影子路加价），都用 8 邻域倒角距离（格）
  auto chamfer = [&](std::vector<float>& d) {
   for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { size_t i = size_t(y) * W + x; float& v = d[i];
    if (x > 0) v = std::min(v, d[i - 1] + 1); if (y > 0) { v = std::min(v, d[i - W] + 1); if (x > 0) v = std::min(v, d[i - W - 1] + 1.4142f); if (x + 1 < W) v = std::min(v, d[i - W + 1] + 1.4142f); } }
   for (int y = H - 1; y >= 0; y--) for (int x = W - 1; x >= 0; x--) { size_t i = size_t(y) * W + x; float& v = d[i];
    if (x + 1 < W) v = std::min(v, d[i + 1] + 1); if (y + 1 < H) { v = std::min(v, d[i + W] + 1); if (x + 1 < W) v = std::min(v, d[i + W + 1] + 1.4142f); if (x > 0) v = std::min(v, d[i + W - 1] + 1.4142f); } }
  };
  std::vector<float> toEdge(N), toPaved(N);
  for (size_t i = 0; i < N; i++) toPaved[i] = S.cls[i] == 1 ? 0 : 1e9f;
  chamfer(toPaved);
  int shadow = 0;
  // 影子路：导览图和模型错位可达 8 单位（阳光草坪东边那条主游线），10 单位内与真路平行的导览图路就是同一条路的错位副本，记 8——
  // 真路通的时候绝不走它，真路断头（模型漏建）时仍能沿它接上
  for (size_t i = 0; i < N; i++) if (guidePath[i] && toPaved[i] * S.cell <= 10) { cost[i] = 8; shadow++; }
  // 屋檐下的通道：俯视勘测看到的是屋顶，但导览图在这里画着路、旁边 4 单位内就是真路面 → 按可走（代价 4）
  // 不再采用：导览图在楼上画了路，就当屋檐下能走——北门的路其实一头撞进大楼的墙。只认勘测找到了「顶下面有地面」的檐下通道（类别 7）
  int eaves = 0;
  for (size_t i = 0; i < N; i++) if (S.cls[i] == 7) eaves++;
  // 路沿加价（模型的路和导览图的路都加）：离路边 1 格 3、2 格 2，路线走路中间，平滑后也不擦到路边草地
  for (size_t i = 0; i < N; i++) toEdge[i] = cost[i] == 1 || cost[i] == 2 ? 1e9f : 0;
  chamfer(toEdge);
  for (size_t i = 0; i < N; i++) if (cost[i] == 1 || cost[i] == 2) cost[i] = std::max<uint8_t>(cost[i], toEdge[i] <= 1.5f ? 3 : toEdge[i] <= 2.5f ? 2 : 1);
  grid.w = W; grid.h = H; grid.cost.swap(cost);
  grid.surveyed=true;
  grid.trunk.build(W,H,float(S.cell*gn::MeterPerUnit),[&](simd_double2 p){
   return (guideToWorld(p)-simd_make_double2(S.x0,S.y0))/double(S.cell);
  });
  for(size_t i=0;i<N;i++)toEdge[i]=grid.cost[i]&&grid.cost[i]<=8?0:1e9f;
  chamfer(toEdge);
  // Limit uncertain guide pixels to the road fringe. Surveyed buildings
  // and planting beds stay closed. An inferred passage under an eave
  // has already been classified separately above.
  for(size_t i=0;i<N;i++){
   auto& c=grid.cost[i];
   if(c>8 && ((c>=40 && S.cls[i]) || toEdge[i]*S.cell>((!S.cls[i] && c==25)?1.21f:1.f)))c=0;
  }
  // 离墙、离水留身位：人走在路中间，第一人称不贴着墙皮。离建筑设施 / 水面一格内（≤ 0.5 单位）代价至少 24（没别的路才贴着走），两格内至少 6
  {
   std::vector<float> toWall(N);
   for (size_t i = 0; i < N; i++) toWall[i] = S.cls[i] == 3 || S.cls[i] == 4 ? 0 : 1e9f;
   chamfer(toWall);
   int hug = 0;
   for (size_t i = 0; i < N; i++) { auto& c = grid.cost[i]; if (!c || S.cls[i] == 7) continue;
    if (toWall[i] <= 1.01f) { c = std::max<uint8_t>(c, 24); hug++; } else if (toWall[i] <= 2.01f) c = std::max<uint8_t>(c, 6); }
   printf("导航：贴墙 / 贴水一格内的可走格 %d 个加价\n", hug);
  }
  // 低枝和树干来自本机三维网格，覆盖导览图误标为园路的区域。
  NSData* veg=[NSData dataWithContentsOfFile:[guideDir stringByAppendingPathComponent:@"vegetation.bin"]];
  if(veg.length==N){
   auto v=(const uint8_t*)veg.bytes;
   std::vector<float> gap(N);
   for(size_t i=0;i<N;i++)gap[i]=((v[i]&192)||(v[i]&63)>=8)?0.f:1e6f;
   chamfer(gap);
   for(size_t i=0;i<N;i++){
    auto& c=grid.cost[i];if(!c)continue;
    // Distinguish the non-road fringe (25+) from narrow surveyed pavement.
    // Don't dodge a branch by cutting across a field.
    if(c>=25)c=155;
    if(v[i]&128)c=0;
    else if(gap[i]==0)c=std::max<uint8_t>(c,(v[i]&64)?((v[i]&63)>=12?140:50):24);
    else if(gap[i]<1.45f)c=std::max<uint8_t>(c,9);
    else if(gap[i]<2.5f)c=std::max<uint8_t>(c,3);
   }
  }
  // 牛岛桥西的围栏、施工房和堆料，顶面下有地板也不能当作穿堂。按移动版模型的世界坐标留出通行间距。
  for (int j=std::max(0,int(( -2.f-S.y0)/S.cell)); j<H && S.y0+j*S.cell<27; ++j)
   for (int i=std::max(0,int((-19.f-S.x0)/S.cell)); i<W && S.x0+i*S.cell<0; ++i) {
    float x=S.x0+(i+.5f)*S.cell, y=S.y0+(j+.5f)*S.cell;
    bool fence=x>=-10.5f && x<=-4.5f && y>=2.1f && y<=3.8f;
    bool works=(x>=-13.5f && x<=-6.f && y>=2.f && y<=7.6f)
            || (x>=-15.8f && x<=-7.f && y>=6.f && y<=14.8f)
            || (x>=-18.f && x<=-10.8f && y>=13.f && y<=26.5f);
    bool supplies=(x>=-12.9f && x<=-9.3f && y>=.6f && y<2.5f)
               || (x>=-14.9f && x<=-13.f && y>=-.5f && y<=1.8f);
    if (fence || works || supplies) grid.cost[size_t(j)*W+i]=0;
   }
  grid.connect(); grid.markNetwork(int(100 / (S.cell * S.cell)));
  fine = true; fx0 = S.x0; fy0 = S.y0; fcell = S.cell;
  if (link) link->survey = &survey;
  printf("导航：%d×%d 世界网格（0.5 单位），模型铺装 %d 格，导览图园路 %d 格（其中贴着真路的影子路 %d 格加价），屋檐下通道 %d 格\n", W, H, paved, fromGuide, shadow, eaves); fflush(stdout);
 }
 float cellWorld() const { return fine ? fcell : float(simd_length(worldOfCell(simd_make_int2(10, 0)) - worldOfCell(simd_make_int2(0, 0))) / 10); }
 simd_float2 worldOfCellF(simd_float2 g) const {
  if (fine) return simd_make_float2(fx0 + g.x * fcell, fy0 + g.y * fcell);
  auto w = guideToWorld(simd_make_double2(g.x / gscale, g.y / gscale));
  return simd_make_float2(float(w.x), float(w.y));
 }
 simd_int2 cell(simd_double2 world) const {
  if (fine) return simd_make_int2(int(std::floor((world.x - fx0) / fcell)), int(std::floor((world.y - fy0) / fcell)));
  auto g = worldToGuide(world) * gscale;
  return simd_make_int2(int(std::floor(g.x)), int(std::floor(g.y)));
 }
 simd_float2 worldOfCell(simd_int2 c) const {
  if (fine) return simd_make_float2(fx0 + (c.x + .5f) * fcell, fy0 + (c.y + .5f) * fcell);
  auto w = guideToWorld(simd_make_double2((c.x + .5) / gscale, (c.y + .5) / gscale));
  return simd_make_float2(float(w.x), float(w.y));
 }
 // 路线长度（米），不改状态（列表里的「步行距离」用）
 std::vector<simd_float2> plan(simd_double2 from, simd_double2 to) const {
  std::vector<simd_float2> r;
  if (!gridOK) return r;
  simd_int2 s = cell(from), g = cell(to);
  // 起终点吸附到最近的路（半径按世界单位：起点 48、终点 36；再不行找能走的地方，终点在水里、楼里时落到最近的岸边 / 门口）
  float cw = cellWorld(); auto R = [&](float u) { return int(std::ceil(u / cw)); };
  if (!grid.snapXY(s, 2, R(48)) && !grid.snapXY(s, 4, R(72))) return r;
  if (!grid.snapXY(g, 2, R(36)) && !grid.snapXY(g, 4, R(72))) return r;
  auto cells = grid.astar(s, g);
  if (cells.size() < 2) return r;
  for (auto c : cells) r.push_back(worldOfCell(c));
  return r;
 }
 bool navigate(simd_double2 from, simd_double2 to, const std::string& name, bool sim) {
  double t0 = CACurrentMediaTime();
  auto r = plan(from, to);
  lastSearchMs = (CACurrentMediaTime() - t0) * 1000;
  if (r.size() < 2) return false;
  // 转向在削角前的折线上判断（削角后每个拐弯被拆成几段小角度），再按拐点在平滑路线上的位置换算
  route = r; cum.clear();
  float L = 0; cum.push_back(0);
  for (size_t i = 1; i < route.size(); i++) { L += simd_length(route[i] - route[i - 1]); cum.push_back(L); }
  buildTurns();
  std::vector<simd_float2> corners; simd_float2 dd; for (auto& t : turns) corners.push_back(pointAt(t.at, &dd));
  // Chaikin 削角两遍：拐弯变圆，地面箭头不碎。每个角先查削出来的那条弦脚下：比拐点本身难走（拐点在路上、弦切进草坪 / 花坛）就把削量减半，
  // 减到 0 就保留原拐点——长弧线上的大角不再从内侧草地抄过去
  auto costAt = [&](simd_float2 p) { auto c = cell(simd_make_double2(p.x, p.y)); return int(grid.at(c.x, c.y)); };
  auto gridXY = [&](simd_float2 p){auto w=simd_make_double2(p.x,p.y);if(fine)return (w-simd_make_double2(fx0,fy0))/double(fcell);return worldToGuide(w)*gscale;};
  auto chordOK = [&](simd_float2 p, simd_float2 q, int lim) {
   return grid.chord(gridXY(p),gridXY(q),lim);
  };
  for (int it = 0; it < 2 && route.size() > 2; it++) {
   std::vector<simd_float2> q{route.front()};
   for (size_t i = 1; i + 1 < route.size(); i++) {
    simd_float2 a = route[i - 1], b = route[i], c = route[i + 1];
    int lim = std::max(3, costAt(b));
    float t = .25f; simd_float2 p1, p2;
    for (; t > .03f; t *= .5f) { p1 = b + (a - b) * t; p2 = b + (c - b) * t; if (chordOK(p1, p2, lim)) break; }
    if (t > .03f) { q.push_back(p1); q.push_back(p2); } else q.push_back(b);
   }
   q.push_back(route.back()); route.swap(q);
  }
  cum.clear(); L = 0; cum.push_back(0);
  for (size_t i = 1; i < route.size(); i++) { L += simd_length(route[i] - route[i - 1]); cum.push_back(L); }
  for (size_t k = 0; k + 1 < turns.size(); k++) { float off; turns[k].at = float(along(corners[k], &off)); }
  turns.back().at = cum.back();
  printf("导航 %s：%zu 个拐点，%.0f m，寻路 %.1f ms\n", name.c_str(), route.size(), L * gn::MeterPerUnit, lastSearchMs); fflush(stdout);
  navigating = true; simulated = sim && !gpsLive; arrived = false; walked = 0; lastTick = 0; targetName = name;
  target = simd_make_float2(float(to.x), float(to.y));
  heading = atan2f(route[1].x - route[0].x, route[1].y - route[0].y) * 57.29578f;
  link->route = route; link->routeVersion++; link->routeDone = 0;
  if (simulated) { link->me = route[0]; link->meHeading = heading; link->meAccuracy = 3 / gn::MeterPerUnit; link->meOn = true; }
  link->follow = true;
  return true;
 }
 void buildTurns() {
  turns.clear();
  for (size_t i = 1; i + 1 < route.size(); i++) {
   simd_float2 a = route[i] - route[i - 1], b = route[i + 1] - route[i];
   if (simd_length(a) < 1e-3f || simd_length(b) < 1e-3f) continue;
   float ang = atan2f(a.x * b.y - a.y * b.x, simd_dot(a, b)) * 57.29578f;  // 逆时针为正（x 右 y 前时为左转）
   float m = std::fabs(ang);
   if (m < 32) continue;
   int dir = ang > 0 ? -1 : 1;  // 世界 x、y 与地图同手性：逆时针 = 左
   turns.push_back({cum[i], m > 140 ? dir * 2 : dir});
  }
  turns.push_back({cum.back(), 9});
 }
 void stop() {
  navigating = false; route.clear(); cum.clear(); turns.clear();
  link->route.clear(); link->routeVersion++; link->follow = false;
  if (!gpsLive) link->meOn = false;
 }
 double remaining() const { return cum.empty() ? 0 : std::max(0.0, double(cum.back()) - walked); }
 double endGapMeters() const {return route.empty()?0:simd_length(route.back()-target)*gn::MeterPerUnit;}
 double remainingMeters() const { return remaining() * gn::MeterPerUnit; }
 int minutesLeft() const { return std::max(1, int(std::lround(remainingMeters() / 1.2 / 60))); }
 // 下一个转向：返回距离（米）与动作
 bool nextTurn(double* meters, int* turn) const {
  for (auto& t : turns) if (t.at > walked + .5f / gn::MeterPerUnit) { *meters = (t.at - walked) * gn::MeterPerUnit; *turn = t.turn; return true; }
  return false;
 }
 double along(simd_float2 p, float* off) const {
  double best = 0; float bd = 1e30f;
  for (size_t i = 0; i + 1 < route.size(); i++) {
   simd_float2 a = route[i], b = route[i + 1], d = b - a; float L2 = simd_length_squared(d);
   float t = L2 > 0 ? std::clamp(simd_dot(p - a, d) / L2, 0.f, 1.f) : 0;
   float dd = simd_length(p - (a + d * t));
   if (dd < bd) { bd = dd; best = cum[i] + t * std::sqrt(L2); }
  }
  *off = bd; return best;
 }
 simd_float2 pointAt(double s, simd_float2* dir) const {
  size_t i = std::upper_bound(cum.begin(), cum.end(), float(s)) - cum.begin();
  i = std::clamp<size_t>(i, 1, route.size() - 1);
  simd_float2 a = route[i - 1], b = route[i]; float L = cum[i] - cum[i - 1];
  float t = L > 0 ? std::clamp(float((s - cum[i - 1]) / L), 0.f, 1.f) : 1;
  *dir = simd_length(b - a) > 0 ? simd_normalize(b - a) : simd_make_float2(0, 1);
  return a + (b - a) * t;
 }
 // 每帧：模拟步行 / GPS 地图匹配（15 m 内吸附，超过重算）/ 到达
 void tick(double now) {
  if (!navigating) { lastTick = now; return; }
  double dt = lastTick ? std::min(.2, now - lastTick) : 0; lastTick = now;
  if (simulated && !arrived) {
   walked = std::min(double(cum.back()), walked + speed * dt);
   simd_float2 dir, p = pointAt(walked, &dir);
   simd_float2 d2, ahead = pointAt(std::min(double(cum.back()), walked + 6 / gn::MeterPerUnit), &d2);
   simd_float2 look = simd_length(ahead - p) > .3f ? ahead - p : dir;
   float want = atan2f(look.x, look.y) * 57.29578f;
   heading = std::remainder(heading + std::remainder(want - heading, 360.f) * float(1 - std::exp(-dt * 3)), 360.f);
   link->me = p; link->meHeading = heading;
  } else if (gpsLive && !arrived) {
   float off; walked = std::max(walked - 3 / gn::MeterPerUnit, along(gpsWorld, &off));  // 不允许明显倒退（GPS 抖动）
   if (off <= 15 / gn::MeterPerUnit) {
    simd_float2 dir, q = pointAt(walked, &dir);
    link->me = q;
    heading = atan2f(dir.x, dir.y) * 57.29578f;
   } else {
    reroutes++;
    std::string n = targetName; simd_float2 end = target;
    navigate(simd_make_double2(gpsWorld.x, gpsWorld.y), simd_make_double2(end.x, end.y), n, false);
    return;
   }
  }
  link->routeDone = float(walked);
  // 终点在牛岛西桥头时，模拟步行走完桥面再到站。GPS 仍保留定位容差。
  bool bridgeExit = simulated && !route.empty() && simd_distance(route.back(),simd_make_float2(-11.25f,.25f)) < 2.f;
  if (!arrived && remainingMeters() < (bridgeExit ? .65 : 4.)) { arrived = true; link->follow = false; }
 }
 // Core Location 位置（WGS-84）
 void applyGPS(double lng, double lat, double accuracyM, double courseDeg) {
  if (!geo) return;
  auto w = wgsToWorld(simd_make_double2(lng, lat));
  gpsWorld = simd_make_float2(float(w.x), float(w.y)); gpsLive = true; gpsAt = CACurrentMediaTime();
  gpsAcc = float(std::max(3.0, accuracyM) / gn::MeterPerUnit);
  if (courseDeg >= 0) gpsHeading = worldAz(courseDeg);
  if (!navigating || simulated) { if (!navigating) link->me = gpsWorld; }
  link->meHeading = gpsHeading; link->meAccuracy = gpsAcc; link->meOn = true;
  if (navigating && simulated) simulated = false;  // 真定位来了就切到 GPS 导航
 }
 // 罗盘朝向（真北起算）→ 世界方位
 void applyHeading(double trueHeading) { gpsHeading = worldAz(trueHeading); if (!navigating || !simulated) link->meHeading = gpsHeading; }
 // 真北起算的方位 → 世界方位（度，0 指 +y，顺时针）。经度 1° 比纬度 1° 短 cos(纬度)；仿射若带镜像也一并处理
 float worldAz(double trueDeg) const {
  if (!geo) return float(trueDeg);
  double h = trueDeg * M_PI / 180, lat = 31.846 * M_PI / 180;
  auto v = wgsToWorld.lin(simd_make_double2(std::sin(h) / std::cos(lat), std::cos(h)));
  return float(std::atan2(v.x, v.y) * 57.29578);
 }
 simd_double2 toWgs(simd_float2 w) const { return worldToWgs(simd_make_double2(w.x, w.y)); }
};

// 客流数据：接口 JSON 或内置模拟（GuideNav.hpp pollCrowd 的模拟曲线）
struct CrowdFeed {
 NavLink* link = nullptr;
 std::vector<simd_float2> hotWorld; std::vector<int> hotMark;
 NSString* source = @"模拟"; NSDate* updated = nil;
 std::vector<std::pair<std::string, float>> named; std::vector<int> counts;
 void apply(NSDictionary* j, const std::function<bool(NSString*, simd_float2*, int*)>& lookup, const gn::Affine* wgs) {
  NSArray* P = [j isKindOfClass:NSDictionary.class] ? j[@"points"] : nil;
  if (![P isKindOfClass:NSArray.class]) return;
  std::vector<NavLink::Crowd> out; named.clear(); counts.clear();
  for (NSDictionary* q in P) {
   if (![q isKindOfClass:NSDictionary.class]) continue;
   simd_float2 at{1e9f, 1e9f}; int mark = -1;
   NSString* name = [q[@"name"] isKindOfClass:NSString.class]?q[@"name"]:nil;
   auto numeric=[](id n){return ([n isKindOfClass:NSNumber.class]||[n isKindOfClass:NSString.class]) && std::isfinite([n doubleValue]);};
   NSArray *gps=q[@"wgs84"];
   if ([gps isKindOfClass:NSArray.class] && gps.count>=2 && wgs && numeric(gps[0]) && numeric(gps[1])) {
    auto w = (*wgs)(simd_make_double2([gps[0] doubleValue], [gps[1] doubleValue])); at = simd_make_float2(float(w.x), float(w.y));
   } else if (name) lookup(name, &at, &mark);
   if (name && mark < 0) { simd_float2 tmp; lookup(name, &tmp, &mark); }
   if (!std::isfinite(simd_length(at)) || simd_length(at)>3000 || !numeric(q[@"count"]) || !numeric(q[@"capacity"])) continue;
   float cap = [q[@"capacity"] floatValue], n = [q[@"count"] floatValue];
   if(!(cap>0 && n>=0 && n<1e7f))continue;
   float R = std::clamp(numeric(q[@"radius"])?[q[@"radius"] floatValue]:20.f,1.f,150.f)/gn::MeterPerUnit;
   out.push_back({at, R, std::clamp(n / cap, 0.f, 1.f), int(n), mark});
   named.push_back({name ? name.UTF8String : "统计点", std::clamp(n / cap, 0.f, 1.f)}); counts.push_back(int(n));
  }
  updated = NSDate.date;
  link->crowd = out; link->crowdVersion++;
  if(link->crowdOn)syncAgents();
 }
 // ---------- 园路游客模拟（照搬 engine/src/GuideNav.hpp 的 syncAgents / stepAgents） ----------
 // 约 3 人一条豚鼓鼓，每个统计点最多 90 条；只走 nav_cost ≤ 2 的路面格；6 m 内人数算身边拥挤度，与所在统计点的拥挤度各占一半
 const NavSession* nav = nullptr;
 std::function<float(simd_float2, float)> ground;
 struct Agent { simd_float2 g, target; float speed, wait, heading, z; int hot; };
 std::vector<Agent> agents; std::vector<std::vector<int>> hotCells; std::vector<simd_float2> cellsFor; float cellWorld = 0; double simAt = 0;
 static float rnd() { return float(arc4random_uniform(1u << 24)) / float(1u << 24); }
 simd_float2 worldAt(simd_float2 g) const {
  return nav->worldOfCellF(g);
 }
 void prepareCells() {
  if (!nav || !nav->gridOK) return;
  auto& G = nav->grid; auto& C = link->crowd;
  if (cellWorld <= 0) cellWorld = nav->cellWorld();
  hotCells.resize(C.size()); cellsFor.resize(C.size(), simd_make_float2(1e9f, 1e9f));
  for (size_t k = 0; k < C.size(); k++) {
   if (simd_length(cellsFor[k] - C[k].xy) < 1) continue;
   cellsFor[k] = C[k].xy;
   auto& cells = hotCells[k]; cells.clear();
   simd_int2 c = nav->cell(simd_make_double2(C[k].xy.x, C[k].xy.y));
   float R = C[k].radius * 1.7f / cellWorld;
   for (int grow = 0; grow < 4 && cells.size() < 40; grow++, R *= 1.6f) {
    cells.clear(); int r = int(std::ceil(R));
    for (int y = c.y - r; y <= c.y + r; y++) for (int x = c.x - r; x <= c.x + r; x++) {
     uint8_t q = G.at(x, y);
     if (q && q <= 2 && float((x - c.x) * (x - c.x) + (y - c.y) * (y - c.y)) <= R * R) cells.push_back(y * G.w + x);
    }
   }
  }
 }
 simd_float2 randomCellOf(int hot, simd_float2 g, float r) const {
  auto& C = hotCells[hot]; auto& G = nav->grid;
  for (int t = 0; t < 8; t++) {
   int id = C[arc4random_uniform(uint32_t(C.size()))];
   simd_float2 q = simd_make_float2(id % G.w + .2f + .6f * rnd(), id / G.w + .2f + .6f * rnd());
   if (r <= 0 || (simd_length(q - g) < r && G.clear(simd_make_int2(int(g.x), int(g.y)), simd_make_int2(int(q.x), int(q.y)), 2))) return q;
  }
  return g;
 }
 void syncAgents() {
  prepareCells();
  auto& C = link->crowd; if (hotCells.size() != C.size()) return;
  std::vector<int> want(C.size(), 0), have(C.size(), 0);
  for (size_t k = 0; k < C.size(); k++) if (!hotCells[k].empty()) want[k] = std::clamp(int(std::lround(C[k].count / 3.f)), 0, 90);
  std::vector<Agent> keep;
  for (auto& a : agents) if (a.hot < int(C.size()) && have[a.hot] < want[a.hot]) { have[a.hot]++; keep.push_back(a); }
  for (size_t k = 0; k < want.size(); k++)
   for (; have[k] < want[k]; have[k]++) {
    simd_float2 g = randomCellOf(int(k), {0, 0}, 0);
    keep.push_back({g, g, .7f + .6f * rnd(), 3 * rnd(), 6.2832f * rnd(), -1e9f, int(k)});
   }
  agents.swap(keep);
 }
 void stepAgents(double now) {
  if (!link->crowdOn) { if (!agents.empty() || !link->people.empty()) { agents.clear(); link->people.clear(); link->peopleVersion++; } simAt = 0; return; }
  float dt = simAt ? float(std::min(.1, now - simAt)) : 0; simAt = now;
  if (agents.empty() || cellWorld <= 0) return;
  auto& G = nav->grid;
  float perCell = cellWorld * float(gn::MeterPerUnit);
  for (auto& a : agents) {
   if (a.wait > 0) { a.wait -= dt; continue; }
   simd_float2 d = a.target - a.g; float L = simd_length(d);
   if (L < .3f) { a.wait = .5f + 4 * rnd() * rnd(); a.target = randomCellOf(a.hot, a.g, 16.7f / cellWorld); continue; }
   simd_float2 n = a.g + d / L * std::min(L, a.speed * dt / perCell);
   uint8_t q = G.at(int(n.x), int(n.y));
   if (!q || q > 2) { a.target = randomCellOf(a.hot, a.g, 16.7f / cellWorld); continue; }  // 只走路面
   simd_float2 w0 = worldAt(a.g), w1 = worldAt(n);
   if (simd_length(w1 - w0) > 1e-4f) { float want = atan2f(w1.y - w0.y, w1.x - w0.x); a.heading += std::remainder(want - a.heading, 6.2832f) * std::min(1.f, dt * 6); }
   a.g = n;
  }
  auto& C = link->crowd;
  const float cs = 6 / float(gn::MeterPerUnit);
  std::unordered_map<int64_t, int> bins;
  std::vector<simd_float2> W; W.reserve(agents.size());
  for (auto& a : agents) { simd_float2 w = worldAt(a.g); W.push_back(w); bins[(int64_t(std::floor(w.x / cs)) << 32) ^ uint32_t(int(std::floor(w.y / cs)))]++; }
  auto& out = link->people; out.clear(); out.reserve(agents.size());
  for (size_t i = 0; i < agents.size(); i++) {
   auto& a = agents[i];
   int bx = int(std::floor(W[i].x / cs)), by = int(std::floor(W[i].y / cs)), n = 0;
   for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { auto it = bins.find((int64_t(bx + dx) << 32) ^ uint32_t(by + dy)); if (it != bins.end()) n += it->second; }
   float local = std::clamp((n - 2) / 22.f, 0.f, 1.f);
   float hl = a.hot < int(C.size()) ? C[a.hot].level : 0;
   if (ground) a.z = ground(W[i], a.z < -1e8f ? -1.f : a.z);
   out.push_back({W[i], a.heading, std::clamp(.5f * local + .5f * hl, 0.f, 1.f), a.hot, a.z});
  }
  link->peopleVersion++;
 }
 NSDictionary* simulate(double now) {
 double epoch = NSDate.date.timeIntervalSince1970;
  NSMutableArray* P = [NSMutableArray array];
  auto& H = gn::hotspots();
  for (size_t k = 0; k < H.size(); k++) {
   double fill = yl_demo::occupancy(k,epoch);
   [P addObject:@{@"name": @(H[k].name), @"count": @(int(std::lround(H[k].capacity * fill))), @"capacity": @(H[k].capacity), @"radius": @(H[k].radiusM)}];
  }
  return @{@"points": P};
 }
};
}
