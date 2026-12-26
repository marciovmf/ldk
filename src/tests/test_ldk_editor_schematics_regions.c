#include <ldk_script.h>
#include <module/ldk_ui_graph.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define X_IMPL_TEST
#include <stdx/stdx_test.h>
#include "../editor/schematics/ldk_editor_schematics_regions.h"

static const LDKUIGraphPin exec[] = {
  {.id=LDK_SCRIPT_PIN_EXEC_IN,.execution=true},
  {.id=LDK_SCRIPT_PIN_EXEC_OUT,.execution=true,.output=true},
  {.id=LDK_SCRIPT_PIN_EXEC_BODY,.execution=true,.output=true},
  {.id=LDK_SCRIPT_PIN_EXEC_FALSE,.execution=true,.output=true},
  {.id=LDK_SCRIPT_PIN_FLOAT_A},
};
static const LDKUIGraphPin data[] = {
  {.id=LDK_SCRIPT_PIN_FLOAT_OUT,.output=true},
  {.id=LDK_SCRIPT_PIN_FLOAT_A},
};
static void node(LDKUIGraphNode *n, u32 id, float x, float y, bool execution)
{
  *n=(LDKUIGraphNode){.id=id,.position={x,y},.width=160,
      .pins=execution?exec:data,.pin_count=execution?5:2,.vertical_execution=execution};
}
static LDKUIGraphLink edge(u32 a,u32 pin,u32 b,u32 input)
{
  return (LDKUIGraphLink){.from={a,pin},.to={b,input}};
}
static bool overlap(const LDKUIGraphNode *a,const LDKUIGraphNode *b)
{
  LDKUISize as=s_regions_size(a),bs=s_regions_size(b);
  return s_regions_left(a) < s_regions_right(b) && s_regions_left(b) < s_regions_right(a) &&
      a->position.y < b->position.y+bs.h && b->position.y < a->position.y+as.h;
}
static bool inside(const LDKUIGraphNode *r,const LDKUIGraphNode *n)
{
  LDKUISize size=s_regions_size(n);
  return s_regions_left(n) >= s_regions_left(r)+S_REGION_PAD &&
      n->position.y >= r->position.y+ldk_ui_graph_node_size(r).h+S_REGION_PAD &&
      s_regions_right(n) <= s_regions_right(r)-S_REGION_PAD+0.01f &&
      n->position.y+size.h <= r->position.y+r->region_height-S_REGION_FOOT+0.01f;
}
static int test_nested_and_shared(void)
{
  enum {N=8};
  LDKUIGraphNode nodes[N];
  LDKScriptNodeKind kinds[N]={LDK_SCRIPT_NODE_UI_WINDOW,LDK_SCRIPT_NODE_FOR_RANGE,
      LDK_SCRIPT_NODE_PRINT,LDK_SCRIPT_NODE_PRINT,LDK_SCRIPT_NODE_PRINT,
      LDK_SCRIPT_NODE_FLOAT,LDK_SCRIPT_NODE_FLOAT,LDK_SCRIPT_NODE_PRINT};
  for(u32 i=0;i<N;++i) node(&nodes[i],i+1,0,i*35,i<5||i==7);
  LDKUIGraphLink links[]={
    edge(1,LDK_SCRIPT_PIN_EXEC_BODY,2,LDK_SCRIPT_PIN_EXEC_IN),
    edge(2,LDK_SCRIPT_PIN_EXEC_BODY,3,LDK_SCRIPT_PIN_EXEC_IN),
    edge(2,LDK_SCRIPT_PIN_EXEC_OUT,4,LDK_SCRIPT_PIN_EXEC_IN),
    edge(1,LDK_SCRIPT_PIN_EXEC_OUT,5,LDK_SCRIPT_PIN_EXEC_IN),
    edge(6,LDK_SCRIPT_PIN_FLOAT_OUT,3,LDK_SCRIPT_PIN_FLOAT_A),
    edge(7,LDK_SCRIPT_PIN_FLOAT_OUT,3,LDK_SCRIPT_PIN_FLOAT_A),
    edge(7,LDK_SCRIPT_PIN_FLOAT_OUT,5,LDK_SCRIPT_PIN_FLOAT_A),
    edge(5,LDK_SCRIPT_PIN_EXEC_OUT,8,LDK_SCRIPT_PIN_EXEC_IN),
  };
  ASSERT_TRUE(s_regions_layout(nodes,N,links,sizeof(links)/sizeof(*links),kinds,NULL));
  ASSERT_TRUE(nodes[1].region_parent==1 && nodes[2].region_parent==2);
  ASSERT_TRUE(nodes[3].region_parent==1 && nodes[4].region_parent==0);
  ASSERT_TRUE(nodes[5].region_parent==2 && nodes[6].region_parent==0);
  ASSERT_TRUE(inside(&nodes[0],&nodes[1]) && inside(&nodes[1],&nodes[2]));
  ASSERT_TRUE(inside(&nodes[1],&nodes[5]) && inside(&nodes[0],&nodes[3]));
  ASSERT_FALSE(overlap(&nodes[0],&nodes[4]));
  ASSERT_FALSE(overlap(&nodes[0],&nodes[6]));
  LDKUIGraphNode saved[N]; memcpy(saved,nodes,sizeof(saved));
  ASSERT_TRUE(s_regions_layout(nodes,N,links,sizeof(links)/sizeof(*links),kinds,NULL));
  for (u32 i=0;i<N;++i)
    ASSERT_TRUE(nodes[i].position.x==saved[i].position.x && nodes[i].position.y==saved[i].position.y);
  nodes[0].region_folded=true;
  s_regions_project(nodes,N);
  ASSERT_TRUE(nodes[1].region_hidden && nodes[2].region_hidden && nodes[5].region_hidden);
  ASSERT_FALSE(nodes[4].region_hidden || nodes[6].region_hidden);
  ASSERT_TRUE(nodes[7].position.y-nodes[4].position.y==saved[7].position.y-saved[4].position.y);
  ASSERT_FALSE(overlap(&nodes[0],&nodes[4]));
  return 0;
}
static int test_branch_and_loose_node(void)
{
  LDKUIGraphNode nodes[5];
  LDKScriptNodeKind kinds[]={LDK_SCRIPT_NODE_BRANCH,LDK_SCRIPT_NODE_PRINT,
      LDK_SCRIPT_NODE_PRINT,LDK_SCRIPT_NODE_FLOAT,LDK_SCRIPT_NODE_UI_COMBO};
  for(u32 i=0;i<5;++i) node(&nodes[i],i+1,0,i*20,i!=3);
  LDKUIGraphLink links[]={
    edge(1,LDK_SCRIPT_PIN_EXEC_OUT,2,LDK_SCRIPT_PIN_EXEC_IN),
    edge(1,LDK_SCRIPT_PIN_EXEC_FALSE,3,LDK_SCRIPT_PIN_EXEC_IN),
  };
  u32 manual[]={0,0,0,1,0};
  ASSERT_TRUE(s_regions_layout(nodes,5,links,2,kinds,manual));
  ASSERT_TRUE(nodes[0].region && !nodes[4].region);
  ASSERT_TRUE(nodes[1].region_parent==1 && nodes[2].region_parent==1 && nodes[3].region_parent==1);
  ASSERT_TRUE(inside(&nodes[0],&nodes[3]));
  ASSERT_FALSE(overlap(&nodes[0],&nodes[4]));
  ASSERT_TRUE(!nodes[0].region_completed_pin);
  return 0;
}
static int test_completion_excluded_and_cycle_safe(void)
{
  LDKUIGraphNode nodes[4];
  LDKScriptNodeKind kinds[]={LDK_SCRIPT_NODE_UI_PANEL,LDK_SCRIPT_NODE_PRINT,
      LDK_SCRIPT_NODE_PRINT,LDK_SCRIPT_NODE_PRINT};
  for(u32 i=0;i<4;++i) node(&nodes[i],i+1,0,i*30,true);
  LDKUIGraphLink links[]={
    edge(1,LDK_SCRIPT_PIN_EXEC_BODY,2,LDK_SCRIPT_PIN_EXEC_IN),
    edge(2,LDK_SCRIPT_PIN_EXEC_OUT,3,LDK_SCRIPT_PIN_EXEC_IN),
    edge(1,LDK_SCRIPT_PIN_EXEC_OUT,3,LDK_SCRIPT_PIN_EXEC_IN),
    edge(3,LDK_SCRIPT_PIN_EXEC_OUT,4,LDK_SCRIPT_PIN_EXEC_IN),
    edge(4,LDK_SCRIPT_PIN_EXEC_OUT,1,LDK_SCRIPT_PIN_EXEC_IN),
  };
  ASSERT_TRUE(s_regions_layout(nodes,4,links,5,kinds,NULL));
  ASSERT_TRUE(nodes[1].region_parent==1 && nodes[2].region_parent==0 && nodes[3].region_parent==0);
  ASSERT_TRUE(nodes[0].region_completed_pin==LDK_SCRIPT_PIN_EXEC_OUT);
  return 0;
}
static int test_fold_projection_preserves_spacing(void)
{
  LDKUIGraphNode canonical[4], projected[4];
  LDKScriptNodeKind kinds[]={LDK_SCRIPT_NODE_FOR_RANGE,LDK_SCRIPT_NODE_PRINT,
      LDK_SCRIPT_NODE_PRINT,LDK_SCRIPT_NODE_PRINT};
  for(u32 i=0;i<4;++i) node(&canonical[i],i+1,0,i*35,true);
  LDKUIGraphLink links[]={
    edge(1,LDK_SCRIPT_PIN_EXEC_BODY,2,LDK_SCRIPT_PIN_EXEC_IN),
    edge(1,LDK_SCRIPT_PIN_EXEC_OUT,3,LDK_SCRIPT_PIN_EXEC_IN),
    edge(3,LDK_SCRIPT_PIN_EXEC_OUT,4,LDK_SCRIPT_PIN_EXEC_IN),
  };
  ASSERT_TRUE(s_regions_layout(canonical,4,links,3,kinds,NULL));
  memcpy(projected,canonical,sizeof(projected));
  float removed=canonical[0].region_height-ldk_ui_graph_node_size(&canonical[0]).h;
  projected[0].region_folded=true;
  s_regions_project(projected,4);
  ASSERT_TRUE(projected[1].region_hidden);
  ASSERT_TRUE(fabsf(projected[2].position.y-(canonical[2].position.y-removed))<0.01f);
  ASSERT_TRUE(fabsf(projected[3].position.y-(canonical[3].position.y-removed))<0.01f);
  memcpy(projected,canonical,sizeof(projected));
  s_regions_project(projected,4);
  ASSERT_TRUE(!projected[1].region_hidden && projected[2].position.y==canonical[2].position.y);
  return 0;
}

