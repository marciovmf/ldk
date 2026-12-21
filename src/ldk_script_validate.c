#include "ldk_script_internal.h"
#include <module/ldk_asset_source.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Keep Kahn's order for tools. Edge order in the graph remains untouched. */
static bool s_validate_acyclic(const LDKScript *script, LDKScriptResult *result,
    u32 **order)
{
  if (!script->node_count) return true;
  u32 *degree = calloc(script->node_count, sizeof(*degree));
  u32 *pending = calloc(script->node_count, sizeof(*pending));
  if (!degree || !pending)
  {
    free(degree);
    free(pending);
    return ldki_script_error(result, "Cannot allocate graph validation storage.");
  }
  for (u32 j = 0; j < script->link_count; ++j)
    ++degree[ldki_script_node_index(script, script->links[j].to_node)];
  u32 count = 0;
  for (u32 i = 0; i < script->node_count; ++i)
    if (!degree[i]) pending[count++] = i;
  for (u32 i = 0; i < count; ++i)
  {
    u32 id = script->nodes[pending[i]].id;
    for (u32 j = 0; j < script->link_count; ++j)
      if (script->links[j].from_node == id)
      {
        u32 to = ldki_script_node_index(script, script->links[j].to_node);
        if (!--degree[to]) pending[count++] = to;
      }
  }
  free(degree);
  if (order && count == script->node_count)
    *order = pending;
  else
    free(pending);
  return count == script->node_count || ldki_script_error(result, "Script contains a cycle.");
}

static bool s_validate_functions(const LDKScript *script,
    LDKScriptResult *result)
{
  for (u32 i = 0; i < script->function_count; ++i)
  {
    const LDKScriptFunction *f = &script->functions[i];
    if (!f->id || f->id == UINT32_MAX || !f->name[0] ||
        !memchr(f->name, 0, sizeof(f->name)) ||
        f->input_count > LDK_FUNCTION_PARAMETER_CAPACITY ||
        f->output_count > LDK_FUNCTION_OUTPUT_CAPACITY)
      return ldki_script_error(result, "Invalid local function declaration.");
    bool imported = f->import_function_id != 0;
    if (!memchr(f->import_reference, 0, sizeof(f->import_reference)) ||
        (imported ? (!ldk_asset_reference_is_guid(f->import_reference) ||
            f->is_public || f->is_final) : f->import_reference[0] != 0))
      return ldki_script_error(result, "Invalid imported function declaration.");
    for (u32 j = 0; j < i; ++j)
      if (script->functions[j].id == f->id ||
          (!imported && !script->functions[j].import_function_id &&
           !strcmp(script->functions[j].name, f->name)) ||
          (imported && script->functions[j].import_function_id == f->import_function_id &&
           !strcmp(script->functions[j].import_reference, f->import_reference)))
        return ldki_script_error(result, "Duplicate local function.");
    for (u32 d = 0; d < 2; ++d)
    {
      const LDKScriptFunctionPort *ports = d ? f->outputs : f->inputs;
      u32 count = d ? f->output_count : f->input_count;
      for (u32 p = 0; p < count; ++p)
      {
        if (!ports[p].name[0] ||
            !memchr(ports[p].name, 0, sizeof(ports[p].name)) ||
            !ldki_script_variable_type_supported(ports[p].type))
          return ldki_script_error(result, "Invalid local function port.");
        for (u32 q = 0; q < p; ++q)
          if (!strcmp(ports[p].name, ports[q].name))
            return ldki_script_error(result, "Duplicate local function port.");
      }
    }
    u32 entries = 0, returns = 0;
    for (u32 n = 0; n < script->node_count; ++n)
      if (script->nodes[n].function_id == f->id)
      {
        if (imported) return ldki_script_error(result, "Imported function cannot own nodes.");
        entries += script->nodes[n].kind == LDK_SCRIPT_NODE_LOCAL_ENTRY;
        returns += script->nodes[n].kind == LDK_SCRIPT_NODE_LOCAL_RETURN;
      }
    if (!imported && (entries != 1 || returns != 1))
      return ldki_script_error(result, "Local function needs one Entry and one Return.");
  }
  return true;
}

