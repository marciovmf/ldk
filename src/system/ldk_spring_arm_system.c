#include <system/ldk_spring_arm_system.h>

#include <component/ldk_spring_arm.h>
#include <component/ldk_transform.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>
#include <ldk_spatial_query.h>

#include <math.h>

static bool s_entity_eq(LDKEntity a, LDKEntity b)
{
  return a.index == b.index && a.version == b.version;
}

static bool s_vec3_finite(Vec3 v)
{
  return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static bool s_quat_normalize(Quat q, Quat *out)
{
  float norm = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
  if (!isfinite(norm) || norm <= 1.0e-12f)
  {
    return false;
  }
  *out = quat_scale(q, 1.0f / sqrtf(norm));
  return true;
}

/* Compose orientations instead of decomposing a potentially sheared matrix.
 * Reject a target under the owner: following it would create feedback. */
static bool s_world_rotation(LDKEntity entity, LDKEntity excluded, Quat *out)
{
  Quat rotation = quat_id();
  while (!x_handle_is_null(entity))
  {
    if (s_entity_eq(entity, excluded))
    {
      return false;
    }
    const LDKTransform *transform = ldk_ecs_component_get_const(
        entity, LDK_COMPONENT_TYPE_TRANSFORM);
    Quat local;
    if (!transform || !s_quat_normalize(transform->local_rotation, &local))
    {
      return false;
    }
    rotation = quat_mul(local, rotation);
    entity = transform->parent;
  }
  return s_quat_normalize(rotation, out);
}

static float s_damping_alpha(float rate, float dt)
{
  if (rate <= 0.0f)
  {
    return 1.0f;
  }
  return isfinite(dt) && dt > 0.0f ? -expm1f(-rate * dt) : 0.0f;
}

/* Probe the entire requested length each frame, even while recovering.
 * The hit distance already accounts for the sphere radius. */
static bool s_collision_length(const LDKSpringArmComponent *arm,
    LDKEntity target, Vec3 pivot, Quat rotation, bool continuing, float dt,
    float *length)
{
  u16 mask = (u16)arm->collision_layer_mask;
  if (!arm->collision_enabled || !mask || *length <= 0.0f)
  {
    return true;
  }
  if (!isfinite(arm->collision_radius) || arm->collision_radius <= 0.0f ||
      !isfinite(arm->collision_margin) || arm->collision_margin < 0.0f ||
      !isfinite(arm->collision_recovery_speed) ||
      arm->collision_recovery_speed < 0.0f)
  {
    return false;
  }

  Vec3 direction = quat_mul_vec3(rotation, vec3_make(0.0f, 0.0f, 1.0f));
  LDKSpatialRaycastHit hit;
  if (ldk_spatial_sphere_cast(pivot, arm->collision_radius, direction,
          *length, mask, target, &hit))
  {
    *length = fmaxf(0.0f, hit.hit.distance - arm->collision_margin);
  }

  /* Retract immediately. Only an obstruction can start recovery, so normal
   * zoom changes are unaffected when there is no collision history. */
  if (continuing && arm->runtime_shortened && *length > arm->runtime_length)
  {
    float alpha = s_damping_alpha(arm->collision_recovery_speed, dt);
    float gap = *length - arm->runtime_length;
    if (alpha < 1.0f && gap > STDXM_EPS * fmaxf(1.0f, *length))
    {
      *length = arm->runtime_length + gap * alpha;
    }
  }
  return true;
}

static bool s_spring_arm_update(LDKEntity entity, LDKSpringArmComponent *arm,
    float dt)
{
  if (!ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_SPRING_ARM) ||
      !ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_TRANSFORM))
  {
    return false;
  }
  const LDKTransform *owner = ldk_ecs_component_get_const(
      entity, LDK_COMPONENT_TYPE_TRANSFORM);
  if (!owner || !isfinite(arm->length) || !s_vec3_finite(arm->pivot_offset) ||
      !isfinite(arm->position_damping) || !isfinite(arm->rotation_damping))
  {
    return false;
  }
  LDKEntity parent = owner->parent;
  LDKEntity target = x_handle_is_null(arm->target) ? parent : arm->target;
  Quat target_rotation;
  Quat rotation;
  Mat4 target_world;
  if (x_handle_is_null(target) ||
      !s_world_rotation(target, entity, &target_rotation) ||
      !s_quat_normalize(arm->rotation, &rotation) ||
      !ldk_scenegraph_update_entity(target) ||
      !ldk_transform_get_world_matrix(target, &target_world))
  {
    return false;
  }
  Vec3 pivot = vec3_add(mat4_mul_point(target_world, (Vec3){0}),
      arm->pivot_offset);
  if (arm->inherit_target_rotation)
  {
    rotation = quat_mul(target_rotation, rotation);
  }
  bool continuing = arm->runtime_initialized &&
      s_entity_eq(target, arm->runtime_target);
  if (continuing)
  {
    pivot = vec3_lerp(arm->runtime_pivot, pivot,
        s_damping_alpha(arm->position_damping, dt));
    rotation = quat_slerp(arm->runtime_rotation, rotation,
        s_damping_alpha(arm->rotation_damping, dt));
  }
  if (!s_quat_normalize(rotation, &rotation))
  {
    return false;
  }

  /* LDK uses -Z as forward. Resolve the arm in world units before
   * converting the result to the owner's parent space. */
  float requested = fmaxf(0.0f, arm->length);
  float length = requested;
  if (!s_vec3_finite(pivot) || !s_collision_length(arm, target, pivot,
          rotation, continuing, dt, &length))
  {
    return false;
  }
  Vec3 position = vec3_add(pivot,
      quat_mul_vec3(rotation, vec3_make(0.0f, 0.0f, length)));
  Quat local_rotation = rotation;
  if (!x_handle_is_null(parent))
  {
    Mat4 parent_world = target_world;
    Quat parent_rotation = target_rotation;
    if (!s_entity_eq(parent, target) &&
        (!s_world_rotation(parent, entity, &parent_rotation) ||
         !ldk_scenegraph_update_entity(parent) ||
         !ldk_transform_get_world_matrix(parent, &parent_world)))
    {
      return false;
    }
    bool ok = false;
    Mat4 inverse = mat4_inverse_full(parent_world, &ok);
    if (!ok)
    {
      return false;
    }
    position = mat4_mul_point(inverse, position);
    local_rotation = quat_mul(quat_unit_inverse(parent_rotation), rotation);
  }
  if (!s_vec3_finite(position) ||
      !s_quat_normalize(local_rotation, &local_rotation))
  {
    return false;
  }
  if (!ldk_transform_set_local_position(entity, position) ||
      !ldk_transform_set_local_rotation(entity, local_rotation) ||
      !ldk_scenegraph_update_entity(entity))
  {
    return false;
  }
  arm->runtime_initialized = true;
  arm->runtime_target = target;
  arm->runtime_pivot = pivot;
  arm->runtime_rotation = rotation;
  arm->runtime_length = length;
  arm->runtime_shortened = length < requested;
  return true;
}

void ldk_spring_arm_system_update(
    void *data, const LDKEntityGroup *group, float dt)
{
  (void)data;
  if (!group)
  {
    return;
  }
  for (u32 i = 0u; i < group->count; ++i)
  {
    LDKEntity entity = group->entities[i];
    LDKSpringArmComponent *arm = ldk_ecs_component_get(
        entity, LDK_COMPONENT_TYPE_SPRING_ARM);
    if (arm && !s_spring_arm_update(entity, arm, dt))
    {
      arm->runtime_initialized = false;
    }
  }
}
