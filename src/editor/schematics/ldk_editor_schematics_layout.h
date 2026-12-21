/* Internal graph layout. Coordinates p/c mean primary flow / cross axis.
 * Positions and execution-pin presentation of arranged nodes may change;
 * selection, links and script data are untouched. */
#ifndef LDK_EDITOR_SCHEMATICS_LAYOUT_H
#define LDK_EDITOR_SCHEMATICS_LAYOUT_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <ldk_script.h>
#include <module/ldk_ui_graph.h>

/* Implementation header: include after LDKEditorSchematics and the
 * s_editor_schematics_allocate, s_editor_schematics_index and s_editor_schematics_pin_type
 * helpers are defined. The test target supplies a minimal graph fixture. */

#define S_SCHEMATICS_LAYOUT_NONE UINT32_MAX
#define S_SCHEMATICS_LAYOUT_GAP 24.0f
#define S_SCHEMATICS_LAYOUT_FLOW_GAP 36.0f
#define S_SCHEMATICS_LAYOUT_COMPONENT_GAP 64.0f
#define S_SCHEMATICS_LAYOUT_TREE_GAP 112.0f
#define S_SCHEMATICS_LAYOUT_BRANCH_GAP 64.0f

typedef struct SSchematicsLayoutNode
{
  bool active, anchor, done;
  u32 component, owner, order, incoming, rank, depth, priority;
  float p, c, dp, dc, row_c;
  float group_p, group_c, component_p, component_c;
  u32 exec_in, exec_parent, group_id, unit, tree;
  u32 first_child, next_sibling, parent_pin;
  float subtree_left, subtree_right, child_offset, fork_gap;
  bool rigid, sequence;
  float original_p, original_c;
  float group_left, group_start;

} SSchematicsLayoutNode;

typedef struct SSchematicsLayoutEdge
{
  u32 from, to, pin;
  bool execution;
} SSchematicsLayoutEdge;

/* Keep measurement and presentation refresh in agreement when changing
 * orientation, particularly for a Sequence with many execution outputs. */
static float s_editor_schematics_sequence_width(const LDKScriptNode *definition, bool vertical)
{
  u32 count = definition->sequence_count ? definition->sequence_count : 2u;
  return vertical ? fmaxf(320.0f, 40.0f * count) : 320.0f;
}

static u32 s_editor_schematics_layout_root(SSchematicsLayoutNode *nodes, u32 i)
{
  while (nodes[i].component != i)
  {
    nodes[i].component = nodes[nodes[i].component].component;
    i = nodes[i].component;
  }
  return i;
}

static bool s_editor_schematics_layout_overlap(float a, float da, float b, float db)
{
  return a < b + db + S_SCHEMATICS_LAYOUT_GAP &&
      b < a + da + S_SCHEMATICS_LAYOUT_GAP;
}

/* Build a deterministic spanning forest of execution edges. Shared nodes
 * belong to their first earlier execution parent; other links stay intact.
 * Back edges cannot introduce cycles in this layout-only forest. */
