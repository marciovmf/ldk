/* Compile and run without the engine, game implementations or generated C. */
#include "tool/script/ldk_script_catalog.h"

#define CHECK(expr) do { if (!(expr)) { \
  fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
  goto done; \
} } while (0)

int main(int argc, char **argv)
{
  if (argc != 2) return 2;
  const char *files[] = {argv[1]};
  LDKScript graph = {0};
  LDKPreparedScript prepared = {0};
  LDKScriptResult result = {0};
  u32 *order = NULL;
  int status = 1;
  CHECK(ldki_script_catalog_open(NULL, 0, files, 1));
  const LDKFunctionMeta *blend = ldki_script_lookup("test_comet_blend");
  CHECK(blend && !blend->invoke && blend->pure && blend->parameter_count == 2);
  const LDKMetaFunction *native = ldki_script_catalog_native(blend);
  CHECK(native && native->native_count == 2 && native->native[1].input == 2);
  CHECK(!strcmp(native->return_type, "float"));
  const LDKFunctionMeta *points = ldki_script_lookup("test_comet_points");
  CHECK(points && points->return_type == LDK_TYPE_ARRAY_OF(LDK_FIELD_VEC3));
  CHECK(points->parameters[0].type == points->return_type);
  const LDKFunctionMeta *set = ldki_script_lookup("Set TestCometComponent.mode (Component)");
  CHECK(set && set->parameter_count == 2 && set->parameters[0].type == LDK_FIELD_ENTITY);
  CHECK(set->parameters[1].type == LDK_FIELD_STRING);
  const LDKScriptPropertyCallable *field = ldki_script_catalog_property(set);
  CHECK(field && field->setter && !strcmp(field->field_name, "mode"));
  CHECK(!ldki_script_lookup("Get TestCometComponent.elements (Component)"));
  CHECK(ldki_script_lookup("Get TestCometSystem.rate (System)"));
  CHECK(ldki_script_lookup("Mesh to String (Asset Path)"));
  CHECK(!ldk_event_metadata_can_emit(ldki_script_lookup(LDK_EVENT_SCENE_START_NAME)));

  /* The consumer is saved before both its producers. */
  char text[1024];
  snprintf(text, sizeof(text),
      "script:\n  version: %u\n  variables:\n  nodes:\n"
      "    - id: 3\n      kind: \"Print\"\n      x: 0\n      y: 0\n"
      "    - id: 1\n      kind: \"OnSceneStart\"\n      x: 0\n      y: 0\n"
      "    - id: 2\n      kind: \"Function\"\n      x: 0\n      y: 0\n"
      "      function: \"test_comet_blend\"\n      signature: %u\n"
      "      input_0: 42\n      input_1: 7\n  links:\n"
      "    - id: 4\n      from_node: 1\n      from_pin: %u\n"
      "      to_node: 3\n      to_pin: %u\n"
      "    - id: 5\n      from_node: 2\n      from_pin: %u\n"
      "      to_node: 3\n      to_pin: %u\n",
      LDK_SCRIPT_TML_VERSION, blend->signature, (u32)LDK_SCRIPT_PIN_EXEC_OUT,
      (u32)LDK_SCRIPT_PIN_EXEC_IN, (u32)LDK_SCRIPT_PIN_FUNCTION_RESULT,
      (u32)LDK_SCRIPT_PIN_FLOAT_A);
  CHECK(ldki_script_from_tml_ordered(text, &graph, &result, &order));
  CHECK(order && order[2] == 0 && graph.node_count == 3);
  CHECK(ldki_script_prepare(&graph, &prepared));
  CHECK(prepared.entry_count == 1 && prepared.entries[0] == 1);
  CHECK(prepared.nodes[2].meta == blend && prepared.nodes[2].literal_mask == 3u);
  CHECK(prepared.nodes[0].inputs[0] == 2 && prepared.literal_count == 2);
  CHECK(prepared.outputs[prepared.nodes[1].output_start] == 0);
  CHECK(prepared.links[0].execution && !prepared.links[1].execution);
  const LDKPreparedScriptLiteral *literal =
      &prepared.literals[prepared.nodes[2].inputs[0] - 1u];
  CHECK(literal->type == LDK_FIELD_FLOAT && strtof(literal->text, NULL) == 42.0f);
  ldki_script_prepared_clear(&prepared);
  free(order);
  order = NULL;
  ++graph.nodes[2].signature;
  CHECK(!ldk_script_validate(&graph, &result));
  --graph.nodes[2].signature;
  graph.links[1].to_pin = LDK_SCRIPT_PIN_EXEC_IN;
  CHECK(!ldk_script_validate(&graph, &result));
  ldki_script_catalog_close();
  CHECK(ldki_script_catalog_open(NULL, 0, NULL, 0));
  CHECK(!ldki_script_from_tml_ordered(text, &graph, &result, &order));
  CHECK(strstr(result.error, "test_comet_blend") && !order);
  CHECK(graph.node_count == 3);
  puts("Script model OK");
  status = 0;
done:
  if (status && result.error[0]) fprintf(stderr, "%s\n", result.error);
  free(order);
  ldki_script_prepared_clear(&prepared);
  ldk_script_clear(&graph);
  ldki_script_catalog_close();
  return status;
}
