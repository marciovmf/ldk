#ifndef LDKI_SCRIPT_FINGERPRINT_H
#define LDKI_SCRIPT_FINGERPRINT_H

#include "ldk_script_bundle.h"
#include <stdx/stdx_string.h>
#include <stdint.h>
#include <string.h>

/* A legacy unit stores the byte count (at most 1 MiB) and raw source hash.
 * New units store a tagged 63-bit semantic fingerprint in those same fields.
 * This keeps the bundle layout/ABI unchanged and lets the new runtime read
 * existing units. Unknown fingerprint schemes must be rebuilt. */
#define LDKI_SCRIPT_SEMANTIC_TAG 0x80000000u
#define LDKI_SCRIPT_SOURCE_LIMIT (1024u * 1024u)

typedef struct LDKScriptFingerprint
{
  u32 size, hash; /* Encoded LDKScriptUnit fields, not file size. */
} LDKScriptFingerprint;

static inline void ldki_script_fingerprint_byte(u64 *h, u8 byte)
{
  *h = (*h ^ (u64)byte) * UINT64_C(1099511628211);
}

static inline void ldki_script_fingerprint_u32(u64 *h, u32 value)
{
  /* Explicit little-endian representation, independent of struct padding. */
  for (u32 i = 0; i < 4; ++i)
    ldki_script_fingerprint_byte(h, (u8)(value >> (i * 8u)));
}

static inline void ldki_script_fingerprint_string(u64 *h, const char *text)
{
  /* Include terminators so adjacent strings cannot alias each other. */
  do { ldki_script_fingerprint_byte(h, (u8)*text); } while (*text++);
}

/* Both the emitter and runtime use the same validated, parsed graph.
 * Preserve ordering (it can affect execution), IDs, all functional fields,
 * and compound pin configuration. Ignore ONLY presentation-only fields:
 * x/y, editor_group, groups, editor_next_id, and allocation capacities.
 * Derived local port information comes from the hashed function declarations.
 * No raw struct hashing: padding and unused capacity are not semantics.
 * When adding a functional field to LDKScript, update this schema as well. */
