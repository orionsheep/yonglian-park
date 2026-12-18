// 永联旗舰 · iPhone 宿主
//
// 渲染全部交给 ios/Flagship/Core（Mac 引擎原样光追管线）；这里只做：
//   · CAMetalLayer + 独立渲染线程（最多 2 帧在途），按档位定帧率（Ultra 30 / 其余 60）
//   · 自由视角：单指转向、双指平移、捏合前后；陀螺仪体感环顾；自动电影漫游（触摸即接管）
//   · 12 个固定验收机位、性能面板（真实分辨率 / 几何 / 纹理 / 光追 / 反射 / 抗锯齿 / 帧率 / GPU / 内存 / 温度）
//   · 发热降级（Serious 降一档、Critical 降到 Balanced 并 30 帧），面板明确显示
//   · 验收自动化：-FLCapture 帧数（逐机位静止累积截图）、-FLBench 秒数（逐机位动态计时）、-FLSoak 分钟（持续漫游）
#import "FlagshipViewController.h"
#import <QuartzCore/QuartzCore.h>
#import <CoreMotion/CoreMotion.h>
#include "../Core/Stations.hpp"
#include "../Upstream/src/Capture.hpp"
#include <mutex>
#include <atomic>
#include <deque>

using namespace yl;

@interface FLMetalView : UIView
@end
@implementation FLMetalView
+ (Class)layerClass { return CAMetalLayer.class; }
@end

namespace {
constexpr float kRad = 0.017453292519943295f;
struct CamState { F3 eye{0, 0, 30}; float az = 0, el = 0, vfov = 62; };

// 漫游航线（闭合 Catmull-Rom），高度留够越过树冠，绕湖、过摩天轮、牛岛与水道。
const vector<F3> kTour = {
 F3{60, -60, 42}, F3{10, -42, 26}, F3{-30, -6, 18}, F3{-62, 40, 24}, F3{-70, 92, 30}, F3{-30, 128, 34},
 F3{30, 112, 38}, F3{72, 60, 40}, F3{84, 0, 44},
};
F3 catmull(const vector<F3>& p, float t) {
 int n = int(p.size());
 float f = fmodf(t, float(n)); if (f < 0) f += n;
 int i = int(f); float u = f - i;
 F3 a = p[(i + n - 1) % n], b = p[i], c = p[(i + 1) % n], d = p[(i + 2) % n];
 return .5f * (2 * b + (-a + c) * u + (2 * a - 5 * b + 4 * c - d) * u * u + (-a + 3 * b - 3 * c + d) * u * u * u);
}

struct Sample { double t, frameMs, gpuMs, cpuMs; };
double pct(vector<double> v, double k) {
 if (v.empty()) return 0;
 std::sort(v.begin(), v.end());
 return v[std::min(v.size() - 1, size_t(k * (v.size() - 1) + .5))];
}
NSString* thermalName(NSProcessInfoThermalState s) {
 switch (s) {
  case NSProcessInfoThermalStateNominal: return @"正常";
  case NSProcessInfoThermalStateFair: return @"微热";
  case NSProcessInfoThermalStateSerious: return @"偏热";
  case NSProcessInfoThermalStateCritical: return @"过热";
 }
 return @"?";
}
}  // namespace

@implementation FlagshipViewController {
 FLMetalView* _view;
 CAMetalLayer* _layer;
 UILabel *_hud, *_status;
 UIButton *_tierBtn, *_tourBtn, *_gyroBtn, *_hudBtn, *_stationBtn;
 std::unique_ptr<fl::Core> _core;
 std::thread _thread;
 std::atomic<bool> _running, _active, _loaded;
 std::mutex _camLock;
 CamState _cam;
 int _station;
 std::atomic<int> _tier, _effective;
 std::atomic<bool> _tour, _fastTour, _gyro;
 float _tourT;
 CMMotionManager* _motion;
 double _gyroYaw0, _gyroPitch0; bool _gyroZero;
 std::atomic<double> _fps, _gpuMs, _cpuMs, _frameMs;
 std::atomic<unsigned> _sensorW, _sensorH, _outW, _outH;
 std::atomic<bool> _banked;
 // 帧预算调速：在档位的传感器倍率范围内按 GPU 真实占用（扣掉相邻命令缓冲的重叠）微调，带迟滞
 std::atomic<float> _divisor; std::atomic<double> _busyMs, _prevGpuEnd; int _over, _under; bool _hold;
 NSString* _mode;  // 自动化模式说明
 double _lastPresent;
 std::mutex _sampleLock;
 std::deque<Sample> _samples;
 CGPoint _panLast, _pan2Last; CGFloat _pinchLast;
}

