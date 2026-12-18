// Radiance accumulation at native sensor resolution. Never refers to source imagery.
constexpr sampler sensorLinear(coord::normalized,address::clamp_to_edge,filter::linear);
constexpr sampler sensorPoint(coord::normalized,address::clamp_to_edge,filter::nearest);
inline float3 yc(float3 v){return float3(dot(v,float3(.25,.50,.25)),(v.r-v.b)*.5f,(2.*v.g-v.r-v.b)*.25f);}
inline float3 rgb(float3 v){return float3(v.x+v.y-v.z,v.x+v.z,v.x-v.y-v.z);}
inline float3 clipSegment(float3 p,float3 center,float3 span){
 float3 dir=p-center;
 float3 t=abs(dir)/(span+.00091f);
 return center+dir/max(1.f,max(t.x,max(t.y,t.z)));
}
// Compact reconstruction with bicubic lobes. History is linear HDR, with
// the 4th channel tracking the effective sample count of the receiving pixel.
inline float4 historyAt(texture2d<half> t,float2 uv,float2 size){
 float2 q=uv*size;
 float2 ij=floor(q-.5f)+.5f;
 float2 x=q-ij;
 float2 x2=x*x;
 float2 a=x*(x2*(-.5f)+x-.5f);
 float2 b=1.f+x2*(1.5f*x-2.5f);
 float2 c=x*(.5f+x*(2.f-1.5f*x));
 float2 d=x2*(.5f*x-.5f);
 float2 w=b+c;float2 P=(ij+c/w)/size;
 float2 T=(ij-1)/size,Q=(ij+2)/size;
 float4 v=float4(t.sample(sensorLinear,P,level(0)))*(w.x*w.y);
 v+=float4(t.sample(sensorLinear,float2(P.x,T.y),level(0)))*(w.x*a.y);
 v+=float4(t.sample(sensorLinear,float2(P.x,Q.y),level(0)))*(w.x*d.y);
 v+=float4(t.sample(sensorLinear,float2(T.x,P.y),level(0)))*(a.x*w.y);
 v+=float4(t.sample(sensorLinear,float2(Q.x,P.y),level(0)))*(d.x*w.y);
 return max(.0f,v/(w.x+w.y-w.x*w.y));
}
inline float3 priorMachine(constant Rig& g,float3 p,uint index){
 if(index>=3u)return p+g.previousPin[index-3u].xyz;
 float3 hub=index==1u?g.wheel.xyz:g.mill.xyz;
 float3 axis=index==1u?g.axle.xyz:g.spindle.xyz;
 return hub+spin(p-hub,axis,g.previousPin[index-1u].w);
}
// Project a real material point back through the last lens. Difference from
// an infinite ray is the parallax. Pure yaw or a changing focal length alone
// never uncovers a different surface along an already-visible ray.
inline float3 lastWindPosition(device const Item* items,device const float4* bends,uint k,float3 p){
 device const Item& it=items[k];float4 d=bends[k];
 float3 rel=p-float3(it.r0.w,it.r1.w,it.r2.w);
 float localZ=dot(rel,float3(it.n0.z,it.n1.z,it.n2.z));
 return p+float3(d.xy*localZ+d.zw,0);
}
inline float3 compressLight(float3 p,float shoulder){
 return p/(1.f+shoulder*luminance(p));
}
inline float3 restoreLight(float3 p,float shoulder){
 return max(0.f,p)/max(.008f,1.f-shoulder*luminance(p));
}
inline float2 texProject(Lens l,float3 v){
 return l.intrinsics.zw+l.intrinsics.xy*float2(dot(v,l.right.xyz),dot(v,l.down.xyz))/max(1.e-7f,dot(v,l.front.xyz));
}
kernel void accumulate(device const HitPack* hits[[buffer(0)]],device const float4 *bends[[buffer(1)]],
 device const Item* items[[buffer(2)]],constant Frame& f[[buffer(6)]],constant Rig& rig[[buffer(7)]],
 texture2d<half> input[[texture(0)]],texture2d<float> depth[[texture(1)]],
 texture2d<half> prior[[texture(2)]],texture2d<float> lastDepth[[texture(3)]],
 texture2d<half,access::write> dest[[texture(4)]],uint2 dst[[thread_position_in_grid]]){
 uint SS=dest.get_width()/f.pixels.x;
 uint2 id=dst/SS;
 float2 sub=(float2(dst%SS)+.5f)/float(SS)-.5f;
 float4 raw=float4(input.read(id));
 uint drive=uint(.5f*raw.a);
 float coverage=raw.a-2.f*float(drive);
 bool water=coverage>.912f,leaf=coverage>.37f&&!water,glass=coverage>.1f&&!water&&!leaf;
 float z=depth.read(id).x;
 float2 size=float2(f.pixels.xy);
 float2 uv=(float2(id)+.5f+sub)/size;
 float3 dir=pixelDir(f.lens,uv);
 float3 pos=f.lens.eye.xyz+dir*z;
 float3 priorP=pos;
 bool rotating=drive>0&&f.clock.w>.5f;
 if(rotating)priorP=priorMachine(rig,pos,drive);
 else if(leaf&&enabled(f,Motion)){
  uint obj=hits[id.y*f.pixels.x+id.x].object;
  if(obj!=Empty)priorP=lastWindPosition(items,bends,obj,pos);
 }
 float3 oldView=priorP-f.previous.eye.xyz;
 float2 q=texProject(f.previous,oldView);
 float delta=length(size*(q-uv));
 float pshift=length(size*(q-texProject(f.previous,dir)));
 float bend=length(priorP-pos)/max(.00008f,z*f.optical.z);
 bool steady=f.tick.w>0;
 bool stopped=f.geom.z>0;
 if(steady&&(!rotating&&(!leaf||bend<.014f))){q=uv;delta=0;pshift=0;}
 bool valid=f.tick.x>0&&dot(oldView,f.previous.front.xyz)>.0001f&&all(q>0)&&all(q<1);
 float parallax=0.f,depthRisk=0.f;
 float pitch=max(.00038f,z*f.optical.z);
 if(valid&&pshift>.035f){
  float2 j=q*size-f.phase.zw;
  int2 lo=int2(floor(j-.5f));float best=1.e9f;
  float lastZ=length(oldView);
  for(int y=0;y<2;y++)for(int x=0;x<2;x++){
   uint2 v=uint2(clamp(lo+int2(x,y),int2(0),int2(f.pixels.xy)-1));
   float d=lastDepth.read(v).x;
   float diff=abs(lastZ-d);
   // Disparity is the projected separation of visible and reconstructed layers.
   float offset=pshift*diff/max(.02f,d);
   best=min(best,offset*smoothstep(1.2f,6.8f,diff/pitch));
  }
  parallax=best;
  depthRisk=smoothstep(.174f,2.13f,parallax);
 }
 float follow=smoothstep(.10f,1.4f,delta);
 float3 approx=0,m=0,sq=0;
 float sigmaW=water?1.22f:(SS>1?mix(11.1f,8.1f,follow):mix(5.7f,3.7f,follow));
 float total=0;
 float3 loC=1.e4f,hiC=-1.f;
 float shoulder=water?.554f:.102f;
 float machinery=0.f;
 float centerDepth=z;
 for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){
  uint2 at=uint2(clamp(int2(id)+int2(x,y),int2(0),int2(f.pixels.xy)-1));
  float4 s=float4(input.read(at));
  float3 v=compressLight(s.rgb,shoulder);
  float3 c=yc(v);m+=c;sq+=c*c;loC=min(loC,c);hiC=max(hiC,c);
  float2 d=float2(x,y)+f.phase.xy-sub;
  float w=fast::exp2(-sigmaW*dot(d,d));
  bool isRide=s.a>=1.5f;
  if(isRide)machinery=max(machinery,w);
  if(water){
   float depthError=abs(depth.read(at).x-centerDepth)/pitch;
   w*=(s.a>.91f&&s.a<1.5f)?mix(1.f,.31f,smoothstep(9.f,65.f,depthError)):.038f;
  }
  approx+=v*w;total+=w;
 }
 approx/=max(total,.00001f);
 float3 result=approx;float count=1;
 if(valid){
  float4 prev=delta<=.002f?float4(prior.read(dst)):historyAt(prior,q,size*float(SS));
  float3 priorYC=yc(compressLight(prev.rgb,shoulder));
  float3 avg=m/9.f;
  float3 std=fast::sqrt(abs(sq/9.f-avg*avg));
  float3 extent=std*(2.43f-.79f*depthRisk);
  float3 floorC=max(loC-.24f*extent,avg-extent),ceilC=min(hiC+.24f*extent,avg+extent);
  float3 limited=clipSegment(priorYC,.5f*(floorC+ceilC),.5f*(ceilC-floorC)+.004f);
  float gap=abs(limited.x-priorYC.x);
  float changed=smoothstep(.035f,.49f,gap/(.092f+avg.x+.96f*std.x));
  // A stale history at an uncovering is different from a fine strip whose
  // coverage varies within a pixel. Clip only as fast as parallax permits.
  float dynamic=smoothstep(.027f,.84f,pshift);
  float response=clamp(changed*(.055f+.36f*dynamic)+depthRisk*.41f,0.f,1.f);
  float w=stopped?.00391f:mix(.0105f,.058f,smoothstep(.012f,.44f,delta));
  w+=.026f*smoothstep(.74f,9.f,delta);
  if(!stopped&&leaf)w=max(w,.019f+.058f*smoothstep(.013f,.49f,bend));
  if(water&&!stopped){
   w=max(w,.081f+.051f*follow);
   response*=.32f;
  }
  if(stopped&&steady)response=0;
  if(f.clock.w>.5f&&machinery>.022f){
   float active=rotating?1.f:smoothstep(.013f,.48f,machinery);
   response=mix(response,1.f,active*.79f);
   w=max(w,.37f*active);
  }
  w=max(w,1.f/max(1.f,prev.w+1.f));
  w=max(w,depthRisk*(water?.45f:.832f));
  w=max(w,changed*dynamic*.536f);
  float3 history=rgb(mix(priorYC,limited,response));
  result=max(.0f,mix(history,approx,w));
  count=min(1.f/max(.001f,w),256.f);
 }
 dest.write(half4(half3(min(87.f,restoreLight(result,shoulder))),half(count)),dst);
}
// Bounded centre-weighted log light meter. Fixed optics means the recorded aerial/photographic EV.
// A moving viewer retains a continuous eye response instead of snapping between shot profiles.
kernel void meter(constant Frame& f[[buffer(6)]],device float4 &state[[buffer(7)]],
 texture2d<half> color[[texture(0)]],texture2d<half> gear[[texture(2)]],texture2d<float> range[[texture(1)]],uint i[[thread_index_in_threadgroup]],uint lane[[thread_index_in_simdgroup]],uint group[[simdgroup_index_in_threadgroup]]){
 threadgroup float2 tmp[4];
 float2 terms=0.f;
 for(uint k=i;k<4096;k+=128u){
  float2 uv=(float2(k%64,k/64)+.5f)*(1./64.f);
  float3 rgb=float3(color.sample(sensorLinear,uv,level(0)).rgb);
  float4 foreground=float4(gear.sample(sensorLinear,uv,level(0)));
  rgb=rgb*(1.f-foreground.w)+foreground.rgb;
  float L=clamp(fast::log2(max(.0004f,luminance(rgb))),-6.35f,1.625f);
  float2 q=uv-.5f;
  float dist=range.sample(sensorPoint,uv,level(0)).x;
  float w=(.163f+fast::exp2(-6.81f*dot(q,q)))*(1.f-.774f*smoothstep(54.f,270.f,dist));
  terms+=float2(w*L,w);
 }
 float2 s=float2(simd_sum(terms.x),simd_sum(terms.y));
 if(lane==0)tmp[group]=s;
 threadgroup_barrier(mem_flags::mem_threadgroup);
 if(i==0){
  float2 bulk=tmp[0]+tmp[1]+tmp[2]+tmp[3];
  float level=bulk.x/bulk.y;
  float adapt=clamp(.128f-.721f*(level+2.738f),-1.836f,2.225f);
  if(enabled(f,FilmDay)){
   // Compensate for the new toe. Allow the eye to adapt to covered spaces
   // without bleaching an open exit. Stored survey exposures stay locked.
   adapt=clamp(.079f-.659f*(level+2.738f),-1.79f,1.938f);
  }
  float ev=f.optical.x+f.optical.y+(enabled(f,FixedOptics)?0.f:adapt);
  float curr=f.tick.x==0?ev:state.x;
  float k=ev<curr?3.67f:1.417f;
  float a=enabled(f,FixedOptics)?1.f:1.f-fast::exp(-k*min(f.clock.y,.19f));
  a=mix(a,1.f,smoothstep(20.f,72.f,f.geom.z));
  state=float4(mix(curr,ev,a),level,adapt,ev);
 }
}
inline float3 displayCurve(texture3d<half> lut,float3 L,float ev){
 float3 a=(fast::log2(max(.0f,L*fast::exp2(ev))+0x1p-14f)+14.f)*(95.f/22.f);
 return float3(lut.sample(lutS,(a+.5f)/96.f,level(0)).rgb);
}
kernel void sensor(constant Frame& f[[buffer(6)]],device const float4& state[[buffer(7)]],
 texture2d<half> linear [[texture(0)]],texture2d<half> gear[[texture(2)]],texture3d<half> displayLUT[[texture(10)]],
 texture2d<half,access::write> drawable[[texture(1)]],uint2 id[[thread_position_in_grid]]){
 float2 dim=float2(f.pixels.xy),uv=(float2(id)+.5f)/dim;
 float3 L=float3(linear.sample(sensorLinear,uv,level(0)).rgb);
 // Symmetric point spread over premultiplied radiance and coverage.
 // Keeping the kernel normalised also at half-covered pixels conserves energy.
 float2 p=float2(.151f)/dim;
 float4 a=(float4(gear.sample(sensorLinear,uv+p,level(0)))+
           float4(gear.sample(sensorLinear,uv-p,level(0)))+
           float4(gear.sample(sensorLinear,uv+p*float2(-1,1),level(0)))+
           float4(gear.sample(sensorLinear,uv+p*float2(1,-1),level(0))))*.25f;
 L=L*(1.f-a.w)+a.rgb;
 float ev=state.x;
 if(enabled(f,FilmDay)&&!enabled(f,FixedOptics)){
  // A smooth, scene-linear highlight roll-off for rays leaving deep shade.
  float measured=max(.0f,ev-f.optical.x-f.optical.y);
  ev-=.381f*measured*smoothstep(.27f,1.84f,luminance(L));
 }
 float3 col=displayCurve(displayLUT,L,ev);
 float rounding=(interleave(id)-.5f)*(1./255.f);
 drawable.write(half4(half3(saturate(col+rounding)),1.h),id);
}
