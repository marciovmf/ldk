#include <ldk_common.h>
#include <ldk.h>
#include <module/ldk_renderer.h>
#include <module/ldk_asset_manager.h>

#include <stdlib.h>
#include <string.h>

#include "ldk_renderer_private.h"

static LDKRHISampler s_renderer_material_sampler_get_or_create(
    LDKRenderer *renderer, const LDKRHISamplerDesc *desc);
static LDKRHIFilter s_renderer_material_filter_to_rhi(
    LDKMaterialTextureFilter filter);
static LDKRHIFilter s_renderer_material_mip_filter_to_rhi(
    LDKMaterialTextureMipFilter filter);
static LDKRHIWrap s_renderer_material_wrap_to_rhi(LDKMaterialTextureWrap wrap);

// ---------------------------------------------------------------------------
// Material resources
// ---------------------------------------------------------------------------

static LDKResourceTexture s_renderer_material_map_acquire(LDKRenderer *renderer,
    LDKAssetManager *assets, LDKAssetImage image, const char *label)
{
  if (x_handle_is_null(image.h))
  {
    return ldk_renderer_texture_null();
  }

  const LDKAssetImageData *data =
      ldk_asset_manager_image_get_const(assets, image);
  if (!data || !data->image || data->is_missing)
  {
    ldk_log_error("Material %s unavailable; using neutral fallback.\n", label);
    return ldk_renderer_texture_null();
  }

  LDKResourceTexture texture =
      ldki_renderer_image_acquire(renderer, assets, image, false);
  if (!ldk_renderer_texture_is_valid(renderer, texture))
  {
    ldk_log_error(
        "Material %s upload failed; using neutral fallback.\n", label);
    return ldk_renderer_texture_null();
  }
  return texture;
}

static LDKAssetImage s_renderer_material_source_image(
    LDKAssetManager *assets, const LDKMaterialDesc *material, u32 slot)
{
  LDKAssetTextureAtlas atlas = material->texture_atlases[slot];
  if (assets && !x_handle_is_null(atlas.h))
  {
    const LDKAssetTextureAtlasData *data =
        ldk_asset_manager_texture_atlas_get_const(assets, atlas);
    return data ? data->image : ldk_asset_image_null();
  }
  return ldk_material_texture_slot_get(material, slot);
}

static bool s_renderer_material_atlas_rect(LDKAssetManager *assets,
    LDKAssetTextureAtlas atlas, u64 region_id, float uv[4])
{
  uv[0] = 0.0f;
  uv[1] = 0.0f;
  uv[2] = 1.0f;
  uv[3] = 1.0f;
  if (!region_id || x_handle_is_null(atlas.h))
    return true;
  const LDKAssetTextureAtlasData *data =
      ldk_asset_manager_texture_atlas_get_const(assets, atlas);
  const LDKTextureAtlasRegion *region = data
      ? ldk_texture_atlas_region_find_const(&data->atlas, region_id) : NULL;
  const LDKAssetImageData *image = data
      ? ldk_asset_manager_image_get_const(assets, data->image) : NULL;
  if (!region || !image || !image->image)
    return false;
  return ldk_texture_atlas_region_uv(region,
      ldk_image_get_width(image->image), ldk_image_get_height(image->image), uv);
}

/* The albedo region is evaluated per submission, not part of GPU
 * material state. Two authored materials that differ only in their default
 * frame may therefore still share the same renderer material and batch. */
bool ldk_renderer_material_atlases_current(LDKRenderer *renderer,
    LDKAssetManager *assets, LDKResourceMaterial material)
{
  LDKRendererMaterialResource *resource =
      ldki_renderer_material_get_resource(renderer, material);
  if (!resource || !assets)
    return false;
  if (!resource->has_source_desc)
    return true;
  for (u32 i = 0; i < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++i)
  {
    LDKAssetTextureAtlas atlas = resource->source_desc.texture_atlases[i];
    if (x_handle_is_null(atlas.h))
      continue;
    const LDKAssetTextureAtlasData *data =
        ldk_asset_manager_texture_atlas_get_const(assets, atlas);
    if (!data || data->revision != resource->source_atlas_revisions[i])
      return false;
  }
  return true;
}

static bool s_renderer_material_gpu_source_equal(
    const LDKMaterialDesc *a, const LDKMaterialDesc *b)
{
  LDKMaterialDesc x = *a;
  LDKMaterialDesc y = *b;
  x.texture_regions[LDK_MATERIAL_TEXTURE_SLOT_ALBEDO] = 0u;
  y.texture_regions[LDK_MATERIAL_TEXTURE_SLOT_ALBEDO] = 0u;
  return ldk_material_desc_equal(&x, &y);
}

