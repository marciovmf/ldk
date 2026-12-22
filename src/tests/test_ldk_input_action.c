/* Exercise the real action evaluator without a window or physical devices. */
#define X_IMPL_TEST
#include <stdx/stdx_test.h>
#include <ldk.h>
#include <module/ldk_ecs.h>
#include <component/ldk_character_controller.h>
#include <system/ldk_character_controller_system.h>
#include "../ldk_engine_internal.h"
#include <string.h>

void *ldk_module_get(LDKModuleType type) { (void)type; return NULL; }

static LDKKeyboardState s_keyboard;
static LDKMouseState s_mouse;
static LDKJoystickState s_joysticks[LDK_JOYSTICK_MAX];

void ldk_input_keyboard_state_get(LDKKeyboardState *state) { *state = s_keyboard; }
void ldk_input_mouse_state_get(LDKMouseState *state) { *state = s_mouse; }
void ldk_os_joystick_state_get(LDKJoystickState *state, LDKJoystickID joystick)
{
  *state = s_joysticks[joystick];
}
bool ldk_input_keyboard_key_is_pressed(LDKKeyboardState *state, LDKKeycode key)
{
  return (state->key[key] & LDK_KEYBOARD_PRESSED_BIT) != 0;
}
bool ldk_input_mouse_button_is_pressed(LDKMouseState *state, LDKMouseButton button)
{
  return (state->button[button] & LDK_MOUSE_PRESSED_BIT) != 0;
}
bool ldk_os_joystick_button_is_pressed(LDKJoystickState *state, LDKJoystickButton button)
{
  return state->connected && (state->button[button] & LDK_JOYSTICK_PRESSED_BIT) != 0;
}
float ldk_os_joystick_axis_get(LDKJoystickState *state, LDKJoystickAxis axis)
{
  return state->connected ? state->axis[axis] : 0.0f;
}

/* Synthetic ECS receiver: assert that the real controller sends commands,
 * without giving it any transform/collision access. */
static LDKCharacterController s_controller;
static LDKEntity s_entity = {1,1};
static bool s_controller_enabled;
static Vec3 s_direction;
static float s_jump;
static u32 s_direction_calls, s_jump_calls;

bool ldk_ecs_component_is_enabled(LDKEntity entity, u32 type)
{
  return s_controller_enabled && entity.index == s_entity.index &&
      entity.version == s_entity.version && type == LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER;
}
const void *ldk_ecs_component_get_const(LDKEntity entity, u32 type)
{
  return ldk_ecs_component_is_enabled(entity, type) ? &s_controller : NULL;
}
bool ldk_character_movement_set_direction(LDKEntity entity, Vec3 direction)
{
  if (entity.index != s_entity.index || entity.version != s_entity.version) return false;
  s_direction = direction;
  ++s_direction_calls;
  return true;
}
bool ldk_character_movement_jump(LDKEntity entity, float speed)
{
  if (entity.index != s_entity.index || entity.version != s_entity.version) return false;
  s_jump = speed;
  ++s_jump_calls;
  return true;
}

static void s_reset(void)
{
  ldki_input_actions_clear();
  memset(&s_keyboard, 0, sizeof(s_keyboard));
  memset(&s_mouse, 0, sizeof(s_mouse));
  memset(s_joysticks, 0, sizeof(s_joysticks));
}

static void s_sample(void)
{
  ldki_input_actions_update(1.0f / 60.0f, true, true, (Vec2){0}, 0.0f);
}

static bool s_bind_key(const char *action, LDKKeycode key, float x, float y)
{
  return ldk_input_action_bind(action,
      (LDKInputBinding){LDK_INPUT_BINDING_KEY, key, 0, {x, y}, 0.0f});
}

static bool s_near(float a, float b) { return fabsf(a - b) < 0.00001f; }

