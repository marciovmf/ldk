#include "ldk_editor_settings.h"
#include "ldk_editor_build.h"
#include "ldk_editor_color_picker.h"
#include "ldk_editor_internal.h"
#include "ldk_editor_console.h"
#include "ldk_editor_font.h"
#include "ldk_editor_game_viewer.h"
#include "inspector/ldk_editor_inspector.h"
#include "scene/ldk_editor_scene_ops.h"
#include "ldk_os.h"
#include <module/ldk_ui.h>
#include <stdx/stdx_ini.h>
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct LDKEditorSettingsDraft
{
  bool initialized;
  bool dirty;
  bool restore_last_project;
  bool open_folders_single_click;
  char ui_scale[32];
  char font_size[32];
  char camera_fov[32];
  char camera_near_clip[32];
  char camera_far_clip[32];
  char font_path[X_FS_PATH_MAX_LENGTH];
  char cmake_path[X_FS_PATH_MAX_LENGTH];
  rgba32 debug_color;
  rgba32 collider_color;
  rgba32 collider_selected_color;
  rgba32 collider_disabled_color;
  rgba32 selection_color_1;
  rgba32 selection_color_2;
  float debug_line_width;
  float selection_line_width;
  float selection_pulse_seconds;
  LDKEditorFileAssociation
      file_associations[LDK_EDITOR_FILE_ASSOCIATION_CAPACITY];
  u32 file_association_count;
} LDKEditorSettingsDraft;

static void s_editor_settings_association_name_suggest(
    LDKEditorFileAssociation *association)
{
  XSlice stem;
  size_t length;

  if (association == NULL || association->program[0] == 0 ||
      (association->name[0] != 0 &&
          strcmp(association->name, "New program") != 0))
  {
    return;
  }

  stem = x_fs_path_stem_cstr(association->program);
  length = stem.length;
  if (length == 0)
  {
    return;
  }

  if (length >= sizeof(association->name))
  {
    length = sizeof(association->name) - 1u;
  }

  memcpy(association->name, stem.ptr, length);
  association->name[length] = 0;
}

static void s_editor_settings_draft_reset(
    LDKEditorSettingsDraft *draft, const LDKEditorContext *editor)
{
  if (draft == NULL || editor == NULL)
  {
    return;
  }

  memset(draft, 0, sizeof(*draft));
  draft->initialized = true;
  snprintf(draft->cmake_path, sizeof(draft->cmake_path), "%s", editor->cmake_path.buf);
  draft->restore_last_project = editor->restore_last_project;
  draft->open_folders_single_click =
      editor->file_explorer_open_folders_single_click;
  snprintf(draft->ui_scale, sizeof(draft->ui_scale), "%.2f",
      editor->editor_ui_scale);
  snprintf(draft->font_size, sizeof(draft->font_size), "%d",
      editor->editor_font_size);
  snprintf(draft->font_path, sizeof(draft->font_path), "%s",
      editor->editor_font.buf);
  snprintf(draft->camera_fov, sizeof(draft->camera_fov), "%.9g",
      editor->editor_camera_fov);
  snprintf(draft->camera_near_clip, sizeof(draft->camera_near_clip), "%.9g",
      editor->editor_camera_near_clip);
  snprintf(draft->camera_far_clip, sizeof(draft->camera_far_clip), "%.9g",
      editor->editor_camera_far_clip);
  draft->debug_color = editor->debug_color;
  draft->collider_color = editor->collider_color;
  draft->collider_selected_color = editor->collider_selected_color;
  draft->collider_disabled_color = editor->collider_disabled_color;
  draft->selection_color_1 = editor->selection_color_1;
  draft->selection_color_2 = editor->selection_color_2;
  draft->debug_line_width = editor->debug_line_width;
  draft->selection_line_width = editor->selection_line_width;
  draft->selection_pulse_seconds = editor->selection_pulse_seconds;
  draft->file_association_count = editor->file_association_count;
  memcpy(draft->file_associations, editor->file_associations,
      sizeof(draft->file_associations));
}

static bool s_editor_settings_number_parse(
    const char *text, float *out_value)
{
  char *end = NULL;
  float value;

  if (text == NULL || out_value == NULL)
  {
    return false;
  }

  value = strtof(text, &end);
  if (end == text)
  {
    return false;
  }

  while (*end != 0 && isspace((u8)*end))
  {
    ++end;
  }

  if (*end != 0 || !isfinite(value))
  {
    return false;
  }

  *out_value = value;
  return true;
}

static bool s_editor_settings_integer_parse(
    const char *text, i32 *out_value)
{
  char *end = NULL;
  long value;

  if (text == NULL || out_value == NULL)
  {
    return false;
  }

  value = strtol(text, &end, 10);
  if (end == text)
  {
    return false;
  }

  while (*end != 0 && isspace((u8)*end))
  {
    ++end;
  }

  if (*end != 0 || value < INT32_MIN || value > INT32_MAX)
  {
    return false;
  }

  *out_value = (i32)value;
  return true;
}

