/*
* Renderer queue, sorting, and batching notes
* ---
*
* Mesh submission and mesh rendering are intentionally separate concerns.
* Callers submit independent meshes through LDKRendererMeshSubmit. The renderer
* does not require gameplay/editor code to know whether a submitted object will
* eventually be rendered individually or as part of an instanced batch.
*
* The main opaque color-pass flow is:
*
* ```
*  mesh submissions
*      -> build a render queue for a view
*      -> assign compact queue-local IDs
*      -> radix-sort packed render items
*      -> scan consecutive compatible items
*      -> draw a singleton normally or a compatible run instanced
*  ```
*
* IMPORTANT INVARIANTS
* ---
*
* 1. submitted_meshes[] remains in submission order.
*
* The global submission array is not sorted in place. This is important
* because other passes may have different ordering/filtering requirements.
*
* In particular:
*
* ```
*  - the shadow pass builds its own filtered queue from submitted_meshes[];
*  - overlays preserve submission order;
*  - each view builds its own opaque render queue;
*  - translucent meshes build a separate back-to-front queue per view.
*  ```
*
* Future code should not assume that changing the opaque queue also changes
* the ordering seen by other passes.
*
*
* 2. Opaque render queues are view-local.
*
* A queue contains all opaque submissions visible to one view. This includes
* both submissions explicitly targeting that view and submissions targeting
* LDK_RENDERER_VIEW_ALL.
*
* Consequently, a VIEW_ALL submission and a view-specific submission may be
* sorted next to each other and may form the same batch when all other batch
* requirements match.
*
* View identity is therefore routing information, not part of the opaque
* render-state sort key.
*
*
* 3. The packed queue item is a u64, but only the low 40 bits are sorted.
*
* Current layout:
*
* ```
*     63                40 39       32 31              16 15               0
*    +--------------------+-----------+------------------+------------------+
*    |  submit index (24) | pipeline  | material id (16) |   mesh id (16)   |
*    +--------------------+-----------+------------------+------------------+
*           payload              40-bit sortable render-state key
*  ```
*
* The radix sorter performs five 8-bit passes over bits 0..39. The upper
* 24-bit submit index is payload: it travels with the sorted item but does
* not participate in ordering.
*
* Keeping the entire sort item in one u64 is deliberate. Radix sorting is
* bandwidth-sensitive, so moving one 8-byte value per item is preferable to
* sorting larger structures or moving complete mesh submissions containing
* transforms and other state.
*
*
* 4. Compact material and mesh IDs are queue-local IDs.
*
* The 16-bit material and mesh fields in the packed key are NOT renderer
* resource handles and are NOT lifetime-wide resource IDs.
*
* They are compact IDs assigned while building a render queue.
*
* Therefore, the 16-bit limit means:
*
* ```
*     <= 65536 distinct materials participating in one queue
*     <= 65536 distinct meshes participating in one queue
*  ```
*
* It does NOT mean that the renderer, project, or application may only ever
* own 65536 material or mesh resources.
*
* Do not truncate LDKResourceMaterial or LDKResourceMesh handles into these
* fields. Any future change to resource-handle representation must remain
* independent from the compact render-queue IDs.
*
*
* 5. LDKRendererRenderKey is not the packed queue item.
*
* LDKRendererRenderKey currently belongs to the material resource and
* classifies the pipeline/material rendering path. It is used as the
* pipeline portion of the packed sort state.
*
* Do not reinterpret LDKRendererRenderKey as the complete packed queue key
* unless the surrounding design is intentionally changed.
*
* The distinction is:
*
* ```
*     material->render_key = pipeline/render-path classification
*     packed queue item = pipeline + compact material + compact mesh + submit payload
*  ```
*
* 6. Sort order groups expensive render state first.
*
* The current ordering hierarchy is effectively:
*
* ```
*     pipeline -> material -> mesh
*  ```
*
* This groups draws that can reuse the same pipeline, material parameters,
* texture bindings, vertex buffer, and index buffer.
*
* For lit materials, equality of the material resource also implies equality
* of all renderer material state owned by that resource, including albedo,
* normal/specular maps, surface parameters, etc. These values therefore do
* not need to be duplicated in the sort key.
*
*
* 7. Geometry range is deliberately NOT part of the packed sort key.
*
* first_index and index_count remain on LDKRendererMeshSubmit and are checked
* while refining a sorted sequence into actual draw batches.
*
* Ordinary submissions may share a batch only when they have the same:
*
* ```
* - mesh
* - material
* - first_index
* - index_count
* - relevant pass state
* ```
*
* World transform is intentionally excluded because it is the per-instance
* data.
*
* The consequence of keeping first_index/index_count out of the radix key is
* that ranges of the same mesh may occasionally fragment:
*
* ```
*     range A, range B, range A
*  ```
*
* may produce:
*
* ```
*     A | B | A
*  ```
*
* rather than:
*
* ```
*     A A | B
*  ```
*
* This is currently an intentional trade-off in favor of a compact key.
* If geometry-range fragmentation becomes measurable, prefer introducing a
* compact geometry/submesh ID rather than placing raw first_index and
* index_count values directly into the packed key.
*
*
* 8. CAST_SHADOWS is not part of opaque color-pass batch identity.
*
* Whether an object casts shadows does not affect how it is drawn in the
* color pass, so it must not split otherwise compatible color batches.
*
* The shadow pass evaluates CAST_SHADOWS independently while building its own
* filtered queue. Only explicit instance submissions use shadow instancing.
*
* Pass-specific state should only participate in a queue key when it changes
* the rendering state of that pass.
*
*
* 9. Overlays are not radix-sorted or instanced by this path.
*
* Overlay ordering is observable and therefore preserves submission order.
* Do not add overlays to the opaque state sorter merely because they happen
* to use the same mesh/material resources.
*
* Transparent rendering, if introduced later, will similarly require an
* explicit ordering policy rather than automatically reusing the opaque
* state sort.
*
*
* 10. Instancing is an optimization, never a correctness requirement.
*
* Only explicit instance submissions use instanced pipelines when possible.
* Ordinary runs reuse render state but issue one draw per object.
* Per-instance data consists of a world matrix and optional RGBA tint.
*
* Mesh vertex data remains in vertex-buffer stream 0:
*
* - location 0 : position
* - location 1 : normal
* - location 2 : uv
* - location 3 : color
* - location 8 : tangent
*
* Instanced world matrices use stream 1:
*
* - location 4 : world column 0
* - location 5 : world column 1
* - location 6 : world column 2
* - location 7 : world column 3
*
* Instance colors use stream 2:
*
* - location 9 : RGBA tint
*
* Locations 4..7, location 8, and location 9 must remain non-overlapping when
* changing LDKMeshVertex or the built-in mesh shaders.
*
* Normal mapping does not require additional per-instance data: normals and
* tangents are transformed using the instance world matrix in the existing
* instanced vertex shader.
*
*
* 11. Failure must degrade to ordinary rendering.
*
* Queue scratch allocation, compact-ID exhaustion, instance-buffer growth,
* instance-buffer upload, or instanced-pipeline availability must not make
* otherwise valid geometry disappear.
*
* Where practical, batching/instancing failures should fall back to the
* ordinary non-instanced draw path.
*
* Optimization failures are not rendering failures.
*
*
* 12. Radix-sort assumptions must remain explicit.
*
* The current sorter uses:
*
* - 256 buckets
* - 8 bits per pass
* - 5 passes
*
* because exactly 40 low bits participate in ordering.
*
* If the packed layout changes, update the number of passes and masks
* together. Do not silently sort payload bits such as submit_index.
*
* The scatter phase must remain stable so that successive least-significant
* digit passes produce the intended lexicographic ordering.
*
*
* FUTURE CHANGES
* ---
*
* When extending the renderer, prefer adding information according to its
* actual semantic level:
*
* resource handle       -> persistent resource identity
* render_key            -> pipeline/render-path classification
* compact queue ID      -> temporary queue-local resource identity
* packed sort item      -> sortable render state + submission reference
* batch compatibility   -> exact requirements for one draw/instanced draw
*
* Avoid making persistent resource handles smaller merely to fit the packed
* render key. If more sorting dimensions are required, first consider whether
* they can be represented by compact queue-local IDs.
*
* Likewise, do not add state to the sort key unless ordering by that state
* materially improves state reuse or is required for correctness. A field may
* be relevant to final batch compatibility without needing to participate in
* the radix key.
*
*/


#include <ldk_common.h>
#include <ldk.h>
#include <ldk_os.h>
#include <ldk_text.h>
#include <float.h>
#include <math.h>
#include <component/ldk_post_processing.h>
#include <module/ldk_renderer.h>
#include <ldk_profiler.h>
#include <module/ldk_asset_manager.h>

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "ldk_renderer_private.h"
#include "../ldk_gl33_timing.h"
#include "../ldk_gl33_output.h"
#include "ldk_renderer_scene_view.h"

static void s_renderer_ui_pass_terminate(LDKRendererUIPass* renderer);
static void s_renderer_text_pass_terminate(LDKRendererTextPass *pass);
static void s_renderer_text_pass_draw(LDKRenderer *renderer,
    LDKRendererTextPass *pass, LDKRendererView const *view);
static void s_renderer_mesh_pass_terminate(LDKRendererMeshPass* pass);
static void s_renderer_grid_pass_terminate(LDKRendererGridPass* pass);
static void s_renderer_skybox_pass_terminate(LDKRendererSkyboxPass *pass);
static void s_renderer_post_process_pass_terminate(
    LDKRendererPostProcessPass* pass);
static void s_renderer_blur_pass_terminate(LDKRendererBlurPass* pass);
static void s_renderer_ssao_destroy(LDKRenderer* renderer, LDKRendererView* view);
static void s_renderer_post_process_view_destroy(
    LDKRenderer* renderer, LDKRendererView* view);
static bool s_renderer_overlay_display_draw(
    LDKRenderer* renderer, LDKRendererView* view);
static void s_renderer_post_process_composite_bindings_destroy(
    LDKRenderer* renderer, LDKRendererView* view);
static void s_renderer_post_process_bindings_destroy(
    LDKRenderer* renderer, LDKRendererView* view);
static void s_renderer_post_process_blur_bindings_destroy(
    LDKRenderer* renderer, LDKRendererView* view);

typedef struct LDKRendererUIParams
{
  float viewport_size[2];
} LDKRendererUIParams;

typedef struct LDKRendererTextCameraParams
{
  Mat4 view;
  Mat4 projection;
} LDKRendererTextCameraParams;

typedef struct LDKRendererTextObjectParams
{
  Mat4 world;
  float options[4];
} LDKRendererTextObjectParams;

LDK_STATIC_ASSERT(sizeof(LDKRendererTextCameraParams) == 128,
    text_camera_std140_size);
LDK_STATIC_ASSERT(sizeof(LDKRendererTextObjectParams) == 80,
    text_object_std140_size);
LDK_STATIC_ASSERT(offsetof(LDKRendererTextObjectParams, options) == 64,
    text_object_options_std140_offset);

LDKRHIShaderModule ldk_rhi_create_builtin_shader_module(
    LDKRHIContext* rhi, u32 shader, u32 stage);

static LDKRendererFrameDomainStats* s_renderer_frame_stats_for_view(
    LDKRenderer* renderer, const LDKRendererView* view)
{
  if (renderer == NULL || view == NULL)
  {
    return NULL;
  }

  return view->id == renderer->game_view
      ? &renderer->current_frame_stats.game
      : &renderer->current_frame_stats.non_game;
}

static void s_renderer_frame_stats_finalize(LDKRendererFrameStats* stats)
{
  if (stats == NULL)
  {
    return;
  }

  const LDKRendererFrameDomainStats* game = &stats->game;
  const LDKRendererFrameDomainStats* non_game = &stats->non_game;

  stats->rendered_view_count =
      game->rendered_view_count + non_game->rendered_view_count;
  stats->opaque_mesh_render_count =
      game->opaque_mesh_render_count + non_game->opaque_mesh_render_count;
  stats->overlay_mesh_render_count =
      game->overlay_mesh_render_count + non_game->overlay_mesh_render_count;
  stats->batch_count = game->batch_count + non_game->batch_count;
  stats->instanced_batch_count =
      game->instanced_batch_count + non_game->instanced_batch_count;
  stats->instanced_instance_count =
      game->instanced_instance_count + non_game->instanced_instance_count;
  stats->max_batch_size = game->max_batch_size > non_game->max_batch_size
      ? game->max_batch_size : non_game->max_batch_size;
  stats->draw_call_count = game->draw_call_count + non_game->draw_call_count;
  stats->opaque_mesh_draw_call_count = game->opaque_mesh_draw_call_count +
      non_game->opaque_mesh_draw_call_count;
  stats->overlay_mesh_draw_call_count = game->overlay_mesh_draw_call_count +
      non_game->overlay_mesh_draw_call_count;
  stats->shadow_draw_call_count =
      game->shadow_draw_call_count + non_game->shadow_draw_call_count;
  stats->line_draw_call_count =
      game->line_draw_call_count + non_game->line_draw_call_count;
  stats->grid_draw_call_count =
      game->grid_draw_call_count + non_game->grid_draw_call_count;
  stats->skybox_draw_call_count =
      game->skybox_draw_call_count + non_game->skybox_draw_call_count;
  stats->ui_draw_call_count =
      game->ui_draw_call_count + non_game->ui_draw_call_count;
  stats->present_draw_call_count =
      game->present_draw_call_count + non_game->present_draw_call_count;
}

