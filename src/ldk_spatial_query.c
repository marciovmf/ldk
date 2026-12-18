#include "ldk_spatial_query_internal.h"
#include "ldk_terrain_geometry.h"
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

static SpatialVertex s_support_pair(const SpatialShape *moving,
    const SpatialShape *fixed, SpatialVector centers, Vec3 n)
{
  Vec3 a = s_support_offset(moving, vec3_neg(n));
  Vec3 b = s_support_offset(fixed, n);
  SpatialVector offset = s_difference(s_precise(b), s_precise(a));
  return (SpatialVertex){s_difference(centers, offset), b};
}

/* Closest points on the two shapes using the same simplex as the cast.
 * Separating the round part from a capsule gives a stable normal even
 * when its surface already touches or crosses a face. */
static Vec3 s_closest_pair(const SpatialShape *a, const SpatialShape *b,
    Vec3 shift, Vec3 *witness)
{
  SpatialSimplex simplex = {0};
  SpatialVector centers = s_difference(s_precise(a->center), s_precise(b->center));
  centers = s_advance(centers, shift, 1.0);
  Vec3 delta = {(float)centers.x, (float)centers.y, (float)centers.z};
  if (vec3_len2(delta) == 0) delta.x = 1;
  for (u32 i = 0; i < 64; ++i)
  {
    float length = vec3_len(delta);
    if (length <= STDXM_EPS || simplex.count == 4) break;
    Vec3 n = vec3_div(delta, length);
    SpatialVertex v = s_support_pair(a, b, centers, n);
    if (simplex.count && length - s_precise_dot(v.delta, s_precise(n)) <= 1e-8)
      break;
    simplex.v[simplex.count++] = v;
    if (!s_closest(&simplex, &delta, witness)) break;
  }
  return delta;
}

/* Return the straight edges of the core. Their cross products include
 * the face normals of boxes (also under shear) and mesh triangles. */
static u32 s_edges(const SpatialShape *s, Vec3 *edges)
{
  if (s->kind == LDK_COLLIDER_SHAPE_OBB)
  {
    for (u32 i = 0; i < 3; ++i) edges[i] = s->axes[i];
    return 3;
  }
  if (s->kind == LDK_COLLIDER_SHAPE_MESH_FILE)
  {
    edges[0] = vec3_sub(s->b, s->a);
    edges[1] = vec3_sub(s->c, s->b);
    edges[2] = vec3_sub(s->a, s->c);
    return 3;
  }
  if (s->kind == LDK_COLLIDER_SHAPE_CAPSULE)
  {
    edges[0] = vec3_sub(s->b, s->a);
    return 1;
  }
  return 0;
}

/* The minimum translation along n is max(fixed.n) - min(moving.n).
 * Test both signs, including containment. Prefer an exit at tied edges. */
static void s_contact_axis(const SpatialShape *moving, const SpatialShape *fixed,
    Vec3 axis, Vec3 direction, LDKRaycastHit *best)
{
  float length = vec3_len(axis);
  if (!(length > 0) || !isfinite(length)) return;
  Vec3 n = vec3_div(axis, length);
  for (u32 side = 0; side < 2; ++side, n = vec3_neg(n))
  {
    SpatialVector centers = s_difference(
        s_precise(moving->center), s_precise(fixed->center));
    SpatialVertex v = s_support_pair(moving, fixed, centers, n);
    float gap = (float)s_precise_dot(v.delta, s_precise(n));
    if (gap > best->distance || (gap == best->distance &&
        vec3_dot(n, direction) > vec3_dot(best->normal, direction)))
    {
      best->distance = gap;
      best->normal = n;
    }
  }
}

/* Remove only spherical rounding. Nonuniform transforms turn the ball
 * into an ellipsoid, so keep its full support mapping in that case. */
