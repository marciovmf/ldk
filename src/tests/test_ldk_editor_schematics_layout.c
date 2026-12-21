#include <ldk_script.h>
#include <module/ldk_ui_graph.h>
#include <stdint.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define X_IMPL_TEST
#include <stdx/stdx_test.h>

/* The layout implementation is private to the editor. Supply only the
 * graph storage and helpers it needs; use the engine's actual pin metadata
 * and node measurement API. Do not define imported engine functions here. */
typedef struct LDKEditorSchematics
{
  LDKUIGraphState view;
  LDKUIGraphNode *nodes;
  LDKScriptNode *definitions;
  LDKUIGraphLink *links;
  u32 node_count, link_count;
  u32 active_function;
  bool dirty;
} LDKEditorSchematics;

static void *s_editor_schematics_allocate(u32 count, size_t stride)
{
  return count && (size_t)count <= SIZE_MAX / stride ? calloc(count, stride) : NULL;
}

static u32 s_editor_schematics_index(LDKEditorSchematics *graph, u32 node_id)
{
  for (u32 i = 0; i < graph->node_count; ++i)
    if (graph->nodes[i].id == node_id) return i;
  return graph->node_count;
}

static bool s_editor_schematics_pin_type(LDKEditorSchematics *graph,
    LDKUIGraphPinRef ref, bool output, LDKTypeRef *type)
{
  u32 i = s_editor_schematics_index(graph, ref.node);
  return i < graph->node_count &&
      ldk_script_node_pin_type(&graph->definitions[i], ref.pin, output, type);
}

#include "../editor/schematics/ldk_editor_schematics_layout.h"

static const LDKUIGraphPin s_exec_pins[] = {
    {.id = LDK_SCRIPT_PIN_EXEC_IN, .execution = true},
    {.id = LDK_SCRIPT_PIN_EXEC_OUT, .output = true, .execution = true},
    {.id = LDK_SCRIPT_PIN_FLOAT_A},
};
static const LDKUIGraphPin s_data_pins[] = {
    {.id = LDK_SCRIPT_PIN_FLOAT_A},
    {.id = LDK_SCRIPT_PIN_FLOAT_B},
    {.id = LDK_SCRIPT_PIN_FLOAT_OUT, .output = true},
};

static void s_test_node(LDKEditorSchematics *graph, u32 i, bool exec,
    float x, float y, float width)
{
  graph->definitions[i] = (LDKScriptNode){.id = i + 1u,
      .kind = exec ? LDK_SCRIPT_NODE_PRINT : LDK_SCRIPT_NODE_ADD};
  graph->nodes[i] = (LDKUIGraphNode){.id = i + 1u, .position = {x, y},
      .width = width, .body_height = (float)(i % 4u) * 30.0f,
      .pins = exec ? s_exec_pins : s_data_pins, .pin_count = 3u};
}

static LDKUIGraphLink s_test_link(u32 from, u32 to, bool exec)
{
  return (LDKUIGraphLink){
      .from = {from, exec ? LDK_SCRIPT_PIN_EXEC_OUT : LDK_SCRIPT_PIN_FLOAT_OUT},
      .to = {to, exec ? LDK_SCRIPT_PIN_EXEC_IN : LDK_SCRIPT_PIN_FLOAT_A}};
}

static bool s_test_overlap(const LDKUIGraphNode *a, const LDKUIGraphNode *b)
{
  LDKUISize as = ldk_ui_graph_node_size(a), bs = ldk_ui_graph_node_size(b);
  return a->position.x < b->position.x + bs.w &&
      b->position.x < a->position.x + as.w &&
      a->position.y < b->position.y + bs.h &&
      b->position.y < a->position.y + as.h;
}

static bool s_test_no_overlap(const LDKEditorSchematics *graph, bool subset)
{
  for (u32 i = 0; i < graph->node_count; ++i)
    for (u32 j = i + 1u; j < graph->node_count; ++j)
      if ((!subset || graph->nodes[i].selected || graph->nodes[j].selected) &&
          s_test_overlap(&graph->nodes[i], &graph->nodes[j])) return false;
  return true;
}

