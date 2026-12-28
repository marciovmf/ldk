#include <ldk_common.h>
#include <module/ldk_renderer.h>
#include <module/ldk_asset_manager.h>

#include <stdlib.h>
#include <string.h>

#include "ldk_renderer_private.h"

// ---------------------------------------------------------------------------
// Internal renderer resources: Mesh
// ---------------------------------------------------------------------------

LDKResourceMesh ldk_renderer_mesh_null(void)
{
  return LDK_RESOURCE_MESH_INVALID;
}

bool ldk_renderer_mesh_is_valid(LDKRenderer* renderer, LDKResourceMesh mesh)
{
  return ldki_renderer_mesh_get_resource(renderer, mesh) != NULL;
}

static bool s_renderer_grow_mesh_cache(LDKRenderer* renderer)
{
  u32 new_capacity =
      renderer->mesh_capacity == 0 ? 64 : renderer->mesh_capacity * 2;
  size_t new_size =
      (size_t)new_capacity * sizeof(LDKRendererMeshResource);
  LDKRendererMeshResource* new_meshes = renderer->meshes == NULL
      ? (LDKRendererMeshResource*)LDK_RENDERER_ALLOC(new_size)
      : (LDKRendererMeshResource*)LDK_RENDERER_REALLOC(
            renderer->meshes, new_size);

  if (new_meshes == NULL)
  {
    return false;
  }

  memset(new_meshes + renderer->mesh_capacity, 0,
      (size_t)(new_capacity - renderer->mesh_capacity) *
          sizeof(LDKRendererMeshResource));

  renderer->meshes = new_meshes;
  renderer->mesh_capacity = new_capacity;
  return true;
}

static bool s_renderer_mesh_desc_is_valid(
    LDKRendererMeshDesc const* desc)
{
  if (desc == NULL)
  {
    return false;
  }

  if (desc->vertices == NULL || desc->vertex_count == 0)
  {
    return false;
  }

  if (desc->indices == NULL || desc->index_count == 0)
  {
    return false;
  }

  if (desc->vertex_count > UINT32_MAX / (u32)sizeof(LDKMeshVertex) ||
      desc->index_count > UINT32_MAX / (u32)sizeof(u32))
  {
    return false;
  }

  return true;
}

static const LDKMeshVertex* s_renderer_mesh_upload_vertices_prepare(
    LDKRendererMeshDesc const* desc, LDKMeshVertex** out_owned)
{
  LDKMeshVertex* sanitized_vertices;
  size_t vertex_bytes;

  if (out_owned == NULL || desc == NULL)
  {
    return NULL;
  }

  *out_owned = NULL;
  if (desc->has_tangents)
  {
    return desc->vertices;
  }

  vertex_bytes = (size_t)desc->vertex_count * sizeof(LDKMeshVertex);
  sanitized_vertices = (LDKMeshVertex*)LDK_RENDERER_ALLOC(vertex_bytes);
  if (sanitized_vertices == NULL)
  {
    return NULL;
  }

  for (u32 i = 0; i < desc->vertex_count; ++i)
  {
    sanitized_vertices[i].position = desc->vertices[i].position;
    sanitized_vertices[i].normal = desc->vertices[i].normal;
    sanitized_vertices[i].uv = desc->vertices[i].uv;
    sanitized_vertices[i].color = desc->vertices[i].color;
    sanitized_vertices[i].tangent =
        vec4_make(0.0f, 0.0f, 0.0f, 0.0f);
  }

  *out_owned = sanitized_vertices;
  return sanitized_vertices;
}

static bool s_renderer_mesh_resource_create_buffers(LDKRenderer* renderer,
    LDKRendererMeshResource* resource, LDKRendererMeshDesc const* desc)
{
  LDKMeshVertex* owned_vertices = NULL;
  const LDKMeshVertex* upload_vertices =
      s_renderer_mesh_upload_vertices_prepare(desc, &owned_vertices);
  if (upload_vertices == NULL)
  {
    return false;
  }

  LDKRHIBufferDesc vertex_desc = {0};
  ldk_rhi_buffer_desc_defaults(&vertex_desc);
  vertex_desc.size =
      desc->vertex_count * (u32)sizeof(LDKMeshVertex);
  vertex_desc.usage =
      LDK_RHI_BUFFER_USAGE_VERTEX | LDK_RHI_BUFFER_USAGE_TRANSFER_DST;
  vertex_desc.memory_usage = LDK_RHI_MEMORY_USAGE_GPU;
  vertex_desc.initial_data = upload_vertices;

  resource->vertex_buffer =
      ldk_rhi_buffer_create(renderer->rhi, &vertex_desc);
  LDK_RENDERER_FREE(owned_vertices);
  if (resource->vertex_buffer == LDK_RHI_INVALID_RESOURCE)
  {
    return false;
  }

  LDKRHIBufferDesc index_desc = {0};
  ldk_rhi_buffer_desc_defaults(&index_desc);
  index_desc.size = desc->index_count * (u32)sizeof(u32);
  index_desc.usage =
      LDK_RHI_BUFFER_USAGE_INDEX | LDK_RHI_BUFFER_USAGE_TRANSFER_DST;
  index_desc.memory_usage = LDK_RHI_MEMORY_USAGE_GPU;
  index_desc.initial_data = desc->indices;

  resource->index_buffer =
      ldk_rhi_buffer_create(renderer->rhi, &index_desc);
  if (resource->index_buffer == LDK_RHI_INVALID_RESOURCE)
  {
    ldk_rhi_buffer_destroy(renderer->rhi, resource->vertex_buffer);
    resource->vertex_buffer = LDK_RHI_INVALID_RESOURCE;
    return false;
  }

  resource->vertex_count = desc->vertex_count;
  resource->index_count = desc->index_count;
  resource->vertex_capacity = desc->vertex_count;
  resource->index_capacity = desc->index_count;
  return true;
}

