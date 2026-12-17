#include "ldk_editor_name_catalog.h"
#include "ldk_editor_console.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static bool s_name_catalog_entry_is_fixed(
    const LDKEditorNameCatalogDesc *desc, u32 index)
{
  return desc->fixed_name != NULL && index == desc->fixed_index;
}

static void s_name_catalog_defaults(LDKEditorNameCatalogState *catalog,
    const LDKEditorNameCatalogDesc *desc)
{
  for (u32 i = 0; i < desc->count; ++i)
  {
    if (s_name_catalog_entry_is_fixed(desc, i))
      snprintf(catalog->names[i], sizeof(catalog->names[i]), "%s",
          desc->fixed_name);
    else
      snprintf(catalog->names[i], sizeof(catalog->names[i]), "%s_%u",
          desc->key_prefix, i);
  }
}

static void s_name_catalog_cache_clear(LDKEditorNameCatalogState *catalog)
{
  memset(catalog, 0, sizeof(*catalog));
}

static bool s_name_catalog_same_project(
    LDKEditorNameCatalogState *catalog, const LDKEditorContext *editor)
{
  if (!editor || !editor->project.loaded || !catalog->cache_loaded)
  {
    return false;
  }

  XFSPath current = editor->project.project_file_path;
  XFSPath cached = catalog->project_path;
  x_fs_path_normalize(&current);
  x_fs_path_normalize(&cached);
  return x_fs_path_compare(&current, &cached) == 0;
}

static bool s_name_catalog_cache_load(
    LDKEditorNameCatalogState *catalog, LDKEditorContext *editor, const LDKEditorNameCatalogDesc *desc)
{
  XIni ini = {0};
  XIniError ini_error = {0};

  if (!editor || !editor->project.loaded)
  {
    s_name_catalog_cache_clear(catalog);
    return false;
  }

  if (s_name_catalog_same_project(catalog, editor))
  {
    return true;
  }

  s_name_catalog_cache_clear(catalog);
  catalog->project_path = editor->project.project_file_path;
  s_name_catalog_defaults(catalog, desc);
  catalog->cache_loaded = true;

  if (!x_ini_load_file(
          editor->project.project_file_path.buf, &ini, &ini_error))
  {
    snprintf(catalog->error, sizeof(catalog->error),
        "Could not read %s names from project file: %s", desc->name,
        ini_error.message ? ini_error.message : "invalid project file");
    return true;
  }

  for (u32 i = 0; i < desc->count; ++i)
  {
    char key[16];
    if (s_name_catalog_entry_is_fixed(desc, i))
      continue;
    snprintf(key, sizeof(key), "%s_%u", desc->key_prefix, i);
    const char *name = x_ini_get(&ini, desc->section, key, NULL);
    if (name && name[0])
    {
      snprintf(catalog->names[i], sizeof(catalog->names[i]),
          "%s", name);
    }
  }

  x_ini_free(&ini);
  return true;
}

static void s_name_catalog_ini_string(FILE *out, const char *text)
{
  fputc('"', out);
  for (; text && *text; ++text)
  {
    switch (*text)
    {
    case '\\':
      fputs("\\\\", out);
      break;
    case '"':
      fputs("\\\"", out);
      break;
    case '\n':
      fputs("\\n", out);
      break;
    case '\r':
      break;
    case '\t':
      fputs("\\t", out);
      break;
    default:
      fputc((unsigned char)*text, out);
      break;
    }
  }
  fputc('"', out);
}

static bool s_name_catalog_section_matches(
    const char *line, const char *end, const char *section)
{
  const char *p = line;
  const char *close;

  while (p < end && (*p == ' ' || *p == '\t'))
    ++p;
  if (p >= end || *p != '[')
    return false;

  close = memchr(p, ']', (size_t)(end - p));
  if (!close)
    return false;

  ++p;
  while (p < close && isspace((unsigned char)*p))
    ++p;
  while (close > p && isspace((unsigned char)close[-1]))
    --close;

  return (size_t)(close - p) == strlen(section) &&
      memcmp(p, section, strlen(section)) == 0;
}

static bool s_name_catalog_line_is_section(const char *line, const char *end)
{
  while (line < end && (*line == ' ' || *line == '\t'))
    ++line;
  return line < end && *line == '[' &&
      memchr(line, ']', (size_t)(end - line)) != NULL;
}

