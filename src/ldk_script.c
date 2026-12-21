/* Script graphs, pins, operators and native values. */
#include "ldk_script_internal.h"
#include <module/ldk_asset_source.h>
#include <math.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const ldki_script_kind_names[] = {
    "OnSceneStart", "Float", "Add", "Print", "Function", "String", "Subtract", "Multiply",
    "Divide", "Modulo", "Negate", "I32Add", "I32Subtract", "I32Multiply", "I32Divide",
    "I32Modulo", "U32Add", "U32Subtract", "U32Multiply", "U32Divide", "U32Modulo", "U64Add",
    "U64Subtract", "U64Multiply", "U64Divide", "U64Modulo", "FloatEqual", "FloatNotEqual",
    "FloatLess", "FloatLessEqual", "FloatGreater", "FloatGreaterEqual", "I32Equal",
    "I32NotEqual", "I32Less", "I32LessEqual", "I32Greater", "I32GreaterEqual", "U32Equal",
    "U32NotEqual", "U32Less", "U32LessEqual", "U32Greater", "U32GreaterEqual", "U64Equal",
    "U64NotEqual", "U64Less", "U64LessEqual", "U64Greater", "U64GreaterEqual", "And", "Or",
    "Xor", "BoolEqual", "Not", "EntityEqual", "I32ToFloat", "U32ToFloat", "U64ToFloat",
    "Branch", "ForRange", "ForEachEntity", "ForEachComponent", "GetVariable", "SetVariable", "OnEvent", "TriggerEvent",
    "ArrayCreate", "ArrayDestroy", "ArrayIsAlive", "ArrayCount", "ArrayClear", "ArrayAdd", "ArrayInsert", "ArrayRemove", "ArrayGet", "ArraySet", "ArrayForEach",
    "UIWindow", "UIHorizontal", "UIVertical", "UIPanel", "UIScrollview", "UIFont", "UITextColor", "UICombo", "Sequence",
    "FunctionEntry", "Return", "LocalCall",
};

typedef char LDKScriptNodeKindCoverage[
    sizeof(ldki_script_kind_names) / sizeof(ldki_script_kind_names[0]) == LDK_SCRIPT_NODE_COUNT ? 1 : -1];

bool ldki_script_error(LDKScriptResult *result, const char *message)
{
  if (result) snprintf(result->error, sizeof(result->error), "%s", message);
  return false;
}

u32 ldki_script_node_index(const LDKScript *script, u32 id)
{
  for (u32 i = 0; i < script->node_count; ++i)
    if (script->nodes[i].id == id) return i;
  return script->node_count;
}

const LDKFunctionMeta *ldk_script_node_function(const LDKScriptNode *node)
{
  if (!node || node->kind != LDK_SCRIPT_NODE_FUNCTION ||
      !memchr(node->function, 0, sizeof(node->function))) return NULL;
  const LDKFunctionMeta *meta = ldki_script_lookup(node->function);
  return meta && !meta->event && meta->signature == node->signature ? meta : NULL;
}

const LDKFunctionMeta *ldk_script_node_event(const LDKScriptNode *node)
{
  if (!node || (node->kind != LDK_SCRIPT_NODE_ON_EVENT &&
          node->kind != LDK_SCRIPT_NODE_TRIGGER_EVENT) ||
      !memchr(node->function, 0, sizeof(node->function))) return NULL;
  const LDKFunctionMeta *meta = ldki_script_lookup(node->function);
  return meta && meta->event && meta->signature == node->signature &&
      meta->parameter_count <= LDK_FUNCTION_PARAMETER_CAPACITY &&
      (node->kind != LDK_SCRIPT_NODE_TRIGGER_EVENT || ldk_event_metadata_can_emit(meta)) ? meta : NULL;
}

u32 ldk_script_variadic_pin(u32 index)
{
  return index < 2u ? LDK_SCRIPT_PIN_FLOAT_A + index :
      LDK_SCRIPT_PIN_EXTRA_ARGUMENT + index - 2u;
}

#define S_COLLECTION_ELEMENT_TYPES(X) \
  X(LDK_FIELD_FLOAT, f32) \
  X(LDK_FIELD_BOOL, boolean) \
  X(LDK_FIELD_I32, int32) \
  X(LDK_FIELD_U32, uint32) \
  X(LDK_FIELD_U64, uint64) \
  X(LDK_FIELD_ENTITY, entity) \
  X(LDK_FIELD_VEC2, vec2) \
  X(LDK_FIELD_VEC3, vec3) \
  X(LDK_FIELD_VEC4, vec4) \
  X(LDK_FIELD_QUAT, quat) \
  X(LDK_FIELD_QUATDUAL, quatdual) \
  X(LDK_FIELD_MAT2, mat2) \
  X(LDK_FIELD_MAT3, mat3) \
  X(LDK_FIELD_MAT4, mat4) \
  X(LDK_FIELD_STRING, string) \
  X(LDK_FIELD_ASSET_PREFAB, prefab) \
  X(LDK_FIELD_ASSET_FONT, font) \
  X(LDK_FIELD_ASSET_TEXTURE_ATLAS, atlas) \
  X(LDK_FIELD_ASSET_IMAGE, image) \
  X(LDK_FIELD_ASSET_AUDIO, audio) \
  X(LDK_FIELD_ASSET_KEYFRAME_ANIMATION, animation) \
  X(LDK_FIELD_ASSET_MESH, mesh) \
  X(LDK_FIELD_ASSET_MATERIAL, material) \
  X(LDK_FIELD_ASSET_SKYBOX, skybox)

static const LDKTypeRef s_collection_element_types[] = {
#define X(type, member) type,
  S_COLLECTION_ELEMENT_TYPES(X)
#undef X
};

bool ldk_script_node_is_collection(LDKScriptNodeKind kind)
{
  return kind >= LDK_SCRIPT_NODE_ARRAY_CREATE && kind <= LDK_SCRIPT_NODE_ARRAY_FOR_EACH;
}

u32 ldk_script_collection_element_type_count(void)
{
  return (u32)(sizeof(s_collection_element_types) / sizeof(s_collection_element_types[0]));
}

LDKTypeRef ldk_script_collection_element_type_get(u32 index)
{
  return index < ldk_script_collection_element_type_count() ?
      s_collection_element_types[index] : LDK_FIELD_VOID;
}

bool ldki_script_collection_type_valid(LDKTypeRef type)
{
  if (LDK_TYPE_KIND(type) != LDK_FIELD_COLLECTION) return false;
  for (u32 i = 0; i < ldk_script_collection_element_type_count(); ++i)
    if (type == LDK_TYPE_COLLECTION_OF(s_collection_element_types[i])) return true;
  return false;
}

/* Collection elements occupy only their concrete value size, not the entire
 * LDKFunctionValue union. The token is never a pointer or a serialized ID. */
size_t ldki_script_collection_stride(LDKTypeRef type)
{
  switch (LDK_TYPE_ELEMENT(type))
  {
#define X(type, member) case type: return sizeof(((LDKFunctionValue *)0)->member);
    S_COLLECTION_ELEMENT_TYPES(X)
#undef X
  default: return 0;
  }
}

