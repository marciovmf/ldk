// ---------------------------------------------------------------------------
// Internal pass: post processing
//
// Blur order is a renderer stage boundary, not a second implementation of
// blur or dithering:
//
// BEFORE_DITHER (legacy):
//   scene -> separable blur -> scene/blur focus mix -> tone/color/retro -> LDR
// AFTER_DITHER:
//   scene -> tone/color/retro -> LDR staging -> SAME separable blur ->
//   focused LDR composition -> LDR display
//
// Only AFTER_DITHER with an active blur allocates the LDR staging target and
// executes one additional fullscreen composition draw. Bloom still runs on
// scene HDR in both orders. The main post-process shader and color conversion
// always execute once, and the two orders share the exact focus mask formula.
// The final post_process_texture handle remains stable for editor/UI clients.
//
// Optional radial or horizontal-band dithering is resolved in the
// existing main color pass, in screen UVs. Both modes only modulate dither
// strength; they do not depend on blur order and add no extra render targets
// or fullscreen draws. Blur focus remains independent.
// ---------------------------------------------------------------------------

typedef struct LDKRendererPostProcessVertex
{
  float x;
  float y;
  float u;
  float v;
} LDKRendererPostProcessVertex;

typedef struct LDKRendererPostProcessParams
{
  float tonemapping[4];
  float color_adjustments[4];
  float blur_focus[4];
  float blur_options[4];
  float vignette[4];
  float lens[4];
  float heat[4];
  float stylization_options[4];
  float retro[4];
  float retro_options[4];
  float drunk_primary[4];
  float drunk_secondary[4];
  float animation[4];
  float bloom_options[4];
  // Screen-space dither center (UV), radial radius and shared feather.
  // The mode and horizontal half-height use spare u_retro_options channels.
  // Appended to keep all original std140 vec4 offsets unchanged.
  float retro_focus[4];
  float dof_focus[4];
  float dof_projection[4];
} LDKRendererPostProcessParams;

typedef struct LDKRendererBlurParams
{
  float direction[4];
  float dof_focus[4];
  float dof_projection[4];
} LDKRendererBlurParams;

typedef struct LDKRendererSSAOParams
{
  Mat4 projection;
  Mat4 inverse_projection;
  float options[4];
} LDKRendererSSAOParams;

static float s_renderer_saturate(float value)
{
  if (!isfinite(value))
  {
    return 0.0f;
  }
  if (value < 0.0f)
  {
    return 0.0f;
  }
  if (value > 1.0f)
  {
    return 1.0f;
  }
  return value;
}

static float s_renderer_clamp_finite(
    float value, float min_value, float max_value, float fallback)
{
  if (!isfinite(value))
  {
    return fallback;
  }
  if (value < min_value)
  {
    return min_value;
  }
  if (value > max_value)
  {
    return max_value;
  }
  return value;
}

static bool s_renderer_blur_active(
    LDKRendererPostProcessing const* post_processing)
{
  return post_processing != NULL && post_processing->enabled &&
      post_processing->blur_enabled &&
      isfinite(post_processing->blur_strength) &&
      post_processing->blur_strength > 0.0f;
}

static bool s_renderer_blur_after_dither(
    LDKRendererPostProcessing const* post_processing)
{
  // LDK_BLUR_ORDER_AFTER_DITHER has value 1; renderer stores the public
  // component enum as a u32 to keep the renderer API component-independent.
  return s_renderer_blur_active(post_processing) &&
      post_processing->blur_order == 1u;
}

static bool s_renderer_bloom_active(
    LDKRendererPostProcessing const* post_processing)
{
  return post_processing != NULL && post_processing->enabled &&
      post_processing->bloom_enabled &&
      isfinite(post_processing->bloom_intensity) &&
      post_processing->bloom_intensity > 0.0f;
}

static void s_renderer_post_process_bindings_destroy(
    LDKRenderer* renderer, LDKRendererView* view)
{
  if (renderer == NULL || renderer->rhi == NULL || view == NULL)
  {
    return;
  }

  if (view->post_process_bindings != LDK_RHI_INVALID_RESOURCE)
  {
    ldk_rhi_bindings_destroy(renderer->rhi, view->post_process_bindings);
  }

  view->post_process_bindings = LDK_RHI_INVALID_RESOURCE;
  view->post_process_input_texture = LDK_RHI_INVALID_RESOURCE;
  view->post_process_blurred_texture = LDK_RHI_INVALID_RESOURCE;
  view->post_process_bloom_texture = LDK_RHI_INVALID_RESOURCE;
}

static void s_renderer_post_process_composite_bindings_destroy(
    LDKRenderer* renderer, LDKRendererView* view)
{
  if (renderer == NULL || renderer->rhi == NULL || view == NULL)
  {
    return;
  }

  if (view->post_process_composite_bindings != LDK_RHI_INVALID_RESOURCE)
  {
    ldk_rhi_bindings_destroy(renderer->rhi,
        view->post_process_composite_bindings);
  }
  view->post_process_composite_bindings = LDK_RHI_INVALID_RESOURCE;
  view->post_process_composite_input_texture = LDK_RHI_INVALID_RESOURCE;
  view->post_process_composite_blurred_texture = LDK_RHI_INVALID_RESOURCE;
}

static void s_renderer_post_process_blur_bindings_destroy(
    LDKRenderer* renderer, LDKRendererView* view)
{
  if (renderer == NULL || renderer->rhi == NULL || view == NULL)
  {
    return;
  }

  for (u32 i = 0; i < 2; i++)
  {
    if (view->post_process_blur_bindings[i] != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_bindings_destroy(
          renderer->rhi, view->post_process_blur_bindings[i]);
    }
    view->post_process_blur_bindings[i] = LDK_RHI_INVALID_RESOURCE;
    view->post_process_blur_input_textures[i] = LDK_RHI_INVALID_RESOURCE;
  }
}

static void s_renderer_post_process_bloom_bindings_destroy(
    LDKRenderer* renderer, LDKRendererView* view)
{
  if (renderer == NULL || renderer->rhi == NULL || view == NULL)
  {
    return;
  }

  for (u32 i = 0; i < 3; i++)
  {
    if (view->post_process_bloom_bindings[i] != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_bindings_destroy(
          renderer->rhi, view->post_process_bloom_bindings[i]);
    }
    view->post_process_bloom_bindings[i] = LDK_RHI_INVALID_RESOURCE;
    view->post_process_bloom_input_textures[i] = LDK_RHI_INVALID_RESOURCE;
  }
}

static void s_renderer_post_process_bloom_textures_destroy(
    LDKRenderer* renderer, LDKRendererView* view)
{
  if (renderer == NULL || renderer->rhi == NULL || view == NULL)
  {
    return;
  }

  s_renderer_post_process_bindings_destroy(renderer, view);
  s_renderer_post_process_bloom_bindings_destroy(renderer, view);
  for (u32 i = 0; i < 3; i++)
  {
    if (view->post_process_bloom_textures[i] != LDK_RHI_INVALID_RESOURCE)
    {
      s_renderer_debug_source_release(renderer, view->post_process_bloom_textures[i]);
      ldk_rhi_texture_destroy(renderer->rhi,
          view->post_process_bloom_textures[i]);
    }
    view->post_process_bloom_textures[i] = LDK_RHI_INVALID_RESOURCE;
  }
  view->post_process_bloom_width = 0;
  view->post_process_bloom_height = 0;
}

static void s_renderer_post_process_blur_textures_destroy(
    LDKRenderer* renderer, LDKRendererView* view)
{
  if (renderer == NULL || renderer->rhi == NULL || view == NULL)
  {
    return;
  }

  s_renderer_post_process_bindings_destroy(renderer, view);
  s_renderer_post_process_blur_bindings_destroy(renderer, view);
  // The compositor may be sampling the old blur texture pair.
  s_renderer_post_process_composite_bindings_destroy(renderer, view);

  for (u32 i = 0; i < 2; i++)
  {
    if (view->post_process_blur_textures[i] != LDK_RHI_INVALID_RESOURCE)
    {
      s_renderer_debug_source_release(renderer, view->post_process_blur_textures[i]);
      ldk_rhi_texture_destroy(
          renderer->rhi, view->post_process_blur_textures[i]);
    }
    view->post_process_blur_textures[i] = LDK_RHI_INVALID_RESOURCE;
  }
  view->post_process_blur_format = LDK_RHI_FORMAT_INVALID;
  view->post_process_blur_width = 0;
  view->post_process_blur_height = 0;
}

static void s_renderer_ssao_destroy(LDKRenderer* renderer, LDKRendererView* view)
{
  // Downstream passes can retain bindings to the composed HDR texture.
  if (view->ssao_textures[0] || view->ssao_textures[1])
  {
    s_renderer_post_process_bindings_destroy(renderer, view);
    s_renderer_post_process_blur_bindings_destroy(renderer, view);
    s_renderer_post_process_bloom_bindings_destroy(renderer, view);
  }
  for (u32 i = 0; i < 2; ++i)
  {
    if (view->ssao_bindings[i] != LDK_RHI_INVALID_RESOURCE)
      ldk_rhi_bindings_destroy(renderer->rhi, view->ssao_bindings[i]);
    view->ssao_bindings[i] = LDK_RHI_INVALID_RESOURCE;
  }
  for (u32 i = 0; i < 2; ++i)
  {
    if (view->ssao_textures[i] != LDK_RHI_INVALID_RESOURCE)
    {
      s_renderer_debug_source_release(renderer, view->ssao_textures[i]);
      ldk_rhi_texture_destroy(renderer->rhi, view->ssao_textures[i]);
    }
    view->ssao_textures[i] = LDK_RHI_INVALID_RESOURCE;
  }
  view->ssao_width = 0;
  view->ssao_height = 0;
}

static void s_renderer_post_process_view_destroy(
    LDKRenderer* renderer, LDKRendererView* view)
{
  if (renderer == NULL || renderer->rhi == NULL || view == NULL)
  {
    return;
  }

  s_renderer_debug_view_destroy(renderer, view);
  s_renderer_ssao_destroy(renderer, view);
  s_renderer_post_process_blur_textures_destroy(renderer, view);
  s_renderer_post_process_bloom_textures_destroy(renderer, view);

  if (view->post_process_texture != LDK_RHI_INVALID_RESOURCE)
  {
    ldki_renderer_ui_pass_remove_texture_bindings(
        &renderer->ui_pass, view->post_process_texture);
    ldk_rhi_texture_destroy(renderer->rhi, view->post_process_texture);
  }

  view->post_process_texture = LDK_RHI_INVALID_RESOURCE;

  /* Destroy the cached bindings before freeing their sampled input. */
  s_renderer_post_process_composite_bindings_destroy(renderer, view);
  if (view->post_process_staging_texture != LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_debug_source_release(renderer, view->post_process_staging_texture);
    ldk_rhi_texture_destroy(renderer->rhi,
        view->post_process_staging_texture);
  }
  view->post_process_staging_texture = LDK_RHI_INVALID_RESOURCE;

  if (view->overlay_display_bindings != LDK_RHI_INVALID_RESOURCE)
  {
    ldk_rhi_bindings_destroy(renderer->rhi, view->overlay_display_bindings);
  }
  view->overlay_display_bindings = LDK_RHI_INVALID_RESOURCE;

  if (view->overlay_display_texture != LDK_RHI_INVALID_RESOURCE)
  {
    ldki_renderer_ui_pass_remove_texture_bindings(
        &renderer->ui_pass, view->overlay_display_texture);
    s_renderer_debug_source_release(renderer, view->overlay_display_texture);
    ldk_rhi_texture_destroy(renderer->rhi, view->overlay_display_texture);
  }
  view->overlay_display_texture = LDK_RHI_INVALID_RESOURCE;
}

