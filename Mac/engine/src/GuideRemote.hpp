// 本机控制口：让研学 Agent（tools/agent）驱动引擎——飞到某处、画整条路线、按路线模拟走一段、
// 显示行程字幕、截图。只在设了 YL_AGENT_PORT 时开启，只监听 127.0.0.1。
//
// 协议：每行一条 JSON 请求，回一行 JSON。
//   {"cmd":"status"}
//   {"cmd":"fly","id":"purple-3"}                     飞到导览点位（id 同 points.json）
//   {"cmd":"fly","guide":[x,y],"label":"田野厨房"}     飞到导览图坐标（研学场地等不在点位表里的地方）
//   {"cmd":"overview"}
//   {"cmd":"route","guide":[[x,y],...]}               画一条路线（导览图坐标折线），不进入导航
//   {"cmd":"walk","from":[x,y],"to":[x,y],"name":"…","id":"zone-2","speed":4}   沿园路模拟走过去，镜头跟随（speed 为米/秒；id 可选，说明卡显示该点位）
//   {"cmd":"caption","step":"第 2 站 · 10:00–10:45","title":"田野厨房","body":"…"}   行程字幕；不带 title 即隐藏
//   {"cmd":"capture","path":"/abs/x.png"}             存下一帧（另存 x-ui.png，含界面与字幕）
//   {"cmd":"stop"}                                    结束路线与模拟行走，收起字幕
#pragma once
#import <Cocoa/Cocoa.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <string>
#include <thread>
#include "GuideMap.hpp"

@interface GRRemote : NSObject
{
@public
 __weak GMController* gm;
 GMPaper* cap; NSTextField *capStep,*capTitle,*capBody;
 int port, listener;
}
@end

