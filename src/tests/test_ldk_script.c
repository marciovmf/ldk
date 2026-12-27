#if defined(LDK_SHAREDLIB)
#define X_IMPL_LOG
#define X_IMPL_ARRAY
#define X_IMPL_STRING
#endif

#include <ldk_script.h>
#include <ldk_scene.h>
#include <module/ldk_asset_source.h>
#include <ldk_property.h>
#include <ldk_mesh.h>
#include <ldk_material_asset.h>
#include <ldk.h>
#include <module/ldk_eventqueue.h>
#include <module/ldk_ui.h>
#define X_IMPL_TEST
#include <stdx/stdx_test.h>
#include <stdio.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdx/stdx_string.h>
#include <component/ldk_camera.h>

#include "ldk_script_test_compile.h"
#include "../ldk_script_ui_canvas.h"

static bool s_current_script_version(const char *text)
{
  char header[64];
  snprintf(header, sizeof(header), "script:\n  version: %u\n", LDK_SCRIPT_TML_VERSION);
  return strncmp(text, header, strlen(header)) == 0;
}

/* Reserve spare slots for the fixtures that deliberately edit loaded graphs. */
static bool s_fixture_reset(LDKScript *script)
{
  ldk_script_clear(script);
  return ldk_script_reserve(script, 64u, 128u, 32u);
}

static LDKScript *s_fixture_create(void)
{
  LDKScript *script = calloc(1, sizeof(*script));
  if (script && !s_fixture_reset(script))
  {
    ldk_script_clear(script);
    free(script);
    return NULL;
  }
  return script;
}

static void s_fixture_destroy(LDKScript *script)
{
  ldk_script_clear(script);
  free(script);
}

static bool s_example(LDKScript *script)
{
  if (!s_fixture_reset(script)) return false;
  script->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START, 20, 20, 0};
  script->nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_FLOAT, 20, 140, 21};
  script->nodes[2] = (LDKScriptNode){3, LDK_SCRIPT_NODE_ADD, 270, 140, 0};
  script->nodes[3] = (LDKScriptNode){4, LDK_SCRIPT_NODE_PRINT, 520, 20, 0};
  script->node_count = 4;
  script->links[0] = (LDKScriptLink){5, 1, LDK_SCRIPT_PIN_EXEC_OUT, 4, LDK_SCRIPT_PIN_EXEC_IN};
  script->links[1] = (LDKScriptLink){6, 2, LDK_SCRIPT_PIN_FLOAT_OUT, 3, LDK_SCRIPT_PIN_FLOAT_A};
  script->links[2] = (LDKScriptLink){7, 2, LDK_SCRIPT_PIN_FLOAT_OUT, 3, LDK_SCRIPT_PIN_FLOAT_B};
  script->links[3] = (LDKScriptLink){8, 3, LDK_SCRIPT_PIN_FLOAT_OUT, 4, LDK_SCRIPT_PIN_FLOAT_A};
  script->link_count = 4;
  return true;
}

/* A presentation-only edit must not invalidate compiled code. Use the actual
 * save/load path (including migration of the old Scene.Start node). */
static int test_script_semantic_fingerprint(void)
{
  LDKScript graph = {0}, loaded = {0};
  LDKScriptResult result = {0};
  ScriptTestBytes original = {0}, edited = {0};
  ASSERT_TRUE(s_example(&graph));
  ASSERT_TRUE(s_test_graph_bytes(&graph, &result, &original));
  ASSERT_TRUE(ldk_script_from_tml((const char *)original.data, &loaded, &result));
  LDKScriptFingerprint identity = ldki_script_fingerprint(&loaded);
  LDKScriptUnit unit = {.source_size = identity.size, .source_hash = identity.hash};
  LDKScriptUnit legacy = {.source_size = (u32)original.size,
      .source_hash = x_cstr_hash((const char *)original.data)};
  ASSERT_TRUE(ldki_script_unit_source_matches(&unit, (const char *)original.data, original.size));
  ASSERT_FALSE(ldki_script_unit_source_matches(&legacy, (const char *)original.data, original.size));

  loaded.nodes[0].x += 150.25f;
  loaded.nodes[1].y -= 600.0f;
  ASSERT_TRUE(ldk_script_reserve_groups(&loaded, 1));
  loaded.group_count = 1;
  loaded.groups[0] = (LDKScriptGroup){.id = 90, .folded = true, .title = "Visual only",
      .description = "x: 999 is not a node coordinate here"};
  loaded.nodes[2].editor_group = 90;
  loaded.editor_next_id = 100;
  ASSERT_TRUE(s_test_graph_bytes(&loaded, &result, &edited));
  ASSERT_TRUE(ldki_script_unit_source_matches(&unit, (const char *)edited.data, edited.size));
  ASSERT_FALSE(ldki_script_unit_source_matches(&legacy, (const char *)edited.data, edited.size));
  free(edited.data); edited = (ScriptTestBytes){0};

  /* A reachable constant change and a link change must invalidate the unit. */
  loaded.nodes[1].value = 42.0f;
  ASSERT_TRUE(s_test_graph_bytes(&loaded, &result, &edited));
  ASSERT_FALSE(ldki_script_unit_source_matches(&unit, (const char *)edited.data, edited.size));
  free(edited.data); edited = (ScriptTestBytes){0};
  loaded.nodes[1].value = 21.0f;
  loaded.links[3].from_node = 2;
  ASSERT_TRUE(s_test_graph_bytes(&loaded, &result, &edited));
  ASSERT_FALSE(ldki_script_unit_source_matches(&unit, (const char *)edited.data, edited.size));
  ASSERT_FALSE(ldki_script_unit_source_matches(&unit, "invalid", 7));

  free(original.data);
  free(edited.data);
  ldk_script_clear(&loaded);
  ldk_script_clear(&graph);
  return 0;
}

static int test_script_empty_roundtrip(void)
{
  LDKScript graph = {0};
  LDKScript loaded = {0};
  LDKScriptResult result = {0};
  const char *path = "ldk_script_empty_roundtrip_test.script";
  char text[1024];

  ASSERT_TRUE(ldk_script_save_file(path, &graph, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  size_t size = fread(text, 1, sizeof(text) - 1u, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_EQ(loaded.node_count, 0u);
  ASSERT_EQ(loaded.link_count, 0u);
  ASSERT_EQ(loaded.variable_count, 0u);
  ldk_script_clear(&loaded);
  return 0;
}

static int test_script_roundtrip(void)
{
  static LDKScript graph, loaded;
  ASSERT_TRUE(s_example(&graph));
  ASSERT_TRUE(s_fixture_reset(&loaded));
  LDKScriptResult result;
  const char *path = "ldk_script_roundtrip_test.script";
  char text[8192];
  ASSERT_TRUE(ldk_script_save_file(path, &graph, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  size_t size = fread(text, 1, sizeof(text) - 1, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_EQ(loaded.node_count, graph.node_count);
  ASSERT_EQ(loaded.link_count, graph.link_count);
  for (u32 i = 0; i < graph.node_count; ++i)
  {
    ASSERT_EQ(loaded.nodes[i].id, graph.nodes[i].id);
    ASSERT_EQ(loaded.nodes[i].kind, graph.nodes[i].kind == LDK_SCRIPT_NODE_SCENE_START ?
        LDK_SCRIPT_NODE_ON_EVENT : graph.nodes[i].kind);
    if (graph.nodes[i].kind == LDK_SCRIPT_NODE_SCENE_START)
    {
      const LDKFunctionMeta *meta = ldk_script_node_event(&loaded.nodes[i]);
      ASSERT_TRUE(meta && !strcmp(meta->name, LDK_EVENT_SCENE_START_NAME));
    }
    ASSERT_TRUE(loaded.nodes[i].x == graph.nodes[i].x);
    ASSERT_TRUE(loaded.nodes[i].y == graph.nodes[i].y);
    ASSERT_TRUE(loaded.nodes[i].value == graph.nodes[i].value);
  }
  for (u32 i = 0; i < graph.link_count; ++i)
    ASSERT_TRUE(memcmp(&graph.links[i], &loaded.links[i], sizeof(LDKScriptLink)) == 0);
  ldk_script_clear(&graph);
  ldk_script_clear(&loaded);
  return 0;
}

static int test_script_editor_groups(void)
{
  LDKScript graph = {0}, copy = {0}, loaded = {0};
  LDKScriptResult result = {0};
  ASSERT_TRUE(s_example(&graph));
  ASSERT_TRUE(ldk_script_reserve_groups(&graph, 2u));
  graph.group_count = 2u;
  graph.groups[0] = (LDKScriptGroup){.id = 20u, .folded = true,
      .title = "Calculate", .description = "Data and computation"};
  graph.groups[1] = (LDKScriptGroup){.id = 21u, .title = "Output",
      .description = ""};
  graph.nodes[1].editor_group = 20u;
  graph.nodes[2].editor_group = 20u;
  graph.nodes[3].editor_group = 21u;
  ASSERT_TRUE(ldk_script_validate(&graph, &result));
  ASSERT_TRUE(ldk_script_copy(&copy, &graph));
  ASSERT_TRUE(copy.groups != graph.groups);
  ldk_script_clear(&graph);
  ASSERT_EQ(copy.group_count, 2u);
  ASSERT_EQ(copy.nodes[2].editor_group, 20u);
  ASSERT_TRUE(copy.groups[0].folded);
  const char *path = "ldk_script_editor_groups_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, &copy, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text)-1u, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_EQ(loaded.group_count, 2u);
  ASSERT_EQ(loaded.nodes[0].editor_group, 0u);
  ASSERT_EQ(loaded.nodes[1].editor_group, 20u);
  ASSERT_EQ(loaded.nodes[3].editor_group, 21u);
  ASSERT_TRUE(loaded.groups[0].folded);
  ASSERT_FALSE(loaded.groups[1].folded);
  ASSERT_TRUE(!strcmp(loaded.groups[0].title, "Calculate"));
  ASSERT_TRUE(!strcmp(loaded.groups[0].description, "Data and computation"));
  ASSERT_TRUE(!strcmp(loaded.groups[1].title, "Output"));
  ASSERT_EQ(loaded.groups[1].description[0], 0);
  ASSERT_EQ(loaded.link_count, copy.link_count);
  ASSERT_TRUE(!memcmp(loaded.links, copy.links, copy.link_count * sizeof(*copy.links)));
  loaded.nodes[1].editor_group = 99u;
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  loaded.nodes[1].editor_group = 20u;
  loaded.groups[1].id = 20u;
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  ldk_script_clear(&copy);
  ldk_script_clear(&loaded);
  return 0;
}

typedef struct TestPrints
{
  u32 count;
  u32 expected;
} TestPrints;

static void s_observe(XLogLevel level, const char *message, void *user)
{
  TestPrints *prints = user;
  if (level == XLOG_LEVEL_INFO && strstr(message, "[Script] Print:"))
  {
    ++prints->count;
    if (strstr(message, "[Script] Print: 42\n")) ++prints->expected;
  }
}

static int test_script_execute(void)
{
  static LDKScript script;
  ASSERT_TRUE(s_example(&script));
  script.nodes[4] = (LDKScriptNode){9, LDK_SCRIPT_NODE_PRINT, 520, 140, 0};
  script.node_count++;
  script.nodes[script.node_count++] = (LDKScriptNode){.id = 12, .kind = LDK_SCRIPT_NODE_SEQUENCE};
  script.links[0].from_node = 12;
  script.links[0].from_pin = LDK_SCRIPT_PIN_SEQUENCE_FIRST;
  script.links[4] = (LDKScriptLink){10, 12, LDK_SCRIPT_PIN_SEQUENCE_FIRST + 1u, 9, LDK_SCRIPT_PIN_EXEC_IN};
  script.links[6] = (LDKScriptLink){13, 1, LDK_SCRIPT_PIN_EXEC_OUT, 12, LDK_SCRIPT_PIN_EXEC_IN};
  script.links[5] = (LDKScriptLink){11, 3, LDK_SCRIPT_PIN_FLOAT_OUT, 9, LDK_SCRIPT_PIN_FLOAT_A};
  script.link_count += 3;
  if (s_test_fixture_run(&script))
  {
    XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
    XLogger saved = *logger;
    TestPrints prints = {0};
    logger->outputs = XLOG_OUTPUT_NONE;
    logger->level = XLOG_LEVEL_INFO;
    logger->listener = s_observe;
    logger->listener_user = &prints;
    LDKScriptResult result;
    bool ok = s_test_scene_start(&script, &result);
    *logger = saved;
    ASSERT_TRUE(ok);
    ASSERT_EQ(prints.count, 2u);
    ASSERT_EQ(prints.expected, 2u);
  }
  ldk_script_clear(&script);
  return 0;
}

static int test_script_invalid(void)
{
  static LDKScript graph;
  ASSERT_TRUE(s_example(&graph));
  LDKScriptResult result;
  graph.links[0].to_node = 999;
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  ASSERT_TRUE(s_example(&graph));
  graph.links[0].from_pin = LDK_SCRIPT_PIN_FLOAT_OUT;
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  ASSERT_TRUE(s_example(&graph));
  graph.links[2].to_pin = LDK_SCRIPT_PIN_FLOAT_A;
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  ASSERT_TRUE(s_example(&graph));
  graph.nodes[4] = (LDKScriptNode){9, LDK_SCRIPT_NODE_ADD, 0, 0, 0};
  graph.node_count++;
  graph.links[1].from_node = 9;
  graph.links[4] = (LDKScriptLink){10, 3, LDK_SCRIPT_PIN_FLOAT_OUT, 9, LDK_SCRIPT_PIN_FLOAT_A};
  graph.link_count++;
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  ASSERT_TRUE(strstr(result.error, "cycle") != NULL);
  ASSERT_TRUE(s_example(&graph));
  ASSERT_FALSE(ldk_script_from_tml("script:\n  version: 999\n", &graph, &result));
  ASSERT_EQ(graph.node_count, 4u);
  ASSERT_TRUE(ldk_script_from_tml("script:\n  version: 1\n  nodes:\n  links:\n", &graph, &result));
  ASSERT_EQ(graph.node_count, 0u);
  if (s_test_fixture_run(&graph))
  {
    ASSERT_TRUE(s_test_scene_start(&graph, &result));
  }
  ASSERT_TRUE(ldk_script_from_tml("script:\n  version: 2\n  nodes:\n  links:\n", &graph, &result));
  ASSERT_EQ(graph.variable_count, 0u);
  ldk_script_clear(&graph);
  return 0;
}

static bool s_native_node(LDKScriptNode *node, u32 id, const char *name)
{
  const LDKFunctionMeta *meta = ldk_script_callable_find(name);
  if (!meta) return false;
  *node = (LDKScriptNode){.id = id, .kind = LDK_SCRIPT_NODE_FUNCTION,
      .signature = meta->signature};
  snprintf(node->function, sizeof(node->function), "%s", name);
  return true;
}

static int test_script_reflected_functions(void)
{
  const LDKFunctionMeta *lerp = ldk_function_metadata_find("float_lerp");
  ASSERT_TRUE(lerp != NULL && lerp->pure);
  ASSERT_EQ(lerp->parameter_count, 3u);
  if (!s_test_collecting)
  {
    LDKFunctionValue args[] = {
        {.type = LDK_FIELD_FLOAT, .f32 = 0.0f},
        {.type = LDK_FIELD_FLOAT, .f32 = 84.0f},
        {.type = LDK_FIELD_FLOAT, .f32 = 0.5f},
    };
    LDKFunctionValue result_value;
    ASSERT_TRUE(ldk_function_invoke(lerp, args, 3u, &result_value));
    ASSERT_EQ(result_value.type, LDK_FIELD_FLOAT);
    ASSERT_TRUE(result_value.f32 == 42.0f);
    ASSERT_FALSE(ldk_function_invoke(lerp, args, 2u, &result_value));
    args[1].type = LDK_FIELD_ENTITY;
    ASSERT_FALSE(ldk_function_invoke(lerp, args, 3u, &result_value));
    const LDKFunctionMeta *make = ldk_function_metadata_find("vec3_make");
    const LDKFunctionMeta *dot = ldk_function_metadata_find("vec3_dot");
    ASSERT_TRUE(make != NULL && make->pure && dot != NULL && dot->pure);
    args[0] = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = 1.0f};
    args[1] = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = 2.0f};
    args[2] = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = 3.0f};
    ASSERT_TRUE(ldk_function_invoke(make, args, 3u, &result_value));
    ASSERT_EQ(result_value.type, LDK_FIELD_VEC3);
    args[0] = result_value;
    args[1] = result_value;
    ASSERT_TRUE(ldk_function_invoke(dot, args, 2u, &result_value));
    ASSERT_TRUE(result_value.f32 == 14.0f);
  }

  static LDKScript graph;
  ASSERT_TRUE(s_fixture_reset(&graph));
  graph.nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph.nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_FLOAT, 0, 0, 0.0f};
  graph.nodes[2] = (LDKScriptNode){3, LDK_SCRIPT_NODE_FLOAT, 0, 0, 84.0f};
  graph.nodes[3] = (LDKScriptNode){4, LDK_SCRIPT_NODE_FLOAT, 0, 0, 0.5f};
  ASSERT_TRUE(s_native_node(&graph.nodes[4], 5, "float_lerp"));
  graph.nodes[5] = (LDKScriptNode){6, LDK_SCRIPT_NODE_PRINT};
  graph.nodes[6] = (LDKScriptNode){.id = 7, .kind = LDK_SCRIPT_NODE_STRING};
  snprintf(graph.nodes[6].string, sizeof(graph.nodes[6].string), "asset/quoted\"path\\\n.prefab");
  graph.node_count = 7;
  graph.links[0] = (LDKScriptLink){8, 1, LDK_SCRIPT_PIN_EXEC_OUT, 6, LDK_SCRIPT_PIN_EXEC_IN};
  for (u32 i = 0; i < 3; ++i)
    graph.links[i + 1] = (LDKScriptLink){9 + i, 2 + i, LDK_SCRIPT_PIN_FLOAT_OUT, 5, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + i};
  graph.links[4] = (LDKScriptLink){12, 5, LDK_SCRIPT_PIN_FUNCTION_RESULT, 6, LDK_SCRIPT_PIN_FLOAT_A};
  graph.link_count = 5;
  LDKScriptResult result;
  ASSERT_TRUE(ldk_script_validate(&graph, &result));
  const char *path = "ldk_script_reflected_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, &graph, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  static LDKScript loaded;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_TRUE(strcmp(loaded.nodes[4].function, "float_lerp") == 0);
  ASSERT_EQ(loaded.nodes[4].signature, lerp->signature);
  ASSERT_TRUE(strcmp(loaded.nodes[6].string, graph.nodes[6].string) == 0);
  if (s_test_fixture_run(&loaded))
  {
    XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
    XLogger saved = *logger;
    TestPrints prints = {0};
    logger->outputs = XLOG_OUTPUT_NONE;
    logger->level = XLOG_LEVEL_INFO;
    logger->listener = s_observe;
    logger->listener_user = &prints;
    bool ok = s_test_scene_start(&loaded, &result);
    *logger = saved;
    ASSERT_TRUE(ok);
    ASSERT_EQ(prints.expected, 1u);
  }
  ++loaded.nodes[4].signature;
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  ASSERT_TRUE(ldk_script_copy(&loaded, &graph));
  loaded.links[1].from_node = 7;
  loaded.links[1].from_pin = LDK_SCRIPT_PIN_STRING_OUT;
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  ASSERT_TRUE(ldk_script_copy(&loaded, &graph));
  loaded.links[1] = loaded.links[--loaded.link_count];
  if (s_test_fixture_run(&loaded))
  {
    ASSERT_TRUE(s_test_scene_start(&loaded, &result));
  }
  snprintf(loaded.nodes[4].literals[0], LDK_SCRIPT_LITERAL_CAPACITY, "not a float");
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  ldk_script_clear(&graph);
  ldk_script_clear(&loaded);
  return 0;
}

static int test_script_reflected_effect_order(void)
{
  static LDKScript graph;
  ASSERT_TRUE(s_fixture_reset(&graph));
  graph.nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  ASSERT_TRUE(s_native_node(&graph.nodes[1], 2, "ldk_audio_master_volume_get"));
  graph.nodes[2] = (LDKScriptNode){3, LDK_SCRIPT_NODE_PRINT};
  graph.node_count = 3;
  graph.links[0] = (LDKScriptLink){4, 1, LDK_SCRIPT_PIN_EXEC_OUT, 3, LDK_SCRIPT_PIN_EXEC_IN};
  graph.links[1] = (LDKScriptLink){5, 2, LDK_SCRIPT_PIN_FUNCTION_RESULT, 3, LDK_SCRIPT_PIN_FLOAT_A};
  graph.link_count = 2;
  LDKScriptResult result;
  ASSERT_TRUE(ldk_script_validate(&graph, &result));
  /* An effectful function must execute before its result is consumed.
   * Native lowering rejects this graph; it must not enter the positive bundle. */
  const char *path = LDK_TEST_DIR "/rejected_effect_order.script";
  const char *output = LDK_TEST_DIR "/rejected_effect_order.c";
  ASSERT_TRUE(ldk_script_save_file(path, &graph, &result));
  remove(output);
  remove(LDK_TEST_DIR "/rejected_effect_order.h");
  ASSERT_TRUE(s_test_process_expect(LDK_TEST_COMPILER,
      "--inputs \"" LDK_TEST_INPUTS "\" --emit-c \"" LDK_TEST_DIR
      "/rejected_effect_order.script\" \"" LDK_TEST_DIR
      "/rejected_effect_order.c\" --name rejected_effect_order",
      "node 2 (Function): execution result is not available in this lexical scope"));
  ScriptTestBytes generated = {0};
  bool emitted = s_test_read(output, &generated);
  free(generated.data);
  ASSERT_FALSE(emitted);
  generated = (ScriptTestBytes){0};
  emitted = s_test_read(LDK_TEST_DIR "/rejected_effect_order.h", &generated);
  free(generated.data);
  ASSERT_FALSE(emitted);
  remove(path);
  const LDKFunctionMeta *load = ldk_function_metadata_find("ldk_asset_manager_prefab_load_shared");
  ASSERT_TRUE(load != NULL);
  ASSERT_EQ(load->parameter_count, 1u);
  ASSERT_EQ(load->parameters[0].type, LDK_FIELD_STRING);
  ASSERT_EQ(load->return_type, LDK_FIELD_ASSET_PREFAB);
  ldk_script_clear(&graph);
  return 0;
}

static int test_script_inline_literals(void)
{
  static LDKScript graph, loaded;
  ASSERT_TRUE(s_fixture_reset(&graph));
  LDKScriptResult result;
  graph.nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph.nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_PRINT};
  ASSERT_TRUE(s_native_node(&graph.nodes[2], 3, "vec3_dot"));
  strcpy(graph.nodes[2].literals[0], "1, 2, 3");
  strcpy(graph.nodes[2].literals[1], "1, 4, 11");
  graph.node_count = 3;
  graph.links[0] = (LDKScriptLink){4, 1, LDK_SCRIPT_PIN_EXEC_OUT, 2, LDK_SCRIPT_PIN_EXEC_IN};
  graph.links[1] = (LDKScriptLink){5, 3, LDK_SCRIPT_PIN_FUNCTION_RESULT, 2, LDK_SCRIPT_PIN_FLOAT_A};
  graph.link_count = 2;
  ASSERT_TRUE(ldk_script_save_file("ldk_script_inline_test.script", &graph, &result));
  FILE *file = fopen("ldk_script_inline_test.script", "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1, file);
  fclose(file);
  remove("ldk_script_inline_test.script");
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_TRUE(strcmp(loaded.nodes[2].literals[0], "1, 2, 3") == 0);
  ASSERT_TRUE(ldk_script_reserve(&loaded, loaded.node_count + 1u,
      loaded.link_count, loaded.variable_count));
  XLogger *logger = NULL;
  XLogger saved = {0};
  TestPrints prints = {0};
  if (!s_test_collecting)
  {
    logger = ldk_module_get(LDK_MODULE_LOG);
    saved = *logger;
    logger->outputs = XLOG_OUTPUT_NONE;
    logger->level = XLOG_LEVEL_INFO;
    logger->listener = s_observe;
    logger->listener_user = &prints;
  }
  bool ok = true;
  if (s_test_fixture_run(&loaded)) ok = s_test_scene_start(&loaded, &result);
  /* A linked input overrides its stored literal; removing it restores the literal. */
  loaded.nodes[3] = (LDKScriptNode){6, LDK_SCRIPT_NODE_FLOAT, 0, 0, 43};
  loaded.node_count++;
  loaded.links[1] = (LDKScriptLink){7, 6, LDK_SCRIPT_PIN_FLOAT_OUT, 2, LDK_SCRIPT_PIN_FLOAT_A};
  strcpy(loaded.nodes[1].literals[0], "42");
  if (s_test_fixture_run(&loaded)) ok = ok && s_test_scene_start(&loaded, &result);
  loaded.link_count--;
  if (s_test_fixture_run(&loaded)) ok = ok && s_test_scene_start(&loaded, &result);
  if (!s_test_collecting)
  {
    *logger = saved;
    ASSERT_TRUE(ok);
    ASSERT_EQ(prints.count, 3u);
    ASSERT_EQ(prints.expected, 2u);
  }
  LDKFunctionValue value;
  ASSERT_FALSE(ldk_script_literal_parse(LDK_FIELD_VEC3, "1, 2", &value));
  ASSERT_FALSE(ldk_script_literal_parse(LDK_FIELD_FLOAT, "NaN", &value));
  ASSERT_FALSE(ldk_script_literal_parse(LDK_FIELD_U32, "-1", &value));
  ASSERT_TRUE(ldk_script_literal_parse(LDK_FIELD_U64, "18446744073709551615", &value));
  ASSERT_TRUE(value.uint64 == UINT64_MAX);
  ASSERT_TRUE(ldk_script_literal_parse(LDK_FIELD_U64, "4294967297", &value));
  ASSERT_TRUE(value.uint64 == UINT64_C(4294967297));
  ASSERT_FALSE(ldk_script_literal_parse(LDK_FIELD_U64, "18446744073709551616", &value));
  ASSERT_FALSE(ldk_script_literal_parse(LDK_FIELD_U64, "-1", &value));
  ASSERT_TRUE(ldk_script_literal_parse(LDK_FIELD_QUAT, "", &value));
  ASSERT_TRUE(value.quat.w == 1.0f);
  ldk_script_clear(&graph);
  ldk_script_clear(&loaded);
  return 0;
}

static int test_script_multiple_outputs(void)
{
  const LDKFunctionMeta *make = ldk_function_metadata_find("mat4_make");
  const LDKFunctionMeta *decompose = ldk_function_metadata_find("mat4_decompose");
  const LDKFunctionMeta *inverse = ldk_function_metadata_find("mat4_inverse_full");
  ASSERT_TRUE(make && decompose && inverse);
  ASSERT_EQ(make->parameter_count, 16u);
  ASSERT_EQ(decompose->output_count, 3u);
  if (!s_test_collecting)
  {
    LDKFunctionValue args[LDK_FUNCTION_PARAMETER_CAPACITY] = {0};
    LDKFunctionValue out[LDK_FUNCTION_OUTPUT_CAPACITY];
    for (u32 i = 0; i < 16u; ++i)
      args[i] = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = (i % 5 == 0) ? 1.0f : 0.0f};
    ASSERT_TRUE(ldk_function_invoke(make, args, 16u, &out[0]));
    ASSERT_EQ(out[0].type, LDK_FIELD_MAT4);
    args[0] = out[0];
    ASSERT_FALSE(ldk_function_invoke(decompose, args, 1u, &out[0]));
    ASSERT_FALSE(ldk_function_invoke_outputs(decompose, args, 1u, out, 3u));
    ASSERT_TRUE(ldk_function_invoke_outputs(decompose, args, 1u, out, LDK_FUNCTION_OUTPUT_CAPACITY));
    ASSERT_EQ(out[0].type, LDK_FIELD_VOID);
    ASSERT_EQ(out[1].type, LDK_FIELD_VEC3);
    ASSERT_EQ(out[2].type, LDK_FIELD_QUAT);
    ASSERT_EQ(out[3].type, LDK_FIELD_VEC3);
    ASSERT_TRUE(out[3].vec3.x == 1.0f && out[3].vec3.y == 1.0f && out[3].vec3.z == 1.0f);
    ASSERT_TRUE(ldk_function_invoke_outputs(inverse, args, 1u, out, LDK_FUNCTION_OUTPUT_CAPACITY));
    ASSERT_EQ(out[1].type, LDK_FIELD_BOOL);
    ASSERT_TRUE(out[1].boolean);
  }

  static LDKScript graph;
  ASSERT_TRUE(s_fixture_reset(&graph));
  graph.nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph.nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_PRINT};
  ASSERT_TRUE(s_native_node(&graph.nodes[2], 3, "mat4_identity"));
  ASSERT_TRUE(s_native_node(&graph.nodes[3], 4, "mat4_decompose"));
  ASSERT_TRUE(s_native_node(&graph.nodes[4], 5, "vec3_dot"));
  strcpy(graph.nodes[4].literals[1], "14, 14, 14");
  graph.node_count = 5;
  graph.links[0] = (LDKScriptLink){6, 1, LDK_SCRIPT_PIN_EXEC_OUT, 2, LDK_SCRIPT_PIN_EXEC_IN};
  graph.links[1] = (LDKScriptLink){7, 3, LDK_SCRIPT_PIN_FUNCTION_RESULT, 4, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT};
  graph.links[2] = (LDKScriptLink){8, 4, LDK_SCRIPT_PIN_FUNCTION_RESULT + 3u, 5, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT};
  graph.links[3] = (LDKScriptLink){9, 5, LDK_SCRIPT_PIN_FUNCTION_RESULT, 2, LDK_SCRIPT_PIN_FLOAT_A};
  graph.link_count = 4;
  LDKScriptResult result;
  if (s_test_fixture_run(&graph))
  {
    XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
    XLogger saved = *logger;
    TestPrints prints = {0};
    logger->outputs = XLOG_OUTPUT_NONE;
    logger->level = XLOG_LEVEL_INFO;
    logger->listener = s_observe;
    logger->listener_user = &prints;
    bool ok = s_test_scene_start(&graph, &result);
    *logger = saved;
    ASSERT_TRUE(ok);
    ASSERT_EQ(prints.expected, 1u);
  }
  const LDKFunctionMeta *transform = ldk_function_metadata_find("ldk_transform_get_local_position");
  ASSERT_TRUE(transform && !transform->pure && transform->output_count == 1u);
  ASSERT_EQ(transform->outputs[0].type, LDK_FIELD_VEC3);
  ldk_script_clear(&graph);
  return 0;
}

static int test_script_bounded_arrays(void)
{
  const LDKTypeRef points = LDK_TYPE_ARRAY_OF(LDK_FIELD_VEC3);
  const LDKTypeRef indices = LDK_TYPE_ARRAY_OF(LDK_FIELD_U32);
  LDKFunctionValue value = {0};
  ASSERT_TRUE(ldk_script_literal_parse(points, "1,2,3; 4,5,6", &value));
  ASSERT_EQ(value.vec3_array.count, 2u);
  ASSERT_TRUE(value.vec3_array.values[1].z == 6.0f);
  ASSERT_TRUE(ldk_script_literal_parse(indices, "0, 1, 4294967295", &value));
  ASSERT_EQ(value.u32_array.count, 3u);
  ASSERT_EQ(value.u32_array.values[2], UINT32_MAX);
  ASSERT_FALSE(ldk_script_literal_parse(indices, "0,-1", &value));
  ASSERT_FALSE(ldk_script_literal_parse(indices, "1,,3", &value));
  ASSERT_FALSE(ldk_script_literal_parse(indices, "1,2,3,4,5,6,7,8,9", &value));
  ASSERT_FALSE(ldk_script_literal_parse(points, "1,2;3,4,5", &value));
  ASSERT_FALSE(ldk_script_literal_parse(points, "1,2,3;", &value));
  ASSERT_TRUE(ldk_script_literal_parse(LDK_TYPE_ARRAY_OF(LDK_FIELD_BOOL),
      "true, false", &value));
  ASSERT_TRUE(value.bool_array.values[0] && !value.bool_array.values[1]);
  return 0;
}