#include "ldk_renderer_pass_debug.inl"

static void s_renderer_target_destroy(
    LDKRenderer* renderer, LDKRendererTarget* target)
{
  if (renderer == NULL || renderer->rhi == NULL || target == NULL)
  {
    return;
  }

  if (target->color_texture != LDK_RHI_INVALID_RESOURCE)
  {
    ldki_renderer_ui_pass_remove_texture_bindings(
        &renderer->ui_pass, target->color_texture);
    s_renderer_debug_source_release(renderer, target->color_texture);
    ldk_rhi_texture_destroy(renderer->rhi, target->color_texture);
  }

  if (target->depth_texture != LDK_RHI_INVALID_RESOURCE)
  {
    s_renderer_debug_source_release(renderer, target->depth_texture);
    ldk_rhi_texture_destroy(renderer->rhi, target->depth_texture);
  }

  memset(target, 0, sizeof(*target));
}

static bool s_renderer_target_create(LDKRenderer* renderer,
    LDKRendererTarget* target, i32 width, i32 height,
    LDKRHIFormat color_format)
{
  if (renderer == NULL || renderer->rhi == NULL || target == NULL)
  {
    return false;
  }

  if (width <= 0 || height <= 0)
  {
    return false;
  }

  target->color_format = color_format;
  target->depth_format = LDK_RHI_FORMAT_D32_FLOAT;

  LDKRHITextureDesc color_desc = {0};
  ldk_rhi_texture_desc_defaults(&color_desc);
  color_desc.type = LDK_RHI_TEXTURE_TYPE_2D;
  color_desc.format = target->color_format;
  color_desc.width = (u32)width;
  color_desc.height = (u32)height;
  color_desc.depth = 1;
  color_desc.mip_count = 1;
  color_desc.layer_count = 1;
  color_desc.usage =
      LDK_RHI_TEXTURE_USAGE_RENDER_TARGET | LDK_RHI_TEXTURE_USAGE_SAMPLED;

  target->color_texture =
      ldk_rhi_texture_create(renderer->rhi, &color_desc);
  if (target->color_texture == LDK_RHI_INVALID_RESOURCE)
  {
    return false;
  }

  LDKRHITextureDesc depth_desc = {0};
  ldk_rhi_texture_desc_defaults(&depth_desc);
  depth_desc.type = LDK_RHI_TEXTURE_TYPE_2D;
  depth_desc.format = target->depth_format;
  depth_desc.width = (u32)width;
  depth_desc.height = (u32)height;
  depth_desc.depth = 1;
  depth_desc.mip_count = 1;
  depth_desc.layer_count = 1;
  depth_desc.usage = LDK_RHI_TEXTURE_USAGE_DEPTH_STENCIL |
      LDK_RHI_TEXTURE_USAGE_SAMPLED;

  target->depth_texture =
      ldk_rhi_texture_create(renderer->rhi, &depth_desc);
  if (target->depth_texture == LDK_RHI_INVALID_RESOURCE)
  {
    ldk_rhi_texture_destroy(renderer->rhi, target->color_texture);
    memset(target, 0, sizeof(*target));
    return false;
  }

  target->width = width;
  target->height = height;
  return true;
}

static bool s_renderer_target_ensure(LDKRenderer* renderer,
    LDKRendererTarget* target, i32 width, i32 height,
    LDKRHIFormat color_format)
{
  if (target != NULL &&
      target->color_texture != LDK_RHI_INVALID_RESOURCE &&
      target->depth_texture != LDK_RHI_INVALID_RESOURCE &&
      target->width == width && target->height == height &&
      target->color_format == color_format)
  {
    return true;
  }

  s_renderer_target_destroy(renderer, target);
  return s_renderer_target_create(
      renderer, target, width, height, color_format);
}

static bool s_renderer_view_extent_apply(
    LDKRenderer* renderer, LDKRendererView* view, u32 width, u32 height)
{
  if (renderer == NULL || view == NULL || width == 0 || height == 0)
  {
    return false;
  }

  if (view->width == width && view->height == height)
  {
    return true;
  }

  view->width = width;
  view->height = height;
  s_renderer_post_process_view_destroy(renderer, view);
  s_renderer_target_destroy(renderer, &view->overlay_target);

  if (view->target.color_texture == LDK_RHI_INVALID_RESOURCE ||
      view->target.depth_texture == LDK_RHI_INVALID_RESOURCE)
  {
    return true;
  }

  LDKRHIFormat color_format = view->target.color_format;
  if (color_format == LDK_RHI_FORMAT_INVALID)
  {
    color_format = LDK_RHI_FORMAT_RGBA8_UNORM;
  }

  return s_renderer_target_ensure(renderer, &view->target,
      (i32)width, (i32)height, color_format);
}

static LDKRendererView* s_renderer_view_find(
    LDKRenderer* renderer, LDKRendererViewId view_id)
{
  if (renderer == NULL || view_id == LDK_RENDERER_VIEW_INVALID ||
      view_id == LDK_RENDERER_VIEW_ALL)
  {
    return NULL;
  }

  for (u32 i = 0; i < renderer->view_count; i++)
  {
    LDKRendererView* view = &renderer->views[i];
    if (view->id == view_id)
    {
      return view;
    }
  }

  return NULL;
}

static LDKRendererView const* s_renderer_view_find_const(
    LDKRenderer const* renderer, LDKRendererViewId view_id)
{
  if (renderer == NULL || view_id == LDK_RENDERER_VIEW_INVALID ||
      view_id == LDK_RENDERER_VIEW_ALL)
  {
    return NULL;
  }

  for (u32 i = 0; i < renderer->view_count; i++)
  {
    LDKRendererView const* view = &renderer->views[i];
    if (view->id == view_id)
    {
      return view;
    }
  }

  return NULL;
}

static bool s_renderer_grow_view_cache(LDKRenderer* renderer)
{
  u32 old_capacity = renderer->view_capacity;
  u32 new_capacity = old_capacity == 0 ? 4 : old_capacity * 2;
  size_t new_size = (size_t)new_capacity * sizeof(LDKRendererView);
  LDKRendererView* new_views = renderer->views == NULL
      ? (LDKRendererView*)LDK_RENDERER_ALLOC(new_size)
      : (LDKRendererView*)LDK_RENDERER_REALLOC(renderer->views, new_size);

  if (new_views == NULL)
  {
    return false;
  }

  memset(new_views + old_capacity, 0,
      (size_t)(new_capacity - old_capacity) * sizeof(LDKRendererView));
  renderer->views = new_views;
  renderer->view_capacity = new_capacity;
  return true;
}

static void s_renderer_destroy_views(LDKRenderer* renderer)
{
  if (renderer == NULL)
  {
    return;
  }

  for (u32 i = 0; i < renderer->view_count; i++)
  {
    s_renderer_post_process_view_destroy(renderer, &renderer->views[i]);
    s_renderer_target_destroy(renderer, &renderer->views[i].target);
    s_renderer_target_destroy(renderer, &renderer->views[i].overlay_target);
  }

  LDK_RENDERER_FREE(renderer->views);
  renderer->views = NULL;
  renderer->view_count = 0;
  renderer->view_capacity = 0;
  renderer->last_rendered_game_view = LDK_RENDERER_VIEW_INVALID;
  renderer->game_view = LDK_RENDERER_VIEW_INVALID;
  renderer->shared_game_culling_view = LDK_RENDERER_VIEW_INVALID;
}

static void s_renderer_finish_views(LDKRenderer* renderer, bool rendered_game)
{
  // Capture is requested after this cleanup has reset game_view. Remember
  // only the view that actually rendered in this frame, before clearing it.
  renderer->last_rendered_game_view = rendered_game
      ? renderer->game_view : LDK_RENDERER_VIEW_INVALID;
  u32 index = 0;

  while (index < renderer->view_count)
  {
    LDKRendererView* view = &renderer->views[index];

    if (view->submitted)
    {
      if (!view->debug_target_id && view->debug_display_texture)
        s_renderer_debug_view_destroy(renderer, view);
      view->debug_target_id = S_DEBUG_FINAL;
      view->debug_captured = false;
      view->submitted = false;
      view->grid_submitted = false;
      view->skybox = ldk_renderer_skybox_null();
      view->separate_overlay = false;
      index += 1;
      continue;
    }

    s_renderer_post_process_view_destroy(renderer, view);
    s_renderer_target_destroy(renderer, &view->target);
    s_renderer_target_destroy(renderer, &view->overlay_target);
    renderer->view_count -= 1;

    if (index != renderer->view_count)
    {
      *view = renderer->views[renderer->view_count];
    }

    memset(&renderer->views[renderer->view_count], 0,
        sizeof(LDKRendererView));
  }

  renderer->game_view = LDK_RENDERER_VIEW_INVALID;
  renderer->shared_game_culling_view = LDK_RENDERER_VIEW_INVALID;
}

/* Low 40 bits are the sortable state key: mesh 16, material 16, pipeline 8.
 * High 24 bits carry the original submitted_meshes index and are not sorted. */
#define LDK_RENDERER_MESH_SORT_MESH_SHIFT 0u
#define LDK_RENDERER_MESH_SORT_MATERIAL_SHIFT 16u
#define LDK_RENDERER_MESH_SORT_PIPELINE_SHIFT 32u
#define LDK_RENDERER_MESH_SORT_SUBMIT_SHIFT 40u
#define LDK_RENDERER_MESH_SORT_RADIX_PASSES 5u
#define LDK_RENDERER_MESH_SORT_COMPACT_ID_MAX UINT16_MAX
#define LDK_RENDERER_MESH_SORT_SUBMIT_INDEX_MAX 0x00ffffffu

LDK_STATIC_ASSERT(LDK_RENDERER_MATERIAL_SELECTION_VEGETATION <= UINT8_MAX,
    mesh_sort_pipeline_id_bits);

static bool s_renderer_mesh_sort_storage_ensure(
    LDKRenderer* renderer, u32 item_count)
{
  if (item_count <= renderer->mesh_sort_capacity)
  {
    return true;
  }

  u32 capacity =
      renderer->mesh_sort_capacity == 0 ? 256u : renderer->mesh_sort_capacity;
  while (capacity < item_count)
  {
    if (capacity > UINT32_MAX / 2u)
    {
      capacity = item_count;
      break;
    }
    capacity *= 2u;
  }

  size_t size = (size_t)capacity * sizeof(u64);
  if (capacity < item_count || size / sizeof(u64) != capacity)
  {
    return false;
  }

  u64* items = (u64*)LDK_RENDERER_ALLOC(size);
  u64* scratch = (u64*)LDK_RENDERER_ALLOC(size);
  if (items == NULL || scratch == NULL)
  {
    LDK_RENDERER_FREE(items);
    LDK_RENDERER_FREE(scratch);
    return false;
  }

  LDK_RENDERER_FREE(renderer->mesh_sort_items);
  LDK_RENDERER_FREE(renderer->mesh_sort_scratch);
  renderer->mesh_sort_items = items;
  renderer->mesh_sort_scratch = scratch;
  renderer->mesh_sort_capacity = capacity;
  return true;
}

static bool s_renderer_mesh_sort_id_map_ensure(
    u32** map, u32* map_capacity, u32 item_count)
{
  if (item_count <= *map_capacity)
  {
    return true;
  }

  u32 capacity = *map_capacity == 0 ? 256u : *map_capacity;
  while (capacity < item_count)
  {
    if (capacity > UINT32_MAX / 2u)
    {
      capacity = item_count;
      break;
    }
    capacity *= 2u;
  }

  size_t size = (size_t)capacity * sizeof(u32);
  if (capacity < item_count || size / sizeof(u32) != capacity)
  {
    return false;
  }

  u32* new_map = *map == NULL
      ? (u32*)LDK_RENDERER_ALLOC(size)
      : (u32*)LDK_RENDERER_REALLOC(*map, size);
  if (new_map == NULL)
  {
    return false;
  }

  *map = new_map;
  *map_capacity = capacity;
  return true;
}

static bool s_renderer_mesh_sort_resources_ensure(LDKRenderer* renderer)
{
  return s_renderer_mesh_sort_storage_ensure(
             renderer, renderer->submitted_mesh_count) &&
         s_renderer_mesh_sort_id_map_ensure(&renderer->mesh_sort_mesh_ids,
             &renderer->mesh_sort_mesh_id_capacity, renderer->mesh_count) &&
         s_renderer_mesh_sort_id_map_ensure(&renderer->mesh_sort_material_ids,
             &renderer->mesh_sort_material_id_capacity,
             renderer->material_count);
}

