#include "ldk_editor_internal.h"
#include "ldk_editor_camera.h"
#include "dock/ldk_editor_dock.h"
#include "ldk_editor_entity_ops.h"
#include "file_explorer/ldk_editor_file_explorer.h"
#include "ldk_editor_hierarchy_viewer.h"
#include "ldk_editor_input.h"
#include "ldk_editor_play.h"
#include "project/ldk_editor_project.h"
#include "scene/ldk_editor_scene_ops.h"
#include <ldk_os.h>
#include <module/ldk_ecs.h>
#include <math.h>
#include <string.h>

float ldki_editor_ui_scale_validated(float scale)
{
  return isfinite(scale) && scale >= 0.5f ? fminf(scale, 2.0f) : 1.0f;
}

float ldki_editor_ui_scale_get(const LDKEditorContext *editor)
{
  return ldki_editor_ui_scale_validated(editor->ui_session_scale > 0.0f
      ? editor->ui_session_scale : editor->editor_ui_scale);
}

static bool s_editor_scale_shortcut(const LDKEditorContext *editor)
{
  LDKKeyboardState keyboard;
  if (ldk_input_mouse_capture_is_active() ||
      (editor->exclusive_mode && editor->editor_state == LDK_EDITOR_STATE_PLAYING))
    return false;
  ldk_os_keyboard_state_get(&keyboard);
  return ldk_os_keyboard_key_is_pressed(&keyboard, LDK_KEYCODE_CONTROL);
}

void ldki_editor_ui_scale_update(LDKEditorContext *editor)
{
  LDKMouseState mouse;
  if (!s_editor_scale_shortcut(editor))
    return;
  ldk_os_mouse_state_get(&mouse);
  if (mouse.wheel_delta != 0)
  {
    float scale = ldki_editor_ui_scale_get(editor) +
        0.1f * ((float)mouse.wheel_delta / 120.0f);
    editor->ui_session_scale = fmaxf(0.5f, fminf(2.0f, scale));
  }
}

void ldki_editor_mouse_state_get(
    const LDKEditorContext *editor, LDKMouseState *out_state)
{
  float scale;

  if (out_state == NULL)
  {
    return;
  }

  ldk_os_mouse_state_get(out_state);
  if (ldk_input_mouse_capture_is_active())
  {
    out_state->cursor = (LDKPoint){-1, -1};
    out_state->cursor_relative = (LDKPoint){0, 0};
    out_state->wheel_delta = 0;
    memset(out_state->button, 0, sizeof(out_state->button));
    return;
  }
  if (editor != NULL && out_state->wheel_delta != 0 &&
      s_editor_scale_shortcut(editor))
    out_state->wheel_delta = 0;

  scale = editor != NULL
              ? ldki_editor_ui_scale_validated(editor->ui_frame_scale)
              : 1.0f;

  if (scale == 1.0f)
  {
    return;
  }

  out_state->cursor.x = (i32)lroundf((float)out_state->cursor.x / scale);
  out_state->cursor.y = (i32)lroundf((float)out_state->cursor.y / scale);
  out_state->cursor_relative.x =
      (i32)lroundf((float)out_state->cursor_relative.x / scale);
  out_state->cursor_relative.y =
      (i32)lroundf((float)out_state->cursor_relative.y / scale);
}

