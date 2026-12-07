#include <ldk_common.h>
#include <module/ldk_renderer.h>
#include <module/ldk_asset_manager.h>

#include <stdlib.h>
#include <string.h>

#include "ldk_renderer_private.h"

// ---------------------------------------------------------------------------
// Internal renderer resources: Texture
// ---------------------------------------------------------------------------

static bool s_renderer_grow_texture_cache(LDKRenderer* renderer)
{
  u32 new_capacity = renderer->texture_capacity == 0
      ? 64 : renderer->texture_capacity * 2;
  size_t new_size =
      (size_t)new_capacity * sizeof(LDKRendererTextureResource);
  LDKRendererTextureResource* new_textures = renderer->textures == NULL
      ? (LDKRendererTextureResource*)LDK_RENDERER_ALLOC(new_size)
      : (LDKRendererTextureResource*)LDK_RENDERER_REALLOC(
            renderer->textures, new_size);

  if (new_textures == NULL)
  {
    return false;
  }

  memset(new_textures + renderer->texture_capacity, 0,
      (size_t)(new_capacity - renderer->texture_capacity) *
          sizeof(LDKRendererTextureResource));

  renderer->textures = new_textures;
  renderer->texture_capacity = new_capacity;
  return true;
}

void ldk_renderer_texture_options_defaults(LDKRendererTextureOptions* options)
{
  if (options == NULL)
  {
    return;
  }

  memset(options, 0, sizeof(*options));
  options->min_filter = LDK_RHI_FILTER_NEAREST;
  options->mag_filter = LDK_RHI_FILTER_NEAREST;
  options->mip_filter = LDK_RHI_FILTER_NEAREST;
  options->wrap_u = LDK_RHI_WRAP_CLAMP_TO_EDGE;
  options->wrap_v = LDK_RHI_WRAP_CLAMP_TO_EDGE;
  options->wrap_w = LDK_RHI_WRAP_CLAMP_TO_EDGE;
}

static u32 s_renderer_texture_mip_count(u32 width, u32 height)
{
  u32 size = width > height ? width : height;
  u32 mip_count = 1;

  while (size > 1)
  {
    size >>= 1;
    mip_count += 1;
  }

  return mip_count;
}

static LDKRendererTextureOptions s_renderer_texture_options(
    LDKRendererTextureDesc const* desc)
{
  LDKRendererTextureOptions options = {0};
  ldk_renderer_texture_options_defaults(&options);
  options.flags = desc->flags;

  if (desc->options != NULL)
  {
    options = *desc->options;
    options.flags |= desc->flags;
  }

  return options;
}

static LDKRHIFormat s_renderer_texture_format_from_desc(
    LDKRendererTextureDesc const* desc)
{
  if (desc == NULL)
  {
    return LDK_RHI_FORMAT_INVALID;
  }

  if (desc->format != LDK_RHI_FORMAT_INVALID)
  {
    return desc->format;
  }

  if (desc->channel_count == 1)
  {
    return LDK_RHI_FORMAT_R8_UNORM;
  }

  if (desc->channel_count == 2)
  {
    return LDK_RHI_FORMAT_RG8_UNORM;
  }

  if (desc->channel_count == 4)
  {
    LDKRendererTextureOptions options = s_renderer_texture_options(desc);
    if ((options.flags & LDK_RENDERER_TEXTURE_FLAG_SRGB) != 0)
    {
      return LDK_RHI_FORMAT_RGBA8_SRGB;
    }

    return LDK_RHI_FORMAT_RGBA8_UNORM;
  }

  return LDK_RHI_FORMAT_INVALID;
}

static bool s_renderer_texture_desc_is_valid(
    LDKRendererTextureDesc const* desc)
{
  if (desc == NULL)
  {
    return false;
  }

  if (desc->width == 0 || desc->height == 0)
  {
    return false;
  }

  if (desc->pixels == NULL && desc->byte_count != 0)
  {
    return false;
  }

  if (desc->byte_count > UINT32_MAX)
  {
    return false;
  }

  LDKRendererTextureOptions options = s_renderer_texture_options(desc);
  LDKRHISamplerDesc sampler_desc = {0};
  sampler_desc.min_filter = options.min_filter;
  sampler_desc.mag_filter = options.mag_filter;
  sampler_desc.mip_filter = options.mip_filter;
  sampler_desc.wrap_u = options.wrap_u;
  sampler_desc.wrap_v = options.wrap_v;
  sampler_desc.wrap_w = options.wrap_w;
  sampler_desc.anisotropy = options.anisotropy;
  if (sampler_desc.anisotropy > 1u)
  {
    sampler_desc.min_filter = LDK_RHI_FILTER_LINEAR;
    sampler_desc.mag_filter = LDK_RHI_FILTER_LINEAR;
    sampler_desc.mip_filter = LDK_RHI_FILTER_LINEAR;
  }

  if (!ldk_rhi_is_valid_sampler_desc(&sampler_desc))
  {
    return false;
  }

  return s_renderer_texture_format_from_desc(desc) != LDK_RHI_FORMAT_INVALID;
}

