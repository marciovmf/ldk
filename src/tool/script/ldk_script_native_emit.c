#include "ldk_script_native_emit.h"
#include "ldk_script_catalog.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#include <windows.h>
#endif

/* The graph is already typed and validated. Statements follow execution
 * edges; expressions follow data edges. Bundle ABI adapters follow the body. */
typedef struct NativeExpression
{
  u32 node, input_count;
} NativeExpression;

typedef struct NativeEmitter
{
  const LDKScript *graph;
  const LDKPreparedScript *prepared;
  LDKScriptResult *result;
  FILE *file;
  const char *name;
  const char **include_dirs;
  u32 include_dir_count;
  u32 entry, indent, steps, statement;
  u32 *visible; /* lexical scope of a previously executed result, or zero */
  u32 *used;    /* bits for connected output slots */
  u32 *uses, order_count; /* pure-expression sharing within a statement */
  NativeExpression *order;
  u32 unavailable_iterator; /* first out-of-scope iterator read in this statement */
  bool *cached;
  const LDKScriptEmission *unit; /* NULL for standalone preview */
  bool has_print, has_strings, has_ui, has_context;
  u32 ui_depth, ui_scopes[LDKI_SCRIPT_NESTING_LIMIT];
  u32 *cost; /* conservative expanded cost of each entry */
} NativeEmitter;

typedef struct NativeName { char text[160]; } NativeName;

static const char *s_private_prefix(const NativeEmitter *e)
{
  return e->unit ? "s" : e->name;
}

static NativeName s_state_name(const NativeEmitter *e)
{
  NativeName name = {{0}};
  if (e->unit)
    snprintf(name.text, sizeof(name.text), "ScriptState");
  else
    snprintf(name.text, sizeof(name.text), "%s_State", e->name);
  return name;
}

static NativeName s_name(const char *prefix, const char *label, u32 id)
{
  NativeName name = {{0}};
  size_t n = (size_t)snprintf(name.text, sizeof(name.text), "%s", prefix);
  for (const unsigned char *p = (const unsigned char *)label;
       *p && n < sizeof(name.text) - 26u; ++p)
  {
    unsigned char c = *p;
    if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
      name.text[n++] = (char)c;
    else if (!n || name.text[n-1] != '_')
      name.text[n++] = '_';
  }
  while (n && name.text[n-1] == '_') --n;
  if (id == UINT32_MAX) name.text[n] = 0;
  else snprintf(name.text + n, sizeof(name.text) - n, "%s%u",
      (!strcmp(prefix, "v_") || !strcmp(prefix, "fn_")) ? "__" : "_", id);
  return name;
}

static const char *s_type(LDKTypeRef type)
{
  if (ldki_script_collection_type_valid(type)) return "u64";
  if (LDK_TYPE_KIND(type) == LDK_FIELD_ARRAY) return "LDKFunctionValue";
  switch (type)
  {
  case LDK_FIELD_VOID: return "void";
  case LDK_FIELD_BOOL: return "bool";
  case LDK_FIELD_I32: return "i32";
  case LDK_FIELD_U32: return "u32";
  case LDK_FIELD_U64: return "u64";
  case LDK_FIELD_FLOAT: return "float";
  case LDK_FIELD_ENTITY: return "LDKEntity";
  case LDK_FIELD_STRING: return "const char *";
  case LDK_FIELD_VEC2: return "Vec2";
  case LDK_FIELD_VEC3: return "Vec3";
  case LDK_FIELD_VEC4: return "Vec4";
  case LDK_FIELD_QUAT: return "Quat";
  case LDK_FIELD_QUATDUAL: return "QuatDual";
  case LDK_FIELD_MAT2: return "Mat2";
  case LDK_FIELD_MAT3: return "Mat3";
  case LDK_FIELD_MAT4: return "Mat4";
  case LDK_FIELD_ASSET_MESH: return "LDKAssetMesh";
  case LDK_FIELD_ASSET_FONT: return "LDKAssetFont";
  case LDK_FIELD_ASSET_IMAGE: return "LDKAssetImage";
  case LDK_FIELD_ASSET_MATERIAL: return "LDKAssetMaterial";
  case LDK_FIELD_ASSET_SKYBOX: return "LDKAssetSkybox";
  case LDK_FIELD_ASSET_AUDIO: return "LDKAssetAudio";
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION: return "LDKAssetKeyframeAnimation";
  case LDK_FIELD_ASSET_TEXTURE_ATLAS: return "LDKAssetTextureAtlas";
  case LDK_FIELD_ASSET_PREFAB: return "LDKAssetPrefab";
  default: return NULL;
  }
}

static bool s_error(NativeEmitter *e, u32 i, const char *message)
{
  if (i < e->graph->node_count)
  {
    const LDKScriptNode *n = &e->graph->nodes[i];
    snprintf(e->result->error, sizeof(e->result->error),
        "Native C: node %u (%s): %s", n->id,
        ldki_script_kind_names[n->kind], message);
  }
  else
    snprintf(e->result->error, sizeof(e->result->error), "Native C: %s", message);
  return false;
}

static void s_indent(FILE *file, u32 level)
{
  for (u32 j = 0; j < level; ++j) fputs("    ", file);
}

static bool s_tick(NativeEmitter *e, u32 i, u32 depth)
{
  if (depth > LDKI_SCRIPT_NESTING_LIMIT ||
      ++e->steps > LDKI_SCRIPT_EXECUTION_BUDGET)
    return s_error(e, i, "translation expansion limit exceeded");
  return true;
}

static bool s_float(FILE *file, float value)
{
  if (!isfinite(value)) return false;
  char number[48];
  /* Use the shortest precision that round-trips the saved float. */
  for (int digits = 1; digits <= 9; ++digits)
  {
    snprintf(number, sizeof(number), "%.*g", digits, (double)value);
    if (strtof(number, NULL) == value) break;
  }
  fputs(number, file);
  if (!strchr(number, '.') && !strchr(number, 'e') && !strchr(number, 'E'))
    fputs(".0", file);
  fputc('f', file);
  return true;
}

static void s_string(FILE *file, const char *value)
{
  fputc('"', file);
  for (const unsigned char *p = (const unsigned char *)value; *p; ++p)
  {
    if (*p == '"' || *p == '\\') fprintf(file, "\\%c", *p);
    else if (*p < 32 || *p > 126 || *p == '?')
      fprintf(file, "\\%03o", (unsigned)*p);
    else fputc(*p, file);
  }
  fputc('"', file);
}

static const char *s_member(LDKTypeRef type);
static bool s_input(NativeEmitter *e, u32 i, u32 p, u32 depth, u32 layout);
static bool s_output(NativeEmitter *e, const LDKPreparedScriptLink *link,
    u32 depth, u32 layout);

/* A split input is a compound literal with selected members replaced by
 * expressions. No temporary union, pin_set or reflection is needed. */
