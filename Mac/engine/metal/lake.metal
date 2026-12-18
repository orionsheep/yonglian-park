using WaterTex=texture2d_array<half>;
inline float4 periodicWaves(WaterTex map,float2 xy,float width,int k){
 float scale=1.f/WaveSize[k];
 float lod=max(.0f,fast::log2(max(.00001f,width*scale*126.f)));
 return float4(map.sample(tile,xy*scale+(.5f/256.f),k,level(lod)));
}
struct Ripple {float3 n;float slope;float height;};
inline Ripple gradientAt(WaterTex map,float3 p,float footprint,float mixW,texture3d<half> t){
 float4 fieldColor=field(t,float3(p.xy*.096f,7.28));
 float shelter=saturate(.60f+.611*fieldColor.x+.17*fieldColor.z);
 float2 q=p.xy+(fieldColor.yw-.5f)*.36f;
 float4 L=periodicWaves(map,q,footprint,0),M=periodicWaves(map,p.xy,footprint,1),H=periodicWaves(map,p.xy,footprint,2);
 float gust=(.412+.729*shelter)*mixW;
 float2 slope=(L.xy+M.xy*.936+H.xy*.891)*gust;
 // Keep unresolved wave energy as anisotropic distribution width instead of removing it.
 float2 w=smoothstep(float2(.002f,.02f),float2(.021f,.18f),float2(footprint));
 float unresolved=.0105+.0111*w.x+.0235*w.y;
 return {normalize(float3(-slope,1)),unresolved*gust,(L.z+M.z+H.z)*gust};
}
inline float waterFresnel(float c){
 // Exact unpolarised Fresnel at the air / lake boundary. n = 1.333.
 float ct=fast::sqrt(.437219f+.562781f*c*c);
 float a=(c-1.333*ct)/(c+1.333*ct);
 float b=(ct-1.333*c)/(ct+1.333*c);
 return .5f*(a*a+b*b);
}


// Approximate first plus diffuse multiple scattering in a turbid water column. Bottom and underwater
// structures are discovered by refracted rays. The submerged length governs Beer extinction.
inline float3 belowSurface(Transport a,Cache cache,constant Frame& f,thread const Surface& s,
 float3 p,float3 transmitted,float sun,float3 normal,float open,float hue,float3 l){
 bool main=(s.flags&Lake)!=0;
 float3 start=p-float3(0,0,.0021f);
 float maxLen=main?min(6.1f,2.175f/max(.1f,-transmitted.z)):6.3f;
 auto bed=nearestSurface(a.scene,a.table,start,transmitted,.0026f,maxLen+.23f,Dry);
 float len=validHit(bed)?min(maxLen,bed.distance):maxLen;
 float3 L=-refract(-l,normal,.7501875f);
 float3 sigmaS=main?float3(.341,.358,.186):float3(.042,.185,.198);
 float3 sigmaT=main?float3(1.036,1.049,1.074):float3(.982,.487,.39);
 if(main&&enabled(f,FilmDay)){
  // Absorb red first in deeper reaches. Preserve warm particulate scattering
  // close to a visible bed. Water-park basins have separate optical properties.
  sigmaS*=mix(float3(1.044f,1.053f,.981f),float3(.803f,1.013f,1.248f),smoothstep(.27f,1.97f,len));
  sigmaT*=float3(1.096f,1.016f,.946f);
 }
 sigmaT*=mix(.945f,1.064f,hue);
 sigmaS*=mix(float3(.874,.933,1.088),float3(1.067,1.088,.948),hue);
 float mu=clamp(dot(L,transmitted),-1.f,1.f);
 float3 T=fast::exp(-len*sigmaT);
 float pathLight=saturate(-transmitted.z)/max(.47f,L.z);
 float3 source=Beam*max(.001f,Solar.z)*(1.f-waterFresnel(saturate(dot(normal,l))))/max(.4f,L.z);
 float phase=.816f*phaseH(mu,.211f)+.184f*phaseH(mu,.0f);
 float3 direct=source*(phase*sun)*((1.f-T*fast::exp(-len*sigmaT*pathLight))/(1.f+pathLight));
 // Scattered skylight and the higher order, approximately diffuse residual.
 float3 fill=SkyIrradiance*float3(.302,.274,.243)*open+float3(.091,.109,.063)*(.43*open+.57*sun);
 float3 scatter=(direct+fill*(1.-T))*(sigmaS/sigmaT)*.563f;
 float3 bottom=main?float3(.072,.058,.027):float3(.274,.471,.476);
 if(validHit(bed)){
  Surface bs=secondaryAttributes(a,start+transmitted*bed.distance,transmitted,bed);
  if(!(bs.flags&Reservoir))bottom=bs.base;
 }
 float3 E=Beam*(INV_PI*sun*Solar.z)*fast::exp(-sigmaT*(len*pathLight))+SkyIrradiance*open*T;
 float3 refraction=bottom*E*T*.786f;
 return scatter+refraction;
}

