#include "ldk_script_bundle.h"
#include "ldk_script_fingerprint.h"
#include "tool/script/ldk_script_catalog.h"
#include <stdx/stdx_string.h>

static bool s_controller_active;
static u32 s_controller_calls[64];
static u32 s_controller_keys[64];
static bool s_controller_key_valid[64];

/* The controller has one call site per local function. Match the emitted
 * contextual host keys to the original node IDs used by the mock. */
static bool s_controller_keys_prepare(const LDKScript *graph)
{
  memset(s_controller_key_valid, 0, sizeof(s_controller_key_valid));
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    const LDKScriptNode *node = &graph->nodes[i];
    if (node->kind != LDK_SCRIPT_NODE_FUNCTION) continue;
    if (node->id >= sizeof(s_controller_keys) / sizeof(s_controller_keys[0]))
      return false;
    u32 key = node->id;
    if (node->function_id)
    {
      u32 call_id = 0;
      for (u32 j = 0; j < graph->node_count; ++j)
      {
        const LDKScriptNode *call = &graph->nodes[j];
        if (call->kind != LDK_SCRIPT_NODE_LOCAL_CALL ||
            call->callee_id != node->function_id) continue;
        if (call_id || call->function_id) return false;
        call_id = call->id;
      }
      if (!call_id) return false;
      key = ((call_id * 16777619u) ^ node->id) * 16777619u;
      if (!key) key = 1u;
    }
    for (u32 j = 0; j < sizeof(s_controller_keys) / sizeof(s_controller_keys[0]); ++j)
      if (s_controller_key_valid[j] && s_controller_keys[j] == key)
        return false;
    s_controller_keys[node->id] = key;
    s_controller_key_valid[node->id] = true;
  }
  return true;
}

/* The offline catalog has schemas but no engine function pointers. Exercise
 * the emitted control flow, argument packing and result pins with a mock host.
 */
static const char *s_controller_invoke(u32 id, const char *name, u32 signature,
    const LDKFunctionValue *args, LDKFunctionValue *results)
{
  u32 original = 0;
  for (; original < sizeof(s_controller_keys) / sizeof(s_controller_keys[0]); ++original)
    if (s_controller_key_valid[original] && s_controller_keys[original] == id)
      break;
  id = original;
  const LDKFunctionMeta *meta = ldki_script_lookup(name);
  if (!meta || meta->event || meta->signature != signature ||
      id >= sizeof(s_controller_calls) / sizeof(s_controller_calls[0]))
    return "invalid controller callable";
  ++s_controller_calls[id];
  for (u32 p = 0; p < meta->parameter_count; ++p)
    if (!args || args[p].type != meta->parameters[p].type)
      return "invalid controller argument";
  memset(results, 0, LDK_FUNCTION_OUTPUT_CAPACITY * sizeof(*results));
  results[0].type = meta->return_type;
  for (u32 p = 0; p < meta->output_count; ++p)
    results[p + 1u].type = meta->outputs[p].type;
  switch (id)
  {
  case 15:
    results[0].vec2 = (Vec2){0.25f, 0.125f};
    break;
  case 17:
    results[0].boolean = s_controller_active;
    break;
  case 19:
    results[0].vec2 = (Vec2){0.5f, 0.125f};
    break;
  case 21:
  case 25:
    results[0].vec2 = vec2_add(args[0].vec2, args[1].vec2);
    break;
  case 27:
  case 53:
    results[0].f32 = float_clamp(args[0].f32, args[1].f32, args[2].f32);
    break;
  case 32:
    if (s_controller_active)
      results[0].vec2 = (Vec2){1.0f, 0.5f};
    break;
  case 35:
    results[0].quat = quat_id();
    break;
  case 36:
    if (args[1].vec3.x != (s_controller_active ? 1.0f : 0.0f) ||
        args[1].vec3.y != 0.0f ||
        args[1].vec3.z != (s_controller_active ? -0.5f : 0.0f))
      return "incorrect split input";
    results[0].vec3 = args[1].vec3;
    break;
  case 37:
    results[0].f32 = vec3_len2(args[0].vec3);
    break;
  case 48:
    if (meta->output_count != 1 || meta->outputs[0].type != LDK_FIELD_QUAT)
      return "unexpected output schema";
    results[0].boolean = true;
    results[1].quat = quat_id();
    break;
  case 50:
    results[0].quat = quat_id();
    break;
  case 54:
    if (args[0].quat.w != 1.0f)
      return "incorrect out parameter";
    results[0].quat = quat_id();
    break;
  case 56:
    results[0].boolean = s_controller_active;
    break;
  case 59:
    results[0].boolean = !s_controller_active;
    break;
  case 58:
  case 61:
    if (args[0].boolean != (id == 61))
      return "incorrect branch";
    break;
  default:
    break;
  }
  return NULL;
}