LDKResourceMesh ldk_renderer_mesh_create(
    LDKRenderer* renderer, LDKRendererMeshDesc const* desc)
{
  LDKResourceMesh invalid = ldk_renderer_mesh_null();

  if (renderer == NULL || !renderer->is_initialized ||
      !s_renderer_mesh_desc_is_valid(desc))
  {
    return invalid;
  }

  if (renderer->mesh_count == renderer->mesh_capacity)
  {
    if (!s_renderer_grow_mesh_cache(renderer))
    {
      return invalid;
    }
  }

  u32 index = renderer->mesh_count;
  LDKRendererMeshResource* resource = &renderer->meshes[index];
  memset(resource, 0, sizeof(*resource));

  if (!s_renderer_mesh_resource_create_buffers(renderer, resource, desc))
  {
    memset(resource, 0, sizeof(*resource));
    return invalid;
  }

  resource->alive = true;
  resource->ref_count = 1;
  renderer->mesh_count += 1;

  LDKResourceMesh mesh = {0};
  mesh.id = (LDKRHIResource)(index + 1u);
  return mesh;
}

LDKResourceMesh ldk_renderer_mesh_asset_acquire(LDKRenderer *renderer,
    LDKAssetMesh asset, u32 mesh_index, const LDKRendererMeshDesc *desc)
{
  if (!renderer || x_handle_is_null(asset.h) ||
      !s_renderer_mesh_desc_is_valid(desc))
    return ldk_renderer_mesh_null();
  for (u32 i = 0; i < renderer->mesh_count; ++i)
  {
    LDKRendererMeshResource *resource = &renderer->meshes[i];
    if (resource->alive && resource->shared_asset_mesh &&
        resource->ref_count < UINT32_MAX &&
        resource->source_asset.h.index == asset.h.index &&
        resource->source_asset.h.version == asset.h.version &&
        resource->source_mesh_index == mesh_index)
    {
      ++resource->ref_count;
      LDKResourceMesh mesh = {0};
      mesh.id = (LDKRHIResource)(i + 1u);
      return mesh;
    }
  }
  LDKResourceMesh mesh = ldk_renderer_mesh_create(renderer, desc);
  LDKRendererMeshResource *resource =
      ldki_renderer_mesh_get_resource(renderer, mesh);
  if (resource)
  {
    resource->source_asset = asset;
    resource->source_mesh_index = mesh_index;
    resource->shared_asset_mesh = true;
  }
  return mesh;
}

/* Allocate both buffers before swapping a live shared resource. */
static bool s_renderer_mesh_replace_buffers(LDKRenderer *renderer,
    LDKRendererMeshResource *resource, const LDKRendererMeshDesc *desc)
{
  LDKRendererMeshResource replacement = {0};
  if (!s_renderer_mesh_resource_create_buffers(renderer, &replacement, desc))
  {
    return false;
  }

  LDKRHIBuffer old_vertex_buffer = resource->vertex_buffer;
  LDKRHIBuffer old_index_buffer = resource->index_buffer;
  replacement.alive = resource->alive;
  replacement.ref_count = resource->ref_count;
  replacement.shared_asset_mesh = resource->shared_asset_mesh;
  replacement.source_asset = resource->source_asset;
  replacement.source_mesh_index = resource->source_mesh_index;
  *resource = replacement;

  ldk_rhi_buffer_destroy(renderer->rhi, old_vertex_buffer);
  ldk_rhi_buffer_destroy(renderer->rhi, old_index_buffer);
  return true;
}

bool ldk_renderer_mesh_update(LDKRenderer* renderer, LDKResourceMesh mesh,
    LDKRendererMeshDesc const* desc)
{
  LDKRendererMeshResource* resource;
  LDKMeshVertex* owned_vertices = NULL;
  const LDKMeshVertex* upload_vertices;

  if (renderer == NULL || !renderer->is_initialized ||
      !s_renderer_mesh_desc_is_valid(desc))
  {
    return false;
  }

  resource = ldki_renderer_mesh_get_resource(renderer, mesh);
  if (resource == NULL)
  {
    return false;
  }

  /* Reuse the existing GPU objects while the new geometry fits. Procedural
   * meshes such as IslandTerrain rebuild frequently as their streamed tile
   * window moves; destroying and recreating both buffers for each rebuild is
   * unnecessary driver churn. */
  if (desc->vertex_count <= resource->vertex_capacity &&
      desc->index_count <= resource->index_capacity)
  {
    upload_vertices =
        s_renderer_mesh_upload_vertices_prepare(desc, &owned_vertices);
    if (upload_vertices == NULL)
    {
      return false;
    }

    bool vertex_updated = ldk_rhi_buffer_update(renderer->rhi,
        resource->vertex_buffer, 0,
        desc->vertex_count * (u32)sizeof(LDKMeshVertex),
        upload_vertices);
    LDK_RENDERER_FREE(owned_vertices);
    if (!vertex_updated ||
        !ldk_rhi_buffer_update(renderer->rhi, resource->index_buffer, 0,
            desc->index_count * (u32)sizeof(u32), desc->indices))
    {
      return false;
    }

    resource->vertex_count = desc->vertex_count;
    resource->index_count = desc->index_count;
    return true;
  }

  return s_renderer_mesh_replace_buffers(renderer, resource, desc);
}

