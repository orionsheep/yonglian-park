#pragma once
// This optional local recording path is used only with an explicit test plan.
// It never reads other windows, the desktop, microphone or the system pasteboard.
static NSString* tourCaption(int s){
 if(s<4)return @"永联农耕园     /     全园三维导览";
 if(s<7)return @"Tab    全园地图与分区筛选";
 if(s<10)return @"搜索目的地    /    摩天轮";
 if(s<15)return @"选点飞行    /    自动环绕";
 if(s<18)return @"K    景点信息卡";
 if(s<21)return @"I    分类导览";
 if(s<25)return @"U    客流分布与排行  ·  模拟数据";
 if(s<31)return @"N    北门出发  ·  模拟导航快进";
 if(s<40)return @"切换跟随视角    /    沿园路前进";
 if(s<44)return @"跟随路线    /    到达摩天轮附近";
 if(s<48)return @"G    前往摩天轮";
 if(s<53)return @"J    进入吊厢  ·  4 倍演示转速";
 if(s<57)return @"拖动环顾    /    WASD 探身";
 if(s<63)return @"俯瞰牛岛与湖面";
 if(s<65)return @"P    暂停转动，继续环顾";
 if(s<68)return @"J    离开吊厢";
 if(s<72)return @"4    白桥步行  ·  W 前进";
 if(s<76)return @"F    起飞  ·  E 升高";
 if(s<79)return @"O / T / Y    慢飞、巡航、快飞";
 if(s<81)return @"B    悬停  ·  实景校准";
 if(s<84)return @"同机位    /    电影日间";
 if(s<90)return @"R    自动漫游";
 if(s<93)return @"W    随时接管漫游";
 if(s<96)return @"9    牛岛上空  ·  H 恢复导览";
 if(s<99)return @"L    隐藏地标  ·  保留小地图";
 if(s<102)return @"G    回到轮前  ·  M 暂停机械";
 if(s<105)return @"M    恢复机械  ·  Z 推近镜头";
 if(s<108)return @"X    拉回镜头  ·  H 隐藏界面";
 if(s<111)return @"R    湖区漫游  ·  ⌘ S 可保存画面";
 return @"";
}
static void installTour(Runner& game,LakeView*view){
 const int fps=getenv("YL_PROOF")?8:24;game.movieFPS=fps;
 int out=open(getenv("YL_FILM_PIPE"),O_WRONLY);
 require(out>=0,"Cannot open capture pipe");
 dispatch_sync(dispatch_get_main_queue(),^{[view->_guide->timer invalidate];});
 game.replay=[view,fps](int i){
  if(getenv("YL_BRIDGE_PASS"))i+=68*fps;
  dispatch_sync(dispatch_get_main_queue(),^{
   auto g=view->_guide;auto n=g->nav;auto &in=view->input;
   auto key=[&](int k){[view down:k];};
   auto when=[&](int s){return i==s*fps;};
   if(getenv("YL_BRIDGE_PASS")&&when(68)){[view ready];[g setHiddenUI:YES];}
   double t=double(i)/fps;
   g->sampleTime=12345+t;
   if(i==0){[view ready];fprintf(stderr,"World spots %zu, categories %lu\n",g->data->spots.size(),(unsigned long)g->sheet->tabs.count);}
   if(when(4))key(kVK_Tab);
   if(when(6))[g setFilter:1];
   if(when(7)){[g setFilter:0];g->page->search.stringValue=@"摩";[g refilter];}
   if(when(8)){g->page->search.stringValue=@"摩天轮";[g refilter];}
   if(when(10)&&!g->rows.empty()){fprintf(stderr,"Search count %zu\n",g->rows.size());[g pick:g->rows.front()];}
   if(when(15))key(kVK_ANSI_K);
   if(when(18))key(kVK_ANSI_I);
   if(when(20)){g->sheet->tab=3;[g->sheet refresh];}
   if(when(21)){key(kVK_ANSI_U);g->sheet->tab=0;[g->sheet refresh];}
   if(when(25)){
    fprintf(stderr,"Crowd rows %zu\n",g->sheet->rows.size());
    key(kVK_ANSI_I);key(kVK_ANSI_U);key(kVK_ANSI_N);
    if(!n->cum.empty())n->speed=n->cum.back()/17.;
   }
   if(when(31)){key(kVK_ANSI_Backslash);key(kVK_ANSI_Backslash);}
   if(when(40))key(kVK_ANSI_Backslash);
   if(when(44)){
    fprintf(stderr,"Navigation arrival %d, gap %.1f\n",int(n->arrived),n->endGap);
    if(n->navigating)key(kVK_ANSI_N);
    key(kVK_ANSI_H);key(kVK_ANSI_G);
   }
   if(when(48)){key(kVK_ANSI_J);for(int j=0;j<6;j++)key(kVK_ANSI_Equal);}
   if(t>=48&&t<65){
    auto yaw=[](double u){return -31.*sin(u*.34)*sin(u*.1848);};
    auto tilt=[](double u){return 4.*sin(u*.42);};double a=t-48,b=a+1./fps;
    in.pointer((yaw(b)-yaw(a))/.119,-(tilt(b)-tilt(a))/.119);
    in.button(kVK_ANSI_W,t>=53.2&&t<56);
   }
   if(when(63)||when(65))key(kVK_ANSI_P);
   if(when(65)){key(kVK_ANSI_J);key(kVK_ANSI_0);}
   if(when(68)){key(kVK_ANSI_4);in.button(kVK_ANSI_W,true);}
   if(when(72)){in.button(kVK_ANSI_W,false);key(kVK_ANSI_F);in.button(kVK_ANSI_E,true);}
   if(when(76)){in.button(kVK_ANSI_E,false);key(kVK_ANSI_O);in.button(kVK_ANSI_W,true);}
   if(when(77))key(kVK_ANSI_T);
   if(when(78))key(kVK_ANSI_Y);
   if(when(79)){in.button(kVK_ANSI_W,false);key(kVK_ANSI_B);key(kVK_ANSI_Quote);}
   if(when(81))key(kVK_ANSI_Quote);
   if(when(84))key(kVK_ANSI_R);
   if(when(90))in.button(kVK_ANSI_W,true);
   if(when(92)){in.button(kVK_ANSI_W,false);key(kVK_ANSI_B);}
   if(when(93)){g->selKind=0;g->selected=-1;[g->mini->canvas setSelected:-1];key(kVK_ANSI_9);key(kVK_ANSI_H);}
   if(when(96))key(kVK_ANSI_L);
   if(when(99)){key(kVK_ANSI_G);key(kVK_ANSI_M);}
   if(when(102)){key(kVK_ANSI_M);key(kVK_ANSI_Z);}
   if(when(105)){key(kVK_ANSI_X);key(kVK_ANSI_L);key(kVK_ANSI_H);}
   if(when(108))key(kVK_ANSI_R);
   [g tick];
  });
 };
 game.movie=[view,out,fps](Capture&shot,int i){
  auto ptr=(uint8_t*)shot.readback.contents;auto w=shot.w,h=shot.h,pitch=shot.pitch;
  dispatch_sync(dispatch_get_main_queue(),^{
   GMController *g=view->_guide;
   [g tick]; [view layoutSubtreeIfNeeded]; [view displayIfNeeded]; [CATransaction flush];
   auto cs=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
   auto ctx=CGBitmapContextCreate(ptr,w,h,8,pitch,cs,uint32_t(kCGImageAlphaNoneSkipFirst)|uint32_t(kCGBitmapByteOrder32Little));
   CGColorSpaceRelease(cs);
   auto size=view.bounds.size;
   CGContextScaleCTM(ctx,w/size.width,h/size.height);
   [CATransaction begin];[CATransaction setDisableActions:YES];
   CGColorRef bg=CGColorRetain(view.layer.backgroundColor);
   view.layer.backgroundColor=nil;view->_canvas.hidden=YES;
   [view.layer renderInContext:ctx];
   view->_canvas.hidden=NO;view.layer.backgroundColor=bg;CGColorRelease(bg);[CATransaction commit];
   NSString* line=tourCaption(i/fps+(getenv("YL_BRIDGE_PASS")?68:0));
   if(line.length){
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithCGContext:ctx flipped:NO];
    NSDictionary* a=@{NSFontAttributeName:[NSFont systemFontOfSize:14 weight:NSFontWeightMedium],NSForegroundColorAttributeName:NSColor.whiteColor};
    NSSize txt=[line sizeWithAttributes:a];CGFloat x=size.width-txt.width-34,y=30;
    [[NSColor colorWithSRGBRed:.045 green:.105 blue:.095 alpha:.86]setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x-15,y-9,txt.width+30,txt.height+18) xRadius:7 yRadius:7]fill];
    [line drawAtPoint:NSMakePoint(x,y) withAttributes:a];
    [NSGraphicsContext restoreGraphicsState];
   }
   CGContextRelease(ctx);
  });
  require(pitch==w*4,"unaligned film size");
  size_t remain=size_t(pitch)*h;
  while(remain){ssize_t count=write(out,ptr,remain);if(count<0&&errno==EINTR)continue;require(count>0,"Movie pipe closed");ptr+=count;remain-=count;}
 };
}