static int test_region_grows_both_sides_and_down(void)
{
  LDKUIGraphNode nodes[6];
  LDKScriptNodeKind kinds[]={LDK_SCRIPT_NODE_FOR_RANGE,LDK_SCRIPT_NODE_PRINT,
      LDK_SCRIPT_NODE_FOR_RANGE,LDK_SCRIPT_NODE_PRINT,LDK_SCRIPT_NODE_PRINT,
      LDK_SCRIPT_NODE_PRINT};
  for (u32 i=0;i<6;++i) node(&nodes[i],i+1,500,i*35,true);
  LDKUIGraphLink links[]={
    edge(1,LDK_SCRIPT_PIN_EXEC_BODY,2,LDK_SCRIPT_PIN_EXEC_IN),
    edge(2,LDK_SCRIPT_PIN_EXEC_OUT,3,LDK_SCRIPT_PIN_EXEC_IN),
    edge(3,LDK_SCRIPT_PIN_EXEC_BODY,4,LDK_SCRIPT_PIN_EXEC_IN),
    edge(1,LDK_SCRIPT_PIN_EXEC_OUT,5,LDK_SCRIPT_PIN_EXEC_IN),
    edge(5,LDK_SCRIPT_PIN_EXEC_OUT,6,LDK_SCRIPT_PIN_EXEC_IN),
  };
  ASSERT_TRUE(s_regions_layout(nodes,6,links,5,kinds,NULL));
  float root_x=nodes[0].position.x, nested_x=nodes[2].position.x;
  float initial_bottom=nodes[0].position.y+nodes[0].region_height;
  float initial_right=s_regions_right(&nodes[0]);
  float outside_y=nodes[4].position.y;
  float outside_spacing=nodes[5].position.y-outside_y;
  /* Drag the nested child beyond the left and bottom edges. */
  nodes[3].position.x-=700;
  nodes[3].position.y+=600;
  float child_x=nodes[3].position.x, child_y=nodes[3].position.y;
  ASSERT_TRUE(s_regions_layout(nodes,6,links,5,kinds,NULL));
  ASSERT_TRUE(nodes[3].position.x==child_x && nodes[3].position.y==child_y);
  ASSERT_TRUE(nodes[0].position.x==root_x && nodes[2].position.x==nested_x);
  ASSERT_TRUE(nodes[0].region_left>0 && nodes[2].region_left>0);
  ASSERT_TRUE(inside(&nodes[2],&nodes[3]) && inside(&nodes[0],&nodes[2]));
  ASSERT_TRUE(nodes[0].position.y+nodes[0].region_height>initial_bottom);
  ASSERT_TRUE(nodes[4].position.y>outside_y && !overlap(&nodes[0],&nodes[4]));
  ASSERT_TRUE(nodes[5].position.y-nodes[4].position.y==outside_spacing);
  /* Drag the other body member past the right edge, clear of the nested scope. */
  nodes[1].position.x=initial_right+800;
  float right_x=nodes[1].position.x;
  ASSERT_TRUE(s_regions_layout(nodes,6,links,5,kinds,NULL));
  ASSERT_TRUE(nodes[1].position.x==right_x && inside(&nodes[0],&nodes[1]));
  ASSERT_TRUE(s_regions_right(&nodes[0])>initial_right);
  ASSERT_TRUE(nodes[0].position.x==root_x);
  /* Closing the scope hides the expanded left extent, reopening restores it. */
  LDKUIGraphNode projected[6]; memcpy(projected,nodes,sizeof(nodes));
  projected[0].region_folded=true;
  s_regions_project(projected,6);
  ASSERT_TRUE(s_regions_left(&projected[0])==root_x && projected[3].region_hidden);
  memcpy(projected,nodes,sizeof(nodes));
  s_regions_project(projected,6);
  ASSERT_TRUE(s_regions_left(&projected[0])==s_regions_left(&nodes[0]));
  ASSERT_TRUE(!projected[3].region_hidden);
  return 0;
}

int main(void)
{
  STDXTestCase tests[]={X_TEST(test_nested_and_shared),X_TEST(test_branch_and_loose_node),
      X_TEST(test_completion_excluded_and_cycle_safe),X_TEST(test_fold_projection_preserves_spacing),
      X_TEST(test_region_grows_both_sides_and_down)};
  return x_tests_run(tests,sizeof(tests)/sizeof(*tests),NULL);
}
