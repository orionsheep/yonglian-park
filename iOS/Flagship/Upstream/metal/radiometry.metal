// Numerical survey at unstructured surface sites. No raster or color images.
kernel void radiometry(TRACE_PARAMS,constant Frame &f[[buffer(6)]],device const float4 *query[[buffer(7)]],
 device float4 *answers[[buffer(8)]],LIGHT_PARAMS,uint id[[thread_position_in_grid]],uint lane[[thread_index_in_simdgroup]]){
 uint i=id/32;
 float3 p=query[3*i].xyz,n=query[3*i+1].xyz;
 uint mat=uint(query[3*i+2].x);Material m=ml[mat];
 Surface s;s.p=p;s.n=n;s.g=query[3*i+2].yzw;s.zone=uint(query[3*i+1].w);s.flags=m.tag.x;s.transmission=m.optical.y;
 uint rng=hash32(i*17u+lane+853u);
 uint N=512;
 float4 acc=0.f,openStats=0.f;
 for(uint j=lane;j<N;j+=32){
  bool back=(s.flags&Vegetated)!=0&&rnd(rng)<m.optical.y;
  float3 b=back?-n:n;
  float a=rnd(rng),q=rnd(rng);
  float3 dir=cosineSample(b,a,q*PI2);
  float v;
  float3 L=diffusePath(scene,table,vb,ib,items,ml,day,p+b*.0025f,dir,6,rng,v,.0025f);
  acc+=float4(L,v);
  float u=rnd(rng),k=rnd(rng);
  float3 d=sunPoint(diskSample(u,k*PI2));
  float3 point=p+s.g*copysign(.0016f,dot(s.g,d));
  float T=1.f,first=1.f;float isPlant=0;
  for(uint bounce=0;bounce<3;bounce++){
   IResult h=nearestSurface(scene,table,point,d,.0022f,8000.f,Dry);
   if(!validHit(h))break;
   first=0.f;
   uint vi=faceIndices(items[h.instance_id],ib,h.primitive_id).x;
   Material mx=ml[vb[vi].mat];
   if(!(mx.tag.x&Vegetated)){T=0.f;break;}
   isPlant=1.f;T*=.081f;
   point=point+d*h.distance;
  }
  openStats+=float4(first,T,isPlant,L.g*L.g);
 }
 acc=gather4(acc)/float(N);openStats=gather4(openStats)/float(N);
 if(!lane){
  Cache lights=ACCESS_LIGHTS;
  answers[3*i]=acc;answers[3*i+1]=ambientVolume(lights,f,s);answers[3*i+2]=openStats;
 }
}