void *ldki_script_collection_payload(LDKFunctionValue *value)
{
  switch (value->type)
  {
#define X(type, member) case type: return &value->member;
    S_COLLECTION_ELEMENT_TYPES(X)
#undef X
  default: return NULL;
  }
}

static const char *s_collection_pin_name(LDKScriptNodeKind kind, u32 pin, bool output)
{
  if (!output && pin == LDK_SCRIPT_PIN_EXEC_IN) return "Exec";
  if (output && pin == LDK_SCRIPT_PIN_EXEC_OUT)
    return kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH ? "Completed" : "Then";
  if (output)
  {
    if (kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH && pin == LDK_SCRIPT_PIN_EXEC_BODY) return "Body";
    if (pin == LDK_SCRIPT_PIN_ARRAY_AUX)
      return kind == LDK_SCRIPT_NODE_ARRAY_GET ? "Success" :
          kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH ? "Index" : NULL;
    if (pin != LDK_SCRIPT_PIN_FLOAT_OUT) return NULL;
    if (kind == LDK_SCRIPT_NODE_ARRAY_CREATE) return "Array";
    if (kind == LDK_SCRIPT_NODE_ARRAY_COUNT) return "Count";
    if (kind == LDK_SCRIPT_NODE_ARRAY_GET || kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH) return "Value";
    return kind == LDK_SCRIPT_NODE_ARRAY_IS_ALIVE ? "Alive" : "Success";
  }
  if (pin == LDK_SCRIPT_PIN_FLOAT_A && kind != LDK_SCRIPT_NODE_ARRAY_CREATE) return "Array";
  if (pin == LDK_SCRIPT_PIN_FLOAT_B)
  {
    if (kind == LDK_SCRIPT_NODE_ARRAY_ADD) return "Value";
    if (kind == LDK_SCRIPT_NODE_ARRAY_INSERT || kind == LDK_SCRIPT_NODE_ARRAY_REMOVE ||
        kind == LDK_SCRIPT_NODE_ARRAY_GET || kind == LDK_SCRIPT_NODE_ARRAY_SET) return "Index";
  }
  if (pin == LDK_SCRIPT_PIN_EXTRA_ARGUMENT &&
      (kind == LDK_SCRIPT_NODE_ARRAY_INSERT || kind == LDK_SCRIPT_NODE_ARRAY_SET)) return "Value";
  return NULL;
}

static bool s_collection_pin_type(const LDKScriptNode *node, u32 pin, bool output, LDKTypeRef *type)
{
  LDKScriptNodeKind kind = node->kind;
  if (!ldki_script_collection_type_valid(node->variable_type) || !s_collection_pin_name(kind, pin, output)) return false;
  LDKTypeRef element = LDK_TYPE_ELEMENT(node->variable_type);
  if (pin == LDK_SCRIPT_PIN_EXEC_IN || pin == LDK_SCRIPT_PIN_EXEC_OUT || pin == LDK_SCRIPT_PIN_EXEC_BODY)
    *type = LDK_FIELD_VOID;
  else if (output && pin == LDK_SCRIPT_PIN_ARRAY_AUX)
    *type = kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH ? LDK_FIELD_U32 : LDK_FIELD_BOOL;
  else if (output)
    *type = kind == LDK_SCRIPT_NODE_ARRAY_CREATE ? node->variable_type :
        kind == LDK_SCRIPT_NODE_ARRAY_COUNT ? LDK_FIELD_U32 :
        kind == LDK_SCRIPT_NODE_ARRAY_GET || kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH ? element : LDK_FIELD_BOOL;
  else if (pin == LDK_SCRIPT_PIN_FLOAT_A) *type = node->variable_type;
  else if (pin == LDK_SCRIPT_PIN_EXTRA_ARGUMENT || kind == LDK_SCRIPT_NODE_ARRAY_ADD) *type = element;
  else *type = LDK_FIELD_U32;
  return true;
}

bool ldk_script_node_is_ui(LDKScriptNodeKind kind)
{
  return kind >= LDK_SCRIPT_NODE_UI_WINDOW && kind <= LDK_SCRIPT_NODE_UI_COMBO;
}

/* Keep these inputs in the existing builtin literal slots. */
static const char *s_ui_pin_name(LDKScriptNodeKind kind, u32 pin, bool output)
{
  if (!output && pin == LDK_SCRIPT_PIN_EXEC_IN) return "Exec";
  if (output && pin == LDK_SCRIPT_PIN_EXEC_OUT)
    return kind == LDK_SCRIPT_NODE_UI_COMBO ? "Then" : "Completed";
  if (output && pin == LDK_SCRIPT_PIN_EXEC_BODY && kind != LDK_SCRIPT_NODE_UI_COMBO) return "Body";
  if (output && pin == LDK_SCRIPT_PIN_FLOAT_OUT)
  {
    if (kind == LDK_SCRIPT_NODE_UI_PANEL) return "Expanded";
    if (kind == LDK_SCRIPT_NODE_UI_SCROLLVIEW) return "Scroll";
    if (kind == LDK_SCRIPT_NODE_UI_COMBO) return "Selected Index";
  }
  if (output) return NULL;
  switch (kind)
  {
  case LDK_SCRIPT_NODE_UI_WINDOW:
    if (pin == LDK_SCRIPT_PIN_FLOAT_A) return "Title";
    if (pin == LDK_SCRIPT_PIN_FLOAT_B) return "Rect (x,y,w,h)";
    if (pin == LDK_SCRIPT_PIN_EXTRA_ARGUMENT) return "Title Bar";
    if (pin == LDK_SCRIPT_PIN_EXTRA_ARGUMENT + 1u) return "Transparent";
    break;
  case LDK_SCRIPT_NODE_UI_PANEL:
    if (pin == LDK_SCRIPT_PIN_FLOAT_A) return "Title";
    if (pin == LDK_SCRIPT_PIN_FLOAT_B) return "Expanded";
    break;
  case LDK_SCRIPT_NODE_UI_SCROLLVIEW:
    if (pin == LDK_SCRIPT_PIN_FLOAT_A) return "Scroll";
    if (pin == LDK_SCRIPT_PIN_FLOAT_B) return "Horizontal";
    break;
  case LDK_SCRIPT_NODE_UI_FONT:
    if (pin == LDK_SCRIPT_PIN_FLOAT_A) return "Font";
    if (pin == LDK_SCRIPT_PIN_FLOAT_B) return "Pixel Height";
    break;
  case LDK_SCRIPT_NODE_UI_TEXT_COLOR:
    if (pin == LDK_SCRIPT_PIN_FLOAT_A) return "Color";
    break;
  case LDK_SCRIPT_NODE_UI_COMBO:
    if (pin == LDK_SCRIPT_PIN_FLOAT_A) return "Items";
    if (pin == LDK_SCRIPT_PIN_FLOAT_B) return "Selected Index";
    break;
  default: break;
  }
  return NULL;
}

