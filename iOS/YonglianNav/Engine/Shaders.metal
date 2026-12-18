// 手机版光栅化：Mac 引擎是 Metal 路径追踪（engine/metal/*），这里换成前向着色 + 太阳阴影图 + 天空环境光 + 大气淡出。
// 材质含义沿用引擎（engine/metal/surface.metal）：反射率 × 顶点色 ×（扫描纹理 / 平均色）的扫描权重混合。
#include <metal_stdlib>
#include "ShaderTypes.h"
using namespace metal;

struct PV { packed_float3 p; uint n; packed_float2 uv; uint c; uint material; };

inline float3 octDecode(uint v) {
 float2 p = float2(as_type<short2>(v)) * (1.f / 32767.f);
 float3 k = float3(p.x, p.y, 1.f - abs(p.x) - abs(p.y));
 if (k.z < 0) k.xy = (1. - abs(k.yx)) * select(float2(-1), float2(1), k.xy >= 0);
 return normalize(k);
}
struct VOut {
 float4 pos [[position]];
 float3 world;
 float3 normal;
 float2 uv;
 half3 tint;
 ushort mat [[flat]];
};
inline VOut makeOut(constant FrameU& f, float3 w, float3 n, PV v, float3 tint) {
 VOut o;
 o.pos = f.viewProj * float4(w, 1);
 o.world = w; o.normal = n; o.uv = float2(v.uv);
 o.tint = half3(float3(v.c & 255u, (v.c >> 8) & 255u, (v.c >> 16) & 255u) * (2.f / 255.f) * tint);
 o.mat = ushort(v.material);
 return o;
}
vertex VOut staticVS(uint vid [[vertex_id]], const device PV* vb [[buffer(0)]], constant FrameU& f [[buffer(1)]]) {
 PV v = vb[vid];
 return makeOut(f, float3(v.p), octDecode(v.n), v, float3(1));
}
inline float3 instPoint(Inst it, float3 p) { return float3(dot(it.r0.xyz, p), dot(it.r1.xyz, p), dot(it.r2.xyz, p)) + float3(it.r0.w, it.r1.w, it.r2.w); }
inline float3 instVector(Inst it, float3 p) { return float3(dot(it.r0.xyz, p), dot(it.r1.xyz, p), dot(it.r2.xyz, p)); }
vertex VOut instVS(uint vid [[vertex_id]], uint iid [[instance_id]], const device PV* vb [[buffer(0)]], constant FrameU& f [[buffer(1)]],
                   const device Inst* inst [[buffer(2)]], const device uint* ids [[buffer(3)]], const device PhoneMat* mats [[buffer(4)]]) {
 PV v = vb[vid]; Inst it = inst[ids[iid]];
 uint m = v.c >> 24;
 float3 tint = (mats[m].info.x & FVegetated) ? it.tint.xyz : float3(1);
 // 风：树冠轻摆，幅度随高度增加（Mac 引擎 wind.metal 的简化）
 float3 p = float3(v.p);
 float h = max(0.f, p.z);
 float3 w = instPoint(it, p);
 float t = f.eye.w;
 float sway = h * h * .0016f * (sin(t * 1.3f + it.r0.w * .37f + it.r1.w * .21f) + .4f * sin(t * 2.9f + w.x * .4f));
 w.xy += float2(.8f, .55f) * sway;
 return makeOut(f, w, normalize(instVector(it, octDecode(v.n))), v, tint);
}

// ---------------- 着色 ----------------
constexpr sampler tileS(coord::normalized, address::repeat, filter::linear, mip_filter::linear, max_anisotropy(16));
constexpr sampler lutS(coord::normalized, address::clamp_to_edge, filter::linear);

// 扫描材质与烘焙环境光（照 Mac 引擎 surface.metal loadPair、ambient.metal irradiance）
struct Bank {
 texture2d_array<half> c1, c2, c4, d1, d2, d4;   // 颜色 / 细节 × 1K/2K/4K
 texture3d<half> inner, outer; texture2d<half> soil;
};
#define BANK_PARAMS texture2d_array<half> c1 [[texture(4)]], texture2d_array<half> c2 [[texture(5)]], texture2d_array<half> c4 [[texture(6)]], \
 texture2d_array<half> d1 [[texture(7)]], texture2d_array<half> d2 [[texture(8)]], texture2d_array<half> d4 [[texture(9)]], \
 texture3d<half> inner [[texture(10)]], texture3d<half> outer [[texture(11)]], texture2d<half> soil [[texture(12)]]
