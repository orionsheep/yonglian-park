#import "../iOS/YonglianNav/App/PlanImport.h"
int main(){@autoreleasepool{
 NSString *txt=[[NSString alloc] initWithData:NSFileHandle.fileHandleWithStandardInput.readDataToEndOfFile encoding:NSUTF8StringEncoding];
 NSArray *names=@[@"北门",@"稻田餐厅",@"农家小院",@"牛岛",@"摩天轮",@"旋转木马",@"海盗船",@"飓风飞椅",@"孔雀园",@"白鹿园",@"西门"];
 NSString *route=@"实景精华线";
 NSDictionary *plan=YLPlan(txt,route,names);
 if(!plan || [plan[@"stay"][4] intValue]!=25 || YLPlan(txt,route,@[]) || YLPlan(txt,@"其他",names)
    || YLPlan([txt stringByReplacingOccurrencesOfString:@",25," withString:@",181,"],route,names))return 1;
 puts(YLStop(plan,4).UTF8String);
}}
