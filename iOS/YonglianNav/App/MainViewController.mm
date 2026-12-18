#import "PlanImport.h"
// 主界面：Metal 三维场景 + i永联 小程序式的地图页（底部分类面板、列表、详情卡、分类/路线按钮）+ 3D 步行导航。
// 小程序地图页功能对照见 ios/README.md「与小程序的导航功能对照」。
#import "MainViewController.h"
#import <CoreMotion/CoreMotion.h>
#include "../Engine/DeviceView.hpp"
#import <MetalKit/MetalKit.h>
#import <CoreLocation/CoreLocation.h>
#import <AVFoundation/AVFoundation.h>
#import <MapKit/MapKit.h>
#import "Style.h"
#include "PaperMap.hpp"
#import "../Engine/Renderer.h"

#include "../Engine/Explore.hpp"
using namespace yl;

// ---------------- 小控件 ----------------
static UIButton* pillButton(NSString* title, NSString* symbol, UIColor* bg, UIColor* fg, CGFloat size) {
 UIButtonConfiguration* c = [UIButtonConfiguration filledButtonConfiguration];
 c.baseBackgroundColor = bg; c.baseForegroundColor = fg;
 c.cornerStyle = UIButtonConfigurationCornerStyleCapsule;
 if (title) c.attributedTitle = [[NSAttributedString alloc] initWithString:title attributes:@{NSFontAttributeName: [UIFont systemFontOfSize:size weight:UIFontWeightSemibold]}];
 if (symbol) { c.image = [UIImage systemImageNamed:symbol withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:size weight:UIImageSymbolWeightSemibold]]; c.imagePadding = 4; }
 c.contentInsets = NSDirectionalEdgeInsetsMake(6, 12, 6, 12);
 UIButton* b = [UIButton buttonWithConfiguration:c primaryAction:nil];
 b.translatesAutoresizingMaskIntoConstraints = NO;
 return b;
}
static UIView* shadowed(UIView* v) {
 v.layer.shadowColor = UIColor.blackColor.CGColor; v.layer.shadowOpacity = .18; v.layer.shadowRadius = 6; v.layer.shadowOffset = CGSizeMake(0, 2);
 return v;
}
// 左侧「分类」「路线」方块按钮（小程序同款：奶白底、橄榄绿线描图标、下方小字）
static UIButton* sideButton(NSString* title, NSString* symbol) {
 UIButtonConfiguration* c = [UIButtonConfiguration plainButtonConfiguration];
 c.image = [UIImage systemImageNamed:symbol withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:20 weight:UIImageSymbolWeightRegular]];
 c.imagePlacement = NSDirectionalRectEdgeTop; c.imagePadding = 2;
 c.attributedTitle = [[NSAttributedString alloc] initWithString:title attributes:@{NSFontAttributeName: [UIFont systemFontOfSize:10 weight:UIFontWeightMedium]}];
 c.baseForegroundColor = st::olive();
 c.background.backgroundColor = st::cream(.96); c.background.cornerRadius = 10;
 c.contentInsets = NSDirectionalEdgeInsetsMake(6, 6, 5, 6);
 UIButton* b = [UIButton buttonWithConfiguration:c primaryAction:nil];
 b.translatesAutoresizingMaskIntoConstraints = NO;
 shadowed(b);
 return b;
}
static UIImage* tabIcon(int t) {
 return [UIImage systemImageNamed:pl::tabSymbol(t) withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:17 weight:UIImageSymbolWeightMedium]];
}

// ---------------- 列表单元（缩略图、名称、标签、直线距离、到这去） ----------------
@interface EntryCell : UITableViewCell
@property(nonatomic, strong) UIImageView* thumb;
@property(nonatomic, strong) UILabel *name, *dist, *tags;
@property(nonatomic, strong) UIButton* go;
@property(nonatomic, copy) void (^onGo)(void);
@end
@implementation EntryCell
- (instancetype)initWithStyle:(UITableViewCellStyle)s reuseIdentifier:(NSString*)r {
 if (!(self = [super initWithStyle:s reuseIdentifier:r])) return nil;
 self.backgroundColor = UIColor.clearColor; self.selectionStyle = UITableViewCellSelectionStyleNone;
 _thumb = [UIImageView new]; _thumb.contentMode = UIViewContentModeScaleAspectFill; _thumb.clipsToBounds = YES; _thumb.layer.cornerRadius = 4;
 _name = [UILabel new]; _name.font = st::song(16); _name.textColor = st::umber();
 _dist = [UILabel new]; _dist.font = [UIFont systemFontOfSize:11]; _dist.textColor = st::hex(0x8a7d66);
 _tags = [UILabel new]; _tags.font = [UIFont systemFontOfSize:10 weight:UIFontWeightMedium]; _tags.textColor = st::olive();
 _go = pillButton(@"导航到这里", nil, st::olive(), UIColor.whiteColor, 13);
 UIButtonConfiguration* gc = _go.configuration; gc.cornerStyle = UIButtonConfigurationCornerStyleFixed; gc.background.cornerRadius = 5; gc.contentInsets = NSDirectionalEdgeInsetsMake(6, 12, 6, 12); _go.configuration = gc;
 [_go addTarget:self action:@selector(tapGo) forControlEvents:UIControlEventTouchUpInside];
 for (UIView* v in @[_thumb, _name, _dist, _tags, _go]) { v.translatesAutoresizingMaskIntoConstraints = NO; [self.contentView addSubview:v]; }
 [NSLayoutConstraint activateConstraints:@[
  [_thumb.leadingAnchor constraintEqualToAnchor:self.contentView.leadingAnchor constant:14], [_thumb.centerYAnchor constraintEqualToAnchor:self.contentView.centerYAnchor],
  [_thumb.widthAnchor constraintEqualToConstant:44], [_thumb.heightAnchor constraintEqualToConstant:34],
  [_name.leadingAnchor constraintEqualToAnchor:_thumb.trailingAnchor constant:10], [_name.topAnchor constraintEqualToAnchor:self.contentView.topAnchor constant:9],
  [_name.trailingAnchor constraintLessThanOrEqualToAnchor:_go.leadingAnchor constant:-8],
  [_dist.leadingAnchor constraintEqualToAnchor:_name.leadingAnchor], [_dist.topAnchor constraintEqualToAnchor:_name.bottomAnchor constant:2],
  [_dist.trailingAnchor constraintLessThanOrEqualToAnchor:_go.leadingAnchor constant:-8],
  [_tags.leadingAnchor constraintEqualToAnchor:_name.leadingAnchor], [_tags.topAnchor constraintEqualToAnchor:_dist.bottomAnchor constant:2],
  [_go.trailingAnchor constraintEqualToAnchor:self.contentView.trailingAnchor constant:-14], [_go.centerYAnchor constraintEqualToAnchor:self.contentView.centerYAnchor],
 ]];
 return self;
}
- (void)tapGo { if (_onGo) _onGo(); }
@end

enum class PositionMode : NSInteger { Auto, GPS, Sim };
static NSString *const PositionKey = @"YLPositionMode";
// ---------------- 主控制器 ----------------
@interface MainViewController () <UITableViewDataSource, UITableViewDelegate, CLLocationManagerDelegate, UIGestureRecognizerDelegate>
@end

@implementation MainViewController {
 MTKView* _mtk; ParkRenderer* _renderer;
 Explore _free; NSArray<UIView*> *_pads; UIView *_knob; UIStackView *_vertical; BOOL _hadCard,_legendWasHidden;
 Park _park; Camera _cam; NavLink _link; NavSession _nav; CrowdFeed _crowd;
 pl::Places _places;
 std::vector<Mark> _marks; LabelAtlas _atlas; LabelAtlasBuilder* _atlasBuilder;
 NSString* _root;
 UISwitch *_heatSwitch; UILabel *_heatSource; CALayer *_heatLayer;
 CAShapeLayer *_paperArrow; UIButton *_focusButton;
 unsigned _heatRev; double _resumePaper; BOOL _crowdLoading;
 UIView* _paperPanel;UIScrollView* _paperScroll;UIImageView* _paper;
 CAShapeLayer *_paperRoute,*_paperBorder;CALayer *_paperPuck,*_paperPin,*_paperCam;
 UILabel *_paperHint,*_paperName;UIButton *_paperGo,*_paperFly;int _paperSpot;unsigned _paperRev;CGPoint _paperPoint;BOOL _paperFree;
 int _selected; int _tab; BOOL _onlyTab;
 // 面板
 UIView* _sheet; NSLayoutConstraint* _sheetH; CGFloat _sheetStart; UITableView* _table; UIStackView* _tabBar; NSArray<UIButton*>* _tabButtons;
 UIView* _card; UIImageView* _cardThumb; UILabel *_cardTitle, *_cardSub, *_cardText; UIButton *_cardGo, *_cardMaps;
 UIView* _routes; UIStackView* _routeList; int _routeActive, _routeStop;
 NSDictionary* _webPlan;
 // 导航
 UIView* _banner; UIImageView* _bannerIcon; UILabel *_bannerMain, *_bannerSub;
 UIView* _navBar; UILabel *_navMain, *_navSub; UIButton *_navFollow, *_navEnd, *_navNext, *_navView;
 UIView* _legend; UILabel* _legendNote; UILabel* _toast; UILabel* _hud;
 CMMotionManager* _motion; UIButton* _motionBtn; UILabel* _motionStatus; DeviceView _device;
 BOOL _startMotion,_north,_wasFollowing,_gotPose,_hadGPS,_motionLog; double _motionAt,_motionReport; int _motionSamples;
 UIButton *_crowdBtn, *_labelBtn, *_locBtn;
 // 定位
 PositionMode _positionMode;
 UIView *_homeTitle; UIButton *_homeMode, *_navMode;
 simd_float2 _beforeDemo;
 CLLocationManager* _loc; BOOL _gpsInPark; double _lastGPS; simd_float2 _simMe; BOOL _hasMe;
 AVSpeechSynthesizer* _voice; int _spokenTurn; int _spokenStage; BOOL _voiceOn;
 BOOL _peek; double _crowdAt; unsigned _atlasCrowdVer; std::vector<int> _crowdSig; double _uiAt; BOOL _wasArrived;
 // 自动游览（开发阶段不在景区也能完整演示）：模拟定位沿游线自动走，到站停留后自动去下一站，走完换下一条游线
 BOOL _demo, _demoCrowdWas; int _demoGen; float _demoSpeed; double _demoArrivedAt; UIButton* _demoChip;
 std::vector<std::pair<double, int>> _sorted;  // 当前分类按距离排序
}

- (BOOL)prefersStatusBarHidden { return NO; }
- (UIStatusBarStyle)preferredStatusBarStyle { return UIStatusBarStyleDarkContent; }

- (void)viewDidLoad {
 [super viewDidLoad];
 self.view.backgroundColor = st::hex(0xcfd9e3);
 _selected = -1; _tab = 0; _routeActive = -1; _voiceOn = YES; _spokenTurn = -1;
 _root = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"park"];
 if(![NSFileManager.defaultManager fileExistsAtPath:[_root stringByAppendingPathComponent:@"models.json"]]){
  _root=[NSSearchPathForDirectoriesInDomains(NSDocumentDirectory,NSUserDomainMask,YES).firstObject stringByAppendingPathComponent:@"park"];
  if(![NSFileManager.defaultManager fileExistsAtPath:[_root stringByAppendingPathComponent:@"models.json"]]){[self fail:@"完整场景还在传输，请安装结束后重新打开"];return;}
 }
 NSString* problem = nil;
 id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
 try { _park.load(dev, _root); } catch (const std::exception& e) { problem = @(e.what()); }
 if (!problem && !_places.load(_root, &problem)) {}
 if (problem) { [self fail:problem]; return; }
 _cam.park = &_park;
 _link.crowdOn = false; _crowd.link = &_link; _nav.link = &_link;
 _nav.load([_root stringByAppendingPathComponent:@"guide"]);
 _nav.guideToWorld = _places.guideToWorld; _nav.worldToGuide = _places.guideToWorld.inv();
 _nav.wgsToWorld = _places.wgsToWorld; _nav.worldToWgs = _places.worldToWgs; _nav.geo = _places.geo;
 NSDictionary* vegetation=[NSFileManager.defaultManager attributesOfItemAtPath:[_root stringByAppendingPathComponent:@"guide/vegetation.bin"] error:nil];
 if(vegetation.fileSize!=size_t(_park.hw)*_park.hh){[self fail:@"导航避障数据不完整，请重新安装完整版本"];return;}
 _nav.applySurvey([_root stringByAppendingPathComponent:@"guide"]);  // 精细区路网改用模型里勘测出的真实路面
 if(!_nav.surveyOK){[self fail:@"路面勘测数据不完整，请重新安装完整版本"];return;}
 _places.buildRoutes(_root, _nav);
 for (auto& p : _places.spots) _marks.push_back({simd_make_float2(float(p.world.x), float(p.world.y)), pl::tagRange(p), pl::tagPriority(p), true});
 // 模拟位置：北门（与 Mac 引擎「模拟定位」一致）
 int gate = _places.find(@"北门");
 _simMe = gate >= 0 ? simd_make_float2(float(_places.spots[gate].world.x), float(_places.spots[gate].world.y)) : simd_make_float2(137.9f, 84.9f);

 _mtk = [[MTKView alloc] initWithFrame:self.view.bounds device:dev];
 _mtk.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
 [self.view addSubview:_mtk];
 _renderer = [[ParkRenderer alloc] initWithView:_mtk park:&_park camera:&_cam link:&_link];
 [_renderer setMarks:&_marks atlas:&_atlas];
 __weak MainViewController* weak = self;
 _renderer.beforeFrame = ^(double now, float dt) { [weak tick:now dt:dt]; };
 // 客流用 3D 豚鼓鼓（官方 IP，五档），不再往名牌图集里放 2D 河豚
 _atlasBuilder = [[LabelAtlasBuilder alloc] initWithDevice:dev places:&_places scale:std::min<CGFloat>(2, UIScreen.mainScreen.scale) puffers:@[]];  // 图集 2× 足够（有 mip），省一半显存
 [_atlasBuilder buildInto:&_atlas hot:-1 crowd:nullptr names:nullptr];
 [_renderer loadCrowd:[_root stringByAppendingPathComponent:@"crowd"]];
 // 园路游客模拟：只走 nav_cost ≤ 2 的路面；脚下高度取高度图（照 Pilot::groundNear）
 _crowd.nav = &_nav;
 Park* park = &_park;
 _crowd.ground = [park](simd_float2 xy, float prev) { return park->groundNear(xy, prev); };
 _positionMode=PositionMode(std::clamp<NSInteger>([NSUserDefaults.standardUserDefaults integerForKey:PositionKey],0,2));
 [self gestures];
 [self buildChrome];
 [self buildSheet];
 [self buildCard];
 [self buildRoutes];
 [self buildNav];
 [self refreshMode];
 _voice = [AVSpeechSynthesizer new];
 _loc = [CLLocationManager new]; _loc.delegate = self;
 _loc.desiredAccuracy = kCLLocationAccuracyBestForNavigation; _loc.distanceFilter = kCLDistanceFilterNone;
 _loc.activityType = CLActivityTypeFitness; _loc.headingFilter = 3;
 [self syncLocation];
 [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(motionPause:) name:UIApplicationDidEnterBackgroundNotification object:nil];
 _cam.overview();
 [self showTab:0];
 [self launchOptions];
 if([NSUserDefaults.standardUserDefaults boolForKey:@"YLMapTest"])dispatch_after(dispatch_time(DISPATCH_TIME_NOW,8*NSEC_PER_SEC),dispatch_get_main_queue(),^{[self openPaper];NSLog(@"2D map %.0f x %.0f · %zu places · %zu path points",_paper.bounds.size.width,_paper.bounds.size.height,_places.spots.size(),_link.route.size());});
 _motionLog=[NSUserDefaults.standardUserDefaults boolForKey:@"YLMotionTest"];
 _startMotion=_motionLog;
 NSLog(@"资产：映射 %.1f MiB、纹理 %.1f MiB、载入 %.0f ms；%zu 块，%zu 个植被原型，%zu 株", _park.mappedBytes / 1048576., _park.textureBytes / 1048576., _park.loadSeconds * 1000, _park.tiles.size(), _park.protos.size(), _park.instCount);
}
- (void)fail:(NSString*)problem {
 UILabel* l = [UILabel new]; l.text = [@"场景无法显示\n" stringByAppendingString:problem]; l.numberOfLines = 0; l.textAlignment = NSTextAlignmentCenter;
 l.frame = CGRectInset(self.view.bounds, 30, 200); [self.view addSubview:l];
}
// 自检用启动参数：-YLNav 摩天轮（模拟定位从北门导航；-YLFrom 东门 换起点）、-YLLook x,y（镜头飞到引擎坐标看实景）、-YLCrowd 1、-YLSelect 名称、-YLStats 1、-YLScale 2、-YLGPSNav 名称（等真实/模拟器定位）
- (void)launchOptions {
 NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
 if ([d boolForKey:@"YLStats"]) _hud.hidden = NO;
 if ([d floatForKey:@"YLScale"] > 0) [_renderer setRenderScale:[d floatForKey:@"YLScale"]];
 if ([d boolForKey:@"YLCrowd"]) [self toggleCrowd];
 _peek = [d boolForKey:@"YLPeek"];  // 调试：客流出来后镜头贴近最挤的一群人
 if ([d boolForKey:@"YLNoVoice"]) _voiceOn = NO;
 NSString* sel = [d stringForKey:@"YLSelect"];
 if (sel) { int i = _places.find(sel); if (i >= 0) [self select:i fly:YES]; }
 NSString* from = [d stringForKey:@"YLFrom"];   // 调试：模拟定位的起点（点位名），默认北门
 if (from) { int i = _places.find(from); if (i >= 0) { auto w = _places.spots[i].world; _simMe = simd_make_float2(float(w.x), float(w.y)); } }
 NSString* look = [d stringForKey:@"YLLook"];   // 调试：镜头飞到某个引擎坐标「x,y」看实景
 if (look) { NSArray* xy = [look componentsSeparatedByString:@","];
  if (xy.count == 2) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC * 3 / 2), dispatch_get_main_queue(), ^{
   _link.follow = false; _cam.flyTo(simd_make_float2([xy[0] floatValue], [xy[1] floatValue]), GuideKind::Gate, "查看", false); }); }
 NSString* nav = [d stringForKey:@"YLNav"];
 if (nav) { int i = _places.find(nav); if (i >= 0) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [self select:i fly:NO]; [self goTo:i]; }); }
 NSString* route = [d stringForKey:@"YLRoute"];
 if (route) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 2), dispatch_get_main_queue(), ^{ [self openRoutes]; if ([route intValue] >= 0) [self previewRoute:[route intValue]]; });
 if ([d boolForKey:@"YLAuditTours"]) [self auditTours];   // 调试：逐段检查每条游线（结果打到控制台）
 NSString* demoArg = [d stringForKey:@"YLDemo"];   // 调试：-YLDemo 0 直接演示第 0 条游线
 if (demoArg) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [self startDemo:[demoArg intValue]]; });
 NSString* tab = [d stringForKey:@"YLTab"];
 if (tab) [self showTab:[tab intValue]];
 if ([d boolForKey:@"YLSheetUp"]) [self setSheet:2 animated:NO];
}

