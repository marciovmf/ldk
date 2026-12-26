#include "ldk_script_emit.h"
#include "ldk_script_native_emit.h"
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

typedef struct ScriptEmitter
{
  const LDKScript *graph;
  const LDKPreparedScript *prepared;
  const LDKScriptEmission *unit;
  LDKScriptResult *result;
  FILE *file;
  u32 *evaluated, *order, *depth;
  bool *body_flags;
  u32 entry, generation, steps, temporary;
} ScriptEmitter;

typedef struct ScriptType
{
  const char *name, *member;
} ScriptType;

static ScriptType s_type(LDKTypeRef type)
{
  if (ldki_script_collection_type_valid(type))
    return (ScriptType){"u64", "uint64"};
  switch (type)
  {
  case LDK_FIELD_BOOL:
    return (ScriptType){"bool", "boolean"};
  case LDK_FIELD_I32:
    return (ScriptType){"i32", "int32"};
  case LDK_FIELD_U32:
    return (ScriptType){"u32", "uint32"};
  case LDK_FIELD_U64:
    return (ScriptType){"u64", "uint64"};
  case LDK_FIELD_FLOAT:
    return (ScriptType){"float", "f32"};
  case LDK_FIELD_ENTITY:
    return (ScriptType){"LDKEntity", "entity"};
  case LDK_FIELD_STRING:
    return (ScriptType){"const char *", "string"};
  case LDK_FIELD_VEC2:
    return (ScriptType){"Vec2", "vec2"};
  case LDK_FIELD_VEC3:
    return (ScriptType){"Vec3", "vec3"};
  case LDK_FIELD_VEC4:
    return (ScriptType){"Vec4", "vec4"};
  case LDK_FIELD_QUAT:
    return (ScriptType){"Quat", "quat"};
  case LDK_FIELD_QUATDUAL:
    return (ScriptType){"QuatDual", "quatdual"};
  case LDK_FIELD_MAT2:
    return (ScriptType){"Mat2", "mat2"};
  case LDK_FIELD_MAT3:
    return (ScriptType){"Mat3", "mat3"};
  case LDK_FIELD_MAT4:
    return (ScriptType){"Mat4", "mat4"};
  case LDK_FIELD_ASSET_MESH:
    return (ScriptType){"LDKAssetMesh", "mesh"};
  case LDK_FIELD_ASSET_FONT:
    return (ScriptType){"LDKAssetFont", "font"};
  case LDK_FIELD_ASSET_IMAGE:
    return (ScriptType){"LDKAssetImage", "image"};
  case LDK_FIELD_ASSET_MATERIAL:
    return (ScriptType){"LDKAssetMaterial", "material"};
  case LDK_FIELD_ASSET_SKYBOX:
    return (ScriptType){"LDKAssetSkybox", "skybox"};
  case LDK_FIELD_ASSET_AUDIO:
    return (ScriptType){"LDKAssetAudio", "audio"};
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION:
    return (ScriptType){"LDKAssetKeyframeAnimation", "animation"};
  case LDK_FIELD_ASSET_TEXTURE_ATLAS:
    return (ScriptType){"LDKAssetTextureAtlas", "atlas"};
  case LDK_FIELD_ASSET_PREFAB:
    return (ScriptType){"LDKAssetPrefab", "prefab"};
#define X(T, kind, member, array)                                              \
  case LDK_TYPE_ARRAY_OF(kind):                                                \
    return (ScriptType){"LDKFunctionValue", NULL};
    LDK_FUNCTION_ARRAY_TYPES(X)
#undef X
  default:
    return (ScriptType){0};
  }
}

static bool s_loop(LDKScriptNodeKind kind)
{
  return kind == LDK_SCRIPT_NODE_FOR_RANGE ||
         kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY ||
         kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT ||
         kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH;
}

static bool s_scope(LDKScriptNodeKind kind)
{
  return s_loop(kind) || ldk_script_node_is_ui(kind);
}

static bool s_builtin(LDKScriptNodeKind kind)
{
  return s_scope(kind) || ldk_script_node_is_collection(kind);
}

static bool s_has_body(LDKScriptNodeKind kind)
{
  return s_scope(kind) && kind != LDK_SCRIPT_NODE_UI_COMBO;
}

static bool s_tracks_result(const ScriptEmitter *e, u32 i)
{
  LDKScriptNodeKind kind = e->graph->nodes[i].kind;
  return s_builtin(kind) || kind == LDK_SCRIPT_NODE_TRIGGER_EVENT ||
         kind == LDK_SCRIPT_NODE_LOCAL_CALL ||
         (kind == LDK_SCRIPT_NODE_FUNCTION &&
             !e->prepared->nodes[i].meta->pure);
}

/* Bounded arrays retain the whole value because the union's extra array
 * members are anonymous C structs. All other operands use native C types. */
static void s_pack(FILE *file, LDKTypeRef type, const char *expression)
{
  const char *member = s_type(type).member;
  if (member)
    fprintf(file, "(LDKFunctionValue){.type = %uu, .%s = %s}", type, member,
        expression);
  else
    fputs(expression, file);
}

static bool s_error(ScriptEmitter *e, u32 i, const char *message)
{
  const LDKScriptNode *node = &e->graph->nodes[i];
  snprintf(e->result->error, sizeof(e->result->error), "Node %u (%s): %s",
      node->id, ldki_script_kind_names[node->kind], message);
  return false;
}

static bool s_supported(ScriptEmitter *e)
{
  for (u32 i = 0; i < e->graph->node_count; ++i)
  {
    const LDKScriptNode *node = &e->graph->nodes[i];
    const LDKScriptOperator *op = ldki_script_operator(node->kind);
    if (s_builtin(node->kind) ||
        (op && s_type(op->input).name && s_type(op->output).name))
      continue;
    switch (node->kind)
    {
    case LDK_SCRIPT_NODE_SCENE_START:
    case LDK_SCRIPT_NODE_FUNCTION:
    case LDK_SCRIPT_NODE_TRIGGER_EVENT:
    case LDK_SCRIPT_NODE_ON_EVENT:
    {
      const LDKFunctionMeta *meta = e->prepared->nodes[i].meta;
      for (u32 p = 0; p < meta->parameter_count; ++p)
        if (!s_type(meta->parameters[p].type).name)
          return s_error(e, i, "unsupported native parameter type");
      for (u32 p = 0; p < meta->output_count; ++p)
        if (!s_type(meta->outputs[p].type).name)
          return s_error(e, i, "unsupported native output type");
      if (meta->return_type != LDK_FIELD_VOID &&
          !s_type(meta->return_type).name)
        return s_error(e, i, "unsupported native return type");
      break;
    }
    case LDK_SCRIPT_NODE_LOCAL_ENTRY:
    case LDK_SCRIPT_NODE_LOCAL_RETURN:
    case LDK_SCRIPT_NODE_LOCAL_CALL:
      for (u32 p = 0; p < node->local_input_count; ++p)
        if (!s_type(node->local_inputs[p]).name)
          return s_error(e, i, "unsupported local input type");
      for (u32 p = 0; p < node->local_output_count; ++p)
        if (!s_type(node->local_outputs[p]).name)
          return s_error(e, i, "unsupported local output type");
      break;
    case LDK_SCRIPT_NODE_SEQUENCE:
    case LDK_SCRIPT_NODE_BRANCH:
    case LDK_SCRIPT_NODE_VARIABLE_SET:
    case LDK_SCRIPT_NODE_VARIABLE_GET:
    case LDK_SCRIPT_NODE_PRINT:
    case LDK_SCRIPT_NODE_FLOAT:
    case LDK_SCRIPT_NODE_STRING:
      break;
    default:
      return s_error(e, i, "unsupported node for native execution");
    }
  }
  return true;
}

