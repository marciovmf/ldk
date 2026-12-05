#include "ldk_editor_asset_field.h"
#include "ldk_editor_ui.h"
#include <string.h>
#include <ctype.h>
#include <ldk_material_asset.h>
#include <ldk_skybox_asset.h>
#include <module/ldk_asset_source.h>
#include "ldk_editor_console.h"

bool ldki_editor_asset_path_validate(
    LDKEditorContext *editor, const XFSPath *path, const char *title,
    const char *message, LDKAssetPath *out_asset_path)
{
  XFSPath normalized = {0};
  XFSPath root;
  XFSPath relative = {0};

  if (!editor || !path || !out_asset_path)
  {
    return false;
  }

  normalized = *path;
  if (!x_fs_path_is_absolute(&normalized))
  {
    for (size_t i = 0; normalized.buf[i]; ++i)
    {
      if (normalized.buf[i] == '\\') normalized.buf[i] = '/';
    }
    return ldk_asset_path_set(out_asset_path, normalized.buf);
  }

  root = editor->project.run_root_path;
  x_fs_path_normalize(&normalized);
  x_fs_path_normalize(&root);

  if (!editor->project.loaded || !root.length ||
      !x_fs_path_common_prefix(root.buf, normalized.buf, &relative) ||
      !relative.length || strcmp(relative.buf, ".") == 0)
  {
    ldk_os_dialog_show_error(editor->window, title, message);
    return false;
  }

  for (size_t i = 0; relative.buf[i]; ++i)
  {
    if (relative.buf[i] == '\\')
    {
      relative.buf[i] = '/';
    }
  }

  if (!ldk_asset_path_set(out_asset_path, relative.buf))
  {
    ldk_os_dialog_show_error(editor->window, title, message);
    return false;
  }
  return true;
}

bool ldki_editor_image_asset_field_ex(LDKEditorContext *editor,
    const char *label, const char *dialog_title, LDKAssetImage *image,
    bool readonly, bool optional, bool *expanded, bool *removed,
    u32 group_depth, LDKAssetManager *assets)
{
  LDKAssetHandle asset;
  const LDKAssetInfo *info;
  XFSPath path = {0};

  if (!editor || !label || !dialog_title || !image || !assets)
  {
    return false;
  }

  asset.h = image->h;
  info = !x_handle_is_null(image->h) ? ldk_asset_get_info_const(assets, asset)
                                     : NULL;

  ldk_ui_push_id_cstr(&editor->ui, label);
  LDKEditorUIRowSlotAction action = ldk_editor_ui_row_slot_image(editor,
      label, dialog_title, group_depth, info, readonly, optional,
      !x_handle_is_null(image->h) || removed != NULL, expanded, &path, NULL);
  ldk_ui_pop_id(&editor->ui);

  if (action == LDK_EDITOR_UI_ROW_SLOT_CLEAR)
  {
    if (removed)
      *removed = true;
    image->h = x_handle_null();
    return true;
  }

  if (action != LDK_EDITOR_UI_ROW_SLOT_ASSIGN)
  {
    return false;
  }

  LDKAssetPath asset_path;
  if (!ldki_editor_asset_path_validate(editor, &path, dialog_title,
          "Choose an image inside the project's runtree folder.", &asset_path))
  {
    return false;
  }

  LDKAssetImage selected =
      ldk_asset_manager_image_load_shared(assets, asset_path.buf);
  if (x_handle_is_null(selected.h))
  {
    ldk_os_dialog_show_error(editor->window, dialog_title,
        "The selected image could not be loaded.");
    return false;
  }

  if (selected.h.index == image->h.index &&
      selected.h.version == image->h.version)
  {
    return false;
  }

  *image = selected;
  return true;
}

/* Shared image picker for editor tools outside the Inspector. */
bool ldki_editor_image_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetImage *image, bool readonly)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  return ldki_editor_image_asset_field_ex(editor, label, "Choose image",
      image, readonly, false, NULL, NULL, 0u, assets);
}

/* Persist a reference, rather than a runtime handle. Used by script variables
 * and inline pins; the Inspector and this field share the same asset slot. */
static bool s_asset_reference_filter(LDKTypeRef type, const char **filter,
    const char **extensions)
{
  *filter = NULL;
  *extensions = NULL;
  switch (type)
  {
  case LDK_FIELD_ASSET_PREFAB: *filter = "Prefab\0*.prefab\0\0"; *extensions = "prefab"; break;
  case LDK_FIELD_ASSET_FONT: *filter = "Font\0*.ttf;*.otf\0\0"; *extensions = "ttf;otf"; break;
  case LDK_FIELD_ASSET_TEXTURE_ATLAS: *filter = "TextureAtlas\0*.atlas\0\0"; *extensions = "atlas"; break;
  case LDK_FIELD_ASSET_IMAGE: *filter = "Image\0*.png;*.jpg;*.jpeg;*.bmp;*.tga\0\0"; *extensions = "png;jpg;jpeg;bmp;tga"; break;
  case LDK_FIELD_ASSET_AUDIO: *filter = "Audio\0*.wav;*.mp3;*.flac\0\0"; *extensions = "wav;mp3;flac"; break;
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION: *filter = "KeyframeAnimation\0*.anim\0\0"; *extensions = "anim"; break;
  case LDK_FIELD_ASSET_MESH: *filter = "Mesh\0*.mesh\0\0"; *extensions = "mesh"; break;
  case LDK_FIELD_ASSET_MATERIAL: *filter = "Material\0*.tml;*.material\0\0"; *extensions = "tml;material"; break;
  case LDK_FIELD_ASSET_SKYBOX: *filter = "Skybox\0*.skybox\0\0"; *extensions = "skybox"; break;
  default: return false;
  }
  return true;
}

