#pragma once
#include "StudyRoute.hpp"

@interface YLFlip:NSView
@end
@implementation YLFlip
- (BOOL)isFlipped{return YES;}
@end

// Project the surveyed route with the very same lens used by Metal, including its principal point.
@interface YLPathView:YLFlip {
@public
 yl::GuideLink::Projection camera;
 std::vector<simd_float3> path,pins;
 NSArray<NSString*>* names;
 int focus;
 std::vector<std::pair<NSRect,int>> targets;
 void(^selectStop)(int);
}
@end
@implementation YLPathView
- (NSView*)hitTest:(NSPoint)pt{
 if(self.hidden)return nil;
 auto pos=[self convertPoint:pt fromView:self.superview];
 for(auto& t:targets)if(NSPointInRect(pos,t.first))return self;
 return nil;
}
- (void)mouseDown:(NSEvent*)e{
 auto p=[self convertPoint:e.locationInWindow fromView:nil];
 for(auto t:targets)if(NSPointInRect(p,t.first)){selectStop(t.second);return;}
}
- (void)drawRect:(NSRect)r{
 targets.clear();if(path.empty()||camera.eye.z<12)return;
 auto k=camera.k;auto size=self.bounds.size;
 auto project=[&](simd_float3 point,NSPoint& p){
  auto delta=point-camera.eye;float depth=simd_dot(delta,camera.front);
  if(depth<4)return false;
  p=NSMakePoint(size.width*(k.z+k.x*simd_dot(camera.right,delta)/depth),size.height*(k.w+k.y*simd_dot(camera.down,delta)/depth));
  return true;
 };
 if(camera.eye.z>52){
  NSBezierPath* line=[NSBezierPath bezierPath];bool cont=false;
  for(auto p:path){NSPoint a;if(!project(p,a)){cont=false;continue;}
   if(cont)[line lineToPoint:a];else [line moveToPoint:a];cont=true;
  }
  line.lineJoinStyle=NSLineJoinStyleRound;line.lineCapStyle=NSLineCapStyleRound;
  line.lineWidth=7;[gm::hex(0x412400,.5) setStroke];[line stroke];
  line.lineWidth=5.5;[gm::hex(0xfff9df) setStroke];[line stroke];
  line.lineWidth=3.3;[gm::hex(0xef611f) setStroke];[line stroke];
 }
 for(int i=0;i<int(pins.size());i++){
  NSPoint p;if(!project(pins[i],p)||!NSPointInRect(p,self.bounds))continue;
  bool active=i==focus;
  NSDictionary* attr=@{NSFontAttributeName:gm::ui(12.5,NSFontWeightSemibold),NSForegroundColorAttributeName:gm::ink()};
  NSString* t=names[i];CGFloat width=ceil([t sizeWithAttributes:attr].width)+42;
  NSRect box={};bool fit=false;
  for(int row=0;row<6&&!fit;row++)for(int sign:{-1,1}){
   box=NSMakeRect(std::clamp(p.x-width*.5,4.,std::max(4.,size.width-width-4)),p.y+(sign<0?-44:16)+sign*row*33,width,28);
   if(NSMinY(box)<2||NSMaxY(box)>size.height-2)continue;
   fit=true;for(auto& h:targets)if(NSIntersectsRect(NSInsetRect(h.first,-3,-3),box)){fit=false;break;}
   if(fit)break;
  }
  if(!fit)continue;
  targets.push_back({box,i});
  auto color=active?gm::accent():gm::hex(0x14604e);
  [gm::paper() setStroke];NSBezierPath* wire=[NSBezierPath bezierPath];[wire moveToPoint:p];[wire lineToPoint:NSMakePoint(NSMidX(box),NSMidY(box))];wire.lineWidth=2;[wire stroke];
  [color setFill];auto dot=[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(p.x-4,p.y-4,8,8)];[dot fill];dot.lineWidth=1.5;[dot stroke];
  auto chip=[NSBezierPath bezierPathWithRoundedRect:box xRadius:14 yRadius:14];[gm::hex(0xfffcf1) setFill];[chip fill];[color setStroke];chip.lineWidth=1.6;[chip stroke];
  NSRect badge=NSMakeRect(box.origin.x+4,box.origin.y+4,20,20);
  [color setFill];[[NSBezierPath bezierPathWithOvalInRect:badge]fill];
  gm::centered(@(i+1).stringValue,@{NSFontAttributeName:gm::rounded(12),NSForegroundColorAttributeName:NSColor.whiteColor},badge);
  gm::centered(t,attr,NSMakeRect(box.origin.x+26,box.origin.y,width-34,28));
 }
}
@end

