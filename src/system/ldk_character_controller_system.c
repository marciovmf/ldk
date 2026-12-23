#include <system/ldk_character_controller_system.h>
#include <component/ldk_character_controller.h>
#include <component/ldk_transform.h>
#include <component/ldk_spring_arm.h>
#include <ldk_input_action.h>
#include <math.h>
#include <ldk.h>
#include <module/ldk_ecs.h>

int ldk_character_controller_system_initialize(void *data)
{
  (void)data;
  /* Reserved default action names. Games can instead supply their own
   * mapped actions (including mouse buttons and joystick slots). */
  const char *move = "LDK.Character.Move", *jump = "LDK.Character.Jump";
  bool ok = ldk_input_action_define(move, LDK_INPUT_ACTION_AXIS2D, false);
  ok = ldk_input_action_define(jump, LDK_INPUT_ACTION_DIGITAL, false) && ok;
  const u32 keys[] = {LDK_KEYCODE_A, LDK_KEYCODE_D, LDK_KEYCODE_W,
      LDK_KEYCODE_S, LDK_KEYCODE_LEFT, LDK_KEYCODE_RIGHT,
      LDK_KEYCODE_UP, LDK_KEYCODE_DOWN};
  const Vec2 scales[] = {{-1,0},{1,0},{0,-1},{0,1}};
  for (u32 i = 0; i < 8; ++i)
    ok = ldk_input_action_bind(move, (LDKInputBinding){
        .type = LDK_INPUT_BINDING_KEY, .code = keys[i],
        .scale = scales[i % 4]}) && ok;
  ok = ldk_input_action_bind(move, (LDKInputBinding){
      .type = LDK_INPUT_BINDING_JOYSTICK_STICK, .code = LDK_JOYSTICK_AXIS_LX,
      .scale = {1,-1}, .dead_zone = 0.2f}) && ok;
  ok = ldk_input_action_bind(jump, (LDKInputBinding){
      .type = LDK_INPUT_BINDING_KEY, .code = LDK_KEYCODE_SPACE}) && ok;
  ok = ldk_input_action_bind(jump, (LDKInputBinding){
      .type = LDK_INPUT_BINDING_JOYSTICK_BUTTON,
      .code = LDK_JOYSTICK_BUTTON_A}) && ok;
  const char *left = "LDK.Camera.OrbitLeft", *right = "LDK.Camera.OrbitRight";
  const char *look = "LDK.Camera.Look";
  ok = ldk_input_action_define(left, LDK_INPUT_ACTION_DIGITAL, false) && ok;
  ok = ldk_input_action_define(right, LDK_INPUT_ACTION_DIGITAL, false) && ok;
  ok = ldk_input_action_bind(left, (LDKInputBinding){
      .type = LDK_INPUT_BINDING_KEY, .code = LDK_KEYCODE_Q}) && ok;
  ok = ldk_input_action_bind(right, (LDKInputBinding){
      .type = LDK_INPUT_BINDING_KEY, .code = LDK_KEYCODE_E}) && ok;
  ok = ldk_input_action_define(look, LDK_INPUT_ACTION_AXIS2D, true) && ok;
  ok = ldk_input_action_bind(look, (LDKInputBinding){
      .type = LDK_INPUT_BINDING_MOUSE_DELTA, .scale = {1,1}}) && ok;
  ok = ldk_input_action_bind(look, (LDKInputBinding){
      .type = LDK_INPUT_BINDING_JOYSTICK_STICK, .code = LDK_JOYSTICK_AXIS_RX,
      .scale = {600,-600}, .dead_zone = 0.2f}) && ok;
  /* Standard actions are optional if the game uses custom ones. */
  if (!ok) ldk_log_warning("CharacterController: could not register all default input bindings.");
  return 0;
}

/* Construct an orthonormal horizontal basis. Camera right remains valid
 * even if its forward vector is vertical (exact top-down). */
