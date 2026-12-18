#include "ldk_script_interpreter.h"
#include "ldk_script_runtime.h"
#include "ldk_engine_internal.h"
#include <ldk.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_ecs.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool ldki_script_interpreter_init(LDKScriptExecution *execution,
    const LDKScript *script, const LDKPreparedScript *prepared,
    LDKScriptSlot *variables)
{
  execution->script = script;
  execution->prepared = prepared;
  execution->variables = variables;
  if (prepared->value_count)
  {
    execution->values = calloc(prepared->value_count, sizeof(*execution->values));
    if (!execution->values) return false;
  }
  if (prepared->argument_count)
  {
    execution->arguments = calloc(prepared->argument_count, sizeof(*execution->arguments));
    if (!execution->arguments) return false;
  }
  if (script->node_count)
  {
    execution->executed = calloc(script->node_count, sizeof(*execution->executed));
    execution->evaluated = calloc(script->node_count, sizeof(*execution->evaluated));
    execution->loop_active = calloc(script->node_count, sizeof(*execution->loop_active));
    execution->visited = calloc(script->node_count, sizeof(*execution->visited));
    execution->pending = calloc(script->node_count, sizeof(*execution->pending));
#ifdef LDK_EDITOR
    execution->debug_executed = calloc(script->node_count, sizeof(*execution->debug_executed));
    execution->debug_error = calloc(script->node_count, sizeof(*execution->debug_error));
    execution->debug_tick = 1u;
    if (!execution->debug_executed || !execution->debug_error) return false;
#endif
    if (!execution->executed || !execution->evaluated || !execution->loop_active || !execution->visited ||
        !execution->pending) return false;
  }
  return true;
}

void ldki_script_interpreter_clear(LDKScriptExecution *execution)
{
  free(execution->values);
  free(execution->arguments);
  free(execution->executed);
  free(execution->evaluated);
  free(execution->loop_active);
  free(execution->visited);
  free(execution->pending);
#ifdef LDK_EDITOR
  free(execution->debug_executed);
  free(execution->debug_error);
#endif
  *execution = (LDKScriptExecution){0};
}

#ifdef LDK_EDITOR
void ldki_script_interpreter_debug_tick(LDKScriptExecution *execution)
{
  ++execution->debug_tick;
}

LDKScriptDebugState ldki_script_interpreter_debug_node(
    const LDKScriptExecution *execution, u32 node_id)
{
  u32 i = ldki_script_node_index(execution->script, node_id);
  if (i >= execution->script->node_count) return LDK_SCRIPT_DEBUG_NONE;
  if (execution->debug_error[i]) return LDK_SCRIPT_DEBUG_ERROR;
  u64 tick = execution->debug_executed[i];
  return tick && execution->debug_tick - tick <= 15u ?
      LDK_SCRIPT_DEBUG_EXECUTED : LDK_SCRIPT_DEBUG_NONE;
}
#endif

#define S_SCRIPT_NESTING_LIMIT 64u
static bool s_step(LDKScriptExecution *execution, const LDKScriptNode *node);
static bool s_value(LDKScriptExecution *execution, u32 i, u32 pin, LDKFunctionValue *out);
static bool s_value_inner(LDKScriptExecution *execution, u32 i, u32 pin, LDKFunctionValue *out);

static bool s_node_error(LDKScriptExecution *execution, const LDKScriptNode *node,
    const char *message)
{
#ifdef LDK_EDITOR
  execution->debug_error[node - execution->script->nodes] = true;
#endif
  char error[256];
  snprintf(error, sizeof(error), "Node %u (%.127s): %s", node->id,
      node->kind == LDK_SCRIPT_NODE_FUNCTION ? node->function : ldki_script_kind_names[node->kind], message);
  return ldki_script_error(execution->result, error);
}

static LDKFunctionValue *s_values(LDKScriptExecution *execution, u32 index)
{
  return execution->values + execution->prepared->nodes[index].value_offset;
}

static LDKFunctionValue *s_args(LDKScriptExecution *execution, u32 index)
{
  return execution->arguments ? execution->arguments +
      execution->prepared->nodes[index].argument_offset : NULL;
}

static bool s_input(LDKScriptExecution *execution, const LDKScriptNode *node,
    u32 pin, LDKFunctionValue *out)
{
  const LDKPreparedScript *prepared = execution->prepared;
  const LDKPreparedScriptNode *resolved = &prepared->nodes[node - execution->script->nodes];
  u32 index = ldk_script_node_input_index(node, pin);
  if (index >= LDK_FUNCTION_PARAMETER_CAPACITY)
    return s_node_error(execution, node, "unconnected function argument");
  u32 input = resolved->inputs[index];
  if (resolved->literal_mask & (1u << index))
  {
    if (!input) return s_node_error(execution, node, "invalid input literal or unresolved reference");
    *out = prepared->literals[input - 1u];
    if (ldk_script_node_pin_expanded(node, pin))
    {
      for (u32 sub = resolved->sub_inputs[index]; sub; )
      {
        const LDKPreparedScriptLink *link = &prepared->links[sub - 1u];
        LDKFunctionValue value;
        if (!s_value(execution, link->from, link->from_pin, &value) ||
            !ldk_script_pin_value_set(out, link->to_pin, &value)) return false;
        sub = link->next_sub_input;
      }
    }
    return true;
  }
  if (!input) return s_node_error(execution, node, "unconnected function argument");
  const LDKPreparedScriptLink *link = &prepared->links[input - 1u];
  return s_value(execution, link->from, link->from_pin, out);
}

