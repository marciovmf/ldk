#include <ldk_common.h>
#include <stdx/stdx_common.h>
#define X_IMPL_TEST
#include <stdx/stdx_test.h>

#include <module/ldk_rhi.h>
#include <module/ldk_renderer.h>
#include <module/ldk_asset_manager.h>
#include <component/ldk_mesh_source.h>


#include <stdlib.h>
#include <string.h>

typedef struct TestRHIBackend
{
  int shutdown_count;
  int frame_begin_count;
  int frame_end_count;
  int pass_begin_count;
  int pass_end_count;
  int pipeline_bind_count;
  int bind_bindings_count;
  int vertex_buffer_bind_count;
  int bind_index_buffer_count;
  int set_viewport_count;
  int set_scissor_count;
  int draw_count;
  int draw_indexed_count;
  int draw_indexed_instanced_count;
  LDKRHIDrawIndexedInstancedDesc last_draw_indexed_instanced;
  int destroy_buffer_count;
  u32 create_buffer_count;
  u32 fail_create_at;
  int pipeline_destroy_count;
  int bindings_destroy_count;
  u32 texture_update_count;
  u32 debug_texture_create_count;
  LDKRHITextureDesc last_debug_texture_desc;
  LDKRHITexture fail_texture;
  LDKRHITexture updated_textures[8];
  u8 updated_pixels[8][8];
  u32 updated_sizes[8];
}
TestRHIBackend;

static void test_backend_shutdown(void* user_data)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  backend->shutdown_count++;
}

static void test_backend_frame_begin(void* user_data)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  backend->frame_begin_count++;
}

static void test_backend_frame_end(void* user_data)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  backend->frame_end_count++;
}

static void test_backend_pass_begin(void* user_data, const LDKRHIPassDesc* desc)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  (void)desc;
  backend->pass_begin_count++;
}

static void test_backend_pass_end(void* user_data)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  backend->pass_end_count++;
}

static void test_backend_pipeline_bind(void* user_data, LDKRHIPipeline pipeline)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  (void)pipeline;
  backend->pipeline_bind_count++;
}

static void test_backend_bind_bindings(void* user_data, LDKRHIBindings bindings)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  (void)bindings;
  backend->bind_bindings_count++;
}

static void test_backend_vertex_buffer_bind(void* user_data, LDKRHIBuffer buffer, uint32_t offset)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  (void)buffer;
  (void)offset;
  backend->vertex_buffer_bind_count++;
}

static void test_backend_bind_index_buffer(void* user_data, LDKRHIBuffer buffer, uint32_t offset, LDKRHIIndexType index_type)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  (void)buffer;
  (void)offset;
  (void)index_type;
  backend->bind_index_buffer_count++;
}

static void test_backend_set_viewport(void* user_data, const LDKRHIViewport* viewport)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  (void)viewport;
  backend->set_viewport_count++;
}

static void test_backend_set_scissor(void* user_data, const LDKRHIRect* scissor)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  (void)scissor;
  backend->set_scissor_count++;
}

static void test_backend_draw(void* user_data, const LDKRHIDrawDesc* desc)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  (void)desc;
  backend->draw_count++;
}

static void test_backend_draw_indexed(void* user_data, const LDKRHIDrawIndexedDesc* desc)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  (void)desc;
  backend->draw_indexed_count++;
}

static void test_backend_draw_indexed_instanced(
    void* user_data, const LDKRHIDrawIndexedInstancedDesc* desc)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  backend->draw_indexed_instanced_count++;
  backend->last_draw_indexed_instanced = *desc;
}

static void test_backend_destroy_buffer(void* user_data, LDKRHIBuffer buffer)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  (void)buffer;
  backend->destroy_buffer_count++;
}

static void test_backend_pipeline_destroy(void* user_data, LDKRHIPipeline pipeline)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  (void)pipeline;
  backend->pipeline_destroy_count++;
}

static void test_backend_bindings_destroy(void* user_data, LDKRHIBindings bindings)
{
  TestRHIBackend* backend = (TestRHIBackend*)user_data;
  (void)bindings;
  backend->bindings_destroy_count++;
}

static LDKRHIBuffer test_backend_create_buffer(void *user_data,
    const LDKRHIBufferDesc *desc)
{
  TestRHIBackend *backend = user_data;
  (void)desc;
  ++backend->create_buffer_count;
  return backend->create_buffer_count == backend->fail_create_at ?
      LDK_RHI_INVALID_RESOURCE : (LDKRHIBuffer)backend->create_buffer_count;
}

static LDKRHITexture test_backend_debug_texture_create(
    void* user_data, const LDKRHITextureDesc* desc)
{
  TestRHIBackend* backend = user_data;
  backend->last_debug_texture_desc = *desc;
  return (LDKRHITexture)(100u + ++backend->debug_texture_create_count);
}