static bool s_renderer_material_resolve_internal(LDKRenderer *renderer,
    LDKAssetManager *assets, LDKMaterialDesc const *material_desc,
    LDKResourceMaterial *renderer_material,
    LDKResourceTexture *renderer_texture,
    LDKResourceTexture *renderer_normal_map,
    LDKResourceTexture *renderer_specular_map, bool allow_intern)
{
  LDKRendererMaterialDesc desc = {0};
  LDKResourceMaterial material;
  LDKResourceTexture normal_map = ldk_renderer_texture_null();
  LDKResourceTexture specular_map = ldk_renderer_texture_null();
  bool lit;

  if (!renderer || !material_desc || !renderer_material || !renderer_texture ||
      !renderer_normal_map || !renderer_specular_map ||
      !ldk_material_desc_is_valid(material_desc))
  {
    return false;
  }

  desc.type = material_desc->type;
  desc.texture = ldk_renderer_texture_null();
  desc.normal_map = ldk_renderer_texture_null();
  desc.specular_map = ldk_renderer_texture_null();
  for (u32 i = 0; i < LDK_MATERIAL_ADDITIONAL_TEXTURE_COUNT; ++i)
  {
    desc.additional_textures[i] = ldk_renderer_texture_null();
  }
  desc.alpha_mode = material_desc->alpha_mode;
  desc.alpha_cutoff = material_desc->alpha_cutoff;
  desc.occlusion_reveal = material_desc->occlusion_reveal;
  lit = material_desc->type == LDK_MATERIAL_TYPE_TEXTURED ||
      material_desc->type == LDK_MATERIAL_TYPE_VERTEX_COLOR;

  switch (material_desc->type)
  {
  case LDK_MATERIAL_TYPE_VERTEX_COLOR:
  case LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT:
    desc.color = material_desc->args.vertex_color.color;
    break;
  case LDK_MATERIAL_TYPE_TEXTURED:
  case LDK_MATERIAL_TYPE_TEXTURED_UNLIT:
    if (!assets)
    {
      return false;
    }
    desc.color = material_desc->args.textured.color;
    desc.texture = ldki_renderer_image_acquire(
        renderer, assets, s_renderer_material_source_image(
            assets, material_desc, LDK_MATERIAL_TEXTURE_SLOT_ALBEDO), true);
    if (!ldk_renderer_texture_is_valid(renderer, desc.texture))
    {
      ldk_log_error("Material image unavailable; using missing texture.\n");
      LDKAssetImage fallback = ldk_asset_manager_image_missing(assets, NULL);
      desc.texture = ldki_renderer_image_acquire(renderer, assets, fallback, true);
      if (!ldk_renderer_texture_is_valid(renderer, desc.texture))
      {
        return false;
      }
    }
    break;
  case LDK_MATERIAL_TYPE_INVALID:
  default:
    return false;
  }

  if (material_desc->type == LDK_MATERIAL_TYPE_TEXTURED ||
      material_desc->type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT)
  {
    for (u32 i = 0; i < LDK_MATERIAL_ADDITIONAL_TEXTURE_COUNT; ++i)
    {
      LDKAssetImage image = s_renderer_material_source_image(
          assets, material_desc, i + 3u);
      if (x_handle_is_null(image.h))
      {
        continue;
      }
      if (lit && i + 3u == LDK_MATERIAL_TEXTURE_SLOT_AO &&
          material_desc->surface.ao_strength > 0.0f)
      {
        desc.additional_textures[i] = s_renderer_material_map_acquire(
            renderer, assets, image, "ambient occlusion map");
        continue;
      }
      desc.additional_textures[i] =
          ldk_renderer_image_acquire(renderer, assets, image);
      if (!ldk_renderer_texture_is_valid(
              renderer, desc.additional_textures[i]))
      {
        ldk_log_error(
            "Material texture slot %u unavailable; using missing texture.\n",
            i + 3u);
        LDKAssetImage fallback = ldk_asset_manager_image_missing(assets, NULL);
        desc.additional_textures[i] =
            ldk_renderer_image_acquire(renderer, assets, fallback);
        if (!ldk_renderer_texture_is_valid(
                renderer, desc.additional_textures[i]))
        {
          for (u32 j = 0; j < i; ++j)
          {
            ldk_renderer_image_release(renderer, desc.additional_textures[j]);
          }
          ldk_renderer_image_release(renderer, desc.texture);
          return false;
        }
      }
    }
  }

  if (material_desc->type == LDK_MATERIAL_TYPE_VERTEX_COLOR && assets &&
      material_desc->surface.ao_strength > 0.0f)
  {
    desc.additional_textures[LDK_MATERIAL_TEXTURE_SLOT_AO - 3u] =
        s_renderer_material_map_acquire(renderer, assets,
            s_renderer_material_source_image(assets, material_desc,
                LDK_MATERIAL_TEXTURE_SLOT_AO), "ambient occlusion map");
  }

  if (lit)
  {
    if (!assets &&
        (!x_handle_is_null(material_desc->surface.normal_map.h) ||
            !x_handle_is_null(material_desc->surface.specular_map.h)))
    {
      ldk_renderer_image_release(renderer, desc.texture);
      return false;
    }
    if (assets)
    {
      normal_map = s_renderer_material_map_acquire(
          renderer, assets, s_renderer_material_source_image(
              assets, material_desc, LDK_MATERIAL_TEXTURE_SLOT_NORMAL),
          "normal map");
      specular_map = s_renderer_material_map_acquire(renderer, assets, s_renderer_material_source_image(
              assets, material_desc, LDK_MATERIAL_TEXTURE_SLOT_SPECULAR),
          "specular map");
    }
    desc.normal_map = normal_map;
    desc.specular_map = specular_map;
    desc.specular = material_desc->surface.specular;
    desc.shininess = material_desc->surface.shininess;
    desc.emission = material_desc->surface.emission;
    desc.emission_fog_resistance = material_desc->surface.emission_fog_resistance;
    desc.normal_strength = material_desc->surface.normal_strength;
    desc.emission_color = material_desc->surface.emission_color;
    desc.metallic = material_desc->surface.metallic;
    desc.ao_strength = material_desc->surface.ao_strength;
  }

  /* Reuse a material with identical authored parameters and resolved GPU
   * textures. The caller still owns one acquisition of albedo/normal/specular;
   * optional slots 3..7 are owned once by the shared material. */
  if (allow_intern)
  for (u32 i = 0; i < renderer->material_count; ++i)
  {
    LDKRendererMaterialResource *existing = &renderer->materials[i];
    if (!existing->alive || !existing->has_source_desc ||
        existing->source_assets != assets ||
        !ldk_renderer_material_atlases_current(renderer, assets,
            (LDKResourceMaterial){i + 1u}) ||
        !s_renderer_material_gpu_source_equal(
            &existing->source_desc, material_desc) ||
        existing->desc.texture.id != desc.texture.id ||
        existing->desc.normal_map.id != desc.normal_map.id ||
        existing->desc.specular_map.id != desc.specular_map.id)
      continue;
    bool same = true;
    for (u32 j = 0; j < LDK_MATERIAL_ADDITIONAL_TEXTURE_COUNT; ++j)
    {
      if (existing->desc.additional_textures[j].id !=
          desc.additional_textures[j].id)
      {
        same = false;
        break;
      }
    }
    if (!same || existing->ref_count == UINT32_MAX)
      continue;
    for (u32 j = 0; j < LDK_MATERIAL_ADDITIONAL_TEXTURE_COUNT; ++j)
      ldk_renderer_image_release(renderer, desc.additional_textures[j]);
    ++existing->ref_count;
    material.id = (LDKRHIResource)(i + 1u);
    goto material_resolved;
  }

  material = ldk_renderer_material_create(renderer, &desc);
  if (!ldk_renderer_material_is_valid(renderer, material))
  {
    ldk_renderer_image_release(renderer, desc.texture);
    ldk_renderer_image_release(renderer, normal_map);
    ldk_renderer_image_release(renderer, specular_map);
    for (u32 i = 0; i < LDK_MATERIAL_ADDITIONAL_TEXTURE_COUNT; ++i)
    {
      ldk_renderer_image_release(renderer, desc.additional_textures[i]);
    }
    return false;
  }

  {
    LDKRendererMaterialResource *created =
        ldki_renderer_material_get_resource(renderer, material);
    created->source_assets = assets;
    created->source_desc = *material_desc;
    created->has_source_desc = allow_intern;
    for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
    {
      LDKAssetTextureAtlas atlas = material_desc->texture_atlases[slot];
      if (x_handle_is_null(atlas.h))
        continue;
      const LDKAssetTextureAtlasData *data =
          ldk_asset_manager_texture_atlas_get_const(assets, atlas);
      created->source_atlas_revisions[slot] = data ? data->revision : 0u;
    }
  }

  if (material_desc->type == LDK_MATERIAL_TYPE_TEXTURED ||
      material_desc->type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT ||
      material_desc->type == LDK_MATERIAL_TYPE_VERTEX_COLOR)
  {
    LDKRendererMaterialResource *material_resource =
        ldki_renderer_material_get_resource(renderer, material);
    if (material_resource != NULL)
    {
      material_resource->owns_additional_textures = true;
    }
    for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
    {
      LDKMaterialTextureSettings settings =
          ldk_material_texture_settings_get(material_desc, slot);
      LDKRHISamplerDesc sampler_desc;
      ldk_rhi_sampler_desc_defaults(&sampler_desc);
      sampler_desc.min_filter =
          s_renderer_material_filter_to_rhi(settings.filter);
      sampler_desc.mag_filter = sampler_desc.min_filter;
      sampler_desc.mip_filter =
          s_renderer_material_mip_filter_to_rhi(settings.mip_filter);
      sampler_desc.anisotropy = settings.anisotropy > 1u ? settings.anisotropy : 0u;
      if (sampler_desc.anisotropy > 1u)
      {
        sampler_desc.min_filter = LDK_RHI_FILTER_LINEAR;
        sampler_desc.mag_filter = LDK_RHI_FILTER_LINEAR;
        sampler_desc.mip_filter = LDK_RHI_FILTER_LINEAR;
      }
      sampler_desc.wrap_u = s_renderer_material_wrap_to_rhi(settings.wrap_u);
      sampler_desc.wrap_v = s_renderer_material_wrap_to_rhi(settings.wrap_v);
      sampler_desc.wrap_w = LDK_RHI_WRAP_CLAMP_TO_EDGE;
      bool custom_sampling =
          settings.filter != LDK_MATERIAL_TEXTURE_FILTER_NEAREST ||
          settings.mip_filter != LDK_MATERIAL_TEXTURE_MIP_FILTER_NONE ||
          settings.anisotropy > 1u ||
          settings.wrap_u != LDK_MATERIAL_TEXTURE_WRAP_CLAMP ||
          settings.wrap_v != LDK_MATERIAL_TEXTURE_WRAP_CLAMP;
      LDKRHISampler sampler = custom_sampling
          ? s_renderer_material_sampler_get_or_create(renderer, &sampler_desc)
          : LDK_RHI_INVALID_RESOURCE;
      if (material_resource == NULL ||
          (custom_sampling && sampler == LDK_RHI_INVALID_RESOURCE))
      {
        ldk_renderer_material_destroy(renderer, material);
        ldk_renderer_image_release(renderer, desc.texture);
        ldk_renderer_image_release(renderer, normal_map);
        ldk_renderer_image_release(renderer, specular_map);
        return false;
      }
      material_resource->texture_samplers[slot] = sampler;
      material_resource->texture_uv_scales[slot] = settings.uv_scale;
      material_resource->texture_uv_offsets[slot] = settings.uv_offset;
      /* Albedo atlas rectangles are supplied per draw/instance instead. */
      if (slot != LDK_MATERIAL_TEXTURE_SLOT_ALBEDO &&
          !x_handle_is_null(material_desc->texture_atlases[slot].h))
      {
        float uv[4];
        if (s_renderer_material_atlas_rect(assets,
                material_desc->texture_atlases[slot],
                material_desc->texture_regions[slot], uv))
        {
          float sx = uv[2] - uv[0];
          float sy = uv[3] - uv[1];
          material_resource->texture_uv_scales[slot].x *= sx;
          material_resource->texture_uv_scales[slot].y *= sy;
          material_resource->texture_uv_offsets[slot].x =
              uv[0] + settings.uv_offset.x * sx;
          material_resource->texture_uv_offsets[slot].y =
              uv[1] + settings.uv_offset.y * sy;
        }
      }
    }
    /* The shadow pass samples only albedo. */
    material_resource->texture_sampler = material_resource->texture_samplers[0];
    material_resource->uv_scale = material_resource->texture_uv_scales[0];
    material_resource->uv_offset = material_resource->texture_uv_offsets[0];
  }

material_resolved:
  ldk_renderer_material_destroy(renderer, *renderer_material);
  ldk_renderer_image_release(renderer, *renderer_texture);
  ldk_renderer_image_release(renderer, *renderer_normal_map);
  ldk_renderer_image_release(renderer, *renderer_specular_map);
  *renderer_texture = desc.texture;
  *renderer_normal_map = normal_map;
  *renderer_specular_map = specular_map;
  *renderer_material = material;
  return true;
}

