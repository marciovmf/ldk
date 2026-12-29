#include "../../ldk_stdx.h"
#include "../ldk_editor_internal.h"
#include "../ldk_editor_settings.h"
#include "ldk_editor_dock_private.h"
#include "../schematics/ldk_editor_schematics.h"
#include "module/ldk_ui.h"
#include <ldk.h>
#include <ldk_profiler.h>
#include <module/ldk_eventqueue.h>
#include <float.h>
#include <inttypes.h>
#include <stdlib.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>

#ifndef LDK_EDITOR_DOCK_SPLIT_GAP
#define LDK_EDITOR_DOCK_SPLIT_GAP 0.0f
#endif

#ifndef LDK_EDITOR_DOCK_DRAG_THRESHOLD
#define LDK_EDITOR_DOCK_DRAG_THRESHOLD 6.0f
#endif

#ifndef LDK_EDITOR_DOCK_SPLITTER_HIT_SIZE
#define LDK_EDITOR_DOCK_SPLITTER_HIT_SIZE 8.0f
#endif

#ifndef LDK_EDITOR_DOCK_TARGET_SIZE
#define LDK_EDITOR_DOCK_TARGET_SIZE 44.0f
#endif

#ifndef LDK_EDITOR_DOCK_TARGET_GAP
#define LDK_EDITOR_DOCK_TARGET_GAP 6.0f
#endif

static LDKEditorDockState s_editor_dock;

static struct
{
  LDKEditorWindowId selected;
  LDKUIId overlay_id;
  bool active;
  bool key_consumed;
  bool close_key_consumed;
} s_editor_window_switcher;

LDKEditorDockState *ldki_editor_dock_state_get(void)
{
  return &s_editor_dock;
}

//----------------------------------------------------------
// Window registry
//----------------------------------------------------------

static void s_editor_dock_ui_window_bring_to_front(
    LDKUIContext *ui, LDKUIId window_id);
static void s_editor_dock_auto_hide_collapse(LDKEditorDockState *dock);
static void s_editor_dock_auto_hide_open(
    LDKEditorDockState *dock, LDKEditorWindowId id);

static bool s_editor_dock_local_center(
    LDKEditorDockState *dock, LDKEditorWindowId window, i32 target_leaf);

bool ldki_editor_dock_leaf_can_add(
    const LDKEditorDockState *dock, i32 leaf_index)
{
  return dock != NULL && leaf_index >= 0 &&
         leaf_index < LDK_EDITOR_DOCK_NODE_CAPACITY &&
         dock->nodes[leaf_index].used &&
         dock->nodes[leaf_index].type == LDK_EDITOR_DOCK_NODE_LEAF &&
         dock->nodes[leaf_index].data.leaf.window_count <
             LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY;
}

static i32 s_editor_dock_focused_leaf(const LDKEditorDockState *dock)
{
  if (dock == NULL || dock->editor == NULL)
  {
    return LDK_EDITOR_DOCK_INVALID_NODE;
  }

  LDKUIId focused = dock->editor->ui.focused_window_id;
  if (focused == 0)
  {
    return LDK_EDITOR_DOCK_INVALID_NODE;
  }

  for (i32 i = 0; i < LDK_EDITOR_DOCK_NODE_CAPACITY; ++i)
  {
    const LDKEditorDockNode *node = &dock->nodes[i];
    if (node->used && node->type == LDK_EDITOR_DOCK_NODE_LEAF &&
        node->data.leaf.ui_window_id == focused)
    {
      return i;
    }
  }

  return LDK_EDITOR_DOCK_INVALID_NODE;
}

/* Keep a stable window identity as well as the leaf index. Leaf indices can
 * be recycled when docks are split, collapsed or rearranged. */
static void s_editor_dock_remember_leaf(
    LDKEditorDockState *dock, i32 leaf_index)
{
  if (dock == NULL || leaf_index < 0 ||
      leaf_index >= LDK_EDITOR_DOCK_NODE_CAPACITY ||
      !dock->nodes[leaf_index].used ||
      dock->nodes[leaf_index].type != LDK_EDITOR_DOCK_NODE_LEAF)
  {
    return;
  }

  dock->last_focused_leaf = leaf_index;
  dock->last_focused_window = dock->nodes[leaf_index].data.leaf.active_window;
}

static i32 s_editor_dock_new_window_leaf(const LDKEditorDockState *dock)
{
  if (dock == NULL)
  {
    return LDK_EDITOR_DOCK_INVALID_NODE;
  }

  /* A deliberate dock interaction takes precedence over transient UI focus
   * (for example a newly created widget or the Window menu). */
  const LDKEditorDockWindow *last_window =
      ldki_editor_dock_window_get_const(dock, dock->last_focused_window);
  if (last_window != NULL && last_window->open &&
      last_window->auto_hide_edge == LDK_EDITOR_DOCK_PINNED &&
      ldki_editor_dock_leaf_can_add(dock, last_window->leaf))
  {
    return last_window->leaf;
  }

  if (ldki_editor_dock_leaf_can_add(dock, dock->last_focused_leaf))
  {
    return dock->last_focused_leaf;
  }

  i32 focused = s_editor_dock_focused_leaf(dock);
  if (ldki_editor_dock_leaf_can_add(dock, focused))
  {
    return focused;
  }

  i32 preferred = ldki_editor_dock_window_preferred_leaf(dock);
  if (preferred != LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return preferred;
  }

  for (i32 i = 0; i < LDK_EDITOR_DOCK_NODE_CAPACITY; ++i)
  {
    if (ldki_editor_dock_leaf_can_add(dock, i))
    {
      return i;
    }
  }

  return LDK_EDITOR_DOCK_INVALID_NODE;
}

LDKEditorDockWindow *ldki_editor_dock_window_get(
    LDKEditorDockState *dock, LDKEditorWindowId id)
{
  if (dock == NULL || id == LDK_EDITOR_WINDOW_ID_INVALID)
  {
    return NULL;
  }

  for (u32 i = 0; i < dock->window_count; ++i)
  {
    if (dock->windows[i].window.id == id)
    {
      return &dock->windows[i];
    }
  }

  return NULL;
}

const LDKEditorDockWindow *ldki_editor_dock_window_get_const(
    const LDKEditorDockState *dock, LDKEditorWindowId id)
{
  return ldki_editor_dock_window_get((LDKEditorDockState *)dock, id);
}

static LDKUIRect s_editor_dock_default_floating_rect(u32 index)
{
  float offset = (float)(index % 8u) * 24.0f;
  return (LDKUIRect){80.0f + offset, 100.0f + offset, 480.0f, 320.0f};
}

bool ldki_editor_dock_window_add(LDKEditorDockState *dock,
    const LDKEditorWindow *window, LDKUIRect floating_rect)
{
  if (dock == NULL || window == NULL ||
      window->id == LDK_EDITOR_WINDOW_ID_INVALID || window->title == NULL ||
      window->title[0] == 0 || window->function == NULL)
  {
    return false;
  }

  if (ldki_editor_dock_window_get(dock, window->id) != NULL)
  {
    return false;
  }

  if (dock->window_count >= LDK_EDITOR_WINDOW_CAPACITY)
  {
    return false;
  }

  LDKEditorDockWindow *dock_window = &dock->windows[dock->window_count++];
  *dock_window = (LDKEditorDockWindow){.window = *window,
      .floating_rect = floating_rect,
      .leaf = LDK_EDITOR_DOCK_INVALID_NODE,
      .open = true};

  return true;
}

/*
 * Registers an editor window with the dock system.
 *
 * This may be called before or after ldki_editor_dock_init(). Windows registered
 * before initialization are preserved while the default dock tree is created.
 * Windows registered after initialization open as tabs in the focused dock.
 *
 * The supplied ID must be stable across runs so that a future serialized dock
 * layout can resolve the same window at startup.
 */
bool ldki_editor_window_add(LDKEditor *editor, const LDKEditorWindow *window)
{
  (void)editor;

  LDKEditorDockState *dock = &s_editor_dock;
  if (!ldki_editor_dock_window_add(dock, window,
          s_editor_dock_default_floating_rect(dock->window_count)))
  {
    return false;
  }

  if (dock->initialized)
  {
    LDKEditorDockWindow *added = &dock->windows[dock->window_count - 1];
    added->open = false;
    if (!ldki_editor_window_show(added->window.id))
    {
      ldki_editor_window_remove(added->window.id);
      return false;
    }
  }

  return true;
}

u32 ldki_editor_window_count(void)
{
  return s_editor_dock.window_count;
}

const LDKEditorWindow *ldki_editor_window_at(u32 index)
{
  if (index >= s_editor_dock.window_count)
  {
    return NULL;
  }

  return &s_editor_dock.windows[index].window;
}

bool ldki_editor_window_is_open(LDKEditorWindowId window_id)
{
  LDKEditorDockWindow *window =
      ldki_editor_dock_window_get(&s_editor_dock, window_id);
  return window != NULL && window->open;
}

void ldki_editor_window_invalidate(
    LDKEditorContext *editor, LDKEditorWindowId window_id)
{
  LDKEditorDockWindow *window;
  LDKUIId ui_window_id = 0;

  if (editor == NULL)
  {
    return;
  }

  window = ldki_editor_dock_window_get(&s_editor_dock, window_id);
  if (window == NULL)
  {
    return;
  }

  if (window->auto_hide_edge != LDK_EDITOR_DOCK_PINNED)
  {
    ui_window_id = window->ui_window_id;
  }
  else if (window->leaf != LDK_EDITOR_DOCK_INVALID_NODE)
  {
    LDKEditorDockNode *node = &s_editor_dock.nodes[window->leaf];
    if (node->used && node->type == LDK_EDITOR_DOCK_NODE_LEAF)
    {
      ui_window_id = node->data.leaf.cache_window_id;
    }
  }
  else
  {
    ui_window_id = window->ui_window_id;
  }

  if (ui_window_id != 0)
  {
    ldk_ui_window_invalidate(&editor->ui, ui_window_id);
  }
}

bool ldki_editor_window_activate(LDKEditorWindowId window_id)
{
  return ldki_editor_window_show(window_id);
}

bool ldki_editor_window_show(LDKEditorWindowId window_id)
{
  LDKEditorDockState *dock = &s_editor_dock;
  LDKEditorDockWindow *window = ldki_editor_dock_window_get(dock, window_id);

  if (window == NULL)
  {
    return false;
  }

  if (dock->initialized && dock->editor != NULL &&
      dock->editor->game_view_expanded)
  {
    if (window_id == LDK_EDITOR_WINDOW_GAME && window->open)
    {
      dock->pending_focus_window = window_id;
      return true;
    }
    if (window_id != LDK_EDITOR_WINDOW_GAME)
    {
      ldki_editor_game_view_expanded_set(dock->editor, false);
    }
  }

  if (dock->initialized && !window->open &&
      window->leaf == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    i32 leaf = s_editor_dock_new_window_leaf(dock);
    if (leaf != LDK_EDITOR_DOCK_INVALID_NODE &&
        !s_editor_dock_local_center(dock, window_id, leaf))
    {
      return false;
    }
    /* With every leaf full, the window still opens as a floating tool. */
  }

  window->open = true;
  if (window->auto_hide_edge == LDK_EDITOR_DOCK_PINNED &&
      dock->auto_hide_active != LDK_EDITOR_WINDOW_ID_INVALID)
    s_editor_dock_auto_hide_collapse(dock);
  if (window->auto_hide_edge != LDK_EDITOR_DOCK_PINNED &&
      window->leaf != LDK_EDITOR_DOCK_INVALID_NODE)
  {
    s_editor_dock_auto_hide_open(dock, window_id);
    return true;
  }
  if (window->leaf != LDK_EDITOR_DOCK_INVALID_NODE)
  {
    dock->nodes[window->leaf].data.leaf.active_window = window_id;
    s_editor_dock_remember_leaf(dock, window->leaf);
  }

  if (dock->initialized)
  {
    dock->pending_focus_window = window_id;
  }

  return true;
}

//----------------------------------------------------------
// General helpers
//----------------------------------------------------------

static bool s_editor_dock_rect_contains(const LDKUIRect *rect, float x, float y)
{
  if (rect == NULL)
  {
    return false;
  }

  return x >= rect->x && y >= rect->y && x < rect->x + rect->w &&
         y < rect->y + rect->h;
}

float ldki_editor_dock_clampf(float value, float min_value, float max_value)
{
  if (value < min_value)
  {
    return min_value;
  }

  if (value > max_value)
  {
    return max_value;
  }

  return value;
}

static LDKUIPoint s_editor_dock_cursor_get(const LDKUIContext *ui)
{
  if (ui == NULL || ui->mouse == NULL)
  {
    return (LDKUIPoint){0};
  }

  LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
  return (LDKUIPoint){(float)cursor.x, (float)cursor.y};
}