static bool s_editor_settings_save(LDKEditorContext *editor,
    LDKEditorSettingsDraft *draft)
{
  XIni ini = {0};
  XIniError error = {0};
  const char *association_prefix = ".file_association.";
  size_t association_prefix_length = strlen(association_prefix);
  float ui_scale;
  float camera_fov;
  float camera_near_clip;
  float camera_far_clip;
  i32 font_size;
  XFSPath old_font_path;
  LDKAssetFont old_font;
  LDKFontInstance *old_font_instance;
  i32 old_font_size;
  bool font_changed;
  bool ok;

  if (editor == NULL || draft == NULL ||
      editor->editor_config_path.length == 0 ||
      !s_editor_settings_number_parse(draft->ui_scale, &ui_scale) ||
      ui_scale < 0.5f || ui_scale > 2.0f ||
      !s_editor_settings_integer_parse(draft->font_size, &font_size) ||
      font_size < 6 || font_size > 96 || draft->font_path[0] == 0 ||
      !s_editor_settings_number_parse(draft->camera_fov, &camera_fov) ||
      camera_fov <= 1.0f || camera_fov >= 179.0f ||
      !s_editor_settings_number_parse(
          draft->camera_near_clip, &camera_near_clip) ||
      camera_near_clip <= 0.0f ||
      !s_editor_settings_number_parse(
          draft->camera_far_clip, &camera_far_clip) ||
      camera_far_clip <= camera_near_clip ||
      !isfinite(draft->debug_line_width) ||
      draft->debug_line_width < LDK_EDITOR_LINE_WIDTH_MIN ||
      draft->debug_line_width > LDK_EDITOR_LINE_WIDTH_MAX ||
      !isfinite(draft->selection_line_width) ||
      draft->selection_line_width < LDK_EDITOR_LINE_WIDTH_MIN ||
      draft->selection_line_width > LDK_EDITOR_LINE_WIDTH_MAX ||
      !isfinite(draft->selection_pulse_seconds) ||
      draft->selection_pulse_seconds < LDK_EDITOR_SELECTION_PULSE_SECONDS_MIN ||
      draft->selection_pulse_seconds > LDK_EDITOR_SELECTION_PULSE_SECONDS_MAX)
  {
    return false;
  }

  XFSPath cmake_path = editor->cmake_path;
  if (strcmp(draft->cmake_path, editor->cmake_path.buf) != 0)
  {
    if (editor->project_build.active ||
        !ldki_editor_cmake_path_validate(draft->cmake_path, &cmake_path))
    {
      ldki_editor_log_error(editor, "Cannot change CMake during a build or select an invalid executable. CMake 4.3 or newer is required.");
      return false;
    }
  }

  old_font_path = editor->editor_font;
  old_font = editor->font;
  old_font_instance = editor->font_instance;
  old_font_size = editor->editor_font_size;
  font_changed = strcmp(editor->editor_font.buf, draft->font_path) != 0 ||
                 editor->editor_font_size != font_size;

  if (font_changed &&
      !ldki_editor_font_apply(editor, draft->font_path, font_size))
  {
    return false;
  }

  if (!x_ini_load_file(editor->editor_config_path.buf, &ini, &error))
  {
    if (font_changed)
    {
      editor->font = old_font;
      editor->font_instance = old_font_instance;
      editor->ui.font = old_font_instance;
      editor->editor_font = old_font_path;
      editor->editor_font_size = old_font_size;
    }
    return false;
  }

  for (i32 section_i = x_ini_section_count(&ini) - 1; section_i >= 0;
       --section_i)
  {
    const char *section = x_ini_section_name(&ini, section_i);
    if (section != NULL &&
        strncmp(section, association_prefix, association_prefix_length) == 0)
    {
      char section_name[128];
      snprintf(section_name, sizeof(section_name), "%s", section);
      x_ini_remove_section(&ini, section_name);
    }
  }

  ok = x_ini_set(&ini, ".editor", "cmake_path", cmake_path.buf) &&
       x_ini_set_bool(&ini, ".editor", "restore_last_project",
           draft->restore_last_project) &&
       x_ini_set_bool(&ini, ".editor",
           "file_explorer_open_folders_single_click",
           draft->open_folders_single_click) &&
       x_ini_set_f32(&ini, ".editor", "ui_scale", ui_scale) &&
       x_ini_set_i32(&ini, ".editor", "font_size", font_size) &&
       x_ini_set(&ini, ".editor", "font", draft->font_path) &&
       x_ini_set_f32(&ini, ".editor", "camera_fov", camera_fov) &&
       x_ini_set_f32(
           &ini, ".editor", "camera_near_clip", camera_near_clip) &&
       x_ini_set_f32(
           &ini, ".editor", "camera_far_clip", camera_far_clip) &&
       x_ini_set_u32_hex(
           &ini, ".editor", "debug_color", draft->debug_color) &&
       x_ini_set_u32_hex(
           &ini, ".editor", "collider_color", draft->collider_color) &&
       x_ini_set_u32_hex(&ini, ".editor", "collider_selected_color",
           draft->collider_selected_color) &&
       x_ini_set_u32_hex(&ini, ".editor", "collider_disabled_color",
           draft->collider_disabled_color) &&
       x_ini_set_u32_hex(
           &ini, ".editor", "selection_color_1", draft->selection_color_1) &&
       x_ini_set_u32_hex(
           &ini, ".editor", "selection_color_2", draft->selection_color_2) &&
       x_ini_set_f32(&ini, ".editor", "debug_line_width",
           draft->debug_line_width) &&
       x_ini_set_f32(&ini, ".editor", "selection_line_width",
           draft->selection_line_width) &&
       x_ini_set_f32(&ini, ".editor", "selection_pulse_seconds",
           draft->selection_pulse_seconds);

  (void)x_ini_remove(&ini, ".editor", "source_viewer_path");
  (void)x_ini_remove(&ini, ".editor", "source_viewer_args");

  for (u32 i = 0; ok && i < draft->file_association_count; ++i)
  {
    char section[64];
    LDKEditorFileAssociation *association = &draft->file_associations[i];

    snprintf(section, sizeof(section), ".file_association.%u", i);

    ok = x_ini_set(&ini, section, "name", association->name) &&
         x_ini_set(&ini, section, "program", association->program) &&
         x_ini_set(&ini, section, "arguments", association->arguments) &&
         x_ini_set(&ini, section, "extensions", association->extensions) &&
         x_ini_set_bool(&ini, section, "source_editor", association->source_editor);
  }

  if (ok)
  {
    ok = x_ini_write_file(editor->editor_config_path.buf, &ini, &error);
  }
  x_ini_free(&ini);

  if (!ok)
  {
    if (font_changed)
    {
      editor->font = old_font;
      editor->font_instance = old_font_instance;
      editor->ui.font = old_font_instance;
      editor->editor_font = old_font_path;
      editor->editor_font_size = old_font_size;
    }
    return false;
  }

  editor->cmake_path = cmake_path;
  snprintf(draft->cmake_path, sizeof(draft->cmake_path), "%s", cmake_path.buf);
  editor->restore_last_project = draft->restore_last_project;
  editor->file_explorer_open_folders_single_click =
      draft->open_folders_single_click;
  if (editor->editor_ui_scale != ui_scale)
    editor->ui_session_scale = 0.0f;
  editor->editor_ui_scale = ui_scale;
  editor->editor_font_size = font_size;
  editor->editor_camera_fov = camera_fov;
  editor->editor_camera_near_clip = camera_near_clip;
  editor->editor_camera_far_clip = camera_far_clip;
  editor->debug_color = draft->debug_color;
  editor->collider_color = draft->collider_color;
  editor->collider_selected_color = draft->collider_selected_color;
  editor->collider_disabled_color = draft->collider_disabled_color;
  editor->selection_color_1 = draft->selection_color_1;
  editor->selection_color_2 = draft->selection_color_2;
  editor->debug_line_width = draft->debug_line_width;
  editor->selection_line_width = draft->selection_line_width;
  editor->selection_pulse_seconds = draft->selection_pulse_seconds;
  x_fs_path_set(&editor->editor_font, draft->font_path);
  if (x_fs_path_is_absolute_cstr(editor->editor_font.buf))
  {
    x_fs_path_normalize(&editor->editor_font);
  }
  editor->file_association_count = draft->file_association_count;
  memcpy(editor->file_associations, draft->file_associations,
      sizeof(editor->file_associations));

  snprintf(draft->font_path, sizeof(draft->font_path), "%s",
      editor->editor_font.buf);
  snprintf(draft->ui_scale, sizeof(draft->ui_scale), "%.2f",
      editor->editor_ui_scale);
  snprintf(draft->font_size, sizeof(draft->font_size), "%d",
      editor->editor_font_size);
  snprintf(draft->camera_fov, sizeof(draft->camera_fov), "%.9g",
      editor->editor_camera_fov);
  snprintf(draft->camera_near_clip, sizeof(draft->camera_near_clip), "%.9g",
      editor->editor_camera_near_clip);
  snprintf(draft->camera_far_clip, sizeof(draft->camera_far_clip), "%.9g",
      editor->editor_camera_far_clip);
  draft->dirty = false;
  return true;
}