static bool test_backend_texture_update(void *user_data, LDKRHITexture texture,
    u32 mip_level, u32 layer, const void *data, u32 size)
{
  TestRHIBackend *backend = user_data;
  (void)mip_level;
  (void)layer;
  u32 i = backend->texture_update_count++;
  if (i < 8u)
  {
    backend->updated_textures[i] = texture;
    backend->updated_sizes[i] = size;
    if (size <= sizeof(backend->updated_pixels[i]))
      memcpy(backend->updated_pixels[i], data, size);
  }
  return texture != backend->fail_texture;
}

static LDKRHIFunctions test_rhi_functions(void)
{
  LDKRHIFunctions functions = {0};

  functions.shutdown = test_backend_shutdown;
  functions.buffer_destroy = test_backend_destroy_buffer;
  functions.buffer_create = test_backend_create_buffer;
  functions.texture_update = test_backend_texture_update;
  functions.pipeline_destroy = test_backend_pipeline_destroy;
  functions.bindings_destroy = test_backend_bindings_destroy;
  functions.frame_begin = test_backend_frame_begin;
  functions.frame_end = test_backend_frame_end;
  functions.pass_begin = test_backend_pass_begin;
  functions.pass_end = test_backend_pass_end;
  functions.pipeline_bind = test_backend_pipeline_bind;
  functions.bindings_bind = test_backend_bind_bindings;
  functions.vertex_buffer_bind = test_backend_vertex_buffer_bind;
  functions.index_buffer_bind = test_backend_bind_index_buffer;
  functions.viewport_set = test_backend_set_viewport;
  functions.scissor_set = test_backend_set_scissor;
  functions.draw = test_backend_draw;
  functions.draw_indexed = test_backend_draw_indexed;
  functions.draw_indexed_instanced = test_backend_draw_indexed_instanced;

  return functions;
}

static bool test_rhi_init(LDKRHIContext* rhi, TestRHIBackend* backend)
{
  LDKRHIContextDesc desc = {0};
  LDKRHIFunctions functions = test_rhi_functions();

  desc.backend_type = LDK_RHI_BACKEND_OPENGL33;
  desc.backend_user_data = backend;

  return ldk_rhi_initialize(rhi, &desc, &functions);
}

static LDKRHIPassDesc test_rhi_pass_desc(void)
{
  LDKRHIPassDesc desc;

  ldk_rhi_pass_desc_defaults(&desc);

  desc.color_attachment_count = 1;
  desc.color_attachments[0].texture = LDK_RHI_INVALID_RESOURCE;
  desc.color_attachments[0].load_op = LDK_RHI_LOAD_OP_CLEAR;
  desc.color_attachments[0].store_op = LDK_RHI_STORE_OP_STORE;

  return desc;
}

static void test_rhi_bind_complete_indexed_state(LDKRHIContext* rhi)
{
  ldk_rhi_pipeline_bind(rhi, 1);
  ldk_rhi_bindings_bind(rhi, 1);
  ldk_rhi_vertex_buffer_bind(rhi, 1, 0);
  ldk_rhi_index_buffer_bind(rhi, 2, 0, LDK_RHI_INDEX_TYPE_UINT32);
}

int test_rhi_sampler_mip_filter_none_is_valid(void)
{
  LDKRHISamplerDesc desc;

  ldk_rhi_sampler_desc_defaults(&desc);
  ASSERT_TRUE(ldk_rhi_is_valid_sampler_desc(&desc));

  desc.mip_filter = LDK_RHI_FILTER_NONE;
  ASSERT_TRUE(ldk_rhi_is_valid_sampler_desc(&desc));
  desc.anisotropy = 16u;
  ASSERT_TRUE(ldk_rhi_is_valid_sampler_desc(&desc));
  desc.anisotropy = 17u;
  ASSERT_FALSE(ldk_rhi_is_valid_sampler_desc(&desc));
  desc.anisotropy = 0u;

  desc.min_filter = LDK_RHI_FILTER_NONE;
  ASSERT_FALSE(ldk_rhi_is_valid_sampler_desc(&desc));

  ldk_rhi_sampler_desc_defaults(&desc);
  desc.mag_filter = LDK_RHI_FILTER_NONE;
  ASSERT_FALSE(ldk_rhi_is_valid_sampler_desc(&desc));

  return 0;
}

int test_rhi_pipeline_defaults_are_sane(void)
{
  LDKRHIPipelineDesc desc;

  ldk_rhi_pipeline_desc_defaults(&desc);

  ASSERT_TRUE(desc.topology == LDK_RHI_PRIMITIVE_TOPOLOGY_TRIANGLES);
  ASSERT_TRUE(desc.blend_state.color_write_mask == LDK_RHI_COLOR_WRITE_MASK_ALL);
  ASSERT_TRUE(desc.depth_state.test_enabled == true);
  ASSERT_TRUE(desc.depth_state.write_enabled == true);
  ASSERT_TRUE(desc.depth_state.compare_op == LDK_RHI_COMPARE_OP_LESS_EQUAL);
  ASSERT_TRUE(desc.raster_state.cull_mode == LDK_RHI_CULL_MODE_BACK);
  ASSERT_TRUE(desc.raster_state.front_face == LDK_RHI_FRONT_FACE_CCW);

  return 0;
}

