#include <ldk_script.h>
#include "ldk_value_serialization.h"
#include "ldk_engine_internal.h"
#include <ldk.h>
#include <ldk_scene.h>
#include <component/ldk_particle_emitter.h>
#include <component/ldk_camera.h>
#include <component/ldk_line.h>
#include <component/ldk_trail.h>
#include <ldk_raycast.h>
#include <ldk_spatial_query.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_instanced_mesh_source.h>
#include <ldk_mesh_asset.h>
#include <ldk_image.h>
#include <component/ldk_terrain_component.h>
#include <ldk_debug_draw.h>
#include <module/ldk_audio.h>
#include <module/ldk_renderer.h>
#include <module/ldk_ui.h>
#include <ldk_ttf.h>
#include <ldk_material_asset.h>
#include <ldk_skybox_asset.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scene_manager.h>
#include <module/ldk_scenegraph.h>
#include <component/ldk_transform.h>
#include <module/ldk_eventqueue.h>
#include <module/ldk_asset_source.h>
#include <stdx/stdx_tml.h>
#include <stdx/stdx_array.h>
#include <stdx/stdx_string.h>
#include <inttypes.h>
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
    "Branch", "ForRange", "ForEachEntity", "ForEachComponent", "GetVariable", "SetVariable", "OnEvent", "TriggerEvent",
    "ArrayCreate", "ArrayDestroy", "ArrayIsAlive", "ArrayCount", "ArrayClear", "ArrayAdd", "ArrayInsert", "ArrayRemove", "ArrayGet", "ArraySet", "ArrayForEach",
    "UIWindow", "UIHorizontal", "UIVertical", "UIPanel", "UIScrollview", "UIFont", "UITextColor", "UICombo", "Sequence",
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
  const LDKFunctionMeta *meta = ldk_script_callable_find(node->function);
  return meta && !meta->event && meta->signature == node->signature ? meta : NULL;
}

const LDKFunctionMeta *ldk_script_node_event(const LDKScriptNode *node)
{
  if (!node || (node->kind != LDK_SCRIPT_NODE_ON_EVENT &&
          node->kind != LDK_SCRIPT_NODE_TRIGGER_EVENT) ||
      !memchr(node->function, 0, sizeof(node->function))) return NULL;
  const LDKFunctionMeta *meta = ldk_event_metadata_find(node->function);
  return meta && meta->signature == node->signature &&
      meta->parameter_count <= LDK_FUNCTION_PARAMETER_CAPACITY &&
      (node->kind != LDK_SCRIPT_NODE_TRIGGER_EVENT || ldk_event_metadata_can_emit(meta)) ? meta : NULL;
}

typedef struct LDKScriptOperator
{
  const char *name;
  LDKTypeRef input, output;
  bool unary;
} LDKScriptOperator;

static const LDKScriptOperator s_operators[] = {
    {"Subtract (-)", LDK_FIELD_FLOAT, LDK_FIELD_FLOAT, false},
    {"Multiply (*)", LDK_FIELD_FLOAT, LDK_FIELD_FLOAT, false},
    {"Divide (/)", LDK_FIELD_FLOAT, LDK_FIELD_FLOAT, false},
    {"Modulo (%)", LDK_FIELD_FLOAT, LDK_FIELD_FLOAT, false},
    {"Negate (-)", LDK_FIELD_FLOAT, LDK_FIELD_FLOAT, true},
    {"Add (+) i32", LDK_FIELD_I32, LDK_FIELD_I32, false},
    {"Subtract (-) i32", LDK_FIELD_I32, LDK_FIELD_I32, false},
    {"Multiply (*) i32", LDK_FIELD_I32, LDK_FIELD_I32, false},
    {"Divide (/) i32", LDK_FIELD_I32, LDK_FIELD_I32, false},
    {"Modulo (%) i32", LDK_FIELD_I32, LDK_FIELD_I32, false},
    {"Add (+) u32", LDK_FIELD_U32, LDK_FIELD_U32, false},
    {"Subtract (-) u32", LDK_FIELD_U32, LDK_FIELD_U32, false},
    {"Multiply (*) u32", LDK_FIELD_U32, LDK_FIELD_U32, false},
    {"Divide (/) u32", LDK_FIELD_U32, LDK_FIELD_U32, false},
    {"Modulo (%) u32", LDK_FIELD_U32, LDK_FIELD_U32, false},
    {"Add (+) u64", LDK_FIELD_U64, LDK_FIELD_U64, false},
    {"Subtract (-) u64", LDK_FIELD_U64, LDK_FIELD_U64, false},
    {"Multiply (*) u64", LDK_FIELD_U64, LDK_FIELD_U64, false},
    {"Divide (/) u64", LDK_FIELD_U64, LDK_FIELD_U64, false},
    {"Modulo (%) u64", LDK_FIELD_U64, LDK_FIELD_U64, false},
    {"Equal (==) float", LDK_FIELD_FLOAT, LDK_FIELD_BOOL, false},
    {"Not Equal (!=) float", LDK_FIELD_FLOAT, LDK_FIELD_BOOL, false},
    {"Less (<) float", LDK_FIELD_FLOAT, LDK_FIELD_BOOL, false},
    {"Less or Equal (<=) float", LDK_FIELD_FLOAT, LDK_FIELD_BOOL, false},
    {"Greater (>) float", LDK_FIELD_FLOAT, LDK_FIELD_BOOL, false},
    {"Greater or Equal (>=) float", LDK_FIELD_FLOAT, LDK_FIELD_BOOL, false},
    {"Equal (==) i32", LDK_FIELD_I32, LDK_FIELD_BOOL, false},
    {"Not Equal (!=) i32", LDK_FIELD_I32, LDK_FIELD_BOOL, false},
    {"Less (<) i32", LDK_FIELD_I32, LDK_FIELD_BOOL, false},
    {"Less or Equal (<=) i32", LDK_FIELD_I32, LDK_FIELD_BOOL, false},
    {"Greater (>) i32", LDK_FIELD_I32, LDK_FIELD_BOOL, false},
    {"Greater or Equal (>=) i32", LDK_FIELD_I32, LDK_FIELD_BOOL, false},
    {"Equal (==) u32", LDK_FIELD_U32, LDK_FIELD_BOOL, false},
    {"Not Equal (!=) u32", LDK_FIELD_U32, LDK_FIELD_BOOL, false},
    {"Less (<) u32", LDK_FIELD_U32, LDK_FIELD_BOOL, false},
    {"Less or Equal (<=) u32", LDK_FIELD_U32, LDK_FIELD_BOOL, false},
    {"Greater (>) u32", LDK_FIELD_U32, LDK_FIELD_BOOL, false},
    {"Greater or Equal (>=) u32", LDK_FIELD_U32, LDK_FIELD_BOOL, false},
    {"Equal (==) u64", LDK_FIELD_U64, LDK_FIELD_BOOL, false},
    {"Not Equal (!=) u64", LDK_FIELD_U64, LDK_FIELD_BOOL, false},
    {"Less (<) u64", LDK_FIELD_U64, LDK_FIELD_BOOL, false},
    {"Less or Equal (<=) u64", LDK_FIELD_U64, LDK_FIELD_BOOL, false},
    {"Greater (>) u64", LDK_FIELD_U64, LDK_FIELD_BOOL, false},
    {"Greater or Equal (>=) u64", LDK_FIELD_U64, LDK_FIELD_BOOL, false},
    {"And", LDK_FIELD_BOOL, LDK_FIELD_BOOL, false},
    {"Or", LDK_FIELD_BOOL, LDK_FIELD_BOOL, false},
    {"Xor", LDK_FIELD_BOOL, LDK_FIELD_BOOL, false},
    {"Equal (==) bool", LDK_FIELD_BOOL, LDK_FIELD_BOOL, false},
    {"Not", LDK_FIELD_BOOL, LDK_FIELD_BOOL, true},
    {"Equal (==) Entity", LDK_FIELD_ENTITY, LDK_FIELD_BOOL, false},
    {"i32 to float", LDK_FIELD_I32, LDK_FIELD_FLOAT, true},
    {"u32 to float", LDK_FIELD_U32, LDK_FIELD_FLOAT, true},
    {"u64 to float", LDK_FIELD_U64, LDK_FIELD_FLOAT, true},
};

typedef char LDKScriptOperatorCoverage[
    sizeof(s_operators) / sizeof(s_operators[0]) ==
        LDK_SCRIPT_NODE_BRANCH - LDK_SCRIPT_NODE_SUBTRACT ? 1 : -1];

static const LDKScriptOperator *s_operator(LDKScriptNodeKind kind)
{
  if (kind < LDK_SCRIPT_NODE_SUBTRACT || kind >= LDK_SCRIPT_NODE_BRANCH) return NULL;
  return &s_operators[kind - LDK_SCRIPT_NODE_SUBTRACT];
}

u32 ldk_script_node_variadic_count(const LDKScriptNode *node)
{
  if (!node) return 0;
  switch (node->kind)
  {
  case LDK_SCRIPT_NODE_ADD: case LDK_SCRIPT_NODE_MULTIPLY:
  case LDK_SCRIPT_NODE_I32_ADD: case LDK_SCRIPT_NODE_I32_MULTIPLY:
  case LDK_SCRIPT_NODE_U32_ADD: case LDK_SCRIPT_NODE_U32_MULTIPLY:
  case LDK_SCRIPT_NODE_U64_ADD: case LDK_SCRIPT_NODE_U64_MULTIPLY:
  case LDK_SCRIPT_NODE_AND: case LDK_SCRIPT_NODE_OR:
    return node->input_count ? node->input_count : 2u;
  default: return 0;
  }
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

static bool s_collection_type_valid(LDKTypeRef type)
{
  if (LDK_TYPE_KIND(type) != LDK_FIELD_COLLECTION) return false;
  for (u32 i = 0; i < ldk_script_collection_element_type_count(); ++i)
    if (type == LDK_TYPE_COLLECTION_OF(s_collection_element_types[i])) return true;
  return false;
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
  if (!s_collection_type_valid(node->variable_type) || !s_collection_pin_name(kind, pin, output)) return false;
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

static bool s_ui_pin_type(LDKScriptNodeKind kind, u32 pin, bool output, LDKTypeRef *type)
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
  const LDKScriptOperator *op = s_operator(kind);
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

static bool s_root_pin_type(const LDKScriptNode *node, u32 pin,
    bool output, LDKTypeRef *type)
{
  if (!node || !type) return false;
  *type = LDK_FIELD_FLOAT;
  if (node->kind == LDK_SCRIPT_NODE_SEQUENCE)
  {
    u32 count = node->sequence_count ? node->sequence_count : 2u;
    *type = LDK_FIELD_VOID;
    return output ? pin >= LDK_SCRIPT_PIN_SEQUENCE_FIRST &&
        pin - LDK_SCRIPT_PIN_SEQUENCE_FIRST < count && count <= LDK_SCRIPT_SEQUENCE_CAPACITY :
        pin == LDK_SCRIPT_PIN_EXEC_IN;
  }
  if (ldk_script_node_is_collection(node->kind)) return s_collection_pin_type(node, pin, output, type);
  if (ldk_script_node_is_ui(node->kind)) return s_ui_pin_type(node->kind, pin, output, type);
  const LDKScriptOperator *op = s_operator(node->kind);
  if (!output && pin >= LDK_SCRIPT_PIN_EXTRA_ARGUMENT)
  {
    u32 count = ldk_script_node_variadic_count(node);
    u32 index = pin - LDK_SCRIPT_PIN_EXTRA_ARGUMENT + 2u;
    if (count < 2u || count > LDK_FUNCTION_PARAMETER_CAPACITY || index >= count) return false;
    *type = op ? op->input : LDK_FIELD_FLOAT;
    return true;
  }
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
  case LDK_SCRIPT_NODE_ADD:
    return output ? pin == LDK_SCRIPT_PIN_FLOAT_OUT :
        pin == LDK_SCRIPT_PIN_FLOAT_A || pin == LDK_SCRIPT_PIN_FLOAT_B;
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

/* A single member schema shared by the graph editor and native interpreter.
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

static u32 s_input_index(const LDKScriptNode *node, u32 pin)
{
  if (node->kind == LDK_SCRIPT_NODE_FUNCTION ||
      node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT)
    return pin - LDK_SCRIPT_PIN_FUNCTION_ARGUMENT;
  if (pin >= LDK_SCRIPT_PIN_EXTRA_ARGUMENT)
    return pin - LDK_SCRIPT_PIN_EXTRA_ARGUMENT + 2u;
  if (pin == LDK_SCRIPT_PIN_FLOAT_A) return 0u;
  if (pin == LDK_SCRIPT_PIN_FLOAT_B) return 1u;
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
    u32 index = s_input_index(node, root);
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

static bool s_split_pins_valid(const LDKScriptNode *node)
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

static bool s_variable_type_supported(LDKTypeRef type)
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
    if (strlen(text) >= sizeof(value.string)) return false;
    memcpy(value.string, text, strlen(text) + 1u);
  }
  else if (type == LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT) || type == LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT))
  {
    u32 count = 0;
    u32 components = type == LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT) ? 1u : 4u;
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

static bool s_literal_pin(const LDKScriptNode *node, u32 index, LDKTypeRef *type)
{
  if (node->kind == LDK_SCRIPT_NODE_FUNCTION || node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT)
    return ldk_script_node_pin_type(node, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + index, false, type);
  if (index >= 2u)
    return ldk_script_node_pin_type(node, ldk_script_variadic_pin(index), false, type);
  if (ldk_script_builtin_name(node->kind))
    return index < 2u && ldk_script_node_pin_type(node,
        LDK_SCRIPT_PIN_FLOAT_A + index, false, type);
  if (index == 0 && (node->kind == LDK_SCRIPT_NODE_ADD || node->kind == LDK_SCRIPT_NODE_PRINT))
  {
    *type = LDK_FIELD_FLOAT;
    return true;
  }
  if (index == 1 && node->kind == LDK_SCRIPT_NODE_ADD)
  {
    *type = LDK_FIELD_FLOAT;
    return true;
  }
  return false;
}

bool ldk_script_node_string_input_is_primary(const LDKScriptNode *node, u32 index)
{
  LDKTypeRef type;
  if (!node || index >= LDK_FUNCTION_PARAMETER_CAPACITY ||
      !s_literal_pin(node, index, &type) || type != LDK_FIELD_STRING) return false;
  for (u32 p = 0; p < index; ++p)
    if (s_literal_pin(node, p, &type) && type == LDK_FIELD_STRING) return false;
  return true;
}

static u32 s_variable_index(const LDKScript *script, u32 id)
{
  for (u32 i = 0; i < script->variable_count; ++i)
    if (script->variables[i].id == id) return i;
  return script->variable_count;
}

static bool s_reference_type(LDKTypeRef type)
{
  return type == LDK_FIELD_ENTITY || ldk_script_type_is_asset(type);
}

static bool s_reference_initial(LDKTypeRef type, const char *reference,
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

static bool s_variable_initial(const LDKScriptVariable *variable, LDKFunctionValue *out)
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
  if (s_reference_type(variable->type))
    return s_reference_initial(variable->type, variable->initial, out);
  if (variable->initial[0]) return false;
  *out = (LDKFunctionValue){.type = variable->type};
  if (s_collection_type_valid(variable->type)) return true; /* Null token. */
  switch (variable->type)
  {
  case LDK_FIELD_MAT2: out->mat2 = mat2_identity(); return true;
  case LDK_FIELD_MAT3: out->mat3 = mat3_identity(); return true;
  case LDK_FIELD_MAT4: out->mat4 = mat4_identity(); return true;
  case LDK_FIELD_QUATDUAL: out->quatdual = quatdual_id(); return true;
  default: return false;
  }
}

LDKAssetMesh ldk_script_mesh_load(const char *path)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  return assets ? ldk_asset_manager_mesh_load_shared(assets, path, NULL) :
      (LDKAssetMesh){x_handle_null()};
}

LDKAssetMaterial ldk_script_material_load(const char *path)
{
  LDKMaterialIOContext context = {.assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER)};
  return context.assets ? ldk_asset_manager_material_load_shared(&context, path, NULL) :
      (LDKAssetMaterial){x_handle_null()};
}

LDKAssetSkybox ldk_script_skybox_load(const char *path)
{
  LDKSkyboxIOContext context = {.assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER)};
  return context.assets ? ldk_asset_manager_skybox_load_shared(&context, path, NULL) :
      (LDKAssetSkybox){x_handle_null()};
}

bool ldk_script_material_is_alive(LDKAssetMaterial asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  return assets && ldk_asset_manager_material_get_const(assets, asset) != NULL;
}

bool ldk_script_skybox_is_alive(LDKAssetSkybox asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  return assets && ldk_asset_manager_skybox_get_const(assets, asset) != NULL;
}

bool ldk_script_audio_play(LDKAssetAudio asset)
{
  LDKAudio *audio = ldk_module_get(LDK_MODULE_AUDIO);
  return audio && ldk_audio_voice_is_alive(audio, ldk_audio_asset_play(audio, asset, NULL));
}

bool ldk_script_image_size(LDKAssetImage asset, u32 *width, u32 *height)
{
  if (!width || !height) return false;
  *width = *height = 0u;
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKAssetImageData *data = assets ? ldk_asset_manager_image_get_const(assets, asset) : NULL;
  if (!data || !data->image) return false;
  *width = ldk_image_get_width(data->image);
  *height = ldk_image_get_height(data->image);
  return true;
}

u32 ldk_script_atlas_region_count(LDKAssetTextureAtlas asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKAssetTextureAtlasData *data = assets ?
      ldk_asset_manager_texture_atlas_get_const(assets, asset) : NULL;
  return data ? data->atlas.region_count : 0u;
}

LDKAssetImage ldk_script_atlas_image(LDKAssetTextureAtlas asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKAssetTextureAtlasData *data = assets ?
      ldk_asset_manager_texture_atlas_get_const(assets, asset) : NULL;
  return data ? data->image : (LDKAssetImage){x_handle_null()};
}

static const LDKAssetTextureAtlasData *s_script_atlas_data(LDKAssetTextureAtlas asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  return assets ? ldk_asset_manager_texture_atlas_get_const(assets, asset) : NULL;
}

u64 ldk_script_atlas_region_id(LDKAssetTextureAtlas asset, u32 index)
{
  const LDKAssetTextureAtlasData *data = s_script_atlas_data(asset);
  return data && index < data->atlas.region_count ? data->atlas.regions[index].id : 0u;
}

u64 ldk_script_atlas_region_find(LDKAssetTextureAtlas asset, const char *name)
{
  const LDKAssetTextureAtlasData *data = s_script_atlas_data(asset);
  if (!data || !name || !name[0]) return 0u;
  for (u32 i = 0; i < data->atlas.region_count; ++i)
    if (!strcmp(data->atlas.regions[i].name, name)) return data->atlas.regions[i].id;
  return 0u;
}

bool ldk_script_atlas_region_info(LDKAssetTextureAtlas asset, u64 region,
    Vec4 *rect, Vec2 *pivot)
{
  if (rect) *rect = (Vec4){0};
  if (pivot) *pivot = (Vec2){0};
  const LDKAssetTextureAtlasData *data = s_script_atlas_data(asset);
  const LDKTextureAtlasRegion *entry = data ?
      ldk_texture_atlas_region_find_const(&data->atlas, region) : NULL;
  if (!entry || !rect || !pivot) return false;
  *rect = (Vec4){(float)entry->x, (float)entry->y, (float)entry->width, (float)entry->height};
  *pivot = (Vec2){entry->pivot_x, entry->pivot_y};
  return true;
}

bool ldk_script_atlas_region_uv(LDKAssetTextureAtlas asset, u64 region, Vec4 *uv)
{
  if (!uv) return false;
  *uv = (Vec4){0};
  const LDKAssetTextureAtlasData *data = s_script_atlas_data(asset);
  const LDKTextureAtlasRegion *entry = data ?
      ldk_texture_atlas_region_find_const(&data->atlas, region) : NULL;
  u32 width, height;
  float values[4];
  if (!entry || !ldk_script_image_size(data->image, &width, &height) ||
      !ldk_texture_atlas_region_uv(entry, width, height, values)) return false;
  *uv = (Vec4){values[0], values[1], values[2], values[3]};
  return true;
}

/* Validation and editing do not acquire assets. Resolve only at execution. */
static bool s_reference_runtime_initial(LDKTypeRef type, const char *reference,
    LDKFunctionValue *out)
{
  if (!s_reference_initial(type, reference, out)) return false;
  if (!reference[0]) return true;
  if (type == LDK_FIELD_ENTITY)
  {
    out->entity = ldk_script_entity_reference_resolve(reference);
    return !x_handle_is_null(out->entity);
  }
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath path;
  if (!assets || !source || !ldk_asset_source_reference_resolve(source,
          reference, &path)) return false;
  switch (type)
  {
  case LDK_FIELD_ASSET_PREFAB:
    out->prefab = ldk_asset_manager_prefab_load_shared(assets, path.buf);
    return !x_handle_is_null(out->prefab.h);
  case LDK_FIELD_ASSET_FONT:
    out->font = ldk_asset_manager_font_load_shared(assets, path.buf);
    return !x_handle_is_null(out->font.h);
  case LDK_FIELD_ASSET_TEXTURE_ATLAS:
    out->atlas = ldk_asset_manager_texture_atlas_load_shared(assets, path.buf);
    return !x_handle_is_null(out->atlas.h);
  case LDK_FIELD_ASSET_IMAGE:
    out->image = ldk_asset_manager_image_load_shared(assets, path.buf);
    return !x_handle_is_null(out->image.h);
  case LDK_FIELD_ASSET_AUDIO:
    out->audio = ldk_asset_manager_audio_load_shared(assets, path.buf);
    return !x_handle_is_null(out->audio.h);
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION:
    out->animation = ldk_asset_manager_keyframe_animation_load_shared(assets, path.buf);
    return !x_handle_is_null(out->animation.h);
  case LDK_FIELD_ASSET_MESH:
    out->mesh = ldk_script_mesh_load(path.buf);
    return !x_handle_is_null(out->mesh.h);
  case LDK_FIELD_ASSET_MATERIAL:
    out->material = ldk_script_material_load(path.buf);
    return !x_handle_is_null(out->material.h);
  case LDK_FIELD_ASSET_SKYBOX:
    out->skybox = ldk_script_skybox_load(path.buf);
    return !x_handle_is_null(out->skybox.h);
  default: return false;
  }
}

static bool s_variable_runtime_initial(const LDKScriptVariable *variable,
    LDKFunctionValue *out)
{
  if (ldk_script_type_is_asset(variable->type))
    return s_reference_runtime_initial(variable->type, variable->initial, out);
  return s_variable_initial(variable, out);
}

static bool s_graph_storage_valid(const LDKScript *script)
{
  return script && script->node_count <= script->node_capacity &&
      script->link_count <= script->link_capacity &&
      script->variable_count <= script->variable_capacity &&
      script->group_count <= script->group_capacity &&
      (!script->group_capacity || script->groups) &&
      (!script->node_capacity || script->nodes) &&
      (!script->link_capacity || script->links) &&
      (!script->variable_capacity || script->variables);
}

static void *s_reserve_array(void *data, u32 *capacity, u32 count, size_t stride)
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
  if (!s_graph_storage_valid(script)) return false;
  if (nodes > script->node_capacity)
  {
    LDKScriptNode *data = s_reserve_array(script->nodes, &script->node_capacity,
        nodes, sizeof(*data));
    if (!data) return false;
    script->nodes = data;
  }
  if (links > script->link_capacity)
  {
    LDKScriptLink *data = s_reserve_array(script->links, &script->link_capacity,
        links, sizeof(*data));
    if (!data) return false;
    script->links = data;
  }
  if (variables > script->variable_capacity)
  {
    LDKScriptVariable *data = s_reserve_array(script->variables, &script->variable_capacity,
        variables, sizeof(*data));
    if (!data) return false;
    script->variables = data;
  }
  return true;
}

bool ldk_script_reserve_groups(LDKScript *script, u32 groups)
{
  if (!s_graph_storage_valid(script)) return false;
  if (groups <= script->group_capacity) return true;
  LDKScriptGroup *data = s_reserve_array(script->groups, &script->group_capacity,
      groups, sizeof(*data));
  if (!data) return false;
  script->groups = data;
  return true;
}

void ldk_script_clear(LDKScript *script)
{
  if (!script) return;
  free(script->nodes);
  free(script->links);
  free(script->variables);
  free(script->groups);
  *script = (LDKScript){0};
}

bool ldk_script_copy(LDKScript *out, const LDKScript *script)
{
  if (!out || !s_graph_storage_valid(script)) return false;
  if (out == script) return true;
  LDKScript copy = {0};
  if (!ldk_script_reserve(&copy, script->node_count, script->link_count,
          script->variable_count) || !ldk_script_reserve_groups(&copy, script->group_count))
  {
    ldk_script_clear(&copy);
    return false;
  }
  copy.node_count = script->node_count;
  copy.link_count = script->link_count;
  copy.variable_count = script->variable_count;
  copy.group_count = script->group_count;
  copy.editor_next_id = script->editor_next_id;
  if (copy.group_count) memcpy(copy.groups, script->groups, (size_t)copy.group_count * sizeof(*copy.groups));
  if (copy.node_count) memcpy(copy.nodes, script->nodes, (size_t)copy.node_count * sizeof(*copy.nodes));
  if (copy.link_count) memcpy(copy.links, script->links, (size_t)copy.link_count * sizeof(*copy.links));
  if (copy.variable_count) memcpy(copy.variables, script->variables, (size_t)copy.variable_count * sizeof(*copy.variables));
  ldk_script_clear(out);
  *out = copy;
  return true;
}

/* Kahn's algorithm avoids recursion on arbitrarily long graphs. Endpoints
 * have already been validated. Preserve link order for execution elsewhere. */
static bool s_validate_acyclic(const LDKScript *script, LDKScriptResult *result)
{
  if (!script->node_count) return true;
  u32 *degree = calloc(script->node_count, sizeof(*degree));
  u32 *pending = calloc(script->node_count, sizeof(*pending));
  if (!degree || !pending)
  {
    free(degree);
    free(pending);
    return s_error(result, "Cannot allocate graph validation storage.");
  }
  for (u32 j = 0; j < script->link_count; ++j)
    ++degree[s_index(script, script->links[j].to_node)];
  u32 count = 0;
  for (u32 i = 0; i < script->node_count; ++i)
    if (!degree[i]) pending[count++] = i;
  for (u32 i = 0; i < count; ++i)
  {
    u32 id = script->nodes[pending[i]].id;
    for (u32 j = 0; j < script->link_count; ++j)
      if (script->links[j].from_node == id)
      {
        u32 to = s_index(script, script->links[j].to_node);
        if (!--degree[to]) pending[count++] = to;
      }
  }
  free(degree);
  free(pending);
  return count == script->node_count || s_error(result, "Script contains a cycle.");
}