bool ldki_script_ui_pin_type(LDKScriptNodeKind kind, u32 pin, bool output,
    LDKTypeRef *type)
{
  if (!s_ui_pin_name(kind, pin, output)) return false;
  if (pin == LDK_SCRIPT_PIN_EXEC_IN || pin == LDK_SCRIPT_PIN_EXEC_OUT || pin == LDK_SCRIPT_PIN_EXEC_BODY)
    *type = LDK_FIELD_VOID;
  else if (output)
    *type = kind == LDK_SCRIPT_NODE_UI_PANEL ? LDK_FIELD_BOOL :
        kind == LDK_SCRIPT_NODE_UI_SCROLLVIEW ? LDK_FIELD_VEC2 : LDK_FIELD_U32;
  else switch (kind)
  {
  case LDK_SCRIPT_NODE_UI_WINDOW:
    *type = pin == LDK_SCRIPT_PIN_FLOAT_A ? LDK_FIELD_STRING :
        pin == LDK_SCRIPT_PIN_FLOAT_B ? LDK_FIELD_VEC4 : LDK_FIELD_BOOL; break;
  case LDK_SCRIPT_NODE_UI_PANEL:
    *type = pin == LDK_SCRIPT_PIN_FLOAT_A ? LDK_FIELD_STRING : LDK_FIELD_BOOL; break;
  case LDK_SCRIPT_NODE_UI_SCROLLVIEW:
    *type = pin == LDK_SCRIPT_PIN_FLOAT_A ? LDK_FIELD_VEC2 : LDK_FIELD_BOOL; break;
  case LDK_SCRIPT_NODE_UI_FONT:
    *type = pin == LDK_SCRIPT_PIN_FLOAT_A ? LDK_FIELD_ASSET_FONT : LDK_FIELD_FLOAT; break;
  case LDK_SCRIPT_NODE_UI_TEXT_COLOR: *type = LDK_FIELD_U32; break;
  case LDK_SCRIPT_NODE_UI_COMBO:
    *type = pin == LDK_SCRIPT_PIN_FLOAT_A ? LDK_TYPE_COLLECTION_OF(LDK_FIELD_STRING) : LDK_FIELD_U32; break;
  default: return false;
  }
  return true;
}

const char *ldk_script_builtin_name(LDKScriptNodeKind kind)
{
  const LDKScriptOperator *op = ldki_script_operator(kind);
  if (op) return op->name;
  switch (kind)
  {
  case LDK_SCRIPT_NODE_UI_WINDOW: return "UI Window";
  case LDK_SCRIPT_NODE_UI_HORIZONTAL: return "UI Horizontal";
  case LDK_SCRIPT_NODE_UI_VERTICAL: return "UI Vertical";
  case LDK_SCRIPT_NODE_UI_PANEL: return "UI Panel";
  case LDK_SCRIPT_NODE_UI_SCROLLVIEW: return "UI Scrollview";
  case LDK_SCRIPT_NODE_UI_FONT: return "UI Font";
  case LDK_SCRIPT_NODE_UI_TEXT_COLOR: return "UI Text Color";
  case LDK_SCRIPT_NODE_UI_COMBO: return "UI Combo Box";
  case LDK_SCRIPT_NODE_ARRAY_CREATE: return "Create Array";
  case LDK_SCRIPT_NODE_ARRAY_DESTROY: return "Destroy Array";
  case LDK_SCRIPT_NODE_ARRAY_IS_ALIVE: return "Is Array Alive";
  case LDK_SCRIPT_NODE_ARRAY_COUNT: return "Array Count";
  case LDK_SCRIPT_NODE_ARRAY_CLEAR: return "Clear Array";
  case LDK_SCRIPT_NODE_ARRAY_ADD: return "Array Add";
  case LDK_SCRIPT_NODE_ARRAY_INSERT: return "Array Insert";
  case LDK_SCRIPT_NODE_ARRAY_REMOVE: return "Array Remove";
  case LDK_SCRIPT_NODE_ARRAY_GET: return "Array Get";
  case LDK_SCRIPT_NODE_ARRAY_SET: return "Array Set";
  case LDK_SCRIPT_NODE_ARRAY_FOR_EACH: return "For Each Array";
  case LDK_SCRIPT_NODE_VARIABLE_GET: return "Get Variable";
  case LDK_SCRIPT_NODE_VARIABLE_SET: return "Set Variable";
  case LDK_SCRIPT_NODE_SEQUENCE: return "Sequence";
  case LDK_SCRIPT_NODE_BRANCH: return "Branch";
  case LDK_SCRIPT_NODE_FOR_RANGE: return "For Range";
  case LDK_SCRIPT_NODE_FOR_EACH_ENTITY: return "For Each Entity";
  case LDK_SCRIPT_NODE_FOR_EACH_COMPONENT: return "For Each Component";
  default: return NULL;
  }
}

