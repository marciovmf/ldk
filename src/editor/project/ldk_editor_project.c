#include "../ldk_editor_internal.h"
#include "../ldk_editor_build.h"
#include "../ldk_editor_console.h"
#include "../file_explorer/ldk_editor_file_explorer.h"
#include "../ldk_editor_game_module.h"
#include "../ldk_editor_play.h"
#include "../ldk_editor_profiler.h"
#include "ldk_editor_project.h"
#include "ldk_editor_project_create.h"
#include "../scene/ldk_editor_scene_catalog.h"
#include "../ldk_editor_settings.h"
#include "../ldk_editor_terrain.h"
#include "../ldk_editor_texture_atlas.h"
#include "../ldk_editor_asset_registry.h"
#include "../ldk_editor_callbacks_internal.h"
#include "../scene/ldk_editor_scene_ops.h"
#include "../schematics/ldk_editor_schematics.h"
#include "../ldk_editor_package_catalog.h"
#include <ldk_os.h>
#include <ldk_package.h>
#include <ldk_scene.h>
#include <module/ldk_ecs.h>
#include <module/ldk_asset_source.h>
#include <module/ldk_scene_manager.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The editor and game share a window/context. Keep the editor's previous
 * requested policy so closing a project cannot leak its VSync setting. */
static bool s_project_vsync_override_active;
static bool s_project_vsync_previous;

static void s_project_vsync_apply(LDKEditorContext *editor)
{
  if (!s_project_vsync_override_active)
  {
    s_project_vsync_previous = ldk_engine_config_get()->vsync;
    s_project_vsync_override_active = true;
  }
  if (!ldk_engine_vsync_set(editor->project.vsync))
  {
    ldki_editor_log_warning(editor,
        "Project VSync could not be applied by the graphics driver.");
  }
}

static void s_project_vsync_restore(LDKEditorContext *editor)
{
  if (s_project_vsync_override_active)
  {
    if (!ldk_engine_vsync_set(s_project_vsync_previous))
    {
      ldki_editor_log_warning(editor, "Could not restore editor VSync.");
    }
    s_project_vsync_override_active = false;
  }
}

static bool s_project_import_packages_mount(LDKEditorContext *editor)
{
  XIni ini = {0};
  XIniError error = {0};
  i32 import_section = -1;

  if (!editor || !editor->project.loaded)
  {
    ldk_log_error("[Project] Cannot import packages: no loaded project.\n");
    return false;
  }

  if (!x_ini_load_file(
          editor->project.project_file_path.buf, &ini, &error))
  {
    char message[512];
    snprintf(message, sizeof(message),
        "Could not read project imports from '%s' at %d:%d: %s",
        editor->project.project_file_path.buf, error.line, error.column,
        error.message ? error.message : "unknown INI error");
    ldki_editor_log_error(editor, message);
    x_ini_free(&ini);
    return false;
  }

  for (i32 i = 0; i < x_ini_section_count(&ini); ++i)
  {
    const char *section_name = x_ini_section_name(&ini, i);
    if (section_name && (strcmp(section_name, ".box_imports") == 0 ||
                         strcmp(section_name, ".import") == 0))
    {
      import_section = i;
      break;
    }
  }

  if (import_section < 0)
  {
    x_ini_free(&ini);
    return true;
  }

  i32 import_count = x_ini_key_count(&ini, import_section);
  for (i32 i = 0; i < import_count; ++i)
  {
    const char *import_path = x_ini_key_name(&ini, import_section, i);
    const char *copy_value = x_ini_value_at(&ini, import_section, i);
    const XFSPath *root;
    const char *relative_path;
    XFSPath package_path = {0};

    if (!import_path || !import_path[0] || !copy_value ||
        (strcmp(copy_value, "0") != 0 && strcmp(copy_value, "1") != 0))
    {
      char message[512];
      snprintf(message, sizeof(message),
          "Invalid [.box_imports] entry '%.160s' in '%s'.",
          import_path ? import_path : "<null>",
          editor->project.project_file_path.buf);
      ldki_editor_log_error(editor, message);
      x_ini_free(&ini);
      return false;
    }

    if (x_fs_path_is_absolute_cstr(import_path) ||
        strstr(import_path, "../") || strstr(import_path, "..\\"))
    {
      char message[512];
      snprintf(message, sizeof(message),
          "Import path must stay relative to its RunTree: '%s'.", import_path);
      ldki_editor_log_error(editor, message);
      x_ini_free(&ini);
      return false;
    }

    XFSPath engine_runtree = {0};
    if (import_path[0] == '@')
    {
      x_fs_path(&engine_runtree, &editor->engine_root, "runtree");
      x_fs_path_normalize(&engine_runtree);
      root = &engine_runtree;
      relative_path = import_path + 1;
    }
    else
    {
      root = &editor->project.run_root_path;
      relative_path = import_path;
    }

    if (!relative_path[0] || x_fs_path_is_absolute_cstr(relative_path))
    {
      char message[512];
      snprintf(message, sizeof(message),
          "Import path is invalid in '%s': '%s'.",
          editor->project.project_file_path.buf, import_path);
      ldki_editor_log_error(editor, message);
      x_ini_free(&ini);
      return false;
    }

    const char *extension = strrchr(relative_path, '.');
    if (!extension || strcmp(extension, LDK_PACKAGE_FILE_EXTENSION) != 0)
    {
      char message[512];
      snprintf(message, sizeof(message),
          "Imported package must be a .box file: '%s'.", import_path);
      ldki_editor_log_error(editor, message);
      x_ini_free(&ini);
      return false;
    }

    x_fs_path(&package_path, root->buf, relative_path);
    x_fs_path_normalize(&package_path);
    if (!x_fs_path_is_file(&package_path))
    {
      char message[512];
      snprintf(message, sizeof(message),
          "Imported package not found: '%s'.", package_path.buf);
      ldki_editor_log_error(editor, message);
      x_ini_free(&ini);
      return false;
    }

    if (!ldki_editor_file_explorer_package_mount(editor, &package_path))
    {
      char message[512];
      snprintf(message, sizeof(message),
          "Failed to mount imported package '%s'.", package_path.buf);
      ldki_editor_log_error(editor, message);
      x_ini_free(&ini);
      return false;
    }
  }

  x_ini_free(&ini);
  return true;
}