static bool s_arguments(LDKScriptExecution *execution, const LDKScriptNode *node,
    const LDKFunctionMeta *meta, LDKFunctionValue *args)
{
  for (u32 i = 0; i < meta->parameter_count; ++i)
    if (!s_input(execution, node, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + i, &args[i]))
      return false;
  return true;
}

static bool s_invoke(LDKScriptExecution *execution, const LDKScriptNode *node,
    const LDKFunctionMeta *meta, LDKFunctionValue *out)
{
  LDKFunctionValue *args = s_args(execution, (u32)(node - execution->script->nodes));
  if (!s_arguments(execution, node, meta, args)) return false;
  LDKFunctionValue results[LDK_FUNCTION_OUTPUT_CAPACITY] = {0};
  const char *error = ldki_script_runtime_invoke(node->id, meta, args, results);
  if (error) return s_node_error(execution, node, error);
  memcpy(out, results, (meta->output_count + 1u) * sizeof(*out));
  return true;
}

/* Pure outputs are valid for one evaluation, not the entire handler.
 * Advancing the generation avoids clearing every node at every step. */
static void s_invalidate_evaluated(LDKScriptExecution *execution)
{
  if (++execution->evaluation_generation == 0u)
  {
    memset(execution->evaluated, 0,
        (size_t)execution->script->node_count * sizeof(*execution->evaluated));
    execution->evaluation_generation = 1u;
  }
}

static bool s_operator_value(LDKScriptExecution *execution,
    const LDKScriptNode *node, const LDKScriptOperator *op,
    LDKFunctionValue *out)
{
  LDKFunctionValue a, b;
  if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &a))
    return false;
  if (op->unary)
  {
    const char *error = op->apply(&a, NULL, out);
    return !error || s_node_error(execution, node, error);
  }

  /* Fold left to right. Read each operand even for And/Or, and stop at
   * the first failing operation before evaluating any subsequent input. */
  u32 count = ldk_script_node_variadic_count(node);
  if (!count)
    count = 2u;
  for (u32 i = 1; i < count; ++i)
  {
    if (!s_input(execution, node, ldk_script_variadic_pin(i), &b))
      return false;
    const char *error = op->apply(&a, &b, out);
    if (error)
      return s_node_error(execution, node, error);
    if (i + 1u < count)
      a = *out;
  }
  return true;
}

static bool s_value(LDKScriptExecution *execution, u32 i, u32 pin, LDKFunctionValue *out)
{
  if (execution->depth >= S_SCRIPT_NESTING_LIMIT)
    return s_node_error(execution, &execution->script->nodes[i], "evaluation nesting limit exceeded");
  if (!s_step(execution, &execution->script->nodes[i])) return false;
  ++execution->depth;
  bool ok = s_value_inner(execution, i, ldk_script_pin_root(pin), out);
  if (ok && pin >> 8u) ok = ldk_script_pin_value_get(out, pin, out);
  --execution->depth;
  return ok;
}

static bool s_value_inner(LDKScriptExecution *execution, u32 i, u32 pin, LDKFunctionValue *out)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  if (node->kind == LDK_SCRIPT_NODE_ON_EVENT)
  {
    if (!execution->event || execution->event_node != i ||
        pin < LDK_SCRIPT_PIN_EVENT_ARGUMENT ||
        pin - LDK_SCRIPT_PIN_EVENT_ARGUMENT >= execution->event->count)
      return s_node_error(execution, node, "event parameter read outside its handler");
    *out = execution->event->args[pin - LDK_SCRIPT_PIN_EVENT_ARGUMENT];
    return true;
  }
  if (node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT)
  {
    if (!execution->executed[i])
      return s_node_error(execution, node, "Success read before event emission");
    *out = s_values(execution, i)[0];
    return true;
  }
  u32 slot = node->kind == LDK_SCRIPT_NODE_FUNCTION ? pin - LDK_SCRIPT_PIN_FUNCTION_RESULT :
      ldk_script_node_is_collection(node->kind) && pin == LDK_SCRIPT_PIN_ARRAY_AUX ? 1u : 0u;
  if (slot >= LDK_FUNCTION_OUTPUT_CAPACITY) return false;
  if (node->kind == LDK_SCRIPT_NODE_VARIABLE_GET)
  {
    *out = execution->variables[execution->prepared->nodes[i].variable_index].value;
    if (out->type == LDK_FIELD_STRING)
    {
      /* A later Set may overwrite or grow the variable's builder. */
      out->string = ldki_script_string_copy(out->string);
      if (!out->string)
        return s_node_error(execution, node, "cannot snapshot string variable");
    }
    return true;
  }
  if (execution->evaluated[i] == execution->evaluation_generation)
  {
    *out = s_values(execution, i)[slot];
    return true;
  }
  if (node->kind == LDK_SCRIPT_NODE_STRING)
  {
    *out = (LDKFunctionValue){.type = LDK_FIELD_STRING, .string = node->string};
    return true;
  }
  if (node->kind == LDK_SCRIPT_NODE_FLOAT)
  {
    *out = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = node->value};
    return true;
  }
  const LDKScriptOperator *op = ldki_script_operator(node->kind);
  if (op)
  {
    if (!s_operator_value(execution, node, op, out)) return false;
    s_values(execution, i)[0] = *out;
    execution->evaluated[i] = execution->evaluation_generation;
    return true;
  }
  if (node->kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH || node->kind == LDK_SCRIPT_NODE_FOR_RANGE ||
      node->kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY ||
      node->kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT)
  {
    if (!execution->loop_active[i])
      return s_node_error(execution, node, "iterator output read outside its Body");
    *out = s_values(execution, i)[slot];
    return true;
  }
  if (ldk_script_node_is_collection(node->kind) || ldk_script_node_is_ui(node->kind))
  {
    if (!execution->executed[i]) return s_node_error(execution, node, "output read before execution");
    *out = s_values(execution, i)[slot];
    return true;
  }
  const LDKFunctionMeta *meta = execution->prepared->nodes[i].meta;
  if (!meta) return s_node_error(execution, node, "not a data node");
  if (meta->pure)
  {
    if (!s_invoke(execution, node, meta, s_values(execution, i))) return false;
    *out = s_values(execution, i)[slot];
    execution->evaluated[i] = execution->evaluation_generation;
    return true;
  }
  if (!execution->executed[i])
    return s_node_error(execution, node, "output read before function execution");
  *out = s_values(execution, i)[slot];
  return true;
}