static u64 s_renderer_mesh_sort_item_make(u32 submit_index, u32 pipeline_id,
    u32 material_id, u32 mesh_id)
{
  return ((u64)submit_index << LDK_RENDERER_MESH_SORT_SUBMIT_SHIFT) |
         ((u64)pipeline_id << LDK_RENDERER_MESH_SORT_PIPELINE_SHIFT) |
         ((u64)material_id << LDK_RENDERER_MESH_SORT_MATERIAL_SHIFT) |
         ((u64)mesh_id << LDK_RENDERER_MESH_SORT_MESH_SHIFT);
}

static u32 s_renderer_mesh_sort_item_submit_index(u64 item)
{
  return (u32)(item >> LDK_RENDERER_MESH_SORT_SUBMIT_SHIFT);
}

static bool s_renderer_material_is_blended(
    const LDKRendererMaterialResource *material)
{
  return material &&
      (material->selection == LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_BLEND ||
          material->selection ==
              LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_UNLIT_BLEND ||
          material->selection ==
              LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR_BLEND ||
          material->selection ==
              LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR_UNLIT_BLEND);
}

/* Textured alpha-blended materials cast binary shadows using their
 * opacity, without changing their color-pass blending behavior. */
static bool s_renderer_shadow_material_uses_alpha_test(
    const LDKRendererMaterialResource *material)
{
  return material &&
      (material->selection == LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_CUTOUT ||
          material->selection ==
              LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_UNLIT_CUTOUT ||
          material->selection == LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_BLEND ||
          material->selection ==
              LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_UNLIT_BLEND);
}

static bool s_renderer_mesh_material_excluded_from_queue(
    const LDKRendererMaterialResource *material, bool shadow_queue)
{
  return s_renderer_material_is_blended(material) &&
      (!shadow_queue || !s_renderer_shadow_material_uses_alpha_test(material));
}

static u64* s_renderer_mesh_sort_radix(
    u64* items, u64* scratch, u32 item_count)
{
  if (item_count < 2)
  {
    return items;
  }

  u64* source = items;
  u64* destination = scratch;
  for (u32 pass = 0; pass < LDK_RENDERER_MESH_SORT_RADIX_PASSES; ++pass)
  {
    u32 buckets[256] = {0};
    u32 shift = pass * 8u;
    for (u32 i = 0; i < item_count; ++i)
    {
      u32 bucket = (u32)((source[i] >> shift) & 0xffu);
      ++buckets[bucket];
    }

    u32 offset = 0;
    for (u32 bucket = 0; bucket < 256u; ++bucket)
    {
      u32 count = buckets[bucket];
      buckets[bucket] = offset;
      offset += count;
    }

    for (u32 i = 0; i < item_count; ++i)
    {
      u32 bucket = (u32)((source[i] >> shift) & 0xffu);
      destination[buckets[bucket]++] = source[i];
    }

    u64* swap = source;
    source = destination;
    destination = swap;
  }

  return source;
}

static bool s_renderer_mesh_sort_queue_build_impl(LDKRenderer* renderer,
    LDKRendererView const* view, u32 required_flags, u64** out_items,
    u32* out_item_count)
{
  if (renderer == NULL || view == NULL || out_items == NULL ||
      out_item_count == NULL)
  {
    return false;
  }

  *out_items = NULL;
  *out_item_count = 0;
  if (renderer->submitted_mesh_count == 0)
  {
    return true;
  }

  if (!s_renderer_mesh_sort_resources_ensure(renderer))
  {
    return false;
  }

  if (renderer->mesh_count > 0)
  {
    memset(renderer->mesh_sort_mesh_ids, 0xff,
        (size_t)renderer->mesh_count * sizeof(u32));
  }
  if (renderer->material_count > 0)
  {
    memset(renderer->mesh_sort_material_ids, 0xff,
        (size_t)renderer->material_count * sizeof(u32));
  }

  u32 next_mesh_id = 0;
  u32 next_material_id = 0;
  u32 item_count = 0;
  for (u32 i = 0; i < renderer->submitted_mesh_count; ++i)
  {
    LDKRendererMeshSubmit* submit = &renderer->submitted_meshes[i];
    if ((submit->flags & LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY) != 0 ||
        (submit->flags & required_flags) != required_flags ||
        !ldki_renderer_submission_visible(
            view, submit->view_id, submit->layer_mask))
    {
      continue;
    }

    LDKRendererMeshResource* mesh =
        ldki_renderer_mesh_get_resource(renderer, submit->mesh);
    LDKRendererMaterialResource* material =
        ldki_renderer_material_get_resource(renderer, submit->material);
    if (mesh == NULL || mesh->index_count == 0 || material == NULL ||
        material->selection == LDK_RENDERER_MATERIAL_SELECTION_INVALID ||
        s_renderer_mesh_material_excluded_from_queue(material,
            (required_flags & LDK_RENDERER_MESH_SUBMIT_FLAG_CAST_SHADOWS) != 0))
    {
      continue;
    }

    if (i > LDK_RENDERER_MESH_SORT_SUBMIT_INDEX_MAX ||
        material->render_key > UINT8_MAX)
    {
      return false;
    }

    u32 mesh_index = (u32)(submit->mesh.id - 1u);
    u32 material_index = (u32)(submit->material.id - 1u);
    u32 mesh_id = renderer->mesh_sort_mesh_ids[mesh_index];
    if (mesh_id == UINT32_MAX)
    {
      if (next_mesh_id > LDK_RENDERER_MESH_SORT_COMPACT_ID_MAX)
      {
        return false;
      }
      mesh_id = next_mesh_id++;
      renderer->mesh_sort_mesh_ids[mesh_index] = mesh_id;
    }

    u32 material_id = renderer->mesh_sort_material_ids[material_index];
    if (material_id == UINT32_MAX)
    {
      if (next_material_id > LDK_RENDERER_MESH_SORT_COMPACT_ID_MAX)
      {
        return false;
      }
      material_id = next_material_id++;
      renderer->mesh_sort_material_ids[material_index] = material_id;
    }

    renderer->mesh_sort_items[item_count++] = s_renderer_mesh_sort_item_make(
        i, (u32)material->render_key, material_id, mesh_id);
  }

  *out_items = s_renderer_mesh_sort_radix(renderer->mesh_sort_items,
      renderer->mesh_sort_scratch, item_count);
  *out_item_count = item_count;
  return true;
}

static bool s_renderer_mesh_sort_queue_build(LDKRenderer* renderer,
    LDKRendererView const* view, u32 required_flags, u64** out_items,
    u32* out_item_count)
{
#ifdef LDK_EDITOR
  bool shadow = (required_flags & LDK_RENDERER_MESH_SUBMIT_FLAG_CAST_SHADOWS) != 0;
  if (shadow)
  {
    LDK_PROFILE_BEGIN("Shadow Queue + Sort");
  }
  else
  {
    LDK_PROFILE_BEGIN("Opaque Queue + Sort");
  }
#endif
  bool ok = s_renderer_mesh_sort_queue_build_impl(
      renderer, view, required_flags, out_items, out_item_count);
#ifdef LDK_EDITOR
  LDK_PROFILE_END();
  if (!ok)
  {
    LDK_PROFILE_COUNTER_ADD("Mesh queue fallbacks", 1);
  }
  else if (shadow)
  {
    LDK_PROFILE_COUNTER_ADD("Shadow queue items", *out_item_count);
  }
  else
  {
    LDK_PROFILE_COUNTER_ADD("Opaque queue items", *out_item_count);
  }
#endif
  return ok;
}

static bool s_renderer_mesh_submit_same_batch(
    const LDKRendererMeshSubmit* a, const LDKRendererMeshSubmit* b)
{
  if (a == NULL || b == NULL || a->instance_count || b->instance_count ||
      a->instance_set.id != LDK_RHI_INVALID_RESOURCE ||
      b->instance_set.id != LDK_RHI_INVALID_RESOURCE)
  {
    return false;
  }

  /* The opaque queue already fixes the view/pass. CAST_SHADOWS belongs to
   * the shadow pass and must not split the visible batch. */
  return a->mesh.id == b->mesh.id && a->material.id == b->material.id &&
    a->first_index == b->first_index &&
          a->index_count == b->index_count &&
          ((a->flags ^ b->flags) &
              (LDK_RENDERER_MESH_SUBMIT_FLAG_BILLBOARD |
                  LDK_RENDERER_MESH_SUBMIT_FLAG_SCREEN_SPACE)) == 0u;
}

static u32 s_renderer_mesh_submit_instance_count(
    LDKRenderer *renderer, const LDKRendererMeshSubmit *submit)
{
  if (submit == NULL)
  {
    return 0u;
  }
  if (submit->instance_count != 0u)
  {
    return submit->instance_count;
  }

  LDKRendererInstanceSetResource *resource =
      ldki_renderer_instance_set_get_resource(renderer, submit->instance_set);
  return resource ? resource->instance_count : 0u;
}

typedef struct LDKRendererMeshCameraParams
{
  Mat4 view;
  Mat4 projection;
  float camera_position[4];
  float reveal_center_radius[4]; /* View-space center and world radius. */
  float reveal_options[4]; /* Feather in x. */
} LDKRendererMeshCameraParams;

typedef struct LDKRendererMeshObjectParams
{
  Mat4 world;
  LDKRHIColor instance_color;
  float options[4];
  float uv_rect[4];
} LDKRendererMeshObjectParams;

typedef struct LDKRendererMeshMaterialParams
{
  LDKRHIColor color;
  /* GLSL u_surface: specular, shininess, emission, alpha cutoff. */
  float specular;
  float shininess;
  float emission;
  float alpha_cutoff;
  /* Curvature, wind strength, wind speed, wind direction radians. */
  float vegetation[4];
  /* UV scale.xy, offset.xy. */
  float uv_transform[LDK_MATERIAL_TEXTURE_SLOT_COUNT][4];
  /* Interaction origin.xz, inverse world size, recovery time seconds. */
  float vegetation_interaction[4];
  /* Terrain surface count in x. */
  float terrain_info[4];
  /* RGB emission; alpha selects independent emission. */
  LDKRHIColor emission_color;
  /* Normal map strength, metallic, AO strength, emission fog resistance. */
  float surface_detail[4];
  float reveal_material[4]; /* Reveal x, vegetation root color y, root opacity z, fade range w. */
  /* min height, blend width, texture weight, unused. */
  float terrain_range[LDK_RENDERER_TERRAIN_SURFACE_COUNT][4];
  float terrain_color[LDK_RENDERER_TERRAIN_SURFACE_COUNT][4];
  /* u0, v0, u1, v1. */
  float terrain_atlas_rect[LDK_RENDERER_TERRAIN_SURFACE_COUNT][4];
  /* uv scale xy. */
  float terrain_uv_scale[LDK_RENDERER_TERRAIN_SURFACE_COUNT][4];
} LDKRendererMeshMaterialParams;

LDK_STATIC_ASSERT(sizeof(LDKRendererMeshCameraParams) == 176,
    mesh_camera_std140_size);
LDK_STATIC_ASSERT(sizeof(LDKRendererMeshObjectParams) == 112,
    mesh_object_std140_size);
LDK_STATIC_ASSERT(offsetof(LDKRendererMeshObjectParams, instance_color) == 64,
    mesh_object_color_std140_offset);
LDK_STATIC_ASSERT(offsetof(LDKRendererMeshObjectParams, options) == 80,
    mesh_object_options_std140_offset);
LDK_STATIC_ASSERT(offsetof(LDKRendererMeshCameraParams, camera_position) == 128,
    mesh_camera_position_std140_offset);
LDK_STATIC_ASSERT(offsetof(LDKRendererMeshCameraParams, reveal_center_radius) == 144,
    mesh_camera_reveal_center_std140_offset);
LDK_STATIC_ASSERT(offsetof(LDKRendererMeshCameraParams, reveal_options) == 160,
    mesh_camera_reveal_options_std140_offset);
LDK_STATIC_ASSERT(sizeof(LDKRendererMeshMaterialParams) ==
        144 + (LDK_MATERIAL_TEXTURE_SLOT_COUNT - 1u) * 16 +
            LDK_RENDERER_TERRAIN_SURFACE_COUNT * 64,
    mesh_material_std140_size);
LDK_STATIC_ASSERT(offsetof(LDKRendererMeshMaterialParams, specular) == 16,
    mesh_material_surface_std140_offset);
LDK_STATIC_ASSERT(offsetof(LDKRendererMeshMaterialParams, shininess) == 20,
    mesh_material_shininess_std140_offset);
LDK_STATIC_ASSERT(offsetof(LDKRendererMeshMaterialParams, emission) == 24,
    mesh_material_emission_std140_offset);
LDK_STATIC_ASSERT(
    offsetof(LDKRendererMeshMaterialParams, alpha_cutoff) == 28,
    mesh_material_alpha_cutoff_std140_offset);
