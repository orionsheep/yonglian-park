#pragma once
#include "Spatial.hpp"
namespace yl {
// Radians. Two minutes eight seconds per revolution is an exhibition setting,
// not recorded telemetry. Both smooth periodic functions close at t=1024 s.
inline F2 drivePhase(float t){
 const double step=(6.2831853071795864769/1024.)*double(t);
 return F2{float(remainder(8*step,6.2831853071795864769)),
  float(remainder(121*step+.43*sin(29*step)+.24*sin(71*step),6.2831853071795864769))};
}
inline int linkage(const Part&p){
 if(p.category==4&&p.label.find("轮缘")!=string::npos)return 1;
 if(p.category==4&&p.label.find("吊厢")!=string::npos)return 2;
 if(p.category==5&&p.label.find("风车扇叶")!=string::npos)return 3;
 return 0;
}
inline F3 instancePivot(const Item&r){return F3{r.r0.w,r.r1.w,r.r2.w};}
inline Rig surveyRig(const SceneGPU&s){
 Rig g{};
 bool measured=std::filesystem::exists(s.dataRoot+"/motion.json");
 if(measured){
  NSDictionary* a=json(s.dataRoot+"/motion.json");
  g.wheel=four(xyz(a[@"hub"]));g.axle=four(simd_normalize(xyz(a[@"axle"])));
  g.mill=four(xyz(a[@"mill"]));g.spindle=four(simd_normalize(xyz(a[@"spindle"])));
 }else{
  g.wheel={-52.6863208,102.83021,22.970755,0};
  g.axle={-.236381694,.97166028,0,0};
  g.mill={-25.36,40.95,5.92,0};g.spindle={-sinf(.43f),cosf(.43f),0,0};
 }
 U n[4]={};
 for(auto& i:s.items){
  int k=linkage(s.mesh[i.meta.w]);++n[k];
  if(k==1||((k==3)&&measured)){
   require(simd_distance(instancePivot(i),k==1?g.wheel.xyz:g.mill.xyz)<.001,"Mechanical pivot outside survey tolerance");
  }else if(k==2){
   F3 delta=instancePivot(i)-g.wheel.xyz;
   require(std::abs(simd_dot(g.axle.xyz,delta))<.01f&&std::abs(simd_length(delta)-15.37346f)<.05f,
    "Cabin hinge off wheel plane");
  }
 }
 require(n[1]==1&&n[2]==20&&n[3]==1,"Missing or duplicate ride linkage");
 return g;
}
// The suspension pin travels with the wheel. Gondola geometry stays upright.
// The same map is used to update the collision volumes and reproject history.
inline F3 pinAt(const Rig&g,F3 pin,float phase){
 return g.wheel.xyz+simd_mul(spinMatrix(g.axle.xyz,phase),pin-g.wheel.xyz);
}
}
