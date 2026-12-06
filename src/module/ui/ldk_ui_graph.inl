// Graph canvas. Uses the same draw buffers, clipping and hit testing as widgets.
#define S_GRAPH_HEADER 30.0f
#define S_GRAPH_ROW 25.0f
#define S_GRAPH_PAD 8.0f
#define S_GRAPH_SEGMENTS 24u

static LDKUIGraphNode *s_ui_graph_node_find(
    LDKUIGraphNode *nodes, u32 count, u32 id)
{
  for (u32 i = 0; id && i < count; ++i)
  {
    if (nodes[i].id == id)
      return &nodes[i];
  }
  return NULL;
}

static u32 s_ui_graph_rows(const LDKUIGraphNode *node)
{
  u32 in = 0, out = 0;
  for (u32 i = 0; i < node->pin_count; ++i)
  {
    if (node->pins[i].output)
      ++out;
    else
      ++in;
  }
  return in > out ? in : out;
}

LDKUISize ldk_ui_graph_node_size(const LDKUIGraphNode *node)
{
  if (!node) return (LDKUISize){0};
  return (LDKUISize){node->width, S_GRAPH_HEADER + S_GRAPH_PAD * 2.0f +
      S_GRAPH_ROW * (float)s_ui_graph_rows(node) + node->body_height};
}

static LDKUIRect s_ui_graph_node_rect(const LDKUIGraphNode *node,
    const LDKUIGraphState *state, LDKUIRect canvas)
{
  float z = state->zoom;
  LDKUISize size = ldk_ui_graph_node_size(node);
  return (LDKUIRect){canvas.x + state->pan.x + node->position.x * z,
      canvas.y + state->pan.y + node->position.y * z, size.w * z, size.h * z};
}

static bool s_ui_graph_selected(const LDKUIGraphState *state,
    const LDKUIGraphNode *node)
{
  return state->box_selection ? node->selected : state->selected_node == node->id;
}

static void s_ui_graph_select_one(LDKUIGraphState *state, LDKUIGraphNode *nodes,
    u32 count, u32 id)
{
  for (u32 i = 0; i < count; ++i) nodes[i].selected = false;
  state->box_selection = false;
  state->selected_node = id;
  state->selected_link = 0;
}

static LDKUIRect s_ui_graph_box_rect(LDKUIPoint a, LDKUIPoint b)
{
  return (LDKUIRect){fminf(a.x, b.x), fminf(a.y, b.y),
      fabsf(a.x - b.x), fabsf(a.y - b.y)};
}

static bool s_ui_graph_box_hit(const LDKUIGraphNode *node,
    const LDKUIGraphState *state, LDKUIRect canvas, LDKUIRect box)
{
  LDKUIRect rect = s_ui_graph_node_rect(node, state, canvas);
  LDKUIRect overlap = s_ui_rect_intersect(&rect, &box);
  return overlap.w > 0.0f && overlap.h > 0.0f;
}

static void s_ui_graph_box_commit(LDKUIGraphState *state, LDKUIGraphNode *nodes,
    u32 count, LDKUIRect canvas, LDKUIRect box)
{
  s_ui_graph_select_one(state, nodes, count, 0);
  for (u32 i = 0; i < count; ++i)
  {
    nodes[i].selected = s_ui_graph_box_hit(&nodes[i], state, canvas, box);
    if (nodes[i].selected) state->selected_node = nodes[i].id;
  }
  state->box_selection = state->selected_node != 0;
}

static bool s_ui_graph_move_selected(LDKUIGraphState *state,
    LDKUIGraphNode *nodes, u32 count, float dx, float dy)
{
  if (dx == 0.0f && dy == 0.0f) return false;
  bool moved = false;
  for (u32 i = 0; i < count; ++i)
  {
    if (!s_ui_graph_selected(state, &nodes[i])) continue;
    nodes[i].position.x += dx / state->zoom;
    nodes[i].position.y += dy / state->zoom;
    moved = true;
  }
  return moved;
}

static LDKUIPoint s_ui_graph_pin_position(const LDKUIGraphNode *node,
    u32 index, const LDKUIGraphState *state, LDKUIRect canvas)
{
  LDKUIRect rect = s_ui_graph_node_rect(node, state, canvas);
  bool output = node->pins[index].output;
  u32 row = 0;
  for (u32 i = 0; i < index; ++i)
  {
    if (node->pins[i].output == output)
      ++row;
  }
  return (LDKUIPoint){rect.x + (output ? rect.w : 0.0f),
      rect.y + (S_GRAPH_HEADER + S_GRAPH_PAD +
                   (node->body_before_pins ? node->body_height : 0.0f) +
                   ((float)row + 0.5f) * S_GRAPH_ROW) * state->zoom};
}

