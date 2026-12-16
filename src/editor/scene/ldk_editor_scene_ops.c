#include "ldk_editor_scene_ops.h"
#include "ldk_editor_scene_apply.h"
#include "../ldk_editor_internal.h"
#include "../ldk_editor_animation.h"
#include "../ldk_editor_console.h"
#include "../ldk_editor_settings.h"
#include "ldk_os.h"
#include <ldk_scene.h>
#include <ldk_game.h>
#include <component/ldk_mesh_source.h>
#include <system/ldk_terrain_system.h>
#include <system/ldk_grass_system.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scene_manager.h>
#include <stdio.h>
#include <string.h>
#include "../ldk_editor_asset_registry.h"

typedef struct LDKEditorSceneEntityList
{
  XArray *entities;
  bool ok;
} LDKEditorSceneEntityList;

static XFSPath s_editor_scene_runtree = {0};

static void s_editor_scene_selection_clear(LDKEditorContext *editor)
{
  if (!editor)
  {
    return;
  }

  editor->selected_entity = x_handle_null();
  editor->selected_system_id = 0;
  editor->selected_script = (LDKAssetPath){0};
  if (editor->hierarchy_expanded_entities != NULL)
  {
    x_array_clear(editor->hierarchy_expanded_entities);
  }
}

static bool s_editor_scene_entity_collect(LDKEntity entity, void *user)
{
  LDKEditorSceneEntityList *list = (LDKEditorSceneEntityList *)user;

  if (!list || !list->ok || !list->entities)
  {
    return false;
  }

  if (x_array_add(list->entities, &entity) != XARRAY_OK)
  {
    list->ok = false;
    return false;
  }

  return true;
}

bool ldki_editor_scene_ecs_clear(void)
{
  LDKEditorSceneEntityList list = {0};

  list.entities = x_array_create(sizeof(LDKEntity), 64);
  list.ok = list.entities != NULL;

  if (!list.ok)
  {
    return false;
  }

  if (!ldk_ecs_entity_foreach(s_editor_scene_entity_collect, &list) || !list.ok)
  {
    x_array_destroy(list.entities);
    return false;
  }

  for (u32 i = 0; i < x_array_count(list.entities); ++i)
  {
    LDKEntity *entity = x_array_get(list.entities, i);
    if (entity != NULL)
    {
      ldk_ecs_entity_destroy(*entity);
    }
  }

  x_array_destroy(list.entities);

  /* The editor reloads a scene into the same ECS registries. Group
   * definitions remain registered, but membership must start empty. */
  if (!ldk_ecs_grouping_runtime_reset())
  {
    return false;
  }

  return true;
}

void ldki_editor_scene_state_sync(LDKEditorContext *editor)
{
  XFSPath runtree = {0};

  if (!editor)
  {
    return;
  }

  if (!editor->project.loaded)
  {
    ldki_editor_scene_play_apply_discard(editor);
    memset(&editor->current_scene_path, 0, sizeof(editor->current_scene_path));
    memset(&s_editor_scene_runtree, 0, sizeof(s_editor_scene_runtree));
    ldk_scene_systems_clear(&editor->current_scene_systems);
    return;
  }

  x_fs_path_set(&runtree, editor->project.run_root_path.buf);
  x_fs_path_normalize(&runtree);

  if (s_editor_scene_runtree.length == 0 ||
      x_fs_path_compare(&s_editor_scene_runtree, &runtree) != 0)
  {
    ldki_editor_scene_play_apply_discard(editor);
    s_editor_scene_runtree = runtree;
    memset(&editor->current_scene_path, 0, sizeof(editor->current_scene_path));
    ldk_scene_systems_clear(&editor->current_scene_systems);
    s_editor_scene_selection_clear(editor);
  }
}