bool ldk_script_validate(const LDKScript *script, LDKScriptResult *result)
{
  if (result) result->error[0] = 0;
  if (!s_graph_storage_valid(script))
    return s_error(result, "Invalid script graph storage.");
  for (u32 i = 0; i < script->group_count; ++i)
  {
    const LDKScriptGroup *g = &script->groups[i];
    if (!g->id || g->id == UINT32_MAX || !memchr(g->title, 0, sizeof(g->title)) ||
        !memchr(g->description, 0, sizeof(g->description)))
      return s_error(result, "Invalid editor group.");
    for (u32 j = 0; j < i; ++j)
      if (script->groups[j].id == g->id) return s_error(result, "Duplicate editor group.");
  }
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
    if (n->editor_group)
    {
      u32 g = 0;
      while (g < script->group_count && script->groups[g].id != n->editor_group) ++g;
      if (g == script->group_count) return s_error(result, "Missing editor group.");
    }
    if (n->kind == LDK_SCRIPT_NODE_VARIABLE_GET || n->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
    {
      u32 v = s_variable_index(script, n->variable_id);
      if (v == script->variable_count || n->variable_type != script->variables[v].type)
        return s_error(result, "Missing variable or changed variable type.");
    }
    if (ldk_script_node_is_collection(n->kind) && !s_collection_type_valid(n->variable_type))
      return s_error(result, "Invalid collection element type.");
    if (n->sequence_count && (n->kind != LDK_SCRIPT_NODE_SEQUENCE ||
        n->sequence_count < 2u || n->sequence_count > LDK_SCRIPT_SEQUENCE_CAPACITY))
      return s_error(result, "Invalid Sequence output count.");
    if (n->input_count && (ldk_script_node_variadic_count(n) < 2u ||
        n->input_count > LDK_FUNCTION_PARAMETER_CAPACITY))
      return s_error(result, "Invalid variadic input count.");
    if (!memchr(n->string, 0, sizeof(n->string)))
      return s_error(result, "Unterminated string constant.");
    if (n->kind == LDK_SCRIPT_NODE_FUNCTION && !ldk_script_node_function(n))
    {
      char error[256];
      snprintf(error, sizeof(error), "Unknown function or changed signature: %.127s", n->function);
      return s_error(result, error);
    }
    if ((n->kind == LDK_SCRIPT_NODE_ON_EVENT || n->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT) &&
        !ldk_script_node_event(n))
    {
      char error[256];
      snprintf(error, sizeof(error), "Unknown event or changed signature: %.127s", n->function);
      return s_error(result, error);
    }
    if (!s_split_pins_valid(n)) return s_error(result, "Invalid split pin state.");
    const LDKFunctionMeta *meta = n->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT ?
        ldk_script_node_event(n) : ldk_script_node_function(n);
    LDKFunctionValue array_value;
    if (!memchr(n->float_array, 0, sizeof(n->float_array)) ||
        !memchr(n->quat_array, 0, sizeof(n->quat_array)))
      return s_error(result, "Unterminated array literal.");
    if (n->float_array[0] || n->quat_array[0])
    {
      bool has_float = n->kind == LDK_SCRIPT_NODE_VARIABLE_SET && n->variable_type == LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT);
      bool has_quat = n->kind == LDK_SCRIPT_NODE_VARIABLE_SET && n->variable_type == LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT);
      if (meta)
        for (u32 p = 0; p < meta->parameter_count; ++p)
        {
          has_float |= meta->parameters[p].type == LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT);
          has_quat |= meta->parameters[p].type == LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT);
        }
      if ((n->float_array[0] && (!has_float || !ldk_script_literal_parse(LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT), n->float_array, &array_value))) ||
          (n->quat_array[0] && (!has_quat || !ldk_script_literal_parse(LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT), n->quat_array, &array_value))))
        return s_error(result, "Invalid node array literal.");
    }
    for (u32 p = 0; p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
    {
      LDKTypeRef type;
      if (!memchr(n->literals[p], 0, sizeof(n->literals[p])))
        return s_error(result, "Unterminated input literal.");
      if (!n->literals[p][0]) continue;
      LDKFunctionValue value;
      if (!s_literal_pin(n, p, &type) ||
          (type == LDK_FIELD_STRING && ldk_script_node_string_input_is_primary(n, p)) ||
          type == LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT) || type == LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT) ||
          !(s_reference_type(type) ? s_reference_initial(type, n->literals[p], &value) :
              ldk_script_literal_parse(type, n->literals[p], &value)))
        return s_error(result, "Invalid node input literal.");
    }
  }
  for (u32 i = 0; i < script->link_count; ++i)
  {
    const LDKScriptLink *l = &script->links[i];
    u32 a = s_index(script, l->from_node), b = s_index(script, l->to_node);
    LDKTypeRef from_type, to_type;
    if (!l->id || l->id == UINT32_MAX || a == script->node_count ||
        b == script->node_count || a == b ||
        !ldk_script_node_pin_type(&script->nodes[a], l->from_pin, true, &from_type) ||
        !ldk_script_node_pin_type(&script->nodes[b], l->to_pin, false, &to_type) ||
        !ldk_script_node_pin_visible(&script->nodes[a], l->from_pin, true) ||
        !ldk_script_node_pin_visible(&script->nodes[b], l->to_pin, false) ||
        ldk_script_node_pin_expanded(&script->nodes[a], l->from_pin) ||
        ldk_script_node_pin_expanded(&script->nodes[b], l->to_pin) || from_type != to_type)
      return s_error(result, "Invalid or incompatible script link.");
    for (u32 j = 0; j < i; ++j)
    {
      const LDKScriptLink *previous = &script->links[j];
      bool same_source = previous->from_node == l->from_node && previous->from_pin == l->from_pin;
      bool same_target = previous->to_node == l->to_node && previous->to_pin == l->to_pin;
      if (previous->id == l->id || (same_target && (same_source || to_type != LDK_FIELD_VOID)))
        return s_error(result, "Duplicate link or multiple sources for a data input.");
      if (same_source && from_type == LDK_FIELD_VOID)
        return s_error(result, "Execution output has multiple connections. Use Sequence.");
    }
  }
  return s_validate_acyclic(script, result);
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
          (element != LDK_FIELD_FLOAT && element != LDK_FIELD_QUAT)) return false;
      type = LDK_TYPE_ARRAY_OF(element);
    }
    else if (type == LDK_FIELD_COLLECTION && version >= 8)
    {
      i64 element;
      if (!tml_node_get_i64(doc, node, element_name, &element) || element < 0 ||
          element > LDK_FIELD_QUATDUAL) return false;
      type = LDK_TYPE_COLLECTION_OF(element);
      if (!s_collection_type_valid(type)) return false;
    }
    else if (raw > LDK_FIELD_QUATDUAL || tml_node_find_entry(doc, node, element_name))
      return false;
  }
  if (!s_variable_type_supported(type)) return false;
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

bool ldk_script_literal_format(const LDKFunctionValue *value, char *out, size_t capacity)
{
  if (!value || !out || !capacity) return false;
  if (value->type == LDK_FIELD_STRING)
  {
    const char *end = memchr(value->string, 0, sizeof(value->string));
    if (!end || (size_t)(end - value->string) >= capacity) return false;
    memcpy(out, value->string, (size_t)(end - value->string) + 1u);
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
  if (!storage) return false;
  XStrBuilder *builder = x_strbuilder_create();
  if (!builder) return false;
  bool ok = ldki_value_write_text(builder, LDK_TYPE_KIND(value->type), storage);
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
    u32 index = s_index(script, link->from_node);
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
    u32 index = s_index(script, link->from_node);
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
  bool output_only_splits = false, compound_splits = false;
  bool ok = root && doc->root_node_count == 1 &&
      strcmp(root->name.data, "script") == 0 &&
      tml_node_get_i64(doc, root, "version", &version) &&
      (version == 1 || version == 2 || version == 3 || version == 4 || version == 5 || version == 6 || version == 7 || version == 8 || version == 9 || version == LDK_SCRIPT_TML_VERSION);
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
    if (ok && tml_node_find_entry(doc, child, "editor_group"))
      ok = s_read_id(doc, child, "editor_group", &n->editor_group);
    if (!ok) break;
    u32 k = 0;
    while (k < LDK_SCRIPT_NODE_COUNT && strcmp(kind.data, s_kinds[k]) != 0) ++k;
    n->kind = (LDKScriptNodeKind)k;
    ok = k < LDK_SCRIPT_NODE_COUNT && (k != LDK_SCRIPT_NODE_FLOAT ||
        s_read_float(doc, child, "value", &n->value));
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
      if (ok) snprintf(n->function, sizeof(n->function), "%s", function.data);
    }
    if (ok && (k == LDK_SCRIPT_NODE_VARIABLE_GET || k == LDK_SCRIPT_NODE_VARIABLE_SET))
    {
      ok = version >= 3 && s_read_id(doc, child, "variable", &n->variable_id) &&
          s_read_type(doc, child, "variable_type", "variable_element_type", version, &n->variable_type);
    }
    if (ok && ldk_script_node_is_collection(n->kind))
      ok = version >= 8 && s_read_type(doc, child, "collection_type", "collection_element_type",
          version, &n->variable_type) && s_collection_type_valid(n->variable_type);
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
        ok = s_literal_pin(n, p, &type) &&
            s_read_literal(doc, entry, type, version, builder, n->literals[p], sizeof(n->literals[p]));
      }
    }
    if (ok && (k == LDK_SCRIPT_NODE_FUNCTION || k == LDK_SCRIPT_NODE_VARIABLE_SET ||
        k == LDK_SCRIPT_NODE_TRIGGER_EVENT || ldk_script_node_is_collection(n->kind) || ldk_script_node_is_ui(n->kind)))
    {
      TMLString literal;
      if (tml_node_find_entry(doc, child, "input_string"))
      {
        ok = ldki_tml_read_string(tml_node_find_entry(doc, child, "input_string"),
            sizeof(n->string) - 1u, &literal);
        if (ok) snprintf(n->string, sizeof(n->string), "%s", literal.data);
      }
      if (ok && tml_node_find_entry(doc, child, "input_float_array"))
      {
        ok = ldki_tml_read_string(tml_node_find_entry(doc, child, "input_float_array"),
            sizeof(n->float_array) - 1u, &literal);
        if (ok) snprintf(n->float_array, sizeof(n->float_array), "%s", literal.data);
      }
      if (ok && tml_node_find_entry(doc, child, "input_quat_array"))
      {
        ok = ldki_tml_read_string(tml_node_find_entry(doc, child, "input_quat_array"),
            sizeof(n->quat_array) - 1u, &literal);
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
  if (builder) x_strbuilder_destroy(builder);
  tml_document_free(parsed.document);
  if (!ok) s_error(result, "Invalid script TML structure or version.");
  else if (output_only_splits && (compound_splits || !s_migrate_output_only_links(script)))
    ok = s_error(result, "Incompatible output-only split pins. Disconnect parent/member conflicts in the previous editor before importing.");
  else ok = ldk_script_validate(script, result);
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
  if (!path) return s_error(result, "Invalid script output path.");
  if (!ldk_script_validate(script, result)) return false;
  XStrBuilder *builder = x_strbuilder_create();
  if (!builder) return s_error(result, "Cannot allocate TML value buffer.");
  FILE *file = fopen(path, "wb");
  if (!file)
  {
    x_strbuilder_destroy(builder);
    return s_error(result, "Cannot open script for writing.");
  }
  bool ok = fprintf(file, "script:\n  version: %u\n", LDK_SCRIPT_TML_VERSION) >= 0;
  if (ok && script->editor_next_id)
    ok = fprintf(file, "  editor_next_id: %u\n", script->editor_next_id) >= 0;
  if (ok) ok = fputs("  variables:\n", file) != EOF;
  for (u32 i = 0; ok && i < script->variable_count; ++i)
  {
    const LDKScriptVariable *v = &script->variables[i];
    ok = fprintf(file, "    - id: %u\n", v->id) >= 0 &&
        s_write_type(file, "type", "element_type", v->type) && fputs("      name: ", file) != EOF &&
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
        n->id, s_kinds[n->kind], (double)n->x, (double)n->y) >= 0;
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
        ok = s_literal_pin(n, p, &type) && fprintf(file, "      input_%u: ", p) >= 0 &&
            s_write_literal(file, builder, type, n->literals[p]) && fputc('\n', file) != EOF;
      }
    if (ok && (n->kind == LDK_SCRIPT_NODE_FUNCTION || n->kind == LDK_SCRIPT_NODE_VARIABLE_SET ||
        n->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT || ldk_script_node_is_collection(n->kind) || ldk_script_node_is_ui(n->kind)) && n->string[0])
      ok = fputs("      input_string: ", file) != EOF &&
          s_write_string(file, builder, n->string) && fputc('\n', file) != EOF;
    if (ok && (n->kind == LDK_SCRIPT_NODE_FUNCTION || n->kind == LDK_SCRIPT_NODE_VARIABLE_SET ||
        n->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT) && n->float_array[0])
      ok = fputs("      input_float_array: ", file) != EOF &&
          s_write_string(file, builder, n->float_array) && fputc('\n', file) != EOF;
    if (ok && (n->kind == LDK_SCRIPT_NODE_FUNCTION || n->kind == LDK_SCRIPT_NODE_VARIABLE_SET ||
        n->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT) && n->quat_array[0])
      ok = fputs("      input_quat_array: ", file) != EOF &&
          s_write_string(file, builder, n->quat_array) && fputc('\n', file) != EOF;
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
  return ok || s_error(result, "Cannot write script file.");
}
#endif

/* Resolve immutable inputs and execution edges once per instance. The
 * original graph retains stable node IDs and editor/serialization data. */
typedef struct LDKPreparedScriptNode
{
  const LDKFunctionMeta *meta;
  u32 variable_index;
  u32 output_start, output_count;
  size_t value_offset, argument_offset;
  /* One-based indices into links or literals. Zero means no value. */
  u32 inputs[LDK_FUNCTION_PARAMETER_CAPACITY];
  u32 sub_inputs[LDK_FUNCTION_PARAMETER_CAPACITY]; /* One-based first member link. */
  u32 literal_mask;
} LDKPreparedScriptNode;

typedef struct LDKPreparedScriptLink
{
  u32 from, to, from_pin, to_pin;
  u32 next_sub_input;
  bool execution;
} LDKPreparedScriptLink;

typedef struct LDKPreparedScript
{
  LDKPreparedScriptNode *nodes;
  LDKPreparedScriptLink *links;
  u32 *outputs, *entries;
  LDKFunctionValue *literals;
  u32 entry_count, literal_count;
  size_t value_count, argument_count;
} LDKPreparedScript;

static void s_prepared_clear(LDKPreparedScript *prepared)
{
  free(prepared->nodes);
  free(prepared->links);
  free(prepared->outputs);
  free(prepared->literals);
  free(prepared->entries);
  *prepared = (LDKPreparedScript){0};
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
      else if (!s_literal_pin(node, p, &type)) continue;
      /* Matrices and dual quaternions were link-only in older scripts. Keep
       * missing, unsplit arguments invalid unless a literal was authored. */
      u32 pin = callable ? LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + p : ldk_script_variadic_pin(p);
      if ((type == LDK_FIELD_MAT2 || type == LDK_FIELD_MAT3 || type == LDK_FIELD_MAT4 ||
          type == LDK_FIELD_QUATDUAL) && !node->literals[p][0] &&
          !ldk_script_node_pin_expanded(node, pin)) continue;
      const char *fallback = callable ?
          ldk_script_function_input_default(resolved->meta, p) : NULL;
      /* Preserve the error for an unconnected reference without a selection. */
      if (!fallback && !ldk_script_literal_default(type) &&
          !(s_reference_type(type) && node->literals[p][0])) continue;
      resolved->literal_mask |= 1u << p;
      const char *literal = type == LDK_FIELD_STRING &&
          ldk_script_node_string_input_is_primary(node, p) ? node->string :
          type == LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT) ? node->float_array :
          type == LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT) ? node->quat_array :
          node->literals[p];
      LDKFunctionValue value;
      if (fallback && !literal[0]) literal = fallback;
      /* As before, report an invalid literal only if its input is read. */
      if (!(s_reference_type(type) ? s_reference_runtime_initial(type, literal, &value) :
          ldk_script_literal_parse(type, literal, &value))) continue;
      if (prepared->literal_count == UINT32_MAX) return false;
      if (prepared->literal_count == capacity)
      {
        u32 next = capacity < 16u ? 16u :
            capacity > UINT32_MAX / 2u ? UINT32_MAX : capacity * 2u;
        LDKFunctionValue *grown = s_reserve_array(prepared->literals,
            &capacity, next, sizeof(*grown));
        if (!grown) return false;
        prepared->literals = grown;
      }
      prepared->literals[prepared->literal_count++] = value;
      resolved->inputs[p] = prepared->literal_count;
    }
  }
  return true;
}

static bool s_prepare(const LDKScript *script, LDKPreparedScript *prepared)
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
      resolved->variable_index = s_variable_index(script, node->variable_id);
    u32 values = 0, arguments = 0;
    switch (node->kind)
    {
    case LDK_SCRIPT_NODE_FUNCTION:
      resolved->meta = ldk_script_node_function(node);
      if (!resolved->meta || resolved->meta->parameter_count > LDK_FUNCTION_PARAMETER_CAPACITY ||
          resolved->meta->output_count >= LDK_FUNCTION_OUTPUT_CAPACITY) return false;
      values = resolved->meta->output_count + 1u;
      arguments = resolved->meta->parameter_count;
      break;
    case LDK_SCRIPT_NODE_TRIGGER_EVENT:
      resolved->meta = ldk_script_node_event(node);
      if (!resolved->meta) return false;
      values = 1u;
      arguments = resolved->meta->parameter_count;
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
    case LDK_SCRIPT_NODE_ADD:
    case LDK_SCRIPT_NODE_FOR_RANGE:
    case LDK_SCRIPT_NODE_FOR_EACH_ENTITY:
    case LDK_SCRIPT_NODE_FOR_EACH_COMPONENT:
      values = 1u;
      break;
    default:
      if (ldk_script_node_is_collection(node->kind))
        values = node->kind == LDK_SCRIPT_NODE_ARRAY_GET || node->kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH ? 2u : 1u;
      else if (s_operator(node->kind) || ldk_script_node_is_ui(node->kind)) values = 1u;
      break;
    }
    if (prepared->value_count > SIZE_MAX - values ||
        prepared->argument_count > SIZE_MAX - arguments) return false;
    resolved->value_offset = prepared->value_count;
    resolved->argument_offset = prepared->argument_count;
    prepared->value_count += values;
    prepared->argument_count += arguments;
  }
  for (u32 j = 0; j < script->link_count; ++j)
  {
    const LDKScriptLink *link = &script->links[j];
    LDKPreparedScriptLink *resolved = &prepared->links[j];
    resolved->from = s_index(script, link->from_node);
    resolved->to = s_index(script, link->to_node);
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
      u32 index = s_input_index(&script->nodes[resolved->to], ldk_script_pin_root(link->to_pin));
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
    u32 index = s_input_index(&script->nodes[link->to], ldk_script_pin_root(link->to_pin));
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

/* Pure data nodes are pulled on demand. Only explicitly executed native
 * functions publish stored outputs; reading those outputs never invokes them. */
typedef struct LDKScriptExecution
{
  const LDKScript *script;
  LDKScriptResult *result;
  const LDKPreparedScript *prepared;
  LDKFunctionValue *values;
  LDKFunctionValue *arguments;
  bool *executed;
  u32 *evaluated;
  u32 evaluation_generation;
  bool *loop_active;
  bool *visited;
  u32 *pending;
  u32 depth;
  u32 *steps;
  LDKFunctionValue *variables;
  u32 event_node;
  const LDKTypedEvent *event;
#ifdef LDK_EDITOR
  u64 debug_tick;
  u64 *debug_executed;
  bool *debug_error;
#endif
} LDKScriptExecution;

typedef struct LDKScriptMeshBuilder
{
  struct LDKScriptMeshBuilder *next;
  u64 id;
  LDKMeshData mesh;
  u32 vertex_capacity;
  u32 index_capacity;
} LDKScriptMeshBuilder;

typedef struct LDKScriptProceduralAsset
{
  struct LDKScriptProceduralAsset *next;
  LDKAssetHandle asset;
  LDKAssetType type;
  u8 *pending_pixels; /* Image-only, allocated on first edit. */
} LDKScriptProceduralAsset;

typedef struct LDKScriptAudioVoice
{
  struct LDKScriptAudioVoice *next;
  u64 id;
  LDKAudioVoice voice;
} LDKScriptAudioVoice;

typedef enum LDKScriptDebugKind
{
  S_DEBUG_LINE, S_DEBUG_ARROW, S_DEBUG_BOX, S_DEBUG_SPHERE,
  S_DEBUG_CIRCLE, S_DEBUG_CONE, S_DEBUG_AXES, S_DEBUG_FRUSTUM
} LDKScriptDebugKind;

typedef struct LDKScriptDebugShape
{
  LDKScriptDebugKind kind;
  Vec3 a, b;
  Mat4 matrix;
  float height, radius, thickness;
  u32 segments, color;
  bool depth_test;
} LDKScriptDebugShape;

typedef struct LDKScriptRandomGenerator
{
  struct LDKScriptRandomGenerator *next;
  u64 id;
  u64 state;
} LDKScriptRandomGenerator;

typedef struct LDKScriptCollection
{
  struct LDKScriptCollection *next;
  u32 query_node;
  u64 id;
  LDKTypeRef type;
  XArray *values;
  size_t stride;
  u32 limit;
} LDKScriptCollection;

typedef struct LDKScriptTimer
{
  struct LDKScriptTimer *next;
  u64 id;
  double interval, remaining;
  bool repeat, paused;
  char tag[LDK_FUNCTION_STRING_CAPACITY];
} LDKScriptTimer;

#define S_SCRIPT_TIMER_LIMIT 1024u
#define S_SCRIPT_TIMER_DISPATCH_LIMIT 1024u

struct LDKScriptInstance
{
  LDKScriptTimer *timers;
  u32 timer_count;
  LDKScriptCollection *collections;
  u32 active_node;
  size_t collection_snapshot_bytes;
  LDKScriptRandomGenerator *random_generators;
  LDKScriptAudioVoice *voices;
  LDKScriptDebugShape *debug_shapes;
  u32 debug_shape_count, debug_shape_capacity, debug_line_budget;
  LDKScriptMeshBuilder *builders;
  LDKScriptProceduralAsset *procedural_assets;
  u32 joystick_vibration_mask;
  LDKScript script;
  LDKPreparedScript prepared;
  LDKFunctionValue *variables;
  LDKScriptExecution execution;
  bool started;
  bool executing;
  bool tick_budget_active;
  u32 tick_steps;
  u64 ui_namespace;
#ifdef LDK_EDITOR
  LDKAssetPath debug_path;
  bool debug_snapshot;
#endif
};

/* The interpreter runs on the gameplay thread. Nested calls restore the
 * previous owner, so unrelated instances never share procedural resources. */
static LDKScriptInstance *s_procedural_owner;
static LDKUIContext *s_script_ui;
static LDKScriptInstance *s_script_ui_owner;
static u64 s_ui_next_namespace;
static bool s_ui_mouse_capture, s_ui_keyboard_capture;

static LDKUIContext *s_ui_context(void)
{
  return s_procedural_owner && s_procedural_owner == s_script_ui_owner ? s_script_ui : NULL;
}
static bool s_ui_id_push(LDKUIContext *ui, u32 id)
{
  u32 count = x_array_ldk_ui_id_count(ui->id_stack);
  ldk_ui_push_id_u32(ui, id);
  return x_array_ldk_ui_id_count(ui->id_stack) == count + 1u;
}

static bool s_ui_node_push(LDKUIContext *ui, u32 id)
{
  if (!s_ui_id_push(ui, id)) return false;
  ui->stable_next_item_id = true;
  return true;
}

static void s_ui_node_pop(LDKUIContext *ui)
{
  ui->stable_next_item_id = false;
  ldk_ui_pop_id(ui);
}
static u64 s_timer_next_id;
static u64 s_collection_next_id;
static u64 s_builder_next_id;
static u64 s_random_next_id;
static u64 s_voice_next_id;
static LDKAudio *s_script_audio(void);
static void s_procedural_clear(LDKScriptInstance *instance);

#define S_SCRIPT_NESTING_LIMIT 64u
static bool s_step(LDKScriptExecution *execution, const LDKScriptNode *node);
static bool s_value(LDKScriptExecution *execution, u32 i, u32 pin, LDKFunctionValue *out);
static bool s_value_inner(LDKScriptExecution *execution, u32 i, u32 pin, LDKFunctionValue *out);

static bool s_node_error(LDKScriptExecution *execution, const LDKScriptNode *node,
    const char *message)
{
#ifdef LDK_EDITOR
  execution->debug_error[node - execution->script->nodes] = true;
#endif
  char error[256];
  snprintf(error, sizeof(error), "Node %u (%.127s): %s", node->id,
      node->kind == LDK_SCRIPT_NODE_FUNCTION ? node->function : s_kinds[node->kind], message);
  return s_error(execution->result, error);
}

static LDKFunctionValue *s_values(LDKScriptExecution *execution, u32 index)
{
  return execution->values + execution->prepared->nodes[index].value_offset;
}

static LDKFunctionValue *s_args(LDKScriptExecution *execution, u32 index)
{
  return execution->arguments ? execution->arguments +
      execution->prepared->nodes[index].argument_offset : NULL;
}

static bool s_input(LDKScriptExecution *execution, const LDKScriptNode *node,
    u32 pin, LDKFunctionValue *out)
{
  const LDKPreparedScript *prepared = execution->prepared;
  const LDKPreparedScriptNode *resolved = &prepared->nodes[node - execution->script->nodes];
  u32 index = s_input_index(node, pin);
  if (index >= LDK_FUNCTION_PARAMETER_CAPACITY)
    return s_node_error(execution, node, "unconnected function argument");
  u32 input = resolved->inputs[index];
  if (resolved->literal_mask & (1u << index))
  {
    if (!input) return s_node_error(execution, node, "invalid input literal or unresolved reference");
    *out = prepared->literals[input - 1u];
    if (ldk_script_node_pin_expanded(node, pin))
    {
      for (u32 sub = resolved->sub_inputs[index]; sub; )
      {
        const LDKPreparedScriptLink *link = &prepared->links[sub - 1u];
        LDKFunctionValue value;
        if (!s_value(execution, link->from, link->from_pin, &value) ||
            !ldk_script_pin_value_set(out, link->to_pin, &value)) return false;
        sub = link->next_sub_input;
      }
    }
    return true;
  }
  if (!input) return s_node_error(execution, node, "unconnected function argument");
  const LDKPreparedScriptLink *link = &prepared->links[input - 1u];
  return s_value(execution, link->from, link->from_pin, out);
}

static bool s_arguments(LDKScriptExecution *execution, const LDKScriptNode *node,
    const LDKFunctionMeta *meta, LDKFunctionValue *args)
{
  for (u32 i = 0; i < meta->parameter_count; ++i)
    if (!s_input(execution, node, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + i, &args[i]))
      return false;
  return true;
}

static bool s_invoke(LDKScriptExecution *execution, const LDKScriptNode *node,
    const LDKFunctionMeta *meta, LDKFunctionValue *out)
{
  LDKFunctionValue *args = s_args(execution, (u32)(node - execution->script->nodes));
  if (!s_arguments(execution, node, meta, args)) return false;
  LDKFunctionValue results[LDK_FUNCTION_OUTPUT_CAPACITY] = {0};
  bool ui_call = !strncmp(meta->name, "ldk_script_ui_", sizeof("ldk_script_ui_") - 1u) &&
      strcmp(meta->name, "ldk_script_ui_mouse_captured") &&
      strcmp(meta->name, "ldk_script_ui_keyboard_captured");
  if (ui_call && !s_ui_context())
    return s_node_error(execution, node, "Game UI nodes require Scene.UI");
  if (ui_call && !s_script_ui->current_layout &&
      (!strcmp(meta->name, "ldk_script_ui_label") || !strcmp(meta->name, "ldk_script_ui_button") ||
       !strcmp(meta->name, "ldk_script_ui_checkbox") || !strcmp(meta->name, "ldk_script_ui_toggle") ||
       !strcmp(meta->name, "ldk_script_ui_slider") || !strcmp(meta->name, "ldk_script_ui_text_input") ||
       !strcmp(meta->name, "ldk_script_ui_image") || !strcmp(meta->name, "ldk_script_ui_progress") ||
       !strcmp(meta->name, "ldk_script_ui_spacer") || !strcmp(meta->name, "ldk_script_ui_separator")))
    return s_node_error(execution, node, "UI widget requires an active window or layout");
  if (ui_call && !s_ui_node_push(s_script_ui, node->id))
    return s_node_error(execution, node, "cannot allocate UI ID scope");
  LDKScriptInstance *owner = s_procedural_owner;
  u32 previous_node = owner ? owner->active_node : 0;
  if (owner) owner->active_node = node->id;
  bool invoked = ldki_script_callable_invoke(meta, args, results);
  if (owner) owner->active_node = previous_node;
  if (ui_call) s_ui_node_pop(s_script_ui);
  if (!invoked) return s_node_error(execution, node, "native invocation failed");
  memcpy(out, results, (meta->output_count + 1u) * sizeof(*out));
  return true;
}

static bool s_operator_apply(LDKScriptExecution *execution, const LDKScriptNode *node,
    LDKTypeRef type, LDKFunctionValue a, LDKFunctionValue b, LDKFunctionValue *out)
{
  *out = (LDKFunctionValue){.type = type};
  switch (node->kind)
  {
  case LDK_SCRIPT_NODE_ADD:
    out->f32 = a.f32 + b.f32; break;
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
  if (out->type == LDK_FIELD_FLOAT && !isfinite(out->f32)) goto overflow;
  return true;
zero:
  return s_node_error(execution, node, "division by zero");
overflow:
  return s_node_error(execution, node, "arithmetic overflow or non-finite result");
}

/* Pure outputs are valid for one evaluation, not the entire handler.
 * Advancing the generation avoids clearing every node at every step. */
static void s_invalidate_evaluated(LDKScriptExecution *execution)
{
  if (++execution->evaluation_generation == 0u)
  {
    memset(execution->evaluated, 0,
        (size_t)execution->script->node_count * sizeof(*execution->evaluated));
    execution->evaluation_generation = 1u;
  }
}

static bool s_operator_value(LDKScriptExecution *execution, const LDKScriptNode *node,
    const LDKScriptOperator *op, LDKFunctionValue *out)
{
  LDKFunctionValue a, b = {0};
  if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &a)) return false;
  u32 count = ldk_script_node_variadic_count(node);
  if (op && op->unary)
    return s_operator_apply(execution, node, op->output, a, b, out);
  if (!count) count = 2u;
  for (u32 i = 1; i < count; ++i)
  {
    if (!s_input(execution, node, ldk_script_variadic_pin(i), &b) ||
        !s_operator_apply(execution, node, op ? op->output : LDK_FIELD_FLOAT, a, b, out))
      return false;
    a = *out;
  }
  return true;
}

static bool s_value(LDKScriptExecution *execution, u32 i, u32 pin, LDKFunctionValue *out)
{
  if (execution->depth >= S_SCRIPT_NESTING_LIMIT)
    return s_node_error(execution, &execution->script->nodes[i], "evaluation nesting limit exceeded");
  if (!s_step(execution, &execution->script->nodes[i])) return false;
  ++execution->depth;
  bool ok = s_value_inner(execution, i, ldk_script_pin_root(pin), out);
  if (ok && pin >> 8u) ok = ldk_script_pin_value_get(out, pin, out);
  --execution->depth;
  return ok;
}