static bool s_renderer_overlay_display_ensure(
    LDKRenderer *renderer, LDKRendererView *view)
{
  if (!renderer || !renderer->rhi || !view ||
      view->overlay_target.color_texture == LDK_RHI_INVALID_RESOURCE)
  {
    return false;
  }

  if (view->overlay_display_texture == LDK_RHI_INVALID_RESOURCE)
  {
    LDKRHITextureDesc texture_desc = {0};
    ldk_rhi_texture_desc_defaults(&texture_desc);
    texture_desc.type = LDK_RHI_TEXTURE_TYPE_2D;
    texture_desc.format = LDK_RHI_FORMAT_RGBA8_UNORM;
    texture_desc.width = view->width;
    texture_desc.height = view->height;
    texture_desc.depth = 1;
    texture_desc.mip_count = 1;
    texture_desc.layer_count = 1;
    texture_desc.usage = LDK_RHI_TEXTURE_USAGE_RENDER_TARGET |
        LDK_RHI_TEXTURE_USAGE_SAMPLED;
    view->overlay_display_texture =
        ldki_gl33_display_create(renderer->rhi, &texture_desc);
    if (view->overlay_display_texture == LDK_RHI_INVALID_RESOURCE)
    {
      return false;
    }
  }

  if (view->overlay_display_bindings == LDK_RHI_INVALID_RESOURCE)
  {
    LDKRHIBindingsDesc bindings_desc = {0};
    ldk_rhi_bindings_desc_defaults(&bindings_desc);
    bindings_desc.layout = renderer->post_process_pass.bindings_layout;
    bindings_desc.binding_count = 5;
    bindings_desc.bindings[0].slot = 0;
    bindings_desc.bindings[0].buffer = renderer->post_process_pass.params_buffer;
    bindings_desc.bindings[0].buffer_size =
        sizeof(LDKRendererPostProcessParams);
    bindings_desc.bindings[1].slot = 1;
    bindings_desc.bindings[1].texture = view->overlay_target.color_texture;
    bindings_desc.bindings[1].sampler = renderer->post_process_pass.sampler;
    bindings_desc.bindings[2].slot = 2;
    bindings_desc.bindings[2].texture = view->overlay_target.color_texture;
    bindings_desc.bindings[2].sampler = renderer->post_process_pass.sampler;
    bindings_desc.bindings[3].slot = 3;
    bindings_desc.bindings[3].texture = view->overlay_target.color_texture;
    bindings_desc.bindings[3].sampler = renderer->post_process_pass.sampler;
    bindings_desc.bindings[4].slot = 4;
    bindings_desc.bindings[4].texture = view->overlay_target.depth_texture;
    bindings_desc.bindings[4].sampler = renderer->post_process_pass.sampler;
    view->overlay_display_bindings =
        ldk_rhi_bindings_create(renderer->rhi, &bindings_desc);
  }
  return view->overlay_display_bindings != LDK_RHI_INVALID_RESOURCE;
}

static bool s_renderer_overlay_display_draw(
    LDKRenderer *renderer, LDKRendererView *view)
{
  if (!s_renderer_overlay_display_ensure(renderer, view))
  {
    return false;
  }

  bool hardware;
  LDKRHIPipeline encoder = ldki_gl33_encode(renderer->rhi,
      view->overlay_display_texture, &hardware);
  LDKRendererPostProcessParams params = {0};
  params.blur_options[2] = (float)view->width / (float)view->height;
  if (!encoder && !ldk_rhi_buffer_update(renderer->rhi,
          renderer->post_process_pass.params_buffer, 0, sizeof(params),
          &params))
  {
    return false;
  }

  LDKRHIPassDesc pass_desc = {0};
  ldk_rhi_pass_desc_defaults(&pass_desc);
  pass_desc.color_attachment_count = 1;
  pass_desc.color_attachments[0].texture = view->overlay_display_texture;
  pass_desc.color_attachments[0].load_op = LDK_RHI_LOAD_OP_CLEAR;
  pass_desc.color_attachments[0].store_op = LDK_RHI_STORE_OP_STORE;
  pass_desc.has_viewport = true;
  pass_desc.viewport.width = (float)view->width;
  pass_desc.viewport.height = (float)view->height;
  pass_desc.viewport.max_depth = 1.0f;

  ldk_rhi_pass_begin(renderer->rhi, &pass_desc);
  ldk_rhi_pipeline_bind(renderer->rhi, encoder ? encoder : renderer->post_process_pass.pipeline);
  ldk_rhi_bindings_bind(renderer->rhi, view->overlay_display_bindings);
  ldk_rhi_vertex_buffer_bind(
      renderer->rhi, renderer->post_process_pass.vertex_buffer, 0);
  LDKRHIDrawDesc draw_desc = {0};
  draw_desc.vertex_count = 6;
  ldk_rhi_draw(renderer->rhi, &draw_desc);
  ldk_rhi_pass_end(renderer->rhi);

  LDKRendererFrameDomainStats *stats =
      s_renderer_frame_stats_for_view(renderer, view);
  if (stats)
  {
    stats->draw_call_count += 1;
  }
  return true;
}

/* Both post-process output targets have the same LDR format and extent.
 * The staging target is lazy; the output target stays editor-visible. */
static bool s_renderer_post_process_color_texture_ensure(
    LDKRenderer* renderer, LDKRendererView* view, LDKRHITexture* texture)
{
  if (renderer == NULL || renderer->rhi == NULL || view == NULL ||
      texture == NULL || view->width == 0 || view->height == 0)
  {
    return false;
  }
  if (*texture != LDK_RHI_INVALID_RESOURCE)
  {
    return true;
  }

  LDKRHITextureDesc desc = {0};
  ldk_rhi_texture_desc_defaults(&desc);
  desc.type = LDK_RHI_TEXTURE_TYPE_2D;
  desc.format = LDK_RHI_FORMAT_RGBA8_UNORM;
  desc.width = view->width;
  desc.height = view->height;
  desc.depth = 1;
  desc.mip_count = 1;
  desc.layer_count = 1;
  desc.usage =
      LDK_RHI_TEXTURE_USAGE_RENDER_TARGET | LDK_RHI_TEXTURE_USAGE_SAMPLED;

  *texture = ldki_gl33_display_create(renderer->rhi, &desc);
  return *texture != LDK_RHI_INVALID_RESOURCE;
}

static bool s_renderer_post_process_texture_ensure(
    LDKRenderer* renderer, LDKRendererView* view)
{
  return view != NULL && s_renderer_post_process_color_texture_ensure(
      renderer, view, &view->post_process_texture);
}

static bool s_renderer_post_process_staging_texture_ensure(
    LDKRenderer* renderer, LDKRendererView* view)
{
  return view != NULL && s_renderer_post_process_color_texture_ensure(
      renderer, view, &view->post_process_staging_texture);
}

static bool s_renderer_post_process_blur_textures_ensure(
    LDKRenderer* renderer, LDKRendererView* view, LDKRHIFormat format,
    u32 width, u32 height)
{
  if (renderer == NULL || renderer->rhi == NULL || view == NULL ||
      width == 0 || height == 0 ||
      (format != LDK_RHI_FORMAT_RGBA8_UNORM &&
          format != LDK_RHI_FORMAT_RGBA16_FLOAT))
  {
    return false;
  }

  if (view->post_process_blur_textures[0] != LDK_RHI_INVALID_RESOURCE &&
      view->post_process_blur_textures[1] != LDK_RHI_INVALID_RESOURCE &&
      view->post_process_blur_format == format &&
      view->post_process_blur_width == width &&
      view->post_process_blur_height == height)
  {
    return true;
  }

  s_renderer_post_process_blur_textures_destroy(renderer, view);

  LDKRHITextureDesc desc = {0};
  ldk_rhi_texture_desc_defaults(&desc);
  desc.type = LDK_RHI_TEXTURE_TYPE_2D;
  desc.format = format;
  desc.width = width;
  desc.height = height;
  desc.depth = 1;
  desc.mip_count = 1;
  desc.layer_count = 1;
  desc.usage =
      LDK_RHI_TEXTURE_USAGE_RENDER_TARGET | LDK_RHI_TEXTURE_USAGE_SAMPLED;

  for (u32 i = 0; i < 2; i++)
  {
    view->post_process_blur_textures[i] =
        ldk_rhi_texture_create(renderer->rhi, &desc);
    if (view->post_process_blur_textures[i] == LDK_RHI_INVALID_RESOURCE)
    {
      s_renderer_post_process_blur_textures_destroy(renderer, view);
      return false;
    }
  }

  view->post_process_blur_format = format;
  view->post_process_blur_width = width;
  view->post_process_blur_height = height;
  return true;
}

static bool s_renderer_post_process_bloom_textures_ensure(
    LDKRenderer* renderer, LDKRendererView* view)
{
  if (renderer == NULL || renderer->rhi == NULL || view == NULL ||
      view->width == 0 || view->height == 0)
  {
    return false;
  }

  u32 width = (view->width + 3) / 4;
  u32 height = (view->height + 3) / 4;
  if (view->post_process_bloom_textures[0] != LDK_RHI_INVALID_RESOURCE &&
      view->post_process_bloom_textures[1] != LDK_RHI_INVALID_RESOURCE &&
      view->post_process_bloom_textures[2] != LDK_RHI_INVALID_RESOURCE &&
      view->post_process_bloom_width == width &&
      view->post_process_bloom_height == height)
  {
    return true;
  }

  s_renderer_post_process_bloom_textures_destroy(renderer, view);
  LDKRHITextureDesc desc = {0};
  ldk_rhi_texture_desc_defaults(&desc);
  desc.type = LDK_RHI_TEXTURE_TYPE_2D;
  desc.format = LDK_RHI_FORMAT_RGBA16_FLOAT;
  desc.width = width;
  desc.height = height;
  desc.depth = 1;
  desc.mip_count = 1;
  desc.layer_count = 1;
  desc.usage =
      LDK_RHI_TEXTURE_USAGE_RENDER_TARGET | LDK_RHI_TEXTURE_USAGE_SAMPLED;

  for (u32 i = 0; i < 3; i++)
  {
    view->post_process_bloom_textures[i] =
        ldk_rhi_texture_create(renderer->rhi, &desc);
    if (view->post_process_bloom_textures[i] == LDK_RHI_INVALID_RESOURCE)
    {
      s_renderer_post_process_bloom_textures_destroy(renderer, view);
      return false;
    }
  }
  view->post_process_bloom_width = width;
  view->post_process_bloom_height = height;
  return true;
}

static bool s_renderer_post_process_bloom_bindings_ensure(
    LDKRenderer* renderer, LDKRendererView* view, u32 index,
    LDKRHITexture input_texture)
{
  if (renderer == NULL || view == NULL || index >= 3 ||
      input_texture == LDK_RHI_INVALID_RESOURCE ||
      !renderer->blur_pass.is_initialized)
  {
    return false;
  }

  if (view->post_process_bloom_bindings[index] != LDK_RHI_INVALID_RESOURCE &&
      view->post_process_bloom_input_textures[index] == input_texture)
  {
    return true;
  }

  if (view->post_process_bloom_bindings[index] != LDK_RHI_INVALID_RESOURCE)
  {
    ldk_rhi_bindings_destroy(renderer->rhi,
        view->post_process_bloom_bindings[index]);
  }
  view->post_process_bloom_bindings[index] = LDK_RHI_INVALID_RESOURCE;
  view->post_process_bloom_input_textures[index] = LDK_RHI_INVALID_RESOURCE;

  LDKRHIBindingsDesc desc = {0};
  ldk_rhi_bindings_desc_defaults(&desc);
  desc.layout = renderer->blur_pass.bindings_layout;
  desc.binding_count = 3;
  desc.bindings[0].slot = 0;
  desc.bindings[0].buffer = renderer->blur_pass.params_buffer;
  desc.bindings[0].buffer_size = sizeof(LDKRendererBlurParams);
  desc.bindings[1].slot = 1;
  desc.bindings[1].texture = input_texture;
  desc.bindings[1].sampler = renderer->blur_pass.sampler;
  desc.bindings[2].slot = 2;
  desc.bindings[2].texture = view->target.depth_texture;
  desc.bindings[2].sampler = renderer->blur_pass.sampler;
  view->post_process_bloom_bindings[index] =
      ldk_rhi_bindings_create(renderer->rhi, &desc);
  if (view->post_process_bloom_bindings[index] == LDK_RHI_INVALID_RESOURCE)
  {
    return false;
  }

  view->post_process_bloom_input_textures[index] = input_texture;
  return true;
}

