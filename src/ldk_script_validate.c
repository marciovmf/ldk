#include "ldk_script_internal.h"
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
    for (u32 j = 0; j < i; ++j)
      if (!strcmp(v->name, script->variables[j].name))
        return ldki_script_error(result, "Duplicate script variable name.");
  }
  for (u32 i = 0; i < script->node_count; ++i)
  {
    const LDKScriptNode *n = &script->nodes[i];
    if (!n->id || n->id == UINT32_MAX || (u32)n->kind >= LDK_SCRIPT_NODE_COUNT ||
        !isfinite(n->x) || !isfinite(n->y) || !isfinite(n->value) ||
        ldki_script_node_index(script, n->id) != i)
      return ldki_script_error(result, "Invalid or duplicate script node.");
    if (n->editor_group)
    {
      u32 g = 0;
      while (g < script->group_count && script->groups[g].id != n->editor_group) ++g;
      if (g == script->group_count) return ldki_script_error(result, "Missing editor group.");
    }
    if (n->kind == LDK_SCRIPT_NODE_VARIABLE_GET || n->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
    {
      u32 v = ldki_script_variable_index(script, n->variable_id);
      if (v == script->variable_count || n->variable_type != script->variables[v].type)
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
  return s_validate_acyclic(script, result, order);
}