static const float s_editor_settings_label_width_min = 80.0f;
static const float s_editor_settings_control_width_min = 100.0f;

static float s_editor_settings_label_width_clamp(
    LDKUIContext *ui, float width)
{
  float max_width = s_editor_settings_label_width_min;
  float spacing = LDK_UI_DEFAULT_SPACING;

  if (ui != NULL && ui->current_layout != NULL)
  {
    spacing = ui->current_layout->spacing;
    max_width = ui->current_layout->content_rect.w -
                s_editor_settings_control_width_min - spacing;
    if (max_width < s_editor_settings_label_width_min)
    {
      max_width = s_editor_settings_label_width_min;
    }
  }

  if (width < s_editor_settings_label_width_min)
  {
    return s_editor_settings_label_width_min;
  }
  if (width > max_width)
  {
    return max_width;
  }
  return width;
}

static void s_editor_settings_row_begin(
    LDKEditorContext *editor, const char *label)
{
  LDKUIContext *ui = &editor->ui;
  float spacing;
  float label_width;
  float max_width;

  if (!isfinite(editor->settings_label_width) ||
      editor->settings_label_width <= 0.0f)
  {
    editor->settings_label_width = LDK_EDITOR_SETTINGS_LABEL_WIDTH_DEFAULT;
  }

  editor->settings_label_width =
      s_editor_settings_label_width_clamp(ui, editor->settings_label_width);

  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  ldk_ui_begin_horizontal(ui);

  spacing = ui->current_layout != NULL ? ui->current_layout->spacing
                                       : LDK_UI_DEFAULT_SPACING;
  label_width = editor->settings_label_width - spacing;
  if (label_width < 1.0f)
  {
    label_width = 1.0f;
  }

  ldk_ui_set_next_width(ui, ldk_ui_px(label_width));
  ldk_ui_label(ui, label != NULL ? label : "");

  max_width = ui->current_layout != NULL
                  ? ui->current_layout->content_rect.w -
                        s_editor_settings_control_width_min - spacing
                  : editor->settings_label_width;
  if (max_width < s_editor_settings_label_width_min)
  {
    max_width = s_editor_settings_label_width_min;
  }

  editor->settings_label_width = ldk_ui_resize_handle_vertical(ui,
      editor->settings_label_width, s_editor_settings_label_width_min,
      max_width);
}

static u32 s_editor_settings_input_row_typed(LDKEditorContext *editor,
    const char *label, char *buffer, u32 buffer_size,
    LDKUIInputType input_type)
{
  LDKUIContext *ui = &editor->ui;
  u32 result;

  s_editor_settings_row_begin(editor, label);
  result = ldk_ui_input_box_typed(ui, buffer, buffer_size, input_type);
  ldk_ui_end_horizontal(ui);
  return result;
}

static u32 s_editor_settings_input_row(LDKEditorContext *editor,
    const char *label, char *buffer, u32 buffer_size)
{
  return s_editor_settings_input_row_typed(
      editor, label, buffer, buffer_size, LDK_UI_INPUT_TYPE_TEXT);
}

