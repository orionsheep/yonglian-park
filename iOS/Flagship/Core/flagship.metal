// 旗舰版读出：与 Mac sensor.metal 的 sensor 内核同一条显示链（同一 AgX LUT、同一曝光状态、
// 同一机构层合成与 PSF、同一抖动），唯一区别是按输出纹理的像素数采样累积胶片，
// 所以传感器低于输出分辨率时，Mac 引擎的 2× 时域累积胶片直接作为原生分辨率输出。
kernel void flagshipReadout(constant Frame& f[[buffer(6)]],device const float4& state[[buffer(7)]],
 texture2d<half> linear [[texture(0)]],texture2d<half> gear[[texture(2)]],texture3d<half> displayLUT[[texture(10)]],
 texture2d<half,access::write> drawable[[texture(1)]],uint2 id[[thread_position_in_grid]]){
 float2 out=float2(drawable.get_width(),drawable.get_height());
 float2 uv=(float2(id)+.5f)/out;
 // 胶片比输出大（传感器倍率 < 2）时按输出像素的覆盖面做 4 点箱式降采样（Mac 在 2× 胶片 → 传感器输出时
 // 用的正好是精确的 2×2 箱式平均）；胶片 ≤ 输出时单点双线性。
 float ratio=float(linear.get_width())/out.x;
 float3 L;
 if(ratio>1.05f){
  float2 o=.25f/out;
  L=(float3(linear.sample(sensorLinear,uv+float2(-o.x,-o.y),level(0)).rgb)+float3(linear.sample(sensorLinear,uv+float2(o.x,-o.y),level(0)).rgb)+
     float3(linear.sample(sensorLinear,uv+float2(-o.x,o.y),level(0)).rgb)+float3(linear.sample(sensorLinear,uv+float2(o.x,o.y),level(0)).rgb))*.25f;
 }else L=float3(linear.sample(sensorLinear,uv,level(0)).rgb);
 float2 p=float2(.151f)/float2(f.pixels.xy);
 float4 a=(float4(gear.sample(sensorLinear,uv+p,level(0)))+
           float4(gear.sample(sensorLinear,uv-p,level(0)))+
           float4(gear.sample(sensorLinear,uv+p*float2(-1,1),level(0)))+
           float4(gear.sample(sensorLinear,uv+p*float2(1,-1),level(0))))*.25f;
 L=L*(1.f-a.w)+a.rgb;
 float3 col=displayCurve(displayLUT,L,state.x);
 float rounding=(interleave(id)-.5f)*(1./255.f);
 drawable.write(half4(half3(saturate(col+rounding)),1.h),id);
}
