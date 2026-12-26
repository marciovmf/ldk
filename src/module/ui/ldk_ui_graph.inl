// Graph canvas. Uses the same draw buffers, clipping and hit testing as widgets.
#define S_GRAPH_HEADER 30.0f
#define S_GRAPH_ROW 25.0f
#define S_GRAPH_PAD 8.0f
#define S_GRAPH_SEGMENTS 24u
#define S_GRAPH_EXEC_LANE 40.0f
#define S_GRAPH_EXEC_FOOTER 25.0f
#define S_GRAPH_MIN_ZOOM 0.000001f
#define S_GRAPH_DETAIL_ZOOM 0.35f

static float s_ui_graph_color_brightness(rgba32 color)
{
  return 0.2126f * (float)((color >> 24) & 0xFFu) +
      0.7152f * (float)((color >> 16) & 0xFFu) +
      0.0722f * (float)((color >> 8) & 0xFFu);
}

static rgba32 s_ui_graph_canvas_color(const LDKUIContext *ctx)
{
  rgba32 color = ctx->theme.colors[LDK_UI_COLOR_WINDOW_BG];
  float brightness = s_ui_graph_color_brightness(color);
  float target = 0.45f * s_ui_graph_color_brightness(ctx->theme.colors[LDK_UI_COLOR_CONTROL_BG]);
  float scale = brightness > target ? target / brightness : 1.0f;
  u32 r = (u32)((float)((color >> 24) & 0xFFu) * scale);
  u32 g = (u32)((float)((color >> 16) & 0xFFu) * scale);
  u32 b = (u32)((float)((color >> 8) & 0xFFu) * scale);
  return (r << 24) | (g << 16) | (b << 8) | 0xFFu;
}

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

static bool s_ui_graph_vertical_pin(const LDKUIGraphNode *node,
    const LDKUIGraphPin *pin)
{
  return node->vertical_execution && pin->execution;
}

static u32 s_ui_graph_exec_count(const LDKUIGraphNode *node, bool output)
{
  u32 count = 0;
  for (u32 i = 0; i < node->pin_count; ++i)
    if (s_ui_graph_vertical_pin(node, &node->pins[i]) && node->pins[i].output == output)
      ++count;
  return count;
}

/* A single execution input shares the header edge without another row.
 * Multiple inputs get a separate label band, like execution outputs. */
static float s_ui_graph_top_band(const LDKUIGraphNode *node)
{
  return s_ui_graph_exec_count(node, false) > 1u ? S_GRAPH_EXEC_FOOTER : 0.0f;
}

static float s_ui_graph_bottom_band(const LDKUIGraphNode *node)
{
  return s_ui_graph_exec_count(node, true) ? S_GRAPH_EXEC_FOOTER : 0.0f;
}

static u32 s_ui_graph_rows(const LDKUIGraphNode *node)
{
  u32 in = 0, out = 0;
  for (u32 i = 0; i < node->pin_count; ++i)
  {
    if (s_ui_graph_vertical_pin(node, &node->pins[i])) continue;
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
      S_GRAPH_ROW * (float)s_ui_graph_rows(node) + node->body_height +
      s_ui_graph_top_band(node) + s_ui_graph_bottom_band(node)};
}

static LDKUIRect s_ui_graph_anchor_rect(const LDKUIGraphNode *node,
    const LDKUIGraphState *state, LDKUIRect canvas)
{
  float z = state->zoom;
  LDKUISize size = ldk_ui_graph_node_size(node);
  return (LDKUIRect){canvas.x + state->pan.x + node->position.x * z,
      canvas.y + state->pan.y + node->position.y * z, size.w * z, size.h * z};
}

/* Keep the compact parameter block, its pins and the hit targets attached
 * to the visible left edge. The authored node position remains the layout
 * anchor, so leftward expansion does not move its descendants. */
static LDKUIRect s_ui_graph_node_rect(const LDKUIGraphNode *node,
    const LDKUIGraphState *state, LDKUIRect canvas)
{
  LDKUIRect rect = s_ui_graph_anchor_rect(node, state, canvas);
  if (node->region && !node->region_folded)
    rect.x -= fmaxf(0.0f, node->region_left) * state->zoom;
  return rect;
}

static LDKUIRect s_ui_graph_region_rect(const LDKUIGraphNode *node,
    const LDKUIGraphState *state, LDKUIRect canvas)
{
  LDKUIRect rect = s_ui_graph_anchor_rect(node, state, canvas);
  if (node->region && !node->region_folded)
  {
    float left = fmaxf(0.0f, node->region_left) * state->zoom;
    rect.x -= left;
    rect.w = fmaxf(rect.w + left, node->region_width * state->zoom);
    rect.h = fmaxf(rect.h, node->region_height * state->zoom);
  }
  return rect;
}

static LDKUIRect s_ui_graph_header_rect(const LDKUIGraphNode *node,
    const LDKUIGraphState *state, LDKUIRect canvas)
{
  LDKUIRect r = s_ui_graph_region_rect(node,state,canvas);
  return (LDKUIRect){r.x,r.y+s_ui_graph_top_band(node)*state->zoom,r.w,S_GRAPH_HEADER*state->zoom};
}

static LDKUIGraphGroup *s_ui_graph_group_find(const LDKUIGraphState *state, u32 id)
{
  for (u32 i = 0; id && i < state->group_count; ++i)
    if (state->groups[i].id == id) return &state->groups[i];
  return NULL;
}

static bool s_ui_graph_hidden(const LDKUIGraphState *state, const LDKUIGraphNode *node)
{
  const LDKUIGraphGroup *group = s_ui_graph_group_find(state, node->group_id);
  return node->region_hidden || (group && group->folded);
}

static bool s_ui_graph_group_rect(const LDKUIGraphGroup *group, LDKUIGraphNode *nodes,
    u32 count, const LDKUIGraphState *state, LDKUIRect canvas, LDKUIRect *out)
{
  if (!group) return false;
  bool found = false;
  float left = 0, top = 0, right = 0, bottom = 0;
  for (u32 i = 0; i < count; ++i)
  {
    if (nodes[i].group_id != group->id || nodes[i].region_hidden) continue;
    LDKUIRect r = s_ui_graph_region_rect(&nodes[i], state, canvas);
    left = found ? fminf(left, r.x) : r.x;
    top = found ? fminf(top, r.y) : r.y;
    right = found ? fmaxf(right, r.x+r.w) : r.x+r.w;
    bottom = found ? fmaxf(bottom, r.y+r.h) : r.y+r.h;
    found = true;
  }
  if (!found) return false;
  float z = state->zoom;
  *out = (LDKUIRect){left-20*z, top-72*z,
      group->folded ? 240*z : fmaxf(240*z, right-left+40*z),
      group->folded ? 60*z : bottom-top+92*z};
  return true;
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
  state->selected_group = 0;
  state->selected_node = id;
  state->flow_output_prefix = 0;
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
    nodes[i].selected = !s_ui_graph_hidden(state, &nodes[i]) &&
        s_ui_graph_box_hit(&nodes[i], state, canvas, box);
    if (nodes[i].selected) state->selected_node = nodes[i].id;
  }
  for (u32 g = 0; g < state->group_count; ++g)
  {
    LDKUIGraphGroup *group = &state->groups[g];
    LDKUIRect rect;
    if (!group->folded || !s_ui_graph_group_rect(group, nodes, count, state, canvas, &rect)) continue;
    LDKUIRect overlap = s_ui_rect_intersect(&rect, &box);
    if (overlap.w <= 0.0f || overlap.h <= 0.0f) continue;
    for (u32 i = 0; i < count; ++i)
      if (nodes[i].group_id == group->id)
      {
        nodes[i].selected = true;
        state->selected_node = nodes[i].id;
      }
  }
  state->box_selection = state->selected_node != 0;
}

static bool s_ui_graph_region_descendant(LDKUIGraphNode *nodes, u32 count,
    const LDKUIGraphNode *node, u32 ancestor)
{
  for (u32 depth = 0; node && node->region_parent && depth < count; ++depth)
  {
    if (node->region_parent == ancestor) return true;
    node = s_ui_graph_node_find(nodes, count, node->region_parent);
  }
  return false;
}

/* Grow the visible rectangles in the drag frame. The editor recomputes
 * the exact bounds (including shrinking and sibling reflow) on the next frame. */
