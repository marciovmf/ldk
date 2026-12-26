#include "ldk_editor_internal.h"
#include "ldk_editor_console.h"
#include "ldk_editor_game_module.h"
#include "ldk_editor_asset_registry.h"
#include "ldk_editor_callbacks_internal.h"
#include "scene/ldk_editor_scene_ops.h"
#include <ldk_os.h>
#include <ldk_scene.h>
#include <ldk_script.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scene_manager.h>
#include <string.h>

typedef enum LDKEditorGameModuleReloadResult
{
  LDK_EDITOR_GAME_MODULE_RELOAD_RETRY = 0,
  LDK_EDITOR_GAME_MODULE_RELOAD_COMPLETE,
  LDK_EDITOR_GAME_MODULE_RELOAD_FAILED
} LDKEditorGameModuleReloadResult;

typedef struct LDKEditorGameModuleWatch
{
  XFSWatch *handle;
  XFSPath directory;
  XFSPath filename;
  bool reload_pending;
} LDKEditorGameModuleWatch;

static LDKEditorGameModuleWatch s_game_module_watch = {0};

bool ldki_editor_project_game_module_editor_path_get(
    const LDKProject *project, const char *filename, XFSPath *out_path)
{
  XFSPath editor_cache_path = {0};

  if (project == NULL || filename == NULL || filename[0] == 0 ||
      out_path == NULL || project->cache_path.length == 0)
  {
    return false;
  }

  if (!x_fs_path(&editor_cache_path, x_fs_path_cstr(&project->cache_path),
          "editor") ||
      !x_fs_path(out_path, x_fs_path_cstr(&editor_cache_path), filename))
  {
    return false;
  }

  x_fs_path_normalize(out_path);
  return true;
}

bool ldki_editor_project_editor_game_dll_path_get(
    const LDKProject *project, XFSPath *out_path)
{
  return ldki_editor_project_game_module_editor_path_get(
      project, "game_editor.dll", out_path);
}

void ldki_editor_project_game_module_watch_close(void)
{
  if (s_game_module_watch.handle != NULL)
  {
    x_fs_watch_close(s_game_module_watch.handle);
  }

  memset(&s_game_module_watch, 0, sizeof(s_game_module_watch));
}

bool ldki_editor_project_game_module_watch_open(LDKEditorContext *editor)
{
  if (editor == NULL || !editor->project.loaded)
  {
    return false;
  }

  ldki_editor_project_game_module_watch_close();

  if (x_fs_path_dirname(&editor->project.game_dll_path,
          &s_game_module_watch.directory) == 0 ||
      x_fs_path_basename(
          &editor->project.game_dll_path, &s_game_module_watch.filename) == 0)
  {
    return false;
  }

  s_game_module_watch.handle =
      x_fs_watch_open(x_fs_path_cstr(&s_game_module_watch.directory));
  if (s_game_module_watch.handle == NULL)
  {
    ldki_editor_log_warning(editor, "Failed to watch the game module output.");
    memset(&s_game_module_watch, 0, sizeof(s_game_module_watch));
    return false;
  }

  return true;
}

static bool s_project_game_module_watch_event_matches(
    const XFSWatchEvent *event)
{
  XFSPath event_path = {0};
  XFSPath event_filename = {0};

  if (event == NULL || event->filename == NULL || event->filename[0] == 0 ||
      s_game_module_watch.filename.length == 0)
  {
    return false;
  }

  x_fs_path_set(&event_path, event->filename);
  if (x_fs_path_basename(&event_path, &event_filename) == 0)
  {
    return false;
  }

  return strcmp(event_filename.buf, s_game_module_watch.filename.buf) == 0;
}

static void s_project_game_module_handles_invalidate(
    LDKEditorContext *editor)
{
  editor->selected_entity = x_handle_null();
  editor->editor_camera = x_handle_null();
  editor->scene_view = LDK_RENDERER_VIEW_INVALID;

  if (editor->hierarchy_expanded_entities != NULL)
  {
    x_array_clear(editor->hierarchy_expanded_entities);
  }
}