#define BANK Bank{c1, c2, c4, d1, d2, d4, inner, outer, soil}
inline half4 scanColor(Bank b, uint tier, float2 uv, uint slot) {
 return tier == 0 ? b.c1.sample(tileS, uv, slot) : tier == 1 ? b.c2.sample(tileS, uv, slot) : b.c4.sample(tileS, uv, slot);
}
inline half4 scanDetail(Bank b, uint tier, float2 uv, uint slot) {
 return tier == 0 ? b.d1.sample(tileS, uv, slot) : tier == 1 ? b.d2.sample(tileS, uv, slot) : b.d4.sample(tileS, uv, slot);
}
inline float probeBorder(float3 q, float3 size) { float3 w = min(q, size - 1.f - q); return saturate(.324f * min(w.x, min(w.y, w.z))); }
inline float4 cubeIrradiance(texture3d<half> grid, float3 p, float3 size, float3 n) {
 float3 uv = (clamp(p, float3(0), size - 1.f) + .5f) / size;
 float3 from = float3(uv.xy, uv.z * (1.f / 6));
 float3 face = float3(n.x < 0 ? 1. : 0., n.y < 0 ? 3. : 2., n.z < 0 ? 5. : 4.);
 float4 X = float4(grid.sample(lutS, from + float3(0, 0, face.x / 6.)));
 float4 Y = float4(grid.sample(lutS, from + float3(0, 0, face.y / 6.)));
 float4 Z = float4(grid.sample(lutS, from + float3(0, 0, face.z / 6.)));
 float3 w = n * n;
 return X * w.x + Y * w.y + Z * w.z;
}
inline float4 irradiance(Bank b, constant FrameU& f, float3 p, float3 n, float3 bias) {
 float3 A = f.giInnerS.xyz, u = (p - f.giInnerO.xyz) / f.giInnerP.xyz + bias;
 float w = probeBorder(u, A);
 float4 inner = w > 0 ? cubeIrradiance(b.inner, u, A, n) : 0;
 if (w >= 1.f) return inner;
 float3 B = f.giOuterS.xyz, v = (p - f.giOuterO.xyz) / f.giOuterP.xyz + bias * .71f;
 float t = probeBorder(v, B);
 // 体积外：无遮挡的天空半球 + 平均地面反光（Mac fallbackE）
 float4 outer = float4(mix(float3(.156, .132, .096), float3(.265221, .382403, .729982), saturate(.556f + .444f * n.z)), .993f);
 if (t > 0) outer = mix(outer, cubeIrradiance(b.outer, v, B, n), t);
 return mix(outer, inner, w);
}
constexpr sampler shadowS(coord::normalized, address::clamp_to_edge, filter::linear, compare_func::less_equal);

inline float3 skyAt(constant FrameU& f, float3 d) {
 float up = saturate(d.z);
 float3 c = mix(f.horizon.rgb, f.zenith.rgb, pow(up, .55f));
 float below = saturate(-d.z * 4.f);
 c = mix(c, float3(.10f, .105f, .08f), below);  // 地平线以下：深土色（远处缝隙不露白）
 float s = max(0.f, dot(d, f.sunDir.xyz));
 c += f.sunColor.rgb * (pow(s, 900.f) * 6.f + pow(s, 12.f) * .05f);
 return c;
}
inline float shadowAt(constant FrameU& f, depth2d<float> sm, float3 w, float3 n) {
 if (f.sunColor.w < .5f) return 1;
 float4 q = f.shadowProj * float4(w + n * .08f, 1);
 float3 s = q.xyz / q.w;
 if (any(s.xy < 0.f) || any(s.xy > 1.f) || s.z > 1.f) return 1;
 float2 texel = 1.f / float2(sm.get_width(), sm.get_height());
 float r = 0;
 r += sm.sample_compare(shadowS, s.xy + float2(-.5, -.5) * texel * 1.5f, s.z);
 r += sm.sample_compare(shadowS, s.xy + float2(.5, -.5) * texel * 1.5f, s.z);
 r += sm.sample_compare(shadowS, s.xy + float2(-.5, .5) * texel * 1.5f, s.z);
 r += sm.sample_compare(shadowS, s.xy + float2(.5, .5) * texel * 1.5f, s.z);
 return r * .25f;
}
inline float3 tonemap(float3 x) {  // ACES 近似（Narkowicz），与 AgX 观感接近的柔和肩部
 x *= .6f;
 return saturate((x * (2.51f * x + .03f)) / (x * (2.43f * x + .59f) + .14f));
}
inline float coverage(PhoneMat m, float2 uv, texture2d_array<half> cut) {
 uint id = m.info.z;
 if (id == 0) return 1;
 if (id == 127u) { float2 g = fract(uv * 14.97f); return (g.x < .061f || g.y < .061f) ? 1 : 0; }
 return float(cut.sample(tileS, uv, id - 1).r);
}
struct FOut { half4 color [[color(0)]]; };

