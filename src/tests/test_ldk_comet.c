/* Test the real Comet parser and generator, without a second parser. */
#include "../tool/comet/ldk_comet_internal.h"

#define X_IMPL_TEST
#include <stdx/stdx_test.h>

#ifndef LDK_COMET_TEST_FIXTURE
#define LDK_COMET_TEST_FIXTURE "src/tests/comet_fixture.h"
#endif
#ifndef LDK_COMET_TEST_OUTPUT
#define LDK_COMET_TEST_OUTPUT "test_comet_generated.h"
#endif

typedef struct CometFailureCase
{
  const char *declaration;
  const char *message;
  u32 line;
} CometFailureCase;

static void test_comet_clear(LDKMetaState *state)
{
  ldk_meta_catalog_clear(state);
}

static bool test_comet_parse(LDKMetaState *state, const char *text)
{
  const char *marker = strstr(text, "//@component");
  memset(state, 0, sizeof(*state));
  state->source_path = "comet_test.h";
  state->source_text = text;
  if (!marker) return false;
  ldk_meta_error_location(state, state->source_path,
      ldk_meta_line_at(text, marker));
  return ldk_meta_parse_component_at(state, marker);
}

static int test_comet_reflected_fields(void)
{
  const char *source =
      "//@component\n"
      "typedef struct TestComponent\n"
      "{\n"
      "  bool active;\n"
      "  //@inspect slider min=0 max=1\n"
      "  float alpha;\n"
      "  //@inspect label=Health readonly\n"
      "  i32 health;\n"
      "} TestComponent;\n";
  LDKMetaState state;
  ASSERT_TRUE(test_comet_parse(&state, source));
  ASSERT_EQ(state.component_count, 1u);
  ASSERT_EQ(state.field_count, 3u);
  ASSERT_TRUE(strcmp(state.fields[1].widget, "LDK_FIELD_WIDGET_SLIDER") == 0);
  ASSERT_TRUE(state.fields[1].has_min && state.fields[1].has_max);
  ASSERT_TRUE(strcmp(state.fields[2].display_name, "Health") == 0);
  ASSERT_TRUE(state.fields[2].flags & LDK_META_FLAG_READONLY);
  ASSERT_EQ(state.fields[1].source_line, 5u);
  test_comet_clear(&state);
  return 0;
}

static int test_comet_hidden_opaque_fields(void)
{
  const char *source =
      "//@component\n"
      "typedef struct PrivateComponent\n"
      "{\n"
      "  //@inspect hidden runtime\n"
      "  InternalStruct *internal;\n"
      "  //@inspect hidden\n"
      "  InternalStruct stored;\n"
      "  float visible;\n"
      "} PrivateComponent;\n";
  LDKMetaState state;
  ASSERT_TRUE(test_comet_parse(&state, source));
  ASSERT_EQ(state.field_count, 1u);
  ASSERT_TRUE(strcmp(state.fields[0].field_name, "visible") == 0);
  test_comet_clear(&state);
  return 0;
}

static int test_comet_unannotated_unsupported_ignored(void)
{
  const char *source =
      "//@component\n"
      "typedef struct MiscComponent\n"
      "{\n"
      "  PrivateData internal;\n"
      "  int values[4];\n"
      "  float supported;\n"
      "} MiscComponent;\n";
  LDKMetaState state;
  ASSERT_TRUE(test_comet_parse(&state, source));
  ASSERT_EQ(state.field_count, 1u);
  test_comet_clear(&state);
  return 0;
}

static int test_comet_hidden_comment_before_field(void)
{
  const char *source =
      "//@component\n"
      "typedef struct CommentComponent\n"
      "{\n"
      "  //@inspect hidden\n"
      "  /* This comment contains a semicolon; keep the annotation. */\n"
      "  u32 secret;\n"
      "  u32 visible;\n"
      "} CommentComponent;\n";
  LDKMetaState state;
  ASSERT_TRUE(test_comet_parse(&state, source));
  ASSERT_EQ(state.field_count, 1u);
  ASSERT_TRUE(strcmp(state.fields[0].field_name, "visible") == 0);
  test_comet_clear(&state);
  return 0;
}

