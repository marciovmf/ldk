#ifndef LDK_CREATURE_H
#define LDK_CREATURE_H

#include <ldk_common.h>
#include <ldk_asset.h>
#include <ldk_mesh_geometry.h>
#include <ldk_builtin_component_info.h>
#include <module/ldk_component.h>

#define LDK_COMPONENT_TYPE_CREATURE LDK_BUILTIN_COMPONENT_TYPE_CREATURE
#define LDK_COMPONENT_TYPE_CREATURE_LIMB LDK_BUILTIN_COMPONENT_TYPE_CREATURE_LIMB
#define LDK_COMPONENT_TYPE_CREATURE_SOCKET LDK_BUILTIN_COMPONENT_TYPE_CREATURE_SOCKET
#define LDK_COMPONENT_TYPE_CREATURE_CHAIN LDK_BUILTIN_COMPONENT_TYPE_CREATURE_CHAIN
#define LDK_COMPONENT_TYPE_CREATURE_CHAIN_NODE LDK_BUILTIN_COMPONENT_TYPE_CREATURE_CHAIN_NODE
#include <stdx/stdx_math.h>
#include <stdx/stdx_array.h>
#include <stdx/stdx_string.h>

/* Add this to the creature root entity, alongside any manually authored mesh.
 * The root must be unparented; its local transform is the creature's world
 * transform. All distances are in mesh/world units (Y is up).
 * Without CharacterMovement, the base action selects a directional MOVE COMMAND.
 * With enabled CharacterMovement, it reports the gait selected from actual travel.
 * No animation keyframes displace the root. FABRIK follows actual travel.
 */
/* Stable numeric values for serialized scene files. These are locomotion
 * commands, not separate IK solvers or per-creature animation clips.
 * Body local +Z is forward, +X is right; STOP (0) is the scene default.
 * The enum itself is serialized and exposed by Comet as a combo box.
 * Do not reorder or renumber these values: existing scenes store 0..4.
 */
//@enum
typedef enum LDKCreatureBaseAction {
  LDK_CREATURE_STOP = 0,
  LDK_CREATURE_WALK_FORWARD = 1,
  LDK_CREATURE_WALK_BACKWARD = 2,
  LDK_CREATURE_STRAFE_LEFT = 3,
  LDK_CREATURE_STRAFE_RIGHT = 4
} LDKCreatureBaseAction;

//@enum
typedef enum LDKCreatureLimbGeometry {
  LDK_CREATURE_LIMB_RIGID = 0,
  LDK_CREATURE_LIMB_SMOOTH = 1,
  LDK_CREATURE_LIMB_STRAIGHT = 2
} LDKCreatureLimbGeometry;

/* Inspector-owned description. Joint position/rotation/scale belong solely to
 * the generated child's Transform; no duplicate anchor coordinates here. */
