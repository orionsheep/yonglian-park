#pragma once
// 导览面板（I 键）：照 i永联 小程序地图页的样式——橄榄绿分类栏 + 缩略图列表 + 「到这去」。
// 多一个「客流」分类：按拥挤度排的豚鼓鼓榜单。数据：guide/miniapp/清单.json（tools/miniapp_thumbs.py 从小程序截图整理）。
// 整块用 drawRect 画，点击区域自己算；被 GuideMap.hpp 在 GMController 之前包含，能用 gm:: 与 GMPaper。

struct GSItem {
 NSString *cat, *name; NSArray<NSString*>* tags; NSImage* thumb;
 int spot = -1;            // 导览图点位下标；-1 园外（永联村里的店、馆），-2 取最近的公共卫生间
 int count = 1;            // 同名几处（卫生间）
 int crowd = -1;           // 「客流」分类：客流点下标
};

@interface GMSheet : GMPaper
{
@public
 std::vector<GSItem> items;
 NSArray<NSString*>* tabs; int tab, hotRow, hotTab; BOOL hotGo;
 CGFloat scroll;
 std::vector<int> rows;                      // 当前分类下的条目
 NSArray<NSImage*>* puffer;                  // 五档豚鼓鼓立绘
 // 由控制器提供
 simd_double2 (^spotWorld)(int spot);
 int (^nearestOf)(NSString* kind);
 simd_double2 (^camera)(void);
 std::shared_ptr<const std::vector<yl::GuideLink::Crowd>> (^crowd)(void);
 NSString* (^crowdName)(int i);
 NSString* crowdSource;
 void (^onGo)(int spot);
 void (^onClose)(void);
 NSTrackingArea* track;
}
- (void)loadFrom:(NSString*)dir spots:(NSArray<NSString*>*)names;
- (void)refresh;
@end

