#include <ldk_creature_chain.h>
#include <math.h>

#define CH_PI 3.14159265358979323846f
static Vec3 v(float x,float y,float z){return (Vec3){.x=x,.y=y,.z=z};}
static Vec3 add(Vec3 a,Vec3 b){return v(a.x+b.x,a.y+b.y,a.z+b.z);}
static Vec3 sub(Vec3 a,Vec3 b){return v(a.x-b.x,a.y-b.y,a.z-b.z);}
static Vec3 mul(Vec3 a,float s){return v(a.x*s,a.y*s,a.z*s);}
static float dot(Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static bool finite3(Vec3 a){return isfinite(a.x)&&isfinite(a.y)&&isfinite(a.z);}
static Vec3 unit(Vec3 a,Vec3 fallback){
  float n=dot(a,a);return isfinite(n)&&n>1e-14f?mul(a,1.f/sqrtf(n)):fallback;
}
static float clamp(float x,float lo,float hi){return fmaxf(lo,fminf(hi,x));}
static Vec3 limit_bend(Vec3 prev,Vec3 next,float degrees){
      float a=degrees*(CH_PI/180.f);
      float c=clamp(dot(prev,next),-1.f,1.f);
      if(c<cosf(a)){
        Vec3 lateral=add(next,mul(prev,-c));
        Vec3 ref=fabsf(prev.x)<.8f?v(1,0,0):v(0,1,0);
        Vec3 fallback=unit(add(ref,mul(prev,-dot(prev,ref))),v(0,0,1));
        lateral=unit(lateral,fallback);
        next=unit(add(mul(prev,cosf(a)),mul(lateral,sinf(a))),prev);
      }
  return next;
}
bool ldk_creature_chain_solve(const Vec3 *directions,const float *lengths,
    const float *bend,u32 count,Vec3 *positions){
  if(!directions||!lengths||!bend||!positions||count<2||count>LDK_CREATURE_CHAIN_MAX_NODES)return false;
  for(u32 i=0;i<count;i++){
    if(!isfinite(bend[i])||bend[i]<0||bend[i]>180)return false;
    if(i&&(!finite3(directions[i])||!isfinite(lengths[i])||lengths[i]<=0))return false;
  }
  positions[0]=v(0,0,0);
  Vec3 prev=v(0,0,-1);
  for(u32 i=1;i<count;i++){
    Vec3 next=unit(directions[i],prev);
    if(i>1)next=limit_bend(prev,next,bend[i-1]);
    positions[i]=add(positions[i-1],mul(next,lengths[i]));
    prev=next;
  }
  return true;
}
bool ldk_creature_chain_follow(Vec3 head,const Vec3 *previous,
    const float *lengths,const float *bend,u32 count,Vec3 *positions){
  if(!previous||!lengths||!bend||!positions||!finite3(head)||
      count<2||count>LDK_CREATURE_CHAIN_MAX_NODES)return false;
  for(u32 i=0;i<count;i++){
    if(!finite3(previous[i])||!isfinite(bend[i])||bend[i]<0||bend[i]>180||
        (i&&(!isfinite(lengths[i])||lengths[i]<=0)))return false;
  }
  Vec3 old_parent=previous[0];
  Vec3 prev=unit(sub(previous[1],old_parent),v(0,0,-1));
  positions[0]=head;
  for(u32 i=1;i<count;i++){
    Vec3 old=previous[i];
    Vec3 next=unit(sub(old,positions[i-1]),unit(sub(old,old_parent),prev));
    if(i>1)next=limit_bend(prev,next,bend[i-1]);
    positions[i]=add(positions[i-1],mul(next,lengths[i]));
    prev=next;old_parent=old;
  }
  return true;
}
bool ldk_creature_chain_wave(const float *lengths,u32 count,float amplitude,
    float start,float end,float wavelength,float phase,Vec3 *dirs){
  if(!lengths||!dirs||count<2||count>LDK_CREATURE_CHAIN_MAX_NODES||
      !isfinite(amplitude)||!isfinite(start)||!isfinite(end)||
      !isfinite(wavelength)||wavelength<1e-4f||!isfinite(phase))return false;
  float total=0;
  for(u32 i=1;i<count;i++){
    if(!isfinite(lengths[i])||lengths[i]<=0)return false;
    total+=lengths[i];
  }
  if(!isfinite(total))return false;
  float s=0;dirs[0]=v(0,0,-1);
  for(u32 i=1;i<count;i++){
    float mid=s+lengths[i]*.5f,t=mid/total;
    float a=amplitude*(CH_PI/180.f)*(start+(end-start)*t)*
        sinf(6.28318530718f*fmodf(mid,wavelength)/wavelength-phase);
    if(!isfinite(a))return false;
    dirs[i]=v(sinf(a),0,-cosf(a));s+=lengths[i];
  }
  return true;
}
