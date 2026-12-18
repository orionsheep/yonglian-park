// A 4-sample hardware visibility buffer (up to 64 sites at distance).
// The real meshes remain in the ray tree for sunlight, glass, contact and water.
vertex float4 motionVertex(uint i [[vertex_id]],device const Vert* vb[[buffer(0)]],
 device const Item* items[[buffer(1)]],constant Frame& f[[buffer(2)]],constant ExposureGate& gate[[buffer(3)]],
 constant uint4& record[[buffer(4)]]){
 device const Item& obj=items[record.x];
 float3 rel=worldPoint(obj,positionOf(vb[obj.meta.x+i]))-f.lens.eye.xyz;
 float z=dot(f.lens.front.xyz,rel);
 float2 screen=f.lens.intrinsics.zw*z+f.lens.intrinsics.xy*float2(dot(rel,f.lens.right.xyz),dot(rel,f.lens.down.xyz));
 screen=(screen-gate.shift.xy/float2(f.pixels.xy)*z)*(gate.shift.z/gate.shift.w);
 return float4((2.f*screen-z)*float2(1,-1),f.geom.x,z);
}
fragment uint motionID(uint face[[primitive_id]],constant uint& marker[[buffer(0)]]){
 return marker|face;
}
kernel void emptyGear(texture2d<half,access::write> output[[texture(16)]],uint2 id[[thread_position_in_grid]]){
 output.write(half4(0),id);
}
inline HitPack steelHit(constant ExposureGate& gate,device const Item* items,device const Face* ib,
 device const Vert* vb,uint word,float3 eye,float3 d){
 uint instance=gate.instance[(word>>26u)-1u].x;
 uint primitive=word&0x03ffffffu;
 device const Item& x=items[instance];
 uint3 tri=faceIndices(x,ib,primitive);
 float3 a=positionOf(vb[tri.x]);
 float3 v0=offsetVector(x,positionOf(vb[tri.y])-a);
 float3 v1=offsetVector(x,positionOf(vb[tri.z])-a);
 float3 h=cross(d,v1),s=eye-worldPoint(x,a),q=cross(s,v0);
 float det=dot(v0,h);
 float3 stz=float3(dot(s,h),dot(d,q),dot(v1,q))/copysign(max(abs(det),1.e-21f),det);
 float2 w=saturate(stz.xy);
 uint packed=as_type<uint>(half2(w/max(1.f,w.x+w.y)));
 return HitPack{instance,primitive,packed,as_type<uint>(stz.z)};
}
kernel void illuminateGear(TRACE_PARAMS,constant Frame& f[[buffer(6)]],
 constant ExposureGate& gate[[buffer(7)]],constant Rig& rig[[buffer(8)]],
 SURF_PARAMS,LIGHT_PARAMS,texture2d_ms<uint> tags[[texture(12)]],
 texture2d<half> last[[texture(13)]],texture2d<float> behind[[texture(14)]],
 texture2d<half> air[[texture(15)]],texture2d<half,access::write> output[[texture(16)]],
 uint2 id[[thread_position_in_grid]]){
 int S=int(gate.shift.z);
 int2 start=(int2(id)-int2(gate.shift.xy))*S;
 float2 res=float2(f.pixels.xy);
 if(any(start<0)||any(start+S>int2(f.pixels.xy)*int(gate.shift.w))){output.write(half4(0),id);return;}
 float2 uv=(float2(id)+.5f)/res;
 float z=behind.read(id).x;
 float n=0,score=2.f;
 HitPack hit={Empty,0,0,0};
 float2 offset=0;
 for(int y=0;y<S;y++)for(int x=0;x<S;x++){
  uint2 at=uint2(start+int2(x,y));
  for(int j=0;j<4;j++){
   uint word=tags.read(at,j).x;
   if(!word)continue;
   float2 pt=(float2(x,y)+gate.xy[j].xy)/float(S)-.5f;
   float3 dir=pixelDir(f.lens,uv+pt/res);
   HitPack sample=steelHit(gate,items,ib,vb,word,f.lens.eye.xyz,dir);
   float D=distanceOf(sample);
   if(!(D>0.f&&D<z))continue;
   n+=1.f;
   float merit=dot(pt,pt);
   if(merit<score){
    hit=sample;offset=pt;score=merit;
   }
  }
 }
 if(hit.object==Empty){output.write(half4(0),id);return;}
 float alpha=n/(4.f*float(S*S));
 float dist=distanceOf(hit);
 float3 ray=pixelDir(f.lens,uv+offset/res);
 float3 pos=f.lens.eye.xyz+dist*ray;
 Surface mat=hitSurface(items,vb,ib,ml,hit,pos,-ray,scans,volume,f);
 float bias=surfaceBias(pos,dist);
 float2 incident=float2(1);
 if(dot(mat.g,Solar)>-.129f)incident.x=shadowOf(scene,table,pos,mat.g,solarSample(id,f.tick.x),bias,3600.f);
 if(enabled(f,FineAO))incident.y=mix(1.f,contact(scene,table,pos,mat.g,bias,sequence2(id,f.tick.x,23u),1.147f),.54f);
 Cache C=ACCESS_LIGHTS;
 Transport tracer=ACCESS_TRANSPORT;
 float3 L;
 // Use the temporally integrated view through the passenger's own thin window.
 // The base pass excludes machines. Recover wheels and adjacent cars at this ray.
 if(f.geom.w>.5f && dist<1.62f && (mat.flags&Facing) && mat.transmission>.1f){
  float grazing=1.f-saturate(abs(dot(mat.n,ray)));
  float F=.04f+.96f*powr(grazing,5.f);
  float loss=.035f+.09f*(1.f-mat.transmission);
  float a=F+(1.f-F)*loss;
  float3 glass=opaqueRadiance(tracer,C,f,mat,-ray,incident,id,dist);
  IResult other=nearestSurface(scene,table,pos,ray,.009f,max(.01f,z-dist),Machine);
  if(validHit(other)){
   float3 l=solarSample(id,f.tick.x);
   float3 gearL=relay(tracer,C,f,other,pos,ray,f.tick.y>=Fine,l);
   L=mix(gearL,glass,a);
  }else{
   alpha*=a;
   L=glass;
  }
 }else L=opaqueRadiance(tracer,C,f,mat,-ray,incident,id,dist);
 float shadowPath=enabled(f,Aerial)?float(air.sample(lutS,uv,level(0)).r):0.f;
 L=clamp(airColumn(C,f,L,ray,dist,shadowPath),0.f,12.f);
 // Premultiplied coverage lives on the moving surface only. A departing
 // carriage cannot leave its colour in the landscape history.
 uint drive=uint(-items[hit.object].n2.w);
 float3 p=f.lens.eye.xyz+dist*pixelDir(f.lens,uv);
 if(f.clock.w>.5f&&drive>0)p=priorMachine(rig,p,drive);
 float3 prev=toUVZ(f.previous,p);
 if(f.tick.x>0&&prev.z>0&&all(prev.xy>0)&&all(prev.xy<1)){
  float4 h=float4(last.sample(sensorLinear,prev.xy,level(0)));
  if(h.w>.048f){
   float3 old=h.rgb/h.w;
   float moving=smoothstep(.03f,.78f,length((prev.xy-uv)*res));
   float thin=1.f-alpha;
   float contrast=abs(luminance(old)-luminance(L))/(.12f+luminance(old)+luminance(L));
   float rate=mix(.083f,.313f,moving)+.39f*smoothstep(.46f,.85f,contrast);
   L=mix(old,L,max(rate,1.f/(1.f+float(f.tick.x))));
   alpha=mix(alpha,h.w,.14f*thin*moving);
  }
 }
 output.write(half4(half3(L*alpha),half(alpha)),id);
}