static float s_strip_radius(SpatialShape *shape)
{
  if (shape->kind != LDK_COLLIDER_SHAPE_CAPSULE &&
      shape->kind != LDK_COLLIDER_SHAPE_SPHERE) return 0;
  Vec3 *v = shape->axes;
  float scale2 = vec3_len2(v[0]);
  float eps = STDXM_EPS * scale2;
  if (fabsf(vec3_len2(v[1]) - scale2) > eps ||
      fabsf(vec3_len2(v[2]) - scale2) > eps ||
      fabsf(vec3_dot(v[0], v[1])) > eps ||
      fabsf(vec3_dot(v[0], v[2])) > eps ||
      fabsf(vec3_dot(v[1], v[2])) > eps) return 0;
  float radius = shape->radius * sqrtf(scale2);
  shape->radius = 0;
  return radius;
}

/* A box corner can touch the curved side of a scaled sphere or capsule.
 * Measure against its axis in local space, where the radius is circular. */
static Vec3 s_box_round_axis(SpatialShape box, SpatialShape target)
{
  Vec3 x = target.axes[0], y = target.axes[1], z = target.axes[2];
  Mat4 linear = mat4_make(x.x, x.y, x.z, 0, y.x, y.y, y.z, 0,
      z.x, z.y, z.z, 0, 0, 0, 0, 1);
  bool ok = false;
  Mat4 inverse = mat4_inverse_full(linear, &ok);
  if (!ok) return (Vec3){0};
  box.center = mat4_mul_dir(inverse, vec3_sub(box.center, target.center));
  for (u32 i = 0; i < 3; ++i)
    box.axes[i] = mat4_mul_dir(inverse, box.axes[i]);
  target.a = mat4_mul_dir(inverse, vec3_sub(target.a, target.center));
  target.b = mat4_mul_dir(inverse, vec3_sub(target.b, target.center));
  target.center = (Vec3){0};
  target.radius = 0;
  Vec3 witness = {0};
  Vec3 n = s_closest_pair(&box, &target, (Vec3){0}, &witness);
  return mat4_mul_dir(mat4_transpose(inverse), n);
}

/* Internally a negative distance denotes initial penetration. Public casts
 * clamp it to zero. A static query exposes its magnitude separately. */
static bool s_initial_contact(const SpatialShape *moving,
    const SpatialShape *fixed, Vec3 direction, LDKRaycastHit *hit)
{
  SpatialShape a = *moving, b = *fixed;
  float ra = s_strip_radius(&a);
  float rb = s_strip_radius(&b);
  Vec3 witness = {0};
  Vec3 delta = {0};
  if (ra + rb > 0) delta = s_closest_pair(&a, &b, (Vec3){0}, &witness);
  float distance = vec3_len(delta);
  bool affine_round = rb == 0 && (b.kind == LDK_COLLIDER_SHAPE_SPHERE ||
      b.kind == LDK_COLLIDER_SHAPE_CAPSULE);
  *hit = (LDKRaycastHit){.distance = -FLT_MAX, .triangle_index = UINT32_MAX};
  if (distance > STDXM_EPS)
  {
    hit->normal = vec3_div(delta, distance);
    hit->distance = distance - ra - rb;
    witness = vec3_add(witness, vec3_mul(hit->normal, rb));
  }
  else
  {
    /* Intersecting cores have no closest-point direction. Use separating
     * axes, including perpendiculars for coincident or parallel segments. */
    Vec3 edges[9] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    u32 count = 3;
    count += s_edges(&a, edges + count);
    count += s_edges(&b, edges + count);
    if (affine_round && a.kind == LDK_COLLIDER_SHAPE_OBB)
      s_contact_axis(moving, fixed, s_box_round_axis(a, b), direction, hit);
    s_contact_axis(moving, fixed, vec3_sub(a.center, b.center), direction, hit);
    for (u32 i = 0; i < count; ++i)
      for (u32 j = 0; j < i; ++j)
        s_contact_axis(moving, fixed, vec3_cross(edges[j], edges[i]),
            direction, hit);
    /* Find the witness on the fixed surface at the separation point. */
    Vec3 shift = vec3_mul(hit->normal, -hit->distance);
    s_closest_pair(moving, fixed, shift, &witness);
  }
  if (hit->distance > S_CONTACT_EPSILON) return false;
  if (hit->distance >= -S_CONTACT_EPSILON)
  {
    hit->distance = 0;
    /* The closest point on an ellipsoid is iterative. Allow for the
     * angular uncertainty of its single-precision support points. */
    float tolerance = affine_round && ra > 0 ? 0.001f : S_CONTACT_EPSILON;
    if (vec3_len2(direction) > 0 &&
        vec3_dot(direction, hit->normal) >= -tolerance) return false;
  }
  hit->position = vec3_add(fixed->center, witness);
  return true;
}