static bool s_name_catalog_file_path_with_suffix(
    const XFSPath *source, const char *suffix, XFSPath *out)
{
  size_t length;
  size_t suffix_length;
  char buffer[sizeof(out->buf)];

  if (!source || !suffix || !out)
    return false;

  length = strlen(source->buf);
  suffix_length = strlen(suffix);
  if (length + suffix_length >= sizeof(buffer))
    return false;

  memcpy(buffer, source->buf, length);
  memcpy(buffer + length, suffix, suffix_length + 1);
  x_fs_path_set(out, buffer);
  return true;
}

static bool s_name_catalog_manifest_save(LDKEditorNameCatalogState *catalog,
    LDKEditorContext *editor, const LDKEditorNameCatalogDesc *desc)
{
  XFSPath path;
  XFSPath temporary = {0};
  XFSPath backup = {0};
  FILE *in = NULL;
  FILE *out = NULL;
  char *source = NULL;
  bool skip = false;
  bool backed_up = false;
  bool installed = false;
  bool temporary_created = false;
  bool ok = false;
  long file_size;

  if (!editor || !editor->project.loaded)
    return false;

  char temp_suffix[32];
  char backup_suffix[32];
  snprintf(temp_suffix, sizeof(temp_suffix), "%s.tmp", desc->section);
  snprintf(backup_suffix, sizeof(backup_suffix), "%s.bak", desc->section);

  path = editor->project.project_file_path;
  if (!s_name_catalog_file_path_with_suffix(&path, temp_suffix, &temporary) ||
      !s_name_catalog_file_path_with_suffix(&path, backup_suffix, &backup))
  {
    snprintf(catalog->error, sizeof(catalog->error),
        "Project path is too long to save the %s catalog.", desc->name);
    return false;
  }

  if (x_fs_path_exists_cstr(temporary.buf) || x_fs_path_exists_cstr(backup.buf))
  {
    snprintf(catalog->error, sizeof(catalog->error),
        "%s catalog save blocked by stale %s/%s files.",
        desc->title, temp_suffix, backup_suffix);
    return false;
  }

  in = fopen(path.buf, "rb");
  if (!in || fseek(in, 0, SEEK_END) != 0)
    goto done;

  file_size = ftell(in);
  if (file_size < 0 || fseek(in, 0, SEEK_SET) != 0)
    goto done;

  source = malloc((size_t)file_size + 1u);
  if (!source || fread(source, 1, (size_t)file_size, in) != (size_t)file_size)
    goto done;
  source[file_size] = 0;
  fclose(in);
  in = NULL;

  out = fopen(temporary.buf, "wbx");
  if (!out)
    goto done;
  temporary_created = true;

  const char *begin = source;
  if ((size_t)file_size >= 3 && memcmp(begin, "\xef\xbb\xbf", 3) == 0)
  {
    if (fwrite(begin, 1, 3, out) != 3)
      goto done;
    begin += 3;
  }

  for (const char *line = begin; *line;)
  {
    const char *end = strchr(line, '\n');
    end = end ? end + 1 : line + strlen(line);

    if (s_name_catalog_line_is_section(line, end))
      skip = s_name_catalog_section_matches(line, end, desc->section);

    if (!skip && fwrite(line, 1, (size_t)(end - line), out) !=
                     (size_t)(end - line))
      goto done;

    line = end;
  }

  fprintf(out, "\n[%s]\n", desc->section);
  for (u32 i = 0; i < desc->count; ++i)
  {
    fprintf(out, "%s_%u = ", desc->key_prefix, i);
    s_name_catalog_ini_string(out, s_name_catalog_entry_is_fixed(desc, i)
        ? desc->fixed_name : catalog->draft[i]);
    fputc('\n', out);
  }

  bool write_ok = !ferror(out);
  if (fclose(out) != 0 || !write_ok)
  {
    out = NULL;
    goto done;
  }
  out = NULL;

  {
    XIni check = {0};
    XIniError check_error = {0};
    if (!x_ini_load_file(temporary.buf, &check, &check_error))
    {
      snprintf(catalog->error, sizeof(catalog->error),
          "Generated project file is invalid: %s",
          check_error.message ? check_error.message : "INI parse error");
      goto done;
    }
    x_ini_free(&check);
  }

  if (!x_fs_file_rename(path.buf, backup.buf))
    goto done;
  backed_up = true;

  if (!x_fs_file_rename(temporary.buf, path.buf))
    goto done;
  installed = true;

  if (!x_fs_file_delete(backup.buf))
  {
    char message[128];
    snprintf(message, sizeof(message),
        "%s catalog saved, but its temporary backup could not be deleted.",
        desc->title);
    ldki_editor_log_warning(editor, message);
  }

  ok = true;

done:
  if (in)
    fclose(in);
  if (out)
    fclose(out);
  free(source);

  if (!ok)
  {
    if (installed)
      x_fs_file_delete(path.buf);
    if (backed_up)
      x_fs_file_rename(backup.buf, path.buf);
    if (temporary_created)
      x_fs_file_delete(temporary.buf);

    if (!catalog->error[0])
    {
      snprintf(catalog->error, sizeof(catalog->error),
          "Failed to save %s catalog.", desc->name);
    }
  }

  return ok;
}

