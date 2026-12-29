#include "ldk_editor_internal.h"
#include "ldk_editor_console.h"
#include "dock/ldk_editor_dock.h"
#include "ldk_editor_settings.h"
#include "ldk_editor_toolbar.h"
#include "ldk_os.h"
#include <module/ldk_audio.h>
#include <module/ldk_scene_manager.h>
#include <module/ldk_ui.h>
#include <stdx/stdx_ini.h>
#include <math.h>
#include <stdio.h>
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

static bool s_editor_layouts_save(void)
{
  XStrBuilder *out = x_strbuilder_create();
  if (out == NULL)
  {
    return false;
  }

  bool saved = ldki_editor_dock_layout_save(out);
  x_strbuilder_destroy(out);
  return saved;
}

bool ldki_editor_layout_save_as(LDKEditorContext *editor)
{
  XSlice name_slice;
  char layout_name[LDK_EDITOR_DOCK_LAYOUT_NAME_CAPACITY];

  if (editor == NULL)
  {
    return false;
  }

  name_slice = x_slice_trim(x_slice(editor->input_window_buffer));

  if (name_slice.length == 0)
  {
    ldki_editor_log_error(editor, "The layout name cannot be empty.");
    return false;
  }

  if (name_slice.length >= sizeof(layout_name))
  {
    ldki_editor_log_error(editor, "The layout name is too long.");
    return false;
  }

  memcpy(layout_name, name_slice.ptr, name_slice.length);
  layout_name[name_slice.length] = 0;

  u32 layout_count = ldki_editor_dock_layout_count();
  for (u32 i = 0; i < layout_count; ++i)
  {
    const char *existing_name = ldki_editor_dock_layout_name_get(i);

    if (existing_name != NULL && strcmp(existing_name, layout_name) == 0)
    {
      ldki_editor_log_error(editor, "A layout with that name already exists.");
      return false;
    }
  }

  if (!ldki_editor_dock_layout_create(layout_name))
  {
    ldki_editor_log_error(editor, "Failed to save the layout.");
    return false;
  }

  if (!s_editor_layouts_save())
  {
    ldki_editor_log_error(editor,
        "Layout created in memory, but failed to save the layout file.");
  }
  else
  {
    ldki_editor_log_info(editor, "Layout created.");
  }

  return true;
}

static void s_editor_layout_combo_box(LDKEditorContext *editor)
{
  LDKUIContext *ui = &editor->ui;
  const char *items[LDK_EDITOR_DOCK_LAYOUT_CAPACITY + 3];
  const char *current_name = ldki_editor_dock_layout_current_name_get();
  u32 stored_layout_count = ldki_editor_dock_layout_count();
  u32 layout_count = stored_layout_count;
  u32 selected_index = 0;

  for (u32 i = 0; i < layout_count; ++i)
  {
    items[i] = ldki_editor_dock_layout_name_get(i);

    if (current_name != NULL && items[i] != NULL &&
        strcmp(items[i], current_name) == 0)
    {
      selected_index = i;
    }
  }

  // Before the first layout file is saved, the live dock is the compiled
  // default layout but the named-layout collection is still empty.
  if (layout_count == 0)
  {
    current_name = "default";
    items[0] = current_name;
    layout_count = 1;
  }
  else if (current_name == NULL)
  {
    current_name = items[0] != NULL ? items[0] : "default";
  }

  u32 save_layout_index = layout_count;
  items[save_layout_index] = "Save...";

  u32 save_layout_as_index = layout_count + 1;
  items[save_layout_as_index] = "Save as...";

  u32 item_count = layout_count + 2;
  u32 delete_layout_index = UINT32_MAX;

  if (strcmp(current_name, "default") != 0)
  {
    delete_layout_index = item_count;
    items[item_count++] = "Delete current layout...";
  }

  ldk_ui_set_next_width(ui, ldk_ui_px(150.0f));
  u32 result = ldk_ui_combo_box(ui, items, item_count, selected_index);

  if (result == selected_index)
  {
    return;
  }

  if (result < layout_count)
  {
    if (stored_layout_count > 0 && ldki_editor_dock_set_current(items[result]))
    {
      if (!s_editor_layouts_save())
      {
        ldki_editor_log_error(editor,
            "Layout changed in memory, but failed to save the layout file.");
      }
    }
    else if (stored_layout_count > 0)
    {
      ldki_editor_log_error(editor, "Failed to change layout.");
    }
  }
  else if (result == save_layout_index)
  {
    if (!s_editor_layouts_save())
    {
      ldki_editor_log_error(editor, "Failed to save the layout.");
    }
    else
    {
      ldki_editor_log_info(editor, "Layout saved.");
    }
  }
  else if (result == save_layout_as_index)
  {
    memset(editor->input_window_buffer, 0, sizeof(editor->input_window_buffer));
    editor->input_window_rect = (LDKUIRect){0};
    editor->show_input_window = true;
  }
  else if (result == delete_layout_index)
  {
    char message[X_SMALLSTR_MAX_LENGTH];
    snprintf(message, sizeof(message),
        "Delete the \"%s\" layout? This cannot be undone.", current_name);

    if (ldk_os_dialog_show_yes_no(editor->window, "Delete layout?", message))
    {
      if (!ldki_editor_dock_layout_delete(current_name))
      {
        ldki_editor_log_error(editor, "Failed to delete layout.");
      }
      else if (!s_editor_layouts_save())
      {
        ldki_editor_log_error(editor,
            "Layout deleted in memory, but failed to save the layout file.");
      }
      else
      {
        ldki_editor_log_info(editor, "Layout deleted.");
      }
    }
  }
}

