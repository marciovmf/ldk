#include <ldk_material.h>

#include <math.h>
#include <string.h>

#define LDK_MATERIAL_HASH_OFFSET 14695981039346656037ull
#define LDK_MATERIAL_HASH_PRIME 1099511628211ull

static u64 s_material_hash_u32(u64 hash, u32 value)
{
  for (u32 i = 0; i < 4; i++)
  {
    hash ^= (u8)(value & 0xffu);
    hash *= LDK_MATERIAL_HASH_PRIME;
    value >>= 8;
  }

  return hash;
}

static u64 s_material_hash_float(u64 hash, float value)
{
  u32 bits = 0;
  if (value == 0.0f)
  {
    value = 0.0f;
  }
  memcpy(&bits, &value, sizeof(bits));
  return s_material_hash_u32(hash, bits);
}

static bool s_material_asset_image_equal(LDKAssetImage a, LDKAssetImage b)
{
  return a.h.index == b.h.index && a.h.version == b.h.version;
}

static bool s_material_type_is_textured(LDKMaterialType type)
{
  return type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT ||
         type == LDK_MATERIAL_TYPE_TEXTURED;
}

static bool s_material_type_is_lit(LDKMaterialType type)
{
  return type == LDK_MATERIAL_TYPE_TEXTURED ||
         type == LDK_MATERIAL_TYPE_VERTEX_COLOR;
}

static bool s_material_alpha_mode_is_valid(LDKMaterialAlphaMode mode)
{
  return mode == LDK_MATERIAL_ALPHA_MODE_OPAQUE ||
         mode == LDK_MATERIAL_ALPHA_MODE_CUTOUT ||
         mode == LDK_MATERIAL_ALPHA_MODE_BLEND;
}

static bool s_material_texture_sampling_is_valid(
    const LDKMaterialTexturedArgs *textured)
{
  if (textured == NULL ||
      (textured->filter != LDK_MATERIAL_TEXTURE_FILTER_NEAREST &&
          textured->filter != LDK_MATERIAL_TEXTURE_FILTER_LINEAR) ||
      (textured->mip_filter != LDK_MATERIAL_TEXTURE_MIP_FILTER_NONE &&
          textured->mip_filter != LDK_MATERIAL_TEXTURE_MIP_FILTER_NEAREST &&
          textured->mip_filter != LDK_MATERIAL_TEXTURE_MIP_FILTER_LINEAR) ||
      (textured->wrap_u != LDK_MATERIAL_TEXTURE_WRAP_REPEAT &&
          textured->wrap_u != LDK_MATERIAL_TEXTURE_WRAP_CLAMP &&
          textured->wrap_u != LDK_MATERIAL_TEXTURE_WRAP_MIRROR) ||
      (textured->wrap_v != LDK_MATERIAL_TEXTURE_WRAP_REPEAT &&
          textured->wrap_v != LDK_MATERIAL_TEXTURE_WRAP_CLAMP &&
          textured->wrap_v != LDK_MATERIAL_TEXTURE_WRAP_MIRROR) ||
      (textured->anisotropy > 16u ||
          (textured->anisotropy & (textured->anisotropy - 1u)) != 0u) ||
      !isfinite(textured->uv_scale.x) || !isfinite(textured->uv_scale.y) ||
      !isfinite(textured->uv_offset.x) || !isfinite(textured->uv_offset.y))
  {
    return false;
  }

  return true;
}

static float s_material_shininess(float shininess)
{
  return shininess == 0.0f ? 32.0f : shininess;
}

bool ldk_material_type_is_valid(LDKMaterialType type)
{
  return type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT ||
         type == LDK_MATERIAL_TYPE_TEXTURED ||
         type == LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT ||
         type == LDK_MATERIAL_TYPE_VERTEX_COLOR;
}

