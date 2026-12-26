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
typedef struct NativeEmitter
{
  const LDKScript *graph;
  const LDKPreparedScript *prepared;
  LDKScriptResult *result;
  FILE *file;
  const char *name;
  u32 entry, indent, steps, statement;
  u32 *visible; /* lexical scope of a previously executed result, or zero */
  u32 *used;    /* bits for connected output slots */
  u32 *uses, *order, order_count; /* pure-expression sharing within a statement */
  bool *cached;
  const LDKScriptEmission *unit; /* NULL for standalone preview */
  bool unsupported, has_print, has_strings;
  u32 *cost; /* conservative expanded cost of each entry */
} NativeEmitter;

typedef struct NativeName { char text[160]; } NativeName;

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
  e->unsupported = true;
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
      if (sub) return s_error(e, i, "split matrix input not supported yet");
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
    return s_error(e, i, "symbolic asset/entity reference needs future binding");
  if (!(reference ? ldki_script_reference_initial(literal->type, literal->text, &value) :
                    ldk_script_literal_parse(literal->type, literal->text, &value)))
    return s_error(e, i, "invalid literal");
  u32 pin = LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + p;
  if (e->graph->nodes[i].kind != LDK_SCRIPT_NODE_FUNCTION &&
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
  return s_name("result_", "", n->id);
}

/* Metadata is the source of truth for the native argument order, including
 * additional outputs. No selection by API name. Reject forms for which this
 * experiment does not yet have a native representation. */
