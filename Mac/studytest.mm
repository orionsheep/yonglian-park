#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "engine/src/Runner.hpp"
#include "engine/src/GuideMap.hpp"
int main(int argc,char** argv){@autoreleasepool{
 NSString*root=argc>1?[NSString stringWithUTF8String:argv[1]]:@"资源";
 GMData*d=[[GMData alloc]initWithRoot:root];
 yl::GuideLink link;
 GNService*n=[[GNService alloc]initWithLink:&link root:root];
 n->toWorld=^simd_double2(simd_double2 p){return d->guideToWorld(p);};
 auto inv=d->guideToWorld.inv();
 n->toGuide=^simd_double2(simd_double2 p){return inv(p);};
 [n loadGround:[root stringByAppendingPathComponent:@"guide"]];
 if(!n->fine||d->spots.size()<150)return 2;
 if(n->crowdFile){
   NSMutableArray* names=[NSMutableArray array];std::vector<simd_double2> wp;
   for(auto& p:d->spots){[names addObject:p.name];wp.push_back(p.world);}
   [n setCrowdNames:names world:wp];
   link.crowdOn=true;
   [n pollCrowd:10];
   auto points=link.getCrowd();
   if(argc>2)return points&&points->empty()?0:7;
   if(!points||points->size()!=2)return 5;
   for(auto& pt:*points){
     if(pt.mark<0||pt.count<=0||pt.level<=0)return 6;
     printf("%s %d %.3f\n",d->spots[pt.mark].name.UTF8String,pt.count,pt.level);
   }
 }
 study::Roads roads;
 int errors=0;
 for(int i=0;i<3;i++){
 auto stops=study::preset(d,i);
 if(stops.size()!=6)return 3;
 auto greedy=stops;
 for(int k=1;k<5;k++){
   int next=k; double best=1e12;
   for(int j=k;j<5;j++){
     auto leg=roads.solve(d,n,{greedy[k-1],greedy[j]},false,0);
     if(leg.problem>=0)return 4;
     if(leg.meters<best){best=leg.meters;next=j;}
   }
   std::swap(greedy[k],greedy[next]);
 }
 double before=1e12;
 for(int opt=-1;opt<=1;opt++){
 auto trip=roads.solve(d,n,opt<0?greedy:stops,opt==1,0);
 int bad=0;
 auto& line=*trip.line;
 for(int j=1;j<line.size();j++){
 auto p=line[j-1],q=line[j];int count=ceil(simd_length(q-p)*10);
 for(int k=0;k<=count;k++){
 auto r=p+(q-p)*(k*1.f/std::max(1,count));
 auto v=[n cell:simd_make_double2(r.x,r.y)];
 bad+=!n->grid.at(v.x,v.y);
 }}
 if(opt<=0)before=std::min(before,trip.meters);
 errors+=(trip.problem>=0||trip.meters<=0||(opt==1&&trip.meters>before+.1)||bad||trip.anchors.size()!=6||trip.stops.front().id!=stops.front().id||trip.stops.back().id!=stops.back().id);
 printf("%d opt=%d error=%d bad=%d %.1f m ",i,opt,trip.problem,bad,trip.meters);
 for(auto stop:trip.stops)printf("%s ",d->spots[stop.id].name.UTF8String);
 puts("");fflush(stdout);
 }}
 return errors;
}}
