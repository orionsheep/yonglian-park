// Material transfer from the metric Blender geometry. No screen textures, albedo projection, or frame-dependent masks.
using ScanBank = array<texture2d_array<half>,6>;
constexpr sampler tile(coord::normalized,address::repeat,filter::linear,mip_filter::linear,max_anisotropy(4));
constexpr sampler noiseTile(coord::normalized,address::repeat,filter::linear);
inline float4 field(texture3d<half> t,float3 p){return float4(t.sample(noiseTile,p*(1.f/128.f),level(0)));}
inline float3 shapeNoise(texture3d<half> t,float3 p){return (field(t,p).xyz-.5f)*2.68f;}
struct Differential {
 float3 dvx,dvy;
};
struct Surface {
 float3 p;    // true ray intersection
 float3 g,n;  // oriented geometric, shading normals
 float3 tint;
 float3 base;
 float rough,ao,metal,spec,coat,transmission;
 float height;
 uint flags,zone;
};
struct Sampled {
 float3 rgb; float ao;
 float2 xy; float rough; float height;
};
inline Sampled loadPair(ScanBank bank,Material m,float2 uv,float2 dx,float2 dy){
 uint tier=m.tag.y-1u,slot=m.tag.z;
 half4 c=bank[tier].sample(tile,uv,slot,gradient2d(dx,dy));
 half4 a=bank[tier+3].sample(tile,uv,slot,gradient2d(dx,dy));
 return {float3(c.rgb),float(c.a),float2(a.xy)*2.f-1.f,float(a.b),float(a.a)};
}
inline float reliefAt(ScanBank bank,Material m,float2 uv,float2 dx,float2 dy){
 return float(bank[m.tag.y+2].sample(tile,uv,m.tag.z,gradient2d(dx,dy)).w);
}
// March a short bounded height field only when its excursion is resolved in the pixel footprint.
inline float2 microSurface(ScanBank bank,Material m,float2 uv,float2 dx,float2 dy,float2 slope,float a){
 int steps=clamp(int(a*.27)+5,6,13);
 float3 delta=float3(slope,-1.f)/float(steps);
 float3 p=float3(uv-.514f*slope,1.);
 float before=.0f;
 for(int j=0;j<=steps;j++){
  float h=reliefAt(bank,m,p.xy,dx,dy);
  float s=p.z-h;
  if(s<0.f){
   p-=delta*clamp(-s/max(1.e-4f,before-s),0.f,1.f);break;
  }
  before=s;p+=delta;
 }
 return p.xy;
}
inline Surface geometryAt(device const Item& it,Vert a,Vert b,Vert c,Material m,float3 pos,float3 v,float3 w,
 thread float3& e,thread float3& h,thread float3& rawNormal){
 Surface s;
 e=offsetVector(it,positionOf(b)-positionOf(a));h=offsetVector(it,positionOf(c)-positionOf(a));
 rawNormal=safeUnit(cross(e,h),float3(0,0,1));
 bool flip=dot(v,rawNormal)<0;
 s.p=pos;s.g=flip?-rawNormal:rawNormal;
 float3 k=unormOct(a.normal)*w.x+unormOct(b.normal)*w.y+unormOct(c.normal)*w.z;
 float3 n=worldNorm(it,k);
 if(dot(n,s.g)<0.f)n=-n;
 // Grazing, smooth triangles need a normal in the visible hemisphere.
 float dp=dot(n,v);
 s.n=dp>.004f?n:safeUnit(n+v*(.008f-dp),s.g);
 s.flags=m.tag.x;s.zone=it.meta.z;s.ao=1.f;
 s.tint=color10(a.albedo)*w.x+color10(b.albedo)*w.y+color10(c.albedo)*w.z;
 s.base=m.base.xyz;
 s.metal=m.physical.x;s.spec=m.physical.y*sqr((m.physical.z-1)/(1+m.physical.z))*2.;
 s.coat=m.physical.w;s.rough=m.base.a;s.transmission=m.optical.y;s.height=.5;
 if(s.flags&Vegetated)s.tint*=it.tint.xyz;
 if((s.flags&255u)==Wood&&s.zone==13u)s.tint*=mix(float3(1),it.tint.xyz,.086);
 return s;
}
inline Differential primaryDifferential(constant Frame& f,float3 d,float3 n,float dist){
 float2 t=dist*dot(f.lens.front.xyz,d)/(f.lens.intrinsics.xy*float2(f.pixels.xy));
 float3 a=f.lens.right.xyz*t.x,b=f.lens.down.xyz*t.y;
 float3 corr=d/min(-.018f,dot(n,d));
 return {a-corr*dot(a,n),b-corr*dot(b,n)};
}
inline float3 elevateNormal(float3 n,float3 v,float3 base){
 return safeUnit(n+v*max(.0f,.012f-dot(v,n)),base);
}
inline float2 axisRandom(int2 p){
 uint v=hash32(as_type<uint>(p.x)*0x8bd79557u^as_type<uint>(p.y)*0x5cc4a419u);
 return float2(uint2(v,v>>16)&65535u)/65536.f;
}
// Three shifted, metrically identical tiles on a triangular lattice. Contrast
// preservation avoids conspicuous blur along the edges. Keep paving unwarped.
inline Sampled irregular(ScanBank bank,Material m,float2 uv,float2 dx,float2 dy){
 float2 q=float2(uv.x-.5773503*uv.y,1.1547005*uv.y)*.612f;
 int2 cell=int2(floor(q));float2 st=fract(q);
 bool other=(st.x+st.y>1);
 float3 w=other?float3(st.x+st.y-1,1-st.y,1-st.x):float3(1-st.x-st.y,st);
 w*=w;w/=max(.001f,dot(w,float3(1)));
 Sampled p=loadPair(bank,m,uv+axisRandom(cell+int2(other)),dx,dy);
 Sampled a=loadPair(bank,m,uv+axisRandom(cell+int2(1,0)),dx,dy);
 Sampled b=loadPair(bank,m,uv+axisRandom(cell+int2(0,1)),dx,dy);
 float3 rgb=p.rgb*w.x+a.rgb*w.y+b.rgb*w.z;
 float contrast=mix(1.f,fast::rsqrt(dot(w,w)),.68);
 float3 avg=1.f/m.reference.xyz;
 p.rgb=max(.0f,avg+contrast*(rgb-avg));
 p.ao=dot(w,float3(p.ao,a.ao,b.ao));
 p.rough=dot(w,float3(p.rough,a.rough,b.rough));
 p.height=dot(w,float3(p.height,a.height,b.height));
 p.xy=(p.xy*w.x+a.xy*w.y+b.xy*w.z)*contrast;
 return p;
}