static bool s_controller(const LDKScriptUnit *unit, const LDKScript *graph)
{
  const LDKCompiledScript *code = unit->native;
  if (!code || code->entry_count != 2u || !unit->bind ||
      !s_controller_keys_prepare(graph))
    return false;
  void *state = malloc(code->state_size);
  if (!state)
    return false;
  code->initialize(state);
  const LDKCompiledScriptHost host = {.invoke = s_controller_invoke,
      .pin_get = ldk_script_pin_value_get,
      .pin_set = ldk_script_pin_value_set};
  bool ok = true;
  for (u32 j = 0; ok && j < code->entry_count; ++j)
  {
    const LDKCompiledScriptEntry *entry = &code->entries[j];
    LDKTypedEvent event = {.signature = entry->signature};
    snprintf(event.name, sizeof(event.name), "%s", entry->name);
    if (!strcmp(entry->name, LDK_EVENT_SCENE_START_NAME))
    {
      memset(s_controller_calls, 0, sizeof(s_controller_calls));
      LDKCompiledScriptError error =
          entry->run(state, &event, NULL, NULL, &host, NULL);
      if (error.message)
        fprintf(stderr, "Controller start node %u: %s\n", error.node_id, error.message);
      ok = !error.message;
      for (u32 id = 3; ok && id <= 12; ++id)
        ok = s_controller_calls[id] == 1;
    }
    else if (!strcmp(entry->name, LDK_EVENT_SCENE_UPDATE_NAME))
    {
      event.count = 1u;
      event.args[0] = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = 0.25f};
      for (u32 k = 0; ok && k < 2; ++k)
      {
        s_controller_active = k != 0;
        memset(s_controller_calls, 0, sizeof(s_controller_calls));
        LDKCompiledScriptError error =
            entry->run(state, &event, NULL, NULL, &host, NULL);
        if (error.message)
          fprintf(
              stderr, "Controller node %u: %s\n", error.node_id, error.message);
        LDKFunctionValue value;
        ok = !error.message && s_controller_calls[30] == 1 &&
             s_controller_calls[47] == k && s_controller_calls[48] == k &&
             s_controller_calls[55] == k && s_controller_calls[58] == k &&
             s_controller_calls[61] == 1u - k &&
             code->read(state, 300, &value) && value.type == LDK_FIELD_VEC2 &&
             fabsf(value.vec2.x - (k ? 1.0f : 0.25f)) < 0.00001f;
      }
    }
    else
      ok = false;
  }
  free(state);
  return ok;
}

static struct
{
  float values[16], array[2];
  u32 count, array_count, windows;
  bool resolved_asset, resolved_literal;
} s_scopes;

static void s_scopes_print(float value, void *user)
{
  (void)user;
  if (s_scopes.count < 16u)
    s_scopes.values[s_scopes.count++] = value;
}

static bool s_scopes_resolve(void *user, u32 id, LDKTypeRef type,
    const char *reference, LDKFunctionValue *out)
{
  (void)user;
  if (id == 71 && type == LDK_FIELD_ASSET_PREFAB && !reference[0])
  {
    s_scopes.resolved_asset = true;
    *out = (LDKFunctionValue){.type = type, .prefab.h = {42u, 1u}};
    return true;
  }
  if (!id && type == LDK_FIELD_ENTITY &&
      !strcmp(reference, "missing_entity_for_native_test"))
    s_scopes.resolved_literal = true;
  return false;
}

static const char *s_scopes_collection(u32 kind, LDKTypeRef type,
    const LDKFunctionValue *args, LDKFunctionValue *out)
{
  if (type != LDK_TYPE_COLLECTION_OF(LDK_FIELD_FLOAT))
    return "wrong collection type";
  if (kind == LDK_SCRIPT_NODE_ARRAY_CREATE)
  {
    s_scopes.array_count = 0;
    out[0] = (LDKFunctionValue){.type = type, .uint64 = 1u};
    return NULL;
  }
  if (args[0].type != type || args[0].uint64 != 1u)
    return "wrong collection token";
  if (kind == LDK_SCRIPT_NODE_ARRAY_ADD && s_scopes.array_count < 2u &&
      args[1].type == LDK_FIELD_FLOAT)
    s_scopes.array[s_scopes.array_count++] = args[1].f32;
  else if (kind == LDK_SCRIPT_NODE_ARRAY_CLEAR)
    s_scopes.array_count = 0;
  else
    return "unexpected collection operation";
  out[0] = (LDKFunctionValue){.type = LDK_FIELD_BOOL, .boolean = true};
  return NULL;
}

