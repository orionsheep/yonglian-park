// Live daylight surface transport. All paths originate in the same measured world.
inline float3 clearGlass(Transport a,Cache C,constant Frame& f,thread const Surface& s,float3 v,float3 l,float bias){
 // Thin double glazing: direction is preserved after two parallel IOR transitions.
 // A 7 mm slab changes the exit position. The framing, opposite skins and the
 // backing are sampled from the same acceleration structure as the primary rays.
 float3 t=refract(-v,s.n,.65833f);
 float3 p=s.p+t*.0073f;
 float3 d=-v;
 IResult h=nearestSurface(a.scene,a.table,p,d,bias,24000.,All);
 float3 L=relay(a,C,f,h,p,d,f.tick.y>=Fine,l);
 float3 transmission=safeUnit(s.base,float3(.47,.57,.68))*1.512f;
 return L*clamp(transmission,.35f,1.0f)*.837f;
}
inline float3 opaqueRadiance(Transport a,Cache C,constant Frame& f,thread const Surface& s,
 float3 v,float2 light,uint2 px,float distance){
 float nv=saturate(dot(v,s.n));
 float4 E=ambientVolume(C,f,s);
 float3 F=ambientDFG(s.rough,nv,specColor(s));
 if(s.coat>0.f)F=mix(F,ambientDFG(.219f,nv,float3(.04f)),s.coat*.315f);
 float vis=light.x;
 // Near-field AO can only remove the incident portion not already
 // accounted for by occlusion in a directional probe.
 if(enabled(f,FilmDay))light.y=mix(1.f,light.y,.37f+.63f*saturate(E.w));
 float3 diffuse=indirectDF(s,E.rgb,light.y,F);
 float3 r=reflect(-v,s.n);
 float3 env=domeSpecular(C,r,E.rgb,s.rough,E.w);
 if(enabled(f,FilmDay)){
  float3 skySpec=broadDaylight(env,E.w);
  env=mix(env,skySpec,smoothstep(.18f,.77f,s.rough));
 }
 float3 l=solarSample(px,f.tick.x);
 bool glass=(s.flags&Facing)!=0;
 float bias=surfaceBias(s.p,distance);
 bool filmWet=enabled(f,FilmDay)&&s.coat>.31f&&s.rough<.26f&&s.g.z>.71f&&distance<55.f;
 if(enabled(f,FacadeRay)&&(glass||filmWet||(s.rough<.318f&&distance<82.f&&s.metal>.29f))){
  float2 xi=sequence2(px,f.tick.x,191u);
  float3 H=visibleFacet(v,s.n,s.rough,xi);
  float3 d=reflect(-v,H);
  if(dot(s.g,d)>.0f){
   float3 R=reflectedRay(a,C,f,s.p+bias*s.g,d,bias*1.36f,l,All);
   env=clampLuminance(R,8.67f);
  }
  if(glass&&s.transmission>.10f&&distance<437.f){
   float3 T=clearGlass(a,C,f,s,v,l,bias);
   diffuse+=T*(1.-F)*s.transmission;
  }
 }
 float3 indirect=diffuse+env*F*light.y*s.ao;
 return indirect+sunlight(s,v,vis);
}
kernel void integrate(TRACE_PARAMS,constant Frame& f[[buffer(6)]],device const HitPack* hits[[buffer(7)]],
 device const half2* shadow[[buffer(8)]],SURF_PARAMS,LIGHT_PARAMS,WaterTex waves[[texture(12)]],
 texture2d<half,access::write> out [[texture(13)]],texture2d<float,access::write> depth [[texture(14)]],
 texture2d<half> air[[texture(15)]],texture2d<float> routeMap[[texture(16)]],constant RoutePaint& rp[[buffer(9)]],uint2 id[[thread_position_in_grid]]){
 uint k=id.y*f.pixels.x+id.x;
 HitPack hit=hits[k];
 Cache C=ACCESS_LIGHTS;
 Transport a=ACCESS_TRANSPORT;
 float3 d=pixelDir(f.lens,rayUV(id,f)),L;
 float dist=distanceOf(hit);float type=0.f;
 if(hit.object==Empty){
  L=outside(C,f,f.lens.eye.xyz,d);
  dist=60000.f;
 }else{
  float3 p=f.lens.eye.xyz+dist*d;
  Surface s=hitSurface(items,vb,ib,ml,hit,p,-d,scans,volume,f);
  float2 light=float2(shadow[k]);
  if(s.flags&Reservoir){
   L=lake(a,C,f,s,waves,volume,-d,dist*f.optical.z,light.x,id);
   type=1.f;
  }else{
   // 导航路线像地面标线一样画进地表反照率：被树、行人自然遮住，受日照和树影，不会悬空
   float paint=0.f;float3 paintColor=float3(0);
   if(rp.style.z>0.f&&!(s.flags&Vegetated)&&s.g.z>.5f){
    float2 uv=(s.p.xy-rp.box.xy)*rp.box.zw;
    if(all(uv>0.f)&&all(uv<1.f)){
     constexpr sampler rs(filter::linear,address::clamp_to_edge);
     float4 t=routeMap.sample(rs,uv,level(0));
     float lat=abs(t.x),hw=rp.style.x;
     if(lat<hw+.3f&&abs(s.p.z-t.z)<1.6f){
      float w=max(.03f,dist*f.optical.z*1.2f);                 // 一个像素在地面上的宽度，用来抗锯齿
      float body=1.f-smoothstep(hw-w,hw+w,lat);
      bool walked=t.y<rp.style.y;
      float3 col=walked?float3(.30f,.33f,.38f):float3(.86f,.25f,.035f);
      if(!walked){
       float u=fract((t.y-1.2f*f.clock.x+1.15f*lat)/2.6f);                     // 「>」形箭头，尖朝前进方向
       float chev=(smoothstep(0.f,w*.5f+.05f,u*2.6f)-smoothstep(.5f,.5f+w*.5f+.05f,u*2.6f))*(1.f-smoothstep(hw*.55f-w,hw*.55f+w,lat));
       col=mix(col,float3(.92f,.88f,.80f),chev);
       float rim=smoothstep(hw-.28f-w,hw-.28f+w,lat);            // 浅色描边，像地面导引线
       col=mix(col,float3(.92f,.88f,.80f),rim*.85f);
      }
      paint=body*(walked?.75f:.96f);
      s.base=mix(s.base,col,paint);s.rough=mix(s.rough,.6f,paint);s.metal*=1.f-paint;s.coat*=1.f-paint;
      paintColor=col;
     }
    }
   }
   L=opaqueRadiance(a,C,f,s,-d,light,id,dist);
   L+=paintColor*paint*rp.style.w;                             // 一点自发光：树荫里也看得清
   type=(s.flags&Vegetated)?.5f:((s.flags&Facing)?.244f:0.);
  }
  // Reserve the integral half-float bits for the part attached to the gear train.
  type+=2.f*max(0.f,-items[hit.object].n2.w);
  float shadowLength=enabled(f,Aerial)?float(air.sample(lutS,(float2(id)+.5f)/(float2(air.get_width(),air.get_height())*5),level(0)).r):0.f;
  L=airColumn(C,f,L,d,dist,shadowLength);
 }
 L=clamp(L,float3(0),float3(87.f));
 out.write(half4(half3(L),half(type)),id);
 depth.write(float4(dist),id);
}