- (void)viewDidLoad {
 [super viewDidLoad];
 self.view.backgroundColor = UIColor.blackColor;
 _view = [[FLMetalView alloc] initWithFrame:self.view.bounds];
 _view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
 _view.multipleTouchEnabled = YES;
 [self.view addSubview:_view];
 _layer = (CAMetalLayer*)_view.layer;
 _layer.device = MTLCreateSystemDefaultDevice();
 _layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
 _layer.framebufferOnly = NO;
 _layer.maximumDrawableCount = 3;
 _layer.contentsScale = UIScreen.mainScreen.nativeScale;
 CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
 _layer.colorspace = srgb; CGColorSpaceRelease(srgb);

 NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
 _tier = (int)[d integerForKey:@"FLTier"]; _effective = _tier.load();
 _hold = [d boolForKey:@"FLHold"];  // 测原始档位：不降级、不调速
 _divisor = fl::spec(fl::Tier(_tier.load())).divisor; _busyMs = 0; _prevGpuEnd = 0; _over = _under = 0;
 _station = 0; [self applyStation:0];
 _fps = 0; _gpuMs = 0; _cpuMs = 0; _frameMs = 0; _banked = false;
 _running = true; _loaded = false;
 _active = UIApplication.sharedApplication.applicationState != UIApplicationStateBackground;
 _tour = false; _fastTour = false; _gyro = false; _tourT = 0;

 // 导览 / 漫游 / 测试时屏幕不自动锁：锁屏后 App 进后台，iOS 不允许提交 GPU 工作
 UIApplication.sharedApplication.idleTimerDisabled = YES;
 [self buildUI];
 UIPanGestureRecognizer* one = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(onPan:)];
 one.maximumNumberOfTouches = 1; [_view addGestureRecognizer:one];
 UIPanGestureRecognizer* two = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(onPan2:)];
 two.minimumNumberOfTouches = 2; [_view addGestureRecognizer:two];
 UIPinchGestureRecognizer* pinch = [[UIPinchGestureRecognizer alloc] initWithTarget:self action:@selector(onPinch:)];
 [_view addGestureRecognizer:pinch];
 two.delegate = (id)self; pinch.delegate = (id)self;

 NSNotificationCenter* nc = NSNotificationCenter.defaultCenter;
 [nc addObserver:self selector:@selector(resign) name:UIApplicationWillResignActiveNotification object:nil];
 [nc addObserver:self selector:@selector(becomeActive) name:UIApplicationDidBecomeActiveNotification object:nil];
 [nc addObserver:self selector:@selector(thermal) name:NSProcessInfoThermalStateDidChangeNotification object:nil];
 [NSTimer scheduledTimerWithTimeInterval:.25 target:self selector:@selector(refreshHUD) userInfo:nil repeats:YES];

 __weak FlagshipViewController* weak = self;
 dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{ [weak loadAndRun]; });
}
- (BOOL)gestureRecognizer:(UIGestureRecognizer*)a shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer*)b { return YES; }
- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }

- (void)viewDidLayoutSubviews {
 [super viewDidLayoutSubviews];
 CGSize s = _view.bounds.size; CGFloat k = _layer.contentsScale;
 _layer.drawableSize = CGSizeMake(roundf(s.width * k), roundf(s.height * k));
}

#pragma mark - 界面