static int test_script_array_literal_format(void)
{
  const struct
  {
    LDKFieldType element;
    const char *text;
  } cases[] = {
      {LDK_FIELD_BOOL, "true, false"},
      {LDK_FIELD_I32, "-2147483648, 42"},
      {LDK_FIELD_U32, "0, 4294967295"},
      {LDK_FIELD_U64, "1, 18446744073709551615"},
      {LDK_FIELD_FLOAT, "1, 2, 3, 4, 5, 6, 7, 8"},
      {LDK_FIELD_VEC2, "1, 2; 3, 4"},
      {LDK_FIELD_VEC3, "1, 2, 3; 4, 5, 6"},
      {LDK_FIELD_VEC4, "1, 2, 3, 4; 5, 6, 7, 8"},
      {LDK_FIELD_QUAT, "0, 0, 0, 1; 0, 1, 0, 0"},
  };
  LDKFunctionValue value = {0};
  char text[LDK_SCRIPT_LITERAL_CAPACITY];
  for (u32 i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
  {
    LDKTypeRef type = LDK_TYPE_ARRAY_OF(cases[i].element);
    ASSERT_TRUE(ldk_script_literal_parse(type, cases[i].text, &value));
    ASSERT_TRUE(ldk_script_literal_format(&value, text, sizeof(text)));
    ASSERT_TRUE(!strcmp(text, cases[i].text));
    ASSERT_FALSE(ldk_script_literal_format(&value, text, strlen(text)));
    ASSERT_TRUE(!strcmp(text, cases[i].text));
  }
  value.quat_array.count = 0;
  ASSERT_FALSE(ldk_script_literal_format(&value, text, sizeof(text)));
  value.quat_array.count = LDK_FUNCTION_ARRAY_CAPACITY + 1u;
  ASSERT_FALSE(ldk_script_literal_format(&value, text, sizeof(text)));
  value.quat_array.count = 1;
  value.quat_array.values[0].x = NAN;
  ASSERT_FALSE(ldk_script_literal_format(&value, text, sizeof(text)));
  return 0;
}

static int test_script_indexed_inputs(void)
{
  LDKScript graph = {0};
  LDKScriptResult result = {0};
  ASSERT_TRUE(s_fixture_reset(&graph));
  graph.node_count = 1u;
  LDKScriptNode *node = graph.nodes;
  ASSERT_TRUE(s_native_node(node, 1u, "ldk_script_timer_start"));
  LDKTypeRef type;
  ASSERT_TRUE(ldk_script_node_input_type(node, 2u, &type));
  ASSERT_EQ(type, LDK_FIELD_STRING);
  ASSERT_EQ(ldk_script_node_input_index(node, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + 2u), 2u);
  ASSERT_EQ(ldk_script_node_input_index(node, LDK_SCRIPT_PIN_EXEC_IN), UINT32_MAX);
  ASSERT_EQ(ldk_script_node_input_index(node, LDK_SCRIPT_PIN_FUNCTION_RESULT), UINT32_MAX);
  LDKScriptNode window = {.kind = LDK_SCRIPT_NODE_UI_WINDOW};
  u32 rect = ldk_script_variadic_pin(1u);
  ASSERT_EQ(ldk_script_node_input_index(&window, ldk_script_pin_child(rect, 2u)), 1u);
  ASSERT_EQ(ldk_script_node_input_index(&window, ldk_script_variadic_pin(2u)), 2u);
  ASSERT_EQ(ldk_script_node_input_index(&window, LDK_SCRIPT_PIN_EXEC_IN), UINT32_MAX);
  strcpy(node->string, "invalid");
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  node->string[0] = 0;
  strcpy(node->literals[2], "tag");
  ASSERT_TRUE(ldk_script_validate(&graph, &result));
  const char *keys[] = {"input_string", "input_float_array", "input_quat_array"};
  for (u32 i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i)
  {
    char text[256];
    snprintf(text, sizeof(text),
        "script:\n  version: 11\n  nodes:\n    - id: 1\n      kind: \"Print\"\n"
        "      x: 0\n      y: 0\n      %s: \"1\"\n  links:\n", keys[i]);
    ASSERT_FALSE(ldk_script_from_tml(text, &graph, &result));
    ASSERT_TRUE(strstr(result.error, "input_N") != NULL);
    ASSERT_TRUE(graph.nodes == node && !strcmp(node->literals[2], "tag"));
  }
  ldk_script_clear(&graph);
  return 0;
}

static int test_script_array_inputs(void)
{
  const LDKFunctionMeta *meta = ldk_function_metadata_find("quat_interpolate");
  ASSERT_TRUE(meta && meta->pure && meta->parameter_count == 2u);
  LDKFunctionValue args[2], value;
  ASSERT_TRUE(ldk_script_literal_parse(LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT),
      "0,0,0,1;0,0,0,1", &args[0]));
  ASSERT_TRUE(ldk_script_literal_parse(LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT), "0.5, 0.5", &args[1]));
  ASSERT_TRUE(ldk_function_invoke(meta, args, 2u, &value));
  ASSERT_EQ(value.type, LDK_FIELD_QUAT);
  ASSERT_TRUE(value.quat.w == 1.0f);
  args[1].float_array.count = 1u;
  ASSERT_FALSE(ldk_function_invoke(meta, args, 2u, &value));
  args[0].quat_array.count = LDK_FUNCTION_ARRAY_CAPACITY + 1u;
  args[1].float_array.count = args[0].quat_array.count;
  ASSERT_FALSE(ldk_function_invoke(meta, args, 2u, &value));
  ASSERT_FALSE(ldk_script_literal_parse(LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT),
      "1,2,3,4,5,6,7,8,9", &value));
  ASSERT_FALSE(ldk_script_literal_parse(LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT),
      "0,0,1;0,0,0,1", &value));
  static LDKScript graph, loaded;
  ASSERT_TRUE(s_fixture_reset(&graph));
  ASSERT_TRUE(s_native_node(&graph.nodes[0], 1, "quat_interpolate"));
  strcpy(graph.nodes[0].literals[0], "0,0,0,1;0,0,0,1");
  strcpy(graph.nodes[0].literals[1], "0.5, 0.5");
  graph.node_count = 1;
  LDKScriptResult result;
  ASSERT_TRUE(ldk_script_save_file("ldk_script_array_test.script", &graph, &result));
  FILE *file = fopen("ldk_script_array_test.script", "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1, file);
  fclose(file);
  remove("ldk_script_array_test.script");
  text[size] = 0;
  ASSERT_TRUE(strstr(text, "input_0:") && strstr(text, "input_1:"));
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_TRUE(strcmp(loaded.nodes[0].literals[0], graph.nodes[0].literals[0]) == 0);
  ASSERT_TRUE(strcmp(loaded.nodes[0].literals[1], graph.nodes[0].literals[1]) == 0);
  ldk_script_clear(&graph);
  ldk_script_clear(&loaded);
  return 0;
}

static int test_script_ecs_catalog(void)
{
  const LDKFunctionMeta *lookup = ldk_function_metadata_find("ldk_ecs_system_find_by_name");
  const LDKFunctionMeta *start = ldk_function_metadata_find("ldk_ecs_system_start");
  const LDKFunctionMeta *entity = ldk_function_metadata_find("ldk_ecs_entity_find_by_name");
  const LDKFunctionMeta *camera = ldk_function_metadata_find("ldk_camera_get_view_matrix");
  ASSERT_TRUE(lookup && start && entity && camera);
  ASSERT_EQ(lookup->return_type, LDK_FIELD_U64);
  ASSERT_EQ(lookup->parameters[0].type, LDK_FIELD_STRING);
  ASSERT_EQ(start->parameters[0].type, LDK_FIELD_U64);
  ASSERT_EQ(entity->return_type, LDK_FIELD_ENTITY);
  ASSERT_EQ(camera->output_count, 1u);
  ASSERT_EQ(camera->outputs[0].type, LDK_FIELD_MAT4);
  ASSERT_FALSE(lookup->pure || start->pure || entity->pure || camera->pure);

  static LDKScript graph, loaded;
  ASSERT_TRUE(s_fixture_reset(&graph));
  ASSERT_TRUE(s_fixture_reset(&loaded));
  LDKScriptResult result;
  graph.nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  ASSERT_TRUE(s_native_node(&graph.nodes[1], 2, "ldk_ecs_system_start"));
  strcpy(graph.nodes[1].literals[0], "18446744073709551615");
  graph.node_count = 2;
  graph.links[0] = (LDKScriptLink){3, 1, LDK_SCRIPT_PIN_EXEC_OUT, 2, LDK_SCRIPT_PIN_EXEC_IN};
  graph.link_count = 1;
  const char *path = "ldk_script_u64_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, &graph, &result));
  char text[8192];
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  size_t size = fread(text, 1, sizeof(text) - 1, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_TRUE(strcmp(loaded.nodes[1].literals[0], graph.nodes[1].literals[0]) == 0);
  ldk_script_clear(&graph);
  ldk_script_clear(&loaded);
  return 0;
}

typedef struct ScriptLoopPrints
{
  float values[32];
  u32 count;
} ScriptLoopPrints;

static void s_loop_observe(XLogLevel level, const char *message, void *user)
{
  ScriptLoopPrints *prints = user;
  const char *value = strstr(message, "[Script] Print:");
  if (level == XLOG_LEVEL_INFO && value && prints->count < 32u)
    prints->values[prints->count++] = strtof(value + strlen("[Script] Print:"), NULL);
}

static bool s_run_loop(const LDKScript *graph, LDKScriptResult *result, ScriptLoopPrints *prints)
{
  XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
  XLogger saved = *logger;
  logger->outputs = XLOG_OUTPUT_NONE;
  logger->level = XLOG_LEVEL_INFO;
  logger->listener = s_loop_observe;
  logger->listener_user = prints;
  bool ok = s_test_scene_start(graph, result);
  *logger = saved;
  return ok;
}

static int test_script_compound_members(void)
{
  const struct { LDKTypeRef type; const char *literal; u32 count, width; } cases[] = {
      {LDK_FIELD_VEC2, "1,2", 2u, 1u}, {LDK_FIELD_VEC3, "1,2,3", 3u, 1u},
      {LDK_FIELD_VEC4, "1,2,3,4", 4u, 1u}, {LDK_FIELD_QUAT, "1,2,3,4", 4u, 1u},
      {LDK_FIELD_MAT2, "1,2,3,4", 2u, 2u},
      {LDK_FIELD_MAT3, "1,2,3,4,5,6,7,8,9", 3u, 3u},
      {LDK_FIELD_MAT4, "1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16", 4u, 4u},
      {LDK_FIELD_QUATDUAL, "1,2,3,4,5,6,7,8", 2u, 4u},
  };
  u32 root = LDK_SCRIPT_PIN_FLOAT_OUT;
  for (u32 i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
  {
    LDKScriptNode node = {.kind = LDK_SCRIPT_NODE_VARIABLE_GET, .variable_type = cases[i].type};
    LDKFunctionValue value;
    ASSERT_TRUE(ldk_script_literal_parse(cases[i].type, cases[i].literal, &value));
    ASSERT_EQ(ldk_script_type_member_count(value.type), cases[i].count);
    ASSERT_TRUE(ldk_script_node_pin_expand(&node, root, true, true));
    for (u32 j = 0; j < cases[i].count; ++j)
    {
      u32 child = ldk_script_pin_child(root, j);
      LDKTypeRef type;
      ASSERT_TRUE(ldk_script_type_member_name(value.type, j) != NULL);
      ASSERT_TRUE(ldk_script_node_pin_visible(&node, child, true));
      ASSERT_TRUE(ldk_script_node_pin_type(&node, child, true, &type));
      LDKFunctionValue member;
      ASSERT_TRUE(ldk_script_pin_value_get(&value, child, &member));
      ASSERT_EQ(member.type, type);
      if (cases[i].width > 1u)
        ASSERT_TRUE(ldk_script_node_pin_expand(&node, child, true, true));
      else ASSERT_FALSE(ldk_script_node_pin_expand(&node, child, true, true));
      for (u32 k = 0; k < cases[i].width; ++k)
      {
        u32 pin = cases[i].width == 1u ? child : ldk_script_pin_child(child, k);
        LDKFunctionValue scalar;
        ASSERT_EQ(ldk_script_pin_root(pin), root);
        ASSERT_TRUE(ldk_script_node_pin_visible(&node, pin, true));
        ASSERT_TRUE(ldk_script_pin_value_get(&value, pin, &scalar));
        ASSERT_EQ(scalar.type, LDK_FIELD_FLOAT);
        ASSERT_TRUE(scalar.f32 == (float)(j * cases[i].width + k + 1u));
        scalar.f32 = -scalar.f32;
        ASSERT_TRUE(ldk_script_pin_value_set(&value, pin, &scalar));
      }
    }
    char text[LDK_SCRIPT_LITERAL_CAPACITY];
    ASSERT_TRUE(ldk_script_literal_format(&value, text, sizeof(text)));
    ASSERT_TRUE(ldk_script_literal_parse(value.type, text, &value));
    for (u32 j = 0; j < cases[i].count; ++j)
      for (u32 k = 0; k < cases[i].width; ++k)
      {
        u32 child = ldk_script_pin_child(root, j);
        u32 pin = cases[i].width == 1u ? child : ldk_script_pin_child(child, k);
        LDKFunctionValue scalar;
        ASSERT_TRUE(ldk_script_pin_value_get(&value, pin, &scalar));
        ASSERT_TRUE(scalar.f32 == -(float)(j * cases[i].width + k + 1u));
      }
    ASSERT_FALSE(ldk_script_node_pin_visible(&node, ldk_script_pin_child(root, cases[i].count), true));
    ASSERT_TRUE(ldk_script_node_pin_expand(&node, root, true, false));
    ASSERT_FALSE(ldk_script_node_pin_visible(&node, ldk_script_pin_child(root, 0), true));
    ASSERT_EQ(node.split_pins[root], 0u);
  }
  LDKFunctionValue value = {.type = LDK_FIELD_MAT4};
  for (u32 i = 0; i < 16u; ++i) value.mat4.m[i] = -FLT_MAX;
  char text[LDK_SCRIPT_LITERAL_CAPACITY];
  ASSERT_TRUE(ldk_script_literal_format(&value, text, sizeof(text)));
  LDKFunctionValue parsed;
  ASSERT_TRUE(ldk_script_literal_parse(value.type, text, &parsed));
  ASSERT_TRUE(!memcmp(value.mat4.m, parsed.mat4.m, sizeof(value.mat4.m)));
  ASSERT_FALSE(ldk_script_pin_value_get(&value, 0x10000u | root, &parsed));
  return 0;
}

static int test_script_compound_graph(void)
{
  LDKScript *graph = s_fixture_create(), *loaded = s_fixture_create();
  ASSERT_TRUE(graph && loaded);
  graph->variable_count = 2;
  graph->variables[0] = (LDKScriptVariable){.id = 50u, .type = LDK_FIELD_MAT4,
      .name = "Source", .initial = "1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16"};
  graph->variables[1] = (LDKScriptVariable){.id = 51u, .type = LDK_FIELD_MAT4, .name = "Target"};
  graph->nodes[0] = (LDKScriptNode){.id = 1u, .kind = LDK_SCRIPT_NODE_SCENE_START};
  graph->nodes[1] = (LDKScriptNode){.id = 2u, .kind = LDK_SCRIPT_NODE_VARIABLE_GET,
      .variable_id = 50u, .variable_type = LDK_FIELD_MAT4};
  graph->nodes[2] = (LDKScriptNode){.id = 3u, .kind = LDK_SCRIPT_NODE_VARIABLE_SET,
      .variable_id = 51u, .variable_type = LDK_FIELD_MAT4};
  graph->nodes[3] = (LDKScriptNode){.id = 4u, .kind = LDK_SCRIPT_NODE_VARIABLE_GET,
      .variable_id = 51u, .variable_type = LDK_FIELD_MAT4};
  graph->nodes[4] = (LDKScriptNode){.id = 5u, .kind = LDK_SCRIPT_NODE_FLOAT, .value = 42.0f};
  for (u32 i = 5; i < 10u; ++i)
    graph->nodes[i] = (LDKScriptNode){.id = i + 1u, .kind = LDK_SCRIPT_NODE_PRINT};
  ASSERT_TRUE(s_native_node(&graph->nodes[10], 11u, "vec3_dot"));
  strcpy(graph->nodes[10].literals[0], "0,2,3");
  strcpy(graph->nodes[10].literals[1], "1,1,1");
  graph->node_count = 11u;
  u32 out = LDK_SCRIPT_PIN_FLOAT_OUT, in = LDK_SCRIPT_PIN_FLOAT_A;
  u32 src1 = ldk_script_pin_child(out, 1u), src2 = ldk_script_pin_child(out, 2u);
  u32 dst0 = ldk_script_pin_child(in, 0u), dst2 = ldk_script_pin_child(in, 2u);
  u32 read0 = ldk_script_pin_child(out, 0u), read2 = ldk_script_pin_child(out, 2u);
  ASSERT_TRUE(ldk_script_node_pin_expand(&graph->nodes[1], out, true, true));
  ASSERT_TRUE(ldk_script_node_pin_expand(&graph->nodes[1], src2, true, true));
  ASSERT_TRUE(ldk_script_node_pin_expand(&graph->nodes[2], in, false, true));
  ASSERT_TRUE(ldk_script_node_pin_expand(&graph->nodes[2], dst2, false, true));
  ASSERT_TRUE(ldk_script_node_pin_expand(&graph->nodes[3], out, true, true));
  ASSERT_TRUE(ldk_script_node_pin_expand(&graph->nodes[3], read0, true, true));
  ASSERT_TRUE(ldk_script_node_pin_expand(&graph->nodes[3], read2, true, true));
  ASSERT_TRUE(ldk_script_node_pin_expand(&graph->nodes[10], LDK_SCRIPT_PIN_FUNCTION_ARGUMENT, false, true));
  strcpy(graph->nodes[2].literals[0], "1,0,0,0,0,1,0,0,0,23,1,0,0,0,0,1");
  const LDKScriptLink links[] = {
      {20, 1, LDK_SCRIPT_PIN_EXEC_OUT, 3, LDK_SCRIPT_PIN_EXEC_IN},
      {21, 2, src1, 3, dst0},
      {22, 2, ldk_script_pin_child(src2, 1u), 3, ldk_script_pin_child(dst2, 0u)},
      {23, 5, out, 3, ldk_script_pin_child(dst2, 3u)},
      {24, 3, LDK_SCRIPT_PIN_EXEC_OUT, 6, LDK_SCRIPT_PIN_EXEC_IN},
      {25, 4, ldk_script_pin_child(read0, 2u), 6, in},
      {26, 6, LDK_SCRIPT_PIN_EXEC_OUT, 7, LDK_SCRIPT_PIN_EXEC_IN},
      {27, 4, ldk_script_pin_child(read2, 0u), 7, in},
      {28, 7, LDK_SCRIPT_PIN_EXEC_OUT, 8, LDK_SCRIPT_PIN_EXEC_IN},
      {29, 4, ldk_script_pin_child(read2, 1u), 8, in},
      {30, 8, LDK_SCRIPT_PIN_EXEC_OUT, 9, LDK_SCRIPT_PIN_EXEC_IN},
      {31, 4, ldk_script_pin_child(read2, 3u), 9, in},
      {32, 9, LDK_SCRIPT_PIN_EXEC_OUT, 10, LDK_SCRIPT_PIN_EXEC_IN},
      {33, 2, ldk_script_pin_child(src2, 1u), 11, ldk_script_pin_child(LDK_SCRIPT_PIN_FUNCTION_ARGUMENT, 0u)},
      {34, 11, LDK_SCRIPT_PIN_FUNCTION_RESULT, 10, in},
  };
  memcpy(graph->links, links, sizeof(links));
  graph->link_count = sizeof(links) / sizeof(links[0]);
  LDKScriptResult result;
  ASSERT_TRUE(ldk_script_validate(graph, &result));
  ScriptLoopPrints prints = {0};
  if (s_test_fixture_run(graph))
  {
    ASSERT_TRUE(s_run_loop(graph, &result, &prints));
    ASSERT_EQ(prints.count, 5u);
    ASSERT_TRUE(prints.values[0] == 7.0f && prints.values[1] == 10.0f && prints.values[2] == 23.0f &&
        prints.values[3] == 42.0f && prints.values[4] == 15.0f);
  }
  const char *path = "ldk_script_compound_graph_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, graph, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1u, file);
  fclose(file);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, loaded, &result));
  remove(path);
  ASSERT_EQ(loaded->link_count, graph->link_count);
  ASSERT_TRUE(!memcmp(loaded->links, graph->links, sizeof(links)));
  ASSERT_TRUE(!memcmp(loaded->nodes[2].split_pins, graph->nodes[2].split_pins, sizeof(graph->nodes[2].split_pins)));
  prints = (ScriptLoopPrints){0};
  if (s_test_fixture_run(loaded))
  {
    ASSERT_TRUE(s_run_loop(loaded, &result, &prints));
    ASSERT_EQ(prints.count, 5u);
    ASSERT_TRUE(prints.values[0] == 7.0f && prints.values[1] == 10.0f && prints.values[2] == 23.0f &&
        prints.values[3] == 42.0f && prints.values[4] == 15.0f);
  }
  /* Hidden children, expanded parents, malformed masks and overlapping
   * sources must not become executable graphs. */
  ASSERT_TRUE(ldk_script_node_pin_expand(&loaded->nodes[1], src2, true, false));
  ASSERT_FALSE(ldk_script_validate(loaded, &result));
  ASSERT_TRUE(ldk_script_node_pin_expand(&loaded->nodes[1], src2, true, true));
  ASSERT_TRUE(ldk_script_validate(loaded, &result));
  loaded->links[1].from_pin = out;
  loaded->links[1].to_pin = in;
  ASSERT_FALSE(ldk_script_validate(loaded, &result));
  loaded->links[1] = links[1];
  loaded->nodes[1].split_pins[out] = 4u;
  ASSERT_FALSE(ldk_script_validate(loaded, &result));
  loaded->nodes[1].split_pins[out] = graph->nodes[1].split_pins[out];
  ASSERT_TRUE(ldk_script_reserve(loaded, loaded->node_count,
      loaded->link_count + 1u, loaded->variable_count));
  loaded->links[loaded->link_count++] = (LDKScriptLink){35, 5, out, 3, ldk_script_pin_child(dst2, 0u)};
  ASSERT_FALSE(ldk_script_validate(loaded, &result));
  s_fixture_destroy(loaded);
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_compound_native_outputs(void)
{
  static LDKScript graph, loaded;
  ASSERT_TRUE(s_fixture_reset(&graph));
  graph.nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph.nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_PRINT};
  ASSERT_TRUE(s_native_node(&graph.nodes[2], 3, "vec2_make"));
  strcpy(graph.nodes[2].literals[0], "17");
  strcpy(graph.nodes[2].literals[1], "25");
  graph.nodes[3] = (LDKScriptNode){4, LDK_SCRIPT_NODE_ADD};
  graph.node_count = 4;
  u32 parent = LDK_SCRIPT_PIN_FUNCTION_RESULT;
  u32 x = ldk_script_pin_child(parent, 0u);
  u32 y = ldk_script_pin_child(parent, 1u);
  LDKTypeRef type;
  ASSERT_FALSE(ldk_script_node_pin_visible(&graph.nodes[2], x, true));
  ASSERT_TRUE(ldk_script_node_pin_expand(&graph.nodes[2], parent, true, true));
  ASSERT_TRUE(ldk_script_node_pin_type(&graph.nodes[2], parent, true, &type));
  ASSERT_EQ(type, LDK_FIELD_VEC2);
  ASSERT_TRUE(ldk_script_node_pin_type(&graph.nodes[2], x, true, &type));
  ASSERT_EQ(type, LDK_FIELD_FLOAT);
  ASSERT_FALSE(ldk_script_node_pin_type(&graph.nodes[2], x, false, &type));
  ASSERT_FALSE(ldk_script_node_pin_type(&graph.nodes[2],
      ldk_script_pin_child(parent, 2u), true, &type));
  ASSERT_FALSE(ldk_script_node_pin_expand(&graph.nodes[2],
      LDK_SCRIPT_PIN_FUNCTION_ARGUMENT, true, true));
  graph.links[0] = (LDKScriptLink){5, 1, LDK_SCRIPT_PIN_EXEC_OUT, 2, LDK_SCRIPT_PIN_EXEC_IN};
  graph.links[1] = (LDKScriptLink){6, 3, x, 4, LDK_SCRIPT_PIN_FLOAT_A};
  graph.links[2] = (LDKScriptLink){7, 3, y, 4, LDK_SCRIPT_PIN_FLOAT_B};
  graph.links[3] = (LDKScriptLink){8, 4, LDK_SCRIPT_PIN_FLOAT_OUT, 2, LDK_SCRIPT_PIN_FLOAT_A};
  graph.link_count = 4;
  LDKScriptResult result = {0};
  ASSERT_TRUE(ldk_script_validate(&graph, &result));
  ASSERT_TRUE(ldk_script_node_pin_expand(&graph.nodes[2], parent, true, false));
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  ASSERT_TRUE(ldk_script_node_pin_expand(&graph.nodes[2], parent, true, true));
  const char *path = "ldk_script_split_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, &graph, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1u, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_TRUE(ldk_script_node_pin_expanded(&loaded.nodes[2], parent));
  ASSERT_EQ(loaded.links[1].from_pin, x);
  ASSERT_EQ(loaded.links[2].from_pin, y);
  if (s_test_fixture_run(&loaded))
  {
    XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
    XLogger saved = *logger;
    TestPrints prints = {0};
    logger->outputs = XLOG_OUTPUT_NONE;
    logger->level = XLOG_LEVEL_INFO;
    logger->listener = s_observe;
    logger->listener_user = &prints;
    bool ok = s_test_scene_start(&loaded, &result);
    *logger = saved;
    ASSERT_TRUE(ok);
    ASSERT_EQ(prints.expected, 1u);
  }
  /* Out parameters are separate original slots, not the C return slot. */
  LDKScriptNode decompose;
  ASSERT_TRUE(s_native_node(&decompose, 1, "mat4_decompose"));
  ASSERT_TRUE(ldk_script_node_pin_expand(&decompose, parent + 3u, true, true));
  ASSERT_TRUE(ldk_script_node_pin_type(&decompose,
      ldk_script_pin_child(parent + 3u, 2u), true, &type));
  ASSERT_EQ(type, LDK_FIELD_FLOAT);
  LDKScriptNode input;
  ASSERT_TRUE(s_native_node(&input, 1, "ldk_input_action_axis2d_get"));
  ASSERT_TRUE(ldk_script_node_pin_expand(&input, parent, true, true));
  ASSERT_TRUE(ldk_script_node_pin_type(&input, x, true, &type));
  ASSERT_EQ(type, LDK_FIELD_FLOAT);
  ASSERT_TRUE(ldk_script_node_pin_type(&input, y, true, &type));
  ASSERT_EQ(type, LDK_FIELD_FLOAT);
  ldk_script_clear(&graph);
  ldk_script_clear(&loaded);
  /* Existing scripts remain readable without conversion by the user. */
  ASSERT_TRUE(ldk_script_from_tml("script:\n  version: 9\n  variables:\n  nodes:\n  links:\n",
      &loaded, &result));
  ldk_script_clear(&loaded);
  return 0;
}

static int test_script_output_only_migration(void)
{
  LDKScript graph = {0};
  LDKScriptResult result = {0};
  const char *legacy =
      "script:\n  version: 10\n  variables:\n"
      "    - id: 20\n      name: \"Source\"\n      type: 4\n      initial: 1.0, 2.0\n"
      "  nodes:\n"
      "    - id: 1\n      kind: \"GetVariable\"\n      x: 0.0\n      y: 0.0\n"
      "      variable: 20\n      variable_type: 4\n      split_outputs_0: 32\n"
      "    - id: 2\n      kind: \"Print\"\n      x: 0.0\n      y: 0.0\n"
      "    - id: 3\n      kind: \"SetVariable\"\n      x: 0.0\n      y: 0.0\n"
      "      variable: 20\n      variable_type: 4\n"
      "  links:\n";
  const char *member =
      "    - id: 4\n      from_node: 1\n      from_pin: 276\n      to_node: 2\n      to_pin: 3\n";
  const char *parent =
      "    - id: 5\n      from_node: 1\n      from_pin: 5\n      to_node: 3\n      to_pin: 3\n";
  char text[2048];
  snprintf(text, sizeof(text), "%s%s", legacy, member);
  ASSERT_TRUE(ldk_script_from_tml(text, &graph, &result));
  ASSERT_TRUE(ldk_script_node_pin_expanded(&graph.nodes[0], LDK_SCRIPT_PIN_FLOAT_OUT));
  ASSERT_EQ(graph.links[0].from_pin, ldk_script_pin_child(LDK_SCRIPT_PIN_FLOAT_OUT, 0u));
  snprintf(text, sizeof(text), "%s%s%s", legacy, member, parent);
  ASSERT_FALSE(ldk_script_from_tml(text, &graph, &result));
  ASSERT_TRUE(strstr(result.error, "Incompatible output-only split pins") != NULL);
  /* A failed import must leave the previously loaded graph unchanged. */
  ASSERT_EQ(graph.link_count, 1u);
  ASSERT_TRUE(ldk_script_node_pin_expanded(&graph.nodes[0], LDK_SCRIPT_PIN_FLOAT_OUT));
  ASSERT_EQ(graph.links[0].from_pin, ldk_script_pin_child(LDK_SCRIPT_PIN_FLOAT_OUT, 0u));
  snprintf(text, sizeof(text), "%s%s", legacy, parent);
  ASSERT_TRUE(ldk_script_from_tml(text, &graph, &result));
  ASSERT_FALSE(ldk_script_node_pin_expanded(&graph.nodes[0], LDK_SCRIPT_PIN_FLOAT_OUT));
  ASSERT_EQ(graph.links[0].from_pin, LDK_SCRIPT_PIN_FLOAT_OUT);
  ldk_script_clear(&graph);
  return 0;
}