static int test_comet_groups(void)
{
  const char *source =
      "//@component\n"
      "typedef struct TestComponent\n"
      "{\n"
      "  //@begin_group \"Main\"\n"
      "  float alpha;\n"
      "  //@begin_group \"Nested\"\n"
      "  bool beta;\n"
      "  //@end_group\n"
      "  //@end_group\n"
      "} TestComponent;\n";
  LDKMetaState state;
  ASSERT_TRUE(test_comet_parse(&state, source));
  ASSERT_EQ(state.group_count, 2u);
  ASSERT_EQ(state.fields[1].group_index, 1);
  ASSERT_EQ(state.groups[1].parent_index, 0);
  test_comet_clear(&state);
  return 0;
}

static int test_comet_inspect_failures(void)
{
  static const CometFailureCase cases[] =
  {
    {"//@inspect typo=1\n  float speed;", "unknown //@inspect option", 4u},
    {"//@inspect widget=NOT_A_WIDGET\n  float speed;", "unknown //@inspect widget", 4u},
    {"//@inspect min=banana\n  float speed;", "invalid //@inspect min", 4u},
    {"//@inspect max=\n  float speed;", "invalid //@inspect max", 4u},
    {"//@inspect max_count=-1\n  float speed;", "invalid //@inspect max_count", 4u},
    {"//@inspect max_count=9999999999999999\n  float speed;", "invalid //@inspect max_count", 4u},
    {"//@inspect slider\n  UnknownType value;", "unsupported reflected type", 4u},
    {"//@inspect enum\n  UnknownEnum value;", "unsupported reflected type", 4u},
    {"//@inspect min=0\n  float samples[4];", "does not support C arrays", 4u},
    {"//@inspect readonly\n  float (*callback)(void);", "does not support C arrays", 4u},
    {"//@inspect readonly\n  float *ptr;", "unsupported pointer", 4u},
    {"//@inspect initializer=init\n  float amount;", "array-only", 4u},
    {"//@inspect enum\n  u32 amount;", "requires a reflected //@enum", 4u},
    {"//@inspect readonly\n  XArray_Item *items;", "requires element_type", 4u},
    {"//@inspect element_type=Item\n  float speed;", "element_type requires an XArray pointer", 4u},
    {"//@inspect\n  float speed;", "empty //@inspect", 4u},
    {"//@inspect readonly\n  //@inspect min=0\n  float speed;", "consecutive //@inspect", 4u},
    {"//@inspect readonly\n  //@begin_group \"New\"\n  float speed;\n  //@end_group", "not followed by a field", 4u},
    {"//@inspect readonly\n  float speed", "single-line field declaration", 4u},
    {"//@inspect readonly", "not followed by a field", 4u},
    {"//@inspect readonly\n  #if FEATURE\n  float speed;\n  #endif", "preprocessor directives", 4u},
  };
  for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i)
  {
    char source[1024];
    LDKMetaState state;
    snprintf(source, sizeof(source),
        "//@component\ntypedef struct TestComponent\n{\n  %s\n} TestComponent;\n",
        cases[i].declaration);
    bool ok = test_comet_parse(&state, source);
    if (ok || !strstr(state.error, cases[i].message) ||
        state.error_line != cases[i].line ||
        strcmp(state.error_path ? state.error_path : "", "comet_test.h") != 0)
    {
      fprintf(stderr, "case %u: expected '%s' at line %u, got '%s' at %u\n",
          (unsigned)i, cases[i].message, cases[i].line,
          state.error, state.error_line);
      test_comet_clear(&state);
      return 1;
    }
    test_comet_clear(&state);
  }
  return 0;
}

static int test_comet_group_failures(void)
{
  const char *source =
      "//@component\n"
      "typedef struct TestComponent\n"
      "{\n"
      "  //@end_group\n"
      "} TestComponent;\n";
  LDKMetaState state;
  ASSERT_FALSE(test_comet_parse(&state, source));
  ASSERT_TRUE(strstr(state.error, "without matching") != NULL);
  ASSERT_EQ(state.error_line, 4u);
  test_comet_clear(&state);
  source =
      "//@component\n"
      "typedef struct TestComponent\n"
      "{\n"
      "  //@begin_group \"Unfinished\"\n"
      "  float value;\n"
      "} TestComponent;\n";
  ASSERT_FALSE(test_comet_parse(&state, source));
  ASSERT_TRUE(strstr(state.error, "unclosed") != NULL);
  test_comet_clear(&state);
  return 0;
}

