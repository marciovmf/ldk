#ifndef LDK_EDITOR_DOCK_PRIVATE_H
#define LDK_EDITOR_DOCK_PRIVATE_H

#include "ldk_editor_dock.h"

#ifndef LDK_EDITOR_DOCK_NODE_CAPACITY
#define LDK_EDITOR_DOCK_NODE_CAPACITY 32
#endif

#ifndef LDK_EDITOR_WINDOW_CAPACITY
#define LDK_EDITOR_WINDOW_CAPACITY 64
#endif

#ifndef LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY
#define LDK_EDITOR_DOCK_LEAF_WINDOW_CAPACITY 16
#endif

#define LDK_EDITOR_DOCK_INVALID_NODE (-1)
#define LDK_EDITOR_WINDOW_ID_INVALID ((LDKEditorWindowId)0)
#define LDK_EDITOR_DOCK_SIZE_MAX 0.95f
#define LDK_EDITOR_DOCK_SIZE_MIN 0.05f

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

typedef enum LDKEditorDockAutoHideEdge
{
  LDK_EDITOR_DOCK_PINNED = 0,
  LDK_EDITOR_DOCK_AUTO_HIDE_LEFT,
  LDK_EDITOR_DOCK_AUTO_HIDE_RIGHT,
  LDK_EDITOR_DOCK_AUTO_HIDE_BOTTOM
} LDKEditorDockAutoHideEdge;

typedef struct LDKEditorDockWindow
{
  LDKEditorWindow window;
  LDKUIRect floating_rect;
  LDKUIId ui_window_id;
  i32 leaf;
  bool open;
  LDKEditorDockAutoHideEdge auto_hide_edge;
  // Zero selects the nearest edge automatically; a context choice overrides it.
  LDKEditorDockAutoHideEdge auto_hide_preferred_edge;
  float auto_hide_extent;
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
  LDKUIId expanded_game_ui_id;
  LDKEditorWindowId auto_hide_active;
  LDKUIRect auto_hide_rect;
  LDKUIId auto_hide_ui_id;
  LDKUIId auto_hide_rail_ids[3];
  LDKEditorWindowId pin_requested;
  LDKEditorDockAutoHideEdge pin_requested_edge;
  LDKEditorWindowId pending_focus_window;
  LDKEditorWindowId last_focused_window;
  i32 last_focused_leaf;
  i32 root;
  bool initialized;
} LDKEditorDockState;

float ldki_editor_dock_clampf(float value, float min_value, float max_value);
void ldki_editor_dock_drag_reset(LDKEditorDockDrag *drag);
bool ldki_editor_dock_leaf_can_add(
    const LDKEditorDockState *dock, i32 leaf_index);
bool ldki_editor_dock_leaf_contains(
    const LDKEditorDockLeaf *leaf, LDKEditorWindowId window);
i32 ldki_editor_dock_leaf_create(
    LDKEditorDockState *dock, LDKEditorWindowId window);
i32 ldki_editor_dock_leaf_create_tabs(LDKEditorDockState *dock,
    const LDKEditorWindowId *windows, u32 window_count,
    LDKEditorWindowId active_window);
void ldki_editor_dock_resize_reset(LDKEditorDockResize *resize);
i32 ldki_editor_dock_split_create(LDKEditorDockState *dock,
    LDKEditorDockSplitAxis axis, float ratio, i32 first, i32 second);
bool ldki_editor_dock_window_add(LDKEditorDockState *dock,
    const LDKEditorWindow *window, LDKUIRect floating_rect);
void ldki_editor_dock_window_closed_event_push(
    LDKEditorWindowId window_id);
LDKEditorDockWindow *ldki_editor_dock_window_get(
    LDKEditorDockState *dock, LDKEditorWindowId id);
const LDKEditorDockWindow *ldki_editor_dock_window_get_const(
    const LDKEditorDockState *dock, LDKEditorWindowId id);
void ldki_editor_dock_window_locations_refresh(LDKEditorDockState *dock);
bool ldki_editor_dock_window_cacheable(LDKEditorWindowId window_id);
void ldki_editor_dock_window_content_draw(LDKEditorDockState *dock,
    LDKEditorContext *editor, LDKEditorWindowId window_id);

LDKEditorDockState *ldki_editor_dock_state_get(void);
bool ldki_editor_dock_windows_initialize(
    LDKEditorContext *editor, LDKEditorDockState *dock);
i32 ldki_editor_dock_window_preferred_leaf(const LDKEditorDockState *dock);
void ldki_editor_dock_window_hidden(LDKEditorWindowId window_id);
void ldki_editor_dock_windows_terminate(LDKEditorContext *editor);
void ldki_editor_dock_layout_terminate(void);
void ldki_editor_dock_auto_hide_reset(LDKEditorDockState *dock);

#endif // LDK_EDITOR_DOCK_PRIVATE_H
