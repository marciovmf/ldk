#if defined(LDK_SHAREDLIB)
#define X_IMPL_LOG
#endif

#include <ldk_script.h>
#include <ldk.h>
#define X_IMPL_TEST
#include <stdx/stdx_test.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static LDKScript s_example(void)
{
  LDKScript script = {0};
  script.nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START, 20, 20, 0};
  script.nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_FLOAT, 20, 140, 21};
  script.nodes[2] = (LDKScriptNode){3, LDK_SCRIPT_NODE_ADD, 270, 140, 0};
  script.nodes[3] = (LDKScriptNode){4, LDK_SCRIPT_NODE_PRINT, 520, 20, 0};
  script.node_count = 4;
  script.links[0] = (LDKScriptLink){5, 1, LDK_SCRIPT_PIN_EXEC_OUT, 4, LDK_SCRIPT_PIN_EXEC_IN};
  script.links[1] = (LDKScriptLink){6, 2, LDK_SCRIPT_PIN_FLOAT_OUT, 3, LDK_SCRIPT_PIN_FLOAT_A};
  script.links[2] = (LDKScriptLink){7, 2, LDK_SCRIPT_PIN_FLOAT_OUT, 3, LDK_SCRIPT_PIN_FLOAT_B};
  script.links[3] = (LDKScriptLink){8, 3, LDK_SCRIPT_PIN_FLOAT_OUT, 4, LDK_SCRIPT_PIN_FLOAT_A};
  script.link_count = 4;
  return script;
}

static int test_script_roundtrip(void)
{
  LDKScript graph = s_example(), loaded = {0};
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
    ASSERT_EQ(loaded.nodes[i].kind, graph.nodes[i].kind);
    ASSERT_TRUE(loaded.nodes[i].x == graph.nodes[i].x);
    ASSERT_TRUE(loaded.nodes[i].y == graph.nodes[i].y);
    ASSERT_TRUE(loaded.nodes[i].value == graph.nodes[i].value);
  }
  for (u32 i = 0; i < graph.link_count; ++i)
    ASSERT_TRUE(memcmp(&graph.links[i], &loaded.links[i], sizeof(LDKScriptLink)) == 0);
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
  LDKScript script = s_example();
  script.nodes[4] = (LDKScriptNode){9, LDK_SCRIPT_NODE_PRINT, 520, 140, 0};
  script.node_count++;
  script.links[4] = (LDKScriptLink){10, 1, LDK_SCRIPT_PIN_EXEC_OUT, 9, LDK_SCRIPT_PIN_EXEC_IN};
  script.links[5] = (LDKScriptLink){11, 3, LDK_SCRIPT_PIN_FLOAT_OUT, 9, LDK_SCRIPT_PIN_FLOAT_A};
  script.link_count += 2;
  XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
  XLogger saved = *logger;
  TestPrints prints = {0};
  logger->outputs = XLOG_OUTPUT_NONE;
  logger->level = XLOG_LEVEL_INFO;
  logger->listener = s_observe;
  logger->listener_user = &prints;
  LDKScriptResult result;
  bool ok = ldk_script_scene_start(&script, &result);
  *logger = saved;
  ASSERT_TRUE(ok);
  ASSERT_EQ(prints.count, 2u);
  ASSERT_EQ(prints.expected, 2u);
  return 0;
}

