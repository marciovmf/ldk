#include <ldk_material_io.h>
#include <ldk.h>

#include <inttypes.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Extending materials:
 * - Add typed parameters to LDKMaterialDesc; give new material types stable IDs.
 * - Update defaults, validation, equality and hashing for every new field.
 *   Equality drives shared-asset revision changes and renderer updates.
 * - Extend material read/write and inspector controls. Default absent fields
 *   so existing files remain compatible.
 * - Extend renderer resolution, bindings, shaders and render selection as needed.
 *   Additional maps require matching texture acquisition/release and suitable
 *   fallbacks (e.g. a neutral normal map).
 *
 * Asset paths, sharing and revision tracking remain unchanged. As the parameter
 * set grows, consider shared metadata for serialization and inspector controls.
 */

static void s_result_error(LDKMaterialIOResult *result, const char *message)
{
  if (result)
    snprintf(result->error, sizeof(result->error), "%s", message);
}

static bool s_node_get_u32(const TMLDocument *doc, const TMLNode *node,
    const char *name, u32 *out_value)
{
  const TMLEntry *entry;
  i64 value;

  if (!out_value)
  {
    return false;
  }

  entry = tml_node_find_entry(doc, node, name);
  if (!entry || !tml_entry_get_i64(entry, &value) || value < 0 ||
      (u64)value > UINT32_MAX)
  {
    return false;
  }

  *out_value = (u32)value;
  return true;
}

static bool s_node_get_float(const TMLDocument *doc, const TMLNode *node,
    const char *name, float *out_value)
{
  const TMLEntry *entry;
  f64 value;

  if (!out_value)
  {
    return false;
  }

  entry = tml_node_find_entry(doc, node, name);
  if (!entry)
  {
    return false;
  }

  if (entry->type == TML_VALUE_F64)
  {
    if (!tml_entry_get_f64(entry, &value))
    {
      return false;
    }
  }
  else if (entry->type == TML_VALUE_I64)
  {
    i64 integer;
    if (!tml_entry_get_i64(entry, &integer))
    {
      return false;
    }
    value = (f64)integer;
  }
  else
  {
    return false;
  }

  *out_value = (float)value;
  return isfinite(*out_value);
}

static void s_append_indent(XStrBuilder *out, u32 indent)
{
  u32 i;

  for (i = 0; i < indent; i++)
  {
    x_strbuilder_append(out, "  ");
  }
}

static void s_append_escaped_string(XStrBuilder *out, const char *text)
{
  const char *cursor = text;

  x_strbuilder_append_char(out, '"');

  if (cursor)
  {
    while (*cursor)
    {
      switch (*cursor)
      {
      case '\n':
        x_strbuilder_append(out, "\\n");
        break;

      case '\r':
        x_strbuilder_append(out, "\\r");
        break;

      case '\t':
        x_strbuilder_append(out, "\\t");
        break;

      case '"':
        x_strbuilder_append(out, "\\\"");
        break;

      case '\\':
        x_strbuilder_append(out, "\\\\");
        break;

      default:
        x_strbuilder_append_char(out, *cursor);
        break;
      }

      cursor++;
    }
  }

  x_strbuilder_append_char(out, '"');
}

static void s_append_asset_reference(XStrBuilder *out, const char *path)
{
  LDKAssetSource *source = (LDKAssetSource *)ldk_module_get(
      LDK_MODULE_ASSET_SOURCE);
  char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
  if (path && path[0] && source &&
      ldk_asset_source_reference_for_path(source, path, reference))
    s_append_escaped_string(out, reference);
  else
    s_append_escaped_string(out, path);
}

static void s_report_missing_image(
    const LDKMaterialIOContext *context, const char *path)
{
  char message[512];
  snprintf(message, sizeof(message),
      "Material texture '%s' is unavailable; using magenta checkerboard.",
      path ? path : "<unassigned>");
  ldk_log_error("%s\n", message);
  if (context->diagnostic)
    context->diagnostic(message, context->user);
}

static void s_report_missing_surface_map(
    const LDKMaterialIOContext *context, const char *label, const char *path)
{
  char message[512];
  snprintf(message, sizeof(message),
      "Material %s '%s' is unavailable; using neutral fallback.",
      label ? label : "map", path ? path : "<unassigned>");
  ldk_log_error("%s\n", message);
  if (context->diagnostic)
    context->diagnostic(message, context->user);
}

static bool s_material_image_path(const LDKMaterialIOContext *context,
    const char *path, LDKAssetPath *asset_path)
{
  return context && context->assets && context->assets->source &&
      ldk_asset_path_set(asset_path, path);
}