const char *ldk_script_builtin_pin_name(LDKScriptNodeKind kind, u32 pin, bool output)
{
  if (kind == LDK_SCRIPT_NODE_SEQUENCE)
    return !output && pin == LDK_SCRIPT_PIN_EXEC_IN ? "Exec" : NULL;
  if (ldk_script_node_is_collection(kind)) return s_collection_pin_name(kind, pin, output);
  if (ldk_script_node_is_ui(kind)) return s_ui_pin_name(kind, pin, output);
  const LDKScriptOperator *op = ldki_script_operator(kind);
  if (op && op->name)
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

const LDKScriptFunction *ldk_script_function_find(
    const LDKScript *script, u32 id)
{
  if (script && id)
    for (u32 i = 0; i < script->function_count; ++i)
      if (script->functions[i].id == id) return &script->functions[i];
  return NULL;
}

bool ldk_script_local_node_configure(LDKScriptNode *node,
    const LDKScriptFunction *function)
{
  if (!node || !function || !function->id ||
      function->input_count > LDK_FUNCTION_PARAMETER_CAPACITY ||
      function->output_count > LDK_FUNCTION_OUTPUT_CAPACITY ||
      (node->kind == LDK_SCRIPT_NODE_LOCAL_CALL ?
          node->callee_id != function->id :
          (node->kind != LDK_SCRIPT_NODE_LOCAL_ENTRY &&
           node->kind != LDK_SCRIPT_NODE_LOCAL_RETURN) ||
          node->function_id != function->id)) return false;
  node->local_input_count = function->input_count;
  node->local_output_count = function->output_count;
  memset(node->local_inputs, 0, sizeof(node->local_inputs));
  memset(node->local_outputs, 0, sizeof(node->local_outputs));
  for (u32 i = 0; i < function->input_count; ++i)
    node->local_inputs[i] = function->inputs[i].type;
  for (u32 i = 0; i < function->output_count; ++i)
    node->local_outputs[i] = function->outputs[i].type;
  return true;
}

static bool s_root_pin_type(const LDKScriptNode *node, u32 pin,
    bool output, LDKTypeRef *type)
{
  if (!node || !type) return false;
  *type = LDK_FIELD_FLOAT;
  if (node->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY ||
      node->kind == LDK_SCRIPT_NODE_LOCAL_RETURN ||
      node->kind == LDK_SCRIPT_NODE_LOCAL_CALL)
  {
    bool entry = node->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY;
    bool ret = node->kind == LDK_SCRIPT_NODE_LOCAL_RETURN;
    if (pin == LDK_SCRIPT_PIN_EXEC_IN || pin == LDK_SCRIPT_PIN_EXEC_OUT)
    {
      *type = LDK_FIELD_VOID;
      return output ? !ret && pin == LDK_SCRIPT_PIN_EXEC_OUT :
          !entry && pin == LDK_SCRIPT_PIN_EXEC_IN;
    }
    u32 index = pin - (output ? LDK_SCRIPT_PIN_FUNCTION_RESULT :
        LDK_SCRIPT_PIN_FUNCTION_ARGUMENT);
    u32 count = output ? (entry ? node->local_input_count :
        node->local_output_count) : (ret ? node->local_output_count :
        node->local_input_count);
    if ((output && ret) || (!output && entry) ||
        index >= count || index >= ((output && !entry) || (!output && ret) ?
        LDK_FUNCTION_OUTPUT_CAPACITY : LDK_FUNCTION_PARAMETER_CAPACITY))
      return false;
    *type = (entry || (!output && !ret)) ? node->local_inputs[index] :
        node->local_outputs[index];
    return *type != LDK_FIELD_VOID;
  }
  if (node->kind == LDK_SCRIPT_NODE_SEQUENCE)
  {
    u32 count = node->sequence_count ? node->sequence_count : 2u;
    *type = LDK_FIELD_VOID;
    return output ? pin >= LDK_SCRIPT_PIN_SEQUENCE_FIRST &&
        pin - LDK_SCRIPT_PIN_SEQUENCE_FIRST < count && count <= LDK_SCRIPT_SEQUENCE_CAPACITY :
        pin == LDK_SCRIPT_PIN_EXEC_IN;
  }
  if (ldk_script_node_is_collection(node->kind)) return s_collection_pin_type(node, pin, output, type);
  if (ldk_script_node_is_ui(node->kind)) return ldki_script_ui_pin_type(node->kind, pin, output, type);
  const LDKScriptOperator *op = ldki_script_operator(node->kind);
  if (!output && pin >= LDK_SCRIPT_PIN_EXTRA_ARGUMENT)
  {
    u32 count = ldk_script_node_variadic_count(node);
    u32 index = pin - LDK_SCRIPT_PIN_EXTRA_ARGUMENT + 2u;
    if (!op || count < 2u || count > LDK_FUNCTION_PARAMETER_CAPACITY ||
        index >= count)
      return false;
    *type = op->input;
    return true;
  }
  if (op)
  {
    *type = output ? op->output : op->input;
    if (output)
      return pin == LDK_SCRIPT_PIN_FLOAT_OUT;
    return pin == LDK_SCRIPT_PIN_FLOAT_A ||
        (!op->unary && pin == LDK_SCRIPT_PIN_FLOAT_B);
  }
  if (ldk_script_builtin_name(node->kind))
  {
    if (!ldk_script_builtin_pin_name(node->kind, pin, output)) return false;
    if (pin == LDK_SCRIPT_PIN_EXEC_IN || pin == LDK_SCRIPT_PIN_EXEC_OUT ||
        pin == LDK_SCRIPT_PIN_EXEC_BODY || pin == LDK_SCRIPT_PIN_EXEC_FALSE)
      *type = LDK_FIELD_VOID;
    else if (node->kind == LDK_SCRIPT_NODE_VARIABLE_GET || node->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
      *type = node->variable_type;
    else if (node->kind == LDK_SCRIPT_NODE_BRANCH) *type = LDK_FIELD_BOOL;
    else if (node->kind == LDK_SCRIPT_NODE_FOR_RANGE) *type = LDK_FIELD_I32;
    else *type = output ? LDK_FIELD_ENTITY : LDK_FIELD_U32;
    return true;
  }
  switch (node->kind)
  {
  case LDK_SCRIPT_NODE_ON_EVENT:
  {
    const LDKFunctionMeta *event = ldk_script_node_event(node);
    if (!event || !output) return false;
    if (pin == LDK_SCRIPT_PIN_EXEC_OUT)
    {
      *type = LDK_FIELD_VOID;
      return true;
    }
    if (pin < LDK_SCRIPT_PIN_EVENT_ARGUMENT ||
        pin - LDK_SCRIPT_PIN_EVENT_ARGUMENT >= event->parameter_count) return false;
    *type = event->parameters[pin - LDK_SCRIPT_PIN_EVENT_ARGUMENT].type;
    return true;
  }
  case LDK_SCRIPT_NODE_TRIGGER_EVENT:
  {
    const LDKFunctionMeta *event = ldk_script_node_event(node);
    if (!event) return false;
    if (pin == LDK_SCRIPT_PIN_EXEC_IN || pin == LDK_SCRIPT_PIN_EXEC_OUT)
    {
      *type = LDK_FIELD_VOID;
      return output ? pin == LDK_SCRIPT_PIN_EXEC_OUT : pin == LDK_SCRIPT_PIN_EXEC_IN;
    }
    if (output && pin == LDK_SCRIPT_PIN_FUNCTION_RESULT)
    {
      *type = LDK_FIELD_BOOL;
      return true;
    }
    if (output || pin < LDK_SCRIPT_PIN_FUNCTION_ARGUMENT ||
        pin - LDK_SCRIPT_PIN_FUNCTION_ARGUMENT >= event->parameter_count) return false;
    *type = event->parameters[pin - LDK_SCRIPT_PIN_FUNCTION_ARGUMENT].type;
    return true;
  }
  case LDK_SCRIPT_NODE_SCENE_START:
    *type = LDK_FIELD_VOID;
    return output && pin == LDK_SCRIPT_PIN_EXEC_OUT;
  case LDK_SCRIPT_NODE_FLOAT:
    return output && pin == LDK_SCRIPT_PIN_FLOAT_OUT;
  case LDK_SCRIPT_NODE_STRING:
    *type = LDK_FIELD_STRING;
    return output && pin == LDK_SCRIPT_PIN_STRING_OUT;
  case LDK_SCRIPT_NODE_PRINT:
    if (pin == LDK_SCRIPT_PIN_EXEC_IN || pin == LDK_SCRIPT_PIN_EXEC_OUT)
    {
      *type = LDK_FIELD_VOID;
      return output ? pin == LDK_SCRIPT_PIN_EXEC_OUT : pin == LDK_SCRIPT_PIN_EXEC_IN;
    }
    return !output && pin == LDK_SCRIPT_PIN_FLOAT_A;
  case LDK_SCRIPT_NODE_FUNCTION:
  {
    const LDKFunctionMeta *meta = ldk_script_node_function(node);
    if (!meta) return false;
    if (pin == LDK_SCRIPT_PIN_EXEC_IN || pin == LDK_SCRIPT_PIN_EXEC_OUT)
    {
      *type = LDK_FIELD_VOID;
      return !meta->pure && (output ? pin == LDK_SCRIPT_PIN_EXEC_OUT : pin == LDK_SCRIPT_PIN_EXEC_IN);
    }
    if (output && pin == LDK_SCRIPT_PIN_FUNCTION_RESULT && meta->return_type != LDK_FIELD_VOID)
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

/* A single member schema shared by the graph editor and native compiler.
 * Offsets are relative to the native value, not to the graph or its pins. */
typedef struct LDKScriptMember
{
  const char *name;
  LDKTypeRef type;
  size_t offset, size;
} LDKScriptMember;

#define S_MEMBER(T, field, kind) {#field, kind, offsetof(T, field), sizeof(((T *)0)->field)}
#define S_COLUMN(T, n, V, kind) {"Column " #n, kind, offsetof(T, m) + (n) * sizeof(V), sizeof(V)}
LDK_STATIC_ASSERT(sizeof(Vec2) == 2u * sizeof(float), script_vec2_layout);
LDK_STATIC_ASSERT(sizeof(Vec3) == 3u * sizeof(float), script_vec3_layout);
LDK_STATIC_ASSERT(sizeof(Vec4) == 4u * sizeof(float), script_vec4_layout);
static const LDKScriptMember s_vec2_members[] = {
    S_MEMBER(Vec2, x, LDK_FIELD_FLOAT), S_MEMBER(Vec2, y, LDK_FIELD_FLOAT)};
static const LDKScriptMember s_vec3_members[] = {
    S_MEMBER(Vec3, x, LDK_FIELD_FLOAT), S_MEMBER(Vec3, y, LDK_FIELD_FLOAT), S_MEMBER(Vec3, z, LDK_FIELD_FLOAT)};
static const LDKScriptMember s_vec4_members[] = {
    S_MEMBER(Vec4, x, LDK_FIELD_FLOAT), S_MEMBER(Vec4, y, LDK_FIELD_FLOAT),
    S_MEMBER(Vec4, z, LDK_FIELD_FLOAT), S_MEMBER(Vec4, w, LDK_FIELD_FLOAT)};
static const LDKScriptMember s_quat_members[] = {
    S_MEMBER(Quat, x, LDK_FIELD_FLOAT), S_MEMBER(Quat, y, LDK_FIELD_FLOAT),
    S_MEMBER(Quat, z, LDK_FIELD_FLOAT), S_MEMBER(Quat, w, LDK_FIELD_FLOAT)};
static const LDKScriptMember s_quatdual_members[] = {
    S_MEMBER(QuatDual, real, LDK_FIELD_QUAT), S_MEMBER(QuatDual, dual, LDK_FIELD_QUAT)};
static const LDKScriptMember s_mat2_members[] = {
    S_COLUMN(Mat2, 0, Vec2, LDK_FIELD_VEC2), S_COLUMN(Mat2, 1, Vec2, LDK_FIELD_VEC2)};
static const LDKScriptMember s_mat3_members[] = {
    S_COLUMN(Mat3, 0, Vec3, LDK_FIELD_VEC3), S_COLUMN(Mat3, 1, Vec3, LDK_FIELD_VEC3), S_COLUMN(Mat3, 2, Vec3, LDK_FIELD_VEC3)};
static const LDKScriptMember s_mat4_members[] = {
    S_COLUMN(Mat4, 0, Vec4, LDK_FIELD_VEC4), S_COLUMN(Mat4, 1, Vec4, LDK_FIELD_VEC4),
    S_COLUMN(Mat4, 2, Vec4, LDK_FIELD_VEC4), S_COLUMN(Mat4, 3, Vec4, LDK_FIELD_VEC4)};
#undef S_MEMBER
#undef S_COLUMN

static const LDKScriptMember *s_members(LDKTypeRef type, u32 *count)
{
  *count = 0;
#define S_MEMBERS(kind, name) case kind: *count = sizeof(name) / sizeof(name[0]); return name
  switch (type)
  {
  S_MEMBERS(LDK_FIELD_VEC2, s_vec2_members);
  S_MEMBERS(LDK_FIELD_VEC3, s_vec3_members);
  S_MEMBERS(LDK_FIELD_VEC4, s_vec4_members);
  S_MEMBERS(LDK_FIELD_QUAT, s_quat_members);
  S_MEMBERS(LDK_FIELD_QUATDUAL, s_quatdual_members);
  S_MEMBERS(LDK_FIELD_MAT2, s_mat2_members);
  S_MEMBERS(LDK_FIELD_MAT3, s_mat3_members);
  S_MEMBERS(LDK_FIELD_MAT4, s_mat4_members);
  default: return NULL;
  }
#undef S_MEMBERS
}

u32 ldk_script_type_member_count(LDKTypeRef type)
{
  u32 count;
  s_members(type, &count);
  return count;
}

const char *ldk_script_type_member_name(LDKTypeRef type, u32 index)
{
  u32 count;
  const LDKScriptMember *members = s_members(type, &count);
  return index < count ? members[index].name : NULL;
}

/* Root IDs occupy the low byte. Each following nibble stores a one-based
 * member index; zero terminates the path. Current native schemas have depth 2. */
u32 ldk_script_pin_root(u32 pin) { return pin & 0xFFu; }

u32 ldk_script_pin_child(u32 pin, u32 index)
{
  if (!pin || ldk_script_pin_root(pin) >= LDK_SCRIPT_SPLIT_PIN_CAPACITY ||
      index >= 4u || pin >> 12u) return 0;
  return pin | ((index + 1u) << (pin >> 8u ? 12u : 8u));
}

static bool s_member_path(LDKTypeRef root, u32 pin, LDKTypeRef *type, size_t *offset, size_t *size)
{
  if (!ldk_script_pin_root(pin) || pin >> 16u || ((pin >> 12u) && !(pin & 0xF00u))) return false;
  *type = root;
  *offset = *size = 0;
  for (u32 path = pin >> 8u; path; path >>= 4u)
  {
    u32 count, index = path & 15u;
    const LDKScriptMember *members = s_members(*type, &count);
    if (!index || index > count) return false;
    const LDKScriptMember *member = &members[index - 1u];
    *type = member->type;
    *offset += member->offset;
    *size = member->size;
  }
  return true;
}

bool ldk_script_node_pin_type(const LDKScriptNode *node, u32 pin, bool output, LDKTypeRef *type)
{
  LDKTypeRef root;
  size_t offset, size;
  return type && s_root_pin_type(node, ldk_script_pin_root(pin), output, &root) &&
      s_member_path(root, pin, type, &offset, &size);
}

bool ldk_script_node_pin_expanded(const LDKScriptNode *node, u32 pin)
{
  u32 root = ldk_script_pin_root(pin), child = pin >> 8u;
  return node && root < LDK_SCRIPT_SPLIT_PIN_CAPACITY && child <= 4u &&
      (node->split_pins[root] & (1u << child)) != 0;
}

bool ldk_script_node_pin_visible(const LDKScriptNode *node, u32 pin, bool output)
{
  LDKTypeRef type;
  if (!ldk_script_node_pin_type(node, pin, output, &type)) return false;
  if (pin >> 8u && !ldk_script_node_pin_expanded(node, ldk_script_pin_root(pin))) return false;
  return !(pin >> 12u) || ldk_script_node_pin_expanded(node, pin & 0xFFFu);
}

u32 ldk_script_node_input_index(const LDKScriptNode *node, u32 pin)
{
  if (!node)
    return UINT32_MAX;
  u32 root = ldk_script_pin_root(pin);
  if (node->kind == LDK_SCRIPT_NODE_FUNCTION ||
      node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT ||
      node->kind == LDK_SCRIPT_NODE_LOCAL_CALL ||
      node->kind == LDK_SCRIPT_NODE_LOCAL_RETURN)
  {
    u32 index = root - LDK_SCRIPT_PIN_FUNCTION_ARGUMENT;
    return index < LDK_FUNCTION_PARAMETER_CAPACITY ? index : UINT32_MAX;
  }
  if (root == LDK_SCRIPT_PIN_FLOAT_A || root == LDK_SCRIPT_PIN_FLOAT_B)
    return root - LDK_SCRIPT_PIN_FLOAT_A;
  if (root >= LDK_SCRIPT_PIN_EXTRA_ARGUMENT &&
      root < LDK_SCRIPT_PIN_EXTRA_ARGUMENT + LDK_FUNCTION_PARAMETER_CAPACITY - 2u)
    return root - LDK_SCRIPT_PIN_EXTRA_ARGUMENT + 2u;
  return UINT32_MAX;
}

bool ldk_script_node_pin_expand(LDKScriptNode *node, u32 pin, bool output, bool expand)
{
  LDKTypeRef type;
  u32 root = ldk_script_pin_root(pin), child = pin >> 8u;
  if (!node || root >= LDK_SCRIPT_SPLIT_PIN_CAPACITY || child > 4u ||
      !ldk_script_node_pin_visible(node, pin, output) || !ldk_script_node_pin_type(node, pin, output, &type) ||
      !ldk_script_type_member_count(type)) return false;
  if (!output)
  {
    LDKTypeRef root_type;
    u32 index = ldk_script_node_input_index(node, root);
    if (index >= LDK_FUNCTION_PARAMETER_CAPACITY || !s_root_pin_type(node, root, false, &root_type)) return false;
    /* Previously link-only types need a root literal so Recombine retains the
     * value assembled from defaults, even if the user made no inline edits. */
    if (!node->literals[index][0] && (root_type == LDK_FIELD_MAT2 || root_type == LDK_FIELD_MAT3 ||
        root_type == LDK_FIELD_MAT4 || root_type == LDK_FIELD_QUATDUAL))
      snprintf(node->literals[index], sizeof(node->literals[index]), "%s", ldk_script_literal_default(root_type));
  }
  if (expand) node->split_pins[root] |= (u8)(1u << child);
  else if (!child) node->split_pins[root] = 0;
  else node->split_pins[root] &= (u8)~(1u << child);
  return true;
}

bool ldk_script_pin_value_get(const LDKFunctionValue *root, u32 pin, LDKFunctionValue *out)
{
  LDKTypeRef type;
  size_t offset, size;
  if (!root || !out || !s_member_path(root->type, pin, &type, &offset, &size)) return false;
  if (!size) { *out = *root; return true; }
  LDKFunctionValue value = {.type = type};
  memcpy((char *)&value + offsetof(LDKFunctionValue, f32),
      (const char *)root + offsetof(LDKFunctionValue, f32) + offset, size);
  *out = value;
  return true;
}

bool ldk_script_pin_value_set(LDKFunctionValue *root, u32 pin, const LDKFunctionValue *value)
{
  LDKTypeRef type;
  size_t offset, size;
  if (!root || !value || !s_member_path(root->type, pin, &type, &offset, &size) || type != value->type) return false;
  if (!size) { *root = *value; return true; }
  memmove((char *)root + offsetof(LDKFunctionValue, f32) + offset,
      (const char *)value + offsetof(LDKFunctionValue, f32), size);
  return true;
}

bool ldki_script_split_pins_valid(const LDKScriptNode *node)
{
  for (u32 root = 0; root < LDK_SCRIPT_SPLIT_PIN_CAPACITY; ++root)
  {
    u32 mask = node->split_pins[root];
    if (!mask) continue;
    if (!(mask & 1u) || (mask & ~31u)) return false;
    LDKTypeRef type;
    bool output = !s_root_pin_type(node, root, false, &type);
    if (!ldk_script_node_pin_type(node, root, output, &type) || !ldk_script_type_member_count(type)) return false;
    for (u32 i = 0; i < 4u; ++i)
      if ((mask & (2u << i)) && (!ldk_script_node_pin_type(node, ldk_script_pin_child(root, i), output, &type) ||
          !ldk_script_type_member_count(type))) return false;
  }
  return true;
}

/* Native temporary storage supports a subset of reflected types. This is
 * a capability list, not a separate type identity or an enum. */
static const LDKTypeRef s_variable_types[] = {
    LDK_FIELD_FLOAT,
    LDK_FIELD_BOOL,
    LDK_FIELD_U32,
    LDK_FIELD_ENTITY,
    LDK_FIELD_VEC3,
    LDK_FIELD_ASSET_PREFAB,
    LDK_FIELD_STRING,
    LDK_FIELD_I32,
    LDK_FIELD_VEC2,
    LDK_FIELD_VEC4,
    LDK_FIELD_QUAT,
    LDK_FIELD_QUATDUAL,
    LDK_FIELD_MAT2,
    LDK_FIELD_MAT3,
    LDK_FIELD_MAT4,
    LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT),
    LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT),
    LDK_FIELD_U64,
    LDK_FIELD_ASSET_FONT,
    LDK_FIELD_ASSET_TEXTURE_ATLAS,
    LDK_FIELD_ASSET_IMAGE,
    LDK_FIELD_ASSET_AUDIO,
    LDK_FIELD_ASSET_KEYFRAME_ANIMATION,
    LDK_FIELD_ASSET_MESH,
    LDK_FIELD_ASSET_MATERIAL,
    LDK_FIELD_ASSET_SKYBOX,
#define X(T, kind, member, array) LDK_TYPE_ARRAY_OF(kind),
    LDK_FUNCTION_EXTRA_ARRAY_TYPES(X)
#undef X
};

bool ldk_script_type_is_asset(LDKTypeRef type)
{
  switch (type)
  {
  case LDK_FIELD_ASSET_PREFAB:
  case LDK_FIELD_ASSET_FONT:
  case LDK_FIELD_ASSET_TEXTURE_ATLAS:
  case LDK_FIELD_ASSET_IMAGE:
  case LDK_FIELD_ASSET_AUDIO:
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION:
  case LDK_FIELD_ASSET_MESH:
  case LDK_FIELD_ASSET_MATERIAL:
  case LDK_FIELD_ASSET_SKYBOX:
    return true;
  default: return false;
  }
}

u32 ldk_script_variable_type_count(void)
{
  return (u32)(sizeof(s_variable_types) / sizeof(s_variable_types[0])) +
      ldk_script_collection_element_type_count();
}

LDKTypeRef ldk_script_variable_type_get(u32 index)
{
  u32 count = (u32)(sizeof(s_variable_types) / sizeof(s_variable_types[0]));
  if (index < count) return s_variable_types[index];
  LDKTypeRef element = ldk_script_collection_element_type_get(index - count);
  return element == LDK_FIELD_VOID ? LDK_FIELD_VOID : LDK_TYPE_COLLECTION_OF(element);
}

bool ldki_script_variable_type_supported(LDKTypeRef type)
{
  for (u32 i = 0; i < ldk_script_variable_type_count(); ++i)
    if (type == ldk_script_variable_type_get(i)) return true;
  return false;
}

const char *ldk_script_literal_default(LDKTypeRef type)
{
  switch (type)
  {
  case LDK_FIELD_FLOAT: return "0.0";
  case LDK_FIELD_I32: case LDK_FIELD_U32: case LDK_FIELD_U64: return "0";
  case LDK_FIELD_BOOL: return "false";
  case LDK_FIELD_VEC2: return "0, 0";
  case LDK_FIELD_VEC3: return "0, 0, 0";
  case LDK_FIELD_VEC4: return "0, 0, 0, 0";
  case LDK_FIELD_QUAT: return "0, 0, 0, 1";
  case LDK_FIELD_QUATDUAL: return "0, 0, 0, 1, 0, 0, 0, 0";
  case LDK_FIELD_MAT2: return "1, 0, 0, 1";
  case LDK_FIELD_MAT3: return "1, 0, 0, 0, 1, 0, 0, 0, 1";
  case LDK_FIELD_MAT4: return "1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1";
  case LDK_FIELD_STRING: return "";
#define X(T, kind, member, array) \
  case LDK_TYPE_ARRAY_OF(kind): return ldk_script_literal_default(kind);
    LDK_FUNCTION_EXTRA_ARRAY_TYPES(X)
#undef X
  case LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT): return "1";
  case LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT): return "0, 0, 0, 1";
  default: return NULL;
  }
}

bool ldk_script_literal_parse(LDKTypeRef type, const char *text,
    LDKFunctionValue *out)
{
  if (!text || !out) return false;
  const char *fallback = ldk_script_literal_default(type);
  if (!fallback) return false;
  if (!*text && type != LDK_FIELD_STRING) text = fallback;
  LDKFunctionValue value = {.type = type};
  char *end;
  if (type == LDK_FIELD_STRING)
  {
    value.string = text;
  }
  else if (LDK_TYPE_KIND(type) == LDK_FIELD_ARRAY)
  {
    LDKFieldType element = LDK_TYPE_ELEMENT(type);
    char separator = ldk_script_type_member_count(element) ? ';' : ',';
    for (u32 index = 0; ; ++index)
    {
      if (index >= LDK_FUNCTION_ARRAY_CAPACITY)
        return false;
      const char *next = strchr(text, separator);
      const char *last = next ? next : text + strlen(text);
      while (text < last && isspace((unsigned char)*text))
        ++text;
      while (last > text && isspace((unsigned char)last[-1]))
        --last;
      size_t length = (size_t)(last - text);
      char item[LDK_FUNCTION_STRING_CAPACITY];
      if (!length || length >= sizeof(item))
        return false;
      memcpy(item, text, length);
      item[length] = 0;
      LDKFunctionValue parsed;
      if (!ldk_script_literal_parse(element, item, &parsed))
        return false;
      switch (element)
      {
#define X(T, kind, member, array) \
      case kind: \
        value.array.values[index] = parsed.member; \
        value.array.count = index + 1u; \
        break;
        LDK_FUNCTION_ARRAY_TYPES(X)
#undef X
      default:
        return false;
      }
      if (!next)
        break;
      text = next + 1;
    }
  }
  else if (type == LDK_FIELD_BOOL)
  {
    if (!strcmp(text, "true")) value.boolean = true;
    else if (strcmp(text, "false")) return false;
  }
  else if (type == LDK_FIELD_I32 || type == LDK_FIELD_U32 ||
      type == LDK_FIELD_U64)
  {
    errno = 0;
    if (type == LDK_FIELD_I32)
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
      if (type == LDK_FIELD_U32)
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
    float v[16] = {0};
    u32 count = type == LDK_FIELD_MAT2 ? 4u : type == LDK_FIELD_MAT3 ? 9u :
        type == LDK_FIELD_MAT4 ? 16u : type == LDK_FIELD_QUATDUAL ? 8u :
        type == LDK_FIELD_FLOAT ? 1u : type == LDK_FIELD_VEC2 ? 2u :
        type == LDK_FIELD_VEC3 ? 3u : 4u;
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
    case LDK_FIELD_FLOAT: value.f32 = v[0]; break;
    case LDK_FIELD_VEC2: value.vec2 = (Vec2){v[0], v[1]}; break;
    case LDK_FIELD_VEC3: value.vec3 = (Vec3){v[0], v[1], v[2]}; break;
    case LDK_FIELD_VEC4: value.vec4 = (Vec4){v[0], v[1], v[2], v[3]}; break;
    case LDK_FIELD_QUAT: value.quat = (Quat){v[0], v[1], v[2], v[3]}; break;
    case LDK_FIELD_QUATDUAL: value.quatdual = (QuatDual){{v[0], v[1], v[2], v[3]}, {v[4], v[5], v[6], v[7]}}; break;
    case LDK_FIELD_MAT2: memcpy(value.mat2.m, v, sizeof(value.mat2.m)); break;
    case LDK_FIELD_MAT3: memcpy(value.mat3.m, v, sizeof(value.mat3.m)); break;
    case LDK_FIELD_MAT4: memcpy(value.mat4.m, v, sizeof(value.mat4.m)); break;
    default: return false;
    }
  }
  *out = value;
  return true;
}