bool ldk_renderer_mesh_asset_update(LDKRenderer *renderer, LDKAssetMesh asset,
    u32 mesh_index, const LDKRendererMeshDesc *desc)
{
  if (!renderer || x_handle_is_null(asset.h) || !s_renderer_mesh_desc_is_valid(desc))
    return false;
  LDKRendererMeshResource *match = NULL;
  for (u32 i = 0; i < renderer->mesh_count; ++i)
  {
    LDKRendererMeshResource *resource = &renderer->meshes[i];
    if (resource->alive && resource->shared_asset_mesh &&
        resource->source_asset.h.index == asset.h.index &&
        resource->source_asset.h.version == asset.h.version &&
        resource->source_mesh_index == mesh_index)
    {
      /* Do not partially update an ambiguous cache. */
      if (match) return false;
      match = resource;
    }
  }
  /* A not-yet-rendered asset will be uploaded lazily at first acquisition. */
  if (!match) return true;
  return renderer->is_initialized && renderer->rhi &&
      s_renderer_mesh_replace_buffers(renderer, match, desc);
}

void ldk_renderer_mesh_destroy(LDKRenderer* renderer, LDKResourceMesh mesh)
{
  if (renderer == NULL || renderer->rhi == NULL)
  {
    return;
  }

  LDKRendererMeshResource* resource =
      ldki_renderer_mesh_get_resource(renderer, mesh);
  if (resource == NULL)
  {
    return;
  }

  if (resource->ref_count > 1)
  {
    --resource->ref_count;
    return;
  }
  ldk_rhi_buffer_destroy(renderer->rhi, resource->vertex_buffer);
  ldk_rhi_buffer_destroy(renderer->rhi, resource->index_buffer);
  memset(resource, 0, sizeof(*resource));
}

void ldki_renderer_destroy_mesh_resources(LDKRenderer* renderer)
{
  if (renderer == NULL)
  {
    return;
  }

  if (renderer->rhi != NULL)
  {
    for (u32 i = 0; i < renderer->mesh_count; i++)
    {
      LDKResourceMesh mesh = {0};
      mesh.id = (LDKRHIResource)(i + 1u);
      renderer->meshes[i].ref_count = 1;
      ldk_renderer_mesh_destroy(renderer, mesh);
    }
  }

  LDK_RENDERER_FREE(renderer->meshes);
  renderer->meshes = NULL;
  renderer->mesh_count = 0;
  renderer->mesh_capacity = 0;

  LDK_RENDERER_FREE(renderer->submitted_lines);
  renderer->submitted_lines = NULL;
  renderer->submitted_line_count = 0;
  renderer->submitted_line_capacity = 0;
  renderer->line_mesh = ldk_renderer_mesh_null();

  LDK_RENDERER_FREE(renderer->submitted_wireframes);
  renderer->submitted_wireframes = NULL;
  renderer->submitted_wireframe_count = 0;
  renderer->submitted_wireframe_capacity = 0;

  LDK_RENDERER_FREE(renderer->submitted_lights);
  renderer->submitted_lights = NULL;
  renderer->submitted_light_count = 0;
  renderer->submitted_light_capacity = 0;

  LDK_RENDERER_FREE(renderer->submitted_instance_worlds);
  LDK_RENDERER_FREE(renderer->submitted_instance_colors);
  renderer->submitted_instance_worlds = NULL;
  renderer->submitted_instance_colors = NULL;
  renderer->submitted_instance_count = 0;
  renderer->submitted_instance_capacity = 0;

  LDK_RENDERER_FREE(renderer->submitted_meshes);
  renderer->submitted_meshes = NULL;
  renderer->submitted_mesh_count = 0;
  renderer->submitted_mesh_capacity = 0;

  LDK_RENDERER_FREE(renderer->mesh_sort_items);
  LDK_RENDERER_FREE(renderer->mesh_sort_scratch);
  LDK_RENDERER_FREE(renderer->mesh_sort_mesh_ids);
  LDK_RENDERER_FREE(renderer->mesh_sort_material_ids);
  renderer->mesh_sort_items = NULL;
  renderer->mesh_sort_scratch = NULL;
  renderer->mesh_sort_mesh_ids = NULL;
  renderer->mesh_sort_material_ids = NULL;
  renderer->mesh_sort_capacity = 0;
  renderer->mesh_sort_mesh_id_capacity = 0;
  renderer->mesh_sort_material_id_capacity = 0;
}

LDKResourceInstanceSet ldk_renderer_instance_set_null(void)
{
  return LDK_RESOURCE_INSTANCE_SET_INVALID;
}

bool ldk_renderer_instance_set_is_valid(
    LDKRenderer *renderer, LDKResourceInstanceSet instance_set)
{
  return ldki_renderer_instance_set_get_resource(renderer, instance_set) != NULL;
}