static bool s_test_same_position(LDKUIPoint a, LDKUIPoint b)
{
  return a.x == b.x && a.y == b.y;
}

static int s_test_layout(bool vertical)
{
  LDKUIGraphNode nodes[7];
  LDKScriptNode definitions[7];
  LDKUIGraphLink links[] = {s_test_link(1, 2, true), s_test_link(2, 3, true),
      s_test_link(4, 2, false), s_test_link(5, 2, false),
      s_test_link(6, 5, false), s_test_link(4, 3, false),
      s_test_link(7, 3, false)};
  LDKEditorSchematics graph = {.nodes = nodes, .definitions = definitions,
      .links = links, .node_count = 7u, .link_count = 7u};
  const float widths[] = {300, 500, 260, 160, 260, 110, 250};
  for (u32 i = 0; i < 7u; ++i) s_test_node(&graph, i, i < 3u, 0, 0, widths[i]);
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, vertical));
  ASSERT_TRUE(s_test_no_overlap(&graph, false));
  ASSERT_TRUE(graph.dirty);
  for (u32 i = 0; i < 7u; ++i) ASSERT_TRUE(nodes[i].vertical_execution == vertical);
  if (vertical)
  {
    ASSERT_TRUE(nodes[0].position.y < nodes[1].position.y);
    ASSERT_TRUE(nodes[1].position.y < nodes[2].position.y);
    ASSERT_TRUE(nodes[3].position.y == nodes[4].position.y);
    ASSERT_TRUE(nodes[3].position.y < nodes[1].position.y);
    ASSERT_TRUE(nodes[5].position.y < nodes[4].position.y);
    ASSERT_TRUE(nodes[0].position.x == nodes[1].position.x);
    ASSERT_TRUE(nodes[1].position.x == nodes[2].position.x);
  }
  else
  {
    ASSERT_TRUE(nodes[0].position.x < nodes[1].position.x);
    ASSERT_TRUE(nodes[1].position.x < nodes[2].position.x);
    ASSERT_TRUE(nodes[3].position.x == nodes[4].position.x);
    ASSERT_TRUE(nodes[3].position.x < nodes[1].position.x);
    ASSERT_TRUE(nodes[5].position.x < nodes[4].position.x);
  }
  LDKUIPoint positions[7];
  for (u32 i = 0; i < 7u; ++i) positions[i] = nodes[i].position;
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, vertical));
  for (u32 i = 0; i < 7u; ++i)
  {
    ASSERT_TRUE(fabsf(positions[i].x - nodes[i].position.x) < 0.01f);
    ASSERT_TRUE(fabsf(positions[i].y - nodes[i].position.y) < 0.01f);
  }
  return 0;
}

static int test_layout_vertical(void) { return s_test_layout(true); }
static int test_layout_horizontal(void) { return s_test_layout(false); }

static int s_test_subset(bool vertical)
{
  LDKUIGraphNode nodes[5];
  LDKScriptNode definitions[5];
  LDKUIGraphLink links[] = {s_test_link(1, 2, true), s_test_link(3, 2, false),
      s_test_link(4, 1, false), s_test_link(3, 5, false)};
  LDKEditorSchematics graph = {.view = {.box_selection = true, .selected_node = 2},
      .nodes = nodes, .definitions = definitions, .links = links,
      .node_count = 5u, .link_count = 4u};
  s_test_node(&graph, 0, true, 0, 0, 300);
  s_test_node(&graph, 1, true, 0, 0, 350);
  s_test_node(&graph, 2, false, 0, 0, 250);
  s_test_node(&graph, 3, false, 50, 50, 300);
  s_test_node(&graph, 4, false, 400, 0, 100);
  for (u32 i = 0; i < 5u; ++i) nodes[i].vertical_execution = !vertical;
  for (u32 i = 0; i < 3u; ++i) nodes[i].selected = true;
  LDKUIPoint p4 = nodes[3].position, p5 = nodes[4].position;
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, vertical));
  ASSERT_TRUE(s_test_no_overlap(&graph, true));
  ASSERT_TRUE(s_test_same_position(p4, nodes[3].position));
  ASSERT_TRUE(s_test_same_position(p5, nodes[4].position));
  for (u32 i = 0; i < 5u; ++i)
    ASSERT_TRUE(nodes[i].vertical_execution == (i < 3u ? vertical : !vertical));
  ASSERT_TRUE(graph.view.box_selection && nodes[0].selected && nodes[1].selected && nodes[2].selected);
  return 0;
}

