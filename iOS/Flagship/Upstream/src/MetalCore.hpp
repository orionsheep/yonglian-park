#pragma once
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "../metal/common.h"
#include <array>
#include <vector>
#include <algorithm>
#include <unordered_map>
#include <stdexcept>
#include <memory>
#include <string>
#include <iostream>
#include <fstream>
#include <thread>
#include <chrono>
#include <filesystem>
#include <simd/simd.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
namespace yl {
using std::string; using std::vector;
using F3=simd_float3;
using F2=simd_float2;
using Buffer=id<MTLBuffer>;
using Texture=id<MTLTexture>;
using Cmd=id<MTLCommandBuffer>;
using Comp=id<MTLComputeCommandEncoder>;
using Kernel=id<MTLComputePipelineState>;
using Accel=id<MTLAccelerationStructure>;
using Device=id<MTLDevice>;
inline double now(){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
inline NSString* ns(const string &s){return [NSString stringWithUTF8String:s.c_str()];}
inline string str(NSString* s){return s?string(s.UTF8String):string("[no message]");}
inline void require(bool q,string err){if(!q)throw std::runtime_error(err);}
inline void die(NSString *txt,NSError *err){throw std::runtime_error(str(txt)+": "+str(err.localizedDescription));}
inline NSData* contents(const string&path){
 NSData* d=[NSData dataWithContentsOfFile:ns(path)];
 if(!d)throw std::runtime_error("Cannot read "+path);
 return d;
}
inline id json(const string &path){
 NSError* err=nil;id v=[NSJSONSerialization JSONObjectWithData:contents(path) options:0 error:&err];
 if(!v)die(ns(path),err);
 return v;
}
inline void saveFile(string file,const void *data,size_t bytes){
 auto tmp=file+".writing";
 std::ofstream ofs(tmp,std::ios::binary);
 ofs.write((const char*)data,bytes);ofs.close();
 require(ofs.good(),"cannot store "+file);std::filesystem::rename(tmp,file);
}
inline string readText(string path){
 std::ifstream in(path);
 require(in.good(),"Cannot open "+path);
 return string((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());
}
inline void label(id obj,NSString*s){[(id<MTLResource>)obj setLabel:s];}
inline double waitGPU(Cmd cb){
 [cb commit];[cb waitUntilCompleted];
 if(cb.status==MTLCommandBufferStatusError)die(@"GPU command error",cb.error);
 return (cb.GPUEndTime-cb.GPUStartTime)*1e3;
}
inline void dispatch(Comp e,Kernel pipeline,int w,int h=1,int d=1,int x=8,int y=8,int z=1) {
 [e setComputePipelineState:pipeline];
 [e dispatchThreads:MTLSizeMake(w,h,d) threadsPerThreadgroup:MTLSizeMake(x,y,z)];
}
inline F3 xyz(NSArray *a,unsigned off=0){return F3{[a[off] floatValue],[a[off+1] floatValue],[a[off+2] floatValue]};}
inline F4 xyzw(NSArray*a,unsigned off=0){return F4{[a[off] floatValue],[a[off+1] floatValue],[a[off+2] floatValue],[a[off+3] floatValue]};}
inline F4 four(F3 p,float w=0){return F4{p.x,p.y,p.z,w};}
inline F3 vec(float x){return F3{x,x,x};}
inline Lens calibrated(NSDictionary *data){
  NSArray* dims=data[@"size"];
  float w=dims?[dims[0]floatValue]:960,h=dims?[dims[1]floatValue]:544;
  NSArray* R=data[@"R"];
  NSArray* K=data[@"K"];
  auto a=xyz(K[0]),b=xyz(K[1]);
  return {four(xyz(data[@"C"]),1),four(xyz(R[0])),four(xyz(R[1])),four(xyz(R[2])),{a.x/w,b.y/h,a.z/w,b.z/h}};
}
inline Lens aim(F3 eye,F3 point,float fovy=57.f,float aspect=16.f/9.f){
 F3 forward=simd_normalize(point-eye);
 F3 right=simd_normalize(simd_cross(forward,F3{0,0,1}));
 F3 down=simd_cross(forward,right);
 float fy=.5f/tanf(fovy*.00872664625997f);
 return {four(eye,1),four(right),four(down),four(forward),{fy/aspect,fy,.5,.5}};
}
struct MetalCore{
 Device dev;
 id<MTLCommandQueue> queue;
 MetalCore(Device active=nil):dev(active?:MTLCreateSystemDefaultDevice()){
  require(dev!=nil,"This machine has no Metal device");
  queue=[dev newCommandQueue];
  require(queue!=nil,"No Metal queue");
  fprintf(stderr,"Metal device %s. RT %s, recommended working set %.2f GiB, maximum allocation %.2f GiB\n",dev.name.UTF8String,dev.supportsRaytracing?"yes":"no",dev.recommendedMaxWorkingSetSize/1073741824.,dev.maxBufferLength/1073741824.);
 }
 Cmd cmd(){return [queue commandBuffer];}
 Buffer alloc(size_t n,bool isPrivate=false){
  Buffer b=[dev newBufferWithLength:n options:isPrivate?MTLResourceStorageModePrivate:MTLResourceStorageModeShared];
  require(b!=nil,"cannot allocate "+std::to_string(n));return b;
 }
 Buffer copy(const void*p,size_t n){
  Buffer b=alloc(n);memcpy(b.contents,p,n);return b;
 }
 template<class T> Buffer copy(const vector<T>&v){return copy(v.data(),v.size()*sizeof(T));}
 Buffer mapped(const string&path){
  int fd=open(path.c_str(),O_RDONLY);
  if(fd<0)throw std::runtime_error(path+": cannot open");
  struct stat st;
  if(fstat(fd,&st)){::close(fd);throw std::runtime_error(path+": cannot stat");}
  size_t n=st.st_size;
  size_t page=sysconf(_SC_PAGESIZE);
  size_t align=(n+page-1)/page*page;
  void*p=mmap(nullptr,align,PROT_READ|PROT_WRITE,MAP_PRIVATE,fd,0);
  ::close(fd);
  require(p!=MAP_FAILED,path+": memory map failed");
  Buffer b=[dev newBufferWithBytesNoCopy:p length:align options:MTLResourceStorageModeShared deallocator:^(void* mem,NSUInteger len){munmap(mem,len);}];
  if(!b){munmap(p,align);throw std::runtime_error("Metal cannot map "+path);}
  b.label=ns(path).lastPathComponent;
  return b;
 }
 id<MTLLibrary> compile(const string&root,const vector<string>&files,NSString*flags=@""){
  NSError* error=nil;
  NSMutableString *full=[NSMutableString stringWithString:flags];
  for(const auto&f:files){
   [full appendFormat:@"\n#line 1 \"%@\"\n",ns(f)];
   [full appendString:ns(readText(root+"/"+f))];
  }
  MTLCompileOptions *options=[MTLCompileOptions new];options.languageVersion=MTLLanguageVersion3_1;
  if(@available(macOS 15.0,*))options.mathMode=MTLMathModeFast;
  auto lib=[dev newLibraryWithSource:full options:options error:&error];
  if(!lib)die(@"Shader library",error);
  if(error)fprintf(stderr,"MSL %s\n",error.localizedDescription.UTF8String);
  return lib;
 }
 Kernel kernel(id<MTLLibrary> lib,NSString* name){
  NSError* err=nil;
  auto fun=[lib newFunctionWithName:name];require(fun!=nil,"No MSL function "+str(name));
  auto ps=[dev newComputePipelineStateWithFunction:fun error:&err];
  if(!ps)die(name,err);
  return ps;
 }
};
}