// ---------------- 触控 ----------------
- (void)gestures {
 UIPanGestureRecognizer* one = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(pan1:)];
 one.maximumNumberOfTouches = 1; one.delegate = self; [_mtk addGestureRecognizer:one];
 UIPanGestureRecognizer* two = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(pan2:)];
 two.minimumNumberOfTouches = 2; two.delegate = self; [_mtk addGestureRecognizer:two];
 UIPinchGestureRecognizer* pinch = [[UIPinchGestureRecognizer alloc] initWithTarget:self action:@selector(pinch:)]; pinch.delegate = self; [_mtk addGestureRecognizer:pinch];
 UIRotationGestureRecognizer* rot = [[UIRotationGestureRecognizer alloc] initWithTarget:self action:@selector(rotate:)]; rot.delegate = self; [_mtk addGestureRecognizer:rot];
 UITapGestureRecognizer* tap = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(tap:)]; [_mtk addGestureRecognizer:tap];
 UITapGestureRecognizer* three = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(toggleHUD)]; three.numberOfTouchesRequired = 3; [_mtk addGestureRecognizer:three];
}
- (BOOL)gestureRecognizer:(UIGestureRecognizer*)a shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer*)b { return YES; }

- (void)stopMotion {
 if(!_motion)return;
 [_motion stopDeviceMotionUpdates];_motion=nil;
 _cam.deviceView=false;_cam.syncFromPose();
 _motionStatus.hidden=YES; _homeMode.hidden=NO;
 [self setButton:_motionBtn on:NO];
 if(_nav.navigating&&!_nav.arrived)_link.follow=_wasFollowing;
 [self updateFollowButton];
}
- (void)resetExplore {
 _free.stop(); _knob.center=CGPointMake(59,59);
}
- (void)steer:(UIPanGestureRecognizer*)g {
 if(g.state!=UIGestureRecognizerStateBegan&&g.state!=UIGestureRecognizerStateChanged){
  _free.stick={};_knob.center=CGPointMake(59,59);return;
 }
 CGPoint t=[g translationInView:g.view];
 float k=std::max(42.f,float(hypot(t.x,t.y)));
 _free.stick=F2{float(t.x)/k,-float(t.y)/k};
 _knob.center=CGPointMake(59+38*_free.stick.x,59-38*_free.stick.y);
}
- (void)liftDown:(UIButton*)b { _free.lift=b.tag==901?1:-1; }
- (void)liftUp:(UIButton*)b { if((_free.lift>0)==(b.tag==901))_free.lift=0; }
- (void)gearChanged:(UISegmentedControl*)s { _free.gear=int(s.selectedSegmentIndex); }
- (void)toggleWalk:(UIButton*)b {
 [self resetExplore];
 if(_free.walking)_free.rise(_cam,_park);
 else if(!_free.land(_cam,_nav)){[self toast:@"附近没有合适园路，请对准道路再试"];return;}
 _cam.deviceView=_free.walking;
 _vertical.hidden=_free.walking;
 [b setTitle:_free.walking?@"起飞":@"步行" forState:UIControlStateNormal];
 _motionStatus.text=_free.walking?@"园路步行":@"自由飞行";
 [self toast:_free.walking?@"已落在附近园路 · 拖动右侧看四周":@"已起飞 · 按住升降键调整高度"];
}
- (UIButton*)freeButton:(NSString*)title action:(SEL)sel {
 UIButton *b=[UIButton buttonWithType:UIButtonTypeSystem];b.backgroundColor=st::cream(.96);b.layer.cornerRadius=13;
 b.tintColor=st::umber();b.titleLabel.font=[UIFont boldSystemFontOfSize:16];[b setTitle:title forState:UIControlStateNormal];
 if(sel)[b addTarget:self action:sel forControlEvents:UIControlEventTouchUpInside];return b;
}
- (void)toggleFree {
 if(_free.active){
  [self resetExplore];_free.active=_free.walking=false;_cam.fovy=52;_cam.deviceView=false;
  for(UIView *v in _pads)[v removeFromSuperview];_pads=nil;
  [self.view viewWithTag:77].hidden=[self.view viewWithTag:907].hidden=NO;
  _sheet.hidden=_hadCard;_card.hidden=!_hadCard;_legend.hidden=_legendWasHidden;
  _motionStatus.hidden=YES; _homeMode.hidden=NO;
  if(_cam.position.z<20||_cam.el>-6)_cam.flyTo(_cam.position.xy,GuideKind::Free,"当前位置",false);
  else _cam.syncFromPose();
  return;
 }
 [self.view endEditing:YES];[self stopMotion];_peek=_startMotion=NO;_link.follow=false;_cam.take();
 _free=Explore{};_free.active=true;_motionStatus.hidden=NO; _homeMode.hidden=YES; _motionStatus.text=@"自由飞行";
 if(simd_distance(_cam.position.xy,Explore::limit(_cam.position.xy))>.01f||_cam.position.z>395)_cam.overview();
 _hadCard=!_card.hidden;_legendWasHidden=_legend.hidden;
 [self.view viewWithTag:77].hidden=[self.view viewWithTag:907].hidden=_sheet.hidden=_card.hidden=_legend.hidden=YES;
 UIView *pad=[UIView new];pad.layer.cornerRadius=59;pad.backgroundColor=[UIColor colorWithWhite:0 alpha:.32];pad.layer.borderWidth=1;pad.layer.borderColor=[UIColor colorWithWhite:1 alpha:.55].CGColor;
 _knob=[[UIView alloc]initWithFrame:CGRectMake(38,38,42,42)];_knob.backgroundColor=st::cream(.96);_knob.layer.cornerRadius=21;_knob.userInteractionEnabled=NO;[pad addSubview:_knob];
 [pad addGestureRecognizer:[[UIPanGestureRecognizer alloc]initWithTarget:self action:@selector(steer:)]];
 UIButton *up=[self freeButton:@"↑ 升" action:NULL],*down=[self freeButton:@"↓ 降" action:NULL];up.tag=901;down.tag=902;
 for(UIButton *b in @[up,down]){
  [b addTarget:self action:@selector(liftDown:) forControlEvents:UIControlEventTouchDown|UIControlEventTouchDragEnter];
  [b addTarget:self action:@selector(liftUp:) forControlEvents:UIControlEventTouchUpInside|UIControlEventTouchUpOutside|UIControlEventTouchCancel|UIControlEventTouchDragExit];
 }
 _vertical=[[UIStackView alloc]initWithArrangedSubviews:@[up,down]];_vertical.axis=UILayoutConstraintAxisVertical;_vertical.spacing=10;_vertical.distribution=UIStackViewDistributionFillEqually;
 UISegmentedControl *gear=[[UISegmentedControl alloc]initWithItems:@[@"慢",@"中",@"快"]];gear.selectedSegmentIndex=1;gear.backgroundColor=st::cream(.97);gear.overrideUserInterfaceStyle=UIUserInterfaceStyleLight;
 [gear addTarget:self action:@selector(gearChanged:) forControlEvents:UIControlEventValueChanged];
 UIButton *walk=[self freeButton:@"步行" action:@selector(toggleWalk:)],*exit=[self freeButton:@"退出" action:@selector(toggleFree)];
 UIStackView *row=[[UIStackView alloc]initWithArrangedSubviews:@[gear,walk,exit]];row.spacing=8;
 _pads=@[pad,_vertical,row];for(UIView *v in _pads){v.translatesAutoresizingMaskIntoConstraints=NO;[self.view addSubview:v];}
 UILayoutGuide *s=self.view.safeAreaLayoutGuide;
 [NSLayoutConstraint activateConstraints:@[
  [row.bottomAnchor constraintEqualToAnchor:s.bottomAnchor constant:-10],[row.centerXAnchor constraintEqualToAnchor:s.centerXAnchor],
  [row.heightAnchor constraintEqualToConstant:46],[gear.widthAnchor constraintEqualToConstant:150],
  [walk.widthAnchor constraintEqualToConstant:65],[exit.widthAnchor constraintEqualToConstant:60],
  [pad.leadingAnchor constraintEqualToAnchor:s.leadingAnchor constant:22],[pad.bottomAnchor constraintEqualToAnchor:row.topAnchor constant:-22],
  [pad.widthAnchor constraintEqualToConstant:118],[pad.heightAnchor constraintEqualToConstant:118],
  [_vertical.trailingAnchor constraintEqualToAnchor:s.trailingAnchor constant:-22],[_vertical.bottomAnchor constraintEqualToAnchor:pad.bottomAnchor],
  [_vertical.widthAnchor constraintEqualToConstant:68],[_vertical.heightAnchor constraintEqualToConstant:118]]];
 [self toast:@"左摇杆移动 · 右侧滑动转向 · 松手停"];
}

- (void)motionPause:(NSNotification*)n { _cam.resetGlance(); [self resetExplore]; [self stopMotion]; }
- (void)toggleMotion {
 _startMotion=NO;
 if([self waitingForGPS]){[self toast:[self gpsHint]];return;}
 if(_motion){[self stopMotion];if(!_nav.navigating)[self overview];return;}
 CMMotionManager* m=[CMMotionManager new];
 if(!m.deviceMotionAvailable){[self toast:@"当前设备不支持体感视角"];return;}
 _cam.resetGlance(); _motion=m; _device={};_wasFollowing=_link.follow;_link.follow=false;
 _motionAt=CACurrentMediaTime();_motionReport=0;_motionSamples=0;_gotPose=NO;
 auto auth=_loc.authorizationStatus;
 _north=(_nav.geo&&(auth==kCLAuthorizationStatusAuthorizedWhenInUse||auth==kCLAuthorizationStatusAuthorizedAlways)&&
   ([CMMotionManager availableAttitudeReferenceFrames]&CMAttitudeReferenceFrameXTrueNorthZVertical));
 m.deviceMotionUpdateInterval=1./100.;
 [m startDeviceMotionUpdatesUsingReferenceFrame:_north?CMAttitudeReferenceFrameXTrueNorthZVertical:CMAttitudeReferenceFrameXArbitraryZVertical];
 _motionStatus.hidden=NO; _homeMode.hidden=YES; _motionStatus.text=@"请竖起手机";
 [self setButton:_motionBtn on:YES];[self updateFollowButton];
 if(!_nav.navigating)[self setSheet:0 animated:YES];
 [self toast:@"竖起手机环顾，轻点体感键退出"];
}
- (void)motionTick:(double)now dt:(float)dt {
 CMDeviceMotion* d=_motion.deviceMotion;
 if(!d || NSProcessInfo.processInfo.systemUptime-d.timestamp>1.0){
  if(now-_motionAt>4){
   if(_north){
    [_motion stopDeviceMotionUpdates];_north=NO;_device={};_motionAt=now;
    [_motion startDeviceMotionUpdatesUsingReferenceFrame:CMAttitudeReferenceFrameXArbitraryZVertical];
    [self toast:@"真北暂不可用，改为相对转向"];
   }else{[self stopMotion];[self toast:@"未收到姿态，请检查运动权限"];}
  }
  return;
 }
 _motionAt=now;
 auto r=d.attitude.rotationMatrix;
 if(!_device.sample(r.m31,r.m32,r.m33,_north,[&](double h){return _nav.worldAz(h);},dt)){
  if(_motionLog&&now-_motionReport>2){_motionReport=now;printf("MOTION waiting for upright device\n");fflush(stdout);}
  return;
 }
 bool walking=_nav.navigating&&_nav.simulated;
 bool live=_gpsInPark&&!_demo&&_nav.gpsLive&&_nav.gpsAcc*gn::MeterPerUnit<=25&&now-_lastGPS<10&&
    _loc.location&&fabs(_loc.location.timestamp.timeIntervalSinceNow)<12;
 bool local=live&&_nav.gpsWorld.x>=Camera::lowerLimit.x&&_nav.gpsWorld.x<=Camera::upperLimit.x
    &&_nav.gpsWorld.y>=Camera::lowerLimit.y&&_nav.gpsWorld.y<=Camera::upperLimit.y;
 if(((_gotPose&&_hadGPS)||_positionMode==PositionMode::GPS)&&!local&&!walking){[self stopMotion];[self toast:@"定位不稳，体感跟随已暂停"];return;}
 auto xy=walking?_link.me:local?(_nav.navigating?_link.me:_nav.gpsWorld):_simMe;
 bool snap=!_gotPose||_hadGPS!=local;
 float ground=_park.walkHeight(xy,snap?-1.f:_cam.position.z-1.6f/gn::MeterPerUnit,_link.pavement(xy));
 if(!std::isfinite(ground))return;
 auto target=simd_make_float3(xy.x,xy.y,ground+float(1.6/gn::MeterPerUnit));
 _cam.take();_cam.deviceView=true;
 _cam.position+=(target-_cam.position)*(snap?1.f:1.f-expf(-dt*(local?4.f:12.f)));
 _cam.az=float(_device.yaw);_cam.el=float(_device.pitch);
 _gotPose=YES;_hadGPS=local;
 _motionSamples++;
 if(now-_motionReport>.65){
  _motionReport=now;
  NSString* pos=walking?@"模拟导航":local?[NSString stringWithFormat:@"GPS ±%.0fm",_nav.gpsAcc*gn::MeterPerUnit]:@"北门模拟";
  BOOL calibrated=_north&&d.magneticField.accuracy>=CMMagneticFieldCalibrationAccuracyMedium;
  NSString* mode=!_north?@"相对":calibrated?@"真北":@"待校准";
  _motionStatus.text=[NSString stringWithFormat:@"%@ · %@",pos,mode];
  if(_motionLog)printf("MOTION frames=%d mode=%s anchor=%s yaw=%.1f pitch=%.1f\n",_motionSamples,mode.UTF8String,pos.UTF8String,_cam.az,_cam.el);
  if(_motionLog)fflush(stdout);
 }
}