bool ldki_editor_scene_path_is_scene(const XFSPath *path)
{
  const char *text;
  size_t length;
  const char *extension = ".scene";
  size_t extension_length = strlen(extension);

  if (!path)
  {
    return false;
  }

  text = x_fs_path_cstr(path);
  if (!text)
  {
    return false;
  }

  length = strlen(text);
  return length >= extension_length &&
         strcmp(text + length - extension_length, extension) == 0;
}

static bool s_editor_scene_path_relative(
    LDKEditorContext *editor, const XFSPath *path, XFSPath *out_relative)
{
  XFSPath runtree = {0};
  XFSPath normalized = {0};
  const char *relative;

  if (!editor || !editor->project.loaded || !path || !out_relative)
  {
    return false;
  }

  x_fs_path_set(&runtree, editor->project.run_root_path.buf);
  x_fs_path_normalize(&runtree);
  normalized = *path;
  x_fs_path_normalize(&normalized);

  memset(out_relative, 0, sizeof(*out_relative));
  if (!x_fs_path_common_prefix(
          x_fs_path_cstr(&runtree), x_fs_path_cstr(&normalized), out_relative))
  {
    return false;
  }

  relative = x_fs_path_cstr(out_relative);
  if (!relative || relative[0] == 0 || strcmp(relative, ".") == 0 ||
      x_fs_path_is_absolute(out_relative))
  {
    memset(out_relative, 0, sizeof(*out_relative));
    return false;
  }

  return true;
}

static bool s_editor_scene_full_path(
    LDKEditorContext *editor, const XFSPath *relative, XFSPath *out_path)
{
  if (!editor || !editor->project.loaded || !relative || !out_path ||
      relative->length == 0 || x_fs_path_is_absolute(relative))
  {
    return false;
  }

  x_fs_path(
      out_path, editor->project.run_root_path.buf, x_fs_path_cstr(relative));
  x_fs_path_normalize(out_path);
  return true;
}

bool ldki_editor_scene_clear(LDKEditorContext *editor)
{
  if (!editor)
  {
    ldk_log_error("[Scene] Cannot clear scene: NULL editor.\n");
    return false;
  }
  if (editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      ldk_game_instance_is_started() || ldk_game_instance_is_updating())
  {
    ldki_editor_log_error(editor,
        "Cannot clear scene while editor or game is running/updating.");
    return false;
  }

  /* Editor preview render caches refer to the current scene entities. */
  ldk_terrain_system_editor_clear();
  ldk_grass_system_editor_clear();

  /* Restore editor-only preview poses before the scene is replaced. */
  ldki_editor_animation_scene_reset();

  if (!ldki_editor_scene_ecs_clear())
  {
    ldki_editor_log_error(editor, "Failed to clear the current scene.");
    return false;
  }

  LDKSceneManager *manager = ldk_module_get(LDK_MODULE_SCENE_MANAGER);
  if (!manager || !ldk_scene_manager_current_reset(manager))
  {
    ldki_editor_log_error(editor, manager
        ? "Failed to reset Scene Manager state after clearing ECS."
        : "Failed to reset Scene Manager: module unavailable.");
    return false;
  }

  ldk_editor_undo_clear(&editor->undo);
  editor->scene_undo_position_seen = 0;
  ldki_editor_scene_dirty_set(editor, false);
  ldk_scene_systems_clear(&editor->current_scene_systems);
  s_editor_scene_selection_clear(editor);
  memset(&editor->current_scene_path, 0, sizeof(editor->current_scene_path));
  return true;
}

static void s_editor_scene_load_error(LDKEditorContext *editor,
    const XFSPath *path, const char *stage, const char *reason)
{
  char message[512];
  snprintf(message, sizeof(message),
      "Scene load failed (%s) for '%s': %s", stage,
      path ? x_fs_path_cstr(path) : "<null>",
      reason && reason[0] ? reason : "unknown error");
  if (editor)
  {
    ldki_editor_log_error(editor, message);
  }
  else
  {
    ldk_log_error("%s\n", message);
  }
}