static void s_string(FILE *file, const char *text);

static bool s_constant(FILE *file, const LDKFunctionValue *v);

static bool s_compound(FILE *file, const LDKFunctionValue *v)
{
  u32 count = ldk_script_type_member_count(v->type);
  if (!count)
    return false;
  fprintf(file, "(%s){", s_type(v->type).name);
  bool matrix = v->type == LDK_FIELD_MAT2 || v->type == LDK_FIELD_MAT3 ||
                v->type == LDK_FIELD_MAT4;
  if (matrix)
    fputs(".m = {", file);
  for (u32 i = 0; i < count; ++i)
  {
    LDKFunctionValue member;
    if (!ldk_script_pin_value_get(v, ldk_script_pin_child(1, i), &member))
      return false;
    if (i)
      fputs(", ", file);
    if (matrix)
    {
      for (u32 j = 0; j < ldk_script_type_member_count(member.type); ++j)
      {
        LDKFunctionValue scalar;
        if (!ldk_script_pin_value_get(
                &member, ldk_script_pin_child(1, j), &scalar))
          return false;
        if (j)
          fputs(", ", file);
        if (!s_constant(file, &scalar))
          return false;
      }
    }
    else
    {
      fprintf(file, ".%s = ", ldk_script_type_member_name(v->type, i));
      if (!s_constant(file, &member))
        return false;
    }
  }
  fputs(matrix ? "}}" : "}", file);
  return true;
}

/* Only validated numeric values and compiler-owned identifiers enter C.
 * Three octal digits keep escapes independent of the following character. */
static bool s_constant(FILE *file, const LDKFunctionValue *v)
{
  if (ldki_script_collection_type_valid(v->type))
  {
    fprintf(file, "%lluULL", (unsigned long long)v->uint64);
    return true;
  }
  if (ldk_script_type_is_asset(v->type))
  {
    fprintf(file, "(%s){.h = {.index = UINT32_MAX, .version = 0}}",
        s_type(v->type).name);
    return true;
  }
  if (LDK_TYPE_KIND(v->type) == LDK_FIELD_ARRAY)
  {
    switch (v->type)
    {
#define X(T, kind, member, array)                                              \
  case LDK_TYPE_ARRAY_OF(kind):                                                \
    fprintf(file,                                                              \
        "(LDKFunctionValue){.type = %uu, ." #array                             \
        " = {.count = %uu, .values = {",                                       \
        v->type, v->array.count);                                              \
    for (u32 i = 0; i < v->array.count; ++i)                                   \
    {                                                                          \
      LDKFunctionValue item = {.type = kind, .member = v->array.values[i]};    \
      if (i)                                                                   \
        fputs(", ", file);                                                     \
      if (!s_constant(file, &item))                                            \
        return false;                                                          \
    }                                                                          \
    fputs("}}}", file);                                                        \
    return true;
      LDK_FUNCTION_ARRAY_TYPES(X)
#undef X
    default:
      return false;
    }
  }
  switch (v->type)
  {
  case LDK_FIELD_BOOL:
    fputs(v->boolean ? "true" : "false", file);
    break;
  case LDK_FIELD_FLOAT:
    if (!isfinite(v->f32))
      return false;
    fprintf(file, "%.9ef", (double)v->f32);
    break;
  case LDK_FIELD_I32:
    if (v->int32 == INT32_MIN)
      fputs("INT32_MIN", file);
    else
      fprintf(file, "%d", (int)v->int32);
    break;
  case LDK_FIELD_U32:
    fprintf(file, "%uu", v->uint32);
    break;
  case LDK_FIELD_U64:
    fprintf(file, "%lluULL", (unsigned long long)v->uint64);
    break;
  case LDK_FIELD_ENTITY:
    fprintf(file, "(LDKEntity){.index = %uu, .version = %uu}", v->entity.index,
        v->entity.version);
    break;
  case LDK_FIELD_STRING:
    fputc('"', file);
    for (const unsigned char *p = (const unsigned char *)v->string; *p; ++p)
    {
      if (*p < 32 || *p > 126 || *p == '"' || *p == '\\' || *p == '?')
        fprintf(file, "\\%03o", (unsigned)*p);
      else
        fputc(*p, file);
    }
    fputc('"', file);
    break;
  default:
    return s_compound(file, v);
  }
  return true;
}

