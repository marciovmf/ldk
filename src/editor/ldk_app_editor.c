#include "module/ldk_rhi.h"
#define LDK_IMPL_STDX
#include "../ldk_stdx.h"
#include "ldk_editor_callbacks_internal.h"

#include <ldk_common.h>
#include <ldk_game.h>
#include <ldk_profiler.h>
#include <ldk_event.h>
#include <ldk_os.h>
#include <ldk_package.h>
#include <ldk_image.h>
#include <ldk_scene.h>
#include <ldk_project.h>
#include <component/ldk_camera.h>
#include <component/ldk_transform.h>
#include <module/ldk_ecs.h>
#include <module/ldk_ui.h>
#include <module/ldk_audio.h>
#include <module/ldk_renderer.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_asset_source.h>
#include <module/ldk_scene_manager.h>
#include <module/ldk_scenegraph.h>
#include <stdx/stdx_tml.h>
#include "ldk_editor_internal.h"
#include "ldk_editor_animation.h"
#include "ldk_editor_build.h"
#include "ldk_editor_camera.h"
#include "ldk_editor_cmd.h"
#include "ldk_editor_console.h"
#include "dock/ldk_editor_dock.h"
#include "file_explorer/ldk_editor_file_explorer.h"
#include "ldk_editor_font.h"
#include "ldk_editor_game_module.h"
#include "ldk_editor_game_viewer.h"
#include "schematics/ldk_editor_schematics.h"
#include "ldk_editor_gizmo.h"
#include "ldk_editor_grid.h"
#include "ldk_editor_input.h"
#include "undo/ldk_editor_undo_property.h"
#include "ldk_editor_menubar.h"
#include "ldk_editor_play.h"
#include "ldk_editor_profiler.h"
#include "project/ldk_editor_project.h"
#include "scene/ldk_editor_scene_catalog.h"
#include "ldk_editor_tag_catalog.h"
#include "ldk_editor_layer_catalog.h"
#include "ldk_editor_settings.h"
#include "ldk_editor_statusbar.h"
#include "ldk_editor_terrain.h"
#include "ldk_editor_toolbar.h"
#include "ldk_editor_ui.h"
#include "ldk_editor_asset_registry.h"
#include "project/ldk_editor_project_create.h"
#include "scene/ldk_editor_scene_ops.h"
#include "scene/ldk_editor_scene_apply.h"
#include "ldk_editor_theme.h"
#include "ldk_ui_drag_n_drop.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#endif

static void s_editor_confirm_quit(LDKEditorContext *editor);

/* Startup is independent of the Edit -> Play transition. */
static LDKOSBusyDialog *s_startup_busy_dialog;

static void s_editor_startup_busy_close(void)
{
  if (s_startup_busy_dialog)
  {
    ldk_os_busy_dialog_close(s_startup_busy_dialog);
    s_startup_busy_dialog = NULL;
  }
}

#ifndef LDK_DEFAULT_UI_INITIAL_INDEX_CAPACITY
#define LDK_DEFAULT_UI_INITIAL_INDEX_CAPACITY 256
#endif

#ifndef LDK_DEFAULT_UI_INITIAL_VERTEX_CAPACITY
#define LDK_DEFAULT_UI_INITIAL_VERTEX_CAPACITY 1024
#endif

#ifndef LDK_DEFAULT_UI_INITIAL_COMMAND_CAPACITY
#define LDK_DEFAULT_UI_INITIAL_COMMAND_CAPACITY 32
#endif

#ifndef LDK_DEFAULT_UI_INITIAL_WINDOW_CAPACITY
#define LDK_DEFAULT_UI_INITIAL_WINDOW_CAPACITY 16
#endif

#ifndef LDK_DEFAULT_UI_INITIAL_STACK_CAPACITY
#define LDK_DEFAULT_UI_INITIAL_STACK_CAPACITY 16
#endif

