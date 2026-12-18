/**
 * # Spatial queries
 *
 * CPU scene queries against enabled Collider and Terrain components.
 * Terrain uses the heightfield triangles at mesh_sample_step, even when
 * render chunks are culled. No separate Collider is required. Each owner
 * contributes its enabled surfaces and is reported once by overlap queries.
 * Heightfields are two-sided surfaces with finite edges, not solid volumes.
 * Terrain triangle indices are row-major (two triangles per cell, X first)
 * and independent of chunk size. UINT32_MAX means no representable index.
 */
#ifndef LDK_SPATIAL_QUERY_H
#define LDK_SPATIAL_QUERY_H

#include <ldk_raycast.h>
#include <module/ldk_entity.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** @group ldk.spatial_query */
typedef struct LDKSpatialRaycastHit
{
  LDKEntity entity;
  LDKRaycastHit hit;
} LDKSpatialRaycastHit;

/** Find the closest scene surface along a world-space ray.
 * The direction is normalized on entry and max_distance is in world units.
 * Each candidate must be alive, enabled and in one of layer_mask's layers.
 * LDK_LAYER_MASK_ALL selects every layer; zero selects none.
 * Pass x_handle_null() as ignore_entity to exclude no entity.
 * Editor-only entities and entities pending deletion are not queried.
 * Updates scene transforms before testing geometry. Call on the ECS owner
 * thread, not concurrently with scene/component changes.
 * Returns false on invalid input or a miss without changing out_hit.
 * out_hit may be NULL for an existence check.
 * @group ldk.spatial_query
 */
LDK_API bool ldk_spatial_raycast(LDKRay ray, float max_distance,
    u16 layer_mask, LDKEntity ignore_entity, LDKSpatialRaycastHit *out_hit);

/** Called once per overlapping entity. Return false to stop visiting.
 * Do not change the scene from the callback. A NULL visitor counts only.
 * Overlap returns the number visited. Mesh queries test the triangle
 * surface, including contact, without assuming closed meshes. */
typedef bool (*LDKSpatialVisitFn)(LDKEntity entity, void *user);

LDK_API u32 ldk_spatial_overlap_sphere(Vec3 center, float radius,
    u16 layer_mask, LDKEntity ignore_entity, LDKSpatialVisitFn visit, void *user);
LDK_API u32 ldk_spatial_overlap_box(Vec3 center, Vec3 half_extents,
    Quat rotation, u16 layer_mask, LDKEntity ignore_entity,
    LDKSpatialVisitFn visit, void *user);
LDK_API u32 ldk_spatial_overlap_capsule(Vec3 a, Vec3 b, float radius,
    u16 layer_mask, LDKEntity ignore_entity, LDKSpatialVisitFn visit, void *user);

/** Static contact with the deepest intersecting primitive or mesh triangle.
 * normal points in the direction that separates the query shape from that
 * primitive. position lies on the target. penetration_depth is in world
 * units and is zero for a touch (tolerance 1e-5). The separation is local
 * to this pair, not a resolution of all contacts. Nonuniformly scaled round
 * targets may yield a conservative separation instead of the shortest one.
 * No entity is moved. Filters and miss semantics match ldk_spatial_raycast.
 * Mesh and terrain surfaces are two-sided. Primitives use UINT32_MAX. */
typedef struct LDKSpatialContact
{
  LDKEntity entity;
  Vec3 position;
  Vec3 normal;
  float penetration_depth;
  u32 triangle_index;
} LDKSpatialContact;

LDK_API bool ldk_spatial_contact_sphere(Vec3 center, float radius,
    u16 layer_mask, LDKEntity ignore_entity, LDKSpatialContact *out_contact);
LDK_API bool ldk_spatial_contact_box(Vec3 center, Vec3 half_extents,
    Quat rotation, u16 layer_mask, LDKEntity ignore_entity,
    LDKSpatialContact *out_contact);
LDK_API bool ldk_spatial_contact_capsule(Vec3 a, Vec3 b, float radius,
    u16 layer_mask, LDKEntity ignore_entity, LDKSpatialContact *out_contact);

/** Translate a fixed-orientation shape along a normalized world direction.
 * Box dimensions are half extents. Capsule endpoints are hemisphere centers.
 * Distance is travel of the shape, position is a point on the target.
 * Initial touches only block motion into the surface. Tangential and
 * separating touches are skipped while searching for the next obstacle.
 * Initial penetration returns distance zero and a geometric normal, even
 * when moving out. Use the static contact query for penetration depth.
 * As with raycast, a miss leaves out_hit unchanged. */
LDK_API bool ldk_spatial_sphere_cast(Vec3 center, float radius,
    Vec3 direction, float max_distance, u16 layer_mask,
    LDKEntity ignore_entity, LDKSpatialRaycastHit *out_hit);
LDK_API bool ldk_spatial_box_cast(Vec3 center, Vec3 half_extents,
    Quat rotation, Vec3 direction, float max_distance, u16 layer_mask,
    LDKEntity ignore_entity, LDKSpatialRaycastHit *out_hit);
LDK_API bool ldk_spatial_capsule_cast(Vec3 a, Vec3 b, float radius,
    Vec3 direction, float max_distance, u16 layer_mask,
    LDKEntity ignore_entity, LDKSpatialRaycastHit *out_hit);

#ifdef __cplusplus
}
#endif

#endif // LDK_SPATIAL_QUERY_H