bool ldki_editor_event_keyboard(const LDKEvent *event, void *state)
{
  LDKEditorContext *editor = (LDKEditorContext *)state;
  if (ldk_input_mouse_capture_is_active() ||
      (editor->exclusive_mode &&
       editor->editor_state == LDK_EDITOR_STATE_PLAYING))
  {
    if (event->keyboard_event.type == LDK_KEYBOARD_EVENT_KEY_DOWN &&
        event->keyboard_event.ctrl_is_down &&
        event->keyboard_event.keyCode == LDK_KEYCODE_P)
    {
      ldk_editor_state_set_stop(editor);
      return true;
    }
    return false;
  }
  if (ldk_input_game_ui_has_text_focus() && ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_GAME))
  {
    if (event->keyboard_event.type == LDK_KEYBOARD_EVENT_KEY_DOWN &&
        event->keyboard_event.ctrl_is_down && event->keyboard_event.keyCode == LDK_KEYCODE_P)
    {
      ldk_editor_state_set_stop(editor);
      return true;
    }
    return false;
  }
  if (event->keyboard_event.type == LDK_KEYBOARD_EVENT_KEY_DOWN &&
      event->keyboard_event.ctrl_is_down &&
      !event->keyboard_event.shift_is_down &&
      !event->keyboard_event.alt_is_down &&
      event->keyboard_event.keyCode == LDK_KEYCODE_0)
  {
    /* Clear the session override without changing the saved UI scale. */
    editor->ui_session_scale = 0.0f;
    return true;
  }
  if (ldki_editor_dock_switcher_key(editor, &event->keyboard_event))
  {
    ldki_editor_camera_navigation_stop(editor);
    return true;
  }
  if (event->keyboard_event.type == LDK_KEYBOARD_EVENT_KEY_DOWN)
  {
    bool entity_window_focused =
        ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_HIERARCHY) ||
        ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_SCENE);
    bool explorer_focused = ldki_editor_window_is_focused(
        editor, LDK_EDITOR_WINDOW_PROJECT_EXPLORER);
    bool undo_window_focused =
        ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_INSPECTOR) ||
        ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_HIERARCHY) ||
        ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_SCENE) ||
        ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_GAME) ||
        /* Terrain strokes handle mouse input directly in the Scene viewport.
         * That interaction need not transfer keyboard focus to the dock. */
        (editor->terrain_editor.enabled && editor->terrain_editor.loaded);
    bool text_editing = editor->ui.input_box_id != 0 &&
        editor->ui.focused_id == editor->ui.input_box_id;

    if (text_editing)
    {
      return false;
    }

    if (ldki_editor_camera_navigation_has_focus(editor) &&
        !event->keyboard_event.ctrl_is_down &&
        !event->keyboard_event.shift_is_down &&
        !event->keyboard_event.alt_is_down)
    {
      if (event->keyboard_event.keyCode == LDK_KEYCODE_TAB)
      {
        editor->camera_navigation_tab_consumed = true;
        if (!editor->gizmo.dragging && !editor->terrain_editor.stroke_active)
        {
          if (editor->camera_navigation_enabled)
          {
            ldki_editor_camera_navigation_stop(editor);
          }
          else
          {
            editor->camera_navigation_enabled = true;
          }
        }
        return true;
      }

      if (editor->camera_navigation_enabled)
      {
        switch (event->keyboard_event.keyCode)
        {
        case LDK_KEYCODE_W:
        case LDK_KEYCODE_S:
        case LDK_KEYCODE_A:
        case LDK_KEYCODE_D:
        case LDK_KEYCODE_Q:
        case LDK_KEYCODE_E:
        case LDK_KEYCODE_R:
        case LDK_KEYCODE_F:
        case LDK_KEYCODE_DELETE:
          return true;
        case LDK_KEYCODE_ESCAPE:
          ldki_editor_camera_navigation_stop(editor);
          return true;
        default:
          break;
        }
      }
    }

    if (undo_window_focused &&
        editor->editor_state == LDK_EDITOR_STATE_STOPED &&
        event->keyboard_event.ctrl_is_down &&
        !event->keyboard_event.alt_is_down &&
        event->keyboard_event.keyCode == LDK_KEYCODE_Z)
    {
      bool changed = event->keyboard_event.shift_is_down
          ? ldk_editor_undo_redo(&editor->undo)
          : ldk_editor_undo_undo(&editor->undo);
      if (changed)
      {
        ldki_editor_set_title(editor);
      }
      return true;
    }

    // Save is global, regardless of the focused editor window.
    if (event->keyboard_event.ctrl_is_down &&
        !event->keyboard_event.shift_is_down &&
        !event->keyboard_event.alt_is_down &&
        event->keyboard_event.keyCode == LDK_KEYCODE_S)
    {
      ldki_editor_scene_save(editor);
      return true;
    }

    if (event->keyboard_event.ctrl_is_down &&
        event->keyboard_event.shift_is_down)
    {
      // CTRL+SHIFT+P
      if (event->keyboard_event.keyCode == LDK_KEYCODE_P)
      {
        ldk_editor_state_set_stop(editor);
        return true;
      }

      // CTRL+SHIFT+N
      if (!event->keyboard_event.alt_is_down && entity_window_focused &&
          event->keyboard_event.keyCode == LDK_KEYCODE_N)
      {
        LDKECS *ecs = ldk_module_get(LDK_MODULE_ECS);
        ldki_editor_entity_add(editor, ecs);
        return true;
      }
    }
    else if (event->keyboard_event.ctrl_is_down)
    {
      // CTRL+D
      if (!event->keyboard_event.alt_is_down && entity_window_focused &&
          event->keyboard_event.keyCode == LDK_KEYCODE_D)
      {
        ldki_editor_selected_entity_duplicate(editor);
        return true;
      }

      // CTRL+P
      if (event->keyboard_event.keyCode == LDK_KEYCODE_P)
      {
        if (editor->editor_state == LDK_EDITOR_STATE_PLAYING)
        {
          ldk_editor_state_set_stop(editor);
        }
        else
        {
          ldki_editor_state_set_play(editor);
        }
        return true;
      }

      // CTRL+O
      if (event->keyboard_event.keyCode == LDK_KEYCODE_O)
      {
        ldki_editor_show_open_project_dialog(editor, NULL);
        return true;
      }
    }

    // File Explorer has its own selection and delete confirmation.
    if (explorer_focused && !event->keyboard_event.ctrl_is_down &&
        !event->keyboard_event.shift_is_down &&
        !event->keyboard_event.alt_is_down &&
        event->keyboard_event.keyCode == LDK_KEYCODE_DELETE)
    {
      ldki_editor_file_explorer_delete_selected(editor);
      return true;
    }

    // Entity shortcuts
    if (!event->keyboard_event.ctrl_is_down &&
        !event->keyboard_event.shift_is_down &&
        !event->keyboard_event.alt_is_down && entity_window_focused &&
        event->keyboard_event.keyCode == LDK_KEYCODE_DELETE)
    {
      LDKECS *ecs = ldk_module_get(LDK_MODULE_ECS);
      ldki_editor_selected_entity_remove(editor, ecs);
      return true;
    }

    // Scene Viewer Tools shortcuts
    if ((ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_SCENE) ||
         ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_HIERARCHY)) &&
        !event->keyboard_event.ctrl_is_down &&
        !event->keyboard_event.shift_is_down &&
        !event->keyboard_event.alt_is_down && !editor->gizmo.dragging &&
        !editor->camera_controller.panning &&
        !editor->camera_controller.orbiting)
    {
      if (event->keyboard_event.keyCode == LDK_KEYCODE_Q)
      {
        editor->gizmo.mode = LDK_EDITOR_GIZMO_MODE_PAN;
      }
      else if (event->keyboard_event.keyCode == LDK_KEYCODE_W)
      {
        editor->gizmo.mode =
            (LDKEditorGizmoMode)LDK_EDITOR_GIZMO_MODE_TRANSLATE;
      }
      else if (event->keyboard_event.keyCode == LDK_KEYCODE_E)
      {
        editor->gizmo.mode =
            (LDKEditorGizmoMode)LDK_EDITOR_GIZMO_MODE_ROTATE;
      }
      else if (event->keyboard_event.keyCode == LDK_KEYCODE_R)
      {
        editor->gizmo.mode =
            (LDKEditorGizmoMode)LDK_EDITOR_GIZMO_MODE_SCALE;
      }
      else if (event->keyboard_event.keyCode == LDK_KEYCODE_F)
      {
        ldki_editor_camera_focus_selected(editor);
        return true;
      }
    }
  }
  return false;
}