inline void opticalDetail(thread Surface& s,Material m,ScanBank bank,texture3d<half> volume,
 Vert a,Vert b,Vert c,float3 e,float3 h,float3 face,float3 w,float3 v,
 Differential derivatives,float width,uint quality) {
 uint tag=s.flags,kind=tag&255u;
 bool plant=bool(tag&Vegetated),ground=kind==Ground||kind==Earth;
 float3 P=s.p;
 float3 local=0;
 if(!plant){
  float3 p=ground?P*float3(.492,.492,1.4):P*float3(1.218,1.014,.719);
  local=shapeNoise(volume,p)*.74f+shapeNoise(volume,p*4.75f)*.26f;
 }
 if(m.tag.y!=0){
  float2 q0=UVof(a),t1=UVof(b)-q0,t2=UVof(c)-q0;
  float2 uv=(q0+t1*w.y+t2*w.z)*m.tiling.xy;
  t1*=m.tiling.xy;t2*=m.tiling.xy;
  float det=t1.x*t2.y-t2.x*t1.y;
  float3 b1=cross(h,face),b2=cross(face,e);
  float area=dot(e,b1);
  float inv=1./max(area,1.e-16f);
  float3 dU=(b1*t1.x+b2*t2.x)*inv;
  float3 dV=(b1*t1.y+b2*t2.y)*inv;
  float2 dx=clamp(float2(dot(derivatives.dvx,dU),dot(derivatives.dvx,dV)),-8.f,8.f);
  float2 dy=clamp(float2(dot(derivatives.dvy,dU),dot(derivatives.dvy,dV)),-8.f,8.f);
  float disp=m.optical.x;
  float energy=disp/(width+.00005f);
  bool wild=ground&&!(tag&Street);
  if(wild)uv+=local.xy*.084f;
  if(energy>.78f&&quality>=Fine&&disp>.00015f&&dot(v,s.g)>.068f){
   float2 slope=-float2(dot(v,dU),dot(v,dV))*disp/max(.219f,dot(v,s.g));
   uv=mix(uv,microSurface(bank,m,uv,dx,dy,clamp(slope,-.07f,.07f),energy),smoothstep(.78f,2.2f,energy));
  }

  float areaPx=max(dot(dx,dx),dot(dy,dy));
  Sampled data;
  if(wild&&areaPx<.0841&&quality>=Standard){
   data=irregular(bank,m,uv,dx,dy);
  }else data=loadPair(bank,m,uv,dx,dy);
  s.height=data.height;
  float strength=m.tiling.w;
  s.base*=mix(float3(1),min(5.41f,data.rgb*m.reference.xyz),strength);
  s.rough+=clamp((data.rough-m.reference.w)*min(.74f,strength*.925f),-.38f,.44f);
  if(!plant&&m.tag.w==0)s.ao*=mix(1.f,min(1.f,data.ao/max(.15f,m.optical.w)),.32f*strength+.105f);
  if(abs(det)>1.e-13f&&area>1.e-13f){
   float3 T=(e*t2.y-h*t1.y)*copysign(1.f,det);
   T=safeUnit(T-s.n*dot(T,s.n),localNormal(s.n,1,0,0));
   float3 B=cross(s.n,T)*copysign(1.f,det*dot(s.n,face));
   float2 xy=data.xy;
   float3 t=s.n*fast::sqrt(max(.015f,1.f-dot(xy,xy)))+T*xy.x+B*xy.y;
   s.n=elevateNormal(mix(s.n,t,m.tiling.z),v,s.g);
  }
 }
 if(ground) {
  float3 broad=shapeNoise(volume,P*float3(.087,.087,.296));
  // Low spatial frequencies of the field already include the reconstructed diffuse variations.
  // Preserve only the residual short wavelengths and avoid double-counting broad soil changes.
  bool cut=bool(tag&Meadow)&&bool(tag&Orchard);
  s.base*=clamp(1.f+(cut?.044f:.163f)*broad.x+(cut?.053f:.102f)*local.x,.665f,1.36f);
  if(tag&Meadow){
   float3 crop=float3(.085,-.005,-.088)*(.52f*broad.y+.591f*local.z);
   s.base*=(1.+crop*(cut?.473f:1.f));
   // Worn strips and soil are geometric patches. Adjust their surface scattering separately.
   s.rough+=.057*local.y-.038*local.z;
   float debris=clamp(local.z*.81f+broad.z*.82f-.295f,0.f,.93f);
   s.base*=mix(float3(1),float3(1.091,.949,.808),debris*(cut?.38f:.81f));
  }else{
   s.base*=1.f+.041f*local.z;
   s.rough+=.046*local.y;
  }
 }else if(!plant){
  bool organic=tag&Organic;
  float a=organic?.192f:.083f;
  s.base*=clamp(1.f+a*local.y+.045f*local.x,.58f,1.334f);
  s.rough+=.048*local.z;
  if(kind==Wood||kind==Masonry||kind==Coated||kind==SolidMetal){
   float dirt=saturate((s.g.z-.14)*1.2)*saturate(.61f+.62f*local.z)*.123f;
   s.base=mix(s.base,m.base.xyz*.829f+float3(.031,.028,.022),dirt);
   s.rough+=dirt*.123f;
  }
  if(tag&Bank){
   float3 stain=shapeNoise(volume,P*float3(5.93,5.93,.908));
   float3 spot=shapeNoise(volume,P*float3(26.1,23.2,7.0));
   float level=.456+.157*local.x+.199*stain.y+.092*spot.z;
   float wet=1.f-smoothstep(-.157f,.293f,P.z-level);
   float algae=wet*saturate(.354+.421*stain.x+.28*spot.y-.31*s.height);
   s.base*=mix(float3(1),float3(.455,.523,.394),wet);
   s.base=mix(s.base,float3(.024,.029,.009),algae);
   s.rough-=.216*wet;
   s.ao*=1.-.248f*algae;
  }
  if(width<.064f&&!(tag&City)){
   float3 spot=shapeNoise(volume,P*float3(25.1,28.6,33.61));
   float amount=(organic?.033f:kind==Glass?.00261f:.009f)*saturate(1.-width*15.625);
   s.n=elevateNormal(s.n+amount*spot,v,s.g);
   s.rough+=.035f*spot.x;
  }
  if(kind==Glass){
   s.rough+=.038*local.y;
   s.n=elevateNormal(s.n+float3(local.xy,local.z*.38)*.0027f,v,s.g);
  }
 }
 if(tag&Sward){
  // In a distant pixel the very thin bent blade approximates a group of upward-facing neighbours.
  // Integrate orientation, translucency and roughness, retaining the full leaf response up close.
  float ensemble=smoothstep(.006f,.061f,width)*smoothstep(-.24f,.18f,v.z);
  s.n=normalize(mix(s.n,float3(0,0,1),.851f*ensemble));
  s.transmission*=1.f-.78f*ensemble;
  s.rough=mix(s.rough,.913f,ensemble);
  s.spec*=1.-.47f*ensemble;
 }
 s.base=clamp(s.base*s.tint,.00074f,.97f);
 s.rough=clamp(s.rough,.075f,1.f);
}
// The winter composition shares geometry, UVs, and roughness maps with survey.
// Vary pigment by clump, leaf age and wetness. The low bands follow the plant
// pivot instead of its wind-displaced leaf tips. No frame-dependent randomness.
inline void growingSurface(thread Surface& s,device const Item& it,texture3d<half> noise,float width){
 uint kind=s.flags&255u;
 bool foliage=(s.flags&Vegetated)!=0;
 bool lawn=(s.flags&Meadow)!=0;
 if(foliage||lawn||(s.flags&Sward)){
  float3 P=s.p;
  float3 big=shapeNoise(noise,float3(P.xy*.078f,P.z*.138f));
  float3 mid=shapeNoise(noise,P*float3(.411f,.411f,.51f));
  float3 variation=big*.65f+mid*.35f;
  float green=smoothstep(-.23f,.147f,(s.base.g-s.base.r)/max(.012f,s.base.g));
  float living=smoothstep(.02f,.341f,(s.base.g-s.base.b)/max(.025f,s.base.g));
  float mixed=living*(.252f+.748f*green);
  float leaf=smoothstep(.017f,.091f,width);
  if(foliage&&kind==Leaf){
   // A translucent leaf bundle has a diffuse lower side and a waxier upper side.
   float up=dot(s.g,float3(0,0,1));
   float axis=saturate(.57f+.43f*up);
   s.rough+=.061f*(1.f-axis)+.022f*variation.z+.058f*leaf;
   s.transmission*=1.f+.27f*(1.f-axis);
   float veteran=saturate(.5f+variation.z*.77f);
   float3 pigment=mix(float3(.841f,1.194f,1.017f),float3(1.169f,1.094f,.819f),veteran);
   float exposure=saturate((P.z-it.r2.w)/max(it.tint.w,.15f));
   float young=(exposure-.47f)*.182f+.165f*variation.x;
   s.base*=mix(float3(1.01f,1.025f,1.008f),pigment,mixed)*clamp(1.f+young,.88f,1.18f);
   // Unresolved oblique leaves contribute an orientation distribution, not
   // one flickering ideal facet across the distant pixel.
   s.spec*=mix(1.f,.71f,leaf);
  }else if(lawn||s.flags&Sward){
   float greenFlush=saturate(.54f+variation.x*.68f+mid.z*.216f);
   float moist=greenFlush;
   float3 tuft=shapeNoise(noise,P*2.13f);
   float dry=smoothstep(-.61f,.79f,.17f-.62f*variation.x+.48f*mid.y+.32f*tuft.z);
   float patch=clamp(1.f+.21f*big.x+.119f*mid.z+.084f*tuft.x,.63f,1.29f);
   if(lawn&&(s.flags&(Orchard|City))==0u){
    // Pale sparse turf relative to darker beds. Season and moisture vary over soil.
    float sparse=smoothstep(.092f,.23f,s.base.g)*smoothstep(.0f,.053f,s.base.g-s.base.b);
    s.base*=mix(float3(1),mix(float3(.86f,.68f,.535f),float3(1.07f,.614f,.421f),dry),sparse);
   }
   s.base*=patch;
   float3 tint=mix(float3(1.155f,.903f,.761f),float3(.901f,1.065f,.926f),moist);
   s.base*=mix(float3(1),tint,.88f*living);
   if(s.flags&Sward){
    s.spec*=1.f-.27f*leaf;
    float k=smoothstep(.103f,.22f,luminance(s.base));
    s.base*=1.f-.237f*k*leaf;
   }
  }
 }else if(kind==Masonry||kind==Coated||kind==Wood||kind==SolidMetal||kind==Painted){
  bool exposed=(s.flags&City)==0;
  float3 p=s.p;
  if(exposed&&width<.163f){
   float fade=1.-smoothstep(.058f,.163f,width);
   float3 dusty=shapeNoise(noise,p*float3(1.46,1.46,.287));
   float3 fine=shapeNoise(noise,p*float3(8.16,8.16,1.09));
   float vertical=1.f-abs(s.g.z);
   float streak=vertical*smoothstep(.39f,1.08f,dusty.x*.795f+fine.y*.59f);
   float grit=saturate(.52f+.67f*dusty.y+.38f*fine.y)*saturate(.7f*s.g.z+.26f);
   float bare=.03f+(kind==Coated?.11f:.057f);
   float3 deposit=mix(s.base,float3(.167f,.141f,.095f),grit*bare);
   s.base=mix(s.base,deposit*(1.-.135f*streak),fade);
   s.rough+=fade*(.119f*streak+.059f*grit+.021f*fine.z);
  }
  if(kind==Painted&&luminance(s.base)>.52f)s.rough+=.051f;
 }else if(kind==Glass){
  // Reduce harsh single-texel glints when mullions are unresolved.
  s.rough=fast::sqrt(s.rough*s.rough+.018f*smoothstep(.016f,.23f,width));
 }
 s.base=clamp(s.base,.00074f,.97f);
 s.rough=clamp(s.rough,.078f,1.f);
}
inline Surface hitSurface(device const Item* items,device const Vert* vb,device const Face* ib,device const Material* ml,HitPack hit,
 float3 pos,float3 v,ScanBank scans,texture3d<half> noise,constant Frame& f){
 device const Item& it=items[hit.object];
 uint3 ix=faceIndices(it,ib,hit.primitive);
 Vert a=vb[ix.x],b=vb[ix.y],c=vb[ix.z];
 float3 w=weights(hit),e,h,gn;
 Material m=ml[a.mat];
 Surface s=geometryAt(it,a,b,c,m,pos,v,w,e,h,gn);
 if((s.flags&Reservoir)==0){
  Differential dp=primaryDifferential(f,-v,s.g,distanceOf(hit));
  opticalDetail(s,m,scans,noise,a,b,c,e,h,gn,w,v,dp,distanceOf(hit)*f.optical.z,f.tick.y);
  if(enabled(f,FilmDay))growingSurface(s,it,noise,distanceOf(hit)*f.optical.z);
 }
 return s;
}
#define SURF_PARAMS ScanBank scans [[texture(0)]], texture3d<half> volume [[texture(11)]]