- (UIButton*)button:(NSString*)title action:(SEL)sel {
 UIButton* b = [UIButton buttonWithType:UIButtonTypeSystem];
 [b setTitle:title forState:UIControlStateNormal];
 b.titleLabel.font = [UIFont systemFontOfSize:14 weight:UIFontWeightSemibold];
 [b setTitleColor:UIColor.whiteColor forState:UIControlStateNormal];
 b.backgroundColor = [UIColor colorWithWhite:0 alpha:.45];
 b.layer.cornerRadius = 10;
 [b addTarget:self action:sel forControlEvents:UIControlEventTouchUpInside];
 return b;
}
- (void)buildUI {
 _hud = [UILabel new];
 _hud.numberOfLines = 0;
 _hud.font = [UIFont monospacedSystemFontOfSize:10.5 weight:UIFontWeightMedium];
 _hud.textColor = UIColor.whiteColor;
 _hud.backgroundColor = [UIColor colorWithWhite:0 alpha:.42];
 _hud.layer.cornerRadius = 8; _hud.layer.masksToBounds = YES;
 [self.view addSubview:_hud];
 _status = [UILabel new];
 _status.font = [UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
 _status.textColor = UIColor.whiteColor; _status.numberOfLines = 0;
 _status.textAlignment = NSTextAlignmentCenter;
 _status.text = @"永联旗舰 · 正在载入 Mac 同源资产…";
 [self.view addSubview:_status];
 _stationBtn = [self button:@"机位" action:@selector(nextStation)];
 _tierBtn = [self button:@"Ultra" action:@selector(nextTier)];
 _tourBtn = [self button:@"漫游" action:@selector(toggleTour)];
 _gyroBtn = [self button:@"体感" action:@selector(toggleGyro)];
 _hudBtn = [self button:@"面板" action:@selector(toggleHUD)];
 for (UIButton* b in @[_stationBtn, _tierBtn, _tourBtn, _gyroBtn, _hudBtn]) [self.view addSubview:b];
}
- (void)viewWillLayoutSubviews {
 [super viewWillLayoutSubviews];
 CGRect r = self.view.bounds; UIEdgeInsets in = self.view.safeAreaInsets;
 _hud.frame = CGRectMake(8, in.top + 6, r.size.width - 16, 196);
 _status.frame = CGRectMake(20, r.size.height * .45, r.size.width - 40, 80);
 NSArray* bs = @[_stationBtn, _tierBtn, _tourBtn, _gyroBtn, _hudBtn];
 CGFloat w = (r.size.width - 16 - 6 * (bs.count - 1)) / bs.count, y = r.size.height - in.bottom - 50;
 for (NSUInteger i = 0; i < bs.count; i++) ((UIButton*)bs[i]).frame = CGRectMake(8 + i * (w + 6), y, w, 42);
}

- (void)applyStation:(int)i {
 auto& s = fl::stations()[i];
 std::lock_guard g(_camLock);
 _cam = {s.eye, s.az, s.el, s.vfov};
 _gyroZero = true;
}
- (void)nextStation {
 _tour = false; [self updateButtons];
 _station = (_station + 1) % int(fl::stations().size());
 [self applyStation:_station];
}
- (void)nextTier { _tier = (_tier + 1) % 4; _effective = -1; [self thermal]; }
- (void)toggleTour {
 if (!_tour) { _tour = true; _fastTour = false; }
 else if (!_fastTour) _fastTour = true;
 else { _tour = false; _fastTour = false; }
 [self updateButtons];
}
- (void)toggleGyro {
 _gyro = !_gyro;
 if (_gyro) {
  if (!_motion) _motion = [CMMotionManager new];
  _motion.deviceMotionUpdateInterval = 1. / 120;
  [_motion startDeviceMotionUpdatesUsingReferenceFrame:CMAttitudeReferenceFrameXArbitraryCorrectedZVertical];
  _gyroZero = true;
 } else [_motion stopDeviceMotionUpdates];
 [self updateButtons];
}
- (void)toggleHUD { _hud.hidden = !_hud.hidden; }
- (void)updateButtons {
 [_tourBtn setTitle:!_tour ? @"漫游" : (_fastTour ? @"高速 ✓" : @"漫游 ✓") forState:UIControlStateNormal];
 [_gyroBtn setTitle:_gyro ? @"体感 ✓" : @"体感" forState:UIControlStateNormal];
 [_tierBtn setTitle:@(fl::spec(fl::Tier(_tier.load())).name) forState:UIControlStateNormal];
}

#pragma mark - 触控

- (void)takeOver { if (_tour) { _tour = false; dispatch_async(dispatch_get_main_queue(), ^{ [self updateButtons]; }); } }
- (void)onPan:(UIPanGestureRecognizer*)g {
 CGPoint p = [g translationInView:_view];
 if (g.state == UIGestureRecognizerStateBegan) { _panLast = p; [self takeOver]; }
 float dx = p.x - _panLast.x, dy = p.y - _panLast.y; _panLast = p;
 std::lock_guard l(_camLock);
 float k = _cam.vfov / _view.bounds.size.height;
 _cam.az -= dx * k; _cam.el = std::clamp(_cam.el + dy * k, -89.f, 89.f);
}
- (void)onPan2:(UIPanGestureRecognizer*)g {
 CGPoint p = [g translationInView:_view];
 if (g.state == UIGestureRecognizerStateBegan) { _pan2Last = p; [self takeOver]; }
 float dx = p.x - _pan2Last.x, dy = p.y - _pan2Last.y; _pan2Last = p;
 std::lock_guard l(_camLock);
 float speed = std::max(.02f, fabsf(_cam.eye.z) * .004f);
 float a = _cam.az * kRad;
 F3 right = {cosf(a), -sinf(a), 0}, fwd = {sinf(a), cosf(a), 0};
 _cam.eye -= right * dx * speed; _cam.eye += fwd * dy * speed;
}
- (void)onPinch:(UIPinchGestureRecognizer*)g {
 if (g.state == UIGestureRecognizerStateBegan) { _pinchLast = 1; [self takeOver]; }
 float d = g.scale - _pinchLast; _pinchLast = g.scale;
 std::lock_guard l(_camLock);
 float a = _cam.az * kRad, b = _cam.el * kRad;
 F3 front = {sinf(a) * cosf(b), cosf(a) * cosf(b), sinf(b)};
 _cam.eye += front * d * std::max(6.f, fabsf(_cam.eye.z) * .8f);
}

#pragma mark - 生命周期与温度

// 进后台前停止提交：iOS 不允许后台 GPU 工作（之前锁屏时 Mac 引擎给后台光追编码器设标签崩溃）
- (void)resign { _active = false; }
- (void)becomeActive { _active = true; }
- (void)thermal {
 auto s = NSProcessInfo.processInfo.thermalState;
 int t = _tier;
 if (!_hold && s == NSProcessInfoThermalStateSerious) t = std::max(t, 1);
 if (!_hold && s == NSProcessInfoThermalStateCritical) t = std::max(t, 2);
 if (t != _effective) _divisor = fl::spec(fl::Tier(t)).divisor;
 _effective = t;
 dispatch_async(dispatch_get_main_queue(), ^{ [self updateButtons]; });
}

#pragma mark - 渲染线程

- (NSString*)documents:(NSString*)sub {
 NSString* doc = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
 NSString* p = sub ? [doc stringByAppendingPathComponent:sub] : doc;
 [NSFileManager.defaultManager createDirectoryAtPath:p withIntermediateDirectories:YES attributes:nil error:nil];
 return p;
}
- (void)setStatus:(NSString*)s {
 dispatch_async(dispatch_get_main_queue(), ^{ self->_status.text = s; self->_status.hidden = s.length == 0; });
}

- (void)loadAndRun {
 // 后台不能建加速结构：等回到前台再开始
 while (!_active) std::this_thread::sleep_for(std::chrono::milliseconds(100));
 NSString* res = NSBundle.mainBundle.resourcePath;
 try {
  _core = std::make_unique<fl::Core>(_layer.device);
  __weak FlagshipViewController* weak = self;
  _core->progress = [weak](const char* s) {
   fprintf(stderr, "[旗舰] %s（占用 %.0f MiB，可用 %.0f MiB）\n", s, fl::footprintMB(), fl::availableMB());
   [weak setStatus:[NSString stringWithFormat:@"永联旗舰\n%s", s]];
  };
  FlagshipViewController* me = self;
  _core->foreground = [me] { while (!me->_active) std::this_thread::sleep_for(std::chrono::milliseconds(100)); };
  // 资产优先用 Documents/runtime（开发时一次性拷到手机，App 包只带代码，安装快），否则用包内 runtime
  NSString* docs = [self documents:@"runtime"];
  NSString* data = [NSFileManager.defaultManager fileExistsAtPath:[docs stringByAppendingPathComponent:@"models.json"]]
   ? docs : [res stringByAppendingPathComponent:@"runtime"];
  fprintf(stderr, "[旗舰] 资产目录 %s\n", data.UTF8String);
  _core->open(str(data), str([res stringByAppendingPathComponent:@"shaders"]));
 } catch (const std::exception& e) {
  fprintf(stderr, "[旗舰] 载入失败：%s\n", e.what());
  [self setStatus:[NSString stringWithFormat:@"载入失败\n%s", e.what()]];
  return;
 }
 _loaded = true;
 [self setStatus:@""];
 NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
 int captureFrames = (int)[d integerForKey:@"FLCapture"];
 double benchSeconds = [d doubleForKey:@"FLBench"], soakMinutes = [d doubleForKey:@"FLSoak"];
 if (captureFrames > 0) [self captureAll:captureFrames];
 if (benchSeconds > 0) [self bench:benchSeconds];
 if (soakMinutes > 0) [self soak:soakMinutes];
 [self loop:0 until:0 log:nullptr];
}

// 一帧的视图状态（相机、传感器尺寸、档位、时钟）
- (ViewState)viewFor:(CGSize)out clock:(double)clock dt:(float)dt still:(bool)still {
 auto sp = fl::spec(fl::Tier(_effective.load()));
 ViewState v;
 float div = std::max(sp.divisor, _divisor.load());
 v.width = U(std::max(64.0, 2 * round(out.width / div / 2)));
 v.height = U(std::max(64.0, 2 * round(out.height / div / 2)));
 v.quality = sp.quality; v.motion = true;
 v.clock = still ? fl::kStillClock : float(fmod(clock, 3600.0));
 v.ride = still ? fl::kStillRide : float(fmod(clock, 1024.0));
 v.delta = dt;
 CamState c; { std::lock_guard g(_camLock); c = _cam; }
 v.camera = fl::lensFor(c.eye, c.az, c.el, c.vfov, float(out.width / out.height));
 return v;
}

// 自动漫游、陀螺仪：每帧更新相机
- (void)advance:(float)dt {
 if (_tour) {
  float speed = _fastTour ? 30.f : 9.f;
  F3 a = catmull(kTour, _tourT), b = catmull(kTour, _tourT + .01f);
  float seg = std::max(.01f, simd_length(b - a) / .01f);
  _tourT += speed * dt / seg;
  F3 p = catmull(kTour, _tourT), q = catmull(kTour, _tourT + .15f);
  F3 dir = simd_normalize(q - p);
  std::lock_guard g(_camLock);
  _cam.eye = p; _cam.az = atan2f(dir.x, dir.y) / kRad; _cam.el = asinf(dir.z) / kRad - 12.f; _cam.vfov = 64;
 }
 if (_gyro && _motion.deviceMotion) {
  CMAttitude* at = _motion.deviceMotion.attitude;
  // 竖持手机：绕世界竖轴的偏航与俯仰
  CMRotationMatrix m = at.rotationMatrix;
  F3 back = {float(m.m31), float(m.m32), float(m.m33)};  // 屏幕法线（指向用户）在参考系中的方向
  float yaw = atan2f(-back.x, -back.y) / kRad, pitch = asinf(std::clamp(-back.z, -1.f, 1.f)) / kRad;
  std::lock_guard g(_camLock);
  if (_gyroZero) { _gyroYaw0 = yaw - _cam.az; _gyroPitch0 = pitch - _cam.el; _gyroZero = false; }
  _cam.az = yaw - _gyroYaw0; _cam.el = std::clamp(float(pitch - _gyroPitch0), -89.f, 89.f);
 }
}

// 帧预算调速：连续 45 帧平均占用 > 预算 90% → 传感器倍率 +1/8；连续 150 帧 < 60% → −1/8。
// 范围是档位倍率到 1.35 倍（Ultra ÷2 ~ ÷2.7）。每次改尺寸 Mac 引擎会重置时域历史，所以迟滞要大。
- (void)govern:(double)ms budget:(double)budget {
 double busy = _busyMs = _busyMs * .85 + ms * .15;
 if (_hold) return;
 float base = fl::spec(fl::Tier(_effective.load())).divisor, d = _divisor;
 if (busy > budget * .9) { _under = 0; if (++_over > 45 && d < base * 1.35f) { _divisor = d + .125f; _over = 0; } }
 else if (busy < budget * .6) { _over = 0; if (++_under > 150 && d > base) { _divisor = std::max(base, d - .125f); _under = 0; } }
 else { _over = std::max(0, _over - 1); _under = 0; }
}

// 主循环：seconds>0 时只跑这么久（基准 / 持续测试），log 收集每帧数据
- (void)loop:(double)seconds until:(double)unused log:(std::vector<Sample>*)log {
 double start = CACurrentMediaTime(), last = 0;
 dispatch_semaphore_t inflight = dispatch_semaphore_create(2);
 while (_running) {
  @autoreleasepool {
   if (!_active) { std::this_thread::sleep_for(std::chrono::milliseconds(60)); last = 0; continue; }
   double now = CACurrentMediaTime();
   if (seconds > 0 && now - start > seconds) break;
   dispatch_semaphore_wait(inflight, DISPATCH_TIME_FOREVER);
   id<CAMetalDrawable> drawable = [_layer nextDrawable];
   if (!drawable) { dispatch_semaphore_signal(inflight); continue; }
   double t0 = CACurrentMediaTime();
   float dt = last ? float(t0 - last) : 1.f / 30.f; last = t0;
   [self advance:std::min(dt, .1f)];
   CGSize out = CGSizeMake(drawable.texture.width, drawable.texture.height);
   ViewState v = [self viewFor:out clock:t0 - start dt:dt still:false];
   Cmd b = _core->gpu.cmd();
   b.label = @"永联旗舰 · 实时光追";
   _core->encode(b, v, drawable.texture);
   double cpu = (CACurrentMediaTime() - t0) * 1e3;
   _sensorW = v.width; _sensorH = v.height; _outW = U(out.width); _outH = U(out.height); _banked = _core->still();
   int eff = _effective;
   double hz = eff == 0 || NSProcessInfo.processInfo.thermalState == NSProcessInfoThermalStateCritical ? 30. : 60.;
   __block double gpu = 0;
   std::vector<Sample>* lg = log;
   FlagshipViewController* me = self;
   bool banked = _core->still();
   [b addCompletedHandler:^(id<MTLCommandBuffer> cb) {
    // 两帧在途时相邻命令缓冲的 GPU 时间段会重叠：只算本帧独占的部分
    double s0 = std::max(cb.GPUStartTime, me->_prevGpuEnd.load());
    me->_prevGpuEnd = cb.GPUEndTime;
    gpu = std::max(0., cb.GPUEndTime - s0) * 1e3;
    me->_gpuMs = me->_gpuMs * .9 + gpu * .1;
    if (!banked) [me govern:gpu budget:1000. / hz];
    dispatch_semaphore_signal(inflight);
   }];
   [drawable addPresentedHandler:^(id<MTLDrawable> dr) {
    double p = dr.presentedTime;
    if (p <= 0) return;
    double prev = me->_lastPresent; me->_lastPresent = p;
    if (prev <= 0) return;
    double ms = (p - prev) * 1e3;
    me->_frameMs = me->_frameMs * .9 + ms * .1; me->_fps = 1000. / std::max(1., me->_frameMs.load());
    if (lg) { std::lock_guard g(me->_sampleLock); lg->push_back({p - start, ms, gpu, cpu}); }
   }];
   _cpuMs = _cpuMs * .9 + cpu * .1;
   [b presentDrawable:drawable afterMinimumDuration:1. / hz];
   [b commit];
  }
 }
 // 等在途帧结束
 for (int i = 0; i < 2; i++) dispatch_semaphore_wait(inflight, DISPATCH_TIME_FOREVER);
 for (int i = 0; i < 2; i++) dispatch_semaphore_signal(inflight);
}

#pragma mark - 验收自动化

// 逐机位静止累积截图（与 Mac flagship_capture 同一时间、同一相机）
- (void)captureAll:(int)frames {
 NSString* dir = [self documents:[NSString stringWithFormat:@"captures/%s", fl::spec(fl::Tier(_effective.load())).name]];
 FILE* csv = fopen([dir stringByAppendingPathComponent:@"timing.csv"].UTF8String, "w");
 fprintf(csv, "station,frame,sensor_w,sensor_h,out_w,out_h,quality,gpu_ms,banked\n");
 CGSize out = _layer.drawableSize;
 auto d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:out.width height:out.height mipmapped:NO];
 d.usage = MTLTextureUsageShaderWrite | MTLTextureUsageShaderRead; d.storageMode = MTLStorageModePrivate;
 Texture target = [_core->gpu.dev newTextureWithDescriptor:d];
 for (int i = 0; i < int(fl::stations().size()); i++) {
  auto& st = fl::stations()[i];
  [self applyStation:i];
  [self setStatus:[NSString stringWithFormat:@"截图 %s %s", st.id, st.name]];
  vector<double> ms;
  for (int k = 0; k < frames; k++) {
   @autoreleasepool {
    ViewState v = [self viewFor:out clock:0 dt:1.f / 30 still:true];
    v.cut = k == 0;
    Cmd b = _core->gpu.cmd();
    _core->encode(b, v, target);
    bool banked = _core->still();
    Capture shot;
    string path = str(dir) + "/" + st.id + "-" + st.name + ".png";
    if (k == frames - 1) shot.encode(_core->gpu, b, target, path);
    double g = waitGPU(b);
    if (!banked) ms.push_back(g);
    fprintf(csv, "%s,%d,%u,%u,%u,%u,%u,%.3f,%d\n", st.id, k, v.width, v.height, U(out.width), U(out.height), v.quality, g, banked);
    if (k == frames - 1) shot.save();
   }
  }
  fprintf(stderr, "[旗舰] 截图 %s %s GPU 中位 %.2f ms\n", st.id, st.name, pct(ms, .5));
 }
 fclose(csv);
 [self setStatus:@""];
}