static bool s_renderer_post_process_bindings_ensure(
    LDKRenderer* renderer, LDKRendererView* view,
    LDKRHITexture input_texture, LDKRHITexture blurred_texture,
    LDKRHITexture bloom_texture)
{

  if (renderer == NULL || view == NULL ||
      !renderer->post_process_pass.is_initialized)
  {
    return false;
  }

  if (input_texture == LDK_RHI_INVALID_RESOURCE ||
      blurred_texture == LDK_RHI_INVALID_RESOURCE ||
      bloom_texture == LDK_RHI_INVALID_RESOURCE)
  {
    return false;
  }

  if (view->post_process_bindings != LDK_RHI_INVALID_RESOURCE &&
      view->post_process_input_texture == input_texture &&
      view->post_process_blurred_texture == blurred_texture &&
      view->post_process_bloom_texture == bloom_texture)
  {
    return true;
  }

  s_renderer_post_process_bindings_destroy(renderer, view);

  LDKRHIBindingsDesc desc = {0};
  ldk_rhi_bindings_desc_defaults(&desc);
  desc.layout = renderer->post_process_pass.bindings_layout;
  desc.binding_count = 5;
  desc.bindings[0].slot = 0;
  desc.bindings[0].buffer = renderer->post_process_pass.params_buffer;
  desc.bindings[0].buffer_offset = 0;
  desc.bindings[0].buffer_size = sizeof(LDKRendererPostProcessParams);
  desc.bindings[1].slot = 1;
  desc.bindings[1].texture = input_texture;
  desc.bindings[1].sampler = renderer->post_process_pass.sampler;
  desc.bindings[2].slot = 2;
  desc.bindings[2].texture = blurred_texture;
  desc.bindings[2].sampler = renderer->post_process_pass.sampler;
  desc.bindings[3].slot = 3;
  desc.bindings[3].texture = bloom_texture;
  desc.bindings[3].sampler = renderer->post_process_pass.sampler;

  desc.bindings[4].slot = 4;
  desc.bindings[4].texture = view->target.depth_texture;
  desc.bindings[4].sampler = renderer->post_process_pass.sampler;

  view->post_process_bindings =
      ldk_rhi_bindings_create(renderer->rhi, &desc);
  if (view->post_process_bindings == LDK_RHI_INVALID_RESOURCE)
  {
    return false;
  }

  view->post_process_input_texture = input_texture;
  view->post_process_blurred_texture = blurred_texture;
  view->post_process_bloom_texture = bloom_texture;
  return true;
}

static bool s_renderer_post_process_composite_bindings_ensure(
    LDKRenderer* renderer, LDKRendererView* view,
    LDKRHITexture input_texture, LDKRHITexture blurred_texture)
{
  if (renderer == NULL || renderer->rhi == NULL || view == NULL ||
      input_texture == LDK_RHI_INVALID_RESOURCE ||
      blurred_texture == LDK_RHI_INVALID_RESOURCE ||
      !renderer->post_process_pass.is_initialized)
  {
    return false;
  }

  if (view->post_process_composite_bindings != LDK_RHI_INVALID_RESOURCE &&
      view->post_process_composite_input_texture == input_texture &&
      view->post_process_composite_blurred_texture == blurred_texture)
  {
    return true;
  }

  s_renderer_post_process_composite_bindings_destroy(renderer, view);

  LDKRHIBindingsDesc desc = {0};
  ldk_rhi_bindings_desc_defaults(&desc);
  desc.layout = renderer->post_process_pass.composite_bindings_layout;
  desc.binding_count = 4;
  desc.bindings[0].slot = 0;
  desc.bindings[0].buffer = renderer->post_process_pass.params_buffer;
  desc.bindings[0].buffer_size = sizeof(LDKRendererPostProcessParams);
  desc.bindings[1].slot = 1;
  desc.bindings[1].texture = input_texture;
  desc.bindings[1].sampler = renderer->post_process_pass.sampler;
  desc.bindings[2].slot = 2;
  desc.bindings[2].texture = blurred_texture;
  desc.bindings[2].sampler = renderer->post_process_pass.sampler;
  desc.bindings[3].slot = 3;
  desc.bindings[3].texture = view->target.depth_texture;
  desc.bindings[3].sampler = renderer->post_process_pass.sampler;

  view->post_process_composite_bindings =
      ldk_rhi_bindings_create(renderer->rhi, &desc);
  if (view->post_process_composite_bindings == LDK_RHI_INVALID_RESOURCE)
  {
    return false;
  }

  view->post_process_composite_input_texture = input_texture;
  view->post_process_composite_blurred_texture = blurred_texture;
  return true;
}

static bool s_renderer_post_process_blur_bindings_ensure(
    LDKRenderer* renderer, LDKRendererView* view, u32 index,
    LDKRHITexture input_texture)
{
  if (renderer == NULL || view == NULL || index >= 2 ||
      input_texture == LDK_RHI_INVALID_RESOURCE ||
      !renderer->blur_pass.is_initialized)
  {
    return false;
  }

  if (view->post_process_blur_bindings[index] != LDK_RHI_INVALID_RESOURCE &&
      view->post_process_blur_input_textures[index] == input_texture)
  {
    return true;
  }

  if (view->post_process_blur_bindings[index] != LDK_RHI_INVALID_RESOURCE)
  {
    ldk_rhi_bindings_destroy(
        renderer->rhi, view->post_process_blur_bindings[index]);
  }
  view->post_process_blur_bindings[index] = LDK_RHI_INVALID_RESOURCE;
  view->post_process_blur_input_textures[index] = LDK_RHI_INVALID_RESOURCE;

  LDKRHIBindingsDesc desc = {0};
  ldk_rhi_bindings_desc_defaults(&desc);
  desc.layout = renderer->blur_pass.bindings_layout;
  desc.binding_count = 3;
  desc.bindings[0].slot = 0;
  desc.bindings[0].buffer = renderer->blur_pass.params_buffer;
  desc.bindings[0].buffer_offset = 0;
  desc.bindings[0].buffer_size = sizeof(LDKRendererBlurParams);
  desc.bindings[1].slot = 1;
  desc.bindings[1].texture = input_texture;
  desc.bindings[1].sampler = renderer->blur_pass.sampler;
  desc.bindings[2].slot = 2;
  desc.bindings[2].texture = view->target.depth_texture;
  desc.bindings[2].sampler = renderer->blur_pass.sampler;

  view->post_process_blur_bindings[index] =
      ldk_rhi_bindings_create(renderer->rhi, &desc);
  if (view->post_process_blur_bindings[index] == LDK_RHI_INVALID_RESOURCE)
  {
    return false;
  }

  view->post_process_blur_input_textures[index] = input_texture;
  return true;
}

static bool s_renderer_blur_pipeline_create(LDKRendererBlurPass* pass,
    LDKRHIFormat color_format, LDKRHIShaderModule fragment_shader,
    LDKRHIPipeline* out_pipeline)
{
  if (pass == NULL || out_pipeline == NULL)
  {
    return false;
  }

  LDKRHIPipelineDesc pipeline = {0};
  ldk_rhi_pipeline_desc_defaults(&pipeline);
  pipeline.vertex_shader_module = pass->vertex_shader_module;
  pipeline.fragment_shader_module = fragment_shader;
  pipeline.bindings_layout = pass->bindings_layout;
  pipeline.topology = LDK_RHI_PRIMITIVE_TOPOLOGY_TRIANGLES;
  pipeline.blend_state.enabled = false;
  pipeline.depth_state.test_enabled = false;
  pipeline.depth_state.write_enabled = false;
  pipeline.raster_state.cull_mode = LDK_RHI_CULL_MODE_NONE;
  pipeline.raster_state.scissor_enabled = false;
  pipeline.vertex_layout.stride = sizeof(LDKRendererPostProcessVertex);
  pipeline.vertex_layout.attribute_count = 2;
  pipeline.vertex_layout.attributes[0].location = 0;
  pipeline.vertex_layout.attributes[0].format = LDK_RHI_VERTEX_FORMAT_FLOAT2;
  pipeline.vertex_layout.attributes[0].offset =
      (u32)offsetof(LDKRendererPostProcessVertex, x);
  pipeline.vertex_layout.attributes[1].location = 1;
  pipeline.vertex_layout.attributes[1].format = LDK_RHI_VERTEX_FORMAT_FLOAT2;
  pipeline.vertex_layout.attributes[1].offset =
      (u32)offsetof(LDKRendererPostProcessVertex, u);
  pipeline.color_attachment_count = 1;
  pipeline.color_formats[0] = color_format;
  pipeline.depth_format = LDK_RHI_FORMAT_INVALID;

  *out_pipeline = ldk_rhi_pipeline_create(pass->rhi, &pipeline);
  return *out_pipeline != LDK_RHI_INVALID_RESOURCE;
}

static bool s_renderer_blur_pass_initialize(
    LDKRendererBlurPass* pass, LDKRendererConfig const* config)
{
  static const LDKRendererPostProcessVertex vertices[] = {
      {-1.0f, 1.0f, 0.0f, 1.0f},
      {1.0f, 1.0f, 1.0f, 1.0f},
      {1.0f, -1.0f, 1.0f, 0.0f},
      {-1.0f, 1.0f, 0.0f, 1.0f},
      {1.0f, -1.0f, 1.0f, 0.0f},
      {-1.0f, -1.0f, 0.0f, 0.0f},
  };

  if (pass == NULL || config == NULL || config->rhi == NULL)
  {
    return false;
  }

  memset(pass, 0, sizeof(*pass));
  pass->rhi = config->rhi;

  pass->vertex_shader_module = ldk_rhi_create_builtin_shader_module(
      pass->rhi, LDK_SHADER_POST_PROCESS_PASS, LDK_RHI_SHADER_STAGE_VERTEX);
  ldk_log_info("Renderer init: compiling Blur/DOF shader.\n");
  pass->fragment_shader_module = ldk_rhi_create_builtin_shader_module(
      pass->rhi, LDK_SHADER_BLUR_PASS, LDK_RHI_SHADER_STAGE_FRAGMENT);
  pass->bloom_extract_fragment_shader_module =
      ldk_rhi_create_builtin_shader_module(pass->rhi,
          LDK_SHADER_BLOOM_EXTRACT_PASS, LDK_RHI_SHADER_STAGE_FRAGMENT);
  if (pass->vertex_shader_module == LDK_RHI_INVALID_RESOURCE ||
      pass->fragment_shader_module == LDK_RHI_INVALID_RESOURCE ||
      pass->bloom_extract_fragment_shader_module == LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_blur_pass_terminate(pass);
    return false;
  }

  LDKRHIBindingsLayoutDesc bindings_layout = {0};
  ldk_rhi_bindings_layout_desc_defaults(&bindings_layout);
  bindings_layout.entry_count = 3;
  bindings_layout.entries[0].slot = 0;
  bindings_layout.entries[0].type = LDK_RHI_BINDING_TYPE_UNIFORM_BUFFER;
  bindings_layout.entries[0].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  bindings_layout.entries[1].slot = 1;
  bindings_layout.entries[1].type = LDK_RHI_BINDING_TYPE_TEXTURE_SAMPLER;
  bindings_layout.entries[1].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  bindings_layout.entries[2].slot = 2;
  bindings_layout.entries[2].type = LDK_RHI_BINDING_TYPE_TEXTURE_SAMPLER;
  bindings_layout.entries[2].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  pass->bindings_layout =
      ldk_rhi_bindings_layout_create(pass->rhi, &bindings_layout);
  if (pass->bindings_layout == LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_blur_pass_terminate(pass);
    return false;
  }

  ldk_log_info("Renderer init: linking Blur/DOF pipelines.\n");
  if (!s_renderer_blur_pipeline_create(pass, LDK_RHI_FORMAT_RGBA8_UNORM,
          pass->fragment_shader_module, &pass->ldr_pipeline) ||
      !s_renderer_blur_pipeline_create(pass, LDK_RHI_FORMAT_RGBA16_FLOAT,
          pass->fragment_shader_module, &pass->hdr_pipeline) ||
      !s_renderer_blur_pipeline_create(pass, LDK_RHI_FORMAT_RGBA16_FLOAT,
          pass->bloom_extract_fragment_shader_module,
          &pass->bloom_extract_pipeline))
  {
    s_renderer_blur_pass_terminate(pass);
    return false;
  }

  LDKRHIBufferDesc vertex_buffer = {0};
  ldk_rhi_buffer_desc_defaults(&vertex_buffer);
  vertex_buffer.size = (u32)sizeof(vertices);
  vertex_buffer.usage =
      LDK_RHI_BUFFER_USAGE_VERTEX | LDK_RHI_BUFFER_USAGE_TRANSFER_DST;
  vertex_buffer.memory_usage = LDK_RHI_MEMORY_USAGE_GPU;
  vertex_buffer.initial_data = vertices;
  pass->vertex_buffer = ldk_rhi_buffer_create(pass->rhi, &vertex_buffer);
  if (pass->vertex_buffer == LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_blur_pass_terminate(pass);
    return false;
  }

  LDKRHIBufferDesc params_buffer = {0};
  ldk_rhi_buffer_desc_defaults(&params_buffer);
  params_buffer.size = sizeof(LDKRendererBlurParams);
  params_buffer.usage =
      LDK_RHI_BUFFER_USAGE_UNIFORM | LDK_RHI_BUFFER_USAGE_TRANSFER_DST;
  params_buffer.memory_usage = LDK_RHI_MEMORY_USAGE_CPU_TO_GPU;
  pass->params_buffer = ldk_rhi_buffer_create(pass->rhi, &params_buffer);
  if (pass->params_buffer == LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_blur_pass_terminate(pass);
    return false;
  }

  LDKRHISamplerDesc sampler = {0};
  ldk_rhi_sampler_desc_defaults(&sampler);
  pass->sampler = ldk_rhi_sampler_create(pass->rhi, &sampler);
  if (pass->sampler == LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_blur_pass_terminate(pass);
    return false;
  }

  pass->is_initialized = true;
  return true;
}

