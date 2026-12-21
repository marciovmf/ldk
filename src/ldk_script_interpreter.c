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
  if (script->node_count)
  {
    execution->storage = calloc(script->node_count, sizeof(*execution->storage));
    if (!execution->storage) return false;
  }
  size_t value_count = 0, argument_count = 0;
  for (u32 i = 0; i < script->node_count; ++i)
  {
    LDKScriptNodeKind kind = script->nodes[i].kind;
    const LDKFunctionMeta *meta = prepared->nodes[i].meta;
    u32 values = 0, arguments = 0;
    if (kind == LDK_SCRIPT_NODE_FUNCTION || kind == LDK_SCRIPT_NODE_TRIGGER_EVENT)
    {
      values = kind == LDK_SCRIPT_NODE_FUNCTION ? meta->output_count + 1u : 1u;
      arguments = meta->parameter_count;
    }
    else if (ldk_script_node_is_collection(kind))
      values = kind == LDK_SCRIPT_NODE_ARRAY_GET || kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH ? 2u : 1u;
    else if (kind == LDK_SCRIPT_NODE_FOR_RANGE || kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY ||
        kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT || ldki_script_operator(kind) ||
        ldk_script_node_is_ui(kind))
      values = 1u;
    if (value_count > SIZE_MAX - values || argument_count > SIZE_MAX - arguments)
      return false;
    execution->storage[i] = (LDKScriptNodeStorage){value_count, argument_count};
    value_count += values;
    argument_count += arguments;
  }
  if (value_count)
  {
    execution->values = calloc(value_count, sizeof(*execution->values));
    if (!execution->values) return false;
  }
  if (argument_count)
  {
    execution->arguments = calloc(argument_count, sizeof(*execution->arguments));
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
  free(execution->storage);
  free(execution->literals);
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
  return execution->values + execution->storage[index].value_offset;
}

static LDKFunctionValue *s_args(LDKScriptExecution *execution, u32 index)
{
  return execution->arguments ? execution->arguments +
      execution->storage[index].argument_offset : NULL;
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
    if (!input || execution->literals[input - 1u].type == LDK_FIELD_VOID)
      return s_node_error(execution, node, "invalid input literal or unresolved reference");
    *out = execution->literals[input - 1u];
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
  if (execution->depth >= LDKI_SCRIPT_NESTING_LIMIT)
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

typedef struct ScriptScopeExecution
{
  LDKScriptExecution *execution;
  u32 index;
  bool loop;
} ScriptScopeExecution;

static bool s_scope_step(void *user)
{
  ScriptScopeExecution *scope = user;
  return s_step(scope->execution, &scope->execution->script->nodes[scope->index]);
}

static LDKCompiledScriptError s_scope_body(void *user)
{
  ScriptScopeExecution *scope = user;
  LDKScriptExecution *execution = scope->execution;
  u32 i = scope->index;
  if (scope->loop)
  {
    s_clear_body(execution, i);
    s_invalidate_evaluated(execution);
    execution->loop_active[i] = true;
  }
  else
    execution->executed[i] = true;
  bool ok = s_follow(execution, i, LDK_SCRIPT_PIN_EXEC_BODY);
  if (scope->loop) execution->loop_active[i] = false;
  return (LDKCompiledScriptError){execution->script->nodes[i].id, ok ? NULL : "scope body failed"};
}

static bool s_builtin_arguments(LDKScriptExecution *execution,
    const LDKScriptNode *node, LDKFunctionValue *args)
{
  for (u32 p = 0; p < 4u; ++p)
  {
    u32 pin = ldk_script_variadic_pin(p);
    LDKTypeRef type;
    if (ldk_script_node_pin_type(node, pin, false, &type) &&
        !s_input(execution, node, pin, &args[p])) return false;
  }
  return true;
}

static bool s_builtin_execute(LDKScriptExecution *execution, u32 i)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  LDKFunctionValue args[4] = {0};
  if (ldk_script_node_is_ui(node->kind) && !ldki_script_ui_context())
    return s_node_error(execution, node, "Game UI nodes require Scene.UI");
  if (!s_builtin_arguments(execution, node, args)) return false;
  bool loop = node->kind == LDK_SCRIPT_NODE_FOR_RANGE ||
      node->kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY ||
      node->kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT ||
      node->kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH;
  if (loop || ldk_script_node_is_ui(node->kind))
  {
    ScriptScopeExecution scope = {execution, i, loop};
    if (node->kind != LDK_SCRIPT_NODE_UI_COMBO) s_clear_body(execution, i);
    LDKCompiledScriptError error = ldki_script_scope_execute(node->id,
        node->kind, node->variable_type, args, s_values(execution, i),
        execution->steps, s_scope_body, &scope, s_scope_step);
    if (loop) s_clear_body(execution, i);
    else execution->executed[i] = !error.message;
    if (!error.message) return true;
    if (execution->result && execution->result->error[0]) return false;
    return s_node_error(execution, node, error.message);
  }
  const char *error = ldki_script_collection_execute(node->kind,
      node->variable_type, args, s_values(execution, i));
  if (error) return s_node_error(execution, node, error);
  execution->executed[i] = true;
  return true;
}

static bool s_execute(LDKScriptExecution *execution, u32 i)
{
  if (execution->depth >= LDKI_SCRIPT_NESTING_LIMIT)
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
  else if (ldk_script_node_is_ui(node->kind) || ldk_script_node_is_collection(node->kind) ||
      node->kind == LDK_SCRIPT_NODE_FOR_RANGE || node->kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY ||
      node->kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT)
  {
    if (!s_builtin_execute(execution, i)) return false;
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