static bool s_value_inner(LDKScriptExecution *execution, u32 i, u32 pin, LDKFunctionValue *out)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  if (node->kind == LDK_SCRIPT_NODE_ON_EVENT)
  {
    if (!execution->event || execution->event_node != i ||
        pin < LDK_SCRIPT_PIN_EVENT_ARGUMENT ||
        pin - LDK_SCRIPT_PIN_EVENT_ARGUMENT >= execution->event->count)
      return s_node_error(execution, node, "event parameter read outside its handler");
    *out = execution->event->args[pin - LDK_SCRIPT_PIN_EVENT_ARGUMENT];
    return true;
  }
  if (node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT)
  {
    if (!execution->executed[i])
      return s_node_error(execution, node, "Success read before event emission");
    *out = s_values(execution, i)[0];
    return true;
  }
  u32 slot = node->kind == LDK_SCRIPT_NODE_FUNCTION ? pin - LDK_SCRIPT_PIN_FUNCTION_RESULT :
      ldk_script_node_is_collection(node->kind) && pin == LDK_SCRIPT_PIN_ARRAY_AUX ? 1u : 0u;
  if (slot >= LDK_FUNCTION_OUTPUT_CAPACITY) return false;
  if (node->kind == LDK_SCRIPT_NODE_VARIABLE_GET)
  {
    *out = execution->variables[execution->prepared->nodes[i].variable_index];
    return true;
  }
  if (execution->evaluated[i] == execution->evaluation_generation)
  {
    *out = s_values(execution, i)[slot];
    return true;
  }
  if (node->kind == LDK_SCRIPT_NODE_STRING)
  {
    *out = (LDKFunctionValue){.type = LDK_FIELD_STRING};
    memcpy(out->string, node->string, sizeof(out->string));
    return true;
  }
  if (node->kind == LDK_SCRIPT_NODE_FLOAT)
  {
    *out = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = node->value};
    return true;
  }
  const LDKScriptOperator *op = s_operator(node->kind);
  if (op || node->kind == LDK_SCRIPT_NODE_ADD)
  {
    if (!s_operator_value(execution, node, op, out)) return false;
    s_values(execution, i)[0] = *out;
    execution->evaluated[i] = execution->evaluation_generation;
    return true;
  }
  if (node->kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH || node->kind == LDK_SCRIPT_NODE_FOR_RANGE ||
      node->kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY ||
      node->kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT)
  {
    if (!execution->loop_active[i])
      return s_node_error(execution, node, "iterator output read outside its Body");
    *out = s_values(execution, i)[slot];
    return true;
  }
  if (ldk_script_node_is_collection(node->kind) || ldk_script_node_is_ui(node->kind))
  {
    if (!execution->executed[i]) return s_node_error(execution, node, "output read before execution");
    *out = s_values(execution, i)[slot];
    return true;
  }
  const LDKFunctionMeta *meta = execution->prepared->nodes[i].meta;
  if (!meta) return s_node_error(execution, node, "not a data node");
  if (meta->pure)
  {
    if (!s_invoke(execution, node, meta, s_values(execution, i))) return false;
    *out = s_values(execution, i)[slot];
    execution->evaluated[i] = execution->evaluation_generation;
    return true;
  }
  if (!execution->executed[i])
    return s_node_error(execution, node, "output read before function execution");
  *out = s_values(execution, i)[slot];
  return true;
}

#define S_SCRIPT_EXECUTION_BUDGET 100000u

static bool s_execute(LDKScriptExecution *execution, u32 i);
static bool s_execute_inner(LDKScriptExecution *execution, u32 i, u32 *next_pin);

static bool s_follow(LDKScriptExecution *execution, u32 i, u32 pin)
{
  const LDKPreparedScript *prepared = execution->prepared;
  const LDKPreparedScriptNode *node = &prepared->nodes[i];
  for (u32 j = 0; j < node->output_count; ++j)
  {
    const LDKPreparedScriptLink *link = &prepared->links[prepared->outputs[node->output_start + j]];
    if (link->from_pin == pin && !s_execute(execution, link->to)) return false;
  }
  return true;
}

/* Results from a prior iteration must not satisfy a read on a branch that
 * did not run this time. Walk only execution edges, not data dependencies. */
static void s_clear_body(LDKScriptExecution *execution, u32 i)
{
  const LDKPreparedScript *prepared = execution->prepared;
  u32 count = 0;
  const LDKPreparedScriptNode *root = &prepared->nodes[i];
  for (u32 j = 0; j < root->output_count; ++j)
  {
    const LDKPreparedScriptLink *link = &prepared->links[prepared->outputs[root->output_start + j]];
    if (link->from_pin == LDK_SCRIPT_PIN_EXEC_BODY && !execution->visited[link->to])
    {
      execution->visited[link->to] = true;
      execution->pending[count++] = link->to;
    }
  }
  for (u32 j = 0; j < count; ++j)
  {
    u32 index = execution->pending[j];
    const LDKPreparedScriptNode *node = &prepared->nodes[index];
    execution->executed[index] = false;
    for (u32 k = 0; k < node->output_count; ++k)
    {
      const LDKPreparedScriptLink *link = &prepared->links[prepared->outputs[node->output_start + k]];
      if (!execution->visited[link->to])
      {
        execution->visited[link->to] = true;
        execution->pending[count++] = link->to;
      }
    }
  }
  /* Only the nodes reached by this walk need their marks cleared. */
  for (u32 j = 0; j < count; ++j)
    execution->visited[execution->pending[j]] = false;
}

static bool s_step(LDKScriptExecution *execution, const LDKScriptNode *node)
{
  if (*execution->steps >= S_SCRIPT_EXECUTION_BUDGET)
    return s_node_error(execution, node, "execution budget exceeded");
  ++*execution->steps;
#ifdef LDK_EDITOR
  execution->debug_executed[node - execution->script->nodes] = execution->debug_tick;
#endif
  return true;
}

static bool s_loop_body(LDKScriptExecution *execution, u32 i, LDKFunctionValue value)
{
  if (!s_step(execution, &execution->script->nodes[i])) return false;
  s_clear_body(execution, i);
  s_invalidate_evaluated(execution);
  s_values(execution, i)[0] = value;
  execution->loop_active[i] = true;
  u32 pushed = 0;
  bool ok = true;
  if (s_ui_context())
  {
    bool array = execution->script->nodes[i].kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH;
    bool entity = !array && value.type == LDK_FIELD_ENTITY;
    u32 key = array ? s_values(execution, i)[1].uint32 :
        entity ? value.entity.index : (u32)value.int32;
    u32 keys[] = {execution->script->nodes[i].id, key, entity ? value.entity.version : 0u};
    for (; pushed < 3u; ++pushed)
      if (!s_ui_id_push(s_script_ui, keys[pushed])) { ok = false; break; }
    if (!ok) s_node_error(execution, &execution->script->nodes[i], "cannot allocate loop UI ID scope");
  }
  if (ok) ok = s_follow(execution, i, LDK_SCRIPT_PIN_EXEC_BODY);
  while (pushed) { ldk_ui_pop_id(s_script_ui); --pushed; }
  execution->loop_active[i] = false;
  return ok;
}

#define S_COLLECTION_ELEMENT_LIMIT 1048576u
#define S_COLLECTION_STORAGE_LIMIT (64u * 1024u * 1024u)

/* Collection elements occupy only their concrete value size, not the entire
 * LDKFunctionValue union. The token is never a pointer or a serialized ID. */
static size_t s_collection_stride(LDKTypeRef type)
{
  switch (LDK_TYPE_ELEMENT(type))
  {
#define X(type, member) case type: return sizeof(((LDKFunctionValue *)0)->member);
    S_COLLECTION_ELEMENT_TYPES(X)
#undef X
  default: return 0;
  }
}

static void *s_collection_payload(LDKFunctionValue *value)
{
  switch (value->type)
  {
#define X(type, member) case type: return &value->member;
    S_COLLECTION_ELEMENT_TYPES(X)
#undef X
  default: return NULL;
  }
}

static LDKScriptCollection *s_collection_find(const LDKFunctionValue *ref)
{
  if (!s_procedural_owner || !ref || !ref->uint64 || !s_collection_type_valid(ref->type)) return NULL;
  for (LDKScriptCollection *entry = s_procedural_owner->collections; entry; entry = entry->next)
    if (entry->id == ref->uint64 && entry->type == ref->type) return entry;
  return NULL;
}

static LDKFunctionValue s_collection_create(LDKTypeRef type)
{
  LDKFunctionValue result = {.type = type};
  if (!s_procedural_owner || !s_collection_type_valid(type) || s_collection_next_id == UINT64_MAX)
    return result;
  size_t stride = s_collection_stride(type);
  if (!stride) return result;
  LDKScriptCollection *entry = calloc(1, sizeof(*entry));
  if (!entry) return result;
  entry->values = x_array_create(stride, 0);
  if (!entry->values) { free(entry); return result; }
  entry->id = ++s_collection_next_id;
  entry->type = type;
  entry->stride = stride;
  /* XArray doubles its capacity; a power-of-two limit bounds backing bytes. */
  entry->limit = 1u;
  while (entry->limit < S_COLLECTION_ELEMENT_LIMIT &&
      (size_t)entry->limit * 2u * stride <= S_COLLECTION_STORAGE_LIMIT)
    entry->limit *= 2u;
  entry->next = s_procedural_owner->collections;
  s_procedural_owner->collections = entry;
  result.uint64 = entry->id;
  return result;
}

static bool s_collection_destroy(LDKScriptCollection *entry)
{
  if (!entry || !s_procedural_owner) return false;
  LDKScriptCollection **link = &s_procedural_owner->collections;
  while (*link && *link != entry) link = &(*link)->next;
  if (!*link) return false;
  *link = entry->next;
  x_array_destroy(entry->values);
  free(entry);
  return true;
}

static bool s_collection_value_valid(LDKScriptCollection *entry, LDKFunctionValue *value)
{
  return entry && value->type == LDK_TYPE_ELEMENT(entry->type) && s_collection_payload(value) &&
      (value->type != LDK_FIELD_STRING || memchr(value->string, 0, sizeof(value->string)));
}

static LDKFunctionValue s_collection_default(LDKTypeRef element)
{
  LDKFunctionValue value = {.type = element};
  if (s_reference_type(element)) (void)s_reference_initial(element, "", &value);
  return value;
}

static bool s_collection_foreach(LDKScriptExecution *execution, u32 i, LDKScriptCollection *entry)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  if (!entry) return s_node_error(execution, node, "invalid array reference");
  const u32 count = x_array_count(entry->values);
  const size_t stride = entry->stride;
  const LDKTypeRef element = LDK_TYPE_ELEMENT(entry->type);
  s_clear_body(execution, i);
  if (!count) return true;
  if (count > S_SCRIPT_EXECUTION_BUDGET - *execution->steps)
    return s_node_error(execution, node, "array iteration exceeds remaining execution budget");
  /* No borrowed storage survives execution of Body: it may resize or destroy
   * this very array. Snapshot values, not the objects referenced by handles. */
  size_t bytes = (size_t)count * stride;
  LDKScriptInstance *owner = s_procedural_owner;
  if (bytes > S_COLLECTION_STORAGE_LIMIT - owner->collection_snapshot_bytes)
    return s_node_error(execution, node, "array iteration snapshot budget exceeded");
  u8 *snapshot = malloc(bytes);
  if (!snapshot) return s_node_error(execution, node, "cannot allocate array iteration snapshot");
  owner->collection_snapshot_bytes += bytes;
  memcpy(snapshot, x_array_data(entry->values), bytes);
  bool ok = true;
  for (u32 j = 0; j < count; ++j)
  {
    LDKFunctionValue value = {.type = element};
    memcpy(s_collection_payload(&value), snapshot + (size_t)j * stride, stride);
    s_values(execution, i)[1] = (LDKFunctionValue){.type = LDK_FIELD_U32, .uint32 = j};
    if (!s_loop_body(execution, i, value)) { ok = false; break; }
  }
  free(snapshot);
  owner->collection_snapshot_bytes -= bytes;
  s_clear_body(execution, i);
  return ok;
}

static bool s_collection_execute(LDKScriptExecution *execution, u32 i)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  LDKFunctionValue *out = s_values(execution, i);
  if (node->kind == LDK_SCRIPT_NODE_ARRAY_CREATE)
  {
    out[0] = s_collection_create(node->variable_type);
    return out[0].uint64 != 0 || s_node_error(execution, node, "cannot create array");
  }
  LDKFunctionValue ref;
  if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &ref)) return false;
  LDKScriptCollection *entry = ref.type == node->variable_type ? s_collection_find(&ref) : NULL;
  if (node->kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH) return s_collection_foreach(execution, i, entry);
  LDKFunctionValue value, index;
  bool indexed = node->kind == LDK_SCRIPT_NODE_ARRAY_INSERT || node->kind == LDK_SCRIPT_NODE_ARRAY_REMOVE ||
      node->kind == LDK_SCRIPT_NODE_ARRAY_GET || node->kind == LDK_SCRIPT_NODE_ARRAY_SET;
  bool writes = node->kind == LDK_SCRIPT_NODE_ARRAY_INSERT || node->kind == LDK_SCRIPT_NODE_ARRAY_SET ||
      node->kind == LDK_SCRIPT_NODE_ARRAY_ADD;
  if (indexed && !s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_B, &index)) return false;
  if (writes && !s_input(execution, node, indexed ? LDK_SCRIPT_PIN_EXTRA_ARGUMENT : LDK_SCRIPT_PIN_FLOAT_B, &value)) return false;
  u32 count = entry ? x_array_count(entry->values) : 0u;
  u32 at = indexed ? index.uint32 : count;
  bool ok = false;
  switch (node->kind)
  {
  case LDK_SCRIPT_NODE_ARRAY_DESTROY: ok = s_collection_destroy(entry); break;
  case LDK_SCRIPT_NODE_ARRAY_IS_ALIVE: ok = entry != NULL; break;
  case LDK_SCRIPT_NODE_ARRAY_COUNT:
    out[0] = (LDKFunctionValue){.type = LDK_FIELD_U32, .uint32 = count};
    return true;
  case LDK_SCRIPT_NODE_ARRAY_CLEAR:
    if (entry) { x_array_clear(entry->values); ok = true; }
    break;
  case LDK_SCRIPT_NODE_ARRAY_ADD: case LDK_SCRIPT_NODE_ARRAY_INSERT:
    if (s_collection_value_valid(entry, &value) && at <= count && count < entry->limit)
      ok = (at == count ? x_array_add(entry->values, s_collection_payload(&value)) :
          x_array_insert(entry->values, s_collection_payload(&value), at)) == XARRAY_OK;
    break;
  case LDK_SCRIPT_NODE_ARRAY_REMOVE:
    if (entry && at < count) { x_array_delete_at(entry->values, at); ok = true; }
    break;
  case LDK_SCRIPT_NODE_ARRAY_GET:
    out[0] = s_collection_default(LDK_TYPE_ELEMENT(node->variable_type));
    ok = entry && at < count;
    if (ok) memcpy(s_collection_payload(&out[0]), x_array_get(entry->values, at), entry->stride);
    out[1] = (LDKFunctionValue){.type = LDK_FIELD_BOOL, .boolean = ok};
    return true;
  case LDK_SCRIPT_NODE_ARRAY_SET:
    if (s_collection_value_valid(entry, &value) && at < count)
    {
      memcpy(x_array_get(entry->values, at), s_collection_payload(&value), entry->stride);
      ok = true;
    }
    break;
  default: return s_node_error(execution, node, "unknown array operation");
  }
  out[0] = (LDKFunctionValue){.type = LDK_FIELD_BOOL, .boolean = ok};
  return true;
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
    if (!s_step(execution, node)) { ok = false; break; }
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
    ok = s_loop_body(execution, i, (LDKFunctionValue){.type = LDK_FIELD_ENTITY, .entity = entities[j]});
  }
  free(entities);
  return ok;
}

static bool s_execute(LDKScriptExecution *execution, u32 i)
{
  if (execution->depth >= S_SCRIPT_NESTING_LIMIT)
    return s_node_error(execution, &execution->script->nodes[i], "execution nesting limit exceeded");
  ++execution->depth;
  bool ok = true;
  const LDKPreparedScript *prepared = execution->prepared;
  for (;;)
  {
    u32 pin = LDK_SCRIPT_PIN_EXEC_OUT;
    if (!s_execute_inner(execution, i, &pin)) { ok = false; break; }
    const LDKPreparedScriptNode *node = &prepared->nodes[i];
    u32 next = 0, count = 0;
    for (u32 j = 0; j < node->output_count; ++j)
    {
      const LDKPreparedScriptLink *link = &prepared->links[prepared->outputs[node->output_start + j]];
      if (link->from_pin == pin)
      {
        next = link->to;
        ++count;
      }
    }
    if (count != 1u)
    {
      if (count) ok = s_follow(execution, i, pin);
      break;
    }
    i = next;
  }
  --execution->depth;
  return ok;
}

/* Containers own the body and unwind the native UI stack on every exit. */
static bool s_ui_execute(LDKScriptExecution *execution, u32 i)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  LDKUIContext *ui = s_ui_context();
  if (!ui) return s_node_error(execution, node, "Game UI nodes require Scene.UI");
  LDKFunctionValue args[4] = {0};
  const u32 pins[] = {LDK_SCRIPT_PIN_FLOAT_A, LDK_SCRIPT_PIN_FLOAT_B,
      LDK_SCRIPT_PIN_EXTRA_ARGUMENT, LDK_SCRIPT_PIN_EXTRA_ARGUMENT + 1u};
  for (u32 p = 0; p < 4u; ++p)
  {
    LDKTypeRef type;
    if (s_ui_pin_type(node->kind, pins[p], false, &type) &&
        !s_input(execution, node, pins[p], &args[p])) return false;
  }
  if (node->kind == LDK_SCRIPT_NODE_UI_WINDOW && ui->current_window)
    return s_node_error(execution, node, "nested UI windows are not supported");
  if ((node->kind == LDK_SCRIPT_NODE_UI_PANEL || node->kind == LDK_SCRIPT_NODE_UI_SCROLLVIEW ||
      node->kind == LDK_SCRIPT_NODE_UI_COMBO) && !ui->current_layout)
    return s_node_error(execution, node, "UI item requires an active window or layout");
  if (!s_ui_node_push(ui, node->id)) return s_node_error(execution, node, "cannot allocate UI ID scope");
  u32 layouts = x_array_ldk_ui_layout_count(ui->layout_stack);
  if (layouts + 4u >= LDK_UI_LAYOUT_STACK_CAPACITY)
  {
    s_ui_node_pop(ui);
    return s_node_error(execution, node, "UI layout nesting limit exceeded");
  }
  u32 windows = x_array_ldk_ui_window_stack_entry_count(ui->window_stack);
  u32 areas = x_array_ldk_ui_area_stack_entry_count(ui->area_stack);
  u32 scrolls = x_array_ldk_ui_scrollview_stack_entry_count(ui->scrollview_stack);
  LDKFontInstance *previous_font = ui->font;
  rgba32 previous_color = ui->theme.colors[LDK_UI_COLOR_TEXT];
  bool ok = true, body = true;
  LDKFunctionValue *out = s_values(execution, i);
  switch (node->kind)
  {
  case LDK_SCRIPT_NODE_UI_WINDOW:
  {
    Vec4 rect = args[1].vec4;
    if (!isfinite(rect.x) || !isfinite(rect.y) || !isfinite(rect.z) || !isfinite(rect.w) ||
        rect.z <= 0.0f || rect.w <= 0.0f) { ok = false; break; }
    u32 flags = args[2].boolean ? LDK_UI_WINDOW_TITLE_BAR : LDK_UI_WINDOW_NONE;
    flags |= args[3].boolean ? LDK_UI_WINDOW_NO_BG : LDK_UI_WINDOW_BORDER;
    ldk_ui_begin_window_fixed(ui, args[0].string, (LDKUIRect){rect.x, rect.y, rect.z, rect.w}, flags);
    ok = x_array_ldk_ui_window_stack_entry_count(ui->window_stack) == windows + 1u &&
        x_array_ldk_ui_layout_count(ui->layout_stack) == layouts + 1u;
    break;
  }
  case LDK_SCRIPT_NODE_UI_HORIZONTAL:
    ldk_ui_begin_horizontal(ui);
    ok = x_array_ldk_ui_layout_count(ui->layout_stack) == layouts + 1u;
    break;
  case LDK_SCRIPT_NODE_UI_VERTICAL:
    ldk_ui_begin_vertical(ui);
    ok = x_array_ldk_ui_layout_count(ui->layout_stack) == layouts + 1u;
    break;
  case LDK_SCRIPT_NODE_UI_PANEL:
    body = ldk_ui_begin_area(ui, args[0].string, args[1].boolean);
    *out = (LDKFunctionValue){.type = LDK_FIELD_BOOL, .boolean = body};
    ok = x_array_ldk_ui_area_stack_entry_count(ui->area_stack) == areas + 1u &&
        (!body || x_array_ldk_ui_layout_count(ui->layout_stack) == layouts + 1u);
    break;
  case LDK_SCRIPT_NODE_UI_SCROLLVIEW:
  {
    Vec2 p = args[0].vec2;
    if (!isfinite(p.x) || !isfinite(p.y)) { ok = false; break; }
    u32 flags = LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED;
    if (args[1].boolean) flags |= LDK_UI_SCROLL_HORIZONTAL;
    LDKUIPoint next = ldk_ui_begin_scrollview(ui, (LDKUIPoint){p.x, p.y}, flags);
    *out = (LDKFunctionValue){.type = LDK_FIELD_VEC2, .vec2 = {next.x, next.y}};
    ok = x_array_ldk_ui_scrollview_stack_entry_count(ui->scrollview_stack) == scrolls + 1u;
    break;
  }
  case LDK_SCRIPT_NODE_UI_FONT:
  {
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    LDKAssetFontData *font = assets ? ldk_asset_manager_font_get(assets, args[0].font) : NULL;
    float height = args[1].f32;
    if (!font || !font->face || !isfinite(height) || height < 6.0f || height > 96.0f)
    { ok = false; break; }
    LDKFontInstance *instance = ldk_ttf_get_instance(font->face, height, NULL);
    if (!instance) { ok = false; break; }
    ui->font = instance;
    break;
  }
  case LDK_SCRIPT_NODE_UI_TEXT_COLOR:
    ui->theme.colors[LDK_UI_COLOR_TEXT] = args[0].uint32;
    break;
  case LDK_SCRIPT_NODE_UI_COMBO:
  {
    LDKScriptCollection *entry = s_collection_find(&args[0]);
    u32 count = entry ? x_array_count(entry->values) : 0u;
    /* UI list limit is independent of the collection storage limit. */
    if (!entry || count > 4096u) { ok = false; break; }
    u32 selected = args[1].uint32;
    if (count)
    {
      const char **items = malloc((size_t)count * sizeof(*items));
      if (!items) { ok = false; break; }
      for (u32 j = 0; j < count; ++j) items[j] = x_array_get(entry->values, j);
      if (selected >= count) selected = 0;
      selected = ldk_ui_combo_box(ui, items, count, selected);
      free(items);
    }
    else selected = UINT32_MAX;
    *out = (LDKFunctionValue){.type = LDK_FIELD_U32, .uint32 = selected};
    body = false;
    break;
  }
  default: ok = false; break;
  }
  /* A style scope has no layout item of its own. Do not leak its ID override
   * into the first child's invocation. The ID scope itself remains active. */
  ui->stable_next_item_id = false;
  execution->executed[i] = ok;
  if (node->kind != LDK_SCRIPT_NODE_UI_COMBO) s_clear_body(execution, i);
  if (ok && body)
  {
    ok = s_follow(execution, i, LDK_SCRIPT_PIN_EXEC_BODY);
    ui->has_next_width = ui->has_next_height = false;
    ui->has_next_min_size = ui->has_next_weight = false;
    ui->next_disabled = ui->next_focus = false;
  }
  /* End only scopes that were actually opened. A failed Body cannot leave
   * the parent window or layout unbalanced. */
  switch (node->kind)
  {
  case LDK_SCRIPT_NODE_UI_WINDOW:
    if (x_array_ldk_ui_window_stack_entry_count(ui->window_stack) > windows) ldk_ui_end_window(ui);
    break;
  case LDK_SCRIPT_NODE_UI_HORIZONTAL:
    if (x_array_ldk_ui_layout_count(ui->layout_stack) > layouts) ldk_ui_end_horizontal(ui);
    break;
  case LDK_SCRIPT_NODE_UI_VERTICAL:
    if (x_array_ldk_ui_layout_count(ui->layout_stack) > layouts) ldk_ui_end_vertical(ui);
    break;
  case LDK_SCRIPT_NODE_UI_PANEL:
    if (x_array_ldk_ui_area_stack_entry_count(ui->area_stack) > areas) ldk_ui_end_area(ui);
    break;
  case LDK_SCRIPT_NODE_UI_SCROLLVIEW:
    if (x_array_ldk_ui_scrollview_stack_entry_count(ui->scrollview_stack) > scrolls) ldk_ui_end_scrollview(ui);
    break;
  default: break;
  }
  ui->font = previous_font;
  ui->theme.colors[LDK_UI_COLOR_TEXT] = previous_color;
  s_ui_node_pop(ui);
  if (ok) return true;
  if (execution->result && execution->result->error[0]) return false;
  return s_node_error(execution, node, "invalid UI scope arguments or unavailable native UI scope");
}

static bool s_execute_inner(LDKScriptExecution *execution, u32 i, u32 *next_pin)
{
  const LDKScriptNode *node = &execution->script->nodes[i];
  if (!s_step(execution, node)) return false;
  s_invalidate_evaluated(execution);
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
    execution->variables[execution->prepared->nodes[i].variable_index] = value;
  }
  else if (node->kind == LDK_SCRIPT_NODE_SEQUENCE)
  {
    u32 count = node->sequence_count ? node->sequence_count : 2u;
    for (u32 p = 0; p < count; ++p)
      if (!s_follow(execution, i, LDK_SCRIPT_PIN_SEQUENCE_FIRST + p)) return false;
    *next_pin = 0;
  }
  else if (node->kind == LDK_SCRIPT_NODE_BRANCH)
  {
    LDKFunctionValue condition;
    if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &condition)) return false;
    *next_pin = condition.boolean ? LDK_SCRIPT_PIN_EXEC_OUT : LDK_SCRIPT_PIN_EXEC_FALSE;
    return true;
  }
  else if (ldk_script_node_is_ui(node->kind))
  {
    if (!s_ui_execute(execution, i)) return false;
  }
  else if (ldk_script_node_is_collection(node->kind))
  {
    if (!s_collection_execute(execution, i)) return false;
    execution->executed[i] = true;
  }
  else if (node->kind == LDK_SCRIPT_NODE_FOR_RANGE)
  {
    LDKFunctionValue first, end;
    if (!s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_A, &first) ||
        !s_input(execution, node, LDK_SCRIPT_PIN_FLOAT_B, &end)) return false;
    s_clear_body(execution, i);
    for (i32 index = first.int32; index < end.int32; ++index)
      if (!s_loop_body(execution, i, (LDKFunctionValue){.type = LDK_FIELD_I32, .int32 = index})) return false;
    s_clear_body(execution, i);
  }
  else if (node->kind == LDK_SCRIPT_NODE_FOR_EACH_ENTITY || node->kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT)
  {
    s_clear_body(execution, i);
    if (!s_for_each_entity(execution, i)) return false;
    s_clear_body(execution, i);
  }
  else if (node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT)
  {
    const LDKFunctionMeta *meta = execution->prepared->nodes[i].meta;
    if (!meta) return s_node_error(execution, node, "unknown event or changed signature");
    LDKFunctionValue *args = s_args(execution, i);
    if (!s_arguments(execution, node, meta, args)) return false;
    /* Success means queued, not delivered. The Event System owns the copy
     * and dispatches it at the next safe simulation boundary. */
    bool success = ldk_event_emit(meta->name, meta->signature, args, meta->parameter_count);
    s_values(execution, i)[0] = (LDKFunctionValue){.type = LDK_FIELD_BOOL, .boolean = success};
    execution->executed[i] = true;
  }
  else if (node->kind == LDK_SCRIPT_NODE_FUNCTION)
  {
    const LDKFunctionMeta *meta = execution->prepared->nodes[i].meta;
    if (!meta || meta->pure || !s_invoke(execution, node, meta, s_values(execution, i))) return false;
    execution->executed[i] = true;
  }
  return true;
}

static LDKScriptInstance *s_instance_create(const LDKScript *script,
    LDKScriptResult *result, u32 scene_script_index)
{
  if (!ldk_script_validate(script, result)) return NULL;
  LDKScriptInstance *instance = calloc(1, sizeof(*instance));
  if (!instance)
  {
    s_error(result, "Cannot allocate script instance.");
    return NULL;
  }
  LDKScriptExecution *execution = &instance->execution;
  if (!ldk_script_copy(&instance->script, script) ||
      !s_prepare(&instance->script, &instance->prepared)) goto allocation_failed;
  execution->prepared = &instance->prepared;
  if (instance->prepared.value_count)
  {
    execution->values = calloc(instance->prepared.value_count, sizeof(*execution->values));
    if (!execution->values) goto allocation_failed;
  }
  if (instance->prepared.argument_count)
  {
    execution->arguments = calloc(instance->prepared.argument_count, sizeof(*execution->arguments));
    if (!execution->arguments) goto allocation_failed;
  }
  if (script->variable_count)
  {
    instance->variables = calloc(script->variable_count, sizeof(*instance->variables));
    if (!instance->variables) goto allocation_failed;
  }
  if (script->node_count)
  {
    execution->executed = calloc(script->node_count, sizeof(*execution->executed));
    execution->evaluated = calloc(script->node_count, sizeof(*execution->evaluated));
    execution->loop_active = calloc(script->node_count, sizeof(*execution->loop_active));
    execution->visited = calloc(script->node_count, sizeof(*execution->visited));
    execution->pending = calloc(script->node_count, sizeof(*execution->pending));
#ifdef LDK_EDITOR
    execution->debug_executed = calloc(script->node_count, sizeof(*execution->debug_executed));
    execution->debug_error = calloc(script->node_count, sizeof(*execution->debug_error));
    execution->debug_tick = 1u;
    if (!execution->debug_executed || !execution->debug_error) goto allocation_failed;
#endif
    if (!execution->executed || !execution->evaluated || !execution->loop_active || !execution->visited ||
        !execution->pending) goto allocation_failed;
  }
  execution->script = &instance->script;
  execution->variables = instance->variables;
  for (u32 i = 0; i < script->variable_count; ++i)
  {
    const LDKScriptVariable *variable = &script->variables[i];
    const LDKSceneScriptValue *override = scene_script_index != UINT32_MAX ?
        ldk_scene_script_value_get(scene_script_index, variable->id) : NULL;
    LDKScriptVariable initial = *variable;
    if (variable->type == LDK_FIELD_ENTITY)
    {
      /* Without an explicit scene binding, an entity variable is null. */
      LDKEntity entity = override && override->type == LDK_FIELD_ENTITY ?
          override->entity : x_handle_null();
      instance->variables[i] = (LDKFunctionValue){.type = LDK_FIELD_ENTITY,
          .entity = !x_handle_is_null(entity) && ldk_ecs_entity_is_alive(entity) ?
              entity : x_handle_null()};
      continue;
    }
    if (override && override->type == variable->type)
      snprintf(initial.initial, sizeof(initial.initial), "%s", override->value);
    if (!s_variable_runtime_initial(&initial, &instance->variables[i]))
    {
      if (result) snprintf(result->error, sizeof(result->error),
          "Cannot initialize variable '%s'. Check its entity/asset reference or initial value.",
          script->variables[i].name);
      ldk_script_instance_destroy(instance);
      return NULL;
    }
  }
  return instance;

allocation_failed:
  ldk_script_instance_destroy(instance);
  s_error(result, "Cannot allocate script instance storage.");
  return NULL;
}