static const LDKUIGraphPin *s_ui_graph_pin_find(LDKUIGraphNode *nodes,
    u32 count, LDKUIGraphPinRef ref, const LDKUIGraphState *state,
    LDKUIRect canvas, LDKUIPoint *position)
{
  LDKUIGraphNode *node = s_ui_graph_node_find(nodes, count, ref.node);
  if (node == NULL || ref.pin == 0)
    return NULL;
  for (u32 i = 0; i < node->pin_count; ++i)
  {
    if (node->pins[i].id == ref.pin)
    {
      if (position)
        *position = s_ui_graph_pin_position(node, i, state, canvas);
      return &node->pins[i];
    }
  }
  return NULL;
}

static bool s_ui_graph_ref_equal(LDKUIGraphPinRef a, LDKUIGraphPinRef b)
{
  return a.node == b.node && a.pin == b.pin;
}

static float s_ui_graph_distance_squared(LDKUIPoint a, LDKUIPoint b)
{
  float x = a.x - b.x, y = a.y - b.y;
  return x * x + y * y;
}

// Nodes later in the array are visually above earlier ones.
static LDKUIGraphPinRef s_ui_graph_pin_at(LDKUIGraphNode *nodes, u32 count,
    const LDKUIGraphState *state, LDKUIRect canvas, LDKUIPoint cursor)
{
  float radius = s_ui_maxf(8.0f, 9.0f * state->zoom);
  for (u32 i = count; i > 0; --i)
  {
    LDKUIGraphNode *node = &nodes[i - 1];
    for (u32 p = 0; p < node->pin_count; ++p)
    {
      LDKUIPoint pos = s_ui_graph_pin_position(node, p, state, canvas);
      if (s_ui_graph_distance_squared(pos, cursor) <= radius * radius)
        return (LDKUIGraphPinRef){node->id, node->pins[p].id};
    }
    LDKUIRect rect = s_ui_graph_node_rect(node, state, canvas);
    if (s_ui_rect_contains(&rect, cursor.x, cursor.y))
      break;
  }
  return (LDKUIGraphPinRef){0};
}

static LDKUIPoint s_ui_graph_curve(LDKUIPoint a, LDKUIPoint b, float t,
    float zoom)
{
  float d = s_ui_maxf(40.0f * zoom, fabsf(b.x - a.x) * 0.5f);
  float u = 1.0f - t;
  float aa = u * u * u, ab = 3.0f * u * u * t;
  float ba = 3.0f * u * t * t, bb = t * t * t;
  return (LDKUIPoint){aa * a.x + ab * (a.x + d) + ba * (b.x - d) + bb * b.x,
      (aa + ab) * a.y + (ba + bb) * b.y};
}

static float s_ui_graph_segment_distance_squared(
    LDKUIPoint a, LDKUIPoint b, LDKUIPoint p)
{
  float x = b.x - a.x, y = b.y - a.y;
  float length = x * x + y * y;
  float t = length > 0.0f ?
      s_ui_clampf(((p.x - a.x) * x + (p.y - a.y) * y) / length, 0.0f, 1.0f) :
      0.0f;
  return s_ui_graph_distance_squared(
      (LDKUIPoint){a.x + t * x, a.y + t * y}, p);
}

static void s_ui_graph_line(LDKUIContext *ctx, LDKUIPoint a, LDKUIPoint b,
    float width, rgba32 color, LDKUIRect clip)
{
  float x = b.x - a.x, y = b.y - a.y;
  float length = sqrtf(x * x + y * y);
  if (length <= 0.001f || clip.w <= 0.0f || clip.h <= 0.0f)
    return;
  float nx = -y * width * 0.5f / length;
  float ny = x * width * 0.5f / length;
  XArray_ldk_ui_vertex *vertices = s_ui_target_vertices(ctx);
  XArray_ldk_ui_u32 *indices = s_ui_target_indices(ctx);
  u32 base = x_array_ldk_ui_vertex_count(vertices);
  u32 offset = x_array_ldk_ui_u32_count(indices);
  color = LDK_RGBA32(color);
  x_array_ldk_ui_vertex_push(vertices, (LDKUIVertex){a.x + nx, a.y + ny, 0, 0, color});
  x_array_ldk_ui_vertex_push(vertices, (LDKUIVertex){a.x - nx, a.y - ny, 0, 0, color});
  x_array_ldk_ui_vertex_push(vertices, (LDKUIVertex){b.x - nx, b.y - ny, 0, 0, color});
  x_array_ldk_ui_vertex_push(vertices, (LDKUIVertex){b.x + nx, b.y + ny, 0, 0, color});
  const u32 order[] = {0, 1, 2, 2, 3, 0};
  for (u32 i = 0; i < 6; ++i)
    x_array_ldk_ui_u32_push(indices, base + order[i]);
  s_ui_render_add_draw_cmd(ctx, 0, clip, offset, 6);
}