static bool s_renderer_grow_instance_set_cache(LDKRenderer *renderer)
{
  u32 capacity = renderer->instance_set_capacity == 0u
      ? 16u : renderer->instance_set_capacity * 2u;
  if (capacity <= renderer->instance_set_capacity ||
      capacity > UINT32_MAX / sizeof(LDKRendererInstanceSetResource))
  {
    return false;
  }

  size_t size = (size_t)capacity * sizeof(LDKRendererInstanceSetResource);
  LDKRendererInstanceSetResource *resources =
      (LDKRendererInstanceSetResource *)LDK_RENDERER_REALLOC(
          renderer->instance_sets, size);
  if (resources == NULL)
  {
    return false;
  }

  memset(resources + renderer->instance_set_capacity, 0,
      (size_t)(capacity - renderer->instance_set_capacity) *
          sizeof(*resources));
  renderer->instance_sets = resources;
  renderer->instance_set_capacity = capacity;
  return true;
}

static bool s_renderer_instance_matrices_are_valid(
    const Mat4 *instances, u32 instance_count)
{
  if (instances == NULL || instance_count == 0u ||
      instance_count > UINT32_MAX / sizeof(Mat4))
  {
    return false;
  }

  for (u32 i = 0u; i < instance_count; ++i)
  {
    for (u32 element = 0u; element < 16u; ++element)
    {
      if (!isfinite(instances[i].m[element]))
      {
        return false;
      }
    }
  }
  return true;
}

static bool s_renderer_instance_set_buffers_create(LDKRenderer *renderer,
    LDKRendererInstanceSetResource *resource, const Mat4 *instances,
    const u32 *instance_colors, u32 instance_count, u32 capacity)
{
  if (capacity < instance_count || capacity > UINT32_MAX / sizeof(Mat4) ||
      capacity > UINT32_MAX / sizeof(LDKRHIColor) ||
      capacity > UINT32_MAX / sizeof(Vec4))
  {
    return false;
  }

  LDKRHIColor *colors = (LDKRHIColor *)LDK_RENDERER_ALLOC(
      (size_t)capacity * sizeof(LDKRHIColor));
  if (colors == NULL)
  {
    return false;
  }
  for (u32 i = 0u; i < capacity; ++i)
  {
    colors[i] = ldki_renderer_color_from_rgba32(
        instance_colors && i < instance_count ? instance_colors[i] : 0xffffffffu);
  }

  LDKRHIBufferDesc desc = {0};
  ldk_rhi_buffer_desc_defaults(&desc);
  desc.size = capacity * (u32)sizeof(Mat4);
  desc.usage =
      LDK_RHI_BUFFER_USAGE_VERTEX | LDK_RHI_BUFFER_USAGE_TRANSFER_DST;
  desc.memory_usage = LDK_RHI_MEMORY_USAGE_CPU_TO_GPU;
  desc.stats_class = LDK_RHI_BUFFER_STATS_INSTANCE;
  LDKRHIBuffer transform_buffer =
      ldk_rhi_buffer_create(renderer->rhi, &desc);

  desc.size = capacity * (u32)sizeof(LDKRHIColor);
  desc.initial_data = colors;
  LDKRHIBuffer color_buffer = ldk_rhi_buffer_create(renderer->rhi, &desc);
  LDK_RENDERER_FREE(colors);

  if (transform_buffer == LDK_RHI_INVALID_RESOURCE ||
      color_buffer == LDK_RHI_INVALID_RESOURCE ||
      !ldk_rhi_buffer_update(renderer->rhi, transform_buffer, 0,
          instance_count * (u32)sizeof(Mat4), instances))
  {
    ldk_rhi_buffer_destroy(renderer->rhi, transform_buffer);
    ldk_rhi_buffer_destroy(renderer->rhi, color_buffer);
    return false;
  }

  ldk_rhi_buffer_destroy(renderer->rhi, resource->transform_buffer);
  ldk_rhi_buffer_destroy(renderer->rhi, resource->color_buffer);
  resource->transform_buffer = transform_buffer;
  resource->color_buffer = color_buffer;
  resource->instance_count = instance_count;
  resource->instance_capacity = capacity;
  return true;
}

LDKResourceInstanceSet ldk_renderer_instance_set_create_colored(
    LDKRenderer *renderer, const Mat4 *instances,
    const u32 *colors, u32 instance_count)
{
  LDKResourceInstanceSet invalid = ldk_renderer_instance_set_null();
  if (renderer == NULL || !renderer->is_initialized ||
      renderer->rhi->functions.draw_indexed_instanced == NULL ||
      !s_renderer_instance_matrices_are_valid(instances, instance_count))
  {
    return invalid;
  }

  if (renderer->instance_set_count == renderer->instance_set_capacity &&
      !s_renderer_grow_instance_set_cache(renderer))
  {
    return invalid;
  }

  u32 capacity = 256u;
  while (capacity < instance_count)
  {
    if (capacity > UINT32_MAX / 2u)
    {
      capacity = instance_count;
      break;
    }
    capacity *= 2u;
  }

  u32 index = renderer->instance_set_count;
  LDKRendererInstanceSetResource *resource = &renderer->instance_sets[index];
  memset(resource, 0, sizeof(*resource));
  if (!s_renderer_instance_set_buffers_create(
          renderer, resource, instances, colors, instance_count, capacity))
  {
    return invalid;
  }

  resource->alive = true;
  ++renderer->instance_set_count;
  LDKResourceInstanceSet result = {(LDKRHIResource)(index + 1u)};
  return result;
}

LDKResourceInstanceSet ldk_renderer_instance_set_create(
    LDKRenderer *renderer, const Mat4 *instances, u32 instance_count)
{
  return ldk_renderer_instance_set_create_colored(
      renderer, instances, NULL, instance_count);
}

