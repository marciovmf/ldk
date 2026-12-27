#include "ldk_editor_internal.h"
#include "ldk_editor_build.h"
#include "dock/ldk_editor_dock.h"
#include "ldk_editor_menubar.h"
#include "project/ldk_editor_project.h"
#include "project/ldk_editor_project_create.h"
#include "scene/ldk_editor_scene_catalog.h"
#include "scene/ldk_editor_scene_ops.h"
#include "ldk_editor_theme.h"
#include "ldk_os.h"
#include "ldk_editor_console.h"
#include "ldk_editor_build_info.h"
#include <module/ldk_ui.h>
#include <stdio.h>
#include <time.h>
#include <math.h>
#include <string.h>

#define LDK_EDITOR_VERSION_STRING_(value) #value
#define LDK_EDITOR_VERSION_STRING(value) LDK_EDITOR_VERSION_STRING_(value)
#define LDK_EDITOR_VERSION_TEXT \
  LDK_EDITOR_VERSION_STRING(LDK_VERSION_MAJOR) "." \
  LDK_EDITOR_VERSION_STRING(LDK_VERSION_MINOR) "." \
  LDK_EDITOR_VERSION_STRING(LDK_VERSION_PATCH)

static const char *s_editor_about_quote_get(void)
{
  static const char *const quotes[] = {
    "We have Unreal5 at home. The Unreal5 at home...",
    "Almost a decade in development. Still a work in progress.",
    "Ten years of development. No release date.",
    "A decade of solving problems I created myself.",
    "Built from scratch. Rebuilt from scratch. Repeat.",
    "It was supposed to be a small engine.",
    "Thousands of hours later, here we are.",
    "Built by one person, for an audience of one.",
    "Powered by coffee and the absence of other hobbies.",
    "A full-time obsession disguised as a side project.",
    "Some people have hobbies. I have a this engine.",
    "An ongoing experiment in unreasonable persistence.",
    "Completion is a theoretical concept.",
    "A monument to the inability to leave things alone.",
    "The closer it gets to completion, the further completion moves.",
    "Not a commercial product. A personal condition.",
    "A decade of solving problems I created myself.",
    "An engine for games I never have time to make.",
    "AAA ambitions. Single-A budget. Single developer.",
    "The world's leading game engine among its only user.",
    "Competing with Unreal Engine in a market of one.",
    "Written in C because life wasn't complicated enough.",
    "Every feature is a legacy feature if you develop long enough.",
    "Built from scratch. Including the scratch.",
    "A side project built on top of three unfinished side projects.",
    "Four side projects in a trench coat.",
    "My side projects have side projects.",
    "What am I doing with my life ...",
    "At this point, it's too late to stop.",
    "I used to have other interests.",
    "Imagine what I could have accomplished instead.",
    "Too much progress to quit. Too much work to finish.",
    "One day I will make a game. Probably.",
    "There must have been an easier way."
  };
  const u32 count = (u32)X_ARRAY_COUNT(quotes);
  static u32 state = 0;
  static u32 previous = (u32)X_ARRAY_COUNT(quotes);

  // Keep the About dialog independent of the game's random state.
  if (state == 0)
  {
    state = (u32)time(NULL);
    if (state == 0)
    {
      state = 1u;
    }
  }

  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;

  u32 index;
  if (previous < count)
  {
    index = state % (count - 1u);
    if (index >= previous)
    {
      ++index;
    }
  }
  else
  {
    index = state % count;
  }

  previous = index;
  return quotes[index];
}

static void s_editor_about_show(LDKEditorContext *editor)
{
  const char prefix[] =
      "Branch: " LDK_EDITOR_GIT_BRANCH "\n"
      "Commit: " LDK_EDITOR_GIT_COMMIT "\n"
      "Working tree: " LDK_EDITOR_GIT_WORKING_TREE "\n\n"
      "Copyright (c) Marcio (marciovmf).\n\n";
  char message[sizeof(prefix) + 256];
  snprintf(message, sizeof(message),
      "LDK Engine " LDK_EDITOR_VERSION_TEXT "\n"
      "ABI: %u\nBuild configuration: %s\n\n%s%s",
      (unsigned int)ldk_editor_abi_get(), ldk_editor_build_config_get(),
      prefix, s_editor_about_quote_get());

  (void)ldk_os_dialog_show_ok(editor->window, "About LDK", message);
}

