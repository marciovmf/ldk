#include <ldk_raycast.h>
#include <float.h>
#include <math.h>

#define LDK_RAYCAST_EPSILON 0.000001f

bool ldk_ray_make(Vec3 origin, Vec3 direction, LDKRay *out_ray)
{
  double length = sqrt((double)direction.x * direction.x +
      (double)direction.y * direction.y + (double)direction.z * direction.z);
  if (!out_ray || !isfinite(origin.x) || !isfinite(origin.y) ||
      !isfinite(origin.z) || !isfinite(length) ||
      length <= LDK_RAYCAST_EPSILON)
  {
    return false;
  }

  out_ray->origin = origin;
  out_ray->direction = (Vec3){(float)(direction.x / length),
      (float)(direction.y / length), (float)(direction.z / length)};
  return true;
}

Vec3 ldk_ray_at(LDKRay ray, float distance)
{
  return vec3_add(ray.origin, vec3_mul(ray.direction, distance));
}

bool ldk_ray_transform(LDKRay ray, Mat4 transform, LDKRay *out_ray)
{
  Vec3 origin;
  Vec3 direction;

  if (out_ray == NULL)
  {
    return false;
  }

  origin = mat4_mul_point(transform, ray.origin);
  direction = mat4_mul_dir(transform, ray.direction);
  return ldk_ray_make(origin, direction, out_ray);
}

bool ldk_raycast_plane(LDKRay ray, Vec3 plane_point,
    Vec3 plane_normal, LDKRaycastHit *out_hit)
{
  Vec3 normal;
  float denominator;
  float distance;

  if (vec3_len2(plane_normal) <=
      LDK_RAYCAST_EPSILON * LDK_RAYCAST_EPSILON)
  {
    return false;
  }

  normal = vec3_norm(plane_normal);
  denominator = vec3_dot(ray.direction, normal);

  if (fabsf(denominator) <= LDK_RAYCAST_EPSILON)
  {
    return false;
  }

  distance =
      vec3_dot(vec3_sub(plane_point, ray.origin), normal) / denominator;

  if (distance < 0.0f)
  {
    return false;
  }

  if (out_hit != NULL)
  {
    out_hit->position = ldk_ray_at(ray, distance);
    out_hit->normal = normal;
    out_hit->distance = distance;
    out_hit->triangle_index = UINT32_MAX;
  }

  return true;
}

bool ldk_raycast_triangle(LDKRay ray, Vec3 a, Vec3 b, Vec3 c,
    LDKRaycastHit *out_hit)
{
  Vec3 edge_ab = vec3_sub(b, a);
  Vec3 edge_ac = vec3_sub(c, a);
  Vec3 p = vec3_cross(ray.direction, edge_ac);
  float determinant = vec3_dot(edge_ab, p);

  if (fabsf(determinant) <= LDK_RAYCAST_EPSILON)
  {
    return false;
  }

  float inverse_determinant = 1.0f / determinant;
  Vec3 origin_to_a = vec3_sub(ray.origin, a);
  float u = vec3_dot(origin_to_a, p) * inverse_determinant;

  if (u < 0.0f || u > 1.0f)
  {
    return false;
  }

  Vec3 q = vec3_cross(origin_to_a, edge_ab);
  float v = vec3_dot(ray.direction, q) * inverse_determinant;

  if (v < 0.0f || u + v > 1.0f)
  {
    return false;
  }

  float distance = vec3_dot(edge_ac, q) * inverse_determinant;
  if (distance < 0.0f)
  {
    return false;
  }

  if (out_hit != NULL)
  {
    Vec3 normal = vec3_cross(edge_ab, edge_ac);

    out_hit->position = ldk_ray_at(ray, distance);
    out_hit->normal = vec3_norm(normal);
    out_hit->distance = distance;
    out_hit->triangle_index = 0;
  }

  return true;
}

bool ldk_raycast_mesh(
    LDKRay ray, const LDKMeshData *mesh, LDKRaycastHit *out_hit)
{
  bool has_hit = false;
  LDKRaycastHit nearest_hit = {0};
  float nearest_distance = FLT_MAX;

  if (mesh == NULL ||
      mesh->vertices == NULL ||
      mesh->indices == NULL ||
      mesh->vertex_count == 0 ||
      mesh->index_count < 3)
  {
    return false;
  }

  for (u32 index = 0; index + 2 < mesh->index_count; index += 3)
  {
    u32 ia = mesh->indices[index];
    u32 ib = mesh->indices[index + 1];
    u32 ic = mesh->indices[index + 2];
    LDKRaycastHit hit;

    if (ia >= mesh->vertex_count ||
        ib >= mesh->vertex_count ||
        ic >= mesh->vertex_count)
    {
      continue;
    }

    if (!ldk_raycast_triangle(ray,
            mesh->vertices[ia].position,
            mesh->vertices[ib].position,
            mesh->vertices[ic].position,
            &hit))
    {
      continue;
    }

    if (hit.distance < nearest_distance)
    {
      nearest_distance = hit.distance;
      nearest_hit = hit;
      nearest_hit.triangle_index = index / 3u;
      has_hit = true;
    }
  }

  if (has_hit && out_hit != NULL)
  {
    *out_hit = nearest_hit;
  }

  return has_hit;
}