static int test_input_action_digital(void)
{
  s_reset();
  ASSERT_TRUE(ldk_input_action_define("Jump", LDK_INPUT_ACTION_DIGITAL, false));
  ASSERT_TRUE(s_bind_key("Jump", LDK_KEYCODE_SPACE, 0, 0));
  ASSERT_TRUE(ldk_input_action_bind("Jump", (LDKInputBinding){
      LDK_INPUT_BINDING_JOYSTICK_BUTTON, LDK_JOYSTICK_BUTTON_A, 0, {0, 0}, 0}));
  s_sample();
  ASSERT_FALSE(ldk_input_action_digital_get("Jump"));
  s_keyboard.key[LDK_KEYCODE_SPACE] = LDK_KEYBOARD_PRESSED_BIT;
  s_sample();
  ASSERT_TRUE(ldk_input_action_down("Jump"));
  ASSERT_TRUE(ldk_input_action_down("Jump")); /* Reads do not consume edges. */
  s_joysticks[0].connected = true;
  s_joysticks[0].button[LDK_JOYSTICK_BUTTON_A] = LDK_JOYSTICK_PRESSED_BIT;
  s_sample();
  ASSERT_FALSE(ldk_input_action_down("Jump"));
  s_keyboard.key[LDK_KEYCODE_SPACE] = 0;
  s_sample();
  ASSERT_TRUE(ldk_input_action_digital_get("Jump"));
  ASSERT_FALSE(ldk_input_action_up("Jump"));
  s_joysticks[0].connected = false;
  s_sample();
  ASSERT_TRUE(ldk_input_action_up("Jump"));
  s_sample();
  ASSERT_FALSE(ldk_input_action_up("Jump"));
  return 0;
}

static int test_input_action_axis(void)
{
  s_reset();
  ASSERT_TRUE(ldk_input_action_define("Move", LDK_INPUT_ACTION_AXIS2D, false));
  ASSERT_TRUE(s_bind_key("Move", LDK_KEYCODE_W, 0, 1));
  ASSERT_TRUE(s_bind_key("Move", LDK_KEYCODE_S, 0, -1));
  ASSERT_TRUE(s_bind_key("Move", LDK_KEYCODE_D, 1, 0));
  ASSERT_TRUE(s_bind_key("Move", LDK_KEYCODE_A, -1, 0));
  ASSERT_TRUE(s_bind_key("Move", LDK_KEYCODE_D, 1, 0)); /* Idempotent. */
  s_keyboard.key[LDK_KEYCODE_W] = LDK_KEYBOARD_PRESSED_BIT;
  s_keyboard.key[LDK_KEYCODE_D] = LDK_KEYBOARD_PRESSED_BIT;
  s_sample();
  Vec2 value = ldk_input_action_axis2d_get("Move");
  ASSERT_TRUE(s_near(value.x, 0.70710678f) && s_near(value.y, 0.70710678f));
  s_keyboard.key[LDK_KEYCODE_A] = LDK_KEYBOARD_PRESSED_BIT;
  s_sample();
  value = ldk_input_action_axis2d_get("Move");
  ASSERT_TRUE(s_near(value.x, 0.0f) && s_near(value.y, 1.0f));
  ASSERT_TRUE(ldk_input_action_axis_get("Move") == 0.0f);
  return 0;
}

static int test_input_action_stick(void)
{
  s_reset();
  ASSERT_TRUE(ldk_input_action_define("Move", LDK_INPUT_ACTION_AXIS2D, false));
  ASSERT_TRUE(ldk_input_action_bind("Move", (LDKInputBinding){
      LDK_INPUT_BINDING_JOYSTICK_STICK, LDK_JOYSTICK_AXIS_LX, 0, {1, 1}, 0.2f}));
  s_joysticks[0].connected = true;
  s_joysticks[0].axis[LDK_JOYSTICK_AXIS_LX] = 0.1f;
  s_sample();
  ASSERT_TRUE(ldk_input_action_axis2d_get("Move").x == 0.0f);
  s_joysticks[0].axis[LDK_JOYSTICK_AXIS_LX] = 0.6f;
  s_sample();
  ASSERT_TRUE(s_near(ldk_input_action_axis2d_get("Move").x, 0.5f));
  s_joysticks[0].axis[LDK_JOYSTICK_AXIS_LX] = 1.0f;
  s_joysticks[0].axis[LDK_JOYSTICK_AXIS_LY] = 1.0f;
  s_sample();
  Vec2 value = ldk_input_action_axis2d_get("Move");
  ASSERT_TRUE(s_near(value.x, 0.70710678f) && s_near(value.y, 0.70710678f));
  return 0;
}