static int test_subset_vertical(void) { return s_test_subset(true); }
static int test_subset_horizontal(void) { return s_test_subset(false); }

static int test_layout_function_scope(void)
{
  LDKUIGraphNode nodes[4];
  LDKScriptNode definitions[4];
  LDKUIGraphLink links[] = {s_test_link(1, 2, true),
      s_test_link(3, 4, true)};
  LDKEditorSchematics graph = {.nodes = nodes, .definitions = definitions,
      .links = links, .node_count = 4u, .link_count = 2u};
  for (u32 i = 0; i < 4u; ++i)
    s_test_node(&graph, i, true, 0, 0, 300.0f);
  definitions[2].function_id = definitions[3].function_id = 10u;

  /* A selection from a hidden canvas must not restrict the main graph. */
  graph.view.box_selection = true;
  nodes[2].selected = true;
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, true));
  ASSERT_TRUE(nodes[0].position.y < nodes[1].position.y);
  ASSERT_TRUE(nodes[0].vertical_execution && nodes[1].vertical_execution);
  for (u32 i = 2; i < 4u; ++i)
  {
    ASSERT_TRUE(s_test_same_position(nodes[i].position, (LDKUIPoint){0}));
    ASSERT_TRUE(!nodes[i].vertical_execution);
  }

  LDKUIPoint main_positions[] = {nodes[0].position, nodes[1].position};
  graph.active_function = 10u;
  nodes[3].selected = true;
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, false));
  ASSERT_TRUE(nodes[2].position.x < nodes[3].position.x);
  ASSERT_TRUE(!s_test_overlap(&nodes[2], &nodes[3]));
  for (u32 i = 0; i < 2u; ++i)
  {
    ASSERT_TRUE(s_test_same_position(nodes[i].position, main_positions[i]));
    ASSERT_TRUE(nodes[i].vertical_execution);
  }
  return 0;
}

