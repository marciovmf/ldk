#include "ldk_editor_internal.h"
#include "ldk_editor_animation.h"
#include "ldk_editor_console.h"
#include "dock/ldk_editor_dock.h"
#include "ldk_editor_game_module.h"
#include "schematics/ldk_editor_schematics.h"
#include "ldk_editor_play.h"
#include "project/ldk_editor_project.h"
#include "ldk_editor_callbacks_internal.h"
#include "scene/ldk_editor_scene_ops.h"
#include "scene/ldk_editor_scene_apply.h"
#include <ldk_os.h>
#include <ldk_scene.h>
#include <ldk_script.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scene_manager.h>
#include <module/ldk_scenegraph.h>
#include <stdio.h>
#include <string.h>

static void s_editor_scene_missing_systems_report(
    LDKEditorContext *editor, const LDKSceneSystems *systems)
{
  LDKECS *ecs = ldk_module_get(LDK_MODULE_ECS);

  if (!editor || !ecs)
  {
    return;
  }

  for (u32 i = 0; i < systems->count; ++i)
  {
    u64 id = systems->ids[i];
    LDKSystemDesc desc = {0};

    if (!ldk_system_registry_find_by_id(&ecs->system, id, &desc))
    {
      char message[256];
      const char *name = "<unknown>";
      LDKGame *game = ldk_game_get();
      if (game && game->system_metadata_count && game->system_metadata_get)
      {
        for (u32 j = 0; j < game->system_metadata_count(); ++j)
        {
          const LDKSystemMeta *meta = game->system_metadata_get(j);
          if (meta && meta->id == id)
          {
            name = meta->name ? meta->name : name;
            break;
          }
        }
      }
      snprintf(message, sizeof(message),
          "Scene references system %s (0x%016llx), but the game did not "
          "register it. Skipping.",
          name, (unsigned long long)id);
      ldki_editor_log_error(editor, message);
    }
  }
}

/* Restore the direct editor scene after a session or failed start. */
static void s_editor_play_scene_restore(LDKEditorContext *editor)
{
  XFSPath path = {0};
  bool apply_pending = ldki_editor_scene_play_apply_available(editor);

  if (editor->current_scene_path.length)
  {
    x_fs_path(&path, editor->project.run_root_path.buf,
        editor->current_scene_path.buf);
    x_fs_path_normalize(&path);
    editor->scene_load_internal = true;
    bool loaded = ldki_editor_scene_load(editor, &path);
    editor->scene_load_internal = false;
    if (loaded)
    {
      if (apply_pending && !ldki_editor_scene_play_apply_restore(editor))
      {
        ldki_editor_log_error(
            editor, "Failed to apply Play changes to scene.");
      }
      else if (!apply_pending)
      {
        ldki_editor_scene_play_apply_discard(editor);
      }
      if (apply_pending)
      {
        ldki_editor_scene_dirty_set(editor, true);
      }
      return;
    }
  }

  ldki_editor_scene_play_apply_discard(editor);
  ldki_editor_scene_clear(editor);
}

void ldki_editor_play_busy_close(LDKEditorContext *editor)
{
  if (editor)
    editor->play_busy_updated = false;
  if (editor && editor->play_busy_dialog)
  {
    ldk_os_busy_dialog_close(editor->play_busy_dialog);
    editor->play_busy_dialog = NULL;
  }
}

/* TEMPORARY PLAY DIAGNOSTIC: remove after identifying scene reset. */
/** Enter PLAY using the currently loaded game module. */
bool ldki_editor_state_enter_play(LDKEditorContext *editor)
{
  LDKECS *ecs;

  if (!editor || !editor->project.loaded)
  {
    return false;
  }

  if (editor->editor_state == LDK_EDITOR_STATE_PAUSED)
  {
    if (!ldk_game_instance_resume())
    {
      return false;
    }

    editor->editor_state = LDK_EDITOR_STATE_PLAYING;
    ldki_editor_window_show(LDK_EDITOR_WINDOW_GAME);
    return true;
  }

  if (editor->editor_state == LDK_EDITOR_STATE_PLAYING)
  {
    return true;
  }

  if (editor->editor_state != LDK_EDITOR_STATE_STOPED)
  {
    return false;
  }

  if (!ldki_editor_scene_discard_confirm(editor))
  {
    return false;
  }

  ldki_editor_play_busy_close(editor);
  editor->play_busy_dialog = ldk_os_busy_dialog_open(
      "LDK Editor", "Starting game...");

  /* A preview never becomes the initial pose of the gameplay session,
   * and its entity handles must not survive a scene reload. */
  ldki_editor_animation_scene_reset();
  ecs = ldk_module_get(LDK_MODULE_ECS);
  if (!ecs || !ecs->system.is_started)
  {
    goto failed;
  }

  LDKSceneManager *manager = ldk_module_get(LDK_MODULE_SCENE_MANAGER);
  if (editor->project.play_current_scene)
  {
    if (editor->current_scene_path.length == 0)
    {
      ldki_editor_log_error(editor, "Open a scene before Play Current Scene.");
      goto failed;
    }
    if (!ldki_editor_scene_play_apply_begin(editor))
    {
      ldki_editor_log_error(
          editor, "Failed to capture the authoring scene before Play.");
      goto failed;
    }
    /* Keep the authoring scene's environment when detaching it from the
     * Scene Manager. The reset clears scene properties as well as catalog
     * state, but Play Current Scene must retain unsaved editor changes. */
    LDKSceneProperties scene_properties = *ldk_scene_properties_get();
    if (!ldk_scene_manager_current_reset(manager))
    {
      s_editor_play_scene_restore(editor);
      goto failed;
    }
    if (!ldk_scene_properties_set(&scene_properties))
    {
      ldki_editor_log_error(
          editor, "Failed to restore scene properties before Play.");
      s_editor_play_scene_restore(editor);
      goto failed;
    }
    s_editor_scene_missing_systems_report(
        editor, &editor->current_scene_systems);
    if (!ldk_scene_systems_start(&ecs->system, &editor->current_scene_systems))
    {
      ldk_scene_systems_stop_missing(&ecs->system, NULL);
      ldki_editor_log_error(editor, "Failed to initialize scene systems.");
      s_editor_play_scene_restore(editor);
      goto failed;
    }
  }
  else
  {
    LDKSceneResult result;
    ldki_editor_scene_play_apply_discard(editor);
    if (!ldk_scene_manager_load(manager, 0, &result))
    {
      ldki_editor_log_error(editor, result.error);
      /* A failed load may have cleared the ECS after its preflight. */
      s_editor_play_scene_restore(editor);
      goto failed;
    }
    s_editor_scene_missing_systems_report(editor, &manager->current_systems);
  }

  /* The selected scene is now known (current scene or catalog entry).
   * Require saved and compiled scripts for the selected scene. */
  ldk_script_play_scene_path_set(NULL);
  if (!ldki_editor_schematics_prepare_play(editor) ||
      !ldk_script_play_scene_path_set(editor->project.play_current_scene ?
          editor->current_scene_path.buf : NULL) || !ldk_game_instance_start())
  {
    ldk_script_play_scene_path_set(NULL);
    ldk_scene_systems_stop_missing(&ecs->system, NULL);
    s_editor_play_scene_restore(editor);
    goto failed;
  }

  editor->editor_state = LDK_EDITOR_STATE_PLAYING;
  ldki_editor_window_show(LDK_EDITOR_WINDOW_GAME);
  /* Keep the dialog until a game update and subsequent buffer swap. */
  return true;

failed:
  ldki_editor_play_busy_close(editor);
  return false;
}

