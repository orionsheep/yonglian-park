#include <map>
#include <set>
#pragma once
#include "Renderer.hpp"
#include "Movement.hpp"
#include "Route.hpp"
#include "GuideLink.hpp"
#include <cstdint>
namespace yl {
enum class Action : int {
 Free=0,Station=1,Mode=2,Tour=3,Pause=4,Machine=5,
 Zoom=6,Speed=7,Grade=8,Size=9,Trim=10,Brake=11,Reset=12,SelectQuality=13,SelectSize=14,Day=15,Board=16,FlightGear=17
};
struct Event {Action action;float value=0;};
struct Controls {
 F3 move={};
 F2 rotate={},pixel={};
 bool fast=false,slow=false;
 bool engaged()const{return simd_length_squared(move)+simd_length_squared(rotate)+simd_length_squared(pixel)>.0f;}
};
enum class Activity{Hover,Walk,Auto,Landing,Cabin};
struct PoseAngles{
 float az=0,el=0,roll=0,horizontal=65.f;
 F4 K={};
 void from(const Lens&u){
  auto f=u.front.xyz;
  az=atan2f(f.x,f.y)/rad;el=asinf(std::clamp(f.z,-1.f,1.f))/rad;
  F3 R=F3{cosf(az*rad),-sinf(az*rad),0};
  roll=atan2f(simd_dot(u.right.xyz,simd_cross(f,R)),simd_dot(u.right.xyz,R))/rad;
  K=u.intrinsics;horizontal=2.f/rad*atanf(.5f/K.x);
 }
 Lens construct(F3 p,float aspect)const{
  auto cam=orient(p,az,el,horizontal,aspect,roll);cam.intrinsics=K;
  return cam;
 }
};
struct Pilot{
 WorldContact world;
 Travel trip;
 Route route;
 PoseAngles ang;
 ViewState v{};
 Activity mode=Activity::Hover;
 F3 position{},feet{},velocity{},touchdown{},routeVelocity{};
 float landingTime=0,landingBegan=0,landingDuration=0;
 int preset=-1;
 float rate=1.f,walkRate=1.f,tourRate=1.f;
 float tourTime=0.f,targetAngle=65.f;
 float rideClock=0,worldTime=0,offsetEv=0;
 float rideRate=1.f;
 double simulation=0;
 bool turnWheel=true,paused=false,cut=true;
 bool show=false;
 // Independent of the size of the macOS window. No dynamic resolution in any mode.
 static constexpr int widths[6]={1280,1600,1920,2560,3200,3840};
 int resolution=2;
 bool matchSensor=true;
 int lensFormat=0;
 float messageLife=0;
 string cue;
 explicit Pilot(SceneGPU&s):world(s),trip(world),route(s.dataRoot){station(0);}
 float aspect()const{return float(v.width)/v.height;}
 void note(string msg,float t=2.3f){cue=msg;messageLife=t;}
 void adopt(Lens l){v.camera=l;position=l.eye.xyz;ang.from(l);targetAngle=ang.horizontal;}
 void resize(){
  int w=widths[resolution],h=w*9/16;
  if(matchSensor){
   if(lensFormat==1&&resolution>=3){
    w=resolution==5?3927:resolution==4?3273:2618;
    h=resolution==5?2184:resolution==4?1820:1456;
   }else{
    float ratio=lensFormat==1?728.f/1309.f:544.f/960.f;
    h=2*int(lroundf(.5f*w*ratio));
   }
  }
  if(v.width!=w||v.height!=h)cut=true;
  v.width=w;v.height=h;
 }
 void leave(){
  if(preset>=0){
   preset=-1;v.locked=false;v.ev=0;
  }
  if(mode==Activity::Auto){
   mode=Activity::Hover;adopt(v.camera);
   velocity=routeVelocity;
  }
 }
 void freeLook(){leave();if(mode==Activity::Landing)mode=Activity::Hover;}

