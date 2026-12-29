#include "ldk_editor_internal.h"
#include "ldk_editor_camera.h"
#include "ldk_editor_game_viewer.h"
#include "ldk_editor_collider_gizmo.h"
#include "ldk_editor_input.h"
#include "ldk_editor_ui.h"
#include "ldk_editor_console.h"
#include "ldk_editor_settings.h"
#include "dock/ldk_editor_dock.h"
#include <ldk_script.h>
#include <ldk_image.h>
#include <time.h>
#include <ldk_os.h>
#include <component/ldk_camera.h>
#include <module/ldk_ecs.h>
#include <module/ldk_audio.h>
#include <stdx/stdx_ini.h>
#include <module/ldk_rhi.h>
#include <stdio.h>
#include <math.h>
#include <string.h>

/* Game View preview preferences are editor-local, not project settings. */
static const char *const s_game_preview_aspects[] = {
    "Project Aspect", "Free Aspect", "1:1", "4:3", "16:9",
    "16:10", "21:9", "9:16"};
static const u32 s_game_preview_ratios[][2] = {
    {0, 0}, {1, 0}, {1, 1}, {4, 3}, {16, 9},
    {16, 10}, {21, 9}, {9, 16}};

static u32 s_game_preview_aspect_count(void)
{
  return (u32)(sizeof(s_game_preview_aspects) /
      sizeof(s_game_preview_aspects[0]));
}

static void s_editor_game_preview_apply(LDKEditorContext *editor)
{
  u32 aspect = editor->game_preview_aspect;
  if (aspect >= s_game_preview_aspect_count())
    aspect = 0;
  ldk_engine_editor_game_preview_set(editor->use_game_view_resolution,
      s_game_preview_ratios[aspect][0], s_game_preview_ratios[aspect][1]);
}

void ldki_editor_game_preview_config_load(
    LDKEditorContext *editor, const XIni *ini)
{
  const char *aspect = x_ini_get(
      ini, ".editor", "game_preview_aspect", s_game_preview_aspects[0]);
  editor->game_preview_aspect = 0;
  for (u32 i = 0; i < s_game_preview_aspect_count(); ++i)
  {
    if (aspect && strcmp(aspect, s_game_preview_aspects[i]) == 0)
    {
      editor->game_preview_aspect = i;
      break;
    }
  }
  editor->use_game_view_resolution =
      x_ini_get_bool(ini, ".editor", "use_game_view_resolution", false);
  s_editor_game_preview_apply(editor);
}

static bool s_editor_game_preview_config_write(
    const LDKEditorContext *editor, u32 aspect, bool use_resolution)
{
  XIni ini = {0};
  XIniError error = {0};
  if (aspect >= s_game_preview_aspect_count() ||
      !x_ini_load_file(editor->editor_config_path.buf, &ini, &error))
    return false;

  bool ok = x_ini_set(&ini, ".editor", "game_preview_aspect",
                 s_game_preview_aspects[aspect]) &&
            x_ini_set_bool(&ini, ".editor", "use_game_view_resolution",
                use_resolution) &&
            x_ini_write_file(editor->editor_config_path.buf, &ini, &error);
  x_ini_free(&ini);
  return ok;
}

static bool s_editor_audio_volume_save(
    LDKEditorContext *editor, float volume)
{
  XIni ini = {0};
  XIniError error = {0};
  bool result;

  if (!x_ini_load_file(editor->editor_config_path.buf, &ini, &error))
  {
    return false;
  }

  result = x_ini_set_f32(&ini, ".editor", "audio_volume", volume) &&
           x_ini_write_file(editor->editor_config_path.buf, &ini, &error);
  x_ini_free(&ini);
  return result;
}