static void s_renderer_blur_pass_terminate(LDKRendererBlurPass* pass)
{
  if (pass == NULL)
  {
    return;
  }

  if (pass->rhi != NULL)
  {
    if (pass->sampler != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_sampler_destroy(pass->rhi, pass->sampler);
    }
    if (pass->params_buffer != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_buffer_destroy(pass->rhi, pass->params_buffer);
    }
    if (pass->vertex_buffer != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_buffer_destroy(pass->rhi, pass->vertex_buffer);
    }
    if (pass->ldr_pipeline != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_pipeline_destroy(pass->rhi, pass->ldr_pipeline);
    }
    if (pass->hdr_pipeline != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_pipeline_destroy(pass->rhi, pass->hdr_pipeline);
    }
    if (pass->bloom_extract_pipeline != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_pipeline_destroy(pass->rhi, pass->bloom_extract_pipeline);
    }
    if (pass->bindings_layout != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_bindings_layout_destroy(pass->rhi, pass->bindings_layout);
    }
    if (pass->fragment_shader_module != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_shader_module_destroy(
          pass->rhi, pass->fragment_shader_module);
    }
    if (pass->bloom_extract_fragment_shader_module != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_shader_module_destroy(
          pass->rhi, pass->bloom_extract_fragment_shader_module);
    }
    if (pass->vertex_shader_module != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_shader_module_destroy(
          pass->rhi, pass->vertex_shader_module);
    }
  }

  memset(pass, 0, sizeof(*pass));
}

static bool s_renderer_post_process_pass_initialize(
    LDKRendererPostProcessPass* pass, LDKRendererConfig const* config)
{
  static const LDKRendererPostProcessVertex vertices[] = {
      {-1.0f, 1.0f, 0.0f, 1.0f},
      {1.0f, 1.0f, 1.0f, 1.0f},
      {1.0f, -1.0f, 1.0f, 0.0f},
      {-1.0f, 1.0f, 0.0f, 1.0f},
      {1.0f, -1.0f, 1.0f, 0.0f},
      {-1.0f, -1.0f, 0.0f, 0.0f},
  };

  if (pass == NULL || config == NULL || config->rhi == NULL)
  {
    return false;
  }

  memset(pass, 0, sizeof(*pass));
  pass->rhi = config->rhi;

  pass->vertex_shader_module = ldk_rhi_create_builtin_shader_module(
      pass->rhi, LDK_SHADER_POST_PROCESS_PASS, LDK_RHI_SHADER_STAGE_VERTEX);
  ldk_log_info("Renderer init: compiling generic Post Color shader.\n");
  pass->fragment_shader_module = ldk_rhi_create_builtin_shader_module(
      pass->rhi, LDK_SHADER_POST_PROCESS_PASS,
      LDK_RHI_SHADER_STAGE_FRAGMENT);
  ldk_log_info("Renderer init: compiling Post Composite shader.\n");
  pass->composite_fragment_shader_module = ldk_rhi_create_builtin_shader_module(
      pass->rhi, LDK_SHADER_POST_PROCESS_COMPOSITE_PASS,
      LDK_RHI_SHADER_STAGE_FRAGMENT);
  if (pass->vertex_shader_module == LDK_RHI_INVALID_RESOURCE ||
      pass->fragment_shader_module == LDK_RHI_INVALID_RESOURCE ||
      pass->composite_fragment_shader_module == LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_post_process_pass_terminate(pass);
    return false;
  }

  LDKRHIBindingsLayoutDesc bindings_layout = {0};
  ldk_rhi_bindings_layout_desc_defaults(&bindings_layout);
  bindings_layout.entry_count = 5;
  bindings_layout.entries[0].slot = 0;
  bindings_layout.entries[0].type = LDK_RHI_BINDING_TYPE_UNIFORM_BUFFER;
  bindings_layout.entries[0].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  bindings_layout.entries[1].slot = 1;
  bindings_layout.entries[1].type = LDK_RHI_BINDING_TYPE_TEXTURE_SAMPLER;
  bindings_layout.entries[1].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  bindings_layout.entries[2].slot = 2;
  bindings_layout.entries[2].type = LDK_RHI_BINDING_TYPE_TEXTURE_SAMPLER;
  bindings_layout.entries[2].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  bindings_layout.entries[3].slot = 3;
  bindings_layout.entries[3].type = LDK_RHI_BINDING_TYPE_TEXTURE_SAMPLER;
  bindings_layout.entries[3].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  bindings_layout.entries[4].slot = 4;
  bindings_layout.entries[4].type = LDK_RHI_BINDING_TYPE_TEXTURE_SAMPLER;
  bindings_layout.entries[4].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  pass->bindings_layout =
      ldk_rhi_bindings_layout_create(pass->rhi, &bindings_layout);
  if (pass->bindings_layout == LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_post_process_pass_terminate(pass);
    return false;
  }

  /* The compositor reads an LDR original and its LDR blurred copy,
   * reusing the main post-process UBO for focus and UV transformations. */
  LDKRHIBindingsLayoutDesc composite_layout = {0};
  ldk_rhi_bindings_layout_desc_defaults(&composite_layout);
  composite_layout.entry_count = 4;
  composite_layout.entries[0].slot = 0;
  composite_layout.entries[0].type = LDK_RHI_BINDING_TYPE_UNIFORM_BUFFER;
  composite_layout.entries[0].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  composite_layout.entries[1].slot = 1;
  composite_layout.entries[1].type = LDK_RHI_BINDING_TYPE_TEXTURE_SAMPLER;
  composite_layout.entries[1].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  composite_layout.entries[2].slot = 2;
  composite_layout.entries[2].type = LDK_RHI_BINDING_TYPE_TEXTURE_SAMPLER;
  composite_layout.entries[2].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  composite_layout.entries[3].slot = 3;
  composite_layout.entries[3].type = LDK_RHI_BINDING_TYPE_TEXTURE_SAMPLER;
  composite_layout.entries[3].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  pass->composite_bindings_layout =
      ldk_rhi_bindings_layout_create(pass->rhi, &composite_layout);
  if (pass->composite_bindings_layout == LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_post_process_pass_terminate(pass);
    return false;
  }

  LDKRHIPipelineDesc pipeline = {0};
  ldk_rhi_pipeline_desc_defaults(&pipeline);
  pipeline.vertex_shader_module = pass->vertex_shader_module;
  pipeline.fragment_shader_module = pass->fragment_shader_module;
  pipeline.bindings_layout = pass->bindings_layout;
  pipeline.topology = LDK_RHI_PRIMITIVE_TOPOLOGY_TRIANGLES;
  pipeline.blend_state.enabled = false;
  pipeline.depth_state.test_enabled = false;
  pipeline.depth_state.write_enabled = false;
  pipeline.raster_state.cull_mode = LDK_RHI_CULL_MODE_NONE;
  pipeline.raster_state.scissor_enabled = false;
  pipeline.vertex_layout.stride = sizeof(LDKRendererPostProcessVertex);
  pipeline.vertex_layout.attribute_count = 2;
  pipeline.vertex_layout.attributes[0].location = 0;
  pipeline.vertex_layout.attributes[0].format = LDK_RHI_VERTEX_FORMAT_FLOAT2;
  pipeline.vertex_layout.attributes[0].offset =
      (u32)offsetof(LDKRendererPostProcessVertex, x);
  pipeline.vertex_layout.attributes[1].location = 1;
  pipeline.vertex_layout.attributes[1].format = LDK_RHI_VERTEX_FORMAT_FLOAT2;
  pipeline.vertex_layout.attributes[1].offset =
      (u32)offsetof(LDKRendererPostProcessVertex, u);
  pipeline.color_attachment_count = 1;
  pipeline.color_formats[0] = LDK_RHI_FORMAT_RGBA8_UNORM;
  pipeline.depth_format = LDK_RHI_FORMAT_INVALID;
  ldk_log_info("Renderer init: linking generic Post Color pipeline.\n");
  pass->pipeline = ldk_rhi_pipeline_create(pass->rhi, &pipeline);
  if (pass->pipeline == LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_post_process_pass_terminate(pass);
    return false;
  }

  ldk_log_info("Renderer init: compiling/linking simple Post Color variants.\n");
  ldki_gl33_output_init(pass->rhi, &pipeline);

  /* Reuse precisely the same fullscreen vertex layout and raster state. */
  pipeline.fragment_shader_module = pass->composite_fragment_shader_module;
  pipeline.bindings_layout = pass->composite_bindings_layout;
  ldk_log_info("Renderer init: linking Post Composite pipeline.\n");
  pass->composite_pipeline = ldk_rhi_pipeline_create(pass->rhi, &pipeline);
  if (pass->composite_pipeline == LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_post_process_pass_terminate(pass);
    return false;
  }

  ldk_log_info("Renderer init: compiling/linking SSAO pipelines.\n");
  pass->ssao_fragment_shader_module = ldk_rhi_create_builtin_shader_module(
      pass->rhi, LDK_SHADER_SSAO_PASS, LDK_RHI_SHADER_STAGE_FRAGMENT);
  if (!pass->ssao_fragment_shader_module)
  {
    s_renderer_post_process_pass_terminate(pass);
    return false;
  }
  pipeline.fragment_shader_module = pass->ssao_fragment_shader_module;
  pipeline.color_formats[0] = LDK_RHI_FORMAT_RGBA16_FLOAT;
  pass->ssao_pipeline = ldk_rhi_pipeline_create(pass->rhi, &pipeline);
  if (!pass->ssao_pipeline)
  {
    s_renderer_post_process_pass_terminate(pass);
    return false;
  }
  ldk_log_info("Renderer init: compiling/linking optimized SSAO variants.\n");
  ldki_gl33_ssao_init(pass->rhi, &pipeline);

  LDKRHIBufferDesc vertex_buffer = {0};
  ldk_rhi_buffer_desc_defaults(&vertex_buffer);
  vertex_buffer.size = (u32)sizeof(vertices);
  vertex_buffer.usage =
      LDK_RHI_BUFFER_USAGE_VERTEX | LDK_RHI_BUFFER_USAGE_TRANSFER_DST;
  vertex_buffer.memory_usage = LDK_RHI_MEMORY_USAGE_GPU;
  vertex_buffer.initial_data = vertices;
  pass->vertex_buffer = ldk_rhi_buffer_create(pass->rhi, &vertex_buffer);
  if (pass->vertex_buffer == LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_post_process_pass_terminate(pass);
    return false;
  }

  LDKRHIBufferDesc params_buffer = {0};
  ldk_rhi_buffer_desc_defaults(&params_buffer);
  params_buffer.size = sizeof(LDKRendererPostProcessParams);
  params_buffer.usage =
      LDK_RHI_BUFFER_USAGE_UNIFORM | LDK_RHI_BUFFER_USAGE_TRANSFER_DST;
  params_buffer.memory_usage = LDK_RHI_MEMORY_USAGE_CPU_TO_GPU;
  pass->params_buffer = ldk_rhi_buffer_create(pass->rhi, &params_buffer);
  if (pass->params_buffer == LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_post_process_pass_terminate(pass);
    return false;
  }

  params_buffer.size = sizeof(LDKRendererSSAOParams);
  pass->ssao_params_buffer = ldk_rhi_buffer_create(pass->rhi, &params_buffer);
  if (!pass->ssao_params_buffer)
  {
    s_renderer_post_process_pass_terminate(pass);
    return false;
  }

  LDKRHISamplerDesc sampler = {0};
  ldk_rhi_sampler_desc_defaults(&sampler);
  pass->sampler = ldk_rhi_sampler_create(pass->rhi, &sampler);
  if (pass->sampler == LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_post_process_pass_terminate(pass);
    return false;
  }

  pass->is_initialized = true;
  return true;
}