 void station(int i){
  if(i<0||i>9)return;
  stopFlight();
  preset=-1;v.locked=false;v.ev=0;offsetEv=0;
  velocity={};mode=Activity::Hover;cut=true;
  trip.reset();
  if(i<3){
   const auto& b=route.stations[i];
   lensFormat=i;resize();adopt(b.lens);v.locked=true;v.ev=b.ev;
   preset=i;
   note(i==0?"航拍  05′03″":i==1?"实拍照片机位":"航拍  02′35″");
   return;
  }
  lensFormat=0;matchSensor=false;resize();
  auto set=[&](F3 p,float yaw,float pitch,float angle,bool walk,string label){
   if(walk&&trip.stand(p,feet)){
    p=feet+v3(Travel::Eye);
    mode=Activity::Walk;
   }
   adopt(orient(p,yaw,pitch,angle,aspect()));note(label);
  };
  switch(i){
   case 9:{
    // A free camera near the axis, south of the wheel. It never rides the rim.
    auto c=world.rig.wheel.xyz;
    F3 eye=c+F3{5.26f,-30.47f,9.87f};
    set(eye,-9.11f,-11.19f,69.3f,false,"摩天轮正面");
    break;
   }
   case 3:set(F3{9.6335f,2.923f,4.5f},-96.7036f,7.5f,81.f,true,"白桥东堍");break;
   case 4:set(F3{-53.f,85.f,3.5f},1.f,31.f,81.f,true,"摩天轮南侧");break;
   case 5:set(F3{-6.707f,70.182f,3.42f},-95.6723f,-4.2f,77.f,true,"木桥东堍");break;
   case 6:set(F3{1.3f,-13.f,1.38f},-7.02f,2.3f,74.f,false,"白桥南水道");break;
   case 7:set(F3{38.f,23.f,3.36f},-12.8f,.2f,78.f,true,"场馆西侧");break;
   case 8:set(F3{35.f,-26.f,159.f},-35.6f,-62.2f,72.f,false,"牛岛上空");break;
  }
 }
 // Physical pivot is shared with the animated mesh and collision tree.
 F3 seatPin{},lean{},returnEye{};
 PoseAngles returnLens{};
 int cabin=-1;
 F3 seatedEye()const{
  auto center=pinAt(world.rig,seatPin,drivePhase(rideClock).x);
  return center+v3(-.795f)+lean;
 }
 void board(){
  stopFlight();
  if(mode==Activity::Cabin){
   mode=Activity::Hover;velocity={};cut=true;trip.reset();
   if(!trip.safe(returnEye)){
    station(9);note("原位置被占用，已回到轮前");return;
   }
   position=returnEye;ang=returnLens;targetAngle=ang.horizontal;
   v.camera=ang.construct(position,aspect());note("离开吊厢 · 自由飞行");return;
  }
  leave();returnEye=position;returnLens=ang;
  auto hub=world.rig.wheel.xyz;
  F3 nearDoor=hub-v3(15.37346f);
  float best=1.e8f;int ordinal=0;
  for(U idx:world.machines){
   auto&part=world.list[idx];if(part.motion!=2)continue;
   ++ordinal;
   F3 pin=instancePivot(world.s.items[part.instance]);
   F3 now=pinAt(world.rig,pin,drivePhase(rideClock).x);
   float range=simd_distance(position,now-v3(.8f));
   float cost=range<3.f?range-10.f:simd_distance(now,nearDoor);
   if(cost<best){best=cost;seatPin=pin;cabin=ordinal;}
  }
  require(cabin>0,"no cabin hinge");
  velocity={};lean={};trip.reset();turnWheel=true;paused=false;cut=true;
  mode=Activity::Cabin;matchSensor=false;resize();
  adopt(orient(seatedEye(),166.33f,-7.f,99.f,aspect()));
  note("乘坐中 · 鼠标环顾   WASD 探身   J 离开",4.f);
 }
 void rideLook(Controls c,float dt){
  steer(c,dt);
  F3 r={cosf(ang.az*rad),-sinf(ang.az*rad),0};
  F3 move=r*c.move.x+F3{-r.y,r.x,0}*c.move.y;
  move*=.147f/std::max(1.f,simd_length(move));
  lean+=blend(dt,.14f)*(move+v3(c.move.z*.092f)-lean);
  F3 next=seatedEye();velocity=(next-position)/dt;position=next;
  v.camera=ang.construct(position,aspect());
 }
 void land(){
  leave();velocity={};
  if(mode==Activity::Walk||mode==Activity::Landing){
   mode=Activity::Hover;note("自由飞行");return;
  }
  F3 p;
  if(!trip.stand(position,p)){note("下方无法站立，按 4 前往白桥");return;}
  mode=Activity::Landing;
  landingBegan=position.z;touchdown=p;
  landingDuration=std::min(3.2f,.42f+fabsf(landingBegan-p.z-Travel::Eye)/32.f);
  landingTime=0;note("垂直降落");
 }
 void tour(){
  if(mode==Activity::Cabin)board();
  if(mode==Activity::Auto){leave();note("已接管");return;}
  leave();mode=Activity::Auto;paused=false;tourTime=0;velocity={};
  adopt(route.at(0,aspect(),&routeVelocity));cut=true;note("沿水道漫游   ·   移动或转向可随时接管");
 }
 void command(Event e){
  if(mode==Activity::Cabin&&e.action==Action::Mode){board();return;}
  float n=e.value;
  // 导览：涉及镜头的按键命令立即接管，停止飞行/环绕
  switch(e.action){
   case Action::Free:case Action::Station:case Action::Mode:case Action::Tour:
   case Action::FlightGear:case Action::Zoom:case Action::Brake:stopFlight();break;
   default:break;
  }
  switch(e.action){
   case Action::FlightGear:{
    if(mode==Activity::Cabin)board();
    leave();mode=Activity::Hover;
    rate=n<0?.25f:n>0?4.f:1.f;
    velocity={};
    note(n<0?"慢飞 · 1.6 m/s":n>0?"快飞 · 25.6 m/s":"巡航 · 6.4 m/s");
    break;
   }
   case Action::Board:board();break;
   case Action::Free:freeLook();break;
   case Action::Station:matchSensor=true;station(int(n));break;
   case Action::Mode:land();break;
   case Action::Tour:tour();break;
   case Action::Pause:paused=!paused;note(paused?"时间暂停":"时间继续");break;
   case Action::Machine:turnWheel=!turnWheel;note(turnWheel?(paused?"已启用转动，按 P 继续时间":"摩天轮与风车运转中"):"摩天轮与风车停止");break;
   case Action::Zoom:leave();targetAngle=std::clamp(targetAngle*exp2f(-n*.16f),15.f,105.f);break;
   case Action::Speed:{
    if(mode==Activity::Cabin)rideRate=std::clamp(rideRate+n*.5f,.5f,4.f);
    else if(mode==Activity::Auto)tourRate=std::clamp(tourRate*exp2f(n*.25f),.25f,2.f);
    else if(mode==Activity::Walk)walkRate=std::clamp(walkRate*exp2f(n*.25f),.2f,1.5f);
    else rate=std::clamp(rate*exp2f(n*.25f),.045f,4.5f);
    break;
   }
   case Action::Day:v.film=!v.film;note(v.film?"自然日间 · 电影增强":"实景校准");break;
   case Action::Grade:v.quality=(v.quality+(n<0?3u:1u))%4;break;
   case Action::Size:resolution=std::clamp(resolution+int(n),0,5);matchSensor=false;resize();break;
   case Action::Trim:offsetEv=std::clamp(offsetEv+n,-2.f,2.f);break;
   case Action::Brake:freeLook();velocity={};break;
   case Action::Reset:rate=walkRate=tourRate=rideRate=1.f;offsetEv=0;break;
   case Action::SelectQuality:v.quality=std::clamp(int(n),0,3);break;
   case Action::SelectSize:resolution=std::clamp(int(n),0,5);matchSensor=false;resize();break;
  }
 }
 float cruise()const{
  return mode==Activity::Auto?tourRate:mode==Activity::Walk?1.68f*walkRate:6.4f*rate;
 }
 static float blend(float dt,float t){return 1.f-expf(-dt/t);}
 static float approach(float a,float b,float w){
  return fabsf(b-a)<.00002f?b:a+(b-a)*w;
 }
 void steer(Controls c,float dt){
  float scope=std::min(1.f,ang.horizontal/67.f)*(c.slow?.29f:1.f);
  F2 d=scope*(c.rotate*(dt*54.f)+c.pixel*.119f);
  ang.az=std::remainder(ang.az+d.x,360.f);
  ang.el=std::clamp(ang.el+d.y,-89.97f,89.97f);
  ang.roll=approach(ang.roll,0,blend(dt,.61f));
  ang.horizontal=approach(ang.horizontal,targetAngle,blend(dt,.086f));
  float w=blend(dt,.45f);
  float x=.5f/tanf(.5f*rad*ang.horizontal);
  ang.K={x,approach(ang.K.y/ang.K.x,aspect(),w)*x,approach(ang.K.z,.5f,w),approach(ang.K.w,.5f,w)};
 }
 void landing(float dt){
  landingTime+=dt;
  float s=Route::satEdge(landingTime/landingDuration);
  float z=landingBegan+(touchdown.z+Travel::Eye-landingBegan)*s;
  auto q=trip.fly(position,v3(z-position.z));
  position=q;
  if(fabsf(position.z-z)>.001f||simd_distance(hv(position),hv(touchdown))>.001f){
   mode=Activity::Hover;note("降落路径被挡");return;
  }
  if(landingTime>=landingDuration){
   feet=touchdown;mode=Activity::Walk;position=feet+v3(Travel::Eye);note("步行");
  }
 }
 void locomotion(Controls c,float dt){
  bool walking=mode==Activity::Walk;
  Lens cam=ang.construct(position,aspect());
  F3 right=F3{cosf(ang.az*rad),-sinf(ang.az*rad),0};
  F3 forward=walking?F3{-right.y,right.x,0}:cam.front.xyz;
  F3 wish=right*c.move.x+forward*c.move.y+v3(walking?0.f:c.move.z);
  if(simd_length_squared(wish)>1.f)wish=simd_normalize(wish);
  float speed=cruise()*(c.fast?(walking?2.28f:3.24f):1.f)*(c.slow?.155f:1.f);
  float relax=walking?.086f:(simd_length_squared(wish)>.0001f?.145f:.094f);
  float b=blend(dt,relax);F3 target=wish*speed;
  F3 delta=target*dt+(velocity-target)*(relax*b);
  velocity+=(target-velocity)*b;
  if(simd_length_squared(velocity)<1.e-5f)velocity={};
  bool change=simd_length_squared(delta)>1.e-12f;
  if(walking){
   if(change)feet=trip.walk(feet,delta);
   float z=approach(position.z,feet.z+Travel::Eye,blend(dt,.063f));
   position=hv(feet)+v3(z);
   velocity.z=0;
  }else if(change||turnWheel){
   position=trip.fly(position,delta,&velocity);
  }
  if(change&&trip.edge)note("已到核心重建区边界",.65f);
 }
 // ===================== 导览穿梭：飞往导览点 =====================
 // 收到 FlyRequest 后从当前相机沿抬高的二次贝塞尔平滑飞到目标的观察机位，视线缓入缓出地转向目标；
 // 到达后可绕目标慢速环绕（约 2 分钟一圈）。玩家任何操作立即接管，回到 Hover 自由飞行。
 // 途中使用 trip.fly 扫掠，终点另做净空检查。
 struct Flight{
  bool active=false;      // 正在飞行
  bool orbiting=false;    // 到达后环绕中
  bool orbitAfter=false;  // 到达后是否环绕
  float t=0,duration=0;   // 已飞时间、总时长（秒）
  F3 a{},b{},c{};         // 二次贝塞尔：起点、抬高的控制点、终点
  F3 focus{};             // 注视的目标点
  float az0=0,el0=0;      // 起飞时的视线方位、俯仰
  float turn=0;           // 方位转角（连续展开，避免 ±180° 跳变）
  float spin=0,radius=0,height=0,clock=0; // 环绕：相机所在方位（度）、水平半径、高度、已环绕时间
  string label;           // 目标名（HUD）
 } flight;
 struct Follow{int style=0;bool active=false;F3 target{};float heading=0;} follow;
 void followTo(F2 xy,float heading){
  if(!follow.active){if(mode==Activity::Cabin)board();leave();flight.active=flight.orbiting=false;mode=Activity::Hover;}
  follow.active=true;follow.heading=heading;
  float z=0;int surface=surfaceBelow(xy,6.f,z);
  if(surface!=1&&surface!=2)z=std::clamp(groundNear(xy,2.f),.3f,4.f);
  follow.target=F3{xy.x,xy.y,z};
 }
 bool guided()const{return flight.active||flight.orbiting||follow.active;}
 void stopFlight(){
  if(!guided())return;
  flight.active=flight.orbiting=follow.active=false;
  mode=Activity::Hover;targetAngle=ang.horizontal;
 }
 void stopOrbit(){
  flight.orbitAfter=false;
  if(flight.orbiting)stopFlight();
 }
 // 目标处的地面（或屋顶、树冠）高度：从重建区顶部往下找可站立面，找不到（水面等）就用水面约 0.3 m
 float groundAt(F2 xy){
  F3 feet;
  if(trip.stand(F3{xy.x,xy.y,Travel::upperLimit.z},feet))return feet.z;
  return .3f;
 }
 // 沿路取地面：从上一点地面高 3 m 处往下找，避开树冠、屋顶；没有上一点就从顶部找
 float groundNear(F2 xy,float prevZ){
  F3 feet;
  if(prevZ>-.5f&&trip.stand(F3{xy.x,xy.y,prevZ+3.f},feet))return feet.z;
  return groundAt(xy);
 }
 // 从 top 竖直往下，找第一块不是植被的表面（树叶、草丛、乔木冠层都穿过去）。
 // 返回类别：0 没打到，1 铺装 / 桥面 / 栈道（能走的路），2 草地泥土，3 其他（屋顶、设施、墙头）
 // 材质名来自重建模型本身，所以这里找到的路和画面里的路是同一块，没有配准误差
 // 材质类别：1 铺装 / 桥面 / 栈道（能走的路），2 草地泥土，3 其他（屋顶、设施、墙头），4 水面
 int materialKind(U m){
  static std::vector<char> kind;
  if(kind.empty()){
   static const std::set<std::string> paved={"asphalt","plaza","pinkPlaza","darkPaver","ridePaver","cement","cementRaw","channelWalk","cowWalk",
    "northApron","pier","pierBoard","bridgeBody","bridgeDamp","bridgeJoint","terrace","step","stepEdge","paintRoad","kerb","granite","greyStone",
    "cutStone","pebble","worksGround","workApron","canopyFloor","poolCoping","slate","board"};
   static const std::set<std::string> soft={"lawn","parkGrass","turf","clover","cowLawn","moss","leafLitter","mudClay","gardenBed","strawBed",
    "stubble","rubble","bank","bankRim","silt"};
   static const std::set<std::string> water={"lake","pond","pool","poolBlue","poolTile"};
   for(auto& n:world.s.materials)kind.push_back(paved.count(n)?1:soft.count(n)?2:water.count(n)?4:3);
  }
  return m<kind.size()?kind[m]:3;
 }
 // 从 top 竖直往下，找第一块不是植被的表面（树叶、草丛、乔木冠层都穿过去），返回 materialKind
 // 材质来自重建模型本身，所以这里找到的路和画面里的路是同一块，没有配准误差
 int surfaceBelow(F2 xy,float top,float& z){
  Bounds box{F3{xy.x-.02f,xy.y-.02f,-20.f},F3{xy.x+.02f,xy.y+.02f,top}};
  float best=-1e9f;int cls=0;
  world.visit(box,[&](const Tri& q){
   if(q.flags&((1u<<10)|(1u<<30)))return;               // Vegetated / 乔木冠层
   if(fabsf(q.normal.z)<.35f)return;                     // 竖墙、栏杆侧面
   simd_float2 a=q.a.xy,b=q.b.xy,c=q.c.xy,p=xy;
   float d=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);if(fabsf(d)<1e-12f)return;
   float w1=((p.x-a.x)*(c.y-a.y)-(p.y-a.y)*(c.x-a.x))/d,w2=((b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x))/d,w0=1-w1-w2;
   if(w0<-1e-4f||w1<-1e-4f||w2<-1e-4f)return;
   float h=w0*q.a.z+w1*q.b.z+w2*q.c.z;
   if(h>top||h<=best)return;
   best=h;cls=materialKind(q.material);
  });
  if(cls)z=best;
  return cls;
 }
 // 俯视勘测：把模型（不含植被）从上往下光栅化到 cell 大小的格子里，每格留最高的面，记下类别和高度
 // 用来生成和模型严格对齐的步行路网：路是模型里铺装材质的那块面，楼、水面自然就不可走
 void surveyGround(F2 lo,F2 hi,float cell,float top,int& W,int& H,std::vector<uint8_t>& cls,std::vector<float>& zs){
  W=int(ceilf((hi.x-lo.x)/cell));H=int(ceilf((hi.y-lo.y)/cell));
  cls.assign(size_t(W)*H,0);zs.assign(size_t(W)*H,-1e9f);
  std::vector<U> top_mat(getenv("YL_SURVEY_STATS")?zs.size():0,0);
  Bounds box{F3{lo.x,lo.y,-20.f},F3{hi.x,hi.y,top}};
  size_t tris=0;
  world.visit(box,[&](const Tri& q){
   if(q.flags&((1u<<10)|(1u<<30)))return;
   if(fabsf(q.normal.z)<.35f)return;
   tris++;
   F3 mn=simd_min(q.a,simd_min(q.b,q.c)),mx=simd_max(q.a,simd_max(q.b,q.c));
   if(mn.z>top)return;
   int x0=std::max(0,int(ceilf((mn.x-lo.x)/cell-.5f))),x1=std::min(W-1,int(floorf((mx.x-lo.x)/cell-.5f)));
   int y0=std::max(0,int(ceilf((mn.y-lo.y)/cell-.5f))),y1=std::min(H-1,int(floorf((mx.y-lo.y)/cell-.5f)));
   if(x0>x1||y0>y1)return;
   simd_float2 a=q.a.xy,b=q.b.xy,c=q.c.xy;
   float d=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);if(fabsf(d)<1e-12f)return;
   int k=0;
   for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){
    simd_float2 p{lo.x+(x+.5f)*cell,lo.y+(y+.5f)*cell};
    float w1=((p.x-a.x)*(c.y-a.y)-(p.y-a.y)*(c.x-a.x))/d,w2=((b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x))/d,w0=1-w1-w2;
    if(w0<-1e-4f||w1<-1e-4f||w2<-1e-4f)continue;
    float h=w0*q.a.z+w1*q.b.z+w2*q.c.z;
    size_t i=size_t(y)*W+x;
    if(h>top||h<=zs[i])continue;
    if(!k)k=materialKind(q.material);
    zs[i]=h;cls[i]=uint8_t(k);if(top_mat.size()==zs.size())top_mat[i]=q.material;
   }
  });
  fprintf(stderr,"地面勘测：%d×%d 格，%zu 个面\n",W,H,tris);
  if(getenv("YL_SURVEY_STATS")){  // 贴地（z<2.5）各材质占格数，用来补路面材质表
   std::map<U,int> n;for(size_t i=0;i<zs.size();i++)if(cls[i]&&zs[i]<2.5f)n[top_mat[i]]++;
   std::vector<std::pair<int,U>> v;for(auto&[m,c]:n)v.push_back({c,m});std::sort(v.rbegin(),v.rend());
   for(size_t i=0;i<std::min<size_t>(40,v.size());i++)fprintf(stderr,"  %-22s kind %d  %d 格\n",world.s.materials[v[i].second].c_str(),materialKind(v[i].second),v[i].first);
  }
 }
 // 大范围目标（片区/总览）取周围几处的最低值，避免正好落在摩天轮、屋顶上
 float groundBelow(F2 xy,float spread){
  float z=groundAt(xy);
  for(F2 o:{F2{1,0},F2{-1,0},F2{0,1},F2{0,-1}})z=std::min(z,groundAt(xy+o*spread));
  return z;
 }
 static float smoother(float u){u=sat(u);return u*u*u*(u*(u*6-15)+10);}
 static F3 bezier(F3 a,F3 b,F3 c,float u){float w=1-u;return a*(w*w)+b*(2*u*w)+c*(u*u);}
 void flyTo(const FlyRequest&r){
  if(mode==Activity::Cabin)board();
  stopFlight();leave();                     // preset 机位先解锁曝光，漫游先接管
  mode=Activity::Hover;velocity={};
  // 按种类取斜距、俯角、注视点抬高
  float slant=70,pitch=30,lift=3;
  switch(r.kind){
   case GuideKind::Spot:slant=70;pitch=30;lift=3;break;
   case GuideKind::Zone:slant=200;pitch=45;lift=0;break;
   case GuideKind::Gate:slant=90;pitch=30;lift=2;break;
   case GuideKind::Free:slant=110;pitch=35;lift=0;break;
   case GuideKind::Overview:slant=180;pitch=62;lift=0;break;
  }
  F3 from=position;
  bool wide=r.kind==GuideKind::Zone||r.kind==GuideKind::Free||r.kind==GuideKind::Overview;
  F3 focus{r.world.x,r.world.y,(wide?groundBelow(r.world,12.f):groundAt(r.world))+lift};
  if(r.label=="摩天轮"){
   focus=world.rig.wheel.xyz;
   slant=86.f; pitch=20.f;
  }
  // 接近方向：沿飞行方向（当前位置指向目标）；距离很近时保持当前朝向；总览固定用「牛岛上空」方位
  // 区外目标只有粗模，拉远抬高看全貌
  F3 lo=Travel::lowerLimit+F3{1.5f,1.5f,0},hi=Travel::upperLimit-F3{1.5f,1.5f,2.f};
  bool outside=focus.x<lo.x||focus.y<lo.y||focus.x>hi.x||focus.y>hi.y;
  if(outside){slant=std::max(slant,140.f);pitch=std::max(pitch,35.f);}
  F3 toward=hv(focus-from);
  float heading=ang.az;
  if(r.kind==GuideKind::Overview)heading=-35.6f;
  else if(simd_length(toward)>12.f)heading=atan2f(toward.x,toward.y)/rad;
  if(r.planDistance>0){slant=r.planDistance;pitch=67;heading=r.planAz;}
  F3 dir{sinf(heading*rad),cosf(heading*rad),0};
  F3 end=focus-dir*(slant*cosf(pitch*rad))+v3(slant*sinf(pitch*rad));
  // 夹在精细重建区内；目标在区外（或终点被夹）时停在区内最近处、抬高并看向目标，且不环绕
  F3 kept=simd_clamp(end,lo,hi);
  bool clipped=outside||simd_length(hv(kept-end))>.01f;
  if(clipped){
   float d=simd_length(hv(focus-kept));
   kept.z=std::max(kept.z,focus.z+std::max(25.f,d*tanf(24.f*rad)));
  }
  end=kept;
  // 终点不能卡在模型里：高于下方地面/屋顶，并且周围留空，否则抬高
  end.z=std::max(end.z,groundAt(F2{end.x,end.y})+3.f);
  end.z=std::min(end.z,hi.z);
  for(int i=0;i<80&&end.z<hi.z&&!trip.safe(end,.8f);i++)end.z=std::min(hi.z,end.z+2.f);
  // 抬高的控制点：远距离先升高再下降
  float dist=simd_distance(from,end);
  F3 mid=from+.306f*(end-from);
  mid.z=std::min(hi.z,std::max(from.z,end.z)+std::min(90.f,.3f*dist));
  flight.active=true;flight.orbiting=false;paused=false;flight.orbitAfter=r.orbit&&!clipped;
  flight.t=0;flight.duration=1.5f+3.f*sat(sqrtf(dist/450.f));
  flight.a=from;flight.b=mid;flight.c=end;flight.focus=focus;
  flight.az0=ang.az;flight.el0=ang.el;flight.turn=0;
  flight.label=r.label.empty()?string("目标"):r.label;
  targetAngle=r.planDistance>0?r.planFov:std::clamp(targetAngle,50.f,85.f);
  note("飞往 "+flight.label,flight.duration+.4f);
  fprintf(stderr,"Flight to %s (%.1f, %.1f, %.1f): from (%.1f, %.1f, %.1f) to (%.1f, %.1f, %.1f), %.2f s, fov %.1f%s\n",
   flight.label.c_str(),focus.x,focus.y,focus.z,from.x,from.y,from.z,end.x,end.y,end.z,flight.duration,targetAngle,clipped?", outside core":"");
 }
 // 视线指向注视点（方位按上一帧连续展开）
 void aimAt(F3 eye,float w){
  F3 d=flight.focus-eye;
  float h=simd_length(hv(d));
  float azT=h>.01f?atan2f(d.x,d.y)/rad:ang.az;
  float elT=atan2f(d.z,std::max(h,.01f))/rad;
  flight.turn+=std::remainder(azT-flight.az0-flight.turn,360.f);
  ang.az=std::remainder(flight.az0+flight.turn*w,360.f);
  ang.el=std::clamp(flight.el0+(elT-flight.el0)*w,-89.f,89.f);
 }
 void glide(float dt){
  F3 last=position;
  if(follow.active){
   float h=follow.heading*rad;F3 dir{sinf(h),cosf(h),0};
   // 已建区内：身后 20 m、高 11 m；走到未建区（只有粗模）时抬高拉远，从区内俯看过去
   F3 t=follow.target;
   bool core=t.x>=Travel::lowerLimit.x&&t.x<=Travel::upperLimit.x&&t.y>=Travel::lowerLimit.y&&t.y<=Travel::upperLimit.y;
   float back=follow.style==1?5.f:follow.style==2?42.f:21.f;
   float above=follow.style==1?3.6f:follow.style==2?52.f:17.f;
   F3 want=t-dir*(core?back:34.f)+F3{0,0,core?above:46.f};
   for(int k=0;k<12&&!trip.safe(want,.4f);k++)want.z+=1.f;
   want=simd_clamp(want,Travel::lowerLimit,Travel::upperLimit);
   float k=1.f-expf(-dt*2.2f);
   position+=(want-position)*k;
   F3 look=follow.target+dir*6.f-position;
   float azT=atan2f(look.x,look.y)/rad,elT=atan2f(look.z,std::max(simd_length(hv(look)),.01f))/rad;
   ang.az=std::remainder(ang.az+std::remainder(azT-ang.az,360.f)*k,360.f);
   ang.el=std::clamp(ang.el+(elT-ang.el)*k,-89.f,89.f);
  }else if(flight.active){
   flight.t+=dt;
   float s=sat(flight.t/flight.duration);
   F3 p=bezier(flight.a,flight.b,flight.c,smoother(s));
   p.z=std::max(p.z,Travel::lowerLimit.z+.5f);   // 不钻到水面/地面以下
   position=p;
   aimAt(p,smoother(s/.8f));                     // 视线在前 80% 时间内转向目标
   if(s>=1.f){
    flight.active=false;position=flight.c;
    note(flight.label,3.f);
    if(flight.orbitAfter){
     F3 off=hv(flight.c-flight.focus);
     flight.orbiting=true;flight.clock=0;
     flight.radius=std::max(4.f,simd_length(off));
     flight.spin=atan2f(off.x,off.y)/rad;flight.height=flight.c.z;
    }else mode=Activity::Hover;
   }
  }else if(flight.orbiting){
   // 环绕：约 120 s 一圈，起步 3 s 内缓慢加速
   flight.clock+=dt;
   flight.spin=std::remainder(flight.spin+dt*3.f*smoother(flight.clock/3.f),360.f);
   F3 p=flight.focus+F3{sinf(flight.spin*rad),cosf(flight.spin*rad),0}*flight.radius;
   p.z=flight.height;
   p=simd_clamp(p,Travel::lowerLimit,Travel::upperLimit);
   // 环绕途中碰到模型就缓慢抬高
   if(!trip.safe(p,.8f)&&flight.height<Travel::upperLimit.z-2.f){
    flight.height=std::min(Travel::upperLimit.z-2.f,flight.height+6.f*dt);
   }
   position=p;
   aimAt(p,1.f);
  }
  if(follow.active){velocity=(position-last)/std::max(dt,1.e-4f);steer(Controls{},dt);return;}
  const F3 intended=position;
  position=trip.fly(last,intended-last);
  if(trip.blocked||simd_distance(position,intended)>.01f){
   stopFlight();velocity={};note("前方有遮挡，已悬停");return;
  }
  velocity=(position-last)/std::max(dt,1.e-4f);
  steer(Controls{},dt);                          // 只做视角、滚转、内参的平滑恢复
 }
 // ===================== 导览穿梭结束 =====================
 void advance(Controls c,float dt){
  dt=std::clamp(dt,.0001f,.137f);
  if(c.engaged()){
   stopFlight();   // 导览：玩家任何操作立即接管，回到自由飞行
   leave();
   if(mode==Activity::Landing&&simd_length_squared(c.move)>0)mode=Activity::Hover;
  }
  messageLife-=dt;
  if(!paused){
   worldTime+=dt;
   if(turnWheel){
    simulation=fmod(simulation+double(dt)*(mode==Activity::Cabin?rideRate:1.f),1024.);
    rideClock=float(simulation);world.move(rideClock);
   }
  }
  if(mode==Activity::Auto){
   if(!paused)tourTime=fmodf(tourTime+dt*tourRate,route.duration);
   adopt(route.at(tourTime,aspect(),&routeVelocity));
   routeVelocity*=tourRate;
   if(paused)routeVelocity={};
  }else if(mode==Activity::Cabin){
   rideLook(c,dt);
  }else if(guided()){
   if(!paused)glide(dt);else velocity={};      // 导览：飞往导览点 / 到达后环绕
   v.camera=ang.construct(position,aspect());
  }else if(preset<0){
   steer(c,dt);
   if(mode==Activity::Landing)landing(dt);
   else locomotion(c,dt);
   v.camera=ang.construct(position,aspect());
  }
  v.inCabin=mode==Activity::Cabin;v.cut=cut;cut=false;v.delta=dt;v.clock=worldTime;v.ride=rideClock;
  v.trim=offsetEv;
 }
};
}