LDKScriptInstance *ldk_script_instance_create(const LDKScript *script, LDKScriptResult *result)
{
  return s_instance_create(script, result, UINT32_MAX);
}

void ldk_script_instance_destroy(LDKScriptInstance *instance)
{
  if (!instance || instance->executing) return;
  LDKScriptExecution *execution = &instance->execution;
  free(execution->values);
  free(execution->arguments);
  free(execution->executed);
  free(execution->evaluated);
  free(execution->loop_active);
  free(execution->visited);
  free(execution->pending);
#ifdef LDK_EDITOR
  free(execution->debug_executed);
  free(execution->debug_error);
#endif
  s_procedural_clear(instance);
  free(instance->variables);
  s_prepared_clear(&instance->prepared);
  ldk_script_clear(&instance->script);
  free(instance);
}

static bool s_instance_dispatch(LDKScriptInstance *instance,
    const LDKTypedEvent *event, LDKScriptResult *result)
{
  if (result) result->error[0] = 0;
  if (!instance || instance->executing)
    return s_error(result, "Invalid or reentrant script instance execution.");
  instance->executing = true;
  LDKScriptInstance *previous_owner = s_procedural_owner;
  s_procedural_owner = instance;
  bool starting = !strcmp(event->name, LDK_EVENT_SCENE_START_NAME);
  u32 local_steps = 0;
  u32 *steps = instance->tick_budget_active ? &instance->tick_steps : &local_steps;
  bool ok = true;
  const LDKScript *script = &instance->script;
  for (u32 entry = 0; entry < instance->prepared.entry_count; ++entry)
  {
    u32 i = instance->prepared.entries[entry];
    const LDKFunctionMeta *meta = instance->prepared.nodes[i].meta;
    if (meta->signature != event->signature || strcmp(meta->name, event->name)) continue;
    LDKScriptExecution *execution = &instance->execution;
    /* Keep allocated storage; only validity state must be reset. Outputs
     * cannot be read before their producer executes/evaluates this entry. */
    memset(execution->executed, 0, (size_t)script->node_count * sizeof(*execution->executed));
    s_invalidate_evaluated(execution);
    memset(execution->loop_active, 0, (size_t)script->node_count * sizeof(*execution->loop_active));
    execution->depth = 0;
    LDKScriptResult entry_result = {0};
    execution->result = &entry_result;
    execution->steps = steps;
    execution->event_node = i;
    execution->event = event;
    bool ui_entry = s_ui_context() != NULL && !strcmp(event->name, LDK_EVENT_SCENE_UI_NAME);
    bool pushed = !ui_entry || s_ui_id_push(s_script_ui, script->nodes[i].id);
    bool executed = pushed ? s_execute(execution, i) :
        s_node_error(execution, &script->nodes[i], "cannot allocate UI entry scope");
    if (ui_entry && pushed)
    {
      ldk_ui_pop_id(s_script_ui);
      s_script_ui->has_next_width = s_script_ui->has_next_height = false;
      s_script_ui->has_next_min_size = s_script_ui->has_next_weight = false;
      s_script_ui->next_disabled = s_script_ui->next_focus = false;
    }
    execution->event = NULL;
    execution->result = NULL;
    execution->steps = NULL;
    /* Independent entry points all receive the notification, even if a
     * preceding entry point fails. Preserve the first diagnostic. */
    if (!executed)
    {
      if (ok && result) *result = entry_result;
      ok = false;
      if (starting || *steps >= S_SCRIPT_EXECUTION_BUDGET) break;
    }
  }
  s_procedural_owner = previous_owner;
  instance->executing = false;
  return ok;
}

/* Lifecycle hooks are engine-owned boundaries, not queued gameplay events.
 * The same interpreter dispatches their OnEvent entry points. */
static bool s_lifecycle_executing;

bool ldki_script_lifecycle_is_executing(void)
{
  return s_lifecycle_executing;
}

static bool s_instance_lifecycle(LDKScriptInstance *instance,
    const char *name, float delta_time, LDKScriptResult *result)
{
  const LDKFunctionMeta *meta = ldki_event_lifecycle_metadata_find(name);
  if (!instance || !meta || s_lifecycle_executing)
    return s_error(result, "Invalid or reentrant scene lifecycle event.");
  LDKTypedEvent event = {.signature = meta->signature, .count = meta->parameter_count};
  snprintf(event.name, sizeof(event.name), "%s", meta->name);
  if (event.count)
    event.args[0] = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = delta_time};
  s_lifecycle_executing = true;
  bool ok = s_instance_dispatch(instance, &event, result);
  s_lifecycle_executing = false;
  return ok;
}

static LDKScriptTimer **s_timer_find(LDKScriptInstance *instance, u64 id)
{
  if (!instance || !id) return NULL;
  for (LDKScriptTimer **link = &instance->timers; *link; link = &(*link)->next)
    if ((*link)->id == id) return link;
  return NULL;
}

static void s_timer_remove(LDKScriptInstance *instance, LDKScriptTimer **link)
{
  LDKScriptTimer *timer = *link;
  *link = timer->next;
  free(timer);
  --instance->timer_count;
}

u64 ldk_script_timer_start(float seconds, bool repeat, const char *tag)
{
  LDKScriptInstance *instance = s_procedural_owner;
  if (!instance || instance->timer_count >= S_SCRIPT_TIMER_LIMIT ||
      s_timer_next_id == UINT64_MAX || !isfinite(seconds) || seconds <= 0.0f ||
      !tag || strlen(tag) >= LDK_FUNCTION_STRING_CAPACITY) return 0;
  LDKScriptTimer *timer = calloc(1, sizeof(*timer));
  if (!timer) return 0;
  timer->id = ++s_timer_next_id;
  timer->interval = timer->remaining = seconds;
  timer->repeat = repeat;
  memcpy(timer->tag, tag, strlen(tag) + 1u);
  timer->next = instance->timers;
  instance->timers = timer;
  ++instance->timer_count;
  return timer->id;
}

bool ldk_script_timer_cancel(u64 timer)
{
  LDKScriptTimer **link = s_timer_find(s_procedural_owner, timer);
  if (!link) return false;
  s_timer_remove(s_procedural_owner, link);
  return true;
}

bool ldk_script_timer_pause(u64 timer)
{
  LDKScriptTimer **link = s_timer_find(s_procedural_owner, timer);
  if (!link) return false;
  (*link)->paused = true;
  return true;
}

bool ldk_script_timer_resume(u64 timer)
{
  LDKScriptTimer **link = s_timer_find(s_procedural_owner, timer);
  if (!link) return false;
  (*link)->paused = false;
  return true;
}

bool ldk_script_timer_is_alive(u64 timer)
{
  return s_timer_find(s_procedural_owner, timer) != NULL;
}

bool ldk_script_timer_is_paused(u64 timer)
{
  LDKScriptTimer **link = s_timer_find(s_procedural_owner, timer);
  return link && (*link)->paused;
}

float ldk_script_timer_remaining(u64 timer)
{
  LDKScriptTimer **link = s_timer_find(s_procedural_owner, timer);
  return link && (*link)->remaining > 0.0 ? (float)(*link)->remaining : 0.0f;
}

/* Called once at the beginning of a simulation tick, before any callbacks.
 * A timer created by an event or Scene.Update starts aging next tick. */
static void s_instance_timers_advance(LDKScriptInstance *instance, float delta_time)
{
  if (!instance || !isfinite(delta_time) || delta_time < 0.0f) return;
  for (LDKScriptTimer *timer = instance->timers; timer; timer = timer->next)
    if (!timer->paused) timer->remaining -= (double)delta_time;
}

/* Due timers are a private pending queue. Select the earliest deadline, with
 * creation order breaking ties. Never keep a pointer across dispatch: a
 * handler may cancel, pause, or create any timer owned by this instance. */
static bool s_instance_timer_dispatch(LDKScriptInstance *instance, LDKScriptResult *result)
{
  if (result) result->error[0] = 0;
  if (!instance || !instance->started || instance->executing || s_lifecycle_executing)
    return false;
  LDKScriptTimer **due = NULL;
  for (LDKScriptTimer **link = &instance->timers; *link; link = &(*link)->next)
  {
    LDKScriptTimer *timer = *link;
    if (timer->paused || timer->remaining > 0.0) continue;
    if (!due || timer->remaining < (*due)->remaining ||
        (timer->remaining == (*due)->remaining && timer->id < (*due)->id)) due = link;
  }
  if (!due) return false;
  const LDKFunctionMeta *meta = ldki_event_lifecycle_metadata_find(LDK_EVENT_TIMER_ELAPSED_NAME);
  if (!meta) return false;
  LDKScriptTimer *timer = *due;
  LDKTypedEvent event = {.signature = meta->signature, .count = 2u};
  snprintf(event.name, sizeof(event.name), "%s", meta->name);
  event.args[0] = (LDKFunctionValue){.type = LDK_FIELD_U64, .uint64 = timer->id};
  event.args[1].type = LDK_FIELD_STRING;
  memcpy(event.args[1].string, timer->tag, strlen(timer->tag) + 1u);
  if (timer->repeat)
    timer->remaining = timer->interval - fmod(-timer->remaining, timer->interval);
  else
    s_timer_remove(instance, due);
  s_lifecycle_executing = true;
  if (!s_instance_dispatch(instance, &event, result) && result && !result->error[0])
    s_error(result, "Timer handler failed.");
  s_lifecycle_executing = false;
  return true;
}

bool ldk_script_instance_update(LDKScriptInstance *instance, float delta_time,
    LDKScriptResult *result)
{
  if (result) result->error[0] = 0;
  if (!instance || !instance->started || instance->executing || s_lifecycle_executing ||
      instance->tick_budget_active || !isfinite(delta_time) || delta_time < 0.0f)
    return s_error(result, "Invalid or reentrant script instance update.");
  s_instance_timers_advance(instance, delta_time);
  instance->tick_steps = 0;
  instance->tick_budget_active = true;
#ifdef LDK_EDITOR
  ++instance->execution.debug_tick;
#endif
  bool ok = true;
  for (u32 i = 0; i < S_SCRIPT_TIMER_DISPATCH_LIMIT && instance->tick_steps < S_SCRIPT_EXECUTION_BUDGET; ++i)
  {
    LDKScriptResult timer_result = {0};
    if (!s_instance_timer_dispatch(instance, &timer_result)) break;
    if (timer_result.error[0])
    {
      if (ok && result) *result = timer_result;
      ok = false;
    }
  }
  instance->tick_budget_active = false;
  LDKScriptResult update_result = {0};
  if (!s_instance_lifecycle(instance, LDK_EVENT_SCENE_UPDATE_NAME, delta_time, &update_result))
  {
    if (ok && result) *result = update_result;
    ok = false;
  }
  return ok;
}

bool ldk_script_instance_start(LDKScriptInstance *instance, LDKScriptResult *result)
{
  if (!instance || instance->started)
    return s_error(result, "Script instance already started or invalid.");
  instance->started = s_instance_lifecycle(instance, LDK_EVENT_SCENE_START_NAME, 0.0f, result);
  return instance->started;
}

bool ldk_script_instance_event(LDKScriptInstance *instance,
    const LDKTypedEvent *event, LDKScriptResult *result)
{
  if (!instance || !instance->started || !event ||
      !memchr(event->name, 0, sizeof(event->name)) ||
      event->count > LDK_FUNCTION_PARAMETER_CAPACITY)
    return s_error(result, "Invalid event or inactive script instance.");
  const LDKFunctionMeta *meta = ldk_event_metadata_find(event->name);
  if (!ldk_event_metadata_can_emit(meta) || meta->signature != event->signature ||
      meta->parameter_count != event->count)
    return s_error(result, "Unknown, receive-only event or changed event signature.");
  for (u32 i = 0; i < event->count; ++i)
    if (event->args[i].type != meta->parameters[i].type ||
        (event->args[i].type == LDK_FIELD_STRING &&
         !memchr(event->args[i].string, 0, sizeof(event->args[i].string))))
      return s_error(result, "Invalid event argument.");
  return s_instance_dispatch(instance, event, result);
}

bool ldk_script_scene_start(const LDKScript *script, LDKScriptResult *result)
{
  LDKScriptInstance *instance = ldk_script_instance_create(script, result);
  if (!instance) return false;
  bool ok = ldk_script_instance_start(instance, result);
  ldk_script_instance_destroy(instance);
  return ok;
}

static LDKScriptInstance *s_scene_scripts[LDK_SCENE_SCRIPT_CAPACITY];
static u32 s_scene_script_count;
static u32 s_scene_timer_cursor;
static bool s_scene_script_transition;

static bool s_scene_scripts_busy(void)
{
  if (s_scene_script_transition || s_lifecycle_executing) return true;
  for (u32 i = 0; i < s_scene_script_count; ++i)
    if (s_scene_scripts[i]->executing) return true;
  return false;
}
static LDKScript *s_play_override;
static LDKAssetPath s_play_override_path;
static LDKAssetPath s_play_scene_path;

bool ldk_script_play_scene_path_set(const char *path)
{
  s_play_scene_path = (LDKAssetPath){0};
  if (!path) return true;
  size_t length = strlen(path);
  char logical[LDK_ASSET_PATH_MAX_LENGTH + 1u];
  if (length >= sizeof(logical)) return false;
  for (size_t i = 0; i <= length; ++i)
    logical[i] = path[i] == '\\' ? '/' : path[i];
  return ldk_asset_path_set(&s_play_scene_path, logical);
}

void ldk_script_play_override_clear(void)
{
  ldk_script_clear(s_play_override);
  free(s_play_override);
  s_play_override = NULL;
  s_play_override_path = (LDKAssetPath){0};
  s_play_scene_path = (LDKAssetPath){0};
}

bool ldk_script_play_override_set(const char *reference,
    const LDKScript *script, LDKScriptResult *result)
{
  const LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath path = {0};
  if (!reference || !reference[0] || !source ||
      !ldk_asset_source_reference_resolve(source, reference, &path))
    return s_error(result, "Cannot resolve Play script reference.");
  if (!ldk_script_validate(script, result)) return false;

  LDKScript *snapshot = calloc(1, sizeof(*snapshot));
  if (!snapshot || !ldk_script_copy(snapshot, script))
  {
    free(snapshot);
    return s_error(result, "Cannot allocate Play script snapshot.");
  }
  ldk_script_play_override_clear();
  s_play_override = snapshot;
  s_play_override_path = path;
  return true;
}

static const LDKScript *s_play_override_find(const char *reference)
{
  if (!s_play_override) return NULL;
  const LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath path = {0};
  if (!source || !ldk_asset_source_reference_resolve(source, reference, &path) ||
      strcmp(path.buf, s_play_override_path.buf) != 0)
    return NULL;
  return s_play_override;
}

static bool s_scene_script_event(const LDKEvent *event, void *user)
{
  (void)user;
  const LDKTypedEvent *payload = ldk_event_typed_get(event);
  if (payload && ldk_game_instance_is_started())
    for (u32 i = 0; i < s_scene_script_count; ++i)
    {
      LDKScriptResult result = {0};
      if (!ldk_script_instance_event(s_scene_scripts[i], payload, &result))
        ldk_log_error("[Script] Event '%s': %s\n", payload->name, result.error);
      if (ldki_engine_game_stop_requested()) break;
    }
  return false;
}

void ldki_script_current_scene_tick_begin(float delta_time)
{
  s_scene_timer_cursor = 0;
  for (u32 i = 0; i < s_scene_script_count; ++i)
  {
    LDKScriptInstance *instance = s_scene_scripts[i];
    s_instance_timers_advance(instance, delta_time);
    instance->tick_steps = 0;
#ifdef LDK_EDITOR
    ++instance->execution.debug_tick;
#endif
    instance->tick_budget_active = true;
  }
}

bool ldki_script_current_scene_tick_can_dispatch(void)
{
  /* Do not partially deliver a queued broadcast to only some instances. */
  for (u32 i = 0; i < s_scene_script_count; ++i)
    if (s_scene_scripts[i]->tick_steps >= S_SCRIPT_EXECUTION_BUDGET) return false;
  return true;
}

bool ldki_script_current_scene_timer_dispatch(void)
{
  for (u32 i = 0; i < s_scene_script_count; ++i)
  {
    u32 index = (s_scene_timer_cursor + i) % s_scene_script_count;
    LDKScriptInstance *instance = s_scene_scripts[index];
    if (!instance->tick_budget_active || instance->tick_steps >= S_SCRIPT_EXECUTION_BUDGET) continue;
    LDKScriptResult result = {0};
    bool dispatched = s_instance_timer_dispatch(instance, &result);
    if (result.error[0]) ldk_log_error("[Script] Timer.Elapsed: %s\n", result.error);
    if (dispatched)
    {
      s_scene_timer_cursor = (index + 1u) % s_scene_script_count;
      return true;
    }
  }
  return false;
}

void ldki_script_current_scene_tick_end(void)
{
  for (u32 i = 0; i < s_scene_script_count; ++i)
    s_scene_scripts[i]->tick_budget_active = false;
}

void ldki_script_current_scene_update(float delta_time)
{
  for (u32 i = 0; i < s_scene_script_count; ++i)
  {
    LDKScriptResult result = {0};
    if (!s_instance_lifecycle(s_scene_scripts[i], LDK_EVENT_SCENE_UPDATE_NAME, delta_time, &result))
      ldk_log_error("[Script] Scene.Update: %s\n", result.error);
    if (ldki_engine_game_stop_requested()) break;
  }
}

static bool s_scene_instance_has_ui(const LDKScriptInstance *instance)
{
  for (u32 entry = 0; entry < instance->prepared.entry_count; ++entry)
  {
    u32 i = instance->prepared.entries[entry];
    if (!strcmp(instance->prepared.nodes[i].meta->name, LDK_EVENT_SCENE_UI_NAME)) return true;
  }
  return false;
}

bool ldki_script_current_scene_has_ui(void)
{
  for (u32 i = 0; i < s_scene_script_count; ++i)
    if (s_scene_instance_has_ui(s_scene_scripts[i])) return true;
  return false;
}

bool ldk_script_instance_ui(LDKScriptInstance *instance, LDKUIContext *ui,
    float delta_time, LDKScriptResult *result)
{
  if (!instance || !instance->started || instance->executing || !ui || !ui->id_stack ||
      !ui->frame_index || s_script_ui || !isfinite(delta_time) || delta_time < 0.0f)
    return s_error(result, "Invalid or reentrant script UI frame.");
  s_script_ui = ui;
  s_script_ui_owner = instance;
  if (!instance->ui_namespace)
  {
    instance->ui_namespace = ++s_ui_next_namespace;
    /* Unique namespaces isolate controls without clearing another script's focus. */
  }
  u32 keys[] = {0x53435255u, (u32)instance->ui_namespace, (u32)(instance->ui_namespace >> 32)};
  u32 pushed = 0;
  for (; pushed < 3u; ++pushed)
    if (!s_ui_id_push(ui, keys[pushed])) break;
  bool ok = pushed == 3u ? s_instance_lifecycle(instance, LDK_EVENT_SCENE_UI_NAME, delta_time, result) :
      s_error(result, "Cannot allocate UI instance ID scope.");
  while (pushed) { ldk_ui_pop_id(ui); --pushed; }
  s_script_ui_owner = NULL;
  s_script_ui = NULL;
  return ok;
}

void ldki_script_current_scene_ui(LDKUIContext *ui, float delta_time)
{
  for (u32 i = 0; i < s_scene_script_count; ++i)
  {
    LDKScriptInstance *instance = s_scene_scripts[i];
    if (!s_scene_instance_has_ui(instance)) continue;
    LDKScriptResult result = {0};
#ifdef LDK_EDITOR
    ++instance->execution.debug_tick;
#endif
    if (!ldk_script_instance_ui(instance, ui, delta_time, &result))
      ldk_log_error("[Script] Scene.UI: %s\n", result.error);
    if (ldki_engine_game_stop_requested()) break;
  }
}

static void s_scene_scripts_clear(void)
{
  LDKEventQueue *queue = ldk_module_get(LDK_MODULE_EVENT);
  ldk_event_handler_remove(queue, s_scene_script_event);
  ldki_script_ui_capture_set(false, false);
  /* Run all Stop callbacks before destroying any instance-owned resources. */
  for (u32 i = s_scene_script_count; i > 0; --i)
  {
    LDKScriptInstance *instance = s_scene_scripts[i - 1u];
    LDKScriptResult result = {0};
    if (instance->started && !s_instance_lifecycle(instance, LDK_EVENT_SCENE_STOP_NAME, 0.0f, &result))
      ldk_log_error("[Script] Scene.Stop: %s\n", result.error);
  }
  while (s_scene_script_count)
  {
    u32 i = --s_scene_script_count;
    ldk_script_instance_destroy(s_scene_scripts[i]);
    s_scene_scripts[i] = NULL;
  }
  s_scene_timer_cursor = 0;
}

void ldk_script_current_scene_stop(void)
{
  if (!s_scene_script_count || s_scene_scripts_busy()) return;
  s_scene_script_transition = true;
  s_scene_scripts_clear();
  s_scene_script_transition = false;
}

bool ldk_script_current_scene_start(void)
{
  if (s_scene_scripts_busy()) return false;
  ldk_script_current_scene_stop();
  if (ldk_scene_manager_current(ldk_module_get(LDK_MODULE_SCENE_MANAGER)))
    s_play_scene_path = (LDKAssetPath){0};
  const LDKSceneProperties *properties = ldk_scene_properties_get();
  if (!properties || !properties->script_count) return true;
  if (properties->script_count > LDK_SCENE_SCRIPT_CAPACITY) return false;
  const LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath paths[LDK_SCENE_SCRIPT_CAPACITY] = {0};
  LDKScriptResult result = {0};
  u32 count = properties->script_count;
  s_scene_script_transition = true;
  /* Prepare every graph before executing any Start callback. */
  for (u32 i = 0; i < count; ++i)
  {
    const char *reference = properties->scripts[i].buf;
    if (!source || !ldk_asset_source_reference_resolve(source, reference, &paths[i]))
    {
      s_error(&result, "Cannot resolve scene script reference.");
      goto failed;
    }
    for (u32 j = 0; j < i; ++j)
      if (!strcmp(paths[i].buf, paths[j].buf))
      {
        s_error(&result, "Duplicate scene script asset.");
        goto failed;
      }
    const LDKScript *snapshot = s_play_override_find(reference);
    LDKScriptInstance *instance = NULL;
    if (snapshot) instance = s_instance_create(snapshot, &result, i);
    else
    {
      LDKScript *script = calloc(1, sizeof(*script));
      if (!script) { s_error(&result, "Cannot allocate scene script."); goto failed; }
      if (ldk_script_load(reference, script, &result))
        instance = s_instance_create(script, &result, i);
      ldk_script_clear(script);
      free(script);
    }
    if (!instance) goto failed;
#ifdef LDK_EDITOR
    instance->debug_path = paths[i];
    instance->debug_snapshot = snapshot != NULL;
#endif
    s_scene_scripts[s_scene_script_count++] = instance;
  }
  if (!ldk_game_instance_is_started() ||
      !ldk_event_handler_try_add(ldk_module_get(LDK_MODULE_EVENT), s_scene_script_event,
          LDK_EVENT_TYPE_CUSTOM, NULL))
  {
    s_error(&result, "Cannot register scene script event handler.");
    goto failed;
  }
  for (u32 i = 0; i < count; ++i)
  {
    if (!ldk_script_instance_start(s_scene_scripts[i], &result)) goto failed;
    if (ldki_engine_game_stop_requested()) break;
  }
  s_scene_script_transition = false;
  return true;

failed:
  ldk_log_error("[Script] Scene startup: %s\n", result.error);
  s_scene_scripts_clear();
  s_scene_script_transition = false;
  return false;
}

#ifdef LDK_EDITOR
static LDKScriptInstance *s_scene_debug_find(const char *reference)
{
  const LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath path = {0};
  if (!reference || !reference[0] || !source ||
      !ldk_asset_source_reference_resolve(source, reference, &path)) return NULL;
  for (u32 i = 0; i < s_scene_script_count; ++i)
    if (!strcmp(path.buf, s_scene_scripts[i]->debug_path.buf)) return s_scene_scripts[i];
  return NULL;
}

bool ldk_script_scene_debug_info(const char *reference, bool *from_snapshot)
{
  LDKScriptInstance *instance = s_scene_debug_find(reference);
  if (!instance) return false;
  if (from_snapshot) *from_snapshot = instance->debug_snapshot;
  return true;
}

LDKScriptDebugState ldk_script_scene_debug_node(const char *reference, u32 node_id)
{
  LDKScriptInstance *instance = s_scene_debug_find(reference);
  if (!instance) return LDK_SCRIPT_DEBUG_NONE;
  u32 i = s_index(&instance->script, node_id);
  if (i >= instance->script.node_count) return LDK_SCRIPT_DEBUG_NONE;
  const LDKScriptExecution *execution = &instance->execution;
  if (execution->debug_error[i]) return LDK_SCRIPT_DEBUG_ERROR;
  u64 tick = execution->debug_executed[i];
  return tick && execution->debug_tick - tick <= 15u ?
      LDK_SCRIPT_DEBUG_EXECUTED : LDK_SCRIPT_DEBUG_NONE;
}
#endif

u32 ldk_script_component_type_find(const char *name)
{
  if (!name || !name[0]) return 0;
  const LDKGame *game = ldki_engine_game_metadata_get();
  for (u32 pass = 0; pass < 2; ++pass)
  {
    u32 count = pass ? ldk_engine_component_metadata_count() :
        game && game->metadata_count && game->metadata_get ? game->metadata_count() : 0;
    for (u32 i = 0; i < count; ++i)
    {
      const LDKComponentMeta *meta = pass ? ldk_engine_component_metadata_get(i) : game->metadata_get(i);
      if (meta && meta->name && !strcmp(meta->name, name)) return ldk_scene_component_meta_runtime_type(meta);
    }
  }
  return 0;
}

static LDKSceneManager *s_script_scene_manager(void)
{
  return ldk_module_get(LDK_MODULE_SCENE_MANAGER);
}

u32 ldk_script_scene_count(void)
{
  return ldk_scene_manager_count(s_script_scene_manager());
}

u32 ldk_script_scene_current(void)
{
  LDKSceneManager *manager = s_script_scene_manager();
  const LDKScene *scene = ldk_scene_manager_current(manager);
  if (!scene && s_play_scene_path.length)
    scene = ldk_scene_manager_find(manager, s_play_scene_path.buf);
  return scene ? scene->index : UINT32_MAX;
}

const char *ldk_script_scene_current_path(void)
{
  const LDKScene *scene = ldk_scene_manager_current(s_script_scene_manager());
  return scene ? scene->path.buf : s_play_scene_path.buf;
}

const char *ldk_script_scene_name(u32 index)
{
  const LDKScene *scene = ldk_scene_manager_at(s_script_scene_manager(), index);
  return scene ? scene->name.buf : "";
}

const char *ldk_script_scene_path(u32 index)
{
  const LDKScene *scene = ldk_scene_manager_at(s_script_scene_manager(), index);
  return scene ? scene->path.buf : "";
}

u32 ldk_script_scene_find(const char *path)
{
  const LDKScene *scene = ldk_scene_manager_find(s_script_scene_manager(), path);
  return scene ? scene->index : UINT32_MAX;
}

bool ldk_script_scene_load_index(u32 index)
{
  return ldk_scene_manager_load(s_script_scene_manager(), index, NULL) != NULL;
}

bool ldk_script_scene_load(const char *path)
{
  return ldk_scene_manager_load_path(s_script_scene_manager(), path, NULL) != NULL;
}

bool ldk_script_scene_load_next(void)
{
  LDKSceneManager *manager = s_script_scene_manager();
  if (manager && !manager->current_scene && !manager->has_pending_scene)
  {
    u32 index = ldk_script_scene_current();
    return index != UINT32_MAX && ldk_script_scene_load_index(index + 1u);
  }
  return ldk_scene_manager_load_next(manager, NULL) != NULL;
}

bool ldk_script_scene_reload(void)
{
  u32 index = ldk_script_scene_current();
  return index != UINT32_MAX && ldk_script_scene_load_index(index);
}

