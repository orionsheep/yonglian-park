#include "CrowdDemo.hpp"
#pragma once
#include "ParkRoadGrid.hpp"
// 导航与客流（主线程）：
//  · 导航：读 guide/nav_cost.png（tools/nav_grid.py 按导览图颜色生成的通行代价栅格，覆盖全园），A* 寻路，拉直成折线交给渲染线程画。
//    定位来源：YL_GPS_FILE / YL_GPS_URL 给的 WGS-84 位置（手机/小程序回传）；没有就用「模拟定位」，从园门按步行速度沿路线走。
//  · 客流：YL_CROWD_FILE / YL_CROWD_URL 给的统计点人数（摄像头边缘计数后只上报数字）；没有就用内置模拟器（按时段起伏）。
// 渲染线程只拿 GuideLink 里的结果（路线折线、我的位置、客流点），绘制见 GuideOverlay.hpp。
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#include <vector>
#include <queue>
#include <cmath>
#include <algorithm>
#include <unordered_map>
#include "GuideLink.hpp"

namespace gn {
constexpr double MeterPerUnit = 1.062;  // 引擎单位 -> 米（geo.json D距离校验）



// 内置客流模拟：每个统计点有容量，人数按时段曲线 + 慢变噪声起伏（只为演示，真实数据接摄像头计数接口）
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
struct Hotspot { NSString* name; float radiusM; int capacity; };
inline const std::vector<Hotspot>& hotspots() {
 static std::vector<Hotspot> h = {
  {@"北门", 26, 260}, {@"西门", 22, 160}, {@"东门", 22, 140}, {@"南门", 22, 120},
  {@"摩天轮", 20, 120}, {@"旋转木马", 15, 80}, {@"海盗船", 15, 90}, {@"碰碰车", 14, 70}, {@"鬼城", 14, 60},
  {@"海狮表演场", 30, 300}, {@"动物表演场", 28, 260}, {@"小浣熊餐厅", 16, 120}, {@"稻田餐厅", 16, 120},
  {@"海浪池", 38, 400}, {@"漂流河", 30, 220}, {@"儿童水寨", 24, 160}, {@"嘟嘟小火车", 16, 80},
  {@"萌兔", 14, 70}, {@"永联戏楼", 20, 150}, {@"马场", 26, 90},
 };
 return h;
}
// 五档：空闲、较空、适中、较挤、拥挤（与河豚图标 tools/puffer.py 对应）
inline int levelIndex(float level) { return std::clamp(int(level * 5), 0, 4); }
inline NSString* levelName(float level) { return @[@"空闲", @"较空", @"适中", @"较挤", @"拥挤"][levelIndex(level)]; }
}  // namespace gn

@interface GNService : NSObject
{
@public
 yl::GuideLink* link;
 gn::Grid grid; bool gridOK;
 double gscale; bool fine; float fx0,fy0,fcell;
 // 坐标换算（由 GuideMap 的数据给出）
 simd_double2 (^toWorld)(simd_double2 guide);
 simd_double2 (^toGuide)(simd_double2 world);
 simd_double2 (^wgsToWorld)(simd_double2 lnglat);
 // 导航状态
 std::vector<simd_float2> route; std::vector<float> cum;  // 引擎坐标折线、累计长度
 bool navigating, simulated, arrived;
 double endGap, walked, lastTick, speed;      // 已走（引擎单位）、模拟速度（引擎单位/秒）
 float heading;
 NSString* targetName;
 // 定位
 NSString *gpsFile, *gpsURL; double gpsAt; bool gpsLive; simd_float2 gpsWorld; float gpsAcc, gpsHeading;
 // 客流
 NSString *crowdFile, *crowdURL, *crowdSource; double crowdAt; NSDate* crowdTime;
 std::vector<int> hotIndex;             // hotspots() 在点位表里的下标
 std::vector<simd_float2> hotWorld; NSArray<NSString*>* spotNames;
 std::vector<std::pair<NSString*,float>> crowdNamed;  // 统计点名称、拥挤度（供信息卡查询）
 std::vector<int> crowdCount;
 // 游客模拟（摄像头识别数据接入前的替身）：人只走在园路、铺装格上，围着各客流点转
 struct Agent { simd_float2 g, target; float speed, wait, heading; int hot; };
 unsigned surveyVer; BOOL hasLast, lastSim; simd_double2 lastFrom, lastTo; NSString* lastName;
 std::vector<Agent> agents; std::vector<std::vector<int>> hotCells; float cellWorld; double simAt;
}
- (instancetype)initWithLink:(yl::GuideLink*)l root:(NSString*)root;
- (BOOL)pathFrom:(simd_double2)from to:(simd_double2)to into:(std::vector<simd_float2>&)points study:(BOOL)study;
- (BOOL)navigateFrom:(simd_double2)from to:(simd_double2)to name:(NSString*)name simulated:(BOOL)sim;
- (void)stop;
- (void)tick:(double)now;
- (NSString*)status;
- (NSString*)crowdTextNear:(simd_double2)world;
- (void)setCrowdNames:(NSArray<NSString*>*)names world:(const std::vector<simd_double2>&)w;
@end

