#pragma once
#include "SceneGPU.hpp"
#include <cmath>
#include <array>
#include <functional>
#include <limits>
namespace yl {
using M3=simd_float3x3;
struct P3{
 float x,y,z;
 inline operator F3()const{return F3{x,y,z};}
 inline P3()=default;
 inline P3(F3 p):x(p.x),y(p.y),z(p.z){}
};
inline F3 vp(const Vert& a){return F3{a.x,a.y,a.z};}
inline F3 unitOr(F3 a,F3 b){float s=simd_length_squared(a);return s>1.e-16f?a/sqrtf(s):b;}
inline bool finite3(F3 a){return std::isfinite(a.x+a.y+a.z);}
struct Bounds {
 F3 lo=F3{1e25f,1e25f,1e25f},hi=-lo;
 inline void push(F3 p){lo=simd_min(lo,p);hi=simd_max(hi,p);}
 inline void push(const Bounds&p){push(p.lo);push(p.hi);}
 inline void extend(float f){lo-=f;hi+=f;}
 inline F3 center()const{return (lo+hi)*.5f;}
 inline F3 half()const{return (hi-lo)*.5f;}
 inline bool touches(F3 a,F3 b)const{return simd_all(simd_min(hi-a,b-lo)>=0.f);}
 inline bool touches(Bounds q)const{return touches(q.lo,q.hi);}
};
struct Pose3 {
 M3 F,inv;
 F3 O;
 void from(const Item&r){
  F=simd_transpose(M3{{r.r0.xyz,r.r1.xyz,r.r2.xyz}});
  inv=simd_inverse(F);
  O={r.r0.w,r.r1.w,r.r2.w};
 }
 static F3 half(M3 m,F3 h){
  return simd_abs(m.columns[0])*h.x+simd_abs(m.columns[1])*h.y+simd_abs(m.columns[2])*h.z;
 }
 inline F3 at(F3 p)const{return simd_mul(F,p)+O;}
 inline Bounds global(Bounds b)const{
  F3 q=at(b.center()),u=half(F,b.half());return {q-u,q+u};
 }
 inline Bounds local(Bounds b)const{
  F3 q=simd_mul(inv,b.center()-O),u=half(inv,b.half());return {q-u-.0001f,q+u+.0001f};
 }
};
struct Node3{
 P3 lo,hi;U start,count;
};
static_assert(sizeof(Node3)==32);
struct ContactHeader {
 U signature,version,shapes,verts,faces,refs,nodes,parts;
};
static constexpr U CONTACT_SIGNATURE=0x3142594cu;
static constexpr U CONTACT_VERSION=2u;
static constexpr U NO_ROOT=0xffffffffu;
struct Tri {
 F3 a,b,c,normal;
 U object,material,shape,flags;
 Bounds bounds()const{
  return {simd_min(a,simd_min(b,c)),simd_max(a,simd_max(b,c))};
 }
};
inline M3 spinMatrix(F3 axis,float theta){
 return simd_matrix3x3(simd_quaternion(theta,axis));
}
struct Body{
 Pose3 pose;
 Bounds world;
 U shape,root,instance;
 int motion;
};
}