static void s_editor_update(LDKEditorContext *editor, i32 window_width,
    i32 window_height, float delta_time);

/**
 * Tiny function to return a static editor instance.
 */
static LDKEditorContext *s_editor_instance(void)
{
  static LDKEditorContext editor = {0};
  return &editor;
}

static bool on_event_frame(const LDKEvent *event, void *state)
{
  LDKEditorContext *editor = (LDKEditorContext *)state;
  if (event->type != LDK_EVENT_TYPE_FRAME)
    return false;

  /* Keep the profiler frame open through editor work performed after the
   * engine render phase. */
  if (event->frame_event.type != LDK_FRAME_EVENT_RENDER_AFTER)
  {
    ldki_editor_profiler_frame_event(editor, event);
  }

  if (event->frame_event.type == LDK_FRAME_EVENT_UPDATE_AFTER)
  {
    if (editor->play_busy_dialog &&
        editor->editor_state == LDK_EDITOR_STATE_PLAYING &&
        ldk_game_instance_is_started())
      editor->play_busy_updated = true;
    if (editor->editor_state != LDK_EDITOR_STATE_STOPED &&
        !ldk_game_instance_is_started())
    {
      ldki_editor_state_set_stop(editor);
    }
    else if (editor->editor_state == LDK_EDITOR_STATE_STEPPING &&
             !ldk_game_instance_is_stepping())
    {
      editor->editor_state = LDK_EDITOR_STATE_PAUSED;
    }

    ldki_editor_game_only_update(editor);
    if (editor->game_only_active)
    {
      ldk_os_window_draggable_area_set(editor->window, ldk_rect(0, 0, 0, 0));
      return false;
    }
    ldki_editor_camera_ensure(editor);

    LDK_PROFILE_BEGIN("Editor Camera Update");
    ldki_editor_camera_update(editor, event->frame_event.delta_time);
    LDK_PROFILE_END();

    LDK_PROFILE_BEGIN("Editor Gizmo Update");
    ldki_editor_gizmo_update(editor);
    LDK_PROFILE_END();
    return false;
  }

  if (event->frame_event.type == LDK_FRAME_EVENT_RENDER_AFTER)
  {
    ldki_editor_game_screenshot_save(editor);

    /* The engine has presented the first editor frame. */
    s_editor_startup_busy_close();

    if (editor->play_busy_updated)
      ldki_editor_play_busy_close(editor);

    ldki_editor_retired_fonts_release(editor);

    if (editor->game_only_active)
    {
      ldki_editor_profiler_frame_event(editor, event);
      return false;
    }

    LDK_PROFILE_BEGIN("Editor Project Actions");
    ldki_editor_asset_registry_scan_poll(editor);
    ldki_editor_project_action_process(editor);
    LDK_PROFILE_END();

    LDK_PROFILE_BEGIN("Editor Game Module Watch");
    ldki_editor_project_game_module_watch_update(editor);
    LDK_PROFILE_END();

    ldki_editor_project_create_window_update(editor);

    ldki_editor_profiler_frame_event(editor, event);
    return false;
  }

  if (event->frame_event.type != LDK_FRAME_EVENT_SUBMIT_AFTER)
    return false;

  // TODO: Replace this by widow event listener
  LDKSize size = ldk_os_window_client_area_size_get(editor->window);

  ldki_editor_game_only_update(editor);
  if (editor->game_only_active)
  {
    ldk_os_window_draggable_area_set(editor->window, ldk_rect(0, 0, 0, 0));
    ldki_editor_schematics_capture_stop();
    ldki_editor_dock_switcher_cancel(editor);
    if (editor->show_statistics)
    {
      ldki_editor_statistics_only(
          editor, size.w, size.h, event->frame_event.delta_time);
    }
    return true;
  }
  s_editor_update(editor, size.w, size.h, event->frame_event.delta_time);

  if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
  {
    ldki_editor_callbacks_update(ldk_game_get(),
        &editor->current_scene_systems, event->frame_event.delta_time);
  }

  LDK_PROFILE_BEGIN("Editor Grid Submit");
  ldki_editor_grid_submit(editor);
  LDK_PROFILE_END();

  LDK_PROFILE_BEGIN("Editor Gizmo Submit");
  ldki_editor_gizmo_submit(editor);
  LDK_PROFILE_END();

  LDK_PROFILE_BEGIN("Terrain Brush Submit");
  ldki_editor_terrain_submit(editor);
  LDK_PROFILE_END();
  return true;
}

