constant float3 Solar=float3(.054f,-.864f,.50f)*1.000294130f;
constant float3 Beam=float3(10.47,9.82086,9.11937);
constant float3 SkyIrradiance=float3(.265221,.382403,.729982);
constant float3 DayWeight=float3(.814741,.729447,.806449);
constant float INV_PI=.31830988618379067f;
constant float PI2=6.283185307179586f;
constexpr sampler lutS(coord::normalized,address::clamp_to_edge,filter::linear);
inline float3 skyRadiance(texture2d<half> day,float3 d) {
 float mu=clamp(dot(d,Solar)*.5+.5,0.f,1.f);
 float2 uv=(float2(mu,powr(saturate(d.z),.60790274f))*float2(511,255)+.5f)/float2(512,256);
 return float3(day.sample(lutS,uv,level(0)).rgb);
}
inline float phaseH(float mu,float g) {
 float t=max(.0001f,1.f+g*g-2.f*g*mu);
 return (.25f*INV_PI)*(1.f-g*g)*rsqrt(t)/t;
}
inline float3 skyForRays(texture2d<half> day,float3 d){
 return d.z>=0?skyRadiance(day,d)*DayWeight:float3(.128,.111,.091);
}
inline float3 pathHaze(float3 v,float3 direction,float meters){
 // Approximately homogeneous near-ground layer, including the sky, sunlight, and horizon terms.
 float mu=clamp(dot(direction,Solar),-1.f,1.f);
 float3 air=Beam*(.719f*phaseH(mu,.641f)+.057f*phaseH(mu,.01f))*float3(.79,.867,.995)+float3(.246,.323,.402);
 float3 t=fast::exp(float3(-.0002965,-.0003056,-.000326)*meters);
 return v*t+(1.-t)*air;
}
inline uint hash32(uint x){
 x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;return x;
}
inline float unitRandom(uint value){return float(value>>8u)*0x1p-24f;}
inline float rnd(thread uint& state){
 state=state*747796405u+2891336453u;
 uint u=((state>>((state>>28u)+4u))^state)*277803737u;
 return unitRandom((u>>22u)^u);
}
inline float2 diskSample(float u,float a){
 return float2(cos(a),sin(a))*sqrt(u);
}
inline float3 localNormal(float3 n,float x,float y,float z){
 float a=copysign(1.f,n.z);
 float b=-1.f/(a+n.z);
 float c=n.x*n.y*b;
 return n*z+float3(1.f+a*n.x*n.x*b,a*c,-a*n.x)*x+float3(c,a+n.y*n.y*b,-n.y)*y;
}
inline float3 cosineSample(float3 n,float u,float a) {
 float2 xy=diskSample(u,a);return localNormal(n,xy.x,xy.y,sqrt(saturate(1.f-u)));
}
inline float3 sunPoint(float2 r) {
 return localNormal(Solar,r.x*.005586f,r.y*.005586f,1.-.0000156f*dot(r,r));
}