static LDKCompiledScriptError s_scopes_scope(u32 id, u32 kind, LDKTypeRef type,
    const LDKFunctionValue *args, LDKFunctionValue *out, u32 *steps,
    LDKCompiledScriptBody body, void *user)
{
  (void)steps;
  if (kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH)
  {
    if (args[0].type != type || args[0].uint64 != 1u ||
        s_scopes.array_count != 2u)
      return (LDKCompiledScriptError){id, "wrong iteration input"};
    float snapshot[2];
    memcpy(snapshot, s_scopes.array, sizeof(snapshot));
    for (u32 j = 0; j < 2u; ++j)
    {
      out[0] = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = snapshot[j]};
      out[1] = (LDKFunctionValue){.type = LDK_FIELD_U32, .uint32 = j};
      LDKCompiledScriptError error = body(user);
      if (error.message)
        return error;
    }
    return (LDKCompiledScriptError){0};
  }
  if (kind == LDK_SCRIPT_NODE_FOR_RANGE)
  {
    for (i32 j = args[0].int32; j < args[1].int32; ++j)
    {
      out[0] = (LDKFunctionValue){.type = LDK_FIELD_I32, .int32 = j};
      LDKCompiledScriptError error = body(user);
      if (error.message)
        return error;
    }
    return (LDKCompiledScriptError){0};
  }
  if (kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY ||
      kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT)
  {
    bool filter = kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT;
    if (filter && (args[0].type != LDK_FIELD_U32 || args[0].uint32 != 1u))
      return (LDKCompiledScriptError){id, "wrong component filter"};
    for (u32 j = 0; j < (filter ? 1u : 2u); ++j)
    {
      out[0] = (LDKFunctionValue){.type = LDK_FIELD_ENTITY, .entity = {j, 1u}};
      LDKCompiledScriptError error = body(user);
      if (error.message)
        return error;
    }
    return (LDKCompiledScriptError){0};
  }
  if (kind == LDK_SCRIPT_NODE_UI_WINDOW)
  {
    if (s_scopes.windows)
      return (LDKCompiledScriptError){id, "nested UI windows"};
    ++s_scopes.windows;
    LDKCompiledScriptError error = body(user);
    --s_scopes.windows;
    return error;
  }
  if (kind == LDK_SCRIPT_NODE_UI_HORIZONTAL && s_scopes.windows)
    return body(user);
  return (LDKCompiledScriptError){id, "unexpected scope"};
}

static const char *s_scopes_invoke(u32 id, const char *name, u32 signature,
    const LDKFunctionValue *args, LDKFunctionValue *out)
{
  (void)id;
  const LDKFunctionMeta *meta = ldki_script_lookup(name);
  if (!meta || meta->signature != signature ||
      strcmp(name, "ldk_script_ui_progress") || !s_scopes.windows ||
      args[0].type != LDK_FIELD_FLOAT || args[0].f32 != 0.5f)
    return "unexpected scope callable";
  out[0] = (LDKFunctionValue){.type = LDK_FIELD_VOID};
  return NULL;
}

