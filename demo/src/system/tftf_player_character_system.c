#include "tftf_player_character_system.h"

#include "tftf_island_system.h"
#include "../component/tftf_player_character.h"

#include <component/ldk_camera.h>
#include <component/ldk_character_controller.h>
#include <component/ldk_character_movement.h>
#include <component/ldk_creature.h>
#include <component/ldk_spring_arm.h>
#include <ldk_input_action.h>
#include <component/ldk_terrain_follower.h>
#include <component/ldk_terrain_component.h>
#include <component/ldk_transform.h>
#include <generated_component_metadata.h>
#include <ldk.h>
#include <ldk_debug_draw.h>
#include <ldk_raycast.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>
#include <system/ldk_terrain_system.h>
#include <stdx/stdx_math.h>

#include <math.h>
#include <string.h>

typedef struct TFTFPlayerCameraSearch
{
  LDKEntity player;
  LDKEntity camera;
} TFTFPlayerCameraSearch;

static bool s_player_camera_search(LDKEntity entity, void *user)
{
  TFTFPlayerCameraSearch *search = (TFTFPlayerCameraSearch *)user;
  LDKEntity parent;
  LDKCamera *camera;

  if (!search)
  {
    return false;
  }

  camera = (LDKCamera *)ldk_ecs_component_get(
      entity, LDK_COMPONENT_TYPE_CAMERA);
  if (!camera || !camera->enabled || camera->role != LDK_CAMERA_ROLE_MAIN)
  {
    return true;
  }

  parent = ldk_transform_get_parent(entity);
  const LDKSpringArmComponent *arm = ldk_ecs_component_get_const(
      entity, LDK_COMPONENT_TYPE_SPRING_ARM);
  if ((parent.index == search->player.index &&
       parent.version == search->player.version) ||
      (arm && ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_SPRING_ARM) &&
       arm->target.index == search->player.index &&
       arm->target.version == search->player.version))
  {
    search->camera = entity;
    return false;
  }

  return true;
}

static LDKEntity s_player_camera_find(LDKEntity player)
{
  TFTFPlayerCameraSearch search = {0};

  search.player = player;
  search.camera = x_handle_null();
  (void)ldk_ecs_entity_foreach(s_player_camera_search, &search);
  return search.camera;
}

static Vec3 s_move_towards(Vec3 current, Vec3 target, float max_delta)
{
  Vec3 delta = vec3_sub(target, current);
  float distance = vec3_len(delta);

  if (distance <= max_delta || distance <= STDXM_EPS)
  {
    return target;
  }

  return vec3_add(current, vec3_mul(delta, max_delta / distance));
}

static Vec3 s_player_input_direction(
    LDKKeyboardState *keyboard, const Mat4 *camera_world)
{
  Vec3 direction = vec3_make(0.0f, 0.0f, 0.0f);
  Vec3 right = vec3_make(1.0f, 0.0f, 0.0f);
  Vec3 forward = vec3_make(0.0f, 0.0f, -1.0f);
  float horizontal = 0.0f;
  float vertical = 0.0f;

  if (!keyboard)
  {
    return direction;
  }

  if (ldk_input_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_A))
  {
    horizontal -= 1.0f;
  }
  if (ldk_input_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_D))
  {
    horizontal += 1.0f;
  }
  if (ldk_input_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_W))
  {
    vertical += 1.0f;
  }
  if (ldk_input_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_S))
  {
    vertical -= 1.0f;
  }

  if (camera_world)
  {
    right = vec3_make(camera_world->m[0], 0.0f, camera_world->m[2]);
    forward = vec3_make(-camera_world->m[8], 0.0f,
        -camera_world->m[10]);
    if (vec3_len2(right) <= STDXM_EPS * STDXM_EPS ||
        vec3_len2(forward) <= STDXM_EPS * STDXM_EPS)
    {
      return direction;
    }
    right = vec3_norm(right);
    forward = vec3_norm(forward);
  }

  direction = vec3_add(vec3_mul(right, horizontal),
      vec3_mul(forward, vertical));
  if (vec3_len2(direction) > 1.0f)
  {
    direction = vec3_norm(direction);
  }

  return direction;
}

static float s_finite_non_negative(float value, float fallback)
{
  return isfinite(value) ? float_max(value, 0.0f) : fallback;
}

static float s_tile_speed_scale(
    const TFTFPlayerCharacterComponent *player, TFTFIslandTileKind tile)
{
  float speed_scale = 1.0f;

  switch (tile)
  {
  case TFTF_ISLAND_TILE_DEEP_WATER:
    speed_scale = player->deep_water_speed_scale;
    break;
  case TFTF_ISLAND_TILE_SHALLOW_WATER:
    speed_scale = player->shallow_water_speed_scale;
    break;
  case TFTF_ISLAND_TILE_SHORE:
    speed_scale = player->shore_speed_scale;
    break;
  case TFTF_ISLAND_TILE_DRY:
    speed_scale = player->dry_speed_scale;
    break;
  case TFTF_ISLAND_TILE_GRASS:
    speed_scale = player->grass_speed_scale;
    break;
  case TFTF_ISLAND_TILE_FOREST:
    speed_scale = player->forest_speed_scale;
    break;
  case TFTF_ISLAND_TILE_MOUNTAIN:
    speed_scale = player->mountain_speed_scale;
    break;
  default:
    break;
  }

  return s_finite_non_negative(speed_scale, 1.0f);
}

static bool s_entity_world_position(LDKEntity entity, Vec3 *out_position)
{
  Mat4 world;

  if (!out_position || !ldk_scenegraph_update_entity(entity) ||
      !ldk_transform_get_world_matrix(entity, &world))
  {
    return false;
  }

  *out_position = vec3_make(world.m[12], world.m[13], world.m[14]);
  return true;
}