bool ldki_editor_scene_load(LDKEditorContext *editor, const XFSPath *path)
{
  LDKSceneResult result = {0};
  LDKSceneSystems systems = {0};
  XFSPath relative = {0};

  if (!editor)
  {
    s_editor_scene_load_error(NULL, path, "validation", "NULL editor");
    return false;
  }
  ldki_editor_scene_state_sync(editor);

  if (editor->editor_state != LDK_EDITOR_STATE_STOPED)
  {
    s_editor_scene_load_error(editor, path, "validation",
        "editor must be stopped");
    return false;
  }
  if (!path || !ldki_editor_scene_path_is_scene(path))
  {
    s_editor_scene_load_error(editor, path, "validation",
        "missing path or extension is not .scene");
    return false;
  }
  if (!editor->project.loaded)
  {
    s_editor_scene_load_error(editor, path, "validation",
        "no project loaded");
    return false;
  }
  if (!s_editor_scene_path_relative(editor, path, &relative))
  {
    s_editor_scene_load_error(editor, path, "validation",
        "scene is outside the project runtree or path is invalid");
    return false;
  }

  /* Preflight the target scene before destroying the current scene. */
  if (!ldk_scene_systems_load_tml_file(x_fs_path_cstr(path), &systems, &result))
  {
    s_editor_scene_load_error(editor, path, "systems preflight", result.error);
    ldk_scene_systems_clear(&systems);
    return false;
  }

  if (!editor->scene_load_internal &&
      !ldki_editor_scene_discard_confirm(editor))
  {
    ldk_scene_systems_clear(&systems);
    return false;
  }

  if (!ldki_editor_scene_clear(editor))
  {
    s_editor_scene_load_error(editor, path, "clear previous scene",
        "ECS or Scene Manager could not be reset; see preceding error");
    ldk_scene_systems_clear(&systems);
    return false;
  }

  if (!ldk_scene_load_tml_file_with_systems(
          x_fs_path_cstr(path), &systems, &result))
  {
    if (!ldki_editor_scene_ecs_clear())
    {
      s_editor_scene_load_error(editor, path, "cleanup",
          "failed to remove partially loaded entities");
    }
    ldk_scene_systems_clear(&systems);
    s_editor_scene_load_error(editor, path, "deserialize", result.error);
    return false;
  }

  editor->current_scene_systems = systems;
  editor->current_scene_path = relative;
  editor->restore_last_scene_pending = false;
  ldki_editor_last_scene_path_update(editor);
  ldk_log_info("Scene loaded: '%s'.\n", x_fs_path_cstr(path));
  return true;
}

bool ldki_editor_scene_save(LDKEditorContext *editor)
{
  LDKSceneResult result;
  XFSPath path = {0};

  ldki_editor_scene_state_sync(editor);

  if (!editor || editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      editor->current_scene_path.length == 0 ||
      !s_editor_scene_full_path(editor, &editor->current_scene_path, &path))
  {
    return false;
  }

  if (!ldk_scene_systems_save_tml_file(x_fs_path_cstr(&path),
          &editor->current_scene_systems, &result))
  {
    ldk_log_error("Failed to save scene '%s': %s\n",
        x_fs_path_cstr(&path), result.error);
    return false;
  }

  ldk_editor_undo_clear(&editor->undo);
  editor->scene_undo_position_seen = 0;
  ldki_editor_scene_dirty_set(editor, false);
  ldk_log_info("Scene saved: '%s'.\n", x_fs_path_cstr(&path));
  return true;
}