int test_rhi_pass_begin_requires_active_frame(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);
  LDKRHIPassDesc pass = test_rhi_pass_desc();

  ASSERT_TRUE(initialized);

  ldk_rhi_pass_begin(&rhi, &pass);

  ASSERT_TRUE(backend.pass_begin_count == 0);

  ldk_rhi_terminate(&rhi);

  return 0;
}

int test_rhi_draw_indexed_requires_active_pass(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);
  LDKRHIDrawIndexedDesc draw = {0};

  ASSERT_TRUE(initialized);

  draw.index_count = 3;

  ldk_rhi_frame_begin(&rhi);
  test_rhi_bind_complete_indexed_state(&rhi);
  ldk_rhi_draw_indexed(&rhi, &draw);

  ASSERT_TRUE(backend.draw_indexed_count == 0);

  ldk_rhi_frame_end(&rhi);
  ldk_rhi_terminate(&rhi);

  return 0;
}

int test_rhi_draw_indexed_requires_pipeline(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);
  LDKRHIPassDesc pass = test_rhi_pass_desc();
  LDKRHIDrawIndexedDesc draw = {0};

  ASSERT_TRUE(initialized);

  draw.index_count = 3;

  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_pass_begin(&rhi, &pass);
  ldk_rhi_bindings_bind(&rhi, 1);
  ldk_rhi_vertex_buffer_bind(&rhi, 1, 0);
  ldk_rhi_index_buffer_bind(&rhi, 2, 0, LDK_RHI_INDEX_TYPE_UINT32);
  ldk_rhi_draw_indexed(&rhi, &draw);

  ASSERT_TRUE(backend.draw_indexed_count == 0);

  ldk_rhi_pass_end(&rhi);
  ldk_rhi_frame_end(&rhi);
  ldk_rhi_terminate(&rhi);

  return 0;
}

int test_rhi_draw_indexed_requires_bindings(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);
  LDKRHIPassDesc pass = test_rhi_pass_desc();
  LDKRHIDrawIndexedDesc draw = {0};

  ASSERT_TRUE(initialized);

  draw.index_count = 3;

  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_pass_begin(&rhi, &pass);
  ldk_rhi_pipeline_bind(&rhi, 1);
  ldk_rhi_vertex_buffer_bind(&rhi, 1, 0);
  ldk_rhi_index_buffer_bind(&rhi, 2, 0, LDK_RHI_INDEX_TYPE_UINT32);
  ldk_rhi_draw_indexed(&rhi, &draw);

  ASSERT_TRUE(backend.draw_indexed_count == 0);

  ldk_rhi_pass_end(&rhi);
  ldk_rhi_frame_end(&rhi);
  ldk_rhi_terminate(&rhi);

  return 0;
}

int test_rhi_draw_indexed_requires_index_buffer(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);
  LDKRHIPassDesc pass = test_rhi_pass_desc();
  LDKRHIDrawIndexedDesc draw = {0};

  ASSERT_TRUE(initialized);

  draw.index_count = 3;

  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_pass_begin(&rhi, &pass);
  ldk_rhi_pipeline_bind(&rhi, 1);
  ldk_rhi_bindings_bind(&rhi, 1);
  ldk_rhi_vertex_buffer_bind(&rhi, 1, 0);
  ldk_rhi_draw_indexed(&rhi, &draw);

  ASSERT_TRUE(backend.draw_indexed_count == 0);

  ldk_rhi_pass_end(&rhi);
  ldk_rhi_frame_end(&rhi);
  ldk_rhi_terminate(&rhi);

  return 0;
}

int test_rhi_draw_indexed_calls_backend_when_state_is_complete(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);
  LDKRHIPassDesc pass = test_rhi_pass_desc();
  LDKRHIDrawIndexedDesc draw = {0};

  ASSERT_TRUE(initialized);

  draw.index_count = 3;

  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_pass_begin(&rhi, &pass);
  test_rhi_bind_complete_indexed_state(&rhi);
  ldk_rhi_draw_indexed(&rhi, &draw);

  ASSERT_TRUE(backend.draw_indexed_count == 1);

  ldk_rhi_pass_end(&rhi);
  ldk_rhi_frame_end(&rhi);
  ldk_rhi_terminate(&rhi);

  return 0;
}

int test_rhi_pipeline_switch_invalidates_bindings(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);
  LDKRHIPassDesc pass = test_rhi_pass_desc();
  LDKRHIDrawIndexedDesc draw = {0};

  ASSERT_TRUE(initialized);

  draw.index_count = 3;

  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_pass_begin(&rhi, &pass);
  test_rhi_bind_complete_indexed_state(&rhi);
  ldk_rhi_pipeline_bind(&rhi, 2);
  ldk_rhi_draw_indexed(&rhi, &draw);

  ASSERT_TRUE(backend.pipeline_bind_count == 2);
  ASSERT_TRUE(backend.draw_indexed_count == 0);

  ldk_rhi_bindings_bind(&rhi, 1);
  ldk_rhi_draw_indexed(&rhi, &draw);

  ASSERT_TRUE(backend.draw_indexed_count == 1);

  ldk_rhi_pass_end(&rhi);
  ldk_rhi_frame_end(&rhi);
  ldk_rhi_terminate(&rhi);

  return 0;
}