static int test_comet_system_validation(void)
{
  const char *source =
      "//@system name=Demo components=LDK_COMPONENT_A,LDK_COMPONENT_A\n"
      "void demo_update(void *data, const LDKEntityGroup *group, float dt);\n";
  LDKMetaState state = {0};
  state.source_path = "comet_test.h";
  state.source_text = source;
  ldk_meta_error_location(&state, state.source_path, 1u);
  ASSERT_FALSE(ldk_meta_parse_system_at(&state, source, "comet_test.h"));
  ASSERT_TRUE(strstr(state.error, "duplicate component") != NULL);
  ASSERT_EQ(state.error_line, 1u);
  test_comet_clear(&state);

  source =
      "//@system name=Demo components=LDK_COMPONENT_A\n"
      "void demo_update(void *data, const LDKEntityGroup *group, float dt);\n";
  state.source_path = "comet_test.h";
  state.source_text = source;
  ASSERT_TRUE(ldk_meta_parse_system_at(&state, source, "comet_test.h"));
  ASSERT_EQ(state.system_count, 1u);
  ASSERT_EQ(state.systems[0].component_count, 1u);
  test_comet_clear(&state);
  return 0;
}

static int test_comet_component_system_requirements(void)
{
  const char *component_source =
      "//@component systems=LocalSystem,NativeSystem\n"
      "typedef struct TestComponent { float value; } TestComponent;\n";
  const char *local_source =
      "//@system name=LocalSystem\n"
      "void local_update(void *data, const LDKEntityGroup *group, float dt);\n";
  const char *native_source =
      "//@system name=NativeSystem\n"
      "void native_update(void *data, const LDKEntityGroup *group, float dt);\n";
  LDKMetaState state;
  LDKMetaState external = {0};
  ASSERT_TRUE(test_comet_parse(&state, component_source));
  ASSERT_EQ(state.components[0].system_count, 2u);
  state.source_text = local_source;
  ASSERT_TRUE(ldk_meta_parse_system_at(&state, local_source, "local.h"));
  ASSERT_FALSE(ldk_meta_resolve_component_systems(&state, NULL));
  ASSERT_TRUE(strstr(state.error, "unknown system 'NativeSystem'") != NULL);
  ASSERT_EQ(state.error_line, 1u);
  external.source_path = "native.h";
  external.source_text = native_source;
  ASSERT_TRUE(ldk_meta_parse_system_at(&external, native_source, "native.h"));
  ASSERT_TRUE(ldk_meta_resolve_component_systems(&state, &external));
  ASSERT_EQ(state.components[0].system_ids[0], state.systems[0].id);
  ASSERT_EQ(state.components[0].system_ids[1], external.systems[0].id);
  ASSERT_EQ(state.system_count, 1u);
  test_comet_clear(&external);
  test_comet_clear(&state);
  return 0;
}

static int test_comet_component_system_annotation_failures(void)
{
  const char *invalid[] =
  {
    "//@component systems=\n",
    "//@component systems=First,\n",
    "//@component systems=First,,Second\n",
    "//@component systems=First,First\n",
    "//@component systems=First, Second\n",
    "//@component systems=123\n",
    "//@component system=First\n",
  };
  for (u32 i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i)
  {
    char source[256];
    snprintf(source, sizeof(source), "%s%s", invalid[i],
        "typedef struct TestComponent { float value; } TestComponent;\n");
    LDKMetaState state;
    ASSERT_FALSE(test_comet_parse(&state, source));
    ASSERT_EQ(state.error_line, 1u);
    test_comet_clear(&state);
  }
  return 0;
}