static void s_editor_schematics_layout_vertical(SSchematicsLayoutNode *nodes, u32 count,
    const SSchematicsLayoutEdge *edges, u32 edge_count, const u32 *order,
    u32 active_count, float origin_p, float origin_c)
{
  for (u32 k = 0; k < active_count; ++k)
  {
    SSchematicsLayoutNode *n = &nodes[order[k]];
    n->first_child = n->next_sibling = S_SCHEMATICS_LAYOUT_NONE;
    n->parent_pin = UINT32_MAX;
  }
  for (u32 e = 0; e < edge_count; ++e)
  {
    if (!edges[e].execution) continue;
    u32 a = nodes[edges[e].from].owner, b = nodes[edges[e].to].owner;
    if (nodes[a].order >= nodes[b].order) continue;
    SSchematicsLayoutNode *n = &nodes[b];
    if (n->exec_parent == S_SCHEMATICS_LAYOUT_NONE ||
        nodes[a].order < nodes[n->exec_parent].order ||
        (a == n->exec_parent && edges[e].pin < n->parent_pin))
    {
      n->exec_parent = a;
      n->parent_pin = edges[e].pin;
    }
  }
  for (u32 k = 0; k < active_count; ++k)
  {
    u32 i = order[k];
    SSchematicsLayoutNode *n = &nodes[i];
    if (!n->anchor) continue;
    n->group_left = n->c;
    n->subtree_left = -n->group_left;
    n->subtree_right = n->group_c - n->group_left;
    u32 parent = n->exec_parent;
    n->tree = parent == S_SCHEMATICS_LAYOUT_NONE ? i : nodes[parent].tree;
    if (parent == S_SCHEMATICS_LAYOUT_NONE) continue;
    u32 *at = &nodes[parent].first_child;
    while (*at != S_SCHEMATICS_LAYOUT_NONE &&
        (nodes[*at].parent_pin < n->parent_pin ||
         (nodes[*at].parent_pin == n->parent_pin && *at < i)))
      at = &nodes[*at].next_sibling;
    n->next_sibling = *at;
    *at = i;
  }

  /* Measure complete child envelopes bottom-up. Sibling envelopes never
   * interleave, even when their heights differ. A single child preserves
   * the existing execution-lane alignment. */
  for (u32 k = active_count; k > 0; --k)
  {
    SSchematicsLayoutNode *n = &nodes[order[k - 1u]];
    if (!n->anchor || n->first_child == S_SCHEMATICS_LAYOUT_NONE) continue;
    u32 first = n->first_child;
    if (nodes[first].next_sibling == S_SCHEMATICS_LAYOUT_NONE)
    {
      nodes[first].child_offset = 0.0f;
      n->subtree_left = fminf(n->subtree_left, nodes[first].subtree_left);
      n->subtree_right = fmaxf(n->subtree_right, nodes[first].subtree_right);
      continue;
    }
    float width = 0.0f;
    for (u32 j = first; j != S_SCHEMATICS_LAYOUT_NONE; j = nodes[j].next_sibling)
      width += nodes[j].subtree_right - nodes[j].subtree_left + S_SCHEMATICS_LAYOUT_BRANCH_GAP;
    width -= S_SCHEMATICS_LAYOUT_BRANCH_GAP;
    float left = (n->dc - width) * 0.5f;
    for (u32 j = first; j != S_SCHEMATICS_LAYOUT_NONE; j = nodes[j].next_sibling)
    {
      SSchematicsLayoutNode *child = &nodes[j];
      child->child_offset = left - child->subtree_left;
      /* Give wide forks more vertical room, equally for all siblings. */
      float distance = fabsf(child->child_offset + child->dc * 0.5f - n->dc * 0.5f);
      n->fork_gap = fmaxf(n->fork_gap, distance * 0.35f);
      n->subtree_left = fminf(n->subtree_left, left);
      left += child->subtree_right - child->subtree_left;
      n->subtree_right = fmaxf(n->subtree_right, left);
      left += S_SCHEMATICS_LAYOUT_BRANCH_GAP;
    }
  }

  /* Place independent trees side by side, with their own vertical origin.
   * Only dependencies inside a tree constrain its vertical spacing. */
  float next_tree = origin_c;
  for (u32 k = 0; k < active_count; ++k)
  {
    u32 i = order[k];
    SSchematicsLayoutNode *n = &nodes[i];
    if (!n->anchor) continue;
    u32 parent = n->exec_parent;
    if (parent == S_SCHEMATICS_LAYOUT_NONE)
    {
      n->child_offset = next_tree - n->subtree_left;
      next_tree += n->subtree_right - n->subtree_left + S_SCHEMATICS_LAYOUT_TREE_GAP;
    }
    else
      n->child_offset += nodes[parent].child_offset;
    float p = 0.0f;
    for (u32 e = 0; e < edge_count; ++e)
    {
      u32 a = nodes[edges[e].from].owner, b = nodes[edges[e].to].owner;
      if (b != i || nodes[a].tree != n->tree || nodes[a].order >= n->order) continue;
      p = fmaxf(p, nodes[a].group_start + nodes[a].group_p + S_SCHEMATICS_LAYOUT_FLOW_GAP);
    }
    if (parent != S_SCHEMATICS_LAYOUT_NONE)
      p = fmaxf(p, nodes[parent].group_start + nodes[parent].group_p +
          S_SCHEMATICS_LAYOUT_FLOW_GAP + nodes[parent].fork_gap);
    n->group_start = p;
  }
  for (u32 i = 0; i < count; ++i)
  {
    SSchematicsLayoutNode *n = &nodes[i];
    if (!n->active) continue;
    const SSchematicsLayoutNode *owner = &nodes[n->owner];
    n->p += origin_p + owner->group_start;
    n->c += owner->child_offset - owner->group_left;
  }
}

