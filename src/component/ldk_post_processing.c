/**
 * @file ldk_post_processing.c
 * @brief Camera post-processing component data.
 */

#include <component/ldk_post_processing.h>
#include <component/ldk_camera.h>

#ifdef LDK_ENGINE

#include <module/ldk_component.h>
#include <module/ldk_entity.h>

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
  post_processing.dof_focus_range = 5.0f;
  post_processing.dof_near_transition = 8.0f;
  post_processing.dof_far_transition = 20.0f;
  post_processing.blur_strength = 0.5f;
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
  post_processing.retro_enabled = false;
  post_processing.retro_pixel_size = 1.0f;
  post_processing.retro_color_levels = 4.0f;
  post_processing.retro_dither_strength = 1.0f;
  post_processing.retro_dither_contrast = 0.5f;
  post_processing.retro_pattern_scale = 1.0f;
  post_processing.retro_dither_pattern =
      LDK_RETRO_DITHER_PATTERN_BAYER_8X8;
  post_processing.drunk_enabled = false;
  post_processing.drunk_strength = 0.75f;
  post_processing.drunk_speed = 1.0f;
  post_processing.drunk_ghosting = 0.5f;
  post_processing.drunk_chromatic_aberration = 0.35f;
  post_processing.drunk_movement = 0.5f;
  post_processing.retro_dither_radial_enabled = false;
  post_processing.retro_dither_horizontal_band_enabled = false;
  post_processing.retro_dither_radius = 0.30f;
  post_processing.retro_dither_band_half_height = 0.20f;
  post_processing.retro_dither_feather = 0.18f;
  post_processing.retro_dither_offset_x = 0.0f;
  post_processing.retro_dither_offset_y = 0.0f;
  post_processing.ssao_enabled = false;
  post_processing.ssao_radius = 0.5f;
  post_processing.ssao_intensity = 1.0f;
  post_processing.ssao_bias = 0.025f;
  post_processing.ssao_half_resolution = true;
  return post_processing;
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
