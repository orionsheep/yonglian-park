// Statistics only. Three log-channel histograms. All spatial information is discarded.
kernel void meterData(texture2d<half> pixels[[texture(0)]],device atomic_uint* bins[[buffer(0)]],uint2 id[[thread_position_in_grid]]){
 float3 L=float3(pixels.read(id).rgb);
 uint3 rgb=uint3(saturate((fast::log2(max(1.e-6f,L))+14.f)/22.f)*4095.f+.5f);
 atomic_fetch_add_explicit(&bins[rgb.x],1u,memory_order_relaxed);
 atomic_fetch_add_explicit(&bins[rgb.y+4096u],1u,memory_order_relaxed);
 atomic_fetch_add_explicit(&bins[rgb.z+8192u],1u,memory_order_relaxed);
}