static void s_editor_audio_volume_popup(LDKEditorContext *editor,
    LDKUIId popup_id)
{
  LDKUIContext *ui = &editor->ui;
  LDKAudio *audio = (LDKAudio *)ldk_module_get(LDK_MODULE_AUDIO);
  float volume;
  float next_volume;
  char volume_text[8];

  if (!ldk_ui_begin_popup(ui, popup_id))
  {
    return;
  }

  if (!audio || !audio->is_initialized)
  {
    ldk_ui_close_current_popup(ui);
    ldk_ui_end_popup(ui);
    return;
  }

  volume = ldk_audio_master_volume_get(audio) * 100.0f;
  ldk_ui_begin_horizontal(ui);
  ldk_ui_set_next_width(ui, ldk_ui_px(160.0f));
  next_volume = ldk_ui_slider(ui, volume, 0.0f, 100.0f);
  snprintf(volume_text, sizeof(volume_text), "%.0f%%", next_volume);
  ldk_ui_set_next_weight(ui, 0.0f);
  ldk_ui_label(ui, volume_text);
  ldk_ui_end_horizontal(ui);

  if (next_volume != volume)
  {
    if (!ldk_audio_master_volume_set(audio, next_volume / 100.0f))
    {
      ldki_editor_log_warning(editor, "Failed to set master audio volume.");
    }
    else if (!s_editor_audio_volume_save(editor, next_volume / 100.0f))
    {
      ldki_editor_log_warning(editor, "Failed to save master audio volume.");
    }
  }

  ldk_ui_end_popup(ui);
}

static void s_editor_game_view_toolbar_show(LDKEditorContext *editor)
{
  LDKUIContext *ui = &editor->ui;
  const LDKUIId audio_popup_id = 0x41554456u;

  ldk_ui_set_next_height(ui,
      ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT + 2 * LDK_UI_DEFAULT_PADDING));
  ldk_ui_begin_horizontal(ui);

  LDKUIIcon icon = {0};
  icon.color_role = LDK_UI_ICON_COLOR_DEFAULT;
  icon.size.w = icon.size.h = 24;
  icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);

  {
    LDKAudio *audio = (LDKAudio *)ldk_module_get(LDK_MODULE_AUDIO);
    LDKUIRect button_rect;
    bool clicked;

    icon.uv = ldk_editor_icon_rects[
        ldk_audio_master_volume_get(audio) <= 0.0f
            ? LDK_EDITOR_ICON_AUDIO_MUTE
            : LDK_EDITOR_ICON_AUDIO];

    ldk_ui_push_id_cstr(ui, "game-audio");
    ldk_ui_set_next_width(ui, ldk_ui_px(24.0f + 2 * LDK_UI_DEFAULT_PADDING));
    ldk_ui_set_next_weight(ui, 0.0f);
    ldk_ui_set_next_disabled(ui, !audio || !audio->is_initialized);
    clicked = ldk_ui_icon_button(ui, icon, NULL);
    button_rect = ldk_ui_last_rect(ui);
    ldk_ui_pop_id(ui);

    if (clicked)
    {
      if (ldk_ui_popup_is_open(ui, audio_popup_id))
      {
        ldk_ui_close_popup(ui, audio_popup_id);
      }
      else
      {
        LDKUIPoint position = {
            button_rect.x, button_rect.y + button_rect.h};
        ldk_ui_open_popup_at(ui, audio_popup_id, position);
      }
    }
  }

  ldk_ui_push_id_cstr(ui, "show-statistics");
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_STATS];
  ldk_ui_set_next_width(ui, ldk_ui_px(24.0f + 2 * LDK_UI_DEFAULT_PADDING));
  ldk_ui_set_next_weight(ui, 0.0f);
  bool show_statistics =
      ldk_ui_toggle_icon_button(ui, icon, NULL, editor->show_statistics);
  ldk_ui_pop_id(ui);
  if (show_statistics != editor->show_statistics)
  {
    if (!ldki_editor_ini_bool_write(
            &editor->editor_config_path, "show_statistics", show_statistics))
    {
      ldki_editor_log_warning(
          editor, "Could not save the Statistics preference.");
    }
    else
    {
      editor->show_statistics = show_statistics;
    }
  }

  ldk_ui_set_next_width(ui, ldk_ui_px(LDK_UI_DEFAULT_SPACING * 2.0f));
  ldk_ui_spacer(ui);

  ldk_ui_push_id_cstr(ui, "game-view-expanded");
  ldk_ui_set_next_width(ui, ldk_ui_px(
      ldk_ttf_measure_text_cstr(ui->font, "Expand").w + 28.0f));
  ldk_ui_set_next_weight(ui, 0.0f);
  bool expand = ldk_ui_toggle_button(ui, "Expand", editor->game_view_expanded);
  ldk_ui_pop_id(ui);
  if (expand != editor->game_view_expanded)
  {
    ldki_editor_game_view_expanded_set(editor, expand);
    if (!expand)
    {
      /* Restore focus to the original dock tab, floating window or flyout. */
      ldki_editor_window_show(LDK_EDITOR_WINDOW_GAME);
    }
  }

  /* Preview only; persist changes in editor.ini, not Project Settings. */
  {
    ldk_ui_push_id_cstr(ui, "game-preview-aspect");
    ldk_ui_set_next_width(ui, ldk_ui_px(140.0f));
    ldk_ui_set_next_weight(ui, 0.0f);
    u32 aspect = ldk_ui_combo_box(ui, s_game_preview_aspects,
        s_game_preview_aspect_count(), editor->game_preview_aspect);
    ldk_ui_pop_id(ui);
    ldk_ui_push_id_cstr(ui, "game-preview-resolution");
    ldk_ui_set_next_width(ui, ldk_ui_px(
        ldk_ttf_measure_text_cstr(ui->font, "Use Game View Resolution").w + 28.0f));
    ldk_ui_set_next_weight(ui, 0.0f);
    bool use_resolution = ldk_ui_toggle_button(ui,
        "Use Game View Resolution", editor->use_game_view_resolution);
    ldk_ui_pop_id(ui);

    if (aspect != editor->game_preview_aspect ||
        use_resolution != editor->use_game_view_resolution)
    {
      if (s_editor_game_preview_config_write(editor, aspect, use_resolution))
      {
        editor->game_preview_aspect = aspect;
        editor->use_game_view_resolution = use_resolution;
        s_editor_game_preview_apply(editor);
      }
      else
      {
        ldki_editor_log_warning(editor,
            "Could not save Game View preview preferences.");
      }
    }
  }

  ldk_ui_end_horizontal(ui);
  s_editor_audio_volume_popup(editor, audio_popup_id);
}