static bool s_renderer_texture_resource_create_rhi_texture(
    LDKRenderer* renderer, LDKRendererTextureResource* resource,
    LDKRendererTextureDesc const* desc)
{
  LDKRHIFormat format = s_renderer_texture_format_from_desc(desc);
  if (format == LDK_RHI_FORMAT_INVALID)
  {
    return false;
  }

  LDKRendererTextureOptions options = s_renderer_texture_options(desc);

  LDKRHITextureDesc rhi_desc = {0};
  ldk_rhi_texture_desc_defaults(&rhi_desc);
  rhi_desc.type = LDK_RHI_TEXTURE_TYPE_2D;
  rhi_desc.format = format;
  rhi_desc.width = desc->width;
  rhi_desc.height = desc->height;
  rhi_desc.depth = 1;
  rhi_desc.mip_count = options.generate_mipmaps
      ? s_renderer_texture_mip_count(desc->width, desc->height) : 1;
  rhi_desc.layer_count = 1;
  rhi_desc.usage = LDK_RHI_TEXTURE_USAGE_SAMPLED;
  rhi_desc.initial_data = desc->pixels;
  rhi_desc.initial_data_size = (u32)desc->byte_count;

  if ((options.flags & LDK_RENDERER_TEXTURE_FLAG_RENDERABLE) != 0)
  {
    rhi_desc.usage |= LDK_RHI_TEXTURE_USAGE_RENDER_TARGET;
  }

  resource->texture = ldk_rhi_texture_create(renderer->rhi, &rhi_desc);
  if (resource->texture == LDK_RHI_INVALID_RESOURCE)
  {
    return false;
  }

  LDKRHISamplerDesc sampler_desc = {0};
  sampler_desc.min_filter = options.min_filter;
  sampler_desc.mag_filter = options.mag_filter;
  sampler_desc.mip_filter = options.mip_filter;
  sampler_desc.wrap_u = options.wrap_u;
  sampler_desc.wrap_v = options.wrap_v;
  sampler_desc.wrap_w = options.wrap_w;
  sampler_desc.anisotropy = options.anisotropy;
  if (sampler_desc.anisotropy > 1u)
  {
    sampler_desc.min_filter = LDK_RHI_FILTER_LINEAR;
    sampler_desc.mag_filter = LDK_RHI_FILTER_LINEAR;
    sampler_desc.mip_filter = LDK_RHI_FILTER_LINEAR;
  }

  resource->sampler = ldk_rhi_sampler_create(renderer->rhi, &sampler_desc);
  if (resource->sampler == LDK_RHI_INVALID_RESOURCE)
  {
    ldk_rhi_texture_destroy(renderer->rhi, resource->texture);
    resource->texture = LDK_RHI_INVALID_RESOURCE;
    return false;
  }

  resource->width = desc->width;
  resource->height = desc->height;
  resource->channel_count = desc->channel_count;
  resource->format = format;
  resource->flags = options.flags;
  return true;
}

LDKResourceTexture ldk_renderer_texture_null(void)
{
  return LDK_RESOURCE_TEXTURE_INVALID;
}

bool ldk_renderer_texture_is_valid(
    LDKRenderer* renderer, LDKResourceTexture texture)
{
  return ldki_renderer_texture_get_resource(renderer, texture) != NULL;
}