bool ldk_script_node_input_type(const LDKScriptNode *node, u32 index,
    LDKTypeRef *type)
{
  if (!node || !type || index >= LDK_FUNCTION_PARAMETER_CAPACITY)
    return false;
  u32 pin = node->kind == LDK_SCRIPT_NODE_FUNCTION ||
      node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT ||
      node->kind == LDK_SCRIPT_NODE_LOCAL_CALL ||
      node->kind == LDK_SCRIPT_NODE_LOCAL_RETURN ?
      LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + index : ldk_script_variadic_pin(index);
  return ldk_script_node_pin_type(node, pin, false, type);
}

u32 ldki_script_variable_index(const LDKScript *script, u32 id)
{
  for (u32 i = 0; i < script->variable_count; ++i)
    if (script->variables[i].id == id) return i;
  return script->variable_count;
}

bool ldki_script_reference_type(LDKTypeRef type)
{
  return type == LDK_FIELD_ENTITY || ldk_script_type_is_asset(type);
}

bool ldki_script_reference_initial(LDKTypeRef type, const char *reference,
    LDKFunctionValue *out)
{
  if (type == LDK_FIELD_ENTITY)
  {
    if (strlen(reference) >= LDK_ENTITY_NAME_MAX_LEN) return false;
    *out = (LDKFunctionValue){.type = type, .entity = x_handle_null()};
    return true;
  }
  LDKAssetPath path;
  if (reference[0] && !ldk_asset_path_set(&path, reference)) return false;
  *out = (LDKFunctionValue){.type = type};
  switch (type)
  {
  case LDK_FIELD_ASSET_PREFAB: out->prefab.h = x_handle_null(); return true;
  case LDK_FIELD_ASSET_FONT: out->font.h = x_handle_null(); return true;
  case LDK_FIELD_ASSET_TEXTURE_ATLAS: out->atlas.h = x_handle_null(); return true;
  case LDK_FIELD_ASSET_IMAGE: out->image.h = x_handle_null(); return true;
  case LDK_FIELD_ASSET_AUDIO: out->audio.h = x_handle_null(); return true;
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION: out->animation.h = x_handle_null(); return true;
  case LDK_FIELD_ASSET_MESH: out->mesh.h = x_handle_null(); return true;
  case LDK_FIELD_ASSET_MATERIAL: out->material.h = x_handle_null(); return true;
  case LDK_FIELD_ASSET_SKYBOX: out->skybox.h = x_handle_null(); return true;
  default: return false;
  }
}