bool ldki_editor_project_import_packages_reload(LDKEditorContext *editor)
{
  if (!editor || !editor->project.loaded)
  {
    return false;
  }

  ldki_editor_file_explorer_package_mounts_clear();
  return s_project_import_packages_mount(editor);
}

static bool s_project_unload(LDKEditorContext *editor)
{
  ldki_editor_asset_registry_scan_dispose(editor);
  ldki_editor_scene_catalog_close(editor);
  XFSPath editor_game_dll_path = {0};
  XFSPath editor_next_dll_path = {0};
  XFSPath editor_previous_dll_path = {0};
  bool has_editor_game_dll_path;
  bool has_editor_next_dll_path;
  bool has_editor_previous_dll_path;

  ldki_editor_project_game_module_watch_close();
  ldki_editor_scene_catalog_close(editor);

  LDK_ASSERT(editor);
  LDK_ASSERT(editor->initialized);

  if (!editor->project.loaded)
  {
    ldk_editor_undo_clear(&editor->undo);
    editor->scene_undo_position_seen = 0;
    ldki_editor_scene_dirty_set(editor, false);
    editor->selected_entity = x_handle_null();
    ldk_scene_systems_clear(&editor->current_scene_systems);
    if (editor->hierarchy_expanded_entities != NULL)
    {
      x_array_clear(editor->hierarchy_expanded_entities);
    }
    return true;
  }

  if (!ldki_editor_terrain_project_close(editor))
    return false;
  if (!ldki_editor_texture_atlas_project_close(editor))
  {
    return false;
  }
  ldki_editor_state_set_stop(editor);
  ldki_editor_profiler_stop(editor);
  has_editor_game_dll_path =
      ldki_editor_project_editor_game_dll_path_get(
          &editor->project, &editor_game_dll_path);
  has_editor_next_dll_path = ldki_editor_project_game_module_editor_path_get(
      &editor->project, "game_editor_next.dll", &editor_next_dll_path);
  has_editor_previous_dll_path = ldki_editor_project_game_module_editor_path_get(
      &editor->project, "game_editor_previous.dll",
      &editor_previous_dll_path);

  if (!ldk_game_instance_unload())
  {
    ldk_log_error("Failed to unload game instance for project '%s'.\n",
        editor->project.name.buf);
    return false;
  }

  if (has_editor_game_dll_path &&
      x_fs_path_is_file(&editor_game_dll_path) &&
      !x_fs_file_delete(editor_game_dll_path.buf))
  {
    ldk_log_warning("Failed to delete editor game module copy '%s'.\n",
        editor_game_dll_path.buf);
  }

  if (has_editor_next_dll_path &&
      x_fs_path_is_file(&editor_next_dll_path) &&
      !x_fs_file_delete(editor_next_dll_path.buf))
  {
    ldk_log_warning("Failed to delete editor game module copy '%s'.\n",
        editor_next_dll_path.buf);
  }

  if (has_editor_previous_dll_path &&
      x_fs_path_is_file(&editor_previous_dll_path) &&
      !x_fs_file_delete(editor_previous_dll_path.buf))
  {
    ldk_log_warning("Failed to delete editor game module copy '%s'.\n",
        editor_previous_dll_path.buf);
  }

  editor->selected_entity = x_handle_null();
  editor->editor_camera = x_handle_null();
  editor->scene_view = LDK_RENDERER_VIEW_INVALID;
  ldk_scene_systems_clear(&editor->current_scene_systems);
  if (editor->hierarchy_expanded_entities != NULL)
  {
    x_array_clear(editor->hierarchy_expanded_entities);
  }
  ldki_editor_file_explorer_package_mounts_clear();
  ldk_editor_undo_clear(&editor->undo);
  editor->scene_undo_position_seen = 0;
  ldki_editor_scene_dirty_set(editor, false);
  ldk_asset_source_registry_clear(
      (LDKAssetSource *)ldk_module_get(LDK_MODULE_ASSET_SOURCE));
  s_project_vsync_restore(editor);
  ldk_project_unload(&editor->project);
  editor->editor_state = LDK_EDITOR_STATE_STOPED;
  ldki_editor_set_title(editor);
  return true;
}