- (void)userTook { [self stopMotion]; _link.follow = false; [self updateFollowButton]; }
- (void)pan1:(UIPanGestureRecognizer*)g {
 CGPoint t = [g translationInView:_mtk]; [g setTranslation:CGPointZero inView:_mtk];
 if (_nav.navigating) {
  // 导航中不允许任何拖动接管地图。全览、到站及体感由各自镜头控制。
  if (!_link.follow || _nav.arrived || _motion) return;
  if (g.state == UIGestureRecognizerStateCancelled || g.state == UIGestureRecognizerStateFailed) {
   _cam.glance.release(); return;
  }
  _cam.glance.drag(float(t.x), float(t.y));
  if (g.state == UIGestureRecognizerStateEnded) _cam.glance.release();
  return;
 }
 if (_free.active) {
  _cam.az=remainderf(_cam.az+t.x*.19f,360.f);
  _cam.el=std::clamp(float(_cam.el-t.y*.16f),-88.f,86.f); return;
 }
 [self userTook]; _cam.rotate(float(t.x), float(t.y));
}
- (void)pan2:(UIPanGestureRecognizer*)g { if(_free.active||_motion||_nav.navigating)return; CGPoint t = [g translationInView:_mtk]; [g setTranslation:CGPointZero inView:_mtk]; [self userTook]; _cam.pan(float(t.x), float(t.y), float(_mtk.bounds.size.height)); }
- (void)pinch:(UIPinchGestureRecognizer*)g { if(_free.active||_motion){_cam.lensZoom(float(g.scale));g.scale=1;return;}
 if (_nav.navigating && (!_link.follow || _nav.arrived)) { g.scale = 1; return; }
 if (_nav.navigating) { _cam.followZoom(float(g.scale)); g.scale = 1; [self updateViewButton]; return; }   // 导航跟随时捏合只调镜头高低，不退出跟随
 [self userTook]; _cam.zoom(float(g.scale)); g.scale = 1;
}
- (void)rotate:(UIRotationGestureRecognizer*)g { if(_free.active||_motion||_nav.navigating)return; [self userTook]; _cam.twist(float(g.rotation)); g.rotation = 0; }
- (void)tap:(UITapGestureRecognizer*)g { if(_free.active||_nav.navigating)return;
 CGPoint p = [g locationInView:_mtk]; CGSize s = _mtk.bounds.size;
 float u = float(p.x / s.width), v = float(p.y / s.height);
 auto placed = [_renderer placed];
 for (auto it = placed.rbegin(); it != placed.rend(); ++it)
  if (u >= it->x0 && u <= it->x1 && v >= it->y0 && v <= it->y1) { [self select:it->index fly:YES]; return; }
}

// ---------------- 顶部与侧边按钮 ----------------
static NSString* turnWord(int t) {
 switch (t) { case -2: return @"向左掉头"; case -1: return @"左转"; case 1: return @"右转"; case 2: return @"向右掉头"; case 9: return @"到达目的地"; default: return @"直行"; }
}
- (UIView*)viewForZoomingInScrollView:(UIScrollView*)scroll {return scroll==_paperScroll?_paper:nil;}
- (void)scrollViewDidZoom:(UIScrollView*)sv {
 if(sv!=_paperScroll)return;
 CGFloat dx=MAX(0,(sv.bounds.size.width-sv.contentSize.width)/2),dy=MAX(0,(sv.bounds.size.height-sv.contentSize.height)/2);
 sv.contentInset=UIEdgeInsetsMake(dy,dx,dy,dx);
 [self updatePaper];
}
- (void)heatChanged:(UISwitch*)sender {
 [NSUserDefaults.standardUserDefaults setBool:sender.on forKey:@"YLPaperHeatOn"];
 _heatRev=~0u;
 if(sender.on)_crowdAt=0;
 [self updatePaper];
}
- (void)focusPaper {
 _resumePaper=0;
 if(_paperScroll.zoomScale<1.05)_paperScroll.zoomScale=1.25;
 [self trackPaper];
}
- (void)trackPaper {
 if(!_paperPanel||!_nav.navigating||!_link.meOn)return;
 UIScrollView *sv=_paperScroll;
 CGFloat z=MAX(.01,sv.zoomScale);
 CGPoint pos=paper::project(_nav.worldToGuide,_link.me);
 [CATransaction begin];[CATransaction setDisableActions:YES];
 _paperArrow.position=pos;
 CGFloat a=paper::bearing(_nav.worldToGuide,_nav.heading);
 _paperArrow.affineTransform=CGAffineTransformScale(CGAffineTransformMakeRotation(a),1/z,1/z);
 if(!_nav.cum.empty())_paperRoute.strokeStart=std::clamp(_link.routeDone/std::max(.01f,_nav.cum.back()),0.f,1.f);
 [CATransaction commit];
 double now=CACurrentMediaTime();
 if(sv.dragging||sv.decelerating||sv.zooming||sv.zoomBouncing){_resumePaper=now+2;return;}
 if(now<_resumePaper)return;
 // 给地图边缘的入口也留出位置。暂时拖图后平滑回到人所在的位置。
 CGPoint next=CGPointMake(pos.x*z-sv.bounds.size.width*.5,pos.y*z-sv.bounds.size.height*.5);
 UIEdgeInsets m=sv.contentInset;
 next.x=MAX(-m.left,MIN(next.x,sv.contentSize.width-sv.bounds.size.width+m.right));
 next.y=MAX(-m.top,MIN(next.y,sv.contentSize.height-sv.bounds.size.height+m.bottom));
 if(_resumePaper>0){
  CGFloat u=Camera::smoother(float((now-_resumePaper)/.55));
  next.x=sv.contentOffset.x+(next.x-sv.contentOffset.x)*u;
  next.y=sv.contentOffset.y+(next.y-sv.contentOffset.y)*u;
  if(u>=1)_resumePaper=0;
 }
 sv.contentOffset=next;
}
- (void)updatePaper {
 if(!_paperPanel)return;
 CGFloat z=MAX(.01,_paperScroll.zoomScale);
 auto project=[&](simd_float2 v){auto g=_nav.worldToGuide(simd_make_double2(v.x,v.y));return CGPointMake(g.x,g.y);};
 [CATransaction begin];[CATransaction setDisableActions:YES];
 if(_paperRev!=_link.routeVersion){
  _paperRev=_link.routeVersion;
  UIBezierPath* line=[UIBezierPath bezierPath];bool start=true;
  for(auto w:_link.route){CGPoint p=project(w);if(start)[line moveToPoint:p];else[line addLineToPoint:p];start=false;}
  _paperRoute.path=line.CGPath;_paperBorder.path=line.CGPath;
 }
 _paperRoute.lineWidth=4/z;_paperBorder.lineWidth=7/z;
 _paperArrow.hidden=!_nav.navigating||!_link.meOn;
 _focusButton.hidden=_paperArrow.hidden;
 if(!_nav.navigating)_paperRoute.strokeStart=0;
 _heatLayer.hidden=!_heatSwitch.on;
 if(!_heatSwitch.on){_heatLayer.sublayers=nil; _heatSource.text=@"已关闭";}
 else if(_heatRev!=_link.crowdVersion){
  _heatRev=_link.crowdVersion;
  int n=paper::renderHeat(_heatLayer,_nav.worldToGuide,_link.crowd);
  if(!_crowd.updated)_heatSource.text=@"等待客流数据";
  else {
   NSDateFormatter *fmt=[NSDateFormatter new];fmt.dateFormat=@"HH:mm";
   _heatSource.text=[NSString stringWithFormat:@"%@ · %@%@",_crowd.source,[fmt stringFromDate:_crowd.updated],n?@"":@" · 暂无客流"];
  }
 }
 if(_heatSwitch.on&&_crowd.updated&&-_crowd.updated.timeIntervalSinceNow>15){
  _heatSource.text=@"数据已过期";_heatLayer.hidden=YES;
 }
 for(int i=0;i<3;i++){
  CALayer* mark=i==0?_paperPuck:i==1?_paperCam:_paperPin;
  mark.hidden=(i<2&&_nav.navigating)||(i==0&&!_link.meOn)||(i==2&&_paperSpot<0&&!_paperFree);
  if(mark.hidden)continue;
  CGPoint pt=i==0?project(_link.me):i==1?project(_cam.position.xy):_paperPoint;
  mark.position=pt;CGFloat r=(i==2?9:7)/z;
  mark.bounds=CGRectMake(0,0,2*r,2*r);mark.cornerRadius=r;mark.borderWidth=2/z;
 }
 [CATransaction commit];
 [self trackPaper];
 if(!_nav.navigating){_paperHint.text=@"双指缩放 · 轻点景点或空白处选位";return;}
 double m=0;int turn=0;
 NSString* instruction=@"直行";
 BOOL near=_nav.endGapMeters()>15;
 if(_nav.arrived)instruction=near?@"已到附近园路，请看现场指引":@"已到达";
 else if(!_nav.simulated&&!_nav.gpsLive)instruction=@"等待定位恢复";
 else if(_nav.nextTurn(&m,&turn))instruction=[NSString stringWithFormat:@"%.0f 米后%@",m,turn==9?(near?@"到附近园路":@"到达"):turnWord(turn)];
 _paperHint.text=[NSString stringWithFormat:@"%@ · %@ · 剩余 %.0f 米",_nav.simulated?@"模拟步行":@"定位导航",instruction,_nav.remainingMeters()];
}
- (void)closePaper {
 _paperScroll.delegate=nil;_heatSwitch=nil;_heatSource=nil;_heatLayer=nil;_paperArrow=nil;_focusButton=nil;
 [_paperPanel removeFromSuperview];_paperPanel=nil;_paperScroll=nil;_paper=nil;
}
- (void)tapPaper:(UITapGestureRecognizer*)g {
 CGPoint p=[g locationInView:_paper];double best=21/_paperScroll.zoomScale;_paperSpot=-1;
 for(int i=0;i<(int)_places.spots.size();i++){
  auto a=_places.spots[i].guide;double d=hypot(p.x-a.x,p.y-a.y);
  if(d<best){best=d;_paperSpot=i;}
 }
 _paperFree=_paperSpot<0;
 if(!_paperFree){auto& s=_places.spots[_paperSpot];_paperPoint=CGPointMake(s.guide.x,s.guide.y);_paperName.text=s.name;}
 else{_paperPoint=p;_paperName.text=@"自选位置";}
 _paperGo.enabled=!_paperFree; _paperGo.alpha=_paperFree?.4:1;
 _paperFly.enabled=YES;_paperFly.alpha=1;[self updatePaper];
}
- (void)paperAct:(UIButton*)b {
 if(_paperSpot<0&&!_paperFree)return;
 auto w=_nav.guideToWorld(simd_make_double2(_paperPoint.x,_paperPoint.y));
 if(_paperFree&&(w.x< -420||w.x>460||w.y< -480||w.y>420)){_paperName.text=@"请点园区内的位置";return;}
 int i=_paperSpot;
 if(b==_paperGo&&[self waitingForGPS]){_paperName.text=[self gpsHint];return;}
 if(_nav.navigating||_demo)[self endNav];
 [self closePaper];[self stopMotion];
 if(i>=0){[self select:i fly:b!=_paperGo];if(b==_paperGo)[self goTo:i];}
 else{_link.follow=false;[self setSheet:0 animated:YES];_card.hidden=YES;_sheet.hidden=NO;_cam.flyTo(simd_make_float2(w.x,w.y),GuideKind::Free,"自选位置",false);}
}
- (void)openPaper {
 if(_paperPanel)return;
 UIImage* map=[UIImage imageWithContentsOfFile:[_root stringByAppendingPathComponent:@"guide/map.png"]];
 if(!map){[self toast:@"未找到导览图"];return;}
 [self stopMotion];
 CGRect rect=self.view.bounds;UIEdgeInsets insets=self.view.safeAreaInsets;
 CGFloat w=rect.size.width,h=rect.size.height,top=insets.top+64,bottom=h-insets.bottom-112;
 _paperPanel=[[UIView alloc]initWithFrame:rect];_paperPanel.backgroundColor=st::cream();[self.view addSubview:_paperPanel];
 auto label=[&](NSString* t,CGRect f,CGFloat sz){UILabel* l=[[UILabel alloc]initWithFrame:f];l.text=t;l.textColor=st::umber();l.font=[UIFont systemFontOfSize:sz weight:UIFontWeightSemibold];l.adjustsFontSizeToFitWidth=YES;l.minimumScaleFactor=.7;[_paperPanel addSubview:l];return l;};
 label(_nav.navigating?[NSString stringWithFormat:@"前往 %@%@",@(_nav.targetName.c_str()),_nav.endGapMeters()>15?@"附近园路":@""]:@"永联农耕园 · 2D 地图",CGRectMake(18,top-59,w-124,28),18);
 _paperHint=label(@"",CGRectMake(18,top-31,w-118,24),12);
 auto button=[&](NSString* text,CGRect f,SEL action){UIButton* b=pillButton(text,nil,st::olive(),UIColor.whiteColor,14);b.translatesAutoresizingMaskIntoConstraints=YES;b.frame=f;[b addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];[_paperPanel addSubview:b];return b;};
 button(@"返回 3D",CGRectMake(w-100,top-50,86,38),@selector(closePaper));
 UIView *divider=[[UIView alloc]initWithFrame:CGRectMake(16,top,w-32,1)];divider.backgroundColor=st::umber(.1);[_paperPanel addSubview:divider];
 _heatSwitch=[UISwitch new];_heatSwitch.onTintColor=st::olive();_heatSwitch.accessibilityLabel=@"客流热力图";
 _heatSwitch.on=[NSUserDefaults.standardUserDefaults boolForKey:@"YLPaperHeatOn"];
 [_heatSwitch addTarget:self action:@selector(heatChanged:) forControlEvents:UIControlEventValueChanged];
 [_paperPanel addSubview:_heatSwitch];[_heatSwitch sizeToFit];
 _heatSwitch.center=CGPointMake(w-16-_heatSwitch.bounds.size.width/2,top+27);
 label(@"客流热力图",CGRectMake(17,top+6,98,22),15);
 _heatSource=label(@"",CGRectMake(17,top+27,116,19),11);_heatSource.textColor=st::umber(.72);
 CGFloat x=MAX(130, w*.36), end=CGRectGetMinX(_heatSwitch.frame)-15;
 label(@"空闲",CGRectMake(x,top+16,26,22),11);
 label(@"拥挤",CGRectMake(end-25,top+16,25,22),11);
 CAGradientLayer* ramp=[CAGradientLayer layer];ramp.startPoint=CGPointMake(0,.5);ramp.endPoint=CGPointMake(1,.5);
 NSMutableArray *colors=[NSMutableArray array];for(int k=0;k<5;k++)[colors addObject:(id)paper::color(k).CGColor];
 ramp.colors=colors;ramp.frame=CGRectMake(x+30,top+23,MAX(12,end-x-60),8);ramp.cornerRadius=4;
 [_paperPanel.layer addSublayer:ramp];
 top+=54;
 _heatRev=~0u;_resumePaper=0;if(_heatSwitch.on)_crowdAt=0;
 _paperScroll=[[UIScrollView alloc]initWithFrame:CGRectMake(0,top,w,bottom-top)];_paperScroll.contentInsetAdjustmentBehavior=UIScrollViewContentInsetAdjustmentNever;_paperScroll.backgroundColor=UIColor.whiteColor;[_paperPanel addSubview:_paperScroll];
 _paper=[[UIImageView alloc]initWithImage:map];_paper.userInteractionEnabled=YES;_paper.frame=CGRectMake(0,0,1238,1750);[_paperScroll addSubview:_paper];_paperScroll.contentSize=_paper.bounds.size;_paperScroll.delegate=self;
 [_paper addGestureRecognizer:[[UITapGestureRecognizer alloc]initWithTarget:self action:@selector(tapPaper:)]];
 _heatLayer=[CALayer layer];_heatLayer.frame=_paper.bounds;_heatLayer.masksToBounds=YES;
 [_paper.layer addSublayer:_heatLayer];
 _paperBorder=[CAShapeLayer layer];_paperRoute=[CAShapeLayer layer];
 for(CAShapeLayer* layer in @[_paperBorder,_paperRoute]){layer.fillColor=nil;layer.lineCap=kCALineCapRound;layer.lineJoin=kCALineJoinRound;[_paper.layer addSublayer:layer];}
 _paperBorder.strokeColor=UIColor.whiteColor.CGColor;_paperRoute.strokeColor=st::hex(0x006757).CGColor;
 _paperCam=[CALayer layer];_paperPuck=[CALayer layer];_paperPin=[CALayer layer];
 for(CALayer* m in @[_paperCam,_paperPuck,_paperPin]){m.backgroundColor=(m==_paperCam?st::ochre():m==_paperPin?st::cinnabar():UIColor.systemBlueColor).CGColor;m.borderColor=UIColor.whiteColor.CGColor;[_paper.layer addSublayer:m];}
 _paperArrow=paper::arrow();[_paper.layer addSublayer:_paperArrow];
 _focusButton=button(@"跟随",CGRectMake(w-90,bottom-56,76,42),@selector(focusPaper));
 _focusButton.accessibilityLabel=@"回到导航位置";
 _paperSpot=-1;_paperFree=NO;_paperRev=-1;
 _paperName=label(_nav.navigating?@"轻点地图可换目的地":@"请选择目的地",CGRectMake(16,bottom+4,w-160,38),17);
 label(_nav.navigating?@"蓝箭头  行进方向":@"蓝点 位置   金点 镜头",CGRectMake(w-144,bottom+4,130,38),12);
 _paperFly=button(_nav.navigating||_demo?@"结束并飞往":@"飞往这里",CGRectMake(14,bottom+48,(w-38)/2,46),@selector(paperAct:));
 _paperGo=button(_nav.navigating||_demo?@"改为导航到此":@"导航到这里",CGRectMake(w/2+5,bottom+48,(w-38)/2,46),@selector(paperAct:));
 _paperFly.enabled=_paperGo.enabled=NO;_paperGo.alpha=_paperFly.alpha=.4;
 _paperScroll.minimumZoomScale=MIN(w/1238,(bottom-top)/1750);_paperScroll.maximumZoomScale=3.2;
 _paperScroll.zoomScale=_nav.navigating?1.25:MIN(w/1006,(bottom-top)/1380);
 [self scrollViewDidZoom:_paperScroll];
 _paperScroll.contentOffset=CGPointMake(MAX(0,(_paperScroll.contentSize.width-w)/2)-_paperScroll.contentInset.left,-_paperScroll.contentInset.top);
 if(!_nav.navigating&&_selected>=0&&_selected<int(_places.spots.size())){auto& a=_places.spots[_selected];_paperPoint=CGPointMake(a.guide.x,a.guide.y);_paperSpot=_selected;_paperName.text=a.name; _paperFly.enabled=_paperGo.enabled=YES;_paperGo.alpha=_paperFly.alpha=1;}
 [self updatePaper];
}

