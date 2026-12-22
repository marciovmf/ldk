#include <ldk_creature_ik.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
static float dist(LDKIKVec3 a,LDKIKVec3 b) {
  float dx=a.x-b.x,dy=a.y-b.y,dz=a.z-b.z;
  return sqrtf(dx*dx+dy*dy+dz*dz);
}
static void test(LDKIKVec3 target,float a,float b) {
  LDKIKVec3 root={0,0,0},pole={0,0,1};
  LDKIKPose p;
  assert(ldk_creature_ik_solve(root,target,a,b,pole,&p));
  assert(fabsf(dist(p.root,p.joint)-a)<0.0002f);
  assert(fabsf(dist(p.joint,p.tip)-b)<0.0002f);
  assert(isfinite(p.tip.x)&&isfinite(p.tip.y)&&isfinite(p.tip.z));
}
int main(void) {
  test((LDKIKVec3){1,1,0},1,1);
  test((LDKIKVec3){10,0,0},1,1);
  test((LDKIKVec3){0,0,0},1,1);
  test((LDKIKVec3){0.01f,0,0},2,1);
  test((LDKIKVec3){0,2,0},1,1.5f);
  test((LDKIKVec3){0,0,4},2.0f,0.25f);
  for(int i=0;i<50000;i++){
    const float x=sinf(i*.13f)*4,y=cosf(i*.29f)*3,z=sinf(i*.034f)*5;
    test((LDKIKVec3){x,y,z},1.2f,0.8f);
  }
  LDKIKPose invalid;
  assert(!ldk_creature_ik_solve((LDKIKVec3){0},(LDKIKVec3){1,0,0},0,1,
      (LDKIKVec3){0,1,0},&invalid));
  puts("ldk_creature_ik: 50006 cases passed");
  return 0;
}