@implementation GMSheet
static const CGFloat GSHead = 60, GSTabs = 70, GSRow = 84;
- (void)loadFrom:(NSString*)dir spots:(NSArray<NSString*>*)names {
 tabs = @[@"客流", @"景点打卡", @"住宿", @"水世界", @"餐饮/购物", @"游客中心", @"卫生间"];
 tab = 0; hotRow = hotTab = -1;
 NSData* d = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"清单.json"]];
 NSArray* L = d ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
 for (NSDictionary* j in L) {
  if (![j isKindOfClass:NSDictionary.class]) continue;
  GSItem it; it.cat = j[@"cat"]; it.name = j[@"name"]; it.tags = j[@"tags"] ?: @[]; it.count = [j[@"count"] intValue] ?: 1;
  it.thumb = [[NSImage alloc] initWithContentsOfFile:[dir stringByAppendingPathComponent:[@"thumbs/" stringByAppendingString:j[@"thumb"] ?: @""]]];
  NSString* s = j[@"spot"] ?: it.name;
  if ([s hasPrefix:@"@最近:"]) it.spot = -2;
  else { NSUInteger k = [names indexOfObject:s]; it.spot = k == NSNotFound ? -1 : int(k); }
  items.push_back(it);
 }
 [self refresh];
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }
- (void)updateTrackingAreas {
 if (track) [self removeTrackingArea:track];
 track = [[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect owner:self userInfo:nil];
 [self addTrackingArea:track]; [super updateTrackingAreas];
}
- (void)refresh {
 rows.clear();
 if (tab == 0) {  // 客流榜：最挤的在上
  auto C = crowd ? crowd() : nullptr;
  if (C) { for (int i = 0; i < int(C->size()); i++) rows.push_back(i);
   std::sort(rows.begin(), rows.end(), [&](int a, int b) { return (*C)[a].level > (*C)[b].level; }); }
 } else {
  for (int i = 0; i < int(items.size()); i++) if ([items[i].cat isEqual:tabs[tab]]) rows.push_back(i);
 }
 CGFloat maxS = std::max<CGFloat>(0, rows.size() * GSRow + 12 - (self.bounds.size.height - GSHead - GSTabs));
 scroll = std::clamp<CGFloat>(scroll, 0, maxS);
 [self setNeedsDisplay:YES];
}
- (NSRect)tabRect:(int)i { CGFloat W = self.bounds.size.width - 20, w = W / tabs.count; return NSMakeRect(10 + i * w, GSHead, w, GSTabs - 10); }
- (NSRect)rowRect:(int)k { return NSMakeRect(10, GSHead + GSTabs + k * GSRow - scroll, self.bounds.size.width - 20, GSRow - 6); }
- (NSRect)goRect:(int)k { NSRect r = [self rowRect:k]; return NSMakeRect(NSMaxX(r) - 78, NSMidY(r) - 16, 72, 32); }
- (int)resolve:(const GSItem&)it { return it.spot == -2 && nearestOf ? nearestOf(@"公共卫生间") : it.spot; }
- (void)tabIcon:(int)i in:(NSRect)r color:(NSColor*)c {
 NSPoint o = NSMakePoint(NSMidX(r), NSMinY(r) + 23); CGFloat s = 10;
 if (i == 0 && puffer.count == 5) { [puffer[0] drawInRect:NSMakeRect(o.x - 18, o.y - 18, 36, 36) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil]; return; }
 static NSArray* names = @[@"", @"mountain.2.fill", @"bed.double.fill", @"drop.fill", @"fork.knife", @"person.3.fill", @"figure.dress.line.vertical.figure"];
 if (NSImage* im = gm::symbol(names[i], i == 5 ? 17 : 19, c, NSFontWeightBold)) {
  NSSize z = im.size; CGFloat k = std::min(1.0, 30 / std::max(z.width, z.height));
  [im drawInRect:NSMakeRect(o.x - z.width * k * .5, o.y - z.height * k * .5, z.width * k, z.height * k) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
  return;
 }
 NSBezierPath* b = [NSBezierPath bezierPath]; b.lineWidth = 1.8; b.lineCapStyle = NSLineCapStyleRound; b.lineJoinStyle = NSLineJoinStyleRound; [c set];
 auto P = [&](CGFloat x, CGFloat y) { return NSMakePoint(o.x + x * s, o.y + y * s); };
 switch (i) {
  case 1: [b moveToPoint:P(-1, .8)]; [b lineToPoint:P(-.3, -.4)]; [b lineToPoint:P(.1, .2)]; [b lineToPoint:P(.5, -.2)]; [b lineToPoint:P(1, .8)]; [b closePath];
          [b moveToPoint:P(.2, -.3)]; [b lineToPoint:P(.2, -1)]; [b lineToPoint:P(.7, -.8)]; [b lineToPoint:P(.2, -.6)]; break;      // 山 + 小旗
  case 2: [b appendBezierPathWithRect:NSMakeRect(o.x - s, o.y - .1 * s, 2 * s, .7 * s)]; [b moveToPoint:P(-1, .6)]; [b lineToPoint:P(-1, .9)];
          [b moveToPoint:P(1, .6)]; [b lineToPoint:P(1, .9)]; [b appendBezierPathWithRoundedRect:NSMakeRect(o.x - .8 * s, o.y - .6 * s, .7 * s, .45 * s) xRadius:3 yRadius:3]; break;  // 床
  case 3: [b moveToPoint:P(0, -1)]; [b curveToPoint:P(0, .9) controlPoint1:P(.9, 0) controlPoint2:P(.8, .9)]; [b curveToPoint:P(0, -1) controlPoint1:P(-.8, .9) controlPoint2:P(-.9, 0)]; break;  // 水滴
  case 4: [b moveToPoint:P(-.5, -1)]; [b lineToPoint:P(-.5, 1)]; [b moveToPoint:P(-.8, -1)]; [b lineToPoint:P(-.8, -.3)]; [b moveToPoint:P(-.2, -1)]; [b lineToPoint:P(-.2, -.3)];
          [b moveToPoint:P(-.8, -.3)]; [b lineToPoint:P(-.2, -.3)]; [b moveToPoint:P(.5, 1)]; [b lineToPoint:P(.5, -1)]; [b curveToPoint:P(.5, .1) controlPoint1:P(.95, -.6) controlPoint2:P(.95, .1)]; break;  // 刀叉
  case 5: for (int k = -1; k <= 1; k += 2) { [b appendBezierPathWithOvalInRect:NSMakeRect(o.x + k * .5 * s - .28 * s, o.y - .9 * s, .56 * s, .56 * s)];
           [b moveToPoint:P(k * .5 - .45, .9)]; [b curveToPoint:P(k * .5 + .45, .9) controlPoint1:P(k * .5 - .45, .05) controlPoint2:P(k * .5 + .45, .05)]; } break;  // 两个人
  case 6: [b appendBezierPathWithOvalInRect:NSMakeRect(o.x - .7 * s, o.y - 1 * s, .4 * s, .4 * s)]; [b appendBezierPathWithOvalInRect:NSMakeRect(o.x + .3 * s, o.y - 1 * s, .4 * s, .4 * s)];
          [b moveToPoint:P(-.5, -.4)]; [b lineToPoint:P(-.5, 1)]; [b moveToPoint:P(.5, -.4)]; [b lineToPoint:P(.2, .5)]; [b lineToPoint:P(.8, .5)]; [b closePath];
          [b moveToPoint:P(0, -1)]; [b lineToPoint:P(0, 1)]; break;  // 卫生间
 }
 [b stroke];
}
- (void)drawRect:(NSRect)dirty {
 using namespace gm::yl_style;
 NSRect B = self.bounds;
 [super drawRect:dirty];   // 宣纸底
 [gm::hex(0xA79D8C, .5) setFill]; [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(NSMidX(B) - 20, 7, 40, 4) xRadius:2 yRadius:2] fill];
 // 抬头
 NSDictionary* ta = @{NSFontAttributeName: gm::song(19), NSForegroundColorAttributeName: inkBrown()};
 [@"i永联 · 导览" drawAtPoint:NSMakePoint(18, 19) withAttributes:ta];
 NSString* sub = tab == 0 ? [NSString stringWithFormat:@"实时客流 · %@数据", crowdSource ?: @"模拟"] : @"点「到这去」飞过去";
 NSDictionary* sa = @{NSFontAttributeName: gm::song(12, false), NSForegroundColorAttributeName: note()};
 NSSize zs = [sub sizeWithAttributes:sa];
 [sub drawAtPoint:NSMakePoint(B.size.width - zs.width - 46, 25) withAttributes:sa];
 gm::centered(@"×", @{NSFontAttributeName: gm::ui(18, NSFontWeightMedium), NSForegroundColorAttributeName: umber(.7)}, NSMakeRect(B.size.width - 38, 15, 26, 30));
 // 分类栏：橄榄绿底，选中格奶白
 NSRect bar = NSMakeRect(10, GSHead, B.size.width - 20, GSTabs - 10);
 [NSGraphicsContext saveGraphicsState];
 [[NSBezierPath bezierPathWithRoundedRect:bar xRadius:16 yRadius:16] addClip];
 [gm::oliveTex() set]; NSRectFillUsingOperation(bar, NSCompositingOperationSourceOver);                     // 斑驳的橄榄绿底
 for (int i = 0; i < int(tabs.count); i++) {
  NSRect r = [self tabRect:i];
  bool on = i == tab;
  if (on) { [wheat() setFill]; NSRectFillUsingOperation(r, NSCompositingOperationSourceOver); }                // 选中格：整格麦黄
  else if (i == hotTab) { [gm::hex(0xffffff, .1) setFill]; NSRectFillUsingOperation(r, NSCompositingOperationSourceOver); }
  NSColor* c = on ? olive() : gm::hex(0xFBF3DC);
  [self tabIcon:i in:r color:c];
  NSString* t = tabs[i];
  gm::centered(t, @{NSFontAttributeName: gm::song(t.length > 3 ? 10 : 11), NSForegroundColorAttributeName: c}, NSMakeRect(r.origin.x - 4, NSMaxY(r) - 19, r.size.width + 8, 15));
 }
 [NSGraphicsContext restoreGraphicsState];
 // 列表
 [NSGraphicsContext saveGraphicsState];
 NSRectClip(NSMakeRect(0, GSHead + GSTabs - 2, B.size.width, B.size.height - GSHead - GSTabs));
 auto C = crowd ? crowd() : nullptr;
 simd_double2 cam = camera ? camera() : simd_make_double2(0, 0);
 NSDictionary* na = @{NSFontAttributeName: gm::song(16.5), NSForegroundColorAttributeName: inkBrown()};
 for (int k = 0; k < int(rows.size()); k++) {
  NSRect r = [self rowRect:k];
  if (NSMaxY(r) < GSHead + GSTabs || NSMinY(r) > B.size.height) continue;
  if (k == hotRow) { [gm::hex(0xffffff, .35) setFill]; [[NSBezierPath bezierPathWithRoundedRect:r xRadius:10 yRadius:10] fill]; }
  NSRect th = NSMakeRect(r.origin.x + 4, NSMidY(r) - 30, 62, 60);
  NSString *name, *line2; NSColor* l2c = note(); NSArray* tags = @[]; int spot = -1; float level = -1;
  NSImage* img = nil;
  if (tab == 0 && C && rows[k] < int(C->size())) {
   auto& c = (*C)[rows[k]]; level = c.level; int lv = std::clamp(int(c.level * 5), 0, 4);
   name = crowdName ? crowdName(rows[k]) : @"统计点"; spot = c.mark; img = puffer.count == 5 ? puffer[lv] : nil;
   line2 = [NSString stringWithFormat:@"当前人流%@", @[@"空闲", @"较空", @"适中", @"较挤", @"拥挤"][lv]];
   l2c = gm::crowdColor(lv);
  } else if (tab > 0) {
   auto& it = items[rows[k]]; name = it.count > 1 ? [NSString stringWithFormat:@"%@（%d 处）", it.name, it.count] : it.name;
   tags = it.tags; img = it.thumb; spot = [self resolve:it];
   if (spot >= 0 && spotWorld) {
    simd_double2 w = spotWorld(spot); double m = simd_length(w - cam) * 1.062;
    line2 = it.spot == -2 ? [NSString stringWithFormat:@"最近一处 · 距当前视角约 %.0f m", m] : [NSString stringWithFormat:@"距当前视角约 %.0f m", m];
   } else line2 = @"园外 · 永联村";
   if (spot >= 0 && C) for (auto& c : *C) if (c.mark == spot) { level = c.level; break; }
  } else continue;
  if (img) {
   [NSGraphicsContext saveGraphicsState];
   [[NSBezierPath bezierPathWithRoundedRect:th xRadius:6 yRadius:6] addClip];
   if (tab == 0) { [wheat(.75) setFill]; NSRectFillUsingOperation(th, NSCompositingOperationSourceOver); [img drawInRect:NSInsetRect(th, -6, -6) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil]; }
   else [img drawInRect:th fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
   [NSGraphicsContext restoreGraphicsState];
  }
  CGFloat x = NSMaxX(th) + 12;
  [name drawAtPoint:NSMakePoint(x, r.origin.y + 8) withAttributes:na];
  [line2 drawAtPoint:NSMakePoint(x, r.origin.y + 34) withAttributes:@{NSFontAttributeName: gm::song(12.5, tab == 0), NSForegroundColorAttributeName: l2c}];
  CGFloat tx = x;
  NSMutableArray* chips = [tags mutableCopy];
  if (tab > 0 && level >= 0) [chips addObject:[NSString stringWithFormat:@"人流%@", @[@"空闲", @"较空", @"适中", @"较挤", @"拥挤"][std::clamp(int(level * 5), 0, 4)]]];
  for (NSString* t in chips) {
   NSDictionary* ca = @{NSFontAttributeName: gm::song(10.5, false), NSForegroundColorAttributeName: olive()};
   CGFloat w = [t sizeWithAttributes:ca].width + 10;
   NSRect cr = NSMakeRect(tx, r.origin.y + 55, w, 17);
   NSBezierPath* p = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(cr, .5, .5) xRadius:2 yRadius:2]; p.lineWidth = 1; [olive() setStroke]; [p stroke];
   gm::centered(t, ca, cr); tx += w + 5;
  }
  if (tab == 0 && level >= 0) {  // 拥挤度条
   NSRect bar2 = NSMakeRect(x, r.origin.y + 56, 120, 6);
   [gm::hex(0xE6DCC6) setFill]; [[NSBezierPath bezierPathWithRoundedRect:bar2 xRadius:3 yRadius:3] fill];
   bar2.size.width *= std::clamp(level, .04f, 1.f); [l2c setFill]; [[NSBezierPath bezierPathWithRoundedRect:bar2 xRadius:3 yRadius:3] fill];
  }
  NSRect g = [self goRect:k];
  bool can = spot >= 0;
  NSBezierPath* gp = [NSBezierPath bezierPathWithRoundedRect:g xRadius:7 yRadius:7];
  if (can) { [(k == hotRow && hotGo ? gm::hex(0x5c7a32) : olive()) setFill]; [gp fill]; }
  else { gp = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(g, .5, .5) xRadius:7 yRadius:7]; gp.lineWidth = 1; [ash(.8) setStroke]; [gp stroke]; }
  gm::centered(can ? @"到这去" : @"园外", @{NSFontAttributeName: gm::song(14), NSForegroundColorAttributeName: can ? cream() : ash()}, g);
  [gm::hex(0x7d6648, .12) setFill]; NSRectFillUsingOperation(NSMakeRect(r.origin.x + 6, NSMaxY(r) + 2, r.size.width - 12, 1), NSCompositingOperationSourceOver);
 }
 if (rows.empty()) gm::centered(tab == 0 ? @"按 U 打开实时客流" : @"暂无", @{NSFontAttributeName: gm::song(13, false), NSForegroundColorAttributeName: note()}, NSMakeRect(0, GSHead + GSTabs + 30, B.size.width, 24));
 [NSGraphicsContext restoreGraphicsState];
}
- (int)rowAt:(NSPoint)p { for (int k = 0; k < int(rows.size()); k++) if (NSPointInRect(p, [self rowRect:k]) && p.y > GSHead + GSTabs) return k; return -1; }
- (void)mouseMoved:(NSEvent*)e {
 NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
 int ht = -1; for (int i = 0; i < int(tabs.count); i++) if (NSPointInRect(p, [self tabRect:i])) ht = i;
 int hr = [self rowAt:p]; BOOL hg = hr >= 0 && NSPointInRect(p, [self goRect:hr]);
 if (ht != hotTab || hr != hotRow || hg != hotGo) { hotTab = ht; hotRow = hr; hotGo = hg; [self setNeedsDisplay:YES]; }
}
- (void)mouseExited:(NSEvent*)e { hotTab = hotRow = -1; [self setNeedsDisplay:YES]; }
- (void)mouseUp:(NSEvent*)e {
 NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
 if (NSPointInRect(p, NSMakeRect(self.bounds.size.width - 40, 8, 34, 36))) { if (onClose) onClose(); return; }
 for (int i = 0; i < int(tabs.count); i++) if (NSPointInRect(p, [self tabRect:i])) { tab = i; scroll = 0; [self refresh]; return; }
 int k = [self rowAt:p]; if (k < 0) return;
 int spot = -1;
 if (tab == 0) { auto C = crowd ? crowd() : nullptr; if (C && rows[k] < int(C->size())) spot = (*C)[rows[k]].mark; }
 else spot = [self resolve:items[rows[k]]];
 if (spot >= 0 && onGo) onGo(spot);
}
- (void)scrollWheel:(NSEvent*)e { scroll -= e.scrollingDeltaY * (e.hasPreciseScrollingDeltas ? 1 : 12); [self refresh]; }
- (void)setFrameSize:(NSSize)s { [super setFrameSize:s]; [self refresh]; }
@end