bool ldk_renderer_material_resolve(LDKRenderer *renderer,
    LDKAssetManager *assets, LDKMaterialDesc const *material_desc,
    LDKResourceMaterial *renderer_material,
    LDKResourceTexture *renderer_texture,
    LDKResourceTexture *renderer_normal_map,
    LDKResourceTexture *renderer_specular_map)
{
  return s_renderer_material_resolve_internal(renderer, assets, material_desc,
      renderer_material, renderer_texture, renderer_normal_map,
      renderer_specular_map, true);
}

bool ldk_renderer_tree_material_resolve(LDKRenderer *renderer,
    LDKAssetManager *assets, const LDKMaterialDesc *material_desc,
    float wind_strength, float wind_speed, float wind_direction,
    float mesh_min_y, float mesh_inv_height,
    LDKResourceMaterial *renderer_material,
    LDKResourceTexture *renderer_texture,
    LDKResourceTexture *renderer_normal_map,
    LDKResourceTexture *renderer_specular_map)
{
  if (!isfinite(wind_strength) || wind_strength < 0.0f ||
      !isfinite(wind_speed) || !isfinite(wind_direction) ||
      !isfinite(mesh_min_y) || !isfinite(mesh_inv_height) ||
      mesh_inv_height < 0.0f)
    return false;
  if (!s_renderer_material_resolve_internal(renderer, assets, material_desc,
          renderer_material, renderer_texture, renderer_normal_map,
          renderer_specular_map, false)) return false;
  LDKRendererMaterialResource *resource =
      ldki_renderer_material_get_resource(renderer, *renderer_material);
  if (!resource) return false;
  resource->desc.tree_wind = wind_strength > 0.0f;
  resource->desc.vegetation_wind_strength = wind_strength;
  resource->desc.vegetation_wind_speed = wind_speed;
  resource->desc.vegetation_wind_direction = wind_direction;
  resource->desc.vegetation_mesh_height = true;
  resource->desc.vegetation_mesh_min_y = mesh_min_y;
  resource->desc.vegetation_mesh_inv_height = mesh_inv_height;
  return true;
}