static u32 s_editor_settings_browse_row(LDKEditorContext *editor,
    const char *label, char *buffer, u32 buffer_size, const char *dialog_title,
    const char *filter)
{
  LDKUIContext *ui = &editor->ui;
  u32 result = 0;

  s_editor_settings_row_begin(editor, label);
  result = ldk_ui_input_box(ui, buffer, buffer_size);
  ldk_ui_set_next_weight(ui, 0.0f);
  if (ldk_ui_button(ui, "..."))
  {
    XFSPath path = {0};
    if (ldk_os_dialog_show_open_file(
            editor->window, dialog_title, filter, &path))
    {
      x_fs_path_normalize(&path);
      snprintf(buffer, buffer_size, "%s", path.buf);
      result |= LDK_UI_INPUT_BOX_CHANGED | LDK_UI_INPUT_BOX_COMMITTED;
    }
  }
  ldk_ui_end_horizontal(ui);
  return result;
}

static bool s_editor_settings_color_row(
    LDKEditorContext *editor, const char *label, rgba32 *color)
{
  if (editor == NULL || color == NULL)
  {
    return false;
  }

  rgba32 previous = *color;
  s_editor_settings_row_begin(editor, label);
  (void)ldki_editor_color_field(editor, color, false);
  ldk_ui_end_horizontal(&editor->ui);
  return *color != previous;
}

static bool s_editor_settings_slider_row(LDKEditorContext *editor,
    const char *label, float *value, float minimum, float maximum)
{
  if (editor == NULL || value == NULL)
  {
    return false;
  }

  LDKUIContext *ui = &editor->ui;
  float previous = *value;
  s_editor_settings_row_begin(editor, label);
  *value = ldk_ui_slider_input(ui, *value, minimum, maximum);
  ldk_ui_end_horizontal(ui);
  return *value != previous;
}

static bool s_editor_settings_area_button(
    LDKUIContext *ui, LDKUIId id, const char *label)
{
  LDKUIRect rect = ldk_ui_area_header_rect(ui);
  float width = ldk_ttf_measure_text_cstr(ui->font, label).w + 16.0f;
  rect.x += rect.w - width - LDK_UI_DEFAULT_PADDING;
  rect.y += (rect.h - LDK_UI_DEFAULT_CONTROL_HEIGHT) * 0.5f;
  rect.w = width;
  rect.h = LDK_UI_DEFAULT_CONTROL_HEIGHT;
  return ldk_ui_widget_button_flat(ui, id, label, rect);
}