static float s_environment_speed_scale(LDKEntity entity,
    const TFTFPlayerCharacterComponent *player)
{
  Vec3 position;
  TFTFIslandTileKind tile;
  float speed_scale = 1.0f;
  float density;
  float min_height;

  if (!player || !s_entity_world_position(entity, &position))
  {
    return 1.0f;
  }

  if (!tftf_island_tile_kind_at(position, &tile))
  {
    return 1.0f;
  }

  speed_scale = s_tile_speed_scale(player, tile);

  if (tftf_island_grass_state_at(position, &density, &min_height) &&
      isfinite(density) && isfinite(min_height))
  {
    if (tile == TFTF_ISLAND_TILE_THORNS)
    {
      /* Low residual density is no longer an obstacle after cutting. */
      if (density >= s_finite_non_negative(player->thorns_density_min, 0.0f))
      {
        speed_scale *= s_finite_non_negative(
            player->thorns_speed_scale, 1.0f);
      }
    }
    else if (min_height >= s_finite_non_negative(
                 player->high_grass_height, 0.0f) &&
        density >= s_finite_non_negative(
            player->high_grass_density_min, 0.0f))
    {
      speed_scale *= s_finite_non_negative(
          player->high_grass_speed_scale, 1.0f);
    }
  }

  return isfinite(speed_scale) ? float_max(speed_scale, 0.0f) : 1.0f;
}

static bool s_player_face_direction(LDKEntity entity, Vec3 direction)
{
  if (vec3_len2(direction) <= STDXM_EPS * STDXM_EPS)
  {
    return false;
  }

  Quat facing = quat_axis_angle(vec3_make(0.0f, 1.0f, 0.0f),
      atan2f(-direction.x, -direction.z));
  return ldk_transform_set_local_rotation(entity, facing);
}

static void s_player_cut_vegetation(LDKEntity entity,
    const TFTFPlayerCharacterComponent *player)
{
  TFTFIslandTileKind tile;
  Mat4 world;
  Vec3 forward;
  Vec3 target;
  float density;
  float min_height;
  float cut_strength;
  float distance;

  if (!player || !ldk_scenegraph_update_entity(entity) ||
      !ldk_transform_get_world_matrix(entity, &world))
  {
    return;
  }

  distance = s_finite_non_negative(player->cut_distance, 1.0f);
  float forward_z = ldk_ecs_component_is_enabled(entity,
      LDK_COMPONENT_TYPE_CREATURE) ? 1.0f : -1.0f;
  forward = mat4_mul_dir(world, vec3_make(0.0f, 0.0f, forward_z));
  forward.y = 0.0f;
  if (distance <= 0.0f || vec3_len2(forward) <= STDXM_EPS * STDXM_EPS)
  {
    return;
  }

  forward = vec3_norm(forward);
  target = vec3_add(vec3_make(world.m[12], world.m[13], world.m[14]),
      vec3_mul(forward, distance));
  if (!tftf_island_tile_kind_at(target, &tile) ||
      !tftf_island_grass_state_at(target, &density, &min_height) ||
      !isfinite(density) || !isfinite(min_height) || density <= 0.0f)
  {
    return;
  }

  if (tile == TFTF_ISLAND_TILE_THORNS)
  {
    cut_strength = player->thorns_cut_density_scale;
  }
  else
  {
    if (min_height < s_finite_non_negative(player->high_grass_height, 0.0f))
    {
      return;
    }
    cut_strength = player->grass_cut_density_scale;
  }

  /* The island operation multiplies the density that remains, rather than
   * the fraction removed. A strength of 0 leaves it untouched; 1 clears it. */
  cut_strength = isfinite(cut_strength)
      ? float_clamp(cut_strength, 0.0f, 1.0f) : 0.0f;
  if (cut_strength > 0.0f)
  {
    (void)tftf_island_grass_density_multiply_at(
        target, 1.0f - cut_strength);
  }
}

/* Keep the camera's orbit in world space even while the player turns to aim.
 * The initial camera transform and initial player rotation are read from the
 * authored scene; no camera entity or scene changes are created at runtime. */
static bool s_player_camera_orbit(LDKEntity entity, LDKEntity camera,
    TFTFPlayerCharacterComponent *player, float orbit_delta)
{
  Quat player_rotation;
  Quat baseline;
  Quat desired_camera_rotation;
  Quat inverse_player;
  Vec3 desired_camera_position;

  if (!player || x_handle_is_null(camera) ||
      !ldk_transform_get_local_rotation(entity, &player_rotation))
  {
    return false;
  }

  if (!player->camera_initialized)
  {
    if (!ldk_transform_get_local_position(
            camera, &player->camera_initial_position) ||
        !ldk_transform_get_local_rotation(
            camera, &player->camera_initial_rotation))
    {
      return false;
    }
    player->player_initial_rotation = player_rotation;
    player->camera_initialized = true;
  }

  player->camera_yaw += orbit_delta;
  if (fabsf(player->camera_yaw) > 2.0f * STDXM_PI)
  {
    player->camera_yaw = fmodf(player->camera_yaw, 2.0f * STDXM_PI);
  }

  baseline = quat_mul(player->player_initial_rotation,
      quat_axis_angle(vec3_make(0.0f, 1.0f, 0.0f), player->camera_yaw));
  inverse_player = quat_inverse(player_rotation);
  desired_camera_position = quat_mul_vec3(quat_mul(inverse_player, baseline),
      player->camera_initial_position);
  desired_camera_rotation = quat_mul(quat_mul(inverse_player, baseline),
      player->camera_initial_rotation);

  return ldk_transform_set_local_position(camera, desired_camera_position) &&
      ldk_transform_set_local_rotation(camera, desired_camera_rotation) &&
      ldk_scenegraph_update_entity(camera);
}

