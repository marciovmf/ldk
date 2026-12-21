#include "ldk_script_internal.h"
#include "ldk_value_serialization.h"
#include <stdx/stdx_tml.h>
#include <stdx/stdx_string.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool s_read_id(const TMLDocument *doc, const TMLNode *node,
    const char *name, u32 *out)
{
  i64 v;
  if (!tml_node_get_i64(doc, node, name, &v) || v <= 0 || v >= UINT32_MAX)
    return false;
  *out = (u32)v;
  return true;
}

static bool s_read_type(const TMLDocument *doc, const TMLNode *node,
    const char *name, const char *element_name, i64 version, LDKTypeRef *out)
{
  i64 raw;
  if (!tml_node_get_i64(doc, node, name, &raw) || raw < 0 || raw > UINT32_MAX)
    return false;
  LDKTypeRef type;
  if (version == 3)
  {
    /* Frozen on-disk IDs from the removed LDKFunctionType enum. */
    static const LDKTypeRef legacy[] = {
        LDK_FIELD_VOID, LDK_FIELD_FLOAT, LDK_FIELD_BOOL, LDK_FIELD_U32,
        LDK_FIELD_ENTITY, LDK_FIELD_VEC3, LDK_FIELD_ASSET_PREFAB, LDK_FIELD_STRING,
        LDK_FIELD_I32, LDK_FIELD_VEC2, LDK_FIELD_VEC4, LDK_FIELD_QUAT,
        LDK_FIELD_QUATDUAL, LDK_FIELD_MAT2, LDK_FIELD_MAT3, LDK_FIELD_MAT4,
        LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT), LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT), LDK_FIELD_U64,
    };
    if ((u64)raw >= sizeof(legacy) / sizeof(legacy[0])) return false;
    type = legacy[raw];
  }
  else
  {
    type = (LDKTypeRef)raw;
    if (type == LDK_FIELD_ARRAY)
    {
      i64 element;
      if (!tml_node_get_i64(doc, node, element_name, &element) ||
          element < 0 || element > LDK_FIELD_QUATDUAL) return false;
      type = LDK_TYPE_ARRAY_OF(element);
    }
    else if (type == LDK_FIELD_COLLECTION && version >= 8)
    {
      i64 element;
      if (!tml_node_get_i64(doc, node, element_name, &element) || element < 0 ||
          element > LDK_FIELD_QUATDUAL) return false;
      type = LDK_TYPE_COLLECTION_OF(element);
      if (!ldki_script_collection_type_valid(type)) return false;
    }
    else if (raw > LDK_FIELD_QUATDUAL || tml_node_find_entry(doc, node, element_name))
      return false;
  }
  if (!ldki_script_variable_type_supported(type)) return false;
  *out = type;
  return true;
}

static bool s_read_float(const TMLDocument *doc, const TMLNode *node,
    const char *name, float *out)
{
  return ldki_tml_value_read(doc, tml_node_find_entry(doc, node, name),
      LDK_FIELD_FLOAT, NULL, out, true);
}

/* Adapt the temporary invocation storage to the native reflected codec.
 * Strings use the shared TML string encoding directly: their call buffer
 * intentionally has a different capacity/layout from XSmallstr. */
static void *s_literal_storage(LDKFunctionValue *value)
{
  switch (value->type)
  {
  case LDK_FIELD_BOOL: return &value->boolean;
  case LDK_FIELD_FLOAT: return &value->f32;
  case LDK_FIELD_I32: return &value->int32;
  case LDK_FIELD_U32: return &value->uint32;
  case LDK_FIELD_U64: return &value->uint64;
  case LDK_FIELD_VEC2: return &value->vec2;
  case LDK_FIELD_VEC3: return &value->vec3;
  case LDK_FIELD_VEC4: return &value->vec4;
  case LDK_FIELD_QUAT: return &value->quat;
  default: return NULL;
  }
}

static bool s_format_array(XStrBuilder *builder, const LDKFunctionValue *value)
{
  LDKFieldType element = LDK_TYPE_ELEMENT(value->type);
  const void *values;
  size_t stride;
  u32 count;
  switch (element)
  {
#define X(T, kind, member, array) \
  case kind: \
    values = value->array.values; \
    stride = sizeof(T); \
    count = value->array.count; \
    break;
    LDK_FUNCTION_ARRAY_TYPES(X)
#undef X
  default:
    return false;
  }
  if (!count || count > LDK_FUNCTION_ARRAY_CAPACITY)
    return false;
  const char *separator = ldk_script_type_member_count(element) ? "; " : ", ";
  for (u32 i = 0; i < count; ++i)
  {
    if (i)
      x_strbuilder_append(builder, separator);
    if (!ldki_value_write_text(builder, element, (const char *)values + i * stride))
      return false;
  }
  return true;
}