bool ldki_script_variable_initial(const LDKScriptVariable *variable,
    LDKFunctionValue *out)
{
  if (!memchr(variable->initial, 0, sizeof(variable->initial))) return false;
  /* Entity variables are declarations; only a scene can supply a reference. */
  if (variable->type == LDK_FIELD_ENTITY)
  {
    if (variable->initial[0]) return false;
    *out = (LDKFunctionValue){.type = LDK_FIELD_ENTITY, .entity = x_handle_null()};
    return true;
  }
  if (ldk_script_literal_default(variable->type))
    return ldk_script_literal_parse(variable->type, variable->initial, out);
  if (ldki_script_reference_type(variable->type))
    return ldki_script_reference_initial(variable->type, variable->initial, out);
  if (variable->initial[0]) return false;
  *out = (LDKFunctionValue){.type = variable->type};
  if (ldki_script_collection_type_valid(variable->type)) return true; /* Null token. */
  switch (variable->type)
  {
  case LDK_FIELD_MAT2: out->mat2 = mat2_identity(); return true;
  case LDK_FIELD_MAT3: out->mat3 = mat3_identity(); return true;
  case LDK_FIELD_MAT4: out->mat4 = mat4_identity(); return true;
  case LDK_FIELD_QUATDUAL: out->quatdual = quatdual_id(); return true;
  default: return false;
  }
}

