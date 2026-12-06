/* Internal graph layout. Coordinates p/c mean primary flow / cross axis.
 * Only positions are changed; selection, links and script data are untouched. */
#ifndef LDK_EDITOR_GRAPH_LAYOUT_H
#define LDK_EDITOR_GRAPH_LAYOUT_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <ldk_script.h>
#include <module/ldk_ui_graph.h>

/* Implementation header: include after LDKEditorGraphDemo and the
 * s_editor_graph_allocate, s_editor_graph_index and s_editor_graph_pin_type
 * helpers are defined. The test target supplies a minimal graph fixture. */

#define S_GRAPH_LAYOUT_NONE UINT32_MAX
#define S_GRAPH_LAYOUT_GAP 24.0f
#define S_GRAPH_LAYOUT_FLOW_GAP 36.0f
#define S_GRAPH_LAYOUT_COMPONENT_GAP 64.0f

typedef struct SGraphLayoutNode
{
  bool active, anchor, done;
  u32 component, owner, order, incoming, rank, depth;
  float p, c, dp, dc, row_c;
  float group_p, group_c, component_p, component_c;
  u32 column, exec_in, exec_out, exec_parent;
  float group_left, group_start;
  float column_left, column_right, column_c, column_end;
} SGraphLayoutNode;

typedef struct SGraphLayoutEdge
{
  u32 from, to;
  bool execution;
} SGraphLayoutEdge;

static u32 s_editor_graph_layout_root(SGraphLayoutNode *nodes, u32 i)
{
  while (nodes[i].component != i)
  {
    nodes[i].component = nodes[nodes[i].component].component;
    i = nodes[i].component;
  }
  return i;
}

static bool s_editor_graph_layout_overlap(float a, float da, float b, float db)
{
  return a < b + db + S_GRAPH_LAYOUT_GAP &&
      b < a + da + S_GRAPH_LAYOUT_GAP;
}

/* Vertical layout uses maximal linear execution chains as columns, not
 * topological bands. Only execution links can continue a column; a fork,
 * join, or independent entry starts a new one. Reserve the entire column's
 * data-row envelope before placing any nodes, so different node widths and
 * dependency rows cannot shift the execution nodes away from their fixed X. */
static void s_editor_graph_layout_vertical(SGraphLayoutNode *nodes, u32 count,
    const SGraphLayoutEdge *edges, u32 edge_count, const u32 *order,
    u32 active_count, float origin_p, float origin_c)
{
  for (u32 e = 0; e < edge_count; ++e)
  {
    if (!edges[e].execution) continue;
    u32 a = edges[e].from, b = edges[e].to;
    ++nodes[a].exec_out;
    ++nodes[b].exec_in;
    nodes[b].exec_parent = a;
  }

  /* Assign columns in stable topological order. Back edges in an invalid
   * cyclic graph do not join a column that has not been assigned yet. */
  for (u32 k = 0; k < active_count; ++k)
  {
    u32 i = order[k];
    SGraphLayoutNode *n = &nodes[i];
    if (!n->anchor) continue;
    n->column = i;
    if (n->exec_in == 1u)
    {
      SGraphLayoutNode *parent = &nodes[n->exec_parent];
      if (parent->exec_out == 1u && parent->order < n->order)
        n->column = parent->column;
    }
    n->group_left = n->c;
    SGraphLayoutNode *column = &nodes[n->column];
    column->column_left = fmaxf(column->column_left, n->group_left);
    column->column_right = fmaxf(column->column_right, n->group_c - n->group_left);
  }

  /* Pack the reserved column envelopes side by side, without wrapping
   * independent execution blocks onto another shelf. */
  float c = 0.0f;
  for (u32 k = 0; k < active_count; ++k)
  {
    u32 i = order[k];
    SGraphLayoutNode *n = &nodes[i];
    if (!n->anchor || n->column != i) continue;
    n->column_c = c + n->column_left;
    c += n->column_left + n->column_right + S_GRAPH_LAYOUT_GAP;
  }

  /* Advance each column independently. Execution links and dependencies
   * between groups impose a minimum Y, but never change the column's X. */
  for (u32 k = 0; k < active_count; ++k)
  {
    u32 i = order[k];
    SGraphLayoutNode *n = &nodes[i];
    if (!n->anchor) continue;
    SGraphLayoutNode *column = &nodes[n->column];
    float p = column->column_end;
    for (u32 e = 0; e < edge_count; ++e)
    {
      u32 a = nodes[edges[e].from].owner;
      u32 b = nodes[edges[e].to].owner;
      if (b == i && a != b && nodes[a].order < n->order)
        p = fmaxf(p, nodes[a].group_start + nodes[a].group_p + S_GRAPH_LAYOUT_FLOW_GAP);
    }
    n->group_start = p;
    column->column_end = p + n->group_p + S_GRAPH_LAYOUT_FLOW_GAP;
  }

  for (u32 i = 0; i < count; ++i)
  {
    SGraphLayoutNode *n = &nodes[i];
    if (!n->active) continue;
    const SGraphLayoutNode *owner = &nodes[n->owner];
    const SGraphLayoutNode *column = &nodes[owner->column];
    n->p += origin_p + owner->group_start;
    n->c = origin_c + column->column_c + (n->c - owner->group_left);
  }
}

