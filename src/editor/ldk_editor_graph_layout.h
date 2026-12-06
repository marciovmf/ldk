#ifndef LDK_EDITOR_GRAPH_LAYOUT_H
#define LDK_EDITOR_GRAPH_LAYOUT_H

#include <module/ldk_ui_graph.h>
#include <math.h>
#include <stdlib.h>

/* The layout only needs geometry and edge endpoints. The editor resolves
 * execution pins using the script's types before invoking it. */
typedef struct LDKEditorGraphLayoutNode
{
  LDKUISize size;
  LDKUIPoint position;
  bool execution;
} LDKEditorGraphLayoutNode;

typedef struct LDKEditorGraphLayoutEdge
{
  u32 from, to;
  bool execution;
  u32 priority; /* Higher values are visited first among ready successors. */
} LDKEditorGraphLayoutEdge;

typedef struct LDKEditorGraphLayoutState
{
  u32 first_in, first_out, indegree, layer;
  bool placed, selected, ordered;
} LDKEditorGraphLayoutState;

typedef struct LDKEditorGraphLayoutLink
{
  u32 next_in, next_out;
} LDKEditorGraphLayoutLink;

#define S_GRAPH_LAYOUT_MARGIN 24.0f
#define S_GRAPH_LAYOUT_HORIZONTAL_GAP 36.0f
#define S_GRAPH_LAYOUT_VERTICAL_GAP 44.0f
#define S_GRAPH_LAYOUT_EXEC_GAP 60.0f
#define S_GRAPH_LAYOUT_ROW_WIDTH 1600.0f

/* Place unplaced data dependencies in rows above their first consumer.
 * Passing count as consumer gathers all remaining, disconnected data nodes.
 * The explicit stack avoids recursion even for very deep graphs. */
static void s_graph_layout_data(LDKEditorGraphLayoutNode *nodes, u32 count,
    const LDKEditorGraphLayoutEdge *edges, const LDKEditorGraphLayoutLink *links,
    LDKEditorGraphLayoutState *state, const u32 *order, u32 *stack, u32 consumer,
    float *y)
{
  u32 pending = 0;
  if (consumer < count)
  {
    for (u32 e = state[consumer].first_in; e != UINT32_MAX; e = links[e].next_in)
    {
      u32 from = edges[e].from;
      if (!edges[e].execution && !nodes[from].execution && !state[from].placed &&
          !state[from].selected)
      {
        state[from].selected = true;
        stack[pending++] = from;
      }
    }
  }
  else
  {
    for (u32 i = 0; i < count; ++i)
      if (!state[i].placed)
      {
        state[i].selected = true;
        stack[pending++] = i;
      }
  }
  if (!pending) return;

  while (pending)
  {
    u32 node = stack[--pending];
    for (u32 e = state[node].first_in; e != UINT32_MAX; e = links[e].next_in)
    {
      u32 from = edges[e].from;
      if (!edges[e].execution && !nodes[from].execution && !state[from].placed &&
          !state[from].selected)
      {
        state[from].selected = true;
        stack[pending++] = from;
      }
    }
  }

  /* Upstream pure nodes form earlier rows. A shared node is placed once.
   * For invalid cyclic graphs the topological order has a stable fallback;
   * each node is still placed exactly once without overlap. */
  u32 last_layer = 0;
  /* Rank backwards from the consumer so its direct inputs share the
   * closest row, even when their upstream dependency depths differ. */
  for (u32 i = count; i > 0; )
  {
    u32 node = order[--i];
    if (!state[node].selected) continue;
    u32 layer = 0;
    for (u32 e = state[node].first_out; e != UINT32_MAX; e = links[e].next_out)
    {
      u32 to = edges[e].to;
      if (!edges[e].execution && state[to].selected && state[to].layer >= layer)
        layer = state[to].layer + 1u;
    }
    state[node].layer = layer;
    if (layer > last_layer) last_layer = layer;
  }

  for (u32 remaining = last_layer + 1u; remaining > 0; )
  {
    u32 layer = --remaining;
    float x = S_GRAPH_LAYOUT_MARGIN, height = 0.0f;
    for (u32 i = 0; i < count; ++i)
    {
      u32 node = order[i];
      if (!state[node].selected || state[node].layer != layer) continue;
      LDKUISize size = nodes[node].size;
      if (x > S_GRAPH_LAYOUT_MARGIN &&
          x + size.w > S_GRAPH_LAYOUT_MARGIN + S_GRAPH_LAYOUT_ROW_WIDTH)
      {
        *y += height + S_GRAPH_LAYOUT_VERTICAL_GAP;
        x = S_GRAPH_LAYOUT_MARGIN;
        height = 0.0f;
      }
      nodes[node].position = (LDKUIPoint){x, *y};
      x += size.w + S_GRAPH_LAYOUT_HORIZONTAL_GAP;
      if (size.h > height) height = size.h;
      state[node].placed = true;
      state[node].selected = false;
      state[node].layer = 0;
    }
    if (height > 0.0f) *y += height + S_GRAPH_LAYOUT_VERTICAL_GAP;
  }
}

