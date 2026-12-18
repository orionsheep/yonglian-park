#pragma once
#include "SceneGPU.hpp"
namespace yl {
struct TracePSO {
 Kernel ps;
 id<MTLIntersectionFunctionTable> functions;
 void init(SceneGPU&s,id<MTLLibrary>lib,NSString* fn){
  MTLLinkedFunctions *linked=[MTLLinkedFunctions new];
  id<MTLFunction> callback=[lib newFunctionWithName:@"alphaGeometry"];
  require(callback!=nil,"no alpha test function");
  linked.functions=@[callback];
  MTLComputePipelineDescriptor *pd=[MTLComputePipelineDescriptor new];
  pd.linkedFunctions=linked;
  pd.computeFunction=[lib newFunctionWithName:fn];
  pd.label=fn;
  pd.maxTotalThreadsPerThreadgroup=256;
  NSError* err=nil;
  ps=[s.gpu.dev newComputePipelineStateWithDescriptor:pd options:MTLPipelineOptionNone reflection:nil error:&err];
  if(!ps)die(fn,err);
  MTLIntersectionFunctionTableDescriptor* desc=[MTLIntersectionFunctionTableDescriptor new];
  desc.functionCount=1;
  functions=[ps newIntersectionFunctionTableWithDescriptor:desc];
  auto handle=[ps functionHandleWithFunction:callback];
  require(handle&&functions,"No intersection table support");
  [functions setFunction:handle atIndex:0];
  [functions setBuffer:s.vertices offset:0 atIndex:0];
  [functions setBuffer:s.indices offset:0 atIndex:1];
  [functions setBuffer:s.itemBuffer offset:0 atIndex:2];
  [functions setBuffer:s.materialBuffer offset:0 atIndex:3];
  [functions setBuffer:s.coverage offset:0 atIndex:4];
 }
 void bind(Comp e,SceneGPU&s){
  s.bind(e);
  [e setComputePipelineState:ps];
  [e setBuffer:s.materialBuffer offset:0 atIndex:4];
  [e setIntersectionFunctionTable:functions atBufferIndex:5];
  [e useResource:s.coverage usage:MTLResourceUsageRead];
 }
};
}
