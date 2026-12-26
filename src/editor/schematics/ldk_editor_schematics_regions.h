/* Editor-only region geometry. Semantic ownership comes from existing execution
 * edges; neither the compiler nor the serialized graph needs region records. */
#ifndef LDK_EDITOR_SCHEMATICS_REGIONS_H
#define LDK_EDITOR_SCHEMATICS_REGIONS_H

#define S_REGION_PAD 24.0f
#define S_REGION_FOOT 40.0f

static u32 s_regions_index(const LDKUIGraphNode *nodes, u32 count, u32 id)
{
  for (u32 i = 0; id && i < count; ++i)
    if (nodes[i].id == id) return i;
  return count;
}

static bool s_regions_scope(LDKScriptNodeKind kind)
{
  return kind == LDK_SCRIPT_NODE_BRANCH || kind == LDK_SCRIPT_NODE_FOR_RANGE ||
      kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY || kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT ||
      kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH ||
      (kind >= LDK_SCRIPT_NODE_UI_WINDOW && kind < LDK_SCRIPT_NODE_UI_COMBO);
}

static bool s_regions_exec(const LDKUIGraphNode *node, u32 pin)
{
  for (u32 i = 0; i < node->pin_count; ++i)
    if (node->pins[i].id == pin && node->pins[i].output) return node->pins[i].execution;
  return false;
}

static bool s_regions_has_exec(const LDKUIGraphNode *node)
{
  for (u32 i = 0; i < node->pin_count; ++i)
    if (node->pins[i].execution) return true;
  return false;
}

/* Reachability from a particular output, never crossing the owner again.
 * Completion reachability is subtracted from the body. */
static void s_regions_reach(const LDKUIGraphNode *nodes, u32 count,
    const LDKUIGraphLink *links, u32 link_count, u32 root, u32 output,
    bool branch, bool *seen)
{
  bool changed = true;
  while (changed)
  {
    changed = false;
    for (u32 e = 0; e < link_count; ++e)
    {
      u32 a = s_regions_index(nodes, count, links[e].from.node);
      u32 b = s_regions_index(nodes, count, links[e].to.node);
      if (a == count || b == count || b == root || seen[b]) continue;
      if (a == root)
      {
        if (links[e].from.pin != output &&
            !(branch && links[e].from.pin == LDK_SCRIPT_PIN_EXEC_FALSE)) continue;
      }
      else if (!seen[a] || !s_regions_exec(&nodes[a], links[e].from.pin)) continue;
      seen[b] = true;
      changed = true;
    }
  }
}

static bool s_regions_descendant(const LDKUIGraphNode *nodes, u32 n, u32 i, u32 parent)
{
  for (u32 depth = 0; i < n && depth < n; ++depth)
  {
    if (nodes[i].region_parent == parent) return true;
    i = s_regions_index(nodes, n, nodes[i].region_parent);
  }
  return false;
}

static void s_regions_translate(LDKUIGraphNode *nodes, u32 n, u32 i, float dx, float dy)
{
  u32 id = nodes[i].id;
  for (u32 j = 0; j < n; ++j)
    if (j == i || s_regions_descendant(nodes, n, j, id))
    {
      nodes[j].position.x += dx;
      nodes[j].position.y += dy;
    }
}

static LDKUISize s_regions_size(const LDKUIGraphNode *node)
{
  LDKUISize size = ldk_ui_graph_node_size(node);
  if (node->region && !node->region_folded)
  {
    size.w = fmaxf(size.w, node->region_width);
    size.h = fmaxf(size.h, node->region_height);
  }
  return size;
}

/* The node position remains the anchor of the header, parameters and pins.
 * The expanded region can extend to its left as well as right/below. */
static float s_regions_left(const LDKUIGraphNode *node)
{
  return node->position.x - (node->region && !node->region_folded ? node->region_left : 0.0f);
}

static float s_regions_right(const LDKUIGraphNode *node)
{
  return s_regions_left(node) + s_regions_size(node).w;
}