static bool s_project_game_module_runtime_load(LDKEditorContext *editor,
    const XFSPath *dll_path, const char *scene_snapshot)
{
  LDKSceneManager *scene_manager;
  LDKSceneResult scene_result;

  if (!ldk_game_instance_load_from_shared_lib(x_fs_path_cstr(dll_path)))
  {
    char message[512];
    snprintf(message, sizeof(message), "Failed to load game DLL '%s'.",
        x_fs_path_cstr(dll_path));
    ldki_editor_log_error(editor, message);
    return false;
  }

  XFSPath directory, scripts, copy;
  if (!x_fs_path_dirname(&editor->project.game_dll_path, &directory) ||
      !x_fs_path(&scripts, directory.buf, "scripts.dll") ||
      !ldki_editor_project_game_module_editor_path_get(
          &editor->project, "scripts_editor.dll", &copy) ||
      !ldk_script_editor_module_set(scripts.buf, copy.buf))
  {
    ldki_editor_log_error(editor, "Failed to configure the script module.");
    ldk_game_instance_unload();
    return false;
  }

  if (!ldk_game_instance_initialize())
  {
    ldki_editor_log_error(editor,
        "Failed to initialize loaded game DLL (see engine errors).");
    ldk_game_instance_unload();
    return false;
  }

  scene_manager = ldk_module_get(LDK_MODULE_SCENE_MANAGER);
  if (!ldk_scene_manager_configure_file(scene_manager,
          editor->project.project_file_path.buf, &scene_result))
  {
    ldki_editor_log_error(editor, scene_result.error);
    ldk_game_instance_unload();
    return false;
  }

  if (scene_snapshot != NULL &&
      !ldk_scene_from_tml(scene_snapshot, &scene_result))
  {
    ldki_editor_log_error(editor, scene_result.error);
    ldk_game_instance_unload();
    return false;
  }

  return true;
}

bool ldki_editor_project_game_module_load(LDKEditorContext *editor)
{
  XFSPath editor_game_dll_path = {0};

  if (editor == NULL || !editor->project.loaded)
  {
    ldk_log_error("[Project] Cannot load game module without a loaded project.\n");
    return false;
  }
  if (!x_fs_path_is_file(&editor->project.game_dll_path))
  {
    char message[512];
    snprintf(message, sizeof(message), "Game DLL not found at '%s'.",
        editor->project.game_dll_path.buf);
    ldki_editor_log_error(editor, message);
    return false;
  }
  if (!ldki_editor_project_editor_game_dll_path_get(
          &editor->project, &editor_game_dll_path))
  {
    ldki_editor_log_error(editor,
        "Failed to resolve editor game module cache path.");
    return false;
  }

  XFSPath editor_cache_path = {0};
  if (x_fs_path_dirname(&editor_game_dll_path, &editor_cache_path) == 0 ||
      !x_fs_directory_create_recursive(editor_cache_path.buf))
  {
    ldki_editor_log_error(editor, "Failed to create game module cache path.");
    return false;
  }

  if (x_fs_path_is_file(&editor_game_dll_path) &&
      !x_fs_file_delete(editor_game_dll_path.buf))
  {
    ldki_editor_log_error(
        editor, "Failed to replace the editor game module copy.");
    return false;
  }

  ldk_log_info("[Project] Loading game module for configuration '%s': "
               "'%s' -> '%s'.\n",
      editor->project.build_config.buf, editor->project.game_dll_path.buf,
      editor_game_dll_path.buf);
  if (!x_fs_file_copy(
          editor->project.game_dll_path.buf, editor_game_dll_path.buf))
  {
    ldki_editor_log_error(editor, "Failed to prepare editor game module copy.");
    return false;
  }

  if (!s_project_game_module_runtime_load(
          editor, &editor_game_dll_path, NULL))
  {
    x_fs_file_delete(editor_game_dll_path.buf);
    return false;
  }

  ldki_editor_project_game_module_watch_open(editor);
  ldki_editor_last_scene_restore(editor);
  return true;
}