static int test_comet_editor_callback_validation(void)
{
  const char *source =
      "//@editor_callback component=Unknown flags=Manual\n"
      "void incorrect(LDKEntity entity, u32 dt);\n";
  LDKMetaState state = {0};
  state.source_path = "comet_test.h";
  state.source_text = source;
  ldk_meta_error_location(&state, state.source_path, 1u);
  ASSERT_FALSE(ldk_meta_parse_editor_callback_at(&state, source));
  ASSERT_TRUE(strstr(state.error, "expected void") != NULL);
  test_comet_clear(&state);

  source =
      "//@editor_callback component=Unknown flags=Manual\n"
      "void valid_signature(LDKEntity entity, float dt);\n";
  state.source_path = "comet_test.h";
  state.source_text = source;
  ASSERT_TRUE(ldk_meta_parse_editor_callback_at(&state, source));
  ASSERT_FALSE(ldk_meta_validate_editor_callbacks(&state));
  ASSERT_TRUE(strstr(state.error, "unknown component") != NULL);
  test_comet_clear(&state);
  return 0;
}

/* Resolving array elements appends fields and can grow state.fields.
 * The element type name must remain valid across that realloc. */
static int test_comet_array_element_fields_reallocation(void)
{
  LDKMetaState state = {0};
  const char *inputs[] = {LDK_COMET_TEST_FIXTURE};
  LDKMetaField *fields;
  u32 original_count;

  ASSERT_TRUE(ldk_meta_catalog_read(&state, inputs, 1u, NULL));
  original_count = state.field_count;
  ASSERT_TRUE(original_count > 0u);

  /* Make the next appended field force realloc, reproducing the case in
   * metadata generation even with a small test fixture. */
  fields = (LDKMetaField *)malloc(original_count * sizeof(*fields));
  ASSERT_TRUE(fields != NULL);
  memcpy(fields, state.fields, original_count * sizeof(*fields));
  free(state.fields);
  state.fields = fields;
  state.field_capacity = original_count;

  ASSERT_TRUE(ldk_meta_resolve_array_structs(&state, inputs, 1u));
  ASSERT_EQ(state.structure_count, 1u);
  ASSERT_TRUE(strcmp(state.structures[0].type_name,
      "TestCometElement") == 0);
  ASSERT_TRUE(state.field_count > original_count);
  test_comet_clear(&state);
  return 0;
}

