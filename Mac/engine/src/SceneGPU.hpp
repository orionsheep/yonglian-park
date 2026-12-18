#pragma once
#include "MetalCore.hpp"
namespace yl {
struct Part {
 U baseV,baseF,nv,nf,start,count,layer,category;
 F3 lo,hi;
 string label,key;
};
inline U u(NSDictionary*d,NSString*k){return [d[k] unsignedIntValue];}
struct SceneGPU {
 MetalCore& gpu;
 Buffer vertices,indices,itemBuffer;
 vector<Part> mesh;
 vector<Item> items;
 vector<string> materials;
 vector<bool> usesMasks;
 Buffer coverage,materialBuffer;
 NSUInteger verticesCount=0,facesCount=0,expanded=0;
 NSMutableArray<id<MTLAccelerationStructure>>* bases;
 Accel root=nil;
 string dataRoot;
 SceneGPU(MetalCore &g,string path):gpu(g),dataRoot(path){
  @autoreleasepool{
   auto t=now();
   vertices=gpu.mapped(path+"/points.yv");
   indices=gpu.mapped(path+"/indices.yi");
   materialBuffer=gpu.mapped(path+"/optics.ym");
   coverage=gpu.mapped(path+"/cutout.bin");
   NSDictionary *d=json(path+"/models.json");
   require(u(d,@"version")==2,"Bad geometry header");
   verticesCount=u(d,@"vertices");facesCount=u(d,@"faces");expanded=u(d,@"total");
   require(verticesCount*sizeof(Vert)<=vertices.length&&facesCount*sizeof(Face)<=indices.length,"truncated geometry buffers");
   for(NSString* name in d[@"materials"])materials.push_back(str(name));
   for(NSDictionary *a in d[@"models"]){
    mesh.push_back({u(a,@"baseV"),u(a,@"baseF"),u(a,@"nv"),u(a,@"nf"),u(a,@"start"),u(a,@"instances"),u(a,@"mask"),u(a,@"group"),xyz(a[@"lo"]),xyz(a[@"hi"]),str(a[@"name"]),str(a[@"id"])});
   }
   usesMasks.resize(mesh.size());
   for(NSNumber *x in json(path+"/cutgroups.json"))usesMasks.at(x.unsignedIntValue)=true;
   for(NSDictionary *p in d[@"items"]){
    U shape=u(p,@"shape");
    const Part& m=mesh.at(shape);
    NSArray *xf=p[@"xf"];
    F4 r0=xyzw(xf,0),r1=xyzw(xf,4),r2=xyzw(xf,8);
    // Rows of the normal matrix are columns of inverse(object).
    // Matrices stored as rows first, simd_float3x3 takes columns.
    simd_float3x3 transpose={{r0.xyz,r1.xyz,r2.xyz}};
    simd_float3x3 nt=simd_transpose(simd_inverse(transpose));
    float height=simd_length(F3{r0.z,r1.z,r2.z})*(m.hi.z-m.lo.z);
    auto meta=U4{m.baseV,m.baseF,m.category,shape};
    items.push_back({r0,r1,r2,four(nt.columns[0],m.lo.z),four(nt.columns[1],m.hi.z),four(nt.columns[2],float(m.layer)),four(xyz(p[@"color"]),height),meta});
   }
   itemBuffer=gpu.copy(items);
   fprintf(stderr,"Loaded %zu mesh records, %zu instances, %lu triangles after instancing (%0.2fs)\n",mesh.size(),items.size(),(unsigned long)expanded,now()-t);
  }
 }
 MTLPrimitiveAccelerationStructureDescriptor *describe(const Part& p){
  auto tri=[MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
  tri.vertexBuffer=vertices;
  tri.vertexBufferOffset=p.baseV*sizeof(Vert);
  tri.vertexStride=sizeof(Vert);
  tri.indexBuffer=indices;tri.indexType=MTLIndexTypeUInt32;
  tri.indexBufferOffset=p.baseF*sizeof(Face);tri.triangleCount=p.nf;
  tri.opaque=!usesMasks.at(&p-mesh.data());
  auto descriptor=[MTLPrimitiveAccelerationStructureDescriptor descriptor];
  descriptor.geometryDescriptors=@[tri];
  return descriptor;
 }
 void writeTransform(MTLAccelerationStructureInstanceDescriptor &a,const Item&t)const{
  for(int j=0;j<4;j++){
   auto&c=a.transformationMatrix.columns[j];c.x=t.r0[j];c.y=t.r1[j];c.z=t.r2[j];
  }
  a.options=MTLAccelerationStructureInstanceOptionDisableTriangleCulling;
  a.intersectionFunctionTableOffset=0;a.accelerationStructureIndex=t.meta.w;
  a.mask=mesh[t.meta.w].layer;
  if(mesh[t.meta.w].category==0&&a.mask==Permanent)a.mask|=64u;
 }
 // Assemble only a few BLAS at a time. Acceleration structure compaction
 // does not touch vertices, primitive order, masks, or hit association.
 void build(){
  require(gpu.dev.supportsRaytracing,"Need Metal ray tracing");
  double t0=now(),sum=0;
  bases=[NSMutableArray arrayWithCapacity:mesh.size()];
  NSUInteger bytes=0,saved=0,maxScratch=0;
  vector<NSUInteger> sizes;
  @autoreleasepool{
   for(const auto&p:mesh){
    auto size=[gpu.dev accelerationStructureSizesWithDescriptor:describe(p)];
    bytes+=size.accelerationStructureSize;maxScratch=std::max(maxScratch,size.buildScratchBufferSize);
    sizes.push_back(size.accelerationStructureSize);
   }
  }
  auto scratch=gpu.alloc(maxScratch+16384,true);
  auto out=gpu.alloc(mesh.size()*8);
  const bool small=getenv("YL_KEEP_UNCOMPACTED")==nullptr;
  for(size_t i=0;i<mesh.size();){
   @autoreleasepool{
    const size_t start=i;
    Cmd cb=gpu.cmd();auto e=[cb accelerationStructureCommandEncoder];
    NSUInteger used=0;
    do{
     Accel b=[gpu.dev newAccelerationStructureWithSize:sizes[i]];
     require(b!=nil,"BLAS allocation");[bases addObject:b];
     [e buildAccelerationStructure:b descriptor:describe(mesh[i]) scratchBuffer:scratch scratchBufferOffset:0];
     if(small)[e writeCompactedAccelerationStructureSize:b toBuffer:out offset:i*8 sizeDataType:MTLDataTypeULong];
     used+=sizes[i];i++;
    }while(i<mesh.size()&&used+sizes[i]<(256ul<<20)&&i-start<144);
    [e endEncoding];sum+=waitGPU(cb);
    if(small){
     Cmd cc=gpu.cmd();auto compact=[cc accelerationStructureCommandEncoder];
     auto requested=(const uint64_t*)out.contents;
     for(size_t j=start;j<i;j++){
      size_t len=requested[j];
      require(len>0,"empty acceleration structure");
      if(len+4096>=sizes[j])continue;
      Accel b=[gpu.dev newAccelerationStructureWithSize:len];
      require(b!=nil,"Compact BLAS allocation");
      [compact copyAndCompactAccelerationStructure:bases[j] toAccelerationStructure:b];
      bases[j]=b;saved+=sizes[j]-len;
     }
     [compact endEncoding];sum+=waitGPU(cc);
    }
   }
  }
  scratch=nil;out=nil;
  fprintf(stderr,"BLAS %lu -> %lu MiB, scratch %lu MiB\n",(unsigned long)(bytes>>20),(unsigned long)((bytes-saved)>>20),(unsigned long)(maxScratch>>20));
  root=tlas(items);
  fprintf(stderr,"RT scene in %.3f s, %.3f ms GPU, %.2f GiB allocated\n",now()-t0,sum,gpu.dev.currentAllocatedSize/1073741824.);
 }
 Accel tlas(const vector<Item>&record){
  size_t count=record.size();
  Buffer ib=gpu.alloc(count*sizeof(MTLAccelerationStructureInstanceDescriptor));
  auto *ptr=(MTLAccelerationStructureInstanceDescriptor*)ib.contents;
  for(size_t i=0;i<count;i++)writeTransform(ptr[i],record[i]);
  auto desc=[MTLInstanceAccelerationStructureDescriptor descriptor];
  desc.instancedAccelerationStructures=bases;
  desc.instanceDescriptorBuffer=ib;
  desc.usage=MTLAccelerationStructureUsageRefit;
  desc.instanceCount=count;
  auto sz=[gpu.dev accelerationStructureSizesWithDescriptor:desc];
  Accel as=[gpu.dev newAccelerationStructureWithSize:sz.accelerationStructureSize];
  require(as!=nil,"top-level AS allocation");
  Buffer scratch=gpu.alloc(std::max<NSUInteger>(4096,sz.buildScratchBufferSize),true);
  Cmd cb=gpu.cmd();auto enc=[cb accelerationStructureCommandEncoder];
  [enc buildAccelerationStructure:as descriptor:desc scratchBuffer:scratch scratchBufferOffset:0];[enc endEncoding];
  waitGPU(cb);return as;
 }
 void bind(Comp e,U first=0){
  [e setAccelerationStructure:root atBufferIndex:first];
  [e setBuffer:vertices offset:0 atIndex:first+1];
  [e setBuffer:indices offset:0 atIndex:first+2];
  [e setBuffer:itemBuffer offset:0 atIndex:first+3];
  for(id<MTLAccelerationStructure> shape in bases)[e useResource:shape usage:MTLResourceUsageRead];
 }
};
}

