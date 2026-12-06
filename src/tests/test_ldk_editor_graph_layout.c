#include "../editor/ldk_editor_graph_layout.h"

#define X_IMPL_TEST
#include <stdx/stdx_test.h>
#include <string.h>

static bool s_layout_no_overlap(const LDKEditorGraphLayoutNode *nodes, u32 count)
{
  for (u32 i = 0; i < count; ++i)
  {
    const LDKEditorGraphLayoutNode *a = &nodes[i];
    if (!isfinite(a->position.x) || !isfinite(a->position.y) ||
        a->position.x < S_GRAPH_LAYOUT_MARGIN || a->position.y < S_GRAPH_LAYOUT_MARGIN)
      return false;
    for (u32 j = i + 1u; j < count; ++j)
    {
      const LDKEditorGraphLayoutNode *b = &nodes[j];
      if (a->position.x < b->position.x + b->size.w &&
          b->position.x < a->position.x + a->size.w &&
          a->position.y < b->position.y + b->size.h &&
          b->position.y < a->position.y + a->size.h) return false;
    }
  }
  return true;
}

static LDKEditorGraphLayoutNode s_layout_node(float width, float height, bool exec)
{
  return (LDKEditorGraphLayoutNode){.size = {width, height}, .execution = exec};
}

static int test_graph_node_size(void)
{
  const LDKUIGraphPin pins[] = {
      {.id = 1u}, {.id = 2u}, {.id = 3u}, {.id = 4u, .output = true}};
  LDKUIGraphNode node = {.width = 320.0f, .body_height = 30.0f,
      .pins = pins, .pin_count = 4u};
  LDKUISize size = ldk_ui_graph_node_size(&node);
  ASSERT_TRUE(size.w == 320.0f && size.h == 151.0f);
  return 0;
}

static int test_vertical_layout(void)
{
  LDKEditorGraphLayoutNode nodes[] = {
      s_layout_node(320, 100, true), s_layout_node(640, 200, true),
      s_layout_node(320, 90, true), s_layout_node(250, 140, false),
      s_layout_node(400, 100, false), s_layout_node(320, 80, false),
      s_layout_node(320, 180, false)};
  const LDKEditorGraphLayoutEdge edges[] = {
      {0, 1, true, 1}, {1, 2, true, 1}, {3, 1, false, 0},
      {4, 1, false, 0}, {5, 3, false, 0}, {3, 2, false, 0}};
  ASSERT_TRUE(s_editor_graph_layout(nodes, 7, edges, 6));
  ASSERT_TRUE(s_layout_no_overlap(nodes, 7));
  ASSERT_TRUE(nodes[0].position.x == nodes[1].position.x &&
      nodes[1].position.x == nodes[2].position.x);
  ASSERT_TRUE(nodes[0].position.y < nodes[1].position.y &&
      nodes[1].position.y < nodes[2].position.y);
  ASSERT_TRUE(nodes[3].position.y == nodes[4].position.y);
  ASSERT_TRUE(nodes[3].position.y < nodes[1].position.y &&
      nodes[5].position.y < nodes[3].position.y);
  ASSERT_TRUE(nodes[6].position.y > nodes[2].position.y);
  LDKUIPoint old[7];
  for (u32 i = 0; i < 7; ++i) old[i] = nodes[i].position;
  ASSERT_TRUE(s_editor_graph_layout(nodes, 7, edges, 6));
  for (u32 i = 0; i < 7; ++i)
    ASSERT_TRUE(old[i].x == nodes[i].position.x && old[i].y == nodes[i].position.y);
  return 0;
}

static int test_body_before_completed(void)
{
  LDKEditorGraphLayoutNode nodes[] = {
      s_layout_node(320, 100, true), s_layout_node(320, 90, true),
      s_layout_node(320, 100, true), s_layout_node(320, 100, true)};
  /* Body first in the edge array, Completed second. The latter must not
   * win just because the ready list is a stack. */
  const LDKEditorGraphLayoutEdge edges[] = {
      {0, 2, true, 2}, {0, 1, true, 1}, {2, 3, true, 1}};
  ASSERT_TRUE(s_editor_graph_layout(nodes, 4, edges, 3));
  ASSERT_TRUE(s_layout_no_overlap(nodes, 4));
  ASSERT_TRUE(nodes[0].position.y < nodes[2].position.y &&
      nodes[2].position.y < nodes[3].position.y &&
      nodes[3].position.y < nodes[1].position.y);
  return 0;
}

static int test_cycles_and_wrapping(void)
{
  LDKEditorGraphLayoutNode nodes[12];
  for (u32 i = 0; i < 12; ++i) nodes[i] = s_layout_node(640, 100 + i * 11.0f, false);
  nodes[0].execution = true;
  const LDKEditorGraphLayoutEdge edges[] = {
      {1, 2, false, 0}, {2, 1, false, 0}, {1, 0, false, 0},
      {3, 0, false, 0}, {4, 0, false, 0}, {5, 0, false, 0}, {6, 0, false, 0}};
  ASSERT_TRUE(s_editor_graph_layout(nodes, 12, edges, 7));
  ASSERT_TRUE(s_layout_no_overlap(nodes, 12));
  for (u32 i = 0; i < 12; ++i)
    ASSERT_TRUE(nodes[i].position.x + nodes[i].size.w <=
        S_GRAPH_LAYOUT_MARGIN + S_GRAPH_LAYOUT_ROW_WIDTH);
  return 0;
}

static int test_invalid_layout(void)
{
  LDKEditorGraphLayoutNode node = s_layout_node(320, 100, true);
  node.position = (LDKUIPoint){42, 84};
  const LDKEditorGraphLayoutEdge edge = {0, 1, true, 1};
  ASSERT_FALSE(s_editor_graph_layout(&node, 1, &edge, 1));
  ASSERT_TRUE(node.position.x == 42 && node.position.y == 84);
  ASSERT_TRUE(s_editor_graph_layout(NULL, 0, NULL, 0));
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_graph_node_size), X_TEST(test_vertical_layout),
      X_TEST(test_body_before_completed), X_TEST(test_cycles_and_wrapping),
      X_TEST(test_invalid_layout)};
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