static void s_editor_project_load_error(LDKEditorContext *editor,
    const char *project_path, const char *stage, const char *reason)
{
  char message[512];
  snprintf(message, sizeof(message),
      "Project load failed (%s) for '%s': %s", stage,
      project_path ? project_path : "<null>",
      reason ? reason : "unknown error");
  if (editor)
  {
    ldki_editor_log_error(editor, message);
  }
  else
  {
    ldk_log_error("%s\n", message);
  }
}

bool ldki_editor_project_load(
    LDKEditorContext *editor, const char *project_file_path)
{
  LDKSceneManager *scene_manager;
  LDKSceneResult scene_result = {0};
  LDKAssetSource *asset_source;
  bool has_game_module;

  LDK_ASSERT(editor);
  LDK_ASSERT(editor->initialized);

  if (!project_file_path || !project_file_path[0])
  {
    s_editor_project_load_error(editor, project_file_path, "validation",
        "project path is empty");
    return false;
  }
  if (editor->project.loaded)
  {
    s_editor_project_load_error(editor, project_file_path, "validation",
        "another project is still loaded");
    return false;
  }

  editor->restore_last_scene_pending = false;

  /* ldk_project_load logs the precise .ldk/INI/derived-path failure. */
  if (!ldk_project_load(&editor->project, project_file_path))
  {
    s_editor_project_load_error(editor, project_file_path, "project manifest",
        "could not load/validate .ldk file; see preceding error");
    return false;
  }

  asset_source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  if (!asset_source || !ldk_asset_source_runtree_set(
                           asset_source, editor->project.run_root_path.buf))
  {
    s_editor_project_load_error(editor, project_file_path, "asset source",
        asset_source ? "failed to set project runtree" :
                       "asset source module is unavailable");
    goto fail;
  }

  if (!ldk_asset_source_registry_load(asset_source,
          editor->project.project_file_path.buf, true))
  {
    s_editor_project_load_error(editor, project_file_path, "asset registry",
        "invalid or unreadable [assets] section");
    goto fail;
  }

  /* Focusing another root clears mounts: select RunTree first. */
  ldki_editor_file_explorer_focus_runtree(editor);
  if (!s_project_import_packages_mount(editor))
  {
    s_editor_project_load_error(editor, project_file_path, "package imports",
        "failed to mount imported packages; see preceding error");
    goto fail;
  }
  ldki_editor_file_explorer_focus_runtree(editor);

  if (!ldk_engine_render_resolution_set(
          editor->project.project_resolution_width,
          editor->project.project_resolution_height))
  {
    char reason[160];
    snprintf(reason, sizeof(reason), "invalid render resolution %dx%d",
        editor->project.project_resolution_width,
        editor->project.project_resolution_height);
    s_editor_project_load_error(editor, project_file_path, "render settings",
        reason);
    goto fail;
  }

  if (!ldk_engine_presentation_filter_set(editor->project.presentation_filter))
  {
    s_editor_project_load_error(editor, project_file_path, "render settings",
        "invalid presentation filter");
    goto fail;
  }

  if (!ldk_engine_presentation_mode_set(editor->project.presentation_mode))
  {
    s_editor_project_load_error(editor, project_file_path, "render settings",
        "invalid presentation mode");
    goto fail;
  }

  if (!ldk_engine_shadow_settings_set(editor->project.shadow_map_resolution,
          editor->project.shadow_distance))
  {
    char reason[160];
    snprintf(reason, sizeof(reason),
        "invalid shadow settings (map resolution %u, distance %.3f)",
        editor->project.shadow_map_resolution,
        editor->project.shadow_distance);
    s_editor_project_load_error(editor, project_file_path, "shadow settings",
        reason);
    goto fail;
  }

  has_game_module = x_fs_path_is_file(&editor->project.game_dll_path);
  if (has_game_module)
  {
    if (!ldki_editor_project_game_module_load(editor))
    {
      s_editor_project_load_error(editor, project_file_path, "game module",
          "could not load/initialize game DLL; see preceding error");
      goto fail;
    }
  }
  else
  {
    /* Loading a project without a DLL is valid: queue an automatic build. */
    scene_manager = ldk_module_get(LDK_MODULE_SCENE_MANAGER);
    if (!scene_manager ||
        !ldk_scene_manager_configure_file(scene_manager,
            editor->project.project_file_path.buf, &scene_result))
    {
      s_editor_project_load_error(editor, project_file_path, "scene catalog",
          scene_manager ? scene_result.error :
                          "Scene Manager module is unavailable");
      goto fail;
    }
  }

  s_project_vsync_apply(editor);
  editor->editor_state = LDK_EDITOR_STATE_STOPED;
  ldki_editor_set_title(editor);

  if (!has_game_module &&
      !ldki_editor_project_build_request_with_continuation(editor,
          LDK_EDITOR_PROJECT_BUILD_CONTINUATION_LOAD_GAME_MODULE))
  {
    /* This is not a project load failure, but the DLL will not be built. */
    ldki_editor_log_error(editor,
        "Project loaded, but game DLL is missing and automatic build "
        "could not be queued.");
  }

  ldk_log_info("Project loaded: '%s'.\n", project_file_path);
  ldki_editor_last_project_path_update(editor);
  editor->restore_last_scene_pending = editor->last_scene_path.length != 0;
  if (has_game_module)
  {
    ldki_editor_last_scene_restore(editor);
  }
  ldki_editor_asset_registry_scan_start(editor);
  return true;

fail:
  if (!s_project_unload(editor))
  {
    s_editor_project_load_error(editor, project_file_path, "cleanup",
        "failed to unload project state after load error");
  }
  return false;
}