typedef struct LDKCreatureLimbDefinition {
  //@inspect readonly
  u64 id;
  //@inspect headline
  XSmallstr name;
  //@begin_group "Behavior"
  /** True: world-pinned foot with procedural stepping. False: free target. */
  bool ground_contact;
  /** Groups 0..3 move together, but groups alternate. */
  //@inspect min=0 max=3
  u32 gait_group;
  Vec3 rest_target;
  /** Prefer the elbow/knee on this side of the root-to-target axis. */
  Vec3 bend_hint;
  /** 0: inherit Creature.step_distance. Positive: per-limb override. */
  //@inspect min=0 max=2
  float step_threshold;
  /** 0: inherit Creature.step_height. Positive: per-limb override. */
  //@inspect min=0 max=1
  float step_height;
  /** Optional forward/back local swing for NON-ground limbs. */
  //@inspect min=0 max=1
  float swing_amplitude;
  //@end_group
  //@begin_group "Geometry"
  //@inspect min=0.02 max=4
  float first_length;
  //@inspect min=0.02 max=4
  float second_length;
  //@inspect min=0.002 max=1
  float first_base_width;
  /** 0: inherit root prism_tip_ratio, positive: authored tip width. */
  //@inspect min=0 max=1
  float first_tip_width;
  //@inspect min=0.002 max=1
  float second_base_width;
  /** 0: inherit root prism_tip_ratio, positive: authored tip width. */
  //@inspect min=0 max=1
  float second_tip_width;
  LDKCreatureLimbGeometry geometry_mode;
  /** Zero inherits half the existing first base / second tip width. */
  //@inspect min=0 max=1
  float base_radius;
  //@inspect min=0 max=1
  float tip_radius;
  /** Zero selects eight; used by continuous geometry only. */
  //@inspect min=0 max=32
  u32 radial_segments;
  //@inspect min=0 max=64
  u32 longitudinal_segments;
  /** Independent tube end profiles. Only used for tubular geometry. */
  LDKMeshTubeCap start_cap;
  LDKMeshTubeCap end_cap;
  /** Depth in endpoint radii; zero selects 1.0. */
  //@inspect min=0 max=4
  float start_cap_depth;
  //@inspect min=0 max=4
  float end_cap_depth;
  /** RGBA8; uniform per segment. */
  //@inspect widget=COLOR
  u32 color;
  //@end_group
  //@begin_group "Rendering"
  /** Empty uses the default lit vertex-color material. */
  LDKAssetMaterial material;
  bool casts_shadows;
  //@end_group
  //@begin_group "Pose Preview"
  /** Overrides locomotion/rest in Edit and Play. If disabled, a direct-child
   * empty entity named "IK Target" is used when one exists. Such guides
   * override foot contact while active and can be moved with Comet's gizmo.
   * Action keyframes take priority over guides during Play. */
  bool preview_target_enabled;
  /** Creature-root-local target for preview. */
  Vec3 preview_target;
  //@end_group
} LDKCreatureLimbDefinition;

X_ARRAY_TYPE(LDKCreatureLimbDefinition)
LDK_API void ldk_creature_limb_definition_initialize(void *element);

//@component systems=LDKCreatureSystem
typedef struct LDKCreatureComponent {
  //@begin_group "Actions"
  /** Multiplies the playback rate of limb keyframes; combat owns hit timing. */
  //@inspect slider min=0.1 max=3
  float action_speed_multiplier;
  /** Scale the distance chosen by the EXTERNAL dash/advance controller.
   * The creature IK itself never moves the root for attacks. */
  //@inspect slider min=0.1 max=4
  float dash_distance_multiplier;
  //@end_group
  //@begin_group "Movement"
  /** Base locomotion command selected in the Comet enum combo.
   * STOP leaves the transform alone and allows future custom actions.
   * With CharacterMovement enabled this field instead reports the measured gait.
   * The numeric enum values (0..4) are stable for existing saved scenes.
   */
  LDKCreatureBaseAction base_action;
  /** Linear speed used by directional locomotion commands (world units/s).
   * Actual displacement, not this setting alone, drives the gait speed. */
  //@inspect slider min=0.1 max=5
  float movement_speed;
  /** Visual body elevation reference (world metres), relative to the authored
   * height. Works in Edit and Play. Feet remain on the ground; the physics
   * root, collider and camera are not displaced. */
  //@inspect slider min=0.2 max=4
  float body_height;
  /** Mesh/anchor assembly height before procedural adjustment. Set this to
   * the height used to author the creature. Older scenes with no baseline
   * initialize it from their saved body height. */
  //@inspect min=0 max=5
  float authored_body_height;
  //@end_group
  //@begin_group "Locomotion"
  /** Enable procedural gait and internal movement commands. External
   * CharacterMovement remains independent. Custom actions remain available. */
  bool locomotion_enabled;
  /** Flat floor height relative to the ORIGINAL root translation, usually 0. */
  float ground_y;
  /** World distance before stepping, inherited by limbs with threshold=0. */
  //@inspect slider min=0.05 max=2
  float step_distance;
  /** Step arc height (world units), inherited by limbs with height=0.
   * Zero disables the additional step arc. */
  //@inspect slider min=0 max=1
  float step_height;
  /** Stride in creature-local units, scaled for world travel. */
  //@inspect min=0.05 max=4
  float stride_length;
  /** Step reposition rate relative to actual root translation speed. */
  //@inspect slider min=0.2 max=4
  float step_speed_multiplier;
  //@end_group
  //@begin_group "Geometry"
  /** Uniform scaling of limb cross-sections, including explicit tube radii. */
  //@inspect slider min=0.1 max=3
  float prism_width_scale;
  /** Tip width as proportion of base width when limb tip width is zero. */
  //@inspect slider min=0.01 max=1
  float prism_tip_ratio;
  //@end_group
  //@begin_group "Runtime"
  //@inspect readonly runtime
  u32 visible_limbs;
  //@inspect readonly runtime
  float actual_speed;
  //@end_group
  //@inspect element_type=LDKCreatureLimbDefinition initializer=ldk_creature_limb_definition_initialize max_count=16
  XArray_LDKCreatureLimbDefinition *limbs;
  /* Monotonically increasing identity counter (persisted, never an index). */
  //@inspect readonly
  u64 next_limb_id;
} LDKCreatureComponent;

