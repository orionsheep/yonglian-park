#import <UIKit/UIKit.h>
#import "FlagshipViewController.h"

@interface FlagshipAppDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic, strong) UIWindow* window;
@end
@implementation FlagshipAppDelegate
- (BOOL)application:(UIApplication*)app didFinishLaunchingWithOptions:(NSDictionary*)options {
 self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
 self.window.rootViewController = [FlagshipViewController new];
 [self.window makeKeyAndVisible];
 return YES;
}
@end

int main(int argc, char* argv[]) {
 @autoreleasepool { return UIApplicationMain(argc, argv, nil, NSStringFromClass(FlagshipAppDelegate.class)); }
}