- (void)buildChrome {
 UIView* title = _homeTitle = shadowed([UIView new]); title.backgroundColor = st::cream(.95); title.layer.cornerRadius = 18; title.translatesAutoresizingMaskIntoConstraints = NO;
 UILabel* t1 = [UILabel new]; t1.text = @"永联农耕园"; t1.font = st::song(16); t1.textColor = st::umber();
 UILabel* t2 = [UILabel new]; t2.text = @"3D 实景导览"; t2.font = [UIFont systemFontOfSize:11 weight:UIFontWeightMedium]; t2.textColor = st::olive();
 _homeMode=[self modeButton]; t2.hidden=YES;
 UIStackView* ts = [[UIStackView alloc] initWithArrangedSubviews:@[t1, t2, _homeMode]]; ts.spacing = 8; ts.alignment = UIStackViewAlignmentCenter; ts.translatesAutoresizingMaskIntoConstraints = NO;
 [title addSubview:ts]; [self.view addSubview:title];
 _crowdBtn = [self roundButton:@"person.3.fill" action:@selector(toggleCrowd)];
 _labelBtn = [self roundButton:@"mappin.and.ellipse" action:@selector(toggleLabels)];
 UIButton* over = [self roundButton:@"view.3d" action:@selector(overview)];
 _locBtn = [self roundButton:@"location.fill" action:@selector(locateMe)];
 _motionStatus=t2;
 _motionBtn=[self roundButton:@"scope" action:@selector(toggleMotion)];
 _motionBtn.accessibilityLabel=@"体感视角";
 UIButton* paper=sideButton(@"2D地图",@"map");[paper addTarget:self action:@selector(openPaper) forControlEvents:UIControlEventTouchUpInside];
 UIStackView* right = [[UIStackView alloc] initWithArrangedSubviews:@[_crowdBtn, _labelBtn, over, _locBtn, _motionBtn,paper]];
 right.tag=907; right.axis = UILayoutConstraintAxisVertical; right.spacing = 10; right.translatesAutoresizingMaskIntoConstraints = NO; [self.view addSubview:right];
 UIButton* cat = sideButton(@"分类", @"square.grid.2x2"); [cat addTarget:self action:@selector(tapCategory) forControlEvents:UIControlEventTouchUpInside];
 UIButton* route = sideButton(@"导航", @"point.topleft.down.to.point.bottomright.curvepath"); [route addTarget:self action:@selector(chooseNavigation) forControlEvents:UIControlEventTouchUpInside];
 UIButton* demo = sideButton(@"游览", @"play.circle"); [demo addTarget:self action:@selector(tapDemo) forControlEvents:UIControlEventTouchUpInside];
 UIButton *freeBtn=sideButton(@"自由",@"airplane");[freeBtn addTarget:self action:@selector(toggleFree) forControlEvents:UIControlEventTouchUpInside];
 UIStackView* left = [[UIStackView alloc] initWithArrangedSubviews:@[cat, route, demo,freeBtn]]; left.axis = UILayoutConstraintAxisVertical; left.spacing = 1;
 left.translatesAutoresizingMaskIntoConstraints = NO; left.tag = 77; [self.view addSubview:left];
 // 客流图例：五档河豚
 _legend = shadowed([UIView new]); _legend.backgroundColor = st::cream(.95); _legend.layer.cornerRadius = 12; _legend.translatesAutoresizingMaskIntoConstraints = NO; _legend.hidden = YES;
 UIStackView* lg = [UIStackView new]; lg.spacing = 4; lg.translatesAutoresizingMaskIntoConstraints = NO;
 NSArray* names = @[@"空闲", @"较空", @"适中", @"较挤", @"拥挤"];
 for (int i = 0; i < 5; i++) {
  UIImageView* iv = [[UIImageView alloc] initWithImage:[UIImage imageWithContentsOfFile:[_root stringByAppendingFormat:@"/crowd/front_%d.png", i]]];
  [iv.widthAnchor constraintEqualToConstant:22].active = YES; [iv.heightAnchor constraintEqualToConstant:22].active = YES;
  UILabel* l = [UILabel new]; l.text = names[i]; l.font = [UIFont systemFontOfSize:9 weight:UIFontWeightMedium]; l.textColor = st::crowdColor(i);
  UIStackView* c = [[UIStackView alloc] initWithArrangedSubviews:@[iv, l]]; c.axis = UILayoutConstraintAxisVertical; c.alignment = UIStackViewAlignmentCenter; c.spacing = 0;
  [lg addArrangedSubview:c];
 }
 _legendNote = [UILabel new]; _legendNote.font = [UIFont systemFontOfSize:9]; _legendNote.textColor = st::hex(0x8a7d66); _legendNote.translatesAutoresizingMaskIntoConstraints = NO;
 [_legend addSubview:lg]; [_legend addSubview:_legendNote]; [self.view addSubview:_legend];
 _toast = [UILabel new]; _toast.font = st::song(15); _toast.textColor = UIColor.whiteColor; _toast.backgroundColor = [st::umber() colorWithAlphaComponent:.82];
 _toast.textAlignment = NSTextAlignmentCenter; _toast.layer.cornerRadius = 14; _toast.clipsToBounds = YES; _toast.alpha = 0; _toast.translatesAutoresizingMaskIntoConstraints = NO;
 [self.view addSubview:_toast];
 _hud = [UILabel new]; _hud.font = [UIFont monospacedSystemFontOfSize:10 weight:UIFontWeightMedium]; _hud.textColor = UIColor.whiteColor; _hud.numberOfLines = 0;
 _hud.backgroundColor = [UIColor colorWithWhite:0 alpha:.55]; _hud.layer.cornerRadius = 6; _hud.clipsToBounds = YES; _hud.hidden = YES; _hud.translatesAutoresizingMaskIntoConstraints = NO;
 [self.view addSubview:_hud];
 UILayoutGuide* safe = self.view.safeAreaLayoutGuide;
 [NSLayoutConstraint activateConstraints:@[
  [title.topAnchor constraintEqualToAnchor:safe.topAnchor constant:6], [title.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:12],
  [ts.leadingAnchor constraintEqualToAnchor:title.leadingAnchor constant:14], [ts.trailingAnchor constraintEqualToAnchor:title.trailingAnchor constant:-14],
  [ts.topAnchor constraintEqualToAnchor:title.topAnchor constant:2], [ts.bottomAnchor constraintEqualToAnchor:title.bottomAnchor constant:-2], [title.trailingAnchor constraintLessThanOrEqualToAnchor:right.leadingAnchor constant:-6],
  [right.topAnchor constraintEqualToAnchor:safe.topAnchor constant:6], [right.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-12],
  [left.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:12],
  [_legend.topAnchor constraintEqualToAnchor:title.bottomAnchor constant:8], [_legend.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:12],
  [lg.leadingAnchor constraintEqualToAnchor:_legend.leadingAnchor constant:10], [lg.trailingAnchor constraintEqualToAnchor:_legend.trailingAnchor constant:-10], [lg.topAnchor constraintEqualToAnchor:_legend.topAnchor constant:6],
  [_legendNote.topAnchor constraintEqualToAnchor:lg.bottomAnchor constant:2], [_legendNote.leadingAnchor constraintEqualToAnchor:lg.leadingAnchor], [_legendNote.bottomAnchor constraintEqualToAnchor:_legend.bottomAnchor constant:-6],
  [_toast.centerXAnchor constraintEqualToAnchor:self.view.centerXAnchor], [_toast.centerYAnchor constraintEqualToAnchor:self.view.centerYAnchor constant:-60],
  [_toast.heightAnchor constraintEqualToConstant:34], [_toast.widthAnchor constraintGreaterThanOrEqualToConstant:120],
  [_hud.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:12], [_hud.topAnchor constraintEqualToAnchor:_legend.bottomAnchor constant:8],
 ]];
}
- (UIButton*)roundButton:(NSString*)symbol action:(SEL)sel {
 UIButtonConfiguration* c = [UIButtonConfiguration filledButtonConfiguration];
 c.image = [UIImage systemImageNamed:symbol withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:16 weight:UIImageSymbolWeightSemibold]];
 c.baseBackgroundColor = st::cream(.95); c.baseForegroundColor = st::olive(); c.cornerStyle = UIButtonConfigurationCornerStyleCapsule;
 UIButton* b = [UIButton buttonWithConfiguration:c primaryAction:nil]; b.translatesAutoresizingMaskIntoConstraints = NO;
 [b.widthAnchor constraintEqualToConstant:42].active = YES; [b.heightAnchor constraintEqualToConstant:42].active = YES;
 [b addTarget:self action:sel forControlEvents:UIControlEventTouchUpInside];
 return (UIButton*)shadowed(b);
}
- (void)setButton:(UIButton*)b on:(BOOL)on {
 UIButtonConfiguration* c = b.configuration; c.baseBackgroundColor = on ? st::olive() : st::cream(.95); c.baseForegroundColor = on ? UIColor.whiteColor : st::olive(); b.configuration = c;
}
- (void)toast:(NSString*)s {
 _toast.text = [NSString stringWithFormat:@"   %@   ", s];
 [UIView animateWithDuration:.2 animations:^{ self->_toast.alpha = 1; } completion:^(BOOL) {
  [UIView animateWithDuration:.4 delay:1.8 options:0 animations:^{ self->_toast.alpha = 0; } completion:nil];
 }];
}
- (void)toggleCrowd {
 _link.crowdOn = !_link.crowdOn; _legend.hidden = !_link.crowdOn; [self setButton:_crowdBtn on:_link.crowdOn];
 _crowdAt = 0; _crowdSig.clear(); if (!_link.crowdOn) [self rebuildAtlas];
}
- (void)toggleLabels { _renderer.labelsOn = !_renderer.labelsOn; [self setButton:_labelBtn on:!_renderer.labelsOn]; }
- (void)toggleHUD { _hud.hidden = !_hud.hidden; }
- (void)overview { [self stopMotion]; _link.follow = false; [self updateFollowButton]; _cam.flyTo(simd_make_float2(-15, 37), GuideKind::Overview, "园区全景", false); }
- (void)locateMe { [self stopMotion];
 if (!_hasMe) { [self toast:[self waitingForGPS]?[self gpsHint]:@"还没有定位"]; return; }
 if (_nav.navigating) { [self refollow]; return; }
 _cam.flyTo(_link.me, GuideKind::Free, "我的位置", false);
}