bool ldk_script_literal_format(const LDKFunctionValue *value, char *out, size_t capacity)
{
  if (!value || !out || !capacity) return false;
  if (value->type == LDK_FIELD_STRING)
  {
    if (!value->string) return false;
    size_t length = strlen(value->string);
    if (length >= capacity) return false;
    memmove(out, value->string, length + 1u);
    return true;
  }
  if (value->type == LDK_FIELD_MAT2 || value->type == LDK_FIELD_MAT3 ||
      value->type == LDK_FIELD_MAT4 || value->type == LDK_FIELD_QUATDUAL)
  {
    char text[LDK_SCRIPT_LITERAL_CAPACITY];
    size_t used = 0;
    u32 count = ldk_script_type_member_count(value->type);
    for (u32 i = 0; i < count; ++i)
    {
      LDKFunctionValue member;
      if (!ldk_script_pin_value_get(value, ldk_script_pin_child(1u, i), &member)) return false;
      for (u32 j = 0; j < ldk_script_type_member_count(member.type); ++j)
      {
        LDKFunctionValue component;
        if (!ldk_script_pin_value_get(&member, ldk_script_pin_child(1u, j), &component) ||
            !isfinite(component.f32)) return false;
        int n = snprintf(text + used, sizeof(text) - used, "%s%.9g", used ? ", " : "", (double)component.f32);
        if (n < 0 || (size_t)n >= sizeof(text) - used) return false;
        used += (size_t)n;
      }
    }
    if (used >= capacity) return false;
    memcpy(out, text, used + 1u);
    return true;
  }
  LDKFunctionValue native = *value;
  const void *storage = s_literal_storage(&native);
  bool array = LDK_TYPE_KIND(value->type) == LDK_FIELD_ARRAY;
  if (!storage && !array) return false;
  XStrBuilder *builder = x_strbuilder_create();
  if (!builder) return false;
  bool ok = array ? s_format_array(builder, value) :
      ldki_value_write_text(builder, LDK_TYPE_KIND(value->type), storage);
  size_t size = x_strbuilder_length(builder);
  LDKFunctionValue parsed;
  if (ok && size && size < capacity &&
      ldk_script_literal_parse(value->type, x_strbuilder_to_string(builder), &parsed))
    memcpy(out, x_strbuilder_to_string(builder), size + 1u);
  else ok = false;
  x_strbuilder_destroy(builder);
  return ok;
}

static bool s_read_literal(const TMLDocument *doc, const TMLEntry *entry,
    LDKTypeRef type, i64 version, XStrBuilder *builder, char *out, size_t capacity)
{
  LDKFunctionValue value = {.type = type};
  void *storage = s_literal_storage(&value);
  if (version < 4 || !storage)
  {
    TMLString text;
    if (!ldki_tml_read_string(entry, capacity - 1u, &text)) return false;
    memcpy(out, text.data, text.size);
    out[text.size] = 0;
    return true;
  }
  if (!ldki_tml_value_read(doc, entry, LDK_TYPE_KIND(type), NULL, storage, true))
    return false;
  x_strbuilder_clear(builder);
  if (!ldki_value_write_text(builder, LDK_TYPE_KIND(type), storage)) return false;
  const char *text = x_strbuilder_to_string(builder);
  size_t size = x_strbuilder_length(builder);
  if (size >= capacity) return false;
  memcpy(out, text, size);
  out[size] = 0;
  return true;
}

/* A short-lived output-only v10 writer used split_outputs_N bitsets and
 * flat member IDs starting at 256 + root * 4. Import those graphs without
 * rewriting the original compound-pin format. */
static bool s_read_output_only_splits(const TMLDocument *doc, const TMLNode *child,
    i64 version, LDKScriptNode *node, bool *found)
{
  for (u32 word = 0; word < LDK_SCRIPT_SPLIT_PIN_CAPACITY / 32u; ++word)
  {
    char key[24];
    snprintf(key, sizeof(key), "split_outputs_%u", word);
    if (!tml_node_find_entry(doc, child, key)) continue;
    *found = true;
    i64 mask;
    if (version != 10 || !tml_node_get_i64(doc, child, key, &mask) ||
        mask < 0 || mask > UINT32_MAX) return false;
    for (u32 bit = 0; bit < 32u; ++bit)
      if (((u32)mask & (1u << bit)) &&
          !ldk_script_node_pin_expand(node, word * 32u + bit, true, true)) return false;
  }
  return true;
}