static bool s_execute(LDKScriptExecution *execution, u32 i);
static bool s_execute_inner(LDKScriptExecution *execution, u32 i, u32 *next_pin);

static bool s_follow(LDKScriptExecution *execution, u32 i, u32 pin)
{
  const LDKPreparedScript *prepared = execution->prepared;
  const LDKPreparedScriptNode *node = &prepared->nodes[i];
  for (u32 j = 0; j < node->output_count; ++j)
  {
    const LDKPreparedScriptLink *link = &prepared->links[prepared->outputs[node->output_start + j]];
    if (link->from_pin == pin && !s_execute(execution, link->to)) return false;
  }
  return true;
}

/* Results from a prior iteration must not satisfy a read on a branch that
 * did not run this time. Walk only execution edges, not data dependencies. */
static void s_clear_body(LDKScriptExecution *execution, u32 i)
{
  const LDKPreparedScript *prepared = execution->prepared;
  u32 count = 0;
  const LDKPreparedScriptNode *root = &prepared->nodes[i];
  for (u32 j = 0; j < root->output_count; ++j)
  {
    const LDKPreparedScriptLink *link = &prepared->links[prepared->outputs[root->output_start + j]];
    if (link->from_pin == LDK_SCRIPT_PIN_EXEC_BODY && !execution->visited[link->to])
    {
      execution->visited[link->to] = true;
      execution->pending[count++] = link->to;
    }
  }
  for (u32 j = 0; j < count; ++j)
  {
    u32 index = execution->pending[j];
    const LDKPreparedScriptNode *node = &prepared->nodes[index];
    execution->executed[index] = false;
    for (u32 k = 0; k < node->output_count; ++k)
    {
      const LDKPreparedScriptLink *link = &prepared->links[prepared->outputs[node->output_start + k]];
      if (!execution->visited[link->to])
      {
        execution->visited[link->to] = true;
        execution->pending[count++] = link->to;
      }
    }
  }
  /* Only the nodes reached by this walk need their marks cleared. */
  for (u32 j = 0; j < count; ++j)
    execution->visited[execution->pending[j]] = false;
}

static bool s_step(LDKScriptExecution *execution, const LDKScriptNode *node)
{
  if (*execution->steps >= LDKI_SCRIPT_EXECUTION_BUDGET)
    return s_node_error(execution, node, "execution budget exceeded");
  ++*execution->steps;
#ifdef LDK_EDITOR
  execution->debug_executed[node - execution->script->nodes] = execution->debug_tick;
#endif
  return true;
}

static bool s_loop_body(LDKScriptExecution *execution, u32 i, LDKFunctionValue value)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (!s_step(execution, &execution->script->nodes[i])) return false;
  s_clear_body(execution, i);
  s_invalidate_evaluated(execution);
  s_values(execution, i)[0] = value;
  execution->loop_active[i] = true;
  u32 pushed = 0;
  bool ok = true;
  if (ui)
  {
    bool array = execution->script->nodes[i].kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH;
    bool entity = !array && value.type == LDK_FIELD_ENTITY;
    u32 key = array ? s_values(execution, i)[1].uint32 :
        entity ? value.entity.index : (u32)value.int32;
    u32 keys[] = {execution->script->nodes[i].id, key, entity ? value.entity.version : 0u};
    for (; pushed < 3u; ++pushed)
      if (!ldki_script_ui_id_push(ui, keys[pushed])) { ok = false; break; }
    if (!ok) s_node_error(execution, &execution->script->nodes[i], "cannot allocate loop UI ID scope");
  }
  if (ok) ok = s_follow(execution, i, LDK_SCRIPT_PIN_EXEC_BODY);
  while (pushed) { ldk_ui_pop_id(ui); --pushed; }
  execution->loop_active[i] = false;
  return ok;
}

