/**
 * # Input actions
 *
 * Game-facing, frame-sampled input mappings. Define actions and their bindings
 * at game_start or Scene.Start; mappings persist across scenes until game stop.
 */
#ifndef LDK_INPUT_ACTION_H
#define LDK_INPUT_ACTION_H

#include <ldk_os.h>
#include <stdx/stdx_math.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
  LDK_INPUT_ACTION_DIGITAL,
  LDK_INPUT_ACTION_AXIS1D,
  LDK_INPUT_ACTION_AXIS2D,
} LDKInputActionType;

typedef enum
{
  LDK_INPUT_BINDING_KEY,
  LDK_INPUT_BINDING_MOUSE_BUTTON,
  LDK_INPUT_BINDING_JOYSTICK_BUTTON,
  LDK_INPUT_BINDING_JOYSTICK_AXIS,
  LDK_INPUT_BINDING_JOYSTICK_STICK,
  LDK_INPUT_BINDING_MOUSE_DELTA,
  LDK_INPUT_BINDING_MOUSE_WHEEL,
} LDKInputBindingType;

typedef struct
{
  LDKInputBindingType type;
  u32 code;     /* Key/button/axis; LX or RX for a stick. */
  u32 joystick; /* Zero-based slot for joystick bindings. */
  Vec2 scale;   /* Scalar sources contribute to both axes using this vector.
                  * Stick and mouse delta are scaled component-wise. */
  float dead_zone; /* [0,1), rescaled; radial for stick. */
} LDKInputBinding;

/* Names are case-sensitive (1..63 bytes). A session supports up to 64 actions
 * and 16 bindings per action. Defining the same name/type/mode twice and
 * adding an identical binding twice are harmless. Other conflicts fail.
 *
 * Continuous axes sum bindings and clamp magnitude to one. Delta axes sum
 * physical mouse/wheel deltas and continuous bindings multiplied by dt, without
 * clamping. Scale on a continuous binding to a delta action is units/second.
 * Mouse delta and wheel are accepted only on delta actions. Digital actions
 * OR their button bindings, ignoring scale. Values/edges are sampled once per
 * frame; configuration changes take effect at the next sample. */
LDK_API bool ldk_input_action_define(const char *name, LDKInputActionType type,
    bool delta);
LDK_API bool ldk_input_action_bind(const char *name, LDKInputBinding binding);
//@function category=Input string=action
LDK_API bool ldk_input_action_digital_get(const char *action);
//@function category=Input string=action
LDK_API bool ldk_input_action_down(const char *action);
//@function category=Input string=action
LDK_API bool ldk_input_action_up(const char *action);
//@function category=Input string=action
LDK_API float ldk_input_action_axis_get(const char *action);
//@function category=Input string=action
LDK_API Vec2 ldk_input_action_axis2d_get(const char *action);

#ifdef __cplusplus
}
#endif
#endif
