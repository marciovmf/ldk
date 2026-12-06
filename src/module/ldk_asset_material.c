#include <ldk_material_asset.h>
#include <ldk.h>
#include <errno.h>
#include <stdx/stdx_io.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void s_error(LDKMaterialIOResult *result, const char *message)
{
  if (result)
    snprintf(result->error, sizeof(result->error), "%s", message);
}

static void s_error_path(LDKMaterialIOResult *result, const char *path,
    const char *message)
{
  if (result)
  {
    snprintf(result->error, sizeof(result->error),
        "material '%s': %s", path ? path : "<unknown>",
        message ? message : "unknown error");
  }
}

LDKAssetMaterial ldk_asset_material_null(void)
{
  LDKAssetMaterial asset = {x_handle_null()};
  return asset;
}

static LDKAssetInfo *s_info(LDKAssetManager *manager, LDKAssetMaterial asset)
{
  LDKAssetHandle handle = {asset.h};
  LDKAssetInfo *info = ldk_asset_get_info(manager, handle);
  return info && info->type == LDK_ASSET_TYPE_MATERIAL ? info : NULL;
}

const LDKAssetMaterialData *ldk_asset_manager_material_get_const(
    LDKAssetManager *manager, LDKAssetMaterial asset)
{
  LDKAssetInfo *info = s_info(manager, asset);
  return info ? info->data : NULL;
}

static bool s_path(const LDKMaterialIOContext *context, const char *path,
    LDKAssetPath *asset_path, LDKMaterialIOResult *result)
{
  s_error(result, "");
  if (!context || !context->assets || !context->assets->source ||
      !ldk_asset_path_set(asset_path, path))
  {
    s_error(result, "material asset requires a valid asset path");
    return false;
  }
  return true;
}

static LDKAssetMaterial s_find(
    LDKAssetManager *manager, const LDKAssetPath *path)
{
  XHPoolIter it = {0};
  XHandle h = x_handle_null();
  for (LDKAssetInfo *info = x_hpool_iter_begin(&manager->pool, &it, &h);
       info; info = x_hpool_iter_next(&manager->pool, &it, &h))
  {
    if (info->type == LDK_ASSET_TYPE_MATERIAL &&
        info->source_revision == manager->source->revision &&
        strcmp(info->asset_path.buf, path->buf) == 0)
    {
      LDKAssetMaterial asset = {h};
      return asset;
    }
  }
  return ldk_asset_material_null();
}

static LDKAssetMaterial s_insert(LDKAssetManager *manager, const LDKAssetPath *path,
    const LDKMaterialDesc *descriptor, bool dirty, LDKMaterialIOResult *result)
{
  LDKAssetMaterial asset = ldk_asset_material_null();
  LDKAssetMaterialData *data = malloc(sizeof(*data));
  if (data)
  {
    asset.h = x_hpool_alloc(&manager->pool);
    if (!x_handle_is_null(asset.h))
    {
      LDKAssetInfo *info = x_hpool_get(&manager->pool, asset.h);
      data->descriptor = *descriptor;
      data->revision = 1;
      data->dirty = dirty;
      data->is_missing = false;
      info->type = LDK_ASSET_TYPE_MATERIAL;
      info->asset_path = path ? *path : (LDKAssetPath){0};
      info->source_revision = manager->source ? manager->source->revision : 0;
      info->data = data;
      info->load_timestamp = dirty ? 0 : (u64)time(NULL);
      return asset;
    }
    free(data);
  }
  s_error(result, "failed to allocate material asset");
  return asset;
}

static void s_report_missing(const LDKMaterialIOContext *context,
    const char *path)
{
  char message[512];
  snprintf(message, sizeof(message),
      "Material '%s' is missing; using unlit magenta checker material.", path);
  ldk_log_error("%s\n", message);
  if (context->diagnostic)
    context->diagnostic(message, context->user);
}

static LDKAssetMaterial s_missing(const LDKMaterialIOContext *context,
    const LDKAssetPath *path, LDKMaterialIOResult *result)
{
  /* Reuse the manager-owned procedural missing-image checker. */
  LDKMaterialDesc descriptor;
  ldk_material_desc_defaults(LDK_MATERIAL_TYPE_TEXTURED_UNLIT, &descriptor);
  descriptor.args.textured.texture =
      ldk_asset_manager_image_missing(context->assets, NULL);
  if (x_handle_is_null(descriptor.args.textured.texture.h))
  {
    s_error(result, "failed to allocate missing material texture");
    return ldk_asset_material_null();
  }
  LDKAssetMaterial asset = s_insert(
      context->assets, path, &descriptor, false, result);
  if (x_handle_is_null(asset.h))
    return asset;
  LDKAssetInfo *info = s_info(context->assets, asset);
  ((LDKAssetMaterialData *)info->data)->is_missing = true;
  info->load_timestamp = 0;
  s_report_missing(context, path->buf);
  return asset;
}

LDKAssetMaterial ldk_asset_manager_material_create(
    const LDKMaterialIOContext *context, const char *path,
    const LDKMaterialDesc *descriptor, LDKMaterialIOResult *result)
{
  LDKAssetPath asset_path;
  LDKAssetSourceFile existing;

  if (!s_path(context, path, &asset_path, result))
    return ldk_asset_material_null();
  if (!ldk_material_desc_is_valid(descriptor))
  {
    s_error(result, "invalid material descriptor");
    return ldk_asset_material_null();
  }
  if (!x_handle_is_null(s_find(context->assets, &asset_path).h) ||
      ldk_asset_source_find(context->assets->source, asset_path.buf, &existing))
  {
    s_error(result, "material asset path already exists");
    return ldk_asset_material_null();
  }
  return s_insert(context->assets, &asset_path, descriptor, true, result);
}