static int test_script_invalid(void)
{
  LDKScript graph = s_example();
  LDKScriptResult result;
  graph.links[0].to_node = 999;
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  graph = s_example();
  graph.links[0].from_pin = LDK_SCRIPT_PIN_FLOAT_OUT;
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  graph = s_example();
  graph.links[2].to_pin = LDK_SCRIPT_PIN_FLOAT_A;
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  graph = s_example();
  graph.nodes[4] = (LDKScriptNode){9, LDK_SCRIPT_NODE_ADD, 0, 0, 0};
  graph.node_count++;
  graph.links[1].from_node = 9;
  graph.links[4] = (LDKScriptLink){10, 3, LDK_SCRIPT_PIN_FLOAT_OUT, 9, LDK_SCRIPT_PIN_FLOAT_A};
  graph.link_count++;
  ASSERT_FALSE(ldk_script_validate(&graph, &result));
  ASSERT_TRUE(strstr(result.error, "cycle") != NULL);
  graph = s_example();
  ASSERT_FALSE(ldk_script_from_tml("script:\n  version: 999\n", &graph, &result));
  ASSERT_EQ(graph.node_count, 4u);
  ASSERT_TRUE(ldk_script_from_tml("script:\n  version: 1\n  nodes:\n  links:\n", &graph, &result));
  ASSERT_EQ(graph.node_count, 0u);
  ASSERT_TRUE(ldk_script_scene_start(&graph, &result));
  ASSERT_TRUE(ldk_script_from_tml("script:\n  version: 2\n  nodes:\n  links:\n", &graph, &result));
  ASSERT_EQ(graph.variable_count, 0u);
  return 0;
}

static bool s_native_node(LDKScriptNode *node, u32 id, const char *name)
{
  const LDKFunctionMeta *meta = ldk_function_metadata_find(name);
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
  LDKFunctionValue args[] = {
      {.type = LDK_FUNCTION_FLOAT, .f32 = 0.0f},
      {.type = LDK_FUNCTION_FLOAT, .f32 = 84.0f},
      {.type = LDK_FUNCTION_FLOAT, .f32 = 0.5f},
  };
  LDKFunctionValue result_value;
  ASSERT_TRUE(ldk_function_invoke(lerp, args, 3u, &result_value));
  ASSERT_EQ(result_value.type, LDK_FUNCTION_FLOAT);
  ASSERT_TRUE(result_value.f32 == 42.0f);
  ASSERT_FALSE(ldk_function_invoke(lerp, args, 2u, &result_value));
  args[1].type = LDK_FUNCTION_ENTITY;
  ASSERT_FALSE(ldk_function_invoke(lerp, args, 3u, &result_value));
  const LDKFunctionMeta *make = ldk_function_metadata_find("vec3_make");
  const LDKFunctionMeta *dot = ldk_function_metadata_find("vec3_dot");
  ASSERT_TRUE(make != NULL && make->pure && dot != NULL && dot->pure);
  args[0] = (LDKFunctionValue){.type = LDK_FUNCTION_FLOAT, .f32 = 1.0f};
  args[1] = (LDKFunctionValue){.type = LDK_FUNCTION_FLOAT, .f32 = 2.0f};
  args[2] = (LDKFunctionValue){.type = LDK_FUNCTION_FLOAT, .f32 = 3.0f};
  ASSERT_TRUE(ldk_function_invoke(make, args, 3u, &result_value));
  ASSERT_EQ(result_value.type, LDK_FUNCTION_VEC3);
  args[0] = result_value;
  args[1] = result_value;
  ASSERT_TRUE(ldk_function_invoke(dot, args, 2u, &result_value));
  ASSERT_TRUE(result_value.f32 == 14.0f);

  LDKScript graph = {0};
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
  LDKScript loaded;
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_TRUE(strcmp(loaded.nodes[4].function, "float_lerp") == 0);
  ASSERT_EQ(loaded.nodes[4].signature, lerp->signature);
  ASSERT_TRUE(strcmp(loaded.nodes[6].string, graph.nodes[6].string) == 0);
  XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
  XLogger saved = *logger;
  TestPrints prints = {0};
  logger->outputs = XLOG_OUTPUT_NONE;
  logger->level = XLOG_LEVEL_INFO;
  logger->listener = s_observe;
  logger->listener_user = &prints;
  bool ok = ldk_script_scene_start(&loaded, &result);
  *logger = saved;
  ASSERT_TRUE(ok);
  ASSERT_EQ(prints.expected, 1u);
  ++loaded.nodes[4].signature;
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  loaded = graph;
  loaded.links[1].from_node = 7;
  loaded.links[1].from_pin = LDK_SCRIPT_PIN_STRING_OUT;
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  loaded = graph;
  loaded.links[1] = loaded.links[--loaded.link_count];
  ASSERT_TRUE(ldk_script_scene_start(&loaded, &result));
  snprintf(loaded.nodes[4].literals[0], LDK_SCRIPT_LITERAL_CAPACITY, "not a float");
  ASSERT_FALSE(ldk_script_validate(&loaded, &result));
  return 0;
}