static bool s_constant(NativeEmitter *e, const LDKFunctionValue *v,
    u32 i, u32 sub, u32 pin, u32 depth, u32 layout)
{
  FILE *f = e->file;
  for (u32 j = sub; j; j = e->prepared->links[j-1].next_sub_input)
    if (e->prepared->links[j-1].to_pin == pin)
      return s_output(e, &e->prepared->links[j-1], depth+1, layout);
  const char *type = s_type(v->type);
  if (!type) return s_error(e, i, "unsupported constant type");
  if (ldki_script_collection_type_valid(v->type))
  { fprintf(f, "%lluULL", (unsigned long long)v->uint64); return true; }
  if (LDK_TYPE_KIND(v->type) == LDK_FIELD_ARRAY)
  {
    switch (v->type)
    {
#define X(T, kind, member, array) \
    case LDK_TYPE_ARRAY_OF(kind): \
      fprintf(f, "(LDKFunctionValue){.type = %uu, ." #array " = {.count = %uu, .values = {", v->type, v->array.count); \
      for (u32 j = 0; j < v->array.count; ++j) { \
        LDKFunctionValue item = {.type = kind, .member = v->array.values[j]}; \
        if (j) fputs(", ", f); \
        if (!s_constant(e, &item, i, 0, 1, depth, layout)) return false; \
      } \
      fputs("}}}", f); return true;
    LDK_FUNCTION_ARRAY_TYPES(X)
#undef X
    default: return false;
    }
  }
  switch (v->type)
  {
  case LDK_FIELD_BOOL: fputs(v->boolean ? "true" : "false", f); return true;
  case LDK_FIELD_FLOAT: return s_float(f, v->f32);
  case LDK_FIELD_I32:
    if (v->int32 == INT32_MIN) fputs("INT32_MIN", f);
    else fprintf(f, "%d", (int)v->int32);
    return true;
  case LDK_FIELD_U32: fprintf(f, "%uu", v->uint32); return true;
  case LDK_FIELD_U64: fprintf(f, "%lluULL", (unsigned long long)v->uint64); return true;
  case LDK_FIELD_STRING: s_string(f, v->string ? v->string : ""); return true;
  case LDK_FIELD_ENTITY:
    fprintf(f, "(LDKEntity){.index = %uu, .version = %uu}",
        v->entity.index, v->entity.version); return true;
  default: break;
  }
  if (ldk_script_type_is_asset(v->type))
  {
    fprintf(f, "(%s){.h = {.index = UINT32_MAX, .version = 0}}", type);
    return true;
  }
  u32 count = ldk_script_type_member_count(v->type);
  if (!count) return s_error(e, i, "unsupported compound literal");
  bool matrix = v->type == LDK_FIELD_MAT2 || v->type == LDK_FIELD_MAT3 ||
      v->type == LDK_FIELD_MAT4;
  if (matrix && sub)
  {
    fprintf(f,"native_mat%u_columns(",count);
    for (u32 j = 0; j < count; ++j)
    {
      LDKFunctionValue member;
      if (!ldk_script_pin_value_get(v,ldk_script_pin_child(1,j),&member)) return false;
      if (j) fputs(", ",f);
      if (!s_constant(e,&member,i,sub,ldk_script_pin_child(pin,j),depth+1,layout)) return false;
    }
    fputc(')',f); return true;
  }
  bool multiline = sub && !matrix;
  fprintf(f, "(%s){%s", type, matrix ? ".m = {" : "");
  for (u32 j = 0; j < count; ++j)
  {
    LDKFunctionValue member;
    u32 child = ldk_script_pin_child(pin, j);
    if (!ldk_script_pin_value_get(v, ldk_script_pin_child(1, j), &member))
      return s_error(e, i, "invalid literal member");
    if (j) fputs(multiline ? "," : ", ", f);
    if (multiline) { fputc('\n', f); s_indent(f, layout+1); }
    if (matrix)
    {
      /* Matrix columns are graph members but not C struct members. A
       * nonliteral column needs lowering to a temporary, not a C cast. */
      if (sub) return s_error(e, i, "invalid matrix split input");
      for (u32 k = 0; k < ldk_script_type_member_count(member.type); ++k)
      {
        LDKFunctionValue scalar;
        if (!ldk_script_pin_value_get(&member, ldk_script_pin_child(1,k), &scalar))
          return false;
        if (k) fputs(", ", f);
        if (!s_constant(e, &scalar, i, 0, 1, depth, layout)) return false;
      }
    }
    else
    {
      fprintf(f, ".%s = ", ldk_script_type_member_name(v->type, j));
      if (!s_constant(e, &member, i, sub, child, depth, layout+multiline)) return false;
    }
  }
  if (multiline) { fputc('\n', f); s_indent(f, layout); }
  fputs(matrix ? "}}" : "}", f);
  return true;
}

static bool s_input(NativeEmitter *e, u32 i, u32 p, u32 depth, u32 layout)
{
  if (!s_tick(e, i, depth)) return false;
  const LDKPreparedScriptNode *n = &e->prepared->nodes[i];
  u32 input = n->inputs[p];
  if (!input) return s_error(e, i, "unbound input");
  if (!(n->literal_mask & (1u << p)))
    return s_output(e, &e->prepared->links[input-1], depth+1, layout);
  const LDKPreparedScriptLiteral *literal = &e->prepared->literals[input-1];
  LDKFunctionValue value;
  bool reference = ldki_script_reference_type(literal->type);
  if (reference && literal->text[0])
  {
    if (!e->unit) return s_error(e, i, "symbolic reference requires instance runtime");
    fprintf(e->file, "self->ref_%u.%s", input, s_member(literal->type));
    return true;
  }
  if (!(reference ? ldki_script_reference_initial(literal->type, literal->text, &value) :
                    ldk_script_literal_parse(literal->type, literal->text, &value)))
    return s_error(e, i, "invalid literal");
  u32 pin = LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + p;
  if (e->graph->nodes[i].kind != LDK_SCRIPT_NODE_FUNCTION &&
      e->graph->nodes[i].kind != LDK_SCRIPT_NODE_TRIGGER_EVENT &&
      e->graph->nodes[i].kind != LDK_SCRIPT_NODE_LOCAL_CALL &&
      e->graph->nodes[i].kind != LDK_SCRIPT_NODE_LOCAL_RETURN)
    pin = ldk_script_variadic_pin(p);
  return s_constant(e, &value, i, n->sub_inputs[p], pin, depth, layout);
}

static NativeName s_var(NativeEmitter *e, u32 i)
{
  const LDKScriptVariable *v = &e->graph->variables[i];
  NativeName name = s_name("v_", v->name, UINT32_MAX);
  for (u32 j = 0; j < e->graph->variable_count; ++j)
    if (j != i && !strcmp(name.text, s_name("v_", e->graph->variables[j].name, UINT32_MAX).text))
      return s_name("v_", v->name, v->id);
  return name;
}

static NativeName s_function(NativeEmitter *e, const LDKScriptFunction *f)
{
  NativeName name = s_name("fn_", f->name, UINT32_MAX);
  for (u32 j = 0; j < e->graph->function_count; ++j)
    if (&e->graph->functions[j] != f &&
        !strcmp(name.text, s_name("fn_", e->graph->functions[j].name, UINT32_MAX).text))
      return s_name("fn_", f->name, f->id);
  return name;
}

static NativeName s_argument(const char *label, u32 p)
{
  return s_name("arg_", label, p);
}

static NativeName s_result(NativeEmitter *e, u32 i, u32 slot)
{
  const LDKScriptNode *n = &e->graph->nodes[i];
  const LDKFunctionMeta *meta = e->prepared->nodes[i].meta;
  if (n->kind == LDK_SCRIPT_NODE_FUNCTION && slot)
  {
    NativeName name = s_name("out_", meta->outputs[slot-1].name, n->id);
    size_t len = strlen(name.text);
    snprintf(name.text + len, sizeof(name.text)-len, "_%u", slot);
    return name;
  }
  if (n->kind == LDK_SCRIPT_NODE_LOCAL_CALL)
  {
    const LDKScriptFunction *f = ldk_script_function_find(e->graph, n->callee_id);
    /* Slot suffix distinguishes two output ports with identical labels. */
    NativeName name = s_name("out_", f->outputs[slot].name, n->id);
    size_t len = strlen(name.text);
    snprintf(name.text + len, sizeof(name.text)-len, "_%u", slot);
    return name;
  }
  return s_name(slot ? "aux_" : "result_", "", n->id);
}

static bool s_ui_widget(const char *name)
{
  return !strncmp(name, "ldk_script_ui_", 14) &&
      strcmp(name, "ldk_script_ui_mouse_captured") &&
      strcmp(name, "ldk_script_ui_keyboard_captured");
}

static bool s_ui_requires_layout(const char *name)
{
  static const char *names[] = {"label", "button", "checkbox", "toggle",
      "slider", "text_input", "image", "progress", "spacer", "separator"};
  for (u32 j = 0; j < sizeof(names)/sizeof(names[0]); ++j)
    if (!strcmp(name+14, names[j])) return true;
  return false;
}

static const char *s_module(const LDKMetaFunction *f)
{
  if (!strcmp(f->context, "audio")) return "LDK_MODULE_AUDIO";
  if (!strcmp(f->context, "asset_manager")) return "LDK_MODULE_ASSET_MANAGER";
  return NULL;
}

static bool s_has_error(const NativeEmitter *e)
{
  return e->unit != NULL;
}

/* Metadata is the source of truth for the native argument order, including
 * additional outputs. No selection by API name. Reject forms for which this
 * experiment does not yet have a native representation. */
static const LDKMetaFunction *s_native(NativeEmitter *e, u32 i)
{
  const LDKFunctionMeta *meta = e->prepared->nodes[i].meta;
  const LDKMetaFunction *f = ldki_script_catalog_native(meta);
  if (!f || (f->context[0] && (!e->unit || !s_module(f) || meta->pure)) ||
      f->event || !s_type(meta->return_type) ||
      (!e->unit && meta->return_type == LDK_FIELD_STRING) ||
      (meta->pure && (meta->output_count || meta->return_type == LDK_FIELD_VOID)))
    goto unsupported;
  for (u32 p = 0; p < f->native_count; ++p)
  {
    const LDKMetaNativeParameter *a = &f->native[p];
    if (a->is_context)
    {
      if (p || !e->unit || !s_module(f)) goto unsupported;
      continue;
    }
    if (a->is_count || a->count_parameter ||
        (!!a->input == !!a->output)) goto unsupported;
    if (a->input)
    {
      if (a->input > meta->parameter_count) goto unsupported;
      LDKTypeRef t = meta->parameters[a->input-1].type;
      if (!s_type(t) || (a->pointer != (t == LDK_FIELD_STRING)) ||
          (a->pointer && !a->is_const)) goto unsupported;
    }
    else if (a->output > meta->output_count || !a->pointer || a->is_const ||
        !s_type(meta->outputs[a->output-1].type) ||
        meta->outputs[a->output-1].type == LDK_FIELD_STRING)
      goto unsupported;
  }
  return f;
unsupported:
  s_error(e, i, "native signature requires unsupported context, type or parameter lowering");
  return NULL;
}

static bool s_complex_native(NativeEmitter *e, u32 i)
{
  if (!e->unit) return false;
  const LDKFunctionMeta *meta = e->prepared->nodes[i].meta;
  const LDKMetaFunction *f = ldki_script_catalog_native(meta);
  if (!f) return ldki_script_catalog_property(meta) != NULL;
  if (LDK_TYPE_KIND(meta->return_type) == LDK_FIELD_ARRAY || (meta->pure && meta->output_count)) return true;
  for (u32 p = 0; p < f->native_count; ++p)
  {
    const LDKMetaNativeParameter *a = &f->native[p];
    if (a->is_count || a->count_parameter || (a->input && a->output)) return true;
    if (a->is_context) continue;
    if (a->input && (LDK_TYPE_KIND(meta->parameters[a->input-1].type) == LDK_FIELD_ARRAY ||
        (a->pointer && meta->parameters[a->input-1].type != LDK_FIELD_STRING))) return true;
    if (a->output && LDK_TYPE_KIND(meta->outputs[a->output-1].type) == LDK_FIELD_ARRAY) return true;
  }
  return false;
}

static bool s_complex_input(NativeEmitter *e, u32 i, u32 p)
{
  const LDKPreparedScriptNode *n = &e->prepared->nodes[i];
  if (!n->inputs[p] || n->sub_inputs[p]) return true;
  if (n->literal_mask & (1u << p)) return false;
  u32 from = e->prepared->links[n->inputs[p]-1].from;
  return ldki_script_operator(e->graph->nodes[from].kind) ||
      (e->graph->nodes[from].kind == LDK_SCRIPT_NODE_FUNCTION &&
       e->prepared->nodes[from].meta->pure);
}

/* These wrappers only forward to UI after checking the active layout.
 * The generated widget guard already performs that check. More involved
 * wrappers (image conversion, text ownership, validation) remain intact. */
static const char *s_direct_ui(const char *name)
{
  static const struct { const char *script, *native; } calls[] = {
    {"ldk_script_ui_label", "ldk_ui_label"},
    {"ldk_script_ui_button", "ldk_ui_button"},
    {"ldk_script_ui_checkbox", "ldk_ui_toggle"},
    {"ldk_script_ui_toggle", "ldk_ui_toggle_button"},
    {"ldk_script_ui_progress", "ldk_ui_progress_bar"},
    {"ldk_script_ui_spacer", "ldk_ui_spacer"},
    {"ldk_script_ui_separator", "ldk_ui_horizontal_line"}
  };
  for (u32 j = 0; j < sizeof(calls)/sizeof(calls[0]); ++j)
    if (!strcmp(name, calls[j].script)) return calls[j].native;
  return NULL;
}

static bool s_native_call(NativeEmitter *e, u32 i,
    const LDKMetaFunction *f, u32 depth, u32 layout)
{
  const char *direct_ui = e->unit ? s_direct_ui(f->name) : NULL;
  bool multiline = f->native_count + (direct_ui != NULL) > 3;
  for (u32 j = 0; j < f->native_count; ++j)
    if (f->native[j].input && s_complex_input(e, i, f->native[j].input-1))
      multiline = true;
  const char *name = f->name;
  if (!strcmp(name,"float_min")) name = "native_float_min";
  if (!strcmp(name,"float_max")) name = "native_float_max";
  if (!strcmp(name,"i32_min")) name = "native_i32_min";
  if (!strcmp(name,"i32_max")) name = "native_i32_max";
  fprintf(e->file, "%s(", direct_ui ? direct_ui : name);
  if (direct_ui)
  {
    if (multiline) { fputc('\n', e->file); s_indent(e->file, layout+1); }
    fputs("ldk_script_ui_context_get()", e->file);
  }
  for (u32 j = 0; j < f->native_count; ++j)
  {
    const LDKMetaNativeParameter *a = &f->native[j];
    if (j || direct_ui) fputs(multiline ? "," : ", ", e->file);
    if (multiline) { fputc('\n', e->file); s_indent(e->file, layout+1); }
    if (a->is_context)
      fprintf(e->file, "ldk_module_get(%s)", s_module(f));
    else if (a->output)
      fprintf(e->file, "&%s", s_result(e, i, a->output).text);
    else if (!s_input(e, i, a->input-1, depth+1, layout+multiline))
      return false;
  }
  if (multiline) { fputc('\n', e->file); s_indent(e->file, layout); }
  fputc(')', e->file);
  return true;
}

static const char *s_operator_symbol(LDKScriptNodeKind kind)
{
  switch (kind)
  {
#define OP4(F, I, U, L, sym) case LDK_SCRIPT_NODE_##F: case LDK_SCRIPT_NODE_##I: \
    case LDK_SCRIPT_NODE_##U: case LDK_SCRIPT_NODE_##L: return sym
  OP4(ADD,I32_ADD,U32_ADD,U64_ADD,"+");
  OP4(SUBTRACT,I32_SUBTRACT,U32_SUBTRACT,U64_SUBTRACT,"-");
  OP4(MULTIPLY,I32_MULTIPLY,U32_MULTIPLY,U64_MULTIPLY,"*");
  OP4(DIVIDE,I32_DIVIDE,U32_DIVIDE,U64_DIVIDE,"/");
  case LDK_SCRIPT_NODE_I32_MODULO: case LDK_SCRIPT_NODE_U32_MODULO:
  case LDK_SCRIPT_NODE_U64_MODULO: return "%";
  OP4(FLOAT_EQUAL,I32_EQUAL,U32_EQUAL,U64_EQUAL,"==");
  OP4(FLOAT_NOT_EQUAL,I32_NOT_EQUAL,U32_NOT_EQUAL,U64_NOT_EQUAL,"!=");
  OP4(FLOAT_LESS,I32_LESS,U32_LESS,U64_LESS,"<");
  OP4(FLOAT_LESS_EQUAL,I32_LESS_EQUAL,U32_LESS_EQUAL,U64_LESS_EQUAL,"<=");
  OP4(FLOAT_GREATER,I32_GREATER,U32_GREATER,U64_GREATER,">");
  OP4(FLOAT_GREATER_EQUAL,I32_GREATER_EQUAL,U32_GREATER_EQUAL,U64_GREATER_EQUAL,">=");
#undef OP4
  case LDK_SCRIPT_NODE_BOOL_EQUAL: return "==";
  /* Eager boolean operators, as in the visual graph. */
  case LDK_SCRIPT_NODE_AND: return "&";
  case LDK_SCRIPT_NODE_OR: return "|";
  case LDK_SCRIPT_NODE_XOR: return "^";
  default: return NULL;
  }
}

static bool s_operator(NativeEmitter *e, u32 i,
    const LDKScriptOperator *op, u32 depth, u32 layout)
{
  LDKScriptNodeKind kind = e->graph->nodes[i].kind;
  FILE *f = e->file;
  const char *symbol = s_operator_symbol(kind);
  if (op->unary)
  {
    fputs(kind == LDK_SCRIPT_NODE_NEGATE ? "(-" :
          kind == LDK_SCRIPT_NODE_NOT ? "(!" : "((float)", f);
    if (!s_input(e, i, 0, depth, layout)) return false;
    fputc(')', f);
    return true;
  }
  if (!symbol)
  {
    if (kind != LDK_SCRIPT_NODE_MODULO && kind != LDK_SCRIPT_NODE_ENTITY_EQUAL)
      return s_error(e, i, "unsupported operator");
    fputs(kind == LDK_SCRIPT_NODE_MODULO ? "fmodf(" : "native_entity_equal(", f);
    if (!s_input(e, i, 0, depth, layout)) return false;
    fputs(", ", f);
    if (!s_input(e, i, 1, depth, layout)) return false;
    fputc(')', f);
    return true;
  }
  u32 count = ldk_script_node_variadic_count(&e->graph->nodes[i]);
  if (!count) count = 2;
  for (u32 p = 1; p < count; ++p) fputc('(', f);
  if (!s_input(e, i, 0, depth, layout)) return false;
  for (u32 p = 1; p < count; ++p)
  {
    fprintf(f, " %s ", symbol);
    if (!s_input(e, i, p, depth, layout)) return false;
    fputc(')', f);
  }
  return true;
}

static NativeName s_expression_name(NativeEmitter *e, u32 i)
{
  NativeName name = s_name("value_", e->graph->nodes[i].kind == LDK_SCRIPT_NODE_VARIABLE_GET ?
      "string" : ldki_script_operator(e->graph->nodes[i].kind) ? "arithmetic" : e->prepared->nodes[i].meta->name, e->graph->nodes[i].id);
  size_t len = strlen(name.text);
  snprintf(name.text + len, sizeof(name.text)-len, "_%u", e->statement);
  return name;
}

static bool s_output(NativeEmitter *e, const LDKPreparedScriptLink *link,
    u32 depth, u32 layout)
{
  u32 i = link->from, pin = ldk_script_pin_root(link->from_pin);
  const LDKScriptNode *n = &e->graph->nodes[i];
  if (!s_tick(e, i, depth)) return false;
  const LDKScriptOperator *op = ldki_script_operator(n->kind);
  FILE *f = e->file;
  LDKTypeRef root_type = LDK_FIELD_VOID;
  bool matrix_column = link->from_pin != pin && ldk_script_node_pin_type(n,pin,true,&root_type) &&
      (root_type == LDK_FIELD_MAT2 || root_type == LDK_FIELD_MAT3 || root_type == LDK_FIELD_MAT4);
  if (matrix_column)
    fprintf(f,"native_mat%u_column(",ldk_script_type_member_count(root_type));
  if (op && e->cached[i]) fputs(s_expression_name(e, i).text, f);
  else if (op)
  {
    if (!s_operator(e, i, op, depth, layout)) return false;
  }
  else switch (n->kind)
  {
  case LDK_SCRIPT_NODE_FLOAT:
    if (!s_float(f, n->value)) return s_error(e, i, "invalid float literal");
    break;
  case LDK_SCRIPT_NODE_STRING: s_string(f, n->string); break;
  case LDK_SCRIPT_NODE_VARIABLE_GET:
    if (e->cached[i]) fputs(s_expression_name(e, i).text, f);
    else fprintf(f, "self->%s", s_var(e, e->prepared->nodes[i].variable_index).text);
    break;
  case LDK_SCRIPT_NODE_LOCAL_ENTRY:
  case LDK_SCRIPT_NODE_ON_EVENT:
  {
    if (i != e->entry) return s_error(e, i, "argument belongs to a different entry");
    bool local = n->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY;
    u32 p = pin - (local ? LDK_SCRIPT_PIN_FUNCTION_RESULT : LDK_SCRIPT_PIN_EVENT_ARGUMENT);
    const char *label = local ?
        ldk_script_function_find(e->graph, n->function_id)->inputs[p].name :
        e->prepared->nodes[i].meta->parameters[p].name;
    fputs(s_argument(label, p).text, f);
    break;
  }
  case LDK_SCRIPT_NODE_FUNCTION:
    if (s_complex_native(e,i))
    {
      const LDKFunctionMeta *meta = e->prepared->nodes[i].meta;
      u32 slot = pin - LDK_SCRIPT_PIN_FUNCTION_RESULT;
      LDKTypeRef type = slot ? meta->outputs[slot-1].type : meta->return_type;
      if (meta->pure)
      {
        if (!e->cached[i]) return s_error(e,i,"unprepared complex expression");
        fprintf(f,"complex_out_%u_%u[%u]",i,e->statement,slot);
      }
      else
      {
        if (!e->visible[i]) return s_error(e,i,"unavailable complex result");
        fprintf(f,"complex_result_%u[%u]",i,slot);
      }
      if (LDK_TYPE_KIND(type) != LDK_FIELD_ARRAY) fprintf(f,".%s",s_member(type));
      break;
    }
    if (e->prepared->nodes[i].meta->pure)
    {
      if (e->cached[i])
        fputs(s_expression_name(e, i).text, f);
      else
      {
        const LDKMetaFunction *native = s_native(e, i);
        if (!native || !s_native_call(e, i, native, depth, layout)) return false;
      }
      break;
    }
    /* fall through */
  case LDK_SCRIPT_NODE_LOCAL_CALL:
  case LDK_SCRIPT_NODE_TRIGGER_EVENT:
    if (!e->visible[i])
      return s_error(e, i, "execution result is not available in this lexical scope");
    fputs(s_result(e, i, pin-LDK_SCRIPT_PIN_FUNCTION_RESULT).text, f);
    break;
  case LDK_SCRIPT_NODE_ARRAY_CREATE:
  case LDK_SCRIPT_NODE_ARRAY_DESTROY:
  case LDK_SCRIPT_NODE_ARRAY_IS_ALIVE:
  case LDK_SCRIPT_NODE_ARRAY_COUNT:
  case LDK_SCRIPT_NODE_ARRAY_CLEAR:
  case LDK_SCRIPT_NODE_ARRAY_ADD:
  case LDK_SCRIPT_NODE_ARRAY_INSERT:
  case LDK_SCRIPT_NODE_ARRAY_REMOVE:
  case LDK_SCRIPT_NODE_ARRAY_GET:
  case LDK_SCRIPT_NODE_ARRAY_SET:
  case LDK_SCRIPT_NODE_ARRAY_FOR_EACH:
  case LDK_SCRIPT_NODE_FOR_RANGE:
  case LDK_SCRIPT_NODE_FOR_EACH_ENTITY:
  case LDK_SCRIPT_NODE_FOR_EACH_COMPONENT:
    if (!e->visible[i]) return s_error(e,i,"scope/array result not available");
    fputs(s_result(e,i,pin == LDK_SCRIPT_PIN_ARRAY_AUX).text,f);
    break;
  case LDK_SCRIPT_NODE_UI_COMBO:
  case LDK_SCRIPT_NODE_UI_PANEL:
  case LDK_SCRIPT_NODE_UI_SCROLLVIEW:
    if (!e->visible[i])
      return s_error(e, i, "UI result is not available in this lexical scope");
    fputs(s_result(e, i, 0).text, f);
    break;
  default: return s_error(e, i, "unsupported data producer");
  }
  u32 member = link->from_pin >> 8u, current = pin;
  for (; member; member >>= 4u)
  {
    LDKTypeRef type;
    if (!ldk_script_node_pin_type(n, current, true, &type))
      return s_error(e, i, "invalid output member");
    if (matrix_column && current == pin)
    {
      u32 index = (member & 15u)-1;
      fprintf(f,", %uu)",index);
      current = ldk_script_pin_child(current,index);
      continue;
    }
    u32 index = (member & 15u)-1;
    const char *name = ldk_script_type_member_name(type, index);
    if (!name) return s_error(e, i, "invalid output member");
    fprintf(f, ".%s", name);
    current = ldk_script_pin_child(current, index);
  }
  return true;
}

/* Share a pure call only within one statement, as the original evaluator
 * does. Never hoist across an action, branch, or variable assignment. */
static void s_abort(NativeEmitter *e);
static bool s_scan_input(NativeEmitter *e, u32 i, u32 p, u32 depth);
static bool s_complex_call_emit(NativeEmitter *e,u32 i,bool pure);

static bool s_scan_output(NativeEmitter *e, u32 i, u32 depth)
{
  if (e->unavailable_iterator != UINT32_MAX) return true;
  if (!s_tick(e, i, depth)) return false;
  const LDKScriptNode *n = &e->graph->nodes[i];
  /* Unlike an effectful result read before execution (a lowering error),
   * iterator reads outside the Body are a defined runtime error. Keep it
   * on the executed path, including when a Branch skips this statement. */
  if (e->unit && !e->visible[i] &&
      (n->kind == LDK_SCRIPT_NODE_FOR_RANGE ||
       n->kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY ||
       n->kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT ||
       n->kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH))
  {
    e->unavailable_iterator = i;
    return true;
  }
  const LDKScriptOperator *op = ldki_script_operator(n->kind);
  bool pure = n->kind == LDK_SCRIPT_NODE_FUNCTION && e->prepared->nodes[i].meta->pure;
  /* Snapshot mutable strings before passing them to a call or storing a
   * result. The builder may be overwritten by a nested local function. */
  if (e->unit && n->kind == LDK_SCRIPT_NODE_VARIABLE_GET &&
      n->variable_type == LDK_FIELD_STRING)
  {
    if (!e->uses[i]++) e->order[e->order_count++] = (NativeExpression){i, 0};
    return true;
  }
  if (!pure && !op) return true;
  bool checked = e->unit && op && op->input == op->output && op->input != LDK_FIELD_BOOL;
  if ((pure || checked) && e->uses[i]++) return true;
  u32 count = pure ? e->prepared->nodes[i].meta->parameter_count :
      ldk_script_node_variadic_count(n);
  if (!pure && !count) count = op->unary ? 1 : 2;
  for (u32 p = 0; p < count; ++p)
  {
    if (!s_scan_input(e, i, p, depth+1)) return false;
    if (e->unavailable_iterator != UINT32_MAX)
    {
      /* A checked variadic operator may already have evaluated earlier
       * operands. Preserve earlier arithmetic errors before the bad read. */
      if (checked && !op->unary && p > 1)
        e->order[e->order_count++] = (NativeExpression){i, p};
      return true;
    }
  }
  if (pure || checked)
    e->order[e->order_count++] = (NativeExpression){i, count};
  return true;
}

static bool s_scan_input(NativeEmitter *e, u32 i, u32 p, u32 depth)
{
  if (e->unavailable_iterator != UINT32_MAX) return true;
  const LDKPreparedScriptNode *n = &e->prepared->nodes[i];
  if (!n->inputs[p]) return true; /* actual emission diagnoses unbound pins */
  if (!(n->literal_mask & (1u << p)))
    return s_scan_output(e, e->prepared->links[n->inputs[p]-1].from, depth);
  const LDKPreparedScriptLiteral *literal = &e->prepared->literals[n->inputs[p]-1];
  if (e->unit && ldki_script_reference_type(literal->type) && literal->text[0])
  {
    s_indent(e->file, e->indent);
    fprintf(e->file, "if (self->ref_%u.type != %uu) { self->execution_error = (LDKCompiledScriptError){%uu, \"unresolved reference\"}; ",
        n->inputs[p], literal->type, e->graph->nodes[i].id);
    s_abort(e); fputs(" }\n",e->file);
  }
  for (u32 j = n->sub_inputs[p]; j; j = e->prepared->links[j-1].next_sub_input)
    if (!s_scan_output(e, e->prepared->links[j-1].from, depth)) return false;
  return true;
}

/* Memory failures stop the current function and propagate through local calls.
 * Keep the successful function's ordinary typed C return value. */
static void s_unwind(NativeEmitter *e, u32 indent)
{
  for (u32 j = e->ui_depth; j; --j)
  {
    s_indent(e->file, indent);
    fprintf(e->file, "ldk_script_ui_scope_end(&scope_%u);\n", e->ui_scopes[j-1]);
  }
}

static void s_abort(NativeEmitter *e)
{
  if (e->ui_depth)
  {
    fputc('\n', e->file);
    s_unwind(e, e->indent+1);
    s_indent(e->file, e->indent+1);
  }
  const LDKScriptNode *entry = &e->graph->nodes[e->entry];
  const LDKScriptFunction *fn = entry->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY ?
      ldk_script_function_find(e->graph, entry->function_id) : NULL;
  if (fn && fn->output_count == 1)
    fprintf(e->file, "return (%s){0};", s_type(fn->outputs[0].type));
  else fputs("return;", e->file);
  if (e->ui_depth)
  {
    fputc('\n', e->file);
    s_indent(e->file, e->indent);
  }
}

static void s_check_string(NativeEmitter *e, const char *name, u32 id,
    const char *message)
{
  s_indent(e->file, e->indent);
  fprintf(e->file, "if (!%s) { self->execution_error = (LDKCompiledScriptError){%uu, \"%s\"}; ",
      name, id, message);
  s_abort(e);
  fputs(" }\n", e->file);
}

static bool s_prepare_expressions(NativeEmitter *e, u32 i)
{
  size_t count = e->graph->node_count;
  memset(e->uses, 0, count*sizeof(*e->uses));
  memset(e->cached, 0, count*sizeof(*e->cached));
  e->order_count = 0;
  e->unavailable_iterator = UINT32_MAX;
  ++e->statement;
  const LDKScriptNode *n = &e->graph->nodes[i];
  for (u32 p = 0; p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
  {
    LDKTypeRef type;
    if (ldk_script_node_input_type(n, p, &type) && !s_scan_input(e, i, p, 0))
      return false;
  }
  for (u32 p = 0; p < e->order_count; ++p)
  {
    u32 from = e->order[p].node;
    const LDKScriptNode *producer = &e->graph->nodes[from];
    bool getter = producer->kind == LDK_SCRIPT_NODE_VARIABLE_GET;
    const LDKScriptOperator *op = ldki_script_operator(producer->kind);
    if (op)
    {
      NativeName value = s_expression_name(e, from);
      FILE *f = e->file;
      u32 inputs = e->order[p].input_count;
      s_indent(f, e->indent);
      fprintf(f, "%s %s = ", s_type(op->input), value.text);
      if (!s_input(e, from, 0, 0, e->indent)) return false;
      fputs(";\n", f);
      for (u32 p = op->unary ? 0u : 1u; p < inputs; ++p)
      {
        s_indent(f, e->indent);
        fprintf(f, "self->execution_error.message = %s(%s, ", op->function, value.text);
        if (!op->unary)
        {
          if (!s_input(e, from, p, 0, e->indent)) return false;
          fputs(", ", f);
        }
        fprintf(f, "&%s);\n", value.text);
        s_indent(f, e->indent);
        fprintf(f, "if (self->execution_error.message) { self->execution_error.node_id = %uu; ", producer->id);
        s_abort(e); fputs(" }\n", f);
      }
      e->cached[from] = true;
      continue;
    }
    LDKTypeRef type = getter ? producer->variable_type :
        e->prepared->nodes[from].meta->return_type;
    bool string = e->unit && type == LDK_FIELD_STRING;
    if (!getter && s_complex_native(e,from))
    {
      if (!s_complex_call_emit(e,from,true)) return false;
      e->cached[from] = true; continue;
    }
    if (e->uses[from] < 2 && !string) continue;
    NativeName value = s_expression_name(e, from);
    s_indent(e->file, e->indent);
    fprintf(e->file, "%s %s = ", s_type(type), value.text);
    if (string) fputs("ldk_script_native_copy_string(", e->file);
    if (getter)
      fprintf(e->file, "self->%s", s_var(e, e->prepared->nodes[from].variable_index).text);
    else
    {
      const LDKMetaFunction *native = s_native(e, from);
      if (!native || !s_native_call(e, from, native, 0, e->indent)) return false;
    }
    if (string) fputc(')', e->file);
    fputs(";\n", e->file);
    if (string) s_check_string(e, value.text, producer->id, "cannot snapshot string");
    e->cached[from] = true;
  }
  return true;
}

static bool s_complex_call_emit(NativeEmitter *e,u32 i,bool pure)
{
  FILE *f = e->file;
  const LDKFunctionMeta *meta = e->prepared->nodes[i].meta;
  const LDKScriptNode *n = &e->graph->nodes[i];
  NativeName out = {{0}};
  if (pure) snprintf(out.text,sizeof out.text,"complex_out_%u_%u",i,e->statement);
  else snprintf(out.text,sizeof out.text,"complex_result_%u",i);
  s_indent(f,e->indent);
  fprintf(f,"LDKFunctionValue complex_args_%u_%u[%u] = {0};\n",i,e->statement,meta->parameter_count?meta->parameter_count:1);
  if (pure || !e->visible[i])
  { s_indent(f,e->indent); fprintf(f,"LDKFunctionValue %s[%u] = {0};\n",out.text,meta->output_count+1); }
  for (u32 p=0;p<meta->parameter_count;++p)
  {
    LDKTypeRef type=meta->parameters[p].type;
    s_indent(f,e->indent); fprintf(f,"complex_args_%u_%u[%u] = ",i,e->statement,p);
    bool array=LDK_TYPE_KIND(type)==LDK_FIELD_ARRAY;
    if (!array) fprintf(f,"(LDKFunctionValue){.type = %uu, .%s = ",type,s_member(type));
    if (!s_input(e,i,p,0,e->indent)) return false;
    fputs(array?";\n":"};\n",f);
  }
  s_indent(f,e->indent);
  fprintf(f,"u32 previous_node_%u_%u = ldk_script_native_node_enter(native_node_key(self->key,%uu));\n",i,e->statement,n->id);
  s_indent(f,e->indent); fprintf(f,"bool ok_%u_%u = ",i,e->statement);
  if (ldki_script_catalog_property(meta))
  { fputs("ldk_script_native_property(",f); s_string(f,meta->name); fprintf(f,", %uu, ",meta->signature); }
  else fprintf(f,"ldk_generated_invoke_%u(",i);
  fprintf(f,"complex_args_%u_%u, %s);\n",i,e->statement,out.text);
  s_indent(f,e->indent); fprintf(f,"ldk_script_native_node_leave(previous_node_%u_%u);\n",i,e->statement);
  s_indent(f,e->indent); fprintf(f,"if (!ok_%u_%u) { self->execution_error = (LDKCompiledScriptError){%uu, \"native argument or property error\"}; ",i,e->statement,n->id);
  s_abort(e); fputs(" }\n",f);
  for (u32 p=0;p<=meta->output_count;++p)
  {
    LDKTypeRef t=p?meta->outputs[p-1].type:meta->return_type;
    if(t!=LDK_FIELD_STRING) continue;
    s_indent(f,e->indent); fprintf(f,"%s[%u].string = ldk_script_native_copy_string(%s[%u].string);\n",out.text,p,out.text,p);
    NativeName str={{0}}; snprintf(str.text,sizeof str.text,"%.130s[%u].string",out.text,p);
    s_check_string(e,str.text,n->id,"cannot snapshot string result");
  }
  if (!pure && !e->visible[i]) e->visible[i] = e->indent;
  return true;
}

static u32 s_next(NativeEmitter *e, u32 i, u32 pin)
{
  const LDKPreparedScriptNode *n = &e->prepared->nodes[i];
  for (u32 p = 0; p < n->output_count; ++p)
  {
    const LDKPreparedScriptLink *link =
        &e->prepared->links[e->prepared->outputs[n->output_start+p]];
    if (link->from_pin == pin) return link->to;
  }
  return e->graph->node_count;
}

static bool s_statement(NativeEmitter *e, u32 i, u32 nesting, bool *returned);

static bool s_branch(NativeEmitter *e, u32 i, u32 nesting, bool *returned)
{
  ++e->indent;
  bool ok = s_statement(e, i, nesting, returned);
  for (u32 j = 0; j < e->graph->node_count; ++j)
    if (e->visible[j] >= e->indent) e->visible[j] = 0;
  --e->indent;
  return ok;
}

static bool s_declare_result(NativeEmitter *e, u32 i, u32 slot,
    LDKTypeRef type, bool zero)
{
  const char *t = s_type(type);
  if (!t || type == LDK_FIELD_VOID || (!e->unit && type == LDK_FIELD_STRING))
    return s_error(e, i, "unsupported stored result type");
  if (!e->visible[i]) fprintf(e->file, "%s ", t);
  fputs(s_result(e, i, slot).text, e->file);
  if (zero) fprintf(e->file, " = (%s){0}", t);
  return true;
}

/* Each scope has a lexical body and a typed result, when applicable. The
 * generated cleanup is also emitted at early returns and error exits. */
static bool s_ui_scope(NativeEmitter *e, u32 i, u32 nesting, bool *returned)
{
  const LDKScriptNode *n = &e->graph->nodes[i];
  const char *kind = NULL, *fields[4] = {0};
  u32 count = 0;
  bool panel = n->kind == LDK_SCRIPT_NODE_UI_PANEL;
  bool scroll = n->kind == LDK_SCRIPT_NODE_UI_SCROLLVIEW;
  switch (n->kind)
  {
  case LDK_SCRIPT_NODE_UI_WINDOW:
    kind = "WINDOW"; count = 4;
    fields[0]="title"; fields[1]="rect"; fields[2]="title_bar"; fields[3]="transparent"; break;
  case LDK_SCRIPT_NODE_UI_HORIZONTAL: kind = "HORIZONTAL"; break;
  case LDK_SCRIPT_NODE_UI_VERTICAL: kind = "VERTICAL"; break;
  case LDK_SCRIPT_NODE_UI_PANEL:
    kind = "PANEL"; count = 2; fields[0]="title"; fields[1]="expanded"; break;
  case LDK_SCRIPT_NODE_UI_SCROLLVIEW:
    kind = "SCROLLVIEW"; count = 2; fields[0]="scroll"; fields[1]="horizontal"; break;
  case LDK_SCRIPT_NODE_UI_FONT:
    kind = "FONT"; count = 2; fields[0]="font"; fields[1]="height"; break;
  case LDK_SCRIPT_NODE_UI_TEXT_COLOR:
    kind = "TEXT_COLOR"; count = 1; fields[0]="color"; break;
  default: return s_error(e, i, "unrecognized UI scope");
  }
  if (!e->unit || e->ui_depth >= LDKI_SCRIPT_NESTING_LIMIT)
    return s_error(e, i, "UI scope requires the instance runtime");
  FILE *f = e->file;
  u32 scope = e->statement;
  s_indent(f, e->indent);
  fprintf(f, "LDKScriptUIScope scope_%u;\n", scope);
  s_indent(f, e->indent);
  fprintf(f, "self->execution_error = ldk_script_ui_scope_begin(&scope_%u, native_node_key(self->key,%uu), "
      "LDK_SCRIPT_NODE_UI_%s, (LDKScriptUIScopeArgs){", scope, n->id, kind);
  if (!count) fputs("0", f);
  for (u32 p = 0; p < count; ++p)
  {
    if (p) fputs(",", f);
    fputc('\n', f); s_indent(f, e->indent+1);
    fprintf(f, ".%s = ", fields[p]);
    if (!s_input(e, i, p, 0, e->indent+1)) return false;
  }
  if (count) { fputc('\n', f); s_indent(f, e->indent); }
  fputs("});\n", f); s_indent(f, e->indent);
  fprintf(f,"if (self->execution_error.message) { self->execution_error.node_id = %uu; ",n->id);
  s_abort(e); fputs(" }\n", f);
  if ((panel || scroll) && (e->used[i] & 1u))
  {
    s_indent(f, e->indent);
    if (!s_declare_result(e, i, 0, panel ? LDK_FIELD_BOOL : LDK_FIELD_VEC2, false))
      return false;
    fprintf(f, " = scope_%u.%s;\n", scope, panel ? "body" : "scroll");
    if (!e->visible[i]) e->visible[i] = e->indent;
  }
  if (panel)
  {
    s_indent(f, e->indent); fprintf(f, "if (scope_%u.body)\n", scope);
  }
  s_indent(f, e->indent); fputs("{\n", f);
  e->ui_scopes[e->ui_depth++] = scope;
  bool body_returned = false;
  if (!s_branch(e, s_next(e, i, LDK_SCRIPT_PIN_EXEC_BODY), nesting+1, &body_returned))
    return false;
  --e->ui_depth;
  s_indent(f, e->indent); fputs("}\n", f);
  /* A collapsed panel skips its body, so it can still complete normally. */
  *returned = body_returned && !panel;
  if (!*returned)
  {
    s_indent(f, e->indent);
    fprintf(f, "ldk_script_ui_scope_end(&scope_%u);\n", scope);
  }
  return true;
}

static void s_call_guard(NativeEmitter *e, u32 id)
{
  fprintf(e->file, "if (self->execution_error.message) { self->execution_error.node_id = %uu; ", id);
  s_abort(e);
  fputs(" }\n", e->file);
}

static bool s_statement(NativeEmitter *e, u32 i, u32 nesting, bool *returned)
{
  FILE *f = e->file;
  *returned = false;
  while (i < e->graph->node_count)
  {
    if (!s_tick(e, i, nesting)) return false;
    const LDKScriptNode *n = &e->graph->nodes[i];
    const LDKFunctionMeta *meta = e->prepared->nodes[i].meta;
    if (n->kind == LDK_SCRIPT_NODE_SEQUENCE)
    {
      u32 count = n->sequence_count ? n->sequence_count : 2;
      for (u32 p = 0; p < count; ++p)
      {
        if (!s_statement(e, s_next(e, i, LDK_SCRIPT_PIN_SEQUENCE_FIRST+p), nesting+1, returned))
          return false;
        if (*returned) break;
      }
      return true;
    }
    if (e->unit)
    {
      s_indent(f,e->indent);
      fprintf(f,"if (*self->steps >= %uu) { self->execution_error = (LDKCompiledScriptError){%uu, \"execution budget exceeded\"}; ",LDKI_SCRIPT_EXECUTION_BUDGET,n->id);
      s_abort(e); fputs(" }\n",f); s_indent(f,e->indent); fputs("++*self->steps;\n",f);
    }
    if (!s_prepare_expressions(e, i)) return false;
    if (e->unavailable_iterator != UINT32_MAX)
    {
      /* This statement cannot complete. Report the producer, not the
       * consumer; unwind any active outer scopes using the normal error path.
       * No C expression may reference an iterator local outside its Body. */
      s_indent(f, e->indent);
      fprintf(f, "self->execution_error = (LDKCompiledScriptError){%uu, "
          "\"iterator output read outside its Body\"};\n",
          e->graph->nodes[e->unavailable_iterator].id);
      s_indent(f, e->indent);
      s_abort(e);
      fputc('\n', f);
      *returned = true;
      return true;
    }
    if (n->kind == LDK_SCRIPT_NODE_BRANCH)
    {
      s_indent(f, e->indent);
      fputs("if (", f);
      if (!s_input(e, i, 0, 0, e->indent)) return false;
      fputs(")\n", f); s_indent(f, e->indent); fputs("{\n", f);
      bool yes, no = false;
      if (!s_branch(e, s_next(e, i, LDK_SCRIPT_PIN_EXEC_OUT), nesting+1, &yes)) return false;
      s_indent(f, e->indent); fputs("}\n", f);
      u32 other = s_next(e, i, LDK_SCRIPT_PIN_EXEC_FALSE);
      if (other < e->graph->node_count)
      {
        s_indent(f, e->indent); fputs("else\n", f);
        s_indent(f, e->indent); fputs("{\n", f);
        if (!s_branch(e, other, nesting+1, &no)) return false;
        s_indent(f, e->indent); fputs("}\n", f);
      }
      *returned = yes && no;
      return true;
    }
    if (n->kind == LDK_SCRIPT_NODE_LOCAL_RETURN)
    {
      const LDKScriptFunction *fn = ldk_script_function_find(e->graph, n->function_id);
      if (fn->output_count > 1)
        for (u32 p = 0; p < fn->output_count; ++p)
        {
          s_indent(f, e->indent); fprintf(f, "*out_%u = ", p);
          if (!s_input(e, i, p, 0, e->indent)) return false;
          fputs(";\n", f);
        }
      if (e->ui_depth && fn->output_count == 1)
      {
        s_indent(f, e->indent);
        fprintf(f, "%s return_value_%u = ", s_type(fn->outputs[0].type), e->statement);
        if (!s_input(e, i, 0, 0, e->indent)) return false;
        fputs(";\n", f);
        s_unwind(e, e->indent);
        s_indent(f, e->indent);
        fprintf(f, "return return_value_%u;\n", e->statement);
        *returned = true;
        return true;
      }
      s_unwind(e, e->indent); s_indent(f, e->indent); fputs("return", f);
      if (fn->output_count == 1)
      {
        fputc(' ', f);
        if (!s_input(e, i, 0, 0, e->indent)) return false;
      }
      fputs(";\n", f);
      *returned = true;
      return true;
    }
    if (n->kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH ||
        n->kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY || n->kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT)
    {
      if (!e->unit || e->ui_depth + 2 >= LDKI_SCRIPT_NESTING_LIMIT)
        return s_error(e,i,"iteration requires instance runtime");
      u32 scope = e->statement, inner = scope + 1000000u;
      bool array = n->kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH;
      NativeName value = s_result(e,i,0), index = s_result(e,i,1);
      LDKTypeRef type = array ? LDK_TYPE_ELEMENT(n->variable_type) : LDK_FIELD_ENTITY;
      s_indent(f,e->indent); fprintf(f,"LDKScriptUIScope scope_%u;\n",scope);
      s_indent(f,e->indent);
      if (array)
      {
        fprintf(f,"self->execution_error = ldk_script_native_array_snapshot(&scope_%u, %uu, %uu, ",scope,n->id,n->variable_type);
        if (!s_input(e,i,0,0,e->indent)) return false;
      }
      else
      {
        bool filter = n->kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT;
        fprintf(f,"self->execution_error = ldk_script_native_entity_snapshot(&scope_%u, %uu, %s, ",scope,n->id,filter?"true":"false");
        if (filter) { if (!s_input(e,i,0,0,e->indent)) return false; }
        else fputs("0",f);
      }
      fputs(", self->steps);\n",f); s_indent(f,e->indent);
      fputs("if (self->execution_error.message) { ",f); s_abort(e); fputs(" }\n",f);
      e->ui_scopes[e->ui_depth++] = scope;
      s_indent(f,e->indent);
      fprintf(f,"for (u32 %s = 0; %s < scope_%u.snapshot_count; ++%s)\n",index.text,index.text,scope,index.text);
      s_indent(f,e->indent); fputs("{\n",f); ++e->indent;
      s_indent(f,e->indent); fprintf(f,"LDKFunctionValue item_%u;\n",scope);
      s_indent(f,e->indent); fprintf(f,"if (!ldk_script_native_snapshot_get(&scope_%u, %s, &item_%u)) continue;\n",scope,index.text,scope);
      s_indent(f,e->indent); fprintf(f,"%s %s = item_%u.%s;\n",s_type(type),value.text,scope,s_member(type));
      s_indent(f,e->indent); fprintf(f,"LDKScriptUIScope scope_%u;\n",inner);
      s_indent(f,e->indent); fprintf(f,"self->execution_error = ldk_script_native_loop_begin(&scope_%u, native_node_key(self->key,%uu), ",inner,n->id);
      if (array) fprintf(f,"%s, 0",index.text); else fprintf(f,"%s.index, %s.version",value.text,value.text);
      fputs(", self->steps);\n",f); s_indent(f,e->indent); fprintf(f,"if (self->execution_error.message) { self->execution_error.node_id = %uu; ",n->id); s_abort(e); fputs(" }\n",f);
      e->visible[i] = e->indent; e->ui_scopes[e->ui_depth++] = inner;
      bool body_returned = false;
      if (!s_branch(e,s_next(e,i,LDK_SCRIPT_PIN_EXEC_BODY),nesting+1,&body_returned)) return false;
      --e->ui_depth; e->visible[i] = 0;
      if (!body_returned) { s_indent(f,e->indent); fprintf(f,"ldk_script_ui_scope_end(&scope_%u);\n",inner); }
      --e->indent; s_indent(f,e->indent); fputs("}\n",f);
      --e->ui_depth; s_indent(f,e->indent); fprintf(f,"ldk_script_ui_scope_end(&scope_%u);\n",scope);
    }
    else if (n->kind == LDK_SCRIPT_NODE_UI_COMBO)
    {
      s_indent(f,e->indent);
      if (!s_declare_result(e,i,0,LDK_FIELD_U32,true)) return false;
      fputs(";\n",f); s_indent(f,e->indent);
      fprintf(f,"self->execution_error = ldk_script_native_combo(native_node_key(self->key,%uu), ",n->id);
      if (!s_input(e,i,0,0,e->indent)) return false;
      fputs(", ",f); if (!s_input(e,i,1,0,e->indent)) return false;
      fprintf(f,", &%s);\n",s_result(e,i,0).text);
      s_indent(f,e->indent); fprintf(f,"if (self->execution_error.message) { self->execution_error.node_id = %uu; ",n->id); s_abort(e); fputs(" }\n",f);
      if (!e->visible[i]) e->visible[i] = e->indent;
    }
    else if (n->kind == LDK_SCRIPT_NODE_FOR_RANGE)
    {
      if (!e->unit || e->ui_depth >= LDKI_SCRIPT_NESTING_LIMIT)
        return s_error(e,i,"range requires instance runtime");
      u32 scope = e->statement;
      s_indent(f,e->indent); fprintf(f,"i32 range_start_%u = ",scope);
      if (!s_input(e,i,0,0,e->indent)) return false;
      fputs(";\n",f); s_indent(f,e->indent); fprintf(f,"i32 range_end_%u = ",scope);
      if (!s_input(e,i,1,0,e->indent)) return false;
      fputs(";\n",f); s_indent(f,e->indent);
      NativeName loopname = s_result(e,i,0); const char *idx = loopname.text;
      fprintf(f,"for (i32 %s = range_start_%u; %s < range_end_%u; ++%s)\n",idx,scope,idx,scope,idx);
      s_indent(f,e->indent); fputs("{\n",f);
      ++e->indent;
      s_indent(f,e->indent); fprintf(f,"LDKScriptUIScope scope_%u;\n",scope);
      s_indent(f,e->indent); fprintf(f,"self->execution_error = ldk_script_native_loop_begin(&scope_%u, native_node_key(self->key,%uu), (u32)%s, 0, self->steps);\n",scope,n->id,idx);
      s_indent(f,e->indent); fprintf(f,"if (self->execution_error.message) { self->execution_error.node_id = %uu; ",n->id); s_abort(e); fputs(" }\n",f);
      e->visible[i] = e->indent; e->ui_scopes[e->ui_depth++] = scope;
      bool body_returned = false;
      u32 cost = e->steps;
      if (!s_branch(e,s_next(e,i,LDK_SCRIPT_PIN_EXEC_BODY),nesting+1,&body_returned)) return false;
      --e->ui_depth; e->visible[i] = 0;
      /* Static entry charge includes one body; each iteration charges one more
       * step here. The budget of nested calls is independently checked. */
      (void)cost;
      if (!body_returned) { s_indent(f,e->indent); fprintf(f,"ldk_script_ui_scope_end(&scope_%u);\n",scope); }
      --e->indent; s_indent(f,e->indent); fputs("}\n",f);
    }
    else if (ldk_script_node_is_ui(n->kind))
    {
      if (!s_ui_scope(e, i, nesting, returned)) return false;
      if (*returned) return true;
    }
    else if (n->kind == LDK_SCRIPT_NODE_FUNCTION && s_complex_native(e,i))
    {
      if (!s_complex_call_emit(e,i,false)) return false;
    }
    else if (n->kind == LDK_SCRIPT_NODE_FUNCTION)
    {
      const LDKMetaFunction *native = s_native(e, i);
      if (!native) return false;
      if (meta->pure) return s_error(e, i, "unsupported execution call");
      bool widget = e->unit && s_ui_widget(native->name);
      bool query = e->unit && LDK_TYPE_KIND(meta->return_type) == LDK_FIELD_COLLECTION;
      if (query)
      {
        s_indent(f,e->indent);
        fprintf(f,"u32 previous_node_%u = ldk_script_native_node_enter(native_node_key(self->key,%uu));\n",e->statement,n->id);
      }
      const char *module = s_module(native);
      if (module)
      {
        s_indent(f, e->indent);
        fprintf(f, "if (!ldk_module_get(%s)) { self->execution_error = "
            "(LDKCompiledScriptError){%uu, \"native module unavailable\"}; ",
            module, n->id);
        s_abort(e); fputs(" }\n", f);
      }
      if (widget)
      {
        s_indent(f, e->indent);
        fprintf(f, "self->execution_error.message = ldk_script_ui_widget_begin(native_node_key(self->key,%uu), %s);\n",
            n->id, s_ui_requires_layout(native->name) ? "true" : "false");
        s_indent(f, e->indent); s_call_guard(e, n->id);
      }
      for (u32 p = 1; p <= meta->output_count; ++p)
      {
        s_indent(f, e->indent);
        if (!s_declare_result(e, i, p, meta->outputs[p-1].type, true)) return false;
        fputs(";\n", f);
      }
      s_indent(f, e->indent);
      if (meta->return_type != LDK_FIELD_VOID && (e->used[i] & 1u))
      {
        if (!s_declare_result(e, i, 0, meta->return_type, false)) return false;
        fputs(" = ", f);
      }
      bool string = e->unit && meta->return_type == LDK_FIELD_STRING;
      bool used = (e->used[i] & 1u) != 0;
      /* Even unused string returns must observe allocation errors. */
      if (string && !used) fprintf(f, "const char *unused_string_%u = ", e->statement);
      if (string) fputs("ldk_script_native_copy_string(", f);
      if (!s_native_call(e, i, native, 0, e->indent)) return false;
      if (string) fputc(')', f);
      fputs(";\n", f);
      if (query)
      {
        s_indent(f,e->indent); fprintf(f,"ldk_script_native_node_leave(previous_node_%u);\n",e->statement);
      }
      if (widget)
      {
        s_indent(f, e->indent);
        fputs("self->execution_error.message = ldk_script_ui_widget_end();\n", f);
        s_indent(f, e->indent); s_call_guard(e, n->id);
      }
      if (string)
      {
        NativeName value = s_result(e, i, 0);
        if (!used) snprintf(value.text, sizeof(value.text), "unused_string_%u", e->statement);
        s_check_string(e, value.text, n->id, "cannot snapshot string result");
      }
      if (!e->visible[i]) e->visible[i] = e->indent;
    }
    else if (n->kind == LDK_SCRIPT_NODE_LOCAL_CALL)
    {
      const LDKScriptFunction *fn = ldk_script_function_find(e->graph, n->callee_id);
      if (!fn) return s_error(e, i, "missing local function");
      if (fn->import_function_id)
      {
        if (!e->unit) return s_error(e, i, "import requires bundle unit");
        u32 call = e->statement;
        s_indent(f, e->indent);
        fprintf(f, "LDKFunctionValue args_%u[%u] = {0}, out_%u[%u] = {0};\n",
            call, fn->input_count ? fn->input_count : 1, call, fn->output_count ? fn->output_count : 1);
        for (u32 p = 0; p < fn->input_count; ++p)
        {
          if (!s_type(fn->inputs[p].type)) return s_error(e, i, "unsupported imported input");
          s_indent(f, e->indent);
          bool array = LDK_TYPE_KIND(fn->inputs[p].type) == LDK_FIELD_ARRAY;
          fprintf(f,"args_%u[%u] = ",call,p);
          if (!array) fprintf(f,"(LDKFunctionValue){.type = %uu, .%s = ",fn->inputs[p].type,s_member(fn->inputs[p].type));
          if (!s_input(e, i, p, 0, e->indent)) return false;
          fputs(array?";\n":"};\n", f);
        }
        s_indent(f, e->indent);
        fprintf(f, "LDKCompiledScriptCall call_%u = {.print = self->print, .user = self->print_user, "
            ".steps = self->steps, .depth = self->depth, .key = native_node_key(self->key,%uu), .node_id = %uu};\n", call, n->id, n->id);
        s_indent(f, e->indent);
        fprintf(f, "self->execution_error = ldk_public_%s_%u(&call_%u, args_%u, out_%u);\n",
            e->unit->import_names[fn-e->graph->functions], fn->import_function_id, call, call, call);
        s_indent(f, e->indent); fputs("if (self->execution_error.message) { ", f);
        s_abort(e); fputs(" }\n", f);
        for (u32 p = 0; p < fn->output_count; ++p)
        {
          if (!s_type(fn->outputs[p].type)) return s_error(e, i, "unsupported imported output");
          s_indent(f, e->indent);
          if (!s_declare_result(e, i, p, fn->outputs[p].type, false)) return false;
          fprintf(f," = out_%u[%u]",call,p);
          if (LDK_TYPE_KIND(fn->outputs[p].type)!=LDK_FIELD_ARRAY) fprintf(f,".%s",s_member(fn->outputs[p].type));
          fputs(";\n",f);
        }
        if (!e->visible[i]) e->visible[i] = e->indent;
        i = s_next(e, i, LDK_SCRIPT_PIN_EXEC_OUT);
        continue;
      }
      if (e->unit)
      {
        u32 target = 0;
        while (target < e->graph->node_count &&
            (e->graph->nodes[target].kind != LDK_SCRIPT_NODE_LOCAL_ENTRY ||
             e->graph->nodes[target].function_id != fn->id)) ++target;
        if (target == e->graph->node_count || !e->cost[target] ||
            e->cost[target] > LDKI_SCRIPT_EXECUTION_BUDGET - e->steps)
          return s_error(e, i, "expanded local call exceeds native entry budget");
        e->steps += e->cost[target];
      }
      if (e->unit)
      {
        s_indent(f,e->indent);
        fprintf(f,"u32 previous_key_%u = self->key; self->key = native_node_key(self->key,%uu);\n",e->statement,n->id);
      }
      if (fn->output_count > 1)
        for (u32 p = 0; p < fn->output_count; ++p)
        {
          s_indent(f, e->indent);
          if (!s_declare_result(e, i, p, fn->outputs[p].type, true)) return false;
          fputs(";\n", f);
        }
      s_indent(f, e->indent);
      if (fn->output_count == 1 && (e->used[i] & 1u))
      {
        if (!s_declare_result(e, i, 0, fn->outputs[0].type, false)) return false;
        fputs(" = ", f);
      }
      fprintf(f, "%s(self", s_function(e, fn).text);
      for (u32 p = 0; p < fn->input_count; ++p)
      {
        fputs(", ", f);
        if (!s_input(e, i, p, 0, e->indent)) return false;
      }
      if (fn->output_count > 1)
        for (u32 p = 0; p < fn->output_count; ++p)
          fprintf(f, ", &%s", s_result(e, i, p).text);
      fputs(");\n", f);
      if (e->unit)
      {
        s_indent(f,e->indent); fprintf(f,"self->key = previous_key_%u;\n",e->statement);
      }
      if (s_has_error(e))
      {
        s_indent(f, e->indent);
        fputs("if (self->execution_error.message) { ", f);
        s_abort(e);
        fputs(" }\n", f);
      }
      if (!e->visible[i]) e->visible[i] = e->indent;
    }
    else if (n->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT)
    {
      if (!e->unit || !meta) return s_error(e, i, "event requires bundle unit");
      u32 call = e->statement;
      s_indent(f, e->indent);
      fprintf(f, "LDKFunctionValue event_args_%u[%u] = {0};\n", call,
          meta->parameter_count ? meta->parameter_count : 1);
      for (u32 p = 0; p < meta->parameter_count; ++p)
      {
        LDKTypeRef type = meta->parameters[p].type;
        if (!s_member(type)) return s_error(e, i, "unsupported event parameter");
        s_indent(f, e->indent);
        fprintf(f, "event_args_%u[%u] = (LDKFunctionValue){.type = %uu, .%s = ",
            call, p, type, s_member(type));
        if (!s_input(e, i, p, 0, e->indent)) return false;
        fputs("};\n", f);
      }
      s_indent(f, e->indent);
      if (!s_declare_result(e, i, 0, LDK_FIELD_BOOL, false)) return false;
      fputs(" = ldk_event_emit(", f); s_string(f, meta->name);
      fprintf(f, ", %uu, event_args_%u, %uu);\n", meta->signature, call, meta->parameter_count);
      if (!e->visible[i]) e->visible[i] = e->indent;
    }
    else if (n->kind >= LDK_SCRIPT_NODE_ARRAY_CREATE && n->kind <= LDK_SCRIPT_NODE_ARRAY_SET)
    {
      if (!e->unit) return s_error(e,i,"array requires instance runtime");
      u32 call = e->statement;
      s_indent(f,e->indent);
      fprintf(f,"LDKFunctionValue array_args_%u[3] = {0}, array_out_%u[2] = {0};\n",call,call);
      for (u32 p = 0; p < 3; ++p)
      {
        LDKTypeRef type;
        if (!ldk_script_node_input_type(n,p,&type)) continue;
        s_indent(f,e->indent);
        fprintf(f,"array_args_%u[%u] = (LDKFunctionValue){.type = %uu, .%s = ",call,p,type,s_member(type));
        if (!s_input(e,i,p,0,e->indent)) return false;
        fputs("};\n",f);
      }
      s_indent(f,e->indent);
      fprintf(f,"self->execution_error.message = ldki_script_collection_execute(%uu, %uu, array_args_%u, array_out_%u);\n", n->kind,n->variable_type,call,call);
      s_indent(f,e->indent); s_call_guard(e,n->id);
      for (u32 p = 0; p < 2; ++p)
      {
        LDKTypeRef t;
        if (!ldk_script_node_pin_type(n,p ? LDK_SCRIPT_PIN_ARRAY_AUX : LDK_SCRIPT_PIN_FLOAT_OUT,true,&t)) continue;
        s_indent(f,e->indent);
        if (!s_declare_result(e,i,p,t,false)) return false;
        fprintf(f," = array_out_%u[%u].%s;\n",call,p,s_member(t));
      }
      if (!e->visible[i]) e->visible[i] = e->indent;
    }
    else if (n->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
    {
      NativeName var = s_var(e, e->prepared->nodes[i].variable_index);
      bool string = n->variable_type == LDK_FIELD_STRING;
      if (string && !e->unit)
        return s_error(e, i, "persistent strings require the instance runtime");
      s_indent(f, e->indent);
      if (string)
      {
        fprintf(f, "const char *stored_%u = ldk_script_native_store_string(%uu, ",
            e->statement, n->variable_id);
        if (!s_input(e, i, 0, 0, e->indent)) return false;
        fputs(");\n", f);
        NativeName stored = {{0}};
        snprintf(stored.text, sizeof(stored.text), "stored_%u", e->statement);
        s_check_string(e, stored.text, n->id, "cannot store string");
        s_indent(f, e->indent);
        fprintf(f, "self->%s = %s;\n", var.text, stored.text);
      }
      else
      {
        fprintf(f, "self->%s = ", var.text);
        if (!s_input(e, i, 0, 0, e->indent)) return false;
        fputs(";\n", f);
      }
    }
    else if (n->kind == LDK_SCRIPT_NODE_PRINT)
    {
      s_indent(f, e->indent);
      if (e->unit) fprintf(f, "float print_value_%u = ", e->statement);
      else fputs("printf(\"%g\\n\", (double)", f);
      if (!s_input(e, i, 0, 0, e->indent)) return false;
      if (e->unit)
      {
        fputs(";\n", f); s_indent(f, e->indent);
        fprintf(f, "if (self->print) self->print(print_value_%u, self->print_user);\n", e->statement);
      }
      else fputs(");\n", f);
    }
    else return s_error(e, i, "unsupported execution node");
    i = s_next(e, i, LDK_SCRIPT_PIN_EXEC_OUT);
  }
  return true;
}

static bool s_signature(NativeEmitter *e, u32 i, bool declaration)
{
  const LDKScriptNode *n = &e->graph->nodes[i];
  bool local = n->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY;
  const LDKScriptFunction *fn = local ? ldk_script_function_find(e->graph, n->function_id) : NULL;
  const LDKFunctionMeta *event = e->prepared->nodes[i].meta;
  const char *ret = local && fn->output_count == 1 ? s_type(fn->outputs[0].type) : "void";
  if (!ret || (!e->unit && local && fn->output_count == 1 && fn->outputs[0].type == LDK_FIELD_STRING))
    return s_error(e, i, "unsupported function return type");
  NativeName name = local ? s_function(e, fn) : s_name("on_", event->name, n->id);
  if (local || e->unit) fputs("static ", e->file);
  fprintf(e->file, "%s ", ret);
  if (!local) fprintf(e->file, "%s_", s_private_prefix(e));
  fprintf(e->file, "%s(%s *self", name.text, s_state_name(e).text);
  u32 count = local ? fn->input_count : event->parameter_count;
  for (u32 p = 0; p < count; ++p)
  {
    const char *type = s_type(local ? fn->inputs[p].type : event->parameters[p].type);
    if (!type) return s_error(e, i, "unsupported argument type");
    fprintf(e->file, ", %s %s", type,
        s_argument(local ? fn->inputs[p].name : event->parameters[p].name, p).text);
  }
  if (local && fn->output_count > 1)
    for (u32 p = 0; p < fn->output_count; ++p)
    {
      const char *type = s_type(fn->outputs[p].type);
      if (!type || (!e->unit && fn->outputs[p].type == LDK_FIELD_STRING))
        return s_error(e, i, "unsupported output parameter type");
      fprintf(e->file, ", %s *out_%u", type, p);
    }
  fputs(declaration ? ");\n" : ")\n", e->file);
  return true;
}

static bool s_entry(NativeEmitter *e, u32 i)
{
  e->entry = i;
  e->indent = 1;
  e->steps = 0;
  e->ui_depth = 0;
  memset(e->visible, 0, e->graph->node_count*sizeof(*e->visible));
  if (!s_signature(e, i, false)) return false;
  fputs("{\n", e->file);
  bool returned;
  if (!s_statement(e, s_next(e, i, LDK_SCRIPT_PIN_EXEC_OUT), 0, &returned)) return false;
  const LDKScriptNode *n = &e->graph->nodes[i];
  if (n->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY &&
      ldk_script_function_find(e->graph, n->function_id)->output_count && !returned)
    return s_error(e, i, "not all paths return declared outputs");
  fputs("}\n\n", e->file);
  if (e->cost) e->cost[i] = e->steps + 1u;
  return true;
}

/* Metadata paths may be absolute, but C includes must be relative to a
 * directory actually supplied to the C compiler. */
static char *s_header_fullpath(const char *path)
{
#ifdef _WIN32
  char *full = _fullpath(NULL, path, 0);
#else
  char *full = realpath(path, NULL);
#endif
  if (full)
    for (char *p = full; *p; ++p)
      if (*p == '\\')
        *p = '/';
  return full;
}

static bool s_header_prefix(const char *path, const char *root, size_t length)
{
#ifdef _WIN32
  return !_strnicmp(path, root, length);
#else
  return !strncmp(path, root, length);
#endif
}

static bool s_header_shadowed(NativeEmitter *e, u32 root, const char *relative)
{
  for (u32 j = 0; j < root; ++j)
  {
    const char *dir = e->include_dirs[j];
    size_t size = strlen(dir) + strlen(relative) + 2u;
    char *candidate = malloc(size);
    if (!candidate)
      return true;
    snprintf(candidate, size, "%s/%s", dir, relative);
    FILE *file = fopen(candidate, "rb");
    free(candidate);
    if (file)
    {
      fclose(file);
      return true;
    }
  }
  return false;
}

static bool s_header_include(NativeEmitter *e, u32 i,
    const LDKMetaFunction *fn)
{
  char *full = s_header_fullpath(fn->source_path);
  if (!full)
    return s_error(e, i, "cannot resolve native header");
  const char *relative = NULL;
  for (u32 j = 0; j < e->include_dir_count; ++j)
  {
    const char *root = e->include_dirs[j];
    size_t length = strlen(root);
    while (length && root[length - 1u] == '/')
      --length;
    if (strlen(full) > length && full[length] == '/' &&
        s_header_prefix(full, root, length) &&
        !s_header_shadowed(e, j, full + length + 1u))
    {
      relative = full + length + 1u;
      break;
    }
  }
  /* Direct CLI calls without include directories can use the engine's
   * standard include/ tree. Game headers require explicit include roots. */
  if (!relative && !e->include_dir_count &&
      !ldki_script_catalog_native_is_game(fn))
  {
    for (const char *p = full; *p; ++p)
      if ((p == full || p[-1] == '/') && !strncmp(p, "include/", 8))
        relative = p + 8;
  }
  if (!relative || !*relative || strpbrk(relative, "\r\n<>"))
  {
    free(full);
    return s_error(e, i, "native header is outside or shadowed by include directories");
  }
  fprintf(e->file, "#include <%s>\n", relative);
  free(full);
  return true;
}

/* Include declaration headers known to Comet. Source-file-only game
 * declarations intentionally require a declaration supplied by the caller. */
static bool s_headers(NativeEmitter *e)
{
  fputs("#include <ldk_script.h>\n#include <math.h>\n#include <stdio.h>\n", e->file);
  for (u32 i = 0; i < e->graph->node_count; ++i)
  {
    if (e->graph->nodes[i].kind != LDK_SCRIPT_NODE_FUNCTION) continue;
    const LDKMetaFunction *fn = ldki_script_catalog_native(e->prepared->nodes[i].meta);
    if (!fn || !fn->source_path) continue;
    const char *path = fn->source_path;
    const char *base = path;
    for (const char *p = path; *p; ++p)
      if (*p == '/' || *p == '\\') base = p+1;
    const char *ext = strrchr(base, '.');
    if (!ext || strcmp(ext, ".h"))
    {
      if (e->unit)
      {
        if (!ldki_script_catalog_native_is_game(fn)) return s_error(e,i,"native declaration requires a header");
        fprintf(e->file,"extern %s %s(",fn->return_type,fn->name);
        for (u32 j=0;j<fn->native_count;++j)
        {
          const LDKMetaNativeParameter *p=&fn->native[j];
          fprintf(e->file,"%s%s%s%s",j?", ":"",p->is_const?"const ":"",p->type,p->pointer?" *":"");
        }
        fputs(fn->native_count?");\n":"void);\n",e->file);
      }
      continue;
    }
    if (!ldki_script_catalog_native_is_game(fn) &&
        (!strcmp(base, "ldk_script.h") || !strcmp(base, "ldk_script_math.h")))
      continue;
    bool seen = false;
    for (u32 j = 0; j < i; ++j)
    {
      if (e->graph->nodes[j].kind != LDK_SCRIPT_NODE_FUNCTION) continue;
      const LDKMetaFunction *other = ldki_script_catalog_native(e->prepared->nodes[j].meta);
      if (other && other->source_path && !strcmp(other->source_path, path)) seen = true;
    }
    if (seen) continue;
    if (!s_header_include(e, i, fn))
      return false;
  }
  fputc('\n', e->file);
  return true;
}

/* Validation rejects recursive call graphs. Emit callees first so their
 * expanded cost is available when accounting for a caller. */
static bool s_generate_local(NativeEmitter *e, u32 i, u32 depth)
{
  if (e->cost[i]) return true;
  if (depth >= LDKI_SCRIPT_NESTING_LIMIT)
    return s_error(e, i, "native local call nesting limit exceeded");
  u32 owner = e->graph->nodes[i].function_id;
  for (u32 j = 0; j < e->graph->node_count; ++j)
  {
    const LDKScriptNode *n = &e->graph->nodes[j];
    if (n->kind != LDK_SCRIPT_NODE_LOCAL_CALL || n->function_id != owner) continue;
    for (u32 k = 0; k < e->graph->node_count; ++k)
      if (e->graph->nodes[k].kind == LDK_SCRIPT_NODE_LOCAL_ENTRY &&
          e->graph->nodes[k].function_id == n->callee_id &&
          !s_generate_local(e, k, depth+1u)) return false;
  }
  return s_entry(e, i);
}

static bool s_generate(NativeEmitter *e)
{
  FILE *f = e->file;
  fputs(e->unit ? "/* Generated native C: script bodies above the bundle adapters. */\n"
      "#include \"ldk_script_bundle.h\"\n#include \"ldk_script_operators.h\"\n#include <string.h>\n" :
      "/* Experimental native C translation; not a compiled-script module. */\n", f);
  if (e->has_ui) fputs("#include \"ldk_script_native_ui.h\"\n", f);
  if (e->has_context) fputs("#include <ldk.h>\n", f);
  if (!s_headers(e)) return false;
  fputs("static inline float native_float_min(float a,float b){return a<b?a:b;}\n"
      "static inline float native_float_max(float a,float b){return a>b?a:b;}\n"
      "static inline i32 native_i32_min(i32 a,i32 b){return a<b?a:b;}\n"
      "static inline i32 native_i32_max(i32 a,i32 b){return a>b?a:b;}\n",f);
  fputs("static inline Mat2 native_mat2_columns(Vec2 a, Vec2 b) { return (Mat2){.m={a.x,a.y,b.x,b.y}}; }\n"
      "static inline Mat3 native_mat3_columns(Vec3 a, Vec3 b, Vec3 c) { return (Mat3){.m={a.x,a.y,a.z,b.x,b.y,b.z,c.x,c.y,c.z}}; }\n"
      "static inline Mat4 native_mat4_columns(Vec4 a, Vec4 b, Vec4 c, Vec4 d) { return (Mat4){.m={a.x,a.y,a.z,a.w,b.x,b.y,b.z,b.w,c.x,c.y,c.z,c.w,d.x,d.y,d.z,d.w}}; }\n"
      "static inline Vec2 native_mat2_column(Mat2 a,u32 c) { return (Vec2){a.m[2*c],a.m[2*c+1]}; }\n"
      "static inline Vec3 native_mat3_column(Mat3 a,u32 c) { return (Vec3){a.m[3*c],a.m[3*c+1],a.m[3*c+2]}; }\n"
      "static inline Vec4 native_mat4_column(Mat4 a,u32 c) { return (Vec4){a.m[4*c],a.m[4*c+1],a.m[4*c+2],a.m[4*c+3]}; }\n",f);
  if (e->unit)
  {
    fputs("static inline u32 native_node_key(u32 parent,u32 id) { if(!parent) return id; u32 k=((parent*16777619u)^id)*16777619u; return k?k:1u; }\n",f);
    for (u32 i = 0; i < e->graph->node_count; ++i)
      if (e->graph->nodes[i].kind == LDK_SCRIPT_NODE_FUNCTION && s_complex_native(e,i))
      {
        const LDKMetaFunction *native = ldki_script_catalog_native(e->prepared->nodes[i].meta);
        if (native) ldki_script_write_invoker(f,ldki_script_catalog_native_state(native),native,i);
      }
  }
  if (e->unit)
    for (u32 j = 0; j < e->graph->function_count; ++j)
      if (e->graph->functions[j].import_function_id)
        fprintf(f, "#include \"%s.h\"\n", e->unit->import_names[j]);
  for (u32 i = 0; i < e->graph->node_count; ++i)
    if (e->graph->nodes[i].kind == LDK_SCRIPT_NODE_ENTITY_EQUAL)
    {
      fputs("static inline bool native_entity_equal(LDKEntity a, LDKEntity b)\n"
            "{\n    return a.index == b.index && a.version == b.version;\n}\n\n", f);
      break;
    }
  fprintf(f, "typedef struct %s\n{\n", s_state_name(e).text);
  if (e->unit)
    fputs("    LDKCompiledScriptPrint print;\n    void *print_user;\n    u32 *steps;\n    u32 depth, key;\n", f);
  if (s_has_error(e))
    fputs("    LDKCompiledScriptError execution_error;\n", f);
  else if (!(e->unit && e->has_print) && !e->graph->variable_count)
    fputs("    char unused;\n", f);
  for (u32 i = 0; i < e->graph->variable_count; ++i)
  {
    const LDKScriptVariable *v = &e->graph->variables[i];
    const char *type = s_type(v->type);
    if (!type) return s_error(e, UINT32_MAX, "unsupported persistent variable type");
    fprintf(f, "    %s %s;\n", type, s_var(e, i).text);
  }
  if (e->unit)
    for (u32 i = 0; i < e->prepared->literal_count; ++i)
      if (ldki_script_reference_type(e->prepared->literals[i].type) && e->prepared->literals[i].text[0])
        fprintf(f, "    LDKFunctionValue ref_%u;\n", i+1);
  fprintf(f, "} %s;\n\n%svoid %s_init(%s *self)\n{\n",
      s_state_name(e).text, e->unit ? "static " : "",
      s_private_prefix(e), s_state_name(e).text);
  fprintf(f, "    *self = (%s){0};\n", s_state_name(e).text);
  for (u32 i = 0; i < e->graph->variable_count; ++i)
  {
    const LDKScriptVariable *v = &e->graph->variables[i];
    LDKFunctionValue value;
    if ((ldki_script_reference_type(v->type) && v->initial[0] &&
         !(e->unit && ldk_script_type_is_asset(v->type))) ||
        !ldki_script_variable_initial(v, &value))
      return s_error(e, UINT32_MAX, "persistent variable requires symbolic binding");
    fprintf(f, "    self->%s = ", s_var(e,i).text);
    if (!s_constant(e, &value, UINT32_MAX, 0, 1, 0, 1)) return false;
    fputs(";\n", f);
  }
  fputs("}\n\n", f);
  for (u32 i = 0; i < e->graph->node_count; ++i)
    if (e->graph->nodes[i].kind == LDK_SCRIPT_NODE_LOCAL_ENTRY &&
        !s_signature(e, i, true)) return false;
  fputc('\n', f);
  for (u32 i = 0; i < e->graph->node_count; ++i)
    if (e->graph->nodes[i].kind == LDK_SCRIPT_NODE_LOCAL_ENTRY &&
        !(e->unit ? s_generate_local(e, i, 0) : s_entry(e, i)))
      return false;
  for (u32 p = 0; p < e->prepared->entry_count; ++p)
    if (!s_entry(e, e->prepared->entries[p])) return false;
  return !ferror(f);
}

bool ldki_script_emit_native_c(const LDKScript *graph,
    const LDKPreparedScript *prepared, const char *name, const char *path,
    const char **include_dirs, u32 include_dir_count, LDKScriptResult *result)
{
  if (!name || !*name || strlen(name) > 63 ||
      (*name >= '0' && *name <= '9'))
    return ldki_script_error(result, "Native C: invalid name");
  for (const char *p = name; *p; ++p)
    if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
          (*p >= '0' && *p <= '9') || *p == '_'))
      return ldki_script_error(result, "Native C: invalid name");
  NativeEmitter e = {.graph = graph, .prepared = prepared, .result = result,
      .name = name, .include_dirs = include_dirs,
      .include_dir_count = include_dir_count};
  size_t count = graph->node_count ? graph->node_count : 1;
  e.visible = calloc(count, sizeof(*e.visible));
  e.used = calloc(count, sizeof(*e.used));
  e.uses = calloc(count, sizeof(*e.uses));
  e.order = calloc(count, sizeof(*e.order));
  e.cached = calloc(count, sizeof(*e.cached));
  char *tmp = malloc(strlen(path)+5);
  bool ok = tmp && e.visible && e.used && e.uses && e.order && e.cached;
  if (!ok) ldki_script_error(result, "Native C: allocation failed");
  if (ok)
  {
    sprintf(tmp, "%s.tmp", path);
    e.file = fopen(tmp, "wbx");
    if (!e.file) ok = ldki_script_error(result, "Native C: cannot create temporary output");
  }
  if (ok)
  {
    for (u32 j = 0; j < graph->link_count; ++j)
    {
      const LDKPreparedScriptLink *link = &prepared->links[j];
      u32 pin = ldk_script_pin_root(link->from_pin);
      if (!link->execution && pin >= LDK_SCRIPT_PIN_FUNCTION_RESULT &&
          pin < LDK_SCRIPT_PIN_FUNCTION_RESULT + LDK_FUNCTION_OUTPUT_CAPACITY)
        e.used[link->from] |= 1u << (pin-LDK_SCRIPT_PIN_FUNCTION_RESULT);
      else if (!link->execution && pin == LDK_SCRIPT_PIN_FLOAT_OUT &&
          (graph->nodes[link->from].kind == LDK_SCRIPT_NODE_UI_PANEL ||
           graph->nodes[link->from].kind == LDK_SCRIPT_NODE_UI_SCROLLVIEW))
        e.used[link->from] |= 1u;
    }
    ok = s_generate(&e);
    if (fclose(e.file) != 0) ok = false;
    if (ok)
    {
#ifdef _WIN32
      ok = MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING) != 0;
#else
      ok = rename(tmp, path) == 0;
#endif
    }
    if (!ok) remove(tmp);
  }
  if (!ok && !result->error[0]) ldki_script_error(result, "Native C: emission failed");
  free(tmp); free(e.visible); free(e.used);
  free(e.uses); free(e.order); free(e.cached);
  return ok;
}