int test_rhi_draw_indexed_instanced_calls_backend_when_state_is_complete(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);
  LDKRHIPassDesc pass = test_rhi_pass_desc();
  LDKRHIDrawIndexedInstancedDesc draw = {0};

  ASSERT_TRUE(initialized);

  draw.index_count = 36;
  draw.instance_count = 17;
  draw.first_index = 4;
  draw.vertex_offset = -2;
  draw.first_instance = 0;

  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_pass_begin(&rhi, &pass);
  test_rhi_bind_complete_indexed_state(&rhi);
  ldk_rhi_draw_indexed_instanced(&rhi, &draw);

  ASSERT_TRUE(backend.draw_indexed_instanced_count == 1);
  ASSERT_TRUE(backend.last_draw_indexed_instanced.index_count == 36);
  ASSERT_TRUE(backend.last_draw_indexed_instanced.instance_count == 17);
  ASSERT_TRUE(backend.last_draw_indexed_instanced.first_index == 4);
  ASSERT_TRUE(backend.last_draw_indexed_instanced.vertex_offset == -2);
  ASSERT_TRUE(backend.last_draw_indexed_instanced.first_instance == 0);

  ldk_rhi_pass_end(&rhi);
  ldk_rhi_frame_end(&rhi);
  ldk_rhi_terminate(&rhi);

  return 0;
}

int test_rhi_draw_indexed_instanced_requires_backend_support(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);
  LDKRHIPassDesc pass = test_rhi_pass_desc();
  LDKRHIDrawIndexedInstancedDesc draw = {0};

  ASSERT_TRUE(initialized);

  rhi.functions.draw_indexed_instanced = NULL;
  draw.index_count = 3;
  draw.instance_count = 2;

  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_pass_begin(&rhi, &pass);
  test_rhi_bind_complete_indexed_state(&rhi);
  ldk_rhi_draw_indexed_instanced(&rhi, &draw);

  ASSERT_TRUE(backend.draw_indexed_instanced_count == 0);

  ldk_rhi_pass_end(&rhi);
  ldk_rhi_frame_end(&rhi);
  ldk_rhi_terminate(&rhi);

  return 0;
}

int test_rhi_viewport_and_scissor_require_active_pass(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);
  LDKRHIPassDesc pass = test_rhi_pass_desc();
  LDKRHIViewport viewport = {0};
  LDKRHIRect scissor = {0};

  ASSERT_TRUE(initialized);

  viewport.width = 640.0f;
  viewport.height = 480.0f;
  viewport.max_depth = 1.0f;
  scissor.width = 640;
  scissor.height = 480;

  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_viewport_set(&rhi, &viewport);
  ldk_rhi_scissor_set(&rhi, &scissor);

  ASSERT_TRUE(backend.set_viewport_count == 0);
  ASSERT_TRUE(backend.set_scissor_count == 0);

  ldk_rhi_pass_begin(&rhi, &pass);
  ldk_rhi_viewport_set(&rhi, &viewport);
  ldk_rhi_scissor_set(&rhi, &scissor);

  ASSERT_TRUE(backend.set_viewport_count == 1);
  ASSERT_TRUE(backend.set_scissor_count == 1);

  ldk_rhi_pass_end(&rhi);
  ldk_rhi_frame_end(&rhi);
  ldk_rhi_terminate(&rhi);

  return 0;
}

int test_rhi_destroy_buffer_is_deferred(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);

  ASSERT_TRUE(initialized);

  ldk_rhi_buffer_destroy(&rhi, 1);

  ASSERT_TRUE(backend.destroy_buffer_count == 0);

  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_frame_end(&rhi);
  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_frame_end(&rhi);
  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_frame_end(&rhi);

  ASSERT_TRUE(backend.destroy_buffer_count == 0);

  ldk_rhi_frame_begin(&rhi);

  ASSERT_TRUE(backend.destroy_buffer_count == 1);

  ldk_rhi_frame_end(&rhi);
  ldk_rhi_terminate(&rhi);

  return 0;
}

int test_rhi_pending_delete_cannot_be_bound(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);
  LDKRHIPassDesc pass = test_rhi_pass_desc();

  ASSERT_TRUE(initialized);

  ldk_rhi_buffer_destroy(&rhi, 1);

  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_pass_begin(&rhi, &pass);
  ldk_rhi_vertex_buffer_bind(&rhi, 1, 0);

  ASSERT_TRUE(backend.vertex_buffer_bind_count == 0);

  ldk_rhi_pass_end(&rhi);
  ldk_rhi_frame_end(&rhi);
  ldk_rhi_terminate(&rhi);

  return 0;
}

