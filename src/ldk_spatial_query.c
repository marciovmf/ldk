#include <ldk_spatial_query.h>
#include <ldk.h>
#include <component/ldk_collider.h>
#include <component/ldk_transform.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>
#include <math.h>
#include <float.h>

static bool s_vec3_finite(Vec3 v)
{
  return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static Vec3 s_box_extent(Mat4 world, Vec3 half)
{
  return (Vec3){
        fabsf(world.m[0]) * half.x + fabsf(world.m[4]) * half.y +
            fabsf(world.m[8]) * half.z,
        fabsf(world.m[1]) * half.x + fabsf(world.m[5]) * half.y +
            fabsf(world.m[9]) * half.z,
        fabsf(world.m[2]) * half.x + fabsf(world.m[6]) * half.y +
            fabsf(world.m[10]) * half.z};
}

/* Support mapping for a transformed primitive or a single mesh triangle.
 * The three columns are the full linear transform, including parent shear.
 * Capsule endpoints are already in world space. */
typedef struct SpatialShape
{
  LDKColliderShape kind;
  Vec3 center, axes[3], half;
  Vec3 a, b, c;
  float radius;
} SpatialShape;

static SpatialShape s_shape(LDKColliderShape kind, Mat4 world)
{
  SpatialShape shape = {.kind = kind,
      .center = {world.m[12], world.m[13], world.m[14]}};
  for (u32 i = 0; i < 3; ++i)
  {
    const float *v = world.m + i * 4;
    shape.axes[i] = (Vec3){v[0], v[1], v[2]};
  }
  return shape;
}

/* Work relative to the shape center to retain small offsets far from zero. */
static Vec3 s_support_offset(const SpatialShape *s, Vec3 d)
{
  if (s->kind == LDK_COLLIDER_SHAPE_MESH_FILE)
  {
    Vec3 best = vec3_dot(s->a, d) > vec3_dot(s->b, d) ? s->a : s->b;
    return vec3_sub(vec3_dot(best, d) > vec3_dot(s->c, d) ? best : s->c, s->center);
  }
  Vec3 local = {vec3_dot(s->axes[0], d), vec3_dot(s->axes[1], d),
      vec3_dot(s->axes[2], d)};
  Vec3 origin = s->center;
  if (s->kind == LDK_COLLIDER_SHAPE_OBB)
  {
    local = (Vec3){local.x == 0 ? 0 : copysignf(s->half.x, local.x),
        local.y == 0 ? 0 : copysignf(s->half.y, local.y),
        local.z == 0 ? 0 : copysignf(s->half.z, local.z)};
  }
  else
  {
    if (s->kind == LDK_COLLIDER_SHAPE_CAPSULE)
    {
      float along = vec3_dot(vec3_sub(s->a, s->b), d);
      origin = along == 0 ? s->center : along > 0 ? s->a : s->b;
    }
    float length = vec3_len(local);
    local = length > 0 ? vec3_mul(local, s->radius / length) : (Vec3){0};
  }
  Vec3 offset = vec3_add(vec3_mul(s->axes[0], local.x),
      vec3_add(vec3_mul(s->axes[1], local.y), vec3_mul(s->axes[2], local.z)));
  return vec3_add(vec3_sub(origin, s->center), offset);
}

/* GJK closest simplex. Keep the target witness for the contact position.
 * Evaluate every face of a simplex (at most 15 nonempty subsets). Projection
 * onto a face is eligible only when its barycentric weights are nonnegative.
 * Degenerate faces naturally fall back to their edges or vertices. */
typedef struct SpatialVector
{
  double x, y, z;
} SpatialVector;

typedef struct SpatialVertex
{
  SpatialVector delta;
  Vec3 target;
} SpatialVertex;

typedef struct SpatialSimplex
{
  SpatialVertex v[4];
  u32 count;
} SpatialSimplex;

static SpatialVector s_precise(Vec3 v)
{
  return (SpatialVector){v.x, v.y, v.z};
}

static SpatialVector s_advance(SpatialVector v, Vec3 direction, double distance)
{
  return (SpatialVector){v.x + distance * direction.x,
      v.y + distance * direction.y, v.z + distance * direction.z};
}

static SpatialVector s_difference(SpatialVector a, SpatialVector b)
{
  return (SpatialVector){a.x - b.x, a.y - b.y, a.z - b.z};
}

static SpatialVector s_cross(SpatialVector a, SpatialVector b)
{
  return (SpatialVector){a.y * b.z - a.z * b.y,
      a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

static double s_precise_dot(SpatialVector a, SpatialVector b)
{
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

/* Project in double precision to avoid cancellation near contact. */
static bool s_closest(SpatialSimplex *simplex, Vec3 *delta, Vec3 *target)
{
  double best = DBL_MAX;
  u32 keep = 0;
  for (u32 mask = 1; mask < (1u << simplex->count); ++mask)
  {
    u32 index[4], n = 0;
    for (u32 i = 0; i < simplex->count; ++i)
      if (mask & (1u << i)) index[n++] = i;
    SpatialVector p = simplex->v[index[0]].delta;
    SpatialVector edges[3];
    for (u32 i = 1; i < n; ++i)
      edges[i - 1] = s_difference(simplex->v[index[i]].delta, p);
    double w[4] = {1};
    if (n == 2)
    {
      double length2 = s_precise_dot(edges[0], edges[0]);
      if (length2 <= 0) continue;
      w[1] = -s_precise_dot(edges[0], p) / length2;
    }
    else if (n == 3)
    {
      double aa = s_precise_dot(edges[0], edges[0]);
      double ab = s_precise_dot(edges[0], edges[1]);
      double bb = s_precise_dot(edges[1], edges[1]);
      double det = aa * bb - ab * ab;
      if (det <= DBL_EPSILON * aa * bb) continue;
      double ap = s_precise_dot(edges[0], p), bp = s_precise_dot(edges[1], p);
      w[1] = (ab * bp - bb * ap) / det;
      w[2] = (ab * ap - aa * bp) / det;
    }
    else if (n == 4)
    {
      SpatialVector cross = s_cross(edges[1], edges[2]);
      double det = s_precise_dot(edges[0], cross);
      if (det == 0) continue;
      w[1] = -s_precise_dot(p, cross) / det;
      w[2] = -s_precise_dot(p, s_cross(edges[2], edges[0])) / det;
      w[3] = -s_precise_dot(p, s_cross(edges[0], edges[1])) / det;
    }
    w[0] = 1.0 - w[1] - w[2] - w[3];
    if (w[0] < 0 || w[1] < 0 || w[2] < 0 || w[3] < 0) continue;
    SpatialVector point = {0};
    Vec3 witness = {0};
    for (u32 i = 0; i < n; ++i)
    {
      SpatialVertex v = simplex->v[index[i]];
      point.x += w[i] * v.delta.x;
      point.y += w[i] * v.delta.y;
      point.z += w[i] * v.delta.z;
      witness = vec3_add(witness, vec3_mul(v.target, (float)w[i]));
    }
    if (n == 4) point = (SpatialVector){0};
    double dist2 = s_precise_dot(point, point);
    if (dist2 < best)
    {
      best = dist2;
      keep = mask;
      *delta = (Vec3){(float)point.x, (float)point.y, (float)point.z};
      *target = witness;
    }
  }
  if (!keep) return false;
  u32 count = 0;
  for (u32 i = 0; i < simplex->count; ++i)
    if (keep & (1u << i)) simplex->v[count++] = simplex->v[i];
  simplex->count = count;
  return true;
}

#define S_CONTACT_EPSILON 0.00001f

/* Conservative advancement along separating planes. Distance is a lower
 * bound on first contact. The moving shape never steps through a thin wall. */
static bool s_sweep(const SpatialShape *moving, const SpatialShape *fixed,
    Vec3 direction, float limit, LDKRaycastHit *hit)
{
  SpatialSimplex simplex = {0};
  Vec3 delta = vec3_sub(moving->center, fixed->center);
  if (vec3_len2(delta) == 0) delta.x = 1;
  Vec3 normal = vec3_mul(direction, -1);
  Vec3 witness = {0};
  SpatialVector centers = s_difference(s_precise(moving->center), s_precise(fixed->center));
  double distance = 0;
  for (u32 iteration = 0; iteration < 96; ++iteration)
  {
    float length = vec3_len(delta);
    if (!isfinite(length)) return false;
    if (simplex.count && length <= S_CONTACT_EPSILON)
    {
      witness = vec3_add(fixed->center, witness);
      if (!s_vec3_finite(witness)) return false;
      *hit = (LDKRaycastHit){.distance = (float)distance, .position = witness,
          .normal = normal, .triangle_index = UINT32_MAX};
      return true;
    }
    if (length == 0 || simplex.count == 4) return false;
    Vec3 n = vec3_div(delta, length);
    Vec3 a = s_support_offset(moving, vec3_neg(n));
    Vec3 b = s_support_offset(fixed, n);
    SpatialVector point = s_advance(centers, direction, distance);
    point = s_difference(point, s_difference(s_precise(b), s_precise(a)));
    double gap = s_precise_dot(point, s_precise(n));
    if (gap > S_CONTACT_EPSILON)
    {
      double closing = -s_precise_dot(s_precise(direction), s_precise(n));
      if (closing <= 0) return false;
      double next = distance + gap / closing;
      if (next > (double)limit + S_CONTACT_EPSILON) return false;
      next = fmin(next, limit);
      if (next <= distance) return false;
      for (u32 i = 0; i < simplex.count; ++i)
        simplex.v[i].delta = s_advance(simplex.v[i].delta, direction, next - distance);
      point = s_advance(point, direction, next - distance);
      distance = next;
      normal = n;
    }
    simplex.v[simplex.count++] = (SpatialVertex){point, b};
    if (!s_closest(&simplex, &delta, &witness)) return false;
  }
  return false;
}

static bool s_shape_query(const SpatialShape *moving, Vec3 direction,
    float limit, LDKEntity entity, const LDKCollider *collider,
    Mat4 world, LDKRaycastHit *hit)
{
  SpatialShape fixed = s_shape(collider->shape, world);
  fixed.radius = collider->radius;
  fixed.half = collider->half_extents;
  switch (collider->shape)
  {
  case LDK_COLLIDER_SHAPE_AABB:
    fixed.half = s_box_extent(world, collider->half_extents);
    fixed.axes[0] = (Vec3){1, 0, 0};
    fixed.axes[1] = (Vec3){0, 1, 0};
    fixed.axes[2] = (Vec3){0, 0, 1};
    fixed.kind = LDK_COLLIDER_SHAPE_OBB;
    break;
  case LDK_COLLIDER_SHAPE_CAPSULE:
  {
    Vec3 offset = vec3_mul(fixed.axes[1], collider->height * 0.5f - fixed.radius);
    fixed.a = vec3_sub(fixed.center, offset);
    fixed.b = vec3_add(fixed.center, offset);
    break;
  }
  case LDK_COLLIDER_SHAPE_MESH_FILE:
  case LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE:
  {
    const LDKMeshData *mesh = ldk_collider_mesh_data_get(
        ldk_module_get(LDK_MODULE_ASSET_MANAGER), entity, collider);
    if (!mesh) return false;
    /* Cull triangles outside the swept world bounds before GJK. */
    Vec3 extent = {
        s_support_offset(moving, (Vec3){1, 0, 0}).x + S_CONTACT_EPSILON,
        s_support_offset(moving, (Vec3){0, 1, 0}).y + S_CONTACT_EPSILON,
        s_support_offset(moving, (Vec3){0, 0, 1}).z + S_CONTACT_EPSILON};
    Vec3 end = vec3_add(moving->center, vec3_mul(direction, limit));
    Vec3 lo = vec3_sub(vec3_min(moving->center, end), extent);
    Vec3 hi = vec3_add(vec3_max(moving->center, end), extent);
    bool found = false;
    fixed.kind = LDK_COLLIDER_SHAPE_MESH_FILE;
    for (u32 i = 0; i < mesh->index_count / 3; ++i)
    {
      const u32 *idx = mesh->indices + 3u * i;
      if (idx[0] >= mesh->vertex_count || idx[1] >= mesh->vertex_count ||
          idx[2] >= mesh->vertex_count) continue;
      fixed.a = mat4_mul_point(world, mesh->vertices[idx[0]].position);
      fixed.b = mat4_mul_point(world, mesh->vertices[idx[1]].position);
      fixed.c = mat4_mul_point(world, mesh->vertices[idx[2]].position);
      Vec3 min_corner = vec3_min(fixed.a, vec3_min(fixed.b, fixed.c));
      Vec3 max_corner = vec3_max(fixed.a, vec3_max(fixed.b, fixed.c));
      if (max_corner.x < lo.x || max_corner.y < lo.y || max_corner.z < lo.z ||
          min_corner.x > hi.x || min_corner.y > hi.y || min_corner.z > hi.z) continue;
      if (!s_vec3_finite(fixed.a) || !s_vec3_finite(fixed.b) ||
          !s_vec3_finite(fixed.c) || !vec3_len2(vec3_cross(
              vec3_sub(fixed.b, fixed.a), vec3_sub(fixed.c, fixed.a)))) continue;
      fixed.center = vec3_mul(vec3_add(vec3_add(fixed.a, fixed.b), fixed.c),
          1.0f / 3.0f);
      LDKRaycastHit candidate;
      if (s_sweep(moving, &fixed, direction, limit, &candidate) &&
          (!found || candidate.distance < limit))
      {
        *hit = candidate;
        hit->triangle_index = i;
        found = true;
        limit = candidate.distance;
        if (limit == 0) break;
      }
    }
    return found;
  }
  default:
    break;
  }
  return s_sweep(moving, &fixed, direction, limit, hit);
}

static bool s_query_collider(LDKRay ray, LDKEntity entity,
    const LDKCollider *collider, const SpatialShape *moving, float limit,
    LDKRaycastHit *out_hit)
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

  if (moving)
    return s_shape_query(moving, ray.direction, limit, entity, collider,
        world, out_hit);

  switch (collider->shape)
  {
  case LDK_COLLIDER_SHAPE_SPHERE:
    return ldk_raycast_sphere_transformed(ray, collider->radius, world, out_hit);
  case LDK_COLLIDER_SHAPE_AABB:
  {
    /* World-aligned enclosure of the transformed local box. */
    Vec3 extent = s_box_extent(world, collider->half_extents);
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

static u32 s_query(const SpatialShape *moving, LDKRay ray, float max_distance,
    u16 layer_mask, LDKEntity ignore_entity, bool overlap,
    LDKSpatialVisitFn visit, void *user, LDKSpatialRaycastHit *out_hit)
{
  u32 count = 0;
  if (!layer_mask || !isfinite(max_distance) || max_distance < 0.0f ||
      (!overlap && !ldk_ray_make(ray.origin, ray.direction, &ray)) ||
      !ldk_engine_is_initialized())
  {
    return 0;
  }

  LDKEntityRegistry *entities = ldk_ecs_entity_registry_get();
  LDKComponentRegistry *components = ldk_ecs_component_registry_get();
  if (!entities || !components)
  {
    return 0;
  }
  XArray *owners =
      ldk_component_owners_get(components, LDK_COMPONENT_TYPE_COLLIDER);
  if (!owners || !x_array_count(owners))
  {
    return 0;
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
        return 0;
      }
      transforms_updated = true;
    }

    const LDKCollider *collider =
        ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_COLLIDER);
    LDKRaycastHit hit;
    if (!s_query_collider(ray, entity, collider, moving, max_distance, &hit) ||
        !isfinite(hit.distance) || hit.distance < 0.0f ||
        hit.distance > max_distance || !s_vec3_finite(hit.position) ||
        !s_vec3_finite(hit.normal) || (!overlap && vec3_len2(hit.normal) <= 0.0f))
    {
      continue;
    }

    if (overlap)
    {
      ++count;
      if (visit && !visit(entity, user)) break;
      continue;
    }
    if (!found || hit.distance < nearest.hit.distance)
    {
      nearest.entity = entity;
      nearest.hit = hit;
      max_distance = hit.distance;
      found = true;
    }
  }

  if (found && out_hit)
  {
    *out_hit = nearest;
  }
  return overlap ? count : (u32)found;
}

bool ldk_spatial_raycast(LDKRay ray, float max_distance, u16 layer_mask,
    LDKEntity ignore_entity, LDKSpatialRaycastHit *out_hit)
{
  return s_query(NULL, ray, max_distance, layer_mask, ignore_entity,
      false, NULL, NULL, out_hit) != 0;
}

static bool s_box(Vec3 center, Vec3 half, Quat rotation, SpatialShape *out)
{
  float norm = rotation.x * rotation.x + rotation.y * rotation.y +
      rotation.z * rotation.z + rotation.w * rotation.w;
  if (!s_vec3_finite(center) || !s_vec3_finite(half) ||
      half.x <= 0 || half.y <= 0 || half.z <= 0 ||
      !isfinite(norm) || norm <= STDXM_EPS * STDXM_EPS) return false;
  *out = s_shape(LDK_COLLIDER_SHAPE_OBB, mat4_from_quat(rotation));
  out->center = center;
  out->half = half;
  return true;
}

static bool s_round(Vec3 a, Vec3 b, float radius, SpatialShape *out)
{
  if (!s_vec3_finite(a) || !s_vec3_finite(b) ||
      !isfinite(radius) || radius <= 0) return false;
  *out = s_shape(LDK_COLLIDER_SHAPE_CAPSULE, mat4_identity());
  out->center = vec3_add(vec3_mul(a, 0.5f), vec3_mul(b, 0.5f));
  out->a = a;
  out->b = b;
  out->radius = radius;
  return true;
}

u32 ldk_spatial_overlap_capsule(Vec3 a, Vec3 b, float radius,
    u16 layer_mask, LDKEntity ignore_entity, LDKSpatialVisitFn visit, void *user)
{
  SpatialShape shape;
  if (!s_round(a, b, radius, &shape)) return 0;
  return s_query(&shape, (LDKRay){0}, 0, layer_mask, ignore_entity,
      true, visit, user, NULL);
}

u32 ldk_spatial_overlap_sphere(Vec3 center, float radius,
    u16 layer_mask, LDKEntity ignore_entity, LDKSpatialVisitFn visit, void *user)
{
  return ldk_spatial_overlap_capsule(center, center, radius, layer_mask,
      ignore_entity, visit, user);
}

u32 ldk_spatial_overlap_box(Vec3 center, Vec3 half_extents, Quat rotation,
    u16 layer_mask, LDKEntity ignore_entity, LDKSpatialVisitFn visit, void *user)
{
  SpatialShape shape;
  if (!s_box(center, half_extents, rotation, &shape)) return 0;
  return s_query(&shape, (LDKRay){0}, 0, layer_mask, ignore_entity,
      true, visit, user, NULL);
}

bool ldk_spatial_capsule_cast(Vec3 a, Vec3 b, float radius,
    Vec3 direction, float max_distance, u16 layer_mask,
    LDKEntity ignore_entity, LDKSpatialRaycastHit *out_hit)
{
  SpatialShape shape;
  if (!s_round(a, b, radius, &shape)) return false;
  return s_query(&shape, (LDKRay){shape.center, direction}, max_distance,
      layer_mask, ignore_entity, false, NULL, NULL, out_hit) != 0;
}

bool ldk_spatial_sphere_cast(Vec3 center, float radius, Vec3 direction,
    float max_distance, u16 layer_mask, LDKEntity ignore_entity,
    LDKSpatialRaycastHit *out_hit)
{
  return ldk_spatial_capsule_cast(center, center, radius, direction,
      max_distance, layer_mask, ignore_entity, out_hit);
}

bool ldk_spatial_box_cast(Vec3 center, Vec3 half_extents, Quat rotation,
    Vec3 direction, float max_distance, u16 layer_mask,
    LDKEntity ignore_entity, LDKSpatialRaycastHit *out_hit)
{
  SpatialShape shape;
  if (!s_box(center, half_extents, rotation, &shape)) return false;
  return s_query(&shape, (LDKRay){center, direction}, max_distance,
      layer_mask, ignore_entity, false, NULL, NULL, out_hit) != 0;
}
