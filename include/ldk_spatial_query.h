/**
 * # Spatial queries
 *
 * CPU scene queries against enabled Collider components.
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

/** Find the closest collider surface along a world-space ray.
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

#ifdef __cplusplus
}
#endif

#endif // LDK_SPATIAL_QUERY_H
