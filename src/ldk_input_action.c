#include <ldk.h>
#include "ldk_engine_internal.h"

#include <float.h>
#include <math.h>
#include <string.h>

#define LDK_INPUT_ACTION_CAPACITY 64u
#define LDK_INPUT_BINDING_CAPACITY 16u
#define LDK_INPUT_ACTION_NAME_CAPACITY 64u

typedef struct
{
  char name[LDK_INPUT_ACTION_NAME_CAPACITY];
  LDKInputActionType type;
  bool delta;
  LDKInputBinding bindings[LDK_INPUT_BINDING_CAPACITY];
  u32 binding_count;
  Vec2 value;
  bool pressed;
  bool down;
  bool up;
} LDKInputAction;

static LDKInputAction s_actions[LDK_INPUT_ACTION_CAPACITY];
static u32 s_action_count;

static LDKInputAction *s_action_find(const char *name)
{
  if (!name || !*name) return NULL;
  for (u32 i = 0; i < s_action_count; ++i)
    if (!strcmp(s_actions[i].name, name)) return &s_actions[i];
  return NULL;
}

bool ldk_input_action_define(const char *name, LDKInputActionType type, bool delta)
{
  if (!name || !*name || strlen(name) >= LDK_INPUT_ACTION_NAME_CAPACITY ||
      (type != LDK_INPUT_ACTION_DIGITAL && type != LDK_INPUT_ACTION_AXIS1D &&
       type != LDK_INPUT_ACTION_AXIS2D) || (type == LDK_INPUT_ACTION_DIGITAL && delta))
    return false;
  LDKInputAction *action = s_action_find(name);
  if (action) return action->type == type && action->delta == delta;
  if (s_action_count >= LDK_INPUT_ACTION_CAPACITY) return false;
  action = &s_actions[s_action_count++];
  *action = (LDKInputAction){0};
  memcpy(action->name, name, strlen(name) + 1u);
  action->type = type;
  action->delta = delta;
  return true;
}

bool ldk_input_action_bind(const char *name, LDKInputBinding binding)
{
  LDKInputAction *action = s_action_find(name);
  if (!action || !isfinite(binding.scale.x) || !isfinite(binding.scale.y) ||
      !isfinite(binding.dead_zone) || binding.dead_zone < 0.0f || binding.dead_zone >= 1.0f)
    return false;
  bool button = false;
  switch (binding.type)
  {
  case LDK_INPUT_BINDING_KEY:
    if (!binding.code || binding.code >= LDK_NUM_KEYCODES) return false;
    button = true;
    break;
  case LDK_INPUT_BINDING_MOUSE_BUTTON:
    if (binding.code >= LDK_MOUSE_MAX_BUTTONS) return false;
    button = true;
    break;
  case LDK_INPUT_BINDING_JOYSTICK_BUTTON:
    if (binding.joystick >= LDK_JOYSTICK_MAX || binding.code >= LDK_JOYSTICK_NUM_BUTTONS)
      return false;
    button = true;
    break;
  case LDK_INPUT_BINDING_JOYSTICK_AXIS:
    if (binding.joystick >= LDK_JOYSTICK_MAX || binding.code >= LDK_JOYSTICK_NUM_AXIS)
      return false;
    break;
  case LDK_INPUT_BINDING_JOYSTICK_STICK:
    if (binding.joystick >= LDK_JOYSTICK_MAX ||
        (binding.code != LDK_JOYSTICK_AXIS_LX && binding.code != LDK_JOYSTICK_AXIS_RX) ||
        action->type != LDK_INPUT_ACTION_AXIS2D) return false;
    break;
  case LDK_INPUT_BINDING_MOUSE_DELTA:
    if (!action->delta || action->type != LDK_INPUT_ACTION_AXIS2D) return false;
    break;
  case LDK_INPUT_BINDING_MOUSE_WHEEL:
    if (!action->delta) return false;
    break;
  default: return false;
  }
  if (action->type == LDK_INPUT_ACTION_DIGITAL && !button) return false;
  if (button || binding.type == LDK_INPUT_BINDING_MOUSE_DELTA ||
      binding.type == LDK_INPUT_BINDING_MOUSE_WHEEL) binding.dead_zone = 0.0f;
  if (binding.type != LDK_INPUT_BINDING_JOYSTICK_BUTTON &&
      binding.type != LDK_INPUT_BINDING_JOYSTICK_AXIS &&
      binding.type != LDK_INPUT_BINDING_JOYSTICK_STICK) binding.joystick = 0;
  if (binding.type == LDK_INPUT_BINDING_MOUSE_DELTA ||
      binding.type == LDK_INPUT_BINDING_MOUSE_WHEEL) binding.code = 0;
  if (action->type == LDK_INPUT_ACTION_DIGITAL) binding.scale = (Vec2){1.0f, 0.0f};
  if (action->type == LDK_INPUT_ACTION_AXIS1D) binding.scale.y = 0.0f;
  for (u32 i = 0; i < action->binding_count; ++i)
  {
    const LDKInputBinding *old = &action->bindings[i];
    if (old->type == binding.type && old->code == binding.code &&
        old->joystick == binding.joystick && old->scale.x == binding.scale.x &&
        old->scale.y == binding.scale.y && old->dead_zone == binding.dead_zone) return true;
  }
  if (action->binding_count >= LDK_INPUT_BINDING_CAPACITY) return false;
  action->bindings[action->binding_count++] = binding;
  return true;
}