static bool s_migrate_output_only_links(LDKScript *script)
{
  for (u32 i = 0; i < script->link_count; ++i)
  {
    LDKScriptLink *link = &script->links[i];
    if (link->from_pin < 256u) continue;
    u32 offset = link->from_pin - 256u;
    u32 root = offset / 4u;
    u32 member = offset % 4u;
    u32 index = ldki_script_node_index(script, link->from_node);
    if (!root || root >= LDK_SCRIPT_SPLIT_PIN_CAPACITY ||
        index >= script->node_count ||
        !ldk_script_node_pin_expanded(&script->nodes[index], root)) return false;
    LDKTypeRef type;
    u32 pin = ldk_script_pin_child(root, member);
    if (!pin || !ldk_script_node_pin_type(&script->nodes[index], pin, true, &type)) return false;
    link->from_pin = pin;
  }
  /* The original design has no connectable expanded parent. When only
   * the parent is wired, collapse it; when both parent and members are
   * wired, refuse the migration rather than lose a connection. */
  for (u32 i = 0; i < script->link_count; ++i)
  {
    const LDKScriptLink *link = &script->links[i];
    if (link->from_pin >= 256u) continue;
    u32 index = ldki_script_node_index(script, link->from_node);
    if (index >= script->node_count) return false;
    LDKScriptNode *node = &script->nodes[index];
    if (!ldk_script_node_pin_expanded(node, link->from_pin)) continue;
    for (u32 j = 0; j < script->link_count; ++j)
      if (script->links[j].from_node == link->from_node &&
          script->links[j].from_pin >= 256u &&
          ldk_script_pin_root(script->links[j].from_pin) == link->from_pin) return false;
    if (!ldk_script_node_pin_expand(node, link->from_pin, true, false)) return false;
  }
  return true;
}

bool ldk_script_from_tml(const char *text, LDKScript *out, LDKScriptResult *result)
{
  return ldki_script_from_tml_ordered(text, out, result, NULL);
}