bool ldk_renderer_terrain_material_resolve(LDKRenderer *renderer,
    LDKAssetManager *assets, LDKMaterialDesc const *material_desc,
    const LDKRendererTerrainSurfaceDesc *surfaces, u32 surface_count,
    LDKResourceMaterial *renderer_material,
    LDKResourceTexture *renderer_texture,
    LDKResourceTexture *renderer_normal_map,
    LDKResourceTexture *renderer_specular_map)
{
  if (!surfaces || surface_count == 0u ||
      surface_count > LDK_RENDERER_TERRAIN_SURFACE_COUNT)
  {
    return false;
  }

  /* Terrain carries mutable, generated surface state and must not mutate an
   * interned material shared with ordinary MeshSources. */
  if (!s_renderer_material_resolve_internal(renderer, assets, material_desc,
          renderer_material, renderer_texture, renderer_normal_map,
          renderer_specular_map, false))
  {
    return false;
  }

  LDKRendererMaterialResource *resource =
      ldki_renderer_material_get_resource(renderer, *renderer_material);
  if (!resource)
  {
    return false;
  }

  resource->desc.terrain = true;
  resource->desc.terrain_surface_count = surface_count;
  memcpy(resource->desc.terrain_surfaces, surfaces,
      (size_t)surface_count * sizeof(*surfaces));
  resource->selection = LDK_RENDERER_MATERIAL_SELECTION_TERRAIN;
  resource->render_key = (LDKRendererRenderKey)resource->selection;
  return true;
}

bool ldk_renderer_terrain_material_paint_set(
    LDKRenderer *renderer, LDKResourceMaterial material,
    LDKResourceTexture first, LDKResourceTexture second,
    Vec4 uv_transform)
{
  LDKRendererMaterialResource *resource =
      ldki_renderer_material_get_resource(renderer, material);
  if (!resource || !resource->desc.terrain) return false;
  const bool enabled = first.id != LDK_RHI_INVALID_RESOURCE &&
      second.id != LDK_RHI_INVALID_RESOURCE;
  if (enabled && (!ldk_renderer_texture_is_valid(renderer, first) ||
      !ldk_renderer_texture_is_valid(renderer, second))) return false;
  resource->desc.terrain_paint_enabled = enabled;
  resource->desc.terrain_paint_textures[0] = first;
  resource->desc.terrain_paint_textures[1] = second;
  resource->desc.terrain_paint_uv = uv_transform;
  return true;
}

