#include <component/ldk_character_controller.h>
#include <component/ldk_collider.h>
#include <component/ldk_transform.h>
#include <module/ldk_ecs.h>
#include <math.h>

LDKCharacterController ldk_character_controller_make_default(void)
{
  LDKCharacterController c = {0};
  c.collision_layer_mask = LDK_LAYER_MASK_ALL;
  c.collision_margin = 0.01f;
  c.max_step_height = 0.3f;
  c.use_gravity = true;
  c.gravity_scale = 1.0f;
  c.terminal_velocity = 50.0f;
  c.ground_detection_distance = 0.05f;
  c.snap_to_ground = true;
  c.ground_snap_distance = 0.2f;
  c.max_slope_angle = 45.0f;
  c.slide_on_steep_slopes = true;
  c.ground_entity = x_handle_null();
  return c;
}

static LDKCharacterController *s_controller(LDKEntity entity)
{
  if (!ldk_ecs_component_is_enabled(
          entity, LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER) ||
      !ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_COLLIDER) ||
      !ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_TRANSFORM))
  {
    return NULL;
  }
  const LDKCollider *collider = ldk_ecs_component_get_const(
      entity, LDK_COMPONENT_TYPE_COLLIDER);
  if (!ldk_collider_is_valid(collider) ||
      (collider->shape != LDK_COLLIDER_SHAPE_SPHERE &&
          collider->shape != LDK_COLLIDER_SHAPE_CAPSULE))
  {
    return NULL;
  }
  return ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER);
}

static bool s_finite(Vec3 v)
{
  return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

bool ldk_character_controller_move(LDKEntity entity, Vec3 displacement)
{
  LDKCharacterController *c = s_controller(entity);
  if (!c)
  {
    return false;
  }
  Vec3 sum = vec3_add(c->pending_displacement, displacement);
  if (!s_finite(sum))
  {
    return false;
  }
  c->pending_displacement = sum;
  return true;
}

bool ldk_character_controller_jump(LDKEntity entity, float speed)
{
  LDKCharacterController *c = s_controller(entity);
  if (!c || !c->is_grounded || !isfinite(speed) || speed <= 0.0f)
  {
    return false;
  }
  c->velocity.y = speed;
  c->is_grounded = false;
  c->ground_entity = x_handle_null();
  c->ground_normal = (Vec3){0};
  c->slope_angle = 0.0f;
  return true;
}

bool ldk_character_controller_set_velocity(LDKEntity entity, Vec3 velocity)
{
  LDKCharacterController *c = s_controller(entity);
  if (!c || !s_finite(velocity))
  {
    return false;
  }
  c->velocity = velocity;
  return true;
}

Vec3 ldk_character_controller_get_velocity(LDKEntity entity)
{
  const LDKCharacterController *c = s_controller(entity);
  return c ? c->velocity : (Vec3){0};
}

Vec3 ldk_character_controller_get_displacement(LDKEntity entity)
{
  const LDKCharacterController *c = s_controller(entity);
  return c ? c->actual_displacement : (Vec3){0};
}

bool ldk_character_controller_is_grounded(LDKEntity entity)
{
  const LDKCharacterController *c = s_controller(entity);
  return c ? c->is_grounded : false;
}

bool ldk_character_controller_is_on_wall(LDKEntity entity)
{
  const LDKCharacterController *c = s_controller(entity);
  return c ? c->is_on_wall : false;
}

bool ldk_character_controller_is_on_ceiling(LDKEntity entity)
{
  const LDKCharacterController *c = s_controller(entity);
  return c ? c->is_on_ceiling : false;
}

Vec3 ldk_character_controller_get_ground_normal(LDKEntity entity)
{
  const LDKCharacterController *c = s_controller(entity);
  return c ? c->ground_normal : (Vec3){0};
}

LDKEntity ldk_character_controller_get_ground_entity(LDKEntity entity)
{
  const LDKCharacterController *c = s_controller(entity);
  return c ? c->ground_entity : x_handle_null();
}

float ldk_character_controller_get_slope_angle(LDKEntity entity)
{
  const LDKCharacterController *c = s_controller(entity);
  return c ? c->slope_angle : 0.0f;
}

#ifdef LDK_ENGINE
static bool s_attach(LDKEntityRegistry *entities,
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
  LDKCharacterController c = initial_value ?
      *(const LDKCharacterController *)initial_value :
      ldk_character_controller_make_default();
  c.velocity = (Vec3){0};
  c.pending_displacement = (Vec3){0};
  c.actual_displacement = (Vec3){0};
  c.is_grounded = c.is_on_wall = c.is_on_ceiling = false;
  c.ground_normal = (Vec3){0};
  c.ground_entity = x_handle_null();
  c.slope_angle = 0.0f;
  c.reported_invalid_shape = false;
  *(LDKCharacterController *)component = c;
  return true;
}

LDKComponentDesc ldk_character_controller_component_desc(u32 capacity)
{
  static const u32 required[] = {
      LDK_COMPONENT_TYPE_TRANSFORM, LDK_COMPONENT_TYPE_COLLIDER};
  LDKComponentDesc desc = {0};
  desc.name = "CharacterController";
  desc.type = LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER;
  desc.entry_size = sizeof(LDKCharacterController);
  desc.initial_capacity = capacity;
  desc.required_components = required;
  desc.required_component_count = 2u;
  desc.attach = s_attach;
  return desc;
}
#endif
