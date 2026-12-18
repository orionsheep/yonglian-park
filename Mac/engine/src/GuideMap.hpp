#pragma once
// 导览地图界面（主线程，Cocoa）：右上角小地图、全屏地图页（底图可配置切换）、左下角说明卡。
// 与飞行逻辑只通过 Input::guide（GuideLink.hpp）交换：flyTo 请求，读相机状态，stopOrbit。
// 地图内容（底图、标记、视野扇形）全部是 CALayer，由 GPU 合成；面板与列表是普通 NSView。
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#import <ImageIO/ImageIO.h>
#include <vector>
#include <cmath>
#include <algorithm>
#include "Input.hpp"
#include "GuideNav.hpp"

namespace gm {
// ---------- 坐标 ----------
struct Affine {  // X = a u + b v + c，Y = d u + e v + f
 double a=1,b=0,c=0,d=0,e=1,f=0;
 simd_double2 operator()(simd_double2 p)const{return simd_make_double2(a*p.x+b*p.y+c,d*p.x+e*p.y+f);}
 simd_double2 lin(simd_double2 p)const{return simd_make_double2(a*p.x+b*p.y,d*p.x+e*p.y);}
 double det()const{return a*e-b*d;}
 double scale()const{return std::sqrt(std::fabs(det()));}
 Affine inv()const{
  double k=1/det();Affine r;r.a=e*k;r.b=-b*k;r.d=-d*k;r.e=a*k;
  r.c=-(r.a*c+r.b*f);r.f=-(r.d*c+r.e*f);return r;
 }
};
// 最小二乘仿射 src -> dst（先去中心，经纬度这种大偏移小跨度的数据也稳定）
inline bool fit(const std::vector<simd_double2>& src,const std::vector<simd_double2>& dst,Affine& out){
 size_t n=src.size();if(n<3||dst.size()!=n)return false;
 simd_double2 ms=0,md=0;
 for(size_t i=0;i<n;i++){ms+=src[i];md+=dst[i];}
 ms/=double(n);md/=double(n);
 double sxx=0,sxy=0,syy=0,ux=0,uy=0,vx=0,vy=0;
 for(size_t i=0;i<n;i++){
  auto p=src[i]-ms,q=dst[i]-md;
  sxx+=p.x*p.x;sxy+=p.x*p.y;syy+=p.y*p.y;ux+=q.x*p.x;uy+=q.x*p.y;vx+=q.y*p.x;vy+=q.y*p.y;
 }
 double D=sxx*syy-sxy*sxy;
 if(!(D>1e-12*sxx*syy))return false;
 out.a=(ux*syy-uy*sxy)/D;out.b=(uy*sxx-ux*sxy)/D;
 out.d=(vx*syy-vy*sxy)/D;out.e=(vy*sxx-vx*sxy)/D;
 out.c=md.x-out.a*ms.x-out.b*ms.y;out.f=md.y-out.d*ms.x-out.e*ms.y;
 return true;
}
// 精细重建区（与 Movement.hpp Travel 的飞行范围一致）
constexpr double CoreLo[2]={-202,-152},CoreHi[2]={173,226};

struct Spot {
 NSString *ident,*zone,*name,*kind,*desc,*key;
 int num=-1;
 simd_double2 guide=0,world=0;
 bool core=false,geo=false;
 double lng=0,lat=0;
};
struct Map {
 NSString *name,*note;
 id image;                 // CGImage（已裁掉图例）
 CGRect crop;              // 裁剪框，单位为原图像素；图上坐标 = 原图像素坐标
 Affine toWorld,toImg;
 std::vector<simd_double2> pos;  // 每个点在这张图上的像素坐标
 simd_double2 north=simd_make_double2(0,-1);  // 图上北方向（像素坐标，y 向下）
};

// ---------- 配色与字体 ----------
inline NSColor* hex(uint32_t v,CGFloat a=1){return [NSColor colorWithSRGBRed:((v>>16)&255)/255. green:((v>>8)&255)/255. blue:(v&255)/255. alpha:a];}
inline NSColor* paper(CGFloat a=1){return hex(0xf7f4ec,a);}
inline NSColor* ink(CGFloat a=1){return hex(0x1f2a2b,a);}
inline NSColor* accent(CGFloat a=1){return hex(0xb3452c,a);}
inline NSColor* mute(CGFloat a=1){return hex(0x6f6b60,a);}
inline NSColor* line(CGFloat a=1){return hex(0xddd5c3,a);}
inline NSColor* teal(CGFloat a=1){return hex(0x0f766e,a);}
inline NSFont* song(CGFloat s,bool bold=true){
 NSFont* f=[NSFont fontWithName:bold?@"STSongti-SC-Bold":@"STSongti-SC-Regular" size:s];
 return f?:[NSFont systemFontOfSize:s weight:bold?NSFontWeightSemibold:NSFontWeightRegular];
}
inline NSFont* ui(CGFloat s,NSFontWeight w=NSFontWeightRegular){return [NSFont systemFontOfSize:s weight:w];}
inline NSFont* rounded(CGFloat s,NSFontWeight w=NSFontWeightBold){
 NSFont* f=[NSFont systemFontOfSize:s weight:w];
 NSFontDescriptor* d=[f.fontDescriptor fontDescriptorWithDesign:NSFontDescriptorSystemDesignRounded];
 return d?([NSFont fontWithDescriptor:d size:s]?:f):f;
}
inline NSColor* zoneColor(NSString* z){
 static NSDictionary* m=@{@"游乐区":@0xf79332,@"水上乐园":@0x2e3092,@"萌宠乐园·南区":@0x514264,@"萌宠乐园·北区":@0xa78a5e,
  @"小森林营地":@0x6b4631,@"作坊区":@0xf36f42,@"农家乐园":@0xa25742,@"营地小屋":@0x00a54f,@"肥米粒/萌宠乐园":@0x6d5a86,@"阳光草坪":@0x6f9a2e};
 NSNumber* v=z?m[z]:nil;return hex(v?v.unsignedIntValue:0x555555);
}
inline NSColor* colorOf(const Spot& p){
 if([p.kind isEqual:@"景点"]||[p.kind isEqual:@"营地"])return zoneColor(p.zone);
 static NSDictionary* m=@{@"公共卫生间":@0x3b82b0,@"餐饮":@0xc2410c,@"停车场":@0x1d4ed8,@"大门":@0xdc2626,@"分区":@0x334155};
 NSNumber* v=m[p.kind];return hex(v?v.unsignedIntValue:0x555555);
}
inline NSString* glyphOf(const Spot& p){
 if(p.num>=0)return [NSString stringWithFormat:@"%d",p.num];
 static NSDictionary* m=@{@"公共卫生间":@"厕",@"餐饮":@"餐",@"停车场":@"P",@"大门":@"门",@"分区":@"区"};
 return m[p.kind]?:@"·";
}
inline bool scenic(const Spot& p){return [p.kind isEqual:@"景点"]||[p.kind isEqual:@"营地"];}
inline NSString* labelOf(const Spot& p){
 if(scenic(p)&&p.zone)return p.num>=0?[NSString stringWithFormat:@"%@ %d · %@",p.zone,p.num,p.name]:[NSString stringWithFormat:@"%@ · %@",p.zone,p.name];
 return p.name;
}
inline NSString* placeOf(const Spot& p){  // 说明卡上的「分区 · 编号」
 if(scenic(p)&&p.zone)return p.num>=0?[NSString stringWithFormat:@"%@ · %d 号",p.zone,p.num]:p.zone;
 if([p.kind isEqual:@"分区"])return @"园区分区";
 return p.kind;
}
inline yl::GuideKind flyKind(const Spot& p){
 if([p.kind isEqual:@"分区"])return yl::GuideKind::Zone;
 if([p.kind isEqual:@"大门"])return yl::GuideKind::Gate;
 return yl::GuideKind::Spot;
}
struct Filter{NSString* name;bool(*test)(const Spot&);};
inline const std::vector<Filter>& filters(){
 static std::vector<Filter> f={
  {@"全部",[](const Spot&){return true;}},
  {@"游乐区",[](const Spot&p){return [p.zone isEqual:@"游乐区"];}},
  {@"水上乐园",[](const Spot&p){return [p.zone isEqual:@"水上乐园"];}},
  {@"萌宠·北区",[](const Spot&p){return [p.zone isEqual:@"萌宠乐园·北区"];}},
  {@"萌宠·南区",[](const Spot&p){return [p.zone isEqual:@"萌宠乐园·南区"];}},
  {@"农家乐园",[](const Spot&p){return [p.zone isEqual:@"农家乐园"];}},
  {@"作坊区",[](const Spot&p){return [p.zone isEqual:@"作坊区"];}},
  {@"营地",[](const Spot&p){return [p.zone isEqual:@"小森林营地"]||[p.kind isEqual:@"营地"];}},
  {@"卫生间",[](const Spot&p){return [p.kind isEqual:@"公共卫生间"];}},
  {@"餐饮",[](const Spot&p){return [p.kind isEqual:@"餐饮"];}},
  {@"大门·停车",[](const Spot&p){return [p.kind isEqual:@"大门"]||[p.kind isEqual:@"停车场"];}},
 };
 return f;
}
inline int kindOrder(NSString* k){
 static NSArray* o=@[@"分区",@"大门",@"景点",@"营地",@"餐饮",@"公共卫生间",@"停车场"];
 NSUInteger i=[o indexOfObject:k];return i==NSNotFound?99:int(i);
}
// 搜索：名称/分区/编号/类别连写包含，或「分区 编号」形式（游乐区 4）
inline bool matches(const Spot& p,NSString* q){
 NSString* n=[[q componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] componentsJoinedByString:@""];
 if(!n.length)return true;
 if([p.key rangeOfString:n options:NSCaseInsensitiveSearch].location!=NSNotFound)return true;
 NSUInteger e=n.length;while(e>0&&isdigit([n characterAtIndex:e-1]))e--;
 if(e==n.length||p.num<0)return false;
 int num=[[n substringFromIndex:e] intValue];if(num!=p.num)return false;
 NSString* head=[n substringToIndex:e];if(!head.length)return true;
 return [[NSString stringWithFormat:@"%@%@",p.zone?:@"",p.kind] rangeOfString:head].location!=NSNotFound;
}

// ---------- 位图渲染（标记、标签都预渲染成 CGImage，按屏幕倍率） ----------
inline id render(NSSize size,CGFloat scale,void(^draw)(void)){
 size_t W=std::max<size_t>(1,size_t(std::ceil(size.width*scale))),H=std::max<size_t>(1,size_t(std::ceil(size.height*scale)));
 CGColorSpaceRef cs=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
 CGContextRef c=CGBitmapContextCreate(nullptr,W,H,8,0,cs,uint32_t(kCGImageAlphaPremultipliedFirst)|uint32_t(kCGBitmapByteOrder32Little));
 CGColorSpaceRelease(cs);
 CGContextScaleCTM(c,scale,scale);
 [NSGraphicsContext saveGraphicsState];
 NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithCGContext:c flipped:NO];
 draw();
 [NSGraphicsContext restoreGraphicsState];
 CGImageRef img=CGBitmapContextCreateImage(c);CGContextRelease(c);
 return CFBridgingRelease(img);
}
inline void centered(NSString* t,NSDictionary* a,NSRect r){
 NSSize z=[t sizeWithAttributes:a];
 [t drawAtPoint:NSMakePoint(NSMidX(r)-z.width*.5,NSMidY(r)-z.height*.5) withAttributes:a];
}
constexpr CGFloat BadgeD=22,BadgePad=3;  // 标记圆直径与阴影留白（点）
inline void badge(NSString* g,NSColor* fill,NSRect r,bool shadow){
 [NSGraphicsContext saveGraphicsState];
 if(shadow){NSShadow* s=[NSShadow new];s.shadowOffset=NSMakeSize(0,-1);s.shadowBlurRadius=2.2;s.shadowColor=[NSColor colorWithWhite:0 alpha:.38];[s set];}
 NSBezierPath* o=[NSBezierPath bezierPathWithOvalInRect:r];[fill setFill];[o fill];
 [NSGraphicsContext restoreGraphicsState];
 NSBezierPath* rim=[NSBezierPath bezierPathWithOvalInRect:NSInsetRect(r,.8,.8)];rim.lineWidth=1.6;[[NSColor colorWithWhite:1 alpha:.95] setStroke];[rim stroke];
 CGFloat d=r.size.width,fs=g.length<=1?d*.56:g.length==2?d*.5:d*.4;
 centered(g,@{NSFontAttributeName:rounded(fs),NSForegroundColorAttributeName:NSColor.whiteColor},NSOffsetRect(r,0,.3));
}
inline id badgeImage(const Spot& p,CGFloat scale){
 CGFloat S=BadgeD+2*BadgePad;
 return render(NSMakeSize(S,S),scale,^{badge(glyphOf(p),colorOf(p),NSMakeRect(BadgePad,BadgePad,BadgeD,BadgeD),true);});
}
inline id plateImage(NSString* t,CGFloat scale,NSSize* size){
 NSDictionary* a=@{NSFontAttributeName:song(14),NSForegroundColorAttributeName:ink()};
 NSSize z=[t sizeWithAttributes:a];NSSize S=NSMakeSize(std::ceil(z.width+20),std::ceil(z.height+10));*size=S;
 return render(S,scale,^{
  NSRect r=NSMakeRect(3,3,S.width-6,S.height-6);
  [NSGraphicsContext saveGraphicsState];
  NSShadow* s=[NSShadow new];s.shadowOffset=NSMakeSize(0,-1);s.shadowBlurRadius=2.5;s.shadowColor=[NSColor colorWithWhite:0 alpha:.3];[s set];
  NSBezierPath* b=[NSBezierPath bezierPathWithRoundedRect:r xRadius:4 yRadius:4];[paper(.94) setFill];[b fill];
  [NSGraphicsContext restoreGraphicsState];
  NSBezierPath* e=[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(r,.5,.5) xRadius:4 yRadius:4];e.lineWidth=1;[ink(.28) setStroke];[e stroke];
  centered(t,a,r);
 });
}
inline id pillImage(NSString* t,CGFloat fs,NSColor* bg,NSColor* fg,CGFloat scale,NSSize* size){
 NSDictionary* a=@{NSFontAttributeName:ui(fs,NSFontWeightMedium),NSForegroundColorAttributeName:fg};
 NSSize z=[t sizeWithAttributes:a];NSSize S=NSMakeSize(std::ceil(z.width+fs*1.3+6),std::ceil(z.height+fs*.55+6));*size=S;
 return render(S,scale,^{
  NSRect r=NSMakeRect(3,3,S.width-6,S.height-6);
  [NSGraphicsContext saveGraphicsState];
  NSShadow* s=[NSShadow new];s.shadowOffset=NSMakeSize(0,-1);s.shadowBlurRadius=2.5;s.shadowColor=[NSColor colorWithWhite:0 alpha:.35];[s set];
  [bg setFill];[[NSBezierPath bezierPathWithRoundedRect:r xRadius:r.size.height*.5 yRadius:r.size.height*.5] fill];
  [NSGraphicsContext restoreGraphicsState];
  centered(t,a,r);
 });
}
inline id puckImage(CGFloat scale){  // 相机位置：白底圆点 + 指向前方的箭头（画成朝上）
 return render(NSMakeSize(30,30),scale,^{
  [NSGraphicsContext saveGraphicsState];
  NSShadow* s=[NSShadow new];s.shadowOffset=NSMakeSize(0,-1);s.shadowBlurRadius=3;s.shadowColor=[NSColor colorWithWhite:0 alpha:.45];[s set];
  [NSColor.whiteColor setFill];[[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(7,7,16,16)] fill];
  [NSGraphicsContext restoreGraphicsState];
  [accent() setFill];[[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(10,10,10,10)] fill];
  NSBezierPath* t=[NSBezierPath bezierPath];[t moveToPoint:NSMakePoint(15,29)];[t lineToPoint:NSMakePoint(9.5,21.5)];[t lineToPoint:NSMakePoint(20.5,21.5)];[t closePath];
  [NSColor.whiteColor setFill];[t fill];
  NSBezierPath* u=[NSBezierPath bezierPath];[u moveToPoint:NSMakePoint(15,27.4)];[u lineToPoint:NSMakePoint(11.2,22.3)];[u lineToPoint:NSMakePoint(18.8,22.3)];[u closePath];
  [accent() setFill];[u fill];
 });
}
inline id pinImage(CGFloat scale){  // 地图上自由选点
 return render(NSMakeSize(28,28),scale,^{
  [NSGraphicsContext saveGraphicsState];
  NSShadow* s=[NSShadow new];s.shadowOffset=NSMakeSize(0,-1);s.shadowBlurRadius=2.5;s.shadowColor=[NSColor colorWithWhite:0 alpha:.4];[s set];
  [teal() setFill];[[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(5,5,18,18)] fill];
  [NSGraphicsContext restoreGraphicsState];
  NSBezierPath* r=[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(5.8,5.8,16.4,16.4)];r.lineWidth=1.6;[NSColor.whiteColor setStroke];[r stroke];
  [NSColor.whiteColor setFill];[[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(11,11,6,6)] fill];
 });
}
// 场景内地标标签：沿用「i永联」小程序地图的标注语言——赭金水滴图钉 + 白色线描类别图标 + 白底描边名牌，选中变朱红。
// 三维里改成「名牌在上、图钉在下、针尖落地」，针尖下有一小块地面投影，读得出它钉在哪儿。分区名用品牌绿的竖幅旗。
namespace yl_style {
inline NSColor* ochre(CGFloat a=1){return hex(0xa97515,a);}     // 小程序图钉赭金
inline NSColor* ochreDeep(CGFloat a=1){return hex(0x7d5410,a);}
inline NSColor* cinnabar(CGFloat a=1){return hex(0xac0000,a);}  // 选中朱红
inline NSColor* olive(CGFloat a=1){return hex(0x6e8f3e,a);}     // 品牌绿
inline NSColor* cream(CGFloat a=1){return hex(0xfffcf3,a);}
inline NSColor* umber(CGFloat a=1){return hex(0x4a3410,a);}     // 名牌字色
inline NSColor* ash(CGFloat a=1){return hex(0xa79d8c,a);}       // 未建模
inline NSColor* wheat(CGFloat a=1){return hex(0xf0e3bc,a);}     // 小程序选中格、侧边按钮的麦黄
inline NSColor* inkBrown(CGFloat a=1){return hex(0x3c2a12,a);}  // 列表标题字色
inline NSColor* note(CGFloat a=1){return hex(0x7a6a55,a);}      // 列表副标题字色
}
// ---- 小程序的宣纸底与橄榄绿纹理：程序生成一次，四方连续，作为图案色铺满 ----
namespace tex {
inline uint32_t rnd(uint32_t& s){s^=s<<13;s^=s>>17;s^=s<<5;return s;}
inline double fr(uint32_t& s){return (rnd(s)&0xffffff)/double(0x1000000);}
// 在 N×N 的四方连续画布上画：每样东西画 9 次（上下左右偏移一个 N），接缝看不出
inline NSImage* make(int N,uint32_t base,uint32_t seed,bool olive){
 CGColorSpaceRef cs=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
 CGContextRef c=CGBitmapContextCreate(nullptr,N,N,8,0,cs,kCGImageAlphaPremultipliedLast);
 auto col=[&](uint32_t v,double a){CGFloat k[4]={((v>>16)&255)/255.,((v>>8)&255)/255.,(v&255)/255.,a};return CGColorCreate(cs,k);};
 CGColorRef b=col(base,1);CGContextSetFillColorWithColor(c,b);CGContextFillRect(c,CGRectMake(0,0,N,N));CGColorRelease(b);
 uint32_t s=seed;
 auto wrap=[&](auto draw){for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){CGContextSaveGState(c);CGContextTranslateCTM(c,dx*N,dy*N);draw();CGContextRestoreGState(c);}};
 if(olive){  // 斑驳：深浅色软斑
  for(int k=0;k<70;k++){
   double x=fr(s)*N,y=fr(s)*N,r=N*(.05+.16*fr(s));bool light=fr(s)<.5;
   CGFloat comps[8]={light?.56:.36,light?.66:.50,light?.33:.19,light?.22:.2, light?.56:.36,light?.66:.50,light?.33:.19,0};
   CGGradientRef g=CGGradientCreateWithColorComponents(cs,comps,nullptr,2);
   wrap([&]{CGContextDrawRadialGradient(c,g,CGPointMake(x,y),0,CGPointMake(x,y),r,0);});
   CGGradientRelease(g);
  }
 }
 // 细碎的纸点
 for(int k=0;k<N*N/60;k++){
  double x=fr(s)*N,y=fr(s)*N,r=.4+fr(s)*(olive?.9:1.1);bool dark=fr(s)<.7;
  CGColorRef p=olive?col(dark?0x405a1c:0xa9c27a,.10+.12*fr(s)):col(dark?0x8a7350:0xffffff,dark?.05+.10*fr(s):.35);
  CGContextSetFillColorWithColor(c,p);CGContextFillEllipseInRect(c,CGRectMake(x-r,y-r,2*r,2*r));CGColorRelease(p);
 }
 // 纤维：短而弯的细线
 int fibers=olive?320:900;
 for(int k=0;k<fibers;k++){
  double x=fr(s)*N,y=fr(s)*N,L=N*(.008+.035*fr(s)),a=fr(s)*6.2832,bend=(fr(s)-.5)*L*.35;
  double x1=x+cos(a)*L,y1=y+sin(a)*L,mx=(x+x1)/2-sin(a)*bend,my=(y+y1)/2+cos(a)*bend;
  bool dark=fr(s)<.75;
  CGColorRef p=olive?col(dark?0x3d561a:0xb8cf8c,.08+.08*fr(s)):col(dark?0x7d6648:0xffffff,dark?.06+.09*fr(s):.45);
  CGFloat w=.45+fr(s)*(olive?.8:.9);
  wrap([&]{CGContextSetStrokeColorWithColor(c,p);CGContextSetLineWidth(c,w);CGContextSetLineCap(c,kCGLineCapRound);
   CGContextMoveToPoint(c,x,y);CGContextAddQuadCurveToPoint(c,mx,my,x1,y1);CGContextStrokePath(c);});
  CGColorRelease(p);
 }
 CGImageRef im=CGBitmapContextCreateImage(c);CGContextRelease(c);CGColorSpaceRelease(cs);
 NSImage* r=[[NSImage alloc] initWithCGImage:im size:NSMakeSize(N/2,N/2)];CGImageRelease(im);  // 2× 像素，Retina 下清晰
 return r;
}
}
inline NSColor* paperTex(){static NSColor* c=[NSColor colorWithPatternImage:tex::make(768,0xf1ead9,0x9e3779b9u,false)];return c;}
inline NSColor* oliveTex(){static NSColor* c=[NSColor colorWithPatternImage:tex::make(512,0x6e8f3e,0x2545f491u,true)];return c;}
// SF Symbols 实心图标，按给定颜色着色
inline NSImage* symbol(NSString* n,CGFloat pt,NSColor* col,NSFontWeight w=NSFontWeightSemibold){
 NSImage* i=[NSImage imageWithSystemSymbolName:n accessibilityDescription:nil];if(!i)return nil;
 NSImageSymbolConfiguration* cf=[[NSImageSymbolConfiguration configurationWithPointSize:pt weight:w] configurationByApplyingConfiguration:[NSImageSymbolConfiguration configurationWithPaletteColors:@[col]]];
 return [i imageWithSymbolConfiguration:cf];
}
namespace yl_style {
}
// 白色线描类别图标（画在以 c 为中心、边长 d 的方框内）
inline void kindIcon(const Spot& p,NSPoint c,CGFloat d){
 [NSColor.whiteColor set];
 auto P=[&](CGFloat x,CGFloat y){return NSMakePoint(c.x+x*d,c.y+y*d);};
 NSBezierPath* b=[NSBezierPath bezierPath];b.lineWidth=std::max(1.2,d*.1);b.lineCapStyle=NSLineCapStyleRound;b.lineJoinStyle=NSLineJoinStyleRound;
 NSString* k=p.kind;
 if([k isEqual:@"餐饮"]){  // 叉 + 刀
  for(CGFloat x:{-.3,-.18,-.06}){[b moveToPoint:P(x,.36)];[b lineToPoint:P(x,.12)];}
  [b moveToPoint:P(-.3,.12)];[b curveToPoint:P(-.06,.12) controlPoint1:P(-.3,-.02) controlPoint2:P(-.06,-.02)];
  [b moveToPoint:P(-.18,.02)];[b lineToPoint:P(-.18,-.38)];
  [b moveToPoint:P(.2,-.38)];[b lineToPoint:P(.2,.36)];[b curveToPoint:P(.2,-.02) controlPoint1:P(.36,.26) controlPoint2:P(.36,.04)];
  [b stroke];
 }else if([k isEqual:@"营地"]){  // 帐篷
  [b moveToPoint:P(-.38,-.3)];[b lineToPoint:P(0,.34)];[b lineToPoint:P(.38,-.3)];[b closePath];
  [b moveToPoint:P(0,-.3)];[b lineToPoint:P(-.1,-.06)];[b moveToPoint:P(0,-.3)];[b lineToPoint:P(.1,-.06)];[b stroke];
 }else if([k isEqual:@"大门"]){  // 牌坊
  [b moveToPoint:P(-.4,.26)];[b lineToPoint:P(.4,.26)];[b moveToPoint:P(-.32,.12)];[b lineToPoint:P(.32,.12)];
  [b moveToPoint:P(-.24,.26)];[b lineToPoint:P(-.24,-.36)];[b moveToPoint:P(.24,.26)];[b lineToPoint:P(.24,-.36)];[b stroke];
 }else if([k isEqual:@"公共卫生间"]||[k isEqual:@"停车场"]){
  NSString* t=[k isEqual:@"停车场"]?@"P":@"WC";
  centered(t,@{NSFontAttributeName:rounded(t.length>1?d*.42:d*.62,NSFontWeightHeavy),NSForegroundColorAttributeName:NSColor.whiteColor},NSMakeRect(c.x-d*.5,c.y-d*.5,d,d));
 }else if([p.zone hasPrefix:@"萌宠"]){  // 爪印
  [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(c.x-d*.22,c.y-d*.36,d*.44,d*.36)] fill];
  for(auto q:{simd_make_double2(-.3,.04),simd_make_double2(-.11,.24),simd_make_double2(.11,.24),simd_make_double2(.3,.04)})
   [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(c.x+q.x*d-d*.09,c.y+q.y*d-d*.1,d*.18,d*.21)] fill];
 }else if([p.zone isEqual:@"水上乐园"]){  // 两道浪
  for(CGFloat y:{.12,-.16}){
   [b moveToPoint:P(-.4,y)];
   [b curveToPoint:P(0,y) controlPoint1:P(-.3,y+.2) controlPoint2:P(-.1,y+.2)];
   [b curveToPoint:P(.4,y) controlPoint1:P(.1,y-.2) controlPoint2:P(.3,y-.2)];
  }
  [b stroke];
 }else if([p.zone isEqual:@"游乐区"]){  // 小摩天轮
  [b appendBezierPathWithOvalInRect:NSMakeRect(c.x-d*.3,c.y-d*.18,d*.6,d*.6)];
  for(int k=0;k<4;k++){double a=k*M_PI/4;[b moveToPoint:P(.3*cos(a),.12+.3*sin(a))];[b lineToPoint:P(-.3*cos(a),.12-.3*sin(a))];}
  [b moveToPoint:P(-.22,-.4)];[b lineToPoint:P(0,.12)];[b lineToPoint:P(.22,-.4)];[b stroke];
 }else if([p.zone isEqual:@"农家乐园"]||[p.zone isEqual:@"作坊区"]){  // 麦穗
  [b moveToPoint:P(0,-.42)];[b lineToPoint:P(0,.4)];[b stroke];
  for(CGFloat y:{-.1,.08,.26})for(int sgn:{-1,1}){
   NSAffineTransform* t=[NSAffineTransform transform];[t translateXBy:c.x+sgn*d*.11 yBy:c.y+y*d];[t rotateByDegrees:-sgn*35];
   NSBezierPath* g=[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(-d*.07,-d*.13,d*.14,d*.26)];[g transformUsingAffineTransform:t];[g fill];
  }
  [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(c.x-d*.07,c.y+d*.34,d*.14,d*.2)] fill];
 }else{  // 景点：打卡小旗
  [b moveToPoint:P(-.2,-.38)];[b lineToPoint:P(-.2,.38)];[b stroke];
  NSBezierPath* f=[NSBezierPath bezierPath];[f moveToPoint:P(-.2,.38)];[f lineToPoint:P(.34,.2)];[f lineToPoint:P(-.2,.02)];[f closePath];[f fill];
 }
}
// 水滴图钉：圆头 + 下尖，针尖在 (cx,tipY)，圆头直径 pin、总高 pinH，图钉内画类别图标
inline void drawDrop(const Spot& p,NSColor* main,CGFloat cx,CGFloat tipY,CGFloat pin,CGFloat pinH){
 CGFloat R=pin*.5,cy=tipY+pinH-R;
 NSBezierPath* drop=[NSBezierPath bezierPath];
 [drop moveToPoint:NSMakePoint(cx,tipY)];
 [drop curveToPoint:NSMakePoint(cx-R*.92,cy-R*.36) controlPoint1:NSMakePoint(cx-R*.18,tipY+R*.42) controlPoint2:NSMakePoint(cx-R*.78,cy-R*.86)];
 [drop appendBezierPathWithArcWithCenter:NSMakePoint(cx,cy) radius:R startAngle:201 endAngle:-21 clockwise:YES];
 [drop curveToPoint:NSMakePoint(cx,tipY) controlPoint1:NSMakePoint(cx+R*.78,cy-R*.86) controlPoint2:NSMakePoint(cx+R*.18,tipY+R*.42)];
 [drop closePath];
 [NSGraphicsContext saveGraphicsState];
 NSShadow* sh=[NSShadow new];sh.shadowOffset=NSMakeSize(0,-1.2);sh.shadowBlurRadius=2.8;sh.shadowColor=[NSColor colorWithWhite:0 alpha:.42];[sh set];
 [main setFill];[drop fill];
 [NSGraphicsContext restoreGraphicsState];
 NSGradient* g=[[NSGradient alloc] initWithStartingColor:[NSColor colorWithWhite:1 alpha:.28] endingColor:[NSColor colorWithWhite:1 alpha:0]];
 [g drawInBezierPath:drop angle:-90];
 drop.lineWidth=1.4;[[NSColor colorWithWhite:1 alpha:.92] setStroke];[drop stroke];
 kindIcon(p,NSMakePoint(cx,cy),R*1.15);
}
constexpr CGFloat TagStem=7;
// 客流牌：奶白圆角牌，左侧档位色点，名称 + 人数 + 档位
inline NSColor* crowdColor(int k){static const uint32_t c[5]={0x6e8f3e,0x93a73c,0xc99a22,0xd2692a,0xac0000};return hex(c[std::clamp(k,0,4)]);}
inline id crowdChipImage(NSString* name,int level,CGFloat scale,NSSize* size){  // 只写名称与档位，不写人数
 using namespace yl_style;
 NSDictionary* na=@{NSFontAttributeName:song(14),NSForegroundColorAttributeName:umber()};
 NSString* lv=@[@"空闲",@"较空",@"适中",@"较挤",@"拥挤"][std::clamp(level,0,4)];
 NSDictionary* la=@{NSFontAttributeName:ui(10.5,NSFontWeightSemibold),NSForegroundColorAttributeName:NSColor.whiteColor};
 NSSize zn=[name sizeWithAttributes:na],zl=[lv sizeWithAttributes:la];
 CGFloat lw=std::ceil(zl.width+12),h=std::ceil(zn.height+9),w=std::ceil(10+zn.width+7+lw+5);
 NSSize S=NSMakeSize(w+8,h+8+7);*size=S;
 return render(S,scale,^{
  NSRect r=NSMakeRect(4,4+7,w,h);
  [NSGraphicsContext saveGraphicsState];
  NSShadow* sh=[NSShadow new];sh.shadowOffset=NSMakeSize(0,-1);sh.shadowBlurRadius=3;sh.shadowColor=[NSColor colorWithWhite:0 alpha:.35];[sh set];
  NSBezierPath* b=[NSBezierPath bezierPathWithRoundedRect:r xRadius:h*.5 yRadius:h*.5];
  [b moveToPoint:NSMakePoint(NSMidX(r)-6,NSMinY(r)+.5)];[b lineToPoint:NSMakePoint(NSMidX(r),4)];[b lineToPoint:NSMakePoint(NSMidX(r)+6,NSMinY(r)+.5)];
  [cream(.97) setFill];[b fill];
  [NSGraphicsContext restoreGraphicsState];
  NSBezierPath* e=[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(r,.75,.75) xRadius:h*.5-.75 yRadius:h*.5-.75];e.lineWidth=1.5;[crowdColor(level) setStroke];[e stroke];
  [name drawAtPoint:NSMakePoint(r.origin.x+10,NSMidY(r)-zn.height*.5) withAttributes:na];
  NSRect lr=NSMakeRect(r.origin.x+10+zn.width+7,NSMidY(r)-8,lw,16);[crowdColor(level) setFill];[[NSBezierPath bezierPathWithRoundedRect:lr xRadius:8 yRadius:8] fill];centered(lv,la,lr);
 });
}
inline id tagImage(const Spot& p,bool built,bool hot,CGFloat scale,NSSize* size){
 using namespace yl_style;
 bool zone=[p.kind isEqual:@"分区"];
 NSColor* main=hot?cinnabar():built?ochre():ash();
 if(zone){  // 分区：品牌绿旗幅，左侧一道分区色，字距拉开
  NSMutableAttributedString* t=[[NSMutableAttributedString alloc] initWithString:p.name attributes:@{NSFontAttributeName:song(hot?18:16),NSForegroundColorAttributeName:cream(),NSKernAttributeName:@3}];
  NSSize z=t.size;CGFloat h=std::ceil(z.height+12),w=std::ceil(z.width+30),stem=18;
  NSSize S=NSMakeSize(w+8,h+stem+8);*size=S;
  return render(S,scale,^{
   CGFloat x0=4,y0=4+stem;
   [NSGraphicsContext saveGraphicsState];
   NSShadow* sh=[NSShadow new];sh.shadowOffset=NSMakeSize(0,-1.5);sh.shadowBlurRadius=3.5;sh.shadowColor=[NSColor colorWithWhite:0 alpha:.45];[sh set];
   NSBezierPath* flag=[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x0,y0,w,h) xRadius:3 yRadius:3];
   [(hot?cinnabar():built?olive():ash()) setFill];[flag fill];
   [NSGraphicsContext restoreGraphicsState];
   [zoneColor(p.name) setFill];NSRectFill(NSMakeRect(x0,y0,6,h));
   NSBezierPath* in=[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x0+9,y0+3,w-12,h-6) xRadius:2 yRadius:2];in.lineWidth=.8;[cream(.55) setStroke];[in stroke];
   [t drawAtPoint:NSMakePoint(x0+17,y0+(h-z.height)*.5)];
   [ochreDeep(.9) setFill];NSRectFill(NSMakeRect(S.width*.5-1,6,2,stem));       // 旗杆
   [[NSColor colorWithWhite:0 alpha:.28] setFill];[[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(S.width*.5-7,1,14,6)] fill];
  });
 }
 NSString* name=p.name;
 NSDictionary* a=@{NSFontAttributeName:song(hot?16.5:14.5),NSForegroundColorAttributeName:built||hot?umber():hex(0x7a7060)};
 NSSize z=[name sizeWithAttributes:a];
 NSString* num=p.num>=0?[NSString stringWithFormat:@"%d",p.num]:nil;
 NSDictionary* na=@{NSFontAttributeName:rounded(10.5,NSFontWeightBold),NSForegroundColorAttributeName:NSColor.whiteColor};
 CGFloat chip=num?std::max<CGFloat>(17,[num sizeWithAttributes:na].width+8):0;
 NSString* extra=built?nil:@"待航拍";
 NSDictionary* ea=@{NSFontAttributeName:ui(9.5,NSFontWeightSemibold),NSForegroundColorAttributeName:NSColor.whiteColor};
 CGFloat ew=extra?std::ceil([extra sizeWithAttributes:ea].width+10):0;
 CGFloat ph=std::ceil(z.height+9),pw=std::ceil(z.width+18+(num?chip+5:0)+(extra?ew+5:0));
 CGFloat pin=hot?36:30,pinH=pin*1.3,gap=3,shadowH=6;
 NSSize S=NSMakeSize(std::max(pw,pin)+8,ph+gap+pinH+shadowH+6);*size=S;
 return render(S,scale,^{
  CGFloat cx=S.width*.5;
  // 地面投影
  [[NSColor colorWithWhite:0 alpha:.32] setFill];[[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(cx-pin*.32,1,pin*.64,shadowH)] fill];
  CGFloat tipY=1+shadowH*.5;
  drawDrop(p,main,cx,tipY,pin,pinH);
  // 名牌：白底、主色描边；编号用实心小圆角块，未建模加一枚「待航拍」
  NSRect r=NSMakeRect(cx-pw*.5,tipY+pinH+gap,pw,ph);
  [NSGraphicsContext saveGraphicsState];
  NSShadow* s2=[NSShadow new];s2.shadowOffset=NSMakeSize(0,-1);s2.shadowBlurRadius=3;s2.shadowColor=[NSColor colorWithWhite:0 alpha:.35];[s2 set];
  NSBezierPath* plate=[NSBezierPath bezierPathWithRoundedRect:r xRadius:5 yRadius:5];[cream(built||hot?.97:.86) setFill];[plate fill];
  [NSGraphicsContext restoreGraphicsState];
  NSBezierPath* e=[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(r,.75,.75) xRadius:4.5 yRadius:4.5];e.lineWidth=hot?2:1.5;
  if(!built&&!hot){CGFloat dash[2]={3.5,2.2};[e setLineDash:dash count:2 phase:0];}
  [main setStroke];[e stroke];
  CGFloat x=r.origin.x+9;
  if(num){
   NSRect cr=NSMakeRect(x,NSMidY(r)-8.5,chip,17);
   [main setFill];[[NSBezierPath bezierPathWithRoundedRect:cr xRadius:4 yRadius:4] fill];
   centered(num,na,NSOffsetRect(cr,0,.3));x+=chip+5;
  }
  [name drawAtPoint:NSMakePoint(x,NSMidY(r)-z.height*.5) withAttributes:a];x+=z.width+5;
  if(extra){
   NSRect er=NSMakeRect(x,NSMidY(r)-7.5,ew,15);
   [olive(.9) setFill];[[NSBezierPath bezierPathWithRoundedRect:er xRadius:7.5 yRadius:7.5] fill];centered(extra,ea,er);
  }
 });
}
// 每类地标在场景里显示的最远距离（米）；分区名远处也显示
inline float tagRange(const Spot& p){
 if([p.kind isEqual:@"分区"])return 1e9;
 if([p.kind isEqual:@"大门"])return 900;
 if(scenic(p))return 420;
 return 160;  // 卫生间、餐饮、停车场：走近才显示
}
inline int tagPriority(const Spot& p){
 if([p.kind isEqual:@"分区"])return 0;
 if([p.kind isEqual:@"大门"])return 1;
 if(scenic(p))return 2;
 return 3;
}
} // namespace gm

