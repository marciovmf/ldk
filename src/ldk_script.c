#include <ldk_script.h>
#include <ldk.h>
#include <ldk_scene.h>
#include <module/ldk_ecs.h>
#include <module/ldk_asset_source.h>
#include <stdx/stdx_tml.h>
#include <math.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *s_kinds[] = {
    "OnSceneStart", "Float", "Add", "Print", "Function", "String", "Subtract", "Multiply",
    "Divide", "Modulo", "Negate", "I32Add", "I32Subtract", "I32Multiply", "I32Divide",
    "I32Modulo", "U32Add", "U32Subtract", "U32Multiply", "U32Divide", "U32Modulo", "U64Add",
    "U64Subtract", "U64Multiply", "U64Divide", "U64Modulo", "FloatEqual", "FloatNotEqual",
    "FloatLess", "FloatLessEqual", "FloatGreater", "FloatGreaterEqual", "I32Equal",
    "I32NotEqual", "I32Less", "I32LessEqual", "I32Greater", "I32GreaterEqual", "U32Equal",
    "U32NotEqual", "U32Less", "U32LessEqual", "U32Greater", "U32GreaterEqual", "U64Equal",
    "U64NotEqual", "U64Less", "U64LessEqual", "U64Greater", "U64GreaterEqual", "And", "Or",
    "Xor", "BoolEqual", "Not", "EntityEqual", "I32ToFloat", "U32ToFloat", "U64ToFloat",
    "Branch", "ForRange", "ForEachEntity", "ForEachComponent", "GetVariable", "SetVariable",
};

typedef char LDKScriptNodeKindCoverage[
    sizeof(s_kinds) / sizeof(s_kinds[0]) == LDK_SCRIPT_NODE_COUNT ? 1 : -1];

static bool s_error(LDKScriptResult *result, const char *message)
{
  if (result) snprintf(result->error, sizeof(result->error), "%s", message);
  return false;
}

static u32 s_index(const LDKScript *script, u32 id)
{
  for (u32 i = 0; i < script->node_count; ++i)
    if (script->nodes[i].id == id) return i;
  return script->node_count;
}

const LDKFunctionMeta *ldk_script_node_function(const LDKScriptNode *node)
{
  if (!node || node->kind != LDK_SCRIPT_NODE_FUNCTION ||
      !memchr(node->function, 0, sizeof(node->function))) return NULL;
  const LDKFunctionMeta *meta = ldk_function_metadata_find(node->function);
  return meta && meta->signature == node->signature ? meta : NULL;
}

typedef struct LDKScriptOperator
{
  const char *name;
  LDKFunctionType input, output;
  bool unary;
} LDKScriptOperator;

static const LDKScriptOperator s_operators[] = {
    {"Subtract (-)", LDK_FUNCTION_FLOAT, LDK_FUNCTION_FLOAT, false},
    {"Multiply (*)", LDK_FUNCTION_FLOAT, LDK_FUNCTION_FLOAT, false},
    {"Divide (/)", LDK_FUNCTION_FLOAT, LDK_FUNCTION_FLOAT, false},
    {"Modulo (%)", LDK_FUNCTION_FLOAT, LDK_FUNCTION_FLOAT, false},
    {"Negate (-)", LDK_FUNCTION_FLOAT, LDK_FUNCTION_FLOAT, true},
    {"Add (+) i32", LDK_FUNCTION_I32, LDK_FUNCTION_I32, false},
    {"Subtract (-) i32", LDK_FUNCTION_I32, LDK_FUNCTION_I32, false},
    {"Multiply (*) i32", LDK_FUNCTION_I32, LDK_FUNCTION_I32, false},
    {"Divide (/) i32", LDK_FUNCTION_I32, LDK_FUNCTION_I32, false},
    {"Modulo (%) i32", LDK_FUNCTION_I32, LDK_FUNCTION_I32, false},
    {"Add (+) u32", LDK_FUNCTION_U32, LDK_FUNCTION_U32, false},
    {"Subtract (-) u32", LDK_FUNCTION_U32, LDK_FUNCTION_U32, false},
    {"Multiply (*) u32", LDK_FUNCTION_U32, LDK_FUNCTION_U32, false},
    {"Divide (/) u32", LDK_FUNCTION_U32, LDK_FUNCTION_U32, false},
    {"Modulo (%) u32", LDK_FUNCTION_U32, LDK_FUNCTION_U32, false},
    {"Add (+) u64", LDK_FUNCTION_U64, LDK_FUNCTION_U64, false},
    {"Subtract (-) u64", LDK_FUNCTION_U64, LDK_FUNCTION_U64, false},
    {"Multiply (*) u64", LDK_FUNCTION_U64, LDK_FUNCTION_U64, false},
    {"Divide (/) u64", LDK_FUNCTION_U64, LDK_FUNCTION_U64, false},
    {"Modulo (%) u64", LDK_FUNCTION_U64, LDK_FUNCTION_U64, false},
    {"Equal (==) float", LDK_FUNCTION_FLOAT, LDK_FUNCTION_BOOL, false},
    {"Not Equal (!=) float", LDK_FUNCTION_FLOAT, LDK_FUNCTION_BOOL, false},
    {"Less (<) float", LDK_FUNCTION_FLOAT, LDK_FUNCTION_BOOL, false},
    {"Less or Equal (<=) float", LDK_FUNCTION_FLOAT, LDK_FUNCTION_BOOL, false},
    {"Greater (>) float", LDK_FUNCTION_FLOAT, LDK_FUNCTION_BOOL, false},
    {"Greater or Equal (>=) float", LDK_FUNCTION_FLOAT, LDK_FUNCTION_BOOL, false},
    {"Equal (==) i32", LDK_FUNCTION_I32, LDK_FUNCTION_BOOL, false},
    {"Not Equal (!=) i32", LDK_FUNCTION_I32, LDK_FUNCTION_BOOL, false},
    {"Less (<) i32", LDK_FUNCTION_I32, LDK_FUNCTION_BOOL, false},
    {"Less or Equal (<=) i32", LDK_FUNCTION_I32, LDK_FUNCTION_BOOL, false},
    {"Greater (>) i32", LDK_FUNCTION_I32, LDK_FUNCTION_BOOL, false},
    {"Greater or Equal (>=) i32", LDK_FUNCTION_I32, LDK_FUNCTION_BOOL, false},
    {"Equal (==) u32", LDK_FUNCTION_U32, LDK_FUNCTION_BOOL, false},
    {"Not Equal (!=) u32", LDK_FUNCTION_U32, LDK_FUNCTION_BOOL, false},
    {"Less (<) u32", LDK_FUNCTION_U32, LDK_FUNCTION_BOOL, false},
    {"Less or Equal (<=) u32", LDK_FUNCTION_U32, LDK_FUNCTION_BOOL, false},
    {"Greater (>) u32", LDK_FUNCTION_U32, LDK_FUNCTION_BOOL, false},
    {"Greater or Equal (>=) u32", LDK_FUNCTION_U32, LDK_FUNCTION_BOOL, false},
    {"Equal (==) u64", LDK_FUNCTION_U64, LDK_FUNCTION_BOOL, false},
    {"Not Equal (!=) u64", LDK_FUNCTION_U64, LDK_FUNCTION_BOOL, false},
    {"Less (<) u64", LDK_FUNCTION_U64, LDK_FUNCTION_BOOL, false},
    {"Less or Equal (<=) u64", LDK_FUNCTION_U64, LDK_FUNCTION_BOOL, false},
    {"Greater (>) u64", LDK_FUNCTION_U64, LDK_FUNCTION_BOOL, false},
    {"Greater or Equal (>=) u64", LDK_FUNCTION_U64, LDK_FUNCTION_BOOL, false},
    {"And", LDK_FUNCTION_BOOL, LDK_FUNCTION_BOOL, false},
    {"Or", LDK_FUNCTION_BOOL, LDK_FUNCTION_BOOL, false},
    {"Xor", LDK_FUNCTION_BOOL, LDK_FUNCTION_BOOL, false},
    {"Equal (==) bool", LDK_FUNCTION_BOOL, LDK_FUNCTION_BOOL, false},
    {"Not", LDK_FUNCTION_BOOL, LDK_FUNCTION_BOOL, true},
    {"Equal (==) Entity", LDK_FUNCTION_ENTITY, LDK_FUNCTION_BOOL, false},
    {"i32 to float", LDK_FUNCTION_I32, LDK_FUNCTION_FLOAT, true},
    {"u32 to float", LDK_FUNCTION_U32, LDK_FUNCTION_FLOAT, true},
    {"u64 to float", LDK_FUNCTION_U64, LDK_FUNCTION_FLOAT, true},
};