static void s_ui_graph_wire(LDKUIContext *ctx, LDKUIPoint a, LDKUIPoint b,
    float zoom, float width, rgba32 color, LDKUIRect clip)
{
  LDKUIPoint previous = a;
  for (u32 i = 1; i <= S_GRAPH_SEGMENTS; ++i)
  {
    LDKUIPoint next = s_ui_graph_curve(a, b, (float)i / S_GRAPH_SEGMENTS, zoom);
    s_ui_graph_line(ctx, previous, next, width, color, clip);
    previous = next;
  }
}

static u32 s_ui_graph_link_at(LDKUIGraphNode *nodes, u32 node_count,
    const LDKUIGraphLink *links, u32 link_count,
    const LDKUIGraphState *state, LDKUIRect canvas, LDKUIPoint cursor)
{
  float best = 36.0f;
  u32 selected = 0;
  for (u32 i = 0; i < link_count; ++i)
  {
    LDKUIPoint a, b;
    if (!s_ui_graph_pin_find(nodes, node_count, links[i].from, state, canvas, &a) ||
        !s_ui_graph_pin_find(nodes, node_count, links[i].to, state, canvas, &b))
      continue;
    LDKUIPoint previous = a;
    for (u32 j = 1; j <= S_GRAPH_SEGMENTS; ++j)
    {
      LDKUIPoint next = s_ui_graph_curve(a, b, (float)j / S_GRAPH_SEGMENTS, state->zoom);
      float distance = s_ui_graph_segment_distance_squared(previous, next, cursor);
      if (distance <= best)
      {
        best = distance;
        selected = links[i].id;
      }
      previous = next;
    }
  }
  return selected;
}

static bool s_ui_graph_connection(LDKUIGraphNode *nodes, u32 count,
    const LDKUIGraphState *state, LDKUIRect canvas, LDKUIGraphPinRef a,
    LDKUIGraphPinRef b, LDKUIGraphConnectFn validate, void *user,
    LDKUIGraphResult *result)
{
  const LDKUIGraphPin *pa = s_ui_graph_pin_find(nodes, count, a, state, canvas, NULL);
  const LDKUIGraphPin *pb = s_ui_graph_pin_find(nodes, count, b, state, canvas, NULL);
  if (!pa || !pb || pa->output == pb->output)
    return false;
  LDKUIGraphPinRef from = pa->output ? a : b;
  LDKUIGraphPinRef to = pa->output ? b : a;
  if (validate && !validate(from, to, user))
    return false;
  if (result)
  {
    result->link_requested = true;
    result->from = from;
    result->to = to;
  }
  return true;
}

static void s_ui_graph_cancel(LDKUIContext *ctx, LDKUIGraphState *state)
{
  if (state->capture_id && ctx->active_id == state->capture_id)
    ctx->active_id = 0;
  state->capture_id = 0;
  state->interaction = LDK_UI_GRAPH_IDLE;
  state->drag_pin = (LDKUIGraphPinRef){0};
}

