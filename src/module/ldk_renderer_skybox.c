#include <ldk_common.h>
#include <module/ldk_renderer.h>
#include <module/ldk_asset_manager.h>

#include <stdlib.h>
#include <string.h>

#include "ldk_renderer_private.h"

// ---------------------------------------------------------------------------
// Internal renderer resources: Skybox
// ---------------------------------------------------------------------------

static bool s_renderer_grow_skybox_cache(LDKRenderer *renderer)
{
  u32 new_capacity = renderer->skybox_capacity == 0
      ? 16u : renderer->skybox_capacity * 2u;
  size_t new_size =
      (size_t)new_capacity * sizeof(LDKRendererSkyboxResource);
  LDKRendererSkyboxResource *new_skyboxes = renderer->skyboxes == NULL
      ? (LDKRendererSkyboxResource *)LDK_RENDERER_ALLOC(new_size)
      : (LDKRendererSkyboxResource *)LDK_RENDERER_REALLOC(
            renderer->skyboxes, new_size);
  if (!new_skyboxes)
  {
    return false;
  }

  memset(new_skyboxes + renderer->skybox_capacity, 0,
      (size_t)(new_capacity - renderer->skybox_capacity) *
          sizeof(LDKRendererSkyboxResource));
  renderer->skyboxes = new_skyboxes;
  renderer->skybox_capacity = new_capacity;
  return true;
}

static bool s_renderer_skybox_faces_get(LDKAssetManager *assets,
    const LDKSkyboxDesc *desc, LDKImageInfo out_faces[LDK_SKYBOX_FACE_COUNT])
{
  if (!assets || !desc || !ldk_skybox_desc_is_valid(desc))
  {
    return false;
  }

  u32 size = 0;
  for (u32 i = 0; i < LDK_SKYBOX_FACE_COUNT; ++i)
  {
    const LDKAssetImageData *data =
        ldk_asset_manager_image_get_const(assets, desc->faces[i]);
    if (!data || data->is_missing || !data->image ||
        !ldk_image_get_info(data->image, &out_faces[i]) ||
        out_faces[i].width == 0 ||
        out_faces[i].width != out_faces[i].height ||
        out_faces[i].channel_count != 4 ||
        out_faces[i].byte_count > UINT32_MAX)
    {
      return false;
    }

    if (i == 0)
    {
      size = out_faces[i].width;
    }
    else if (out_faces[i].width != size)
    {
      return false;
    }
  }

  return true;
}

LDKResourceSkybox ldk_renderer_skybox_null(void)
{
  return LDK_RESOURCE_SKYBOX_INVALID;
}

bool ldk_renderer_skybox_is_valid(
    LDKRenderer *renderer, LDKResourceSkybox skybox)
{
  return ldki_renderer_skybox_get_resource(renderer, skybox) != NULL;
}