static bool on_event_window(const LDKEvent *event, void *state)
{
  LDKEditorContext *editor = (LDKEditorContext *)state;

  if (event->window_event.type == LDK_WINDOW_EVENT_DEACTIVATE ||
      event->window_event.type == LDK_WINDOW_EVENT_MINIMIZED ||
      event->window_event.type == LDK_WINDOW_EVENT_CLOSE)
  {
    editor->game_screenshot_requested = false;
    ldki_editor_schematics_capture_stop();
    ldki_editor_camera_navigation_stop(editor);
    ldki_editor_dock_switcher_cancel(editor);
  }

  if (event->window_event.type == LDK_WINDOW_EVENT_CLOSE)
  {
    if (editor->game_only_active)
    {
      ldki_editor_state_set_stop(editor);
      ldki_editor_game_only_update(editor);
    }
    s_editor_confirm_quit(editor);
    return true; // Do not propagate this message further
  }
  return false;
}

static void s_draw_editor_ui(LDKEditorContext *editor, float delta_time)
{
  LDK_PROFILE_BEGIN("Editor Profiler Update");
  ldki_editor_profiler_update();
  LDK_PROFILE_END();

  ldki_editor_statistics_time_update(editor, delta_time);

  LDK_PROFILE_BEGIN("Editor Window State Update");
  ldki_editor_file_explorer_update(editor);
  ldki_editor_console_update(editor);
  LDK_PROFILE_END();

  LDK_PROFILE_BEGIN("Editor Toolbar");
  ldki_editor_toolbar_show((LDKEditor *)editor);
  LDK_PROFILE_END();

  LDK_PROFILE_BEGIN("Editor Dock");
  ldki_editor_dock_update(editor);
  LDK_PROFILE_COUNTER_SET("Scene image visible", editor->gizmo.scene_view_visible ? 1 : 0);
  LDK_PROFILE_END();

  LDK_PROFILE_BEGIN("Editor Scene Catalog Sync");
  ldki_editor_scene_catalog_sync(editor);
  LDK_PROFILE_END();

  LDK_PROFILE_BEGIN("Editor Tag Catalog Sync");
  ldki_editor_tag_catalog_sync(editor);
  LDK_PROFILE_END();

  LDK_PROFILE_BEGIN("Editor Layer Catalog Sync");
  ldki_editor_layer_catalog_sync(editor);
  LDK_PROFILE_END();

  LDK_PROFILE_BEGIN("Editor Menubar");
  ldki_editor_menubar_show(editor);
  LDK_PROFILE_END();

  if (editor->show_input_window)
  {
    LDK_PROFILE_BEGIN("Editor Input Window");
    u32 input_result = ldki_editor_input_window(editor, "SAVE LAYOUT AS");

    if ((input_result & LDK_UI_INPUT_BOX_COMMITTED) != 0 &&
        ldki_editor_layout_save_as(editor))
    {
      editor->show_input_window = false;
    }
    LDK_PROFILE_END();
  }

  LDK_PROFILE_BEGIN("Editor Status");
  ldki_editor_status_show(editor);
  LDK_PROFILE_END();

  ldki_editor_schematics_library_show(editor);
  ldki_editor_dock_switcher_draw(editor);
}