// ---------------- 底部面板（小程序同款：分类条 + 列表） ----------------
- (void)buildSheet {
 _sheet = [UIView new]; _sheet.backgroundColor = st::paper(.98); _sheet.layer.cornerRadius = 16; _sheet.layer.maskedCorners = kCALayerMinXMinYCorner | kCALayerMaxXMinYCorner;
 _sheet.translatesAutoresizingMaskIntoConstraints = NO; shadowed(_sheet); [self.view addSubview:_sheet];
 UIView* grab = [UIView new]; grab.backgroundColor = st::hex(0xc9bea8); grab.layer.cornerRadius = 2.5; grab.translatesAutoresizingMaskIntoConstraints = NO; [_sheet addSubview:grab];
 // 分类条：橄榄绿圆角底，6 个图标 + 小字
 UIView* bar = [UIView new]; bar.backgroundColor = st::olive(); bar.layer.cornerRadius = 10; bar.translatesAutoresizingMaskIntoConstraints = NO; [_sheet addSubview:bar];
 NSMutableArray* bs = [NSMutableArray array];
 for (int t = 0; t < pl::TabCount; t++) {
  UIButtonConfiguration* c = [UIButtonConfiguration plainButtonConfiguration];
  c.image = tabIcon(t); c.imagePlacement = NSDirectionalRectEdgeTop; c.imagePadding = 2;
  c.attributedTitle = [[NSAttributedString alloc] initWithString:pl::tabName(t) attributes:@{NSFontAttributeName: [UIFont systemFontOfSize:9.5 weight:UIFontWeightMedium]}];
  c.baseForegroundColor = UIColor.whiteColor; c.contentInsets = NSDirectionalEdgeInsetsMake(6, 0, 5, 0);
  c.background.cornerRadius = 8;
  UIButton* b = [UIButton buttonWithConfiguration:c primaryAction:nil]; b.tag = t;
  [b addTarget:self action:@selector(tapTab:) forControlEvents:UIControlEventTouchUpInside];
  [bs addObject:b];
 }
 _tabButtons = bs;
 _tabBar = [[UIStackView alloc] initWithArrangedSubviews:bs]; _tabBar.distribution = UIStackViewDistributionFillEqually; _tabBar.spacing = 2; _tabBar.translatesAutoresizingMaskIntoConstraints = NO;
 [bar addSubview:_tabBar];
 _table = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
 _table.backgroundColor = UIColor.clearColor; _table.dataSource = self; _table.delegate = self; _table.rowHeight = 62;
 _table.separatorColor = st::hex(0xe3d9c4); _table.translatesAutoresizingMaskIntoConstraints = NO;
 [_table registerClass:EntryCell.class forCellReuseIdentifier:@"e"];
 [_sheet addSubview:_table];
 UIPanGestureRecognizer* drag = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(dragSheet:)];
 [grab.superview addGestureRecognizer:drag]; drag.delegate = self;
 _sheetH = [_sheet.heightAnchor constraintEqualToConstant:250];
 UIView* left = [self.view viewWithTag:77];
 [NSLayoutConstraint activateConstraints:@[
  [_sheet.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor], [_sheet.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor],
  [_sheet.bottomAnchor constraintEqualToAnchor:self.view.bottomAnchor], _sheetH,
  [left.bottomAnchor constraintEqualToAnchor:_sheet.topAnchor constant:-14],
  [grab.topAnchor constraintEqualToAnchor:_sheet.topAnchor constant:7], [grab.centerXAnchor constraintEqualToAnchor:_sheet.centerXAnchor],
  [grab.widthAnchor constraintEqualToConstant:36], [grab.heightAnchor constraintEqualToConstant:5],
  [bar.topAnchor constraintEqualToAnchor:grab.bottomAnchor constant:9], [bar.leadingAnchor constraintEqualToAnchor:_sheet.leadingAnchor constant:10],
  [bar.trailingAnchor constraintEqualToAnchor:_sheet.trailingAnchor constant:-10], [bar.heightAnchor constraintEqualToConstant:52],
  [_tabBar.leadingAnchor constraintEqualToAnchor:bar.leadingAnchor constant:4], [_tabBar.trailingAnchor constraintEqualToAnchor:bar.trailingAnchor constant:-4],
  [_tabBar.topAnchor constraintEqualToAnchor:bar.topAnchor constant:2], [_tabBar.bottomAnchor constraintEqualToAnchor:bar.bottomAnchor constant:-2],
  [_table.topAnchor constraintEqualToAnchor:bar.bottomAnchor constant:4], [_table.leadingAnchor constraintEqualToAnchor:_sheet.leadingAnchor],
  [_table.trailingAnchor constraintEqualToAnchor:_sheet.trailingAnchor], [_table.bottomAnchor constraintEqualToAnchor:_sheet.bottomAnchor],
 ]];
}
- (CGFloat)detent:(int)k { CGFloat H = self.view.bounds.size.height; return k == 0 ? 196 : k == 1 ? H * .42 : H * .78; }
- (void)setSheet:(int)k animated:(BOOL)a {
 _sheetH.constant = [self detent:k];
 if (a) [UIView animateWithDuration:.28 delay:0 usingSpringWithDamping:.9 initialSpringVelocity:0 options:0 animations:^{ [self.view layoutIfNeeded]; } completion:nil];
 else [self.view layoutIfNeeded];
}
- (void)dragSheet:(UIPanGestureRecognizer*)g {
 if (g.state == UIGestureRecognizerStateBegan) _sheetStart = _sheetH.constant;
 CGFloat h = std::clamp(_sheetStart - [g translationInView:self.view].y, [self detent:0] - 40, [self detent:2] + 20);
 _sheetH.constant = h;
 if (g.state == UIGestureRecognizerStateEnded || g.state == UIGestureRecognizerStateCancelled) {
  CGFloat v = [g velocityInView:self.view].y; int best = 0; CGFloat bd = 1e9;
  for (int k = 0; k < 3; k++) { CGFloat d = fabs([self detent:k] - (h - v * .15)); if (d < bd) { bd = d; best = k; } }
  [self setSheet:best animated:YES];
 }
}
- (void)tapTab:(UIButton*)b { [self showTab:int(b.tag)]; if (_sheetH.constant < [self detent:1] - 1) [self setSheet:1 animated:YES]; }
- (void)tapCategory {  // 左侧「分类」：只显示当前分类的图钉 / 恢复全部
 _onlyTab = !_onlyTab;
 [self applyPinFilter];
 [self toast:_onlyTab ? [NSString stringWithFormat:@"地图只显示「%@」", pl::tabName(_tab)] : @"地图显示全部地标"];
 [self setSheet:1 animated:YES];
}
- (void)applyPinFilter {
 for (size_t i = 0; i < _marks.size(); i++) {
  auto& p = _places.spots[i];
  _marks[i].shown = !_onlyTab || _places.inTab(int(i), _tab) || [p.kind isEqual:@"分区"];
 }
}
- (void)showTab:(int)t {
 _tab = t;
 for (UIButton* b in _tabButtons) {
  UIButtonConfiguration* c = b.configuration; c.background.backgroundColor = b.tag == t ? [UIColor colorWithWhite:1 alpha:.22] : UIColor.clearColor; b.configuration = c;
 }
 [self applyPinFilter];
 [self sortTab];
 [_table reloadData];
 [_table setContentOffset:CGPointZero animated:NO];
}
- (BOOL)meKnown { return _hasMe; }
- (double)metersTo:(int)spot {
 if (spot < 0 || !_hasMe) return -1;
 auto w = _places.spots[spot].world;
 return simd_length(simd_make_double2(w.x - _link.me.x, w.y - _link.me.y)) * gn::MeterPerUnit;
}
- (void)sortTab {
 _sorted.clear();
 auto& E = _places.tabs[_tab];
 for (int i = 0; i < int(E.size()); i++) _sorted.push_back({double(i), i});
 if (_tab == pl::Toilet && _hasMe)  // 卫生间：按离我最近排序（小程序「@最近:公共卫生间」）
  for (auto& s : _sorted) { double m = [self metersTo:E[s.second].spot]; s.first = m < 0 ? 1e9 : m; }
 std::stable_sort(_sorted.begin(), _sorted.end());
}
- (NSInteger)tableView:(UITableView*)tv numberOfRowsInSection:(NSInteger)s { return NSInteger(_sorted.size()); }
- (UITableViewCell*)tableView:(UITableView*)tv cellForRowAtIndexPath:(NSIndexPath*)ip {
 EntryCell* c = [tv dequeueReusableCellWithIdentifier:@"e" forIndexPath:ip];
 auto& e = _places.tabs[_tab][_sorted[ip.row].second];
 c.name.text = e.name;
 c.thumb.image = e.thumb ?: (e.spot >= 0 ? st::kindBadge(_places.spots[e.spot], 34) : nil);
 c.thumb.contentMode = e.thumb ? UIViewContentModeScaleAspectFill : UIViewContentModeCenter;
 double m = [self metersTo:e.spot];
 NSString* dist = e.spot < 0 ? e.sub : m < 0 ? @"距当前位置直线距离 --" : m < 1000 ? [NSString stringWithFormat:@"距当前位置直线距离 %.0fm", m] : [NSString stringWithFormat:@"距当前位置直线距离 %.1fkm", m / 1000];
 if (e.spot >= 0 && !_gpsInPark && _hasMe) dist = [dist stringByAppendingString:@"（模拟位置）"];
 c.dist.text = dist;
 NSMutableArray* tags = [NSMutableArray arrayWithArray:e.tags ?: @[]];
 if (e.spot >= 0 && e.sub && ![e.sub isEqual:e.name]) [tags insertObject:e.sub atIndex:0];
 c.tags.text = [tags componentsJoinedByString:@"  ·  "];
 c.go.enabled = e.spot >= 0;
 int spot = e.spot;
 __weak MainViewController* weak = self;
 c.onGo = ^{ [weak select:spot fly:NO]; [weak goTo:spot]; };
 return c;
}
- (void)tableView:(UITableView*)tv didSelectRowAtIndexPath:(NSIndexPath*)ip {
 auto& e = _places.tabs[_tab][_sorted[ip.row].second];
 if (e.spot >= 0) [self select:e.spot fly:YES];
 else [self toast:@"这个点还没有坐标"];
}

// ---------------- 详情卡（点图钉 / 点列表项） ----------------
- (void)buildCard {
 _card = shadowed([UIView new]); _card.backgroundColor = st::cream(); _card.layer.cornerRadius = 14; _card.translatesAutoresizingMaskIntoConstraints = NO; _card.hidden = YES;
 [self.view addSubview:_card];
 _cardThumb = [UIImageView new]; _cardThumb.contentMode = UIViewContentModeScaleAspectFill; _cardThumb.clipsToBounds = YES; _cardThumb.layer.cornerRadius = 6;
 _cardTitle = [UILabel new]; _cardTitle.font = st::song(18); _cardTitle.textColor = st::umber();
 _cardSub = [UILabel new]; _cardSub.font = [UIFont systemFontOfSize:12 weight:UIFontWeightMedium]; _cardSub.textColor = st::ochre();
 _cardText = [UILabel new]; _cardText.font = [UIFont systemFontOfSize:12.5]; _cardText.textColor = st::hex(0x6b5a3c); _cardText.numberOfLines = 3;
 _cardGo = pillButton(@"导航到这里", @"figure.walk", st::olive(), UIColor.whiteColor, 15);
 [_cardGo addTarget:self action:@selector(tapCardGo) forControlEvents:UIControlEventTouchUpInside];
 _cardMaps = pillButton(@"苹果地图", @"map", st::cream(), st::olive(), 13);
 _cardMaps.layer.borderColor = st::olive(.5).CGColor; _cardMaps.layer.borderWidth = 1; _cardMaps.layer.cornerRadius = 17;
 [_cardMaps addTarget:self action:@selector(openInMaps) forControlEvents:UIControlEventTouchUpInside];
 UIButton* close = [UIButton systemButtonWithImage:[UIImage systemImageNamed:@"xmark.circle.fill"] target:self action:@selector(closeCard)];
 close.tintColor = st::hex(0xb9ad95);
 for (UIView* v in @[_cardThumb, _cardTitle, _cardSub, _cardText, _cardGo, _cardMaps, close]) { v.translatesAutoresizingMaskIntoConstraints = NO; [_card addSubview:v]; }
 [NSLayoutConstraint activateConstraints:@[
  [_card.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor constant:10], [_card.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor constant:-10],
  [_card.bottomAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.bottomAnchor constant:-8],
  [_cardThumb.leadingAnchor constraintEqualToAnchor:_card.leadingAnchor constant:14], [_cardThumb.topAnchor constraintEqualToAnchor:_card.topAnchor constant:14],
  [_cardThumb.widthAnchor constraintEqualToConstant:64], [_cardThumb.heightAnchor constraintEqualToConstant:48],
  [_cardTitle.leadingAnchor constraintEqualToAnchor:_cardThumb.trailingAnchor constant:12], [_cardTitle.topAnchor constraintEqualToAnchor:_card.topAnchor constant:14],
  [_cardTitle.trailingAnchor constraintLessThanOrEqualToAnchor:close.leadingAnchor constant:-6],
  [_cardSub.leadingAnchor constraintEqualToAnchor:_cardTitle.leadingAnchor], [_cardSub.topAnchor constraintEqualToAnchor:_cardTitle.bottomAnchor constant:3],
  [_cardSub.trailingAnchor constraintLessThanOrEqualToAnchor:_card.trailingAnchor constant:-14],
  [close.topAnchor constraintEqualToAnchor:_card.topAnchor constant:10], [close.trailingAnchor constraintEqualToAnchor:_card.trailingAnchor constant:-10],
  [_cardText.leadingAnchor constraintEqualToAnchor:_card.leadingAnchor constant:14], [_cardText.trailingAnchor constraintEqualToAnchor:_card.trailingAnchor constant:-14],
  [_cardText.topAnchor constraintEqualToAnchor:_cardThumb.bottomAnchor constant:10],
  [_cardGo.trailingAnchor constraintEqualToAnchor:_card.trailingAnchor constant:-14], [_cardGo.topAnchor constraintEqualToAnchor:_cardText.bottomAnchor constant:10],
  [_cardGo.bottomAnchor constraintEqualToAnchor:_card.bottomAnchor constant:-14], [_cardGo.heightAnchor constraintEqualToConstant:36],
  [_cardMaps.trailingAnchor constraintEqualToAnchor:_cardGo.leadingAnchor constant:-10], [_cardMaps.centerYAnchor constraintEqualToAnchor:_cardGo.centerYAnchor],
 ]];
}
- (void)select:(int)i fly:(BOOL)fly {
 if (i < 0 || i >= int(_places.spots.size())) return;
 if(fly&&_nav.navigating){[self toast:@"请先退出导航再切换景点"];return;}
 _selected = i;
 auto& p = _places.spots[i];
 [self rebuildAtlas];
 if (fly) {
  GuideKind k = [p.kind isEqual:@"分区"] ? GuideKind::Zone : [p.kind isEqual:@"大门"] ? GuideKind::Gate : GuideKind::Spot;
  _link.follow = false;
  [self stopMotion]; _cam.flyTo(simd_make_float2(float(p.world.x), float(p.world.y)), k, p.name.UTF8String, true);
 }
 if (_nav.navigating) return;
 UIImage* thumb = nil;
 for (int t = 0; t < pl::TabCount && !thumb; t++) for (auto& e : _places.tabs[t]) if (e.spot == i && e.thumb) { thumb = e.thumb; break; }
 _cardThumb.image = thumb ?: st::kindBadge(p, 44);
 _cardThumb.contentMode = thumb ? UIViewContentModeScaleAspectFill : UIViewContentModeCenter;
 _cardThumb.backgroundColor = thumb ? nil : st::paper();
 _cardTitle.text = p.name;
 double m = [self metersTo:i];
 NSString* where = pl::placeOf(p);
 _cardSub.text = m >= 0 ? [NSString stringWithFormat:@"%@  ·  距你 %.0f 米", where, m] : where;
 NSMutableArray* lines = [NSMutableArray array];
 if (p.desc.length) [lines addObject:p.desc];
 [lines addObject:p.core ? @"已航拍建模，可在 3D 实景里沿园路步行导航。" : @"这里还没有航拍建模（灰色虚边名牌），导航时镜头抬高远看，也可以交给苹果地图。"];
 for (size_t k = 0; k < _link.crowd.size() && _link.crowdOn; k++) if (_link.crowd[k].mark == i)
  [lines insertObject:[NSString stringWithFormat:@"实时人流：%@", gn::levelName(_link.crowd[k].level)] atIndex:0];  // 只写档位，不写人数
 _cardText.text = [lines componentsJoinedByString:@"\n"];
 _card.hidden = NO; _sheet.hidden = YES; _routes.hidden = YES;
 [self.view viewWithTag:77].hidden = YES;
}
- (void)closeCard {
 _card.hidden = YES; _sheet.hidden = NO; [self.view viewWithTag:77].hidden = NO;
 _selected = -1; [self rebuildAtlas];
}
- (void)tapCardGo { [self goTo:_selected]; }
- (void)openInMaps {  // 交给苹果地图步行导航（中国境内 MapKit 用 GCJ-02）
 if (_selected < 0) return;
 auto& p = _places.spots[_selected];
 if (!p.geo) { [self toast:@"这个点没有经纬度"]; return; }
 auto g = pl::wgsToGcj(simd_make_double2(p.lng, p.lat));
 MKMapItem* item = [[MKMapItem alloc] initWithPlacemark:[[MKPlacemark alloc] initWithCoordinate:CLLocationCoordinate2DMake(g.y, g.x)]];
 item.name = [NSString stringWithFormat:@"永联农耕园 · %@", p.name];
 [item openInMapsWithLaunchOptions:@{MKLaunchOptionsDirectionsModeKey: MKLaunchOptionsDirectionsModeWalking}];
}
- (void)rebuildAtlas {
 bool crowd = _link.crowdOn && !_link.crowd.empty();
 [_atlasBuilder buildInto:&_atlas hot:_selected crowd:crowd ? &_link.crowd : nullptr names:crowd ? &_crowd.named : nullptr];
 _atlasCrowdVer = _link.crowdVersion;
}