// 导航路线距离场：x = 沿线距离（float 位），y = half2(有符号横距, 中心线高度)。整数纹理不能过滤，手动双线性
inline float3 routeTexel(texture2d<uint> t, int2 q) {
 q = clamp(q, int2(0), int2(t.get_width() - 1, t.get_height() - 1));
 uint2 v = t.read(uint2(q)).xy;
 half2 lz = as_type<half2>(v.y);
 return float3(float(lz.x), as_type<float>(v.x), float(lz.y));
}
inline float3 routeAt(texture2d<uint> t, float2 tc) {
 tc -= .5f; float2 b = floor(tc), w = tc - b; int2 i = int2(b);
 return mix(mix(routeTexel(t, i), routeTexel(t, i + int2(1, 0)), w.x), mix(routeTexel(t, i + int2(0, 1)), routeTexel(t, i + int2(1, 1)), w.x), w.y);
}
// 照 engine/metal/transport.metal：橙色路线、浅色描边、「>」形箭头尖朝前进方向，走过的段变灰；返回涂料覆盖率，改写 base
inline float routePaint(texture2d<uint> t, constant RoutePaint& rp, float3 world, float dist, thread float3& base, thread float3& col) {
 float2 tc = (world.xy - rp.box.xy) * rp.box.z;
 if (any(tc < 1.f) || tc.x > float(t.get_width()) - 1 || tc.y > float(t.get_height()) - 1) return 0;
 float3 r = routeAt(t, tc);
 float lat = abs(r.x);
 float hw = rp.style.x * clamp(dist / 70.f, 1.f, 2.5f);        // 远看时加宽：手机画面小，太细会断成点
 if (lat > hw + .3f || abs(world.z - r.z) > 1.6f) return 0;
 float w = max(.03f, fwidth(r.x) * .75f);                       // 一个像素在地面上的宽度，抗锯齿
 float body = 1 - smoothstep(hw - w, hw + w, lat);
 bool walked = r.y < rp.style.y;
 col = walked ? float3(.30f, .33f, .38f) : float3(.86f, .25f, .035f);
 if (!walked) {
  float sc = hw / rp.style.x;
  float u = fract((r.y + 1.15f * lat / sc) / (2.6f * sc));
  float chev = (smoothstep(0.f, w * .5f + .05f, u * 2.6f) - smoothstep(.5f, .5f + w * .5f + .05f, u * 2.6f)) * (1 - smoothstep(hw * .55f - w, hw * .55f + w, lat));
  col = mix(col, float3(.92f, .88f, .80f), chev);
  float rim = smoothstep(hw - .28f * sc - w, hw - .28f * sc + w, lat);
  col = mix(col, float3(.92f, .88f, .80f), rim * .85f);
 }
 float paint = body * (walked ? .75f : .96f);
 base = mix(base, col, paint);
 return paint;
}
inline half4 shade(VOut in, bool front, constant FrameU& f, const device PhoneMat* mats,
                   Bank bank, texture2d_array<half> cut, depth2d<float> sm, bool cutout,
                   texture2d<uint> routeMap, constant RoutePaint& rp) {
 PhoneMat m = mats[in.mat];
 uint flags = m.info.x, kind = flags & KindMask;
 float3 V = f.eye.xyz - in.world; float dist = length(V); V /= dist;
 float3 N = normalize(in.normal);
 bool plant = (flags & FVegetated) != 0 || kind == KLeaf;
 (void)front; (void)plant;
 if (dot(N, V) < 0) N = -N;  // 双面：法线一律朝向视线（摄影测量网格的绕序不统一，投影又翻了 y）
 float alpha = 1;
 if (cutout) alpha = coverage(m, in.uv, cut);
 if (cutout && plant) alpha *= saturate((dist - 3.5f) / 5.f);  // 镜头前几米的树叶淡出（经 alpha-to-coverage 抖动），跟随导航时不被树冠挡住
 float3 base = m.base.rgb * float3(in.tint);
 float rough = clamp(m.base.a, .08f, 1.f), ao = 1;
 float3 G = N;   // 几何法线（环境光取样偏移用）
 if (m.info.y != 0xffffu) {
  uint tier = m.info.y >> 8, slot = m.info.y & 255u;
  float2 uv = in.uv * m.tiling.xy;
  half4 t = scanColor(bank, tier, uv, slot);      // rgb 颜色、a 环境遮蔽
  half4 d = scanDetail(bank, tier, uv, slot);     // xy 切线法线、b 粗糙度、a 高度
  float strength = m.tiling.z;
  base *= mix(float3(1), min(5.41f, float3(t.rgb) * m.reference.rgb), strength);
  rough = clamp(rough + clamp((float(d.b) - m.reference.w) * min(.74f, strength * .925f), -.38f, .44f), .08f, 1.f);
  if (!plant && m.info.z == 0) ao = mix(1.f, min(1.f, float(t.a) / max(.15f, m.extra.x)), .32f * strength + .105f);
  // 细节法线：没有逐顶点切线，用屏幕导数现推切线框（余切框架），强度照引擎 tiling.z
  float3 dp1 = dfdx(in.world), dp2 = dfdy(in.world); float2 du1 = dfdx(uv), du2 = dfdy(uv);
  float3 p2 = cross(dp2, N), p1 = cross(N, dp1);
  float3 T = p2 * du1.x + p1 * du2.x, B = p2 * du1.y + p1 * du2.y;
  float tb = max(dot(T, T), dot(B, B));
  if (tb > 1e-12f && m.tiling.w > 0) {
   float2 xy = float2(d.xy) * 2.f - 1.f; float k = rsqrt(tb);
   float3 nt = normalize(T * (xy.x * k) + B * (xy.y * k) + N * sqrt(max(.015f, 1.f - dot(xy, xy))));
   float3 nn = normalize(mix(N, nt, m.tiling.w));
   if (dot(nn, V) > .02f) N = nn;
  }
 }
 base = clamp(base, .004f, .95f);
 float paint = 0; float3 paintCol = 0;
 if (rp.style.z > 0 && !plant && N.z > .5f && !((flags & (FLake | FReservoir)) || kind == KLiquid))
  paint = routePaint(routeMap, rp, in.world, dist, base, paintCol);
 float3 L = f.sunDir.xyz;
 float sh = shadowAt(f, sm, in.world, N);
 float ndl = dot(N, L);
 float3 sky = f.skyColor.rgb;
 float hemi = .55f + .45f * N.z;
 float3 color;
 if ((flags & (FLake | FReservoir)) || kind == KLiquid) {
  // 水面：天空反射（菲涅耳）+ 太阳高光，细波法线
  float t = f.eye.w;
  float2 q = in.world.xy;
  float3 wn = normalize(float3(.035f * sin(q.x * .9f + t * 1.1f) + .02f * sin(q.y * 1.7f - t * 1.6f + q.x * .3f),
                               .03f * cos(q.y * .8f + t * .9f) + .02f * cos(q.x * 1.3f + t * 1.3f), 1));
  float3 R = reflect(-V, wn);
  float fres = .02f + .98f * pow(1 - saturate(dot(wn, V)), 5.f);
  float3 refl = skyAt(f, R);
  float3 body = base * (sky * .5f + f.sunColor.rgb * .06f) * .6f;
  float spec = pow(saturate(dot(R, L)), 600.f) * 40.f * sh;
  color = mix(body, refl, fres) + f.sunColor.rgb * spec * .05f;
 } else {
  // 环境光：引擎烘焙的辐照度体积（树下、檐下、楼间自然变暗，地面反光带颜色），照 Mac ambientVolume
  float trans = float(m.info.w & 255u) / 255.f;
  float3 gn = normalize(mix(G, N, .793f));
  float3 bias = plant ? G * .146f + float3(0, 0, .156f) : G * .721f;
  float4 E = irradiance(bank, f, in.world, gn, bias);
  if (plant) E = mix(E, irradiance(bank, f, in.world, -gn, float3(0, 0, .179f) - G * .121f), trans);
  uint kd = kind;
  if (!plant && (kd == KGround || kd == KEarth || kd == KGrass) && G.z > .75f) {
   float2 suv = ((in.world.xy - f.giSoilO.xy) / f.giSoilP.xy + .5f) / f.giSoilS.xy;
   if (all(suv > 0.f) && all(suv < 1.f)) { float4 Tg = float4(bank.soil.sample(lutS, suv)); if (Tg.w > .001f) E = mix(E, Tg, .914f * smoothstep(.75f, .97f, G.z)); }
  }
  // Probe irradiance includes indirect light and sky transport.
  float3 Ea=E.rgb;
  if (f.giInnerS.w < .5f) {   // 调试 -YLNoGI：旧的天光半球 + 地面反光
   float3 bounce = f.sunColor.rgb * (f.sunDir.z * .16f / M_PI_F) * saturate(.5f - .5f * N.z) * float3(1.0f, .95f, .82f);
   Ea = sky * hemi + bounce; E.w = 1;
  }
  float3 diffuse = base * (f.sunColor.rgb * (max(ndl, 0.f) * sh) / M_PI_F + Ea * ao);
  if (plant) diffuse += base * f.sunColor.rgb * (max(-ndl, 0.f) * sh * (trans * .6f + .12f)) / M_PI_F;  // 逆光透叶
  float3 H=normalize(L+V);
  float metal=clamp(float((m.info.w >> 8) & 255u)/255.f,0.f,1.f);
  float dielectric=float((m.info.w >> 16) & 255u)/1020.f;
  float3 R=reflect(-V,N);
  float nv=max(.002f,dot(N,V)),nl=saturate(ndl);
  float3 F0=mix(float3(dielectric),base,metal);
  float3 F=F0+(1.f-F0)*pow(1.f-saturate(dot(V,H)),5.f);
  float a2=max(rough*rough*rough*rough,.00017f);
  float nh=saturate(dot(N,H));
  float d=1.f+(a2-1.f)*nh*nh;
  float D=a2/(M_PI_F*d*d);
  float Gv=nl*sqrt(nv*nv*(1.f-a2)+a2);
  float Gl=nv*sqrt(nl*nl*(1.f-a2)+a2);
  float3 spec=F*(nl*sh*D*.5f/max(.0001f,Gv+Gl));
  // Split-sum BRDF integration, correlated Smith visibility. Occluded directions
  // receive diffuse bounce from the probe instead of assuming zero radiance.
  float4 rr=rough*float4(-1.f,-.0275f,-.572f,.022f)+float4(1.f,.0425f,1.04f,-.04f);
  float aa=min(rr.x*rr.x,exp2(-9.28f*nv))*rr.x+rr.y;
  float2 AB=float2(-1.04f,1.04f)*aa+rr.zw;
  float3 integrated=saturate(F0*AB.x+AB.y);
  float3 incident=E.rgb;
  if(!plant && (metal>.26f||kd==KGlass||rough<.48f)){
   float4 side=irradiance(bank,f,in.world,R,bias);
   float3 broad=mix(side.rgb,E.rgb,rough*rough);
   float viewSky=smoothstep(-.12f,.33f,R.z)*saturate(side.w)*(1.f-rough*rough);
   float3 upper=mix(f.horizon.rgb,f.zenith.rgb,pow(saturate(R.z),.55f));
   incident=mix(broad,upper,viewSky);
  }
  color=diffuse*(1.f-metal)*(1.f-integrated)+(f.sunColor.rgb*spec+incident*integrated*ao)*(1.f-paint);
  color += paintCol * paint * rp.style.w * (f.sunColor.rgb * .12f + sky * .5f);   // 一点自发光：树荫里也看得清
 }
 // 大气：按距离淡向地平线色（雾），远处淡出
 float fog = 1 - exp(-dist * f.skyColor.w);
 color = mix(color, f.horizon.rgb, saturate(fog));
 return half4(half3(color), half(alpha));
}
fragment FOut opaqueFS(VOut in [[stage_in]], bool front [[front_facing]], constant FrameU& f [[buffer(0)]], const device PhoneMat* mats [[buffer(1)]],
                       texture2d_array<half> cut [[texture(1)]], depth2d<float> sm [[texture(2)]],
                       texture2d<uint> routeMap [[texture(3)]], constant RoutePaint& rp [[buffer(2)]], BANK_PARAMS) {
 return {shade(in, front, f, mats, BANK, cut, sm, false, routeMap, rp)};
}
fragment FOut cutoutFS(VOut in [[stage_in]], bool front [[front_facing]], constant FrameU& f [[buffer(0)]], const device PhoneMat* mats [[buffer(1)]],
                       texture2d_array<half> cut [[texture(1)]], depth2d<float> sm [[texture(2)]],
                       texture2d<uint> routeMap [[texture(3)]], constant RoutePaint& rp [[buffer(2)]], BANK_PARAMS) {
 half4 c = shade(in, front, f, mats, BANK, cut, sm, true, routeMap, rp);
 // alpha-to-coverage：MSAA 下叶片边缘柔和；放大锐化让覆盖率接近 0/1，减少半透明叠加
 c.a = half(saturate((float(c.a) - .5f) / max(fwidth(float(c.a)), 1e-3f) + .5f));
 return {c};
}

