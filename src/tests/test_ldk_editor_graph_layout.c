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
typedef struct LDKEditorGraphDemo
{
  LDKUIGraphState view;
  LDKUIGraphNode *nodes;
  LDKScriptNode *definitions;
  LDKUIGraphLink *links;
  u32 node_count, link_count;
  bool dirty;
} LDKEditorGraphDemo;

static void *s_editor_graph_allocate(u32 count, size_t stride)
{
  return count && (size_t)count <= SIZE_MAX / stride ? calloc(count, stride) : NULL;
}

static u32 s_editor_graph_index(LDKEditorGraphDemo *graph, u32 node_id)
{
  for (u32 i = 0; i < graph->node_count; ++i)
    if (graph->nodes[i].id == node_id) return i;
  return graph->node_count;
}

static bool s_editor_graph_pin_type(LDKEditorGraphDemo *graph,
    LDKUIGraphPinRef ref, bool output, LDKTypeRef *type)
{
  u32 i = s_editor_graph_index(graph, ref.node);
  return i < graph->node_count &&
      ldk_script_node_pin_type(&graph->definitions[i], ref.pin, output, type);
}

#include "../editor/ldk_editor_graph_layout.h"

static const LDKUIGraphPin s_exec_pins[] = {
    {.id = LDK_SCRIPT_PIN_EXEC_IN},
    {.id = LDK_SCRIPT_PIN_EXEC_OUT, .output = true},
    {.id = LDK_SCRIPT_PIN_FLOAT_A},
};
static const LDKUIGraphPin s_data_pins[] = {
    {.id = LDK_SCRIPT_PIN_FLOAT_A},
    {.id = LDK_SCRIPT_PIN_FLOAT_B},
    {.id = LDK_SCRIPT_PIN_FLOAT_OUT, .output = true},
};

static void s_test_node(LDKEditorGraphDemo *graph, u32 i, bool exec,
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

static bool s_test_no_overlap(const LDKEditorGraphDemo *graph, bool subset)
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
  LDKEditorGraphDemo graph = {.nodes = nodes, .definitions = definitions,
      .links = links, .node_count = 7u, .link_count = 7u};
  const float widths[] = {300, 500, 260, 160, 260, 110, 250};
  for (u32 i = 0; i < 7u; ++i) s_test_node(&graph, i, i < 3u, 0, 0, widths[i]);
  ASSERT_TRUE(s_editor_graph_auto_layout(&graph, vertical));
  ASSERT_TRUE(s_test_no_overlap(&graph, false));
  ASSERT_TRUE(graph.dirty);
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
  ASSERT_TRUE(s_editor_graph_auto_layout(&graph, vertical));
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
  LDKEditorGraphDemo graph = {.view = {.box_selection = true, .selected_node = 2},
      .nodes = nodes, .definitions = definitions, .links = links,
      .node_count = 5u, .link_count = 4u};
  s_test_node(&graph, 0, true, 0, 0, 300);
  s_test_node(&graph, 1, true, 0, 0, 350);
  s_test_node(&graph, 2, false, 0, 0, 250);
  s_test_node(&graph, 3, false, 50, 50, 300);
  s_test_node(&graph, 4, false, 400, 0, 100);
  for (u32 i = 0; i < 3u; ++i) nodes[i].selected = true;
  LDKUIPoint p4 = nodes[3].position, p5 = nodes[4].position;
  ASSERT_TRUE(s_editor_graph_auto_layout(&graph, vertical));
  ASSERT_TRUE(s_test_no_overlap(&graph, true));
  ASSERT_TRUE(s_test_same_position(p4, nodes[3].position));
  ASSERT_TRUE(s_test_same_position(p5, nodes[4].position));
  ASSERT_TRUE(graph.view.box_selection && nodes[0].selected && nodes[1].selected && nodes[2].selected);
  return 0;
}

static int test_subset_vertical(void) { return s_test_subset(true); }
static int test_subset_horizontal(void) { return s_test_subset(false); }

