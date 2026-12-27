/* The renderer owns the catalog and its stable IDs; no pass names or nonzero
 * IDs belong in the editor. Only a selected, actually produced source is
 * converted, at its producer, while its contents are still valid. */
enum
{
  S_DEBUG_FINAL = 0,
  S_DEBUG_SCENE_COLOR = 1,
  S_DEBUG_SCENE_DEPTH = 2,
  S_DEBUG_SHADOW = 3,
  S_DEBUG_SSAO_RAW = 4,
  S_DEBUG_BLOOM_FINAL = 5,
  S_DEBUG_SSAO_COMPOSED = 6,
  S_DEBUG_BLOOM_EXTRACT = 7,
  S_DEBUG_BLOOM_HORIZONTAL = 8,
  S_DEBUG_BLUR_FIRST = 9,
  S_DEBUG_BLUR_VERTICAL = 10,
  S_DEBUG_POST_STAGING = 11,
  S_DEBUG_OVERLAY = 12,
  S_DEBUG_OVERLAY_DEPTH = 13,
  /* Keep the same ID as the optional SSAO improvements. */
  S_DEBUG_RECONSTRUCTED_NORMALS = 15
};

static const LDKRendererDebugTarget s_debug_targets[] = {
    {S_DEBUG_FINAL, "Final Color", 0.0f, 0.0f},
    {S_DEBUG_SCENE_COLOR, "Scene Color", 0.0f, 0.0f},
    {S_DEBUG_SCENE_DEPTH, "Scene Depth", 1000.0f, 50.0f},
    {S_DEBUG_RECONSTRUCTED_NORMALS, "Reconstructed Normals", 0.0f, 0.0f},
    {S_DEBUG_SHADOW, "Shadow Map", 1.0f, 1.0f},
    {S_DEBUG_SSAO_RAW, "SSAO Raw", 0.0f, 0.0f},
    {S_DEBUG_SSAO_COMPOSED, "Scene + SSAO", 0.0f, 0.0f},
    {S_DEBUG_BLOOM_EXTRACT, "Bloom Extraction", 0.0f, 0.0f},
    {S_DEBUG_BLOOM_HORIZONTAL, "Bloom Horizontal", 0.0f, 0.0f},
    {S_DEBUG_BLOOM_FINAL, "Bloom Final", 0.0f, 0.0f},
    {S_DEBUG_BLUR_FIRST, "Blur First Pass", 0.0f, 0.0f},
    {S_DEBUG_BLUR_VERTICAL, "Blur Vertical", 0.0f, 0.0f},
    {S_DEBUG_POST_STAGING, "Post Process Staging", 0.0f, 0.0f},
    {S_DEBUG_OVERLAY, "Editor Overlay", 0.0f, 0.0f},
    {S_DEBUG_OVERLAY_DEPTH, "Overlay Depth", 1000.0f, 50.0f}
};

typedef struct SRendererDebugParams
{
  Mat4 inverse_projection;
  float options[4]; /* conversion, range min, range max, output aspect */
} SRendererDebugParams;

LDK_STATIC_ASSERT(sizeof(SRendererDebugParams) == 80, debug_params_std140_size);

const LDKRendererDebugTarget* ldk_renderer_debug_targets_get(u32* out_count)
{
  if (out_count)
    *out_count = (u32)(sizeof(s_debug_targets) / sizeof(s_debug_targets[0]));
  return s_debug_targets;
}

static const LDKRendererDebugTarget* s_renderer_debug_target_find(
    LDKRendererDebugTargetId id)
{
  for (u32 i = 0; i < (u32)(sizeof(s_debug_targets) /
          sizeof(s_debug_targets[0])); ++i)
    if (s_debug_targets[i].id == id)
      return &s_debug_targets[i];
  return NULL;
}