void ldki_editor_settings_show(LDKEditor *opaque_editor, void *data)
{
  static LDKUIPoint scroll = {0};
  static LDKEditorSettingsDraft draft = {0};
  static bool external_programs_expanded = true;
  static bool look_and_feel_expanded = true;
  static bool camera_expanded = true;
  static bool general_expanded = true;
  static bool build_tools_expanded = true;
  static bool program_expanded[LDK_EDITOR_FILE_ASSOCIATION_CAPACITY] = {0};
  static bool expansion_initialized = false;
  LDKEditorContext *editor = (LDKEditorContext *)opaque_editor;
  LDKUIContext *ui;
  bool delete_requested = false;
  u32 delete_index = 0;
  (void)data;

  if (editor == NULL)
  {
    return;
  }

  if (!draft.initialized)
  {
    s_editor_settings_draft_reset(&draft, editor);
  }

  if (!expansion_initialized)
  {
    for (u32 i = 0; i < LDK_EDITOR_FILE_ASSOCIATION_CAPACITY; ++i)
    {
      program_expanded[i] = true;
    }
    expansion_initialized = true;
  }

  ui = &editor->ui;
  scroll = ldk_ui_begin_scrollview(
      ui, scroll, LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED);

  general_expanded =
      ldk_ui_begin_area(ui, "General", general_expanded);
  if (general_expanded)
  {
    bool restore_last_project;
    s_editor_settings_row_begin(editor, "Restore last project");
    ldk_ui_set_next_weight(ui, 0.0f);
    restore_last_project = ldk_ui_toggle(ui, draft.restore_last_project);
    if (restore_last_project != draft.restore_last_project)
    {
      draft.restore_last_project = restore_last_project;
      draft.dirty = true;
    }
    ldk_ui_spacer(ui);
    ldk_ui_end_horizontal(ui);
  }
  ldk_ui_end_area(ui);

  ldk_ui_set_next_height(ui, ldk_ui_px(0.0f));
  ldk_ui_spacer(ui);
  camera_expanded =
      ldk_ui_begin_area(ui, "Camera", camera_expanded);
  if (camera_expanded)
  {
    u32 result = 0;

    result |= s_editor_settings_input_row_typed(editor, "Field of view",
        draft.camera_fov, (u32)sizeof(draft.camera_fov),
        LDK_UI_INPUT_TYPE_DECIMAL);
    result |= s_editor_settings_input_row_typed(editor, "Near clip",
        draft.camera_near_clip, (u32)sizeof(draft.camera_near_clip),
        LDK_UI_INPUT_TYPE_DECIMAL);
    result |= s_editor_settings_input_row_typed(editor, "Far clip",
        draft.camera_far_clip, (u32)sizeof(draft.camera_far_clip),
        LDK_UI_INPUT_TYPE_DECIMAL);

    if ((result & LDK_UI_INPUT_BOX_CHANGED) != 0)
    {
      draft.dirty = true;
    }
  }
  ldk_ui_end_area(ui);

  ldk_ui_set_next_height(ui, ldk_ui_px(0.0f));
  ldk_ui_spacer(ui);
  build_tools_expanded = ldk_ui_begin_area(ui, "Build Tools", build_tools_expanded);
  if (build_tools_expanded)
  {
    if (s_editor_settings_browse_row(editor, "CMake executable",
        draft.cmake_path, (u32)sizeof(draft.cmake_path), "Locate CMake 4.3 or newer",
        "Programs\0*.exe\0All Files\0*.*\0\0") & LDK_UI_INPUT_BOX_CHANGED)
      draft.dirty = true;
  }
  ldk_ui_end_area(ui);
  ldk_ui_set_next_height(ui, ldk_ui_px(0.0f));
  ldk_ui_spacer(ui);
  bool external_programs_open = ldk_ui_begin_area(
      ui, "External programs", external_programs_expanded);
  external_programs_expanded = external_programs_open;
  ldk_ui_set_next_disabled(ui,
      draft.file_association_count >= LDK_EDITOR_FILE_ASSOCIATION_CAPACITY);
  if (s_editor_settings_area_button(ui, 0x53455441u, "Add"))
  {
    u32 index = draft.file_association_count++;
    LDKEditorFileAssociation *association = &draft.file_associations[index];
    memset(association, 0, sizeof(*association));
    snprintf(association->name, sizeof(association->name), "New program");
    snprintf(association->arguments, sizeof(association->arguments),
        "%%file%%");
    program_expanded[index] = true;
    external_programs_expanded = true;
    draft.dirty = true;
  }

  if (external_programs_open)
  {
    const char *tools[LDK_EDITOR_FILE_ASSOCIATION_CAPACITY + 1u];
    u32 selected = 0;
    tools[0] = "None";
    for (u32 i = 0; i < draft.file_association_count; ++i)
    {
      const LDKEditorFileAssociation *tool = &draft.file_associations[i];
      tools[i + 1u] = tool->name[0] ? tool->name : "New program";
      if (tool->source_editor) selected = i + 1u;
    }
    s_editor_settings_row_begin(editor, "Source Editor");
    u32 next = ldk_ui_combo_box(ui, tools,
        draft.file_association_count + 1u, selected);
    ldk_ui_end_horizontal(ui);
    if (next != selected && next <= draft.file_association_count)
    {
      for (u32 i = 0; i < draft.file_association_count; ++i)
        draft.file_associations[i].source_editor = (next == i + 1u);
      draft.dirty = true;
    }
    ldk_ui_label(ui,
        "Use %file% and %line% in Arguments. Extensions may be separated by spaces, "
        "commas, or semicolons.");

    for (u32 i = 0; i < draft.file_association_count; ++i)
    {
      LDKEditorFileAssociation *association = &draft.file_associations[i];
      u32 result = 0;
      const char *title =
          association->name[0] != 0 ? association->name : "New program";

      ldk_ui_push_id_u32(ui, i + 1u);
      program_expanded[i] =
          ldk_ui_begin_area(ui, title, program_expanded[i]);
      if (s_editor_settings_area_button(ui, 0x53455452u + i, "Remove"))
      {
        delete_requested = true;
        delete_index = i;
      }

      if (program_expanded[i])
      {
        u32 program_result;

        result |= s_editor_settings_input_row(editor, "Name", association->name,
            (u32)sizeof(association->name));
        program_result = s_editor_settings_browse_row(editor, "Program",
            association->program, (u32)sizeof(association->program),
            "Choose Program", "Programs\0*.exe\0All Files\0*.*\0\0");
        if ((program_result & LDK_UI_INPUT_BOX_CHANGED) != 0)
        {
          s_editor_settings_association_name_suggest(association);
        }
        result |= program_result;
        result |= s_editor_settings_input_row(editor, "Arguments",
            association->arguments, (u32)sizeof(association->arguments));
        result |= s_editor_settings_input_row(editor, "Associations",
            association->extensions, (u32)sizeof(association->extensions));
      }
      ldk_ui_end_area(ui);
      ldk_ui_pop_id(ui);

      if ((result & LDK_UI_INPUT_BOX_CHANGED) != 0)
      {
        draft.dirty = true;
      }

      if (delete_requested)
      {
        break;
      }
      if (i + 1u < draft.file_association_count)
      {
        ldk_ui_set_next_height(ui, ldk_ui_px(0.0f));
        ldk_ui_spacer(ui);
      }
    }
  }
  ldk_ui_end_area(ui);

  if (delete_requested && delete_index < draft.file_association_count)
  {
    for (u32 i = delete_index; i + 1 < draft.file_association_count; ++i)
    {
      draft.file_associations[i] = draft.file_associations[i + 1];
      program_expanded[i] = program_expanded[i + 1];
    }
    draft.file_association_count -= 1;
    memset(&draft.file_associations[draft.file_association_count], 0,
        sizeof(draft.file_associations[draft.file_association_count]));
    program_expanded[draft.file_association_count] = true;
    draft.dirty = true;
  }

  ldk_ui_set_next_height(ui, ldk_ui_px(0.0f));
  ldk_ui_spacer(ui);
  look_and_feel_expanded =
      ldk_ui_begin_area(ui, "Look and feel", look_and_feel_expanded);
  if (look_and_feel_expanded)
  {
    bool single_click;
    bool color_changed;
    u32 result = 0;

    s_editor_settings_row_begin(editor, "Open folders with single click");
    ldk_ui_set_next_weight(ui, 0.0f);
    single_click = ldk_ui_toggle(ui, draft.open_folders_single_click);
    if (single_click != draft.open_folders_single_click)
    {
      draft.open_folders_single_click = single_click;
      draft.dirty = true;
    }
    ldk_ui_spacer(ui);
    ldk_ui_end_horizontal(ui);

    result |= s_editor_settings_input_row_typed(editor, "UI scale",
        draft.ui_scale, (u32)sizeof(draft.ui_scale),
        LDK_UI_INPUT_TYPE_DECIMAL);
    result |= s_editor_settings_input_row_typed(editor, "Font size",
        draft.font_size, (u32)sizeof(draft.font_size),
        LDK_UI_INPUT_TYPE_INTEGER);
    result |= s_editor_settings_browse_row(editor, "Editor font",
        draft.font_path, (u32)sizeof(draft.font_path), "Choose Editor Font",
        "TrueType Font\0*.ttf\0All Files\0*.*\0\0");

    color_changed = s_editor_settings_color_row(
        editor, "Debug color", &draft.debug_color);
    color_changed = s_editor_settings_color_row(
                        editor, "Collider color",
                        &draft.collider_color) ||
                    color_changed;
    color_changed = s_editor_settings_color_row(
                        editor, "Collider selected color",
                        &draft.collider_selected_color) ||
                    color_changed;
    color_changed = s_editor_settings_color_row(
                        editor, "Collider disabled color",
                        &draft.collider_disabled_color) ||
                    color_changed;
    color_changed = s_editor_settings_color_row(
                        editor, "Selection color 1",
                        &draft.selection_color_1) ||
                    color_changed;
    color_changed = s_editor_settings_color_row(
                        editor, "Selection color 2",
                        &draft.selection_color_2) ||
                    color_changed;
    if (color_changed)
    {
      draft.dirty = true;
    }

    if (s_editor_settings_slider_row(editor, "Debug line width",
            &draft.debug_line_width, LDK_EDITOR_LINE_WIDTH_MIN,
            LDK_EDITOR_LINE_WIDTH_MAX) ||
        s_editor_settings_slider_row(editor, "Selection line width",
            &draft.selection_line_width, LDK_EDITOR_LINE_WIDTH_MIN,
            LDK_EDITOR_LINE_WIDTH_MAX) ||
        s_editor_settings_slider_row(editor, "Selection pulse seconds",
            &draft.selection_pulse_seconds,
            LDK_EDITOR_SELECTION_PULSE_SECONDS_MIN,
            LDK_EDITOR_SELECTION_PULSE_SECONDS_MAX))
    {
      draft.dirty = true;
    }

    if ((result & LDK_UI_INPUT_BOX_CHANGED) != 0)
    {
      draft.dirty = true;
    }
  }
  ldk_ui_end_area(ui);

  ldk_ui_end_scrollview(ui);

  ldk_ui_set_next_weight(ui, 0.0f);
  ldk_ui_horizontal_line(ui);
  ldk_ui_set_next_weight(ui, 0.0f);
  ldk_ui_begin_horizontal(ui);
  ldk_ui_spacer(ui);

  ldk_ui_set_next_disabled(ui, !draft.dirty);
  ldk_ui_set_next_weight(ui, 0.0f);
  if (ldk_ui_button(ui, "Save"))
  {
    if (!s_editor_settings_save(editor, &draft))
    {
      ldki_editor_log_error(editor,
          "Failed to save editor settings. Check UI scale, font settings, and "
          "camera values and CMake configuration.");
    }
    else
    {
      ldki_editor_log_info(editor, "Editor settings saved.");
    }
  }

  ldk_ui_set_next_weight(ui, 0.0f);
  if (ldk_ui_button(ui, "Cancel"))
  {
    s_editor_settings_draft_reset(&draft, editor);
  }
  ldk_ui_end_horizontal(ui);
}

