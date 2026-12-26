/**
 * # Graph editor
 *
 * Immediate-mode graph canvas. The caller owns nodes, pins, links and their
 * semantics. Positions and sizes are in graph coordinates; widget rectangles
 * are in screen coordinates.
 */
#ifndef LDK_UI_GRAPH_H
#define LDK_UI_GRAPH_H

#include <module/ldk_ui.h>

#ifdef __cplusplus
extern "C"
{
#endif

  typedef struct LDKUIGraphPinRef
  {
    u32 node;
    u32 pin;
  } LDKUIGraphPinRef;

  typedef struct LDKUIGraphPin
  {
    u32 id;
    const char *label;
    rgba32 color;
    bool output;
    float widget_width; /* optional inline input widget, in graph units */
    bool execution; /* Semantic execution pin, independent of color. */
    bool group; /* Expanded parent: visible but not a connection endpoint. */
    u8 depth; /* Visual indentation of child pins. */
  } LDKUIGraphPin;

  typedef struct LDKUIGraphNode
  {
    u32 id;
    const char *title;
    LDKUIPoint position;
    float width;
    float body_height;
    const LDKUIGraphPin *pins;
    u32 pin_count;
    bool body_before_pins; /* Optional configuration area above the pins. */
    rgba32 highlight; /* Optional header background. Zero uses the theme. */
    bool selected; /* Transient membership in the box selection. */
    bool vertical_execution; /* Execution inputs at top, outputs at bottom. */
    u32 group_id; /* Optional presentation-only membership. */
    /* Optional region presentation. No graph semantics or serialization. */
    u32 region_parent;
    u32 region_manual_parent; /* Optional editor hint for unconnected nodes. */
    u32 region_completed_pin;
    u32 region_depth;
    float region_left; /* Distance from the node anchor to the expanded left edge. */
    float region_width, region_height;
    bool region, region_folded, region_hidden;
  } LDKUIGraphNode;

  typedef struct LDKUIGraphGroup
  {
    u32 id;
    const char *title;
    const char *description;
    bool folded;
  } LDKUIGraphGroup;

  typedef struct LDKUIGraphLink
  {
    u32 id;
    LDKUIGraphPinRef from;
    LDKUIGraphPinRef to;
    rgba32 color;
  } LDKUIGraphLink;

  typedef enum LDKUIGraphInteraction
  {
    LDK_UI_GRAPH_IDLE,
    LDK_UI_GRAPH_MOVE,
    LDK_UI_GRAPH_PAN,
    LDK_UI_GRAPH_CONNECT,
    LDK_UI_GRAPH_BOX_SELECT,
  } LDKUIGraphInteraction;

  /** Zero-initialize before first use. All node, pin and link IDs are nonzero. */
  typedef struct LDKUIGraphState
  {
    LDKUIPoint pan;
    float zoom;
    u32 selected_node;
    u32 selected_link;
    LDKUIGraphInteraction interaction;
    LDKUIGraphPinRef drag_pin;
    LDKUIPoint previous_cursor;
    LDKUIId capture_id;
    u32 last_frame;
    bool box_selection; /* True when selected flags define the selection. */
    LDKUIPoint box_origin;
    u32 node_press_id;
    u32 node_click_id;
    u64 node_click_ticks;
    LDKUIPoint node_click_position;
    u32 branch_click_node;
    u32 branch_last_click_node;
    u64 branch_last_click_ticks;
    LDKUIPoint branch_last_click;
    LDKUIId branch_canvas_id;
    bool fit_requested;
    bool window_flow_shortcuts; /* Allow flow navigation with a selected node in the focused window. */
    u32 flow_output_prefix; /* One-based execution output index; zero means default. */
    u32 focus_node_requested; /* Nonzero node ID to select and frame on next draw. */
    u32 link_click_id;
    u64 link_click_ticks;
    LDKUIPoint link_click_position;
    bool link_click_shift;
    u64 focus_ticks;
    LDKUIPoint focus_from, focus_to;
    float focus_zoom_from, focus_zoom_to;
    float focus_duration;
    bool pan_dragged;
    bool group_header_pressed;
    LDKUIPoint drag_origin;
    /* Optional platform capture, configured by the host in physical pixels. */
    LDKWindow mouse_window;
    float mouse_scale;
    bool mouse_captured;
    LDKUIGraphGroup *groups; /* Borrowed for the duration of a draw. */
    u32 group_count;
    u32 selected_group;
    bool inspect_disabled; /* Allow context-node inspection when read-only. */
  } LDKUIGraphState;

  typedef struct LDKUIGraphResult
  {
    bool node_moved;
    bool link_requested;
    LDKUIGraphPinRef from;
    LDKUIGraphPinRef to;
    bool group_changed;
    bool execution_conflict; /* Occupied execution output; no link requested. */
    LDKUIGraphPinRef context_pin; /* Right-clicked row, including a group. */
    bool context_output;
    u32 context_group; /* Right-clicked group background or header. */
    u32 context_node; /* Right-clicked node body or header. */
    u32 region_toggle; /* Region title expand/collapse requested. */
  } LDKUIGraphResult;

  /** Draw existing explicit-rectangle UI widgets inside the node body.
   * Use widget_id as a stable seed for the IDs of those widgets. The callback
   * must not change the graph arrays or layout stack while drawing.
   */
  typedef void (*LDKUIGraphBodyFn)(LDKUIContext *ctx, LDKUIId widget_id,
      u32 node_id, LDKUIRect rect, void *user);

  /** Draw an inline input widget within a pin row. The caller owns its value. */
  typedef void (*LDKUIGraphPinWidgetFn)(LDKUIContext *ctx, LDKUIId widget_id,
      LDKUIGraphPinRef pin, LDKUIRect rect, void *user);

  /** Optional semantic validation; endpoints are normalized output -> input. */
  typedef bool (*LDKUIGraphConnectFn)(
      LDKUIGraphPinRef from, LDKUIGraphPinRef to, void *user);

  /** @group ldk.module.ui
   * Draw a graph within the current layout. Node positions are updated in place.
   * The caller adds requested links and removes selected nodes/links itself.
   * Occupied execution outputs report execution_conflict instead of link_requested;
   * the caller may explicitly replace the existing connection.
   * Arrays must stay valid for the duration of this call. IDs must be unique
   * within each node/link array and within each node's pins.
   */
  LDK_API LDKUIGraphResult ldk_ui_graph(LDKUIContext *ctx,
      LDKUIGraphState *state, LDKUIGraphNode *nodes, u32 node_count,
      const LDKUIGraphLink *links, u32 link_count,
      LDKUIGraphBodyFn body, LDKUIGraphConnectFn can_connect, void *user);

  /** Dimensions in graph coordinates, matching the canvas node rectangle. */
  LDK_API LDKUISize ldk_ui_graph_node_size(const LDKUIGraphNode *node);

  /** Extended graph rendering with optional widgets on input pins. */
  LDK_API LDKUIGraphResult ldk_ui_graph_ex(LDKUIContext *ctx,
      LDKUIGraphState *state, LDKUIGraphNode *nodes, u32 node_count,
      const LDKUIGraphLink *links, u32 link_count, LDKUIGraphBodyFn body,
      LDKUIGraphPinWidgetFn pin_widget, LDKUIGraphConnectFn can_connect, void *user);

#ifdef __cplusplus
}
#endif
#endif // LDK_UI_GRAPH_H