static bool s_state(ScriptEmitter *e)
{
  FILE *file = e->file;
  const LDKScript *graph = e->graph;
  fputs("typedef struct ScriptScratch\n{\n  unsigned char reserved;\n", file);
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    const LDKScriptNode *n = &graph->nodes[i];
    if (s_builtin(n->kind))
    {
      fprintf(file, "  LDKFunctionValue a_%u[4], r_%u[2];\n", n->id, n->id);
      continue;
    }
    if (n->kind == LDK_SCRIPT_NODE_LOCAL_CALL)
    {
      if (n->local_input_count)
        fprintf(file, "  LDKFunctionValue a_%u[%u];\n", n->id, n->local_input_count);
      fprintf(file, "  LDKFunctionValue r_%u[LDK_FUNCTION_OUTPUT_CAPACITY];\n", n->id);
      continue;
    }
    if (n->kind != LDK_SCRIPT_NODE_FUNCTION &&
        n->kind != LDK_SCRIPT_NODE_TRIGGER_EVENT)
      continue;
    const LDKFunctionMeta *meta = e->prepared->nodes[i].meta;
    if (meta->parameter_count)
      fprintf(
          file, "  LDKFunctionValue a_%u[%u];\n", n->id, meta->parameter_count);
    fprintf(file, "  LDKFunctionValue r_%u[LDK_FUNCTION_OUTPUT_CAPACITY];\n",
        n->id);
  }
  fputs("} ScriptScratch;\n\n", file);
  fputs("typedef struct ScriptState\n{\n", file);
  if (!graph->variable_count)
    fputs("  unsigned char reserved;\n", file);
  for (u32 i = 0; i < graph->variable_count; ++i)
  {
    const LDKScriptVariable *v = &graph->variables[i];
    ScriptType type = s_type(v->type);
    if (!type.name)
    {
      snprintf(e->result->error, sizeof(e->result->error),
          "Variable %u (%s): unsupported type %u for C emission.", v->id,
          v->name, v->type);
      return false;
    }
    fprintf(file, "  %s v_%u;\n", type.name, v->id);
  }
  if (!graph->function_count)
    fputs("  ScriptScratch scratch;\n", file);
  for (u32 i = 0; i < e->prepared->literal_count; ++i)
    if (ldki_script_reference_type(e->prepared->literals[i].type) &&
        e->prepared->literals[i].text[0])
      fprintf(file, "  LDKFunctionValue ref_%u;\n", i + 1u);
  fputs("} ScriptState;\n\n"
        "static void s_initialize(void *state)\n{\n"
        "  ScriptState *s = state;\n",
      file);
  if (!graph->variable_count)
    fputs("  s->reserved = 0;\n", file);
  for (u32 i = 0; i < graph->variable_count; ++i)
  {
    const LDKScriptVariable *v = &graph->variables[i];
    LDKFunctionValue value;
    fprintf(file, "  s->v_%u = ", v->id);
    if (!ldki_script_variable_initial(v, &value) || !s_constant(file, &value))
      return ldki_script_error(e->result, "Cannot emit initial value.");
    fputs(";\n", file);
  }
  for (u32 i = 0; i < e->prepared->literal_count; ++i)
    if (ldki_script_reference_type(e->prepared->literals[i].type) &&
        e->prepared->literals[i].text[0])
      fprintf(file,
          "  s->ref_%u = (LDKFunctionValue){.type = LDK_FIELD_VOID};\n",
          i + 1u);
  fputs("}\n\nstatic bool s_resolve(void *state, LDKCompiledScriptResolve "
        "resolve, void *user)\n"
        "{\n  ScriptState *s = state;\n  LDKFunctionValue value;\n  (void)s; "
        "(void)resolve; (void)user; (void)value;\n",
      file);
  for (u32 i = 0; i < e->prepared->literal_count; ++i)
  {
    const LDKPreparedScriptLiteral *ref = &e->prepared->literals[i];
    if (!ldki_script_reference_type(ref->type) || !ref->text[0])
      continue;
    fprintf(file, "  if (!resolve(user, 0, %uu, ", ref->type);
    s_string(file, ref->text);
    fprintf(file, ", &s->ref_%u)) s->ref_%u.type = LDK_FIELD_VOID;\n", i + 1u,
        i + 1u);
  }
  for (u32 i = 0; i < graph->variable_count; ++i)
  {
    const LDKScriptVariable *v = &graph->variables[i];
    if (!ldk_script_type_is_asset(v->type))
      continue;
    fprintf(file, "  if (!resolve(user, %uu, %uu, ", v->function_id ? 0u : v->id, v->type);
    s_string(file, v->initial);
    fprintf(file, ", &value)) return false;\n  s->v_%u = value.%s;\n", v->id,
        s_type(v->type).member);
  }
  fputs("  return true;\n", file);
  fputs("}\n\nstatic bool s_read(const void *state, u32 id, "
        "LDKFunctionValue *out)\n{\n"
        "  const ScriptState *s = state;\n"
        "  if (!s || !out) return false;\n  switch (id)\n  {\n",
      file);
  for (u32 i = 0; i < graph->variable_count; ++i)
  {
    const LDKScriptVariable *v = &graph->variables[i];
    if (v->function_id) continue; /* Not a scene binding. */
    char expression[48];
    snprintf(expression, sizeof(expression), "s->v_%u", v->id);
    fprintf(file, "  case %uu:\n    *out = ", v->id);
    s_pack(file, v->type, expression);
    fputs(";\n    return true;\n", file);
  }
  fputs("  default: return false;\n  }\n}\n\n", file);
  fputs("typedef struct ScriptExecution\n{\n"
        "  ScriptState *state;\n  const LDKTypedEvent *event;\n"
        "  ScriptScratch *scratch;\n"
        "  const LDKFunctionValue *local_args;\n"
        "  LDKFunctionValue *local_out;\n"
        "  u32 call_depth, call_key;\n"
        "  LDKCompiledScriptPrint print;\n  void *user;\n"
        "  const LDKCompiledScriptHost *host;\n  u32 *steps;\n",
      file);
  for (u32 i = 0; i < graph->node_count; ++i)
    if (s_tracks_result(e, i))
      fprintf(file, "  bool done_%u;\n", graph->nodes[i].id);
  fputs("} ScriptExecution;\n\n"
        "static inline u32 s_node_key(const ScriptExecution *ctx, u32 id)\n"
        "{\n  if (!ctx->call_key) return id;\n"
        "  u32 key = ((ctx->call_key * 16777619u) ^ id) * 16777619u;\n"
        "  return key ? key : 1u;\n}\n\n", file);
  if (graph->function_count)
    fputs("static const char s_local_return[] = \"local return\";\n\n", file);
  return true;
}

typedef struct ScriptOperand
{
  char name[96];
} ScriptOperand;

static bool s_value(ScriptEmitter *e, u32 i, u32 depth);
static bool s_output(ScriptEmitter *e, const LDKPreparedScriptLink *link,
    u32 depth, ScriptOperand *out);
static bool s_call(ScriptEmitter *e, u32 i, u32 depth);

static bool s_step(ScriptEmitter *e, u32 i)
{
  if (++e->steps > LDKI_SCRIPT_EXECUTION_BUDGET)
    return s_error(e, i, "execution budget exceeded");
  fprintf(e->file,
      "    if (!s_step(steps)) return (LDKCompiledScriptError){%uu, "
      "\"execution budget exceeded\"};\n",
      e->graph->nodes[i].id);
  return true;
}

static bool s_input(
    ScriptEmitter *e, u32 i, u32 p, u32 depth, ScriptOperand *out)
{
  const LDKPreparedScriptNode *node = &e->prepared->nodes[i];
  u32 input = node->inputs[p];
  if (!input)
    return s_error(e, i, "unbound input");
  if (node->literal_mask & (1u << p))
  {
    const LDKPreparedScriptLiteral *literal =
        &e->prepared->literals[input - 1u];
    LDKFunctionValue value;
    ScriptType type = s_type(literal->type);
    if (!type.name)
      return s_error(e, i, "unsupported literal type");
    snprintf(out->name, sizeof(out->name), "literal_%u", input);
    if (ldki_script_reference_type(literal->type) && literal->text[0])
    {
      fprintf(e->file,
          "    if (s->ref_%u.type != %uu) return (LDKCompiledScriptError){%uu, "
          "\"unresolved reference\"};\n"
          "    %s %s = s->ref_%u.%s;\n",
          input, literal->type, e->graph->nodes[i].id, type.name, out->name,
          input, type.member);
    }
    else
    {
      if (!(ldki_script_reference_type(literal->type)
                  ? ldki_script_reference_initial(
                        literal->type, literal->text, &value)
                  : ldk_script_literal_parse(
                        literal->type, literal->text, &value)))
        return s_error(e, i, "unsupported literal");
      fprintf(e->file, "    %s %s = ", type.name, out->name);
      if (!s_constant(e->file, &value))
        return s_error(e, i, "invalid literal");
      fputs(";\n", e->file);
    }
    for (u32 sub = node->sub_inputs[p]; sub;)
    {
      const LDKPreparedScriptLink *link = &e->prepared->links[sub - 1u];
      LDKTypeRef member;
      ScriptOperand value;
      if (!ldk_script_node_pin_type(
              &e->graph->nodes[i], link->to_pin, false, &member) ||
          !s_output(e, link, depth, &value))
        return false;
      u32 tmp = ++e->temporary;
      fprintf(e->file,
          "    LDKFunctionValue root_%u = {.type = %uu, .%s = %s};\n"
          "    LDKFunctionValue member_%u = {.type = %uu, .%s = %s};\n"
          "    if (!host || !host->pin_set || !host->pin_set(&root_%u, %uu, "
          "&member_%u))\n"
          "      return (LDKCompiledScriptError){%uu, \"cannot assemble input "
          "pin\"};\n"
          "    %s = root_%u.%s;\n",
          tmp, literal->type, type.member, out->name, tmp, member,
          s_type(member).member, value.name, tmp, link->to_pin, tmp,
          e->graph->nodes[i].id, out->name, tmp, type.member);
      sub = link->next_sub_input;
    }
    return true;
  }
  const LDKPreparedScriptLink *link = &e->prepared->links[input - 1u];
  return s_output(e, link, depth, out);
}