// ---------------- 阴影图（太阳正交，深度） ----------------
struct SOut { float4 pos [[position]]; float2 uv; ushort mat [[flat]]; };
vertex SOut shadowStaticVS(uint vid [[vertex_id]], const device PV* vb [[buffer(0)]], constant M4& vp [[buffer(1)]]) {
 PV v = vb[vid]; SOut o; o.pos = vp * float4(float3(v.p), 1); o.uv = float2(v.uv); o.mat = ushort(v.material); return o;
}
vertex SOut shadowInstVS(uint vid [[vertex_id]], uint iid [[instance_id]], const device PV* vb [[buffer(0)]], constant M4& vp [[buffer(1)]],
                         const device Inst* inst [[buffer(2)]], const device uint* ids [[buffer(3)]]) {
 PV v = vb[vid]; Inst it = inst[ids[iid]];
 SOut o; o.pos = vp * float4(instPoint(it, float3(v.p)), 1); o.uv = float2(v.uv); o.mat = ushort(v.material); return o;
}
fragment void shadowCutFS(SOut in [[stage_in]], const device PhoneMat* mats [[buffer(0)]], texture2d_array<half> cut [[texture(1)]]) {
 if (coverage(mats[in.mat], in.uv, cut) < .5f) discard_fragment();
}