/* The canonical keycode list is also used by the editor's enum selector. */
static bool s_script_keycode(const char *name, LDKKeycode *out)
{
  if (!name || !out) return false;
#define X(key, label, value) \
  if ((value) != 0 && (value) < LDK_NUM_KEYCODES && !strcmp(name, #key)) \
  { *out = key; return true; }
  LDK_KEYBOARD_KEYCODES
#undef X
  return false;
}

static bool s_script_mouse_button(const char *name, LDKMouseButton *out)
{
  static const char *names[] = {"LDK_MOUSE_BUTTON_LEFT", "LDK_MOUSE_BUTTON_RIGHT",
      "LDK_MOUSE_BUTTON_MIDDLE", "LDK_MOUSE_BUTTON_EXTRA_0", "LDK_MOUSE_BUTTON_EXTRA_1"};
  if (!name || !out) return false;
  for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
    if (!strcmp(name, names[i])) { *out = (LDKMouseButton)i; return true; }
  return false;
}

#define S_SCRIPT_KEY(name, query) \
  bool name(const char *key) \
  { \
    LDKKeycode code; \
    if (!s_script_keycode(key, &code)) return false; \
    LDKKeyboardState state; \
    ldk_input_keyboard_state_get(&state); \
    return query(&state, code); \
  }
S_SCRIPT_KEY(ldk_script_key_is_pressed, ldk_input_keyboard_key_is_pressed)
S_SCRIPT_KEY(ldk_script_key_down, ldk_input_keyboard_key_down)
S_SCRIPT_KEY(ldk_script_key_up, ldk_input_keyboard_key_up)
#undef S_SCRIPT_KEY

#define S_SCRIPT_MOUSE(name, query) \
  bool name(const char *button) \
  { \
    LDKMouseButton code; \
    if (!s_script_mouse_button(button, &code)) return false; \
    LDKMouseState state; \
    ldk_input_mouse_state_get(&state); \
    return query(&state, code); \
  }
S_SCRIPT_MOUSE(ldk_script_mouse_is_pressed, ldk_input_mouse_button_is_pressed)
S_SCRIPT_MOUSE(ldk_script_mouse_down, ldk_input_mouse_button_down)
S_SCRIPT_MOUSE(ldk_script_mouse_up, ldk_input_mouse_button_up)
#undef S_SCRIPT_MOUSE

i32 ldk_script_mouse_wheel_delta(void)
{
  LDKMouseState state;
  ldk_input_mouse_state_get(&state);
  return ldk_input_mouse_wheel_delta(&state);
}

Vec2 ldk_script_mouse_position(void)
{
  LDKMouseState state;
  ldk_input_mouse_state_get(&state);
  LDKPoint point = ldk_input_mouse_cursor(&state);
  return (Vec2){(float)point.x, (float)point.y};
}

Vec2 ldk_script_mouse_delta(void)
{
  LDKMouseState state;
  ldk_input_mouse_state_get(&state);
  LDKPoint point = ldk_input_mouse_cursor_relative(&state);
  return (Vec2){(float)point.x, (float)point.y};
}

bool ldk_script_component_add(LDKEntity entity, u32 component_type)
{
  component_type = ldki_builtin_component_type_from_serialized(component_type);
  return ldk_ecs_component_add(entity, component_type, NULL) != NULL;
}

bool ldk_script_component_has(LDKEntity entity, u32 component_type)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  component_type = ldki_builtin_component_type_from_serialized(component_type);
  return registry && ldk_entity_component_has(registry, entity, component_type);
}

u64 ldk_script_entity_name_hash(LDKEntity entity)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  return registry ? ldk_entity_name_hash_get(registry, entity) : 0u;
}

static const LDKTransform *s_script_transform(LDKEntity entity)
{
  return ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_TRANSFORM);
}

LDKEntity ldk_script_first_child(LDKEntity entity)
{
  const LDKTransform *transform = s_script_transform(entity);
  return transform ? transform->first_child : x_handle_null();
}

LDKEntity ldk_script_next_sibling(LDKEntity entity)
{
  const LDKTransform *transform = s_script_transform(entity);
  return transform ? transform->next_sibling : x_handle_null();
}

u32 ldk_script_child_count(LDKEntity entity)
{
  u32 count = 0;
  for (LDKEntity child = ldk_script_first_child(entity); !x_handle_is_null(child);
      child = ldk_script_next_sibling(child)) ++count;
  return count;
}

LDKEntity ldk_script_child_at(LDKEntity entity, u32 index)
{
  LDKEntity child = ldk_script_first_child(entity);
  while (index && !x_handle_is_null(child))
  {
    child = ldk_script_next_sibling(child);
    --index;
  }
  return child;
}

static bool s_script_entity_matches(const LDKEntityInfo *info, u64 hash)
{
  return info && hash && info->name_hash == hash &&
      !(info->internal_flags & (LDK_ENTITY_INTERNAL_EDITOR | LDK_ENTITY_INTERNAL_PENDING_DELETE));
}

typedef struct LDKScriptEntityReference
{
  u64 hash;
  LDKEntity entity;
  bool ambiguous;
} LDKScriptEntityReference;

static bool s_script_entity_reference_visit(LDKEntity entity, LDKEntityInfo *info, void *user)
{
  LDKScriptEntityReference *reference = user;
  if (!s_script_entity_matches(info, reference->hash)) return true;
  if (!x_handle_is_null(reference->entity))
  {
    reference->ambiguous = true;
    return false;
  }
  reference->entity = entity;
  return true;
}

LDKEntity ldk_script_entity_get(LDKEntity entity)
{
  return entity;
}

LDKEntity ldk_script_entity_reference_resolve(const char *name)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  LDKScriptEntityReference reference = {.hash = ldk_entity_name_hash(name),
      .entity = x_handle_null()};
  if (registry && reference.hash)
    ldk_entity_foreach(registry, s_script_entity_reference_visit, &reference);
  return reference.ambiguous ? x_handle_null() : reference.entity;
}

LDKEntity ldk_script_child_find(LDKEntity entity, const char *name)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  u64 hash = ldk_entity_name_hash(name);
  LDKEntity found = x_handle_null();
  if (!registry || !hash) return found;
  for (LDKEntity child = ldk_script_first_child(entity); !x_handle_is_null(child);
      child = ldk_script_next_sibling(child))
  {
    if (!s_script_entity_matches(ldk_entity_info_get(registry, child), hash)) continue;
    if (!x_handle_is_null(found)) return x_handle_null();
    found = child;
  }
  return found;
}

bool ldk_script_world_position_get(LDKEntity entity, Vec3 *position)
{
  return ldk_transform_get_world_position(entity, position);
}

bool ldk_script_world_rotation_get(LDKEntity entity, Quat *rotation)
{
  return ldk_transform_get_world_rotation(entity, rotation);
}

bool ldk_script_world_rotation_set(LDKEntity entity, Quat rotation)
{
  return ldk_transform_set_world_rotation(entity, rotation);
}

bool ldk_script_world_position_set(LDKEntity entity, Vec3 position)
{
  return ldk_transform_set_world_position(entity, position);
}

bool ldk_script_scene_ambient_set(u32 sky_color, u32 ground_color, float intensity)
{
  LDKSceneProperties properties = *ldk_scene_properties_get();
  properties.ambient_sky_color = sky_color;
  properties.ambient_ground_color = ground_color;
  properties.ambient_intensity = intensity;
  return ldk_scene_properties_set(&properties);
}

bool ldk_script_scene_fog_set(bool enabled, u32 color, float density, float start)
{
  LDKSceneProperties properties = *ldk_scene_properties_get();
  properties.fog_enabled = enabled;
  properties.fog_color = color;
  properties.fog_density = density;
  properties.fog_start = start;
  return ldk_scene_properties_set(&properties);
}

static LDKMeshSource *s_script_mesh_source(LDKEntity entity)
{
  LDKMeshSource *mesh = ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_MESH_SOURCE);
  if (!mesh)
  {
    LDKInstancedMeshSource *source = ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE);
    if (source) mesh = &source->source;
  }
  return mesh;
}

bool ldk_script_mesh_material_set(LDKEntity entity, u32 slot, LDKAssetMaterial asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  LDKMeshSource *mesh = s_script_mesh_source(entity);
  return assets && mesh && ldk_mesh_source_set_material_asset_at(mesh, assets, slot, asset);
}

bool ldk_script_mesh_set(LDKEntity entity, LDKAssetMesh asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  LDKMeshSource *mesh = s_script_mesh_source(entity);
  if (!assets || !mesh || !ldk_asset_manager_mesh_data_at(assets, asset, 0u)) return false;
  return ldk_mesh_source_set_data(mesh, asset) && ldk_mesh_source_materials_sync(mesh, assets);
}

bool ldk_script_mesh_index_set(LDKEntity entity, u32 index)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  LDKMeshSource *mesh = s_script_mesh_source(entity);
  return assets && mesh && ldk_mesh_source_set_mesh_index(mesh, assets, index);
}

u32 ldk_script_mesh_material_count(LDKEntity entity)
{
  return ldk_mesh_source_material_count(s_script_mesh_source(entity));
}

static LDKAssetMesh s_script_mesh_primitive_get(LDKMeshPrimitive primitive)
{
  LDKAssetManager *assets = ldk_engine_is_initialized() ?
      ldk_module_get(LDK_MODULE_ASSET_MANAGER) : NULL;
  return ldk_mesh_primitive_asset_get(assets, primitive);
}

LDKAssetMesh ldk_script_mesh_cube_get(void)
{
  return s_script_mesh_primitive_get(LDK_MESH_PRIMITIVE_CUBE);
}

LDKAssetMesh ldk_script_mesh_cone_get(void)
{
  return s_script_mesh_primitive_get(LDK_MESH_PRIMITIVE_CONE);
}

LDKAssetMesh ldk_script_mesh_sphere_get(void)
{
  return s_script_mesh_primitive_get(LDK_MESH_PRIMITIVE_SPHERE);
}

LDKAssetMesh ldk_script_mesh_capsule_get(void)
{
  return s_script_mesh_primitive_get(LDK_MESH_PRIMITIVE_CAPSULE);
}

LDKAssetMesh ldk_script_mesh_plane_get(void)
{
  return s_script_mesh_primitive_get(LDK_MESH_PRIMITIVE_PLANE);
}

LDKAssetMesh ldk_script_mesh_quad_get(void)
{
  return s_script_mesh_primitive_get(LDK_MESH_PRIMITIVE_QUAD);
}

static bool s_script_vec3_finite(Vec3 value)
{
  return isfinite(value.x) && isfinite(value.y) && isfinite(value.z);
}

/* Procedural resources are local to the currently executing script instance.
 * Their CPU data and assets are released even if Scene.Start or Stop fails. */
#define S_SCRIPT_MESH_VERTEX_LIMIT 1048576u
#define S_SCRIPT_MESH_INDEX_LIMIT 3145728u

static LDKAssetManager *s_procedural_manager(void)
{
  return ldk_engine_is_initialized() ? ldk_module_get(LDK_MODULE_ASSET_MANAGER) : NULL;
}

static void s_builder_free(LDKScriptMeshBuilder *builder)
{
  ldk_mesh_data_destroy(&builder->mesh);
  free(builder);
}

static bool s_procedural_asset_destroy(LDKAssetManager *assets,
    const LDKScriptProceduralAsset *entry)
{
  if (!assets || !entry) return false;
  if (entry->type == LDK_ASSET_TYPE_MESH)
  {
    LDKAssetMesh mesh = {entry->asset.h};
    if (!ldk_asset_manager_mesh_is_alive(assets, mesh)) return false;
    ldk_asset_manager_mesh_unload(assets, mesh);
    return true;
  }
  if (entry->type == LDK_ASSET_TYPE_MATERIAL)
    return ldk_asset_manager_material_runtime_destroy(assets, (LDKAssetMaterial){entry->asset.h});
  if (entry->type == LDK_ASSET_TYPE_IMAGE)
  {
    LDKAssetImage image = {entry->asset.h};
    if (!ldk_asset_manager_image_is_alive(assets, image)) return false;
    ldk_asset_manager_image_unload(assets, image);
    return true;
  }
  return false;
}

static void s_procedural_clear(LDKScriptInstance *instance)
{
  while (instance->timers)
  {
    LDKScriptTimer *timer = instance->timers;
    instance->timers = timer->next;
    free(timer);
  }
  instance->timer_count = 0;
  while (instance->collections)
  {
    LDKScriptCollection *entry = instance->collections;
    instance->collections = entry->next;
    x_array_destroy(entry->values);
    free(entry);
  }
  while (instance->random_generators)
  {
    LDKScriptRandomGenerator *entry = instance->random_generators;
    instance->random_generators = entry->next;
    free(entry);
  }
  LDKAudio *audio = instance->voices ? s_script_audio() : NULL;
  while (instance->voices)
  {
    LDKScriptAudioVoice *entry = instance->voices;
    instance->voices = entry->next;
    if (audio && ldk_audio_voice_is_alive(audio, entry->voice))
      ldk_audio_voice_stop(audio, entry->voice);
    free(entry);
  }
  free(instance->debug_shapes);
  instance->debug_shapes = NULL;
  instance->debug_shape_count = instance->debug_shape_capacity = instance->debug_line_budget = 0;
  for (u32 i = 0; i < LDK_JOYSTICK_MAX; ++i)
  {
    if (!(instance->joystick_vibration_mask & (1u << i))) continue;
    ldk_os_joystick_vibration_left_set((LDKJoystickID)i, 0.0f);
    ldk_os_joystick_vibration_right_set((LDKJoystickID)i, 0.0f);
  }
  instance->joystick_vibration_mask = 0;
  while (instance->builders)
  {
    LDKScriptMeshBuilder *builder = instance->builders;
    instance->builders = builder->next;
    s_builder_free(builder);
  }
  LDKAssetManager *assets = s_procedural_manager();
  while (instance->procedural_assets)
  {
    LDKScriptProceduralAsset *entry = instance->procedural_assets;
    instance->procedural_assets = entry->next;
    s_procedural_asset_destroy(assets, entry);
    free(entry->pending_pixels);
    free(entry);
  }
}

static LDKScriptProceduralAsset *s_procedural_find(LDKAssetHandle asset, LDKAssetType type)
{
  if (!s_procedural_owner || x_handle_is_null(asset.h)) return NULL;
  for (LDKScriptProceduralAsset *entry = s_procedural_owner->procedural_assets;
       entry; entry = entry->next)
    if (entry->type == type && entry->asset.h.index == asset.h.index &&
        entry->asset.h.version == asset.h.version) return entry;
  return NULL;
}

static bool s_procedural_owns(LDKAssetHandle asset, LDKAssetType type)
{
  return s_procedural_find(asset, type) != NULL;
}

static bool s_procedural_track(LDKAssetHandle asset, LDKAssetType type)
{
  if (!s_procedural_owner || x_handle_is_null(asset.h)) return false;
  LDKScriptProceduralAsset *entry = malloc(sizeof(*entry));
  if (!entry) return false;
  entry->asset = asset;
  entry->type = type;
  entry->pending_pixels = NULL;
  entry->next = s_procedural_owner->procedural_assets;
  s_procedural_owner->procedural_assets = entry;
  return true;
}

static bool s_procedural_destroy(LDKAssetHandle asset, LDKAssetType type)
{
  if (!s_procedural_owner || x_handle_is_null(asset.h)) return false;
  LDKScriptProceduralAsset **link = &s_procedural_owner->procedural_assets;
  while (*link)
  {
    LDKScriptProceduralAsset *entry = *link;
    if (entry->type == type && entry->asset.h.index == asset.h.index &&
        entry->asset.h.version == asset.h.version)
    {
      if (!s_procedural_asset_destroy(s_procedural_manager(), entry)) return false;
      *link = entry->next;
      free(entry->pending_pixels);
      free(entry);
      return true;
    }
    link = &entry->next;
  }
  return false;
}

bool ldk_script_mesh_destroy(LDKAssetMesh mesh)
{
  return s_procedural_destroy((LDKAssetHandle){mesh.h}, LDK_ASSET_TYPE_MESH);
}

bool ldk_script_material_destroy(LDKAssetMaterial material)
{
  return s_procedural_destroy((LDKAssetHandle){material.h}, LDK_ASSET_TYPE_MATERIAL);
}

bool ldk_script_image_destroy(LDKAssetImage image)
{
  return s_procedural_destroy((LDKAssetHandle){image.h}, LDK_ASSET_TYPE_IMAGE);
}

/* Images are normal assets. Stage edits separately so later acquisitions
 * cannot accidentally upload unpublished pixels. */
#define S_SCRIPT_IMAGE_DIMENSION_LIMIT 4096u

static float s_script_unit(float value)
{
  return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

/* String results are copied by the generated invoker before another node
 * executes. Build in a local buffer so native callers can reuse a previous
 * result as an argument without aliasing the destination. */
static char s_string_result[LDK_FUNCTION_STRING_CAPACITY];

static const char *s_string_publish(const char *text, size_t length)
{
  if (!text || length >= sizeof(s_string_result)) length = 0;
  if (length) memmove(s_string_result, text, length);
  s_string_result[length] = 0;
  return s_string_result;
}

static bool s_string_append(char *buffer, size_t *used, const char *text, size_t length)
{
  if (length >= LDK_FUNCTION_STRING_CAPACITY - *used) return false;
  memcpy(buffer + *used, text, length);
  *used += length;
  return true;
}

static bool s_string_valid(const char *text)
{
  if (!text) return false;
  size_t length = strlen(text);
  if (length >= LDK_FUNCTION_STRING_CAPACITY) return false;
  const char *end = text + length;
  while (text < end)
  {
    size_t bytes = 0;
    if (x_utf8_decode(text, end, &bytes) < 0 || !bytes) return false;
    text += bytes;
  }
  return true;
}

u32 ldk_script_string_length(const char *text)
{
  return s_string_valid(text) ? (u32)x_utf8_strlen(text) : 0u;
}

bool ldk_script_string_equal(const char *a, const char *b)
{
  return s_string_valid(a) && s_string_valid(b) && !strcmp(a, b);
}

const char *ldk_script_string_concat(const char *a, const char *b)
{
  char buffer[LDK_FUNCTION_STRING_CAPACITY];
  size_t used = 0;
  if (!s_string_valid(a) || !s_string_valid(b) ||
      !s_string_append(buffer, &used, a, strlen(a)) ||
      !s_string_append(buffer, &used, b, strlen(b))) return s_string_publish(NULL, 0);
  return s_string_publish(buffer, used);
}

bool ldk_script_string_contains(const char *text, const char *needle)
{
  return s_string_valid(text) && s_string_valid(needle) && strstr(text, needle) != NULL;
}

bool ldk_script_string_starts_with(const char *text, const char *prefix)
{
  return s_string_valid(text) && s_string_valid(prefix) &&
      !strncmp(text, prefix, strlen(prefix));
}

bool ldk_script_string_ends_with(const char *text, const char *suffix)
{
  if (!s_string_valid(text) || !s_string_valid(suffix)) return false;
  size_t length = strlen(text), suffix_length = strlen(suffix);
  return suffix_length <= length && !strcmp(text + length - suffix_length, suffix);
}

const char *ldk_script_string_substring(const char *text, u32 start, u32 count)
{
  if (!s_string_valid(text)) return s_string_publish(NULL, 0);
  u32 offset = 0;
  while (start && text[offset])
  {
    offset = x_utf8_next(text, offset);
    --start;
  }
  u32 end = offset;
  while (count && text[end])
  {
    end = x_utf8_next(text, end);
    --count;
  }
  return s_string_publish(text + offset, end - offset);
}

const char *ldk_script_string_replace(const char *text, const char *needle, const char *replacement)
{
  char buffer[LDK_FUNCTION_STRING_CAPACITY];
  size_t used = 0;
  if (!s_string_valid(text) || !s_string_valid(needle) || !s_string_valid(replacement))
    return s_string_publish(NULL, 0);
  size_t length = strlen(needle);
  if (!length) return s_string_publish(text, strlen(text));
  size_t replacement_length = strlen(replacement);
  const char *match;
  while ((match = strstr(text, needle)) != NULL)
  {
    if (!s_string_append(buffer, &used, text, (size_t)(match - text)) ||
        !s_string_append(buffer, &used, replacement, replacement_length))
      return s_string_publish(NULL, 0);
    text = match + length;
  }
  if (!s_string_append(buffer, &used, text, strlen(text))) return s_string_publish(NULL, 0);
  return s_string_publish(buffer, used);
}

static const char *s_string_case(const char *text, bool upper)
{
  char buffer[LDK_FUNCTION_STRING_CAPACITY];
  if (!s_string_valid(text)) return s_string_publish(NULL, 0);
  size_t length = strlen(text);
  for (size_t i = 0; i < length; ++i)
  {
    unsigned char c = (unsigned char)text[i];
    if (upper && c >= 'a' && c <= 'z') c -= 'a' - 'A';
    if (!upper && c >= 'A' && c <= 'Z') c += 'a' - 'A';
    buffer[i] = (char)c;
  }
  return s_string_publish(buffer, length);
}

const char *ldk_script_string_upper(const char *text)
{
  return s_string_case(text, true);
}

const char *ldk_script_string_lower(const char *text)
{
  return s_string_case(text, false);
}

bool ldk_script_string_to_float(const char *text, float *value)
{
  if (!value) return false;
  *value = 0.0f;
  if (!s_string_valid(text)) return false;
  char *end;
  errno = 0;
  float parsed = strtof(text, &end);
  if (end == text || errno == ERANGE || !isfinite(parsed)) return false;
  while (isspace((unsigned char)*end)) ++end;
  if (*end) return false;
  *value = parsed;
  return true;
}

bool ldk_script_string_to_integer(const char *text, i32 *value)
{
  if (!value) return false;
  *value = 0;
  if (!s_string_valid(text)) return false;
  char *end;
  errno = 0;
  long long parsed = strtoll(text, &end, 10);
  if (end == text || errno == ERANGE || parsed < INT32_MIN || parsed > INT32_MAX) return false;
  while (isspace((unsigned char)*end)) ++end;
  if (*end) return false;
  *value = (i32)parsed;
  return true;
}

const char *ldk_script_string_from_float(float value, u32 decimals)
{
  char buffer[LDK_FUNCTION_STRING_CAPACITY];
  if (!isfinite(value) || decimals > 9u) return s_string_publish(NULL, 0);
  int count = snprintf(buffer, sizeof(buffer), "%.*f", (int)decimals, (double)value);
  return count < 0 ? s_string_publish(NULL, 0) : s_string_publish(buffer, (size_t)count);
}

const char *ldk_script_string_from_integer(i32 value)
{
  char buffer[LDK_FUNCTION_STRING_CAPACITY];
  int count = snprintf(buffer, sizeof(buffer), "%" PRId32, value);
  return count < 0 ? s_string_publish(NULL, 0) : s_string_publish(buffer, (size_t)count);
}

const char *ldk_script_string_format(const char *format, const char *a, const char *b, const char *c)
{
  char buffer[LDK_FUNCTION_STRING_CAPACITY];
  size_t used = 0;
  const char *args[] = {a, b, c};
  if (!s_string_valid(format) || !s_string_valid(a) || !s_string_valid(b) || !s_string_valid(c))
    return s_string_publish(NULL, 0);
  while (*format)
  {
    if ((*format == '{' || *format == '}') && format[1] == *format)
    {
      if (!s_string_append(buffer, &used, format, 1u)) return s_string_publish(NULL, 0);
      format += 2;
    }
    else if (*format == '{' && format[1] >= '0' && format[1] <= '2' && format[2] == '}')
    {
      const char *arg = args[format[1] - '0'];
      if (!s_string_append(buffer, &used, arg, strlen(arg))) return s_string_publish(NULL, 0);
      format += 3;
    }
    else
    {
      if (*format == '{' || *format == '}' || !s_string_append(buffer, &used, format, 1u))
        return s_string_publish(NULL, 0);
      ++format;
    }
  }
  return s_string_publish(buffer, used);
}

/* PCG XSH RR 64/32, fixed odd increment. Separate state per generator. */
static u32 s_script_random_next(LDKScriptRandomGenerator *generator)
{
  u64 old = generator->state;
  generator->state = old * UINT64_C(6364136223846793005) + UINT64_C(1442695040888963407);
  u32 bits = (u32)(((old >> 18u) ^ old) >> 27u);
  u32 rotation = (u32)(old >> 59u);
  return (bits >> rotation) | (bits << ((0u - rotation) & 31u));
}

static void s_script_random_seed(LDKScriptRandomGenerator *generator, u64 seed)
{
  generator->state = 0;
  (void)s_script_random_next(generator);
  generator->state += seed;
  (void)s_script_random_next(generator);
}

static LDKScriptRandomGenerator *s_script_random_find(u64 id)
{
  if (!s_procedural_owner || !id) return NULL;
  for (LDKScriptRandomGenerator *entry = s_procedural_owner->random_generators; entry; entry = entry->next)
    if (entry->id == id) return entry;
  return NULL;
}

u64 ldk_script_random_create(u64 seed)
{
  if (!s_procedural_owner || s_random_next_id == UINT64_MAX) return 0;
  LDKScriptRandomGenerator *generator = malloc(sizeof(*generator));
  if (!generator) return 0;
  generator->id = ++s_random_next_id;
  s_script_random_seed(generator, seed);
  generator->next = s_procedural_owner->random_generators;
  s_procedural_owner->random_generators = generator;
  return generator->id;
}

bool ldk_script_random_seed_set(u64 generator, u64 seed)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  if (!entry) return false;
  s_script_random_seed(entry, seed);
  return true;
}

bool ldk_script_random_destroy(u64 generator)
{
  if (!s_procedural_owner || !generator) return false;
  LDKScriptRandomGenerator **link = &s_procedural_owner->random_generators;
  while (*link && (*link)->id != generator) link = &(*link)->next;
  if (!*link) return false;
  LDKScriptRandomGenerator *entry = *link;
  *link = entry->next;
  free(entry);
  return true;
}

static float s_script_random_unit(LDKScriptRandomGenerator *generator)
{
  return (float)(s_script_random_next(generator) >> 8u) * (1.0f / 16777216.0f);
}

static bool s_script_random_range_valid(float minimum, float maximum)
{
  return isfinite(minimum) && isfinite(maximum) && minimum <= maximum;
}

static float s_script_random_range(LDKScriptRandomGenerator *generator, float minimum, float maximum)
{
  return (float)((double)minimum + ((double)maximum - minimum) * s_script_random_unit(generator));
}

float ldk_script_random_float(u64 generator)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  return entry ? s_script_random_unit(entry) : 0.0f;
}

float ldk_script_random_float_range(u64 generator, float minimum, float maximum)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  return entry && s_script_random_range_valid(minimum, maximum) ?
      s_script_random_range(entry, minimum, maximum) : 0.0f;
}

i32 ldk_script_random_integer(u64 generator, i32 minimum, i32 maximum)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  if (!entry || maximum < minimum) return 0;
  u64 count = (u64)((i64)maximum - minimum) + 1u;
  /* Reject the incomplete modulo interval, including correct handling of
   * the complete signed 32-bit range (count == 2^32). */
  u64 limit = (UINT64_C(1) << 32u) - ((UINT64_C(1) << 32u) % count);
  u32 value;
  do { value = s_script_random_next(entry); } while ((u64)value >= limit);
  return (i32)((i64)minimum + (i64)((u64)value % count));
}

bool ldk_script_random_boolean(u64 generator)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  return entry && (s_script_random_next(entry) >> 31u) != 0u;
}

Vec2 ldk_script_random_vec2(u64 generator, Vec2 minimum, Vec2 maximum)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  Vec2 result = {0};
  if (!entry || !s_script_random_range_valid(minimum.x, maximum.x) ||
      !s_script_random_range_valid(minimum.y, maximum.y)) return result;
  result.x = s_script_random_range(entry, minimum.x, maximum.x);
  result.y = s_script_random_range(entry, minimum.y, maximum.y);
  return result;
}

Vec3 ldk_script_random_vec3(u64 generator, Vec3 minimum, Vec3 maximum)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  Vec3 result = {0};
  if (!entry || !s_script_random_range_valid(minimum.x, maximum.x) ||
      !s_script_random_range_valid(minimum.y, maximum.y) ||
      !s_script_random_range_valid(minimum.z, maximum.z)) return result;
  result.x = s_script_random_range(entry, minimum.x, maximum.x);
  result.y = s_script_random_range(entry, minimum.y, maximum.y);
  result.z = s_script_random_range(entry, minimum.z, maximum.z);
  return result;
}

Vec2 ldk_script_random_circle(u64 generator, float radius)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  Vec2 p = {0};
  if (!entry || !isfinite(radius) || radius <= 0.0f) return p;
  do
  {
    p.x = s_script_random_range(entry, -1.0f, 1.0f);
    p.y = s_script_random_range(entry, -1.0f, 1.0f);
  } while (p.x * p.x + p.y * p.y > 1.0f);
  return (Vec2){p.x * radius, p.y * radius};
}

Vec3 ldk_script_random_sphere(u64 generator, float radius)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  Vec3 p = {0};
  if (!entry || !isfinite(radius) || radius <= 0.0f) return p;
  do
  {
    p.x = s_script_random_range(entry, -1.0f, 1.0f);
    p.y = s_script_random_range(entry, -1.0f, 1.0f);
    p.z = s_script_random_range(entry, -1.0f, 1.0f);
  } while (p.x * p.x + p.y * p.y + p.z * p.z > 1.0f);
  return (Vec3){p.x * radius, p.y * radius, p.z * radius};
}

/* Noise is stateless: the lattice hash depends only on seed and integer
 * coordinates. All coordinate-to-integer conversions are bounded first. */
static u32 s_noise_mix(u32 h)
{
  h ^= h >> 16u;
  h *= 0x7feb352du;
  h ^= h >> 15u;
  h *= 0x846ca68bu;
  return h ^ (h >> 16u);
}

static u32 s_noise_hash(i32 x, i32 y, i32 z, u32 seed)
{
  u32 h = s_noise_mix(seed ^ 0x9e3779b9u);
  h = s_noise_mix(h ^ (u32)x);
  h = s_noise_mix(h ^ (u32)y);
  return s_noise_mix(h ^ (u32)z);
}