bool ldki_editor_ini_bool_write(
    const XFSPath *path, const char *key, bool value)
{
  XIni ini = {0};
  XIniError error = {0};
  bool result;

  if (path == NULL || key == NULL || !x_ini_load_file(path->buf, &ini, &error))
  {
    return false;
  }

  result = x_ini_set_bool(&ini, ".editor", key, value) &&
           x_ini_write_file(path->buf, &ini, &error);
  x_ini_free(&ini);
  return result;
}

/* Manual docking expansion is independent of exclusive mode on Play. */
void ldki_editor_game_view_expanded_set(
    LDKEditorContext *editor, bool expanded)
{
  if (editor == NULL || editor->game_view_expanded == expanded)
  {
    return;
  }

  /* Keep the UI navigable even if saving the preference fails. */
  editor->game_view_expanded = expanded;
  if (!ldki_editor_ini_bool_write(
          &editor->editor_config_path, "game_view_expanded", expanded))
  {
    ldki_editor_log_warning(
        editor, "Could not save the Game View expansion preference.");
  }
}

static bool s_editor_file_association_legacy_command_parse(
    const char *command, LDKEditorFileAssociation *association)
{
  const char *cursor;
  const char *begin;
  const char *end;
  size_t length;

  if (command == NULL || association == NULL)
  {
    return false;
  }

  cursor = command;
  while (*cursor != 0 && isspace((u8)*cursor))
  {
    ++cursor;
  }

  if (*cursor == 0)
  {
    return false;
  }

  if (*cursor == '"')
  {
    begin = ++cursor;
    while (*cursor != 0 && *cursor != '"')
    {
      ++cursor;
    }

    if (*cursor != '"')
    {
      return false;
    }

    end = cursor++;
  }
  else
  {
    begin = cursor;
    while (*cursor != 0 && !isspace((u8)*cursor))
    {
      ++cursor;
    }
    end = cursor;
  }

  length = (size_t)(end - begin);
  if (length == 0 || length >= sizeof(association->program))
  {
    return false;
  }

  memcpy(association->program, begin, length);
  association->program[length] = 0;

  while (*cursor != 0 && isspace((u8)*cursor))
  {
    ++cursor;
  }

  snprintf(association->arguments, sizeof(association->arguments), "%s",
      cursor);
  return true;
}

