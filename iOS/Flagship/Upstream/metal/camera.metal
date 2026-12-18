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
 // Only the navigation camera can cut back overhangs. Keep secondary rays,
 // shadows, the road, pedestrians and all near non-vegetation hits intact.
 float clearance=f.geom.w;
 if(clearance>0.f && validHit(h) && h.distance<clearance &&
    (uint(items[h.instance_id].n2.w)&Leaves)!=0u){
  // Keep trunks at the road edge visible. Only allow close wood cutback
  // if the camera itself moves inside it while changing follow distance.
  uint3 face=faceIndices(items[h.instance_id],ib,h.primitive_id);
  uint kind=ml[vb[face.x].mat].tag.x&255u;
  if((kind==Bark || kind==Wood) && h.distance>1.f){
   hits[id.y*f.pixels.x+id.x]=packHit(h);return;
  }
  uint mask=enabled(f,SplitGear)?(All&~Machine):All;
  IResult solid=nearestSurface(scene,table,f.lens.eye.xyz,dir,f.geom.x,clearance,mask&~Leaves);
  if(validHit(solid))h=solid;
  else h=nearestSurface(scene,table,f.lens.eye.xyz,dir,clearance,f.geom.y,mask);
 }
 hits[id.y*f.pixels.x+id.x]=packHit(h);
}

