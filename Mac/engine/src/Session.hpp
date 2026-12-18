#pragma once
#include "Capture.hpp"
#include "Pilot.hpp"
#include <mutex>
#include <atomic>
#include <condition_variable>
namespace yl {
// Optional reproducible validation. Commands use the same Pilot and draw loop.
struct ShotPlan {
 string name,destination;
 int station=1,quality=2,res=2,count=0;
 bool native=false,ride=true,tour=false,board=false;
 int film=-1;float snapshotTime=-1;
 float from=0,tourRate=1,duration=0;
 // 导览穿梭测试："fly":[x,y] 在该步开始时发 FlyRequest；"keep":true 接着上一步，不重置机位
 bool fly=false,orbit=true,keep=false;
 F2 flyAt{};int kind=0;string label;
 void start(Pilot&p){
  if(film>=0)p.v.film=bool(film);
  if(!keep){
  p.command({Action::SelectSize,float(res)});
  p.command({Action::SelectQuality,float(quality)});
  p.command({Action::Station,float(station-1)});
  if(!native)p.command({Action::SelectSize,float(res)});
  // Every measured segment explicitly starts at the survey phase. Normal play never resets.
  p.turnWheel=ride;p.paused=snapshotTime>=0;if(p.paused)p.worldTime=snapshotTime;p.rideClock=0;p.simulation=0;p.world.move(0);
  if(tour){
   p.command({Action::Tour});
   p.tourRate=std::clamp(tourRate,.25f,2.f);p.tourTime=std::clamp(from,0.f,p.route.duration);
  }
  }
  if(board)p.command({Action::Board});
  if(fly)p.flyTo(FlyRequest{flyAt,GuideKind(std::clamp(kind,0,4)),label,orbit});
  fprintf(stderr,"Step %s   %u x %u   quality %u   %s\n",name.c_str(),p.v.width,p.v.height,p.v.quality,tour?"tour":"station");
 }
};
struct Session {
 int step=0,frame=0;
 double began=0;
 bool automatic=false,exercise=false;
 string trace;
 vector<ShotPlan> sections;
 Session(){}
 explicit Session(NSString* path){
  if(!path)return;
  NSDictionary* doc=json(str(path));
  automatic=true;trace=str(doc[@"csv"]);exercise=[doc[@"exercise"]boolValue];
  for(NSDictionary* row in doc[@"steps"]){
   ShotPlan a;
   a.board=[row[@"board"]boolValue];
   a.name=str(row[@"id"]);
   if(row[@"film"])a.film=[row[@"film"]boolValue]?1:0;
   a.destination=row[@"out"]?str(row[@"out"]):"";
   if(row[@"snapshotTime"])a.snapshotTime=[row[@"snapshotTime"]floatValue];
   a.native=[row[@"sensor"]boolValue];a.ride=row[@"ride"]?[row[@"ride"]boolValue]:true;a.tour=[row[@"tour"]boolValue];
   a.station=row[@"station"]?[row[@"station"]intValue]:1;
   a.quality=row[@"quality"]?[row[@"quality"]intValue]:2;
   a.res=row[@"res"]?[row[@"res"]intValue]:2;
   a.from=[row[@"from"]floatValue];a.duration=[row[@"seconds"]floatValue];
   a.tourRate=row[@"speed"]?[row[@"speed"]floatValue]:1.f;
   a.count=[row[@"frames"]intValue];
   if(NSArray* f=row[@"fly"]){a.fly=true;a.flyAt=F2{[f[0]floatValue],[f[1]floatValue]};}
   a.kind=[row[@"kind"]intValue];a.keep=[row[@"keep"]boolValue];
   a.orbit=row[@"orbit"]?[row[@"orbit"]boolValue]:true;
   a.label=row[@"label"]?str(row[@"label"]):a.name;
   require(!a.name.empty()&&a.name.find(',')==string::npos&&(a.duration>.0f||a.count>0),"Invalid playback step");
   require(a.destination.empty()||(!std::filesystem::exists(a.destination)&&(a.count>0||a.duration>0)),"Capture name in use or missing capture frame");
   sections.push_back(a);
  }
  require(!sections.empty()&&trace.size()>1,"Incomplete test run");
 }
 ShotPlan& current(){return sections.at(step);}
 bool done()const{return automatic&&step>=int(sections.size());}
 void begin(Pilot& pilot){
  if(!automatic||frame>0)return;
  current().start(pilot);
 }
 string advance(double stamp){
  if(!automatic)return "";
  if(frame==0)began=stamp;
  ShotPlan& run=current();
  ++frame;
  if((run.count>0&&frame==run.count)||(run.duration>0&&stamp-began>=run.duration)){
   ++step;frame=0;
   return run.destination;
  }
  return "";
 }
};
struct Timing {
 int step,seq;
 U w,h,q,tick,steady;
 double second;
 F3 eye,look;
 float walk,clock,ride;
 double t0,t1,t2,submit;
 double gpu0=0,gpu1=0,callback=0,presented=-1;
 bool capture=false;
};
struct Chronicle{
 std::mutex lock;
 std::condition_variable change;
 int total=0,drawn=0,retired=0,successful=0;
 std::atomic<bool> failed{false};
 std::atomic<double> fps{0},gpuMs{0};
 double epoch=0,base=0;
 int recent=0;
 vector<Timing> rows;
 bool log=false;
 void error(string msg){
  if(!failed.exchange(true))fprintf(stderr,"Metal failure %s\n",msg.c_str());
 }
 int add(Timing val){
  std::lock_guard guard(lock);
  if(!total)epoch=val.t0;
  if(log)rows.push_back(val);
  return total++;
 }
 void presented(int i,double stamp){
  {
   std::lock_guard guard(lock);
   if(log)rows[i].presented=stamp;
   if(stamp>0){
    ++successful;
    if(!base){base=stamp;recent=0;}
    else {
     ++recent;
     if(stamp-base>.65){fps=recent/(stamp-base);recent=0;base=stamp;}
    }
   }
   ++drawn;
  }
  change.notify_all();
 }
 void complete(int i,Cmd b){
  double finish=CACurrentMediaTime();
  if(b.status==MTLCommandBufferStatusError)error(str(b.error.localizedDescription));
  {
   std::lock_guard guard(lock);
   if(log){
    auto&r=rows[i];r.gpu0=b.GPUStartTime;r.gpu1=b.GPUEndTime;r.callback=finish;
   }
   gpuMs=.94*gpuMs.load()+.06*1000.*(b.GPUEndTime-b.GPUStartTime);
   ++retired;
  }
  change.notify_all();
 }
 void finish(Session& s){
  std::unique_lock guard(lock);
  change.wait_for(guard,std::chrono::seconds(4),[&]{return drawn>=total&&retired>=total;});
  fprintf(stderr,"Display submitted %d, completed %d, callbacks %d, presented %d.\n",total,retired,drawn,successful);
  FILE* f=fopen(s.trace.c_str(),"w");
  require(f!=nullptr,"Cannot create "+s.trace);
  fprintf(f,"step,frame,width,height,quality,temporal,still,seconds,x,y,z,dx,dy,dz,path,world,ride,begin,acquired,physics,submitted,gpu_start,gpu_end,done,present,capture\n");
  for(const auto&r:rows){
   auto v=r.eye,d=r.look;
   fprintf(f,"%s,%d,%u,%u,%u,%u,%u,%.7f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.8f,%.8f,%.8f,%.8f,%.8f,%.8f,%.8f,%.8f,%u\n",
    s.sections.at(r.step).name.c_str(),r.seq,r.w,r.h,r.q,r.tick,r.steady,r.second,v.x,v.y,v.z,d.x,d.y,d.z,
    r.walk,r.clock,r.ride,r.t0-epoch,r.t1-epoch,r.t2-epoch,r.submit-epoch,
    r.gpu0-epoch,r.gpu1-epoch,r.callback-epoch,r.presented>0?r.presented-epoch:r.presented,unsigned(r.capture));
  }
  fclose(f);
  for(auto&r:rows)if(r.capture)fprintf(stderr,"Save %s frame %d, time %.4f GPU %.3f ms, present %.6f\n",s.sections.at(r.step).name.c_str(),r.seq,r.second,(r.gpu1-r.gpu0)*1.e3,r.presented>0?r.presented-epoch:r.presented);
  require(!failed.load()&&retired==total,"Invalid GPU execution");
 }
};
}