static int test_script_sequence(void)
{
  LDKScript *graph = s_fixture_create(), *loaded = s_fixture_create();
  ASSERT_TRUE(graph && loaded);
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph->nodes[1] = (LDKScriptNode){.id = 2, .kind = LDK_SCRIPT_NODE_SEQUENCE, .sequence_count = 3};
  graph->nodes[2] = (LDKScriptNode){3, LDK_SCRIPT_NODE_PRINT};
  graph->nodes[3] = (LDKScriptNode){4, LDK_SCRIPT_NODE_PRINT};
  strcpy(graph->nodes[2].literals[0], "1");
  strcpy(graph->nodes[3].literals[0], "2");
  graph->node_count = 4;
  graph->links[0] = (LDKScriptLink){5, 1, LDK_SCRIPT_PIN_EXEC_OUT, 2, LDK_SCRIPT_PIN_EXEC_IN};
  graph->links[1] = (LDKScriptLink){6, 2, LDK_SCRIPT_PIN_SEQUENCE_FIRST + 1u, 4, LDK_SCRIPT_PIN_EXEC_IN};
  graph->links[2] = (LDKScriptLink){7, 2, LDK_SCRIPT_PIN_SEQUENCE_FIRST, 3, LDK_SCRIPT_PIN_EXEC_IN};
  graph->links[3] = (LDKScriptLink){8, 2, LDK_SCRIPT_PIN_SEQUENCE_FIRST + 2u, 3, LDK_SCRIPT_PIN_EXEC_IN};
  graph->link_count = 4;
  LDKScriptResult result;
  ASSERT_TRUE(ldk_script_validate(graph, &result));
  graph->links[3].from_pin = LDK_SCRIPT_PIN_SEQUENCE_FIRST + 1u;
  ASSERT_FALSE(ldk_script_validate(graph, &result));
  ASSERT_TRUE(strstr(result.error, "Execution output") != NULL);
  graph->links[3].from_pin = LDK_SCRIPT_PIN_SEQUENCE_FIRST + 2u;
  const char *path = "ldk_script_sequence_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, graph, &result));
  bool ok = ldk_script_load(path, loaded, &result);
  remove(path);
  ASSERT_TRUE(ok);
  ASSERT_EQ(loaded->nodes[1].sequence_count, 3u);
  ScriptLoopPrints prints = {0};
  if (s_test_fixture_run(loaded))
  {
    ASSERT_TRUE(s_run_loop(loaded, &result, &prints));
    ASSERT_EQ(prints.count, 3u);
    ASSERT_TRUE(prints.values[0] == 1 && prints.values[1] == 2 && prints.values[2] == 1);
  }
  s_fixture_destroy(loaded);
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_range_branch(void)
{
  LDKScript *graph = s_fixture_create();
  LDKScript *loaded = s_fixture_create();
  ASSERT_TRUE(graph && loaded);
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph->nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_FOR_RANGE};
  strcpy(graph->nodes[1].literals[0], "1");
  strcpy(graph->nodes[1].literals[1], "5");
  graph->nodes[2] = (LDKScriptNode){3, LDK_SCRIPT_NODE_I32_LESS};
  strcpy(graph->nodes[2].literals[1], "3");
  graph->nodes[3] = (LDKScriptNode){4, LDK_SCRIPT_NODE_BRANCH};
  graph->nodes[4] = (LDKScriptNode){5, LDK_SCRIPT_NODE_I32_TO_FLOAT};
  graph->nodes[5] = (LDKScriptNode){6, LDK_SCRIPT_NODE_PRINT};
  graph->nodes[6] = (LDKScriptNode){7, LDK_SCRIPT_NODE_PRINT};
  strcpy(graph->nodes[6].literals[0], "99");
  graph->nodes[7] = (LDKScriptNode){8, LDK_SCRIPT_NODE_PRINT};
  strcpy(graph->nodes[7].literals[0], "42");
  graph->node_count = 8;
  LDKScriptLink links[] = {
      {11, 1, LDK_SCRIPT_PIN_EXEC_OUT, 2, LDK_SCRIPT_PIN_EXEC_IN},
      {12, 2, LDK_SCRIPT_PIN_EXEC_BODY, 4, LDK_SCRIPT_PIN_EXEC_IN},
      {13, 2, LDK_SCRIPT_PIN_FLOAT_OUT, 3, LDK_SCRIPT_PIN_FLOAT_A},
      {14, 3, LDK_SCRIPT_PIN_FLOAT_OUT, 4, LDK_SCRIPT_PIN_FLOAT_A},
      {15, 2, LDK_SCRIPT_PIN_FLOAT_OUT, 5, LDK_SCRIPT_PIN_FLOAT_A},
      {16, 5, LDK_SCRIPT_PIN_FLOAT_OUT, 6, LDK_SCRIPT_PIN_FLOAT_A},
      {17, 4, LDK_SCRIPT_PIN_EXEC_OUT, 6, LDK_SCRIPT_PIN_EXEC_IN},
      {18, 4, LDK_SCRIPT_PIN_EXEC_FALSE, 7, LDK_SCRIPT_PIN_EXEC_IN},
      {19, 2, LDK_SCRIPT_PIN_EXEC_OUT, 8, LDK_SCRIPT_PIN_EXEC_IN},
  };
  memcpy(graph->links, links, sizeof(links));
  graph->link_count = sizeof(links) / sizeof(links[0]);
  LDKScriptResult result;
  ASSERT_TRUE(ldk_script_save_file("ldk_script_loop_test.script", graph, &result));
  FILE *file = fopen("ldk_script_loop_test.script", "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1, file);
  fclose(file);
  remove("ldk_script_loop_test.script");
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, loaded, &result));
  ScriptLoopPrints prints = {0};
  if (s_test_fixture_run(loaded))
  {
    ASSERT_TRUE(s_run_loop(loaded, &result, &prints));
    ASSERT_EQ(prints.count, 5u);
    ASSERT_TRUE(prints.values[0] == 1 && prints.values[1] == 2 &&
        prints.values[2] == 99 && prints.values[3] == 99 && prints.values[4] == 42);
  }
  strcpy(loaded->nodes[1].literals[1], "1");
  prints.count = 0;
  if (s_test_fixture_run(loaded))
  {
    ASSERT_TRUE(s_run_loop(loaded, &result, &prints));
    ASSERT_EQ(prints.count, 1u);
    ASSERT_TRUE(prints.values[0] == 42);
  }
  /* Iterator outputs are not valid on the Completed path. */
  ASSERT_TRUE(ldk_script_reserve(loaded, loaded->node_count,
      loaded->link_count + 1u, loaded->variable_count));
  loaded->links[loaded->link_count++] = (LDKScriptLink){20, 5, LDK_SCRIPT_PIN_FLOAT_OUT, 8, LDK_SCRIPT_PIN_FLOAT_A};
  /* This graph is structurally valid but must fail at runtime. Collect it
   * just like the successful variants above. */
  prints.count = 0;
  if (s_test_fixture_run(loaded))
  {
    ASSERT_FALSE(s_run_loop(loaded, &result, &prints));
    ASSERT_TRUE(strstr(result.error, "Node 2: iterator output read outside its Body") != NULL);
    ASSERT_EQ(prints.count, 0u);
  }
  strcpy(loaded->nodes[1].literals[1], "5");
  prints.count = 0;
  if (s_test_fixture_run(loaded))
  {
    ASSERT_FALSE(s_run_loop(loaded, &result, &prints));
    ASSERT_TRUE(strstr(result.error, "Node 2: iterator output read outside its Body") != NULL);
    ASSERT_EQ(prints.count, 4u);
    ASSERT_TRUE(prints.values[0] == 1 && prints.values[1] == 2 &&
        prints.values[2] == 99 && prints.values[3] == 99);
  }
  s_fixture_destroy(loaded);
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_prepared_inputs(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph != NULL);
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph->nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_FOR_RANGE};
  strcpy(graph->nodes[1].literals[1], "2");
  graph->nodes[2] = (LDKScriptNode){3, LDK_SCRIPT_NODE_FOR_RANGE};
  strcpy(graph->nodes[2].literals[1], "2");
  graph->nodes[3] = (LDKScriptNode){4, LDK_SCRIPT_NODE_I32_ADD,
      .input_count = 3u};
  strcpy(graph->nodes[3].literals[0], "100"); /* overridden by link */
  strcpy(graph->nodes[3].literals[1], "40");
  strcpy(graph->nodes[3].literals[2], "100"); /* overridden by link */
  graph->nodes[4] = (LDKScriptNode){5, LDK_SCRIPT_NODE_I32_TO_FLOAT};
  graph->nodes[5] = (LDKScriptNode){6, LDK_SCRIPT_NODE_PRINT};
  graph->nodes[6] = (LDKScriptNode){7, LDK_SCRIPT_NODE_PRINT};
  strcpy(graph->nodes[6].literals[0], "99");
  graph->nodes[7] = (LDKScriptNode){.id = 8, .kind = LDK_SCRIPT_NODE_SEQUENCE};
  graph->node_count = 8u;
  const LDKScriptLink links[] = {
      {10, 1, LDK_SCRIPT_PIN_EXEC_OUT, 2, LDK_SCRIPT_PIN_EXEC_IN},
      {11, 2, LDK_SCRIPT_PIN_EXEC_BODY, 3, LDK_SCRIPT_PIN_EXEC_IN},
      {12, 8, LDK_SCRIPT_PIN_SEQUENCE_FIRST, 6, LDK_SCRIPT_PIN_EXEC_IN},
      {13, 3, LDK_SCRIPT_PIN_FLOAT_OUT, 4, LDK_SCRIPT_PIN_EXTRA_ARGUMENT},
      {14, 2, LDK_SCRIPT_PIN_FLOAT_OUT, 4, LDK_SCRIPT_PIN_FLOAT_A},
      {15, 4, LDK_SCRIPT_PIN_FLOAT_OUT, 5, LDK_SCRIPT_PIN_FLOAT_A},
      {16, 5, LDK_SCRIPT_PIN_FLOAT_OUT, 6, LDK_SCRIPT_PIN_FLOAT_A},
      {17, 8, LDK_SCRIPT_PIN_SEQUENCE_FIRST + 1u, 7, LDK_SCRIPT_PIN_EXEC_IN},
      {18, 3, LDK_SCRIPT_PIN_EXEC_BODY, 8, LDK_SCRIPT_PIN_EXEC_IN},
  };
  memcpy(graph->links, links, sizeof(links));
  graph->link_count = sizeof(links) / sizeof(links[0]);
  LDKScriptResult result;
  if (s_test_fixture_run(graph))
  {
    LDKScriptInstance *instance = s_test_instance_create(graph, &result);
    ASSERT_TRUE(instance != NULL);
    /* Prepared inputs belong to the immutable instance, not the editor graph. */
    strcpy(graph->nodes[3].literals[1], "200");
    s_fixture_destroy(graph);
    XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
    XLogger saved = *logger;
    ScriptLoopPrints prints = {0};
    logger->outputs = XLOG_OUTPUT_NONE;
    logger->level = XLOG_LEVEL_INFO;
    logger->listener = s_loop_observe;
    logger->listener_user = &prints;
    bool ok = ldk_script_instance_start(instance, &result);
    *logger = saved;
    s_test_instance_destroy(instance);
    ASSERT_TRUE(ok);
    const float expected[] = {40, 99, 41, 99, 41, 99, 42, 99};
    ASSERT_EQ(prints.count, sizeof(expected) / sizeof(expected[0]));
    for (u32 i = 0; i < prints.count; ++i)
      ASSERT_TRUE(prints.values[i] == expected[i]);
  }
  else
    s_fixture_destroy(graph);
  return 0;
}

static int test_script_operators(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph != NULL);
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph->nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_I32_MULTIPLY};
  graph->nodes[2] = (LDKScriptNode){3, LDK_SCRIPT_NODE_I32_TO_FLOAT};
  graph->nodes[3] = (LDKScriptNode){4, LDK_SCRIPT_NODE_PRINT};
  graph->node_count = 4;
  strcpy(graph->nodes[1].literals[0], "6");
  strcpy(graph->nodes[1].literals[1], "7");
  graph->links[0] = (LDKScriptLink){5, 1, LDK_SCRIPT_PIN_EXEC_OUT, 4, LDK_SCRIPT_PIN_EXEC_IN};
  graph->links[1] = (LDKScriptLink){6, 2, LDK_SCRIPT_PIN_FLOAT_OUT, 3, LDK_SCRIPT_PIN_FLOAT_A};
  graph->links[2] = (LDKScriptLink){7, 3, LDK_SCRIPT_PIN_FLOAT_OUT, 4, LDK_SCRIPT_PIN_FLOAT_A};
  graph->link_count = 3;
  LDKScriptResult result;
  ScriptLoopPrints prints = {0};
  if (s_test_fixture_run(graph))
  {
    ASSERT_TRUE(s_run_loop(graph, &result, &prints));
    ASSERT_EQ(prints.count, 1u);
    ASSERT_TRUE(prints.values[0] == 42);
  }
  strcpy(graph->nodes[1].literals[0], "2147483647");
  if (s_test_fixture_run(graph))
  {
    ASSERT_FALSE(s_run_loop(graph, &result, &prints));
    ASSERT_TRUE(strstr(result.error, "overflow") != NULL);
  }
  graph->nodes[1].kind = LDK_SCRIPT_NODE_I32_DIVIDE;
  strcpy(graph->nodes[1].literals[1], "0");
  if (s_test_fixture_run(graph))
  {
    ASSERT_FALSE(s_run_loop(graph, &result, &prints));
    ASSERT_TRUE(strstr(result.error, "division by zero") != NULL);
  }
  strcpy(graph->nodes[1].literals[0], "-2147483648");
  strcpy(graph->nodes[1].literals[1], "-1");
  if (s_test_fixture_run(graph))
  {
    ASSERT_FALSE(s_run_loop(graph, &result, &prints));
    ASSERT_TRUE(strstr(result.error, "overflow") != NULL);
  }
  /* A 64-bit comparison must not round through a float. */
  graph->nodes[1].kind = LDK_SCRIPT_NODE_U64_NOT_EQUAL;
  strcpy(graph->nodes[1].literals[0], "18446744073709551615");
  strcpy(graph->nodes[1].literals[1], "18446744073709551614");
  graph->nodes[2].kind = LDK_SCRIPT_NODE_BRANCH;
  graph->links[0].to_node = 3;
  graph->links[2].from_pin = LDK_SCRIPT_PIN_EXEC_OUT;
  graph->links[2].to_pin = LDK_SCRIPT_PIN_EXEC_IN;
  strcpy(graph->nodes[3].literals[0], "42");
  prints.count = 0;
  if (s_test_fixture_run(graph))
  {
    ASSERT_TRUE(s_run_loop(graph, &result, &prints));
    ASSERT_EQ(prints.count, 1u);
    ASSERT_TRUE(prints.values[0] == 42);
  }
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_operator_boundaries(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph != NULL);
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph->nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_I32_MODULO};
  graph->nodes[2] = (LDKScriptNode){3, LDK_SCRIPT_NODE_I32_TO_FLOAT};
  graph->nodes[3] = (LDKScriptNode){4, LDK_SCRIPT_NODE_PRINT};
  graph->node_count = 4;
  graph->links[0] = (LDKScriptLink){5, 1, LDK_SCRIPT_PIN_EXEC_OUT,
      4, LDK_SCRIPT_PIN_EXEC_IN};
  graph->links[1] = (LDKScriptLink){6, 2, LDK_SCRIPT_PIN_FLOAT_OUT,
      3, LDK_SCRIPT_PIN_FLOAT_A};
  graph->links[2] = (LDKScriptLink){7, 3, LDK_SCRIPT_PIN_FLOAT_OUT,
      4, LDK_SCRIPT_PIN_FLOAT_A};
  graph->link_count = 3;

  LDKScriptNode *op = &graph->nodes[1];
  LDKScriptResult result = {0};
  ScriptLoopPrints prints = {0};
  strcpy(op->literals[0], "-2147483648");
  strcpy(op->literals[1], "-1");
  if (s_test_fixture_run(graph))
  {
    ASSERT_TRUE(s_run_loop(graph, &result, &prints));
    ASSERT_EQ(prints.count, 1u);
    ASSERT_TRUE(prints.values[0] == 0.0f);
  }
  op->kind = LDK_SCRIPT_NODE_I32_DIVIDE;
  if (s_test_fixture_run(graph))
  {
    ASSERT_FALSE(s_run_loop(graph, &result, &prints));
    ASSERT_TRUE(
        strstr(result.error, "Node 2: arithmetic overflow") != NULL);
  }

  op->kind = LDK_SCRIPT_NODE_U32_SUBTRACT;
  graph->nodes[2].kind = LDK_SCRIPT_NODE_U32_TO_FLOAT;
  strcpy(op->literals[0], "0");
  strcpy(op->literals[1], "1");
  if (s_test_fixture_run(graph))
  {
    ASSERT_FALSE(s_run_loop(graph, &result, &prints));
    ASSERT_TRUE(
        strstr(result.error, "Node 2: arithmetic overflow") != NULL);
  }

  op->kind = LDK_SCRIPT_NODE_U64_MULTIPLY;
  graph->nodes[2].kind = LDK_SCRIPT_NODE_U64_TO_FLOAT;
  strcpy(op->literals[0], "18446744073709551615");
  strcpy(op->literals[1], "2");
  if (s_test_fixture_run(graph))
  {
    ASSERT_FALSE(s_run_loop(graph, &result, &prints));
    ASSERT_TRUE(
        strstr(result.error, "Node 2: arithmetic overflow") != NULL);
  }

  /* Feed the float result straight to Print. */
  graph->links[1].to_node = 4;
  graph->link_count = 2;
  op->kind = LDK_SCRIPT_NODE_MULTIPLY;
  strcpy(op->literals[0], "3e38");
  if (s_test_fixture_run(graph))
  {
    ASSERT_FALSE(s_run_loop(graph, &result, &prints));
    ASSERT_TRUE(
        strstr(result.error, "non-finite result") != NULL);
  }
  op->kind = LDK_SCRIPT_NODE_MODULO;
  strcpy(op->literals[1], "-0.0");
  if (s_test_fixture_run(graph))
  {
    ASSERT_FALSE(s_run_loop(graph, &result, &prints));
    ASSERT_TRUE(
        strstr(result.error, "Node 2: division by zero") != NULL);
    ASSERT_EQ(prints.count, 1u);
  }
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_operator_eager_inputs(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph != NULL);
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph->nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_BRANCH};
  graph->nodes[2] = (LDKScriptNode){.id = 3, .kind = LDK_SCRIPT_NODE_AND,
      .input_count = 3};
  graph->nodes[3] = (LDKScriptNode){4, LDK_SCRIPT_NODE_FLOAT_EQUAL};
  graph->nodes[4] = (LDKScriptNode){5, LDK_SCRIPT_NODE_DIVIDE};
  graph->node_count = 5;
  graph->links[0] = (LDKScriptLink){6, 1, LDK_SCRIPT_PIN_EXEC_OUT,
      2, LDK_SCRIPT_PIN_EXEC_IN};
  graph->links[1] = (LDKScriptLink){7, 3, LDK_SCRIPT_PIN_FLOAT_OUT,
      2, LDK_SCRIPT_PIN_FLOAT_A};
  graph->links[2] = (LDKScriptLink){8, 4, LDK_SCRIPT_PIN_FLOAT_OUT,
      3, ldk_script_variadic_pin(2u)};
  graph->links[3] = (LDKScriptLink){9, 5, LDK_SCRIPT_PIN_FLOAT_OUT,
      4, LDK_SCRIPT_PIN_FLOAT_A};
  graph->link_count = 4;

  /* The third input must run even when the first decides the result. */
  strcpy(graph->nodes[2].literals[0], "false");
  strcpy(graph->nodes[2].literals[1], "true");
  strcpy(graph->nodes[3].literals[1], "1");
  strcpy(graph->nodes[4].literals[0], "1");
  strcpy(graph->nodes[4].literals[1], "0");
  LDKScriptResult result = {0};
  if (s_test_fixture_run(graph))
  {
    ASSERT_FALSE(s_test_scene_start(graph, &result));
    ASSERT_TRUE(
        strstr(result.error, "Node 5: division by zero") != NULL);
  }
  graph->nodes[2].kind = LDK_SCRIPT_NODE_OR;
  strcpy(graph->nodes[2].literals[0], "true");
  if (s_test_fixture_run(graph))
  {
    ASSERT_FALSE(s_test_scene_start(graph, &result));
    ASSERT_TRUE(
        strstr(result.error, "Node 5: division by zero") != NULL);
  }
  strcpy(graph->nodes[4].literals[1], "1");
  if (s_test_fixture_run(graph))
  {
    ASSERT_TRUE(s_test_scene_start(graph, &result));
  }
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_variadic_operators(void)
{
  static LDKScript graph, loaded;
  ASSERT_TRUE(s_fixture_reset(&graph));
  graph.nodes[0] = (LDKScriptNode){.id = 1, .kind = LDK_SCRIPT_NODE_SCENE_START};
  graph.nodes[1] = (LDKScriptNode){.id = 2, .kind = LDK_SCRIPT_NODE_ADD, .input_count = 3};
  graph.nodes[2] = (LDKScriptNode){.id = 3, .kind = LDK_SCRIPT_NODE_PRINT};
  graph.nodes[3] = (LDKScriptNode){.id = 4, .kind = LDK_SCRIPT_NODE_FLOAT, .value = 30};
  graph.node_count = 4;
  strcpy(graph.nodes[1].literals[0], "5");
  strcpy(graph.nodes[1].literals[1], "7");
  strcpy(graph.nodes[1].literals[2], "9");
  graph.links[0] = (LDKScriptLink){5, 1, LDK_SCRIPT_PIN_EXEC_OUT, 3, LDK_SCRIPT_PIN_EXEC_IN};
  graph.links[1] = (LDKScriptLink){6, 2, LDK_SCRIPT_PIN_FLOAT_OUT, 3, LDK_SCRIPT_PIN_FLOAT_A};
  graph.links[2] = (LDKScriptLink){7, 4, LDK_SCRIPT_PIN_FLOAT_OUT, 2, ldk_script_variadic_pin(2)};
  graph.link_count = 3;
  LDKScriptResult result;
  ScriptLoopPrints prints = {0};
  ASSERT_EQ(ldk_script_variadic_pin(0), LDK_SCRIPT_PIN_FLOAT_A);
  ASSERT_EQ(ldk_script_variadic_pin(1), LDK_SCRIPT_PIN_FLOAT_B);
  if (s_test_fixture_run(&graph))
  {
    ASSERT_TRUE(s_run_loop(&graph, &result, &prints));
    ASSERT_EQ(prints.count, 1u);
    ASSERT_TRUE(prints.values[0] == 42);
  }
  /* The first two pin IDs remain stable at the maximum supported count. */
  graph.nodes[1].input_count = LDK_FUNCTION_PARAMETER_CAPACITY;
  LDKTypeRef type;
  ASSERT_TRUE(ldk_script_node_pin_type(&graph.nodes[1],
      ldk_script_variadic_pin(LDK_FUNCTION_PARAMETER_CAPACITY - 1u), false, &type));
  ASSERT_EQ(type, LDK_FIELD_FLOAT);
  ASSERT_FALSE(ldk_script_node_pin_type(&graph.nodes[1],
      ldk_script_variadic_pin(LDK_FUNCTION_PARAMETER_CAPACITY), false, &type));
  prints.count = 0;
  if (s_test_fixture_run(&graph))
  {
    ASSERT_TRUE(s_run_loop(&graph, &result, &prints));
    ASSERT_TRUE(prints.values[0] == 42);
  }
  graph.nodes[1].input_count = 3;
  const char *path = "ldk_script_variadic_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, &graph, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_EQ(loaded.nodes[1].input_count, 3u);
  ASSERT_TRUE(!strcmp(loaded.nodes[1].literals[2], "9") ||
      strtof(loaded.nodes[1].literals[2], NULL) == 9.0f);
  prints.count = 0;
  if (s_test_fixture_run(&loaded))
  {
    ASSERT_TRUE(s_run_loop(&loaded, &result, &prints));
    ASSERT_TRUE(prints.values[0] == 42);
  }
  loaded.nodes[1].input_count = 2;
  loaded.nodes[1].literals[2][0] = 0;
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  loaded.link_count = 2;
  ASSERT_TRUE(ldk_script_validate(&loaded, &result));
  loaded.nodes[1].input_count = 1;
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  loaded.nodes[1].input_count = LDK_FUNCTION_PARAMETER_CAPACITY + 1u;
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  loaded.nodes[1].input_count = 3;
  loaded.nodes[1].kind = LDK_SCRIPT_NODE_MULTIPLY;
  strcpy(loaded.nodes[1].literals[0], "2");
  strcpy(loaded.nodes[1].literals[1], "3");
  strcpy(loaded.nodes[1].literals[2], "7");
  prints.count = 0;
  if (s_test_fixture_run(&loaded))
  {
    ASSERT_TRUE(s_run_loop(&loaded, &result, &prints));
    ASSERT_TRUE(prints.values[0] == 42);
  }
  loaded.nodes[1].kind = LDK_SCRIPT_NODE_DIVIDE;
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  /* Integer folding must check overflow at every step. */
  loaded.nodes[1].kind = LDK_SCRIPT_NODE_I32_MULTIPLY;
  strcpy(loaded.nodes[1].literals[0], "2147483647");
  strcpy(loaded.nodes[1].literals[1], "1");
  strcpy(loaded.nodes[1].literals[2], "2");
  loaded.nodes[3] = (LDKScriptNode){.id = 4, .kind = LDK_SCRIPT_NODE_I32_TO_FLOAT};
  loaded.links[1].to_node = 4;
  loaded.links[2] = (LDKScriptLink){7, 4, LDK_SCRIPT_PIN_FLOAT_OUT, 3, LDK_SCRIPT_PIN_FLOAT_A};
  loaded.link_count = 3;
  if (s_test_fixture_run(&loaded))
  {
    ASSERT_FALSE(s_run_loop(&loaded, &result, &prints));
    ASSERT_TRUE(strstr(result.error, "overflow") != NULL);
  }
  /* Logical reductions retain the existing eager evaluation semantics. */
  loaded.nodes[1] = (LDKScriptNode){.id = 2, .kind = LDK_SCRIPT_NODE_AND, .input_count = 3};
  strcpy(loaded.nodes[1].literals[0], "true");
  strcpy(loaded.nodes[1].literals[1], "true");
  strcpy(loaded.nodes[1].literals[2], "false");
  loaded.nodes[3] = (LDKScriptNode){.id = 4, .kind = LDK_SCRIPT_NODE_BRANCH};
  loaded.links[0].to_node = 4;
  loaded.links[2].from_pin = LDK_SCRIPT_PIN_EXEC_OUT;
  loaded.links[2].to_pin = LDK_SCRIPT_PIN_EXEC_IN;
  strcpy(loaded.nodes[2].literals[0], "42");
  prints.count = 0;
  if (s_test_fixture_run(&loaded))
  {
    ASSERT_TRUE(s_run_loop(&loaded, &result, &prints));
    ASSERT_EQ(prints.count, 0u);
  }
  loaded.nodes[1].kind = LDK_SCRIPT_NODE_OR;
  if (s_test_fixture_run(&loaded))
  {
    ASSERT_TRUE(s_run_loop(&loaded, &result, &prints));
    ASSERT_EQ(prints.count, 1u);
    ASSERT_TRUE(prints.values[0] == 42);
  }
  ldk_script_clear(&graph);
  ldk_script_clear(&loaded);
  return 0;
}