LDK_STATIC_ASSERT(offsetof(LDKRendererMeshMaterialParams, vegetation) == 32,
    mesh_material_vegetation_std140_offset);
LDK_STATIC_ASSERT(
    offsetof(LDKRendererMeshMaterialParams, uv_transform) == 48,
    mesh_material_uv_transform_std140_offset);
LDK_STATIC_ASSERT(
    offsetof(LDKRendererMeshMaterialParams, vegetation_interaction) ==
        64 + (LDK_MATERIAL_TEXTURE_SLOT_COUNT - 1u) * 16,
    mesh_material_interaction_std140_offset);
LDK_STATIC_ASSERT(offsetof(LDKRendererMeshMaterialParams, reveal_material) ==
        128 + (LDK_MATERIAL_TEXTURE_SLOT_COUNT - 1u) * 16,
    mesh_material_reveal_std140_offset);

typedef struct LDKRendererShadowCameraParams
{
  Mat4 view_projection;
  float animation[4];
} LDKRendererShadowCameraParams;

LDK_STATIC_ASSERT(sizeof(LDKRendererShadowCameraParams) == 80,
    shadow_camera_std140_size);
LDK_STATIC_ASSERT(offsetof(LDKRendererShadowCameraParams, animation) == 64,
    shadow_camera_animation_std140_offset);

typedef struct LDKRendererShadowMaterialParams
{
  float color_alpha;
  float alpha_cutoff;
  float vegetation_opacity;
  float vegetation_fade_range;
  float vegetation[4];
  float uv_transform[4];
  float vegetation_interaction[4];
  float decoration[4];
} LDKRendererShadowMaterialParams;

LDK_STATIC_ASSERT(sizeof(LDKRendererShadowMaterialParams) == 80,
    shadow_material_std140_size);
LDK_STATIC_ASSERT(
    offsetof(LDKRendererShadowMaterialParams, alpha_cutoff) == 4,
    shadow_material_alpha_cutoff_std140_offset);
LDK_STATIC_ASSERT(offsetof(LDKRendererShadowMaterialParams, vegetation_opacity) == 8,
    shadow_material_vegetation_opacity_std140_offset);
LDK_STATIC_ASSERT(offsetof(LDKRendererShadowMaterialParams, vegetation_fade_range) == 12,
    shadow_material_vegetation_fade_range_std140_offset);
LDK_STATIC_ASSERT(offsetof(LDKRendererShadowMaterialParams, vegetation) == 16,
    shadow_material_vegetation_std140_offset);
LDK_STATIC_ASSERT(
    offsetof(LDKRendererShadowMaterialParams, uv_transform) == 32,
    shadow_material_uv_transform_std140_offset);
LDK_STATIC_ASSERT(
    offsetof(LDKRendererShadowMaterialParams, vegetation_interaction) == 48,
    shadow_material_interaction_std140_offset);

typedef struct LDKRendererLightParams
{
  float position_type[4];
  float direction_range[4];
  float color_intensity[4];
  float cone[4];
} LDKRendererLightParams;

typedef struct LDKRendererLightingParams
{
  i32 count[4];
  float ambient_sky[4];
  float ambient_ground[4];
  LDKRendererLightParams lights[LDK_RENDERER_MAX_LIGHTS_PER_VIEW];
  Mat4 shadow_view_projection;
  float shadow_params[4]; // depth bias, slope bias, reserved, reserved
  float fog_color[4]; // Linear RGB, alpha ignored.
  float fog_params[4]; // start, effective density, reserved, reserved.
  float environment_params[4]; // intensity, max mip, reserved, reserved.
} LDKRendererLightingParams;

LDK_STATIC_ASSERT(sizeof(LDKRendererLightParams) == 64, light_std140_size);
LDK_STATIC_ASSERT(offsetof(LDKRendererLightingParams, lights) == 48,
    lighting_std140_offset);
LDK_STATIC_ASSERT(
    offsetof(LDKRendererLightingParams, shadow_view_projection) == 1072,
    shadow_std140_offset);
LDK_STATIC_ASSERT(
    offsetof(LDKRendererLightingParams, fog_color) == 1152,
    fog_color_std140_offset);
LDK_STATIC_ASSERT(
    offsetof(LDKRendererLightingParams, fog_params) == 1168,
    fog_params_std140_offset);
LDK_STATIC_ASSERT(
    offsetof(LDKRendererLightingParams, environment_params) == 1184,
    environment_std140_offset);
LDK_STATIC_ASSERT(
    sizeof(LDKRendererLightingParams) == 1200, lighting_std140_size);

typedef struct LDKRendererViewLighting
{
  LDKRendererLightingParams params;
  const LDKRendererLightSubmit *shadow_light;
} LDKRendererViewLighting;

static bool s_renderer_shadow_settings_valid(u32 resolution, float distance)
{
  return resolution >= 256 && resolution <= 8192 &&
         (resolution & (resolution - 1)) == 0 && isfinite(distance) &&
         distance > 0;
}
#define LDK_RENDERER_SHADOW_CASTER_MARGIN 60.0f

bool ldk_renderer_ambient_light_set(LDKRenderer *renderer,
    u32 sky_color, u32 ground_color, float intensity)
{
  if (!renderer || !renderer->is_initialized ||
      !isfinite(intensity) || intensity < 0.0f)
  {
    return false;
  }

  renderer->ambient_light.sky_color = sky_color;
  renderer->ambient_light.ground_color = ground_color;
  renderer->ambient_light.intensity = intensity;
  return true;
}

bool ldk_renderer_environment_set(LDKRenderer *renderer,
    LDKResourceSkybox skybox, float intensity)
{
  if (!renderer || !renderer->is_initialized || !isfinite(intensity) ||
      intensity < 0.0f)
  {
    return false;
  }
  LDKRendererSkyboxResource *resource =
      ldki_renderer_skybox_get_resource(renderer, skybox);
  if (skybox.id != LDK_RHI_INVALID_RESOURCE && !resource)
  {
    return false;
  }
  if (renderer->environment_skybox.id != skybox.id ||
      (resource && renderer->environment_bindings == LDK_RHI_INVALID_RESOURCE))
  {
    LDKRHIBindings bindings = LDK_RHI_INVALID_RESOURCE;
    if (resource)
    {
      LDKRHIBindingsDesc desc = {0};
      ldk_rhi_bindings_desc_defaults(&desc);
      desc.layout = renderer->mesh_pass.bindings_layout;
      desc.binding_count = 1;
      desc.bindings[0].slot = 14;
      desc.bindings[0].texture = resource->texture;
      desc.bindings[0].sampler = resource->sampler;
      bindings = ldk_rhi_bindings_create(renderer->rhi, &desc);
      if (bindings == LDK_RHI_INVALID_RESOURCE)
      {
        return false;
      }
    }
    ldk_rhi_bindings_destroy(renderer->rhi, renderer->environment_bindings);
    renderer->environment_bindings = bindings;
    renderer->environment_skybox = skybox;
  }
  renderer->environment_intensity = resource ? intensity : 0.0f;
  return true;
}

bool ldk_renderer_fog_set(LDKRenderer *renderer,
    bool enabled, u32 color, float density, float start)
{
  if (!renderer || !renderer->is_initialized || !isfinite(density) ||
      density < 0.0f || !isfinite(start) || start < 0.0f)
  {
    return false;
  }

  renderer->fog.enabled = enabled;
  renderer->fog.color = color;
  renderer->fog.density = density;
  renderer->fog.start = start;
  return true;
}

void ldk_renderer_vegetation_interaction_clear(LDKRenderer *renderer)
{
  if (!renderer)
  {
    return;
  }

  if (renderer->rhi)
  {
    ldk_rhi_bindings_destroy(
        renderer->rhi, renderer->mesh_pass.vegetation_bindings);
    ldk_rhi_bindings_destroy(
        renderer->rhi, renderer->shadow_pass.vegetation_bindings);
  }

  renderer->mesh_pass.vegetation_bindings = LDK_RHI_INVALID_RESOURCE;
  renderer->shadow_pass.vegetation_bindings = LDK_RHI_INVALID_RESOURCE;
  renderer->vegetation_interaction_texture = ldk_renderer_texture_null();
  renderer->vegetation_interaction_origin = vec2_make(0.0f, 0.0f);
  renderer->vegetation_interaction_inv_world_size = 0.0f;
  renderer->vegetation_interaction_enabled = false;
}

bool ldk_renderer_vegetation_interaction_set(LDKRenderer *renderer,
    LDKResourceTexture texture, Vec2 world_origin, float world_size)
{
  LDKRendererTextureResource *resource;
  LDKRHIBindings mesh_bindings = LDK_RHI_INVALID_RESOURCE;
  LDKRHIBindings shadow_bindings = LDK_RHI_INVALID_RESOURCE;

  if (!renderer || !renderer->is_initialized || !renderer->rhi ||
      !isfinite(world_origin.x) || !isfinite(world_origin.y) ||
      !isfinite(world_size) || world_size <= 0.0f)
  {
    return false;
  }

  resource = ldki_renderer_texture_get_resource(renderer, texture);
  if (!resource)
  {
    return false;
  }

  if (renderer->vegetation_interaction_texture.id != texture.id ||
      renderer->mesh_pass.vegetation_bindings == LDK_RHI_INVALID_RESOURCE ||
      renderer->shadow_pass.vegetation_bindings == LDK_RHI_INVALID_RESOURCE)
  {
    LDKRHIBindingsDesc desc = {0};
    ldk_rhi_bindings_desc_defaults(&desc);
    desc.layout = renderer->mesh_pass.bindings_layout;
    desc.binding_count = 6;
    desc.bindings[0].slot = 0;
    desc.bindings[0].buffer = renderer->mesh_pass.camera_buffer;
    desc.bindings[0].buffer_size = sizeof(LDKRendererMeshCameraParams);
    desc.bindings[1].slot = 1;
    desc.bindings[1].buffer = renderer->mesh_pass.object_buffer;
    desc.bindings[1].buffer_size = sizeof(LDKRendererMeshObjectParams);
    desc.bindings[2].slot = 2;
    desc.bindings[2].buffer = renderer->mesh_pass.material_buffer;
    desc.bindings[2].buffer_size = sizeof(LDKRendererMeshMaterialParams);
    desc.bindings[3].slot = 4;
    desc.bindings[3].buffer = renderer->mesh_pass.lighting_buffer;
    desc.bindings[3].buffer_size = sizeof(LDKRendererLightingParams);
    desc.bindings[4].slot = 5;
    desc.bindings[4].texture = renderer->mesh_pass.shadow_texture;
    desc.bindings[4].sampler = renderer->mesh_pass.shadow_sampler;
    desc.bindings[5].slot = 8;
    desc.bindings[5].texture = resource->texture;
    desc.bindings[5].sampler = resource->sampler;
    mesh_bindings = ldk_rhi_bindings_create(renderer->rhi, &desc);
    if (mesh_bindings == LDK_RHI_INVALID_RESOURCE)
    {
      return false;
    }

    ldk_rhi_bindings_desc_defaults(&desc);
    desc.layout = renderer->shadow_pass.bindings_layout;
    desc.binding_count = 4;
    desc.bindings[0].slot = 0;
    desc.bindings[0].buffer = renderer->shadow_pass.camera_buffer;
    desc.bindings[0].buffer_size = sizeof(LDKRendererShadowCameraParams);
    desc.bindings[1].slot = 1;
    desc.bindings[1].buffer = renderer->shadow_pass.object_buffer;
    desc.bindings[1].buffer_size = sizeof(Mat4);
    desc.bindings[2].slot = 2;
    desc.bindings[2].buffer = renderer->shadow_pass.material_buffer;
    desc.bindings[2].buffer_size = sizeof(LDKRendererShadowMaterialParams);
    desc.bindings[3].slot = 4;
    desc.bindings[3].texture = resource->texture;
    desc.bindings[3].sampler = resource->sampler;
    shadow_bindings = ldk_rhi_bindings_create(renderer->rhi, &desc);
    if (shadow_bindings == LDK_RHI_INVALID_RESOURCE)
    {
      ldk_rhi_bindings_destroy(renderer->rhi, mesh_bindings);
      return false;
    }

    ldk_rhi_bindings_destroy(
        renderer->rhi, renderer->mesh_pass.vegetation_bindings);
    ldk_rhi_bindings_destroy(
        renderer->rhi, renderer->shadow_pass.vegetation_bindings);
    renderer->mesh_pass.vegetation_bindings = mesh_bindings;
    renderer->shadow_pass.vegetation_bindings = shadow_bindings;
  }

  renderer->vegetation_interaction_texture = texture;
  renderer->vegetation_interaction_origin = world_origin;
  renderer->vegetation_interaction_inv_world_size = 1.0f / world_size;
  renderer->vegetation_interaction_enabled = true;
  return true;
}

