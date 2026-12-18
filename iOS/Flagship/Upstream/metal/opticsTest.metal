kernel void inspectOptics(GEOM_PARAMS,device const Material* ml [[buffer(4)]],constant Frame& f[[buffer(6)]],device HitPack* hits[[buffer(7)]],
 SURF_PARAMS,device float4* test[[buffer(8)]],uint2 id[[thread_position_in_grid]]){
 uint k=id.y*f.pixels.x+id.x;
 HitPack h=hits[k];
 float4 value=-1.f;
 if(h.object!=Empty){
  float3 d=pixelDir(f.lens,rayUV(id,f));
  Surface s=hitSurface(items,vb,ib,ml,h,f.lens.eye.xyz+d*distanceOf(h),-d,scans,volume,f);
  value=float4(s.base.xyz,s.rough+s.ao+dot(s.g,s.n));
 }
 test[k]=value;
}
