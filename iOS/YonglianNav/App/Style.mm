// 名牌绘制：坐标与 Mac 版（AppKit、原点左下）一致，用 CGContext（不翻转）+ CoreText 画字，逐笔照搬 GuideMap.hpp。
#import "Style.h"
#import <CoreText/CoreText.h>
#include <cmath>

namespace st {
UIFont* song(CGFloat s, bool bold) {
 UIFont* f = [UIFont fontWithName:bold ? @"STSongti-SC-Bold" : @"STSongti-SC-Regular" size:s];
 if (!f) {  // iOS 未必带宋体：用系统衬线（苹方没有衬线体，退到 New York 中文回落）
  UIFontDescriptor* d = [[UIFont systemFontOfSize:s weight:bold ? UIFontWeightSemibold : UIFontWeightRegular].fontDescriptor fontDescriptorWithDesign:UIFontDescriptorSystemDesignSerif];
  f = d ? [UIFont fontWithDescriptor:d size:s] : [UIFont systemFontOfSize:s weight:UIFontWeightSemibold];
 }
 return f;
}
UIFont* rounded(CGFloat s, UIFontWeight w) {
 UIFont* f = [UIFont systemFontOfSize:s weight:w];
 UIFontDescriptor* d = [f.fontDescriptor fontDescriptorWithDesign:UIFontDescriptorSystemDesignRounded];
 return d ? [UIFont fontWithDescriptor:d size:s] : f;
}
UIColor* zoneColor(NSString* z) {
 static NSDictionary* m = @{@"游乐区": @0xf79332, @"水上乐园": @0x2e3092, @"萌宠乐园·南区": @0x514264, @"萌宠乐园·北区": @0xa78a5e,
  @"小森林营地": @0x6b4631, @"作坊区": @0xf36f42, @"农家乐园": @0xa25742, @"营地小屋": @0x00a54f, @"肥米粒/萌宠乐园": @0x6d5a86, @"阳光草坪": @0x6f9a2e};
 NSNumber* v = z ? m[z] : nil; return hex(v ? v.unsignedIntValue : 0x555555);
}
UIColor* crowdColor(int k) { static const uint32_t c[5] = {0x6e8f3e, 0x93a73c, 0xc99a22, 0xd2692a, 0xac0000}; return hex(c[std::clamp(k, 0, 4)]); }

// ---------- 小工具（AppKit 坐标：原点左下） ----------
struct Ctx { CGContextRef c; };
static CGImageRef render(CGSize size, CGFloat scale, void (^draw)(CGContextRef)) {
 size_t W = std::max<size_t>(1, size_t(std::ceil(size.width * scale))), H = std::max<size_t>(1, size_t(std::ceil(size.height * scale)));
 CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
 CGContextRef c = CGBitmapContextCreate(nullptr, W, H, 8, 0, cs, uint32_t(kCGImageAlphaPremultipliedFirst) | uint32_t(kCGBitmapByteOrder32Little));
 CGColorSpaceRelease(cs);
 CGContextScaleCTM(c, scale, scale);
 UIGraphicsPushContext(c);
 draw(c);
 UIGraphicsPopContext();
 CGImageRef img = CGBitmapContextCreateImage(c); CGContextRelease(c);
 return img;
}
static CGSize textSize(NSString* t, NSDictionary* a) {
 NSAttributedString* s = [[NSAttributedString alloc] initWithString:t attributes:a];
 CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)s);
 CGFloat asc, desc, lead; double w = CTLineGetTypographicBounds(line, &asc, &desc, &lead); CFRelease(line);
 return CGSizeMake(w, asc + desc);
}
static void drawText(CGContextRef c, NSString* t, NSDictionary* a, CGPoint p) {  // p：文字框左下角
 NSAttributedString* s = [[NSAttributedString alloc] initWithString:t attributes:a];
 CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)s);
 CGFloat asc, desc, lead; CTLineGetTypographicBounds(line, &asc, &desc, &lead);
 CGContextSaveGState(c); CGContextSetTextMatrix(c, CGAffineTransformIdentity);
 CGContextSetTextPosition(c, p.x, p.y + desc); CTLineDraw(line, c);
 CGContextRestoreGState(c); CFRelease(line);
}
static void centered(CGContextRef c, NSString* t, NSDictionary* a, CGRect r) {
 CGSize z = textSize(t, a); drawText(c, t, a, CGPointMake(CGRectGetMidX(r) - z.width * .5, CGRectGetMidY(r) - z.height * .5));
}
static NSDictionary* attrs(UIFont* f, UIColor* col, CGFloat kern = 0) {
 return @{(id)kCTFontAttributeName: f, (id)kCTForegroundColorAttributeName: (id)col.CGColor, (id)kCTKernAttributeName: @(kern)};
}
static CGPathRef roundRect(CGRect r, CGFloat rad) { return CGPathCreateWithRoundedRect(r, std::min(rad, r.size.width / 2), std::min(rad, r.size.height / 2), nullptr); }
static void fillPath(CGContextRef c, CGPathRef p, UIColor* col) { CGContextAddPath(c, p); CGContextSetFillColorWithColor(c, col.CGColor); CGContextFillPath(c); }
static void strokePath(CGContextRef c, CGPathRef p, UIColor* col, CGFloat w) { CGContextAddPath(c, p); CGContextSetStrokeColorWithColor(c, col.CGColor); CGContextSetLineWidth(c, w); CGContextStrokePath(c); }
static void shadow(CGContextRef c, CGFloat dy, CGFloat blur, CGFloat a) { CGContextSetShadowWithColor(c, CGSizeMake(0, dy), blur, [UIColor colorWithWhite:0 alpha:a].CGColor); }

