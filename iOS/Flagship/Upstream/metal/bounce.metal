// Irradiance integrator. Primary emission is the analytic dome, with explicit sun samples.
// Samples use albedo, tint and mean BRDF from the same Blender material table as live shading.
// This pass has no camera inputs. Outputs are world-domain directional irradiance, not photographs.
inline float3 diffusePath(World scene,CutTable table,device const Vert* vb,device const Face* ib,
 device const Item* items,device const Material* ml,texture2d<half> day,float3 p,float3 dir,
 uint bounces, thread uint& rng,thread float &open,float firstMin){
 float3 L=0,T=1;
 float path=0;
 open=0;
 for(uint bounce=0;bounce<=bounces;bounce++){
  IResult h=nearestSurface(scene,table,p,dir,bounce==0?firstMin:.0032,8500.f,All);
  if(!validHit(h)){
   L+=T*skyForRays(day,dir);if(bounce==0)open=1.f;break;
  }
  path+=h.distance;
  if(bounce==0)open=1.f-1.f/(1.f+h.distance*.717f);
  if(bounce==bounces)break;
  p+=dir*h.distance;
  device const Item& g=items[h.instance_id];
  uint3 fi=faceIndices(g,ib,h.primitive_id);
  Vert a=vb[fi.x],b=vb[fi.y],c=vb[fi.z];float3 w=bary(h);
  Material m=ml[a.mat];uint flags=m.tag.x;
  float3 n=worldNorm(g,unormOct(a.normal)*w.x+unormOct(b.normal)*w.y+unormOct(c.normal)*w.z);
  if(!isfinite(n.x))break;
  n=dot(n,dir)>0?-n:n;
  float3 albedo=m.base.rgb*(color10(a.albedo)*w.x+color10(b.albedo)*w.y+color10(c.albedo)*w.z);
  float transmission=0;
  if((flags&Vegetated)!=0){
   albedo*=g.tint.rgb;
   transmission=m.optical.y;
  }
  albedo=clamp(albedo,.001f,.91f);
  if((flags&Reservoir)!=0){
   // A rough, diffusely scattering water volume below the reflective interface.
   L+=T*float3(.028,.035,.024);
   float inv=1.-saturate(-dir.z),x=inv*inv;
   T*=.02037+.97963*x*x*inv;dir.z=abs(dir.z);
   p.z+=.003f;continue;
  }
  if((flags&Facing)!=0||m.physical.x>.54){
   float f=powr(saturate(1.+dot(n,dir)),5.f);
   float3 F0=mix(float3(.043),albedo,m.physical.x);
   float3 Fr=mix(F0,float3(1),f);
   float q=clamp(max(Fr.x,max(Fr.y,Fr.z)),.04f,.91f);
   float e=rnd(rng);
   if(e<q){
    T*=Fr/q;
    float3 refl=reflect(dir,n);
    float rough=m.base.w*m.base.w;
    float u=rnd(rng),v=rnd(rng);
    dir=normalize(mix(refl,cosineSample(n,u,v*PI2),rough));p+=n*.001f;continue;
   }
   T*=(1.-Fr)/(1.-q);
   if((flags&Facing)!=0&&rnd(rng)<m.optical.y){
    T*=mix(float3(.92f),albedo,.33);p-=n*.0025f;continue;
   }
  }
  float sx=rnd(rng),sy=rnd(rng);
  float3 toward=sunPoint(diskSample(sx,sy*PI2));
  float u=dot(toward,n);
  float cosWeight=mix(max(0.f,u),max(0.f,-u),transmission);
  T*=albedo*(1.f-m.physical.x)*.972;
  if(cosWeight>.00025f&&!obscured(scene,table,p+n*copysign(.00175f,u),toward,.0025f,2500.f,Dry))
    L+=T*(Beam*INV_PI)*cosWeight;
  if(bounce>=1){
   float q=clamp(max(T.x,max(T.y,T.z))*3,.15f,.935f);
   if(rnd(rng)>q)break;T/=q;
  }
  n=rnd(rng)<transmission?-n:n;
  float x1=rnd(rng),x2=rnd(rng);
  dir=cosineSample(n,x1,x2*PI2);
  p+=n*.00175f;
 }
 return select(clamp(L,0.f,21.f),float3(0),!isfinite(L));
}
inline uint3 unflatten(uint i,uint3 size){
 return uint3(i%size.x,(i/size.x)%size.y,i/(size.x*size.y));
}
inline float3 gridP(uint i,Grid g){return g.origin.xyz+g.pitch.xyz*float3(unflatten(i,g.size.xyz));}
inline float4 gather4(float4 a){return float4(simd_sum(a.x),simd_sum(a.y),simd_sum(a.z),simd_sum(a.w));}
kernel void probes(TRACE_PARAMS,texture2d<half> day [[texture(0)]],constant BakeRequest& job[[buffer(6)]],
 device half4* result[[buffer(7)]],uint idx[[thread_position_in_grid]],uint lane[[thread_index_in_simdgroup]]){
 uint slot=idx/32;if(slot>=job.work.y)return;
 uint lid=slot+job.work.x, N=job.work.z*32;
 float3 p=gridP(lid,job.grid);
 uint seed=hash32(lid^job.aux.x);
 float x0=unitRandom(hash32(seed+17171)),y0=unitRandom(hash32(seed+1781));
 uint rng=hash32(seed^lane^0xca4f9121u);
 float4 a=0,b=0,c=0,d=0,e=0,f=0;
 for(uint i=lane;i<N;i+=32){
  float z=2.f*(float(i)+x0)/float(N)-1.f;
  float2 q=diskSample(saturate(1.f-z*z),PI2*fract(.61803398875f*float(i)+y0));
  float3 w=float3(q,z);
  float open;
  float3 sample=diffusePath(scene,table,vb,ib,items,ml,day,p,w,job.work.w,rng,open,.0071f);
  float4 v=float4(sample,open);
  a+=v*max(0.f,w.x);b+=v*max(0.f,-w.x);
  c+=v*max(0.f,w.y);d+=v*max(0.f,-w.y);
  e+=v*max(0.f,w.z);f+=v*max(0.f,-w.z);
 }
 float scale=4.f/float(N);
 a=gather4(a)*scale;b=gather4(b)*scale;c=gather4(c)*scale;
 d=gather4(d)*scale;e=gather4(e)*scale;f=gather4(f)*scale;
 if(lane==0){
  uint n=job.work.y;
  result[slot]=half4(a);result[n+slot]=half4(b);result[2*n+slot]=half4(c);
  result[3*n+slot]=half4(d);result[4*n+slot]=half4(e);result[5*n+slot]=half4(f);
 }
}