static void s_editor_update(LDKEditorContext *editor, i32 window_width,
    i32 window_height, float delta_time)
{
  LDKMouseState mouse_state;
  LDKKeyboardState kbd_state;
  ldki_editor_ui_scale_update(editor);
  editor->ui_frame_scale = ldki_editor_ui_scale_get(editor);
  LDKUIRect ui_viewport = (LDKUIRect){.x = 0.0f,
      .y = 0.0f,
      .w = (float)window_width / editor->ui_frame_scale,
      .h = (float)window_height / editor->ui_frame_scale};
  ldki_editor_mouse_state_get(editor, &mouse_state);
  ldk_os_keyboard_state_get(&kbd_state);
  if (ldk_input_mouse_capture_is_active())
  {
    memset(&kbd_state, 0, sizeof(kbd_state));
    editor->text_input_state.codepoint_count = 0;
  }
  if (editor->camera_navigation_captured)
  {
    memset(mouse_state.button, 0, sizeof(mouse_state.button));
    mouse_state.wheel_delta = 0;
  }
  if (editor->camera_navigation_tab_consumed)
  {
    // The editor consumed Tab; do not also advance the UI focus.
    kbd_state.key[LDK_KEYCODE_TAB] = 0;
    editor->camera_navigation_tab_consumed = false;
  }
  ldki_editor_dock_switcher_filter_input(editor, &kbd_state, &mouse_state);
  ldk_input_game_view_clear();
  ldk_engine_editor_presentation_area_set(0.0f, 0.0f, 0.0f, 0.0f);
  ldki_editor_gizmo_begin_ui_frame(editor);

  LDK_PROFILE_BEGIN("Editor UI Begin Frame");
  ldk_ui_begin_frame(&editor->ui, delta_time, &mouse_state, &kbd_state,
      &editor->text_input_state, ui_viewport);
  LDK_PROFILE_END();

  if (ldk_os_mouse_button_down(&mouse_state, LDK_MOUSE_BUTTON_LEFT))
  {
    ldk_ui_drag_n_drop_payload_get_and_remove(NULL, NULL);
  }

  /* Animation preview has its own clock; no gameplay session is required. */
  ldki_editor_animation_preview_tick(editor, delta_time);

  LDK_PROFILE_BEGIN("Editor UI Build");
  editor->undo_row_seen = false;
  s_draw_editor_ui(editor, delta_time);
  ldki_editor_schematics_frame_end(editor);
  ldki_editor_terrain_frame_end(editor);
  ldki_editor_undo_frame_end(editor);
  if (editor->undo.position != editor->scene_undo_position_seen)
  {
    ldki_editor_set_title(editor);
  }
  editor->scene_undo_position_seen = editor->undo.position;
  LDK_PROFILE_END();

  if (!ldk_os_mouse_button_is_pressed(&mouse_state, LDK_MOUSE_BUTTON_LEFT))
  {
    ldk_ui_drag_n_drop_payload_get_and_remove(NULL, NULL);
  }

  LDK_PROFILE_BEGIN("Editor UI End Frame");
  ldki_editor_dock_frame_end(editor);
  ldk_ui_end_frame(&editor->ui);
  LDK_PROFILE_END();

  const LDKUIRenderData *ui_data = ldk_ui_get_render_data(&editor->ui);
  if (ui_data != NULL)
  {
    LDK_PROFILE_COUNTER_SET("Editor UI Vertices", ui_data->vertex_count);
    LDK_PROFILE_COUNTER_SET("Editor UI Indices", ui_data->index_count);
    LDK_PROFILE_COUNTER_SET("Editor UI Draw Commands", ui_data->command_count);
  }

  LDK_PROFILE_BEGIN("Editor UI Submit");
  ldk_renderer_submit_ui(ldk_module_get(LDK_MODULE_RENDERER), ui_data);
  LDK_PROFILE_END();

  editor->text_input_state.codepoint_count = 0;
}