static void s_renderer_debug_pass_destroy(LDKRenderer* renderer)
{
  LDKRendererDebugPass* pass = &renderer->debug_pass;
  if (renderer->rhi)
  {
    ldk_rhi_pipeline_destroy(renderer->rhi, pass->pipeline);
    ldk_rhi_bindings_layout_destroy(renderer->rhi, pass->bindings_layout);
    ldk_rhi_shader_module_destroy(renderer->rhi, pass->fragment_shader_module);
    ldk_rhi_buffer_destroy(renderer->rhi, pass->params_buffer);
    ldk_rhi_sampler_destroy(renderer->rhi, pass->sampler);
  }
  memset(pass, 0, sizeof(*pass));
}

static bool s_renderer_debug_pass_ensure(LDKRenderer* renderer)
{
  LDKRendererDebugPass* pass = &renderer->debug_pass;
  if (pass->pipeline)
    return true;
  if (!renderer->post_process_pass.is_initialized)
    return false;

  LDKRHIContext* rhi = renderer->rhi;
  pass->fragment_shader_module = ldk_rhi_create_builtin_shader_module(
      rhi, LDK_SHADER_DEBUG_VIEW_PASS, LDK_RHI_SHADER_STAGE_FRAGMENT);

  LDKRHIBindingsLayoutDesc layout = {0};
  ldk_rhi_bindings_layout_desc_defaults(&layout);
  layout.entry_count = 2;
  layout.entries[0].slot = 0;
  layout.entries[0].type = LDK_RHI_BINDING_TYPE_UNIFORM_BUFFER;
  layout.entries[0].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  layout.entries[1].slot = 1;
  layout.entries[1].type = LDK_RHI_BINDING_TYPE_TEXTURE_SAMPLER;
  layout.entries[1].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
  pass->bindings_layout = ldk_rhi_bindings_layout_create(rhi, &layout);

  LDKRHIBufferDesc params = {0};
  ldk_rhi_buffer_desc_defaults(&params);
  params.size = sizeof(SRendererDebugParams);
  params.usage = LDK_RHI_BUFFER_USAGE_UNIFORM |
      LDK_RHI_BUFFER_USAGE_TRANSFER_DST;
  params.memory_usage = LDK_RHI_MEMORY_USAGE_CPU_TO_GPU;
  pass->params_buffer = ldk_rhi_buffer_create(rhi, &params);

  LDKRHISamplerDesc sampler = {0};
  ldk_rhi_sampler_desc_defaults(&sampler);
  sampler.min_filter = LDK_RHI_FILTER_NEAREST;
  sampler.mag_filter = LDK_RHI_FILTER_NEAREST;
  sampler.mip_filter = LDK_RHI_FILTER_NONE;
  sampler.wrap_u = LDK_RHI_WRAP_CLAMP_TO_EDGE;
  sampler.wrap_v = LDK_RHI_WRAP_CLAMP_TO_EDGE;
  pass->sampler = ldk_rhi_sampler_create(rhi, &sampler);

  if (pass->fragment_shader_module && pass->bindings_layout &&
      pass->params_buffer && pass->sampler)
  {
    LDKRHIPipelineDesc pipeline = {0};
    ldk_rhi_pipeline_desc_defaults(&pipeline);
    pipeline.vertex_shader_module = renderer->post_process_pass.vertex_shader_module;
    pipeline.fragment_shader_module = pass->fragment_shader_module;
    pipeline.bindings_layout = pass->bindings_layout;
    pipeline.topology = LDK_RHI_PRIMITIVE_TOPOLOGY_TRIANGLES;
    pipeline.blend_state.enabled = false;
    pipeline.depth_state.test_enabled = false;
    pipeline.depth_state.write_enabled = false;
    pipeline.raster_state.cull_mode = LDK_RHI_CULL_MODE_NONE;
    pipeline.raster_state.scissor_enabled = false;
    /* Same fullscreen vertex buffer used by the post-process pass: xy, uv. */
    pipeline.vertex_layout.stride = 4u * sizeof(float);
    pipeline.vertex_layout.attribute_count = 2;
    pipeline.vertex_layout.attributes[0].location = 0;
    pipeline.vertex_layout.attributes[0].format = LDK_RHI_VERTEX_FORMAT_FLOAT2;
    pipeline.vertex_layout.attributes[1].location = 1;
    pipeline.vertex_layout.attributes[1].format = LDK_RHI_VERTEX_FORMAT_FLOAT2;
    pipeline.vertex_layout.attributes[1].offset = 2u * sizeof(float);
    pipeline.color_attachment_count = 1;
    pipeline.color_formats[0] = LDK_RHI_FORMAT_RGBA8_UNORM;
    pipeline.depth_format = LDK_RHI_FORMAT_INVALID;
    pass->pipeline = ldk_rhi_pipeline_create(rhi, &pipeline);
  }
  if (!pass->pipeline)
  {
    s_renderer_debug_pass_destroy(renderer);
    return false;
  }
  return true;
}

