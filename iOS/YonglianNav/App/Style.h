// i永联 小程序视觉：配色、字体、名牌图（移植 engine/src/GuideMap.hpp 的 gm::tagImage / drawDrop / kindIcon / crowdChipImage）。
#pragma once
#import <UIKit/UIKit.h>
#import <Metal/Metal.h>
#include "Places.h"
#include "../Engine/Overlay.hpp"

namespace st {
inline UIColor* hex(uint32_t v, CGFloat a = 1) { return [UIColor colorWithRed:((v >> 16) & 255) / 255. green:((v >> 8) & 255) / 255. blue:(v & 255) / 255. alpha:a]; }
inline UIColor* ochre(CGFloat a = 1) { return hex(0xa97515, a); }      // 赭金：图钉
inline UIColor* ochreDeep(CGFloat a = 1) { return hex(0x7d5410, a); }
inline UIColor* cinnabar(CGFloat a = 1) { return hex(0xac0000, a); }   // 朱红：选中
inline UIColor* olive(CGFloat a = 1) { return hex(0x6e8f3e, a); }      // 橄榄绿：品牌、按钮
inline UIColor* cream(CGFloat a = 1) { return hex(0xfffcf3, a); }      // 奶白：卡片
inline UIColor* umber(CGFloat a = 1) { return hex(0x4a3410, a); }      // 深褐：字
inline UIColor* paper(CGFloat a = 1) { return hex(0xf3ecdc, a); }      // 面板纸色
inline UIColor* ash(CGFloat a = 1) { return hex(0xa79d8c, a); }        // 未建模
UIFont* song(CGFloat s, bool bold = true);
UIFont* rounded(CGFloat s, UIFontWeight w = UIFontWeightBold);
UIColor* zoneColor(NSString* z);
UIColor* crowdColor(int level);
// 名牌（built：已建模；hot：选中）。返回 CGImage，size 为点尺寸
CGImageRef tagImage(const pl::Spot& p, bool built, bool hot, CGFloat scale, CGSize* size);
CGImageRef crowdChipImage(NSString* name, int count, int level, CGFloat scale, CGSize* size);
UIImage* kindBadge(const pl::Spot& p, CGFloat d);  // 列表里没有缩略图时的分类圆标
}

// 名牌图集：所有地标名牌（选中的换高亮图）+ 河豚五档 + 客流名称人数牌，排进一张 BGRA 纹理
@interface LabelAtlasBuilder : NSObject
- (instancetype)initWithDevice:(id<MTLDevice>)dev places:(pl::Places*)places scale:(CGFloat)scale puffers:(NSArray<UIImage*>*)puffers;
- (void)buildInto:(yl::LabelAtlas*)atlas hot:(int)hot crowd:(const std::vector<yl::NavLink::Crowd>*)crowd names:(const std::vector<std::pair<std::string, float>>*)names;
@end