static Vec2 s_action_axis_get(const char *name, LDKInputActionType type)
{
  LDKInputAction *action = s_action_find(name);
  return action && action->type == type ? action->value : (Vec2){0};
}

bool ldk_input_action_digital_get(const char *name)
{
  LDKInputAction *action = s_action_find(name);
  return action && action->type == LDK_INPUT_ACTION_DIGITAL && action->pressed;
}

bool ldk_input_action_down(const char *name)
{
  LDKInputAction *action = s_action_find(name);
  return action && action->type == LDK_INPUT_ACTION_DIGITAL && action->down;
}

bool ldk_input_action_up(const char *name)
{
  LDKInputAction *action = s_action_find(name);
  return action && action->type == LDK_INPUT_ACTION_DIGITAL && action->up;
}

float ldk_input_action_axis_get(const char *name)
{
  return s_action_axis_get(name, LDK_INPUT_ACTION_AXIS1D).x;
}

Vec2 ldk_input_action_axis2d_get(const char *name)
{
  return s_action_axis_get(name, LDK_INPUT_ACTION_AXIS2D);
}

static double s_axis_dead_zone(double value, double dead_zone)
{
  if (!isfinite(value)) return 0.0;
  double magnitude = fabs(value);
  if (magnitude <= dead_zone) return 0.0;
  magnitude = (fmin(magnitude, 1.0) - dead_zone) / (1.0 - dead_zone);
  return copysign(magnitude, value);
}

void ldki_input_actions_update(float delta_time, bool enabled, bool edges,
    Vec2 mouse_delta, float mouse_wheel)
{
  LDKKeyboardState keyboard = {0};
  LDKMouseState mouse = {0};
  LDKJoystickState joysticks[LDK_JOYSTICK_MAX] = {0};
  if (!s_action_count) return;
  if (enabled)
  {
    ldk_input_keyboard_state_get(&keyboard);
    ldk_input_mouse_state_get(&mouse);
    if (mouse.cursor.x < 0 || mouse.cursor.y < 0)
    {
      mouse_delta = (Vec2){0};
      mouse_wheel = 0.0f;
    }
    for (u32 i = 0; i < LDK_JOYSTICK_MAX; ++i)
      ldk_os_joystick_state_get(&joysticks[i], (LDKJoystickID)i);
  }
  double dt = isfinite(delta_time) && delta_time > 0.0f ? delta_time : 0.0;
  for (u32 i = 0; i < s_action_count; ++i)
  {
    LDKInputAction *action = &s_actions[i];
    double x = 0.0, y = 0.0;
    bool pressed = false;
    for (u32 j = 0; enabled && j < action->binding_count; ++j)
    {
      const LDKInputBinding *b = &action->bindings[j];
      double a = 0.0, c = 0.0;
      bool pair = false, incremental = false;
      switch (b->type)
      {
      case LDK_INPUT_BINDING_KEY:
        a = ldk_input_keyboard_key_is_pressed(&keyboard, (LDKKeycode)b->code);
        break;
      case LDK_INPUT_BINDING_MOUSE_BUTTON:
        a = ldk_input_mouse_button_is_pressed(&mouse, (LDKMouseButton)b->code);
        break;
      case LDK_INPUT_BINDING_JOYSTICK_BUTTON:
        a = ldk_os_joystick_button_is_pressed(&joysticks[b->joystick], (LDKJoystickButton)b->code);
        break;
      case LDK_INPUT_BINDING_JOYSTICK_AXIS:
        a = s_axis_dead_zone(ldk_os_joystick_axis_get(&joysticks[b->joystick],
            (LDKJoystickAxis)b->code), b->dead_zone);
        break;
      case LDK_INPUT_BINDING_JOYSTICK_STICK:
      {
        a = ldk_os_joystick_axis_get(&joysticks[b->joystick], (LDKJoystickAxis)b->code);
        c = ldk_os_joystick_axis_get(&joysticks[b->joystick], (LDKJoystickAxis)(b->code + 1u));
        double length = hypot(a, c);
        double factor = isfinite(length) && length > b->dead_zone ?
            (fmin(length, 1.0) - b->dead_zone) / ((1.0 - b->dead_zone) * length) : 0.0;
        a = factor ? a * factor : 0.0;
        c = factor ? c * factor : 0.0;
        pair = true;
        break;
      }
      case LDK_INPUT_BINDING_MOUSE_DELTA:
      {
        a = mouse_delta.x; c = mouse_delta.y;
        pair = incremental = true;
        break;
      }
      case LDK_INPUT_BINDING_MOUSE_WHEEL:
        a = mouse_wheel;
        incremental = true;
        break;
      default: break;
      }
      if (action->type == LDK_INPUT_ACTION_DIGITAL)
      {
        pressed |= a != 0.0;
        continue;
      }
      double time_scale = action->delta && !incremental ? dt : 1.0;
      x += a * b->scale.x * time_scale;
      y += (pair ? c : a) * b->scale.y * time_scale;
    }
    if (!action->delta)
    {
      double length = hypot(x, y);
      if (length > 1.0) { x /= length; y /= length; }
    }
    if (!isfinite(x) || !isfinite(y) || fabs(x) > FLT_MAX || fabs(y) > FLT_MAX ||
        (action->delta && !edges)) x = y = 0.0;
    action->value = (Vec2){(float)x, (float)y};
    action->down = enabled && edges && pressed && !action->pressed;
    action->up = enabled && edges && !pressed && action->pressed;
    action->pressed = pressed;
  }
}

void ldki_input_actions_clear(void)
{
  memset(s_actions, 0, sizeof(s_actions));
  s_action_count = 0;
}