static bool s_player_cursor_aim(LDKEntity entity, LDKEntity camera,
    LDKMouseState *mouse, Vec3 *out_direction, Vec3 *out_position)
{
  const LDKConfig *config = ldk_engine_config_get();
  LDKCamera *camera_component;
  LDKPoint cursor;
  Vec3 player_position;
  Vec3 plane_position;
  Vec3 camera_position;
  const LDKTerrainFollowerComponent *follower;
  Vec3 ray_origin;
  Vec3 ray_direction;
  Mat4 camera_world;
  Mat4 projection;
  LDKRay ray;
  LDKRaycastHit hit;
  float ndc_x;
  float ndc_y;
  float aspect;

  if (!config || !mouse || !out_direction || !out_position ||
      config->resolution_width <= 0 || config->resolution_height <= 0 ||
      x_handle_is_null(camera))
  {
    return false;
  }

  cursor = ldk_input_mouse_cursor(mouse);
  if (cursor.x < 0 || cursor.y < 0 ||
      cursor.x >= config->resolution_width ||
      cursor.y >= config->resolution_height)
  {
    return false;
  }

  camera_component = (LDKCamera *)ldk_ecs_component_get(
      camera, LDK_COMPONENT_TYPE_CAMERA);
  if (!camera_component || !s_entity_world_position(entity, &player_position) ||
      !ldk_scenegraph_update_entity(camera) ||
      !ldk_camera_get_world_matrix(camera, &camera_world))
  {
    return false;
  }

  aspect = (float)config->resolution_width / (float)config->resolution_height;
  if (!ldk_camera_get_projection_matrix(camera, aspect, &projection))
  {
    return false;
  }

  ndc_x = 2.0f * ((float)cursor.x + 0.5f) /
      (float)config->resolution_width - 1.0f;
  ndc_y = 1.0f - 2.0f * ((float)cursor.y + 0.5f) /
      (float)config->resolution_height;
  camera_position = vec3_make(camera_world.m[12],
      camera_world.m[13], camera_world.m[14]);

  if (camera_component->projection == LDK_CAMERA_PROJECTION_ORTHOGRAPHIC)
  {
    Vec3 local_offset = vec3_make(ndc_x /
        projection.m[0], ndc_y / projection.m[5], 0.0f);
    ray_origin = vec3_add(camera_position,
        mat4_mul_dir(camera_world, local_offset));
    ray_direction = mat4_mul_dir(camera_world,
        vec3_make(0.0f, 0.0f, -1.0f));
  }
  else
  {
    ray_origin = camera_position;
    ray_direction = mat4_mul_dir(camera_world,
        vec3_make(ndc_x / projection.m[0],
            ndc_y / projection.m[5], -1.0f));
  }

  /* Aim at the player's ground plane rather than the capsule's pivot. */
  plane_position = player_position;
  follower = (const LDKTerrainFollowerComponent *)ldk_ecs_component_get_const(
      entity, LDK_COMPONENT_TYPE_TERRAIN_FOLLOWER);
  if (follower && isfinite(follower->height_offset))
  {
    plane_position.y -= follower->height_offset;
  }

  if (!ldk_ray_make(ray_origin, ray_direction, &ray) ||
      !ldk_raycast_plane(ray, plane_position,
          vec3_make(0.0f, 1.0f, 0.0f), &hit))
  {
    return false;
  }

  *out_direction = vec3_sub(hit.position, player_position);
  out_direction->y = 0.0f;
  if (vec3_len2(*out_direction) <= STDXM_EPS * STDXM_EPS)
  {
    return false;
  }

  *out_direction = vec3_norm(*out_direction);
  *out_position = hit.position;
  return true;
}

/* The prefab owns every visual property of the aim marker. */
static void s_aim_marker_entity_destroy(LDKEntity entity)
{
  /* ECS entity destruction is not recursive. Destroy prefab descendants
   * before their parents so stopping/restarting Play does not leave entities. */
  LDKTransform *transform = (LDKTransform *)ldk_ecs_component_get(
      entity, LDK_COMPONENT_TYPE_TRANSFORM);
  if (transform)
  {
    LDKEntity child = transform->first_child;
    while (!x_handle_is_null(child))
    {
      LDKTransform *child_transform = (LDKTransform *)ldk_ecs_component_get(
          child, LDK_COMPONENT_TYPE_TRANSFORM);
      LDKEntity next = child_transform
          ? child_transform->next_sibling : x_handle_null();
      s_aim_marker_entity_destroy(child);
      child = next;
    }
  }
  ldk_ecs_entity_destroy(entity);
}

static void s_aim_marker_destroy(TFTFPlayerCharacter *system)
{
  if (!system || !system->aim_marker_created)
  {
    return;
  }
  s_aim_marker_entity_destroy(system->aim_marker_entity);
  system->aim_marker_entity = x_handle_null();
  system->aim_marker_bound_prefab = ldk_asset_prefab_null();
  system->aim_marker_created = false;
}

/* Keep the aim prefab alive for the whole Play session. Without aiming, its
 * transform is parked below the terrain and the terrain follower is disabled.
 * Re-enabling the follower lets the normal terrain system restore its height. */
#define TFTF_AIM_MARKER_HIDDEN_Y (-1000.0f)

static void s_aim_marker_hide(LDKEntity entity)
{
  Vec3 position;

  if (ldk_ecs_component_is_enabled(
          entity, LDK_COMPONENT_TYPE_TERRAIN_FOLLOWER))
  {
    (void)ldk_ecs_component_enabled_set(
        entity, LDK_COMPONENT_TYPE_TERRAIN_FOLLOWER, false);
  }

  if (ldk_transform_get_local_position(entity, &position) &&
      position.y != TFTF_AIM_MARKER_HIDDEN_Y)
  {
    position.y = TFTF_AIM_MARKER_HIDDEN_Y;
    (void)ldk_transform_set_local_position(entity, position);
  }
}