bool ldk_renderer_instance_set_update_colored(LDKRenderer *renderer,
    LDKResourceInstanceSet instance_set, const Mat4 *instances,
    const u32 *colors, u32 instance_count)
{
  LDKRendererInstanceSetResource *resource =
      ldki_renderer_instance_set_get_resource(renderer, instance_set);
  if (resource == NULL)
  {
    return false;
  }
  if (instance_count == 0u)
  {
    resource->instance_count = 0u;
    return true;
  }
  if (!s_renderer_instance_matrices_are_valid(instances, instance_count))
  {
    return false;
  }

  if (instance_count > resource->instance_capacity)
  {
    u32 capacity = resource->instance_capacity;
    while (capacity < instance_count)
    {
      if (capacity > UINT32_MAX / 2u)
      {
        capacity = instance_count;
        break;
      }
      capacity *= 2u;
    }
    return s_renderer_instance_set_buffers_create(
        renderer, resource, instances, colors, instance_count, capacity);
  }

  if (!ldk_rhi_buffer_update(renderer->rhi, resource->transform_buffer, 0,
          instance_count * (u32)sizeof(Mat4), instances))
  {
    return false;
  }
  if (colors)
  {
    LDKRHIColor *converted = (LDKRHIColor *)LDK_RENDERER_ALLOC(
        (size_t)instance_count * sizeof(*converted));
    if (!converted)
    {
      return false;
    }
    for (u32 i = 0u; i < instance_count; ++i)
    {
      converted[i] = ldki_renderer_color_from_rgba32(colors[i]);
    }
    bool updated = ldk_rhi_buffer_update(renderer->rhi,
        resource->color_buffer, 0,
        instance_count * (u32)sizeof(*converted), converted);
    LDK_RENDERER_FREE(converted);
    if (!updated)
    {
      return false;
    }
  }
  else
  {
    LDKRHIColor *whites = (LDKRHIColor *)LDK_RENDERER_ALLOC(
        (size_t)instance_count * sizeof(*whites));
    if (!whites)
    {
      return false;
    }
    for (u32 i = 0u; i < instance_count; ++i)
    {
      whites[i] = ldki_renderer_color_from_rgba32(0xffffffffu);
    }
    bool updated = ldk_rhi_buffer_update(renderer->rhi,
        resource->color_buffer, 0,
        instance_count * (u32)sizeof(*whites), whites);
    LDK_RENDERER_FREE(whites);
    if (!updated)
    {
      return false;
    }
  }
  resource->instance_count = instance_count;
  return true;
}

bool ldk_renderer_instance_set_update_colored_range(LDKRenderer *renderer,
    LDKResourceInstanceSet instance_set, u32 first_instance,
    const Mat4 *instances, const u32 *colors, u32 instance_count)
{
  LDKRendererInstanceSetResource *resource =
      ldki_renderer_instance_set_get_resource(renderer, instance_set);
  if (!resource || first_instance > resource->instance_count ||
      instance_count > resource->instance_count - first_instance)
    return false;
  if (!instance_count) return true;
  if (resource->instance_count > UINT32_MAX / sizeof(Mat4) ||
      resource->instance_count > UINT32_MAX / sizeof(LDKRHIColor) ||
      !s_renderer_instance_matrices_are_valid(instances, instance_count))
    return false;

  /* Allocate/convert before the first GPU write. A backend failure between
   * the two writes is reported so the caller can invalidate the range. */
  LDKRHIColor *converted = LDK_RENDERER_ALLOC(
      (size_t)instance_count * sizeof(*converted));
  if (!converted) return false;
  for (u32 i = 0u; i < instance_count; ++i)
    converted[i] = ldki_renderer_color_from_rgba32(
        colors ? colors[i] : 0xffffffffu);
  const bool ok = ldk_rhi_buffer_update(renderer->rhi,
      resource->transform_buffer, first_instance * (u32)sizeof(Mat4),
      instance_count * (u32)sizeof(Mat4), instances) &&
      ldk_rhi_buffer_update(renderer->rhi, resource->color_buffer,
          first_instance * (u32)sizeof(LDKRHIColor),
          instance_count * (u32)sizeof(LDKRHIColor), converted);
  LDK_RENDERER_FREE(converted);
  return ok;
}

bool ldk_renderer_instance_set_update(LDKRenderer *renderer,
    LDKResourceInstanceSet instance_set, const Mat4 *instances,
    u32 instance_count)
{
  return ldk_renderer_instance_set_update_colored(
      renderer, instance_set, instances, NULL, instance_count);
}

void ldk_renderer_instance_set_destroy(
    LDKRenderer *renderer, LDKResourceInstanceSet instance_set)
{
  LDKRendererInstanceSetResource *resource =
      ldki_renderer_instance_set_get_resource(renderer, instance_set);
  if (resource == NULL || renderer->rhi == NULL)
  {
    return;
  }

  ldk_rhi_buffer_destroy(renderer->rhi, resource->transform_buffer);
  ldk_rhi_buffer_destroy(renderer->rhi, resource->color_buffer);
  memset(resource, 0, sizeof(*resource));
}