LDKResourceMaterial ldk_renderer_material_null(void)
{
  return LDK_RESOURCE_MATERIAL_INVALID;
}

bool ldk_renderer_material_is_valid(
    LDKRenderer* renderer, LDKResourceMaterial material)
{
  return ldki_renderer_material_get_resource(renderer, material) != NULL;
}

static bool s_renderer_grow_material_cache(LDKRenderer* renderer)
{
  u32 new_capacity =
      renderer->material_capacity == 0 ? 64 : renderer->material_capacity * 2;
  size_t new_size =
      (size_t)new_capacity * sizeof(LDKRendererMaterialResource);
  LDKRendererMaterialResource* new_materials = renderer->materials == NULL
      ? (LDKRendererMaterialResource*)LDK_RENDERER_ALLOC(new_size)
      : (LDKRendererMaterialResource*)LDK_RENDERER_REALLOC(
            renderer->materials, new_size);

  if (new_materials == NULL)
  {
    return false;
  }

  memset(new_materials + renderer->material_capacity, 0,
      (size_t)(new_capacity - renderer->material_capacity) *
          sizeof(LDKRendererMaterialResource));

  renderer->materials = new_materials;
  renderer->material_capacity = new_capacity;
  return true;
}

static LDKRHIFilter s_renderer_material_filter_to_rhi(
    LDKMaterialTextureFilter filter)
{
  return filter == LDK_MATERIAL_TEXTURE_FILTER_LINEAR
      ? LDK_RHI_FILTER_LINEAR
      : LDK_RHI_FILTER_NEAREST;
}

static LDKRHIFilter s_renderer_material_mip_filter_to_rhi(
    LDKMaterialTextureMipFilter filter)
{
  switch (filter)
  {
  case LDK_MATERIAL_TEXTURE_MIP_FILTER_NEAREST:
    return LDK_RHI_FILTER_NEAREST;
  case LDK_MATERIAL_TEXTURE_MIP_FILTER_LINEAR:
    return LDK_RHI_FILTER_LINEAR;
  case LDK_MATERIAL_TEXTURE_MIP_FILTER_NONE:
  default:
    return LDK_RHI_FILTER_NONE;
  }
}

static LDKRHIWrap s_renderer_material_wrap_to_rhi(LDKMaterialTextureWrap wrap)
{
  switch (wrap)
  {
  case LDK_MATERIAL_TEXTURE_WRAP_REPEAT:
    return LDK_RHI_WRAP_REPEAT;
  case LDK_MATERIAL_TEXTURE_WRAP_MIRROR:
    return LDK_RHI_WRAP_MIRROR;
  case LDK_MATERIAL_TEXTURE_WRAP_CLAMP:
  default:
    return LDK_RHI_WRAP_CLAMP_TO_EDGE;
  }
}

static bool s_renderer_material_sampler_desc_equal(
    const LDKRHISamplerDesc *a, const LDKRHISamplerDesc *b)
{
  return a->min_filter == b->min_filter &&
         a->mag_filter == b->mag_filter &&
         a->mip_filter == b->mip_filter && a->wrap_u == b->wrap_u &&
         a->wrap_v == b->wrap_v && a->wrap_w == b->wrap_w &&
         a->anisotropy == b->anisotropy;
}

static bool s_renderer_grow_material_sampler_cache(LDKRenderer *renderer)
{
  u32 new_capacity = renderer->material_sampler_capacity == 0
      ? 8
      : renderer->material_sampler_capacity * 2;
  size_t new_size =
      (size_t)new_capacity * sizeof(LDKRendererMaterialSamplerResource);
  LDKRendererMaterialSamplerResource *new_samplers =
      renderer->material_samplers == NULL
      ? (LDKRendererMaterialSamplerResource *)LDK_RENDERER_ALLOC(new_size)
      : (LDKRendererMaterialSamplerResource *)LDK_RENDERER_REALLOC(
            renderer->material_samplers, new_size);

  if (new_samplers == NULL)
  {
    return false;
  }

  renderer->material_samplers = new_samplers;
  renderer->material_sampler_capacity = new_capacity;
  return true;
}

static LDKRHISampler s_renderer_material_sampler_get_or_create(
    LDKRenderer *renderer, const LDKRHISamplerDesc *desc)
{
  if (renderer == NULL || renderer->rhi == NULL || desc == NULL ||
      !ldk_rhi_is_valid_sampler_desc(desc))
  {
    return LDK_RHI_INVALID_RESOURCE;
  }

  for (u32 i = 0; i < renderer->material_sampler_count; ++i)
  {
    LDKRendererMaterialSamplerResource *resource =
        &renderer->material_samplers[i];
    if (s_renderer_material_sampler_desc_equal(&resource->desc, desc))
    {
      return resource->sampler;
    }
  }

  if (renderer->material_sampler_count == renderer->material_sampler_capacity &&
      !s_renderer_grow_material_sampler_cache(renderer))
  {
    return LDK_RHI_INVALID_RESOURCE;
  }

  LDKRHISampler sampler = ldk_rhi_sampler_create(renderer->rhi, desc);
  if (sampler == LDK_RHI_INVALID_RESOURCE)
  {
    return LDK_RHI_INVALID_RESOURCE;
  }

  LDKRendererMaterialSamplerResource *resource =
      &renderer->material_samplers[renderer->material_sampler_count++];
  resource->desc = *desc;
  resource->sampler = sampler;
  return sampler;
}