static int test_layout_vertical_branches(void)
{
  enum { N = 17 };
  LDKUIGraphNode nodes[N];
  LDKScriptNode definitions[N];
  static const LDKUIGraphPin branch_pins[] = {
      {.id = LDK_SCRIPT_PIN_EXEC_IN, .execution = true},
      {.id = LDK_SCRIPT_PIN_EXEC_OUT, .output = true, .execution = true},
      {.id = LDK_SCRIPT_PIN_EXEC_FALSE, .output = true, .execution = true},
      {.id = LDK_SCRIPT_PIN_FLOAT_A},
  };
  static const LDKUIGraphPin event_pins[] = {
      {.id = LDK_SCRIPT_PIN_EXEC_OUT, .output = true, .execution = true},
  };
  /* Event A -> Branch -> True A -> True B -> nested branch
   *                   -> False A -> False B -> False C -> Join
   * Event B -> Print A -> Print B (shares data, not execution).
   * Nested branch -> Print C
   *               -> Print D -> Join (an incomplete/invalid merge). */
  LDKUIGraphLink links[] = {
      s_test_link(1, 2, true), s_test_link(2, 3, true), s_test_link(3, 4, true),
      s_test_link(2, 5, true), s_test_link(5, 6, true),
      s_test_link(7, 8, true), s_test_link(8, 9, true),
      s_test_link(11, 4, false), s_test_link(11, 8, false),
      s_test_link(10, 11, false), s_test_link(12, 11, false),
      s_test_link(4, 13, true), s_test_link(13, 14, true),
      s_test_link(13, 16, true), s_test_link(6, 15, true),
      s_test_link(15, 17, true), s_test_link(16, 17, true),
  };
  links[3].from.pin = LDK_SCRIPT_PIN_EXEC_FALSE;
  links[13].from.pin = LDK_SCRIPT_PIN_EXEC_FALSE;
  links[10].to.pin = LDK_SCRIPT_PIN_FLOAT_B;
  LDKEditorSchematics graph = {.nodes = nodes, .definitions = definitions,
      .links = links, .node_count = N,
      .link_count = sizeof(links) / sizeof(links[0])};
  for (u32 i = 0; i < N; ++i)
    s_test_node(&graph, i, i < 9u || i >= 12u, 17.0f, 35.0f,
        140.0f + (float)(i % 5u) * 112.0f);
  for (u32 i = 0; i < N; ++i)
  {
    if (i == 0u || i == 6u)
    {
      definitions[i].kind = LDK_SCRIPT_NODE_SCENE_START;
      nodes[i].pins = event_pins;
      nodes[i].pin_count = sizeof(event_pins) / sizeof(event_pins[0]);
    }
    if (i == 1u || i == 12u)
    {
      definitions[i].kind = LDK_SCRIPT_NODE_BRANCH;
      nodes[i].pins = branch_pins;
      nodes[i].pin_count = sizeof(branch_pins) / sizeof(branch_pins[0]);
    }
  }
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, true));
  ASSERT_TRUE(s_test_no_overlap(&graph, false));
  ASSERT_TRUE(nodes[0].position.x == nodes[1].position.x);
  ASSERT_TRUE(nodes[2].position.x == nodes[3].position.x);
  ASSERT_TRUE(nodes[3].position.x == nodes[12].position.x);
  ASSERT_TRUE(nodes[4].position.x == nodes[5].position.x);
  ASSERT_TRUE(nodes[5].position.x == nodes[14].position.x);
  ASSERT_TRUE(nodes[6].position.x == nodes[7].position.x);
  ASSERT_TRUE(nodes[7].position.x == nodes[8].position.x);
  for (u32 e = 0; e < graph.link_count; ++e)
  {
    const LDKUIGraphLink *link = &links[e];
    const LDKUIGraphNode *a = &nodes[link->from.node - 1u];
    const LDKUIGraphNode *b = &nodes[link->to.node - 1u];
    /* Cross-tree links need not constrain independent vertical origins. */
    if (link->from.node != 11u || link->to.node != 8u)
      ASSERT_TRUE(a->position.y + ldk_ui_graph_node_size(a).h <= b->position.y);
  }
  ASSERT_TRUE(nodes[9].position.y == nodes[11].position.y);
  ASSERT_TRUE(nodes[11].position.y < nodes[10].position.y);
  LDKUIPoint positions[N];
  for (u32 i = 0; i < N; ++i) positions[i] = nodes[i].position;
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, true));
  for (u32 i = 0; i < N; ++i)
    ASSERT_TRUE(fabsf(nodes[i].position.x - positions[i].x) < 0.01f &&
        fabsf(nodes[i].position.y - positions[i].y) < 0.01f);
  /* Selection preserves both alignment and all unselected positions. */
  graph.view.box_selection = true;
  nodes[2].selected = nodes[3].selected = nodes[12].selected = true;
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, true));
  ASSERT_TRUE(s_test_no_overlap(&graph, true));
  ASSERT_TRUE(nodes[2].position.x == nodes[3].position.x);
  ASSERT_TRUE(nodes[3].position.x == nodes[12].position.x);
  for (u32 i = 0; i < N; ++i)
    if (!nodes[i].selected) ASSERT_TRUE(s_test_same_position(nodes[i].position, positions[i]));
  return 0;
}