void ldki_renderer_destroy_instance_set_resources(LDKRenderer *renderer)
{
  if (renderer == NULL)
  {
    return;
  }

  for (u32 i = 0u; i < renderer->instance_set_count; ++i)
  {
    LDKResourceInstanceSet instance_set = {(LDKRHIResource)(i + 1u)};
    ldk_renderer_instance_set_destroy(renderer, instance_set);
  }
  LDK_RENDERER_FREE(renderer->instance_sets);
  renderer->instance_sets = NULL;
  renderer->instance_set_count = 0u;
  renderer->instance_set_capacity = 0u;
}

static bool s_renderer_grow_mesh_submit_queue(LDKRenderer* renderer)
{
  u32 new_capacity = renderer->submitted_mesh_capacity == 0
      ? 256
      : renderer->submitted_mesh_capacity * 2;
  size_t new_size =
      (size_t)new_capacity * sizeof(LDKRendererMeshSubmit);
  LDKRendererMeshSubmit* new_submits = renderer->submitted_meshes == NULL
      ? (LDKRendererMeshSubmit*)LDK_RENDERER_ALLOC(new_size)
      : (LDKRendererMeshSubmit*)LDK_RENDERER_REALLOC(
            renderer->submitted_meshes, new_size);

  if (new_submits == NULL)
  {
    return false;
  }

  renderer->submitted_meshes = new_submits;
  renderer->submitted_mesh_capacity = new_capacity;
  return true;
}

static bool s_renderer_submit_mesh(LDKRenderer* renderer,
    LDKRendererViewId view_id, LDKResourceMesh mesh,
    LDKResourceMaterial material, u32 first_index, u32 index_count,
    Mat4 world, u32 flags)
{
  if (renderer == NULL || !renderer->is_initialized ||
      (flags & ~(LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY |
                   LDK_RENDERER_MESH_SUBMIT_FLAG_CAST_SHADOWS |
                   LDK_RENDERER_MESH_SUBMIT_FLAG_BILLBOARD |
                   LDK_RENDERER_MESH_SUBMIT_FLAG_SCREEN_SPACE)) != 0 ||
      ((flags & LDK_RENDERER_MESH_SUBMIT_FLAG_SCREEN_SPACE) != 0 &&
       (flags & LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY) == 0))
  {
    return false;
  }

  LDKRendererMeshResource* resource =
      ldki_renderer_mesh_get_resource(renderer, mesh);
  if (resource == NULL || index_count == 0 ||
      first_index > resource->index_count ||
      index_count > resource->index_count - first_index)
  {
    return false;
  }

  LDKRendererMaterialResource* material_resource =
      ldki_renderer_material_get_resource(renderer, material);
  if (material_resource == NULL)
  {
    return false;
  }

  if (renderer->submitted_mesh_count == renderer->submitted_mesh_capacity)
  {
    if (!s_renderer_grow_mesh_submit_queue(renderer))
    {
      return false;
    }
  }

  LDKRendererMeshSubmit* submit =
      &renderer->submitted_meshes[renderer->submitted_mesh_count];
  submit->mesh = mesh;
  submit->material = material;
  submit->first_index = first_index;
  submit->index_count = index_count;
  submit->world = world;
  submit->view_id = view_id;
  submit->layer_mask = 0u;
  submit->flags = flags;
  submit->instance_offset = 0;
  submit->instance_count = 0;
  submit->instance_set = ldk_renderer_instance_set_null();
  submit->uv_rect = vec4_make(0.0f, 0.0f, 1.0f, 1.0f);
  renderer->submitted_mesh_count += 1;
  return true;
}

static bool s_renderer_instance_submit_storage_ensure(
    LDKRenderer *renderer, u32 count)
{
  if (count <= renderer->submitted_instance_capacity)
  {
    return true;
  }

  u32 capacity = renderer->submitted_instance_capacity;
  capacity = capacity <= UINT32_MAX / sizeof(Mat4) / 2u
      ? capacity * 2u : count;
  if (capacity < count)
  {
    capacity = count;
  }
  if (capacity == 0u)
  {
    capacity = count;
  }
  if (capacity < count || capacity > UINT32_MAX / sizeof(Mat4) ||
      capacity > UINT32_MAX / sizeof(LDKRHIColor))
  {
    return false;
  }

  Mat4 *worlds = LDK_RENDERER_ALLOC((size_t)capacity * sizeof(Mat4));
  LDKRHIColor *colors =
      LDK_RENDERER_ALLOC((size_t)capacity * sizeof(LDKRHIColor));
  if (!worlds || !colors)
  {
    LDK_RENDERER_FREE(worlds);
    LDK_RENDERER_FREE(colors);
    return false;
  }

  if (renderer->submitted_instance_count)
  {
    memcpy(worlds, renderer->submitted_instance_worlds,
        (size_t)renderer->submitted_instance_count * sizeof(Mat4));
    memcpy(colors, renderer->submitted_instance_colors,
        (size_t)renderer->submitted_instance_count * sizeof(LDKRHIColor));
  }

  LDK_RENDERER_FREE(renderer->submitted_instance_worlds);
  LDK_RENDERER_FREE(renderer->submitted_instance_colors);
  renderer->submitted_instance_worlds = worlds;
  renderer->submitted_instance_colors = colors;
  renderer->submitted_instance_capacity = capacity;
  return true;
}