static const char *s_member(LDKTypeRef type)
{
  if (ldki_script_collection_type_valid(type)) return "uint64";
  switch (type)
  {
  case LDK_FIELD_BOOL: return "boolean";
  case LDK_FIELD_I32: return "int32";
  case LDK_FIELD_U32: return "uint32";
  case LDK_FIELD_U64: return "uint64";
  case LDK_FIELD_FLOAT: return "f32";
  case LDK_FIELD_ENTITY: return "entity";
  case LDK_FIELD_STRING: return "string";
  case LDK_FIELD_VEC2: return "vec2";
  case LDK_FIELD_VEC3: return "vec3";
  case LDK_FIELD_VEC4: return "vec4";
  case LDK_FIELD_QUAT: return "quat";
  case LDK_FIELD_QUATDUAL: return "quatdual";
  case LDK_FIELD_MAT2: return "mat2";
  case LDK_FIELD_MAT3: return "mat3";
  case LDK_FIELD_MAT4: return "mat4";
  case LDK_FIELD_ASSET_MESH: return "mesh";
  case LDK_FIELD_ASSET_FONT: return "font";
  case LDK_FIELD_ASSET_IMAGE: return "image";
  case LDK_FIELD_ASSET_MATERIAL: return "material";
  case LDK_FIELD_ASSET_SKYBOX: return "skybox";
  case LDK_FIELD_ASSET_AUDIO: return "audio";
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION: return "animation";
  case LDK_FIELD_ASSET_TEXTURE_ATLAS: return "atlas";
  case LDK_FIELD_ASSET_PREFAB: return "prefab";
  default: return NULL;
  }
}