static int test_comet_node_annotations(void)
{
  const char *source = "//@node pure\nfloat blend(float a, float b);\n";
  LDKMetaState state = {.source_path = "functions.h", .source_text = source};
  ASSERT_TRUE(ldk_meta_parse_function_at(&state, source));
  ASSERT_EQ(state.function_count, 1u);
  ASSERT_TRUE(state.functions[0].pure);
  ASSERT_EQ(state.functions[0].parameter_count, 2u);
  ASSERT_TRUE(strcmp(state.functions[0].parameters[0].name, "a") == 0);
  u32 signature = state.functions[0].signature;
  ASSERT_TRUE(ldk_meta_parse_function_at(&state, source));
  ASSERT_EQ(signature, state.functions[1].signature);
  ASSERT_FALSE(ldk_meta_validate_functions(&state, NULL));
  test_comet_clear(&state);

  source = "//@node pure category=Gameplay\nfloat float_blend(float a, float b);";
  state = (LDKMetaState){.source_path = "functions.h", .source_text = source};
  ASSERT_TRUE(ldk_meta_parse_function_at(&state, source));
  ASSERT_TRUE(strcmp(state.functions[0].category, "Gameplay") == 0);
  u32 categorized_signature = state.functions[0].signature;
  test_comet_clear(&state);
  source = "//@node pure\nfloat float_blend(float a, float b);";
  state = (LDKMetaState){.source_path = "functions.h", .source_text = source};
  ASSERT_TRUE(ldk_meta_parse_function_at(&state, source));
  ASSERT_TRUE(strcmp(state.functions[0].category, "Math") == 0);
  ASSERT_EQ(categorized_signature, state.functions[0].signature);
  test_comet_clear(&state);

  source = "//@node context=asset_manager\n"
      "LDKAssetPrefab load(LDKAssetManager *manager, const char *path);\n";
  state = (LDKMetaState){.source_path = "functions.h", .source_text = source};
  ASSERT_TRUE(ldk_meta_parse_function_at(&state, source));
  ASSERT_EQ(state.functions[0].parameter_count, 1u);
  ASSERT_TRUE(strcmp(state.functions[0].parameters[0].type, "const char *") == 0);
  ASSERT_TRUE(strcmp(state.functions[0].context, "asset_manager") == 0);
  ASSERT_TRUE(strcmp(state.functions[0].category, "Assets") == 0);
  test_comet_clear(&state);

  source = "//@node pure output=t,r,s\nvoid decompose(Mat4 m, Vec3 *t, Quat *r, Vec3 *s);";
  state = (LDKMetaState){.source_path = "functions.h", .source_text = source};
  ASSERT_TRUE(ldk_meta_parse_function_at(&state, source));
  ASSERT_EQ(state.functions[0].parameter_count, 1u);
  ASSERT_EQ(state.functions[0].output_count, 3u);
  ASSERT_TRUE(strcmp(state.functions[0].outputs[1].type, "Quat") == 0);
  test_comet_clear(&state);

  source = "//@node pure array=qs:count,ws:count\nQuat interpolate(const Quat *qs, const float *ws, int count);";
  state = (LDKMetaState){.source_path = "functions.h", .source_text = source};
  ASSERT_TRUE(ldk_meta_parse_function_at(&state, source));
  ASSERT_EQ(state.functions[0].parameter_count, 2u);
  ASSERT_EQ(state.functions[0].native[0].count_parameter, 3u);
  ASSERT_EQ(state.functions[0].native[1].count_parameter, 3u);
  ASSERT_TRUE(state.functions[0].native[2].is_count);
  test_comet_clear(&state);

  source = "//@node category=Scene\nconst char *scene_name(u32 index);";
  state = (LDKMetaState){.source_path = "functions.h", .source_text = source};
  ASSERT_TRUE(ldk_meta_parse_function_at(&state, source));
  ASSERT_TRUE(!strcmp(state.functions[0].return_type, "const char *"));
  FILE *generated = tmpfile();
  ASSERT_TRUE(generated != NULL);
  ldk_meta_write_functions(generated, &state);
  rewind(generated);
  char generated_text[4096];
  size_t generated_size = fread(generated_text, 1, sizeof(generated_text) - 1u, generated);
  fclose(generated);
  generated_text[generated_size] = 0;
  ASSERT_TRUE(strstr(generated_text, "const char *returned = scene_name(") != NULL);
  ASSERT_TRUE(strstr(generated_text, "out->string = returned ? returned : \"\";") != NULL);
  ASSERT_TRUE(strstr(generated_text, "LDK_FIELD_STRING") != NULL);
  test_comet_clear(&state);

  source = "//@node pure\n"
      "const char *join(const char *a, const char *b, const char *c);";
  state = (LDKMetaState){.source_path = "functions.h", .source_text = source};
  ASSERT_TRUE(ldk_meta_parse_function_at(&state, source));
  ASSERT_EQ(state.functions[0].parameter_count, 3u);
  ASSERT_TRUE(state.functions[0].native[1].is_const);
  generated = tmpfile();
  ASSERT_TRUE(generated != NULL);
  ldk_meta_write_functions(generated, &state);
  rewind(generated);
  generated_size = fread(generated_text, 1, sizeof(generated_text) - 1u, generated);
  fclose(generated);
  generated_text[generated_size] = 0;
  ASSERT_TRUE(strstr(generated_text, "join(args[0].string, args[1].string, args[2].string)") != NULL);
  test_comet_clear(&state);

  source = "//@event string=a string=b\nbool notify(const char *a, const char *b);";
  state = (LDKMetaState){.source_path = "events.h", .source_text = source};
  ASSERT_TRUE(ldk_meta_parse_function_at(&state, source));
  ASSERT_TRUE(state.functions[0].event);
  ASSERT_EQ(state.functions[0].parameter_count, 2u);
  test_comet_clear(&state);

  const char *invalid[] = {
      "//@node category=\nfloat f(float x);",
      "//@node category=A category=B\nfloat f(float x);",
      "//@node category=A/B\nfloat f(float x);",
      "//@node\nfloat f(float *x);",
      "//@node output=x\nfloat f(float x);",
      "//@node input=x output=x\nfloat f(float x);",
      "//@node pure array=q:count\nQuat f(const Quat *q, float count);",
      "//@node array=q:count,q:count\nQuat f(const Quat *q, int count);",
      "//@node array=q:bad\nQuat f(const Quat *q, int count);",
      "//@node\nfloat *f(void);",
      "//@node\nconst int *f(void);",
      "//@node\nvoid f(char *text);",
      "//@node string=text\nvoid f(float text);",
      "//@node pure context=audio\nfloat f(LDKAudio *audio);",
      "//@node context=audio\nfloat f(float x);",
      "//@node\nstatic float f(float x);",
      "//@node\nfloat f(float a[]);",
      "//@node\nfloat f();",
  };
  for (u32 i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i)
  {
    state = (LDKMetaState){.source_path = "functions.h", .source_text = invalid[i]};
    ASSERT_FALSE(ldk_meta_parse_function_at(&state, invalid[i]));
    ASSERT_TRUE(state.error[0] != 0);
    test_comet_clear(&state);
  }
  return 0;
}