static bool s_project_switch(
    LDKEditorContext *editor, const char *project_file_path)
{
  XFSPath previous_project_file = {0};
  bool had_previous_project;

  if (editor == NULL || project_file_path == NULL || project_file_path[0] == 0)
  {
    s_editor_project_load_error(editor, project_file_path, "switch",
        "invalid editor or project path");
    return false;
  }

  had_previous_project = editor->project.loaded;
  if (had_previous_project)
  {
    previous_project_file = editor->project.project_file_path;
  }

  if (!s_project_unload(editor))
  {
    s_editor_project_load_error(editor, project_file_path, "switch",
        "could not unload currently open project");
    return false;
  }

  if (ldki_editor_project_load(editor, project_file_path))
  {
    return true;
  }

  if (had_previous_project && previous_project_file.length > 0)
  {
    ldk_log_warning("Failed to load project '%s'. Restoring '%s'.\n",
        project_file_path, previous_project_file.buf);

    if (!ldki_editor_project_load(editor, previous_project_file.buf))
    {
      ldk_log_error("Failed to restore previous project '%s'.\n",
          previous_project_file.buf);
    }
  }

  return false;
}

bool ldki_editor_project_settings_apply(
    LDKEditorContext *editor, const LDKProject *project)
{
  LDKProject updated;
  XFSPath output_directory = {0};
  bool build_config_changed;
  bool generator_changed;

  if (editor == NULL || project == NULL || !editor->project.loaded ||
      !project->loaded || editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      editor->project_build.active ||
      editor->pending_project_action.type != LDK_EDITOR_PROJECT_ACTION_NONE ||
      strcmp(editor->project.project_file_path.buf,
          project->project_file_path.buf) != 0)
  {
    return false;
  }

  updated = *project;
  build_config_changed = strcmp(editor->project.build_config.buf,
                             updated.build_config.buf) != 0;
  generator_changed = strcmp(editor->project.cmake_generator.buf,
                          updated.cmake_generator.buf) != 0 ||
                      strcmp(editor->project.cmake_arch.buf,
                          updated.cmake_arch.buf) != 0;

  /* Saving settings must not recursively erase the workspace. The next
   * configure checks its actual CMake cache (including launcher builds). */
  if (!ldk_project_save(&updated))
  {
    return false;
  }

  editor->project = updated;
  ldk_log_info("Project saved: '%s'.\n",
      editor->project.project_file_path.buf);
  if (generator_changed)
    ldk_log_info("CMake generator/platform updated. The next build will "
        "reconfigure incompatible CMake caches.\n");

  if (!ldk_engine_render_resolution_set(
          editor->project.project_resolution_width,
          editor->project.project_resolution_height))
  {
    ldki_editor_log_warning(
        editor, "Project saved, but target resolution could not be applied.");
  }
  if (!ldk_engine_presentation_filter_set(editor->project.presentation_filter))
  {
    ldki_editor_log_warning(editor,
        "Project saved, but presentation filter could not be applied.");
  }
  if (!ldk_engine_presentation_mode_set(editor->project.presentation_mode))
  {
    ldki_editor_log_warning(editor,
        "Project saved, but presentation mode could not be applied.");
  }

  s_project_vsync_apply(editor);

  if (!build_config_changed)
  {
    return true;
  }

  ldki_editor_project_game_module_watch_close();
  if (x_fs_path_dirname(
          &editor->project.game_dll_path, &output_directory) != 0)
  {
    x_fs_directory_create_recursive(output_directory.buf);
  }

  if (x_fs_path_is_file(&editor->project.game_dll_path))
  {
    if (!ldki_editor_project_game_module_refresh(editor))
    {
      ldki_editor_log_error(editor,
          "Project settings were saved, but the selected game module could "
          "not be loaded.");
    }
  }
  else if (ldk_game_get() != NULL)
  {
    ldki_editor_project_game_module_watch_open(editor);
  }

  return true;
}

