#pragma once
// Shared offline-survey reader for Mac and iOS. No UI, no raw GPS storage or networking.
// One immutable graph per source scene. All distance inputs ending in M are metres.
// In-memory coordinates use the original engine frame. Angles pass through unchanged.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <queue>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <CommonCrypto/CommonDigest.h>
namespace yl::walk {
using Index=uint32_t;
constexpr Index none=~Index(0);
struct Header {
 char magic[8];
 uint32_t bytes,version,count,width,height,stride;
 float x0,y0,ds,unit,rad,step,head,eye;
 double lon,lat,cx,cy,xx,xy,yx,yy;
 uint8_t scene[32],digest[32];
};
struct Node {
 uint32_t key; int16_t zmm; uint8_t links,policy; uint32_t area;
 uint8_t gap,levels; uint16_t shape;
};
static_assert(sizeof(Header)==192&&sizeof(Node)==16);
struct XY {double x=0,y=0;};
struct At {double x=0,y=0,z=0;};
inline double range(XY a,XY b){return std::hypot(a.x-b.x,a.y-b.y);}
inline XY xy(At p){return {p.x,p.y};}
enum Flag : uint8_t {Open=1,Ingress=2,Sky=4,Lower=8,Guide=16,Simulation=32,Lock=64,Reference=128};
struct Graph {
 Header h{};
 std::vector<Node> nodes;
 static std::string hex(const uint8_t* p){
  std::string s;
  for(int i=0;i<32;i++){s+="0123456789abcdef"[p[i]>>4];s+="0123456789abcdef"[p[i]&15];}
  return s;
 }
 // expected must come from the scene release manifest. Never take it from GPS.
 void load(const std::string& file,const std::string& expected){
  Graph tmp;
  tmp.read(file,expected);
  *this=std::move(tmp);
 }
 private:
 void read(const std::string& file,const std::string& expected){
  auto valid=[](bool ok){if(!ok)throw std::runtime_error("YLWalk: incomplete/corrupt or mismatched pedestrian survey");};
  std::ifstream src(file,std::ios::binary|std::ios::ate);
  auto n=src.tellg();
  valid(src.good()&&n>=std::streamoff(sizeof(h)));
  src.seekg(0);src.read((char*)&h,sizeof(h));
  valid(src.good()&&!memcmp(h.magic,"YLWalk2",8)&&h.version==2&&h.bytes==sizeof(h)&&h.stride==sizeof(Node));
  valid(h.width>1&&h.height>1&&uint64_t(h.width)*h.height<none/2&&h.count>0&&h.count<50000000);
  valid(std::streamoff(sizeof(h)+size_t(h.count)*sizeof(Node))==n);
  valid(h.ds>=.03124f&&h.ds<=1&&h.unit>.1&&h.unit<10&&h.head>h.eye&&h.eye>0&&h.rad>0&&h.step>0);
  valid(std::abs(h.x0)<1e5&&std::abs(h.y0)<1e5&&std::isfinite(h.cx+h.cy+h.lon+h.lat));
  double det=h.xx*h.yy-h.yx*h.xy;
  valid(std::isfinite(det)&&std::abs(det)>1.);
  valid(expected.size()==64&&expected==hex(h.scene));
  nodes.resize(h.count);
  src.read((char*)nodes.data(),nodes.size()*sizeof(Node));valid(src.good());
  CC_SHA256_CTX ctx;unsigned char digest[CC_SHA256_DIGEST_LENGTH];
  CC_SHA256_Init(&ctx);CC_SHA256_Update(&ctx,&h,160);
  CC_SHA256_Update(&ctx,nodes.data(),(CC_LONG)(nodes.size()*sizeof(Node)));
  CC_SHA256_Final(digest,&ctx);valid(!memcmp(digest,h.digest,32));
  // Linear-time reciprocal validation, including the target layer bit for each direction.
  Index cur[4]={};
  for(Index i=0;i<nodes.size();i++){
   auto r=nodes[i];
   valid((!i||r.key>nodes[i-1].key)&&r.key/2<h.width*h.height&&r.area&&r.zmm>0);
   valid(((r.policy&Lower)!=0)==bool(r.key&1)&&!(r.levels&~r.links));
   valid(!(r.policy&Open)||!(r.policy&Lock));
   valid(!(r.policy&(Simulation|Ingress))||(r.policy&Open));
   for(int d=0;d<8;d++)if(r.links&(1<<d)){
    auto k=nearKey(i,d);valid(k!=none);
    if(d>=4){
     // Mirror of one validated forward edge. Reject orphan reverse edges too.
     continue;
    }
    auto& j=cur[d];
    while(j<nodes.size()&&nodes[j].key/2<k/2)++j;
    Index q=j;
    if(q<nodes.size()&&nodes[q].key!=k)++q;
    valid(q<nodes.size()&&nodes[q].key==k&&nodes[q].area==r.area&&nearKey(q,d+4)==r.key);
    valid(std::abs(int(r.zmm)-int(nodes[q].zmm))<=h.step*1000+1.1);
   }
  }
  // Reverse links are independently generated. Require matching cardinalities in all planes.
  for(int d=0;d<4;d++){
   int64_t cnt=0;
   for(const auto&v:nodes)cnt+=bool(v.links&(1<<d))-bool(v.links&(16<<d));
   valid(!cnt);
  }
 }
 public:
 XY world(double lon,double lat)const{
  double a=lon-h.lon,b=lat-h.lat;
  return {h.cx+a*h.xx+b*h.yx,h.cy+a*h.xy+b*h.yy};
 }
 XY wgs(XY p)const{
  double dx=p.x-h.cx,dy=p.y-h.cy,det=h.xx*h.yy-h.xy*h.yx;
  return {h.lon+(dx*h.yy-dy*h.yx)/det,h.lat+(dy*h.xx-dx*h.xy)/det};
 }
 Index nearKey(Index i,int dir)const{
  static constexpr int dx[]={1,1,0,-1,-1,-1,0,1},dy[]={0,1,1,1,0,-1,-1,-1};
  if(i>=nodes.size()||dir<0||dir>=8||!(nodes[i].links&(1<<dir)))return none;
  const auto& n=nodes[i];int ix=int((n.key/2)%h.width)+dx[dir],iy=int((n.key/2)/h.width)+dy[dir];
  if(uint32_t(ix)>=h.width||uint32_t(iy)>=h.height)return none;
  return 2*(iy*h.width+ix)+((n.levels>>dir)&1);
 }
 Index find(Index k)const{
  if(k==none)return none;
  auto j=std::lower_bound(nodes.begin(),nodes.end(),k,[](const Node& n,Index x){return n.key<x;});
  return (j!=nodes.end()&&j->key==k)?Index(j-nodes.begin()):none;
 }
 Index next(Index i,int d)const{return find(nearKey(i,d));}
 bool allowed(Index i,uint8_t mask=Open)const{
  return i<nodes.size()&&!(nodes[i].policy&Lock)&&(nodes[i].policy&mask)==mask;
 }
 At at(Index i)const{
  const auto& r=nodes.at(i);
  return {h.x0+((r.key/2)%h.width+.5)*h.ds,h.y0+((r.key/2)/h.width+.5)*h.ds,r.zmm*.001};
 }
 double distanceM(Index i,Index j)const{
  auto a=at(i),b=at(j);
  return std::hypot(range(xy(a),xy(b)),a.z-b.z)*h.unit;
 }
 Index layer(XY p,int L=0)const{
  double u=(p.x-h.x0)/h.ds,v=(p.y-h.y0)/h.ds;
  if(!(u>=0&&u<h.width&&v>=0&&v<h.height)||(L!=0&&L!=1))return none;
  return find(2*(Index(v)*h.width+Index(u))+unsigned(L));
 }
 Index floor(At ground,uint8_t policy=Open,double toleranceM=.25)const{
  auto point=xy(ground);
  Index best=none;double gap=toleranceM;
  for(int level:{0,1}){
   auto z=layer(point,level);
   if(!allowed(z,policy))continue;
   double d=std::abs(at(z).z-ground.z)*h.unit;
   if(d<=gap){best=z;gap=d;}
  }
  return best;
 }
 // Only for registration of a *known* point. Never use this as a raw GPS nearest-road query.
 Index anchor(At trusted,uint8_t mask=Simulation,double toleranceM=.24)const{
  auto i=floor(trusted,mask,.14);
  return i!=none&&range(xy(trusted),xy(at(i)))*h.unit<=toleranceM?i:none;
 }
};

struct Fix {
 double time,lon,lat,accuracyM,heading,pitch;
};
enum class Status : unsigned {
 Located,Matched,Stationary,MissingAnchor,OutOfOrder,Invalid,Unreliable,Timeout,Outlier,ConflictingRoad,NoPath,Ambiguous
};
inline const char* reason(Status s){
 static constexpr const char* names[]={"located","matched","stationary","registration","stale","invalid","accuracy","timeout","outlier","conflict","blocked","ambiguous"};
 return names[unsigned(s)];
}
struct Update {
 Status status=Status::MissingAnchor;
 Fix observed{};
 XY raw{},correctedWGS{},deltaM{};
 At eye{};
 double errorM=0,routeM=0;
 Index node=none;
 // Always animate along this polyline (from previous node to new node).
 // A direct lerp or straight-line shortcut could clip the inside corner.
 std::vector<Index> course{};
 bool held()const {return status>Status::Stationary;}
};
struct Tracker {
 const Graph& g;
 Index last=none;
 uint8_t mask;
 double accepted=-1.e20,seen=-1.e20;
 double eyeM=1.60;
 explicit Tracker(const Graph& graph,uint8_t permit=Simulation):g(graph),mask(permit){}
 void reset(){last=none;accepted=seen=-1.e20;}
 // QR, manually confirmed entrance, or already validated approach, never an estimate.
 bool registerAt(At point,double t){
  auto a=g.anchor(point,mask);
  if(a==none||!std::isfinite(t))return false;
  last=a;accepted=t;seen=t;return true;
 }
 At eye(Index i)const{
  auto p=g.at(i);p.z+=std::clamp(eyeM,1.20,1.67)/g.h.unit;return p;
 }
 Update update(const Fix& f){
  Update out;
  out.observed=f;out.raw=g.world(f.lon,f.lat);
  auto finish=[&](Status why)->Update{
   out.status=why;out.node=last;
   if(last!=none){
    out.eye=eye(last);out.correctedWGS=g.wgs(xy(out.eye));
    out.deltaM={(out.eye.x-out.raw.x)*g.h.unit,(out.eye.y-out.raw.y)*g.h.unit};
    out.errorM=std::hypot(out.deltaM.x,out.deltaM.y);
    if(out.course.empty())out.course.push_back(last);
   }
   return std::move(out);
  };
  if(!(std::isfinite(f.time)&&std::isfinite(f.lon)&&std::isfinite(f.lat)&&std::isfinite(f.accuracyM)&&
       std::isfinite(f.heading)&&std::isfinite(f.pitch))||f.accuracyM<=0||std::abs(f.lon)>180||std::abs(f.lat)>90)return finish(Status::Invalid);
  if(f.time<=seen)return finish(Status::OutOfOrder);
  seen=f.time;
  if(!std::isfinite(out.raw.x+out.raw.y))return finish(Status::Invalid);
  if(f.accuracyM>8.)return finish(Status::Unreliable);
  if(last==none){
   // A cold fix requires good accuracy, open sky and a full uncertainty disc on one
   // unambiguous layer. Otherwise wait for better localisation or known entrance.
   if(f.accuracyM>1.10)return finish(Status::MissingAnchor);
   auto i=g.layer(out.raw);
   if(!g.allowed(i,mask)||!(g.nodes[i].policy&Sky))return finish(Status::MissingAnchor);
   const double cell=g.h.ds*g.h.unit;
   int r=int(std::ceil((f.accuracyM+.17)/cell+.75));
   auto centre=g.at(i);
   for(int y=-r;y<=r;y++)for(int x=-r;x<=r;x++){
    XY q{centre.x+x*g.h.ds,centre.y+y*g.h.ds};
    if(range(q,out.raw)*g.h.unit>f.accuracyM+.17+.715*cell)continue;
    auto j=g.layer(q);
    if(!g.allowed(j,mask)||g.layer(q,1)!=none||g.nodes[j].area!=g.nodes[i].area||
       (g.nodes[j].links!=255)||std::abs(g.at(j).z-centre.z)*g.h.unit>.19)return finish(Status::Ambiguous);
   }
   last=i;accepted=f.time;
   return finish(Status::Located);
  }
  double dt=f.time-accepted;
  if(dt>6.)return finish(Status::Timeout);
  auto origin=g.at(last);
  const double step=g.h.unit*g.h.ds;
  const double rawDistance=range(out.raw,xy(origin))*g.h.unit;
  // Strictly bound *path* length at 2.35 m/s including vertical
  // rises, rather than the displacement chord between levels.
  const double limit=std::min(7.5,dt*2.35);
  const double slack=std::clamp(f.accuracyM*.88+.16,.28,2.65);
  if(rawDistance>limit+slack)return finish(Status::Outlier);
  const int radius=int(std::ceil(limit/step))+1,w=radius*2+1;
  const auto key0=g.nodes[last].key;
  const int x0=int((key0/2)%g.h.width)-radius,y0=int((key0/2)/g.h.width)-radius;
  auto loc=[&](Index key){
   int x=int((key/2)%g.h.width)-x0,y=int((key/2)/g.h.width)-y0;
   return ((x+y*w)<<1)+int(key&1);
  };
  auto inside=[&](Index key){
   if(key==none)return false;
   int x=int((key/2)%g.h.width)-x0,y=int((key/2)/g.h.width)-y0;
   return x>=0&&x<w&&y>=0&&y<w;
  };
  struct Record {double cost=1.e20;Index prev=none;};
  std::vector<Record> visitor(size_t(w)*w*2);
  using Pair=std::pair<double,Index>;
  std::priority_queue<Pair,std::vector<Pair>,std::greater<Pair>> todo;
  visitor[loc(key0)].cost=0;todo.emplace(0,last);
  double best=1e20,residual=1e20;
  Index goal=last;
  while(!todo.empty()){
   auto [c,i]=todo.top();todo.pop();
   if(c>visitor[loc(g.nodes[i].key)].cost)continue;
   auto p=g.at(i);
   double dist=range(xy(p),out.raw)*g.h.unit;
   // Reject a route going around a barrier to the closest XY point, even if
   // the two roads reconnect further away. Prefer the original side.
   double chord=range(xy(p),xy(origin))*g.h.unit;
   if(c<=1.32*chord+std::max(.24,1.4*step)){
    double score=dist+.035*c+.36*std::max(0.,c-1.08*chord);
    if((mask&Simulation)&&!(g.nodes[i].policy&Reference))
     score+=std::clamp((f.accuracyM-.7)*.43,0.,1.58);
    if(score<best){best=score;goal=i;residual=dist;}
   }
   for(int dir=0;dir<8;dir++){
    auto k=g.nearKey(i,dir);if(!inside(k))continue;
    auto& a=visitor[loc(k)];
    if(c+step*.99999>=a.cost)continue;
    Index j=g.find(k);
    if(!g.allowed(j,mask)||g.nodes[j].area!=g.nodes[last].area)continue;
    double cost=c+g.distanceM(i,j);
    if(cost>limit||cost>=a.cost)continue;
    a.cost=cost;a.prev=i;
    todo.emplace(cost,j);
   }
  }
  // Explicit unconnected roads, including dedicated spans, are vetoes, not
  // substitute anchors. A surface directly overhead does not override a lower deck.
  auto upper=g.layer(out.raw),lower=g.layer(out.raw,1);
  if(upper!=none&&lower==none&&g.nodes[upper].area!=g.nodes[last].area&&g.allowed(upper,Open))
   return finish(Status::ConflictingRoad);
  if(residual>slack)return finish(Status::NoPath);
  if(goal==last){
   // Repeated fix outside the uncertainty envelope must not renew a stale position.
   if(rawDistance<=std::max(.21,step)&&dt>=std::max(.11,1.52*step/2.35))accepted=f.time;
   return finish(Status::Stationary);
  }
  auto stepTo=[&](Index i)->const Record&{return visitor[loc(g.nodes[i].key)];};
  out.routeM=stepTo(goal).cost;
  for(Index i=goal;i!=none;i=stepTo(i).prev)out.course.push_back(i);
  std::reverse(out.course.begin(),out.course.end());
  last=goal;accepted=f.time;
  return finish(Status::Matched);
 }
};
} // namespace yl::walk
