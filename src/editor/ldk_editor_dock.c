#include "../ldk_stdx.h"
#include "ldk_editor_internal.h"
#include "ldk_editor_settings.h"
#include "ldk_editor_project_window.h"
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

#ifndef LDK_EDITOR_DOCK_NODE_CAPACITY
#define LDK_EDITOR_DOCK_NODE_CAPACITY 32
#endif

#ifndef LDK_EDITOR_WINDOW_CAPACITY
#define LDK_EDITOR_WINDOW_CAPACITY 64
#endif

#ifndef LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY
#define LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY 16
#endif

#ifndef LDK_EDITOR_DOCK_LAYOUT_CAPACITY
#define LDK_EDITOR_DOCK_LAYOUT_CAPACITY 16
#endif

#ifndef LDK_EDITOR_DOCK_LAYOUT_NAME_CAPACITY
#define LDK_EDITOR_DOCK_LAYOUT_NAME_CAPACITY 64
#endif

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

#define LDK_EDITOR_DOCK_INVALID_NODE (-1)
#define LDK_EDITOR_DOCK_INVALID_LAYOUT UINT32_MAX
#define LDK_EDITOR_WINDOW_ID_INVALID ((LDKEditorWindowId)0)
#define LDK_EDITOR_DOCK_TML_VERSION 1


#define LDK_EDITOR_DOCK_SIZE_MAX 0.95f
#define LDK_EDITOR_DOCK_SIZE_MIN 0.05f

#define LDK_EDITOR_DOCK_FILE "%APPDATA%//ldk//layout.tml"

enum
{
  LDK_EDITOR_PROJECT_EXPLORER_INITIAL_CAPACITY = 32,
  LDK_EDITOR_PROJECT_EXPLORER_TREE_ICON_SIZE = 20,
  LDK_EDITOR_PROJECT_EXPLORER_MIN_ICON_SIZE = 20
};

typedef enum LDKEditorDockNodeType
{
  LDK_EDITOR_DOCK_NODE_NONE = 0,
  LDK_EDITOR_DOCK_NODE_LEAF,
  LDK_EDITOR_DOCK_NODE_SPLIT
} LDKEditorDockNodeType;

typedef enum LDKEditorDockSplitAxis
{
  LDK_EDITOR_DOCK_SPLIT_HORIZONTAL = 0,
  LDK_EDITOR_DOCK_SPLIT_VERTICAL
} LDKEditorDockSplitAxis;

typedef enum LDKEditorDockTarget
{
  LDK_EDITOR_DOCK_TARGET_NONE = 0,

  LDK_EDITOR_DOCK_TARGET_ABSOLUTE_TOP,
  LDK_EDITOR_DOCK_TARGET_ABSOLUTE_LEFT,
  LDK_EDITOR_DOCK_TARGET_ABSOLUTE_RIGHT,
  LDK_EDITOR_DOCK_TARGET_ABSOLUTE_BOTTOM,

  LDK_EDITOR_DOCK_TARGET_LOCAL_TOP,
  LDK_EDITOR_DOCK_TARGET_LOCAL_LEFT,
  LDK_EDITOR_DOCK_TARGET_LOCAL_CENTER,
  LDK_EDITOR_DOCK_TARGET_LOCAL_RIGHT,
  LDK_EDITOR_DOCK_TARGET_LOCAL_BOTTOM
} LDKEditorDockTarget;

typedef struct LDKEditorDockWindow
{
  LDKEditorWindow window;
  LDKUIRect floating_rect;
  LDKUIId ui_window_id;
  i32 leaf;
  bool open;
} LDKEditorDockWindow;

typedef struct LDKEditorDockLeaf
{
  LDKEditorWindowId windows[LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY];
  u32 window_count;
  LDKEditorWindowId active_window;
  LDKEditorWindowId pressed_window;
  LDKUIRect tab_bar_rect;
  LDKUIId ui_window_id;
  LDKUIId cache_window_id;
  LDKEditorWindowId last_active_window;
  bool tab_bar_rect_valid;
} LDKEditorDockLeaf;

typedef struct LDKEditorDockSplit
{
  i32 first;
  i32 second;
  float ratio;
  LDKEditorDockSplitAxis axis;
} LDKEditorDockSplit;

typedef struct LDKEditorDockNode
{
  LDKEditorDockNodeType type;
  i32 parent;
  LDKUIRect rect;
  LDKUIRect splitter_rect;
  bool used;

  union
  {
    LDKEditorDockLeaf leaf;
    LDKEditorDockSplit split;
  } data;
} LDKEditorDockNode;

typedef struct LDKEditorDockDrag
{
  LDKEditorWindowId window;
  i32 source_leaf;
  LDKUIPoint press_position;
  LDKEditorDockTarget target;
  i32 target_leaf;
  bool pending;
  bool active;
} LDKEditorDockDrag;

typedef struct LDKEditorDockResize
{
  i32 split;
  bool active;
} LDKEditorDockResize;

typedef struct LDKEditorInspectorWindowData
{
  bool enabled;
} LDKEditorInspectorWindowData;

typedef struct LDKEditorDockState
{
  LDKEditorContext *editor;
  LDKEditorDockWindow windows[LDK_EDITOR_WINDOW_CAPACITY];
  u32 window_count;

  LDKEditorDockNode nodes[LDK_EDITOR_DOCK_NODE_CAPACITY];
  LDKEditorDockDrag drag;
  LDKEditorDockResize resize;

  LDKEditorInspectorWindowData inspector;

  LDKUIId target_overlay_window_id;
  LDKEditorWindowId pending_focus_window;
  LDKEditorWindowId last_focused_window;
  i32 last_focused_leaf;
  i32 root;
  bool initialized;
} LDKEditorDockState;

typedef struct LDKEditorDockLayoutWindow
{
  LDKEditorWindowId id;
  LDKUIRect floating_rect;
  bool open;
} LDKEditorDockLayoutWindow;

typedef struct LDKEditorDockLayoutNode
{
  LDKEditorDockNodeType type;

  union
  {
    struct
    {
      LDKEditorWindowId windows[LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY];
      u32 window_count;
      LDKEditorWindowId active_window;
    } leaf;

    struct
    {
      i32 first;
      i32 second;
      float ratio;
      LDKEditorDockSplitAxis axis;
    } split;
  } data;
} LDKEditorDockLayoutNode;

typedef struct LDKEditorDockLayoutProperties
{
  float inspector_label_width;
  float project_label_width;
  float settings_label_width;
  float project_explorer_icon_size;
  float project_explorer_tree_width;
} LDKEditorDockLayoutProperties;

typedef struct LDKEditorDockLayout
{
  char name[LDK_EDITOR_DOCK_LAYOUT_NAME_CAPACITY];
  LDKEditorDockLayoutProperties properties;
  LDKEditorDockLayoutWindow windows[LDK_EDITOR_WINDOW_CAPACITY];
  LDKEditorDockLayoutNode nodes[LDK_EDITOR_DOCK_NODE_CAPACITY];
  u32 window_count;
  u32 node_count;
  i32 root;
} LDKEditorDockLayout;

typedef struct LDKEditorDockLayouts
{
  LDKEditorDockLayout layouts[LDK_EDITOR_DOCK_LAYOUT_CAPACITY];
  u32 layout_count;
  u32 current_layout;
} LDKEditorDockLayouts;

static LDKEditorDockState s_editor_dock;
static LDKEditorDockLayouts s_editor_dock_layouts = {
    .current_layout = LDK_EDITOR_DOCK_INVALID_LAYOUT};

//----------------------------------------------------------
// Window registry
//----------------------------------------------------------

static bool s_editor_dock_local_center(
    LDKEditorDockState *dock, LDKEditorWindowId window, i32 target_leaf);
static const LDKEditorDockWindow *s_editor_dock_window_get_const(
    const LDKEditorDockState *dock, LDKEditorWindowId id);

static bool s_editor_dock_leaf_can_add(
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
      s_editor_dock_window_get_const(dock, dock->last_focused_window);
  if (last_window != NULL && last_window->open &&
      s_editor_dock_leaf_can_add(dock, last_window->leaf))
  {
    return last_window->leaf;
  }

  if (s_editor_dock_leaf_can_add(dock, dock->last_focused_leaf))
  {
    return dock->last_focused_leaf;
  }

  i32 focused = s_editor_dock_focused_leaf(dock);
  if (s_editor_dock_leaf_can_add(dock, focused))
  {
    return focused;
  }

  /* Prefer Scene when no dock has been focused in this layout yet. */
  for (i32 i = 0; i < LDK_EDITOR_DOCK_NODE_CAPACITY; ++i)
  {
    const LDKEditorDockNode *node = &dock->nodes[i];
    if (s_editor_dock_leaf_can_add(dock, i) &&
        node->data.leaf.active_window == LDK_EDITOR_WINDOW_SCENE)
    {
      return i;
    }
  }

  for (i32 i = 0; i < LDK_EDITOR_DOCK_NODE_CAPACITY; ++i)
  {
    if (s_editor_dock_leaf_can_add(dock, i))
    {
      return i;
    }
  }

  return LDK_EDITOR_DOCK_INVALID_NODE;
}