/* Independent trees must stay separated and binary forks centered. */
static int test_layout_vertical_trees(void)
{
  enum { N = 10 };
  LDKUIGraphNode nodes[N];
  LDKScriptNode definitions[N];
  static const LDKUIGraphPin branch_pins[] = {
      {.id = LDK_SCRIPT_PIN_EXEC_IN, .execution = true},
      {.id = LDK_SCRIPT_PIN_EXEC_OUT, .output = true, .execution = true},
      {.id = LDK_SCRIPT_PIN_EXEC_FALSE, .output = true, .execution = true},
  };
  static const LDKUIGraphPin event_pins[] = {
      {.id = LDK_SCRIPT_PIN_EXEC_OUT, .output = true, .execution = true},
  };
  LDKUIGraphLink links[] = {
      s_test_link(1, 2, true), s_test_link(2, 3, true), s_test_link(2, 4, true),
      s_test_link(3, 5, true), s_test_link(4, 6, true),
      s_test_link(7, 8, true), s_test_link(8, 9, true), s_test_link(9, 10, true),
  };
  links[2].from.pin = LDK_SCRIPT_PIN_EXEC_FALSE;
  LDKEditorSchematics graph = {.nodes = nodes, .definitions = definitions,
      .links = links, .node_count = N,
      .link_count = sizeof(links) / sizeof(links[0])};
  for (u32 i = 0; i < N; ++i)
    s_test_node(&graph, i, true, 0.0f, 0.0f, 220.0f + (float)(i % 3u) * 40.0f);
  definitions[0].kind = definitions[6].kind = LDK_SCRIPT_NODE_SCENE_START;
  nodes[0].pins = nodes[6].pins = event_pins;
  nodes[0].pin_count = nodes[6].pin_count = sizeof(event_pins) / sizeof(event_pins[0]);
  definitions[1].kind = LDK_SCRIPT_NODE_BRANCH;
  nodes[1].pins = branch_pins;
  nodes[1].pin_count = sizeof(branch_pins) / sizeof(branch_pins[0]);
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, true));
  ASSERT_TRUE(s_test_no_overlap(&graph, false));
  ASSERT_TRUE(nodes[0].position.x == nodes[1].position.x);
  ASSERT_TRUE(nodes[2].position.x < nodes[1].position.x);
  ASSERT_TRUE(nodes[3].position.x > nodes[1].position.x);
  ASSERT_TRUE(fabsf(((nodes[2].position.x + nodes[3].position.x) * 0.5f) - nodes[1].position.x) < 48.0f);
  float tree_a_max = -INFINITY, tree_b_min = INFINITY;
  for (u32 i = 0; i < 6u; ++i)
  {
    LDKUISize size = ldk_ui_graph_node_size(&nodes[i]);
    tree_a_max = fmaxf(tree_a_max, nodes[i].position.x + size.w);
  }
  for (u32 i = 6u; i < N; ++i)
    tree_b_min = fminf(tree_b_min, nodes[i].position.x);
  ASSERT_TRUE(tree_b_min - tree_a_max >= 80.0f);
  ASSERT_TRUE(nodes[7].position.x == nodes[8].position.x);
  ASSERT_TRUE(nodes[8].position.x == nodes[9].position.x);
  return 0;
}

