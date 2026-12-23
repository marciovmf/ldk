#ifndef TFTF_PLAYER_CHARACTER_H
#define TFTF_PLAYER_CHARACTER_H

#include <ldk_common.h>
#include <stdx/stdx_math.h>
#include <stdx/stdx_string.h>
#include <system/ldk_grass_system.h>

//@component
typedef struct TFTFPlayerCharacterComponent
{
  //@begin_group "Movement"
  /* Legacy controller settings. With CharacterMovement, configure base speed,
   * acceleration, slope, and collision on the LDK components instead. */
  //@inspect min=0
  float speed;
  //@inspect min=0
  float acceleration;
  /* Seconds to coast from full speed to rest after input is released. */
  //@inspect min=0
  float inertia;
  /** Maximum walkable terrain inclination in degrees (0 disables limit). */
  //@inspect slider min=0 max=89
  float max_slope_degrees;
  //@end_group

  //@begin_group "Camera"
  /* Legacy Q/E orbit degrees/sec (only without CharacterMovement). */
  //@inspect min=0
  float camera_orbit_speed;
  //@end_group

  //@begin_group "High Grass"
  //@inspect min=0
  float high_grass_height;
  //@inspect min=0
  float high_grass_density_min;
  //@inspect slider min=0 max=1
  float high_grass_speed_scale;
  /* Fraction of tall grass removed per cut: 0 = none, 1 = all. */
  //@inspect slider min=0 max=1
  float grass_cut_density_scale;
  //@end_group

  //@begin_group "Thorns"
  /* Movement multiplier while standing in uncleared thorns. */
  //@inspect slider min=0 max=1
  float thorns_speed_scale;
  /* Thorn density below this value no longer slows movement. */
  //@inspect min=0
  float thorns_density_min;
  /* Fraction of thorns removed per cut: 0 = none, 1 = all. */
  //@inspect slider min=0 max=1
  float thorns_cut_density_scale;
  //@end_group

  //@begin_group "Cutting"
  /* Forward offset from the character to the cut center (metres). */
  //@inspect min=0
  float cut_distance;
  /* Radius of the circular cut area (metres). */
  //@inspect min=0.01
  float cut_radius;
  //@end_group

  //@begin_group "Decoration Interaction"
  /** Forward reach in world units; zero disables target detection. */
  //@inspect min=0
  float decoration_reach;
  /** Half width of the forward interaction corridor. */
  //@inspect min=0
  float decoration_half_width;
  bool decoration_debug;
  //@end_group

  //@begin_group "Decoration Collision"
  bool decoration_collision;
  /** Player footprint radius in world units. */
  //@inspect min=0
  float collision_radius;
  /** Footprint radii before the instance's X/Z scale is applied. */
  //@inspect min=0
  float tree_collision_radius;
  //@inspect min=0
  float boulder_collision_radius;
  //@end_group

  //@begin_group "Tile Movement"
  //@inspect slider min=0 max=1
  float deep_water_speed_scale;
  //@inspect slider min=0 max=1
  float shallow_water_speed_scale;
  //@inspect slider min=0 max=1
  float shore_speed_scale;
  //@inspect slider min=0 max=1
  float dry_speed_scale;
  //@inspect slider min=0 max=1
  float grass_speed_scale;
  //@inspect slider min=0 max=1
  float forest_speed_scale;
  //@inspect slider min=0 max=1
  float mountain_speed_scale;
  //@end_group

  //@begin_group "Runtime"
  /** Target is a transient query result, not a persistent instance ID. */
  //@inspect runtime
  bool decoration_target_valid;
  //@inspect runtime
  XSmallstr decoration_target_layer;
  //@inspect runtime
  Vec3 decoration_target_position;
  //@inspect hidden runtime
  LDKDecorationHit decoration_target;
  //@inspect runtime
  Vec3 velocity;
  //@inspect runtime
  Vec3 aim_direction;
  //@inspect runtime
  float camera_yaw;
  //@inspect hidden runtime
  Vec3 camera_initial_position;
  //@inspect hidden runtime
  Quat camera_initial_rotation;
  //@inspect hidden runtime
  Quat player_initial_rotation;
  //@inspect hidden runtime
  bool camera_initialized;
  //@end_group
} TFTFPlayerCharacterComponent;

bool tftf_player_character_component_register(void);

#endif // TFTF_PLAYER_CHARACTER_H
