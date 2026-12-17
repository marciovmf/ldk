#include <component/ldk_collider.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_transform.h>
#include <ldk_mesh_asset.h>
#include <module/ldk_ecs.h>

#include <float.h>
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

/* Round positive dimensions outward. A small nonzero size also supports
 * planar and degenerate meshes without producing invalid colliders. */
static bool s_collider_fit_extent(double extent, float *out)
{
  if (!isfinite(extent) || extent < 0.0 || extent > FLT_MAX)
  {
    return false;
  }
  extent = fmax(extent, 0.0001);
  float value = (float)extent;
  if ((double)value < extent)
  {
    value = nextafterf(value, INFINITY);
  }
  *out = value;
  return true;
}

bool ldk_collider_fit_mesh(LDKCollider *collider, const LDKMeshData *mesh)
{
  if (!collider || !mesh || !mesh->vertices || mesh->vertex_count == 0u ||
      (collider->shape != LDK_COLLIDER_SHAPE_SPHERE &&
       collider->shape != LDK_COLLIDER_SHAPE_AABB &&
       collider->shape != LDK_COLLIDER_SHAPE_OBB &&
       collider->shape != LDK_COLLIDER_SHAPE_CAPSULE))
  {
    return false;
  }

  Vec3 minimum = mesh->vertices[0].position;
  Vec3 maximum = minimum;
  for (u32 i = 0u; i < mesh->vertex_count; ++i)
  {
    Vec3 point = mesh->vertices[i].position;
    if (!s_vec3_is_finite(point))
    {
      return false;
    }
    minimum = vec3_min(minimum, point);
    maximum = vec3_max(maximum, point);
  }

  /* Calculate in double precision to avoid overflow in the midpoint and
   * squared distances. Use the actual stored center when fitting extents. */
  LDKCollider fitted = *collider;
  fitted.center = (Vec3){
      (float)(((double)minimum.x + maximum.x) * 0.5),
      (float)(((double)minimum.y + maximum.y) * 0.5),
      (float)(((double)minimum.z + maximum.z) * 0.5)};

  if (fitted.shape == LDK_COLLIDER_SHAPE_AABB ||
      fitted.shape == LDK_COLLIDER_SHAPE_OBB)
  {
    double x = fmax((double)maximum.x - fitted.center.x,
        (double)fitted.center.x - minimum.x);
    double y = fmax((double)maximum.y - fitted.center.y,
        (double)fitted.center.y - minimum.y);
    double z = fmax((double)maximum.z - fitted.center.z,
        (double)fitted.center.z - minimum.z);
    if (!s_collider_fit_extent(x, &fitted.half_extents.x) ||
        !s_collider_fit_extent(y, &fitted.half_extents.y) ||
        !s_collider_fit_extent(z, &fitted.half_extents.z))
    {
      return false;
    }
  }
  else
  {
    double radius_squared = 0.0;
    for (u32 i = 0u; i < mesh->vertex_count; ++i)
    {
      Vec3 point = mesh->vertices[i].position;
      double x = (double)point.x - fitted.center.x;
      double y = (double)point.y - fitted.center.y;
      double z = (double)point.z - fitted.center.z;
      double distance_squared = x * x + z * z;
      if (fitted.shape == LDK_COLLIDER_SHAPE_SPHERE)
      {
        distance_squared += y * y;
      }
      radius_squared = fmax(radius_squared, distance_squared);
    }
    if (!s_collider_fit_extent(sqrt(radius_squared), &fitted.radius))
    {
      return false;
    }

    if (fitted.shape == LDK_COLLIDER_SHAPE_CAPSULE)
    {
      /* Find the shortest symmetric Y segment for this radius. The spherical
       * caps may cover part of the mesh's height; a cylinder spanning the
       * whole mesh plus two hemispheres would often be unnecessarily tall. */
      double half_segment = 0.0;
      double fitted_radius_squared = (double)fitted.radius * fitted.radius;
      for (u32 i = 0u; i < mesh->vertex_count; ++i)
      {
        Vec3 point = mesh->vertices[i].position;
        double x = (double)point.x - fitted.center.x;
        double y = (double)point.y - fitted.center.y;
        double z = (double)point.z - fitted.center.z;
        double radial_squared = x * x + z * z;
        double cap = sqrt(fmax(0.0, fitted_radius_squared - radial_squared));
        half_segment = fmax(half_segment, fabs(y) - cap);
      }
      if (!s_collider_fit_extent(
              2.0 * (half_segment + fitted.radius), &fitted.height))
      {
        return false;
      }
    }
  }

  if (!ldk_collider_is_valid(&fitted))
  {
    return false;
  }

  *collider = fitted;
  return true;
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