// ---------------- 天空（全屏三角形，画在最远处） ----------------
struct SkyOut { float4 pos [[position]]; float2 ndc; };
vertex SkyOut skyVS(uint vid [[vertex_id]]) {
 float2 p = float2((vid << 1) & 2, vid & 2) * 2 - 1;
 SkyOut o; o.pos = float4(p, 0, 1); o.ndc = p; return o;  // 反向 Z：0 为无穷远
}
fragment half4 skyFS(SkyOut in [[stage_in]], constant FrameU& f [[buffer(0)]]) {
 float2 uv = float2(in.ndc.x * .5f + .5f, .5f - in.ndc.y * .5f);
 float2 q = (uv - f.intr.zw) / f.intr.xy;
 float3 d = normalize(f.camFront.xyz + f.camRight.xyz * q.x + f.camDown.xyz * q.y);
 return half4(half3(skyAt(f,d)), 1);
}

// ---------------- 叠加层：路线带、我的位置、客流热区、地标名牌、河豚（照搬 engine/src/GuideOverlay.hpp 的着色） ----------------
struct OOut { float4 p [[position]]; float2 uv; float4 tint; float kind; };
vertex OOut overlayVS(uint id [[vertex_id]], const device OverlayVert* v [[buffer(0)]], constant float2& size [[buffer(1)]]) {
 OverlayVert a = v[id]; OOut o;
 o.p = float4(a.pos / size * float2(2, -2) + float2(-1, 1), a.z, 1);
 o.uv = a.uv; o.tint = a.tint; o.kind = a.kind; return o;
}
// 叠加层颜色是照搬 Mac 引擎的 sRGB 数值；这里的画面是 _sRGB 格式（写入时自动编码），先换成线性值
inline half4 lin(half4 premul) {
 float a = premul.a; if (a <= 0) return premul;
 float3 c = float3(premul.rgb) / a;
 c = select(pow((c + .055f) / 1.055f, 2.4f), c / 12.92f, c <= .04045f);
 return half4(half3(c * a), premul.a);
}
inline half4 overlayColor(OOut i, texture2d<half> t, float ghost);
inline half4 guideColor(OOut i, texture2d<half> t, texture2d<half> sheet, float ghost) {
 if (i.kind < .5) return overlayColor(i, t, ghost);  // 图集是 sRGB 纹理，采样已是线性
 if (i.kind > 4.5 && i.kind < 5.5) {  // 远处豚鼓鼓精灵：略降饱和融进实景；被挡住只留淡影
  constexpr sampler s(filter::linear, mip_filter::linear);
  half4 c = sheet.sample(s, i.uv);
  half l = dot(c.rgb, half3(.2126h, .7152h, .0722h));
  c.rgb = mix(half3(l), c.rgb, .82h);
  return c * half(i.tint.a * (ghost < 1 ? .3f : 1.f));
 }
 if (i.kind > 5.5 && i.kind < 6.5) {  // 脚下软影
  float r = length(i.uv), a = i.tint.a * pow(saturate(1 - r), 1.6f) * (ghost < 1 ? .35f : 1.f);
  return half4(0, 0, 0, half(a));
 }
 return lin(overlayColor(i, t, ghost));
}
inline half4 overlayColor(OOut i, texture2d<half> t, float ghost) {
 constexpr sampler s(filter::linear, mip_filter::linear);
 float g = ghost;
 if (i.kind < .5) {  // 图集贴图（预乘 alpha）；被挡住时半透明
  float k = g < 1 ? .45f : 1.f;
  return t.sample(s, i.uv) * half(i.tint.a * k);
 }
 if (i.kind > 2.5 && i.kind < 3.5 && g < 1) g = .55f;  // 热区多在树冠下，透出多一些
 i.tint.a *= g;
 if (i.kind > 1.5 && i.kind < 2.5) {  // 路线：uv.x 沿线距离（米），uv.y 横向 -1..1；tint.x 时间、tint.y 已走距离
  float ay = abs(i.uv.y), w = fwidth(ay) + 1e-4;
  bool done = i.uv.x < i.tint.y;
  float3 base = done ? float3(.62, .62, .6) : float3(.96, .42, .08);
  float3 edge = done ? float3(.35, .35, .34) : float3(.55, .16, .02);
  float3 c = mix(base, edge, smoothstep(.72 - w, .72, ay));
  // Longitudinal coordinate increases toward destination. Animate relative
  // to progress so even the accelerated walking demo sees forward flow.
  float ahead = i.uv.x - i.tint.y;
  float phase = (ahead - i.tint.x * 1.6f) / 4.f + ay * .28f;
  float chev = abs(fract(phase) - .5f);
  float aa = clamp(.65f * fwidth(phase), .004f, .12f);
  float fade = 1.f - smoothstep(.09f, .28f, fwidth(phase));
  float arrow = (1.f - smoothstep(.052f-aa,.052f+aa,chev)) * (1.f-smoothstep(.55f,.62f,ay));
  float wave = .86f + .14f * cos(6.2831853f * (phase-.5f) / 3.f);
  c = mix(c, float3(1), arrow * wave * fade * smoothstep(0.f,.65f,ahead));
  float a = (1 - smoothstep(1 - w, 1, ay)) * i.tint.w;
  return half4(half3(c * a), half(a));
 }
 if (i.kind > 2.5 && i.kind < 3.5) {
  float a = i.tint.a * (1 - smoothstep(.15, 1, i.uv.x));
  return half4(half3(i.tint.rgb * a), half(a));
 }
 if (i.kind > 3.5 && i.kind < 4.5) {
  float r2 = length(i.uv), w = fwidth(r2) + 1e-4;
  float a = (1 - smoothstep(1 - w, 1, r2)) * i.tint.a;
  float3 c = mix(i.tint.rgb, float3(1), smoothstep(.62 - w, .62, r2));
  return half4(half3(c * a), half(a));
 }
 float r = length(i.uv), w = max(fwidth(r), 1e-4), edge = fract(i.kind);
 float a = smoothstep(1 - edge - w, 1 - edge, r) * (1 - smoothstep(1 - w, 1, r));
 return half4(half3(i.tint.rgb), 1) * half(i.tint.a * a);
}