// ======================= 数据 =======================
@interface GMData : NSObject
{
@public
 std::vector<gm::Spot> spots;
 std::vector<gm::Map> maps;
 gm::Affine guideToWorld,wgsToWorld,worldToWgs;
 bool geo;
 int coreCount;
 NSString* problem;
}
- (instancetype)initWithRoot:(NSString*)root;
@end

@implementation GMData
static gm::Affine gmAffine(id v,bool* ok){
 *ok=false;gm::Affine A;
 if(![v isKindOfClass:NSArray.class]||[v count]<2)return A;
 NSArray *r0=v[0],*r1=v[1];
 if(![r0 isKindOfClass:NSArray.class]||![r1 isKindOfClass:NSArray.class]||r0.count<3||r1.count<3)return A;
 A.a=[r0[0] doubleValue];A.b=[r0[1] doubleValue];A.c=[r0[2] doubleValue];
 A.d=[r1[0] doubleValue];A.e=[r1[1] doubleValue];A.f=[r1[2] doubleValue];
 *ok=std::fabs(A.det())>1e-12;return A;
}
static bool gmPair(id v,simd_double2* out){
 if(![v isKindOfClass:NSArray.class]||[v count]<2)return false;
 *out=simd_make_double2([v[0] doubleValue],[v[1] doubleValue]);return true;
}
- (instancetype)initWithRoot:(NSString*)root{
 if(!(self=[super init]))return nil;
 NSString* dir=[root stringByAppendingPathComponent:@"guide"];
 NSData* raw=[NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"points.json"]];
 NSDictionary* js=raw?[NSJSONSerialization JSONObjectWithData:raw options:0 error:nil]:nil;
 if(![js isKindOfClass:NSDictionary.class]){problem=@"缺少 guide/points.json";return self;}
 bool ok=false;guideToWorld=gmAffine(js[@"guideToWorld"],&ok);
 auto text=[](id v)->NSString*{return [v isKindOfClass:NSString.class]?v:nil;};
 std::vector<simd_double2> ll,ww;
 for(NSDictionary* p in js[@"points"]){
  if(![p isKindOfClass:NSDictionary.class])continue;
  gm::Spot s;
  s.ident=text(p[@"id"])?:@"";s.zone=text(p[@"zone"]);s.name=text(p[@"name"])?:@"";s.kind=text(p[@"kind"])?:@"景点";s.desc=text(p[@"desc"]);
  if([p[@"num"] isKindOfClass:NSNumber.class])s.num=[p[@"num"] intValue];
  s.guide=simd_make_double2([p[@"x"] doubleValue],[p[@"y"] doubleValue]);
  if(!gmPair(p[@"world"],&s.world))s.world=guideToWorld(s.guide);
  s.core=s.world.x>=gm::CoreLo[0]&&s.world.x<=gm::CoreHi[0]&&s.world.y>=gm::CoreLo[1]&&s.world.y<=gm::CoreHi[1];
  if([p[@"core"] isKindOfClass:NSNumber.class])s.core=[p[@"core"] boolValue];
  simd_double2 g;
  if(gmPair(p[@"wgs84"],&g)){s.geo=true;s.lng=g.x;s.lat=g.y;ll.push_back(g);ww.push_back(guideToWorld(s.guide));}
  s.key=[NSString stringWithFormat:@"%@%@%@%@",s.name,s.zone?:@"",s.num>=0?@(s.num).stringValue:@"",s.kind];
  coreCount+=s.core;
  spots.push_back(s);
 }
 geo=gm::fit(ll,ww,wgsToWorld);
 if(geo)worldToWgs=wgsToWorld.inv();
 // 底图：guide/maps.json，没有就用 map.png + guideToWorld
 NSData* mraw=[NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"maps.json"]];
 NSDictionary* mj=mraw?[NSJSONSerialization JSONObjectWithData:mraw options:0 error:nil]:nil;
 NSArray* defs=[mj isKindOfClass:NSDictionary.class]&&[mj[@"maps"] isKindOfClass:NSArray.class]?mj[@"maps"]:nil;
 if(!defs.count)defs=@[@{@"name":@"导览图",@"file":@"map.png",@"toWorld":@"guide",@"note":@"园区手绘导览图"}];
 for(NSDictionary* d in defs){
  if(![d isKindOfClass:NSDictionary.class])continue;
  NSString* file=text(d[@"file"]);if(!file)continue;
  NSURL* url=[NSURL fileURLWithPath:[dir stringByAppendingPathComponent:file]];
  CGImageSourceRef src=CGImageSourceCreateWithURL((__bridge CFURLRef)url,nullptr);
  if(!src){NSLog(@"导览地图：读不到底图 %@",file);continue;}
  CGImageRef full=CGImageSourceCreateImageAtIndex(src,0,nullptr);CFRelease(src);
  if(!full)continue;
  double W=CGImageGetWidth(full),H=CGImageGetHeight(full);
  CGRect crop=CGRectMake(0,0,W,H);
  NSArray* c=d[@"crop"];
  if([c isKindOfClass:NSArray.class]&&c.count==4)crop=CGRectMake([c[0] doubleValue],[c[1] doubleValue],[c[2] doubleValue],[c[3] doubleValue]);
  else if(!d[@"crop"]&&[file isEqual:@"map.png"]&&W==1238&&H==1750)crop=CGRectMake(116,0,1006,1380);  // 默认导览图：去掉白边与下方图例
  crop=CGRectIntersection(crop,CGRectMake(0,0,W,H));
  gm::Map m;m.name=text(d[@"name"])?:file;m.note=text(d[@"note"]);m.crop=crop;
  m.image=CFBridgingRelease(CGImageCreateWithImageInRect(full,crop));CGImageRelease(full);
  // 对应关系：toWorld = "guide" | [[a,b,c],[d,e,f]]；或 controls = [{img:[u,v], world|guide|wgs84:[..]}...]
  bool have=false;
  id tw=d[@"toWorld"];
  if([tw isEqual:@"guide"]){m.toWorld=guideToWorld;have=ok;}
  else if(tw){m.toWorld=gmAffine(tw,&have);}
  if(!have&&[d[@"controls"] isKindOfClass:NSArray.class]){
   std::vector<simd_double2> a,b;
   for(NSDictionary* k in d[@"controls"]){
    simd_double2 u,w;
    if(![k isKindOfClass:NSDictionary.class]||!gmPair(k[@"img"],&u))continue;
    if(gmPair(k[@"world"],&w)){}
    else if(gmPair(k[@"guide"],&w)&&ok)w=guideToWorld(w);
    else if(gmPair(k[@"wgs84"],&w)&&geo)w=wgsToWorld(w);
    else continue;
    a.push_back(u);b.push_back(w);
   }
   have=gm::fit(a,b,m.toWorld);
   if(!have)NSLog(@"导览地图：%@ 的控制点不足 3 个或共线",m.name);
  }
  if(!have){if(!ok)continue;m.toWorld=guideToWorld;}
  m.toImg=m.toWorld.inv();
  for(auto& s:spots)m.pos.push_back(m.toImg(guideToWorld(s.guide)));
  if(geo){auto n=m.toImg.lin(simd_make_double2(wgsToWorld.b,wgsToWorld.e));m.north=simd_normalize(n);}
  maps.push_back(m);
 }
 if(maps.empty())problem=@"没有可用的底图";
 return self;
}
@end