static void s_renderer_debug_bindings_destroy(
    LDKRenderer* renderer, LDKRendererView* view)
{
  if (view->debug_bindings)
    ldk_rhi_bindings_destroy(renderer->rhi, view->debug_bindings);
  view->debug_bindings = LDK_RHI_INVALID_RESOURCE;
  view->debug_source_texture = LDK_RHI_INVALID_RESOURCE;
}

/* Source handles can be recycled, so invalidate before the source is freed. */
static void s_renderer_debug_source_release(
    LDKRenderer* renderer, LDKRHITexture texture)
{
  if (!texture)
    return;
  for (u32 i = 0; i < renderer->view_count; ++i)
  {
    LDKRendererView* view = &renderer->views[i];
    if (view->debug_source_texture == texture)
      s_renderer_debug_bindings_destroy(renderer, view);
  }
}

static void s_renderer_debug_view_destroy(
    LDKRenderer* renderer, LDKRendererView* view)
{
  s_renderer_debug_bindings_destroy(renderer, view);
  if (view->debug_display_texture)
  {
    ldki_renderer_ui_pass_remove_texture_bindings(
        &renderer->ui_pass, view->debug_display_texture);
    ldk_rhi_texture_destroy(renderer->rhi, view->debug_display_texture);
  }
  view->debug_display_texture = LDK_RHI_INVALID_RESOURCE;
  view->debug_target_id = S_DEBUG_FINAL;
  view->debug_last_target_id = S_DEBUG_FINAL;
  view->debug_last_status = LDK_RENDERER_DEBUG_PENDING;
  view->debug_captured = false;
}

static bool s_renderer_debug_display_ensure(
    LDKRenderer* renderer, LDKRendererView* view)
{
  if (view->debug_display_texture)
    return true;
  LDKRHITextureDesc desc = {0};
  ldk_rhi_texture_desc_defaults(&desc);
  desc.type = LDK_RHI_TEXTURE_TYPE_2D;
  desc.format = LDK_RHI_FORMAT_RGBA8_UNORM;
  desc.width = view->width;
  desc.height = view->height;
  desc.depth = 1;
  desc.mip_count = 1;
  desc.layer_count = 1;
  desc.usage = LDK_RHI_TEXTURE_USAGE_RENDER_TARGET | LDK_RHI_TEXTURE_USAGE_SAMPLED;
  view->debug_display_texture = ldk_rhi_texture_create(renderer->rhi, &desc);
  return view->debug_display_texture != LDK_RHI_INVALID_RESOURCE;
}

static void s_renderer_debug_begin_pass(LDKRenderer* renderer,
    const LDKRendererView* view, LDKRHIColor clear)
{
  LDKRHIPassDesc desc = {0};
  ldk_rhi_pass_desc_defaults(&desc);
  desc.color_attachment_count = 1;
  desc.color_attachments[0].texture = view->debug_display_texture;
  desc.color_attachments[0].load_op = LDK_RHI_LOAD_OP_CLEAR;
  desc.color_attachments[0].store_op = LDK_RHI_STORE_OP_STORE;
  desc.color_attachments[0].clear_color = clear;
  desc.has_viewport = true;
  desc.viewport.width = (float)view->width;
  desc.viewport.height = (float)view->height;
  desc.viewport.max_depth = 1.0f;
  ldk_rhi_pass_begin(renderer->rhi, &desc);
}

