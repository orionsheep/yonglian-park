#pragma once
#include <algorithm>
#include <cmath>
namespace yl {
struct DeviceView {
 bool ready=false;
 double yaw=0,pitch=0,offset=0;
 // Core Motion maps reference axes to device axes. Back camera looks along
 // device -Z. X is north, Y west, Z up. Keep the virtual horizon level.
 template<class Convert>
 bool sample(double m31,double m32,double m33,bool north,Convert convert,float dt){
  if(!std::isfinite(m31+m32+m33))return false;
  double horizontal=std::hypot(m31,m32);
  if(horizontal<.08&&!ready)return false;
  constexpr double deg=180./3.141592653589793;
  double az=std::atan2(m32,-m31)*deg;
  if(!ready&&!north)offset=-84.-az;
  double target=north?convert(az):az+offset;
  double el=std::clamp(std::atan2(-m33,horizontal)*deg,-85.,85.);
  double t=ready?1-std::exp(-std::clamp(double(dt),.001,.12)/.049):1;
  if(horizontal>=.08)yaw=std::remainder(yaw+t*std::remainder(target-yaw,360.),360.);
  pitch+=t*(el-pitch);ready=true;return true;
 }
};
}