static bool s_name_catalog_validate(LDKEditorNameCatalogState *catalog, const LDKEditorNameCatalogDesc *desc)
{
  for (u32 i = 0; i < desc->count; ++i)
  {
    if (s_name_catalog_entry_is_fixed(desc, i))
      continue;
    const char *begin = catalog->draft[i];
    const char *end = begin + strlen(begin);
    while (*begin && isspace((unsigned char)*begin))
      ++begin;
    while (end > begin && isspace((unsigned char)end[-1]))
      --end;

    if (begin == end)
    {
      snprintf(catalog->error, sizeof(catalog->error),
          "%s %u must have a name.", desc->row_label, i);
      return false;
    }
  }
  return true;
}

static bool s_name_catalog_apply(LDKEditorNameCatalogState *catalog,
    LDKEditorContext *editor, const LDKEditorNameCatalogDesc *desc)
{
  if (!s_name_catalog_validate(catalog, desc))
    return false;

  if (!s_name_catalog_manifest_save(catalog, editor, desc))
    return false;

  for (u32 i = 0; i < desc->count; ++i)
  {
    snprintf(catalog->names[i], sizeof(catalog->names[i]), "%s",
        s_name_catalog_entry_is_fixed(desc, i) ? desc->fixed_name
                                              : catalog->draft[i]);
  }

  catalog->error[0] = 0;
  char message[64];
  snprintf(message, sizeof(message), "%s catalog saved.", desc->title);
  ldki_editor_log_info(editor, message);
  return true;
}

static void s_name_catalog_draft_load(LDKEditorNameCatalogState *catalog,
    LDKEditorContext *editor, const LDKEditorNameCatalogDesc *desc)
{
  if (!s_name_catalog_cache_load(catalog, editor, desc) || catalog->draft_loaded)
    return;

  for (u32 i = 0; i < desc->count; ++i)
  {
    snprintf(catalog->draft[i], sizeof(catalog->draft[i]), "%s",
        catalog->names[i]);
  }
  catalog->error[0] = 0;
  catalog->draft_loaded = true;
}

const char *ldki_editor_name_catalog_name_get(LDKEditorNameCatalogState *catalog,
    const LDKEditorNameCatalogDesc *desc, LDKEditorContext *editor, u32 index)
{
  if (index >= desc->count)
    return NULL;
  if (s_name_catalog_entry_is_fixed(desc, index))
    return desc->fixed_name;
  if (!s_name_catalog_cache_load(catalog, editor, desc))
    return NULL;
  return catalog->names[index];
}

void ldki_editor_name_catalog_sync(LDKEditorNameCatalogState *catalog,
    const LDKEditorNameCatalogDesc *desc, LDKEditorContext *editor,
    LDKEditorWindowId window)
{
  if (!editor)
    return;

  if (!editor->project.loaded)
  {
    s_name_catalog_cache_clear(catalog);
    return;
  }

  s_name_catalog_cache_load(catalog, editor, desc);

  if (catalog->close_requested)
  {
    ldki_editor_window_hide(window);
    catalog->close_requested = false;
  }

  if (!ldki_editor_window_is_open(window))
  {
    catalog->draft_loaded = false;
  }
}

static const float s_name_catalog_label_width_min = 80.0f;
static const float s_name_catalog_control_width_min = 100.0f;
static const float s_name_catalog_label_width_default = 150.0f;

static float s_name_catalog_label_width_max(LDKUIContext *ui)
{
  float width = s_name_catalog_label_width_min;
  if (ui->current_layout != NULL)
  {
    width = ui->current_layout->content_rect.w -
            s_name_catalog_control_width_min - ui->current_layout->spacing;
  }
  return width < s_name_catalog_label_width_min
             ? s_name_catalog_label_width_min : width;
}