static bool s_collection_value_valid(LDKScriptCollection *entry, LDKFunctionValue *value)
{
  return entry && value->type == LDK_TYPE_ELEMENT(entry->type) && ldki_script_collection_payload(value) &&
      (value->type != LDK_FIELD_STRING || value->string != NULL);
}

static LDKFunctionValue s_collection_default(LDKTypeRef element)
{
  LDKFunctionValue value = {.type = element};
  if (element == LDK_FIELD_STRING) value.string = "";
  if (ldki_script_reference_type(element)) (void)ldki_script_reference_initial(element, "", &value);
  return value;
}

static bool s_collection_foreach(LDKScriptExecution *execution, u32 i, LDKScriptCollection *entry)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  if (!entry) return s_node_error(execution, node, "invalid array reference");
  const u32 count = x_array_count(entry->values);
  const size_t stride = entry->stride;
  const LDKTypeRef element = LDK_TYPE_ELEMENT(entry->type);
  s_clear_body(execution, i);
  if (!count) return true;
  if (count > LDKI_SCRIPT_EXECUTION_BUDGET - *execution->steps)
    return s_node_error(execution, node, "array iteration exceeds remaining execution budget");
  /* No borrowed storage survives execution of Body: it may resize or destroy
   * this very array. Snapshot values, not the objects referenced by handles. */
  size_t bytes = (size_t)count * stride + entry->string_bytes;
  LDKScriptRuntime *owner = ldki_script_runtime_current();
  if (bytes > LDKI_SCRIPT_COLLECTION_STORAGE_LIMIT - owner->collection_snapshot_bytes)
    return s_node_error(execution, node, "array iteration snapshot budget exceeded");
  u8 *snapshot = malloc((size_t)count * stride);
  if (!snapshot) return s_node_error(execution, node, "cannot allocate array iteration snapshot");
  if (element == LDK_FIELD_STRING)
  {
    /* Copy all bytes in one allocation. The loop may destroy its source. */
    char *text = ldki_script_string_alloc(entry->string_bytes);
    if (!text)
    {
      free(snapshot);
      return s_node_error(execution, node, "cannot snapshot string array");
    }
    const char **items = (const char **)snapshot;
    for (u32 j = 0; j < count; ++j)
    {
      const char *item = *(char **)x_array_get(entry->values, j);
      size_t length = strlen(item) + 1u;
      memcpy(text, item, length);
      items[j] = text;
      text += length;
    }
  }
  else
    memcpy(snapshot, x_array_data(entry->values), bytes);
  owner->collection_snapshot_bytes += bytes;
  bool ok = true;
  for (u32 j = 0; j < count; ++j)
  {
    LDKFunctionValue value = {.type = element};
    memcpy(ldki_script_collection_payload(&value), snapshot + (size_t)j * stride, stride);
    s_values(execution, i)[1] = (LDKFunctionValue){.type = LDK_FIELD_U32, .uint32 = j};
    if (!s_loop_body(execution, i, value)) { ok = false; break; }
  }
  free(snapshot);
  owner->collection_snapshot_bytes -= bytes;
  s_clear_body(execution, i);
  return ok;
}

/* Array elements outlive dispatch. Copy before replacing the old value. */
static bool s_collection_store(LDKScriptCollection *entry, u32 at,
    LDKFunctionValue *value, bool replace)
{
  u32 count = entry ? x_array_count(entry->values) : 0u;
  if (!s_collection_value_valid(entry, value) ||
      (replace ? at >= count : at > count || count >= entry->limit))
    return false;
  void *payload = ldki_script_collection_payload(value);
  char *copy = NULL, *old = NULL;
  size_t total = entry->string_bytes;
  if (value->type == LDK_FIELD_STRING)
  {
    if (replace)
    {
      old = *(char **)x_array_get(entry->values, at);
      total -= strlen(old) + 1u;
    }
    size_t bytes = strlen(value->string) + 1u;
    size_t slots = (size_t)(replace ? count : count + 1u) * entry->stride;
    if (bytes > LDKI_SCRIPT_COLLECTION_STORAGE_LIMIT - slots - total)
      return false;
    copy = malloc(bytes);
    if (!copy)
      return false;
    memcpy(copy, value->string, bytes);
    payload = &copy;
    total += bytes;
  }
  if (replace)
  {
    memcpy(x_array_get(entry->values, at), payload, entry->stride);
    free(old);
  }
  else if ((at == count ? x_array_add(entry->values, payload) :
      x_array_insert(entry->values, payload, at)) != XARRAY_OK)
  {
    free(copy);
    return false;
  }
  entry->string_bytes = total;
  return true;
}

