#pragma once
#import <Cocoa/Cocoa.h>
#import <Carbon/Carbon.h>
#include "Session.hpp"
#include "GuideLink.hpp"
namespace yl{
struct Input {
 GuideLink guide;   // 导览穿梭：飞行请求与相机状态
 std::mutex lock;
 std::array<bool,128> held{};
 Controls state{};
 vector<Event> events;
 std::atomic<bool> stop=false,visible=true,hud=false;
 std::atomic<int> quality=2,size=2,preset=0;
 std::atomic<bool> inCabin=false,nearWheel=false;
 std::atomic<bool> riding=true,paused=false,autoTour=false,film=true;
 string path;
 void pointer(float x,float y){
  std::lock_guard guard(lock);
  state.pixel+=F2{x,-y};
 }
 void modifiers(NSEventModifierFlags mods){
  std::lock_guard guard(lock);
  state.fast=(mods&NSEventModifierFlagShift)!=0;
  state.slow=(mods&NSEventModifierFlagOption)!=0;
 }
 void reset(){
  std::lock_guard guard(lock);
  held.fill(false);state={};
 }
 void button(U code,bool down){
  std::lock_guard guard(lock);if(code<128)held[code]=down;
 }
 void post(Action a,float n=0){
  std::lock_guard guard(lock);events.push_back({a,n});
 }
 void save(string dst){std::lock_guard guard(lock);path=dst;}
 Controls read(Pilot& p,string& dst){
  std::lock_guard guard(lock);
  for(auto item:events){
   if(item.action==Action::Station||item.action==Action::Tour||item.action==Action::Board||item.action==Action::Mode||item.action==Action::FlightGear||item.action==Action::Brake){
    guide.follow=false;guide.take();
   }
   p.command(item);
  }
  events.clear();dst=path;path.clear();
  auto go=[this](int i){return held[i]?1.f:0.f;};
  Controls out=state;state.pixel={};
  out.move={go(kVK_ANSI_D)-go(kVK_ANSI_A),go(kVK_ANSI_W)-go(kVK_ANSI_S),
   std::max(go(kVK_ANSI_E),go(kVK_Space))-std::max(go(kVK_ANSI_Q),go(kVK_ANSI_C))};
  out.rotate={go(kVK_RightArrow)-go(kVK_LeftArrow),go(kVK_UpArrow)-go(kVK_DownArrow)};
  return out;
 }
 void snapshot(Pilot&p){
  preset=p.preset;quality=p.v.quality;size=p.matchSensor?-1:p.resolution;paused=p.paused;
  inCabin=p.mode==Activity::Cabin;
  // 接近轮缘时也显示入口，边缘留出缓冲避免提示闪烁。
  nearWheel=p.mode!=Activity::Auto && simd_distance(p.position,p.world.rig.wheel.xyz)<(nearWheel.load()?47.f:42.f);
  autoTour=p.mode==Activity::Auto;riding=p.turnWheel;film=p.v.film;
 }
};
inline NSString* qualityTitle(int q){
 switch(q){case 0:return @"流畅";case 1:return @"标准";case 2:return @"精细";default:return @"最高";}
}
inline NSString* digest(const Pilot&p,const Chronicle&c){
 NSString* caption=@"飞行";
 if(p.preset>=0)caption=p.preset==0?@"05′03″":p.preset==1?@"近照":@"02′35″";
 else if(p.mode==Activity::Auto)caption=@"漫游";
 else if(p.mode==Activity::Cabin)caption=[NSString stringWithFormat:@"吊厢 %02d",p.cabin];
 else if(p.mode==Activity::Walk)caption=@"步行";
 else if(p.mode==Activity::Landing)caption=@"降落";
 float vel=simd_length(p.mode==Activity::Auto?p.routeVelocity:p.velocity);
 return [NSString stringWithFormat:@"%@%@     %@     相对水面  %+.1f m     %.1f m/s     ×%.2f      %@   %u × %u     %.1f FPS",
 caption,p.paused?@" · 暂停":@"",p.v.film?@"日间增强":@"实景校准",p.position.z,vel,p.mode==Activity::Walk?p.walkRate:p.mode==Activity::Auto?p.tourRate:p.mode==Activity::Cabin?p.rideRate:p.rate,
 qualityTitle(p.v.quality),p.v.width,p.v.height,c.fps.load()];
}
}

