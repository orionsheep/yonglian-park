// Dynamic short-fetch wave field in three frequency bands. +Z surface height.
// Inverse FFT rows, then inverse FFT columns. Unnormalised output is in SI-derived model units.
constant float WaveSize[3]={22.827f,2.163f,.219f};
inline float2 complexProduct(float2 a,float2 b){return float2(a.x*b.x-a.y*b.y,a.x*b.y+a.y*b.x);}
inline float2 wavePhase(float t){return float2(fast::cos(t),fast::sin(t));}
inline float4 pairProduct(float4 a,float2 b){return float4(complexProduct(a.xy,b),complexProduct(a.zw,b));}
inline void transform256(threadgroup float4* a,uint i) {
 // each thread owns one butterfly
 for(uint h=1u;h<=128;h<<=1){
  uint b=i&(h-1u),j=2*(i-b)+b;
  threadgroup_barrier(mem_flags::mem_threadgroup);
  float2 w=wavePhase(float(b)*(3.14159265359f/float(h)));
  float4 x=a[j],y=pairProduct(a[j+h],w);
  a[j]=x+y;a[j+h]=x-y;
 }
 threadgroup_barrier(mem_flags::mem_threadgroup);
}
inline uint reverse8(uint x){return reverse_bits(x)>>24u;}
kernel void waveX(device const float4 *spec [[buffer(0)]],device float4 *F [[buffer(1)]],
 constant float& time [[buffer(2)]],uint2 cell[[threadgroup_position_in_grid]],uint i[[thread_index_in_threadgroup]]){
 uint layer=cell.y,y=cell.x;
 threadgroup float4 tmp[256];
 for(uint j=i;j<256u;j+=128u){
  uint a0=layer*65536u;
  uint x=reverse8(j);
  float4 k=spec[a0+y*256+x],op=spec[a0+((-y)&255u)*256+((-x)&255u)];
  float2 angle=wavePhase(-k.z*time);
  float2 H=complexProduct(k.xy,angle)+complexProduct(op.xy,angle)*float2(1,-1);
  float2 f=float2(int(x)-int(x>=128)*256,int(y)-int(y>=128)*256)*(6.28318530718f/WaveSize[layer]);
  tmp[j]=float4(complexProduct(H,float2(-f.y,f.x)),complexProduct(H,float2(1.f,k.w)));
 }
 transform256(tmp,i);
 for(uint j=i;j<256u;j+=128u)F[layer*65536u+j*256u+y]=tmp[j];
}
kernel void waveY(device const float4 *F [[buffer(0)]],texture2d_array<half,access::write> map [[texture(0)]],
 uint2 cell[[threadgroup_position_in_grid]],uint i[[thread_index_in_threadgroup]]){
 uint layer=cell.y,x=cell.x;
 threadgroup float4 tmp[256];
 for(uint j=i;j<256u;j+=128u)tmp[j]=F[layer*65536u+x*256u+reverse8(j)];
 transform256(tmp,i);
 for(uint j=i;j<256u;j+=128u)map.write(half4(tmp[j]),uint2(x,j),layer);
}
