#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "Runner.hpp"
#include "GuideMap.hpp"
#include "GuideRemote.hpp"
using namespace yl;

static NSString* rootPath;
static NSString* plan;
static int statusCode=0;

static NSTextField* caption(NSView* parent,CGFloat size,NSFontWeight weight){
 auto text=[NSTextField labelWithString:@""];
 text.font=[NSFont systemFontOfSize:size weight:weight];text.textColor=NSColor.whiteColor;
 text.alignment=NSTextAlignmentCenter;text.editable=NO;text.selectable=NO;
 text.maximumNumberOfLines=1;
 text.wantsLayer=YES;
 text.layer.backgroundColor=[NSColor colorWithWhite:.02 alpha:.68].CGColor;
 text.layer.cornerRadius=5;text.layer.masksToBounds=YES;
 [parent addSubview:text];
 return text;
}
@interface LakeView : NSView
{
@public
 Input input;
 CAMetalLayer *_canvas;
 NSTextField *_counter,*_message,*_loading;
 BOOL _locked,_dragging;
 NSPoint _anchor;
 float _aspect;
 CGFloat _distance;
 GMController* _guide;   // 导览地图、场景内地标
}
- (void)pointFree;
- (void)setGameSize:(NSSize)d;
- (void)values:(NSString*)line note:(NSString*)message;
- (void)ready;
- (void)down:(unsigned)k;
@end

@implementation LakeView
- (instancetype)initWithFrame:(NSRect)rect {
 if((self=[super initWithFrame:rect])){
  self.wantsLayer=YES;
  self.layer.backgroundColor=[NSColor colorWithSRGBRed:.044 green:.055 blue:.068 alpha:1].CGColor;
  _aspect=960.f/544.f;
  _canvas=[CAMetalLayer layer];
  _canvas.device=MTLCreateSystemDefaultDevice();
  _canvas.pixelFormat=MTLPixelFormatBGRA8Unorm;
  _canvas.framebufferOnly=NO;
  _canvas.displaySyncEnabled=YES;
  _canvas.maximumDrawableCount=3;
  _canvas.presentsWithTransaction=NO;
  _canvas.allowsNextDrawableTimeout=YES;
  _canvas.autoresizingMask=kCALayerNotSizable;
  auto space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  _canvas.colorspace=space;
  CGColorSpaceRelease(space);
  [self.layer addSublayer:_canvas];
  _loading=caption(self,14,NSFontWeightMedium);
  _loading.stringValue=@"永联农耕园     正在载入实景模型与光照…";
  _loading.layer.backgroundColor=NSColor.clearColor.CGColor;
  _counter=caption(self,12,NSFontWeightRegular);_counter.hidden=YES;
  _message=caption(self,13,NSFontWeightMedium);_message.hidden=YES;
 }
 return self;
}
- (BOOL)acceptsFirstResponder{return YES;}
- (BOOL)isOpaque{return YES;}
- (void)layout {
 [super layout];
 NSSize s=self.bounds.size;
 CGFloat a=_aspect,w=std::min(s.width,s.height*a),h=w/a;
 [CATransaction begin];[CATransaction setDisableActions:YES];
 _canvas.frame=NSMakeRect((s.width-w)*.5,(s.height-h)*.5,w,h);
 [CATransaction commit];
 _loading.frame=NSMakeRect(0,s.height*.5-10,s.width,24);
 CGFloat widest=std::min(636.,s.width-12);
 _counter.frame=NSMakeRect((s.width-widest)*.5,13,widest,21);
 _message.frame=NSMakeRect((s.width-336)*.5,45,336,21);
 [_guide layout];
}
- (void)setGameSize:(NSSize)d {
 _aspect=d.width/d.height;
 [self setNeedsLayout:YES];[self layoutSubtreeIfNeeded];
 [CATransaction begin];[CATransaction setDisableActions:YES];_canvas.drawableSize=d;[CATransaction commit];
}
- (void)values:(NSString*)line note:(NSString*)message {
 _counter.stringValue=line?:@"";_counter.hidden=!line||!input.hud;
 _message.stringValue=message?:@"";_message.hidden=!message.length||!input.hud;
}
- (void)ready{_loading.hidden=YES;}
- (void)pointFree{
 if(_locked){CGAssociateMouseAndMouseCursorPosition(true);[NSCursor unhide];_locked=NO;}
 _dragging=NO;input.reset();
}
- (void)pointLock{
 if(!_locked&&self.window.isKeyWindow&&CGAssociateMouseAndMouseCursorPosition(false)==kCGErrorSuccess){
  _locked=YES;[NSCursor hide];
 }
}
- (void)mouseDown:(NSEvent*)e{
 if(_locked){[self pointFree];return;}
 _anchor=e.locationInWindow;_dragging=YES;_distance=0;
}
- (void)mouseDragged:(NSEvent*)e{
 if(_locked||_dragging){
  _distance+=fabs(e.deltaX)+fabs(e.deltaY);
  if(_locked||_distance>1.3)input.pointer(e.deltaX,e.deltaY);
 }
}
- (void)mouseUp:(NSEvent*)e{
 if(_dragging&&_distance<=1.3){
  if([_guide clickScene:[self convertPoint:e.locationInWindow fromView:nil]]){_dragging=NO;return;}
  [self pointLock];
 }
 _dragging=NO;
}
- (void)rightMouseDown:(NSEvent*)e{[self pointFree];}
- (void)rightMouseDragged:(NSEvent*)e{input.pointer(e.deltaX,e.deltaY);}
- (void)mouseMoved:(NSEvent*)e{
 if(_locked)input.pointer(e.deltaX,e.deltaY);
}
- (void)scrollWheel:(NSEvent*)e{
 float f=e.hasPreciseScrollingDeltas?.035f:.54f;
 input.post((e.modifierFlags&NSEventModifierFlagOption)?Action::Zoom:Action::Speed,std::clamp(f*float(e.scrollingDeltaY),-4.f,4.f));
}
- (void)magnifyWithEvent:(NSEvent*)e{input.post(Action::Zoom,8.f*e.magnification);}