static void s_aim_marker_update(TFTFPlayerCharacter *system,
    bool aiming, Vec3 target)
{
  LDKAssetManager *assets;
  LDKAssetPrefab prefab;
  LDKEntity marker;
  Vec3 position;
  bool follows_terrain;

  if (!system)
  {
    return;
  }

  assets = (LDKAssetManager *)ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  prefab = system->aim_marker_prefab;
  if (!assets || !ldk_asset_manager_prefab_is_alive(assets, prefab))
  {
    s_aim_marker_destroy(system);
    return;
  }

  /* Rebuild only when the configured asset changes, never on aim toggles. */
  if (system->aim_marker_created &&
      (system->aim_marker_bound_prefab.h.index != prefab.h.index ||
          system->aim_marker_bound_prefab.h.version != prefab.h.version))
  {
    s_aim_marker_destroy(system);
  }

  if (!system->aim_marker_created)
  {
    LDKEntity instance = ldk_ecs_prefab_instantiate(prefab);
    if (x_handle_is_null(instance))
    {
      return;
    }
    system->aim_marker_entity = instance;
    system->aim_marker_bound_prefab = prefab;
    system->aim_marker_created = true;
  }

  marker = system->aim_marker_entity;
  if (!aiming)
  {
    s_aim_marker_hide(marker);
    return;
  }

  if (!ldk_transform_get_local_position(marker, &position))
  {
    s_aim_marker_destroy(system);
    return;
  }

  follows_terrain = ldk_ecs_component_get_const(
      marker, LDK_COMPONENT_TYPE_TERRAIN_FOLLOWER) != NULL;

  position.x = target.x;
  position.z = target.z;
  if (!follows_terrain)
  {
    /* Optional fallback for prefabs without a TerrainFollower. */
    position.y = target.y;
  }

  if (!ldk_transform_set_local_position(marker, position))
  {
    s_aim_marker_destroy(system);
    return;
  }

  if (follows_terrain && !ldk_ecs_component_is_enabled(
          marker, LDK_COMPONENT_TYPE_TERRAIN_FOLLOWER))
  {
    (void)ldk_ecs_component_enabled_set(
        marker, LDK_COMPONENT_TYPE_TERRAIN_FOLLOWER, true);
  }
}

/* Temporary lifecycle test: track only the trees removed by this system. */
#define TFTF_TREE_TEST_MAX_PENDING 64u
#define TFTF_TREE_TEST_DELAY 5.0f

typedef struct TFTFTreeTestPending
{
  LDKDecorationId id;
  float remaining;
} TFTFTreeTestPending;

static TFTFTreeTestPending s_tree_test_pending[TFTF_TREE_TEST_MAX_PENDING];
static u32 s_tree_test_count;

static void s_tree_test_update(float dt)
{
  u32 i = 0u;
  while (i < s_tree_test_count)
  {
    TFTFTreeTestPending *pending = &s_tree_test_pending[i];
    pending->remaining -= dt;
    if (pending->remaining <= 0.0f &&
        ldk_decoration_restore(pending->id))
    {
      s_tree_test_pending[i] = s_tree_test_pending[--s_tree_test_count];
      continue;
    }
    ++i;
  }
}

static void s_tree_test_clear(void)
{
  for (u32 i = 0u; i < s_tree_test_count; ++i)
  {
    (void)ldk_decoration_restore(s_tree_test_pending[i].id);
  }
  s_tree_test_count = 0u;
}

int tftf_player_character_system_initialize(void *data)
{
  TFTFPlayerCharacter *system = (TFTFPlayerCharacter *)data;

  if (!system)
  {
    return -1;
  }

  s_tree_test_clear();
  if (!ldk_input_action_define("TFTF.Camera.Orbit", LDK_INPUT_ACTION_AXIS2D,
          true) ||
      !ldk_input_action_bind("TFTF.Camera.Orbit", (LDKInputBinding){
          .type = LDK_INPUT_BINDING_MOUSE_DELTA, .scale = {1.0f, 1.0f}}))
  {
    ldk_log_warning("TFTF: could not register mouse orbit action.");
  }
  system->aim_marker_entity = x_handle_null();
  system->aim_marker_bound_prefab = ldk_asset_prefab_null();
  system->aim_marker_created = false;
  return 0;
}

void tftf_player_character_system_terminate(void *data)
{
  TFTFPlayerCharacter *system = (TFTFPlayerCharacter *)data;

  if (!system)
  {
    return;
  }

  s_tree_test_clear();
  s_aim_marker_destroy(system);
}

/* The terrain's geometric triangle normal is the authority for walking.
 * Use short segments so a large frame step cannot tunnel through a cliff. */
static bool s_slope_segment_walkable(Vec3 origin, Vec3 destination,
    float max_slope_degrees)
{
  if (max_slope_degrees <= 0.0f || !ldk_terrain_system_is_active())
  {
    return true;
  }

  float dx = destination.x - origin.x;
  float dz = destination.z - origin.z;
  float distance = sqrtf(dx * dx + dz * dz);
  u32 steps = (u32)ceilf(distance / 0.4f);
  if (steps == 0u)
  {
    return true;
  }

  const float min_normal_y = cosf(max_slope_degrees *
      (STDXM_PI / 180.0f));
  for (u32 i = 1u; i <= steps; ++i)
  {
    float t = (float)i / (float)steps;
    Vec3 normal;
    if (!ldk_terrain_normal_at_world(origin.x + dx * t,
            origin.z + dz * t, &normal))
    {
      /* No heightfield: retain the controller's existing behavior. */
      continue;
    }
    if (normal.y < min_normal_y)
    {
      return false;
    }
  }
  return true;
}

/* The island owns the terrain selection. Query results are transient values,
 * and no decoration becomes an ECS entity just because it is nearby. */
typedef struct TFTFPlayerDecorationQuery
{
  LDKEntity terrain_entity;
  const LDKTerrain *terrain;
  const TFTFPlayerCharacterComponent *player;
  float max_radius;
} TFTFPlayerDecorationQuery;

static float s_decoration_base_radius(const LDKTerrainVegetationLayer *layer,
    const TFTFPlayerCharacterComponent *player)
{
  const char *name = x_smallstr_cstr(&layer->type.name);
  if (layer->type.kind == LDK_GRASS_LAYER_TREE)
  {
    return s_finite_non_negative(player->tree_collision_radius, 0.0f);
  }
  if (layer->type.kind == LDK_GRASS_LAYER_DECORATION &&
      strcmp(name, "boulders") == 0)
  {
    return s_finite_non_negative(player->boulder_collision_radius, 0.0f);
  }
  return 0.0f;
}