/* Conservative advancement along separating planes. Distance is a lower
 * bound on first contact. The moving shape never steps through a thin wall. */
static bool s_sweep(const SpatialShape *moving, const SpatialShape *fixed,
    Vec3 direction, float limit, LDKRaycastHit *hit)
{
  SpatialSimplex simplex = {0};
  Vec3 delta = vec3_sub(moving->center, fixed->center);
  if (vec3_len2(delta) == 0) delta.x = 1;
  Vec3 normal = {0};
  Vec3 witness = {0};
  SpatialVector centers = s_difference(
      s_precise(moving->center), s_precise(fixed->center));
  double distance = 0;
  for (u32 iteration = 0; iteration < 96; ++iteration)
  {
    float length = vec3_len(delta);
    if (!isfinite(length)) return false;
    if (simplex.count && length <= S_CONTACT_EPSILON)
    {
      if (!hit) return true; /* Boolean overlap needs no contact geometry. */
      if (distance == 0) return s_initial_contact(moving, fixed, direction, hit);
      witness = vec3_add(fixed->center, witness);
      if (!s_vec3_finite(witness)) return false;
      *hit = (LDKRaycastHit){.distance = (float)distance, .position = witness,
          .normal = normal, .triangle_index = UINT32_MAX};
      return true;
    }
    if (length == 0 || simplex.count == 4) return false;
    Vec3 n = vec3_div(delta, length);
    SpatialVertex v = s_support_pair(moving, fixed,
        s_advance(centers, direction, distance), n);
    double gap = s_precise_dot(v.delta, s_precise(n));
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
      v.delta = s_advance(v.delta, direction, next - distance);
      distance = next;
      normal = n;
    }
    simplex.v[simplex.count++] = v;
    if (!s_closest(&simplex, &delta, &witness)) return false;
  }
  return false;
}

static SpatialShape s_primitive(const LDKCollider *collider, Mat4 world)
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
  default:
    break;
  }
  return fixed;
}