static int test_script_reflected_effect_order(void)
{
  LDKScript graph = {0};
  graph.nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  ASSERT_TRUE(s_native_node(&graph.nodes[1], 2, "ldk_audio_master_volume_get"));
  graph.nodes[2] = (LDKScriptNode){3, LDK_SCRIPT_NODE_PRINT};
  graph.node_count = 3;
  graph.links[0] = (LDKScriptLink){4, 1, LDK_SCRIPT_PIN_EXEC_OUT, 3, LDK_SCRIPT_PIN_EXEC_IN};
  graph.links[1] = (LDKScriptLink){5, 2, LDK_SCRIPT_PIN_FUNCTION_RESULT, 3, LDK_SCRIPT_PIN_FLOAT_A};
  graph.link_count = 2;
  LDKScriptResult result;
  ASSERT_FALSE(ldk_script_scene_start(&graph, &result));
  ASSERT_TRUE(strstr(result.error, "before function execution") != NULL);
  const LDKFunctionMeta *load = ldk_function_metadata_find("ldk_asset_manager_prefab_load_shared");
  ASSERT_TRUE(load != NULL);
  ASSERT_EQ(load->parameter_count, 1u);
  ASSERT_EQ(load->parameters[0].type, LDK_FUNCTION_STRING);
  ASSERT_EQ(load->return_type, LDK_FUNCTION_PREFAB);
  return 0;
}

static int test_script_inline_literals(void)
{
  LDKScript graph = {0}, loaded;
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
  XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
  XLogger saved = *logger;
  TestPrints prints = {0};
  logger->outputs = XLOG_OUTPUT_NONE;
  logger->level = XLOG_LEVEL_INFO;
  logger->listener = s_observe;
  logger->listener_user = &prints;
  bool ok = ldk_script_scene_start(&loaded, &result);
  /* A linked input overrides its stored literal; removing it restores the literal. */
  loaded.nodes[3] = (LDKScriptNode){6, LDK_SCRIPT_NODE_FLOAT, 0, 0, 43};
  loaded.node_count++;
  loaded.links[1] = (LDKScriptLink){7, 6, LDK_SCRIPT_PIN_FLOAT_OUT, 2, LDK_SCRIPT_PIN_FLOAT_A};
  strcpy(loaded.nodes[1].literals[0], "42");
  ok = ok && ldk_script_scene_start(&loaded, &result);
  loaded.link_count--;
  ok = ok && ldk_script_scene_start(&loaded, &result);
  *logger = saved;
  ASSERT_TRUE(ok);
  ASSERT_EQ(prints.count, 3u);
  ASSERT_EQ(prints.expected, 2u);
  LDKFunctionValue value;
  ASSERT_FALSE(ldk_script_literal_parse(LDK_FUNCTION_VEC3, "1, 2", &value));
  ASSERT_FALSE(ldk_script_literal_parse(LDK_FUNCTION_FLOAT, "NaN", &value));
  ASSERT_FALSE(ldk_script_literal_parse(LDK_FUNCTION_U32, "-1", &value));
  ASSERT_TRUE(ldk_script_literal_parse(LDK_FUNCTION_U64, "18446744073709551615", &value));
  ASSERT_TRUE(value.uint64 == UINT64_MAX);
  ASSERT_TRUE(ldk_script_literal_parse(LDK_FUNCTION_U64, "4294967297", &value));
  ASSERT_TRUE(value.uint64 == UINT64_C(4294967297));
  ASSERT_FALSE(ldk_script_literal_parse(LDK_FUNCTION_U64, "18446744073709551616", &value));
  ASSERT_FALSE(ldk_script_literal_parse(LDK_FUNCTION_U64, "-1", &value));
  ASSERT_TRUE(ldk_script_literal_parse(LDK_FUNCTION_QUAT, "", &value));
  ASSERT_TRUE(value.quat.w == 1.0f);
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
  LDKFunctionValue args[LDK_FUNCTION_PARAMETER_CAPACITY] = {0};
  LDKFunctionValue out[LDK_FUNCTION_OUTPUT_CAPACITY];
  for (u32 i = 0; i < 16u; ++i)
    args[i] = (LDKFunctionValue){.type = LDK_FUNCTION_FLOAT, .f32 = (i % 5 == 0) ? 1.0f : 0.0f};
  ASSERT_TRUE(ldk_function_invoke(make, args, 16u, &out[0]));
  ASSERT_EQ(out[0].type, LDK_FUNCTION_MAT4);
  args[0] = out[0];
  ASSERT_FALSE(ldk_function_invoke(decompose, args, 1u, &out[0]));
  ASSERT_FALSE(ldk_function_invoke_outputs(decompose, args, 1u, out, 3u));
  ASSERT_TRUE(ldk_function_invoke_outputs(decompose, args, 1u, out, LDK_FUNCTION_OUTPUT_CAPACITY));
  ASSERT_EQ(out[0].type, LDK_FUNCTION_VOID);
  ASSERT_EQ(out[1].type, LDK_FUNCTION_VEC3);
  ASSERT_EQ(out[2].type, LDK_FUNCTION_QUAT);
  ASSERT_EQ(out[3].type, LDK_FUNCTION_VEC3);
  ASSERT_TRUE(out[3].vec3.x == 1.0f && out[3].vec3.y == 1.0f && out[3].vec3.z == 1.0f);
  ASSERT_TRUE(ldk_function_invoke_outputs(inverse, args, 1u, out, LDK_FUNCTION_OUTPUT_CAPACITY));
  ASSERT_EQ(out[1].type, LDK_FUNCTION_BOOL);
  ASSERT_TRUE(out[1].boolean);

  LDKScript graph = {0};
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
  XLogger *logger = ldk_module_get(LDK_MODULE_LOG);
  XLogger saved = *logger;
  TestPrints prints = {0};
  logger->outputs = XLOG_OUTPUT_NONE;
  logger->level = XLOG_LEVEL_INFO;
  logger->listener = s_observe;
  logger->listener_user = &prints;
  bool ok = ldk_script_scene_start(&graph, &result);
  *logger = saved;
  ASSERT_TRUE(ok);
  ASSERT_EQ(prints.expected, 1u);
  const LDKFunctionMeta *transform = ldk_function_metadata_find("ldk_transform_get_local_position");
  ASSERT_TRUE(transform && !transform->pure && transform->output_count == 1u);
  ASSERT_EQ(transform->outputs[0].type, LDK_FUNCTION_VEC3);
  return 0;
}

