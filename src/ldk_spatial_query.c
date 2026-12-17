#include <ldk_spatial_query.h>
#include <ldk.h>
#include <component/ldk_collider.h>
#include <component/ldk_transform.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>
#include <math.h>

static bool s_vec3_finite(Vec3 v)
{
  return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static bool s_raycast_collider(LDKRay ray, LDKEntity entity,
    const LDKCollider *collider, LDKRaycastHit *out_hit)
{
  Mat4 world;
  if (!ldk_collider_is_valid(collider) ||
      !ldk_transform_get_world_matrix(entity, &world))
  {
    return false;
  }
  for (u32 i = 0; i < 16; ++i)
  {
    if (!isfinite(world.m[i]))
    {
      return false;
    }
  }

  /* Same local-space center and world affine transform as the gizmos. */
  Vec3 center = mat4_mul_point(world, collider->center);
  if (!s_vec3_finite(center))
  {
    return false;
  }
  world.m[12] = center.x;
  world.m[13] = center.y;
  world.m[14] = center.z;

  switch (collider->shape)
  {
  case LDK_COLLIDER_SHAPE_SPHERE:
    return ldk_raycast_sphere_transformed(ray, collider->radius, world, out_hit);
  case LDK_COLLIDER_SHAPE_AABB:
  {
    /* World-aligned enclosure of the transformed local box. */
    Vec3 half = collider->half_extents;
    Vec3 extent = {
        fabsf(world.m[0]) * half.x + fabsf(world.m[4]) * half.y +
            fabsf(world.m[8]) * half.z,
        fabsf(world.m[1]) * half.x + fabsf(world.m[5]) * half.y +
            fabsf(world.m[9]) * half.z,
        fabsf(world.m[2]) * half.x + fabsf(world.m[6]) * half.y +
            fabsf(world.m[10]) * half.z};
    return ldk_raycast_aabb(ray, vec3_sub(center, extent),
        vec3_add(center, extent), out_hit);
  }
  case LDK_COLLIDER_SHAPE_OBB:
    return ldk_raycast_obb(ray, collider->half_extents, world, out_hit);
  case LDK_COLLIDER_SHAPE_CAPSULE:
  {
    float half_segment = collider->height * 0.5f - collider->radius;
    return ldk_raycast_capsule_transformed(ray, (Vec3){0, -half_segment, 0},
        (Vec3){0, half_segment, 0}, collider->radius, world, out_hit);
  }
  case LDK_COLLIDER_SHAPE_MESH_FILE:
  case LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE:
  {
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    const LDKMeshData *mesh =
        ldk_collider_mesh_data_get(assets, entity, collider);
    return mesh && ldk_raycast_mesh_transformed(ray, mesh, world, out_hit);
  }
  default:
    return false;
  }
}

bool ldk_spatial_raycast(LDKRay ray, float max_distance, u16 layer_mask,
    LDKEntity ignore_entity, LDKSpatialRaycastHit *out_hit)
{
  if (!layer_mask || !isfinite(max_distance) || max_distance < 0.0f ||
      !ldk_ray_make(ray.origin, ray.direction, &ray) ||
      !ldk_engine_is_initialized())
  {
    return false;
  }

  LDKEntityRegistry *entities = ldk_ecs_entity_registry_get();
  LDKComponentRegistry *components = ldk_ecs_component_registry_get();
  if (!entities || !components)
  {
    return false;
  }
  XArray *owners =
      ldk_component_owners_get(components, LDK_COMPONENT_TYPE_COLLIDER);
  if (!owners || !x_array_count(owners))
  {
    return false;
  }

  bool found = false;
  bool transforms_updated = false;
  LDKSpatialRaycastHit nearest = {0};
  for (u32 i = 0; i < x_array_count(owners); ++i)
  {
    const LDKEntity *owner = x_array_get(owners, i);
    if (!owner)
    {
      continue;
    }
    LDKEntity entity = *owner;
    if (entity.index == ignore_entity.index &&
        entity.version == ignore_entity.version)
    {
      continue;
    }
    if (!ldk_entity_is_alive(entities, entity) ||
        ldk_entity_internal_flags_has(
            entities, entity, LDK_ENTITY_INTERNAL_EDITOR) ||
        ldk_entity_internal_flags_has(
            entities, entity, LDK_ENTITY_INTERNAL_PENDING_DELETE) ||
        !(ldk_entity_layer_mask_get(entities, entity) & layer_mask) ||
        !ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_COLLIDER))
    {
      continue;
    }

    /* Refresh once, not once for each collider sharing the same subtree. */
    if (!transforms_updated)
    {
      if (!ldk_scenegraph_update(0.0f))
      {
        return false;
      }
      transforms_updated = true;
    }

    const LDKCollider *collider =
        ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_COLLIDER);
    LDKRaycastHit hit;
    if (!s_raycast_collider(ray, entity, collider, &hit) ||
        !isfinite(hit.distance) || hit.distance < 0.0f ||
        hit.distance > max_distance || !s_vec3_finite(hit.position) ||
        !s_vec3_finite(hit.normal) || vec3_len2(hit.normal) <= 0.0f)
    {
      continue;
    }

    if (!found || hit.distance < nearest.hit.distance)
    {
      nearest.entity = entity;
      nearest.hit = hit;
      found = true;
    }
  }

  if (found && out_hit)
  {
    *out_hit = nearest;
  }
  return found;
}