static void s_regions_measure(LDKUIGraphNode *nodes, u32 n, u32 i)
{
  LDKUIGraphNode *r = &nodes[i];
  LDKUISize base = ldk_ui_graph_node_size(r);
  float left = r->position.x, right = r->position.x + base.w;
  r->region_height = base.h + S_REGION_PAD + S_REGION_FOOT;
  for (u32 j = 0; j < n; ++j)
    if (nodes[j].region_parent == r->id)
    {
      LDKUISize size = s_regions_size(&nodes[j]);
      left = fminf(left, s_regions_left(&nodes[j]) - S_REGION_PAD);
      right = fmaxf(right, s_regions_right(&nodes[j]) + S_REGION_PAD);
      r->region_height = fmaxf(r->region_height, nodes[j].position.y - r->position.y + size.h + S_REGION_FOOT);
    }
  r->region_left = r->position.x - left;
  r->region_width = right - left;
}

/* Reflow siblings only if a region would overlap one. Shift the entire
 * following band, preserving relative distances within that band. */
static void s_regions_separate(LDKUIGraphNode *nodes, u32 n, u32 parent, bool *placed)
{
  memset(placed,0,n*sizeof(*placed));
  /* Sweep by Y. Earlier siblings are fixed; shift the unplaced band together.
     Every later sibling is checked against every earlier one, so even a chain
     of intersecting regions cannot leave a region overlapping another node. */
  for (u32 pass = 0; pass < n; ++pass)
  {
    u32 current = n;
    for (u32 j = 0; j < n; ++j)
      if (!placed[j] && nodes[j].region_parent == parent &&
          (current == n || nodes[j].position.y < nodes[current].position.y))
        current = j;
    if (current == n) break;
    LDKUIGraphNode *c = &nodes[current];
    float delta = 0;
    for (u32 j = 0; j < n; ++j)
      if (placed[j] && (c->region || nodes[j].region))
      {
        LDKUISize js = s_regions_size(&nodes[j]);
        if (s_regions_left(c) < s_regions_right(&nodes[j]) + S_REGION_PAD &&
            s_regions_left(&nodes[j]) < s_regions_right(c) + S_REGION_PAD)
          delta = fmaxf(delta,nodes[j].position.y+js.h+S_REGION_PAD-c->position.y);
      }
    if (delta > 0)
      for (u32 j = 0; j < n; ++j)
        if (!placed[j] && nodes[j].region_parent == parent)
          s_regions_translate(nodes,n,j,0,delta);
    placed[current] = true;
  }
}

/* Work on copies of the active function only. A scope with ambiguous ownership
 * (overlapping, non-nested reachability or cycles) is kept at the root rather
 * than inventing a new execution structure. */