/* Stable topological ordering includes data dependencies so an effectful
 * producer is not moved after its consumer. Execution nodes occupy a
 * single vertical spine; independent entry points follow each other.
 * Data-only nodes are postponed until their first consumer is placed. */
static bool s_editor_graph_layout(LDKEditorGraphLayoutNode *nodes, u32 count,
    const LDKEditorGraphLayoutEdge *edges, u32 edge_count)
{
  if (!count) return edge_count == 0;
  if (!nodes || (edge_count && !edges) || count == UINT32_MAX ||
      edge_count == UINT32_MAX) return false;
  for (u32 i = 0; i < count; ++i)
    if (!isfinite(nodes[i].size.w) || !isfinite(nodes[i].size.h) ||
        nodes[i].size.w <= 0.0f || nodes[i].size.h <= 0.0f) return false;
  for (u32 e = 0; e < edge_count; ++e)
    if (edges[e].from >= count || edges[e].to >= count || edges[e].priority > 2u) return false;

  LDKEditorGraphLayoutState *state = calloc(count, sizeof(*state));
  LDKEditorGraphLayoutLink *links = edge_count ? calloc(edge_count, sizeof(*links)) : NULL;
  u32 *order = calloc(count, sizeof(*order));
  u32 *ready = calloc(count, sizeof(*ready));
  u32 *stack = calloc(count, sizeof(*stack));
  bool ok = state && (!edge_count || links) && order && ready && stack;
  if (!ok) goto cleanup;
  for (u32 i = 0; i < count; ++i)
    state[i].first_in = state[i].first_out = UINT32_MAX;
  /* Reverse insertion preserves the original edge order in adjacency lists. */
  for (u32 e = edge_count; e > 0; )
  {
    --e;
    u32 from = edges[e].from, to = edges[e].to;
    links[e].next_in = state[to].first_in;
    links[e].next_out = state[from].first_out;
    state[to].first_in = state[from].first_out = e;
    ++state[to].indegree;
  }

  /* Process ready pure dependencies before effects. Prefer newly-ready
   * execution successors over unrelated entry points. */
  u32 pure_count = 0, exec_count = 0, ordered = 0;
  for (u32 i = count; i > 0; )
  {
    --i;
    if (state[i].indegree) continue;
    if (nodes[i].execution) ready[exec_count++] = i;
    else stack[pure_count++] = i;
  }
  while (pure_count || exec_count)
  {
    u32 node = pure_count ? stack[--pure_count] : ready[--exec_count];
    state[node].ordered = true;
    order[ordered++] = node;
    /* Push lower-priority successors first: the ready lists are LIFO.
     * This keeps Body before Completed and True before False when possible. */
    for (u32 priority = 0; priority <= 2u; ++priority)
      for (u32 e = state[node].first_out; e != UINT32_MAX; e = links[e].next_out)
      {
        if (edges[e].priority != priority) continue;
        u32 to = edges[e].to;
        if (--state[to].indegree) continue;
        if (nodes[to].execution) ready[exec_count++] = to;
        else stack[pure_count++] = to;
      }
  }
  /* An unfinished graph can contain cycles. Keep layout usable without
   * changing or deleting any of its links. */
  for (u32 i = 0; i < count; ++i)
    if (!state[i].ordered) order[ordered++] = i;

  float y = S_GRAPH_LAYOUT_MARGIN;
  for (u32 i = 0; i < ordered; ++i)
  {
    u32 node = order[i];
    if (!nodes[node].execution) continue;
    s_graph_layout_data(nodes, count, edges, links, state, order, stack, node, &y);
    nodes[node].position = (LDKUIPoint){S_GRAPH_LAYOUT_MARGIN, y};
    state[node].placed = true;
    y += nodes[node].size.h + S_GRAPH_LAYOUT_EXEC_GAP;
  }
  s_graph_layout_data(nodes, count, edges, links, state, order, stack, count, &y);

cleanup:
  free(stack);
  free(ready);
  free(order);
  free(links);
  free(state);
  return ok;
}

#endif