static int test_input_action_delta(void)
{
  s_reset();
  ASSERT_TRUE(ldk_input_action_define("Look", LDK_INPUT_ACTION_AXIS2D, true));
  ASSERT_TRUE(ldk_input_action_bind("Look", (LDKInputBinding){
      LDK_INPUT_BINDING_MOUSE_DELTA, 0, 0, {0.01f, -0.01f}, 0}));
  ASSERT_TRUE(ldk_input_action_bind("Look", (LDKInputBinding){
      LDK_INPUT_BINDING_JOYSTICK_STICK, LDK_JOYSTICK_AXIS_RX, 0, {2, 2}, 0}));
  ASSERT_TRUE(ldk_input_action_define("Zoom", LDK_INPUT_ACTION_AXIS1D, true));
  ASSERT_TRUE(ldk_input_action_bind("Zoom", (LDKInputBinding){
      LDK_INPUT_BINDING_MOUSE_WHEEL, 0, 0, {0.01f, 0}, 0}));
  s_joysticks[0].connected = true;
  s_joysticks[0].axis[LDK_JOYSTICK_AXIS_RX] = 1.0f;
  ldki_input_actions_update(0.5f, true, true, (Vec2){10, 20}, 120.0f);
  Vec2 value = ldk_input_action_axis2d_get("Look");
  ASSERT_TRUE(s_near(value.x, 1.1f) && s_near(value.y, -0.2f));
  ASSERT_TRUE(s_near(ldk_input_action_axis_get("Zoom"), 1.2f));
  ldki_input_actions_update(0.25f, true, true, (Vec2){10, 20}, 0.0f);
  value = ldk_input_action_axis2d_get("Look");
  ASSERT_TRUE(s_near(value.x, 0.6f) && s_near(value.y, -0.2f));
  ldki_input_actions_update(0.25f, true, false, (Vec2){10, 20}, 120.0f);
  ASSERT_TRUE(ldk_input_action_axis2d_get("Look").x == 0.0f);
  ASSERT_TRUE(ldk_input_action_axis_get("Zoom") == 0.0f);
  ldki_input_actions_update(0.25f, false, true, (Vec2){10, 20}, 120.0f);
  ASSERT_TRUE(ldk_input_action_axis2d_get("Look").x == 0.0f);
  return 0;
}

static int test_input_action_validation(void)
{
  s_reset();
  ASSERT_FALSE(ldk_input_action_define("", LDK_INPUT_ACTION_AXIS1D, false));
  ASSERT_FALSE(ldk_input_action_define("Jump", LDK_INPUT_ACTION_DIGITAL, true));
  ASSERT_TRUE(ldk_input_action_define("Move", LDK_INPUT_ACTION_AXIS2D, false));
  ASSERT_TRUE(ldk_input_action_define("Move", LDK_INPUT_ACTION_AXIS2D, false));
  ASSERT_FALSE(ldk_input_action_define("Move", LDK_INPUT_ACTION_AXIS1D, false));
  ASSERT_FALSE(s_bind_key("Missing", LDK_KEYCODE_A, 1, 0));
  ASSERT_FALSE(s_bind_key("Move", LDK_KEYCODE_INVALID, 1, 0));
  ASSERT_FALSE(ldk_input_action_bind("Move", (LDKInputBinding){
      LDK_INPUT_BINDING_MOUSE_DELTA, 0, 0, {1, 1}, 0}));
  ASSERT_FALSE(ldk_input_action_bind("Move", (LDKInputBinding){
      LDK_INPUT_BINDING_JOYSTICK_AXIS, LDK_JOYSTICK_NUM_AXIS, 0, {1, 0}, 0}));
  ASSERT_FALSE(ldk_input_action_bind("Move", (LDKInputBinding){
      LDK_INPUT_BINDING_JOYSTICK_AXIS, LDK_JOYSTICK_AXIS_LX, 0, {1, 0}, 1}));
  ASSERT_TRUE(s_bind_key("Move", LDK_KEYCODE_W, 0, 1));
  s_keyboard.key[LDK_KEYCODE_W] = LDK_KEYBOARD_PRESSED_BIT;
  s_sample();
  ASSERT_TRUE(ldk_input_action_axis2d_get("Move").y == 1.0f);
  ldki_input_actions_clear();
  ASSERT_TRUE(ldk_input_action_axis2d_get("Move").y == 0.0f);
  ASSERT_TRUE(ldk_input_action_define("Move", LDK_INPUT_ACTION_DIGITAL, false));
  return 0;
}