// Horizontal diffuse lightmap for measured terrain. Ground-only rays avoid the building roofs in this pass.
kernel void receiverMap(TRACE_PARAMS,texture2d<half> day [[texture(0)]],constant BakeRequest& job[[buffer(6)]],
 device half4* result[[buffer(7)]],uint idx[[thread_position_in_grid]],uint lane[[thread_index_in_simdgroup]]){
 uint slot=idx/32;if(slot>=job.work.y)return;
 uint lid=slot+job.work.x, N=job.work.z*32;
 float3 p=gridP(lid,job.grid);p.z=8.0;
 uint seed=hash32(lid^job.aux.x);
 float x0=unitRandom(hash32(seed+3771)),y0=unitRandom(hash32(seed+1857));
 uint rng=hash32(seed^lane^0xba423918u);
 float4 color=0.f;
 float z=0;
 if(lane==0){
  IResult h=nearestSurface(scene,table,p,float3(0,0,-1),0.f,10.f,64u);
  if(validHit(h))z=p.z-h.distance;
 }
 z=simd_broadcast_first(z);
 if(z<.039f){if(!lane)result[slot]=half4(0,0,0,-1);return;}
 p.z=z+.034f;
 for(uint i=lane;i<N;i+=32){
  float r=(float(i)+x0)/float(N);float2 q=diskSample(r,PI2*fract(.61803398875f*float(i)+y0));
  float3 w=float3(q,sqrt(1.f-r));
  float open=0;
  float3 sample=diffusePath(scene,table,vb,ib,items,ml,day,p,w,job.work.w,rng,open,.018f);
  color+=float4(sample,open);
 }
 color=gather4(color)/float(N);
 if(lane==0)result[slot]=half4(color);
}