static float s_noise_unit(u32 h)
{
  return (float)(h >> 8u) * (1.0f / 16777216.0f);
}

static bool s_noise_valid(Vec3 p)
{
  return isfinite(p.x) && isfinite(p.y) && isfinite(p.z) &&
      fabsf(p.x) <= 1000000.0f && fabsf(p.y) <= 1000000.0f && fabsf(p.z) <= 1000000.0f;
}

static float s_noise_lerp(float a, float b, float t)
{
  return a + (b - a) * t;
}

static float s_noise_fade(float t)
{
  return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

static float s_noise_gradient(u32 hash, float x, float y, float z, bool three_dimensional)
{
  static const i32 gradients[12][3] = {
      {1,1,0}, {-1,1,0}, {1,-1,0}, {-1,-1,0},
      {1,0,1}, {-1,0,1}, {1,0,-1}, {-1,0,-1},
      {0,1,1}, {0,-1,1}, {0,1,-1}, {0,-1,-1}};
  const i32 *g = gradients[hash % 12u];
  return g[0] * x + g[1] * y + (three_dimensional ? g[2] * z : 0.0f);
}

static float s_noise_grid(Vec3 p, u32 seed, bool three_dimensional, bool gradient)
{
  if (!s_noise_valid(p)) return 0.0f;
  i32 x = (i32)floorf(p.x), y = (i32)floorf(p.y), z = (i32)floorf(p.z);
  float dx = p.x - x, dy = p.y - y, dz = p.z - z;
  float a[2] = {0};
  for (i32 k = 0; k < (three_dimensional ? 2 : 1); ++k)
  {
    float b[2];
    for (i32 j = 0; j < 2; ++j)
    {
      float c[2];
      for (i32 i = 0; i < 2; ++i)
      {
        u32 h = s_noise_hash(x + i, y + j, z + k, seed);
        c[i] = gradient ? s_noise_gradient(h, dx - i, dy - j, dz - k, three_dimensional) : s_noise_unit(h);
      }
      b[j] = s_noise_lerp(c[0], c[1], s_noise_fade(dx));
    }
    a[k] = s_noise_lerp(b[0], b[1], s_noise_fade(dy));
  }
  float result = three_dimensional ? s_noise_lerp(a[0], a[1], s_noise_fade(dz)) : a[0];
  return s_script_unit(gradient ? 0.5f + 0.5f * result : result);
}

float ldk_script_noise_value2(Vec2 position, u32 seed)
{
  return s_noise_grid((Vec3){position.x, position.y, 0.0f}, seed, false, false);
}

float ldk_script_noise_value3(Vec3 position, u32 seed)
{
  return s_noise_grid(position, seed, true, false);
}

float ldk_script_noise_perlin2(Vec2 position, u32 seed)
{
  return s_noise_grid((Vec3){position.x, position.y, 0.0f}, seed, false, true);
}

float ldk_script_noise_perlin3(Vec3 position, u32 seed)
{
  return s_noise_grid(position, seed, true, true);
}

static float s_noise_simplex_corner(i32 x, i32 y, i32 z, float dx, float dy, float dz,
    u32 seed, bool three_dimensional)
{
  float t = (three_dimensional ? 0.6f : 0.5f) - dx * dx - dy * dy - dz * dz;
  if (t <= 0.0f) return 0.0f;
  t *= t;
  return t * t * s_noise_gradient(s_noise_hash(x, y, z, seed), dx, dy, dz, three_dimensional);
}

float ldk_script_noise_simplex2(Vec2 position, u32 seed)
{
  if (!s_noise_valid((Vec3){position.x, position.y, 0.0f})) return 0.0f;
  /* Skew the square grid into equilateral triangles. Use double for the
   * cell origin to avoid catastrophic cancellation at large coordinates. */
  const double f = 0.36602540378443864676, g = 0.21132486540518711775;
  double skew = ((double)position.x + position.y) * f;
  i32 i = (i32)floor(position.x + skew), j = (i32)floor(position.y + skew);
  double unskew = ((double)i + j) * g;
  float x = (float)(position.x - (i - unskew)), y = (float)(position.y - (j - unskew));
  i32 a = x > y ? 1 : 0, b = 1 - a;
  float n = s_noise_simplex_corner(i, j, 0, x, y, 0, seed, false) +
      s_noise_simplex_corner(i + a, j + b, 0, x - a + (float)g, y - b + (float)g, 0, seed, false) +
      s_noise_simplex_corner(i + 1, j + 1, 0, x - 1 + (float)(2 * g), y - 1 + (float)(2 * g), 0, seed, false);
  return s_script_unit(0.5f + 35.0f * n);
}

float ldk_script_noise_simplex3(Vec3 position, u32 seed)
{
  if (!s_noise_valid(position)) return 0.0f;
  double skew = ((double)position.x + position.y + position.z) / 3.0;
  i32 i = (i32)floor(position.x + skew), j = (i32)floor(position.y + skew), k = (i32)floor(position.z + skew);
  double unskew = ((double)i + j + k) / 6.0;
  float x = (float)(position.x - (i - unskew)), y = (float)(position.y - (j - unskew)), z = (float)(position.z - (k - unskew));
  i32 rx = 0, ry = 0, rz = 0;
  if (x >= y) ++rx; else ++ry;
  if (x >= z) ++rx; else ++rz;
  if (y >= z) ++ry; else ++rz;
  i32 a = rx == 2, b = ry == 2, c = rz == 2;
  i32 d = rx >= 1, e = ry >= 1, f = rz >= 1;
  const float g = 1.0f / 6.0f;
  float n = s_noise_simplex_corner(i, j, k, x, y, z, seed, true) +
      s_noise_simplex_corner(i + a, j + b, k + c, x - a + g, y - b + g, z - c + g, seed, true) +
      s_noise_simplex_corner(i + d, j + e, k + f, x - d + 2 * g, y - e + 2 * g, z - f + 2 * g, seed, true) +
      s_noise_simplex_corner(i + 1, j + 1, k + 1, x - 0.5f, y - 0.5f, z - 0.5f, seed, true);
  return s_script_unit(0.5f + 16.0f * n);
}

static float s_noise_voronoi(Vec3 p, u32 seed, bool three_dimensional)
{
  if (!s_noise_valid(p)) return 0.0f;
  i32 x = (i32)floorf(p.x), y = (i32)floorf(p.y), z = (i32)floorf(p.z);
  float dx = p.x - x, dy = p.y - y, dz = p.z - z;
  float best = three_dimensional ? 3.0f : 2.0f;
  /* The feature in the current cell is at most sqrt(dimension) away;
   * cells beyond +/-2 cannot contain a closer point. */
  for (i32 k = three_dimensional ? -2 : 0; k <= (three_dimensional ? 2 : 0); ++k)
    for (i32 j = -2; j <= 2; ++j)
      for (i32 i = -2; i <= 2; ++i)
      {
        u32 h = s_noise_hash(x + i, y + j, z + k, seed);
        float a = i + s_noise_unit(h) - dx;
        float b = j + s_noise_unit(s_noise_mix(h ^ 0x68bc21ebu)) - dy;
        float c = three_dimensional ? k + s_noise_unit(s_noise_mix(h ^ 0x02e5be93u)) - dz : 0.0f;
        float distance = a * a + b * b + c * c;
        if (distance < best) best = distance;
      }
  return sqrtf(best / (three_dimensional ? 3.0f : 2.0f));
}

float ldk_script_noise_voronoi2(Vec2 position, u32 seed)
{
  return s_noise_voronoi((Vec3){position.x, position.y, 0.0f}, seed, false);
}

float ldk_script_noise_voronoi3(Vec3 position, u32 seed)
{
  return s_noise_voronoi(position, seed, true);
}

static float s_noise_fbm(Vec3 p, u32 seed, u32 octaves, float lacunarity, float gain, bool three_dimensional)
{
  if (!s_noise_valid(p) || !octaves || octaves > 16u || !isfinite(lacunarity) ||
      lacunarity < 1.0f || !isfinite(gain) || gain < 0.0f || gain > 1.0f) return 0.0f;
  double sum = 0.0, weight = 1.0, total = 0.0;
  for (u32 i = 0; i < octaves; ++i)
  {
    if (!s_noise_valid(p)) return 0.0f;
    sum += weight * s_noise_grid(p, seed + i, three_dimensional, true);
    total += weight;
    weight *= gain;
    if (i + 1u == octaves || weight == 0.0) break;
    double x = (double)p.x * lacunarity, y = (double)p.y * lacunarity, z = (double)p.z * lacunarity;
    if (fabs(x) > 1000000.0 || fabs(y) > 1000000.0 || fabs(z) > 1000000.0) return 0.0f;
    p = (Vec3){(float)x, (float)y, (float)z};
  }
  return s_script_unit((float)(sum / total));
}

float ldk_script_noise_fbm2(Vec2 position, u32 seed, u32 octaves, float lacunarity, float gain)
{
  return s_noise_fbm((Vec3){position.x, position.y, 0.0f}, seed, octaves, lacunarity, gain, false);
}

float ldk_script_noise_fbm3(Vec3 position, u32 seed, u32 octaves, float lacunarity, float gain)
{
  return s_noise_fbm(position, seed, octaves, lacunarity, gain, true);
}

/* Game UI image cache retains a renderer acquisition across consecutive
 * frames. Entries not submitted this frame are released after rendering. */
#define S_SCRIPT_UI_IMAGE_LIMIT 1024u
static struct
{
  LDKAssetImage image;
  LDKResourceTexture texture;
  bool seen;
} s_ui_images[S_SCRIPT_UI_IMAGE_LIMIT];
static u32 s_ui_image_count;

void ldki_script_ui_release_images(void)
{
  LDKRenderer *renderer = ldk_module_get(LDK_MODULE_RENDERER);
  for (u32 i = 0; i < s_ui_image_count; )
  {
    if (s_ui_images[i].seen)
    {
      s_ui_images[i++].seen = false;
      continue;
    }
    if (renderer) ldk_renderer_image_release(renderer, s_ui_images[i].texture);
    s_ui_images[i] = s_ui_images[--s_ui_image_count];
  }
}

void ldki_script_ui_clear_images(void)
{
  LDKRenderer *renderer = ldk_module_get(LDK_MODULE_RENDERER);
  if (renderer)
    for (u32 i = 0; i < s_ui_image_count; ++i)
      ldk_renderer_image_release(renderer, s_ui_images[i].texture);
  s_ui_image_count = 0;
}

static bool s_ui_layout_active(void)
{
  return s_ui_context() && s_script_ui->current_layout;
}

void ldk_script_ui_label(const char *text)
{
  if (s_ui_layout_active()) ldk_ui_label(s_script_ui, text ? text : "");
}

bool ldk_script_ui_button(const char *text)
{
  return s_ui_layout_active() && ldk_ui_button(s_script_ui, text ? text : "");
}

bool ldk_script_ui_checkbox(bool value)
{
  return s_ui_layout_active() ? ldk_ui_toggle(s_script_ui, value) : value;
}

bool ldk_script_ui_toggle(const char *text, bool value)
{
  return s_ui_layout_active() ? ldk_ui_toggle_button(s_script_ui, text ? text : "", value) : value;
}

float ldk_script_ui_slider(float value, float minimum, float maximum)
{
  return s_ui_layout_active() && isfinite(value) && isfinite(minimum) && isfinite(maximum) &&
      minimum < maximum ? ldk_ui_slider(s_script_ui, fmaxf(minimum, fminf(maximum, value)), minimum, maximum) : value;
}

const char *ldk_script_ui_text_input(const char *text, bool *changed, bool *committed)
{
  if (changed) *changed = false;
  if (committed) *committed = false;
  char buffer[LDK_FUNCTION_STRING_CAPACITY] = {0};
  if (!s_string_valid(text)) return s_string_publish(NULL, 0);
  memcpy(buffer, text, strlen(text) + 1u);
  if (s_ui_layout_active())
  {
    u32 result = ldk_ui_input_box(s_script_ui, buffer, sizeof(buffer));
    if (changed) *changed = (result & LDK_UI_INPUT_BOX_CHANGED) != 0;
    if (committed) *committed = (result & LDK_UI_INPUT_BOX_COMMITTED) != 0;
  }
  return s_string_publish(buffer, strlen(buffer));
}

bool ldk_script_ui_image(LDKAssetImage image, Vec2 size, Vec4 uv)
{
  if (!s_ui_layout_active() || !isfinite(size.x) || !isfinite(size.y) || size.x < 0 || size.y < 0 ||
      !isfinite(uv.x) || !isfinite(uv.y) || !isfinite(uv.z) || !isfinite(uv.w)) return false;
  if (uv.x == 0 && uv.y == 0 && uv.z == 0 && uv.w == 0) uv = (Vec4){0,0,1,1};
  if (uv.x < 0 || uv.y < 0 || uv.z <= 0 || uv.w <= 0 || uv.x + uv.z > 1.00001f || uv.y + uv.w > 1.00001f)
    return false;
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  LDKRenderer *renderer = ldk_module_get(LDK_MODULE_RENDERER);
  const LDKAssetImageData *data = assets ? ldk_asset_manager_image_get_const(assets, image) : NULL;
  LDKImageInfo info;
  if (!renderer || !data || !ldk_image_get_info(data->image, &info)) return false;
  if (!size.x) size.x = (float)info.width * uv.z;
  if (!size.y) size.y = (float)info.height * uv.w;
  u32 i;
  for (i = 0; i < s_ui_image_count; ++i)
    if (s_ui_images[i].image.h.index == image.h.index && s_ui_images[i].image.h.version == image.h.version) break;
  if (i < s_ui_image_count && !ldk_renderer_texture_is_valid(renderer, s_ui_images[i].texture))
  {
    s_ui_images[i] = s_ui_images[--s_ui_image_count];
    i = s_ui_image_count;
  }
  if (i == s_ui_image_count)
  {
    if (i == S_SCRIPT_UI_IMAGE_LIMIT) return false;
    LDKResourceTexture texture = ldk_renderer_image_acquire(renderer, assets, image);
    if (!ldk_renderer_texture_is_valid(renderer, texture)) return false;
    s_ui_images[i].image = image;
    s_ui_images[i].texture = texture;
    ++s_ui_image_count;
  }
  LDKUITextureHandle texture = ldk_renderer_texture_ui_handle(renderer, s_ui_images[i].texture);
  if (!texture) return false;
  s_ui_images[i].seen = true;
  ldk_ui_image(s_script_ui, texture, (LDKUIRect){uv.x, uv.y, uv.z, uv.w}, (LDKUISize){size.x, size.y});
  return true;
}

void ldk_script_ui_progress(float fraction)
{
  if (s_ui_layout_active()) ldk_ui_progress_bar(s_script_ui, fraction);
}
void ldk_script_ui_spacer(void)
{
  if (s_ui_layout_active()) ldk_ui_spacer(s_script_ui);
}
void ldk_script_ui_separator(void)
{
  if (s_ui_layout_active()) ldk_ui_horizontal_line(s_script_ui);
}
void ldk_script_ui_width(float pixels)
{
  if (s_ui_context() && isfinite(pixels) && pixels >= 0) ldk_ui_set_next_width(s_script_ui, ldk_ui_px(pixels));
}
void ldk_script_ui_height(float pixels)
{
  if (s_ui_context() && isfinite(pixels) && pixels >= 0) ldk_ui_set_next_height(s_script_ui, ldk_ui_px(pixels));
}
void ldk_script_ui_size(Vec2 pixels)
{
  if (s_ui_context() && isfinite(pixels.x) && isfinite(pixels.y) && pixels.x >= 0 && pixels.y >= 0)
    ldk_ui_set_next_size(s_script_ui, ldk_ui_px(pixels.x), ldk_ui_px(pixels.y));
}
void ldk_script_ui_fill_width(void)
{
  if (s_ui_context()) ldk_ui_set_next_width(s_script_ui, ldk_ui_fill());
}
void ldk_script_ui_fill_height(void)
{
  if (s_ui_context()) ldk_ui_set_next_height(s_script_ui, ldk_ui_fill());
}
void ldk_script_ui_weight(float weight)
{
  if (s_ui_context() && isfinite(weight) && weight >= 0) ldk_ui_set_next_weight(s_script_ui, weight);
}
void ldk_script_ui_padding(float pixels)
{
  if (s_ui_layout_active() && isfinite(pixels) && pixels >= 0) ldk_ui_set_padding(s_script_ui, pixels);
}
void ldk_script_ui_disabled(bool disabled)
{
  if (s_ui_context()) ldk_ui_set_next_disabled(s_script_ui, disabled);
}
Vec2 ldk_script_ui_viewport(void)
{
  return s_ui_context() ? (Vec2){s_script_ui->viewport.w, s_script_ui->viewport.h} : (Vec2){0};
}
void ldki_script_ui_capture_set(bool mouse, bool keyboard)
{
  s_ui_mouse_capture = mouse;
  s_ui_keyboard_capture = keyboard;
}

bool ldk_script_ui_mouse_captured(void)
{
  return s_ui_mouse_capture;
}
bool ldk_script_ui_keyboard_captured(void)
{
  return s_ui_keyboard_capture;
}

static bool s_script_pixel_encode(Vec4 color, u32 bytes_per_channel, u8 *pixel)
{
  const float channels[] = {color.x, color.y, color.z, color.w};
  for (u32 i = 0; i < 4u; ++i)
  {
    if (!isfinite(channels[i])) return false;
    float value = s_script_unit(channels[i]);
    if (bytes_per_channel == 1u)
      pixel[i] = (u8)(value * 255.0f + 0.5f);
    else if (bytes_per_channel == 2u)
    {
      u16 channel = (u16)(value * 65535.0f + 0.5f);
      memcpy(pixel + i * 2u, &channel, sizeof(channel));
    }
    else return false;
  }
  return true;
}

static Vec4 s_script_pixel_decode(const u8 *pixel, u32 bytes_per_channel)
{
  float channels[4];
  for (u32 i = 0; i < 4u; ++i)
  {
    if (bytes_per_channel == 1u) channels[i] = pixel[i] / 255.0f;
    else
    {
      u16 channel;
      memcpy(&channel, pixel + i * 2u, sizeof(channel));
      channels[i] = channel / 65535.0f;
    }
  }
  return (Vec4){channels[0], channels[1], channels[2], channels[3]};
}

static bool s_script_image_dimensions_valid(u32 width, u32 height)
{
  return width && height && width <= S_SCRIPT_IMAGE_DIMENSION_LIMIT &&
      height <= S_SCRIPT_IMAGE_DIMENSION_LIMIT;
}

static bool s_script_image_info(LDKAssetManager *assets, LDKAssetImage image,
    LDKImageInfo *info)
{
  const LDKAssetImageData *data = assets ? ldk_asset_manager_image_get_const(assets, image) : NULL;
  return data && data->image && ldk_image_get_info(data->image, info) &&
      info->pixels && info->channel_count == 4u &&
      (info->format == LDK_IMAGE_FORMAT_RGBA8_UNORM || info->format == LDK_IMAGE_FORMAT_RGBA16_UNORM) &&
      (info->bytes_per_channel == 1u || info->bytes_per_channel == 2u) &&
      info->byte_count <= SIZE_MAX;
}

static LDKAssetImage s_script_image_create(LDKAssetManager *assets, u32 width,
    u32 height, LDKImageFormat format, const u8 *pixels)
{
  LDKAssetImage image = ldk_asset_manager_image_create_format(assets, width, height, format, pixels);
  if (!s_procedural_track((LDKAssetHandle){image.h}, LDK_ASSET_TYPE_IMAGE))
  {
    if (!x_handle_is_null(image.h)) ldk_asset_manager_image_unload(assets, image);
    return ldk_asset_image_null();
  }
  return image;
}

LDKAssetImage ldk_script_image_create(u32 width, u32 height, bool high_precision, Vec4 color)
{
  LDKAssetManager *assets = s_procedural_manager();
  if (!assets || !s_procedural_owner || !s_script_image_dimensions_valid(width, height))
    return ldk_asset_image_null();
  u32 channel_bytes = high_precision ? 2u : 1u;
  u32 pixel_bytes = channel_bytes * 4u;
  u8 pixel[8];
  if (!s_script_pixel_encode(color, channel_bytes, pixel)) return ldk_asset_image_null();
  size_t byte_count = (size_t)width * height * pixel_bytes;
  u8 *pixels = malloc(byte_count);
  if (!pixels) return ldk_asset_image_null();
  for (size_t offset = 0; offset < byte_count; offset += pixel_bytes)
    memcpy(pixels + offset, pixel, pixel_bytes);
  LDKAssetImage image = s_script_image_create(assets, width, height,
      high_precision ? LDK_IMAGE_FORMAT_RGBA16_UNORM : LDK_IMAGE_FORMAT_RGBA8_UNORM, pixels);
  free(pixels);
  return image;
}

LDKAssetImage ldk_script_image_clone(LDKAssetImage source)
{
  LDKAssetManager *assets = s_procedural_manager();
  LDKImageInfo info;
  if (!s_procedural_owner || !s_script_image_info(assets, source, &info) ||
      !s_script_image_dimensions_valid(info.width, info.height)) return ldk_asset_image_null();
  LDKScriptProceduralAsset *entry = s_procedural_find((LDKAssetHandle){source.h}, LDK_ASSET_TYPE_IMAGE);
  return s_script_image_create(assets, info.width, info.height, info.format,
      entry && entry->pending_pixels ? entry->pending_pixels : info.pixels);
}

bool ldk_script_image_pixel_get(LDKAssetImage image, u32 x, u32 y, Vec4 *color)
{
  if (!color) return false;
  *color = (Vec4){0};
  LDKImageInfo info;
  if (!s_script_image_info(s_procedural_manager(), image, &info) ||
      x >= info.width || y >= info.height) return false;
  LDKScriptProceduralAsset *entry = s_procedural_find((LDKAssetHandle){image.h}, LDK_ASSET_TYPE_IMAGE);
  const u8 *pixels = entry && entry->pending_pixels ? entry->pending_pixels : info.pixels;
  size_t offset = ((size_t)y * info.width + x) * 4u * info.bytes_per_channel;
  *color = s_script_pixel_decode(pixels + offset, info.bytes_per_channel);
  return true;
}

bool ldk_script_image_region_fill(LDKAssetImage image, u32 x, u32 y,
    u32 width, u32 height, Vec4 color)
{
  LDKScriptProceduralAsset *entry = s_procedural_find((LDKAssetHandle){image.h}, LDK_ASSET_TYPE_IMAGE);
  LDKImageInfo info;
  if (!entry || !s_script_image_info(s_procedural_manager(), image, &info) ||
      !width || !height || x >= info.width || y >= info.height ||
      width > info.width - x || height > info.height - y) return false;
  u8 pixel[8];
  if (!s_script_pixel_encode(color, info.bytes_per_channel, pixel)) return false;
  if (!entry->pending_pixels)
  {
    entry->pending_pixels = malloc((size_t)info.byte_count);
    if (!entry->pending_pixels) return false;
    memcpy(entry->pending_pixels, info.pixels, (size_t)info.byte_count);
  }
  size_t pixel_bytes = 4u * info.bytes_per_channel;
  size_t stride = (size_t)info.width * pixel_bytes;
  u8 *row = entry->pending_pixels + (size_t)y * stride + (size_t)x * pixel_bytes;
  for (u32 col = 0; col < width; ++col)
    memcpy(row + (size_t)col * pixel_bytes, pixel, pixel_bytes);
  for (u32 i = 1u; i < height; ++i)
    memcpy(row + (size_t)i * stride, row, (size_t)width * pixel_bytes);
  return true;
}

bool ldk_script_image_pixel_set(LDKAssetImage image, u32 x, u32 y, Vec4 color)
{
  return ldk_script_image_region_fill(image, x, y, 1u, 1u, color);
}

bool ldk_script_image_fill(LDKAssetImage image, Vec4 color)
{
  LDKImageInfo info;
  return s_script_image_info(s_procedural_manager(), image, &info) &&
      ldk_script_image_region_fill(image, 0u, 0u, info.width, info.height, color);
}

bool ldk_script_image_apply(LDKAssetImage image)
{
  LDKScriptProceduralAsset *entry = s_procedural_find((LDKAssetHandle){image.h}, LDK_ASSET_TYPE_IMAGE);
  LDKAssetManager *assets = s_procedural_manager();
  LDKAssetImageData *data = assets ? ldk_asset_manager_image_get(assets, image) : NULL;
  if (!entry || !data || !data->image) return false;
  if (!entry->pending_pixels) return true;
  if (!ldk_image_pixels_set(data->image, entry->pending_pixels, ldk_image_get_byte_count(data->image)))
    return false;
  LDKRenderer *renderer = ldk_module_get(LDK_MODULE_RENDERER);
  /* CPU data is published even if an upload fails. Retain the staged data so
   * the caller can retry Apply and update all cached variants again. */
  if (renderer && renderer->is_initialized && !ldk_renderer_image_refresh(renderer, assets, image))
    return false;
  free(entry->pending_pixels);
  entry->pending_pixels = NULL;
  return true;
}

static bool s_script_joystick_button(const char *name, LDKJoystickButton *out)
{
  if (!name || !out) return false;
#define X(key, label, value) if (!strcmp(name, #key)) { *out = key; return true; }
  LDK_JOYSTICK_BUTTONS
#undef X
  return false;
}

static bool s_script_joystick_axis(const char *name, LDKJoystickAxis *out)
{
  if (!name || !out) return false;
#define X(key, label, value) if (!strcmp(name, #key)) { *out = key; return true; }
  LDK_JOYSTICK_AXIS
#undef X
  return false;
}

bool ldk_script_input_action_define_digital(const char *action)
{
  return ldk_input_action_define(action, LDK_INPUT_ACTION_DIGITAL, false);
}

bool ldk_script_input_action_define_axis(const char *action, bool delta)
{
  return ldk_input_action_define(action, LDK_INPUT_ACTION_AXIS1D, delta);
}

bool ldk_script_input_action_define_axis2d(const char *action, bool delta)
{
  return ldk_input_action_define(action, LDK_INPUT_ACTION_AXIS2D, delta);
}

bool ldk_script_input_action_bind_key(const char *action, const char *key, Vec2 scale)
{
  LDKKeycode code;
  return s_script_keycode(key, &code) && ldk_input_action_bind(action,
      (LDKInputBinding){LDK_INPUT_BINDING_KEY, (u32)code, 0, scale, 0.0f});
}

bool ldk_script_input_action_bind_mouse(const char *action, const char *button, Vec2 scale)
{
  LDKMouseButton code;
  return s_script_mouse_button(button, &code) && ldk_input_action_bind(action,
      (LDKInputBinding){LDK_INPUT_BINDING_MOUSE_BUTTON, (u32)code, 0, scale, 0.0f});
}

bool ldk_script_input_action_bind_joystick_button(const char *action, u32 joystick,
    const char *button, Vec2 scale)
{
  LDKJoystickButton code;
  return s_script_joystick_button(button, &code) && ldk_input_action_bind(action,
      (LDKInputBinding){LDK_INPUT_BINDING_JOYSTICK_BUTTON, (u32)code, joystick, scale, 0.0f});
}

bool ldk_script_input_action_bind_joystick_axis(const char *action, u32 joystick,
    const char *axis, Vec2 scale, float dead_zone)
{
  LDKJoystickAxis code;
  return s_script_joystick_axis(axis, &code) && ldk_input_action_bind(action,
      (LDKInputBinding){LDK_INPUT_BINDING_JOYSTICK_AXIS, (u32)code, joystick, scale, dead_zone});
}

bool ldk_script_input_action_bind_joystick_stick(const char *action, u32 joystick,
    bool right_stick, Vec2 scale, float dead_zone)
{
  return ldk_input_action_bind(action, (LDKInputBinding){LDK_INPUT_BINDING_JOYSTICK_STICK,
      right_stick ? LDK_JOYSTICK_AXIS_RX : LDK_JOYSTICK_AXIS_LX, joystick, scale, dead_zone});
}

bool ldk_script_input_action_bind_mouse_delta(const char *action, Vec2 scale)
{
  return ldk_input_action_bind(action,
      (LDKInputBinding){LDK_INPUT_BINDING_MOUSE_DELTA, 0, 0, scale, 0.0f});
}

bool ldk_script_input_action_bind_mouse_wheel(const char *action, Vec2 scale)
{
  return ldk_input_action_bind(action,
      (LDKInputBinding){LDK_INPUT_BINDING_MOUSE_WHEEL, 0, 0, scale, 0.0f});
}

u32 ldk_script_joystick_count(void)
{
  return ldk_os_joystick_count();
}

bool ldk_script_joystick_is_connected(u32 joystick)
{
  return joystick < LDK_JOYSTICK_MAX && ldk_os_joystick_is_connected((LDKJoystickID)joystick) != 0;
}

#define S_SCRIPT_JOYSTICK_BUTTON(name, query) \
  bool name(u32 joystick, const char *button) \
  { \
    LDKJoystickButton code; \
    if (joystick >= LDK_JOYSTICK_MAX || !s_script_joystick_button(button, &code)) return false; \
    LDKJoystickState state; \
    ldk_os_joystick_state_get(&state, (LDKJoystickID)joystick); \
    return query(&state, code); \
  }
S_SCRIPT_JOYSTICK_BUTTON(ldk_script_joystick_button_is_pressed, ldk_os_joystick_button_is_pressed)
S_SCRIPT_JOYSTICK_BUTTON(ldk_script_joystick_button_down, ldk_os_joystick_button_down)
S_SCRIPT_JOYSTICK_BUTTON(ldk_script_joystick_button_up, ldk_os_joystick_button_up)
#undef S_SCRIPT_JOYSTICK_BUTTON

float ldk_script_joystick_axis_get(u32 joystick, const char *axis)
{
  LDKJoystickAxis code;
  if (joystick >= LDK_JOYSTICK_MAX || !s_script_joystick_axis(axis, &code)) return 0.0f;
  LDKJoystickState state;
  ldk_os_joystick_state_get(&state, (LDKJoystickID)joystick);
  return ldk_os_joystick_axis_get(&state, code);
}

bool ldk_script_joystick_vibration_set(u32 joystick, float left, float right)
{
  if (!isfinite(left) || !isfinite(right) || !ldk_script_joystick_is_connected(joystick)) return false;
  ldk_os_joystick_vibration_left_set((LDKJoystickID)joystick, s_script_unit(left));
  ldk_os_joystick_vibration_right_set((LDKJoystickID)joystick, s_script_unit(right));
  if (s_procedural_owner) s_procedural_owner->joystick_vibration_mask |= 1u << joystick;
  return true;
}

static LDKScriptMeshBuilder *s_builder_find(u64 id)
{
  if (!s_procedural_owner || !id) return NULL;
  for (LDKScriptMeshBuilder *builder = s_procedural_owner->builders;
       builder; builder = builder->next)
    if (builder->id == id) return builder;
  return NULL;
}

u64 ldk_script_mesh_builder_create(void)
{
  if (!s_procedural_owner || s_builder_next_id == UINT64_MAX) return 0;
  LDKScriptMeshBuilder *builder = calloc(1, sizeof(*builder));
  if (!builder) return 0;
  builder->id = ++s_builder_next_id;
  builder->next = s_procedural_owner->builders;
  s_procedural_owner->builders = builder;
  return builder->id;
}

bool ldk_script_mesh_builder_destroy(u64 builder)
{
  if (!s_procedural_owner || !builder) return false;
  LDKScriptMeshBuilder **link = &s_procedural_owner->builders;
  while (*link && (*link)->id != builder) link = &(*link)->next;
  if (!*link) return false;
  LDKScriptMeshBuilder *entry = *link;
  *link = entry->next;
  s_builder_free(entry);
  return true;
}

bool ldk_script_mesh_builder_clear(u64 builder)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  if (!entry) return false;
  entry->mesh.vertex_count = 0;
  entry->mesh.index_count = 0;
  return true;
}

