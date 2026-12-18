// 永联旗舰 · 渲染内核（iPhone 与 Mac 对照工具共用同一份代码）
//
// 不在手机上另写一套「近似」的光栅器：直接跑 Mac 最高画质引擎（永联实测工坊/engine）的
// 原样着色器、原样资产——硬件光追主可见性、光追日照阴影与接触遮蔽、玻璃/金属/湖面光追反射、
// 湖水折射与散射、烘焙多次反弹辐照度体积、摩天轮机构 4× 采样覆盖、时域累积抗闪、
// 中心加权测光自动曝光、AgX 显示 LUT。Upstream/ 在导航跟随时额外保护镜头前景。
// 这里只放手机需要的宿主差异：
//   · BLAS 分批构建 + 立即压缩（峰值内存只多一批，压缩后常驻比 Mac 小）
//   · 传感器分辨率与输出分辨率分开：传感器 = 输出 ÷ 倍率，Mac 引擎自己的 2× 累积胶片
//     刚好就是输出分辨率（时域超分），读出按输出像素采样
//   · 画质档位、内存 / 温度 / GPU 计时统计
#pragma once
#include "../Upstream/src/Renderer.hpp"
#include <mach/mach.h>
#include <functional>
#if TARGET_OS_IPHONE
#include <os/proc.h>
#endif

namespace fl {
using namespace yl;

inline double footprintMB() {
 task_vm_info_data_t info; mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
 if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &n) != KERN_SUCCESS) return 0;
 return info.phys_footprint / 1048576.;
}
inline double availableMB() {
#if TARGET_OS_IPHONE
 return os_proc_available_memory() / 1048576.;
#else
 return -1;
#endif
}

// 画质档位。传感器倍率 = 输出边长 / 光追传感器边长；Fine 起 Mac 引擎用 2× 累积胶片。
enum class Tier : int { Ultra = 0, High = 1, Balanced = 2, Compatibility = 3 };
struct TierSpec { const char* name; float divisor; U quality; };
inline TierSpec spec(Tier t) {
 switch (t) {
  case Tier::Ultra: return {"Ultra", 2.f, Fine};          // 传感器 = 输出/2，2× 胶片 = 原生输出
  case Tier::High: return {"High", 2.5f, Fine};
  case Tier::Balanced: return {"Balanced", 3.f, Standard};
  case Tier::Compatibility: return {"Compatibility", 4.f, Quick};
 }
 return {"Ultra", 2.f, Fine};
}

struct Station { const char* id; const char* name; F3 eye; float az, el, vfov; };

// 视线：方位角从 +Y（北）顺时针，仰角向上为正；vfov 为竖直视场角，任意画幅都按它定焦距，
// 所以 Mac 与手机用同一画幅时两边画面逐像素对齐。
inline Lens lensFor(F3 eye, float az, float el, float vfov, float aspect) {
 const float rad = 0.017453292519943295f;
 float a = az * rad, b = el * rad;
 F3 right = {cosf(a), -sinf(a), 0};
 F3 front = {sinf(a) * cosf(b), cosf(a) * cosf(b), sinf(b)};
 F3 down = simd_cross(front, right);
 float fy = .5f / tanf(.5f * vfov * rad);
 return {four(eye, 1), four(right), four(down), four(front), {fy / aspect, fy, .5f, .5f}};
}

struct LoadReport {
 double seconds = 0, blasRawMB = 0, blasMB = 0, footprintMB = 0, availableMB = 0, allocatedMB = 0;
 size_t meshes = 0, instances = 0;
};

struct Core {
 MetalCore gpu;
 std::unique_ptr<Renderer> r;
 Kernel readout;
 LoadReport load;
 std::function<void(const char*)> progress = [](const char*) {};
 std::function<void()> foreground = [] {};   // iOS：App 在后台时阻塞（后台不允许提交 GPU 工作）
 Tier tier = Tier::Ultra;
 bool compact = true;

 explicit Core(id<MTLDevice> dev = nil) : gpu(dev) {}

 // data：Mac 运行时资产目录；shaders：Upstream/metal + flagship.metal 所在目录
 void open(const string& data, const string& shaders) {
  double t0 = now();
  progress("映射几何（与 Mac 同一份 points.yv / indices.yi）");
  r = std::make_unique<Renderer>(gpu, data);
  progress("构建硬件光追加速结构");foreground();
  if (compact) buildCompacted(r->scene); else r->scene.build();
  progress("编译 Mac 引擎着色器");
  @autoreleasepool {
   auto files = realtimeShaders(); files.push_back("flagship.metal");
   r->lib = gpu.compile(shaders, files);
   progress("载入扫描材质、烘焙环境光、AgX");
   r->light.init(r->lib);
   r->sensor.init(gpu, r->lib);
   readout = gpu.kernel(r->lib, @"flagshipReadout");
  }

  r->wind.init(r->scene, r->lib, true);
  r->aa.init(r->scene, r->lib);
  load.seconds = now() - t0;
  load.footprintMB = footprintMB(); load.availableMB = availableMB();
  load.allocatedMB = gpu.dev.currentAllocatedSize / 1048576.;
  load.meshes = r->scene.mesh.size(); load.instances = r->scene.items.size();
  fprintf(stderr, "[旗舰] 载入 %.2f s，BLAS %.0f → %.0f MiB，Metal 分配 %.0f MiB，进程占用 %.0f MiB，剩余可用 %.0f MiB\n",
          load.seconds, load.blasRawMB, load.blasMB, load.allocatedMB, load.footprintMB, load.availableMB);
 }

