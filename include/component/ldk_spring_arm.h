/**
 * # Spring arm component
 *
 * Positions and orients its owner relative to another entity. The owner may
 * be a camera or any other entity with a Transform.
 */
#ifndef LDK_SPRING_ARM_H
#define LDK_SPRING_ARM_H

#include <ldk_common.h>
#include <module/ldk_component.h>
#include <module/ldk_entity.h>
#include <stdx/stdx_math.h>

#ifdef __cplusplus
extern "C" {
#endif

/* COMET's stable FNV-1a ID for LDKSpringArmComponent. Using the reflected
 * identity directly avoids a second ID and special scene serialization. */
#define LDK_COMPONENT_TYPE_SPRING_ARM 0x8296452Au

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
  /* Exponential response in inverse seconds. Zero disables damping. */
  //@inspect min=0
  float position_damping;
  //@inspect min=0
  float rotation_damping;

  //@inspect hidden runtime
  bool runtime_initialized;
  //@inspect hidden runtime
  LDKEntity runtime_target;
  //@inspect hidden runtime
  Vec3 runtime_pivot;
  //@inspect hidden runtime
  Quat runtime_rotation;
} LDKSpringArmComponent;

LDK_API LDKSpringArmComponent ldk_spring_arm_component_make_default(void);

/** Set an absolute orbit orientation (radians), yaw about +Y, then pitch
 * about local +X. The caller decides angle limits. */
//@function category=SpringArm
LDK_API bool ldk_spring_arm_set_orbit(LDKEntity entity, float yaw, float pitch);

/** Discard damping history. The next valid system update snaps to the target. */
//@function category=SpringArm
LDK_API bool ldk_spring_arm_reset(LDKEntity entity);

#ifdef LDK_ENGINE
LDK_API LDKComponentDesc ldk_spring_arm_component_desc(u32 initial_capacity);
#endif

#ifdef __cplusplus
}
#endif
#endif