LDKResourceSkybox ldk_renderer_skybox_create(LDKRenderer *renderer,
    LDKAssetManager *assets, const LDKSkyboxDesc *desc)
{
  LDKResourceSkybox invalid = ldk_renderer_skybox_null();
  LDKImageInfo faces[LDK_SKYBOX_FACE_COUNT] = {0};

  if (!renderer || !renderer->is_initialized ||
      !s_renderer_skybox_faces_get(assets, desc, faces))
  {
    return invalid;
  }

  if (renderer->skybox_count == renderer->skybox_capacity &&
      !s_renderer_grow_skybox_cache(renderer))
  {
    return invalid;
  }

  LDKRendererSkyboxResource resource = {0};
  LDKRHITextureDesc texture_desc = {0};
  ldk_rhi_texture_desc_defaults(&texture_desc);
  texture_desc.type = LDK_RHI_TEXTURE_TYPE_CUBE;
  texture_desc.format = LDK_RHI_FORMAT_RGBA8_SRGB;
  texture_desc.width = faces[0].width;
  texture_desc.height = faces[0].height;
  texture_desc.depth = 1;
  texture_desc.mip_count = 1;
  for (u32 size = faces[0].width; size > 1; size >>= 1)
  {
    ++texture_desc.mip_count;
  }
  texture_desc.layer_count = LDK_SKYBOX_FACE_COUNT;
  texture_desc.usage =
      LDK_RHI_TEXTURE_USAGE_SAMPLED | LDK_RHI_TEXTURE_USAGE_TRANSFER_DST;
  resource.texture = ldk_rhi_texture_create(renderer->rhi, &texture_desc);
  if (resource.texture == LDK_RHI_INVALID_RESOURCE)
  {
    return invalid;
  }

  for (u32 i = 0; i < LDK_SKYBOX_FACE_COUNT; ++i)
  {
    if (!ldk_rhi_texture_update(renderer->rhi, resource.texture, 0, i,
            faces[i].pixels, (u32)faces[i].byte_count))
    {
      ldk_rhi_texture_destroy(renderer->rhi, resource.texture);
      return invalid;
    }
  }

  LDKRHISamplerDesc sampler_desc = {0};
  sampler_desc.min_filter = LDK_RHI_FILTER_LINEAR;
  sampler_desc.mag_filter = LDK_RHI_FILTER_LINEAR;
  sampler_desc.mip_filter = LDK_RHI_FILTER_LINEAR;
  sampler_desc.wrap_u = LDK_RHI_WRAP_CLAMP_TO_EDGE;
  sampler_desc.wrap_v = LDK_RHI_WRAP_CLAMP_TO_EDGE;
  sampler_desc.wrap_w = LDK_RHI_WRAP_CLAMP_TO_EDGE;
  resource.sampler = ldk_rhi_sampler_create(renderer->rhi, &sampler_desc);
  if (resource.sampler == LDK_RHI_INVALID_RESOURCE)
  {
    ldk_rhi_texture_destroy(renderer->rhi, resource.texture);
    return invalid;
  }

  LDKRHIBindingsDesc bindings_desc = {0};
  ldk_rhi_bindings_desc_defaults(&bindings_desc);
  bindings_desc.layout = renderer->skybox_pass.bindings_layout;
  bindings_desc.binding_count = 2;
  bindings_desc.bindings[0].slot = 0;
  bindings_desc.bindings[0].buffer = renderer->skybox_pass.params_buffer;
  bindings_desc.bindings[0].buffer_size = sizeof(LDKRendererSkyboxParams);
  bindings_desc.bindings[1].slot = 1;
  bindings_desc.bindings[1].texture = resource.texture;
  bindings_desc.bindings[1].sampler = resource.sampler;
  resource.bindings = ldk_rhi_bindings_create(renderer->rhi, &bindings_desc);
  if (resource.bindings == LDK_RHI_INVALID_RESOURCE)
  {
    ldk_rhi_sampler_destroy(renderer->rhi, resource.sampler);
    ldk_rhi_texture_destroy(renderer->rhi, resource.texture);
    return invalid;
  }

  resource.size = faces[0].width;
  resource.mip_count = texture_desc.mip_count;
  resource.alive = true;
  u32 index = renderer->skybox_count++;
  renderer->skyboxes[index] = resource;

  LDKResourceSkybox skybox = {(LDKRHIResource)(index + 1u)};
  return skybox;
}

void ldk_renderer_skybox_destroy(
    LDKRenderer *renderer, LDKResourceSkybox skybox)
{
  LDKRendererSkyboxResource *resource =
      ldki_renderer_skybox_get_resource(renderer, skybox);
  if (!resource)
  {
    return;
  }

  if (renderer->environment_skybox.id == skybox.id)
  {
    ldk_renderer_environment_set(renderer, ldk_renderer_skybox_null(), 0.0f);
  }
  ldk_rhi_bindings_destroy(renderer->rhi, resource->bindings);
  ldk_rhi_sampler_destroy(renderer->rhi, resource->sampler);
  ldk_rhi_texture_destroy(renderer->rhi, resource->texture);
  memset(resource, 0, sizeof(*resource));
}

void ldki_renderer_destroy_skybox_resources(LDKRenderer *renderer)
{
  if (!renderer)
  {
    return;
  }

  for (u32 i = 0; i < renderer->skybox_count; ++i)
  {
    LDKRendererSkyboxResource *resource = &renderer->skyboxes[i];
    if (!resource->alive)
    {
      continue;
    }
    ldk_rhi_bindings_destroy(renderer->rhi, resource->bindings);
    ldk_rhi_sampler_destroy(renderer->rhi, resource->sampler);
    ldk_rhi_texture_destroy(renderer->rhi, resource->texture);
  }

  LDK_RENDERER_FREE(renderer->skyboxes);
  renderer->skyboxes = NULL;
  renderer->skybox_count = 0;
  renderer->skybox_capacity = 0;
}