static bool s_editor_project_play_current_scene_write(
    LDKEditorContext *editor, bool value)
{
  if (editor == NULL || !editor->project.loaded)
  {
    return false;
  }

  return ldki_editor_ini_bool_write(
      &editor->project.project_file_path, "play_current_scene", value);
}

static bool s_editor_project_build_on_play_write(
    LDKEditorContext *editor, bool value)
{
  if (editor == NULL || !editor->project.loaded)
  {
    return false;
  }

  return ldki_editor_ini_bool_write(
      &editor->project.project_file_path, "build_on_play", value);
}

/* On Play options retain their existing persistence and enable rules. */
static bool s_editor_on_play_option(LDKUIContext *ui, const char *label,
    bool value, bool disabled)
{
  ldk_ui_push_id_cstr(ui, label);
  ldk_ui_begin_disabled(ui, disabled);
  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  ldk_ui_begin_horizontal(ui);
  ldk_ui_set_next_weight(ui, 0.0f);
  bool next = ldk_ui_toggle(ui, value);
  ldk_ui_set_next_weight(ui, 1.0f);
  ldk_ui_label(ui, label);
  ldk_ui_end_horizontal(ui);
  ldk_ui_end_disabled(ui);
  ldk_ui_pop_id(ui);
  return next;
}