static bool s_editor_graph_auto_layout(LDKEditorGraphDemo *graph, bool vertical)
{
  u32 count = graph->node_count;
  if (!count) return true;
  SGraphLayoutNode *nodes = s_editor_graph_allocate(count, sizeof(*nodes));
  SGraphLayoutEdge *edges = s_editor_graph_allocate(graph->link_count, sizeof(*edges));
  u32 *order = s_editor_graph_allocate(count, sizeof(*order));
  bool ok = false;
  if (!nodes || !order || (graph->link_count && !edges)) goto cleanup;

  bool subset = false;
  if (graph->view.box_selection)
    for (u32 i = 0; i < count; ++i)
      subset |= graph->nodes[i].selected;
  float origin_p = INFINITY, origin_c = INFINITY;
  u32 active_count = 0, edge_count = 0;
  for (u32 i = 0; i < count; ++i)
  {
    SGraphLayoutNode *n = &nodes[i];
    const LDKUIGraphNode *view = &graph->nodes[i];
    LDKUISize size = ldk_ui_graph_node_size(view);
    n->component = i;
    n->owner = S_GRAPH_LAYOUT_NONE;
    n->order = S_GRAPH_LAYOUT_NONE;
    n->active = !subset || view->selected;
    n->dp = vertical ? size.h : size.w;
    n->dc = vertical ? size.w : size.h;
    n->p = vertical ? view->position.y : view->position.x;
    n->c = vertical ? view->position.x : view->position.y;
    if (!isfinite(n->p) || !isfinite(n->c) || !isfinite(n->dp) ||
        !isfinite(n->dc) || n->dp <= 0.0f || n->dc <= 0.0f) goto cleanup;
    if (!n->active) continue;
    ++active_count;
    origin_p = fminf(origin_p, n->p);
    origin_c = fminf(origin_c, n->c);
    for (u32 p = 0; p < view->pin_count; ++p)
    {
      LDKTypeRef type;
      if (ldk_script_node_pin_type(&graph->definitions[i], view->pins[p].id,
              view->pins[p].output, &type) && type == LDK_FIELD_VOID)
      {
        n->anchor = true;
        break;
      }
    }
  }
  for (u32 i = 0; i < graph->link_count; ++i)
  {
    const LDKUIGraphLink *link = &graph->links[i];
    u32 a = s_editor_graph_index(graph, link->from.node);
    u32 b = s_editor_graph_index(graph, link->to.node);
    if (a >= count || b >= count || !nodes[a].active || !nodes[b].active) continue;
    LDKTypeRef type;
    bool execution = s_editor_graph_pin_type(graph, link->from, true, &type) && type == LDK_FIELD_VOID;
    if (execution) nodes[a].anchor = nodes[b].anchor = true;
    edges[edge_count++] = (SGraphLayoutEdge){a, b, execution};
    ++nodes[b].incoming;
    u32 ra = s_editor_graph_layout_root(nodes, a);
    u32 rb = s_editor_graph_layout_root(nodes, b);
    if (ra != rb) nodes[rb].component = ra;
  }
  for (u32 i = 0; i < count; ++i)
    if (nodes[i].active) nodes[i].component = s_editor_graph_layout_root(nodes, i);

  /* Stable topological order. Invalid/cyclic graphs remain arrangeable:
   * break cycles for layout purposes only, without modifying their links. */
  for (u32 k = 0; k < active_count; ++k)
  {
    u32 next = S_GRAPH_LAYOUT_NONE;
    for (u32 i = 0; i < count; ++i)
      if (nodes[i].active && !nodes[i].done && !nodes[i].incoming)
      {
        next = i;
        break;
      }
    if (next == S_GRAPH_LAYOUT_NONE)
      for (u32 i = 0; i < count; ++i)
        if (nodes[i].active && !nodes[i].done) { next = i; break; }
    if (next == S_GRAPH_LAYOUT_NONE) goto cleanup;
    order[k] = next;
    nodes[next].order = k;
    nodes[next].done = true;
    for (u32 e = 0; e < edge_count; ++e)
      if (edges[e].from == next && nodes[edges[e].to].incoming)
        --nodes[edges[e].to].incoming;
  }

  /* Assign data-only nodes to their earliest downstream execution consumer.
   * Shared producers are placed once. Data-only sinks act as anchors too. */
  for (u32 k = active_count; k > 0; --k)
  {
    u32 i = order[k - 1u];
    SGraphLayoutNode *n = &nodes[i];
    if (!n->anchor)
      for (u32 e = 0; e < edge_count; ++e)
      {
        u32 b = edges[e].to;
        if (edges[e].from != i || nodes[b].order <= n->order ||
            nodes[b].owner == S_GRAPH_LAYOUT_NONE) continue;
        u32 owner = nodes[b].owner;
        if (n->owner == S_GRAPH_LAYOUT_NONE || nodes[owner].order < nodes[n->owner].order)
          n->owner = owner;
      }
    if (n->owner == S_GRAPH_LAYOUT_NONE)
    {
      n->anchor = true;
      n->owner = i;
    }
    if (!n->anchor)
      for (u32 e = 0; e < edge_count; ++e)
      {
        u32 b = edges[e].to;
        if (edges[e].from == i && nodes[b].order > n->order &&
            nodes[b].owner == n->owner && n->depth <= nodes[b].depth)
          n->depth = nodes[b].depth + 1u;
      }
  }

  /* Execution bands follow execution edges and cross-group data dependencies. */
  for (u32 k = 0; k < active_count; ++k)
  {
    u32 i = order[k];
    if (!nodes[i].anchor) continue;
    for (u32 e = 0; e < edge_count; ++e)
    {
      u32 a = nodes[edges[e].from].owner;
      u32 b = nodes[edges[e].to].owner;
      if (b == i && a != b && nodes[a].order < nodes[b].order &&
          nodes[i].rank <= nodes[a].rank)
        nodes[i].rank = nodes[a].rank + 1u;
    }
  }

  /* Local rows of data producers precede their consumer, aligned to its center.
   * Use measured node dimensions, rather than a fixed grid. */
  for (u32 k = 0; k < active_count; ++k)
  {
    u32 i = order[k];
    SGraphLayoutNode *anchor = &nodes[i];
    if (!anchor->anchor) continue;
    u32 depth = 0;
    for (u32 j = 0; j < count; ++j)
      if (nodes[j].active && nodes[j].owner == i && nodes[j].depth > depth)
        depth = nodes[j].depth;
    float p = 0.0f;
    for (u32 d = depth + 1u; d > 0; --d)
    {
      float c = 0.0f, row_p = 0.0f;
      for (u32 t = 0; t < active_count; ++t)
      {
        SGraphLayoutNode *n = &nodes[order[t]];
        if (n->owner != i || n->depth != d - 1u) continue;
        n->p = p;
        n->c = c;
        c += n->dc + S_GRAPH_LAYOUT_GAP;
        row_p = fmaxf(row_p, n->dp);
      }
      if (row_p == 0.0f) continue;
      c -= S_GRAPH_LAYOUT_GAP;
      anchor->group_c = fmaxf(anchor->group_c, c);
      for (u32 j = 0; j < count; ++j)
        if (nodes[j].active && nodes[j].owner == i && nodes[j].depth == d - 1u)
          nodes[j].row_c = c;
      p += row_p + S_GRAPH_LAYOUT_FLOW_GAP;
    }
    anchor->group_p = p - S_GRAPH_LAYOUT_FLOW_GAP;
    for (u32 j = 0; j < count; ++j)
      if (nodes[j].active && nodes[j].owner == i)
        nodes[j].c += (anchor->group_c - nodes[j].row_c) * 0.5f;
  }

  if (vertical)
    s_editor_graph_layout_vertical(nodes, count, edges, edge_count, order,
        active_count, origin_p, origin_c);
  else
  {
    /* A single chain stays centered; parallel branches share a band. Separate
     * connected components are packed into shelves to avoid unbounded width. */
    for (u32 root = 0; root < count; ++root)
    {
      if (!nodes[root].active || nodes[root].component != root) continue;
      u32 max_rank = 0;
      for (u32 i = 0; i < count; ++i)
        if (nodes[i].active && nodes[i].component == root && nodes[i].anchor && nodes[i].rank > max_rank)
          max_rank = nodes[i].rank;
      float p = 0.0f, component_c = 0.0f;
      for (u32 rank = 0; rank <= max_rank; ++rank)
      {
        float band_c = 0.0f, band_p = 0.0f;
        for (u32 k = 0; k < active_count; ++k)
        {
          SGraphLayoutNode *n = &nodes[order[k]];
          if (n->component != root || !n->anchor || n->rank != rank) continue;
          band_c += n->group_c + S_GRAPH_LAYOUT_GAP;
          band_p = fmaxf(band_p, n->group_p);
        }
        if (band_p == 0.0f) continue;
        band_c -= S_GRAPH_LAYOUT_GAP;
        component_c = fmaxf(component_c, band_c);
        float c = 0.0f;
        for (u32 k = 0; k < active_count; ++k)
        {
          u32 i = order[k];
          SGraphLayoutNode *n = &nodes[i];
          if (n->component != root || !n->anchor || n->rank != rank) continue;
          for (u32 j = 0; j < count; ++j)
            if (nodes[j].active && nodes[j].owner == i)
            {
              nodes[j].p += p;
              nodes[j].c += c;
              nodes[j].row_c = band_c;
            }
          c += n->group_c + S_GRAPH_LAYOUT_GAP;
        }
        p += band_p + S_GRAPH_LAYOUT_FLOW_GAP;
      }
      nodes[root].component_p = p - S_GRAPH_LAYOUT_FLOW_GAP;
      nodes[root].component_c = component_c;
      for (u32 j = 0; j < count; ++j)
        if (nodes[j].active && nodes[j].component == root)
          nodes[j].c += (component_c - nodes[j].row_c) * 0.5f;
    }
    float shelf_p = 0.0f, shelf_c = 0.0f, shelf_height = 0.0f;
    float shelf_limit = 1200.0f;
    for (u32 root = 0; root < count; ++root)
    {
      SGraphLayoutNode *n = &nodes[root];
      if (!n->active || n->component != root) continue;
      if (shelf_c > 0.0f && shelf_c + n->component_c > shelf_limit)
      {
        shelf_p += shelf_height + S_GRAPH_LAYOUT_COMPONENT_GAP;
        shelf_c = shelf_height = 0.0f;
      }
      for (u32 j = 0; j < count; ++j)
        if (nodes[j].active && nodes[j].component == root)
        {
          nodes[j].p += shelf_p + origin_p;
          nodes[j].c += shelf_c + origin_c;
        }
      shelf_c += n->component_c + S_GRAPH_LAYOUT_COMPONENT_GAP;
      shelf_height = fmaxf(shelf_height, n->component_p);
    }
  }

  /* Partial layout never moves an unselected node. If the arranged group
   * would collide with one, translate the group along the cross axis. Each
   * correction passes at least one obstacle, and positions commit atomically. */
  float shift = 0.0f;
  if (subset)
  {
    for (;;)
    {
      float next = shift;
      bool collision = false;
      for (u32 i = 0; i < count; ++i)
      {
        if (!nodes[i].active) continue;
        for (u32 j = 0; j < count; ++j)
        {
          if (nodes[j].active) continue;
          if (s_editor_graph_layout_overlap(nodes[i].p, nodes[i].dp, nodes[j].p, nodes[j].dp) &&
              s_editor_graph_layout_overlap(nodes[i].c + shift, nodes[i].dc, nodes[j].c, nodes[j].dc))
          {
            collision = true;
            next = fmaxf(next, nodes[j].c + nodes[j].dc + S_GRAPH_LAYOUT_GAP + 1.0f - nodes[i].c);
          }
        }
      }
      if (!collision) break;
      if (!isfinite(next) || next <= shift) goto cleanup;
      shift = next;
    }
  }
  for (u32 i = 0; i < count; ++i)
    if (nodes[i].active && (!isfinite(nodes[i].p) || !isfinite(nodes[i].c + shift))) goto cleanup;
  for (u32 i = 0; i < count; ++i)
  {
    if (!nodes[i].active) continue;
    LDKUIPoint position = vertical ? (LDKUIPoint){nodes[i].c + shift, nodes[i].p} :
        (LDKUIPoint){nodes[i].p, nodes[i].c + shift};
    if (graph->nodes[i].position.x != position.x || graph->nodes[i].position.y != position.y)
    {
      graph->nodes[i].position = position;
      graph->dirty = true;
    }
  }
  ok = true;
cleanup:
  free(nodes);
  free(edges);
  free(order);
  return ok;
}

#undef S_GRAPH_LAYOUT_NONE
#undef S_GRAPH_LAYOUT_GAP
#undef S_GRAPH_LAYOUT_FLOW_GAP
#undef S_GRAPH_LAYOUT_COMPONENT_GAP
#endif
