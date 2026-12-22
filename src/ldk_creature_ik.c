#include <ldk_creature_ik.h>
#include <float.h>
#include <math.h>

#define NC_EPS 0.000001f
#define NC_ITERATIONS 12
static LDKIKVec3 v(float x, float y, float z) { return (LDKIKVec3){x,y,z}; }
static LDKIKVec3 add(LDKIKVec3 a, LDKIKVec3 b) {
  return v(a.x+b.x,a.y+b.y,a.z+b.z);
}
static LDKIKVec3 sub(LDKIKVec3 a, LDKIKVec3 b) {
  return v(a.x-b.x,a.y-b.y,a.z-b.z);
}
static LDKIKVec3 mul(LDKIKVec3 a,float s) { return v(a.x*s,a.y*s,a.z*s); }
static float dot(LDKIKVec3 a,LDKIKVec3 b) {return a.x*b.x+a.y*b.y+a.z*b.z;}
static float len(LDKIKVec3 a) {return sqrtf(dot(a,a));}
static LDKIKVec3 cross(LDKIKVec3 a,LDKIKVec3 b) {
  return v(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x);
}
static LDKIKVec3 norm_or(LDKIKVec3 a,LDKIKVec3 fallback) {
  float d=len(a);return d>NC_EPS?mul(a,1.f/d):fallback;
}
static int finite3(LDKIKVec3 p) {
  return isfinite(p.x)&&isfinite(p.y)&&isfinite(p.z);
}
int ldk_creature_ik_solve(LDKIKVec3 root,LDKIKVec3 target,
    float a,float b,LDKIKVec3 bend_hint,LDKIKPose *out) {
  if(!out||!finite3(root)||!finite3(target)||!finite3(bend_hint)||
      !isfinite(a)||!isfinite(b)||a<=NC_EPS||b<=NC_EPS)return 0;
  LDKIKVec3 delta=sub(target,root);
  float d=len(delta);
  LDKIKVec3 axis=norm_or(delta,v(0,0,1));
  if(d<=NC_EPS) {
    /* At coincident root/target, an explicit pole selects the axial direction. */
    axis=norm_or(cross(bend_hint,v(0,1,0)),v(0,0,1));
  }
  const float outer=a+b;
  const float inner=fabsf(a-b);
  float reachable=d;
  if(reachable>outer-NC_EPS) reachable=outer-NC_EPS;
  if(reachable<inner+NC_EPS)reachable=inner+NC_EPS;
  if(reachable>outer)reachable=outer;
  target=add(root,mul(axis,reachable));
  /* Use pole to seed FABRIK on the intended side of the limb. */
  LDKIKVec3 pole=sub(bend_hint,mul(axis,dot(bend_hint,axis)));
  if(len(pole)<NC_EPS) {
    pole=cross(axis,v(0,1,0));
    if(len(pole)<NC_EPS)pole=cross(axis,v(1,0,0));
  }
  pole=norm_or(pole,v(1,0,0));
  LDKIKVec3 joint=add(root,add(mul(axis,a*.5f),mul(pole,a*.5f)));
  for(int i=0;i<NC_ITERATIONS;i++) {
    /* Backward: tip is fixed at target. */
    joint=add(target,mul(norm_or(sub(joint,target),pole),b));
    /* Forward: root is fixed at its authored anchor. */
    joint=add(root,mul(norm_or(sub(joint,root),pole),a));
    LDKIKVec3 tip=add(joint,mul(norm_or(sub(target,joint),axis),b));
    if(len(sub(tip,target))<0.00001f)break;
  }
  /* Two-bone pole correction: FABRIK does not constrain rotation around
   * root->target; choose the pole-consistent solution exactly. */
  const float along=(a*a+reachable*reachable-b*b)/(2.f*reachable);
  float radius2=a*a-along*along;
  if(radius2<0.f)radius2=0.f;
  joint=add(root,add(mul(axis,along),mul(pole,sqrtf(radius2))));
  *out=(LDKIKPose){root,joint,target};
  return finite3(joint);
}