bool ldki_script_graph_storage_valid(const LDKScript *script)
{
  return script && script->node_count <= script->node_capacity &&
      script->link_count <= script->link_capacity &&
      script->variable_count <= script->variable_capacity &&
      script->group_count <= script->group_capacity &&
      script->function_count <= script->function_capacity &&
      (!script->function_capacity || script->functions) &&
      (!script->group_capacity || script->groups) &&
      (!script->node_capacity || script->nodes) &&
      (!script->link_capacity || script->links) &&
      (!script->variable_capacity || script->variables);
}

void *ldki_script_reserve_array(void *data, u32 *capacity,
    u32 count, size_t stride)
{
  if (count <= *capacity) return data;
  if ((size_t)count > SIZE_MAX / stride) return NULL;
  void *grown = realloc(data, (size_t)count * stride);
  if (!grown) return NULL;
  memset((char *)grown + (size_t)*capacity * stride, 0,
      (size_t)(count - *capacity) * stride);
  *capacity = count;
  return grown;
}

bool ldk_script_reserve(LDKScript *script, u32 nodes, u32 links, u32 variables)
{
  if (!ldki_script_graph_storage_valid(script)) return false;
  if (nodes > script->node_capacity)
  {
    LDKScriptNode *data = ldki_script_reserve_array(script->nodes, &script->node_capacity,
        nodes, sizeof(*data));
    if (!data) return false;
    script->nodes = data;
  }
  if (links > script->link_capacity)
  {
    LDKScriptLink *data = ldki_script_reserve_array(script->links, &script->link_capacity,
        links, sizeof(*data));
    if (!data) return false;
    script->links = data;
  }
  if (variables > script->variable_capacity)
  {
    LDKScriptVariable *data = ldki_script_reserve_array(script->variables, &script->variable_capacity,
        variables, sizeof(*data));
    if (!data) return false;
    script->variables = data;
  }
  return true;
}