bool ldki_script_from_tml_ordered(const char *text, LDKScript *out,
    LDKScriptResult *result, u32 **order)
{
  if (order) *order = NULL;
  if (!text || !out) return ldki_script_error(result, "Invalid script arguments.");
  TMLParseResult parsed = tml_parse(text);
  if (!parsed.ok)
  {
    char error[256];
    snprintf(error, sizeof(error), "TML parse error at %u:%u: %.200s",
        parsed.line, parsed.column, parsed.error);
    return ldki_script_error(result, error);
  }
  const TMLDocument *doc = parsed.document;
  const TMLNode *root = tml_root_node_at(doc, 0);
  LDKScript *script = calloc(1, sizeof(*script));
  if (!script)
  {
    tml_document_free(parsed.document);
    return ldki_script_error(result, "Cannot allocate script graph.");
  }
  i64 version;
  bool output_only_splits = false, compound_splits = false;
  bool obsolete_input = false;
  const LDKScriptNode *unresolved = NULL;
  bool ok = root && doc->root_node_count == 1 &&
      strcmp(root->name.data, "script") == 0 &&
      tml_node_get_i64(doc, root, "version", &version) &&
      version >= 1 && version <= LDK_SCRIPT_TML_VERSION;
  if (ok && tml_node_find_entry(doc, root, "editor_next_id"))
  {
    i64 highwater;
    ok = tml_node_get_i64(doc, root, "editor_next_id", &highwater) &&
        highwater >= 0 && highwater < UINT32_MAX;
    if (ok) script->editor_next_id = (u32)highwater;
  }
  XStrBuilder *builder = ok && version >= 4 ? x_strbuilder_create() : NULL;
  if (ok && version >= 4 && !builder) ok = false;
  const TMLNode *nodes = ok ? tml_node_find_child(doc, root, "nodes") : NULL;
  const TMLNode *links = ok ? tml_node_find_child(doc, root, "links") : NULL;
  ok = ok && nodes && links;
  const TMLNode *variables = ok ? tml_node_find_child(doc, root, "variables") : NULL;
  if (ok)
    ok = ldk_script_reserve(script, nodes->child_count, links->child_count,
        variables ? variables->child_count : 0u);
  const TMLNode *functions = ok ? tml_node_find_child(doc, root, "functions") : NULL;
  if (functions)
  {
    ok = version >= 13 && ldk_script_reserve_functions(script, functions->child_count);
    for (u32 i = 0; ok && i < functions->child_count; ++i)
    {
      const TMLNode *child = tml_node_child_at(doc, functions, i);
      LDKScriptFunction *f = &script->functions[script->function_count++];
      TMLString name;
      i64 inputs, outputs;
      ok = s_read_id(doc, child, "id", &f->id) &&
          ldki_tml_read_string(tml_node_find_entry(doc, child, "name"),
              sizeof(f->name)-1u, &name) &&
          tml_node_get_i64(doc, child, "inputs", &inputs) &&
          inputs >= 0 && inputs <= LDK_FUNCTION_PARAMETER_CAPACITY &&
          tml_node_get_i64(doc, child, "outputs", &outputs) &&
          outputs >= 0 && outputs <= LDK_FUNCTION_OUTPUT_CAPACITY;
      if (!ok) break;
      snprintf(f->name, sizeof(f->name), "%s", name.data);
      f->input_count = (u32)inputs;
      f->output_count = (u32)outputs;
      i64 flag;
      if (tml_node_find_entry(doc, child, "public"))
      {
        ok = version >= 14 && tml_node_get_i64(doc, child, "public", &flag) &&
            (flag == 0 || flag == 1);
        if (ok) f->is_public = flag != 0;
      }
      if (ok && tml_node_find_entry(doc, child, "final"))
      {
        ok = version >= 14 && tml_node_get_i64(doc, child, "final", &flag) &&
            (flag == 0 || flag == 1);
        if (ok) f->is_final = flag != 0;
      }
      if (ok && tml_node_find_entry(doc, child, "import"))
      {
        TMLString reference;
        ok = version >= 14 && ldki_tml_read_string(
            tml_node_find_entry(doc, child, "import"),
            sizeof(f->import_reference) - 1u, &reference) &&
            s_read_id(doc, child, "import_function", &f->import_function_id);
        if (ok) snprintf(f->import_reference, sizeof(f->import_reference),
            "%s", reference.data);
      }
      for (u32 d = 0; ok && d < 2; ++d)
        for (u32 p = 0; ok && p < (d ? f->output_count : f->input_count); ++p)
        {
          LDKScriptFunctionPort *port = d ? &f->outputs[p] : &f->inputs[p];
          const char *prefix = d ? "out" : "in";
          char key[40], type[40], element[40];
          snprintf(key, sizeof(key), "%s_%u_name", prefix, p);
          snprintf(type, sizeof(type), "%s_%u_type", prefix, p);
          snprintf(element, sizeof(element), "%s_%u_element", prefix, p);
          ok = ldki_tml_read_string(tml_node_find_entry(doc, child, key),
              sizeof(port->name)-1u, &name) &&
              s_read_type(doc, child, type, element, version, &port->type);
          if (ok) snprintf(port->name, sizeof(port->name), "%s", name.data);
        }
    }
  }
  const TMLNode *groups = ok ? tml_node_find_child(doc, root, "editor_groups") : NULL;
  if (groups)
  {
    ok = ldk_script_reserve_groups(script, groups->child_count);
    for (u32 i = 0; ok && i < groups->child_count; ++i)
    {
      const TMLNode *child = tml_node_child_at(doc, groups, i);
      LDKScriptGroup *g = &script->groups[script->group_count++];
      TMLString title, description;
      i64 folded;
      ok = s_read_id(doc, child, "id", &g->id) &&
          tml_node_get_i64(doc, child, "folded", &folded) && (folded == 0 || folded == 1) &&
          ldki_tml_read_string(tml_node_find_entry(doc, child, "title"), sizeof(g->title)-1u, &title) &&
          ldki_tml_read_string(tml_node_find_entry(doc, child, "description"), sizeof(g->description)-1u, &description);
      if (ok)
      {
        g->folded = folded != 0;
        if (title.size) memcpy(g->title, title.data, title.size);
        g->title[title.size] = 0;
        if (description.size) memcpy(g->description, description.data, description.size);
        g->description[description.size] = 0;
      }
    }
  }
  if (variables)
  {
    ok = ok && version >= 3;
    for (u32 i = 0; ok && i < variables->child_count; ++i)
    {
      const TMLNode *child = tml_node_child_at(doc, variables, i);
      LDKScriptVariable *v = &script->variables[script->variable_count++];
      TMLString name;
      ok = s_read_id(doc, child, "id", &v->id) &&
          s_read_type(doc, child, "type", "element_type", version, &v->type) &&
          ldki_tml_read_string(tml_node_find_entry(doc, child, "name"), sizeof(v->name) - 1u, &name);
      if (ok && tml_node_find_entry(doc, child, "function_id"))
        ok = version >= 13 && s_read_id(doc, child, "function_id", &v->function_id);
      if (ok)
      {
        snprintf(v->name, sizeof(v->name), "%s", name.data);
        /* Discard old entity names rather than resolving or migrating them
         * into whichever scene happened to load the script. */
        if (v->type == LDK_FIELD_ENTITY)
          v->initial[0] = 0;
        else
          ok = s_read_literal(doc, tml_node_find_entry(doc, child, "initial"),
              v->type, version, builder, v->initial, sizeof(v->initial));
      }
    }
  }
  for (u32 i = 0; ok && i < nodes->child_count; ++i)
  {
    const TMLNode *child = tml_node_child_at(doc, nodes, i);
    LDKScriptNode *n = &script->nodes[script->node_count++];
    TMLString kind;
    ok = s_read_id(doc, child, "id", &n->id) &&
        tml_node_get_string(doc, child, "kind", &kind) &&
        s_read_float(doc, child, "x", &n->x) && s_read_float(doc, child, "y", &n->y);
    if (tml_node_find_entry(doc, child, "input_string") ||
        tml_node_find_entry(doc, child, "input_float_array") ||
        tml_node_find_entry(doc, child, "input_quat_array"))
    {
      obsolete_input = true;
      ok = false;
      break;
    }
    if (ok && tml_node_find_entry(doc, child, "editor_group"))
      ok = s_read_id(doc, child, "editor_group", &n->editor_group);
    if (ok && tml_node_find_entry(doc, child, "function_id"))
      ok = version >= 13 && s_read_id(doc, child, "function_id", &n->function_id);
    if (!ok) break;
    u32 k = 0;
    while (k < LDK_SCRIPT_NODE_COUNT && strcmp(kind.data, ldki_script_kind_names[k]) != 0) ++k;
    n->kind = (LDKScriptNodeKind)k;
    ok = k < LDK_SCRIPT_NODE_COUNT && (k != LDK_SCRIPT_NODE_FLOAT ||
        s_read_float(doc, child, "value", &n->value));
    if (ok && k >= LDK_SCRIPT_NODE_LOCAL_ENTRY && k <= LDK_SCRIPT_NODE_LOCAL_CALL)
    {
      if (k == LDK_SCRIPT_NODE_LOCAL_CALL)
        ok = s_read_id(doc, child, "callee", &n->callee_id);
      ok = ok && version >= 13 && ldk_script_local_node_configure(n,
          ldk_script_function_find(script, k == LDK_SCRIPT_NODE_LOCAL_CALL ?
              n->callee_id : n->function_id));
    }
    if (ok && k == LDK_SCRIPT_NODE_STRING)
    {
      TMLString string;
      ok = ldki_tml_read_string(tml_node_find_entry(doc, child, "value"), sizeof(n->string) - 1u, &string);
      if (ok) snprintf(n->string, sizeof(n->string), "%s", string.data);
    }
    if (ok && k == LDK_SCRIPT_NODE_SCENE_START)
    {
      const LDKFunctionMeta *meta = ldki_event_lifecycle_metadata_find(LDK_EVENT_SCENE_START_NAME);
      n->kind = LDK_SCRIPT_NODE_ON_EVENT;
      snprintf(n->function, sizeof(n->function), "%s", meta->name);
      n->signature = meta->signature;
    }
    if (ok && k == LDK_SCRIPT_NODE_ON_EVENT && version < 6) ok = false;
    if (ok && k == LDK_SCRIPT_NODE_TRIGGER_EVENT && version < 7) ok = false;
    if (ok && ldk_script_node_is_ui(n->kind) && version < 9) ok = false;
    if (ok && (k == LDK_SCRIPT_NODE_FUNCTION || k == LDK_SCRIPT_NODE_ON_EVENT ||
        k == LDK_SCRIPT_NODE_TRIGGER_EVENT))
    {
      TMLString function;
      ok = tml_node_get_string(doc, child, "function", &function) &&
          strlen(function.data) < sizeof(n->function) &&
          s_read_id(doc, child, "signature", &n->signature);
      if (ok)
      {
        snprintf(n->function, sizeof(n->function), "%s", function.data);
        if (k == LDK_SCRIPT_NODE_FUNCTION ? !ldk_script_node_function(n) :
            !ldk_script_node_event(n))
        {
          unresolved = n;
          ok = false;
          break;
        }
      }
    }
    if (ok && (k == LDK_SCRIPT_NODE_VARIABLE_GET || k == LDK_SCRIPT_NODE_VARIABLE_SET))
    {
      ok = version >= 3 && s_read_id(doc, child, "variable", &n->variable_id) &&
          s_read_type(doc, child, "variable_type", "variable_element_type", version, &n->variable_type);
    }
    if (ok && ldk_script_node_is_collection(n->kind))
      ok = version >= 8 && s_read_type(doc, child, "collection_type", "collection_element_type",
          version, &n->variable_type) && ldki_script_collection_type_valid(n->variable_type);
    if (ok && tml_node_find_entry(doc, child, "sequence_count"))
      ok = n->kind == LDK_SCRIPT_NODE_SEQUENCE &&
          s_read_id(doc, child, "sequence_count", &n->sequence_count) &&
          n->sequence_count >= 2u && n->sequence_count <= LDK_SCRIPT_SEQUENCE_CAPACITY;
    if (ok && tml_node_find_entry(doc, child, "input_count"))
      ok = version >= 5 && s_read_id(doc, child, "input_count", &n->input_count) &&
          n->input_count >= 2u && n->input_count <= LDK_FUNCTION_PARAMETER_CAPACITY &&
          ldk_script_node_variadic_count(n) != 0u;
    for (u32 p = 0; ok && p < LDK_SCRIPT_SPLIT_PIN_CAPACITY; ++p)
    {
      char key[24];
      snprintf(key, sizeof(key), "split_%u", p);
      if (tml_node_find_entry(doc, child, key))
      {
        u32 mask;
        ok = version >= 10 && s_read_id(doc, child, key, &mask) && mask <= 31u;
        if (ok) n->split_pins[p] = (u8)mask;
        compound_splits = true;
      }
    }
    if (ok) ok = s_read_output_only_splits(doc, child, version, n, &output_only_splits);
    for (u32 p = 0; ok && p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
    {
      char key[24];
      snprintf(key, sizeof(key), "input_%u", p);
      const TMLEntry *entry = tml_node_find_entry(doc, child, key);
      if (entry)
      {
        LDKTypeRef type;
        ok = ldk_script_node_input_type(n, p, &type) &&
            s_read_literal(doc, entry, type, version, builder, n->literals[p], sizeof(n->literals[p]));
      }
    }
  }
  for (u32 i = 0; ok && i < links->child_count; ++i)
  {
    const TMLNode *child = tml_node_child_at(doc, links, i);
    LDKScriptLink *l = &script->links[script->link_count++];
    ok = s_read_id(doc, child, "id", &l->id) &&
        s_read_id(doc, child, "from_node", &l->from_node) &&
        s_read_id(doc, child, "from_pin", &l->from_pin) &&
        s_read_id(doc, child, "to_node", &l->to_node) &&
        s_read_id(doc, child, "to_pin", &l->to_pin);
  }
  if (builder) x_strbuilder_destroy(builder);
  tml_document_free(parsed.document);
  if (unresolved)
  {
    if (result)
      snprintf(result->error, sizeof(result->error),
          "Node %u: unknown or incompatible %s '%s' (signature %u).",
          unresolved->id, unresolved->kind == LDK_SCRIPT_NODE_FUNCTION ?
              "function" : "event", unresolved->function, unresolved->signature);
  }
  else if (obsolete_input)
    ldki_script_error(result, "Obsolete script input. Use input_N with the zero-based pin index.");
  else if (!ok) ldki_script_error(result, "Invalid script TML structure or version.");
  else if (output_only_splits && (compound_splits || !s_migrate_output_only_links(script)))
    ok = ldki_script_error(result, "Incompatible output-only split pins. Disconnect parent/member conflicts in the previous editor before importing.");
  else ok = ldki_script_validate_ordered(script, result, order);
  if (ok)
  {
    ldk_script_clear(out);
    *out = *script;
    *script = (LDKScript){0};
  }
  ldk_script_clear(script);
  free(script);
  return ok;
}

#ifdef LDK_EDITOR
static bool s_write_string(FILE *file, XStrBuilder *builder, const char *string)
{
  x_strbuilder_clear(builder);
  ldki_tml_write_string(builder, string);
  return fputs(x_strbuilder_to_string(builder), file) != EOF;
}

static bool s_write_type(FILE *file, const char *name, const char *element_name,
    LDKTypeRef type)
{
  if (fprintf(file, "      %s: %u\n", name, (u32)LDK_TYPE_KIND(type)) < 0) return false;
  return (LDK_TYPE_KIND(type) != LDK_FIELD_ARRAY && LDK_TYPE_KIND(type) != LDK_FIELD_COLLECTION) ||
      fprintf(file, "      %s: %u\n", element_name, (u32)LDK_TYPE_ELEMENT(type)) >= 0;
}

static bool s_write_literal(FILE *file, XStrBuilder *builder, LDKTypeRef type, const char *text)
{
  LDKFunctionValue value = {.type = type};
  if (!s_literal_storage(&value)) return s_write_string(file, builder, text);
  if (!ldk_script_literal_parse(type, text, &value)) return false;
  x_strbuilder_clear(builder);
  return ldki_tml_value_write(builder, LDK_TYPE_KIND(type), NULL, s_literal_storage(&value), false) &&
      fputs(x_strbuilder_to_string(builder), file) != EOF;
}

bool ldk_script_save_file(const char *path, const LDKScript *script, LDKScriptResult *result)
{
  if (!path) return ldki_script_error(result, "Invalid script output path.");
  if (!ldk_script_validate(script, result)) return false;
  XStrBuilder *builder = x_strbuilder_create();
  if (!builder) return ldki_script_error(result, "Cannot allocate TML value buffer.");
  FILE *file = fopen(path, "wb");
  if (!file)
  {
    x_strbuilder_destroy(builder);
    return ldki_script_error(result, "Cannot open script for writing.");
  }
  bool ok = fprintf(file, "script:\n  version: %u\n", LDK_SCRIPT_TML_VERSION) >= 0;
  if (ok && script->editor_next_id)
    ok = fprintf(file, "  editor_next_id: %u\n", script->editor_next_id) >= 0;
  if (ok && script->function_count) ok = fputs("  functions:\n", file) != EOF;
  for (u32 i = 0; ok && i < script->function_count; ++i)
  {
    const LDKScriptFunction *f = &script->functions[i];
    ok = fprintf(file, "    - id: %u\n      name: ", f->id) >= 0 &&
        s_write_string(file, builder, f->name) &&
        fprintf(file, "\n      inputs: %u\n      outputs: %u\n",
            f->input_count, f->output_count) >= 0;
    if (ok && f->is_public) ok = fputs("      public: 1\n", file) != EOF;
    if (ok && f->is_final) ok = fputs("      final: 1\n", file) != EOF;
    if (ok && f->import_function_id)
      ok = fputs("      import: ", file) != EOF &&
          s_write_string(file, builder, f->import_reference) &&
          fprintf(file, "\n      import_function: %u\n",
              f->import_function_id) >= 0;
    for (u32 d = 0; ok && d < 2; ++d)
      for (u32 p = 0; ok && p < (d ? f->output_count : f->input_count); ++p)
      {
        const LDKScriptFunctionPort *port = d ? &f->outputs[p] : &f->inputs[p];
        const char *prefix = d ? "out" : "in";
        char type[40], element[40];
        snprintf(type, sizeof(type), "%s_%u_type", prefix, p);
        snprintf(element, sizeof(element), "%s_%u_element", prefix, p);
        ok = fprintf(file, "      %s_%u_name: ", prefix, p) >= 0 &&
            s_write_string(file, builder, port->name) && fputc('\n', file) != EOF &&
            s_write_type(file, type, element, port->type);
      }
  }
  if (ok) ok = fputs("  variables:\n", file) != EOF;
  for (u32 i = 0; ok && i < script->variable_count; ++i)
  {
    const LDKScriptVariable *v = &script->variables[i];
    ok = fprintf(file, "    - id: %u\n", v->id) >= 0;
    if (ok && v->function_id) ok = fprintf(file, "      function_id: %u\n", v->function_id) >= 0;
    ok = ok && s_write_type(file, "type", "element_type", v->type) && fputs("      name: ", file) != EOF &&
        s_write_string(file, builder, v->name) && fputs("\n      initial: ", file) != EOF &&
        s_write_literal(file, builder, v->type, v->initial) && fputc('\n', file) != EOF;
  }
  if (ok && script->group_count) ok = fputs("  editor_groups:\n", file) != EOF;
  for (u32 i = 0; ok && i < script->group_count; ++i)
  {
    const LDKScriptGroup *g = &script->groups[i];
    ok = fprintf(file, "    - id: %u\n      folded: %u\n      title: ", g->id, (u32)g->folded) >= 0 &&
        s_write_string(file, builder, g->title) && fputs("\n      description: ", file) != EOF &&
        s_write_string(file, builder, g->description) && fputc('\n', file) != EOF;
  }
  if (ok) ok = fputs("  nodes:\n", file) != EOF;
  for (u32 i = 0; ok && i < script->node_count; ++i)
  {
    const LDKScriptNode *n = &script->nodes[i];
    LDKScriptNode migrated;
    if (n->kind == LDK_SCRIPT_NODE_SCENE_START)
    {
      const LDKFunctionMeta *meta = ldki_event_lifecycle_metadata_find(LDK_EVENT_SCENE_START_NAME);
      migrated = *n;
      migrated.kind = LDK_SCRIPT_NODE_ON_EVENT;
      snprintf(migrated.function, sizeof(migrated.function), "%s", meta->name);
      migrated.signature = meta->signature;
      n = &migrated;
    }
    ok = fprintf(file, "    - id: %u\n      kind: \"%s\"\n      x: %#.9g\n      y: %#.9g\n",
        n->id, ldki_script_kind_names[n->kind], (double)n->x, (double)n->y) >= 0;
    if (ok && n->function_id) ok = fprintf(file, "      function_id: %u\n", n->function_id) >= 0;
    if (ok && n->kind == LDK_SCRIPT_NODE_LOCAL_CALL)
      ok = fprintf(file, "      callee: %u\n", n->callee_id) >= 0;
    if (ok && n->editor_group)
      ok = fprintf(file, "      editor_group: %u\n", n->editor_group) >= 0;
    if (ok && n->kind == LDK_SCRIPT_NODE_FLOAT)
      ok = fprintf(file, "      value: %#.9g\n", (double)n->value) >= 0;
    if (ok && n->kind == LDK_SCRIPT_NODE_STRING)
      ok = fputs("      value: ", file) != EOF && s_write_string(file, builder, n->string) && fputc('\n', file) != EOF;
    if (ok && (n->kind == LDK_SCRIPT_NODE_FUNCTION || n->kind == LDK_SCRIPT_NODE_ON_EVENT ||
        n->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT))
      ok = fprintf(file, "      function: \"%s\"\n      signature: %u\n",
          n->function, n->signature) >= 0;
    if (ok && (n->kind == LDK_SCRIPT_NODE_VARIABLE_GET || n->kind == LDK_SCRIPT_NODE_VARIABLE_SET))
      ok = fprintf(file, "      variable: %u\n", n->variable_id) >= 0 &&
          s_write_type(file, "variable_type", "variable_element_type", n->variable_type);
    if (ok && ldk_script_node_is_collection(n->kind))
      ok = s_write_type(file, "collection_type", "collection_element_type", n->variable_type);
    if (ok && n->sequence_count)
      ok = fprintf(file, "      sequence_count: %u\n", n->sequence_count) >= 0;
    if (ok && n->input_count)
      ok = fprintf(file, "      input_count: %u\n", n->input_count) >= 0;
    for (u32 p = 0; ok && p < LDK_SCRIPT_SPLIT_PIN_CAPACITY; ++p)
      if (n->split_pins[p])
        ok = fprintf(file, "      split_%u: %u\n", p, (u32)n->split_pins[p]) >= 0;
    for (u32 p = 0; ok && p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
      if (n->literals[p][0])
      {
        LDKTypeRef type;
        ok = ldk_script_node_input_type(n, p, &type) && fprintf(file, "      input_%u: ", p) >= 0 &&
            s_write_literal(file, builder, type, n->literals[p]) && fputc('\n', file) != EOF;
      }
  }
  if (ok) ok = fputs("  links:\n", file) != EOF;
  for (u32 i = 0; ok && i < script->link_count; ++i)
  {
    const LDKScriptLink *l = &script->links[i];
    ok = fprintf(file, "    - id: %u\n      from_node: %u\n      from_pin: %u\n      to_node: %u\n      to_pin: %u\n",
        l->id, l->from_node, l->from_pin, l->to_node, l->to_pin) >= 0;
  }
  if (fclose(file) != 0) ok = false;
  x_strbuilder_destroy(builder);
  return ok || ldki_script_error(result, "Cannot write script file.");
}
#endif