static int test_script_array_inputs(void)
{
  const LDKFunctionMeta *meta = ldk_function_metadata_find("quat_interpolate");
  ASSERT_TRUE(meta && meta->pure && meta->parameter_count == 2u);
  LDKFunctionValue args[2], value;
  ASSERT_TRUE(ldk_script_literal_parse(LDK_FUNCTION_QUAT_ARRAY,
      "0,0,0,1;0,0,0,1", &args[0]));
  ASSERT_TRUE(ldk_script_literal_parse(LDK_FUNCTION_FLOAT_ARRAY, "0.5, 0.5", &args[1]));
  ASSERT_TRUE(ldk_function_invoke(meta, args, 2u, &value));
  ASSERT_EQ(value.type, LDK_FUNCTION_QUAT);
  ASSERT_TRUE(value.quat.w == 1.0f);
  args[1].float_array.count = 1u;
  ASSERT_FALSE(ldk_function_invoke(meta, args, 2u, &value));
  args[0].quat_array.count = LDK_FUNCTION_ARRAY_CAPACITY + 1u;
  args[1].float_array.count = args[0].quat_array.count;
  ASSERT_FALSE(ldk_function_invoke(meta, args, 2u, &value));
  ASSERT_FALSE(ldk_script_literal_parse(LDK_FUNCTION_FLOAT_ARRAY,
      "1,2,3,4,5,6,7,8,9", &value));
  ASSERT_FALSE(ldk_script_literal_parse(LDK_FUNCTION_QUAT_ARRAY,
      "0,0,1;0,0,0,1", &value));
  LDKScript graph = {0}, loaded;
  ASSERT_TRUE(s_native_node(&graph.nodes[0], 1, "quat_interpolate"));
  strcpy(graph.nodes[0].quat_array, "0,0,0,1;0,0,0,1");
  strcpy(graph.nodes[0].float_array, "0.5, 0.5");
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
  ASSERT_TRUE(ldk_script_from_tml(text, &loaded, &result));
  ASSERT_TRUE(strcmp(loaded.nodes[0].quat_array, graph.nodes[0].quat_array) == 0);
  ASSERT_TRUE(strcmp(loaded.nodes[0].float_array, graph.nodes[0].float_array) == 0);
  return 0;
}

