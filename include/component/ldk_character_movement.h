/** Kinematic movement for a Sphere or Capsule Collider. World +Y is up. */
#ifndef LDK_CHARACTER_MOVEMENT_H
#define LDK_CHARACTER_MOVEMENT_H

#include <ldk_common.h>
#include <ldk_builtin_component_info.h>
#include <module/ldk_component.h>
#include <module/ldk_entity.h>
#include <stdx/stdx_math.h>
#include <stdx/stdx_array.h>
#include <stdx/stdx_string.h>

#define LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT \
  LDK_BUILTIN_COMPONENT_TYPE_CHARACTER_MOVEMENT

#ifdef __cplusplus
extern "C" {
#endif

//@enum
typedef enum LDKCharacterBlockerResponse
{
  LDK_CHARACTER_BLOCKER_SLIDE = 0,
  LDK_CHARACTER_BLOCKER_BLOCK
} LDKCharacterBlockerResponse;

//@enum
typedef enum LDKCharacterRotationMode
{
  LDK_CHARACTER_ROTATION_MANUAL = 0,
  LDK_CHARACTER_ROTATION_FACE_INPUT,
  LDK_CHARACTER_ROTATION_FACE_VELOCITY
} LDKCharacterRotationMode;

/* A mesh-backed terrain vegetation layer, identified by its exact name.
 * Radius and height are local units before the decoration instance scale.
 * Cylinder blockers are lateral obstacles, not standable surfaces. */
typedef struct LDKCharacterDecorationBlocker
{
  //@inspect headline
  XSmallstr layer_name;
  //@inspect min=0
  float radius;
  //@inspect min=0
  float height;
  LDKCharacterBlockerResponse response;
} LDKCharacterDecorationBlocker;

X_ARRAY_TYPE(LDKCharacterDecorationBlocker)
LDK_API void ldk_character_decoration_blocker_initialize(void *blocker);

/** @group ldk.component.character_movement */
//@component systems=LDKCharacterMovementSystem
typedef struct LDKCharacterMovement
{
  //@begin_group "Movement"
  //@inspect min=0
  float speed;
  /* World units/s^2; zero means immediate response. */
  //@inspect min=0
  float acceleration;
  LDKCharacterRotationMode rotation_mode;
  /* Degrees per second; zero means instantaneous. */
  //@inspect min=0
  float rotation_speed;
  /* Model yaw correction in degrees. Zero faces -Z; 180 faces +Z. */
  float facing_yaw_offset;
  //@end_group

  //@begin_group "Collision"
  //@inspect label="Collision Layer Mask"
  u32 collision_layer_mask;
  //@inspect min=0
  float collision_margin;
  //@inspect min=0
  float max_step_height;
  //@inspect element_type=LDKCharacterDecorationBlocker initializer=ldk_character_decoration_blocker_initialize max_count=32
  XArray_LDKCharacterDecorationBlocker *blocker_decorations;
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

  /* Frame-local horizontal intent; set_velocity switches to direct mode. */
  //@inspect hidden runtime
  Vec3 input_direction;
  //@inspect hidden runtime
  bool use_input_direction;
  //@inspect hidden runtime
  u64 blocking_decoration_layer_id;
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
} LDKCharacterMovement;

LDK_API LDKCharacterMovement ldk_character_movement_make_default(void);

/** Set world X/Z intent for the next update, magnitude clamped to one.
 * Uses speed and acceleration; preserves vertical velocity. Call each frame
 * while moving; zero or a frame without a new direction command brakes. */
//@node category=CharacterMovement
LDK_API bool ldk_character_movement_set_direction(LDKEntity entity, Vec3 direction);

/** Add/replace a named blocker on an attached component. Radius zero removes it. */
LDK_API bool ldk_character_movement_set_blocker(LDKEntity entity,
    const char *layer_name, float radius, float height,
    LDKCharacterBlockerResponse response);

/** Accumulate world displacement for the next update. Multiply speed by dt
 * before calling Move. This displacement is additional to velocity * dt. */
//@node category=CharacterMovement
LDK_API bool ldk_character_movement_move(LDKEntity entity, Vec3 displacement);

/** Set upward speed once while grounded. Returns false in the air. */
//@node category=CharacterMovement
LDK_API bool ldk_character_movement_jump(LDKEntity entity, float speed);

/** Replace persistent world velocity, including Y; disables direction mode. */
//@node category=CharacterMovement
LDK_API bool ldk_character_movement_set_velocity(
    LDKEntity entity, Vec3 velocity);

//@node pure category=CharacterMovement
LDK_API Vec3 ldk_character_movement_get_velocity(LDKEntity entity);

/** Results of the last completed update. Jump consumes grounding immediately.
 * Ground entity is null and normal and angle are zero when unsupported. */
//@node pure category=CharacterMovement
LDK_API Vec3 ldk_character_movement_get_displacement(LDKEntity entity);

//@node pure category=CharacterMovement
LDK_API bool ldk_character_movement_is_grounded(LDKEntity entity);

//@node pure category=CharacterMovement
LDK_API bool ldk_character_movement_is_on_wall(LDKEntity entity);

//@node pure category=CharacterMovement
LDK_API bool ldk_character_movement_is_on_ceiling(LDKEntity entity);

//@node pure category=CharacterMovement
LDK_API Vec3 ldk_character_movement_get_ground_normal(LDKEntity entity);

//@node pure category=CharacterMovement
LDK_API LDKEntity ldk_character_movement_get_ground_entity(LDKEntity entity);

/** Last blocking vegetation layer ID, zero when no decoration was hit.
 * The terrain's metadata maps the ID to its name/type. */
LDK_API u64 ldk_character_movement_get_blocking_decoration_layer(LDKEntity entity);

/** Slope in degrees from the horizontal. */
//@node pure category=CharacterMovement
LDK_API float ldk_character_movement_get_slope_angle(LDKEntity entity);

/* Compatibility for saved visual scripts and the former kinematic C API.
 * Keep the original symbol, parameter names, return type and pure flag:
 * Comet hashes these fields into the saved node signature.
 * New code should use ldk_character_movement_* instead. */
//@node category=LegacyCharacterController
LDK_API bool ldk_character_controller_move(LDKEntity entity, Vec3 displacement);

//@node category=LegacyCharacterController
LDK_API bool ldk_character_controller_jump(LDKEntity entity, float speed);

//@node category=LegacyCharacterController
LDK_API bool ldk_character_controller_set_velocity(
    LDKEntity entity, Vec3 velocity);

//@node pure category=LegacyCharacterController
LDK_API Vec3 ldk_character_controller_get_velocity(LDKEntity entity);

//@node pure category=LegacyCharacterController
LDK_API Vec3 ldk_character_controller_get_displacement(LDKEntity entity);

//@node pure category=LegacyCharacterController
LDK_API bool ldk_character_controller_is_grounded(LDKEntity entity);

//@node pure category=LegacyCharacterController
LDK_API bool ldk_character_controller_is_on_wall(LDKEntity entity);

//@node pure category=LegacyCharacterController
LDK_API bool ldk_character_controller_is_on_ceiling(LDKEntity entity);

//@node pure category=LegacyCharacterController
LDK_API Vec3 ldk_character_controller_get_ground_normal(LDKEntity entity);

//@node pure category=LegacyCharacterController
LDK_API LDKEntity ldk_character_controller_get_ground_entity(LDKEntity entity);

//@node pure category=LegacyCharacterController
LDK_API float ldk_character_controller_get_slope_angle(LDKEntity entity);

#ifdef LDK_ENGINE
LDK_API LDKComponentDesc ldk_character_movement_component_desc(u32 capacity);
#endif

#ifdef __cplusplus
}
#endif
#endif