bool ldk_material_desc_defaults(LDKMaterialType type, LDKMaterialDesc *out_desc)
{
  if (out_desc == NULL)
  {
    return false;
  }

  memset(out_desc, 0, sizeof(*out_desc));

  if (!ldk_material_type_is_valid(type))
  {
    return false;
  }

  out_desc->type = type;
  out_desc->surface.specular = 0.0f;
  out_desc->surface.shininess = 32.0f;
  out_desc->surface.emission = 0.0f;
  out_desc->surface.emission_fog_resistance = 0.0f;
  out_desc->surface.normal_strength = 1.0f;
  out_desc->alpha_mode = LDK_MATERIAL_ALPHA_MODE_OPAQUE;
  out_desc->alpha_cutoff = 0.5f;
  out_desc->surface.normal_map.h = x_handle_null();
  out_desc->surface.specular_map.h = x_handle_null();
  for (u32 i = 0; i < LDK_MATERIAL_ADDITIONAL_TEXTURE_COUNT; ++i)
  {
    out_desc->additional_textures[i].h = x_handle_null();
  }
  for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
  {
    out_desc->texture_atlases[slot].h = x_handle_null();
  }

  if (type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT ||
      type == LDK_MATERIAL_TYPE_TEXTURED)
  {
    out_desc->args.textured.texture.h = x_handle_null();
    out_desc->args.textured.filter = LDK_MATERIAL_TEXTURE_FILTER_NEAREST;
    out_desc->args.textured.mip_filter = LDK_MATERIAL_TEXTURE_MIP_FILTER_NONE;
    out_desc->args.textured.wrap_u = LDK_MATERIAL_TEXTURE_WRAP_CLAMP;
    out_desc->args.textured.wrap_v = LDK_MATERIAL_TEXTURE_WRAP_CLAMP;
    out_desc->args.textured.uv_scale = (Vec2){1.0f, 1.0f};
    out_desc->args.textured.uv_offset = (Vec2){0.0f, 0.0f};
    out_desc->args.textured.color = 0xffffffffu;
  }
  else
  {
    out_desc->args.vertex_color.color = 0xffffffffu;
  }

  return true;
}

LDKMaterialTextureSettings ldk_material_texture_settings_get(
    LDKMaterialDesc const *desc, u32 slot)
{
  LDKMaterialTextureSettings settings = {0};
  settings.wrap_u = settings.wrap_v = LDK_MATERIAL_TEXTURE_WRAP_CLAMP;
  settings.uv_scale = (Vec2){1.0f, 1.0f};
  if (!desc || slot >= LDK_MATERIAL_TEXTURE_SLOT_COUNT)
    return settings;
  if (desc->texture_settings[slot].independent)
    return desc->texture_settings[slot];
  if (s_material_type_is_textured(desc->type))
  {
    settings.filter = desc->args.textured.filter;
    settings.mip_filter = desc->args.textured.mip_filter;
    settings.anisotropy = desc->args.textured.anisotropy;
    settings.wrap_u = desc->args.textured.wrap_u;
    settings.wrap_v = desc->args.textured.wrap_v;
    settings.uv_scale = desc->args.textured.uv_scale;
    settings.uv_offset = desc->args.textured.uv_offset;
  }
  return settings;
}

bool ldk_material_desc_is_valid(LDKMaterialDesc const *desc)
{
  if (desc == NULL || !ldk_material_type_is_valid(desc->type))
  {
    return false;
  }

  if (!s_material_alpha_mode_is_valid(desc->alpha_mode) ||
      (desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_CUTOUT &&
          !s_material_type_is_textured(desc->type)) ||
      (desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_CUTOUT &&
          (!isfinite(desc->alpha_cutoff) || desc->alpha_cutoff < 0.0f ||
              desc->alpha_cutoff > 1.0f)))
  {
    return false;
  }

  if (s_material_type_is_textured(desc->type) &&
      !s_material_texture_sampling_is_valid(&desc->args.textured))
  {
    return false;
  }

  if (desc->texture_slot_mask & ~((1u << LDK_MATERIAL_TEXTURE_SLOT_COUNT) - 1u))
    return false;
  for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
  {
    bool has_atlas = !x_handle_is_null(desc->texture_atlases[slot].h);
    bool has_image = !x_handle_is_null(ldk_material_texture_slot_get(desc, slot).h);
    if ((has_atlas && has_image) || (!has_atlas && desc->texture_regions[slot]))
      return false;
    if (!desc->texture_settings[slot].independent)
      continue;
    LDKMaterialTextureSettings settings = desc->texture_settings[slot];
    LDKMaterialTexturedArgs args = {0};
    args.filter = settings.filter;
    args.mip_filter = settings.mip_filter;
    args.anisotropy = settings.anisotropy;
    args.wrap_u = settings.wrap_u;
    args.wrap_v = settings.wrap_v;
    args.uv_scale = settings.uv_scale;
    args.uv_offset = settings.uv_offset;
    if (!s_material_texture_sampling_is_valid(&args))
      return false;
  }

  if (!s_material_type_is_lit(desc->type))
  {
    return true;
  }

  return isfinite(desc->surface.specular) && desc->surface.specular >= 0.0f &&
         isfinite(desc->surface.shininess) && desc->surface.shininess >= 0.0f &&
         isfinite(desc->surface.emission) && desc->surface.emission >= 0.0f &&
         isfinite(desc->surface.emission_fog_resistance) &&
         desc->surface.emission_fog_resistance >= 0.0f &&
         desc->surface.emission_fog_resistance <= 1.0f &&
         isfinite(desc->surface.normal_strength) &&
         desc->surface.normal_strength >= 0.0f &&
         isfinite(desc->surface.metallic) && desc->surface.metallic >= 0.0f &&
         desc->surface.metallic <= 1.0f &&
         isfinite(desc->surface.ao_strength) && desc->surface.ao_strength >= 0.0f &&
         desc->surface.ao_strength <= 1.0f;
}