// 白色线描类别图标（以 c 为中心、边长 d）
static void kindIcon(CGContextRef ctx, const pl::Spot& p, CGPoint c, CGFloat d) {
 auto P = [&](CGFloat x, CGFloat y) { return CGPointMake(c.x + x * d, c.y + y * d); };
 CGMutablePathRef b = CGPathCreateMutable();
 auto M = [&](CGPoint q) { CGPathMoveToPoint(b, nullptr, q.x, q.y); };
 auto Lt = [&](CGPoint q) { CGPathAddLineToPoint(b, nullptr, q.x, q.y); };
 auto Cv = [&](CGPoint q, CGPoint c1, CGPoint c2) { CGPathAddCurveToPoint(b, nullptr, c1.x, c1.y, c2.x, c2.y, q.x, q.y); };
 auto oval = [&](CGRect r) { CGPathRef o = CGPathCreateWithEllipseInRect(r, nullptr); fillPath(ctx, o, UIColor.whiteColor); CGPathRelease(o); };
 NSString* k = p.kind;
 bool stroke = true;
 if ([k isEqual:@"餐饮"]) {
  for (CGFloat x : {-.3, -.18, -.06}) { M(P(x, .36)); Lt(P(x, .12)); }
  M(P(-.3, .12)); Cv(P(-.06, .12), P(-.3, -.02), P(-.06, -.02));
  M(P(-.18, .02)); Lt(P(-.18, -.38));
  M(P(.2, -.38)); Lt(P(.2, .36)); Cv(P(.2, -.02), P(.36, .26), P(.36, .04));
 } else if ([k isEqual:@"营地"]) {
  M(P(-.38, -.3)); Lt(P(0, .34)); Lt(P(.38, -.3)); CGPathCloseSubpath(b);
  M(P(0, -.3)); Lt(P(-.1, -.06)); M(P(0, -.3)); Lt(P(.1, -.06));
 } else if ([k isEqual:@"大门"]) {
  M(P(-.4, .26)); Lt(P(.4, .26)); M(P(-.32, .12)); Lt(P(.32, .12));
  M(P(-.24, .26)); Lt(P(-.24, -.36)); M(P(.24, .26)); Lt(P(.24, -.36));
 } else if ([k isEqual:@"公共卫生间"] || [k isEqual:@"停车场"]) {
  NSString* t = [k isEqual:@"停车场"] ? @"P" : @"WC";
  centered(ctx, t, attrs(rounded(t.length > 1 ? d * .42 : d * .62, UIFontWeightHeavy), UIColor.whiteColor), CGRectMake(c.x - d * .5, c.y - d * .5, d, d));
  stroke = false;
 } else if ([p.zone hasPrefix:@"萌宠"]) {
  oval(CGRectMake(c.x - d * .22, c.y - d * .36, d * .44, d * .36));
  for (auto q : {simd_make_double2(-.3, .04), simd_make_double2(-.11, .24), simd_make_double2(.11, .24), simd_make_double2(.3, .04)})
   oval(CGRectMake(c.x + q.x * d - d * .09, c.y + q.y * d - d * .1, d * .18, d * .21));
  stroke = false;
 } else if ([p.zone isEqual:@"水上乐园"]) {
  for (CGFloat y : {.12, -.16}) { M(P(-.4, y)); Cv(P(0, y), P(-.3, y + .2), P(-.1, y + .2)); Cv(P(.4, y), P(.1, y - .2), P(.3, y - .2)); }
 } else if ([p.zone isEqual:@"游乐区"]) {
  CGPathAddEllipseInRect(b, nullptr, CGRectMake(c.x - d * .3, c.y - d * .18, d * .6, d * .6));
  for (int q = 0; q < 4; q++) { double a = q * M_PI / 4; M(P(.3 * cos(a), .12 + .3 * sin(a))); Lt(P(-.3 * cos(a), .12 - .3 * sin(a))); }
  M(P(-.22, -.4)); Lt(P(0, .12)); Lt(P(.22, -.4));
 } else if ([p.zone isEqual:@"农家乐园"] || [p.zone isEqual:@"作坊区"]) {
  M(P(0, -.42)); Lt(P(0, .4));
  for (CGFloat y : {-.1, .08, .26}) for (int sgn : {-1, 1}) {
   CGContextSaveGState(ctx); CGContextTranslateCTM(ctx, c.x + sgn * d * .11, c.y + y * d); CGContextRotateCTM(ctx, -sgn * 35 * M_PI / 180);
   oval(CGRectMake(-d * .07, -d * .13, d * .14, d * .26)); CGContextRestoreGState(ctx);
  }
  oval(CGRectMake(c.x - d * .07, c.y + d * .34, d * .14, d * .2));
 } else {  // 景点：打卡小旗
  M(P(-.2, -.38)); Lt(P(-.2, .38));
  CGMutablePathRef f = CGPathCreateMutable(); CGPoint a = P(-.2, .38), bq = P(.34, .2), cq = P(-.2, .02);
  CGPathMoveToPoint(f, nullptr, a.x, a.y); CGPathAddLineToPoint(f, nullptr, bq.x, bq.y); CGPathAddLineToPoint(f, nullptr, cq.x, cq.y); CGPathCloseSubpath(f);
  fillPath(ctx, f, UIColor.whiteColor); CGPathRelease(f);
 }
 if (stroke) {
  CGContextSetLineCap(ctx, kCGLineCapRound); CGContextSetLineJoin(ctx, kCGLineJoinRound);
  strokePath(ctx, b, UIColor.whiteColor, std::max(1.2, d * .1));
 }
 CGPathRelease(b);
}
// 水滴图钉：针尖 (cx,tipY)，圆头直径 pin、总高 pinH
static void drawDrop(CGContextRef ctx, const pl::Spot& p, UIColor* main, CGFloat cx, CGFloat tipY, CGFloat pin, CGFloat pinH) {
 CGFloat R = pin * .5, cy = tipY + pinH - R;
 CGMutablePathRef drop = CGPathCreateMutable();
 CGPathMoveToPoint(drop, nullptr, cx, tipY);
 CGPathAddCurveToPoint(drop, nullptr, cx - R * .18, tipY + R * .42, cx - R * .78, cy - R * .86, cx - R * .92, cy - R * .36);
 CGPathAddArc(drop, nullptr, cx, cy, R, 201 * M_PI / 180, -21 * M_PI / 180, true);
 CGPathAddCurveToPoint(drop, nullptr, cx + R * .78, cy - R * .86, cx + R * .18, tipY + R * .42, cx, tipY);
 CGPathCloseSubpath(drop);
 CGContextSaveGState(ctx); shadow(ctx, -1.2, 2.8, .42); fillPath(ctx, drop, main); CGContextRestoreGState(ctx);
 // 高光渐变（上亮下透）
 CGContextSaveGState(ctx); CGContextAddPath(ctx, drop); CGContextClip(ctx);
 CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
 CGFloat comps[8] = {1, 1, 1, .28, 1, 1, 1, 0}, locs[2] = {0, 1};
 CGGradientRef g = CGGradientCreateWithColorComponents(cs, comps, locs, 2);
 CGContextDrawLinearGradient(ctx, g, CGPointMake(cx, cy + R), CGPointMake(cx, tipY), 0);
 CGGradientRelease(g); CGColorSpaceRelease(cs); CGContextRestoreGState(ctx);
 strokePath(ctx, drop, [UIColor colorWithWhite:1 alpha:.92], 1.4);
 CGPathRelease(drop);
 kindIcon(ctx, p, CGPointMake(cx, cy), R * 1.15);
}