typedef enum SRendererDebugConversion
{
  S_DEBUG_LINEAR_COLOR = 0,
  S_DEBUG_LINEAR_DEPTH = 1,
  S_DEBUG_SCALAR = 2,
  S_DEBUG_ENCODED_COLOR = 3,
  S_DEBUG_HDR_COLOR = 4,
  S_DEBUG_NORMALS = 5
} SRendererDebugConversion;

static void s_renderer_debug_capture(LDKRenderer* renderer, LDKRendererView* view,
    LDKRendererDebugTargetId id, LDKRHITexture source, SRendererDebugConversion conversion)
{
  if (view->debug_target_id != id || view->debug_captured ||
      !view->debug_display_texture || !source)
    return;

  SRendererDebugParams params = {0};
  if (conversion == S_DEBUG_LINEAR_DEPTH || conversion == S_DEBUG_NORMALS)
  {
    bool invertible = false;
    params.inverse_projection = mat4_inverse_full(view->projection, &invertible);
    if (!invertible)
      return;
  }
  params.options[0] = (float)conversion;
  params.options[1] = view->debug_min;
  params.options[2] = view->debug_max;
  params.options[3] = (float)view->width / (float)view->height;

  LDKRendererDebugPass* pass = &renderer->debug_pass;
  if (!view->debug_bindings || view->debug_source_texture != source)
  {
    s_renderer_debug_bindings_destroy(renderer, view);
    LDKRHIBindingsDesc bindings = {0};
    ldk_rhi_bindings_desc_defaults(&bindings);
    bindings.layout = pass->bindings_layout;
    bindings.binding_count = 2;
    bindings.bindings[0].slot = 0;
    bindings.bindings[0].buffer = pass->params_buffer;
    bindings.bindings[0].buffer_size = sizeof(params);
    bindings.bindings[1].slot = 1;
    bindings.bindings[1].texture = source;
    bindings.bindings[1].sampler = pass->sampler;
    view->debug_bindings = ldk_rhi_bindings_create(renderer->rhi, &bindings);
    if (!view->debug_bindings)
      return;
    view->debug_source_texture = source;
  }
  if (!ldk_rhi_buffer_update(renderer->rhi, pass->params_buffer, 0,
          sizeof(params), &params))
    return;

  LDK_PROFILE_BEGIN("Debug Texture Draw");
  LDKI_GPU_MARK(renderer->rhi, DEBUG, false);
  s_renderer_debug_begin_pass(renderer, view, (LDKRHIColor){0, 0, 0, 1});
  ldk_rhi_pipeline_bind(renderer->rhi, pass->pipeline);
  ldk_rhi_bindings_bind(renderer->rhi, view->debug_bindings);
  ldk_rhi_vertex_buffer_bind(renderer->rhi, renderer->post_process_pass.vertex_buffer, 0);
  LDKRHIDrawDesc draw = {0};
  draw.vertex_count = 6;
  ldk_rhi_draw(renderer->rhi, &draw);
  ldk_rhi_pass_end(renderer->rhi);
  LDKI_GPU_MARK(renderer->rhi, DEBUG, true);
  LDK_PROFILE_END();
  view->debug_captured = true;
  LDKRendererFrameDomainStats* stats = s_renderer_frame_stats_for_view(renderer, view);
  if (stats)
    stats->draw_call_count += 1;
}

static SRendererDebugConversion s_renderer_debug_color_conversion(LDKRHIFormat format)
{
  return format == LDK_RHI_FORMAT_RGBA16_FLOAT ? S_DEBUG_HDR_COLOR : S_DEBUG_LINEAR_COLOR;
}

/* Do not display stale pixels when an optional pass did not run this frame. */
static void s_renderer_debug_finish(LDKRenderer* renderer, LDKRendererView* view)
{
  if (!view->debug_target_id || !view->debug_display_texture)
    return;
  if (!view->debug_captured)
  {
    s_renderer_debug_begin_pass(renderer, view, (LDKRHIColor){0.08f, 0.08f, 0.08f, 1});
    ldk_rhi_pass_end(renderer->rhi);
  }
  view->debug_last_target_id = view->debug_target_id;
  view->debug_last_status = view->debug_captured ?
      LDK_RENDERER_DEBUG_READY : LDK_RENDERER_DEBUG_UNAVAILABLE;
}
