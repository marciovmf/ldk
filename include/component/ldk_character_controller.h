/** Kinematic movement for a Sphere or Capsule Collider. World +Y is up. */
#ifndef LDK_CHARACTER_CONTROLLER_H
#define LDK_CHARACTER_CONTROLLER_H

#include <ldk_common.h>
#include <ldk_builtin_component_info.h>
#include <module/ldk_component.h>
#include <module/ldk_entity.h>
#include <stdx/stdx_math.h>

#define LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER \
  LDK_BUILTIN_COMPONENT_TYPE_CHARACTER_CONTROLLER

#ifdef __cplusplus
extern "C" {
#endif

/** @group ldk.component.character_controller */
//@component systems=LDKCharacterControllerSystem
typedef struct LDKCharacterController
{
  //@begin_group "Collision"
  //@inspect label="Collision Layer Mask"
  u32 collision_layer_mask;
  //@inspect min=0
  float collision_margin;
  //@inspect min=0
  float max_step_height;
  //@end_group

  //@begin_group "Gravity"
  bool use_gravity;
  /* Multiplier of 9.81 world units per second squared. */
  //@inspect min=0
  float gravity_scale;
  //@inspect min=0
  float terminal_velocity;
  //@end_group

  //@begin_group "Ground"
  //@inspect min=0
  float ground_detection_distance;
  bool snap_to_ground;
  //@inspect min=0
  float ground_snap_distance;
  //@inspect label="Max Slope Angle (Degrees)" min=0 max=89
  float max_slope_angle;
  bool slide_on_steep_slopes;
  //@end_group

  /* Persistent command velocity including integrated vertical velocity. */
  //@inspect hidden runtime
  Vec3 velocity;
  //@inspect hidden runtime
  Vec3 pending_displacement;
  //@inspect hidden runtime
  Vec3 actual_displacement;
  //@inspect hidden runtime
  bool is_grounded;
  //@inspect hidden runtime
  bool is_on_wall;
  //@inspect hidden runtime
  bool is_on_ceiling;
  //@inspect hidden runtime
  Vec3 ground_normal;
  //@inspect hidden runtime
  LDKEntity ground_entity;
  //@inspect hidden runtime
  float slope_angle;
  //@inspect hidden runtime
  bool reported_invalid_shape;
} LDKCharacterController;

LDK_API LDKCharacterController ldk_character_controller_make_default(void);

/** Accumulate world displacement for the next update. Multiply speed by dt
 * before calling Move. This displacement is additional to velocity * dt. */
//@function category=CharacterController
LDK_API bool ldk_character_controller_move(LDKEntity entity, Vec3 displacement);

/** Set upward speed once while grounded. Returns false in the air. */
//@function category=CharacterController
LDK_API bool ldk_character_controller_jump(LDKEntity entity, float speed);

/** Replace persistent world velocity, including its vertical component. */
//@function category=CharacterController
LDK_API bool ldk_character_controller_set_velocity(
    LDKEntity entity, Vec3 velocity);

//@function pure category=CharacterController
LDK_API Vec3 ldk_character_controller_get_velocity(LDKEntity entity);

/** Results of the last completed update. Jump consumes grounding immediately.
 * Ground entity is null and normal and angle are zero when unsupported. */
//@function pure category=CharacterController
LDK_API Vec3 ldk_character_controller_get_displacement(LDKEntity entity);

//@function pure category=CharacterController
LDK_API bool ldk_character_controller_is_grounded(LDKEntity entity);

//@function pure category=CharacterController
LDK_API bool ldk_character_controller_is_on_wall(LDKEntity entity);

//@function pure category=CharacterController
LDK_API bool ldk_character_controller_is_on_ceiling(LDKEntity entity);

//@function pure category=CharacterController
LDK_API Vec3 ldk_character_controller_get_ground_normal(LDKEntity entity);

//@function pure category=CharacterController
LDK_API LDKEntity ldk_character_controller_get_ground_entity(LDKEntity entity);

/** Slope in degrees from the horizontal. */
//@function pure category=CharacterController
LDK_API float ldk_character_controller_get_slope_angle(LDKEntity entity);

#ifdef LDK_ENGINE
LDK_API LDKComponentDesc ldk_character_controller_component_desc(u32 capacity);
#endif

#ifdef __cplusplus
}
#endif
#endif
