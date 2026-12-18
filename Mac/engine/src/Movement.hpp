#pragma once
#include "WorldContact.hpp"
namespace yl {
inline float sat(float x){return std::clamp(x,0.f,1.f);}
inline F3 v3(float z){return F3{0,0,z};}
inline F3 hv(F3 p){return F3{p.x,p.y,0};}
inline float dot3(F3 a,F3 b){return simd_dot(a,b);}
inline float triangleHeight(const Tri&t,F3 p,float cutoff){
 if(std::abs(t.normal.z)<cutoff)return -1.e9f;
 F3 x=t.b-t.a,y=t.c-t.a,q=p-t.a;
 double area=double(x.x)*y.y-double(x.y)*y.x;
 if(std::abs(area)<1.e-14)return -1.e9f;
 double u=(double(q.x)*y.y-double(q.y)*y.x)/area;
 double w=(double(q.y)*x.x-double(q.x)*x.y)/area;
 if(u<-.000002||w<-.000002||u+w>1.000002)return -1.e9f;
 return t.a.z+float(u*x.z+w*y.z);
}
inline F3 segmentPoint(F3 a,F3 b,F3 p){
 auto e=b-a;
 return a+e*sat(dot3(p-a,e)/std::max(dot3(e,e),.0000000001f));
}
inline F3 nearest(const Tri&t,F3 p){
 auto a=t.a,b=t.b,c=t.c;
 auto x=b-a,y=c-a,u=p-a;
 float ax=dot3(x,u),ay=dot3(y,u);
 if(ax<=0&&ay<=0)return a;
 float bx=dot3(x,p-b),by=dot3(y,p-b);
 if(bx>=0&&by<=bx)return b;
 float C=ax*by-bx*ay;
 if(C<=0&&ax>=0&&bx<=0)return segmentPoint(a,b,p);
 float cx=dot3(x,p-c),cy=dot3(y,p-c);
 if(cy>=0&&cx<=cy)return c;
 float B=cx*ay-ax*cy;
 if(B<=0&&ay>=0&&cy<=0)return segmentPoint(a,c,p);
 float A=bx*cy-cx*by;
 if(A<=0&&(by-bx)>=0&&(cx-cy)>=0)return segmentPoint(b,c,p);
 return p-t.normal*dot3(u,t.normal);
}

// Direction from the closest point on an edge to the vertical segment.
inline F3 gapAtEdge(F3 a,F3 b,F3 lower,float height){
 F3 tangent=hv(b-a);float span=dot3(tangent,tangent);
 float t=sat(dot3(hv(lower-a),tangent)/std::max(span,1.e-13f));
 if(span<=1.e-13f)t=sat((lower.z+.5f*height-a.z)/((std::abs(b.z-a.z)>1.e-9f)?(b.z-a.z):.000001f));
 F3 p=a+(b-a)*t;
 float z=std::clamp(p.z-lower.z,0.f,height);
 return lower+v3(z)-p;
}
inline F3 closestToCapsule(const Tri&t,F3 a,float length){
 auto gap=a-nearest(t,a);
 if(length<=0)return gap;
 auto best=[&](F3 v){if(simd_length_squared(v)<simd_length_squared(gap))gap=v;};
 F3 b=a+v3(length);
 best(b-nearest(t,b));
 float z=triangleHeight(t,a,.0001f);
 if(z>=a.z&&z<=b.z)return F3{};
 best(gapAtEdge(t.a,t.b,a,length));
 best(gapAtEdge(t.b,t.c,a,length));
 best(gapAtEdge(t.c,t.a,a,length));
 return gap;
}

struct ContactPatch {
 vector<Tri> tris;
 void collect(const WorldContact&space,F3 start,F3 end,float xy,float bottom,float top){
  Bounds box;box.push(start);box.push(end);
  box.lo-=F3{xy,xy,bottom};box.hi+=F3{xy,xy,top};
  tris.clear();space.visit(box,[&](Tri t){tris.push_back(t);});
 }
 struct Support {
  float elevation=-1.e8f;
  U mat=NO_ROOT,shape=NO_ROOT;
  bool wet=true;
  bool usable()const{return elevation>.062f&&!wet&&mat!=NO_ROOT;}
 };
 Support support(F3 xy,float top,float bottom)const{
  Support best;
  for(const auto&q:tris){
   if((q.flags&(1u<<30))||std::abs(q.normal.z)<.60f)continue;
   float h=triangleHeight(q,xy,.60f);
   if(h>top||h<bottom||h<best.elevation)continue;
   best.elevation=h;best.mat=q.material;best.shape=q.shape;best.wet=(q.flags&Reservoir)!=0;
  }
  return best;
 }
 Support foothold(F3 p,float step=.257f,float drop=.64f)const{
  Support high;
  constexpr float side=.046f;
  for(F3 off:std::array<F3,5>{F3{0,0,0},F3{side,0,0},F3{-side,0,0},F3{0,side,0},F3{0,-side,0}}){
   auto q=support(p+off,p.z+step,p.z-drop);
   if(q.elevation>high.elevation)high=q;
  }
  return high;
 }
 struct Blocking {
  float depth=0;
  F3 n={};
  U model=NO_ROOT;
 };
 Blocking obstruction(F3 lower,float len,float radius,F3 direction={}) const {
  Blocking out{};
  Bounds volume{lower-radius,lower+radius+v3(len)};
  for(const auto&q:tris){
   if(!volume.touches(q.bounds()))continue;
   auto gap=closestToCapsule(q,lower,len);
   float rr=simd_length_squared(gap);
   float bound=radius-out.depth;
   if(rr>=bound*bound)continue;
   float dist=sqrtf(std::max(0.f,rr));
   F3 n=dist>1.e-6f?gap/dist:(dot3(direction,q.normal)>.0f?-q.normal:q.normal);
   out={radius-dist,n,q.shape};
  }
  return out;
 }
};
struct Travel {
 const WorldContact& world;
 ContactPatch patch;
 static constexpr float Eye=1.576f,Head=1.738f,FootRadius=.189f,FlyRadius=.122f;
 static constexpr float Stride=.268f;
 #ifdef YL_WINTER
 static constexpr F3 lowerLimit=F3{-420.f,-480.f,.144f};
 static constexpr F3 upperLimit=F3{319.f,319.f,395.f};
 #else
 static constexpr F3 lowerLimit=F3{-202.f,-152.f,.144f};
 static constexpr F3 upperLimit=F3{173.f,226.f,218.f};
 #endif
 bool blocked=false,edge=false; U contactId=NO_ROOT;
 struct BlockedLayer{U cell;float low,high;};
 static_assert(sizeof(BlockedLayer)==12);
 vector<BlockedLayer> sealed;
 explicit Travel(const WorldContact& domain):world(domain){
  patch.tris.reserve(8192);
#ifdef YL_ACCESS
  // Sparse indoor volumes are produced with the collision asset. Preserve open
  // space underneath a second storey and allow flight above the building.
  NSData* data=contents(world.s.dataRoot+"/closed.yc");
  NSDictionary *info=json(world.s.dataRoot+"/bounds.json");
  size_t n=u(info,@"count");
  require(n>0&&data.length==sizeof(BlockedLayer)*n,"Incorrect interior survey");
  sealed.resize(n);memcpy(sealed.data(),data.bytes,data.length);
  for(size_t i=0;i<n;i++){
   const auto& q=sealed[i];
   require(q.low<q.high&&q.cell<2960u*3200u&&(!i||q.cell>=sealed[i-1].cell),"Invalid survey interval");
  }
#endif
 }
 bool restricted(F3 eye)const{
  if(sealed.empty()||eye.z>32.f)return false;
  int x=int(floorf((eye.x+420.f)*4.f)),y=int(floorf((eye.y+480.f)*4.f));
  if(U(x)>=2960u||U(y)>=3200u)return false;
  U cell=y*2960+x;
  auto it=std::lower_bound(sealed.begin(),sealed.end(),cell,[](const BlockedLayer& r,U k){return r.cell<k;});
  for(;it!=sealed.end()&&it->cell==cell;++it)if(eye.z>it->low&&eye.z<it->high)return true;
  return false;
 }
 void reset(){blocked=edge=false;contactId=NO_ROOT;}
 F3 limit(F3 p){
  auto q=simd_clamp(p,lowerLimit,upperLimit);
  if(simd_length_squared(q-p)>1.e-12f)edge=true;
  return q;
 }
 bool safe(F3 eye,float radius=FlyRadius){
  if(restricted(eye))return false;
  patch.collect(world,eye,eye,radius+.02f,radius+.02f,radius+.02f);
  return patch.obstruction(eye,0,radius).depth<.00031f;
 }
 float clearance(F3 eye,float range=.321f){
  patch.collect(world,eye,eye,range,range,range);
  return range-patch.obstruction(eye,0,range).depth;
 }
 bool walkable(const ContactPatch::Support& q)const{
  if(!q.usable())return false;
  // Slate also paves the survey terrain. Only allow it on terrain meshes.
  if(q.shape<world.s.mesh.size() && world.s.mesh[q.shape].label.rfind("00 水陆基底",0)==0 && world.s.materials[q.mat]=="slate")return true;
  auto f=world.materials[q.mat].tag.x;
  return !(f&(Roofing|MainRoof|City))&&(f&255)!=Glass;
 }
 bool stand(F3 eye,F3& feet){
  const float span=std::max(285.f,eye.z+6.f);
  patch.collect(world,eye,eye,.30f,span,Head+.4f);
  auto ground=patch.foothold(eye,.016f,span);
  if(!walkable(ground))return false;
  feet=hv(eye)+v3(ground.elevation);
  if(restricted(feet+v3(Eye)))return false;
  return patch.obstruction(feet+v3(Stride+FootRadius),Head-Stride-2.f*FootRadius,FootRadius).depth<.003f;
 }

