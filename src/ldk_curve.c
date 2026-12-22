#include <ldk_curve.h>
Vec3 ldk_curve_quadratic_bezier(Vec3 a, Vec3 b, Vec3 c, float t)
{
  const float u = 1.0f - t;
  const float w0 = u*u, w1 = 2.0f*u*t, w2 = t*t;
  return (Vec3){.x=w0*a.x+w1*b.x+w2*c.x,
                .y=w0*a.y+w1*b.y+w2*c.y,
                .z=w0*a.z+w1*b.z+w2*c.z};
}
Vec3 ldk_curve_quadratic_bezier_tangent(Vec3 a, Vec3 b, Vec3 c, float t)
{
  const float u = 1.0f - t;
  return (Vec3){.x=2.0f*(u*(b.x-a.x)+t*(c.x-b.x)),
                .y=2.0f*(u*(b.y-a.y)+t*(c.y-b.y)),
                .z=2.0f*(u*(b.z-a.z)+t*(c.z-b.z))};
}