static int test_script_ecs_catalog(void)
{
  const LDKFunctionMeta *lookup = ldk_function_metadata_find("ldk_ecs_system_find_by_name");
  const LDKFunctionMeta *start = ldk_function_metadata_find("ldk_ecs_system_start");
  const LDKFunctionMeta *entity = ldk_function_metadata_find("ldk_ecs_entity_find_by_name");
  const LDKFunctionMeta *camera = ldk_function_metadata_find("ldk_camera_get_view_matrix");
  ASSERT_TRUE(lookup && start && entity && camera);
  ASSERT_EQ(lookup->return_type, LDK_FUNCTION_U64);
  ASSERT_EQ(lookup->parameters[0].type, LDK_FUNCTION_STRING);
  ASSERT_EQ(start->parameters[0].type, LDK_FUNCTION_U64);
  ASSERT_EQ(entity->return_type, LDK_FUNCTION_ENTITY);
  ASSERT_EQ(camera->output_count, 1u);
  ASSERT_EQ(camera->outputs[0].type, LDK_FUNCTION_MAT4);
  ASSERT_FALSE(lookup->pure || start->pure || entity->pure || camera->pure);

  LDKScript graph = {0}, loaded = {0};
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
  bool ok = ldk_script_scene_start(graph, result);
  *logger = saved;
  return ok;
}

static int test_script_range_branch(void)
{
  LDKScript *graph = calloc(1, sizeof(*graph));
  LDKScript *loaded = calloc(1, sizeof(*loaded));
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
  ASSERT_TRUE(s_run_loop(loaded, &result, &prints));
  ASSERT_EQ(prints.count, 5u);
  ASSERT_TRUE(prints.values[0] == 1 && prints.values[1] == 2 &&
      prints.values[2] == 99 && prints.values[3] == 99 && prints.values[4] == 42);
  strcpy(loaded->nodes[1].literals[1], "1");
  prints.count = 0;
  ASSERT_TRUE(s_run_loop(loaded, &result, &prints));
  ASSERT_EQ(prints.count, 1u);
  ASSERT_TRUE(prints.values[0] == 42);
  /* Iterator outputs are not valid on the Completed path. */
  loaded->links[loaded->link_count++] = (LDKScriptLink){20, 5, LDK_SCRIPT_PIN_FLOAT_OUT, 8, LDK_SCRIPT_PIN_FLOAT_A};
  ASSERT_FALSE(s_run_loop(loaded, &result, &prints));
  ASSERT_TRUE(strstr(result.error, "outside its Body") != NULL);
  free(loaded);
  free(graph);
  return 0;
}

static int test_script_operators(void)
{
  LDKScript *graph = calloc(1, sizeof(*graph));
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
  ASSERT_TRUE(s_run_loop(graph, &result, &prints));
  ASSERT_EQ(prints.count, 1u);
  ASSERT_TRUE(prints.values[0] == 42);
  strcpy(graph->nodes[1].literals[0], "2147483647");
  ASSERT_FALSE(s_run_loop(graph, &result, &prints));
  ASSERT_TRUE(strstr(result.error, "overflow") != NULL);
  graph->nodes[1].kind = LDK_SCRIPT_NODE_I32_DIVIDE;
  strcpy(graph->nodes[1].literals[1], "0");
  ASSERT_FALSE(s_run_loop(graph, &result, &prints));
  ASSERT_TRUE(strstr(result.error, "division by zero") != NULL);
  strcpy(graph->nodes[1].literals[0], "-2147483648");
  strcpy(graph->nodes[1].literals[1], "-1");
  ASSERT_FALSE(s_run_loop(graph, &result, &prints));
  ASSERT_TRUE(strstr(result.error, "overflow") != NULL);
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
  ASSERT_TRUE(s_run_loop(graph, &result, &prints));
  ASSERT_EQ(prints.count, 1u);
  ASSERT_TRUE(prints.values[0] == 42);
  free(graph);
  return 0;
}

