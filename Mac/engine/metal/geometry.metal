// Smooth mesh and measurement helpers shared by all optical and lighting passes.
inline float3 unormOct(uint v){
 float2 p=float2(as_type<short2>(v))*(1.f/32767.f);
 float3 k=float3(p.x,p.y,1.f-abs(p.x)-abs(p.y));
 if(k.z<0)k.xy=(1.-abs(k.yx))*select(float2(-1),float2(1),k.xy>=0);
 return fast::normalize(k);
}
inline float3 color10(uint tint){
 return float3(uint3(tint,tint>>10,tint>>20)&1023u)*(2.f/1023.f);
}
inline float3 offsetVector(device const Item& it,float3 v){return float3(dot(it.r0.xyz,v),dot(it.r1.xyz,v),dot(it.r2.xyz,v));}
inline float3 worldPoint(device const Item& it,float3 v){return offsetVector(it,v)+float3(it.r0.w,it.r1.w,it.r2.w);}
inline float3 worldNorm(device const Item& it,float3 v){return fast::normalize(float3(dot(it.n0.xyz,v),dot(it.n1.xyz,v),dot(it.n2.xyz,v)));}
inline float3 positionOf(Vert v){return float3(v.x,v.y,v.z);}
inline float2 UVof(Vert v){return float2(v.u,v.v);}
inline float3 pixelVector(Lens c,float2 uv){float2 q=(uv-c.intrinsics.zw)/c.intrinsics.xy;return c.front.xyz+c.right.xyz*q.x+c.down.xyz*q.y;}
inline float3 pixelDir(Lens c,float2 uv){return fast::normalize(pixelVector(c,uv));}
inline float3 toUVZ(Lens c,float3 p){
 float3 t=p-c.eye.xyz;
 float z=dot(c.front.xyz,t);
 return float3(c.intrinsics.zw+c.intrinsics.xy*float2(dot(c.right.xyz,t),dot(c.down.xyz,t))/max(z,1.e-6f),z);
}
using World = instance_acceleration_structure;
using IResult = intersector<triangle_data, instancing>::result_type;
inline IResult nearestGPU(World scene,float3 p,float3 d,float dmin,float dmax,uint mask){
 ray r;r.origin=p;r.direction=d;r.min_distance=dmin;r.max_distance=dmax;
 intersector<triangle_data,instancing> hit;
 hit.assume_geometry_type(geometry_type::triangle);
 hit.force_opacity(forced_opacity::opaque);
 return hit.intersect(r,scene,mask);
}
inline bool validHit(IResult hit){return hit.type==intersection_type::triangle;}
inline float3 bary(IResult hit){return float3(1.-hit.triangle_barycentric_coord.x-hit.triangle_barycentric_coord.y,hit.triangle_barycentric_coord);}
inline uint3 faceIndices(device const Item &it,device const Face *faces,uint pid){
 Face f=faces[it.meta.y+pid];
 return uint3(f.a,f.b,f.c)+it.meta.x;
}
#define GEOM_PARAMS World scene [[buffer(0)]],device const Vert* vb [[buffer(1)]],device const Face* ib [[buffer(2)]],device const Item* items [[buffer(3)]]