static bool s_decoration_query_prepare(
    const TFTFPlayerCharacterComponent *player,
    TFTFPlayerDecorationQuery *query)
{
  if (!tftf_island_terrain_entity_get(&query->terrain_entity))
  {
    return false;
  }
  const LDKTerrainComponent *component = ldk_ecs_component_get_const(
      query->terrain_entity, LDK_COMPONENT_TYPE_TERRAIN);
  if (!component)
  {
    return false;
  }
  query->terrain = &component->terrain;
  query->player = player;
  query->max_radius = 0.0f;
  for (u32 i = 0u; i < query->terrain->vegetation_layer_count; ++i)
  {
    const LDKTerrainVegetationLayer *layer =
        &query->terrain->vegetation_layers[i];
    const float base = s_decoration_base_radius(layer, player);
    /* The GrassSystem composes each world transform from the layer's
     * scale range. Include the largest possible footprint in broad phase. */
    const float scale = float_max(layer->type.scale_max.x,
        layer->type.scale_max.z);
    query->max_radius = float_max(query->max_radius,
        base * s_finite_non_negative(scale, 0.0f));
  }
  return true;
}

static const LDKTerrainVegetationLayer *s_decoration_layer_find(
    const TFTFPlayerDecorationQuery *query, u64 id)
{
  for (u32 i = 0u; i < query->terrain->vegetation_layer_count; ++i)
  {
    const LDKTerrainVegetationLayer *layer =
        &query->terrain->vegetation_layers[i];
    if (layer->id == id)
    {
      return layer;
    }
  }
  return NULL;
}

static float s_decoration_radius(const LDKTerrainVegetationLayer *layer,
    const TFTFPlayerCharacterComponent *player, const LDKDecorationHit *hit)
{
  const float base = s_decoration_base_radius(layer, player);
  const float sx = vec3_len(vec3_make(hit->world.m[0], hit->world.m[1],
      hit->world.m[2]));
  const float sz = vec3_len(vec3_make(hit->world.m[8], hit->world.m[9],
      hit->world.m[10]));
  return base * s_finite_non_negative(float_max(sx, sz), 0.0f);
}

static void s_decoration_query_visit(const TFTFPlayerDecorationQuery *query,
    Vec3 center, float radius, LDKDecorationQueryFn fn, void *user)
{
  (void)ldk_decoration_query(query->terrain_entity, center.x, center.z,
      radius, fn, user, LDK_DECORATION_ALL);
}

/* Find the first entry along a segment into a circle in XZ. Starting inside
 * an obstacle is allowed to move outward, so procedural generation cannot
 * permanently trap a player who spawns overlapping an obstacle. */
static bool s_decoration_sweep_circle(Vec3 origin, Vec3 delta, Vec3 center,
    float radius, float *out_time, Vec3 *out_normal)
{
  Vec3 offset = vec3_sub(origin, center);
  offset.y = 0.0f;
  delta.y = 0.0f;
  const float a = vec3_len2(delta);
  const float b = vec3_dot(offset, delta);
  const float c = vec3_len2(offset) - radius * radius;
  if (a <= STDXM_EPS * STDXM_EPS || b >= 0.0f)
  {
    return false;
  }
  float t = 0.0f;
  if (c > 0.0f)
  {
    const float discriminant = b * b - a * c;
    if (discriminant <= 0.0f)
    {
      return false;
    }
    /* Equivalent to (-b - sqrt(discriminant)) / a, avoiding cancellation
     * near the surface. */
    t = c / (-b + sqrtf(discriminant));
    if (t > 1.0f)
    {
      return false;
    }
  }
  Vec3 normal = vec3_add(offset, vec3_mul(delta, t));
  if (vec3_len2(normal) <= STDXM_EPS * STDXM_EPS)
  {
    return false;
  }
  *out_time = t;
  *out_normal = vec3_norm(normal);
  return true;
}

typedef struct TFTFPlayerDecorationSweep
{
  const TFTFPlayerDecorationQuery *query;
  Vec3 origin;
  Vec3 delta;
  float player_radius;
  float time;
  Vec3 normal;
  bool hit;
} TFTFPlayerDecorationSweep;

static bool s_decoration_sweep_hit(const LDKDecorationHit *hit, void *user)
{
  TFTFPlayerDecorationSweep *sweep = user;
  const LDKTerrainVegetationLayer *layer =
      s_decoration_layer_find(sweep->query, hit->layer_id);
  if (!layer)
  {
    return true;
  }
  const float radius = s_decoration_radius(layer, sweep->query->player, hit);
  float time;
  Vec3 normal;
  if (radius > 0.0f && s_decoration_sweep_circle(sweep->origin, sweep->delta,
          hit->position, radius + sweep->player_radius, &time, &normal) &&
      (!sweep->hit || time < sweep->time))
  {
    sweep->time = time;
    sweep->normal = normal;
    sweep->hit = true;
  }
  return true;
}

/* Stop just before the earliest contact, then sweep the tangential remainder.
 * Bound the number of contacts so a dense forest cannot stall the frame. */
static Vec3 s_decoration_move(const TFTFPlayerDecorationQuery *query,
    Vec3 origin, Vec3 delta, float max_slope, Vec3 *velocity)
{
  const float player_radius = s_finite_non_negative(
      query->player->collision_radius, 0.0f);
  Vec3 position = origin;
  Vec3 remaining = delta;
  if (query->max_radius <= 0.0f)
  {
    return delta;
  }
  for (u32 i = 0u; i < 3u; ++i)
  {
    const float length = vec3_len(remaining);
    if (length <= STDXM_EPS)
    {
      break;
    }
    TFTFPlayerDecorationSweep sweep = {0};
    sweep.query = query;
    sweep.origin = position;
    sweep.delta = remaining;
    sweep.player_radius = player_radius;
    s_decoration_query_visit(query, position,
        length + player_radius + query->max_radius, s_decoration_sweep_hit,
        &sweep);
    const float time = sweep.hit
        ? float_max(0.0f, sweep.time - 0.001f / length) : 1.0f;
    const Vec3 destination = vec3_add(position, vec3_mul(remaining, time));
    if (!s_slope_segment_walkable(position, destination, max_slope))
    {
      *velocity = vec3_make(0.0f, 0.0f, 0.0f);
      break;
    }
    position = destination;
    if (!sweep.hit)
    {
      break;
    }
    remaining = vec3_mul(remaining, 1.0f - time);
    remaining = vec3_sub(remaining, vec3_mul(sweep.normal,
        float_min(0.0f, vec3_dot(remaining, sweep.normal))));
    *velocity = vec3_sub(*velocity, vec3_mul(sweep.normal,
        float_min(0.0f, vec3_dot(*velocity, sweep.normal))));
  }
  return vec3_sub(position, origin);
}