bool ldk_renderer_submit_mesh_instances_colored(LDKRenderer *renderer,
    LDKRendererViewId view_id, LDKResourceMesh mesh,
    LDKResourceMaterial material, u32 first_index, u32 index_count,
    Mat4 parent_world, const Mat4 *instances, const u32 *instance_colors,
    u32 instance_count, u32 flags)
{
  if (!renderer || !renderer->is_initialized ||
      view_id == LDK_RENDERER_VIEW_INVALID ||
      (instance_count && !instances) ||
      instance_count > UINT32_MAX / sizeof(Mat4) ||
      renderer->submitted_instance_count >
          UINT32_MAX / sizeof(Mat4) - instance_count)
  {
    return false;
  }

  for (u32 i = 0; i < 16; ++i)
  {
    if (!isfinite(parent_world.m[i]))
    {
      return false;
    }
  }
  for (u32 i = 0; i < instance_count; ++i)
  {
    Mat4 world = mat4_mul(parent_world, instances[i]);
    for (u32 j = 0; j < 16; ++j)
    {
      if (!isfinite(world.m[j]))
      {
        return false;
      }
    }
  }

  // Validate and reserve one submit, then commit its instance payload.
  if (!s_renderer_submit_mesh(renderer, view_id, mesh, material,
          first_index, index_count, parent_world, flags))
  {
    return false;
  }
  LDKRendererMeshSubmit *submit =
      &renderer->submitted_meshes[--renderer->submitted_mesh_count];
  if (!instance_count)
  {
    return true;
  }

  u32 needed = renderer->submitted_instance_count + instance_count;
  if (!s_renderer_instance_submit_storage_ensure(renderer, needed))
  {
    return false;
  }

  submit->instance_offset = renderer->submitted_instance_count;
  submit->instance_count = instance_count;
  for (u32 i = 0; i < instance_count; ++i)
  {
    u32 index = submit->instance_offset + i;
    renderer->submitted_instance_worlds[index] =
        mat4_mul(parent_world, instances[i]);
    renderer->submitted_instance_colors[index] =
        ldki_renderer_color_from_rgba32(
            instance_colors ? instance_colors[i] : 0xffffffffu);
  }
  renderer->submitted_instance_count = needed;
  ++renderer->submitted_mesh_count;
  return true;
}

bool ldk_renderer_submit_mesh_instances(LDKRenderer *renderer,
    LDKRendererViewId view_id, LDKResourceMesh mesh,
    LDKResourceMaterial material, u32 first_index, u32 index_count,
    Mat4 parent_world, const Mat4 *instances, u32 instance_count, u32 flags)
{
  return ldk_renderer_submit_mesh_instances_colored(renderer, view_id, mesh,
      material, first_index, index_count, parent_world, instances, NULL,
      instance_count, flags);
}

bool ldk_renderer_submit_mesh_instance_set(LDKRenderer *renderer,
    LDKRendererViewId view_id, LDKResourceMesh mesh,
    LDKResourceMaterial material, u32 first_index, u32 index_count,
    LDKResourceInstanceSet instance_set, u32 flags)
{
  LDKRendererInstanceSetResource *resource =
      ldki_renderer_instance_set_get_resource(renderer, instance_set);
  if (resource == NULL || resource->instance_count == 0u ||
      view_id == LDK_RENDERER_VIEW_INVALID)
  {
    return false;
  }

  if (!s_renderer_submit_mesh(renderer, view_id, mesh, material, first_index,
          index_count, mat4_identity(), flags))
  {
    return false;
  }

  renderer->submitted_meshes[renderer->submitted_mesh_count - 1u]
      .instance_set = instance_set;
  return true;
}

bool ldk_renderer_submit_mesh_instance_set_range(LDKRenderer *renderer,
    LDKRendererViewId view_id, LDKResourceMesh mesh,
    LDKResourceMaterial material, u32 first_index, u32 index_count,
    LDKResourceInstanceSet instance_set, u32 first_instance,
    u32 instance_count, u32 flags)
{
  LDKRendererInstanceSetResource *resource =
      ldki_renderer_instance_set_get_resource(renderer, instance_set);
  LDKRendererMeshSubmit *submit;

  if (resource == NULL || instance_count == 0u ||
      first_instance > resource->instance_count ||
      instance_count > resource->instance_count - first_instance ||
      view_id == LDK_RENDERER_VIEW_INVALID)
  {
    return false;
  }

  if (!s_renderer_submit_mesh(renderer, view_id, mesh, material, first_index,
          index_count, mat4_identity(), flags))
  {
    return false;
  }

  submit = &renderer->submitted_meshes[renderer->submitted_mesh_count - 1u];
  submit->instance_offset = first_instance;
  submit->instance_count = instance_count;
  submit->instance_set = instance_set;
  return true;
}

bool ldk_renderer_submit_mesh(LDKRenderer *renderer, LDKResourceMesh mesh,
    LDKResourceMaterial material, Mat4 world)
{
  return ldk_renderer_submit_mesh_with_flags(renderer, mesh, material, world,
      LDK_RENDERER_MESH_SUBMIT_FLAG_CAST_SHADOWS);
}

bool ldk_renderer_submit_mesh_with_flags(LDKRenderer *renderer,
    LDKResourceMesh mesh, LDKResourceMaterial material, Mat4 world, u32 flags)
{
  LDKRendererMeshResource* resource =
      ldki_renderer_mesh_get_resource(renderer, mesh);
  if (resource == NULL)
  {
    return false;
  }

  return s_renderer_submit_mesh(renderer, LDK_RENDERER_VIEW_ALL, mesh, material,
      0, resource->index_count, world, flags);
}