static const LDKMetaFunction *s_native(NativeEmitter *e, u32 i)
{
  const LDKFunctionMeta *meta = e->prepared->nodes[i].meta;
  const LDKMetaFunction *f = ldki_script_catalog_native(meta);
  if (!f || f->context[0] || f->event || !s_type(meta->return_type) ||
      (!e->unit && meta->return_type == LDK_FIELD_STRING) ||
      (meta->pure && (meta->output_count || meta->return_type == LDK_FIELD_VOID)))
    goto unsupported;
  /* These APIs rely on host-created UI scopes / active-node IDs. The
   * four STDX C inline helpers also have no guaranteed external definition. */
  if (e->unit && (!strncmp(f->name, "ldk_script_ui_", 14) ||
      !strcmp(f->name, "float_min") || !strcmp(f->name, "float_max") ||
      !strcmp(f->name, "i32_min") || !strcmp(f->name, "i32_max")))
  {
    s_error(e, i, "call requires compatibility C runtime or inline linkage");
    return NULL;
  }
  for (u32 p = 0; p < f->native_count; ++p)
  {
    const LDKMetaNativeParameter *a = &f->native[p];
    if (a->is_context || a->is_count || a->count_parameter ||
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

static bool s_native_call(NativeEmitter *e, u32 i,
    const LDKMetaFunction *f, u32 depth, u32 layout)
{
  bool multiline = f->native_count > 3;
  for (u32 j = 0; j < f->native_count; ++j)
    if (f->native[j].input && s_complex_input(e, i, f->native[j].input-1))
      multiline = true;
  fprintf(e->file, "%s(", f->name);
  for (u32 j = 0; j < f->native_count; ++j)
  {
    const LDKMetaNativeParameter *a = &f->native[j];
    if (j) fputs(multiline ? "," : ", ", e->file);
    if (multiline) { fputc('\n', e->file); s_indent(e->file, layout+1); }
    if (a->output)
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
  if (e->unit && (op->input == LDK_FIELD_I32 || op->input == LDK_FIELD_U32 ||
      op->input == LDK_FIELD_U64) && op->output == op->input)
    return s_error(e, i, "checked integer arithmetic requires compatibility C");
  if (e->unit && (kind == LDK_SCRIPT_NODE_DIVIDE || kind == LDK_SCRIPT_NODE_MODULO))
  {
    const LDKPreparedScriptNode *node = &e->prepared->nodes[i];
    LDKFunctionValue divisor;
    if (!(node->literal_mask & 2u) || !node->inputs[1] ||
        !ldk_script_literal_parse(LDK_FIELD_FLOAT,
            e->prepared->literals[node->inputs[1]-1].text, &divisor) ||
        !isfinite(divisor.f32) || divisor.f32 == 0.0f)
      return s_error(e, i, "dynamic or zero divisor requires compatibility C");
  }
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
      "string" : e->prepared->nodes[i].meta->name, e->graph->nodes[i].id);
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
  if (op)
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
    if (!e->visible[i])
      return s_error(e, i, "execution result is not available in this lexical scope");
    fputs(s_result(e, i, pin-LDK_SCRIPT_PIN_FUNCTION_RESULT).text, f);
    break;
  default: return s_error(e, i, "unsupported data producer");
  }
  u32 member = link->from_pin >> 8u, current = pin;
  for (; member; member >>= 4u)
  {
    LDKTypeRef type;
    if (!ldk_script_node_pin_type(n, current, true, &type))
      return s_error(e, i, "invalid output member");
    if (type == LDK_FIELD_MAT2 || type == LDK_FIELD_MAT3 || type == LDK_FIELD_MAT4)
      return s_error(e, i, "matrix column output not supported yet");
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
static bool s_scan_input(NativeEmitter *e, u32 i, u32 p, u32 depth);

static bool s_scan_output(NativeEmitter *e, u32 i, u32 depth)
{
  if (!s_tick(e, i, depth)) return false;
  const LDKScriptNode *n = &e->graph->nodes[i];
  const LDKScriptOperator *op = ldki_script_operator(n->kind);
  bool pure = n->kind == LDK_SCRIPT_NODE_FUNCTION && e->prepared->nodes[i].meta->pure;
  /* Snapshot mutable strings before passing them to a call or storing a
   * result. The builder may be overwritten by a nested local function. */
  if (e->unit && n->kind == LDK_SCRIPT_NODE_VARIABLE_GET &&
      n->variable_type == LDK_FIELD_STRING)
  {
    if (!e->uses[i]++) e->order[e->order_count++] = i;
    return true;
  }
  if (!pure && !op) return true;
  if (pure && e->uses[i]++) return true;
  u32 count = pure ? e->prepared->nodes[i].meta->parameter_count :
      ldk_script_node_variadic_count(n);
  if (!pure && !count) count = op->unary ? 1 : 2;
  for (u32 p = 0; p < count; ++p)
    if (!s_scan_input(e, i, p, depth+1)) return false;
  if (pure) e->order[e->order_count++] = i;
  return true;
}

static bool s_scan_input(NativeEmitter *e, u32 i, u32 p, u32 depth)
{
  const LDKPreparedScriptNode *n = &e->prepared->nodes[i];
  if (!n->inputs[p]) return true; /* actual emission diagnoses unbound pins */
  if (!(n->literal_mask & (1u << p)))
    return s_scan_output(e, e->prepared->links[n->inputs[p]-1].from, depth);
  for (u32 j = n->sub_inputs[p]; j; j = e->prepared->links[j-1].next_sub_input)
    if (!s_scan_output(e, e->prepared->links[j-1].from, depth)) return false;
  return true;
}

/* Memory failures stop the current function and propagate through local calls.
 * Keep the successful function's ordinary typed C return value. */
static void s_abort(NativeEmitter *e)
{
  const LDKScriptNode *entry = &e->graph->nodes[e->entry];
  const LDKScriptFunction *fn = entry->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY ?
      ldk_script_function_find(e->graph, entry->function_id) : NULL;
  if (fn && fn->output_count == 1)
    fprintf(e->file, "return (%s){0};", s_type(fn->outputs[0].type));
  else fputs("return;", e->file);
}

static void s_check_string(NativeEmitter *e, const char *name, u32 id,
    const char *message)
{
  s_indent(e->file, e->indent);
  fprintf(e->file, "if (!%s) { self->string_error = (LDKCompiledScriptError){%uu, \"%s\"}; ",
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
    u32 from = e->order[p];
    const LDKScriptNode *producer = &e->graph->nodes[from];
    bool getter = producer->kind == LDK_SCRIPT_NODE_VARIABLE_GET;
    LDKTypeRef type = getter ? producer->variable_type :
        e->prepared->nodes[from].meta->return_type;
    bool string = e->unit && type == LDK_FIELD_STRING;
    if (e->uses[from] < 2 && !string) continue;
    NativeName value = s_expression_name(e, from);
    s_indent(e->file, e->indent);
    fprintf(e->file, "%s %s = ", s_type(type), value.text);
    if (string) fputs("self->host->copy_string(", e->file);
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
    if (!s_prepare_expressions(e, i)) return false;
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
      s_indent(f, e->indent); fputs("return", f);
      if (fn->output_count == 1)
      {
        fputc(' ', f);
        if (!s_input(e, i, 0, 0, e->indent)) return false;
      }
      fputs(";\n", f);
      *returned = true;
      return true;
    }
    if (n->kind == LDK_SCRIPT_NODE_FUNCTION)
    {
      const LDKMetaFunction *native = s_native(e, i);
      if (!native) return false;
      if (meta->pure) return s_error(e, i, "unsupported execution call");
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
      if (string) fputs("self->host->copy_string(", f);
      if (!s_native_call(e, i, native, 0, e->indent)) return false;
      if (string) fputc(')', f);
      fputs(";\n", f);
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
      if (!fn || fn->import_function_id)
        return s_error(e, i, "imported function needs future module integration");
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
      if (e->has_strings)
      {
        s_indent(f, e->indent);
        fputs("if (self->string_error.message) ", f);
        s_abort(e);
        fputc('\n', f);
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
        fprintf(f, "const char *stored_%u = self->host->store_string(%uu, ",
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
    else return s_error(e, i, "unsupported execution node in native prototype");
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
  if (!local) fprintf(e->file, "%s_", e->name);
  fprintf(e->file, "%s(%s_State *self", name.text, e->name);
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
      if (e->unit) return s_error(e, i, "native C requires a C header declaration");
      continue;
    }
    if (!strcmp(base, "ldk_script.h") || !strcmp(base, "ldk_script_math.h")) continue;
    bool seen = false;
    for (u32 j = 0; j < i; ++j)
    {
      if (e->graph->nodes[j].kind != LDK_SCRIPT_NODE_FUNCTION) continue;
      const LDKMetaFunction *other = ldki_script_catalog_native(e->prepared->nodes[j].meta);
      if (other && other->source_path && !strcmp(other->source_path, path)) seen = true;
    }
    if (seen) continue;
    const char *relative = base;
    for (const char *p = path; *p; ++p)
      if (!strncmp(p, "include/", 8) || !strncmp(p, "include\\", 8))
        relative = p+8;
    if (e->unit && ldki_script_catalog_native_is_game(fn))
    {
      /* CMake supplies absolute game metadata paths. Do not guess which
       * project directory is an include root (or collide with an engine header). */
      if (path[0] != '/' && !(path[0] && path[1] == ':'))
        return s_error(e, i, "native game header requires an absolute metadata path");
      relative = path;
    }
    else if (e->unit && relative == base && (path[0] == '/' ||
        (path[0] && path[1] == ':'))) relative = path;
    fputs("#include <", e->file);
    for (const char *p = relative; *p; ++p)
    {
      if (*p == '\n' || *p == '\r' || *p == '>' || *p == '<')
        return s_error(e, i, "invalid header name");
      fputc(*p == '\\' ? '/' : *p, e->file);
    }
    fputs(">\n", e->file);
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
      "#include \"ldk_script_bundle.h\"\n#include <string.h>\n" :
      "/* Experimental native C translation; not a compiled-script module. */\n", f);
  if (!s_headers(e)) return false;
  for (u32 i = 0; i < e->graph->node_count; ++i)
    if (e->graph->nodes[i].kind == LDK_SCRIPT_NODE_ENTITY_EQUAL)
    {
      fputs("static inline bool native_entity_equal(LDKEntity a, LDKEntity b)\n"
            "{\n    return a.index == b.index && a.version == b.version;\n}\n\n", f);
      break;
    }
  fprintf(f, "typedef struct %s_State\n{\n", e->name);
  if (e->unit && e->has_print)
    fputs("    LDKCompiledScriptPrint print;\n    void *print_user;\n", f);
  if (e->has_strings)
    fputs("    const LDKCompiledScriptHost *host;\n    LDKCompiledScriptError string_error;\n", f);
  else if (!(e->unit && e->has_print) && !e->graph->variable_count)
    fputs("    char unused;\n", f);
  for (u32 i = 0; i < e->graph->variable_count; ++i)
  {
    const LDKScriptVariable *v = &e->graph->variables[i];
    const char *type = s_type(v->type);
    if (!type) return s_error(e, UINT32_MAX, "unsupported persistent variable type");
    fprintf(f, "    %s %s;\n", type, s_var(e, i).text);
  }
  fprintf(f, "} %s_State;\n\n%svoid %s_init(%s_State *self)\n{\n", e->name,e->unit ? "static " : "",e->name,e->name);
  fprintf(f, "    *self = (%s_State){0};\n", e->name);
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
    LDKScriptResult *result)
{
  if (!name || !*name || strlen(name) > 63 ||
      (*name >= '0' && *name <= '9'))
    return ldki_script_error(result, "Native C: invalid name");
  for (const char *p = name; *p; ++p)
    if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
          (*p >= '0' && *p <= '9') || *p == '_'))
      return ldki_script_error(result, "Native C: invalid name");
  NativeEmitter e = {.graph = graph, .prepared = prepared, .result = result, .name = name};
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

/* The native script bodies never invoke the reflective host. The generated
 * adapter is solely the existing bundle ABI: state, bindings and events. */
static bool s_bundle(NativeEmitter *e)
{
  FILE *f = e->file;
  const LDKScript *g = e->graph;
  const char *name = e->name;
  fputs("/* LDK bundle ABI adapters (not script logic). */\n", f);
  fprintf(f, "static void s_initialize(void *state)\n{\n    %s_init(state);\n}\n\n", name);
  fprintf(f, "static bool s_read(const void *state, u32 id, LDKFunctionValue *out)\n"
      "{\n    const %s_State *self = state;\n    if (!self || !out) return false;\n"
      "    switch (id)\n    {\n", name);
  for (u32 i = 0; i < g->variable_count; ++i)
  {
    const LDKScriptVariable *v = &g->variables[i];
    if (v->function_id) continue;
    fprintf(f, "    case %uu: *out = (LDKFunctionValue){.type = %uu, .%s = self->%s}; return true;\n",
        v->id, v->type, s_member(v->type), s_var(e,i).text);
  }
  fputs("    default: return false;\n    }\n}\n\n", f);
  fprintf(f, "static bool s_bind(void *state, u32 id, const LDKFunctionValue *value)\n"
      "{\n    %s_State *self = state;\n    if (!self || !value) return false;\n"
      "    switch (id)\n    {\n", name);
  for (u32 i = 0; i < g->variable_count; ++i)
  {
    const LDKScriptVariable *v = &g->variables[i];
    if (v->function_id) continue;
    fprintf(f, "    case %uu: if (value->type != %uu", v->id, v->type);
    if (v->type == LDK_FIELD_STRING) fputs(" || !value->string", f);
    fprintf(f, ") return false;\n"
        "        self->%s = value->%s; return true;\n",
        s_var(e,i).text, s_member(v->type));
  }
  fputs("    default: return false;\n    }\n}\n\n", f);
  fprintf(f, "static bool s_resolve(void *state, LDKCompiledScriptResolve resolve, void *user)\n"
      "{\n    %s_State *self = state;\n    LDKFunctionValue value;\n"
      "    (void)self; (void)resolve; (void)user; (void)value;\n", name);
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
        "    LDKCompiledScriptPrint print, void *user, const LDKCompiledScriptHost *host, u32 *steps)\n"
        "{\n    %s_State *self = state;\n    (void)host;\n"
        "    if (!self || !event || strncmp(event->name, ", id, name);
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
    if (e->cost[i] > LDKI_SCRIPT_EXECUTION_BUDGET)
      return s_error(e,i,"expanded native entry exceeds execution budget");
    fprintf(f, "    if (steps && *steps > %uu - %uu)\n"
        "        return (LDKCompiledScriptError){%uu, \"script execution budget exceeded\"};\n"
        "    if (steps) *steps += %uu;\n", LDKI_SCRIPT_EXECUTION_BUDGET, e->cost[i], id, e->cost[i]);
    if (e->has_strings)
      fprintf(f, "    if (!host || !host->copy_string || !host->store_string)\n"
          "        return (LDKCompiledScriptError){%uu, \"missing script string host\"};\n"
          "    self->host = host;\n    self->string_error = (LDKCompiledScriptError){0};\n", id);
    fputs(e->has_print ? "    self->print = print; self->print_user = user;\n" :
        "    (void)print; (void)user;\n", f);
    fprintf(f, "    %s_%s(self", name, s_name("on_",meta->name,id).text);
    for (u32 p = 0; p < meta->parameter_count; ++p)
      fprintf(f, ", event->args[%u].%s", p, s_member(meta->parameters[p].type));
    fputs(");\n", f);
    if (e->has_print) fputs("    self->print = NULL; self->print_user = NULL;\n", f);
    if (e->has_strings)
      fputs("    self->host = NULL;\n    return self->string_error;\n}\n\n", f);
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
      "    sizeof(%s_State), s_initialize, s_read, %s, %uu, s_resolve};\n\n"
      "const LDKScriptUnit ldk_unit_%s = {\n    ", name, name,
      e->prepared->entry_count ? "s_entries" : "NULL", e->prepared->entry_count, name);
  s_string(f, e->unit->asset);
  fprintf(f, ", %uu, %uu,\n    &ldk_compiled_%s, s_bind};\n",
      e->unit->size, e->unit->hash, name);
  return !ferror(f);
}

bool ldki_script_emit_native_body(const LDKScript *graph,
    const LDKPreparedScript *prepared, const char *name, FILE *file,
    const LDKScriptEmission *unit, LDKScriptResult *result, bool *unsupported)
{
  NativeEmitter e = {.graph = graph, .prepared = prepared, .result = result,
      .name = name, .file = file, .unit = unit};
  *unsupported = false;
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    if (graph->nodes[i].kind == LDK_SCRIPT_NODE_PRINT) e.has_print = true;
    if (graph->nodes[i].kind == LDK_SCRIPT_NODE_FUNCTION &&
        prepared->nodes[i].meta->return_type == LDK_FIELD_STRING)
      e.has_strings = true;
  }
  for (u32 i = 0; i < graph->variable_count; ++i)
    if (graph->variables[i].type == LDK_FIELD_STRING) e.has_strings = true;
  if (!name[0] || (name[0] >= '0' && name[0] <= '9'))
    return ldki_script_error(result, "Native C: invalid name");
  for (u32 i = 0; i < graph->function_count; ++i)
    if (graph->functions[i].is_public || graph->functions[i].import_function_id)
    {
      *unsupported = true;
      return s_error(&e, UINT32_MAX, "public/imported functions require compatibility C");
    }
  for (u32 i = 0; i < graph->variable_count; ++i)
    if (!s_member(graph->variables[i].type))
    {
      *unsupported = true;
      return s_error(&e, UINT32_MAX, "persistent type requires compatibility C");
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
    }
    ok = s_generate(&e) && s_bundle(&e);
    *unsupported = !ok && e.unsupported && !ferror(file);
  }
  free(e.visible); free(e.used); free(e.uses); free(e.order); free(e.cached);
  free(e.cost);
  return ok;
}
