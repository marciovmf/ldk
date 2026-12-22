#include <ldk_creature_chain.h>
#include <math.h>
#include <stdio.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static Vec3 sub(Vec3 a,Vec3 b){return (Vec3){.x=a.x-b.x,.y=a.y-b.y,.z=a.z-b.z};}
static float dot(Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static float len(Vec3 a){return sqrtf(dot(a,a));}
int main(void){
  enum { N=65 };
  float lengths[N],bend[N];Vec3 dirs[N],p[N];
  for(u32 i=0;i<N;i++){lengths[i]=.11f+.003f*i;bend[i]=(float)(i%6)*12;dirs[i]=(Vec3){.z=i%2?1:-1};}
  CHECK(ldk_creature_chain_solve(dirs,lengths,bend,N,p));
  for(u32 frame=0;frame<1000;frame++){
    CHECK(ldk_creature_chain_wave(lengths,N,85,.1f,1.3f,1.1f,frame*.07f,dirs));
    CHECK(ldk_creature_chain_solve(dirs,lengths,bend,N,p));
    CHECK(len(p[0])==0);
    for(u32 i=1;i<N;i++){
      Vec3 d=sub(p[i],p[i-1]);CHECK(fabsf(len(d)-lengths[i])<3e-6f);
      if(i>1){
        Vec3 prev=sub(p[i-1],p[i-2]);
        CHECK(dot(d,prev)/(len(d)*len(prev))>=cosf(bend[i-1]*.01745329252f)-2e-5f);
      }
    }
  }
  /* Antiparallel desired directions, zero and unrestricted bend. */
  dirs[1]=(Vec3){.z=-1};dirs[2]=(Vec3){.z=1};lengths[1]=lengths[2]=1;
  bend[1]=0;CHECK(ldk_creature_chain_solve(dirs,lengths,bend,3,p));CHECK(fabsf(p[2].z+2)<1e-6f);
  bend[1]=90;CHECK(ldk_creature_chain_solve(dirs,lengths,bend,3,p));CHECK(fabsf(p[2].z+1)<1e-6f);
  bend[1]=180;CHECK(ldk_creature_chain_solve(dirs,lengths,bend,3,p));CHECK(len(p[2])<1e-6f);
  CHECK(!ldk_creature_chain_solve(dirs,lengths,bend,1,p));
  bend[1]=-1;CHECK(!ldk_creature_chain_solve(dirs,lengths,bend,3,p));bend[1]=20;
  lengths[1]=0;CHECK(!ldk_creature_chain_solve(dirs,lengths,bend,3,p));
  CHECK(!ldk_creature_chain_wave(lengths,3,20,0,1,1,0,dirs));
  /* A head-driven chain follows a 3D trajectory while preserving all links. */
  for(u32 i=0;i<N;i++){lengths[i]=.15f;bend[i]=25;dirs[i]=(Vec3){.z=-1};}
  CHECK(ldk_creature_chain_solve(dirs,lengths,bend,N,p));
  for(u32 frame=0;frame<1000;frame++){
    float t=frame*.015f;
    Vec3 head={.x=2*sinf(t),.y=.4f*sinf(t*.7f),.z=2*(1-cosf(t))};
    CHECK(ldk_creature_chain_follow(head,p,lengths,bend,N,p));
    CHECK(len(sub(head,p[0]))<1e-6f);
    for(u32 i=1;i<N;i++){
      Vec3 d=sub(p[i],p[i-1]);CHECK(fabsf(len(d)-lengths[i])<3e-6f);
      if(i>1){
        Vec3 prev=sub(p[i-1],p[i-2]);
        CHECK(dot(d,prev)/(len(d)*len(prev))>=cosf(bend[i-1]*.01745329252f)-2e-5f);
      }
    }
  }
  /* Pinned head at rest: no spontaneous movement. */
  for(u32 i=0;i<N;i++)dirs[i]=p[i];
  for(u32 frame=0;frame<100;frame++)CHECK(ldk_creature_chain_follow(p[0],p,lengths,bend,N,p));
  for(u32 i=0;i<N;i++)CHECK(len(sub(dirs[i],p[i]))<1e-3f);
  /* Translation by one link with a right turn should leave a trailing bend. */
  Vec3 old[3]={{.z=0},{.z=-1},{.z=-2}};
  lengths[1]=lengths[2]=1;bend[1]=90;
  CHECK(ldk_creature_chain_follow((Vec3){.x=1},old,lengths,bend,3,p));
  CHECK(fabsf(p[0].x-1)<1e-6f&&p[2].x<.3f);
  CHECK(fabsf(len(sub(p[1],p[0]))-1)<1e-6f);
  bend[1]=0;
  CHECK(ldk_creature_chain_follow((Vec3){.x=1},old,lengths,bend,3,p));
  CHECK(len(sub(sub(p[2],p[1]),sub(p[1],p[0])))<1e-6f);
  /* Degenerate previous direction remains finite. */
  CHECK(ldk_creature_chain_follow(old[1],old,lengths,bend,3,p));
  CHECK(fabsf(len(sub(p[1],p[0]))-1)<1e-6f);
  CHECK(!ldk_creature_chain_follow((Vec3){.x=NAN},old,lengths,bend,3,p));
  lengths[1]=0;CHECK(!ldk_creature_chain_follow(old[0],old,lengths,bend,3,p));
  puts("ldk_creature_chain: 1000 wave poses, 1000 following poses and edge cases passed");return 0;
}