bool ldk_raycast_mesh_transformed(LDKRay ray,
    const LDKMeshData *mesh, Mat4 mesh_world, LDKRaycastHit *out_hit)
{
  bool has_hit = false;
  LDKRaycastHit nearest_hit = {0};
  float nearest_distance = FLT_MAX;

  if (mesh == NULL ||
      mesh->vertices == NULL ||
      mesh->indices == NULL ||
      mesh->vertex_count == 0 ||
      mesh->index_count < 3)
  {
    return false;
  }

  for (u32 index = 0; index + 2 < mesh->index_count; index += 3)
  {
    u32 ia = mesh->indices[index];
    u32 ib = mesh->indices[index + 1];
    u32 ic = mesh->indices[index + 2];
    LDKRaycastHit hit;

    if (ia >= mesh->vertex_count ||
        ib >= mesh->vertex_count ||
        ic >= mesh->vertex_count)
    {
      continue;
    }

    Vec3 a = mat4_mul_point(mesh_world, mesh->vertices[ia].position);
    Vec3 b = mat4_mul_point(mesh_world, mesh->vertices[ib].position);
    Vec3 c = mat4_mul_point(mesh_world, mesh->vertices[ic].position);

    if (!ldk_raycast_triangle(ray, a, b, c, &hit))
    {
      continue;
    }

    if (hit.distance < nearest_distance)
    {
      nearest_distance = hit.distance;
      nearest_hit = hit;
      nearest_hit.triangle_index = index / 3u;
      has_hit = true;
    }
  }

  if (has_hit && out_hit != NULL)
  {
    *out_hit = nearest_hit;
  }

  return has_hit;
}