/* Resolve the configured directory against the project root (not RunTree).
 * Use checked lengths before joining because XFSPath has fixed storage. */
static bool s_screenshot_directory(const LDKProject *project, XFSPath *out)
{
  const char *location = project->screenshot_location.buf[0]
      ? project->screenshot_location.buf : LDK_PROJECT_DEFAULT_SCREENSHOT_LOCATION;
  char path[sizeof(out->buf)];
  int length;
  if (x_fs_path_is_absolute_cstr(location))
    length = snprintf(path, sizeof(path), "%s", location);
  else if (x_fs_path_is_absolute(&project->project_root_path))
    length = snprintf(path, sizeof(path), "%s/%s",
        project->project_root_path.buf, location);
  else
  {
    XFSPath cwd = {0};
    if (!x_fs_cwd_get(&cwd))
      return false;
    length = snprintf(path, sizeof(path), "%s/%s/%s",
        cwd.buf, project->project_root_path.buf, location);
  }
  if (length <= 0 || (size_t)length >= sizeof(path) ||
      !x_fs_path_set(out, path))
    return false;
  x_fs_path_normalize(out);
  return x_fs_path_is_absolute(out) &&
      x_fs_directory_create_recursive(out->buf);
}

void ldki_editor_game_screenshot_save(LDKEditorContext *editor)
{
  if (!editor->game_screenshot_requested)
    return;
  editor->game_screenshot_requested = false;

  if (!editor->project.loaded)
  {
    ldki_editor_log_error(editor, "Cannot save screenshot: no project loaded.");
    return;
  }

  XFSPath directory = {0};
  if (!s_screenshot_directory(&editor->project, &directory))
  {
    ldki_editor_log_error(editor, "Cannot save screenshot: invalid or inaccessible screenshot location.");
    return;
  }

  LDKImage *image = ldk_renderer_game_image_capture(editor->renderer);
  if (!image)
  {
    ldki_editor_log_error(editor, "Cannot save screenshot: Game View render target unavailable.");
    return;
  }

  const char *scene_path = editor->current_scene_path.buf;
  if (editor->editor_state != LDK_EDITOR_STATE_STOPED)
  {
    const char *runtime_path = ldk_script_scene_current_path();
    if (runtime_path && runtime_path[0])
      scene_path = runtime_path;
  }
  XSlice basename = x_fs_path_basename_cstr(scene_path);
  char scene_name[X_SMALLSTR_MAX_LENGTH + 1];
  size_t scene_length = basename.length;
  if (scene_length >= sizeof(scene_name))
    scene_length = sizeof(scene_name) - 1;
  memcpy(scene_name, basename.ptr, scene_length);
  scene_name[scene_length] = 0;
  char *extension = strrchr(scene_name, '.');
  if (extension && extension != scene_name)
    *extension = 0;
  if (!scene_name[0])
    snprintf(scene_name, sizeof(scene_name), "untitled");
  for (char *p = scene_name; *p; ++p)
    if ((unsigned char)*p < 32 || strchr("<>:\"/\\|?*", *p))
      *p = '_';

  char date[7];
  time_t now = time(NULL);
  struct tm *local = localtime(&now);
  if (!local || !strftime(date, sizeof(date), "%y%m%d", local))
  {
    ldk_image_destroy(image);
    ldki_editor_log_error(editor, "Cannot save screenshot: invalid local date.");
    return;
  }

  char path[sizeof(directory.buf)];
  XFSPath output = {0};
  bool available = false;
  u32 width = ldk_image_get_width(image);
  u32 height = ldk_image_get_height(image);
  /* Preserve previous screenshots when the requested base name collides. */
  for (u32 attempt = 1; attempt <= 9999; ++attempt)
  {
    int length = attempt == 1
        ? snprintf(path, sizeof(path), "%s/%s-%s-%ux%u.png",
            directory.buf, date, scene_name, width, height)
        : snprintf(path, sizeof(path), "%s/%s-%s-%ux%u-%02u.png",
            directory.buf, date, scene_name, width, height, attempt);
    if (length <= 0 || (size_t)length >= sizeof(path) ||
        !x_fs_path_set(&output, path))
      break;
    x_fs_path_normalize(&output);
    if (!x_fs_path_exists(&output))
    {
      available = true;
      break;
    }
  }

  bool saved = available && ldk_image_save_png(image, output.buf);
  ldk_image_destroy(image);
  if (!saved)
  {
    ldki_editor_log_error(editor, "Failed to save Game View screenshot.");
    return;
  }
  char message[sizeof(output.buf) + 32];
  snprintf(message, sizeof(message), "Screenshot saved to %s", output.buf);
  ldki_editor_log_info(editor, message);
}