// 左侧浮动按钮组（照小程序地图页左侧「分类 / 路线」）：竖排圆角胶囊，开着的格子橄榄绿、关着的麦黄
@interface GMSide : NSView
{
@public
 NSArray<NSString*>* titles; std::vector<BOOL> on; std::vector<void (^)(void)> taps; int hot;
 NSImage* puffer; NSTrackingArea* track;
}
@end
@implementation GMSide
static const CGFloat GSSeg = 66;
- (instancetype)initWithFrame:(NSRect)r {
 if (!(self = [super initWithFrame:r])) return nil;
 titles = @[@"导览", @"客流", @"地图", @"精选线路"]; on.assign(4, NO); taps.assign(4, nil); hot = -1;
 self.wantsLayer = YES; self.layer.shadowColor = NSColor.blackColor.CGColor; self.layer.shadowOpacity = .28; self.layer.shadowRadius = 8; self.layer.shadowOffset = CGSizeMake(0, -3);
 return self;
}
- (NSSize)fit { return NSMakeSize(68, GSSeg * titles.count); }
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }
- (void)updateTrackingAreas {
 if (track) [self removeTrackingArea:track];
 track = [[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect owner:self userInfo:nil];
 [self addTrackingArea:track]; [super updateTrackingAreas];
}
- (void)setFrameSize:(NSSize)z { [super setFrameSize:z]; CGPathRef p = CGPathCreateWithRoundedRect(self.bounds, 16, 16, nullptr); self.layer.shadowPath = p; CGPathRelease(p); }
- (void)icon:(int)i at:(NSPoint)o color:(NSColor*)c {
 if (i == 1 && puffer) { [puffer drawInRect:NSMakeRect(o.x - 19, o.y - 19, 38, 38) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil]; return; }
 if (i == 0) {  // 「分类」四叶：四片圆角叶
  NSBezierPath* b = [NSBezierPath bezierPath]; b.lineWidth = 2.4; [c setStroke];
  for (int k = 0; k < 4; k++) {
   CGFloat sx = k % 2 ? 1 : -1, sy = k / 2 ? 1 : -1, cx = o.x + sx * 6.5, cy = o.y + sy * 6.5, R = 5.6;
   NSBezierPath* l = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(cx - R, cy - R, 2 * R, 2 * R)];
   [l moveToPoint:NSMakePoint(cx, cy - sy * 0)]; [b appendBezierPath:l];
  }
  [b stroke]; return;
 }
 if (NSImage* im = gm::symbol(i==3?@"point.topleft.down.to.point.bottomright.curvepath":@"map", 21, c, NSFontWeightSemibold)) {
  NSSize z = im.size; [im drawInRect:NSMakeRect(o.x - z.width * .5, o.y - z.height * .5, z.width, z.height) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
 }
}
- (void)drawRect:(NSRect)d {
 using namespace gm::yl_style;
 [NSGraphicsContext saveGraphicsState];
 [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:16 yRadius:16] addClip];
 for (int i = 0; i < int(titles.count); i++) {
  NSRect r = NSMakeRect(0, i * GSSeg, self.bounds.size.width, GSSeg);
  if (on[i]) { [gm::oliveTex() set]; NSRectFillUsingOperation(r, NSCompositingOperationSourceOver); } else { [wheat() setFill]; NSRectFillUsingOperation(r, NSCompositingOperationSourceOver); }
  if (i == hot) { [gm::hex(on[i] ? 0xffffff : 0x6e8f3e, .1) setFill]; NSRectFillUsingOperation(r, NSCompositingOperationSourceOver); }
  NSColor* c = on[i] ? gm::hex(0xFBF3DC) : olive();
  [self icon:i at:NSMakePoint(NSMidX(r), r.origin.y + 26) color:c];
  gm::centered(titles[i], @{NSFontAttributeName: gm::song(12.5), NSForegroundColorAttributeName: c}, NSMakeRect(0, r.origin.y + 44, r.size.width, 16));
  if (i > 0 && !on[i] && !on[i - 1]) { [olive(.18) setFill]; NSRectFillUsingOperation(NSMakeRect(12, r.origin.y, r.size.width - 24, 1), NSCompositingOperationSourceOver); }
 }
 [NSGraphicsContext restoreGraphicsState];
}
- (int)segAt:(NSEvent*)e { NSPoint p = [self convertPoint:e.locationInWindow fromView:nil]; int i = int(p.y / GSSeg); return i >= 0 && i < int(titles.count) && NSPointInRect(p, self.bounds) ? i : -1; }
- (void)mouseMoved:(NSEvent*)e { int h = [self segAt:e]; if (h != hot) { hot = h; [self setNeedsDisplay:YES]; } }
- (void)mouseExited:(NSEvent*)e { hot = -1; [self setNeedsDisplay:YES]; }
- (void)mouseDown:(NSEvent*)e {}
- (void)mouseUp:(NSEvent*)e { int i = [self segAt:e]; if (i >= 0 && taps[i]) taps[i](); }
- (void)rightMouseDown:(NSEvent*)e {}
- (void)scrollWheel:(NSEvent*)e {}
@end