bool ldki_editor_project_clean_build_request(LDKEditorContext *editor)
{
  if (editor == NULL || !editor->project.loaded ||
      editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      editor->project_build.active ||
      editor->pending_project_action.type != LDK_EDITOR_PROJECT_ACTION_NONE)
  {
    return false;
  }

  editor->pending_project_action = (LDKEditorProjectAction){0};
  editor->pending_project_action.type = LDK_EDITOR_PROJECT_ACTION_CLEAN;
  return true;
}

static void s_editor_project_build_completion_handle(
    LDKEditorContext *editor, const LDKEditorProjectBuildResult *result)
{
  if (result->action_type == LDK_EDITOR_PROJECT_ACTION_NONE)
  {
    return;
  }

  if (result->action_type == LDK_EDITOR_PROJECT_ACTION_SCRIPT_CODEGEN)
  {
    if (result->status == LDK_EDITOR_JOB_STATUS_DONE)
      ldki_editor_schematics_generated_c_open(editor,
          &result->script_output_directory, &result->script_source_path);
    else if (result->status == LDK_EDITOR_JOB_STATUS_CANCELLED)
      ldki_editor_log_warning(editor, "Script C generation cancelled.");
    else
      ldki_editor_log_error(editor, "Script C generation failed.");
    return;
  }

  if (result->action_type == LDK_EDITOR_PROJECT_ACTION_CLEAN &&
      ldk_game_get() != NULL)
  {
    ldki_editor_project_game_module_watch_open(editor);
  }

  if (result->status == LDK_EDITOR_JOB_STATUS_CANCELLED)
  {
    if (result->action_type == LDK_EDITOR_PROJECT_ACTION_CREATE)
    {
      ldki_editor_log_warning(editor,
          "Project creation cancelled. Generated files were left on disk.");
    }
    else if (result->action_type == LDK_EDITOR_PROJECT_ACTION_CLEAN)
    {
      ldki_editor_log_warning(editor, "Project clean cancelled.");
    }
    else
    {
      ldki_editor_log_warning(editor, "Project build cancelled.");
    }
    return;
  }

  if (result->status == LDK_EDITOR_JOB_STATUS_FAILED)
  {
    if (result->action_type == LDK_EDITOR_PROJECT_ACTION_CREATE)
    {
      ldki_editor_log_error(editor,
          "[Project Creation v3] Creation failed during an asynchronous build stage. See the preceding ERROR diagnostics and build log path.");
      ldki_editor_console_update(editor);
      ldk_os_dialog_show_error(editor->window, "Failed to create project",
          "[Project Creation v3] A project creation stage failed. See the editor console for the failed stage and its log file.");
    }
    else if (result->action_type == LDK_EDITOR_PROJECT_ACTION_RELEASE)
    {
      ldki_editor_log_error(editor, "Project release build failed.");
    }
    else if (result->action_type == LDK_EDITOR_PROJECT_ACTION_PACKAGE)
    {
      ldki_editor_log_error(editor, "Package build failed.");
    }
    else if (result->action_type == LDK_EDITOR_PROJECT_ACTION_CLEAN)
    {
      ldki_editor_log_error(editor, "Project clean failed.");
    }
    else
    {
      ldki_editor_log_error(editor, "Project build failed.");
    }
    return;
  }

  if (result->action_type == LDK_EDITOR_PROJECT_ACTION_CREATE)
  {
    if (!ldki_editor_scene_discard_confirm(editor))
    {
      return;
    }
    ldki_editor_log_info(editor,
        "Project files generated successfully. Loading the new project into the editor.");
    if (!s_project_switch(editor, result->project_file_path.buf))
    {
      ldki_editor_log_error(editor,
          "Project files were generated, but switching the editor to the new project failed.");
      ldk_os_dialog_show_error(editor->window, "Failed to load project",
          result->project_file_path.buf);
      return;
    }

    XFSPath start_scene = {0};
    if (!x_fs_path(&start_scene, editor->project.run_root_path.buf,
            LDK_PROJECT_START_SCENE_PATH) ||
        !ldki_editor_scene_load(editor, &start_scene))
    {
      ldki_editor_log_error(editor,
          "Project was generated and loaded, but the initial scene could not be opened.");
      return;
    }
    ldki_editor_log_info(editor, "Project created.");
    ldki_editor_project_create_window_success(editor);
    return;
  }

  if (result->action_type == LDK_EDITOR_PROJECT_ACTION_RELEASE)
  {
    ldki_editor_log_info(editor, "Project release build completed.");
    return;
  }

  if (result->action_type == LDK_EDITOR_PROJECT_ACTION_PACKAGE)
  {
    ldki_editor_log_info(editor, "Package build completed.");
    return;
  }

  if (result->action_type == LDK_EDITOR_PROJECT_ACTION_CLEAN)
  {
    ldki_editor_log_info(editor, "Project clean completed.");
    return;
  }

  ldki_editor_log_info(editor, "Project build completed.");

  if (result->continuation == LDK_EDITOR_PROJECT_BUILD_CONTINUATION_NONE)
  {
    return;
  }

  if (!ldki_editor_project_game_module_refresh(editor))
  {
    ldki_editor_log_error(editor, "Failed to load the built game module.");
    return;
  }

  if (result->continuation == LDK_EDITOR_PROJECT_BUILD_CONTINUATION_PLAY &&
      !ldki_editor_state_enter_play(editor))
  {
    ldki_editor_log_error(editor, "Failed to enter Play mode after build.");
  }
}