static int test_comet_node_directions(void)
{
  const char *source = "//@node input=offset, scale, name output=score,offset\n"
      "bool adjust(float *score, Vec3 *offset, const float *scale, "
      "const char *name);";
  LDKMetaState state = {.source_path = "nodes.h", .source_text = source};
  ASSERT_TRUE(ldk_meta_parse_function_at(&state, source));
  const LDKMetaFunction *f = &state.functions[0];
  ASSERT_EQ(f->native_count, 4u);
  ASSERT_EQ(f->parameter_count, 3u);
  ASSERT_EQ(f->output_count, 2u);
  ASSERT_EQ(f->native[0].output, 1u);
  ASSERT_EQ(f->native[0].input, 0u);
  ASSERT_EQ(f->native[1].input, 1u);
  ASSERT_EQ(f->native[1].output, 2u);
  ASSERT_TRUE(f->native[2].is_const && f->native[2].pointer);
  ASSERT_TRUE(!strcmp(f->parameters[2].type, "const char *"));
  FILE *output = tmpfile();
  ASSERT_TRUE(output != NULL);
  ldk_meta_write_functions(output, &state);
  rewind(output);
  char text[4096] = {0};
  ASSERT_TRUE(fread(text, 1u, sizeof(text) - 1u, output) > 0);
  fclose(output);
  ASSERT_TRUE(strstr(text, "out[2].vec3 = args[0].vec3;") != NULL);
  ASSERT_TRUE(strstr(text, "adjust(&out[1].f32, &out[2].vec3, "
      "&args[1].f32, args[2].string)") != NULL);
  test_comet_clear(&state);

  const char *invalid[] = {
      "//@node input=x,x\nvoid f(float x);",
      "//@node input=x\nvoid f(float x, float y);",
      "//@node output=x\nvoid f(const float *x);",
      "//@node output=bad\nvoid f(float *x);",
      "//@node output=x,x\nvoid f(float *x);",
      "//@node output=a\nvoid f(float *a, float *b);",
      "//@node array=a:n input=a,n\nvoid f(const float *a, int n);",
      "//@node array=a:n\nvoid f(float a, int n);",
      "//@node array=a:n\nvoid f(const char *a, int n);",
      "//@node array=a:n\nvoid f(const float *a, float *n);",
      "//@node array=a:n,\nvoid f(const float *a, int n);",
      "//@node out\nvoid f(float *x);",
      "//@node pure\nvoid f(float x);"};
  for (u32 i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i)
  {
    state.source_path = "invalid.h";
    state.source_text = invalid[i];
    ASSERT_FALSE(ldk_meta_parse_function_at(&state, invalid[i]));
    ASSERT_TRUE(state.error[0] != 0);
    test_comet_clear(&state);
  }
  return 0;
}