typedef char LDKScriptOperatorCoverage[
    sizeof(s_operators) / sizeof(s_operators[0]) ==
        LDK_SCRIPT_NODE_BRANCH - LDK_SCRIPT_NODE_SUBTRACT ? 1 : -1];

static const LDKScriptOperator *s_operator(LDKScriptNodeKind kind)
{
  if (kind < LDK_SCRIPT_NODE_SUBTRACT || kind >= LDK_SCRIPT_NODE_BRANCH) return NULL;
  return &s_operators[kind - LDK_SCRIPT_NODE_SUBTRACT];
}

const char *ldk_script_builtin_name(LDKScriptNodeKind kind)
{
  const LDKScriptOperator *op = s_operator(kind);
  if (op) return op->name;
  switch (kind)
  {
  case LDK_SCRIPT_NODE_VARIABLE_GET: return "Get Variable";
  case LDK_SCRIPT_NODE_VARIABLE_SET: return "Set Variable";
  case LDK_SCRIPT_NODE_BRANCH: return "Branch";
  case LDK_SCRIPT_NODE_FOR_RANGE: return "For Range";
  case LDK_SCRIPT_NODE_FOR_EACH_ENTITY: return "For Each Entity";
  case LDK_SCRIPT_NODE_FOR_EACH_COMPONENT: return "For Each Component";
  default: return NULL;
  }
}

const char *ldk_script_builtin_pin_name(LDKScriptNodeKind kind, u32 pin, bool output)
{
  const LDKScriptOperator *op = s_operator(kind);
  if (op)
  {
    if (output) return pin == LDK_SCRIPT_PIN_FLOAT_OUT ? "Result" : NULL;
    if (pin == LDK_SCRIPT_PIN_FLOAT_A) return op->unary ? "Value" : "A";
    return pin == LDK_SCRIPT_PIN_FLOAT_B && !op->unary ? "B" : NULL;
  }
  if (kind == LDK_SCRIPT_NODE_VARIABLE_GET)
    return output && pin == LDK_SCRIPT_PIN_FLOAT_OUT ? "Value" : NULL;
  if (kind == LDK_SCRIPT_NODE_VARIABLE_SET)
  {
    if (output) return pin == LDK_SCRIPT_PIN_EXEC_OUT ? "Then" : NULL;
    return pin == LDK_SCRIPT_PIN_EXEC_IN ? "Exec" :
        pin == LDK_SCRIPT_PIN_FLOAT_A ? "Value" : NULL;
  }
  if (!ldk_script_builtin_name(kind)) return NULL;
  if (!output && pin == LDK_SCRIPT_PIN_EXEC_IN) return "Exec";
  if (kind == LDK_SCRIPT_NODE_BRANCH)
  {
    if (output && pin == LDK_SCRIPT_PIN_EXEC_OUT) return "True";
    if (output && pin == LDK_SCRIPT_PIN_EXEC_FALSE) return "False";
    if (!output && pin == LDK_SCRIPT_PIN_FLOAT_A) return "Condition";
    return NULL;
  }
  if (output && pin == LDK_SCRIPT_PIN_EXEC_BODY) return "Body";
  if (output && pin == LDK_SCRIPT_PIN_EXEC_OUT) return "Completed";
  if (output && pin == LDK_SCRIPT_PIN_FLOAT_OUT)
    return kind == LDK_SCRIPT_NODE_FOR_RANGE ? "Index" : "Entity";
  if (!output && kind == LDK_SCRIPT_NODE_FOR_RANGE)
  {
    if (pin == LDK_SCRIPT_PIN_FLOAT_A) return "First";
    if (pin == LDK_SCRIPT_PIN_FLOAT_B) return "End (exclusive)";
  }
  if (!output && kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT && pin == LDK_SCRIPT_PIN_FLOAT_A)
    return "Component Type";
  return NULL;
}