static bool s_project_game_module_restore_file(
    const XFSPath *active_path, const XFSPath *previous_path)
{
  if (x_fs_path_is_file(active_path) &&
      !x_fs_file_delete(x_fs_path_cstr(active_path)))
  {
    return false;
  }

  if (x_fs_file_rename(previous_path->buf, active_path->buf))
  {
    return true;
  }

  return x_fs_file_copy(previous_path->buf, active_path->buf);
}

static LDKEditorGameModuleReloadResult s_project_game_module_reload(
    LDKEditorContext *editor)
{
  XFSPath active_path = {0};
  XFSPath next_path = {0};
  XFSPath previous_path = {0};
  XStrBuilder *scene_snapshot = NULL;
  LDKSceneResult scene_result;
  const char *scene_snapshot_text = NULL;

  if (editor == NULL || !editor->project.loaded ||
      editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      ldk_game_instance_is_started())
  {
    return LDK_EDITOR_GAME_MODULE_RELOAD_RETRY;
  }

  if (!ldki_editor_project_editor_game_dll_path_get(
          &editor->project, &active_path) ||
      !ldki_editor_project_game_module_editor_path_get(
          &editor->project, "game_editor_next.dll", &next_path) ||
      !ldki_editor_project_game_module_editor_path_get(
          &editor->project, "game_editor_previous.dll", &previous_path))
  {
    ldki_editor_log_error(editor, "Failed to resolve game module paths.");
    return LDK_EDITOR_GAME_MODULE_RELOAD_FAILED;
  }

  if (!x_fs_path_is_file(&editor->project.game_dll_path))
  {
    return LDK_EDITOR_GAME_MODULE_RELOAD_RETRY;
  }

  if (x_fs_path_is_file(&next_path) &&
      !x_fs_file_delete(next_path.buf))
  {
    return LDK_EDITOR_GAME_MODULE_RELOAD_RETRY;
  }

  if (!x_fs_file_copy(editor->project.game_dll_path.buf, next_path.buf))
  {
    return LDK_EDITOR_GAME_MODULE_RELOAD_RETRY;
  }

  if (editor->current_scene_path.length != 0)
  {
    scene_snapshot = x_strbuilder_create();
    if (scene_snapshot == NULL ||
        !ldk_scene_to_tml(scene_snapshot, &scene_result))
    {
      ldki_editor_log_error(editor, scene_snapshot == NULL
          ? "Failed to allocate scene snapshot for game module reload."
          : scene_result.error);
      x_strbuilder_destroy(scene_snapshot);
      x_fs_file_delete(next_path.buf);
      return LDK_EDITOR_GAME_MODULE_RELOAD_FAILED;
    }

    scene_snapshot_text = x_strbuilder_to_string(scene_snapshot);
  }

  if (x_fs_path_is_file(&previous_path) &&
      !x_fs_file_delete(previous_path.buf))
  {
    ldki_editor_log_error(
        editor, "Failed to remove the previous game module backup.");
    x_strbuilder_destroy(scene_snapshot);
    x_fs_file_delete(next_path.buf);
    return LDK_EDITOR_GAME_MODULE_RELOAD_FAILED;
  }

  if (!x_fs_path_is_file(&active_path) ||
      !x_fs_file_copy(active_path.buf, previous_path.buf))
  {
    ldki_editor_log_error(
        editor, "Failed to preserve the current editor game module.");
    x_strbuilder_destroy(scene_snapshot);
    x_fs_file_delete(next_path.buf);
    return LDK_EDITOR_GAME_MODULE_RELOAD_FAILED;
  }

  if (!ldk_game_instance_unload())
  {
    ldki_editor_log_error(editor, "Failed to unload the current game module.");
    x_strbuilder_destroy(scene_snapshot);
    x_fs_file_delete(next_path.buf);
    x_fs_file_delete(previous_path.buf);
    return LDK_EDITOR_GAME_MODULE_RELOAD_FAILED;
  }

  s_project_game_module_handles_invalidate(editor);

  if (!x_fs_file_delete(active_path.buf))
  {
    ldki_editor_log_error(editor, "Failed to replace the editor game module.");

    if (!s_project_game_module_runtime_load(
            editor, &active_path, scene_snapshot_text))
    {
      ldki_editor_log_error(
          editor, "Failed to restore the previous game module.");
      ldki_editor_project_game_module_watch_close();
    }

    x_fs_file_delete(next_path.buf);
    x_fs_file_delete(previous_path.buf);
    x_strbuilder_destroy(scene_snapshot);
    return LDK_EDITOR_GAME_MODULE_RELOAD_FAILED;
  }

  if (!x_fs_file_rename(next_path.buf, active_path.buf))
  {
    ldki_editor_log_error(editor, "Failed to replace the editor game module.");

    if (!s_project_game_module_restore_file(&active_path, &previous_path) ||
        !s_project_game_module_runtime_load(
            editor, &active_path, scene_snapshot_text))
    {
      ldki_editor_log_error(
          editor, "Failed to restore the previous game module.");
      ldki_editor_project_game_module_watch_close();
    }
    else if (x_fs_path_is_file(&previous_path))
    {
      x_fs_file_delete(previous_path.buf);
    }

    x_fs_file_delete(next_path.buf);
    x_strbuilder_destroy(scene_snapshot);
    return LDK_EDITOR_GAME_MODULE_RELOAD_FAILED;
  }

  if (s_project_game_module_runtime_load(
          editor, &active_path, scene_snapshot_text))
  {
    x_fs_file_delete(previous_path.buf);
    x_strbuilder_destroy(scene_snapshot);
    ldki_editor_log_info(editor, "Game module reloaded.");
    return LDK_EDITOR_GAME_MODULE_RELOAD_COMPLETE;
  }

  ldki_editor_log_error(
      editor, "Failed to load the new game module. Restoring previous module.");

  if (!s_project_game_module_restore_file(&active_path, &previous_path) ||
      !s_project_game_module_runtime_load(
          editor, &active_path, scene_snapshot_text))
  {
    ldki_editor_log_error(
        editor, "Failed to restore the previous game module.");
    ldki_editor_project_game_module_watch_close();
  }
  else
  {
    if (x_fs_path_is_file(&previous_path))
    {
      x_fs_file_delete(previous_path.buf);
    }
    ldki_editor_log_warning(editor, "Previous game module restored.");
  }

  x_strbuilder_destroy(scene_snapshot);
  return LDK_EDITOR_GAME_MODULE_RELOAD_FAILED;
}