static int test_layout_vertical_columns(void)
{
  enum { N = 17 };
  LDKUIGraphNode nodes[N];
  LDKScriptNode definitions[N];
  static const LDKUIGraphPin branch_pins[] = {
      {.id = LDK_SCRIPT_PIN_EXEC_IN},
      {.id = LDK_SCRIPT_PIN_EXEC_OUT, .output = true},
      {.id = LDK_SCRIPT_PIN_EXEC_FALSE, .output = true},
      {.id = LDK_SCRIPT_PIN_FLOAT_A},
  };
  static const LDKUIGraphPin event_pins[] = {
      {.id = LDK_SCRIPT_PIN_EXEC_OUT, .output = true},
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
  LDKEditorGraphDemo graph = {.nodes = nodes, .definitions = definitions,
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
  ASSERT_TRUE(s_editor_graph_auto_layout(&graph, true));
  ASSERT_TRUE(s_test_no_overlap(&graph, false));
  ASSERT_TRUE(nodes[0].position.x == nodes[1].position.x);
  ASSERT_TRUE(nodes[2].position.x == nodes[3].position.x);
  ASSERT_TRUE(nodes[3].position.x == nodes[12].position.x);
  ASSERT_TRUE(nodes[4].position.x == nodes[5].position.x);
  ASSERT_TRUE(nodes[5].position.x == nodes[14].position.x);
  ASSERT_TRUE(nodes[6].position.x == nodes[7].position.x);
  ASSERT_TRUE(nodes[7].position.x == nodes[8].position.x);
  /* All seven execution blocks have distinct left-edge X coordinates. */
  const u32 starts[] = {0, 2, 4, 6, 13, 15, 16};
  for (u32 i = 0; i < sizeof(starts) / sizeof(starts[0]); ++i)
    for (u32 j = i + 1u; j < sizeof(starts) / sizeof(starts[0]); ++j)
      ASSERT_TRUE(nodes[starts[i]].position.x != nodes[starts[j]].position.x);
  for (u32 e = 0; e < graph.link_count; ++e)
  {
    const LDKUIGraphLink *link = &links[e];
    const LDKUIGraphNode *a = &nodes[link->from.node - 1u];
    const LDKUIGraphNode *b = &nodes[link->to.node - 1u];
    ASSERT_TRUE(a->position.y + ldk_ui_graph_node_size(a).h <= b->position.y);
  }
  ASSERT_TRUE(nodes[9].position.y == nodes[11].position.y);
  ASSERT_TRUE(nodes[11].position.y < nodes[10].position.y);
  LDKUIPoint positions[N];
  for (u32 i = 0; i < N; ++i) positions[i] = nodes[i].position;
  ASSERT_TRUE(s_editor_graph_auto_layout(&graph, true));
  for (u32 i = 0; i < N; ++i)
    ASSERT_TRUE(fabsf(nodes[i].position.x - positions[i].x) < 0.01f &&
        fabsf(nodes[i].position.y - positions[i].y) < 0.01f);
  /* Selection preserves both alignment and all unselected positions. */
  graph.view.box_selection = true;
  nodes[2].selected = nodes[3].selected = nodes[12].selected = true;
  ASSERT_TRUE(s_editor_graph_auto_layout(&graph, true));
  ASSERT_TRUE(s_test_no_overlap(&graph, true));
  ASSERT_TRUE(nodes[2].position.x == nodes[3].position.x);
  ASSERT_TRUE(nodes[3].position.x == nodes[12].position.x);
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
  LDKEditorGraphDemo graph = {.nodes = nodes, .definitions = definitions,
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
    ASSERT_TRUE(s_editor_graph_auto_layout(&graph, t % 2u != 0u));
    ASSERT_TRUE(s_test_no_overlap(&graph, false));
    LDKUIPoint positions[N];
    for (u32 i = 0; i < N; ++i)
    {
      nodes[i].selected = i == 0u || rand() % 3 == 0;
      positions[i] = nodes[i].position;
    }
    graph.view.box_selection = true;
    ASSERT_TRUE(s_editor_graph_auto_layout(&graph, t % 2u == 0u));
    ASSERT_TRUE(s_test_no_overlap(&graph, true));
    for (u32 i = 0; i < N; ++i)
      if (!nodes[i].selected) ASSERT_TRUE(s_test_same_position(positions[i], nodes[i].position));
  }
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_layout_vertical),
      X_TEST(test_layout_horizontal),
      X_TEST(test_subset_vertical),
      X_TEST(test_subset_horizontal),
      X_TEST(test_layout_vertical_columns),
      X_TEST(test_layout_random),
  };
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
