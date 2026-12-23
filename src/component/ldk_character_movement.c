#include <component/ldk_character_movement.h>
#include <component/ldk_collider.h>
#include <component/ldk_transform.h>
#include <module/ldk_ecs.h>
#include <math.h>
#include <string.h>

LDKCharacterMovement ldk_character_movement_make_default(void)
{
  LDKCharacterMovement c = {0};
  c.speed = 4.0f;
  c.acceleration = 20.0f;
  c.rotation_speed = 720.0f;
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

static LDKCharacterMovement *s_movement(LDKEntity entity)
{
  if (!ldk_ecs_component_is_enabled(
          entity, LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT) ||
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
  return ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT);
}

static bool s_finite(Vec3 v)
{
  return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

void ldk_character_decoration_blocker_initialize(void *blocker)
{
  *(LDKCharacterDecorationBlocker *)blocker =
      (LDKCharacterDecorationBlocker){.radius = 0.3f, .height = 2.0f};
}

bool ldk_character_movement_set_direction(LDKEntity entity, Vec3 direction)
{
  LDKCharacterMovement *c = s_movement(entity);
  if (!c || !s_finite(direction)) return false;
  direction.y = 0;
  float length = hypotf(direction.x, direction.z);
  if (!isfinite(length)) return false;
  if (length > 1.0f) direction = vec3_div(direction, length);
  c->input_direction = direction;
  c->use_input_direction = true;
  return true;
}

bool ldk_character_movement_set_blocker(LDKEntity entity,
    const char *layer_name, float radius, float height,
    LDKCharacterBlockerResponse response)
{
  LDKCharacterMovement *c = s_movement(entity);
  if (!c || !layer_name || !*layer_name ||
      strlen(layer_name) >= sizeof(((XSmallstr *)0)->buf) ||
      !isfinite(radius) || radius < 0 || !isfinite(height) ||
      (radius > 0 && height <= 0) || (response != LDK_CHARACTER_BLOCKER_SLIDE &&
      response != LDK_CHARACTER_BLOCKER_BLOCK)) return false;
  u32 count = c->blocker_decorations ? x_array_count(c->blocker_decorations) : 0;
  for (u32 i = 0; i < count; ++i)
  {
    LDKCharacterDecorationBlocker *item = x_array_get(c->blocker_decorations, i);
    if (strcmp(item->layer_name.buf, layer_name)) continue;
    if (radius == 0)
    {
      x_array_delete_at(c->blocker_decorations, i);
    }
    else
    {
      item->radius = radius;
      item->height = height;
      item->response = response;
    }
    return true;
  }
  if (radius == 0) return true;
  if (count >= 32) return false;
  if (!c->blocker_decorations)
    c->blocker_decorations = x_array_LDKCharacterDecorationBlocker_create(4);
  if (!c->blocker_decorations) return false;
  LDKCharacterDecorationBlocker item = {.radius = radius, .height = height,
      .response = response};
  memcpy(item.layer_name.buf, layer_name, strlen(layer_name) + 1);
  item.layer_name.length = strlen(layer_name);
  return x_array_LDKCharacterDecorationBlocker_add_ptr(c->blocker_decorations,
      &item) == XARRAY_OK;
}

bool ldk_character_movement_move(LDKEntity entity, Vec3 displacement)
{
  LDKCharacterMovement *c = s_movement(entity);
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

bool ldk_character_movement_jump(LDKEntity entity, float speed)
{
  LDKCharacterMovement *c = s_movement(entity);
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

bool ldk_character_movement_set_velocity(LDKEntity entity, Vec3 velocity)
{
  LDKCharacterMovement *c = s_movement(entity);
  if (!c || !s_finite(velocity))
  {
    return false;
  }
  c->velocity = velocity;
  c->use_input_direction = false;
  return true;
}

Vec3 ldk_character_movement_get_velocity(LDKEntity entity)
{
  const LDKCharacterMovement *c = s_movement(entity);
  return c ? c->velocity : (Vec3){0};
}

Vec3 ldk_character_movement_get_displacement(LDKEntity entity)
{
  const LDKCharacterMovement *c = s_movement(entity);
  return c ? c->actual_displacement : (Vec3){0};
}

bool ldk_character_movement_is_grounded(LDKEntity entity)
{
  const LDKCharacterMovement *c = s_movement(entity);
  return c ? c->is_grounded : false;
}

bool ldk_character_movement_is_on_wall(LDKEntity entity)
{
  const LDKCharacterMovement *c = s_movement(entity);
  return c ? c->is_on_wall : false;
}

bool ldk_character_movement_is_on_ceiling(LDKEntity entity)
{
  const LDKCharacterMovement *c = s_movement(entity);
  return c ? c->is_on_ceiling : false;
}

Vec3 ldk_character_movement_get_ground_normal(LDKEntity entity)
{
  const LDKCharacterMovement *c = s_movement(entity);
  return c ? c->ground_normal : (Vec3){0};
}

LDKEntity ldk_character_movement_get_ground_entity(LDKEntity entity)
{
  const LDKCharacterMovement *c = s_movement(entity);
  return c ? c->ground_entity : x_handle_null();
}

u64 ldk_character_movement_get_blocking_decoration_layer(LDKEntity entity)
{
  const LDKCharacterMovement *c = s_movement(entity);
  return c ? c->blocking_decoration_layer_id : 0;
}

float ldk_character_movement_get_slope_angle(LDKEntity entity)
{
  const LDKCharacterMovement *c = s_movement(entity);
  return c ? c->slope_angle : 0.0f;
}

/* Legacy functions are intentionally thin adapters: no input controller
 * component is required and there is only one movement implementation. */
bool ldk_character_controller_move(LDKEntity entity, Vec3 displacement)
{
  return ldk_character_movement_move(entity, displacement);
}

bool ldk_character_controller_jump(LDKEntity entity, float speed)
{
  return ldk_character_movement_jump(entity, speed);
}

bool ldk_character_controller_set_velocity(LDKEntity entity, Vec3 velocity)
{
  return ldk_character_movement_set_velocity(entity, velocity);
}

Vec3 ldk_character_controller_get_velocity(LDKEntity entity)
{
  return ldk_character_movement_get_velocity(entity);
}

Vec3 ldk_character_controller_get_displacement(LDKEntity entity)
{
  return ldk_character_movement_get_displacement(entity);
}

bool ldk_character_controller_is_grounded(LDKEntity entity)
{
  return ldk_character_movement_is_grounded(entity);
}

bool ldk_character_controller_is_on_wall(LDKEntity entity)
{
  return ldk_character_movement_is_on_wall(entity);
}

bool ldk_character_controller_is_on_ceiling(LDKEntity entity)
{
  return ldk_character_movement_is_on_ceiling(entity);
}

Vec3 ldk_character_controller_get_ground_normal(LDKEntity entity)
{
  return ldk_character_movement_get_ground_normal(entity);
}

LDKEntity ldk_character_controller_get_ground_entity(LDKEntity entity)
{
  return ldk_character_movement_get_ground_entity(entity);
}

float ldk_character_controller_get_slope_angle(LDKEntity entity)
{
  return ldk_character_movement_get_slope_angle(entity);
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
  LDKCharacterMovement c = initial_value ?
      *(const LDKCharacterMovement *)initial_value :
      ldk_character_movement_make_default();
  XArray_LDKCharacterDecorationBlocker *source = c.blocker_decorations;
  c.blocker_decorations = x_array_LDKCharacterDecorationBlocker_create(
      source ? x_array_count(source) : 0);
  if (!c.blocker_decorations) return false;
  for (u32 i = 0; source && i < x_array_count(source); ++i)
  {
    if (i >= 32 || x_array_LDKCharacterDecorationBlocker_add_ptr(
        c.blocker_decorations, x_array_get(source, i)) != XARRAY_OK)
    {
      x_array_destroy(c.blocker_decorations);
      return false;
    }
  }
  c.input_direction = (Vec3){0};
  c.use_input_direction = false;
  c.blocking_decoration_layer_id = 0;
  c.velocity = (Vec3){0};
  c.pending_displacement = (Vec3){0};
  c.actual_displacement = (Vec3){0};
  c.is_grounded = c.is_on_wall = c.is_on_ceiling = false;
  c.ground_normal = (Vec3){0};
  c.ground_entity = x_handle_null();
  c.slope_angle = 0.0f;
  c.reported_invalid_shape = false;
  *(LDKCharacterMovement *)component = c;
  return true;
}

static void s_destroy(LDKEntityRegistry *entities,
    LDKComponentRegistry *components, LDKEntity entity, void *component,
    u32 index, void *user)
{
  (void)entities; (void)components; (void)entity; (void)index; (void)user;
  LDKCharacterMovement *c = component;
  if (c && c->blocker_decorations)
  {
    x_array_destroy(c->blocker_decorations);
    c->blocker_decorations = NULL;
  }
}

LDKComponentDesc ldk_character_movement_component_desc(u32 capacity)
{
  static const u32 required[] = {
      LDK_COMPONENT_TYPE_TRANSFORM, LDK_COMPONENT_TYPE_COLLIDER};
  LDKComponentDesc desc = {0};
  desc.name = "CharacterMovement";
  desc.type = LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT;
  desc.entry_size = sizeof(LDKCharacterMovement);
  desc.initial_capacity = capacity;
  desc.required_components = required;
  desc.required_component_count = 2u;
  desc.attach = s_attach;
  desc.destroy = s_destroy;
  return desc;
}
#endif