typedef struct TFTFPlayerDecorationTarget
{
  const TFTFPlayerDecorationQuery *query;
  Vec3 origin;
  Vec3 forward;
  float reach;
  float half_width;
  float score;
  float distance_sq;
  LDKDecorationHit hit;
  const LDKTerrainVegetationLayer *layer;
  LDKDebugDraw *draw;
  u32 debug_count;
} TFTFPlayerDecorationTarget;

static bool s_decoration_target_hit(const LDKDecorationHit *hit, void *user)
{
  TFTFPlayerDecorationTarget *target = user;
  const LDKTerrainVegetationLayer *layer =
      s_decoration_layer_find(target->query, hit->layer_id);
  if (!layer)
  {
    return true;
  }
  const float radius = s_decoration_radius(layer, target->query->player, hit);
  if (target->draw && radius > 0.0f && target->debug_count < 64u)
  {
    Vec3 center = hit->position;
    center.y += 0.05f;
    target->draw->color = 0xff7040ffu;
    (void)ldk_debug_draw_circle(target->draw, center,
        vec3_make(0.0f, 1.0f, 0.0f), radius, 24u);
    ++target->debug_count;
  }
  Vec3 offset = vec3_sub(hit->position, target->origin);
  offset.y = 0.0f;
  const float distance_sq = vec3_len2(offset);
  const float along = vec3_dot(offset, target->forward);
  if (along <= 0.0f)
  {
    return true;
  }
  /* Select the first intersection of the facing ray with the object's
   * footprint expanded by the interaction half width. Small props use
   * their origin, with the half width supplying the selection tolerance. */
  const float lateral_sq = float_max(0.0f, distance_sq - along * along);
  const float expanded = radius + target->half_width;
  if (lateral_sq > expanded * expanded)
  {
    return true;
  }
  const float score = float_max(0.0f,
      along - sqrtf(float_max(0.0f, expanded * expanded - lateral_sq)));
  if (score > target->reach)
  {
    return true;
  }
  if (!target->layer || score < target->score ||
      (score == target->score && distance_sq < target->distance_sq))
  {
    target->hit = *hit;
    target->layer = layer;
    target->score = score;
    target->distance_sq = distance_sq;
  }
  return true;
}

static void s_player_decoration_target_clear(
    TFTFPlayerCharacterComponent *player)
{
  player->decoration_target_valid = false;
  player->decoration_target_layer = (XSmallstr){0};
  player->decoration_target_position = vec3_make(0.0f, 0.0f, 0.0f);
  player->decoration_target = (LDKDecorationHit){0};
}

/* Return true when the selected tree consumes the interaction. */
static bool s_player_tree_test(TFTFPlayerCharacterComponent *player)
{
  if (!player->decoration_target_valid)
  {
    return false;
  }

  const LDKDecorationId id = ldk_decoration_hit_id(&player->decoration_target);
  const LDKTerrainComponent *component = ldk_ecs_component_get_const(
      id.terrain_entity, LDK_COMPONENT_TYPE_TERRAIN);
  if (!component)
  {
    return false;
  }

  const TFTFPlayerDecorationQuery query = {
    .terrain = &component->terrain,
  };
  const LDKTerrainVegetationLayer *layer = s_decoration_layer_find(
      &query, id.layer_id);
  if (!layer || layer->type.kind != LDK_GRASS_LAYER_TREE)
  {
    return false;
  }

  if (s_tree_test_count >= TFTF_TREE_TEST_MAX_PENDING)
  {
    ldk_log_warning("Tree test: no free restoration slots.\n");
    return true;
  }

  LDKDecorationHit hit;
  if (!ldk_decoration_get(id, &hit) || !ldk_decoration_suppress(id))
  {
    return true;
  }

  s_tree_test_pending[s_tree_test_count++] = (TFTFTreeTestPending){
    .id = id,
    .remaining = TFTF_TREE_TEST_DELAY,
  };
  s_player_decoration_target_clear(player);
  return true;
}