int test_rhi_destroy_bound_pipeline_clears_bound_pipeline(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);
  LDKRHIPassDesc pass = test_rhi_pass_desc();
  LDKRHIDrawIndexedDesc draw = {0};

  ASSERT_TRUE(initialized);

  draw.index_count = 3;

  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_pass_begin(&rhi, &pass);
  test_rhi_bind_complete_indexed_state(&rhi);

  ldk_rhi_pipeline_destroy(&rhi, 1);
  ldk_rhi_draw_indexed(&rhi, &draw);

  ASSERT_TRUE(backend.draw_indexed_count == 0);

  ldk_rhi_pass_end(&rhi);
  ldk_rhi_frame_end(&rhi);
  ldk_rhi_terminate(&rhi);

  return 0;
}

int test_rhi_destroy_bound_bindings_clears_bound_bindings(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  bool initialized = test_rhi_init(&rhi, &backend);
  LDKRHIPassDesc pass = test_rhi_pass_desc();
  LDKRHIDrawIndexedDesc draw = {0};

  ASSERT_TRUE(initialized);

  draw.index_count = 3;

  ldk_rhi_frame_begin(&rhi);
  ldk_rhi_pass_begin(&rhi, &pass);
  test_rhi_bind_complete_indexed_state(&rhi);

  ldk_rhi_bindings_destroy(&rhi, 1);
  ldk_rhi_draw_indexed(&rhi, &draw);

  ASSERT_TRUE(backend.draw_indexed_count == 0);

  ldk_rhi_pass_end(&rhi);
  ldk_rhi_frame_end(&rhi);
  ldk_rhi_terminate(&rhi);

  return 0;
}

static int test_renderer_debug_catalog_and_request(void)
{
  u32 count = 0;
  const LDKRendererDebugTarget* targets = ldk_renderer_debug_targets_get(&count);
  ASSERT_TRUE(targets && count > 1u);
  ASSERT_EQ(targets[0].id, 0u);
  for (u32 i = 0; i < count; ++i)
  {
    ASSERT_TRUE(targets[i].name && targets[i].name[0]);
    for (u32 j = 0; j < i; ++j)
      ASSERT_TRUE(targets[i].id != targets[j].id);
  }

  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  static LDKRenderer renderer;
  LDKRendererView views[2] = {0};
  memset(&renderer, 0, sizeof(renderer));
  ASSERT_TRUE(test_rhi_init(&rhi, &backend));
  rhi.functions.texture_create = test_backend_debug_texture_create;
  renderer.rhi = &rhi;
  renderer.is_initialized = true;
  renderer.views = views;
  renderer.view_count = 2;
  renderer.game_view = 1u;
  /* Preseed the pipeline; this test targets catalog/request/texture lifetime,
   * not backend shader compilation. */
  renderer.debug_pass.pipeline = 1u;
  for (u32 i = 0; i < 2; ++i)
  {
    views[i].id = i + 1;
    views[i].submitted = true;
    views[i].width = 640;
    views[i].height = 360;
    views[i].post_process_texture = i + 20u;
  }
  ASSERT_EQ(ldk_renderer_view_debug_texture_request(&renderer, 1, 0, 0, 0),
      ldk_renderer_game_texture_get(&renderer));
  ASSERT_EQ(backend.debug_texture_create_count, 0u);
  ASSERT_EQ(ldk_renderer_view_debug_texture_request(&renderer, 1, 0xffffffffu, 0, 0),
      LDK_RHI_INVALID_RESOURCE);
  ASSERT_EQ(ldk_renderer_view_debug_texture_request(&renderer, 99, targets[1].id, 0, 1),
      LDK_RHI_INVALID_RESOURCE);

  LDKUITextureHandle debug = ldk_renderer_view_debug_texture_request(
      &renderer, 1, targets[1].id, 0, 1);
  ASSERT_TRUE(debug != LDK_RHI_INVALID_RESOURCE && debug != 20u);
  ASSERT_EQ(backend.debug_texture_create_count, 1u);
  ASSERT_EQ(backend.last_debug_texture_desc.width, 640u);
  ASSERT_EQ(backend.last_debug_texture_desc.height, 360u);
  ASSERT_EQ(backend.last_debug_texture_desc.format, LDK_RHI_FORMAT_RGBA8_UNORM);
  ASSERT_EQ(ldk_renderer_view_debug_texture_request(&renderer, 1, targets[1].id, 0, 1), debug);
  ASSERT_EQ(backend.debug_texture_create_count, 1u);
  ASSERT_EQ(ldk_renderer_view_debug_status_get(&renderer, 1, targets[1].id),
      LDK_RENDERER_DEBUG_PENDING);
  LDKUITextureHandle other = ldk_renderer_view_debug_texture_request(
      &renderer, 2, targets[2].id, 0, 10);
  ASSERT_TRUE(other && other != debug);
  ASSERT_EQ(backend.debug_texture_create_count, 2u);
  ASSERT_EQ(ldk_renderer_game_texture_get(&renderer), 20u);
  ASSERT_EQ(ldk_renderer_view_texture_get(&renderer, 2), 21u);
  ASSERT_EQ(ldk_renderer_view_debug_texture_request(&renderer, 1, 0, 0, 0), 20u);
  ASSERT_EQ(views[0].debug_target_id, 0u);
  ASSERT_EQ(views[1].debug_target_id, targets[2].id);
  ldk_rhi_terminate(&rhi);
  return 0;
}