static bool s_editor_gui_initialize(
    LDKEditorContext *editor, LDKRenderer *renderer)
{
  LDK_ASSERT(editor);

  // Editor UI Initialization
  LDKUIConfig ui_cfg = {0};
  ui_cfg.frame_arena_size = 1024 * 4;
  ui_cfg.initial_vertex_capacity = LDK_DEFAULT_UI_INITIAL_VERTEX_CAPACITY;
  ui_cfg.initial_index_capacity = LDK_DEFAULT_UI_INITIAL_INDEX_CAPACITY;
  ui_cfg.initial_command_capacity = LDK_DEFAULT_UI_INITIAL_COMMAND_CAPACITY;
  ui_cfg.initial_window_capacity = LDK_DEFAULT_UI_INITIAL_WINDOW_CAPACITY;
  ui_cfg.initial_id_stack_capacity = LDK_DEFAULT_UI_INITIAL_STACK_CAPACITY;
  ui_cfg.font = editor->font_instance;

  ui_cfg.font_texture_user = renderer;
  ui_cfg.get_font_page_texture = ldk_renderer_get_font_page_texture_callback;

  if (!ldk_ui_initialize(&editor->ui, &ui_cfg))
  {
    ldk_log_error("Failed to initialize module: UI System.");
    return false;
  }

  ldk_ui_clipboard_window_set(&editor->ui, editor->window);
  ldki_editor_theme_icons_set(editor, &editor->ui.theme); // set theme icons
  return true;
}

static void s_editor_terminate(LDKEditorContext *editor)
{
  ldki_editor_play_busy_close(editor);
  ldki_editor_camera_navigation_stop(editor);
  ldk_log_info("Editor shutdown: stopping profiler capture.\n");
  ldki_editor_profiler_stop(editor);
  ldk_log_info("Editor shutdown: stopping profiler writer thread.\n");
  ldk_profiler_terminate();
  ldk_log_info("Editor shutdown: profiler writer stopped.\n");
  ldki_editor_profiler_terminate();
  ldki_editor_project_game_module_watch_close();
  ldki_editor_scene_catalog_close(editor);
  ldki_editor_scene_play_apply_discard(editor);
  ldk_scene_systems_clear(&editor->current_scene_systems);
  LDKEventQueue *eq = ldk_module_get(LDK_MODULE_EVENT);

  if (editor->project_build.active)
  {
    ldki_editor_project_build_state_clear(editor);
  }
  ldk_event_handler_remove(eq, ldki_editor_event_text);
  ldk_event_handler_remove(eq, on_event_frame);
  ldk_event_handler_remove(eq, ldki_editor_event_keyboard);
  ldk_event_handler_remove(eq, on_event_window);
  ldki_editor_gizmo_terminate(editor);
  ldki_editor_theme_terminate(editor);
  ldki_editor_schematics_terminate();
  ldki_editor_dock_terminate(editor);
  ldk_editor_undo_terminate(&editor->undo);
  ldki_editor_retired_fonts_release(editor);
  if (editor->retired_fonts != NULL)
  {
    x_array_destroy(editor->retired_fonts);
    editor->retired_fonts = NULL;
  }
  ldk_log_info("Editor shutdown: complete.\n");
}

static void s_editor_confirm_quit(LDKEditorContext *editor)
{
  if (!editor)
  {
    return;
  }

  if (!ldki_editor_scene_discard_confirm(editor))
  {
    return;
  }

  if (!ldki_editor_scene_is_dirty(editor) && editor->project.loaded &&
      !ldk_os_dialog_show_yes_no(editor->window, "Quit editor ?",
          "Are you sure you want to quit the editor ?"))
  {
    return;
  }

  ldk_log_info("Closing game window\n");
  ldk_engine_stop(0);
}

LDKEditor *ldk_editor_get()
{
  return (LDKEditor *)s_editor_instance();
}

void ldk_editor_quit(LDKEditor *editor)
{
  s_editor_confirm_quit((LDKEditorContext *)editor);
}