@interface YLStudy:GMPaper {
@public
 __weak GMController* owner;
 YLPathView* overlay;
 NSScrollView* scroll;
 YLFlip* body;
 NSTextField *hint,*total;
 GMButton* preview;
 dispatch_queue_t planner;
 study::Roads roads;
 study::Stops stops;
 study::Trip trip;
 int mode,start,focus;
 BOOL running,busy,labelsWas,crowdWas,cardWas;
 double next;
 NSString* schedule;
}
- (instancetype)initWithGuide:(GMController*)g;
- (void)enter;
- (void)leave;
- (void)arrange:(CGFloat)m;
- (void)step;
- (void)pauseTour;
- (void)plan:(BOOL)optimize;
- (void)drawPanel;
- (void)zoomAll;
- (void)visit:(int)i;
@end
@implementation YLStudy
- (instancetype)initWithGuide:(GMController*)g {
 if(!(self=[super initWithFrame:NSMakeRect(0,0,358,600)]))return nil;
 self.hidden=YES;owner=g;start=540;focus=-1;
 planner=dispatch_queue_create("local.yonglian.itinerary",DISPATCH_QUEUE_SERIAL);
 overlay=[[YLPathView alloc]initWithFrame:g->host.bounds];overlay.wantsLayer=YES;overlay.hidden=YES;
 __weak YLStudy* w=self;
 overlay->selectStop=^(int i){[w pauseTour];[w visit:i];};
 [g->host addSubview:overlay positioned:NSWindowBelow relativeTo:g->mini];
 [g->host addSubview:self positioned:NSWindowBelow relativeTo:g->page];
 scroll=[[NSScrollView alloc]initWithFrame:NSInsetRect(self.bounds,0,10)];
 scroll.hasVerticalScroller=YES;scroll.autohidesScrollers=YES;scroll.drawsBackground=NO;scroll.scrollerStyle=NSScrollerStyleOverlay;
 body=[[YLFlip alloc]initWithFrame:NSMakeRect(0,0,358,640)];scroll.documentView=body;
 [self addSubview:scroll];
 stops=study::preset(g->data,0);
 return self;
}
- (void)arrange:(CGFloat)m {
 GMController* c=owner;if(!c)return;
 CGFloat h=c->host.bounds.size.height-2*m-(c->legend.hidden?0:44);
 self.frame=NSMakeRect(m,m,358,std::max(100.,h));
 scroll.frame=NSInsetRect(self.bounds,0,10);
 overlay.frame=NSRectFromCGRect(c->scene.frame);
}
- (void)enter {
 GMController* c=owner;if(!c)return;
 if(c->input->inCabin.load()){c->input->post(yl::Action::Board);}
 if(c->nav->navigating){[c->nav stop];c->lastNav=nil;[c showCard];}
 c->sheet.hidden=YES;cardWas=!c->card.hidden;c->card.hidden=YES;
 auto& g=c->input->guide;labelsWas=g.labels.exchange(false);crowdWas=g.crowdOn.load();
 if(crowdWas)[c toggleCrowd];
 g.studyOn=true;self.hidden=NO;c->mini.hidden=YES;g.follow=false;
 [c layout];[c->host.window makeFirstResponder:c->host];[self plan:NO];
}
- (void)leave {
 GMController* c=owner;if(!c||self.hidden)return;
 [self pauseTour];roads.revision++;self.hidden=YES;overlay.hidden=YES;
 auto& g=c->input->guide;g.studyOn=false;g.labels=labelsWas;g.stopOrbit=true;
 g.setRoute(nullptr);c->page->canvas->planned.reset();[c->page->canvas place];
 if(c->isOpen)[c->page->canvas fit];
 c->card.hidden=!cardWas;c->mini.hidden=c->hiddenUI;[c->mini->canvas place];
 if(crowdWas&&!g.crowdOn.load())[c toggleCrowd];
 [c layout];[c->host.window makeFirstResponder:c->host];
}
- (void)pauseTour {
 running=NO;if(preview){preview.title=@"逐站飞览";[preview setNeedsDisplay:YES];}
}
- (void)visit:(int)i {
 GMController* c=owner;if(!c||i<0||i>=int(stops.size()))return;
 focus=i;next=CACurrentMediaTime()+7;
 auto& p=c->data->spots[stops[i].id];
 c->input->guide.flyTo({simd_make_float2(p.world.x,p.world.y),gm::flyKind(p),p.name.UTF8String,false});
 [self drawPanel];
 [body scrollRectToVisible:NSMakeRect(0,164+56*i,340,56)];
}
- (void)step {
 GMController* c=owner;if(!c)return;
 overlay.hidden=c->isOpen||busy||trip.problem>=0;
 if(overlay.hidden)return;
 if(running&&CACurrentMediaTime()>next&&!c->input->guide.flying.load()){
  if(focus+1>=int(stops.size())){[self pauseTour];[self zoomAll];}else [self visit:focus+1];
 }
 auto& g=c->input->guide;yl::GuideLink::Projection p;
 {std::lock_guard lock(g.lock);p=g.projection;}
 if(memcmp(&p,&overlay->camera,sizeof(p))||focus!=overlay->focus){
  overlay->camera=p;overlay->focus=focus;[overlay setNeedsDisplay:YES];
 }
}
- (void)zoomAll {
 [self pauseTour];focus=-1;[self drawPanel];
 GMController* c=owner;if(!c||trip.line->empty())return;
 auto a=trip.line->front(),b=a;
 for(auto v:*trip.line){a=simd_min(a,v);b=simd_max(b,v);}
 auto span=b-a,center=(a+b)*.5f;
 bool rotate=span.y>span.x*1.1f;
 float w=rotate?span.y:span.x,h=rotate?span.x:span.y;
 float inset=std::min(.52,430./std::max(1.,c->scene.frame.size.width));
 float width=std::max({190.f,(w+56.f)/(1-inset)*1.26f,(h+48.f)*2.37f});
 float distance=std::min(408.f,width*.66f);
 float fov=std::min(105.f,atanf(width*.5f/distance)*114.59156f);
 if(rotate)center.y+=width*inset*.45f;else center.x-=width*inset*.45f;
 c->input->guide.flyTo({center,yl::GuideKind::Overview,"精选线路",false,distance,rotate?90.f:0.f,fov});
}
- (void)plan:(BOOL)sort {
 GMController* c=owner;if(!c||self.hidden)return;
 [self pauseTour];focus=-1;busy=YES;overlay.hidden=YES;
 auto& g=c->input->guide;g.setRoute(nullptr);g.routeDone=0;
 c->page->canvas->planned.reset();[c->page->canvas place];
 int token=++roads.revision;auto current=stops;auto nav=c->nav;auto d=c->data;
 double before=trip.meters;
 [self drawPanel];hint.stringValue=sort?@"固定首尾站，正在比较沿路距离…":@"正在沿园路和桥梁规划…";
 dispatch_async(planner,^{@autoreleasepool{
  if(token!=self->roads.revision.load())return;
  auto result=std::make_shared<study::Trip>(self->roads.solve(d,nav,current,sort,token));
  dispatch_async(dispatch_get_main_queue(),^{
   GMController* controller=self->owner;if(!controller||token!=self->roads.revision.load())return;
   self->busy=NO;self->trip=std::move(*result);self->stops=self->trip.stops;
   auto& t=self->trip;
   if(t.problem>=0){[self drawPanel];return;}
   auto& link=controller->input->guide;link.setRoute(t.line);
   auto canvas=controller->page->canvas;
   canvas->planned=t.line;canvas->studyIDs.clear();
   for(auto stop:t.stops)canvas->studyIDs.push_back(stop.id);
   if(controller->isOpen)[canvas focusStudy];else [canvas place];
   auto view=self->overlay;view->path.clear();view->pins.clear();
   auto survey=link.getSurvey();
   auto up=[&](simd_float2 p){
    float z=0;
    if(survey&&survey->cell>0){
     int x=floor((p.x-survey->x0)/survey->cell),y=floor((p.y-survey->y0)/survey->cell);
     if(x>=0&&x<survey->w&&y>=0&&y<survey->h&&size_t(y*survey->w+x)<survey->z.size())z=survey->z[y*survey->w+x];
    }
    return simd_make_float3(p.x,p.y,std::isfinite(z)&&z>=0&&z<9?z+.35f:2.1f);
   };
   for(auto p:*t.line)view->path.push_back(up(p));
   NSMutableArray* names=[NSMutableArray array];
   for(int i=0;i<int(t.anchors.size());i++){view->pins.push_back(up(t.anchors[i]));[names addObject:d->spots[t.stops[i].id].name];}
   view->names=names;[view setNeedsDisplay:YES];
   [self zoomAll];
   if(sort)self->hint.stringValue=before>t.meters+.01?[NSString stringWithFormat:@"已保留首尾站，步行减少约 %.0f 米",before-t.meters]:@"已比较站序，当前步行距离最短";
  });
 }});
}
- (void)addPlace:(NSPopUpButton*)sender {
 int idx=int(sender.selectedItem.tag);[sender selectItemAtIndex:0];
 if(idx<0||stops.size()>=10)return;
 for(auto s:stops)if(s.id==idx){hint.stringValue=@"行程里已有这一站";return;}
 stops.insert(stops.end()-1,{idx,20,@"到站游览"});mode=-1;[self plan:NO];
}
- (void)readPlan {
 if(NSEvent.modifierFlags & NSEventModifierFlagOption){
  [self importText:[NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString]];return;
 }
 NSOpenPanel* picker=[NSOpenPanel openPanel];picker.allowedContentTypes=@[UTTypeJSON];
 picker.prompt=@"导入线路";picker.allowsMultipleSelection=NO;
 [picker beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result){
   if(result!=NSModalResponseOK||self.hidden)return;
   NSNumber* size=nil;[picker.URL getResourceValue:&size forKey:NSURLFileSizeKey error:nil];
   if(size.unsignedLongLongValue>4000000){self->hint.stringValue=@"文件过大，请选择单个线路方案";return;}
   [self importText:[NSString stringWithContentsOfURL:picker.URL encoding:NSUTF8StringEncoding error:nil]];
 }];
}
- (void)importText:(NSString*)text {
 id json=text.length&&text.length<1500000?[NSJSONSerialization JSONObjectWithData:[text dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil]:nil;
 if([json isKindOfClass:NSDictionary.class]){
  id marks=json[@"mapRouteMarkers"];
  id normal=json[@"schedule"];
  json=[marks isKindOfClass:NSArray.class]&&[marks count]?marks:([normal isKindOfClass:NSArray.class]&&[normal count]?normal:json[@"rainyMapRouteMarkers"]);
 }
 if(![json isKindOfClass:NSArray.class]||[json count]<2||[json count]>10){hint.stringValue=@"请导入包含 2 至 10 站的线路方案 JSON";return;}
 GMController* c=owner;if(!c)return;
 study::Stops incoming;
 int begin=start;
 for(id item in json){
  if(![item isKindOfClass:NSDictionary.class]){hint.stringValue=@"行程格式有误，请检查各站的地点";return;}
  NSString* loc=[item[@"location"] isKindOfClass:NSString.class]?item[@"location"]:@"";
  NSString* act=[item[@"activityName"] isKindOfClass:NSString.class]?item[@"activityName"]:@"";
  int idx=study::match(c->data,loc,act);
  if(idx<0){hint.stringValue=[NSString stringWithFormat:@"第 %zu 站未匹配到唯一地点，请写明景点全名",incoming.size()+1];return;}
  if(!incoming.empty()&&incoming.back().id==idx){hint.stringValue=@"连续两站相同，请合并后再导入";return;}
  NSString* duration=[item[@"duration"] description];
  NSString* range=[item[@"timeRange"] description];
  int h=0,m=0,h2=0,m2=0;
  int got=sscanf(range.UTF8String?:"","%d:%d%*[^0-9]%d:%d",&h,&m,&h2,&m2);
  bool valid=got>=2&&h>=0&&h<24&&m>=0&&m<60;
  if(incoming.empty()&&valid)begin=h*60+m;
  int minutes=duration.intValue;
  if([duration containsString:@"小时"]){
   NSArray* parts=[duration componentsSeparatedByString:@"小时"];
   minutes=int(std::clamp(duration.doubleValue,0.,3.)*60)+std::clamp([parts.lastObject intValue],0,59);
  }
  if(!duration.length&&valid&&got==4&&h2>=h&&h2<24&&m2>=0&&m2<60)minutes=(h2-h)*60+m2-m;
  if(minutes<=0&&![duration hasPrefix:@"0"])minutes=20;
  incoming.push_back({idx,std::clamp(minutes,0,180),act.length?act:@"到站游览"});
 }
 stops=incoming;mode=-1;start=begin;[body scrollPoint:NSZeroPoint];[self plan:NO];
}
- (void)drawPanel {
 GMController* c=owner;if(!c)return;
 auto& spots=c->data->spots;
 CGFloat old=scroll.contentView.bounds.origin.y;
 for(NSView* v in body.subviews.copy)[v removeFromSuperview];
 __weak YLStudy* weak=self;
 auto label=[&](NSString* t,CGFloat x,CGFloat y,CGFloat w,CGFloat h,NSFont* font,NSColor* color){
  NSTextField* a=[NSTextField labelWithString:t];a.font=font;a.textColor=color;a.frame=NSMakeRect(x,y,w,h);a.lineBreakMode=NSLineBreakByTruncatingTail;a.maximumNumberOfLines=1;a.toolTip=t;[body addSubview:a];return a;
 };
 auto btn=[&](NSString* t,CGFloat x,CGFloat y,CGFloat w,CGFloat h,void(^action)(void)){
  GMButton* b=[GMButton title:t tap:action];b.frame=NSMakeRect(x,y,w,h);b->font=gm::ui(12,NSFontWeightSemibold);[body addSubview:b];return b;
 };
 auto tint=[&](GMButton* b){b->edge=nil;b->bg=gm::hex(0x18594b);b->bgHot=gm::teal();b->fg=gm::paper();};
 auto soft=[&](GMButton* b){b->edge=nil;b->bg=gm::hex(0xffffff,.4);b->fg=gm::hex(0x2f6253);b->bgHot=gm::hex(0xe0e9d5);};
 auto rule=[&](CGFloat x,CGFloat y,CGFloat w,CGFloat h){
  NSView* a=[[NSView alloc]initWithFrame:NSMakeRect(x,y,w,h)];a.wantsLayer=YES;a.layer.backgroundColor=gm::hex(0xb5ad96,.55).CGColor;[body addSubview:a];
 };
 label(@"永联农耕园    /    三维行程规划",17,6,250,18,gm::ui(11,NSFontWeightSemibold),gm::teal());
 label(@"精选线路",16,25,236,35,gm::song(24),gm::ink());
 soft(btn(@"关闭  /",274,14,66,29,^{[weak leave];}));
 for(int i=0;i<3;i++){
  auto b=btn(study::menus()[i],16+110*i,65,105,30,^{YLStudy* s=weak;if(!s)return;GMController* ctl=s->owner;if(!ctl)return;
   s->mode=i;s->stops=study::preset(ctl->data,i);[s plan:NO];});
  if(mode==i)tint(b);
 }
 bool ready=!busy&&trip.problem<0&&!trip.line->empty()&&trip.legs.size()==stops.size();
 int mins=start,walking=0;
 for(size_t i=0;i<stops.size();i++){
  if(ready)walking+=study::walk(trip.legs[i]);
  mins+=stops[i].minutes;
 }
 mins+=walking;
 NSString* title=ready?[NSString stringWithFormat:@"%zu 站   ·   %.0f 米   ·   步行约 %d 分钟",stops.size(),trip.meters,walking]:(busy?@"正在计算园路距离…":@"路线暂未连通");
 total=label(title,16,107,330,22,gm::ui(15,NSFontWeightSemibold),gm::ink());
 auto time=label(ready?[NSString stringWithFormat:@"%@ 出发    →    %@ 结束",study::clock(start),study::clock(mins)]:@"根据停留时长推算行程",16,134,247,20,gm::ui(12,NSFontWeightMedium),gm::mute());
 time.toolTip=@"按每分钟 65 米估算，各段步行时间向上取整";
 for(int delta:{-15,15}){
  auto b=btn(delta<0?@"−":@"+",delta<0?272:309,127,31,26,^{YLStudy* s=weak;if(s){s->start=std::clamp(s->start+delta,0,1425);[s drawPanel];}});
  soft(b);b.toolTip=@"调整出发时间，每次 15 分钟";
 }
 rule(16,161,324,1);
 NSMutableString* doc=[NSMutableString stringWithFormat:@"永联农耕园 · %@\n%@\n%@\n",mode<0?@"自定义线路":study::menus()[mode],title,time.stringValue];
 int at=start;CGFloat y=172;
 if(stops.size()>1)rule(30,y+18,1,56*(stops.size()-1));
 for(int i=0;i<int(stops.size());i++,y+=56){
  auto s=stops[i];auto& pt=spots[s.id];
  int walk=ready?study::walk(trip.legs[i]):0;at+=walk;
  auto badge=btn(@(i+1).stringValue,17,y+1,27,27,^{[weak pauseTour];[weak visit:i];});badge->radius=14;
  if(focus==i)[badge styleAccent];else tint(badge);
  auto b=btn(pt.name,51,y,115,28,^{[weak pauseTour];[weak visit:i];});
  soft(b);b->font=gm::ui(13,NSFontWeightSemibold);b.toolTip=[NSString stringWithFormat:@"飞往%@ · %@",pt.name,s.lesson];
  label(ready?study::clock(at):@"—",174,y+5,68,19,gm::rounded(13),gm::ink());
  NSString* info=ready&&i?[NSString stringWithFormat:@"%@  ·  步行 %.0f 米 / %d 分钟",s.lesson,trip.legs[i],walk]:s.lesson;
  label(info,52,y+31,203,18,gm::ui(11),gm::mute());
  if(ready){
   NSString* span=s.minutes?[NSString stringWithFormat:@"%@ – %@",study::clock(at),study::clock(at+s.minutes)]:study::clock(at);
   [doc appendFormat:@"%d. %@  %@  %@  （步行 %.0f 米）\n",i+1,span,pt.name,s.lesson,trip.legs[i]];
  }
  at+=s.minutes;
  for(int j=-1;j<=1;j++){
   if(j&& (i+j<0||i+j>=int(stops.size())))continue;
   if(!j&&stops.size()<=2)continue;
   auto edit=btn(j==0?@"×":j<0?@"↑":@"↓",j==0?316:j<0?260:288,y,24,24,^{
    YLStudy* v=weak;if(!v)return;
    if(j==0)v->stops.erase(v->stops.begin()+i);else std::swap(v->stops[i],v->stops[i+j]);
    v->mode=-1;[v plan:NO];
   });soft(edit);edit.toolTip=j==0?@"移除此站":j<0?@"提前一站":@"推后一站";
  }
  for(int delta:{-5,5}){
   auto b=btn(delta<0?@"−":@"+",delta<0?252:320,y+28,20,20,^{
    YLStudy* v=weak;if(!v)return;auto& stop=v->stops[i];stop.minutes=std::clamp(stop.minutes+delta,0,180);[v drawPanel];
   });
   soft(b);b.enabled=!busy;b.toolTip=@"调整停留时间，每次 5 分钟";
  }
  auto dur=label([NSString stringWithFormat:@"%d 分",s.minutes],271,y+30,48,18,gm::ui(11,NSFontWeightMedium),gm::teal());dur.alignment=NSTextAlignmentCenter;
 }
 schedule=ready?[doc copy]:nil;
 rule(16,y,324,1);y+=10;
 auto add=[[NSPopUpButton alloc]initWithFrame:NSMakeRect(14,y,165,27) pullsDown:NO];
 [add addItemWithTitle:stops.size()<10?@"＋ 添加站点":@"已达 10 站"];add.lastItem.tag=-1;
 if(stops.size()<10){
  for(int i=0;i<int(spots.size());i++){
   auto& p=spots[i];if([p.kind isEqual:@"分区"])continue;
   NSString* t=[NSString stringWithFormat:@"%@ · %@",p.zone?:p.kind,p.name];
   if([add itemWithTitle:t])t=[t stringByAppendingFormat:@" (%d)",i+1];
   [add addItemWithTitle:t];add.lastItem.tag=i;
  }
 }
 add.target=self;add.action=@selector(addPlace:);[body addSubview:add];
 auto paste=btn(@"导入行程",183,y,75,26,^{[weak readPlan];});paste.toolTip=@"打开线路方案 JSON 文件，按地点匹配并重算时间。按住 Option 点击可从剪贴板导入";
 auto save=btn(@"复制行程",265,y,76,26,^{
  YLStudy* s=weak;if(!s||!s->schedule)return;
  [NSPasteboard.generalPasteboard clearContents];[NSPasteboard.generalPasteboard setString:s->schedule forType:NSPasteboardTypeString];s->hint.stringValue=@"已复制各站时间、活动和步行距离";
 });save.enabled=ready;
 y+=35;
 auto opt=btn(@"优化站序",16,y,101,34,^{[weak plan:YES];});opt.enabled=ready&&stops.size()>=4;opt.toolTip=@"固定首尾站，比较中间各站的步行距离";
 auto all=btn(@"查看全线",124,y,100,34,^{[weak zoomAll];});all.enabled=ready;
 preview=btn(running?@"暂停飞览":@"逐站飞览",231,y,110,34,^{
  YLStudy* v=weak;if(!v)return;if(v->running){[v pauseTour];return;}
  v->running=YES;[v visit:(v->focus+1)%int(v->stops.size())];
 });tint(preview);preview.enabled=ready;
 y+=44;
 NSString* msg=mode==2?@"室内活动为主，场馆之间仍需露天步行":@"点击站名飞往现场，点「地图」查看二维路线";
 if(busy)msg=@"正在计算园路距离…";
 if(!busy&&!ready)msg=trip.problem>0?[NSString stringWithFormat:@"第 %d、%d 站重合或不通，请调整站点",trip.problem,trip.problem+1]:@"未加载精细路网或缺少有效站点";
 hint=label(msg,16,y,328,20,gm::ui(11.5),ready?gm::mute():gm::accent());
 body.frame=NSMakeRect(0,0,358,y+26);
 [body scrollPoint:NSMakePoint(0,std::min(old,std::max(0.,y+26-scroll.bounds.size.height)))];
}
@end