static int test_renderer_shared_mesh_update(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  static LDKRenderer renderer;
  memset(&renderer, 0, sizeof(renderer));
  LDKRendererMeshResource cache[2] = {0};
  ASSERT_TRUE(test_rhi_init(&rhi, &backend));
  renderer.rhi = &rhi;
  renderer.is_initialized = true;
  renderer.meshes = cache;
  renderer.mesh_capacity = 2u;
  LDKMeshVertex vertices[4] = {0};
  u32 indices[] = {0, 1, 2, 0, 2, 3};
  LDKRendererMeshDesc desc = {.vertices = vertices, .vertex_count = 3u,
      .indices = indices, .index_count = 3u};
  LDKAssetMesh asset = {{.index = 1u, .version = 1u}};
  ASSERT_TRUE(ldk_renderer_mesh_asset_update(&renderer, asset, 0u, &desc));
  ASSERT_EQ(backend.create_buffer_count, 0u);
  LDKResourceMesh first = ldk_renderer_mesh_asset_acquire(&renderer, asset, 0u, &desc);
  LDKResourceMesh second = ldk_renderer_mesh_asset_acquire(&renderer, asset, 0u, &desc);
  ASSERT_TRUE(first.id != LDK_RHI_INVALID_RESOURCE && first.id == second.id);
  ASSERT_EQ(cache[0].ref_count, 2u);
  LDKRHIBuffer old_vertex = cache[0].vertex_buffer;
  LDKRHIBuffer old_index = cache[0].index_buffer;
  desc.vertex_count = 4u;
  desc.index_count = 6u;
  backend.fail_create_at = backend.create_buffer_count + 2u;
  ASSERT_FALSE(ldk_renderer_mesh_asset_update(&renderer, asset, 0u, &desc));
  ASSERT_EQ(cache[0].vertex_buffer, old_vertex);
  ASSERT_EQ(cache[0].index_buffer, old_index);
  ASSERT_EQ(cache[0].vertex_count, 3u);
  ASSERT_EQ(cache[0].ref_count, 2u);
  backend.fail_create_at = 0u;
  ASSERT_TRUE(ldk_renderer_mesh_asset_update(&renderer, asset, 0u, &desc));
  ASSERT_EQ(cache[0].vertex_count, 4u);
  ASSERT_EQ(cache[0].index_count, 6u);
  ASSERT_EQ(cache[0].ref_count, 2u);
  ASSERT_TRUE(cache[0].shared_asset_mesh);
  ASSERT_EQ(cache[0].source_asset.h.index, asset.h.index);
  ASSERT_EQ(cache[0].source_asset.h.version, asset.h.version);
  LDKMeshSource source = {0};
  source.renderer = &renderer;
  source.renderer_mesh = first;
  source.source_asset = asset;
  LDKAssetMesh replacement = {{.index = 2u, .version = 1u}};
  ASSERT_TRUE(ldk_mesh_source_set_data(&source, replacement));
  ASSERT_EQ(source.renderer_mesh.id, LDK_RHI_INVALID_RESOURCE);
  ASSERT_TRUE(ldk_renderer_mesh_is_valid(&renderer, second));
  ASSERT_EQ(cache[0].ref_count, 1u);
  ldk_renderer_mesh_destroy(&renderer, second);
  ASSERT_FALSE(ldk_renderer_mesh_is_valid(&renderer, second));
  ldk_rhi_terminate(&rhi);
  return 0;
}

static int test_renderer_wireframe_overlay_submit(void)
{
  static LDKRenderer renderer;
  memset(&renderer, 0, sizeof(renderer));
  LDKRendererMeshResource cache = {.alive = true};
  LDKRendererWireframeSubmit submits[3] = {0};
  renderer.is_initialized = true;
  renderer.meshes = &cache;
  renderer.mesh_count = 1u;
  renderer.submitted_wireframes = submits;
  renderer.submitted_wireframe_capacity = 3u;
  LDKResourceMesh mesh = {1u};
  LDKRendererViewId view = 1u;
  Mat4 world = {{1, 0, 0, 0, 0, 1, 0, 0,
      0, 0, 1, 0, 0, 0, 0, 1}};

  ASSERT_TRUE(ldk_renderer_submit_wireframe_mesh_to_view(
      &renderer, view, mesh, world, 0xffffffffu, 1.0f,
      LDK_RENDERER_MESH_SUBMIT_FLAG_NONE));
  ASSERT_TRUE(ldk_renderer_submit_wireframe_mesh_to_view(
      &renderer, view, mesh, world, 0xffffffffu, 1.0f,
      LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY));
  ASSERT_TRUE(ldk_renderer_submit_wireframe_mesh_to_view(
      &renderer, view, mesh, world, 0xffffffffu, 1.0f,
      LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY |
          LDK_RENDERER_MESH_SUBMIT_FLAG_BILLBOARD));
  ASSERT_FALSE(ldk_renderer_submit_wireframe_mesh_to_view(
      &renderer, view, mesh, world, 0xffffffffu, 1.0f,
      LDK_RENDERER_MESH_SUBMIT_FLAG_SCREEN_SPACE));
  ASSERT_EQ(renderer.submitted_wireframe_count, 3u);
  ASSERT_EQ(submits[0].flags, LDK_RENDERER_MESH_SUBMIT_FLAG_NONE);
  ASSERT_EQ(submits[1].flags, LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY);
  ASSERT_EQ(submits[2].flags, LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY |
      LDK_RENDERER_MESH_SUBMIT_FLAG_BILLBOARD);
  return 0;
}

