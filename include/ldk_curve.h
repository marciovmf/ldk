#ifndef LDK_CURVE_H
#define LDK_CURVE_H
#include <ldk_common.h>
#include <stdx/stdx_math.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Parameter t is normally in [0,1]. Tangent is the unnormalized derivative. */
LDK_API Vec3 ldk_curve_quadratic_bezier(Vec3 a, Vec3 b, Vec3 c, float t);
LDK_API Vec3 ldk_curve_quadratic_bezier_tangent(Vec3 a, Vec3 b, Vec3 c, float t);
#ifdef __cplusplus
}
#endif
#endif