bool ldki_editor_last_project_path_write(
    LDKEditorContext *editor, const XFSPath *project_path)
{
  XIni ini = {0};
  XIniError error = {0};
  const char *value;
  bool ok;

  if (editor == NULL || editor->editor_config_path.length == 0)
  {
    return false;
  }

  value = project_path != NULL ? project_path->buf : "";
  if (!x_ini_load_file(editor->editor_config_path.buf, &ini, &error))
  {
    return false;
  }

  ok = x_ini_set(&ini, ".editor", "last_project", value) &&
       x_ini_set(&ini, ".editor", "last_scene",
           project_path != NULL ? editor->last_scene_path.buf : "") &&
       x_ini_write_file(editor->editor_config_path.buf, &ini, &error);
  x_ini_free(&ini);
  return ok;
}

void ldki_editor_last_project_path_update(LDKEditorContext *editor)
{
  if (editor == NULL || !editor->project.loaded)
  {
    return;
  }

  if (x_fs_path_compare(&editor->last_project_path,
          &editor->project.project_file_path) != 0)
  {
    memset(&editor->last_scene_path, 0, sizeof(editor->last_scene_path));
  }
  editor->last_project_path = editor->project.project_file_path;
  if (!ldki_editor_last_project_path_write(editor, &editor->last_project_path))
  {
    ldk_log_warning("Failed to persist the last opened project.\n");
  }
}

void ldki_editor_last_scene_path_update(LDKEditorContext *editor)
{
  if (!editor || !editor->project.loaded ||
      editor->current_scene_path.length == 0 ||
      x_fs_path_compare(&editor->last_project_path,
          &editor->project.project_file_path) != 0 ||
      x_fs_path_compare(&editor->last_scene_path,
          &editor->current_scene_path) == 0)
  {
    return;
  }

  editor->last_scene_path = editor->current_scene_path;
  if (!ldki_editor_last_project_path_write(editor, &editor->last_project_path))
  {
    ldk_log_warning("Failed to persist the last opened scene.\n");
  }
}

