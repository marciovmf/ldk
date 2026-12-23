#include <component/ldk_spring_arm.h>
#include <component/ldk_transform.h>
#include <module/ldk_ecs.h>

#include <math.h>

LDKSpringArmComponent ldk_spring_arm_component_make_default(void)
{
  LDKSpringArmComponent arm = {0};
  arm.target = x_handle_null();
  arm.length = 5.0f;
  arm.rotation = quat_id();
  arm.collision_enabled = false;
  arm.collision_radius = 0.2f;
  arm.collision_layer_mask = LDK_LAYER_MASK_ALL;
  arm.collision_margin = 0.05f;
  arm.collision_recovery_speed = 10.0f;
  arm.runtime_target = x_handle_null();
  arm.runtime_rotation = quat_id();
  return arm;
}

bool ldk_spring_arm_set_orbit(LDKEntity entity, float yaw, float pitch)
{
  LDKSpringArmComponent *arm = ldk_ecs_component_get(
      entity, LDK_COMPONENT_TYPE_SPRING_ARM);
  if (!arm || !isfinite(yaw) || !isfinite(pitch))
  {
    return false;
  }
  arm->rotation = quat_norm(quat_mul(
      quat_axis_angle(vec3_make(0.0f, 1.0f, 0.0f), yaw),
      quat_axis_angle(vec3_make(1.0f, 0.0f, 0.0f), pitch)));
  return true;
}

bool ldk_spring_arm_orbit_step(LDKEntity entity, i32 steps)
{
  LDKSpringArmComponent *arm = ldk_ecs_component_get(
      entity, LDK_COMPONENT_TYPE_SPRING_ARM);
  if (!arm || !isfinite(arm->orbit_step) || arm->orbit_step <= 0.0f)
    return false;
  float yaw = (float)remainder((double)steps * arm->orbit_step, 360.0);
  arm->rotation = quat_norm(quat_mul(
      quat_axis_angle((Vec3){0,1,0}, deg_to_rad(yaw)), arm->rotation));
  return true;
}

bool ldk_spring_arm_reset(LDKEntity entity)
{
  LDKSpringArmComponent *arm = ldk_ecs_component_get(
      entity, LDK_COMPONENT_TYPE_SPRING_ARM);
  if (!arm)
  {
    return false;
  }
  arm->runtime_initialized = false;
  return true;
}

#ifdef LDK_ENGINE
static bool s_spring_arm_attach(LDKEntityRegistry *entities,
    LDKComponentRegistry *components, LDKEntity entity, void *component,
    u32 index, const void *initial_value, void *user)
{
  (void)entities;
  (void)components;
  (void)entity;
  (void)index;
  (void)user;
  LDKSpringArmComponent *arm = component;
  if (!arm)
  {
    return false;
  }
  *arm = initial_value ? *(const LDKSpringArmComponent *)initial_value :
      ldk_spring_arm_component_make_default();
  arm->runtime_initialized = false;
  arm->runtime_target = x_handle_null();
  arm->runtime_pivot = (Vec3){0};
  arm->runtime_rotation = quat_id();
  arm->runtime_length = 0.0f;
  arm->runtime_shortened = false;
  return true;
}

LDKComponentDesc ldk_spring_arm_component_desc(u32 initial_capacity)
{
  static const u32 required_components[] = {LDK_COMPONENT_TYPE_TRANSFORM};
  LDKComponentDesc desc = {0};
  desc.name = "SpringArmComponent";
  desc.type = LDK_COMPONENT_TYPE_SPRING_ARM;
  desc.entry_size = sizeof(LDKSpringArmComponent);
  desc.initial_capacity = initial_capacity;
  desc.required_components = required_components;
  desc.required_component_count = 1u;
  desc.attach = s_spring_arm_attach;
  return desc;
}
#endif