static int test_script_loop_budget(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph != NULL);
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph->nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_FOR_RANGE};
  strcpy(graph->nodes[1].literals[1], "2147483647");
  graph->node_count = 2;
  graph->links[0] = (LDKScriptLink){3, 1, LDK_SCRIPT_PIN_EXEC_OUT, 2, LDK_SCRIPT_PIN_EXEC_IN};
  graph->link_count = 1;
  LDKScriptResult result;
  if (s_test_fixture_run(graph))
  {
    ASSERT_FALSE(s_test_scene_start(graph, &result));
    ASSERT_TRUE(strstr(result.error, "budget exceeded") != NULL);
  }
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_variables(void)
{
  LDKScript *graph = s_fixture_create();
  LDKScript *loaded = s_fixture_create();
  ASSERT_TRUE(graph && loaded);
  graph->variable_count = 1;
  graph->variables[0] = (LDKScriptVariable){.id = 50, .type = LDK_FIELD_FLOAT,
      .name = "Total", .initial = "2.0"};
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph->nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_FOR_RANGE};
  strcpy(graph->nodes[1].literals[1], "3");
  graph->nodes[2] = (LDKScriptNode){.id = 3, .kind = LDK_SCRIPT_NODE_VARIABLE_GET,
      .variable_id = 50, .variable_type = LDK_FIELD_FLOAT};
  graph->nodes[3] = (LDKScriptNode){4, LDK_SCRIPT_NODE_ADD};
  strcpy(graph->nodes[3].literals[1], "1.0");
  graph->nodes[4] = (LDKScriptNode){.id = 5, .kind = LDK_SCRIPT_NODE_VARIABLE_SET,
      .variable_id = 50, .variable_type = LDK_FIELD_FLOAT};
  graph->nodes[5] = (LDKScriptNode){6, LDK_SCRIPT_NODE_PRINT};
  graph->nodes[6] = (LDKScriptNode){7, LDK_SCRIPT_NODE_SCENE_START};
  graph->nodes[7] = (LDKScriptNode){8, LDK_SCRIPT_NODE_PRINT};
  graph->node_count = 8;
  graph->links[0] = (LDKScriptLink){10, 1, LDK_SCRIPT_PIN_EXEC_OUT, 2, LDK_SCRIPT_PIN_EXEC_IN};
  graph->links[1] = (LDKScriptLink){11, 2, LDK_SCRIPT_PIN_EXEC_BODY, 5, LDK_SCRIPT_PIN_EXEC_IN};
  graph->links[2] = (LDKScriptLink){12, 3, LDK_SCRIPT_PIN_FLOAT_OUT, 4, LDK_SCRIPT_PIN_FLOAT_A};
  graph->links[3] = (LDKScriptLink){13, 4, LDK_SCRIPT_PIN_FLOAT_OUT, 5, LDK_SCRIPT_PIN_FLOAT_A};
  graph->links[4] = (LDKScriptLink){14, 2, LDK_SCRIPT_PIN_EXEC_OUT, 6, LDK_SCRIPT_PIN_EXEC_IN};
  graph->links[5] = (LDKScriptLink){15, 3, LDK_SCRIPT_PIN_FLOAT_OUT, 6, LDK_SCRIPT_PIN_FLOAT_A};
  graph->links[6] = (LDKScriptLink){16, 7, LDK_SCRIPT_PIN_EXEC_OUT, 8, LDK_SCRIPT_PIN_EXEC_IN};
  graph->links[7] = (LDKScriptLink){17, 3, LDK_SCRIPT_PIN_FLOAT_OUT, 8, LDK_SCRIPT_PIN_FLOAT_A};
  graph->link_count = 8;
  LDKScriptResult result;
  ASSERT_TRUE(ldk_script_validate(graph, &result));
  strcpy(graph->variables[0].name, "Renamed total");
  const char *path = "ldk_script_variables_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, graph, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, loaded, &result));
  ASSERT_EQ(loaded->variable_count, 1u);
  ASSERT_TRUE(!strcmp(loaded->variables[0].name, "Renamed total"));
  ASSERT_EQ(loaded->nodes[2].variable_id, 50u);
  for (u32 i = 0; i < 2; ++i)
  {
    ScriptLoopPrints prints = {0};
    if (s_test_fixture_run(loaded))
    {
      ASSERT_TRUE(s_run_loop(loaded, &result, &prints));
      ASSERT_EQ(prints.count, 2u);
      ASSERT_TRUE(prints.values[0] == 5.0f && prints.values[1] == 5.0f);
    }
    LDKFunctionValue initial;
    ASSERT_TRUE(ldk_script_literal_parse(LDK_FIELD_FLOAT, loaded->variables[0].initial, &initial));
    ASSERT_TRUE(initial.f32 == 2.0f);
  }
  loaded->nodes[2].variable_type = LDK_FIELD_BOOL;
  ASSERT_FALSE(ldk_script_validate(loaded, &result));
  loaded->nodes[2].variable_type = LDK_FIELD_FLOAT;
  loaded->nodes[2].variable_id = 999;
  ASSERT_FALSE(ldk_script_validate(loaded, &result));
  loaded->nodes[2].variable_id = 50;
  ASSERT_TRUE(ldk_script_reserve(loaded, loaded->node_count, loaded->link_count, 2u));
  loaded->variables[1] = loaded->variables[0];
  loaded->variables[1].id = 51;
  loaded->variable_count = 2;
  ASSERT_FALSE(ldk_script_validate(loaded, &result));
  s_fixture_destroy(loaded);
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_type_migration(void)
{
  const struct
  {
    LDKTypeRef type;
    const char *initial;
  } legacy[] = {
      {LDK_FIELD_FLOAT, "2.5"}, {LDK_FIELD_BOOL, "true"}, {LDK_FIELD_U32, "4294967295"},
      {LDK_FIELD_ENTITY, ""}, {LDK_FIELD_VEC3, "1, 2, 3"}, {LDK_FIELD_ASSET_PREFAB, ""},
      {LDK_FIELD_STRING, "text"}, {LDK_FIELD_I32, "-2147483648"}, {LDK_FIELD_VEC2, "1, 2"},
      {LDK_FIELD_VEC4, "1, 2, 3, 4"}, {LDK_FIELD_QUAT, "0, 0, 0, 1"},
      {LDK_FIELD_QUATDUAL, ""}, {LDK_FIELD_MAT2, ""}, {LDK_FIELD_MAT3, ""}, {LDK_FIELD_MAT4, ""},
      {LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT), "1, 2"}, {LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT), "0, 0, 0, 1"},
      {LDK_FIELD_U64, "18446744073709551615"},
  };
  LDKScript *graph = s_fixture_create();
  LDKScript *loaded = s_fixture_create();
  LDKScript *combined = s_fixture_create();
  ASSERT_TRUE(graph && loaded && combined);
  LDKScriptResult result;
  ASSERT_EQ(LDK_FIELD_BOOL, 0);
  ASSERT_EQ(LDK_FIELD_U64, 21);
  ASSERT_EQ(LDK_FIELD_ASSET_PREFAB, 23);
  ASSERT_EQ(LDK_TYPE_KIND(LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT)), LDK_FIELD_ARRAY);
  ASSERT_EQ(LDK_TYPE_ELEMENT(LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT)), LDK_FIELD_QUAT);
  ASSERT_TRUE(LDK_TYPE_ARRAY_OF(LDK_FIELD_BOOL) != LDK_FIELD_ARRAY);
  ASSERT_TRUE(ldk_script_variable_type_count() >= sizeof(legacy) / sizeof(legacy[0]));
  ASSERT_EQ(ldk_script_variable_type_get(ldk_script_variable_type_count()), LDK_FIELD_VOID);
  const char *path = "ldk_script_migration_test.script";
  char text[8192];
  for (u32 i = 0; i < sizeof(legacy) / sizeof(legacy[0]); ++i)
  {
    snprintf(text, sizeof(text),
        "script:\n  version: 3\n  variables:\n    - id: 1\n      type: %u\n"
        "      name: \"value\"\n      initial: \"%s\"\n  nodes:\n"
        "    - id: 2\n      kind: \"GetVariable\"\n      x: 0.0\n      y: 0.0\n"
        "      variable: 1\n      variable_type: %u\n  links:\n",
        i + 1u, legacy[i].initial, i + 1u);
    ASSERT_TRUE(ldk_script_from_tml(text, graph, &result));
    ASSERT_EQ(graph->variables[0].type, legacy[i].type);
    ASSERT_EQ(graph->nodes[0].variable_type, legacy[i].type);
    ASSERT_TRUE(ldk_script_save_file(path, graph, &result));
    FILE *file = fopen(path, "rb");
    ASSERT_TRUE(file != NULL);
    size_t size = fread(text, 1, sizeof(text) - 1u, file);
    fclose(file);
    remove(path);
    text[size] = 0;
    ASSERT_TRUE(s_current_script_version(text));
    if (legacy[i].type == LDK_FIELD_BOOL)
    {
      ASSERT_TRUE(strstr(text, "type: 0\n") != NULL);
      ASSERT_TRUE(strstr(text, "initial: true\n") != NULL);
    }
    if (LDK_TYPE_KIND(legacy[i].type) == LDK_FIELD_ARRAY)
      ASSERT_TRUE(strstr(text, "element_type: ") != NULL);
    ASSERT_TRUE(ldk_script_from_tml(text, loaded, &result));
    ASSERT_EQ(loaded->variables[0].type, legacy[i].type);
    ASSERT_EQ(loaded->nodes[0].variable_type, legacy[i].type);
    ASSERT_TRUE(ldk_script_validate(loaded, &result));
    /* Keep the per-type migration checks, but compile all migrated types
     * together. Each declaration and GetVariable node has a unique ID. */
    combined->variables[i] = loaded->variables[0];
    combined->variables[i].id = 2u * i + 1u;
    snprintf(combined->variables[i].name, sizeof(combined->variables[i].name),
        "value_%u", i);
    combined->nodes[i] = loaded->nodes[0];
    combined->nodes[i].id = 2u * i + 2u;
    combined->nodes[i].variable_id = combined->variables[i].id;
    ++combined->variable_count;
    ++combined->node_count;
    if (ldk_script_literal_default(legacy[i].type))
    {
      LDKFunctionValue before, after;
      ASSERT_TRUE(ldk_script_literal_parse(legacy[i].type, graph->variables[0].initial, &before));
      ASSERT_TRUE(ldk_script_literal_parse(legacy[i].type, loaded->variables[0].initial, &after));
      ASSERT_EQ(before.type, after.type);
      switch (before.type)
      {
      case LDK_FIELD_FLOAT: ASSERT_TRUE(before.f32 == after.f32); break;
      case LDK_FIELD_BOOL: ASSERT_EQ(before.boolean, after.boolean); break;
      case LDK_FIELD_I32: ASSERT_EQ(before.int32, after.int32); break;
      case LDK_FIELD_U32: ASSERT_EQ(before.uint32, after.uint32); break;
      case LDK_FIELD_U64: ASSERT_TRUE(before.uint64 == after.uint64); break;
      default: ASSERT_TRUE(!strcmp(graph->variables[0].initial, loaded->variables[0].initial)); break;
      }
    }
  }
  if (s_test_fixture_run(combined))
  {
    ASSERT_TRUE(s_test_scene_start(combined, &result));
  }
  s_fixture_destroy(combined);
  s_fixture_destroy(loaded);
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_typed_tml_values(void)
{
  LDKScript *graph = s_fixture_create();
  LDKScript *loaded = s_fixture_create();
  ASSERT_TRUE(graph && loaded);
  LDKScriptResult result;
  graph->variable_count = 2;
  graph->variables[0] = (LDKScriptVariable){.id = 1, .type = LDK_FIELD_FLOAT, .name = "Maximum"};
  snprintf(graph->variables[0].initial, sizeof(graph->variables[0].initial), "%.9g", (double)FLT_MAX);
  graph->variables[1] = (LDKScriptVariable){.id = 2, .type = LDK_FIELD_STRING, .name = "Long string"};
  memset(graph->variables[1].initial, 'x', sizeof(graph->variables[1].initial) - 1u);
  graph->variables[1].initial[0] = '\n';
  graph->variables[1].initial[1] = '"';
  graph->variables[1].initial[2] = '\\';
  const char *path = "ldk_script_typed_values_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, graph, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1u, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, loaded, &result));
  LDKFunctionValue value;
  ASSERT_TRUE(ldk_script_literal_parse(LDK_FIELD_FLOAT, loaded->variables[0].initial, &value));
  ASSERT_TRUE(value.f32 == FLT_MAX);
  ASSERT_TRUE(!strcmp(graph->variables[1].initial, loaded->variables[1].initial));
  const struct { LDKFieldType type; const char *initial; } invalid[] = {
      {LDK_FIELD_I32, "2147483648"}, {LDK_FIELD_U32, "4294967296"},
      {LDK_FIELD_U64, "\"18446744073709551616\""}, {LDK_FIELD_FLOAT, "3.5e38"},
      {LDK_FIELD_VEC3, "1.0, 2.0"}, {LDK_FIELD_BOOL, "1"},
      {LDK_FIELD_VOID, "\"\""}, {LDK_FIELD_ARRAY, "\"1\""},
  };
  for (u32 i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i)
  {
    snprintf(text, sizeof(text), "script:\n  version: 4\n  variables:\n"
        "    - id: 1\n      type: %u\n      name: \"v\"\n      initial: %s\n"
        "  nodes:\n  links:\n", (u32)invalid[i].type, invalid[i].initial);
    ASSERT_FALSE(ldk_script_from_tml(text, loaded, &result));
  }
  ASSERT_TRUE(loaded->variable_count == 2u); /* Failed loads leave the destination untouched. */
  s_fixture_destroy(loaded);
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_literal_format(void)
{
  const struct { LDKTypeRef type; const char *literal; } cases[] = {
      {LDK_FIELD_BOOL, "false"}, {LDK_FIELD_BOOL, "true"},
      {LDK_FIELD_I32, "-2147483648"}, {LDK_FIELD_U32, "4294967295"},
      {LDK_FIELD_U64, "18446744073709551615"},
      {LDK_FIELD_FLOAT, "1.23456789e-20"},
      {LDK_FIELD_VEC2, "1, -2.25"},
      {LDK_FIELD_VEC3, "0.125, -2, 3.75"},
      {LDK_FIELD_VEC4, "1, 2, 3, 4"},
      {LDK_FIELD_QUAT, "0, 0, 0, 1"},
      {LDK_FIELD_STRING, ""}, {LDK_FIELD_STRING, "Some text"},
  };
  for (u32 i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
  {
    LDKFunctionValue before, after;
    char text[LDK_FUNCTION_STRING_CAPACITY], again[LDK_FUNCTION_STRING_CAPACITY];
    ASSERT_TRUE(ldk_script_literal_parse(cases[i].type, cases[i].literal, &before));
    ASSERT_TRUE(ldk_script_literal_format(&before, text, sizeof(text)));
    ASSERT_TRUE(ldk_script_literal_parse(cases[i].type, text, &after));
    ASSERT_TRUE(ldk_script_literal_format(&after, again, sizeof(again)));
    ASSERT_TRUE(!strcmp(text, again));
    switch (before.type)
    {
    case LDK_FIELD_BOOL: ASSERT_EQ(before.boolean, after.boolean); break;
    case LDK_FIELD_I32: ASSERT_EQ(before.int32, after.int32); break;
    case LDK_FIELD_U32: ASSERT_EQ(before.uint32, after.uint32); break;
    case LDK_FIELD_U64: ASSERT_TRUE(before.uint64 == after.uint64); break;
    case LDK_FIELD_FLOAT: ASSERT_TRUE(before.f32 == after.f32); break;
    case LDK_FIELD_VEC2: ASSERT_TRUE(!memcmp(&before.vec2, &after.vec2, sizeof(Vec2))); break;
    case LDK_FIELD_VEC3: ASSERT_TRUE(!memcmp(&before.vec3, &after.vec3, sizeof(Vec3))); break;
    case LDK_FIELD_VEC4: ASSERT_TRUE(!memcmp(&before.vec4, &after.vec4, sizeof(Vec4))); break;
    case LDK_FIELD_QUAT: ASSERT_TRUE(!memcmp(&before.quat, &after.quat, sizeof(Quat))); break;
    case LDK_FIELD_STRING: ASSERT_TRUE(!strcmp(before.string, after.string)); break;
    default: ASSERT_TRUE(false); break;
    }
  }
  LDKFunctionValue value = {.type = LDK_FIELD_U64, .uint64 = UINT64_MAX};
  char small[2] = "x";
  ASSERT_FALSE(ldk_script_literal_format(&value, small, sizeof(small)));
  ASSERT_TRUE(!strcmp(small, "x"));
  value.type = LDK_FIELD_ENTITY;
  ASSERT_FALSE(ldk_script_literal_format(&value, small, sizeof(small)));
  return 0;
}

static int test_script_asset_variables(void)
{
  const LDKTypeRef types[] = {LDK_FIELD_ASSET_PREFAB, LDK_FIELD_ASSET_FONT,
      LDK_FIELD_ASSET_TEXTURE_ATLAS, LDK_FIELD_ASSET_IMAGE, LDK_FIELD_ASSET_AUDIO,
      LDK_FIELD_ASSET_KEYFRAME_ANIMATION, LDK_FIELD_ASSET_MESH,
      LDK_FIELD_ASSET_MATERIAL, LDK_FIELD_ASSET_SKYBOX};
  const char *names[] = {"prefab", "font", "atlas", "image", "audio",
      "animation", "mesh", "material", "skybox"};
  const char *null_functions[] = {"ldk_asset_prefab_null", "ldk_asset_font_null",
      "ldk_asset_texture_atlas_null", "ldk_asset_image_null", "ldk_asset_audio_null",
      "ldk_asset_keyframe_animation_null", "ldk_asset_mesh_null",
      "ldk_asset_material_null", "ldk_asset_skybox_null"};
  static LDKScript graph, loaded;
  ASSERT_TRUE(s_fixture_reset(&graph));
  LDKScriptResult result;
  const char *reference = "guid:0123456789abcdef0123456789abcdef";
  for (u32 i = 0; i < sizeof(types) / sizeof(types[0]); ++i)
  {
    ASSERT_TRUE(ldk_script_type_is_asset(types[i]));
    const LDKFunctionMeta *meta = ldk_function_metadata_find(null_functions[i]);
    ASSERT_TRUE(meta && meta->return_type == types[i]);
    if (!s_test_collecting)
    {
      LDKFunctionValue value;
      ASSERT_TRUE(ldk_function_invoke(meta, NULL, 0, &value));
      ASSERT_EQ(value.type, types[i]);
    }
    graph.variables[i].id = i + 1;
    graph.variables[i].type = types[i];
    snprintf(graph.variables[i].name, sizeof(graph.variables[i].name), "%s", names[i]);
    snprintf(graph.variables[i].initial, sizeof(graph.variables[i].initial), "%s", reference);
    graph.nodes[i] = (LDKScriptNode){.id = 100 + i, .kind = LDK_SCRIPT_NODE_VARIABLE_GET,
        .variable_id = i + 1, .variable_type = types[i]};
    ++graph.variable_count;
    ++graph.node_count;
  }
  ASSERT_TRUE(ldk_script_validate(&graph, &result));
  const char *path = "ldk_script_asset_variables_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, &graph, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_EQ(loaded.variable_count, graph.variable_count);
  for (u32 i = 0; i < loaded.variable_count; ++i)
  {
    ASSERT_EQ(loaded.variables[i].type, types[i]);
    ASSERT_TRUE(!strcmp(loaded.variables[i].initial, reference));
    loaded.variables[i].initial[0] = 0;
  }
  if (s_test_fixture_run(&loaded))
  {
    ASSERT_TRUE(s_test_scene_start(&loaded, &result));
  }
  strcpy(loaded.variables[0].initial, "../invalid.prefab");
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  loaded.variables[0].initial[0] = 0;
  loaded.nodes[0].variable_type = LDK_FIELD_ASSET_AUDIO;
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  ldk_script_clear(&graph);
  ldk_script_clear(&loaded);
  return 0;
}

static int test_script_gameplay_catalog(void)
{
  const char *names[] = {
      "ldk_script_scene_count", "ldk_script_scene_current", "ldk_script_scene_current_path",
      "ldk_script_scene_name", "ldk_script_scene_path", "ldk_script_scene_find",
      "ldk_script_scene_load_index", "ldk_script_scene_load", "ldk_script_scene_load_next",
      "ldk_script_scene_reload", "ldk_script_key_is_pressed", "ldk_script_key_down",
      "ldk_script_key_up", "ldk_script_mouse_is_pressed", "ldk_script_mouse_down",
      "ldk_script_mouse_up", "ldk_script_mouse_wheel_delta", "ldk_script_mouse_position",
      "ldk_script_mouse_delta", "ldk_script_component_add", "ldk_script_component_has",
      "ldk_script_entity_name_hash", "ldk_script_first_child", "ldk_script_next_sibling",
      "ldk_script_child_count", "ldk_script_child_at", "ldk_script_child_find",
      "ldk_script_entity_reference_resolve", "ldk_script_world_position_get",
      "ldk_script_world_position_set", "ldk_script_world_rotation_get",
      "ldk_script_world_rotation_set", "ldk_scenegraph_set_parent", "ldk_scenegraph_detach",
  };
  for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
  {
    const LDKFunctionMeta *meta = ldk_function_metadata_find(names[i]);
    ASSERT_TRUE(meta && meta->invoke && !meta->pure);
  }
  const LDKFunctionMeta *scene = ldk_function_metadata_find("ldk_script_scene_path");
  ASSERT_EQ(scene->return_type, LDK_FIELD_STRING);
  ASSERT_EQ(scene->parameters[0].type, LDK_FIELD_U32);
  const LDKFunctionMeta *key = ldk_function_metadata_find("ldk_script_key_down");
  const LDKEnumMeta *keys = ldk_script_callable_input_enum(key, 0u);
  ASSERT_TRUE(keys && keys->count > 0u && !strcmp(keys->name, "LDKKeycode"));
  bool found = false;
  for (u32 i = 0; i < keys->count; ++i)
    if (!strcmp(keys->options[i].name, "LDK_KEYCODE_SPACE")) found = true;
  ASSERT_TRUE(found);
  const LDKFunctionMeta *mouse = ldk_function_metadata_find("ldk_script_mouse_down");
  const LDKEnumMeta *buttons = ldk_script_callable_input_enum(mouse, 0u);
  ASSERT_TRUE(buttons && buttons->count == 5u);
  ASSERT_TRUE(ldk_script_callable_input_enum(mouse, 1u) == NULL);
  const LDKFunctionMeta *world = ldk_function_metadata_find("ldk_script_world_rotation_get");
  ASSERT_EQ(world->output_count, 1u);
  ASSERT_EQ(world->outputs[0].type, LDK_FIELD_QUAT);
  return 0;
}

static int test_script_rendering_catalog(void)
{
  const char *names[] = {
      "ldk_script_mesh_set", "ldk_script_mesh_index_set", "ldk_script_mesh_material_count",
      "ldk_script_mesh_cube_get",
      "ldk_script_mesh_cone_get",
      "ldk_script_mesh_sphere_get",
      "ldk_script_mesh_capsule_get",
      "ldk_script_mesh_plane_get",
      "ldk_script_mesh_quad_get",
      "ldk_asset_manager_mesh_name", "ldk_asset_manager_mesh_material_slot_name",
      "ldk_asset_manager_mesh_submesh_count", "ldk_asset_manager_mesh_node_count",
      "ldk_script_raycast_plane", "ldk_script_raycast_triangle", "ldk_script_raycast_mesh",
      "ldk_script_raycast_mesh_transformed", "ldk_script_raycast_entity",
      "ldk_script_raycast_scene_meshes", "ldk_script_screen_ray",
      "ldk_script_line_add", "ldk_script_line_set", "ldk_script_line_positions_get",
      "ldk_script_line_colors_get", "ldk_script_line_widths_get", "ldk_script_line_alphas_get",
      "ldk_script_line_remove", "ldk_script_line_count", "ldk_script_line_clear",
      "ldk_script_line_max_segments_set", "ldk_script_trail_clear",
      "ldk_script_rhi_backend_name", "ldk_script_rhi_buffer_activity",
      "ldk_script_rhi_texture_activity", "ldk_script_rhi_framebuffer_activity",
      "ldk_script_rhi_buffer_upload_bytes", "ldk_script_rhi_geometry_upload_bytes",
      "ldk_script_rhi_other_upload_bytes",
  };
  for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
  {
    const LDKFunctionMeta *meta = ldk_script_callable_find(names[i]);
    ASSERT_TRUE(meta && meta->invoke && !meta->event);
  }
  const LDKFunctionMeta *cube = ldk_script_callable_find("ldk_script_mesh_cube_get");
  ASSERT_EQ(cube->return_type, LDK_FIELD_ASSET_MESH);
  ASSERT_EQ(cube->parameter_count, 0u);
  ASSERT_FALSE(cube->pure);
  const LDKFunctionMeta *integer = ldk_event_metadata_find("ldk_animation_event_integer");
  const LDKFunctionMeta *string = ldk_event_metadata_find("ldk_animation_event_string");
  ASSERT_TRUE(integer && string);
  ASSERT_EQ(integer->parameter_count, 3u);
  ASSERT_EQ(string->parameter_count, 3u);
  ASSERT_EQ(integer->parameters[0].type, LDK_FIELD_ENTITY);
  ASSERT_EQ(integer->parameters[1].type, LDK_FIELD_FLOAT);
  ASSERT_EQ(integer->parameters[2].type, LDK_FIELD_I32);
  ASSERT_EQ(string->parameters[2].type, LDK_FIELD_STRING);
  const LDKFunctionMeta *scene = ldk_script_callable_find("ldk_script_raycast_scene_meshes");
  ASSERT_EQ(scene->return_type, LDK_FIELD_ENTITY);
  ASSERT_EQ(scene->output_count, 3u);
  const LDKFunctionMeta *bytes = ldk_script_callable_find("ldk_script_rhi_geometry_upload_bytes");
  ASSERT_EQ(bytes->output_count, 3u);
  for (u32 i = 0; i < bytes->output_count; ++i)
    ASSERT_EQ(bytes->outputs[i].type, LDK_FIELD_U64);
  return 0;
}

/* Exercise the builder through a compiled script without a renderer.
 * The instance owns the builder even when the graph omits Destroy. */
static int test_script_mesh_builder_scope(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph != NULL);
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  ASSERT_TRUE(s_native_node(&graph->nodes[1], 2, "ldk_script_mesh_builder_create"));
  for (u32 i = 0; i < 3u; ++i)
  {
    ASSERT_TRUE(s_native_node(&graph->nodes[2u + i], 3u + i,
        "ldk_script_mesh_builder_vertex_add"));
    strcpy(graph->nodes[2u + i].literals[1], i == 0 ? "0, 0, 0" : i == 1 ? "1, 0, 0" : "0, 1, 0");
    strcpy(graph->nodes[2u + i].literals[2], "0, 0, 1");
    strcpy(graph->nodes[2u + i].literals[3], "0, 0");
    strcpy(graph->nodes[2u + i].literals[4], "4294967295");
  }
  ASSERT_TRUE(s_native_node(&graph->nodes[5], 6, "ldk_script_mesh_builder_triangle_add"));
  ASSERT_TRUE(s_native_node(&graph->nodes[6], 7, "ldk_script_mesh_builder_triangle_count"));
  graph->nodes[7] = (LDKScriptNode){8, LDK_SCRIPT_NODE_U32_TO_FLOAT};
  graph->nodes[8] = (LDKScriptNode){9, LDK_SCRIPT_NODE_PRINT};
  graph->node_count = 9u;
  for (u32 i = 1u; i <= 6u; ++i)
    graph->links[graph->link_count++] = (LDKScriptLink){10u + i,
        i, LDK_SCRIPT_PIN_EXEC_OUT, i + 1u, LDK_SCRIPT_PIN_EXEC_IN};
  for (u32 i = 3u; i <= 7u; ++i)
    graph->links[graph->link_count++] = (LDKScriptLink){20u + i,
        2u, LDK_SCRIPT_PIN_FUNCTION_RESULT, i, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT};
  for (u32 i = 0; i < 3u; ++i)
    graph->links[graph->link_count++] = (LDKScriptLink){30u + i,
        3u + i, LDK_SCRIPT_PIN_FUNCTION_RESULT, 6u, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + 1u + i};
  graph->links[graph->link_count++] = (LDKScriptLink){40u, 7u, LDK_SCRIPT_PIN_EXEC_OUT, 9u, LDK_SCRIPT_PIN_EXEC_IN};
  graph->links[graph->link_count++] = (LDKScriptLink){41u, 7u, LDK_SCRIPT_PIN_FUNCTION_RESULT, 8u, LDK_SCRIPT_PIN_FLOAT_A};
  graph->links[graph->link_count++] = (LDKScriptLink){42u, 8u, LDK_SCRIPT_PIN_FLOAT_OUT, 9u, LDK_SCRIPT_PIN_FLOAT_A};
  LDKScriptResult result = {0};
  ScriptLoopPrints prints = {0};
  ASSERT_TRUE(ldk_script_validate(graph, &result));
  if (s_test_fixture_run(graph))
  {
    ASSERT_TRUE(s_run_loop(graph, &result, &prints));
    ASSERT_EQ(prints.count, 1u);
    ASSERT_TRUE(prints.values[0] == 1.0f);
  }
  prints.count = 0;
  if (s_test_fixture_run(graph))
  {
    ASSERT_TRUE(s_run_loop(graph, &result, &prints));
    ASSERT_EQ(prints.count, 1u);
    ASSERT_TRUE(prints.values[0] == 1.0f);
  }
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_runtime_material(void)
{
  LDKAssetManager assets = {0};
  LDKAssetSource source = {0};
  LDKMaterialDesc descriptor;
  ASSERT_TRUE(ldk_asset_manager_initialize(&assets, &source, 16u, 1u));
  ASSERT_TRUE(ldk_material_desc_defaults(LDK_MATERIAL_TYPE_VERTEX_COLOR, &descriptor));
  LDKAssetMaterial first = ldk_asset_manager_material_runtime_create(&assets, &descriptor);
  LDKAssetMaterial second = ldk_asset_manager_material_runtime_create(&assets, &descriptor);
  ASSERT_TRUE(first.h.index != X_HPOOL_NULL_INDEX);
  ASSERT_TRUE(second.h.index != X_HPOOL_NULL_INDEX && second.h.index != first.h.index);
  descriptor.args.vertex_color.color = 0x12345678u;
  ASSERT_TRUE(ldk_asset_manager_material_update(&assets, first, &descriptor));
  const LDKAssetMaterialData *a = ldk_asset_manager_material_get_const(&assets, first);
  const LDKAssetMaterialData *b = ldk_asset_manager_material_get_const(&assets, second);
  ASSERT_TRUE(a && b && a->revision == 2u && b->revision == 1u);
  ASSERT_EQ(a->descriptor.args.vertex_color.color, 0x12345678u);
  ASSERT_EQ(b->descriptor.args.vertex_color.color, 0xffffffffu);
  LDKMaterialIOContext context = {.assets = &assets};
  ASSERT_FALSE(ldk_asset_manager_material_save(&context, first, NULL));
  ASSERT_TRUE(ldk_asset_manager_material_runtime_destroy(&assets, first));
  ASSERT_FALSE(ldk_asset_manager_material_runtime_destroy(&assets, first));
  ASSERT_TRUE(ldk_asset_manager_material_get_const(&assets, first) == NULL);
  ASSERT_TRUE(ldk_asset_manager_material_get_const(&assets, second) != NULL);
  ldk_asset_manager_terminate(&assets);
  return 0;
}

static int test_script_audio_terrain_debug_catalog(void)
{
  const char *names[] = {
      "ldk_script_audio_voice_play",
      "ldk_script_audio_voice_stop",
      "ldk_script_audio_voice_is_alive",
      "ldk_script_audio_voice_is_playing",
      "ldk_script_audio_voice_volume_set",
      "ldk_script_audio_voice_position_set",
      "ldk_script_audio_voice_range_set",
      "ldk_script_audio_voice_loop_set",
      "ldk_script_audio_voice_priority_set",
      "ldk_script_terrain_heightmap_info",
      "ldk_script_terrain_heightmap_set",
      "ldk_script_terrain_heightmap_region_set",
      "ldk_script_terrain_surface_paint_set",
      "ldk_script_terrain_vegetation_density_set",
      "ldk_script_terrain_vegetation_layer_count",
      "ldk_script_terrain_vegetation_layer_id",
      "ldk_script_debug_line",
      "ldk_script_debug_arrow",
      "ldk_script_debug_box",
      "ldk_script_debug_sphere",
      "ldk_script_debug_circle",
      "ldk_script_debug_cone",
      "ldk_script_debug_axes",
      "ldk_script_debug_frustum",
  };
  for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
  {
    const LDKFunctionMeta *meta = ldk_script_callable_find(names[i]);
    ASSERT_TRUE(meta && meta->invoke && !meta->pure && !meta->event);
  }
  const LDKFunctionMeta *play = ldk_script_callable_find("ldk_script_audio_voice_play");
  ASSERT_EQ(play->return_type, LDK_FIELD_U64);
  ASSERT_EQ(play->parameters[0].type, LDK_FIELD_ASSET_AUDIO);
  ASSERT_EQ(ldk_script_callable_find("ldk_script_audio_play")->return_type, LDK_FIELD_BOOL);
  const LDKEnumMeta *priority = ldk_script_callable_input_enum(
      ldk_script_callable_find("ldk_script_audio_voice_priority_set"), 1u);
  ASSERT_TRUE(priority && priority->count == 4u);
  const LDKFunctionMeta *info = ldk_script_callable_find("ldk_script_terrain_heightmap_info");
  ASSERT_EQ(info->output_count, 3u);
  ASSERT_EQ(info->outputs[0].type, LDK_FIELD_U32);
  ASSERT_EQ(info->outputs[2].type, LDK_FIELD_BOOL);
  ASSERT_EQ(ldk_script_callable_find("ldk_script_debug_axes")->parameters[0].type, LDK_FIELD_MAT4);
  ASSERT_FALSE(ldk_script_audio_voice_is_alive(0u));
  ASSERT_FALSE(ldk_script_audio_voice_stop(UINT64_MAX));
  ASSERT_FALSE(ldk_script_audio_voice_priority_set(0u, "invalid"));
  ASSERT_FALSE(ldk_script_audio_voice_volume_set(0u, NAN));
  ASSERT_FALSE(ldk_script_audio_voice_range_set(0u, 0.0f));
  u32 width = 1u, height = 1u;
  bool has_heightmap = true;
  LDKEntity invalid = {.index = X_HPOOL_NULL_INDEX};
  ASSERT_FALSE(ldk_script_terrain_heightmap_info(invalid, &width, &height, &has_heightmap));
  ASSERT_EQ(width, 0u);
  ASSERT_EQ(height, 0u);
  ASSERT_FALSE(has_heightmap);
  ASSERT_FALSE(ldk_script_debug_line((Vec3){0}, (Vec3){1, 0, 0}, 0xffffffffu, 0.02f, true));
  return 0;
}

/* Queue capacity is scoped to the script instance, even without a renderer. */
static int test_script_debug_queue_scope(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph != NULL);
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  for (u32 i = 0; i < 2u; ++i)
  {
    LDKScriptNode *node = &graph->nodes[1u + i * 4u];
    const u32 id = 2u + i * 4u;
    ASSERT_TRUE(s_native_node(node, id, "ldk_script_debug_sphere"));
    strcpy(node->literals[0], "0, 0, 0");
    strcpy(node->literals[1], "1");
    strcpy(node->literals[2], "4096");
    strcpy(node->literals[3], "4294967295");
    strcpy(node->literals[4], "0.02");
    strcpy(node->literals[5], "true");
    node[1] = (LDKScriptNode){id + 1u, LDK_SCRIPT_NODE_BRANCH};
    node[2] = (LDKScriptNode){id + 2u, LDK_SCRIPT_NODE_PRINT};
    node[3] = (LDKScriptNode){id + 3u, LDK_SCRIPT_NODE_PRINT};
    strcpy(node[2].literals[0], "1");
    strcpy(node[3].literals[0], "0");
    const u32 link = 10u + i * 5u;
    graph->links[graph->link_count++] = (LDKScriptLink){link, id, LDK_SCRIPT_PIN_EXEC_OUT, id + 1u, LDK_SCRIPT_PIN_EXEC_IN};
    graph->links[graph->link_count++] = (LDKScriptLink){link + 1u, id, LDK_SCRIPT_PIN_FUNCTION_RESULT, id + 1u, LDK_SCRIPT_PIN_FLOAT_A};
    graph->links[graph->link_count++] = (LDKScriptLink){link + 2u, id + 1u, LDK_SCRIPT_PIN_EXEC_OUT, id + 2u, LDK_SCRIPT_PIN_EXEC_IN};
    graph->links[graph->link_count++] = (LDKScriptLink){link + 3u, id + 1u, LDK_SCRIPT_PIN_EXEC_FALSE, id + 3u, LDK_SCRIPT_PIN_EXEC_IN};
    graph->links[graph->link_count++] = (LDKScriptLink){link + 4u, i ? 4u : 1u, LDK_SCRIPT_PIN_EXEC_OUT, id, LDK_SCRIPT_PIN_EXEC_IN};
  }
  graph->node_count = 9u;
  LDKScriptResult result = {0};
  ASSERT_TRUE(ldk_script_validate(graph, &result));
  for (u32 i = 0; i < 2u; ++i)
  {
    ScriptLoopPrints prints = {0};
    if (s_test_fixture_run(graph))
    {
      ASSERT_TRUE(s_run_loop(graph, &result, &prints));
      ASSERT_EQ(prints.count, 2u);
      ASSERT_TRUE(prints.values[0] == 1.0f && prints.values[1] == 0.0f);
    }
  }
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_mouse_capture_catalog(void)
{
  const LDKFunctionMeta *set =
      ldk_script_callable_find("ldk_input_mouse_capture_set");
  const LDKFunctionMeta *active =
      ldk_script_callable_find("ldk_input_mouse_capture_is_active");
  ASSERT_TRUE(set && set->invoke && !set->pure && !set->event);
  ASSERT_EQ(set->parameter_count, 1u);
  ASSERT_EQ(set->parameters[0].type, LDK_FIELD_BOOL);
  ASSERT_EQ(set->return_type, LDK_FIELD_BOOL);
  ASSERT_TRUE(active && active->invoke && !active->pure && !active->event);
  ASSERT_EQ(active->parameter_count, 0u);
  ASSERT_EQ(active->return_type, LDK_FIELD_BOOL);
  return 0;
}

static int test_script_input_action_catalog(void)
{
  const char *names[] = {
      "ldk_script_input_action_define_digital", "ldk_script_input_action_define_axis",
      "ldk_script_input_action_define_axis2d", "ldk_script_input_action_bind_key",
      "ldk_script_input_action_bind_mouse", "ldk_script_input_action_bind_joystick_button",
      "ldk_script_input_action_bind_joystick_axis", "ldk_script_input_action_bind_joystick_stick",
      "ldk_script_input_action_bind_mouse_delta", "ldk_script_input_action_bind_mouse_wheel",
      "ldk_input_action_digital_get", "ldk_input_action_down", "ldk_input_action_up",
      "ldk_input_action_axis_get", "ldk_input_action_axis2d_get",
  };
  for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
  {
    const LDKFunctionMeta *meta = ldk_script_callable_find(names[i]);
    ASSERT_TRUE(meta && meta->invoke && !meta->pure && !meta->event);
    ASSERT_EQ(meta->parameters[0].type, LDK_FIELD_STRING);
  }
  ASSERT_EQ(ldk_script_callable_find(names[14])->return_type, LDK_FIELD_VEC2);
  ASSERT_TRUE(ldk_script_callable_input_enum(ldk_script_callable_find(names[3]), 1u));
  ASSERT_TRUE(ldk_script_callable_input_enum(ldk_script_callable_find(names[4]), 1u));
  ASSERT_TRUE(ldk_script_callable_input_enum(ldk_script_callable_find(names[5]), 2u));
  ASSERT_TRUE(ldk_script_callable_input_enum(ldk_script_callable_find(names[6]), 2u));
  return 0;
}

static int test_script_image_gamepad_catalog(void)
{
  const char *names[] = {
      "ldk_script_image_create", "ldk_script_image_clone",
      "ldk_script_image_pixel_get", "ldk_script_image_pixel_set",
      "ldk_script_image_fill", "ldk_script_image_region_fill", "ldk_script_image_apply",
      "ldk_script_joystick_count", "ldk_script_joystick_is_connected",
      "ldk_script_joystick_button_is_pressed", "ldk_script_joystick_button_down",
      "ldk_script_joystick_button_up", "ldk_script_joystick_axis_get",
      "ldk_script_joystick_vibration_set",
  };
  for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
  {
    const LDKFunctionMeta *meta = ldk_script_callable_find(names[i]);
    ASSERT_TRUE(meta && meta->invoke && !meta->pure && !meta->event);
  }
  const LDKFunctionMeta *create = ldk_script_callable_find(names[0]);
  ASSERT_EQ(create->return_type, LDK_FIELD_ASSET_IMAGE);
  ASSERT_EQ(create->parameters[3].type, LDK_FIELD_VEC4);
  const LDKFunctionMeta *get = ldk_script_callable_find(names[2]);
  ASSERT_EQ(get->output_count, 1u);
  ASSERT_EQ(get->outputs[0].type, LDK_FIELD_VEC4);
  const LDKEnumMeta *buttons = ldk_script_callable_input_enum(
      ldk_script_callable_find("ldk_script_joystick_button_down"), 1u);
  ASSERT_TRUE(buttons && !strcmp(buttons->name, "LDKJoystickButton"));
  bool found = false;
  for (u32 i = 0; i < buttons->count; ++i)
    if (!strcmp(buttons->options[i].name, "LDK_JOYSTICK_BUTTON_DPAD_DOWN")) found = true;
  ASSERT_TRUE(found);
  const LDKEnumMeta *axes = ldk_script_callable_input_enum(
      ldk_script_callable_find("ldk_script_joystick_axis_get"), 1u);
  ASSERT_TRUE(axes && axes->count == LDK_JOYSTICK_NUM_AXIS);
  /* Invalid values must not reach the platform input implementation. */
  ASSERT_FALSE(ldk_script_joystick_is_connected(UINT32_MAX));
  ASSERT_FALSE(ldk_script_joystick_button_down(UINT32_MAX, "LDK_JOYSTICK_BUTTON_A"));
  ASSERT_FALSE(ldk_script_joystick_button_up(0u, "invalid"));
  ASSERT_TRUE(ldk_script_joystick_axis_get(UINT32_MAX, "LDK_JOYSTICK_AXIS_LX") == 0.0f);
  ASSERT_FALSE(ldk_script_joystick_vibration_set(UINT32_MAX, 1.0f, 1.0f));
  ASSERT_FALSE(ldk_script_joystick_vibration_set(0u, NAN, 0.0f));
  ASSERT_EQ(ldk_script_image_create(1u, 1u, false, (Vec4){0}).h.index, X_HPOOL_NULL_INDEX);
  Vec4 color = {1, 1, 1, 1};
  ASSERT_FALSE(ldk_script_image_pixel_get(ldk_asset_image_null(), 0u, 0u, &color));
  ASSERT_TRUE(color.x == 0 && color.y == 0 && color.z == 0 && color.w == 0);
  return 0;
}

static int test_script_string_random_noise_catalog(void)
{
  const char *names[] = {
      "ldk_script_string_length",
      "ldk_script_string_equal",
      "ldk_script_string_concat",
      "ldk_script_string_contains",
      "ldk_script_string_starts_with",
      "ldk_script_string_ends_with",
      "ldk_script_string_substring",
      "ldk_script_string_replace",
      "ldk_script_string_upper",
      "ldk_script_string_lower",
      "ldk_script_string_to_float",
      "ldk_script_string_to_integer",
      "ldk_script_string_from_float",
      "ldk_script_string_from_integer",
      "ldk_script_string_format",
      "ldk_script_random_create",
      "ldk_script_random_seed_set",
      "ldk_script_random_destroy",
      "ldk_script_random_float",
      "ldk_script_random_float_range",
      "ldk_script_random_integer",
      "ldk_script_random_boolean",
      "ldk_script_random_vec2",
      "ldk_script_random_vec3",
      "ldk_script_random_circle",
      "ldk_script_random_sphere",
      "ldk_script_noise_value2",
      "ldk_script_noise_value3",
      "ldk_script_noise_perlin2",
      "ldk_script_noise_perlin3",
      "ldk_script_noise_simplex2",
      "ldk_script_noise_simplex3",
      "ldk_script_noise_voronoi2",
      "ldk_script_noise_voronoi3",
      "ldk_script_noise_fbm2",
      "ldk_script_noise_fbm3",
  };
  for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
  {
    const LDKFunctionMeta *meta = ldk_script_callable_find(names[i]);
    ASSERT_TRUE(meta && meta->invoke && !meta->event);
    ASSERT_TRUE(meta->pure == (strstr(names[i], "ldk_script_random_") == NULL));
  }
  const LDKFunctionMeta *format = ldk_script_callable_find("ldk_script_string_format");
  ASSERT_EQ(format->parameter_count, 4u);
  LDKFunctionValue args[4] = {
      {.type = LDK_FIELD_STRING, .string = "{0}: {1} {{ {2} }}"},
      {.type = LDK_FIELD_STRING, .string = "HP"},
      {.type = LDK_FIELD_STRING, .string = "10"},
      {.type = LDK_FIELD_STRING, .string = "max"},
  };
  LDKFunctionValue out;
  ASSERT_TRUE(ldk_function_invoke(format, args, 4u, &out));
  ASSERT_TRUE(!strcmp(out.string, "HP: 10 { max }"));
  args[3].string = NULL;
  ASSERT_FALSE(ldk_function_invoke(format, args, 4u, &out));
  ASSERT_EQ(ldk_script_string_length("A\xc3\xa9\xf0\x9f\x8c\x8d"), 3u);
  ASSERT_TRUE(!strcmp(ldk_script_string_substring("A\xc3\xa9\xf0\x9f\x8c\x8d", 1u, 2u), "\xc3\xa9\xf0\x9f\x8c\x8d"));
  ASSERT_EQ(ldk_script_string_length("\xc0\x80"), 0u);
  ASSERT_TRUE(ldk_script_string_ends_with("ab-ab", "ab"));
  ASSERT_TRUE(ldk_script_string_starts_with("abc", ""));
  ASSERT_TRUE(!strcmp(ldk_script_string_replace("aba aba", "aba", "X"), "X X"));
  ASSERT_TRUE(!strcmp(ldk_script_string_upper("\xc3\xa9" "aZ"), "\xc3\xa9" "AZ"));
  ASSERT_TRUE(!strcmp(ldk_script_string_lower("AbC"), "abc"));
  char long_text[LDK_FUNCTION_STRING_CAPACITY];
  memset(long_text, 'a', sizeof(long_text) - 1u);
  long_text[sizeof(long_text) - 1u] = 0;
  ASSERT_EQ(strlen(ldk_script_string_concat(long_text, "")), sizeof(long_text) - 1u);
  ASSERT_EQ(strlen(ldk_script_string_concat(long_text, "x")), sizeof(long_text));
  ASSERT_EQ(strlen(ldk_script_string_replace(long_text, "a", "bb")), 2u * (sizeof(long_text) - 1u));
  i32 integer;
  float number;
  ASSERT_TRUE(ldk_script_string_to_integer("-2147483648", &integer) && integer == INT32_MIN);
  ASSERT_FALSE(ldk_script_string_to_integer("2147483648", &integer));
  ASSERT_FALSE(ldk_script_string_to_integer("42x", &integer));
  ASSERT_TRUE(ldk_script_string_to_float(" 1.25 ", &number) && number == 1.25f);
  ASSERT_FALSE(ldk_script_string_to_float("nan", &number));
  ASSERT_FALSE(ldk_script_string_to_float("1e1000", &number));
  ASSERT_TRUE(!strcmp(ldk_script_string_from_integer(INT32_MIN), "-2147483648"));
  ASSERT_TRUE(!strcmp(ldk_script_string_from_float(1.25f, 2u), "1.25"));
  ASSERT_EQ(ldk_script_random_create(1u), 0u);
  ASSERT_FALSE(ldk_script_random_seed_set(1u, 1u));
  ASSERT_FALSE(ldk_script_random_destroy(1u));
  for (u32 i = 0; i < 50u; ++i)
  {
    Vec2 p = {(float)i * 0.23f - 6.0f, (float)i * 0.17f};
    Vec3 q = {p.x, p.y, 0.37f};
    float samples[] = {ldk_script_noise_value2(p, 42), ldk_script_noise_value3(q, 42),
        ldk_script_noise_perlin2(p, 42), ldk_script_noise_perlin3(q, 42),
        ldk_script_noise_simplex2(p, 42), ldk_script_noise_simplex3(q, 42),
        ldk_script_noise_voronoi2(p, 42), ldk_script_noise_voronoi3(q, 42),
        ldk_script_noise_fbm2(p, 42, 4, 2.0f, 0.5f), ldk_script_noise_fbm3(q, 42, 4, 2.0f, 0.5f)};
    for (u32 j = 0; j < sizeof(samples) / sizeof(samples[0]); ++j)
      ASSERT_TRUE(isfinite(samples[j]) && samples[j] >= 0.0f && samples[j] <= 1.0f);
    ASSERT_TRUE(samples[0] == ldk_script_noise_value2(p, 42));
    ASSERT_TRUE(samples[5] == ldk_script_noise_simplex3(q, 42));
  }
  Vec2 p = {0.37f, -0.81f};
  ASSERT_TRUE(ldk_script_noise_value2(p, 42) != ldk_script_noise_value2(p, 43));
  ASSERT_TRUE(ldk_script_noise_perlin2(p, 42) == ldk_script_noise_fbm2(p, 42, 1, 2.0f, 0.5f));
  ASSERT_TRUE(ldk_script_noise_simplex3((Vec3){NAN, 0, 0}, 42) == 0.0f);
  ASSERT_TRUE(ldk_script_noise_fbm2(p, 42, 17, 2.0f, 0.5f) == 0.0f);
  return 0;
}

/* Distinct inline strings must survive save/load and the prepared executor. */
static int test_script_multiple_string_literals(void)
{
  LDKScript *graph = s_fixture_create(), *loaded = s_fixture_create();
  ASSERT_TRUE(graph && loaded);
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  ASSERT_TRUE(s_native_node(&graph->nodes[1], 2, "ldk_script_string_format"));
  strcpy(graph->nodes[1].literals[0], "{0}|{1}|{2}");
  strcpy(graph->nodes[1].literals[1], "A");
  strcpy(graph->nodes[1].literals[2], "BC");
  strcpy(graph->nodes[1].literals[3], "D\"E\\F");
  LDKTypeRef type;
  for (u32 i = 0; i < 4u; ++i)
  {
    ASSERT_TRUE(ldk_script_node_input_type(&graph->nodes[1], i, &type));
    ASSERT_EQ(type, LDK_FIELD_STRING);
  }
  ASSERT_FALSE(ldk_script_node_input_type(&graph->nodes[1], 4u, &type));
  ASSERT_FALSE(ldk_script_node_input_type(&graph->nodes[1], UINT32_MAX, &type));
  ASSERT_TRUE(s_native_node(&graph->nodes[2], 3, "ldk_script_string_equal"));
  strcpy(graph->nodes[2].literals[1], "A|BC|D\"E\\F");
  graph->nodes[3] = (LDKScriptNode){4, LDK_SCRIPT_NODE_BRANCH};
  graph->nodes[4] = (LDKScriptNode){5, LDK_SCRIPT_NODE_PRINT};
  graph->nodes[5] = (LDKScriptNode){6, LDK_SCRIPT_NODE_PRINT};
  strcpy(graph->nodes[4].literals[0], "1");
  strcpy(graph->nodes[5].literals[0], "0");
  graph->node_count = 6u;
  const LDKScriptLink links[] = {
      {10, 1, LDK_SCRIPT_PIN_EXEC_OUT, 4, LDK_SCRIPT_PIN_EXEC_IN},
      {11, 2, LDK_SCRIPT_PIN_FUNCTION_RESULT, 3, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT},
      {12, 3, LDK_SCRIPT_PIN_FUNCTION_RESULT, 4, LDK_SCRIPT_PIN_FLOAT_A},
      {13, 4, LDK_SCRIPT_PIN_EXEC_OUT, 5, LDK_SCRIPT_PIN_EXEC_IN},
      {14, 4, LDK_SCRIPT_PIN_EXEC_FALSE, 6, LDK_SCRIPT_PIN_EXEC_IN},
  };
  memcpy(graph->links, links, sizeof(links));
  graph->link_count = sizeof(links) / sizeof(links[0]);
  LDKScriptResult result = {0};
  ASSERT_TRUE(ldk_script_validate(graph, &result));
  const char *path = "ldk_script_multiple_strings_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, graph, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1u, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, loaded, &result));
  ASSERT_TRUE(strstr(text, "input_0:") && !strstr(text, "input_string:"));
  for (u32 i = 0u; i <= 3u; ++i)
    ASSERT_TRUE(!strcmp(loaded->nodes[1].literals[i], graph->nodes[1].literals[i]));
  ScriptLoopPrints prints = {0};
  if (s_test_fixture_run(loaded))
  {
    ASSERT_TRUE(s_run_loop(loaded, &result, &prints));
    ASSERT_EQ(prints.count, 1u);
    ASSERT_TRUE(prints.values[0] == 1.0f);
  }
  s_fixture_destroy(graph);
  s_fixture_destroy(loaded);
  return 0;
}

static int test_script_random_generator_scope(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph != NULL);
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  ASSERT_TRUE(s_native_node(&graph->nodes[1], 2, "ldk_script_random_create"));
  ASSERT_TRUE(s_native_node(&graph->nodes[2], 3, "ldk_script_random_create"));
  strcpy(graph->nodes[1].literals[0], "12345");
  strcpy(graph->nodes[2].literals[0], "12345");
  ASSERT_TRUE(s_native_node(&graph->nodes[3], 4, "ldk_script_random_float"));
  graph->nodes[4] = (LDKScriptNode){5, LDK_SCRIPT_NODE_PRINT};
  ASSERT_TRUE(s_native_node(&graph->nodes[5], 6, "ldk_script_random_float"));
  graph->nodes[6] = (LDKScriptNode){7, LDK_SCRIPT_NODE_PRINT};
  ASSERT_TRUE(s_native_node(&graph->nodes[7], 8, "ldk_script_random_seed_set"));
  strcpy(graph->nodes[7].literals[1], "12345");
  ASSERT_TRUE(s_native_node(&graph->nodes[8], 9, "ldk_script_random_float"));
  graph->nodes[9] = (LDKScriptNode){10, LDK_SCRIPT_NODE_PRINT};
  graph->node_count = 10u;
  for (u32 i = 1; i < graph->node_count; ++i)
    graph->links[graph->link_count++] = (LDKScriptLink){20u + i,
        i, LDK_SCRIPT_PIN_EXEC_OUT, i + 1u, LDK_SCRIPT_PIN_EXEC_IN};
  const LDKScriptLink links[] = {
      {40, 2, LDK_SCRIPT_PIN_FUNCTION_RESULT, 4, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT},
      {41, 3, LDK_SCRIPT_PIN_FUNCTION_RESULT, 6, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT},
      {42, 2, LDK_SCRIPT_PIN_FUNCTION_RESULT, 8, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT},
      {43, 2, LDK_SCRIPT_PIN_FUNCTION_RESULT, 9, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT},
      {44, 4, LDK_SCRIPT_PIN_FUNCTION_RESULT, 5, LDK_SCRIPT_PIN_FLOAT_A},
      {45, 6, LDK_SCRIPT_PIN_FUNCTION_RESULT, 7, LDK_SCRIPT_PIN_FLOAT_A},
      {46, 9, LDK_SCRIPT_PIN_FUNCTION_RESULT, 10, LDK_SCRIPT_PIN_FLOAT_A},
  };
  memcpy(graph->links + graph->link_count, links, sizeof(links));
  graph->link_count += sizeof(links) / sizeof(links[0]);
  LDKScriptResult result = {0};
  ASSERT_TRUE(ldk_script_validate(graph, &result));
  ScriptLoopPrints a = {0}, b = {0};
  if (s_test_fixture_run(graph))
  {
    ASSERT_TRUE(s_run_loop(graph, &result, &a));
    ASSERT_TRUE(s_run_loop(graph, &result, &b));
    ASSERT_EQ(a.count, 3u);
    ASSERT_EQ(b.count, 3u);
    ASSERT_TRUE(a.values[0] >= 0.0f && a.values[0] < 1.0f);
    ASSERT_TRUE(a.values[0] == a.values[1] && a.values[0] == a.values[2]);
    ASSERT_TRUE(a.values[0] == b.values[0] && a.values[1] == b.values[1] && a.values[2] == b.values[2]);
  }
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_terrain_atlas_resource_catalog(void)
{
  const char *names[] = {
      "ldk_script_atlas_region_id",
      "ldk_script_atlas_region_find",
      "ldk_script_atlas_region_info",
      "ldk_script_atlas_region_uv",
      "ldk_script_mesh_destroy",
      "ldk_script_material_destroy",
      "ldk_script_image_destroy",
      "ldk_script_terrain_surface_paint_region_set",
      "ldk_script_terrain_vegetation_density_region_set",
  };
  for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
  {
    const LDKFunctionMeta *meta = ldk_script_callable_find(names[i]);
    ASSERT_TRUE(meta && meta->invoke && !meta->pure && !meta->event);
  }
  ASSERT_TRUE(ldk_script_callable_find("ldk_script_terrain_surface_paint_swap") == NULL);
  ASSERT_TRUE(ldk_script_callable_find("ldk_script_terrain_surface_paint_remove") == NULL);
  ASSERT_TRUE(ldk_script_callable_find("ldk_script_terrain_vegetation_layer_add") == NULL);
  ASSERT_TRUE(ldk_script_callable_find("ldk_script_terrain_vegetation_layer_remove") == NULL);
  const LDKFunctionMeta *info = ldk_script_callable_find("ldk_script_atlas_region_info");
  ASSERT_EQ(info->output_count, 2u);
  ASSERT_EQ(info->outputs[0].type, LDK_FIELD_VEC4);
  ASSERT_EQ(info->outputs[1].type, LDK_FIELD_VEC2);
  const LDKFunctionMeta *uv_meta = ldk_script_callable_find("ldk_script_atlas_region_uv");
  ASSERT_EQ(uv_meta->output_count, 1u);
  ASSERT_EQ(uv_meta->outputs[0].type, LDK_FIELD_VEC4);
  ASSERT_EQ(ldk_script_callable_find("ldk_script_atlas_region_find")->return_type, LDK_FIELD_U64);
  LDKAssetTextureAtlas atlas = ldk_asset_texture_atlas_null();
  ASSERT_EQ(ldk_script_atlas_region_id(atlas, 0u), 0u);
  ASSERT_EQ(ldk_script_atlas_region_find(atlas, "missing"), 0u);
  Vec4 rect = {1, 1, 1, 1};
  Vec2 pivot = {1, 1};
  ASSERT_FALSE(ldk_script_atlas_region_info(atlas, 1u, &rect, &pivot));
  ASSERT_TRUE(rect.x == 0 && rect.y == 0 && rect.z == 0 && rect.w == 0);
  ASSERT_TRUE(pivot.x == 0 && pivot.y == 0);
  ASSERT_FALSE(ldk_script_atlas_region_uv(atlas, 1u, &rect));
  ASSERT_FALSE(ldk_script_mesh_destroy(ldk_asset_mesh_null()));
  ASSERT_FALSE(ldk_script_material_destroy(ldk_asset_material_null()));
  ASSERT_FALSE(ldk_script_image_destroy(ldk_asset_image_null()));
  LDKEntity invalid = {.index = X_HPOOL_NULL_INDEX};
  ASSERT_FALSE(ldk_script_terrain_surface_paint_region_set(invalid, 0u,
      ldk_asset_image_null(), 0u, 0u, 1u, 1u));
  ASSERT_FALSE(ldk_script_terrain_vegetation_density_region_set(invalid, 1u,
      ldk_asset_image_null(), 0u, 0u, 1u, 1u));
  return 0;
}

static int test_script_procedural_catalog(void)
{
  const char *names[] = {
      "ldk_script_mesh_builder_create",
      "ldk_script_mesh_builder_destroy",
      "ldk_script_mesh_builder_clear",
      "ldk_script_mesh_builder_vertex_add",
      "ldk_script_mesh_builder_vertex_set",
      "ldk_script_mesh_builder_triangle_add",
      "ldk_script_mesh_builder_vertex_count",
      "ldk_script_mesh_builder_triangle_count",
      "ldk_script_mesh_builder_normals_recalculate",
      "ldk_script_mesh_builder_build",
      "ldk_script_mesh_builder_update",
      "ldk_script_instance_count_set",
      "ldk_script_instance_count_get",
      "ldk_script_instance_transform_set",
      "ldk_script_instance_transform_get",
      "ldk_script_instance_color_set",
      "ldk_script_instance_color_get",
      "ldk_script_instance_add",
      "ldk_script_instance_remove",
      "ldk_script_instance_clear",
      "ldk_script_material_create",
      "ldk_script_material_clone",
      "ldk_script_material_color_set",
      "ldk_script_material_texture_set",
      "ldk_script_material_texture_get",
      "ldk_script_material_specular_set",
      "ldk_script_material_shininess_set",
      "ldk_script_material_emission_set",
      "ldk_script_material_uv_scale_set",
      "ldk_script_material_uv_offset_set",
  };
  for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
  {
    const LDKFunctionMeta *meta = ldk_script_callable_find(names[i]);
    ASSERT_TRUE(meta && meta->invoke && !meta->event && !meta->pure);
  }
  ASSERT_EQ(ldk_script_callable_find("ldk_script_mesh_builder_create")->return_type, LDK_FIELD_U64);
  ASSERT_EQ(ldk_script_callable_find("ldk_script_mesh_builder_build")->return_type, LDK_FIELD_ASSET_MESH);
  ASSERT_EQ(ldk_script_callable_find("ldk_script_material_create")->return_type, LDK_FIELD_ASSET_MATERIAL);
  ASSERT_EQ(ldk_script_mesh_builder_create(), 0u);
  ASSERT_FALSE(ldk_script_mesh_builder_destroy(1u));
  ASSERT_EQ(ldk_script_mesh_builder_vertex_add(1u, (Vec3){0}, (Vec3){0}, (Vec2){0}, 0xffffffffu), UINT32_MAX);
  ASSERT_EQ(ldk_script_mesh_builder_build(1u).h.index, X_HPOOL_NULL_INDEX);
  ASSERT_EQ(ldk_script_material_create(false, true).h.index, X_HPOOL_NULL_INDEX);
  return 0;
}

static int test_script_raycast_outputs(void)
{
  const LDKFunctionMeta *plane = ldk_script_callable_find("ldk_script_raycast_plane");
  ASSERT_TRUE(plane && plane->pure);
  LDKFunctionValue args[] = {
      {.type = LDK_FIELD_VEC3, .vec3 = {0, 0, 2}},
      {.type = LDK_FIELD_VEC3, .vec3 = {0, 0, -4}},
      {.type = LDK_FIELD_VEC3, .vec3 = {0, 0, 0}},
      {.type = LDK_FIELD_VEC3, .vec3 = {0, 0, 1}},
  };
  LDKFunctionValue out[LDK_FUNCTION_OUTPUT_CAPACITY];
  ASSERT_TRUE(ldk_function_invoke_outputs(plane, args, 4u, out, LDK_FUNCTION_OUTPUT_CAPACITY));
  ASSERT_TRUE(out[0].boolean);
  ASSERT_TRUE(fabsf(out[1].vec3.z) <= STDXM_EPS);
  ASSERT_TRUE(fabsf(out[2].vec3.z - 1.0f) <= STDXM_EPS);
  ASSERT_TRUE(fabsf(out[3].f32 - 2.0f) <= STDXM_EPS);
  args[1].vec3 = (Vec3){1, 0, 0};
  ASSERT_TRUE(ldk_function_invoke_outputs(plane, args, 4u, out, LDK_FUNCTION_OUTPUT_CAPACITY));
  ASSERT_FALSE(out[0].boolean);
  ASSERT_TRUE(out[1].vec3.x == 0.0f && out[1].vec3.y == 0.0f &&
      out[1].vec3.z == 0.0f);
  ASSERT_TRUE(out[2].vec3.x == 0.0f && out[2].vec3.y == 0.0f &&
      out[2].vec3.z == 0.0f);
  ASSERT_TRUE(out[3].f32 == 0.0f);
  return 0;
}

static int test_script_mesh_primitives(void)
{
  for (u32 primitive = 0; primitive < LDK_MESH_PRIMITIVE_COUNT; ++primitive)
  {
    LDKMeshData mesh = {0};
    ASSERT_TRUE(ldk_mesh_primitive_create((LDKMeshPrimitive)primitive, &mesh));
    ASSERT_TRUE(mesh.vertices && mesh.indices);
    ASSERT_TRUE(mesh.vertex_count > 0u && mesh.index_count > 0u);
    ASSERT_EQ(mesh.index_count % 3u, 0u);
    for (u32 i = 0; i < mesh.index_count; ++i)
      ASSERT_TRUE(mesh.indices[i] < mesh.vertex_count);
    ldk_mesh_data_destroy(&mesh);
  }
  ASSERT_FALSE(ldk_engine_is_initialized());
  const LDKFunctionMeta *cube = ldk_script_callable_find("ldk_script_mesh_cube_get");
  LDKFunctionValue out = {0};
  ASSERT_TRUE(ldk_function_invoke(cube, NULL, 0u, &out));
  ASSERT_EQ(out.mesh.h.index, X_HPOOL_NULL_INDEX);
  return 0;
}

static int test_script_rhi_without_engine(void)
{
  ASSERT_FALSE(ldk_engine_is_initialized());
  const LDKFunctionMeta *activity = ldk_script_callable_find("ldk_script_rhi_buffer_activity");
  LDKFunctionValue out[LDK_FUNCTION_OUTPUT_CAPACITY];
  ASSERT_TRUE(ldk_function_invoke_outputs(activity, NULL, 0u, out, LDK_FUNCTION_OUTPUT_CAPACITY));
  ASSERT_FALSE(out[0].boolean);
  for (u32 i = 1u; i < 4u; ++i) ASSERT_EQ(out[i].uint32, 0u);
  const LDKFunctionMeta *backend = ldk_script_callable_find("ldk_script_rhi_backend_name");
  ASSERT_TRUE(ldk_function_invoke(backend, NULL, 0u, out));
  ASSERT_TRUE(!strcmp(out[0].string, "None"));
  return 0;
}

static int test_script_entity_audio_nodes(void)
{
  const LDKFunctionMeta *entity = ldk_script_callable_find("ldk_script_entity_get");
  const LDKFunctionMeta *play = ldk_script_callable_find("ldk_script_audio_play");
  const LDKFunctionMeta *source = ldk_script_callable_find("ldk_audio_source_play");
  const LDKFunctionMeta *audio = ldk_script_callable_find("Get LDKAudioSource.audio (Component)");
  ASSERT_TRUE(entity && play && source && audio);
  ASSERT_TRUE(entity->pure && entity->invoke);
  ASSERT_EQ(entity->parameter_count, 1u);
  ASSERT_EQ(entity->parameters[0].type, LDK_FIELD_ENTITY);
  ASSERT_EQ(entity->return_type, LDK_FIELD_ENTITY);
  ASSERT_EQ(play->parameter_count, 1u);
  ASSERT_EQ(play->parameters[0].type, LDK_FIELD_ASSET_AUDIO);
  ASSERT_EQ(source->parameter_count, 1u);
  ASSERT_EQ(source->parameters[0].type, LDK_FIELD_ENTITY);
  ASSERT_EQ(audio->return_type, LDK_FIELD_ASSET_AUDIO);
  LDKFunctionValue arg = {.type = LDK_FIELD_ENTITY, .entity = {.index = 7u, .version = 2u}};
  LDKFunctionValue out;
  ASSERT_TRUE(ldk_function_invoke(entity, &arg, 1u, &out));
  ASSERT_EQ(out.entity.index, arg.entity.index);
  ASSERT_EQ(out.entity.version, arg.entity.version);

  static LDKScript graph, loaded;
  ASSERT_TRUE(s_fixture_reset(&graph));
  graph.nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  ASSERT_TRUE(s_native_node(&graph.nodes[1], 2u, entity->name));
  strcpy(graph.nodes[1].literals[0], "MusicSource");
  ASSERT_TRUE(s_native_node(&graph.nodes[2], 3u, audio->name));
  ASSERT_TRUE(s_native_node(&graph.nodes[3], 4u, play->name));
  strcpy(graph.nodes[3].literals[0], "guid:0123456789abcdef0123456789abcdef");
  graph.node_count = 4u;
  LDKTypeRef type;
  ASSERT_FALSE(ldk_script_node_pin_type(&graph.nodes[1], LDK_SCRIPT_PIN_EXEC_IN, false, &type));
  ASSERT_FALSE(ldk_script_node_pin_type(&graph.nodes[1], LDK_SCRIPT_PIN_EXEC_OUT, true, &type));
  ASSERT_TRUE(ldk_script_node_pin_type(&graph.nodes[1], LDK_SCRIPT_PIN_FUNCTION_RESULT, true, &type));
  ASSERT_EQ(type, LDK_FIELD_ENTITY);
  graph.links[0] = (LDKScriptLink){5u, 1u, LDK_SCRIPT_PIN_EXEC_OUT, 3u, LDK_SCRIPT_PIN_EXEC_IN};
  graph.links[1] = (LDKScriptLink){6u, 3u, LDK_SCRIPT_PIN_EXEC_OUT, 4u, LDK_SCRIPT_PIN_EXEC_IN};
  graph.links[2] = (LDKScriptLink){7u, 2u, LDK_SCRIPT_PIN_FUNCTION_RESULT, 3u, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT};
  graph.link_count = 3u;
  LDKScriptResult result;
  ASSERT_TRUE(ldk_script_validate(&graph, &result));
  graph.links[3] = (LDKScriptLink){8u, 2u, LDK_SCRIPT_PIN_FUNCTION_RESULT, 4u, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT};
  graph.link_count = 4u;
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  graph.links[3].from_node = 3u;
  ASSERT_TRUE(ldk_script_validate(&graph, &result));
  const char *path = "ldk_script_entity_audio_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, &graph, &result));
  char text[8192];
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  size_t size = fread(text, 1, sizeof(text) - 1u, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_EQ(loaded.link_count, 4u);
  ASSERT_TRUE(!strcmp(loaded.nodes[1].literals[0], "MusicSource"));
  ASSERT_TRUE(!strcmp(loaded.nodes[3].literals[0], graph.nodes[3].literals[0]));
  ldk_script_clear(&graph);
  ldk_script_clear(&loaded);
  return 0;
}

static int test_script_reference_literals(void)
{
  static LDKScript graph, loaded;
  ASSERT_TRUE(s_fixture_reset(&graph));
  graph.variables[0] = (LDKScriptVariable){.id = 1u, .type = LDK_FIELD_ENTITY};
  strcpy(graph.variables[0].name, "door");
  graph.variable_count = 1u;
  ASSERT_TRUE(s_native_node(&graph.nodes[0], 1u, "ldk_script_mesh_material_set"));
  strcpy(graph.nodes[0].literals[0], "MainDoor");
  strcpy(graph.nodes[0].literals[1], "0");
  strcpy(graph.nodes[0].literals[2], "guid:0123456789abcdef0123456789abcdef");
  graph.node_count = 1u;
  LDKScriptResult result;
  /* Entity variables are declarations; only scene bindings hold references.
   * Entity input literals on function nodes remain supported. */
  strcpy(graph.variables[0].initial, "MainDoor");
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  graph.variables[0].initial[0] = 0;
  ASSERT_TRUE(ldk_script_validate(&graph, &result));
  const char *path = "ldk_script_reference_literals_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, &graph, &result));
  char text[8192];
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  size_t size = fread(text, 1, sizeof(text) - 1u, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_EQ(loaded.variable_count, 1u);
  ASSERT_EQ(loaded.variables[0].type, LDK_FIELD_ENTITY);
  ASSERT_TRUE(!strcmp(loaded.variables[0].name, "door"));
  ASSERT_EQ(loaded.variables[0].initial[0], 0);
  ASSERT_TRUE(!strcmp(loaded.nodes[0].literals[0], "MainDoor"));
  ASSERT_TRUE(!strcmp(loaded.nodes[0].literals[1], "0"));
  ASSERT_TRUE(!strcmp(loaded.nodes[0].literals[2], graph.nodes[0].literals[2]));
  strcpy(loaded.nodes[0].literals[2], "../invalid.tml");
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  ldk_script_clear(&graph);
  ldk_script_clear(&loaded);
  return 0;
}

static int test_script_property_catalog(void)
{
  const LDKFunctionMeta *set = ldk_script_callable_find("Set LDKCamera.skybox_asset (Component)");
  const LDKFunctionMeta *get = ldk_script_callable_find("Get LDKCamera.skybox_asset (Component)");
  ASSERT_TRUE(set && get && !set->pure && !get->pure);
  ASSERT_EQ(ldk_script_callable_kind(set), LDK_SCRIPT_CALLABLE_COMPONENT_SET);
  ASSERT_EQ(ldk_script_callable_kind(get), LDK_SCRIPT_CALLABLE_COMPONENT_GET);
  ASSERT_TRUE(ldk_script_callable_field(set) != NULL);
  ASSERT_TRUE(!strcmp(ldk_script_callable_field(set)->name, "skybox_asset"));
  ASSERT_TRUE(!strcmp(ldk_script_callable_owner(set), "LDKCamera"));
  ASSERT_EQ(set->parameter_count, 2u);
  ASSERT_EQ(set->parameters[0].type, LDK_FIELD_ENTITY);
  ASSERT_EQ(set->parameters[1].type, LDK_FIELD_ASSET_SKYBOX);
  ASSERT_EQ(set->return_type, LDK_FIELD_BOOL);
  ASSERT_EQ(get->return_type, LDK_FIELD_ASSET_SKYBOX);
  const LDKFunctionMeta *background = ldk_script_callable_find("Set LDKCamera.background_mode (Component)");
  ASSERT_TRUE(background != NULL);
  const LDKEnumMeta *mode = ldk_script_callable_input_enum(background, 1);
  ASSERT_TRUE(mode && mode->count == 3u && !strcmp(mode->name, "LDKCameraBackgroundMode"));
  ASSERT_TRUE(ldk_script_callable_find("Get LDKParticleEmitter.particle_count (Component)") != NULL);
  ASSERT_TRUE(ldk_script_callable_find("Set LDKParticleEmitter.particle_count (Component)") == NULL);
  ASSERT_TRUE(ldk_script_callable_find("Get LDKCamera.runtime_skybox_asset (Component)") == NULL);
  ASSERT_TRUE(ldk_script_callable_find("Set LDKTransform.flags (Component)") == NULL);
  const LDKFunctionMeta *path = ldk_script_callable_find("Material to String (Asset Path)");
  ASSERT_TRUE(path && !path->pure && path->output_count == 1u);
  ASSERT_EQ(ldk_script_callable_kind(path), LDK_SCRIPT_CALLABLE_ASSET_PATH);
  ASSERT_TRUE(ldk_script_callable_field(path) == NULL);
  ASSERT_EQ(path->parameters[0].type, LDK_FIELD_ASSET_MATERIAL);
  ASSERT_EQ(path->outputs[0].type, LDK_FIELD_STRING);
  ASSERT_TRUE(ldk_script_callable_count() > ldk_function_metadata_count() + 9u);
  ASSERT_EQ(ldk_script_component_type_find("LDKCamera"), LDK_COMPONENT_TYPE_CAMERA);
  ASSERT_EQ(ldk_script_component_type_find("UnknownComponent"), 0u);
  static LDKScript graph, loaded;
  ASSERT_TRUE(s_fixture_reset(&graph));
  ASSERT_TRUE(s_native_node(&graph.nodes[0], 1, set->name));
  graph.node_count = 1;
  LDKScriptResult result;
  ASSERT_TRUE(ldk_script_validate(&graph, &result));
  const char *filename = "ldk_script_property_catalog_test.script";
  ASSERT_TRUE(ldk_script_save_file(filename, &graph, &result));
  FILE *file = fopen(filename, "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1, file);
  fclose(file);
  remove(filename);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_EQ(loaded.nodes[0].signature, graph.nodes[0].signature);
  ASSERT_TRUE(ldk_script_node_function(&loaded.nodes[0]) == set);
  ++loaded.nodes[0].signature;
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  ldk_script_clear(&graph);
  ldk_script_clear(&loaded);
  return 0;
}

static int test_script_scene_mutation(void)
{
  static LDKScript graph;
  ASSERT_TRUE(s_fixture_reset(&graph));
  graph.nodes[0] = (LDKScriptNode){.id = 1, .kind = LDK_SCRIPT_NODE_SCENE_START};
  ASSERT_TRUE(s_native_node(&graph.nodes[1], 2, "ldk_script_scene_ambient_set"));
  ASSERT_TRUE(s_native_node(&graph.nodes[2], 3, "ldk_script_scene_fog_set"));
  strcpy(graph.nodes[1].literals[0], "4294967295");
  strcpy(graph.nodes[1].literals[1], "255");
  strcpy(graph.nodes[1].literals[2], "0.75");
  strcpy(graph.nodes[2].literals[0], "true");
  strcpy(graph.nodes[2].literals[1], "255");
  strcpy(graph.nodes[2].literals[2], "0.125");
  strcpy(graph.nodes[2].literals[3], "4");
  graph.node_count = 3;
  graph.links[0] = (LDKScriptLink){4, 1, LDK_SCRIPT_PIN_EXEC_OUT, 2, LDK_SCRIPT_PIN_EXEC_IN};
  graph.links[1] = (LDKScriptLink){5, 2, LDK_SCRIPT_PIN_EXEC_OUT, 3, LDK_SCRIPT_PIN_EXEC_IN};
  graph.link_count = 2;
  if (s_test_fixture_run(&graph))
  {
    LDKSceneProperties saved = *ldk_scene_properties_get();
    LDKScriptResult result;
    bool ok = s_test_scene_start(&graph, &result);
    LDKSceneProperties changed = *ldk_scene_properties_get();
    bool restored = ldk_scene_properties_set(&saved);
    ASSERT_TRUE(ok && restored);
    ASSERT_EQ(changed.ambient_sky_color, UINT32_MAX);
    ASSERT_EQ(changed.ambient_ground_color, 255u);
    ASSERT_TRUE(changed.ambient_intensity == 0.75f);
    ASSERT_TRUE(changed.fog_enabled && changed.fog_density == 0.125f && changed.fog_start == 4.0f);
    ASSERT_EQ(changed.script_count, saved.script_count);
    for (u32 i = 0; i < saved.script_count; ++i)
      ASSERT_TRUE(!strcmp(changed.scripts[i].buf, saved.scripts[i].buf));
  }
  ldk_script_clear(&graph);
  return 0;
}

typedef struct TypedEventTest
{
  u32 calls;
  u32 value;
} TypedEventTest;

static bool s_typed_event_first(const LDKEvent *event, void *user)
{
  const LDKTypedEvent *payload = ldk_event_typed_get(event);
  TypedEventTest *state = user;
  if (payload && payload->count == 1u &&
      payload->args[0].type == LDK_FIELD_U32)
  {
    ++state->calls;
    state->value = payload->args[0].uint32;
  }
  return true;
}

static bool s_typed_event_second(const LDKEvent *event, void *user)
{
  s_typed_event_first(event, user);
  return false;
}

/* Events must resolve through the event catalog, not the native callable
 * catalog. Keep accepting the previous format after adding TriggerEvent. */
static int test_script_trigger_event_metadata_required(void)
{
  static LDKScript graph;
  LDKScriptResult result;
  ASSERT_TRUE(ldk_script_from_tml(
      "script:\n  version: 6\n  nodes:\n  links:\n", &graph, &result));
  ASSERT_TRUE(ldk_script_reserve(&graph, 1u, 0u, 0u));
  ASSERT_TRUE(s_native_node(&graph.nodes[0], 1, "ldk_script_scene_ambient_set"));
  graph.node_count = 1;
  ASSERT_TRUE(ldk_script_validate(&graph, &result));
  graph.nodes[0].kind = LDK_SCRIPT_NODE_TRIGGER_EVENT;
  ASSERT_TRUE(ldk_script_node_event(&graph.nodes[0]) == NULL);
  LDKTypeRef type;
  ASSERT_FALSE(ldk_script_node_pin_type(&graph.nodes[0],
      LDK_SCRIPT_PIN_FUNCTION_RESULT, true, &type));
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  ASSERT_TRUE(strstr(result.error, "Unknown event") != NULL);
  ASSERT_FALSE(s_test_scene_start(&graph, &result));
  ldk_script_clear(&graph);
  return 0;
}

static int test_script_typed_event_queue(void)
{
  static LDKEventQueue queue;
  TypedEventTest first = {0}, second = {0};
  LDKFunctionValue value = {.type = LDK_FIELD_U32, .uint32 = 42u};
  ASSERT_TRUE(ldk_event_queue_initialize(&queue));
  ldk_event_handler_add(&queue, s_typed_event_first, LDK_EVENT_TYPE_CUSTOM, &first);
  ldk_event_handler_add(&queue, s_typed_event_second, LDK_EVENT_TYPE_CUSTOM, &second);
  ASSERT_TRUE(ldk_event_queue_push_typed(&queue, "test_event", 1u, &value, 1u));
  value.uint32 = 99u;
  ldk_event_queue_broadcast(&queue);
  ASSERT_EQ(first.calls, 0u);
  ASSERT_EQ(ldk_event_queue_count(&queue), 1u);
  ldk_event_queue_broadcast_typed(&queue, true);
  ASSERT_EQ(first.calls, 1u);
  ASSERT_EQ(second.calls, 1u);
  ASSERT_EQ(first.value, 42u);
  ASSERT_EQ(second.value, 42u);
  ASSERT_EQ(ldk_event_queue_count(&queue), 0u);
  for (u32 i = 0; i < 1024u; ++i)
    ASSERT_TRUE(ldk_event_queue_push_typed(&queue, "test_event", 1u, &value, 1u));
  ASSERT_EQ(ldk_event_queue_count(&queue), 1024u);
  ldk_event_queue_broadcast_typed(&queue, false);
  ASSERT_EQ(ldk_event_queue_count(&queue), 0u);
  ASSERT_EQ(second.calls, 1u);
  ldk_event_queue_terminate(&queue);
  return 0;
}

/* More than the old handler and event limits; each registration is distinct. */
static int test_event_queue_growth(void)
{
  LDKEventQueue queue;
  TypedEventTest states[96] = {0};
  LDKFunctionValue value = {.type = LDK_FIELD_U32};
  ASSERT_TRUE(ldk_event_queue_initialize(&queue));
  for (u32 i = 0; i < 96u; ++i)
    ASSERT_TRUE(ldk_event_handler_try_add(&queue, s_typed_event_first,
        LDK_EVENT_TYPE_CUSTOM, &states[i]));
  ASSERT_EQ(ldk_event_handler_count(&queue), 96u);
  for (u32 i = 0; i < 1024u; ++i)
  {
    value.uint32 = i;
    ASSERT_TRUE(ldk_event_queue_push_typed(&queue, "test_event", 1u, &value, 1u));
  }
  ASSERT_EQ(ldk_event_queue_count(&queue), 1024u);
  ldk_event_queue_broadcast_typed(&queue, true);
  for (u32 i = 0; i < 96u; ++i)
  {
    ASSERT_EQ(states[i].calls, 1024u);
    ASSERT_EQ(states[i].value, 1023u);
  }
  ASSERT_EQ(ldk_event_queue_count(&queue), 0u);
  ldk_event_handler_remove(&queue, s_typed_event_first);
  ASSERT_EQ(ldk_event_handler_count(&queue), 0u);
  ASSERT_TRUE(ldk_event_queue_push_typed(&queue, "test_event", 1u, &value, 1u));
  ldk_event_queue_terminate(&queue); /* Frees pending typed payloads too. */
  ASSERT_EQ(ldk_event_queue_count(&queue), 0u);
  ASSERT_EQ(ldk_event_handler_count(&queue), 0u);
  ldk_event_queue_terminate(&queue);
  return 0;
}

typedef struct EventMutationTest
{
  LDKEventQueue *queue;
  u32 calls;
  u32 next_typed;
  u32 next_legacy;
  u32 removed_calls;
  u32 new_calls;
  bool valid;
} EventMutationTest;

static bool s_event_removed(const LDKEvent *event, void *user)
{
  (void)event;
  ++((EventMutationTest *)user)->removed_calls;
  return false;
}

static bool s_event_added(const LDKEvent *event, void *user)
{
  (void)event;
  ++((EventMutationTest *)user)->new_calls;
  return false;
}

static bool s_event_mutate(const LDKEvent *event, void *user)
{
  EventMutationTest *state = user;
  const LDKTypedEvent *payload = ldk_event_typed_get(event);
  if (!payload)
  {
    if (event->custom_event.tag != state->next_legacy++) state->valid = false;
    return false;
  }
  if (payload->count != 1u || payload->args[0].uint32 != state->next_typed++)
    state->valid = false;
  if (state->calls++ == 0u)
  {
    ldk_event_handler_remove(state->queue, s_event_removed);
    for (u32 i = 0; i < 96u; ++i)
      if (!ldk_event_handler_try_add(state->queue, s_event_added,
              LDK_EVENT_TYPE_CUSTOM, state)) state->valid = false;
    for (u32 i = 2; i < 602u; ++i)
    {
      LDKFunctionValue value = {.type = LDK_FIELD_U32, .uint32 = i};
      if (!ldk_event_queue_push_typed(state->queue, "test_event", 1u, &value, 1u))
        state->valid = false;
      LDKEvent legacy = {.type = LDK_EVENT_TYPE_CUSTOM};
      legacy.custom_event.tag = i;
      ldk_event_push(state->queue, &legacy);
    }
    /* Both recursive dispatch attempts must be ignored. The event pointer
     * and typed payload must remain valid after both arrays grew. */
    ldk_event_queue_broadcast(state->queue);
    ldk_event_queue_broadcast_typed(state->queue, true);
    if (ldk_event_typed_get(event) != payload || payload->args[0].uint32 != 0u ||
        state->calls != 1u || state->next_legacy != 0u || state->new_calls != 0u)
      state->valid = false;
  }
  return false;
}

static int test_event_queue_mutation(void)
{
  LDKEventQueue queue;
  EventMutationTest state = {.queue = &queue, .valid = true};
  ASSERT_TRUE(ldk_event_queue_initialize(&queue));
  ASSERT_TRUE(ldk_event_handler_try_add(&queue, s_event_mutate,
      LDK_EVENT_TYPE_CUSTOM, &state));
  ASSERT_TRUE(ldk_event_handler_try_add(&queue, s_event_removed,
      LDK_EVENT_TYPE_CUSTOM, &state));
  for (u32 i = 0; i < 2u; ++i)
  {
    LDKFunctionValue value = {.type = LDK_FIELD_U32, .uint32 = i};
    LDKEvent legacy = {.type = LDK_EVENT_TYPE_CUSTOM};
    legacy.custom_event.tag = i;
    ldk_event_push(&queue, &legacy);
    ASSERT_TRUE(ldk_event_queue_push_typed(&queue, "test_event", 1u, &value, 1u));
  }
  ldk_event_queue_broadcast_typed(&queue, true);
  ASSERT_TRUE(state.valid);
  ASSERT_EQ(state.calls, 2u);
  ASSERT_EQ(state.removed_calls, 0u);
  ASSERT_EQ(state.new_calls, 96u);
  ASSERT_EQ(ldk_event_handler_count(&queue), 97u);
  ASSERT_EQ(ldk_event_queue_count(&queue), 1202u);
  ldk_event_queue_broadcast(&queue);
  ASSERT_TRUE(state.valid);
  ASSERT_EQ(state.next_legacy, 602u);
  ASSERT_EQ(state.calls, 2u);
  ASSERT_EQ(ldk_event_queue_count(&queue), 600u);
  ldk_event_queue_broadcast_typed(&queue, true);
  ASSERT_TRUE(state.valid);
  ASSERT_EQ(state.calls, 602u);
  ASSERT_EQ(state.next_typed, 602u);
  ASSERT_EQ(state.new_calls, 1203u * 96u);
  ASSERT_EQ(ldk_event_queue_count(&queue), 0u);
  ldk_event_queue_terminate(&queue);
  return 0;
}

static int test_event_queue_mask_and_consumption(void)
{
  LDKEventQueue queue;
  EventMutationTest state = {0};
  LDKEvent event = {.type = LDK_EVENT_TYPE_CUSTOM};
  TypedEventTest first = {0};
  ASSERT_TRUE(ldk_event_queue_initialize(&queue));
  ASSERT_TRUE(ldk_event_handler_try_add(&queue, s_typed_event_first,
      LDK_EVENT_TYPE_CUSTOM, &first));
  ASSERT_TRUE(ldk_event_handler_try_add(&queue, s_event_added,
      LDK_EVENT_TYPE_CUSTOM, &state));
  ldk_event_push(&queue, &event);
  ldk_event_queue_broadcast(&queue);
  ASSERT_EQ(state.new_calls, 0u); /* Traditional event was consumed. */
  ldk_event_handler_mask_set(&queue, s_typed_event_first, LDK_EVENT_TYPE_WINDOW);
  ASSERT_EQ(ldk_event_handler_mask_get(&queue, s_typed_event_first), LDK_EVENT_TYPE_WINDOW);
  ldk_event_push(&queue, &event);
  ldk_event_queue_broadcast(&queue);
  ASSERT_EQ(state.new_calls, 1u);
  ldk_event_handler_remove(&queue, s_typed_event_first);
  ASSERT_EQ(ldk_event_handler_mask_get(&queue, s_typed_event_first), LDK_EVENT_TYPE_NONE);
  ldk_event_queue_terminate(&queue);
  return 0;
}

typedef struct EventDiscardTest
{
  LDKEventQueue *queue;
  u32 calls;
  bool valid;
} EventDiscardTest;

static bool s_event_discard(const LDKEvent *event, void *user)
{
  EventDiscardTest *state = user;
  if (ldk_event_typed_get(event))
  {
    if (state->calls++ == 0u)
    {
      state->valid = ldk_event_queue_push_typed(state->queue, "discard", 1u, NULL, 0u);
      ldk_event_queue_broadcast_typed(state->queue, false);
    }
  }
  return false;
}

static int test_event_queue_deferred_discard(void)
{
  LDKEventQueue queue;
  EventDiscardTest state = {.queue = &queue};
  LDKEvent legacy = {.type = LDK_EVENT_TYPE_CUSTOM};
  ASSERT_TRUE(ldk_event_queue_initialize(&queue));
  ASSERT_TRUE(ldk_event_handler_try_add(&queue, s_event_discard,
      LDK_EVENT_TYPE_CUSTOM, &state));
  ldk_event_push(&queue, &legacy);
  ASSERT_TRUE(ldk_event_queue_push_typed(&queue, "discard", 1u, NULL, 0u));
  ldk_event_queue_broadcast_typed(&queue, true);
  ASSERT_TRUE(state.valid);
  ASSERT_EQ(state.calls, 1u);
  ASSERT_EQ(ldk_event_queue_count(&queue), 1u);
  ldk_event_queue_clear(&queue);
  ASSERT_EQ(ldk_event_queue_count(&queue), 0u);
  ASSERT_EQ(ldk_event_handler_count(&queue), 1u);
  ldk_event_queue_terminate(&queue);
  return 0;
}

typedef struct EventDiscardBoundaryTest
{
  LDKEventQueue *queue;
  u32 calls;
  bool valid;
} EventDiscardBoundaryTest;

static bool s_event_discard_boundary(const LDKEvent *event, void *user)
{
  EventDiscardBoundaryTest *state = user;
  if (event->type == LDK_EVENT_TYPE_FRAME)
  {
    /* Model PLAY entered from an editor frame callback: clear old
     * gameplay events, then emit the new scene's startup notifications. */
    ldk_event_queue_broadcast_typed(state->queue, false);
    state->valid = ldk_event_queue_push_typed(
        state->queue, "start_a", 1u, NULL, 0u);
    state->valid = ldk_event_queue_push_typed(
        state->queue, "start_b", 1u, NULL, 0u) && state->valid;
  }
  else
  {
    const LDKTypedEvent *payload = ldk_event_typed_get(event);
    if (payload)
    {
      const char *expected = state->calls == 0u ? "start_a" : "start_b";
      state->valid = state->valid && state->calls < 2u &&
          strcmp(payload->name, expected) == 0;
      ++state->calls;
    }
  }
  return false;
}

static int test_event_queue_discard_boundary(void)
{
  LDKEventQueue queue;
  EventDiscardBoundaryTest state = {.queue = &queue};
  LDKEvent frame = {.type = LDK_EVENT_TYPE_FRAME,
      .frame_event.type = LDK_FRAME_EVENT_SUBMIT_AFTER};
  ASSERT_TRUE(ldk_event_queue_initialize(&queue));
  ASSERT_TRUE(ldk_event_handler_try_add(&queue, s_event_discard_boundary,
      LDK_EVENT_TYPE_FRAME | LDK_EVENT_TYPE_CUSTOM, &state));
  ASSERT_TRUE(ldk_event_queue_push_typed(&queue, "old_a", 1u, NULL, 0u));
  ldk_event_push(&queue, &frame);
  ASSERT_TRUE(ldk_event_queue_push_typed(&queue, "old_b", 1u, NULL, 0u));
  ldk_event_queue_broadcast(&queue);
  ASSERT_TRUE(state.valid);
  ASSERT_EQ(state.calls, 0u);
  ASSERT_EQ(ldk_event_queue_count(&queue), 2u);
  ldk_event_queue_broadcast_typed(&queue, true);
  ASSERT_TRUE(state.valid);
  ASSERT_EQ(state.calls, 2u);
  ASSERT_EQ(ldk_event_queue_count(&queue), 0u);
  ldk_event_queue_terminate(&queue);
  return 0;
}

static int test_script_lifecycle_events(void)
{
  const LDKFunctionMeta *start = ldk_event_metadata_find(LDK_EVENT_SCENE_START_NAME);
  const LDKFunctionMeta *update = ldk_event_metadata_find(LDK_EVENT_SCENE_UPDATE_NAME);
  const LDKFunctionMeta *stop = ldk_event_metadata_find(LDK_EVENT_SCENE_STOP_NAME);
  ASSERT_TRUE(start && update && stop);
  ASSERT_FALSE(ldk_event_metadata_can_emit(start));
  ASSERT_FALSE(ldk_event_metadata_can_emit(update));
  ASSERT_FALSE(ldk_event_metadata_can_emit(stop));
  ASSERT_EQ(start->parameter_count, 0u);
  ASSERT_EQ(update->parameter_count, 1u);
  ASSERT_EQ(update->parameters[0].type, LDK_FIELD_FLOAT);
  ASSERT_EQ(stop->parameter_count, 0u);

  static LDKScript graph;
  LDKScriptResult result;
  /* The legacy file kind migrates without changing node or execution pin IDs. */
  const char *legacy = "script:\n  version: 1\n  nodes:\n"
      "    - id: 1\n      kind: \"OnSceneStart\"\n      x: 20.0\n      y: 30.0\n"
      "    - id: 2\n      kind: \"Print\"\n      x: 100.0\n      y: 30.0\n"
      "  links:\n    - id: 3\n      from_node: 1\n      from_pin: 2\n      to_node: 2\n      to_pin: 1\n";
  ASSERT_TRUE(ldk_script_from_tml(legacy, &graph, &result));
  ASSERT_EQ(graph.nodes[0].kind, LDK_SCRIPT_NODE_ON_EVENT);
  ASSERT_TRUE(ldk_script_node_event(&graph.nodes[0]) == start);
  ASSERT_EQ(graph.links[0].from_node, 1u);
  ASSERT_EQ(graph.links[0].from_pin, LDK_SCRIPT_PIN_EXEC_OUT);
  if (s_test_fixture_run(&graph))
  {
    ASSERT_TRUE(s_test_scene_start(&graph, &result));
  }

  /* Changing the event on a generic OnEvent changes its pins. */
  graph.nodes[0].signature = update->signature;
  snprintf(graph.nodes[0].function, sizeof(graph.nodes[0].function), "%s", update->name);
  LDKTypeRef type;
  ASSERT_TRUE(ldk_script_node_pin_type(&graph.nodes[0], LDK_SCRIPT_PIN_EVENT_ARGUMENT, true, &type));
  ASSERT_EQ(type, LDK_FIELD_FLOAT);
  ASSERT_FALSE(ldk_script_node_pin_type(&graph.nodes[0], LDK_SCRIPT_PIN_EVENT_ARGUMENT, false, &type));
  ASSERT_TRUE(ldk_script_validate(&graph, &result));
  graph.nodes[0].kind = LDK_SCRIPT_NODE_TRIGGER_EVENT;
  ASSERT_FALSE(ldk_script_validate(&graph, &result));

  if (!s_test_collecting)
  {
    LDKEventQueue queue;
    ASSERT_TRUE(ldk_event_queue_initialize(&queue));
    ASSERT_FALSE(ldk_event_queue_push_typed(&queue, start->name, start->signature, NULL, 0u));
    ASSERT_FALSE(ldk_event_queue_push_typed(&queue, stop->name, stop->signature, NULL, 0u));
    LDKFunctionValue dt = {.type = LDK_FIELD_FLOAT, .f32 = 0.25f};
    ASSERT_FALSE(ldk_event_queue_push_typed(&queue, update->name, update->signature, &dt, 1u));
    ASSERT_EQ(ldk_event_queue_count(&queue), 0u);
    ldk_event_queue_terminate(&queue);
  }
  ldk_script_clear(&graph);
  return 0;
}

static int test_script_dynamic_graph(void)
{
  LDKScript graph = {0}, copy = {0}, loaded = {0};
  LDKScriptResult result = {0};
  ASSERT_TRUE(ldk_script_reserve(&graph, 195u, 194u, 48u));
  graph.node_count = 195u;
  graph.link_count = 194u;
  graph.variable_count = 48u;
  for (u32 i = 0; i < graph.variable_count; ++i)
  {
    graph.variables[i].id = 1000u + i;
    graph.variables[i].type = LDK_FIELD_FLOAT;
    snprintf(graph.variables[i].name, sizeof(graph.variables[i].name), "Variable %u", i);
    strcpy(graph.variables[i].initial, "0.0");
  }
  graph.nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  for (u32 i = 1; i <= 192u; ++i)
  {
    graph.nodes[i] = (LDKScriptNode){.id = i + 1u, .kind = LDK_SCRIPT_NODE_VARIABLE_SET,
        .variable_id = 1000u, .variable_type = LDK_FIELD_FLOAT};
    snprintf(graph.nodes[i].literals[0], sizeof(graph.nodes[i].literals[0]), "%u", i);
    graph.links[i - 1u] = (LDKScriptLink){2000u + i, i, LDK_SCRIPT_PIN_EXEC_OUT,
        i + 1u, LDK_SCRIPT_PIN_EXEC_IN};
  }
  graph.nodes[193] = (LDKScriptNode){.id = 194, .kind = LDK_SCRIPT_NODE_VARIABLE_GET,
      .variable_id = 1000u, .variable_type = LDK_FIELD_FLOAT};
  graph.nodes[194] = (LDKScriptNode){195, LDK_SCRIPT_NODE_PRINT};
  graph.links[192] = (LDKScriptLink){2193u, 193, LDK_SCRIPT_PIN_EXEC_OUT, 195, LDK_SCRIPT_PIN_EXEC_IN};
  graph.links[193] = (LDKScriptLink){2194u, 194, LDK_SCRIPT_PIN_FLOAT_OUT, 195, LDK_SCRIPT_PIN_FLOAT_A};
  ASSERT_TRUE(ldk_script_validate(&graph, &result));
  ASSERT_TRUE(ldk_script_copy(&copy, &graph));
  ldk_script_clear(&graph);
  ASSERT_EQ(copy.node_count, 195u);
  ASSERT_EQ(copy.link_count, 194u);
  ASSERT_EQ(copy.variable_count, 48u);
  const char *path = "ldk_dynamic_graph_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, &copy, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  fseek(file, 0, SEEK_END);
  long size = ftell(file);
  ASSERT_TRUE(size > 0);
  rewind(file);
  char *text = malloc((size_t)size + 1u);
  ASSERT_TRUE(text != NULL);
  size_t read = fread(text, 1, (size_t)size, file);
  fclose(file);
  remove(path);
  text[read] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  free(text);
  ldk_script_clear(&copy);
  ASSERT_EQ(loaded.node_count, 195u);
  ASSERT_EQ(loaded.link_count, 194u);
  ASSERT_EQ(loaded.variable_count, 48u);
  if (s_test_fixture_run(&loaded))
  {
    LDKScriptInstance *instance = s_test_instance_create(&loaded, &result);
    ASSERT_TRUE(instance != NULL);
    ldk_script_clear(&loaded);
    ASSERT_TRUE(ldk_script_instance_start(instance, &result));
    s_test_instance_destroy(instance);
  }
  else
    ldk_script_clear(&loaded);
  return 0;
}

typedef struct BoundedEventTest
{
  u32 calls;
  u32 values[4];
} BoundedEventTest;

static bool s_bounded_event_handler(const LDKEvent *event, void *user)
{
  BoundedEventTest *state = user;
  const LDKTypedEvent *payload = ldk_event_typed_get(event);
  if (payload && state->calls < 4u)
    state->values[state->calls++] = payload->args[0].uint32;
  return false;
}

static bool s_bounded_event_continue(void *user)
{
  return ((BoundedEventTest *)user)->calls < 2u;
}

static int test_event_queue_budget(void)
{
  LDKEventQueue queue;
  BoundedEventTest state = {0};
  ASSERT_TRUE(ldk_event_queue_initialize(&queue));
  ldk_event_queue_typed_pending_limit_set(&queue, 3u);
  ASSERT_TRUE(ldk_event_handler_try_add(&queue, s_bounded_event_handler, LDK_EVENT_TYPE_CUSTOM, &state));
  for (u32 i = 0; i < 3u; ++i)
  {
    LDKFunctionValue value = {.type = LDK_FIELD_U32, .uint32 = i};
    ASSERT_TRUE(ldk_event_queue_push_typed(&queue, "test_event", 1u, &value, 1u));
  }
  LDKFunctionValue value = {.type = LDK_FIELD_U32, .uint32 = 3u};
  ASSERT_FALSE(ldk_event_queue_push_typed(&queue, "test_event", 1u, &value, 1u));
  ASSERT_FALSE(ldk_event_queue_broadcast_typed_limited(&queue, 1u, NULL, NULL));
  ASSERT_EQ(state.calls, 1u);
  ASSERT_TRUE(ldk_event_queue_push_typed(&queue, "test_event", 1u, &value, 1u));
  ASSERT_FALSE(ldk_event_queue_broadcast_typed_limited(&queue, 10u, s_bounded_event_continue, &state));
  ASSERT_EQ(state.calls, 2u);
  ASSERT_EQ(ldk_event_queue_count(&queue), 2u);
  ASSERT_TRUE(ldk_event_queue_broadcast_typed_limited(&queue, 10u, NULL, NULL));
  ASSERT_EQ(state.calls, 4u);
  ASSERT_EQ(ldk_event_queue_count(&queue), 0u);
  for (u32 i = 0; i < 4u; ++i) ASSERT_EQ(state.values[i], i);
  ASSERT_TRUE(ldk_event_queue_push_typed(&queue, "test_event", 1u, &value, 1u));
  ldk_event_queue_broadcast_typed(&queue, false);
  ASSERT_EQ(queue.typed_pending, 0u);
  ldk_event_queue_terminate(&queue);
  return 0;
}

static void s_array_test_node(LDKScript *graph, u32 id, LDKScriptNodeKind kind,
    LDKTypeRef type)
{
  graph->nodes[graph->node_count++] = (LDKScriptNode){.id = id,
      .kind = kind, .variable_type = type};
}

static void s_array_test_link(LDKScript *graph, u32 from, u32 from_pin,
    u32 to, u32 to_pin)
{
  u32 index = graph->link_count++;
  graph->links[index] = (LDKScriptLink){100u + index, from, from_pin, to, to_pin};
}

static void s_array_test_exec(LDKScript *graph, u32 from, u32 to)
{
  s_array_test_link(graph, from, LDK_SCRIPT_PIN_EXEC_OUT, to, LDK_SCRIPT_PIN_EXEC_IN);
}

static int test_script_spatial_nodes(void)
{
  const char *names[] = {
      "ldk_script_raycast", "ldk_script_screen_raycast", "ldk_script_mouse_raycast",
      "ldk_script_sphere_cast", "ldk_script_box_cast", "ldk_script_capsule_cast",
      "ldk_script_overlap_sphere", "ldk_script_overlap_box", "ldk_script_overlap_capsule"};
  const LDKTypeRef entities = LDK_TYPE_COLLECTION_OF(LDK_FIELD_ENTITY);
  const LDKTypeRef cast[] = {LDK_FIELD_BOOL, LDK_FIELD_ENTITY, LDK_FIELD_VEC3,
      LDK_FIELD_VEC3, LDK_FIELD_FLOAT};
  const LDKTypeRef overlap[] = {entities, LDK_FIELD_U32};
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph != NULL);
  LDKScriptResult result = {0};
  for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
  {
    ASSERT_TRUE(s_fixture_reset(graph));
    s_array_test_node(graph, 1, LDK_SCRIPT_NODE_SCENE_START, 0);
    LDKScriptNode *node = &graph->nodes[graph->node_count++];
    ASSERT_TRUE(s_native_node(node, 2, names[i]));
    const LDKFunctionMeta *meta = ldk_script_node_function(node);
    ASSERT_TRUE(meta && !meta->pure && meta->parameter_count >= 2u);
    ASSERT_TRUE(!strcmp(meta->category, "Spatial"));
    u32 mask = meta->parameter_count - 2u;
    ASSERT_EQ(meta->parameters[mask].type, LDK_FIELD_U32);
    ASSERT_EQ(meta->parameters[mask + 1u].type, LDK_FIELD_ENTITY);
    const char *all = ldk_script_function_input_default(meta, mask);
    const char *ignore = ldk_script_function_input_default(meta, mask + 1u);
    ASSERT_TRUE(all && !strcmp(all, "65535") && ignore && !ignore[0]);
    ASSERT_EQ(meta->output_count, i < 6u ? 4u : 1u);
    LDKTypeRef type;
    for (u32 p = 0; p <= meta->output_count; ++p)
    {
      ASSERT_TRUE(ldk_script_node_pin_type(node, LDK_SCRIPT_PIN_FUNCTION_RESULT + p, true, &type));
      ASSERT_EQ(type, i < 6u ? cast[p] : overlap[p]);
    }
    s_array_test_exec(graph, 1, 2);
    if (i >= 6u)
    {
      s_array_test_node(graph, 3, LDK_SCRIPT_NODE_ARRAY_FOR_EACH, entities);
      s_array_test_exec(graph, 2, 3);
      s_array_test_link(graph, 2, LDK_SCRIPT_PIN_FUNCTION_RESULT, 3, LDK_SCRIPT_PIN_FLOAT_A);
      ASSERT_TRUE(ldk_script_node_pin_type(&graph->nodes[2], LDK_SCRIPT_PIN_FLOAT_OUT, true, &type));
      ASSERT_EQ(type, LDK_FIELD_ENTITY);
    }
    else
    {
      ASSERT_TRUE(ldk_script_node_pin_expand(node, LDK_SCRIPT_PIN_FUNCTION_RESULT + 2u, true, true));
      ASSERT_TRUE(ldk_script_node_pin_expand(node, LDK_SCRIPT_PIN_FUNCTION_RESULT + 3u, true, true));
    }
    ASSERT_TRUE(ldk_script_validate(graph, &result));
    /* Screen and mouse require a live camera. The other nodes must run
     * with their defaults and an unbound ignore_entity, even in an empty scene. */
    if (i != 1u && i != 2u)
    {
      if (s_test_fixture_run(graph))
      {
        LDKScriptInstance *instance = s_test_instance_create(graph, &result);
        ASSERT_TRUE(instance != NULL);
        ASSERT_TRUE(ldk_script_instance_start(instance, &result));
        s_test_instance_destroy(instance);
      }
    }
  }
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_dynamic_arrays(void)
{
  LDKScript *graph = s_fixture_create(), *loaded = s_fixture_create();
  ASSERT_TRUE(graph && loaded);
  const LDKTypeRef type = LDK_TYPE_COLLECTION_OF(LDK_FIELD_FLOAT);
  const LDKScriptNodeKind kinds[] = {
      LDK_SCRIPT_NODE_SCENE_START, LDK_SCRIPT_NODE_ARRAY_CREATE,
      LDK_SCRIPT_NODE_VARIABLE_SET, LDK_SCRIPT_NODE_VARIABLE_GET,
      LDK_SCRIPT_NODE_ARRAY_ADD, LDK_SCRIPT_NODE_ARRAY_ADD,
      LDK_SCRIPT_NODE_ARRAY_INSERT, LDK_SCRIPT_NODE_ARRAY_SET,
      LDK_SCRIPT_NODE_ARRAY_GET, LDK_SCRIPT_NODE_PRINT,
      LDK_SCRIPT_NODE_ARRAY_FOR_EACH, LDK_SCRIPT_NODE_ARRAY_REMOVE,
      LDK_SCRIPT_NODE_PRINT, LDK_SCRIPT_NODE_PRINT, LDK_SCRIPT_NODE_U32_TO_FLOAT,
      LDK_SCRIPT_NODE_ARRAY_COUNT, LDK_SCRIPT_NODE_U32_TO_FLOAT, LDK_SCRIPT_NODE_PRINT,
      LDK_SCRIPT_NODE_ARRAY_ADD, LDK_SCRIPT_NODE_ARRAY_CLEAR,
      LDK_SCRIPT_NODE_ARRAY_COUNT, LDK_SCRIPT_NODE_U32_TO_FLOAT, LDK_SCRIPT_NODE_PRINT,
      LDK_SCRIPT_NODE_ARRAY_DESTROY, LDK_SCRIPT_NODE_ARRAY_IS_ALIVE,
      LDK_SCRIPT_NODE_BRANCH, LDK_SCRIPT_NODE_PRINT, LDK_SCRIPT_NODE_ARRAY_GET,
      LDK_SCRIPT_NODE_PRINT, LDK_SCRIPT_NODE_BRANCH, LDK_SCRIPT_NODE_PRINT,
  };
  for (u32 i = 0; i < sizeof(kinds) / sizeof(kinds[0]); ++i)
    s_array_test_node(graph, i + 1u, kinds[i], type);
  graph->variable_count = 1u;
  graph->variables[0] = (LDKScriptVariable){.id = 70u, .type = type, .name = "Numbers"};
  graph->nodes[2].variable_id = graph->nodes[3].variable_id = 70u;
  strcpy(graph->nodes[4].literals[1], "10");
  strcpy(graph->nodes[5].literals[1], "30");
  strcpy(graph->nodes[6].literals[1], "1");
  strcpy(graph->nodes[6].literals[2], "20");
  strcpy(graph->nodes[7].literals[1], "2");
  strcpy(graph->nodes[7].literals[2], "40");
  strcpy(graph->nodes[8].literals[1], "2");
  strcpy(graph->nodes[18].literals[1], "50");
  strcpy(graph->nodes[26].literals[0], "999"); /* Must not run: Alive is false. */
  strcpy(graph->nodes[30].literals[0], "999"); /* Must not run: Get failed. */
  s_array_test_exec(graph, 1, 2);
  s_array_test_exec(graph, 2, 3);
  s_array_test_exec(graph, 3, 5);
  for (u32 i = 5; i < 11; ++i) s_array_test_exec(graph, i, i + 1u);
  s_array_test_link(graph, 11, LDK_SCRIPT_PIN_EXEC_BODY, 12, LDK_SCRIPT_PIN_EXEC_IN);
  s_array_test_exec(graph, 12, 13);
  s_array_test_exec(graph, 13, 14);
  s_array_test_exec(graph, 11, 16);
  s_array_test_exec(graph, 16, 18);
  s_array_test_exec(graph, 18, 19);
  s_array_test_exec(graph, 19, 20);
  s_array_test_exec(graph, 20, 21);
  s_array_test_exec(graph, 21, 23);
  s_array_test_exec(graph, 23, 24);
  s_array_test_exec(graph, 24, 25);
  s_array_test_exec(graph, 25, 26);
  s_array_test_exec(graph, 26, 27);
  s_array_test_link(graph, 26, LDK_SCRIPT_PIN_EXEC_FALSE, 28, LDK_SCRIPT_PIN_EXEC_IN);
  s_array_test_exec(graph, 28, 29);
  s_array_test_exec(graph, 29, 30);
  s_array_test_exec(graph, 30, 31);
  s_array_test_link(graph, 2, LDK_SCRIPT_PIN_FLOAT_OUT, 3, LDK_SCRIPT_PIN_FLOAT_A);
  for (u32 i = 5; i <= graph->node_count; ++i)
    if (ldk_script_node_is_collection(graph->nodes[i - 1u].kind))
      s_array_test_link(graph, 4, LDK_SCRIPT_PIN_FLOAT_OUT, i, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 9, LDK_SCRIPT_PIN_FLOAT_OUT, 10, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 11, LDK_SCRIPT_PIN_FLOAT_OUT, 13, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 11, LDK_SCRIPT_PIN_ARRAY_AUX, 15, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 15, LDK_SCRIPT_PIN_FLOAT_OUT, 14, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 16, LDK_SCRIPT_PIN_FLOAT_OUT, 17, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 17, LDK_SCRIPT_PIN_FLOAT_OUT, 18, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 21, LDK_SCRIPT_PIN_FLOAT_OUT, 22, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 22, LDK_SCRIPT_PIN_FLOAT_OUT, 23, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 25, LDK_SCRIPT_PIN_FLOAT_OUT, 26, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 28, LDK_SCRIPT_PIN_FLOAT_OUT, 29, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 28, LDK_SCRIPT_PIN_ARRAY_AUX, 30, LDK_SCRIPT_PIN_FLOAT_A);
  LDKScriptResult result = {0};
  ASSERT_TRUE(ldk_script_validate(graph, &result));
  ASSERT_TRUE(ldk_script_save_file("ldk_collections_test.script", graph, &result));
  FILE *file = fopen("ldk_collections_test.script", "rb");
  ASSERT_TRUE(file != NULL);
  char text[32768];
  size_t size = fread(text, 1, sizeof(text) - 1u, file);
  fclose(file);
  remove("ldk_collections_test.script");
  text[size] = 0;
  ASSERT_TRUE(s_current_script_version(text));
  ASSERT_TRUE(ldk_script_from_tml(text, loaded, &result));
  ASSERT_EQ(loaded->variables[0].type, type);
  ScriptLoopPrints prints = {0};
  if (s_test_fixture_run(loaded))
  {
    ASSERT_TRUE(s_run_loop(loaded, &result, &prints));
    const float expected[] = {40, 10, 0, 20, 1, 40, 2, 0, 0, 0};
    ASSERT_EQ(prints.count, sizeof(expected) / sizeof(expected[0]));
    for (u32 i = 0; i < prints.count; ++i) ASSERT_TRUE(prints.values[i] == expected[i]);
  }
  /* Changing the element type of a connected array invalidates the graph. */
  loaded->nodes[4].variable_type = LDK_TYPE_COLLECTION_OF(LDK_FIELD_I32);
  ASSERT_FALSE(ldk_script_validate(loaded, &result));
  s_fixture_destroy(loaded);
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_dynamic_string_array(void)
{
  LDKScript *graph = s_fixture_create(), *loaded = s_fixture_create();
  ASSERT_TRUE(graph && loaded);
  LDKTypeRef type = LDK_TYPE_COLLECTION_OF(LDK_FIELD_STRING);
  s_array_test_node(graph, 1, LDK_SCRIPT_NODE_SCENE_START, 0);
  s_array_test_node(graph, 2, LDK_SCRIPT_NODE_ARRAY_CREATE, type);
  s_array_test_node(graph, 3, LDK_SCRIPT_NODE_ARRAY_ADD, type);
  s_array_test_node(graph, 4, LDK_SCRIPT_NODE_ARRAY_INSERT, type);
  s_array_test_node(graph, 5, LDK_SCRIPT_NODE_ARRAY_FOR_EACH, type);
  graph->node_count++;
  ASSERT_TRUE(s_native_node(&graph->nodes[5], 6, "ldk_script_string_length"));
  s_array_test_node(graph, 7, LDK_SCRIPT_NODE_U32_TO_FLOAT, 0);
  s_array_test_node(graph, 8, LDK_SCRIPT_NODE_PRINT, 0);
  s_array_test_node(graph, 9, LDK_SCRIPT_NODE_ARRAY_CLEAR, type);
  strcpy(graph->nodes[2].literals[1], "abcd");
  strcpy(graph->nodes[3].literals[2], "xy");
  for (u32 i = 1; i < 5; ++i) s_array_test_exec(graph, i, i + 1u);
  for (u32 i = 3; i <= 5; ++i)
    s_array_test_link(graph, 2, LDK_SCRIPT_PIN_FLOAT_OUT, i, LDK_SCRIPT_PIN_FLOAT_A);
  /* The first iteration frees the array strings before either Print. */
  s_array_test_link(graph, 2, LDK_SCRIPT_PIN_FLOAT_OUT, 9, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 5, LDK_SCRIPT_PIN_EXEC_BODY, 9, LDK_SCRIPT_PIN_EXEC_IN);
  s_array_test_exec(graph, 9, 8);
  s_array_test_link(graph, 5, LDK_SCRIPT_PIN_FLOAT_OUT, 6, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT);
  s_array_test_link(graph, 6, LDK_SCRIPT_PIN_FUNCTION_RESULT, 7, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 7, LDK_SCRIPT_PIN_FLOAT_OUT, 8, LDK_SCRIPT_PIN_FLOAT_A);
  LDKScriptResult result = {0};
  ASSERT_TRUE(ldk_script_validate(graph, &result));
  ASSERT_TRUE(ldk_script_save_file("ldk_string_array_test.script", graph, &result));
  FILE *file = fopen("ldk_string_array_test.script", "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1u, file);
  fclose(file);
  remove("ldk_string_array_test.script");
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, loaded, &result));
  ASSERT_TRUE(!strcmp(loaded->nodes[2].literals[1], "abcd"));
  ASSERT_TRUE(!strcmp(loaded->nodes[3].literals[2], "xy"));
  ScriptLoopPrints prints = {0};
  if (s_test_fixture_run(loaded))
  {
    ASSERT_TRUE(s_run_loop(loaded, &result, &prints));
    ASSERT_EQ(prints.count, 2u);
    ASSERT_TRUE(prints.values[0] == 2.0f && prints.values[1] == 4.0f);
  }
  s_fixture_destroy(loaded);
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_collection_types(void)
{
  LDKTypeRef type;
  ASSERT_TRUE(LDK_TYPE_COLLECTION_OF(LDK_FIELD_FLOAT) != LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT));
  for (u32 i = 0; i < ldk_script_collection_element_type_count(); ++i)
  {
    LDKTypeRef element = ldk_script_collection_element_type_get(i);
    LDKTypeRef collection = LDK_TYPE_COLLECTION_OF(element);
    LDKScriptNode node = {.kind = LDK_SCRIPT_NODE_ARRAY_CREATE, .variable_type = collection};
    ASSERT_TRUE(ldk_script_node_pin_type(&node, LDK_SCRIPT_PIN_FLOAT_OUT, true, &type));
    ASSERT_EQ(type, collection);
    node.kind = LDK_SCRIPT_NODE_ARRAY_INSERT;
    ASSERT_TRUE(ldk_script_node_pin_type(&node, LDK_SCRIPT_PIN_EXTRA_ARGUMENT, false, &type));
    ASSERT_EQ(type, element);
    node.kind = LDK_SCRIPT_NODE_ARRAY_GET;
    ASSERT_TRUE(ldk_script_node_pin_type(&node, LDK_SCRIPT_PIN_FLOAT_OUT, true, &type));
    ASSERT_EQ(type, element);
    ASSERT_TRUE(ldk_script_node_pin_type(&node, LDK_SCRIPT_PIN_ARRAY_AUX, true, &type));
    ASSERT_EQ(type, LDK_FIELD_BOOL);
  }
  ASSERT_EQ(ldk_script_collection_element_type_get(ldk_script_collection_element_type_count()), LDK_FIELD_VOID);
  LDKScriptNode invalid = {.kind = LDK_SCRIPT_NODE_ARRAY_CREATE,
      .variable_type = LDK_TYPE_COLLECTION_OF(LDK_FIELD_ARRAY)};
  ASSERT_FALSE(ldk_script_node_pin_type(&invalid, LDK_SCRIPT_PIN_FLOAT_OUT, true, &type));
  LDKScript graph = {0};
  LDKScriptResult result = {0};
  ASSERT_TRUE(ldk_script_from_tml("script:\n  version: 7\n  variables:\n  nodes:\n  links:\n", &graph, &result));
  ldk_script_clear(&graph);
  return 0;
}

static int test_script_collection_scope(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph != NULL);
  LDKTypeRef type = LDK_TYPE_COLLECTION_OF(LDK_FIELD_FLOAT);
  graph->variable_count = 1u;
  graph->variables[0] = (LDKScriptVariable){.id = 70u, .type = type, .name = "Values"};
  s_array_test_node(graph, 1, LDK_SCRIPT_NODE_SCENE_START, 0);
  s_array_test_node(graph, 2, LDK_SCRIPT_NODE_ARRAY_CREATE, type);
  s_array_test_node(graph, 3, LDK_SCRIPT_NODE_VARIABLE_SET, type);
  s_array_test_node(graph, 4, LDK_SCRIPT_NODE_VARIABLE_GET, type);
  graph->nodes[2].variable_id = graph->nodes[3].variable_id = 70u;
  const LDKFunctionMeta *meta = ldk_event_metadata_find("ldk_animation_event_integer");
  ASSERT_TRUE(meta && ldk_event_metadata_can_emit(meta));
  s_array_test_node(graph, 5, LDK_SCRIPT_NODE_ON_EVENT, 0);
  graph->nodes[4].signature = meta->signature;
  snprintf(graph->nodes[4].function, sizeof(graph->nodes[4].function), "%s", meta->name);
  s_array_test_node(graph, 6, LDK_SCRIPT_NODE_ARRAY_ADD, type);
  s_array_test_node(graph, 7, LDK_SCRIPT_NODE_ARRAY_FOR_EACH, type);
  s_array_test_node(graph, 8, LDK_SCRIPT_NODE_PRINT, 0);
  s_array_test_exec(graph, 1, 2);
  s_array_test_exec(graph, 2, 3);
  s_array_test_link(graph, 2, LDK_SCRIPT_PIN_FLOAT_OUT, 3, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_exec(graph, 5, 6);
  s_array_test_exec(graph, 6, 7);
  s_array_test_link(graph, 4, LDK_SCRIPT_PIN_FLOAT_OUT, 6, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 4, LDK_SCRIPT_PIN_FLOAT_OUT, 7, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 5, LDK_SCRIPT_PIN_EVENT_ARGUMENT + 1u, 6, LDK_SCRIPT_PIN_FLOAT_B);
  s_array_test_link(graph, 7, LDK_SCRIPT_PIN_EXEC_BODY, 8, LDK_SCRIPT_PIN_EXEC_IN);
  s_array_test_link(graph, 7, LDK_SCRIPT_PIN_FLOAT_OUT, 8, LDK_SCRIPT_PIN_FLOAT_A);
  LDKScriptResult result = {0};
  if (s_test_fixture_run(graph))
  {
    LDKScriptInstance *a = s_test_instance_create(graph, &result);
    LDKScriptInstance *b = s_test_instance_create(graph, &result);
    ASSERT_TRUE(a && b && a != b);
    ASSERT_TRUE(ldk_script_instance_start(a, &result));
    ASSERT_TRUE(ldk_script_instance_start(b, &result));
    XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
    XLogger saved = *logger;
    ScriptLoopPrints prints = {0};
    logger->outputs = XLOG_OUTPUT_NONE;
    logger->level = XLOG_LEVEL_INFO;
    logger->listener = s_loop_observe;
    logger->listener_user = &prints;
    LDKTypedEvent event = {.signature = meta->signature, .count = 3u};
    snprintf(event.name, sizeof(event.name), "%s", meta->name);
    event.args[0] = (LDKFunctionValue){.type = LDK_FIELD_ENTITY};
    event.args[1] = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = 0.25f};
    event.args[2] = (LDKFunctionValue){.type = LDK_FIELD_I32};
    bool ok = ldk_script_instance_event(a, &event, &result);
    event.args[1].f32 = 0.5f;
    ok = ok && ldk_script_instance_event(a, &event, &result);
    event.args[1].f32 = 1.0f;
    ok = ok && ldk_script_instance_event(b, &event, &result);
    s_test_instance_destroy(b);
    event.args[1].f32 = 0.75f;
    ok = ok && ldk_script_instance_event(a, &event, &result);
    *logger = saved;
    s_test_instance_destroy(a);
    s_fixture_destroy(graph);
    ASSERT_TRUE(ok);
    const float expected[] = {0.25f, 0.25f, 0.5f, 1.0f, 0.25f, 0.5f, 0.75f};
    ASSERT_EQ(prints.count, sizeof(expected) / sizeof(expected[0]));
    for (u32 i = 0; i < prints.count; ++i) ASSERT_TRUE(prints.values[i] == expected[i]);
  }
  else
    s_fixture_destroy(graph);
  return 0;
}

static bool s_timer_test_event_node(LDKScript *graph, u32 id, const char *name)
{
  const LDKFunctionMeta *meta = ldk_event_metadata_find(name);
  if (!meta) return false;
  LDKScriptNode *node = &graph->nodes[graph->node_count++];
  *node = (LDKScriptNode){.id = id, .kind = LDK_SCRIPT_NODE_ON_EVENT,
      .signature = meta->signature};
  snprintf(node->function, sizeof(node->function), "%s", meta->name);
  return true;
}

static bool s_timer_test_start_node(LDKScript *graph, u32 id,
    const char *seconds, bool repeat, const char *tag)
{
  LDKScriptNode *node = &graph->nodes[graph->node_count++];
  if (!s_native_node(node, id, "ldk_script_timer_start")) return false;
  snprintf(node->literals[0], sizeof(node->literals[0]), "%s", seconds);
  snprintf(node->literals[1], sizeof(node->literals[1]), "%s", repeat ? "true" : "false");
  snprintf(node->literals[2], sizeof(node->literals[2]), "%s", tag);
  return true;
}

static int test_script_ui_catalog(void)
{
  const LDKFunctionMeta *meta = ldk_event_metadata_find(LDK_EVENT_SCENE_UI_NAME);
  ASSERT_TRUE(meta && !ldk_event_metadata_can_emit(meta));
  ASSERT_EQ(meta->parameter_count, 1u);
  ASSERT_EQ(meta->parameters[0].type, LDK_FIELD_FLOAT);
  LDKScriptNode scope = {.kind = LDK_SCRIPT_NODE_UI_WINDOW};
  LDKTypeRef type;
  ASSERT_TRUE(ldk_script_node_pin_type(&scope, LDK_SCRIPT_PIN_FLOAT_A, false, &type));
  ASSERT_EQ(type, LDK_FIELD_STRING);
  ASSERT_TRUE(ldk_script_node_pin_type(&scope, LDK_SCRIPT_PIN_FLOAT_B, false, &type));
  ASSERT_EQ(type, LDK_FIELD_VEC4);
  ASSERT_TRUE(ldk_script_node_pin_type(&scope, LDK_SCRIPT_PIN_EXTRA_ARGUMENT, false, &type));
  ASSERT_EQ(type, LDK_FIELD_BOOL);
  ASSERT_TRUE(ldk_script_node_pin_type(&scope, LDK_SCRIPT_PIN_EXEC_BODY, true, &type));
  ASSERT_EQ(type, LDK_FIELD_VOID);
  scope.kind = LDK_SCRIPT_NODE_UI_COMBO;
  ASSERT_TRUE(ldk_script_node_pin_type(&scope, LDK_SCRIPT_PIN_FLOAT_A, false, &type));
  ASSERT_EQ(type, LDK_TYPE_COLLECTION_OF(LDK_FIELD_STRING));
  ASSERT_TRUE(ldk_script_node_pin_type(&scope, LDK_SCRIPT_PIN_FLOAT_OUT, true, &type));
  ASSERT_EQ(type, LDK_FIELD_U32);
  ASSERT_FALSE(ldk_script_node_pin_type(&scope, LDK_SCRIPT_PIN_EXEC_BODY, true, &type));
  meta = ldk_script_callable_find("ldk_script_ui_text_input");
  ASSERT_TRUE(meta && meta->invoke && !meta->pure);
  ASSERT_EQ(meta->return_type, LDK_FIELD_STRING);
  ASSERT_EQ(meta->output_count, 2u);
  ASSERT_EQ(meta->outputs[0].type, LDK_FIELD_BOOL);
  ASSERT_EQ(meta->outputs[1].type, LDK_FIELD_BOOL);
  meta = ldk_script_callable_find("ldk_script_ui_mouse_captured");
  ASSERT_TRUE(meta && meta->pure);
  ASSERT_FALSE(ldk_script_ui_button("outside"));
  return 0;
}

static bool s_ui_test_initialize(LDKUIContext *ui)
{
  LDKUIConfig config = {.frame_arena_size = 4096u, .initial_vertex_capacity = 128u,
      .initial_index_capacity = 128u, .initial_command_capacity = 16u,
      .initial_window_capacity = 16u, .initial_id_stack_capacity = 16u};
  return ldk_ui_initialize(ui, &config);
}

static void s_ui_test_begin(LDKUIContext *ui, LDKMouseState *mouse, LDKKeyboardState *keyboard)
{
  ldk_ui_begin_frame(ui, 0.016f, mouse, keyboard, NULL, (LDKUIRect){0,0,640,480});
}

static bool s_ui_test_balanced(LDKUIContext *ui)
{
  return !ui->current_window && !ui->current_layout && !ui->stable_next_item_id &&
      !x_array_ldk_ui_id_count(ui->id_stack) && !x_array_ldk_ui_layout_count(ui->layout_stack) &&
      !x_array_ldk_ui_window_stack_entry_count(ui->window_stack) &&
      !x_array_ldk_ui_area_stack_entry_count(ui->area_stack) &&
      !x_array_ldk_ui_scrollview_stack_entry_count(ui->scrollview_stack);
}

static void s_ui_test_window(LDKScript *graph, u32 id)
{
  s_array_test_node(graph, id, LDK_SCRIPT_NODE_UI_WINDOW, 0);
  LDKScriptNode *node = &graph->nodes[graph->node_count - 1u];
  snprintf(node->literals[0], sizeof(node->literals[0]), "HUD");
  snprintf(node->literals[1], sizeof(node->literals[1]), "10,20,300,200");
  snprintf(node->literals[2], sizeof(node->literals[2]), "true");
}

static int test_script_ui_scopes(void)
{
  LDKScript *graph = s_fixture_create(), *loaded = s_fixture_create();
  ASSERT_TRUE(graph && loaded);
  ASSERT_TRUE(s_timer_test_event_node(graph, 1, LDK_EVENT_SCENE_UI_NAME));
  s_ui_test_window(graph, 2);
  s_array_test_node(graph, 3, LDK_SCRIPT_NODE_UI_HORIZONTAL, 0);
  s_array_test_node(graph, 4, LDK_SCRIPT_NODE_UI_TEXT_COLOR, 0);
  strcpy(graph->nodes[3].literals[0], "16711935");
  ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], 5, "ldk_script_ui_progress"));
  strcpy(graph->nodes[4].literals[0], "0.5");
  s_array_test_node(graph, 6, LDK_SCRIPT_NODE_UI_VERTICAL, 0);
  ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], 7, "ldk_script_ui_button"));
  strcpy(graph->nodes[6].literals[0], "Click");
  s_array_test_node(graph, 8, LDK_SCRIPT_NODE_UI_PANEL, 0);
  strcpy(graph->nodes[7].literals[0], "Details");
  strcpy(graph->nodes[7].literals[1], "true");
  s_array_test_node(graph, 9, LDK_SCRIPT_NODE_UI_SCROLLVIEW, 0);
  ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], 10, "ldk_script_ui_progress"));
  strcpy(graph->nodes[9].literals[0], "0.75");
  s_array_test_exec(graph, 1, 2);
  s_array_test_link(graph, 2, LDK_SCRIPT_PIN_EXEC_BODY, 3, LDK_SCRIPT_PIN_EXEC_IN);
  s_array_test_link(graph, 3, LDK_SCRIPT_PIN_EXEC_BODY, 4, LDK_SCRIPT_PIN_EXEC_IN);
  s_array_test_link(graph, 4, LDK_SCRIPT_PIN_EXEC_BODY, 5, LDK_SCRIPT_PIN_EXEC_IN);
  s_array_test_exec(graph, 3, 6);
  s_array_test_link(graph, 6, LDK_SCRIPT_PIN_EXEC_BODY, 7, LDK_SCRIPT_PIN_EXEC_IN);
  s_array_test_exec(graph, 6, 8);
  s_array_test_link(graph, 8, LDK_SCRIPT_PIN_EXEC_BODY, 9, LDK_SCRIPT_PIN_EXEC_IN);
  s_array_test_link(graph, 9, LDK_SCRIPT_PIN_EXEC_BODY, 10, LDK_SCRIPT_PIN_EXEC_IN);
  LDKScriptResult result = {0};
  ASSERT_TRUE(ldk_script_save_file("ldk_ui_scope_test.script", graph, &result));
  FILE *file = fopen("ldk_ui_scope_test.script", "rb");
  ASSERT_TRUE(file != NULL);
  char text[32768];
  size_t size = fread(text, 1, sizeof(text)-1u, file);
  fclose(file);
  remove("ldk_ui_scope_test.script");
  text[size] = 0;
  ASSERT_TRUE(s_current_script_version(text));
  ASSERT_TRUE(ldk_script_from_tml(text, loaded, &result));
  ASSERT_TRUE(!strcmp(loaded->nodes[1].literals[0], "HUD"));
  if (s_test_fixture_run(loaded))
  {
    LDKScriptInstance *instance = s_test_instance_create(loaded, &result);
    ASSERT_TRUE(instance && ldk_script_instance_start(instance, &result));
    LDKUIContext ui = {0};
    ASSERT_TRUE(s_ui_test_initialize(&ui));
    LDKMouseState mouse = {0}; LDKKeyboardState keyboard = {0};
    rgba32 color = ui.theme.colors[LDK_UI_COLOR_TEXT];
    for (u32 frame = 0; frame < 3; ++frame)
    {
      s_ui_test_begin(&ui, &mouse, &keyboard);
      ASSERT_TRUE(ldk_script_instance_ui(instance, &ui, 0.016f, &result));
      ASSERT_TRUE(s_ui_test_balanced(&ui));
      ASSERT_EQ(ui.theme.colors[LDK_UI_COLOR_TEXT], color);
      ldk_ui_end_frame(&ui);
      ASSERT_TRUE(ldk_ui_get_render_data(&ui)->vertex_count > 0);
    }
    ldk_ui_terminate(&ui);
    s_test_instance_destroy(instance);
  }
  s_fixture_destroy(loaded);
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_ui_viewport_fit(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph);
  ASSERT_TRUE(s_timer_test_event_node(graph, 1, LDK_EVENT_SCENE_UI_NAME));
  s_ui_test_window(graph, 2);
  s_ui_test_window(graph, 3);
  strcpy(graph->nodes[2].literals[0], "Lower");
  strcpy(graph->nodes[2].literals[1], "20,300,400,220");
  s_array_test_exec(graph, 1, 2);
  s_array_test_exec(graph, 2, 3);
  LDKScriptResult result = {0};
  if (s_test_fixture_run(graph))
  {
    LDKScriptInstance *instance = s_test_instance_create(graph, &result);
    ASSERT_TRUE(instance && ldk_script_instance_start(instance, &result));
    LDKUIContext ui = {0};
    LDKScriptUICanvas canvas = {0};
    ASSERT_TRUE(s_ui_test_initialize(&ui));
    LDKKeyboardState keyboard = {0};
    const LDKUIRect viewports[] = {{0,0,640,480},{0,0,240,160},{0,0,800,600}};
    for (u32 frame = 0; frame < 3; ++frame)
    {
      LDKUIRect viewport = viewports[frame];
      LDKMouseState mouse = {0};
      mouse.cursor.x = 20;
      mouse.cursor.y = 40;
      ldki_script_ui_canvas_begin(&canvas, &ui, 0.016f, &mouse, &keyboard, NULL, viewport);
      ASSERT_TRUE(ldk_script_instance_ui(instance, &ui, 0.016f, &result));
      ASSERT_TRUE(s_ui_test_balanced(&ui));
      const float scale = frame == 1 ? 3.25f : 1.0f;
      ASSERT_TRUE(ui.viewport.w == viewport.w * scale);
      ASSERT_TRUE(ui.viewport.h == viewport.h * scale);
      ASSERT_TRUE(canvas.physical_viewport.w == viewport.w);
      ASSERT_TRUE(canvas.physical_viewport.h == viewport.h);
      ASSERT_TRUE(mouse.cursor.x == (i32)(20 * scale));
      ASSERT_TRUE(mouse.cursor.y == (i32)(40 * scale));
      u32 seen = 0;
      for (u32 i = 0; i < x_array_ldk_ui_window_count(ui.windows); ++i)
      {
        const LDKUIWindow *window = x_array_ldk_ui_window_get(ui.windows,i);
        if (window->last_frame_seen != ui.frame_index) continue;
        LDKUIRect r = window->rect;
        if (!strcmp(window->title,"Lower"))
        {
          ASSERT_TRUE(r.x == 20 && r.y == 300 && r.w == 400 && r.h == 220);
          seen |= 1u;
        }
        else if (!strcmp(window->title,"HUD"))
        {
          ASSERT_TRUE(r.x == 10 && r.y == 20 && r.w == 300 && r.h == 200);
          seen |= 2u;
        }
        /* The fixture context is not the engine game context. Feed its
         * authored rectangles into the same private canvas explicitly. */
        ASSERT_TRUE(ldki_script_ui_canvas_add_window(&canvas, &r));
        if (frame != 0)
          ASSERT_TRUE(r.x+r.w <= ui.viewport.w && r.y+r.h <= ui.viewport.h);
      }
      ASSERT_EQ(seen,3u);
      ASSERT_TRUE(canvas.bounds.w == 420 && canvas.bounds.h == 520);
      ldk_ui_end_frame(&ui);
    }
    ldk_ui_terminate(&ui);
    s_test_instance_destroy(instance);
  }
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_ui_error_cleanup(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph);
  ASSERT_TRUE(s_timer_test_event_node(graph, 1, LDK_EVENT_SCENE_UI_NAME));
  s_ui_test_window(graph, 2);
  s_array_test_node(graph, 3, LDK_SCRIPT_NODE_UI_VERTICAL, 0);
  s_ui_test_window(graph, 4); /* Nested window is rejected. */
  ASSERT_TRUE(s_timer_test_event_node(graph, 5, LDK_EVENT_SCENE_UPDATE_NAME));
  ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], 6, "ldk_script_ui_button"));
  s_array_test_exec(graph, 1, 2);
  s_array_test_link(graph, 2, LDK_SCRIPT_PIN_EXEC_BODY, 3, LDK_SCRIPT_PIN_EXEC_IN);
  s_array_test_link(graph, 3, LDK_SCRIPT_PIN_EXEC_BODY, 4, LDK_SCRIPT_PIN_EXEC_IN);
  s_array_test_exec(graph, 5, 6);
  LDKScriptResult result = {0};
  if (s_test_fixture_run(graph))
  {
    LDKScriptInstance *instance = s_test_instance_create(graph, &result);
    ASSERT_TRUE(instance && ldk_script_instance_start(instance, &result));
    LDKUIContext ui = {0};
    ASSERT_TRUE(s_ui_test_initialize(&ui));
    LDKMouseState mouse = {0}; LDKKeyboardState keyboard = {0};
    s_ui_test_begin(&ui, &mouse, &keyboard);
    ASSERT_FALSE(ldk_script_instance_ui(instance, &ui, 0.016f, &result));
    ASSERT_TRUE(strstr(result.error, "nested UI windows") != NULL);
    ASSERT_TRUE(s_ui_test_balanced(&ui));
    ldk_ui_end_frame(&ui);
    ASSERT_FALSE(ldk_script_instance_update(instance, 0.016f, &result));
    ASSERT_TRUE(strstr(result.error, "require Scene.UI") != NULL);
    ldk_ui_terminate(&ui);
    s_test_instance_destroy(instance);
  }
  s_fixture_destroy(graph);
  return 0;
}