static inline LDKScriptFingerprint ldki_script_fingerprint(const LDKScript *graph)
{
  u64 h = UINT64_C(14695981039346656037);
  ldki_script_fingerprint_string(&h, "LDK script semantic v1");
  ldki_script_fingerprint_u32(&h, graph->function_count);
  for (u32 i = 0; i < graph->function_count; ++i)
  {
    const LDKScriptFunction *f = &graph->functions[i];
    ldki_script_fingerprint_u32(&h, f->id);
    ldki_script_fingerprint_string(&h, f->name);
    ldki_script_fingerprint_u32(&h, f->input_count);
    ldki_script_fingerprint_u32(&h, f->output_count);
    ldki_script_fingerprint_u32(&h, f->is_public);
    ldki_script_fingerprint_u32(&h, f->is_final);
    ldki_script_fingerprint_string(&h, f->import_reference);
    ldki_script_fingerprint_u32(&h, f->import_function_id);
    for (u32 p = 0; p < f->input_count; ++p)
    {
      ldki_script_fingerprint_string(&h, f->inputs[p].name);
      ldki_script_fingerprint_u32(&h, f->inputs[p].type);
    }
    for (u32 p = 0; p < f->output_count; ++p)
    {
      ldki_script_fingerprint_string(&h, f->outputs[p].name);
      ldki_script_fingerprint_u32(&h, f->outputs[p].type);
    }
  }
  ldki_script_fingerprint_u32(&h, graph->variable_count);
  for (u32 i = 0; i < graph->variable_count; ++i)
  {
    const LDKScriptVariable *v = &graph->variables[i];
    ldki_script_fingerprint_u32(&h, v->id);
    ldki_script_fingerprint_u32(&h, v->type);
    ldki_script_fingerprint_string(&h, v->name);
    ldki_script_fingerprint_u32(&h, v->function_id);
    ldki_script_fingerprint_string(&h, v->initial);
  }
  ldki_script_fingerprint_u32(&h, graph->node_count);
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    const LDKScriptNode *n = &graph->nodes[i];
    ldki_script_fingerprint_u32(&h, n->id);
    ldki_script_fingerprint_u32(&h, n->kind);
    if (n->kind == LDK_SCRIPT_NODE_FLOAT)
    {
      u32 bits;
      memcpy(&bits, &n->value, sizeof(bits));
      ldki_script_fingerprint_u32(&h, bits);
    }
    ldki_script_fingerprint_string(&h, n->function);
    ldki_script_fingerprint_u32(&h, n->signature);
    ldki_script_fingerprint_string(&h, n->string);
    const LDKFunctionMeta *meta = n->kind == LDK_SCRIPT_NODE_FUNCTION ?
        ldk_script_node_function(n) : n->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT ?
        ldk_script_node_event(n) : NULL;
    for (u32 p = 0; p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
    {
      const char *literal = n->literals[p];
      /* The editor may materialize special callable defaults on import/save.
       * Normalize the same fallback used by the emitter's preparation. */
      char canonical[LDK_SCRIPT_LITERAL_CAPACITY];
      if (!literal[0] && meta && p < meta->parameter_count)
      {
        const char *fallback = ldk_script_function_input_default(meta, p);
        LDKFunctionValue value;
        if (fallback && fallback[0] &&
            ldk_script_literal_parse(meta->parameters[p].type, fallback, &value) &&
            ldk_script_literal_format(&value, canonical, sizeof(canonical)))
          literal = canonical;
      }
      ldki_script_fingerprint_string(&h, literal);
    }
    ldki_script_fingerprint_u32(&h, n->variable_id);
    ldki_script_fingerprint_u32(&h, n->variable_type);
    ldki_script_fingerprint_u32(&h, n->input_count);
    ldki_script_fingerprint_u32(&h, n->sequence_count);
    ldki_script_fingerprint_u32(&h, n->function_id);
    ldki_script_fingerprint_u32(&h, n->callee_id);
    for (u32 p = 0; p < LDK_SCRIPT_SPLIT_PIN_CAPACITY; ++p)
      ldki_script_fingerprint_byte(&h, n->split_pins[p]);
  }
  ldki_script_fingerprint_u32(&h, graph->link_count);
  for (u32 i = 0; i < graph->link_count; ++i)
  {
    const LDKScriptLink *l = &graph->links[i];
    ldki_script_fingerprint_u32(&h, l->id);
    ldki_script_fingerprint_u32(&h, l->from_node);
    ldki_script_fingerprint_u32(&h, l->from_pin);
    ldki_script_fingerprint_u32(&h, l->to_node);
    ldki_script_fingerprint_u32(&h, l->to_pin);
  }
  return (LDKScriptFingerprint){LDKI_SCRIPT_SEMANTIC_TAG | ((u32)(h >> 32) & ~LDKI_SCRIPT_SEMANTIC_TAG),
      (u32)h};
}

/* The caller supplies NUL-terminated source, plus the actual byte count.
 * Old DLLs still use exact byte matching. Never accept malformed input or
 * fall back to executing stale code if the semantic parse fails. */
static inline bool ldki_script_unit_source_matches(const LDKScriptUnit *unit,
    const char *text, size_t size)
{
  if (!unit || !text || size > LDKI_SCRIPT_SOURCE_LIMIT ||
      memchr(text, 0, size) || text[size] != 0) return false;
  if (!(unit->source_size & LDKI_SCRIPT_SEMANTIC_TAG))
    return size == unit->source_size && x_cstr_hash(text) == unit->source_hash;
  LDKScript graph = {0};
  LDKScriptResult result = {0};
  bool same = ldk_script_from_tml(text, &graph, &result);
  if (same)
  {
    LDKScriptFingerprint fingerprint = ldki_script_fingerprint(&graph);
    same = fingerprint.size == unit->source_size && fingerprint.hash == unit->source_hash;
  }
  ldk_script_clear(&graph);
  return same;
}

#endif
