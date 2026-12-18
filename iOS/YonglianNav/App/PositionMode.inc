// Included in MainViewController. Preference applies to ordinary navigation only.
- (BOOL)waitingForGPS {
 return !_demo && _positionMode==PositionMode::GPS && !_gpsInPark;
}
- (NSString*)gpsHint {
 auto auth=_loc.authorizationStatus;
 return auth==kCLAuthorizationStatusDenied || auth==kCLAuthorizationStatusRestricted
   ? @"请在系统设置中允许使用定位" : @"请在园路附近等待精确定位";
}
- (void)invalidateGPS:(NSString*)reason {
 _gpsInPark=NO; _nav.gpsLive=false;
 _hasMe=NO; _link.meOn=false;
 [_voice stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
 if (reason) [self toast:reason];
}
- (void)syncLocation {
 if(!_loc)return;
 if(_demo||_positionMode==PositionMode::Sim){
  [_loc stopUpdatingLocation]; [_loc stopUpdatingHeading]; return;
 }
 switch(_loc.authorizationStatus){
  case kCLAuthorizationStatusNotDetermined: [_loc requestWhenInUseAuthorization]; break;
  case kCLAuthorizationStatusAuthorizedAlways:
  case kCLAuthorizationStatusAuthorizedWhenInUse:
   [_loc startUpdatingLocation];
   if(CLLocationManager.headingAvailable)[_loc startUpdatingHeading];
   break;
  default:
   if(_gpsInPark)[self invalidateGPS:[self gpsHint]];
   break;
 }
}
- (UIButton*)modeButton {
 UIButton *button=pillButton(@"定位模式",@"chevron.down",st::olive(.13),st::olive(),12);
 UIButtonConfiguration *style=button.configuration;
 style.imagePlacement=NSDirectionalRectEdgeTrailing;
 style.contentInsets=NSDirectionalEdgeInsetsMake(5,9,5,9);
 button.configuration=style;
 button.showsMenuAsPrimaryAction=YES;
 [button.heightAnchor constraintEqualToConstant:42].active=YES;
 [button setContentCompressionResistancePriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
 return button;
}
- (void)refreshMode {
 NSArray *titles=@[@"自动识别",@"真实定位",@"模拟体验"];
 NSArray *details=@[@"有可靠园内定位时优先使用 GPS",@"无园内定位时等待，绝不模拟",@"沿路线自动步行，忽略 GPS"];
 NSArray *icons=@[@"location.circle",@"location.fill",@"figure.walk"];
 __weak MainViewController *weak=self;
 NSMutableArray *choices=[NSMutableArray array];
 for(NSInteger i=0;i<3;i++){
  UIAction *a=[UIAction actionWithTitle:titles[i] image:[UIImage systemImageNamed:icons[i]] identifier:nil handler:^(UIAction *action){
   [weak chooseMode:PositionMode(i) gate:nil];
  }];
  a.subtitle=details[i];
  a.state=_positionMode==PositionMode(i)?UIMenuElementStateOn:UIMenuElementStateOff;
  [choices addObject:a];
 }
 if(!_nav.navigating){
  NSMutableArray *gates=[NSMutableArray array];
  for(NSString *name in @[@"北门",@"东门",@"南门",@"西门"]){
   if(_places.find(name)<0)continue;
   [gates addObject:[UIAction actionWithTitle:name image:nil identifier:nil handler:^(UIAction *action){
    [weak chooseMode:PositionMode::Sim gate:name];
   }]];
  }
  [choices addObject:[UIMenu menuWithTitle:@"选择模拟起点" children:gates]];
 }
 NSString *label=_demo?@"游览模拟":titles[NSInteger(_positionMode)];
 for(UIButton *button in @[_homeMode,_navMode]){
  UIButtonConfiguration *style=button.configuration;
  style.attributedTitle=[[NSAttributedString alloc] initWithString:label attributes:@{NSFontAttributeName:[UIFont systemFontOfSize:12 weight:UIFontWeightSemibold]}];
  style.baseForegroundColor=(_demo||_positionMode==PositionMode::Sim)?st::ochreDeep():st::hex(0x48642a);
  button.configuration=style;
  button.accessibilityLabel=[@"定位模式，" stringByAppendingString:label];
  button.enabled=!_demo;
  button.menu=[UIMenu menuWithTitle:@"定位模式" children:choices];
 }
}
- (void)chooseMode:(PositionMode)mode gate:(NSString*)gate {
 if(_demo || (gate && _nav.navigating) || (!gate&&mode==_positionMode))return;
 [self stopMotion];
 _positionMode=mode;
 [NSUserDefaults.standardUserDefaults setInteger:NSInteger(mode) forKey:PositionKey];
 if(mode==PositionMode::Sim){
  if(_nav.navigating || _gpsInPark)_simMe=_link.me;
  if(gate){
   int i=_places.find(gate);
   if(i>=0){auto w=_places.spots[i].world;_simMe=simd_make_float2(w.x,w.y);}
  }
  [self invalidateGPS:nil];
  _link.me=_simMe; _link.meOn=true; _link.meAccuracy=3/gn::MeterPerUnit; _hasMe=YES;
  if(_nav.navigating){_nav.simulated=true;_nav.lastTick=0;}
  [self toast:gate?[gate stringByAppendingString:@" · 模拟起点"]:@"已切换模拟体验"];
 }else if(mode==PositionMode::GPS && !_gpsInPark){
  if(_nav.navigating)_simMe=_link.me;
  _nav.simulated=false;
  [self invalidateGPS:[self gpsHint]];
 }else if(mode==PositionMode::Auto && !_gpsInPark){
  if(_nav.navigating){_nav.simulated=true;_nav.lastTick=0;_simMe=_link.me;}
  _link.me=_simMe; _link.meOn=true; _link.meAccuracy=3/gn::MeterPerUnit; _hasMe=YES;
  [self toast:@"自动识别 · 暂用模拟步行"];
 }else [self toast:@"正在使用园内 GPS"];
 [self syncLocation]; [self refreshMode];
 [_table reloadData];
 if(_nav.navigating)[self updateNavUI];
}
