#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <simd/simd.h>

namespace ylroads {
// Soft preference only. A sketched segment can pass over water or buildings.
// This field never modifies walkability, destination snapping or survey classes.
struct Field {
 std::vector<uint8_t> strength;
 template<class ToGrid>
 void build(int w,int h,float metresPerCell,ToGrid toGrid) {
  strength.assign(size_t(w)*h,0);
  struct Line { double x,y,u,v; };
  static constexpr Line lines[] = {
#include "TrunkLines.inc"
  };
  auto map=[&](double x,double y){return toGrid(simd_make_double2(x*12.375,y*17.5));};
  // Allow for registration errors. Overlapping itineraries do not stack.
  double radius=13/metresPerCell;
  for(const Line& l:lines){
   auto a=map(l.x,l.y), b=map(l.u,l.v), v=b-a;
   double vv=simd_dot(v,v); if(vv<1e-9)continue;
   int x0=std::max(0,int(std::min(a.x,b.x)-radius)), x1=std::min(w-1,int(std::max(a.x,b.x)+radius));
   int y0=std::max(0,int(std::min(a.y,b.y)-radius)), y1=std::min(h-1,int(std::max(a.y,b.y)+radius));
   for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){
    auto p=simd_make_double2(x+.5,y+.5)-a;
    double t=std::clamp(simd_dot(p,v)/vv,0.,1.);
    double d=simd_length(p-v*t)*metresPerCell;
    auto &q=strength[size_t(y)*w+x];
    q=std::max(q,uint8_t(255*std::clamp((13.-d)/9.,0.,1.)));
   }
  }
 }
};
}

namespace ylroads {
// Only prefer roads. A diagram or a route through a zone centre is not proof of access.
// Surveyed pavement/guide roads + underpasses (1..4); 8 is an uncertain
// guide alignment on the fine map but grass on the raw guide.
inline float weight(int c,uint8_t strength,bool fine) {
 if(c<=4)return float(c)*(1.f+.55f*(1.f-strength/255.f));
 if(c==8 && fine)return 12.f;
 return c*2.f;
}
// Check all cells between two cell centres. On exact corner crossings,
// neither flank may be blocked.
template<class Grid>
bool straight(const Grid& g,simd_int2 a,simd_int2 b,int limit,int minPref) {
 int dx=std::abs(b.x-a.x),dy=std::abs(b.y-a.y);
 int sx=b.x>a.x?1:-1,sy=b.y>a.y?1:-1;
 int x=a.x,y=a.y,i=0,j=0;
 for(;;){
  int c=g.at(x,y);
  if(!c||c>limit||g.pref(x,y)<minPref)return false;
  if(i==dx && j==dy)return true;
  int cmp=(2*i+1)*dy-(2*j+1)*dx;
  if(!cmp && (!g.at(x+sx,y)||!g.at(x,y+sy)))return false;
  if(cmp<=0){x+=sx;i++;}
  if(cmp>=0){y+=sy;j++;}
 }
}
// Bound lookahead to avoid the old cubic scan on long runs of edge cells.
template<class Grid>
std::vector<simd_int2> simplify(const Grid& g,const std::vector<simd_int2>& path) {
 std::vector<simd_int2> out{path.front()};
 for(size_t i=0;i+1<path.size();){
  size_t end=std::min(i+128,path.size()-1), best=i+1;
  int low=255,high=0,pref=255;
  for(size_t j=i;j<=end;j++){
   auto p=path[j]; int c=g.at(p.x,p.y);
   low=std::min(low,c);high=std::max(high,c);pref=std::min(pref,g.pref(p.x,p.y));
   if(j<=i+1)continue;
   if(high>4 && low<=4)break;
   if(straight(g,path[i],p,low<=2?2:high,pref-24))best=j;
  }
  i=best; out.push_back(path[i]);
 }
 return out;
}
}