CGImageRef tagImage(const pl::Spot& p, bool built, bool hot, CGFloat scale, CGSize* size) {
 bool zone = [p.kind isEqual:@"分区"];
 UIColor* main = hot ? cinnabar() : built ? ochre() : ash();
 if (zone) {  // 分区：品牌绿旗幅，左侧一道分区色，字距拉开
  NSDictionary* ta = attrs(song(hot ? 18 : 16), cream(), 3);
  CGSize z = textSize(p.name, ta); CGFloat h = std::ceil(z.height + 12), w = std::ceil(z.width + 30), stem = 18;
  CGSize S = CGSizeMake(w + 8, h + stem + 8); *size = S;
  NSString* name = p.name;
  return render(S, scale, ^(CGContextRef c) {
   CGFloat x0 = 4, y0 = 4 + stem;
   CGContextSaveGState(c); shadow(c, -1.5, 3.5, .45);
   CGPathRef flag = roundRect(CGRectMake(x0, y0, w, h), 3); fillPath(c, flag, hot ? cinnabar() : built ? olive() : ash()); CGPathRelease(flag);
   CGContextRestoreGState(c);
   CGContextSetFillColorWithColor(c, zoneColor(name).CGColor); CGContextFillRect(c, CGRectMake(x0, y0, 6, h));
   CGPathRef in = roundRect(CGRectMake(x0 + 9, y0 + 3, w - 12, h - 6), 2); strokePath(c, in, cream(.55), .8); CGPathRelease(in);
   drawText(c, name, ta, CGPointMake(x0 + 17, y0 + (h - z.height) * .5));
   CGContextSetFillColorWithColor(c, ochreDeep(.9).CGColor); CGContextFillRect(c, CGRectMake(S.width * .5 - 1, 6, 2, stem));
   CGContextSetFillColorWithColor(c, [UIColor colorWithWhite:0 alpha:.28].CGColor); CGContextFillEllipseInRect(c, CGRectMake(S.width * .5 - 7, 1, 14, 6));
  });
 }
 NSString* name = p.name;
 NSDictionary* a = attrs(song(hot ? 16.5 : 14.5), built || hot ? umber() : hex(0x7a7060));
 CGSize z = textSize(name, a);
 NSString* num = p.num >= 0 ? [NSString stringWithFormat:@"%d", p.num] : nil;
 NSDictionary* na = attrs(rounded(10.5, UIFontWeightBold), UIColor.whiteColor);
 CGFloat chip = num ? std::max<CGFloat>(17, textSize(num, na).width + 8) : 0;
 NSString* extra = built ? nil : @"待航拍";
 NSDictionary* ea = attrs([UIFont systemFontOfSize:9.5 weight:UIFontWeightSemibold], UIColor.whiteColor);
 CGFloat ew = extra ? std::ceil(textSize(extra, ea).width + 10) : 0;
 CGFloat ph = std::ceil(z.height + 9), pw = std::ceil(z.width + 18 + (num ? chip + 5 : 0) + (extra ? ew + 5 : 0));
 CGFloat pin = hot ? 36 : 30, pinH = pin * 1.3, gap = 3, shadowH = 6;
 CGSize S = CGSizeMake(std::max(pw, pin) + 8, ph + gap + pinH + shadowH + 6); *size = S;
 pl::Spot sp = p;
 return render(S, scale, ^(CGContextRef c) {
  CGFloat cx = S.width * .5;
  CGContextSetFillColorWithColor(c, [UIColor colorWithWhite:0 alpha:.32].CGColor); CGContextFillEllipseInRect(c, CGRectMake(cx - pin * .32, 1, pin * .64, shadowH));
  CGFloat tipY = 1 + shadowH * .5;
  drawDrop(c, sp, main, cx, tipY, pin, pinH);
  CGRect r = CGRectMake(cx - pw * .5, tipY + pinH + gap, pw, ph);
  CGContextSaveGState(c); shadow(c, -1, 3, .35);
  CGPathRef plate = roundRect(r, 5); fillPath(c, plate, cream(built || hot ? .97 : .86)); CGPathRelease(plate);
  CGContextRestoreGState(c);
  CGPathRef e = roundRect(CGRectInset(r, .75, .75), 4.5);
  CGContextSaveGState(c);
  if (!built && !hot) { CGFloat dash[2] = {3.5, 2.2}; CGContextSetLineDash(c, 0, dash, 2); }
  strokePath(c, e, main, hot ? 2 : 1.5); CGContextRestoreGState(c); CGPathRelease(e);
  CGFloat x = r.origin.x + 9;
  if (num) {
   CGRect cr = CGRectMake(x, CGRectGetMidY(r) - 8.5, chip, 17);
   CGPathRef q = roundRect(cr, 4); fillPath(c, q, main); CGPathRelease(q);
   centered(c, num, na, CGRectOffset(cr, 0, .3)); x += chip + 5;
  }
  drawText(c, name, a, CGPointMake(x, CGRectGetMidY(r) - z.height * .5)); x += z.width + 5;
  if (extra) {
   CGRect er = CGRectMake(x, CGRectGetMidY(r) - 7.5, ew, 15);
   CGPathRef q = roundRect(er, 7.5); fillPath(c, q, olive(.9)); CGPathRelease(q); centered(c, extra, ea, er);
  }
 });
}
CGImageRef crowdChipImage(NSString* name, int count, int level, CGFloat scale, CGSize* size) {
 NSDictionary* na = attrs(song(14), umber());
 NSString* lv = @[@"空闲", @"较空", @"适中", @"较挤", @"拥挤"][std::clamp(level, 0, 4)];
 NSString* cnt = count >= 0 ? [NSString stringWithFormat:@"%d人", count] : @"";  // count < 0：只显示名称 + 档位（与 Mac 引擎一致）
 NSDictionary* ca = attrs(rounded(12.5, UIFontWeightBold), crowdColor(level));
 NSDictionary* la = attrs([UIFont systemFontOfSize:10 weight:UIFontWeightSemibold], UIColor.whiteColor);
 CGSize zn = textSize(name, na), zc = textSize(cnt, ca), zl = textSize(lv, la);
 CGFloat lw = std::ceil(zl.width + 10), h = std::ceil(std::max(zn.height, zc.height) + 9);
 CGFloat w = std::ceil(9 + zn.width + 6 + (count >= 0 ? zc.width + 6 : 0) + lw + 6);
 CGSize S = CGSizeMake(w + 8, h + 8); *size = S;
 return render(S, scale, ^(CGContextRef c) {
  CGRect r = CGRectMake(4, 4, w, h);
  CGContextSaveGState(c); shadow(c, -1, 3, .35);
  CGPathRef b = roundRect(r, h * .5); fillPath(c, b, cream(.97)); CGPathRelease(b); CGContextRestoreGState(c);
  CGPathRef e = roundRect(CGRectInset(r, .75, .75), h * .5 - .75); strokePath(c, e, crowdColor(level), 1.5); CGPathRelease(e);
  CGFloat x = r.origin.x + 10;
  drawText(c, name, na, CGPointMake(x, CGRectGetMidY(r) - zn.height * .5)); x += zn.width + 6;
  drawText(c, cnt, ca, CGPointMake(x, CGRectGetMidY(r) - zc.height * .5)); x += zc.width + 6;
  CGRect lr = CGRectMake(x, CGRectGetMidY(r) - 7.5, lw, 15);
  CGPathRef q = roundRect(lr, 7.5); fillPath(c, q, crowdColor(level)); CGPathRelease(q); centered(c, lv, la, lr);
 });
}
UIImage* kindBadge(const pl::Spot& p, CGFloat d) {
 UIGraphicsImageRenderer* r = [[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(d, d)];
 return [r imageWithActions:^(UIGraphicsImageRendererContext* ctx) {
  CGContextRef c = ctx.CGContext;
  UIColor* fill = [p.kind isEqual:@"公共卫生间"] ? hex(0x2f86d6) : pl::scenic(p) ? zoneColor(p.zone) : ochre();
  CGContextSetFillColorWithColor(c, fill.CGColor); CGContextFillEllipseInRect(c, CGRectMake(0, 0, d, d));
  // kindIcon 用左下原点：翻转一次
  CGContextTranslateCTM(c, 0, d); CGContextScaleCTM(c, 1, -1);
  kindIcon(c, p, CGPointMake(d * .5, d * .5), d * .62);
 }];
}
}  // namespace st