static bool s_check_scopes(const LDKScriptUnit *unit)
{
  const LDKCompiledScript *code = unit->native;
  if (!code || !code->resolve || code->entry_count != 4u)
    return false;
  void *state = malloc(code->state_size);
  if (!state)
    return false;
  memset(&s_scopes, 0, sizeof(s_scopes));
  code->initialize(state);
  LDKFunctionValue value;
  bool ok = code->read(state, 70, &value) &&
            value.type == LDK_TYPE_ARRAY_OF(LDK_FIELD_U32) &&
            value.u32_array.count == 3u && value.u32_array.values[2] == 33u &&
            code->resolve(state, s_scopes_resolve, NULL) &&
            s_scopes.resolved_asset && s_scopes.resolved_literal &&
            code->read(state, 71, &value) && value.prefab.h.index == 42u;
  const LDKCompiledScriptHost host = {.invoke = s_scopes_invoke,
      .collection = s_scopes_collection,
      .scope = s_scopes_scope};
  for (u32 j = 0; ok && j < code->entry_count; ++j)
  {
    const LDKCompiledScriptEntry *entry = &code->entries[j];
    LDKTypedEvent event = {.signature = entry->signature};
    snprintf(event.name, sizeof(event.name), "%s", entry->name);
    if (!strcmp(entry->name, LDK_EVENT_SCENE_START_NAME))
    {
      static const float expected[] = {3, 0, 5, 1, 1, 2, 3, 99};
      ok = !entry->run(state, &event, s_scopes_print, NULL, &host, NULL)
                .message &&
           s_scopes.count == 8u &&
           !memcmp(s_scopes.values, expected, sizeof(expected)) &&
           code->read(state, 70, &value) && value.u32_array.count == 2u &&
           value.u32_array.values[0] == 7u && value.u32_array.values[1] == 8u;
    }
    else if (!strcmp(entry->name, LDK_EVENT_SCENE_STOP_NAME))
    {
      static const float expected[] = {77, 77, 66};
      s_scopes.count = 0;
      ok = !entry->run(state, &event, s_scopes_print, NULL, &host, NULL)
                .message &&
           s_scopes.count == 3u &&
           !memcmp(s_scopes.values, expected, sizeof(expected));
    }
    else
    {
      bool ui = !strcmp(entry->name, LDK_EVENT_SCENE_UI_NAME);
      if (!ui && strcmp(entry->name, LDK_EVENT_SCENE_UPDATE_NAME))
      {
        ok = false;
        break;
      }
      event.count = 1u;
      event.args[0] = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = 0.25f};
      s_scopes.count = 0;
      ok = !entry->run(state, &event, s_scopes_print, NULL, &host, NULL)
                .message &&
           !s_scopes.windows && s_scopes.count == (ui ? 2u : 1u) &&
           s_scopes.values[0] == (ui ? 44.0f : 55.0f) &&
           (!ui || s_scopes.values[1] == 88.0f);
      event.args[0].f32 = 1.0f;
      LDKCompiledScriptError error =
          entry->run(state, &event, s_scopes_print, NULL, &host, NULL);
      ok = ok && error.message && error.node_id == (ui ? 21u : 27u) &&
           !s_scopes.windows;
    }
  }
  free(state);
  return ok;
}

static bool s_check(const LDKScriptUnit *unit)
{
  char *text = NULL;
  size_t size = 0;
  LDKScript graph = {0};
  LDKScriptResult result = {0};
  bool ok = ldk_meta_read_file(unit->path, &text, &size) &&
            ldki_script_unit_source_matches(unit, text, size) &&
            ldk_script_from_tml(text, &graph, &result);
  if (ok)
    ok = unit->native && unit->bind && unit->native->initialize && unit->native->read;
  if (ok && strstr(unit->path, "/third_person_controller.script"))
    ok = s_controller(unit, &graph);
  if (ok && !strcmp(unit->path, "src/tests/ldk_script_scopes.script"))
    ok = s_check_scopes(unit);
  if (ok && !strcmp(unit->path, "src/tests/ldk_script_emission.script"))
  {
    void *state = unit->native ? malloc(unit->native->state_size) : NULL;
    ok = state && unit->bind;
    if (ok)
    {
      LDKFunctionValue value = {.type = LDK_FIELD_FLOAT, .f32 = 23.5f};
      unit->native->initialize(state);
      ok = unit->bind(state, 70, &value) &&
           unit->native->read(state, 70, &value) && value.f32 == 23.5f &&
           !unit->bind(state, 71, &value);
    }
    free(state);
  }
  if (!ok)
    fprintf(stderr, "Script unit failed: %s %s\n", unit->path, result.error);
  ldk_script_clear(&graph);
  free(text);
  return ok;
}

int main(int argc, char **argv)
{
  if (argc < 3)
    return 1;
  const char **inputs = calloc((size_t)argc, sizeof(*inputs));
  if (!inputs)
    return 1;
  for (int i = 1; i < argc; ++i)
    inputs[i] = argv[i];
  const LDKScriptBundle *bundle = ldk_scripts_get();
  bool ok = bundle && bundle->abi == LDKI_SCRIPT_BUNDLE_ABI && bundle->units &&
            bundle->units[0] &&
            ldki_script_catalog_open(inputs + 2, (u32)argc - 2u, inputs + 1, 1);
  if (ok)
  {
    for (u32 i = 0; bundle->units[i]; ++i)
      if (!s_check(bundle->units[i]))
        ok = false;
    ldki_script_catalog_close();
  }
  free(inputs);
  return ok ? 0 : 1;
}
