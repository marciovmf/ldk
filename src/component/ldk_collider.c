#include <component/ldk_collider.h>
#include <component/ldk_mesh_source.h>
#include <ldk_mesh_asset.h>
#include <module/ldk_ecs.h>

#include <math.h>

LDKCollider ldk_collider_make_default(void)
{
  LDKCollider collider = {0};
  collider.shape = LDK_COLLIDER_SHAPE_SPHERE;
  collider.half_extents = (Vec3){0.5f, 0.5f, 0.5f};
  collider.radius = 0.5f;
  collider.height = 2.0f;
  collider.mesh_asset = ldk_asset_mesh_null();
  return collider;
}

static bool s_vec3_is_finite(Vec3 value)
{
  return isfinite(value.x) && isfinite(value.y) && isfinite(value.z);
}

bool ldk_collider_is_valid(const LDKCollider *collider)
{
  if (!collider || !s_vec3_is_finite(collider->center))
  {
    return false;
  }

  switch (collider->shape)
  {
  case LDK_COLLIDER_SHAPE_SPHERE:
    return isfinite(collider->radius) && collider->radius > 0.0f;
  case LDK_COLLIDER_SHAPE_AABB:
  case LDK_COLLIDER_SHAPE_OBB:
    return s_vec3_is_finite(collider->half_extents) &&
        collider->half_extents.x > 0.0f &&
        collider->half_extents.y > 0.0f &&
        collider->half_extents.z > 0.0f;
  case LDK_COLLIDER_SHAPE_CAPSULE:
    return isfinite(collider->radius) && collider->radius > 0.0f &&
        isfinite(collider->height) &&
        collider->height * 0.5f >= collider->radius;
  case LDK_COLLIDER_SHAPE_MESH_FILE:
    return !x_handle_is_null(collider->mesh_asset.h);
  case LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE:
    return true;
  default:
    return false;
  }
}

const LDKMeshData *ldk_collider_mesh_data_get(
    LDKAssetManager *assets, LDKEntity entity, const LDKCollider *collider)
{
  if (!assets || !ldk_collider_is_valid(collider))
  {
    return NULL;
  }

  LDKAssetMesh asset;
  u32 mesh_index;
  switch (collider->shape)
  {
  case LDK_COLLIDER_SHAPE_MESH_FILE:
    asset = collider->mesh_asset;
    mesh_index = collider->mesh_index;
    break;
  case LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE:
  {
    const LDKMeshSource *source =
        ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_MESH_SOURCE);
    if (!source || x_handle_is_null(source->source_asset.h))
    {
      return NULL;
    }
    asset = source->source_asset;
    mesh_index = source->mesh_index;
    break;
  }
  default:
    return NULL;
  }

  const LDKMeshData *mesh =
      ldk_asset_manager_mesh_data_at(assets, asset, mesh_index);
  if (!mesh || !mesh->vertices || !mesh->indices ||
      mesh->vertex_count < 3u || mesh->index_count < 3u ||
      mesh->index_count % 3u != 0u)
  {
    return NULL;
  }
  return mesh;
}

#ifdef LDK_ENGINE
static bool s_collider_attach(LDKEntityRegistry *entities,
    LDKComponentRegistry *components, LDKEntity entity, void *component,
    u32 index, const void *initial_value, void *user)
{
  (void)entities;
  (void)components;
  (void)entity;
  (void)index;
  (void)user;
  if (!component)
  {
    return false;
  }

  *(LDKCollider *)component = initial_value
      ? *(const LDKCollider *)initial_value : ldk_collider_make_default();
  return true;
}

LDKComponentDesc ldk_collider_component_desc(u32 initial_capacity)
{
  static const u32 required_components[] = {LDK_COMPONENT_TYPE_TRANSFORM};
  LDKComponentDesc desc = {0};
  desc.name = "Collider";
  desc.type = LDK_COMPONENT_TYPE_COLLIDER;
  desc.entry_size = sizeof(LDKCollider);
  desc.initial_capacity = initial_capacity;
  desc.required_components = required_components;
  desc.required_component_count = 1u;
  desc.attach = s_collider_attach;
  return desc;
}
#endif // LDK_ENGINE