// ======================= 按钮 =======================
@interface GMButton : NSButton
{
@public
 NSColor *bg,*bgHot,*bgOn,*fg,*fgOn,*edge;
 NSFont* font;
 BOOL on,hot;
 CGFloat radius;
 void(^tap)(void);
 NSTrackingArea* track;
}
+ (instancetype)title:(NSString*)t tap:(void(^)(void))tap;
- (void)styleDark;
- (void)styleAccent;
- (CGFloat)fitWidth:(CGFloat)pad;
@end
@implementation GMButton
+ (instancetype)title:(NSString*)t tap:(void(^)(void))tap{
 GMButton* b=[[self alloc] initWithFrame:NSMakeRect(0,0,80,28)];
 b.title=t;b->tap=tap;b.bordered=NO;b.refusesFirstResponder=YES;b.target=b;b.action=@selector(fire:);
 b->bg=NSColor.whiteColor;b->bgHot=gm::hex(0xefe9db);b->bgOn=gm::ink();b->fg=gm::ink();b->fgOn=gm::paper();b->edge=gm::line();
 b->font=gm::ui(13,NSFontWeightMedium);b->radius=8;
 return b;
}
- (void)styleDark{bg=gm::ink(.92);bgHot=gm::ink();fg=gm::paper();edge=nil;}
- (void)styleAccent{bg=gm::accent();bgHot=gm::hex(0xc4553a);fg=NSColor.whiteColor;edge=nil;}
- (void)fire:(id)s{if(tap)tap();}
- (BOOL)acceptsFirstMouse:(NSEvent*)e{return YES;}
- (CGFloat)fitWidth:(CGFloat)pad{return std::ceil([self.title sizeWithAttributes:@{NSFontAttributeName:font}].width+2*pad);}
- (void)updateTrackingAreas{
 if(track)[self removeTrackingArea:track];
 track=[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited|NSTrackingActiveInKeyWindow|NSTrackingInVisibleRect owner:self userInfo:nil];
 [self addTrackingArea:track];[super updateTrackingAreas];
}
- (void)mouseEntered:(NSEvent*)e{hot=YES;[self setNeedsDisplay:YES];}
- (void)mouseExited:(NSEvent*)e{hot=NO;[self setNeedsDisplay:YES];}
- (void)drawRect:(NSRect)r{
 NSRect b=NSInsetRect(self.bounds,.5,.5);
 CGFloat rr=std::min(radius,b.size.height*.5);
 NSBezierPath* p=[NSBezierPath bezierPathWithRoundedRect:b xRadius:rr yRadius:rr];
 NSColor* f=on?bgOn:(hot?bgHot:bg);
 if(self.isHighlighted){NSColor* h=[f blendedColorWithFraction:.12 ofColor:NSColor.blackColor];if(h)f=h;}
 [f setFill];[p fill];
 if(edge&&!on){p.lineWidth=1;[edge setStroke];[p stroke];}
 gm::centered(self.title,@{NSFontAttributeName:font,NSForegroundColorAttributeName:on?fgOn:fg},NSOffsetRect(self.bounds,0,self.isFlipped?-.5:.5));
}
@end

// 纸色圆角面板（翻转坐标，便于自上而下排版）；吞掉鼠标事件，不让它落到游戏视图
@interface GMPaper : NSView
{
@public
 CGFloat corner;
}
@end
@implementation GMPaper
- (instancetype)initWithFrame:(NSRect)r{
 if((self=[super initWithFrame:r])){
  corner=14;
  self.wantsLayer=YES;self.layer.backgroundColor=gm::hex(0xf1ead9,.97).CGColor;self.layer.cornerRadius=14;
  self.layer.shadowColor=NSColor.blackColor.CGColor;self.layer.shadowOpacity=.42;self.layer.shadowRadius=18;self.layer.shadowOffset=CGSizeMake(0,-8);
  self.appearance=[NSAppearance appearanceNamed:NSAppearanceNameAqua];
 }
 return self;
}
- (BOOL)isFlipped{return YES;}
- (void)setFrameSize:(NSSize)s{[super setFrameSize:s];self.layer.cornerRadius=corner;CGPathRef p=CGPathCreateWithRoundedRect(self.bounds,std::min(corner,s.height*.5),std::min(corner,s.height*.5),nullptr);self.layer.shadowPath=p;CGPathRelease(p);}
- (void)drawRect:(NSRect)r{  // 宣纸底
 CGFloat k=std::min(corner,self.bounds.size.height*.5);
 [NSGraphicsContext saveGraphicsState];
 [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:k yRadius:k] addClip];
 [gm::paperTex() set];NSRectFill(self.bounds);
 [NSGraphicsContext restoreGraphicsState];
}
- (void)mouseDown:(NSEvent*)e{}
- (void)mouseUp:(NSEvent*)e{}
- (void)mouseDragged:(NSEvent*)e{}
- (void)rightMouseDown:(NSEvent*)e{}
- (void)scrollWheel:(NSEvent*)e{}
- (void)mouseMoved:(NSEvent*)e{}
@end

inline NSTextField* gmLabel(NSView* parent,NSFont* f,NSColor* c){
 NSTextField* t=[NSTextField labelWithString:@""];t.font=f;t.textColor=c;t.lineBreakMode=NSLineBreakByTruncatingTail;
 t.drawsBackground=NO;t.bezeled=NO;t.editable=NO;t.selectable=NO;[parent addSubview:t];return t;
}

// 小徽章视图（说明卡里用）
@interface GMBadge : NSView
{@public NSString* glyph;NSColor* fill;}
@end
@implementation GMBadge
- (void)drawRect:(NSRect)r{if(glyph)gm::badge(glyph,fill?:gm::mute(),NSInsetRect(self.bounds,1,1),false);}
@end

// 指北针：needle 为图上北方向（视图坐标，y 向上）
@interface GMCompass : NSView
{@public simd_double2 north;}
@end
@implementation GMCompass
- (void)drawRect:(NSRect)r{
 NSRect b=NSInsetRect(self.bounds,1.5,1.5);
 [gm::paper(.92) setFill];NSBezierPath* c=[NSBezierPath bezierPathWithOvalInRect:b];[c fill];c.lineWidth=1;[gm::ink(.25) setStroke];[c stroke];
 NSPoint o=NSMakePoint(NSMidX(b),NSMidY(b));CGFloat L=b.size.width*.36,w=b.size.width*.12;
 simd_double2 n=simd_length(north)>0?simd_normalize(north):simd_make_double2(0,1),p=simd_make_double2(-n.y,n.x);
 auto P=[&](double f,double s){return NSMakePoint(o.x+n.x*f+p.x*s,o.y+n.y*f+p.y*s);};
 NSBezierPath* t=[NSBezierPath bezierPath];[t moveToPoint:P(L,0)];[t lineToPoint:P(0,w)];[t lineToPoint:P(0,-w)];[t closePath];[gm::accent() setFill];[t fill];
 NSBezierPath* s=[NSBezierPath bezierPath];[s moveToPoint:P(-L,0)];[s lineToPoint:P(0,w)];[s lineToPoint:P(0,-w)];[s closePath];[gm::ink(.55) setFill];[s fill];
 if(b.size.width>=30){
  NSDictionary* a=@{NSFontAttributeName:gm::ui(8.5,NSFontWeightBold),NSForegroundColorAttributeName:gm::accent()};
  NSPoint q=P(L+6.5,0);gm::centered(@"N",a,NSMakeRect(q.x-6,q.y-6,12,12));
 }
}
@end

// 比例尺
@interface GMScale : NSView
{@public double metersPerPoint;}
@end
@implementation GMScale
- (void)drawRect:(NSRect)r{
 if(!(metersPerPoint>0))return;
 double want=self.bounds.size.width*.7*metersPerPoint,len=10;
 for(double v:{5.,10.,20.,25.,50.,100.,200.,250.,500.,1000.})if(v<=want)len=v;
 CGFloat px=len/metersPerPoint,y=5,x=4;
 NSBezierPath* p=[NSBezierPath bezierPath];[p moveToPoint:NSMakePoint(x,y+5)];[p lineToPoint:NSMakePoint(x,y)];[p lineToPoint:NSMakePoint(x+px,y)];[p lineToPoint:NSMakePoint(x+px,y+5)];
 p.lineWidth=4;[[NSColor colorWithWhite:1 alpha:.85] setStroke];[p stroke];p.lineWidth=1.6;[gm::ink() setStroke];[p stroke];
 NSString* t=len>=1000?[NSString stringWithFormat:@"%.0f km",len/1000]:[NSString stringWithFormat:@"%.0f m",len];
 NSShadow* s=[NSShadow new];s.shadowBlurRadius=2;s.shadowColor=[NSColor colorWithWhite:1 alpha:1];s.shadowOffset=NSZeroSize;
 [t drawAtPoint:NSMakePoint(x+px+5,y-3) withAttributes:@{NSFontAttributeName:gm::ui(11,NSFontWeightSemibold),NSForegroundColorAttributeName:gm::ink(),NSShadowAttributeName:s}];
}
@end

// ======================= 地图画布 =======================
// 屏幕（y 向下）= 图上像素 * s + (tx,ty)；图层坐标 y 向上，Y = H - 屏幕y
@interface GMCanvas : NSView
{
@public
 GMData* data; int mapIndex;
 double s,tx,ty,followScale,fitScale;
 BOOL follow,userMoved,dragging,moved;
 CALayer *imageLayer,*markRoot,*nameRoot,*puck,*tip,*pin;
 CAGradientLayer* cone; CAShapeLayer *itinerary,*planEdge;
 std::vector<int> studyIDs;
 std::shared_ptr<const std::vector<simd_float2>> planned;
 CAShapeLayer *coneMask,*coreShape,*hitShape,*selRing,*selPulse,*hoverRing;
 NSMutableArray<CALayer*>* marks; NSMutableArray<CALayer*>* names;
 std::vector<NSSize> markSize;
 int hover,selected; std::vector<char> lit; bool anyLit;
 simd_double2 cam; double camAz,camFov; bool camOn;
 bool hasFree; simd_double2 freeWorld;
 NSPoint down; double downTx,downTy;
 CGFloat imageScale;
 NSTrackingArea* track;
 void(^onPick)(int); void(^onFree)(simd_double2); void(^onClick)(void); void(^onView)(void);
}
- (instancetype)initWithData:(GMData*)d follow:(BOOL)f;
- (void)setMap:(int)i;
- (void)place;
- (void)fit;
- (void)zoomBy:(double)f;
- (void)centerOn:(int)i minScale:(double)ms;
- (void)setCamera:(simd_double2)c az:(double)az fov:(double)fov on:(bool)on;
- (void)setSelected:(int)i;
- (void)setHover:(int)i;
- (void)setLit:(const std::vector<int>&)rows all:(bool)all;
- (double)metersPerPoint;
@end