static int test_renderer_shared_image_refresh(void)
{
  TestRHIBackend backend = {0};
  LDKRHIContext rhi = {0};
  static LDKRenderer renderer;
  memset(&renderer, 0, sizeof(renderer));
  LDKAssetManager assets = {0};
  LDKAssetSource source = {0};
  ASSERT_TRUE(ldk_asset_manager_initialize(&assets, &source, 16u, 1u));
  ASSERT_TRUE(test_rhi_init(&rhi, &backend));
  u8 pixels[] = {1, 2, 3, 4};
  LDKAssetImage image = ldk_asset_manager_image_create(&assets, 1u, 1u, pixels);
  ASSERT_TRUE(image.h.index != X_HPOOL_NULL_INDEX);
  LDKRendererTextureResource cache[4] = {0};
  renderer.rhi = &rhi;
  renderer.is_initialized = true;
  renderer.textures = cache;
  renderer.texture_count = renderer.texture_capacity = 4u;
  for (u32 i = 0; i < 4u; ++i)
  {
    cache[i] = (LDKRendererTextureResource){.texture = i + 1u,
        .width = 1u, .height = 1u, .channel_count = 4u, .alive = true,
        .format = LDK_RHI_FORMAT_RGBA8_UNORM, .asset_manager = &assets,
        .image_asset = image, .image_references = 2u};
  }
  cache[1].format = LDK_RHI_FORMAT_RGBA8_SRGB;
  cache[2].image_asset.h.version += 1u;
  cache[3].image_references = 0u;
  ASSERT_TRUE(ldk_renderer_image_refresh(&renderer, &assets, image));
  ASSERT_EQ(backend.texture_update_count, 2u);
  ASSERT_EQ(backend.updated_textures[0], 1u);
  ASSERT_EQ(backend.updated_textures[1], 2u);
  ASSERT_EQ(backend.updated_sizes[1], 4u);
  ASSERT_TRUE(!memcmp(backend.updated_pixels[1], pixels, sizeof(pixels)));
  ASSERT_EQ(cache[0].image_references, 2u);
  ASSERT_EQ(cache[1].image_references, 2u);
  backend.fail_texture = 2u;
  ASSERT_FALSE(ldk_renderer_image_refresh(&renderer, &assets, image));
  ASSERT_EQ(backend.texture_update_count, 4u);
  backend.fail_texture = LDK_RHI_INVALID_RESOURCE;
  ASSERT_TRUE(ldk_renderer_image_refresh(&renderer, &assets, image));
  ASSERT_EQ(backend.texture_update_count, 6u);
  /* RGBA16 updates preserve all eight bytes, rather than truncating to RGBA8. */
  u16 pixels16[] = {1234, 2345, 3456, 4567};
  LDKAssetImage image16 = ldk_asset_manager_image_create_format(&assets,
      1u, 1u, LDK_IMAGE_FORMAT_RGBA16_UNORM, pixels16);
  ASSERT_TRUE(image16.h.index != X_HPOOL_NULL_INDEX);
  cache[0].image_asset = image16;
  cache[0].format = LDK_RHI_FORMAT_RGBA16_UNORM;
  ASSERT_TRUE(ldk_renderer_image_refresh(&renderer, &assets, image16));
  ASSERT_EQ(backend.texture_update_count, 7u);
  ASSERT_EQ(backend.updated_sizes[6], 8u);
  ASSERT_TRUE(!memcmp(backend.updated_pixels[6], pixels16, sizeof(pixels16)));
  ASSERT_EQ(cache[0].texture, 1u);
  ASSERT_EQ(cache[0].image_references, 2u);
  ldk_asset_manager_terminate(&assets);
  ldk_rhi_terminate(&rhi);
  return 0;
}