@implementation GNService
- (instancetype)initWithLink:(yl::GuideLink*)l root:(NSString*)root {
 if (!(self = [super init])) return nil;
 link = l; gscale = .5; speed = 1.35 / gn::MeterPerUnit * 3;  // 模拟步行：1.35 m/s，演示时 3 倍速
 NSString* dir = [root stringByAppendingPathComponent:@"guide"];
 gridOK = grid.load([dir stringByAppendingPathComponent:@"nav_cost.png"]);
 NSData* meta = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"nav_meta.json"]];
 if (meta) { NSDictionary* m = [NSJSONSerialization JSONObjectWithData:meta options:0 error:nil]; if (m[@"scale"]) gscale = [m[@"scale"] doubleValue]; }
 grid.scale = gscale;
 if(gridOK && ![[NSFileManager defaultManager]fileExistsAtPath:[dir stringByAppendingPathComponent:@"survey.bin"]])grid.prepareGuide();
 if(gridOK)grid.trunk.build(grid.w,grid.h,float(.63/gscale),[scale=gscale](simd_double2 p){return p*scale;});
 NSDictionary* env = NSProcessInfo.processInfo.environment;
 gpsFile = env[@"YL_GPS_FILE"]; gpsURL = env[@"YL_GPS_URL"];
 crowdFile = env[@"YL_CROWD_FILE"]; crowdURL = env[@"YL_CROWD_URL"];
 crowdSource = (crowdFile || crowdURL) ? @"接口" : @"模拟";
 if (getenv("YL_WALK_SPEED")) speed = atof(getenv("YL_WALK_SPEED")) / gn::MeterPerUnit;
 if (!gridOK) NSLog(@"导航：缺少 guide/nav_cost.png（先运行 tools/nav_grid.py 再构建）");
 return self;
}
- (simd_int2)cell:(simd_double2)world {
 if(fine)return simd_make_int2(int(floor((world.x-fx0)/fcell)),int(floor((world.y-fy0)/fcell)));
 auto g = toGuide(world) * gscale;
 return simd_make_int2(int(std::floor(g.x)), int(std::floor(g.y)));
}
- (simd_float2)worldOfCell:(simd_int2)c {
 if(fine)return simd_make_float2(fx0+(c.x+.5f)*fcell,fy0+(c.y+.5f)*fcell);
 auto w = toWorld(simd_make_double2((c.x + .5) / gscale, (c.y + .5) / gscale));
 return simd_make_float2(float(w.x), float(w.y));
}
// 用模型勘测结果改写精细重建区内的代价：铺装 1、草地 8、楼和水面不可走
- (void)loadGround:(NSString*)dir {
 gn::Survey survey;
 if(!gridOK || !toGuide || !toWorld || !survey.load(dir) || survey.cell<=0) {if(gridOK)grid.prepareGuide();return;}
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
    auto gw = toGuide(simd_make_double2(S.x0 + (x + .5) * S.cell, S.y0 + (y + .5) * S.cell)) * gscale;
    int g = G.at(int(std::floor(gw.x)), int(std::floor(gw.y))); eave[i] = g == 1 || g == 2;
   }
   else if (k == 4) c = 0;
   else {   // 草坪、底色地面、无模型信息：导览图上是路就按路（模型漏建的路，如阳光草坪东边的主游线）
    auto gw = toGuide(simd_make_double2(S.x0 + (x + .5) * S.cell, S.y0 + (y + .5) * S.cell)) * gscale;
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
   return (toWorld(p)-simd_make_double2(S.x0,S.y0))/double(S.cell);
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
  grid.connect(); grid.markNetwork(int(100 / (S.cell * S.cell)));
  auto ground=std::make_shared<yl::GuideLink::Survey>();
  ground->w=W;ground->h=H;ground->x0=S.x0;ground->y0=S.y0;ground->cell=S.cell;
  ground->cls=std::move(survey.cls);ground->z.assign(S.z.begin(),S.z.end());
  link->setSurvey(ground);
  fine = true; fx0 = S.x0; fy0 = S.y0; fcell = S.cell;
  
  printf("导航：%d×%d 世界网格（0.5 单位），模型铺装 %d 格，导览图园路 %d 格（其中贴着真路的影子路 %d 格加价），屋檐下通道 %d 格\n", W, H, paved, fromGuide, shadow, eaves); fflush(stdout);
 }