static bool s_output(ScriptEmitter *e, const LDKPreparedScriptLink *link,
    u32 depth, ScriptOperand *out)
{
  const LDKScriptNode *node = &e->graph->nodes[link->from];
  u32 pin = ldk_script_pin_root(link->from_pin);
  LDKTypeRef root, member;
  if (!ldk_script_node_pin_type(node, pin, true, &root) ||
      !ldk_script_node_pin_type(node, link->from_pin, true, &member))
    return s_error(e, link->from, "invalid output pin");
  if (!s_value(e, link->from, depth))
    return false;
  const char *member_name = s_type(root).member;
  const char *dot = member_name ? "." : "";
  if (!member_name)
    member_name = "";
  if (node->kind == LDK_SCRIPT_NODE_FUNCTION ||
      node->kind == LDK_SCRIPT_NODE_LOCAL_CALL ||
      node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT || s_builtin(node->kind))
  {
    u32 slot = (node->kind == LDK_SCRIPT_NODE_FUNCTION ||
                   node->kind == LDK_SCRIPT_NODE_LOCAL_CALL)
                   ? pin - LDK_SCRIPT_PIN_FUNCTION_RESULT
               : pin == LDK_SCRIPT_PIN_ARRAY_AUX ? 1u
                                                 : 0u;
    snprintf(out->name, sizeof(out->name), "ctx->scratch->r_%u[%u]%s%s", node->id, slot,
        dot, member_name);
  }
  else if (node->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY)
    snprintf(out->name, sizeof(out->name), "ctx->local_args[%u]%s%s",
        pin - LDK_SCRIPT_PIN_FUNCTION_RESULT, dot, member_name);
  else if (node->kind == LDK_SCRIPT_NODE_ON_EVENT)
    snprintf(out->name, sizeof(out->name), "event->args[%u]%s%s",
        pin - LDK_SCRIPT_PIN_EVENT_ARGUMENT, dot, member_name);
  else
    snprintf(out->name, sizeof(out->name), "n_%u", node->id);
  if (link->from_pin != pin)
  {
    u32 tmp = ++e->temporary;
    fprintf(e->file,
        "    LDKFunctionValue root_%u = {.type = %uu, .%s = %s}, member_%u;\n"
        "    if (!host || !host->pin_get || !host->pin_get(&root_%u, %uu, "
        "&member_%u))\n"
        "      return (LDKCompiledScriptError){%uu, \"cannot read member "
        "pin\"};\n",
        tmp, root, s_type(root).member, out->name, tmp, tmp, link->from_pin,
        tmp, node->id);
    snprintf(out->name, sizeof(out->name), "member_%u.%s", tmp,
        s_type(member).member);
  }
  return true;
}

static bool s_call(ScriptEmitter *e, u32 i, u32 depth)
{
  const LDKScriptNode *node = &e->graph->nodes[i];
  const LDKFunctionMeta *meta = e->prepared->nodes[i].meta;
  u32 id = node->id;
  char args[48] = "NULL";
  if (node->kind == LDK_SCRIPT_NODE_LOCAL_CALL)
  {
    if (node->local_input_count)
      snprintf(args, sizeof(args), "ctx->scratch->a_%u", id);
    for (u32 p = 0; p < node->local_input_count; ++p)
    {
      ScriptOperand value;
      if (!s_input(e, i, p, depth, &value)) return false;
      fprintf(e->file, "    ctx->scratch->a_%u[%u] = ", id, p);
      s_pack(e->file, node->local_inputs[p], value.name);
      fputs(";\n", e->file);
    }
    const LDKScriptFunction *callee =
        ldk_script_function_find(e->graph, node->callee_id);
    if (callee->import_function_id)
    {
      const char *name = e->unit->import_names[callee - e->graph->functions];
      fprintf(e->file,
          "    LDKCompiledScriptCall call = {.host = host, .print = print, "
          ".user = user,\n"
          "        .steps = steps, .depth = ctx->call_depth, "
          ".key = ctx->call_key, .node_id = %uu};\n"
          "    LDKCompiledScriptError local_error = "
          "ldk_public_%s_%u(&call, %s, ctx->scratch->r_%u);\n",
          id, name, callee->import_function_id, args, id);
    }
    else
      fprintf(e->file,
          "    LDKCompiledScriptError local_error = "
          "s_function_%u(ctx, %uu, %s, ctx->scratch->r_%u);\n",
          node->callee_id, id, args, id);
    fprintf(e->file,
        "    if (local_error.message) return local_error;\n"
        "    ctx->done_%u = true;\n",
        id);
    return true;
  }
  if (meta->parameter_count)
    snprintf(args, sizeof(args), "ctx->scratch->a_%u", id);
  for (u32 p = 0; p < meta->parameter_count; ++p)
  {
    ScriptOperand value;
    LDKTypeRef type = meta->parameters[p].type;
    if (!s_input(e, i, p, depth, &value))
      return false;
    fprintf(e->file, "    ctx->scratch->a_%u[%u] = ", id, p);
    s_pack(e->file, type, value.name);
    fputs(";\n", e->file);
  }
  if (node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT)
  {
    fprintf(e->file,
        "    if (!host || !host->emit) return (LDKCompiledScriptError){%uu, "
        "\"missing event host\"};\n"
        "    ctx->scratch->r_%u[0] = (LDKFunctionValue){.type = LDK_FIELD_BOOL, .boolean "
        "= host->emit(",
        id, id);
    s_string(e->file, meta->name);
    fprintf(e->file, ", %uu, %s, %uu)};\n", meta->signature, args,
        meta->parameter_count);
  }
  else
  {
    fprintf(e->file,
        "    if (!host || !host->invoke) return (LDKCompiledScriptError){%uu, "
        "\"missing callable host\"};\n"
        "    if ((error = host->invoke(s_node_key(ctx, %uu), ",
        id, id);
    s_string(e->file, meta->name);
    fprintf(e->file,
        ", %uu, %s, ctx->scratch->r_%u)) != NULL)\n"
        "      return (LDKCompiledScriptError){%uu, error};\n",
        meta->signature, args, id, id);
  }
  if (!meta->pure || node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT)
    fprintf(e->file, "    ctx->done_%u = true;\n", id);
  return true;
}

static bool s_operator(
    ScriptEmitter *e, u32 i, u32 depth, const LDKScriptOperator *op)
{
  u32 id = e->graph->nodes[i].id;
  ScriptOperand a, b;
  if (!s_input(e, i, 0, depth, &a))
    return false;
  fprintf(e->file, "    %s n_%u;\n", s_type(op->output).name, id);
  u32 count = ldk_script_node_variadic_count(&e->graph->nodes[i]);
  if (!count)
    count = 2u;
  /* Fold in pin order. A failed operation must stop evaluation before the
   * next operand, including for non-short-circuit boolean operators. */
  for (u32 p = 1; p < count; ++p)
  {
    if (!op->unary && !s_input(e, i, p, depth, &b))
      return false;
    fprintf(e->file, "    if ((error = %s(%s, ", op->function, a.name);
    if (!op->unary)
      fprintf(e->file, "%s, ", b.name);
    fprintf(e->file,
        "&n_%u)) != NULL)\n"
        "      return (LDKCompiledScriptError){%uu, error};\n",
        id, id);
    snprintf(a.name, sizeof(a.name), "n_%u", id);
  }
  return true;
}