LDKUITextureHandle ldk_renderer_texture_ui_handle(
    LDKRenderer* renderer, LDKResourceTexture texture)
{
  LDKRendererTextureResource* resource =
      ldki_renderer_texture_get_resource(renderer, texture);
  if (resource == NULL)
  {
    return (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE;
  }

  return (LDKUITextureHandle)resource->texture;
}

LDKRHISampler ldki_renderer_texture_sampler_from_rhi_texture(
    LDKRenderer* renderer, LDKRHITexture texture)
{
  if (renderer == NULL || texture == LDK_RHI_INVALID_RESOURCE)
  {
    return LDK_RHI_INVALID_RESOURCE;
  }

  for (u32 i = 0; i < renderer->texture_count; i++)
  {
    LDKRendererTextureResource* resource = &renderer->textures[i];
    if (resource->alive && resource->texture == texture)
    {
      return resource->sampler;
    }
  }

  return LDK_RHI_INVALID_RESOURCE;
}

LDKResourceTexture ldk_renderer_texture_create(
    LDKRenderer* renderer, LDKRendererTextureDesc const* desc)
{
  LDKResourceTexture invalid = ldk_renderer_texture_null();

  if (renderer == NULL || !renderer->is_initialized ||
      !s_renderer_texture_desc_is_valid(desc))
  {
    return invalid;
  }

  if (renderer->texture_count == renderer->texture_capacity)
  {
    if (!s_renderer_grow_texture_cache(renderer))
    {
      return invalid;
    }
  }

  u32 index = renderer->texture_count;
  LDKRendererTextureResource* resource = &renderer->textures[index];
  memset(resource, 0, sizeof(*resource));

  if (!s_renderer_texture_resource_create_rhi_texture(
          renderer, resource, desc))
  {
    memset(resource, 0, sizeof(*resource));
    return invalid;
  }

  resource->alive = true;
  renderer->texture_count += 1;

  LDKResourceTexture texture = {0};
  texture.id = (LDKRHITexture)(index + 1u);
  return texture;
}

bool ldk_renderer_texture_update(LDKRenderer* renderer,
    LDKResourceTexture texture, void const* pixels, u64 byte_count)
{
  if (renderer == NULL || renderer->rhi == NULL)
  {
    return false;
  }

  if (pixels == NULL || byte_count == 0 || byte_count > UINT32_MAX)
  {
    return false;
  }

  LDKRendererTextureResource* resource =
      ldki_renderer_texture_get_resource(renderer, texture);
  if (resource == NULL)
  {
    return false;
  }

  return ldk_rhi_texture_update(renderer->rhi, resource->texture, 0, 0,
      pixels, (u32)byte_count);
}

bool ldk_renderer_texture_rgba8_region_update(
    LDKRenderer *renderer, LDKResourceTexture texture,
    u32 x, u32 y, u32 width, u32 height, const u8 *pixels)
{
  if (!renderer || !renderer->rhi || !pixels) return false;
  LDKRendererTextureResource *resource =
      ldki_renderer_texture_get_resource(renderer, texture);
  if (!resource || resource->format != LDK_RHI_FORMAT_RGBA8_UNORM ||
      !width || !height || x >= resource->width || y >= resource->height ||
      width > resource->width - x || height > resource->height - y ||
      (u64)width * height * 4u > UINT32_MAX) return false;
  return ldk_rhi_texture_update_region(renderer->rhi, resource->texture,
      x, y, width, height, pixels, width * height * 4u);
}

LDKResourceTexture ldk_renderer_texture_create_from_image(
    LDKRenderer* renderer, LDKImage const* image,
    LDKRendererTextureOptions const* options)
{
  LDKImageInfo info = {0};

  if (!ldk_image_get_info(image, &info))
  {
    return ldk_renderer_texture_null();
  }

  LDKRendererTextureDesc desc = {0};
  desc.width = info.width;
  desc.height = info.height;
  desc.channel_count = info.channel_count;
  desc.format = info.format == LDK_IMAGE_FORMAT_RGBA16_UNORM
      ? LDK_RHI_FORMAT_RGBA16_UNORM
      : LDK_RHI_FORMAT_INVALID;
  desc.pixels = info.pixels;
  desc.byte_count = info.byte_count;
  desc.options = options;

  return ldk_renderer_texture_create(renderer, &desc);
}

void ldk_renderer_texture_destroy(
    LDKRenderer* renderer, LDKResourceTexture texture)
{
  if (renderer == NULL || renderer->rhi == NULL)
  {
    return;
  }

  LDKRendererTextureResource* resource =
      ldki_renderer_texture_get_resource(renderer, texture);
  if (resource == NULL)
  {
    return;
  }

  if (resource->image_references != 0)
  {
    return;
  }

  if (renderer->vegetation_interaction_texture.id == texture.id)
  {
    ldk_renderer_vegetation_interaction_clear(renderer);
  }

  ldki_renderer_mesh_pass_remove_texture_bindings(
      &renderer->mesh_pass, resource->texture);
  ldki_renderer_shadow_pass_remove_texture_bindings(
      &renderer->shadow_pass, resource->texture);
  ldki_renderer_ui_pass_remove_texture_bindings(
      &renderer->ui_pass, resource->texture);
  ldk_rhi_sampler_destroy(renderer->rhi, resource->sampler);
  ldk_rhi_texture_destroy(renderer->rhi, resource->texture);
  memset(resource, 0, sizeof(*resource));
}

LDKResourceTexture ldki_renderer_image_acquire(LDKRenderer* renderer,
    LDKAssetManager* assets, LDKAssetImage image, bool srgb)
{
  if (!renderer || !renderer->is_initialized || !assets)
  {
    return ldk_renderer_texture_null();
  }
  const LDKAssetImageData* data =
      ldk_asset_manager_image_get_const(assets, image);
  if (!data || !data->image)
  {
    return ldk_renderer_texture_null();
  }
  for (u32 i = 0; i < renderer->texture_count; i++)
  {
    LDKRendererTextureResource* entry = &renderer->textures[i];
    if (entry->alive && entry->image_references != 0 &&
        entry->asset_manager == assets &&
        entry->image_asset.h.index == image.h.index &&
        entry->image_asset.h.version == image.h.version &&
        ((entry->flags & LDK_RENDERER_TEXTURE_FLAG_SRGB) != 0) == srgb)
    {
      if (entry->image_references == UINT32_MAX)
      {
        return ldk_renderer_texture_null();
      }
      entry->image_references++;
      LDKResourceTexture result = {i + 1u};
      return result;
    }
  }
  LDKRendererTextureOptions options = {0};
  ldk_renderer_texture_options_defaults(&options);
  options.generate_mipmaps = true;
  options.mip_filter = LDK_RHI_FILTER_NONE;
  if (srgb)
  {
    options.flags |= LDK_RENDERER_TEXTURE_FLAG_SRGB;
  }
  LDKResourceTexture result =
      ldk_renderer_texture_create_from_image(renderer, data->image, &options);
  LDKRendererTextureResource* entry =
      ldki_renderer_texture_get_resource(renderer, result);
  if (entry)
  {
    entry->asset_manager = assets;
    entry->image_asset = image;
    entry->image_references = 1;
  }
  return result;
}

LDKResourceTexture ldk_renderer_image_acquire(LDKRenderer* renderer,
    LDKAssetManager* assets, LDKAssetImage image)
{
  /* Generic assets default to linear data. Color slots opt into sRGB. */
  return ldki_renderer_image_acquire(renderer, assets, image, false);
}

bool ldk_renderer_image_refresh(LDKRenderer *renderer,
    LDKAssetManager *assets, LDKAssetImage image)
{
  if (!renderer || !renderer->is_initialized || !assets) return false;
  const LDKAssetImageData *data = ldk_asset_manager_image_get_const(assets, image);
  LDKImageInfo info;
  if (!data || !ldk_image_get_info(data->image, &info)) return false;
  bool ok = true;
  for (u32 i = 0; i < renderer->texture_count; ++i)
  {
    LDKRendererTextureResource *entry = &renderer->textures[i];
    if (!entry->alive || !entry->image_references || entry->asset_manager != assets ||
        entry->image_asset.h.index != image.h.index ||
        entry->image_asset.h.version != image.h.version) continue;
    if (entry->width != info.width || entry->height != info.height ||
        entry->channel_count != info.channel_count ||
        (info.format == LDK_IMAGE_FORMAT_RGBA16_UNORM ?
            entry->format != LDK_RHI_FORMAT_RGBA16_UNORM :
            entry->format != LDK_RHI_FORMAT_RGBA8_UNORM &&
            entry->format != LDK_RHI_FORMAT_RGBA8_SRGB) ||
        !ldk_renderer_texture_update(renderer, (LDKResourceTexture){i + 1u},
            info.pixels, info.byte_count)) ok = false;
  }
  return ok;
}

void ldk_renderer_image_release(
    LDKRenderer* renderer, LDKResourceTexture texture)
{
  LDKRendererTextureResource* entry =
      ldki_renderer_texture_get_resource(renderer, texture);
  if (!entry || entry->image_references == 0)
  {
    return;
  }
  entry->image_references--;
  if (entry->image_references == 0)
  {
    ldk_renderer_texture_destroy(renderer, texture);
  }
}

void ldki_renderer_destroy_texture_resources(LDKRenderer* renderer)
{
  if (renderer == NULL)
  {
    return;
  }

  if (renderer->rhi != NULL)
  {
    for (u32 i = 0; i < renderer->texture_count; i++)
    {
      LDKResourceTexture texture = {0};
      texture.id = (LDKRHITexture)(i + 1u);
      renderer->textures[i].image_references = 0;
      ldk_renderer_texture_destroy(renderer, texture);
    }
  }

  LDK_RENDERER_FREE(renderer->textures);
  renderer->textures = NULL;
  renderer->texture_count = 0;
  renderer->texture_capacity = 0;
}