LDKAssetImage ldk_material_texture_slot_get(
    LDKMaterialDesc const *desc, u32 slot)
{
  LDKAssetImage null_image = {0};
  null_image.h = x_handle_null();

  if (desc == NULL || slot >= LDK_MATERIAL_TEXTURE_SLOT_COUNT)
  {
    return null_image;
  }

  switch (slot)
  {
  case LDK_MATERIAL_TEXTURE_SLOT_ALBEDO:
    /* Vertex-color materials share this union storage with color; it does
     * not contain an image handle for these material types. */
    return s_material_type_is_textured(desc->type)
        ? desc->args.textured.texture : null_image;
  case LDK_MATERIAL_TEXTURE_SLOT_NORMAL:
    return desc->surface.normal_map;
  case LDK_MATERIAL_TEXTURE_SLOT_SPECULAR:
    return desc->surface.specular_map;
  default:
    return desc->additional_textures[slot - 3u];
  }
}

bool ldk_material_texture_slot_set(
    LDKMaterialDesc *desc, u32 slot, LDKAssetImage image)
{
  if (desc == NULL || slot >= LDK_MATERIAL_TEXTURE_SLOT_COUNT)
  {
    return false;
  }

  desc->texture_atlases[slot].h = x_handle_null();
  desc->texture_regions[slot] = 0;
  switch (slot)
  {
  case LDK_MATERIAL_TEXTURE_SLOT_ALBEDO:
    desc->args.textured.texture = image;
    break;
  case LDK_MATERIAL_TEXTURE_SLOT_NORMAL:
    desc->surface.normal_map = image;
    break;
  case LDK_MATERIAL_TEXTURE_SLOT_SPECULAR:
    desc->surface.specular_map = image;
    break;
  default:
    desc->additional_textures[slot - 3u] = image;
    break;
  }

  return true;
}

bool ldk_material_texture_atlas_set(LDKMaterialDesc *desc,
    u32 slot, LDKAssetTextureAtlas atlas, u64 region)
{
  if (!desc || slot >= LDK_MATERIAL_TEXTURE_SLOT_COUNT ||
      (slot == LDK_MATERIAL_TEXTURE_SLOT_ALBEDO &&
          !s_material_type_is_textured(desc->type)))
  {
    return false;
  }
  LDKAssetImage image = {x_handle_null()};
  if (!ldk_material_texture_slot_set(desc, slot, image))
  {
    return false;
  }
  desc->texture_atlases[slot] = atlas;
  desc->texture_regions[slot] = region;
  return true;
}