/* Check nesting limits while emitting acyclic execution chains. */
static bool s_value(ScriptEmitter *e, u32 i, u32 depth)
{
  if (depth >= LDKI_SCRIPT_NESTING_LIMIT)
    return s_error(e, i, "evaluation nesting limit exceeded");
  const LDKScriptNode *node = &e->graph->nodes[i];
  if (!s_step(e, i))
    return false;
  if (e->evaluated[i] == e->generation)
    return true;
  const LDKScriptOperator *op = ldki_script_operator(node->kind);
  if (op)
  {
    if (!s_operator(e, i, depth + 1u, op))
      return false;
  }
  else if (node->kind == LDK_SCRIPT_NODE_VARIABLE_GET)
  {
    fprintf(e->file, "    %s n_%u = s->v_%u;\n",
        s_type(node->variable_type).name, node->id, node->variable_id);
    if (node->variable_type == LDK_FIELD_STRING)
      fprintf(e->file,
          "    if (host && host->copy_string && !(n_%u = "
          "host->copy_string(n_%u)))\n"
          "      return (LDKCompiledScriptError){%uu, \"cannot snapshot "
          "string\"};\n",
          node->id, node->id, node->id);
  }
  else if (node->kind == LDK_SCRIPT_NODE_ON_EVENT ||
           node->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY)
  {
    if (i != e->entry)
      return s_error(e, i, "event argument outside handler");
  }
  else if (node->kind == LDK_SCRIPT_NODE_FUNCTION ||
           node->kind == LDK_SCRIPT_NODE_LOCAL_CALL ||
           node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT || s_builtin(node->kind))
  {
    if (node->kind == LDK_SCRIPT_NODE_FUNCTION &&
        e->prepared->nodes[i].meta->pure)
    {
      if (!s_call(e, i, depth + 1u))
        return false;
    }
    else
    {
      const char *message = s_loop(node->kind)
                                ? "loop output read outside its Body"
                            : node->kind == LDK_SCRIPT_NODE_FUNCTION
                                ? "output read before function execution"
                                : "output read before execution";
      fprintf(e->file,
          "    if (!ctx->done_%u) return (LDKCompiledScriptError){%uu, "
          "\"%s\"};\n",
          node->id, node->id, message);
    }
  }
  else
  {
    LDKFunctionValue v;
    if (node->kind == LDK_SCRIPT_NODE_FLOAT)
      v = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = node->value};
    else if (node->kind == LDK_SCRIPT_NODE_STRING)
      v = (LDKFunctionValue){.type = LDK_FIELD_STRING, .string = node->string};
    else
      return s_error(e, i, "unsupported producer");
    fprintf(e->file, "    %s n_%u = ", s_type(v.type).name, node->id);
    if (!s_constant(e->file, &v))
      return s_error(e, i, "invalid constant");
    fputs(";\n", e->file);
  }
  e->evaluated[i] = e->generation;
  return true;
}

/* Compute the execution nesting depth of each reachable node. The
 * topological order also lets us reset exactly the validity bits that
 * belong to a scope's Body, without runtime graph traversal. */
static bool s_entry_depth(ScriptEmitter *e, u32 entry)
{
  memset(e->depth, 0, e->graph->node_count * sizeof(*e->depth));
  e->depth[entry] = 1u;
  for (u32 j = 0; j < e->graph->node_count; ++j)
  {
    u32 i = e->order[j];
    if (!e->depth[i])
      continue;
    if (e->depth[i] > LDKI_SCRIPT_NESTING_LIMIT)
      return s_error(e, i, "execution nesting limit exceeded");
    const LDKPreparedScriptNode *from = &e->prepared->nodes[i];
    for (u32 k = 0; k < from->output_count; ++k)
    {
      const LDKPreparedScriptLink *link =
          &e->prepared->links[e->prepared->outputs[from->output_start + k]];
      u32 depth = e->depth[i] +
                  (link->from_pin == LDK_SCRIPT_PIN_EXEC_BODY ||
                      e->graph->nodes[i].kind == LDK_SCRIPT_NODE_SEQUENCE);
      if (e->depth[link->to] < depth)
        e->depth[link->to] = depth;
    }
  }
  return true;
}

static void s_reset_body(ScriptEmitter *e, u32 root)
{
  memset(e->body_flags, 0, e->graph->node_count * sizeof(*e->body_flags));
  const LDKPreparedScriptNode *from = &e->prepared->nodes[root];
  for (u32 k = 0; k < from->output_count; ++k)
  {
    const LDKPreparedScriptLink *link =
        &e->prepared->links[e->prepared->outputs[from->output_start + k]];
    if (link->from_pin == LDK_SCRIPT_PIN_EXEC_BODY)
      e->body_flags[link->to] = true;
  }
  for (u32 j = 0; j < e->graph->node_count; ++j)
  {
    u32 i = e->order[j];
    if (!e->body_flags[i])
      continue;
    if (s_tracks_result(e, i))
      fprintf(e->file, "    ctx->done_%u = false;\n", e->graph->nodes[i].id);
    from = &e->prepared->nodes[i];
    for (u32 k = 0; k < from->output_count; ++k)
    {
      const LDKPreparedScriptLink *link =
          &e->prepared->links[e->prepared->outputs[from->output_start + k]];
      e->body_flags[link->to] = true;
    }
  }
}

static bool s_emit_builtin(ScriptEmitter *e, u32 i, u32 depth)
{
  const LDKScriptNode *node = &e->graph->nodes[i];
  FILE *file = e->file;
  u32 id = node->id;
  fprintf(file, "    memset(ctx->scratch->a_%u, 0, sizeof(ctx->scratch->a_%u));\n", id, id);
  for (u32 p = 0; p < 4u; ++p)
  {
    LDKTypeRef type;
    if (!ldk_script_node_input_type(node, p, &type))
      continue;
    ScriptOperand value;
    if (!s_input(e, i, p, depth, &value))
      return false;
    fprintf(file, "    ctx->scratch->a_%u[%u] = ", id, p);
    s_pack(file, type, value.name);
    fputs(";\n", file);
  }
  if (s_scope(node->kind))
  {
    if (s_has_body(node->kind))
      s_reset_body(e, i);
    fprintf(file,
        "    if (!host || !host->scope) return (LDKCompiledScriptError){%uu, "
        "\"missing scope host\"};\n"
        "    LDKCompiledScriptError scope_error = host->scope(s_node_key(ctx, %uu), %uu, %uu, "
        "ctx->scratch->a_%u, ctx->scratch->r_%u, steps, ",
        id, id, node->kind, node->variable_type, id, id);
    if (s_has_body(node->kind))
      fprintf(file, "s_body_%u_%u", e->graph->nodes[e->entry].id, id);
    else
      fputs("NULL", file);
    fprintf(file, ", ctx);\n    if (scope_error.message)\n"
        "    {\n      if (scope_error.node_id == s_node_key(ctx, %uu)) scope_error.node_id = %uu;\n"
        "      return scope_error;\n    }\n", id, id);
    if (s_loop(node->kind))
    {
      s_reset_body(e, i);
      fprintf(file, "    ctx->done_%u = false;\n", id);
    }
    else
      fprintf(file, "    ctx->done_%u = true;\n", id);
  }
  else
  {
    fprintf(file,
        "    if (!host || !host->collection) return "
        "(LDKCompiledScriptError){%uu, \"missing collection host\"};\n"
        "    if ((error = host->collection(%uu, %uu, ctx->scratch->a_%u, ctx->scratch->r_%u)) != "
        "NULL)\n"
        "      return (LDKCompiledScriptError){%uu, error};\n"
        "    ctx->done_%u = true;\n",
        id, node->kind, node->variable_type, id, id, id, id);
  }
  return true;
}

static bool s_execute(ScriptEmitter *e, u32 i, u32 depth, u32 nesting);

static bool s_follow(ScriptEmitter *e, u32 i, u32 pin, u32 depth, u32 nesting)
{
  const LDKPreparedScriptNode *from = &e->prepared->nodes[i];
  for (u32 j = 0; j < from->output_count; ++j)
  {
    const LDKPreparedScriptLink *link =
        &e->prepared->links[e->prepared->outputs[from->output_start + j]];
    if (link->from_pin == pin)
      return s_execute(e, link->to, depth, nesting);
  }
  return true;
}

