#include <ldk_mesh_geometry.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static Vec3 sub(Vec3 a,Vec3 b){return (Vec3){.x=a.x-b.x,.y=a.y-b.y,.z=a.z-b.z};}
static float dot(Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static Vec3 cross(Vec3 a,Vec3 b){return (Vec3){.x=a.y*b.z-a.z*b.y,.y=a.z*b.x-a.x*b.z,.z=a.x*b.y-a.y*b.x};}
static int test_caps(void){
  Vec3 path[3]={{.y=0},{.y=1},{.y=2}};
  float radii[3]={.2f,.15f,.1f};
  LDKMeshVertex verts[128];u32 idx[512],saved[512],nv,ni;
  for(u32 start=0;start<4;start++)for(u32 end=0;end<4;end++){
    LDKMeshTubeCaps caps={.start=(LDKMeshTubeCap)start,.end=(LDKMeshTubeCap)end,.start_depth=1.5f,.end_depth=.75f};
    CHECK(ldk_mesh_tube_counts_ex(3,8,caps,&nv,&ni));
    CHECK(nv<=128&&ni<=512);
    CHECK(!ldk_mesh_tube_indices_ex(3,8,caps,idx,ni-1));
    CHECK(!ldk_mesh_tube_vertices_ex(path,radii,3,8,caps,0,verts,nv-1));
    CHECK(ldk_mesh_tube_indices_ex(3,8,caps,idx,512));
    CHECK(ldk_mesh_tube_vertices_ex(path,radii,3,8,caps,0,verts,128));
    float low=0,high=2;
    for(u32 i=0;i<nv;i++){
      CHECK(isfinite(verts[i].position.y));
      CHECK(fabsf(dot(verts[i].normal,verts[i].normal)-1)<1e-5f);
      low=fminf(low,verts[i].position.y);high=fmaxf(high,verts[i].position.y);
    }
    CHECK(fabsf(low-((start==1||start==2)?-.3f:0))<1e-6f);
    CHECK(fabsf(high-((end==1||end==2)?2.075f:2.f))<1e-6f);
    for(u32 i=0;i<ni;i+=3){
      CHECK(idx[i]<nv&&idx[i+1]<nv&&idx[i+2]<nv);
      Vec3 a=verts[idx[i]].position,b=verts[idx[i+1]].position,c=verts[idx[i+2]].position;
      CHECK(dot(cross(sub(b,a),sub(c,a)),verts[idx[i]].normal)>0);
    }
    if(start==LDK_MESH_TUBE_CAP_ROUNDED){
      CHECK(dot(sub(verts[0].position,verts[27].position),sub(verts[0].position,verts[27].position))<1e-12f);
      CHECK(dot(verts[0].normal,verts[27].normal)>.99999f);
    }
    memcpy(saved,idx,ni*sizeof(*idx));
    caps.start_depth=.5f;caps.end_depth=2.f;
    u32 nv2,ni2;CHECK(ldk_mesh_tube_counts_ex(3,8,caps,&nv2,&ni2)&&nv2==nv&&ni2==ni);
    CHECK(ldk_mesh_tube_indices_ex(3,8,caps,idx,512));CHECK(!memcmp(idx,saved,ni*sizeof(*idx)));
    path[1].x=.3f;CHECK(ldk_mesh_tube_vertices_ex(path,radii,3,8,caps,0,verts,128));path[1].x=0;
  }
  LDKMeshTubeCaps invalid={.start=(LDKMeshTubeCap)4,.end=LDK_MESH_TUBE_CAP_FLAT};
  CHECK(!ldk_mesh_tube_counts_ex(3,8,invalid,&nv,&ni));
  invalid.start=LDK_MESH_TUBE_CAP_ROUNDED;invalid.start_depth=NAN;
  CHECK(!ldk_mesh_tube_counts_ex(3,8,invalid,&nv,&ni));
  LDKMeshTubeCaps default_depth={.start=LDK_MESH_TUBE_CAP_ROUNDED,.end=LDK_MESH_TUBE_CAP_OPEN};
  CHECK(ldk_mesh_tube_counts_ex(3,8,default_depth,&nv,&ni));
  CHECK(ldk_mesh_tube_vertices_ex(path,radii,3,8,default_depth,0,verts,128));
  CHECK(fabsf(verts[nv-1].position.y+.2f)<1e-6f);
  return 0;
}
int main(void){
  Vec3 p[3]={{.y=0},{.y=1},{.y=2}};float r[3]={.2f,.15f,.1f};
  LDKMeshVertex v[64];u32 idx[256],saved[256],nv,ni;
  CHECK(!ldk_mesh_tube_counts(1,8,true,&nv,&ni));
  CHECK(ldk_mesh_tube_counts(3,8,true,&nv,&ni)&&nv==47&&ni==144);
  CHECK(!ldk_mesh_tube_indices(3,8,true,idx,ni-1));
  CHECK(ldk_mesh_tube_indices(3,8,true,idx,256));memcpy(saved,idx,ni*sizeof(u32));
  CHECK(!ldk_mesh_tube_vertices(p,r,3,8,true,0,v,nv-1));
  CHECK(ldk_mesh_tube_vertices(p,r,3,8,true,0,v,64));
  for(u32 i=0;i<nv;i++)CHECK(fabsf(dot(v[i].normal,v[i].normal)-1)<1e-5f);
  for(u32 i=0;i<ni;i+=3){CHECK(idx[i]<nv&&idx[i+1]<nv&&idx[i+2]<nv);Vec3 a=v[idx[i]].position,b=v[idx[i+1]].position,c=v[idx[i+2]].position;CHECK(dot(cross(sub(b,a),sub(c,a)),v[idx[i]].normal)>0);}
  CHECK(fabsf(v[0].position.x-.2f)<1e-6f);CHECK(fabsf(v[18].position.x-.1f)<1e-6f);
  CHECK(dot(sub(v[0].position,v[8].position),sub(v[0].position,v[8].position))<1e-10f);
  p[1].x=.3f;CHECK(ldk_mesh_tube_vertices(p,r,3,8,true,0,v,64));CHECK(!memcmp(idx,saved,ni*sizeof(u32)));
  p[2]=p[0];CHECK(ldk_mesh_tube_vertices(p,r,3,8,true,0,v,64));
  for(u32 i=0;i<nv;i++)CHECK(isfinite(v[i].position.x)&&isfinite(v[i].normal.y));
  r[0]=0;CHECK(!ldk_mesh_tube_vertices(p,r,3,8,true,0,v,64));
  CHECK(ldk_mesh_tube_counts(3,8,false,&nv,&ni)&&nv==27&&ni==96);
  CHECK(test_caps()==0);
  puts("ldk_mesh_geometry: passed (including 16 cap combinations)");return 0;
}