bool ldk_script_reserve_groups(LDKScript *script, u32 groups)
{
  if (!ldki_script_graph_storage_valid(script)) return false;
  if (groups <= script->group_capacity) return true;
  LDKScriptGroup *data = ldki_script_reserve_array(script->groups, &script->group_capacity,
      groups, sizeof(*data));
  if (!data) return false;
  script->groups = data;
  return true;
}

bool ldk_script_reserve_functions(LDKScript *script, u32 functions)
{
  if (!ldki_script_graph_storage_valid(script)) return false;
  if (functions <= script->function_capacity) return true;
  LDKScriptFunction *data = ldki_script_reserve_array(script->functions,
      &script->function_capacity, functions, sizeof(*data));
  if (!data) return false;
  script->functions = data;
  return true;
}

void ldk_script_clear(LDKScript *script)
{
  if (!script) return;
  free(script->nodes);
  free(script->links);
  free(script->variables);
  free(script->groups);
  free(script->functions);
  *script = (LDKScript){0};
}

bool ldk_script_copy(LDKScript *out, const LDKScript *script)
{
  if (!out || !ldki_script_graph_storage_valid(script)) return false;
  if (out == script) return true;
  LDKScript copy = {0};
  if (!ldk_script_reserve(&copy, script->node_count, script->link_count,
          script->variable_count) || !ldk_script_reserve_groups(&copy, script->group_count) ||
      !ldk_script_reserve_functions(&copy, script->function_count))
  {
    ldk_script_clear(&copy);
    return false;
  }
  copy.node_count = script->node_count;
  copy.link_count = script->link_count;
  copy.variable_count = script->variable_count;
  copy.group_count = script->group_count;
  copy.function_count = script->function_count;
  if (copy.function_count) memcpy(copy.functions, script->functions,
      (size_t)copy.function_count * sizeof(*copy.functions));
  copy.editor_next_id = script->editor_next_id;
  if (copy.group_count) memcpy(copy.groups, script->groups, (size_t)copy.group_count * sizeof(*copy.groups));
  if (copy.node_count) memcpy(copy.nodes, script->nodes, (size_t)copy.node_count * sizeof(*copy.nodes));
  if (copy.link_count) memcpy(copy.links, script->links, (size_t)copy.link_count * sizeof(*copy.links));
  if (copy.variable_count) memcpy(copy.variables, script->variables, (size_t)copy.variable_count * sizeof(*copy.variables));
  ldk_script_clear(out);
  *out = copy;
  return true;
}

const char *ldk_script_function_input_default(const LDKFunctionMeta *meta, u32 index)
{
  if (!meta || index >= meta->parameter_count || !meta->category ||
      strcmp(meta->category, "Spatial") || strncmp(meta->name, "ldk_script_", 11))
    return NULL;
  const char *name = meta->parameters[index].name;
  if (!strcmp(name, "ignore_entity")) return "";
  if (!strcmp(name, "layer_mask")) return "65535";
  if (!strcmp(name, "max_distance")) return "1000";
  if (!strcmp(name, "radius")) return "0.5";
  if (!strcmp(name, "half_extents")) return "0.5, 0.5, 0.5";
  if (!strcmp(name, "direction")) return "0, 0, -1";
  return NULL;
}