static LDKEditorDockWindow *s_editor_dock_window_get(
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

static const LDKEditorDockWindow *s_editor_dock_window_get_const(
    const LDKEditorDockState *dock, LDKEditorWindowId id)
{
  return s_editor_dock_window_get((LDKEditorDockState *)dock, id);
}

static LDKUIRect s_editor_dock_default_floating_rect(u32 index)
{
  float offset = (float)(index % 8u) * 24.0f;
  return (LDKUIRect){80.0f + offset, 100.0f + offset, 480.0f, 320.0f};
}

static bool s_editor_dock_window_add(LDKEditorDockState *dock,
    const LDKEditorWindow *window, LDKUIRect floating_rect)
{
  if (dock == NULL || window == NULL ||
      window->id == LDK_EDITOR_WINDOW_ID_INVALID || window->title == NULL ||
      window->title[0] == 0 || window->function == NULL)
  {
    return false;
  }

  if (s_editor_dock_window_get(dock, window->id) != NULL)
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
 * This may be called before or after ldk_editor_dock_init(). Windows registered
 * before initialization are preserved while the default dock tree is created.
 * Windows registered after initialization open as tabs in the focused dock.
 *
 * The supplied ID must be stable across runs so that a future serialized dock
 * layout can resolve the same window at startup.
 */
bool ldk_editor_window_add(LDKEditor *editor, const LDKEditorWindow *window)
{
  (void)editor;

  LDKEditorDockState *dock = &s_editor_dock;
  if (!s_editor_dock_window_add(dock, window,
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
      s_editor_dock_window_get(&s_editor_dock, window_id);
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

  window = s_editor_dock_window_get(&s_editor_dock, window_id);
  if (window == NULL)
  {
    return;
  }

  if (window->leaf != LDK_EDITOR_DOCK_INVALID_NODE)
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
  LDKEditorDockWindow *window = s_editor_dock_window_get(dock, window_id);

  if (window == NULL)
  {
    return false;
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

static float s_editor_dock_clampf(float value, float min_value, float max_value)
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

static void s_editor_dock_resize_reset(LDKEditorDockResize *resize)
{
  if (resize != NULL)
    *resize = (LDKEditorDockResize){.split = LDK_EDITOR_DOCK_INVALID_NODE};
}

static void s_editor_dock_drag_reset(LDKEditorDockDrag *drag)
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

static i32 s_editor_dock_leaf_create(
    LDKEditorDockState *dock, LDKEditorWindowId window)
{
  if (s_editor_dock_window_get(dock, window) == NULL)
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

static i32 s_editor_dock_leaf_create_tabs(LDKEditorDockState *dock,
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
    if (s_editor_dock_window_get(dock, windows[i]) == NULL)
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

static i32 s_editor_dock_split_create(LDKEditorDockState *dock,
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

static bool s_editor_dock_leaf_contains(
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

  if (s_editor_dock_leaf_contains(leaf, window))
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

static void s_editor_dock_window_locations_refresh(LDKEditorDockState *dock)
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
          s_editor_dock_window_get(dock, node->data.leaf.windows[window_index]);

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
  LDKEditorDockWindow *dock_window = s_editor_dock_window_get(dock, window);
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
  s_editor_dock_window_locations_refresh(dock);
  return true;
}

static void s_editor_dock_window_closed_event_push(
    LDKEditorWindowId window_id)
{
  LDKEventQueue *events;
  LDKEvent event;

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
      s_editor_dock_window_get(&s_editor_dock, window_id);
  bool was_open;

  if (!window || !s_editor_dock_window_detach(&s_editor_dock, window_id))
  {
    return false;
  }

  was_open = window->open;
  window->open = false;
  if (s_editor_dock.pending_focus_window == window_id)
  {
    s_editor_dock.pending_focus_window = LDK_EDITOR_WINDOW_ID_INVALID;
  }
  if (window_id == LDK_EDITOR_WINDOW_ANIMATION)
  {
    ldki_editor_animation_preview_stop();
  }

  if (s_editor_dock.drag.window == window_id)
  {
    s_editor_dock_drag_reset(&s_editor_dock.drag);
  }

  if (was_open)
  {
    s_editor_dock_window_closed_event_push(window_id);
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

  window = s_editor_dock_window_get(dock, window_id);
  if (window == NULL)
  {
    return true;
  }

  was_open = window->open;
  if (dock->pending_focus_window == window_id)
  {
    dock->pending_focus_window = LDK_EDITOR_WINDOW_ID_INVALID;
  }
  index = (u32)(window - dock->windows);
  if (!s_editor_dock_window_detach(dock, window_id))
  {
    return false;
  }

  if (dock->drag.window == window_id)
  {
    s_editor_dock_drag_reset(&dock->drag);
  }

  for (u32 i = index + 1; i < dock->window_count; ++i)
  {
    dock->windows[i - 1] = dock->windows[i];
  }

  dock->window_count -= 1;
  memset(&dock->windows[dock->window_count], 0,
      sizeof(dock->windows[dock->window_count]));
  s_editor_dock_window_locations_refresh(dock);

  if (was_open)
  {
    s_editor_dock_window_closed_event_push(window_id);
  }

  return true;
}

static bool s_editor_dock_local_center(
    LDKEditorDockState *dock, LDKEditorWindowId window, i32 target_leaf)
{
  LDKEditorDockWindow *dock_window = s_editor_dock_window_get(dock, window);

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

  s_editor_dock_window_locations_refresh(dock);
  return true;
}

static bool s_editor_dock_local_edge(LDKEditorDockState *dock,
    LDKEditorWindowId window, i32 target_leaf, LDKEditorDockTarget target)
{
  LDKEditorDockWindow *dock_window = s_editor_dock_window_get(dock, window);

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

  i32 new_leaf = s_editor_dock_leaf_create(dock, window);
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
  i32 split = s_editor_dock_split_create(dock, axis, 0.5f, first, second);

  if (split == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    s_editor_dock_node_release(dock, new_leaf);
    return false;
  }

  dock->nodes[split].parent = old_parent;
  s_editor_dock_replace_child(dock, old_parent, target_leaf, split);
  s_editor_dock_window_locations_refresh(dock);
  return true;
}

static bool s_editor_dock_absolute_edge(LDKEditorDockState *dock,
    LDKEditorWindowId window, LDKEditorDockTarget target)
{
  if (s_editor_dock_window_get(dock, window) == NULL ||
      !s_editor_dock_window_detach(dock, window))
  {
    return false;
  }

  i32 new_leaf = s_editor_dock_leaf_create(dock, window);
  if (new_leaf == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return false;
  }

  if (dock->root == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    dock->root = new_leaf;
    dock->nodes[new_leaf].parent = LDK_EDITOR_DOCK_INVALID_NODE;
    s_editor_dock_window_locations_refresh(dock);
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
  i32 split = s_editor_dock_split_create(dock, axis, ratio, first, second);

  if (split == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    s_editor_dock_node_release(dock, new_leaf);
    return false;
  }

  dock->root = split;
  dock->nodes[split].parent = LDK_EDITOR_DOCK_INVALID_NODE;
  s_editor_dock_window_locations_refresh(dock);
  return true;
}

static void s_editor_dock_make_floating(
    LDKEditorDockState *dock, LDKEditorWindowId window, LDKUIPoint cursor)
{
  LDKEditorDockWindow *dock_window = s_editor_dock_window_get(dock, window);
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
      s_editor_dock_window_get(dock, drag->window) == NULL)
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

static void s_editor_dock_layout_node(
    LDKEditorDockState *dock, i32 node_index, LDKUIRect rect)
{
  if (node_index < 0 || node_index >= LDK_EDITOR_DOCK_NODE_CAPACITY ||
      !dock->nodes[node_index].used)
  {
    return;
  }

  LDKEditorDockNode *node = &dock->nodes[node_index];
  node->rect = rect;
  node->splitter_rect = (LDKUIRect){0};

  if (node->type != LDK_EDITOR_DOCK_NODE_SPLIT)
  {
    return;
  }

  float ratio = s_editor_dock_clampf(node->data.split.ratio,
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
      s_editor_dock_resize_reset(&dock->resize);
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
        node->data.split.ratio = s_editor_dock_clampf(position / size,
            LDK_EDITOR_DOCK_SIZE_MIN, LDK_EDITOR_DOCK_SIZE_MAX);
      }
      return true;
    }
    if (s_editor_dock_mouse_up(ui))
      s_editor_dock_resize_reset(&dock->resize);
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

//----------------------------------------------------------
// Built-in editor windows
//----------------------------------------------------------

static void s_editor_project_explorer_window(
    LDKEditor *opaque_editor, void *data)
{
  LDKEditorContext *editor = (LDKEditorContext *)opaque_editor;
  const char *root_path = NULL;
  (void)data;

  if (editor->project.loaded && editor->project.run_root_path.length)
  {
    root_path = editor->project.run_root_path.buf;
  }
  else if (editor->engine_runtree.length > 0)
  {
    root_path = editor->engine_runtree.buf;
  }

  ldk_editor_file_explorer_show(opaque_editor, root_path);
}

static void s_editor_scene_window(LDKEditor *opaque_editor, void *data)
{
  LDKEditorContext *editor = (LDKEditorContext *)opaque_editor;
  LDKUIContext *ui = &editor->ui;
  LDKUIRect content_rect;
  LDKUIRect image_rect;
  LDKUITextureHandle texture;
  (void)data;

  ldki_editor_scene_view_toolbar_show(editor);
  if (ui->current_layout == NULL)
  {
    return;
  }

  content_rect = ui->current_layout->content_rect;
  float content_bottom = content_rect.y + content_rect.h;
  content_rect.y = ui->current_layout->cursor.y;
  content_rect.h = content_bottom - content_rect.y;
  if (content_rect.w <= 0.0f || content_rect.h <= 0.0f)
  {
    return;
  }

  rgba32 panel_bg = ui->theme.colors[LDK_UI_COLOR_PANEL_BG];
  ui->theme.colors[LDK_UI_COLOR_PANEL_BG] = 0x000000FFu;
  ldk_ui_widget_panel(ui, 0x53434E42u, content_rect);
  ui->theme.colors[LDK_UI_COLOR_PANEL_BG] = panel_bg;

  image_rect = content_rect;
  texture =
      ldk_renderer_view_texture_get(editor->renderer, editor->scene_view);
  if (texture != (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE)
  {
    ldk_ui_widget_image(ui, 0x53434E45u, texture,
        ldk_renderer_view_texture_uv_get(editor->renderer), image_rect);
    ldki_editor_gizmo_scene_view_set(editor, image_rect);

    /* Rendered after the scene but composed after component icons. */
    LDKUITextureHandle overlay = ldk_renderer_view_overlay_texture_request(
        editor->renderer, editor->scene_view);
    ldki_editor_terrain_view_update(editor, image_rect);
    if (!editor->terrain_editor.enabled)
      ldki_editor_gizmo_hover_update(editor);
    LDKEntity icon_entity = x_handle_null();
    bool icon_hovered = !editor->terrain_editor.enabled &&
        ldki_editor_component_icons_show(editor, &icon_entity);
    if (overlay != (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE)
    {
      ldk_ui_widget_image(&editor->ui, 0x47495A4Fu, overlay,
          ldk_ui_rect(0.0f, 1.0f, 1.0f, -1.0f), image_rect);
    }

    /* One MouseUP decision for scene selection. An icon hit takes priority
     * over mesh picking, so a second picker cannot overwrite its selection. */
    if (ui->mouse && ui->current_window && ui->active_id == 0 &&
        ui->hot_id == 0 &&
        ui->hovered_window_id == ui->current_window->id &&
        !editor->terrain_editor.enabled &&
        !editor->gizmo.dragging &&
        !editor->gizmo.drag_block_pick &&
        editor->gizmo.hovered_axis == LDK_EDITOR_GIZMO_AXIS_NONE &&
        ldk_os_mouse_button_up(
            (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT))
    {
      LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
      if (ldk_rectf_contains(
              &image_rect, (float)cursor.x, (float)cursor.y) &&
          ldk_rectf_contains(
              &ui->clip_rect, (float)cursor.x, (float)cursor.y))
      {
        if (icon_hovered)
        {
          editor->selected_entity = icon_entity;
        }
        else
        {
          ldki_editor_scene_view_pick(editor, cursor);
        }

        if (!x_handle_is_null(editor->selected_entity))
        {
          editor->selected_system_id = 0;
          editor->scene_properties_selected = false;
        }
      }
    }
  }

  /*
   * Keep the current render target while the user is dragging any resize
   * handle. The image above simply stretches during the interaction. Once the
   * mouse is released, request the final panel extent; the renderer applies it
   * on the next view submission before the UI consumes the new texture handle.
   */
  bool resize_interaction =
      ui->mouse &&
      ldk_os_mouse_button_is_pressed(
          (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
  if (!resize_interaction &&
      editor->scene_view != LDK_RENDERER_VIEW_INVALID)
  {
    float scale = editor->ui_frame_scale > 0.0f
        ? editor->ui_frame_scale
        : 1.0f;
    u32 width = (u32)lroundf(content_rect.w * scale);
    u32 height = (u32)lroundf(content_rect.h * scale);
    if (width == 0)
    {
      width = 1;
    }
    if (height == 0)
    {
      height = 1;
    }

    (void)ldk_renderer_view_extent_set(
        editor->renderer, editor->scene_view, width, height);
  }
}

static void s_editor_inspector_window(LDKEditor *opaque_editor, void *data)
{
  LDKEditorContext *editor = (LDKEditorContext *)opaque_editor;
  LDKEditorInspectorWindowData *state = (LDKEditorInspectorWindowData *)data;
  LDKUIContext *ui = &editor->ui;

  ldk_ui_label(ui, "Inspector placeholder");
  ldk_ui_horizontal_line(ui);
  ldk_ui_label(ui, "Name: Selected Entity");
  state->enabled = ldk_ui_toggle(ui, state->enabled);
  ldk_ui_label(ui, state->enabled ? "Enabled" : "Disabled");
  ldk_ui_button(ui, "Add Component");
  ldk_ui_spacer(ui);
}

static void s_editor_console_window(LDKEditor *opaque_editor, void *data)
{
  (void)data;
  ldk_editor_console_show(opaque_editor);
}

static bool s_editor_builtin_windows_add(
    LDKEditorContext *editor, LDKEditorDockState *dock)
{
  if (s_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_PROJECT_EXPLORER) ==
      NULL)
  {
    LDKEditorWindow window = {.id = LDK_EDITOR_WINDOW_PROJECT_EXPLORER,
        .title = "Files",
        .function = s_editor_project_explorer_window,
        .data = NULL};

    if (!s_editor_dock_window_add(
            dock, &window, (LDKUIRect){40.0f, 90.0f, 520.0f, 400.0f}))
    {
      return false;
    }
  }

  if (s_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_SCENE) == NULL)
  {
    LDKEditorWindow window = {.id = LDK_EDITOR_WINDOW_SCENE,
        .title = "Scene",
        .function = s_editor_scene_window,
        .data = NULL};

    if (!s_editor_dock_window_add(
            dock, &window, (LDKUIRect){180.0f, 100.0f, 640.0f, 420.0f}))
    {
      return false;
    }
  }

  if (s_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_INSPECTOR) == NULL)
  {
    LDKEditorWindow window = {.id = LDK_EDITOR_WINDOW_INSPECTOR,
        .title = "Inspector",
        .function = s_editor_inspector_window,
        .data = &dock->inspector};

    if (!s_editor_dock_window_add(
            dock, &window, (LDKUIRect){760.0f, 100.0f, 280.0f, 420.0f}))
    {
      return false;
    }
  }

  if (s_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_CONSOLE) == NULL)
  {
    LDKEditorWindow window = {.id = LDK_EDITOR_WINDOW_CONSOLE,
        .title = "Console",
        .function = s_editor_console_window,
        .data = NULL};

    if (!s_editor_dock_window_add(
            dock, &window, (LDKUIRect){180.0f, 540.0f, 640.0f, 240.0f}))
    {
      return false;
    }
  }

  if (s_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_SETTINGS) == NULL)
  {
    LDKEditorWindow window = {.id = LDK_EDITOR_WINDOW_SETTINGS,
        .title = "Editor Settings",
        .function = ldki_editor_settings_show,
        .data = NULL};

    if (!s_editor_dock_window_add(
            dock, &window, (LDKUIRect){260.0f, 140.0f, 700.0f, 520.0f}))
    {
      return false;
    }

    LDKEditorDockWindow *settings =
        s_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_SETTINGS);
    if (settings != NULL)
    {
      settings->open = false;
    }
  }

  if (s_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_PROJECT) == NULL)
  {
    LDKEditorWindow window = {.id = LDK_EDITOR_WINDOW_PROJECT,
        .title = "Project",
        .function = ldki_editor_project_window_show,
        .data = NULL};

    if (!s_editor_dock_window_add(
            dock, &window, (LDKUIRect){280.0f, 150.0f, 720.0f, 560.0f}))
    {
      return false;
    }

    LDKEditorDockWindow *project =
        s_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_PROJECT);
    if (project != NULL)
    {
      project->open = false;
    }
  }

  (void)editor;
  return true;
}

//----------------------------------------------------------
// Window drawing
//----------------------------------------------------------

static void s_editor_dock_window_profile_begin(LDKEditorWindowId window_id)
{
  static LDKProfilerSource files_source = {0};
  static LDKProfilerSource scene_source = {0};
  static LDKProfilerSource inspector_source = {0};
  static LDKProfilerSource console_source = {0};
  static LDKProfilerSource game_source = {0};
  static LDKProfilerSource hierarchy_source = {0};
  static LDKProfilerSource profiler_source = {0};
  static LDKProfilerSource scene_catalog_source = {0};
  static LDKProfilerSource tag_catalog_source = {0};
  static LDKProfilerSource grouping_catalog_source = {0};
  static LDKProfilerSource package_catalog_source = {0};
  static LDKProfilerSource settings_source = {0};
  static LDKProfilerSource project_source = {0};
  static LDKProfilerSource other_source = {0};
  LDKProfilerSource *source = &other_source;
  const char *name = "Editor Window";

  switch (window_id)
  {
  case LDK_EDITOR_WINDOW_PROJECT_EXPLORER:
    source = &files_source;
    name = "Editor Window: Files";
    break;
  case LDK_EDITOR_WINDOW_SCENE:
    source = &scene_source;
    name = "Editor Window: Scene";
    break;
  case LDK_EDITOR_WINDOW_INSPECTOR:
    source = &inspector_source;
    name = "Editor Window: Inspector";
    break;
  case LDK_EDITOR_WINDOW_CONSOLE:
    source = &console_source;
    name = "Editor Window: Console";
    break;
  case LDK_EDITOR_WINDOW_GAME:
    source = &game_source;
    name = "Editor Window: Game";
    break;
  case LDK_EDITOR_WINDOW_HIERARCHY:
    source = &hierarchy_source;
    name = "Editor Window: Hierarchy";
    break;
  case LDK_EDITOR_WINDOW_PROFILER:
    source = &profiler_source;
    name = "Editor Window: Profiler";
    break;
  case LDK_EDITOR_WINDOW_SCENE_CATALOG:
    source = &scene_catalog_source;
    name = "Editor Window: Scene Catalog";
    break;
  case LDK_EDITOR_WINDOW_TAG_CATALOG:
    source = &tag_catalog_source;
    name = "Editor Window: Tag Catalog";
    break;
  case LDK_EDITOR_WINDOW_GROUPING_CATALOG:
    source = &grouping_catalog_source;
    name = "Editor Window: Grouping Catalog";
    break;
  case LDK_EDITOR_WINDOW_PACKAGE_CATALOG:
    source = &package_catalog_source;
    name = "Editor Window: Packages";
    break;
  case LDK_EDITOR_WINDOW_SETTINGS:
    source = &settings_source;
    name = "Editor Window: Settings";
    break;
  case LDK_EDITOR_WINDOW_PROJECT:
    source = &project_source;
    name = "Editor Window: Project";
    break;
  default:
    break;
  }

  ldk_profiler_zone_begin_source(source, LDK_PROFILER_ZONE_USER, name,
      __FILE__, __func__, __LINE__);
}

static bool s_editor_dock_window_cacheable(LDKEditorWindowId window_id)
{
  return window_id == LDK_EDITOR_WINDOW_PROJECT_EXPLORER ||
         window_id == LDK_EDITOR_WINDOW_CONSOLE;
}

static void s_editor_dock_window_content_draw(LDKEditorDockState *dock,
    LDKEditorContext *editor, LDKEditorWindowId window_id)
{
  LDKEditorDockWindow *window = s_editor_dock_window_get(dock, window_id);

  if (window != NULL && window->window.function != NULL)
  {
    s_editor_dock_window_profile_begin(window_id);
    window->window.function((LDKEditor *)editor, window->window.data);
    LDK_PROFILE_END();
  }
}

static LDKEditorWindowId s_editor_dock_leaf_draw(
    LDKEditorDockState *dock, LDKEditorContext *editor, i32 leaf_index)
{
  LDKEditorDockNode *node = &dock->nodes[leaf_index];
  LDKEditorDockLeaf *leaf = &node->data.leaf;
  if (leaf->window_count == 0)
  {
    return LDK_EDITOR_WINDOW_ID_INVALID;
  }

  if (!s_editor_dock_leaf_contains(leaf, leaf->active_window))
  {
    leaf->active_window = leaf->windows[0];
  }

  LDKUIContext *ui = &editor->ui;
  bool cacheable = s_editor_dock_window_cacheable(leaf->active_window);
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
  ldk_ui_begin_window_fixed(ui, window_title, node->rect, window_flags);
  LDKUIId dock_window_id = ui->last_id;
  bool build_content = ldk_ui_window_content_should_build(ui);

  leaf->ui_window_id = dock_window_id;
  leaf->cache_window_id = dock_window_id;

  LDKEditorDockWindow *active_window =
      s_editor_dock_window_get(dock, leaf->active_window);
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

  for (u32 i = 0; i < leaf->window_count; ++i)
  {
    const LDKEditorDockWindow *window =
        s_editor_dock_window_get_const(dock, leaf->windows[i]);

    snprintf(tab_titles[i], sizeof(tab_titles[i]), "%s",
        window != NULL ? window->window.title : "<missing window>");
    for (char *letter = tab_titles[i]; *letter != '\0'; ++letter)
    {
      if ((unsigned char)*letter < 128u)
      {
        *letter = (char)toupper((unsigned char)*letter);
      }
    }
    tab_items[i] = (LDKUITabBarItem){.id = (LDKUIId)(i + 1),
        .label = tab_titles[i]};

    if (leaf->windows[i] == leaf->active_window)
    {
      active_index = i;
    }
  }

  LDKUITabBarResult tab_result =
      ldk_ui_tab_bar(ui, tab_items, leaf->window_count, active_index);
  leaf->tab_bar_rect = ldk_ui_last_rect(ui);
  leaf->tab_bar_rect_valid = true;

  if (tab_result.pressed_index < leaf->window_count)
  {
    leaf->pressed_window = leaf->windows[tab_result.pressed_index];
  }

  if (tab_result.active_index < leaf->window_count)
  {
    leaf->active_window = leaf->windows[tab_result.active_index];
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

  active_window = s_editor_dock_window_get(dock, leaf->active_window);
  if (active_window != NULL)
  {
    active_window->ui_window_id = dock_window_id;
    s_editor_dock_window_content_draw(dock, editor, leaf->active_window);
  }

  leaf->last_active_window = leaf->active_window;
  ldk_ui_end_window(ui);
  return close_requested;
}

static void s_editor_dock_floating_window_draw(LDKEditorDockState *dock,
    LDKEditorContext *editor, LDKEditorDockWindow *window)
{
  LDKUIContext *ui = &editor->ui;
  bool cacheable = s_editor_dock_window_cacheable(window->window.id);
  u32 flags = LDK_UI_WINDOW_TOOL;
  bool was_open = window->open;

  if (cacheable)
  {
    flags |= LDK_UI_WINDOW_CACHEABLE;
  }

  if (!ldk_ui_begin_window_open(ui, window->window.title,
          &window->floating_rect, &window->open, flags))
  {
    if (was_open && !window->open)
    {
      s_editor_dock_window_detach(dock, window->window.id);
      s_editor_dock_window_closed_event_push(window->window.id);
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
    s_editor_dock_window_content_draw(dock, editor, window->window.id);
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
    if (window->open && window->leaf == LDK_EDITOR_DOCK_INVALID_NODE)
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

static bool s_editor_dock_hit_candidate_is_tab_bar_item(
    const LDKEditorDockLeaf *leaf, const LDKUIHitCandidate *candidate)
{
  if (leaf == NULL || candidate == NULL || !leaf->tab_bar_rect_valid)
  {
    return false;
  }

  return candidate->window_id == leaf->ui_window_id &&
         candidate->rect.x >= leaf->tab_bar_rect.x &&
         candidate->rect.x < leaf->tab_bar_rect.x + leaf->tab_bar_rect.w &&
         candidate->rect.y == leaf->tab_bar_rect.y &&
         candidate->rect.h == LDK_UI_TAB_BAR_TAB_HEIGHT;
}

static bool s_editor_dock_leaf_tab_at(const LDKEditorDockLeaf *leaf,
    LDKUIContext *ui, LDKUIPoint cursor, u32 *tab_index_out)
{
  if (leaf == NULL || ui == NULL || tab_index_out == NULL ||
      ui->hit_candidates == NULL || leaf->ui_window_id == 0)
  {
    return false;
  }

  const LDKUIHitCandidate *pressed_candidate = NULL;
  float first_item_x = 0.0f;
  bool has_first_item = false;
  u32 candidate_count = x_array_ldk_ui_hit_candidate_count(ui->hit_candidates);

  for (u32 i = 0; i < candidate_count; ++i)
  {
    const LDKUIHitCandidate *candidate =
        x_array_ldk_ui_hit_candidate_get(ui->hit_candidates, i);

    if (!s_editor_dock_hit_candidate_is_tab_bar_item(leaf, candidate))
    {
      continue;
    }

    if (!has_first_item || candidate->rect.x < first_item_x)
    {
      first_item_x = candidate->rect.x;
      has_first_item = true;
    }

    if (s_editor_dock_rect_contains(&candidate->rect, cursor.x, cursor.y))
    {
      pressed_candidate = candidate;
    }
  }

  if (pressed_candidate == NULL || !has_first_item ||
      pressed_candidate->rect.x <= first_item_x)
  {
    return false;
  }

  u32 tab_index = 0;

  for (u32 i = 0; i < candidate_count; ++i)
  {
    const LDKUIHitCandidate *candidate =
        x_array_ldk_ui_hit_candidate_get(ui->hit_candidates, i);

    if (!s_editor_dock_hit_candidate_is_tab_bar_item(leaf, candidate))
    {
      continue;
    }

    if (candidate->rect.x > first_item_x &&
        candidate->rect.x < pressed_candidate->rect.x)
    {
      tab_index += 1;
    }
  }

  if (tab_index >= leaf->window_count)
  {
    return false;
  }

  *tab_index_out = tab_index;
  return true;
}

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

      u32 tab_index = 0;

      if (!leaf->tab_bar_rect_valid ||
          leaf->pressed_window == LDK_EDITOR_WINDOW_ID_INVALID ||
          !s_editor_dock_rect_contains(
              &leaf->tab_bar_rect, cursor.x, cursor.y) ||
          !s_editor_dock_leaf_tab_at(leaf, ui, cursor, &tab_index))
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
    s_editor_dock_drag_reset(&dock->drag);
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
    s_editor_dock_drag_reset(&dock->drag);
    return;
  }

  s_editor_dock_target_evaluate(dock, workspace, cursor);
  s_editor_dock_targets_draw(dock, editor, workspace);

  if (s_editor_dock_mouse_up(ui))
  {
    s_editor_dock_drop_commit(dock, &dock->drag, cursor);
    s_editor_dock_target_overlay_disable(dock, ui);
    s_editor_dock_drag_reset(&dock->drag);
  }
}

//----------------------------------------------------------
// Serialization
//----------------------------------------------------------

typedef struct LDKEditorDockLayoutSnapshotContext
{
  const LDKEditorDockState *dock;
  LDKEditorDockLayout *layout;
  LDKEditorWindowId docked_windows[LDK_EDITOR_WINDOW_CAPACITY];
  bool visited_nodes[LDK_EDITOR_DOCK_NODE_CAPACITY];
  u32 docked_window_count;
} LDKEditorDockLayoutSnapshotContext;

typedef struct LDKEditorDockLayoutReadContext
{
  const TMLDocument *document;
  const LDKEditorDockState *dock;
  LDKEditorDockLayout *layout;
  LDKEditorWindowId saved_windows[LDK_EDITOR_WINDOW_CAPACITY];
  LDKEditorWindowId docked_windows[LDK_EDITOR_WINDOW_CAPACITY];
  u32 saved_window_count;
  u32 docked_window_count;
  u32 source_node_count;
} LDKEditorDockLayoutReadContext;

static bool s_editor_dock_id_list_contains(
    const LDKEditorWindowId *ids, u32 count, LDKEditorWindowId id)
{
  for (u32 i = 0; i < count; ++i)
  {
    if (ids[i] == id)
    {
      return true;
    }
  }

  return false;
}

static bool s_editor_dock_id_list_add(
    LDKEditorWindowId *ids, u32 *count, u32 capacity, LDKEditorWindowId id)
{
  if (ids == NULL || count == NULL || *count >= capacity ||
      id == LDK_EDITOR_WINDOW_ID_INVALID ||
      s_editor_dock_id_list_contains(ids, *count, id))
  {
    return false;
  }

  ids[(*count)++] = id;
  return true;
}

static bool s_editor_dock_layout_name_copy(
    char *destination, size_t destination_size, TMLString name)
{
  if (destination == NULL || destination_size == 0 || name.data == NULL ||
      name.size == 0 || name.size >= destination_size)
  {
    return false;
  }

  memcpy(destination, name.data, name.size);
  destination[name.size] = 0;
  return true;
}

static bool s_editor_dock_tml_string_equals(TMLString string, const char *text)
{
  if (string.data == NULL || text == NULL)
  {
    return false;
  }

  size_t text_length = strlen(text);
  return string.size == text_length &&
         memcmp(string.data, text, text_length) == 0;
}

static bool s_editor_dock_float_from_entry(const TMLEntry *entry, float *value)
{
  if (entry == NULL || value == NULL)
  {
    return false;
  }

  double number;
  if (entry->type == TML_VALUE_F64)
  {
    f64 parsed_number;
    if (!tml_entry_get_f64(entry, &parsed_number))
    {
      return false;
    }
    number = parsed_number;
  }
  else if (entry->type == TML_VALUE_I64)
  {
    i64 parsed_integer;
    if (!tml_entry_get_i64(entry, &parsed_integer))
    {
      return false;
    }
    number = (double)parsed_integer;
  }
  else
  {
    return false;
  }

  if (!isfinite(number) || number < -FLT_MAX || number > FLT_MAX)
  {
    return false;
  }

  *value = (float)number;
  return true;
}

static bool s_editor_dock_window_id_from_entry(
    const TMLEntry *entry, LDKEditorWindowId *id)
{
  i64 value;

  if (entry == NULL || id == NULL || !tml_entry_get_i64(entry, &value) ||
      value <= 0 || value > UINT32_MAX)
  {
    return false;
  }

  *id = (LDKEditorWindowId)value;
  return true;
}

static bool s_editor_dock_rect_from_entry(
    const TMLDocument *document, const TMLEntry *entry, LDKUIRect *rect)
{
  double values[4];

  if (document == NULL || entry == NULL || rect == NULL)
  {
    return false;
  }

  if (entry->type == TML_VALUE_ARRAY_F64)
  {
    TMLF64Slice array;
    if (!tml_entry_get_f64_array(document, entry, &array) || array.count != 4)
    {
      return false;
    }

    for (u32 i = 0; i < 4; ++i)
    {
      values[i] = array.data[i];
    }
  }
  else if (entry->type == TML_VALUE_ARRAY_I64)
  {
    TMLI64Slice array;
    if (!tml_entry_get_i64_array(document, entry, &array) || array.count != 4)
    {
      return false;
    }

    for (u32 i = 0; i < 4; ++i)
    {
      values[i] = (double)array.data[i];
    }
  }
  else
  {
    return false;
  }

  for (u32 i = 0; i < 4; ++i)
  {
    if (!isfinite(values[i]) || values[i] < -FLT_MAX || values[i] > FLT_MAX)
    {
      return false;
    }
  }

  if (values[2] <= 0.0 || values[3] <= 0.0)
  {
    return false;
  }

  *rect = (LDKUIRect){
      (float)values[0], (float)values[1], (float)values[2], (float)values[3]};
  return true;
}

static void s_editor_dock_tml_indent(XStrBuilder *out, u32 indent)
{
  for (u32 i = 0; i < indent; ++i)
  {
    x_strbuilder_append(out, "  ");
  }
}

static void s_editor_dock_tml_string_append(XStrBuilder *out, const char *text)
{
  x_strbuilder_append_char(out, '"');

  if (text != NULL)
  {
    for (const char *character = text; *character != 0; ++character)
    {
      switch (*character)
      {
      case '\n':
        x_strbuilder_append(out, "\\n");
        break;

      case '\r':
        x_strbuilder_append(out, "\\r");
        break;

      case '\t':
        x_strbuilder_append(out, "\\t");
        break;

      case '"':
        x_strbuilder_append(out, "\\\"");
        break;

      case '\\':
        x_strbuilder_append(out, "\\\\");
        break;

      default:
        x_strbuilder_append_char(out, *character);
        break;
      }
    }
  }

  x_strbuilder_append_char(out, '"');
}

static bool s_editor_dock_layout_snapshot_node(
    LDKEditorDockLayoutSnapshotContext *context, i32 source_node,
    i32 *layout_node)
{
  if (context == NULL || layout_node == NULL || source_node < 0 ||
      source_node >= LDK_EDITOR_DOCK_NODE_CAPACITY ||
      context->visited_nodes[source_node] ||
      context->layout->node_count >= LDK_EDITOR_DOCK_NODE_CAPACITY)
  {
    return false;
  }

  const LDKEditorDockNode *source = &context->dock->nodes[source_node];
  if (!source->used)
  {
    return false;
  }

  context->visited_nodes[source_node] = true;

  i32 destination_index = (i32)context->layout->node_count++;
  LDKEditorDockLayoutNode *destination =
      &context->layout->nodes[destination_index];
  destination->type = source->type;

  if (source->type == LDK_EDITOR_DOCK_NODE_LEAF)
  {
    const LDKEditorDockLeaf *leaf = &source->data.leaf;
    if (leaf->window_count == 0 ||
        leaf->window_count > LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY)
    {
      return false;
    }

    for (u32 i = 0; i < leaf->window_count; ++i)
    {
      LDKEditorWindowId window = leaf->windows[i];
      if (s_editor_dock_window_get_const(context->dock, window) == NULL ||
          !s_editor_dock_id_list_add(context->docked_windows,
              &context->docked_window_count, LDK_EDITOR_WINDOW_CAPACITY,
              window))
      {
        return false;
      }

      destination->data.leaf.windows[i] = window;
    }

    destination->data.leaf.window_count = leaf->window_count;
    destination->data.leaf.active_window =
        s_editor_dock_leaf_contains(leaf, leaf->active_window)
            ? leaf->active_window
            : leaf->windows[0];
  }
  else if (source->type == LDK_EDITOR_DOCK_NODE_SPLIT)
  {
    const LDKEditorDockSplit *split = &source->data.split;
    if ((split->axis != LDK_EDITOR_DOCK_SPLIT_HORIZONTAL &&
            split->axis != LDK_EDITOR_DOCK_SPLIT_VERTICAL) ||
        !isfinite(split->ratio))
    {
      return false;
    }

    i32 first;
    i32 second;
    if (!s_editor_dock_layout_snapshot_node(context, split->first, &first) ||
        !s_editor_dock_layout_snapshot_node(context, split->second, &second))
    {
      return false;
    }

    destination = &context->layout->nodes[destination_index];
    destination->data.split.first = first;
    destination->data.split.second = second;
    destination->data.split.ratio = s_editor_dock_clampf(
        split->ratio, LDK_EDITOR_DOCK_SIZE_MIN, LDK_EDITOR_DOCK_SIZE_MAX);
    destination->data.split.axis = split->axis;
  }
  else
  {
    return false;
  }

  *layout_node = destination_index;
  return true;
}

static bool s_editor_dock_layout_snapshot(LDKEditorDockLayout *layout,
    const LDKEditorDockState *dock, const char *name)
{
  LDKEditorDockLayoutSnapshotContext context;
  size_t name_length;

  if (layout == NULL || dock == NULL || name == NULL)
  {
    return false;
  }

  name_length = strlen(name);
  if (name_length == 0 || name_length >= LDK_EDITOR_DOCK_LAYOUT_NAME_CAPACITY ||
      dock->window_count > LDK_EDITOR_WINDOW_CAPACITY)
  {
    return false;
  }

  memset(layout, 0, sizeof(*layout));
  memcpy(layout->name, name, name_length + 1);
  layout->root = LDK_EDITOR_DOCK_INVALID_NODE;
  layout->properties.inspector_label_width =
      dock->editor && isfinite(dock->editor->inspector_label_width) &&
              dock->editor->inspector_label_width > 0.0f
          ? dock->editor->inspector_label_width
          : LDK_EDITOR_INSPECTOR_LABEL_WIDTH_DEFAULT;
  layout->properties.project_label_width =
      dock->editor && isfinite(dock->editor->project_label_width) &&
              dock->editor->project_label_width > 0.0f
          ? dock->editor->project_label_width
          : LDK_EDITOR_PROJECT_LABEL_WIDTH_DEFAULT;
  layout->properties.settings_label_width =
      dock->editor && isfinite(dock->editor->settings_label_width) &&
              dock->editor->settings_label_width > 0.0f
          ? dock->editor->settings_label_width
          : LDK_EDITOR_SETTINGS_LABEL_WIDTH_DEFAULT;
  layout->properties.project_explorer_icon_size =
      ldki_editor_file_explorer_zoom_get();
  layout->properties.project_explorer_tree_width =
      ldki_editor_file_explorer_tree_width_get();

  LDKEditorWindowId saved_windows[LDK_EDITOR_WINDOW_CAPACITY] = {0};
  for (u32 i = 0; i < dock->window_count; ++i)
  {
    const LDKEditorDockWindow *window = &dock->windows[i];
    const LDKUIRect *rect = &window->floating_rect;

    if (!s_editor_dock_id_list_add(saved_windows, &layout->window_count,
            LDK_EDITOR_WINDOW_CAPACITY, window->window.id) ||
        !isfinite(rect->x) || !isfinite(rect->y) || !isfinite(rect->w) ||
        !isfinite(rect->h) || rect->w <= 0.0f || rect->h <= 0.0f)
    {
      return false;
    }

    LDKEditorDockLayoutWindow *saved =
        &layout->windows[layout->window_count - 1];
    saved->id = window->window.id;
    saved->floating_rect = window->floating_rect;
    saved->open = window->open;
  }

  if (dock->root == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return true;
  }

  memset(&context, 0, sizeof(context));
  context.dock = dock;
  context.layout = layout;
  return s_editor_dock_layout_snapshot_node(
      &context, dock->root, &layout->root);
}

static bool s_editor_dock_layout_node_write(XStrBuilder *out,
    const LDKEditorDockLayout *layout, i32 node_index, u32 indent,
    bool *visited_nodes)
{
  if (out == NULL || layout == NULL || visited_nodes == NULL ||
      node_index < 0 || (u32)node_index >= layout->node_count ||
      visited_nodes[node_index])
  {
    return false;
  }

  visited_nodes[node_index] = true;
  const LDKEditorDockLayoutNode *node = &layout->nodes[node_index];

  if (node->type == LDK_EDITOR_DOCK_NODE_LEAF)
  {
    if (node->data.leaf.window_count == 0 ||
        node->data.leaf.window_count > LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY)
    {
      return false;
    }

    s_editor_dock_tml_indent(out, indent);
    x_strbuilder_append(out, "type: \"leaf\"\n");
    s_editor_dock_tml_indent(out, indent);
    x_strbuilder_append_format(
        out, "active: %u\n", node->data.leaf.active_window);
    s_editor_dock_tml_indent(out, indent);
    x_strbuilder_append(out, "windows: [");

    for (u32 i = 0; i < node->data.leaf.window_count; ++i)
    {
      if (i > 0)
      {
        x_strbuilder_append(out, ", ");
      }

      x_strbuilder_append_format(out, "%u", node->data.leaf.windows[i]);
    }

    x_strbuilder_append(out, "]\n");
    return true;
  }

  if (node->type != LDK_EDITOR_DOCK_NODE_SPLIT ||
      !isfinite(node->data.split.ratio))
  {
    return false;
  }

  s_editor_dock_tml_indent(out, indent);
  x_strbuilder_append(out, "type: \"split\"\n");
  s_editor_dock_tml_indent(out, indent);
  x_strbuilder_append_format(out, "axis: \"%s\"\n",
      node->data.split.axis == LDK_EDITOR_DOCK_SPLIT_HORIZONTAL ? "horizontal"
                                                                : "vertical");
  s_editor_dock_tml_indent(out, indent);
  x_strbuilder_append_format(
      out, "ratio: %.9g\n", (double)node->data.split.ratio);
  s_editor_dock_tml_indent(out, indent);
  x_strbuilder_append(out, "first:\n");

  if (!s_editor_dock_layout_node_write(
          out, layout, node->data.split.first, indent + 1, visited_nodes))
  {
    return false;
  }

  s_editor_dock_tml_indent(out, indent);
  x_strbuilder_append(out, "second:\n");
  return s_editor_dock_layout_node_write(
      out, layout, node->data.split.second, indent + 1, visited_nodes);
}

static bool s_editor_dock_layout_write(
    XStrBuilder *out, const LDKEditorDockLayout *layout)
{
  bool visited_nodes[LDK_EDITOR_DOCK_NODE_CAPACITY] = {false};

  if (out == NULL || layout == NULL || layout->name[0] == 0 ||
      !isfinite(layout->properties.inspector_label_width) ||
      layout->properties.inspector_label_width <= 0.0f ||
      !isfinite(layout->properties.project_label_width) ||
      layout->properties.project_label_width <= 0.0f ||
      !isfinite(layout->properties.settings_label_width) ||
      layout->properties.settings_label_width <= 0.0f ||
      !isfinite(layout->properties.project_explorer_tree_width) ||
      layout->properties.project_explorer_tree_width <= 0.0f ||
      layout->window_count > LDK_EDITOR_WINDOW_CAPACITY ||
      layout->node_count > LDK_EDITOR_DOCK_NODE_CAPACITY)
  {
    return false;
  }

  s_editor_dock_tml_indent(out, 2);
  x_strbuilder_append(out, "- name: ");
  s_editor_dock_tml_string_append(out, layout->name);
  x_strbuilder_append_char(out, '\n');
  s_editor_dock_tml_indent(out, 3);
  x_strbuilder_append(out, "properties:\n");
  s_editor_dock_tml_indent(out, 4);
  x_strbuilder_append_format(out, "inspector_label_width: %.9g\n",
      (double)layout->properties.inspector_label_width);
  s_editor_dock_tml_indent(out, 4);
  x_strbuilder_append_format(out, "project_label_width: %.9g\n",
      (double)layout->properties.project_label_width);
  s_editor_dock_tml_indent(out, 4);
  x_strbuilder_append_format(out, "settings_label_width: %.9g\n",
      (double)layout->properties.settings_label_width);
  s_editor_dock_tml_indent(out, 4);
  x_strbuilder_append_format(out, "project_explorer_icon_size: %.9g\n",
      (double)layout->properties.project_explorer_icon_size);
  s_editor_dock_tml_indent(out, 4);
  x_strbuilder_append_format(out, "project_explorer_tree_width: %.9g\n",
      (double)layout->properties.project_explorer_tree_width);
  s_editor_dock_tml_indent(out, 3);
  x_strbuilder_append(out, "windows:\n");

  for (u32 i = 0; i < layout->window_count; ++i)
  {
    const LDKEditorDockLayoutWindow *window = &layout->windows[i];
    const LDKUIRect *rect = &window->floating_rect;

    if (window->id == LDK_EDITOR_WINDOW_ID_INVALID || !isfinite(rect->x) ||
        !isfinite(rect->y) || !isfinite(rect->w) || !isfinite(rect->h) ||
        rect->w <= 0.0f || rect->h <= 0.0f)
    {
      return false;
    }

    s_editor_dock_tml_indent(out, 4);
    x_strbuilder_append_format(out, "- id: %u\n", window->id);
    s_editor_dock_tml_indent(out, 5);
    x_strbuilder_append_format(out, "open: %s\n", window->open ? "true" : "false");
    s_editor_dock_tml_indent(out, 5);
    x_strbuilder_append_format(out, "floating_rect: [%.9g, %.9g, %.9g, %.9g]\n",
        (double)rect->x, (double)rect->y, (double)rect->w, (double)rect->h);
  }

  s_editor_dock_tml_indent(out, 3);
  x_strbuilder_append(out, "tree:\n");

  if (layout->root == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    s_editor_dock_tml_indent(out, 4);
    x_strbuilder_append(out, "type: \"empty\"\n");
    return true;
  }

  return s_editor_dock_layout_node_write(
      out, layout, layout->root, 4, visited_nodes);
}

static bool s_editor_dock_window_ids_from_entry(const TMLDocument *document,
    const TMLEntry *entry, LDKEditorWindowId *windows, u32 *window_count)
{
  if (document == NULL || entry == NULL || windows == NULL ||
      window_count == NULL)
  {
    return false;
  }

  *window_count = 0;

  if (entry->type == TML_VALUE_I64)
  {
    if (!s_editor_dock_window_id_from_entry(entry, &windows[0]))
    {
      return false;
    }

    *window_count = 1;
    return true;
  }

  if (entry->type != TML_VALUE_ARRAY_I64)
  {
    return false;
  }

  TMLI64Slice array;
  if (!tml_entry_get_i64_array(document, entry, &array) || array.count == 0 ||
      array.count > LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY)
  {
    return false;
  }

  for (u32 i = 0; i < array.count; ++i)
  {
    if (array.data[i] <= 0 || array.data[i] > UINT32_MAX)
    {
      return false;
    }

    windows[i] = (LDKEditorWindowId)array.data[i];
  }

  *window_count = array.count;
  return true;
}

static bool s_editor_dock_layout_windows_read(
    LDKEditorDockLayoutReadContext *context, const TMLNode *windows_node)
{
  if (context == NULL || windows_node == NULL ||
      windows_node->child_count > LDK_EDITOR_WINDOW_CAPACITY)
  {
    return false;
  }

  for (u32 i = 0; i < windows_node->child_count; ++i)
  {
    const TMLNode *window_node =
        tml_node_child_at(context->document, windows_node, i);
    const TMLEntry *id_entry =
        tml_node_find_entry(context->document, window_node, "id");
    const TMLEntry *rect_entry =
        tml_node_find_entry(context->document, window_node, "floating_rect");
    LDKEditorWindowId id;
    LDKUIRect rect;
    u8 open = 0;

    if (!s_editor_dock_window_id_from_entry(id_entry, &id) ||
        !s_editor_dock_rect_from_entry(context->document, rect_entry, &rect) ||
        !s_editor_dock_id_list_add(context->saved_windows,
            &context->saved_window_count, LDK_EDITOR_WINDOW_CAPACITY, id))
    {
      return false;
    }

    const LDKEditorDockWindow *dock_window =
        s_editor_dock_window_get_const(context->dock, id);
    if (dock_window == NULL)
    {
      continue;
    }

    const TMLEntry *open_entry =
        tml_node_find_entry(context->document, window_node, "open");
    if (open_entry != NULL && !tml_entry_get_bool(open_entry, &open))
    {
      return false;
    }

    LDKEditorDockLayoutWindow *window =
        &context->layout->windows[context->layout->window_count++];
    window->id = id;
    window->floating_rect = rect;
    window->open = open_entry != NULL ? open != 0 : dock_window->open;
  }

  return true;
}

static bool s_editor_dock_layout_node_read(
    LDKEditorDockLayoutReadContext *context, const TMLNode *source_node,
    u32 depth, i32 *layout_node)
{
  TMLString type;

  if (context == NULL || source_node == NULL || layout_node == NULL ||
      depth > LDK_EDITOR_DOCK_NODE_CAPACITY ||
      !tml_node_get_string(context->document, source_node, "type", &type))
  {
    return false;
  }

  context->source_node_count += 1;
  if (context->source_node_count > LDK_EDITOR_DOCK_NODE_CAPACITY)
  {
    return false;
  }

  if (s_editor_dock_tml_string_equals(type, "empty"))
  {
    *layout_node = LDK_EDITOR_DOCK_INVALID_NODE;
    return true;
  }

  if (s_editor_dock_tml_string_equals(type, "leaf"))
  {
    const TMLEntry *windows_entry =
        tml_node_find_entry(context->document, source_node, "windows");
    const TMLEntry *active_entry =
        tml_node_find_entry(context->document, source_node, "active");
    LDKEditorWindowId saved_leaf_windows[LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY];
    LDKEditorWindowId active_window;
    u32 saved_leaf_window_count;

    if (!s_editor_dock_window_ids_from_entry(context->document, windows_entry,
            saved_leaf_windows, &saved_leaf_window_count) ||
        !s_editor_dock_window_id_from_entry(active_entry, &active_window))
    {
      return false;
    }

    LDKEditorWindowId leaf_windows[LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY];
    u32 leaf_window_count = 0;

    for (u32 i = 0; i < saved_leaf_window_count; ++i)
    {
      LDKEditorWindowId window = saved_leaf_windows[i];

      if (!s_editor_dock_id_list_contains(
              context->saved_windows, context->saved_window_count, window) ||
          !s_editor_dock_id_list_add(context->docked_windows,
              &context->docked_window_count, LDK_EDITOR_WINDOW_CAPACITY,
              window))
      {
        return false;
      }

      if (s_editor_dock_window_get_const(context->dock, window) != NULL)
      {
        leaf_windows[leaf_window_count++] = window;
      }
    }

    if (leaf_window_count == 0)
    {
      *layout_node = LDK_EDITOR_DOCK_INVALID_NODE;
      return true;
    }

    if (context->layout->node_count >= LDK_EDITOR_DOCK_NODE_CAPACITY)
    {
      return false;
    }

    i32 node_index = (i32)context->layout->node_count++;
    LDKEditorDockLayoutNode *node = &context->layout->nodes[node_index];
    node->type = LDK_EDITOR_DOCK_NODE_LEAF;
    node->data.leaf.window_count = leaf_window_count;

    for (u32 i = 0; i < leaf_window_count; ++i)
    {
      node->data.leaf.windows[i] = leaf_windows[i];
    }

    node->data.leaf.active_window = s_editor_dock_id_list_contains(leaf_windows,
                                        leaf_window_count, active_window)
                                        ? active_window
                                        : leaf_windows[0];

    *layout_node = node_index;
    return true;
  }

  if (!s_editor_dock_tml_string_equals(type, "split"))
  {
    return false;
  }

  TMLString axis;
  const TMLEntry *ratio_entry =
      tml_node_find_entry(context->document, source_node, "ratio");
  const TMLNode *first_node =
      tml_node_find_child(context->document, source_node, "first");
  const TMLNode *second_node =
      tml_node_find_child(context->document, source_node, "second");
  float ratio;
  LDKEditorDockSplitAxis split_axis;
  i32 first;
  i32 second;

  if (!tml_node_get_string(context->document, source_node, "axis", &axis) ||
      !s_editor_dock_float_from_entry(ratio_entry, &ratio) ||
      first_node == NULL || second_node == NULL)
  {
    return false;
  }

  if (s_editor_dock_tml_string_equals(axis, "horizontal"))
  {
    split_axis = LDK_EDITOR_DOCK_SPLIT_HORIZONTAL;
  }
  else if (s_editor_dock_tml_string_equals(axis, "vertical"))
  {
    split_axis = LDK_EDITOR_DOCK_SPLIT_VERTICAL;
  }
  else
  {
    return false;
  }

  if (!s_editor_dock_layout_node_read(context, first_node, depth + 1, &first) ||
      !s_editor_dock_layout_node_read(context, second_node, depth + 1, &second))
  {
    return false;
  }

  if (first == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    *layout_node = second;
    return true;
  }

  if (second == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    *layout_node = first;
    return true;
  }

  if (context->layout->node_count >= LDK_EDITOR_DOCK_NODE_CAPACITY)
  {
    return false;
  }

  i32 node_index = (i32)context->layout->node_count++;
  LDKEditorDockLayoutNode *node = &context->layout->nodes[node_index];
  node->type = LDK_EDITOR_DOCK_NODE_SPLIT;
  node->data.split.first = first;
  node->data.split.second = second;
  node->data.split.ratio = s_editor_dock_clampf(
      ratio, LDK_EDITOR_DOCK_SIZE_MIN, LDK_EDITOR_DOCK_SIZE_MAX);
  node->data.split.axis = split_axis;
  *layout_node = node_index;
  return true;
}

static bool s_editor_dock_layout_read(const TMLDocument *document,
    const TMLNode *layout_node, const LDKEditorDockState *dock,
    LDKEditorDockLayout *layout)
{
  LDKEditorDockLayoutReadContext context;
  const TMLNode *properties_node;
  const TMLNode *windows_node;
  const TMLNode *tree_node;
  TMLString name;

  if (document == NULL || layout_node == NULL || dock == NULL ||
      layout == NULL ||
      !tml_node_get_string(document, layout_node, "name", &name))
  {
    return false;
  }

  memset(layout, 0, sizeof(*layout));
  layout->root = LDK_EDITOR_DOCK_INVALID_NODE;
  layout->properties.inspector_label_width =
      LDK_EDITOR_INSPECTOR_LABEL_WIDTH_DEFAULT;
  layout->properties.project_label_width =
      LDK_EDITOR_PROJECT_LABEL_WIDTH_DEFAULT;
  layout->properties.settings_label_width =
      LDK_EDITOR_SETTINGS_LABEL_WIDTH_DEFAULT;
  layout->properties.project_explorer_icon_size = 48.0f;
  layout->properties.project_explorer_tree_width =
      LDK_EDITOR_FILE_EXPLORER_TREE_WIDTH_DEFAULT;

  if (!s_editor_dock_layout_name_copy(layout->name, sizeof(layout->name), name))
  {
    return false;
  }

  properties_node = tml_node_find_child(document, layout_node, "properties");
  if (properties_node != NULL)
  {
    const TMLEntry *entry = tml_node_find_entry(
        document, properties_node, "inspector_label_width");
    if (entry != NULL &&
        (!s_editor_dock_float_from_entry(
             entry, &layout->properties.inspector_label_width) ||
            layout->properties.inspector_label_width <= 0.0f))
    {
      return false;
    }

    entry = tml_node_find_entry(
        document, properties_node, "project_label_width");
    if (entry != NULL &&
        (!s_editor_dock_float_from_entry(
             entry, &layout->properties.project_label_width) ||
            layout->properties.project_label_width <= 0.0f))
    {
      return false;
    }

    entry =
        tml_node_find_entry(document, properties_node, "settings_label_width");
    if (entry != NULL &&
        (!s_editor_dock_float_from_entry(
             entry, &layout->properties.settings_label_width) ||
            layout->properties.settings_label_width <= 0.0f))
    {
      return false;
    }

    entry = tml_node_find_entry(
        document, properties_node, "project_explorer_icon_size");
    if (entry != NULL &&
        (!s_editor_dock_float_from_entry(
             entry, &layout->properties.project_explorer_icon_size) ||
            layout->properties.project_explorer_icon_size <= 0.0f))
    {
      return false;
    }

    entry = tml_node_find_entry(
        document, properties_node, "project_explorer_tree_width");
    if (entry != NULL &&
        (!s_editor_dock_float_from_entry(
             entry, &layout->properties.project_explorer_tree_width) ||
            layout->properties.project_explorer_tree_width <= 0.0f))
    {
      return false;
    }
  }

  windows_node = tml_node_find_child(document, layout_node, "windows");
  tree_node = tml_node_find_child(document, layout_node, "tree");
  if (windows_node == NULL || tree_node == NULL)
  {
    return false;
  }

  memset(&context, 0, sizeof(context));
  context.document = document;
  context.dock = dock;
  context.layout = layout;

  if (!s_editor_dock_layout_windows_read(&context, windows_node) ||
      !s_editor_dock_layout_node_read(&context, tree_node, 0, &layout->root))
  {
    return false;
  }

  return true;
}

static i32 s_editor_dock_layout_apply_node(LDKEditorDockState *dock,
    const LDKEditorDockLayout *layout, i32 layout_node)
{
  if (dock == NULL || layout == NULL || layout_node < 0 ||
      (u32)layout_node >= layout->node_count)
  {
    return LDK_EDITOR_DOCK_INVALID_NODE;
  }

  const LDKEditorDockLayoutNode *node = &layout->nodes[layout_node];
  if (node->type == LDK_EDITOR_DOCK_NODE_LEAF)
  {
    LDKEditorWindowId windows[LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY];
    u32 window_count = 0;

    for (u32 i = 0; i < node->data.leaf.window_count; ++i)
    {
      LDKEditorWindowId window = node->data.leaf.windows[i];
      if (s_editor_dock_window_get(dock, window) != NULL)
      {
        windows[window_count++] = window;
      }
    }

    if (window_count == 0)
    {
      return LDK_EDITOR_DOCK_INVALID_NODE;
    }

    LDKEditorWindowId active_window =
        s_editor_dock_id_list_contains(
            windows, window_count, node->data.leaf.active_window)
            ? node->data.leaf.active_window
            : windows[0];

    return s_editor_dock_leaf_create_tabs(
        dock, windows, window_count, active_window);
  }

  if (node->type != LDK_EDITOR_DOCK_NODE_SPLIT)
  {
    return LDK_EDITOR_DOCK_INVALID_NODE;
  }

  i32 first =
      s_editor_dock_layout_apply_node(dock, layout, node->data.split.first);
  i32 second =
      s_editor_dock_layout_apply_node(dock, layout, node->data.split.second);

  if (first == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return second;
  }

  if (second == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return first;
  }

  return s_editor_dock_split_create(
      dock, node->data.split.axis, node->data.split.ratio, first, second);
}

static bool s_editor_dock_layout_apply(
    LDKEditorDockState *dock, const LDKEditorDockLayout *layout)
{
  LDKEditorWindowId closed_windows[LDK_EDITOR_WINDOW_CAPACITY];
  u32 closed_window_count = 0;

  if (dock == NULL || layout == NULL)
  {
    return false;
  }

  LDKEditorDockState candidate = *dock;
  memset(candidate.nodes, 0, sizeof(candidate.nodes));
  candidate.root = LDK_EDITOR_DOCK_INVALID_NODE;
  candidate.target_overlay_window_id = 0;
  candidate.pending_focus_window = LDK_EDITOR_WINDOW_ID_INVALID;
  candidate.last_focused_window = LDK_EDITOR_WINDOW_ID_INVALID;
  candidate.last_focused_leaf = LDK_EDITOR_DOCK_INVALID_NODE;
  s_editor_dock_drag_reset(&candidate.drag);
  s_editor_dock_resize_reset(&candidate.resize);

  for (u32 i = 0; i < candidate.window_count; ++i)
  {
    candidate.windows[i].leaf = LDK_EDITOR_DOCK_INVALID_NODE;
    candidate.windows[i].ui_window_id = 0;
  }

  for (u32 i = 0; i < layout->window_count; ++i)
  {
    LDKEditorDockWindow *window =
        s_editor_dock_window_get(&candidate, layout->windows[i].id);
    if (window != NULL)
    {
      window->floating_rect = layout->windows[i].floating_rect;
      window->open = layout->windows[i].open;
    }
  }

  if (layout->root != LDK_EDITOR_DOCK_INVALID_NODE)
  {
    candidate.root =
        s_editor_dock_layout_apply_node(&candidate, layout, layout->root);
    if (candidate.root == LDK_EDITOR_DOCK_INVALID_NODE)
    {
      return false;
    }

    candidate.nodes[candidate.root].parent = LDK_EDITOR_DOCK_INVALID_NODE;
  }

  s_editor_dock_window_locations_refresh(&candidate);

  for (u32 i = 0; i < candidate.window_count; ++i)
  {
    const LDKEditorDockWindow *previous =
        s_editor_dock_window_get(dock, candidate.windows[i].window.id);

    if (previous != NULL && previous->open && !candidate.windows[i].open)
    {
      closed_windows[closed_window_count++] = candidate.windows[i].window.id;
    }
  }

  *dock = candidate;
  if (dock->editor)
  {
    dock->editor->inspector_label_width =
        layout->properties.inspector_label_width;
    dock->editor->project_label_width =
        layout->properties.project_label_width;
    dock->editor->settings_label_width =
        layout->properties.settings_label_width;
    ldki_editor_file_explorer_zoom_set(
        layout->properties.project_explorer_icon_size);
    ldki_editor_file_explorer_tree_width_set(
        layout->properties.project_explorer_tree_width);
  }

  for (u32 i = 0; i < closed_window_count; ++i)
  {
    s_editor_dock_window_closed_event_push(closed_windows[i]);
  }

  return true;
}

static u32 s_editor_dock_layout_find(
    const LDKEditorDockLayouts *layouts, const char *layout_name)
{
  if (layouts == NULL || layout_name == NULL ||
      layouts->layout_count > LDK_EDITOR_DOCK_LAYOUT_CAPACITY)
  {
    return LDK_EDITOR_DOCK_INVALID_LAYOUT;
  }

  for (u32 i = 0; i < layouts->layout_count; ++i)
  {
    if (strcmp(layouts->layouts[i].name, layout_name) == 0)
    {
      return i;
    }
  }

  return LDK_EDITOR_DOCK_INVALID_LAYOUT;
}

/*
 * Serializes all named dock layouts to TML. Before writing, the currently
 * selected layout is refreshed from the live dock state.
 */
static bool s_editor_dock_to_tml(XStrBuilder *out)
{
  LDKEditorDockLayouts layouts = s_editor_dock_layouts;
  LDKEditorDockLayout current_layout;
  const char *current_name;

  if (out == NULL || !s_editor_dock.initialized)
  {
    return false;
  }

  if (layouts.layout_count == 0)
  {
    layouts.layout_count = 1;
    layouts.current_layout = 0;
    current_name = "default";
  }
  else
  {
    if (layouts.layout_count > LDK_EDITOR_DOCK_LAYOUT_CAPACITY ||
        layouts.current_layout >= layouts.layout_count)
    {
      return false;
    }

    current_name = layouts.layouts[layouts.current_layout].name;
  }

  if (!s_editor_dock_layout_snapshot(
          &current_layout, &s_editor_dock, current_name))
  {
    return false;
  }

  layouts.layouts[layouts.current_layout] = current_layout;

  for (u32 i = 0; i < layouts.layout_count; ++i)
  {
    for (u32 j = i + 1; j < layouts.layout_count; ++j)
    {
      if (strcmp(layouts.layouts[i].name, layouts.layouts[j].name) == 0)
      {
        return false;
      }
    }
  }

  x_strbuilder_clear(out);
  x_strbuilder_append(out, "dock:\n");
  x_strbuilder_append_format(
      out, "  version: %u\n", LDK_EDITOR_DOCK_TML_VERSION);
  x_strbuilder_append(out, "  current: ");
  s_editor_dock_tml_string_append(
      out, layouts.layouts[layouts.current_layout].name);
  x_strbuilder_append_char(out, '\n');
  x_strbuilder_append(out, "  layouts:\n");

  for (u32 i = 0; i < layouts.layout_count; ++i)
  {
    if (!s_editor_dock_layout_write(out, &layouts.layouts[i]))
    {
      x_strbuilder_clear(out);
      return false;
    }
  }

  s_editor_dock_layouts = layouts;
  return true;
}

/*
 * Deserializes a named layout collection and applies either the explicitly
 * requested layout or the layout selected by the document's current field.
 * The live dock and stored layouts are only replaced after the complete
 * document has been validated.
 */
static bool s_editor_dock_from_tml(const char *source, const char *layout_name)
{
  TMLParseResult parse;
  const TMLNode *dock_node;
  const TMLNode *layouts_node;
  TMLDocument *document;
  LDKEditorDockLayouts layouts;
  TMLString current_name = {0};
  i64 version;
  bool has_current;
  bool ok = false;

  if (source == NULL || !s_editor_dock.initialized)
  {
    return false;
  }

  parse = tml_parse(source);
  if (!parse.ok)
  {
    return false;
  }

  document = parse.document;
  memset(&layouts, 0, sizeof(layouts));
  layouts.current_layout = LDK_EDITOR_DOCK_INVALID_LAYOUT;

  dock_node = tml_path_find_node(document, "dock");
  if (dock_node == NULL ||
      !tml_node_get_i64(document, dock_node, "version", &version) ||
      version != LDK_EDITOR_DOCK_TML_VERSION)
  {
    goto cleanup;
  }

  has_current =
      tml_node_get_string(document, dock_node, "current", &current_name) != 0;

  layouts_node = tml_node_find_child(document, dock_node, "layouts");
  if (layouts_node == NULL || layouts_node->child_count == 0 ||
      layouts_node->child_count > LDK_EDITOR_DOCK_LAYOUT_CAPACITY)
  {
    goto cleanup;
  }

  for (u32 i = 0; i < layouts_node->child_count; ++i)
  {
    const TMLNode *layout_node = tml_node_child_at(document, layouts_node, i);
    LDKEditorDockLayout *layout = &layouts.layouts[layouts.layout_count];

    if (!s_editor_dock_layout_read(
            document, layout_node, &s_editor_dock, layout))
    {
      goto cleanup;
    }

    for (u32 j = 0; j < layouts.layout_count; ++j)
    {
      if (strcmp(layouts.layouts[j].name, layout->name) == 0)
      {
        goto cleanup;
      }
    }

    layouts.layout_count += 1;
  }

  if (layout_name != NULL)
  {
    for (u32 i = 0; i < layouts.layout_count; ++i)
    {
      if (strcmp(layouts.layouts[i].name, layout_name) == 0)
      {
        layouts.current_layout = i;
        break;
      }
    }

    /*
     * An explicitly requested layout must exist. It must not silently fall
     * back to the persisted current or default layout.
     */
    if (layouts.current_layout == LDK_EDITOR_DOCK_INVALID_LAYOUT)
    {
      goto cleanup;
    }
  }
  else
  {
    if (has_current)
    {
      for (u32 i = 0; i < layouts.layout_count; ++i)
      {
        if (s_editor_dock_tml_string_equals(
                current_name, layouts.layouts[i].name))
        {
          layouts.current_layout = i;
          break;
        }
      }
    }

    if (layouts.current_layout == LDK_EDITOR_DOCK_INVALID_LAYOUT)
    {
      for (u32 i = 0; i < layouts.layout_count; ++i)
      {
        if (strcmp(layouts.layouts[i].name, "default") == 0)
        {
          layouts.current_layout = i;
          break;
        }
      }
    }

    if (layouts.current_layout == LDK_EDITOR_DOCK_INVALID_LAYOUT)
    {
      layouts.current_layout = 0;
    }
  }

  if (!s_editor_dock_layout_apply(
          &s_editor_dock, &layouts.layouts[layouts.current_layout]))
  {
    goto cleanup;
  }

  s_editor_dock_layouts = layouts;
  ok = true;

cleanup:
  tml_document_free(document);
  return ok;
}

u32 ldki_editor_dock_layout_count(void)
{
  if (!s_editor_dock.initialized ||
      s_editor_dock_layouts.layout_count > LDK_EDITOR_DOCK_LAYOUT_CAPACITY)
  {
    return 0;
  }

  return s_editor_dock_layouts.layout_count;
}

const char *ldki_editor_dock_layout_name_get(u32 index)
{
  if (!s_editor_dock.initialized ||
      index >= s_editor_dock_layouts.layout_count ||
      s_editor_dock_layouts.layout_count > LDK_EDITOR_DOCK_LAYOUT_CAPACITY)
  {
    return NULL;
  }

  return s_editor_dock_layouts.layouts[index].name;
}

const char *ldki_editor_dock_layout_current_name_get(void)
{
  if (!s_editor_dock.initialized || s_editor_dock_layouts.current_layout >=
                                        s_editor_dock_layouts.layout_count)
  {
    return NULL;
  }

  return s_editor_dock_layouts.layouts[s_editor_dock_layouts.current_layout]
      .name;
}

/**
 * Creates a new named layout from the current live dock state, appends it to
 * the layout collection, and makes it the current layout.
 */
bool ldki_editor_dock_layout_create(const char *layout_name)
{
  LDKEditorDockLayouts layouts = s_editor_dock_layouts;
  LDKEditorDockLayout layout;
  size_t layout_name_length;

  if (!s_editor_dock.initialized || layout_name == NULL)
  {
    return false;
  }

  layout_name_length = strlen(layout_name);
  if (layout_name_length == 0 ||
      layout_name_length >= LDK_EDITOR_DOCK_LAYOUT_NAME_CAPACITY ||
      layouts.layout_count > LDK_EDITOR_DOCK_LAYOUT_CAPACITY)
    return false;
  if (layouts.layout_count > 0 && layouts.current_layout >= layouts.layout_count)
    return false;
  if (s_editor_dock_layout_find(&layouts, layout_name) !=
      LDK_EDITOR_DOCK_INVALID_LAYOUT)
    return false;
  /*
   * On a fresh installation, preserve the existing live layout as "default"
   * before creating the first custom layout.
   */
  if (layouts.layout_count == 0 && strcmp(layout_name, "default") != 0)
  {
    if (!s_editor_dock_layout_snapshot(
            &layouts.layouts[0], &s_editor_dock, "default"))
    {
      return false;
    }

    layouts.layout_count = 1;
    layouts.current_layout = 0;
  }

  if (layouts.layout_count >= LDK_EDITOR_DOCK_LAYOUT_CAPACITY ||
      !s_editor_dock_layout_snapshot(&layout, &s_editor_dock, layout_name))
  {
    return false;
  }

  layouts.layouts[layouts.layout_count] = layout;
  layouts.current_layout = layouts.layout_count;
  layouts.layout_count += 1;

  s_editor_dock_layouts = layouts;
  return true;
}

/**
 * Saves changes to the outgoing layout, applies the requested layout, and
 * marks it as current. Nothing is committed if snapshotting or applying fails.
 */
bool ldki_editor_dock_set_current(const char *layout_name)
{
  LDKEditorDockLayouts layouts = s_editor_dock_layouts;
  LDKEditorDockLayout outgoing_layout;
  u32 target_layout;

  if (!s_editor_dock.initialized || layout_name == NULL ||
      layout_name[0] == 0 || layouts.layout_count == 0 ||
      layouts.layout_count > LDK_EDITOR_DOCK_LAYOUT_CAPACITY ||
      layouts.current_layout >= layouts.layout_count)
  {
    return false;
  }

  target_layout = s_editor_dock_layout_find(&layouts, layout_name);
  if (target_layout == LDK_EDITOR_DOCK_INVALID_LAYOUT)
  {
    return false;
  }

  if (target_layout == layouts.current_layout)
  {
    return true;
  }

  if (!s_editor_dock_layout_snapshot(&outgoing_layout, &s_editor_dock,
          layouts.layouts[layouts.current_layout].name))
  {
    return false;
  }

  layouts.layouts[layouts.current_layout] = outgoing_layout;

  if (!s_editor_dock_layout_apply(
          &s_editor_dock, &layouts.layouts[target_layout]))
  {
    return false;
  }

  layouts.current_layout = target_layout;
  s_editor_dock_layouts = layouts;
  return true;
}

/**
 * Deletes a named layout. The default layout cannot be deleted. If the
 * deleted layout is current, the default layout is applied and made current.
 */
bool ldki_editor_dock_layout_delete(const char *layout_name)
{
  LDKEditorDockLayouts layouts = s_editor_dock_layouts;
  LDKEditorDockState dock = s_editor_dock;
  u32 deleted_layout;
  u32 next_current_layout;

  if (!dock.initialized || layout_name == NULL || layout_name[0] == 0 ||
      layouts.layout_count == 0 ||
      layouts.layout_count > LDK_EDITOR_DOCK_LAYOUT_CAPACITY ||
      layouts.current_layout >= layouts.layout_count)
  {
    return false;
  }

  deleted_layout = s_editor_dock_layout_find(&layouts, layout_name);
  if (deleted_layout == LDK_EDITOR_DOCK_INVALID_LAYOUT ||
      strcmp(layouts.layouts[deleted_layout].name, "default") == 0)
  {
    return false;
  }

  next_current_layout = layouts.current_layout;

  if (deleted_layout == layouts.current_layout)
  {
    u32 default_layout = s_editor_dock_layout_find(&layouts, "default");
    if (default_layout == LDK_EDITOR_DOCK_INVALID_LAYOUT ||
        !s_editor_dock_layout_apply(&dock, &layouts.layouts[default_layout]))
    {
      return false;
    }

    next_current_layout = default_layout;
  }

  for (u32 i = deleted_layout; i + 1 < layouts.layout_count; ++i)
  {
    layouts.layouts[i] = layouts.layouts[i + 1];
  }

  layouts.layout_count -= 1;
  memset(&layouts.layouts[layouts.layout_count], 0,
      sizeof(layouts.layouts[layouts.layout_count]));

  if (next_current_layout > deleted_layout)
  {
    next_current_layout -= 1;
  }

  layouts.current_layout = next_current_layout;
  s_editor_dock = dock;
  s_editor_dock_layouts = layouts;
  return true;
}

bool ldki_editor_dock_layout_save(XStrBuilder *out)
{
  XFSPath path = {0};
  const char *appdata = getenv("APPDATA");
  x_fs_path(&path, appdata, "ldk", "layout.tml");

  if (!s_editor_dock_to_tml(out))
    return false;
  return x_io_write_text(path.buf, x_strbuilder_to_string(out));
}

bool ldki_editor_dock_layout_load(const char *layout_name)
{
  XFSPath path = {0};
  const char *appdata = getenv("APPDATA");
  if (appdata == NULL || appdata[0] == 0)
  {
    return false;
  }

  x_fs_path(&path, appdata, "ldk", "layout.tml");

  char *buffer = x_io_read_text(path.buf, NULL);
  if (buffer == NULL)
  {
    return false;
  }

  bool loaded = s_editor_dock_from_tml(buffer, layout_name);
  X_IO_FREE(buffer);
  return loaded;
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

  window = s_editor_dock_window_get_const(&s_editor_dock, window_id);
  if (window == NULL || !window->open || window->ui_window_id == 0)
  {
    return false;
  }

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
  }

  s_editor_dock_drag_reset(&dock->drag);
  s_editor_dock_resize_reset(&dock->resize);
}

bool ldk_editor_dock_init(LDKEditorContext *editor)
{
  if (editor == NULL)
  {
    return false;
  }

  LDKEditorDockState *dock = &s_editor_dock;
  s_editor_dock_layout_reset_preserving_windows(dock);
  dock->editor = editor;
  if (!isfinite(editor->inspector_label_width) ||
      editor->inspector_label_width <= 0.0f)
  {
    editor->inspector_label_width =
        LDK_EDITOR_INSPECTOR_LABEL_WIDTH_DEFAULT;
  }
  if (!isfinite(editor->project_label_width) ||
      editor->project_label_width <= 0.0f)
  {
    editor->project_label_width =
        LDK_EDITOR_PROJECT_LABEL_WIDTH_DEFAULT;
  }
  if (!isfinite(editor->settings_label_width) ||
      editor->settings_label_width <= 0.0f)
  {
    editor->settings_label_width =
        LDK_EDITOR_SETTINGS_LABEL_WIDTH_DEFAULT;
  }

  if (!s_editor_builtin_windows_add(editor, dock))
  {
    return false;
  }

  i32 project_leaf =
      s_editor_dock_leaf_create(dock, LDK_EDITOR_WINDOW_PROJECT_EXPLORER);
  i32 scene_leaf = s_editor_dock_leaf_create(dock, LDK_EDITOR_WINDOW_SCENE);

  const LDKEditorWindowId bottom_windows[] = {
      LDK_EDITOR_WINDOW_INSPECTOR, LDK_EDITOR_WINDOW_CONSOLE};

  i32 bottom_leaf = s_editor_dock_leaf_create_tabs(dock, bottom_windows,
      (u32)(sizeof(bottom_windows) / sizeof(bottom_windows[0])),
      LDK_EDITOR_WINDOW_INSPECTOR);

  if (project_leaf == LDK_EDITOR_DOCK_INVALID_NODE ||
      scene_leaf == LDK_EDITOR_DOCK_INVALID_NODE ||
      bottom_leaf == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return false;
  }

  i32 right_split = s_editor_dock_split_create(
      dock, LDK_EDITOR_DOCK_SPLIT_VERTICAL, 0.66f, scene_leaf, bottom_leaf);

  if (right_split == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return false;
  }

  i32 root = s_editor_dock_split_create(
      dock, LDK_EDITOR_DOCK_SPLIT_HORIZONTAL, 0.25f, project_leaf, right_split);

  if (root == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return false;
  }

  dock->root = root;
  dock->nodes[root].parent = LDK_EDITOR_DOCK_INVALID_NODE;
  s_editor_dock_window_locations_refresh(dock);
  dock->initialized = true;
  return true;
}

void ldk_editor_dock_update(LDKEditorContext *editor)
{
  LDKEditorDockState *dock = &s_editor_dock;
  if (editor == NULL || !dock->initialized)
  {
    return;
  }

  LDKUIContext *ui = &editor->ui;
  LDKUIRect workspace = s_editor_dock_workspace_rect(ui);

  if (dock->root != LDK_EDITOR_DOCK_INVALID_NODE)
  {
    s_editor_dock_layout_node(dock, dock->root, workspace);
  }

  s_editor_dock_pointer_focus_update(dock, ui);
  s_editor_dock_windows_draw(dock, editor);

  if (dock->pending_focus_window != LDK_EDITOR_WINDOW_ID_INVALID)
  {
    LDKEditorDockWindow *window =
        s_editor_dock_window_get(dock, dock->pending_focus_window);
    if (window == NULL || !window->open)
    {
      dock->pending_focus_window = LDK_EDITOR_WINDOW_ID_INVALID;
    }
    else
    {
      LDKUIId ui_window_id = window->ui_window_id;
      if (window->leaf != LDK_EDITOR_DOCK_INVALID_NODE)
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

  bool split_resizing = s_editor_dock_split_resize_update(dock, ui);
  if (!split_resizing)
  {
    s_editor_dock_tab_drag_update(dock, ui);
    s_editor_dock_floating_drag_update(dock, ui);
    s_editor_dock_active_drag_update(dock, editor, workspace);
  }
}

void ldk_editor_dock_terminate(LDKEditorContext *editor)
{
  (void)editor;
  ldki_editor_animation_terminate();
  ldki_editor_texture_atlas_terminate(editor);
  ldki_editor_terrain_terminate(editor);

  s_editor_dock = (LDKEditorDockState){.root = LDK_EDITOR_DOCK_INVALID_NODE};
  s_editor_dock_layouts =
      (LDKEditorDockLayouts){.current_layout = LDK_EDITOR_DOCK_INVALID_LAYOUT};
}

