#pragma once
#include "MetalCore.hpp"
namespace yl {
// Survey grid origin is the first node's center. Six directional volumes, pairwise along x/y/z.
static const Grid Outer={{-255.f,-212.f,-.25f,0},{2.625f,2.625f,2.215f,0},{208,240,24,0}};
static const Grid Inner={{-111.f,-75.f,-.375f,0},{.75f,.75f,.75f,0},{304,332,32,0}};
static const Grid Soil={{-119.f,-119.f,0,0},{.078125f,.078125f,0,0},{3072,3840,1,0}};
inline size_t samples(Grid g){return (size_t)g.size.x*g.size.y*g.size.z;}
}