static void s_ui_graph_text(LDKUIContext *ctx, const char *text, LDKUIRect rect,
    float zoom, bool right, LDKUIRect clip)
{
  if (!text || !ctx->font)
    return;
  LDKUISize size = s_ui_widget_text_size(ctx, text);
  float x = right ? rect.x + rect.w - size.w * zoom : rect.x;
  float y = rect.y + (rect.h - size.h * zoom) * 0.5f;
  clip = s_ui_rect_intersect(&clip, &rect);
  if (clip.w <= 0.0f || clip.h <= 0.0f)
    return;
  // Reuse normal text rendering and scale only the emitted glyph geometry.
  XArray_ldk_ui_vertex *vertices = s_ui_target_vertices(ctx);
  u32 first = x_array_ldk_ui_vertex_count(vertices);
  s_ui_render_text(ctx, text, x, y, ctx->theme.colors[LDK_UI_COLOR_TEXT], clip);
  for (u32 i = first; i < x_array_ldk_ui_vertex_count(vertices); ++i)
  {
    LDKUIVertex *v = x_array_ldk_ui_vertex_get(vertices, i);
    v->x = x + (v->x - x) * zoom;
    v->y = y + (v->y - y) * zoom;
  }
}

static void s_ui_graph_draw_node(LDKUIContext *ctx, LDKUIId id,
    LDKUIGraphNode *node, const LDKUIGraphState *state, LDKUIRect canvas,
    LDKUIRect clip, LDKUIGraphPinRef hover, bool compatible,
    LDKUIGraphBodyFn body, LDKUIGraphPinWidgetFn pin_widget, void *user, bool disabled)
{
  float z = state->zoom;
  LDKUIRect rect = s_ui_graph_node_rect(node, state, canvas);
  LDKUIRect header = {rect.x, rect.y, rect.w, S_GRAPH_HEADER * z};
  float radius = s_ui_maxf(4.0f, 5.0f * z);
  LDKUIRect bounds = {rect.x - radius, rect.y, rect.w + 2.0f * radius, rect.h};
  LDKUIRect visible = s_ui_rect_intersect(&bounds, &clip);
  if (visible.w <= 0 || visible.h <= 0)
    return;
  if (!disabled)
    s_ui_add_hit_candidate(ctx, id, bounds, visible);
  s_ui_render_quad(ctx, rect, ctx->theme.colors[LDK_UI_COLOR_PANEL_BG], clip, 0);
  s_ui_render_quad(ctx, header, ctx->theme.colors[LDK_UI_COLOR_TITLE_BAR], clip, 0);
  bool selected = s_ui_graph_selected(state, node);
  s_ui_render_border(ctx, rect, selected ? 2.0f : 1.0f,
      ctx->theme.colors[selected ? LDK_UI_COLOR_FOCUS : LDK_UI_COLOR_BORDER], clip);
  if (node->highlight)
    s_ui_render_quad(ctx, (LDKUIRect){header.x, header.y, header.w, s_ui_maxf(2.0f, 3.0f * z)},
        node->highlight, clip, 0);
  s_ui_graph_text(ctx, node->title, (LDKUIRect){header.x + S_GRAPH_PAD * z,
      header.y, header.w - S_GRAPH_PAD * 2.0f * z, header.h}, z, false, clip);
  for (u32 p = 0; p < node->pin_count; ++p)
  {
    const LDKUIGraphPin *pin = &node->pins[p];
    LDKUIPoint pos = s_ui_graph_pin_position(node, p, state, canvas);
    LDKUIGraphPinRef ref = {node->id, pin->id};
    bool hot = s_ui_graph_ref_equal(ref, hover);
    bool dragging = s_ui_graph_ref_equal(ref, state->drag_pin);
    float r = radius + (hot || dragging ? 2.0f : 0.0f);
    rgba32 color = pin->color;
    if (hot && state->interaction == LDK_UI_GRAPH_CONNECT && !compatible && !dragging)
      color = ctx->theme.colors[LDK_UI_COLOR_ICON_ERROR];
    s_ui_render_quad(ctx, (LDKUIRect){pos.x-r-1, pos.y-r-1, 2*r+2, 2*r+2},
        ctx->theme.colors[LDK_UI_COLOR_BORDER], clip, 0);
    s_ui_render_quad(ctx, (LDKUIRect){pos.x-r, pos.y-r, 2*r, 2*r}, color, clip, 0);
    float pad = (S_GRAPH_PAD + 4.0f) * z;
    float split = rect.w * 0.5f;
    for (u32 j = 0; j < node->pin_count; ++j)
      if (!node->pins[j].output && node->pins[j].widget_width > 0.0f)
        split = rect.w * 0.70f;
    LDKUIRect label = {pin->output ? rect.x + split : rect.x + pad,
        pos.y - S_GRAPH_ROW * z * 0.5f,
        (pin->output ? rect.w - split : split) - pad, S_GRAPH_ROW * z};
    if (!pin->output && pin_widget && pin->widget_width > 0.0f && z >= 0.75f)
    {
      float width = s_ui_minf(pin->widget_width * z, label.w * 0.65f);
      label.w -= width + 4.0f*z;
      LDKUIRect widget = {label.x + label.w + 2.0f*z, label.y + 2.0f*z,
          width, label.h - 4.0f*z};
      LDKUIRect previous_clip = ctx->clip_rect;
      ctx->clip_rect = s_ui_rect_intersect(&clip, &widget);
      if (ctx->clip_rect.w > 0 && ctx->clip_rect.h > 0)
      {
        LDKUIId widget_id = s_ui_id_hash_u32(s_ui_id_hash_u32(id, node->id), pin->id);
        ldk_ui_begin_disabled(ctx, disabled || state->interaction != LDK_UI_GRAPH_IDLE);
        pin_widget(ctx, widget_id ? widget_id : 1, ref, widget, user);
        ldk_ui_end_disabled(ctx);
      }
      ctx->clip_rect = previous_clip;
    }
    s_ui_graph_text(ctx, pin->label, label, z, pin->output, clip);
  }
  if (body && node->body_height > 0.0f && z >= 0.75f)
  {
    LDKUIRect body_rect = {rect.x + S_GRAPH_PAD*z,
        rect.y + (S_GRAPH_HEADER + S_GRAPH_PAD +
            (node->body_before_pins ? 0.0f : S_GRAPH_ROW * s_ui_graph_rows(node)))*z,
        rect.w - 2.0f*S_GRAPH_PAD*z, node->body_height*z};
    LDKUIRect previous_clip = ctx->clip_rect;
    ctx->clip_rect = s_ui_rect_intersect(&clip, &body_rect);
    if (ctx->clip_rect.w > 0 && ctx->clip_rect.h > 0)
    {
      LDKUIId widget_id = s_ui_id_hash_u32(id, node->id);
      ldk_ui_begin_disabled(ctx, disabled || state->interaction != LDK_UI_GRAPH_IDLE);
      body(ctx, widget_id ? widget_id : 1, node->id, body_rect, user);
      ldk_ui_end_disabled(ctx);
    }
    ctx->clip_rect = previous_clip;
  }
}