static bool s_shape_query(const SpatialShape *moving, Vec3 direction,
    float limit, LDKEntity entity, const LDKCollider *collider,
    Mat4 world, LDKRaycastHit *hit)
{
  SpatialShape fixed = s_primitive(collider, world);
  switch (collider->shape)
  {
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
      if (!s_sweep(moving, &fixed, direction, limit, hit ? &candidate : NULL))
        continue;
      if (!hit) return true;
      if (!found || candidate.distance < hit->distance)
      {
        *hit = candidate;
        hit->triangle_index = i;
        found = true;
        limit = fmaxf(0, candidate.distance);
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

/* Clip in local space, parameterized by distance along the world ray.
 * The support radius along a row of the inverse includes scale and shear. */
static double s_projected_radius(const SpatialShape *moving, Mat4 inverse,
    u32 row)
{
  Vec3 axis = {inverse.m[row], inverse.m[4 + row], inverse.m[8 + row]};
  double radius = moving ? vec3_dot(axis, s_support_offset(moving, axis)) : 0;
  return radius + S_CONTACT_EPSILON * vec3_len(axis);
}

static bool s_clip_axis(double origin, double speed, double low, double high,
    double *start, double *end)
{
  if (speed == 0)
  {
    return origin >= low && origin <= high;
  }
  double a = (low - origin) / speed;
  double b = (high - origin) / speed;
  *start = fmax(*start, fmin(a, b));
  *end = fmin(*end, fmax(a, b));
  return *start <= *end;
}

static u32 s_grid_index(double coordinate, double stride, u32 count)
{
  return (u32)fmin(count - 1u, fmax(0, floor(coordinate / stride)));
}

static Vec3 s_grid_vertex(const LDKTerrain *terrain, const LDKImageInfo *image,
    Mat4 world, float ox, float oz, u32 x, u32 z)
{
  Vec3 local = {ox + (float)x * terrain->cell_size,
      ldki_terrain_height_vertex(terrain, image, x, z),
      oz + (float)z * terrain->cell_size};
  return mat4_mul_point(world, local);
}

static bool s_terrain_triangle(const SpatialShape *moving, LDKRay ray,
    float limit, Vec3 a, Vec3 b, Vec3 c, LDKRaycastHit *hit)
{
  if (!moving)
  {
    return hit && ldk_raycast_triangle(ray, a, b, c, hit) &&
        hit->distance <= limit;
  }

  /* Reject by the plane before testing edges. In particular a horizontal
   * sweep resting on a flat patch must not catch on its internal diagonals. */
  Vec3 n = vec3_norm(vec3_cross(vec3_sub(b, a), vec3_sub(c, a)));
  if (!s_vec3_finite(n) || vec3_len2(n) == 0)
  {
    return false;
  }
  float offset = vec3_dot(n, vec3_sub(moving->center, a));
  float extent = vec3_dot(n, s_support_offset(moving, n));
  float speed = vec3_dot(n, ray.direction);
  float last = offset + speed * limit;
  if (fminf(offset, last) > extent + S_CONTACT_EPSILON ||
      fmaxf(offset, last) < -extent - S_CONTACT_EPSILON ||
      (vec3_len2(ray.direction) > 0 &&
          fabsf(offset) >= extent - S_CONTACT_EPSILON &&
          ((offset >= 0 && speed >= 0) || (offset < 0 && speed <= 0))))
  {
    return false;
  }

  SpatialShape triangle = {.kind = LDK_COLLIDER_SHAPE_MESH_FILE,
      .center = vec3_mul(vec3_add(vec3_add(a, b), c), 1.0f / 3.0f),
      .a = a, .b = b, .c = c};
  return s_sweep(moving, &triangle, ray.direction, limit, hit);
}

/* Traverse only the rows crossed by the swept footprint, clipping X again
 * within each row. A long diagonal ray visits a strip, not a whole map.
 * Generate just the current cell, independently of visible render chunks. */
static bool s_query_terrain(LDKRay ray, LDKEntity entity,
    const SpatialShape *moving, float limit, LDKRaycastHit *hit)
{
  const LDKTerrainComponent *component =
      ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_TERRAIN);
  LDKImageInfo image = {0};
  Mat4 world;
  if (!component || !component->mesh_sample_step ||
      component->mesh_sample_step > 256u ||
      !ldk_transform_get_world_matrix(entity, &world) ||
      !ldki_terrain_query_heightmap(component, &image) ||
      !image.width || !image.height ||
      (image.pixels && (image.channel_count != 4 ||
          (image.format != LDK_IMAGE_FORMAT_RGBA8_UNORM &&
           image.format != LDK_IMAGE_FORMAT_RGBA16_UNORM))))
  {
    return false;
  }
  const LDKTerrain *t = &component->terrain;
  if ((u32)t->height_channel > LDK_TERRAIN_CHANNEL_A ||
      !isfinite(t->cell_size) || t->cell_size <= 0 ||
      !isfinite(t->height_scale) || t->height_scale <= 0 ||
      !isfinite(t->height_offset))
  {
    return false;
  }
  bool ok = false;
  Mat4 inverse = mat4_inverse_full(world, &ok);
  if (!ok)
  {
    return false;
  }
  float ox, oz;
  ldki_terrain_grid_origin(t, image.width, image.height, &ox, &oz);
  Vec3 origin = mat4_mul_point(inverse, moving ? moving->center : ray.origin);
  Vec3 dir = mat4_mul_dir(inverse, ray.direction);
  if (!s_vec3_finite(origin) || !s_vec3_finite(dir) ||
      !isfinite(ox) || !isfinite(oz))
  {
    return false;
  }
  double px = (double)origin.x - ox, pz = (double)origin.z - oz;
  double rx = s_projected_radius(moving, inverse, 0);
  double ry = s_projected_radius(moving, inverse, 1);
  double rz = s_projected_radius(moving, inverse, 2);
  double cell = t->cell_size;
  double start = 0, end = limit;
  double top = (double)t->height_offset + (image.pixels ? t->height_scale : 0);
  if (!s_clip_axis(px, dir.x, -rx, image.width * cell + rx, &start, &end) ||
      !s_clip_axis(pz, dir.z, -rz, image.height * cell + rz, &start, &end) ||
      !s_clip_axis(origin.y, dir.y, t->height_offset - ry, top + ry,
          &start, &end))
  {
    return false;
  }
  u32 step = component->mesh_sample_step;
  double stride = step * cell;
  u32 columns = ldki_terrain_mesh_cell_count(image.width, step);
  u32 rows = ldki_terrain_mesh_cell_count(image.height, step);
  double za = pz + dir.z * start, zb = pz + dir.z * end;
  u32 first = s_grid_index(fmin(za, zb) - rz, stride, rows);
  u32 last = s_grid_index(fmax(za, zb) + rz, stride, rows);
  bool found = false;
  for (u32 i = 0; i <= last - first; ++i)
  {
    u32 z = dir.z < 0 ? last - i : first + i;
    u32 z0 = ldki_terrain_mesh_source_index(z, step, image.height);
    u32 z1 = ldki_terrain_mesh_source_index(z + 1, step, image.height);
    double enter = start, leave = end;
    if (!s_clip_axis(pz, dir.z, z0 * cell - rz, z1 * cell + rz,
            &enter, &leave))
    {
      continue;
    }
    if (enter > limit + S_CONTACT_EPSILON)
    {
      break;
    }
    double xa = px + dir.x * enter, xb = px + dir.x * leave;
    u32 left = s_grid_index(fmin(xa, xb) - rx, stride, columns);
    u32 right = s_grid_index(fmax(xa, xb) + rx, stride, columns);
    for (u32 j = 0; j <= right - left; ++j)
    {
      u32 x = dir.x < 0 ? right - j : left + j;
      u32 x0 = ldki_terrain_mesh_source_index(x, step, image.width);
      u32 x1 = ldki_terrain_mesh_source_index(x + 1, step, image.width);
      if (found && (dir.x > 0 ? px + dir.x * (double)limit + rx < x0 * cell :
              dir.x < 0 && px + dir.x * (double)limit - rx > x1 * cell))
      {
        break;
      }
      Vec3 v0 = s_grid_vertex(t, &image, world, ox, oz, x0, z0);
      Vec3 v1 = s_grid_vertex(t, &image, world, ox, oz, x1, z0);
      Vec3 v2 = s_grid_vertex(t, &image, world, ox, oz, x1, z1);
      Vec3 v3 = s_grid_vertex(t, &image, world, ox, oz, x0, z1);
      for (u32 k = 0; k < 2; ++k)
      {
        LDKRaycastHit candidate;
        if (!s_terrain_triangle(moving, ray, limit, v0, k ? v3 : v2,
                k ? v2 : v1, hit ? &candidate : NULL))
        {
          continue;
        }
        if (!hit)
        {
          return true;
        }
        if (!found || candidate.distance < hit->distance)
        {
          *hit = candidate;
          u64 index = (u64)z * columns + x;
          hit->triangle_index = index < UINT32_MAX / 2 ?
              (u32)(index * 2 + k) : UINT32_MAX;
          limit = fmaxf(0, candidate.distance);
          found = true;
        }
      }
    }
  }
  return found;
}

typedef enum SpatialQueryMode
{
  S_QUERY_CAST,
  S_QUERY_OVERLAP,
  S_QUERY_CONTACT
} SpatialQueryMode;

static u32 s_query(const SpatialShape *moving, LDKRay ray, float max_distance,
    u16 layer_mask, LDKEntity ignore_entity, SpatialQueryMode mode,
    LDKSpatialVisitFn visit, void *user, LDKSpatialRaycastHit *out_hit,
    bool transforms_updated)
{
  u32 count = 0;
  if (!layer_mask || !isfinite(max_distance) || max_distance < 0.0f ||
      (mode == S_QUERY_CAST && !ldk_ray_make(ray.origin, ray.direction, &ray)) ||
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
  XArray *colliders =
      ldk_component_owners_get(components, LDK_COMPONENT_TYPE_COLLIDER);
  XArray *terrains =
      ldk_component_owners_get(components, LDK_COMPONENT_TYPE_TERRAIN);
  u32 collider_count = colliders ? x_array_count(colliders) : 0;
  u32 terrain_count = terrains ? x_array_count(terrains) : 0;
  bool found = false;
  LDKSpatialRaycastHit nearest = {0};
  for (u64 i = 0; i < (u64)collider_count + terrain_count; ++i)
  {
    bool terrain = i >= collider_count;
    u32 type = terrain ? LDK_COMPONENT_TYPE_TERRAIN :
        LDK_COMPONENT_TYPE_COLLIDER;
    const LDKEntity *owner = terrain ?
        x_array_get(terrains, (u32)(i - collider_count)) :
        x_array_get(colliders, (u32)i);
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
        !ldk_ecs_component_is_enabled(entity, type))
    {
      continue;
    }

    /* Refresh once for the whole query, including both owner lists. */
    if (!transforms_updated)
    {
      if (!ldk_scenegraph_update(0.0f))
      {
        return 0;
      }
      transforms_updated = true;
    }

    LDKRaycastHit hit;
    LDKRaycastHit *result = mode == S_QUERY_OVERLAP ? NULL : &hit;
    if (terrain)
    {
      if (!s_query_terrain(ray, entity, moving, max_distance, result))
      {
        continue;
      }
      /* Overlaps visit each entity once even when both components match.
       * Only dual owners need a second check, without allocating a set. */
      if (!result && collider_count &&
          ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_COLLIDER) &&
          s_query_collider(ray, entity, ldk_ecs_component_get_const(entity,
              LDK_COMPONENT_TYPE_COLLIDER), moving, max_distance, NULL))
      {
        continue;
      }
    }
    else if (!s_query_collider(ray, entity,
                 ldk_ecs_component_get_const(entity, type), moving,
                 max_distance, result))
    {
      continue;
    }
    if (mode == S_QUERY_OVERLAP)
    {
      ++count;
      if (visit && !visit(entity, user)) break;
      continue;
    }
    if (!isfinite(hit.distance) || hit.distance > max_distance ||
        !s_vec3_finite(hit.position) || !s_vec3_finite(hit.normal) ||
        vec3_len2(hit.normal) <= 0.0f)
    {
      continue;
    }
    if (!found || hit.distance < nearest.hit.distance)
    {
      nearest.entity = entity;
      nearest.hit = hit;
      max_distance = fmaxf(0, hit.distance);
      found = true;
    }
  }

  if (found && out_hit)
  {
    if (mode == S_QUERY_CAST)
      nearest.hit.distance = fmaxf(0, nearest.hit.distance);
    *out_hit = nearest;
  }
  return mode == S_QUERY_OVERLAP ? count : (u32)found;
}

bool ldki_spatial_probe_round(const LDKCollider *collider, Mat4 world,
    Vec3 direction, float distance, u16 mask, LDKEntity owner,
    LDKSpatialRaycastHit *hit)
{
  if (!collider || (collider->shape != LDK_COLLIDER_SHAPE_CAPSULE &&
          collider->shape != LDK_COLLIDER_SHAPE_SPHERE))
  {
    return false;
  }
  Vec3 center = mat4_mul_point(world, collider->center);
  world.m[12] = center.x;
  world.m[13] = center.y;
  world.m[14] = center.z;
  SpatialShape shape = s_primitive(collider, world);
  SpatialQueryMode mode = vec3_len2(direction) == 0.0f ?
      S_QUERY_CONTACT : S_QUERY_CAST;
  return s_query(&shape, (LDKRay){center, direction}, distance, mask, owner,
      mode, NULL, NULL, hit, true) != 0;
}

bool ldk_spatial_raycast(LDKRay ray, float max_distance, u16 layer_mask,
    LDKEntity ignore_entity, LDKSpatialRaycastHit *out_hit)
{
  return s_query(NULL, ray, max_distance, layer_mask, ignore_entity,
      S_QUERY_CAST, NULL, NULL, out_hit, false) != 0;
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
      S_QUERY_OVERLAP, visit, user, NULL, false);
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
      S_QUERY_OVERLAP, visit, user, NULL, false);
}