static float s_editor_menu_button_width(LDKUIContext *ui, const char *text)
{
  return ldk_ttf_measure_text_cstr(ui->font, text).w + 16.0f;
}

static void s_editor_menu_slot_width(LDKUIContext *ui, float width)
{
  ldk_ui_set_next_width(ui, ldk_ui_px(width));
  ldk_ui_set_next_weight(ui, 0.0f);
}

static LDKUIRect s_editor_menu_slot(LDKUIContext *ui, float width)
{
  s_editor_menu_slot_width(ui, width);
  ldk_ui_spacer(ui);
  return ldk_ui_last_rect(ui);
}

// Use existing non-interactive UI rendering for caption glyphs instead of
// depending on font glyphs or modifying the generated icon atlas.
static void s_editor_caption_line(
    LDKUIContext *ui, rgba32 color, float x, float y, float w, float h)
{
  LDKUIRect rect = {x, y, w, h};
  ldk_ui_widget_gradient(ui, 0, color, color, color, color, rect);
}

static bool s_editor_caption_button(LDKUIContext *ui, LDKUIId id,
    LDKUIRect rect, bool disabled, bool minimize, bool maximized)
{
  ldk_ui_set_next_disabled(ui, disabled);
  bool clicked = ldk_ui_widget_button_flat(ui, id, "", rect);
  rgba32 color = ui->theme.colors[LDK_UI_COLOR_ICON_TINT];
  if (disabled)
    color = ui->theme.colors[LDK_UI_COLOR_ICON_DISABLED];
  else if (ui->active_id == id)
    color = ui->theme.colors[LDK_UI_COLOR_ICON_ACTIVE];
  else if (ui->hot_id == id)
    color = ui->theme.colors[LDK_UI_COLOR_ICON_HOVERED];

  const float size = fminf(12.0f, fminf(rect.w, rect.h) - 4.0f);
  if (size < 6.0f)
    return clicked;

  const float x = rect.x + (rect.w - size) * 0.5f;
  const float y = rect.y + (rect.h - size) * 0.5f;
  const float line = 1.5f;

  if (minimize)
  {
    s_editor_caption_line(ui, color, x, y + size - line, size, line);
  }
  else
  {
    float box_size = size;
    float box_y = y;
    if (maximized)
    {
      // Draw the visible edges of the rear window, then the front window.
      const float offset = 3.0f;
      box_size -= offset;
      box_y += offset;
      s_editor_caption_line(
          ui, color, x + offset, y, box_size, line);
      s_editor_caption_line(
          ui, color, x + size - line, y, line, box_size);
      s_editor_caption_line(ui, color, x + box_size, y + box_size - line,
          offset, line);
    }
    s_editor_caption_line(ui, color, x, box_y, box_size, line);
    s_editor_caption_line(
        ui, color, x, box_y + box_size - line, box_size, line);
    s_editor_caption_line(ui, color, x, box_y, line, box_size);
    s_editor_caption_line(
        ui, color, x + box_size - line, box_y, line, box_size);
  }

  return clicked;
}

static void s_editor_caption_title_show(
    LDKEditorContext *editor, LDKUIRect rect)
{
  LDKUIContext *ui = &editor->ui;
  XSmallstr title = {0};
  if (rect.w <= 0.0f || rect.h <= 0.0f)
    return;

  if (ldk_os_window_title_get(editor->window, &title) != 0 ||
      title.buf[0] == '\0')
    return;

  // Keep the title to a single line and truncate only at UTF-8 boundaries.
  float width = ldk_ttf_measure_text_cstr(ui->font, title.buf).w;
  if (width > rect.w)
  {
    const char ellipsis[] = "...";
    const float ellipsis_width =
        ldk_ttf_measure_text_cstr(ui->font, ellipsis).w;
    if (ellipsis_width > rect.w)
      return;

    const char *cursor = title.buf;
    const char *last_fit = cursor;
    while (*cursor)
    {
      const char *next = cursor;
      u32 codepoint;
      if (!ldk_ttf_utf8_consume_codepoint(&next, &codepoint) ||
          next <= cursor ||
          (size_t)(next - title.buf) + sizeof(ellipsis) > sizeof(title.buf) ||
          ldk_ttf_measure_text_cstrn(
              ui->font, title.buf, (u32)(next - title.buf)).w +
                  ellipsis_width > rect.w)
        break;

      last_fit = next;
      cursor = next;
    }
    memcpy(title.buf + (last_fit - title.buf), ellipsis, sizeof(ellipsis));
    width = ldk_ttf_measure_text_cstr(ui->font, title.buf).w;
  }

  // Center inside the space that remains between menus and caption buttons.
  rect.x += fmaxf(0.0f, (rect.w - width) * 0.5f);
  rect.w = fminf(rect.w, width + 1.0f);
  ldk_ui_widget_label(ui, 0x5449544cu, title.buf, rect);
}

