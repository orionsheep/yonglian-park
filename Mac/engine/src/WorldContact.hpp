#pragma once
#include "Mechanism.hpp"
namespace yl {
// Exact local triangles and two-level bounding volumes. Foliage blades and fine
// twigs do not block the eye. Trunk surfaces, the deck undersides and the water do.
struct WorldContact {
 SceneGPU&s;Buffer data;
 const ContactHeader* header;
 const U* roots;const U* refs;
 const Node3* nodes;
 const Vert* v;
 const Face* f;
 const Material* materials;
 vector<Body> list;
 vector<U> machines;
 // Disjoint broad phase. Static parts are in 32-unit cells + a 2-unit halo.
 // Tests larger than the halo always take the full path, including off-map positions.
 static constexpr int FN=32;
 static constexpr float FH=2;
 vector<vector<U>> bins;
 static int bin(float x){return int(floorf(x/32.f))+FN/2;}
 void buildBins(){
  bins.assign(FN*FN,{});
  for(U k=0;k<list.size();++k){
   const auto&o=list[k];if(o.motion)continue;
   auto b=o.world;b.extend(FH+.001f);
   for(int y=std::max(0,bin(b.lo.y));y<=std::min(FN-1,bin(b.hi.y));++y)
    for(int x=std::max(0,bin(b.lo.x));x<=std::min(FN-1,bin(b.hi.x));++x)
     bins[y*FN+x].push_back(k);
  }
 }
 Rig rig{};
 float lastRide=0;
 explicit WorldContact(SceneGPU& scene):s(scene){
  rig=surveyRig(scene);
  data=s.gpu.mapped(s.dataRoot+"/contacts.yc");
  header=(ContactHeader*)data.contents;
  require(header->signature==CONTACT_SIGNATURE&&header->version==CONTACT_VERSION&&header->shapes==s.mesh.size()&&header->parts==s.items.size()&&header->faces==s.facesCount&&header->verts==s.verticesCount,"Mismatched spatial data");
  roots=(U*)(header+1);refs=roots+header->shapes;nodes=(Node3*)(refs+header->refs);
  require((const char*)(nodes+header->nodes)-(const char*)header<=data.length,"Truncated spatial data");
  v=(Vert*)s.vertices.contents;f=(Face*)s.indices.contents;materials=(Material*)s.materialBuffer.contents;
  for(U j=0;j<s.items.size();j++){
   auto&o=s.items[j];
   U id=o.meta.w;
   if(roots[id]==NO_ROOT)continue;
   auto& shape=s.mesh[id];
   Body a{};
   a.instance=j;a.shape=id;a.root=roots[id];
   a.pose.from(o);a.world=a.pose.global({nodes[a.root].lo,nodes[a.root].hi});
   a.motion=linkage(shape);
   if(a.motion)machines.push_back(U(list.size()));
   list.push_back(a);
  }
  buildBins();
  fprintf(stderr,"Collision: %lu objects (%lu rotating), %u triangle refs.\n",list.size(),machines.size(),header->refs);
 }
 void move(float ride){
  if(ride==lastRide)return;
  lastRide=ride;
  for(U j:machines){
   auto&a=list[j];auto i=s.items[a.instance];a.pose.from(i);
   bool fan=a.motion==3;
   F3 center=fan?rig.mill.xyz:rig.wheel.xyz;
   F3 axis=fan?rig.spindle.xyz:rig.axle.xyz;
   M3 spin=spinMatrix(axis,drivePhase(ride)[fan?1:0]);
   a.pose.O=simd_mul(spin,a.pose.O-center)+center;
   if(a.motion!=2){
    a.pose.F=simd_mul(spin,a.pose.F);a.pose.inv=simd_inverse(a.pose.F);
   }
   a.world=a.pose.global({nodes[a.root].lo,nodes[a.root].hi});
  }
 }
 template<class Emit> inline void visit(Bounds box,Emit emit)const{
  box.extend(.000084f);
  auto part=[&](const Body& o){
   if(!box.touches(o.world))return;
   Bounds local=o.pose.local(box);
   const auto& shape=s.mesh[o.shape];
   U stack[160];int top=0;
   stack[top++]=o.root;
   while(top>0){
    const Node3& node=nodes[stack[--top]];
    if(!local.touches(node.lo,node.hi))continue;
    if(!node.count){
     stack[top++]=node.start;stack[top++]=node.start+1;
     continue;
    }
    for(U k=0;k<node.count;k++){
     auto p=f[shape.baseF+refs[node.start+k]];
     const auto& u=v[shape.baseV+p.a];
     F3 a=vp(u),b=vp(v[shape.baseV+p.b]),c=vp(v[shape.baseV+p.c]);
     if(!local.touches(simd_min(a,simd_min(b,c)),simd_max(a,simd_max(b,c))))continue;
     Tri q{};
     q.a=o.pose.at(a);q.b=o.pose.at(b);q.c=o.pose.at(c);
     F3 n=simd_cross(q.b-q.a,q.c-q.a);
     float b2=simd_length_squared(n);
     if(b2<1.e-19f)continue;
     q.normal=n/sqrtf(b2);
     q.object=o.instance;q.material=u.mat;q.shape=o.shape;q.flags=materials[q.material].tag.x|(shape.layer==Overstory?1u<<30:0u);
     emit(q);
    }
   }
  };
  auto c=box.center();int x=bin(c.x),y=bin(c.y);
  if(x>=0&&x<FN&&y>=0&&y<FN&&box.lo.x>=32.f*(x-FN/2)-FH&&box.hi.x<=32.f*(x-FN/2+1)+FH&&box.lo.y>=32.f*(y-FN/2)-FH&&box.hi.y<=32.f*(y-FN/2+1)+FH){
   for(U k:bins[y*FN+x])part(list[k]);
   for(U k:machines)part(list[k]);
  }else for(const auto&o:list)part(o);
 }
};
}