void ldki_editor_game_only_update(LDKEditorContext *editor)
{
  bool active = editor->exclusive_mode &&
      editor->editor_state == LDK_EDITOR_STATE_PLAYING;
  LDKECS *ecs = ldk_module_get(LDK_MODULE_ECS);
  LDKCamera *camera = ecs &&
      ldk_entity_is_alive(&ecs->entity, editor->editor_camera)
      ? (LDKCamera *)ldk_ecs_component_get(
            editor->editor_camera, LDK_COMPONENT_TYPE_CAMERA)
      : NULL;

  if (active && !editor->game_only_active)
  {
    ldki_editor_collider_gizmo_release(editor);
    ldki_editor_camera_navigation_stop(editor);
    editor->game_only_previous_present_game = editor->renderer->present_game;
    editor->game_only_previous_camera_enabled = camera && camera->enabled;
    const LDKConfig *config = ldk_engine_config_get();
    editor->game_only_previous_width = (u32)config->resolution_width;
    editor->game_only_previous_height = (u32)config->resolution_height;
    editor->text_input_state.codepoint_count = 0;
  }
  else if (!active && editor->game_only_active)
  {
    editor->renderer->present_game = editor->game_only_previous_present_game;
    if (ldk_engine_config_get()->presentation_mode == LDK_PRESENTATION_MODE_PILLARBOX)
    {
      (void)ldk_engine_render_resolution_set(
          (i32)editor->game_only_previous_width,
          (i32)editor->game_only_previous_height);
    }
    if (camera)
    {
      camera->enabled = editor->game_only_previous_camera_enabled;
    }
    ldk_input_game_view_clear();
  }
  editor->game_only_active = active;
  if (active)
  {
    LDKSize size = ldk_os_window_client_area_size_get(editor->window);
    editor->renderer->present_game = true;
    if (camera)
    {
      camera->enabled = false;
    }
    if (size.w > 0 && size.h > 0 &&
        ldk_engine_config_get()->presentation_mode == LDK_PRESENTATION_MODE_PILLARBOX)
    {
      // Preserve the editor's legacy native-resolution exclusive mode.
      (void)ldk_engine_editor_render_resolution_override_set(size.w, size.h);
      ldk_input_game_view_set(0.0f, 0.0f, (float)size.w, (float)size.h,
          editor->renderer->game_width, editor->renderer->game_height);
    }
  }
}

