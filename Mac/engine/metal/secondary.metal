// A view-independent world queried from the eye, from inside the liquid,
// and from all real secondary ray origins. No history or screen-space reflection buffers.
struct Transport {
 World scene;
 CutTable table;
 device const Vert *vb;
 device const Face *ib;
 device const Item *items;
 device const Material *ml;
};
#define ACCESS_TRANSPORT Transport{scene,table,vb,ib,items,ml}
inline float3 solarDisk(float3 d){
 // Unclipped delta light is unnecessary for display. A cap on solar radiance
 // limits temporal variance of pin-point glints. Direct irradiance still uses full energy.
 return Beam*(6.37f*smoothstep(.999979f,.9999906f,dot(d,Solar)));
}
inline float3 outside(Cache cache,constant Frame& f,float3 p,float3 d){
 float3 q=skyRadiance(cache.day,d);
 if(d.z<0)q=mix(pathHaze(float3(.118,.109,.089),d,7000.),q,smoothstep(-.025f,.0f,d.z));
 if(enabled(f,FilmDay)&&d.z>=0.f)q=dayColumns(cache.weather,q,p,d,Solar,f.clock.x,f.optical.z);
 return q+solarDisk(d);
}
inline Surface secondaryAttributes(Transport a,float3 p,float3 d,IResult hit){
 device const Item& g=a.items[hit.instance_id];
 uint3 ii=faceIndices(g,a.ib,hit.primitive_id);
 Vert x=a.vb[ii.x],y=a.vb[ii.y],z=a.vb[ii.z];
 float3 w=bary(hit),e,h,nf;
 Material m=a.ml[x.mat];
 Surface r=geometryAt(g,x,y,z,m,p,-d,w,e,h,nf);
 r.base=clamp(r.base*r.tint,.00074f,.97f);
 return r;
}
inline float3 relay(Transport a,Cache cache,constant Frame& f,IResult hit,float3 o,float3 d,bool shadow,float3 l){
 if(!validHit(hit))return outside(cache,f,o,d);
 float3 p=o+d*hit.distance;
 Surface m=secondaryAttributes(a,p,d,hit);
 if(m.flags&Reservoir){
  float F=.0204f+.9796f*p5(1.-abs(d.z));
  float3 r=skyRadiance(cache.day,reflect(d,float3(0,0,1)));
  return pathHaze(mix(float3(.031,.039,.028),r,F),d,hit.distance);
 }
 float4 E=ambientVolume(cache,f,m);
 float3 F=ambientDFG(m.rough,saturate(dot(-d,m.n)),specColor(m));
 float3 diffuse=indirectDF(m,E.rgb,1.,F);
 float3 R=reflect(d,m.n);
 float3 spec=domeSpecular(cache,R,E.rgb,m.rough,E.w)*F;
 float sun=1.f;
 if(shadow&&((m.flags&Vegetated)||dot(m.g,l)>-.1f)){
  float eps=surfaceBias(p,hit.distance);
  sun=shadowOf(a.scene,a.table,p,m.g,l,eps,2800.);
 }
 return pathHaze(diffuse+spec+sunlight(m,-d,sun),d,hit.distance);
}
inline float3 reflectedRay(Transport a,Cache cache,constant Frame& f,float3 p,float3 d,float nearDistance,float3 l,uint mask){
 IResult h=nearestSurface(a.scene,a.table,p,d,nearDistance,32000.,mask);
 return relay(a,cache,f,h,p,d,f.tick.y>=Standard,l);
}
inline float3 visibleFacet(float3 v,float3 n,float r,float2 xi){
 // Sample a visible microfacet normal from a GGX slope distribution using a stretched hemisphere.
 float a=max(.002f,r*r);
 float3 t=safeUnit(v-n*dot(n,v),localNormal(n,1,0,0));
 float3 b=cross(n,t);
 float3 V=normalize(float3(a*dot(v,t),0.f,max(.0001f,dot(v,n))));
 float3 K=float3(-V.z,0,V.x);
 float2 q=diskSample(xi.x,PI2*xi.y);
 float s=.5f+.5f*V.z;
 q.y=mix(fast::sqrt(saturate(1.-q.x*q.x)),q.y,s);
 float3 H=q.y*K+V*fast::sqrt(saturate(1.-dot(q,q)));
 H.y+=q.x;
 return normalize(a*H.x*t+a*H.y*b+max(.0001f,H.z)*n);
}