// ---------------- 推荐游线（左侧「路线」） ----------------
- (void)importPlan {
 UIAlertController *a=[UIAlertController alertControllerWithTitle:@"导入行程" message:@"粘贴网页导出文件末尾的 YL1 行。导入后将显示计划时间，仍需手动前往下一站。" preferredStyle:UIAlertControllerStyleAlert];
 [a addTextFieldWithConfigurationHandler:^(UITextField *f){ f.placeholder=@"YL1 …"; f.autocorrectionType=UITextAutocorrectionTypeNo; }];
 __weak UIAlertController *dialog=a;
 if(_webPlan) [a addAction:[UIAlertAction actionWithTitle:@"清除已导入行程" style:UIAlertActionStyleDestructive handler:^(UIAlertAction *action){
  self->_webPlan=nil;
  [NSUserDefaults.standardUserDefaults removeObjectForKey:@"YLPlan1"];
  [self refreshPlanLabels];
 }]];
 [a addAction:[UIAlertAction actionWithTitle:@"取消" style:UIAlertActionStyleCancel handler:nil]];
 [a addAction:[UIAlertAction actionWithTitle:@"导入" style:UIAlertActionStyleDefault handler:^(UIAlertAction *action){
  for(int i=0;i<int(self->_places.routes.size());i++){
   auto& route=self->_places.routes[i];
   NSMutableArray *names=[NSMutableArray array];
   for(int k:route.stops) [names addObject:self->_places.spots[k].name];
   NSDictionary *plan=YLPlan(dialog.textFields.firstObject.text,route.name,names);
   if(!plan) continue;
   self->_webPlan=plan;
   [NSUserDefaults.standardUserDefaults setObject:dialog.textFields.firstObject.text forKey:@"YLPlan1"];
   [self refreshPlanLabels];
   [self toast:[NSString stringWithFormat:@"%@ 已导入，点开始游览",route.name]];
   return;
  }
  [self toast:@"行程无效或站序与本机不匹配"];
 }]];
 [self presentViewController:a animated:YES completion:nil];
}
- (void)refreshPlanLabels {
 for(int i=0;i<int(_places.routes.size());i++){
  auto& r=_places.routes[i];
  UILabel *label=(UILabel*)[_routeList.arrangedSubviews[i] viewWithTag:801];
  label.text=[_webPlan[@"route"] isEqual:r.name]?[r.name stringByAppendingString:@" · 已导入"]:r.name;
 }
}
- (void)buildRoutes {
 _routes = shadowed([UIView new]); _routes.backgroundColor = st::paper(.98); _routes.layer.cornerRadius = 16; _routes.hidden = YES;
 _routes.translatesAutoresizingMaskIntoConstraints = NO; [self.view addSubview:_routes];
 UILabel* t = [UILabel new]; t.text = @"推荐游线"; t.font = st::song(18); t.textColor = st::umber(); t.translatesAutoresizingMaskIntoConstraints = NO;
 UIButton* close = [UIButton systemButtonWithImage:[UIImage systemImageNamed:@"xmark.circle.fill"] target:self action:@selector(closeRoutes)];
 close.tintColor = st::hex(0xb9ad95); close.translatesAutoresizingMaskIntoConstraints = NO;
 _routeList = [UIStackView new]; _routeList.axis = UILayoutConstraintAxisVertical; _routeList.spacing = 10; _routeList.translatesAutoresizingMaskIntoConstraints = NO;
 UIButton *load=pillButton(@"导入行程",nil,st::olive(),UIColor.whiteColor,12);
 load.translatesAutoresizingMaskIntoConstraints=NO;
 [load addTarget:self action:@selector(importPlan) forControlEvents:UIControlEventTouchUpInside];
 for (UIView* v in @[t, load, close, _routeList]) [_routes addSubview:v];
 for (int i = 0; i < int(_places.routes.size()); i++) {
  auto& r = _places.routes[i];
  UIView* row = [UIView new]; row.backgroundColor = st::cream(); row.layer.cornerRadius = 10;
  UILabel* n = [UILabel new]; n.font = st::song(16); n.textColor = st::umber(); n.text = r.name; n.tag=801;
  UILabel* s = [UILabel new]; s.font = [UIFont systemFontOfSize:11.5]; s.textColor = st::hex(0x7d6c4c); s.numberOfLines = 2;
  NSMutableArray* names = [NSMutableArray array];
  for (int k : r.stops) [names addObject:_places.spots[k].name];
  NSDictionary *saved=YLPlan([NSUserDefaults.standardUserDefaults stringForKey:@"YLPlan1"],r.name,names);
  if(saved){ _webPlan=saved; n.text=[r.name stringByAppendingString:@" · 已导入"]; }
  s.text = [NSString stringWithFormat:@"%zu 站 · %.1f 公里 · 步行约 %.0f 分钟\n%@", r.stops.size(), r.meters / 1000, r.meters / 1.2 / 60, [names componentsJoinedByString:@" → "]];
  UIButton* show = pillButton(@"看路线", nil, st::cream(), st::olive(), 12); show.tag = i; show.layer.borderColor = st::olive(.5).CGColor; show.layer.borderWidth = 1; show.layer.cornerRadius = 15;
  [show addTarget:self action:@selector(tapPreview:) forControlEvents:UIControlEventTouchUpInside];
  UIButton* go = pillButton(@"开始游览", @"figure.walk", st::olive(), UIColor.whiteColor, 12); go.tag = i;
  [go addTarget:self action:@selector(tapStartRoute:) forControlEvents:UIControlEventTouchUpInside];
  for (UIView* v in @[n, s, show, go]) { v.translatesAutoresizingMaskIntoConstraints = NO; [row addSubview:v]; }
  [NSLayoutConstraint activateConstraints:@[
   [n.topAnchor constraintEqualToAnchor:row.topAnchor constant:10], [n.leadingAnchor constraintEqualToAnchor:row.leadingAnchor constant:12],
   [s.topAnchor constraintEqualToAnchor:n.bottomAnchor constant:3], [s.leadingAnchor constraintEqualToAnchor:n.leadingAnchor], [s.trailingAnchor constraintEqualToAnchor:row.trailingAnchor constant:-12],
   [go.topAnchor constraintEqualToAnchor:s.bottomAnchor constant:8], [go.trailingAnchor constraintEqualToAnchor:row.trailingAnchor constant:-12], [go.bottomAnchor constraintEqualToAnchor:row.bottomAnchor constant:-10],
   [show.centerYAnchor constraintEqualToAnchor:go.centerYAnchor], [show.trailingAnchor constraintEqualToAnchor:go.leadingAnchor constant:-8],
  ]];
  [_routeList addArrangedSubview:row];
 }
 [NSLayoutConstraint activateConstraints:@[
  [_routes.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor], [_routes.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor],
  [_routes.bottomAnchor constraintEqualToAnchor:self.view.bottomAnchor],
  [t.topAnchor constraintEqualToAnchor:_routes.topAnchor constant:16], [t.leadingAnchor constraintEqualToAnchor:_routes.leadingAnchor constant:16],
  [load.centerYAnchor constraintEqualToAnchor:t.centerYAnchor], [load.trailingAnchor constraintEqualToAnchor:close.leadingAnchor constant:-15],
  [close.centerYAnchor constraintEqualToAnchor:t.centerYAnchor], [close.trailingAnchor constraintEqualToAnchor:_routes.trailingAnchor constant:-12],
  [_routeList.topAnchor constraintEqualToAnchor:t.bottomAnchor constant:12], [_routeList.leadingAnchor constraintEqualToAnchor:_routes.leadingAnchor constant:12],
  [_routeList.trailingAnchor constraintEqualToAnchor:_routes.trailingAnchor constant:-12],
  [_routeList.bottomAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.bottomAnchor constant:-10],
 ]];
}
- (void)chooseNavigation {
 [self stopMotion];
 UIAlertController* a=[UIAlertController alertControllerWithTitle:@"步行导航" message:[self waitingForGPS]?[self gpsHint]:_gpsInPark?@"从当前 GPS 位置出发，优先走主干道。":@"将从模拟位置出发。可在左上角切换定位模式。" preferredStyle:UIAlertControllerStyleActionSheet];
 [a addAction:[UIAlertAction actionWithTitle:@"选择目的地" style:UIAlertActionStyleDefault handler:^(UIAlertAction* x){ self->_card.hidden=YES; self->_sheet.hidden=NO; [self setSheet:2 animated:YES]; }]];
 [a addAction:[UIAlertAction actionWithTitle:@"按推荐路线逐站导航" style:UIAlertActionStyleDefault handler:^(UIAlertAction* x){[self openRoutes];}]];
 [a addAction:[UIAlertAction actionWithTitle:@"取消" style:UIAlertActionStyleCancel handler:nil]];
 a.popoverPresentationController.sourceView=[self.view viewWithTag:77];
 [self presentViewController:a animated:YES completion:nil];
}
- (void)openRoutes { _routes.hidden = NO; _sheet.hidden = YES; _card.hidden = YES; [self.view viewWithTag:77].hidden = YES; }
- (void)closeRoutes {
 _routes.hidden = YES; _sheet.hidden = NO; [self.view viewWithTag:77].hidden = NO;
 if (!_nav.navigating) { _link.route.clear(); _link.routeVersion++; }
}
- (void)tapPreview:(UIButton*)b { [self previewRoute:int(b.tag)]; }
- (void)previewRoute:(int)i {
 if (i < 0 || i >= int(_places.routes.size())) return;
 auto& r = _places.routes[i];
 _link.route = r.line; _link.routeVersion++; _link.routeDone = 0;
 simd_float2 lo{1e9, 1e9}, hi{-1e9, -1e9}; for (auto q : r.line) { lo = simd_min(lo, q); hi = simd_max(hi, q); }
 simd_float2 c = (lo + hi) * .5f;
 [self stopMotion]; _cam.flyTo(c, GuideKind::Overview, r.name.UTF8String, false);
}
- (void)tapStartRoute:(UIButton*)b {
 if([self waitingForGPS]){[self toast:[self gpsHint]]; return;}
 _routeActive = int(b.tag); _routeStop = 0;
 auto& r = _places.routes[_routeActive];
 // 从离我最近的一站开始
 double best = 1e18;
 for (int k = 0; k < int(r.stops.size()); k++) { double m = [self metersTo:r.stops[k]]; if (m >= 0 && m < best) { best = m; _routeStop = k; } }
 _routes.hidden = YES;
 _simMe = _hasMe && _gpsInPark ? _link.me : _simMe;
 [self goRouteStop];
}