bool ldk_material_desc_equal(LDKMaterialDesc const *a, LDKMaterialDesc const *b)
{
  if (!ldk_material_desc_is_valid(a) || !ldk_material_desc_is_valid(b) ||
      a->type != b->type)
  {
    return false;
  }

  if (a->texture_slot_mask != b->texture_slot_mask)
    return false;
  for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
  {
    if (a->texture_atlases[slot].h.index != b->texture_atlases[slot].h.index ||
        a->texture_atlases[slot].h.version != b->texture_atlases[slot].h.version ||
        a->texture_regions[slot] != b->texture_regions[slot])
      return false;
    LDKMaterialTextureSettings x = ldk_material_texture_settings_get(a, slot);
    LDKMaterialTextureSettings y = ldk_material_texture_settings_get(b, slot);
    if (x.filter != y.filter || x.mip_filter != y.mip_filter ||
        (x.anisotropy > 1u ? x.anisotropy : 0u) !=
            (y.anisotropy > 1u ? y.anisotropy : 0u) ||
        x.wrap_u != y.wrap_u || x.wrap_v != y.wrap_v ||
        x.uv_scale.x != y.uv_scale.x || x.uv_scale.y != y.uv_scale.y ||
        x.uv_offset.x != y.uv_offset.x || x.uv_offset.y != y.uv_offset.y)
      return false;
  }

  bool equal = a->occlusion_reveal == b->occlusion_reveal &&
      a->alpha_mode == b->alpha_mode &&
      (a->alpha_mode != LDK_MATERIAL_ALPHA_MODE_CUTOUT ||
          a->alpha_cutoff == b->alpha_cutoff);
  if (!equal)
  {
    return false;
  }

  if (a->type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT ||
      a->type == LDK_MATERIAL_TYPE_TEXTURED)
  {
    equal = s_material_asset_image_equal(
                a->args.textured.texture, b->args.textured.texture) &&
            a->args.textured.filter == b->args.textured.filter &&
            a->args.textured.mip_filter == b->args.textured.mip_filter &&
            (a->args.textured.anisotropy > 1u ? a->args.textured.anisotropy : 0u) ==
                (b->args.textured.anisotropy > 1u ? b->args.textured.anisotropy : 0u) &&
            a->args.textured.wrap_u == b->args.textured.wrap_u &&
            a->args.textured.wrap_v == b->args.textured.wrap_v &&
            a->args.textured.uv_scale.x == b->args.textured.uv_scale.x &&
            a->args.textured.uv_scale.y == b->args.textured.uv_scale.y &&
            a->args.textured.uv_offset.x == b->args.textured.uv_offset.x &&
            a->args.textured.uv_offset.y == b->args.textured.uv_offset.y &&
            a->args.textured.color == b->args.textured.color;
  }
  else
  {
    equal = a->args.vertex_color.color == b->args.vertex_color.color;
  }

  if (equal && s_material_type_is_textured(a->type))
  {
    for (u32 i = 0; i < LDK_MATERIAL_ADDITIONAL_TEXTURE_COUNT; ++i)
    {
      if (!s_material_asset_image_equal(
              a->additional_textures[i], b->additional_textures[i]))
      {
        equal = false;
        break;
      }
    }
  }

  if (equal && a->type == LDK_MATERIAL_TYPE_VERTEX_COLOR)
  {
    equal = s_material_asset_image_equal(
        a->additional_textures[LDK_MATERIAL_TEXTURE_SLOT_AO - 3u],
        b->additional_textures[LDK_MATERIAL_TEXTURE_SLOT_AO - 3u]);
  }

  if (equal && a->type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT)
  {
    equal = s_material_asset_image_equal(
                a->surface.normal_map, b->surface.normal_map) &&
        s_material_asset_image_equal(
            a->surface.specular_map, b->surface.specular_map);
  }

  if (!equal || !s_material_type_is_lit(a->type))
  {
    return equal;
  }

  return a->surface.specular == b->surface.specular &&
         s_material_shininess(a->surface.shininess) ==
             s_material_shininess(b->surface.shininess) &&
         a->surface.emission == b->surface.emission &&
         a->surface.emission_fog_resistance == b->surface.emission_fog_resistance &&
         (a->surface.normal_strength == 0.0f ? 1.0f : a->surface.normal_strength) ==
             (b->surface.normal_strength == 0.0f ? 1.0f : b->surface.normal_strength) &&
         a->surface.emission_color == b->surface.emission_color &&
         a->surface.metallic == b->surface.metallic &&
         a->surface.ao_strength == b->surface.ao_strength &&
         s_material_asset_image_equal(
             a->surface.normal_map, b->surface.normal_map) &&
         s_material_asset_image_equal(
             a->surface.specular_map, b->surface.specular_map);
}

