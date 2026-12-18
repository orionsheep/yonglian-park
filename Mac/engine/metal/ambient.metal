// RGB irradiance already divided by pi. No direct solar term in these volumes.
struct Cache {
 texture3d<half> core;
 texture3d<half> ring;
 texture2d<half> floorLight;
 texture2d<half> day,weather;
};
#define LIGHT_PARAMS texture3d<half> grid1 [[texture(6)]],texture3d<half> grid2[[texture(7)]],texture2d<half> groundGI[[texture(8)]],texture2d<half> day[[texture(9)]],texture2d<half> weather[[texture(17)]]
#define ACCESS_LIGHTS Cache{grid1,grid2,groundGI,day,weather}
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
// Estimate the skylight fraction from the measured blue excess and directional
// accessibility. Only that energy moves toward a broader daylight spectrum.
// Warm bounced light, dark enclosures, and the contact map remain independent.
inline float3 broadDaylight(float3 E,float visibility){
 float cool=saturate((E.b-.91f*E.r)/max(.005f,E.b));
 float seen=smoothstep(.025f,.76f,visibility);
 float diffuse=cool*(.69f+.31f*seen);
 return E*mix(float3(1),float3(1.439f,1.155f,.608f),diffuse);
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
 if(enabled(f,FilmDay)){
  E.rgb=broadDaylight(E.rgb,E.w);
  if(foliage){
   // Scattering from neighbouring laminae. Reuse opposite-side illumination
   // above, with a diffuse transport series per RGB channel for small leaves.
   float intercepted=(1.f-saturate(E.w))*.83f;
   float3 scatter=clamp(s.base*float3(.95f,1.13f,.82f),.0f,.37f);
   E.rgb/=1.f-scatter*intercepted;
   // Directional probe above the clump, scattered through overlapping leaves.
   if((s.flags&255u)==Leaf&&E.w<.84f){
    float3 canopy=irradiance(C,f,s.p,float3(0,0,1),float3(0,0,.81f)).rgb;
    float wrap=saturate(s.transmission*1.58f)*(1.f-smoothstep(.25f,.84f,E.w));
    E.rgb+=max(float3(0),broadDaylight(canopy,E.w)-E.rgb)*float3(.37f,.53f,.24f)*wrap;
   }
  }
 }
 return E;
}