static bool s_collection_execute(LDKScriptExecution *execution, u32 i)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  LDKFunctionValue *out = s_values(execution, i);
  if (node->kind == LDK_SCRIPT_NODE_ARRAY_CREATE)
  {
    out[0] = ldki_script_collection_create(node->variable_type);
    return out[0].uint64 != 0 || s_node_error(execution, node, "cannot create array");
  }
  LDKFunctionValue ref;
  if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &ref)) return false;
  LDKScriptCollection *entry = ref.type == node->variable_type ? ldki_script_collection_find(&ref) : NULL;
  if (node->kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH) return s_collection_foreach(execution, i, entry);
  LDKFunctionValue value, index;
  bool indexed = node->kind == LDK_SCRIPT_NODE_ARRAY_INSERT || node->kind == LDK_SCRIPT_NODE_ARRAY_REMOVE ||
      node->kind == LDK_SCRIPT_NODE_ARRAY_GET || node->kind == LDK_SCRIPT_NODE_ARRAY_SET;
  bool writes = node->kind == LDK_SCRIPT_NODE_ARRAY_INSERT || node->kind == LDK_SCRIPT_NODE_ARRAY_SET ||
      node->kind == LDK_SCRIPT_NODE_ARRAY_ADD;
  if (indexed && !s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_B, &index)) return false;
  if (writes && !s_input(execution, node, indexed ? LDK_SCRIPT_PIN_EXTRA_ARGUMENT : LDK_SCRIPT_PIN_FLOAT_B, &value)) return false;
  u32 count = entry ? x_array_count(entry->values) : 0u;
  u32 at = indexed ? index.uint32 : count;
  bool ok = false;
  switch (node->kind)
  {
  case LDK_SCRIPT_NODE_ARRAY_DESTROY: ok = ldki_script_collection_destroy(entry); break;
  case LDK_SCRIPT_NODE_ARRAY_IS_ALIVE: ok = entry != NULL; break;
  case LDK_SCRIPT_NODE_ARRAY_COUNT:
    out[0] = (LDKFunctionValue){.type = LDK_FIELD_U32, .uint32 = count};
    return true;
  case LDK_SCRIPT_NODE_ARRAY_CLEAR:
    if (entry) { ldki_script_collection_clear(entry); ok = true; }
    break;
  case LDK_SCRIPT_NODE_ARRAY_ADD: case LDK_SCRIPT_NODE_ARRAY_INSERT:
    ok = s_collection_store(entry, at, &value, false);
    break;
  case LDK_SCRIPT_NODE_ARRAY_REMOVE:
    if (entry && at < count)
    {
      if (LDK_TYPE_ELEMENT(entry->type) == LDK_FIELD_STRING)
      {
        char *text = *(char **)x_array_get(entry->values, at);
        entry->string_bytes -= strlen(text) + 1u;
        free(text);
      }
      x_array_delete_at(entry->values, at);
      ok = true;
    }
    break;
  case LDK_SCRIPT_NODE_ARRAY_GET:
    out[0] = s_collection_default(LDK_TYPE_ELEMENT(node->variable_type));
    ok = entry && at < count;
    if (ok && out[0].type == LDK_FIELD_STRING)
    {
      out[0].string = ldki_script_string_copy(*(char **)x_array_get(entry->values, at));
      if (!out[0].string)
        return s_node_error(execution, node, "cannot snapshot array element");
    }
    else if (ok)
      memcpy(ldki_script_collection_payload(&out[0]), x_array_get(entry->values, at), entry->stride);
    out[1] = (LDKFunctionValue){.type = LDK_FIELD_BOOL, .boolean = ok};
    return true;
  case LDK_SCRIPT_NODE_ARRAY_SET:
    ok = s_collection_store(entry, at, &value, true);
    break;
  default: return s_node_error(execution, node, "unknown array operation");
  }
  out[0] = (LDKFunctionValue){.type = LDK_FIELD_BOOL, .boolean = ok};
  return true;
}

static bool s_entity_matches(LDKEntityRegistry *registry, LDKEntity entity,
    bool filter, u32 component)
{
  LDKEntityInfo *info = ldk_entity_info_get(registry, entity);
  return info && !(info->internal_flags & (LDK_ENTITY_INTERNAL_EDITOR | LDK_ENTITY_INTERNAL_PENDING_DELETE)) &&
      (!filter || ldk_entity_component_has(registry, entity, component));
}

static bool s_for_each_entity(LDKScriptExecution *execution, u32 i)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  bool filter = node->kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT;
  LDKFunctionValue component = {0};
  if (filter && !s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &component)) return false;
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  if (!registry) return s_node_error(execution, node, "entity registry unavailable");
  LDKEntity *entities = NULL;
  u32 count = 0, capacity = 0;
  bool ok = true;
  LDKEntityIterator iterator = ldk_entity_iterator_begin(registry);
  LDKEntity entity;
  while (ldk_entity_iterator_next(&iterator, &entity))
  {
    if (!s_step(execution, node)) { ok = false; break; }
    if (!s_entity_matches(registry, entity, filter, component.uint32)) continue;
    if (count == LDKI_SCRIPT_EXECUTION_BUDGET)
    {
      ok = s_node_error(execution, node, "entity iteration budget exceeded");
      break;
    }
    if (count == capacity)
    {
      u32 next = capacity ? capacity * 2u : 64u;
      LDKEntity *grown = realloc(entities, (size_t)next * sizeof(*entities));
      if (!grown) { ok = s_node_error(execution, node, "cannot allocate entity snapshot"); break; }
      entities = grown;
      capacity = next;
    }
    entities[count++] = entity;
  }
  ldk_entity_iterator_end(&iterator);
  for (u32 j = 0; ok && j < count; ++j)
  {
    if (!s_entity_matches(registry, entities[j], filter, component.uint32)) continue;
    ok = s_loop_body(execution, i, (LDKFunctionValue){.type = LDK_FIELD_ENTITY, .entity = entities[j]});
  }
  free(entities);
  return ok;
}