static bool s_renderer_material_type_is_textured(LDKMaterialType type)
{
  return type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT ||
         type == LDK_MATERIAL_TYPE_TEXTURED;
}

static bool s_renderer_material_type_is_lit(LDKMaterialType type)
{
  return type == LDK_MATERIAL_TYPE_TEXTURED ||
         type == LDK_MATERIAL_TYPE_VERTEX_COLOR;
}

static LDKRendererMaterialSelection s_renderer_material_selection(
    const LDKRendererMaterialDesc *desc)
{
  if (desc != NULL && desc->terrain)
  {
    return LDK_RENDERER_MATERIAL_SELECTION_TERRAIN;
  }

  switch (desc->type)
  {
    case LDK_MATERIAL_TYPE_TEXTURED_UNLIT:
      if (desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_CUTOUT)
      {
        return LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_UNLIT_CUTOUT;
      }
      return desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_BLEND
          ? LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_UNLIT_BLEND
          : LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_UNLIT;
    case LDK_MATERIAL_TYPE_TEXTURED:
      if (desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_CUTOUT)
      {
        return LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_CUTOUT;
      }
      return desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_BLEND
          ? LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_BLEND
          : LDK_RENDERER_MATERIAL_SELECTION_TEXTURED;
    case LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT:
      if (desc->vegetation)
      {
        return LDK_RENDERER_MATERIAL_SELECTION_VEGETATION_UNLIT;
      }
      return desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_BLEND
          ? LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR_UNLIT_BLEND
          : LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR_UNLIT;
    case LDK_MATERIAL_TYPE_VERTEX_COLOR:
      if (desc->vegetation)
      {
        return LDK_RENDERER_MATERIAL_SELECTION_VEGETATION;
      }
      return desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_BLEND
          ? LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR_BLEND
          : LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR;
    case LDK_MATERIAL_TYPE_INVALID:
    default:
      return LDK_RENDERER_MATERIAL_SELECTION_INVALID;
  }
}

static LDKRendererRenderKey s_renderer_material_render_key(
    LDKRendererMaterialSelection selection)
{
  return (LDKRendererRenderKey)selection;
}

static bool s_renderer_material_desc_is_valid(
    LDKRenderer* renderer, LDKRendererMaterialDesc const* desc)
{
  if (desc && desc->vegetation_dithered_opacity &&
      (!desc->vegetation || desc->terrain || desc->vegetation_textured ||
       desc->vegetation_mesh_height || desc->tree_wind ||
       (desc->type != LDK_MATERIAL_TYPE_VERTEX_COLOR &&
        desc->type != LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT) ||
       desc->alpha_mode != LDK_MATERIAL_ALPHA_MODE_OPAQUE ||
       !isfinite(desc->vegetation_bottom_opacity) ||
       desc->vegetation_bottom_opacity < 0.0f ||
       desc->vegetation_bottom_opacity > 1.0f ||
       !isfinite(desc->vegetation_bottom_fade_range) ||
       desc->vegetation_bottom_fade_range < 0.0f ||
       desc->vegetation_bottom_fade_range > 1.0f))
    return false;
  if (desc && desc->terrain)
  {
    if (desc->terrain_surface_count == 0u ||
        desc->terrain_surface_count > LDK_RENDERER_TERRAIN_SURFACE_COUNT)
    {
      return false;
    }
    float previous = -INFINITY;
    for (u32 i = 0u; i < desc->terrain_surface_count; ++i)
    {
      const LDKRendererTerrainSurfaceDesc *surface =
          &desc->terrain_surfaces[i];
      if (!isfinite(surface->min_height) ||
          !isfinite(surface->blend_width) || surface->blend_width < 0.0f ||
          !isfinite(surface->texture_weight) ||
          surface->texture_weight < 0.0f || surface->texture_weight > 1.0f ||
          !isfinite(surface->min_slope_degrees) ||
          surface->min_slope_degrees < 0.0f ||
          surface->min_slope_degrees > 90.0f ||
          !isfinite(surface->slope_blend_degrees) ||
          surface->slope_blend_degrees < 0.0f ||
          surface->slope_blend_degrees > 90.0f ||
          (!surface->use_slope && surface->min_height < previous) ||
          !isfinite(surface->atlas_rect.x) ||
          !isfinite(surface->atlas_rect.y) ||
          !isfinite(surface->atlas_rect.z) ||
          !isfinite(surface->atlas_rect.w) ||
          !isfinite(surface->uv_scale.x) ||
          !isfinite(surface->uv_scale.y))
      {
        return false;
      }
      if (!surface->use_slope)
        previous = surface->min_height;
    }
  }
  if (desc == NULL || !ldk_material_type_is_valid(desc->type))
  {
    return false;
  }
  if (desc->vegetation &&
      ((desc->type != LDK_MATERIAL_TYPE_VERTEX_COLOR &&
           desc->type != LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT) ||
          desc->alpha_mode != LDK_MATERIAL_ALPHA_MODE_OPAQUE))
  {
    return false;
  }

  bool textured = s_renderer_material_type_is_textured(desc->type);
  if ((desc->alpha_mode != LDK_MATERIAL_ALPHA_MODE_OPAQUE &&
          desc->alpha_mode != LDK_MATERIAL_ALPHA_MODE_CUTOUT &&
          desc->alpha_mode != LDK_MATERIAL_ALPHA_MODE_BLEND) ||
      (desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_CUTOUT && !textured) ||
      (desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_CUTOUT &&
          (!isfinite(desc->alpha_cutoff) || desc->alpha_cutoff < 0.0f ||
              desc->alpha_cutoff > 1.0f)))
  {
    return false;
  }

  if ((textured || desc->vegetation_textured) &&
      !ldk_renderer_texture_is_valid(renderer, desc->texture))
  {
    return false;
  }
  if (textured)
  {
    for (u32 i = 0; i < LDK_MATERIAL_ADDITIONAL_TEXTURE_COUNT; ++i)
    {
      if (desc->additional_textures[i].id != LDK_RHI_INVALID_RESOURCE &&
          !ldk_renderer_texture_is_valid(
              renderer, desc->additional_textures[i]))
      {
        return false;
      }
    }
  }

  if (desc->type == LDK_MATERIAL_TYPE_VERTEX_COLOR &&
      desc->additional_textures[LDK_MATERIAL_TEXTURE_SLOT_AO - 3u].id !=
          LDK_RHI_INVALID_RESOURCE &&
      !ldk_renderer_texture_is_valid(renderer,
          desc->additional_textures[LDK_MATERIAL_TEXTURE_SLOT_AO - 3u]))
    return false;

  if (!s_renderer_material_type_is_lit(desc->type))
  {
    return isfinite(desc->vegetation_curvature) &&
           desc->vegetation_curvature >= 0.0f &&
           isfinite(desc->vegetation_wind_strength) &&
           desc->vegetation_wind_strength >= 0.0f &&
           isfinite(desc->vegetation_wind_speed) &&
           desc->vegetation_wind_speed >= 0.0f &&
           isfinite(desc->vegetation_wind_direction) &&
           isfinite(desc->vegetation_interaction_recovery_time) &&
           desc->vegetation_interaction_recovery_time >= 0.0f;
  }

  if ((desc->normal_map.id != LDK_RHI_INVALID_RESOURCE &&
          !ldk_renderer_texture_is_valid(renderer, desc->normal_map)) ||
      (desc->specular_map.id != LDK_RHI_INVALID_RESOURCE &&
          !ldk_renderer_texture_is_valid(renderer, desc->specular_map)))
  {
    return false;
  }

  return isfinite(desc->specular) && desc->specular >= 0.0f &&
         isfinite(desc->shininess) && desc->shininess >= 0.0f &&
         isfinite(desc->emission) && desc->emission >= 0.0f &&
         isfinite(desc->emission_fog_resistance) &&
         desc->emission_fog_resistance >= 0.0f &&
         desc->emission_fog_resistance <= 1.0f &&
         isfinite(desc->normal_strength) && desc->normal_strength >= 0.0f &&
         isfinite(desc->metallic) && desc->metallic >= 0.0f &&
         desc->metallic <= 1.0f &&
         isfinite(desc->ao_strength) && desc->ao_strength >= 0.0f &&
         desc->ao_strength <= 1.0f &&
         isfinite(desc->vegetation_curvature) &&
         desc->vegetation_curvature >= 0.0f &&
         isfinite(desc->vegetation_wind_strength) &&
         desc->vegetation_wind_strength >= 0.0f &&
         isfinite(desc->vegetation_wind_speed) &&
         desc->vegetation_wind_speed >= 0.0f &&
         isfinite(desc->vegetation_wind_direction) &&
         isfinite(desc->vegetation_interaction_recovery_time) &&
         desc->vegetation_interaction_recovery_time >= 0.0f;
}