static bool s_regions_layout(LDKUIGraphNode *nodes, u32 n, const LDKUIGraphLink *links,
    u32 link_count, const LDKScriptNodeKind *kinds, const u32 *manual)
{
  if (!n) return true;
  if ((size_t)n > SIZE_MAX / n) return false;
  bool *body = calloc((size_t)n * n, sizeof(bool));
  bool *done = calloc(n, sizeof(bool));
  bool *placed = calloc(n, sizeof(bool));
  u32 *sizes = calloc(n, sizeof(u32));
  u32 *old = calloc(n, sizeof(u32));
  if (!body || !done || !placed || !sizes || !old)
  { free(body); free(done); free(placed); free(sizes); free(old); return false; }
  for (u32 i = 0; i < n; ++i)
  {
    old[i] = nodes[i].region_parent;
    nodes[i].region_parent = 0;
    nodes[i].region_depth = 0;
    nodes[i].region_hidden = false;
    nodes[i].region = s_regions_scope(kinds[i]);
    nodes[i].region_completed_pin = nodes[i].region && kinds[i] != LDK_SCRIPT_NODE_BRANCH ?
        LDK_SCRIPT_PIN_EXEC_OUT : 0;
    if (!nodes[i].region) continue;
    nodes[i].vertical_execution = true;
    bool branch = kinds[i] == LDK_SCRIPT_NODE_BRANCH;
    bool *row = body + (size_t)i*n;
    s_regions_reach(nodes,n,links,link_count,i,branch ? LDK_SCRIPT_PIN_EXEC_OUT : LDK_SCRIPT_PIN_EXEC_BODY,branch,row);
    if (!branch)
    {
      memset(done,0,n*sizeof(bool));
      s_regions_reach(nodes,n,links,link_count,i,LDK_SCRIPT_PIN_EXEC_OUT,false,done);
      for (u32 j = 0; j < n; ++j) row[j] = row[j] && !done[j];
    }
    for (u32 j = 0; j < n; ++j) sizes[i] += row[j];
  }
  for (u32 j = 0; j < n; ++j)
  {
    u32 best = n;
    for (u32 i = 0; i < n; ++i)
      if (body[(size_t)i*n+j] &&
          (!nodes[j].region || !body[(size_t)j*n+i]) &&
          (best == n || sizes[i] < sizes[best])) best = i;
    if (best != n)
    {
      bool ambiguous = false;
      for (u32 i = 0; i < n; ++i)
        if (i != best && body[(size_t)i*n+j] && !body[(size_t)i*n+best]) ambiguous = true;
      if (!ambiguous) nodes[j].region_parent = nodes[best].id;
    }
  }
  /* Explicitly created loose nodes may remain in their chosen container. */
  for (u32 j = 0; manual && j < n; ++j)
    if (!nodes[j].region_parent && manual[j])
    {
      u32 p = s_regions_index(nodes,n,manual[j]);
      if (p < n && p != j && nodes[p].region &&
          !s_regions_descendant(nodes,n,p,nodes[j].id)) nodes[j].region_parent = manual[j];
    }
  /* A pure dependency belongs inside only when ALL consumers agree.
   * Shared inputs remain outside rather than gaining arbitrary ownership. */
  for (u32 pass = 0; pass < n; ++pass)
  {
    bool changed = false;
    for (u32 j = 0; j < n; ++j)
    {
      if (nodes[j].region_parent || s_regions_has_exec(&nodes[j])) continue;
      u32 owner = 0; bool found = false, conflict = false;
      for (u32 e = 0; e < link_count; ++e)
        if (links[e].from.node == nodes[j].id)
        {
          u32 b = s_regions_index(nodes,n,links[e].to.node);
          if (b == n) continue;
          u32 p = nodes[b].region_parent;
          if (!p || (found && p != owner)) conflict = true;
          found = true; owner = p;
        }
      if (found && !conflict && owner)
      { nodes[j].region_parent = owner; changed = true; }
    }
    if (!changed) break;
  }
  u32 max_depth = 0;
  for (u32 j = 0; j < n; ++j)
  {
    u32 p = j, depth = 0;
    while ((p = s_regions_index(nodes,n,nodes[p].region_parent)) < n && depth < n) ++depth;
    if (depth == n) { nodes[j].region_parent = 0; depth = 0; }
    nodes[j].region_depth = depth;
    if (depth > max_depth) max_depth = depth;
  }
  /* Always measure the expanded geometry first (folding is a projection). */
  for (u32 j = 0; j < n; ++j) { done[j] = nodes[j].region_folded; nodes[j].region_folded = false; }
  for (u32 depth = max_depth + 1; depth-- > 0;)
    for (u32 i = 0; i < n; ++i)
      if (nodes[i].region && nodes[i].region_depth == depth)
      {
        LDKUISize base = ldk_ui_graph_node_size(&nodes[i]);
        float x = nodes[i].position.x + S_REGION_PAD;
        float y = nodes[i].position.y + base.h + S_REGION_PAD;
        float bottom = y;
        memset(placed,0,n*sizeof(*placed));
        for (u32 j = 0; j < n; ++j)
          if (nodes[j].region_parent == nodes[i].id && old[j] == nodes[i].id &&
              nodes[j].position.y >= y)
          {
            placed[j] = true;
            bottom = fmaxf(bottom,nodes[j].position.y+s_regions_size(&nodes[j]).h+S_REGION_PAD);
          }
        for (u32 j = 0; j < n; ++j)
          if (nodes[j].region_parent == nodes[i].id && !placed[j])
          {
            /* Preserve a viable free position; otherwise append without
               covering any existing member. */
            bool fits = s_regions_left(&nodes[j]) >= nodes[i].position.x - nodes[i].region_left + S_REGION_PAD && nodes[j].position.y >= y &&
                s_regions_left(&nodes[j]) < nodes[i].position.x - nodes[i].region_left + fmaxf(base.w,nodes[i].region_width) &&
                (old[j] == 0 ? nodes[j].position.y <= bottom + S_REGION_PAD :
                nodes[j].position.y < nodes[i].position.y + fmaxf(base.h,nodes[i].region_height));
            LDKUISize js = s_regions_size(&nodes[j]);
            for (u32 k = 0; fits && k < n; ++k)
              if (placed[k])
              {
                LDKUISize ks = s_regions_size(&nodes[k]);
                if (s_regions_left(&nodes[j]) < s_regions_right(&nodes[k])+S_REGION_PAD &&
                    s_regions_left(&nodes[k]) < s_regions_right(&nodes[j])+S_REGION_PAD &&
                    nodes[j].position.y < nodes[k].position.y+ks.h+S_REGION_PAD &&
                    nodes[k].position.y < nodes[j].position.y+js.h+S_REGION_PAD) fits = false;
              }
            if (!fits) s_regions_translate(nodes,n,j,x-s_regions_left(&nodes[j]),bottom-nodes[j].position.y);
            bottom = fmaxf(bottom,nodes[j].position.y+js.h+S_REGION_PAD);
            placed[j] = true;
          }
        s_regions_separate(nodes,n,nodes[i].id,placed);
        s_regions_measure(nodes,n,i);
      }
  s_regions_separate(nodes,n,0,placed);
  for (u32 j = 0; j < n; ++j) nodes[j].region_folded = done[j];
  free(body); free(done); free(placed); free(sizes); free(old);
  return true;
}

