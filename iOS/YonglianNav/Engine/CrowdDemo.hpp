#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
// 只在无外部客流源的演示模式调用。各点按同一 UTC 时隙计算，演示不受本地营业时间影响。
namespace yl_demo {
inline double occupancy(std::size_t k, double epoch){
 static constexpr double base[]={0.73,0.38,0.52,0.17,0.92,0.72,0.45,0.59,0.24,0.78,0.6,0.42,0.57,0.83,0.44,0.64,0.36,0.49,0.28,0.14};
 static constexpr double amp[]={0.17,0.15,0.14,0.07,0.06,0.14,0.19,0.2,0.09,0.21,0.26,0.22,0.2,0.13,0.17,0.17,0.15,0.16,0.13,0.06};
 if(k>=sizeof(base)/sizeof(*base))return .5;
 const double t=std::fmod(std::floor(epoch/3.)*3.,900.);
 const double p=k*2.39996322973;
 const double wave=.61*std::sin(6.28318530718*(4+k%5)*t/900.+p)
                  +.26*std::cos(6.28318530718*13*t/900.+.7*p)
                  +.13*std::sin(6.28318530718*31*t/900.+2*p);
 return std::clamp(base[k]+amp[k]*wave,.06,.99);
}
}
