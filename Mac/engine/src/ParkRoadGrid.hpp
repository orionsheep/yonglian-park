#pragma once
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <CoreGraphics/CoreGraphics.h>
#include <queue>
#include <climits>
#include "TrunkRoad.hpp"
namespace gn {
struct Grid {
 ylroads::Field trunk;
 bool surveyed=false;
 int pref(int x,int y) const {return trunk.strength.empty()?0:trunk.strength[size_t(y)*w+x];}
 float travel(int x,int y) const {return ylroads::weight(at(x,y),pref(x,y),surveyed);}
 // Traverse every cell intersected by a rounded turn, including subpixel slivers.
 bool chord(simd_double2 a,simd_double2 b,int limit) const {
  int x=int(floor(a.x)),y=int(floor(a.y)),ex=int(floor(b.x)),ey=int(floor(b.y));
  int sx=b.x>a.x?1:-1,sy=b.y>a.y?1:-1;
  double dx=fabs(b.x-a.x),dy=fabs(b.y-a.y);
  for(;;){
   int c=at(x,y);
   if(!c||c>limit)return false;
   if(x==ex && y==ey)return true;
   double tx=fabs((x+(sx>0))-a.x)*dy,ty=fabs((y+(sy>0))-a.y)*dx;
   if(x==ex)y+=sy;
   else if(y==ey)x+=sx;
   else if(tx<ty)x+=sx;
   else if(ty<tx)y+=sy;
   else {if(!at(x+sx,y)||!at(x,y+sy))return false;x+=sx;y+=sy;}
  }
 }
 // Allow uncertain diagram pixels only next to roads, never across water.
 void prepareGuide() {
  auto raw=cost;
  for(int y=0;y<h;y++)for(int x=0;x<w;x++){
   int i=y*w+x;
   if(raw[i]<=4)continue;
   bool near=false;
   for(int j=std::max(y-1,0);j<=std::min(y+1,h-1);j++)
    for(int k=std::max(x-1,0);k<=std::min(x+1,w-1);k++){
     auto c=raw[j*w+k];near|=c>0&&c<=2;
    }
   if(!near)cost[i]=0;
  }
  connect();markNetwork(60);
 }
 int w = 0, h = 0; double scale = .5;
 std::vector<uint8_t> cost;
 bool load(NSString* path) {
  CGImageSourceRef src = CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], nullptr);
  if (!src) return false;
  CGImageRef im = CGImageSourceCreateImageAtIndex(src, 0, nullptr); CFRelease(src);
  if (!im) return false;
  w = int(CGImageGetWidth(im)); h = int(CGImageGetHeight(im)); cost.assign(size_t(w) * h, 0);
  CGColorSpaceRef cs = CGColorSpaceCreateDeviceGray();
  CGContextRef c = CGBitmapContextCreate(cost.data(), w, h, 8, w, cs, uint32_t(kCGImageAlphaNone));
  CGColorSpaceRelease(cs);
  CGContextDrawImage(c, CGRectMake(0, 0, w, h), im); CGContextRelease(c); CGImageRelease(im);
  return true;
 }
 uint8_t at(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0 : cost[size_t(y) * w + x]; }
 // 连通块：起终点只吸附到与主路网连通的格子（水池中间的小岛、楼顶这类孤立格吸附过去也走不到）
 std::vector<uint8_t> inMain;   // 与主路网（最大连通块）连通
 void connect() {
  std::vector<int32_t> comp(size_t(w) * h, -1); std::vector<int> stack, sizes;
  const int DX[8] = {1, -1, 0, 0, 1, 1, -1, -1}, DY[8] = {0, 0, 1, -1, 1, -1, 1, -1};
  for (int s0 = 0; s0 < w * h; s0++) {
   if (!cost[s0] || comp[s0] >= 0) continue;
   int id = int(sizes.size()), n = 0; comp[s0] = id; stack.push_back(s0);
   while (!stack.empty()) {
    int u = stack.back(); stack.pop_back(); n++; int ux = u % w, uy = u / w;
    for (int k = 0; k < 8; k++) {
     int vx = ux + DX[k], vy = uy + DY[k]; if (!at(vx, vy)) continue;
     if (k >= 4 && (!at(ux + DX[k], uy) || !at(ux, uy + DY[k]))) continue;   // 与 A* 同样不切角
     int v = vy * w + vx; if (comp[v] < 0) { comp[v] = id; stack.push_back(v); }
    }
   }
   sizes.push_back(n);
  }
  int32_t mainComp = int32_t(std::max_element(sizes.begin(), sizes.end()) - sizes.begin());
  inMain.resize(comp.size()); for (size_t i = 0; i < comp.size(); i++) inMain[i] = comp[i] == mainComp;
 }
 // 成片的路：代价 ≤ 4 的格子按 4 邻域连成的块，面积够大才算路网（导览图上的景点图标是浅色小圆块，会被当成广场，不能当吸附目标）
 std::vector<uint8_t> network;
 void markNetwork(int minCells) {
  network.assign(size_t(w) * h, 0); std::vector<int> seen(size_t(w) * h, 0), stack, members;
  const int DX[4] = {1, -1, 0, 0}, DY[4] = {0, 0, 1, -1};
  for (int s0 = 0; s0 < w * h; s0++) {
   if (seen[s0] || !cost[s0] || cost[s0] > 4) continue;
   members.clear(); seen[s0] = 1; stack.push_back(s0);
   while (!stack.empty()) {
    int u = stack.back(); stack.pop_back(); members.push_back(u); int ux = u % w, uy = u / w;
    for (int k = 0; k < 4; k++) { int vx = ux + DX[k], vy = uy + DY[k]; uint8_t c = at(vx, vy); if (!c || c > 4) continue; int v = vy * w + vx; if (!seen[v]) { seen[v] = 1; stack.push_back(v); } }
   }
   if (int(members.size()) >= minCells) for (int u : members) network[u] = 1;
  }
 }
 bool ok(int x, int y, int maxCost) const {
  uint8_t c = at(x, y);
  if (!c || c > maxCost) return false;
  size_t i = size_t(y) * w + x;
  if (!inMain.empty() && !inMain[i]) return false;
  if (maxCost <= 2 && !network.empty() && !network[i]) return false;
  return true;
 }
 bool snapXY(simd_int2& p, int maxCost, int radius) const {
  // Find the closest connected road by Euclidean distance. A narrow
  // passage with a small clearance penalty beats a far-away main path.
  int limit=surveyed?4:maxCost, best=INT_MAX;
  simd_int2 out=p;
  for(int y=std::max(0,p.y-radius);y<=std::min(h-1,p.y+radius);++y)
   for(int x=std::max(0,p.x-radius);x<=std::min(w-1,p.x+radius);++x){
    int dx=x-p.x,dy=y-p.y,d2=dx*dx+dy*dy;
    if(d2>radius*radius||d2>=best||!ok(x,y,limit))continue;
    int val=d2+(at(x,y)>2?12:0);
    if(val<best){best=val;out=simd_make_int2(x,y);}
   }
  if(best==INT_MAX)return false;
  p=out;return true;
 }
 bool clear(simd_int2 a, simd_int2 b, int maxCost) const {
  int n = std::max(std::abs(b.x - a.x), std::abs(b.y - a.y));
  for (int i = 0; i <= n; i++) {
   double t = n ? double(i) / n : 0;
   uint8_t c = at(int(std::lround(a.x + (b.x - a.x) * t)), int(std::lround(a.y + (b.y - a.y) * t)));
   if (!c || c > maxCost) return false;
  }
  return true;
 }
 std::vector<simd_int2> astar(simd_int2 s, simd_int2 g) const {
  size_t N = size_t(w) * h;
  std::vector<float> dist(N, 1e30f); std::vector<int> from(N, -1);
  using Q = std::pair<float, int>;
  std::priority_queue<Q, std::vector<Q>, std::greater<Q>> open;
  auto id = [&](int x, int y) { return y * w + x; };
  auto hfun = [&](int x, int y) { float dx = std::abs(x - g.x), dy = std::abs(y - g.y); return (dx + dy) + (1.4142f - 2) * std::min(dx, dy); };
  dist[id(s.x, s.y)] = 0; open.push({hfun(s.x, s.y), id(s.x, s.y)});
  const int DX[8] = {1, -1, 0, 0, 1, 1, -1, -1}, DY[8] = {0, 0, 1, -1, 1, -1, 1, -1};
  int goal = id(g.x, g.y);
  while (!open.empty()) {
   auto [f, u] = open.top(); open.pop();
   if (u == goal) break;
   int ux = u % w, uy = u / w;
   if (f - hfun(ux, uy) > dist[u] + 1e-3f) continue;
   for (int k = 0; k < 8; k++) {
    int vx = ux + DX[k], vy = uy + DY[k]; uint8_t c = at(vx, vy);
    if (!c) continue;
    if (k >= 4 && (!at(ux + DX[k], uy) || !at(ux, uy + DY[k]))) continue;
    float step = (k < 4 ? 1.f : 1.4142f) * (travel(vx,vy) + travel(ux,uy)) * .5f;
    int v = id(vx, vy);
    if (dist[u] + step < dist[v]) { dist[v] = dist[u] + step; from[v] = u; open.push({dist[v] + hfun(vx, vy), v}); }
   }
  }
  std::vector<simd_int2> path;
  if (from[goal] < 0 && goal != id(s.x, s.y)) return path;
  for (int v = goal; v >= 0; v = from[v]) path.push_back(simd_make_int2(v % w, v / w));
  std::reverse(path.begin(), path.end());
  return ylroads::simplify(*this,path);
 }
};
}
