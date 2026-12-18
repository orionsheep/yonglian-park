#pragma once
#include "Input.hpp"
#include "GuideOverlay.hpp"
#include <functional>
namespace yl {
struct Runner {
 Input& input;
 Session test;
 CAMetalLayer* layer;
 MetalCore gpu;
 string root;
 std::shared_ptr<Chronicle> book=std::make_shared<Chronicle>();
 std::function<void(U,U)> dimension;
 std::function<void(NSString*,NSString*)> status;
 std::function<void()> online;
 std::function<void(int)> exerciseInputs;
 std::function<void(const string&)> captured;  // 存图之后通知主线程（导览界面叠加自检用）

 Runner(Input&i,Session cfg,CAMetalLayer*l,string dir):input(i),test(cfg),layer(l),gpu(l.device),root(dir){
  book->log=cfg.automatic;
 }
 // 导览穿梭：每帧把相机状态写回 GuideLink，供小地图显示位置和朝向
 void publish(Pilot&p){
  auto&g=input.guide;const Lens&cam=p.v.camera;
  F3 e=cam.eye.xyz,f=cam.front.xyz;
  if(g.studyOn.load()){std::lock_guard hold(g.lock);g.projection={e,f,cam.right.xyz,cam.down.xyz,cam.intrinsics};}
  g.camX=e.x;g.camY=e.y;g.camZ=e.z;
  g.camAz=atan2f(f.x,f.y)/rad;g.camEl=asinf(std::clamp(f.z,-1.f,1.f))/rad;
  g.camHfov=2.f/rad*atanf(.5f/cam.intrinsics.x);
  g.flying=p.flight.active;g.orbiting=p.flight.orbiting;
 }
 std::function<void(int)> replay;
 std::function<void(Capture&,int)> movie;
 int movieFPS=30;
 void run(){
  double init=CACurrentMediaTime();
  Renderer r(gpu,root+"/runtime"); r.start(root+"/metal");
  Pilot p(r.scene);
  GuideOverlay overlay(gpu.dev,layer.pixelFormat);
  overlay.paintMap=&r.light.routeMap;overlay.paint=&r.light.routePaint;
  if(!input.guide.getSurvey() || getenv("YL_SURVEY_DUMP")){  // 精细重建区的步行路网直接从模型里勘测出来（与画面严格对齐），导航用它替换手绘导览图在这一区域的代价
   double t0=CACurrentMediaTime();
   auto S=std::make_shared<GuideLink::Survey>();S->x0=-210;S->y0=-160;S->cell=.5f;
   p.surveyGround(F2{S->x0,S->y0},F2{180,234},S->cell,40.f,S->w,S->h,S->cls,S->z);
   input.guide.setSurvey(S);
   if(const char* out=getenv("YL_SURVEY_DUMP")){  // 勘测结果存成原始字节（每格类别），核对用
    if(FILE* fp=fopen(out,"wb")){fwrite(S->cls.data(),1,S->cls.size(),fp);fclose(fp);fprintf(stderr,"勘测图 %d×%d 写到 %s\n",S->w,S->h,out);}
   }
   fprintf(stderr,"地面勘测用时 %.2f s\n",CACurrentMediaTime()-t0);
  }
  fprintf(stderr,"Renderer online in %.3f s. Live allocation %.3f GiB\n",CACurrentMediaTime()-init,gpu.dev.currentAllocatedSize/1073741824.);
  auto report=book;
  double last=0,information=0;
  bool first=true;
  NSString*shown=nil;
  U oldW=0,oldH=0;
  double haveWaited=0;
  while(!input.stop&&!test.done()){
   @autoreleasepool {
    if(report->failed)throw std::runtime_error("Command buffer failed");
    if(!test.automatic&&!input.visible){
     last=0;std::this_thread::sleep_for(std::chrono::milliseconds(70));continue;
    }
    double start=CACurrentMediaTime();
    if(test.exercise)exerciseInputs(test.frame);
    test.begin(p);
    const int frameID=test.frame;
    if(replay)replay(frameID);
    string path;
    auto controls=input.read(p,path);
    if(test.automatic&&!test.exercise&&!replay){controls={};path.clear();}
    if(p.v.width!=oldW||p.v.height!=oldH){
     oldW=p.v.width;oldH=p.v.height;
     dimension(oldW,oldH);
    }
    id<CAMetalDrawable> drawable=[layer nextDrawable];
    if(!drawable){
     if(!haveWaited)haveWaited=start;
     if(test.automatic&&start-haveWaited>10.)throw std::runtime_error("No display drawable");
     continue;
    }
    haveWaited=0;
    if(drawable.texture.width!=oldW||drawable.texture.height!=oldH){
     oldW=oldH=0;continue;
    }
    double acquired=CACurrentMediaTime();
    float dt=last?float(acquired-last):1.f/60.f;
    last=acquired;
    if(test.automatic&&test.frame==0)dt=1.f/60.f;
    if(replay)dt=1.f/movieFPS;
    // 导览穿梭：取主线程的飞行请求 / 停止环绕（玩家操作由 advance 内部接管）
    if(auto req=input.guide.take())p.flyTo(*req);
    if(input.guide.stopOrbit.exchange(false))p.stopOrbit();
    // 导航跟随：主线程打开跟随且有定位时，每帧把行人位置交给镜头；玩家一操作就退出跟随
    p.follow.style=input.guide.followStyle.load();
    if(input.guide.follow.load()&&input.guide.meOn.load()){
     if(controls.engaged())input.guide.follow=false;
     else p.followTo(F2{input.guide.meX.load(),input.guide.meY.load()},input.guide.meHeading.load());
    }else if(p.follow.active)p.stopFlight();
    p.advance(controls,dt);
    publish(p);
    const ViewState& v=p.v;
    double physical=CACurrentMediaTime();
    input.snapshot(p);
    if(start-information>.168){
     if(input.hud){
      shown=digest(p,*report);
      status(shown,p.messageLife>0?ns(p.cue):@"");
     }else if(shown){status(nil,nil);shown=nil;}
     information=start;
    }
    r.prepare(v);
    auto b=gpu.cmd();b.label=@"永联 · 实时光照";
    r.draw(b,v,drawable.texture);
    overlay.encode(b,drawable.texture,r.surfaces.depth[r.frame.tick.x&1u],v.camera,input.guide,p,replay?double(frameID)/movieFPS:acquired);  // 地标名牌：同一命令缓冲、同一相机，零延迟
    Timing record{test.step,test.frame+1,v.width,v.height,v.quality,r.frame.tick.x,r.frame.tick.w,
     test.frame?acquired-test.began:0,v.camera.eye.xyz,v.camera.front.xyz,p.tourTime,v.clock,v.ride,
     start,acquired,physical,0};
    if(test.automatic)path=test.advance(acquired);
    Capture shot;
    if(movie||!path.empty()){
     shot.encode(gpu,b,drawable.texture,path);
     record.capture=true;
    }
    record.submit=CACurrentMediaTime();
    int no=report->add(record);
    [drawable addPresentedHandler:^(id<MTLDrawable>d){report->presented(no,d.presentedTime);}];
    [b addCompletedHandler:^(Cmd command){report->complete(no,command);}];
    [b presentDrawable:drawable];
    [b commit];
    if(first){
     first=false;[b waitUntilCompleted];online();
     fprintf(stderr,"Initial frame submitted in %.3fs. Active allocation %.3f GiB\n",CACurrentMediaTime()-init,gpu.dev.currentAllocatedSize/1073741824.);
    }
    if(movie){
     [b waitUntilCompleted];require(b.status==MTLCommandBufferStatusCompleted,"Video capture failed");
     movie(shot,frameID);
     if(frameID%movieFPS==0)fprintf(stderr,"MOVIE %d mode=%d follow=%d z=%.2f cabin=%d speed=%.2f film=%d\n",frameID/movieFPS,int(p.mode),int(p.follow.active),p.position.z,p.cabin,p.rideRate,int(p.v.film));
    }else if(!path.empty()){
     [b waitUntilCompleted];require(b.status==MTLCommandBufferStatusCompleted,"Drawable could not be read");
     shot.save();
     fprintf(stderr,"Saved %d × %d drawable: %s\n",shot.w,shot.h,path.c_str());
     p.note("已存储 PNG");
     if(captured)captured(path);
    }
   }
  }
  @autoreleasepool{
   Cmd out=gpu.cmd();waitGPU(out);
   if(test.automatic)report->finish(test);
   fprintf(stderr,"Scene allocation at exit %.3f GiB\n",gpu.dev.currentAllocatedSize/1073741824.);
  }
 }
};
}