static bool s_material_extra_texture_read(
    const LDKMaterialIOContext *context, const TMLDocument *doc,
    const TMLNode *fields, u32 slot, bool ao, LDKAssetImage *out_image,
    LDKMaterialIOResult *result)
{
  char field_name[32];
  const TMLEntry *entry;
  TMLString image_path;
  char path[LDK_ASSET_PATH_MAX_LENGTH + 1u] = {0};
  LDKAssetPath asset_path;

  snprintf(field_name, sizeof(field_name), "material_texture_%u", slot);
  entry = tml_node_find_entry(doc, fields, field_name);
  if (!entry)
  {
    return true;
  }
  if (!context->assets)
  {
    s_result_error(result, "material texture read requires an asset manager");
    return false;
  }
  if (!tml_node_get_string(doc, fields, field_name, &image_path) ||
      image_path.size >= sizeof(path) ||
      memchr(image_path.data, 0, image_path.size))
  {
    s_result_error(result, "invalid material texture path");
    return false;
  }

  memcpy(path, image_path.data, image_path.size);
#ifdef LDK_EDITOR
  if (path[0] && !ldk_asset_reference_is_guid(path))
    ldk_log_error("[Asset Registry] Direct material texture path '%s' "
        "is valid but should use a GUID.\n", path);
#endif
  if (!path[0])
  {
    out_image->h = x_handle_null();
    return true;
  }
  if (!s_material_image_path(context, path, &asset_path))
  {
    s_result_error(result, "invalid material texture asset path");
    return false;
  }

  *out_image =
      ldk_asset_manager_image_load_shared(context->assets, asset_path.buf);
  if (x_handle_is_null(out_image->h))
  {
    *out_image = ldk_asset_manager_image_missing(
        context->assets, asset_path.buf);
    if (x_handle_is_null(out_image->h))
    {
      s_result_error(result, "failed to allocate missing texture");
      return false;
    }
  }

  const LDKAssetImageData *image =
      ldk_asset_manager_image_get_const(context->assets, *out_image);
  if (image && image->is_missing)
  {
    if (ao)
      s_report_missing_surface_map(context, "ambient occlusion map", asset_path.buf);
    else
      s_report_missing_image(context, asset_path.buf);
  }
  return true;
}

static bool s_material_extra_texture_write(
    const LDKMaterialIOContext *context, LDKAssetImage image, u32 slot,
    XStrBuilder *out, u32 indent, LDKMaterialIOResult *result)
{
  char field_name[32];
  LDKAssetPath asset_path;

  if (x_handle_is_null(image.h))
  {
    return true;
  }
  if (!context->assets)
  {
    s_result_error(result, "material texture write requires an asset manager");
    return false;
  }

  LDKAssetHandle handle = {image.h};
  const LDKAssetInfo *info = ldk_asset_get_info_const(context->assets, handle);
  if (!info || info->type != LDK_ASSET_TYPE_IMAGE ||
      !context->assets->source ||
      info->source_revision != context->assets->source->revision ||
      !s_material_image_path(context, info->asset_path.buf, &asset_path))
  {
    s_result_error(result, "material texture needs a valid asset path to save");
    return false;
  }

  snprintf(field_name, sizeof(field_name), "material_texture_%u", slot);
  s_append_indent(out, indent);
  x_strbuilder_append_format(out, "%s: ", field_name);
  s_append_asset_reference(out, asset_path.buf);
  x_strbuilder_append_char(out, '\n');
  return true;
}

static bool s_material_surface_map_read(const LDKMaterialIOContext *context,
    const TMLDocument *doc, const TMLNode *fields, const char *field_name,
    const char *label, LDKAssetImage *out_image, LDKMaterialIOResult *result)
{
  const TMLEntry *entry = tml_node_find_entry(doc, fields, field_name);
  TMLString image_path;
  char path[LDK_ASSET_PATH_MAX_LENGTH + 1u] = {0};
  LDKAssetPath asset_path;

  if (!entry)
  {
    return true;
  }
  if (!context->assets)
  {
    s_result_error(result, "material map read requires an asset manager");
    return false;
  }
  if (!tml_node_get_string(doc, fields, field_name, &image_path) ||
      image_path.size >= sizeof(path) ||
      memchr(image_path.data, 0, image_path.size))
  {
    s_result_error(result, "invalid material map path");
    return false;
  }

  memcpy(path, image_path.data, image_path.size);
#ifdef LDK_EDITOR
  if (path[0] && !ldk_asset_reference_is_guid(path))
    ldk_log_error("[Asset Registry] Direct material surface map path '%s' "
        "is valid but should use a GUID.\n", path);
#endif
  if (!path[0])
  {
    out_image->h = x_handle_null();
    return true;
  }
  if (!s_material_image_path(context, path, &asset_path))
  {
    s_result_error(result, "invalid material map asset path");
    return false;
  }

  *out_image =
      ldk_asset_manager_image_load_shared(context->assets, asset_path.buf);
  if (x_handle_is_null(out_image->h))
  {
    *out_image = ldk_asset_manager_image_missing(context->assets, asset_path.buf);
    if (x_handle_is_null(out_image->h))
    {
      s_result_error(result, "failed to allocate missing material map");
      return false;
    }
  }

  const LDKAssetImageData *image =
      ldk_asset_manager_image_get_const(context->assets, *out_image);
  if (image && image->is_missing)
  {
    s_report_missing_surface_map(context, label, asset_path.buf);
  }
  return true;
}