@implementation GMCanvas
- (instancetype)initWithData:(GMData*)d follow:(BOOL)f{
 if(!(self=[super initWithFrame:NSMakeRect(0,0,200,200)]))return nil;
 data=d;follow=f;hover=selected=-1;s=1;followScale=1.05;camFov=65;imageScale=0;
 self.wantsLayer=YES;
 CALayer* L=self.layer;L.masksToBounds=YES;L.backgroundColor=gm::hex(0xe4ddcb).CGColor;
 auto shape=[&](NSColor* stroke,NSColor* fill,CGFloat w){
  CAShapeLayer* q=[CAShapeLayer layer];q.strokeColor=stroke.CGColor;q.fillColor=fill?fill.CGColor:nil;q.lineWidth=w;[L addSublayer:q];return q;
 };
 imageLayer=[CALayer layer];imageLayer.minificationFilter=kCAFilterTrilinear;imageLayer.magnificationFilter=kCAFilterLinear;
 imageLayer.contentsGravity=kCAGravityResize;[L addSublayer:imageLayer];
 coreShape=shape(gm::ink(.6),[NSColor colorWithWhite:1 alpha:.07],1.3);coreShape.lineDashPattern=@[@6,@4];
 hitShape=shape(gm::accent(.9),[NSColor colorWithWhite:1 alpha:.3],2);
 planEdge=shape(gm::paper(),nil,8);
 planEdge.lineJoin=kCALineJoinRound;planEdge.lineCap=kCALineCapRound;
 itinerary=shape(gm::hex(0xd84e17),nil,4.5);
 itinerary.lineJoin=kCALineJoinRound;itinerary.lineCap=kCALineCapRound;
 markRoot=[CALayer layer];[L addSublayer:markRoot];
 nameRoot=[CALayer layer];[L addSublayer:nameRoot];
 hoverRing=shape(gm::ink(.85),[NSColor colorWithWhite:1 alpha:.25],2);hoverRing.hidden=YES;
 selPulse=shape(gm::accent(),nil,2.5);selPulse.hidden=YES;
 selRing=shape(gm::accent(),nil,2.6);selRing.hidden=YES;
 CABasicAnimation* g=[CABasicAnimation animationWithKeyPath:@"transform.scale"];g.fromValue=@1;g.toValue=@2.1;
 CABasicAnimation* o=[CABasicAnimation animationWithKeyPath:@"opacity"];o.fromValue=@.9;o.toValue=@0;
 CAAnimationGroup* pg=[CAAnimationGroup animation];pg.animations=@[g,o];pg.duration=1.5;pg.repeatCount=HUGE_VALF;pg.removedOnCompletion=NO;
 pg.timingFunction=[CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
 [selPulse addAnimation:pg forKey:@"pulse"];
 pin=[CALayer layer];pin.bounds=CGRectMake(0,0,28,28);pin.hidden=YES;[L addSublayer:pin];
 cone=[CAGradientLayer layer];cone.type=kCAGradientLayerRadial;cone.startPoint=CGPointMake(.5,.5);cone.endPoint=CGPointMake(1,1);
 cone.colors=@[(id)gm::accent(.62).CGColor,(id)gm::accent(.34).CGColor,(id)gm::accent(0).CGColor];cone.locations=@[@0,@.55,@1];
 coneMask=[CAShapeLayer layer];coneMask.fillColor=NSColor.blackColor.CGColor;cone.mask=coneMask;[L addSublayer:cone];
 puck=[CALayer layer];puck.bounds=CGRectMake(0,0,30,30);[L addSublayer:puck];
 tip=[CALayer layer];tip.hidden=YES;tip.anchorPoint=CGPointMake(.5,0);[L addSublayer:tip];
 marks=[NSMutableArray new];names=[NSMutableArray new];
 for(size_t i=0;i<data->spots.size();i++){
  CALayer* m=[CALayer layer];m.contentsGravity=kCAGravityResize;m.minificationFilter=kCAFilterTrilinear;[markRoot addSublayer:m];[marks addObject:m];
  [names addObject:(CALayer*)[NSNull null]];
 }
 markSize.assign(data->spots.size(),NSMakeSize(28,28));
 lit.assign(data->spots.size(),0);
 return self;
}
- (BOOL)acceptsFirstMouse:(NSEvent*)e{return YES;}
- (void)images{
 CGFloat sc=self.window?self.window.backingScaleFactor:2;
 if(sc==imageScale)return;imageScale=sc;
 for(CALayer* q in self.layer.sublayers)q.contentsScale=sc;
 coneMask.contentsScale=sc;
 for(size_t i=0;i<data->spots.size();i++){
  auto& p=data->spots[i];
  if([p.kind isEqual:@"分区"]){NSSize z;marks[i].contents=gm::plateImage(p.name,sc,&z);markSize[i]=z;}
  else{marks[i].contents=gm::badgeImage(p,sc);markSize[i]=NSMakeSize(gm::BadgeD+2*gm::BadgePad,gm::BadgeD+2*gm::BadgePad);}
  marks[i].contentsScale=sc;
  if(names[i]!=(id)[NSNull null]){[names[i] removeFromSuperlayer];names[i]=(CALayer*)[NSNull null];}
 }
 puck.contents=gm::puckImage(sc);puck.contentsScale=sc;
 pin.contents=gm::pinImage(sc);pin.contentsScale=sc;
 [self place];
}
- (void)viewDidMoveToWindow{[super viewDidMoveToWindow];if(self.window)[self images];}
- (void)viewDidChangeBackingProperties{[super viewDidChangeBackingProperties];[self images];}
- (void)setMap:(int)i{
 if(i<0||i>=int(data->maps.size()))return;
 mapIndex=i;imageLayer.contents=data->maps[i].image;
 if(!follow){userMoved=NO;[self fit];}else [self place];
}
- (void)setFrameSize:(NSSize)z{
 NSSize old=self.bounds.size;[super setFrameSize:z];
 [CATransaction begin];[CATransaction setDisableActions:YES];
 markRoot.frame=nameRoot.frame=self.bounds;
 [CATransaction commit];
 if(follow){[self place];return;}
 if(!userMoved||old.width<1){[self fit];return;}
 tx+=(z.width-old.width)*.5;ty+=(z.height-old.height)*.5;[self clampView];[self place];
}
- (CGPoint)screen:(simd_double2)p{return CGPointMake(p.x*s+tx,self.bounds.size.height-(p.y*s+ty));}
- (simd_double2)img:(NSPoint)q{return simd_make_double2((q.x-tx)/s,(self.bounds.size.height-q.y-ty)/s);}
- (double)metersPerPoint{return data->maps.empty()?0:data->maps[mapIndex].toWorld.scale()/s;}
- (void)fit{
 if(data->maps.empty())return;
 auto& m=data->maps[mapIndex];NSSize z=self.bounds.size;
 if(z.width<10||z.height<10)return;
 fitScale=std::min(z.width/m.crop.size.width,z.height/m.crop.size.height)*.96;s=fitScale;
 tx=z.width*.5-CGRectGetMidX(m.crop)*s;ty=z.height*.5-CGRectGetMidY(m.crop)*s;
 [self place];
}
- (void)focusStudy {
 [self fit];if(!planned||planned->empty()||data->maps.empty())return;
 auto& m=data->maps[mapIndex];NSSize z=self.bounds.size;
 simd_double2 lo=1e9,hi=-1e9;
 auto include=[&](simd_double2 pt){lo=simd_min(lo,pt);hi=simd_max(hi,pt);};
 for(auto p:*planned)include(m.toImg(simd_make_double2(p.x,p.y)));
 for(int i:studyIDs)include(m.pos[i]);
 s=std::clamp(std::min((z.width-190)/std::max(1.,hi.x-lo.x),(z.height-130)/std::max(1.,hi.y-lo.y)),fitScale,5.);
 tx=z.width*.5-30-(lo.x+hi.x)*s*.5;ty=z.height*.5-(lo.y+hi.y)*s*.5;
 userMoved=YES;[self clampView];[self place];
}
- (void)clampView{
 if(follow||data->maps.empty())return;
 auto& m=data->maps[mapIndex];NSSize z=self.bounds.size;
 double x0=m.crop.origin.x*s+tx,x1=x0+m.crop.size.width*s,y0=m.crop.origin.y*s+ty,y1=y0+m.crop.size.height*s;
 double mx=std::min(140.,z.width*.35),my=std::min(140.,z.height*.35);
 if(x1<mx)tx+=mx-x1;if(x0>z.width-mx)tx-=x0-(z.width-mx);
 if(y1<my)ty+=my-y1;if(y0>z.height-my)ty-=y0-(z.height-my);
}
- (void)zoomAt:(NSPoint)q to:(double)ns{
 double lo=follow?.35:fitScale*.8,hi=follow?4.5:6;
 ns=std::clamp(ns,lo,hi);
 if(follow){followScale=ns;s=ns;[self place];return;}
 simd_double2 u=[self img:q];double H=self.bounds.size.height;
 s=ns;tx=q.x-u.x*s;ty=(H-q.y)-u.y*s;userMoved=YES;[self clampView];[self place];
}
- (void)zoomBy:(double)f{[self zoomAt:NSMakePoint(NSMidX(self.bounds),NSMidY(self.bounds)) to:s*f];}
- (void)centerOn:(int)i minScale:(double)ms{
 if(i<0||data->maps.empty())return;
 if(s<ms)s=std::min(ms,6.);
 auto u=data->maps[mapIndex].pos[i];NSSize z=self.bounds.size;
 tx=z.width*.5-u.x*s;ty=z.height*.5-u.y*s;userMoved=YES;[self clampView];[self place];
}
- (CGFloat)markD{return follow?std::clamp(14*s,9.,15.):std::clamp(30*s,12.,24.);}
- (bool)showNames{return !follow&&s>=1.25;}
- (CALayer*)nameLayer:(int)i{
 if(names[i]!=(id)[NSNull null])return names[i];
 CALayer* q=[CALayer layer];NSSize z;
 q.contents=gm::pillImage(data->spots[i].name,11.5,gm::ink(.86),NSColor.whiteColor,imageScale?:2,&z);
 q.contentsScale=imageScale?:2;q.bounds=CGRectMake(0,0,z.width,z.height);q.anchorPoint=CGPointMake(0,.5);
 [nameRoot addSublayer:q];names[i]=q;return q;
}
- (void)place{
 if(data->maps.empty()||self.bounds.size.width<2)return;
 auto& m=data->maps[mapIndex];NSSize z=self.bounds.size;
 if(follow){s=followScale;auto c=m.toImg(cam);tx=z.width*.5-c.x*s;ty=z.height*.5-c.y*s;}
 [CATransaction begin];[CATransaction setDisableActions:YES];
 imageLayer.frame=CGRectMake(m.crop.origin.x*s+tx,z.height-(CGRectGetMaxY(m.crop)*s+ty),m.crop.size.width*s,m.crop.size.height*s);
 if(planned){
  CGMutablePathRef line=CGPathCreateMutable();bool first=true;
  for(auto p:*planned){CGPoint pt=[self screen:m.toImg(simd_make_double2(p.x,p.y))];
   if(first)CGPathMoveToPoint(line,nullptr,pt.x,pt.y);else CGPathAddLineToPoint(line,nullptr,pt.x,pt.y);
   first=false;
  }
  planEdge.path=itinerary.path=line;CGPathRelease(line);
 }else planEdge.path=itinerary.path=nil;
 // 精细重建区边界
 CGMutablePathRef cp=CGPathCreateMutable();
 double cx[4]={gm::CoreLo[0],gm::CoreHi[0],gm::CoreHi[0],gm::CoreLo[0]},cy[4]={gm::CoreLo[1],gm::CoreLo[1],gm::CoreHi[1],gm::CoreHi[1]};
 for(int k=0;k<4;k++){CGPoint q=[self screen:m.toImg(simd_make_double2(cx[k],cy[k]))];if(k)CGPathAddLineToPoint(cp,nullptr,q.x,q.y);else CGPathMoveToPoint(cp,nullptr,q.x,q.y);}
 CGPathCloseSubpath(cp);coreShape.path=cp;CGPathRelease(cp);
 CGFloat d=[self markD],k=d/gm::BadgeD,kz=follow?std::clamp(s*.9,.55,.8):std::clamp(s*1.5,.62,1.05);
 bool names_=[self showNames];
 CGMutablePathRef hp=CGPathCreateMutable();int nh=0;
 for(size_t i=0;i<data->spots.size();i++){
  CGPoint q=[self screen:m.pos[i]];
  bool zone=[data->spots[i].kind isEqual:@"分区"];
  CGFloat f=zone?kz:k;
  CALayer* mk=marks[i];mk.position=q;mk.bounds=CGRectMake(0,0,markSize[i].width*f,markSize[i].height*f);
  bool onPlan=planned&&std::find(studyIDs.begin(),studyIDs.end(),int(i))!=studyIDs.end();
  mk.opacity=planned?(onPlan?1:.17):(anyLit&&!lit[i]?.22:1);
  mk.zPosition=lit[i]?2:zone?1:0;
  if(anyLit&&lit[i]&&!zone&&nh<60){CGPathAddEllipseInRect(hp,nullptr,CGRectMake(q.x-d*.5-4,q.y-d*.5-4,d+8,d+8));nh++;}
  bool showN=planned?onPlan:names_&&!zone&&(!anyLit||lit[i]);
  if(showN){CALayer* n=[self nameLayer:int(i)];n.hidden=NO;n.position=CGPointMake(q.x+d*.5+2,q.y);}
  else if(names[i]!=(id)[NSNull null])names[i].hidden=YES;
 }
 hitShape.path=hp;CGPathRelease(hp);
 auto ring=[&](CAShapeLayer* r,int i,CGFloat extra){
  if(i<0){r.hidden=YES;return;}
  r.hidden=NO;CGPoint q=[self screen:m.pos[i]];
  CGFloat R=[data->spots[i].kind isEqual:@"分区"]?std::max(markSize[i].width,markSize[i].height)*kz*.5+3:d*.5+extra;
  r.position=q;CGPathRef p=CGPathCreateWithEllipseInRect(CGRectMake(-R,-R,2*R,2*R),nullptr);r.path=p;CGPathRelease(p);
 };
 ring(hoverRing,hover,4);ring(selRing,selected,5);ring(selPulse,selected,5);
 pin.hidden=!hasFree;if(hasFree)pin.position=[self screen:m.toImg(freeWorld)];
 [self placeCamera];
 [CATransaction commit];
 if(onView)onView();
}
- (void)placeCamera{
 if(data->maps.empty())return;
 auto& m=data->maps[mapIndex];
 cone.hidden=puck.hidden=!camOn;if(!camOn)return;
 CGPoint C=[self screen:m.toImg(cam)];
 double az=camAz*M_PI/180;auto di=m.toImg.lin(simd_make_double2(std::sin(az),std::cos(az)));
 double phi=std::atan2(-di.y,di.x),half=std::clamp(camFov*M_PI/360,.15,1.2);
 CGFloat R=follow?std::min(self.bounds.size.width*.34,78.):std::clamp(60*std::sqrt(s),46.,92.);
 cone.frame=CGRectMake(C.x-R,C.y-R,2*R,2*R);coneMask.frame=cone.bounds;
 CGMutablePathRef p=CGPathCreateMutable();CGPathMoveToPoint(p,nullptr,R,R);CGPathAddArc(p,nullptr,R,R,R,phi-half,phi+half,false);CGPathCloseSubpath(p);
 coneMask.path=p;CGPathRelease(p);
 puck.position=C;puck.transform=CATransform3DMakeRotation(phi-M_PI_2,0,0,1);
}
- (void)setCamera:(simd_double2)c az:(double)az fov:(double)fov on:(bool)on{
 cam=c;camAz=az;camFov=fov;camOn=on;
 if(follow)[self place];
 else{[CATransaction begin];[CATransaction setDisableActions:YES];[self placeCamera];[CATransaction commit];}
}
- (void)setSelected:(int)i{selected=i;[self place];}
- (void)setHover:(int)i{if(hover==i)return;hover=i;[self place];}
- (void)setLit:(const std::vector<int>&)rows all:(bool)all{
 std::fill(lit.begin(),lit.end(),0);anyLit=!all;
 if(!all)for(int i:rows)lit[i]=1;
 [self place];
}
- (int)nearest:(NSPoint)q{
 if(data->maps.empty())return -1;
 auto& m=data->maps[mapIndex];CGFloat d=[self markD],kz=std::clamp(s*1.5,.62,1.05);
 int best=-1,zone=-1;double bd=std::max(13.,d*.5+3);
 for(size_t i=0;i<data->spots.size();i++){
  if(anyLit&&!lit[i])continue;
  CGPoint p=[self screen:m.pos[i]];
  if([data->spots[i].kind isEqual:@"分区"]){
   if(std::fabs(p.x-q.x)<=markSize[i].width*kz*.5-2&&std::fabs(p.y-q.y)<=markSize[i].height*kz*.5-2)zone=int(i);
   continue;
  }
  double e=std::hypot(p.x-q.x,p.y-q.y);if(e<bd){bd=e;best=int(i);}
 }
 return best>=0?best:zone;
}
- (void)showTip:(int)i at:(NSPoint)q{
 if(i<0){tip.hidden=YES;return;}
 auto& p=data->spots[i];NSSize z;
 NSString* t=gm::labelOf(p);if(!p.core)t=[t stringByAppendingString:@"  · 外围"];
 [CATransaction begin];[CATransaction setDisableActions:YES];
 tip.contents=gm::pillImage(t,13,gm::ink(.94),NSColor.whiteColor,imageScale?:2,&z);tip.contentsScale=imageScale?:2;
 tip.bounds=CGRectMake(0,0,z.width,z.height);
 CGPoint c=[self screen:data->maps[mapIndex].pos[i]];
 CGFloat x=std::clamp(c.x,z.width*.5+4,self.bounds.size.width-z.width*.5-4),y=c.y+[self markD]*.5+6;
 if(y+z.height>self.bounds.size.height-4)y=c.y-[self markD]*.5-6-z.height;
 tip.position=CGPointMake(x,y);tip.hidden=NO;
 [CATransaction commit];
}
- (void)updateTrackingAreas{
 if(track)[self removeTrackingArea:track];
 track=[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseMoved|NSTrackingMouseEnteredAndExited|NSTrackingActiveInKeyWindow|NSTrackingInVisibleRect|NSTrackingCursorUpdate owner:self userInfo:nil];
 [self addTrackingArea:track];[super updateTrackingAreas];
}
- (void)cursorUpdate:(NSEvent*)e{[(follow||hover>=0?NSCursor.pointingHandCursor:NSCursor.openHandCursor) set];}
- (void)mouseMoved:(NSEvent*)e{
 if(follow){[NSCursor.pointingHandCursor set];return;}
 NSPoint q=[self convertPoint:e.locationInWindow fromView:nil];
 int i=[self nearest:q];[self setHover:i];[self showTip:i at:q];
 [(i>=0?NSCursor.pointingHandCursor:NSCursor.openHandCursor) set];
}
- (void)mouseExited:(NSEvent*)e{if(!dragging){[self setHover:-1];tip.hidden=YES;}}
- (void)mouseDown:(NSEvent*)e{down=[self convertPoint:e.locationInWindow fromView:nil];downTx=tx;downTy=ty;moved=NO;dragging=YES;}
- (void)mouseDragged:(NSEvent*)e{
 NSPoint q=[self convertPoint:e.locationInWindow fromView:nil];
 if(!moved&&std::hypot(q.x-down.x,q.y-down.y)>4)moved=YES;
 if(!moved||follow)return;
 tx=downTx+(q.x-down.x);ty=downTy-(q.y-down.y);userMoved=YES;
 [self clampView];tip.hidden=YES;[self place];[NSCursor.closedHandCursor set];
}
- (void)mouseUp:(NSEvent*)e{
 dragging=NO;
 if(moved){[NSCursor.openHandCursor set];return;}
 if(follow){if(onClick)onClick();return;}
 NSPoint q=[self convertPoint:e.locationInWindow fromView:nil];
 int i=[self nearest:q];
 if(i>=0){if(onPick)onPick(i);}
 else if(onFree&&!data->maps.empty())onFree(data->maps[mapIndex].toWorld([self img:q]));
}
- (void)rightMouseDown:(NSEvent*)e{}
- (void)scrollWheel:(NSEvent*)e{
 NSPoint q=[self convertPoint:e.locationInWindow fromView:nil];
 bool trackpad=e.hasPreciseScrollingDeltas&&(e.phase!=NSEventPhaseNone||e.momentumPhase!=NSEventPhaseNone);
 if(trackpad&&!follow&&!(e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagOption))){
  tx+=e.scrollingDeltaX;ty+=e.scrollingDeltaY;userMoved=YES;[self clampView];tip.hidden=YES;[self place];return;
 }
 double dy=e.scrollingDeltaY*(e.hasPreciseScrollingDeltas?.012:.14);
 [self zoomAt:q to:s*std::exp(std::clamp(dy,-.6,.6))];
}
- (void)magnifyWithEvent:(NSEvent*)e{
 [self zoomAt:[self convertPoint:e.locationInWindow fromView:nil] to:s*(1+e.magnification)];
}
@end

