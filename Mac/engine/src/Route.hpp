#pragma once
#include "Spatial.hpp"
namespace yl {
static constexpr float rad=.01745329251994329577f;
inline Lens orient(F3 eye,float az,float elevation,float hDegrees,float aspect,float bank=0){
 float a=az*rad,b=elevation*rad,r=bank*rad;
 F3 right={cosf(a),-sinf(a),0};
 F3 front={sinf(a)*cosf(b),cosf(a)*cosf(b),sinf(b)};
 F3 down=simd_cross(front,right);
 right=right*cosf(r)+down*sinf(r);
 down=simd_cross(front,right);
 float focus=.5f/tanf(.5f*rad*hDegrees);
 return {four(eye,1),four(right),four(down),four(front),{focus,focus*aspect,.5f,.5f}};
}
struct Bookmark {
 Lens lens;
 float ev;
 F2 size;
};
struct Route {
 struct Section {
  float t0,t1;
  float c[4][7];
  float evaluate(float x,int k,int derivative=0)const{
   x-=t0;
   if(derivative==1)return (3*c[0][k]*x+2*c[1][k])*x+c[2][k];
   return ((c[0][k]*x+c[1][k])*x+c[2][k])*x+c[3][k];
  }
 };
 vector<Section> sections;
 std::array<Bookmark,3> stations;
 float duration=0;
 explicit Route(const string& data){
  NSDictionary* sheet=json(data+"/look.json");
  NSDictionary* keys=sheet[@"keys"];int j=0;
  for(NSString* k in @[@"6969",@"photo",@"3565"]){
   NSDictionary* row=keys[k];
   stations[j++]={calibrated(row),[row[@"ev"]floatValue],{[row[@"size"][0]floatValue],[row[@"size"][1]floatValue]}};
  }

  NSArray *route=sheet[@"route"],*coeff=sheet[@"coefficients"];
  for(unsigned i=0;i<coeff.count;i++){
   Section s;
   s.t0=[route[i][0]floatValue];s.t1=[route[i+1][0]floatValue];
   for(int j=0;j<4;j++)for(int k=0;k<7;k++)s.c[j][k]=[coeff[i][j][k]floatValue];
   duration=s.t1;sections.push_back(s);
  }
  require(duration>120.f,"incomplete camera path");
 }
 Lens at(float t,float aspect,F3* velocity=nullptr)const{
  t=std::clamp(t,0.f,duration);
  auto i=std::find_if(sections.begin(),sections.end(),[t](const Section&s){return t<=s.t1;});
  if(i==sections.end())i=sections.end()-1;
  auto e=[i,t](int k){return i->evaluate(t,k);};
  if(velocity)*velocity=F3{i->evaluate(t,0,1),i->evaluate(t,1,1),i->evaluate(t,2,1)};
  Lens result=orient(F3{e(0),e(1),e(2)},e(3),e(4),e(5),aspect,e(6));
  float w=satEdge(std::min(t,duration-t)/7.f);
  result.intrinsics=stations[0].lens.intrinsics*(1-w)+result.intrinsics*w;
  return result;
 }
 static float satEdge(float u){u=std::clamp(u,0.f,1.f);return u*u*(3-2*u);}
};
}
