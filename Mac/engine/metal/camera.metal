constant uint Empty=0xffffffffu;
constant float PI=3.141592653589793f;
constant float3 Rec709=float3(.2126,.7152,.0722);
inline float luminance(float3 c){return dot(c,Rec709);}
inline float2 rayUV(uint2 id,constant Frame&f){return (float2(id)+.5f+f.phase.xy)/float2(f.pixels.xy);}
inline bool enabled(constant Frame& f,uint which){return (f.tick.z&which)!=0;}
inline float sqr(float x){return x*x;}
inline float p5(float x){float b=x*x;return b*b*x;}
inline float3 safeUnit(float3 a,float3 fallback){float s=dot(a,a);return s>1e-20?a*fast::rsqrt(s):fallback;}
inline HitPack packHit(IResult h){
 if(!validHit(h))return HitPack{Empty,0,0,0};
 return HitPack{h.instance_id,h.primitive_id,as_type<uint>(half2(h.triangle_barycentric_coord)),as_type<uint>(h.distance)};
}
inline float3 weights(HitPack k){
 float2 w=float2(as_type<half2>(k.bary));
 return float3(1.f-w.x-w.y,w);
}
inline float distanceOf(HitPack h){return as_type<float>(h.dist);}
kernel void visibility(TRACE_PARAMS,constant Frame& f[[buffer(6)]],device HitPack* hits[[buffer(7)]],uint2 id[[thread_position_in_grid]]){
 float3 dir=pixelDir(f.lens,rayUV(id,f));
 IResult h=nearestSurface(scene,table,f.lens.eye.xyz,dir,f.geom.x,f.geom.y,enabled(f,SplitGear)?(All&~Machine):All);
 hits[id.y*f.pixels.x+id.x]=packHit(h);
}