bool ldk_renderer_submit_light(LDKRenderer *renderer,
    const LDKRendererLightSubmit *light)
{
  if (!renderer || !renderer->is_initialized || !light ||
      light->view_id == LDK_RENDERER_VIEW_INVALID ||
      light->type < LDK_RENDERER_LIGHT_POINT ||
      light->type > LDK_RENDERER_LIGHT_DIRECTIONAL ||
      !isfinite(light->intensity) || light->intensity < 0.0f)
  {
    return false;
  }
  LDKRendererLightSubmit submit = *light;
  if (light->type != LDK_RENDERER_LIGHT_DIRECTIONAL &&
      (!isfinite(light->range) || light->range <= 0.0f ||
          !isfinite(light->position.x) || !isfinite(light->position.y) ||
          !isfinite(light->position.z)))
  {
    return false;
  }
  if (light->type != LDK_RENDERER_LIGHT_POINT)
  {
    float length_squared = vec3_dot(light->direction, light->direction);
    if (!isfinite(length_squared) || length_squared < 1e-12f)
    {
      return false;
    }
    submit.direction = vec3_mul(light->direction,
        1.0f / sqrtf(length_squared));
  }
  if (light->type == LDK_RENDERER_LIGHT_SPOT &&
      (!isfinite(light->inner_angle) || !isfinite(light->outer_angle) ||
          light->inner_angle < 0.0f ||
          light->outer_angle <= 0.0f ||
          light->outer_angle > STDXM_PI * 0.5f ||
          light->inner_angle > light->outer_angle))
  {
    return false;
  }
  if (renderer->submitted_light_count == renderer->submitted_light_capacity)
  {
    u32 capacity = renderer->submitted_light_capacity == 0
        ? 16 : renderer->submitted_light_capacity * 2;
    if (capacity <= renderer->submitted_light_capacity)
    {
      return false;
    }
    LDKRendererLightSubmit *lights = LDK_RENDERER_REALLOC(
        renderer->submitted_lights, (size_t)capacity * sizeof(*lights));
    if (!lights)
    {
      return false;
    }
    renderer->submitted_lights = lights;
    renderer->submitted_light_capacity = capacity;
  }
  renderer->submitted_lights[renderer->submitted_light_count++] = submit;
  return true;
}

static void s_renderer_lighting_select(LDKRenderer *renderer,
    const LDKRendererView *view, LDKRendererViewLighting *lighting)
{
  LDKRendererLightingParams params = {0};
  memset(lighting, 0, sizeof(*lighting));
  params.count[1] = -1;
  LDKRHIColor sky =
      ldki_renderer_color_from_rgba32(renderer->ambient_light.sky_color);
  LDKRHIColor ground =
      ldki_renderer_color_from_rgba32(renderer->ambient_light.ground_color);
  params.ambient_sky[0] = sky.r;
  params.ambient_sky[1] = sky.g;
  params.ambient_sky[2] = sky.b;
  params.ambient_sky[3] = renderer->ambient_light.intensity;
  params.ambient_ground[0] = ground.r;
  params.ambient_ground[1] = ground.g;
  params.ambient_ground[2] = ground.b;
  params.ambient_ground[3] = renderer->ambient_light.intensity;
  LDKRHIColor fog_color = ldki_renderer_color_from_rgba32(renderer->fog.color);
  params.fog_color[0] = fog_color.r;
  params.fog_color[1] = fog_color.g;
  params.fog_color[2] = fog_color.b;
  params.fog_color[3] = 1.0f;
  params.fog_params[0] = renderer->fog.start;
  params.fog_params[1] = renderer->fog.enabled ? renderer->fog.density : 0.0f;
  LDKRendererSkyboxResource *environment =
      ldki_renderer_skybox_get_resource(renderer, renderer->environment_skybox);
  if (environment && renderer->environment_bindings != LDK_RHI_INVALID_RESOURCE)
  {
    params.environment_params[0] = renderer->environment_intensity;
    params.environment_params[1] = (float)(environment->mip_count - 1u);
  }

  for (u32 i = 0; i < renderer->submitted_light_count; i++)
  {
    const LDKRendererLightSubmit *light = &renderer->submitted_lights[i];
    if (!ldki_renderer_submission_visible(
            view, light->view_id, light->layer_mask))
    {
      continue;
    }
    if (light->intensity == 0.0f)
    {
      continue;
    }
    if (params.count[0] == LDK_RENDERER_MAX_LIGHTS_PER_VIEW)
    {
      if (!renderer->light_limit_reported)
      {
        ldk_log_warning("Renderer light limit exceeded: first %u lights per view are used.",
            (u32)LDK_RENDERER_MAX_LIGHTS_PER_VIEW);
        renderer->light_limit_reported = true;
      }
      break;
    }
    if (!lighting->shadow_light && light->casts_shadows &&
        light->type == LDK_RENDERER_LIGHT_DIRECTIONAL)
    {
      lighting->shadow_light = light;
      params.count[1] = params.count[0];
    }
    LDKRendererLightParams *out = &params.lights[params.count[0]++];
    out->position_type[0] = light->position.x;
    out->position_type[1] = light->position.y;
    out->position_type[2] = light->position.z;
    out->position_type[3] = (float)light->type;
    out->direction_range[0] = light->direction.x;
    out->direction_range[1] = light->direction.y;
    out->direction_range[2] = light->direction.z;
    out->direction_range[3] = light->range;
    LDKRHIColor color = ldki_renderer_color_from_rgba32(light->color);
    out->color_intensity[0] = color.r;
    out->color_intensity[1] = color.g;
    out->color_intensity[2] = color.b;
    out->color_intensity[3] = light->intensity;
    out->cone[0] = cosf(light->inner_angle);
    out->cone[1] = cosf(light->outer_angle);
  }
  lighting->params = params;
}

#include "ldk_renderer_pass_shadow.inl"
#include "ldk_renderer_pass_mesh.inl"
#include "ldk_renderer_pass_skybox.inl"
#include "ldk_renderer_pass_grid.inl"
#include "ldk_renderer_pass_water.inl"
static bool s_renderer_view_requires_hdr(LDKRendererView const* view)
{
  return view != NULL && view->post_processing.enabled &&
      (view->post_processing.tonemapping_enabled ||
          (view->post_processing.ssao_enabled &&
              isfinite(view->post_processing.ssao_intensity) &&
              view->post_processing.ssao_intensity > 0.0f) ||
          (view->post_processing.bloom_enabled &&
              isfinite(view->post_processing.bloom_intensity) &&
              view->post_processing.bloom_intensity > 0.0f));
}

static bool s_renderer_pixelation_active(const LDKRendererPostProcessing* p)
{
  return p->enabled && p->pixelation_enabled &&
      isfinite(p->pixelation_size) && p->pixelation_size >= 1.5f;
}

static bool s_renderer_dither_active(const LDKRendererPostProcessing* p)
{
  return p->enabled && p->dither_enabled &&
      isfinite(p->dither_strength) && p->dither_strength > 0.0f;
}

/* SSAO is resolved upstream. Blur may be applied later in encoded space. */
static bool s_renderer_simple_post_allowed(const LDKRendererPostProcessing* p)
{
  return !p->enabled || (
      !p->bloom_enabled && !p->color_enabled && !p->vignette_enabled &&
      !p->screen_distortion_enabled && !p->chromatic_aberration_enabled &&
      !p->heat_enabled && !p->inverse_enabled && !p->black_and_white_enabled &&
      !s_renderer_pixelation_active(p) && !s_renderer_dither_active(p) &&
      !p->drunk_enabled);
}

static bool s_renderer_encode_only(const LDKRendererPostProcessing* p, bool blur)
{
  return !p->enabled || (!blur && !p->tonemapping_enabled &&
      s_renderer_simple_post_allowed(p));
}

static bool s_renderer_view_pass(LDKRenderer* renderer,
    LDKRendererView* view, LDKRendererFrameDesc const* frame_desc, bool* direct)
{
  if (renderer == NULL || view == NULL || !view->submitted ||
      frame_desc == NULL || view->width == 0 || view->height == 0)
  {
    return false;
  }

  LDKRHIFormat scene_color_format = s_renderer_view_requires_hdr(view)
      ? LDK_RHI_FORMAT_RGBA16_FLOAT
      : LDK_RHI_FORMAT_RGBA8_UNORM;

  if (view->target.color_texture != LDK_RHI_INVALID_RESOURCE &&
      view->target.color_format != scene_color_format)
  {
    s_renderer_ssao_destroy(renderer, view);
    s_renderer_post_process_bindings_destroy(renderer, view);
    s_renderer_post_process_composite_bindings_destroy(renderer, view);
    s_renderer_post_process_blur_bindings_destroy(renderer, view);
  }

  if (!s_renderer_target_ensure(renderer, &view->target,
      (i32)view->width, (i32)view->height, scene_color_format))
  {
    return false;
  }

  LDKRendererViewLighting lighting;
  s_renderer_lighting_select(renderer, view, &lighting);
  LDK_PROFILE_BEGIN("Shadow Pass");
  LDKI_GPU_MARK(renderer->rhi, SHADOW, false);
  s_renderer_shadow_pass_draw(renderer, view, &lighting);
  LDKI_GPU_MARK(renderer->rhi, SHADOW, true);
  LDK_PROFILE_END();
  if (lighting.params.count[1] >= 0)
    s_renderer_debug_capture(renderer, view, S_DEBUG_SHADOW,
        renderer->shadow_pass.depth_texture, S_DEBUG_SCALAR);
  ldk_rhi_buffer_update(renderer->rhi, renderer->mesh_pass.lighting_buffer, 0,
      sizeof(lighting.params), &lighting.params);

  LDKRHIPassDesc pass_desc;
  ldk_rhi_pass_desc_defaults(&pass_desc);
  pass_desc.color_attachment_count = 1;
  pass_desc.color_attachments[0].texture = view->target.color_texture;
  pass_desc.color_attachments[0].load_op = LDK_RHI_LOAD_OP_CLEAR;
  pass_desc.color_attachments[0].store_op = LDK_RHI_STORE_OP_STORE;
  pass_desc.color_attachments[0].clear_color =
      ldki_renderer_color_from_rgba32(
          view->clear_color_set ? view->clear_color : frame_desc->clear_color);
  if (lighting.params.fog_params[1] > 0.0f &&
      !ldki_renderer_skybox_get_resource(renderer, view->skybox))
  {
    pass_desc.color_attachments[0].clear_color =
        ldki_renderer_color_from_rgba32(renderer->fog.color);
    pass_desc.color_attachments[0].clear_color.a = 1.0f;
  }
  pass_desc.depth_attachment.valid = true;
  pass_desc.depth_attachment.texture = view->target.depth_texture;
  pass_desc.depth_attachment.depth_load_op = LDK_RHI_LOAD_OP_CLEAR;
  pass_desc.depth_attachment.depth_store_op = LDK_RHI_STORE_OP_STORE;
  pass_desc.depth_attachment.clear_depth = 1.0f;
  pass_desc.has_viewport = true;
  pass_desc.viewport.x = 0.0f;
  pass_desc.viewport.y = 0.0f;
  pass_desc.viewport.width = (float)view->width;
  pass_desc.viewport.height = (float)view->height;
  pass_desc.viewport.min_depth = 0.0f;
  pass_desc.viewport.max_depth = 1.0f;

  const LDKRendererPostProcessing* pp = &view->post_processing;
  *direct = !view->debug_target_id && !renderer->submitted_water_count &&
      (!pp->enabled || !pp->ssao_enabled) &&
      s_renderer_encode_only(pp, pp->blur_enabled) &&
      ldki_gl33_direct(renderer->rhi, view->post_process_texture);
  if (*direct)
  {
    pass_desc.color_attachments[0].texture = view->post_process_texture;
    LDKI_GPU_MARK(renderer->rhi, DIRECT, false);
  }
  LDK_PROFILE_BEGIN("Scene FBO + Clear");
  ldk_rhi_pass_begin(renderer->rhi, &pass_desc);
  LDK_PROFILE_END();
  LDK_PROFILE_BEGIN("Skybox CPU");
  s_renderer_skybox_pass_draw(renderer, &renderer->skybox_pass, view);
  LDK_PROFILE_END();
  LDK_PROFILE_BEGIN("Opaque Pass");
  LDKI_GPU_MARK(renderer->rhi, OPAQUE, false);
  s_renderer_mesh_pass_draw(renderer, &renderer->mesh_pass, view,
      LDK_RENDERER_MESH_SUBMIT_FLAG_NONE);
  LDKI_GPU_MARK(renderer->rhi, OPAQUE, true);
  LDK_PROFILE_END();
  s_renderer_grid_pass_draw(renderer, &renderer->grid_pass, view);
  if (renderer->submitted_water_count)
  {
    ldk_rhi_pass_end(renderer->rhi);
    if (!s_renderer_water_pass_draw(renderer, view, &lighting))
    {
      ldk_log_error("Unable to render water for the current view.\n");
    }
    pass_desc.color_attachments[0].load_op = LDK_RHI_LOAD_OP_LOAD;
    pass_desc.depth_attachment.depth_load_op = LDK_RHI_LOAD_OP_LOAD;
    ldk_rhi_pass_begin(renderer->rhi, &pass_desc);
  }
  LDK_PROFILE_BEGIN("Translucent Pass");
  LDKI_GPU_MARK(renderer->rhi, TRANS, false);
  s_renderer_mesh_pass_draw_translucent(
      renderer, &renderer->mesh_pass, view);
  LDKI_GPU_MARK(renderer->rhi, TRANS, true);
  LDK_PROFILE_END();
  s_renderer_text_pass_draw(renderer, &renderer->text_pass, view);
  s_renderer_wireframes_draw(renderer, &renderer->mesh_pass, view, false);
  // The remaining mesh submissions are editor/game overlays, not atmosphere.
  if (lighting.params.fog_params[1] > 0.0f)
  {
    lighting.params.fog_params[1] = 0.0f;
    ldk_rhi_buffer_update(renderer->rhi, renderer->mesh_pass.lighting_buffer, 0,
        sizeof(lighting.params), &lighting.params);
  }
  if (view->separate_overlay)
  {
    ldk_rhi_pass_end(renderer->rhi);
    if (*direct) LDKI_GPU_MARK(renderer->rhi, DIRECT, true);
    pass_desc.color_attachments[0].texture = view->overlay_target.color_texture;
    pass_desc.color_attachments[0].load_op = LDK_RHI_LOAD_OP_CLEAR;
    pass_desc.color_attachments[0].clear_color =
        ldki_renderer_color_from_rgba32(0x00000000u);
    pass_desc.depth_attachment.texture = view->overlay_target.depth_texture;
    pass_desc.depth_attachment.depth_load_op = LDK_RHI_LOAD_OP_CLEAR;
    ldk_rhi_pass_begin(renderer->rhi, &pass_desc);
  }
  LDK_PROFILE_BEGIN("Overlay Pass");
  LDKI_GPU_MARK(renderer->rhi, OVERLAY, false);
  s_renderer_wireframes_draw(renderer, &renderer->mesh_pass, view, true);
  s_renderer_mesh_pass_draw(renderer, &renderer->mesh_pass, view,
      LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY);
  s_renderer_mesh_pass_draw(renderer, &renderer->mesh_pass, view,
      LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY |
          LDK_RENDERER_MESH_SUBMIT_FLAG_SCREEN_SPACE);
  ldk_rhi_pass_end(renderer->rhi);
  if (*direct && !view->separate_overlay)
    LDKI_GPU_MARK(renderer->rhi, DIRECT, true);
  LDKI_GPU_MARK(renderer->rhi, OVERLAY, true);
  LDK_PROFILE_END();
  s_renderer_debug_capture(renderer, view, S_DEBUG_SCENE_COLOR,
      view->target.color_texture, s_renderer_debug_color_conversion(view->target.color_format));
  s_renderer_debug_capture(renderer, view, S_DEBUG_SCENE_DEPTH,
      view->target.depth_texture, S_DEBUG_LINEAR_DEPTH);
  s_renderer_debug_capture(renderer, view, S_DEBUG_RECONSTRUCTED_NORMALS,
      view->target.depth_texture, S_DEBUG_NORMALS);
  if (view->separate_overlay)
  {
    LDK_PROFILE_BEGIN("Overlay Display");
    LDKI_GPU_MARK(renderer->rhi, DISPLAY, false);
    bool overlay_ok = s_renderer_overlay_display_draw(renderer, view);
    LDKI_GPU_MARK(renderer->rhi, DISPLAY, true);
    LDK_PROFILE_END();
    if (!overlay_ok)
      return false;
    s_renderer_debug_capture(renderer, view, S_DEBUG_OVERLAY,
        view->overlay_display_texture, S_DEBUG_ENCODED_COLOR);
    s_renderer_debug_capture(renderer, view, S_DEBUG_OVERLAY_DEPTH,
        view->overlay_target.depth_texture, S_DEBUG_LINEAR_DEPTH);
  }
  return true;
}
#include "ldk_renderer_pass_text.inl"
#include "ldk_renderer_pass_ui.inl"
#include "ldk_renderer_pass_postprocess.inl"
// ---------------------------------------------------------------------------
// Public renderer API
// ---------------------------------------------------------------------------