bool ldki_editor_asset_reference_assign(LDKEditorContext *editor,
    LDKTypeRef type, char *value, u32 capacity, const XFSPath *selected)
{
  const char *filter, *extensions;
  if (!value || !capacity || !s_asset_reference_filter(type, &filter, &extensions)) return false;
  (void)filter;
  LDKAssetPath path = {0};
  if (!ldki_editor_asset_path_validate(editor, selected, "Asset",
      "Choose an asset inside the project's runtree folder.", &path)) return false;
  const char *extension = strrchr(path.buf, '.');
  bool valid = false;
  if (extension)
  {
    ++extension;
    size_t length = strlen(extension);
    for (const char *p = extensions; *p;)
    {
      const char *end = strchr(p, ';');
      size_t n = end ? (size_t)(end - p) : strlen(p);
      if (n == length)
      {
        size_t j = 0;
        while (j < n && tolower((unsigned char)p[j]) ==
            tolower((unsigned char)extension[j])) ++j;
        if (j == n) { valid = true; break; }
      }
      if (!end) break;
      p = end + 1;
    }
  }
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetSourceFile file;
  if (!valid)
  {
    ldki_editor_log_error(editor, "Asset extension does not match the field type.");
    return false;
  }
  if (!source || !ldk_asset_source_find(source, path.buf, &file))
  {
    ldki_editor_log_error(editor, "Asset not found in the asset source.");
    return false;
  }

  /* A .tml file is not necessarily a material. Use the same loader as
   * the Inspector and reject missing placeholders before persisting a GUID. */
  if (type == LDK_FIELD_ASSET_MATERIAL)
  {
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    LDKMaterialIOContext context = {.assets = assets};
    LDKMaterialIOResult result = {0};
    LDKAssetMaterial asset = ldk_asset_manager_material_load_shared(
        &context, path.buf, &result);
    const LDKAssetMaterialData *data = !x_handle_is_null(asset.h) && assets ?
        ldk_asset_manager_material_get_const(assets, asset) : NULL;
    if (!data || data->is_missing)
    {
      ldki_editor_log_error(editor, result.error[0] ? result.error :
          "The selected material could not be loaded.");
      return false;
    }
  }
  else if (type == LDK_FIELD_ASSET_SKYBOX)
  {
    LDKSkyboxIOContext context = {.assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER)};
    LDKSkyboxIOResult result = {0};
    LDKAssetSkybox asset = ldk_asset_manager_skybox_load_shared(
        &context, path.buf, &result);
    if (x_handle_is_null(asset.h))
    {
      ldki_editor_log_error(editor, result.error[0] ? result.error :
          "The selected skybox could not be loaded.");
      return false;
    }
  }
  char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
  if (!ldk_asset_source_reference_for_path(source, path.buf, reference) ||
      !ldk_asset_source_registry_flush(source))
  {
    ldki_editor_log_error(editor, "Cannot persist asset reference.");
    return false;
  }
  if (strlen(reference) >= capacity || !strcmp(value, reference)) return false;
  memcpy(value, reference, strlen(reference) + 1u);
  return true;
}


bool ldki_editor_asset_reference_field(LDKEditorContext *editor,
    LDKTypeRef type, char *value, u32 capacity, bool readonly)
{
  const char *filter, *extensions;
  if (!editor || !value || !capacity ||
      !s_asset_reference_filter(type, &filter, &extensions)) return false;
  (void)extensions;
  LDKAssetInfo info = {0};
  if (value[0]) ldk_asset_path_set(&info.asset_path, value);
  XFSPath selected = {0};
  ldk_ui_begin_horizontal(&editor->ui);
  LDKEditorUIRowSlotAction action = ldk_editor_ui_asset_slot(editor,
      value[0] ? &info : NULL, readonly, true, value[0] != 0,
      "Choose asset", filter, &selected);
  ldk_ui_end_horizontal(&editor->ui);
  if (readonly) return false;
  if (action == LDK_EDITOR_UI_ROW_SLOT_CLEAR && value[0])
  {
    value[0] = 0;
    return true;
  }
  return action == LDK_EDITOR_UI_ROW_SLOT_ASSIGN &&
      ldki_editor_asset_reference_assign(editor, type, value, capacity, &selected);
}