static int test_script_ui_stable_ids(void)
{
  LDKUIContext ui = {0};
  ASSERT_TRUE(s_ui_test_initialize(&ui));
  LDKMouseState mouse = {0}; LDKKeyboardState keyboard = {0};
  LDKUIId expected = 0;
  for (u32 frame = 0; frame < 2; ++frame)
  {
    s_ui_test_begin(&ui, &mouse, &keyboard);
    ldk_ui_begin_window_fixed(&ui, "Test", (LDKUIRect){0,0,320,240}, LDK_UI_WINDOW_NONE);
    if (frame) ldk_ui_label(&ui, "Conditional item");
    ldk_ui_push_id_u32(&ui, 42);
    ui.stable_next_item_id = true;
    (void)ldk_ui_button(&ui, "Button");
    if (!frame) expected = ui.last_id;
    else ASSERT_EQ(ui.last_id, expected);
    ldk_ui_pop_id(&ui);
    ldk_ui_end_window(&ui);
    ASSERT_TRUE(s_ui_test_balanced(&ui));
    ldk_ui_end_frame(&ui);
  }
  ldk_ui_terminate(&ui);
  return 0;
}

static int test_script_timer_catalog(void)
{
  const char *names[] = {"ldk_script_timer_start", "ldk_script_timer_cancel",
      "ldk_script_timer_pause", "ldk_script_timer_resume", "ldk_script_timer_is_alive",
      "ldk_script_timer_is_paused", "ldk_script_timer_remaining"};
  for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
  {
    const LDKFunctionMeta *meta = ldk_script_callable_find(names[i]);
    ASSERT_TRUE(meta && meta->invoke && !meta->event);
    ASSERT_EQ(meta->pure, i >= 4u);
  }
  const LDKFunctionMeta *elapsed = ldk_event_metadata_find(LDK_EVENT_TIMER_ELAPSED_NAME);
  ASSERT_TRUE(elapsed && !ldk_event_metadata_can_emit(elapsed));
  ASSERT_EQ(elapsed->parameter_count, 2u);
  ASSERT_EQ(elapsed->parameters[0].type, LDK_FIELD_U64);
  ASSERT_EQ(elapsed->parameters[1].type, LDK_FIELD_STRING);
  LDKFunctionValue args[] = {{.type = LDK_FIELD_U64, .uint64 = 1u},
      {.type = LDK_FIELD_STRING, .string = "fake"}};
  LDKEventQueue queue;
  ASSERT_TRUE(ldk_event_queue_initialize(&queue));
  ASSERT_FALSE(ldk_event_queue_push_typed(&queue, elapsed->name, elapsed->signature, args, 2u));
  ASSERT_EQ(ldk_event_queue_count(&queue), 0u);
  ldk_event_queue_terminate(&queue);
  ASSERT_EQ(ldk_script_timer_start(1.0f, true, "outside"), 0u);
  ASSERT_FALSE(ldk_script_timer_cancel(1u));
  ASSERT_FALSE(ldk_script_timer_pause(1u));
  ASSERT_FALSE(ldk_script_timer_resume(1u));
  ASSERT_FALSE(ldk_script_timer_is_alive(1u));
  ASSERT_FALSE(ldk_script_timer_is_paused(1u));
  ASSERT_TRUE(ldk_script_timer_remaining(1u) == 0.0f);
  return 0;
}