static bool s_editor_dock_mouse_down(const LDKUIContext *ui)
{
  return ui != NULL && ui->mouse != NULL &&
         ldk_os_mouse_button_down(
             (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
}

/* Popups are drawn separately from UI windows, so hovered_window_id cannot
 * be used to decide whether a Dock is under the pointer. The popup cache
 * contains the rectangles from the previous frame, before this frame's menu
 * is submitted. */
static bool s_editor_dock_pointer_over_popup(
    const LDKUIContext *ui, LDKUIPoint cursor)
{
  if (ui == NULL || ui->open_popups == NULL || ui->popup_cache == NULL)
  {
    return false;
  }

  for (u32 i = 0; i < x_array_ldk_ui_id_count(ui->open_popups); ++i)
  {
    const LDKUIId *id = x_array_ldk_ui_id_get(ui->open_popups, i);
    if (id == NULL)
    {
      continue;
    }

    for (u32 j = 0; j < x_array_ldk_ui_popup_cache_count(ui->popup_cache);
        ++j)
    {
      const LDKUIPopupCache *popup =
          x_array_ldk_ui_popup_cache_get(ui->popup_cache, j);
      if (popup != NULL && popup->id == *id && popup->has_rect &&
          s_editor_dock_rect_contains(&popup->rect, cursor.x, cursor.y))
      {
        return true;
      }
    }
  }

  return false;
}

/* An explicit press in a Dock selects the destination for subsequently opened
 * editor windows. This does not depend on hovered_window_id: the UI may keep
 * focus on an older window or another layer while processing a click. */
static void s_editor_dock_pointer_focus_update(
    LDKEditorDockState *dock, LDKUIContext *ui)
{
  if (dock == NULL || ui == NULL || !s_editor_dock_mouse_down(ui))
  {
    return;
  }

  LDKUIPoint cursor = s_editor_dock_cursor_get(ui);
  if (s_editor_dock_pointer_over_popup(ui, cursor))
  {
    return;
  }

  /* Floating editor windows render in front of docked leaves. A click there
   * must not select the Dock located underneath the tool window. */
  for (u32 i = 0; i < dock->window_count; ++i)
  {
    const LDKEditorDockWindow *window = &dock->windows[i];
    if (window->open && window->leaf == LDK_EDITOR_DOCK_INVALID_NODE &&
        s_editor_dock_rect_contains(&window->floating_rect, cursor.x, cursor.y))
    {
      return;
    }
  }

  for (i32 i = 0; i < LDK_EDITOR_DOCK_NODE_CAPACITY; ++i)
  {
    const LDKEditorDockNode *node = &dock->nodes[i];
    if (node->used && node->type == LDK_EDITOR_DOCK_NODE_LEAF &&
        s_editor_dock_rect_contains(&node->rect, cursor.x, cursor.y))
    {
      s_editor_dock_remember_leaf(dock, i);
      return;
    }
  }
}

static bool s_editor_dock_mouse_pressed(const LDKUIContext *ui)
{
  return ui != NULL && ui->mouse != NULL &&
         ldk_os_mouse_button_is_pressed(
             (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
}

static bool s_editor_dock_mouse_up(const LDKUIContext *ui)
{
  return ui != NULL && ui->mouse != NULL &&
         ldk_os_mouse_button_up(
             (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
}

static bool s_editor_dock_escape_down(const LDKUIContext *ui)
{
  return ui != NULL && ui->keyboard != NULL &&
         ldk_os_keyboard_key_down(
             (LDKKeyboardState *)ui->keyboard, LDK_KEYCODE_ESCAPE);
}

static LDKUIRect s_editor_dock_workspace_rect(const LDKUIContext *ui)
{
  if (ui == NULL)
  {
    return (LDKUIRect){0};
  }

  float top = LDK_EDITOR_MENU_BAR_HEIGHT(ui) + LDK_EDITOR_TOOL_BAR_HEIGHT(ui);
  float height = ui->viewport.h - top - LDK_EDITOR_STATUS_BAR_HEIGHT(ui);
  if (height < 0.0f)
  {
    height = 0.0f;
  }

  return (LDKUIRect)
  {
    ui->viewport.x,
    ui->viewport.y + top,
    ui->viewport.w,
    height};
}

void ldki_editor_dock_resize_reset(LDKEditorDockResize *resize)
{
  if (resize != NULL)
    *resize = (LDKEditorDockResize){.split = LDK_EDITOR_DOCK_INVALID_NODE};
}

void ldki_editor_dock_drag_reset(LDKEditorDockDrag *drag)
{
  if (drag != NULL)
  {
    *drag = (LDKEditorDockDrag){.window = LDK_EDITOR_WINDOW_ID_INVALID,
        .source_leaf = LDK_EDITOR_DOCK_INVALID_NODE,
        .target = LDK_EDITOR_DOCK_TARGET_NONE,
        .target_leaf = LDK_EDITOR_DOCK_INVALID_NODE};
  }
}

//----------------------------------------------------------
// Dock tree
//----------------------------------------------------------

static i32 s_editor_dock_node_allocate(LDKEditorDockState *dock)
{
  for (i32 i = 0; i < LDK_EDITOR_DOCK_NODE_CAPACITY; ++i)
  {
    if (!dock->nodes[i].used)
    {
      dock->nodes[i] = (LDKEditorDockNode){.type = LDK_EDITOR_DOCK_NODE_NONE,
          .parent = LDK_EDITOR_DOCK_INVALID_NODE,
          .used = true};
      return i;
    }
  }

  return LDK_EDITOR_DOCK_INVALID_NODE;
}

static void s_editor_dock_node_release(LDKEditorDockState *dock, i32 node_index)
{
  if (dock == NULL || node_index < 0 ||
      node_index >= LDK_EDITOR_DOCK_NODE_CAPACITY)
  {
    return;
  }

  if (dock->last_focused_leaf == node_index)
  {
    dock->last_focused_leaf = LDK_EDITOR_DOCK_INVALID_NODE;
  }

  dock->nodes[node_index] =
      (LDKEditorDockNode){.parent = LDK_EDITOR_DOCK_INVALID_NODE};
}

i32 ldki_editor_dock_leaf_create(
    LDKEditorDockState *dock, LDKEditorWindowId window)
{
  if (ldki_editor_dock_window_get(dock, window) == NULL)
  {
    return LDK_EDITOR_DOCK_INVALID_NODE;
  }

  i32 node_index = s_editor_dock_node_allocate(dock);
  if (node_index == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return node_index;
  }

  LDKEditorDockNode *node = &dock->nodes[node_index];
  node->type = LDK_EDITOR_DOCK_NODE_LEAF;
  node->data.leaf.windows[0] = window;
  node->data.leaf.window_count = 1;
  node->data.leaf.active_window = window;
  return node_index;
}

i32 ldki_editor_dock_leaf_create_tabs(LDKEditorDockState *dock,
    const LDKEditorWindowId *windows, u32 window_count,
    LDKEditorWindowId active_window)
{
  if (dock == NULL || windows == NULL || window_count == 0 ||
      window_count > LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY)
  {
    return LDK_EDITOR_DOCK_INVALID_NODE;
  }

  for (u32 i = 0; i < window_count; ++i)
  {
    if (ldki_editor_dock_window_get(dock, windows[i]) == NULL)
    {
      return LDK_EDITOR_DOCK_INVALID_NODE;
    }
  }

  i32 node_index = s_editor_dock_node_allocate(dock);
  if (node_index == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return node_index;
  }

  LDKEditorDockNode *node = &dock->nodes[node_index];
  node->type = LDK_EDITOR_DOCK_NODE_LEAF;
  node->data.leaf.window_count = window_count;
  node->data.leaf.active_window = active_window;

  for (u32 i = 0; i < window_count; ++i)
  {
    node->data.leaf.windows[i] = windows[i];
  }

  return node_index;
}

i32 ldki_editor_dock_split_create(LDKEditorDockState *dock,
    LDKEditorDockSplitAxis axis, float ratio, i32 first, i32 second)
{
  i32 node_index = s_editor_dock_node_allocate(dock);
  if (node_index == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return node_index;
  }

  LDKEditorDockNode *node = &dock->nodes[node_index];
  node->type = LDK_EDITOR_DOCK_NODE_SPLIT;
  node->data.split.axis = axis;
  node->data.split.ratio = ratio;
  node->data.split.first = first;
  node->data.split.second = second;

  dock->nodes[first].parent = node_index;
  dock->nodes[second].parent = node_index;
  return node_index;
}

bool ldki_editor_dock_leaf_contains(
    const LDKEditorDockLeaf *leaf, LDKEditorWindowId window)
{
  if (leaf == NULL || window == LDK_EDITOR_WINDOW_ID_INVALID)
  {
    return false;
  }

  for (u32 i = 0; i < leaf->window_count; ++i)
  {
    if (leaf->windows[i] == window)
    {
      return true;
    }
  }

  return false;
}

static bool s_editor_dock_leaf_add(
    LDKEditorDockLeaf *leaf, LDKEditorWindowId window)
{
  if (leaf == NULL || window == LDK_EDITOR_WINDOW_ID_INVALID)
  {
    return false;
  }

  if (ldki_editor_dock_leaf_contains(leaf, window))
  {
    leaf->active_window = window;
    return true;
  }

  if (leaf->window_count >= LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY)
  {
    return false;
  }

  leaf->windows[leaf->window_count++] = window;
  leaf->active_window = window;
  return true;
}

static bool s_editor_dock_leaf_remove(
    LDKEditorDockLeaf *leaf, LDKEditorWindowId window)
{
  if (leaf == NULL)
  {
    return false;
  }

  for (u32 i = 0; i < leaf->window_count; ++i)
  {
    if (leaf->windows[i] != window)
    {
      continue;
    }

    for (u32 j = i + 1; j < leaf->window_count; ++j)
    {
      leaf->windows[j - 1] = leaf->windows[j];
    }

    leaf->window_count -= 1;

    if (leaf->pressed_window == window)
    {
      leaf->pressed_window = LDK_EDITOR_WINDOW_ID_INVALID;
    }

    if (leaf->window_count > 0 && leaf->active_window == window)
    {
      leaf->active_window = leaf->windows[0];
    }
    else if (leaf->window_count == 0)
    {
      leaf->active_window = LDK_EDITOR_WINDOW_ID_INVALID;
    }

    return true;
  }

  return false;
}

static void s_editor_dock_replace_child(
    LDKEditorDockState *dock, i32 parent_index, i32 old_child, i32 new_child)
{
  if (parent_index == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    dock->root = new_child;
    if (new_child != LDK_EDITOR_DOCK_INVALID_NODE)
    {
      dock->nodes[new_child].parent = LDK_EDITOR_DOCK_INVALID_NODE;
    }
    return;
  }

  LDKEditorDockSplit *split = &dock->nodes[parent_index].data.split;
  if (split->first == old_child)
  {
    split->first = new_child;
  }
  else if (split->second == old_child)
  {
    split->second = new_child;
  }

  if (new_child != LDK_EDITOR_DOCK_INVALID_NODE)
  {
    dock->nodes[new_child].parent = parent_index;
  }
}

static void s_editor_dock_empty_leaf_collapse(
    LDKEditorDockState *dock, i32 leaf_index)
{
  LDKEditorDockNode *leaf = &dock->nodes[leaf_index];
  if (leaf->type != LDK_EDITOR_DOCK_NODE_LEAF ||
      leaf->data.leaf.window_count != 0)
  {
    return;
  }

  i32 parent_index = leaf->parent;
  if (parent_index == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    s_editor_dock_node_release(dock, leaf_index);
    dock->root = LDK_EDITOR_DOCK_INVALID_NODE;
    return;
  }

  LDKEditorDockNode *parent = &dock->nodes[parent_index];
  i32 sibling_index = parent->data.split.first == leaf_index
                          ? parent->data.split.second
                          : parent->data.split.first;
  i32 grandparent_index = parent->parent;

  s_editor_dock_replace_child(
      dock, grandparent_index, parent_index, sibling_index);
  s_editor_dock_node_release(dock, leaf_index);
  s_editor_dock_node_release(dock, parent_index);
}

void ldki_editor_dock_window_locations_refresh(LDKEditorDockState *dock)
{
  for (u32 i = 0; i < dock->window_count; ++i)
  {
    dock->windows[i].leaf = LDK_EDITOR_DOCK_INVALID_NODE;
  }

  for (i32 node_index = 0; node_index < LDK_EDITOR_DOCK_NODE_CAPACITY;
      ++node_index)
  {
    LDKEditorDockNode *node = &dock->nodes[node_index];
    if (!node->used || node->type != LDK_EDITOR_DOCK_NODE_LEAF)
    {
      continue;
    }

    for (u32 window_index = 0; window_index < node->data.leaf.window_count;
        ++window_index)
    {
      LDKEditorDockWindow *window =
          ldki_editor_dock_window_get(dock, node->data.leaf.windows[window_index]);

      if (window != NULL)
      {
        window->leaf = node_index;
      }
    }
  }
}

static bool s_editor_dock_window_detach(
    LDKEditorDockState *dock, LDKEditorWindowId window)
{
  LDKEditorDockWindow *dock_window = ldki_editor_dock_window_get(dock, window);
  if (dock_window == NULL)
    return false;
  i32 leaf_index = dock_window->leaf;
  if (leaf_index == LDK_EDITOR_DOCK_INVALID_NODE)
    return true;
  LDKEditorDockNode *leaf = &dock->nodes[leaf_index];
  if (!s_editor_dock_leaf_remove(&leaf->data.leaf, window))
    return false;
  if (leaf->data.leaf.window_count == 0)
    s_editor_dock_empty_leaf_collapse(dock, leaf_index);
  ldki_editor_dock_window_locations_refresh(dock);
  return true;
}

void ldki_editor_dock_window_closed_event_push(
    LDKEditorWindowId window_id)
{
  LDKEventQueue *events;
  LDKEvent event;

  if (window_id == LDK_EDITOR_WINDOW_SCHEMATICS)
  {
    ldki_editor_schematics_window_closed();
  }

  if (!s_editor_dock.initialized ||
      window_id == LDK_EDITOR_WINDOW_ID_INVALID)
  {
    return;
  }

  events = ldk_module_get(LDK_MODULE_EVENT);
  if (events == NULL)
  {
    return;
  }

  event = (LDKEvent){.type = LDK_EVENT_TYPE_CUSTOM,
      .custom_event = {.type = LDK_EVENT_TYPE_CUSTOM,
          .sender = (u32)window_id,
          .tag = (u32)LDK_EDITOR_EVENT_WINDOW_CLOSED,
          .data = NULL}};

  ldk_event_push(events, &event);
}

bool ldki_editor_window_hide(LDKEditorWindowId window_id)
{
  LDKEditorDockWindow *window =
      ldki_editor_dock_window_get(&s_editor_dock, window_id);
  bool was_open;

  if (!window || !s_editor_dock_window_detach(&s_editor_dock, window_id))
  {
    return false;
  }

  was_open = window->open;
  if (window_id == LDK_EDITOR_WINDOW_GAME && s_editor_dock.initialized)
  {
    ldki_editor_game_view_expanded_set(s_editor_dock.editor, false);
  }
  if (s_editor_dock.auto_hide_active == window_id)
    s_editor_dock_auto_hide_collapse(&s_editor_dock);
  window->auto_hide_edge = LDK_EDITOR_DOCK_PINNED;
  window->auto_hide_extent = 0.0f;
  window->open = false;
  if (s_editor_dock.pending_focus_window == window_id)
  {
    s_editor_dock.pending_focus_window = LDK_EDITOR_WINDOW_ID_INVALID;
  }
  ldki_editor_dock_window_hidden(window_id);

  if (s_editor_dock.drag.window == window_id)
  {
    ldki_editor_dock_drag_reset(&s_editor_dock.drag);
  }

  if (was_open)
  {
    ldki_editor_dock_window_closed_event_push(window_id);
  }

  return true;
}

bool ldki_editor_window_remove(LDKEditorWindowId window_id)
{
  LDKEditorDockState *dock = &s_editor_dock;
  LDKEditorDockWindow *window;
  u32 index;
  bool was_open;

  if (!dock->initialized || window_id == LDK_EDITOR_WINDOW_ID_INVALID)
  {
    return false;
  }

  window = ldki_editor_dock_window_get(dock, window_id);
  if (window == NULL)
  {
    return true;
  }

  was_open = window->open;
  if (dock->auto_hide_active == window_id)
    s_editor_dock_auto_hide_collapse(dock);
  if (dock->pending_focus_window == window_id)
  {
    dock->pending_focus_window = LDK_EDITOR_WINDOW_ID_INVALID;
  }
  index = (u32)(window - dock->windows);
  if (!s_editor_dock_window_detach(dock, window_id))
  {
    return false;
  }

  if (window_id == LDK_EDITOR_WINDOW_GAME)
  {
    ldki_editor_game_view_expanded_set(dock->editor, false);
  }

  if (dock->drag.window == window_id)
  {
    ldki_editor_dock_drag_reset(&dock->drag);
  }

  for (u32 i = index + 1; i < dock->window_count; ++i)
  {
    dock->windows[i - 1] = dock->windows[i];
  }

  dock->window_count -= 1;
  memset(&dock->windows[dock->window_count], 0,
      sizeof(dock->windows[dock->window_count]));
  ldki_editor_dock_window_locations_refresh(dock);

  if (was_open)
  {
    ldki_editor_dock_window_closed_event_push(window_id);
  }

  return true;
}

static bool s_editor_dock_local_center(
    LDKEditorDockState *dock, LDKEditorWindowId window, i32 target_leaf)
{
  LDKEditorDockWindow *dock_window = ldki_editor_dock_window_get(dock, window);

  if (dock_window == NULL || target_leaf < 0 ||
      target_leaf >= LDK_EDITOR_DOCK_NODE_CAPACITY ||
      !dock->nodes[target_leaf].used ||
      dock->nodes[target_leaf].type != LDK_EDITOR_DOCK_NODE_LEAF)
  {
    return false;
  }

  if (dock_window->leaf == target_leaf)
  {
    dock->nodes[target_leaf].data.leaf.active_window = window;
    return true;
  }

  if (!s_editor_dock_window_detach(dock, window))
  {
    return false;
  }

  if (!dock->nodes[target_leaf].used ||
      dock->nodes[target_leaf].type != LDK_EDITOR_DOCK_NODE_LEAF)
  {
    return false;
  }

  if (!s_editor_dock_leaf_add(&dock->nodes[target_leaf].data.leaf, window))
  {
    return false;
  }

  ldki_editor_dock_window_locations_refresh(dock);
  return true;
}

static bool s_editor_dock_local_edge(LDKEditorDockState *dock,
    LDKEditorWindowId window, i32 target_leaf, LDKEditorDockTarget target)
{
  LDKEditorDockWindow *dock_window = ldki_editor_dock_window_get(dock, window);

  if (dock_window == NULL || target_leaf < 0 ||
      target_leaf >= LDK_EDITOR_DOCK_NODE_CAPACITY ||
      !dock->nodes[target_leaf].used ||
      dock->nodes[target_leaf].type != LDK_EDITOR_DOCK_NODE_LEAF)
  {
    return false;
  }

  i32 source_leaf = dock_window->leaf;
  if (source_leaf == target_leaf &&
      dock->nodes[target_leaf].data.leaf.window_count == 1)
  {
    return true;
  }

  if (!s_editor_dock_window_detach(dock, window))
  {
    return false;
  }

  if (!dock->nodes[target_leaf].used ||
      dock->nodes[target_leaf].type != LDK_EDITOR_DOCK_NODE_LEAF)
  {
    return false;
  }

  i32 new_leaf = ldki_editor_dock_leaf_create(dock, window);
  if (new_leaf == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return false;
  }

  i32 old_parent = dock->nodes[target_leaf].parent;
  LDKEditorDockSplitAxis axis =
      target == LDK_EDITOR_DOCK_TARGET_LOCAL_LEFT ||
              target == LDK_EDITOR_DOCK_TARGET_LOCAL_RIGHT
          ? LDK_EDITOR_DOCK_SPLIT_HORIZONTAL
          : LDK_EDITOR_DOCK_SPLIT_VERTICAL;
  bool new_first = target == LDK_EDITOR_DOCK_TARGET_LOCAL_LEFT ||
                   target == LDK_EDITOR_DOCK_TARGET_LOCAL_TOP;
  i32 first = new_first ? new_leaf : target_leaf;
  i32 second = new_first ? target_leaf : new_leaf;
  i32 split = ldki_editor_dock_split_create(dock, axis, 0.5f, first, second);

  if (split == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    s_editor_dock_node_release(dock, new_leaf);
    return false;
  }

  dock->nodes[split].parent = old_parent;
  s_editor_dock_replace_child(dock, old_parent, target_leaf, split);
  ldki_editor_dock_window_locations_refresh(dock);
  return true;
}

static bool s_editor_dock_absolute_edge(LDKEditorDockState *dock,
    LDKEditorWindowId window, LDKEditorDockTarget target)
{
  if (ldki_editor_dock_window_get(dock, window) == NULL ||
      !s_editor_dock_window_detach(dock, window))
  {
    return false;
  }

  i32 new_leaf = ldki_editor_dock_leaf_create(dock, window);
  if (new_leaf == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return false;
  }

  if (dock->root == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    dock->root = new_leaf;
    dock->nodes[new_leaf].parent = LDK_EDITOR_DOCK_INVALID_NODE;
    ldki_editor_dock_window_locations_refresh(dock);
    return true;
  }

  i32 old_root = dock->root;
  LDKEditorDockSplitAxis axis =
      target == LDK_EDITOR_DOCK_TARGET_ABSOLUTE_LEFT ||
              target == LDK_EDITOR_DOCK_TARGET_ABSOLUTE_RIGHT
          ? LDK_EDITOR_DOCK_SPLIT_HORIZONTAL
          : LDK_EDITOR_DOCK_SPLIT_VERTICAL;
  bool new_first = target == LDK_EDITOR_DOCK_TARGET_ABSOLUTE_LEFT ||
                   target == LDK_EDITOR_DOCK_TARGET_ABSOLUTE_TOP;
  i32 first = new_first ? new_leaf : old_root;
  i32 second = new_first ? old_root : new_leaf;
  float ratio = new_first ? LDK_EDITOR_DOCK_SIZE_MIN : LDK_EDITOR_DOCK_SIZE_MAX;
  i32 split = ldki_editor_dock_split_create(dock, axis, ratio, first, second);

  if (split == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    s_editor_dock_node_release(dock, new_leaf);
    return false;
  }

  dock->root = split;
  dock->nodes[split].parent = LDK_EDITOR_DOCK_INVALID_NODE;
  ldki_editor_dock_window_locations_refresh(dock);
  return true;
}

static void s_editor_dock_make_floating(
    LDKEditorDockState *dock, LDKEditorWindowId window, LDKUIPoint cursor)
{
  LDKEditorDockWindow *dock_window = ldki_editor_dock_window_get(dock, window);
  if (dock_window == NULL)
  {
    return;
  }

  bool was_docked = dock_window->leaf != LDK_EDITOR_DOCK_INVALID_NODE;
  if (was_docked && !s_editor_dock_window_detach(dock, window))
  {
    return;
  }

  if (was_docked)
  {
    LDKUIRect *rect = &dock_window->floating_rect;
    rect->x = cursor.x - rect->w * 0.5f;
    rect->y = cursor.y - LDK_UI_TITLE_BAR_HEIGHT * 0.5f;
  }
}

static void s_editor_dock_drop_commit(
    LDKEditorDockState *dock, LDKEditorDockDrag *drag, LDKUIPoint cursor)
{
  if (dock == NULL || drag == NULL ||
      ldki_editor_dock_window_get(dock, drag->window) == NULL)
  {
    return;
  }

  switch (drag->target)
  {
  case LDK_EDITOR_DOCK_TARGET_LOCAL_CENTER:
    s_editor_dock_local_center(dock, drag->window, drag->target_leaf);
    break;

  case LDK_EDITOR_DOCK_TARGET_LOCAL_TOP:
  case LDK_EDITOR_DOCK_TARGET_LOCAL_LEFT:
  case LDK_EDITOR_DOCK_TARGET_LOCAL_RIGHT:
  case LDK_EDITOR_DOCK_TARGET_LOCAL_BOTTOM:
    s_editor_dock_local_edge(
        dock, drag->window, drag->target_leaf, drag->target);
    break;

  case LDK_EDITOR_DOCK_TARGET_ABSOLUTE_TOP:
  case LDK_EDITOR_DOCK_TARGET_ABSOLUTE_LEFT:
  case LDK_EDITOR_DOCK_TARGET_ABSOLUTE_RIGHT:
  case LDK_EDITOR_DOCK_TARGET_ABSOLUTE_BOTTOM:
    s_editor_dock_absolute_edge(dock, drag->window, drag->target);
    break;

  case LDK_EDITOR_DOCK_TARGET_NONE:
  default:
    s_editor_dock_make_floating(dock, drag->window, cursor);
    break;
  }
}

//----------------------------------------------------------
// Layout and splitter interaction
//----------------------------------------------------------

/* Keep hidden tabs in the logical tree. A split with one invisible child
 * allocates its whole rectangle to the other child without changing its ratio. */
static bool s_editor_dock_window_is_pinned(const LDKEditorDockWindow *window)
{
  return window != NULL && window->open &&
      window->auto_hide_edge == LDK_EDITOR_DOCK_PINNED;
}

static bool s_editor_dock_node_visible(const LDKEditorDockState *dock, i32 index)
{
  if (index < 0 || index >= LDK_EDITOR_DOCK_NODE_CAPACITY ||
      !dock->nodes[index].used)
    return false;
  const LDKEditorDockNode *node = &dock->nodes[index];
  if (node->type == LDK_EDITOR_DOCK_NODE_LEAF)
  {
    for (u32 i = 0; i < node->data.leaf.window_count; ++i)
      if (s_editor_dock_window_is_pinned(ldki_editor_dock_window_get_const(
              dock, node->data.leaf.windows[i])))
        return true;
    return false;
  }
  return node->type == LDK_EDITOR_DOCK_NODE_SPLIT &&
      (s_editor_dock_node_visible(dock, node->data.split.first) ||
       s_editor_dock_node_visible(dock, node->data.split.second));
}

static void s_editor_dock_ui_window_deactivate(LDKUIContext *ui, LDKUIId id)
{
  if (id == 0 || ui == NULL || ui->windows == NULL)
    return;
  for (u32 i = 0; i < x_array_ldk_ui_window_count(ui->windows); ++i)
  {
    LDKUIWindow *window = x_array_ldk_ui_window_get(ui->windows, i);
    if (window != NULL && window->id == id)
    {
      window->rect = (LDKUIRect){0};
      window->content_rect = (LDKUIRect){0};
      window->title_bar_rect = (LDKUIRect){0};
      ldk_ui_window_invalidate(ui, id);
      break;
    }
  }
}

static void s_editor_dock_auto_hide_collapse(LDKEditorDockState *dock)
{
  LDKEditorDockWindow *window =
      ldki_editor_dock_window_get(dock, dock->auto_hide_active);
  if (window != NULL)
    window->ui_window_id = 0;
  if (dock->pending_focus_window == dock->auto_hide_active)
    dock->pending_focus_window = LDK_EDITOR_WINDOW_ID_INVALID;
  if (dock->editor != NULL)
    s_editor_dock_ui_window_deactivate(&dock->editor->ui, dock->auto_hide_ui_id);
  dock->auto_hide_active = LDK_EDITOR_WINDOW_ID_INVALID;
  dock->auto_hide_ui_id = 0;
  dock->auto_hide_rect = (LDKUIRect){0};
}

void ldki_editor_dock_auto_hide_reset(LDKEditorDockState *dock)
{
  s_editor_dock_auto_hide_collapse(dock);
  if (dock->editor == NULL)
    return;
  for (u32 i = 0; i < 3; ++i)
    s_editor_dock_ui_window_deactivate(&dock->editor->ui, dock->auto_hide_rail_ids[i]);
  for (i32 i = 0; i < LDK_EDITOR_DOCK_NODE_CAPACITY; ++i)
    if (dock->nodes[i].used && dock->nodes[i].type == LDK_EDITOR_DOCK_NODE_LEAF)
      s_editor_dock_ui_window_deactivate(&dock->editor->ui,
          dock->nodes[i].data.leaf.cache_window_id);
}

static void s_editor_dock_auto_hide_open(
    LDKEditorDockState *dock, LDKEditorWindowId id)
{
  if (dock->auto_hide_active != id)
    s_editor_dock_auto_hide_collapse(dock);
  dock->auto_hide_active = id;
  dock->pending_focus_window = id;
}

static bool s_editor_dock_auto_hide_edge_valid(LDKEditorDockAutoHideEdge edge)
{
  return edge >= LDK_EDITOR_DOCK_AUTO_HIDE_LEFT &&
      edge <= LDK_EDITOR_DOCK_AUTO_HIDE_BOTTOM;
}

static void s_editor_dock_pin_request_finish(LDKEditorDockState *dock,
    LDKEditorDockWindow *window)
{
  LDKEditorDockNode *node = &dock->nodes[window->leaf];
  ldk_ui_window_invalidate(&dock->editor->ui, node->data.leaf.cache_window_id);
  if (!s_editor_dock_node_visible(dock, window->leaf))
    s_editor_dock_ui_window_deactivate(&dock->editor->ui, node->data.leaf.ui_window_id);
  ldki_editor_dock_drag_reset(&dock->drag);
  ldki_editor_dock_resize_reset(&dock->resize);
}

static void s_editor_dock_hide_to_edge(LDKEditorDockState *dock,
    LDKEditorDockWindow *window, LDKEditorDockAutoHideEdge edge, bool explicit_edge)
{
  if (window == NULL || !window->open ||
      window->leaf == LDK_EDITOR_DOCK_INVALID_NODE ||
      !s_editor_dock_auto_hide_edge_valid(edge))
    return;
  LDKEditorDockNode *node = &dock->nodes[window->leaf];
  LDKEditorWindowId id = window->window.id;
  LDKUIRect rect = node->rect;
  // An entirely collapsed leaf has no allocated rectangle. If its flyout is
  // open, use that rectangle instead to retain an appropriate extent.
  if ((rect.w <= 0.0f || rect.h <= 0.0f) && dock->auto_hide_active == id)
    rect = dock->auto_hide_rect;
  bool bottom = edge == LDK_EDITOR_DOCK_AUTO_HIDE_BOTTOM;
  bool old_bottom = window->auto_hide_edge == LDK_EDITOR_DOCK_AUTO_HIDE_BOTTOM;
  if (window->auto_hide_edge == LDK_EDITOR_DOCK_PINNED || bottom != old_bottom)
    window->auto_hide_extent = bottom ? rect.h : rect.w;

  if (dock->auto_hide_active == id)
    s_editor_dock_auto_hide_collapse(dock);

  window->auto_hide_edge = edge;
  if (explicit_edge)
    window->auto_hide_preferred_edge = edge;
  window->ui_window_id = 0;
  if (node->data.leaf.active_window == id)
    node->data.leaf.active_window = LDK_EDITOR_WINDOW_ID_INVALID;
  if (dock->pending_focus_window == id)
    dock->pending_focus_window = LDK_EDITOR_WINDOW_ID_INVALID;
  s_editor_dock_pin_request_finish(dock, window);
}

static void s_editor_dock_pin_toggle(LDKEditorDockState *dock,
    LDKEditorWindowId id, LDKUIRect workspace)
{
  LDKEditorDockWindow *window = ldki_editor_dock_window_get(dock, id);
  if (window == NULL || !window->open ||
      window->leaf == LDK_EDITOR_DOCK_INVALID_NODE)
    return;
  LDKEditorDockNode *node = &dock->nodes[window->leaf];
  if (window->auto_hide_edge != LDK_EDITOR_DOCK_PINNED)
  {
    if (dock->auto_hide_active == id)
      s_editor_dock_auto_hide_collapse(dock);
    window->auto_hide_edge = LDK_EDITOR_DOCK_PINNED;
    node->data.leaf.active_window = id;
    dock->pending_focus_window = id;
    s_editor_dock_pin_request_finish(dock, window);
    return;
  }

  LDKEditorDockAutoHideEdge edge = window->auto_hide_preferred_edge;
  if (!s_editor_dock_auto_hide_edge_valid(edge))
  {
    float x = node->rect.x + node->rect.w * 0.5f;
    float y = node->rect.y + node->rect.h * 0.5f;
    float left = x - workspace.x;
    float right = workspace.x + workspace.w - x;
    float bottom = workspace.y + workspace.h - y;
    edge = left <= right && left <= bottom
        ? LDK_EDITOR_DOCK_AUTO_HIDE_LEFT
        : right <= bottom ? LDK_EDITOR_DOCK_AUTO_HIDE_RIGHT
                          : LDK_EDITOR_DOCK_AUTO_HIDE_BOTTOM;
  }
  s_editor_dock_hide_to_edge(dock, window, edge, false);
}

/* Shared menu for ordinary tabs, the flyout header and collapsed edge labels.
 * The request is deferred until the end of dock drawing, where changes to the
 * tree's visible layout cannot invalidate the current UI iteration. */
static void s_editor_dock_tab_context_menu(LDKUIContext *ui,
    LDKUIId item_id, void *user)
{
  LDKEditorDockState *dock = (LDKEditorDockState *)user;
  LDKEditorDockWindow *window = ldki_editor_dock_window_get(dock, item_id);
  if (window == NULL || !window->open ||
      window->leaf == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    ldk_ui_close_current_popup(ui);
    return;
  }

  static const char *labels[] = {"Hide left", "Hide right", "Hide bottom"};
  for (u32 i = 0; i < 3; ++i)
  {
    if (ldk_ui_button_flat(ui, labels[i]))
    {
      dock->pin_requested = window->window.id;
      dock->pin_requested_edge = (LDKEditorDockAutoHideEdge)(i + 1);
      ldk_ui_close_current_popup(ui);
    }
  }
}

static void s_editor_dock_layout_node(
    LDKEditorDockState *dock, i32 node_index, LDKUIRect rect)
{
  if (node_index < 0 || node_index >= LDK_EDITOR_DOCK_NODE_CAPACITY ||
      !dock->nodes[node_index].used)
  {
    return;
  }

  LDKEditorDockNode *node = &dock->nodes[node_index];
  bool visible = s_editor_dock_node_visible(dock, node_index);
  if (!visible)
    rect = (LDKUIRect){0};
  node->rect = rect;
  node->splitter_rect = (LDKUIRect){0};

  if (node->type != LDK_EDITOR_DOCK_NODE_SPLIT)
  {
    return;
  }

  bool first_visible = s_editor_dock_node_visible(dock, node->data.split.first);
  bool second_visible = s_editor_dock_node_visible(dock, node->data.split.second);
  if (!first_visible || !second_visible)
  {
    s_editor_dock_layout_node(dock, node->data.split.first,
        first_visible ? rect : (LDKUIRect){0});
    s_editor_dock_layout_node(dock, node->data.split.second,
        second_visible ? rect : (LDKUIRect){0});
    return;
  }

  float ratio = ldki_editor_dock_clampf(node->data.split.ratio,
      LDK_EDITOR_DOCK_SIZE_MIN, LDK_EDITOR_DOCK_SIZE_MAX);
  float half_gap = LDK_EDITOR_DOCK_SPLIT_GAP * 0.5f;
  float half_hit_size = LDK_EDITOR_DOCK_SPLITTER_HIT_SIZE * 0.5f;
  LDKUIRect first_rect = rect;
  LDKUIRect second_rect = rect;

  node->data.split.ratio = ratio;

  if (node->data.split.axis == LDK_EDITOR_DOCK_SPLIT_HORIZONTAL)
  {
    float split_x = rect.w * ratio;
    first_rect.w = split_x - half_gap;
    second_rect.x = rect.x + split_x + half_gap;
    second_rect.w = rect.w - split_x - half_gap;
    node->splitter_rect = (LDKUIRect){rect.x + split_x - half_hit_size, rect.y,
        LDK_EDITOR_DOCK_SPLITTER_HIT_SIZE, rect.h};
  }
  else
  {
    float split_y = rect.h * ratio;
    first_rect.h = split_y - half_gap;
    second_rect.y = rect.y + split_y + half_gap;
    second_rect.h = rect.h - split_y - half_gap;
    node->splitter_rect = (LDKUIRect){rect.x, rect.y + split_y - half_hit_size,
        rect.w, LDK_EDITOR_DOCK_SPLITTER_HIT_SIZE};
  }

  s_editor_dock_layout_node(dock, node->data.split.first, first_rect);
  s_editor_dock_layout_node(dock, node->data.split.second, second_rect);
}

static i32 s_editor_dock_split_at(LDKEditorDockState *dock, LDKUIPoint cursor)
{
  for (i32 i = 0; i < LDK_EDITOR_DOCK_NODE_CAPACITY; ++i)
  {
    LDKEditorDockNode *node = &dock->nodes[i];
    if (!node->used || node->type != LDK_EDITOR_DOCK_NODE_SPLIT)
    {
      continue;
    }

    if (s_editor_dock_rect_contains(&node->splitter_rect, cursor.x, cursor.y))
    {
      return i;
    }
  }

  return LDK_EDITOR_DOCK_INVALID_NODE;
}

static bool s_editor_dock_split_resize_update(
    LDKEditorDockState *dock, LDKUIContext *ui)
{
  if (dock == NULL || ui == NULL)
  {
    return false;
  }

  LDKUIPoint cursor = s_editor_dock_cursor_get(ui);

  if (dock->resize.active)
  {
    i32 split_index = dock->resize.split;
    if (split_index < 0 || split_index >= LDK_EDITOR_DOCK_NODE_CAPACITY ||
        !dock->nodes[split_index].used ||
        dock->nodes[split_index].type != LDK_EDITOR_DOCK_NODE_SPLIT)
    {
      ldki_editor_dock_resize_reset(&dock->resize);
      return false;
    }
    LDKEditorDockNode *node = &dock->nodes[split_index];
    ui->cursor_type = node->data.split.axis == LDK_EDITOR_DOCK_SPLIT_HORIZONTAL
                          ? LDK_CURSOR_SIZE_WE
                          : LDK_CURSOR_SIZE_NS;
    if (s_editor_dock_mouse_pressed(ui))
    {
      float position = node->data.split.axis == LDK_EDITOR_DOCK_SPLIT_HORIZONTAL
                           ? cursor.x - node->rect.x
                           : cursor.y - node->rect.y;
      float size = node->data.split.axis == LDK_EDITOR_DOCK_SPLIT_HORIZONTAL
                       ? node->rect.w
                       : node->rect.h;

      if (size > 0.0f)
      {
        node->data.split.ratio = ldki_editor_dock_clampf(position / size,
            LDK_EDITOR_DOCK_SIZE_MIN, LDK_EDITOR_DOCK_SIZE_MAX);
      }
      return true;
    }
    if (s_editor_dock_mouse_up(ui))
      ldki_editor_dock_resize_reset(&dock->resize);
    return true;
  }
  if (dock->drag.pending || dock->drag.active)
    return false;
  i32 split_index = s_editor_dock_split_at(dock, cursor);
  if (split_index == LDK_EDITOR_DOCK_INVALID_NODE)
    return false;
  LDKEditorDockNode *node = &dock->nodes[split_index];
  ui->cursor_type = node->data.split.axis == LDK_EDITOR_DOCK_SPLIT_HORIZONTAL
                        ? LDK_CURSOR_SIZE_WE
                        : LDK_CURSOR_SIZE_NS;
  if (s_editor_dock_mouse_down(ui))
  {
    dock->resize.split = split_index;
    dock->resize.active = true;
  }

  return true;
}

static i32 s_editor_dock_leaf_at(LDKEditorDockState *dock, LDKUIPoint cursor)
{
  for (i32 i = 0; i < LDK_EDITOR_DOCK_NODE_CAPACITY; ++i)
  {
    LDKEditorDockNode *node = &dock->nodes[i];
    if (!node->used || node->type != LDK_EDITOR_DOCK_NODE_LEAF)
    {
      continue;
    }

    if (s_editor_dock_rect_contains(&node->rect, cursor.x, cursor.y))
    {
      return i;
    }
  }

  return LDK_EDITOR_DOCK_INVALID_NODE;
}

static LDKEditorWindowId s_editor_dock_leaf_draw(
    LDKEditorDockState *dock, LDKEditorContext *editor, i32 leaf_index)
{
  LDKEditorDockNode *node = &dock->nodes[leaf_index];
  LDKEditorDockLeaf *leaf = &node->data.leaf;
  LDKEditorWindowId visible_windows[LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY];
  u32 visible_count = 0;
  bool active_visible = false;
  for (u32 i = 0; i < leaf->window_count; ++i)
  {
    LDKEditorDockWindow *window =
        ldki_editor_dock_window_get(dock, leaf->windows[i]);
    if (!s_editor_dock_window_is_pinned(window))
      continue;
    visible_windows[visible_count++] = window->window.id;
    if (window->window.id == leaf->active_window)
      active_visible = true;
  }
  if (visible_count == 0 || node->rect.w <= 0.0f || node->rect.h <= 0.0f)
  {
    s_editor_dock_ui_window_deactivate(&editor->ui, leaf->cache_window_id);
    return LDK_EDITOR_WINDOW_ID_INVALID;
  }
  if (!active_visible)
    leaf->active_window = visible_windows[0];

  LDKUIContext *ui = &editor->ui;
  bool cacheable = ldki_editor_dock_window_cacheable(leaf->active_window);
  u32 window_flags = LDK_UI_WINDOW_BORDER | LDK_UI_WINDOW_NO_PADDING;
  char window_title[32];

  if (leaf->last_active_window != LDK_EDITOR_WINDOW_ID_INVALID &&
      leaf->last_active_window != leaf->active_window &&
      leaf->cache_window_id != 0)
  {
    ldk_ui_window_invalidate(ui, leaf->cache_window_id);
  }

  if (cacheable)
  {
    window_flags |= LDK_UI_WINDOW_CACHEABLE;
  }

  snprintf(window_title, sizeof(window_title), "Dock Leaf %d", leaf_index);
  ldk_ui_push_id_cstr(ui, window_title);
  ui->stable_next_item_id = true;
  ldk_ui_begin_window_fixed(ui, window_title, node->rect, window_flags);
  ldk_ui_pop_id(ui);
  LDKUIId dock_window_id = ui->last_id;
  bool build_content = ldk_ui_window_content_should_build(ui);

  leaf->ui_window_id = dock_window_id;
  leaf->cache_window_id = dock_window_id;

  LDKEditorDockWindow *active_window =
      ldki_editor_dock_window_get(dock, leaf->active_window);
  if (active_window != NULL)
  {
    active_window->ui_window_id = dock_window_id;
  }

  if (cacheable)
  {
    LDK_PROFILE_COUNTER_ADD(build_content ? "Editor Cached Window Rebuilds"
                                          : "Editor Cached Window Reuses",
        1);
  }

  if (!build_content)
  {
    leaf->tab_bar_rect_valid = true;
    leaf->last_active_window = leaf->active_window;
    ldk_ui_end_window(ui);
    return LDK_EDITOR_WINDOW_ID_INVALID;
  }

  LDKUITabBarItem tab_items[LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY] = {0};
  char tab_titles[LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY][64];
  u32 active_index = 0;

  for (u32 i = 0; i < visible_count; ++i)
  {
    const LDKEditorDockWindow *window =
        ldki_editor_dock_window_get_const(dock, visible_windows[i]);

    snprintf(tab_titles[i], sizeof(tab_titles[i]), "%s",
        window != NULL ? window->window.title : "<missing window>");
    for (char *letter = tab_titles[i]; *letter != '\0'; ++letter)
    {
      if ((unsigned char)*letter < 128u)
      {
        *letter = (char)toupper((unsigned char)*letter);
      }
    }
    tab_items[i] = (LDKUITabBarItem){.id = (LDKUIId)visible_windows[i],
        .label = tab_titles[i]};

    if (visible_windows[i] == leaf->active_window)
    {
      active_index = i;
    }
  }

  u32 pin_index = UINT32_MAX;
  LDKUITabBarResult tab_result = ldk_ui_tab_bar_pinnable_context(
      ui, tab_items, visible_count, active_index, 28.0f, &pin_index,
      s_editor_dock_tab_context_menu, dock);
  if (pin_index < visible_count)
  {
    dock->pin_requested = visible_windows[pin_index];
    dock->pin_requested_edge = LDK_EDITOR_DOCK_PINNED;
  }
  leaf->tab_bar_rect = ldk_ui_last_rect(ui);
  leaf->tab_bar_rect_valid = true;

  if (tab_result.pressed_index < visible_count)
  {
    leaf->pressed_window = visible_windows[tab_result.pressed_index];
  }

  if (tab_result.active_index < visible_count)
  {
    leaf->active_window = visible_windows[tab_result.active_index];
  }

  LDKEditorWindowId close_requested = LDK_EDITOR_WINDOW_ID_INVALID;
  LDKUIRect close_button_rect = leaf->tab_bar_rect;
  close_button_rect.x +=
      close_button_rect.w - 24.0f - LDK_UI_DEFAULT_PADDING;
  close_button_rect.w = 24.0f;
  close_button_rect.h = LDK_UI_DEFAULT_CONTROL_HEIGHT;
  close_button_rect.y +=
      (LDK_UI_TAB_BAR_TAB_HEIGHT - close_button_rect.h) * 0.5f;

  
  LDKUIIcon icon = {0};
  icon.color = editor->ui.theme.colors[LDK_UI_COLOR_ICON_TINT];
  icon.size = ldk_sizef(8, 8);
  icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_CLOSE];

  const LDKUIId close_button_id =
      (LDKUIId)(0x444F4300u + (u32)leaf_index);
  if (ldk_ui_widget_icon_button_flat(ui, close_button_id, icon, NULL, close_button_rect))
  {
    close_requested = leaf->active_window;
  }

  active_window = ldki_editor_dock_window_get(dock, leaf->active_window);
  if (active_window != NULL)
  {
    active_window->ui_window_id = dock_window_id;
    ldki_editor_dock_window_content_draw(dock, editor, leaf->active_window);
  }

  leaf->last_active_window = leaf->active_window;
  ldk_ui_end_window(ui);
  return close_requested;
}

static void s_editor_dock_floating_window_draw(LDKEditorDockState *dock,
    LDKEditorContext *editor, LDKEditorDockWindow *window)
{
  LDKUIContext *ui = &editor->ui;
  bool cacheable = ldki_editor_dock_window_cacheable(window->window.id);
  u32 flags = LDK_UI_WINDOW_TOOL;
  bool was_open = window->open;

  if (cacheable)
  {
    flags |= LDK_UI_WINDOW_CACHEABLE;
  }

  ldk_ui_push_id_cstr(ui, "Dock Floating");
  ldk_ui_push_id_u32(ui, window->window.id);
  ui->stable_next_item_id = true;
  bool opened = ldk_ui_begin_window_open(ui, window->window.title,
      &window->floating_rect, &window->open, flags);
  ldk_ui_pop_id(ui);
  ldk_ui_pop_id(ui);
  if (!opened)
  {
    if (was_open && !window->open)
    {
      s_editor_dock_window_detach(dock, window->window.id);
      ldki_editor_dock_window_closed_event_push(window->window.id);
    }
    return;
  }

  window->ui_window_id = ui->last_id;
  bool build_content = ldk_ui_window_content_should_build(ui);

  if (cacheable)
  {
    LDK_PROFILE_COUNTER_ADD(build_content ? "Editor Cached Window Rebuilds"
                                          : "Editor Cached Window Reuses",
        1);
  }

  if (build_content)
  {
    ldki_editor_dock_window_content_draw(dock, editor, window->window.id);
  }

  ldk_ui_end_window(ui);
}

static void s_editor_dock_windows_draw(
    LDKEditorDockState *dock, LDKEditorContext *editor)
{
  LDKEditorWindowId close_requested = LDK_EDITOR_WINDOW_ID_INVALID;

  for (i32 node_index = 0; node_index < LDK_EDITOR_DOCK_NODE_CAPACITY;
      ++node_index)
  {
    LDKEditorDockNode *node = &dock->nodes[node_index];

    if (node->used && node->type == LDK_EDITOR_DOCK_NODE_LEAF)
    {
      node->data.leaf.pressed_window = LDK_EDITOR_WINDOW_ID_INVALID;
      node->data.leaf.tab_bar_rect_valid = false;
      node->data.leaf.ui_window_id = 0;
    }
  }

  for (i32 node_index = 0; node_index < LDK_EDITOR_DOCK_NODE_CAPACITY;
      ++node_index)
  {
    LDKEditorDockNode *node = &dock->nodes[node_index];
    if (node->used && node->type == LDK_EDITOR_DOCK_NODE_LEAF)
    {
      LDKEditorWindowId request =
          s_editor_dock_leaf_draw(dock, editor, node_index);
      if (request != LDK_EDITOR_WINDOW_ID_INVALID)
      {
        close_requested = request;
      }
    }
  }

  for (u32 i = 0; i < dock->window_count; ++i)
  {
    LDKEditorDockWindow *window = &dock->windows[i];
    if (window->open && window->leaf == LDK_EDITOR_DOCK_INVALID_NODE &&
        window->auto_hide_edge == LDK_EDITOR_DOCK_PINNED)
    {
      s_editor_dock_floating_window_draw(dock, editor, window);
    }
  }

  if (close_requested != LDK_EDITOR_WINDOW_ID_INVALID)
  {
    ldki_editor_window_hide(close_requested);
  }
}

//----------------------------------------------------------
// Dragging
//----------------------------------------------------------

static void s_editor_dock_tab_drag_update(
    LDKEditorDockState *dock, LDKUIContext *ui)
{
  LDKUIPoint cursor = s_editor_dock_cursor_get(ui);

  if (!dock->drag.pending && !dock->drag.active && s_editor_dock_mouse_down(ui))
  {
    for (i32 leaf_index = 0; leaf_index < LDK_EDITOR_DOCK_NODE_CAPACITY;
        ++leaf_index)
    {
      LDKEditorDockNode *node = &dock->nodes[leaf_index];

      if (!node->used || node->type != LDK_EDITOR_DOCK_NODE_LEAF)
      {
        continue;
      }

      LDKEditorDockLeaf *leaf = &node->data.leaf;

      if (!leaf->tab_bar_rect_valid ||
          leaf->pressed_window == LDK_EDITOR_WINDOW_ID_INVALID ||
          !s_editor_dock_rect_contains(
              &leaf->tab_bar_rect, cursor.x, cursor.y))
      {
        continue;
      }

      dock->drag.pending = true;
      dock->drag.window = leaf->pressed_window;
      dock->drag.source_leaf = leaf_index;
      dock->drag.press_position = cursor;
      return;
    }
  }

  if (!dock->drag.pending)
  {
    return;
  }

  if (s_editor_dock_mouse_pressed(ui))
  {
    float dx = cursor.x - dock->drag.press_position.x;
    float dy = cursor.y - dock->drag.press_position.y;
    float threshold = LDK_EDITOR_DOCK_DRAG_THRESHOLD;

    if (dx * dx + dy * dy >= threshold * threshold)
    {
      dock->drag.pending = false;
      dock->drag.active = true;
    }
    return;
  }

  if (s_editor_dock_mouse_up(ui))
  {
    /*
     * A release without crossing the drag threshold is a normal tab click.
     * ldk_ui_tab_bar() has already selected the clicked tab earlier in this
     * frame. Only clear the pending drag; never restore drag.window here.
     */
    ldki_editor_dock_drag_reset(&dock->drag);
  }
}

static void s_editor_dock_floating_drag_update(
    LDKEditorDockState *dock, LDKUIContext *ui)
{
  if (dock->drag.active || dock->drag.pending || ui->dragging_window_id == 0)
    return;
  for (u32 i = 0; i < dock->window_count; ++i)
  {
    LDKEditorDockWindow *window = &dock->windows[i];
    if (window->leaf == LDK_EDITOR_DOCK_INVALID_NODE &&
        window->ui_window_id == ui->dragging_window_id)
    {
      dock->drag.window = window->window.id;
      dock->drag.source_leaf = LDK_EDITOR_DOCK_INVALID_NODE;
      dock->drag.active = true;
      return;
    }
  }
}

//----------------------------------------------------------
// Dock targets
//----------------------------------------------------------

static LDKUIRect s_editor_dock_target_rect_absolute(
    LDKUIRect workspace, LDKEditorDockTarget target)
{
  float size = LDK_EDITOR_DOCK_TARGET_SIZE;
  float margin = 14.0f;
  float center_x = workspace.x + workspace.w * 0.5f;
  float center_y = workspace.y + workspace.h * 0.5f;

  switch (target)
  {
  case LDK_EDITOR_DOCK_TARGET_ABSOLUTE_TOP:
    return (LDKUIRect){
        center_x - size * 0.5f, workspace.y + margin, size, size};

  case LDK_EDITOR_DOCK_TARGET_ABSOLUTE_LEFT:
    return (LDKUIRect){
        workspace.x + margin, center_y - size * 0.5f, size, size};

  case LDK_EDITOR_DOCK_TARGET_ABSOLUTE_RIGHT:
    return (LDKUIRect){workspace.x + workspace.w - margin - size,
        center_y - size * 0.5f, size, size};

  case LDK_EDITOR_DOCK_TARGET_ABSOLUTE_BOTTOM:
    return (LDKUIRect){center_x - size * 0.5f,
        workspace.y + workspace.h - margin - size, size, size};

  default:
    return (LDKUIRect){0};
  }
}

static LDKUIRect s_editor_dock_target_rect_local(
    LDKUIRect leaf, LDKEditorDockTarget target)
{
  float size = LDK_EDITOR_DOCK_TARGET_SIZE;
  float step = size + LDK_EDITOR_DOCK_TARGET_GAP;
  float center_x = leaf.x + leaf.w * 0.5f;
  float center_y = leaf.y + leaf.h * 0.5f;
  LDKUIRect center = {
      center_x - size * 0.5f, center_y - size * 0.5f, size, size};

  switch (target)
  {
  case LDK_EDITOR_DOCK_TARGET_LOCAL_TOP:
    center.y -= step;
    break;

  case LDK_EDITOR_DOCK_TARGET_LOCAL_LEFT:
    center.x -= step;
    break;

  case LDK_EDITOR_DOCK_TARGET_LOCAL_RIGHT:
    center.x += step;
    break;

  case LDK_EDITOR_DOCK_TARGET_LOCAL_BOTTOM:
    center.y += step;
    break;

  case LDK_EDITOR_DOCK_TARGET_LOCAL_CENTER:
  default:
    break;
  }

  return center;
}

static LDKEditorIcon s_editor_dock_target_icon(LDKEditorDockTarget target)
{
  switch (target)
  {
  case LDK_EDITOR_DOCK_TARGET_ABSOLUTE_TOP:
  case LDK_EDITOR_DOCK_TARGET_LOCAL_TOP:
    return LDK_EDITOR_ICON_DOCK_TOP;
  case LDK_EDITOR_DOCK_TARGET_ABSOLUTE_LEFT:
  case LDK_EDITOR_DOCK_TARGET_LOCAL_LEFT:
    return LDK_EDITOR_ICON_DOCK_LEFT;
  case LDK_EDITOR_DOCK_TARGET_ABSOLUTE_RIGHT:
  case LDK_EDITOR_DOCK_TARGET_LOCAL_RIGHT:
    return LDK_EDITOR_ICON_DOCK_RIGHT;
  case LDK_EDITOR_DOCK_TARGET_ABSOLUTE_BOTTOM:
  case LDK_EDITOR_DOCK_TARGET_LOCAL_BOTTOM:
    return LDK_EDITOR_ICON_DOCK_BOTTOM;
  case LDK_EDITOR_DOCK_TARGET_LOCAL_CENTER:
    return LDK_EDITOR_ICON_DOCK_CENTER;
  default:
    return -1;
  }
}

static void s_editor_dock_target_evaluate(
    LDKEditorDockState *dock, LDKUIRect workspace, LDKUIPoint cursor)
{
  static const LDKEditorDockTarget absolute_targets[] = {
      LDK_EDITOR_DOCK_TARGET_ABSOLUTE_TOP, LDK_EDITOR_DOCK_TARGET_ABSOLUTE_LEFT,
      LDK_EDITOR_DOCK_TARGET_ABSOLUTE_RIGHT,
      LDK_EDITOR_DOCK_TARGET_ABSOLUTE_BOTTOM};
  static const LDKEditorDockTarget local_targets[] = {
      LDK_EDITOR_DOCK_TARGET_LOCAL_TOP, LDK_EDITOR_DOCK_TARGET_LOCAL_LEFT,
      LDK_EDITOR_DOCK_TARGET_LOCAL_CENTER, LDK_EDITOR_DOCK_TARGET_LOCAL_RIGHT,
      LDK_EDITOR_DOCK_TARGET_LOCAL_BOTTOM};

  dock->drag.target = LDK_EDITOR_DOCK_TARGET_NONE;
  dock->drag.target_leaf = s_editor_dock_leaf_at(dock, cursor);

  for (u32 i = 0; i < sizeof(absolute_targets) / sizeof(absolute_targets[0]);
      ++i)
  {
    LDKUIRect rect =
        s_editor_dock_target_rect_absolute(workspace, absolute_targets[i]);

    if (s_editor_dock_rect_contains(&rect, cursor.x, cursor.y))
    {
      dock->drag.target = absolute_targets[i];
    }
  }

  if (dock->drag.target_leaf == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return;
  }

  LDKUIRect leaf_rect = dock->nodes[dock->drag.target_leaf].rect;
  for (u32 i = 0; i < sizeof(local_targets) / sizeof(local_targets[0]); ++i)
  {
    LDKUIRect rect =
        s_editor_dock_target_rect_local(leaf_rect, local_targets[i]);

    if (s_editor_dock_rect_contains(&rect, cursor.x, cursor.y))
    {
      dock->drag.target = local_targets[i];
    }
  }
}

static void s_editor_dock_ui_window_bring_to_front(
    LDKUIContext *ui, LDKUIId window_id)
{
  if (ui == NULL || window_id == 0 || ui->windows == NULL)
  {
    return;
  }

  u32 count = x_array_ldk_ui_window_count(ui->windows);
  for (u32 i = 0; i < count; ++i)
  {
    LDKUIWindow *window = x_array_ldk_ui_window_get(ui->windows, i);
    if (window == NULL || window->id != window_id)
    {
      continue;
    }

    if (i + 1 < count)
    {
      LDKUIWindow saved = *window;
      x_array_ldk_ui_window_delete_at(ui->windows, i);
      x_array_ldk_ui_window_push(ui->windows, saved);
    }

    for (u32 z = 0; z < count; ++z)
    {
      LDKUIWindow *it = x_array_ldk_ui_window_get(ui->windows, z);
      if (it != NULL)
      {
        it->z_order = (i32)z;
      }
    }

    ui->next_z_order = (i32)count;
    return;
  }
}

static void s_editor_dock_floating_windows_bring_to_front(
    LDKEditorDockState *dock, LDKUIContext *ui)
{
  LDKUIId floating_window_ids[LDK_EDITOR_WINDOW_CAPACITY];
  u32 floating_window_count = 0;
  u32 ui_window_count = x_array_ldk_ui_window_count(ui->windows);

  for (u32 i = 0; i < ui_window_count; ++i)
  {
    const LDKUIWindow *ui_window =
        x_array_ldk_ui_window_get(ui->windows, i);

    for (u32 j = 0; j < dock->window_count; ++j)
    {
      const LDKEditorDockWindow *window = &dock->windows[j];
      if (window->open && window->leaf == LDK_EDITOR_DOCK_INVALID_NODE &&
          ui_window != NULL && window->ui_window_id == ui_window->id)
      {
        floating_window_ids[floating_window_count++] = ui_window->id;
        break;
      }
    }
  }

  for (u32 i = 0; i < floating_window_count; ++i)
  {
    s_editor_dock_ui_window_bring_to_front(ui, floating_window_ids[i]);
  }
}

static void s_editor_dock_target_overlay_disable(
    LDKEditorDockState *dock, LDKUIContext *ui)
{
  if (dock->target_overlay_window_id == 0 || ui == NULL || ui->windows == NULL)
  {
    return;
  }

  u32 count = x_array_ldk_ui_window_count(ui->windows);
  for (u32 i = 0; i < count; ++i)
  {
    LDKUIWindow *window = x_array_ldk_ui_window_get(ui->windows, i);

    if (window != NULL && window->id == dock->target_overlay_window_id)
    {
      window->rect = (LDKUIRect){0};
      window->title_bar_rect = (LDKUIRect){0};
      window->content_rect = (LDKUIRect){0};
      return;
    }
  }
}

static void s_editor_dock_targets_draw(
    LDKEditorDockState *dock, LDKEditorContext *editor, LDKUIRect workspace)
{
  static const LDKEditorDockTarget absolute_targets[] = {
      LDK_EDITOR_DOCK_TARGET_ABSOLUTE_TOP, LDK_EDITOR_DOCK_TARGET_ABSOLUTE_LEFT,
      LDK_EDITOR_DOCK_TARGET_ABSOLUTE_RIGHT,
      LDK_EDITOR_DOCK_TARGET_ABSOLUTE_BOTTOM};
  static const LDKEditorDockTarget local_targets[] = {
      LDK_EDITOR_DOCK_TARGET_LOCAL_TOP, LDK_EDITOR_DOCK_TARGET_LOCAL_LEFT,
      LDK_EDITOR_DOCK_TARGET_LOCAL_CENTER, LDK_EDITOR_DOCK_TARGET_LOCAL_RIGHT,
      LDK_EDITOR_DOCK_TARGET_LOCAL_BOTTOM};

  LDKUIContext *ui = &editor->ui;
  ldk_ui_begin_window_fixed(ui, "LDK Dock Targets", workspace,
      LDK_UI_WINDOW_NO_BG | LDK_UI_WINDOW_NO_PADDING);
  dock->target_overlay_window_id = ui->last_id;

  LDKUIIcon icon = {0};
  icon.color = ui->theme.colors[LDK_UI_COLOR_ICON_TINT];
  icon.size = ldk_sizef(24, 24);
  icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);

  for (u32 i = 0; i < sizeof(absolute_targets) / sizeof(absolute_targets[0]);
      ++i)
  {
    LDKEditorDockTarget target = absolute_targets[i];
    LDKUIRect rect = s_editor_dock_target_rect_absolute(workspace, target);
    LDKUIId id = (LDKUIId)(0xd0c00000u + (u32)target);

    icon.color = target == dock->drag.target
                     ? ui->theme.colors[LDK_UI_COLOR_FOCUS]
                     : ui->theme.colors[LDK_UI_COLOR_ICON_TINT];
    icon.uv = ldk_editor_icon_rects[s_editor_dock_target_icon(target)];

    ldk_ui_widget_icon_label(ui, id, icon, "", rect);
  }

  if (dock->drag.target_leaf != LDK_EDITOR_DOCK_INVALID_NODE)
  {
    LDKUIRect leaf_rect = dock->nodes[dock->drag.target_leaf].rect;

    for (u32 i = 0; i < sizeof(local_targets) / sizeof(local_targets[0]); ++i)
    {
      LDKEditorDockTarget target = local_targets[i];
      LDKUIRect rect = s_editor_dock_target_rect_local(leaf_rect, target);
      LDKUIId id = (LDKUIId)(0xd0c00000u + (u32)target);

      icon.color = target == dock->drag.target
                       ? ui->theme.colors[LDK_UI_COLOR_FOCUS]
                       : ui->theme.colors[LDK_UI_COLOR_ICON_TINT];
      icon.uv = ldk_editor_icon_rects[s_editor_dock_target_icon(target)];

      ldk_ui_widget_icon_label(ui, id, icon, "", rect);
    }
  }

  ldk_ui_end_window(ui);
  s_editor_dock_ui_window_bring_to_front(ui, dock->target_overlay_window_id);
}

static void s_editor_dock_active_drag_update(
    LDKEditorDockState *dock, LDKEditorContext *editor, LDKUIRect workspace)
{
  if (!dock->drag.active)
  {
    return;
  }

  LDKUIContext *ui = &editor->ui;
  LDKUIPoint cursor = s_editor_dock_cursor_get(ui);

  if (s_editor_dock_escape_down(ui))
  {
    s_editor_dock_target_overlay_disable(dock, ui);
    ldki_editor_dock_drag_reset(&dock->drag);
    return;
  }

  s_editor_dock_target_evaluate(dock, workspace, cursor);
  s_editor_dock_targets_draw(dock, editor, workspace);

  if (s_editor_dock_mouse_up(ui))
  {
    s_editor_dock_drop_commit(dock, &dock->drag, cursor);
    s_editor_dock_target_overlay_disable(dock, ui);
    ldki_editor_dock_drag_reset(&dock->drag);
  }
}

bool ldki_editor_window_is_focused(
    LDKEditorContext *editor, LDKEditorWindowId window_id)
{
  const LDKEditorDockWindow *window;

  if (editor == NULL || !s_editor_dock.initialized ||
      window_id == LDK_EDITOR_WINDOW_ID_INVALID)
  {
    return false;
  }

  window = ldki_editor_dock_window_get_const(&s_editor_dock, window_id);
  if (window == NULL || !window->open || window->ui_window_id == 0)
  {
    return false;
  }

  if (editor->game_view_expanded)
  {
    return window_id == LDK_EDITOR_WINDOW_GAME &&
        s_editor_dock.expanded_game_ui_id != 0 &&
        editor->ui.focused_window_id == s_editor_dock.expanded_game_ui_id;
  }

  if (window->auto_hide_edge != LDK_EDITOR_DOCK_PINNED)
    return s_editor_dock.auto_hide_active == window_id &&
        editor->ui.focused_window_id == window->ui_window_id;

  if (window->leaf != LDK_EDITOR_DOCK_INVALID_NODE)
  {
    const LDKEditorDockNode *node;

    if (window->leaf < 0 ||
        window->leaf >= LDK_EDITOR_DOCK_NODE_CAPACITY)
    {
      return false;
    }

    node = &s_editor_dock.nodes[window->leaf];
    if (!node->used ||
        node->type != LDK_EDITOR_DOCK_NODE_LEAF ||
        node->data.leaf.active_window != window_id)
    {
      return false;
    }
  }

  return editor->ui.focused_window_id == window->ui_window_id;
}

//----------------------------------------------------------
// Global dock shortcuts and window switcher
//----------------------------------------------------------

static void s_editor_dock_close_focused_window(LDKEditorContext *editor)
{
  // A Ctrl+Tab selection may be awaiting the next UI frame.
  const LDKEditorDockWindow *pending = ldki_editor_dock_window_get_const(
      &s_editor_dock, s_editor_dock.pending_focus_window);
  if (pending != NULL && pending->open)
  {
    ldki_editor_window_hide(pending->window.id);
    return;
  }

  i32 leaf = s_editor_dock_focused_leaf(&s_editor_dock);
  if (leaf != LDK_EDITOR_DOCK_INVALID_NODE)
  {
    LDKEditorWindowId window =
        s_editor_dock.nodes[leaf].data.leaf.active_window;
    if (ldki_editor_window_is_open(window))
    {
      ldki_editor_window_hide(window);
    }
    return;
  }

  for (u32 i = 0; i < s_editor_dock.window_count; ++i)
  {
    const LDKEditorDockWindow *window = &s_editor_dock.windows[i];
    if (ldki_editor_window_is_focused(editor, window->window.id))
    {
      ldki_editor_window_hide(window->window.id);
      return;
    }
  }
}

static u32 s_editor_window_switcher_collect(
    LDKEditorWindowId *windows, u32 *open_count)
{
  u32 count = 0;
  for (u32 i = 0; i < s_editor_dock.window_count; ++i)
  {
    const LDKEditorDockWindow *window = &s_editor_dock.windows[i];
    if (window->open)
    {
      windows[count++] = window->window.id;
    }
  }
  if (open_count != NULL)
  {
    *open_count = count;
  }
  for (u32 i = 0; i < s_editor_dock.window_count; ++i)
  {
    const LDKEditorDockWindow *window = &s_editor_dock.windows[i];
    if (!window->open)
    {
      windows[count++] = window->window.id;
    }
  }
  return count;
}

static void s_editor_window_switcher_overlay_hide(LDKUIContext *ui)
{
  if (s_editor_window_switcher.overlay_id != 0 && ui->windows != NULL)
  {
    for (u32 i = 0; i < x_array_ldk_ui_window_count(ui->windows); ++i)
    {
      LDKUIWindow *window = x_array_ldk_ui_window_get(ui->windows, i);
      if (window != NULL && window->id == s_editor_window_switcher.overlay_id)
      {
        // UI windows remain cached for a few frames after they stop drawing.
        // Remove the old rectangle from hit testing immediately.
        window->rect = (LDKUIRect){0};
        window->title_bar_rect = (LDKUIRect){0};
        window->content_rect = (LDKUIRect){0};
        break;
      }
    }
  }
  s_editor_window_switcher.overlay_id = 0;
}

void ldki_editor_dock_switcher_cancel(LDKEditorContext *editor)
{
  if (editor != NULL)
  {
    s_editor_window_switcher_overlay_hide(&editor->ui);
  }
  s_editor_window_switcher.active = false;
  s_editor_window_switcher.selected = LDK_EDITOR_WINDOW_ID_INVALID;
}

bool ldki_editor_dock_switcher_key(
    LDKEditorContext *editor, const LDKKeyboardEvent *key)
{
  if (editor == NULL || key == NULL || !s_editor_dock.initialized)
  {
    return false;
  }

  if (s_editor_window_switcher.active)
  {
    s_editor_window_switcher.key_consumed = true;
    if (!key->ctrl_is_down)
    {
      LDKEditorWindowId selected = s_editor_window_switcher.selected;
      ldki_editor_dock_switcher_cancel(editor);
      ldki_editor_window_show(selected);
      return true;
    }
    if (key->type == LDK_KEYBOARD_EVENT_KEY_DOWN &&
        key->keyCode == LDK_KEYCODE_ESCAPE)
    {
      ldki_editor_dock_switcher_cancel(editor);
      return true;
    }
    if (key->type != LDK_KEYBOARD_EVENT_KEY_DOWN ||
        key->keyCode != LDK_KEYCODE_TAB)
    {
      return true;
    }
  }
  else if (key->ctrl_is_down && !key->shift_is_down && !key->alt_is_down &&
      key->keyCode == LDK_KEYCODE_W && !editor->game_only_active)
  {
    s_editor_window_switcher.close_key_consumed = true;
    // Do not close successive windows when W is held down.
    if (key->type == LDK_KEYBOARD_EVENT_KEY_DOWN)
    {
      s_editor_dock_close_focused_window(editor);
    }
    return true;
  }
  else if (!key->ctrl_is_down || key->alt_is_down ||
      key->type != LDK_KEYBOARD_EVENT_KEY_DOWN ||
      key->keyCode != LDK_KEYCODE_TAB)
  {
    return false;
  }

  LDKEditorWindowId windows[LDK_EDITOR_WINDOW_CAPACITY];
  u32 count = s_editor_window_switcher_collect(windows, NULL);
  s_editor_window_switcher.key_consumed = true;
  if (count == 0)
  {
    ldki_editor_dock_switcher_cancel(editor);
    return true;
  }

  if (!s_editor_window_switcher.active)
  {
    s_editor_window_switcher.selected = LDK_EDITOR_WINDOW_ID_INVALID;
    for (u32 i = 0; i < count; ++i)
    {
      if (ldki_editor_window_is_focused(editor, windows[i]))
      {
        s_editor_window_switcher.selected = windows[i];
        break;
      }
    }
    ldk_ui_close_all_popups(&editor->ui);
    // The overlay owns input until Ctrl is released. Do not retain a
    // mouse capture whose release may be masked by the switcher.
    editor->ui.active_id = 0;
    s_editor_window_switcher.active = true;
  }

  // Use registry order within each group and stable editor window IDs.
  // Inactive dock tabs share the UI window of the active tab.
  u32 index = 0;
  for (; index < count; ++index)
  {
    if (windows[index] == s_editor_window_switcher.selected)
    {
      break;
    }
  }
  if (index < count)
  {
    index = (index + 1u) % count;
  }
  else
  {
    index = 0;
  }
  s_editor_window_switcher.selected = windows[index];
  return true;
}

void ldki_editor_dock_switcher_filter_input(LDKEditorContext *editor,
    LDKKeyboardState *keyboard, LDKMouseState *mouse)
{
  if (s_editor_window_switcher.active)
  {
    memset(keyboard->key, 0, sizeof(keyboard->key));
    memset(mouse->button, 0, sizeof(mouse->button));
    mouse->wheel_delta = 0;
    editor->text_input_state.codepoint_count = 0;
  }
  else if (s_editor_window_switcher.key_consumed)
  {
    // Ctrl and Tab can both be released before the next UI frame.
    // Do not let the normal UI tab traversal run in that frame.
    keyboard->key[LDK_KEYCODE_TAB] = 0;
    keyboard->key[LDK_KEYCODE_ESCAPE] = 0;
  }
  if (s_editor_window_switcher.close_key_consumed)
  {
    keyboard->key[LDK_KEYCODE_W] = 0;
  }
  s_editor_window_switcher.close_key_consumed = false;
  s_editor_window_switcher.key_consumed = false;
}

void ldki_editor_dock_switcher_draw(LDKEditorContext *editor)
{
  if (!s_editor_window_switcher.active)
  {
    return;
  }

  LDKUIContext *ui = &editor->ui;
  LDKEditorWindowId windows[LDK_EDITOR_WINDOW_CAPACITY];
  u32 open_count = 0;
  u32 count = s_editor_window_switcher_collect(windows, &open_count);
  if (count == 0)
  {
    ldki_editor_dock_switcher_cancel(editor);
    return;
  }

  u32 selected = 0;
  for (u32 i = 0; i < count; ++i)
  {
    if (windows[i] == s_editor_window_switcher.selected)
    {
      selected = i;
      break;
    }
  }
  s_editor_window_switcher.selected = windows[selected];

  const float padding = 12.0f;
  const float row_height = ldki_editor_bar_control_height(ui) + 4.0f;
  const float available_width = ui->viewport.w - 2.0f * padding;
  const float available_height = ui->viewport.h - 2.0f * padding;
  const float overhead = 2.0f * padding + 2.0f * row_height;
  if (available_width <= 4.0f * padding ||
      available_height < overhead + row_height)
  {
    s_editor_window_switcher_overlay_hide(ui);
    return;
  }

  // Reserve space for the group separator when both groups are present.
  const float separator_height = open_count > 0 && open_count < count &&
          available_height >= overhead + row_height + 9.0f
      ? 9.0f
      : 0.0f;
  u32 visible = count;
  if (overhead + separator_height + (float)visible * row_height >
      available_height)
  {
    visible = (u32)((available_height - overhead - separator_height) /
        row_height);
  }
  u32 first = selected >= visible ? selected - visible + 1u : 0u;
  bool separator_visible = separator_height > 0.0f &&
      first <= open_count && open_count < first + visible;

  float width = 300.0f;
  for (u32 i = 0; i < count; ++i)
  {
    const LDKEditorDockWindow *window =
        ldki_editor_dock_window_get_const(&s_editor_dock, windows[i]);
    float name_width = ldk_ttf_measure_text_cstr(ui->font,
        window->window.title).w + 4.0f * padding;
    if (name_width > width)
    {
      width = name_width;
    }
  }
  width = fminf(width, available_width);
  float height = overhead + (float)visible * row_height +
      (separator_visible ? separator_height : 0.0f);
  LDKUIRect rect = {ui->viewport.x + (ui->viewport.w - width) * 0.5f,
      ui->viewport.y + (ui->viewport.h - height) * 0.5f, width, height};

  // The overlay is not a dock window and must not steal keyboard focus.
  LDKUIId focused_window = ui->focused_window_id;
  LDKUIId focused_item = ui->focused_id;
  LDKUIId active_window = ui->active_window_id;
  s_editor_window_switcher_overlay_hide(ui);
  ldk_ui_begin_window_fixed(ui, "LDK Window Switcher", rect,
      LDK_UI_WINDOW_BORDER | LDK_UI_WINDOW_NO_PADDING);
  if (ui->current_window == NULL)
  {
    return;
  }
  s_editor_window_switcher.overlay_id = ui->current_window->id;

  LDKUIRect row = {rect.x + padding, rect.y + padding,
      rect.w - 2.0f * padding, row_height};
  ldk_ui_widget_label(ui, 0x53574900u, "Switch Window", row);
  row.y += row_height;
  for (u32 i = first; i < first + visible; ++i)
  {
    if (separator_visible && i == open_count)
    {
      rgba32 previous_bg = ui->theme.colors[LDK_UI_COLOR_PANEL_BG];
      float previous_border_size = ui->theme.control_border_size;
      ui->theme.colors[LDK_UI_COLOR_PANEL_BG] =
          ui->theme.colors[LDK_UI_COLOR_SEPARATOR];
      ui->theme.control_border_size = 0.0f;
      LDKUIRect line = row;
      line.y += (separator_height - 1.0f) * 0.5f;
      line.h = 1.0f;
      ldk_ui_widget_panel(ui, 0x53574d00u, line);
      ui->theme.colors[LDK_UI_COLOR_PANEL_BG] = previous_bg;
      ui->theme.control_border_size = previous_border_size;
      row.y += separator_height;
    }
    const LDKEditorDockWindow *window =
        ldki_editor_dock_window_get_const(&s_editor_dock, windows[i]);
    LDKUIRect label = row;
    label.x += padding;
    label.w -= 2.0f * padding;
    if (i == selected)
    {
      rgba32 previous_bg = ui->theme.colors[LDK_UI_COLOR_PANEL_BG];
      rgba32 previous_text = ui->theme.colors[LDK_UI_COLOR_TEXT];
      ui->theme.colors[LDK_UI_COLOR_PANEL_BG] =
          ui->theme.colors[LDK_UI_COLOR_CONTROL_BG_ACTIVE];
      ui->theme.colors[LDK_UI_COLOR_TEXT] =
          ui->theme.colors[LDK_UI_COLOR_CONTROL_TEXT_ACTIVE];
      ldk_ui_widget_panel(ui, 0x53574a00u + i, row);
      ldk_ui_widget_label(ui, 0x53574b00u + i, window->window.title, label);
      ui->theme.colors[LDK_UI_COLOR_PANEL_BG] = previous_bg;
      ui->theme.colors[LDK_UI_COLOR_TEXT] = previous_text;
    }
    else
    {
      ldk_ui_widget_label(ui, 0x53574b00u + i, window->window.title, label);
    }
    row.y += row_height;
  }

  char hint[64];
  snprintf(hint, sizeof(hint), "%u / %u   |   Release Ctrl to %s",
      selected + 1u, count, selected < open_count ? "focus" : "open");
  ldk_ui_widget_label(ui, 0x53574c00u, hint, row);
  ldk_ui_end_window(ui);
  s_editor_dock_ui_window_bring_to_front(ui,
      s_editor_window_switcher.overlay_id);
  ui->focused_window_id = focused_window;
  ui->focused_id = focused_item;
  ui->active_window_id = active_window;
}

//----------------------------------------------------------
// Lifecycle
//----------------------------------------------------------

static void s_editor_dock_layout_reset_preserving_windows(
    LDKEditorDockState *dock)
{
  LDKEditorDockWindow windows[LDK_EDITOR_WINDOW_CAPACITY];
  u32 window_count = dock->window_count;

  if (window_count > 0)
  {
    memcpy(windows, dock->windows, sizeof(LDKEditorDockWindow) * window_count);
  }

  *dock = (LDKEditorDockState){.root = LDK_EDITOR_DOCK_INVALID_NODE,
      .last_focused_leaf = LDK_EDITOR_DOCK_INVALID_NODE};

  if (window_count > 0)
  {
    memcpy(dock->windows, windows, sizeof(LDKEditorDockWindow) * window_count);
  }

  dock->window_count = window_count;
  dock->inspector.enabled = true;

  for (u32 i = 0; i < dock->window_count; ++i)
  {
    dock->windows[i].leaf = LDK_EDITOR_DOCK_INVALID_NODE;
    dock->windows[i].ui_window_id = 0;
    dock->windows[i].auto_hide_edge = LDK_EDITOR_DOCK_PINNED;
    dock->windows[i].auto_hide_preferred_edge = LDK_EDITOR_DOCK_PINNED;
    dock->windows[i].auto_hide_extent = 0.0f;
  }

  ldki_editor_dock_drag_reset(&dock->drag);
  ldki_editor_dock_resize_reset(&dock->resize);
}

bool ldki_editor_dock_init(LDKEditorContext *editor)
{
  if (editor == NULL)
  {
    return false;
  }

  LDKEditorDockState *dock = &s_editor_dock;
  s_editor_dock_layout_reset_preserving_windows(dock);
  dock->editor = editor;
  if (!ldki_editor_dock_windows_initialize(editor, dock))
  {
    return false;
  }

  dock->initialized = true;
  return true;
}

/* Edge rails reserve only their own thickness; flyouts overlay the remaining
 * workspace and never modify the tree or the split ratios. */
#define LDK_EDITOR_DOCK_RAIL_SIZE 28.0f

static LDKUIRect s_editor_dock_rails_layout(const LDKEditorDockState *dock,
    LDKUIRect workspace, LDKUIRect rails[3])
{
  bool used[3] = {false};
  for (u32 i = 0; i < dock->window_count; ++i)
  {
    const LDKEditorDockWindow *window = &dock->windows[i];
    if (window->open && window->leaf != LDK_EDITOR_DOCK_INVALID_NODE &&
        window->auto_hide_edge >= LDK_EDITOR_DOCK_AUTO_HIDE_LEFT &&
        window->auto_hide_edge <= LDK_EDITOR_DOCK_AUTO_HIDE_BOTTOM)
      used[window->auto_hide_edge - 1] = true;
  }
  float width = fminf(LDK_EDITOR_DOCK_RAIL_SIZE, workspace.w / 3.0f);
  float height = fminf(LDK_EDITOR_DOCK_RAIL_SIZE, workspace.h / 2.0f);
  if (used[2])
  {
    workspace.h -= height;
    rails[2] = (LDKUIRect){workspace.x, workspace.y + workspace.h,
        workspace.w, height};
  }
  if (used[0])
  {
    rails[0] = (LDKUIRect){workspace.x, workspace.y, width, workspace.h};
    workspace.x += width;
    workspace.w -= width;
  }
  if (used[1])
  {
    workspace.w -= width;
    rails[1] = (LDKUIRect){workspace.x + workspace.w, workspace.y,
        width, workspace.h};
  }
  return workspace;
}

static void s_editor_dock_rails_draw(LDKEditorDockState *dock,
    LDKUIContext *ui, const LDKUIRect rails[3])
{
  static const char *titles[] = {"Dock Rail Left", "Dock Rail Right",
      "Dock Rail Bottom"};
  for (u32 edge = 0; edge < 3; ++edge)
  {
    LDKUIRect rail = rails[edge];
    if (rail.w <= 0.0f || rail.h <= 0.0f)
    {
      s_editor_dock_ui_window_deactivate(ui, dock->auto_hide_rail_ids[edge]);
      dock->auto_hide_rail_ids[edge] = 0;
      continue;
    }

    LDKEditorDockWindow *windows[LDK_EDITOR_WINDOW_CAPACITY];
    float lengths[LDK_EDITOR_WINDOW_CAPACITY];
    float total = 0.0f;
    u32 count = 0;
    for (u32 i = 0; i < dock->window_count; ++i)
    {
      LDKEditorDockWindow *window = &dock->windows[i];
      if (!window->open || window->leaf == LDK_EDITOR_DOCK_INVALID_NODE ||
          (u32)window->auto_hide_edge != edge + 1)
        continue;
      windows[count] = window;
      lengths[count] = fmaxf(28.0f,
          ldk_ttf_measure_text_cstr(ui->font, window->window.title).w + 16.0f);
      total += lengths[count++];
    }

    ldk_ui_push_id_cstr(ui, titles[edge]);
    ui->stable_next_item_id = true;
    ldk_ui_begin_window_fixed(ui, titles[edge], rail, LDK_UI_WINDOW_NO_PADDING);
    ldk_ui_pop_id(ui);
    dock->auto_hide_rail_ids[edge] = ui->last_id;
    float available = edge == 2 ? rail.w : rail.h;
    float offset = 0.0f;
    u32 visible_count = count;
    if (total > available)
    {
      // Preserve readable labels. A menu exposes every remaining tab.
      visible_count = 0;
      float used = 0.0f;
      while (visible_count < count &&
          used + lengths[visible_count] + 28.0f <= available)
        used += lengths[visible_count++];
    }
    for (u32 i = 0; i < visible_count; ++i)
    {
      LDKEditorDockWindow *window = windows[i];
      LDKUIRect rect = rail;
      if (edge == 2)
      {
        rect.x += offset;
        rect.w = lengths[i];
      }
      else
      {
        rect.y += offset;
        rect.h = lengths[i];
      }
      offset += lengths[i];
      if (ldk_ui_widget_edge_label(ui, window->window.id, window->window.title,
              edge == 0 ? -1 : edge == 1 ? 1 : 0,
              dock->auto_hide_active == window->window.id, rect))
      {
        s_editor_dock_auto_hide_open(dock, window->window.id);
      }
      LDKUIId context_id = window->window.id ^ 0x444F4843u;
      if (context_id == 0)
        context_id = 1;
      LDKUIPoint cursor = s_editor_dock_cursor_get(ui);
      if (ui->mouse != NULL && ui->current_window != NULL &&
          ui->hovered_window_id == ui->current_window->id &&
          ldk_os_mouse_button_down((LDKMouseState *)ui->mouse,
              LDK_MOUSE_BUTTON_RIGHT) &&
          s_editor_dock_rect_contains(&rect, cursor.x, cursor.y) &&
          !s_editor_dock_pointer_over_popup(ui, cursor))
      {
        ldk_ui_close_all_popups(ui);
        ldk_ui_open_popup_at(ui, context_id, cursor);
      }
      if (ldk_ui_begin_popup(ui, context_id))
      {
        s_editor_dock_tab_context_menu(ui, window->window.id, dock);
        ldk_ui_end_popup(ui);
      }
    }
    if (visible_count < count)
    {
      LDKUIRect more = rail;
      if (edge == 2)
      {
        more.x += offset;
        more.w = fminf(28.0f, available - offset);
      }
      else
      {
        more.y += offset;
        more.h = fminf(28.0f, available - offset);
      }
      LDKUIId button_id = (LDKUIId)(0x444F4800u + edge);
      LDKUIId popup_id = (LDKUIId)(0x444F4810u + edge);
      if (ldk_ui_widget_button_flat(ui, button_id, "...", more))
      {
        LDKUIPoint pos = {edge == 1 ? rail.x - 180.0f : rail.x + rail.w,
            edge == 2 ? rail.y - 180.0f : more.y};
        if (edge == 2)
          pos.x = more.x;
        ldk_ui_open_popup_at(ui, popup_id, pos);
      }
      if (ldk_ui_begin_popup(ui, popup_id))
      {
        for (u32 i = visible_count; i < count; ++i)
        {
          ldk_ui_push_id_u32(ui, windows[i]->window.id);
          if (ldk_ui_button_flat(ui, windows[i]->window.title))
          {
            s_editor_dock_auto_hide_open(dock, windows[i]->window.id);
            ldk_ui_close_current_popup(ui);
          }
          ldk_ui_pop_id(ui);
        }
        ldk_ui_end_popup(ui);
      }
    }
    ldk_ui_end_window(ui);
    s_editor_dock_ui_window_bring_to_front(ui, dock->auto_hide_rail_ids[edge]);
  }
}

static void s_editor_dock_auto_hide_draw(LDKEditorDockState *dock,
    LDKEditorContext *editor, LDKUIRect workspace)
{
  LDKEditorDockWindow *window =
      ldki_editor_dock_window_get(dock, dock->auto_hide_active);
  if (window == NULL || !window->open ||
      window->auto_hide_edge == LDK_EDITOR_DOCK_PINNED ||
      window->leaf == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    s_editor_dock_auto_hide_collapse(dock);
    return;
  }
  LDKUIContext *ui = &editor->ui;
  LDKUIRect rect = workspace;
  bool bottom = window->auto_hide_edge == LDK_EDITOR_DOCK_AUTO_HIDE_BOTTOM;
  float space = bottom ? workspace.h : workspace.w;
  float extent = window->auto_hide_extent > 0.0f ?
      window->auto_hide_extent : space * 0.4f;
  extent = fminf(fmaxf(extent, 150.0f), space * 0.9f);
  if (bottom)
  {
    rect.h = extent;
    rect.y += workspace.h - extent;
  }
  else
  {
    rect.w = extent;
    if (window->auto_hide_edge == LDK_EDITOR_DOCK_AUTO_HIDE_RIGHT)
      rect.x += workspace.w - extent;
  }
  if (rect.w <= 0.0f || rect.h <= 0.0f)
    return;

  char name[48];
  snprintf(name, sizeof(name), "Dock Auto Hide %u", window->window.id);
  ldk_ui_push_id_cstr(ui, name);
  ui->stable_next_item_id = true;
  ldk_ui_begin_window_fixed(ui, name, rect,
      LDK_UI_WINDOW_BORDER | LDK_UI_WINDOW_NO_PADDING);
  ldk_ui_pop_id(ui);
  window->ui_window_id = ui->last_id;
  dock->auto_hide_ui_id = ui->last_id;
  dock->auto_hide_rect = rect;

  // A normal tab header preserves the same content layout as pinned docks.
  LDKUITabBarItem item = {.id = window->window.id, .label = window->window.title};
  ldk_ui_tab_bar_pinnable_context(ui, &item, 1, 0, 52.0f, NULL,
      s_editor_dock_tab_context_menu, dock);
  LDKUIRect header = ldk_ui_last_rect(ui);
  LDKUIRect close = {header.x + header.w - 24.0f - LDK_UI_DEFAULT_PADDING,
      header.y + (LDK_UI_TAB_BAR_TAB_HEIGHT - LDK_UI_DEFAULT_CONTROL_HEIGHT)*0.5f,
      24.0f, LDK_UI_DEFAULT_CONTROL_HEIGHT};
  LDKUIRect pin = close;
  pin.x -= 24.0f;
  bool repin = ldk_ui_widget_pin_button(ui, 0x444F4820u, false, pin);
  LDKUIIcon icon = {0};
  icon.color = ui->theme.colors[LDK_UI_COLOR_ICON_TINT];
  icon.size = ldk_sizef(8, 8);
  icon.texture = ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_CLOSE];
  bool closed = ldk_ui_widget_icon_button_flat(ui, 0x444F4821u, icon, NULL, close);
  LDKEditorWindowId id = window->window.id;
  ldki_editor_dock_window_content_draw(dock, editor, id);
  ldk_ui_end_window(ui);
  if (closed)
    ldki_editor_window_hide(id);
  else if (repin)
  {
    dock->pin_requested = id;
    dock->pin_requested_edge = LDK_EDITOR_DOCK_PINNED;
  }
}

static void s_editor_dock_auto_hide_focus_update(LDKEditorDockState *dock,
    LDKUIContext *ui, const LDKUIRect rails[3])
{
  if (dock->auto_hide_active == LDK_EDITOR_WINDOW_ID_INVALID ||
      dock->pending_focus_window == dock->auto_hide_active)
    return;
  // Menus and combo boxes belonging to the flyout must remain usable.
  if (ui->open_popups != NULL && !x_array_ldk_ui_id_is_empty(ui->open_popups))
    return;
  LDKUIPoint cursor = s_editor_dock_cursor_get(ui);
  bool outside_click = s_editor_dock_mouse_down(ui) &&
      !s_editor_dock_rect_contains(&dock->auto_hide_rect, cursor.x, cursor.y);
  if (outside_click)
  {
    for (u32 i = 0; i < 3; ++i)
      if (s_editor_dock_rect_contains(&rails[i], cursor.x, cursor.y))
        return; // A rail press will select the next flyout on release.
  }
  if (outside_click ||
      (dock->auto_hide_ui_id != 0 && ui->focused_window_id != dock->auto_hide_ui_id))
    s_editor_dock_auto_hide_collapse(dock);
}

static bool s_editor_dock_expanded_game_draw(LDKEditorDockState *dock,
    LDKEditorContext *editor, LDKUIRect workspace)
{
  LDKUIContext *ui = &editor->ui;
  LDKEditorDockWindow *game =
      ldki_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_GAME);

  if (editor->game_view_expanded && (game == NULL || !game->open))
  {
    ldki_editor_game_view_expanded_set(editor, false);
  }

  if (!editor->game_view_expanded)
  {
    if (dock->expanded_game_ui_id != 0)
    {
      s_editor_dock_ui_window_deactivate(ui, dock->expanded_game_ui_id);
      if (game != NULL)
      {
        game->ui_window_id = 0;
      }
      dock->expanded_game_ui_id = 0;
    }
    return false;
  }

  if (dock->expanded_game_ui_id == 0)
  {
    /* Deactivate the previous UI windows, including cached hit regions.
     * Their dock nodes, floating rectangles and auto-hide edges stay intact. */
    ldki_editor_dock_auto_hide_reset(dock);
    for (u32 i = 0; i < dock->window_count; ++i)
    {
      LDKEditorDockWindow *window = &dock->windows[i];
      s_editor_dock_ui_window_deactivate(ui, window->ui_window_id);
      window->ui_window_id = 0;
    }
    for (i32 i = 0; i < LDK_EDITOR_DOCK_NODE_CAPACITY; ++i)
    {
      LDKEditorDockNode *node = &dock->nodes[i];
      if (node->used && node->type == LDK_EDITOR_DOCK_NODE_LEAF)
      {
        node->data.leaf.ui_window_id = 0;
        node->data.leaf.tab_bar_rect_valid = false;
        node->data.leaf.pressed_window = LDK_EDITOR_WINDOW_ID_INVALID;
      }
    }

    s_editor_dock_target_overlay_disable(dock, ui);
    ldki_editor_dock_drag_reset(&dock->drag);
    ldki_editor_dock_resize_reset(&dock->resize);
    dock->pin_requested = LDK_EDITOR_WINDOW_ID_INVALID;
    dock->pin_requested_edge = LDK_EDITOR_DOCK_PINNED;
    dock->pending_focus_window = LDK_EDITOR_WINDOW_GAME;
  }

  ldk_ui_push_id_cstr(ui, "Dock Expanded Game");
  ui->stable_next_item_id = true;
  ldk_ui_begin_window_fixed(ui, "GAME", workspace,
      LDK_UI_WINDOW_BORDER | LDK_UI_WINDOW_TITLE_BAR |
          LDK_UI_WINDOW_NO_PADDING);
  ldk_ui_pop_id(ui);
  dock->expanded_game_ui_id = ui->last_id;
  game->ui_window_id = dock->expanded_game_ui_id;
  ldki_editor_dock_window_content_draw(dock, editor, game->window.id);
  ldk_ui_end_window(ui);
  return true;
}

void ldki_editor_dock_update(LDKEditorContext *editor)
{
  LDKEditorDockState *dock = &s_editor_dock;
  if (editor == NULL || !dock->initialized)
  {
    return;
  }

  LDKUIContext *ui = &editor->ui;
  LDKUIRect full_workspace = s_editor_dock_workspace_rect(ui);
  if (s_editor_dock_expanded_game_draw(dock, editor, full_workspace))
  {
    return;
  }

  LDKUIRect rails[3] = {0};
  LDKUIRect workspace = s_editor_dock_rails_layout(dock, full_workspace, rails);
  s_editor_dock_auto_hide_focus_update(dock, ui, rails);

  if (dock->root != LDK_EDITOR_DOCK_INVALID_NODE)
  {
    s_editor_dock_layout_node(dock, dock->root, workspace);
  }

  if (!s_editor_dock_rect_contains(&dock->auto_hide_rect,
          s_editor_dock_cursor_get(ui).x, s_editor_dock_cursor_get(ui).y))
    s_editor_dock_pointer_focus_update(dock, ui);
  s_editor_dock_windows_draw(dock, editor);
  s_editor_dock_rails_draw(dock, ui, rails);
  s_editor_dock_auto_hide_draw(dock, editor, workspace);

  /* Flyout focus is committed at the end of the editor UI build. Windows
   * submitted after the dock (menubar, status, etc.) may be newly created
   * when the number of submitted dock windows changes and steal UI focus. */
  if (dock->pending_focus_window != LDK_EDITOR_WINDOW_ID_INVALID &&
      dock->pending_focus_window != dock->auto_hide_active)
  {
    LDKEditorDockWindow *window =
        ldki_editor_dock_window_get(dock, dock->pending_focus_window);
    if (window == NULL || !window->open)
    {
      dock->pending_focus_window = LDK_EDITOR_WINDOW_ID_INVALID;
    }
    else
    {
      LDKUIId ui_window_id = window->ui_window_id;
      if (window->leaf != LDK_EDITOR_DOCK_INVALID_NODE &&
          window->auto_hide_edge == LDK_EDITOR_DOCK_PINNED)
      {
        ui_window_id = dock->nodes[window->leaf].data.leaf.ui_window_id;
      }
      if (ldk_ui_window_focus(ui, ui_window_id))
      {
        dock->pending_focus_window = LDK_EDITOR_WINDOW_ID_INVALID;
      }
    }
  }

  /* A click may also switch the active tab within a leaf. Retain its new
   * stable window ID without treating implicit UI focus as user intent. */
  if (s_editor_dock_mouse_down(ui))
  {
    i32 focused_leaf = s_editor_dock_focused_leaf(dock);
    if (focused_leaf != LDK_EDITOR_DOCK_INVALID_NODE &&
        focused_leaf == dock->last_focused_leaf)
    {
      s_editor_dock_remember_leaf(dock, focused_leaf);
    }
  }

  /* Floating tools always render above the docked workspace. */
  s_editor_dock_floating_windows_bring_to_front(dock, ui);
  s_editor_dock_ui_window_bring_to_front(ui, dock->auto_hide_ui_id);

  if (dock->pin_requested != LDK_EDITOR_WINDOW_ID_INVALID)
  {
    LDKEditorWindowId id = dock->pin_requested;
    LDKEditorDockAutoHideEdge edge = dock->pin_requested_edge;
    dock->pin_requested = LDK_EDITOR_WINDOW_ID_INVALID;
    dock->pin_requested_edge = LDK_EDITOR_DOCK_PINNED;
    if (s_editor_dock_auto_hide_edge_valid(edge))
      s_editor_dock_hide_to_edge(dock, ldki_editor_dock_window_get(dock, id),
          edge, true);
    else
      s_editor_dock_pin_toggle(dock, id, full_workspace);
    return;
  }

  LDKUIPoint cursor = s_editor_dock_cursor_get(ui);
  if (!dock->drag.active && !dock->drag.pending && !dock->resize.active &&
      s_editor_dock_rect_contains(&dock->auto_hide_rect, cursor.x, cursor.y))
    return;

  bool split_resizing = s_editor_dock_split_resize_update(dock, ui);
  if (!split_resizing)
  {
    s_editor_dock_tab_drag_update(dock, ui);
    s_editor_dock_floating_drag_update(dock, ui);
    s_editor_dock_active_drag_update(dock, editor, workspace);
  }
}

void ldki_editor_dock_frame_end(LDKEditorContext *editor)
{
  LDKEditorDockState *dock = &s_editor_dock;
  if (editor == NULL || !dock->initialized)
    return;

  if (editor->game_view_expanded)
  {
    if (dock->pending_focus_window == LDK_EDITOR_WINDOW_GAME &&
        dock->expanded_game_ui_id != 0 &&
        ldk_ui_window_focus(&editor->ui, dock->expanded_game_ui_id))
      dock->pending_focus_window = LDK_EDITOR_WINDOW_ID_INVALID;
    return;
  }

  if (dock->auto_hide_active == LDK_EDITOR_WINDOW_ID_INVALID ||
      dock->pending_focus_window != dock->auto_hide_active)
    return;

  LDKEditorDockWindow *window =
      ldki_editor_dock_window_get(dock, dock->auto_hide_active);
  if (window == NULL || !window->open ||
      window->auto_hide_edge == LDK_EDITOR_DOCK_PINNED ||
      window->leaf == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    s_editor_dock_auto_hide_collapse(dock);
    return;
  }

  /* Commit this explicit activation only once, after all UI windows have
   * been submitted. If activation was requested after dock drawing, the
   * flyout is not submitted yet; keep the request for the next frame. */
  if (window->ui_window_id != 0 &&
      window->ui_window_id == dock->auto_hide_ui_id &&
      ldk_ui_window_focus(&editor->ui, window->ui_window_id))
    dock->pending_focus_window = LDK_EDITOR_WINDOW_ID_INVALID;
}

void ldki_editor_dock_terminate(LDKEditorContext *editor)
{
  ldki_editor_dock_switcher_cancel(editor);
  s_editor_window_switcher.key_consumed = false;
  s_editor_window_switcher.close_key_consumed = false;
  ldki_editor_dock_windows_terminate(editor);
  s_editor_dock = (LDKEditorDockState){.root = LDK_EDITOR_DOCK_INVALID_NODE};
  ldki_editor_dock_layout_terminate();
}
