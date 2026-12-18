#pragma once
#include "MetalCore.hpp"
namespace yl {
// Survey grid origin is the first node's center. Six directional volumes, pairwise along x/y/z.
#if defined(YL_WINTER)
// A sample remains in one grid until the overlap of the two levels.
// Extend down past the waterline to avoid dark boundaries or a fictitious
// open hemisphere at bridge undersides. All pitches in survey units.
static const Grid Outer={{-500.f,-730.f,-4.f,0},{2.5f,2.5f,1.75f,0},{432,496,32,0}};
static const Grid Inner={{-376.f,-393.f,-1.625f,0},{.875f,.875f,.75f,0},{768,736,32,0}};
static const Grid Soil={{-390.f,-419.f,0,0},{.09375f,.09375f,0,0},{7680,7296,1,0}};
#else
static const Grid Outer={{-255.f,-212.f,-.25f,0},{2.625f,2.625f,2.215f,0},{208,240,24,0}};
static const Grid Inner={{-111.f,-75.f,-.375f,0},{.75f,.75f,.75f,0},{304,332,32,0}};
static const Grid Soil={{-119.f,-119.f,0,0},{.078125f,.078125f,0,0},{3072,3840,1,0}};
#endif
inline size_t samples(Grid g){return (size_t)g.size.x*g.size.y*g.size.z;}
}