static int test_script_long_string_results(void)
{
  char text[8193];
  memset(text, 'x', sizeof(text) - 1u);
  text[sizeof(text) - 1u] = 0;
  LDKFunctionValue args[] = {
      {.type = LDK_FIELD_STRING, .string = text},
      {.type = LDK_FIELD_STRING, .string = "end"},
  };
  LDKFunctionValue result;
  const LDKFunctionMeta *concat = ldk_function_metadata_find("ldk_script_string_concat");
  ASSERT_TRUE(ldk_function_invoke(concat, args, 2u, &result));
  const char *first = result.string;
  ASSERT_EQ(strlen(first), 8195u);
  const char *second = ldk_script_string_format("{0}{{{1}}}", first, text, "");
  const char *upper = ldk_script_string_upper(second);
  ASSERT_TRUE(!strcmp(first + 8192, "end"));
  ASSERT_TRUE(!strcmp(ldk_script_string_substring(second, 8192u, 5u), "end{x"));
  ASSERT_TRUE(!strcmp(ldk_script_string_substring(upper, 8192u, 5u), "END{X"));
  ASSERT_EQ(ldk_script_string_length(second), 16389u);
  ASSERT_TRUE(!strcmp(ldk_script_string_substring(first, UINT32_MAX, 5u), ""));
  ldk_script_strings_clear();
  return 0;
}

