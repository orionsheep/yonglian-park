// Optical depth and illumination of two world-space atmospheric layers.
// Condensate is sampled in horizontal metres at each ray crossing. Not a
// lat/long environment or raster backdrop. Supports independent mirror origins.
constexpr sampler skyTile(coord::normalized,address::repeat,filter::linear,mip_filter::linear);
inline float cloudLOD(float w,float mu,float cone){
 return clamp(fast::log2(max(1.f,max(cone,.0017f)*w/max(.065f,mu))),.0f,10.f);
}
inline float3 dayColumns(texture2d<half> weather,float3 q,float3 p,float3 d,
                       float3 sun,float t,float cone){
 float mu=d.z;
 // Re-balance a calibrated clear-sky response at low elevations for a clearer
 // humid day. Maintain the strong forward lobe of the measured dome.
 float phase=clamp(dot(d,sun),-1.f,1.f);
 float haze=1.-smoothstep(.025f,.30f,mu);
 float3 chroma=mix(float3(1.075f,.991f,.944f),float3(.836f,.969f,1.007f),haze);
 q*=mix(chroma,float3(1),smoothstep(.87f,1.f,phase));
 if(mu<.018f)return q;
 float h=max(mu,.019f);
 float thin=(4930.f-p.z)/h;
 float low=(1640.f-p.z)/h;
 float fwd=fast::powr(saturate(.5f+.5f*phase),6.f);
 float light=1.f+.27f*fwd+.17f*smoothstep(.57f,.96f,phase);
 float2 x=(p.xy+d.xy*thin-float2(3.28f,.74f)*t)/21324.f;
 float4 ice=float4(weather.sample(skyTile,x,level(cloudLOD(thin*.096f,h,cone))));
 float highThrough=fast::exp(-1.58f/max(.01f,thin*.000245f)); // near overhead factor
 float optical=ice.z*ice.z*.52f/min(1.f,.42f+mu);
 float trans=1.-fast::exp(-optical);
 float3 veil=float3(1.37f,1.44f,1.62f)*light*(.83f+.26f*ice.w);
 float3 upper=mix(q,veil,trans*smoothstep(.027f,.32f,mu)*(.89f+.11f*highThrough));
 // A slanted path cuts a wider area than an overhead ray. Sample the front
 // and rear of the layer and one central column, with a footprint-based mip.
 x=(p.xy+d.xy*low-float2(1.06f,.34f)*t)/9216.f;
 float m=cloudLOD(low*.22222f,h,cone);
 float2 uv=d.xy*(11.f/(9216.f*max(.106f,h)));
 float2 a=float2(weather.sample(skyTile,x,level(m)).xy);
 float2 b=float2(weather.sample(skyTile,x-uv,level(m+.35f)).xy);
 float2 c=float2(weather.sample(skyTile,x+uv,level(m+.35f)).xy);
 float2 column=(.56f*a*a+.22f*(b*b+c*c))*4.f;
 float direct=clamp(column.y/max(.001f,column.x),0.f,1.f);
 float3 scatt=float3(.413f,.48f,.649f)+float3(1.35f,1.27f,1.15f)*(direct*.87f+.13f)*light;
 float coverage=1.f-fast::exp(-column.x/(.32f+.87f*h));
 // Low sun paths and near-horizontal view paths contain more foreground aerosol.
 float depth=fast::exp(-.163f/h)*smoothstep(.050f,.257f,mu);
 return mix(upper,scatt,coverage*depth*.71f);
}