bool ldki_editor_state_set_play(LDKEditorContext *editor)
{
  if (editor == NULL || !editor->project.loaded)
  {
    return false;
  }

  if (editor->editor_state == LDK_EDITOR_STATE_PAUSED ||
      editor->editor_state == LDK_EDITOR_STATE_PLAYING)
  {
    return ldki_editor_state_enter_play(editor);
  }

  if (editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      editor->project_build.active ||
      editor->pending_project_action.type != LDK_EDITOR_PROJECT_ACTION_NONE)
  {
    return false;
  }

  if (editor->project.build_on_play ||
      !x_fs_path_is_file(&editor->project.game_dll_path))
  {
    return ldki_editor_project_build_request_with_continuation(
        editor, LDK_EDITOR_PROJECT_BUILD_CONTINUATION_PLAY);
  }

  if (ldk_game_get() == NULL && !ldki_editor_project_game_module_load(editor))
  {
    ldki_editor_log_error(editor, "Failed to load the game module.");
    return false;
  }

  if (ldk_script_editor_build_required(editor->project.run_root_path.buf))
  {
    return ldki_editor_project_build_request_with_continuation(
        editor, LDK_EDITOR_PROJECT_BUILD_CONTINUATION_PLAY);
  }

  return ldki_editor_state_enter_play(editor);
}

void ldki_editor_state_set_stop(LDKEditorContext *editor)
{
  bool restore_scene;

  if (!editor)
  {
    return;
  }

  ldki_editor_play_busy_close(editor);

  if (editor->editor_state == LDK_EDITOR_STATE_STOPED &&
      !ldk_game_instance_is_started())
  {
    return;
  }

  restore_scene = editor->project.loaded &&
                  editor->current_scene_path.length != 0;
  if (!ldk_game_instance_stop())
  {
    ldki_editor_log_error(editor, "Failed to stop the game session.");
    return;
  }

  editor->editor_state = LDK_EDITOR_STATE_STOPED;

  if (restore_scene)
  {
    s_editor_play_scene_restore(editor);
  }
  else
  {
    ldki_editor_scene_play_apply_discard(editor);
    ldki_editor_scene_clear(editor);
  }
}

static void s_editor_state_set_pause(LDKEditorContext *editor)
{
  if (!editor || editor->editor_state != LDK_EDITOR_STATE_PLAYING)
  {
    return;
  }

  if (ldk_game_instance_pause())
  {
    editor->editor_state = LDK_EDITOR_STATE_PAUSED;
    ldki_editor_play_busy_close(editor);
  }
}

static void s_editor_state_set_step(LDKEditorContext *editor)
{
  if (!editor || editor->editor_state != LDK_EDITOR_STATE_PAUSED)
  {
    return;
  }

  if (ldk_game_instance_step())
  {
    editor->editor_state = LDK_EDITOR_STATE_STEPPING;
  }
}

void ldk_editor_state_set_play(LDKEditor *editor)
{
  ldki_editor_state_set_play((LDKEditorContext *)editor);
}

void ldk_editor_state_set_stop(LDKEditor *editor)
{
  ldki_editor_state_set_stop((LDKEditorContext *)editor);
}

void ldk_editor_state_set_pause(LDKEditor *editor)
{
  s_editor_state_set_pause((LDKEditorContext *)editor);
}

void ldk_editor_state_play_one_frame(LDKEditor *editor)
{
  s_editor_state_set_step((LDKEditorContext *)editor);
}
