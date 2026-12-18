inline float3 fresnel5(float3 r0,float u){return mix(r0,float3(1),p5(1.-saturate(u)));}
inline float3 specColor(Surface s){return mix(float3(s.spec),s.base,s.metal);}
inline float visibilityGGX(float nl,float nv,float alpha2){
 float x=nl*fast::sqrt(alpha2+(1.-alpha2)*nv*nv);
 float y=nv*fast::sqrt(alpha2+(1.-alpha2)*nl*nl);
 return .5f/max(.00001f,x+y);
}
inline float Dvis(float alpha2,float nh,float nl,float nv){
 float den=nh*nh*(alpha2-1.f)+1.f;
 float D=(INV_PI*alpha2)/(den*den);
 return D*visibilityGGX(nl,nv,alpha2);
}
inline float3 beamBRDF(thread const Surface& s,float3 v,float3 l){
 float NoL=dot(l,s.n),nv=clamp(dot(v,s.n),.004f,1.f);
 float nl=saturate(NoL);
 bool plant=(s.flags&Vegetated)!=0;
 float transmission=plant?s.transmission:0.;
 if(!plant&&nl<=0.f)return 0.f;
 float3 h=safeUnit(v+l,s.n);
 float nh=saturate(dot(s.n,h));
 float lh=saturate(dot(l,h));
 float3 f0=specColor(s);
 float3 F=fresnel5(f0,lh);
 float alpha2=sqr(sqr(s.rough))+.0000105f; // finite solar disc
 float3 spec=F*Dvis(alpha2,nh,nl,nv)*nl;
 float brdfLight=p5(1.-nl),brdfView=p5(1.-nv);
 // Energy-normalised rough diffuse response with retro-reflection.
 float f90=.519f+1.745f*lh*lh*s.rough;
 float diffuse=(1.+(f90-1.)*brdfLight)*(1.+(f90-1.)*brdfView)*(1.f-.107f*s.rough);
 float3 reflected=s.base*(INV_PI*diffuse*nl)*(1.-F)*(1.-s.metal);
 if(s.flags&Facing)reflected*=1.-s.transmission;
 if(plant){
  float back=saturate(-NoL);
  float scatter=(back*.82f+.12f)*(.819f+.914f*p5(saturate(dot(-v,l))));
  // More light is transmitted through the green leaf lamina than the blue-absorbing cuticle.
  float3 glow=s.base*(INV_PI*scatter)*float3(1.0,1.09,.838);
  return mix(reflected+spec,glow,transmission);
 }
 if(s.coat>.001){
  float Fc=(.04f+.96f*p5(1.-lh))*s.coat;
  float d=Dvis((s.flags&Facing)?.00036f:.00501f,nh,nl,nv);
  spec=(1.-Fc)*spec+Fc*d*nl;reflected*=1.-Fc;
 }
 float bias=smoothstep(-.12f,.032f,dot(s.g,l));
 return (reflected+spec)*bias;
}
inline float3 ambientDFG(float rough,float nv,float3 F0){
 // Integrated GGX fit, single scattering.
 float4 t=float4(1.,.0425,1.04,-.04)+float4(-1.,-.0275,-.572,.022)*rough;
 float k=min(t.x*t.x,fast::exp2(-9.28f*nv))*t.x+t.y;
 float2 ab=float2(-1.04f,1.04f)*k+t.zw;
 return saturate(F0*ab.x+ab.y*min(1.f,50.f*F0.g));
}
inline float3 indirectDF(thread const Surface& s,float3 E,float ao,float3 integratedSpec){
 float pass=s.flags&Facing?s.transmission:0.;
 return max(.0f,s.base*(1.-integratedSpec)*E*((1.-pass)*(1.-s.metal)*s.ao*ao));
}
inline float3 domeSpecular(Cache cache,float3 dir,float3 E,float rough,float open){
 float3 sky=skyForRays(cache.day,dir);
 float mixDiffuse=saturate(rough*(1.26f-.25f*rough));
 float3 visible=sky*mix(saturate(open),1.f,.27f);
 return mix(visible,E,mixDiffuse);
}
inline float3 clampLuminance(float3 L,float ceiling){return L*(ceiling/max(ceiling,luminance(L)));}
inline float3 sunlight(thread const Surface& s,float3 v,float vis){
 if(vis<=0)return float3(0);
 float3 base=Beam*beamBRDF(s,v,Solar)*vis;
 return clampLuminance(base,32.f);
}