static void s_ui_graph_grow_region_ancestors(LDKUIGraphNode *nodes, u32 count,
    LDKUIGraphNode *node)
{
  LDKUIGraphState unit = {.zoom = 1.0f};
  for (u32 depth = 0; node && node->region_parent && depth < count; ++depth)
  {
    LDKUIGraphNode *parent = s_ui_graph_node_find(nodes, count, node->region_parent);
    if (!parent || !parent->region || parent->region_folded) break;
    LDKUIRect child = s_ui_graph_region_rect(node, &unit, (LDKUIRect){0});
    LDKUIRect region = s_ui_graph_region_rect(parent, &unit, (LDKUIRect){0});
    float left = fminf(region.x, child.x - 24.0f);
    float right = fmaxf(region.x + region.w, child.x + child.w + 24.0f);
    parent->region_left = parent->position.x - left;
    parent->region_width = right - left;
    parent->region_height = fmaxf(region.h, child.y + child.h + 40.0f - parent->position.y);
    node = parent;
  }
}

static bool s_ui_graph_move_selected(LDKUIGraphState *state,
    LDKUIGraphNode *nodes, u32 count, float dx, float dy)
{
  if (dx == 0.0f && dy == 0.0f) return false;
  bool moved = false;
  for (u32 i = 0; i < count; ++i)
  {
    LDKUIGraphNode *node = &nodes[i];
    if (node->region_hidden || !s_ui_graph_selected(state, node)) continue;
    bool ancestor_selected = false;
    LDKUIGraphNode *parent = s_ui_graph_node_find(nodes, count, node->region_parent);
    LDKUIGraphNode *p = parent;
    for (u32 depth = 0; p && depth < count; ++depth)
    {
      if (s_ui_graph_selected(state, p)) { ancestor_selected = true; break; }
      p = s_ui_graph_node_find(nodes, count, p->region_parent);
    }
    if (ancestor_selected) continue;
    float x = dx / state->zoom, y = dy / state->zoom;
    if (parent)
    {
      /* Horizontal movement is unrestricted; the left/right bounds follow
       * the child. Keep only the upper limit to protect the scope header. */
      LDKUISize ps = ldk_ui_graph_node_size(parent);
      y = fmaxf(y, fminf(0.0f, parent->position.y + ps.h + 24.0f - node->position.y));
    }
    node->position.x += x;
    node->position.y += y;
    if (node->region)
      for (u32 j = 0; j < count; ++j)
        if (j != i && s_ui_graph_region_descendant(nodes, count, &nodes[j], node->id))
        {
          nodes[j].position.x += x;
          nodes[j].position.y += y;
        }
    if (x != 0 || y != 0)
    {
      s_ui_graph_grow_region_ancestors(nodes, count, node);
      moved = true;
    }
  }
  return moved;
}

static LDKUIPoint s_ui_graph_pin_position(const LDKUIGraphNode *node,
    u32 index, const LDKUIGraphState *state, LDKUIRect canvas)
{
  LDKUIRect rect = s_ui_graph_node_rect(node, state, canvas);
  const LDKUIGraphPin *pin = &node->pins[index];
  bool output = pin->output;
  bool vertical = s_ui_graph_vertical_pin(node, pin);
  u32 row = 0;
  for (u32 i = 0; i < index; ++i)
  {
    if (node->pins[i].output == output &&
        s_ui_graph_vertical_pin(node, &node->pins[i]) == vertical)
      ++row;
  }
  if (vertical)
  {
    u32 count = s_ui_graph_exec_count(node, output);
    /* A fixed lane measured from the left edge gives aligned execution
     * columns straight connections even when node widths differ. */
    float lane = s_ui_minf((node->region ? 24.0f : S_GRAPH_EXEC_LANE) * state->zoom, rect.w / (float)(count + 1u));
    float x = lane;
    if (count > 1u)
      x += (rect.w - 2.0f * lane) * (float)row / (float)(count - 1u);
    float y = output ? rect.h : 0.0f;
    if (node->region && !node->region_folded && output && pin->id == node->region_completed_pin)
    {
      x = lane;
      y = node->region_height * state->zoom;
    }
    else if (node->region && !node->region_folded && node->region_completed_pin && output)
      x = lane;
    return (LDKUIPoint){rect.x + x, rect.y + y};
  }
  return (LDKUIPoint){rect.x + (output ? rect.w : 0.0f),
      rect.y + (s_ui_graph_top_band(node) + S_GRAPH_HEADER + S_GRAPH_PAD +
                   (node->body_before_pins ? node->body_height : 0.0f) +
                   ((float)row + 0.5f) * S_GRAPH_ROW) * state->zoom};
}

static const LDKUIGraphPin *s_ui_graph_pin_find(LDKUIGraphNode *nodes,
    u32 count, LDKUIGraphPinRef ref, const LDKUIGraphState *state,
    LDKUIRect canvas, LDKUIPoint *position, bool *vertical)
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
      if (vertical)
        *vertical = s_ui_graph_vertical_pin(node, &node->pins[i]);
      return &node->pins[i];
    }
  }
  return NULL;
}

/* First follow execution outputs, then collect upstream data dependencies.
 * Keep the two passes separate so a data provider cannot expand execution. */