static int test_script_loop_budget(void)
{
  LDKScript *graph = calloc(1, sizeof(*graph));
  ASSERT_TRUE(graph != NULL);
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph->nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_FOR_RANGE};
  strcpy(graph->nodes[1].literals[1], "2147483647");
  graph->node_count = 2;
  graph->links[0] = (LDKScriptLink){3, 1, LDK_SCRIPT_PIN_EXEC_OUT, 2, LDK_SCRIPT_PIN_EXEC_IN};
  graph->link_count = 1;
  LDKScriptResult result;
  ASSERT_FALSE(ldk_script_scene_start(graph, &result));
  ASSERT_TRUE(strstr(result.error, "budget exceeded") != NULL);
  free(graph);
  return 0;
}

static int test_script_variables(void)
{
  LDKScript *graph = calloc(1, sizeof(*graph));
  LDKScript *loaded = calloc(1, sizeof(*loaded));
  ASSERT_TRUE(graph && loaded);
  graph->variable_count = 1;
  graph->variables[0] = (LDKScriptVariable){.id = 50, .type = LDK_FUNCTION_FLOAT,
      .name = "Total", .initial = "2.0"};
  graph->nodes[0] = (LDKScriptNode){1, LDK_SCRIPT_NODE_SCENE_START};
  graph->nodes[1] = (LDKScriptNode){2, LDK_SCRIPT_NODE_FOR_RANGE};
  strcpy(graph->nodes[1].literals[1], "3");
  graph->nodes[2] = (LDKScriptNode){.id = 3, .kind = LDK_SCRIPT_NODE_VARIABLE_GET,
      .variable_id = 50, .variable_type = LDK_FUNCTION_FLOAT};
  graph->nodes[3] = (LDKScriptNode){4, LDK_SCRIPT_NODE_ADD};
  strcpy(graph->nodes[3].literals[1], "1.0");
  graph->nodes[4] = (LDKScriptNode){.id = 5, .kind = LDK_SCRIPT_NODE_VARIABLE_SET,
      .variable_id = 50, .variable_type = LDK_FUNCTION_FLOAT};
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
    ASSERT_TRUE(s_run_loop(loaded, &result, &prints));
    ASSERT_EQ(prints.count, 2u);
    ASSERT_TRUE(prints.values[0] == 5.0f && prints.values[1] == 5.0f);
    ASSERT_TRUE(!strcmp(loaded->variables[0].initial, "2.0"));
  }
  loaded->nodes[2].variable_type = LDK_FUNCTION_BOOL;
  ASSERT_FALSE(ldk_script_validate(loaded, &result));
  loaded->nodes[2].variable_type = LDK_FUNCTION_FLOAT;
  loaded->nodes[2].variable_id = 999;
  ASSERT_FALSE(ldk_script_validate(loaded, &result));
  loaded->nodes[2].variable_id = 50;
  loaded->variables[1] = loaded->variables[0];
  loaded->variables[1].id = 51;
  loaded->variable_count = 2;
  ASSERT_FALSE(ldk_script_validate(loaded, &result));
  free(loaded);
  free(graph);
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_script_roundtrip),
      X_TEST(test_script_execute),
      X_TEST(test_script_invalid),
      X_TEST(test_script_reflected_functions),
      X_TEST(test_script_reflected_effect_order),
      X_TEST(test_script_inline_literals),
      X_TEST(test_script_multiple_outputs),
      X_TEST(test_script_array_inputs),
      X_TEST(test_script_ecs_catalog),
      X_TEST(test_script_range_branch),
      X_TEST(test_script_operators),
      X_TEST(test_script_loop_budget),
      X_TEST(test_script_variables),
  };
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