// 逐机位动态计时：镜头小幅摆动，时域累积不停算（不吃「静止停算」的便宜）
- (void)bench:(double)seconds {
 NSString* dir = [self documents:@"bench"];
 NSString* name = [NSString stringWithFormat:@"%s%@.csv", fl::spec(fl::Tier(_effective.load())).name, _hold ? @"-锁定" : @"-调速"];
 FILE* f = fopen([dir stringByAppendingPathComponent:name].UTF8String, "w");
 fprintf(f, "station,frames,avg_fps,low1_fps,p95_ms,p99_ms,gpu_avg,gpu_p95,cpu_avg,footprint_mb,available_mb,thermal,sensor,output\n");
 for (int i = 0; i < int(fl::stations().size()); i++) {
  auto& st = fl::stations()[i];
  [self applyStation:i];
  [self setStatus:[NSString stringWithFormat:@"计时 %s %s", st.id, st.name]];
  std::vector<Sample> log;
  // 摆动：用漫游关闭、陀螺关闭的手动相机，在渲染线程里按时间改方位角
  std::atomic<bool> stop{false};
  float baseAz = st.az;
  std::thread wobble([&] {
   double t0 = CACurrentMediaTime();
   while (!stop) {
    { std::lock_guard g(_camLock); _cam.az = baseAz + 4.f * sinf(float(CACurrentMediaTime() - t0) * 1.6f); }
    std::this_thread::sleep_for(std::chrono::milliseconds(4));
   }
  });
  [self loop:seconds until:0 log:&log];
  stop = true; wobble.join();
  std::lock_guard g(_sampleLock);
  vector<double> ft, gp, cp;
  for (size_t k = 3; k < log.size(); k++) { ft.push_back(log[k].frameMs); gp.push_back(log[k].gpuMs); cp.push_back(log[k].cpuMs); }
  double avg = 0, ga = 0, ca = 0;
  for (double x : ft) avg += x; for (double x : gp) ga += x; for (double x : cp) ca += x;
  size_t n = std::max<size_t>(1, ft.size());
  avg /= n; ga /= n; ca /= n;
  double low1 = 1000. / std::max(1., pct(ft, .99));
  fprintf(f, "%s %s,%zu,%.1f,%.1f,%.2f,%.2f,%.2f,%.2f,%.2f,%.0f,%.0f,%ld,%ux%u,%ux%u\n", st.id, st.name, ft.size(), 1000. / std::max(1., avg), low1,
          pct(ft, .95), pct(ft, .99), ga, pct(gp, .95), ca, fl::footprintMB(), fl::availableMB(), (long)NSProcessInfo.processInfo.thermalState,
          _sensorW.load(), _sensorH.load(), _outW.load(), _outH.load());
  fflush(f);
  fprintf(stderr, "[旗舰] 计时 %s %s：平均 %.1f FPS，1%% Low %.1f，P99 %.1f ms，GPU %.2f ms\n", st.id, st.name, 1000. / std::max(1., avg), low1, pct(ft, .99), ga);
 }
 fclose(f);
 [self setStatus:@""];
}