bool ldk_script_node_pin_type(const LDKScriptNode *node, u32 pin,
    bool output, LDKFunctionType *type)
{
  if (!node || !type) return false;
  *type = LDK_FUNCTION_FLOAT;
  const LDKScriptOperator *op = s_operator(node->kind);
  if (op)
  {
    *type = output ? op->output : op->input;
    return ldk_script_builtin_pin_name(node->kind, pin, output) != NULL;
  }
  if (ldk_script_builtin_name(node->kind))
  {
    if (!ldk_script_builtin_pin_name(node->kind, pin, output)) return false;
    if (pin == LDK_SCRIPT_PIN_EXEC_IN || pin == LDK_SCRIPT_PIN_EXEC_OUT ||
        pin == LDK_SCRIPT_PIN_EXEC_BODY || pin == LDK_SCRIPT_PIN_EXEC_FALSE)
      *type = LDK_FUNCTION_VOID;
    else if (node->kind == LDK_SCRIPT_NODE_VARIABLE_GET || node->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
      *type = node->variable_type;
    else if (node->kind == LDK_SCRIPT_NODE_BRANCH) *type = LDK_FUNCTION_BOOL;
    else if (node->kind == LDK_SCRIPT_NODE_FOR_RANGE) *type = LDK_FUNCTION_I32;
    else *type = output ? LDK_FUNCTION_ENTITY : LDK_FUNCTION_U32;
    return true;
  }
  switch (node->kind)
  {
  case LDK_SCRIPT_NODE_SCENE_START:
    *type = LDK_FUNCTION_VOID;
    return output && pin == LDK_SCRIPT_PIN_EXEC_OUT;
  case LDK_SCRIPT_NODE_FLOAT:
    return output && pin == LDK_SCRIPT_PIN_FLOAT_OUT;
  case LDK_SCRIPT_NODE_STRING:
    *type = LDK_FUNCTION_STRING;
    return output && pin == LDK_SCRIPT_PIN_STRING_OUT;
  case LDK_SCRIPT_NODE_ADD:
    return output ? pin == LDK_SCRIPT_PIN_FLOAT_OUT :
        pin == LDK_SCRIPT_PIN_FLOAT_A || pin == LDK_SCRIPT_PIN_FLOAT_B;
  case LDK_SCRIPT_NODE_PRINT:
    if (pin == LDK_SCRIPT_PIN_EXEC_IN || pin == LDK_SCRIPT_PIN_EXEC_OUT)
    {
      *type = LDK_FUNCTION_VOID;
      return output ? pin == LDK_SCRIPT_PIN_EXEC_OUT : pin == LDK_SCRIPT_PIN_EXEC_IN;
    }
    return !output && pin == LDK_SCRIPT_PIN_FLOAT_A;
  case LDK_SCRIPT_NODE_FUNCTION:
  {
    const LDKFunctionMeta *meta = ldk_script_node_function(node);
    if (!meta) return false;
    if (pin == LDK_SCRIPT_PIN_EXEC_IN || pin == LDK_SCRIPT_PIN_EXEC_OUT)
    {
      *type = LDK_FUNCTION_VOID;
      return !meta->pure && (output ? pin == LDK_SCRIPT_PIN_EXEC_OUT : pin == LDK_SCRIPT_PIN_EXEC_IN);
    }
    if (output && pin == LDK_SCRIPT_PIN_FUNCTION_RESULT && meta->return_type != LDK_FUNCTION_VOID)
    {
      *type = meta->return_type;
      return true;
    }
    if (output && pin > LDK_SCRIPT_PIN_FUNCTION_RESULT &&
        pin - LDK_SCRIPT_PIN_FUNCTION_RESULT <= meta->output_count)
    {
      *type = meta->outputs[pin - LDK_SCRIPT_PIN_FUNCTION_RESULT - 1u].type;
      return true;
    }
    if (!output && pin >= LDK_SCRIPT_PIN_FUNCTION_ARGUMENT &&
        pin - LDK_SCRIPT_PIN_FUNCTION_ARGUMENT < meta->parameter_count)
    {
      *type = meta->parameters[pin - LDK_SCRIPT_PIN_FUNCTION_ARGUMENT].type;
      return true;
    }
    return false;
  }
  default: return false;
  }
}

const char *ldk_script_literal_default(LDKFunctionType type)
{
  switch (type)
  {
  case LDK_FUNCTION_FLOAT: return "0.0";
  case LDK_FUNCTION_I32: case LDK_FUNCTION_U32: case LDK_FUNCTION_U64: return "0";
  case LDK_FUNCTION_BOOL: return "false";
  case LDK_FUNCTION_VEC2: return "0, 0";
  case LDK_FUNCTION_VEC3: return "0, 0, 0";
  case LDK_FUNCTION_VEC4: return "0, 0, 0, 0";
  case LDK_FUNCTION_QUAT: return "0, 0, 0, 1";
  case LDK_FUNCTION_STRING: return "";
  case LDK_FUNCTION_FLOAT_ARRAY: return "1";
  case LDK_FUNCTION_QUAT_ARRAY: return "0, 0, 0, 1";
  default: return NULL;
  }
}

bool ldk_script_literal_parse(LDKFunctionType type, const char *text,
    LDKFunctionValue *out)
{
  if (!text || !out) return false;
  const char *fallback = ldk_script_literal_default(type);
  if (!fallback) return false;
  if (!*text && type != LDK_FUNCTION_STRING) text = fallback;
  LDKFunctionValue value = {.type = type};
  char *end;
  if (type == LDK_FUNCTION_STRING)
  {
    if (strlen(text) >= sizeof(value.string)) return false;
    memcpy(value.string, text, strlen(text) + 1u);
  }
  else if (type == LDK_FUNCTION_FLOAT_ARRAY || type == LDK_FUNCTION_QUAT_ARRAY)
  {
    u32 count = 0;
    u32 components = type == LDK_FUNCTION_FLOAT_ARRAY ? 1u : 4u;
    for (;;)
    {
      if (count >= LDK_FUNCTION_ARRAY_CAPACITY) return false;
      float v[4] = {0};
      for (u32 i = 0; i < components; ++i)
      {
        v[i] = strtof(text, &end);
        if (end == text || !isfinite(v[i])) return false;
        while (isspace((unsigned char)*end)) ++end;
        if (i + 1u < components)
        {
          if (*end != ',') return false;
          text = end + 1;
        }
      }
      if (components == 1u) value.float_array.values[count] = v[0];
      else value.quat_array.values[count] = (Quat){v[0], v[1], v[2], v[3]};
      ++count;
      if (!*end) break;
      if (*end != (components == 1u ? ',' : ';')) return false;
      text = end + 1;
    }
    if (components == 1u) value.float_array.count = count;
    else value.quat_array.count = count;
  }
  else if (type == LDK_FUNCTION_BOOL)
  {
    if (!strcmp(text, "true")) value.boolean = true;
    else if (strcmp(text, "false")) return false;
  }
  else if (type == LDK_FUNCTION_I32 || type == LDK_FUNCTION_U32 ||
      type == LDK_FUNCTION_U64)
  {
    errno = 0;
    if (type == LDK_FUNCTION_I32)
    {
      long long n = strtoll(text, &end, 10);
      if (errno || end == text || *end || n < INT32_MIN || n > INT32_MAX) return false;
      value.int32 = (i32)n;
    }
    else
    {
      while (isspace((unsigned char)*text)) ++text;
      if (*text == '-') return false;
      unsigned long long n = strtoull(text, &end, 10);
      if (errno || end == text || *end) return false;
      if (type == LDK_FUNCTION_U32)
      {
        if (n > UINT32_MAX) return false;
        value.uint32 = (u32)n;
      }
      else
      {
        if (n > UINT64_MAX) return false;
        value.uint64 = (u64)n;
      }
    }
  }
  else
  {
    float v[4] = {0};
    u32 count = type == LDK_FUNCTION_FLOAT ? 1u : type == LDK_FUNCTION_VEC2 ? 2u :
        type == LDK_FUNCTION_VEC3 ? 3u : 4u;
    for (u32 i = 0; i < count; ++i)
    {
      v[i] = strtof(text, &end);
      if (end == text || !isfinite(v[i])) return false;
      while (isspace((unsigned char)*end)) ++end;
      if (i + 1u < count)
      {
        if (*end != ',') return false;
        text = end + 1;
      }
      else if (*end) return false;
    }
    switch (type)
    {
    case LDK_FUNCTION_FLOAT: value.f32 = v[0]; break;
    case LDK_FUNCTION_VEC2: value.vec2 = (Vec2){v[0], v[1]}; break;
    case LDK_FUNCTION_VEC3: value.vec3 = (Vec3){v[0], v[1], v[2]}; break;
    case LDK_FUNCTION_VEC4: value.vec4 = (Vec4){v[0], v[1], v[2], v[3]}; break;
    case LDK_FUNCTION_QUAT: value.quat = (Quat){v[0], v[1], v[2], v[3]}; break;
    default: return false;
    }
  }
  *out = value;
  return true;
}

static bool s_literal_pin(const LDKScriptNode *node, u32 index, LDKFunctionType *type)
{
  if (node->kind == LDK_SCRIPT_NODE_FUNCTION)
    return ldk_script_node_pin_type(node, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + index, false, type);
  if (ldk_script_builtin_name(node->kind))
    return index < 2u && ldk_script_node_pin_type(node,
        LDK_SCRIPT_PIN_FLOAT_A + index, false, type);
  if (index == 0 && (node->kind == LDK_SCRIPT_NODE_ADD || node->kind == LDK_SCRIPT_NODE_PRINT))
  {
    *type = LDK_FUNCTION_FLOAT;
    return true;
  }
  if (index == 1 && node->kind == LDK_SCRIPT_NODE_ADD)
  {
    *type = LDK_FUNCTION_FLOAT;
    return true;
  }
  return false;
}

static u32 s_variable_index(const LDKScript *script, u32 id)
{
  for (u32 i = 0; i < script->variable_count; ++i)
    if (script->variables[i].id == id) return i;
  return script->variable_count;
}

static bool s_variable_initial(const LDKScriptVariable *variable, LDKFunctionValue *out)
{
  if (!memchr(variable->initial, 0, sizeof(variable->initial))) return false;
  if (ldk_script_literal_default(variable->type))
    return ldk_script_literal_parse(variable->type, variable->initial, out);
  if (variable->initial[0]) return false;
  *out = (LDKFunctionValue){.type = variable->type};
  switch (variable->type)
  {
  case LDK_FUNCTION_ENTITY: out->entity = x_handle_null(); return true;
  case LDK_FUNCTION_PREFAB: out->prefab.h = x_handle_null(); return true;
  case LDK_FUNCTION_MAT2: out->mat2 = mat2_identity(); return true;
  case LDK_FUNCTION_MAT3: out->mat3 = mat3_identity(); return true;
  case LDK_FUNCTION_MAT4: out->mat4 = mat4_identity(); return true;
  case LDK_FUNCTION_QUATDUAL: out->quatdual = quatdual_id(); return true;
  default: return false;
  }
}

static bool s_visit(const LDKScript *script, u32 i, u8 *state)
{
  if (state[i] == 1) return false;
  if (state[i] == 2) return true;
  state[i] = 1;
  for (u32 j = 0; j < script->link_count; ++j)
    if (script->links[j].from_node == script->nodes[i].id &&
        !s_visit(script, s_index(script, script->links[j].to_node), state))
      return false;
  state[i] = 2;
  return true;
}

bool ldk_script_validate(const LDKScript *script, LDKScriptResult *result)
{
  if (result) result->error[0] = 0;
  if (!script || script->node_count > LDK_SCRIPT_NODE_CAPACITY ||
      script->link_count > LDK_SCRIPT_LINK_CAPACITY ||
      script->variable_count > LDK_SCRIPT_VARIABLE_CAPACITY)
    return s_error(result, "Invalid script or graph capacity exceeded.");
  for (u32 i = 0; i < script->variable_count; ++i)
  {
    const LDKScriptVariable *v = &script->variables[i];
    LDKFunctionValue initial;
    if (!v->id || v->id == UINT32_MAX || !v->name[0] ||
        !memchr(v->name, 0, sizeof(v->name)) ||
        s_variable_index(script, v->id) != i || !s_variable_initial(v, &initial))
      return s_error(result, "Invalid script variable or initial value.");
    for (u32 j = 0; j < i; ++j)
      if (!strcmp(v->name, script->variables[j].name))
        return s_error(result, "Duplicate script variable name.");
  }
  for (u32 i = 0; i < script->node_count; ++i)
  {
    const LDKScriptNode *n = &script->nodes[i];
    if (!n->id || n->id == UINT32_MAX || (u32)n->kind >= LDK_SCRIPT_NODE_COUNT ||
        !isfinite(n->x) || !isfinite(n->y) || !isfinite(n->value) ||
        s_index(script, n->id) != i)
      return s_error(result, "Invalid or duplicate script node.");
    if (n->kind == LDK_SCRIPT_NODE_VARIABLE_GET || n->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
    {
      u32 v = s_variable_index(script, n->variable_id);
      if (v == script->variable_count || n->variable_type != script->variables[v].type)
        return s_error(result, "Missing variable or changed variable type.");
    }
    if (!memchr(n->string, 0, sizeof(n->string)))
      return s_error(result, "Unterminated string constant.");
    if (n->kind == LDK_SCRIPT_NODE_FUNCTION && !ldk_script_node_function(n))
    {
      char error[256];
      snprintf(error, sizeof(error), "Unknown function or changed signature: %.127s", n->function);
      return s_error(result, error);
    }
    const LDKFunctionMeta *meta = ldk_script_node_function(n);
    LDKFunctionValue array_value;
    if (!memchr(n->float_array, 0, sizeof(n->float_array)) ||
        !memchr(n->quat_array, 0, sizeof(n->quat_array)))
      return s_error(result, "Unterminated array literal.");
    if (n->float_array[0] || n->quat_array[0])
    {
      bool has_float = n->kind == LDK_SCRIPT_NODE_VARIABLE_SET && n->variable_type == LDK_FUNCTION_FLOAT_ARRAY;
      bool has_quat = n->kind == LDK_SCRIPT_NODE_VARIABLE_SET && n->variable_type == LDK_FUNCTION_QUAT_ARRAY;
      if (meta)
        for (u32 p = 0; p < meta->parameter_count; ++p)
        {
          has_float |= meta->parameters[p].type == LDK_FUNCTION_FLOAT_ARRAY;
          has_quat |= meta->parameters[p].type == LDK_FUNCTION_QUAT_ARRAY;
        }
      if ((n->float_array[0] && (!has_float || !ldk_script_literal_parse(LDK_FUNCTION_FLOAT_ARRAY, n->float_array, &array_value))) ||
          (n->quat_array[0] && (!has_quat || !ldk_script_literal_parse(LDK_FUNCTION_QUAT_ARRAY, n->quat_array, &array_value))))
        return s_error(result, "Invalid node array literal.");
    }
    for (u32 p = 0; p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
    {
      LDKFunctionType type;
      if (!memchr(n->literals[p], 0, sizeof(n->literals[p])))
        return s_error(result, "Unterminated input literal.");
      if (!n->literals[p][0]) continue;
      LDKFunctionValue value;
      if (!s_literal_pin(n, p, &type) || type == LDK_FUNCTION_STRING ||
          type == LDK_FUNCTION_FLOAT_ARRAY || type == LDK_FUNCTION_QUAT_ARRAY ||
          !ldk_script_literal_parse(type, n->literals[p], &value))
        return s_error(result, "Invalid node input literal.");
    }
  }
  for (u32 i = 0; i < script->link_count; ++i)
  {
    const LDKScriptLink *l = &script->links[i];
    u32 a = s_index(script, l->from_node), b = s_index(script, l->to_node);
    LDKFunctionType from_type, to_type;
    if (!l->id || l->id == UINT32_MAX || a == script->node_count ||
        b == script->node_count || a == b ||
        !ldk_script_node_pin_type(&script->nodes[a], l->from_pin, true, &from_type) ||
        !ldk_script_node_pin_type(&script->nodes[b], l->to_pin, false, &to_type) ||
        from_type != to_type)
      return s_error(result, "Invalid or incompatible script link.");
    for (u32 j = 0; j < i; ++j)
      if (script->links[j].id == l->id ||
          (script->links[j].to_node == l->to_node &&
              script->links[j].to_pin == l->to_pin))
        return s_error(result, "Duplicate link or multiple sources for an input.");
  }
  u8 state[LDK_SCRIPT_NODE_CAPACITY] = {0};
  for (u32 i = 0; i < script->node_count; ++i)
    if (!s_visit(script, i, state)) return s_error(result, "Script contains a cycle.");
  return true;
}

static bool s_read_id(const TMLDocument *doc, const TMLNode *node,
    const char *name, u32 *out)
{
  i64 v;
  if (!tml_node_get_i64(doc, node, name, &v) || v <= 0 || v >= UINT32_MAX)
    return false;
  *out = (u32)v;
  return true;
}

static bool s_read_float(const TMLDocument *doc, const TMLNode *node,
    const char *name, float *out)
{
  f64 v;
  i64 integer;
  if (!tml_node_get_f64(doc, node, name, &v))
  {
    if (!tml_node_get_i64(doc, node, name, &integer)) return false;
    v = (f64)integer;
  }
  *out = (float)v;
  return isfinite(*out);
}

bool ldk_script_from_tml(const char *text, LDKScript *out, LDKScriptResult *result)
{
  if (!text || !out) return s_error(result, "Invalid script arguments.");
  TMLParseResult parsed = tml_parse(text);
  if (!parsed.ok)
  {
    char error[256];
    snprintf(error, sizeof(error), "TML parse error at %u:%u: %.200s",
        parsed.line, parsed.column, parsed.error);
    return s_error(result, error);
  }
  const TMLDocument *doc = parsed.document;
  const TMLNode *root = tml_root_node_at(doc, 0);
  LDKScript *script = calloc(1, sizeof(*script));
  if (!script)
  {
    tml_document_free(parsed.document);
    return s_error(result, "Cannot allocate script graph.");
  }
  i64 version;
  bool ok = root && doc->root_node_count == 1 &&
      strcmp(root->name.data, "script") == 0 &&
      tml_node_get_i64(doc, root, "version", &version) &&
      (version == 1 || version == 2 || version == LDK_SCRIPT_TML_VERSION);
  const TMLNode *nodes = ok ? tml_node_find_child(doc, root, "nodes") : NULL;
  const TMLNode *links = ok ? tml_node_find_child(doc, root, "links") : NULL;
  ok = ok && nodes && links && nodes->child_count <= LDK_SCRIPT_NODE_CAPACITY &&
      links->child_count <= LDK_SCRIPT_LINK_CAPACITY;
  const TMLNode *variables = ok ? tml_node_find_child(doc, root, "variables") : NULL;
  if (variables)
  {
    ok = version == 3 && variables->child_count <= LDK_SCRIPT_VARIABLE_CAPACITY;
    for (u32 i = 0; ok && i < variables->child_count; ++i)
    {
      const TMLNode *child = tml_node_child_at(doc, variables, i);
      LDKScriptVariable *v = &script->variables[script->variable_count++];
      TMLString name, initial;
      u32 type;
      ok = s_read_id(doc, child, "id", &v->id) && s_read_id(doc, child, "type", &type) &&
          type <= LDK_FUNCTION_U64 && tml_node_get_string(doc, child, "name", &name) &&
          tml_node_get_string(doc, child, "initial", &initial) &&
          strlen(name.data) < sizeof(v->name) && strlen(initial.data) < sizeof(v->initial);
      if (ok)
      {
        v->type = (LDKFunctionType)type;
        snprintf(v->name, sizeof(v->name), "%s", name.data);
        snprintf(v->initial, sizeof(v->initial), "%s", initial.data);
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
    if (!ok) break;
    u32 k = 0;
    while (k < LDK_SCRIPT_NODE_COUNT && strcmp(kind.data, s_kinds[k]) != 0) ++k;
    n->kind = (LDKScriptNodeKind)k;
    ok = k < LDK_SCRIPT_NODE_COUNT && (k != LDK_SCRIPT_NODE_FLOAT ||
        s_read_float(doc, child, "value", &n->value));
    if (ok && k == LDK_SCRIPT_NODE_STRING)
    {
      TMLString string;
      ok = tml_node_get_string(doc, child, "value", &string) &&
          strlen(string.data) < sizeof(n->string);
      if (ok) snprintf(n->string, sizeof(n->string), "%s", string.data);
    }
    if (ok && k == LDK_SCRIPT_NODE_FUNCTION)
    {
      TMLString function;
      ok = tml_node_get_string(doc, child, "function", &function) &&
          strlen(function.data) < sizeof(n->function) &&
          s_read_id(doc, child, "signature", &n->signature);
      if (ok) snprintf(n->function, sizeof(n->function), "%s", function.data);
    }
    if (ok && (k == LDK_SCRIPT_NODE_VARIABLE_GET || k == LDK_SCRIPT_NODE_VARIABLE_SET))
    {
      u32 type;
      ok = version == 3 && s_read_id(doc, child, "variable", &n->variable_id) &&
          s_read_id(doc, child, "variable_type", &type) && type <= LDK_FUNCTION_U64;
      if (ok) n->variable_type = (LDKFunctionType)type;
    }
    for (u32 p = 0; ok && p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
    {
      char key[24];
      snprintf(key, sizeof(key), "input_%u", p);
      TMLString literal;
      if (tml_node_find_entry(doc, child, key))
      {
        ok = tml_node_get_string(doc, child, key, &literal) &&
            strlen(literal.data) < sizeof(n->literals[p]);
        if (ok) snprintf(n->literals[p], sizeof(n->literals[p]), "%s", literal.data);
      }
    }
    if (ok && (k == LDK_SCRIPT_NODE_FUNCTION || k == LDK_SCRIPT_NODE_VARIABLE_SET))
    {
      TMLString literal;
      if (tml_node_find_entry(doc, child, "input_string"))
      {
        ok = tml_node_get_string(doc, child, "input_string", &literal) &&
            strlen(literal.data) < sizeof(n->string);
        if (ok) snprintf(n->string, sizeof(n->string), "%s", literal.data);
      }
      if (ok && tml_node_find_entry(doc, child, "input_float_array"))
      {
        ok = tml_node_get_string(doc, child, "input_float_array", &literal) &&
            strlen(literal.data) < sizeof(n->float_array);
        if (ok) snprintf(n->float_array, sizeof(n->float_array), "%s", literal.data);
      }
      if (ok && tml_node_find_entry(doc, child, "input_quat_array"))
      {
        ok = tml_node_get_string(doc, child, "input_quat_array", &literal) &&
            strlen(literal.data) < sizeof(n->quat_array);
        if (ok) snprintf(n->quat_array, sizeof(n->quat_array), "%s", literal.data);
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
  tml_document_free(parsed.document);
  if (!ok) s_error(result, "Invalid script TML structure or version.");
  else ok = ldk_script_validate(script, result);
  if (ok) *out = *script;
  free(script);
  return ok;
}

bool ldk_script_load(const char *path, LDKScript *out, LDKScriptResult *result)
{
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetSourceFile file;
  if (!source || !path || !out || !ldk_asset_source_find(source, path, &file))
    return s_error(result, "Script asset not found.");
  u64 size = ldk_asset_source_file_size(&file);
  if (size > 1024u * 1024u) return s_error(result, "Script asset exceeds size limit.");
  char *text = malloc((size_t)size + 1u);
  if (!text) return s_error(result, "Cannot allocate script buffer.");
  bool ok = ldk_asset_source_file_read(&file, text, size) && !memchr(text, 0, (size_t)size);
  text[size] = 0;
  if (ok) ok = ldk_script_from_tml(text, out, result);
  else s_error(result, "Cannot read script asset.");
  free(text);
  return ok;
}

#ifdef LDK_EDITOR
static bool s_write_string(FILE *file, const char *string)
{
  if (fputc('"', file) == EOF) return false;
  for (; *string; ++string)
  {
    switch (*string)
    {
    case '\\': if (fputs("\\\\", file) == EOF) return false; break;
    case '"': if (fputs("\\\"", file) == EOF) return false; break;
    case '\n': if (fputs("\\n", file) == EOF) return false; break;
    case '\r': if (fputs("\\r", file) == EOF) return false; break;
    case '\t': if (fputs("\\t", file) == EOF) return false; break;
    default: if (fputc((unsigned char)*string, file) == EOF) return false; break;
    }
  }
  return fputc('"', file) != EOF;
}

bool ldk_script_save_file(const char *path, const LDKScript *script, LDKScriptResult *result)
{
  if (!path) return s_error(result, "Invalid script output path.");
  if (!ldk_script_validate(script, result)) return false;
  FILE *file = fopen(path, "wb");
  if (!file) return s_error(result, "Cannot open script for writing.");
  bool ok = fprintf(file, "script:\n  version: %u\n  variables:\n", LDK_SCRIPT_TML_VERSION) >= 0;
  for (u32 i = 0; ok && i < script->variable_count; ++i)
  {
    const LDKScriptVariable *v = &script->variables[i];
    ok = fprintf(file, "    - id: %u\n      type: %u\n      name: ", v->id, (u32)v->type) >= 0 &&
        s_write_string(file, v->name) && fputs("\n      initial: ", file) != EOF &&
        s_write_string(file, v->initial) && fputc('\n', file) != EOF;
  }
  if (ok) ok = fputs("  nodes:\n", file) != EOF;
  for (u32 i = 0; ok && i < script->node_count; ++i)
  {
    const LDKScriptNode *n = &script->nodes[i];
    ok = fprintf(file, "    - id: %u\n      kind: \"%s\"\n      x: %#.9g\n      y: %#.9g\n",
        n->id, s_kinds[n->kind], (double)n->x, (double)n->y) >= 0;
    if (ok && n->kind == LDK_SCRIPT_NODE_FLOAT)
      ok = fprintf(file, "      value: %#.9g\n", (double)n->value) >= 0;
    if (ok && n->kind == LDK_SCRIPT_NODE_STRING)
      ok = fputs("      value: ", file) != EOF && s_write_string(file, n->string) && fputc('\n', file) != EOF;
    if (ok && n->kind == LDK_SCRIPT_NODE_FUNCTION)
      ok = fprintf(file, "      function: \"%s\"\n      signature: %u\n",
          n->function, n->signature) >= 0;
    if (ok && (n->kind == LDK_SCRIPT_NODE_VARIABLE_GET || n->kind == LDK_SCRIPT_NODE_VARIABLE_SET))
      ok = fprintf(file, "      variable: %u\n      variable_type: %u\n", n->variable_id, (u32)n->variable_type) >= 0;
    for (u32 p = 0; ok && p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
      if (n->literals[p][0])
        ok = fprintf(file, "      input_%u: ", p) >= 0 &&
            s_write_string(file, n->literals[p]) && fputc('\n', file) != EOF;
    if (ok && (n->kind == LDK_SCRIPT_NODE_FUNCTION || n->kind == LDK_SCRIPT_NODE_VARIABLE_SET) && n->string[0])
      ok = fputs("      input_string: ", file) != EOF &&
          s_write_string(file, n->string) && fputc('\n', file) != EOF;
    if (ok && (n->kind == LDK_SCRIPT_NODE_FUNCTION || n->kind == LDK_SCRIPT_NODE_VARIABLE_SET) && n->float_array[0])
      ok = fputs("      input_float_array: ", file) != EOF &&
          s_write_string(file, n->float_array) && fputc('\n', file) != EOF;
    if (ok && (n->kind == LDK_SCRIPT_NODE_FUNCTION || n->kind == LDK_SCRIPT_NODE_VARIABLE_SET) && n->quat_array[0])
      ok = fputs("      input_quat_array: ", file) != EOF &&
          s_write_string(file, n->quat_array) && fputc('\n', file) != EOF;
  }
  if (ok) ok = fputs("  links:\n", file) != EOF;
  for (u32 i = 0; ok && i < script->link_count; ++i)
  {
    const LDKScriptLink *l = &script->links[i];
    ok = fprintf(file, "    - id: %u\n      from_node: %u\n      from_pin: %u\n      to_node: %u\n      to_pin: %u\n",
        l->id, l->from_node, l->from_pin, l->to_node, l->to_pin) >= 0;
  }
  if (fclose(file) != 0) ok = false;
  return ok || s_error(result, "Cannot write script file.");
}
#endif

/* Pure data nodes are pulled on demand. Only explicitly executed native
 * functions publish stored outputs; reading those outputs never invokes them. */
typedef struct LDKScriptExecution
{
  const LDKScript *script;
  LDKScriptResult *result;
  LDKFunctionValue values[LDK_SCRIPT_NODE_CAPACITY][LDK_FUNCTION_OUTPUT_CAPACITY];
  LDKFunctionValue arguments[LDK_SCRIPT_NODE_CAPACITY][LDK_FUNCTION_PARAMETER_CAPACITY];
  bool executed[LDK_SCRIPT_NODE_CAPACITY];
  bool evaluated[LDK_SCRIPT_NODE_CAPACITY];
  bool loop_active[LDK_SCRIPT_NODE_CAPACITY];
  u32 *steps;
  LDKFunctionValue *variables;
} LDKScriptExecution;

static bool s_value(LDKScriptExecution *execution, u32 i, u32 pin, LDKFunctionValue *out);

static bool s_node_error(LDKScriptExecution *execution, const LDKScriptNode *node,
    const char *message)
{
  char error[256];
  snprintf(error, sizeof(error), "Node %u (%.127s): %s", node->id,
      node->kind == LDK_SCRIPT_NODE_FUNCTION ? node->function : s_kinds[node->kind], message);
  return s_error(execution->result, error);
}

static bool s_input(LDKScriptExecution *execution, const LDKScriptNode *node,
    u32 pin, LDKFunctionValue *out)
{
  const LDKScript *script = execution->script;
  for (u32 i = 0; i < script->link_count; ++i)
  {
    const LDKScriptLink *l = &script->links[i];
    if (l->to_node == node->id && l->to_pin == pin)
      return s_value(execution, s_index(script, l->from_node), l->from_pin, out);
  }
  u32 index = node->kind == LDK_SCRIPT_NODE_FUNCTION ?
      pin - LDK_SCRIPT_PIN_FUNCTION_ARGUMENT : pin == LDK_SCRIPT_PIN_FLOAT_B ? 1u : 0u;
  LDKFunctionType type;
  if (index >= LDK_FUNCTION_PARAMETER_CAPACITY || !s_literal_pin(node, index, &type) ||
      !ldk_script_literal_default(type))
    return s_node_error(execution, node, "unconnected function argument");
  const char *literal = type == LDK_FUNCTION_STRING ? node->string :
      type == LDK_FUNCTION_FLOAT_ARRAY ? node->float_array :
      type == LDK_FUNCTION_QUAT_ARRAY ? node->quat_array : node->literals[index];
  if (!ldk_script_literal_parse(type, literal, out))
    return s_node_error(execution, node, "invalid input literal");
  return true;
}

static bool s_invoke(LDKScriptExecution *execution, const LDKScriptNode *node,
    const LDKFunctionMeta *meta, LDKFunctionValue *out)
{
  LDKFunctionValue *args = execution->arguments[s_index(execution->script, node->id)];
  for (u32 i = 0; i < meta->parameter_count; ++i)
    if (!s_input(execution, node, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + i, &args[i]))
      return false;
  if (!ldk_function_invoke_outputs(meta, args, meta->parameter_count, out, LDK_FUNCTION_OUTPUT_CAPACITY))
    return s_node_error(execution, node, "native invocation failed");
  return true;
}

static bool s_operator_value(LDKScriptExecution *execution, const LDKScriptNode *node,
    const LDKScriptOperator *op, LDKFunctionValue *out)
{
  LDKFunctionValue a, b = {0};
  if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &a) ||
      (!op->unary && !s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_B, &b))) return false;
  *out = (LDKFunctionValue){.type = op->output};
  switch (node->kind)
  {
  case LDK_SCRIPT_NODE_SUBTRACT:
    out->f32 = a.f32 - b.f32; break;
  case LDK_SCRIPT_NODE_MULTIPLY:
    out->f32 = a.f32 * b.f32; break;
  case LDK_SCRIPT_NODE_DIVIDE:
    if (b.f32 == 0.0f) goto zero;
    out->f32 = a.f32 / b.f32; break;
  case LDK_SCRIPT_NODE_MODULO:
    if (b.f32 == 0.0f) goto zero;
    out->f32 = fmodf(a.f32, b.f32); break;
  case LDK_SCRIPT_NODE_NEGATE:
    out->f32 = -a.f32; break;
  case LDK_SCRIPT_NODE_I32_ADD:
    { int64_t value = (int64_t)a.int32 + (int64_t)b.int32;
      if (value < INT32_MIN || value > INT32_MAX) goto overflow;
      out->int32 = (i32)value; } break;
  case LDK_SCRIPT_NODE_I32_SUBTRACT:
    { int64_t value = (int64_t)a.int32 - (int64_t)b.int32;
      if (value < INT32_MIN || value > INT32_MAX) goto overflow;
      out->int32 = (i32)value; } break;
  case LDK_SCRIPT_NODE_I32_MULTIPLY:
    { int64_t value = (int64_t)a.int32 * (int64_t)b.int32;
      if (value < INT32_MIN || value > INT32_MAX) goto overflow;
      out->int32 = (i32)value; } break;
  case LDK_SCRIPT_NODE_I32_DIVIDE:
    if (!b.int32) goto zero;
    { int64_t value = (int64_t)a.int32 / (int64_t)b.int32;
      if (value < INT32_MIN || value > INT32_MAX) goto overflow;
      out->int32 = (i32)value; } break;
  case LDK_SCRIPT_NODE_I32_MODULO:
    if (!b.int32) goto zero;
    { int64_t value = (int64_t)a.int32 % (int64_t)b.int32;
      if (value < INT32_MIN || value > INT32_MAX) goto overflow;
      out->int32 = (i32)value; } break;
  case LDK_SCRIPT_NODE_U32_ADD:
    if (a.uint32 > UINT32_MAX - b.uint32) goto overflow;
    out->uint32 = a.uint32 + b.uint32; break;
  case LDK_SCRIPT_NODE_U32_SUBTRACT:
    if (a.uint32 < b.uint32) goto overflow;
    out->uint32 = a.uint32 - b.uint32; break;
  case LDK_SCRIPT_NODE_U32_MULTIPLY:
    if (b.uint32 && a.uint32 > UINT32_MAX / b.uint32) goto overflow;
    out->uint32 = a.uint32 * b.uint32; break;
  case LDK_SCRIPT_NODE_U32_DIVIDE:
    if (!b.uint32) goto zero;
    out->uint32 = a.uint32 / b.uint32; break;
  case LDK_SCRIPT_NODE_U32_MODULO:
    if (!b.uint32) goto zero;
    out->uint32 = a.uint32 % b.uint32; break;
  case LDK_SCRIPT_NODE_U64_ADD:
    if (a.uint64 > UINT64_MAX - b.uint64) goto overflow;
    out->uint64 = a.uint64 + b.uint64; break;
  case LDK_SCRIPT_NODE_U64_SUBTRACT:
    if (a.uint64 < b.uint64) goto overflow;
    out->uint64 = a.uint64 - b.uint64; break;
  case LDK_SCRIPT_NODE_U64_MULTIPLY:
    if (b.uint64 && a.uint64 > UINT64_MAX / b.uint64) goto overflow;
    out->uint64 = a.uint64 * b.uint64; break;
  case LDK_SCRIPT_NODE_U64_DIVIDE:
    if (!b.uint64) goto zero;
    out->uint64 = a.uint64 / b.uint64; break;
  case LDK_SCRIPT_NODE_U64_MODULO:
    if (!b.uint64) goto zero;
    out->uint64 = a.uint64 % b.uint64; break;
  case LDK_SCRIPT_NODE_FLOAT_EQUAL:
    out->boolean = a.f32 == b.f32; break;
  case LDK_SCRIPT_NODE_FLOAT_NOT_EQUAL:
    out->boolean = a.f32 != b.f32; break;
  case LDK_SCRIPT_NODE_FLOAT_LESS:
    out->boolean = a.f32 < b.f32; break;
  case LDK_SCRIPT_NODE_FLOAT_LESS_EQUAL:
    out->boolean = a.f32 <= b.f32; break;
  case LDK_SCRIPT_NODE_FLOAT_GREATER:
    out->boolean = a.f32 > b.f32; break;
  case LDK_SCRIPT_NODE_FLOAT_GREATER_EQUAL:
    out->boolean = a.f32 >= b.f32; break;
  case LDK_SCRIPT_NODE_I32_EQUAL:
    out->boolean = a.int32 == b.int32; break;
  case LDK_SCRIPT_NODE_I32_NOT_EQUAL:
    out->boolean = a.int32 != b.int32; break;
  case LDK_SCRIPT_NODE_I32_LESS:
    out->boolean = a.int32 < b.int32; break;
  case LDK_SCRIPT_NODE_I32_LESS_EQUAL:
    out->boolean = a.int32 <= b.int32; break;
  case LDK_SCRIPT_NODE_I32_GREATER:
    out->boolean = a.int32 > b.int32; break;
  case LDK_SCRIPT_NODE_I32_GREATER_EQUAL:
    out->boolean = a.int32 >= b.int32; break;
  case LDK_SCRIPT_NODE_U32_EQUAL:
    out->boolean = a.uint32 == b.uint32; break;
  case LDK_SCRIPT_NODE_U32_NOT_EQUAL:
    out->boolean = a.uint32 != b.uint32; break;
  case LDK_SCRIPT_NODE_U32_LESS:
    out->boolean = a.uint32 < b.uint32; break;
  case LDK_SCRIPT_NODE_U32_LESS_EQUAL:
    out->boolean = a.uint32 <= b.uint32; break;
  case LDK_SCRIPT_NODE_U32_GREATER:
    out->boolean = a.uint32 > b.uint32; break;
  case LDK_SCRIPT_NODE_U32_GREATER_EQUAL:
    out->boolean = a.uint32 >= b.uint32; break;
  case LDK_SCRIPT_NODE_U64_EQUAL:
    out->boolean = a.uint64 == b.uint64; break;
  case LDK_SCRIPT_NODE_U64_NOT_EQUAL:
    out->boolean = a.uint64 != b.uint64; break;
  case LDK_SCRIPT_NODE_U64_LESS:
    out->boolean = a.uint64 < b.uint64; break;
  case LDK_SCRIPT_NODE_U64_LESS_EQUAL:
    out->boolean = a.uint64 <= b.uint64; break;
  case LDK_SCRIPT_NODE_U64_GREATER:
    out->boolean = a.uint64 > b.uint64; break;
  case LDK_SCRIPT_NODE_U64_GREATER_EQUAL:
    out->boolean = a.uint64 >= b.uint64; break;
  case LDK_SCRIPT_NODE_AND:
    out->boolean = a.boolean && b.boolean; break;
  case LDK_SCRIPT_NODE_OR:
    out->boolean = a.boolean || b.boolean; break;
  case LDK_SCRIPT_NODE_XOR:
    out->boolean = a.boolean != b.boolean; break;
  case LDK_SCRIPT_NODE_BOOL_EQUAL:
    out->boolean = a.boolean == b.boolean; break;
  case LDK_SCRIPT_NODE_NOT:
    out->boolean = !a.boolean; break;
  case LDK_SCRIPT_NODE_ENTITY_EQUAL:
    out->boolean = a.entity.index == b.entity.index && a.entity.version == b.entity.version; break;
  case LDK_SCRIPT_NODE_I32_TO_FLOAT:
    out->f32 = (float)a.int32; break;
  case LDK_SCRIPT_NODE_U32_TO_FLOAT:
    out->f32 = (float)a.uint32; break;
  case LDK_SCRIPT_NODE_U64_TO_FLOAT:
    out->f32 = (float)a.uint64; break;
  default: return s_node_error(execution, node, "unknown operator");
  }
  if (out->type == LDK_FUNCTION_FLOAT && !isfinite(out->f32)) goto overflow;
  return true;
zero:
  return s_node_error(execution, node, "division by zero");
overflow:
  return s_node_error(execution, node, "arithmetic overflow or non-finite result");
}

static bool s_value(LDKScriptExecution *execution, u32 i, u32 pin, LDKFunctionValue *out)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  u32 slot = node->kind == LDK_SCRIPT_NODE_FUNCTION ? pin - LDK_SCRIPT_PIN_FUNCTION_RESULT : 0u;
  if (slot >= LDK_FUNCTION_OUTPUT_CAPACITY) return false;
  if (node->kind == LDK_SCRIPT_NODE_VARIABLE_GET)
  {
    *out = execution->variables[s_variable_index(execution->script, node->variable_id)];
    return true;
  }
  if (execution->evaluated[i])
  {
    *out = execution->values[i][slot];
    return true;
  }
  if (node->kind == LDK_SCRIPT_NODE_STRING)
  {
    *out = (LDKFunctionValue){.type = LDK_FUNCTION_STRING};
    memcpy(out->string, node->string, sizeof(out->string));
    return true;
  }
  if (node->kind == LDK_SCRIPT_NODE_FLOAT)
  {
    *out = (LDKFunctionValue){.type = LDK_FUNCTION_FLOAT, .f32 = node->value};
    return true;
  }
  if (node->kind == LDK_SCRIPT_NODE_ADD)
  {
    LDKFunctionValue a, b;
    if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &a) ||
        !s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_B, &b)) return false;
    *out = (LDKFunctionValue){.type = LDK_FUNCTION_FLOAT, .f32 = a.f32 + b.f32};
    if (!isfinite(out->f32)) return s_node_error(execution, node, "arithmetic overflow or non-finite result");
    execution->values[i][0] = *out;
    execution->evaluated[i] = true;
    return true;
  }
  const LDKScriptOperator *op = s_operator(node->kind);
  if (op)
  {
    if (!s_operator_value(execution, node, op, out)) return false;
    execution->values[i][0] = *out;
    execution->evaluated[i] = true;
    return true;
  }
  if (node->kind == LDK_SCRIPT_NODE_FOR_RANGE ||
      node->kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY ||
      node->kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT)
  {
    if (!execution->loop_active[i])
      return s_node_error(execution, node, "iterator output read outside its Body");
    *out = execution->values[i][0];
    return true;
  }
  const LDKFunctionMeta *meta = ldk_script_node_function(node);
  if (!meta) return s_node_error(execution, node, "not a data node");
  if (meta->pure)
  {
    if (!s_invoke(execution, node, meta, execution->values[i])) return false;
    *out = execution->values[i][slot];
    execution->evaluated[i] = true;
    return true;
  }
  if (!execution->executed[i])
    return s_node_error(execution, node, "output read before function execution");
  *out = execution->values[i][slot];
  return true;
}

#define S_SCRIPT_EXECUTION_BUDGET 100000u

static bool s_execute(LDKScriptExecution *execution, u32 i);

static bool s_follow(LDKScriptExecution *execution, u32 i, u32 pin)
{
  const LDKScript *script = execution->script;
  for (u32 j = 0; j < script->link_count; ++j)
    if (script->links[j].from_node == script->nodes[i].id && script->links[j].from_pin == pin &&
        !s_execute(execution, s_index(script, script->links[j].to_node))) return false;
  return true;
}

/* Results from a prior iteration must not satisfy a read on a branch that
 * did not run this time. Walk only execution edges, not data dependencies. */
static void s_clear_body_node(LDKScriptExecution *execution, u32 i, bool *visited)
{
  if (visited[i]) return;
  visited[i] = true;
  execution->executed[i] = false;
  const LDKScript *script = execution->script;
  for (u32 j = 0; j < script->link_count; ++j)
  {
    const LDKScriptLink *l = &script->links[j];
    LDKFunctionType type;
    if (l->from_node == script->nodes[i].id &&
        ldk_script_node_pin_type(&script->nodes[i], l->from_pin, true, &type) &&
        type == LDK_FUNCTION_VOID)
      s_clear_body_node(execution, s_index(script, l->to_node), visited);
  }
}

static void s_clear_body(LDKScriptExecution *execution, u32 i)
{
  bool visited[LDK_SCRIPT_NODE_CAPACITY] = {0};
  const LDKScript *script = execution->script;
  for (u32 j = 0; j < script->link_count; ++j)
    if (script->links[j].from_node == script->nodes[i].id &&
        script->links[j].from_pin == LDK_SCRIPT_PIN_EXEC_BODY)
      s_clear_body_node(execution, s_index(script, script->links[j].to_node), visited);
}

static bool s_step(LDKScriptExecution *execution, const LDKScriptNode *node)
{
  if (*execution->steps >= S_SCRIPT_EXECUTION_BUDGET)
    return s_node_error(execution, node, "execution budget exceeded");
  ++*execution->steps;
  return true;
}

static bool s_loop_body(LDKScriptExecution *execution, u32 i, LDKFunctionValue value)
{
  if (!s_step(execution, &execution->script->nodes[i])) return false;
  s_clear_body(execution, i);
  memset(execution->evaluated, 0, sizeof(execution->evaluated));
  execution->values[i][0] = value;
  execution->loop_active[i] = true;
  bool ok = s_follow(execution, i, LDK_SCRIPT_PIN_EXEC_BODY);
  execution->loop_active[i] = false;
  return ok;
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
    if (!s_entity_matches(registry, entity, filter, component.uint32)) continue;
    if (count == S_SCRIPT_EXECUTION_BUDGET)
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
    ok = s_loop_body(execution, i, (LDKFunctionValue){.type = LDK_FUNCTION_ENTITY, .entity = entities[j]});
  }
  free(entities);
  return ok;
}

static bool s_execute(LDKScriptExecution *execution, u32 i)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  if (!s_step(execution, node)) return false;
  memset(execution->evaluated, 0, sizeof(execution->evaluated));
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
    execution->variables[s_variable_index(execution->script, node->variable_id)] = value;
  }
  else if (node->kind == LDK_SCRIPT_NODE_BRANCH)
  {
    LDKFunctionValue condition;
    if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &condition)) return false;
    return s_follow(execution, i, condition.boolean ? LDK_SCRIPT_PIN_EXEC_OUT : LDK_SCRIPT_PIN_EXEC_FALSE);
  }
  else if (node->kind == LDK_SCRIPT_NODE_FOR_RANGE)
  {
    LDKFunctionValue first, end;
    if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &first) ||
        !s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_B, &end)) return false;
    s_clear_body(execution, i);
    for (i32 index = first.int32; index < end.int32; ++index)
      if (!s_loop_body(execution, i, (LDKFunctionValue){.type = LDK_FUNCTION_I32, .int32 = index})) return false;
    s_clear_body(execution, i);
  }
  else if (node->kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY || node->kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT)
  {
    s_clear_body(execution, i);
    if (!s_for_each_entity(execution, i)) return false;
    s_clear_body(execution, i);
  }
  else if (node->kind == LDK_SCRIPT_NODE_FUNCTION)
  {
    const LDKFunctionMeta *meta = ldk_script_node_function(node);
    if (!meta || meta->pure || !s_invoke(execution, node, meta, execution->values[i])) return false;
    execution->executed[i] = true;
  }
  return s_follow(execution, i, LDK_SCRIPT_PIN_EXEC_OUT);
}