static bool s_material_surface_map_write(const LDKMaterialIOContext *context,
    LDKAssetImage image, const char *field_name, XStrBuilder *out, u32 indent,
    LDKMaterialIOResult *result)
{
  LDKAssetPath asset_path;

  if (x_handle_is_null(image.h))
  {
    return true;
  }
  if (!context->assets)
  {
    s_result_error(result, "material map write requires an asset manager");
    return false;
  }

  LDKAssetHandle handle = {image.h};
  const LDKAssetInfo *info = ldk_asset_get_info_const(context->assets, handle);
  if (!info || info->type != LDK_ASSET_TYPE_IMAGE ||
      !context->assets->source ||
      info->source_revision != context->assets->source->revision ||
      !s_material_image_path(context, info->asset_path.buf, &asset_path))
  {
    s_result_error(result, "material map needs a valid asset path to save");
    return false;
  }

  s_append_indent(out, indent);
  x_strbuilder_append_format(out, "%s: ", field_name);
  s_append_asset_reference(out, asset_path.buf);
  x_strbuilder_append_char(out, '\n');
  return true;
}

/* Atlas sources are stored separately from legacy image fields to preserve
 * existing .material and scene formats. */
static bool s_material_atlas_sources_read(const LDKMaterialIOContext *context,
    const TMLDocument *doc, const TMLNode *fields, LDKMaterialDesc *desc,
    LDKMaterialIOResult *result)
{
  for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
  {
    char field[64];
    snprintf(field, sizeof(field), "material_texture_%u_atlas", slot);
    if (!tml_node_find_entry(doc, fields, field))
      continue;
    TMLString path;
    if (!context->assets || !tml_node_get_string(doc, fields, field, &path) ||
        path.size == 0 || path.size > LDK_ASSET_PATH_MAX_LENGTH ||
        memchr(path.data, 0, path.size))
    {
      s_result_error(result, "invalid material atlas path");
      return false;
    }
    char text[LDK_ASSET_PATH_MAX_LENGTH + 1u];
    memcpy(text, path.data, path.size);
    text[path.size] = 0;
#ifdef LDK_EDITOR
    if (!ldk_asset_reference_is_guid(text))
      ldk_log_error("[Asset Registry] Direct material atlas path '%s' "
          "is valid but should use a GUID.\n", text);
#endif
    LDKAssetTextureAtlas atlas = ldk_asset_manager_texture_atlas_load_shared(
        context->assets, text);
    if (x_handle_is_null(atlas.h))
    {
      s_result_error(result, "material atlas unavailable");
      return false;
    }
    u64 region = 0;
    snprintf(field, sizeof(field), "material_texture_%u_region", slot);
    if (tml_node_find_entry(doc, fields, field))
    {
      TMLString hex;
      char number[32];
      char *end = NULL;
      if (!tml_node_get_string(doc, fields, field, &hex) ||
          !hex.size || hex.size >= sizeof(number))
      {
        s_result_error(result, "invalid material atlas region");
        return false;
      }
      memcpy(number, hex.data, hex.size);
      number[hex.size] = 0;
      errno = 0;
      region = (u64)strtoull(number, &end, 0);
      if (errno || end == number || *end || number[0] == '-')
      {
        s_result_error(result, "invalid material atlas region ID");
        return false;
      }
    }
    if (!ldk_material_texture_atlas_set(desc, slot, atlas, region))
      return false;
  }
  return true;
}