/* The exported value belongs to the compiled editor, not the current
 * source tree or the engine DLL. */
X_PLAT_EXPORT u32 ldk_editor_abi_get(void)
{
  return LDK_GAME_ABI_VERSION;
}

X_PLAT_EXPORT const char *ldk_editor_build_config_get(void)
{
  return LDK_BUILD_TYPE;
}

static bool s_editor_abi_validate(void)
{
  u32 editor_abi = ldk_editor_abi_get();
  u32 engine_abi = 0u;
  const char *editor_config = ldk_editor_build_config_get();
  const char *engine_config = NULL;
  typedef const char *(*LDKBuildConfigGetFn)(void);
#if defined(_WIN32)
  /* Dynamic lookup intentionally handles older ldk.dll binaries that do not
   * yet export the ABI getter, without an unresolved static import. */
  HMODULE engine = GetModuleHandleW(L"ldk.dll");
  LDKGameABIVersionFunc get_engine_abi = engine
      ? (LDKGameABIVersionFunc)GetProcAddress(
            engine, "ldk_engine_game_abi_version_get")
      : NULL;
  LDKBuildConfigGetFn get_engine_config = engine
      ? (LDKBuildConfigGetFn)GetProcAddress(
            engine, "ldk_engine_build_config_get")
      : NULL;
#else
  LDKGameABIVersionFunc get_engine_abi = ldk_engine_game_abi_version_get;
  LDKBuildConfigGetFn get_engine_config = ldk_engine_build_config_get;
#endif
  if (get_engine_abi)
  {
    engine_abi = get_engine_abi();
  }
  if (get_engine_config)
  {
    engine_config = get_engine_config();
  }
  if (get_engine_abi && engine_abi == editor_abi &&
      engine_config && strcmp(editor_config, engine_config) == 0)
  {
    return true;
  }

  char message[512];
  if (!get_engine_abi)
  {
    snprintf(message, sizeof(message),
        "The loaded engine DLL does not export its ABI version. "
        "Editor ABI: %u (build: %s). "
        "Rebuild engine and editor together, then restart.",
        (unsigned int)editor_abi, LDK_BUILD_TYPE);
  }
  else if (engine_abi != editor_abi)
  {
    snprintf(message, sizeof(message),
        "Incompatible editor/engine ABI: editor expects %u (build: %s), "
        "but the loaded engine reports %u. "
        "Rebuild engine and editor together, then restart.",
        (unsigned int)editor_abi, editor_config, (unsigned int)engine_abi);
  }
  else if (!engine_config)
  {
    snprintf(message, sizeof(message),
        "The loaded engine DLL does not export its build configuration. "
        "Editor build: %s. Rebuild engine and editor together, then restart.",
        editor_config);
  }
  else
  {
    snprintf(message, sizeof(message),
        "Editor/engine build configuration mismatch: editor '%s', engine '%s'. "
        "Rebuild engine and editor in the same configuration, then restart.",
        editor_config, engine_config);
  }

  /* The editor console does not exist until the engine is initialized. */
  fprintf(stderr, "%s\n", message);
  ldk_os_dialog_show_error(NULL, "LDK binary compatibility", message);
  return false;
}