/* Static call dependencies must be acyclic independently of graph links. */
static bool s_validate_calls(const LDKScript *script, LDKScriptResult *result)
{
  u32 count = script->function_count;
  if (!count) return true;
  u32 *degree = calloc(count, sizeof(*degree));
  u32 *queue = calloc(count, sizeof(*queue));
  if (!degree || !queue)
  {
    free(degree); free(queue);
    return ldki_script_error(result, "Cannot allocate local call validation.");
  }
  for (u32 n = 0; n < script->node_count; ++n)
  {
    const LDKScriptNode *node = &script->nodes[n];
    if (node->kind == LDK_SCRIPT_NODE_LOCAL_CALL && node->function_id)
      ++degree[ldk_script_function_find(script, node->callee_id) - script->functions];
  }
  u32 pending = 0;
  for (u32 i = 0; i < count; ++i)
    if (!degree[i]) queue[pending++] = i;
  for (u32 i = 0; i < pending; ++i)
    for (u32 n = 0; n < script->node_count; ++n)
    {
      const LDKScriptNode *node = &script->nodes[n];
      if (node->kind == LDK_SCRIPT_NODE_LOCAL_CALL &&
          node->function_id == script->functions[queue[i]].id)
      {
        u32 target = (u32)(ldk_script_function_find(script, node->callee_id) -
            script->functions);
        if (!--degree[target]) queue[pending++] = target;
      }
    }
  free(degree); free(queue);
  return pending == count || ldki_script_error(result, "Recursive local function calls are not supported.");
}

/* Function local variables are persistent too. Propagate the restriction
 * through private helper calls, not just direct accesses in public bodies. */