LDKAssetMaterial ldk_asset_manager_material_runtime_create(
    LDKAssetManager *manager, const LDKMaterialDesc *descriptor)
{
  if (!manager || !ldk_material_desc_is_valid(descriptor))
    return ldk_asset_material_null();
  return s_insert(manager, NULL, descriptor, false, NULL);
}

bool ldk_asset_manager_material_runtime_destroy(
    LDKAssetManager *manager, LDKAssetMaterial asset)
{
  LDKAssetInfo *info = manager ? s_info(manager, asset) : NULL;
  if (!info || info->asset_path.buf[0]) return false;
  x_hpool_free(&manager->pool, asset.h);
  return true;
}

LDKAssetMaterial ldk_asset_manager_material_load_shared(
    const LDKMaterialIOContext *context, const char *path,
    LDKMaterialIOResult *result)
{
  LDKAssetPath asset_path;
  LDKAssetSourceFile file;
  u64 size;
  char *text;

  if (!s_path(context, path, &asset_path, result))
    return ldk_asset_material_null();
  LDKAssetMaterial asset = s_find(context->assets, &asset_path);
  if (!x_handle_is_null(asset.h))
  {
    if (ldk_asset_manager_material_get_const(context->assets, asset)->is_missing)
      s_report_missing(context, asset_path.buf);
    return asset;
  }
  if (!ldk_asset_source_find(context->assets->source, asset_path.buf, &file))
    return s_missing(context, &asset_path, result);

  size = ldk_asset_source_file_size(&file);
  if (size > (u64)SIZE_MAX - 1u)
  {
    s_error_path(result, asset_path.buf, "asset size exceeds addressable memory");
    return asset;
  }

  text = malloc((size_t)size + 1u);
  if (!text || !ldk_asset_source_file_read(&file, text, size))
  {
    free(text);
    s_error_path(result, asset_path.buf, "failed to allocate or read asset data");
    return asset;
  }
  text[size] = 0;
  if (memchr(text, 0, (size_t)size))
  {
    free(text);
    s_error_path(result, asset_path.buf, "failed to allocate or read asset data");
    return asset;
  }

  TMLParseResult parsed = tml_parse(text);
  free(text);
  if (!parsed.ok)
  {
    s_error_path(result, asset_path.buf, parsed.error);
    return asset;
  }
  const TMLNode *node = tml_root_node_at(parsed.document, 0);
  LDKMaterialDesc descriptor;
  if (parsed.document->root_node_count != 1 || !node ||
      node->name.size != 8 || memcmp(node->name.data, "material", 8) != 0)
    s_error_path(result, asset_path.buf, "file must contain exactly one material node");
  else if (ldk_material_desc_read(context, parsed.document, node,
               &descriptor, result))
    asset = s_insert(context->assets, &asset_path, &descriptor, false, result);
  if (x_handle_is_null(asset.h) && result && result->error[0] &&
      strncmp(result->error, "material '", 10) != 0)
  {
    char detail[sizeof(result->error)];
    snprintf(detail, sizeof(detail), "%s", result->error);
    s_error_path(result, asset_path.buf, detail);
  }
  tml_document_free(parsed.document);
  return asset;
}

bool ldk_asset_manager_material_update(LDKAssetManager *manager,
    LDKAssetMaterial asset, const LDKMaterialDesc *descriptor)
{
  LDKAssetInfo *info = s_info(manager, asset);
  if (!info || !ldk_material_desc_is_valid(descriptor))
    return false;
  LDKAssetMaterialData *data = info->data;
  if (data->is_missing)
    return false;
  if (ldk_material_desc_equal(&data->descriptor, descriptor))
    return true;
  if (data->revision == UINT64_MAX)
    return false;
  data->descriptor = *descriptor;
  ++data->revision;
  data->dirty = true;
  return true;
}

bool ldk_asset_manager_material_save(const LDKMaterialIOContext *context,
    LDKAssetMaterial asset, LDKMaterialIOResult *result)
{
  s_error(result, "");
  LDKAssetInfo *info = context ? s_info(context->assets, asset) : NULL;
  if (!info || !info->asset_path.buf[0] || !context->assets->source ||
      info->source_revision != context->assets->source->revision)
  {
    s_error(result, "invalid material asset");
    return false;
  }
  LDKAssetPath asset_path;
  if (!s_path(context, info->asset_path.buf, &asset_path, result))
    return false;
  LDKAssetMaterialData *data = info->data;
  if (data->is_missing)
  {
    s_error(result, "missing material placeholders cannot be saved");
    return false;
  }
  XStrBuilder *out = x_strbuilder_create();
  if (!out)
  {
    s_error(result, "failed to allocate material output");
    return false;
  }
  x_strbuilder_append(out, "material:\n");
  bool ok = ldk_material_desc_write(context, &data->descriptor, out, 1, result);
  if (ok && !ldk_asset_source_registry_flush(context->assets->source))
  {
    s_error(result, "failed to save asset GUID registry");
    ok = false;
  }
  if (ok && !ldk_asset_source_file_write(context->assets->source,
                asset_path.buf, out->data, (u64)out->length))
  {
    s_error(result, "failed to write material file");
    ok = false;
  }
  x_strbuilder_destroy(out);
  if (ok)
    ldk_asset_source_registry_touch(context->assets->source);
  if (ok)
    data->dirty = false;
  return ok;
}