/* Fold deepest regions first; later siblings move by the exact removed height.
 * Canonical expanded positions are never changed by folding. */
static void s_regions_project(LDKUIGraphNode *nodes, u32 n)
{
  u32 max_depth = 0;
  for (u32 i = 0; i < n; ++i) if (nodes[i].region_depth > max_depth) max_depth = nodes[i].region_depth;
  for (u32 depth = max_depth + 1; depth-- > 0;)
    for (u32 i = 0; i < n; ++i)
      if (nodes[i].region && nodes[i].region_depth == depth)
      {
        s_regions_measure(nodes,n,i);
        if (!nodes[i].region_folded) continue;
        float bottom = nodes[i].position.y + nodes[i].region_height;
        float delta = nodes[i].region_height - ldk_ui_graph_node_size(&nodes[i]).h;
        /* A tall sibling beside this scope can straddle the lower band.
         * Compress only as much as that sibling permits. */
        for (u32 j = 0; j < n; ++j)
          if (j != i && nodes[j].region_parent == nodes[i].region_parent &&
              nodes[j].position.y >= bottom)
            for (u32 k = 0; k < n; ++k)
              if (k != i && nodes[k].region_parent == nodes[i].region_parent &&
                  nodes[k].position.y < bottom)
              {
                LDKUISize ks = s_regions_size(&nodes[k]);
                if (s_regions_left(&nodes[j]) < s_regions_right(&nodes[k]) + S_REGION_PAD &&
                    s_regions_left(&nodes[k]) < s_regions_right(&nodes[j]) + S_REGION_PAD)
                  delta = fminf(delta,fmaxf(0,nodes[j].position.y - nodes[k].position.y - ks.h - S_REGION_PAD));
              }
        for (u32 j = 0; j < n; ++j)
          if (j != i && nodes[j].region_parent == nodes[i].region_parent &&
              nodes[j].position.y >= bottom)
            s_regions_translate(nodes,n,j,0,-delta);
      }
  for (u32 i = 0; i < n; ++i)
  {
    u32 p = i;
    while ((p = s_regions_index(nodes,n,nodes[p].region_parent)) < n)
      if (nodes[p].region_folded) { nodes[i].region_hidden = true; break; }
  }
}
#endif