// 持续漫游：每秒一行
- (void)soak:(double)minutes {
 _tour = true; _fastTour = false;
 dispatch_async(dispatch_get_main_queue(), ^{ [self updateButtons]; });
 NSString* dir = [self documents:@"bench"];
 FILE* f = fopen([dir stringByAppendingPathComponent:@"soak.csv"].UTF8String, "w");
 fprintf(f, "second,frames,avg_fps,worst_ms,gpu_avg,cpu_avg,footprint_mb,available_mb,thermal,tier,sensor\n");
 double end = CACurrentMediaTime() + minutes * 60;
 int second = 0;
 while (CACurrentMediaTime() < end && _running) {
  std::vector<Sample> log;
  if (second % 60 == 30) _fastTour = !_fastTour;  // 每分钟切一次常速 / 高速
  [self loop:1.0 until:0 log:&log];
  std::lock_guard g(_sampleLock);
  double avg = 0, worst = 0, ga = 0, ca = 0;
  for (auto& s : log) { avg += s.frameMs; worst = std::max(worst, s.frameMs); ga += s.gpuMs; ca += s.cpuMs; }
  size_t n = std::max<size_t>(1, log.size());
  fprintf(f, "%d,%zu,%.1f,%.1f,%.2f,%.2f,%.0f,%.0f,%ld,%d,%ux%u\n", second++, log.size(), 1000. / std::max(1., avg / n), worst, ga / n, ca / n,
          fl::footprintMB(), fl::availableMB(), (long)NSProcessInfo.processInfo.thermalState, _effective.load(), _sensorW.load(), _sensorH.load());
  fflush(f);
 }
 fclose(f);
 _tour = false;
 dispatch_async(dispatch_get_main_queue(), ^{ [self updateButtons]; });
}

