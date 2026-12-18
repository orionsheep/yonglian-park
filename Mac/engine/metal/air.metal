// Quadrature of solar visibility along the first part of the eye ray.
// Sampling a sparse, world-space scattering term avoids double darkening the background dome.
kernel void aerial(TRACE_PARAMS,constant Frame& f[[buffer(6)]],device const HitPack* hits[[buffer(7)]],
 texture2d<half,access::write> sun [[texture(15)]],uint2 cell[[thread_position_in_grid]]){
 uint2 id=min(f.pixels.xy-1,cell*5+2);
 HitPack h=hits[id.y*f.pixels.x+id.x];
 float3 d=pixelDir(f.lens,rayUV(id,f));
 float length=h.object==Empty?256.f:min(distanceOf(h),256.f);
 float sum=0.f;
 uint N=f.tick.y==Maximum?9u:4u;
 float jitter=sequence2(id,f.tick.x,5u).y;
 float3 o=f.lens.eye.xyz;
 if(min(o.z,o.z+length*d.z)<47.f&&length>1.f){
  for(uint j=0;j<N;j++){
   float3 p=o+length*((float(j)+jitter)/float(N))*d;
   if(p.z<47.f&&obscured(scene,table,p,Solar,.0017f,427.f,Dry))sum+=1.f;
  }
 }
 sun.write(half4(half(sum*(length/float(N)))),cell);
}
inline float3 airColumn(Cache C,constant Frame& f,float3 L,float3 d,float m,float metersShadow){
 float mu=clamp(dot(d,Solar),-1.f,1.f);
 float3 sun=Beam*(.719f*phaseH(mu,.641f)+.057f*phaseH(mu,.01f))*float3(.79,.867,.995);
 float3 diffuse=float3(.246,.323,.402);
 float3 k=float3(.0002965,.0003056,.000326);
 if(enabled(f,FilmDay)){
  // Slightly thicker, cooler lower atmosphere around the distant residential
  // strip. Smooth fall-off with altitude, without washing nearby foliage.
  float closeGround=fast::exp(-max(.0f,f.lens.eye.z+.5f*m*d.z)*.0053f);
  k*=mix(float3(1.018f,1.104f,1.227f),float3(1.225f,1.334f,1.476f),closeGround);
  diffuse=float3(.277f,.37f,.496f);
 }
 float3 blocked=sun*(1.f-fast::exp(-k*min(metersShadow,m)));
 // Smooth limit for the haze layer at a low-elevation horizon. No geometry at infinity.
 float gain=max(.8f,1.f-(f.lens.eye.z+.5f*m*d.z)*.00039f);
 float3 T=fast::exp(-k*(m*gain));
 float3 v=L*T+(1.-T)*(sun+diffuse)-blocked;
 if(m>1843.f){
  float3 asym=skyRadiance(C.day,normalize(float3(d.xy,.001f)));
  v+=(asym-(sun+diffuse))*smoothstep(1843.f,14200.f,m)*(1.f-T);
 }
 return max(v,.0f);
}