static void s_editor_on_play_popup(LDKEditorContext *editor,
    LDKUIId popup_id)
{
  LDKUIContext *ui = &editor->ui;
  const float popup_width = 176.0f;
  bool next;

  if (!ldk_ui_begin_popup(ui, popup_id))
  {
    return;
  }

  ldk_ui_set_next_width(ui, ldk_ui_px(popup_width));
  next = s_editor_on_play_option(ui, "Expand", editor->exclusive_mode,
      editor->editor_state != LDK_EDITOR_STATE_STOPED);
  if (next != editor->exclusive_mode)
  {
    if (!ldki_editor_ini_bool_write(
            &editor->editor_config_path, "expand_on_play", next))
    {
      ldki_editor_log_warning(
          editor, "Could not save the Expand on Play preference.");
    }
    else
    {
      editor->exclusive_mode = next;
    }
  }

  ldk_ui_set_next_width(ui, ldk_ui_px(popup_width));
  next = s_editor_on_play_option(ui, "Build", editor->project.build_on_play,
      !editor->project.loaded);
  if (next != editor->project.build_on_play)
  {
    if (!s_editor_project_build_on_play_write(editor, next))
    {
      ldki_editor_log_warning(
          editor, "Could not save the Build on Play preference.");
    }
    else
    {
      editor->project.build_on_play = next;
    }
  }

  ldk_ui_end_popup(ui);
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

static void s_editor_debug_menu_show(LDKEditorContext *editor, float width,
    const LDKRendererDebugTarget *targets, u32 count)
{
  const LDKUIId popup_id = 0x4442474du;
  LDKUIContext *ui = &editor->ui;
  struct LDKEditorDebugViewState *state = &editor->debug_view;
  if (!targets || !count)
  {
    state->id = 0;
    return;
  }

  u32 selected = 0;
  for (u32 i = 0; i < count; ++i)
    if (targets[i].id == state->id)
      selected = i;

  if (state->id != targets[selected].id)
  {
    state->id = targets[selected].id;
    state->range_min = 0.0f;
    state->range_max = targets[selected].default_max;
  }

  const bool locked = editor->gizmo.dragging ||
      editor->terrain_editor.stroke_active;
  ldk_ui_set_next_width(ui, ldk_ui_px(width));
  ldk_ui_set_next_weight(ui, 0.0f);
  ldk_ui_set_next_disabled(ui, locked);
  ldk_ui_combo_box_popup(ui, targets[selected].name, popup_id);

  if (!ldk_ui_begin_popup(ui, popup_id))
    return;

  /* The popup contains the renderer's catalog, not an editor-defined list. */
  const float popup_width = 220.0f;
  for (u32 i = 0; i < count; ++i)
  {
    ldk_ui_set_next_width(ui, ldk_ui_px(popup_width));
    ldk_ui_set_next_disabled(ui, locked);
    if (ldk_ui_button_flat(ui, targets[i].name) && !locked)
    {
      if (state->id != targets[i].id)
      {
        state->id = targets[i].id;
        state->range_min = 0.0f;
        state->range_max = targets[i].default_max;
      }
      selected = i;
      ldk_ui_close_current_popup(ui);
    }
  }

  const LDKRendererDebugTarget *target = &targets[selected];
  if (target->range_limit > 0.0f)
  {
    ldk_ui_horizontal_line(ui);
    if (state->range_max <= state->range_min)
      state->range_max = target->default_max;
    const float step = target->range_limit <= 1.0f ? 0.001f : 0.01f;
    ldk_ui_begin_disabled(ui, locked);
    ldk_ui_label(ui, "Min");
    ldk_ui_set_next_width(ui, ldk_ui_px(popup_width));
    state->range_min = ldk_ui_slider_input(ui, state->range_min, 0.0f,
        fmaxf(0.0f, state->range_max - step));
    ldk_ui_label(ui, "Max");
    ldk_ui_set_next_width(ui, ldk_ui_px(popup_width));
    state->range_max = ldk_ui_slider_input(ui, state->range_max,
        fminf(target->range_limit, state->range_min + step), target->range_limit);
    ldk_ui_end_disabled(ui);
  }
  ldk_ui_end_popup(ui);
}

static void s_editor_tool_bar(LDKEditorContext *editor)
{
  LDKUIContext *ui = &editor->ui;
  const LDKUIId audio_popup_id = 0x41554456u;
  const LDKUIId on_play_popup_id = 0x4F4E504Cu;
  LDKUIRect toolbar_rect = {ui->viewport.x,
      ui->viewport.y + LDK_EDITOR_MENU_BAR_HEIGHT(ui), ui->viewport.w,
      LDK_EDITOR_TOOL_BAR_HEIGHT(ui)};
  ldk_ui_begin_window_fixed(ui, "EDITOR COMMANDS", toolbar_rect, 0);

  /* The menu bar leaves an extra spacing below its separator. Shift the
   * controls up to balance the visible gaps without changing the toolbar
   * bounds, control height, or horizontal alignment. */
  bool compact_vertical_padding =
      ui->theme.panel_padding >= LDK_UI_DEFAULT_SPACING;
  if (compact_vertical_padding)
  {
    ldk_ui_set_padding(
        ui, ui->theme.panel_padding - LDK_UI_DEFAULT_SPACING);
  }
  ldk_ui_set_next_height(ui, ldk_ui_px(ldki_editor_bar_control_height(ui)));
  ldk_ui_begin_horizontal(ui);
  if (compact_vertical_padding)
  {
    /* Compensate horizontally for the smaller window padding. */
    ldk_ui_set_next_width(ui, ldk_ui_px(0.0f));
    ldk_ui_set_next_weight(ui, 0.0f);
    ldk_ui_spacer(ui);
  }

  {
    LDKUIIcon icon = {0};
    icon.color_role = LDK_UI_ICON_COLOR_DEFAULT;
    icon.size = ldk_sizef(
        LDK_UI_DEFAULT_CONTROL_HEIGHT, LDK_UI_DEFAULT_CONTROL_HEIGHT);
    icon.texture =
        ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);

    icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_UNDO];
    ldk_ui_set_next_weight(ui, 0.0f);
    ldk_ui_set_next_disabled(ui,
        editor->editor_state != LDK_EDITOR_STATE_STOPED ||
        !ldk_editor_undo_can_undo(&editor->undo));
    if (ldk_ui_icon_button(ui, icon, NULL))
    {
      (void)ldk_editor_undo_undo(&editor->undo);
    }

    icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_REDO];
    ldk_ui_set_next_weight(ui, 0.0f);
    ldk_ui_set_next_disabled(ui,
        editor->editor_state != LDK_EDITOR_STATE_STOPED ||
        !ldk_editor_undo_can_redo(&editor->undo));
    if (ldk_ui_icon_button(ui, icon, NULL))
    {
      (void)ldk_editor_undo_redo(&editor->undo);
    }
  }

  {
    LDKAudio *audio = (LDKAudio *)ldk_module_get(LDK_MODULE_AUDIO);
    LDKUIIcon icon = {0};
    LDKUIRect button_rect;
    bool clicked;

    icon.color_role = LDK_UI_ICON_COLOR_DEFAULT;
    icon.size = ldk_sizef(
        LDK_UI_DEFAULT_CONTROL_HEIGHT, LDK_UI_DEFAULT_CONTROL_HEIGHT);
    icon.texture =
        ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
    icon.uv = ldk_editor_icon_rects[
        ldk_audio_master_volume_get(audio) <= 0.0f
            ? LDK_EDITOR_ICON_AUDIO_MUTE
            : LDK_EDITOR_ICON_AUDIO];

    ldk_ui_set_next_weight(ui, 0.0f);
    ldk_ui_set_next_disabled(ui, !audio || !audio->is_initialized);
    clicked = ldk_ui_icon_button(ui, icon, NULL);
    button_rect = ldk_ui_last_rect(ui);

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

  /* Keep the playback icons in the same centered position. */
  LDKUIIcon icon = {0};
  icon.color_role = LDK_UI_ICON_COLOR_DEFAULT;
  icon.size =
    ldk_sizef(LDK_UI_DEFAULT_CONTROL_HEIGHT, LDK_UI_DEFAULT_CONTROL_HEIGHT);
  icon.texture =
    ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);

  ldk_ui_set_next_weight(ui, 0.0f);

  ldk_ui_push_id_cstr(ui, "show-statistics");
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_STATS];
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

  ldk_ui_set_next_width(ui, ldk_ui_px(132.0f));
  ldk_ui_combo_box_popup(ui, "On Play", on_play_popup_id);

  // play scene or game
  {
    ldk_ui_set_next_disabled(
        ui, !editor->project.loaded ||
                editor->editor_state != LDK_EDITOR_STATE_STOPED);
    static const char *const play_sources[] = {
        "Play Project", "Play Scene"};
    ldk_ui_set_next_width(ui, ldk_ui_px(168.0f));
    bool play_current_scene =
        ldk_ui_combo_box(ui, play_sources, 2,
            editor->project.play_current_scene ? 1 : 0) == 1;
    if (play_current_scene != editor->project.play_current_scene)
    {
      if (!s_editor_project_play_current_scene_write(editor, play_current_scene))
      {
        ldki_editor_log_warning(
            editor, "Could not save the project play mode.");
      }
      else
      {
        editor->project.play_current_scene = play_current_scene;
      }
    }
  }

  u32 debug_count = 0;
  const LDKRendererDebugTarget *debug_targets =
      ldk_renderer_debug_targets_get(&debug_count);
  float debug_width = 160.0f;
  for (u32 i = 0; debug_targets && i < debug_count; ++i)
    debug_width = fmaxf(debug_width,
        ldk_ttf_measure_text_cstr(ui->font, debug_targets[i].name).w + 40.0f);
  s_editor_debug_menu_show(editor, debug_width, debug_targets, debug_count);

  // Center the playback buttons against the full toolbar width, not the
  // remaining space between the controls on either side.
  {
    const u32 playback_button_count =
        editor->editor_state == LDK_EDITOR_STATE_PAUSED ? 4u : 3u;
    const float playback_button_width =
        icon.size.w + 4.0f * LDK_UI_DEFAULT_SPACING;
    const float playback_group_width =
        playback_button_count * playback_button_width +
        (playback_button_count - 1u) * LDK_UI_DEFAULT_SPACING;
    const float playback_start_x =
        toolbar_rect.x + (toolbar_rect.w - playback_group_width) * 0.5f;
    LDKUIRect previous_rect = ldk_ui_last_rect(ui);
    float spacer_width = playback_start_x -
                         (previous_rect.x + previous_rect.w) -
                         2.0f * LDK_UI_DEFAULT_SPACING;

    if (spacer_width < 0.0f)
    {
      spacer_width = 0.0f;
    }

    ldk_ui_set_next_width(ui, ldk_ui_px(spacer_width));
    ldk_ui_spacer(ui);
  }

  {
    // Play/Stop button
    if (editor->editor_state != LDK_EDITOR_STATE_PLAYING)
    {
      LDKSceneManager *manager = ldk_module_get(LDK_MODULE_SCENE_MANAGER);
      bool can_play = editor->project.loaded && !editor->project_build.active &&
                      editor->pending_project_action.type ==
                          LDK_EDITOR_PROJECT_ACTION_NONE &&
                      (editor->editor_state == LDK_EDITOR_STATE_PAUSED ||
                          (editor->project.play_current_scene
                                  ? editor->current_scene_path.length != 0
                                  : ldk_scene_manager_count(manager) != 0));
      ldk_ui_set_next_disabled(ui, !can_play);
      icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_BUTTON_PLAY];

      ldk_ui_set_next_weight(ui, 0.0f);
      if (ldk_ui_icon_button(ui, icon, NULL))
      {
        ldk_editor_state_set_play(editor);
      }
    }
    else
    {
      icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_BUTTON_STOP];
      ldk_ui_set_next_weight(ui, 0.0f);
      if (ldk_ui_icon_button(ui, icon, NULL))
      {
        ldk_editor_state_set_stop(editor);
      }
    }

    if (editor->editor_state == LDK_EDITOR_STATE_PAUSED)
    {
      icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_BUTTON_STOP];
      ldk_ui_set_next_weight(ui, 0.0f);
      if (ldk_ui_icon_button(ui, icon, NULL))
      {
        ldk_editor_state_set_stop(editor);
      }
    }

    {
      bool can_pause = (editor->editor_state == LDK_EDITOR_STATE_PLAYING);
      ldk_ui_set_next_disabled(ui, !can_pause);
      icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_BUTTON_PAUSE];
      ldk_ui_set_next_weight(ui, 0.0f);
      if (ldk_ui_icon_button(ui, icon, NULL))
      {
        ldk_editor_state_set_pause(editor);
      }
    }

    {
      ldk_ui_set_next_disabled(
          ui, (editor->editor_state != LDK_EDITOR_STATE_PAUSED));
      icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_BUTTON_SKIP];
      ldk_ui_set_next_weight(ui, 0.0f);
      if (ldk_ui_icon_button(ui, icon, NULL))
      {
        ldk_editor_state_play_one_frame(editor);
      }
    }
  }

  ldk_ui_spacer(ui);

  /* Preview only; persist changes in editor.ini, not Project Settings. */
  {
    ldk_ui_push_id_cstr(ui, "game-preview-aspect");
    ldk_ui_set_next_width(ui, ldk_ui_px(140.0f));
    u32 aspect = ldk_ui_combo_box(ui, s_game_preview_aspects,
        s_game_preview_aspect_count(), editor->game_preview_aspect);
    ldk_ui_pop_id(ui);
    ldk_ui_push_id_cstr(ui, "game-preview-resolution");
    ldk_ui_set_next_width(ui, ldk_ui_px(
        ldk_ttf_measure_text_cstr(ui->font, "Use Game View Resolution").w + 28.0f));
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
      }
      else
      {
        ldki_editor_log_warning(editor,
            "Could not save Game View preview preferences.");
      }
    }
    s_editor_game_preview_apply(editor);
  }

  s_editor_layout_combo_box(editor);

  if (compact_vertical_padding)
  {
    ldk_ui_set_next_width(ui, ldk_ui_px(0.0f));
    ldk_ui_set_next_weight(ui, 0.0f);
    ldk_ui_spacer(ui);
  }
  ldk_ui_end_horizontal(ui);
  ldk_ui_end_window(ui);
  s_editor_audio_volume_popup(editor, audio_popup_id);
  s_editor_on_play_popup(editor, on_play_popup_id);
}

void ldki_editor_toolbar_show(LDKEditorContext *editor)
{
  s_editor_tool_bar(editor);
}