static bool s_observe_text_event(const LDKEvent *event, void *user)
{
  const LDKTypedEvent *payload = ldk_event_typed_get(event);
  bool *received = user;
  *received = payload && payload->count == 2u &&
      payload->args[0].string && payload->args[1].string &&
      strlen(payload->args[0].string) == 8192u &&
      strspn(payload->args[0].string, "a") == 8192u &&
      !strcmp(payload->args[1].string, "tail");
  return false;
}

static int test_script_string_event_ownership(void)
{
  LDKEventQueue queue;
  bool received = false;
  ASSERT_TRUE(ldk_event_queue_initialize(&queue));
  ASSERT_TRUE(ldk_event_handler_try_add(&queue, s_observe_text_event,
      LDK_EVENT_TYPE_CUSTOM, &received));
  char *source = malloc(8193u);
  ASSERT_TRUE(source != NULL);
  memset(source, 'a', 8192u);
  source[8192] = 0;
  LDKFunctionValue args[] = {
      {.type = LDK_FIELD_STRING, .string = source},
      {.type = LDK_FIELD_STRING, .string = NULL},
  };
  ASSERT_FALSE(ldk_event_queue_push_typed(&queue, "text", 1u, args, 2u));
  args[1].string = ldk_script_string_concat("ta", "il");
  ASSERT_TRUE(ldk_event_queue_push_typed(&queue, "text", 1u, args, 2u));
  free(source);
  ldk_script_strings_clear();
  ldk_event_queue_broadcast_typed(&queue, true);
  ldk_event_queue_terminate(&queue);
  ASSERT_TRUE(received);
  return 0;
}