#pragma mark - 性能面板

- (void)refreshHUD {
 if (_hud.hidden) return;
 if (!_loaded) { _hud.text = [NSString stringWithFormat:@" 载入中  占用 %.0f MiB  可用 %.0f MiB", fl::footprintMB(), fl::availableMB()]; return; }
 int t = _tier, e = _effective;
 auto sp = fl::spec(fl::Tier(e));
 auto& L = _core->load;
 NSString* q = sp.quality == Maximum ? @"Maximum" : sp.quality == Fine ? @"Fine" : sp.quality == Standard ? @"Standard" : @"Quick";
 NSString* degrade = t == e ? @"" : [NSString stringWithFormat:@"  ⚠︎ 发热降级 %s→%s", fl::spec(fl::Tier(t)).name, sp.name];
 bool ss = sp.quality >= Fine && _sensorW * _sensorH <= 3000000u;
 _hud.text = [NSString stringWithFormat:
  @" 永联旗舰  档位 %s（引擎 %@）%@\n"
  @" 渲染 %u×%u → 输出 %u×%u（%@，÷%.3g%@）\n"
  @" 几何 L0 原始 %zu 网格 / %zu 实例（展开 3.32 亿三角）\n"
  @" 纹理 Mac 原样 ASTC 1K/2K/4K + 法线/粗糙/AO/高度\n"
  @" 光追 硬件 · 主可见性+日照阴影%@  BLAS %.0f MiB(压缩)\n"
  @" 反射 %@  湖面 光追反射+折射散射\n"
  @" 抗锯齿 Mac 时域累积%@ + 摩天轮 4× 覆盖  色调 AgX 自动测光\n"
  @" 帧率 %.1f FPS  帧 %.1f ms  GPU 独占 %.2f ms  CPU %.2f ms%@\n"
  @" 内存 %.0f MiB  可用 %.0f MiB  温度 %@",
  sp.name, q, degrade,
  _sensorW.load(), _sensorH.load(), _outW.load(), _outH.load(), ss ? @"2× 时域胶片" : @"线性放大",
  std::max(sp.divisor, _divisor.load()), _divisor.load() > sp.divisor + .01f ? @" 调速中" : (_hold ? @" 锁定" : @""),
  L.meshes, L.instances,
  sp.quality >= Fine ? @"+接触遮蔽+空气透视" : @"", L.blasMB,
  sp.quality >= Standard ? @"玻璃/金属 光追" : @"玻璃/金属 天空+环境",
  ss ? @"(2× 胶片)" : @"",
  _fps.load(), _frameMs.load(), _busyMs.load(), _cpuMs.load(), _banked ? @"  静止·已收敛" : @"",
  fl::footprintMB(), fl::availableMB(), thermalName(NSProcessInfo.processInfo.thermalState)];
}
@end
