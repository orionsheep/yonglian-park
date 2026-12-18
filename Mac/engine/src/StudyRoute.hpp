#pragma once
#include <map>
#include <atomic>
namespace study {
using Line=std::vector<simd_float2>;
struct Stop {int id, minutes; NSString* lesson=nil;};
using Stops=std::vector<Stop>;
struct Trip {
 Stops stops;
 Line anchors;
 std::shared_ptr<Line> line=std::make_shared<Line>();
 std::vector<double> legs;
 double meters=0;
 int problem=-1;
};
struct Leg {Line points;double meters=0;};
// Accessed only by the planner's serial queue. The surveyed grid is immutable after loadGround.
struct Roads {
 std::map<std::pair<int,int>,Leg> cache;
 std::atomic<int> revision{0};
 Trip solve(GMData* data,GNService* nav,const Stops& original,bool sort,int version){
  Trip t;t.stops=original;
  int n=int(original.size());
  if(!nav->fine||n<2||n>10){t.problem=0;return t;}
  if(cache.size()>220)cache.clear();
  auto leg=[&](int a,int b)->Leg&{
   auto [it,fresh]=cache.try_emplace(std::minmax(a,b));
   auto& l=it->second;
   if(fresh){
    auto& p=data->spots;
    if(a==b){l.meters=0;return l;}
    if(![nav pathFrom:p[std::min(a,b)].world to:p[std::max(a,b)].world into:l.points study:YES])l.meters=1.e12;
    for(size_t k=1;k<l.points.size();++k)l.meters+=simd_length(l.points[k]-l.points[k-1])*gn::MeterPerUnit;
   }
   return l;
  };
  // Keep both ends fixed. Exhaustive over at most 8! permutations, using cached road distances.
  if(sort&&n>3){
   double costs[10][10]={};
   for(int a=0;a<n;a++)for(int b=0;b<a;b++){
    if(version!=revision.load())return t;
    costs[a][b]=costs[b][a]=leg(original[a].id,original[b].id).meters;
   }
   std::vector<int> order;for(int i=0;i<n;i++)order.push_back(i);
   double best=1.e15;
   do{
    double sum=0;for(int i=1;i<n;i++)sum+=costs[order[i-1]][order[i]];
    if(sum+.01<best){best=sum;for(int i=1;i<n-1;i++)t.stops[i]=original[order[i]];}
   }while(std::next_permutation(order.begin()+1,order.end()-1));
  }
  t.legs.push_back(0);
  for(int i=1;i<n;i++){
   if(version!=revision.load())return t;
   int a=t.stops[i-1].id,b=t.stops[i].id;
   auto& l=leg(a,b);
   if(l.points.empty()){t.problem=i;t.line->clear();t.anchors.clear();return t;}
   auto append=[&](auto first,auto last){
    if(i==1)t.anchors.push_back(*first);
    else if(simd_distance(t.line->back(),*first)>.01f){t.problem=i;return;}
    t.line->insert(t.line->end(),first+(i==1?0:1),last);t.anchors.push_back(t.line->back());
   };
   if(a<b)append(l.points.begin(),l.points.end());else append(l.points.rbegin(),l.points.rend());
   if(t.problem>=0){t.line->clear();t.anchors.clear();return t;}
   t.meters+=l.meters;t.legs.push_back(l.meters);
  }
  return t;
 }
};
static NSArray* menus(){return @[@"农耕探源",@"湿地观察",@"雨天工坊"];}
static NSArray* presets(int i){
 if(i==1)return @[@[@"西门",@5,@"集合分组"],@[@"孔雀园",@20,@"观察羽色"],@[@"水豚",@20,@"比较栖息环境"],@[@"天鹅湖",@25,@"记录水鸟"],@[@"栈桥",@15,@"绘制水岸剖面"],@[@"东门",@0,@"离园"]];
 if(i==2)return @[@[@"东门",@5,@"集合分组"],@[@"豆腐坊",@25,@"认识豆制品"],@[@"老味道粉条坊",@25,@"淀粉的变化"],@[@"永瓷工坊",@35,@"陶土塑形"],@[@"永联美术馆",@20,@"作品赏析"],@[@"东门",@0,@"离园"]];
 return @[@[@"北门",@5,@"集合分组"],@[@"农耕谚语林",@20,@"解读节气"],@[@"农家小院",@30,@"认识农具"],@[@"牛岛",@20,@"耕作与畜力"],@[@"摩天轮",@15,@"俯瞰田园格局"],@[@"西门",@0,@"离园"]];
}
static int match(GMData* d,NSString* loc,NSString* activity){
 for(NSString* s in @[loc?:@"",activity?:@""]){
  int best=-1;NSUInteger len=0;
  for(int j=0;j<int(d->spots.size());j++){
   auto& pt=d->spots[j];
   if(!pt.name.length||![s containsString:pt.name])continue;
   if(pt.name.length>len){best=j;len=pt.name.length;}
   else if(pt.name.length==len)best=-2;
  }
  if(best!=-1)return best;
 }
 return -1;
}
static Stops preset(GMData*d,int i){
 Stops list;
 for(NSArray* item in presets(i)){
  int idx=match(d,item[0],nil);
  if(idx<0)return {};
  list.push_back({idx,[item[1] intValue],item[2]});
 }
 return list;
}
static int walk(double meters){return int(ceil(meters/65.));}
static NSString* clock(int m){return [NSString stringWithFormat:@"%@%02d:%02d",m>=2880?@"第三日 ":m>=1440?@"次日 ":@"",(m/60)%24,m%60];}
}