static i32 s_editor_main(const char *project_file_path)
{
  LDKEditorContext *editor = s_editor_instance();
  editor->console_sb = x_strbuilder_create();

  ldki_editor_register_commands(editor);

  XIni ini = {0};
  XIniError ini_error = {0};
  LDKConfig config;
  XFSPath default_editor_ini_path;
  XFSPath editor_config_directory;
  XFSPath editor_ini_path;

  /*
   * Locate the default editor.ini in the engine runtree.
   */
  x_fs_path_from_executable(&editor->engine_runtree);
  x_fs_path_dirname(&editor->engine_runtree, &editor->engine_runtree);
  x_fs_path_join(&editor->engine_runtree, "..", "..", "runtree");
  x_fs_path_normalize(&editor->engine_runtree);

  x_fs_path_dirname(&editor->engine_runtree, &editor->engine_root);
  x_fs_path_normalize(&editor->engine_root);

  x_fs_path(&default_editor_ini_path, &editor->engine_runtree, "editor.ini");

  /*
   * Create %APPDATA%/ldk/editor.ini from the default configuration
   * when no user configuration exists yet.
   */
  const char *appdata = getenv("APPDATA");
  if (!appdata || !appdata[0])
  {
    ldk_log_error("The APPDATA environment variable is not defined.\n");
    return 1;
  }

  x_fs_path(&editor_config_directory, appdata, "ldk");
  x_fs_path(&editor_ini_path, &editor_config_directory, "editor.ini");
  editor->editor_config_path = editor_ini_path;

  if (!x_fs_path_exists(&editor_ini_path))
  {
    if (!x_fs_directory_create_recursive(editor_config_directory.buf))
    {
      ldk_log_error("Failed to create editor configuration directory '%s'.\n",
          editor_config_directory.buf);
      return 1;
    }

    if (!x_fs_file_copy(default_editor_ini_path.buf, editor_ini_path.buf))
    {
      ldk_log_error("Failed to copy default editor configuration from "
                    "'%s' to '%s'.\n",
          default_editor_ini_path.buf, editor_ini_path.buf);
      return 1;
    }
  }

  if (!x_ini_load_file(editor_ini_path.buf, &ini, &ini_error))
  {
    ldk_log_error("Failed to load config file '%s'. Syntax error at %d:%d: %s",
        editor_ini_path.buf, ini_error.line, ini_error.column,
        ini_error.message ? ini_error.message : "Unknown error");
    return false;
  }

  /*
   * Resolve relative engine paths against the engine runtree rather than
   * %APPDATA%/ldk, since the copied configuration still refers to engine
   * resources such as assets/.
   */
  if (!ldk_engine_config_from_ini(&config, &ini, default_editor_ini_path.buf))
  {
    x_ini_free(&ini);
    return 1;
  }

  /* The native dialog owns its own window and message loop, so it can
   * be shown before the engine initializes its OS and graphics modules. */
  s_startup_busy_dialog =
      ldk_os_busy_dialog_open("LDK Editor", "Initializing LDK...");

  // Initialize engine. Must be initialized before editor and projects
  if (!ldk_engine_initialize_with_config(&config))
  {
    x_ini_free(&ini);
    return 1;
  }

  {
    LDKAudio *audio = ldk_module_get(LDK_MODULE_AUDIO);
    float volume = x_ini_get_f32(&ini, ".editor", "audio_volume", 1.0f);
    if (audio != NULL && audio->is_initialized && isfinite(volume) &&
        volume >= 0.0f && volume <= 1.0f)
    {
      ldk_audio_master_volume_set(audio, volume);
    }
  }

  // Listen to text events for editor UI
  LDKEventQueue *module_event = ldk_module_get(LDK_MODULE_EVENT);
  ldk_event_handler_add(
      module_event, ldki_editor_event_text, LDK_EVENT_TYPE_TEXT, editor);
  ldk_event_handler_add(
      module_event, ldki_editor_event_keyboard, LDK_EVENT_TYPE_KEYBOARD, editor);
  ldk_event_handler_add(
      module_event, on_event_frame, LDK_EVENT_TYPE_FRAME, editor);
  ldk_event_handler_add(
      module_event, on_event_window, LDK_EVENT_TYPE_WINDOW, editor);

  editor->window = ldk_engine_main_window_get();
  if (!ldk_os_window_titlebar_set(editor->window, false))
  {
    ldk_log_error("Could not configure the editor titlebar.\n");
    x_ini_free(&ini);
    ldk_engine_terminate();
    return 1;
  }
  editor->renderer = ldk_module_get(LDK_MODULE_RENDERER);

  // Load editor settings.
  if (!ldki_editor_config_load_from_ini(editor, &ini))
  {
    x_ini_free(&ini);
    ldk_engine_terminate();
    return 1;
  }
  x_ini_free(&ini);

  if (!ldki_editor_icon_atlas_load(editor))
  {
    ldk_engine_terminate();
    return 1;
  }

  ldk_editor_undo_initialize_with_apply(&editor->undo,
      ldki_editor_undo_property_resolve,
      ldki_editor_undo_property_apply, editor);
  editor->initialized = true;

  if (!ldki_editor_font_load(editor))
  {
    ldk_engine_terminate();
    return 1;
  }

  if (!s_editor_gui_initialize(editor, ldk_module_get(LDK_MODULE_RENDERER)))
  {
    ldk_engine_terminate();
    return 1;
  }

  if (!ldki_editor_theme_initialize(editor, editor_config_directory.buf))
  {
    ldk_log_warning("Could not initialize the theme catalog. "
                    "Using the built-in Dark theme.\n");
    LDKUITheme theme;
    if (ldk_ui_theme_get(LDK_UI_THEME_DEFAULT_DARK, &theme))
    {
      ldki_editor_theme_icons_set(editor, &theme);
      ldk_ui_theme_set(&editor->ui, &theme);
    }
  }

  if (!ldki_editor_dock_windows_register(editor))
  {
    ldk_engine_terminate();
    return 1;
  }

  if (!ldki_editor_dock_init(editor))
  {
    ldk_log_error("Failed to initialize the editor dock system.\n");
    ldk_engine_terminate();
    return 1;
  }

  if (!ldki_editor_console_initialize(editor))
  {
    ldk_log_error("Failed to initialize the editor console log observer.\n");
    ldk_engine_terminate();
    return 1;
  }

  ldk_log_info(
      "Editor/engine ABI validated: %u; build configuration: %s; "
      "default project configuration: %s.\n",
      (unsigned int)ldk_editor_abi_get(), ldk_editor_build_config_get(),
      LDK_PROJECT_DEFAULT_CONFIG);

  // load layout
  ldki_editor_dock_layout_load(NULL);

  ldki_editor_set_title(editor);
  ldki_editor_cmake_discover(editor);
  ldk_log_info("CMake path is %s\n", editor->cmake_path.buf);

  // Command-line project paths take precedence over the restore setting.
  if (project_file_path != NULL)
  {
    ldki_editor_project_load(editor, project_file_path);
  }
  else if (editor->restore_last_project &&
           editor->last_project_path.length != 0)
  {
    if (!x_fs_path_is_file(&editor->last_project_path) ||
        !ldki_editor_project_load(editor, editor->last_project_path.buf))
    {
      memset(&editor->last_project_path, 0, sizeof(editor->last_project_path));
      memset(&editor->last_scene_path, 0, sizeof(editor->last_scene_path));
      editor->restore_last_scene_pending = false;
      ldki_editor_last_project_path_write(editor, NULL);
    }
  }

  i32 exit_code = ldk_engine_run();

  /* Also cover an engine loop that exits before presenting any frame. */
  s_editor_startup_busy_close();

  s_editor_terminate(editor);
  ldk_engine_terminate();
  ldki_editor_console_terminate(editor);
  return exit_code;
}

int main(i32 argc, char **argv)
{
  char *project_file_path;

  if (argc == 1)
    project_file_path = NULL;
  else if (argc == 2)
    project_file_path = argv[1];
  else
  {
    printf("Usage:\n%s [project_file]\n", argv[0]);
    return 1;
  }

  if (!s_editor_abi_validate())
  {
    return 1;
  }

  i32 exit_code = s_editor_main(project_file_path);
  /* Covers every early return from editor/engine initialization. */
  s_editor_startup_busy_close();
  return exit_code;
}