bool ldk_renderer_shadow_settings_set(
    LDKRenderer *renderer, u32 resolution, float distance)
{
  if (renderer == NULL || !renderer->is_initialized ||
      !s_renderer_shadow_settings_valid(resolution, distance))
  {
    return false;
  }
  if (renderer->shadow_pass.resolution == resolution)
  {
    renderer->shadow_pass.distance = distance;
    return true;
  }

  LDKRendererShadowPass replacement;
  if (!s_renderer_shadow_pass_initialize(
          &replacement, renderer->rhi, resolution, distance))
  {
    return false;
  }
  // Build the new bindings before releasing any currently usable resources.
  LDKRendererMeshPass next_mesh = renderer->mesh_pass;
  next_mesh.shadow_texture = replacement.depth_texture;
  next_mesh.shadow_sampler = replacement.sampler;
  if (!s_renderer_mesh_pass_create_bindings(&next_mesh))
  {
    s_renderer_shadow_pass_terminate(&replacement);
    return false;
  }

  LDKRendererMeshPass *mesh = &renderer->mesh_pass;
  for (u32 i = 0; i < mesh->material_bindings_cache_count; ++i)
  {
    ldk_rhi_bindings_destroy(
        mesh->rhi, mesh->material_bindings_cache[i].bindings);
  }
  mesh->material_bindings_cache_count = 0;
  ldk_rhi_bindings_destroy(mesh->rhi, mesh->bindings);
  mesh->bindings = next_mesh.bindings;
  mesh->shadow_texture = next_mesh.shadow_texture;
  mesh->shadow_sampler = next_mesh.shadow_sampler;
  s_renderer_debug_source_release(renderer, renderer->shadow_pass.depth_texture);
  s_renderer_shadow_pass_terminate(&renderer->shadow_pass);
  renderer->shadow_pass = replacement;
  return true;
}

bool ldk_renderer_initialize(
    LDKRenderer* renderer, LDKRendererConfig const* config)
{
  if (renderer == NULL || config == NULL || config->rhi == NULL ||
      config->game_width == 0 || config->game_height == 0 ||
      (config->presentation_filter != LDK_PRESENTATION_FILTER_LINEAR &&
          config->presentation_filter != LDK_PRESENTATION_FILTER_NEAREST))
  {
    return false;
  }

  memset(renderer, 0, sizeof(*renderer));
  renderer->rhi = config->rhi;
  renderer->game_width = config->game_width;
  renderer->game_height = config->game_height;
  renderer->present_game = config->present_game;
  renderer->presentation_filter = config->presentation_filter;
  renderer->ambient_light.sky_color = 0xc4dcffffu;
  renderer->ambient_light.ground_color = 0x786c60ffu;
  renderer->ambient_light.intensity = 0.3f;
  renderer->fog.enabled = false;
  renderer->fog.color = 0xb0c4d8ffu;
  renderer->fog.density = 0.01f;
  renderer->fog.start = 10.0f;
  renderer->animation_start_ticks = ldk_os_time_ticks_get();

  if (!s_renderer_shadow_pass_initialize(&renderer->shadow_pass, config->rhi,
          config->shadow_map_resolution ? config->shadow_map_resolution : 2048u,
          config->shadow_distance != 0.0f ? config->shadow_distance : 60.0f))
  {
    ldk_renderer_terminate(renderer);
    return false;
  }

  if (!s_renderer_mesh_pass_initialize(
          &renderer->mesh_pass, config, &renderer->shadow_pass))
  {
    ldk_renderer_terminate(renderer);
    return false;
  }

  if (!s_renderer_grid_pass_initialize(&renderer->grid_pass, config))
  {
    ldk_renderer_terminate(renderer);
    return false;
  }

  if (!s_renderer_skybox_pass_initialize(&renderer->skybox_pass, config))
  {
    ldk_renderer_terminate(renderer);
    return false;
  }

  if (!s_renderer_blur_pass_initialize(&renderer->blur_pass, config))
  {
    ldk_renderer_terminate(renderer);
    return false;
  }

  if (!s_renderer_post_process_pass_initialize(
          &renderer->post_process_pass, config))
  {
    ldk_renderer_terminate(renderer);
    return false;
  }

  if (!s_renderer_text_pass_initialize(&renderer->text_pass, config))
  {
    ldk_renderer_terminate(renderer);
    return false;
  }

  if (!s_renderer_ui_pass_initialize(&renderer->ui_pass, config))
  {
    ldk_renderer_terminate(renderer);
    return false;
  }

  renderer->is_initialized = true;

  LDKRendererMaterialDesc default_material_desc = {0};
  default_material_desc.type = LDK_MATERIAL_TYPE_VERTEX_COLOR;
  default_material_desc.texture = ldk_renderer_texture_null();
  default_material_desc.normal_map = ldk_renderer_texture_null();
  default_material_desc.specular_map = ldk_renderer_texture_null();
  default_material_desc.color = 0xffffffffu;
  default_material_desc.alpha_mode = LDK_MATERIAL_ALPHA_MODE_OPAQUE;
  default_material_desc.alpha_cutoff = 0.5f;
  default_material_desc.specular = 0.0f;
  default_material_desc.shininess = 32.0f;
  default_material_desc.emission = 0.0f;
  renderer->default_material =
      ldk_renderer_material_create(renderer, &default_material_desc);
  if (!ldk_renderer_material_is_valid(
          renderer, renderer->default_material))
  {
    ldk_renderer_terminate(renderer);
    return false;
  }

  return true;
}

bool ldk_renderer_game_resolution_set(
    LDKRenderer* renderer, u32 width, u32 height)
{
  if (renderer == NULL || !renderer->is_initialized ||
      width == 0 || height == 0)
  {
    return false;
  }

  if (renderer->game_width == width && renderer->game_height == height)
  {
    return true;
  }

  for (u32 i = 0; i < renderer->view_count; i++)
  {
    LDKRendererView* view = &renderer->views[i];
    if (view->extent_override)
    {
      continue;
    }

    s_renderer_post_process_view_destroy(renderer, view);
    s_renderer_target_destroy(renderer, &view->target);
    s_renderer_target_destroy(renderer, &view->overlay_target);
    view->width = width;
    view->height = height;
  }

  renderer->game_width = width;
  renderer->game_height = height;
  return true;
}

bool ldk_renderer_presentation_filter_set(
    LDKRenderer* renderer, LDKPresentationFilter filter)
{
  if (renderer == NULL || !renderer->is_initialized ||
      (filter != LDK_PRESENTATION_FILTER_LINEAR &&
          filter != LDK_PRESENTATION_FILTER_NEAREST))
  {
    return false;
  }
  renderer->presentation_filter = filter;
  return true;
}

void ldk_renderer_terminate(LDKRenderer* renderer)
{
  if (renderer == NULL)
  {
    return;
  }

  s_renderer_destroy_views(renderer);
  ldki_renderer_destroy_font_page_cache(renderer);
  LDK_RENDERER_FREE(renderer->submitted_texts);
  LDK_RENDERER_FREE(renderer->submitted_text_indices);
  LDK_RENDERER_FREE(renderer->submitted_text_vertices);
  ldki_renderer_destroy_material_resources(renderer);
  if (renderer->rhi)
  {
    ldk_rhi_bindings_destroy(renderer->rhi, renderer->environment_bindings);
  }
  ldki_renderer_destroy_skybox_resources(renderer);
  ldki_renderer_destroy_texture_resources(renderer);
  ldki_renderer_destroy_instance_set_resources(renderer);
  ldki_renderer_destroy_mesh_resources(renderer);
  LDK_RENDERER_FREE(renderer->submitted_water);
  s_renderer_water_pass_terminate(&renderer->water_pass);
  s_renderer_debug_pass_destroy(renderer);
  s_renderer_post_process_pass_terminate(&renderer->post_process_pass);
  s_renderer_blur_pass_terminate(&renderer->blur_pass);
  s_renderer_ui_pass_terminate(&renderer->ui_pass);
  s_renderer_text_pass_terminate(&renderer->text_pass);
  s_renderer_skybox_pass_terminate(&renderer->skybox_pass);
  s_renderer_grid_pass_terminate(&renderer->grid_pass);
  s_renderer_mesh_pass_terminate(&renderer->mesh_pass);
  s_renderer_shadow_pass_terminate(&renderer->shadow_pass);
  ldki_renderer_destroy_material_samplers(renderer);
  memset(renderer, 0, sizeof(*renderer));
}

void ldk_renderer_render_frame(
    LDKRenderer* renderer, LDKRendererFrameDesc const* desc)
{
  ldki_renderer_render_frame_with_scene_view(renderer, desc, LDK_RENDERER_VIEW_INVALID);
}