// ---------------- 近处的 3D 豚鼓鼓（ios/tools/tungugu.py 转出的官方 IP 模型，五档） ----------------
// 与场景同一套光照：太阳 + 阴影图 + 天光 + 地面反光、雾、色调映射；略降饱和，和实景的颜色站在一起
struct TOut { float4 pos [[position]]; float3 world; float3 normal; float2 uv; half3 col; half face; float fade [[flat]]; };
struct PufferV28 { packed_float3 p; uint n; packed_float2 uv; uint c; };
vertex TOut tunguguVS(uint vid [[vertex_id]], uint iid [[instance_id]], const device PufferV28* vb [[buffer(0)]], constant FrameU& f [[buffer(1)]],
                      const device PufferInst* inst [[buffer(2)]]) {
 PufferV28 v = vb[vid]; PufferInst it = inst[iid];
 float a = it.at.w - M_PI_F * .5f, c = cos(a), s = sin(a);   // 模型正面 +y → 朝 heading
 float3 p = float3(v.p), n = octDecode(v.n);
 float t = f.eye.w + it.at.x * .37f + it.at.y * .21f;
 p.z *= 1 + .025f * sin(t * 3.1f);                            // 走路时轻轻一颠
 float3 w = float3(c * p.x - s * p.y, s * p.x + c * p.y, p.z) + it.at.xyz;
 TOut o;
 o.pos = f.viewProj * float4(w, 1);
 o.world = w; o.normal = float3(c * n.x - s * n.y, s * n.x + c * n.y, n.z); o.uv = float2(v.uv);
 float3 srgb = float3(v.c & 255u, (v.c >> 8) & 255u, (v.c >> 16) & 255u) / 255.f;
 o.col = half3(select(pow((srgb + .055f) / 1.055f, 2.4f), srgb / 12.92f, srgb <= .04045f));
 o.face = half((v.c >> 24) > 127u ? 1 : 0);
 o.fade = it.misc.y;
 return o;
}
fragment FOut tunguguFS(TOut in [[stage_in]], constant FrameU& f [[buffer(0)]], constant float& level [[buffer(1)]],
                        texture2d_array<half> faces [[texture(0)]], depth2d<float> sm [[texture(2)]]) {
 constexpr sampler fs(filter::linear, mip_filter::linear, address::clamp_to_edge);
 float3 base = float3(in.col); float alpha = in.fade;
 if (in.face > .5h) {
  // 脸是一张贴在头套前的透明底贴图：没画到的地方透出头套
  half4 t = faces.sample(fs, in.uv, uint(level));   // glTF 的 UV 原点在左上，与 Metal 一致
  if (t.a < .45h) discard_fragment();
  base = float3(t.rgb) / max(float(t.a), .01f);       // 载入时预乘了 alpha，换回来
 }
 float3 V = f.eye.xyz - in.world; float dist = length(V); V /= dist;
 float3 N = normalize(in.normal); if (dot(N, V) < 0) N = -N;
 float3 L = f.sunDir.xyz;
 float sh = shadowAt(f, sm, in.world, N);
 float ndl = max(dot(N, L), 0.f);
 float3 bounce = f.sunColor.rgb * (f.sunDir.z * .16f / M_PI_F) * saturate(.5f - .5f * N.z);
 float3 color = base * (f.sunColor.rgb * ndl * sh / M_PI_F + f.skyColor.rgb * (.55f + .45f * N.z) + bounce);
 float3 H = normalize(L + V);
 color += f.sunColor.rgb * .03f * pow(saturate(dot(N, H)), 60.f) * sh;   // 塑料头套的一点高光
 color += base * f.skyColor.rgb * .25f * pow(1 - saturate(dot(N, V)), 3.f); // 轮廓天光，人物不发闷
 float l = dot(color, float3(.2126f, .7152f, .0722f));
 color = mix(float3(l), color, .85f);                                        // 略降饱和，融进实景
 float fog = 1 - exp(-dist * f.skyColor.w);
 color = mix(color, f.horizon.rgb, saturate(fog));
 return {half4(half3(color), half(alpha))};
}
// 被树冠、屋檐挡住的部分：只留一层淡影（深度 Less、不写深度、混合）
fragment half4 tunguguGhostFS(TOut in [[stage_in]], constant FrameU& f [[buffer(0)]]) {
 float3 c = float3(in.col) * .6f + .1f;
 float a = .22f * in.fade;
 return half4(half3(c * f.sunColor.rgb * .12f) * a, a);
}