bool ldki_editor_project_action_process(LDKEditorContext *editor)
{
  LDKEditorProjectAction action;
  bool result;

  if (editor == NULL)
  {
    return false;
  }

  if (editor->project_build.active)
  {
    LDKEditorProjectBuildResult completion = {0};
    result = ldki_editor_project_build_update(editor, &completion);
    s_editor_project_build_completion_handle(editor, &completion);
    return result;
  }

  if (editor->pending_project_action.type == LDK_EDITOR_PROJECT_ACTION_NONE)
  {
    return true;
  }

  action = editor->pending_project_action;
  editor->pending_project_action = (LDKEditorProjectAction){0};
  if (action.type == LDK_EDITOR_PROJECT_ACTION_CREATE)
  {
    ldki_editor_log_info(editor,
        "[Project Creation v3] Pipeline started: validating tools and preparing files.");
  }

  if (action.type == LDK_EDITOR_PROJECT_ACTION_OPEN)
  {
    if (!ldki_editor_scene_discard_confirm(editor))
    {
      return true;
    }
    result = s_project_switch(editor, action.project_file_path.buf);
    if (!result)
    {
      ldk_os_dialog_show_error(editor->window, "Failed to load project",
          action.project_file_path.buf);
    }
    return result;
  }

  if (action.type == LDK_EDITOR_PROJECT_ACTION_CREATE ||
      action.type == LDK_EDITOR_PROJECT_ACTION_BUILD ||
      action.type == LDK_EDITOR_PROJECT_ACTION_CLEAN ||
      action.type == LDK_EDITOR_PROJECT_ACTION_RELEASE ||
      action.type == LDK_EDITOR_PROJECT_ACTION_SCRIPT_CODEGEN)
  {
    result = ldki_editor_project_build_begin(editor, &action);
    if (!result && action.type == LDK_EDITOR_PROJECT_ACTION_CREATE)
    {
      ldki_editor_log_error(editor,
          "[Project Creation v3] Creation stopped before the build pipeline could start. See the preceding ERROR diagnostics.");
      ldki_editor_console_update(editor);
      ldk_os_dialog_show_error(editor->window, "Failed to create project",
          "[Project Creation v3] The creation pipeline could not start. See the editor console for the exact failed stage.");
    }
    else if (!result && action.type == LDK_EDITOR_PROJECT_ACTION_RELEASE)
    {
      ldki_editor_log_error(editor, "Project release build failed.");
    }
    else if (!result && action.type == LDK_EDITOR_PROJECT_ACTION_CLEAN)
    {
      ldki_editor_log_error(editor, "Project clean failed.");
    }
    else if (!result && action.type == LDK_EDITOR_PROJECT_ACTION_SCRIPT_CODEGEN)
    {
      ldki_editor_log_error(editor, "Script C generation failed.");
    }
    else if (!result)
    {
      ldki_editor_log_error(editor, "Project build failed.");
    }
    return result;
  }

  return false;
}