// ---------------- 自动游览 ----------------
// 开发阶段人不在景区：选一条游线，从游线起点用模拟定位自动走——全景 → 路线全览 → 逐站步行导航（语音、转向、镜头都和真导航一样）→ 到站环绕 → 下一站；
// 走完一条换下一条，一直循环。右下「游览 3×」改快慢，「结束」退出。演示时不接真 GPS。
- (void)tapDemo { [self stopMotion];
 if (_places.routes.empty()) { [self toast:@"没有游线可演示"]; return; }
 UIAlertController* a = [UIAlertController alertControllerWithTitle:@"自动游览" message:@"不在园区也能看：沿游线自动步行导航，到站自动讲解下一站" preferredStyle:UIAlertControllerStyleActionSheet];
 [a addAction:[UIAlertAction actionWithTitle:@"自由游览 · 返回全景" style:UIAlertActionStyleDefault handler:^(UIAlertAction* x){[self overview];[self setSheet:0 animated:YES];}]];
 a.popoverPresentationController.sourceView=[self.view viewWithTag:77];
 for (int i = 0; i < int(_places.routes.size()); i++) {
  auto& r = _places.routes[i];
  [a addAction:[UIAlertAction actionWithTitle:[NSString stringWithFormat:@"%@（%zu 站 · %.0f 米）", r.name, r.stops.size(), r.meters] style:UIAlertActionStyleDefault handler:^(UIAlertAction*) { [self startDemo:i]; }]];
 }
 [a addAction:[UIAlertAction actionWithTitle:@"取消" style:UIAlertActionStyleCancel handler:nil]];
 [self presentViewController:a animated:YES completion:nil];
}
- (void)startDemo:(int)ri { [self stopMotion];
 if (ri < 0 || ri >= int(_places.routes.size())) return;
 auto& r = _places.routes[ri];
 if (r.stops.empty() || r.line.empty()) return;
 if (_nav.navigating) { _nav.stop(); _banner.hidden = YES; _navBar.hidden = YES; _homeTitle.hidden=NO; }
 if (!_demo) { _beforeDemo=_simMe; _demoCrowdWas = _link.crowdOn; if (!_link.crowdOn) [self toggleCrowd]; if (_demoSpeed <= 0) _demoSpeed = [NSUserDefaults.standardUserDefaults floatForKey:@"YLDemoSpeed"] ?: 3; }   // -YLDemoSpeed 10 调试用
 _gpsInPark=NO;_nav.gpsLive=false; _demo = YES; [self refreshMode]; [self syncLocation]; int gen = ++_demoGen; _demoArrivedAt = 0;
 _nav.speed = 1.35 / gn::MeterPerUnit * _demoSpeed;
 _routeActive = ri; _routeStop = 0;
 _simMe = r.line.front(); _link.me = _simMe; _link.meOn = true; _hasMe = YES;
 _card.hidden = YES; _sheet.hidden = YES; _routes.hidden = YES; [self.view viewWithTag:77].hidden = YES;
 [self showDemoChip];
 [self toast:[NSString stringWithFormat:@"演示：%@", r.name]];
 [self speak:[NSString stringWithFormat:@"自动游览，带您游览%@，共%zu站", r.name, r.stops.size()]];
 // 先高空看全园，再看这条游线，然后从第一站开始走
 _link.follow = false; _cam.flyTo(simd_make_float2(-15, 37), GuideKind::Overview, "园区全景", false);
 dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC * 7 / 2), dispatch_get_main_queue(), ^{ if (self->_demo && self->_demoGen == gen) [self previewRoute:ri]; });
 dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC * 8), dispatch_get_main_queue(), ^{
  if (!self->_demo || self->_demoGen != gen) return;
  [self goRouteStop];
 });
}
// 游线去当前站：已经站在这一站（20 m 内，比如从北门开始的游线第一站就是北门、稻田餐厅和农家小院挨着）就跳到下一站——
// 原来直接对自己所在的点寻路，起终点重合找不到路，提示「没找到园内步行路线」后停在原地
- (void)goRouteStop {
 if (_routeActive < 0) return;
 if([self waitingForGPS]){[self toast:[self gpsHint]];return;}
 auto& r = _places.routes[_routeActive];
 simd_float2 me = _hasMe && _gpsInPark && !_demo ? _link.me : _simMe;
 while (_routeStop < int(r.stops.size())) {
  auto w = _places.spots[r.stops[_routeStop]].world;
  if (simd_length(simd_make_double2(w.x - me.x, w.y - me.y)) * gn::MeterPerUnit > 20) break;
  _routeStop++;
 }
 if (_routeStop >= int(r.stops.size())) {
  if (_demo) { [self toast:@"这条游线走完了，换下一条"]; [self startDemo:(_routeActive + 1) % int(_places.routes.size())]; return; }
  [self toast:@"游线已走完"]; [self endNav]; return;
 }
 int before = _routeStop;
 [self goTo:r.stops[_routeStop]];
 if (!_nav.navigating || _nav.targetName != std::string(_places.spots[r.stops[before]].name.UTF8String)) { _routeStop++; [self goRouteStop]; }   // 这一站找不到路：跳过
}
// 游线逐段检查：每一站到下一站用同一套寻路，记下找不到路、绕远（路程 / 直线 > 2.2）、终点离站点 > 15 m 的段
- (void)auditTours {
 for (auto& r : _places.routes) {
  printf("游线 %s：%zu 站，%.0f m\n", r.name.UTF8String, r.stops.size(), r.meters);
  simd_double2 at = r.line.empty() ? _places.spots[r.stops[0]].world : simd_make_double2(r.line.front().x, r.line.front().y);
  for (size_t i = 0; i < r.stops.size(); i++) {
   auto& p = _places.spots[r.stops[i]];
   double straight = simd_length(p.world - at) * gn::MeterPerUnit;
   if (straight < 20) { at = p.world; continue; }
   auto seg = _nav.plan(at, p.world);
   double L = 0; for (size_t k = 1; k < seg.size(); k++) L += simd_length(seg[k] - seg[k - 1]) * gn::MeterPerUnit;
   double gap = seg.empty() ? -1 : simd_length(simd_make_double2(seg.back().x, seg.back().y) - p.world) * gn::MeterPerUnit;
   const char* bad = seg.size() < 2 ? "找不到路" : L / std::max(straight, 1.) > 2.2 ? "绕远（多为隔水要过桥）" : gap > 15 ? "终点离站点远" : "";
   printf("  %s%2zu %-8s 直线 %4.0f m 路程 %4.0f m（%.1f 倍）终点差 %3.0f m%s%s\n", *bad ? "✗" : " ", i, p.name.UTF8String, straight, L, L / std::max(straight, 1.), gap, *bad ? "  ← " : "", bad);
   at = seg.size() >= 2 ? simd_make_double2(seg.back().x, seg.back().y) : p.world;
  }
 }
 fflush(stdout);
}
- (void)stopDemo {
 _demo = NO; _demoGen++; _simMe=_beforeDemo; _hasMe=NO; [self refreshMode]; [self syncLocation]; _demoArrivedAt = 0;
 _nav.speed = 1.35 / gn::MeterPerUnit * 3;
 if (_link.crowdOn != _demoCrowdWas) [self toggleCrowd];
 _demoChip.hidden = YES; [self.view viewWithTag:78].hidden = YES;
 _sheet.hidden = NO; [self.view viewWithTag:77].hidden = NO;
 if (!_nav.navigating) { _link.route.clear(); _link.routeVersion++; }
 [self toast:@"已退出游览"];
}
- (void)showDemoChip {
 if (!_demoChip) {
  _demoChip = pillButton(@"游览 3×", @"play.fill", st::ochre(), UIColor.whiteColor, 13);
  [_demoChip addTarget:self action:@selector(cycleDemoSpeed) forControlEvents:UIControlEventTouchUpInside];
  _demoChip.translatesAutoresizingMaskIntoConstraints = NO; shadowed(_demoChip); [self.view addSubview:_demoChip];
  UIButton* stop = pillButton(@"退出游览", @"stop.fill", st::cinnabar(), UIColor.whiteColor, 13);
  [stop addTarget:self action:@selector(endNav) forControlEvents:UIControlEventTouchUpInside];
  stop.translatesAutoresizingMaskIntoConstraints = NO; stop.tag = 78; shadowed(stop); [self.view addSubview:stop];
  [NSLayoutConstraint activateConstraints:@[
   [_demoChip.trailingAnchor constraintEqualToAnchor:_navBar.trailingAnchor], [_demoChip.bottomAnchor constraintEqualToAnchor:_navBar.topAnchor constant:-8], [_demoChip.heightAnchor constraintEqualToConstant:34],
   [stop.trailingAnchor constraintEqualToAnchor:_demoChip.leadingAnchor constant:-8], [stop.centerYAnchor constraintEqualToAnchor:_demoChip.centerYAnchor], [stop.heightAnchor constraintEqualToConstant:34],
  ]];
 }
 _demoChip.hidden = NO; [self.view viewWithTag:78].hidden = NO;
 [_demoChip setTitle:[NSString stringWithFormat:@"游览 %.0f×", _demoSpeed] forState:UIControlStateNormal];
}
// 步行速度倍数：1×（真实步速）/ 3× / 6× / 10×
- (void)cycleDemoSpeed {
 _demoSpeed = _demoSpeed < 2 ? 3 : _demoSpeed < 4 ? 6 : _demoSpeed < 8 ? 10 : 1;
 _nav.speed = 1.35 / gn::MeterPerUnit * _demoSpeed;
 [self showDemoChip];
}

// ---------------- 导航 ----------------
- (void)buildNav {
 _banner = shadowed([UIView new]); _banner.backgroundColor = [st::umber() colorWithAlphaComponent:.94]; _banner.layer.cornerRadius = 16;
 _banner.translatesAutoresizingMaskIntoConstraints = NO; _banner.hidden = YES; [self.view addSubview:_banner];
 _bannerIcon = [UIImageView new]; _bannerIcon.tintColor = UIColor.whiteColor; _bannerIcon.contentMode = UIViewContentModeScaleAspectFit;
 _bannerMain = [UILabel new]; _bannerMain.font = [UIFont systemFontOfSize:22 weight:UIFontWeightBold]; _bannerMain.textColor = UIColor.whiteColor; _bannerMain.adjustsFontSizeToFitWidth = YES;
 _bannerSub = [UILabel new]; _bannerSub.font = st::song(14); _bannerSub.textColor = st::cream(.85);
 for (UIView* v in @[_bannerIcon, _bannerMain, _bannerSub]) { v.translatesAutoresizingMaskIntoConstraints = NO; [_banner addSubview:v]; }
 _navBar = shadowed([UIView new]); _navBar.backgroundColor = st::cream(); _navBar.layer.cornerRadius = 16; _navBar.translatesAutoresizingMaskIntoConstraints = NO; _navBar.hidden = YES;
 [self.view addSubview:_navBar];
 _navMode=[self modeButton]; [_navBar addSubview:_navMode];
 _navMain = [UILabel new]; _navMain.adjustsFontSizeToFitWidth=YES; _navMain.minimumScaleFactor=.63; _navMain.font = [UIFont monospacedDigitSystemFontOfSize:20 weight:UIFontWeightBold]; _navMain.textColor = st::umber();
 _navSub = [UILabel new]; _navSub.adjustsFontSizeToFitWidth=YES; _navSub.minimumScaleFactor=.83; _navSub.font = [UIFont systemFontOfSize:12 weight:UIFontWeightMedium]; _navSub.textColor = st::olive();
 _navEnd = pillButton(@"结束", nil, st::cinnabar(), UIColor.whiteColor, 14); [_navEnd addTarget:self action:@selector(endNav) forControlEvents:UIControlEventTouchUpInside];
 _navFollow = pillButton(@"跟随", @"location.north.line.fill", st::olive(), UIColor.whiteColor, 13); [_navFollow addTarget:self action:@selector(refollow) forControlEvents:UIControlEventTouchUpInside];
 _navNext = pillButton(@"下一站", nil, st::ochre(), UIColor.whiteColor, 13); [_navNext addTarget:self action:@selector(nextStop) forControlEvents:UIControlEventTouchUpInside]; _navNext.hidden = YES;
 UIButton* full = pillButton(@"全览", @"map", st::cream(), st::olive(), 13); [full addTarget:self action:@selector(routeOverview) forControlEvents:UIControlEventTouchUpInside];
 full.layer.borderColor = st::olive(.5).CGColor; full.layer.borderWidth = 1; full.layer.cornerRadius = 15;
 _navView = pillButton(@"第一人称", nil, st::cream(), st::olive(), 13); [_navView addTarget:self action:@selector(cycleView) forControlEvents:UIControlEventTouchUpInside];
 { UIButtonConfiguration* c = _navView.configuration; c.contentInsets = NSDirectionalEdgeInsetsMake(4, 2, 4, 2); c.titleLineBreakMode = NSLineBreakByClipping; _navView.configuration = c; }
 _navView.layer.borderColor = st::olive(.5).CGColor; _navView.layer.borderWidth = 1; _navView.layer.cornerRadius = 15;
 UIStackView* btns = [[UIStackView alloc] initWithArrangedSubviews:@[full, _navView, _navFollow, _navNext, _navEnd]]; btns.spacing = 8; btns.distribution = UIStackViewDistributionFillEqually; btns.translatesAutoresizingMaskIntoConstraints = NO;
 for (UIView* v in @[_navMain, _navSub, btns]) { v.translatesAutoresizingMaskIntoConstraints = NO; [_navBar addSubview:v]; }
 UILayoutGuide* safe = self.view.safeAreaLayoutGuide;
 [NSLayoutConstraint activateConstraints:@[
  [_banner.topAnchor constraintEqualToAnchor:safe.topAnchor constant:6], [_banner.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:10],
  [_banner.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-62],
  [_bannerIcon.leadingAnchor constraintEqualToAnchor:_banner.leadingAnchor constant:14], [_bannerIcon.centerYAnchor constraintEqualToAnchor:_banner.centerYAnchor],
  [_bannerIcon.widthAnchor constraintEqualToConstant:38], [_bannerIcon.heightAnchor constraintEqualToConstant:38],
  [_bannerMain.leadingAnchor constraintEqualToAnchor:_bannerIcon.trailingAnchor constant:12], [_bannerMain.topAnchor constraintEqualToAnchor:_banner.topAnchor constant:12],
  [_bannerMain.trailingAnchor constraintEqualToAnchor:_banner.trailingAnchor constant:-12],
  [_bannerSub.leadingAnchor constraintEqualToAnchor:_bannerMain.leadingAnchor], [_bannerSub.topAnchor constraintEqualToAnchor:_bannerMain.bottomAnchor constant:2],
  [_bannerSub.trailingAnchor constraintEqualToAnchor:_banner.trailingAnchor constant:-12], [_bannerSub.bottomAnchor constraintEqualToAnchor:_banner.bottomAnchor constant:-12],
  [_navBar.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor constant:10], [_navBar.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor constant:-10],
  [_navBar.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor constant:-6],
  [_navMode.trailingAnchor constraintEqualToAnchor:_navBar.trailingAnchor constant:-12],
  [_navMode.centerYAnchor constraintEqualToAnchor:_navMain.centerYAnchor constant:4],
  [_navMain.trailingAnchor constraintLessThanOrEqualToAnchor:_navMode.leadingAnchor constant:-4],
 [_navMain.topAnchor constraintEqualToAnchor:_navBar.topAnchor constant:12], [_navMain.leadingAnchor constraintEqualToAnchor:_navBar.leadingAnchor constant:16],
  [_navSub.topAnchor constraintEqualToAnchor:_navMain.bottomAnchor constant:2], [_navSub.leadingAnchor constraintEqualToAnchor:_navMain.leadingAnchor],
  [_navSub.trailingAnchor constraintEqualToAnchor:_navMode.leadingAnchor constant:-4],
  [btns.topAnchor constraintEqualToAnchor:_navSub.bottomAnchor constant:10], [btns.trailingAnchor constraintEqualToAnchor:_navBar.trailingAnchor constant:-12], [btns.leadingAnchor constraintEqualToAnchor:_navBar.leadingAnchor constant:12], [btns.heightAnchor constraintEqualToConstant:36],
  [btns.bottomAnchor constraintEqualToAnchor:_navBar.bottomAnchor constant:-12],
 ]];
}
// 「到这去」：园内 3D 步行导航（A* 沿园路），起点是当前定位；不在园内时用模拟位置（北门）按步行速度走
- (void)goTo:(int)spot { [self stopMotion];
 if (spot < 0) return;
 if([self waitingForGPS]){[self toast:[self gpsHint]];return;}
 auto& p = _places.spots[spot];
 simd_double2 from = _hasMe && _gpsInPark && !_demo ? simd_make_double2(_link.me.x, _link.me.y) : simd_make_double2(_simMe.x, _simMe.y);
 bool sim = _demo || !(_hasMe && _gpsInPark);
 if (_demo) from = simd_make_double2(_simMe.x, _simMe.y);
 if (!_nav.navigate(from, p.world, p.name.UTF8String, sim)) { NSLog(@"没找到路线：%@（起点 %.1f,%.1f）", p.name, from.x, from.y); [self toast:@"没找到园内步行路线"]; return; }
 _cam.resetGlance(); _wasArrived=NO; _hasMe = true;
 _selected = spot; [self rebuildAtlas];
 _card.hidden = YES; _sheet.hidden = YES; _routes.hidden = YES; [self.view viewWithTag:77].hidden = YES;
 _banner.hidden = NO; _navBar.hidden = NO; _homeTitle.hidden=YES; [self refreshMode];
 _navNext.hidden = _routeActive < 0;
 _spokenTurn = -1; _spokenStage = 0;
 [self updateFollowButton];
 [self speak:[NSString stringWithFormat:@"开始导航，前往%@%@，全程约%.0f米", p.name, _nav.endGapMeters()>15?@"附近园路":@"", _nav.remainingMeters()]];
 [self updateNavUI];
}
- (void)endNav { [self stopMotion];
 if (_demo) [self stopDemo];
 [_voice stopSpeakingAtBoundary:AVSpeechBoundaryImmediate]; _nav.stop(); _routeActive = -1; _wasArrived=NO; [self refreshMode];
 _banner.hidden = YES; _navBar.hidden = YES; _homeTitle.hidden=NO; _sheet.hidden = NO; [self.view viewWithTag:77].hidden = NO;
 _cam.take(); _cam.syncFromPose();
}
- (void)refollow { [self stopMotion]; _cam.resetGlance(); _link.follow = true; [self updateFollowButton]; }
- (void)updateFollowButton { _navFollow.hidden = _link.follow || !_nav.navigating || _nav.arrived; _navView.hidden = !_link.follow || !_nav.navigating || _nav.arrived; [self updateViewButton]; }
// 导航镜头四档：第一人称（默认）/ 贴近 / 标准 / 抬高（捏合也能连续调）
- (void)cycleView { [self stopMotion]; _cam.cycleFollow(); [self updateViewButton]; }
- (void)updateViewButton { static NSString* names[4] = {@"第一人称", @"贴近", @"标准", @"抬高"}; [_navView setTitle:names[std::clamp(_cam.followPreset(), 0, 3)] forState:UIControlStateNormal]; }
- (void)routeOverview { [self stopMotion];
 if (_link.route.empty()) return;
 _link.follow = false; [self updateFollowButton];
 simd_float2 lo{1e9, 1e9}, hi{-1e9, -1e9}; for (auto q : _link.route) { lo = simd_min(lo, q); hi = simd_max(hi, q); }
 _cam.flyTo((lo + hi) * .5f, GuideKind::Overview, "路线全览", false);
}
- (void)nextStop {
 if (_routeActive < 0) return;
 if([self waitingForGPS]){[self toast:[self gpsHint]];return;}
 auto& r = _places.routes[_routeActive];
 (void)r; ++_routeStop;
 _simMe = _link.me;
 [self goRouteStop];
}
- (void)speak:(NSString*)s {
 if (!_voiceOn) return;
 AVSpeechUtterance* u = [AVSpeechUtterance speechUtteranceWithString:s];
 u.voice = [AVSpeechSynthesisVoice voiceWithLanguage:@"zh-CN"]; u.rate = .52;
 [_voice stopSpeakingAtBoundary:AVSpeechBoundaryWord]; [_voice speakUtterance:u];
}
static NSString* turnSymbol(int t) {
 switch (t) { case -2: return @"arrow.uturn.left"; case -1: return @"arrow.turn.up.left"; case 1: return @"arrow.turn.up.right"; case 2: return @"arrow.uturn.right"; case 9: return @"mappin.circle.fill"; default: return @"arrow.up"; }
}
- (void)updateNavUI {
 if (!_nav.navigating) return;
 if (_nav.arrived) {
  _bannerIcon.image = [UIImage systemImageNamed:@"flag.checkered"];
  _bannerMain.text = _nav.endGapMeters()>15?@"已到附近园路":[NSString stringWithFormat:@"已到达 %@", @(_nav.targetName.c_str())];
  NSString *next=@"点「下一站」继续游线";
  if(_routeActive>=0 && [_webPlan[@"route"] isEqual:_places.routes[_routeActive].name] && (NSUInteger)_routeStop < [_webPlan[@"stay"] count])
   next=YLStop(_webPlan,_routeStop);
  _bannerSub.text = _nav.endGapMeters()>15?[NSString stringWithFormat:@"距景点标记约 %.0f 米，请看现场指引",_nav.endGapMeters()]:_routeActive >= 0 ? next : @"导航结束，可以看看周围";
  _navMain.text = _nav.endGapMeters()>15?@"已到附近":@"已到达"; _navSub.text = _nav.simulated ? @"模拟步行 · 非实时定位" : @"GPS 定位";
  [self updateFollowButton];
  return;
 }
 double m; int turn;
 if (!_nav.simulated&&!_nav.gpsLive){_bannerIcon.image=[UIImage systemImageNamed:@"location.slash"];_navMain.text=@"等待园内定位";_bannerMain.text=@"等待定位恢复";_bannerSub.text=@"导航已暂停，请留意现场指引";_navSub.text=[self gpsHint];return;}
 if (_nav.nextTurn(&m, &turn)) {
  _bannerIcon.image = [UIImage systemImageNamed:turnSymbol(turn)];
  _bannerMain.text = turn == 9 ? [NSString stringWithFormat:@"%.0f 米后到达", m] : [NSString stringWithFormat:@"%.0f 米后%@", m, turnWord(turn)];
  // 语音：每个转向在 30 米内提示一次，8 米内再提示一次
  int idx = 0; for (auto& t : _nav.turns) { if (t.at > _nav.walked) break; idx++; }
  if (idx != _spokenTurn) { _spokenTurn = idx; _spokenStage = 0; }
  if (m < 30 && _spokenStage < 1) { _spokenStage = 1; [self speak:turn == 9 ? [NSString stringWithFormat:@"前方%.0f米到达%@%@", m, @(_nav.targetName.c_str()), _nav.endGapMeters()>15?@"附近园路":@""] : [NSString stringWithFormat:@"前方%.0f米%@", m, turnWord(turn)]]; }
  else if (m < 8 && _spokenStage < 2 && turn != 9) { _spokenStage = 2; [self speak:turnWord(turn)]; }
 }
 _bannerSub.text = [NSString stringWithFormat:@"前往 %@%@", @(_nav.targetName.c_str()), _nav.endGapMeters()>15?@"附近园路":@""];
 _navMain.text = [NSString stringWithFormat:@"剩余 %.0f 米 · 约 %d 分钟", _nav.remainingMeters(), _nav.minutesLeft()];
 NSString* src = _nav.simulated ? @"模拟步行 · 非实时定位" : !_nav.gpsLive ? @"定位暂停 · 请留意现场指引" : [NSString stringWithFormat:@"GPS ±%.0f m · 偏离 15 米重算%@", _nav.gpsAcc * gn::MeterPerUnit, _nav.reroutes ? [NSString stringWithFormat:@"（已重算 %d 次）", _nav.reroutes] : @""];
 _navSub.text = src;
 // 复核中标出的路面断点。按实际路线累计距离提示，避免把地图推断误报成已验证的步行道。
 for(size_t k=std::lower_bound(_nav.cum.begin(),_nav.cum.end(),float(_nav.walked))-_nav.cum.begin();k<_nav.route.size()&&_nav.cum[k]<_nav.walked+32;k++){
  for(simd_float2 q:{simd_float2{-308,-140},simd_float2{133,-8},simd_float2{143,-5},simd_float2{39,42},simd_float2{-78,-185}}){
   if(simd_length(_nav.route[k]-q)<4.f){_bannerSub.text=@"前方路面待核实，请以现场标识为准";return;}
  }
 }
}

