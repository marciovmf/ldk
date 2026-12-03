#include "ldk_editor_internal.h"
#include "ldk_editor_font.h"
#include <ldk_os.h>
#include <module/ldk_asset_source.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct LDKEditorRetiredFont
{
  LDKAssetFont asset;
  LDKFontInstance *instance;
} LDKEditorRetiredFont;

static LDKAssetFont s_editor_font_asset_load(
    LDKEditorContext *editor, const char *font_path)
{
  LDKAssetManager *asset_manager;
  LDKAssetFont result = ldk_asset_font_null();

  if (editor == NULL || font_path == NULL || font_path[0] == 0)
  {
    return result;
  }

  asset_manager = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  if (asset_manager == NULL)
  {
    return result;
  }

  if (!x_fs_path_is_absolute_cstr(font_path))
  {
    return ldk_asset_manager_font_load(asset_manager, font_path);
  }

  FILE *in = fopen(font_path, "rb");
  void *data = NULL;
  long file_size;

  if (in == NULL || fseek(in, 0, SEEK_END) != 0)
  {
    if (in != NULL)
    {
      fclose(in);
    }
    return result;
  }

  file_size = ftell(in);
  if (file_size <= 0 || (u64)file_size > UINT32_MAX ||
      fseek(in, 0, SEEK_SET) != 0)
  {
    fclose(in);
    return result;
  }

  data = malloc((size_t)file_size);
  if (data == NULL ||
      fread(data, 1, (size_t)file_size, in) != (size_t)file_size)
  {
    free(data);
    fclose(in);
    return result;
  }

  fclose(in);
  result = ldk_asset_manager_font_create(
      asset_manager, data, (u32)file_size);
  free(data);
  return result;
}

static void s_editor_font_retire(LDKEditorContext *editor, LDKAssetFont font,
    LDKFontInstance *instance)
{
  LDKEditorRetiredFont retired;

  if (editor == NULL || instance == NULL || x_handle_is_null(font.h))
  {
    return;
  }

  if (editor->retired_fonts == NULL)
  {
    editor->retired_fonts = x_array_create(sizeof(LDKEditorRetiredFont), 4);
    if (editor->retired_fonts == NULL)
    {
      ldk_log_warning(
          "Failed to allocate retired font queue; keeping font alive.\n");
      return;
    }
  }

  for (u32 i = 0; i < x_array_count(editor->retired_fonts); ++i)
  {
    LDKEditorRetiredFont *entry = x_array_get(editor->retired_fonts, i);
    if (entry != NULL && entry->instance == instance &&
        entry->asset.h.index == font.h.index &&
        entry->asset.h.version == font.h.version)
    {
      return;
    }
  }

  retired.asset = font;
  retired.instance = instance;
  if (x_array_add(editor->retired_fonts, &retired) != XARRAY_OK)
  {
    ldk_log_warning(
        "Failed to queue retired font; keeping font alive.\n");
  }
}

void ldki_editor_retired_fonts_release(LDKEditorContext *editor)
{
  LDKAssetManager *asset_manager;
  u32 i = 0;

  if (editor == NULL || editor->retired_fonts == NULL ||
      x_array_count(editor->retired_fonts) == 0)
  {
    return;
  }

  asset_manager = ldk_module_get(LDK_MODULE_ASSET_MANAGER);

  /* This runs after rendering. Invalidate every window again so draw data
   * cached during the font-switch frame cannot retain texture handles for an
   * atlas that is about to be destroyed. */
  ldk_ui_windows_invalidate(&editor->ui);

  while (i < x_array_count(editor->retired_fonts))
  {
    LDKEditorRetiredFont *retired =
        x_array_get(editor->retired_fonts, i);
    bool active;

    if (retired == NULL)
    {
      x_array_delete_at(editor->retired_fonts, i);
      continue;
    }

    active = retired->instance == editor->font_instance ||
             retired->instance == editor->ui.font ||
             (retired->asset.h.index == editor->font.h.index &&
                 retired->asset.h.version == editor->font.h.version);
    if (active)
    {
      /* Retirement was canceled because this font became active again. A
       * later replacement will queue it again when it is actually retired. */
      x_array_delete_at(editor->retired_fonts, i);
      continue;
    }

    ldk_renderer_font_cache_release(editor->renderer, retired->instance);
    if (asset_manager != NULL &&
        ldk_asset_manager_font_is_alive(asset_manager, retired->asset))
    {
      ldk_asset_manager_font_unload(asset_manager, retired->asset);
    }

    x_array_delete_at(editor->retired_fonts, i);
  }
}

bool ldki_editor_font_apply(
    LDKEditorContext *editor, const char *font_path, i32 font_size)
{
  LDKAssetManager *asset_manager;
  LDKAssetFont new_font;
  LDKAssetFontData *font_data;
  LDKFontInstance *new_instance;
  LDKFontAtlasDesc font_atlas_desc = {0};
  XFSPath normalized_path = {0};

  if (editor == NULL || font_path == NULL || font_path[0] == 0 ||
      font_size < 6 || font_size > 96)
  {
    return false;
  }

  if (!x_fs_path_set(&normalized_path, font_path))
  {
    return false;
  }

  if (x_fs_path_is_absolute_cstr(normalized_path.buf))
  {
    x_fs_path_normalize(&normalized_path);
    if (!x_fs_path_is_file(&normalized_path))
    {
      return false;
    }
  }

  asset_manager = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  if (asset_manager == NULL)
  {
    return false;
  }

  new_font = s_editor_font_asset_load(editor, normalized_path.buf);
  font_data = ldk_asset_manager_font_get(asset_manager, new_font);
  if (font_data == NULL || font_data->face == NULL)
  {
    if (ldk_asset_manager_font_is_alive(asset_manager, new_font))
    {
      ldk_asset_manager_font_unload(asset_manager, new_font);
    }
    return false;
  }

  font_atlas_desc.padding = 1;
  font_atlas_desc.page_width = 256;
  font_atlas_desc.page_height = 256;
  new_instance = ldk_ttf_get_instance(
      font_data->face, (float)font_size, &font_atlas_desc);
  if (new_instance == NULL || !ldk_ttf_preload_basic_ascii(new_instance))
  {
    ldk_asset_manager_font_unload(asset_manager, new_font);
    return false;
  }

  s_editor_font_retire(editor, editor->font, editor->font_instance);

  editor->font = new_font;
  editor->font_instance = new_instance;
  editor->ui.font = new_instance;
  ldk_ui_windows_invalidate(&editor->ui);
  editor->editor_font = normalized_path;
  editor->editor_font_size = font_size;

  return true;
}

bool ldki_editor_font_load(LDKEditorContext *editor)
{
  LDK_ASSERT(editor);
  LDK_ASSERT(editor->initialized);

  if (!ldki_editor_font_apply(
          editor, editor->editor_font.buf, editor->editor_font_size))
  {
    ldk_log_error(
        "Failed to load editor font '%s'.\n", editor->editor_font.buf);
    return false;
  }

  return true;
}