// ======================= 点位列表 =======================
@interface GMList : NSView
{
@public
 GMData* data; std::vector<int> rows; int hot,active,current;
 void(^onPick)(int); void(^onHover)(int);
 NSTrackingArea* track;
}
- (void)setRows:(std::vector<int>)r;
- (void)reveal;
@end
@implementation GMList
static constexpr CGFloat RowH=44,ListPad=4;
- (BOOL)isFlipped{return YES;}
- (BOOL)acceptsFirstMouse:(NSEvent*)e{return YES;}
- (void)setRows:(std::vector<int>)r{
 rows=std::move(r);hot=-1;active=rows.empty()?-1:0;
 CGFloat w=self.superview?self.superview.bounds.size.width:self.frame.size.width;
 [self setFrameSize:NSMakeSize(w,std::max(RowH*rows.size()+2*ListPad,self.superview?self.superview.bounds.size.height:0.))];
 [self scrollPoint:NSZeroPoint];[self setNeedsDisplay:YES];
}
- (NSRect)rowRect:(int)k{return NSMakeRect(4,ListPad+k*RowH,self.bounds.size.width-8,RowH-2);}
- (void)reveal{if(active>=0)[self scrollRectToVisible:NSInsetRect([self rowRect:active],0,-6)];}
- (void)drawRect:(NSRect)dirty{
 int n=int(rows.size());if(!n){
  gm::centered(@"没有符合的点位",@{NSFontAttributeName:gm::ui(13),NSForegroundColorAttributeName:gm::mute()},NSMakeRect(0,20,self.bounds.size.width,30));return;
 }
 int a=std::max(0,int((dirty.origin.y-ListPad)/RowH)),b=std::min(n-1,int((NSMaxY(dirty)-ListPad)/RowH));
 NSMutableParagraphStyle* ps=[NSMutableParagraphStyle new];ps.lineBreakMode=NSLineBreakByTruncatingTail;
 for(int k=a;k<=b;k++){
  auto& p=data->spots[rows[k]];NSRect r=[self rowRect:k];
  if(k==active||k==hot){
   [(k==active?gm::hex(0xe5ddca):gm::hex(0xede8dc)) setFill];[[NSBezierPath bezierPathWithRoundedRect:r xRadius:9 yRadius:9] fill];
   if(k==active){[gm::accent() setFill];[[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(r.origin.x,r.origin.y+9,3,r.size.height-18) xRadius:1.5 yRadius:1.5] fill];}
  }
  NSRect bd=NSMakeRect(r.origin.x+11,NSMidY(r)-12,24,24);
  [NSGraphicsContext saveGraphicsState];
  NSAffineTransform* t=[NSAffineTransform transform];[t translateXBy:0 yBy:NSMaxY(bd)+NSMinY(bd)];[t scaleXBy:1 yBy:-1];[t concat];  // 徽章按 y 向上画
  gm::badge(gm::glyphOf(p),gm::colorOf(p),bd,false);
  [NSGraphicsContext restoreGraphicsState];
  CGFloat x=NSMaxX(bd)+10,right=NSMaxX(r)-10;
  if(!p.core){
   NSDictionary* ta=@{NSFontAttributeName:gm::ui(10.5,NSFontWeightMedium),NSForegroundColorAttributeName:gm::mute()};
   NSSize z=[@"外围" sizeWithAttributes:ta];NSRect tr=NSMakeRect(right-z.width-10,NSMidY(r)-z.height*.5-1.5,z.width+10,z.height+3);
   NSBezierPath* tp=[NSBezierPath bezierPathWithRoundedRect:tr xRadius:tr.size.height*.5 yRadius:tr.size.height*.5];tp.lineWidth=1;[gm::mute(.45) setStroke];[tp stroke];
   gm::centered(@"外围",ta,tr);right=tr.origin.x-6;
  }
  if(rows[k]==current){
   NSRect cr=NSMakeRect(right-7,NSMidY(r)-3.5,7,7);[gm::accent() setFill];[[NSBezierPath bezierPathWithOvalInRect:cr] fill];right=cr.origin.x-6;
  }
  [p.name drawWithRect:NSMakeRect(x,r.origin.y+5,right-x,19) options:NSStringDrawingUsesLineFragmentOrigin|NSStringDrawingTruncatesLastVisibleLine
   attributes:@{NSFontAttributeName:gm::ui(14,NSFontWeightMedium),NSForegroundColorAttributeName:gm::ink(),NSParagraphStyleAttributeName:ps}];
  NSString* sub=gm::scenic(p)?(p.num>=0?[NSString stringWithFormat:@"%@ · %d 号",p.zone?:@"",p.num]:(p.zone?:p.kind)):p.kind;
  [sub drawWithRect:NSMakeRect(x,r.origin.y+24,right-x,15) options:NSStringDrawingUsesLineFragmentOrigin|NSStringDrawingTruncatesLastVisibleLine
   attributes:@{NSFontAttributeName:gm::ui(11),NSForegroundColorAttributeName:gm::mute(),NSParagraphStyleAttributeName:ps}];
 }
}
- (int)rowAt:(NSEvent*)e{
 NSPoint q=[self convertPoint:e.locationInWindow fromView:nil];int k=int((q.y-ListPad)/RowH);
 return q.y>=ListPad&&k>=0&&k<int(rows.size())?k:-1;
}
- (void)updateTrackingAreas{
 if(track)[self removeTrackingArea:track];
 track=[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseMoved|NSTrackingMouseEnteredAndExited|NSTrackingActiveInKeyWindow|NSTrackingInVisibleRect owner:self userInfo:nil];
 [self addTrackingArea:track];[super updateTrackingAreas];
}
- (void)mouseMoved:(NSEvent*)e{
 int k=[self rowAt:e];if(k==hot)return;hot=k;[self setNeedsDisplay:YES];
 if(onHover)onHover(k>=0?rows[k]:-1);
}
- (void)mouseExited:(NSEvent*)e{hot=-1;[self setNeedsDisplay:YES];if(onHover)onHover(-1);}
- (void)mouseDown:(NSEvent*)e{}
- (void)mouseUp:(NSEvent*)e{int k=[self rowAt:e];if(k>=0&&onPick)onPick(rows[k]);}
@end

// ======================= 小地图 =======================
@interface GMMini : NSView
{
@public
 NSView* clip; GMCanvas* canvas; GMCompass* compass;
 GMButton *plus,*minus,*open; NSTextField* state;
}
@end
@implementation GMMini
- (instancetype)initWithData:(GMData*)d{
 if(!(self=[super initWithFrame:NSMakeRect(0,0,220,220)]))return nil;
 self.wantsLayer=YES;
 self.layer.shadowColor=NSColor.blackColor.CGColor;self.layer.shadowOpacity=.5;self.layer.shadowRadius=10;self.layer.shadowOffset=CGSizeMake(0,-4);
 clip=[[NSView alloc] initWithFrame:self.bounds];clip.wantsLayer=YES;
 clip.layer.cornerRadius=16;clip.layer.masksToBounds=YES;clip.layer.borderWidth=3;clip.layer.borderColor=gm::hex(0xf1ead9).CGColor;
 [self addSubview:clip];
 canvas=[[GMCanvas alloc] initWithData:d follow:YES];[clip addSubview:canvas];
 compass=[[GMCompass alloc] initWithFrame:NSMakeRect(0,0,26,26)];[clip addSubview:compass];
 open=[GMButton title:@"地图  Tab" tap:nil];open->bg=gm::oliveTex();open->bgHot=gm::hex(0x5f7d33);open->fg=gm::yl_style::cream();open->edge=nil;open->font=gm::song(12);open->radius=11;[clip addSubview:open];
 plus=[GMButton title:@"+" tap:nil];minus=[GMButton title:@"−" tap:nil];
 for(GMButton* b in @[plus,minus]){b->bg=gm::paper(.92);b->font=gm::ui(15,NSFontWeightMedium);b->radius=11;b->edge=gm::ink(.18);[clip addSubview:b];}
 state=gmLabel(clip,gm::song(12),gm::yl_style::cream());state.wantsLayer=YES;state.alignment=NSTextAlignmentCenter;
 state.layer.backgroundColor=gm::accent(.92).CGColor;state.layer.cornerRadius=9;state.hidden=YES;
 __weak GMMini* w=self;
 plus->tap=^{auto v=w;if(v)[v->canvas zoomBy:1.4];};minus->tap=^{auto v=w;if(v)[v->canvas zoomBy:1/1.4];};
 return self;
}
- (void)setFrameSize:(NSSize)z{
 [super setFrameSize:z];
 self.layer.shadowPath=CGPathCreateWithRoundedRect(self.bounds,16,16,nullptr);
 clip.frame=self.bounds;canvas.frame=clip.bounds;
 CGFloat W=z.width,H=z.height;
 compass.frame=NSMakeRect(W-34,H-34,26,26);
 plus.frame=NSMakeRect(W-32,34,23,22);minus.frame=NSMakeRect(W-32,9,23,22);
 open.frame=NSMakeRect(9,9,[open fitWidth:10],22);
 state.frame=NSMakeRect(9,H-29,58,18);
}
- (void)mouseDown:(NSEvent*)e{}
- (void)rightMouseDown:(NSEvent*)e{}
- (void)scrollWheel:(NSEvent*)e{}
@end

// ======================= 说明卡 =======================
// 信息卡缩略图（小程序样式用）：浅色方块里立一枚水滴图钉；自由选点/全园俯瞰用圆章
@interface GMThumb : NSView
{@public const gm::Spot* spot; NSString* glyph; NSColor* fill; BOOL built;}
@end
@implementation GMThumb
- (void)drawRect:(NSRect)r{
 using namespace gm::yl_style;
 NSRect b=NSInsetRect(self.bounds,.5,.5);
 NSBezierPath* t=[NSBezierPath bezierPathWithRoundedRect:b xRadius:6 yRadius:6];
 NSGradient* g=[[NSGradient alloc] initWithStartingColor:gm::hex(0xf4ead2) endingColor:gm::hex(0xe3d3ad)];[g drawInBezierPath:t angle:-90];
 t.lineWidth=1;[ochre(.35) setStroke];[t stroke];
 [[NSColor colorWithWhite:0 alpha:.18] setFill];[[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(NSMidX(b)-9,b.origin.y+7,18,5)] fill];
 if(spot)gm::drawDrop(*spot,built?ochre():ash(),NSMidX(b),b.origin.y+9.5,b.size.width*.5,b.size.width*.5*1.3);
 else{NSRect c=NSInsetRect(b,b.size.width*.24,b.size.width*.24);gm::badge(glyph?:@"·",fill?:olive(),c,true);}
}
@end

static GMButton* gmRideButton(){
 GMButton* b=[GMButton title:@"" tap:nil];
 b.hidden=YES;b->font=gm::ui(14,NSFontWeightSemibold);
 b->bg=gm::hex(0xb63822);b->bgHot=gm::hex(0x962b19);b->fg=NSColor.whiteColor;b->edge=nil;
 return b;
}
@interface GMCard : GMPaper
{
@public
 GMBadge* badge; NSTextField *place,*name,*coord,*tag,*state,*dist,*chip,*chip2;
 GMButton *orbit,*map,*top,*close,*skin,*go,*ride;
 GMThumb* thumb; CALayer* head;
 BOOL outer;
 int theme;   // 0 纸色卡片（原样式），1 「i永联」小程序样式
}
- (void)applyTheme;
- (void)styleOrbit:(BOOL)orbiting;
@end
@implementation GMCard
- (instancetype)initWithFrame:(NSRect)r{
 if(!(self=[super initWithFrame:r]))return nil;
 head=[CALayer layer];head.hidden=YES;[self.layer addSublayer:head];
 badge=[[GMBadge alloc] initWithFrame:NSMakeRect(0,0,22,22)];[self addSubview:badge];
 thumb=[[GMThumb alloc] initWithFrame:NSMakeRect(0,0,64,64)];[self addSubview:thumb];
 place=gmLabel(self,gm::ui(12,NSFontWeightMedium),gm::mute());
 name=gmLabel(self,gm::song(23),gm::ink());
 coord=gmLabel(self,gm::ui(11.5),gm::mute());
 dist=gmLabel(self,gm::ui(11.5),gm::mute());
 chip=gmLabel(self,gm::ui(10.5,NSFontWeightMedium),gm::yl_style::olive());chip.alignment=NSTextAlignmentCenter;chip.wantsLayer=YES;
 chip2=gmLabel(self,gm::ui(10.5,NSFontWeightSemibold),NSColor.whiteColor);chip2.alignment=NSTextAlignmentCenter;chip2.wantsLayer=YES;chip2.stringValue=@"待航拍";
 tag=gmLabel(self,gm::ui(11,NSFontWeightMedium),gm::accent());
 state=gmLabel(self,gm::ui(11,NSFontWeightSemibold),NSColor.whiteColor);state.alignment=NSTextAlignmentCenter;state.wantsLayer=YES;state.layer.cornerRadius=9;
 orbit=[GMButton title:@"暂停环绕" tap:nil];map=[GMButton title:@"地图" tap:nil];top=[GMButton title:@"全园俯瞰" tap:nil];
 ride=gmRideButton();
 go=[GMButton title:@"到这去" tap:nil];go.toolTip=@"沿园路导航过去（N）";
 close=[GMButton title:@"×" tap:nil];
 skin=[GMButton title:@"◐" tap:nil];skin.toolTip=@"切换信息卡样式（K）";
 for(NSView* v in @[orbit,map,top,close,skin,go,ride])[self addSubview:v];
 theme=int([NSUserDefaults.standardUserDefaults integerForKey:@"永联导览.信息卡样式"]);
 [self applyTheme];
 return self;
}
- (void)applyTheme{
 using namespace gm::yl_style;
 bool mp=theme==1;
 self.layer.backgroundColor=(mp?gm::hex(0xf6f0e2,.98):gm::paper(.97)).CGColor;
 self.layer.cornerRadius=mp?10:14;self.layer.borderWidth=mp?1:0;self.layer.borderColor=ochre(.35).CGColor;
 head.hidden=!mp;head.backgroundColor=olive().CGColor;
 badge.hidden=mp;thumb.hidden=!mp;dist.hidden=!mp;chip.hidden=!mp;
 place.font=gm::ui(12,NSFontWeightMedium);place.textColor=mp?cream():gm::mute();
 name.font=mp?gm::song(21):gm::song(23);name.textColor=mp?umber():gm::ink();
 coord.textColor=mp?gm::hex(0x8a8170):gm::mute();coord.font=gm::ui(mp?10.5:11.5);
 dist.textColor=gm::hex(0x6d6457);
 chip.layer.borderColor=olive().CGColor;chip.layer.borderWidth=1;chip.layer.cornerRadius=3;
 chip2.layer.backgroundColor=olive(.92).CGColor;chip2.layer.cornerRadius=8;
 tag.textColor=mp?gm::hex(0x8a6a2a):gm::accent();
 for(GMButton* b in @[map,top,go]){
  if(mp){b->bg=cream();b->bgHot=gm::hex(0xeef0e0);b->fg=olive();b->edge=olive(.85);b->radius=6;b->font=gm::ui(13,NSFontWeightSemibold);}
  else{b->bg=NSColor.whiteColor;b->bgHot=gm::hex(0xefe9db);b->fg=gm::ink();b->edge=gm::line();b->radius=8;b->font=gm::ui(13,NSFontWeightMedium);}
 }
 close->bg=NSColor.clearColor;close->bgHot=mp?[NSColor colorWithWhite:1 alpha:.18]:gm::hex(0xefe9db);close->edge=nil;close->font=gm::ui(16);close->fg=mp?cream():gm::mute();close->radius=11;
 skin->bg=NSColor.clearColor;skin->bgHot=close->bgHot;skin->edge=nil;skin->font=gm::ui(14);skin->fg=close->fg;skin->radius=11;
 [self styleOrbit:NO];
 if(mp){go->bg=cinnabar();go->bgHot=gm::hex(0xc21414);go->fg=NSColor.whiteColor;go->edge=nil;}
 else{go->bg=gm::ink();go->bgHot=gm::ink(.85);go->fg=gm::paper();go->edge=nil;}
 [self setFrameSize:self.frame.size];
 for(NSView* v in self.subviews)[v setNeedsDisplay:YES];
}
- (void)styleOrbit:(BOOL)orbiting{
 using namespace gm::yl_style;
 GMButton* b=orbit;
 if(theme==1){  // 小程序「到这去」式实心绿按钮；环绕中变朱红
  b->bg=orbiting?cinnabar():olive();b->bgHot=orbiting?gm::hex(0xc21414):gm::hex(0x7da348);b->fg=NSColor.whiteColor;b->edge=nil;b->radius=6;b->font=gm::ui(13,NSFontWeightSemibold);
 }else if(orbiting)[b styleAccent];
 else{b->bg=NSColor.whiteColor;b->bgHot=gm::hex(0xefe9db);b->fg=gm::ink();b->edge=gm::line();b->radius=8;b->font=gm::ui(13,NSFontWeightMedium);}
 [b setNeedsDisplay:YES];
}
- (CGFloat)height{return (theme==1?(outer?188:172):(outer?166:148))+(ride.hidden?0:46);}
- (void)setFrameSize:(NSSize)z{
 [super setFrameSize:z];
 CGFloat W=z.width,H=z.height,x=16;
 CGFloat sw=state.hidden?0:62;
 if(theme==1){
  CGFloat hh=30;
  [CATransaction begin];[CATransaction setDisableActions:YES];
  head.frame=CGRectMake(0,0,W,hh);  // GMPaper 是翻转坐标，但图层坐标不翻转：图层 y=0 在上方需看 geometryFlipped
  head.geometryFlipped=YES;
  [CATransaction commit];
  close.frame=NSMakeRect(W-30,3,24,24);skin.frame=NSMakeRect(W-56,3,24,24);
  state.frame=NSMakeRect(W-62-sw,6,sw,18);
  place.frame=NSMakeRect(14,7,W-14-66-sw,17);
  CGFloat ty=hh+12,ts=64;
  thumb.frame=NSMakeRect(14,ty,ts,ts);
  CGFloat tx=14+ts+12,tw=W-tx-14;
  name.frame=NSMakeRect(tx-2,ty-2,tw+2,28);
  dist.frame=NSMakeRect(tx,ty+27,tw,16);
  NSSize cz=[chip.stringValue sizeWithAttributes:@{NSFontAttributeName:chip.font}];
  chip.frame=NSMakeRect(tx,ty+46,std::ceil(cz.width+12),17);
  chip2.frame=NSMakeRect(NSMaxX(chip.frame)+6,ty+46,52,17);chip2.hidden=!outer||chip.hidden;
  coord.frame=NSMakeRect(14,ty+ts+6,W-28,15);
  tag.frame=NSMakeRect(14,ty+ts+22,W-28,15);tag.hidden=!outer;
  [self placeButtons:14 y:H-42];
  return;
 }
 chip2.hidden=YES;
 badge.frame=NSMakeRect(x,13,22,22);
 close.frame=NSMakeRect(W-32,10,24,24);skin.frame=NSMakeRect(W-58,10,24,24);
 state.frame=NSMakeRect(W-62-sw,15,sw,18);
 place.frame=NSMakeRect(x+30,15,W-x-30-70-sw,17);
 name.frame=NSMakeRect(x-2,38,W-2*x+2,32);
 coord.frame=NSMakeRect(x,72,W-2*x,16);
 tag.frame=NSMakeRect(x,90,W-2*x,16);tag.hidden=!outer;
 [self placeButtons:x y:H-44];
}
- (void)placeButtons:(CGFloat)x y:(CGFloat)by{  // 「到这去」可见时四个按钮，否则三个
 CGFloat W=self.bounds.size.width;
 ride.frame=NSMakeRect(x,by-46,W-2*x,38);
 NSArray<GMButton*>* row=go.hidden?@[orbit,map,top]:@[go,orbit,map,top];
 CGFloat n=row.count,bw=(W-2*x-6*(n-1))/n;
 for(NSUInteger i=0;i<row.count;i++){row[i].frame=NSMakeRect(x+i*(bw+6),by,bw,30);row[i]->font=gm::ui(n>3?12:13,NSFontWeightSemibold);}
}
@end

