#ifndef LDK_CREATURE_SYSTEM_H
#define LDK_CREATURE_SYSTEM_H

#include <ldk_common.h>
#include <component/ldk_creature.h>
#include <module/ldk_entity.h>
#include <module/ldk_system.h>
#include <stdx/stdx_math.h>

#define LDK_CREATURE_MAX_LIMBS 16u
#define LDK_CREATURE_MAX_KEYFRAMES 8u

/* A motion is simply root-local or world-space targets over time. Keyframe
 * times are seconds from the start, strictly increasing, beginning at zero.
 * FABRIK solves the intermediate poses automatically. No velocity is written
 * to the creature root; combat/movement code owns actual displacement.
 */
typedef struct LDKCreatureKeyframe {
  float time;
  Vec3 target;
  /* Optional relative socket orientation. When false, keep the authored
   * orientation. Specify it on successive keys to interpolate weapon turns. */
  bool rotate_socket;
  Quat socket_rotation;
} LDKCreatureKeyframe;

typedef enum LDKCreatureTargetSpace {
  LDK_CREATURE_TARGET_ROOT_LOCAL = 0,
  LDK_CREATURE_TARGET_WORLD = 1
} LDKCreatureTargetSpace;

/* Only valid after LDKCreatureSystem has initialized the limb (first PLAY
 * update). Plays an owned COPY of keys; caller may release the input array.
 * For multi-limb actions, call once for each limb in the same game frame.
 */
LDK_API bool ldk_creature_limb_play(LDKEntity limb,
    const LDKCreatureKeyframe *frames, u32 count,
    LDKCreatureTargetSpace space);
LDK_API void ldk_creature_limb_stop(LDKEntity limb);

/* Used by the external dash/advance controller. No implicit displacement is
 * performed by the FABRIK/action system; returns 1 for non-creatures. */
LDK_API float ldk_creature_dash_distance_multiplier_get(LDKEntity creature);

/* Query solved root-local locations. Socket entities are optional. */
LDK_API bool ldk_creature_limb_tip_local_get(LDKEntity limb,Vec3 *out);
LDK_API bool ldk_creature_limb_socket_get(LDKEntity limb,LDKEntity *out);

int ldk_creature_system_initialize(void *data);
void ldk_creature_system_update(void *data,const LDKEntityGroup *group,float dt);
void ldk_creature_system_terminate(void *data);

/* Called by Comet only in Edit mode. Never invokes locomotion/update. */
//@editor_callback system=LDKCreatureSystem flags=OnEditorUpdate
LDK_API void ldk_creature_editor_update(u64 system_id,void *data,float dt);

/* Internal renderer query: world Y displacement of a body mesh. Generated
 * limb meshes and solved socket attachments are excluded. Does not mutate
 * any entity transform. */
LDK_API float ldk_creature_mesh_height_offset_get(LDKEntity entity);

/* Release editor preview state before scene/engine teardown. */
LDK_API void ldk_creature_editor_preview_release(void);

/* This system does not create bodies. Base locomotion COMMANDS can move the
 * root while custom action keyframes never do. In game, collision/navigation
 * must own movement; if CharacterMovement is enabled, this system runs after
 * it and selects the base action from actual travel without translating the root.
 * Authored child transforms define anchors; mesh children are runtime-only. */
//@system name=LDKCreatureSystem components=LDK_COMPONENT_TYPE_CREATURE initialize=ldk_creature_system_initialize update=ldk_creature_system_update terminate=ldk_creature_system_terminate flags=LDK_SYSTEM_FLAG_ENABLED|LDK_SYSTEM_FLAG_ENGINE_NATIVE bucket=LDK_SYSTEM_BUCKET_POST_UPDATE order=75
typedef struct LDKCreatureSystem {
  //@begin_group "Runtime"
  //@inspect readonly runtime
  u32 active_creatures;
  //@inspect readonly runtime
  u32 active_limbs;
  //@end_group
} LDKCreatureSystem;

#endif
