// 园区数据：导览点位（guide/points.json，含引擎坐标与 WGS-84）、小程序分类清单（小程序/清单.json + 缩略图）、推荐游线。
#pragma once
#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#include <simd/simd.h>
#include <vector>
#include <string>
#include "../Engine/Nav.hpp"

namespace pl {
struct Spot {
 NSString *ident, *zone, *name, *kind, *desc;
 int num = -1;
 simd_double2 guide = 0, world = 0;
 bool core = false, geo = false;
 double lng = 0, lat = 0;
};
// 小程序地图页底部的 6 个分类
enum Tab { Scenic = 0, Stay, Water, Food, Visitor, Toilet, TabCount };
NSString* tabName(int t);
NSString* tabSymbol(int t);  // SF Symbols
// 列表条目：小程序清单里的条目（有缩略图、标签），或点位表里的点
struct Entry {
 NSString* name; NSString* sub;   // 名称、副标题（分区 · 编号）
 NSArray<NSString*>* tags;
 UIImage* thumb;                  // 小程序缩略图（没有就画分类圆标）
 int spot = -1;                   // 点位下标；-1 = 小程序里有、点位表还没有坐标
};
struct Route {
 NSString* name; NSString* note; bool walk;
 std::vector<simd_float2> line;   // 引擎坐标折线（导览图推荐游线）
 std::vector<int> stops;          // 沿线依次经过的点位
 double meters = 0;
};
inline bool scenic(const Spot& p) { return [p.kind isEqual:@"景点"] || [p.kind isEqual:@"营地"]; }
inline NSString* placeOf(const Spot& p) {
 if (scenic(p) && p.zone) return p.num >= 0 ? [NSString stringWithFormat:@"%@ · %d 号", p.zone, p.num] : p.zone;
 if ([p.kind isEqual:@"分区"]) return @"园区分区";
 return p.kind;
}
inline float tagRange(const Spot& p) {
 if ([p.kind isEqual:@"分区"]) return 1e9;
 if ([p.kind isEqual:@"大门"]) return 900;
 if (scenic(p)) return 420;
 return 160;
}
inline int tagPriority(const Spot& p) {
 if ([p.kind isEqual:@"分区"]) return 0;
 if ([p.kind isEqual:@"大门"]) return 1;
 if (scenic(p)) return 2;
 return 3;
}

struct Places {
 std::vector<Spot> spots;
 std::vector<Entry> tabs[TabCount];
 std::vector<Route> routes;
 gn::Affine guideToWorld, wgsToWorld, worldToWgs; bool geo = false;
 bool load(NSString* dir, NSString** problem);
 int find(NSString* name) const;
 bool inTab(int spot, int tab) const;
 void buildRoutes(NSString* dir, const yl::NavSession& nav);
};
// WGS-84 → GCJ-02（交给苹果地图时用；中国境内 MapKit 显示 GCJ-02）
simd_double2 wgsToGcj(simd_double2 lnglat);
}
