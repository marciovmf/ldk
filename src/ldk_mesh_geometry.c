#include <ldk_mesh_geometry.h>
#include <math.h>
static Vec3 v(float x,float y,float z){return (Vec3){.x=x,.y=y,.z=z};}
static Vec3 add(Vec3 a,Vec3 b){return v(a.x+b.x,a.y+b.y,a.z+b.z);}
static Vec3 sub(Vec3 a,Vec3 b){return v(a.x-b.x,a.y-b.y,a.z-b.z);}
static Vec3 mul(Vec3 a,float s){return v(a.x*s,a.y*s,a.z*s);}
static float dot(Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static Vec3 cross(Vec3 a,Vec3 b){return v(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x);}
static Vec3 unit(Vec3 a,Vec3 fallback){float n=dot(a,a);return n>1e-14f&&isfinite(n)?mul(a,1.f/sqrtf(n)):fallback;}
static Vec3 perpendicular(Vec3 t){Vec3 a=fabsf(t.x)<.8f?v(1,0,0):v(0,1,0);return unit(sub(a,mul(t,dot(a,t))),v(0,0,1));}
#define TUBE_ROUND_STEPS 4u
static bool cap_valid(LDKMeshTubeCap cap,float depth){
  return cap>=LDK_MESH_TUBE_CAP_FLAT&&cap<=LDK_MESH_TUBE_CAP_OPEN&&
      isfinite(depth)&&depth>=0;
}
static u32 cap_rings(LDKMeshTubeCap cap){
  return cap==LDK_MESH_TUBE_CAP_OPEN?0u:cap==LDK_MESH_TUBE_CAP_ROUNDED?TUBE_ROUND_STEPS:1u;
}
static u32 cap_vertices(LDKMeshTubeCap cap,u32 sides){
  u32 rings=cap_rings(cap);return rings?rings*(sides+1)+1:0;
}
bool ldk_mesh_tube_counts_ex(u32 p,u32 s,LDKMeshTubeCaps caps,u32 *nv,u32 *ni){
  if(p<2||p>257||s<3||s>64||!nv||!ni||
      !cap_valid(caps.start,caps.start_depth)||!cap_valid(caps.end,caps.end_depth))return false;
  *nv=p*(s+1);*ni=(p-1)*s*6;
  LDKMeshTubeCap types[2]={caps.start,caps.end};
  for(u32 e=0;e<2;e++){
    u32 rings=cap_rings(types[e]);
    *nv+=cap_vertices(types[e],s);
    if(rings)*ni+=(rings-1)*s*6+s*3;
  }
  return true;
}
static void triangle(u32 *idx,u32 *k,u32 a,u32 b,u32 c,bool reverse){
  idx[(*k)++]=a;idx[(*k)++]=reverse?c:b;idx[(*k)++]=reverse?b:c;
}
bool ldk_mesh_tube_indices_ex(u32 p,u32 s,LDKMeshTubeCaps caps,u32 *idx,u32 capacity){
  u32 nv,ni,k=0;if(!idx||!ldk_mesh_tube_counts_ex(p,s,caps,&nv,&ni)||capacity<ni)return false;
  for(u32 i=0;i+1<p;i++)for(u32 j=0;j<s;j++){
    u32 a=i*(s+1)+j,b=a+1,c=a+s+1,d=c+1;
    triangle(idx,&k,a,b,c,false);triangle(idx,&k,b,d,c,false);
  }
  u32 base=p*(s+1);
  LDKMeshTubeCap types[2]={caps.start,caps.end};
  for(u32 e=0;e<2;e++){
    u32 rings=cap_rings(types[e]);
    if(!rings)continue;
    for(u32 i=0;i+1<rings;i++)for(u32 j=0;j<s;j++){
      u32 a=base+i*(s+1)+j,b=a+1,c=a+s+1,d=c+1;
      triangle(idx,&k,a,b,c,e==0);triangle(idx,&k,b,d,c,e==0);
    }
    u32 last=base+(rings-1)*(s+1),tip=last+s+1;
    for(u32 j=0;j<s;j++)triangle(idx,&k,tip,last+j,last+j+1,e==0);
    base+=cap_vertices(types[e],s);
  }
  return true;
}
static LDKMeshTubeCaps legacy_caps(bool caps){
  LDKMeshTubeCap cap=caps?LDK_MESH_TUBE_CAP_FLAT:LDK_MESH_TUBE_CAP_OPEN;
  return (LDKMeshTubeCaps){.start=cap,.end=cap};
}
bool ldk_mesh_tube_counts(u32 p,u32 s,bool caps,u32 *nv,u32 *ni){
  return ldk_mesh_tube_counts_ex(p,s,legacy_caps(caps),nv,ni);
}
bool ldk_mesh_tube_indices(u32 p,u32 s,bool caps,u32 *idx,u32 capacity){
  return ldk_mesh_tube_indices_ex(p,s,legacy_caps(caps),idx,capacity);
}
static void vertex(LDKMeshVertex *out,Vec3 pos,Vec3 n,Vec3 tangent,float u,float w,u32 color){
  *out=(LDKMeshVertex){0};out->position=pos;out->normal=n;out->uv=(Vec2){.x=u,.y=w};out->color=color;
  out->tangent=(Vec4){.x=tangent.x,.y=tangent.y,.z=tangent.z,.w=1};
}
static void cap_build(LDKMeshVertex *out,u32 base,u32 sides,LDKMeshTubeCap cap,
    float scale,Vec3 center,Vec3 t,Vec3 n,Vec3 b,float radius,bool end,u32 color){
  u32 rings=cap_rings(cap);if(!rings)return;
  Vec3 axis=mul(t,end?1.f:-1.f);
  float depth=cap==LDK_MESH_TUBE_CAP_FLAT?0:radius*(scale>0?scale:1.f);
  for(u32 i=0;i<rings;i++){
    float angle=1.57079632679f*(float)i/rings;
    float rr=cosf(angle),hh=sinf(angle);
    for(u32 j=0;j<=sides;j++){
      float a=6.28318530718f*(float)(j%sides)/sides,co=cosf(a),si=sinf(a);
      Vec3 radial=add(mul(n,co),mul(b,si)),circ=add(mul(n,-si),mul(b,co));
      Vec3 pos=add(add(center,mul(axis,depth*hh)),mul(radial,radius*rr));
      Vec3 normal=axis,tangent=n;
      if(cap==LDK_MESH_TUBE_CAP_ROUNDED){
        normal=unit(add(mul(radial,rr*(depth/radius)),mul(axis,hh)),axis);
        tangent=circ;
      } else if(cap==LDK_MESH_TUBE_CAP_POINTED){
        normal=unit(add(mul(radial,depth/radius),axis),axis);
        tangent=circ;
      }
      vertex(out+base+i*(sides+1)+j,pos,normal,tangent,.5f+.5f*rr*co,.5f+.5f*rr*si,color);
    }
  }
  vertex(out+base+rings*(sides+1),add(center,mul(axis,depth)),axis,n,.5f,.5f,color);
}
bool ldk_mesh_tube_vertices_ex(const Vec3 *path,const float *r,u32 p,u32 s,LDKMeshTubeCaps caps,u32 color,LDKMeshVertex *out,u32 capacity){
  u32 nv,ni;if(!path||!r||!out||!ldk_mesh_tube_counts_ex(p,s,caps,&nv,&ni)||capacity<nv)return false;
  for(u32 i=0;i<p;i++)if(!isfinite(path[i].x)||!isfinite(path[i].y)||!isfinite(path[i].z)||!isfinite(r[i])||r[i]<=0)return false;
  Vec3 t=v(0,1,0),n=v(1,0,0);float distance=0;
  for(u32 i=0;i<p;i++){
    u32 lo=i?i-1:i,hi=i+1<p?i+1:i;
    Vec3 next=unit(sub(path[hi],path[lo]),t);
    if(i==0)n=perpendicular(next);
    else { /* Minimal rotation transport, including nearly antiparallel tangents. */
      Vec3 axis=cross(t,next);float c=dot(t,next);
      if(c>-.9999f)n=add(add(n,cross(axis,n)),mul(cross(axis,cross(axis,n)),1.f/(1.f+c)));
      n=unit(sub(n,mul(next,dot(n,next))),perpendicular(next));
      distance+=sqrtf(dot(sub(path[i],path[i-1]),sub(path[i],path[i-1])));
    }
    t=next;Vec3 b=cross(t,n);float len=sqrtf(dot(sub(path[hi],path[lo]),sub(path[hi],path[lo])));
    float slope=len>1e-7f?(r[hi]-r[lo])/len:0;
    for(u32 j=0;j<=s;j++){
      float a=6.28318530718f*(float)(j%s)/(float)s,co=cosf(a),si=sinf(a);
      Vec3 radial=add(mul(n,co),mul(b,si)),circ=add(mul(n,-si),mul(b,co));
      Vec3 pos=add(path[i],mul(radial,r[i]));
      bool rounded=(i==0&&caps.start==LDK_MESH_TUBE_CAP_ROUNDED)||(i==p-1&&caps.end==LDK_MESH_TUBE_CAP_ROUNDED);
      vertex(out+i*(s+1)+j,pos,rounded?radial:unit(sub(radial,mul(t,slope)),radial),circ,(float)j/s,distance,color);
    }
    if(i==0)cap_build(out,p*(s+1),s,caps.start,caps.start_depth,path[i],t,n,b,r[i],false,color);
    if(i==p-1)cap_build(out,p*(s+1)+cap_vertices(caps.start,s),s,caps.end,caps.end_depth,path[i],t,n,b,r[i],true,color);
  }return true;
}
bool ldk_mesh_tube_vertices(const Vec3 *path,const float *r,u32 p,u32 s,bool caps,u32 color,LDKMeshVertex *out,u32 capacity){
  return ldk_mesh_tube_vertices_ex(path,r,p,s,legacy_caps(caps),color,out,capacity);
}
