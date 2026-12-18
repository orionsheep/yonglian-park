using CutTable=intersection_function_table<triangle_data,instancing>;
inline bool accepts(float2 q,uint id,device const uint* cover){
 if(!id)return true;
 if(id==127u)return any(fract(q*14.97f)<.061f);
 uint2 p=uint2(fract(q)*1024.f)&1023u;
 uint slot=(id-1)*1048576u+p.y*1024u+p.x;
 return (cover[slot>>5u]&(1u<<(slot&31u)))!=0;
}
[[intersection(triangle,triangle_data,instancing)]]
bool alphaGeometry(uint instance [[instance_id]],uint primitive [[primitive_id]],float2 bc [[barycentric_coord]],
 device const Vert *v [[buffer(0)]],device const Face *f [[buffer(1)]],device const Item *it [[buffer(2)]],
 device const Material *ml [[buffer(3)]],device const uint *cover [[buffer(4)]]){
 uint3 ix=faceIndices(it[instance],f,primitive);
 uint id=ml[v[ix.x].mat].tag.w;
 if(!id)return true;
 return accepts(UVof(v[ix.x])*(1-bc.x-bc.y)+UVof(v[ix.y])*bc.x+UVof(v[ix.z])*bc.y,id,cover);
}
inline IResult nearestSurface(World scene,CutTable table,float3 p,float3 d,float dmin,float dmax,uint mask){
 ray r;r.origin=p;r.direction=d;r.min_distance=dmin;r.max_distance=dmax;
 intersector<triangle_data,instancing> isect;
 isect.assume_geometry_type(geometry_type::triangle);
 return isect.intersect(r,scene,mask,table);
}
inline bool obscured(World scene,CutTable table,float3 p,float3 d,float dmin,float dmax,uint mask){
 ray r;r.origin=p;r.direction=d;r.min_distance=dmin;r.max_distance=dmax;
 intersector<triangle_data,instancing> isect;
 isect.assume_geometry_type(geometry_type::triangle);
 isect.accept_any_intersection(true);
 return isect.intersect(r,scene,mask,table).type!=intersection_type::none;
}
#define TRACE_PARAMS GEOM_PARAMS,device const Material* ml [[buffer(4)]],CutTable table [[buffer(5)]]