static int test_comet_node_arrays(void)
{
  const char *source = "//@node array=a:na, b:nb\n"
      "u32 sizes(const float *a, u32 na, const float *b, int nb);";
  LDKMetaState state = {.source_path = "arrays.h", .source_text = source};
  ASSERT_TRUE(ldk_meta_parse_function_at(&state, source));
  const LDKMetaFunction *f = state.functions;
  ASSERT_EQ(f->parameter_count, 2u);
  ASSERT_EQ(f->native[0].count_parameter, 2u);
  ASSERT_EQ(f->native[2].count_parameter, 4u);
  ASSERT_TRUE(f->native[1].is_count && f->native[3].is_count);
  test_comet_clear(&state);

  const char *inputs[] = {LDK_COMET_TEST_FIXTURE};
  ASSERT_TRUE(ldk_meta_catalog_read(&state, inputs, 1u, NULL));
  const LDKMetaArray *array = ldk_meta_array_find(&state, "TestCometPoints");
  ASSERT_TRUE(array && !strcmp(array->element, "Vec3"));
  ASSERT_EQ(array->capacity, 3u);
  ASSERT_TRUE(ldk_meta_array_find(&state, "LDKFunctionFloatArray") != NULL);
  ASSERT_TRUE(ldk_meta_array_find(&state, "LDKFunctionQuatArray") != NULL);
  const LDKMetaTypeInfo *type =
      ldk_meta_function_type(&state, "TestCometPoints");
  ASSERT_TRUE(type && !strcmp(type->kind, "LDK_TYPE_ARRAY_OF(LDK_FIELD_VEC3)"));
  ASSERT_EQ(state.function_count, 2u);
  ASSERT_TRUE(!strcmp(state.functions[1].return_type, "TestCometPoints"));
  test_comet_clear(&state);

  const char *invalid[] = {
      "//@array\ntypedef struct { float count; Vec3 values[2]; } Bad;",
      "//@array\ntypedef struct { u32 count; float values[0]; } Bad;",
      "//@array\ntypedef struct { u32 count; float values[9]; } Bad;",
      "//@array\ntypedef struct { u32 count; float *values; } Bad;",
      "//@array\ntypedef struct { u32 count; Missing values[2]; } Bad;"};
  for (u32 i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i)
  {
    state.source_path = "invalid.h";
    state.source_text = invalid[i];
    ASSERT_FALSE(ldk_meta_parse_arrays(&state, invalid[i]));
    test_comet_clear(&state);
  }
  return 0;
}

static int test_comet_shared_type_identity(void)
{
  const char *names[] = {"float", "u64", "Vec3", "LDKAssetPrefab"};
  for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
  {
    char kind[64], widget[64];
    const LDKMetaTypeInfo *type = ldk_meta_type_find(names[i]);
    ASSERT_TRUE(type && type->widget && type->member);
    ASSERT_TRUE(ldk_meta_kind_from_type(names[i], kind, sizeof(kind), widget, sizeof(widget)));
    ASSERT_TRUE(!strcmp(kind, type->kind));
    ASSERT_TRUE(!strcmp(widget, type->widget));
  }
  const LDKMetaTypeInfo *field = ldk_meta_type_find("XSmallstr");
  const LDKMetaTypeInfo *arg = ldk_meta_type_find("const char *");
  ASSERT_TRUE(field && arg && field->widget && arg->member);
  ASSERT_TRUE(!strcmp(field->kind, arg->kind));
  ASSERT_TRUE(!field->member && !arg->widget);
  ASSERT_TRUE(ldk_meta_type_find("float *") == NULL);
  return 0;
}

