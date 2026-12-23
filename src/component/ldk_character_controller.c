#include <component/ldk_character_controller.h>
#include <string.h>

LDKCharacterController ldk_character_controller_make_default(void)
{
  LDKCharacterController c = {0};
  const char move[] = "LDK.Character.Move";
  const char jump[] = "LDK.Character.Jump";
  memcpy(c.move_action.buf, move, sizeof(move));
  c.move_action.length = sizeof(move) - 1;
  memcpy(c.jump_action.buf, jump, sizeof(jump));
  c.jump_action.length = sizeof(jump) - 1;
  c.jump_speed = 5.0f;
  c.camera = x_handle_null();
  c.look_sensitivity = 0.2f;
  c.min_pitch = -85.0f;
  c.max_pitch = 85.0f;
  return c;
}

#ifdef LDK_ENGINE
static bool s_attach(LDKEntityRegistry *entities,
    LDKComponentRegistry *components, LDKEntity entity, void *component,
    u32 index, const void *initial_value, void *user)
{
  (void)entities; (void)components; (void)entity; (void)index; (void)user;
  if (!component) return false;
  *(LDKCharacterController *)component = initial_value ?
      *(const LDKCharacterController *)initial_value :
      ldk_character_controller_make_default();
  return true;
}

LDKComponentDesc ldk_character_controller_component_desc(u32 capacity)
{
  static const u32 required[] = {LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT};
  LDKComponentDesc desc = {0};
  desc.name = "CharacterController";
  desc.type = LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER;
  desc.entry_size = sizeof(LDKCharacterController);
  desc.initial_capacity = capacity;
  desc.required_components = required;
  desc.required_component_count = 1u;
  desc.attach = s_attach;
  return desc;
}
#endif