// Scene-referred exposure on the unlabelled resolved frame.
// No atomics, no readback, deterministic pairwise reduction even with a 16-lane SIMD group.
constexpr sampler meterLin(filter::linear,coord::normalized,address::clamp_to_edge);
kernel void hdrMeasure(texture2d<half> film [[texture(0)]],device float4 &state [[buffer(0)]],
 constant float4 &settings [[buffer(1)]], uint i[[thread_index_in_threadgroup]]){
 threadgroup float2 sum[128];
 float2 pair=0;
 for(uint k=i;k<4096;k+=128u){
  float2 uv=(float2(k%64,k/64)+.5f)*(1.f/64.f);
  float3 rgb=float3(film.sample(meterLin,uv,level(0)).rgb);
  float L=clamp(fast::log2(max(.0004f,dot(rgb,float3(.2126f,.7152f,.0722f)))),-6.35f,1.625f);
  float2 q=uv-.5f;
  float w=.163f+fast::exp2(-6.81f*dot(q,q));
  pair+=float2(w*L,w);
 }
 sum[i]=pair;
 for(uint j=64;j>0;j>>=1){
  threadgroup_barrier(mem_flags::mem_threadgroup);
  if(i<j)sum[i]+=sum[i+j];
 }
 if(i==0){
  float level=sum[0].x/sum[0].y;
  float goal=settings.z+clamp(.128f-.721f*(level+2.738f),-1.836f,2.225f);
  float curr=(settings.y>.5f)?goal:state.x;
  float k=goal<curr?3.67f:1.417f;
  float a=1.f-fast::exp(-k*clamp(settings.x,0.f,.19f));
  state=float4(mix(curr,goal,a),level,goal,settings.x);
 }
}