static void s_editor_game_statistics_overlay(
    LDKEditorContext *editor, LDKUIRect image_rect)
{
  if (editor == NULL || editor->renderer == NULL ||
      !editor->show_statistics || image_rect.w <= 0.0f ||
      image_rect.h <= 0.0f)
  {
    return;
  }

  LDKUIContext *ui = &editor->ui;
  LDKRendererFrameStats stats =
      ldk_renderer_last_frame_stats_get(editor->renderer);

  const float margin = 12.0f;
  const float padding = 8.0f;
  const float row_height = 18.0f;
  const float desired_width = 276.0f;
  const float value_column_width = 80.0f;
  const float column_gap = 8.0f;
  const u32 row_count = 21;

  float panel_width = desired_width;
  float max_width = image_rect.w - margin * 2.0f;

  if (panel_width > max_width)
  {
    panel_width = max_width;
  }

  if (panel_width < 220.0f)
  {
    return;
  }

  float panel_height = padding * 2.0f + row_height * (float)row_count;
  float max_height = image_rect.h - margin * 2.0f;

  if (panel_height > max_height)
  {
    panel_height = max_height;
  }

  if (panel_height < padding * 2.0f + row_height * 4.0f)
  {
    return;
  }

  LDKUIRect panel_rect = {
      image_rect.x + margin,
      image_rect.y + margin,
      panel_width,
      panel_height};

  rgba32 previous_panel_bg =
      ui->theme.colors[LDK_UI_COLOR_PANEL_BG];
  rgba32 previous_text =
      ui->theme.colors[LDK_UI_COLOR_TEXT];

  ui->theme.colors[LDK_UI_COLOR_PANEL_BG] = 0x101010C0u;
  ui->theme.colors[LDK_UI_COLOR_TEXT] = 0xffffffffu;

  ldk_ui_widget_panel(ui, 0x53544154u, panel_rect);

  float label_width =
      panel_rect.w - padding * 2.0f - column_gap - value_column_width;

  float value_x =
      panel_rect.x + padding + label_width + column_gap;

  char value_text[32];
  u32 row = 0;

  {
    LDKUIRect title_rect = {
        panel_rect.x + padding,
        panel_rect.y + padding,
        panel_rect.w - padding * 2.0f,
        row_height};

    ldk_ui_widget_label(
        ui, 0x53540000u, "Statistics", title_rect);

    ++row;
  }

#define LDK_EDITOR_STAT_ROW(label, ...)                                      \
  do                                                                         \
  {                                                                          \
    float row_y =                                                            \
        panel_rect.y + padding + row_height * (float)row;                    \
                                                                             \
    if (row_y + row_height <=                                                \
        panel_rect.y + panel_rect.h - padding)                               \
    {                                                                        \
      LDKUIRect label_rect = {                                               \
          panel_rect.x + padding,                                            \
          row_y,                                                             \
          label_width,                                                       \
          row_height};                                                       \
                                                                             \
      LDKUIRect value_rect = {                                               \
          value_x,                                                           \
          row_y,                                                             \
          value_column_width,                                                \
          row_height};                                                       \
                                                                             \
      snprintf(value_text, sizeof(value_text), __VA_ARGS__);                 \
                                                                             \
      ldk_ui_widget_label(                                                   \
          ui, 0x53541000u + row * 2u, label, label_rect);                   \
      ldk_ui_widget_label(                                                   \
          ui, 0x53541001u + row * 2u, value_text, value_rect);              \
    }                                                                        \
                                                                             \
    ++row;                                                                   \
  } while (0)

  float fps = editor->statistics_frame_time_ms > 0.0f
      ? 1000.0f / editor->statistics_frame_time_ms
      : 0.0f;

  LDK_EDITOR_STAT_ROW(
      "FPS",
      "%.1f",
      fps);

  LDK_EDITOR_STAT_ROW(
      "Frame (ms)",
      "%.2f",
      editor->statistics_frame_time_ms);

  LDK_EDITOR_STAT_ROW(
      "Renderer CPU (ms)",
      "%.2f",
      stats.cpu_time_ms);

  LDK_EDITOR_STAT_ROW(
      "Buffer +/-",
      "%u / %u",
      stats.rhi.buffer_create_count,
      stats.rhi.buffer_destroy_count);

  LDK_EDITOR_STAT_ROW(
      "Texture +/-",
      "%u / %u",
      stats.rhi.texture_create_count,
      stats.rhi.texture_destroy_count);

  LDK_EDITOR_STAT_ROW(
      "FBO +/-",
      "%u / %u",
      stats.rhi.framebuffer_create_count,
      stats.rhi.framebuffer_destroy_count);

  LDK_EDITOR_STAT_ROW(
      "Buffer updates",
      "%u",
      stats.rhi.buffer_update_count);

  LDK_EDITOR_STAT_ROW(
      "Buffer upload",
      "%.1f KB",
      (double)stats.rhi.buffer_update_bytes / 1024.0);

  LDK_EDITOR_STAT_ROW(
      "  Uniform",
      "%u / %.1f KB",
      stats.rhi.uniform_buffer_update_count,
      (double)stats.rhi.uniform_buffer_update_bytes / 1024.0);

  LDK_EDITOR_STAT_ROW(
      "  Vertex",
      "%u / %.1f KB",
      stats.rhi.vertex_buffer_update_count,
      (double)stats.rhi.vertex_buffer_update_bytes / 1024.0);

  LDK_EDITOR_STAT_ROW(
      "  Index",
      "%u / %.1f KB",
      stats.rhi.index_buffer_update_count,
      (double)stats.rhi.index_buffer_update_bytes / 1024.0);

  LDK_EDITOR_STAT_ROW(
      "  Instance",
      "%u / %.1f KB",
      stats.rhi.instance_buffer_update_count,
      (double)stats.rhi.instance_buffer_update_bytes / 1024.0);

  LDK_EDITOR_STAT_ROW(
      "  Other",
      "%u / %.1f KB",
      stats.rhi.other_buffer_update_count,
      (double)stats.rhi.other_buffer_update_bytes / 1024.0);

  LDK_EDITOR_STAT_ROW(
      "Game draw calls",
      "%u",
      stats.game.draw_call_count);

  LDK_EDITOR_STAT_ROW(
      "Editor draw calls",
      "%u",
      stats.non_game.draw_call_count);

  LDK_EDITOR_STAT_ROW(
      "Opaque items",
      "%u",
      stats.game.opaque_mesh_render_count);

  LDK_EDITOR_STAT_ROW(
      "Overlay items",
      "%u",
      stats.game.overlay_mesh_render_count);

  LDK_EDITOR_STAT_ROW(
      "Batches",
      "%u",
      stats.game.batch_count);

  LDK_EDITOR_STAT_ROW(
      "Instanced batches",
      "%u",
      stats.game.instanced_batch_count);

  LDK_EDITOR_STAT_ROW(
      "Instanced objects",
      "%u",
      stats.game.instanced_instance_count);

  LDK_EDITOR_STAT_ROW(
      "Max batch",
      "%u",
      stats.game.max_batch_size);

  LDK_EDITOR_STAT_ROW(
      "  Opaque mesh",
      "%u",
      stats.game.opaque_mesh_draw_call_count);

  LDK_EDITOR_STAT_ROW(
      "  Shadow",
      "%u",
      stats.game.shadow_draw_call_count);

  LDK_EDITOR_STAT_ROW(
      "  Overlay mesh",
      "%u",
      stats.game.overlay_mesh_draw_call_count);

#undef LDK_EDITOR_STAT_ROW

  ui->theme.colors[LDK_UI_COLOR_TEXT] = previous_text;
  ui->theme.colors[LDK_UI_COLOR_PANEL_BG] = previous_panel_bg;
}