/* Public functions are validated stateless, so they can use independent
 * stack frames while preserving the calling instance's resource ownership. */
static bool s_public(NativeEmitter *e)
{
  FILE *f = e->file;
  for (u32 j = 0; j < e->graph->function_count; ++j)
  {
    const LDKScriptFunction *fn = &e->graph->functions[j];
    if (!fn->is_public || fn->import_function_id) continue;
    u32 i = 0;
    while (i < e->graph->node_count &&
        (e->graph->nodes[i].kind != LDK_SCRIPT_NODE_LOCAL_ENTRY ||
         e->graph->nodes[i].function_id != fn->id)) ++i;
    if (i == e->graph->node_count) return s_error(e, i, "missing public entry");
    fprintf(f, "LDKCompiledScriptError ldk_public_%s_%u(const LDKCompiledScriptCall *call, "
        "const LDKFunctionValue *args, LDKFunctionValue *out)\n{\n", e->name, fn->id);
    fputs("    if (!call", f);
    if (fn->input_count) fputs(" || !args", f);
    if (fn->output_count) fputs(" || !out", f);
    for (u32 p=0; p<fn->input_count; ++p)
    {
      if (!s_type(fn->inputs[p].type)) return s_error(e,i,"unsupported public input");
      fprintf(f, " || args[%u].type != %uu", p, fn->inputs[p].type);
      if (fn->inputs[p].type == LDK_FIELD_STRING) fprintf(f, " || !args[%u].string", p);
    }
    fputs(") return (LDKCompiledScriptError){0, \"invalid public function arguments\"};\n", f);
    fprintf(f, "    if (call->depth >= %uu) return (LDKCompiledScriptError){call->node_id, \"local call nesting limit exceeded\"};\n", LDKI_SCRIPT_NESTING_LIMIT);
    fprintf(f, "    u32 local_steps = 0; u32 *steps = call->steps ? call->steps : &local_steps;\n"
        "    if (*steps > %uu - %uu) return (LDKCompiledScriptError){call->node_id, \"execution budget exceeded\"};\n"
        "    *steps += %uu;\n", LDKI_SCRIPT_EXECUTION_BUDGET, e->cost[i], e->cost[i]);
    fprintf(f, "    %s self = {0};\n    self.print = call->print; self.print_user = call->user; "
        "self.steps = steps; self.depth = call->depth+1u; self.key = call->key;\n", s_state_name(e).text);
    for (u32 p=0; p<fn->output_count; ++p)
    {
      if (!s_type(fn->outputs[p].type))
        return s_error(e,i,"unsupported public output");
      fprintf(f, "    %s value_%u = {0};\n", s_type(fn->outputs[p].type), p);
    }
    fputs("    ", f);
    if (fn->output_count == 1) fputs("value_0 = ", f);
    fprintf(f, "%s(&self", s_function(e,fn).text);
    for (u32 p=0; p<fn->input_count; ++p)
    {
      fprintf(f,", args[%u]",p);
      if (LDK_TYPE_KIND(fn->inputs[p].type)!=LDK_FIELD_ARRAY) fprintf(f,".%s",s_member(fn->inputs[p].type));
    }
    if (fn->output_count > 1)
      for (u32 p=0; p<fn->output_count; ++p) fprintf(f, ", &value_%u", p);
    fputs(");\n    if (self.execution_error.message) return self.execution_error;\n", f);
    for (u32 p=0; p<fn->output_count; ++p)
    {
      if (LDK_TYPE_KIND(fn->outputs[p].type)==LDK_FIELD_ARRAY) fprintf(f,"    out[%u] = value_%u;\n",p,p);
      else fprintf(f,"    out[%u] = (LDKFunctionValue){.type = %uu, .%s = value_%u};\n",p,fn->outputs[p].type,s_member(fn->outputs[p].type),p);
    }
    fputs("    return (LDKCompiledScriptError){0};\n}\n\n", f);
  }
  return true;
}