- (void)applySurvey {
 if(fine)return;
 auto S = link->getSurvey(); if (!S || !gridOK) return;
 int changed = 0, paved = 0;
 for (int y = 0; y < grid.h; y++) for (int x = 0; x < grid.w; x++) {
  simd_float2 w = [self worldOfCell:simd_make_int2(x, y)];
  int sx = int(std::floor((w.x - S->x0) / S->cell)), sy = int(std::floor((w.y - S->y0) / S->cell));
  if (sx < 0 || sy < 0 || sx >= S->w || sy >= S->h) continue;
  uint8_t k = S->cls[size_t(sy) * S->w + sx]; if (!k) continue;
  // 草地类也包含未细分的底面。图上明确为园路时保留作次选，
  // 已勘测的建筑和水面不接受折线或导览图覆盖。
  const auto raw=grid.at(x,y);
  uint8_t c = k == 1 ? 1 : k == 2 ? (raw && raw<=2 ? 3 : raw ? 8 : 0) : 0;
  grid.cost[size_t(y) * grid.w + x] = c; changed++; paved += k == 1;
 }
 // 路边一格加价（1 → 2）：A* 走路中间，不贴着路沿、不擦着草坪
 std::vector<uint8_t> c2 = grid.cost;
 for (int y = 1; y + 1 < grid.h; y++) for (int x = 1; x + 1 < grid.w; x++) {
  size_t i = size_t(y) * grid.w + x; if (grid.cost[i] != 1) continue;
  for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) if (grid.cost[i + dy * grid.w + dx] != 1) c2[i] = 2;
 }
 grid.cost.swap(c2);
 grid.prepareGuide();
 // Invalidate agents and the old cell lookup together before the same tick steps them.
 agents.clear();hotCells.clear();link->setPeople(nullptr);simAt=0;
 if(link->crowdOn.load())[self syncAgents];
 printf("导航：精细区 %d 格改用模型勘测（铺装 %d 格）\n", changed, paved); fflush(stdout);
 if (navigating && hasLast && ![self navigateFrom:lastFrom to:lastTo name:lastName simulated:lastSim]) [self stop];
}
- (BOOL)pathFrom:(simd_double2)from to:(simd_double2)to into:(std::vector<simd_float2>&)points study:(BOOL)study {
 if (!gridOK) return NO;
 simd_int2 s = [self cell:from], g = [self cell:to];
 if (!grid.snapXY(s, 2, study?(fine?72:30):(fine?96:40)) && !grid.snapXY(s, 4, fine?144:58)) return NO;
 if (!grid.snapXY(g, 2, fine?72:30) && !grid.snapXY(g, 4, fine?144:58)) return NO;  // 目标在建筑/水面中心时，落到最近的路上

 auto cells = grid.astar(s, g);
 if (cells.size() < 2) return NO;

 points.clear();
 for (auto c : cells) points.push_back([self worldOfCell:c]);  // 从最近的路面格出发（起点在屋里、水边时也是从路上开始）
  auto costAt = [&](simd_float2 p) { auto c = [self cell:simd_make_double2(p.x, p.y)]; return int(grid.at(c.x, c.y)); };
  auto gridXY = [&](simd_float2 p){auto w=simd_make_double2(p.x,p.y);if(fine)return (w-simd_make_double2(fx0,fy0))/double(fcell);return toGuide(w)*gscale;};
  auto chordOK = [&](simd_float2 p, simd_float2 q, int lim) {
   return grid.chord(gridXY(p),gridXY(q),lim);
  };
  for (int it = 0; it < 2 && points.size() > 2; it++) {
   std::vector<simd_float2> q{points.front()};
   for (size_t i = 1; i + 1 < points.size(); i++) {
    simd_float2 a = points[i - 1], b = points[i], c = points[i + 1];
    int lim = std::max(3, costAt(b));
    float t = .25f; simd_float2 p1, p2;
    for (; t > .03f; t *= .5f) { p1 = b + (a - b) * t; p2 = b + (c - b) * t; if (chordOK(p1, p2, lim)) break; }
    if (t > .03f) { q.push_back(p1); q.push_back(p2); } else q.push_back(b);
   }
   q.push_back(points.back()); points.swap(q);
  }
 return YES;
}
- (BOOL)navigateFrom:(simd_double2)from to:(simd_double2)to name:(NSString*)name simulated:(BOOL)sim {
 double t0 = CACurrentMediaTime();
 if (![self pathFrom:from to:to into:route study:NO]) return NO;
 hasLast = YES; lastFrom = from; lastTo = to; lastName = name; lastSim = sim;
 cum.clear();
 endGap=simd_length(route.back()-simd_make_float2(to.x,to.y))*gn::MeterPerUnit;
 float L = 0; cum.push_back(0);
 for (size_t i = 1; i < route.size(); i++) { L += simd_length(route[i] - route[i - 1]); cum.push_back(L); }
 printf("导航 %s：%zu 个拐点，%.0f m，寻路 %.1f ms\n", name.UTF8String, route.size(), L * gn::MeterPerUnit, (CACurrentMediaTime() - t0) * 1000); fflush(stdout);
 navigating = YES; simulated = sim && !gpsLive; arrived = NO; walked = 0; lastTick = 0; targetName = name;
 heading = atan2f(route[1].x - route[0].x, route[1].y - route[0].y) * 57.29578f;
 link->setRoute(std::make_shared<std::vector<simd_float2>>(route));
 link->routeDone = 0;
 if (simulated) { link->meX = route[0].x; link->meY = route[0].y; link->meHeading = heading; link->meAccuracy = 3 / gn::MeterPerUnit; link->meOn = true; }
 link->follow = true;
 return YES;
}
- (void)stop {
 navigating = NO; route.clear(); cum.clear();
 link->setRoute(nullptr); link->follow = false;
 if (!gpsLive) link->meOn = false;
}
- (double)remaining { return cum.empty() ? 0 : std::max(0.0, double(cum.back()) - walked); }
- (NSString*)status {
 if (!navigating) return nil;
 if (arrived && endGap>8) return [NSString stringWithFormat:@"已到附近园路 · 距标记 %.0f 米",endGap];
 if (arrived) return [NSString stringWithFormat:@"已到达 %@", targetName];
 double m = [self remaining] * gn::MeterPerUnit; int min = std::max(1, int(std::lround(m / 1.2 / 60)));
 return [NSString stringWithFormat:@"%@ · 剩余 %.0f m · 步行约 %d 分钟", simulated ? @"模拟定位导航" : @"GPS 导航", m, min];
}
// 位置在路线上的投影（GPS 模式用）：返回累计长度，off 为偏离距离
- (double)along:(simd_float2)p off:(float*)off {
 double best = 0; float bd = 1e30f;
 for (size_t i = 0; i + 1 < route.size(); i++) {
  simd_float2 a = route[i], b = route[i + 1], d = b - a; float L2 = simd_length_squared(d);
  float t = L2 > 0 ? std::clamp(simd_dot(p - a, d) / L2, 0.f, 1.f) : 0;
  float dd = simd_length(p - (a + d * t));
  if (dd < bd) { bd = dd; best = cum[i] + t * std::sqrt(L2); }
 }
 *off = bd; return best;
}
- (simd_float2)pointAt:(double)s dir:(simd_float2*)dir {
 size_t i = std::upper_bound(cum.begin(), cum.end(), float(s)) - cum.begin();
 i = std::clamp<size_t>(i, 1, route.size() - 1);
 simd_float2 a = route[i - 1], b = route[i]; float L = cum[i] - cum[i - 1];
 float t = L > 0 ? std::clamp(float((s - cum[i - 1]) / L), 0.f, 1.f) : 1;
 *dir = simd_length(b - a) > 0 ? simd_normalize(b - a) : simd_make_float2(0, 1);
 return a + (b - a) * t;
}
- (void)tick:(double)now {
 if (unsigned v = link->surveyVersion.load(); v != surveyVer) { surveyVer = v; [self applySurvey]; }
 [self pollGPS:now];
 [self pollCrowd:now];
 [self stepAgents:now];
 if (!navigating) { lastTick = now; return; }
 double dt = lastTick ? std::clamp(now-lastTick,0.,.2) : 0; lastTick = now;
 if (simulated && !arrived) {
  walked = std::min(double(cum.back()), walked + speed * dt);
  simd_float2 dir, p = [self pointAt:walked dir:&dir];
  // 朝向看前方 6 m 处，转弯更顺
  simd_float2 d2, ahead = [self pointAt:std::min(double(cum.back()), walked + 6 / gn::MeterPerUnit) dir:&d2];
  simd_float2 look = simd_length(ahead - p) > .3f ? ahead - p : dir;
  float want = atan2f(look.x, look.y) * 57.29578f;
  heading = std::remainder(heading + std::remainder(want - heading, 360.f) * float(1 - std::exp(-dt * 3)), 360.f);
  link->meX = p.x; link->meY = p.y; link->meHeading = heading;
 } else if (gpsLive && !arrived) {
  float off; walked = [self along:gpsWorld off:&off];
  if (off <= 15 / gn::MeterPerUnit) {  // 地图匹配：GPS 漂移 15 m 以内，把显示位置吸到路线上（手机定位常见误差 5~15 m）
   simd_float2 dir, q = [self pointAt:walked dir:&dir];
   link->meX = q.x; link->meY = q.y;
  } else {  // 偏离路线 15 m 以上：从当前位置重新规划
   NSString* n = targetName; simd_double2 end = lastTo;
   [self navigateFrom:simd_make_double2(gpsWorld.x, gpsWorld.y) to:simd_make_double2(end.x, end.y) name:n simulated:NO];
   return;
  }
 }
 link->routeDone = float(walked);
 if (!arrived && [self remaining] * gn::MeterPerUnit < (simulated?.03:4.)) { arrived = YES; link->follow = false; }
}
// ---------- 定位输入：{"lng":..,"lat":..,"heading":..,"accuracy":..}（WGS-84，手机/小程序回传） ----------
- (void)applyGPS:(NSDictionary*)j {
 if (![j isKindOfClass:NSDictionary.class] || !j[@"lng"] || !j[@"lat"] || !wgsToWorld) return;
 auto w = wgsToWorld(simd_make_double2([j[@"lng"] doubleValue], [j[@"lat"] doubleValue]));
 gpsWorld = simd_make_float2(float(w.x), float(w.y)); gpsLive = true;
 gpsAcc = j[@"accuracy"] ? float([j[@"accuracy"] doubleValue] / gn::MeterPerUnit) : 8;
 if (j[@"heading"]) gpsHeading = [j[@"heading"] floatValue];
 if (!navigating) { link->meX = gpsWorld.x; link->meY = gpsWorld.y; }
 link->meHeading = gpsHeading; link->meAccuracy = gpsAcc; link->meOn = true;
}
- (void)pollGPS:(double)now {
 if ((!gpsFile && !gpsURL) || now - gpsAt < 1) return;
 gpsAt = now;
 if (gpsFile) { NSData* d = [NSData dataWithContentsOfFile:gpsFile]; if (d) [self applyGPS:[NSJSONSerialization JSONObjectWithData:d options:0 error:nil]]; return; }
 __weak GNService* w = self;
 [[NSURLSession.sharedSession dataTaskWithURL:[NSURL URLWithString:gpsURL] completionHandler:^(NSData* d, NSURLResponse*, NSError*) {
  if (!d) return; id j = [NSJSONSerialization JSONObjectWithData:d options:0 error:nil];
  dispatch_async(dispatch_get_main_queue(), ^{ [w applyGPS:j]; });
 }] resume];
}
// ---------- 客流输入 ----------
// 接口格式：{"updated":"2026-12-17T15:30:00+08:00","points":[{"name":"摩天轮","count":86,"capacity":120,"radius":20}, {"wgs84":[lng,lat],...}]}
- (void)setCrowdNames:(NSArray<NSString*>*)names world:(const std::vector<simd_double2>&)w {
 hotWorld.clear(); crowdNamed.clear(); spotNames = names;
 for (auto& h : gn::hotspots()) {
  NSUInteger i = [names indexOfObject:h.name];
  hotWorld.push_back(i == NSNotFound ? simd_make_float2(1e9f, 1e9f) : simd_make_float2(float(w[i].x), float(w[i].y)));
 }
}
- (void)applyCrowd:(NSDictionary*)j names:(NSArray<NSString*>*)unused {
 NSArray* P = [j isKindOfClass:NSDictionary.class] ? j[@"points"] : nil;
 if (![P isKindOfClass:NSArray.class]) return;
 auto out = std::make_shared<std::vector<yl::GuideLink::Crowd>>();
 crowdNamed.clear(); crowdCount.clear();
 auto& H = gn::hotspots();
 for (NSDictionary* q in P) {
  if (![q isKindOfClass:NSDictionary.class]) continue;
  simd_float2 at{1e9f, 1e9f};
  NSString* name = q[@"name"];
  if ([q[@"wgs84"] isKindOfClass:NSArray.class] && wgsToWorld) { auto w = wgsToWorld(simd_make_double2([q[@"wgs84"][0] doubleValue], [q[@"wgs84"][1] doubleValue])); at = simd_make_float2(float(w.x), float(w.y)); }
  else if (name) for (size_t k = 0; k < H.size(); k++) if ([H[k].name isEqual:name]) at = hotWorld[k];
  if (at.x > 1e8f) continue;
  float cap = std::max(1.f, [q[@"capacity"] floatValue]), n = [q[@"count"] floatValue];
  float R = (q[@"radius"] ? [q[@"radius"] floatValue] : 20) / gn::MeterPerUnit;
  NSUInteger mi = name ? [spotNames indexOfObject:name] : NSNotFound;
  out->push_back({at, R, std::clamp(n / cap, 0.f, 1.f), int(n), mi == NSNotFound ? -1 : int(mi)});
  crowdNamed.push_back({name ?: @"统计点", std::clamp(n / cap, 0.f, 1.f)}); crowdCount.push_back(int(n));
 }
 crowdTime = NSDate.date;
 link->setCrowd(out);
 [self syncAgents];
}
- (void)pollCrowd:(double)now {
 if (!link->crowdOn.load() || now - crowdAt < 3) return;
 crowdAt = now;
 if (crowdFile) {
  NSData* d = [NSData dataWithContentsOfFile:crowdFile];
  id j = d ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
  BOOL valid = [j isKindOfClass:NSDictionary.class] && [j[@"points"] isKindOfClass:NSArray.class];
  if(valid && j[@"expiresAt"]) valid = [j[@"expiresAt"] isKindOfClass:NSNumber.class] && [j[@"expiresAt"] doubleValue] > NSDate.date.timeIntervalSince1970;
  crowdSource = valid ? ([j[@"source"] isEqual:@"pilot-test"] ? @"双路测试" : @"接口") : @"数据失效";
  [self applyCrowd:valid ? j : @{@"points":@[]} names:nil];
  return;
 }
 if (crowdURL) {
  __weak GNService* w = self;
  [[NSURLSession.sharedSession dataTaskWithURL:[NSURL URLWithString:crowdURL] completionHandler:^(NSData* d, NSURLResponse*, NSError*) {
   if (!d) return; id j = [NSJSONSerialization JSONObjectWithData:d options:0 error:nil];
   dispatch_async(dispatch_get_main_queue(), ^{ [w applyCrowd:j names:nil]; });
  }] resume];
  return;
 }
 double epoch = NSDate.date.timeIntervalSince1970;
 // Single-zone opt-in demonstration. External URL/file feeds always take priority.
 NSString *file = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Caches/local.yonglian.flow/live.json"];
 NSData *bytes = [NSData dataWithContentsOfFile:file];
 id live = bytes.length && bytes.length < 1024 ? [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil] : nil;
 NSString *zone = nil;
 int liveCount = 0;
 if ([live isKindOfClass:NSDictionary.class] && [live[@"zone"] isKindOfClass:NSString.class]
     && [live[@"count"] isKindOfClass:NSNumber.class] && [live[@"at"] isKindOfClass:NSNumber.class]
     && std::abs(epoch - [live[@"at"] doubleValue]) < 4.0) {
   zone = live[@"zone"];
   liveCount = std::clamp([live[@"count"] intValue], 0, 10000);
 }
 crowdSource = @"模拟";
  NSMutableArray* P = [NSMutableArray array];
 auto& H = gn::hotspots();
 for (size_t k = 0; k < H.size(); k++) {
  double fill = yl_demo::occupancy(k,epoch);
  int persons = int(std::lround(H[k].capacity * fill));
  if (zone && [H[k].name isEqualToString:zone]) {
    persons = liveCount;
    crowdSource = [NSString stringWithFormat:@"%@推理演示 %d人 · 其余模拟",zone,persons];
  }
  if (getenv("YL_FLOW_TRACE") && (k==16 || [H[k].name isEqualToString:zone]))
     fprintf(stderr,"flow %s %d %s\n",H[k].name.UTF8String,persons,crowdSource.UTF8String);
  [P addObject:@{@"name": H[k].name, @"count": @(persons), @"capacity": @(H[k].capacity), @"radius": @(H[k].radiusM)}];
 }
 [self applyCrowd:@{@"points": P} names:nil];
}
// ---------- 游客模拟 ----------
static float gnRand() { return float(arc4random_uniform(1u << 24)) / float(1u << 24); }
- (void)prepareCells {
 if (!gridOK || !hotCells.empty() || hotWorld.empty()) return;
 simd_float2 a = [self worldOfCell:simd_make_int2(0, 0)], b = [self worldOfCell:simd_make_int2(10, 0)];
 cellWorld = simd_length(b - a) / 10;
 for (auto& hw : hotWorld) {
  std::vector<int> cells;
  if (hw.x < 1e8f) {
   simd_int2 c = [self cell:simd_make_double2(hw.x, hw.y)];
   size_t k = &hw - &hotWorld[0];
   float R = gn::hotspots()[k].radiusM / gn::MeterPerUnit * 1.7f / cellWorld;
   for (int grow = 0; grow < 4 && cells.size() < 40; grow++, R *= 1.6f) {
    cells.clear(); int r = int(std::ceil(R));
    for (int y = c.y - r; y <= c.y + r; y++) for (int x = c.x - r; x <= c.x + r; x++) {
     uint8_t q = grid.at(x, y);
     if (q && q <= 2 && float((x - c.x) * (x - c.x) + (y - c.y) * (y - c.y)) <= R * R) cells.push_back(y * grid.w + x);
    }
   }
  }
  hotCells.push_back(cells);
 }
}
- (simd_float2)randomCellOf:(int)hot near:(simd_float2)g within:(float)r {
 if(hot<0||size_t(hot)>=hotCells.size()||hotCells[hot].empty())return g;
 auto& C = hotCells[hot];
 for (int t = 0; t < 8; t++) {
  int id = C[arc4random_uniform(uint32_t(C.size()))];
  simd_float2 q = simd_make_float2(id % grid.w + .2f + .6f * gnRand(), id / grid.w + .2f + .6f * gnRand());
  if (r <= 0 || (simd_length(q - g) < r && grid.clear(simd_make_int2(int(g.x), int(g.y)), simd_make_int2(int(q.x), int(q.y)), 2))) return q;
 }
 return g;
}
// 按各点人数增减模拟游客：约 3 人一条豚鼓鼓（每点最多 90 条）
- (void)syncAgents {
 [self prepareCells];
 auto C = link->getCrowd(); if (!C || hotCells.empty()) return;
 std::vector<int> want(hotCells.size(), 0);
 auto& H = gn::hotspots();
 for (auto& c : *C) for (size_t k = 0; k < H.size(); k++)
  if (simd_length(hotWorld[k] - c.xy) < 1 && !hotCells[k].empty()) want[k] = std::clamp(int(std::lround(c.count / 3.f)), 0, 90);
 std::vector<int> have(hotCells.size(), 0);
 std::vector<Agent> keep;
 for (auto& a : agents) if (have[a.hot] < want[a.hot]) { have[a.hot]++; keep.push_back(a); }
 for (size_t k = 0; k < want.size(); k++)
  for (; have[k] < want[k]; have[k]++) {
   simd_float2 g = [self randomCellOf:int(k) near:{0, 0} within:0];
   keep.push_back({g, g, .7f + .6f * gnRand(), 3 * gnRand(), 6.2832f * gnRand(), int(k)});
  }
 agents.swap(keep);
}
- (void)stepAgents:(double)now {
 if (!link->crowdOn.load()) { if (!agents.empty()) { agents.clear(); link->setPeople(nullptr); } return; }
 float dt = simAt ? float(std::min(.1, now - simAt)) : 0; simAt = now;
 if (agents.empty() || cellWorld <= 0 || hotCells.size()!=hotWorld.size()) return;
 float perCell = cellWorld * float(gn::MeterPerUnit);  // 一格多少米
 for (auto& a : agents) {
  if (a.wait > 0) { a.wait -= dt; continue; }
  simd_float2 d = a.target - a.g; float L = simd_length(d);
  if (L < .3f) { a.wait = .5f + 4 * gnRand() * gnRand(); a.target = [self randomCellOf:a.hot near:a.g within:14]; continue; }
  simd_float2 n = a.g + d / L * std::min(L, a.speed * dt / perCell);
  uint8_t q = grid.at(int(n.x), int(n.y));
  if (!q || q > 2) { a.target = [self randomCellOf:a.hot near:a.g within:14]; continue; }  // 只走路面
  simd_float2 w0 = [self worldAt:a.g], w1 = [self worldAt:n];
  if (simd_length(w1 - w0) > 1e-4f) { float want = atan2f(w1.y - w0.y, w1.x - w0.x); a.heading += std::remainder(want - a.heading, 6.2832f) * std::min(1.f, dt * 6); }
  a.g = n;
 }
 // 身边拥挤度：6 m 内的人数（空间哈希），与所在客流点的拥挤度各占一半
 auto out = std::make_shared<std::vector<yl::GuideLink::Person>>(); out->reserve(agents.size());
 auto C = link->getCrowd();
 std::vector<float> hotLevel(hotCells.size(), 0);
 if (C) for (auto& c : *C) for (size_t k = 0; k < hotWorld.size(); k++) if (simd_length(hotWorld[k] - c.xy) < 1) hotLevel[k] = c.level;
 const float cs = 6 / float(gn::MeterPerUnit);
 std::unordered_map<int64_t, int> bins;
 std::vector<simd_float2> W; W.reserve(agents.size());
 for (auto& a : agents) { simd_float2 w = [self worldAt:a.g]; W.push_back(w); bins[(int64_t(std::floor(w.x / cs)) << 32) ^ uint32_t(int(std::floor(w.y / cs)))]++; }
 for (size_t i = 0; i < agents.size(); i++) {
  int bx = int(std::floor(W[i].x / cs)), by = int(std::floor(W[i].y / cs)), n = 0;
  for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { auto it = bins.find((int64_t(bx + dx) << 32) ^ uint32_t(by + dy)); if (it != bins.end()) n += it->second; }
  float local = std::clamp((n - 2) / 22.f, 0.f, 1.f);
  out->push_back({W[i], agents[i].heading, std::clamp(.5f * local + .5f * hotLevel[agents[i].hot], 0.f, 1.f), agents[i].hot});
 }
 link->setPeople(out);
}
- (simd_float2)worldAt:(simd_float2)g {
 if(fine)return simd_make_float2(fx0+g.x*fcell,fy0+g.y*fcell);
 auto w = toWorld(simd_make_double2(g.x / gscale, g.y / gscale));
 return simd_make_float2(float(w.x), float(w.y));
}
- (NSString*)crowdTextNear:(simd_double2)world {
 if (!link->crowdOn.load()) return nil;
 auto C = link->getCrowd(); if (!C) return nil;
 for (size_t i = 0; i < C->size() && i < crowdNamed.size(); i++) {
  auto& k = (*C)[i];
  if (simd_length(simd_make_float2(float(world.x), float(world.y)) - k.xy) <= k.radius * 1.2f) {
   NSString* lv = gn::levelName(k.level);
   return [NSString stringWithFormat:@"当前人流%@", lv];
  }
 }
 return nil;
}
@end