static bool s_scene_view_needed(const LDKUIRenderData* ui, const LDKRendererView* view)
{
  if (view->debug_target_id || view->separate_overlay)
    return true;
  if (!ui || !ui->commands)
    return false;
  LDKRHITexture output = s_renderer_view_output_texture(view);
  if (!output)
    return false;
  for (u32 i = 0; i < ui->command_count; ++i)
  {
    const LDKUIDrawCmd* cmd = &ui->commands[i];
    if (cmd->index_count && (LDKRHITexture)cmd->texture == output)
      return true;
  }
  return false;
}

void ldki_renderer_render_frame_with_scene_view(
    LDKRenderer* renderer, LDKRendererFrameDesc const* desc,
    LDKRendererViewId scene_view)
{
  if (renderer == NULL || !renderer->is_initialized || desc == NULL ||
      renderer->rhi == NULL)
  {
    return;
  }

  u64 frame_start_ticks = ldk_os_time_ticks_get();
  renderer->animation_time_seconds = (float)
      ldk_os_time_ticks_interval_get_seconds(
          renderer->animation_start_ticks, frame_start_ticks);

  memset(&renderer->current_frame_stats, 0,
      sizeof(renderer->current_frame_stats));
  renderer->current_frame_stats.mesh_submit_count =
      renderer->submitted_mesh_count + renderer->submitted_water_count;

  ldk_rhi_frame_begin(renderer->rhi);

  LDKRendererView* game_view =
      s_renderer_view_find(renderer, renderer->game_view);
  bool rendered_game = false;

  for (u32 i = 0; i < renderer->view_count; i++)
  {
    LDKRendererView* view = &renderer->views[i];
    if (!view->submitted)
      continue;
    /* The dock has now built this frame's UI. Keep submitted set so
     * finish_views retains the targets and requested extent while hidden. */
    if (scene_view != LDK_RENDERER_VIEW_INVALID && view->id == scene_view &&
        view != game_view && !s_scene_view_needed(renderer->submitted_ui, view) &&
        !s_scene_view_needed(renderer->submitted_game_ui, view))
    {
      LDK_PROFILE_COUNTER_ADD("Hidden Scene views skipped", 1);
      continue;
    }
    if (view == game_view)
    {
      LDK_PROFILE_BEGIN("Render Game View");
      LDK_PROFILE_COUNTER_SET("Game width", view->width);
      LDK_PROFILE_COUNTER_SET("Game height", view->height);
    }
    else
    {
      LDK_PROFILE_BEGIN("Render Non-Game View");
      LDK_PROFILE_COUNTER_SET("Non-game width", view->width);
      LDK_PROFILE_COUNTER_SET("Non-game height", view->height);
    }
    if (view == game_view)
      LDKI_GPU_MARK(renderer->rhi, GAME, false);
    else
      LDKI_GPU_MARK(renderer->rhi, OTHER, false);
    bool direct = false;
    bool rendered = s_renderer_view_pass(renderer, view, desc, &direct);
    if (rendered && direct)
      s_renderer_ssao_destroy(renderer, view);
    if (rendered && !direct)
    {
      LDK_PROFILE_BEGIN("Post Processing");
      LDKI_GPU_MARK(renderer->rhi, POST, false);
      bool post_ok = s_renderer_post_process_draw(renderer, view);
      LDKI_GPU_MARK(renderer->rhi, POST, true);
      LDK_PROFILE_END();
      if (!post_ok)
        view->post_processing.enabled = false;
    }
    s_renderer_debug_finish(renderer, view);
    if (view == game_view)
      LDKI_GPU_MARK(renderer->rhi, GAME, true);
    else
      LDKI_GPU_MARK(renderer->rhi, OTHER, true);
    LDK_PROFILE_END();
    if (rendered)
    {
      LDKRendererFrameDomainStats* stats =
          s_renderer_frame_stats_for_view(renderer, view);
      stats->rendered_view_count += 1;
    }

    if (view == game_view)
    {
      rendered_game = rendered;
    }
  }
  if (rendered_game && renderer->submitted_game_ui != NULL)
  {
    LDKRHITexture game_texture = s_renderer_view_output_texture(game_view);
    if (game_texture != LDK_RHI_INVALID_RESOURCE)
    {
      LDKRendererFrameDesc game_ui_desc = {0};
      game_ui_desc.framebuffer_width = (i32)game_view->width;
      game_ui_desc.framebuffer_height = (i32)game_view->height;
      game_ui_desc.clear_color_enabled = false;

      LDK_PROFILE_BEGIN("Game UI Rendering");
      LDKI_GPU_MARK(renderer->rhi, GAME_UI, false);
      s_renderer_ui_pass_to_target(renderer, &renderer->ui_pass,
          &renderer->current_frame_stats.game, renderer->submitted_game_ui,
          game_texture, &game_ui_desc, false);
      LDKI_GPU_MARK(renderer->rhi, GAME_UI, true);
      LDK_PROFILE_END();
    }
  }

  bool presented_game = false;
  if (rendered_game && renderer->present_game)
  {
    LDK_PROFILE_BEGIN("Present Game");
    LDKI_GPU_MARK(renderer->rhi, PRESENT, false);
    s_renderer_present_view_pass(renderer, game_view, desc);
    LDKI_GPU_MARK(renderer->rhi, PRESENT, true);
    LDK_PROFILE_END();
    presented_game = true;
  }

  if (renderer->submitted_ui != NULL)
  {
    LDKRendererFrameDesc ui_desc = *desc;
    if (presented_game)
    {
      ui_desc.clear_color_enabled = false;
    }

    LDKRendererFrameDomainStats* ui_stats = renderer->present_game
        ? &renderer->current_frame_stats.game
        : &renderer->current_frame_stats.non_game;
    LDK_PROFILE_BEGIN("Window UI Rendering");
    LDKI_GPU_MARK(renderer->rhi, UI, false);
    s_renderer_ui_pass(renderer, &renderer->ui_pass, ui_stats,
        renderer->submitted_ui, &ui_desc, false);
    LDKI_GPU_MARK(renderer->rhi, UI, true);
    LDK_PROFILE_END();
  }

  LDK_PROFILE_COUNTER_SET("Non-game views rendered", renderer->current_frame_stats.non_game.rendered_view_count);
  LDK_PROFILE_COUNTER_SET("Non-game UI draws", renderer->current_frame_stats.non_game.ui_draw_call_count);
  ldk_rhi_frame_end(renderer->rhi);
  renderer->current_frame_stats.rhi =
      ldk_rhi_last_frame_stats_get(renderer->rhi);

  renderer->submitted_mesh_count = 0;
  renderer->submitted_instance_count = 0;
  renderer->submitted_water_count = 0;
  renderer->submitted_line_count = 0;
  renderer->submitted_wireframe_count = 0;
  renderer->submitted_text_vertex_count = 0;
  renderer->submitted_text_index_count = 0;
  renderer->submitted_text_count = 0;
  renderer->submitted_light_count = 0;
  renderer->submitted_ui = NULL;
  renderer->submitted_game_ui = NULL;
  s_renderer_finish_views(renderer, rendered_game);

  u64 frame_end_ticks = ldk_os_time_ticks_get();
  renderer->current_frame_stats.cpu_time_ms =
      ldk_os_time_ticks_interval_get_milliseconds(
          frame_start_ticks, frame_end_ticks);
  s_renderer_frame_stats_finalize(&renderer->current_frame_stats);
  renderer->last_frame_stats = renderer->current_frame_stats;
}

LDKRendererFrameStats ldk_renderer_last_frame_stats_get(
    LDKRenderer const* renderer)
{
  if (renderer == NULL)
  {
    return (LDKRendererFrameStats){0};
  }

  return renderer->last_frame_stats;
}

