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
    rgba32 highlight; /* Optional header accent. Zero means no highlight. */
    bool selected; /* Transient membership in the box selection. */
  } LDKUIGraphNode;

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
  } LDKUIGraphState;

  typedef struct LDKUIGraphResult
  {
    bool node_moved;
    bool link_requested;
    LDKUIGraphPinRef from;
    LDKUIGraphPinRef to;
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
