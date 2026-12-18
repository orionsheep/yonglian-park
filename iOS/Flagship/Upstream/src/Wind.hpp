#pragma once
#include "Mechanism.hpp"
#include <random>
namespace yl {
static_assert(sizeof(MTLAccelerationStructureInstanceDescriptor)==64&&offsetof(MTLAccelerationStructureInstanceDescriptor,mask)==52);
struct Wind {
 Kernel update;
 Buffer rest,params,instances,scratch,bends;
 MTLInstanceAccelerationStructureDescriptor *top;
 Rig rig{};
 std::array<F3,20> pins{};
 float lastBuildRide=0;
 void init(SceneGPU&s,id<MTLLibrary> lib,bool separate=false){
  auto& gpu=s.gpu;
  update=gpu.kernel(lib,@"animate");
  rest=gpu.copy(s.items);
  std::mt19937 rng(1136u);std::uniform_real_distribution<float> rand(0,1);
  vector<F4> props(s.items.size());
  rig=surveyRig(s);
  std::size_t count=s.items.size();
  instances=gpu.alloc(count*sizeof(MTLAccelerationStructureInstanceDescriptor));
  auto *ptr=(MTLAccelerationStructureInstanceDescriptor*)instances.contents;
  size_t cabins=0,veg=0;
  for(size_t i=0;i<count;i++){
   const auto& e=s.items[i];const auto&p=s.mesh[e.meta.w];
   s.writeTransform(ptr[i],e);
   float rate=0,amount=0,z=e.tint.w;
   if(p.layer==Overstory){
    amount=p.label.find("willow")!=string::npos?.0068f:.0043f;
    rate=5.75f/sqrtf(std::max(1.f,z));
   }else if(p.layer==Shrub){
    amount=.014f;rate=4.18f;
   }else if(p.layer==Blade&&p.label.find("零物")==string::npos){
    amount=.068f;rate=7.916f;
   }
   if(amount>0.f){
    props[i]={amount*(.61f+.596f*rand(rng)),rate*(.868f+.31f*rand(rng)),rand(rng)*6.283f,rand(rng)*6.283f};
    ++veg;
   }
   if(auto motion=linkage(p)){
    if(separate)ptr[i].mask=Machine;
    props[i].x=-float(motion);
    if(motion==2){
     pins.at(cabins)=instancePivot(e);
     props[i].y=float(cabins++);
    }
   }
  }
  require(cabins==20,"Cabin count mismatch");
  params=gpu.copy(props);bends=gpu.alloc(count*sizeof(F4),true);
  top=[MTLInstanceAccelerationStructureDescriptor descriptor];top.instancedAccelerationStructures=s.bases;
  top.instanceDescriptorBuffer=instances;top.instanceCount=count;
  top.usage=MTLAccelerationStructureUsageRefit;
  auto sizes=[gpu.dev accelerationStructureSizesWithDescriptor:top];
  scratch=gpu.alloc(std::max<NSUInteger>(4096,std::max(sizes.buildScratchBufferSize,sizes.refitScratchBufferSize)),true);
  fprintf(stderr,"Live TLAS %zu plants %zu cabins, scratch %lu KiB\n",veg,cabins,sizes.buildScratchBufferSize/1024);
 }
 void prepare(SceneGPU&s,Cmd cmd,float t,float ride,float wind=1.f){
  F2 a=drivePhase(ride);
  for(U i=0;i<20u;i++)rig.previousPin[i]=four(pinAt(rig,pins[i],rig.time.y)-pinAt(rig,pins[i],a.x));
  rig.previousPin[0].w=rig.time.y-a.x;rig.previousPin[1].w=rig.time.z-a.y;
  rig.time={t,a.x,a.y,wind};
  auto e=[cmd computeCommandEncoder];e.label=@"Gust and suspended cabins";
  [e setBuffer:rest offset:0 atIndex:0];[e setBuffer:params offset:0 atIndex:1];[e setBuffer:s.itemBuffer offset:0 atIndex:2];
  [e setBuffer:instances offset:0 atIndex:3];[e setBytes:&rig length:sizeof(rig) atIndex:4];
  [e setBuffer:bends offset:0 atIndex:5];
  dispatch(e,update,U(s.items.size()),1,1,128,1,1);
  [e endEncoding];
  auto build=[cmd accelerationStructureCommandEncoder];build.label=@"Dynamic canopy and equipment";
  if(std::abs(ride-lastBuildRide)>5.f){
   [build buildAccelerationStructure:s.root descriptor:top scratchBuffer:scratch scratchBufferOffset:0];lastBuildRide=ride;
  }else{
   [build refitAccelerationStructure:s.root descriptor:top destination:nil scratchBuffer:scratch scratchBufferOffset:0];
  }
  [build endEncoding];
 }
};
}