bool ldk_script_scene_start(const LDKScript *script, LDKScriptResult *result)
{
  if (!ldk_script_validate(script, result)) return false;
  LDKFunctionValue variables[LDK_SCRIPT_VARIABLE_CAPACITY];
  for (u32 i = 0; i < script->variable_count; ++i)
    if (!s_variable_initial(&script->variables[i], &variables[i]))
      return s_error(result, "Invalid initial variable value.");
  u32 steps = 0;
  for (u32 i = 0; i < script->node_count; ++i)
    if (script->nodes[i].kind == LDK_SCRIPT_NODE_SCENE_START)
    {
      LDKScriptExecution *execution = calloc(1, sizeof(*execution));
      if (!execution) return s_error(result, "Cannot allocate script execution.");
      execution->script = script;
      execution->result = result;
      execution->steps = &steps;
      execution->variables = variables;
      bool ok = s_execute(execution, i);
      free(execution);
      if (!ok) return false;
    }
  return true;
}

bool ldk_script_current_scene_start(void)
{
  const LDKSceneProperties *properties = ldk_scene_properties_get();
  if (!properties || !properties->script.length) return true;
  LDKScript *script = malloc(sizeof(*script));
  LDKScriptResult result = {0};
  if (!script)
  {
    ldk_log_error("[Script] Cannot allocate scene script.\n");
    return false;
  }
  bool ok = ldk_script_load(properties->script.buf, script, &result) &&
      ldk_script_scene_start(script, &result);
  free(script);
  if (!ok)
  {
    ldk_log_error("[Script] '%s': %s\n", properties->script.buf, result.error);
    return false;
  }
  return true;
}