@implementation GRRemote
- (instancetype)initWithGuide:(GMController*)g port:(int)p{
 if(!(self=[super init]))return nil;
 gm=g;port=p;listener=-1;
 if(!g||!g->data||g->data->spots.empty()){printf("控制口：导览数据缺失，不开启\n");return self;}
 int s=socket(AF_INET,SOCK_STREAM,0),on=1;
 setsockopt(s,SOL_SOCKET,SO_REUSEADDR,&on,sizeof on);
 sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(uint16_t(p));a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 if(bind(s,(sockaddr*)&a,sizeof a)||listen(s,4)){printf("控制口：127.0.0.1:%d 占用或不可用\n",p);close(s);return self;}
 listener=s;
 printf("控制口：127.0.0.1:%d 已开启\n",p);fflush(stdout);
 __weak GRRemote* w=self;
 std::thread([s,w]{
  while(true){
   int c=accept(s,nullptr,nullptr);
   if(c<0)break;
   std::thread([c,w]{
    std::string buf;char tmp[4096];
    while(true){
     ssize_t n=read(c,tmp,sizeof tmp);
     if(n<=0)break;
     buf.append(tmp,size_t(n));
     size_t k;
     while((k=buf.find('\n'))!=std::string::npos){
      std::string line=buf.substr(0,k);buf.erase(0,k+1);
      if(line.find_first_not_of(" \r\t")==std::string::npos)continue;
      NSData* d=[NSData dataWithBytes:line.data() length:line.size()];
      id req=[NSJSONSerialization JSONObjectWithData:d options:0 error:nil];
      __block NSDictionary* rep=nil;
      if(![req isKindOfClass:NSDictionary.class])rep=@{@"ok":@NO,@"error":@"不是 JSON 对象"};
      else dispatch_sync(dispatch_get_main_queue(),^{GRRemote* r=w;rep=r?[r handle:req]:@{@"ok":@NO,@"error":@"引擎已退出"};});
      NSMutableData* out=[[NSJSONSerialization dataWithJSONObject:rep options:0 error:nil] mutableCopy]?:[NSMutableData dataWithData:[@"{\"ok\":false}" dataUsingEncoding:NSUTF8StringEncoding]];
      [out appendBytes:"\n" length:1];
      const char* p=(const char*)out.bytes;size_t left=out.length;
      while(left){ssize_t m=write(c,p,left);if(m<=0)break;p+=m;left-=size_t(m);}
     }
    }
    close(c);
   }).detach();
  }
 }).detach();
 return self;
}
static bool grPair(id v,simd_double2* o){
 if(![v isKindOfClass:NSArray.class]||[v count]<2)return false;
 *o=simd_make_double2([v[0] doubleValue],[v[1] doubleValue]);return true;
}
- (NSDictionary*)handle:(NSDictionary*)q{
 GMController* g=gm;
 if(!g)return @{@"ok":@NO,@"error":@"导览界面不可用"};
 NSString* cmd=[q[@"cmd"] isKindOfClass:NSString.class]?q[@"cmd"]:@"";
 auto& L=g->input->guide;
 GNService* nav=g->nav;
 if([cmd isEqual:@"status"]){
  double rem=nav->cum.empty()?0:std::max(0.0,double(nav->cum.back())-nav->walked);
  NSSize z=g->host.bounds.size;
  return @{@"ok":@YES,@"cam":@[@(L.camX.load()),@(L.camY.load()),@(L.camZ.load()),@(L.camAz.load())],
           @"flying":@(L.flying.load()),@"orbiting":@(L.orbiting.load()),
           @"navigating":@(bool(nav->navigating)),@"arrived":@(bool(nav->arrived)),
           @"remaining_m":@(rem*gn::MeterPerUnit),@"walked_m":@(nav->walked*gn::MeterPerUnit),
           @"caption":@(cap&&!cap.hidden),@"view":@[@(z.width),@(z.height)],@"spots":@(g->data->spots.size())};
 }
 if([cmd isEqual:@"fly"]){
  if([q[@"id"] isKindOfClass:NSString.class]){
   auto& S=g->data->spots;
   for(size_t i=0;i<S.size();i++)if([S[i].ident isEqual:q[@"id"]]){
    [g pick:int(i)];
    return @{@"ok":@YES,@"name":S[i].name,@"core":@(S[i].core)};
   }
   return @{@"ok":@NO,@"error":[NSString stringWithFormat:@"没有点位 %@",q[@"id"]]};
  }
  simd_double2 gd;
  if(!grPair(q[@"guide"],&gd))return @{@"ok":@NO,@"error":@"fly 需要 id 或 guide"};
  auto w=g->data->guideToWorld(gd);
  [g freeAt:w];
  NSString* label=[q[@"label"] isKindOfClass:NSString.class]?q[@"label"]:nil;
  if(label){g->card->name.stringValue=label;g->card->place.stringValue=@"研学场地";g->card->chip.stringValue=@"研学场地";}
  bool core=w.x>=gm::CoreLo[0]&&w.x<=gm::CoreHi[0]&&w.y>=gm::CoreLo[1]&&w.y<=gm::CoreHi[1];
  return @{@"ok":@YES,@"world":@[@(w.x),@(w.y)],@"core":@(core)};
 }
 if([cmd isEqual:@"overview"]){[g overview];return @{@"ok":@YES};}
 if([cmd isEqual:@"route"]){
  NSArray* pts=[q[@"guide"] isKindOfClass:NSArray.class]?q[@"guide"]:@[];
  std::vector<simd_float2> r;
  for(id p in pts){simd_double2 gd;if(grPair(p,&gd)){auto w=g->data->guideToWorld(gd);r.push_back(simd_make_float2(float(w.x),float(w.y)));}}
  if(r.size()<2)return @{@"ok":@NO,@"error":@"路线至少两个点"};
  for(int it=0;it<2&&r.size()>2;it++){  // 与导航相同的 Chaikin 削角
   std::vector<simd_float2> o{r.front()};
   for(size_t i=0;i+1<r.size();i++){
    simd_float2 a=r[i],b=r[i+1];
    if(i>0)o.push_back(a*.75f+b*.25f);
    if(i+2<r.size())o.push_back(a*.25f+b*.75f);
   }
   o.push_back(r.back());r.swap(o);
  }
  if(nav->navigating)[nav stop];
  float len=0;for(size_t i=1;i<r.size();i++)len+=simd_length(r[i]-r[i-1]);
  L.setRoute(std::make_shared<std::vector<simd_float2>>(r));
  L.routeDone=0;L.follow=false;
  return @{@"ok":@YES,@"points":@(r.size()),@"meters":@(len*gn::MeterPerUnit)};
 }
 if([cmd isEqual:@"walk"]){
  simd_double2 a,b;
  if(!grPair(q[@"from"],&a)||!grPair(q[@"to"],&b))return @{@"ok":@NO,@"error":@"walk 需要 from、to（导览图坐标）"};
  double mps=[q[@"speed"] isKindOfClass:NSNumber.class]?[q[@"speed"] doubleValue]:4;
  nav->speed=std::clamp(mps,.5,40.)/gn::MeterPerUnit;
  NSString* name=[q[@"name"] isKindOfClass:NSString.class]?q[@"name"]:@"下一站";
  if(nav->navigating)[nav stop];
  if(![nav navigateFrom:g->data->guideToWorld(a) to:g->data->guideToWorld(b) name:name simulated:YES])
   return @{@"ok":@NO,@"error":@"找不到可走的园路"};
  L.stopOrbit=true;
  // 说明卡换成目的地（不飞过去，镜头在跟随行走）
  auto& S=g->data->spots;int hit=-1;
  if([q[@"id"] isKindOfClass:NSString.class])for(size_t i=0;i<S.size();i++)if([S[i].ident isEqual:q[@"id"]]){hit=int(i);break;}
  if(hit>=0){g->selected=hit;g->selKind=1;hasFreeSet(g,false);[g showCard];}
  else{g->selected=-1;g->selKind=2;g->freeWorld=g->data->guideToWorld(b);hasFreeSet(g,true);[g showCard];
   g->card->name.stringValue=name;g->card->place.stringValue=@"研学场地";g->card->chip.stringValue=@"研学场地";}
  return @{@"ok":@YES,@"meters":@(nav->cum.back()*gn::MeterPerUnit)};
 }
 if([cmd isEqual:@"caption"]){[self caption:q];return @{@"ok":@YES};}
 if([cmd isEqual:@"capture"]){
  NSString* p=[q[@"path"] isKindOfClass:NSString.class]?q[@"path"]:@"";
  if(!p.isAbsolutePath||![p.pathExtension.lowercaseString isEqual:@"png"])return @{@"ok":@NO,@"error":@"path 要求 .png 绝对路径"};
  [NSFileManager.defaultManager createDirectoryAtPath:p.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
  g->input->save(std::string(p.UTF8String));
  return @{@"ok":@YES,@"scene":p,@"ui":[p.stringByDeletingPathExtension stringByAppendingString:@"-ui.png"]};
 }
 if([cmd isEqual:@"stop"]){
  [nav stop];L.setRoute(nullptr);[self caption:@{}];[g overview];
  return @{@"ok":@YES};
 }
 return @{@"ok":@NO,@"error":[NSString stringWithFormat:@"不认识的命令 %@",cmd]};
}
// 行程字幕：在说明卡右侧，底边对齐
- (void)caption:(NSDictionary*)q{
 GMController* g=gm;
 NSString* title=[q[@"title"] isKindOfClass:NSString.class]?q[@"title"]:nil;
 if(!title.length){cap.hidden=YES;return;}
 if(!cap){
  cap=[[GMPaper alloc] initWithFrame:NSMakeRect(0,0,480,100)];
  capStep=gmLabel(cap,gm::ui(12,NSFontWeightSemibold),gm::yl_style::cinnabar());
  capTitle=gmLabel(cap,gm::song(22),gm::ink());
  capBody=gmLabel(cap,gm::ui(13),gm::yl_style::inkBrown());
  capBody.lineBreakMode=NSLineBreakByWordWrapping;capBody.maximumNumberOfLines=3;capBody.cell.wraps=YES;
  [g->host addSubview:cap];
 }
 capStep.stringValue=[q[@"step"] isKindOfClass:NSString.class]?q[@"step"]:@"";
 capTitle.stringValue=title;
 capBody.stringValue=[q[@"body"] isKindOfClass:NSString.class]?q[@"body"]:@"";
 NSSize z=g->host.bounds.size;
 CGFloat m=z.width<800?10:16;
 CGFloat x=g->card.hidden?m:NSMaxX(g->card.frame)+12;
 CGFloat w=std::min(640.,z.width-x-m);
 if(w<300){x=m;w=z.width-2*m;}
 CGFloat bw=w-36;
 NSRect br=[capBody.stringValue boundingRectWithSize:NSMakeSize(bw,200) options:NSStringDrawingUsesLineFragmentOrigin attributes:@{NSFontAttributeName:capBody.font}];
 CGFloat bh=capBody.stringValue.length?std::min(ceil(br.size.height)+2,58.):0;
 CGFloat h=18+16+6+28+(bh?6+bh:0)+16;
 CGFloat y=g->card.hidden?m:NSMinY(g->card.frame);
 cap.frame=NSMakeRect(x,y,w,h);[cap setFrameSize:cap.frame.size];
 capStep.frame=NSMakeRect(18,16,bw,16);
 capTitle.frame=NSMakeRect(18,16+16+4,bw,28);
 capBody.frame=NSMakeRect(18,16+16+4+28+6,bw,bh);
 cap.hidden=NO;
 [g->host addSubview:cap positioned:NSWindowAbove relativeTo:nil];
}
@end

// 设了 YL_AGENT_PORT 才开启
inline GRRemote* grStart(GMController* g){
 const char* p=getenv("YL_AGENT_PORT");
 if(!p||!*p)return nil;
 static GRRemote* keep=nil;
 keep=[[GRRemote alloc] initWithGuide:g port:atoi(p)];
 return keep;
}