LDKResourceMaterial ldk_renderer_material_create(
    LDKRenderer* renderer, LDKRendererMaterialDesc const* desc)
{
  LDKResourceMaterial invalid = ldk_renderer_material_null();

  if (renderer == NULL || !renderer->is_initialized ||
      !s_renderer_material_desc_is_valid(renderer, desc))
  {
    return invalid;
  }

  if (renderer->material_count == renderer->material_capacity &&
      !s_renderer_grow_material_cache(renderer))
  {
    return invalid;
  }

  bool lit = s_renderer_material_type_is_lit(desc->type);
  u32 index = renderer->material_count;
  LDKRendererMaterialResource* resource = &renderer->materials[index];
  memset(resource, 0, sizeof(*resource));
  resource->desc.type = desc->type;
  resource->desc.color = desc->color;
  resource->desc.texture =
      (s_renderer_material_type_is_textured(desc->type) ||
          desc->vegetation_textured)
      ? desc->texture
      : ldk_renderer_texture_null();
  resource->desc.alpha_mode = desc->alpha_mode;
  resource->desc.occlusion_reveal = desc->occlusion_reveal;
  resource->desc.alpha_cutoff =
      desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_CUTOUT
      ? desc->alpha_cutoff
      : 0.5f;
  resource->desc.normal_map =
      lit ? desc->normal_map : ldk_renderer_texture_null();
  resource->desc.specular_map =
      lit ? desc->specular_map : ldk_renderer_texture_null();
  for (u32 i = 0; i < LDK_MATERIAL_ADDITIONAL_TEXTURE_COUNT; ++i)
  {
    resource->desc.additional_textures[i] =
        (s_renderer_material_type_is_textured(desc->type) ||
            (lit && i + 3u == LDK_MATERIAL_TEXTURE_SLOT_AO))
        ? desc->additional_textures[i]
        : ldk_renderer_texture_null();
  }
  resource->desc.specular = lit ? desc->specular : 0.0f;
  resource->desc.shininess =
      lit && desc->shininess != 0.0f ? desc->shininess : 32.0f;
  resource->desc.emission = lit ? desc->emission : 0.0f;
  resource->desc.emission_fog_resistance =
      lit ? desc->emission_fog_resistance : 0.0f;
  resource->desc.normal_strength = lit && desc->normal_strength != 0.0f
      ? desc->normal_strength : 1.0f;
  resource->desc.emission_color = lit ? desc->emission_color : 0u;
  resource->desc.metallic = lit ? desc->metallic : 0.0f;
  resource->desc.ao_strength = lit ? desc->ao_strength : 0.0f;
  resource->desc.vegetation_curvature = desc->vegetation_curvature;
  resource->desc.vegetation_wind_strength = desc->vegetation_wind_strength;
  resource->desc.vegetation_wind_speed = desc->vegetation_wind_speed;
  resource->desc.vegetation_wind_direction = desc->vegetation_wind_direction;
  resource->desc.vegetation_interaction_recovery_time =
      desc->vegetation_interaction_recovery_time;
  resource->desc.vegetation = desc->vegetation;
  resource->desc.vegetation_instance_bottom_color =
      desc->vegetation && desc->vegetation_instance_bottom_color;
  resource->desc.vegetation_dithered_opacity = desc->vegetation_dithered_opacity &&
      desc->vegetation_bottom_opacity < 1.0f &&
      desc->vegetation_bottom_fade_range > 0.0f;
  resource->desc.vegetation_bottom_opacity = desc->vegetation_bottom_opacity;
  resource->desc.vegetation_bottom_fade_range = desc->vegetation_bottom_fade_range;
  resource->desc.vegetation_textured = desc->vegetation_textured;
  resource->desc.vegetation_mesh_height = desc->vegetation_mesh_height;
  resource->desc.tree_wind = desc->tree_wind;
  resource->desc.vegetation_mesh_min_y = desc->vegetation_mesh_min_y;
  resource->desc.vegetation_mesh_inv_height =
      desc->vegetation_mesh_inv_height;
  resource->desc.terrain = desc->terrain;
  resource->desc.terrain_surface_count = desc->terrain_surface_count;
  resource->desc.terrain_paint_uv = desc->terrain_paint_uv;
  resource->desc.terrain_paint_enabled = desc->terrain_paint_enabled;
  memcpy(resource->desc.terrain_paint_textures, desc->terrain_paint_textures,
      sizeof(desc->terrain_paint_textures));
  if (desc->terrain_surface_count <= LDK_RENDERER_TERRAIN_SURFACE_COUNT)
  {
    memcpy(resource->desc.terrain_surfaces, desc->terrain_surfaces,
        sizeof(resource->desc.terrain_surfaces));
  }
  resource->selection = s_renderer_material_selection(&resource->desc);
  resource->render_key = s_renderer_material_render_key(resource->selection);
  resource->texture_sampler = LDK_RHI_INVALID_RESOURCE;
  for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
  {
    resource->texture_samplers[slot] = LDK_RHI_INVALID_RESOURCE;
    resource->texture_uv_scales[slot] = (Vec2){1.0f, 1.0f};
    resource->texture_uv_offsets[slot] = (Vec2){0.0f, 0.0f};
  }
  resource->owns_additional_textures = false;
  resource->ref_count = 1;
  resource->uv_scale = (Vec2){1.0f, 1.0f};
  resource->uv_offset = (Vec2){0.0f, 0.0f};
  resource->alive = true;
  renderer->material_count += 1;

  LDKResourceMaterial material = {0};
  material.id = (LDKRHIResource)(index + 1u);
  return material;
}

