// CPU 与 Metal 着色器共用的数据布局（与 ios/tools/convert.mm 的输出一致）。
#pragma once
#ifdef __METAL_VERSION__
#include <metal_stdlib>
using namespace metal;
typedef float4 F4; typedef float4x4 M4; typedef uint4 U4; typedef float2 F2;
#else
#include <simd/simd.h>
#include <stdint.h>
typedef simd_float4 F4; typedef simd_float4x4 M4; typedef simd_uint4 U4; typedef simd_float2 F2;
#endif

// 场景顶点 32 B：位置、八面体法线（snorm16x2）、UV、颜色（rgb = 顶点色 / 2，末尾附独立材质号）
#define VERT_STRIDE 32

struct PhoneMat {
 F4 base;       // rgb 反射率、粗糙度
 F4 tiling;     // xy 纹理周期倒数、z 扫描纹理权重、w 法线强度
 F4 reference;  // rgb 纹理平均色倒数、w 平均粗糙度
 U4 info;       // x 类型|特征位、y 扫描纹理：分辨率档 << 8 | 档内槽位（0xffff 无）、z 镂空层+1（127 网）、w 透光|金属|高光（各 8 位）
 F4 extra;      // x 平均 AO（引擎 optical.w）、y 位移（optical.x）
};
struct Inst {     // 植被实例：行主序 3x4、颜色（w 为包围球半径）
 F4 r0, r1, r2, tint;
};
struct FrameU {
 M4 viewProj;
 M4 shadowProj;    // 世界 → 阴影图 [0,1]² 与深度
 F4 eye;           // xyz 相机，w 时间（秒）
 F4 sunDir;        // xyz 指向太阳，w 曝光
 F4 sunColor;      // rgb 太阳辐照，w 阴影开关
 F4 skyColor;      // rgb 天空环境光，w 雾密度
 F4 horizon;       // rgb 地平线色，w 远处淡入距离
 F4 zenith;        // rgb 天顶色
 F4 camRight, camDown, camFront, intr;  // 天空用：相机基与内参（fx, fy, cx, cy 为画面比例）
 F4 viewport;      // 宽、高（像素）
 F4 giInnerO, giInnerP, giInnerS, giOuterO, giOuterP, giOuterS, giSoilO, giSoilP, giSoilS;  // 烘焙环境光：原点、格距、格数
};
// 近处的 3D 豚鼓鼓：脚底位置 + 朝向（弧度，x 轴起逆时针）；misc.x 档位、.y 淡入淡出
struct PufferInst { F4 at; F4 misc; };
// 导航路线画在地面上：距离场贴图（RG32Uint）覆盖的世界范围与样式
struct RoutePaint {
 F4 box;    // 世界 x0, y0, 每单位纹素数
 F4 style;  // 半宽（引擎单位）、已走长度、开关、自发光强度
};

struct OverlayVert {   // 叠加层：画面像素坐标 + NDC 深度
 F2 pos, uv;
 F4 tint;
 float kind, z, pad0, pad1;
};
enum MatFlags {
 KindMask = 255, KGround = 2, KEarth = 12, KLeaf = 7, KGlass = 8, KGrass = 9, KLiquid = 11,
 FVegetated = 1u << 10, FLake = 1u << 11, FReservoir = 1u << 21
};