/* Apply staged definitions to authored direct children. Existing anchors and
 * attached entities are preserved. Returns false on invalid/unsafe changes. */
LDK_API bool ldk_creature_apply(LDKEntity entity);
/* Import the existing direct-child limbs into an empty definition list. */
LDK_API bool ldk_creature_import_limbs(LDKEntity entity);

//@editor_callback component=LDKCreatureComponent flags=Manual label=Apply
LDK_API void ldk_creature_editor_apply(LDKEntity entity, float dt);
//@editor_callback component=LDKCreatureComponent flags=Manual label=Import_Existing_Limbs
LDK_API void ldk_creature_editor_import_limbs(LDKEntity entity, float dt);


/* Add one to each DIRECT CHILD of a creature root. The child's position
 * locates the root/hip/shoulder joint. Meshes are generated at runtime.
 * rest_target and bend_hint are expressed in CREATURE-ROOT local coordinates,
 * not relative to the limb anchor. No semantic arm/leg distinction exists.
 */


//@component
typedef struct LDKCreatureLimbComponent {
  //@begin_group "Behavior"
  /** True: world-pinned foot with procedural stepping. False: free target. */
  //@inspect readonly
  bool ground_contact;
  /** Groups 0..3 move together, but groups alternate. */
  //@inspect readonly min=0 max=3
  u32 gait_group;
  //@inspect readonly
  Vec3 rest_target;
  /** Prefer the elbow/knee on this side of the root-to-target axis. */
  //@inspect readonly
  Vec3 bend_hint;
  /** 0: inherit Creature.step_distance. Positive: per-limb override. */
  //@inspect readonly min=0 max=2
  float step_threshold;
  /** 0: inherit Creature.step_height. Positive: per-limb override. */
  //@inspect readonly min=0 max=1
  float step_height;
  /** Optional forward/back local swing for NON-ground limbs. */
  //@inspect readonly min=0 max=1
  float swing_amplitude;
  //@end_group
  //@begin_group "Geometry"
  //@inspect readonly min=0.02 max=4
  float first_length;
  //@inspect readonly min=0.02 max=4
  float second_length;
  //@inspect readonly min=0.002 max=1
  float first_base_width;
  /** 0: inherit root prism_tip_ratio, positive: authored tip width. */
  //@inspect readonly min=0 max=1
  float first_tip_width;
  //@inspect readonly min=0.002 max=1
  float second_base_width;
  /** 0: inherit root prism_tip_ratio, positive: authored tip width. */
  //@inspect readonly min=0 max=1
  float second_tip_width;
  //@inspect readonly
  LDKCreatureLimbGeometry geometry_mode;
  /** Zero inherits half the existing first base / second tip width. */
  //@inspect readonly min=0 max=1
  float base_radius;
  //@inspect readonly min=0 max=1
  float tip_radius;
  /** Zero selects eight; used by continuous geometry only. */
  //@inspect readonly min=0 max=32
  u32 radial_segments;
  //@inspect readonly min=0 max=64
  u32 longitudinal_segments;
  /** Independent tube end profiles. Only used for tubular geometry. */
  //@inspect readonly
  LDKMeshTubeCap start_cap;
  //@inspect readonly
  LDKMeshTubeCap end_cap;
  /** Depth in endpoint radii; zero selects 1.0. */
  //@inspect readonly min=0 max=4
  float start_cap_depth;
  //@inspect readonly min=0 max=4
  float end_cap_depth;
  /** RGBA8; uniform per segment. */
  //@inspect readonly widget=COLOR
  u32 color;
  //@end_group
  //@begin_group "Rendering"
  /** Authored on the root limb definition. */
  //@inspect readonly
  LDKAssetMaterial material;
  //@inspect readonly
  bool casts_shadows;
  //@end_group
  //@begin_group "Pose Preview"
  /** Overrides locomotion/rest in Edit and Play. If disabled, a direct-child
   * empty entity named "IK Target" is used when one exists. Such guides
   * override foot contact while active and can be moved with Comet's gizmo.
   * Action keyframes take priority over guides during Play. */
  //@inspect readonly
  bool preview_target_enabled;
  /** Creature-root-local target for preview. */
  //@inspect readonly
  Vec3 preview_target;
  //@end_group
  /* Root-local authoring identity; zero denotes a legacy unmanaged limb. */
  //@inspect readonly
  u64 managed_limb_id;
} LDKCreatureLimbComponent;