fragment half4 displayFS(SkyOut in [[stage_in]], texture2d<half,access::read> linear[[texture(0)]],
 texture3d<half> cube[[texture(1)]],device const float4& state[[buffer(0)]]) {
 float3 L=float3(linear.read(uint2(in.pos.xy)).rgb);
 float3 a=(fast::log2(max(.0f,L*fast::exp2(state.x))+0x1p-14f)+14.f)*(95.f/22.f);
 float3 c=saturate(float3(cube.sample(meterLin,(a+.5f)/96.f,level(0)).rgb));
 float3 l=select(pow((c+.055f)/1.055f,float3(2.4f)),c/12.92f,c<=.04045f);
 return half4(half3(l),1);
}

fragment half4 overlayFS(OOut i [[stage_in]],texture2d<half> t [[texture(0)]],texture2d<half> sheet [[texture(1)]],texture2d<float,access::read> depth [[texture(2)]],constant float& opacity [[buffer(0)]],constant float4& info [[buffer(1)]]) {
 float2 uv=i.p.xy/info.xy;
 float z=depth.read(min(uint2(uv*float2(depth.get_width(),depth.get_height())),uint2(depth.get_width()-1,depth.get_height()-1))).r;
 float d=.25/max(i.p.z,1e-7f)*length(float3((uv-.5f)/info.zw,1.f));
 bool hidden=i.p.z>0 && d>z+max(.5f,z*.025f);
 if(hidden && i.kind>1.5f && i.kind<2.5f)discard_fragment();
 half4 c=guideColor(i,t,sheet,hidden?.25f:opacity);
 if(c.a<=0)return c;
 float3 rgb=max(float3(c.rgb)/float(c.a),0.f);
 return half4(half3(select(1.055f*pow(rgb,1.f/2.4f)-.055f,12.92f*rgb,rgb<=.0031308f))*c.a,c.a);
}