bool ldki_editor_project_game_module_refresh(LDKEditorContext *editor)
{
  LDKEditorGameModuleReloadResult reload_result;

  if (editor == NULL || !editor->project.loaded)
  {
    return false;
  }

  if (ldk_game_get() == NULL)
  {
    return ldki_editor_project_game_module_load(editor);
  }

  reload_result = s_project_game_module_reload(editor);
  if (reload_result != LDK_EDITOR_GAME_MODULE_RELOAD_COMPLETE)
  {
    return false;
  }

  /* Reset the watcher after a build-driven reload so the file changes that
   * produced this DLL cannot trigger a second reload on the next frame. */
  ldki_editor_project_game_module_watch_open(editor);
  return true;
}

void ldki_editor_project_game_module_watch_update(LDKEditorContext *editor)
{
  XFSWatchEvent events[16];
  i32 event_count;

  if (editor == NULL || !editor->project.loaded ||
      s_game_module_watch.handle == NULL)
  {
    return;
  }

  do
  {
    event_count = x_fs_watch_poll(s_game_module_watch.handle, events,
        (i32)(sizeof(events) / sizeof(events[0])));
    if (event_count < 0)
    {
      ldki_editor_log_warning(editor, "Game module file watcher failed.");
      ldki_editor_project_game_module_watch_close();
      return;
    }

    for (i32 i = 0; i < event_count; ++i)
    {
      if (s_project_game_module_watch_event_matches(&events[i]))
      {
        s_game_module_watch.reload_pending = true;
      }
    }
  } while (event_count == (i32)(sizeof(events) / sizeof(events[0])));

  if (!s_game_module_watch.reload_pending ||
      editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      ldk_game_instance_is_started() || editor->project_build.active)
  {
    return;
  }

  if (s_project_game_module_reload(editor) !=
      LDK_EDITOR_GAME_MODULE_RELOAD_RETRY)
  {
    s_game_module_watch.reload_pending = false;
  }
}