/* The native script bodies never invoke the reflective host. The generated
 * adapter is solely the existing bundle ABI: state, bindings and events. */
static bool s_bundle(NativeEmitter *e)
{
  FILE *f = e->file;
  const LDKScript *g = e->graph;
  const char *name = e->name;
  const char *local = s_private_prefix(e);
  NativeName state = s_state_name(e);
  if (!s_public(e)) return false;
  fputs("/* LDK bundle ABI adapters (not script logic). */\n", f);
  fprintf(f, "static void s_initialize(void *state)\n{\n    %s_init(state);\n}\n\n", local);
  fprintf(f, "static bool s_read(const void *state, u32 id, LDKFunctionValue *out)\n"
      "{\n    const %s *self = state;\n    if (!self || !out) return false;\n"
      "    switch (id)\n    {\n", state.text);
  for (u32 i = 0; i < g->variable_count; ++i)
  {
    const LDKScriptVariable *v = &g->variables[i];
    if (v->function_id) continue;
    if (LDK_TYPE_KIND(v->type) == LDK_FIELD_ARRAY)
    { fprintf(f, "    case %uu: *out = self->%s; return true;\n", v->id, s_var(e,i).text); continue; }
    fprintf(f, "    case %uu: *out = (LDKFunctionValue){.type = %uu, .%s = self->%s}; return true;\n",
        v->id, v->type, s_member(v->type), s_var(e,i).text);
  }
  fputs("    default: return false;\n    }\n}\n\n", f);
  fprintf(f, "static bool s_bind(void *state, u32 id, const LDKFunctionValue *value)\n"
      "{\n    %s *self = state;\n    if (!self || !value) return false;\n"
      "    switch (id)\n    {\n", state.text);
  for (u32 i = 0; i < g->variable_count; ++i)
  {
    const LDKScriptVariable *v = &g->variables[i];
    if (v->function_id) continue;
    fprintf(f, "    case %uu: if (value->type != %uu", v->id, v->type);
    if (LDK_TYPE_KIND(v->type) == LDK_FIELD_ARRAY)
    { fprintf(f, ") return false; self->%s = *value; return true;\n", s_var(e,i).text); continue; }
    if (v->type == LDK_FIELD_STRING) fputs(" || !value->string", f);
    fprintf(f, ") return false;\n"
        "        self->%s = value->%s; return true;\n",
        s_var(e,i).text, s_member(v->type));
  }
  fputs("    default: return false;\n    }\n}\n\n", f);
  fprintf(f, "static bool s_resolve(void *state, LDKCompiledScriptResolve resolve, void *user)\n"
      "{\n    %s *self = state;\n    LDKFunctionValue value;\n"
      "    (void)self; (void)resolve; (void)user; (void)value;\n", state.text);
  for (u32 i = 0; i < e->prepared->literal_count; ++i)
  {
    const LDKPreparedScriptLiteral *ref = &e->prepared->literals[i];
    if (!ldki_script_reference_type(ref->type) || !ref->text[0]) continue;
    fprintf(f, "    if (!resolve(user, 0, %uu, ", ref->type);
    s_string(f, ref->text);
    fprintf(f, ", &self->ref_%u)) self->ref_%u.type = LDK_FIELD_VOID;\n", i+1, i+1);
  }
  for (u32 i = 0; i < g->variable_count; ++i)
  {
    const LDKScriptVariable *v = &g->variables[i];
    if (!ldk_script_type_is_asset(v->type)) continue;
    fprintf(f, "    if (!resolve(user, %uu, %uu, ", v->function_id ? 0u : v->id, v->type);
    s_string(f, v->initial);
    fprintf(f, ", &value)) return false;\n    self->%s = value.%s;\n",
        s_var(e,i).text, s_member(v->type));
  }
  fputs("    return true;\n}\n\n", f);
  for (u32 j = 0; j < e->prepared->entry_count; ++j)
  {
    u32 i = e->prepared->entries[j], id = g->nodes[i].id;
    const LDKFunctionMeta *meta = e->prepared->nodes[i].meta;
    fprintf(f, "static LDKCompiledScriptError s_entry_%u(void *state, const LDKTypedEvent *event,\n"
        "    LDKCompiledScriptPrint print, void *user, u32 *steps)\n"
        "{\n    %s *self = state;\n"
        "    if (!self || !event || strncmp(event->name, ", id, state.text);
    s_string(f, meta->name);
    fprintf(f, ", sizeof(event->name)) ||\n        event->signature != %uu || event->count != %uu",
        meta->signature, meta->parameter_count);
    for (u32 p = 0; p < meta->parameter_count; ++p)
    {
      LDKTypeRef type = meta->parameters[p].type;
      if (!s_member(type)) return s_error(e,i,"unsupported event argument");
      fprintf(f, " ||\n        event->args[%u].type != %uu", p, type);
      if (type == LDK_FIELD_STRING) fprintf(f, " || !event->args[%u].string", p);
    }
    if (!strcmp(meta->name, LDK_EVENT_SCENE_UPDATE_NAME) || !strcmp(meta->name, LDK_EVENT_SCENE_UI_NAME))
      fputs(" ||\n        !isfinite(event->args[0].f32) || event->args[0].f32 < 0.0f", f);
    fprintf(f, ")\n        return (LDKCompiledScriptError){%uu, \"invalid script state or event\"};\n", id);
    fputs("    u32 local_steps = 0; if (!steps) steps = &local_steps;\n", f);
    if (e->cost[i] > LDKI_SCRIPT_EXECUTION_BUDGET)
      return s_error(e,i,"expanded native entry exceeds execution budget");
    fprintf(f, "    if (steps && *steps > %uu - %uu)\n"
        "        return (LDKCompiledScriptError){%uu, \"execution budget exceeded\"};\n"
        "    if (steps) *steps += %uu;\n", LDKI_SCRIPT_EXECUTION_BUDGET, e->cost[i], id, e->cost[i]);
    if (s_has_error(e))
      fputs("    self->execution_error = (LDKCompiledScriptError){0};\n", f);
    fputs("    self->print = print; self->print_user = user; self->steps = steps; self->depth = 0; self->key = 0;\n", f);
    fprintf(f, "    %s_%s(self", local, s_name("on_",meta->name,id).text);
    for (u32 p = 0; p < meta->parameter_count; ++p)
      fprintf(f, ", event->args[%u].%s", p, s_member(meta->parameters[p].type));
    fputs(");\n", f);
    fputs("    self->print = NULL; self->print_user = NULL; self->steps = NULL;\n", f);
    if (s_has_error(e))
      fputs("    return self->execution_error;\n}\n\n", f);
    else fputs("    return (LDKCompiledScriptError){0};\n}\n\n", f);
  }
  if (e->prepared->entry_count)
  {
    fputs("static const LDKCompiledScriptEntry s_entries[] = {\n", f);
    for (u32 j = 0; j < e->prepared->entry_count; ++j)
    {
      u32 i = e->prepared->entries[j], id = g->nodes[i].id;
      const LDKFunctionMeta *meta = e->prepared->nodes[i].meta;
      fputs("    {", f); s_string(f, meta->name);
      fprintf(f, ", %uu, %uu, s_entry_%u},\n", meta->signature, id, id);
    }
    fputs("};\n\n", f);
  }
  fprintf(f, "const LDKCompiledScript ldk_compiled_%s = {\n"
      "    sizeof(%s), s_initialize, s_read, %s, %uu, s_resolve};\n\n"
      "const LDKScriptUnit ldk_unit_%s = {\n    ", name, state.text,
      e->prepared->entry_count ? "s_entries" : "NULL", e->prepared->entry_count, name);
  s_string(f, e->unit->asset);
  fprintf(f, ", %uu, %uu,\n    &ldk_compiled_%s, s_bind};\n",
      e->unit->size, e->unit->hash, name);
  return !ferror(f);
}