/* Optional DIRECT CHILD of a limb anchor, which can itself own arbitrary
 * manually modelled descendants (weapon, claws, ornaments). At runtime the
 * socket is positioned at the solved tip. It can optionally follow the
 * final link orientation, then add the authored socket rotation and action.
 */
//@component
typedef struct LDKCreatureSocketComponent {
  /** Orient the socket's local +Y along the final link. Keep disabled for
   * ornaments whose orientation should remain fixed relative to the anchor. */
  bool align_with_final_segment;
} LDKCreatureSocketComponent;

/* Direct child of a creature root; its transform anchors and orients a
 * chain. Direct children with ChainNode define the ordered anatomy.
 * Local -Z is the rest direction. Node zero local position is the head input.
 * Wave motion is independent of root travel. */
//@component
typedef struct LDKCreatureChainComponent {
  /** Keep previous world-space body positions and pull them behind node zero.
   * When false, use the authored traveling wave. */
  bool follow_head;
  bool animation_enabled;
  //@inspect min=0 max=180
  float wave_amplitude;
  //@inspect min=0 max=10
  float wave_frequency;
  //@inspect min=0.01 max=20
  float wave_length;
  //@inspect min=0 max=2
  float amplitude_start;
  //@inspect min=0 max=2
  float amplitude_end;
  /** Initial phase in radians; also used in Edit mode. */
  float phase;
  //@inspect min=3 max=64
  u32 radial_segments;
  /** Independent tube end profiles. Only used for tubular geometry. */
  LDKMeshTubeCap start_cap;
  LDKMeshTubeCap end_cap;
  /** Depth in endpoint radii; zero selects 1.0. */
  //@inspect min=0 max=4
  float start_cap_depth;
  //@inspect min=0 max=4
  float end_cap_depth;
  //@inspect widget=COLOR
  u32 color;
  //@begin_group "Rendering"
  /** Empty uses the default lit vertex-color material. */
  LDKAssetMaterial material;
  bool casts_shadows;
  //@end_group
} LDKCreatureChainComponent;

/* Order must be contiguous, starting at zero. Node zero anchors the chain.
 * length is ignored at index zero. Angle limits the outgoing segment
 * relative to the incoming one; zero is rigid, 180 unrestricted.
 * Node zero local position is caller-controlled. All other positions and
 * all node rotations follow the solved chain in Play (for attachments). */
//@component
typedef struct LDKCreatureChainNodeComponent {
  //@inspect min=0 max=64
  u32 index;
  //@inspect min=0.01 max=10
  float length;
  //@inspect min=0.001 max=5
  float radius;
  //@inspect min=0 max=180
  float max_bend_angle;
} LDKCreatureChainNodeComponent;

#ifdef LDK_ENGINE
LDKComponentDesc ldk_creature_component_desc(u32 initial_capacity);
LDKComponentDesc ldk_creature_limb_component_desc(u32 initial_capacity);
LDKComponentDesc ldk_creature_socket_component_desc(u32 initial_capacity);
LDKComponentDesc ldk_creature_chain_component_desc(u32 initial_capacity);
LDKComponentDesc ldk_creature_chain_node_component_desc(u32 initial_capacity);
#endif

#endif
