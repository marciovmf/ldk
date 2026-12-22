#ifndef LDK_MESH_GEOMETRY_H
#define LDK_MESH_GEOMETRY_H
#include <ldk_mesh.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Flat is zero to preserve the default for serialized components. */
//@enum
typedef enum LDKMeshTubeCap {
  LDK_MESH_TUBE_CAP_FLAT = 0,
  LDK_MESH_TUBE_CAP_ROUNDED = 1,
  LDK_MESH_TUBE_CAP_POINTED = 2,
  LDK_MESH_TUBE_CAP_OPEN = 3
} LDKMeshTubeCap;

typedef struct LDKMeshTubeCaps {
  LDKMeshTubeCap start, end;
  /* Length along the outward tangent in units of endpoint radius.
   * Zero selects 1.0; only Rounded and Pointed use this value. */
  float start_depth, end_depth;
} LDKMeshTubeCaps;

/* Independent end profiles. Rounded is an ellipsoidal dome with four
 * latitude steps. Caps extend outside the supplied path; its points and
 * lengths are not displaced. Changing cap depth does not change topology. */
LDK_API bool ldk_mesh_tube_counts_ex(u32 points,u32 sides,LDKMeshTubeCaps caps,u32 *vertices,u32 *indices);
LDK_API bool ldk_mesh_tube_indices_ex(u32 points,u32 sides,LDKMeshTubeCaps caps,u32 *indices,u32 capacity);
LDK_API bool ldk_mesh_tube_vertices_ex(const Vec3 *path,const float *radii,u32 points,u32 sides,LDKMeshTubeCaps caps,u32 color,LDKMeshVertex *vertices,u32 capacity);

/* One ring per path point, with a duplicated UV seam and optional flat caps.
 * Caller owns storage. Counts are unchanged when positions/radii change.
 * Limits: 2..257 points, 3..64 sides. Radii must be positive. */
LDK_API bool ldk_mesh_tube_counts(u32 points,u32 sides,bool caps,u32 *vertices,u32 *indices);
LDK_API bool ldk_mesh_tube_indices(u32 points,u32 sides,bool caps,u32 *indices,u32 capacity);
LDK_API bool ldk_mesh_tube_vertices(const Vec3 *path,const float *radii,u32 points,u32 sides,bool caps,u32 color,LDKMeshVertex *vertices,u32 capacity);
#ifdef __cplusplus
}
#endif
#endif
