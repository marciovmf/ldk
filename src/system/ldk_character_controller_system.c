#include <system/ldk_character_controller_system.h>
#include <component/ldk_character_controller.h>
#include <ldk_input_action.h>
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
  /* Standard actions are optional if the game uses custom ones. */
  if (!ok) ldk_log_warning("CharacterController: could not register all default input bindings.");
  return 0;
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
    if (c->move_action.buf[0])
    {
      Vec2 axis = ldk_input_action_axis2d_get(c->move_action.buf);
      ldk_character_movement_set_direction(entity, (Vec3){axis.x,0,axis.y});
    }
    if (c->jump_action.buf[0] && ldk_input_action_down(c->jump_action.buf))
      ldk_character_movement_jump(entity, c->jump_speed);
  }
}