static bool s_execute(LDKScriptExecution *execution, u32 i)
{
  if (execution->depth >= S_SCRIPT_NESTING_LIMIT)
    return s_node_error(execution, &execution->script->nodes[i], "execution nesting limit exceeded");
  ++execution->depth;
  bool ok = true;
  const LDKPreparedScript *prepared = execution->prepared;
  for (;;)
  {
    u32 pin = LDK_SCRIPT_PIN_EXEC_OUT;
    if (!s_execute_inner(execution, i, &pin)) { ok = false; break; }
    const LDKPreparedScriptNode *node = &prepared->nodes[i];
    u32 next = 0, count = 0;
    for (u32 j = 0; j < node->output_count; ++j)
    {
      const LDKPreparedScriptLink *link = &prepared->links[prepared->outputs[node->output_start + j]];
      if (link->from_pin == pin)
      {
        next = link->to;
        ++count;
      }
    }
    if (count != 1u)
    {
      if (count) ok = s_follow(execution, i, pin);
      break;
    }
    i = next;
  }
  --execution->depth;
  return ok;
}

/* Containers own the body and unwind the native UI stack on every exit. */
static bool s_ui_execute(LDKScriptExecution *execution, u32 i)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  LDKUIContext *ui = ldki_script_ui_context();
  if (!ui) return s_node_error(execution, node, "Game UI nodes require Scene.UI");
  LDKFunctionValue args[4] = {0};
  const u32 pins[] = {LDK_SCRIPT_PIN_FLOAT_A, LDK_SCRIPT_PIN_FLOAT_B,
      LDK_SCRIPT_PIN_EXTRA_ARGUMENT, LDK_SCRIPT_PIN_EXTRA_ARGUMENT + 1u};
  for (u32 p = 0; p < 4u; ++p)
  {
    LDKTypeRef type;
    if (ldki_script_ui_pin_type(node->kind, pins[p], false, &type) &&
        !s_input(execution, node, pins[p], &args[p])) return false;
  }
  if (node->kind == LDK_SCRIPT_NODE_UI_WINDOW && ui->current_window)
    return s_node_error(execution, node, "nested UI windows are not supported");
  if ((node->kind == LDK_SCRIPT_NODE_UI_PANEL || node->kind == LDK_SCRIPT_NODE_UI_SCROLLVIEW ||
      node->kind == LDK_SCRIPT_NODE_UI_COMBO) && !ui->current_layout)
    return s_node_error(execution, node, "UI item requires an active window or layout");
  if (!ldki_script_ui_node_push(ui, node->id)) return s_node_error(execution, node, "cannot allocate UI ID scope");
  u32 layouts = x_array_ldk_ui_layout_count(ui->layout_stack);
  if (layouts + 4u >= LDK_UI_LAYOUT_STACK_CAPACITY)
  {
    ldki_script_ui_node_pop(ui);
    return s_node_error(execution, node, "UI layout nesting limit exceeded");
  }
  u32 windows = x_array_ldk_ui_window_stack_entry_count(ui->window_stack);
  u32 areas = x_array_ldk_ui_area_stack_entry_count(ui->area_stack);
  u32 scrolls = x_array_ldk_ui_scrollview_stack_entry_count(ui->scrollview_stack);
  LDKFontInstance *previous_font = ui->font;
  rgba32 previous_color = ui->theme.colors[LDK_UI_COLOR_TEXT];
  bool ok = true, body = true;
  LDKFunctionValue *out = s_values(execution, i);
  switch (node->kind)
  {
  case LDK_SCRIPT_NODE_UI_WINDOW:
  {
    Vec4 rect = args[1].vec4;
    if (!isfinite(rect.x) || !isfinite(rect.y) || !isfinite(rect.z) || !isfinite(rect.w) ||
        rect.z <= 0.0f || rect.w <= 0.0f) { ok = false; break; }
    u32 flags = args[2].boolean ? LDK_UI_WINDOW_TITLE_BAR : LDK_UI_WINDOW_NONE;
    flags |= args[3].boolean ? LDK_UI_WINDOW_NO_BG : LDK_UI_WINDOW_BORDER;
    ldk_ui_begin_window_fixed(ui, args[0].string, (LDKUIRect){rect.x, rect.y, rect.z, rect.w}, flags);
    ok = x_array_ldk_ui_window_stack_entry_count(ui->window_stack) == windows + 1u &&
        x_array_ldk_ui_layout_count(ui->layout_stack) == layouts + 1u;
    break;
  }
  case LDK_SCRIPT_NODE_UI_HORIZONTAL:
    ldk_ui_begin_horizontal(ui);
    ok = x_array_ldk_ui_layout_count(ui->layout_stack) == layouts + 1u;
    break;
  case LDK_SCRIPT_NODE_UI_VERTICAL:
    ldk_ui_begin_vertical(ui);
    ok = x_array_ldk_ui_layout_count(ui->layout_stack) == layouts + 1u;
    break;
  case LDK_SCRIPT_NODE_UI_PANEL:
    body = ldk_ui_begin_area(ui, args[0].string, args[1].boolean);
    *out = (LDKFunctionValue){.type = LDK_FIELD_BOOL, .boolean = body};
    ok = x_array_ldk_ui_area_stack_entry_count(ui->area_stack) == areas + 1u &&
        (!body || x_array_ldk_ui_layout_count(ui->layout_stack) == layouts + 1u);
    break;
  case LDK_SCRIPT_NODE_UI_SCROLLVIEW:
  {
    Vec2 p = args[0].vec2;
    if (!isfinite(p.x) || !isfinite(p.y)) { ok = false; break; }
    u32 flags = LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED;
    if (args[1].boolean) flags |= LDK_UI_SCROLL_HORIZONTAL;
    LDKUIPoint next = ldk_ui_begin_scrollview(ui, (LDKUIPoint){p.x, p.y}, flags);
    *out = (LDKFunctionValue){.type = LDK_FIELD_VEC2, .vec2 = {next.x, next.y}};
    ok = x_array_ldk_ui_scrollview_stack_entry_count(ui->scrollview_stack) == scrolls + 1u;
    break;
  }
  case LDK_SCRIPT_NODE_UI_FONT:
  {
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    LDKAssetFontData *font = assets ? ldk_asset_manager_font_get(assets, args[0].font) : NULL;
    float height = args[1].f32;
    if (!font || !font->face || !isfinite(height) || height < 6.0f || height > 96.0f)
    { ok = false; break; }
    LDKFontInstance *instance = ldk_ttf_get_instance(font->face, height, NULL);
    if (!instance) { ok = false; break; }
    ui->font = instance;
    break;
  }
  case LDK_SCRIPT_NODE_UI_TEXT_COLOR:
    ui->theme.colors[LDK_UI_COLOR_TEXT] = args[0].uint32;
    break;
  case LDK_SCRIPT_NODE_UI_COMBO:
  {
    LDKScriptCollection *entry = ldki_script_collection_find(&args[0]);
    u32 count = entry ? x_array_count(entry->values) : 0u;
    /* UI list limit is independent of the collection storage limit. */
    if (!entry || count > 4096u) { ok = false; break; }
    u32 selected = args[1].uint32;
    if (count)
    {
      const char **items = malloc((size_t)count * sizeof(*items));
      if (!items) { ok = false; break; }
      for (u32 j = 0; j < count; ++j) items[j] = *(char **)x_array_get(entry->values, j);
      if (selected >= count) selected = 0;
      selected = ldk_ui_combo_box(ui, items, count, selected);
      free(items);
    }
    else selected = UINT32_MAX;
    *out = (LDKFunctionValue){.type = LDK_FIELD_U32, .uint32 = selected};
    body = false;
    break;
  }
  default: ok = false; break;
  }
  /* A style scope has no layout item of its own. Do not leak its ID override
   * into the first child's invocation. The ID scope itself remains active. */
  ui->stable_next_item_id = false;
  execution->executed[i] = ok;
  if (node->kind != LDK_SCRIPT_NODE_UI_COMBO) s_clear_body(execution, i);
  if (ok && body)
  {
    ok = s_follow(execution, i, LDK_SCRIPT_PIN_EXEC_BODY);
    ui->has_next_width = ui->has_next_height = false;
    ui->has_next_min_size = ui->has_next_weight = false;
    ui->next_disabled = ui->next_focus = false;
  }
  /* End only scopes that were actually opened. A failed Body cannot leave
   * the parent window or layout unbalanced. */
  switch (node->kind)
  {
  case LDK_SCRIPT_NODE_UI_WINDOW:
    if (x_array_ldk_ui_window_stack_entry_count(ui->window_stack) > windows) ldk_ui_end_window(ui);
    break;
  case LDK_SCRIPT_NODE_UI_HORIZONTAL:
    if (x_array_ldk_ui_layout_count(ui->layout_stack) > layouts) ldk_ui_end_horizontal(ui);
    break;
  case LDK_SCRIPT_NODE_UI_VERTICAL:
    if (x_array_ldk_ui_layout_count(ui->layout_stack) > layouts) ldk_ui_end_vertical(ui);
    break;
  case LDK_SCRIPT_NODE_UI_PANEL:
    if (x_array_ldk_ui_area_stack_entry_count(ui->area_stack) > areas) ldk_ui_end_area(ui);
    break;
  case LDK_SCRIPT_NODE_UI_SCROLLVIEW:
    if (x_array_ldk_ui_scrollview_stack_entry_count(ui->scrollview_stack) > scrolls) ldk_ui_end_scrollview(ui);
    break;
  default: break;
  }
  ui->font = previous_font;
  ui->theme.colors[LDK_UI_COLOR_TEXT] = previous_color;
  ldki_script_ui_node_pop(ui);
  if (ok) return true;
  if (execution->result && execution->result->error[0]) return false;
  return s_node_error(execution, node, "invalid UI scope arguments or unavailable native UI scope");
}