void ldk_renderer_material_destroy(
    LDKRenderer* renderer, LDKResourceMaterial material)
{
  LDKRendererMaterialResource* resource =
      ldki_renderer_material_get_resource(renderer, material);
  if (resource == NULL)
  {
    return;
  }

  if (resource->ref_count > 1)
  {
    --resource->ref_count;
    return;
  }
  if (resource->owns_additional_textures)
  {
    for (u32 i = 0; i < LDK_MATERIAL_ADDITIONAL_TEXTURE_COUNT; ++i)
    {
      ldk_renderer_image_release(
          renderer, resource->desc.additional_textures[i]);
    }
  }
  memset(resource, 0, sizeof(*resource));
}

LDKResourceMaterial ldk_renderer_material_default_get(LDKRenderer* renderer)
{
  if (renderer == NULL || !renderer->is_initialized ||
      !ldk_renderer_material_is_valid(renderer, renderer->default_material))
  {
    return ldk_renderer_material_null();
  }

  return renderer->default_material;
}

void ldki_renderer_destroy_material_resources(LDKRenderer* renderer)
{
  if (renderer == NULL)
  {
    return;
  }

  for (u32 i = 0; i < renderer->material_count; i++)
  {
    LDKResourceMaterial material = {0};
    material.id = (LDKRHIResource)(i + 1u);
    renderer->materials[i].ref_count = 1;
    ldk_renderer_material_destroy(renderer, material);
  }

  LDK_RENDERER_FREE(renderer->materials);
  renderer->materials = NULL;
  renderer->material_count = 0;
  renderer->material_capacity = 0;
}

void ldki_renderer_destroy_material_samplers(LDKRenderer *renderer)
{
  if (renderer == NULL)
  {
    return;
  }

  if (renderer->rhi != NULL)
  {
    for (u32 i = 0; i < renderer->material_sampler_count; ++i)
    {
      LDKRHISampler sampler = renderer->material_samplers[i].sampler;
      if (sampler != LDK_RHI_INVALID_RESOURCE)
      {
        ldk_rhi_sampler_destroy(renderer->rhi, sampler);
      }
    }
  }

  LDK_RENDERER_FREE(renderer->material_samplers);
  renderer->material_samplers = NULL;
  renderer->material_sampler_count = 0;
  renderer->material_sampler_capacity = 0;
}