static bool s_contact(const SpatialShape *shape, u16 layer_mask,
    LDKEntity ignore_entity, LDKSpatialContact *out_contact)
{
  LDKSpatialRaycastHit result;
  if (!s_query(shape, (LDKRay){0}, 0, layer_mask, ignore_entity,
          S_QUERY_CONTACT, NULL, NULL, &result, false)) return false;
  if (out_contact)
  {
    *out_contact = (LDKSpatialContact){.entity = result.entity,
        .position = result.hit.position, .normal = result.hit.normal,
        .penetration_depth = fmaxf(0, -result.hit.distance),
        .triangle_index = result.hit.triangle_index};
  }
  return true;
}

bool ldk_spatial_contact_capsule(Vec3 a, Vec3 b, float radius,
    u16 layer_mask, LDKEntity ignore_entity, LDKSpatialContact *out_contact)
{
  SpatialShape shape;
  return s_round(a, b, radius, &shape) &&
      s_contact(&shape, layer_mask, ignore_entity, out_contact);
}

bool ldk_spatial_contact_sphere(Vec3 center, float radius,
    u16 layer_mask, LDKEntity ignore_entity, LDKSpatialContact *out_contact)
{
  return ldk_spatial_contact_capsule(center, center, radius, layer_mask,
      ignore_entity, out_contact);
}

bool ldk_spatial_contact_box(Vec3 center, Vec3 half_extents,
    Quat rotation, u16 layer_mask, LDKEntity ignore_entity,
    LDKSpatialContact *out_contact)
{
  SpatialShape shape;
  return s_box(center, half_extents, rotation, &shape) &&
      s_contact(&shape, layer_mask, ignore_entity, out_contact);
}

bool ldk_spatial_capsule_cast(Vec3 a, Vec3 b, float radius,
    Vec3 direction, float max_distance, u16 layer_mask,
    LDKEntity ignore_entity, LDKSpatialRaycastHit *out_hit)
{
  SpatialShape shape;
  if (!s_round(a, b, radius, &shape)) return false;
  return s_query(&shape, (LDKRay){shape.center, direction}, max_distance,
      layer_mask, ignore_entity, S_QUERY_CAST, NULL, NULL, out_hit, false) != 0;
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
      layer_mask, ignore_entity, S_QUERY_CAST, NULL, NULL, out_hit, false) != 0;
}