static bool test_screenshot_read_rgba8(void* user_data, LDKRHITexture texture,
    uint32_t width, uint32_t height, void* data, uint64_t size)
{
  u32 *calls = (u32*)user_data;
  ++*calls;
  const u8 pixels[] = {1, 2, 3, 4, 5, 6, 7, 8,
      9, 10, 11, 12, 13, 14, 15, 16};
  if (texture != 12 || width != 2 || height != 2 || size != sizeof(pixels))
    return false;
  memcpy(data, pixels, sizeof(pixels));
  return true;
}

static int test_renderer_game_screenshot(void)
{
  u32 calls = 0;
  LDKRHIContext rhi = {0};
  rhi.backend_type = LDK_RHI_BACKEND_OPENGL33;
  rhi.backend_user_data = &calls;
  rhi.functions.texture_read_rgba8 = test_screenshot_read_rgba8;
  LDKRendererView view = {0};
  view.id = 1;
  view.width = 2;
  view.height = 2;
  view.target.color_texture = 11;
  view.post_process_texture = 12;
  static LDKRenderer renderer;
  memset(&renderer, 0, sizeof(renderer));
  renderer.rhi = &rhi;
  renderer.views = &view;
  renderer.view_count = 1;
  renderer.game_view = view.id;

  /* A stale/unrendered view must not yield a screenshot. */
  ASSERT_TRUE(ldk_renderer_game_image_capture(&renderer) == NULL);
  ASSERT_EQ(calls, 0u);
  renderer.last_frame_stats.game.rendered_view_count = 1;

  /* finish_views clears the submitted Game View before RENDER_AFTER. */
  renderer.last_rendered_game_view = renderer.game_view;
  renderer.game_view = LDK_RENDERER_VIEW_INVALID;
  view.submitted = false;

  u8 small_buffer[8];
  ASSERT_FALSE(ldk_rhi_texture_read_rgba8(
      &rhi, 12, 2, 2, small_buffer, sizeof(small_buffer)));
  rhi.pass_active = true;
  ASSERT_TRUE(ldk_renderer_game_image_capture(&renderer) == NULL);
  ASSERT_EQ(calls, 0u);
  rhi.pass_active = false;

  /* Prefer the final post-process texture, flip GL's rows, make alpha opaque. */
  LDKImage *image = ldk_renderer_game_image_capture(&renderer);
  ASSERT_TRUE(image != NULL);
  const u8 expected[] = {9, 10, 11, 255, 13, 14, 15, 255,
      1, 2, 3, 255, 5, 6, 7, 255};
  ASSERT_EQ(calls, 1u);
  ASSERT_EQ(ldk_image_get_width(image), 2u);
  ASSERT_EQ(ldk_image_get_height(image), 2u);
  ASSERT_TRUE(memcmp(ldk_image_get_pixels(image), expected, sizeof(expected)) == 0);
  ldk_image_destroy(image);

  /* The capture must not read a stale view if the last frame did not
   * render a Game View, or a view already submitted for the next frame. */
  renderer.last_rendered_game_view = LDK_RENDERER_VIEW_INVALID;
  ASSERT_TRUE(ldk_renderer_game_image_capture(&renderer) == NULL);
  ASSERT_EQ(calls, 1u);
  renderer.last_rendered_game_view = view.id;
  view.submitted = true;
  ASSERT_TRUE(ldk_renderer_game_image_capture(&renderer) == NULL);
  ASSERT_EQ(calls, 1u);
  view.submitted = false;

  view.post_process_texture = 0;
  ASSERT_TRUE(ldk_renderer_game_image_capture(&renderer) == NULL);
  return 0;
}

int main(void)
{
  STDXTestCase tests[] =
  {
    X_TEST(test_renderer_game_screenshot),
    X_TEST(test_renderer_debug_catalog_and_request),
    X_TEST(test_renderer_shared_mesh_update),
    X_TEST(test_renderer_wireframe_overlay_submit),
    X_TEST(test_renderer_shared_image_refresh),
    X_TEST(test_rhi_sampler_mip_filter_none_is_valid),
    X_TEST(test_rhi_pipeline_defaults_are_sane),
    X_TEST(test_rhi_pass_begin_requires_active_frame),
    X_TEST(test_rhi_draw_indexed_requires_active_pass),
    X_TEST(test_rhi_draw_indexed_requires_pipeline),
    X_TEST(test_rhi_draw_indexed_requires_bindings),
    X_TEST(test_rhi_draw_indexed_requires_index_buffer),
    X_TEST(test_rhi_draw_indexed_calls_backend_when_state_is_complete),
    X_TEST(test_rhi_draw_indexed_instanced_calls_backend_when_state_is_complete),
    X_TEST(test_rhi_draw_indexed_instanced_requires_backend_support),
    X_TEST(test_rhi_pipeline_switch_invalidates_bindings),
    X_TEST(test_rhi_viewport_and_scissor_require_active_pass),
    X_TEST(test_rhi_destroy_buffer_is_deferred),
    X_TEST(test_rhi_pending_delete_cannot_be_bound),
    X_TEST(test_rhi_destroy_bound_pipeline_clears_bound_pipeline),
    X_TEST(test_rhi_destroy_bound_bindings_clears_bound_bindings),
  };

  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