static void s_renderer_post_process_pass_terminate(
    LDKRendererPostProcessPass* pass)
{
  if (pass == NULL)
  {
    return;
  }

  if (pass->rhi != NULL)
  {
    ldki_gl33_output_free(pass->rhi);
    if (pass->ssao_pipeline)
      ldk_rhi_pipeline_destroy(pass->rhi, pass->ssao_pipeline);
    if (pass->ssao_fragment_shader_module)
      ldk_rhi_shader_module_destroy(pass->rhi, pass->ssao_fragment_shader_module);
    if (pass->ssao_params_buffer)
      ldk_rhi_buffer_destroy(pass->rhi, pass->ssao_params_buffer);
    if (pass->sampler != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_sampler_destroy(pass->rhi, pass->sampler);
    }
    if (pass->params_buffer != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_buffer_destroy(pass->rhi, pass->params_buffer);
    }
    if (pass->vertex_buffer != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_buffer_destroy(pass->rhi, pass->vertex_buffer);
    }
    if (pass->composite_pipeline != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_pipeline_destroy(pass->rhi, pass->composite_pipeline);
    }
    if (pass->pipeline != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_pipeline_destroy(pass->rhi, pass->pipeline);
    }
    if (pass->composite_bindings_layout != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_bindings_layout_destroy(pass->rhi,
          pass->composite_bindings_layout);
    }
    if (pass->bindings_layout != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_bindings_layout_destroy(pass->rhi, pass->bindings_layout);
    }
    if (pass->composite_fragment_shader_module != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_shader_module_destroy(pass->rhi,
          pass->composite_fragment_shader_module);
    }
    if (pass->fragment_shader_module != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_shader_module_destroy(
          pass->rhi, pass->fragment_shader_module);
    }
    if (pass->vertex_shader_module != LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_shader_module_destroy(
          pass->rhi, pass->vertex_shader_module);
    }
  }

  memset(pass, 0, sizeof(*pass));
}

static LDKRHITexture s_renderer_view_output_texture(
    LDKRendererView const* view)
{
  if (view == NULL)
  {
    return LDK_RHI_INVALID_RESOURCE;
  }

  if (view->post_process_texture != LDK_RHI_INVALID_RESOURCE)
  {
    return view->post_process_texture;
  }

  return view->target.color_texture;
}

/* Reduced DOF is composed once per output pixel. Multiple independent
 * color samples (drunk/heat/chromatic) in the before-dither path need
 * the original full-resolution DOF so their per-sample colors stay correct.
 * After-dither also requires aligned staged color and scene depth UV. */
static u32 s_renderer_blur_resolution_divisor(
    const LDKRendererPostProcessing* post_processing)
{
  if (post_processing->blur_mode == LDK_BLUR_MODE_DOF)
  {
    bool drunk = post_processing->drunk_enabled &&
        s_renderer_saturate(post_processing->drunk_strength) > 0.0f;
    if (s_renderer_blur_after_dither(post_processing))
    {
      if (drunk ||
          (post_processing->screen_distortion_enabled &&
           isfinite(post_processing->screen_distortion_strength) &&
           post_processing->screen_distortion_strength != 0.0f) ||
          s_renderer_pixelation_active(post_processing))
        return 1u;
    }
    else if (drunk ||
        (post_processing->heat_enabled &&
         s_renderer_saturate(post_processing->heat_strength) > 0.0f &&
         s_renderer_clamp_finite(post_processing->heat_amplitude,
             0.0f, 32.0f, 4.0f) > 0.0f) ||
        (post_processing->chromatic_aberration_enabled &&
         s_renderer_saturate(post_processing->chromatic_aberration_strength) > 0.0f))
      return 1u;
  }
  switch (post_processing->blur_resolution)
  {
  case LDK_BLUR_RESOLUTION_HALF: return 2u;
  case LDK_BLUR_RESOLUTION_QUARTER: return 4u;
  default: return 1u;
  }
}

/* Shared project reference for pixel-based effects. Keep direct renderer
 * users compatible when they do not supply a project reference. */
static float s_renderer_post_viewport_scale(
    const LDKRendererPostProcessing *post_processing,
    const LDKRendererView *view)
{
  return (float)view->height / (float)(post_processing->viewport_reference_height
      ? post_processing->viewport_reference_height : 1080u);
}

static float s_renderer_dither_pattern_scale(
    const LDKRendererPostProcessing *post_processing,
    const LDKRendererView *view)
{
  float scale = s_renderer_clamp_finite(
      post_processing->dither_pattern_scale, 1.0f, 8.0f, 1.0f);
  if (post_processing->dither_scale_with_viewport)
    scale *= s_renderer_post_viewport_scale(post_processing, view);
  return fmaxf(floorf(scale + 0.5f), 1.0f);
}

/* Shared blur scale in full-resolution output pixels. The strength slider
 * remains normalized; only the effective sampling radius is scaled. This
 * must not depend on the resolution of the intermediate blur target. */
static float s_renderer_blur_pixel_scale(
    const LDKRendererPostProcessing *post_processing,
    const LDKRendererView *view)
{
  float scale = s_renderer_saturate(post_processing->blur_strength);
  if (post_processing->blur_scale_with_viewport)
    scale *= s_renderer_post_viewport_scale(post_processing, view);
  return scale;
}

/* Shared separable blur: works on scene-linear LDR/HDR (before) and on the
 * already encoded LDR post-process texture (after) without resampling scene. */
static void s_renderer_dof_params_get(
    LDKRendererPostProcessing const* post_processing,
    LDKRendererView const* view, float options[4], float focus[4],
    float projection[4])
{
  // Shader encoding: 0 = Gaussian, 1 = full DOF, 2 = reduced DOF.
  options[3] = post_processing->blur_mode == LDK_BLUR_MODE_DOF
      ? (s_renderer_blur_resolution_divisor(post_processing) > 1u
          ? 2.0f : 1.0f)
      : 0.0f;
  if (options[3] > 0.5f)
  {
    options[1] = 12.0f * s_renderer_blur_pixel_scale(post_processing, view);
  }
  focus[0] = s_renderer_clamp_finite(
      post_processing->dof_focus_distance, 0.0f, FLT_MAX, 15.0f);
  focus[1] = s_renderer_clamp_finite(
      post_processing->dof_focus_range, 0.0f, FLT_MAX, 5.0f) * 0.5f;
  focus[2] = s_renderer_clamp_finite(
      post_processing->dof_near_transition, 0.0f, FLT_MAX, 8.0f);
  focus[3] = s_renderer_clamp_finite(
      post_processing->dof_far_transition, 0.0f, FLT_MAX, 20.0f);
  // Clip-space Z and W coefficients (column-major projection matrix).
  projection[0] = view->projection.m[10];
  projection[1] = view->projection.m[14];
  projection[2] = view->projection.m[11];
  projection[3] = view->projection.m[15];
}

static void s_renderer_blur_profile_extent(LDKRenderer* renderer,
    LDKRendererView* view, u32 width, u32 height)
{
  if (view->id == renderer->game_view)
  {
    LDK_PROFILE_COUNTER_SET("Game blur target width", width);
    LDK_PROFILE_COUNTER_SET("Game blur target height", height);
  }
}