static bool s_builder_reserve(void **data, u32 *capacity, u32 required,
    u32 limit, size_t stride)
{
  if (required > limit) return false;
  if (required <= *capacity) return true;
  u32 count = *capacity ? *capacity : 16u;
  while (count < required)
    count = count > limit / 2u ? limit : count * 2u;
  if ((size_t)count > SIZE_MAX / stride) return false;
  void *allocation = realloc(*data, (size_t)count * stride);
  if (!allocation) return false;
  *data = allocation;
  *capacity = count;
  return true;
}

static bool s_builder_vertex_make(Vec3 position, Vec3 normal, Vec2 uv,
    u32 color, LDKMeshVertex *vertex)
{
  if (!s_script_vec3_finite(position) || !s_script_vec3_finite(normal) ||
      !isfinite(uv.x) || !isfinite(uv.y)) return false;
  *vertex = (LDKMeshVertex){0};
  vertex->position = position;
  vertex->normal = normal;
  vertex->uv = uv;
  vertex->color = LDK_RGBA32(color);
  return true;
}

u32 ldk_script_mesh_builder_vertex_add(u64 builder, Vec3 position,
    Vec3 normal, Vec2 uv, u32 color)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  LDKMeshVertex vertex;
  if (!entry || !s_builder_vertex_make(position, normal, uv, color, &vertex))
    return UINT32_MAX;
  void *vertices = entry->mesh.vertices;
  if (!s_builder_reserve(&vertices, &entry->vertex_capacity,
          entry->mesh.vertex_count + 1u, S_SCRIPT_MESH_VERTEX_LIMIT,
          sizeof(LDKMeshVertex))) return UINT32_MAX;
  entry->mesh.vertices = vertices;
  u32 index = entry->mesh.vertex_count++;
  entry->mesh.vertices[index] = vertex;
  return index;
}

bool ldk_script_mesh_builder_vertex_set(u64 builder, u32 index, Vec3 position,
    Vec3 normal, Vec2 uv, u32 color)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  return entry && index < entry->mesh.vertex_count &&
      s_builder_vertex_make(position, normal, uv, color, &entry->mesh.vertices[index]);
}

bool ldk_script_mesh_builder_triangle_add(u64 builder, u32 a, u32 b, u32 c)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  if (!entry || a >= entry->mesh.vertex_count || b >= entry->mesh.vertex_count ||
      c >= entry->mesh.vertex_count || a == b || b == c || c == a) return false;
  void *indices = entry->mesh.indices;
  if (!s_builder_reserve(&indices, &entry->index_capacity,
          entry->mesh.index_count + 3u, S_SCRIPT_MESH_INDEX_LIMIT,
          sizeof(u32))) return false;
  entry->mesh.indices = indices;
  entry->mesh.indices[entry->mesh.index_count++] = a;
  entry->mesh.indices[entry->mesh.index_count++] = b;
  entry->mesh.indices[entry->mesh.index_count++] = c;
  return true;
}

u32 ldk_script_mesh_builder_vertex_count(u64 builder)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  return entry ? entry->mesh.vertex_count : 0u;
}

u32 ldk_script_mesh_builder_triangle_count(u64 builder)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  return entry ? entry->mesh.index_count / 3u : 0u;
}

bool ldk_script_mesh_builder_normals_recalculate(u64 builder)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  if (!entry || !entry->mesh.vertex_count || !entry->mesh.index_count) return false;
  LDKMeshData *mesh = &entry->mesh;
  /* Area-weighted normals, with a temporary buffer so failure never changes
   * the existing normals. Unreferenced or degenerate vertices get zero. */
  Vec3 *normals = calloc(mesh->vertex_count, sizeof(*normals));
  if (!normals) return false;
  bool ok = true;
  for (u32 i = 0; i < mesh->index_count; i += 3u)
  {
    u32 a = mesh->indices[i], b = mesh->indices[i + 1u], c = mesh->indices[i + 2u];
    Vec3 normal = vec3_cross(vec3_sub(mesh->vertices[b].position, mesh->vertices[a].position),
        vec3_sub(mesh->vertices[c].position, mesh->vertices[a].position));
    normals[a] = vec3_add(normals[a], normal);
    normals[b] = vec3_add(normals[b], normal);
    normals[c] = vec3_add(normals[c], normal);
    if (!s_script_vec3_finite(normals[a]) || !s_script_vec3_finite(normals[b]) ||
        !s_script_vec3_finite(normals[c])) { ok = false; break; }
  }
  if (ok)
    for (u32 i = 0; i < mesh->vertex_count; ++i)
    {
      Vec3 n = normals[i];
      double length = sqrt((double)n.x * n.x + (double)n.y * n.y + (double)n.z * n.z);
      mesh->vertices[i].normal = length > 0.0 ?
          (Vec3){(float)(n.x / length), (float)(n.y / length), (float)(n.z / length)} : (Vec3){0};
    }
  free(normals);
  return ok;
}

LDKAssetMesh ldk_script_mesh_builder_build(u64 builder)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  LDKAssetManager *assets = s_procedural_manager();
  if (!entry || !assets || !entry->mesh.vertex_count || !entry->mesh.index_count)
    return ldk_asset_mesh_null();
  LDKAssetMesh mesh = ldk_asset_manager_mesh_create(assets, entry->mesh.vertices,
      entry->mesh.vertex_count, entry->mesh.indices, entry->mesh.index_count);
  if (!s_procedural_track((LDKAssetHandle){mesh.h}, LDK_ASSET_TYPE_MESH))
  {
    ldk_asset_manager_mesh_unload(assets, mesh);
    return ldk_asset_mesh_null();
  }
  return mesh;
}

bool ldk_script_mesh_builder_update(u64 builder, LDKAssetMesh mesh)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  LDKAssetManager *assets = s_procedural_manager();
  if (!entry || !assets || !entry->mesh.vertex_count || !entry->mesh.index_count ||
      !s_procedural_owns((LDKAssetHandle){mesh.h}, LDK_ASSET_TYPE_MESH)) return false;
  LDKAssetMeshData *data = ldk_asset_manager_mesh_get(assets, mesh);
  if (!data || data->mesh_count || data->primitive != LDK_MESH_PRIMITIVE_COUNT) return false;
  size_t vb = (size_t)entry->mesh.vertex_count * sizeof(LDKMeshVertex);
  size_t ib = (size_t)entry->mesh.index_count * sizeof(u32);
  LDKMeshVertex *vertices = malloc(vb);
  u32 *indices = malloc(ib);
  if (!vertices || !indices) { free(vertices); free(indices); return false; }
  memcpy(vertices, entry->mesh.vertices, vb);
  memcpy(indices, entry->mesh.indices, ib);
  LDKRendererMeshDesc desc = {0};
  desc.vertices = vertices;
  desc.vertex_count = entry->mesh.vertex_count;
  desc.indices = indices;
  desc.index_count = entry->mesh.index_count;
  LDKRenderer *renderer = ldk_module_get(LDK_MODULE_RENDERER);
  if (renderer && !ldk_renderer_mesh_asset_update(renderer, mesh, 0u, &desc))
  {
    free(vertices);
    free(indices);
    return false;
  }
  ldk_mesh_data_destroy(&data->mesh);
  data->mesh = (LDKMeshData){vertices, entry->mesh.vertex_count, indices, entry->mesh.index_count, false};
  return true;
}

static LDKInstancedMeshSource *s_script_instances(LDKEntity entity)
{
  return ldk_engine_is_initialized() ?
      ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE) : NULL;
}

static bool s_instance_transform_valid(Mat4 transform)
{
  for (u32 i = 0; i < 16u; ++i)
    if (!isfinite(transform.m[i])) return false;
  return true;
}

bool ldk_script_instance_count_set(LDKEntity entity, u32 count)
{
  return ldk_instanced_mesh_source_resize_instances(s_script_instances(entity), count);
}

u32 ldk_script_instance_count_get(LDKEntity entity)
{
  LDKInstancedMeshSource *source = s_script_instances(entity);
  return source ? source->instance_count : 0u;
}

bool ldk_script_instance_transform_set(LDKEntity entity, u32 index, Mat4 transform)
{
  LDKInstancedMeshSource *source = s_script_instances(entity);
  if (!source || index >= source->instance_count || !s_instance_transform_valid(transform)) return false;
  source->instances[index] = transform;
  return true;
}

bool ldk_script_instance_transform_get(LDKEntity entity, u32 index, Mat4 *transform)
{
  if (!transform) return false;
  *transform = mat4_identity();
  LDKInstancedMeshSource *source = s_script_instances(entity);
  if (!source || index >= source->instance_count) return false;
  *transform = source->instances[index];
  return true;
}

bool ldk_script_instance_color_set(LDKEntity entity, u32 index, u32 color)
{
  LDKInstancedMeshSource *source = s_script_instances(entity);
  if (!source || index >= source->instance_count) return false;
  source->instance_colors[index] = color;
  return true;
}

bool ldk_script_instance_color_get(LDKEntity entity, u32 index, u32 *color)
{
  if (!color) return false;
  *color = 0u;
  LDKInstancedMeshSource *source = s_script_instances(entity);
  if (!source || index >= source->instance_count) return false;
  *color = source->instance_colors[index];
  return true;
}

u32 ldk_script_instance_add(LDKEntity entity, Mat4 transform, u32 color)
{
  LDKInstancedMeshSource *source = s_script_instances(entity);
  if (!source || source->instance_count == UINT32_MAX ||
      !s_instance_transform_valid(transform)) return UINT32_MAX;
  u32 index = source->instance_count;
  if (!ldk_instanced_mesh_source_resize_instances(source, index + 1u)) return UINT32_MAX;
  source->instances[index] = transform;
  source->instance_colors[index] = color;
  return index;
}

bool ldk_script_instance_remove(LDKEntity entity, u32 index)
{
  LDKInstancedMeshSource *source = s_script_instances(entity);
  if (!source || index >= source->instance_count) return false;
  u32 remaining = source->instance_count - index - 1u;
  if (remaining)
  {
    memmove(source->instances + index, source->instances + index + 1u,
        (size_t)remaining * sizeof(Mat4));
    memmove(source->instance_colors + index, source->instance_colors + index + 1u,
        (size_t)remaining * sizeof(u32));
  }
  --source->instance_count;
  return true;
}

bool ldk_script_instance_clear(LDKEntity entity)
{
  return ldk_script_instance_count_set(entity, 0u);
}

static LDKAssetMaterial s_script_material_create(const LDKMaterialDesc *desc)
{
  LDKAssetManager *assets = s_procedural_manager();
  if (!assets || !s_procedural_owner) return ldk_asset_material_null();
  LDKAssetMaterial material = ldk_asset_manager_material_runtime_create(assets, desc);
  if (!s_procedural_track((LDKAssetHandle){material.h}, LDK_ASSET_TYPE_MATERIAL))
  {
    ldk_asset_manager_material_runtime_destroy(assets, material);
    return ldk_asset_material_null();
  }
  return material;
}

LDKAssetMaterial ldk_script_material_create(bool textured, bool lit)
{
  LDKMaterialDesc desc;
  LDKMaterialType type = textured ?
      (lit ? LDK_MATERIAL_TYPE_TEXTURED : LDK_MATERIAL_TYPE_TEXTURED_UNLIT) :
      (lit ? LDK_MATERIAL_TYPE_VERTEX_COLOR : LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT);
  if (!ldk_material_desc_defaults(type, &desc)) return ldk_asset_material_null();
  return s_script_material_create(&desc);
}

LDKAssetMaterial ldk_script_material_clone(LDKAssetMaterial source)
{
  LDKAssetManager *assets = s_procedural_manager();
  const LDKAssetMaterialData *data = assets ? ldk_asset_manager_material_get_const(assets, source) : NULL;
  return data ? s_script_material_create(&data->descriptor) : ldk_asset_material_null();
}

static bool s_script_material_edit(LDKAssetMaterial material, LDKMaterialDesc *desc)
{
  LDKAssetManager *assets = s_procedural_manager();
  if (!assets || !s_procedural_owns((LDKAssetHandle){material.h}, LDK_ASSET_TYPE_MATERIAL)) return false;
  const LDKAssetMaterialData *data = ldk_asset_manager_material_get_const(assets, material);
  if (!data) return false;
  *desc = data->descriptor;
  return true;
}

static bool s_script_material_commit(LDKAssetMaterial material, const LDKMaterialDesc *desc)
{
  return ldk_asset_manager_material_update(s_procedural_manager(), material, desc);
}

static bool s_script_material_textured(const LDKMaterialDesc *desc)
{
  return desc->type == LDK_MATERIAL_TYPE_TEXTURED || desc->type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT;
}

bool ldk_script_material_color_set(LDKAssetMaterial material, u32 color)
{
  LDKMaterialDesc desc;
  if (!s_script_material_edit(material, &desc)) return false;
  if (s_script_material_textured(&desc)) desc.args.textured.color = color;
  else desc.args.vertex_color.color = color;
  return s_script_material_commit(material, &desc);
}

bool ldk_script_material_texture_set(LDKAssetMaterial material, u32 slot, LDKAssetImage image)
{
  LDKMaterialDesc desc;
  if (!s_script_material_edit(material, &desc) ||
      (slot == LDK_MATERIAL_TEXTURE_SLOT_ALBEDO && !s_script_material_textured(&desc)) ||
      (!x_handle_is_null(image.h) && !ldk_asset_manager_image_is_alive(s_procedural_manager(), image))) return false;
  return ldk_material_texture_slot_set(&desc, slot, image) && s_script_material_commit(material, &desc);
}

LDKAssetImage ldk_script_material_texture_get(LDKAssetMaterial material, u32 slot)
{
  LDKAssetManager *assets = s_procedural_manager();
  const LDKAssetMaterialData *data = assets ? ldk_asset_manager_material_get_const(assets, material) : NULL;
  return data ? ldk_material_texture_slot_get(&data->descriptor, slot) : ldk_asset_image_null();
}

bool ldk_script_material_specular_set(LDKAssetMaterial material, float value)
{
  LDKMaterialDesc desc;
  if (!isfinite(value) || value < 0.0f || !s_script_material_edit(material, &desc)) return false;
  desc.surface.specular = value;
  return s_script_material_commit(material, &desc);
}

bool ldk_script_material_shininess_set(LDKAssetMaterial material, float value)
{
  LDKMaterialDesc desc;
  if (!isfinite(value) || value < 0.0f || !s_script_material_edit(material, &desc)) return false;
  desc.surface.shininess = value;
  return s_script_material_commit(material, &desc);
}

bool ldk_script_material_emission_set(LDKAssetMaterial material, float value)
{
  LDKMaterialDesc desc;
  if (!isfinite(value) || value < 0.0f || !s_script_material_edit(material, &desc)) return false;
  desc.surface.emission = value;
  return s_script_material_commit(material, &desc);
}

static bool s_script_material_uv_set(LDKAssetMaterial material, u32 slot, Vec2 value, bool scale)
{
  LDKMaterialDesc desc;
  if (slot >= LDK_MATERIAL_TEXTURE_SLOT_COUNT || !isfinite(value.x) || !isfinite(value.y) ||
      !s_script_material_edit(material, &desc) ||
      (slot == LDK_MATERIAL_TEXTURE_SLOT_ALBEDO && !s_script_material_textured(&desc))) return false;
  LDKMaterialTextureSettings settings = ldk_material_texture_settings_get(&desc, slot);
  settings.independent = true;
  if (scale) settings.uv_scale = value;
  else settings.uv_offset = value;
  desc.texture_settings[slot] = settings;
  return s_script_material_commit(material, &desc);
}

bool ldk_script_material_uv_scale_set(LDKAssetMaterial material, u32 slot, Vec2 scale)
{
  return s_script_material_uv_set(material, slot, scale, true);
}

bool ldk_script_material_uv_offset_set(LDKAssetMaterial material, u32 slot, Vec2 offset)
{
  return s_script_material_uv_set(material, slot, offset, false);
}

static bool s_script_ray_make(Vec3 origin, Vec3 direction, LDKRay *ray)
{
  return s_script_vec3_finite(origin) && s_script_vec3_finite(direction) &&
      isfinite(vec3_len2(direction)) && ldk_ray_make(origin, direction, ray);
}

static bool s_script_ray_hit_valid(const LDKRaycastHit *hit)
{
  return s_script_vec3_finite(hit->position) && s_script_vec3_finite(hit->normal) &&
      isfinite(hit->distance) && hit->distance >= 0.0f;
}

static bool s_script_ray_outputs(bool found, const LDKRaycastHit *hit,
    Vec3 *position, Vec3 *normal, float *distance)
{
  found = found && s_script_ray_hit_valid(hit);
  if (position) *position = found ? hit->position : (Vec3){0};
  if (normal) *normal = found ? hit->normal : (Vec3){0};
  if (distance) *distance = found ? hit->distance : 0.0f;
  return found;
}

bool ldk_script_raycast_plane(Vec3 origin, Vec3 direction, Vec3 plane_point,
    Vec3 plane_normal, Vec3 *position, Vec3 *normal, float *distance)
{
  LDKRay ray;
  LDKRaycastHit hit = {0};
  bool found = s_script_ray_make(origin, direction, &ray) &&
      s_script_vec3_finite(plane_point) && s_script_vec3_finite(plane_normal) &&
      isfinite(vec3_len2(plane_normal)) && ldk_raycast_plane(ray, plane_point, plane_normal, &hit);
  return s_script_ray_outputs(found, &hit, position, normal, distance);
}

bool ldk_script_raycast_triangle(Vec3 origin, Vec3 direction, Vec3 a, Vec3 b,
    Vec3 c, Vec3 *position, Vec3 *normal, float *distance)
{
  LDKRay ray;
  LDKRaycastHit hit = {0};
  bool found = s_script_ray_make(origin, direction, &ray) && s_script_vec3_finite(a) &&
      s_script_vec3_finite(b) && s_script_vec3_finite(c) && ldk_raycast_triangle(ray, a, b, c, &hit);
  return s_script_ray_outputs(found, &hit, position, normal, distance);
}

bool ldk_script_raycast_mesh(Vec3 origin, Vec3 direction, LDKAssetMesh asset,
    u32 mesh_index, Vec3 *position, Vec3 *normal, float *distance)
{
  LDKRay ray;
  LDKRaycastHit hit = {0};
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKMeshData *mesh = assets ? ldk_asset_manager_mesh_data_at(assets, asset, mesh_index) : NULL;
  bool found = mesh && s_script_ray_make(origin, direction, &ray) && ldk_raycast_mesh(ray, mesh, &hit);
  return s_script_ray_outputs(found, &hit, position, normal, distance);
}

bool ldk_script_raycast_mesh_transformed(Vec3 origin, Vec3 direction, LDKAssetMesh asset,
    u32 mesh_index, Mat4 world, Vec3 *position, Vec3 *normal, float *distance)
{
  LDKRay ray;
  LDKRaycastHit hit = {0};
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKMeshData *mesh = assets ? ldk_asset_manager_mesh_data_at(assets, asset, mesh_index) : NULL;
  bool found = mesh && s_script_ray_make(origin, direction, &ray) &&
      ldk_raycast_mesh_transformed(ray, mesh, world, &hit);
  return s_script_ray_outputs(found, &hit, position, normal, distance);
}

static bool s_script_raycast_entity(LDKAssetManager *assets, LDKRay ray,
    LDKEntity entity, LDKRaycastHit *hit)
{
  const LDKMeshSource *source = ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_MESH_SOURCE);
  if (!source || !ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_MESH_SOURCE)) return false;
  const LDKMeshData *mesh = ldk_asset_manager_mesh_data_at(assets, source->source_asset, source->mesh_index);
  Mat4 world;
  return mesh && ldk_scenegraph_update_entity(entity) && ldk_transform_get_world_matrix(entity, &world) &&
      ldk_raycast_mesh_transformed(ray, mesh, world, hit) && s_script_ray_hit_valid(hit);
}

bool ldk_script_raycast_entity(Vec3 origin, Vec3 direction, LDKEntity entity,
    Vec3 *position, Vec3 *normal, float *distance)
{
  LDKRay ray;
  LDKRaycastHit hit = {0};
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  bool found = assets && s_script_ray_make(origin, direction, &ray) && s_script_raycast_entity(assets, ray, entity, &hit);
  return s_script_ray_outputs(found, &hit, position, normal, distance);
}

typedef struct LDKScriptRaycastScene
{
  LDKAssetManager *assets;
  LDKRay ray;
  float max_distance;
  LDKEntity entity;
  LDKRaycastHit hit;
} LDKScriptRaycastScene;

static bool s_script_raycast_scene_visit(LDKEntity entity, LDKEntityInfo *info, void *user)
{
  LDKScriptRaycastScene *query = user;
  if (info->internal_flags & (LDK_ENTITY_INTERNAL_EDITOR | LDK_ENTITY_INTERNAL_PENDING_DELETE)) return true;
  LDKRaycastHit hit;
  if (s_script_raycast_entity(query->assets, query->ray, entity, &hit) &&
      hit.distance <= query->max_distance &&
      (x_handle_is_null(query->entity) || hit.distance < query->hit.distance))
  {
    query->entity = entity;
    query->hit = hit;
  }
  return true;
}

LDKEntity ldk_script_raycast_scene_meshes(Vec3 origin, Vec3 direction, float max_distance,
    Vec3 *position, Vec3 *normal, float *distance)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  LDKScriptRaycastScene query = {.assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER),
      .max_distance = max_distance, .entity = x_handle_null()};
  if (registry && query.assets && isfinite(max_distance) && max_distance >= 0.0f &&
      s_script_ray_make(origin, direction, &query.ray))
    ldk_entity_foreach(registry, s_script_raycast_scene_visit, &query);
  s_script_ray_outputs(!x_handle_is_null(query.entity), &query.hit, position, normal, distance);
  return query.entity;
}

bool ldk_script_screen_ray(LDKEntity camera, Vec2 screen_position, Vec2 viewport_size,
    Vec3 *origin, Vec3 *direction)
{
  return ldk_camera_screen_to_ray(camera, screen_position, viewport_size, origin, direction);
}

static bool s_spatial_result(bool found, const LDKSpatialRaycastHit *hit,
    LDKEntity *entity, Vec3 *position, Vec3 *normal, float *distance)
{
  if (entity) *entity = found ? hit->entity : x_handle_null();
  if (position) *position = found ? hit->hit.position : (Vec3){0};
  if (normal) *normal = found ? hit->hit.normal : (Vec3){0};
  if (distance) *distance = found ? hit->hit.distance : 0.0f;
  return found;
}

bool ldk_script_raycast(Vec3 origin, Vec3 direction, float max_distance,
    u32 layer_mask, LDKEntity ignore_entity, LDKEntity *entity,
    Vec3 *position, Vec3 *normal, float *distance)
{
  LDKSpatialRaycastHit hit;
  bool found = layer_mask <= UINT16_MAX &&
      ldk_spatial_raycast((LDKRay){origin, direction},
          max_distance, (u16)layer_mask, ignore_entity, &hit);
  return s_spatial_result(found, &hit, entity, position, normal, distance);
}

bool ldk_script_screen_raycast(LDKEntity camera, Vec2 screen_position,
    float max_distance, u32 layer_mask, LDKEntity ignore_entity,
    LDKEntity *entity, Vec3 *position, Vec3 *normal, float *distance)
{
  Vec2 size = ldki_input_game_view_size();
  Vec3 origin, direction;
  if (screen_position.x >= 0 && screen_position.y >= 0 &&
      screen_position.x < size.x && screen_position.y < size.y &&
      ldk_camera_screen_to_ray(camera, screen_position, size, &origin, &direction))
    return ldk_script_raycast(origin, direction, max_distance, layer_mask,
        ignore_entity, entity, position, normal, distance);
  return s_spatial_result(false, NULL, entity, position, normal, distance);
}

bool ldk_script_mouse_raycast(LDKEntity camera, float max_distance,
    u32 layer_mask, LDKEntity ignore_entity, LDKEntity *entity,
    Vec3 *position, Vec3 *normal, float *distance)
{
  if (!ldk_engine_is_initialized())
    return s_spatial_result(false, NULL, entity, position, normal, distance);
  return ldk_script_screen_raycast(camera, ldk_script_mouse_position(),
      max_distance, layer_mask, ignore_entity, entity, position, normal, distance);
}

bool ldk_script_sphere_cast(Vec3 center, float radius, Vec3 direction,
    float max_distance, u32 layer_mask, LDKEntity ignore_entity,
    LDKEntity *entity, Vec3 *position, Vec3 *normal, float *distance)
{
  LDKSpatialRaycastHit hit;
  bool found = layer_mask <= UINT16_MAX &&
      ldk_spatial_sphere_cast(center, radius, direction,
          max_distance, (u16)layer_mask, ignore_entity, &hit);
  return s_spatial_result(found, &hit, entity, position, normal, distance);
}

bool ldk_script_box_cast(Vec3 center, Vec3 half_extents, Quat rotation,
    Vec3 direction, float max_distance, u32 layer_mask,
    LDKEntity ignore_entity, LDKEntity *entity, Vec3 *position, Vec3 *normal,
    float *distance)
{
  LDKSpatialRaycastHit hit;
  bool found = layer_mask <= UINT16_MAX &&
      ldk_spatial_box_cast(center, half_extents, rotation, direction,
          max_distance, (u16)layer_mask, ignore_entity, &hit);
  return s_spatial_result(found, &hit, entity, position, normal, distance);
}

bool ldk_script_capsule_cast(Vec3 a, Vec3 b, float radius, Vec3 direction,
    float max_distance, u32 layer_mask, LDKEntity ignore_entity,
    LDKEntity *entity, Vec3 *position, Vec3 *normal, float *distance)
{
  LDKSpatialRaycastHit hit;
  bool found = layer_mask <= UINT16_MAX &&
      ldk_spatial_capsule_cast(a, b, radius, direction,
          max_distance, (u16)layer_mask, ignore_entity, &hit);
  return s_spatial_result(found, &hit, entity, position, normal, distance);
}

static LDKScriptCollection *s_overlap_array(u32 *count)
{
  if (count) *count = 0;
  if (!s_procedural_owner || !s_procedural_owner->active_node) return NULL;
  u32 id = s_procedural_owner->active_node;
  for (LDKScriptCollection *entry = s_procedural_owner->collections;
      entry; entry = entry->next)
  {
    if (entry->query_node == id)
    {
      x_array_clear(entry->values);
      return entry;
    }
  }
  LDKFunctionValue ref =
      s_collection_create(LDK_TYPE_COLLECTION_OF(LDK_FIELD_ENTITY));
  LDKScriptCollection *entry = s_collection_find(&ref);
  if (entry) entry->query_node = id;
  return entry;
}

static bool s_overlap_add(LDKEntity entity, void *user)
{
  LDKScriptCollection *entry = user;
  return x_array_count(entry->values) < entry->limit &&
      x_array_add(entry->values, &entity) == XARRAY_OK;
}

static LDKScriptEntityArray s_overlap_finish(LDKScriptCollection *entry,
    u32 visited, u32 *count)
{
  if (visited != x_array_count(entry->values))
  {
    x_array_clear(entry->values);
    return 0;
  }
  if (count) *count = visited;
  return entry->id;
}

LDKScriptEntityArray ldk_script_overlap_sphere(Vec3 center, float radius,
    u32 layer_mask, LDKEntity ignore_entity, u32 *count)
{
  LDKScriptCollection *entry = s_overlap_array(count);
  if (!entry || layer_mask > UINT16_MAX) return 0;
  u32 visited = ldk_spatial_overlap_sphere(center, radius,
      (u16)layer_mask, ignore_entity, s_overlap_add, entry);
  return s_overlap_finish(entry, visited, count);
}