void ldki_editor_game_window(LDKEditor *opaque_editor, void *data)
{
  LDKEditorContext *editor = (LDKEditorContext *)opaque_editor;
  LDKUIRect image_rect = {0};
  (void)data;

  s_editor_game_view_toolbar_show(editor);

  LDKUITextureHandle game_texture = editor->debug_view.id == 0
      ? ldk_renderer_game_texture_get(editor->renderer)
      : ldki_editor_debug_view_texture_get(editor, editor->renderer->game_view);

  bool displayed = ldki_editor_view_texture_show(editor, game_texture,
      0x47414D42u, 0x47414D45u, &image_rect);
  ldki_editor_debug_view_status_show(editor, editor->renderer->game_view,
      game_texture, image_rect, 0x47414442u);
  if (!displayed)
    return;

  s_editor_game_statistics_overlay(editor, image_rect);

  ldk_input_game_view_set(image_rect.x * editor->ui_frame_scale,
      image_rect.y * editor->ui_frame_scale,
      image_rect.w * editor->ui_frame_scale,
      image_rect.h * editor->ui_frame_scale, editor->renderer->game_width,
      editor->renderer->game_height);
}

void ldki_editor_statistics_time_update(
    LDKEditorContext *editor, float delta_time)
{
  if (delta_time > 0.0f)
  {
    float frame_time_ms = delta_time * 1000.0f;
    float alpha = delta_time * 6.0f;
    if (alpha > 1.0f)
    {
      alpha = 1.0f;
    }

    if (editor->statistics_frame_time_ms <= 0.0f)
    {
      editor->statistics_frame_time_ms = frame_time_ms;
    }
    else
    {
      editor->statistics_frame_time_ms +=
          (frame_time_ms - editor->statistics_frame_time_ms) * alpha;
    }
  }
}

void ldki_editor_statistics_only(LDKEditorContext *editor, i32 window_width,
    i32 window_height, float delta_time)
{
  editor->ui_frame_scale =
      ldki_editor_ui_scale_get(editor);
  LDKUIRect viewport = {0.0f, 0.0f,
      (float)window_width / editor->ui_frame_scale,
      (float)window_height / editor->ui_frame_scale};
  LDKMouseState mouse_state = {0};
  LDKKeyboardState keyboard_state = {0};
  LDKUITextInputState text_state = {0};
  ldki_editor_statistics_time_update(editor, delta_time);
  ldk_ui_begin_frame(&editor->ui, delta_time, &mouse_state, &keyboard_state,
      &text_state, viewport);
  s_editor_game_statistics_overlay(editor, viewport);
  ldk_ui_end_frame(&editor->ui);
  ldk_renderer_submit_ui(editor->renderer,
      ldk_ui_get_render_data(&editor->ui));
}
