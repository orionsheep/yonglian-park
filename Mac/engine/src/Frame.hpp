#pragma once
#include "GridLayout.hpp"
namespace yl {
inline U qualityFeatures(U quality){
 U bits=WaterRay|Motion|ShadowRay;
 if(quality>=Standard)bits|=FacadeRay;
 if(quality>=Fine)bits|=FineAO|Aerial;
 if(quality>=Maximum)bits|=ProbeDetail;
 return bits;
}
inline float inverseRadical(U n,U b){
 float f=1.f/b;float r=0;
 while(n>0){r+=f*(n%b);n/=b;f/=float(b);}
 return r;
}
inline F2 jitter(U k){
 k=k%1024+1;
 return F2{inverseRadical(k,2),inverseRadical(k,3)}-.5f;
}
inline void setupLens(Frame& frame,Lens lens){
 frame.lens=lens;
 frame.optical.z=1.f/(lens.intrinsics.x*frame.pixels.x);
}
inline Frame newFrame(Lens lens,U w,U h,U quality){
 Frame f={};
 f.inner=Inner;f.outer=Outer;f.soil=Soil;
 f.pixels={w,h,w,h};
 f.tick={0,quality,qualityFeatures(quality),0};
 f.phase={};
 f.clock={.0,1.f/60.f,0,0};
 f.optical={.104f,0,0,1};
 f.geom={.018f,48000.f,0.f,0.f};
 setupLens(f,lens);f.previous=lens;
 return f;
}
inline vector<Lens> probes(){
 NSDictionary *cams=json("测量/cameras.json");
 Lens fixed=calibrated(cams[@"6969"]),photo=calibrated(json("测量/独立照片.json")),turn=calibrated(cams[@"3565"]);
 Lens water=aim(F3{1.f,-3.05f,.93f},F3{-.35f,2.f,1.45f});
 Lens lane=aim(F3{38.f,23.f,3.36f},F3{30.f,58.f,6.f});
 Lens shade=aim(F3{-51.6f,71.f,3.3f},F3{-56.f,101.f,11.f});
 return {fixed,photo,turn,water,lane,shade};
}
inline double percentile(const vector<double>&a,float k=.5f){
 if(a.empty())return 0.;
 auto b=a;size_t mid=size_t(floor(k*(b.size()-1)+.5f));std::nth_element(b.begin(),b.begin()+mid,b.end());return b[mid];
}
}