inline float3 lake(Transport a,Cache cache,constant Frame& f,thread const Surface& s,
 WaterTex waves,texture3d<half> t,float3 v,float footprint,float sun,uint2 px){
 bool main=(s.flags&Lake)!=0;
 float3 p=s.p;
 float4 E=irradiance(cache,f,p,float3(0,0,1),float3(0,0,.667f));
 float sheltered=main?.294f+.706f*saturate((E.w-.36f)*1.6f):.526f;
 float width=footprint*fast::rsqrt(max(.041f,v.z));
 Ripple ripple=gradientAt(waves,p,width,sheltered,t);
 if(enabled(f,FilmDay)&&main){
  float2 flow=field(t,float3(.041f*p.xy,41.f)).xy-.5f;
  float2 gradient=field(t,float3(.187f*p.xy+flow,7.95f)).xy-.5f;
  float wind=saturate(.471f+1.64f*flow.y+.327f*gradient.x);
  float strength=(.375f+wind*.834f)*(.48f+.52f*sheltered);
  ripple.n=normalize(float3(ripple.n.xy*strength+ripple.n.z*(.014f*gradient+.008f*flow),ripple.n.z));
  ripple.slope*=.44f+.46f*wind;
 }
 float3 n=ripple.n;
 p-=v*clamp(-ripple.height/max(.12f,v.z),-.046f,.046f);
 float2 xi=sequence2(px,f.tick.x,67u);
 float3 facet=visibleFacet(v,n,max(.077f,fast::sqrt(ripple.slope*.67f)),xi);
 float3 d=reflect(-v,facet);
 if(d.z<.001f)d=normalize(float3(d.xy,abs(d.z)+.001f));
 float fresnel=waterFresnel(saturate(dot(v,facet)));
 float3 l=solarSample(px,f.tick.x);
 float3 reflectance;
 float3 O=float3(p.xy,max(p.z,s.p.z)+.0027f);
 if(enabled(f,WaterRay))reflectance=reflectedRay(a,cache,f,O,d,.0028f,l,main?Dry:All);
 else reflectance=domeSpecular(cache,d,E.rgb,.12f,E.w);

 float3 T=refract(-v,n,.7501875f);
 float hue=field(t,float3(p.xy*.054,43.)).y;
 float3 source=belowSurface(a,cache,f,s,p,T,sun,n,saturate(E.g*2.36f),hue,l);
 if(enabled(f,FilmDay)&&main){
  float3 upper=broadDaylight(E.rgb,E.w);
  float3 volumeColor=upper*float3(.016f,.018f,.0084f);
  source=source*float3(.884f,.716f,.592f)*(.88f+.159f*hue)+volumeColor;
 }
 float3 exitance=mix(source,reflectance,fresnel);
 float3 H=safeUnit(v+Solar,n);
 float nh=saturate(dot(H,n));
 float glint=saturate(dot(n,Solar))*sun*waterFresnel(saturate(dot(H,v)))*
   Dvis(.000104f+ripple.slope*ripple.slope,nh,saturate(dot(n,Solar)),saturate(dot(v,n)));
 exitance+=Beam*min(1.39f,glint);
 return clampLuminance(exitance,15.);
}