static void s_ui_graph_select_branch(LDKUIGraphState *state,
    LDKUIGraphNode *nodes, u32 count, const LDKUIGraphLink *links,
    u32 link_count, u32 id, LDKUIRect canvas)
{
  LDKUIGraphNode *root = s_ui_graph_node_find(nodes, count, id);
  if (!root) return;
  bool *visited = calloc(count, sizeof(*visited));
  if (!visited) return;
  visited[root - nodes] = true;
  for (u32 pass = 0; pass < 2; ++pass)
  {
    bool execution = pass == 0;
    bool changed;
    do
    {
      changed = false;
      for (u32 i = 0; i < link_count; ++i)
      {
        const LDKUIGraphLink *link = &links[i];
        LDKUIGraphNode *from = s_ui_graph_node_find(nodes, count, link->from.node);
        LDKUIGraphNode *to = s_ui_graph_node_find(nodes, count, link->to.node);
        if (!from || !to) continue;
        LDKUIGraphNode *source = execution ? from : to;
        LDKUIGraphNode *target = execution ? to : from;
        if (!visited[source - nodes] || visited[target - nodes]) continue;
        const LDKUIGraphPin *a = s_ui_graph_pin_find(nodes, count,
            link->from, state, canvas, NULL, NULL);
        const LDKUIGraphPin *b = s_ui_graph_pin_find(nodes, count,
            link->to, state, canvas, NULL, NULL);
        if (!a || !b || !a->output || b->output ||
            a->execution != execution || b->execution != execution) continue;
        visited[target - nodes] = true;
        changed = true;
      }
    } while (changed);
  }
  for (u32 i = 0; i < count; ++i)
    nodes[i].selected = visited[i] || s_ui_graph_selected(state, &nodes[i]);
  state->box_selection = true;
  state->selected_group = 0;
  state->selected_node = id;
  state->selected_link = 0;
  free(visited);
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

static u32 s_ui_graph_node_at(LDKUIGraphNode *nodes, u32 count,
    const LDKUIGraphState *state, LDKUIRect canvas, LDKUIPoint cursor)
{
  for (u32 i = count; i > 0; --i)
  {
    if (s_ui_graph_hidden(state, &nodes[i - 1u])) continue;
    LDKUIRect rect = s_ui_graph_node_rect(&nodes[i - 1u], state, canvas);
    LDKUIRect header = s_ui_graph_header_rect(&nodes[i-1u],state,canvas);
    if (s_ui_rect_contains(&rect, cursor.x, cursor.y) ||
        (nodes[i-1u].region && s_ui_rect_contains(&header,cursor.x,cursor.y)))
      return nodes[i - 1u].id;
  }
  return 0;
}

// Nodes later in the array are visually above earlier ones.
static LDKUIGraphPinRef s_ui_graph_pin_at_ex(LDKUIGraphNode *nodes, u32 count,
    const LDKUIGraphState *state, LDKUIRect canvas, LDKUIPoint cursor, bool context)
{
  if (state->zoom < S_GRAPH_DETAIL_ZOOM) return (LDKUIGraphPinRef){0};
  float radius = s_ui_maxf(8.0f, 9.0f * state->zoom);
  for (u32 i = count; i > 0; --i)
  {
    LDKUIGraphNode *node = &nodes[i - 1];
    if (s_ui_graph_hidden(state, node)) continue;
    for (u32 p = 0; p < node->pin_count; ++p)
    {
      const LDKUIGraphPin *pin = &node->pins[p];
      if (pin->group && !context) continue;
      LDKUIPoint pos = s_ui_graph_pin_position(node, p, state, canvas);
      if (context && !s_ui_graph_vertical_pin(node, pin))
      {
        LDKUIRect r = s_ui_graph_node_rect(node, state, canvas);
        float split = r.w * 0.5f;
        for (u32 j = 0; j < node->pin_count; ++j)
          if (!node->pins[j].output && node->pins[j].widget_width > 0.0f)
            split = r.w * 0.70f;
        LDKUIRect row = {pin->output ? r.x + split : r.x - radius,
            pos.y - S_GRAPH_ROW * state->zoom * 0.5f,
            (pin->output ? r.w - split : split) + radius, S_GRAPH_ROW * state->zoom};
        if (s_ui_rect_contains(&row, cursor.x, cursor.y))
          return (LDKUIGraphPinRef){node->id, pin->id};
      }
      if (s_ui_graph_distance_squared(pos, cursor) <= radius * radius)
        return (LDKUIGraphPinRef){node->id, node->pins[p].id};
    }
    LDKUIRect rect = s_ui_graph_node_rect(node, state, canvas);
    if (s_ui_rect_contains(&rect, cursor.x, cursor.y))
      break;
  }
  return (LDKUIGraphPinRef){0};
}

static LDKUIGraphPinRef s_ui_graph_pin_at(LDKUIGraphNode *nodes, u32 count,
    const LDKUIGraphState *state, LDKUIRect canvas, LDKUIPoint cursor)
{
  return s_ui_graph_pin_at_ex(nodes, count, state, canvas, cursor, false);
}

static LDKUIPoint s_ui_graph_curve(LDKUIPoint a, LDKUIPoint b, float t,
    float zoom, bool from_vertical, bool to_vertical)
{
  float dx = s_ui_maxf(40.0f * zoom, fabsf(b.x - a.x) * 0.5f);
  float dy = s_ui_maxf(12.0f * zoom, fabsf(b.y - a.y) * 0.5f);
  float u = 1.0f - t;
  float aa = u * u * u, ab = 3.0f * u * u * t;
  float ba = 3.0f * u * t * t, bb = t * t * t;
  return (LDKUIPoint){
      (aa + ab) * a.x + (ba + bb) * b.x +
          (from_vertical ? 0.0f : ab * dx) - (to_vertical ? 0.0f : ba * dx),
      (aa + ab) * a.y + (ba + bb) * b.y +
          (from_vertical ? ab * dy : 0.0f) - (to_vertical ? ba * dy : 0.0f)};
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
    float zoom, float width, rgba32 color, LDKUIRect clip,
    bool from_vertical, bool to_vertical)
{
  LDKUIPoint previous = a;
  for (u32 i = 1; i <= S_GRAPH_SEGMENTS; ++i)
  {
    LDKUIPoint next = s_ui_graph_curve(a, b, (float)i / S_GRAPH_SEGMENTS, zoom,
        from_vertical, to_vertical);
    s_ui_graph_line(ctx, previous, next, width, color, clip);
    previous = next;
  }
}

static bool s_ui_graph_link_positions(LDKUIGraphNode *nodes, u32 count,
    const LDKUIGraphLink *link, const LDKUIGraphState *state, LDKUIRect canvas,
    LDKUIPoint *a, LDKUIPoint *b, bool *av, bool *bv)
{
  LDKUIGraphNode *from = s_ui_graph_node_find(nodes, count, link->from.node);
  LDKUIGraphNode *to = s_ui_graph_node_find(nodes, count, link->to.node);
  if (!from || !to || from->region_hidden || to->region_hidden) return false;
  bool ah = s_ui_graph_hidden(state, from), bh = s_ui_graph_hidden(state, to);
  if (ah && bh && from->group_id == to->group_id) return false;
  if (!s_ui_graph_pin_find(nodes, count, link->from, state, canvas, a, av) ||
      !s_ui_graph_pin_find(nodes, count, link->to, state, canvas, b, bv)) return false;
  LDKUIRect r;
  if (ah && s_ui_graph_group_rect(s_ui_graph_group_find(state, from->group_id), nodes, count, state, canvas, &r))
    *a = *av ? (LDKUIPoint){r.x+r.w*0.5f, r.y+r.h} : (LDKUIPoint){r.x+r.w, r.y+r.h*0.5f};
  if (bh && s_ui_graph_group_rect(s_ui_graph_group_find(state, to->group_id), nodes, count, state, canvas, &r))
    *b = *bv ? (LDKUIPoint){r.x+r.w*0.5f, r.y} : (LDKUIPoint){r.x, r.y+r.h*0.5f};
  return true;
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
    bool from_vertical = false, to_vertical = false;
    if (!s_ui_graph_link_positions(nodes, node_count, &links[i], state, canvas,
        &a, &b, &from_vertical, &to_vertical)) continue;
    LDKUIPoint previous = a;
    for (u32 j = 1; j <= S_GRAPH_SEGMENTS; ++j)
    {
      LDKUIPoint next = s_ui_graph_curve(a, b, (float)j / S_GRAPH_SEGMENTS, state->zoom,
          from_vertical, to_vertical);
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

/* Start from the currently displayed transform, including during navigation. */
static void s_ui_graph_animate_view(LDKUIGraphState *state,
    LDKUIPoint pan, float zoom, float duration)
{
  state->focus_from = state->pan;
  state->focus_to = pan;
  state->focus_zoom_from = state->zoom;
  state->focus_zoom_to = zoom;
  state->focus_duration = duration;
  state->focus_ticks = ldk_os_time_ticks_get();
}

/* Center the visible endpoint without changing the graph or its selection. */
static void s_ui_graph_focus_link(LDKUIGraphState *state, LDKUIGraphNode *nodes,
    u32 count, const LDKUIGraphLink *links, u32 link_count, u32 link_id,
    bool source, LDKUIRect canvas, LDKUIRect clip)
{
  for (u32 i = 0; i < link_count; ++i)
  {
    if (links[i].id != link_id) continue;
    LDKUIGraphNode *node = s_ui_graph_node_find(nodes, count,
        source ? links[i].from.node : links[i].to.node);
    if (!node) return;
    LDKUIRect rect = s_ui_graph_node_rect(node, state, canvas);
    if (s_ui_graph_hidden(state, node) &&
        !s_ui_graph_group_rect(s_ui_graph_group_find(state, node->group_id),
            nodes, count, state, canvas, &rect)) return;
    LDKUIPoint pan = {state->pan.x + clip.x + clip.w * 0.5f - rect.x - rect.w * 0.5f,
        state->pan.y + clip.y + clip.h * 0.5f - rect.y - rect.h * 0.5f};
    s_ui_graph_animate_view(state, pan, state->zoom, 0.15f);
    return;
  }
}

static bool s_ui_graph_connection(LDKUIGraphNode *nodes, u32 count,
    const LDKUIGraphState *state, LDKUIRect canvas, LDKUIGraphPinRef a,
    LDKUIGraphPinRef b, const LDKUIGraphLink *links, u32 link_count,
    LDKUIGraphConnectFn validate, void *user, LDKUIGraphResult *result)
{
  const LDKUIGraphPin *pa = s_ui_graph_pin_find(nodes, count, a, state, canvas, NULL, NULL);
  const LDKUIGraphPin *pb = s_ui_graph_pin_find(nodes, count, b, state, canvas, NULL, NULL);
  if (!pa || !pb || pa->group || pb->group || pa->output == pb->output || pa->execution != pb->execution)
    return false;
  LDKUIGraphPinRef from = pa->output ? a : b;
  LDKUIGraphPinRef to = pa->output ? b : a;
  if (validate && !validate(from, to, user))
    return false;
  bool conflict = false;
  if (pa->execution)
    for (u32 i = 0; i < link_count; ++i)
      if (links[i].from.node == from.node && links[i].from.pin == from.pin)
      {
        if (links[i].to.node == to.node && links[i].to.pin == to.pin) return false;
        conflict = true;
      }
  if (result)
  {
    result->link_requested = !conflict;
    result->execution_conflict = conflict;
    result->from = from;
    result->to = to;
  }
  return true;
}

static void s_ui_graph_cancel(LDKUIContext *ctx, LDKUIGraphState *state)
{
  if (state->mouse_captured)
  {
    ldk_os_mouse_capture_end();
    state->mouse_captured = false;
  }
  if (state->capture_id && ctx->active_id == state->capture_id)
    ctx->active_id = 0;
  state->capture_id = 0;
  state->flow_output_prefix = 0;
  state->group_header_pressed = false;
  state->node_press_id = 0;
  state->interaction = LDK_UI_GRAPH_IDLE;
  state->drag_pin = (LDKUIGraphPinRef){0};
}

static void s_ui_graph_text_color(LDKUIContext *ctx, const char *text, LDKUIRect rect,
    float zoom, bool right, LDKUIRect clip, rgba32 color)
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
  s_ui_render_text(ctx, text, x, y, color, clip);
  for (u32 i = first; i < x_array_ldk_ui_vertex_count(vertices); ++i)
  {
    LDKUIVertex *v = x_array_ldk_ui_vertex_get(vertices, i);
    v->x = x + (v->x - x) * zoom;
    v->y = y + (v->y - y) * zoom;
  }
}

static void s_ui_graph_text(LDKUIContext *ctx, const char *text, LDKUIRect rect,
    float zoom, bool right, LDKUIRect clip)
{
  s_ui_graph_text_color(ctx, text, rect, zoom, right, clip,
      ctx->theme.colors[LDK_UI_COLOR_TEXT]);
}

static void s_ui_graph_draw_node(LDKUIContext *ctx, LDKUIId id,
    LDKUIGraphNode *node, const LDKUIGraphState *state, LDKUIRect canvas,
    LDKUIRect clip, LDKUIGraphPinRef hover, bool compatible,
    LDKUIGraphBodyFn body, LDKUIGraphPinWidgetFn pin_widget, void *user, bool disabled)
{
  float z = state->zoom;
  LDKUIRect rect = s_ui_graph_node_rect(node, state, canvas);
  LDKUIRect header = s_ui_graph_header_rect(node,state,canvas);
  float radius = s_ui_maxf(4.0f, 5.0f * z);
  float extent = z < S_GRAPH_DETAIL_ZOOM ? 0.0f : radius + 3.0f;
  LDKUIRect bounds = {rect.x - extent, rect.y - extent,
      rect.w + 2.0f * extent, rect.h + 2.0f * extent};
  LDKUIRect visible = s_ui_rect_intersect(&bounds, &clip);
  LDKUIRect region = s_ui_graph_region_rect(node,state,canvas);
  LDKUIRect full = {region.x-extent,region.y-extent,region.w+2*extent,region.h+2*extent};
  LDKUIRect full_visible = s_ui_rect_intersect(&full,&clip);
  if (full_visible.w <= 0 || full_visible.h <= 0) return;
  if (!disabled)
  {
    if (visible.w > 0 && visible.h > 0) s_ui_add_hit_candidate(ctx,id,bounds,visible);
    if (node->region)
    {
      LDKUIRect head_clip = s_ui_rect_intersect(&header,&clip);
      if (head_clip.w > 0 && head_clip.h > 0) s_ui_add_hit_candidate(ctx,id,header,head_clip);
    }
  }
  s_ui_render_quad(ctx, rect, ctx->theme.colors[LDK_UI_COLOR_CONTROL_BG], clip, 0);
  bool selected = s_ui_graph_selected(state, node);
  rgba32 border_color = ctx->theme.colors[selected ? LDK_UI_COLOR_FOCUS : LDK_UI_COLOR_CONTROL_BORDER];
  rgba32 title_color = node->highlight ? node->highlight : ctx->theme.colors[LDK_UI_COLOR_TITLE_BAR];
  if (node->region && !node->region_folded)
  {
    /* Keep the header continuous; the original node border must not cut
       through the expanded title bar. The parameter area remains compact. */
    s_ui_render_quad(ctx, header, title_color, clip, 0);
    if (selected) s_ui_render_border(ctx, region, 2.0f, border_color, clip);
  }
  else
  {
    s_ui_render_quad(ctx, header, title_color, clip, 0);
    s_ui_render_border(ctx, rect, fminf(selected ? 2.0f : 1.0f, fminf(rect.w, rect.h)*0.5f),
        border_color, clip);
  }
  if (z < S_GRAPH_DETAIL_ZOOM) return;
  s_ui_graph_text_color(ctx, node->title, (LDKUIRect){header.x + S_GRAPH_PAD * z,
      header.y, header.w - (S_GRAPH_PAD * 2.0f + (node->region ? 24.0f : 0.0f)) * z, header.h}, z, false, clip,
      node->highlight ? 0xFFFFFFFFu : ctx->theme.colors[LDK_UI_COLOR_TEXT]);
  if (node->region)
  {
    LDKUIIcon chev = s_ui_theme_icon(ctx, node->region_folded ?
        LDK_UI_THEME_ICON_TREE_NODE_COLLAPSED : LDK_UI_THEME_ICON_TREE_NODE_EXPANDED);
    LDKUIRect header_clip = s_ui_rect_intersect(&header, &clip);
    float cx = header.x + header.w - 13.0f*z, cy = header.y + header.h*0.5f;
    if (s_ui_icon_valid(chev))
    {
      float scale = fminf(1.0f, fminf(20.0f/chev.size.w, 20.0f/chev.size.h))*z;
      LDKUIRect icon_rect = {cx-chev.size.w*scale*0.5f, cy-chev.size.h*scale*0.5f,
          chev.size.w*scale, chev.size.h*scale};
      s_ui_render_icon(ctx, chev, icon_rect,
          s_ui_render_icon_color(ctx, chev, LDK_UI_CONTROL_VISUAL_STATE_IDLE), header_clip);
    }
    else
    {
      /* A theme without an atlas still gets an actual chevron, not text. */
      float d = 4.0f*z;
      LDKUIPoint a = {cx-d, cy-d}, b = {cx, cy+d}, c = {cx+d, cy-d};
      if (node->region_folded)
      {
        a = (LDKUIPoint){cx-d, cy-d}; b = (LDKUIPoint){cx+d, cy};
        c = (LDKUIPoint){cx-d, cy+d};
      }
      rgba32 color = ctx->theme.colors[LDK_UI_COLOR_ICON_TINT];
      s_ui_graph_line(ctx, a, b, fmaxf(1.0f, 1.5f*z), color, header_clip);
      s_ui_graph_line(ctx, b, c, fmaxf(1.0f, 1.5f*z), color, header_clip);
    }
  }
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
    if (!pin->group)
    {
      s_ui_render_quad(ctx, (LDKUIRect){pos.x-r-1, pos.y-r-1, 2*r+2, 2*r+2},
          ctx->theme.colors[LDK_UI_COLOR_BORDER], clip, 0);
      s_ui_render_quad(ctx, (LDKUIRect){pos.x-r, pos.y-r, 2*r, 2*r}, color, clip, 0);
    }
    if (s_ui_graph_vertical_pin(node, pin))
    {
      u32 count = s_ui_graph_exec_count(node, pin->output);
      if (pin->output || count > 1u)
      {
        /* Label cells do not overlap neighboring execution labels. */
        float lane = s_ui_minf((node->region ? 24.0f : S_GRAPH_EXEC_LANE) * z, rect.w / (float)(count + 1u));
        float step = count > 1u ? (rect.w - 2.0f * lane) / (float)(count - 1u) : rect.w;
        float left = s_ui_maxf(rect.x + 2.0f * z, pos.x - step * 0.5f);
        float right = s_ui_minf(rect.x + rect.w - 2.0f * z, pos.x + step * 0.5f);
        if (count == 1u || (node->region && node->region_completed_pin && !node->region_folded)) right = rect.x + rect.w - 2.0f * z;
        LDKUIRect label = {left,
            pin->output ? pos.y - S_GRAPH_EXEC_FOOTER * z : pos.y,
            s_ui_maxf(0.0f, right - left), (S_GRAPH_EXEC_FOOTER - 4.0f) * z};
        if (!pin->output) label.y += 4.0f * z;
        if (pin->label && ctx->font)
        {
          float width = s_ui_widget_text_size(ctx, pin->label).w * z;
          if (width < label.w)
          {
            label.x = s_ui_clampf(pos.x - width * 0.5f, label.x,
                label.x + label.w - width);
            label.w = width;
          }
        }
        s_ui_graph_text(ctx, pin->label, label, z, false, clip);
      }
      continue;
    }
    float pad = (S_GRAPH_PAD + 4.0f) * z;
    float split = rect.w * 0.5f;
    for (u32 j = 0; j < node->pin_count; ++j)
      if (!node->pins[j].output && node->pins[j].widget_width > 0.0f)
        split = rect.w * 0.70f;
    LDKUIRect label = {pin->output ? rect.x + split : rect.x + pad,
        pos.y - S_GRAPH_ROW * z * 0.5f,
        (pin->output ? rect.w - split : split) - pad, S_GRAPH_ROW * z};
    float indent = fminf(label.w * 0.25f, (float)pin->depth * 12.0f * z);
    if (!pin->output) label.x += indent;
    label.w -= indent;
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
        rect.y + (s_ui_graph_top_band(node) + S_GRAPH_HEADER + S_GRAPH_PAD +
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

static void s_ui_graph_frame_node(LDKUIGraphState *state,
    LDKUIGraphNode *nodes, u32 node_count, LDKUIGraphNode *node,
    LDKUIRect canvas, LDKUIRect clip)
{
  state->fit_requested = false;
  state->link_click_ticks = 0;
  LDKUIGraphState target = *state;
  target.zoom = 1.0f;
  LDKUIRect rect = s_ui_graph_node_rect(node, &target, canvas);
  if (s_ui_graph_hidden(state, node))
    s_ui_graph_group_rect(s_ui_graph_group_find(state, node->group_id),
        nodes, node_count, &target, canvas, &rect);
  target.pan.x += clip.x + clip.w * 0.5f - rect.x - rect.w * 0.5f;
  target.pan.y += clip.y + 24.0f - rect.y;
  s_ui_graph_animate_view(state, target.pan, target.zoom, 0.20f);
}

/* Do not guess a branch when there is more than one eligible destination. */
static LDKUIGraphNode *s_ui_graph_flow_neighbor(LDKUIGraphState *state,
    LDKUIGraphNode *nodes, u32 count, const LDKUIGraphLink *links,
    u32 link_count, u32 id, bool reverse, u32 output_index, LDKUIRect canvas)
{
  u32 output_pin = 0;
  if (!reverse)
  {
    LDKUIGraphNode *node = s_ui_graph_node_find(nodes, count, id);
    if (!node || !output_index) return NULL;
    for (u32 p = 0; p < node->pin_count; ++p)
      if (node->pins[p].execution && node->pins[p].output && --output_index == 0)
      {
        output_pin = node->pins[p].id;
        break;
      }
    if (!output_pin) return NULL;
  }
  LDKUIGraphNode *neighbor = NULL;
  for (u32 i = 0; i < link_count; ++i)
  {
    const LDKUIGraphLink *link = &links[i];
    if ((reverse ? link->to.node : link->from.node) != id) continue;
    const LDKUIGraphPin *a = s_ui_graph_pin_find(nodes, count,
        link->from, state, canvas, NULL, NULL);
    const LDKUIGraphPin *b = s_ui_graph_pin_find(nodes, count,
        link->to, state, canvas, NULL, NULL);
    if (!a || !b || !a->execution || !b->execution || !a->output || b->output ||
        (!reverse && link->from.pin != output_pin)) continue;
    LDKUIGraphNode *candidate = s_ui_graph_node_find(nodes, count,
        reverse ? link->from.node : link->to.node);
    if (!candidate) continue;
    if (neighbor && neighbor != candidate) return NULL;
    neighbor = candidate;
  }
  return neighbor;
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
  {
    s_ui_graph_cancel(ctx, state);
    return result;
  }
  if (!isfinite(state->zoom) || state->zoom <= 0.0f)
    state->zoom = 1.0f;
  state->zoom = s_ui_clampf(state->zoom, S_GRAPH_MIN_ZOOM, 2.0f);
  if (state->last_frame + 1u != ctx->frame_index ||
      (state->capture_id && (state->capture_id != id || ctx->active_id != id)))
  {
    s_ui_graph_cancel(ctx, state);
    state->node_press_id = 0;
    state->node_click_ticks = 0;
    state->branch_click_node = 0;
    state->branch_last_click_ticks = 0;
    state->link_click_ticks = 0;
    state->focus_ticks = 0;
  }
  if (state->branch_canvas_id != id)
  {
    state->branch_canvas_id = id;
    state->flow_output_prefix = 0;
    state->node_press_id = 0;
    state->node_click_ticks = 0;
    state->branch_click_node = 0;
    state->branch_last_click_ticks = 0;
    state->link_click_ticks = 0;
    state->focus_ticks = 0;
  }
  state->last_frame = ctx->frame_index;
  bool disabled = s_ui_take_next_disabled(ctx);
  LDKUIRect clip = s_ui_rect_intersect(&ctx->clip_rect, &canvas);
  if (clip.w <= 0 || clip.h <= 0 || disabled)
  {
    s_ui_graph_cancel(ctx, state);
    state->node_press_id = 0;
    state->node_click_ticks = 0;
    state->branch_click_node = 0;
    state->branch_last_click_ticks = 0;
    state->link_click_ticks = 0;
    state->focus_ticks = 0;
  }
  if (clip.w <= 0 || clip.h <= 0)
    return result;
  if (state->focus_node_requested && state->interaction == LDK_UI_GRAPH_IDLE)
  {
    LDKUIGraphNode *node = s_ui_graph_node_find(nodes, node_count,
        state->focus_node_requested);
    state->focus_node_requested = 0;
    if (node)
    {
      s_ui_graph_select_one(state, nodes, node_count, node->id);
      s_ui_graph_frame_node(state, nodes, node_count, node, canvas, clip);
      state->node_click_ticks = 0;
      if (!disabled)
      {
        ctx->focused_id = id;
        if (ctx->current_window)
          ctx->current_window->focused_id = id;
        ctx->input_box_id = 0;
      }
    }
  }
  /* A text selection owner can outlive text focus. Only a focused text
   * control owns keyboard input. Schematics also allows flow navigation
   * after a sidebar or toolbar control has taken item focus. */
  LDKKeyboardState *keyboard = (LDKKeyboardState *)ctx->keyboard;
  bool animate_fit = false;
  bool canvas_focused = ctx->focused_id == id;
  bool text_editing = ctx->input_box_id != 0 && ctx->focused_id == ctx->input_box_id;
  bool flow_focused = state->window_flow_shortcuts && state->selected_node &&
      ctx->current_window && ctx->focused_window_id == ctx->current_window->id;
  if (!disabled && keyboard && state->interaction == LDK_UI_GRAPH_IDLE &&
      (canvas_focused || flow_focused) && !text_editing && !ctx->active_id &&
      (!ctx->current_window || ctx->focused_window_id == ctx->current_window->id) &&
      (!ctx->open_popups || x_array_ldk_ui_id_is_empty(ctx->open_popups)) &&
      !ldk_os_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_CONTROL) &&
      !ldk_os_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_ALT))
  {
    bool shift = ldk_os_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_SHIFT);
    LDKUIGraphNode *node = s_ui_graph_node_find(nodes, node_count, state->selected_node);
    bool selected = node && s_ui_graph_selected(state, node);
    bool forward = ldk_os_keyboard_key_down(keyboard, LDK_KEYCODE_J);
    bool reverse = ldk_os_keyboard_key_down(keyboard, LDK_KEYCODE_K);
    LDKMouseState *shortcut_mouse = (LDKMouseState *)ctx->mouse;
    if (shift || !selected || (shortcut_mouse &&
        (ldk_os_mouse_button_down(shortcut_mouse, LDK_MOUSE_BUTTON_LEFT) ||
         ldk_os_mouse_button_down(shortcut_mouse, LDK_MOUSE_BUTTON_RIGHT) ||
         ldk_os_mouse_button_down(shortcut_mouse, LDK_MOUSE_BUTTON_MIDDLE))))
      state->flow_output_prefix = 0;
    else
    {
      /* A prefix is a pin ordinal, not a repeat count. Cancel on other keys. */
      for (u32 key = 0; key < LDK_NUM_KEYCODES; ++key)
        if (key != LDK_KEYCODE_J &&
            !(key >= LDK_KEYCODE_0 && key <= LDK_KEYCODE_9) &&
            !(key >= LDK_KEYCODE_NUMPAD0 && key <= LDK_KEYCODE_NUMPAD9) &&
            ldk_os_keyboard_key_down(keyboard, (LDKKeycode)key))
          state->flow_output_prefix = 0;
      for (u32 digit = 0; digit <= 9; ++digit)
        if (ldk_os_keyboard_key_down(keyboard, (LDKKeycode)(LDK_KEYCODE_0 + digit)) ||
            ldk_os_keyboard_key_down(keyboard, (LDKKeycode)(LDK_KEYCODE_NUMPAD0 + digit)))
        {
          /* Saturate rather than wrapping a large invalid ordinal. */
          if (state->flow_output_prefix <= (0xffffffffu - digit) / 10u)
            state->flow_output_prefix = state->flow_output_prefix * 10u + digit;
          else
            state->flow_output_prefix = 0xffffffffu;
        }
    }
    if (canvas_focused && !shift && ldk_os_keyboard_key_down(keyboard, LDK_KEYCODE_F))
    {
      state->flow_output_prefix = 0;
      state->node_click_ticks = 0;
      if (selected)
        s_ui_graph_frame_node(state, nodes, node_count, node, canvas, clip);
      else
      {
        state->fit_requested = true;
        animate_fit = true;
      }
    }
    else if (!shift && selected && (forward || reverse))
    {
      u32 output_index = state->flow_output_prefix ? state->flow_output_prefix : 1u;
      state->flow_output_prefix = 0;
      state->node_click_ticks = 0;
      LDKUIGraphNode *neighbor = s_ui_graph_flow_neighbor(state, nodes,
          node_count, links, link_count, node->id, reverse, output_index, canvas);
      if (neighbor)
      {
        s_ui_graph_select_one(state, nodes, node_count, neighbor->id);
        LDKUIRect rect = s_ui_graph_node_rect(neighbor, state, canvas);
        bool visible = state->zoom == 1.0f && !s_ui_graph_hidden(state, neighbor) &&
            rect.x >= clip.x && rect.y >= clip.y &&
            rect.x + rect.w <= clip.x + clip.w &&
            rect.y + rect.h <= clip.y + clip.h;
        if (visible)
        {
          state->fit_requested = false;
          state->focus_ticks = 0;
          state->link_click_ticks = 0;
        }
        else
          s_ui_graph_frame_node(state, nodes, node_count, neighbor, canvas, clip);
        ctx->focused_id = id;
        if (ctx->current_window)
          ctx->current_window->focused_id = id;
        ctx->input_box_id = 0;
      }
    }
  }
  else
    state->flow_output_prefix = 0;
  if (state->fit_requested)
  {
    state->node_click_ticks = 0;
    state->fit_requested = false;
    state->focus_ticks = 0;
    state->link_click_ticks = 0;
    if (node_count)
    {
      LDKUIGraphState unit = *state;
      unit.zoom = 1.0f;
      unit.pan = (LDKUIPoint){0};
      LDKUIRect origin = {0};
      float left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
      for (u32 i = 0; i < node_count; ++i)
      {
        if (s_ui_graph_hidden(state, &nodes[i])) continue;
        LDKUIRect r = s_ui_graph_region_rect(&nodes[i], &unit, origin);
        left = fminf(left, r.x);
        top = fminf(top, r.y);
        right = fmaxf(right, r.x+r.w);
        bottom = fmaxf(bottom, r.y+r.h);
      }
      for (u32 i = 0; i < state->group_count; ++i)
      {
        LDKUIRect r;
        if (!s_ui_graph_group_rect(&state->groups[i], nodes, node_count, &unit, origin, &r)) continue;
        left = fminf(left, r.x);
        top = fminf(top, r.y);
        right = fmaxf(right, r.x+r.w);
        bottom = fmaxf(bottom, r.y+r.h);
      }
      float w = fmaxf(1.0f, right - left), h = fmaxf(1.0f, bottom - top);
      float zoom = s_ui_clampf(fminf(fmaxf(1.0f, clip.w - 48.0f) / w,
          fmaxf(1.0f, clip.h - 48.0f) / h), S_GRAPH_MIN_ZOOM, 2.0f);
      LDKUIPoint pan = {clip.x - canvas.x + (clip.w - w * zoom) * 0.5f - left * zoom,
          clip.y - canvas.y + (clip.h - h * zoom) * 0.5f - top * zoom};
      if (animate_fit)
        s_ui_graph_animate_view(state, pan, zoom, 0.20f);
      else
      {
        state->zoom = zoom;
        state->pan = pan;
      }
    }
  }
  if (state->focus_ticks)
  {
    float t = s_ui_clampf((float)(ldk_os_time_ticks_interval_get_seconds(
        state->focus_ticks, ldk_os_time_ticks_get()) / state->focus_duration), 0.0f, 1.0f);
    float smooth = t * t * (3.0f - 2.0f * t);
    state->pan.x = state->focus_from.x + (state->focus_to.x - state->focus_from.x) * smooth;
    state->pan.y = state->focus_from.y + (state->focus_to.y - state->focus_from.y) * smooth;
    state->zoom = state->focus_zoom_from + (state->focus_zoom_to - state->focus_zoom_from) * smooth;
    if (t >= 1.0f)
    {
      state->pan = state->focus_to;
      state->zoom = state->focus_zoom_to;
      state->focus_ticks = 0;
    }
  }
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
        state->node_click_ticks = 0;
        state->focus_ticks = 0;
        state->link_click_ticks = 0;
        float old = state->zoom;
        state->zoom = s_ui_clampf(old * powf(1.15f, (float)wheel / 120.0f), S_GRAPH_MIN_ZOOM, 2.0f);
        float factor = state->zoom / old;
        float x = cursor.x - canvas.x, y = cursor.y - canvas.y;
        state->pan.x = x - (x - state->pan.x) * factor;
        state->pan.y = y - (y - state->pan.y) * factor;
      }
    }
    bool shift = ctx->keyboard && ldk_os_keyboard_key_is_pressed(
        (LDKKeyboardState *)ctx->keyboard, LDK_KEYCODE_SHIFT);
    if (!shift || (ldk_os_mouse_button_down(mouse, LDK_MOUSE_BUTTON_LEFT) &&
        (!hot || ctx->active_id != 0)) ||
        (ctx->keyboard && ldk_os_keyboard_key_down(
            (LDKKeyboardState *)ctx->keyboard, LDK_KEYCODE_ESCAPE)))
      state->branch_last_click_ticks = 0;
    if (over && state->interaction == LDK_UI_GRAPH_IDLE && !ctx->active_id &&
        ldk_os_mouse_button_down(mouse, LDK_MOUSE_BUTTON_RIGHT))
    {
      result.context_node = s_ui_graph_node_at(nodes, node_count, state, canvas, cursor);
      result.context_pin = s_ui_graph_pin_at_ex(nodes, node_count, state, canvas, cursor, true);
      const LDKUIGraphPin *pin = s_ui_graph_pin_find(nodes, node_count,
          result.context_pin, state, canvas, NULL, NULL);
      if (pin) result.context_output = pin->output;
      if (!result.context_node && !result.context_pin.node)
      {
        for (u32 g = state->group_count; g > 0; --g)
        {
          LDKUIGraphGroup *group = &state->groups[g - 1u];
          LDKUIRect rect;
          if (s_ui_graph_group_rect(group, nodes, node_count, state, canvas,
              &rect) && s_ui_rect_contains(&rect, cursor.x, cursor.y))
          {
            result.context_group = group->id;
            break;
          }
        }
      }
    }
    bool left_down = ldk_os_mouse_button_down(mouse, LDK_MOUSE_BUTTON_LEFT);
    u64 now = ldk_os_time_ticks_get();
    bool escape_key = ctx->keyboard && ldk_os_keyboard_key_down(
        (LDKKeyboardState *)ctx->keyboard, LDK_KEYCODE_ESCAPE);
    if (escape_key || (left_down && over)) state->focus_ticks = 0;
    if (escape_key || shift || (left_down && (!hot || ctx->active_id != 0)))
      state->node_click_ticks = 0;
    if (escape_key || (left_down && (!hot || ctx->active_id != 0)))
      state->link_click_ticks = 0;
    if (state->link_click_ticks &&
        ldk_os_time_ticks_interval_get_seconds(state->link_click_ticks, now) > 0.35)
    {
      if (!state->link_click_shift && state->interaction == LDK_UI_GRAPH_IDLE)
      {
        for (u32 i = 0; i < link_count; ++i)
          if (links[i].id == state->link_click_id)
          {
            s_ui_graph_select_one(state, nodes, node_count, 0);
            state->selected_link = state->link_click_id;
            break;
          }
      }
      state->link_click_ticks = 0;
    }
    if (state->interaction == LDK_UI_GRAPH_IDLE && hot && ctx->active_id == 0 && left_down)
    {
      state->node_press_id = 0;
      u32 clicked_link = 0;
      if (!s_ui_graph_node_at(nodes, node_count, state, canvas, cursor) &&
          !s_ui_graph_pin_at(nodes, node_count, state, canvas, cursor).node)
      {
        bool group_hit = false;
        for (u32 g = 0; g < state->group_count; ++g)
        {
          LDKUIRect r;
          if (!s_ui_graph_group_rect(&state->groups[g], nodes, node_count, state, canvas, &r) ||
              !s_ui_rect_contains(&r, cursor.x, cursor.y)) continue;
          float edge = fmaxf(2.0f, 4.0f * state->zoom);
          if (state->groups[g].folded || cursor.y <= r.y + 60.0f * state->zoom ||
              cursor.x <= r.x + edge || cursor.x >= r.x + r.w - edge ||
              cursor.y >= r.y + r.h - edge) group_hit = true;
        }
        if (!group_hit) clicked_link = s_ui_graph_link_at(nodes, node_count, links,
            link_count, state, canvas, cursor);
      }
      if (clicked_link)
      {
        bool twice = state->link_click_ticks && state->link_click_id == clicked_link &&
            state->link_click_shift == shift &&
            s_ui_graph_distance_squared(state->link_click_position, cursor) <= 36.0f;
        state->link_click_ticks = twice ? 0 : now;
        state->link_click_id = clicked_link;
        state->link_click_shift = shift;
        state->link_click_position = cursor;
        state->branch_last_click_ticks = 0;
        if (twice) s_ui_graph_focus_link(state, nodes, node_count, links, link_count,
            clicked_link, shift, canvas, clip);
      }
      else if (shift)
      {
        state->link_click_ticks = 0;
        state->interaction = LDK_UI_GRAPH_BOX_SELECT;
        state->box_origin = cursor;
        state->branch_click_node = s_ui_graph_pin_at(nodes, node_count,
            state, canvas, cursor).node ? 0 :
            s_ui_graph_node_at(nodes, node_count, state, canvas, cursor);
        if (!state->branch_click_node) state->branch_last_click_ticks = 0;
      }
      else
      {
        state->link_click_ticks = 0;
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
            if (s_ui_graph_hidden(state, node)) continue;
            LDKUIRect rect = s_ui_graph_node_rect(node, state, canvas);
            LDKUIRect header = s_ui_graph_header_rect(node,state,canvas);
            bool in_header = node->region && s_ui_rect_contains(&header,cursor.x,cursor.y);
            if (!s_ui_rect_contains(&rect, cursor.x, cursor.y) && !in_header) continue;
            content = true;
            if (in_header && state->zoom >= S_GRAPH_DETAIL_ZOOM &&
                cursor.x >= header.x + header.w - 26.0f * state->zoom)
            {
              result.region_toggle = node->id;
              break;
            }
            if (!s_ui_graph_selected(state, node))
              s_ui_graph_select_one(state, nodes, node_count, node->id);
            else
            {
              state->selected_node = node->id;
              state->selected_group = 0;
              state->selected_link = 0;
            }
            /* Interactive controls have their own hit IDs; only the canvas
             * receives this press. The remaining node surface is draggable. */
            state->node_press_id = node->id;
            state->interaction = LDK_UI_GRAPH_MOVE;
            break;
          }
          if (!content)
          {
            for (u32 g = state->group_count; g > 0; --g)
            {
              LDKUIGraphGroup *group = &state->groups[g-1u];
              LDKUIRect rect;
              if (!s_ui_graph_group_rect(group, nodes, node_count, state, canvas, &rect)) continue;
              LDKUIRect header = {rect.x, rect.y, rect.w, fminf(rect.h, 60*state->zoom)};
              float edge = fmaxf(2.0f, 4.0f*state->zoom);
              bool border = s_ui_rect_contains(&rect, cursor.x, cursor.y) &&
                  (cursor.x <= rect.x+edge || cursor.x >= rect.x+rect.w-edge ||
                      cursor.y >= rect.y+rect.h-edge);
              if (!s_ui_rect_contains(&header, cursor.x, cursor.y) && !border) continue;
              s_ui_graph_select_one(state, nodes, node_count, 0);
              for (u32 i = 0; i < node_count; ++i)
              {
                nodes[i].selected = nodes[i].group_id == group->id;
                if (nodes[i].selected) state->selected_node = nodes[i].id;
              }
              state->box_selection = true;
              state->selected_group = group->id;
              content = true;
              state->group_header_pressed = state->zoom >= S_GRAPH_DETAIL_ZOOM &&
                  cursor.y <= rect.y + 30.0f * state->zoom &&
                  s_ui_rect_contains(&header, cursor.x, cursor.y);
              state->interaction = LDK_UI_GRAPH_MOVE;
              break;
            }
          }

        }
        if (!content) state->interaction = LDK_UI_GRAPH_PAN;
      }
      if (!state->node_press_id) state->node_click_ticks = 0;
      ctx->focused_id = id;
      if (ctx->current_window)
        ctx->current_window->focused_id = id;
      ctx->input_box_id = 0;
      if (state->interaction != LDK_UI_GRAPH_IDLE)
      {
        state->capture_id = id;
        ctx->active_id = id;
        state->previous_cursor = cursor;
        state->drag_origin = cursor;
        state->pan_dragged = false;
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
        bool movable = pan || state->interaction == LDK_UI_GRAPH_MOVE;
        if (movable && state->mouse_captured)
        {
          LDKPoint delta;
          if (ldk_os_mouse_capture_delta(&delta))
          {
            float scale = state->mouse_scale > 0.0f ? state->mouse_scale : 1.0f;
            dx = (float)delta.x / scale;
            dy = (float)delta.y / scale;
          }
          else
          {
            dx = dy = 0.0f;
            escape = true;
          }
        }
        else if (movable && !state->pan_dragged)
        {
          if (s_ui_graph_distance_squared(state->drag_origin, cursor) > 36.0f)
          {
            state->pan_dragged = true;
            dx = cursor.x - state->drag_origin.x;
            dy = cursor.y - state->drag_origin.y;
            if (pressed && state->mouse_window)
            {
              float scale = state->mouse_scale > 0.0f ? state->mouse_scale : 1.0f;
              LDKPoint center = {(i32)((clip.x + clip.w * 0.5f) * scale),
                  (i32)((clip.y + clip.h * 0.5f) * scale)};
              state->mouse_captured = ldk_os_mouse_capture_begin(state->mouse_window, center);
            }
          }
          else dx = dy = 0.0f;
        }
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
      if (state->interaction == LDK_UI_GRAPH_BOX_SELECT)
      {
        if (escape || !shift || !over ||
            s_ui_graph_distance_squared(state->box_origin, cursor) > 36.0f)
        {
          state->branch_click_node = 0;
          state->branch_last_click_ticks = 0;
        }
        if (released && !escape)
        {
          u32 node = state->branch_click_node;
          if (node && node == s_ui_graph_node_at(nodes, node_count, state, canvas, cursor))
          {
            u64 now = ldk_os_time_ticks_get();
            bool double_click = state->branch_last_click_ticks &&
                state->branch_last_click_node == node &&
                ldk_os_time_ticks_interval_get_seconds(state->branch_last_click_ticks, now) <= 0.35 &&
                s_ui_graph_distance_squared(state->branch_last_click, cursor) <= 36.0f;
            if (double_click)
              s_ui_graph_select_branch(state, nodes, node_count, links, link_count, node, canvas);
            state->branch_last_click_ticks = double_click ? 0 : now;
            state->branch_last_click_node = node;
            state->branch_last_click = cursor;
          }
          else
          {
            LDKUIRect box = s_ui_graph_box_rect(state->box_origin, cursor);
            box = s_ui_rect_intersect(&box, &clip);
            s_ui_graph_box_commit(state, nodes, node_count, canvas, box);
            state->branch_last_click_ticks = 0;
          }
          state->branch_click_node = 0;
        }
        else if (escape || !pressed)
        {
          state->branch_click_node = 0;
          state->branch_last_click_ticks = 0;
        }
      }
      if (released && !escape && over && state->interaction == LDK_UI_GRAPH_CONNECT)
      {
        LDKUIGraphPinRef target = s_ui_graph_pin_at(nodes, node_count, state, canvas, cursor);
        s_ui_graph_connection(nodes, node_count, state, canvas, state->drag_pin,
            target, links, link_count, can_connect, user, &result);
      }
      if (state->node_press_id && state->interaction == LDK_UI_GRAPH_MOVE)
      {
        if (escape || shift || state->pan_dragged || !over)
        {
          state->node_press_id = 0;
          state->node_click_ticks = 0;
        }
        else if (released)
        {
          u32 node_id = state->node_press_id;
          LDKUIGraphNode *node = s_ui_graph_node_find(nodes, node_count, node_id);
          if (node && node_id == s_ui_graph_node_at(nodes, node_count, state, canvas, cursor))
          {
            bool twice = state->node_click_ticks && state->node_click_id == node_id &&
                ldk_os_time_ticks_interval_get_seconds(state->node_click_ticks, now) <= 0.35 &&
                s_ui_graph_distance_squared(state->node_click_position, cursor) <= 36.0f;
            state->node_click_ticks = twice ? 0 : now;
            state->node_click_id = node_id;
            state->node_click_position = cursor;
            if (twice)
              s_ui_graph_frame_node(state, nodes, node_count, node, canvas, clip);
          }
          else
            state->node_click_ticks = 0;
          state->node_press_id = 0;
        }
        else if (!pressed)
        {
          state->node_press_id = 0;
          state->node_click_ticks = 0;
        }
      }
      if (released && !escape && over && !state->pan_dragged &&
          state->group_header_pressed && state->interaction == LDK_UI_GRAPH_MOVE)
      {
        LDKUIGraphGroup *group = s_ui_graph_group_find(state, state->selected_group);
        if (group)
        {
          group->folded = !group->folded;
          result.group_changed = true;
        }
      }
      if (pan && released && !escape && !state->pan_dragged)
        s_ui_graph_select_one(state, nodes, node_count, 0);
      state->previous_cursor = cursor;
      if (released || !pressed || escape)
        s_ui_graph_cancel(ctx, state);
    }
  }
  else
  {
    s_ui_graph_cancel(ctx, state);
    state->node_press_id = 0;
    state->node_click_ticks = 0;
    state->branch_click_node = 0;
    state->branch_last_click_ticks = 0;
    state->link_click_ticks = 0;
    state->focus_ticks = 0;
    /* Read-only graphs still allow the host to inspect node declarations. */
    if (mouse && disabled && !popup && state->inspect_disabled &&
        !ctx->active_id && ldk_os_mouse_button_down(mouse, LDK_MOUSE_BUTTON_RIGHT))
    {
      LDKPoint point = ldk_os_mouse_cursor(mouse);
      cursor = (LDKUIPoint){(float)point.x, (float)point.y};
      if (s_ui_rect_contains(&clip, cursor.x, cursor.y) &&
          (!ctx->current_window || ctx->hovered_window_id == ctx->current_window->id))
        result.context_node = s_ui_graph_node_at(nodes, node_count, state, canvas, cursor);
    }
  }

  s_ui_render_quad(ctx, canvas, s_ui_graph_canvas_color(ctx), clip, 0);
  float grid = 32.0f * state->zoom;
  while (grid < 16.0f) grid *= 2.0f;
  float gx = canvas.x + fmodf(state->pan.x, grid);
  float gy = canvas.y + fmodf(state->pan.y, grid);
  gx += ceilf((clip.x - gx) / grid) * grid;
  gy += ceilf((clip.y - gy) / grid) * grid;
  rgba32 grid_color = ctx->theme.colors[LDK_UI_COLOR_SEPARATOR];
  for (float x = gx; x < clip.x + clip.w; x += grid)
    s_ui_render_quad(ctx, (LDKUIRect){x, clip.y, 1, clip.h}, grid_color, clip, 0);
  for (float y = gy; y < clip.y + clip.h; y += grid)
    s_ui_render_quad(ctx, (LDKUIRect){clip.x, y, clip.w, 1}, grid_color, clip, 0);
  for (u32 g = 0; g < state->group_count; ++g)
  {
    LDKUIGraphGroup *group = &state->groups[g];
    LDKUIRect rect;
    if (!s_ui_graph_group_rect(group, nodes, node_count, state, canvas, &rect)) continue;
    rgba32 color = ctx->theme.colors[LDK_UI_COLOR_FOCUS];
    s_ui_render_quad(ctx, rect, (color & 0xFFFFFF00u) | 0x20u, clip, 0);
    s_ui_render_border(ctx, rect, state->selected_group == group->id ? 2.0f : 1.0f, color, clip);
    float z = state->zoom;
    LDKUIRect header = {rect.x, rect.y, rect.w, 30*z};
    s_ui_render_quad(ctx, header, ctx->theme.colors[LDK_UI_COLOR_TITLE_BAR], clip, 0);
    if (z >= S_GRAPH_DETAIL_ZOOM)
    {
      LDKUIIcon chevron = s_ui_theme_icon(ctx, group->folded ?
          LDK_UI_THEME_ICON_TREE_NODE_COLLAPSED : LDK_UI_THEME_ICON_TREE_NODE_EXPANDED);
      LDKUIRect header_clip = s_ui_rect_intersect(&clip, &header);
      if (s_ui_icon_valid(chevron))
      {
        LDKUIRect icon_rect = {rect.x + (8.0f + (14.0f - chevron.size.w) * 0.5f) * z,
            rect.y + (30.0f - chevron.size.h) * 0.5f * z,
            chevron.size.w * z, chevron.size.h * z};
        s_ui_render_icon(ctx, chevron, icon_rect,
            s_ui_render_icon_color(ctx, chevron, LDK_UI_CONTROL_VISUAL_STATE_IDLE), header_clip);
      }
      else
      {
        s_ui_graph_text(ctx, group->folded ? ">" : "v",
            (LDKUIRect){rect.x + 8.0f*z, rect.y, 14.0f*z, 30.0f*z}, z, false, header_clip);
      }
      s_ui_graph_text(ctx, group->title,
          (LDKUIRect){rect.x + 28.0f*z, rect.y, rect.w - 36.0f*z, 30.0f*z}, z, false, header_clip);
      if (group->description && group->description[0])
        s_ui_graph_text(ctx, group->description,
            (LDKUIRect){rect.x + 8.0f*z, rect.y + 30.0f*z, rect.w - 16.0f*z, 30.0f*z}, z, false, clip);
    }
  }
  u32 region_depth = 0;
  for (u32 i = 0; i < node_count; ++i)
    if (nodes[i].region && nodes[i].region_depth > region_depth) region_depth = nodes[i].region_depth;
  for (u32 depth = 0; depth <= region_depth; ++depth)
    for (u32 i = 0; i < node_count; ++i)
    {
      LDKUIGraphNode *node = &nodes[i];
      if (!node->region || node->region_folded || node->region_depth != depth ||
          s_ui_graph_hidden(state, node)) continue;
      LDKUIRect rect = s_ui_graph_region_rect(node, state, canvas);
      rgba32 color = node->highlight ? node->highlight : ctx->theme.colors[LDK_UI_COLOR_FOCUS];
      s_ui_render_quad(ctx, rect, (color & 0xFFFFFF00u) | 0x18u, clip, 0);
      s_ui_render_border(ctx, rect, 1.0f, (color & 0xFFFFFF00u) | 0xA0u, clip);
    }
  for (u32 i = 0; i < link_count; ++i)
  {
    LDKUIPoint a, b;
    bool from_vertical = false, to_vertical = false;
    if (s_ui_graph_link_positions(nodes, node_count, &links[i], state, canvas,
        &a, &b, &from_vertical, &to_vertical))
      s_ui_graph_wire(ctx, a, b, state->zoom, state->selected_link == links[i].id ? 4.0f : 2.0f,
          links[i].color, clip,
          from_vertical, to_vertical);
  }
  LDKUIGraphPinRef hover = over ? s_ui_graph_pin_at(nodes, node_count, state, canvas, cursor) : (LDKUIGraphPinRef){0};
  bool compatible = state->interaction == LDK_UI_GRAPH_CONNECT &&
      s_ui_graph_connection(nodes, node_count, state, canvas, state->drag_pin,
          hover, links, link_count, can_connect, user, NULL);
  if (state->interaction == LDK_UI_GRAPH_CONNECT)
  {
    LDKUIPoint a, b = cursor;
    bool a_vertical = false;
    const LDKUIGraphPin *pin = s_ui_graph_pin_find(nodes, node_count,
        state->drag_pin, state, canvas, &a, &a_vertical);
    if (pin)
    {
      bool b_vertical = a_vertical;
      if (compatible)
      {
        s_ui_graph_pin_find(nodes, node_count, hover, state, canvas, &b, &b_vertical);
      }
      s_ui_graph_wire(ctx, pin->output ? a : b, pin->output ? b : a, state->zoom, 2.0f, pin->color, clip,
          pin->output ? a_vertical : b_vertical, pin->output ? b_vertical : a_vertical);
    }
  }
  for (u32 i = 0; i < node_count; ++i)
    if (!s_ui_graph_hidden(state, &nodes[i]))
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
#undef S_GRAPH_EXEC_LANE
#undef S_GRAPH_EXEC_FOOTER
#undef S_GRAPH_MIN_ZOOM
#undef S_GRAPH_DETAIL_ZOOM
