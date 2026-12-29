/**
 * # Post-processing component
 *
 * Camera post-processing configuration.
 */

#ifndef LDK_POST_PROCESSING_H
#define LDK_POST_PROCESSING_H

#include <ldk_common.h>
#include <ldk_builtin_component_info.h>
#include <module/ldk_component.h>
#include <module/ldk_entity.h>

#include <stdbool.h>
#include <stdx/stdx_math.h>

#define LDK_COMPONENT_TYPE_POST_PROCESSING LDK_BUILTIN_COMPONENT_TYPE_POST_PROCESSING

#ifdef __cplusplus
extern "C" {
#endif

  /** @group ldk.component.post_processing */
  /* Ordered threshold matrices. Bayer 8x8 matches dispersed-dot
   * halftoning; this does not imply monochrome output. */
  //@enum
  typedef enum LDKRetroDitherPattern
  {
    LDK_RETRO_DITHER_PATTERN_CLUSTERED_4X4 = 0,
    LDK_RETRO_DITHER_PATTERN_BAYER_4X4,
    LDK_RETRO_DITHER_PATTERN_BAYER_8X8
  } LDKRetroDitherPattern;

  /** @group ldk.component.post_processing */
  /* The default preserves legacy blur-before-color behavior. The alternate
   * mode applies the same blur kernel to the fully processed image, including
   * dithering, and composites with the existing focus mask. */
  //@enum
  typedef enum LDKBlurOrder
  {
    LDK_BLUR_ORDER_BEFORE_DITHER = 0,
    LDK_BLUR_ORDER_AFTER_DITHER
  } LDKBlurOrder;

  /** @group ldk.component.post_processing */
  //@enum
  typedef enum LDKBlurMode
  {
    LDK_BLUR_MODE_BLUR = 0,
    LDK_BLUR_MODE_DOF
  } LDKBlurMode;

  /** @group ldk.component.post_processing */
  // Resolution of the intermediate blur/DOF buffers; final output stays full size.
  //@enum
  typedef enum LDKBlurResolution
  {
    LDK_BLUR_RESOLUTION_FULL = 0,
    LDK_BLUR_RESOLUTION_HALF,
    LDK_BLUR_RESOLUTION_QUARTER
  } LDKBlurResolution;

  /** @group ldk.component.post_processing */
  //@component
  typedef struct LDKPostProcessing
  {
    //@begin_group "Tonemapping"
    //@inspect header_toggle
    bool tonemapping_enabled;
    //@inspect slider min=-10.0 max=10.0
    float exposure;
    //@end_group

    //@begin_group "Bloom"
    //@inspect header_toggle
    bool bloom_enabled;
    //@inspect slider min=0.0 max=10.0 label=Threshold
    float bloom_threshold;
    //@inspect slider min=0.0 max=3.0 label=Intensity
    float bloom_intensity;
    //@inspect slider min=0.0 max=1.0 label=Radius
    float bloom_radius;
    //@inspect slider min=0.0 max=1.0 label="Soft Knee"
    float bloom_soft_knee;
    //@end_group

    //@begin_group "Blur"
    //@inspect header_toggle
    bool blur_enabled;
    //@inspect label=Mode
    LDKBlurMode blur_mode;
    //@inspect label=Resolution
    LDKBlurResolution blur_resolution;
    // Distances in view space, in world units. Range is the full sharp band.
    // A zero transition disables blur on that side.
    //@inspect slider min=0.0 max=100.0
    float dof_focus_distance;
    // Optional Auto Focus target; invalid/missing targets use manual settings.
    //@inspect label="Focus Target"
    LDKEntity dof_focus_target;
    //@inspect label="Auto Focus"
    bool dof_auto_focus;
    //@inspect slider min=0.0 max=10.0 label="Focus Padding"
    float dof_focus_padding;
    //@inspect slider min=0.0 max=50.0
    float dof_focus_range;
    //@inspect slider min=0.0 max=50.0
    float dof_near_transition;
    //@inspect slider min=0.0 max=100.0
    float dof_far_transition;
    //@inspect slider min=0.0 max=1.0 label=Strength
    float blur_strength;
    // Keep Gaussian tap spacing and the DOF radius proportional to the
    // project's reference height. Focus distances and masks are unchanged.
    //@inspect label="Scale With Viewport"
    bool blur_scale_with_viewport;
    //@inspect slider min=0.0 max=1.0 label="Focus Size"
    float blur_focus_size;
    //@inspect slider min=0.0 max=1.0 label="Focus Feather"
    float blur_focus_feather;
    //@inspect label=Inverted
    bool blur_inverted;
    // After Dither blurs the finished post-process image (also when Retro is off).
    //@inspect label=Order
    LDKBlurOrder blur_order;
    //@inspect slider min=-1.0 max=1.0 label="Focus Offset X"
    float blur_focus_offset_x;
    //@inspect slider min=-1.0 max=1.0 label="Focus Offset Y"
    float blur_focus_offset_y;
    //@end_group

    //@begin_group "Color"
    //@inspect header_toggle
    bool color_enabled;
    //@inspect slider min=-1.0 max=1.0
    float brightness;
    //@inspect slider min=0.0 max=2.0
    float contrast;
    //@inspect slider min=0.0 max=2.0
    float saturation;
    //@end_group

    //@begin_group "Vignette"
    //@inspect header_toggle
    bool vignette_enabled;
    //@inspect slider min=0.0 max=1.0 label=Intensity
    float vignette_intensity;
    //@inspect slider min=0.0 max=1.0 label=Radius
    float vignette_radius;
    //@inspect slider min=0.0 max=1.0 label=Softness
    float vignette_softness;
    //@end_group

    //@begin_group "Screen Distortion"
    //@inspect header_toggle
    bool screen_distortion_enabled;
    //@inspect slider min=-1.0 max=1.0 label=Strength
    float screen_distortion_strength;
    //@end_group

    //@begin_group "Chromatic Aberration"
    //@inspect header_toggle
    bool chromatic_aberration_enabled;
    //@inspect slider min=0.0 max=1.0 label=Strength
    float chromatic_aberration_strength;
    //@end_group

    //@begin_group "Heat"
    //@inspect header_toggle
    bool heat_enabled;
    //@inspect slider min=0.0 max=1.0 label=Strength
    float heat_strength;
    //@inspect slider min=0.0 max=32.0 label=Amplitude
    float heat_amplitude;
    //@inspect slider min=0.25 max=4.0 label=Scale
    float heat_scale;
    //@inspect slider min=0.0 max=4.0 label=Speed
    float heat_speed;
    //@end_group

    //@begin_group "Image Effects"
    bool inverse_enabled;
    bool black_and_white_enabled;
    //@end_group

    //@begin_group "Pixelation"
    //@inspect header_toggle
    bool pixelation_enabled;
    //@inspect slider min=1.0 max=16.0 label="Pixel Size"
    float pixelation_size;
    //@end_group

    //@begin_group "Dithering"
    //@inspect header_toggle
    bool dither_enabled;
    //@inspect slider min=2.0 max=16.0 label="Color Levels"
    float dither_color_levels;
    //@inspect slider min=0.0 max=1.0 label="Strength"
    float dither_strength;
    // 0 = nearest-level posterization, 1 = ordered dithering across
    // the entire interval. Intermediate values leave solid tonal plateaus.
    //@inspect slider min=0.0 max=1.0 label="Transition Width"
    float dither_transition_width;
    //@inspect slider min=1.0 max=8.0 label="Pattern Scale"
    float dither_pattern_scale;
    // Pattern Scale is measured in pixels at the project's reference height.
    //@inspect label="Scale With Viewport"
    bool dither_scale_with_viewport;
    //@inspect label="Dither Pattern"
    LDKRetroDitherPattern dither_pattern;
    //@end_group

    //@begin_group "Drunk"
    //@inspect header_toggle
    bool drunk_enabled;
    //@inspect slider min=0.0 max=1.0 label=Strength
    float drunk_strength;
    //@inspect slider min=0.0 max=4.0 label=Speed
    float drunk_speed;
    //@inspect slider min=0.0 max=1.0 label=Ghosting
    float drunk_ghosting;
    //@inspect slider min=0.0 max=1.0 label="Chromatic Aberration"
    float drunk_chromatic_aberration;
    //@inspect slider min=0.0 max=3.0 label=Movement
    float drunk_movement;
    //@end_group

    //@begin_group "Dither Region"
    // Optional screen-space region for dithering. With both modes off,
    // dithering covers the whole screen as before. The horizontal band wins
    // when both toggles are on, preserving existing radial-enabled scenes.
    // These masks only affect dither strength, not pixelation or blur.
    //@inspect label="Radial Enabled"
    bool dither_radial_enabled;
    // Radial radius uses the normalized screen half-diagonal, accounting for
    // aspect ratio to remain circular in pixels. Ignored by horizontal band.
    //@inspect slider min=0.0 max=1.0 label=Radius
    float dither_radius;
    // The radial mode measures feather in half-diagonal units; the band mode
    // measures it in viewport height. In either case this extends outwards
    // from the fully dithered area, never cutting it with a hard edge.
    //@inspect slider min=0.0 max=1.0 label=Feather
    float dither_feather;
    // UV-space offsets from the screen center: +0.1 shifts by 10% of the
    // viewport width/height. Horizontal band uses only offset_y (the X offset
    // does not alter a band that crosses the entire viewport).
    //@inspect slider min=-1.0 max=1.0 label="Offset X"
    float dither_offset_x;
    //@inspect slider min=-1.0 max=1.0 label="Offset Y"
    float dither_offset_y;
    // New horizontal band controls follow the original radial fields so
    // existing component member offsets remain unchanged.
    //@inspect label="Horizontal Band Enabled"
    bool dither_horizontal_band_enabled;
    // Half the vertical height of the fully dithered horizontal band, in
    // normalized viewport height (0.25 = middle 50% of the screen).
    //@inspect slider min=0.0 max=0.5 label="Band Half Height"
    float dither_band_half_height;
    //@end_group
    //@begin_group "SSAO"
    //@inspect header_toggle
    bool ssao_enabled;
    //@inspect slider min=0.01 max=5.0 label=Radius
    float ssao_radius;
    //@inspect slider min=0.0 max=2.0 label=Intensity
    float ssao_intensity;
    //@inspect slider min=0.0 max=0.2 label=Bias
    float ssao_bias;
    //@inspect label="Half Resolution"
    bool ssao_half_resolution;
    //@end_group
  } LDKPostProcessing;

  /* Transient view-space values; never serialized or written back to the component. */
  typedef struct LDKDOFFocusParams
  {
    float distance;
    float range;
    float near_transition;
    float far_transition;
    bool target_resolved;
    bool collider_bounds;
  } LDKDOFFocusParams;

#ifdef LDK_ENGINE
  /* Resolve automatic focus from the target transform/primitive collider. */
  LDK_API LDKDOFFocusParams ldk_post_processing_dof_resolve(
      const LDKPostProcessing* post_processing, Mat4 camera_view);

  /**
   * @brief Build the ECS registration descriptor for the post processing component.
   * @param initial_capacity Initial number of entries reserved in the registry.
   * @return A descriptor for the requested component or resource.
   * @group ldk.component.post_processing
   */
  LDK_API LDKComponentDesc ldk_post_processing_component_desc(
      u32 initial_capacity);
#endif // LDK_ENGINE

#ifdef __cplusplus
}
#endif

#endif // LDK_POST_PROCESSING_H