LDKUITextureHandle ldk_renderer_game_texture_get(
    LDKRenderer const* renderer)
{
  if (renderer == NULL)
  {
    return (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE;
  }

  return ldk_renderer_view_texture_get(renderer, renderer->game_view);
}

LDKImage* ldk_renderer_game_image_capture(LDKRenderer* renderer)
{
  if (!renderer || !renderer->last_frame_stats.game.rendered_view_count)
    return NULL;

  const LDKRendererView* view =
      s_renderer_view_find_const(renderer, renderer->last_rendered_game_view);
  if (!view || view->submitted || !view->width || !view->height ||
      view->height > SIZE_MAX / 4u / view->width)
    return NULL;

  LDKRHITexture texture = s_renderer_view_output_texture(view);
  size_t stride = (size_t)view->width * 4u;
  size_t size = stride * view->height;
  u8* pixels = malloc(size);
  if (!pixels)
    return NULL;
  if (!ldk_rhi_texture_read_rgba8(renderer->rhi, texture,
          view->width, view->height, pixels, size))
  {
    free(pixels);
    return NULL;
  }

  /* The Game View displays the GL texture with vertically flipped UVs. */
  if (ldk_renderer_view_texture_uv_get(renderer).h < 0.0f)
  {
    for (u32 y = 0; y < view->height / 2u; ++y)
    {
      u8* top = pixels + (size_t)y * stride;
      u8* bottom = pixels + (size_t)(view->height - 1u - y) * stride;
      for (size_t x = 0; x < stride; ++x)
      {
        u8 temp = top[x];
        top[x] = bottom[x];
        bottom[x] = temp;
      }
    }
  }
  /* Screenshots are opaque, irrespective of game compositing alpha. */
  for (size_t i = 3; i < size; i += 4)
    pixels[i] = 255;

  LDKImage* image = ldk_image_create(view->width, view->height, pixels);
  free(pixels);
  return image;
}

LDKUITextureHandle ldk_renderer_view_texture_get(
    LDKRenderer const* renderer, LDKRendererViewId view_id)
{
  LDKRendererView const* view = s_renderer_view_find_const(renderer, view_id);

  if (view == NULL || !view->submitted)
  {
    return (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE;
  }

  LDKRHITexture texture = s_renderer_view_output_texture(view);
  if (texture == LDK_RHI_INVALID_RESOURCE)
  {
    return (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE;
  }

  return (LDKUITextureHandle)texture;
}

LDKUITextureHandle ldk_renderer_view_debug_texture_request(
    LDKRenderer* renderer, LDKRendererViewId view_id,
    LDKRendererDebugTargetId id, float range_min, float range_max)
{
  LDKRendererView* view = s_renderer_view_find(renderer, view_id);
  if (id == S_DEBUG_FINAL)
  {
    if (view)
      view->debug_target_id = S_DEBUG_FINAL;
    return ldk_renderer_view_texture_get(renderer, view_id);
  }
  const LDKRendererDebugTarget* target = s_renderer_debug_target_find(id);
  if (!target || !view || !view->submitted || !view->width || !view->height ||
      !s_renderer_debug_pass_ensure(renderer) ||
      !s_renderer_debug_display_ensure(renderer, view))
    return (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE;
  if (!isfinite(range_min) || !isfinite(range_max) || range_min < 0.0f ||
      range_max <= range_min || (target->range_limit > 0.0f &&
          range_max > target->range_limit))
  {
    range_min = 0.0f;
    range_max = target->default_max;
  }
  view->debug_min = range_min;
  view->debug_max = range_max > range_min ? range_max : range_min + 1.0f;
  view->debug_target_id = id;
  view->debug_captured = false;
  return (LDKUITextureHandle)view->debug_display_texture;
}

LDKRendererDebugStatus ldk_renderer_view_debug_status_get(
    const LDKRenderer* renderer, LDKRendererViewId view_id,
    LDKRendererDebugTargetId id)
{
  const LDKRendererView* view = s_renderer_view_find_const(renderer, view_id);
  if (!view || view->debug_last_target_id != id)
    return LDK_RENDERER_DEBUG_PENDING;
  return id == S_DEBUG_FINAL ? LDK_RENDERER_DEBUG_READY : view->debug_last_status;
}

LDKUIRect ldk_renderer_view_texture_uv_get(LDKRenderer const* renderer)
{
  (void)renderer;

  return (LDKUIRect){0.0f, 1.0f, 1.0f, -1.0f};
}

LDKUITextureHandle ldk_renderer_view_overlay_texture_request(
    LDKRenderer* renderer, LDKRendererViewId view_id)
{
  LDKRendererView* view = s_renderer_view_find(renderer, view_id);
  if (!view || !view->submitted || view->width == 0 || view->height == 0 ||
      !s_renderer_target_ensure(renderer, &view->overlay_target,
          (i32)view->width, (i32)view->height,
          LDK_RHI_FORMAT_RGBA8_UNORM))
    return (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE;
  if (!s_renderer_overlay_display_ensure(renderer, view))
  {
    return (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE;
  }
  view->separate_overlay = true;
  return (LDKUITextureHandle)view->overlay_display_texture;
}

static bool s_renderer_view_frustum_update(LDKRendererView *view)
{
  Mat4 matrix;
  Vec4 planes[6];

  if (view == NULL)
  {
    return false;
  }

  matrix = mat4_mul(view->projection, view->view);
  planes[0] = vec4_make(matrix.m[3] + matrix.m[0],
      matrix.m[7] + matrix.m[4], matrix.m[11] + matrix.m[8],
      matrix.m[15] + matrix.m[12]);
  planes[1] = vec4_make(matrix.m[3] - matrix.m[0],
      matrix.m[7] - matrix.m[4], matrix.m[11] - matrix.m[8],
      matrix.m[15] - matrix.m[12]);
  planes[2] = vec4_make(matrix.m[3] + matrix.m[1],
      matrix.m[7] + matrix.m[5], matrix.m[11] + matrix.m[9],
      matrix.m[15] + matrix.m[13]);
  planes[3] = vec4_make(matrix.m[3] - matrix.m[1],
      matrix.m[7] - matrix.m[5], matrix.m[11] - matrix.m[9],
      matrix.m[15] - matrix.m[13]);
  planes[4] = vec4_make(matrix.m[3] + matrix.m[2],
      matrix.m[7] + matrix.m[6], matrix.m[11] + matrix.m[10],
      matrix.m[15] + matrix.m[14]);
  planes[5] = vec4_make(matrix.m[3] - matrix.m[2],
      matrix.m[7] - matrix.m[6], matrix.m[11] - matrix.m[10],
      matrix.m[15] - matrix.m[14]);

  for (u32 i = 0u; i < 6u; ++i)
  {
    float length = sqrtf(planes[i].x * planes[i].x +
        planes[i].y * planes[i].y + planes[i].z * planes[i].z);

    if (!isfinite(length) || length <= STDXM_EPS ||
        !isfinite(planes[i].w))
    {
      return false;
    }

    view->frustum_planes[i] = vec4_make(planes[i].x / length,
        planes[i].y / length, planes[i].z / length,
        planes[i].w / length);
  }
  return true;
}

static bool s_renderer_view_bounds_visible(
    const LDKRendererView *view, Vec3 center, Vec3 extents)
{
  if (view == NULL || !view->frustum_valid)
  {
    return true;
  }

  for (u32 i = 0u; i < 6u; ++i)
  {
    const Vec4 plane = view->frustum_planes[i];
    float distance = plane.x * center.x + plane.y * center.y +
        plane.z * center.z + plane.w;
    float radius = fabsf(plane.x) * extents.x +
        fabsf(plane.y) * extents.y + fabsf(plane.z) * extents.z;

    if (distance + radius < 0.0f)
    {
      return false;
    }
  }
  return true;
}

bool ldk_renderer_view_share_game_culling(
    LDKRenderer *renderer, LDKRendererViewId view_id)
{
  if (!renderer || !renderer->is_initialized)
    return false;
  if (view_id == LDK_RENDERER_VIEW_INVALID)
  {
    renderer->shared_game_culling_view = LDK_RENDERER_VIEW_INVALID;
    return true;
  }
  const LDKRendererView *source =
      s_renderer_view_find_const(renderer, renderer->game_view);
  const LDKRendererView *destination =
      s_renderer_view_find_const(renderer, view_id);
  if (!source || !source->submitted || !destination ||
      !destination->submitted || source == destination)
    return false;

  renderer->shared_game_culling_view = view_id;
  return true;
}

LDKRendererViewId ldk_renderer_view_culling_source_get(
    const LDKRenderer *renderer, LDKRendererViewId view_id)
{
  if (renderer && view_id != LDK_RENDERER_VIEW_INVALID &&
      view_id != LDK_RENDERER_VIEW_ALL &&
      view_id == renderer->shared_game_culling_view)
  {
    const LDKRendererView *source =
        s_renderer_view_find_const(renderer, renderer->game_view);
    const LDKRendererView *destination =
        s_renderer_view_find_const(renderer, view_id);
    if (source && source->submitted && destination && destination->submitted)
      return source->id;
  }
  return view_id;
}

bool ldk_renderer_view_bounds_visible(const LDKRenderer *renderer,
    LDKRendererViewId view_id, Vec3 bounds_min, Vec3 bounds_max)
{
  Vec3 center;
  Vec3 extents;

  if (renderer == NULL ||
      !isfinite(bounds_min.x) || !isfinite(bounds_min.y) ||
      !isfinite(bounds_min.z) || !isfinite(bounds_max.x) ||
      !isfinite(bounds_max.y) || !isfinite(bounds_max.z) ||
      bounds_min.x > bounds_max.x || bounds_min.y > bounds_max.y ||
      bounds_min.z > bounds_max.z)
  {
    return true;
  }

  center = vec3_mul(vec3_add(bounds_min, bounds_max), 0.5f);
  extents = vec3_mul(vec3_sub(bounds_max, bounds_min), 0.5f);

  if (view_id == LDK_RENDERER_VIEW_ALL)
  {
    bool found = false;
    /* If both views are active, the game frustum represents the shared
     * destination too. Do not widen the union with its rendering frustum. */
    const LDKRendererViewId shared = renderer->shared_game_culling_view;
    const bool sharing = shared != LDK_RENDERER_VIEW_INVALID &&
        ldk_renderer_view_culling_source_get(renderer, shared) != shared;

    for (u32 i = 0u; i < renderer->view_count; ++i)
    {
      const LDKRendererView *view = &renderer->views[i];

      if (!view->submitted)
      {
        continue;
      }
      if (sharing && view->id == shared)
        continue;
      found = true;
      if (s_renderer_view_bounds_visible(view, center, extents))
      {
        return true;
      }
    }
    return !found;
  }

  view_id = ldk_renderer_view_culling_source_get(renderer, view_id);
  for (u32 i = 0u; i < renderer->view_count; ++i)
  {
    const LDKRendererView *view = &renderer->views[i];

    if (view->submitted && view->id == view_id)
    {
      return s_renderer_view_bounds_visible(view, center, extents);
    }
  }
  return true;
}

bool ldk_renderer_view_extent_set(LDKRenderer* renderer,
    LDKRendererViewId view_id, u32 width, u32 height)
{
  if (renderer == NULL || !renderer->is_initialized ||
      view_id == LDK_RENDERER_VIEW_INVALID ||
      view_id == LDK_RENDERER_VIEW_ALL || width == 0 || height == 0)
  {
    return false;
  }

  LDKRendererView* view = s_renderer_view_find(renderer, view_id);
  if (view == NULL)
  {
    return false;
  }

  view->requested_width = width;
  view->requested_height = height;
  view->extent_override = true;
  return true;
}

bool ldk_renderer_view_extent_get(LDKRenderer const* renderer,
    LDKRendererViewId view_id, u32* out_width, u32* out_height)
{
  if (renderer == NULL || !renderer->is_initialized ||
      view_id == LDK_RENDERER_VIEW_INVALID ||
      view_id == LDK_RENDERER_VIEW_ALL ||
      out_width == NULL || out_height == NULL ||
      renderer->game_width == 0 || renderer->game_height == 0)
  {
    return false;
  }

  LDKRendererView const* view = s_renderer_view_find_const(renderer, view_id);
  if (view != NULL && view->extent_override &&
      view->requested_width > 0 && view->requested_height > 0)
  {
    *out_width = view->requested_width;
    *out_height = view->requested_height;
  }
  else
  {
    *out_width = renderer->game_width;
    *out_height = renderer->game_height;
  }

  return true;
}

bool ldk_renderer_submit_view(LDKRenderer* renderer,
    LDKRendererViewId view_id, Mat4 view_matrix, Mat4 projection)
{
  if (renderer == NULL || !renderer->is_initialized ||
      view_id == LDK_RENDERER_VIEW_INVALID ||
      view_id == LDK_RENDERER_VIEW_ALL)
  {
    return false;
  }

  LDKRendererView* view = s_renderer_view_find(renderer, view_id);

  if (view == NULL)
  {
    if (renderer->view_count == renderer->view_capacity &&
        !s_renderer_grow_view_cache(renderer))
    {
      return false;
    }

    view = &renderer->views[renderer->view_count++];
    memset(view, 0, sizeof(*view));
    view->id = view_id;
  }

  u32 width = renderer->game_width;
  u32 height = renderer->game_height;
  if (view->extent_override &&
      view->requested_width > 0 && view->requested_height > 0)
  {
    width = view->requested_width;
    height = view->requested_height;
  }

  if (!s_renderer_view_extent_apply(renderer, view, width, height))
  {
    return false;
  }

  /* Keep editor view handles bound to the encoded display target. */
  if (renderer->post_process_pass.is_initialized &&
      !s_renderer_post_process_texture_ensure(renderer, view))
  {
    return false;
  }

  view->view = view_matrix;
  view->projection = projection;
  view->post_processing = (LDKRendererPostProcessing){0};
  view->occlusion_reveal = (LDKRendererOcclusionReveal){0};
  view->clear_color = 0;
  view->clear_color_set = false;
  view->frustum_valid = s_renderer_view_frustum_update(view);
  view->layer_mask = UINT16_MAX;
  view->submitted = true;
  return true;
}

bool ldk_renderer_view_layer_mask_set(LDKRenderer *renderer,
    LDKRendererViewId view_id, u16 layer_mask)
{
  if (!renderer || !renderer->is_initialized)
    return false;
  LDKRendererView *view = s_renderer_view_find(renderer, view_id);
  if (!view || !view->submitted)
    return false;
  view->layer_mask = layer_mask;
  return true;
}

bool ldk_renderer_view_occlusion_reveal_set(LDKRenderer *renderer,
    LDKRendererViewId view_id, const LDKRendererOcclusionReveal *reveal)
{
  if (!renderer || !renderer->is_initialized) return false;
  LDKRendererView *view = s_renderer_view_find(renderer, view_id);
  if (!view || !view->submitted) return false;
  if (!reveal || !reveal->enabled)
  {
    view->occlusion_reveal = (LDKRendererOcclusionReveal){0};
    return true;
  }
  if (!isfinite(reveal->position.x) || !isfinite(reveal->position.y) ||
      !isfinite(reveal->position.z) || !isfinite(reveal->radius) ||
      reveal->radius <= 0.0f || !isfinite(reveal->feather) ||
      reveal->feather < 0.0f || !isfinite(reveal->radius + reveal->feather))
  {
    return false;
  }
  view->occlusion_reveal = *reveal;
  return true;
}

bool ldk_renderer_view_clear_color_set(LDKRenderer* renderer,
    LDKRendererViewId view_id, rgba32 clear_color)
{
  if (renderer == NULL || !renderer->is_initialized ||
      view_id == LDK_RENDERER_VIEW_INVALID ||
      view_id == LDK_RENDERER_VIEW_ALL)
  {
    return false;
  }

  LDKRendererView* view = s_renderer_view_find(renderer, view_id);
  if (view == NULL || !view->submitted)
  {
    return false;
  }

  view->clear_color = clear_color;
  view->clear_color_set = true;
  return true;
}

bool ldk_renderer_game_view_set(
    LDKRenderer* renderer, LDKRendererViewId view_id)
{
  LDKRendererView* view = s_renderer_view_find(renderer, view_id);

  if (renderer == NULL || view == NULL || !view->submitted)
  {
    return false;
  }

  renderer->game_view = view_id;
  return true;
}

void ldk_renderer_submit_ui(
    LDKRenderer* renderer, LDKUIRenderData const* render_data)
{
  if (renderer == NULL || !renderer->is_initialized)
  {
    return;
  }

  renderer->submitted_ui = render_data;
}

void ldk_renderer_submit_game_ui(
    LDKRenderer* renderer, LDKUIRenderData const* render_data)
{
  if (renderer == NULL || !renderer->is_initialized)
  {
    return;
  }

  renderer->submitted_game_ui = render_data;
}

bool ldk_renderer_submit_skybox_to_view(LDKRenderer *renderer,
    LDKRendererViewId view_id, LDKResourceSkybox skybox)
{
  if (!renderer || !renderer->is_initialized ||
      view_id == LDK_RENDERER_VIEW_INVALID ||
      view_id == LDK_RENDERER_VIEW_ALL ||
      !ldk_renderer_skybox_is_valid(renderer, skybox))
  {
    return false;
  }

  LDKRendererView *view = s_renderer_view_find(renderer, view_id);
  if (!view || !view->submitted)
  {
    return false;
  }

  view->skybox = skybox;
  return true;
}

bool ldk_renderer_submit_grid_to_view(LDKRenderer* renderer,
    LDKRendererViewId view_id, Vec3 grid_center,
    float grid_extent, float grid_spacing)
{
  if (renderer == NULL || !renderer->is_initialized ||
      view_id == LDK_RENDERER_VIEW_INVALID ||
      view_id == LDK_RENDERER_VIEW_ALL ||
      grid_extent <= 0.0f || grid_spacing <= 0.0f)
  {
    return false;
  }

  LDKRendererView* view = s_renderer_view_find(renderer, view_id);
  if (view == NULL || !view->submitted)
  {
    return false;
  }

  view->grid_center = grid_center;
  view->grid_extent = grid_extent;
  view->grid_spacing = grid_spacing;
  view->grid_submitted = true;
  return true;
}