static bool s_renderer_blur_draw(LDKRenderer* renderer,
    LDKRendererView* view, LDKRHITexture input_texture,
    LDKRHIFormat input_format, LDKRHITexture* out_texture)
{
  if (renderer == NULL || view == NULL || out_texture == NULL)
  {
    return false;
  }

  *out_texture = input_texture;
  if (!s_renderer_blur_active(&view->post_processing))
  {
    s_renderer_blur_profile_extent(renderer, view, 0, 0);
    return true;
  }

  bool dof = view->post_processing.blur_mode == LDK_BLUR_MODE_DOF;
  u32 divisor = s_renderer_blur_resolution_divisor(&view->post_processing);
  // Full-resolution LDR DOF retains its existing fused compositor.
  // Reduced LDR DOF gathers into the low-resolution target first.
  if (dof && divisor == 1u &&
      s_renderer_blur_after_dither(&view->post_processing))
  {
    s_renderer_blur_profile_extent(renderer, view, 0, 0);
    return true;
  }

  // Ceiling division keeps odd extents and one-pixel views valid.
  u32 width = view->width / divisor + (view->width % divisor != 0u);
  u32 height = view->height / divisor + (view->height % divisor != 0u);
  if (!s_renderer_post_process_blur_textures_ensure(
          renderer, view, input_format, width, height) ||
      !s_renderer_post_process_blur_bindings_ensure(
          renderer, view, 0, input_texture) ||
      (!dof && !s_renderer_post_process_blur_bindings_ensure(
          renderer, view, 1, view->post_process_blur_textures[0])))
  {
    return false;
  }

  LDKRHIPipeline pipeline = LDK_RHI_INVALID_RESOURCE;
  if (input_format == LDK_RHI_FORMAT_RGBA16_FLOAT)
  {
    pipeline = renderer->blur_pass.hdr_pipeline;
  }
  else if (input_format == LDK_RHI_FORMAT_RGBA8_UNORM)
  {
    pipeline = renderer->blur_pass.ldr_pipeline;
  }
  if (pipeline == LDK_RHI_INVALID_RESOURCE)
  {
    return false;
  }

  s_renderer_blur_profile_extent(renderer, view, width, height);

  // Gaussian tap spacing in full-resolution output pixels, independent
  // of the size of the intermediate targets. DOF uses its own radius below.
  float sample_scale = dof ? 0.0f :
      4.0f * s_renderer_blur_pixel_scale(&view->post_processing, view);
  LDKRendererFrameDomainStats* stats =
      s_renderer_frame_stats_for_view(renderer, view);

  u32 pass_count = dof ? 1 : 2;
  for (u32 i = 0; i < pass_count; i++)
  {
    LDKRendererBlurParams params = {0};
    params.direction[0] = i == 0
        ? sample_scale / (float)view->width
        : 0.0f;
    params.direction[1] = i == 1
        ? sample_scale / (float)view->height
        : 0.0f;
    if (dof)
    {
      float options[4] = {0};
      s_renderer_dof_params_get(&view->post_processing, view, options,
          params.dof_focus, params.dof_projection);
      params.direction[2] = options[3];
      params.direction[3] = options[1];
    }
    if (!ldk_rhi_buffer_update(renderer->rhi,
            renderer->blur_pass.params_buffer, 0, sizeof(params), &params))
    {
      return false;
    }

    LDKRHIPassDesc pass_desc = {0};
    ldk_rhi_pass_desc_defaults(&pass_desc);
    pass_desc.color_attachment_count = 1;
    pass_desc.color_attachments[0].texture =
        view->post_process_blur_textures[i];
    pass_desc.color_attachments[0].load_op = LDK_RHI_LOAD_OP_CLEAR;
    pass_desc.color_attachments[0].store_op = LDK_RHI_STORE_OP_STORE;
    pass_desc.has_viewport = true;
    pass_desc.viewport.x = 0.0f;
    pass_desc.viewport.y = 0.0f;
    pass_desc.viewport.width = (float)width;
    pass_desc.viewport.height = (float)height;
    pass_desc.viewport.min_depth = 0.0f;
    pass_desc.viewport.max_depth = 1.0f;

    if (dof) LDKI_GPU_MARK(renderer->rhi, DOF, false);
    else if (!i) LDKI_GPU_MARK(renderer->rhi, BLUR_X, false);
    else LDKI_GPU_MARK(renderer->rhi, BLUR_Y, false);
    ldk_rhi_pass_begin(renderer->rhi, &pass_desc);
    ldk_rhi_pipeline_bind(renderer->rhi, pipeline);
    ldk_rhi_bindings_bind(renderer->rhi,
        view->post_process_blur_bindings[i]);
    ldk_rhi_vertex_buffer_bind(
        renderer->rhi, renderer->blur_pass.vertex_buffer, 0);

    LDKRHIDrawDesc draw_desc = {0};
    draw_desc.vertex_count = 6;
    draw_desc.first_vertex = 0;
    ldk_rhi_draw(renderer->rhi, &draw_desc);
    ldk_rhi_pass_end(renderer->rhi);
    if (dof) LDKI_GPU_MARK(renderer->rhi, DOF, true);
    else if (!i) LDKI_GPU_MARK(renderer->rhi, BLUR_X, true);
    else LDKI_GPU_MARK(renderer->rhi, BLUR_Y, true);
    s_renderer_debug_capture(renderer, view,
        i == 0 ? S_DEBUG_BLUR_FIRST : S_DEBUG_BLUR_VERTICAL,
        view->post_process_blur_textures[i],
        s_renderer_blur_after_dither(&view->post_processing)
            ? S_DEBUG_ENCODED_COLOR : s_renderer_debug_color_conversion(input_format));

    if (stats != NULL)
    {
      stats->draw_call_count += 1;
    }
  }

  *out_texture = view->post_process_blur_textures[pass_count - 1];
  return true;
}

static bool s_renderer_ssao_draw(LDKRenderer* renderer, LDKRendererView* view,
    LDKRHITexture* out_texture)
{
  *out_texture = view->target.color_texture;
  LDKRendererPostProcessing const* pp = &view->post_processing;
  if (!pp->enabled || !pp->ssao_enabled || !isfinite(pp->ssao_intensity) ||
      pp->ssao_intensity <= 0.0f)
  {
    s_renderer_ssao_destroy(renderer, view);
    return true;
  }
  LDKRendererPostProcessPass* pass = &renderer->post_process_pass;
  LDKRendererSSAOParams params = {0};
  bool invertible = false;
  params.projection = view->projection;
  params.inverse_projection = mat4_inverse_full(view->projection, &invertible);
  if (!invertible || view->target.color_format != LDK_RHI_FORMAT_RGBA16_FLOAT)
    return true;
  params.options[0] = s_renderer_clamp_finite(pp->ssao_radius, 0.01f, 5.0f, 0.5f);
  params.options[1] = s_renderer_clamp_finite(pp->ssao_intensity, 0.0f, 2.0f, 1.0f);
  params.options[2] = s_renderer_clamp_finite(pp->ssao_bias, 0.0f, 0.2f, 0.025f);
  u32 width = pp->ssao_half_resolution ? (view->width + 1) / 2 : view->width;
  u32 height = pp->ssao_half_resolution ? (view->height + 1) / 2 : view->height;
  bool reduced = width != view->width || height != view->height;
  LDKRHIPipeline raw = reduced ? ldki_gl33_half_ssao_pipeline(renderer->rhi, false) : 0;
  bool compact = raw != LDK_RHI_INVALID_RESOURCE;
  if (!compact) raw = ldki_gl33_ssao_pipeline(renderer->rhi, false);
  LDKRHIPipeline resolve = compact ? ldki_gl33_half_ssao_pipeline(renderer->rhi, true)
                                   : ldki_gl33_ssao_pipeline(renderer->rhi, true);
  LDK_PROFILE_COUNTER_SET("SSAO compact", compact ? 1 : 0);
  LDK_PROFILE_COUNTER_SET("SSAO samples", compact ? LDK_GL33_HALF_SSAO_SAMPLES : 16);
  LDK_PROFILE_COUNTER_SET("SSAO resolve taps", compact ? 4 : 9);
  LDK_PROFILE_COUNTER_SET("SSAO width", width);
  LDK_PROFILE_COUNTER_SET("SSAO height", height);
  LDK_PROFILE_COUNTER_SET("SSAO position cache", raw && !compact ? 1 : 0);
  if (view->ssao_width != width || view->ssao_height != height ||
      !view->ssao_textures[0] || !view->ssao_textures[1] ||
      !view->ssao_bindings[0] || !view->ssao_bindings[1])
  {
    s_renderer_ssao_destroy(renderer, view);
    for (u32 i = 0; i < 2; ++i)
    {
      LDKRHITextureDesc desc = {0};
      ldk_rhi_texture_desc_defaults(&desc);
      desc.type = LDK_RHI_TEXTURE_TYPE_2D;
      desc.format = i == 0 && raw ? LDK_RHI_FORMAT_RGBA32_FLOAT
                                  : LDK_RHI_FORMAT_RGBA16_FLOAT;
      if (i == 0 && compact) desc.format = LDK_GL33_HALF_SSAO_FORMAT;
      desc.width = i == 0 ? width : view->width;
      desc.height = i == 0 ? height : view->height;
      desc.depth = 1;
      desc.mip_count = 1;
      desc.layer_count = 1;
      desc.usage = LDK_RHI_TEXTURE_USAGE_RENDER_TARGET | LDK_RHI_TEXTURE_USAGE_SAMPLED;
      view->ssao_textures[i] = ldk_rhi_texture_create(renderer->rhi, &desc);
      if (!view->ssao_textures[i])
      {
        s_renderer_ssao_destroy(renderer, view);
        return false;
      }
      LDKRHIBindingsDesc bindings = {0};
      ldk_rhi_bindings_desc_defaults(&bindings);
      bindings.layout = pass->composite_bindings_layout;
      bindings.binding_count = 4;
      bindings.bindings[0].slot = 0;
      bindings.bindings[0].buffer = pass->ssao_params_buffer;
      bindings.bindings[0].buffer_size = sizeof(params);
      bindings.bindings[1].slot = 1;
      bindings.bindings[1].texture = view->target.color_texture;
      bindings.bindings[2].slot = 2;
      // Do not bind the raw AO target for sampling during its own draw.
      bindings.bindings[2].texture = i == 0 ? view->target.color_texture : view->ssao_textures[0];
      bindings.bindings[3].slot = 3;
      bindings.bindings[3].texture = view->target.depth_texture;
      for (u32 j = 1; j < 4; ++j)
        bindings.bindings[j].sampler = pass->sampler;
      view->ssao_bindings[i] = ldk_rhi_bindings_create(renderer->rhi, &bindings);
      if (!view->ssao_bindings[i])
      {
        s_renderer_ssao_destroy(renderer, view);
        return false;
      }
    }
    view->ssao_width = width;
    view->ssao_height = height;
  }
  for (u32 i = 0; i < 2; ++i)
  {
    params.options[3] = (float)i;
    if (!ldk_rhi_buffer_update(renderer->rhi, pass->ssao_params_buffer, 0,
            sizeof(params), &params))
      return false;
    LDKRHIPassDesc desc = {0};
    ldk_rhi_pass_desc_defaults(&desc);
    desc.color_attachment_count = 1;
    desc.color_attachments[0].texture = view->ssao_textures[i];
    desc.color_attachments[0].load_op = LDK_RHI_LOAD_OP_CLEAR;
    desc.color_attachments[0].store_op = LDK_RHI_STORE_OP_STORE;
    desc.has_viewport = true;
    desc.viewport.width = (float)(i == 0 ? width : view->width);
    desc.viewport.height = (float)(i == 0 ? height : view->height);
    desc.viewport.max_depth = 1.0f;
    if (i == 0) LDKI_GPU_MARK(renderer->rhi, SSAO_RAW, false);
    else LDKI_GPU_MARK(renderer->rhi, SSAO_RESOLVE, false);
    ldk_rhi_pass_begin(renderer->rhi, &desc);
    LDKRHIPipeline pipeline = i == 0 ? raw : resolve;
    ldk_rhi_pipeline_bind(renderer->rhi, pipeline ? pipeline : pass->ssao_pipeline);
    ldk_rhi_bindings_bind(renderer->rhi, view->ssao_bindings[i]);
    ldk_rhi_vertex_buffer_bind(renderer->rhi, pass->vertex_buffer, 0);
    LDKRHIDrawDesc draw = {0};
    draw.vertex_count = 6;
    ldk_rhi_draw(renderer->rhi, &draw);
    ldk_rhi_pass_end(renderer->rhi);
    if (i == 0) LDKI_GPU_MARK(renderer->rhi, SSAO_RAW, true);
    else LDKI_GPU_MARK(renderer->rhi, SSAO_RESOLVE, true);
    s_renderer_debug_capture(renderer, view,
        i == 0 ? S_DEBUG_SSAO_RAW : S_DEBUG_SSAO_COMPOSED,
        view->ssao_textures[i], i == 0 ? S_DEBUG_SCALAR : S_DEBUG_HDR_COLOR);
    LDKRendererFrameDomainStats* stats = s_renderer_frame_stats_for_view(renderer, view);
    if (stats != NULL)
      stats->draw_call_count += 1;
  }
  *out_texture = view->ssao_textures[1];
  return true;
}

