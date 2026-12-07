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
#include "ldk_editor_build_info.h"
#include <module/ldk_ui.h>
#include <stdio.h>
#include <time.h>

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
      "LDK Engine " LDK_EDITOR_VERSION_TEXT "\n\n"
      "Branch: " LDK_EDITOR_GIT_BRANCH "\n"
      "Commit: " LDK_EDITOR_GIT_COMMIT "\n"
      "Working tree: " LDK_EDITOR_GIT_WORKING_TREE "\n\n"
      "Copyright (c) Marcio (marciovmf).\n\n";
  char message[sizeof(prefix) + 128];
  snprintf(message, sizeof(message), "%s%s", prefix,
      s_editor_about_quote_get());

  (void)ldk_os_dialog_show_ok(editor->window, "About LDK", message);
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

  ldk_ui_begin_horizontal(ui);
  LDKUIMark mark = ldk_ui_mark(ui);

  ldk_ui_set_next_weight(ui, 0.0f);
  if (ldk_ui_button_flat(ui, "FILE"))
  {
    ldk_ui_open_popup(ui, MENU_ID_FILE);
  }
  LDKUIRect file_button_rect = ldk_ui_last_rect(ui);

  ldk_ui_set_next_weight(ui, 0.0f);
  if (ldk_ui_button_flat(ui, "PROJECT"))
  {
    ldk_ui_open_popup(ui, MENU_ID_PROJECT);
  }
  LDKUIRect edit_button_rect = ldk_ui_last_rect(ui);

  ldk_ui_set_next_weight(ui, 0.0f);
  if (ldk_ui_button_flat(ui, "SCENE"))
  {
    ldk_ui_open_popup(ui, MENU_ID_SCENE);
  }
  LDKUIRect scene_button_rect = ldk_ui_last_rect(ui);

  ldk_ui_set_next_weight(ui, 0.0f);
  if (ldk_ui_button_flat(ui, "WINDOW"))
  {
    ldk_ui_open_popup(ui, MENU_ID_WINDOW);
  }
  LDKUIRect window_button_rect = ldk_ui_last_rect(ui);

  ldk_ui_set_next_weight(ui, 0.0f);
  if (ldk_ui_button_flat(ui, "THEME"))
  {
    ldki_editor_theme_refresh(editor);
    ldk_ui_open_popup(ui, MENU_ID_THEME);
  }
  LDKUIRect theme_button_rect = ldk_ui_last_rect(ui);

  i32 menu_width = ldk_ui_measure_from(ui, mark).w;

  ldk_ui_spacer(ui);
  ldk_ui_set_next_weight(ui, 0.0f);
  bool about_requested = ldk_ui_button_flat(ui, "LDK v" LDK_EDITOR_VERSION_TEXT);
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
    bool can_add = editor->project.loaded &&
                   editor->editor_state == LDK_EDITOR_STATE_STOPED &&
                   editor->current_scene_path.length != 0;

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

  if (about_requested)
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