bool ldk_renderer_submit_mesh_range(
    LDKRenderer* renderer, LDKResourceMesh mesh,
    LDKResourceMaterial material, u32 first_index,
    u32 index_count, Mat4 world)
{
  return s_renderer_submit_mesh(renderer, LDK_RENDERER_VIEW_ALL, mesh, material,
      first_index, index_count, world,
      LDK_RENDERER_MESH_SUBMIT_FLAG_CAST_SHADOWS);
}

bool ldk_renderer_submit_mesh_range_with_flags(LDKRenderer *renderer,
    LDKResourceMesh mesh, LDKResourceMaterial material, u32 first_index,
    u32 index_count, Mat4 world, u32 flags)
{
  return s_renderer_submit_mesh(renderer, LDK_RENDERER_VIEW_ALL, mesh, material,
      first_index, index_count, world, flags);
}

bool ldk_renderer_submit_mesh_to_view_with_flags(
    LDKRenderer *renderer, LDKRendererViewId view_id,
    LDKResourceMesh mesh, LDKResourceMaterial material, Mat4 world,
    u32 flags)
{
  if (view_id == LDK_RENDERER_VIEW_INVALID ||
      view_id == LDK_RENDERER_VIEW_ALL) return false;
  LDKRendererMeshResource *resource =
      ldki_renderer_mesh_get_resource(renderer, mesh);
  return resource && s_renderer_submit_mesh(renderer, view_id, mesh,
      material, 0u, resource->index_count, world, flags);
}

bool ldk_renderer_submit_mesh_to_view(LDKRenderer* renderer,
    LDKRendererViewId view_id, LDKResourceMesh mesh,
    LDKResourceMaterial material, Mat4 world)
{
  if (view_id == LDK_RENDERER_VIEW_INVALID ||
      view_id == LDK_RENDERER_VIEW_ALL)
  {
    return false;
  }

  LDKRendererMeshResource* resource =
      ldki_renderer_mesh_get_resource(renderer, mesh);
  if (resource == NULL)
  {
    return false;
  }

  return s_renderer_submit_mesh(renderer, view_id, mesh, material, 0,
      resource->index_count, world, LDK_RENDERER_MESH_SUBMIT_FLAG_CAST_SHADOWS);
}

bool ldk_renderer_submit_overlay_mesh_to_view(LDKRenderer* renderer,
    LDKRendererViewId view_id, LDKResourceMesh mesh,
    LDKResourceMaterial material, Mat4 world)
{
  if (view_id == LDK_RENDERER_VIEW_INVALID ||
      view_id == LDK_RENDERER_VIEW_ALL)
  {
    return false;
  }

  LDKRendererMeshResource* resource =
      ldki_renderer_mesh_get_resource(renderer, mesh);
  if (resource == NULL)
  {
    return false;
  }

  return s_renderer_submit_mesh(renderer, view_id, mesh, material,
      0, resource->index_count, world,
      LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY);
}

bool ldk_renderer_submit_orthographic_overlay_mesh_to_view(
    LDKRenderer* renderer, LDKRendererViewId view_id,
    LDKResourceMesh mesh, LDKResourceMaterial material, Mat4 pixel_transform)
{
  if (view_id == LDK_RENDERER_VIEW_INVALID ||
      view_id == LDK_RENDERER_VIEW_ALL)
  {
    return false;
  }
  LDKRendererMeshResource* resource =
      ldki_renderer_mesh_get_resource(renderer, mesh);
  if (resource == NULL)
  {
    return false;
  }
  return s_renderer_submit_mesh(renderer, view_id, mesh, material,
      0, resource->index_count, pixel_transform,
      LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY |
          LDK_RENDERER_MESH_SUBMIT_FLAG_SCREEN_SPACE);
}

bool ldk_renderer_submit_wireframe_mesh_to_view(LDKRenderer *renderer,
    LDKRendererViewId view_id, LDKResourceMesh mesh, Mat4 world, u32 color,
    float line_width, u32 flags)
{
  if (!renderer || !renderer->is_initialized ||
      view_id == LDK_RENDERER_VIEW_INVALID ||
      view_id == LDK_RENDERER_VIEW_ALL || !isfinite(line_width) ||
      line_width <= 0.0f ||
      (flags & ~(LDK_RENDERER_MESH_SUBMIT_FLAG_BILLBOARD |
                  LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY)) != 0 ||
      !ldk_renderer_mesh_is_valid(renderer, mesh))
  {
    return false;
  }

  if (renderer->submitted_wireframe_count ==
      renderer->submitted_wireframe_capacity)
  {
    u32 capacity = renderer->submitted_wireframe_capacity == 0
        ? 16u : renderer->submitted_wireframe_capacity * 2u;
    if (capacity <= renderer->submitted_wireframe_capacity ||
        capacity > UINT32_MAX / sizeof(LDKRendererWireframeSubmit))
    {
      return false;
    }

    size_t size = (size_t)capacity * sizeof(LDKRendererWireframeSubmit);
    LDKRendererWireframeSubmit *submits =
        LDK_RENDERER_REALLOC(renderer->submitted_wireframes, size);
    if (!submits)
    {
      return false;
    }

    renderer->submitted_wireframes = submits;
    renderer->submitted_wireframe_capacity = capacity;
  }

  LDKRendererWireframeSubmit *submit =
      &renderer->submitted_wireframes[renderer->submitted_wireframe_count++];
  submit->mesh = mesh;
  submit->world = world;
  submit->view_id = view_id;
  submit->color = color;
  submit->line_width = line_width;
  submit->flags = flags;
  return true;
}