- (void)down:(unsigned)k{
 if((k==kVK_ANSI_Slash||k==kVK_Tab||k==kVK_ANSI_I||k==kVK_ANSI_U||k==kVK_ANSI_N)&&_guide&&_guide->hiddenUI)[_guide setHiddenUI:NO];
 if(k==kVK_ANSI_G||k==kVK_ANSI_R||k==kVK_ANSI_Z||k==kVK_ANSI_X||
   (k>=kVK_ANSI_1&&k<=kVK_ANSI_5)||k==kVK_ANSI_6||k==kVK_ANSI_7||k==kVK_ANSI_8||k==kVK_ANSI_9) input.guide.follow=false;
 switch(k){
  case kVK_Escape:[self pointFree];break;
  case kVK_ANSI_1:input.post(Action::Station,0);break;
  case kVK_ANSI_2:input.post(Action::Station,1);break;
  case kVK_ANSI_3:input.post(Action::Station,2);break;
  case kVK_ANSI_4:input.post(Action::Station,3);break;
  case kVK_ANSI_5:input.post(Action::Station,4);break;
  case kVK_ANSI_6:input.post(Action::Station,5);break;
  case kVK_ANSI_7:input.post(Action::Station,6);break;
  case kVK_ANSI_8:input.post(Action::Station,7);break;
  case kVK_ANSI_9:input.post(Action::Station,8);break;
  case kVK_ANSI_0:input.post(Action::Reset);break;
  case kVK_ANSI_Backslash:if(input.guide.meOn.load()){
   if(input.guide.follow)input.guide.followStyle=(input.guide.followStyle.load()+1)%3;
   input.guide.follow=true;}break;
  case kVK_ANSI_J:input.guide.follow=false;input.post(Action::Board);break;
  case kVK_ANSI_Quote:input.post(Action::Day);break;
  case kVK_ANSI_O:case kVK_ANSI_T:case kVK_ANSI_Y:
   input.guide.follow=false;input.post(Action::FlightGear,k==kVK_ANSI_O?-1:k==kVK_ANSI_Y?1:0);break;
  case kVK_ANSI_F:input.guide.follow=false;input.post(Action::Mode);break;
  case kVK_ANSI_R:input.post(Action::Tour);break;
  case kVK_ANSI_P:input.post(Action::Pause);break;
  case kVK_ANSI_G:input.post(Action::Station,9);break;
  case kVK_ANSI_M:input.post(Action::Machine);break;
  case kVK_ANSI_B:input.guide.follow=false;input.post(Action::Brake);break;
  case kVK_ANSI_V:input.post(Action::Grade);break;
  case kVK_ANSI_LeftBracket:input.post(Action::Size,-1);break;
  case kVK_ANSI_RightBracket:input.post(Action::Size,1);break;
  case kVK_ANSI_Minus:input.post(Action::Speed,-1);break;
  case kVK_ANSI_Equal:input.post(Action::Speed,1);break;
  case kVK_ANSI_Z:input.post(Action::Zoom,1);break;
  case kVK_ANSI_X:input.post(Action::Zoom,-1);break;
  case kVK_ANSI_Comma:input.post(Action::Trim,-.1666667f);break;
  case kVK_ANSI_Period:input.post(Action::Trim,.1666667f);break;
  case kVK_ANSI_Slash:[self pointFree];[_guide toggleStudy];break;
  case kVK_Tab:[self pointFree];[_guide toggle];break;
  case kVK_ANSI_L:[_guide toggleLabels];break;
  case kVK_ANSI_K:[_guide toggleCardTheme];break;
  case kVK_ANSI_U:[_guide toggleCrowd];break;
  case kVK_ANSI_I:[_guide toggleSheet];break;
  case kVK_ANSI_N:[_guide toggleNav];break;
  case kVK_ANSI_H:[_guide setHiddenUI:!_guide->hiddenUI];if(_guide->hiddenUI){input.hud=false;[self values:nil note:nil];}break;
  case kVK_ANSI_Grave:input.hud=!input.hud;if(!input.hud)[self values:nil note:nil];break;
  default:input.button(k,true);break;
 }
}
- (void)keyDown:(NSEvent*)e{
 if(e.modifierFlags&NSEventModifierFlagCommand){[super keyDown:e];return;}
 input.modifiers(e.modifierFlags);
 if(!e.isARepeat)[self down:e.keyCode];
}
- (void)keyUp:(NSEvent*)e{input.button(e.keyCode,false);input.modifiers(e.modifierFlags);}
- (void)flagsChanged:(NSEvent*)e{input.modifiers(e.modifierFlags);}
- (void)cancelOperation:(id)sender {[self pointFree];}
@end

