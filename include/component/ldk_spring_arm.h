/**
 * # Spring arm component
 *
 * Positions and orients its owner relative to another entity. The owner may
 * be a camera or any other entity with a Transform.
 */
#ifndef LDK_SPRING_ARM_H
#define LDK_SPRING_ARM_H

#include <ldk_common.h>
#include <ldk_builtin_component_info.h>
#include <module/ldk_component.h>
#include <module/ldk_entity.h>
#include <stdx/stdx_math.h>

#define LDK_COMPONENT_TYPE_SPRING_ARM LDK_BUILTIN_COMPONENT_TYPE_SPRING_ARM

#ifdef __cplusplus
extern "C" {
#endif

/** @group ldk.component.spring_arm */
//@component systems=LDKSpringArmSystem
typedef struct LDKSpringArmComponent
{
  /* Null uses the owner's Transform parent. */
  LDKEntity target;
  /* World-space offset from the target pivot, independent of target scale. */
  Vec3 pivot_offset;
  //@inspect min=0
  float length;
  /* The owner looks along -Z; the arm extends along +Z in this orientation. */
  //@inspect widget=EULER
  Quat rotation;
  bool inherit_target_rotation;
  /* Degrees per discrete orbit command; zero disables steps. */
  //@inspect min=0 max=180
  float orbit_step;
  /* Exponential response in inverse seconds. Zero disables damping. */
  //@inspect min=0
  float position_damping;
  //@inspect min=0
  float rotation_damping;

  //@begin_group "Collision"
  bool collision_enabled;
  /* World-space sphere swept from the damped pivot toward the owner. */
  //@inspect min=0.001
  float collision_radius;
  /* Low 16 bits, independent from the camera's visible layers. */
  //@inspect label="Collision Layer Mask"
  u32 collision_layer_mask;
  /* Extra clearance along the arm after the sphere touches a collider. */
  //@inspect min=0
  float collision_margin;
  /* Exponential recovery rate in inverse seconds. Zero restores instantly. */
  //@inspect min=0
  float collision_recovery_speed;
  //@end_group

  //@inspect hidden runtime
  bool runtime_initialized;
  //@inspect hidden runtime
  LDKEntity runtime_target;
  //@inspect hidden runtime
  Vec3 runtime_pivot;
  //@inspect hidden runtime
  Quat runtime_rotation;
  //@inspect hidden runtime
  float runtime_length;
  //@inspect hidden runtime
  bool runtime_shortened;
} LDKSpringArmComponent;

LDK_API LDKSpringArmComponent ldk_spring_arm_component_make_default(void);

/** Set an absolute orbit orientation (radians), yaw about +Y, then pitch
 * about local +X. The caller decides angle limits. */
//@node category=SpringArm
LDK_API bool ldk_spring_arm_set_orbit(LDKEntity entity, float yaw, float pitch);

/** Rotate the requested orbit by steps * orbit_step around +Y.
 * Preserves pitch; damping remains the responsibility of SpringArmSystem. */
//@node category=SpringArm
LDK_API bool ldk_spring_arm_orbit_step(LDKEntity entity, i32 steps);

/** Discard damping history. The next valid system update snaps to the target. */
//@node category=SpringArm
LDK_API bool ldk_spring_arm_reset(LDKEntity entity);

#ifdef LDK_ENGINE
LDK_API LDKComponentDesc ldk_spring_arm_component_desc(u32 initial_capacity);
#endif

#ifdef __cplusplus
}
#endif
#endif