bool ldki_script_emit_native_body(const LDKScript *graph,
    const LDKPreparedScript *prepared, const char *name, FILE *file,
    const LDKScriptEmission *unit, LDKScriptResult *result)
{
  NativeEmitter e = {.graph = graph, .prepared = prepared, .result = result,
      .name = name, .file = file, .unit = unit,
      .include_dirs = unit->include_dirs, .include_dir_count = unit->include_dir_count};
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    if (graph->nodes[i].kind == LDK_SCRIPT_NODE_PRINT) e.has_print = true;
    if (ldk_script_node_is_ui(graph->nodes[i].kind) || graph->nodes[i].kind == LDK_SCRIPT_NODE_FOR_RANGE ||
        graph->nodes[i].kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY ||
        graph->nodes[i].kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT ||
        graph->nodes[i].kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH) e.has_ui = true;
    if (graph->nodes[i].kind == LDK_SCRIPT_NODE_FUNCTION)
    {
      const LDKMetaFunction *f = ldki_script_catalog_native(prepared->nodes[i].meta);
      if (f && s_ui_widget(f->name)) e.has_ui = true;
      if (f && s_module(f)) e.has_context = true;
    }
    if (graph->nodes[i].kind == LDK_SCRIPT_NODE_FUNCTION &&
        prepared->nodes[i].meta->return_type == LDK_FIELD_STRING)
      e.has_strings = true;
  }
  for (u32 i = 0; i < graph->variable_count; ++i)
    if (graph->variables[i].type == LDK_FIELD_STRING) e.has_strings = true;
  if (!name[0] || (name[0] >= '0' && name[0] <= '9'))
    return ldki_script_error(result, "Native C: invalid name");
  for (u32 i = 0; i < graph->variable_count; ++i)
    if (!s_type(graph->variables[i].type))
    {
      return s_error(&e, UINT32_MAX, "unsupported persistent type");
    }
  size_t count = graph->node_count ? graph->node_count : 1;
  e.visible = calloc(count, sizeof(*e.visible));
  e.used = calloc(count, sizeof(*e.used));
  e.uses = calloc(count, sizeof(*e.uses));
  e.order = calloc(count, sizeof(*e.order));
  e.cached = calloc(count, sizeof(*e.cached));
  e.cost = calloc(count, sizeof(*e.cost));
  bool ok = e.visible && e.used && e.uses && e.order && e.cached && e.cost;
  if (!ok) ldki_script_error(result, "Native C: allocation failed");
  if (ok)
  {
    for (u32 j = 0; j < graph->link_count; ++j)
    {
      const LDKPreparedScriptLink *link = &prepared->links[j];
      u32 pin = ldk_script_pin_root(link->from_pin);
      if (!link->execution && pin >= LDK_SCRIPT_PIN_FUNCTION_RESULT &&
          pin < LDK_SCRIPT_PIN_FUNCTION_RESULT + LDK_FUNCTION_OUTPUT_CAPACITY)
        e.used[link->from] |= 1u << (pin-LDK_SCRIPT_PIN_FUNCTION_RESULT);
      else if (!link->execution && pin == LDK_SCRIPT_PIN_FLOAT_OUT &&
          (graph->nodes[link->from].kind == LDK_SCRIPT_NODE_UI_PANEL ||
           graph->nodes[link->from].kind == LDK_SCRIPT_NODE_UI_SCROLLVIEW))
        e.used[link->from] |= 1u;
    }
    ok = s_generate(&e) && s_bundle(&e);
  }
  free(e.visible); free(e.used); free(e.uses); free(e.order); free(e.cached);
  free(e.cost);
  return ok;
}