/* Links are deliberately stored in reverse output order. */
static int test_layout_vertical_sequence(void)
{
  enum { BRANCHES = 16, LENGTH = 3, N = 1 + BRANCHES * LENGTH };
  LDKUIGraphNode nodes[N];
  static LDKScriptNode definitions[N];
  LDKUIGraphLink links[N - 1];
  LDKUIGraphPin pins[BRANCHES + 1] = {{.id = LDK_SCRIPT_PIN_EXEC_IN, .execution = true}};
  LDKEditorSchematics graph = {.nodes = nodes, .definitions = definitions,
      .links = links, .node_count = N, .link_count = N - 1};
  for (u32 i = 0; i < N; ++i)
    s_test_node(&graph, i, true, 0.0f, 0.0f, 320.0f);
  definitions[0].kind = LDK_SCRIPT_NODE_SEQUENCE;
  definitions[0].sequence_count = BRANCHES;
  nodes[0].pins = pins;
  nodes[0].pin_count = BRANCHES + 1;
  for (u32 b = 0; b < BRANCHES; ++b)
  {
    pins[b + 1u] = (LDKUIGraphPin){.id = LDK_SCRIPT_PIN_SEQUENCE_FIRST + b,
        .output = true, .execution = true};
    u32 start = 2u + b * LENGTH;
    links[BRANCHES - 1u - b] = s_test_link(1u, start, true);
    links[BRANCHES - 1u - b].from.pin = pins[b + 1u].id;
    for (u32 j = 0; j < LENGTH - 1u; ++j)
      links[BRANCHES + b * (LENGTH - 1u) + j] = s_test_link(start + j, start + j + 1u, true);
  }
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, true));
  ASSERT_TRUE(s_test_no_overlap(&graph, false));
  float min_x = INFINITY, max_x = -INFINITY, min_y = INFINITY, max_y = -INFINITY;
  for (u32 i = 0; i < N; ++i)
  {
    LDKUISize size = ldk_ui_graph_node_size(&nodes[i]);
    min_x = fminf(min_x, nodes[i].position.x);
    max_x = fmaxf(max_x, nodes[i].position.x + size.w);
    min_y = fminf(min_y, nodes[i].position.y);
    max_y = fmaxf(max_y, nodes[i].position.y + size.h);
  }
  ASSERT_TRUE(nodes[0].width == 640.0f);
  float children_left = INFINITY, children_right = -INFINITY;
  float previous_right = -INFINITY;
  for (u32 b = 0; b < BRANCHES; ++b)
  {
    u32 start = 1u + b * LENGTH;
    float left = INFINITY, right = -INFINITY;
    ASSERT_TRUE(nodes[start].position.y > nodes[0].position.y);
    ASSERT_TRUE(nodes[start].position.y == nodes[1].position.y);
    for (u32 j = 0; j < LENGTH; ++j)
    {
      LDKUIGraphNode *n = &nodes[start + j];
      left = fminf(left, n->position.x);
      right = fmaxf(right, n->position.x + ldk_ui_graph_node_size(n).w);
      if (j) ASSERT_TRUE(n->position.y > nodes[start + j - 1u].position.y);
    }
    if (b) ASSERT_TRUE(left - previous_right >= 64.0f - 0.01f);
    previous_right = right;
    children_left = fminf(children_left, left);
    children_right = fmaxf(children_right, right);
  }
  ASSERT_TRUE(fabsf((children_left + children_right) * 0.5f -
      (nodes[0].position.x + nodes[0].width * 0.5f)) < 0.01f);
  LDKUIPoint positions[N];
  for (u32 i = 0; i < N; ++i) positions[i] = nodes[i].position;
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, true));
  for (u32 i = 0; i < N; ++i)
    ASSERT_TRUE(fabsf(nodes[i].position.x - positions[i].x) < 0.01f &&
        fabsf(nodes[i].position.y - positions[i].y) < 0.01f);
  return 0;
}

static int test_layout_nested_sequence(void)
{
  enum { N = 9 };
  LDKUIGraphNode nodes[N];
  LDKScriptNode definitions[N];
  LDKUIGraphLink links[] = {
      s_test_link(1, 2, true), s_test_link(1, 3, true), s_test_link(1, 4, true),
      s_test_link(2, 5, true), s_test_link(2, 6, true), s_test_link(3, 7, true),
      s_test_link(8, 5, false), s_test_link(9, 7, false)};
  LDKUIGraphPin sequence_pins[] = {
      {.id = LDK_SCRIPT_PIN_EXEC_IN, .execution = true},
      {.id = LDK_SCRIPT_PIN_SEQUENCE_FIRST, .output = true, .execution = true},
      {.id = LDK_SCRIPT_PIN_SEQUENCE_FIRST + 1u, .output = true, .execution = true},
      {.id = LDK_SCRIPT_PIN_SEQUENCE_FIRST + 2u, .output = true, .execution = true}};
  static const LDKUIGraphPin branch_pins[] = {
      {.id = LDK_SCRIPT_PIN_EXEC_IN, .execution = true},
      {.id = LDK_SCRIPT_PIN_EXEC_OUT, .output = true, .execution = true},
      {.id = LDK_SCRIPT_PIN_EXEC_FALSE, .output = true, .execution = true}};
  LDKEditorSchematics graph = {.nodes = nodes, .definitions = definitions,
      .links = links, .node_count = N, .link_count = sizeof(links) / sizeof(links[0])};
  for (u32 i = 0; i < N; ++i)
    s_test_node(&graph, i, i < 7u, 0.0f, 0.0f, 180.0f + 70.0f * i);
  definitions[0].kind = LDK_SCRIPT_NODE_SEQUENCE;
  definitions[0].sequence_count = 3u;
  nodes[0].pins = sequence_pins;
  nodes[0].pin_count = 4u;
  definitions[1].kind = LDK_SCRIPT_NODE_BRANCH;
  nodes[1].pins = branch_pins;
  nodes[1].pin_count = 3u;
  for (u32 i = 0; i < 3u; ++i) links[i].from.pin = LDK_SCRIPT_PIN_SEQUENCE_FIRST + i;
  links[4].from.pin = LDK_SCRIPT_PIN_EXEC_FALSE;
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, true));
  ASSERT_TRUE(s_test_no_overlap(&graph, false));
  const u32 branch[] = {0, 1, 2, 3, 1, 1, 2, 1, 2};
  float left[3] = {INFINITY, INFINITY, INFINITY};
  float right[3] = {-INFINITY, -INFINITY, -INFINITY};
  for (u32 i = 1; i < N; ++i)
  {
    u32 b = branch[i] - 1u;
    left[b] = fminf(left[b], nodes[i].position.x);
    right[b] = fmaxf(right[b], nodes[i].position.x + ldk_ui_graph_node_size(&nodes[i]).w);
  }
  ASSERT_TRUE(left[1] - right[0] >= 63.99f);
  ASSERT_TRUE(left[2] - right[1] >= 63.99f);
  ASSERT_TRUE(fabsf((left[0] + right[2]) * 0.5f -
      (nodes[0].position.x + nodes[0].width * 0.5f)) < 0.01f);
  return 0;
}

