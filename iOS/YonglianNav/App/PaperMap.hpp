#pragma once
#include "Style.h"
namespace paper {
inline CGPoint project(const gn::Affine& map, simd_float2 xy) {
 auto q=map(simd_make_double2(xy.x,xy.y));
 return CGPointMake(q.x,q.y);
}
// 只变换方向向量，不能把带平移的地图坐标当成角度。
inline CGFloat bearing(const gn::Affine& map,float degrees){
 double h=degrees*M_PI/180.;
 auto v=map.lin(simd_make_double2(sin(h),cos(h)));
 return atan2(v.x,-v.y);
}
inline CAShapeLayer* arrow(){
 CAShapeLayer* pin=[CAShapeLayer layer];
 UIBezierPath* p=[UIBezierPath bezierPath];
 [p moveToPoint:CGPointMake(17,1)]; [p addLineToPoint:CGPointMake(31,31)];
 [p addLineToPoint:CGPointMake(17,25)]; [p addLineToPoint:CGPointMake(3,31)]; [p closePath];
 pin.bounds=CGRectMake(0,0,34,34);pin.path=p.CGPath;pin.lineJoin=kCALineJoinRound;
 pin.fillColor=st::hex(0x126bed).CGColor;pin.strokeColor=UIColor.whiteColor.CGColor;pin.lineWidth=2.6;
 pin.shadowOpacity=.38;pin.shadowRadius=2;pin.shadowOffset=CGSizeMake(0,1);
 return pin;
}
inline UIColor* color(int level,CGFloat opacity=1){
 constexpr uint32_t scale[]={0x00a888,0x96ca28,0xffca00,0xff7118,0xee202c};
 return st::hex(scale[std::clamp(level,0,4)],opacity);
}
inline int renderHeat(CALayer* layer,const gn::Affine& map,const std::vector<yl::NavLink::Crowd>& crowd){
 // 以各统计点人数 / 容量为核心强度，按实测半径向边缘衰减。拥挤处最后绘制。
 layer.sublayers=nil;
 CGFloat unit=sqrt(fabs(map.det()));
 int shown=0;
 for(int k=0;k<5;k++)for(const auto& c:crowd){
  if(c.count<=0 || gn::levelIndex(c.level)!=k)continue;
  CGPoint center=project(map,c.xy);
  if(!CGRectContainsPoint(layer.bounds,center))continue;
  CGFloat r=std::clamp(unit*c.radius*1.85,48.,146.);
  auto g=[CAGradientLayer layer];g.type=kCAGradientLayerRadial;
  g.frame=CGRectMake(center.x-r,center.y-r,r*2,r*2);
  g.startPoint=CGPointMake(.5,.5);g.endPoint=CGPointMake(1,1);
  g.colors=@[(id)color(k,.56+.21*c.level).CGColor,(id)color(k,.59).CGColor,
             (id)color(k-1,.38).CGColor,(id)color(k-2,.14).CGColor,(id)color(k-2,0).CGColor];
  g.locations=@[@0,@.25,@.52,@.78,@1];[layer addSublayer:g];++shown;
 }
 return shown;
}
}