u64 ldk_material_desc_hash(LDKMaterialDesc const *desc)
{
  if (!ldk_material_desc_is_valid(desc))
  {
    return 0;
  }

  u64 hash = LDK_MATERIAL_HASH_OFFSET;
  hash = s_material_hash_u32(hash, (u32)desc->type);
  hash = s_material_hash_u32(hash, desc->texture_slot_mask);
  for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
  {
    hash = s_material_hash_u32(hash, desc->texture_atlases[slot].h.index);
    hash = s_material_hash_u32(hash, desc->texture_atlases[slot].h.version);
    hash = s_material_hash_u32(hash, (u32)desc->texture_regions[slot]);
    hash = s_material_hash_u32(hash, (u32)(desc->texture_regions[slot] >> 32));
    LDKMaterialTextureSettings settings =
        ldk_material_texture_settings_get(desc, slot);
    hash = s_material_hash_u32(hash, (u32)settings.filter);
    hash = s_material_hash_u32(hash, (u32)settings.mip_filter);
    hash = s_material_hash_u32(hash, settings.anisotropy > 1u ? settings.anisotropy : 0u);
    hash = s_material_hash_u32(hash, (u32)settings.wrap_u);
    hash = s_material_hash_u32(hash, (u32)settings.wrap_v);
    hash = s_material_hash_float(hash, settings.uv_scale.x);
    hash = s_material_hash_float(hash, settings.uv_scale.y);
    hash = s_material_hash_float(hash, settings.uv_offset.x);
    hash = s_material_hash_float(hash, settings.uv_offset.y);
  }

  hash = s_material_hash_u32(hash, (u32)desc->alpha_mode);
  hash = s_material_hash_u32(hash, desc->occlusion_reveal ? 1u : 0u);
  if (desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_CUTOUT)
  {
    hash = s_material_hash_float(hash, desc->alpha_cutoff);
  }

  if (desc->type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT ||
      desc->type == LDK_MATERIAL_TYPE_TEXTURED)
  {
    hash = s_material_hash_u32(hash, desc->args.textured.texture.h.index);
    hash = s_material_hash_u32(hash, desc->args.textured.texture.h.version);
    hash = s_material_hash_u32(hash, (u32)desc->args.textured.filter);
    hash = s_material_hash_u32(hash, (u32)desc->args.textured.mip_filter);
    hash = s_material_hash_u32(hash, desc->args.textured.anisotropy > 1u ? desc->args.textured.anisotropy : 0u);
    hash = s_material_hash_u32(hash, (u32)desc->args.textured.wrap_u);
    hash = s_material_hash_u32(hash, (u32)desc->args.textured.wrap_v);
    hash = s_material_hash_float(hash, desc->args.textured.uv_scale.x);
    hash = s_material_hash_float(hash, desc->args.textured.uv_scale.y);
    hash = s_material_hash_float(hash, desc->args.textured.uv_offset.x);
    hash = s_material_hash_float(hash, desc->args.textured.uv_offset.y);
    hash = s_material_hash_u32(hash, desc->args.textured.color);
    for (u32 i = 0; i < LDK_MATERIAL_ADDITIONAL_TEXTURE_COUNT; ++i)
    {
      hash = s_material_hash_u32(
          hash, desc->additional_textures[i].h.index);
      hash = s_material_hash_u32(
          hash, desc->additional_textures[i].h.version);
    }
  }
  else
  {
    hash = s_material_hash_u32(hash, desc->args.vertex_color.color);
    if (desc->type == LDK_MATERIAL_TYPE_VERTEX_COLOR)
    {
      LDKAssetImage ao = desc->additional_textures[LDK_MATERIAL_TEXTURE_SLOT_AO - 3u];
      hash = s_material_hash_u32(hash, ao.h.index);
      hash = s_material_hash_u32(hash, ao.h.version);
    }
  }

  if (desc->type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT)
  {
    hash = s_material_hash_u32(hash, desc->surface.normal_map.h.index);
    hash = s_material_hash_u32(hash, desc->surface.normal_map.h.version);
    hash = s_material_hash_u32(hash, desc->surface.specular_map.h.index);
    hash = s_material_hash_u32(hash, desc->surface.specular_map.h.version);
  }

  if (s_material_type_is_lit(desc->type))
  {
    hash = s_material_hash_float(hash, desc->surface.specular);
    hash = s_material_hash_float(
        hash, s_material_shininess(desc->surface.shininess));
    hash = s_material_hash_float(hash, desc->surface.emission);
    hash = s_material_hash_float(hash, desc->surface.emission_fog_resistance);
    hash = s_material_hash_float(hash, desc->surface.normal_strength == 0.0f
        ? 1.0f : desc->surface.normal_strength);
    hash = s_material_hash_u32(hash, desc->surface.emission_color);
    hash = s_material_hash_float(hash, desc->surface.metallic);
    hash = s_material_hash_float(hash, desc->surface.ao_strength);
    hash = s_material_hash_u32(hash, desc->surface.normal_map.h.index);
    hash = s_material_hash_u32(hash, desc->surface.normal_map.h.version);
    hash = s_material_hash_u32(hash, desc->surface.specular_map.h.index);
    hash = s_material_hash_u32(hash, desc->surface.specular_map.h.version);
  }

  return hash;
}