static int test_character_controller(void)
{
  s_reset();
  s_controller = ldk_character_controller_make_default();
  s_controller_enabled = true;
  s_direction_calls = s_jump_calls = 0;
  LDKComponentDesc desc = ldk_character_controller_component_desc(4);
  ASSERT_EQ(desc.required_component_count, 1u);
  ASSERT_EQ(desc.required_components[0], LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT);
  ASSERT_EQ(ldk_character_controller_system_initialize(NULL), 0);
  LDKEntityGroup group = {.entities = &s_entity, .count = 1};
  s_keyboard.key[LDK_KEYCODE_W] = LDK_KEYBOARD_PRESSED_BIT;
  s_keyboard.key[LDK_KEYCODE_D] = LDK_KEYBOARD_PRESSED_BIT;
  s_keyboard.key[LDK_KEYCODE_SPACE] = LDK_KEYBOARD_PRESSED_BIT;
  s_sample();
  ldk_character_controller_system_update(NULL, &group, 0.016f);
  ASSERT_TRUE(s_near(s_direction.x, 0.70710678f));
  ASSERT_TRUE(s_near(s_direction.z, -0.70710678f));
  ASSERT_EQ(s_direction.y, 0.0f);
  ASSERT_EQ(s_jump_calls, 1u);
  ASSERT_EQ(s_jump, s_controller.jump_speed);
  s_sample();
  ldk_character_controller_system_update(NULL, &group, 0.016f);
  ASSERT_EQ(s_jump_calls, 1u); /* No repeated jump while held. */
  memset(&s_keyboard, 0, sizeof(s_keyboard));
  s_joysticks[0].connected = true;
  s_joysticks[0].axis[LDK_JOYSTICK_AXIS_LY] = 1;
  s_sample();
  ldk_character_controller_system_update(NULL, &group, 0.016f);
  ASSERT_TRUE(s_near(s_direction.z, -1.0f));
  ASSERT_TRUE(ldk_input_action_define("custom", LDK_INPUT_ACTION_DIGITAL, false));
  ASSERT_TRUE(ldk_input_action_bind("custom", (LDKInputBinding){
      .type = LDK_INPUT_BINDING_MOUSE_BUTTON, .code = LDK_MOUSE_BUTTON_LEFT}));
  memcpy(s_controller.jump_action.buf, "custom", 7);
  s_controller.jump_action.length = 6;
  s_mouse.button[LDK_MOUSE_BUTTON_LEFT] = LDK_MOUSE_PRESSED_BIT;
  s_sample();
  ldk_character_controller_system_update(NULL, &group, 0.016f);
  ASSERT_EQ(s_jump_calls, 2u);
  s_controller_enabled = false;
  u32 calls = s_direction_calls;
  ldk_character_controller_system_update(NULL, &group, 0.016f);
  ASSERT_EQ(s_direction_calls, calls);
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_input_action_digital),
      X_TEST(test_input_action_axis),
      X_TEST(test_input_action_stick),
      X_TEST(test_input_action_delta),
      X_TEST(test_input_action_validation),
      X_TEST(test_character_controller),
  };
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
