/**
 * @file ldk_post_processing.c
 * @brief Camera post-processing component data.
 */

#include <component/ldk_post_processing.h>
#include <component/ldk_camera.h>

#ifdef LDK_ENGINE

#include <module/ldk_component.h>
#include <module/ldk_entity.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>
#include <component/ldk_collider.h>
#include <component/ldk_transform.h>

#include <math.h>
#include <float.h>
#include <string.h>

static LDKPostProcessing s_post_processing_make_default(void)
{
  LDKPostProcessing post_processing = {0};
  post_processing.tonemapping_enabled = false;
  post_processing.exposure = 0.0f;
  post_processing.bloom_enabled = false;
  post_processing.bloom_threshold = 1.0f;
  post_processing.bloom_intensity = 0.5f;
  post_processing.bloom_radius = 0.5f;
  post_processing.bloom_soft_knee = 0.5f;
  post_processing.blur_enabled = false;
  post_processing.blur_mode = LDK_BLUR_MODE_BLUR;
  post_processing.blur_resolution = LDK_BLUR_RESOLUTION_FULL;
  post_processing.dof_focus_distance = 15.0f;
  post_processing.dof_focus_target = x_handle_null();
  post_processing.dof_auto_focus = true;
  post_processing.dof_focus_padding = 0.5f;
  post_processing.dof_focus_range = 5.0f;
  post_processing.dof_near_transition = 8.0f;
  post_processing.dof_far_transition = 20.0f;
  post_processing.blur_strength = 0.5f;
  post_processing.blur_scale_with_viewport = false;
  post_processing.blur_focus_size = 0.25f;
  post_processing.blur_focus_feather = 0.15f;
  post_processing.blur_inverted = false;
  post_processing.blur_order = LDK_BLUR_ORDER_BEFORE_DITHER;
  post_processing.blur_focus_offset_x = 0.0f;
  post_processing.blur_focus_offset_y = 0.0f;
  post_processing.color_enabled = false;
  post_processing.brightness = 0.0f;
  post_processing.contrast = 1.0f;
  post_processing.saturation = 1.0f;
  post_processing.vignette_enabled = false;
  post_processing.vignette_intensity = 0.5f;
  post_processing.vignette_radius = 0.5f;
  post_processing.vignette_softness = 0.5f;
  post_processing.screen_distortion_enabled = false;
  post_processing.screen_distortion_strength = 0.25f;
  post_processing.chromatic_aberration_enabled = false;
  post_processing.chromatic_aberration_strength = 0.25f;
  post_processing.heat_enabled = false;
  post_processing.heat_strength = 1.0f;
  post_processing.heat_amplitude = 4.0f;
  post_processing.heat_scale = 1.0f;
  post_processing.heat_speed = 1.0f;
  post_processing.inverse_enabled = false;
  post_processing.black_and_white_enabled = false;
  post_processing.pixelation_enabled = false;
  post_processing.dither_enabled = false;
  post_processing.pixelation_size = 1.0f;
  post_processing.dither_color_levels = 4.0f;
  post_processing.dither_strength = 1.0f;
  post_processing.dither_transition_width = 0.35f;
  post_processing.dither_scale_with_viewport = false;
  post_processing.dither_pattern_scale = 1.0f;
  post_processing.dither_pattern =
      LDK_RETRO_DITHER_PATTERN_BAYER_8X8;
  post_processing.drunk_enabled = false;
  post_processing.drunk_strength = 0.75f;
  post_processing.drunk_speed = 1.0f;
  post_processing.drunk_ghosting = 0.5f;
  post_processing.drunk_chromatic_aberration = 0.35f;
  post_processing.drunk_movement = 0.5f;
  post_processing.dither_radial_enabled = false;
  post_processing.dither_horizontal_band_enabled = false;
  post_processing.dither_radius = 0.30f;
  post_processing.dither_band_half_height = 0.20f;
  post_processing.dither_feather = 0.18f;
  post_processing.dither_offset_x = 0.0f;
  post_processing.dither_offset_y = 0.0f;
  post_processing.ssao_enabled = false;
  post_processing.ssao_radius = 0.5f;
  post_processing.ssao_intensity = 1.0f;
  post_processing.ssao_bias = 0.025f;
  post_processing.ssao_half_resolution = true;
  return post_processing;
}

static float s_dof_nonnegative(float value, float fallback)
{
  return isfinite(value) ? fmaxf(value, 0.0f) : fallback;
}