LDKScriptEntityArray ldk_script_overlap_box(Vec3 center, Vec3 half_extents,
    Quat rotation, u32 layer_mask, LDKEntity ignore_entity, u32 *count)
{
  LDKScriptCollection *entry = s_overlap_array(count);
  if (!entry || layer_mask > UINT16_MAX) return 0;
  u32 visited = ldk_spatial_overlap_box(center, half_extents, rotation,
      (u16)layer_mask, ignore_entity, s_overlap_add, entry);
  return s_overlap_finish(entry, visited, count);
}

LDKScriptEntityArray ldk_script_overlap_capsule(Vec3 a, Vec3 b, float radius,
    u32 layer_mask, LDKEntity ignore_entity, u32 *count)
{
  LDKScriptCollection *entry = s_overlap_array(count);
  if (!entry || layer_mask > UINT16_MAX) return 0;
  u32 visited = ldk_spatial_overlap_capsule(a, b, radius,
      (u16)layer_mask, ignore_entity, s_overlap_add, entry);
  return s_overlap_finish(entry, visited, count);
}

static const LDKRenderer *s_script_rhi_renderer(void)
{
  const LDKRenderer *renderer = ldk_engine_is_initialized() ?
      ldk_module_get(LDK_MODULE_RENDERER) : NULL;
  return renderer && renderer->rhi &&
      renderer->rhi->backend_type != LDK_RHI_BACKEND_NONE ? renderer : NULL;
}

const char *ldk_script_rhi_backend_name(void)
{
  const LDKRenderer *renderer = s_script_rhi_renderer();
  if (!renderer) return "None";
  switch (renderer->rhi->backend_type)
  {
  case LDK_RHI_BACKEND_OPENGL33: return "OpenGL 3.3";
  default: return "Unknown";
  }
}

static bool s_script_rhi_stats(LDKRHIFrameStats *stats)
{
  const LDKRenderer *renderer = s_script_rhi_renderer();
  *stats = (LDKRHIFrameStats){0};
  if (!renderer) return false;
  *stats = ldk_renderer_last_frame_stats_get(renderer).rhi;
  return true;
}

bool ldk_script_rhi_buffer_activity(u32 *created, u32 *destroyed, u32 *updated)
{
  LDKRHIFrameStats stats;
  bool ok = s_script_rhi_stats(&stats);
  if (created) *created = stats.buffer_create_count;
  if (destroyed) *destroyed = stats.buffer_destroy_count;
  if (updated) *updated = stats.buffer_update_count;
  return ok;
}

bool ldk_script_rhi_texture_activity(u32 *created, u32 *destroyed)
{
  LDKRHIFrameStats stats;
  bool ok = s_script_rhi_stats(&stats);
  if (created) *created = stats.texture_create_count;
  if (destroyed) *destroyed = stats.texture_destroy_count;
  return ok;
}

bool ldk_script_rhi_framebuffer_activity(u32 *created, u32 *destroyed)
{
  LDKRHIFrameStats stats;
  bool ok = s_script_rhi_stats(&stats);
  if (created) *created = stats.framebuffer_create_count;
  if (destroyed) *destroyed = stats.framebuffer_destroy_count;
  return ok;
}

u64 ldk_script_rhi_buffer_upload_bytes(void)
{
  LDKRHIFrameStats stats;
  s_script_rhi_stats(&stats);
  return stats.buffer_update_bytes;
}

bool ldk_script_rhi_geometry_upload_bytes(u64 *vertex, u64 *index, u64 *instance)
{
  LDKRHIFrameStats stats;
  bool ok = s_script_rhi_stats(&stats);
  if (vertex) *vertex = stats.vertex_buffer_update_bytes;
  if (index) *index = stats.index_buffer_update_bytes;
  if (instance) *instance = stats.instance_buffer_update_bytes;
  return ok;
}

bool ldk_script_rhi_other_upload_bytes(u64 *uniform, u64 *other)
{
  LDKRHIFrameStats stats;
  bool ok = s_script_rhi_stats(&stats);
  if (uniform) *uniform = stats.uniform_buffer_update_bytes;
  if (other) *other = stats.other_buffer_update_bytes;
  return ok;
}

static LDKLineComponent *s_script_line(LDKEntity entity)
{
  return ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_LINE);
}

static LDKLineSegment s_script_line_segment(Vec3 start, Vec3 end,
    u32 start_color, u32 end_color, float start_width, float end_width,
    float start_alpha, float end_alpha)
{
  return (LDKLineSegment){.pos_start = start, .pos_end = end,
      .initial_color = start_color, .final_color = end_color,
      .initial_width = start_width, .final_width = end_width,
      .initial_alpha = start_alpha, .final_alpha = end_alpha};
}

bool ldk_script_line_add(LDKEntity entity, Vec3 start, Vec3 end,
    u32 start_color, u32 end_color, float start_width, float end_width,
    float start_alpha, float end_alpha, u32 *index)
{
  if (index) *index = UINT32_MAX;
  LDKLineSegment segment = s_script_line_segment(start, end, start_color, end_color,
      start_width, end_width, start_alpha, end_alpha);
  return ldk_line_segment_add(s_script_line(entity), &segment, index);
}

bool ldk_script_line_set(LDKEntity entity, u32 index, Vec3 start, Vec3 end,
    u32 start_color, u32 end_color, float start_width, float end_width,
    float start_alpha, float end_alpha)
{
  LDKLineSegment segment = s_script_line_segment(start, end, start_color, end_color,
      start_width, end_width, start_alpha, end_alpha);
  return ldk_line_segment_set(s_script_line(entity), index, &segment);
}

bool ldk_script_line_positions_get(LDKEntity entity, u32 index, Vec3 *start, Vec3 *end)
{
  const LDKLineSegment *segment = ldk_line_segment_get(s_script_line(entity), index);
  if (start) *start = segment ? segment->pos_start : (Vec3){0};
  if (end) *end = segment ? segment->pos_end : (Vec3){0};
  return segment != NULL;
}

bool ldk_script_line_colors_get(LDKEntity entity, u32 index, u32 *start_color, u32 *end_color)
{
  const LDKLineSegment *segment = ldk_line_segment_get(s_script_line(entity), index);
  if (start_color) *start_color = segment ? segment->initial_color : 0u;
  if (end_color) *end_color = segment ? segment->final_color : 0u;
  return segment != NULL;
}

bool ldk_script_line_widths_get(LDKEntity entity, u32 index, float *start_width, float *end_width)
{
  const LDKLineSegment *segment = ldk_line_segment_get(s_script_line(entity), index);
  if (start_width) *start_width = segment ? segment->initial_width : 0.0f;
  if (end_width) *end_width = segment ? segment->final_width : 0.0f;
  return segment != NULL;
}

bool ldk_script_line_alphas_get(LDKEntity entity, u32 index, float *start_alpha, float *end_alpha)
{
  const LDKLineSegment *segment = ldk_line_segment_get(s_script_line(entity), index);
  if (start_alpha) *start_alpha = segment ? segment->initial_alpha : 0.0f;
  if (end_alpha) *end_alpha = segment ? segment->final_alpha : 0.0f;
  return segment != NULL;
}

bool ldk_script_line_remove(LDKEntity entity, u32 index)
{
  return ldk_line_segment_remove(s_script_line(entity), index);
}

u32 ldk_script_line_count(LDKEntity entity)
{
  return ldk_line_segment_count(s_script_line(entity));
}

bool ldk_script_line_clear(LDKEntity entity)
{
  LDKLineComponent *line = s_script_line(entity);
  if (!line) return false;
  ldk_line_clear(line);
  return true;
}

bool ldk_script_line_max_segments_set(LDKEntity entity, u32 maximum)
{
  return ldk_line_max_segments_set(s_script_line(entity), maximum);
}

bool ldk_script_trail_clear(LDKEntity entity)
{
  LDKTrailComponent *trail = ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_TRAIL);
  LDKLineComponent *line = s_script_line(entity);
  if (!trail || !line) return false;
  ldk_trail_clear(trail, line);
  return true;
}

static LDKParticleEmitter *s_script_emitter(LDKEntity entity)
{
  return ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_PARTICLE_EMITTER);
}

bool ldk_script_particle_play(LDKEntity entity)
{
  LDKParticleEmitter *emitter = s_script_emitter(entity);
  return emitter && ldk_particle_emitter_play(emitter);
}

bool ldk_script_particle_restart(LDKEntity entity)
{
  LDKParticleEmitter *emitter = s_script_emitter(entity);
  return emitter && ldk_particle_emitter_restart(emitter);
}

bool ldk_script_particle_stop(LDKEntity entity)
{
  LDKParticleEmitter *emitter = s_script_emitter(entity);
  if (!emitter) return false;
  ldk_particle_emitter_stop(emitter);
  return true;
}

bool ldk_script_particle_emit_bursts(LDKEntity entity, u32 count)
{
  LDKParticleEmitter *emitter = s_script_emitter(entity);
  return emitter && ldk_particle_emitter_emit_bursts(emitter, count);
}

bool ldk_script_particle_emit_for(LDKEntity entity, float seconds)
{
  LDKParticleEmitter *emitter = s_script_emitter(entity);
  return emitter && ldk_particle_emitter_emit_for(emitter, seconds);
}

bool ldk_script_particle_clear(LDKEntity entity)
{
  LDKParticleEmitter *emitter = s_script_emitter(entity);
  if (!emitter) return false;
  ldk_particle_emitter_clear(emitter);
  return true;
}

static LDKAudio *s_script_audio(void)
{
  return ldk_engine_is_initialized() ? ldk_module_get(LDK_MODULE_AUDIO) : NULL;
}

/* Remove retired native voices before resolving an ID or allocating another.
 * The monotonic script ID is never reused, even if the native slot is reused. */
static LDKScriptAudioVoice *s_script_voice_find(LDKAudio *audio, u64 id)
{
  if (!audio || !s_procedural_owner) return NULL;
  LDKScriptAudioVoice *found = NULL;
  LDKScriptAudioVoice **link = &s_procedural_owner->voices;
  while (*link)
  {
    LDKScriptAudioVoice *entry = *link;
    if (!ldk_audio_voice_is_alive(audio, entry->voice))
    {
      *link = entry->next;
      free(entry);
      continue;
    }
    if (entry->id == id) found = entry;
    link = &entry->next;
  }
  return found;
}

u64 ldk_script_audio_voice_play(LDKAssetAudio asset, float volume, bool loop,
    bool spatialized, Vec3 position, float range)
{
  LDKAudio *audio = s_script_audio();
  if (!audio || !s_procedural_owner || s_voice_next_id == UINT64_MAX ||
      !isfinite(volume) || volume < 0.0f || !isfinite(range) || range <= 0.0f ||
      !s_script_vec3_finite(position)) return 0;
  (void)s_script_voice_find(audio, 0);
  LDKScriptAudioVoice *entry = calloc(1, sizeof(*entry));
  if (!entry) return 0;
  LDKAudioPlayDesc desc = ldk_audio_play_desc_default();
  desc.volume = volume;
  desc.loop = loop;
  desc.spatialized = spatialized;
  desc.position = position;
  desc.range = range;
  entry->voice = ldk_audio_asset_play(audio, asset, &desc);
  if (!ldk_audio_voice_is_alive(audio, entry->voice))
  {
    free(entry);
    return 0;
  }
  entry->id = ++s_voice_next_id;
  entry->next = s_procedural_owner->voices;
  s_procedural_owner->voices = entry;
  return entry->id;
}

bool ldk_script_audio_voice_stop(u64 voice)
{
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  if (!entry) return false;
  ldk_audio_voice_stop(audio, entry->voice);
  (void)s_script_voice_find(audio, 0);
  return true;
}

bool ldk_script_audio_voice_is_alive(u64 voice)
{
  return s_script_voice_find(s_script_audio(), voice) != NULL;
}

bool ldk_script_audio_voice_is_playing(u64 voice)
{
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  return entry && ldk_audio_voice_is_playing(audio, entry->voice);
}

bool ldk_script_audio_voice_volume_set(u64 voice, float volume)
{
  if (!isfinite(volume) || volume < 0.0f) return false;
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  return entry && ldk_audio_voice_volume_set(audio, entry->voice, volume);
}

bool ldk_script_audio_voice_position_set(u64 voice, Vec3 position)
{
  if (!s_script_vec3_finite(position)) return false;
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  return entry && ldk_audio_voice_position_set(audio, entry->voice, position);
}

bool ldk_script_audio_voice_range_set(u64 voice, float range)
{
  if (!isfinite(range) || range <= 0.0f) return false;
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  return entry && ldk_audio_voice_range_set(audio, entry->voice, range);
}

bool ldk_script_audio_voice_loop_set(u64 voice, bool loop)
{
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  return entry && ldk_audio_voice_loop_set(audio, entry->voice, loop);
}

bool ldk_script_audio_voice_priority_set(u64 voice, const char *priority)
{
  if (!priority) return false;
  LDKAudioPriority value;
  if (!strcmp(priority, "LDK_AUDIO_PRIORITY_LOW")) value = LDK_AUDIO_PRIORITY_LOW;
  else if (!strcmp(priority, "LDK_AUDIO_PRIORITY_NORMAL")) value = LDK_AUDIO_PRIORITY_NORMAL;
  else if (!strcmp(priority, "LDK_AUDIO_PRIORITY_HIGH")) value = LDK_AUDIO_PRIORITY_HIGH;
  else if (!strcmp(priority, "LDK_AUDIO_PRIORITY_CRITICAL")) value = LDK_AUDIO_PRIORITY_CRITICAL;
  else return false;
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  return entry && ldk_audio_voice_priority_set(audio, entry->voice, value);
}

static LDKTerrainComponent *s_script_terrain(LDKEntity entity)
{
  return ldk_engine_is_initialized() && ldk_ecs_entity_is_alive(entity) ?
      ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_TERRAIN) : NULL;
}

bool ldk_script_terrain_heightmap_info(LDKEntity entity, u32 *width,
    u32 *height, bool *has_heightmap)
{
  if (width) *width = 0;
  if (height) *height = 0;
  if (has_heightmap) *has_heightmap = false;
  const LDKTerrainComponent *terrain = s_script_terrain(entity);
  if (!terrain) return false;
  if (width) *width = terrain->terrain.width;
  if (height) *height = terrain->terrain.height;
  if (has_heightmap) *has_heightmap = terrain->heightmap != NULL;
  return true;
}

bool ldk_script_terrain_heightmap_set(LDKEntity entity, LDKAssetImage image)
{
  LDKTerrainComponent *component = s_script_terrain(entity);
  LDKImageInfo info;
  if (!component || !s_script_image_info(s_procedural_manager(), image, &info)) return false;
  LDKTerrain terrain = component->terrain;
  terrain.heightmap_path = (LDKAssetPath){0};
  terrain.width = info.width;
  terrain.height = info.height;
  return ldk_terrain_component_set(component, &terrain, &info);
}

bool ldk_script_terrain_heightmap_region_set(LDKEntity entity, LDKAssetImage image,
    u32 x, u32 y, u32 width, u32 height)
{
  LDKTerrainComponent *terrain = s_script_terrain(entity);
  LDKImageInfo info;
  return terrain && s_script_image_info(s_procedural_manager(), image, &info) &&
      ldk_terrain_component_heightmap_region_set(terrain, &info, x, y, width, height);
}

/* Read published image data only, matching the Apply Image Changes contract. */
static bool s_script_terrain_mask(const LDKTerrainComponent *terrain,
    LDKAssetImage mask, LDKImageInfo *info, size_t *count)
{
  if (!terrain || !terrain->terrain.width || !terrain->terrain.height ||
      (u64)terrain->terrain.width * terrain->terrain.height > SIZE_MAX / 8u) return false;
  *count = (size_t)terrain->terrain.width * terrain->terrain.height;
  *info = (LDKImageInfo){0};
  return x_handle_is_null(mask.h) ||
      (s_script_image_info(s_procedural_manager(), mask, info) &&
       info->width == terrain->terrain.width && info->height == terrain->terrain.height);
}

static u8 s_script_terrain_mask_weight(const LDKImageInfo *info, size_t i)
{
  if (!info->pixels) return 0;
  if (info->bytes_per_channel == 1u) return info->pixels[i * 4u];
  u16 value;
  memcpy(&value, info->pixels + i * 8u, sizeof(value));
  return (u8)(((u32)value * 255u + 32767u) / 65535u);
}

bool ldk_script_terrain_surface_paint_set(LDKEntity entity, u32 surface, LDKAssetImage mask)
{
  LDKTerrainComponent *terrain = s_script_terrain(entity);
  LDKImageInfo info;
  size_t count;
  if (!terrain || surface >= terrain->terrain.surface_count ||
      surface >= LDK_TERRAIN_SURFACE_COUNT || !s_script_terrain_mask(terrain, mask, &info, &count)) return false;
  u8 *samples = calloc(count, LDK_TERRAIN_SURFACE_COUNT);
  if (!samples) return false;
  if (terrain->surface_paint)
    memcpy(samples, terrain->surface_paint, count * LDK_TERRAIN_SURFACE_COUNT);
  for (size_t i = 0; i < count; ++i)
  {
    u8 *weights = samples + i * LDK_TERRAIN_SURFACE_COUNT;
    u32 used = 0;
    for (u32 j = 0; j < LDK_TERRAIN_SURFACE_COUNT; ++j)
      if (j != surface) used += weights[j];
    if (used > 255u) { free(samples); return false; }
    u8 weight = s_script_terrain_mask_weight(&info, i);
    weights[surface] = weight > 255u - used ? (u8)(255u - used) : weight;
  }
  bool ok = ldk_terrain_component_surface_paint_set(terrain, samples);
  free(samples);
  return ok;
}

bool ldk_script_terrain_vegetation_density_set(LDKEntity entity, u64 layer, LDKAssetImage mask)
{
  LDKTerrainComponent *terrain = s_script_terrain(entity);
  LDKImageInfo info;
  size_t count;
  if (!s_script_terrain_mask(terrain, mask, &info, &count)) return false;
  if (!info.pixels) return ldk_terrain_component_vegetation_density_set(terrain, layer, NULL);
  u8 *samples = malloc(count);
  if (!samples) return false;
  for (size_t i = 0; i < count; ++i) samples[i] = s_script_terrain_mask_weight(&info, i);
  bool ok = ldk_terrain_component_vegetation_density_set(terrain, layer, samples);
  free(samples);
  return ok;
}

static bool s_script_terrain_region_valid(const LDKTerrainComponent *terrain,
    u32 x, u32 y, u32 width, u32 height)
{
  return terrain && width && height && x < terrain->terrain.width &&
      y < terrain->terrain.height && width <= terrain->terrain.width - x &&
      height <= terrain->terrain.height - y;
}

bool ldk_script_terrain_surface_paint_region_set(LDKEntity entity, u32 surface,
    LDKAssetImage mask, u32 x, u32 y, u32 width, u32 height)
{
  LDKTerrainComponent *terrain = s_script_terrain(entity);
  LDKImageInfo info;
  size_t count;
  if (!s_script_terrain_region_valid(terrain, x, y, width, height) ||
      surface >= terrain->terrain.surface_count || surface >= LDK_TERRAIN_SURFACE_COUNT ||
      !s_script_terrain_mask(terrain, mask, &info, &count)) return false;
  u8 *samples = malloc(count * LDK_TERRAIN_SURFACE_COUNT);
  if (!samples) return false;
  /* The native region setter reads only the initialized rectangle. */
  for (u32 row = y; row < y + height; ++row)
  {
    for (u32 col = x; col < x + width; ++col)
    {
      size_t i = (size_t)row * terrain->terrain.width + col;
      u8 *weights = samples + i * LDK_TERRAIN_SURFACE_COUNT;
      if (terrain->surface_paint)
        memcpy(weights, terrain->surface_paint + i * LDK_TERRAIN_SURFACE_COUNT,
            LDK_TERRAIN_SURFACE_COUNT);
      else
        memset(weights, 0, LDK_TERRAIN_SURFACE_COUNT);
      u32 used = 0;
      for (u32 j = 0; j < LDK_TERRAIN_SURFACE_COUNT; ++j)
        if (j != surface) used += weights[j];
      if (used > 255u) { free(samples); return false; }
      u8 weight = s_script_terrain_mask_weight(&info, i);
      weights[surface] = weight > 255u - used ? (u8)(255u - used) : weight;
    }
  }
  bool ok = ldk_terrain_component_surface_paint_region_set(terrain, samples, x, y, width, height);
  free(samples);
  return ok;
}

bool ldk_script_terrain_vegetation_density_region_set(LDKEntity entity, u64 layer,
    LDKAssetImage mask, u32 x, u32 y, u32 width, u32 height)
{
  LDKTerrainComponent *terrain = s_script_terrain(entity);
  LDKImageInfo info;
  size_t count;
  if (!s_script_terrain_region_valid(terrain, x, y, width, height) ||
      !s_script_terrain_mask(terrain, mask, &info, &count)) return false;
  bool found = false;
  for (u32 i = 0; i < terrain->terrain.vegetation_layer_count; ++i)
    if (terrain->terrain.vegetation_layers[i].id == layer) { found = true; break; }
  if (!layer || !found) return false;
  const bool has_mask = ldk_terrain_component_vegetation_density_get(terrain, layer) != NULL;
  u8 *samples = malloc(count);
  if (!samples) return false;
  /* Without a mask, the grass system samples an implicit weight of 1.
   * Materialize that default on the first edit to preserve the rest. */
  if (!has_mask) memset(samples, 255, count);
  for (u32 row = y; row < y + height; ++row)
    for (u32 col = x; col < x + width; ++col)
    {
      size_t i = (size_t)row * terrain->terrain.width + col;
      samples[i] = s_script_terrain_mask_weight(&info, i);
    }
  bool ok = has_mask ?
      ldk_terrain_component_vegetation_density_region_set(terrain, layer,
          samples, x, y, width, height) :
      ldk_terrain_component_vegetation_density_set(terrain, layer, samples);
  free(samples);
  return ok;
}

u32 ldk_script_terrain_vegetation_layer_count(LDKEntity entity)
{
  const LDKTerrainComponent *terrain = s_script_terrain(entity);
  return terrain ? terrain->terrain.vegetation_layer_count : 0;
}

u64 ldk_script_terrain_vegetation_layer_id(LDKEntity entity, u32 index)
{
  const LDKTerrainComponent *terrain = s_script_terrain(entity);
  return terrain && index < terrain->terrain.vegetation_layer_count ?
      terrain->terrain.vegetation_layers[index].id : 0;
}

/* Bound queued geometry, not only shape count: a sphere expands to 3 rings. */
#define S_SCRIPT_DEBUG_LINE_LIMIT 16384u

static bool s_script_debug_push(LDKScriptDebugShape shape, u32 lines)
{
  LDKScriptInstance *instance = s_procedural_owner;
  if (!instance || !lines || lines > S_SCRIPT_DEBUG_LINE_LIMIT - instance->debug_line_budget ||
      !isfinite(shape.thickness) || shape.thickness <= 0.0f) return false;
  if (instance->debug_shape_count == instance->debug_shape_capacity)
  {
    u32 capacity = instance->debug_shape_capacity ? instance->debug_shape_capacity * 2u : 32u;
    LDKScriptDebugShape *shapes = realloc(instance->debug_shapes, (size_t)capacity * sizeof(*shapes));
    if (!shapes) return false;
    instance->debug_shapes = shapes;
    instance->debug_shape_capacity = capacity;
  }
  instance->debug_shapes[instance->debug_shape_count++] = shape;
  instance->debug_line_budget += lines;
  return true;
}

static bool s_script_debug_two_points(LDKScriptDebugKind kind, Vec3 a, Vec3 b,
    u32 color, float thickness, bool depth_test, u32 lines)
{
  return s_script_vec3_finite(a) && s_script_vec3_finite(b) &&
      s_script_debug_push((LDKScriptDebugShape){.kind = kind, .a = a, .b = b,
          .color = color, .thickness = thickness, .depth_test = depth_test}, lines);
}

bool ldk_script_debug_line(Vec3 start, Vec3 end, u32 color, float thickness, bool depth_test)
{
  return s_script_debug_two_points(S_DEBUG_LINE, start, end, color, thickness, depth_test, 1u);
}

bool ldk_script_debug_arrow(Vec3 start, Vec3 end, u32 color, float thickness, bool depth_test)
{
  return s_script_debug_two_points(S_DEBUG_ARROW, start, end, color, thickness, depth_test, 5u);
}

bool ldk_script_debug_box(Vec3 minimum, Vec3 maximum, u32 color, float thickness, bool depth_test)
{
  return minimum.x <= maximum.x && minimum.y <= maximum.y && minimum.z <= maximum.z &&
      s_script_debug_two_points(S_DEBUG_BOX, minimum, maximum, color, thickness, depth_test, 12u);
}

static bool s_script_debug_round(LDKScriptDebugKind kind, Vec3 a, Vec3 b,
    float height, float radius, u32 segments, u32 color, float thickness, bool depth_test)
{
  if (!s_script_vec3_finite(a) || !s_script_vec3_finite(b) || !isfinite(radius) ||
      radius <= 0.0f || segments < 3u || segments > 4096u ||
      (kind != S_DEBUG_SPHERE && b.x == 0.0f && b.y == 0.0f && b.z == 0.0f) ||
      (kind == S_DEBUG_CONE && (!isfinite(height) || height <= 0.0f))) return false;
  u32 lines = kind == S_DEBUG_SPHERE ? segments * 3u :
      kind == S_DEBUG_CONE ? segments + 4u : segments;
  return s_script_debug_push((LDKScriptDebugShape){.kind = kind, .a = a, .b = b,
      .height = height, .radius = radius, .segments = segments, .color = color,
      .thickness = thickness, .depth_test = depth_test}, lines);
}

bool ldk_script_debug_sphere(Vec3 center, float radius, u32 segments, u32 color,
    float thickness, bool depth_test)
{
  return s_script_debug_round(S_DEBUG_SPHERE, center, (Vec3){0}, 0, radius, segments, color, thickness, depth_test);
}

bool ldk_script_debug_circle(Vec3 center, Vec3 normal, float radius, u32 segments,
    u32 color, float thickness, bool depth_test)
{
  return s_script_debug_round(S_DEBUG_CIRCLE, center, normal, 0, radius, segments, color, thickness, depth_test);
}

bool ldk_script_debug_cone(Vec3 apex, Vec3 direction, float height, float radius,
    u32 segments, u32 color, float thickness, bool depth_test)
{
  return s_script_debug_round(S_DEBUG_CONE, apex, direction, height, radius, segments, color, thickness, depth_test);
}

static bool s_script_debug_matrix_finite(Mat4 matrix)
{
  for (u32 i = 0; i < 16u; ++i) if (!isfinite(matrix.m[i])) return false;
  return true;
}

bool ldk_script_debug_axes(Mat4 world, float length, float thickness, bool depth_test)
{
  return isfinite(length) && length > 0.0f && s_script_debug_matrix_finite(world) &&
      s_script_debug_push((LDKScriptDebugShape){.kind = S_DEBUG_AXES, .matrix = world,
          .height = length, .thickness = thickness, .depth_test = depth_test}, 15u);
}

bool ldk_script_debug_frustum(Mat4 inverse_view_projection, u32 color, float thickness, bool depth_test)
{
  return s_script_debug_matrix_finite(inverse_view_projection) &&
      s_script_debug_push((LDKScriptDebugShape){.kind = S_DEBUG_FRUSTUM, .matrix = inverse_view_projection,
          .color = color, .thickness = thickness, .depth_test = depth_test}, 12u);
}

static void s_instance_debug_submit(LDKScriptInstance *instance, bool has_main_camera)
{
  if (!instance || !instance->debug_shape_count) return;
  LDKRenderer *renderer = has_main_camera ? ldk_module_get(LDK_MODULE_RENDERER) : NULL;
  bool ok = true;
  if (renderer)
  {
    LDKDebugDraw draw = ldk_debug_draw_make(renderer, renderer->game_view);
    for (u32 i = 0; i < instance->debug_shape_count; ++i)
    {
      const LDKScriptDebugShape *shape = &instance->debug_shapes[i];
      draw.color = shape->color;
      draw.thickness = shape->thickness;
      draw.depth_test = shape->depth_test;
      bool submitted = false;
      switch (shape->kind)
      {
        case S_DEBUG_LINE: submitted = ldk_debug_draw_line(&draw, shape->a, shape->b); break;
        case S_DEBUG_ARROW: submitted = ldk_debug_draw_arrow(&draw, shape->a, shape->b); break;
        case S_DEBUG_BOX: submitted = ldk_debug_draw_box(&draw, shape->a, shape->b); break;
        case S_DEBUG_SPHERE: submitted = ldk_debug_draw_sphere(&draw, shape->a, shape->radius, shape->segments); break;
        case S_DEBUG_CIRCLE: submitted = ldk_debug_draw_circle(&draw, shape->a, shape->b, shape->radius, shape->segments); break;
        case S_DEBUG_CONE: submitted = ldk_debug_draw_cone(&draw, shape->a, shape->b, shape->height, shape->radius, shape->segments); break;
        case S_DEBUG_AXES: submitted = ldk_debug_draw_axes(&draw, shape->matrix, shape->height); break;
        case S_DEBUG_FRUSTUM: submitted = ldk_debug_draw_frustum(&draw, shape->matrix); break;
      }
      if (!submitted) ok = false;
    }
  }
  instance->debug_shape_count = instance->debug_line_budget = 0;
  if (!ok) ldk_log_warning("[Script] Debug Draw submission failed.\n");
}

void ldki_script_debug_submit(bool has_main_camera)
{
  for (u32 i = 0; i < s_scene_script_count; ++i)
    s_instance_debug_submit(s_scene_scripts[i], has_main_camera);
}