bool ldki_editor_project_open_request(
    LDKEditorContext *editor, const char *project_file_path)
{
  if (editor == NULL || project_file_path == NULL ||
      project_file_path[0] == 0 || editor->project_build.active ||
      editor->pending_project_action.type != LDK_EDITOR_PROJECT_ACTION_NONE)
  {
    return false;
  }

  editor->pending_project_action = (LDKEditorProjectAction){0};
  editor->pending_project_action.type = LDK_EDITOR_PROJECT_ACTION_OPEN;
  x_fs_path_set(
      &editor->pending_project_action.project_file_path, project_file_path);
  x_fs_path_normalize(&editor->pending_project_action.project_file_path);
  return true;
}

bool ldki_editor_project_build_request_with_continuation(
    LDKEditorContext *editor, LDKEditorProjectBuildContinuation continuation)
{
  if (editor == NULL || !editor->project.loaded ||
      editor->project_build.active ||
      editor->pending_project_action.type != LDK_EDITOR_PROJECT_ACTION_NONE)
  {
    return false;
  }

  editor->pending_project_action = (LDKEditorProjectAction){0};
  editor->pending_project_action.type = LDK_EDITOR_PROJECT_ACTION_BUILD;
  editor->pending_project_action.build_continuation = continuation;
  return true;
}