static bool s_validate_public_state(const LDKScript *script,
    LDKScriptResult *result)
{
  u32 count = script->function_count;
  if (!count) return true;
  bool *stateful = calloc(count, sizeof(*stateful));
  if (!stateful) return ldki_script_error(result, "Cannot validate public functions.");
  for (u32 i = 0; i < script->node_count; ++i)
  {
    const LDKScriptNode *n = &script->nodes[i];
    if (!n->function_id)
      continue;
    u32 owner = (u32)(ldk_script_function_find(script, n->function_id) -
                      script->functions);
    if (n->kind == LDK_SCRIPT_NODE_VARIABLE_GET ||
        n->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
      stateful[owner] = true;
    /* Asset/entity literals are resolved into the owning scene instance.
     * A public function can only use references supplied via its inputs. */
    for (u32 p = 0; p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
    {
      LDKTypeRef type;
      if (!ldk_script_node_input_type(n, p, &type) ||
          !ldki_script_reference_type(type))
        continue;
      const LDKFunctionMeta *meta =
          n->kind == LDK_SCRIPT_NODE_FUNCTION ? ldk_script_node_function(n)
          : n->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT ? ldk_script_node_event(n)
                                                     : NULL;
      const char *literal = n->literals[p];
      if (!literal[0] && meta)
        literal = ldk_script_function_input_default(meta, p);
      if (!literal || !literal[0])
        continue;
      bool linked = false;
      for (u32 j = 0; j < script->link_count; ++j)
        if (script->links[j].to_node == n->id &&
            ldk_script_node_input_index(n, script->links[j].to_pin) == p)
          linked = true;
      if (!linked)
        stateful[owner] = true;
    }
  }
  bool changed;
  do
  {
    changed = false;
    for (u32 i = 0; i < script->node_count; ++i)
    {
      const LDKScriptNode *n = &script->nodes[i];
      if (!n->function_id || n->kind != LDK_SCRIPT_NODE_LOCAL_CALL) continue;
      u32 owner = (u32)(ldk_script_function_find(script, n->function_id) - script->functions);
      u32 callee = (u32)(ldk_script_function_find(script, n->callee_id) - script->functions);
      if (stateful[callee] && !stateful[owner])
      {
        stateful[owner] = true;
        changed = true;
      }
    }
  } while (changed);
  bool ok = true;
  for (u32 i = 0; i < count; ++i)
    if (script->functions[i].is_public && stateful[i])
    {
      if (result)
        snprintf(result->error, sizeof(result->error),
            "Public function '%s' depends on persistent variables or scene "
            "references.",
            script->functions[i].name);
      ok = false;
      break;
    }
  free(stateful);
  return ok;
}

bool ldk_script_validate(const LDKScript *script, LDKScriptResult *result)
{
  return ldki_script_validate_ordered(script, result, NULL);
}

bool ldki_script_validate_ordered(const LDKScript *script,
    LDKScriptResult *result, u32 **order)
{
  if (order) *order = NULL;
  if (result) result->error[0] = 0;
  if (!ldki_script_graph_storage_valid(script))
    return ldki_script_error(result, "Invalid script graph storage.");
  if (!s_validate_functions(script, result)) return false;
  for (u32 i = 0; i < script->group_count; ++i)
  {
    const LDKScriptGroup *g = &script->groups[i];
    if (!g->id || g->id == UINT32_MAX || !memchr(g->title, 0, sizeof(g->title)) ||
        !memchr(g->description, 0, sizeof(g->description)))
      return ldki_script_error(result, "Invalid editor group.");
    for (u32 j = 0; j < i; ++j)
      if (script->groups[j].id == g->id) return ldki_script_error(result, "Duplicate editor group.");
  }
  for (u32 i = 0; i < script->variable_count; ++i)
  {
    const LDKScriptVariable *v = &script->variables[i];
    LDKFunctionValue initial;
    if (!v->id || v->id == UINT32_MAX || !v->name[0] ||
        !memchr(v->name, 0, sizeof(v->name)) ||
        ldki_script_variable_index(script, v->id) != i || !ldki_script_variable_initial(v, &initial))
      return ldki_script_error(result, "Invalid script variable or initial value.");
    if (v->function_id)
    {
      const LDKScriptFunction *owner = ldk_script_function_find(script, v->function_id);
      if (!owner || owner->import_function_id)
        return ldki_script_error(result, "Invalid variable function scope.");
    }
    for (u32 j = 0; j < i; ++j)
      if (v->function_id == script->variables[j].function_id &&
          !strcmp(v->name, script->variables[j].name))
        return ldki_script_error(result, "Duplicate script variable name.");
  }
  for (u32 i = 0; i < script->node_count; ++i)
  {
    const LDKScriptNode *n = &script->nodes[i];
    if (!n->id || n->id == UINT32_MAX || (u32)n->kind >= LDK_SCRIPT_NODE_COUNT ||
        !isfinite(n->x) || !isfinite(n->y) || !isfinite(n->value) ||
        ldki_script_node_index(script, n->id) != i)
      return ldki_script_error(result, "Invalid or duplicate script node.");
    bool local = n->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY ||
        n->kind == LDK_SCRIPT_NODE_LOCAL_RETURN || n->kind == LDK_SCRIPT_NODE_LOCAL_CALL;
    if (n->function_id && !ldk_script_function_find(script, n->function_id))
      return ldki_script_error(result, "Missing node function scope.");
    if (n->function_id && (n->kind == LDK_SCRIPT_NODE_ON_EVENT ||
        n->kind == LDK_SCRIPT_NODE_SCENE_START))
      return ldki_script_error(result, "Event handlers belong to the main graph.");
    if (local)
    {
      const LDKScriptFunction *f = ldk_script_function_find(script,
          n->kind == LDK_SCRIPT_NODE_LOCAL_CALL ? n->callee_id : n->function_id);
      LDKScriptNode copy = *n;
      if (!ldk_script_local_node_configure(&copy, f) ||
          copy.local_input_count != n->local_input_count ||
          copy.local_output_count != n->local_output_count ||
          memcmp(copy.local_inputs, n->local_inputs, sizeof(copy.local_inputs)) ||
          memcmp(copy.local_outputs, n->local_outputs, sizeof(copy.local_outputs)))
        return ldki_script_error(result, "Invalid local function reference or pin signature.");
    }
    if (n->editor_group)
    {
      u32 g = 0;
      while (g < script->group_count && script->groups[g].id != n->editor_group) ++g;
      if (g == script->group_count) return ldki_script_error(result, "Missing editor group.");
    }
    if (n->kind == LDK_SCRIPT_NODE_VARIABLE_GET || n->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
    {
      u32 v = ldki_script_variable_index(script, n->variable_id);
      if (v == script->variable_count || n->variable_type != script->variables[v].type ||
          (script->variables[v].function_id && script->variables[v].function_id != n->function_id))
        return ldki_script_error(result, "Missing variable or changed variable type.");
    }
    if (ldk_script_node_is_collection(n->kind) && !ldki_script_collection_type_valid(n->variable_type))
      return ldki_script_error(result, "Invalid collection element type.");
    if (n->sequence_count && (n->kind != LDK_SCRIPT_NODE_SEQUENCE ||
        n->sequence_count < 2u || n->sequence_count > LDK_SCRIPT_SEQUENCE_CAPACITY))
      return ldki_script_error(result, "Invalid Sequence output count.");
    if (n->input_count && (ldk_script_node_variadic_count(n) < 2u ||
        n->input_count > LDK_FUNCTION_PARAMETER_CAPACITY))
      return ldki_script_error(result, "Invalid variadic input count.");
    if (n->kind != LDK_SCRIPT_NODE_STRING && n->string[0])
      return ldki_script_error(result, "Store node inputs in literals[index].");
    if (!memchr(n->string, 0, sizeof(n->string)))
      return ldki_script_error(result, "Unterminated string constant.");
    if (n->kind == LDK_SCRIPT_NODE_FUNCTION && !ldk_script_node_function(n))
    {
      char error[256];
      snprintf(error, sizeof(error), "Unknown function or changed signature: %.127s", n->function);
      return ldki_script_error(result, error);
    }
    if ((n->kind == LDK_SCRIPT_NODE_ON_EVENT || n->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT) &&
        !ldk_script_node_event(n))
    {
      char error[256];
      snprintf(error, sizeof(error), "Unknown event or changed signature: %.127s", n->function);
      return ldki_script_error(result, error);
    }
    if (!ldki_script_split_pins_valid(n)) return ldki_script_error(result, "Invalid split pin state.");
    for (u32 p = 0; p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
    {
      LDKTypeRef type;
      if (!memchr(n->literals[p], 0, sizeof(n->literals[p])))
        return ldki_script_error(result, "Unterminated input literal.");
      if (!n->literals[p][0]) continue;
      LDKFunctionValue value;
      if (!ldk_script_node_input_type(n, p, &type) ||
          !(ldki_script_reference_type(type) ? ldki_script_reference_initial(type, n->literals[p], &value) :
              ldk_script_literal_parse(type, n->literals[p], &value)))
        return ldki_script_error(result, "Invalid node input literal.");
    }
  }
  for (u32 i = 0; i < script->link_count; ++i)
  {
    const LDKScriptLink *l = &script->links[i];
    u32 a = ldki_script_node_index(script, l->from_node), b = ldki_script_node_index(script, l->to_node);
    LDKTypeRef from_type, to_type;
    if (!l->id || l->id == UINT32_MAX || a == script->node_count ||
        b == script->node_count || a == b ||
        script->nodes[a].function_id != script->nodes[b].function_id ||
        !ldk_script_node_pin_type(&script->nodes[a], l->from_pin, true, &from_type) ||
        !ldk_script_node_pin_type(&script->nodes[b], l->to_pin, false, &to_type) ||
        !ldk_script_node_pin_visible(&script->nodes[a], l->from_pin, true) ||
        !ldk_script_node_pin_visible(&script->nodes[b], l->to_pin, false) ||
        ldk_script_node_pin_expanded(&script->nodes[a], l->from_pin) ||
        ldk_script_node_pin_expanded(&script->nodes[b], l->to_pin) || from_type != to_type)
      return ldki_script_error(result, "Invalid or incompatible script link.");
    for (u32 j = 0; j < i; ++j)
    {
      const LDKScriptLink *previous = &script->links[j];
      bool same_source = previous->from_node == l->from_node && previous->from_pin == l->from_pin;
      bool same_target = previous->to_node == l->to_node && previous->to_pin == l->to_pin;
      if (previous->id == l->id || (same_target && (same_source || to_type != LDK_FIELD_VOID)))
        return ldki_script_error(result, "Duplicate link or multiple sources for a data input.");
      if (same_source && from_type == LDK_FIELD_VOID)
        return ldki_script_error(result, "Execution output has multiple connections. Use Sequence.");
    }
  }
  return s_validate_calls(script, result) && s_validate_public_state(script, result) &&
      s_validate_acyclic(script, result, order);
}
