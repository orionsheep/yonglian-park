#pragma once
#include "Camera.hpp"
#include "Nav.hpp"
namespace yl {
struct Explore {
 bool active=false,walking=false;
 int gear=1;
 F2 stick{};
 float lift=0;
 static constexpr float meter=gn::MeterPerUnit;
 void stop(){stick={};lift=0;}
 static F2 limit(F2 p){return simd_clamp(p,F2{-419.9f,-479.9f},F2{459.9f,419.9f});}
 bool road(const NavSession& n,F2 p,float &z,bool landing=false)const{
  if(!n.surveyOK||simd_distance(limit(p),p)>.001f)return false;
  int k=n.survey.at(p,&z);
  if(k!=1&&k!=7&&!(k==2&&!landing))return false;
  float deck=Park::archDeck(p); if(std::isfinite(deck))z=deck;
  auto c=n.cell(simd_make_double2(p.x,p.y));
  return std::isfinite(z)&&n.grid.ok(c.x,c.y,4);
 }
 bool land(Camera& c,const NavSession& n){
  stop(); F2 center=c.position.xy;
  auto f=c.forward();
  if(c.position.z>24&&f.z<-.28f)center+=f.xy*((c.position.z-1)/-f.z);
  center=limit(center);
  for(int r=0;r<=96;r++){
   int count=std::max(1,r*7);
   for(int i=0;i<count;i++){
    float a=6.2831853f*i/count,z;
    F2 p=center+F2{cosf(a),sinf(a)}*(r*.5f);
    if(!road(n,p,z,true))continue;
    bool ok=true;
    for(F2 d:{F2{.42f,0},F2{-.42f,0},F2{0,.42f},F2{0,-.42f}}){
     float h;if(!road(n,p+d,h)||fabsf(h-z)>.38f){ok=false;break;}
    }
    if(ok){c.position={p.x,p.y,z+1.6f/meter};c.el=-5;walking=true;return true;}
   }
  }
  return false;
 }
 void rise(Camera& c,const Park& park){
  stop();walking=false;c.position.z=std::max(c.position.z+1.5f,park.top(c.position.xy)+1.f);
 }
 void tick(Camera& c,const Park& park,const NavSession& n,float dt){
  if(!active)return;
  const float fly[]={1.6f,6.4f,25.6f},walk[]={.85f,1.55f,3.f};
  float a=c.az*Camera::rad;
  F3 d={stick.x*cosf(a)+stick.y*sinf(a),stick.y*cosf(a)-stick.x*sinf(a),walking?0.f:lift};
  float len=simd_length(d);if(len<.025f)return;
  d*=std::clamp(dt,0.f,.1f)*(walking?walk:fly)[gear]/(meter*std::max(1.f,len));
  int steps=std::max(1,int(ceilf(simd_length(d)/.15f)));d/=float(steps);
  auto &v=c.position;
  for(int j=0;j<steps;j++){
   auto move=[&](F2 delta){
    F2 p=limit(v.xy+delta);
    if(walking){
     float z;if(!road(n,p,z)||fabsf(z+1.6f/meter-v.z)>.4f)return false;
     v.z=z+1.6f/meter;
    }else if(park.top(p)+.65f>v.z+.08f)return false;
    v.xy=p;return true;
   };
   if(!move(d.xy)){move(F2{d.x,0});move(F2{0,d.y});}
   if(!walking)v.z=std::max(park.top(v.xy)+.65f,std::min(395.f,v.z+d.z));
  }
 }
};
}