static int test_comet_generator_fixture(void)
{
  const char *inputs[] = {LDK_COMET_TEST_FIXTURE};
  ASSERT_TRUE(ldk_meta_generate_header(inputs, 1u, LDK_COMET_TEST_OUTPUT));
  FILE *fp = fopen(LDK_COMET_TEST_OUTPUT, "rb");
  ASSERT_TRUE(fp != NULL);
  char buffer[32768];
  size_t length = fread(buffer, 1u, sizeof(buffer) - 1u, fp);
  fclose(fp);
  buffer[length] = 0;
  ASSERT_TRUE(strstr(buffer, "LDK_COMPONENT_TestCometComponent") != NULL);
  ASSERT_TRUE(strstr(buffer, "LDK_SYSTEM_TestCometSystem") != NULL);
  ASSERT_TRUE(strstr(buffer, "static const u64 required_systems[]") != NULL);
  ASSERT_TRUE(strstr(buffer, "ldk_array_element_TestCometElement") != NULL);
  ASSERT_TRUE(strstr(buffer, "ldk_enum_TestCometMode") != NULL);
  ASSERT_TRUE(strstr(buffer, "test_comet_editor_callback") != NULL);
  ASSERT_TRUE(strstr(buffer, "args[0].vec3_array.count > 3u") != NULL);
  ASSERT_TRUE(strstr(buffer, "returned.count > 3u") != NULL);
  ASSERT_TRUE(strstr(buffer, "out->f32 = test_comet_blend(args[0].f32, args[1].f32)") != NULL);
  remove(LDK_COMET_TEST_OUTPUT);
  return 0;
}

static int test_comet_event_annotations(void)
{
  const char *source = "//@event\nbool test_button_pressed(u32 button, float value);\n";
  LDKMetaState state = {.source_path = "demo.c", .source_text = source};
  ASSERT_TRUE(ldk_meta_parse_function_at(&state, source));
  ASSERT_EQ(state.function_count, 1u);
  ASSERT_TRUE(state.functions[0].event);
  ASSERT_EQ(state.functions[0].parameter_count, 2u);
  ASSERT_TRUE(!strcmp(state.functions[0].parameters[0].type, "u32"));
  FILE *file = fopen(LDK_COMET_TEST_OUTPUT, "wb");
  ASSERT_TRUE(file != NULL);
  ldk_meta_write_functions(file, &state);
  fclose(file);
  file = fopen(LDK_COMET_TEST_OUTPUT, "rb");
  ASSERT_TRUE(file != NULL);
  char text[8192];
  size_t size = fread(text, 1, sizeof(text) - 1u, file);
  fclose(file);
  remove(LDK_COMET_TEST_OUTPUT);
  text[size] = 0;
  ASSERT_TRUE(strstr(text, "bool test_button_pressed(u32 ldk_event_arg_0, float ldk_event_arg_1)") != NULL);
  ASSERT_TRUE(strstr(text, "ldk_event_emit(\"test_button_pressed\"") != NULL);
  ASSERT_TRUE(strstr(text, ".event = true") != NULL);
  test_comet_clear(&state);
  const char *invalid[] = {
      "//@event\nvoid f(float v);",
      "//@event out\nbool f(float *v);",
      "//@event pure\nbool f(float v);",
      "//@event\nbool f(const char *v);"};
  for (u32 j = 0; j < sizeof(invalid) / sizeof(invalid[0]); ++j)
  {
    state = (LDKMetaState){.source_path = "demo.c", .source_text = invalid[j]};
    ASSERT_FALSE(ldk_meta_parse_function_at(&state, invalid[j]));
    test_comet_clear(&state);
  }
  return 0;
}

int main(void)
{
  STDXTestCase tests[] =
  {
    X_TEST(test_comet_reflected_fields),
    X_TEST(test_comet_hidden_opaque_fields),
    X_TEST(test_comet_unannotated_unsupported_ignored),
    X_TEST(test_comet_hidden_comment_before_field),
    X_TEST(test_comet_groups),
    X_TEST(test_comet_inspect_failures),
    X_TEST(test_comet_group_failures),
    X_TEST(test_comet_system_validation),
    X_TEST(test_comet_component_system_requirements),
    X_TEST(test_comet_component_system_annotation_failures),
    X_TEST(test_comet_editor_callback_validation),
    X_TEST(test_comet_generator_fixture),
    X_TEST(test_comet_node_annotations),
    X_TEST(test_comet_node_directions),
    X_TEST(test_comet_node_arrays),
    X_TEST(test_comet_event_annotations),
    X_TEST(test_comet_shared_type_identity),
    X_TEST(test_comet_array_element_fields_reallocation),
  };
  return x_tests_run(tests, (i32)(sizeof(tests) / sizeof(tests[0])), NULL);
}