bool ldki_editor_project_script_codegen_request(LDKEditorContext *editor,
    const XFSPath *source_path, bool configure)
{
  if (editor == NULL || !editor->project.loaded || source_path == NULL ||
      source_path->length == 0 || editor->project_build.active ||
      editor->pending_project_action.type != LDK_EDITOR_PROJECT_ACTION_NONE)
  {
    return false;
  }

  editor->pending_project_action = (LDKEditorProjectAction){0};
  editor->pending_project_action.type = LDK_EDITOR_PROJECT_ACTION_SCRIPT_CODEGEN;
  editor->pending_project_action.script_source_path = *source_path;
  editor->pending_project_action.script_codegen_configure = configure;
  return true;
}

bool ldki_editor_project_build_request(LDKEditorContext *editor)
{
  LDKEditorProjectBuildContinuation continuation =
      ldk_game_get() == NULL
          ? LDK_EDITOR_PROJECT_BUILD_CONTINUATION_LOAD_GAME_MODULE
          : LDK_EDITOR_PROJECT_BUILD_CONTINUATION_NONE;
  return ldki_editor_project_build_request_with_continuation(editor, continuation);
}

bool ldki_editor_project_release_request(LDKEditorContext *editor)
{
  if (editor == NULL || !editor->project.loaded ||
      editor->project_build.active ||
      editor->pending_project_action.type != LDK_EDITOR_PROJECT_ACTION_NONE)
  {
    return false;
  }

  editor->pending_project_action = (LDKEditorProjectAction){0};
  editor->pending_project_action.type = LDK_EDITOR_PROJECT_ACTION_RELEASE;
  return true;
}

bool ldki_editor_show_open_project_dialog(
    LDKEditorContext *editor, XFSPath *project_path_out)
{
  XFSPath out = {0};

  if (editor == NULL)
  {
    return false;
  }

  if (!ldk_os_dialog_show_open_file(
          editor->window, "Open Project", "ldk Project\0*.ldk\0\0\0",
          &out))
  {
    return false;
  }

  x_fs_path_normalize(&out);

  if (!ldki_editor_project_open_request(editor, out.buf))
  {
    return false;
  }

  if (project_path_out)
  {
    *project_path_out = out;
  }

  return true;
}

bool ldki_editor_project_create_request(LDKEditorContext *editor,
    const char *project_name, const char *project_root_path,
    const char *cmake_generator, const char *cmake_arch)
{
  const char *effective_project_name;

  if (editor == NULL)
  {
    ldk_log_error("[Project Creation] Request rejected: editor context is NULL.\n");
    return false;
  }
  if (project_root_path == NULL || project_root_path[0] == 0)
  {
    ldki_editor_log_error(editor,
        "Project creation request rejected: project location is empty.");
    return false;
  }
  if (cmake_generator == NULL || cmake_generator[0] == 0)
  {
    ldki_editor_log_error(editor,
        "Project creation request rejected: no CMake generator was selected.");
    return false;
  }
  if (editor->project_build.active ||
      editor->pending_project_action.type != LDK_EDITOR_PROJECT_ACTION_NONE)
  {
    ldki_editor_log_error(editor,
        "Project creation request rejected: another project operation is active or queued.");
    return false;
  }

  effective_project_name =
      project_name != NULL && project_name[0] != 0 ? project_name : "Game";

  editor->pending_project_action = (LDKEditorProjectAction){0};
  editor->pending_project_action.type = LDK_EDITOR_PROJECT_ACTION_CREATE;
  x_smallstr_from_cstr(
      &editor->pending_project_action.project_name, effective_project_name);
  x_fs_path_set(
      &editor->pending_project_action.project_root_path, project_root_path);
  x_fs_path_normalize(&editor->pending_project_action.project_root_path);
  x_smallstr_from_cstr(
      &editor->pending_project_action.cmake_generator, cmake_generator);
  x_smallstr_from_cstr(&editor->pending_project_action.cmake_arch,
      cmake_arch != NULL ? cmake_arch : "");
  ldk_log_info("[Project Creation] Request queued. Name: '%s'; location: '%s'; generator: '%s'; architecture: '%s'.\n",
      editor->pending_project_action.project_name.buf,
      editor->pending_project_action.project_root_path.buf,
      editor->pending_project_action.cmake_generator.buf,
      editor->pending_project_action.cmake_arch.buf);
  ldki_editor_log_info(editor,
      "Project creation request queued. Waiting for the editor build pipeline.");
  return true;
}

bool ldk_editor_project_load(LDKEditor *editor, const char *project_path)
{
  return ldki_editor_project_open_request(
      (LDKEditorContext *)editor, project_path);
}
