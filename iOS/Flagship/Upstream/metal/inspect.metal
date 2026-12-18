// A geometric query service for checking the measured surfaces. No image output.
kernel void inspect(TRACE_PARAMS,device const float4* req[[buffer(6)]],device float4* out[[buffer(7)]],uint i[[thread_position_in_grid]]){
 float4 a=req[3*i],b=req[3*i+1],c=req[3*i+2];float3 p=a.xyz,d=normalize(b.xyz);
 uint filter=uint(c.x);
 IResult h=nearestSurface(scene,table,p,d,a.w,b.w,filter);
 float4 info=-1.f;float4 hit=0.f;float4 norms=0.f;float4 face=0.f;
 if(validHit(h)){
  device const Item& it=items[h.instance_id];uint3 f=faceIndices(it,ib,h.primitive_id);
  Vert A=vb[f.x],B=vb[f.y],C=vb[f.z];float3 w=bary(h);
  float3 n=worldNorm(it,unormOct(A.normal)*w.x+unormOct(B.normal)*w.y+unormOct(C.normal)*w.z);
  float3 g=worldNorm(it,cross(positionOf(B)-positionOf(A),positionOf(C)-positionOf(A)));
  info=float4(h.instance_id,it.meta.w,h.primitive_id,A.mat);
  float3 q=p+h.distance*d;
  hit=float4(q,h.distance);
  norms=float4(n,dot(n,g));face=float4(g,distance(q,worldPoint(it,positionOf(A)*w.x+positionOf(B)*w.y+positionOf(C)*w.z)));
 }
 out[4*i]=info;out[4*i+1]=hit;out[4*i+2]=norms;out[4*i+3]=face;
}