// ======================= 地图页 =======================
@interface GMPage : NSView
{
@public
 NSVisualEffectView* blur; GMPaper* panel;
 NSTextField *title,*subtitle,*note,*count,*hint;
 NSMutableArray<GMButton*> *switches,*chips;
 GMButton *overview,*back,*zin,*zout,*zfit;
 NSView* well; GMCanvas* canvas; GMCompass* compass; GMScale* scale;
 NSSearchField* search; NSScrollView* scroll; GMList* list;
 void(^onKey)(NSEvent*); void(^onBackdrop)(void);
}
- (void)relayout;
@end
@implementation GMPage
- (instancetype)initWithData:(GMData*)d{
 if(!(self=[super initWithFrame:NSMakeRect(0,0,800,600)]))return nil;
 self.wantsLayer=YES;self.layer.backgroundColor=[NSColor colorWithSRGBRed:.03 green:.05 blue:.06 alpha:.5].CGColor;
 blur=[[NSVisualEffectView alloc] initWithFrame:self.bounds];blur.blendingMode=NSVisualEffectBlendingModeWithinWindow;
 blur.material=NSVisualEffectMaterialHUDWindow;blur.state=NSVisualEffectStateActive;blur.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
 blur.alphaValue=.55;[self addSubview:blur];
 panel=[[GMPaper alloc] initWithFrame:NSMakeRect(0,0,600,400)];panel.layer.cornerRadius=18;[self addSubview:panel];
 title=gmLabel(panel,gm::song(25),gm::ink());title.stringValue=@"永联农耕园";
 subtitle=gmLabel(panel,gm::ui(12.5,NSFontWeightMedium),gm::mute());
 note=gmLabel(panel,gm::ui(11.5),gm::mute());
 switches=[NSMutableArray new];chips=[NSMutableArray new];
 overview=[GMButton title:@"全园俯瞰" tap:nil];[overview styleDark];
 back=[GMButton title:@"返回三维   Esc" tap:nil];back->edge=gm::ink(.35);back->bg=gm::paper();
 [panel addSubview:overview];[panel addSubview:back];
 well=[[NSView alloc] initWithFrame:NSMakeRect(0,0,300,300)];well.wantsLayer=YES;well.layer.cornerRadius=12;well.layer.masksToBounds=YES;
 well.layer.borderWidth=1;well.layer.borderColor=gm::line().CGColor;[panel addSubview:well];
 canvas=[[GMCanvas alloc] initWithData:d follow:NO];[well addSubview:canvas];
 compass=[[GMCompass alloc] initWithFrame:NSMakeRect(0,0,38,38)];[well addSubview:compass];
 scale=[[GMScale alloc] initWithFrame:NSMakeRect(0,0,150,22)];[well addSubview:scale];
 hint=gmLabel(well,gm::ui(11.5,NSFontWeightMedium),gm::paper());hint.alignment=NSTextAlignmentCenter;hint.wantsLayer=YES;
 hint.layer.backgroundColor=gm::ink(.78).CGColor;hint.layer.cornerRadius=11;
 hint.stringValue=@"点景点飞过去 · 点空白处飞到该处 · 滚轮或捏合缩放 · 拖动平移";
 zin=[GMButton title:@"+" tap:nil];zout=[GMButton title:@"−" tap:nil];zfit=[GMButton title:@"全图" tap:nil];
 for(GMButton* b in @[zin,zout,zfit]){b->bg=gm::paper(.95);b->font=gm::ui(b==zfit?12:17,NSFontWeightMedium);b->edge=gm::ink(.2);b->radius=9;[well addSubview:b];}
 search=[[NSSearchField alloc] initWithFrame:NSMakeRect(0,0,200,30)];search.placeholderString=@"搜索：摩天轮、卫生间、游乐区 4 …";
 search.font=gm::ui(14);search.focusRingType=NSFocusRingTypeExterior;search.sendsSearchStringImmediately=YES;
 [panel addSubview:search];
 count=gmLabel(panel,gm::ui(11.5,NSFontWeightMedium),gm::mute());count.alignment=NSTextAlignmentRight;
 scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(0,0,200,300)];scroll.drawsBackground=NO;scroll.hasVerticalScroller=YES;
 scroll.autohidesScrollers=YES;scroll.scrollerStyle=NSScrollerStyleOverlay;scroll.borderType=NSNoBorder;
 list=[[GMList alloc] initWithFrame:NSMakeRect(0,0,200,300)];list->data=d;list->current=-1;scroll.documentView=list;
 [panel addSubview:scroll];
 __weak GMPage* w=self;
 zin->tap=^{auto v=w;if(v)[v->canvas zoomBy:1.5];};zout->tap=^{auto v=w;if(v)[v->canvas zoomBy:1/1.5];};zfit->tap=^{auto v=w;if(!v)return;v->canvas->userMoved=NO;[v->canvas fit];};
 canvas->onView=^{GMPage* p=w;if(!p)return;p->scale->metersPerPoint=[p->canvas metersPerPoint];[p->scale setNeedsDisplay:YES];};
 return self;
}
- (BOOL)acceptsFirstResponder{return YES;}
- (BOOL)isFlipped{return YES;}
- (void)keyDown:(NSEvent*)e{if(onKey)onKey(e);}
- (void)cancelOperation:(id)s{if(onKey)onKey(nil);}
- (void)mouseDown:(NSEvent*)e{}
- (void)mouseUp:(NSEvent*)e{
 NSPoint q=[self convertPoint:e.locationInWindow fromView:nil];
 if(!NSPointInRect(q,panel.frame)&&onBackdrop)onBackdrop();
}
- (void)rightMouseDown:(NSEvent*)e{}
- (void)scrollWheel:(NSEvent*)e{}
- (void)mouseMoved:(NSEvent*)e{}
- (void)setFrameSize:(NSSize)z{[super setFrameSize:z];[self relayout];}
- (void)relayout{
 NSRect b=self.bounds;blur.frame=b;
 CGFloat m=std::clamp(std::min(b.size.width,b.size.height)*.035,10.,34.);
 NSRect P=NSInsetRect(b,m,m);panel.frame=P;
 CGFloat W=P.size.width,H=P.size.height,pad=W<760?12:18,head=58;
 // 顶栏
 NSSize ts=title.fittingSize;title.frame=NSMakeRect(pad+2,(head-ts.height)*.5+1,ts.width,ts.height);
 CGFloat x=NSMaxX(title.frame)+10;
 NSSize ss=subtitle.fittingSize;subtitle.frame=NSMakeRect(x,(head-ss.height)*.5+3,ss.width,ss.height);x=NSMaxX(subtitle.frame)+16;
 CGFloat bx=W-pad,bw=[back fitWidth:14];back.frame=NSMakeRect(bx-bw,(head-30)*.5,bw,30);bx-=bw+8;
 bw=[overview fitWidth:14];overview.frame=NSMakeRect(bx-bw,(head-30)*.5,bw,30);bx-=bw+16;
 if(switches.count>1){
  for(GMButton* s in switches){CGFloat sw=[s fitWidth:12];s.frame=NSMakeRect(x,(head-28)*.5,sw,28);s.hidden=x+sw>bx;x+=sw+4;}
  x+=10;
 }else for(GMButton* s in switches)s.hidden=YES;
 NSSize ns=note.fittingSize;note.frame=NSMakeRect(x,(head-ns.height)*.5+3,std::max(0.,std::min(ns.width,bx-x)),ns.height);note.hidden=bx-x<60;
 // 正文：左地图、右侧栏
 CGFloat side=std::clamp(W*.27,W<760?210.:250.,330.),top=head,bottom=H-pad;
 well.frame=NSMakeRect(pad,top,W-3*pad-side,bottom-top);
 NSSize wz=well.bounds.size;canvas.frame=well.bounds;
 compass.frame=NSMakeRect(wz.width-48,wz.height-48,38,38);
 zfit.frame=NSMakeRect(wz.width-50,10,40,28);zout.frame=NSMakeRect(wz.width-50,42,40,30);zin.frame=NSMakeRect(wz.width-50,76,40,30);
 NSSize hz=hint.fittingSize;CGFloat hw=std::min(hz.width+24,wz.width-80);hint.frame=NSMakeRect(10,wz.height-32,hw,22);hint.hidden=hw<120;
 scale.frame=NSMakeRect(10,wz.height-58,150,22);
 CGFloat sx=W-pad-side;
 search.frame=NSMakeRect(sx,top+1,side,30);
 CGFloat y=top+40,cx=sx;
 for(GMButton* c in chips){
  CGFloat cw=[c fitWidth:10];if(cx+cw>sx+side+.5){cx=sx;y+=32;}
  c.frame=NSMakeRect(cx,y,cw,26);cx+=cw+6;
 }
 y+=34;
 count.frame=NSMakeRect(sx,y,side-4,16);y+=18;
 scroll.frame=NSMakeRect(sx-4,y,side+8,bottom-y);
 [list setFrameSize:NSMakeSize(scroll.contentSize.width,std::max(RowH*list->rows.size()+2*ListPad,scroll.contentSize.height))];
}
@end

// ======================= 控制器 =======================
#include "GuideSheet.hpp"
@class YLStudy;
@interface GMController : NSObject<NSSearchFieldDelegate>
{
@public
 NSView* host; yl::Input* input; GMData* data;
 GMMini* mini; GMPage* page; GMCard* card; GMButton* rideQuick;
 BOOL isOpen,hiddenUI; double sampleTime;
 int selected,selKind,mapIndex,filter;   // selKind: 0 无，1 点位，2 地图选点，3 全园俯瞰
 simd_double2 freeWorld;
 std::vector<int> rows;
 NSTimer* timer;
 float lastCam[5]; int lastState;
 void(^onOpenChange)(BOOL);
 // 场景内地标标签
 CALayer* scene;
 std::vector<id> pufferImages; NSString* assetRoot;
 GNService* nav; NSTextField* crowdChip; NSString* lastNav;
 YLStudy* study; GMSheet* sheet; GMSide* side; GMPaper* legend;
 std::vector<id> tagImages; std::vector<NSSize> tagSize;
 CGFloat tagScale; int tagHot;
}
- (instancetype)initWithHost:(NSView*)h input:(yl::Input*)in root:(NSString*)root;
- (void)attachScene:(CALayer*)l;
- (BOOL)clickScene:(NSPoint)pt;
- (void)toggleLabels;
- (void)toggleCardTheme;
- (void)toggleCrowd;
- (void)toggleNav;
- (void)toggleSheet;
- (void)toggleStudy;
- (void)showCard;
- (void)syncChrome;
- (void)fly:(simd_double2)w kind:(yl::GuideKind)k label:(NSString*)t;
- (void)composite:(NSString*)scenePNG;
- (void)layout;
- (void)toggle;
- (void)openPage;
- (void)closePage;
- (void)setHiddenUI:(BOOL)h;
- (void)snapshot:(NSString*)base done:(void(^)(void))done;
@end