@interface Park : NSObject<NSApplicationDelegate,NSWindowDelegate,NSMenuItemValidation>
@property(nonatomic,strong) NSWindow* window;
@property(nonatomic,strong) LakeView* view;
@property(nonatomic,assign) BOOL exiting;
@property(nonatomic,assign) BOOL stopped;
@end

#include "ShowTour.hpp"
@implementation Park
- (void)moveChoice:(NSSegmentedControl*)sender{
 auto& control=self.view->input;
 NSInteger k=sender.selectedSegment;
 if(k!=5&&k!=6)control.guide.follow=false;
 if(k>=0&&k<3)control.post(Action::FlightGear,float(k-1));
 else if(k==3)control.post(Action::Mode);
 else if(k==4)control.post(Action::Brake);
 else if(k==5)[self.view down:kVK_ANSI_I];
 else if(k==6)[self.view down:kVK_ANSI_N];
 else if(k==7)[self.view down:kVK_ANSI_J];
 else if(k==8)[self.view down:kVK_ANSI_R];
 else if(k==9)[self.view down:kVK_ANSI_Slash];
 [self.window makeFirstResponder:self.view];
}
- (void)save:(id)sender {
 [self.view pointFree];
 auto panel=[NSSavePanel savePanel];panel.allowedContentTypes=@[UTTypePNG];
 NSDateFormatter* fmt=[NSDateFormatter new];fmt.dateFormat=@"yyyyMMdd-HHmmss";
 panel.nameFieldStringValue=[NSString stringWithFormat:@"永联农耕园-%@.png",[fmt stringFromDate:NSDate.date]];
 panel.message=@"存储下一帧实际画面，不含窗口与界面。";
 [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
  if(response==NSModalResponseOK)self.view->input.save(str(panel.URL.path));
 }];
}
- (void)help:(id)sender {
 [self.view pointFree];
 NSAlert* panel=[NSAlert new];panel.messageText=@"永联农耕园   ·   操作";
 panel.informativeText=@"鼠标拖动环顾，单击锁定视线，再次单击或 Esc 释放。方向键也能转向。\n\nW A S D 移动，E 升高，Q 降低，B 刹停。O 慢飞、T 巡航、Y 快飞。Shift 加速，Option 微调，滚轮或 − / + 调速。按 F 在可落脚处切换步行和飞行。\n\nR 开始漫游，移动或转向立即接管。P 暂停时间，M 开关摩天轮与风车，G 飞到轮前，J 上下吊厢。鼠标环顾，WASD 探身，Q/E 调整高度，− / + 调转速。1 至 3 返回原片与照片机位，4 至 9 到桥、场馆和游乐区。\n\nV 调画质，[ ] 调分辨率，Z X 调镜头视角，逗号和句号调曝光，0 复位速度和曝光。H 隐藏或恢复界面，反引号显隐仪表，单引号切换日间与校准，⌘S 存画面。\n\nTab 打开导览地图：点景点或地图任意处直接飞过去，到达后慢慢环绕，任何操作即接管。L 显隐场景里的地标名牌，单击名牌也能飞过去。K（或信息卡右上角 ◐）切换信息卡样式：纸色卡片 / 小程序样式。I 打开导览面板（小程序同款分类、缩略图与「到这去」，另有客流榜）。U 显隐模拟客流（豚鼓鼓越挤越鼓越红）。选中目的地后按 N 或点「到这去」沿园路导航，镜头跟在行人身后，移动即可接管，反斜杠恢复跟随或改变距离。灰色虚边名牌表示位于精细重建区外。";
 [panel beginSheetModalForWindow:self.window completionHandler:nil];
}
- (void)about:(id)sender {
 [self.view pointFree];
 NSString* credits=@"用户提供的航拍与照片  ·  核心区域的三维重建\n场地尺度、树种及遮挡区按可见证据估计\n\n园外建筑资料来自 Overture Maps Foundation、\nShi 等（2023）及 © OpenStreetMap contributors\n材质与植物含 Poly Haven 的 CC0 资产";
 NSMutableAttributedString* text=[[NSMutableAttributedString alloc] initWithString:credits attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:11],NSForegroundColorAttributeName:NSColor.labelColor}];
 for(NSArray* entry in @[@[@"Overture Maps Foundation",@"https://overturemaps.org/"],@[@"© OpenStreetMap contributors",@"https://www.openstreetmap.org/copyright"],@[@"Shi 等（2023）",@"https://doi.org/10.5281/zenodo.8174931"],@[@"Poly Haven",@"https://polyhaven.com/license"]])
   [text addAttribute:NSLinkAttributeName value:[NSURL URLWithString:entry[1]] range:[credits rangeOfString:entry[0]]];
 [NSApp orderFrontStandardAboutPanelWithOptions:@{NSAboutPanelOptionCredits:text}];
}
- (void)sources:(id)sender{
 [self.view pointFree];
 [NSWorkspace.sharedWorkspace selectFile:[rootPath stringByAppendingPathComponent:@"街区/许可.md"] inFileViewerRootedAtPath:@""];
}
- (void)select:(NSMenuItem*)item{
 int i=int(item.tag);auto& input=self.view->input;
 if(i<128)[self.view down:i];
 else if(i>=200&&i<210)input.post(Action::SelectQuality,i-200);
 else if(i>=300&&i<310)input.post(Action::SelectSize,i-300);
}
- (BOOL)validateMenuItem:(NSMenuItem*)item {
 if(item.action!=@selector(select:))return YES;
 int i=int(item.tag);auto& input=self.view->input;
 bool on=false;
 if(i==kVK_ANSI_Grave)on=input.hud;
 if(i==kVK_ANSI_Quote)on=input.film;
 if(i==kVK_ANSI_P)on=input.paused;
 if(i==kVK_ANSI_M)on=input.riding;
 if(i==kVK_ANSI_R)on=input.autoTour;
 if(i>=200&&i<210)on=input.quality==i-200;
 if(i>=300&&i<310)on=input.size==i-300;
 item.state=on?NSControlStateValueOn:NSControlStateValueOff;return YES;
}

