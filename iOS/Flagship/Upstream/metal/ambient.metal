// RGB irradiance already divided by pi. No direct solar term in these volumes.
struct Cache {
 texture3d<half> core;
 texture3d<half> ring;
 texture2d<half> floorLight;
 texture2d<half> day;
};
#define LIGHT_PARAMS texture3d<half> grid1 [[texture(6)]],texture3d<half> grid2[[texture(7)]],texture2d<half> groundGI[[texture(8)]],texture2d<half> day[[texture(9)]]
#define ACCESS_LIGHTS Cache{grid1,grid2,groundGI,day}
inline float probeBorder(float3 q,float3 size){
 float3 w=min(q,size-1.f-q);return saturate(.324f*min(w.x,min(w.y,w.z)));
}
inline float4 cubeIrradiance(texture3d<half> grid,float3 p,float3 size,float3 n){
 float3 uv=(clamp(p,float3(0),size-1.f)+.5f)/size;
 float3 from=float3(uv.xy,uv.z*(1.f/6));
 float3 face=float3(n.x<0?1.:0.,n.y<0?3.:2.,n.z<0?5.:4.);
 float4 X=float4(grid.sample(lutS,from+float3(0,0,face.x/6.),level(0)));
 float4 Y=float4(grid.sample(lutS,from+float3(0,0,face.y/6.),level(0)));
 float4 Z=float4(grid.sample(lutS,from+float3(0,0,face.z/6.),level(0)));
 float3 w=n*n;
 return X*w.x+Y*w.y+Z*w.z;
}
inline float4 fallbackE(float3 n){
 // Unoccluded hemisphere and an average rebound from earth. Used outside the survey or high above.
 float3 downColor=float3(.156,.132,.096);
 return float4(mix(downColor,SkyIrradiance,saturate(.556+.444*n.z)),.993);
}


inline float4 irradiance(Cache C,constant Frame& f,float3 p,float3 n,float3 bias){
 float3 A=float3(f.inner.size.xyz);
 float3 u=(p-f.inner.origin.xyz)/f.inner.pitch.xyz+bias;
 float w=probeBorder(u,A);
 float4 inner=0.;
 if(w>0)inner=cubeIrradiance(C.core,u,A,n);
 if(w>=1.f)return inner;
 float3 B=float3(f.outer.size.xyz);
 float3 v=(p-f.outer.origin.xyz)/f.outer.pitch.xyz+bias*.71f;
 float t=probeBorder(v,B);
 float4 outer=fallbackE(n);
 if(t>0)outer=mix(outer,cubeIrradiance(C.ring,v,B,n),t);
 return mix(outer,inner,w);
}
inline float4 ambientVolume(Cache C,constant Frame& f,thread const Surface& s){
 bool foliage=(s.flags&Vegetated)!=0;
 float3 n=safeUnit(mix(s.g,s.n,.793f),s.n);
 float3 bias=foliage?s.g*.146f+float3(0,0,.156):s.g*.721f;
 float4 E=irradiance(C,f,s.p,n,bias);
 if(foliage)E=mix(E,irradiance(C,f,s.p,-n,float3(0,0,.179f)-s.g*.121f),s.transmission);
 if(s.zone==0u&&!(s.flags&City)&&s.g.z>.75f){
  float2 uv=((s.p.xy-f.soil.origin.xy)/f.soil.pitch.xy+.5f)/float2(f.soil.size.xy);
  if(all(uv>.0f)&&all(uv<1.)){
   float4 T=float4(C.floorLight.sample(lutS,uv,level(0)));
   if(T.w>.001f)E=mix(E,T,.914f*smoothstep(.75f,.97f,s.g.z));
  }
 }
 return E;
}

