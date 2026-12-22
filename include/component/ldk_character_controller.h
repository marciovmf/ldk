/** Input-driven adapter for CharacterMovement. No collision or gravity here. */
#ifndef LDK_CHARACTER_CONTROLLER_H
#define LDK_CHARACTER_CONTROLLER_H

#include <component/ldk_character_movement.h>
#ifdef __cplusplus
extern "C" {
#endif

#define LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER LDK_BUILTIN_COMPONENT_TYPE_CHARACTER_CONTROLLER

//@component systems=LDKCharacterControllerSystem,LDKCharacterMovementSystem
typedef struct LDKCharacterController
{
  /* Empty names disable the corresponding action. Custom movement actions
   * are continuous AXIS2D: X is world +X, Y is world +Z. */
  XSmallstr move_action;
  XSmallstr jump_action;
  //@inspect min=0
  float jump_speed;
} LDKCharacterController;

LDK_API LDKCharacterController ldk_character_controller_make_default(void);

#ifdef LDK_ENGINE
LDK_API LDKComponentDesc ldk_character_controller_component_desc(u32 capacity);
#endif

#ifdef __cplusplus
}
#endif
#endif