static bool s_execute_inner(LDKScriptExecution *execution, u32 i, u32 *next_pin)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  if (!s_step(execution, node)) return false;
  s_invalidate_evaluated(execution);
  if (node->kind == LDK_SCRIPT_NODE_PRINT)
  {
    LDKFunctionValue value;
    if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &value)) return false;
    ldk_log_info("[Script] Print: %.9g\n", (double)value.f32);
  }
  else if (node->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
  {
    LDKFunctionValue value;
    if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &value)) return false;
    u32 index = execution->prepared->nodes[i].variable_index;
    if (!ldki_script_slot_set(&execution->variables[index], value))
      return s_node_error(execution, node, "cannot store script variable");
  }
  else if (node->kind == LDK_SCRIPT_NODE_SEQUENCE)
  {
    u32 count = node->sequence_count ? node->sequence_count : 2u;
    for (u32 p = 0; p < count; ++p)
      if (!s_follow(execution, i, LDK_SCRIPT_PIN_SEQUENCE_FIRST + p)) return false;
    *next_pin = 0;
  }
  else if (node->kind == LDK_SCRIPT_NODE_BRANCH)
  {
    LDKFunctionValue condition;
    if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &condition)) return false;
    *next_pin = condition.boolean ? LDK_SCRIPT_PIN_EXEC_OUT : LDK_SCRIPT_PIN_EXEC_FALSE;
    return true;
  }
  else if (ldk_script_node_is_ui(node->kind))
  {
    if (!s_ui_execute(execution, i)) return false;
  }
  else if (ldk_script_node_is_collection(node->kind))
  {
    if (!s_collection_execute(execution, i)) return false;
    execution->executed[i] = true;
  }
  else if (node->kind == LDK_SCRIPT_NODE_FOR_RANGE)
  {
    LDKFunctionValue first, end;
    if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &first) ||
        !s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_B, &end)) return false;
    s_clear_body(execution, i);
    for (i32 index = first.int32; index < end.int32; ++index)
      if (!s_loop_body(execution, i, (LDKFunctionValue){.type = LDK_FIELD_I32, .int32 = index})) return false;
    s_clear_body(execution, i);
  }
  else if (node->kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY || node->kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT)
  {
    s_clear_body(execution, i);
    if (!s_for_each_entity(execution, i)) return false;
    s_clear_body(execution, i);
  }
  else if (node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT)
  {
    const LDKFunctionMeta *meta = execution->prepared->nodes[i].meta;
    if (!meta) return s_node_error(execution, node, "unknown event or changed signature");
    LDKFunctionValue *args = s_args(execution, i);
    if (!s_arguments(execution, node, meta, args)) return false;
    /* Success means queued, not delivered. The Event System owns the copy
     * and dispatches it at the next safe simulation boundary. */
    bool success = ldk_event_emit(meta->name, meta->signature, args, meta->parameter_count);
    s_values(execution, i)[0] = (LDKFunctionValue){.type = LDK_FIELD_BOOL, .boolean = success};
    execution->executed[i] = true;
  }
  else if (node->kind == LDK_SCRIPT_NODE_FUNCTION)
  {
    const LDKFunctionMeta *meta = execution->prepared->nodes[i].meta;
    if (!meta || meta->pure || !s_invoke(execution, node, meta, s_values(execution, i))) return false;
    execution->executed[i] = true;
  }
  return true;
}