#include "PositionMode.inc"

// ---------------- 定位（Core Location） ----------------
- (void)locationManagerDidChangeAuthorization:(CLLocationManager*)m {
 [self syncLocation];
}
- (void)locationManager:(CLLocationManager*)m didUpdateLocations:(NSArray<CLLocation*>*)locs {
 CLLocation* l = locs.lastObject;
 if (!l || l.horizontalAccuracy > 25 || fabs(l.timestamp.timeIntervalSinceNow)>10 || l.horizontalAccuracy < 0 || !CLLocationCoordinate2DIsValid(l.coordinate) || !_places.geo || _demo || _positionMode==PositionMode::Sim) return;   // 演示时不接真定位
 auto w = _places.wgsToWorld(simd_make_double2(l.coordinate.longitude, l.coordinate.latitude));
 auto at=_nav.cell(w); bool inPark=_nav.grid.snapXY(at,4,int(24/_nav.cellWorld()));
 if (!inPark) { if (_gpsInPark) [self invalidateGPS:@"已离开园路，暂停 GPS 跟随"]; return; }
 if (!_gpsInPark) {
  [self toast:@"已在园区内，使用 GPS 定位"];
  // 真实起点可能远离模拟路线，重新规划以免沿用已模拟的进度。
  if(_nav.navigating && !_nav.arrived) {
   auto target=_nav.target; auto name=_nav.targetName;
   if(!_nav.navigate(w,simd_make_double2(target.x,target.y),name,false)){
    [self endNav]; [self toast:@"无法从当前位置接续，请重新导航"];
   }else{
    _spokenTurn=-1; _spokenStage=0; _cam.resetGlance();
    _link.me=simd_make_float2(w.x,w.y); [self updateFollowButton];
   }
  }
 }
 _gpsInPark = YES; _hasMe = YES; _lastGPS = CACurrentMediaTime();
 _nav.applyGPS(l.coordinate.longitude, l.coordinate.latitude, l.horizontalAccuracy, l.course);
}
- (void)locationManager:(CLLocationManager*)m didUpdateHeading:(CLHeading*)h {
 if (!_gpsInPark || _demo || _positionMode==PositionMode::Sim || h.headingAccuracy < 0) return;
 if (l_speedLow(m)) _nav.applyHeading(h.trueHeading >= 0 ? h.trueHeading : h.magneticHeading);
}
static bool l_speedLow(CLLocationManager* m) { return !m.location || m.location.speed < .8; }  // 走动时用航向（course），站着用罗盘
- (void)locationManager:(CLLocationManager*)m didFailWithError:(NSError*)e { NSLog(@"定位失败：%@", e); }

// ---------------- 每帧（渲染线程即主线程） ----------------
- (void)tick:(double)now dt:(float)dt {
 if(_gpsInPark && now-_lastGPS>12)[self invalidateGPS:@"定位过期，等待 GPS 恢复"];
 if(!_free.active&&!_motion&&!(_link.follow&&_nav.navigating))_cam.fovy=52;
 _free.tick(_cam,_park,_nav,dt);
 _nav.tick(now);
 _crowd.stepAgents(now);
 if (_peek && _link.people.size() > 20) {
  _peek = NO;
  auto best = _link.people[0]; float bl = -1;
  for (auto& q : _link.people) {  // 只在已航拍建模的核心区里挑
   bool core = q.xy.x > -202 && q.xy.x < 173 && q.xy.y > -152 && q.xy.y < 226;
   if (core && q.level > bl) { bl = q.level; best = q; }
  }
  _cam.flyTo(best.xy, GuideKind::Close, "看看人群", false);
 }
 // 到达：镜头离开跟随，飞到能看清这个景点的机位，播报一次
 if (_nav.navigating && _nav.arrived && !_wasArrived && _selected >= 0) {
  _link.follow = false;
  auto& p = _places.spots[_selected];
  [self stopMotion]; _cam.flyTo(simd_make_float2(float(p.world.x), float(p.world.y)), GuideKind::Spot, p.name.UTF8String, true);
  [self speak:_nav.endGapMeters()>15?@"已到附近园路，请按现场指引前往景点":[NSString stringWithFormat:@"已到达%@", p.name]];
  [self updateFollowButton];
 }
 if (_demo && _nav.navigating && _nav.arrived && !_wasArrived) _demoArrivedAt = now;
 if (_demo && _nav.navigating && _nav.arrived && _demoArrivedAt > 0 && now - _demoArrivedAt > 8) { _demoArrivedAt = 0; [self nextStop]; }   // 到站环绕看 8 秒，自动去下一站
 _wasArrived = _nav.navigating && _nav.arrived;
 if (!_hasMe && ![self waitingForGPS] && (!_nav.navigating || _nav.simulated)) { _link.me = _simMe; _link.meOn = true; _link.meAccuracy = 3 / 1.062f; _hasMe = YES; }
 if(_startMotion && _loc.authorizationStatus!=kCLAuthorizationStatusNotDetermined && UIApplication.sharedApplication.applicationState==UIApplicationStateActive)[self toggleMotion];
 if(_motion)[self motionTick:now dt:dt];
 else if (_link.follow && _nav.navigating) { double m = 0; int turn = 0; _cam.followTo(_link.me, _link.meHeading, _nav.nextTurn(&m, &turn) ? float(m) : 1e9f, _link.pavement(_link.me)); }   // 带上离下一个路口 / 终点的米数：快到时镜头抬高看清路口
 // 客流：3 秒刷新（接口或模拟）
 if ((_link.crowdOn || _heatSwitch.on) && !_crowdLoading && now - _crowdAt > 3) {
  _crowdAt = now;
  pl::Places* P = &_places;
  auto lookup = [P](NSString* n, simd_float2* at, int* mark) { int i = P->find(n); if (i < 0) return false; *at = simd_make_float2(float(P->spots[i].world.x), float(P->spots[i].world.y)); *mark = i; return true; };
  NSString* url = [NSUserDefaults.standardUserDefaults stringForKey:@"YLCrowdURL"];
  if (url.length) {
   __weak MainViewController* weak = self;
   NSURL *endpoint=[NSURL URLWithString:url];
   if(endpoint){
    _crowdLoading=YES;
    NSURLRequest *req=[NSURLRequest requestWithURL:endpoint cachePolicy:NSURLRequestReloadIgnoringLocalCacheData timeoutInterval:8];
    [[NSURLSession.sharedSession dataTaskWithRequest:req completionHandler:^(NSData* d, NSURLResponse* r, NSError* err) {
     bool ok=!err&&d&&[r isKindOfClass:NSHTTPURLResponse.class]&&((NSHTTPURLResponse*)r).statusCode/100==2;
     id j=ok?[NSJSONSerialization JSONObjectWithData:d options:0 error:nil]:nil;
     dispatch_async(dispatch_get_main_queue(), ^{
      MainViewController* s=weak;if(!s)return;
      s->_crowdLoading=NO;
      if(j&&(s->_link.crowdOn||s->_heatSwitch.on)){
       s->_crowd.source=@"接口"; s->_crowd.apply(j,lookup,&s->_places.wgsToWorld);
      }
     });
    }] resume];
   }
  } else { _crowd.source=@"模拟";_crowd.apply(_crowd.simulate(now),lookup,&_places.wgsToWorld); }
 }
 if(_paperPanel&&_nav.navigating)[self trackPaper];
 if (_link.crowdOn && _atlasCrowdVer != _link.crowdVersion) {
  // 名牌图集只在各处档位变化时重画（人数每 3 秒变，档位很少变）
  std::vector<int> sig; for (auto& c : _link.crowd) { sig.push_back(c.mark); sig.push_back(gn::levelIndex(c.level)); }
  if (sig != _crowdSig) { _crowdSig = sig; [self rebuildAtlas]; } else _atlasCrowdVer = _link.crowdVersion;
  NSDateFormatter* f = [NSDateFormatter new]; f.dateFormat = @"HH:mm";
  _legendNote.text = [NSString stringWithFormat:@"%@数据 · %@ 更新", _crowd.source, [f stringFromDate:_crowd.updated ?: NSDate.date]];
 }
 if (_cam.noteLife > 0 && !_cam.note.empty()) { [self toast:@(_cam.note.c_str())]; _cam.noteLife = 0; }
 if (now - _uiAt > .25) {  // 界面文字 4 Hz 更新
  _uiAt = now; if(_paperPanel)[self updatePaper];
  [self updateNavUI];
  if (!_sheet.hidden && (_tab == pl::Toilet || int(now) % 2 == 0)) { [self sortTab]; for (EntryCell* c in _table.visibleCells) { NSIndexPath* ip = [_table indexPathForCell:c]; if (ip) [_table reloadRowsAtIndexPaths:@[ip] withRowAnimation:UITableViewRowAnimationNone]; } }
  if (!_hud.hidden) {
   RenderStats s = _renderer.stats;
   _hud.text=[NSString stringWithFormat:@" Ultra · 硬件光追  %.1f fps  GPU %.1f ms \n %.2fM 三角面 · %zu 实例 · %.0f MB ",s.fps,s.gpuMs,s.tris/1e6,s.instances,s.footprintMB];
  }
  static double logAt = 0;
  if (now - logAt > 2) {
   logAt = now; RenderStats s = _renderer.stats;
   printf("性能 fps=%.1f frame=%.2fms gpu=%.2fms cpu=%.2fms tris=%.2fM draws=%zu inst=%zu shadow=%.2fM mem=%.0fMB scale=%.1f people=%zu tg3d=%zu nav=%s remain=%.0fm\n", s.fps, s.frameMs, s.gpuMs, s.cpuMs, s.tris / 1e6, s.draws, s.instances, s.shadowTris / 1e6, s.footprintMB, s.scale, s.people, s.puffers3D,
          _nav.navigating ? (_nav.arrived ? "arrived" : "on") : "off", _nav.remainingMeters());
   fflush(stdout);
  }
 }
}
@end