static void s_player_decoration_target_update(LDKEntity entity,
    TFTFPlayerCharacterComponent *player)
{
  s_player_decoration_target_clear(player);

  TFTFPlayerDecorationQuery query;
  Mat4 world;
  const float reach = s_finite_non_negative(player->decoration_reach, 0.0f);
  if (reach <= 0.0f || !s_decoration_query_prepare(player, &query) ||
      !ldk_scenegraph_update_entity(entity) ||
      !ldk_transform_get_world_matrix(entity, &world))
  {
    return;
  }
  float forward_z = ldk_ecs_component_is_enabled(entity,
      LDK_COMPONENT_TYPE_CREATURE) ? 1.0f : -1.0f;
  Vec3 forward = mat4_mul_dir(world, vec3_make(0.0f, 0.0f, forward_z));
  forward.y = 0.0f;
  if (vec3_len2(forward) <= STDXM_EPS * STDXM_EPS)
  {
    return;
  }
  TFTFPlayerDecorationTarget target = {0};
  target.query = &query;
  target.origin = vec3_make(world.m[12], world.m[13], world.m[14]);
  target.forward = vec3_norm(forward);
  target.reach = reach;
  target.half_width = s_finite_non_negative(player->decoration_half_width,
      0.0f);

  LDKDebugDraw draw;
  if (player->decoration_debug)
  {
    LDKRenderer *renderer = ldk_module_get(LDK_MODULE_RENDERER);
    if (renderer)
    {
      /* The game view is assigned after UPDATE, during scene submission. */
      draw = ldk_debug_draw_make(renderer, LDK_RENDERER_VIEW_ALL);
      draw.depth_test = false;
      draw.thickness = 0.025f;
      target.draw = &draw;
    }
  }
  s_decoration_query_visit(&query, target.origin,
      reach + target.half_width + query.max_radius, s_decoration_target_hit,
      &target);
  if (target.layer)
  {
    player->decoration_target_valid = true;
    player->decoration_target = target.hit;
    player->decoration_target_layer = target.layer->type.name;
    player->decoration_target_position = target.hit.position;
  }
  if (target.draw)
  {
    Vec3 origin = target.origin;
    const LDKTerrainFollowerComponent *follower = ldk_ecs_component_get_const(
        entity, LDK_COMPONENT_TYPE_TERRAIN_FOLLOWER);
    if (follower && isfinite(follower->height_offset))
    {
      origin.y -= follower->height_offset;
    }
    origin.y += 0.05f;
    draw.color = 0x40b8ffffu;
    const float radius = s_finite_non_negative(player->collision_radius, 0.0f);
    if (radius > 0.0f)
    {
      (void)ldk_debug_draw_circle(&draw, origin,
          vec3_make(0.0f, 1.0f, 0.0f), radius, 24u);
    }
    Vec3 end = vec3_add(origin, vec3_mul(target.forward, reach));
    (void)ldk_debug_draw_arrow(&draw, origin, end);
    Vec3 side = vec3_mul(vec3_make(-target.forward.z, 0.0f,
        target.forward.x), target.half_width);
    (void)ldk_debug_draw_line(&draw, vec3_add(origin, side),
        vec3_add(end, side));
    (void)ldk_debug_draw_line(&draw, vec3_sub(origin, side),
        vec3_sub(end, side));
    if (target.layer)
    {
      draw.color = 0x70ff60ffu;
      Vec3 center = target.hit.position;
      center.y += 0.1f;
      const float marker_radius = float_max(0.15f,
          s_decoration_radius(target.layer, player, &target.hit));
      (void)ldk_debug_draw_circle(&draw, center,
          vec3_make(0.0f, 1.0f, 0.0f), marker_radius, 24u);
      (void)ldk_debug_draw_line(&draw, origin, center);
      (void)ldk_debug_draw_line(&draw, center,
          vec3_add(center, vec3_make(0.0f, 0.5f, 0.0f)));
    }
  }
}

static void s_player_character_update(LDKEntity entity,
    TFTFPlayerCharacterComponent *player, Vec3 input_direction, float dt)
{
  Vec3 position;
  Vec3 target_velocity;
  float speed;
  float acceleration;
  float inertia;

  if (!player || !ldk_transform_get_local_position(entity, &position))
  {
    return;
  }

  speed = s_finite_non_negative(player->speed, 0.0f);
  speed *= s_environment_speed_scale(entity, player);
  acceleration = s_finite_non_negative(player->acceleration, 0.0f);
  inertia = s_finite_non_negative(player->inertia, 0.0f);

  player->velocity.y = 0.0f;

  if (vec3_len2(input_direction) > STDXM_EPS * STDXM_EPS && speed > 0.0f)
  {
    target_velocity = vec3_mul(input_direction, speed);
    player->velocity = s_move_towards(
        player->velocity, target_velocity, acceleration * dt);
  }
  else if (inertia > STDXM_EPS && speed > 0.0f)
  {
    float stop_acceleration = speed / inertia;
    player->velocity = s_move_towards(player->velocity,
        vec3_make(0.0f, 0.0f, 0.0f), stop_acceleration * dt);
  }
  else
  {
    player->velocity = vec3_make(0.0f, 0.0f, 0.0f);
  }

  Vec3 delta = vec3_mul(player->velocity, dt);
  Vec3 world_position;
  float max_slope = isfinite(player->max_slope_degrees)
      ? float_clamp(player->max_slope_degrees, 0.0f, 89.0f)
      : 45.0f;

  if (s_entity_world_position(entity, &world_position))
  {
    Vec3 destination = vec3_add(world_position, delta);
    if (!s_slope_segment_walkable(world_position, destination, max_slope))
    {
      /* Try both horizontal axes separately to slide along steep walls. */
      Vec3 along_x = vec3_make(world_position.x + delta.x,
          world_position.y, world_position.z);
      Vec3 along_z = vec3_make(world_position.x,
          world_position.y, world_position.z + delta.z);
      bool x_ok = s_slope_segment_walkable(world_position,
          along_x, max_slope);
      bool z_ok = s_slope_segment_walkable(world_position,
          along_z, max_slope);
      if (x_ok && (!z_ok || fabsf(delta.x) >= fabsf(delta.z)))
      {
        delta.z = 0.0f;
        player->velocity.z = 0.0f;
      }
      else if (z_ok)
      {
        delta.x = 0.0f;
        player->velocity.x = 0.0f;
      }
      else
      {
        delta.x = 0.0f;
        delta.z = 0.0f;
        player->velocity.x = 0.0f;
        player->velocity.z = 0.0f;
      }
    }
    if (player->decoration_collision)
    {
      TFTFPlayerDecorationQuery query;
      if (s_decoration_query_prepare(player, &query))
      {
        delta = s_decoration_move(&query, world_position, delta,
            max_slope, &player->velocity);
      }
    }
  }

  position = vec3_add(position, delta);
  (void)ldk_transform_set_local_position(entity, position);
}

/* The LDK controller submits world X/Z input in PRE_UPDATE. This gameplay
 * adapter remaps it to camera-relative input and applies terrain modifiers
 * before CharacterMovement integrates the frame in POST_UPDATE. It never
 * writes the player's position or integrates velocity. */
