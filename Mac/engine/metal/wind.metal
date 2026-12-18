// Animated survey-space transforms. The RT tree is rebuilt on the GPU for all rays.
struct LiveInstance {
 packed_float3 column[4];
 uint options,mask,offset,index;
};
inline float3 spin(float3 p,float3 dir,float angle) {
 float c=fast::cos(angle),s=fast::sin(angle);
 return c*p+cross(dir,p)*s+(1-c)*dot(p,dir)*dir;
}
inline void normalRows(thread Item& r){
 float3 a=cross(r.r1.xyz,r.r2.xyz);
 float d=1.f/dot(r.r0.xyz,a);
 r.n0.xyz=a*d;
 r.n1.xyz=cross(r.r2.xyz,r.r0.xyz)*d;
 r.n2.xyz=cross(r.r0.xyz,r.r1.xyz)*d;
}
inline void rotateRig(thread Item& r,float3 p,float3 k,float a,bool cabin){
 float3 origin=float3(r.r0.w,r.r1.w,r.r2.w);
 origin=spin(origin-p,k,a)+p;
 r.r0.w=origin.x;r.r1.w=origin.y;r.r2.w=origin.z;
 if(!cabin){
  float3x3 rotation=transpose(float3x3(r.r0.xyz,r.r1.xyz,r.r2.xyz));
  float3x3 q=transpose(float3x3(spin(rotation[0],k,a),spin(rotation[1],k,a),spin(rotation[2],k,a)));
  r.r0.xyz=q[0];r.r1.xyz=q[1];r.r2.xyz=q[2];
  normalRows(r);
 }
}

kernel void animate(device const Item* rest[[buffer(0)]],device const float4* motion[[buffer(1)]],
 device Item* updated[[buffer(2)]],device LiveInstance* live[[buffer(3)]],
 constant Rig& rig[[buffer(4)]],device float4 *previousBend[[buffer(5)]],uint i[[thread_position_in_grid]]){
 Item r=rest[i];
 float4 prop=motion[i];
 if(prop.x>0.f&&rig.time.w>.0f){
  float z0=r.n0.w,z1=r.n1.w;
  float h=clamp(r.tint.w,.079f,27.f);
  float2 x=float2(r.r0.w,r.r1.w);
  float w=dot(x,float2(.257f,-.9664f));
  float time=rig.time.x;
  float a=time*prop.y;
  float sway=fast::sin(.234f*w-.973f*time)+.63f*fast::sin(.48*w-1.529*time+prop.z);
  float crest=fast::sin(a+prop.z)+.51f*fast::sin(2.467*a+prop.w+.45f*w)+.177*fast::sin(7.117*a+prop.z);
  float2 offset=float2(.257,-.9664)*(.503f*sway+.491f*crest)+float2(.9664,.257)*(.275f*fast::sin(a*1.23+prop.z));
  float2 shear=rig.time.w*prop.x*offset*h/max(.05f,z1-z0);
  // Bend from each instance's local root plane. Ground, tree pit and hardscape stay fixed.
  r.r0.z+=shear.x;r.r0.w-=shear.x*z0;
  r.r1.z+=shear.y;r.r1.w-=shear.y*z0;
  normalRows(r);
 }else if(prop.x<0){
  r.n2.w=prop.x==-2.f?-3.f-prop.y:(prop.x==-3.f?-2.f:-1.f);
  if(prop.x==-3.f)rotateRig(r,rig.mill.xyz,rig.spindle.xyz,rig.time.z,false);
  else rotateRig(r,rig.wheel.xyz,rig.axle.xyz,rig.time.y,prop.x==-2.f);
 }
 // A tree's linear animation is a height dependent shear in its own frame.
 // The inverse is evaluated at the exact primary hit, including wind gusts.
 float4 bend=0;
 if(prop.x>0.f){
  Item last=updated[i];
  bend=float4(last.r0.z-r.r0.z,last.r1.z-r.r1.z,last.r0.w-r.r0.w,last.r1.w-r.r1.w);
 }
 previousBend[i]=bend;
 updated[i]=r;
 for(uint k=0;k<4;k++)live[i].column[k]=packed_float3(r.r0[k],r.r1[k],r.r2[k]);
}