#include "StudyPlan.hpp"
@implementation GMController
- (void)toggleStudy {
 if(!mini)return;
 if(isOpen)[self closePage];
 if(!study)study=[[YLStudy alloc] initWithGuide:self];
 if(study.hidden)[study enter];else [study leave];
}
- (instancetype)initWithHost:(NSView*)h input:(yl::Input*)in root:(NSString*)root{
 if(!(self=[super init]))return nil;
 host=h;input=in;selected=-1;lastState=-1;assetRoot=root;
 data=[[GMData alloc] initWithRoot:root];
 if(data->problem){NSLog(@"导览地图不可用：%@",data->problem);return self;}
 __weak GMController* w=self;
 mini=[[GMMini alloc] initWithData:data];[host addSubview:mini];
 mini->canvas->onClick=^{[w openPage];};mini->open->tap=^{[w openPage];};
 card=[[GMCard alloc] initWithFrame:NSMakeRect(0,0,320,148)];card.hidden=YES;[host addSubview:card];
 card->orbit->tap=^{[w orbitButton];};card->map->tap=^{[w openPage];};card->top->tap=^{[w overview];};
 card->close->tap=^{GMController* c=w;if(!c)return;c->card.hidden=YES;};
 card->skin->tap=^{[w toggleCardTheme];};
 card->go->tap=^{[w toggleNav];};
 rideQuick=gmRideButton();[host addSubview:rideQuick];
 card->ride->tap=rideQuick->tap=^{
  GMController* c=w;if(!c)return;
  [c->host.window makeFirstResponder:c->host];
  c->input->post(yl::Action::Board);
 };
 nav=[[GNService alloc] initWithLink:&input->guide root:root];
 {
  GMData* d=data;
  nav->toWorld=^simd_double2(simd_double2 g){return d->guideToWorld(g);};
  gm::Affine inv=d->guideToWorld.inv();
  nav->toGuide=^simd_double2(simd_double2 w){return inv(w);};
  [nav loadGround:[root stringByAppendingPathComponent:@"guide"]];
  if(d->geo){gm::Affine ww=d->wgsToWorld;nav->wgsToWorld=^simd_double2(simd_double2 l){return ww(l);};}
  NSMutableArray* names=[NSMutableArray array];std::vector<simd_double2> wp;
  for(auto& p:d->spots){[names addObject:p.name];wp.push_back(p.world);}
  [nav setCrowdNames:names world:wp];
 }
 crowdChip=[NSTextField labelWithString:@""];crowdChip.wantsLayer=YES;crowdChip.layer.cornerRadius=15;crowdChip.drawsBackground=NO;
 crowdChip.hidden=YES;
 legend=[[GMPaper alloc] initWithFrame:NSMakeRect(0,0,300,34)];legend->corner=17;legend.layer.shadowOpacity=.25;legend.layer.shadowRadius=6;legend.layer.shadowOffset=CGSizeMake(0,-2);
 legend.hidden=YES;[host addSubview:legend];[legend addSubview:crowdChip];
 sheet=[[GMSheet alloc] initWithFrame:NSMakeRect(0,0,360,500)];sheet.hidden=YES;[host addSubview:sheet];
 {
  GMData* d=data;GNService* nv=nav;yl::Input* inp=input;
  sheet->spotWorld=^simd_double2(int i){return d->spots[i].world;};
  sheet->camera=^simd_double2{return simd_make_double2(inp->guide.camX.load(),inp->guide.camY.load());};
  sheet->nearestOf=^int(NSString* kind){
   simd_double2 c=simd_make_double2(inp->guide.camX.load(),inp->guide.camY.load());int best=-1;double bd=1e18;
   for(size_t i=0;i<d->spots.size();i++)if([d->spots[i].kind isEqual:kind]){double q=simd_length(d->spots[i].world-c);if(q<bd){bd=q;best=int(i);}}
   return best;};
  sheet->crowd=^std::shared_ptr<const std::vector<yl::GuideLink::Crowd>>{return inp->guide.crowdOn.load()?inp->guide.getCrowd():nullptr;};
  sheet->crowdName=^NSString*(int i){return i<int(nv->crowdNamed.size())?nv->crowdNamed[i].first:@"统计点";};
  sheet->crowdSource=nav->crowdSource;
  sheet->onGo=^(int i){[w pick:i];};
  sheet->onClose=^{[w toggleSheet];};
  NSMutableArray* names=[NSMutableArray array];for(auto& p:d->spots)[names addObject:p.name];
  [sheet loadFrom:[root stringByAppendingPathComponent:@"guide/miniapp"] spots:names];
 }
 side=[[GMSide alloc] initWithFrame:NSMakeRect(0,0,60,198)];[host addSubview:side];
 {
  side->taps[0]=^{[w toggleSheet];};side->taps[1]=^{[w toggleCrowd];};side->taps[2]=^{[w openPage];};side->taps[3]=^{[w toggleStudy];};
 }
 page=[[GMPage alloc] initWithData:data];page.hidden=YES;[host addSubview:page];
 page->canvas->onPick=^(int i){[w pick:i];};
 page->canvas->onFree=^(simd_double2 p){[w freeAt:p];};
 page->list->onPick=^(int i){[w pick:i];};
 page->list->onHover=^(int i){GMController* c=w;if(c)[c->page->canvas setHover:i];};
 page->overview->tap=^{[w overview];};page->back->tap=^{[w closePage];};
 page->onBackdrop=^{[w closePage];};
 page->onKey=^(NSEvent* e){[w pageKey:e];};
 page->subtitle.stringValue=[NSString stringWithFormat:@"导览地图 · %zu 处点位 · 精细重建区 %d 处",data->spots.size(),data->coreCount];
 page->search.delegate=self;
 for(size_t i=0;i<data->maps.size();i++){
  GMButton* b=[GMButton title:data->maps[i].name tap:^{[w useMap:int(i)];}];b->font=gm::ui(12.5,NSFontWeightMedium);b->radius=14;
  [page->panel addSubview:b];[page->switches addObject:b];
 }
 auto& F=gm::filters();
 for(size_t i=0;i<F.size();i++){
  GMButton* b=[GMButton title:F[i].name tap:^{[w setFilter:int(i)];}];b->font=gm::ui(12.5,NSFontWeightMedium);b->radius=13;
  [page->panel addSubview:b];[page->chips addObject:b];
 }
 [self useMap:0];[self setFilter:0];
 if(!input->guide.markSet.load()){
  for(auto& p:data->spots)input->guide.marks.push_back({simd_make_float2(float(p.world.x),float(p.world.y)),gm::tagRange(p),gm::tagPriority(p)});
  input->guide.markSet=true;
 }
 tagHot=-2;
 if(getenv("YL_CROWD") || !getenv("YL_HIDE_CROWD"))dispatch_async(dispatch_get_main_queue(),^{[w toggleCrowd];});
 if(const char* st=getenv("YL_SHEET"))dispatch_after(dispatch_time(DISPATCH_TIME_NOW,int64_t(.5*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
  GMController* c=w;if(!c)return;c->sheet->tab=atoi(st);[c toggleSheet];});
 if(const char* to=getenv("YL_NAV_TO"))dispatch_after(dispatch_time(DISPATCH_TIME_NOW,int64_t(1.5*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
  GMController* c=w;if(!c)return;
  for(size_t i=0;i<c->data->spots.size();i++)if([c->data->spots[i].name isEqual:@(to)]){c->selected=int(i);c->selKind=1;[c showCard];[c toggleNav];break;}
 });
 if(const char* th=getenv("YL_CARD_THEME")){card->theme=atoi(th);[card applyTheme];}
 if(const char* pick=getenv("YL_GUIDE_SELECT"))
  for(size_t i=0;i<data->spots.size();i++)if([data->spots[i].name isEqual:@(pick)]){selected=int(i);selKind=1;[self showCard];break;}
 if([NSUserDefaults.standardUserDefaults boolForKey:@"YLStudy"])dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC),dispatch_get_main_queue(),^{[w toggleStudy];});
 timer=[NSTimer timerWithTimeInterval:1/30. repeats:YES block:^(NSTimer*){[w tick];}];
 [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
 return self;
}
- (void)syncRide{
 BOOL seated=input->inCabin.load();
 NSString* label=seated?@"离开吊厢":@"乘坐摩天轮";
 NSString* title=seated?@"离开吊厢    J":@"乘坐摩天轮    J";
 if(![card->ride.title isEqualToString:title]){
  for(GMButton* b in @[card->ride,rideQuick]){
   b.title=title;[b setAccessibilityLabel:label];
   b.toolTip=seated?@"返回乘坐前的位置（J）":@"进入吊厢，拖动鼠标环顾（J）";
   [b setNeedsDisplay:YES];
  }
 }
 BOOL show=!input->guide.studyOn.load()&&!hiddenUI&&!isOpen&&(card.hidden||card->ride.hidden)
            &&(seated||(card.hidden&&input->nearWheel.load()));
 if(show){
  NSRect f=card.frame;
  CGFloat y=card.hidden?NSMinY(f):NSMaxY(f)+8;
  NSRect target=NSMakeRect(NSMinX(f),y,176,40);
  if(!NSEqualRects(rideQuick.frame,target))rideQuick.frame=target;
 }
 if(rideQuick.hidden==show)rideQuick.hidden=!show;
}
- (void)syncChrome{
 legend.hidden=crowdChip.hidden;
 if(side){
  side.hidden=hiddenUI;side->on[3]=input->guide.studyOn.load();
  side->on[0]=!sheet.hidden;side->on[1]=input->guide.crowdOn.load();side->on[2]=NO;
  [side setNeedsDisplay:YES];
 }
}
- (void)layout{
 if(!mini)return;
 [self syncChrome];
 NSSize z=host.bounds.size;
 CGFloat ms=std::round(std::clamp(std::min(z.width,z.height)*.27,140.,236.)),m=z.width<800?10:16;
 mini.frame=NSMakeRect(z.width-ms-m,z.height-ms-m,ms,ms);
 CGFloat sw=std::min(360.,z.width*.34);
 sheet.frame=NSMakeRect(m,m,sw,z.height-2*m-(crowdChip.hidden?0:44));
 CGFloat cx=sheet.hidden?m:m+sw+12;
 if(study&&!study.hidden){
  [study arrange:m];cx=NSMaxX(study.frame)+10;
 }
 CGFloat cw=std::min(320.,z.width-cx-m);
 card.frame=NSMakeRect(cx,m,cw,[card height]);
 NSSize fs=[side fit];
 side.frame=NSMakeRect(cx,z.height-m-(legend.hidden?0:44)-8-fs.height,fs.width,fs.height);
 [card setFrameSize:card.frame.size];
 page.frame=host.bounds;[self syncRide];
}
- (void)useMap:(int)i{
 mapIndex=i;
 for(int k=0;k<int(page->switches.count);k++)page->switches[k]->on=k==i,[page->switches[k] setNeedsDisplay:YES];
 auto& m=data->maps[i];
 page->note.stringValue=m.note?:@"";
 simd_double2 n=simd_make_double2(m.north.x,-m.north.y);
 mini->compass->north=n;page->compass->north=n;[mini->compass setNeedsDisplay:YES];[page->compass setNeedsDisplay:YES];
 [mini->canvas setMap:i];[page->canvas setMap:i];
 [page relayout];
}
- (void)setFilter:(int)i{
 filter=i;
 for(int k=0;k<int(page->chips.count);k++)page->chips[k]->on=k==i,[page->chips[k] setNeedsDisplay:YES];
 [self refilter];
}
- (void)refilter{
 NSString* q=page->search.stringValue?:@"";
 auto& F=gm::filters();rows.clear();
 for(size_t i=0;i<data->spots.size();i++)if(F[filter].test(data->spots[i])&&gm::matches(data->spots[i],q))rows.push_back(int(i));
 auto& S=data->spots;
 std::stable_sort(rows.begin(),rows.end(),[&](int a,int b){
  int ka=gm::kindOrder(S[a].kind),kb=gm::kindOrder(S[b].kind);if(ka!=kb)return ka<kb;
  NSComparisonResult c=[(S[a].zone?:@"") localizedStandardCompare:(S[b].zone?:@"")];if(c!=NSOrderedSame)return c==NSOrderedAscending;
  return S[a].num<S[b].num;
 });
 page->list->current=selKind==1?selected:-1;
 [page->list setRows:rows];
 page->count.stringValue=rows.size()==data->spots.size()?[NSString stringWithFormat:@"全部 %zu 处",rows.size()]:[NSString stringWithFormat:@"%zu / %zu 处",rows.size(),data->spots.size()];
 [page->canvas setLit:rows all:rows.size()==data->spots.size()];
}
- (void)controlTextDidChange:(NSNotification*)n{[self refilter];}
- (BOOL)control:(NSControl*)c textView:(NSTextView*)t doCommandBySelector:(SEL)sel{
 if(sel==@selector(insertNewline:)){[self flyActive];return YES;}
 if(sel==@selector(cancelOperation:)){
  if(page->search.stringValue.length){page->search.stringValue=@"";[self refilter];}else [self closePage];
  return YES;
 }
 if(sel==@selector(moveDown:)){[self moveActive:1];return YES;}
 if(sel==@selector(moveUp:)){[self moveActive:-1];return YES;}
 return NO;
}
- (void)moveActive:(int)d{
 GMList* l=page->list;if(l->rows.empty())return;
 l->active=std::clamp(l->active+d,0,int(l->rows.size())-1);[l setNeedsDisplay:YES];[l reveal];
 [page->canvas setHover:l->rows[l->active]];
}
- (void)flyActive{GMList* l=page->list;if(l->active>=0&&l->active<int(l->rows.size()))[self pick:l->rows[l->active]];}
- (void)pageKey:(NSEvent*)e{
 if(!e){[self closePage];return;}
 if(e.modifierFlags&NSEventModifierFlagCommand){
  if([e.charactersIgnoringModifiers isEqual:@"f"])[host.window makeFirstResponder:page->search];
  return;
 }
 switch(e.keyCode){
  case kVK_Escape:case kVK_Tab:[self closePage];return;
  case kVK_DownArrow:[self moveActive:1];return;
  case kVK_UpArrow:[self moveActive:-1];return;
  case kVK_Return:case kVK_ANSI_KeypadEnter:[self flyActive];return;
  case kVK_ANSI_Equal:[page->canvas zoomBy:1.5];return;
  case kVK_ANSI_Minus:[page->canvas zoomBy:1/1.5];return;
 }
 NSString* ch=e.characters;
 if(ch.length&&[ch characterAtIndex:0]>=32&&[ch characterAtIndex:0]<0xF700){  // 其余可打字的键：转给搜索框
  [host.window makeFirstResponder:page->search];
  [[page->search currentEditor] keyDown:e];
 }
}
- (void)toggle{isOpen?[self closePage]:[self openPage];}
- (void)openPage{
 if(!page||isOpen)return;
 if(study&&!study.hidden)[study pauseTour];
 isOpen=YES;if(onOpenChange)onOpenChange(YES);
 page.hidden=NO;page.alphaValue=0;[page relayout];
 [host.window makeFirstResponder:page];
 if(study&&!study.hidden)[page->canvas focusStudy];else if(selKind==1&&selected>=0)[page->canvas centerOn:selected minScale:page->canvas->fitScale*1.6];
 [page->canvas setCamera:mini->canvas->cam az:mini->canvas->camAz fov:mini->canvas->camFov on:mini->canvas->camOn];
 [NSAnimationContext runAnimationGroup:^(NSAnimationContext* c){c.duration=.16;page.animator.alphaValue=1;}];
}
- (void)closePage{
 if(!isOpen)return;
 isOpen=NO;
 [host.window makeFirstResponder:host];
 page->canvas->tip.hidden=YES;[page->canvas setHover:-1];
 [NSAnimationContext runAnimationGroup:^(NSAnimationContext* c){c.duration=.12;page.animator.alphaValue=0;}
  completionHandler:^{if(!self->isOpen)self->page.hidden=YES;}];
 if(onOpenChange)onOpenChange(NO);
}
- (void)setHiddenUI:(BOOL)h{
 if(h&&study&&!study.hidden)[study leave];
 hiddenUI=h;if(!mini)return;
 mini.hidden=h;card.hidden=h||selKind==0;crowdChip.hidden=h||!input->guide.crowdOn.load();[self syncChrome];
 if(h&&!sheet.hidden){sheet.hidden=YES;[self layout];}
 if(h)[self closePage];
 [self syncRide];
}
static void hasFreeSet(GMController* c,bool on){
 c->mini->canvas->hasFree=c->page->canvas->hasFree=on;
 c->mini->canvas->freeWorld=c->page->canvas->freeWorld=c->freeWorld;
}
- (void)fly:(simd_double2)w kind:(yl::GuideKind)k label:(NSString*)t{
 input->guide.follow=false;  // 导航中改飞别处：退出跟随，路线保留
 input->guide.flyTo(yl::FlyRequest{simd_make_float2(float(w.x),float(w.y)),k,std::string(t.UTF8String?:""),k!=yl::GuideKind::Overview});
}
- (void)pick:(int)i{
 if(study&&!study.hidden)[study leave];
 if(i<0||i>=int(data->spots.size()))return;
 auto& p=data->spots[i];
 if(nav->navigating&&selected!=i)[nav stop];
 selected=i;selKind=1;hasFreeSet(self,false);
 [self fly:p.world kind:gm::flyKind(p) label:p.name];
 [self closePage];[self showCard];
}
- (void)freeAt:(simd_double2)w{
 if(study&&!study.hidden)[study leave];
 if(nav->navigating)[nav stop];
 selected=-1;selKind=2;freeWorld=w;hasFreeSet(self,true);
 [self fly:w kind:yl::GuideKind::Free label:@"地图选点"];
 [self closePage];[self showCard];
}
- (void)overview{
 if(study&&!study.hidden)[study leave];
 if(nav->navigating)[nav stop];
 selected=-1;selKind=3;hasFreeSet(self,false);
 [self fly:simd_make_double2((gm::CoreLo[0]+gm::CoreHi[0])*.5,(gm::CoreLo[1]+gm::CoreHi[1])*.5) kind:yl::GuideKind::Overview label:@"全园俯瞰"];
 [self closePage];[self showCard];
}
- (void)orbitButton{
 if(input->guide.orbiting.load()){input->guide.stopOrbit=true;return;}
 if(selKind==1)[self fly:data->spots[selected].world kind:gm::flyKind(data->spots[selected]) label:data->spots[selected].name];
 else if(selKind==2)[self fly:freeWorld kind:yl::GuideKind::Free label:@"地图选点"];
}
- (NSString*)geoText:(simd_double2)world exact:(const gm::Spot*)p{
 if(p&&p->geo)return [NSString stringWithFormat:@"北纬 %.5f°   东经 %.5f°",p->lat,p->lng];
 if(data->geo){auto g=data->worldToWgs(world);return [NSString stringWithFormat:@"约 北纬 %.5f°   东经 %.5f°",g.y,g.x];}
 return [NSString stringWithFormat:@"场景坐标 %.0f, %.0f",world.x,world.y];
}
- (void)toggleCardTheme{
 if(!card)return;
 card->theme=card->theme?0:1;
 [NSUserDefaults.standardUserDefaults setInteger:card->theme forKey:@"永联导览.信息卡样式"];
 [card applyTheme];lastState=-1;[self showCard];
}
- (simd_double2)cardTarget:(bool*)ok{
 *ok=selKind==1||selKind==2;
 return selKind==1?data->spots[selected].world:freeWorld;
}
- (void)updateDistance{
 if(!card||card->theme!=1)return;
 bool ok;auto t=[self cardTarget:&ok];
 auto& g=input->guide;
 if(!ok){card->dist.stringValue=[NSString stringWithFormat:@"视角高度约 %.0f m",g.camZ.load()*1.062];return;}
 double d=simd_length(t-simd_make_double2(g.camX.load(),g.camY.load()))*1.062;  // 引擎单位→米，见 geo.json D距离校验
 NSString* c=[nav crowdTextNear:t];
 if(c)card->dist.stringValue=[NSString stringWithFormat:@"%@ · 距视角 %.0f m",c,d];
 else card->dist.stringValue=d<15?@"就在当前视角下方":[NSString stringWithFormat:@"距当前视角直线约 %.0f m",d];
}
- (void)toggleSheet{
 if(study&&!study.hidden)[study leave];
 if(!sheet)return;
 sheet.hidden=!sheet.hidden;if(!sheet.hidden&&!input->guide.crowdOn.load()&&sheet->tab==0)sheet->tab=1;
 if(!sheet.hidden){sheet->crowdSource=nav->crowdSource;[sheet refresh];}
 [self layout];
}
- (void)toggleCrowd{
 bool on=!input->guide.crowdOn.load();input->guide.crowdOn=on;
 if(on)nav->crowdAt=0;else if(scene)[self buildAtlas];
 crowdChip.hidden=!on||hiddenUI;[self updateCrowdChip];[self layout];if(!sheet.hidden)[sheet refresh];
 if(!card.hidden)[self updateDistance];
}
- (void)updateCrowdChip{
 if(crowdChip.hidden)return;
 using namespace gm::yl_style;
 NSMutableAttributedString* t=[NSMutableAttributedString new];
 auto add=[&](NSString* s,NSColor* c,NSFont* f){[t appendAttributedString:[[NSAttributedString alloc] initWithString:s attributes:@{NSForegroundColorAttributeName:c,NSFontAttributeName:f}]];};
 NSDateFormatter* df=[NSDateFormatter new];df.dateFormat=@"HH:mm:ss";
 add(@"实时客流  ",olive(),gm::song(14));
 add([NSString stringWithFormat:@"%@数据 · %@ 更新    ",nav->crowdSource,nav->crowdTime?[df stringFromDate:nav->crowdTime]:@"--"],note(),gm::song(11.5,false));
 NSArray* names=@[@"空闲",@"较空",@"适中",@"较挤",@"拥挤"];
 for(int k=0;k<5;k++){  // 图例：五档河豚
  if(k<int(pufferImages.size())){
   NSTextAttachment* at=[NSTextAttachment new];
   at.image=[[NSImage alloc] initWithCGImage:(__bridge CGImageRef)pufferImages[k] size:NSMakeSize(24,24)];
   at.bounds=NSMakeRect(0,-7,24,24);
   [t appendAttributedString:[NSAttributedString attributedStringWithAttachment:at]];
  }
  add([names[k] stringByAppendingString:k<4?@"  ":@""],gm::crowdColor(k),gm::song(12.5));
 }
 crowdChip.attributedStringValue=t;
 NSSize z=t.size;CGFloat m=host.bounds.size.width<800?10:16;
 legend.frame=NSMakeRect(m,host.bounds.size.height-m-34,std::ceil(z.width+30),34);
 crowdChip.frame=NSMakeRect(15,std::floor((34-z.height)*.5),std::ceil(z.width+4),std::ceil(z.height));
}
- (void)toggleNav{
 if(study&&!study.hidden)[study leave];
 if(nav->navigating){[nav stop];[self showCard];return;}
 bool ok;auto to=[self cardTarget:&ok];if(!ok){[self openPage];return;}
 NSString* name=selKind==1?data->spots[selected].name:@"地图选点";
 simd_double2 from;bool sim=!nav->gpsLive;
 if(sim){  // 模拟定位：从北门出发（可用 YL_NAV_FROM 指定点位名）
  NSString* start=NSProcessInfo.processInfo.environment[@"YL_NAV_FROM"]?:@"北门";
  from=data->spots.empty()?to:data->spots[0].world;
  for(auto& p:data->spots)if([p.name isEqual:start]){from=p.world;break;}
 }else from=simd_make_double2(nav->gpsWorld.x,nav->gpsWorld.y);
 if(![nav navigateFrom:from to:to name:name simulated:sim]){if(!card.hidden){card->coord.stringValue=@"起终点重合或没有可达路线，请重新选点";card->coord.textColor=gm::yl_style::cinnabar();}NSBeep();return;}
 input->guide.stopOrbit=true;
 [self showCard];
}
- (void)updateNavText{
 NSString* st=[nav status];
 if(st==lastNav||[st isEqual:lastNav])return;
 lastNav=st;
 if(!nav->navigating){if(!study||study.hidden)[self showCard];return;}
 if(!card.hidden&&st){card->coord.stringValue=st;card->coord.textColor=gm::yl_style::cinnabar();}
}
- (void)showCard{
 [mini->canvas setSelected:selKind==1?selected:-1];[page->canvas setSelected:selKind==1?selected:-1];
 page->list->current=selKind==1?selected:-1;[page->list setNeedsDisplay:YES];
 GMCard* c=card;
 c->coord.textColor=c->theme==1?gm::hex(0x8a8170):gm::mute();
 if(selKind==1){
  auto& p=data->spots[selected];
  c->badge->glyph=gm::glyphOf(p);c->badge->fill=gm::colorOf(p);
  c->place.stringValue=gm::placeOf(p);c->name.stringValue=p.name;
  c->coord.stringValue=[self geoText:p.world exact:&p];
  c->outer=!p.core;c->tag.stringValue=@"外围 · 在精细重建区之外，远处为简化模型";
  c->orbit.hidden=NO;
  c->thumb->spot=&p;c->thumb->built=p.core;
  c->chip.stringValue=gm::scenic(p)?(p.zone?:p.kind):p.kind;c->chip.hidden=NO;
 }else if(selKind==2){
  c->badge->glyph=@"◎";c->badge->fill=gm::teal();
  c->place.stringValue=@"自由点位";c->name.stringValue=@"地图选点";
  c->coord.stringValue=[self geoText:freeWorld exact:nullptr];
  bool core=freeWorld.x>=gm::CoreLo[0]&&freeWorld.x<=gm::CoreHi[0]&&freeWorld.y>=gm::CoreLo[1]&&freeWorld.y<=gm::CoreHi[1];
  c->outer=!core;c->tag.stringValue=@"外围 · 在精细重建区之外，远处为简化模型";c->orbit.hidden=NO;
  c->thumb->spot=nullptr;c->thumb->glyph=@"◎";c->thumb->fill=gm::yl_style::olive();c->chip.stringValue=@"地图选点";c->chip.hidden=NO;
 }else{
  c->badge->glyph=@"全";c->badge->fill=gm::ink();
  c->place.stringValue=@"鸟瞰";c->name.stringValue=@"全园俯瞰";
  c->coord.stringValue=[NSString stringWithFormat:@"%zu 处点位 · 按 Tab 打开地图挑选目的地",data->spots.size()];
  c->outer=NO;c->orbit.hidden=NO;
  c->thumb->spot=nullptr;c->thumb->glyph=@"全";c->thumb->fill=gm::yl_style::olive();c->chip.stringValue=@"鸟瞰";c->chip.hidden=NO;
 }
 c->chip.hidden=c->theme!=1;
 c->ride.hidden=!(selKind==1 && [data->spots[selected].name isEqualToString:@"摩天轮"]);
 [c->thumb setNeedsDisplay:YES];[self updateDistance];
 if(nav->navigating){c->coord.stringValue=[nav status];c->coord.textColor=gm::yl_style::cinnabar();}
 c->go.hidden=selKind==3;
 c->go.title=nav->navigating?@"结束导航":@"到这去";
 [c->badge setNeedsDisplay:YES];
 lastState=-1;[self tick];
 c.hidden=hiddenUI;[self layout];
 [c setFrameSize:c.frame.size];
}
- (void)tick{
 if(!mini)return;
 [self syncRide];
 [self updateTags];
 if(study&&!study.hidden)[study step];
 NSDate* ct=nav->crowdTime;
 [nav tick:sampleTime>0?sampleTime:CACurrentMediaTime()];
 [self updateNavText];
 if(nav->crowdTime!=ct){sheet->crowdSource=nav->crowdSource;[self updateCrowdChip];if(!card.hidden)[self updateDistance];if(scene)[self buildAtlas];if(!sheet.hidden)[sheet refresh];}
 auto& g=input->guide;
 float v[5]={g.camX.load(),g.camY.load(),g.camAz.load(),g.camHfov.load(),g.camZ.load()};
 bool on=v[0]!=0||v[1]!=0||v[2]!=0||g.flying.load()||g.orbiting.load();
 bool changed=false;for(int k=0;k<4;k++)changed|=std::fabs(v[k]-lastCam[k])>1e-3f;
 if(changed||on!=mini->canvas->camOn){
  memcpy(lastCam,v,sizeof v);
  if(!card.hidden)[self updateDistance];
  if(!sheet.hidden&&sheet->tab>0)[sheet setNeedsDisplay:YES];
  simd_double2 c=simd_make_double2(v[0],v[1]);
  if(!mini.hidden)[mini->canvas setCamera:c az:v[2] fov:v[3]>1?v[3]:65 on:on];
  else{mini->canvas->cam=c;mini->canvas->camAz=v[2];mini->canvas->camOn=on;}
  if(isOpen)[page->canvas setCamera:c az:v[2] fov:v[3]>1?v[3]:65 on:on];
 }
 int st=g.flying.load()?1:g.orbiting.load()?2:0;
 if(st!=lastState){
  lastState=st;
  NSString* t=st==1?@"飞行中":st==2?@"环绕中":nil;
  mini->state.stringValue=t?:@"";mini->state.hidden=!t;
  mini->state.layer.backgroundColor=(st==2?gm::hex(0x5f7d33,.95):gm::yl_style::cinnabar(.9)).CGColor;
  card->state.stringValue=t?:@"";card->state.hidden=!t;
  card->state.layer.backgroundColor=card->theme==1?(st==2?gm::hex(0x2f4d1a):gm::yl_style::cinnabar()).CGColor:(st==2?gm::teal():gm::accent()).CGColor;
  card->orbit.title=st==2?@"暂停环绕":@"开始环绕";
  [card styleOrbit:st==2];
  card->orbit.enabled=selKind!=3||st==2;
  [card->orbit setNeedsDisplay:YES];[card setFrameSize:card.frame.size];
 }
}
// ---------- 场景内地标名牌：主线程只画图集，投影与绘制在渲染线程（GuideOverlay.hpp），与三维画面同帧 ----------
- (void)attachScene:(CALayer*)l{
 if(!mini||scene)return;
 scene=l;
 CGFloat sc=host.window.backingScaleFactor?:2;
 tagScale=sc;
 for(auto& p:data->spots){NSSize z;tagImages.push_back(gm::tagImage(p,p.core,false,sc,&z));tagSize.push_back(z);}
 [self loadSheet];
 for(int k=0;k<5;k++){  // 豚鼓鼓正面立绘（tools/puffer3d.py 渲染），用于图例
  NSString* f=[assetRoot stringByAppendingFormat:@"/guide/tungugu/front_%d.png",k];
  CGImageSourceRef src=CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:f],nullptr);
  CGImageRef im=src?CGImageSourceCreateImageAtIndex(src,0,nullptr):nullptr;if(src)CFRelease(src);
  if(!im){pufferImages.clear();NSLog(@"缺少河豚图标 %@",f);break;}
  pufferImages.push_back(CFBridgingRelease(im));
 }
 if(pufferImages.size()==5){
  NSMutableArray* a=[NSMutableArray array];
  for(auto& im:pufferImages)[a addObject:[[NSImage alloc] initWithCGImage:(__bridge CGImageRef)im size:NSMakeSize(256,256)]];
  sheet->puffer=a;[sheet setNeedsDisplay:YES];
  side->puffer=a[0];[side setNeedsDisplay:YES];
 }
 [self buildAtlas];
}
// 把所有名牌（选中的那个换成高亮图）排进一张图集交给渲染线程；只在初始化、换选中时做
- (void)buildAtlas{
 CGFloat sc=tagScale;size_t n=data->spots.size();
 int hot=selKind==1?selected:-1;
 id hotImg=nil;NSSize hotSize{};
 if(hot>=0)hotImg=gm::tagImage(data->spots[hot],data->spots[hot].core,true,sc,&hotSize);
 auto a=std::make_shared<yl::GuideLink::Atlas>();
 const int W=2048;int x=1,y=1,row=0;
 // 客流开着时追加：河豚五档（72 点见方）+ 每个客流点的名称人数牌
 auto crowd=input->guide.crowdOn.load()?input->guide.getCrowd():nullptr;
 std::vector<id> extra;std::vector<NSSize> extraSize;
 if(crowd&&pufferImages.size()==5){
  for(size_t k=0;k<crowd->size()&&k<nav->crowdNamed.size();k++){
   auto& c=(*crowd)[k];NSSize z;
   extra.push_back(gm::crowdChipImage(nav->crowdNamed[k].first,gn::levelIndex(c.level),sc,&z));extraSize.push_back(z);
  }
 }
 size_t total=n+extra.size();
 std::vector<CGRect> at(total);
 for(size_t i=0;i<total;i++){
  NSSize z=i>=n?extraSize[i-n]:int(i)==hot?hotSize:tagSize[i];
  int w=int(std::ceil(z.width*sc))+2,h=int(std::ceil(z.height*sc))+2;
  if(x+w>W){x=1;y+=row;row=0;}
  at[i]=CGRectMake(x+1,y+1,w-2,h-2);x+=w;row=std::max(row,h);
 }
 a->w=W;a->h=y+row+1;a->pixels.assign(size_t(a->w)*a->h,0);a->hot=hot;
 CGColorSpaceRef cs=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
 CGContextRef c=CGBitmapContextCreate(a->pixels.data(),a->w,a->h,8,a->w*4,cs,uint32_t(kCGImageAlphaPremultipliedFirst)|uint32_t(kCGBitmapByteOrder32Little));
 CGColorSpaceRelease(cs);
 CGContextSetInterpolationQuality(c,kCGInterpolationHigh);
 for(size_t i=0;i<total;i++){
  CGImageRef im=(__bridge CGImageRef)(i>=n?extra[i-n]:int(i)==hot?hotImg:tagImages[i]);
  CGRect r=at[i];  // CG 原点在左下，图集行从上往下排
  CGContextDrawImage(c,CGRectMake(r.origin.x,a->h-r.origin.y-r.size.height,r.size.width,r.size.height),im);
  NSSize z=i>=n?extraSize[i-n]:int(i)==hot?hotSize:tagSize[i];
  if(i<n)a->spriteOf.push_back(int(a->sprites.size()));
  else a->crowdChip.push_back(int(a->sprites.size()));
  a->sprites.push_back({float(r.origin.x),float(r.origin.y),float(r.size.width),float(r.size.height),float(z.width),float(z.height)});
 }
 a->crowdVer=input->guide.crowdVersion.load();
 if(getenv("YL_DEBUG_ATLAS"))printf("图集 %dx%d 名牌 %zu 河豚 %d 客流牌 %zu（客流 %zu 河豚图 %zu）\n",a->w,a->h,n,a->puffer,a->crowdChip.size(),crowd?crowd->size():0,pufferImages.size());
 CGContextRelease(c);
 tagHot=hot;
 input->guide.setAtlas(a);
}
- (void)toggleLabels{input->guide.labels=!input->guide.labels.load();}
// 豚鼓鼓精灵表：五档竖着叠成一张（每档 2 行俯角 × 12 列方位），只在启动时交给渲染线程一次
- (void)loadSheet{
 NSString* dir=[assetRoot stringByAppendingPathComponent:@"guide/tungugu"];
 NSDictionary* meta=[NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"meta.json"]]?:[NSData data] options:0 error:nil];
 auto s=std::make_shared<yl::GuideLink::Sheet>();
 if([meta isKindOfClass:NSDictionary.class]){
  s->cell=[meta[@"cell"] intValue]?:192;s->yaws=[meta[@"yaws"] intValue]?:12;
  NSArray* pa=meta[@"pitches"];s->pitches=int(pa.count)?:2;
  for(int i=0;i<2&&i<int(pa.count);i++)s->pitch[i]=[pa[i] floatValue];
 }
 s->w=s->cell*s->yaws;s->h=s->cell*s->pitches*5;s->pixels.assign(size_t(s->w)*s->h,0);
 CGColorSpaceRef cs=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
 CGContextRef c=CGBitmapContextCreate(s->pixels.data(),s->w,s->h,8,s->w*4,cs,uint32_t(kCGImageAlphaPremultipliedFirst)|uint32_t(kCGBitmapByteOrder32Little));
 CGColorSpaceRelease(cs);
 int bh=s->cell*s->pitches;
 for(int k=0;k<5;k++){
  NSString* f=[dir stringByAppendingFormat:@"/sprites_%d.png",k];
  CGImageSourceRef src=CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:f],nullptr);
  CGImageRef im=src?CGImageSourceCreateImageAtIndex(src,0,nullptr):nullptr;if(src)CFRelease(src);
  if(!im){NSLog(@"缺少豚鼓鼓精灵 %@",f);CGContextRelease(c);return;}
  CGContextDrawImage(c,CGRectMake(0,s->h-(k+1)*bh,s->w,bh),im);CGImageRelease(im);  // CG 原点在左下
 }
 CGContextRelease(c);
 input->guide.setSheet(s);
}
- (void)updateTags{
 if(!scene)return;
 int hot=selKind==1?selected:-1;
 if(hot!=tagHot)[self buildAtlas];
 auto& g=input->guide;
 g.overlayOn=!hiddenUI&&!isOpen;
 CGFloat w=scene.frame.size.width;if(w>10)g.pointsWide=float(w);
}
- (BOOL)clickScene:(NSPoint)pt{  // pt 为宿主视图坐标；点中场景里的名牌就飞过去
 if(!scene||(!input->guide.labels.load()&&!input->guide.crowdOn.load()))return NO;
 CGRect f=scene.frame;if(f.size.width<10)return NO;
 float u=float((pt.x-f.origin.x)/f.size.width),v=float(1-(pt.y-f.origin.y)/f.size.height);  // 宿主视图 y 向上
 auto P=input->guide.getPlaced();
 for(auto it=P.rbegin();it!=P.rend();++it)  // 后画的在上面
  if(u>=it->x0&&u<=it->x1&&v>=it->y0&&v<=it->y1){[self pick:it->index];return YES;}
 return NO;
}
// ---------- 自检：把整个界面层（含 CALayer 地图）渲染成 PNG ----------
- (BOOL)writePNG:(NSString*)path{return [self writePNG:path scene:nil];}
// 把引擎存下的画面垫在游戏区域，再叠上整套界面（地标、小地图、说明卡），存为 xxx-ui.png
- (void)composite:(NSString*)scenePNG{
 if(!mini)return;
 NSString* out=[scenePNG.stringByDeletingPathExtension stringByAppendingString:@"-ui.png"];
 [self updateTags];
 [self writePNG:out scene:scenePNG];
}
- (BOOL)writePNG:(NSString*)path scene:(NSString*)scenePNG{
 NSView* v=host.window.contentView;[v layoutSubtreeIfNeeded];[v displayIfNeeded];[CATransaction flush];
 CGFloat sc=host.window.backingScaleFactor?:2;NSSize z=v.bounds.size;
 size_t W=size_t(z.width*sc),H=size_t(z.height*sc);
 CGColorSpaceRef cs=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
 CGContextRef c=CGBitmapContextCreate(nullptr,W,H,8,0,cs,uint32_t(kCGImageAlphaPremultipliedFirst)|uint32_t(kCGBitmapByteOrder32Little));CGColorSpaceRelease(cs);
 CGContextSetRGBFillColor(c,.25,.3,.32,1);CGContextFillRect(c,CGRectMake(0,0,W,H));  // 游戏画面（Metal）不在 CALayer 渲染里，用灰底代替
 CGContextScaleCTM(c,sc,sc);
 if(scenePNG&&scene){
  CGImageSourceRef src=CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:scenePNG],nullptr);
  if(src){
   CGImageRef im=CGImageSourceCreateImageAtIndex(src,0,nullptr);CFRelease(src);
   if(im){CGContextDrawImage(c,NSRectToCGRect([v convertRect:NSRectFromCGRect(scene.frame) fromView:host]),im);CGImageRelease(im);}
  }
 }
 CGColorRef keep=nullptr;
 if(scenePNG&&scene){keep=CGColorRetain(host.layer.backgroundColor);host.layer.backgroundColor=nil;scene.hidden=YES;}
 [v.layer renderInContext:c];
 if(scenePNG&&scene){host.layer.backgroundColor=keep;CGColorRelease(keep);scene.hidden=NO;}
 CGImageRef img=CGBitmapContextCreateImage(c);CGContextRelease(c);
 NSBitmapImageRep* rep=[[NSBitmapImageRep alloc] initWithCGImage:img];CGImageRelease(img);
 BOOL ok=[[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES];
 printf("ui-snapshot %s %s\n",ok?"写入":"失败",path.UTF8String);fflush(stdout);
 return ok;
}
- (void)selfTest{
 auto& S=data->spots;
 printf("导览点 %zu 个，精细区 %d 个，底图 %zu 张，经纬度拟合 %s\n",S.size(),data->coreCount,data->maps.size(),data->geo?"成功":"失败");
 for(size_t i=0;i<S.size();i++){
  if(![S[i].name isEqual:@"摩天轮"]&&![S[i].name isEqual:@"北门"]&&![S[i].name isEqual:@"西门"])continue;
  auto w=data->guideToWorld(S[i].guide);
  for(size_t k=0;k<data->maps.size();k++){
   auto& m=data->maps[k];auto u=m.pos[i];auto back=m.toWorld(u);
   printf("  %s：导览图 (%.1f, %.1f) -> 世界 (%.2f, %.2f)；points.json world (%.2f, %.2f)；底图[%s] 像素 (%.1f, %.1f) 回算世界 (%.2f, %.2f)\n",
    S[i].name.UTF8String,S[i].guide.x,S[i].guide.y,w.x,w.y,S[i].world.x,S[i].world.y,m.name.UTF8String,u.x,u.y,back.x,back.y);
  }
  if(data->geo){auto g=data->wgsToWorld(simd_make_double2(S[i].lng,S[i].lat));printf("    经纬度拟合 -> 世界 (%.2f, %.2f)\n",g.x,g.y);}
 }
 auto& m=data->maps[0];
 for(double az:{0.,90.,180.,270.}){
  double r=az*M_PI/180;auto d=m.toImg.lin(simd_make_double2(std::sin(r),std::cos(r)));
  double ang=std::atan2(d.x,-d.y)*180/M_PI;  // 图上角度：0 = 图的正上方，顺时针为正
  printf("  相机方位 %3.0f° -> 图上 %+.1f°（0=图上方，顺时针）\n",az,ang);
 }
 double na=std::atan2(m.north.x,-m.north.y)*180/M_PI;
 printf("  正北在图上 %+.1f°（图上方偏 %s %.1f°，即图上方约为北偏%s %.1f°）\n",na,na<0?"左":"右",std::fabs(na),na<0?"东":"西",std::fabs(na));
 fflush(stdout);
}
- (void)snapshot:(NSString*)base done:(void(^)(void))done{
 if(!mini){printf("导览地图不可用\n");done();return;}
 NSString* stem=[base.stringByDeletingPathExtension copy];
 [self selfTest];
 auto& g=input->guide;
 if(g.camX.load()==0&&g.camY.load()==0){g.camX=-80;g.camY=60;g.camAz=40;g.camHfov=65;printf("  相机状态为 0，自检时临时设为 (-80, 60) 方位 40°\n");}
 int ferris=-1;for(size_t i=0;i<data->spots.size();i++)if([data->spots[i].name isEqual:@"摩天轮"])ferris=int(i);
 __weak GMController* w=self;
 auto after=[](double t,dispatch_block_t b){dispatch_after(dispatch_time(DISPATCH_TIME_NOW,int64_t(t*NSEC_PER_SEC)),dispatch_get_main_queue(),b);};
 [self pick:ferris];
 after(.8,^{
  GMController* c=w;[c writePNG:[stem stringByAppendingString:@"-1hud.png"]];
  [c openPage];
  after(.6,^{
   [c writePNG:[stem stringByAppendingString:@"-2page.png"]];
   c->page->search.stringValue=@"游乐区 4";[c refilter];
   printf("  搜索「游乐区 4」：%zu 条，第一条 %s\n",c->rows.size(),c->rows.empty()?"无":gm::labelOf(c->data->spots[c->rows[0]]).UTF8String);
   c->page->search.stringValue=@"摩天";[c refilter];
   printf("  搜索「摩天」：%zu 条\n",c->rows.size());
   c->page->search.stringValue=@"";[c setFilter:8];
   printf("  筛选「卫生间」：%zu 条\n",c->rows.size());
   [c setFilter:1];
   after(.3,^{
    [c writePNG:[stem stringByAppendingString:@"-3filter.png"]];
    [c setFilter:0];c->page->search.stringValue=@"游乐区";[c refilter];
    [c->page->canvas centerOn:ferris minScale:2.2];[c->page->canvas setHover:ferris];[c->page->canvas showTip:ferris at:NSZeroPoint];
    after(.3,^{
     [c writePNG:[stem stringByAppendingString:@"-4zoom.png"]];
     if(c->data->maps.size()>1){[c useMap:1];}
     after(.3,^{
      if(c->data->maps.size()>1)[c writePNG:[stem stringByAppendingString:@"-5map2.png"]];
      [c closePage];[c freeAt:simd_make_double2(100,-50)];
      after(.4,^{[c writePNG:[stem stringByAppendingString:@"-6free.png"]];done();});
     });
    });
   });
  });
 });
}
@end
