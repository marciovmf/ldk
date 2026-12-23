/** Input-driven adapter for CharacterMovement. No collision or gravity here. */
#ifndef LDK_CHARACTER_CONTROLLER_H
#define LDK_CHARACTER_CONTROLLER_H

#include <component/ldk_character_movement.h>
#ifdef __cplusplus
extern "C" {
#endif

#define LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER LDK_BUILTIN_COMPONENT_TYPE_CHARACTER_CONTROLLER

//@enum
typedef enum LDKCharacterMovementSpace
{
  LDK_CHARACTER_MOVEMENT_SPACE_WORLD = 0,
  LDK_CHARACTER_MOVEMENT_SPACE_CAMERA,
  LDK_CHARACTER_MOVEMENT_SPACE_LOCAL
} LDKCharacterMovementSpace;

//@component systems=LDKCharacterControllerSystem,LDKCharacterMovementSystem
typedef struct LDKCharacterController
{
  /* Empty names disable the corresponding action. AXIS2D: +X is right,
   * -Y is forward, in the chosen movement space. */
  LDKCharacterMovementSpace movement_space;
  /* Explicit camera/arm entity; required for camera-relative movement/look. */
  LDKEntity camera;
  XSmallstr move_action;
  XSmallstr jump_action;
  //@inspect min=0
  float jump_speed;

  //@begin_group "Camera Input"
  /* Digital edge actions; use the SpringArm's orbit_step. */
  XSmallstr orbit_left_action;
  XSmallstr orbit_right_action;
  /* Optional delta AXIS2D (mouse or right stick). */
  XSmallstr look_action;
  //@inspect min=0
  float look_sensitivity;
  //@inspect min=-90 max=90
  float min_pitch;
  //@inspect min=-90 max=90
  float max_pitch;
  /* First-person: yaw rotates character, pitch rotates an inheriting arm.
   * Use MANUAL rotation and LOCAL movement for this combination. */
  bool look_yaw_character;
  //@end_group
} LDKCharacterController;

LDK_API LDKCharacterController ldk_character_controller_make_default(void);

#ifdef LDK_ENGINE
LDK_API LDKComponentDesc ldk_character_controller_component_desc(u32 capacity);
#endif

#ifdef __cplusplus
}
#endif
#endif