 // 与 SceneGPU::build 同一份几何描述，但按批构建后立即压缩、释放未压缩版本。
 void buildCompacted(SceneGPU& s) {
  require(gpu.dev.supportsRaytracing, "需要 Metal 硬件光追");
  double t0 = now();
  size_t n = s.mesh.size();
  s.bases = [NSMutableArray arrayWithCapacity:n];
  vector<MTLAccelerationStructureSizes> sizes(n);
  NSUInteger maxScratch = 0;
  @autoreleasepool {
   for (size_t i = 0; i < n; i++) {
    sizes[i] = [gpu.dev accelerationStructureSizesWithDescriptor:s.describe(s.mesh[i])];
    maxScratch = std::max(maxScratch, sizes[i].buildScratchBufferSize);
    load.blasRawMB += sizes[i].accelerationStructureSize / 1048576.;
   }
  }
  fprintf(stderr,"BLAS scratch %.0f MiB, available %.0f MiB\n",maxScratch/1048576.,availableMB());
  Buffer compactSizes = gpu.alloc(sizeof(uint32_t) * 4096);
  for (size_t i = 0; i < n;) {
   foreground();
   @autoreleasepool {
    size_t first=i,end=i;NSUInteger work=0,total=0;
    do{work=std::max(work,sizes[end].buildScratchBufferSize);total+=sizes[end].accelerationStructureSize;end++;}
    while(end<n && end-first<48 && total+sizes[end].accelerationStructureSize<80*1048576);
    Buffer scratch=gpu.alloc(work+16384,true);
    fprintf(stderr,"RT %zu..%zu memory %.0f free %.0f scratch %.0f\n",first,end,footprintMB(),availableMB(),work/1048576.);
    NSMutableArray<id<MTLAccelerationStructure>>* raw = [NSMutableArray array];
    Cmd cb = gpu.cmd();
    auto enc = [cb accelerationStructureCommandEncoder];
    size_t tris = 0, bytes = 0;
    do {
     Accel a = [gpu.dev newAccelerationStructureWithSize:sizes[i].accelerationStructureSize];
     require(a != nil, "加速结构内存不足");
     [raw addObject:a];
     // 每个 BLAS 独占一段 scratch 不必要：同一编码器内顺序构建，共用 scratch 需要屏障，
     // 所以和 Mac 一样每个构建复用 offset 0（Metal 在同一编码器内按提交顺序执行构建）。
     [enc buildAccelerationStructure:a descriptor:s.describe(s.mesh[i]) scratchBuffer:scratch scratchBufferOffset:0];
     tris += s.mesh[i].nf; bytes += sizes[i].accelerationStructureSize; ++i;
    } while (i < end);
    for (size_t k = first; k < i; k++)
     [enc writeCompactedAccelerationStructureSize:raw[k - first] toBuffer:compactSizes offset:(k - first) * 4 sizeDataType:MTLDataTypeUInt];
    [enc endEncoding];
    waitGPU(cb);scratch=nil;
    const uint32_t* cs = (const uint32_t*)compactSizes.contents;
    Cmd cc = gpu.cmd();
    auto copy = [cc accelerationStructureCommandEncoder];
    for (size_t k = first; k < i; k++) {
     Accel c = [gpu.dev newAccelerationStructureWithSize:cs[k - first]];
     require(c != nil, "压缩加速结构内存不足");
     [copy copyAndCompactAccelerationStructure:raw[k - first] toAccelerationStructure:c];
     [s.bases addObject:c];
     load.blasMB += cs[k - first] / 1048576.;
    }
    [copy endEncoding];
    waitGPU(cc);
   }
  }
  s.root = s.tlas(s.items);
  fprintf(stderr, "[旗舰] BLAS %zu 个，%.0f MiB 压缩到 %.0f MiB，用时 %.2f s\n", n, load.blasRawMB, load.blasMB, now() - t0);
 }

 // 一帧：与 Mac Renderer::draw 相同的 pass 顺序，读出按输出分辨率采样。
 void encode(Cmd b, const ViewState& v, Texture out) {
  Renderer& R = *r;
  R.prepare(v);
  if (!R.banked) {
   R.geometry(b, v);
   R.aa.raster(R.scene, b, R.frame, R.wind.rig);
   R.light.run(b, R.frame, R.surfaces);
   R.aa.resolve(R.light, b, R.frame, R.surfaces, R.wind.rig);
   R.sensor.gear = R.aa.history[R.frame.tick.x & 1u];
   R.sensor.integrate(b, R.frame, R.surfaces, R.wind.rig, R.wind.bends, R.scene.itemBuffer);
  } else R.sensor.expose(b, R.frame, R.surfaces);
  auto e = [b computeCommandEncoder]; e.label = @"旗舰读出 · AgX / sRGB";
  const Frame& f = R.frame;
  [e setBytes:&f length:sizeof f atIndex:6]; [e setBuffer:R.sensor.state offset:0 atIndex:7];
  [e setTexture:R.sensor.films[f.tick.x & 1u] atIndex:0]; [e setTexture:out atIndex:1];
  [e setTexture:R.sensor.gear atIndex:2]; [e setTexture:R.light.atlas.tex[Atlas::View] atIndex:10];
  dispatch(e, readout, int(out.width), int(out.height)); [e endEncoding];
 }
 bool still() const { return r && r->banked; }
};
}  // namespace fl