static bool s_editor_schematics_auto_layout(LDKEditorSchematics *graph, bool vertical)
{
  u32 count = graph->node_count;
  if (!count) return true;
  SSchematicsLayoutNode *nodes = s_editor_schematics_allocate(count, sizeof(*nodes));
  SSchematicsLayoutEdge *edges = s_editor_schematics_allocate(graph->link_count, sizeof(*edges));
  u32 *order = s_editor_schematics_allocate(count, sizeof(*order));
  bool ok = false;
  if (!nodes || !order || (graph->link_count && !edges)) goto cleanup;

  bool subset = false;
  if (graph->view.box_selection)
    for (u32 i = 0; i < count; ++i)
      subset |= graph->nodes[i].selected && graph->definitions[i].function_id == graph->active_function;
  float origin_p = INFINITY, origin_c = INFINITY;
  u32 active_count = 0, edge_count = 0;
  for (u32 i = 0; i < count; ++i)
  {
    SSchematicsLayoutNode *n = &nodes[i];
    const LDKUIGraphNode *view = &graph->nodes[i];
    n->active = graph->definitions[i].function_id == graph->active_function &&
        (!subset || view->selected);
    n->group_id = view->group_id;
    n->unit = i;
    n->sequence = graph->definitions[i].kind == LDK_SCRIPT_NODE_SEQUENCE;
    LDKUIGraphNode measured = *view;
    if (n->active)
    {
      measured.vertical_execution = vertical;
      if (n->sequence) measured.width = s_editor_schematics_sequence_width(&graph->definitions[i], vertical);
    }
    LDKUISize size = ldk_ui_graph_node_size(&measured);
    n->component = i;
    n->owner = S_SCHEMATICS_LAYOUT_NONE;
    n->order = S_SCHEMATICS_LAYOUT_NONE;
    n->exec_parent = S_SCHEMATICS_LAYOUT_NONE;
    n->tree = S_SCHEMATICS_LAYOUT_NONE;
    n->dp = vertical ? size.h : size.w;
    n->dc = vertical ? size.w : size.h;
    n->p = vertical ? view->position.y : view->position.x;
    n->c = vertical ? view->position.x : view->position.y;
    if (!isfinite(n->p) || !isfinite(n->c) || !isfinite(n->dp) ||
        !isfinite(n->dc) || n->dp <= 0.0f || n->dc <= 0.0f) goto cleanup;
    n->original_p = n->p;
    n->original_c = n->c;
    if (!n->active) continue;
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
  /* A complete presentation group is a rigid layout unit. Reserve its
   * unfolded bounds (including the graph widget's header and padding) even
   * when folded, so unfolding cannot collide with another arranged unit.
   * A partial box selection must never move its unselected members. */
  if (vertical)
    for (u32 i = 0; i < count; ++i)
    {
      SSchematicsLayoutNode *n = &nodes[i];
      if (!n->active || !n->group_id || n->unit != i) continue;
      bool complete = true;
      for (u32 j = 0; j < count; ++j)
        if (nodes[j].group_id == n->group_id && nodes[j].active != n->active)
          complete = false;
      if (!complete) continue;
      float min_p = INFINITY, min_c = INFINITY, max_p = -INFINITY, max_c = -INFINITY;
      for (u32 j = i; j < count; ++j)
      {
        SSchematicsLayoutNode *member = &nodes[j];
        if (member->group_id != n->group_id) continue;
        LDKUISize size = ldk_ui_graph_node_size(&graph->nodes[j]);
        min_p = fminf(min_p, member->p);
        min_c = fminf(min_c, member->c);
        max_p = fmaxf(max_p, member->p + size.h);
        max_c = fmaxf(max_c, member->c + size.w);
        member->unit = i;
        if (j != i) member->active = false;
      }
      n->rigid = true;
      n->anchor = true;
      n->p = n->original_p = min_p - 72.0f;
      n->c = n->original_c = min_c - 20.0f;
      n->dp = max_p - min_p + 92.0f;
      n->dc = fmaxf(240.0f, max_c - min_c + 40.0f);
    }
  for (u32 i = 0; i < count; ++i)
  {
    if (!nodes[i].active) continue;
    ++active_count;
    origin_p = fminf(origin_p, nodes[i].p);
    origin_c = fminf(origin_c, nodes[i].c);
  }
  for (u32 i = 0; i < graph->link_count; ++i)
  {
    const LDKUIGraphLink *link = &graph->links[i];
    u32 a = s_editor_schematics_index(graph, link->from.node);
    u32 b = s_editor_schematics_index(graph, link->to.node);
    if (a >= count || b >= count) continue;
    a = nodes[a].unit;
    b = nodes[b].unit;
    if (!nodes[a].active || !nodes[b].active || (a == b && nodes[a].rigid)) continue;
    LDKTypeRef type;
    bool execution = s_editor_schematics_pin_type(graph, link->from, true, &type) && type == LDK_FIELD_VOID;
    if (execution) nodes[a].anchor = nodes[b].anchor = true;
    edges[edge_count++] = (SSchematicsLayoutEdge){a, b, link->from.pin, execution};
    ++nodes[b].incoming;
    u32 ra = s_editor_schematics_layout_root(nodes, a);
    u32 rb = s_editor_schematics_layout_root(nodes, b);
    if (ra != rb) nodes[rb].component = ra;
  }
  for (u32 i = 0; i < count; ++i)
    if (nodes[i].active) nodes[i].component = s_editor_schematics_layout_root(nodes, i);

  /* Prefer execution branches in output-pin order, including Sequence's
   * numbered outputs. This is a layout priority, never an execution change.
   * The topological pass below still waits for data dependencies. */
  if (vertical)
  {
    u32 priority = 0;
    for (u32 e = 0; e < edge_count; ++e)
      if (edges[e].execution) ++nodes[edges[e].to].exec_in;
    for (u32 pass = 0; pass < 2u; ++pass)
      for (u32 i = 0; i < count; ++i)
      {
        if (!nodes[i].active || nodes[i].done || (pass == 0u && nodes[i].exec_in)) continue;
        u32 depth = 1u;
        order[0] = i;
        nodes[i].done = true;
        nodes[i].priority = priority++;
        while (depth)
        {
          u32 parent = order[depth - 1u], next = S_SCHEMATICS_LAYOUT_NONE, pin = UINT32_MAX;
          for (u32 e = 0; e < edge_count; ++e)
          {
            const SSchematicsLayoutEdge *edge = &edges[e];
            if (!edge->execution || edge->from != parent || nodes[edge->to].done) continue;
            if (next == S_SCHEMATICS_LAYOUT_NONE || edge->pin < pin ||
                (edge->pin == pin && edge->to < next))
            {
              next = edge->to;
              pin = edge->pin;
            }
          }
          if (next == S_SCHEMATICS_LAYOUT_NONE) { --depth; continue; }
          nodes[next].done = true;
          nodes[next].priority = priority++;
          order[depth++] = next;
        }
      }
    for (u32 i = 0; i < count; ++i)
    {
      nodes[i].done = false;
      nodes[i].exec_in = 0u;
    }
  }

  /* Stable topological order. Invalid/cyclic graphs remain arrangeable:
   * break cycles for layout purposes only, without modifying their links. */
  for (u32 k = 0; k < active_count; ++k)
  {
    u32 next = S_SCHEMATICS_LAYOUT_NONE;
    for (u32 i = 0; i < count; ++i)
      if (nodes[i].active && !nodes[i].done && !nodes[i].incoming &&
          (next == S_SCHEMATICS_LAYOUT_NONE || nodes[i].priority < nodes[next].priority))
      {
        next = i;
        if (!vertical) break;
      }
    if (next == S_SCHEMATICS_LAYOUT_NONE)
      for (u32 i = 0; i < count; ++i)
        if (nodes[i].active && !nodes[i].done) { next = i; break; }
    if (next == S_SCHEMATICS_LAYOUT_NONE) goto cleanup;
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
    SSchematicsLayoutNode *n = &nodes[i];
    if (!n->anchor)
      for (u32 e = 0; e < edge_count; ++e)
      {
        u32 b = edges[e].to;
        if (edges[e].from != i || nodes[b].order <= n->order ||
            nodes[b].owner == S_SCHEMATICS_LAYOUT_NONE) continue;
        u32 owner = nodes[b].owner;
        if (n->owner == S_SCHEMATICS_LAYOUT_NONE || nodes[owner].order < nodes[n->owner].order)
          n->owner = owner;
      }
    if (n->owner == S_SCHEMATICS_LAYOUT_NONE)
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
    SSchematicsLayoutNode *anchor = &nodes[i];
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
        SSchematicsLayoutNode *n = &nodes[order[t]];
        if (n->owner != i || n->depth != d - 1u) continue;
        n->p = p;
        n->c = c;
        c += n->dc + S_SCHEMATICS_LAYOUT_GAP;
        row_p = fmaxf(row_p, n->dp);
      }
      if (row_p == 0.0f) continue;
      c -= S_SCHEMATICS_LAYOUT_GAP;
      anchor->group_c = fmaxf(anchor->group_c, c);
      for (u32 j = 0; j < count; ++j)
        if (nodes[j].active && nodes[j].owner == i && nodes[j].depth == d - 1u)
          nodes[j].row_c = c;
      p += row_p + S_SCHEMATICS_LAYOUT_FLOW_GAP;
    }
    anchor->group_p = p - S_SCHEMATICS_LAYOUT_FLOW_GAP;
    for (u32 j = 0; j < count; ++j)
      if (nodes[j].active && nodes[j].owner == i)
        nodes[j].c += (anchor->group_c - nodes[j].row_c) * 0.5f;
  }

  if (vertical)
    s_editor_schematics_layout_vertical(nodes, count, edges, edge_count, order,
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
          SSchematicsLayoutNode *n = &nodes[order[k]];
          if (n->component != root || !n->anchor || n->rank != rank) continue;
          band_c += n->group_c + S_SCHEMATICS_LAYOUT_GAP;
          band_p = fmaxf(band_p, n->group_p);
        }
        if (band_p == 0.0f) continue;
        band_c -= S_SCHEMATICS_LAYOUT_GAP;
        component_c = fmaxf(component_c, band_c);
        float c = 0.0f;
        for (u32 k = 0; k < active_count; ++k)
        {
          u32 i = order[k];
          SSchematicsLayoutNode *n = &nodes[i];
          if (n->component != root || !n->anchor || n->rank != rank) continue;
          for (u32 j = 0; j < count; ++j)
            if (nodes[j].active && nodes[j].owner == i)
            {
              nodes[j].p += p;
              nodes[j].c += c;
              nodes[j].row_c = band_c;
            }
          c += n->group_c + S_SCHEMATICS_LAYOUT_GAP;
        }
        p += band_p + S_SCHEMATICS_LAYOUT_FLOW_GAP;
      }
      nodes[root].component_p = p - S_SCHEMATICS_LAYOUT_FLOW_GAP;
      nodes[root].component_c = component_c;
      for (u32 j = 0; j < count; ++j)
        if (nodes[j].active && nodes[j].component == root)
          nodes[j].c += (component_c - nodes[j].row_c) * 0.5f;
    }
    float shelf_p = 0.0f, shelf_c = 0.0f, shelf_height = 0.0f;
    float shelf_limit = 1200.0f;
    for (u32 root = 0; root < count; ++root)
    {
      SSchematicsLayoutNode *n = &nodes[root];
      if (!n->active || n->component != root) continue;
      if (shelf_c > 0.0f && shelf_c + n->component_c > shelf_limit)
      {
        shelf_p += shelf_height + S_SCHEMATICS_LAYOUT_COMPONENT_GAP;
        shelf_c = shelf_height = 0.0f;
      }
      for (u32 j = 0; j < count; ++j)
        if (nodes[j].active && nodes[j].component == root)
        {
          nodes[j].p += shelf_p + origin_p;
          nodes[j].c += shelf_c + origin_c;
        }
      shelf_c += n->component_c + S_SCHEMATICS_LAYOUT_COMPONENT_GAP;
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
          if (graph->definitions[j].function_id != graph->active_function ||
              nodes[j].active || nodes[j].unit != j) continue;
          if (s_editor_schematics_layout_overlap(nodes[i].p, nodes[i].dp, nodes[j].p, nodes[j].dp) &&
              s_editor_schematics_layout_overlap(nodes[i].c + shift, nodes[i].dc, nodes[j].c, nodes[j].dc))
          {
            collision = true;
            next = fmaxf(next, nodes[j].c + nodes[j].dc + S_SCHEMATICS_LAYOUT_GAP + 1.0f - nodes[i].c);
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
  /* Check all member translations before committing any position. */
  for (u32 i = 0; i < count; ++i)
  {
    const SSchematicsLayoutNode *unit = &nodes[nodes[i].unit];
    if (!unit->active || !unit->rigid) continue;
    float x = graph->nodes[i].position.x + (unit->c + shift - unit->original_c);
    float y = graph->nodes[i].position.y + (unit->p - unit->original_p);
    if (!isfinite(x) || !isfinite(y)) goto cleanup;
  }
  for (u32 i = 0; i < count; ++i)
  {
    const SSchematicsLayoutNode *unit = &nodes[nodes[i].unit];
    if (!unit->active) continue;
    LDKUIPoint position;
    if (unit->rigid)
    {
      position = (LDKUIPoint){graph->nodes[i].position.x + (unit->c + shift - unit->original_c),
          graph->nodes[i].position.y + (unit->p - unit->original_p)};
    }
    else
    {
      position = vertical ? (LDKUIPoint){unit->c + shift, unit->p} :
          (LDKUIPoint){unit->p, unit->c + shift};
      if (graph->nodes[i].vertical_execution != vertical) graph->dirty = true;
      graph->nodes[i].vertical_execution = vertical;
      if (unit->sequence) graph->nodes[i].width = s_editor_schematics_sequence_width(&graph->definitions[i], vertical);
    }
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

#undef S_SCHEMATICS_LAYOUT_NONE
#undef S_SCHEMATICS_LAYOUT_GAP
#undef S_SCHEMATICS_LAYOUT_FLOW_GAP
#undef S_SCHEMATICS_LAYOUT_COMPONENT_GAP
#undef S_SCHEMATICS_LAYOUT_TREE_GAP
#undef S_SCHEMATICS_LAYOUT_BRANCH_GAP
#endif