static int test_layout_vertical_groups(void)
{
  enum { N = 6 };
  LDKUIGraphNode nodes[N];
  LDKScriptNode definitions[N];
  LDKUIGraphLink links[N - 1];
  LDKUIGraphGroup groups[] = {{.id = 10u, .folded = true}, {.id = 11u}};
  LDKEditorSchematics graph = {.nodes = nodes, .definitions = definitions,
      .links = links, .node_count = N, .link_count = N - 1,
      .view = {.groups = groups, .group_count = 2u}};
  for (u32 i = 0; i < N; ++i)
  {
    s_test_node(&graph, i, true, 1000.0f + 320.0f * (float)i,
        100.0f + 60.0f * (float)i, 220.0f);
    if (i < N - 1u) links[i] = s_test_link(i + 1u, i + 2u, true);
  }
  nodes[1].group_id = nodes[2].group_id = 10u;
  nodes[3].group_id = nodes[4].group_id = 11u;
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, true));
  ASSERT_TRUE(s_test_no_overlap(&graph, false));
  for (u32 i = 1u; i <= 3u; i += 2u)
  {
    ASSERT_TRUE(nodes[i + 1u].position.x - nodes[i].position.x == 320.0f);
    ASSERT_TRUE(nodes[i + 1u].position.y - nodes[i].position.y == 60.0f);
    ASSERT_TRUE(!nodes[i].vertical_execution && !nodes[i + 1u].vertical_execution);
    /* The group header and its fully expanded bounds also stay clear. */
    float previous_bottom = nodes[i - 1u].position.y + ldk_ui_graph_node_size(&nodes[i - 1u]).h;
    ASSERT_TRUE(previous_bottom <= nodes[i].position.y - 72.0f);
    float bottom = fmaxf(nodes[i].position.y + ldk_ui_graph_node_size(&nodes[i]).h,
        nodes[i + 1u].position.y + ldk_ui_graph_node_size(&nodes[i + 1u]).h) + 20.0f;
    ASSERT_TRUE(bottom <= nodes[i + 2u].position.y - (i == 1u ? 72.0f : 0.0f));
  }
  ASSERT_TRUE(groups[0].folded && nodes[1].group_id == 10u && nodes[3].group_id == 11u);
  ASSERT_TRUE(nodes[0].vertical_execution && nodes[5].vertical_execution);
  LDKUIPoint positions[N];
  for (u32 i = 0; i < N; ++i) positions[i] = nodes[i].position;
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, true));
  for (u32 i = 0; i < N; ++i)
    ASSERT_TRUE(fabsf(nodes[i].position.x - positions[i].x) < 0.01f &&
        fabsf(nodes[i].position.y - positions[i].y) < 0.01f);
  graph.view.box_selection = true;
  nodes[1].selected = true;
  ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, true));
  ASSERT_TRUE(s_test_no_overlap(&graph, true));
  for (u32 i = 0; i < N; ++i)
    if (!nodes[i].selected) ASSERT_TRUE(s_test_same_position(nodes[i].position, positions[i]));
  return 0;
}