 // Conservative stepping, maximum translation < 0.48*radius. Short sweeps
 // allow continuous motion at the fastest speed without crossing single panels.
 F3 fly(F3 origin,F3 delta,F3* velocity=nullptr){
  reset();
  int n=std::max(1,int(ceilf(simd_length(delta)/.056f)));
  F3 step=delta/float(n),p=origin;
  F3 test=p;
  patch.collect(world,p,p+delta,.37f,.37f,.37f);
  for(int i=0;i<n;i++){
   if(simd_distance(test,p)>.191f&&blocked){
    patch.collect(world,p,p+step*float(n-i),.37f,.37f,.37f);test=p;
   }
   F3 next=limit(p+step);
   for(int j=0;j<6;j++){
    auto c=patch.obstruction(next,0,FlyRadius,step);
    if(c.depth<=.000006f)break;
    blocked=true;contactId=c.model;
    next=limit(next+c.n*(c.depth+.000079f));
    step-=c.n*std::min(.0f,dot3(step,c.n));
    if(velocity)*velocity-=c.n*std::min(0.f,dot3(*velocity,c.n));
   }
   if(blocked&&patch.obstruction(next,0,FlyRadius-.00012f,step).depth>.0004f)break;
   if(restricted(next)){blocked=true;if(velocity)*velocity=F3{};break;}
   p=next;
  }
  return p;
 }
 bool footMove(F3 p,F3 d,F3& next){
  next=limit(hv(p+d)+v3(p.z));
  auto base=patch.foothold(next);
  if(!walkable(base))return false;
  next.z=base.elevation;
  for(int i=0;i<5;i++){
   auto c=patch.obstruction(next+v3(Stride+FootRadius),Head-Stride-2*FootRadius,FootRadius,d);
   if(c.depth<.00004f)return !restricted(next+v3(Eye));
   blocked=true;contactId=c.model;
   F3 norm=hv(c.n);float n2=dot3(norm,norm);
   if(n2<.18f)return false;
   next+=norm*((c.depth+.00005f)/n2);
   if(simd_distance(hv(next),hv(p))>.179f)return false;
   auto floor=patch.foothold(hv(next)+v3(p.z));
   if(!walkable(floor))return false;
   next.z=floor.elevation;
  }
  return false;
 }

 F3 walk(F3 feet,F3 delta){
  reset();delta.z=0;
  int n=std::max(1,int(ceilf(simd_length(delta)/.063f)));
  F3 step=delta/float(n),p=feet;
  for(int i=0;i<n;i++){
   patch.collect(world,p,p+step,.365f,.722f,Head+.327f);
   F3 q{};
   if(footMove(p,step,q))p=q;
   else{
    blocked=true;
    for(int axis=0;axis<2;axis++){
     F3 side{};side[axis]=step[axis];
     if(std::abs(step[axis])>.0003f&&footMove(p,side,q))p=q;
    }
   }
  }
  return p;
 }
};
}