bool ldki_script_interpreter_run(LDKScriptExecution *execution, u32 entry,
    const LDKTypedEvent *event, u32 *steps, LDKScriptResult *result)
{
  LDKUIContext *ui = ldki_script_ui_context();
  const LDKScript *script = execution->script;
  /* Keep allocated storage; only validity state must be reset. Outputs
   * cannot be read before their producer executes/evaluates this entry. */
  memset(execution->executed, 0, (size_t)script->node_count * sizeof(*execution->executed));
  s_invalidate_evaluated(execution);
  memset(execution->loop_active, 0, (size_t)script->node_count * sizeof(*execution->loop_active));
  execution->depth = 0;
  execution->result = result;
  execution->steps = steps;
  execution->event_node = entry;
  execution->event = event;
  bool ui_entry = ui != NULL && !strcmp(event->name, LDK_EVENT_SCENE_UI_NAME);
  bool pushed = !ui_entry || ldki_script_ui_id_push(ui, script->nodes[entry].id);
  bool executed = pushed ? s_execute(execution, entry) :
      s_node_error(execution, &script->nodes[entry], "cannot allocate UI entry scope");
  if (ui_entry && pushed)
  {
    ldk_ui_pop_id(ui);
    ui->has_next_width = ui->has_next_height = false;
    ui->has_next_min_size = ui->has_next_weight = false;
    ui->next_disabled = ui->next_focus = false;
  }
  execution->event = NULL;
  execution->result = NULL;
  execution->steps = NULL;
  return executed;
}