static bool s_material_atlas_sources_write(const LDKMaterialIOContext *context,
    const LDKMaterialDesc *desc, XStrBuilder *out, u32 indent,
    LDKMaterialIOResult *result)
{
  for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
  {
    LDKAssetTextureAtlas atlas = desc->texture_atlases[slot];
    if (x_handle_is_null(atlas.h))
      continue;
    LDKAssetHandle handle = {atlas.h};
    const LDKAssetInfo *info = context->assets
        ? ldk_asset_get_info_const(context->assets, handle) : NULL;
    if (!info || info->type != LDK_ASSET_TYPE_TEXTURE_ATLAS ||
        !info->asset_path.buf[0] || !context->assets->source ||
        info->source_revision != context->assets->source->revision)
    {
      s_result_error(result, "material atlas needs a valid asset path");
      return false;
    }
    s_append_indent(out, indent);
    x_strbuilder_append_format(out, "material_texture_%u_atlas: ", slot);
    s_append_asset_reference(out, info->asset_path.buf);
    x_strbuilder_append_char(out, '\n');
    if (desc->texture_regions[slot])
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out,
          "material_texture_%u_region: \"0x%016" PRIx64 "\"\n",
          slot, desc->texture_regions[slot]);
    }
  }
  return true;
}

bool ldk_material_desc_read(const LDKMaterialIOContext *context,
    const TMLDocument *doc, const TMLNode *fields,
    LDKMaterialDesc *out_desc, LDKMaterialIOResult *result)
{
  if (result)
    result->error[0] = 0;
  if (!context || !doc || !fields || !out_desc)
  {
    s_result_error(result, "invalid material read arguments");
    return false;
  }
  u32 type, color = 0xffffffffu;
  LDKMaterialDesc desc;
  if (!s_node_get_u32(doc, fields, "material_type", &type) ||
      !ldk_material_desc_defaults((LDKMaterialType)type, &desc) ||
      (tml_node_find_entry(doc, fields, "material_color") &&
          !s_node_get_u32(doc, fields, "material_color", &color)))
  {
    s_result_error(result, "invalid material type or color");
    return false;
  }
  bool textured = desc.type == LDK_MATERIAL_TYPE_TEXTURED ||
      desc.type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT;
  bool lit = desc.type == LDK_MATERIAL_TYPE_TEXTURED ||
      desc.type == LDK_MATERIAL_TYPE_VERTEX_COLOR;
  float ao_strength = 0.0f;
  bool ao_enabled = lit &&
      s_node_get_float(doc, fields, "material_ao_strength", &ao_strength) &&
      ao_strength > 0.0f;
  if (tml_node_find_entry(doc, fields, "material_occlusion_reveal"))
  {
    u32 enabled;
    if (!s_node_get_u32(doc, fields, "material_occlusion_reveal", &enabled) ||
        enabled > 1u)
    {
      s_result_error(result, "invalid material occlusion reveal");
      return false;
    }
    desc.occlusion_reveal = enabled != 0u;
  }
  if (tml_node_find_entry(doc, fields, "material_alpha_mode"))
  {
    u32 alpha_mode;
    if (!s_node_get_u32(doc, fields, "material_alpha_mode", &alpha_mode))
    {
      s_result_error(result, "invalid material alpha mode");
      return false;
    }
    desc.alpha_mode = (LDKMaterialAlphaMode)alpha_mode;
  }
  if (tml_node_find_entry(doc, fields, "material_alpha_cutoff") &&
      !s_node_get_float(doc, fields, "material_alpha_cutoff",
          &desc.alpha_cutoff))
  {
    s_result_error(result, "invalid material alpha cutoff");
    return false;
  }
  if (textured)
  {
    if (!context->assets)
    {
      s_result_error(result, "material read requires an asset manager");
      return false;
    }
    desc.args.textured.color = color;
    if (tml_node_find_entry(doc, fields, "material_texture_filter"))
    {
      u32 filter;
      if (!s_node_get_u32(doc, fields, "material_texture_filter", &filter))
      {
        s_result_error(result, "invalid material texture filter");
        return false;
      }
      desc.args.textured.filter = (LDKMaterialTextureFilter)filter;
    }
    if (tml_node_find_entry(doc, fields, "material_texture_mip_filter"))
    {
      u32 filter;
      if (!s_node_get_u32(doc, fields, "material_texture_mip_filter", &filter))
      {
        s_result_error(result, "invalid material texture mip filter");
        return false;
      }
      desc.args.textured.mip_filter = (LDKMaterialTextureMipFilter)filter;
    }
    if (tml_node_find_entry(doc, fields, "material_texture_anisotropy") &&
        !s_node_get_u32(doc, fields, "material_texture_anisotropy",
            &desc.args.textured.anisotropy))
    {
      s_result_error(result, "invalid material texture anisotropy");
      return false;
    }
    if (tml_node_find_entry(doc, fields, "material_texture_wrap_u"))
    {
      u32 wrap;
      if (!s_node_get_u32(doc, fields, "material_texture_wrap_u", &wrap))
      {
        s_result_error(result, "invalid material texture U wrap");
        return false;
      }
      desc.args.textured.wrap_u = (LDKMaterialTextureWrap)wrap;
    }
    if (tml_node_find_entry(doc, fields, "material_texture_wrap_v"))
    {
      u32 wrap;
      if (!s_node_get_u32(doc, fields, "material_texture_wrap_v", &wrap))
      {
        s_result_error(result, "invalid material texture V wrap");
        return false;
      }
      desc.args.textured.wrap_v = (LDKMaterialTextureWrap)wrap;
    }
    if ((tml_node_find_entry(doc, fields, "material_uv_scale_u") &&
            !s_node_get_float(doc, fields, "material_uv_scale_u",
                &desc.args.textured.uv_scale.x)) ||
        (tml_node_find_entry(doc, fields, "material_uv_scale_v") &&
            !s_node_get_float(doc, fields, "material_uv_scale_v",
                &desc.args.textured.uv_scale.y)) ||
        (tml_node_find_entry(doc, fields, "material_uv_offset_u") &&
            !s_node_get_float(doc, fields, "material_uv_offset_u",
                &desc.args.textured.uv_offset.x)) ||
        (tml_node_find_entry(doc, fields, "material_uv_offset_v") &&
            !s_node_get_float(doc, fields, "material_uv_offset_v",
                &desc.args.textured.uv_offset.y)))
    {
      s_result_error(result, "invalid material UV transform");
      return false;
    }
    if (tml_node_find_entry(doc, fields, "material_texture"))
    {
      TMLString image_path;
      char path[LDK_ASSET_PATH_MAX_LENGTH + 1u] = {0};
      LDKAssetPath asset_path;
      if (!tml_node_get_string(doc, fields, "material_texture", &image_path) ||
          image_path.size >= sizeof(path) ||
          memchr(image_path.data, 0, image_path.size))
      {
        s_result_error(result, "invalid material image path");
        return false;
      }
      memcpy(path, image_path.data, image_path.size);
#ifdef LDK_EDITOR
      if (path[0] && !ldk_asset_reference_is_guid(path))
        ldk_log_error("[Asset Registry] Direct material image path '%s' "
            "is valid but should use a GUID.\n", path);
#endif
      if (path[0])
      {
        if (!s_material_image_path(context, path, &asset_path))
        {
          s_result_error(result, "invalid material image asset path");
          return false;
        }
        desc.args.textured.texture = ldk_asset_manager_image_load_shared(
            context->assets, asset_path.buf);
        if (x_handle_is_null(desc.args.textured.texture.h))
        {
          desc.args.textured.texture = ldk_asset_manager_image_missing(
              context->assets, asset_path.buf);
          if (x_handle_is_null(desc.args.textured.texture.h))
          {
            s_result_error(result, "failed to allocate missing texture");
            return false;
          }
        }
        const LDKAssetImageData *image = ldk_asset_manager_image_get_const(
            context->assets, desc.args.textured.texture);
        if (image && image->is_missing)
          s_report_missing_image(context, asset_path.buf);
      }
    }
    if (x_handle_is_null(desc.args.textured.texture.h) &&
        !tml_node_find_entry(doc, fields, "material_texture_0_atlas"))
      s_report_missing_image(context, NULL);

    for (u32 slot = 3u; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
    {
      if (!s_material_extra_texture_read(context, doc, fields, slot,
              ao_enabled && slot == LDK_MATERIAL_TEXTURE_SLOT_AO,
              &desc.additional_textures[slot - 3u], result))
      {
        return false;
      }
    }
  }
  else
  {
    desc.args.vertex_color.color = color;
    if (lit && !s_material_extra_texture_read(context, doc, fields,
            LDK_MATERIAL_TEXTURE_SLOT_AO, ao_enabled,
            &desc.additional_textures[LDK_MATERIAL_TEXTURE_SLOT_AO - 3u], result))
      return false;
  }

  if (lit)
  {
    if ((tml_node_find_entry(doc, fields, "material_specular") &&
            !s_node_get_float(doc, fields, "material_specular",
                &desc.surface.specular)) ||
        (tml_node_find_entry(doc, fields, "material_shininess") &&
            !s_node_get_float(doc, fields, "material_shininess",
                &desc.surface.shininess)) ||
        (tml_node_find_entry(doc, fields, "material_emission") &&
            !s_node_get_float(doc, fields, "material_emission",
                &desc.surface.emission)) ||
        (tml_node_find_entry(doc, fields, "material_emission_fog_resistance") &&
            !s_node_get_float(doc, fields, "material_emission_fog_resistance",
                &desc.surface.emission_fog_resistance)) ||
        (tml_node_find_entry(doc, fields, "material_normal_strength") &&
            !s_node_get_float(doc, fields, "material_normal_strength",
                &desc.surface.normal_strength)) ||
        (tml_node_find_entry(doc, fields, "material_emission_color") &&
            !s_node_get_u32(doc, fields, "material_emission_color",
                &desc.surface.emission_color)) ||
        (tml_node_find_entry(doc, fields, "material_metallic") &&
            !s_node_get_float(doc, fields, "material_metallic",
                &desc.surface.metallic)) ||
        (tml_node_find_entry(doc, fields, "material_ao_strength") &&
            !s_node_get_float(doc, fields, "material_ao_strength",
                &desc.surface.ao_strength)))
    {
      s_result_error(result, "invalid material surface value");
      return false;
    }
  }
  if (textured || lit)
  {
    if (!s_material_surface_map_read(context, doc, fields,
            "material_normal_map", "normal map", &desc.surface.normal_map,
            result) ||
        !s_material_surface_map_read(context, doc, fields,
            "material_specular_map", "specular map", &desc.surface.specular_map,
            result))
    {
      return false;
    }
  }

  if (lit && desc.surface.shininess == 0.0f)
    desc.surface.shininess = 32.0f;

  if (tml_node_find_entry(doc, fields, "material_texture_slots") &&
      !s_node_get_u32(doc, fields, "material_texture_slots",
          &desc.texture_slot_mask))
  {
    s_result_error(result, "invalid material texture slots");
    return false;
  }
  for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
  {
    char name[64];
    LDKMaterialTextureSettings settings =
        ldk_material_texture_settings_get(&desc, slot);
    bool independent = false;
    snprintf(name, sizeof(name), "material_texture_%u_filter", slot);
    if (tml_node_find_entry(doc, fields, name))
    {
      u32 value;
      if (!s_node_get_u32(doc, fields, name, &value))
      {
        s_result_error(result, "invalid texture slot sampling");
        return false;
      }
      settings.filter = (LDKMaterialTextureFilter)value;
      independent = true;
    }
    snprintf(name, sizeof(name), "material_texture_%u_mip_filter", slot);
    if (tml_node_find_entry(doc, fields, name))
    {
      u32 value;
      if (!s_node_get_u32(doc, fields, name, &value))
      {
        s_result_error(result, "invalid texture slot sampling");
        return false;
      }
      settings.mip_filter = (LDKMaterialTextureMipFilter)value;
      independent = true;
    }
    snprintf(name, sizeof(name), "material_texture_%u_anisotropy", slot);
    if (tml_node_find_entry(doc, fields, name))
    {
      if (!s_node_get_u32(doc, fields, name, &settings.anisotropy))
      {
        s_result_error(result, "invalid texture slot anisotropy");
        return false;
      }
      independent = true;
    }
    snprintf(name, sizeof(name), "material_texture_%u_wrap_u", slot);
    if (tml_node_find_entry(doc, fields, name))
    {
      u32 value;
      if (!s_node_get_u32(doc, fields, name, &value))
      {
        s_result_error(result, "invalid texture slot sampling");
        return false;
      }
      settings.wrap_u = (LDKMaterialTextureWrap)value;
      independent = true;
    }
    snprintf(name, sizeof(name), "material_texture_%u_wrap_v", slot);
    if (tml_node_find_entry(doc, fields, name))
    {
      u32 value;
      if (!s_node_get_u32(doc, fields, name, &value))
      {
        s_result_error(result, "invalid texture slot sampling");
        return false;
      }
      settings.wrap_v = (LDKMaterialTextureWrap)value;
      independent = true;
    }
    snprintf(name, sizeof(name), "material_texture_%u_uv_scale_x", slot);
    if (tml_node_find_entry(doc, fields, name))
    {
      if (!s_node_get_float(doc, fields, name, &settings.uv_scale.x))
      {
        s_result_error(result, "invalid texture slot UV transform");
        return false;
      }
      independent = true;
    }
    snprintf(name, sizeof(name), "material_texture_%u_uv_scale_y", slot);
    if (tml_node_find_entry(doc, fields, name))
    {
      if (!s_node_get_float(doc, fields, name, &settings.uv_scale.y))
      {
        s_result_error(result, "invalid texture slot UV transform");
        return false;
      }
      independent = true;
    }
    snprintf(name, sizeof(name), "material_texture_%u_uv_offset_x", slot);
    if (tml_node_find_entry(doc, fields, name))
    {
      if (!s_node_get_float(doc, fields, name, &settings.uv_offset.x))
      {
        s_result_error(result, "invalid texture slot UV transform");
        return false;
      }
      independent = true;
    }
    snprintf(name, sizeof(name), "material_texture_%u_uv_offset_y", slot);
    if (tml_node_find_entry(doc, fields, name))
    {
      if (!s_node_get_float(doc, fields, name, &settings.uv_offset.y))
      {
        s_result_error(result, "invalid texture slot UV transform");
        return false;
      }
      independent = true;
    }
    settings.independent = independent;
    desc.texture_settings[slot] = settings;
  }

  if (!s_material_atlas_sources_read(context, doc, fields, &desc, result))
    return false;

  if (!ldk_material_desc_is_valid(&desc))
  {
    s_result_error(result, "invalid material surface values");
    return false;
  }

  *out_desc = desc;
  return true;
}

bool ldk_material_desc_write(const LDKMaterialIOContext *context,
    const LDKMaterialDesc *desc, XStrBuilder *out, u32 indent,
    LDKMaterialIOResult *result)
{
  if (result)
    result->error[0] = 0;
  if (!context || !out)
  {
    s_result_error(result, "invalid material write arguments");
    return false;
  }
  if (!ldk_material_desc_is_valid(desc))
  {
    s_result_error(result, "cannot save an invalid material");
    return false;
  }
  if (desc->texture_slot_mask)
  {
    s_append_indent(out, indent);
    x_strbuilder_append_format(out, "material_texture_slots: %u\n",
        desc->texture_slot_mask);
  }
  for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
  {
    const LDKMaterialTextureSettings *settings = &desc->texture_settings[slot];
    if (!settings->independent)
      continue;
    s_append_indent(out, indent);
    x_strbuilder_append_format(out, "material_texture_%u_filter: %u\n",
        slot, (u32)settings->filter);
    s_append_indent(out, indent);
    x_strbuilder_append_format(out, "material_texture_%u_mip_filter: %u\n",
        slot, (u32)settings->mip_filter);
    if (settings->anisotropy > 1u ||
        ((desc->type == LDK_MATERIAL_TYPE_TEXTURED ||
             desc->type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT) &&
            desc->args.textured.anisotropy > 1u))
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_texture_%u_anisotropy: %u\n",
          slot, settings->anisotropy);
    }
    s_append_indent(out, indent);
    x_strbuilder_append_format(out, "material_texture_%u_wrap_u: %u\n",
        slot, (u32)settings->wrap_u);
    s_append_indent(out, indent);
    x_strbuilder_append_format(out, "material_texture_%u_wrap_v: %u\n",
        slot, (u32)settings->wrap_v);
    s_append_indent(out, indent);
    x_strbuilder_append_format(out, "material_texture_%u_uv_scale_x: %.9g\n",
        slot, (double)settings->uv_scale.x);
    s_append_indent(out, indent);
    x_strbuilder_append_format(out, "material_texture_%u_uv_scale_y: %.9g\n",
        slot, (double)settings->uv_scale.y);
    s_append_indent(out, indent);
    x_strbuilder_append_format(out, "material_texture_%u_uv_offset_x: %.9g\n",
        slot, (double)settings->uv_offset.x);
    s_append_indent(out, indent);
    x_strbuilder_append_format(out, "material_texture_%u_uv_offset_y: %.9g\n",
        slot, (double)settings->uv_offset.y);
  }
  if (!s_material_atlas_sources_write(context, desc, out, indent, result))
    return false;

  bool textured = desc->type == LDK_MATERIAL_TYPE_TEXTURED ||
      desc->type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT;
  bool lit = desc->type == LDK_MATERIAL_TYPE_TEXTURED ||
      desc->type == LDK_MATERIAL_TYPE_VERTEX_COLOR;
  rgba32 color = textured ? desc->args.textured.color
                         : desc->args.vertex_color.color;
  s_append_indent(out, indent);
  x_strbuilder_append_format(out, "material_type: %u\n",
      (u32)desc->type);
  s_append_indent(out, indent);
  x_strbuilder_append_format(out, "material_color: 0x%x\n", color);
  if (desc->occlusion_reveal)
  {
    s_append_indent(out, indent);
    x_strbuilder_append(out, "material_occlusion_reveal: 1\n");
  }
  if (!textured && desc->alpha_mode != LDK_MATERIAL_ALPHA_MODE_OPAQUE)
  {
    s_append_indent(out, indent);
    x_strbuilder_append_format(out, "material_alpha_mode: %u\n",
        (u32)desc->alpha_mode);
  }
  if (textured)
  {
    LDKAssetPath asset_path = {0};
    if (!x_handle_is_null(desc->args.textured.texture.h))
    {
      LDKAssetHandle handle = {desc->args.textured.texture.h};
      const LDKAssetInfo *info = ldk_asset_get_info_const(
          context->assets, handle);
      if (!info || info->type != LDK_ASSET_TYPE_IMAGE ||
          !context->assets->source ||
          info->source_revision != context->assets->source->revision ||
          !s_material_image_path(context, info->asset_path.buf, &asset_path))
      {
        s_result_error(result,
            "material image needs a valid asset path to save");
        return false;
      }
    }
    s_append_indent(out, indent);
    x_strbuilder_append(out, "material_texture: ");
    s_append_asset_reference(out, asset_path.buf);
    x_strbuilder_append_char(out, '\n');

    for (u32 slot = 3u; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
    {
      if (!s_material_extra_texture_write(context,
              desc->additional_textures[slot - 3u], slot, out, indent, result))
      {
        return false;
      }
    }

    if (desc->args.textured.filter != LDK_MATERIAL_TEXTURE_FILTER_NEAREST)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_texture_filter: %u\n",
          (u32)desc->args.textured.filter);
    }
    if (desc->args.textured.mip_filter != LDK_MATERIAL_TEXTURE_MIP_FILTER_NONE)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_texture_mip_filter: %u\n",
          (u32)desc->args.textured.mip_filter);
    }
    if (desc->args.textured.anisotropy > 1u)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_texture_anisotropy: %u\n",
          desc->args.textured.anisotropy);
    }
    if (desc->args.textured.wrap_u != LDK_MATERIAL_TEXTURE_WRAP_CLAMP)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_texture_wrap_u: %u\n",
          (u32)desc->args.textured.wrap_u);
    }
    if (desc->args.textured.wrap_v != LDK_MATERIAL_TEXTURE_WRAP_CLAMP)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_texture_wrap_v: %u\n",
          (u32)desc->args.textured.wrap_v);
    }
    if (desc->args.textured.uv_scale.x != 1.0f)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_uv_scale_u: %.9g\n",
          (double)desc->args.textured.uv_scale.x);
    }
    if (desc->args.textured.uv_scale.y != 1.0f)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_uv_scale_v: %.9g\n",
          (double)desc->args.textured.uv_scale.y);
    }
    if (desc->args.textured.uv_offset.x != 0.0f)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_uv_offset_u: %.9g\n",
          (double)desc->args.textured.uv_offset.x);
    }
    if (desc->args.textured.uv_offset.y != 0.0f)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_uv_offset_v: %.9g\n",
          (double)desc->args.textured.uv_offset.y);
    }

    if (desc->alpha_mode != LDK_MATERIAL_ALPHA_MODE_OPAQUE)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_alpha_mode: %u\n",
          (u32)desc->alpha_mode);
    }
    if (desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_CUTOUT)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_alpha_cutoff: %.9g\n",
          (double)desc->alpha_cutoff);
    }
  }

  if (lit)
  {
    s_append_indent(out, indent);
    x_strbuilder_append_format(out, "material_specular: %.9g\n",
        (double)desc->surface.specular);
    s_append_indent(out, indent);
    float shininess = desc->surface.shininess == 0.0f
        ? 32.0f : desc->surface.shininess;
    x_strbuilder_append_format(out, "material_shininess: %.9g\n",
        (double)shininess);
    s_append_indent(out, indent);
    x_strbuilder_append_format(out, "material_emission: %.9g\n",
        (double)desc->surface.emission);
    if (desc->surface.emission_fog_resistance != 0.0f)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_emission_fog_resistance: %.9g\n",
          (double)desc->surface.emission_fog_resistance);
    }
    if (desc->surface.normal_strength != 0.0f &&
        desc->surface.normal_strength != 1.0f)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_normal_strength: %.9g\n",
          (double)desc->surface.normal_strength);
    }
    if (desc->surface.metallic != 0.0f)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_metallic: %.9g\n",
          (double)desc->surface.metallic);
    }
    if (desc->surface.ao_strength != 0.0f)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_ao_strength: %.9g\n",
          (double)desc->surface.ao_strength);
    }
    if (desc->surface.emission_color != 0u)
    {
      s_append_indent(out, indent);
      x_strbuilder_append_format(out, "material_emission_color: 0x%x\n",
          desc->surface.emission_color);
    }
  }
  if (lit && !textured && !s_material_extra_texture_write(context,
          desc->additional_textures[LDK_MATERIAL_TEXTURE_SLOT_AO - 3u],
          LDK_MATERIAL_TEXTURE_SLOT_AO, out, indent, result))
    return false;
  if (textured || lit)
  {
    if (!s_material_surface_map_write(context, desc->surface.normal_map,
            "material_normal_map", out, indent, result) ||
        !s_material_surface_map_write(context, desc->surface.specular_map,
            "material_specular_map", out, indent, result))
    {
      return false;
    }
  }
  return true;
}