static void s_editor_caption_drag_area_set(
    LDKEditorContext *editor, LDKUIRect rect)
{
  LDKUIContext *ui = &editor->ui;
  LDKRect drag = {0};

  // Popups must still receive clicks on the title area to dismiss them.
  if (rect.w > 0.0f && rect.h > 0.0f &&
      !ldk_os_window_fullscreen_get(editor->window) &&
      (!ui->open_popups || x_array_ldk_ui_id_is_empty(ui->open_popups)))
  {
    const float scale = editor->ui_frame_scale;
    const i32 x = (i32)ceilf(rect.x * scale);
    const i32 y = (i32)ceilf(rect.y * scale);
    const i32 right = (i32)floorf((rect.x + rect.w) * scale);
    const i32 bottom = (i32)floorf((rect.y + rect.h) * scale);
    drag = ldk_rect(x, y, right > x ? right - x : 0,
        bottom > y ? bottom - y : 0);
  }
  ldk_os_window_draggable_area_set(editor->window, drag);
}

static void s_editor_menu_bar(LDKEditorContext *editor)
{
  LDKUIContext *ui = &editor->ui;

  ldki_editor_scene_state_sync(editor);

  LDKUIRect s_toolbar_rect = {ui->viewport.x, ui->viewport.y, ui->viewport.w,
      LDK_EDITOR_MENU_BAR_HEIGHT(ui)};
  static LDKUIRect s_file_popup_rect = {0, 0, 1024, 1024};
  static LDKUIRect s_edit_popup_rect = {0, 0, 1024, 1024};
  static LDKUIRect s_theme_popup_rect = {0, 0, 1024, 1024};

  const LDKUIId MENU_ID_FILE = 10;
  const LDKUIId MENU_ID_PROJECT = 11;
  const LDKUIId MENU_ID_THEME = 12;
  const LDKUIId MENU_ID_SCENE = 13;
  const LDKUIId MENU_ID_WINDOW = 14;

  ldk_ui_begin_window_fixed(ui, "TOOLBAR", s_toolbar_rect, 0);

  ldk_ui_set_next_height(ui, ldk_ui_px(ldki_editor_bar_control_height(ui)));
  ldk_ui_begin_horizontal(ui);

  // The UI's flexible layout uses previous-frame measurements. Reserve all
  // widths explicitly so that caption buttons remain aligned during resizing.
  const float row_width = ui->current_layout->content_rect.w;
  const float spacing = LDK_UI_DEFAULT_SPACING;
  const float caption_width = fminf(ldki_editor_bar_control_height(ui) + 12.0f,
      fmaxf(0.0f, (row_width - 9.0f * spacing) / 5.0f));
  char about_label[128];
  snprintf(about_label, sizeof(about_label),
      "LDK v" LDK_EDITOR_VERSION_TEXT "-ABI-%u-%s",
      (unsigned int)ldk_editor_abi_get(), ldk_editor_build_config_get());
  const float about_width = s_editor_menu_button_width(ui, about_label);
  float menu_widths[] = {
      s_editor_menu_button_width(ui, "FILE"),
      s_editor_menu_button_width(ui, "PROJECT"),
      s_editor_menu_button_width(ui, "SCENE"),
      s_editor_menu_button_width(ui, "WINDOW"),
      s_editor_menu_button_width(ui, "THEME")};
  float menu_total = 0.0f;
  for (u32 i = 0; i < X_ARRAY_COUNT(menu_widths); ++i)
    menu_total += menu_widths[i];

  const float available =
      fmaxf(0.0f, row_width - 9.0f * spacing - 3.0f * caption_width);
  const bool show_about = available >= menu_total + about_width + 48.0f;
  const float menu_space =
      fmaxf(0.0f, available - (show_about ? about_width : 0.0f));
  // Retain a draggable area even when the menus must fit a narrow window.
  const float min_title_width = fminf(48.0f, menu_space * 0.25f);
  const float menu_scale = menu_total > 0.0f
      ? fminf(1.0f, (menu_space - min_title_width) / menu_total)
      : 1.0f;
  const float title_width =
      fmaxf(0.0f, menu_space - menu_total * menu_scale);

  s_editor_menu_slot_width(ui, menu_widths[0] * menu_scale);
  if (ldk_ui_button_flat(ui, "FILE"))
  {
    ldk_ui_open_popup(ui, MENU_ID_FILE);
  }
  LDKUIRect file_button_rect = ldk_ui_last_rect(ui);

  s_editor_menu_slot_width(ui, menu_widths[1] * menu_scale);
  if (ldk_ui_button_flat(ui, "PROJECT"))
  {
    ldk_ui_open_popup(ui, MENU_ID_PROJECT);
  }
  LDKUIRect edit_button_rect = ldk_ui_last_rect(ui);

  s_editor_menu_slot_width(ui, menu_widths[2] * menu_scale);
  if (ldk_ui_button_flat(ui, "SCENE"))
  {
    ldk_ui_open_popup(ui, MENU_ID_SCENE);
  }
  LDKUIRect scene_button_rect = ldk_ui_last_rect(ui);

  s_editor_menu_slot_width(ui, menu_widths[3] * menu_scale);
  if (ldk_ui_button_flat(ui, "WINDOW"))
  {
    ldk_ui_open_popup(ui, MENU_ID_WINDOW);
  }
  LDKUIRect window_button_rect = ldk_ui_last_rect(ui);

  s_editor_menu_slot_width(ui, menu_widths[4] * menu_scale);
  if (ldk_ui_button_flat(ui, "THEME"))
  {
    ldki_editor_theme_refresh(editor);
    ldk_ui_open_popup(ui, MENU_ID_THEME);
  }
  LDKUIRect theme_button_rect = ldk_ui_last_rect(ui);

  LDKUIRect title_rect = s_editor_menu_slot(ui, title_width);
  s_editor_caption_title_show(editor, title_rect);

  bool about_requested = false;
  if (show_about)
  {
    s_editor_menu_slot_width(ui, about_width);
    about_requested = ldk_ui_button_flat(ui, about_label);
  }
  else
  {
    (void)s_editor_menu_slot(ui, 0.0f);
  }

  const bool fullscreen = ldk_os_window_fullscreen_get(editor->window);
  const bool maximized = ldk_os_window_is_maximized(editor->window);
  LDKUIRect minimize_rect = s_editor_menu_slot(ui, caption_width);
  bool minimize_requested = s_editor_caption_button(ui, 0x43415001u,
      minimize_rect, fullscreen, true, false);
  LDKUIRect maximize_rect = s_editor_menu_slot(ui, caption_width);
  bool maximize_requested = s_editor_caption_button(ui, 0x43415002u,
      maximize_rect, fullscreen, false, maximized);

  LDKUIRect close_rect = s_editor_menu_slot(ui, caption_width);
  LDKUIIcon close_icon = {0};
  close_icon.color_role = LDK_UI_ICON_COLOR_DEFAULT;
  close_icon.size = ldk_sizef(16.0f, 16.0f);
  close_icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  close_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_CLOSE];
  bool close_requested = ldk_ui_widget_icon_button_flat(
      ui, 0x43415003u, close_icon, NULL, close_rect);

  ldk_ui_end_horizontal(ui);
  ldk_ui_horizontal_line(ui);

  LDKUIRect popup_pos = {
      file_button_rect.x, file_button_rect.y + file_button_rect.h, 120, 10};

  bool can_edit_scene = editor->project.loaded &&
    editor->editor_state == LDK_EDITOR_STATE_STOPED;
  

  if (ldk_ui_begin_popup(ui, MENU_ID_FILE))
  {
    LDKUIMark mark = ldk_ui_mark(ui);

    if (ldk_ui_button_flat(ui, "New Project"))
    {
      ldki_editor_project_create_window_open(editor);
      ldk_ui_close_current_popup(ui);
    }

    ldk_ui_set_next_disabled(ui, !can_edit_scene);
    if (ldk_ui_button_flat(ui, "New Scene"))
    {
      ldki_editor_scene_new(editor);
      ldk_ui_close_current_popup(ui);
    }

    ldk_ui_set_next_disabled(
        ui, !can_edit_scene || editor->current_scene_path.length == 0);
    if (ldk_ui_button_flat(ui, "Save Scene"))
    {
      ldki_editor_scene_save(editor);
      ldk_ui_close_current_popup(ui);
    }

    if (ldk_ui_button_flat(ui, "Open"))
    {
      ldki_editor_show_open_project_dialog(editor, NULL);
      ldk_ui_close_current_popup(ui);
    }

    ldk_ui_set_next_disabled(ui, !editor->project.loaded);
    if (ldk_ui_button_flat(ui, "Preferences"))
    {
      ldki_editor_window_show(LDK_EDITOR_WINDOW_SETTINGS);
      ldk_ui_close_current_popup(ui);
    }

    ldk_ui_horizontal_line(ui);

    if (!show_about && ldk_ui_button_flat(ui, "About LDK"))
    {
      ldk_ui_close_current_popup(ui);
      about_requested = true;
    }

    if (ldk_ui_button_flat(ui, "Exit"))
    {
      ldk_editor_quit(editor);
    }
    LDKUIRect content_rect = ldk_ui_measure_from(ui, mark);
    ldk_ui_end_popup(ui);
  }

  popup_pos.x = edit_button_rect.x;
  popup_pos.y = edit_button_rect.y + edit_button_rect.h;

  if (ldk_ui_begin_popup(ui, MENU_ID_PROJECT))
  {
    LDKUIMark mark = ldk_ui_mark(ui);

    const bool can_not_build = !(can_edit_scene && !editor->project_build.active);

    ldk_ui_set_next_disabled(ui, can_not_build);
    if (ldk_ui_button_flat(ui, "Scene Catalog..."))
    {
      ldki_editor_scene_catalog_open(editor);
      ldk_ui_close_current_popup(ui);
    }

    ldk_ui_set_next_disabled(ui, can_not_build);
    if (ldk_ui_button_flat(ui, "Build"))
    {
      ldki_editor_project_build_request(editor);
      ldk_ui_close_current_popup(ui);
    }

    ldk_ui_set_next_disabled(ui, !editor->project_build.active);
    if (ldk_ui_button_flat(ui, "Cancel Build"))
    {
      ldki_editor_project_build_cancel_request(editor);
      ldk_ui_close_current_popup(ui);
    }

    ldk_ui_set_next_disabled(ui, can_not_build);
    if (ldk_ui_button_flat(ui, "Build Launcher"))
    {
      ldki_editor_project_release_request(editor);
      ldk_ui_close_current_popup(ui);
    }

    ldk_ui_set_next_disabled(ui, !editor->project.loaded);
    if (ldk_ui_button_flat(ui, "Project Settings"))
    {
      ldki_editor_window_show(LDK_EDITOR_WINDOW_PROJECT);
      ldk_ui_close_current_popup(ui);
    }

    LDKUIRect content_rect = ldk_ui_measure_from(ui, mark);
    ldk_ui_end_popup(ui);
  }

  popup_pos.x = scene_button_rect.x;
  popup_pos.y = scene_button_rect.y + scene_button_rect.h;

  if (ldk_ui_begin_popup(ui, MENU_ID_SCENE))
  {
    LDKUIMark mark = ldk_ui_mark(ui);
    bool can_add = ldki_editor_scene_entities_can_edit(editor);

    ldk_ui_set_next_disabled(ui, !can_add);
    if (ldk_ui_button_flat(ui, "Add Cube"))
    {
      ldki_editor_scene_add_primitive(editor, LDK_MESH_PRIMITIVE_CUBE, "Cube");
      ldk_ui_close_current_popup(ui);
    }

    ldk_ui_set_next_disabled(ui, !can_add);
    if (ldk_ui_button_flat(ui, "Add Cone"))
    {
      ldki_editor_scene_add_primitive(editor, LDK_MESH_PRIMITIVE_CONE, "Cone");
      ldk_ui_close_current_popup(ui);
    }

    ldk_ui_set_next_disabled(ui, !can_add);
    if (ldk_ui_button_flat(ui, "Add Sphere"))
    {
      ldki_editor_scene_add_primitive(
          editor, LDK_MESH_PRIMITIVE_SPHERE, "Sphere");
      ldk_ui_close_current_popup(ui);
    }

    ldk_ui_set_next_disabled(ui, !can_add);
    if (ldk_ui_button_flat(ui, "Add Capsule"))
    {
      ldki_editor_scene_add_primitive(editor, LDK_MESH_PRIMITIVE_CAPSULE, "Capsule");
      ldk_ui_close_current_popup(ui);
    }

    ldk_ui_set_next_disabled(ui, !can_add);
    if (ldk_ui_button_flat(ui, "Add Plane"))
    {
      ldki_editor_scene_add_primitive(editor, LDK_MESH_PRIMITIVE_PLANE, "Plane");
      ldk_ui_close_current_popup(ui);
    }

    ldk_ui_set_next_disabled(ui, !can_add);
    if (ldk_ui_button_flat(ui, "Add Quad"))
    {
      ldki_editor_scene_add_primitive(editor, LDK_MESH_PRIMITIVE_QUAD, "Quad");
      ldk_ui_close_current_popup(ui);
    }

    LDKUIRect content_rect = ldk_ui_measure_from(ui, mark);
    ldk_ui_end_popup(ui);
  }

  popup_pos.x = window_button_rect.x;
  popup_pos.y = window_button_rect.y + window_button_rect.h;

  if (ldk_ui_begin_popup(ui, MENU_ID_WINDOW))
  {
    LDKUIMark mark = ldk_ui_mark(ui);

#ifdef LDK_OS_WINDOWS
    bool vsync = ldk_os_graphics_vsync_get() != 0;
    if (ldk_ui_button_flat(ui, vsync ? "Disable VSync" : "Enable VSync"))
    {
      if (!ldk_os_graphics_vsync_set(!vsync) ||
          (ldk_os_graphics_vsync_get() != 0) == vsync)
        ldki_editor_log_error(editor, "Could not change the OpenGL swap interval.");
      ldk_ui_close_current_popup(ui);
    }
    ldk_ui_horizontal_line(ui);
#endif
    u32 window_count = ldki_editor_window_count();

    for (u32 i = 0; i < window_count; ++i)
    {
      const LDKEditorWindow *window = ldki_editor_window_at(i);

      if (window == NULL)
      {
        continue;
      }

      if (window->id == LDK_EDITOR_WINDOW_SETTINGS ||
          window->id == LDK_EDITOR_WINDOW_PROJECT)
      {
        continue;
      }

      if (ldk_ui_button_flat(ui, window->title))
      {
        ldki_editor_window_show(window->id);
        ldk_ui_close_current_popup(ui);
      }
    }

    LDKUIRect content_rect = ldk_ui_measure_from(ui, mark);
    ldk_ui_end_popup(ui);
  }

  popup_pos.x = theme_button_rect.x;
  popup_pos.y = theme_button_rect.y + theme_button_rect.h;

  if (ldk_ui_begin_popup(ui, MENU_ID_THEME))
  {
    LDKUIMark mark = ldk_ui_mark(ui);
    ldki_editor_theme_menu_show(editor);
    LDKUIRect content_rect = ldk_ui_measure_from(ui, mark);
    ldk_ui_end_popup(ui);
  }

  ldk_ui_end_window(ui);

  s_editor_caption_drag_area_set(editor, title_rect);
  if (close_requested)
  {
    ldk_editor_quit((LDKEditor *)editor);
  }
  else if (minimize_requested)
  {
    ldk_os_window_minimize(editor->window);
  }
  else if (maximize_requested)
  {
    if (maximized)
      ldk_os_window_restore(editor->window);
    else
      ldk_os_window_maximize(editor->window);
  }
  else if (about_requested)
  {
    s_editor_about_show(editor);
  }
}

#undef LDK_EDITOR_VERSION_TEXT
#undef LDK_EDITOR_VERSION_STRING
#undef LDK_EDITOR_VERSION_STRING_

void ldki_editor_menubar_show(LDKEditorContext *editor)
{
  s_editor_menu_bar(editor);
}