- (void)menus {
 NSMenu* main=[NSMenu new];
 auto section=[&](NSString* title){
  NSMenu* m=[[NSMenu alloc] initWithTitle:title];
  NSMenuItem* mi=[main addItemWithTitle:title action:nil keyEquivalent:@""];
  mi.submenu=m;return m;
 };
 auto item=[&](NSMenu* m,NSString* title,SEL sel,NSString* key){
  auto it=[m addItemWithTitle:title action:sel keyEquivalent:key];it.target=self;return it;
 };
 auto op=[&](NSMenu* m,NSString* title,int k){item(m,title,@selector(select:),@"").tag=k;};
 auto divide=[](NSMenu*m){[m addItem:NSMenuItem.separatorItem];};
 NSMenu* apple=section(@"永联农耕园");
 item(apple,@"关于永联农耕园",@selector(about:),@"");item(apple,@"园外数据与署名",@selector(sources:),@"");
 divide(apple);[apple addItemWithTitle:@"隐藏永联农耕园" action:@selector(hide:) keyEquivalent:@"h"];
 [apple addItemWithTitle:@"退出永联农耕园" action:@selector(terminate:) keyEquivalent:@"q"];
 NSMenu* move=section(@"探索");
 NSMenu* guide=section(@"游园");
 op(guide,@"全园地图与搜索   Tab",kVK_Tab);op(guide,@"分类导览   I",kVK_ANSI_I);
 op(guide,@"开始或结束导航   N",kVK_ANSI_N);op(guide,@"恢复跟随或切换跟随距离   反斜杠",kVK_ANSI_Backslash);op(guide,@"地标   L",kVK_ANSI_L);
 op(guide,@"精选线路   /",kVK_ANSI_Slash);
 op(guide,@"模拟客流   U",kVK_ANSI_U);op(guide,@"切换信息卡   K",kVK_ANSI_K);
 op(guide,@"摩天轮前   G",kVK_ANSI_G);op(guide,@"乘坐或离开   J",kVK_ANSI_J);
 op(move,@"漫游与接管   R",kVK_ANSI_R);op(move,@"切换步行与飞行   F",kVK_ANSI_F);
 op(move,@"立即悬停   B",kVK_ANSI_B);divide(move);
 op(move,@"暂停时间   P",kVK_ANSI_P);op(move,@"摩天轮与风车转动   M",kVK_ANSI_M);
 op(move,@"恢复速度与曝光   0",kVK_ANSI_0);divide(move);
 item(move,@"存储当前画面…",@selector(save:),@"s");
 NSMenu* place=section(@"机位");
 for(int i=0;i<9;i++){
  if(i==3)divide(place);
  int codes[]={kVK_ANSI_1,kVK_ANSI_2,kVK_ANSI_3,kVK_ANSI_4,kVK_ANSI_5,kVK_ANSI_6,kVK_ANSI_7,kVK_ANSI_8,kVK_ANSI_9};
  auto labels=@[@"航拍  05′03″",@"实拍照片",@"航拍  02′35″",@"白桥东堍",@"摩天轮南侧",@"木桥东堍",@"白桥南水道",@"场馆西侧",@"牛岛上空"];
  op(place,[NSString stringWithFormat:@"%d     %@",i+1,labels[i]],codes[i]);
 }
 divide(place);op(place,@"G     摩天轮正面",kVK_ANSI_G);
 NSMenu* render=section(@"画面");
 op(render,@"显隐游园界面   H",kVK_ANSI_H);op(render,@"显示仪表   反引号",kVK_ANSI_Grave);op(render,@"电影日间 / 实景校准   单引号",kVK_ANSI_Quote);divide(render);
 for(int i=0;i<4;i++)op(render,qualityTitle(i),i+200);
 divide(render);
 for(int i=0;i<6;i++)op(render,[NSString stringWithFormat:@"%d × %d",Pilot::widths[i],Pilot::widths[i]*9/16],i+300);
 NSMenu* window=section(@"窗口");
 [window addItemWithTitle:@"进入全屏幕" action:@selector(toggleFullScreen:) keyEquivalent:@"f"].keyEquivalentModifierMask=NSEventModifierFlagControl|NSEventModifierFlagCommand;
 [window addItemWithTitle:@"最小化" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
 [window addItemWithTitle:@"关闭" action:@selector(performClose:) keyEquivalent:@"w"];
 NSMenu* help=section(@"帮助");item(help,@"探索操作",@selector(help:),@"/");
 NSApp.mainMenu=main;
}

- (void)applicationDidFinishLaunching:(NSNotification*)note {
 [self menus];
 NSRect screen=NSScreen.mainScreen.visibleFrame;
 CGFloat wide=std::min(CGFloat(plan?960:1344),std::min(screen.size.width*.91,screen.size.height*1.5));
 NSRect box=NSMakeRect(0,0,wide,wide*9./16.);
 self.window=[[NSWindow alloc] initWithContentRect:box styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable|NSWindowStyleMaskMiniaturizable backing:NSBackingStoreBuffered defer:NO];
 self.window.title=@"永联农耕园";
 self.window.subtitle=@"Tab 地图   / 精选线路   G 轮前   J 乘坐 / 离开   H 显隐   ⌘/ 帮助";
 self.window.contentMinSize=NSMakeSize(600,330);
 self.window.acceptsMouseMovedEvents=YES;
 if(plan&&getenv("YL_FILM_PIPE")) self.window.ignoresMouseEvents=YES;
 self.window.collectionBehavior=NSWindowCollectionBehaviorFullScreenPrimary;
 self.window.releasedWhenClosed=NO;
 self.window.restorable=NO;
 self.view=[[LakeView alloc] initWithFrame:box];
 self.window.contentView=self.view;self.window.delegate=self;
 if(!plan){
  auto *bar=[NSSegmentedControl segmentedControlWithLabels:@[@"慢飞 O",@"巡航 T",@"快飞 Y",@"步行 / 起飞 F",@"刹停 B",@"导览 I",@"导航 N",@"乘坐 / 离开 J",@"漫游 R",@"精选线路 /"] trackingMode:NSSegmentSwitchTrackingMomentary target:self action:@selector(moveChoice:)];
  [bar sizeToFit];bar.toolTip=@"WASD 移动 · E 升 Q 降 · Shift 加速 · Option 微调 · 滚轮调速";
  NSTitlebarAccessoryViewController* ctl=[NSTitlebarAccessoryViewController new];ctl.layoutAttribute=NSLayoutAttributeRight;ctl.view=bar;
  [self.window addTitlebarAccessoryViewController:ctl];
 }
 [self.window center];[self.window makeFirstResponder:self.view];
 // 导览地图与场景内地标（数据在 assets/guide；缺数据时只打日志，不影响游戏）
 self.view->_guide=[[GMController alloc] initWithHost:self.view input:&self.view->input root:rootPath];
 [self.view->_guide attachScene:self.view->_canvas];
 [self.view->_guide layout];
 grStart(self.view->_guide);  // YL_AGENT_PORT：研学 Agent 的本机控制口
 if(plan)[self.window orderFront:nil];
 else{
  [self.window makeKeyAndOrderFront:nil];[NSApp activate];
 }
 LakeView* view=self.view;
 dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE,0),^{
  @autoreleasepool{
   NSString* problem=nil;
   try{
    Session session(plan);
    Runner game(view->input,session,view->_canvas,str(rootPath));
    game.dimension=[view](U w,U h){
     dispatch_sync(dispatch_get_main_queue(),^{[view setGameSize:NSMakeSize(w,h)];});
    };
    game.status=[view](NSString* line,NSString* text){
     dispatch_async(dispatch_get_main_queue(),^{[view values:line note:text];});
    };
    game.captured=[view](const string& path){
     NSString* f=ns(path);
     dispatch_async(dispatch_get_main_queue(),^{[view->_guide composite:f];});
    };
    game.online=[view](){dispatch_async(dispatch_get_main_queue(),^{[view ready];});};
    game.exerciseInputs=[view](int frame){
     // Test playback drives this view's events, without accessibility access or global key injection.
     dispatch_sync(dispatch_get_main_queue(),^{
      auto event=[&](bool down,int k){
       auto e=[NSEvent keyEventWithType:down?NSEventTypeKeyDown:NSEventTypeKeyUp location:NSZeroPoint modifierFlags:0 timestamp:CACurrentMediaTime()
         windowNumber:view.window.windowNumber context:nil characters:@"" charactersIgnoringModifiers:@"" isARepeat:NO keyCode:k];
       if(down)[view keyDown:e];else [view keyUp:e];
      };
      auto hit=[&](int k){event(true,k);event(false,k);};
      switch(frame){
       case 5:hit(kVK_ANSI_R);break;
       case 14:event(true,kVK_ANSI_W);break;
       case 22:event(false,kVK_ANSI_W);event(true,kVK_RightArrow);break;
       case 26:event(false,kVK_RightArrow);hit(kVK_ANSI_B);break;
       case 34:hit(kVK_ANSI_P);hit(kVK_ANSI_H);break;
       case 39:hit(kVK_ANSI_P);hit(kVK_ANSI_M);break;
       case 45:hit(kVK_ANSI_V);hit(kVK_ANSI_LeftBracket);break;
       case 49:hit(kVK_ANSI_H);hit(kVK_ANSI_4);break;
       case 51:event(true,kVK_ANSI_W);break;
       case 68:event(false,kVK_ANSI_W);hit(kVK_ANSI_F);event(true,kVK_ANSI_E);break;
       case 86:event(false,kVK_ANSI_E);hit(kVK_ANSI_B);break;
       case 90:hit(kVK_ANSI_2);break;
       case 94:hit(kVK_ANSI_1);hit(kVK_ANSI_RightBracket);break;
       case 100:hit(kVK_ANSI_G);hit(kVK_ANSI_M);break;
       case 114:hit(kVK_ANSI_2);break;
       case 124:hit(kVK_ANSI_P);hit(kVK_ANSI_G);break;
       case 132:hit(kVK_ANSI_P);break;
      }
     });
    };
    if(plan&&getenv("YL_FILM_PIPE"))installTour(game,view);
    game.run();
   }catch(const std::exception&err){problem=ns(err.what());fprintf(stderr,"ERROR: %s\n",err.what());statusCode=1;}
   dispatch_async(dispatch_get_main_queue(),^{
    self.stopped=YES;
    [self.view pointFree];
    if(problem&&!plan){
     auto popup=[NSAlert new];popup.messageText=@"场景无法显示";popup.informativeText=problem;
     [popup runModal];
    }
    if(self.exiting)[NSApp replyToApplicationShouldTerminate:YES];
    else [NSApp terminate:nil];
   });
  }
 });
}
- (void)windowDidResignKey:(NSNotification*)note {[self.view pointFree];}
- (void)windowWillEnterFullScreen:(NSNotification*)note {[self.view pointFree];}
- (void)windowWillExitFullScreen:(NSNotification*)note {[self.view pointFree];}
- (void)windowDidChangeOcclusionState:(NSNotification*)note{
 self.view->input.visible=(self.window.occlusionState&NSWindowOcclusionStateVisible)!=0;
}
- (void)windowWillClose:(NSNotification*)note{
 [self.view pointFree];self.view->input.stop=true;
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app{return YES;}
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)app{
 if(self.stopped||!self.view)return NSTerminateNow;
 [self.view pointFree];self.exiting=YES;self.view->input.stop=true;return NSTerminateLater;
}
@end
int main(int argc,char**argv){
 @autoreleasepool{
  rootPath=NSBundle.mainBundle.resourcePath;
  for(int i=1;i+1<argc;i++){
   if(strcmp(argv[i],"--run")==0)plan=[NSString stringWithUTF8String:argv[++i]];
   else if(strcmp(argv[i],"--assets")==0)rootPath=[NSString stringWithUTF8String:argv[++i]];
  }
  [NSApplication sharedApplication];
  Park* __attribute__((objc_precise_lifetime)) app=[Park new];
  [NSApp setActivationPolicy:plan?NSApplicationActivationPolicyAccessory:NSApplicationActivationPolicyRegular];
  NSApp.delegate=app;
  [NSApp run];
 }
 return statusCode;
}
