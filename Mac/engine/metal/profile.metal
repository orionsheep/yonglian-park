// Writes distances and numeric keys. Does not shade or produce pictures.
kernel void visibilityCost(GEOM_PARAMS,constant Query &q [[buffer(4)]],device float4* out [[buffer(5)]],uint2 pixel [[thread_position_in_grid]]){
 float2 uv=(float2(pixel)+q.options.xy)/float2(q.size.xy);
 float3 direction=pixelDir(q.lens,uv);
 IResult h=nearestGPU(scene,q.lens.eye.xyz,direction,.035f,26800.f,q.size.z);
 float4 values=float4(-1);
 if(validHit(h)){
  values=float4(h.distance,float(h.instance_id),float(h.primitive_id),0);
  if(q.size.w){
   device const Item& it=items[h.instance_id];
   uint3 f=faceIndices(it,ib,h.primitive_id);
   Vert a=vb[f.x],b=vb[f.y],c=vb[f.z];float3 w=bary(h);
   float3 n=worldNorm(it,unormOct(a.normal)*w.x+unormOct(b.normal)*w.y+unormOct(c.normal)*w.z);
   float3 point=worldPoint(it,positionOf(a)*w.x+positionOf(b)*w.y+positionOf(c)*w.z);
   values.y=dot(n,direction);values.z=float(a.mat);
   values.w=length(cross(point-q.lens.eye.xyz,direction));
  }
 }
 out[pixel.y*q.size.x+pixel.x]=values;
}

kernel void maskedCost(TRACE_PARAMS,constant Query &q [[buffer(6)]],device float4* out [[buffer(7)]],uint2 pixel [[thread_position_in_grid]]){
 float3 direction=pixelDir(q.lens,(float2(pixel)+q.options.xy)/float2(q.size.xy));
 IResult h=nearestSurface(scene,table,q.lens.eye.xyz,direction,.035f,26800.f,q.size.z);
 float4 values=float4(-1);
 if(validHit(h)){
  device const Item& it=items[h.instance_id];uint3 f=faceIndices(it,ib,h.primitive_id);
  Vert a=vb[f.x],b=vb[f.y],c=vb[f.z];float3 w=bary(h);
  float3 n=worldNorm(it,unormOct(a.normal)*w.x+unormOct(b.normal)*w.y+unormOct(c.normal)*w.z);
  float2 uv=UVof(a)*w.x+UVof(b)*w.y+UVof(c)*w.z;
  float3 point=worldPoint(it,positionOf(a)*w.x+positionOf(b)*w.y+positionOf(c)*w.z);
  uint type=ml[a.mat].tag.w;
  values=float4(h.distance,dot(n,direction),float(a.mat),length(cross(point-q.lens.eye.xyz,direction)));
  if(type!=0&&q.options.z>0)values.w=abs(uv.x);
 }
 out[pixel.y*q.size.x+pixel.x]=values;
}