LDKDOFFocusParams ldk_post_processing_dof_resolve(
    const LDKPostProcessing* p, Mat4 camera_view)
{
  LDKDOFFocusParams result = {0};
  if (!p)
    return result;
  result.distance = s_dof_nonnegative(p->dof_focus_distance, 15.0f);
  result.range = s_dof_nonnegative(p->dof_focus_range, 5.0f);
  result.near_transition = s_dof_nonnegative(p->dof_near_transition, 8.0f);
  result.far_transition = s_dof_nonnegative(p->dof_far_transition, 20.0f);

  // The manual mode does not follow a target; no work for unused DOF.
  if (!p->blur_enabled || p->blur_mode != LDK_BLUR_MODE_DOF ||
      !p->dof_auto_focus || x_handle_is_null(p->dof_focus_target))
    return result;

  LDKEntity target = p->dof_focus_target;
  LDKEntityRegistry* entities = ldk_ecs_entity_registry_get();
  Mat4 world;
  if (!entities || !ldk_entity_is_alive(entities, target) ||
      !ldk_scenegraph_update_entity(target) ||
      !ldk_transform_get_world_matrix(target, &world))
    return result;

  // Project a local bound into the camera's depth axis. No mesh/asset scan,
  // allocation or hierarchy traversal beyond the normal transform update.
  Vec3 center = vec3_make(0.0f, 0.0f, 0.0f);
  Vec3 half = vec3_make(0.5f, 0.5f, 0.5f);
  const LDKCollider* collider =
      ldk_ecs_component_get_const(target, LDK_COMPONENT_TYPE_COLLIDER);
  bool primitive = false;
  if (collider && ldk_ecs_component_is_enabled(target, LDK_COMPONENT_TYPE_COLLIDER) &&
      ldk_collider_is_valid(collider))
  {
    switch (collider->shape)
    {
    case LDK_COLLIDER_SHAPE_SPHERE:
      half = vec3_make(collider->radius, collider->radius, collider->radius);
      primitive = true;
      break;
    case LDK_COLLIDER_SHAPE_CAPSULE:
      half = vec3_make(collider->radius, collider->height * 0.5f, collider->radius);
      primitive = true;
      break;
    case LDK_COLLIDER_SHAPE_AABB:
    case LDK_COLLIDER_SHAPE_OBB:
      half = collider->half_extents;
      primitive = true;
      break;
    default:
      break;
    }
    if (primitive)
      center = collider->center;
  }

  Mat4 view_world = mat4_mul(camera_view, world);
  float distance = -mat4_mul_point(view_world, center).z;
  float half_depth = fabsf(view_world.m[2]) * half.x +
      fabsf(view_world.m[6]) * half.y + fabsf(view_world.m[10]) * half.z;
  float padding = fminf(s_dof_nonnegative(p->dof_focus_padding, 0.5f), 10.0f);
  float half_range = fmaxf(0.25f, half_depth + padding);
  if (!isfinite(distance) || distance <= 0.0f || !isfinite(half_depth) ||
      half_range > FLT_MAX * 0.5f)
    return result;

  result.distance = distance;
  result.range = half_range * 2.0f;
  result.near_transition = half_range;
  result.far_transition = half_range;
  result.target_resolved = true;
  result.collider_bounds = primitive;
  return result;
}

static bool s_post_processing_attach(LDKEntityRegistry *entity_registry,
    LDKComponentRegistry *component_registry, LDKEntity entity,
    void *component, u32 component_index, const void *initial_value,
    void *user)
{
  (void)entity_registry;
  (void)component_registry;
  (void)entity;
  (void)component_index;
  (void)user;

  if (component == NULL)
  {
    return false;
  }

  if (initial_value != NULL)
  {
    memcpy(component, initial_value, sizeof(LDKPostProcessing));
  }
  else
  {
    *(LDKPostProcessing *)component = s_post_processing_make_default();
  }

  return true;
}

LDKComponentDesc ldk_post_processing_component_desc(u32 initial_capacity)
{
  static const u32 required_components[] = {
      LDK_COMPONENT_TYPE_CAMERA};
  LDKComponentDesc desc = {0};

  desc.name = "PostProcessing";
  desc.type = LDK_COMPONENT_TYPE_POST_PROCESSING;
  desc.entry_size = sizeof(LDKPostProcessing);
  desc.initial_capacity = initial_capacity;
  desc.required_components = required_components;
  desc.required_component_count =
      (u32)(sizeof(required_components) / sizeof(required_components[0]));
  desc.attach = s_post_processing_attach;
  return desc;
}

#endif // LDK_ENGINE