static int test_script_persistent_strings(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph);
  graph->variable_count = 2;
  graph->variables[0] = (LDKScriptVariable){.id = 70u, .type = LDK_FIELD_STRING, .name = "A"};
  graph->variables[1] = (LDKScriptVariable){.id = 71u, .type = LDK_FIELD_STRING, .name = "B"};
  ASSERT_TRUE(s_timer_test_event_node(graph, 1, LDK_EVENT_SCENE_START_NAME));
  ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], 2, "ldk_script_string_replace"));
  memset(graph->nodes[1].literals[0], 'a', 128u);
  strcpy(graph->nodes[1].literals[1], "a");
  memset(graph->nodes[1].literals[2], 'b', 64u);
  /* A = 8192 bytes, B = A, A = "short". Retain B through two updates. */
  s_array_test_node(graph, 3, LDK_SCRIPT_NODE_VARIABLE_SET, LDK_FIELD_STRING);
  s_array_test_node(graph, 4, LDK_SCRIPT_NODE_VARIABLE_GET, LDK_FIELD_STRING);
  s_array_test_node(graph, 5, LDK_SCRIPT_NODE_VARIABLE_SET, LDK_FIELD_STRING);
  s_array_test_node(graph, 6, LDK_SCRIPT_NODE_VARIABLE_SET, LDK_FIELD_STRING);
  s_array_test_node(graph, 7, LDK_SCRIPT_NODE_VARIABLE_GET, LDK_FIELD_STRING);
  graph->nodes[2].variable_id = graph->nodes[3].variable_id = graph->nodes[5].variable_id = 70u;
  graph->nodes[4].variable_id = graph->nodes[6].variable_id = 71u;
  strcpy(graph->nodes[5].literals[0], "short");
  ASSERT_TRUE(s_timer_test_start_node(graph, 8, "0.5", true, ""));
  s_array_test_exec(graph, 1, 3);
  s_array_test_exec(graph, 3, 5);
  s_array_test_exec(graph, 5, 6);
  s_array_test_exec(graph, 6, 8);
  s_array_test_link(graph, 2, LDK_SCRIPT_PIN_FUNCTION_RESULT, 3, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 4, LDK_SCRIPT_PIN_FLOAT_OUT, 5, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 7, LDK_SCRIPT_PIN_FLOAT_OUT, 8, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + 2u);

  /* Cancel the timer before reading its tag. */
  ASSERT_TRUE(s_timer_test_event_node(graph, 9, LDK_EVENT_TIMER_ELAPSED_NAME));
  ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], 10, "ldk_script_timer_cancel"));
  s_array_test_exec(graph, 9, 10);
  s_array_test_link(graph, 9, LDK_SCRIPT_PIN_EVENT_ARGUMENT, 10, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT);
  ASSERT_TRUE(s_timer_test_event_node(graph, 11, LDK_EVENT_SCENE_UPDATE_NAME));
  for (u32 i = 0; i < 2; ++i)
  {
    u32 id = 12u + 3u * i;
    ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], id, "ldk_script_string_length"));
    s_array_test_node(graph, id + 1u, LDK_SCRIPT_NODE_U32_TO_FLOAT, 0);
    s_array_test_node(graph, id + 2u, LDK_SCRIPT_NODE_PRINT, 0);
    s_array_test_exec(graph, 10u + i, id + 2u);
    s_array_test_link(graph, i ? 7 : 9, i ? LDK_SCRIPT_PIN_FLOAT_OUT :
        LDK_SCRIPT_PIN_EVENT_ARGUMENT + 1u, id, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT);
    s_array_test_link(graph, id, LDK_SCRIPT_PIN_FUNCTION_RESULT, id + 1u, LDK_SCRIPT_PIN_FLOAT_A);
    s_array_test_link(graph, id + 1u, LDK_SCRIPT_PIN_FLOAT_OUT, id + 2u, LDK_SCRIPT_PIN_FLOAT_A);
  }
  LDKScriptResult result = {0};
  if (s_test_fixture_run(graph))
  {
    LDKScriptInstance *instance = s_test_instance_create(graph, &result);
    s_fixture_destroy(graph);
    ASSERT_TRUE(instance && ldk_script_instance_start(instance, &result));
    XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
    XLogger saved = *logger;
    ScriptLoopPrints prints = {0};
    logger->outputs = XLOG_OUTPUT_NONE;
    logger->level = XLOG_LEVEL_INFO;
    logger->listener = s_loop_observe;
    logger->listener_user = &prints;
    bool ok = ldk_script_instance_update(instance, 0.5f, &result) &&
        ldk_script_instance_update(instance, 0.5f, &result);
    *logger = saved;
    s_test_instance_destroy(instance);
    ASSERT_TRUE(ok);
    ASSERT_EQ(prints.count, 3u);
    for (u32 i = 0; i < prints.count; ++i)
      ASSERT_TRUE(prints.values[i] == 8192.0f);
  }
  else
    s_fixture_destroy(graph);
  return 0;
}

static int test_script_timer_dispatch(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph);
  ASSERT_TRUE(s_timer_test_event_node(graph, 1, LDK_EVENT_SCENE_START_NAME));
  ASSERT_TRUE(s_timer_test_start_node(graph, 2, "0.25", false, "1"));
  ASSERT_TRUE(s_timer_test_start_node(graph, 3, "0.5", false, "2"));
  ASSERT_TRUE(s_timer_test_start_node(graph, 4, "0.5", true, "3"));
  ASSERT_TRUE(s_timer_test_event_node(graph, 5, LDK_EVENT_TIMER_ELAPSED_NAME));
  ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], 6, "ldk_script_string_to_float"));
  s_array_test_node(graph, 7, LDK_SCRIPT_NODE_PRINT, 0);
  for (u32 i = 1; i < 4; ++i) s_array_test_exec(graph, i, i + 1u);
  s_array_test_exec(graph, 5, 7);
  s_array_test_link(graph, 5, LDK_SCRIPT_PIN_EVENT_ARGUMENT + 1u, 6, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT);
  s_array_test_link(graph, 6, LDK_SCRIPT_PIN_FUNCTION_RESULT + 1u, 7, LDK_SCRIPT_PIN_FLOAT_A);
  LDKScriptResult result = {0};
  ASSERT_TRUE(ldk_script_validate(graph, &result));
  const char *path = "ldk_script_timers_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, graph, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1u, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  LDKScript loaded = {0};
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  if (s_test_fixture_run(&loaded))
  {
    LDKScriptInstance *a = s_test_instance_create(&loaded, &result);
    LDKScriptInstance *b = s_test_instance_create(&loaded, &result);
    ASSERT_TRUE(a && b);
    ASSERT_TRUE(ldk_script_instance_start(a, &result));
    ASSERT_TRUE(ldk_script_instance_start(b, &result));
    const LDKFunctionMeta *elapsed = ldk_event_metadata_find(LDK_EVENT_TIMER_ELAPSED_NAME);
    LDKTypedEvent forged = {.signature = elapsed->signature, .count = 2u};
    snprintf(forged.name, sizeof(forged.name), "%s", elapsed->name);
    forged.args[0].type = LDK_FIELD_U64;
    forged.args[1].type = LDK_FIELD_STRING;
    ASSERT_FALSE(ldk_script_instance_event(a, &forged, &result));
    ASSERT_FALSE(ldk_script_instance_update(a, NAN, &result));
    ASSERT_FALSE(ldk_script_instance_update(a, -1.0f, &result));
    XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
    XLogger saved = *logger;
    ScriptLoopPrints prints = {0};
    logger->outputs = XLOG_OUTPUT_NONE;
    logger->level = XLOG_LEVEL_INFO;
    logger->listener = s_loop_observe;
    logger->listener_user = &prints;
    bool ok = ldk_script_instance_update(a, 0.125f, &result);
    ok = ok && prints.count == 0u;
    ok = ok && ldk_script_instance_update(a, 0.125f, &result);
    ok = ok && ldk_script_instance_update(a, 0.25f, &result);
    ok = ok && ldk_script_instance_update(a, 1.25f, &result); /* coalesce missed periods */
    ok = ok && ldk_script_instance_update(a, 0.0f, &result);
    ok = ok && ldk_script_instance_update(a, 0.25f, &result); /* retain phase */
    ok = ok && ldk_script_instance_update(b, 0.25f, &result);
    s_test_instance_destroy(a);
    ok = ok && ldk_script_instance_update(b, 0.25f, &result);
    *logger = saved;
    s_test_instance_destroy(b);
    ldk_script_clear(&loaded);
    s_fixture_destroy(graph);
    ASSERT_TRUE(ok);
    const float expected[] = {1, 2, 3, 3, 3, 1, 2, 3};
    ASSERT_EQ(prints.count, sizeof(expected) / sizeof(expected[0]));
    for (u32 i = 0; i < prints.count; ++i) ASSERT_TRUE(prints.values[i] == expected[i]);
  }
  else
  {
    ldk_script_clear(&loaded);
    s_fixture_destroy(graph);
  }
  return 0;
}

static int test_script_timer_control(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph);
  graph->variable_count = 1u;
  graph->variables[0] = (LDKScriptVariable){.id = 70u, .type = LDK_FIELD_U64, .name = "Timer"};
  ASSERT_TRUE(s_timer_test_event_node(graph, 1, LDK_EVENT_SCENE_START_NAME));
  ASSERT_TRUE(s_timer_test_start_node(graph, 2, "0.5", true, "repeat"));
  s_array_test_node(graph, 3, LDK_SCRIPT_NODE_VARIABLE_SET, LDK_FIELD_U64);
  graph->nodes[2].variable_id = 70u;
  ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], 4, "ldk_script_timer_pause"));
  s_array_test_node(graph, 5, LDK_SCRIPT_NODE_VARIABLE_GET, LDK_FIELD_U64);
  graph->nodes[4].variable_id = 70u;
  ASSERT_TRUE(s_timer_test_event_node(graph, 6, "ldk_animation_event_integer"));
  ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], 7, "ldk_script_timer_resume"));
  ASSERT_TRUE(s_timer_test_event_node(graph, 8, LDK_EVENT_TIMER_ELAPSED_NAME));
  ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], 9, "ldk_script_timer_cancel"));
  s_array_test_node(graph, 10, LDK_SCRIPT_NODE_BRANCH, 0);
  s_array_test_node(graph, 11, LDK_SCRIPT_NODE_PRINT, 0);
  strcpy(graph->nodes[10].literals[0], "1");
  s_array_test_node(graph, 12, LDK_SCRIPT_NODE_PRINT, 0);
  strcpy(graph->nodes[11].literals[0], "999");
  ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], 13, "ldk_script_timer_is_paused"));
  ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], 14, "ldk_script_timer_remaining"));
  s_array_test_node(graph, 15, LDK_SCRIPT_NODE_PRINT, 0);
  s_array_test_node(graph, 16, LDK_SCRIPT_NODE_BRANCH, 0);
  s_array_test_node(graph, 17, LDK_SCRIPT_NODE_PRINT, 0);
  strcpy(graph->nodes[16].literals[0], "999");
  for (u32 i = 1; i < 4; ++i) s_array_test_exec(graph, i, i + 1u);
  s_array_test_link(graph, 2, LDK_SCRIPT_PIN_FUNCTION_RESULT, 3, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_link(graph, 5, LDK_SCRIPT_PIN_FLOAT_OUT, 4, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT);
  s_array_test_exec(graph, 6, 16);
  s_array_test_link(graph, 5, LDK_SCRIPT_PIN_FLOAT_OUT, 13, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT);
  s_array_test_link(graph, 5, LDK_SCRIPT_PIN_FLOAT_OUT, 14, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT);
  s_array_test_link(graph, 13, LDK_SCRIPT_PIN_FUNCTION_RESULT, 16, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_exec(graph, 16, 15);
  s_array_test_link(graph, 16, LDK_SCRIPT_PIN_EXEC_FALSE, 17, LDK_SCRIPT_PIN_EXEC_IN);
  s_array_test_link(graph, 14, LDK_SCRIPT_PIN_FUNCTION_RESULT, 15, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_exec(graph, 15, 7);
  s_array_test_link(graph, 5, LDK_SCRIPT_PIN_FLOAT_OUT, 7, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT);
  s_array_test_exec(graph, 8, 9);
  s_array_test_link(graph, 8, LDK_SCRIPT_PIN_EVENT_ARGUMENT, 9, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT);
  s_array_test_exec(graph, 9, 10);
  s_array_test_link(graph, 9, LDK_SCRIPT_PIN_FUNCTION_RESULT, 10, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_exec(graph, 10, 11);
  s_array_test_link(graph, 10, LDK_SCRIPT_PIN_EXEC_FALSE, 12, LDK_SCRIPT_PIN_EXEC_IN);
  LDKScriptResult result = {0};
  if (s_test_fixture_run(graph))
  {
    LDKScriptInstance *instance = s_test_instance_create(graph, &result);
    ASSERT_TRUE(instance);
    ASSERT_TRUE(ldk_script_instance_start(instance, &result));
    XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
    XLogger saved = *logger;
    ScriptLoopPrints prints = {0};
    logger->outputs = XLOG_OUTPUT_NONE;
    logger->level = XLOG_LEVEL_INFO;
    logger->listener = s_loop_observe;
    logger->listener_user = &prints;
    bool ok = ldk_script_instance_update(instance, 10.0f, &result);
    ok = ok && prints.count == 0u;
    const LDKFunctionMeta *meta = ldk_event_metadata_find("ldk_animation_event_integer");
    LDKTypedEvent event = {.signature = meta->signature, .count = 3u};
    snprintf(event.name, sizeof(event.name), "%s", meta->name);
    event.args[0].type = LDK_FIELD_ENTITY;
    event.args[1].type = LDK_FIELD_FLOAT;
    event.args[2].type = LDK_FIELD_I32;
    ok = ok && ldk_script_instance_event(instance, &event, &result);
    ok = ok && ldk_script_instance_update(instance, 0.25f, &result);
    ok = ok && prints.count == 1u;
    ok = ok && ldk_script_instance_update(instance, 0.25f, &result);
    ok = ok && ldk_script_instance_update(instance, 10.0f, &result);
    *logger = saved;
    s_test_instance_destroy(instance);
    s_fixture_destroy(graph);
    ASSERT_TRUE(ok);
    ASSERT_EQ(prints.count, 2u);
    ASSERT_TRUE(prints.values[0] == 0.5f && prints.values[1] == 1.0f);
  }
  else
    s_fixture_destroy(graph);
  return 0;
}

static int test_script_timer_reschedule(void)
{
  LDKScript *graph = s_fixture_create();
  ASSERT_TRUE(graph);
  ASSERT_TRUE(s_timer_test_event_node(graph, 1, LDK_EVENT_SCENE_START_NAME));
  ASSERT_TRUE(s_timer_test_start_node(graph, 2, "0", false, "invalid"));
  ASSERT_TRUE(s_timer_test_start_node(graph, 3, "0.25", false, "first"));
  ASSERT_TRUE(s_timer_test_event_node(graph, 4, LDK_EVENT_TIMER_ELAPSED_NAME));
  ASSERT_TRUE(s_native_node(&graph->nodes[graph->node_count++], 5, "ldk_script_timer_is_alive"));
  s_array_test_node(graph, 6, LDK_SCRIPT_NODE_BRANCH, 0);
  s_array_test_node(graph, 7, LDK_SCRIPT_NODE_PRINT, 0);
  strcpy(graph->nodes[6].literals[0], "999");
  ASSERT_TRUE(s_timer_test_start_node(graph, 8, "0.125", false, "next"));
  s_array_test_node(graph, 9, LDK_SCRIPT_NODE_PRINT, 0);
  strcpy(graph->nodes[8].literals[0], "1");
  s_array_test_exec(graph, 1, 2);
  s_array_test_exec(graph, 2, 3);
  s_array_test_exec(graph, 4, 6);
  s_array_test_link(graph, 4, LDK_SCRIPT_PIN_EVENT_ARGUMENT, 5, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT);
  s_array_test_link(graph, 5, LDK_SCRIPT_PIN_FUNCTION_RESULT, 6, LDK_SCRIPT_PIN_FLOAT_A);
  s_array_test_exec(graph, 6, 7);
  s_array_test_link(graph, 6, LDK_SCRIPT_PIN_EXEC_FALSE, 8, LDK_SCRIPT_PIN_EXEC_IN);
  s_array_test_exec(graph, 8, 9);
  LDKScriptResult result = {0};
  if (s_test_fixture_run(graph))
  {
    LDKScriptInstance *instance = s_test_instance_create(graph, &result);
    ASSERT_TRUE(instance);
    ASSERT_TRUE(ldk_script_instance_start(instance, &result));
    XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
    XLogger saved = *logger;
    ScriptLoopPrints prints = {0};
    logger->outputs = XLOG_OUTPUT_NONE;
    logger->level = XLOG_LEVEL_INFO;
    logger->listener = s_loop_observe;
    logger->listener_user = &prints;
    bool ok = ldk_script_instance_update(instance, 1.0f, &result);
    ok = ok && prints.count == 1u;
    ok = ok && ldk_script_instance_update(instance, 0.0f, &result);
    ok = ok && prints.count == 1u;
    ok = ok && ldk_script_instance_update(instance, 0.125f, &result);
    ok = ok && prints.count == 2u;
    ok = ok && ldk_script_instance_update(instance, 0.125f, &result);
    *logger = saved;
    s_test_instance_destroy(instance);
    s_fixture_destroy(graph);
    ASSERT_TRUE(ok);
    ASSERT_EQ(prints.count, 3u);
    for (u32 i = 0; i < prints.count; ++i) ASSERT_TRUE(prints.values[i] == 1.0f);
  }
  else
    s_fixture_destroy(graph);
  return 0;
}

static int test_scene_environment_properties(void)
{
  LDKSceneProperties saved = *ldk_scene_properties_get();
  LDKSceneProperties properties;
  ldk_scene_properties_defaults(&properties);
  ASSERT_EQ(properties.environment_map.length, 0u);
  ASSERT_TRUE(properties.environment_intensity == 1.0f);
  ASSERT_TRUE(ldk_asset_path_set(&properties.environment_map,
      "asset/skybox/test.skybox"));
  properties.environment_intensity = 0.75f;
  ASSERT_TRUE(ldk_scene_properties_set(&properties));
  ASSERT_TRUE(!strcmp(ldk_scene_properties_get()->environment_map.buf,
      "asset/skybox/test.skybox"));
  ASSERT_TRUE(ldk_scene_properties_get()->environment_intensity == 0.75f);
  properties.environment_intensity = -1.0f;
  ASSERT_FALSE(ldk_scene_properties_set(&properties));
  ASSERT_TRUE(ldk_scene_properties_get()->environment_intensity == 0.75f);
  properties.environment_intensity = 0.0f;
  ASSERT_TRUE(ldk_scene_properties_set(&properties));
  ASSERT_TRUE(ldk_asset_path_set(&properties.environment_map,
      "guid:893154950fb043dfaa01290b8d6d6448"));
  ASSERT_TRUE(ldk_scene_properties_set(&properties));
  ASSERT_TRUE(!strcmp(ldk_scene_properties_get()->environment_map.buf,
      properties.environment_map.buf));
  properties.environment_map.length = LDK_ASSET_PATH_MAX_LENGTH + 1u;
  ASSERT_FALSE(ldk_scene_properties_set(&properties));
  ldk_scene_properties_defaults(&properties);
  ASSERT_TRUE(ldk_scene_properties_set(&properties));
  ASSERT_EQ(ldk_scene_properties_get()->environment_map.length, 0u);
  ASSERT_TRUE(ldk_scene_properties_set(&saved));
  return 0;
}

static int test_script_scene_associations(void)
{
  LDKSceneProperties saved = *ldk_scene_properties_get();
  LDKSceneProperties properties;
  ldk_scene_properties_defaults(&properties);
  ASSERT_EQ(properties.script_count, 0u);
  properties.script_count = 2u;
  ASSERT_TRUE(ldk_asset_path_set(&properties.scripts[0], "asset/script/a.script"));
  ASSERT_TRUE(ldk_asset_path_set(&properties.scripts[1], "asset/script/b.script"));
  ASSERT_TRUE(ldk_scene_properties_set(&properties));
  ASSERT_EQ(ldk_scene_properties_get()->script_count, 2u);
  properties.scripts[1] = properties.scripts[0];
  ASSERT_FALSE(ldk_scene_properties_set(&properties));
  ASSERT_TRUE(!strcmp(ldk_scene_properties_get()->scripts[1].buf, "asset/script/b.script"));
  properties.script_count = LDK_SCENE_SCRIPT_CAPACITY + 1u;
  ASSERT_FALSE(ldk_scene_properties_set(&properties));
  properties.script_count = 1u;
  memset(properties.scripts[0].buf, 'x', sizeof(properties.scripts[0].buf));
  ASSERT_FALSE(ldk_scene_properties_set(&properties));
  ASSERT_EQ(ldk_scene_properties_get()->script_count, 2u);
  ldk_scene_properties_defaults(&properties);
  ASSERT_TRUE(ldk_scene_properties_set(&properties));
  ASSERT_EQ(ldk_scene_properties_get()->script_count, 0u);
  ASSERT_TRUE(ldk_scene_properties_set(&saved));
  return 0;
}

static int test_script_scene_variable_overrides(void)
{
  LDKSceneProperties saved = *ldk_scene_properties_get();
  LDKSceneProperties properties;
  ldk_scene_properties_defaults(&properties);
  properties.script_count = 2;
  ASSERT_TRUE(ldk_asset_path_set(&properties.scripts[0], "asset/script/a.script"));
  ASSERT_TRUE(ldk_asset_path_set(&properties.scripts[1], "asset/script/b.script"));
  ASSERT_TRUE(ldk_scene_properties_set(&properties));
  LDKSceneScriptValue a = {.script_index = 0, .variable_id = 7, .type = LDK_FIELD_FLOAT,
      .value = "4.5"};
  LDKSceneScriptValue b = {.script_index = 1, .variable_id = 7, .type = LDK_FIELD_FLOAT,
      .value = "9.0"};
  LDKSceneScriptValue entity = {.script_index = 1, .variable_id = 8, .type = LDK_FIELD_ENTITY,
      .entity = {.index = X_HPOOL_NULL_INDEX}};
  ASSERT_TRUE(ldk_scene_script_value_set(&a));
  ASSERT_TRUE(ldk_scene_script_value_set(&b));
  ASSERT_TRUE(ldk_scene_script_value_set(&entity));
  ASSERT_TRUE(!strcmp(ldk_scene_script_value_get(0, 7)->value, "4.5"));
  ASSERT_TRUE(!strcmp(ldk_scene_script_value_get(1, 7)->value, "9.0"));
  ASSERT_TRUE(ldk_scene_script_value_get(1, 8)->entity.index == X_HPOOL_NULL_INDEX);
  a.script_index = 2;
  ASSERT_FALSE(ldk_scene_script_value_set(&a));
  a.script_index = 0;
  snprintf(a.value, sizeof(a.value), "invalid");
  ASSERT_FALSE(ldk_scene_script_value_set(&a));
  ASSERT_TRUE(!strcmp(ldk_scene_script_value_get(0, 7)->value, "4.5"));
  ASSERT_TRUE(ldk_scene_script_remove(0));
  ASSERT_EQ(ldk_scene_properties_get()->script_count, 1u);
  ASSERT_EQ(ldk_scene_properties_get()->script_value_count, 2u);
  ASSERT_TRUE(!strcmp(ldk_scene_properties_get()->scripts[0].buf, "asset/script/b.script"));
  ASSERT_TRUE(!strcmp(ldk_scene_script_value_get(0, 7)->value, "9.0"));
  ASSERT_TRUE(ldk_scene_script_value_get(0, 8)->entity.index == X_HPOOL_NULL_INDEX);
  ASSERT_TRUE(ldk_scene_script_value_remove(0, 7));
  ASSERT_TRUE(ldk_scene_script_value_get(0, 7) == NULL);
  ldk_scene_properties_reset();
  ASSERT_EQ(ldk_scene_properties_get()->script_value_count, 0u);
  ASSERT_TRUE(ldk_scene_properties_set(&saved));
  return 0;
}

static int test_script_entity_variable_declaration(void)
{
  LDKScript graph = {0};
  LDKScript loaded = {0};
  LDKScriptResult result = {0};
  const char *path = "ldk_script_entity_declaration_test.script";
  char text[2048];
  /* Import both the original and current type numbering. */
  const u32 versions[] = {3u, LDK_SCRIPT_TML_VERSION};
  const u32 types[] = {4u, LDK_FIELD_ENTITY};
  for (u32 i = 0; i < 2u; ++i)
  {
    snprintf(text, sizeof(text),
        "script:\n  version: %u\n  variables:\n"
        "    - id: 7\n      type: %u\n      name: \"Player\"\n"
        "      initial: \"ObsoleteEntityName\"\n  nodes:\n  links:\n",
        versions[i], types[i]);
    ASSERT_TRUE(ldk_script_from_tml(text, &graph, &result));
    ASSERT_EQ(graph.variable_count, 1u);
    ASSERT_EQ(graph.variables[0].id, 7u);
    ASSERT_EQ(graph.variables[0].type, LDK_FIELD_ENTITY);
    ASSERT_TRUE(!strcmp(graph.variables[0].name, "Player"));
    ASSERT_EQ(graph.variables[0].initial[0], 0);
    if (s_test_fixture_run(&graph))
    {
      LDKScriptInstance *instance = s_test_instance_create(&graph, &result);
      ASSERT_TRUE(instance != NULL);
      s_test_instance_destroy(instance);
    }
    ASSERT_TRUE(ldk_script_save_file(path, &graph, &result));
    FILE *file = fopen(path, "rb");
    ASSERT_TRUE(file != NULL);
    size_t size = fread(text, 1, sizeof(text) - 1u, file);
    fclose(file);
    remove(path);
    text[size] = 0;
    ASSERT_TRUE(strstr(text, "ObsoleteEntityName") == NULL);
    ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
    ASSERT_EQ(loaded.variables[0].initial[0], 0);
  }
  /* A declaration without an initial field is also valid. */
  snprintf(text, sizeof(text),
      "script:\n  version: %u\n  variables:\n"
      "    - id: 7\n      type: %u\n      name: \"Player\"\n"
      "  nodes:\n  links:\n", LDK_SCRIPT_TML_VERSION, (u32)LDK_FIELD_ENTITY);
  ASSERT_TRUE(ldk_script_from_tml(text, &graph, &result));
  ASSERT_EQ(graph.variables[0].initial[0], 0);
  snprintf(graph.variables[0].initial, sizeof(graph.variables[0].initial),
      "ObsoleteEntityName");
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  ldk_script_clear(&loaded);
  ldk_script_clear(&graph);
  return 0;
}

static int test_script_variable_id_highwater(void)
{
  LDKScript graph = {0}, loaded = {0}, copied = {0};
  LDKScriptResult result = {0};
  graph.editor_next_id = 1234;
  ASSERT_TRUE(ldk_script_copy(&copied, &graph));
  ASSERT_EQ(copied.editor_next_id, 1234u);
  const char *path = "ldk_script_highwater_test.script";
  ASSERT_TRUE(ldk_script_save_file(path, &graph, &result));
  FILE *file = fopen(path, "rb");
  ASSERT_TRUE(file != NULL);
  char text[1024];
  size_t size = fread(text, 1, sizeof(text) - 1u, file);
  fclose(file);
  remove(path);
  text[size] = 0;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_EQ(loaded.editor_next_id, 1234u);
  ldk_script_clear(&copied);
  ldk_script_clear(&loaded);
  return 0;
}

#define SCRIPT_TESTS(TEST, FIXTURE) \
  TEST(test_script_scene_variable_overrides) \
  FIXTURE(test_script_entity_variable_declaration) \
  TEST(test_script_variable_id_highwater) \
  TEST(test_scene_environment_properties) \
  TEST(test_script_scene_associations) \
  TEST(test_script_ui_catalog) \
  FIXTURE(test_script_ui_scopes) \
  FIXTURE(test_script_ui_viewport_fit) \
  FIXTURE(test_script_ui_error_cleanup) \
  TEST(test_script_ui_stable_ids) \
  TEST(test_script_timer_catalog) \
  TEST(test_script_long_string_results) \
  TEST(test_script_string_event_ownership) \
  FIXTURE(test_script_persistent_strings) \
  FIXTURE(test_script_timer_dispatch) \
  FIXTURE(test_script_timer_control) \
  FIXTURE(test_script_timer_reschedule) \
  FIXTURE(test_script_collection_scope) \
  TEST(test_script_collection_types) \
  FIXTURE(test_script_dynamic_arrays) \
  FIXTURE(test_script_dynamic_string_array) \
  TEST(test_script_semantic_fingerprint) \
  TEST(test_script_empty_roundtrip) \
  TEST(test_script_roundtrip) \
  TEST(test_script_editor_groups) \
  FIXTURE(test_script_execute) \
  FIXTURE(test_script_invalid) \
  FIXTURE(test_script_reflected_functions) \
  TEST(test_script_reflected_effect_order) \
  FIXTURE(test_script_inline_literals) \
  FIXTURE(test_script_multiple_outputs) \
  TEST(test_script_compound_members) \
  FIXTURE(test_script_compound_graph) \
  FIXTURE(test_script_compound_native_outputs) \
  TEST(test_script_output_only_migration) \
  TEST(test_script_array_inputs) \
  TEST(test_script_bounded_arrays) \
  TEST(test_script_array_literal_format) \
  TEST(test_script_indexed_inputs) \
  TEST(test_script_ecs_catalog) \
  TEST(test_script_gameplay_catalog) \
  TEST(test_script_rendering_catalog) \
  TEST(test_script_procedural_catalog) \
  TEST(test_script_terrain_atlas_resource_catalog) \
  TEST(test_script_string_random_noise_catalog) \
  FIXTURE(test_script_multiple_string_literals) \
  FIXTURE(test_script_random_generator_scope) \
  TEST(test_script_mouse_capture_catalog) \
  TEST(test_script_input_action_catalog) \
  TEST(test_script_image_gamepad_catalog) \
  TEST(test_script_audio_terrain_debug_catalog) \
  FIXTURE(test_script_debug_queue_scope) \
  FIXTURE(test_script_mesh_builder_scope) \
  TEST(test_script_runtime_material) \
  TEST(test_script_raycast_outputs) \
  TEST(test_script_mesh_primitives) \
  TEST(test_script_rhi_without_engine) \
  TEST(test_script_reference_literals) \
  FIXTURE(test_script_spatial_nodes) \
  TEST(test_script_entity_audio_nodes) \
  FIXTURE(test_script_sequence) \
  FIXTURE(test_script_range_branch) \
  FIXTURE(test_script_prepared_inputs) \
  FIXTURE(test_script_operators) \
  FIXTURE(test_script_operator_boundaries) \
  FIXTURE(test_script_operator_eager_inputs) \
  FIXTURE(test_script_variadic_operators) \
  FIXTURE(test_script_loop_budget) \
  FIXTURE(test_script_variables) \
  FIXTURE(test_script_type_migration) \
  TEST(test_script_typed_tml_values) \
  TEST(test_script_literal_format) \
  FIXTURE(test_script_asset_variables) \
  TEST(test_script_property_catalog) \
  FIXTURE(test_script_scene_mutation) \
  TEST(test_script_trigger_event_metadata_required) \
  FIXTURE(test_script_lifecycle_events) \
  FIXTURE(test_script_dynamic_graph) \
  TEST(test_event_queue_budget) \
  TEST(test_script_typed_event_queue) \
  TEST(test_event_queue_growth) \
  TEST(test_event_queue_mutation) \
  TEST(test_event_queue_mask_and_consumption) \
  TEST(test_event_queue_deferred_discard) \
  TEST(test_event_queue_discard_boundary)

#define SCRIPT_TEST_CASE(name) X_TEST(name),
#define SCRIPT_TEST_SKIP(name)

int main(void)
{
  STDXTestCase fixtures[] = {
      SCRIPT_TESTS(SCRIPT_TEST_SKIP, SCRIPT_TEST_CASE)
  };
  STDXTestCase tests[] = {
      SCRIPT_TESTS(SCRIPT_TEST_CASE, SCRIPT_TEST_CASE)
  };
  /* Only visit fixture setup paths here, never execute a native script.
   * All original tests (including graph-only tests) run below as usual. */
  s_test_collecting = true;
  for (u32 i = 0; i < sizeof(fixtures) / sizeof(fixtures[0]); ++i)
  {
    if (fixtures[i].func() != 0 || s_test_collection_failed)
    {
      fprintf(stderr, "Script fixture preparation failed: %s\n", fixtures[i].name);
      s_test_modules_clear();
      ldk_script_strings_clear();
      return 1;
    }
  }
  s_test_collecting = false;
  if (!s_test_bundle_build())
  {
    s_test_modules_clear();
    ldk_script_strings_clear();
    return 1;
  }

  int result = x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
  s_test_modules_clear();
  ldk_script_strings_clear();
  return result;
}