LDKUIGraphResult ldk_ui_graph_ex(LDKUIContext *ctx, LDKUIGraphState *state,
    LDKUIGraphNode *nodes, u32 node_count, const LDKUIGraphLink *links,
    u32 link_count, LDKUIGraphBodyFn body, LDKUIGraphPinWidgetFn pin_widget,
    LDKUIGraphConnectFn can_connect, void *user)
{
  LDKUIGraphResult result = {0};
  if (!ctx || !state || (!nodes && node_count) || (!links && link_count))
    return result;
  LDKUIRect canvas;
  LDKUIId id;
  LDKUILayoutRequest request = s_ui_layout_request_make(
      LDK_UI_ITEM_GRAPH, (LDKUISize){0, 0}, 1.0f, false);
  if (!s_ui_layout_rect_from_request(ctx, request, &canvas, &id))
    return result;
  if (!isfinite(state->zoom) || state->zoom <= 0.0f)
    state->zoom = 1.0f;
  state->zoom = s_ui_clampf(state->zoom, 0.5f, 2.0f);
  if (state->last_frame + 1u != ctx->frame_index ||
      (state->capture_id && (state->capture_id != id || ctx->active_id != id)))
    s_ui_graph_cancel(ctx, state);
  state->last_frame = ctx->frame_index;
  bool disabled = s_ui_take_next_disabled(ctx);
  LDKUIRect clip = s_ui_rect_intersect(&ctx->clip_rect, &canvas);
  if (clip.w <= 0 || clip.h <= 0 || disabled)
    s_ui_graph_cancel(ctx, state);
  if (clip.w <= 0 || clip.h <= 0)
    return result;
  if (!disabled)
    s_ui_add_hit_candidate(ctx, id, canvas, clip);
  LDKMouseState *mouse = (LDKMouseState *)ctx->mouse;
  LDKUIPoint cursor = {0};
  bool over = false;
  bool hot = false;
  bool popup = ctx->open_popups && !x_array_ldk_ui_id_is_empty(ctx->open_popups);
  if (mouse && !disabled && !popup)
  {
    LDKPoint point = ldk_os_mouse_cursor(mouse);
    cursor = (LDKUIPoint){(float)point.x, (float)point.y};
    over = s_ui_rect_contains(&clip, cursor.x, cursor.y) &&
        (!ctx->current_window || ctx->hovered_window_id == ctx->current_window->id);
    hot = over && ctx->hot_id == id;
    if (over && state->interaction == LDK_UI_GRAPH_IDLE)
    {
      i32 wheel = ldk_os_mouse_wheel_delta(mouse);
      if (wheel)
      {
        float old = state->zoom;
        state->zoom = s_ui_clampf(old * powf(1.15f, (float)wheel / 120.0f), 0.5f, 2.0f);
        float factor = state->zoom / old;
        float x = cursor.x - canvas.x, y = cursor.y - canvas.y;
        state->pan.x = x - (x - state->pan.x) * factor;
        state->pan.y = y - (y - state->pan.y) * factor;
      }
    }
    if (state->interaction == LDK_UI_GRAPH_IDLE && hot && ctx->active_id == 0 &&
        ldk_os_mouse_button_down(mouse, LDK_MOUSE_BUTTON_LEFT))
    {
      bool shift = ctx->keyboard && ldk_os_keyboard_key_is_pressed(
          (LDKKeyboardState *)ctx->keyboard, LDK_KEYCODE_SHIFT);
      if (shift)
      {
        state->interaction = LDK_UI_GRAPH_BOX_SELECT;
        state->box_origin = cursor;
      }
      else
      {
        bool content = false;
        state->drag_pin = s_ui_graph_pin_at(nodes, node_count, state, canvas, cursor);
        if (state->drag_pin.node)
        {
          content = true;
          state->interaction = LDK_UI_GRAPH_CONNECT;
          s_ui_graph_select_one(state, nodes, node_count, state->drag_pin.node);
        }
        else
        {
          for (u32 i = node_count; i > 0; --i)
          {
            LDKUIGraphNode *node = &nodes[i - 1u];
            LDKUIRect rect = s_ui_graph_node_rect(node, state, canvas);
            if (!s_ui_rect_contains(&rect, cursor.x, cursor.y)) continue;
            content = true;
            if (!s_ui_graph_selected(state, node))
              s_ui_graph_select_one(state, nodes, node_count, node->id);
            else
            {
              state->selected_node = node->id;
              state->selected_link = 0;
            }
            if (cursor.y <= rect.y + S_GRAPH_HEADER * state->zoom)
              state->interaction = LDK_UI_GRAPH_MOVE;
            break;
          }
          if (!content)
          {
            s_ui_graph_select_one(state, nodes, node_count, 0);
            state->selected_link = s_ui_graph_link_at(nodes, node_count, links,
                link_count, state, canvas, cursor);
            content = state->selected_link != 0;
          }
        }
        if (!content) state->interaction = LDK_UI_GRAPH_PAN;
      }
      ctx->focused_id = id;
      if (ctx->current_window)
        ctx->current_window->focused_id = id;
      ctx->input_box_id = 0;
      if (state->interaction != LDK_UI_GRAPH_IDLE)
      {
        state->capture_id = id;
        ctx->active_id = id;
        state->previous_cursor = cursor;
      }
    }
    if (state->interaction != LDK_UI_GRAPH_IDLE)
    {
      bool pan = state->interaction == LDK_UI_GRAPH_PAN;
      LDKMouseButton button = LDK_MOUSE_BUTTON_LEFT;
      bool released = ldk_os_mouse_button_up(mouse, button);
      bool pressed = ldk_os_mouse_button_is_pressed(mouse, button);
      bool escape = ctx->keyboard && ldk_os_keyboard_key_down(
          (LDKKeyboardState *)ctx->keyboard, LDK_KEYCODE_ESCAPE);
      if (!escape && (pressed || released))
      {
        float dx = cursor.x - state->previous_cursor.x;
        float dy = cursor.y - state->previous_cursor.y;
        if (pan)
        {
          state->pan.x += dx;
          state->pan.y += dy;
        }
        else if (state->interaction == LDK_UI_GRAPH_MOVE)
        {
          result.node_moved = s_ui_graph_move_selected(state, nodes,
              node_count, dx, dy);
        }
      }
      if (released && !escape && state->interaction == LDK_UI_GRAPH_BOX_SELECT)
      {
        LDKUIRect box = s_ui_graph_box_rect(state->box_origin, cursor);
        box = s_ui_rect_intersect(&box, &clip);
        s_ui_graph_box_commit(state, nodes, node_count, canvas, box);
      }
      if (released && !escape && over && state->interaction == LDK_UI_GRAPH_CONNECT)
      {
        LDKUIGraphPinRef target = s_ui_graph_pin_at(nodes, node_count, state, canvas, cursor);
        s_ui_graph_connection(nodes, node_count, state, canvas, state->drag_pin,
            target, can_connect, user, &result);
      }
      state->previous_cursor = cursor;
      if (released || !pressed || escape)
        s_ui_graph_cancel(ctx, state);
    }
  }
  else
    s_ui_graph_cancel(ctx, state);

  s_ui_render_quad(ctx, canvas, ctx->theme.colors[LDK_UI_COLOR_WINDOW_BG], clip, 0);
  float grid = 32.0f * state->zoom;
  float gx = canvas.x + fmodf(state->pan.x, grid);
  float gy = canvas.y + fmodf(state->pan.y, grid);
  gx += ceilf((clip.x - gx) / grid) * grid;
  gy += ceilf((clip.y - gy) / grid) * grid;
  rgba32 grid_color = ctx->theme.colors[LDK_UI_COLOR_SEPARATOR];
  for (float x = gx; x < clip.x + clip.w; x += grid)
    s_ui_render_quad(ctx, (LDKUIRect){x, clip.y, 1, clip.h}, grid_color, clip, 0);
  for (float y = gy; y < clip.y + clip.h; y += grid)
    s_ui_render_quad(ctx, (LDKUIRect){clip.x, y, clip.w, 1}, grid_color, clip, 0);
  for (u32 i = 0; i < link_count; ++i)
  {
    LDKUIPoint a, b;
    if (s_ui_graph_pin_find(nodes, node_count, links[i].from, state, canvas, &a) &&
        s_ui_graph_pin_find(nodes, node_count, links[i].to, state, canvas, &b))
      s_ui_graph_wire(ctx, a, b, state->zoom, state->selected_link == links[i].id ? 4.0f : 2.0f,
          links[i].color, clip);
  }
  LDKUIGraphPinRef hover = over ? s_ui_graph_pin_at(nodes, node_count, state, canvas, cursor) : (LDKUIGraphPinRef){0};
  bool compatible = state->interaction == LDK_UI_GRAPH_CONNECT &&
      s_ui_graph_connection(nodes, node_count, state, canvas, state->drag_pin,
          hover, can_connect, user, NULL);
  if (state->interaction == LDK_UI_GRAPH_CONNECT)
  {
    LDKUIPoint a, b = cursor;
    const LDKUIGraphPin *pin = s_ui_graph_pin_find(nodes, node_count, state->drag_pin, state, canvas, &a);
    if (pin)
    {
      if (compatible)
        s_ui_graph_pin_find(nodes, node_count, hover, state, canvas, &b);
      s_ui_graph_wire(ctx, pin->output ? a : b, pin->output ? b : a, state->zoom, 2.0f, pin->color, clip);
    }
  }
  for (u32 i = 0; i < node_count; ++i)
    s_ui_graph_draw_node(ctx, id, &nodes[i], state, canvas, clip, hover,
        compatible, body, pin_widget, user, disabled);
  if (state->interaction == LDK_UI_GRAPH_BOX_SELECT)
  {
    LDKUIRect box = s_ui_graph_box_rect(state->box_origin, cursor);
    box = s_ui_rect_intersect(&box, &clip);
    rgba32 color = ctx->theme.colors[LDK_UI_COLOR_FOCUS];
    s_ui_render_quad(ctx, box, (color & 0xFFFFFF00u) | 0x30u, clip, 0);
    s_ui_render_border(ctx, box, 1.0f, color, clip);
  }
  ctx->last_rect = canvas;
  ctx->last_bounding_rect = canvas;
  ctx->last_id = id;
  return result;
}

LDKUIGraphResult ldk_ui_graph(LDKUIContext *ctx, LDKUIGraphState *state,
    LDKUIGraphNode *nodes, u32 node_count, const LDKUIGraphLink *links,
    u32 link_count, LDKUIGraphBodyFn body, LDKUIGraphConnectFn can_connect, void *user)
{
  return ldk_ui_graph_ex(ctx, state, nodes, node_count, links, link_count,
      body, NULL, can_connect, user);
}

#undef S_GRAPH_HEADER
#undef S_GRAPH_ROW
#undef S_GRAPH_PAD
#undef S_GRAPH_SEGMENTS