bool ldki_editor_event_text(const LDKEvent *event, void *state)
{
  LDKEditorContext *editor = (LDKEditorContext *)state;
  bool game_focused = editor->game_only_active ||
      ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_GAME);
  bool text_editing = editor->ui.input_box_id != 0 &&
      editor->ui.focused_id == editor->ui.input_box_id;
  if (event->window == editor->window && game_focused &&
      !text_editing && !ldk_input_game_ui_has_text_focus() &&
      event->text_event.type == LDK_TEXT_EVENT_CHARACTER_INPUT &&
      event->text_event.character == '#')
  {
    if (!event->text_event.repeat)
      editor->game_screenshot_requested = true;
    return true;
  }
  if (ldk_input_mouse_capture_is_active() ||
      (editor->exclusive_mode &&
       editor->editor_state == LDK_EDITOR_STATE_PLAYING))
  {
    return false;
  }
  if (ldk_input_game_ui_has_text_focus() && ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_GAME))
    return false;
  if (event->text_event.type == LDK_TEXT_EVENT_CHARACTER_INPUT)
  {
    if (editor->text_input_state.codepoint_count <
        LDK_UI_INPUT_CODEPOINTS_CAPACITY)
    {
      editor->text_input_state
          .codepoints[editor->text_input_state.codepoint_count++] =
          event->text_event.character;
      return true;
    }
  }
  return false;
}