static int test_layout_random(void)
{
  enum { N = 80, E = 240 };
  static LDKScriptNode definitions[N];
  LDKUIGraphNode nodes[N];
  LDKUIGraphLink links[E];
  LDKEditorSchematics graph = {.nodes = nodes, .definitions = definitions,
      .links = links, .node_count = N, .link_count = E};
  srand(42u);
  for (u32 t = 0; t < 100u; ++t)
  {
    graph.view = (LDKUIGraphState){0};
    for (u32 i = 0; i < N; ++i)
      s_test_node(&graph, i, i < N / 2u, (float)(rand() % 2000),
          (float)(rand() % 2000), (float)(100 + rand() % 540));
    for (u32 i = 0; i < E; ++i)
    {
      bool exec = rand() % 4 == 0;
      u32 from = (u32)(rand() % (N / 2)) + (exec ? 1u : N / 2u + 1u);
      u32 to = exec ? (u32)(rand() % (N / 2)) + 1u : (u32)(rand() % N) + 1u;
      links[i] = s_test_link(from, to, exec);
    }
    ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, t % 2u != 0u));
    ASSERT_TRUE(s_test_no_overlap(&graph, false));
    LDKUIPoint positions[N];
    bool previous_vertical = t % 2u != 0u;
    for (u32 i = 0; i < N; ++i)
    {
      nodes[i].selected = i == 0u || rand() % 3 == 0;
      positions[i] = nodes[i].position;
    }
    graph.view.box_selection = true;
    ASSERT_TRUE(s_editor_schematics_auto_layout(&graph, t % 2u == 0u));
    ASSERT_TRUE(s_test_no_overlap(&graph, true));
    for (u32 i = 0; i < N; ++i)
      if (!nodes[i].selected)
      {
        ASSERT_TRUE(s_test_same_position(positions[i], nodes[i].position));
        ASSERT_TRUE(nodes[i].vertical_execution == previous_vertical);
      }
      else ASSERT_TRUE(nodes[i].vertical_execution != previous_vertical);
  }
  return 0;
}

static int test_execution_pin_measurement(void)
{
  const LDKUIGraphPin pins[] = {
      {.id = LDK_SCRIPT_PIN_EXEC_IN, .execution = true},
      {.id = LDK_SCRIPT_PIN_EXEC_OUT, .output = true, .execution = true},
      {.id = LDK_SCRIPT_PIN_EXEC_FALSE, .output = true, .execution = true},
      {.id = LDK_SCRIPT_PIN_EXEC_BODY, .output = true, .execution = true},
      {.id = LDK_SCRIPT_PIN_FLOAT_A},
  };
  LDKUIGraphNode node = {.width = 320.0f, .body_height = 30.0f,
      .pins = pins, .pin_count = sizeof(pins) / sizeof(pins[0])};
  LDKUISize horizontal = ldk_ui_graph_node_size(&node);
  node.vertical_execution = true;
  LDKUISize vertical = ldk_ui_graph_node_size(&node);
  ASSERT_TRUE(horizontal.w == vertical.w);
  ASSERT_TRUE(vertical.h < horizontal.h);
  node.body_before_pins = true;
  ASSERT_TRUE(ldk_ui_graph_node_size(&node).h == vertical.h);
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_layout_vertical),
      X_TEST(test_layout_horizontal),
      X_TEST(test_subset_vertical),
      X_TEST(test_subset_horizontal),
      X_TEST(test_layout_function_scope),
      X_TEST(test_layout_vertical_branches),
      X_TEST(test_layout_vertical_trees),
      X_TEST(test_layout_vertical_sequence),
      X_TEST(test_layout_nested_sequence),
      X_TEST(test_layout_vertical_groups),
      X_TEST(test_layout_random),
      X_TEST(test_execution_pin_measurement),
  };
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
