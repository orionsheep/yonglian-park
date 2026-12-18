#pragma once
#include "Texture.hpp"
#include "GridLayout.hpp"
namespace yl {
// Game bindings: 0..2 sRGB / AO, 3..5 tangent XY / spread / height,
// 6..7 directional sky, 8 ground, 9 atmosphere, 10 calibration.
struct Atlas{
 Texture tex[16]={},dayView=nil,weather=nil;
 static constexpr int Base=0,Details=3,InnerGI=6,OuterGI=7,SoilGI=8,Dome=9,View=10;
 void scans(MetalCore&g,const string&root){
  @autoreleasepool{
   auto src=g.mapped(root+"/surface.astc");
   auto path=root+"/layers.json";NSDictionary* layers=json(path);
   std::array<int,3> count{};
   for(NSDictionary*q in layers.allValues){
    auto n=[q[@"n"]unsignedIntegerValue];NSUInteger i=n==1024?0:n==2048?1:2;
    require(n==(1024ul<<i),"invalid scan resolution");
    count[i]++;
   }
   for(int k=0;k<6;k++){
    int i=k%3;
    auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:k<3?MTLPixelFormatASTC_4x4_sRGB:MTLPixelFormatASTC_4x4_LDR width:1024<<i height:1024<<i mipmapped:YES];
    d.arrayLength=count[i];d.textureType=MTLTextureType2DArray;
    d.usage=MTLTextureUsageShaderRead;d.storageMode=MTLStorageModeShared;
    auto t=[g.dev newTextureWithDescriptor:d];require(t!=nil,"No ASTC texture support");
    t.label=[NSString stringWithFormat:@"Optics %d",k];tex[k]=t;
   }
   size_t expected=0;
   for(NSDictionary*q in layers.allValues){
    NSUInteger n=[q[@"n"]unsignedIntegerValue],slot=[q[@"slot"]unsignedIntegerValue];
    int i=n==1024?0:n==2048?1:2;
    for(int j=0;j<2;j++){
     size_t ptr=[q[j?@"normal":@"offset"]unsignedIntegerValue];
     auto t=tex[3*j+i];require(slot<t.arrayLength,"invalid ASTC slot");
     for(NSUInteger m=0;m<t.mipmapLevelCount;m++){
      NSUInteger dim=n>>m,row=((dim+3)/4)*16,bytes=((dim+3)/4)*row;
      require(ptr+bytes<=src.length,"truncated ASTC data");
      [t replaceRegion:MTLRegionMake2D(0,0,dim,dim) mipmapLevel:m slice:slot withBytes:static_cast<const unsigned char*>(src.contents)+ptr bytesPerRow:row bytesPerImage:bytes];
      ptr+=bytes;expected+=bytes;
     }
    }
   }
   require(expected==std::filesystem::file_size(root+"/surface.astc"),"ASTC size mismatch");
   fprintf(stderr,"Loaded %d, %d, %d scan pairs at 1k/2k/4k, %.1f MiB ASTC\n",count[0],count[1],count[2],expected/1048576.);
  }
 }
 void noise(MetalCore&g){
  const int n=128;
  vector<U> a(n*n*n);
  U s=19u;
  for(auto&v:a){
   s=s*747796405u+2891336453u;
   U b=((s>>((s>>28u)+4u))^s)*277803737u;
   v=(b>>22u)^b;
  }
  auto t=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:n height:n mipmapped:NO];
  t.textureType=MTLTextureType3D;t.depth=n;
  t.storageMode=MTLStorageModeShared;t.usage=MTLTextureUsageShaderRead;
  tex[11]=[g.dev newTextureWithDescriptor:t];tex[11].label=@"Strata";
  [tex[11] replaceRegion:MTLRegionMake3D(0,0,0,n,n,n) mipmapLevel:0 slice:0 withBytes:a.data() bytesPerRow:4*n bytesPerImage:4*n*n];
 }
 void init(MetalCore&g,const string&root){
  double t=now();scans(g,root);noise(g);
  auto light=[&](string n,Grid cfg,int faces){
   @autoreleasepool{
    auto v=cfg.size;
    return fromRaw(g,root+"/"+n+".rgba16",MTLPixelFormatRGBA16Float,8,v.x,v.y,v.z*faces,faces>1?MTLTextureType3D:MTLTextureType2D);
   }
  };
  tex[InnerGI]=light("inner",Inner,6);tex[OuterGI]=light("outer",Outer,6);tex[SoilGI]=light("soil",Soil,1);
  tex[Dome]=dayTexture(g,root);tex[View]=agxTexture(g,root);
  #if defined(YL_WINTER)
  auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:2048 height:2048 mipmapped:YES];
  d.usage=MTLTextureUsageShaderRead;d.storageMode=MTLStorageModeShared;
  weather=[g.dev newTextureWithDescriptor:d];require(weather!=nil,"Missing atmosphere memory");
  NSData *a=contents(root+"/weather.rgba8");
  size_t offset=0;
  for(int m=0;m<12;m++){
   size_t n=2048u>>m;require(offset+4*n*n<=a.length,"Truncated weather mip");
   [weather replaceRegion:MTLRegionMake2D(0,0,n,n) mipmapLevel:m withBytes:(const char*)a.bytes+offset bytesPerRow:n*4];
   offset+=n*n*4;
  }
  require(a.length==offset,"Invalid column layout");
  dayView=fromRaw(g,root+"/dayfilm.rgba16",MTLPixelFormatRGBA16Float,8,96,96,96,MTLTextureType3D);
  #else
  dayView=tex[View];weather=tex[Dome];
  #endif
  fprintf(stderr,"Loaded all scans, GI, atmosphere and AgX %.3f s\n",now()-t);
 }
 void bind(Comp e,int a=0,int b=11){
  [e setTextures:tex+a withRange:NSMakeRange(a,b-a+1)];
  [e setTexture:weather atIndex:17];
 }
};
}