static void s_player_character_movement_update(LDKEntity entity,
    LDKEntity camera, TFTFPlayerCharacterComponent *player, bool orbit,
    bool cut_grass)
{
  LDKCharacterMovement *movement = ldk_ecs_component_get(
      entity, LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT);
  if (!movement) return;

  Quat heading = quat_id();
  LDKSpringArmComponent *arm = ldk_ecs_component_get(
      camera, LDK_COMPONENT_TYPE_SPRING_ARM);
  if (arm && ldk_ecs_component_is_enabled(camera, LDK_COMPONENT_TYPE_SPRING_ARM))
  {
    Vec3 back = quat_mul_vec3(arm->rotation, vec3_make(0, 0, 1));
    float yaw = atan2f(back.x, back.z);
    float pitch = atan2f(-back.y, hypotf(back.x, back.z));
    if (orbit)
    {
      Vec2 delta = ldk_input_action_axis2d_get("TFTF.Camera.Orbit");
      /* 120 authored degrees/s corresponds to 0.2 degrees per mouse pixel
       * at the reference sensitivity. Mouse deltas already include timing. */
      float sensitivity = deg_to_rad(
          s_finite_non_negative(player->camera_orbit_speed, 120.0f) / 600.0f);
      yaw = remainderf(yaw - delta.x * sensitivity, 2.0f * STDXM_PI);
      pitch = float_clamp(pitch - delta.y * sensitivity,
          deg_to_rad(-75.0f), deg_to_rad(-20.0f));
      (void)ldk_spring_arm_set_orbit(camera, yaw, pitch);
    }
    player->camera_yaw = yaw;
    heading = quat_axis_angle(vec3_make(0, 1, 0), yaw);
  }

  /* Preserve the controller's bindings and analog magnitude. Only modify
   * its directional command, so the authored LDK speed/acceleration remain
   * the base settings and no temporary speed leaks into the next frame. */
  if (ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER))
  {
    const LDKCharacterController *controller = ldk_ecs_component_get_const(
        entity, LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER);
    if (controller && controller->move_action.buf[0])
    {
      Vec2 axis = ldk_input_action_axis2d_get(controller->move_action.buf);
      Vec3 direction = quat_mul_vec3(heading, vec3_make(axis.x, 0, axis.y));
      float scale = float_clamp(s_environment_speed_scale(entity, player), 0.0f, 1.0f);
      (void)ldk_character_movement_set_direction(entity, vec3_mul(direction, scale));
      if (vec3_len2(direction) > STDXM_EPS * STDXM_EPS)
      {
        if (ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_CREATURE))
        {
          /* A creature faces +Z. Align with camera forward while moving so
           * W/S/A/D can express forward/backward/lateral locomotion. */
          Quat facing = quat_mul(heading,
              quat_axis_angle(vec3_make(0, 1, 0), STDXM_PI));
          (void)ldk_transform_set_local_rotation(entity, facing);
        }
        else
        {
          (void)s_player_face_direction(entity, direction);
        }
      }
    }
  }

  player->velocity = movement->velocity;
  s_player_decoration_target_update(entity, player);
  /* J is vegetation-only: never trigger the legacy temporary tree-removal test. */
  if (cut_grass) s_player_cut_vegetation(entity, player);
}

void tftf_player_character_system_update(
    void *data, const LDKEntityGroup *group, float dt)
{
  LDKKeyboardState keyboard;
  LDKMouseState mouse;
  TFTFPlayerCharacter *system = (TFTFPlayerCharacter *)data;
  Vec3 marker_target = vec3_make(0.0f, 0.0f, 0.0f);
  bool marker_target_valid = false;
  bool aiming;
  bool cut_grass;
  float orbit_input = 0.0f;
  u32 component_type = ldk_component_type(TFTFPlayerCharacterComponent);

  if (!system || !isfinite(dt) || dt <= 0.0f)
  {
    return;
  }

  s_tree_test_update(dt);
  if (!group)
  {
    return;
  }

  ldk_input_keyboard_state_get(&keyboard);
  ldk_input_mouse_state_get(&mouse);
  aiming = ldk_input_mouse_button_is_pressed(&mouse, LDK_MOUSE_BUTTON_RIGHT);
  cut_grass = ldk_input_keyboard_key_down(&keyboard, LDK_KEYCODE_SPACE);

  if (ldk_input_keyboard_key_is_pressed(&keyboard, LDK_KEYCODE_Q))
  {
    orbit_input -= 1.0f;
  }
  if (ldk_input_keyboard_key_is_pressed(&keyboard, LDK_KEYCODE_E))
  {
    orbit_input += 1.0f;
  }

  for (u32 i = 0u; i < group->count; ++i)
  {
    LDKEntity entity = group->entities[i];
    LDKEntity camera = s_player_camera_find(entity);
    TFTFPlayerCharacterComponent *player =
        (TFTFPlayerCharacterComponent *)ldk_ecs_component_get(
            entity, component_type);
    Vec3 input_direction;
    Vec3 aim_direction;
    Vec3 aim_position;
    Mat4 camera_world;
    const Mat4 *camera_world_ptr = NULL;
    float orbit_delta;

    if (!player)
    {
      continue;
    }

    if (ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT))
    {
      s_player_character_movement_update(entity, camera, player, aiming,
          ldk_input_keyboard_key_down(&keyboard, LDK_KEYCODE_J));
      continue;
    }

    orbit_delta = deg_to_rad(
        s_finite_non_negative(player->camera_orbit_speed, 120.0f)) *
        orbit_input * dt;

    if (s_player_camera_orbit(entity, camera, player, orbit_delta) &&
        ldk_camera_get_world_matrix(camera, &camera_world))
    {
      camera_world_ptr = &camera_world;
    }
    input_direction = s_player_input_direction(&keyboard, camera_world_ptr);

    /* When aiming, face the cursor. Otherwise face the actual movement. */
    bool aim_valid = aiming && s_player_cursor_aim(
        entity, camera, &mouse, &aim_direction, &aim_position);
    if (aim_valid && !marker_target_valid)
    {
      marker_target = aim_position;
      marker_target_valid = true;
    }

    s_player_character_update(entity, player, input_direction, dt);

    if (aiming)
    {
      if (aim_valid && s_player_face_direction(entity, aim_direction))
      {
        player->aim_direction = aim_direction;
      }
    }
    else if (vec3_len2(player->velocity) > STDXM_EPS * STDXM_EPS)
    {
      (void)s_player_face_direction(entity, player->velocity);
    }

    s_player_decoration_target_update(entity, player);

    if (cut_grass && !s_player_tree_test(player))
    {
      s_player_cut_vegetation(entity, player);
    }

    /* Restore the world orbit after rotating or moving the parent entity. */
    (void)s_player_camera_orbit(entity, camera, player, 0.0f);
  }

  s_aim_marker_update(system, marker_target_valid, marker_target);
}