static bool s_execute(ScriptEmitter *e, u32 i, u32 depth, u32 nesting)
{
  FILE *file = e->file;
  for (;;)
  {
    if (depth > LDKI_SCRIPT_NESTING_LIMIT || nesting >= 256u)
      return s_error(e, i, "execution nesting limit exceeded");
    const LDKScriptNode *node = &e->graph->nodes[i];
    ++e->generation;
    fprintf(file, "  {\n    /* %s %u */\n", ldki_script_kind_names[node->kind],
        node->id);
    if (!s_step(e, i))
      return false;
    if (node->kind == LDK_SCRIPT_NODE_SEQUENCE)
    {
      u32 count = node->sequence_count ? node->sequence_count : 2u;
      for (u32 p = 0; p < count; ++p)
        if (!s_follow(e, i, LDK_SCRIPT_PIN_SEQUENCE_FIRST + p, depth + 1u,
                nesting + 1u))
          return false;
      fputs("  }\n", file);
      return true;
    }
    if (node->kind == LDK_SCRIPT_NODE_BRANCH)
    {
      ScriptOperand condition;
      if (!s_input(e, i, 0, depth, &condition))
        return false;
      fprintf(file, "    if (%s)\n    {\n", condition.name);
      if (!s_follow(e, i, LDK_SCRIPT_PIN_EXEC_OUT, depth, nesting + 1u))
        return false;
      fputs("    }\n    else\n    {\n", file);
      if (!s_follow(e, i, LDK_SCRIPT_PIN_EXEC_FALSE, depth, nesting + 1u))
        return false;
      fputs("    }\n  }\n", file);
      return true;
    }
    if (node->kind == LDK_SCRIPT_NODE_LOCAL_RETURN)
    {
      for (u32 p = 0; p < node->local_output_count; ++p)
      {
        ScriptOperand value;
        if (!s_input(e, i, p, depth, &value)) return false;
        fprintf(file, "    ctx->local_out[%u] = ", p);
        s_pack(file, node->local_outputs[p], value.name);
        fputs(";\n", file);
      }
      fprintf(file, "    return (LDKCompiledScriptError){%uu, s_local_return};\n  }\n",
          node->id);
      return true;
    }
    if (node->kind == LDK_SCRIPT_NODE_FUNCTION ||
        node->kind == LDK_SCRIPT_NODE_LOCAL_CALL ||
        node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT)
    {
      if (!s_call(e, i, depth))
        return false;
    }
    else if (s_builtin(node->kind))
    {
      if (!s_emit_builtin(e, i, depth))
        return false;
    }
    else if (node->kind != LDK_SCRIPT_NODE_ON_EVENT &&
             node->kind != LDK_SCRIPT_NODE_LOCAL_ENTRY &&
             node->kind != LDK_SCRIPT_NODE_SCENE_START)
    {
      ScriptOperand value;
      if (!s_input(e, i, 0, depth, &value))
        return false;
      if (node->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
      {
        if (node->variable_type == LDK_FIELD_STRING)
          fprintf(file,
              "    if (host && host->store_string)\n"
              "    {\n      const char *stored = host->store_string(%uu, %s);\n"
              "      if (!stored) return (LDKCompiledScriptError){%uu, "
              "\"cannot store string\"};\n"
              "      s->v_%u = stored;\n    }\n    else\n",
              node->variable_id, value.name, node->id, node->variable_id);
        fprintf(file, "    s->v_%u = %s;\n", node->variable_id, value.name);
      }
      else if (node->kind == LDK_SCRIPT_NODE_PRINT)
        fprintf(file, "    if (print) print(%s, user);\n", value.name);
      else
        return s_error(e, i, "unsupported execution node");
    }
    fputs("  }\n", file);
    const LDKPreparedScriptNode *from = &e->prepared->nodes[i];
    u32 next = e->graph->node_count;
    for (u32 k = 0; k < from->output_count; ++k)
    {
      const LDKPreparedScriptLink *link =
          &e->prepared->links[e->prepared->outputs[from->output_start + k]];
      if (link->from_pin == LDK_SCRIPT_PIN_EXEC_OUT)
        next = link->to;
    }
    if (next == e->graph->node_count)
      return true;
    i = next;
  }
}

static bool s_entry(ScriptEmitter *e, u32 i)
{
  FILE *file = e->file;
  const LDKScriptNode *entry = &e->graph->nodes[i];
  u32 id = entry->id;
  bool local = entry->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY;
  const LDKFunctionMeta *meta = e->prepared->nodes[i].meta;
  if (!s_entry_depth(e, i))
    return false;
  e->entry = i;
  for (u32 j = 0; j < e->graph->node_count; ++j)
    if (e->depth[j] && s_has_body(e->graph->nodes[j].kind))
      fprintf(file, "static LDKCompiledScriptError s_body_%u_%u(void *user);\n",
          id, e->graph->nodes[j].id);
  fprintf(file, "static LDKCompiledScriptError s_run_%u(ScriptExecution *ctx);\n", id);
  if (local)
  {
    fprintf(file,
        "static LDKCompiledScriptError s_function_%u(ScriptExecution *caller, u32 call_id,\n"
        "    const LDKFunctionValue *args, LDKFunctionValue *out)\n{\n"
        "  if (caller->call_depth >= %uu)\n"
        "    return (LDKCompiledScriptError){call_id, \"local call nesting limit exceeded\"};\n"
        "  ScriptExecution context = {.state = caller->state, .event = caller->event,\n"
        "      .print = caller->print, .user = caller->user, .host = caller->host,\n"
        "      .steps = caller->steps, .local_args = args, .local_out = out,\n"
        "      .call_depth = caller->call_depth + 1u, .call_key = s_node_key(caller, call_id)};\n"
        "  context.scratch = calloc(1, sizeof(*context.scratch));\n"
        "  if (!context.scratch) return (LDKCompiledScriptError){call_id, \"cannot allocate local call frame\"};\n"
        "  LDKCompiledScriptError result = s_run_%u(&context);\n"
        "  free(context.scratch);\n"
        "  if (result.message == s_local_return) return (LDKCompiledScriptError){0};\n"
        "  if (!result.message) return (LDKCompiledScriptError){call_id, \"local function did not return\"};\n"
        "  return result;\n}\n\n",
        entry->function_id, LDKI_SCRIPT_NESTING_LIMIT, id);
  }
  else
  {
    fprintf(file,
        "static LDKCompiledScriptError s_entry_%u(void *state,\n"
        "    const LDKTypedEvent *event, LDKCompiledScriptPrint print, "
        "void *user, const LDKCompiledScriptHost *host, u32 *steps)\n{\n"
        "  ScriptState *s = state;\n"
        "  if (!s || !event || strncmp(event->name, \"%s\", sizeof(event->name)) ||\n"
        "      event->signature != %uu || event->count != %uu",
        id, meta->name, meta->signature, meta->parameter_count);
    for (u32 p = 0; p < meta->parameter_count; ++p)
    {
      fprintf(file, " ||\n      event->args[%u].type != %uu", p,
          meta->parameters[p].type);
      if (meta->parameters[p].type == LDK_FIELD_STRING)
        fprintf(file, " || !event->args[%u].string", p);
    }
    if (!strcmp(meta->name, LDK_EVENT_SCENE_UPDATE_NAME) ||
        !strcmp(meta->name, LDK_EVENT_SCENE_UI_NAME))
      fputs(" ||\n      !isfinite(event->args[0].f32) || event->args[0].f32 < 0.0f", file);
    fprintf(file, ")\n    return (LDKCompiledScriptError){%uu, \"invalid script state or event\"};\n", id);
    fputs("  ScriptExecution context = {.state = s, .event = event, .print = "
          "print, .user = user, .host = host, .steps = steps};\n", file);
    if (e->graph->function_count)
      fprintf(file,
          "  context.scratch = calloc(1, sizeof(*context.scratch));\n"
          "  if (!context.scratch) return (LDKCompiledScriptError){%uu, \"cannot allocate script call frame\"};\n",
          id);
    else fputs("  context.scratch = &s->scratch;\n", file);
    fprintf(file, "  LDKCompiledScriptError result = s_run_%u(&context);\n", id);
    if (e->graph->function_count) fputs("  free(context.scratch);\n", file);
    fputs("  return result;\n}\n\n", file);
  }
  fprintf(file, "static LDKCompiledScriptError s_run_%u(ScriptExecution *ctx)\n{\n", id);
  fputs("  ScriptState *s = ctx->state;\n"
        "  const LDKTypedEvent *event = ctx->event;\n"
        "  LDKCompiledScriptPrint print = ctx->print;\n  void *user = ctx->user;\n"
        "  const LDKCompiledScriptHost *host = ctx->host;\n  u32 *steps = ctx->steps;\n"
        "  const char *error = NULL;\n"
        "  (void)s; (void)event; (void)print; (void)user; (void)host; (void)steps; (void)error;\n", file);
  if (!s_execute(e, i, 1u, 0u)) return false;
  fputs("  return (LDKCompiledScriptError){0};\n}\n\n", file);
  for (u32 j = 0; j < e->graph->node_count; ++j)
  {
    const LDKScriptNode *node = &e->graph->nodes[j];
    if (!e->depth[j] || !s_has_body(node->kind))
      continue;
    fprintf(file,
        "static LDKCompiledScriptError s_body_%u_%u(void *data)\n{\n"
        "  ScriptExecution *ctx = data;\n  ScriptState *s = ctx->state;\n"
        "  const LDKTypedEvent *event = ctx->event;\n"
        "  LDKCompiledScriptPrint print = ctx->print;\n  void *user = "
        "ctx->user;\n"
        "  const LDKCompiledScriptHost *host = ctx->host;\n  u32 *steps = "
        "ctx->steps;\n"
        "  const char *error = NULL;\n"
        "  (void)s; (void)event; (void)print; (void)user; (void)host; "
        "(void)steps; (void)error;\n",
        id, node->id);
    if (s_loop(node->kind))
      s_reset_body(e, j);
    fprintf(file, "    ctx->done_%u = true;\n", node->id);
    if (!s_follow(e, j, LDK_SCRIPT_PIN_EXEC_BODY, e->depth[j] + 1u, 0u))
      return false;
    fputs("  return (LDKCompiledScriptError){0};\n}\n\n", file);
  }
  return true;
}

static void s_public_signature(FILE *file, const char *name, u32 id)
{
  fprintf(file,
      "LDKCompiledScriptError ldk_public_%s_%u(\n"
      "    const LDKCompiledScriptCall *call, "
      "const LDKFunctionValue *args, LDKFunctionValue *out)",
      name, id);
}

static void s_public_definition(
    FILE *file, const char *name, const LDKScriptFunction *function)
{
  s_public_signature(file, name, function->id);
  fputs("\n{\n  if (!call", file);
  if (function->input_count)
    fputs(" || !args", file);
  if (function->output_count)
    fputs(" || !out", file);
  for (u32 p = 0; p < function->input_count; ++p)
  {
    fprintf(file, " || args[%u].type != %uu", p, function->inputs[p].type);
    if (function->inputs[p].type == LDK_FIELD_STRING)
      fprintf(file, " || !args[%u].string", p);
  }
  fputs(")\n    return (LDKCompiledScriptError){0, "
        "\"invalid public function arguments\"};\n"
        "  ScriptExecution caller = {.print = call->print, "
        ".user = call->user, .host = call->host,\n"
        "      .steps = call->steps, .call_depth = call->depth, "
        ".call_key = call->key};\n",
      file);
  fprintf(file,
      "  return s_function_%u(&caller, call->node_id, args, out);\n}\n\n",
      function->id);
}

static bool s_header(FILE *file, const LDKScript *graph, const char *name)
{
  fprintf(file,
      "/* Generated by ldk_script_compiler. */\n"
      "#ifndef LDK_GENERATED_%s_H\n#define LDK_GENERATED_%s_H\n\n"
      "#include \"ldk_script_compiled.h\"\n\n",
      name, name);
  for (u32 i = 0; i < graph->function_count; ++i)
    if (graph->functions[i].is_public &&
        !graph->functions[i].import_function_id)
    {
      s_public_signature(file, name, graph->functions[i].id);
      fputs(";\n", file);
    }
  fputs("\n#endif\n", file);
  return !ferror(file);
}

static bool s_generate(ScriptEmitter *e, const char *name, const char *header)
{
  FILE *file = e->file;
  fputs("/* Generated by ldk_script_compiler. */\n"
        "#include \"ldk_script_compiled.h\"\n"
        "#include \"ldk_script_operators.h\"\n"
        "#include <string.h>\n#include <stdlib.h>\n\n",
      file);
  fprintf(file, "#include \"%s\"\n", header);
  for (u32 i = 0; i < e->graph->function_count; ++i)
  {
    const LDKScriptFunction *f = &e->graph->functions[i];
    if (!f->import_function_id)
      continue;
    const char *import = e->unit->import_names[i];
    bool repeated = false;
    for (u32 j = 0; j < i; ++j)
      if (e->graph->functions[j].import_function_id &&
          !strcmp(e->unit->import_names[j], import))
        repeated = true;
    if (!repeated)
      fprintf(file, "#include \"%s.h\"\n", import);
  }
  fputc('\n', file);
  fprintf(file,
      "static inline bool s_step(u32 *steps)\n"
      "{\n  if (!steps) return true;\n  if (*steps >= %uu) return false;\n"
      "  ++*steps;\n  return true;\n}\n\n",
      LDKI_SCRIPT_EXECUTION_BUDGET);
  if (!s_state(e))
    return false;
  const LDKPreparedScript *prepared = e->prepared;
  for (u32 i = 0; i < e->graph->function_count; ++i)
    if (!e->graph->functions[i].import_function_id)
      fprintf(file,
          "static LDKCompiledScriptError s_function_%u(ScriptExecution "
          "*caller, u32 call_id, const LDKFunctionValue *args, "
          "LDKFunctionValue *out);\n",
          e->graph->functions[i].id);
  for (u32 i = 0; i < e->graph->node_count; ++i)
    if (e->graph->nodes[i].kind == LDK_SCRIPT_NODE_LOCAL_ENTRY)
    {
      e->steps = 0u;
      if (!s_entry(e, i)) return false;
    }
  for (u32 i = 0; i < e->graph->function_count; ++i)
    if (e->graph->functions[i].is_public &&
        !e->graph->functions[i].import_function_id)
      s_public_definition(file, name, &e->graph->functions[i]);
  /* Bound code expansion per handler. Runtime accounts for the actually
   * executed branch and shares the step budget across dispatches. */
  for (u32 j = 0; j < prepared->entry_count; ++j)
  {
    u32 i = prepared->entries[j];
    e->steps = 0u;
    if (!s_entry(e, i))
      return false;
  }
  if (prepared->entry_count)
  {
    fputs("static const LDKCompiledScriptEntry s_entries[] = {\n", file);
    for (u32 j = 0; j < prepared->entry_count; ++j)
    {
      u32 i = prepared->entries[j];
      u32 id = e->graph->nodes[i].id;
      const LDKFunctionMeta *meta = prepared->nodes[i].meta;
      fprintf(file, "    {\"%s\", %uu, %uu, s_entry_%u},\n", meta->name,
          meta->signature, id, id);
    }
    fputs("};\n\n", file);
  }
  fprintf(file,
      "const LDKCompiledScript ldk_compiled_%s = {\n"
      "    sizeof(ScriptState), s_initialize, s_read, %s, %uu, s_resolve};\n",
      name, prepared->entry_count ? "s_entries" : "NULL",
      prepared->entry_count);
  return true;
}

static void s_string(FILE *file, const char *text)
{
  LDKFunctionValue value = {.type = LDK_FIELD_STRING, .string = text};
  s_constant(file, &value);
}

static void s_binding(FILE *file, const LDKScript *graph)
{
  fputs("static bool s_bind(void *state, u32 id, const LDKFunctionValue *v)\n"
        "{\n  ScriptState *s = state;\n  if (!s || !v) return false;\n"
        "  switch (id)\n  {\n",
      file);
  for (u32 i = 0; i < graph->variable_count; ++i)
  {
    const LDKScriptVariable *v = &graph->variables[i];
    if (v->function_id) continue;
    const char *member = s_type(v->type).member;
    fprintf(file,
        "  case %uu:\n    if (v->type != %uu) return false;\n"
        "    s->v_%u = ",
        v->id, v->type, v->id);
    if (member)
      fprintf(file, "v->%s", member);
    else
      fputs("*v", file);
    fputs(";\n    return true;\n", file);
  }
  fputs("  default: return false;\n  }\n}\n\n", file);
}

static bool s_unit(ScriptEmitter *e, const char *name, const char *header,
    const LDKScriptEmission *unit)
{
  FILE *file = e->file;
  const LDKScript *g = e->graph;
  fputs("#include \"ldk_script_bundle.h\"\n#include <string.h>\n\n", file);
  if (!s_generate(e, name, header))
    return false;
  s_binding(file, g);
  fprintf(file, "const LDKScriptUnit ldk_unit_%s = {\n    ", name);
  s_string(file, unit->asset);
  fprintf(file, ", %uu, %uu,\n    ", unit->size, unit->hash);
  fprintf(file, "&ldk_compiled_%s, s_bind};\n", name);
  return true;
}

static bool s_replace(const char *temporary, const char *path)
{
  FILE *a = fopen(temporary, "rb"), *b = fopen(path, "rb");
  bool same = a && b;
  if (same)
  {
    unsigned char x[4096], y[4096];
    for (;;)
    {
      size_t nx = fread(x, 1, sizeof(x), a);
      size_t ny = fread(y, 1, sizeof(y), b);
      if (nx != ny || memcmp(x, y, nx) || ferror(a) || ferror(b))
      { same = false; break; }
      if (nx < sizeof(x)) break;
    }
  }
  if (a) fclose(a);
  if (b) fclose(b);
  if (same) return remove(temporary) == 0;
#ifdef _WIN32
  return MoveFileExA(temporary, path, MOVEFILE_REPLACE_EXISTING) != 0;
#else
  return rename(temporary, path) == 0;
#endif
}

static bool s_emit(const LDKScript *graph,
    const LDKPreparedScript *prepared, const char *name, const char *path,
    const LDKScriptEmission *unit, LDKScriptResult *result, bool *unsupported)
{
  if (unsupported) *unsupported = false;
  if (!result)
    return false;
  const char *allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                        "abcdefghijklmnopqrstuvwxyz_0123456789";
  size_t length = strlen(path);
  if (!name[0] || strlen(name) > 63u || name[strspn(name, allowed)])
    return ldki_script_error(result, "Invalid C symbol suffix.");
  if (length <= 2u || strcmp(path + length - 2u, ".c"))
    return ldki_script_error(result, "Expected a .c output path.");

  ScriptEmitter e = {
      .graph = graph, .prepared = prepared, .unit = unit, .result = result};
  for (u32 i = 0; i < graph->function_count; ++i)
    if (graph->functions[i].import_function_id &&
        (!unit->import_names || !unit->import_names[i]))
      return ldki_script_error(result, "Missing imported unit name.");
  const char *base = path;
  for (const char *p = path; *p; ++p)
    if (*p == '/' || *p == '\\')
      base = p + 1;
  if (strpbrk(base, "\"<>\r\n"))
    return ldki_script_error(result, "Invalid C output filename.");
  if (!s_supported(&e))
    return false;
  for (u32 i = 0; i < graph->variable_count; ++i)
    if (!s_type(graph->variables[i].type).name)
      return ldki_script_error(result, "unsupported native variable type");
  if (!ldki_script_validate_ordered(graph, result, &e.order))
    return false;
  e.depth = calloc(graph->node_count + 1u, sizeof(*e.depth));
  e.body_flags = calloc(graph->node_count + 1u, sizeof(*e.body_flags));
  e.evaluated = calloc(graph->node_count + 1u, sizeof(*e.evaluated));
  char *temporary = malloc(length + sizeof(".tmp"));
  char *header = malloc(length + 1u);
  char *header_tmp = malloc(length + sizeof(".tmp"));
  bool ok = false;
  if (!header || !header_tmp || !temporary || !e.evaluated || !e.depth ||
      !e.body_flags)
    ldki_script_error(result, "Cannot allocate C emission storage.");
  else
  {
    memcpy(header, path, length + 1u);
    header[length - 1u] = 'h';
    memcpy(header_tmp, header, length);
    memcpy(header_tmp + length, ".tmp", sizeof(".tmp"));
    memcpy(temporary, path, length);
    memcpy(temporary + length, ".tmp", sizeof(".tmp"));
    e.file = fopen(temporary, "wbx");
    if (!e.file)
      snprintf(result->error, sizeof(result->error),
          "Cannot create temporary output '%s'.", temporary);
    else
    {
      ok = unsupported ?
          ldki_script_emit_native_body(graph, prepared, name, e.file, unit, result, unsupported) :
          s_unit(&e, name, header + (base - path), unit);
      bool failed = ferror(e.file) != 0;
      if (fclose(e.file) != 0)
        failed = true;
      if (ok && !failed)
      {
        FILE *declarations = fopen(header_tmp, "wbx");
        if (!declarations)
          failed = true;
        else
        {
          failed = !s_header(declarations, graph, name);
          if (fclose(declarations) != 0)
            failed = true;
          if (!failed && !s_replace(header_tmp, header))
            failed = true;
          if (failed)
            remove(header_tmp);
        }
      }
      if (failed || (ok && !s_replace(temporary, path)))
      {
        if (unsupported) *unsupported = false;
        snprintf(result->error, sizeof(result->error),
            "Cannot write C output '%s'.", path);
        ok = false;
      }
      if (!ok && !result->error[0])
        ldki_script_error(result, "Cannot lower graph to native C.");
      if (!ok)
        remove(temporary);
    }
  }
  free(header_tmp);
  free(header);
  free(temporary);
  free(e.evaluated);
  free(e.depth);
  free(e.body_flags);
  free(e.order);
  return ok;
}

bool ldki_script_emit_c(const LDKScript *graph,
    const LDKPreparedScript *prepared, const char *name, const char *path,
    const LDKScriptEmission *unit, LDKScriptResult *result)
{
  return s_emit(graph, prepared, name, path, unit, result, NULL);
}

bool ldki_script_emit_native_unit(const LDKScript *graph,
    const LDKPreparedScript *prepared, const char *name, const char *path,
    const LDKScriptEmission *unit, LDKScriptResult *result, bool *unsupported)
{
  return s_emit(graph, prepared, name, path, unit, result, unsupported);
}
