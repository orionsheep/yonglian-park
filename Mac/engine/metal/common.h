// Shared by the native Metal examiner, lighting baker, and live application. +Z up, +Y north on model grid.
#pragma once
#ifdef __METAL_VERSION__
#include <metal_stdlib>
#include <metal_raytracing>
using namespace metal;
using namespace metal::raytracing;
typedef float4 F4;
typedef uint4 U4;
typedef uint U;
#else
#include <simd/simd.h>
#include <cstdint>
typedef simd_float4 F4;
typedef simd_uint4 U4;
typedef uint32_t U;
#endif
struct Vert {
 float x,y,z; U mat;
 float u,v; U normal,albedo;
};
struct Face {U a,b,c;};
struct Item {
 F4 r0,r1,r2;    // local to survey / row major, translation last
 F4 n0,n1,n2;    // inverse transpose; w holds scale-free animation parameters
 F4 tint;         // colour variation from linked Blender instance; w stores plant height
 U4 meta;         // base vertex, base face, category, prototype number
};
struct Lens {
 F4 eye, right, down, front;
 F4 intrinsics;   // fx/fy and principal point, as fractions of sensor width / height
};
struct Query {
 Lens lens;
 U4 size;         // w,h,mask,id
 F4 options;
};
enum Layer:U {
 Permanent=1, Overstory=2, Shrub=4, Blade=8, Water=16, District=32,
 Leaves=14, Machine=128, Dry=47|Machine, All=63|Machine
};
#ifndef __METAL_VERSION__
static_assert(sizeof(Vert)==32 && sizeof(Face)==12 && sizeof(Item)==128);
#endif

enum Kind:U {
 Painted=0, Masonry=1, Ground=2, Wood=3, Cloth=4, Coated=5, SolidMetal=6, Leaf=7,
 Glass=8, Grass=9, Bark=10, Liquid=11, Earth=12, Net=13
};
enum Features:U {
 Bank=1u<<8, Organic=1u<<9, Vegetated=1u<<10, Lake=1u<<11, City=1u<<12,
 Facing=1u<<13, Street=1u<<14, Meadow=1u<<15, Deciduous=1u<<16, Roofing=1u<<17,
 Footpath=1u<<18, Brick=1u<<19, MainRoof=1u<<20, Reservoir=1u<<21, WhiteStone=1u<<22,
 Orchard=1u<<23, Sward=1u<<24
};
struct Material {
 F4 base;        // RGB hemispheric reflectance, nominal dielectric roughness
 F4 physical;    // metallic, specular level, IOR, coat
 F4 tiling;      // inverse period 2D, normal strength, scan weight
 F4 reference;   // inverse texture average RGB and mean roughness
 F4 optical;     // parallax amplitude in m, thin transmission, texture pixels, mean AO
 U4 tag;         // flags OR surface type, size class, layer, coverage id plus 1, or 127 for net
};


// Coarse and fine directional lighting grids, stored as six cosine-convolved RGB values per point.
struct Grid {
 F4 origin;
 F4 pitch;
 U4 size;
};
struct BakeRequest {
 Grid grid;
 U4 work;    // first site, count, samples per lane, bounce depth
 U4 aux;
};


enum RenderMode:U {
 Quick=0, Standard=1, Fine=2, Maximum=3
};
enum RenderToggles:U {
 ShadowRay=1, WaterRay=2, FacadeRay=4, FineAO=8, ProbeDetail=16, Aerial=32,
 LightDepth=64, FixedOptics=128, Motion=256, SplitGear=512, FilmDay=1024
};
struct Frame {
 Lens lens, previous;
 Grid inner,outer,soil;
 U4 pixels;    // sensor W/H, displayed W/H
 U4 tick;      // sample #, quality, feature flags, center sampling count
 F4 phase;     // temporal jitter XY in pixel units, prior XY
 F4 clock;     // world time, delta time, motion in px, related intensity
 F4 optical;   // exposure EV, exposure compensation, approx cone, microfacet sampling
 F4 geom;      // near, far, current over-water height, previous focal plane
};
struct HitPack {
 U object, primitive, bary, dist;
};
#ifndef __METAL_VERSION__
static_assert(sizeof(HitPack)==16 && sizeof(Frame)%16==0);
#endif


struct RoutePaint {F4 box,style;};
struct Rig {
 F4 wheel,axle;
 F4 mill,spindle;
 F4 previousPin[20]; // XYZ frame displacement to the previous pin, w = rim / mill inverse phase
 F4 time; // absolute breeze time, motion phase radians, mill phase radians, wind scale
 U4 options;
};
// Visibility records for the 22 rigid mechanisms. The raster pass and the
// ray pass index exactly the same vertices, faces, and live transforms.
struct ExposureGate {
 F4 shift; // offset x,y, sample scale, enabled
 F4 xy[4];
 U4 instance[22];
};
