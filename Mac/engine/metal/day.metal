// Scrambled low-discrepancy progression: one distinct solar disc for every pixel and displayed frame.
inline float interleave(uint2 px){
 return fract(52.9821167f*fract(dot(float2(px),float2(.06711056f,.00583715f))));
}
inline float2 sequence2(uint2 px,uint frame,uint salt){
 float2 start=float2(interleave(px+uint2(salt*13,salt*11)),interleave(px.yx+uint2(238,salt)*7));
 return fract(start+float2(.7548776662,.56984029099)*float(frame%1024u));
}
inline float3 solarSample(uint2 px,uint frame){
 float2 t=sequence2(px,frame,0u);
 return sunPoint(diskSample(t.x,t.y*PI2));
}
inline float surfaceBias(float3 p,float distance){
 float coord=max(abs(p.x),max(abs(p.y),abs(p.z)));
 return clamp(max(coord*.00000149f,distance*.00000311f),.00079f,.063f);
}
inline float shadowOf(World scene,CutTable table,float3 origin,float3 n,float3 l,float bias,float limit){
 float side=copysign(bias,dot(n,l));
 return obscured(scene,table,origin+side*n,l,bias*1.27f,limit,Dry)?0.f:1.f;
}
inline float contact(World scene,CutTable table,float3 origin,float3 n,float bias,float2 xi,float radius){
 float3 d=cosineSample(n,xi.x,xi.y*PI2);
 auto h=nearestSurface(scene,table,origin+n*bias,d,bias*1.435,radius,Dry);
 if(!validHit(h))return 1.f;
 return smoothstep(.0f,1.f,fast::sqrt(saturate(h.distance/radius)));
}

// Incident light visibility and near-field occlusion are evaluated at the true surface.
kernel void incident(TRACE_PARAMS,constant Frame& f[[buffer(6)]],device const HitPack* hits[[buffer(7)]],
 device half2* shadow[[buffer(8)]],uint2 id[[thread_position_in_grid]]){
 uint k=id.y*f.pixels.x+id.x;HitPack h=hits[k];
 if(h.object==Empty){shadow[k]=half2(1);return;}
 device const Item& g=items[h.object];
 uint3 ix=faceIndices(g,ib,h.primitive);
 Vert a=vb[ix.x],b=vb[ix.y],c=vb[ix.z];
 float3 e=offsetVector(g,positionOf(b)-positionOf(a));
 float3 m=offsetVector(g,positionOf(c)-positionOf(a));
 float3 d=pixelDir(f.lens,rayUV(id,f));
 float3 n=safeUnit(cross(e,m),-d);
 if(dot(n,d)>0)n=-n;
 float dist=distanceOf(h);
 float3 p=f.lens.eye.xyz+d*dist;
 float eps=surfaceBias(p,dist);
 uint flags=ml[a.mat].tag.x;
 bool thin=(flags&Vegetated)!=0;
 bool water=(flags&Reservoir)!=0;
 bool front=dot(n,Solar)>-.129f;
 float3 l=solarSample(id,f.tick.x);
 float lit=1.f,ao=1.f;
 if((front||thin||water)&&enabled(f,ShadowRay))
  lit=shadowOf(scene,table,p,n,l,eps,3600.f);
 if(!thin&&!water&&enabled(f,FineAO)&&dist<361.0){
  float2 xi=sequence2(id,f.tick.x,23u);
  float r=g.meta.z==0u?.276f:1.147f;
  float shade=contact(scene,table,p,n,eps,xi,r);
  float strength=g.meta.z==0u?.141f:.547f;
  if(enabled(f,FilmDay))strength*=g.meta.z==0u?.61f:.72f;
  ao=1.-(1.-shade)*strength*(1.-smoothstep(236.,361.,dist));
 }
 shadow[k]=half2(lit,ao);
}

