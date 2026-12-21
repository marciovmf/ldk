#include "ldk_script_internal.h"
#include <stdlib.h>

void ldki_script_prepared_clear(LDKPreparedScript *prepared)
{
  free(prepared->nodes);
  free(prepared->links);
  free(prepared->outputs);
  free(prepared->literals);
  free(prepared->entries);
  *prepared = (LDKPreparedScript){0};
}

static bool s_prepare_literals(const LDKScript *script,
    LDKPreparedScript *prepared)
{
  u32 capacity = 0;
  for (u32 i = 0; i < script->node_count; ++i)
  {
    const LDKScriptNode *node = &script->nodes[i];
    LDKPreparedScriptNode *resolved = &prepared->nodes[i];
    bool callable = node->kind == LDK_SCRIPT_NODE_FUNCTION ||
        node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT;
    u32 count = callable ? resolved->meta->parameter_count :
        LDK_FUNCTION_PARAMETER_CAPACITY;
    for (u32 p = 0; p < count; ++p)
    {
      if (resolved->inputs[p]) continue;
      LDKTypeRef type;
      if (callable) type = resolved->meta->parameters[p].type;
      else if (!ldk_script_node_input_type(node, p, &type)) continue;
      /* Matrices and dual quaternions were link-only in older scripts. Keep
       * missing, unsplit arguments invalid unless a literal was authored. */
      u32 pin = callable || node->kind == LDK_SCRIPT_NODE_LOCAL_CALL ||
          node->kind == LDK_SCRIPT_NODE_LOCAL_RETURN ?
          LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + p : ldk_script_variadic_pin(p);
      if ((type == LDK_FIELD_MAT2 || type == LDK_FIELD_MAT3 || type == LDK_FIELD_MAT4 ||
          type == LDK_FIELD_QUATDUAL) && !node->literals[p][0] &&
          !ldk_script_node_pin_expanded(node, pin)) continue;
      const char *fallback = callable ?
          ldk_script_function_input_default(resolved->meta, p) : NULL;
      /* Preserve the error for an unconnected reference without a selection. */
      if (!fallback && !ldk_script_literal_default(type) &&
          !(ldki_script_reference_type(type) && node->literals[p][0])) continue;
      resolved->literal_mask |= 1u << p;
      const char *literal = node->literals[p];
      if (fallback && !literal[0]) literal = fallback;
      if (prepared->literal_count == UINT32_MAX) return false;
      if (prepared->literal_count == capacity)
      {
        u32 next = capacity < 16u ? 16u :
            capacity > UINT32_MAX / 2u ? UINT32_MAX : capacity * 2u;
        LDKPreparedScriptLiteral *grown = ldki_script_reserve_array(prepared->literals,
            &capacity, next, sizeof(*grown));
        if (!grown) return false;
        prepared->literals = grown;
      }
      prepared->literals[prepared->literal_count++] = (LDKPreparedScriptLiteral){type, literal};
      resolved->inputs[p] = prepared->literal_count;
    }
  }
  return true;
}

bool ldki_script_prepare(const LDKScript *script, LDKPreparedScript *prepared)
{
  if (script->node_count)
  {
    prepared->nodes = calloc(script->node_count, sizeof(*prepared->nodes));
    prepared->entries = calloc(script->node_count, sizeof(*prepared->entries));
    if (!prepared->nodes || !prepared->entries) return false;
  }
  if (script->link_count)
  {
    prepared->links = calloc(script->link_count, sizeof(*prepared->links));
    if (!prepared->links) return false;
  }
  for (u32 i = 0; i < script->node_count; ++i)
  {
    const LDKScriptNode *node = &script->nodes[i];
    LDKPreparedScriptNode *resolved = &prepared->nodes[i];
    if (node->kind == LDK_SCRIPT_NODE_VARIABLE_GET ||
        node->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
      resolved->variable_index = ldki_script_variable_index(script, node->variable_id);
    switch (node->kind)
    {
    case LDK_SCRIPT_NODE_FUNCTION:
      resolved->meta = ldk_script_node_function(node);
      if (!resolved->meta || resolved->meta->parameter_count > LDK_FUNCTION_PARAMETER_CAPACITY ||
          resolved->meta->output_count >= LDK_FUNCTION_OUTPUT_CAPACITY) return false;
      break;
    case LDK_SCRIPT_NODE_TRIGGER_EVENT:
      resolved->meta = ldk_script_node_event(node);
      if (!resolved->meta) return false;
      break;
    case LDK_SCRIPT_NODE_ON_EVENT:
      resolved->meta = ldk_script_node_event(node);
      if (!resolved->meta) return false;
      prepared->entries[prepared->entry_count++] = i;
      break;
    case LDK_SCRIPT_NODE_SCENE_START:
      resolved->meta = ldki_event_lifecycle_metadata_find(LDK_EVENT_SCENE_START_NAME);
      if (!resolved->meta) return false;
      prepared->entries[prepared->entry_count++] = i;
      break;
    default:
      break;
    }
  }
  for (u32 j = 0; j < script->link_count; ++j)
  {
    const LDKScriptLink *link = &script->links[j];
    LDKPreparedScriptLink *resolved = &prepared->links[j];
    resolved->from = ldki_script_node_index(script, link->from_node);
    resolved->to = ldki_script_node_index(script, link->to_node);
    resolved->from_pin = link->from_pin;
    resolved->to_pin = link->to_pin;
    LDKTypeRef type;
    if (!ldk_script_node_pin_type(&script->nodes[resolved->from], link->from_pin, true, &type))
      return false;
    resolved->execution = type == LDK_FIELD_VOID;
    if (resolved->execution)
      ++prepared->nodes[resolved->from].output_count;
    else
    {
      u32 index = ldk_script_node_input_index(&script->nodes[resolved->to], link->to_pin);
      if (index >= LDK_FUNCTION_PARAMETER_CAPACITY) return false;
      if (!(link->to_pin >> 8u)) prepared->nodes[resolved->to].inputs[index] = j + 1u;
    }
  }
  /* Member inputs are sparse; retain saved link order without a full table
   * of every possible member for every argument of every node. */
  for (u32 j = script->link_count; j > 0; --j)
  {
    LDKPreparedScriptLink *link = &prepared->links[j - 1u];
    if (link->execution || !(link->to_pin >> 8u)) continue;
    u32 index = ldk_script_node_input_index(&script->nodes[link->to], link->to_pin);
    u32 *head = &prepared->nodes[link->to].sub_inputs[index];
    link->next_sub_input = *head;
    *head = j;
  }
  u32 output_start = 0;
  for (u32 i = 0; i < script->node_count; ++i)
  {
    LDKPreparedScriptNode *node = &prepared->nodes[i];
    node->output_start = output_start;
    output_start += node->output_count;
    node->output_count = 0;
  }
  if (output_start)
  {
    prepared->outputs = calloc(output_start, sizeof(*prepared->outputs));
    if (!prepared->outputs) return false;
  }
  /* Keep only execution edges in saved fan-out order. */
  for (u32 j = 0; j < script->link_count; ++j)
  {
    const LDKPreparedScriptLink *link = &prepared->links[j];
    if (!link->execution) continue;
    LDKPreparedScriptNode *from = &prepared->nodes[link->from];
    prepared->outputs[from->output_start + from->output_count++] = j;
  }
  return s_prepare_literals(script, prepared);
}
