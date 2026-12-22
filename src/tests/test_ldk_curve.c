#include <ldk_curve.h>
#include <math.h>
#include <stdio.h>
static int equal(Vec3 a, Vec3 b) {
  return fabsf(a.x-b.x)<1e-6f && fabsf(a.y-b.y)<1e-6f && fabsf(a.z-b.z)<1e-6f;
}
int main(void) {
  Vec3 a={.x=0,.y=0,.z=0}, b={.x=2,.y=4,.z=2}, c={.x=4,.y=0,.z=4};
  if (!equal(ldk_curve_quadratic_bezier(a,b,c,0),a) ||
      !equal(ldk_curve_quadratic_bezier(a,b,c,1),c) ||
      !equal(ldk_curve_quadratic_bezier(a,b,c,.5f),(Vec3){.x=2,.y=2,.z=2}) ||
      !equal(ldk_curve_quadratic_bezier_tangent(a,b,c,0),(Vec3){.x=4,.y=8,.z=4}) ||
      !equal(ldk_curve_quadratic_bezier_tangent(a,b,c,1),(Vec3){.x=4,.y=-8,.z=4})) return 1;
  puts("ldk_curve: 5 cases passed"); return 0;
}