/* Same row layout and resize handle as Project Settings and Editor Settings.
 * Each catalog keeps its own shared label column width. */
static void s_name_catalog_row_begin(LDKEditorNameCatalogState *catalog,
    LDKUIContext *ui, const char *label)
{
  if (!isfinite(catalog->label_width) || catalog->label_width <= 0.0f)
  {
    catalog->label_width = s_name_catalog_label_width_default;
  }

  float max_width = s_name_catalog_label_width_max(ui);
  if (catalog->label_width < s_name_catalog_label_width_min)
  {
    catalog->label_width = s_name_catalog_label_width_min;
  }
  if (catalog->label_width > max_width)
  {
    catalog->label_width = max_width;
  }

  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  ldk_ui_begin_horizontal(ui);

  float spacing = ui->current_layout != NULL ? ui->current_layout->spacing
                                             : LDK_UI_DEFAULT_SPACING;
  float label_width = catalog->label_width - spacing;
  ldk_ui_set_next_width(ui, ldk_ui_px(label_width < 1.0f ? 1.0f : label_width));
  ldk_ui_label(ui, label);

  catalog->label_width = ldk_ui_resize_handle_vertical(ui,
      catalog->label_width, s_name_catalog_label_width_min,
      s_name_catalog_label_width_max(ui));
}

void ldki_editor_name_catalog_draw(LDKEditorNameCatalogState *catalog,
    const LDKEditorNameCatalogDesc *desc, LDKEditorContext *editor)
{
  LDKUIContext *ui = &editor->ui;

  if (!editor->project.loaded)
  {
    char message[128];
    snprintf(message, sizeof(message),
        "Open a project to edit its %s catalog.", desc->name);
    ldk_ui_label(ui, message);
    return;
  }

  s_name_catalog_draft_load(catalog, editor, desc);
  if (!catalog->draft_loaded)
  {
    char message[64];
    snprintf(message, sizeof(message), "%s catalog is unavailable.", desc->title);
    ldk_ui_label(ui, message);
    return;
  }

  bool editable = !editor->project_build.active &&
      editor->editor_state == LDK_EDITOR_STATE_STOPED;

  ldk_ui_set_next_weight(ui, 0.0f);
  ldk_ui_label(ui, desc->description);

  ldk_ui_begin_disabled(ui, !editable);
  catalog->scroll = ldk_ui_begin_scrollview(
      ui, catalog->scroll,
      LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED);

  for (u32 i = 0; i < desc->count; ++i)
  {
    char label[32];
    snprintf(label, sizeof(label), "%s %u", desc->row_label, i);

    ldk_ui_push_id_u32(ui, i);
    s_name_catalog_row_begin(catalog, ui, label);
    if (s_name_catalog_entry_is_fixed(desc, i))
    {
      ldk_ui_set_next_disabled(ui, true);
    }
    ldk_ui_input_box(ui, catalog->draft[i], (u32)sizeof(catalog->draft[i]));
    ldk_ui_end_horizontal(ui);
    ldk_ui_pop_id(ui);
  }

  ldk_ui_end_scrollview(ui);

  if (catalog->error[0])
  {
    ldk_ui_set_next_weight(ui, 0.0f);
    ldk_ui_label(ui, catalog->error);
  }

  if (!editable)
  {
    ldk_ui_set_next_weight(ui, 0.0f);
    char message[128];
    snprintf(message, sizeof(message),
        "%s catalog editing is available only in STOP, outside a build.",
        desc->title);
    ldk_ui_label(ui, message);
  }

  ldk_ui_set_next_weight(ui, 0.0f);
  ldk_ui_horizontal_line(ui);
  ldk_ui_set_next_weight(ui, 0.0f);
  ldk_ui_begin_horizontal(ui);
  ldk_ui_spacer(ui);

  ldk_ui_set_next_weight(ui, 0.0f);
  bool saved = ldk_ui_button(ui, "Save") && s_name_catalog_apply(catalog, editor, desc);
  ldk_ui_end_disabled(ui);

  ldk_ui_set_next_weight(ui, 0.0f);
  bool canceled = ldk_ui_button(ui, "Cancel");
  ldk_ui_end_horizontal(ui);

  if (saved || canceled)
    catalog->close_requested = true;
}
