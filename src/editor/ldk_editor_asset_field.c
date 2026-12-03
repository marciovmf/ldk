#include "ldk_editor_asset_field.h"
#include "ldk_editor_ui.h"
#include <string.h>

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