static Vec3 s_direction(LDKEntity entity, const LDKCharacterController *c, Vec2 axis)
{
  Vec3 direction = {axis.x,0,axis.y};
  if (c->movement_space == LDK_CHARACTER_MOVEMENT_SPACE_WORLD) return direction;
  LDKEntity reference = c->movement_space == LDK_CHARACTER_MOVEMENT_SPACE_CAMERA
      ? c->camera : entity;
  Quat rotation;
  if (x_handle_is_null(reference) ||
      !ldk_transform_get_world_rotation(reference, &rotation))
    return (Vec3){0};
  Vec3 right = quat_mul_vec3(rotation, (Vec3){1,0,0});
  right.y = 0;
  if (vec3_len2(right) <= STDXM_EPS * STDXM_EPS)
  {
    Vec3 back = quat_mul_vec3(rotation, (Vec3){0,0,1});
    back.y = 0;
    right = vec3_cross((Vec3){0,1,0}, back);
  }
  right = vec3_norm(right);
  Vec3 back = vec3_cross(right, (Vec3){0,1,0});
  return vec3_add(vec3_mul(right, axis.x), vec3_mul(back, axis.y));
}

static void s_camera_input(LDKEntity entity, const LDKCharacterController *c)
{
  if (x_handle_is_null(c->camera) ||
      !ldk_ecs_component_is_enabled(c->camera, LDK_COMPONENT_TYPE_SPRING_ARM))
    return;
  i32 steps = 0;
  if (c->orbit_left_action.buf[0] && ldk_input_action_down(c->orbit_left_action.buf)) --steps;
  if (c->orbit_right_action.buf[0] && ldk_input_action_down(c->orbit_right_action.buf)) ++steps;
  if (steps) (void)ldk_spring_arm_orbit_step(c->camera, steps);

  if (!c->look_action.buf[0] || !isfinite(c->look_sensitivity)) return;
  Vec2 delta = ldk_input_action_axis2d_get(c->look_action.buf);
  if (!isfinite(delta.x) || !isfinite(delta.y) ||
      (delta.x == 0 && delta.y == 0)) return;
  const LDKSpringArmComponent *arm = ldk_ecs_component_get_const(
      c->camera, LDK_COMPONENT_TYPE_SPRING_ARM);
  if (!arm) return;
  Vec3 right = quat_mul_vec3(arm->rotation, (Vec3){1,0,0});
  Vec3 back = quat_mul_vec3(arm->rotation, (Vec3){0,0,1});
  float yaw = atan2f(-right.z, right.x);
  float pitch = atan2f(-back.y, hypotf(back.x, back.z));
  float dx = deg_to_rad(delta.x * fmaxf(0, c->look_sensitivity));
  float dy = deg_to_rad(delta.y * fmaxf(0, c->look_sensitivity));
  if (c->look_yaw_character && arm->inherit_target_rotation)
  {
    Quat current;
    if (ldk_transform_get_world_rotation(entity, &current))
      (void)ldk_transform_set_world_rotation(entity,
          quat_mul(quat_axis_angle((Vec3){0,1,0}, -dx), current));
  }
  else yaw -= dx;
  float low = deg_to_rad(float_clamp(fminf(c->min_pitch,c->max_pitch), -90, 90));
  float high = deg_to_rad(float_clamp(fmaxf(c->min_pitch,c->max_pitch), -90, 90));
  (void)ldk_spring_arm_set_orbit(c->camera, yaw,
      float_clamp(pitch - dy, low, high));
}

void ldk_character_controller_system_update(
    void *data, const LDKEntityGroup *group, float dt)
{
  (void)data; (void)dt;
  if (!group) return;
  for (u32 i = 0; i < group->count; ++i)
  {
    LDKEntity entity = group->entities[i];
    if (!ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER))
      continue;
    const LDKCharacterController *c =
        ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER);
    if (!c) continue;
    s_camera_input(entity, c);
    if (c->move_action.buf[0])
    {
      Vec2 axis = ldk_input_action_axis2d_get(c->move_action.buf);
      ldk_character_movement_set_direction(entity, s_direction(entity, c, axis));
    }
    if (c->jump_action.buf[0] && ldk_input_action_down(c->jump_action.buf))
      ldk_character_movement_jump(entity, c->jump_speed);
  }
}