bool ldki_editor_scene_new_at_path(
    LDKEditorContext *editor, const XFSPath *path)
{
  LDKSceneResult result;
  XFSPath normalized = {0};
  XFSPath relative = {0};

  ldki_editor_scene_state_sync(editor);

  if (!editor || !path || !editor->project.loaded ||
      editor->editor_state != LDK_EDITOR_STATE_STOPED)
  {
    return false;
  }

  normalized = *path;
  x_fs_path_normalize(&normalized);
  x_fs_path_change_extension(&normalized, ".scene");

  if (!s_editor_scene_path_relative(editor, &normalized, &relative))
  {
    ldk_os_dialog_show_error(editor->window, "Invalid scene path",
        "Scene files must be saved inside the project runtree.");
    return false;
  }

  if (!ldki_editor_scene_discard_confirm(editor))
  {
    return false;
  }

  if (!ldki_editor_scene_clear(editor))
  {
    return false;
  }

  if (!ldk_scene_systems_save_tml_file(x_fs_path_cstr(&normalized),
          &editor->current_scene_systems, &result))
  {
    ldki_editor_log_error(editor, result.error);
    return false;
  }

  editor->current_scene_path = relative;
  editor->restore_last_scene_pending = false;
  ldki_editor_last_scene_path_update(editor);
  ldki_editor_log_info(editor, "Scene created.");
  return true;
}

bool ldki_editor_scene_new(LDKEditorContext *editor)
{
  XFSPath path = {0};

  if (!editor || !editor->project.loaded ||
      editor->editor_state != LDK_EDITOR_STATE_STOPED)
  {
    return false;
  }

  if (!ldk_os_dialog_show_save_file(
          editor->window, "New Scene", "*.scene", &path))
  {
    return false;
  }

  return ldki_editor_scene_new_at_path(editor, &path);
}

bool ldki_editor_scene_entities_can_edit(const LDKEditorContext *editor)
{
  if (!editor || !editor->project.loaded || ldk_game_instance_is_updating())
  {
    return false;
  }

  if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
  {
    return editor->current_scene_path.length != 0;
  }

  return ldk_game_instance_is_started();
}

bool ldki_editor_scene_add_primitive(
    LDKEditorContext *editor, LDKMeshPrimitive primitive, const char *name)
{
  LDKAssetManager *asset_manager;
  LDKAssetMesh asset;
  LDKEntity entity;
  LDKMeshSource *mesh_source;

  ldki_editor_scene_state_sync(editor);

  if (!ldki_editor_scene_entities_can_edit(editor))
  {
    return false;
  }

  asset_manager = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  if (!asset_manager)
  {
    return false;
  }

  asset = ldk_mesh_primitive_asset_get(asset_manager, primitive);
  if (x_handle_is_null(asset.h))
  {
    return false;
  }

  entity = ldk_ecs_entity_create();
  if (x_handle_is_null(entity))
  {
    return false;
  }

  if (name && name[0] != 0)
  {
    ldk_ecs_entity_name_set(entity, name);
  }

  mesh_source = (LDKMeshSource *)ldk_ecs_component_add(
      entity, LDK_COMPONENT_TYPE_MESH_SOURCE, NULL);
  if (!mesh_source || !ldk_mesh_source_set_data(mesh_source, asset))
  {
    ldk_ecs_entity_destroy(entity);
    return false;
  }

  editor->selected_entity = entity;
  editor->selected_system_id = 0;
  editor->scene_properties_selected = false;
  if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
  {
    ldki_editor_scene_dirty_set(editor, true);
  }
  return true;
}

bool ldki_editor_scene_is_dirty(const LDKEditorContext *editor)
{
  return editor && (editor->scene_dirty || editor->undo.position > 0);
}

void ldki_editor_set_title(LDKEditorContext *editor)
{
  XSmallstr title;
  x_smallstr_format(&title, "LDK Engine v%d.%d.%d - %s", LDK_VERSION_MAJOR,
      LDK_VERSION_MINOR, LDK_VERSION_PATCH,
      editor->project.loaded ? editor->project.name.buf : "<NO PROJECT>");
  if (ldki_editor_scene_is_dirty(editor))
  {
    x_smallstr_append_cstr(&title, " *");
  }
  ldk_os_window_title_set(editor->window, title.buf);
}