static bool s_renderer_bloom_draw(LDKRenderer* renderer,
    LDKRendererView* view, LDKRHITexture input_texture,
    LDKRHITexture* out_texture)
{
  if (renderer == NULL || view == NULL || out_texture == NULL)
  {
    return false;
  }

  *out_texture = input_texture;
  if (!s_renderer_bloom_active(&view->post_processing))
  {
    return true;
  }

  if (view->target.color_format != LDK_RHI_FORMAT_RGBA16_FLOAT ||
      !s_renderer_post_process_bloom_textures_ensure(renderer, view) ||
      !s_renderer_post_process_bloom_bindings_ensure(renderer, view, 0,
          input_texture) ||
      !s_renderer_post_process_bloom_bindings_ensure(renderer, view, 1,
          view->post_process_bloom_textures[0]) ||
      !s_renderer_post_process_bloom_bindings_ensure(renderer, view, 2,
          view->post_process_bloom_textures[1]))
  {
    return false;
  }

  LDKRendererFrameDomainStats* stats =
      s_renderer_frame_stats_for_view(renderer, view);
  float radius = s_renderer_saturate(view->post_processing.bloom_radius);
  float sample_scale = 1.0f + radius * 5.0f;
  for (u32 i = 0; i < 3; i++)
  {
    LDKRendererBlurParams params = {0};
    if (i == 0)
    {
      params.direction[0] = s_renderer_clamp_finite(
          view->post_processing.bloom_threshold, 0.0f, 10.0f, 1.0f);
      params.direction[1] =
          s_renderer_saturate(view->post_processing.bloom_soft_knee);
    }
    else
    {
      params.direction[0] = i == 1
          ? sample_scale / (float)view->post_process_bloom_width
          : 0.0f;
      params.direction[1] = i == 2
          ? sample_scale / (float)view->post_process_bloom_height
          : 0.0f;
    }
    if (!ldk_rhi_buffer_update(renderer->rhi,
            renderer->blur_pass.params_buffer, 0, sizeof(params), &params))
    {
      return false;
    }

    LDKRHIPassDesc pass_desc = {0};
    ldk_rhi_pass_desc_defaults(&pass_desc);
    pass_desc.color_attachment_count = 1;
    pass_desc.color_attachments[0].texture =
        view->post_process_bloom_textures[i];
    pass_desc.color_attachments[0].load_op = LDK_RHI_LOAD_OP_CLEAR;
    pass_desc.color_attachments[0].store_op = LDK_RHI_STORE_OP_STORE;
    pass_desc.has_viewport = true;
    pass_desc.viewport.width = (float)view->post_process_bloom_width;
    pass_desc.viewport.height = (float)view->post_process_bloom_height;
    pass_desc.viewport.max_depth = 1.0f;

    ldk_rhi_pass_begin(renderer->rhi, &pass_desc);
    ldk_rhi_pipeline_bind(renderer->rhi, i == 0
        ? renderer->blur_pass.bloom_extract_pipeline
        : renderer->blur_pass.hdr_pipeline);
    ldk_rhi_bindings_bind(renderer->rhi,
        view->post_process_bloom_bindings[i]);
    ldk_rhi_vertex_buffer_bind(renderer->rhi,
        renderer->blur_pass.vertex_buffer, 0);
    LDKRHIDrawDesc draw_desc = {0};
    draw_desc.vertex_count = 6;
    ldk_rhi_draw(renderer->rhi, &draw_desc);
    ldk_rhi_pass_end(renderer->rhi);
    static const LDKRendererDebugTargetId debug_ids[] = {
        S_DEBUG_BLOOM_EXTRACT, S_DEBUG_BLOOM_HORIZONTAL, S_DEBUG_BLOOM_FINAL};
    s_renderer_debug_capture(renderer, view, debug_ids[i],
        view->post_process_bloom_textures[i], S_DEBUG_HDR_COLOR);

    if (stats != NULL)
    {
      stats->draw_call_count += 1;
    }
  }

  *out_texture = view->post_process_bloom_textures[2];
  return true;
}

/* Identical focus parameters drive either shader. The (optional) blur
 * mixture is done on linear scene color in BEFORE or LDR color in AFTER. */
static void s_renderer_blur_focus_params_get(
    LDKRendererPostProcessing const* post_processing,
    LDKRendererView const* view, float focus[4], float options[4])
{
  focus[0] = isfinite(post_processing->blur_focus_x)
      ? post_processing->blur_focus_x : 0.5f;
  focus[1] = isfinite(post_processing->blur_focus_y)
      ? post_processing->blur_focus_y : 0.5f;
  focus[2] = s_renderer_saturate(post_processing->blur_focus_size);
  focus[3] = s_renderer_saturate(post_processing->blur_focus_feather);
  options[1] = post_processing->blur_inverted ? 1.0f : 0.0f;
  options[2] = (float)view->width / (float)view->height;
}

/* All fullscreen post-process draws use the same quad and output extent. */
static void s_renderer_post_process_fullscreen_draw(LDKRenderer* renderer,
    LDKRendererView* view, LDKRHITexture output_texture,
    LDKRHIPipeline pipeline, LDKRHIBindings bindings)
{
  LDKRHIPassDesc pass_desc = {0};
  ldk_rhi_pass_desc_defaults(&pass_desc);
  pass_desc.color_attachment_count = 1;
  pass_desc.color_attachments[0].texture = output_texture;
  pass_desc.color_attachments[0].load_op = LDK_RHI_LOAD_OP_CLEAR;
  pass_desc.color_attachments[0].store_op = LDK_RHI_STORE_OP_STORE;
  pass_desc.has_viewport = true;
  pass_desc.viewport.width = (float)view->width;
  pass_desc.viewport.height = (float)view->height;
  pass_desc.viewport.max_depth = 1.0f;

  ldk_rhi_pass_begin(renderer->rhi, &pass_desc);
  ldk_rhi_pipeline_bind(renderer->rhi, pipeline);
  ldk_rhi_bindings_bind(renderer->rhi, bindings);
  ldk_rhi_vertex_buffer_bind(renderer->rhi,
      renderer->post_process_pass.vertex_buffer, 0);
  LDKRHIDrawDesc draw_desc = {0};
  draw_desc.vertex_count = 6;
  ldk_rhi_draw(renderer->rhi, &draw_desc);
  ldk_rhi_pass_end(renderer->rhi);

  LDKRendererFrameDomainStats* stats =
      s_renderer_frame_stats_for_view(renderer, view);
  if (stats != NULL)
  {
    stats->draw_call_count += 1;
  }
}

static bool s_renderer_post_process_encode_draw(LDKRenderer* renderer,
    LDKRendererView* view, LDKRHITexture output_texture)
{
  bool hardware;
  LDKRHIPipeline encoder = ldki_gl33_encode(renderer->rhi, output_texture, &hardware);
  if (!encoder)
    return false;

  if (hardware) LDKI_GPU_MARK(renderer->rhi, AUTO_SRGB, false);
  else LDKI_GPU_MARK(renderer->rhi, MANUAL_SRGB, false);
  s_renderer_post_process_fullscreen_draw(renderer, view, output_texture,
      encoder, view->post_process_bindings);
  if (hardware) LDKI_GPU_MARK(renderer->rhi, AUTO_SRGB, true);
  else LDKI_GPU_MARK(renderer->rhi, MANUAL_SRGB, true);
  return true;
}

static bool s_renderer_post_process_color_draw(LDKRenderer* renderer,
    LDKRendererView* view, LDKRHITexture output_texture,
    LDKRHITexture input_texture, LDKRHITexture blurred_texture,
    LDKRHITexture bloom_texture,
    bool apply_blur)
{
  if (!s_renderer_post_process_bindings_ensure(
          renderer, view, input_texture, blurred_texture, bloom_texture))
  {
    return false;
  }

  LDKRendererPostProcessing disabled = {0};
  const LDKRendererPostProcessing *post_processing =
      view->post_processing.enabled ? &view->post_processing : &disabled;
  bool blur_active = apply_blur && s_renderer_blur_active(post_processing);
  bool encode_only = s_renderer_encode_only(post_processing, blur_active);
  bool needs_composite = s_renderer_blur_after_dither(post_processing);
  // Skip the UBO upload only if the encoder is the last consumer.
  // Blur-after-dither still needs current focus/DOF parameters in its
  // separate compositor, even when the color stage is just sRGB encoding.
  if (encode_only && !needs_composite &&
      s_renderer_post_process_encode_draw(renderer, view, output_texture))
  {
    return true;
  }

  LDKRendererPostProcessParams params = {0};
  params.tonemapping[0] = post_processing->exposure;
  params.tonemapping[1] =
      post_processing->tonemapping_enabled ? 1.0f : 0.0f;
  params.color_adjustments[0] = post_processing->brightness;
  params.color_adjustments[1] = post_processing->contrast;
  params.color_adjustments[2] = post_processing->saturation;
  params.color_adjustments[3] =
      post_processing->color_enabled ? 1.0f : 0.0f;
  s_renderer_blur_focus_params_get(post_processing, view,
      params.blur_focus, params.blur_options);
  s_renderer_dof_params_get(post_processing, view,
      params.blur_options, params.dof_focus, params.dof_projection);
  params.blur_options[0] = blur_active ? 1.0f : 0.0f;
  params.vignette[0] =
      s_renderer_saturate(post_processing->vignette_intensity);
  params.vignette[1] =
      s_renderer_saturate(post_processing->vignette_radius);
  params.vignette[2] =
      s_renderer_saturate(post_processing->vignette_softness);
  params.vignette[3] =
      post_processing->vignette_enabled ? 1.0f : 0.0f;
  float distortion_strength =
      isfinite(post_processing->screen_distortion_strength)
      ? post_processing->screen_distortion_strength
      : 0.0f;
  if (distortion_strength < -1.0f)
  {
    distortion_strength = -1.0f;
  }
  else if (distortion_strength > 1.0f)
  {
    distortion_strength = 1.0f;
  }
  params.lens[0] = distortion_strength;
  params.lens[1] =
      post_processing->screen_distortion_enabled ? 1.0f : 0.0f;
  params.lens[2] =
      s_renderer_saturate(post_processing->chromatic_aberration_strength);
  params.lens[3] =
      post_processing->chromatic_aberration_enabled ? 1.0f : 0.0f;
  params.heat[0] =
      s_renderer_saturate(post_processing->heat_strength);
  params.heat[1] = s_renderer_clamp_finite(
      post_processing->heat_amplitude, 0.0f, 32.0f, 4.0f);
  params.heat[2] = s_renderer_clamp_finite(
      post_processing->heat_scale, 0.25f, 4.0f, 1.0f);
  params.heat[3] = s_renderer_clamp_finite(
      post_processing->heat_speed, 0.0f, 4.0f, 1.0f);
  params.stylization_options[0] =
      post_processing->heat_enabled ? 1.0f : 0.0f;
  params.stylization_options[1] =
      post_processing->inverse_enabled ? 1.0f : 0.0f;
  params.stylization_options[2] =
      post_processing->black_and_white_enabled ? 1.0f : 0.0f;
  params.stylization_options[3] =
      s_renderer_dither_active(post_processing) ? 1.0f : 0.0f;
  // Zero means disabled; quantize integer sizes once per view on the CPU.
  params.retro[0] = s_renderer_pixelation_active(post_processing)
      ? floorf(s_renderer_clamp_finite(post_processing->pixelation_size,
          1.0f, 16.0f, 1.0f) + 0.5f) : 0.0f;
  params.retro[1] = floorf(s_renderer_clamp_finite(
      post_processing->dither_color_levels, 2.0f, 16.0f, 4.0f) + 0.5f);
  params.retro[2] =
      s_renderer_saturate(post_processing->dither_strength);
  params.retro[3] = s_renderer_dither_pattern_scale(post_processing, view);
  params.retro_options[0] =
      post_processing->dither_pattern <= 2u
      ? (float)post_processing->dither_pattern
      : 2.0f;
  // Zero selects nearest-level posterization. Positive values are the
  // reciprocal width, so fragments need no extra division.
  float width = s_renderer_clamp_finite(
      post_processing->dither_transition_width, 0.0f, 1.0f, 0.35f);
  params.retro_options[1] = width > 0.0f ? 1.0f / fmaxf(width, 1e-5f) : 0.0f;
  // 0: fullscreen, 1: radial, 2: horizontal band. The new mode takes
  // precedence without invalidating scenes that already enable radial.
  params.retro_options[2] =
      post_processing->dither_horizontal_band_enabled ? 2.0f
      : post_processing->dither_radial_enabled ? 1.0f : 0.0f;
  params.retro_options[3] = s_renderer_clamp_finite(
      post_processing->dither_band_half_height,
      0.0f, 0.5f, 0.20f);
  params.retro_focus[0] = 0.5f + s_renderer_clamp_finite(
      post_processing->dither_offset_x, -1.0f, 1.0f, 0.0f);
  params.retro_focus[1] = 0.5f + s_renderer_clamp_finite(
      post_processing->dither_offset_y, -1.0f, 1.0f, 0.0f);
  params.retro_focus[2] =
      s_renderer_saturate(post_processing->dither_radius);
  params.retro_focus[3] =
      s_renderer_saturate(post_processing->dither_feather);
  params.drunk_primary[0] =
      s_renderer_saturate(post_processing->drunk_strength);
  params.drunk_primary[1] = s_renderer_clamp_finite(
      post_processing->drunk_speed, 0.0f, 4.0f, 1.0f);
  params.drunk_primary[2] = s_renderer_clamp_finite(
      post_processing->drunk_movement, 0.0f, 3.0f, 0.5f);
  params.drunk_primary[3] =
      post_processing->drunk_enabled ? 1.0f : 0.0f;
  params.drunk_secondary[0] =
      s_renderer_saturate(post_processing->drunk_ghosting);
  params.drunk_secondary[1] = s_renderer_saturate(
      post_processing->drunk_chromatic_aberration);
  params.animation[0] = renderer->animation_time_seconds;
  params.bloom_options[0] = s_renderer_bloom_active(post_processing)
      ? s_renderer_clamp_finite(
          post_processing->bloom_intensity, 0.0f, 3.0f, 0.0f)
      : 0.0f;
  if (!ldk_rhi_buffer_update(renderer->rhi,
          renderer->post_process_pass.params_buffer, 0, sizeof(params),
          &params))
  {
    return false;
  }

  // For blur-after-dither, preserve the fast encoder *after* publishing
  // the UBO consumed by the final compositor.
  if (encode_only && needs_composite &&
      s_renderer_post_process_encode_draw(renderer, view, output_texture))
  {
    return true;
  }

  bool tone = post_processing->tonemapping_enabled;
  LDKRHIPipeline pipeline = LDK_RHI_INVALID_RESOURCE;
  if ((tone || blur_active) && s_renderer_simple_post_allowed(post_processing))
  {
    bool hardware;
    pipeline = ldki_gl33_simple_post(renderer->rhi, output_texture,
        tone, blur_active, &hardware);
    if (pipeline)
    {
      if (hardware) { LDK_PROFILE_COUNTER_ADD("Post variants hardware sRGB", 1); }
      else { LDK_PROFILE_COUNTER_ADD("Post variants manual sRGB", 1); }
    }
  }

  LDKI_GPU_MARK(renderer->rhi, COLOR, false);
  if (pipeline)
  {
    if (tone && blur_active) LDKI_GPU_MARK(renderer->rhi, BLUR_TONE, false);
    else if (tone) LDKI_GPU_MARK(renderer->rhi, TONE, false);
    else LDKI_GPU_MARK(renderer->rhi, BLUR_COLOR, false);
  }
  s_renderer_post_process_fullscreen_draw(renderer, view, output_texture,
      pipeline ? pipeline : renderer->post_process_pass.pipeline,
      view->post_process_bindings);
  if (pipeline)
  {
    if (tone && blur_active) LDKI_GPU_MARK(renderer->rhi, BLUR_TONE, true);
    else if (tone) LDKI_GPU_MARK(renderer->rhi, TONE, true);
    else LDKI_GPU_MARK(renderer->rhi, BLUR_COLOR, true);
  }
  LDKI_GPU_MARK(renderer->rhi, COLOR, true);
  return true;
}

