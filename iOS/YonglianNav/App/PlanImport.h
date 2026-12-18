#pragma once
#import <Foundation/Foundation.h>

// Accept either the last line or the complete UTF-8 itinerary.
static NSDictionary *YLPlan(NSString *text, NSString *route, NSArray *names) {
 if (!text.length || text.length>16384) return nil;
 NSString *line=[[[text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] componentsSeparatedByString:@"\n"] lastObject];
 if (![line hasPrefix:@"YL1 "]) return nil;
 id plan=[NSJSONSerialization JSONObjectWithData:[[line substringFromIndex:4] dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
 if (![plan isKindOfClass:NSDictionary.class] || ![route isEqual:plan[@"route"]] || ![names isEqual:plan[@"names"]]) return nil;
 NSArray *stay=plan[@"stay"], *eta=plan[@"eta"];
 if (![stay isKindOfClass:NSArray.class] || ![eta isKindOfClass:NSArray.class] ||
     stay.count!=names.count || eta.count!=names.count || !names.count) return nil;
 NSInteger earliest=0;
 for (NSUInteger i=0;i<names.count;i++) {
  for(id x in @[stay[i],eta[i]]) {
   if (![x isKindOfClass:NSNumber.class] || CFGetTypeID((__bridge CFTypeRef)x)==CFBooleanGetTypeID() ||
       [x doubleValue]!=[x integerValue] || [x integerValue]<0) return nil;
  }
  if ([stay[i] integerValue]>180 || [eta[i] integerValue]<earliest || [eta[i] integerValue]>10080) return nil;
  earliest=[eta[i] integerValue]+[stay[i] integerValue];
 }
 return plan;
}

static NSString *YLStop(NSDictionary *plan, NSUInteger index) {
 NSInteger t=[plan[@"eta"][index] integerValue];
 NSString *day=t>=1440?[NSString stringWithFormat:@"+%ld天 ",(long)(t/1440)]:@"";
 return [NSString stringWithFormat:@"计划 %@%02ld:%02ld 到达 · 停留 %@ 分钟",day,(long)(t/60%24),(long)(t%60),plan[@"stay"][index]];
}