static bool s_vec3_finite(Vec3 v)
{
  return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static double s_dot(Vec3 a, Vec3 b)
{
  return (double)a.x * b.x + (double)a.y * b.y + (double)a.z * b.z;
}

static bool s_primitive_hit(LDKRay ray, double distance, Vec3 normal,
    LDKRaycastHit *out_hit)
{
  if (!isfinite(distance) || distance < 0.0 || distance > FLT_MAX)
  {
    return false;
  }

  double length = sqrt(s_dot(normal, normal));
  if (!isfinite(length) || length <= 0.0)
  {
    return false;
  }

  LDKRaycastHit hit = {
      .position = ldk_ray_at(ray, (float)distance),
      .normal = {(float)(normal.x / length), (float)(normal.y / length),
          (float)(normal.z / length)},
      .distance = (float)distance,
      .triangle_index = UINT32_MAX};
  if (!s_vec3_finite(hit.position) || !s_vec3_finite(hit.normal))
  {
    return false;
  }
  if (out_hit)
  {
    *out_hit = hit;
  }
  return true;
}

/* Solve a*t*t + 2*b*t + c = 0. Roots are sorted. */
static bool s_quadratic_roots(double a, double b, double c, double roots[2])
{
  if (!(a > 0.0))
  {
    return false;
  }
  double discriminant = b * b - a * c;
  if (!isfinite(discriminant) || discriminant < 0.0)
  {
    return false;
  }
  double q = -b - copysign(sqrt(discriminant), b);
  double t0 = q / a;
  double t1 = q != 0.0 ? c / q : t0;
  roots[0] = fmin(t0, t1);
  roots[1] = fmax(t0, t1);
  return true;
}

static bool s_sphere_roots(LDKRay ray, Vec3 center, float radius,
    double roots[2])
{
  Vec3 offset = vec3_sub(ray.origin, center);
  return s_quadratic_roots(s_dot(ray.direction, ray.direction),
      s_dot(offset, ray.direction),
      s_dot(offset, offset) - (double)radius * radius, roots);
}

bool ldk_raycast_sphere(LDKRay ray, Vec3 center, float radius,
    LDKRaycastHit *out_hit)
{
  double roots[2];
  if (!s_vec3_finite(center) || !isfinite(radius) || radius <= 0.0f ||
      !ldk_ray_make(ray.origin, ray.direction, &ray) || !s_sphere_roots(ray, center, radius, roots))
  {
    return false;
  }

  double distance = roots[0] >= 0.0 ? roots[0] : roots[1];
  if (distance < 0.0 || distance > FLT_MAX)
  {
    return false;
  }
  Vec3 normal = {
      (float)((double)ray.origin.x - center.x + ray.direction.x * distance),
      (float)((double)ray.origin.y - center.y + ray.direction.y * distance),
      (float)((double)ray.origin.z - center.z + ray.direction.z * distance)};
  return s_primitive_hit(ray, distance, normal, out_hit);
}

bool ldk_raycast_aabb(LDKRay ray, Vec3 min, Vec3 max,
    LDKRaycastHit *out_hit)
{
  if (!s_vec3_finite(min) || !s_vec3_finite(max) ||
      min.x > max.x || min.y > max.y || min.z > max.z ||
      !ldk_ray_make(ray.origin, ray.direction, &ray))
  {
    return false;
  }

  const float lo[] = {min.x, min.y, min.z};
  const float hi[] = {max.x, max.y, max.z};
  const float o[] = {ray.origin.x, ray.origin.y, ray.origin.z};
  const float d[] = {ray.direction.x, ray.direction.y, ray.direction.z};
  const Vec3 axes[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  double entry = -DBL_MAX;
  double exit = DBL_MAX;
  Vec3 entry_normal = {0}, exit_normal = {0};

  for (u32 i = 0; i < 3; ++i)
  {
    if (d[i] == 0.0f)
    {
      if (o[i] < lo[i] || o[i] > hi[i])
      {
        return false;
      }
      continue;
    }
    double t0 = ((double)lo[i] - o[i]) / d[i];
    double t1 = ((double)hi[i] - o[i]) / d[i];
    Vec3 n0 = vec3_mul(axes[i], -1.0f), n1 = axes[i];
    if (t0 > t1)
    {
      double tmp = t0;
      t0 = t1;
      t1 = tmp;
      n0 = axes[i];
      n1 = vec3_mul(axes[i], -1.0f);
    }
    if (t0 > entry)
    {
      entry = t0;
      entry_normal = n0;
    }
    if (t1 < exit)
    {
      exit = t1;
      exit_normal = n1;
    }
    if (entry > exit)
    {
      return false;
    }
  }

  return entry >= 0.0
      ? s_primitive_hit(ray, entry, entry_normal, out_hit)
      : s_primitive_hit(ray, exit, exit_normal, out_hit);
}

bool ldk_raycast_capsule(LDKRay ray, Vec3 a, Vec3 b, float radius,
    LDKRaycastHit *out_hit)
{
  if (!s_vec3_finite(a) || !s_vec3_finite(b) ||
      !isfinite(radius) || radius <= 0.0f || !ldk_ray_make(ray.origin, ray.direction, &ray))
  {
    return false;
  }

  Vec3 ab = vec3_sub(b, a);
  double length = sqrt(s_dot(ab, ab));
  if (!isfinite(length))
  {
    return false;
  }
  if (length == 0.0)
  {
    return ldk_raycast_sphere(ray, a, radius, out_hit);
  }
  Vec3 axis = {(float)(ab.x / length), (float)(ab.y / length),
      (float)(ab.z / length)};
  Vec3 offset = vec3_sub(ray.origin, a);
  double along_origin = s_dot(offset, axis);
  double along_dir = s_dot(ray.direction, axis);
  Vec3 radial_origin = vec3_sub(offset, vec3_mul(axis, (float)along_origin));
  Vec3 radial_dir =
      vec3_sub(ray.direction, vec3_mul(axis, (float)along_dir));
  double nearest = DBL_MAX;
  Vec3 normal = {0};
  double roots[2];

  /* Cylindrical portion, excluding the infinite cylinder beyond either cap. */
  if (s_quadratic_roots(s_dot(radial_dir, radial_dir),
          s_dot(radial_origin, radial_dir),
          s_dot(radial_origin, radial_origin) - (double)radius * radius,
          roots))
  {
    for (u32 i = 0; i < 2; ++i)
    {
      double t = roots[i];
      double axial = along_origin + t * along_dir;
      if (t >= 0.0 && t <= FLT_MAX && t < nearest &&
          axial >= 0.0 && axial <= length)
      {
        nearest = t;
        normal = vec3_add(radial_origin, vec3_mul(radial_dir, (float)t));
      }
    }
  }

  /* Only the external hemispheres are surfaces of the capsule. */
  for (u32 cap = 0; cap < 2; ++cap)
  {
    Vec3 center = cap == 0 ? a : b;
    if (!s_sphere_roots(ray, center, radius, roots))
    {
      continue;
    }
    for (u32 i = 0; i < 2; ++i)
    {
      double t = roots[i];
      double axial = along_origin + t * along_dir;
      if (t >= 0.0 && t <= FLT_MAX && t < nearest &&
          (cap == 0 ? axial <= 0.0 : axial >= length))
      {
        nearest = t;
        normal = vec3_sub(ldk_ray_at(ray, (float)t), center);
      }
    }
  }

  return s_primitive_hit(ray, nearest, normal, out_hit);
}

/* Invert the linear part without the absolute determinant cutoff rejecting
 * otherwise well-conditioned uniformly small colliders. Normalize columns
 * before using STDX's full inverse; unlike inverse_affine this handles shear. */
static bool s_local_ray(LDKRay ray, Mat4 world, LDKRay *local,
    Mat4 *inverse, double *distance_scale)
{
  for (u32 i = 0; i < 16; ++i)
  {
    if (!isfinite(world.m[i]))
    {
      return false;
    }
  }
  if (world.m[3] != 0.0f || world.m[7] != 0.0f ||
      world.m[11] != 0.0f || world.m[15] != 1.0f)
  {
    return false;
  }

  Mat4 linear = world;
  linear.m[12] = linear.m[13] = linear.m[14] = 0.0f;
  float scales[3];
  for (u32 col = 0; col < 3; ++col)
  {
    float *v = &linear.m[col * 4];
    scales[col] = fmaxf(fabsf(v[0]), fmaxf(fabsf(v[1]), fabsf(v[2])));
    if (scales[col] == 0.0f)
    {
      return false;
    }
    for (u32 row = 0; row < 3; ++row)
    {
      v[row] /= scales[col];
    }
  }
  bool ok;
  *inverse = mat4_inverse_full(linear, &ok);
  if (!ok)
  {
    return false;
  }
  for (u32 row = 0; row < 3; ++row)
  {
    for (u32 col = 0; col < 3; ++col)
    {
      inverse->m[col * 4 + row] /= scales[row];
      if (!isfinite(inverse->m[col * 4 + row]))
      {
        return false;
      }
    }
  }

  Vec3 translation = {world.m[12], world.m[13], world.m[14]};
  local->origin = mat4_mul_dir(*inverse, vec3_sub(ray.origin, translation));
  Vec3 direction = mat4_mul_dir(*inverse, ray.direction);
  *distance_scale = sqrt(s_dot(direction, direction));
  if (!s_vec3_finite(local->origin) ||
      !isfinite(*distance_scale) || *distance_scale <= 0.0)
  {
    return false;
  }
  local->direction = (Vec3){(float)(direction.x / *distance_scale),
      (float)(direction.y / *distance_scale),
      (float)(direction.z / *distance_scale)};
  return true;
}

static bool s_world_hit(LDKRay ray, LDKRaycastHit local, Mat4 inverse,
    double distance_scale, LDKRaycastHit *out_hit)
{
  Vec3 normal = mat4_mul_dir(mat4_transpose(inverse), local.normal);
  return s_primitive_hit(ray, local.distance / distance_scale, normal, out_hit);
}

bool ldk_raycast_obb(LDKRay ray, Vec3 half_extents, Mat4 box_world,
    LDKRaycastHit *out_hit)
{
  LDKRay local;
  Mat4 inverse;
  double scale;
  LDKRaycastHit hit;
  return ldk_ray_make(ray.origin, ray.direction, &ray) &&
      s_local_ray(ray, box_world, &local, &inverse, &scale) &&
      ldk_raycast_aabb(local, vec3_mul(half_extents, -1.0f), half_extents,
          &hit) &&
      s_world_hit(ray, hit, inverse, scale, out_hit);
}

bool ldk_raycast_sphere_transformed(LDKRay ray, float radius,
    Mat4 sphere_world, LDKRaycastHit *out_hit)
{
  LDKRay local;
  Mat4 inverse;
  double scale;
  LDKRaycastHit hit;
  return ldk_ray_make(ray.origin, ray.direction, &ray) &&
      s_local_ray(ray, sphere_world, &local, &inverse, &scale) &&
      ldk_raycast_sphere(local, (Vec3){0}, radius, &hit) &&
      s_world_hit(ray, hit, inverse, scale, out_hit);
}

bool ldk_raycast_capsule_transformed(LDKRay ray, Vec3 a, Vec3 b,
    float radius, Mat4 capsule_world, LDKRaycastHit *out_hit)
{
  LDKRay local;
  Mat4 inverse;
  double scale;
  LDKRaycastHit hit;
  return ldk_ray_make(ray.origin, ray.direction, &ray) &&
      s_local_ray(ray, capsule_world, &local, &inverse, &scale) &&
      ldk_raycast_capsule(local, a, b, radius, &hit) &&
      s_world_hit(ray, hit, inverse, scale, out_hit);
}