/* Track changes not represented by undo; the history tracks the rest. */
void ldki_editor_scene_dirty_set(LDKEditorContext *editor, bool dirty)
{
  if (!editor)
  {
    return;
  }
  const bool was_dirty = ldki_editor_scene_is_dirty(editor);
  if (dirty) ldki_editor_asset_registry_invalidate(editor);
  editor->scene_dirty = dirty;
  /* Brush samples may call this every frame. Refresh unconditionally when
   * clearing dirty state because the undo history may already be cleared. */
  if (!dirty || was_dirty != ldki_editor_scene_is_dirty(editor))
    ldki_editor_set_title(editor);
}

bool ldki_editor_scene_discard_confirm(LDKEditorContext *editor)
{
  if (!ldki_editor_scene_is_dirty(editor))
  {
    return true;
  }
  return ldk_os_dialog_show_ok_cancel(editor->window,
      "Unsaved scene changes",
      "You have unsaved changes in the scene. Click OK to proceed and "
      "discard these changes, or Cancel to return to editing.");
}

/* Restore the editor scene only when the game module has registered its
 * components. Missing or damaged scenes do not prevent the project opening. */
void ldki_editor_last_scene_restore(LDKEditorContext *editor)
{
  XFSPath path = {0};

  if (!editor || !editor->restore_last_scene_pending ||
      !editor->project.loaded || ldk_game_get() == NULL)
  {
    return;
  }

  editor->restore_last_scene_pending = false;
  if (!editor->last_scene_path.length ||
      editor->current_scene_path.length != 0)
  {
    return;
  }

  x_fs_path(&path, editor->project.run_root_path.buf,
      editor->last_scene_path.buf);
  x_fs_path_normalize(&path);
  if (!x_fs_path_is_file(&path))
  {
    char message[512];
    snprintf(message, sizeof(message),
        "Last scene '%s' is missing; opening project without a scene.",
        editor->last_scene_path.buf);
    ldki_editor_log_warning(editor, message);
    memset(&editor->last_scene_path, 0, sizeof(editor->last_scene_path));
    if (!ldki_editor_last_project_path_write(editor, &editor->last_project_path))
    {
      ldk_log_warning("Failed to clear missing last scene.\n");
    }
    return;
  }

  if (!ldki_editor_scene_load(editor, &path))
  {
    ldki_editor_log_warning(editor,
        "Could not restore the last scene; project remains open.");
  }
}

LDKSceneSystems *ldki_editor_scene_systems_current(
    LDKEditorContext *editor)
{
  LDKSceneManager *manager;

  if (!editor)
  {
    return NULL;
  }

  if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
  {
    return &editor->current_scene_systems;
  }

  manager = ldk_module_get(LDK_MODULE_SCENE_MANAGER);
  if (!manager || !ldk_scene_manager_current(manager))
  {
    // Play Current Scene uses the editor's systems without a catalog scene.
    return &editor->current_scene_systems;
  }

  return &manager->current_systems;
}

bool ldki_editor_scene_system_index(
    const LDKSceneSystems *systems, u64 id, u32 *out_index)
{
  if (!systems || id == 0)
  {
    return false;
  }

  for (u32 i = 0; i < systems->count; ++i)
  {
    if (systems->ids[i] == id)
    {
      if (out_index)
      {
        *out_index = i;
      }
      return true;
    }
  }

  return false;
}

const LDKSystemMeta *ldki_editor_scene_system_meta(
    LDKGame *game, u64 id)
{
  if (!game || !game->system_metadata_count || !game->system_metadata_get)
  {
    return NULL;
  }

  u32 count = game->system_metadata_count();
  for (u32 i = 0; i < count; ++i)
  {
    const LDKSystemMeta *meta = game->system_metadata_get(i);
    if (meta && meta->id == id)
    {
      return meta;
    }
  }

  return NULL;
}