@implementation LabelAtlasBuilder {
 id<MTLDevice> _dev; pl::Places* _places; CGFloat _scale;
 std::vector<CGImageRef> _tags; std::vector<CGSize> _sizes;
 std::vector<CGImageRef> _puffers;
}
- (instancetype)initWithDevice:(id<MTLDevice>)dev places:(pl::Places*)places scale:(CGFloat)scale puffers:(NSArray<UIImage*>*)puffers {
 if (!(self = [super init])) return nil;
 _dev = dev; _places = places; _scale = scale;
 for (auto& p : places->spots) { CGSize z; _tags.push_back(st::tagImage(p, p.core, false, scale, &z)); _sizes.push_back(z); }
 for (UIImage* im in puffers) _puffers.push_back(CGImageRetain(im.CGImage));
 return self;
}
- (void)dealloc { for (auto i : _tags) CGImageRelease(i); for (auto i : _puffers) CGImageRelease(i); }
- (void)buildInto:(yl::LabelAtlas*)A hot:(int)hot crowd:(const std::vector<yl::NavLink::Crowd>*)crowd names:(const std::vector<std::pair<std::string, float>>*)names {
 CGFloat sc = _scale; size_t n = _tags.size();
 std::vector<CGImageRef> img(_tags); std::vector<CGSize> sz(_sizes);
 CGImageRef hotImg = nullptr;
 if (hot >= 0 && hot < int(n)) { CGSize z; hotImg = st::tagImage(_places->spots[hot], _places->spots[hot].core, true, sc, &z); img[hot] = hotImg; sz[hot] = z; }
 std::vector<CGImageRef> owned;
 size_t pufferAt = img.size();
 for (auto p : _puffers) { img.push_back(p); sz.push_back(CGSizeMake(72, 72)); }
 size_t chipAt = img.size();
 if (crowd && names) for (size_t k = 0; k < crowd->size() && k < names->size(); k++) {
  auto& c = (*crowd)[k]; CGSize z;
  CGImageRef ci = st::crowdChipImage(@((*names)[k].first.c_str()), -1, gn::levelIndex(c.level), sc, &z);
  img.push_back(ci); sz.push_back(z); owned.push_back(ci);
 }
 // 货架装箱：按高度从高到低排，4096 宽；超过 8192 高（模拟器 / 老机型上限）就整体缩小再装
 std::vector<size_t> order(img.size()); for (size_t i = 0; i < order.size(); i++) order[i] = i;
 std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return sz[a].height > sz[b].height; });
 const int W = 4096; int H = 1; std::vector<CGRect> at(img.size());
 for (CGFloat shrink = 1;; shrink *= .8) {
  int x = 1, y = 1, row = 0;
  for (size_t i : order) {
   int w = int(std::ceil(sz[i].width * sc * shrink)) + 2, h = int(std::ceil(sz[i].height * sc * shrink)) + 2;
   if (x + w > W) { x = 1; y += row; row = 0; }
   at[i] = CGRectMake(x + 1, y + 1, w - 2, h - 2); x += w; row = std::max(row, h);
  }
  H = 1; while (H < y + row + 2) H <<= 1;
  if (H <= 8192 || shrink < .2) break;
 }
 std::vector<uint32_t> px(size_t(W) * H, 0);
 CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
 CGContextRef c = CGBitmapContextCreate(px.data(), W, H, 8, W * 4, cs, uint32_t(kCGImageAlphaPremultipliedFirst) | uint32_t(kCGBitmapByteOrder32Little));
 CGColorSpaceRelease(cs);
 CGContextSetInterpolationQuality(c, kCGInterpolationHigh);
 // 位图原点左下：把行号换成自上而下的纹理坐标
 for (size_t i = 0; i < img.size(); i++) { CGRect r = at[i]; CGContextDrawImage(c, CGRectMake(r.origin.x, H - r.origin.y - r.size.height, r.size.width, r.size.height), img[i]); }
 CGContextRelease(c);
 MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm_sRGB width:W height:H mipmapped:YES];
 td.usage = MTLTextureUsageShaderRead; td.storageMode = MTLStorageModeShared;
 id<MTLTexture> tex = [_dev newTextureWithDescriptor:td]; tex.label = @"名牌图集";
 [tex replaceRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0 withBytes:px.data() bytesPerRow:W * 4];
 A->tex = tex; A->w = W; A->h = H; A->hot = hot; A->sprites.clear(); A->spriteOf.assign(n, -1);
 for (size_t i = 0; i < img.size(); i++) A->sprites.push_back({float(at[i].origin.x), float(at[i].origin.y), float(at[i].size.width), float(at[i].size.height), float(sz[i].width), float(sz[i].height)});
 for (size_t i = 0; i < n; i++) A->spriteOf[i] = int(i);
 A->puffer = _puffers.size() == 5 ? int(pufferAt) : -1;
 A->crowdChip.clear(); for (size_t k = chipAt; k < img.size(); k++) A->crowdChip.push_back(int(k));
 A->needsMips = true;
 if (hotImg) CGImageRelease(hotImg);
 for (auto o : owned) CGImageRelease(o);
}
@end