bool ldki_editor_config_load_from_ini(
    LDKEditorContext *editor, XIni *ini)
{
  LDK_ASSERT(editor);
  LDK_ASSERT(!editor->initialized);

  // load .editor section
  const char *EDITOR = ".editor";
  const char *font_path;
  const char *last_project;
  const char *last_scene;
  rgba32 legacy_selection_color;

  x_fs_path_set(&editor->cmake_path, x_ini_get(ini, EDITOR, "cmake_path", ""));
  editor->editor_font_size = x_ini_get_i32(ini, EDITOR, "font_size", 18);
  if (editor->editor_font_size < 6 || editor->editor_font_size > 96)
  {
    ldk_log_warning("Invalid .editor font_size. Falling back to 18.\n");
    editor->editor_font_size = 18;
  }

  editor->editor_ui_scale = x_ini_get_f32(ini, EDITOR, "ui_scale", 1.0f);
  if (!isfinite(editor->editor_ui_scale) || editor->editor_ui_scale < 0.5f)
  {
    ldk_log_warning("Invalid .editor ui_scale. Falling back to 1.0.\n");
    editor->editor_ui_scale = 1.0f;
  }
  editor->editor_ui_scale = fminf(editor->editor_ui_scale, 2.0f);
  editor->ui_session_scale = 0.0f;

  editor->debug_color = x_ini_get_u32(
      ini, EDITOR, "debug_color", LDK_EDITOR_DEBUG_COLOR_DEFAULT);
  editor->collider_color = x_ini_get_u32(
      ini, EDITOR, "collider_color", LDK_EDITOR_COLLIDER_COLOR_DEFAULT);
  editor->collider_selected_color = x_ini_get_u32(ini, EDITOR,
      "collider_selected_color", LDK_EDITOR_COLLIDER_SELECTED_COLOR_DEFAULT);
  editor->collider_disabled_color = x_ini_get_u32(ini, EDITOR,
      "collider_disabled_color", LDK_EDITOR_COLLIDER_DISABLED_COLOR_DEFAULT);

  legacy_selection_color = x_ini_get_u32(
      ini, EDITOR, "selection_color", LDK_EDITOR_SELECTION_COLOR_1_DEFAULT);
  editor->selection_color_1 = x_ini_get_u32(
      ini, EDITOR, "selection_color_1", legacy_selection_color);
  editor->selection_color_2 = x_ini_get_u32(
      ini, EDITOR, "selection_color_2", LDK_EDITOR_SELECTION_COLOR_2_DEFAULT);

  editor->debug_line_width = x_ini_get_f32(ini, EDITOR,
      "debug_line_width", LDK_EDITOR_DEBUG_LINE_WIDTH_DEFAULT);
  if (!isfinite(editor->debug_line_width) ||
      editor->debug_line_width < LDK_EDITOR_LINE_WIDTH_MIN ||
      editor->debug_line_width > LDK_EDITOR_LINE_WIDTH_MAX)
  {
    ldk_log_warning(
        "Invalid .editor debug_line_width. Falling back to 1.0.\n");
    editor->debug_line_width = LDK_EDITOR_DEBUG_LINE_WIDTH_DEFAULT;
  }

  editor->selection_line_width = x_ini_get_f32(ini, EDITOR,
      "selection_line_width", LDK_EDITOR_SELECTION_LINE_WIDTH_DEFAULT);
  if (!isfinite(editor->selection_line_width) ||
      editor->selection_line_width < LDK_EDITOR_LINE_WIDTH_MIN ||
      editor->selection_line_width > LDK_EDITOR_LINE_WIDTH_MAX)
  {
    ldk_log_warning(
        "Invalid .editor selection_line_width. Falling back to 1.0.\n");
    editor->selection_line_width = LDK_EDITOR_SELECTION_LINE_WIDTH_DEFAULT;
  }

  editor->selection_pulse_seconds = x_ini_get_f32(ini, EDITOR,
      "selection_pulse_seconds", LDK_EDITOR_SELECTION_PULSE_SECONDS_DEFAULT);
  if (!isfinite(editor->selection_pulse_seconds) ||
      editor->selection_pulse_seconds <
          LDK_EDITOR_SELECTION_PULSE_SECONDS_MIN ||
      editor->selection_pulse_seconds > LDK_EDITOR_SELECTION_PULSE_SECONDS_MAX)
  {
    ldk_log_warning(
        "Invalid .editor selection_pulse_seconds. Falling back to 3.0.\n");
    editor->selection_pulse_seconds =
        LDK_EDITOR_SELECTION_PULSE_SECONDS_DEFAULT;
  }

  editor->restore_last_project =
      x_ini_get_bool(ini, EDITOR, "restore_last_project", true);
  last_project = x_ini_get(ini, EDITOR, "last_project", "");
  if (last_project != NULL && last_project[0] != 0)
  {
    x_fs_path_set(&editor->last_project_path, last_project);
    x_fs_path_normalize(&editor->last_project_path);
  }
  last_scene = x_ini_get(ini, EDITOR, "last_scene", "");
  if (editor->last_project_path.length != 0 && last_scene && last_scene[0] &&
      x_fs_path_set(&editor->last_scene_path, last_scene) &&
      !x_fs_path_is_absolute(&editor->last_scene_path) &&
      ldki_editor_scene_path_is_scene(&editor->last_scene_path))
  {
    x_fs_path_normalize(&editor->last_scene_path);
  }
  else
  {
    memset(&editor->last_scene_path, 0, sizeof(editor->last_scene_path));
  }

  x_smallstr_from_cstr(
      &editor->editor_theme, x_ini_get(ini, EDITOR, "theme", "dark"));
  font_path =
      x_ini_get(ini, EDITOR, "font", "assets/InterDisplay-Regular.ttf");
  if (font_path == NULL || font_path[0] == 0 ||
      !x_fs_path_set(&editor->editor_font, font_path))
  {
    ldk_log_error("Invalid .editor font path.\n");
    return false;
  }

  if (x_fs_path_is_absolute_cstr(editor->editor_font.buf))
  {
    x_fs_path_normalize(&editor->editor_font);
  }

  editor->editor_camera_fov =
      x_ini_get_f32(ini, EDITOR, "camera_fov", 60.0f);
  editor->editor_camera_near_clip =
      x_ini_get_f32(ini, EDITOR, "camera_near_clip", 0.1f);
  editor->editor_camera_far_clip =
      x_ini_get_f32(ini, EDITOR, "camera_far_clip", 1000.0f);
  editor->profile = x_ini_get_bool(ini, EDITOR, "profile", false);
  editor->exclusive_mode =
      x_ini_get_bool(ini, EDITOR, "expand_on_play", false);
  editor->game_view_expanded =
      x_ini_get_bool(ini, EDITOR, "game_view_expanded", false);
  editor->show_statistics =
      x_ini_get_bool(ini, EDITOR, "show_statistics", false);
  editor->show_all_colliders =
      x_ini_get_bool(ini, EDITOR, "show_all_colliders", false);
  editor->file_explorer_open_folders_single_click = x_ini_get_bool(
      ini, EDITOR, "file_explorer_open_folders_single_click", false);

  ldki_editor_game_preview_config_load(editor, ini);
  ldki_editor_inspector_defaults_load(ini);

  memset(editor->file_associations, 0, sizeof(editor->file_associations));
  editor->file_association_count = 0;

  bool source_editor_found = false;
  const char *association_prefix = ".file_association.";
  size_t association_prefix_length = strlen(association_prefix);
  for (i32 section_i = 0; section_i < x_ini_section_count(ini) &&
                            editor->file_association_count <
                                LDK_EDITOR_FILE_ASSOCIATION_CAPACITY;
       ++section_i)
  {
    const char *section = x_ini_section_name(ini, section_i);
    if (section == NULL ||
        strncmp(section, association_prefix, association_prefix_length) != 0)
    {
      continue;
    }

    LDKEditorFileAssociation *association =
        &editor->file_associations[editor->file_association_count++];
    const char *fallback_name = section + association_prefix_length;
    const char *legacy_command;
    const char *program;

    snprintf(association->name, sizeof(association->name), "%s",
        x_ini_get(ini, section, "name", fallback_name));
    program = x_ini_get(ini, section, "program", "");
    snprintf(association->program, sizeof(association->program), "%s",
        program != NULL ? program : "");
    snprintf(association->arguments, sizeof(association->arguments), "%s",
        x_ini_get(ini, section, "arguments", ""));
    snprintf(association->extensions, sizeof(association->extensions), "%s",
        x_ini_get(ini, section, "extensions", ""));

    association->source_editor = !source_editor_found &&
        x_ini_get_bool(ini, section, "source_editor", false);
    if (association->source_editor) source_editor_found = true;

    legacy_command = x_ini_get(ini, section, "command", NULL);
    if (association->program[0] == 0 && legacy_command != NULL)
    {
      s_editor_file_association_legacy_command_parse(
          legacy_command, association);
    }
  }

  if (editor->editor_camera_fov <= 1.0f ||
      editor->editor_camera_fov >= 179.0f)
  {
    ldk_log_warning(
        "Invalid .editor camera_fov. Falling back to 60 degrees.\n");
    editor->editor_camera_fov = 60.0f;
  }

  if (editor->editor_camera_near_clip <= 0.0f)
  {
    ldk_log_warning(
        "Invalid .editor camera_near_clip. Falling back to 0.1.\n");
    editor->editor_camera_near_clip = 0.1f;
  }

  if (editor->editor_camera_far_clip <= editor->editor_camera_near_clip)
  {
    ldk_log_warning(
        "Invalid .editor camera_far_clip. It must be greater than "
        "camera_near_clip.\n");
    editor->editor_camera_far_clip =
        float_max(1000.0f, editor->editor_camera_near_clip * 1000.0f);
  }

  return true;
}