/* The compositor samples encoded LDR directly. No exposure, tonemapping,
 * color adjustment, vignette or retro pass is executed twice. */
static bool s_renderer_post_process_composite_draw(LDKRenderer* renderer,
    LDKRendererView* view, LDKRHITexture input_texture,
    LDKRHITexture blurred_texture)
{
  if (!s_renderer_post_process_composite_bindings_ensure(
          renderer, view, input_texture, blurred_texture))
  {
    return false;
  }

  LDKI_GPU_MARK(renderer->rhi, COMPOSITE, false);
  s_renderer_post_process_fullscreen_draw(renderer, view,
      view->post_process_texture,
      renderer->post_process_pass.composite_pipeline,
      view->post_process_composite_bindings);
  LDKI_GPU_MARK(renderer->rhi, COMPOSITE, true);
  return true;
}

static bool s_renderer_post_process_draw(
    LDKRenderer* renderer, LDKRendererView* view)
{
  if (renderer == NULL || view == NULL ||
      !renderer->post_process_pass.is_initialized ||
      !s_renderer_post_process_texture_ensure(renderer, view))
  {
    return false;
  }

  /* Bloom remains attached to the HDR scene before tonemapping, regardless
   * of blur order. It must not be extracted from dithered LDR pixels. */
  LDKRHITexture scene_texture = view->target.color_texture;
  LDK_PROFILE_BEGIN("SSAO Stage");
  LDKI_GPU_MARK(renderer->rhi, SSAO, false);
  bool ssao_ok = s_renderer_ssao_draw(renderer, view, &scene_texture);
  LDKI_GPU_MARK(renderer->rhi, SSAO, true);
  LDK_PROFILE_END();
  if (!ssao_ok)
    return false;
  LDKRHITexture bloom_texture = scene_texture;
  LDK_PROFILE_BEGIN("BLOOM Stage");
  LDKI_GPU_MARK(renderer->rhi, BLOOM, false);
  bool bloom_ok = s_renderer_bloom_draw(renderer, view, scene_texture, &bloom_texture);
  LDKI_GPU_MARK(renderer->rhi, BLOOM, true);
  LDK_PROFILE_END();
  if (!bloom_ok)
  {
    return false;
  }

  LDKRHITexture blurred_texture = scene_texture;
  if (s_renderer_blur_after_dither(&view->post_processing))
  {
    /* Stage color+retro exactly once. No in-place sampling: the staged LDR
     * texture and final LDR display texture are separate GPU resources. */
    if (!s_renderer_post_process_staging_texture_ensure(renderer, view) ||
        !s_renderer_post_process_color_draw(renderer, view,
            view->post_process_staging_texture,
            scene_texture, scene_texture, bloom_texture, false))
    {
      return false;
    }
    s_renderer_debug_capture(renderer, view, S_DEBUG_POST_STAGING,
        view->post_process_staging_texture, S_DEBUG_ENCODED_COLOR);
    if (!s_renderer_blur_draw(renderer, view,
            view->post_process_staging_texture, LDK_RHI_FORMAT_RGBA8_UNORM,
            &blurred_texture) ||
        !s_renderer_post_process_composite_draw(renderer, view,
            view->post_process_staging_texture, blurred_texture))
    {
      return false;
    }
  }
  else
  {
    /* Legacy order: preserve original post-process shader and blur focus
     * composition behavior, with no extra draws or intermediate targets. */
    if (!s_renderer_blur_draw(renderer, view, scene_texture,
            view->target.color_format, &blurred_texture) ||
        !s_renderer_post_process_color_draw(renderer, view,
            view->post_process_texture, scene_texture, blurred_texture, bloom_texture,
            s_renderer_blur_active(&view->post_processing)))
    {
      return false;
    }
  }

  return true;
}

bool ldk_renderer_view_post_processing_get(
    const LDKRenderer* renderer, LDKRendererViewId view_id,
    LDKRendererPostProcessing* out_post_processing)
{
  const LDKRendererView* view = s_renderer_view_find_const(renderer, view_id);
  if (!view || !out_post_processing)
    return false;
  *out_post_processing = view->post_processing;
  return true;
}

bool ldk_renderer_view_post_processing_set(
    LDKRenderer* renderer, LDKRendererViewId view_id,
    LDKRendererPostProcessing const* post_processing)
{
  if (renderer == NULL || !renderer->is_initialized ||
      post_processing == NULL)
  {
    return false;
  }

  LDKRendererView* view = s_renderer_view_find(renderer, view_id);
  if (view == NULL || !view->submitted ||
      view->width == 0 || view->height == 0)
  {
    return false;
  }

  view->post_processing = *post_processing;

  LDKRHIFormat scene_color_format = s_renderer_view_requires_hdr(view)
      ? LDK_RHI_FORMAT_RGBA16_FLOAT
      : LDK_RHI_FORMAT_RGBA8_UNORM;

  if (view->target.color_texture != LDK_RHI_INVALID_RESOURCE &&
      (view->target.width != (i32)view->width ||
          view->target.height != (i32)view->height ||
          view->target.color_format != scene_color_format))
  {
    s_renderer_ssao_destroy(renderer, view);
    s_renderer_post_process_bindings_destroy(renderer, view);
    s_renderer_post_process_composite_bindings_destroy(renderer, view);
    s_renderer_post_process_blur_bindings_destroy(renderer, view);
    s_renderer_post_process_bloom_bindings_destroy(renderer, view);
  }

  if (!s_renderer_target_ensure(renderer, &view->target,
          (i32)view->width, (i32)view->height, scene_color_format))
  {
    view->post_processing.enabled = false;
    return false;
  }

  if (!s_renderer_post_process_texture_ensure(renderer, view))
  {
    view->post_processing.enabled = false;
    return false;
  }

  return true;
}

static void s_renderer_present_view_pass(LDKRenderer* renderer,
    LDKRendererView const* view, const LDKRendererFrameDesc* frame_desc)
{
  if (renderer == NULL || view == NULL || frame_desc == NULL)
  {
    return;
  }

  LDKRHITexture color_texture = s_renderer_view_output_texture(view);
  if (color_texture == LDK_RHI_INVALID_RESOURCE)
  {
    return;
  }

  i32 width = frame_desc->framebuffer_width;
  i32 height = frame_desc->framebuffer_height;

  if (width <= 0 || height <= 0)
  {
    return;
  }

  float game_aspect = (float)renderer->game_width / (float)renderer->game_height;
  float framebuffer_aspect = (float)width / (float)height;
  float present_width = (float)width;
  float present_height = (float)height;

  if (framebuffer_aspect > game_aspect)
  {
    present_width = present_height * game_aspect;
  }
  else
  {
    present_height = present_width / game_aspect;
  }

  float present_x = ((float)width - present_width) * 0.5f;
  float present_y = ((float)height - present_height) * 0.5f;

  LDKUIRect uv = ldk_renderer_view_texture_uv_get(renderer);
  LDKUIVertex vertices[4] =
  {
    {present_x, present_y, uv.x, uv.y, 0xffffffffu},
    {present_x + present_width, present_y,
        uv.x + uv.w, uv.y, 0xffffffffu},
    {present_x + present_width, present_y + present_height,
        uv.x + uv.w, uv.y + uv.h, 0xffffffffu},
    {present_x, present_y + present_height,
        uv.x, uv.y + uv.h, 0xffffffffu},
  };

  u32 indices[6] =
  {
    0, 1, 2,
    0, 2, 3,
  };

  LDKUIDrawCmd command = {0};
  command.texture = (LDKUITextureHandle)color_texture;
  command.clip_rect.x = 0.0f;
  command.clip_rect.y = 0.0f;
  command.clip_rect.w = (float)width;
  command.clip_rect.h = (float)height;
  command.index_offset = 0;
  command.index_count = 6;

  LDKUIRenderData render_data = {0};
  render_data.vertices = vertices;
  render_data.vertex_count = 4;
  render_data.indices = indices;
  render_data.index_count = 6;
  render_data.commands = &command;
  render_data.command_count = 1;
  render_data.viewport_size.w = (float)width;
  render_data.viewport_size.h = (float)height;

  LDKRendererFrameDesc present_desc = *frame_desc;
  present_desc.clear_color = 0x000000FFu;
  present_desc.clear_color_enabled = true;

  s_renderer_ui_pass(renderer, &renderer->ui_pass,
      &renderer->current_frame_stats.game, &render_data, &present_desc, true);
}

