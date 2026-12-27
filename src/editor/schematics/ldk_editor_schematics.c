#include "ldk_editor_schematics.h"
#include "../ldk_editor_value.h"
#include "../inspector/ldk_editor_inspector.h"
#include "ldk_editor_schematics_presentation.h"
#include "../ldk_editor_ui.h"
#include "../ldk_editor_search.h"
#include "../ldk_editor_hierarchy_viewer.h"
#include "../ldk_editor_console.h"
#include "../ldk_editor_asset_field.h"
#include "../dock/ldk_editor_dock.h"
#include "../scene/ldk_editor_scene_ops.h"
#include "../project/ldk_editor_project.h"
#include "../ldk_ui_drag_n_drop.h"
#include <module/ldk_scene_manager.h>
#include <module/ldk_ecs.h>
#include <inttypes.h>
#include <ldk_script.h>
#include <ldk_scene.h>
#include <module/ldk_asset_source.h>
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <module/ldk_ui_graph.h>
#include <stdio.h>
#include <string.h>

#define S_SCHEMATICS_EXEC_COLOR 0xD6D6D6FFu
#define S_SCHEMATICS_FLOAT_COLOR 0x75B5DBFFu
#define S_SCHEMATICS_FUNCTION_PIN_CAPACITY (LDK_FUNCTION_PARAMETER_CAPACITY + LDK_FUNCTION_OUTPUT_CAPACITY + 2u)

static const LDKUIGraphPin s_start_pins[] = {
    {.id = LDK_SCRIPT_PIN_EXEC_OUT, .label = "Exec",
        .color = S_SCHEMATICS_EXEC_COLOR, .output = true, .execution = true},
};
static const LDKUIGraphPin s_float_pins[] = {
    {LDK_SCRIPT_PIN_FLOAT_OUT, "Value", S_SCHEMATICS_FLOAT_COLOR, true},
};
static const LDKUIGraphPin s_string_pins[] = {
    {LDK_SCRIPT_PIN_STRING_OUT, "Value", 0xD6A8E3FFu, true},
};
static const LDKUIGraphPin s_add_pins[] = {
    {LDK_SCRIPT_PIN_FLOAT_A, "A", S_SCHEMATICS_FLOAT_COLOR, false},
    {LDK_SCRIPT_PIN_FLOAT_B, "B", S_SCHEMATICS_FLOAT_COLOR, false},
    {LDK_SCRIPT_PIN_FLOAT_OUT, "Result", S_SCHEMATICS_FLOAT_COLOR, true},
};
static const LDKUIGraphPin s_print_pins[] = {
    {.id = LDK_SCRIPT_PIN_EXEC_IN, .label = "Exec",
        .color = S_SCHEMATICS_EXEC_COLOR, .execution = true},
    {.id = LDK_SCRIPT_PIN_EXEC_OUT, .label = "Then",
        .color = S_SCHEMATICS_EXEC_COLOR, .output = true, .execution = true},
    {LDK_SCRIPT_PIN_FLOAT_A, "Value", S_SCHEMATICS_FLOAT_COLOR, false},
};

typedef struct LDKEditorSchematicsValueInput
{
  u32 owner;
  u32 pin;
  u32 axis;
  LDKTypeRef type;
  LDKUIId id;
  bool variable;
  char text[64];
} LDKEditorSchematicsValueInput;

typedef struct LDKEditorSchematicsCatalog
{
  char filter[128];
  LDKUIPoint scroll;
  LDKUIId search_id;
  struct { char name[64]; bool open; } groups[128];
  u32 group_count;
} LDKEditorSchematicsCatalog;

typedef struct LDKEditorSchematicsQuickAdd
{
  LDKEditorSchematicsCatalog catalog;
  LDKUIPoint position;
  u32 region_parent;
  LDKUIRect rect;
  LDKUIId window_id;
  LDKUIId schematics_window_id;
  LDKUIId canvas_id;
  LDKUIPoint last_click;
  LDKUIPoint click_origin;
  u64 last_click_ticks;
  bool click_pending;
  u32 last_frame;
  bool focus_search;
  bool opened;
} LDKEditorSchematicsQuickAdd;

typedef struct LDKEditorSchematics
{
  LDKUIGraphState view;
  LDKEditorContext *editor;
  bool readonly;
  u16 layer_draft;
  bool horizontal_execution; /* Default presentation for newly added nodes. */
  LDKEditorSchematicsValueInput value_input;
  LDKEditorSchematicsQuickAdd quick_add;
  LDKUIGraphNode *nodes;
  LDKScriptNode *definitions;
  LDKScriptGroup *groups;
  LDKScriptFunction *functions;
  u32 function_count, function_capacity, active_function;
  u32 function_menu_id;
  u32 function_rename_id;
  char declaration_reference[LDK_ASSET_PATH_MAX_LENGTH + 1u];
  u32 declaration_function;
  char function_rename[LDK_SCRIPT_VARIABLE_NAME_CAPACITY];
  u32 function_extract_node, function_extract_group;
  bool function_extract_selection;
  u32 group_count, group_capacity;
  LDKUIGraphPin (*function_pins)[S_SCHEMATICS_FUNCTION_PIN_CAPACITY];
  char (*function_labels)[S_SCHEMATICS_FUNCTION_PIN_CAPACITY][160];
  LDKUIGraphPin *expanded_pins;
  char (*expanded_labels)[160];
  u32 expanded_capacity;
  LDKUIGraphPinRef pin_menu;
  bool pin_menu_output;
  LDKUIGraphLink *links;
  char (*values)[LDK_FUNCTION_STRING_CAPACITY];
  LDKScriptVariable *variables;
  bool *variable_collapsed;
  u32 variable_menu_id;
  u32 variable_count;
  char (*variable_titles)[LDK_FUNCTION_NAME_CAPACITY + 32u];
  LDKUIGraphPinRef pending_from, pending_to;
  LDKUIGraphPinRef entity_drop_target;
  LDKEntity entity_drop_value;
  bool entity_drop_pending;
  u32 configure_node;
  LDKScriptNode configure_definition;
  u32 node_count;
  u32 link_count;
  u32 node_capacity, link_capacity, variable_capacity;
  u32 next_id;
  bool initialized;
  bool dirty;
  LDKAssetPath path;
} LDKEditorSchematics;

static LDKEditorSchematics s_schematics;
static LDKScript s_inspected_script;
static LDKAssetPath s_inspected_path;
static u64 s_inspected_revision;
static bool s_inspected_valid;
static LDKScriptResult s_inspected_result;

static void s_editor_schematics_inspected_clear(void)
{
  ldk_script_clear(&s_inspected_script);
  s_inspected_path = (LDKAssetPath){0};
  s_inspected_valid = false;
}
static bool s_schematics_window_ready;
static bool s_schematics_regions_enabled;
static float s_graph_sidebar_width;
static float s_graph_variable_type_width = 100.0f;

#define S_SCHEMATICS_CONNECTION_POPUP_ID 0x4752434Eu
#define S_SCHEMATICS_PIN_POPUP_ID 0x47525049u
#define S_SCHEMATICS_VARIABLE_POPUP_ID 0x47525641u
#define S_SCHEMATICS_VARIABLE_CREATE_POPUP_ID 0x47525642u
#define S_SCHEMATICS_FUNCTION_CREATE_POPUP_ID 0x47524643u
#define S_SCHEMATICS_FUNCTION_NODE_POPUP_ID 0x4752464Eu
#define S_SCHEMATICS_FUNCTION_RENAME_POPUP_ID 0x47524652u

/* Presentation arrays are owned by the editor. Grow them together so that
 * allocation failure cannot leave parallel arrays with different capacities.
 * Pins and labels are rebuilt immediately before each graph draw. */
static void s_editor_schematics_release_capture(LDKEditorSchematics *graph)
{
  if (graph->view.mouse_captured)
  {
    ldk_os_mouse_capture_end();
    graph->view.mouse_captured = false;
    graph->view.interaction = LDK_UI_GRAPH_IDLE;
    if (graph->editor && graph->editor->ui.active_id == graph->view.capture_id)
      graph->editor->ui.active_id = 0;
    graph->view.capture_id = 0;
  }
}

static LDKScriptFunction *s_editor_schematics_local_find(LDKEditorSchematics *graph, u32 id)
{
  for (u32 i = 0; i < graph->function_count; ++i)
    if (graph->functions[i].id == id) return &graph->functions[i];
  return NULL;
}

static bool s_editor_schematics_scope_final(LDKEditorSchematics *graph)
{
  LDKScriptFunction *f = s_editor_schematics_local_find(graph, graph->active_function);
  return f && f->is_final;
}

/* Editing a signature or deleting a callee would also mutate callers. */
static bool s_editor_schematics_has_final_caller(LDKEditorSchematics *graph,
    u32 callee)
{
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    const LDKScriptNode *n = &graph->definitions[i];
    if (n->kind != LDK_SCRIPT_NODE_LOCAL_CALL || n->callee_id != callee) continue;
    LDKScriptFunction *owner = s_editor_schematics_local_find(graph, n->function_id);
    if (owner && owner->is_final) return true;
  }
  return false;
}

static bool s_editor_schematics_reserve_functions(LDKEditorSchematics *graph, u32 count)
{
  LDKScript storage = {.functions = graph->functions, .function_count = graph->function_count,
      .function_capacity = graph->function_capacity};
  if (!ldk_script_reserve_functions(&storage, count)) return false;
  graph->functions = storage.functions;
  graph->function_capacity = storage.function_capacity;
  return true;
}

static void s_editor_schematics_scope_set(LDKEditorSchematics *graph, u32 id)
{
  if (graph->active_function == id) return;
  s_editor_schematics_release_capture(graph);
  graph->active_function = id;
  graph->view = (LDKUIGraphState){.zoom = 1.0f, .fit_requested = true};
  graph->quick_add = (LDKEditorSchematicsQuickAdd){0};
  graph->pin_menu = (LDKUIGraphPinRef){0};
  graph->variable_menu_id = 0;
  graph->function_menu_id = 0;
  graph->function_rename_id = 0;
  graph->function_extract_node = graph->function_extract_group = 0;
  graph->function_extract_selection = false;
  graph->configure_node = 0;
  if (graph->editor) ldk_ui_close_all_popups(&graph->editor->ui);
  for (u32 i = 0; i < graph->node_count; ++i) graph->nodes[i].selected = false;
}

static void s_editor_schematics_go_to_declaration(LDKEditorSchematics *graph, u32 id)
{
  LDKScriptFunction *f = s_editor_schematics_local_find(graph, id);
  if (!f) return;
  if (!f->import_function_id)
  {
    s_editor_schematics_scope_set(graph, id);
    return;
  }
  snprintf(graph->declaration_reference, sizeof(graph->declaration_reference),
      "%s", f->import_reference);
  graph->declaration_function = f->import_function_id;
}

static void s_editor_schematics_clear(LDKEditorSchematics *graph)
{
  s_editor_schematics_release_capture(graph);
  free(graph->nodes);
  free(graph->definitions);
  free(graph->groups);
  free(graph->functions);
  free(graph->function_pins);
  free(graph->function_labels);
  free(graph->links);
  free(graph->values);
  free(graph->variables);
  free(graph->variable_collapsed);
  free(graph->variable_titles);
  memset(graph, 0, sizeof(*graph));
}

void ldki_editor_schematics_terminate(void)
{
  s_editor_schematics_clear(&s_schematics);
  s_editor_schematics_inspected_clear();
  s_schematics_window_ready = false;
}

void ldki_editor_schematics_window_closed(void)
{
  s_editor_schematics_release_capture(&s_schematics);
  if (s_schematics.editor)
  {
    ldk_ui_close_popup(&s_schematics.editor->ui, S_SCHEMATICS_CONNECTION_POPUP_ID);
    ldk_ui_close_popup(&s_schematics.editor->ui, S_SCHEMATICS_PIN_POPUP_ID);
  }
  s_schematics_window_ready = false;
}

void ldki_editor_schematics_capture_stop(void)
{
  s_editor_schematics_release_capture(&s_schematics);
}

void ldki_editor_schematics_frame_end(LDKEditorContext *editor)
{
  if (s_schematics.view.last_frame != editor->ui.frame_index ||
      !ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_SCHEMATICS))
    s_editor_schematics_release_capture(&s_schematics);
}

static u32 s_editor_schematics_grow_capacity(u32 capacity, u32 required)
{
  if (capacity >= required) return capacity;
  u32 next = capacity < 16u ? 16u : capacity;
  while (next < required)
  {
    if (next > UINT32_MAX / 2u) return required;
    next *= 2u;
  }
  return next;
}

static void *s_editor_schematics_allocate(u32 count, size_t stride)
{
  return count && (size_t)count <= SIZE_MAX / stride ? calloc(count, stride) : NULL;
}

static bool s_editor_schematics_reserve_groups(LDKEditorSchematics *graph, u32 required)
{
  if (required <= graph->group_capacity) return true;
  u32 capacity = s_editor_schematics_grow_capacity(graph->group_capacity, required);
  LDKScriptGroup *groups = s_editor_schematics_allocate(capacity, sizeof(*groups));
  if (!groups) return false;
  if (graph->group_count)
    memcpy(groups, graph->groups, (size_t)graph->group_count * sizeof(*groups));
  free(graph->groups);
  graph->groups = groups;
  graph->group_capacity = capacity;
  return true;
}

static bool s_editor_schematics_reserve_nodes(LDKEditorSchematics *graph, u32 required)
{
  if (required <= graph->node_capacity) return true;
  u32 capacity = s_editor_schematics_grow_capacity(graph->node_capacity, required);
  LDKEditorSchematics next = {0};
  next.nodes = s_editor_schematics_allocate(capacity, sizeof(*next.nodes));
  next.definitions = s_editor_schematics_allocate(capacity, sizeof(*next.definitions));
  next.function_pins = s_editor_schematics_allocate(capacity, sizeof(*next.function_pins));
  next.function_labels = s_editor_schematics_allocate(capacity, sizeof(*next.function_labels));
  next.values = s_editor_schematics_allocate(capacity, sizeof(*next.values));
  next.variable_titles = s_editor_schematics_allocate(capacity, sizeof(*next.variable_titles));
  if (!next.nodes || !next.definitions || !next.function_pins ||
      !next.function_labels || !next.values || !next.variable_titles)
  {
    s_editor_schematics_clear(&next);
    return false;
  }
  if (graph->node_count)
  {
    memcpy(next.nodes, graph->nodes, (size_t)graph->node_count * sizeof(*next.nodes));
    memcpy(next.definitions, graph->definitions, (size_t)graph->node_count * sizeof(*next.definitions));
    memcpy(next.values, graph->values, (size_t)graph->node_count * sizeof(*next.values));
  }
  free(graph->nodes);
  free(graph->definitions);
  free(graph->function_pins);
  free(graph->function_labels);
  free(graph->values);
  free(graph->variable_titles);
  graph->nodes = next.nodes;
  graph->definitions = next.definitions;
  graph->function_pins = next.function_pins;
  graph->function_labels = next.function_labels;
  graph->values = next.values;
  graph->variable_titles = next.variable_titles;
  graph->node_capacity = capacity;
  /* Dynamic pins/titles borrow the old buffers until the next refresh. Do
   * not keep dangling pointers in the moved presentation records. */
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    switch (graph->definitions[i].kind)
    {
    case LDK_SCRIPT_NODE_SCENE_START:
    case LDK_SCRIPT_NODE_FLOAT:
    case LDK_SCRIPT_NODE_STRING:
      break; /* Static pins and labels. */
    default:
      graph->nodes[i].pins = NULL;
      graph->nodes[i].pin_count = 0;
      graph->nodes[i].title = graph->definitions[i].kind == LDK_SCRIPT_NODE_PRINT ? "Print" : "";
      break;
    }
  }
  return true;
}

static bool s_editor_schematics_reserve_links(LDKEditorSchematics *graph, u32 required)
{
  if (required <= graph->link_capacity) return true;
  u32 capacity = s_editor_schematics_grow_capacity(graph->link_capacity, required);
  if ((size_t)capacity > SIZE_MAX / sizeof(*graph->links)) return false;
  LDKUIGraphLink *links = realloc(graph->links, (size_t)capacity * sizeof(*links));
  if (!links) return false;
  graph->links = links;
  graph->link_capacity = capacity;
  return true;
}

static bool s_editor_schematics_reserve_variables(LDKEditorSchematics *graph, u32 required)
{
  if (required <= graph->variable_capacity) return true;
  u32 capacity = s_editor_schematics_grow_capacity(graph->variable_capacity, required);
  LDKScriptVariable *variables = s_editor_schematics_allocate(capacity, sizeof(*variables));
  bool *collapsed = s_editor_schematics_allocate(capacity, sizeof(*collapsed));
  if (!variables || !collapsed)
  {
    free(variables);
    free(collapsed);
    return false;
  }
  if (graph->variable_count)
  {
    memcpy(variables, graph->variables, (size_t)graph->variable_count * sizeof(*variables));
    memcpy(collapsed, graph->variable_collapsed, (size_t)graph->variable_count * sizeof(*collapsed));
  }
  free(graph->variables);
  free(graph->variable_collapsed);
  graph->variables = variables;
  graph->variable_collapsed = collapsed;
  graph->variable_capacity = capacity;
  return true;
}

static u32 s_editor_schematics_index(LDKEditorSchematics *graph, u32 node_id)
{
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    if (graph->nodes[i].id == node_id)
      return i;
  }
  return graph->node_count;
}

static u32 s_editor_schematics_variable_index(const LDKEditorSchematics *graph, u32 id)
{
  for (u32 i = 0; i < graph->variable_count; ++i)
    if (graph->variables[i].id == id) return i;
  return graph->variable_count;
}

static bool s_editor_schematics_variable_referenced(const LDKEditorSchematics *graph, u32 id)
{
  for (u32 i = 0; i < graph->node_count; ++i)
    if (graph->definitions[i].variable_id == id) return true;
  return false;
}

static bool s_editor_schematics_add(LDKEditorSchematics *graph,
    LDKScriptNodeKind kind, LDKUIPoint position)
{
  if ((u32)kind >= LDK_SCRIPT_NODE_COUNT || graph->node_count == UINT32_MAX || graph->next_id >= UINT32_MAX - 1u)
    return false;
  if (!s_editor_schematics_reserve_nodes(graph, graph->node_count + 1u))
  {
    ldk_log_error("[Schematics] Cannot allocate node storage.\n");
    return false;
  }
  u32 index = graph->node_count++;
  LDKUIGraphNode *node = &graph->nodes[index];
  *node = (LDKUIGraphNode){.id = ++graph->next_id,
      .position = position, .width = 180.0f,
      .vertical_execution = !graph->horizontal_execution};
  graph->values[index][0] = 0;
  graph->definitions[index] = (LDKScriptNode){.kind = kind, .function_id = graph->active_function};
  if (ldk_script_node_is_collection(kind))
    graph->definitions[index].variable_type = LDK_TYPE_COLLECTION_OF(LDK_FIELD_FLOAT);
  if (kind == LDK_SCRIPT_NODE_UI_WINDOW)
  {
    snprintf(graph->definitions[index].literals[0], LDK_SCRIPT_LITERAL_CAPACITY, "Window");
    snprintf(graph->definitions[index].literals[1], LDK_SCRIPT_LITERAL_CAPACITY, "0,0,320,240");
    snprintf(graph->definitions[index].literals[2], LDK_SCRIPT_LITERAL_CAPACITY, "true");
  }
  if (kind == LDK_SCRIPT_NODE_UI_PANEL)
  {
    snprintf(graph->definitions[index].literals[0], LDK_SCRIPT_LITERAL_CAPACITY, "Panel");
    snprintf(graph->definitions[index].literals[1], LDK_SCRIPT_LITERAL_CAPACITY, "true");
  }
  if (kind == LDK_SCRIPT_NODE_UI_FONT)
    snprintf(graph->definitions[index].literals[1], LDK_SCRIPT_LITERAL_CAPACITY, "18");
  if (kind == LDK_SCRIPT_NODE_UI_TEXT_COLOR)
    snprintf(graph->definitions[index].literals[0], LDK_SCRIPT_LITERAL_CAPACITY, "4294967295");
  switch (kind)
  {
  case LDK_SCRIPT_NODE_SCENE_START:
    node->title = "On Scene Start";
    node->pins = s_start_pins;
    node->pin_count = sizeof(s_start_pins) / sizeof(s_start_pins[0]);
    break;
  case LDK_SCRIPT_NODE_FLOAT:
    node->title = "Float";
    node->pins = s_float_pins;
    node->pin_count = sizeof(s_float_pins) / sizeof(s_float_pins[0]);
    node->body_height = 30.0f;
    snprintf(graph->values[index], sizeof(graph->values[index]), "1.0");
    break;
  case LDK_SCRIPT_NODE_ADD:
    node->title = "Add";
    node->pins = s_add_pins;
    node->pin_count = sizeof(s_add_pins) / sizeof(s_add_pins[0]);
    break;
  case LDK_SCRIPT_NODE_PRINT:
    node->title = "Print";
    node->pins = s_print_pins;
    node->pin_count = sizeof(s_print_pins) / sizeof(s_print_pins[0]);
    break;
  case LDK_SCRIPT_NODE_STRING:
    node->title = "String";
    node->pins = s_string_pins;
    node->pin_count = sizeof(s_string_pins) / sizeof(s_string_pins[0]);
    node->width = 280.0f;
    node->body_height = 30.0f;
    break;
  case LDK_SCRIPT_NODE_FUNCTION:
    node->width = 320.0f;
    break;
  default: break;
  }
  graph->dirty = true;
  graph->view.box_selection = false;
  graph->view.selected_group = 0;
  graph->view.selected_node = node->id;
  graph->view.selected_link = 0;
  return true;
}

static void s_editor_schematics_reset(LDKEditorSchematics *graph)
{
  s_editor_schematics_clear(graph);
  graph->view.zoom = 1.0f;
  graph->initialized = true;
}

static rgba32 s_editor_schematics_type_color(LDKTypeRef type)
{
  if (LDK_TYPE_KIND(type) == LDK_FIELD_COLLECTION) return 0x75B5DBFFu;
  switch (type)
  {
  case LDK_FIELD_VOID: return S_SCHEMATICS_EXEC_COLOR;
  case LDK_FIELD_FLOAT: return S_SCHEMATICS_FLOAT_COLOR;
  case LDK_FIELD_BOOL: return 0x8EC779FFu;
  case LDK_FIELD_U32: case LDK_FIELD_U64: return 0xBE99E0FFu;
  case LDK_FIELD_ENTITY: return 0xD4A45AFFu;
  case LDK_FIELD_I32: return 0xBE99E0FFu;
  case LDK_FIELD_VEC2: return 0x70A8D8FFu;
  case LDK_FIELD_VEC3: return 0x68C4BCFFu;
  case LDK_FIELD_VEC4: return 0x59B9A1FFu;
  case LDK_FIELD_QUAT: return 0xD6B775FFu;
  case LDK_FIELD_QUATDUAL: return 0xCFA070FFu;
  case LDK_TYPE_ARRAY_OF(LDK_FIELD_FLOAT): return 0x75B5DBFFu;
  case LDK_TYPE_ARRAY_OF(LDK_FIELD_QUAT): return 0xD6B775FFu;
  case LDK_FIELD_MAT2: case LDK_FIELD_MAT3: case LDK_FIELD_MAT4: return 0xB49AD9FFu;
  case LDK_FIELD_ASSET_PREFAB:
  case LDK_FIELD_ASSET_FONT:
  case LDK_FIELD_ASSET_TEXTURE_ATLAS:
  case LDK_FIELD_ASSET_IMAGE:
  case LDK_FIELD_ASSET_AUDIO:
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION:
  case LDK_FIELD_ASSET_MESH:
  case LDK_FIELD_ASSET_MATERIAL:
  case LDK_FIELD_ASSET_SKYBOX:
    return 0xD49D82FFu;
  case LDK_FIELD_STRING: return 0xD6A8E3FFu;
  default: return S_SCHEMATICS_FLOAT_COLOR;
  }
}

static const char *s_editor_schematics_type_name(LDKTypeRef type)
{
  switch (type)
  {
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_FLOAT): return "Array<float>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_BOOL): return "Array<bool>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_I32): return "Array<i32>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_U32): return "Array<u32>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_U64): return "Array<u64>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_ENTITY): return "Array<Entity>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_VEC2): return "Array<Vec2>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_VEC3): return "Array<Vec3>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_VEC4): return "Array<Vec4>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_QUAT): return "Array<Quat>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_QUATDUAL): return "Array<QuatDual>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_MAT2): return "Array<Mat2>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_MAT3): return "Array<Mat3>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_MAT4): return "Array<Mat4>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_STRING): return "Array<String>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_ASSET_PREFAB): return "Array<Prefab>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_ASSET_FONT): return "Array<Font>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_ASSET_TEXTURE_ATLAS): return "Array<TextureAtlas>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_ASSET_IMAGE): return "Array<Image>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_ASSET_AUDIO): return "Array<Audio>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_ASSET_KEYFRAME_ANIMATION): return "Array<KeyframeAnimation>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_ASSET_MESH): return "Array<Mesh>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_ASSET_MATERIAL): return "Array<Material>";
  case LDK_TYPE_COLLECTION_OF(LDK_FIELD_ASSET_SKYBOX): return "Array<Skybox>";
  case LDK_FIELD_FLOAT: return "float";
  case LDK_FIELD_BOOL: return "bool";
  case LDK_FIELD_U32: return "u32";
  case LDK_FIELD_U64: return "u64";
  case LDK_FIELD_ENTITY: return "Entity";
  case LDK_FIELD_I32: return "i32";
  case LDK_FIELD_VEC2: return "Vec2";
  case LDK_FIELD_VEC3: return "Vec3";
  case LDK_FIELD_VEC4: return "Vec4";
  case LDK_FIELD_QUAT: return "Quat";
  case LDK_FIELD_QUATDUAL: return "QuatDual";
#define X(T, kind, member, array) case LDK_TYPE_ARRAY_OF(kind): return #T "[]";
    LDK_FUNCTION_ARRAY_TYPES(X)
#undef X
  case LDK_FIELD_MAT2: return "Mat2";
  case LDK_FIELD_MAT3: return "Mat3";
  case LDK_FIELD_MAT4: return "Mat4";
  case LDK_FIELD_ASSET_PREFAB: return "Prefab";
  case LDK_FIELD_ASSET_FONT: return "Font";
  case LDK_FIELD_ASSET_TEXTURE_ATLAS: return "TextureAtlas";
  case LDK_FIELD_ASSET_IMAGE: return "Image";
  case LDK_FIELD_ASSET_AUDIO: return "Audio";
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION: return "KeyframeAnimation";
  case LDK_FIELD_ASSET_MESH: return "Mesh";
  case LDK_FIELD_ASSET_MATERIAL: return "Material";
  case LDK_FIELD_ASSET_SKYBOX: return "Skybox";
  case LDK_FIELD_STRING: return "String";
  default: return "";
  }
}

/* Configurable nodes select an existing concrete runtime signature. The old
 * kinds and function names stay canonical on disk, including old scripts. */
static LDKScriptNodeKind s_editor_schematics_operator_family(LDKScriptNodeKind kind)
{
  static const LDKScriptNodeKind arithmetic[] = {LDK_SCRIPT_NODE_ADD,
      LDK_SCRIPT_NODE_SUBTRACT, LDK_SCRIPT_NODE_MULTIPLY, LDK_SCRIPT_NODE_DIVIDE,
      LDK_SCRIPT_NODE_MODULO};
  if (kind >= LDK_SCRIPT_NODE_I32_ADD && kind <= LDK_SCRIPT_NODE_U64_MODULO)
    return arithmetic[(kind - LDK_SCRIPT_NODE_I32_ADD) % 5u];
  if (kind >= LDK_SCRIPT_NODE_FLOAT_EQUAL && kind <= LDK_SCRIPT_NODE_U64_GREATER_EQUAL)
    return (LDKScriptNodeKind)(LDK_SCRIPT_NODE_FLOAT_EQUAL +
        (kind - LDK_SCRIPT_NODE_FLOAT_EQUAL) % 6u);
  if (kind == LDK_SCRIPT_NODE_BOOL_EQUAL || kind == LDK_SCRIPT_NODE_ENTITY_EQUAL)
    return LDK_SCRIPT_NODE_FLOAT_EQUAL;
  if (kind >= LDK_SCRIPT_NODE_I32_TO_FLOAT && kind <= LDK_SCRIPT_NODE_U64_TO_FLOAT)
    return LDK_SCRIPT_NODE_I32_TO_FLOAT;
  return kind;
}

static const char *s_editor_schematics_operator_label(LDKScriptNodeKind kind)
{
  switch (s_editor_schematics_operator_family(kind))
  {
  case LDK_SCRIPT_NODE_ADD: return "Add (+)";
  case LDK_SCRIPT_NODE_SUBTRACT: return "Subtract (-)";
  case LDK_SCRIPT_NODE_MULTIPLY: return "Multiply (*)";
  case LDK_SCRIPT_NODE_DIVIDE: return "Divide (/)";
  case LDK_SCRIPT_NODE_MODULO: return "Modulo (%)";
  case LDK_SCRIPT_NODE_FLOAT_EQUAL: return "Equal (==)";
  case LDK_SCRIPT_NODE_FLOAT_NOT_EQUAL: return "Not Equal (!=)";
  case LDK_SCRIPT_NODE_FLOAT_LESS: return "Less (<)";
  case LDK_SCRIPT_NODE_FLOAT_LESS_EQUAL: return "Less or Equal (<=)";
  case LDK_SCRIPT_NODE_FLOAT_GREATER: return "Greater (>)";
  case LDK_SCRIPT_NODE_FLOAT_GREATER_EQUAL: return "Greater or Equal (>=)";
  case LDK_SCRIPT_NODE_I32_TO_FLOAT: return "To Float";
  default: return NULL;
  }
}

static const char *s_editor_schematics_callable_label(LDKScriptCallableKind kind)
{
  switch (kind)
  {
  case LDK_SCRIPT_CALLABLE_COMPONENT_GET: return "Get Component Property";
  case LDK_SCRIPT_CALLABLE_COMPONENT_SET: return "Set Component Property";
  case LDK_SCRIPT_CALLABLE_SYSTEM_GET: return "Get System Property";
  case LDK_SCRIPT_CALLABLE_SYSTEM_SET: return "Set System Property";
  case LDK_SCRIPT_CALLABLE_ASSET_PATH: return "Asset Path";
  default: return NULL;
  }
}

/* Display names are not identifiers. Keep custom function names searchable. */
static void s_editor_schematics_friendly_name(const char *name, char *out, size_t capacity)
{
  const char *alias = s_editor_schematics_presentation_name(name);
  if (alias)
  {
    snprintf(out, capacity, "%s", alias);
    return;
  }
  if (!strncmp(name, "ldk_", 4)) name += 4;
  if (!strncmp(name, "script_", 7)) name += 7;
  size_t i = 0;
  bool word = true;
  for (; *name && i + 1u < capacity; ++name)
  {
    if (*name == '_') { out[i++] = ' '; word = true; }
    else { out[i++] = word ? (char)toupper((unsigned char)*name) : *name; word = false; }
  }
  out[i] = 0;
}

static bool s_editor_schematics_configuration_compatible(const LDKEditorSchematics *graph,
    u32 index, const LDKScriptNode *candidate)
{
  u32 id = graph->nodes[index].id;
  const LDKScriptNode *current = &graph->definitions[index];
  for (u32 p = 0; p < LDK_SCRIPT_SPLIT_PIN_CAPACITY; ++p)
  {
    if (!current->split_pins[p]) continue;
    LDKTypeRef a, b;
    bool output = !ldk_script_node_pin_type(current, p, false, &a);
    if (!ldk_script_node_pin_type(current, p, output, &a) ||
        !ldk_script_node_pin_type(candidate, p, output, &b) || a != b) return false;
  }
  for (u32 j = 0; j < graph->link_count; ++j)
  {
    const LDKUIGraphLink *link = &graph->links[j];
    bool output = link->from.node == id;
    if (!output && link->to.node != id) continue;
    u32 pin = output ? link->from.pin : link->to.pin;
    LDKTypeRef a, b;
    if (!ldk_script_node_pin_type(current, pin, output, &a) ||
        !ldk_script_node_pin_type(candidate, pin, output, &b) || a != b) return false;
    /* Enum pins currently use String in the runtime. Do not silently retarget
     * a connected enum to a different enum definition. */
    if (a == LDK_FIELD_STRING && (output ? pin == LDK_SCRIPT_PIN_FUNCTION_RESULT :
        pin >= LDK_SCRIPT_PIN_FUNCTION_ARGUMENT))
    {
      const LDKComponentFieldMeta *old_field = ldk_script_callable_field(ldk_script_node_function(current));
      const LDKComponentFieldMeta *new_field = ldk_script_callable_field(ldk_script_node_function(candidate));
      if ((old_field ? old_field->enum_meta : NULL) != (new_field ? new_field->enum_meta : NULL)) return false;
      if (!output && ldk_script_callable_input_enum(ldk_script_node_function(current),
              pin - LDK_SCRIPT_PIN_FUNCTION_ARGUMENT) !=
          ldk_script_callable_input_enum(ldk_script_node_function(candidate),
              pin - LDK_SCRIPT_PIN_FUNCTION_ARGUMENT)) return false;
    }
  }
  return true;
}

static void s_editor_schematics_configure(LDKEditorSchematics *graph, u32 index,
    const LDKScriptNode *candidate)
{
  if (!s_editor_schematics_configuration_compatible(graph, index, candidate)) return;
  graph->configure_node = graph->nodes[index].id;
  graph->configure_definition = *candidate;
}

static void s_editor_schematics_apply_configuration(LDKEditorSchematics *graph)
{
  if (!graph->configure_node) return;
  u32 index = s_editor_schematics_index(graph, graph->configure_node);
  if (index < graph->node_count && s_editor_schematics_configuration_compatible(graph, index,
      &graph->configure_definition))
  {
    LDKScriptNode *old = &graph->definitions[index];
    LDKScriptNode *next = &graph->configure_definition;
    /* Reset only literals whose type or semantic target changed; never keep
     * stale enum values or removed inputs. Links and stable IDs stay intact. */
    bool target_changed = (old->kind == LDK_SCRIPT_NODE_FUNCTION ||
        old->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT) &&
        (strcmp(old->function, next->function) != 0 ||
            (old->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT && old->signature != next->signature));
    for (u32 p = 0; p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
    {
      LDKTypeRef a, b;
      if (target_changed || !ldk_script_node_input_type(old, p, &a) ||
          !ldk_script_node_input_type(next, p, &b) || a != b)
        next->literals[p][0] = 0;
    }
    u32 old_count = ldk_script_node_variadic_count(old);
    u32 new_count = ldk_script_node_variadic_count(next);
    const char *identity = s_editor_schematics_operator_family(next->kind) == LDK_SCRIPT_NODE_MULTIPLY ? "1" :
        next->kind == LDK_SCRIPT_NODE_AND ? "true" : NULL;
    if (identity && old_count >= 2u)
      for (u32 p = old_count; p < new_count && p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
        snprintf(next->literals[p], sizeof(next->literals[p]), "%s", identity);
    *old = *next;
    graph->value_input.id = 0;
    graph->dirty = true;
  }
  graph->configure_node = 0;
}

static bool s_editor_schematics_pin_type(LDKEditorSchematics *graph, LDKUIGraphPinRef ref,
    bool output, LDKTypeRef *type)
{
  u32 i = s_editor_schematics_index(graph, ref.node);
  return i < graph->node_count &&
      ldk_script_node_pin_type(&graph->definitions[i], ref.pin, output, type);
}

#include "ldk_editor_schematics_layout.h"
#include "ldk_editor_schematics_regions.h"

static rgba32 s_editor_schematics_link_color(LDKEditorSchematics *graph, LDKUIGraphPinRef from)
{
  LDKTypeRef type;
  return s_editor_schematics_pin_type(graph, from, true, &type) ?
      s_editor_schematics_type_color(type) : S_SCHEMATICS_EXEC_COLOR;
}

static bool s_editor_schematics_pin_connected(const LDKEditorSchematics *graph, u32 node, u32 pin)
{
  for (u32 i = 0; i < graph->link_count; ++i)
    if (graph->links[i].to.node == node && graph->links[i].to.pin == pin) return true;
  return false;
}

static float s_editor_schematics_widget_width(LDKTypeRef type)
{
  if (type == LDK_FIELD_ENTITY || ldk_script_type_is_asset(type)) return 220.0f;
  switch (type)
  {
  case LDK_FIELD_BOOL: return 30.0f;
  case LDK_FIELD_FLOAT: case LDK_FIELD_U32: case LDK_FIELD_I32: return 92.0f;
  case LDK_FIELD_U64: return 180.0f;
  case LDK_FIELD_VEC2: return 180.0f;
  case LDK_FIELD_VEC3: return 270.0f;
  case LDK_FIELD_VEC4: case LDK_FIELD_QUAT: return 360.0f;
  case LDK_FIELD_STRING: return 220.0f;
#define X(T, kind, member, array) case LDK_TYPE_ARRAY_OF(kind): return 260.0f;
    LDK_FUNCTION_ARRAY_TYPES(X)
#undef X
  default: return 0.0f;
  }
}

static void s_editor_schematics_function_pin(LDKEditorSchematics *graph, u32 index,
    u32 id, const char *name, LDKTypeRef type, bool output)
{
  LDKUIGraphNode *node = &graph->nodes[index];
  u32 p = node->pin_count;
  if (p >= graph->expanded_capacity) return;
  ++node->pin_count;
  char *label = graph->expanded_labels[p];
  LDKScriptNode *definition = &graph->definitions[index];
  bool expanded = ldk_script_node_pin_expanded(definition, id);
  if (type == LDK_FIELD_VOID)
    snprintf(label, sizeof(graph->expanded_labels[p]), "%s", name);
  else
    snprintf(label, sizeof(graph->expanded_labels[p]), "%s%s (%s)", expanded ? "- " : "", name,
        s_editor_schematics_type_name(type));
  graph->expanded_pins[p] = (LDKUIGraphPin){.id = id, .label = label,
      .color = s_editor_schematics_type_color(type), .output = output,
      .execution = type == LDK_FIELD_VOID, .group = expanded,
      .depth = id >> 12u ? 2u : id >> 8u ? 1u : 0u};
  if (!expanded && !output && !s_editor_schematics_pin_connected(graph, node->id, id))
  {
    float width = s_editor_schematics_widget_width(type);
    graph->expanded_pins[p].widget_width = width;
    if (id >> 8u && width > 0.0f && node->width < 300.0f + width)
      node->width = 300.0f + width;
  }
  if (expanded)
    for (u32 c = 0; c < ldk_script_type_member_count(type); ++c)
    {
      u32 child = ldk_script_pin_child(id, c);
      LDKTypeRef member;
      if (child && ldk_script_node_pin_type(definition, child, output, &member))
        s_editor_schematics_function_pin(graph, index, child,
            ldk_script_type_member_name(type, c), member, output);
    }
}

static const char *s_editor_schematics_builtin_category(LDKScriptNodeKind kind)
{
  if (kind == LDK_SCRIPT_NODE_LOCAL_ENTRY || kind == LDK_SCRIPT_NODE_LOCAL_RETURN ||
      kind == LDK_SCRIPT_NODE_LOCAL_CALL) return "Local Functions";
  if (kind == LDK_SCRIPT_NODE_SCENE_START || kind == LDK_SCRIPT_NODE_ON_EVENT ||
      kind == LDK_SCRIPT_NODE_TRIGGER_EVENT) return "Events";
  if (kind == LDK_SCRIPT_NODE_FLOAT || kind == LDK_SCRIPT_NODE_STRING) return "Constants";
  if (kind == LDK_SCRIPT_NODE_PRINT) return "Debug";
  if (kind == LDK_SCRIPT_NODE_VARIABLE_GET || kind == LDK_SCRIPT_NODE_VARIABLE_SET) return "Variable Nodes";
  if (ldk_script_node_is_collection(kind)) return "Collections";
  if (ldk_script_node_is_ui(kind)) return "Game UI";
  if (kind >= LDK_SCRIPT_NODE_BRANCH) return "Flow";
  if (kind >= LDK_SCRIPT_NODE_I32_TO_FLOAT) return "Conversions";
  if (kind >= LDK_SCRIPT_NODE_AND) return "Logic";
  if (kind >= LDK_SCRIPT_NODE_FLOAT_EQUAL) return "Comparisons";
  return "Operators";
}

static const char *s_editor_schematics_category(const LDKFunctionMeta *meta)
{
  if (meta->category && !strcmp(meta->category, "Game_UI")) return "Game UI";
  return meta->category && meta->category[0] ? meta->category : "Functions";
}

static const char *s_editor_schematics_callable_category(const LDKFunctionMeta *meta)
{
  if (!meta) return "Functions";
  LDKScriptCallableKind kind = ldk_script_callable_kind(meta);
  return kind == LDK_SCRIPT_CALLABLE_ASSET_PATH ? "Conversions" :
      kind != LDK_SCRIPT_CALLABLE_NATIVE ? "Properties" : s_editor_schematics_category(meta);
}

static rgba32 s_editor_schematics_category_color(const char *category)
{
  static const struct { const char *name; rgba32 color; } colors[] = {
    {"Events", 0xA44747FFu}, {"Constants", 0x606D7BFFu},
    {"Debug", 0xA36B32FFu}, {"Flow", 0x376E9EFFu},
    {"Operators", 0x7561A8FFu}, {"Comparisons", 0xA05283FFu},
    {"Logic", 0x397E7BFFu}, {"Conversions", 0x826547FFu},
    {"Variable Nodes", 0x4C8050FFu}, {"Collections", 0x777D38FFu},
    {"Game UI", 0xA15B68FFu}, {"Local Functions", 0x5260ADFFu},
    {"Imported Functions", 0x937344FFu}, {"Audio", 0x985C3DFFu}, {"Camera", 0x327F9AFFu},
    {"CharacterMovement", 0x36866AFFu}, {"Animation", 0x88569BFFu},
  };
  for (u32 i = 0; i < sizeof(colors) / sizeof(colors[0]); ++i)
    if (!strcmp(category, colors[i].name)) return colors[i].color;

  /* Stable FNV-1a hue, with bounded saturation and brightness. */
  u32 hash = 2166136261u;
  for (const unsigned char *p = (const unsigned char *)category; *p; ++p)
    hash = (hash ^ *p) * 16777619u;
  u32 hue = hash % 360u;
  u32 low = 55u + ((hash >> 16u) % 18u);
  u32 high = 126u + ((hash >> 24u) % 25u);
  u32 rising = low + (high - low) * (hue % 60u) / 60u;
  u32 falling = high - (high - low) * (hue % 60u) / 60u;
  u32 r, g, b;
  switch (hue / 60u)
  {
  case 0: r = high; g = rising; b = low; break;
  case 1: r = falling; g = high; b = low; break;
  case 2: r = low; g = high; b = rising; break;
  case 3: r = low; g = falling; b = high; break;
  case 4: r = rising; g = low; b = high; break;
  default: r = high; g = low; b = falling; break;
  }
  return (r << 24u) | (g << 16u) | (b << 8u) | 0xFFu;
}

/* Resolve on each draw; the editor never retains a pointer into game DLL
 * metadata across frames or hot reload. The labels are editor-owned. */
static void s_editor_schematics_functions_refresh(LDKEditorSchematics *graph)
{
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    LDKScriptNode *definition = &graph->definitions[i];
    LDKUIGraphNode *node = &graph->nodes[i];
    const char *category = definition->kind == LDK_SCRIPT_NODE_FUNCTION ?
        s_editor_schematics_callable_category(ldk_script_node_function(definition)) :
        s_editor_schematics_builtin_category(definition->kind);
    node->highlight = s_editor_schematics_category_color(category);
    u32 capacity = S_SCHEMATICS_FUNCTION_PIN_CAPACITY;
    for (u32 p = 0; p < LDK_SCRIPT_SPLIT_PIN_CAPACITY; ++p)
      for (u32 bit = 0; bit < 5u; ++bit)
        if (definition->split_pins[p] & (1u << bit)) capacity += 4u;
    graph->expanded_capacity = capacity;
    graph->expanded_pins = graph->function_pins[i];
    graph->expanded_labels = graph->function_labels[i];
    if (capacity > S_SCHEMATICS_FUNCTION_PIN_CAPACITY)
    {
      graph->expanded_pins = x_arena_alloc(graph->editor->ui.frame_arena,
          (size_t)capacity * sizeof(*graph->expanded_pins));
      graph->expanded_labels = x_arena_alloc(graph->editor->ui.frame_arena,
          (size_t)capacity * sizeof(*graph->expanded_labels));
      if (!graph->expanded_pins || !graph->expanded_labels)
      {
        node->pins = NULL;
        node->pin_count = 0;
        node->title = "Cannot allocate pin presentation";
        continue;
      }
    }
    node->body_height = 0.0f;
    node->body_before_pins = true;
    if (definition->kind == LDK_SCRIPT_NODE_FLOAT || definition->kind == LDK_SCRIPT_NODE_STRING)
    {
      node->body_height = 30.0f;
      node->body_before_pins = false;
    }
    if (definition->kind == LDK_SCRIPT_NODE_ADD || definition->kind == LDK_SCRIPT_NODE_PRINT)
    {
      const LDKUIGraphPin *pins = definition->kind == LDK_SCRIPT_NODE_ADD ? s_add_pins : s_print_pins;
      node->title = definition->kind == LDK_SCRIPT_NODE_ADD ? "Add (+)" : "Print";
      node->width = 320.0f;
      node->pin_count = 0;
      node->pins = graph->expanded_pins;
      for (u32 p = 0; p < 3u; ++p)
        s_editor_schematics_function_pin(graph, i, pins[p].id, pins[p].label,
            pins[p].id <= LDK_SCRIPT_PIN_EXEC_OUT ? LDK_FIELD_VOID : LDK_FIELD_FLOAT, pins[p].output);
      if (definition->kind == LDK_SCRIPT_NODE_ADD)
      {
        node->title = "Add (+)";
        node->body_height = 30.0f;
        if (ldk_script_node_is_collection(definition->kind))
      {
        LDKTypeRef type;
        if (ldk_script_node_pin_type(definition, LDK_SCRIPT_PIN_EXTRA_ARGUMENT, false, &type))
        {
          s_editor_schematics_function_pin(graph, i, LDK_SCRIPT_PIN_EXTRA_ARGUMENT, "Value", type, false);
          float width = s_editor_schematics_widget_width(type);
          if (width > 0.0f && node->width < 280.0f + width) node->width = 280.0f + width;
        }
      }
      u32 count = ldk_script_node_variadic_count(definition);
        for (u32 p = 2; p < count && p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
        {
          char name[16]; snprintf(name, sizeof(name), "%c", 'A' + (int)p);
          s_editor_schematics_function_pin(graph, i, ldk_script_variadic_pin(p), name, LDK_FIELD_FLOAT, false);
        }
      }
      continue;
    }
    if (definition->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY ||
        definition->kind == LDK_SCRIPT_NODE_LOCAL_RETURN ||
        definition->kind == LDK_SCRIPT_NODE_LOCAL_CALL)
    {
      bool entry = definition->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY;
      bool ret = definition->kind == LDK_SCRIPT_NODE_LOCAL_RETURN;
      LDKScriptFunction *f = s_editor_schematics_local_find(graph,
          entry || ret ? definition->function_id : definition->callee_id);
      node->title = entry ? "Function Entry" : ret ? "Return" : f ? f->name : "Missing function";
      node->width = 320.0f;
      node->pin_count = 0;
      node->pins = graph->expanded_pins;
      if (!f) continue;
      if (f->import_function_id)
        node->highlight = s_editor_schematics_category_color("Imported Functions");
      if (!entry) s_editor_schematics_function_pin(graph, i, LDK_SCRIPT_PIN_EXEC_IN, "", LDK_FIELD_VOID, false);
      if (!ret) s_editor_schematics_function_pin(graph, i, LDK_SCRIPT_PIN_EXEC_OUT, "", LDK_FIELD_VOID, true);
      if (!ret)
        for (u32 p = 0; p < f->input_count; ++p)
          s_editor_schematics_function_pin(graph, i,
              (entry ? LDK_SCRIPT_PIN_FUNCTION_RESULT : LDK_SCRIPT_PIN_FUNCTION_ARGUMENT) + p,
              f->inputs[p].name, f->inputs[p].type, entry);
      if (!entry)
        for (u32 p = 0; p < f->output_count; ++p)
          s_editor_schematics_function_pin(graph, i,
              (ret ? LDK_SCRIPT_PIN_FUNCTION_ARGUMENT : LDK_SCRIPT_PIN_FUNCTION_RESULT) + p,
              f->outputs[p].name, f->outputs[p].type, !ret);
      continue;
    }
    if (definition->kind == LDK_SCRIPT_NODE_ON_EVENT ||
        definition->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT)
    {
      bool trigger = definition->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT;
      const LDKFunctionMeta *meta = ldk_script_node_event(definition);
      node->width = 320.0f;
      node->title = trigger ? "Trigger Event" : "OnEvent";
      node->body_height = 30.0f;
      node->pins = graph->expanded_pins;
      node->pin_count = 0;
      if (meta)
      {
        if (trigger)
          s_editor_schematics_function_pin(graph, i, LDK_SCRIPT_PIN_EXEC_IN, "Exec", LDK_FIELD_VOID, false);
        s_editor_schematics_function_pin(graph, i, LDK_SCRIPT_PIN_EXEC_OUT,
            trigger ? "Then" : "Exec", LDK_FIELD_VOID, true);
        for (u32 p = 0; p < meta->parameter_count; ++p)
        {
          LDKTypeRef type = meta->parameters[p].type;
          s_editor_schematics_function_pin(graph, i,
              (trigger ? LDK_SCRIPT_PIN_FUNCTION_ARGUMENT : LDK_SCRIPT_PIN_EVENT_ARGUMENT) + p,
              meta->parameters[p].name, type, !trigger);
          float width = trigger && !ldk_script_node_pin_expanded(definition, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + p) ?
              s_editor_schematics_widget_width(type) : 0.0f;
          if (width > 0.0f && node->width < 280.0f + width)
            node->width = 280.0f + width;
        }
        if (trigger)
          s_editor_schematics_function_pin(graph, i, LDK_SCRIPT_PIN_FUNCTION_RESULT,
              "Success", LDK_FIELD_BOOL, true);
      }
      continue;
    }
    if (definition->kind == LDK_SCRIPT_NODE_SEQUENCE)
    {
      node->title = "Sequence";
      node->width = s_editor_schematics_sequence_width(definition, node->vertical_execution);
      node->body_height = 30.0f;
      node->pins = graph->expanded_pins;
      node->pin_count = 0;
      s_editor_schematics_function_pin(graph, i, LDK_SCRIPT_PIN_EXEC_IN, "Exec", LDK_FIELD_VOID, false);
      u32 count = definition->sequence_count ? definition->sequence_count : 2u;
      for (u32 p = 0; p < count && p < LDK_SCRIPT_SEQUENCE_CAPACITY; ++p)
      {
        char label[16];
        snprintf(label, sizeof(label), "%u", p + 1u);
        s_editor_schematics_function_pin(graph, i, LDK_SCRIPT_PIN_SEQUENCE_FIRST + p, label, LDK_FIELD_VOID, true);
      }
      continue;
    }
    const char *builtin = ldk_script_builtin_name(definition->kind);
    if (builtin)
    {
      const char *operator_name = s_editor_schematics_operator_label(definition->kind);
      node->title = operator_name ? operator_name : builtin;
      if (operator_name || ldk_script_node_variadic_count(definition) || ldk_script_node_is_collection(definition->kind)) node->body_height = 30.0f;
      if (definition->kind == LDK_SCRIPT_NODE_VARIABLE_GET || definition->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
      {
        node->body_height = 30.0f;
        u32 v = s_editor_schematics_variable_index(graph, definition->variable_id);
        if (v < graph->variable_count)
        {
          snprintf(graph->variable_titles[i], sizeof(graph->variable_titles[i]), "%s %s",
              definition->kind == LDK_SCRIPT_NODE_VARIABLE_GET ? "Get" : "Set",
              graph->variables[v].name);
          node->title = graph->variable_titles[i];
        }
      }
      node->width = 320.0f;
      node->pin_count = 0;
      node->pins = graph->expanded_pins;
      for (u32 direction = 0; direction < 2u; ++direction)
        for (u32 p = LDK_SCRIPT_PIN_EXEC_IN; p <= LDK_SCRIPT_PIN_ARRAY_AUX; ++p)
        {
          LDKTypeRef type;
          bool output = direction != 0;
          const char *name = ldk_script_builtin_pin_name(definition->kind, p, output);
          if (!name || !ldk_script_node_pin_type(definition, p, output, &type)) continue;
          s_editor_schematics_function_pin(graph, i, p, name, type, output);
          float width = ldk_script_node_pin_expanded(definition, p) ? 0.0f : s_editor_schematics_widget_width(type);
          if (!output && width > 0.0f && node->width < 280.0f + width)
            node->width = 280.0f + width;
        }
      if (ldk_script_node_is_ui(definition->kind))
        for (u32 p = LDK_SCRIPT_PIN_EXTRA_ARGUMENT; p < LDK_SCRIPT_PIN_EXTRA_ARGUMENT + 2u; ++p)
        {
          LDKTypeRef type;
          const char *name = ldk_script_builtin_pin_name(definition->kind, p, false);
          if (name && ldk_script_node_pin_type(definition, p, false, &type))
            s_editor_schematics_function_pin(graph, i, p, name, type, false);
        }
      u32 count = ldk_script_node_variadic_count(definition);
      for (u32 p = 2; p < count && p < LDK_FUNCTION_PARAMETER_CAPACITY; ++p)
      {
        LDKTypeRef type;
        u32 pin = ldk_script_variadic_pin(p);
        if (!ldk_script_node_pin_type(definition, pin, false, &type)) continue;
        char name[16]; snprintf(name, sizeof(name), "%c", 'A' + (int)p);
        s_editor_schematics_function_pin(graph, i, pin, name, type, false);
      }
      continue;
    }
    if (definition->kind != LDK_SCRIPT_NODE_FUNCTION) continue;
    node->width = 320.0f;
    node->title = definition->function;
    node->pins = graph->expanded_pins;
    node->pin_count = 0;
    const LDKFunctionMeta *meta = ldk_script_node_function(definition);
    if (!meta)
    {
      node->title = "Unavailable function (signature changed)";
      continue;
    }
    LDKScriptCallableKind callable_kind = ldk_script_callable_kind(meta);
    const char *callable_label = s_editor_schematics_callable_label(callable_kind);
    if (callable_label)
    {
      const LDKComponentFieldMeta *field = ldk_script_callable_field(meta);
      const char *owner = ldk_script_callable_owner(meta);
      if (field && owner)
      {
        bool setter = callable_kind == LDK_SCRIPT_CALLABLE_COMPONENT_SET ||
            callable_kind == LDK_SCRIPT_CALLABLE_SYSTEM_SET;
        snprintf(graph->variable_titles[i], sizeof(graph->variable_titles[i]), "%s %s.%s",
            setter ? "Set" : "Get", owner, field->name);
      }
      else
        snprintf(graph->variable_titles[i], sizeof(graph->variable_titles[i]), "%s (%s)",
            callable_label, s_editor_schematics_type_name(meta->parameters[0].type));
      node->title = graph->variable_titles[i];
      node->body_height = callable_kind == LDK_SCRIPT_CALLABLE_ASSET_PATH ? 30.0f : 60.0f;
    }
    else
    {
      s_editor_schematics_friendly_name(meta->name, graph->variable_titles[i], sizeof(graph->variable_titles[i]));
      node->title = graph->variable_titles[i];
    }
    if (!meta->pure)
    {
      s_editor_schematics_function_pin(graph, i, LDK_SCRIPT_PIN_EXEC_IN, "Exec", LDK_FIELD_VOID, false);
      s_editor_schematics_function_pin(graph, i, LDK_SCRIPT_PIN_EXEC_OUT, "Then", LDK_FIELD_VOID, true);
    }
    for (u32 p = 0; p < meta->parameter_count; ++p)
    {
      s_editor_schematics_function_pin(graph, i, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + p,
          meta->parameters[p].name, meta->parameters[p].type, false);
      float width = ldk_script_node_pin_expanded(definition, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + p) ?
          0.0f : s_editor_schematics_widget_width(meta->parameters[p].type);
      if (width > 0.0f && node->width < 280.0f + width)
        node->width = 280.0f + width;
    }
    if (meta->return_type != LDK_FIELD_VOID)
    {
      const char *label = "Result";
      if (meta->category && !strcmp(meta->category, "Spatial") &&
          !strncmp(meta->name, "ldk_script_", 11))
        label = meta->return_type == LDK_FIELD_BOOL ? "Hit" : "Entities";
      s_editor_schematics_function_pin(graph, i, LDK_SCRIPT_PIN_FUNCTION_RESULT, label, meta->return_type, true);
    }
    for (u32 p = 0; p < meta->output_count; ++p)
      s_editor_schematics_function_pin(graph, i, LDK_SCRIPT_PIN_FUNCTION_RESULT + p + 1u,
          meta->outputs[p].name, meta->outputs[p].type, true);
  }
}

static bool s_editor_schematics_can_connect(
    LDKUIGraphPinRef from, LDKUIGraphPinRef to, void *user)
{
  LDKEditorSchematics *graph = user;
  LDKTypeRef from_type, to_type;
  if (graph->link_count == UINT32_MAX || graph->next_id >= UINT32_MAX - 1u || from.node == to.node ||
      !s_editor_schematics_pin_type(graph, from, true, &from_type) ||
      !s_editor_schematics_pin_type(graph, to, false, &to_type) || from_type != to_type)
    return false;
  const LDKScriptNode *source = &graph->definitions[s_editor_schematics_index(graph, from.node)];
  const LDKScriptNode *target = &graph->definitions[s_editor_schematics_index(graph, to.node)];
  if (source->function_id != target->function_id) return false;
  if (!ldk_script_node_pin_visible(source, from.pin, true) ||
      !ldk_script_node_pin_visible(target, to.pin, false) ||
      ldk_script_node_pin_expanded(source, from.pin) || ldk_script_node_pin_expanded(target, to.pin)) return false;
  for (u32 i = 0; i < graph->link_count; ++i)
  {
    const LDKUIGraphLink *link = &graph->links[i];
    if (link->to.node == to.node && link->to.pin == to.pin &&
        (to_type != LDK_FIELD_VOID || (link->from.node == from.node && link->from.pin == from.pin)))
      return false;
  }
  return true;
}

/* Return the occupied execution output, if any. */
static u32 s_editor_schematics_execution_link(LDKEditorSchematics *graph, LDKUIGraphPinRef from)
{
  LDKTypeRef type;
  if (s_editor_schematics_pin_type(graph, from, true, &type) && type == LDK_FIELD_VOID)
    for (u32 i = 0; i < graph->link_count; ++i)
      if (graph->links[i].from.node == from.node && graph->links[i].from.pin == from.pin)
        return i;
  return graph->link_count;
}

static bool s_editor_schematics_append_link(LDKEditorSchematics *graph, LDKUIGraphPinRef from,
    LDKUIGraphPinRef to)
{
  if (graph->link_count == UINT32_MAX || graph->next_id >= UINT32_MAX - 1u ||
      !s_editor_schematics_reserve_links(graph, graph->link_count + 1u)) return false;
  graph->links[graph->link_count++] = (LDKUIGraphLink){.id = ++graph->next_id,
      .from = from, .to = to, .color = s_editor_schematics_link_color(graph, from)};
  graph->dirty = true;
  return true;
}

static void s_editor_schematics_connection_popup(LDKEditorSchematics *graph, LDKUIContext *ui, bool readonly)
{
  if (readonly || (ui->keyboard && ldk_os_keyboard_key_down((LDKKeyboardState *)ui->keyboard, LDK_KEYCODE_ESCAPE)))
    ldk_ui_close_popup(ui, S_SCHEMATICS_CONNECTION_POPUP_ID);
  if (!ldk_ui_begin_popup(ui, S_SCHEMATICS_CONNECTION_POPUP_ID)) return;
  LDKUIGraphPinRef from = graph->pending_from, to = graph->pending_to;
  u32 occupied = s_editor_schematics_execution_link(graph, from);
  if (occupied == graph->link_count || !s_editor_schematics_can_connect(from, to, graph))
  {
    ldk_ui_close_current_popup(ui);
    ldk_ui_end_popup(ui);
    return;
  }
  LDKUIGraphLink old = graph->links[occupied];
  u32 index = s_editor_schematics_index(graph, old.to.node);
  bool append = index < graph->node_count && graph->definitions[index].kind == LDK_SCRIPT_NODE_SEQUENCE;
  u32 count = append ? graph->definitions[index].sequence_count : 0u;
  if (!count) count = 2u;
  /* Appending to a shared Sequence would also change its other callers. */
  if (append)
  {
    u32 sources = 0;
    for (u32 i = 0; i < graph->link_count; ++i)
      if (graph->links[i].to.node == old.to.node && graph->links[i].to.pin == old.to.pin)
        ++sources;
    append = sources == 1u && count < LDK_SCRIPT_SEQUENCE_CAPACITY && old.to.node != to.node;
  }
  ldk_ui_label(ui, "Execution output already connected");
  if (ldk_ui_button(ui, "Replace Connection"))
  {
    graph->links[occupied].to = to;
    graph->dirty = true;
    ldk_ui_close_current_popup(ui);
  }
  else
  {
    bool insert = ldk_ui_button(ui, append ? "Append to Sequence" : "Insert Sequence");
    if (insert)
    {
      bool ok = false;
      if (append && count < LDK_SCRIPT_SEQUENCE_CAPACITY)
      {
        LDKUIGraphPinRef next = {old.to.node, LDK_SCRIPT_PIN_SEQUENCE_FIRST + count};
        if (next.node != to.node && s_editor_schematics_append_link(graph, next, to))
        {
          graph->definitions[index].sequence_count = count + 1u;
          graph->links[graph->link_count - 1u].color = S_SCHEMATICS_EXEC_COLOR;
          ok = true;
        }
      }
      else if (!append && graph->next_id <= UINT32_MAX - 4u && graph->link_count <= UINT32_MAX - 2u &&
          s_editor_schematics_reserve_links(graph, graph->link_count + 2u))
      {
        u32 source = s_editor_schematics_index(graph, from.node);
        LDKUIPoint pos = graph->nodes[source].position;
        if (graph->nodes[source].vertical_execution)
          pos.y += ldk_ui_graph_node_size(&graph->nodes[source]).h + 60.0f;
        else pos.x += graph->nodes[source].width + 60.0f;
        if (s_editor_schematics_add(graph, LDK_SCRIPT_NODE_SEQUENCE, pos))
        {
          u32 id = graph->nodes[graph->node_count - 1u].id;
          graph->links[occupied].to = (LDKUIGraphPinRef){id, LDK_SCRIPT_PIN_EXEC_IN};
          s_editor_schematics_append_link(graph, (LDKUIGraphPinRef){id, LDK_SCRIPT_PIN_SEQUENCE_FIRST}, old.to);
          s_editor_schematics_append_link(graph, (LDKUIGraphPinRef){id, LDK_SCRIPT_PIN_SEQUENCE_FIRST + 1u}, to);
          ok = true;
        }
      }
      if (!ok) ldk_log_error("[Schematics] Cannot insert execution sequence.\n");
      ldk_ui_close_current_popup(ui);
    }
    else if (ldk_ui_button(ui, "Cancel")) ldk_ui_close_current_popup(ui);
  }
  ldk_ui_end_popup(ui);
}

/* The graph only adapts its temporary call-value representation and the
 * geometry. Scalar/vector control selection and parsing are shared with the
 * Inspector. One text buffer is retained while an axis owns keyboard focus. */
typedef struct LDKEditorSchematicsValueControl
{
  LDKEditorSchematics *graph;
  LDKUIContext *ui;
  u32 owner;
  u32 pin;
  LDKTypeRef type;
  LDKUIId id; /* zero selects layout mode */
  LDKUIRect rect;
  bool variable;
} LDKEditorSchematicsValueControl;

static LDKUIId s_editor_schematics_value_id(LDKUIId base, u32 axis)
{
  /* Keep the original scalar widget ID. Give each additional axis a stable ID. */
  if (!axis) return base;
  LDKUIId id = (base ^ (0x9e3779b9u * axis)) * 16777619u;
  return id ? id : 1u;
}

static u32 s_editor_schematics_value_number(void *user, LDKFieldType type,
    u32 index, char *buffer, u32 capacity, const float *value)
{
  (void)value;
  LDKEditorSchematicsValueControl *control = user;
  LDKUIContext *ui = control->ui;
  LDKEditorSchematicsValueInput *state = &control->graph->value_input;
  LDKUIId id = control->id ? s_editor_schematics_value_id(control->id, index) : 0u;
  bool matches = state->id && ui->focused_id == state->id &&
      state->owner == control->owner && state->pin == control->pin &&
      state->axis == index && state->type == control->type &&
      state->variable == control->variable && (!id || id == state->id);
  char *edit = matches ? state->text : buffer;
  LDKUIInputType input_type = ldki_editor_value_input_type(type);
  /* The decimal widget does not accept exponent notation. Preserve editing
   * of small/large values formatted by the round-trip codec. */
  if (type == LDK_FIELD_FLOAT && (strchr(edit, 'e') || strchr(edit, 'E')))
    input_type = LDK_UI_INPUT_TYPE_TEXT;
  u32 result;
  if (id)
    result = ldk_ui_widget_input_box_typed(ui, id, edit, capacity, control->rect, input_type);
  else
  {
    ldk_ui_push_id_u32(ui, index);
    result = ldk_ui_input_box_typed(ui, edit, capacity, input_type);
    id = ui->last_id;
    ldk_ui_pop_id(ui);
  }
  if (matches && (result & LDK_UI_INPUT_BOX_CHANGED))
    snprintf(buffer, capacity, "%s", edit);
  if (result & LDK_UI_INPUT_BOX_CANCELED)
  {
    if (matches) state->id = 0u;
  }
  else if (ui->focused_id == id && ui->input_box_id == id)
  {
    if (!matches)
    {
      *state = (LDKEditorSchematicsValueInput){.owner = control->owner,
          .pin = control->pin, .axis = index, .type = control->type,
          .id = id, .variable = control->variable};
      snprintf(state->text, sizeof(state->text), "%s", edit);
    }
  }
  return result;
}

static bool s_editor_schematics_value_toggle(void *user, bool value)
{
  LDKEditorSchematicsValueControl *control = user;
  return control->id ? ldk_ui_widget_toggle(control->ui, control->id, value, control->rect) :
      ldk_ui_toggle(control->ui, value);
}

static u32 s_editor_schematics_value_text(void *user, char *buffer, u32 capacity)
{
  LDKEditorSchematicsValueControl *control = user;
  return control->id ? ldk_ui_widget_input_box(control->ui, control->id, buffer, capacity, control->rect) :
      ldk_ui_input_box(control->ui, buffer, capacity);
}

static bool s_editor_schematics_value_vector(void *user, float **values, u32 count)
{
  LDKEditorSchematicsValueControl *control = user;
  LDKUIRect rect = control->rect;
  LDKEditorValueControls controls = {.user = control, .strict = true,
      .number = s_editor_schematics_value_number};
  bool changed = false;
  if (!control->id) ldk_ui_begin_horizontal(control->ui);
  for (u32 i = 0; i < count; ++i)
  {
    if (control->id)
    {
      float gap = 3.0f;
      float width = fmaxf(0.0f, (rect.w - gap * (count - 1u)) / count);
      control->rect = (LDKUIRect){rect.x + (width + gap) * i, rect.y, width, rect.h};
    }
    changed |= ldki_editor_value_float_edit(&controls, i, values[i]);
  }
  if (!control->id) ldk_ui_end_horizontal(control->ui);
  control->rect = rect;
  return changed;
}

static bool s_editor_schematics_value_edit(LDKEditorSchematicsValueControl *control,
    char *buffer, u32 capacity)
{
  LDKTypeRef type = control->type;
  LDKEditorValueControls controls = {.user = control, .strict = true,
      .number = s_editor_schematics_value_number, .vector = s_editor_schematics_value_vector,
      .toggle = s_editor_schematics_value_toggle, .text = s_editor_schematics_value_text};
  if (type == LDK_FIELD_STRING)
    return ldki_editor_value_edit(&controls, type, buffer, capacity);
  if (!ldki_editor_value_supported(type))
  {
    /* Homogeneous arrays still have their original text representation. */
    if (!ldk_script_literal_default(type)) return false;
    if (!buffer[0]) snprintf(buffer, capacity, "%s", ldk_script_literal_default(type));
    return (s_editor_schematics_value_text(control, buffer, capacity) & LDK_UI_INPUT_BOX_CHANGED) != 0;
  }
  LDKFunctionValue value;
  if (!ldk_script_literal_parse(type, buffer, &value) &&
      !ldk_script_literal_parse(type, ldk_script_literal_default(type), &value)) return false;
  void *raw = NULL;
  switch (type)
  {
  case LDK_FIELD_BOOL: raw = &value.boolean; break;
  case LDK_FIELD_I32: raw = &value.int32; break;
  case LDK_FIELD_U32: raw = &value.uint32; break;
  case LDK_FIELD_U64: raw = &value.uint64; break;
  case LDK_FIELD_FLOAT: raw = &value.f32; break;
  case LDK_FIELD_VEC2: raw = &value.vec2; break;
  case LDK_FIELD_VEC3: raw = &value.vec3; break;
  case LDK_FIELD_VEC4: raw = &value.vec4; break;
  case LDK_FIELD_QUAT: raw = &value.quat; break;
  default: return false;
  }
  return ldki_editor_value_edit(&controls, type, raw, 0u) &&
      ldk_script_literal_format(&value, buffer, capacity);
}

static void s_editor_schematics_set_callable(LDKScriptNode *node, const LDKFunctionMeta *meta)
{
  snprintf(node->function, sizeof(node->function), "%s", meta->name);
  node->signature = meta->signature;
}

static void s_editor_schematics_configure_callable(LDKUIContext *ui, LDKUIId id,
    LDKEditorSchematics *graph, u32 index, LDKUIRect rect, const LDKFunctionMeta *current)
{
  LDKScriptCallableKind kind = ldk_script_callable_kind(current);
  if (kind == LDK_SCRIPT_CALLABLE_NATIVE) return;
  u32 count = ldk_script_callable_count();
  const LDKFunctionMeta **options = x_arena_alloc(ui->frame_arena, (size_t)count * sizeof(*options));
  const char **labels = x_arena_alloc(ui->frame_arena, (size_t)count * sizeof(*labels));
  if (!options || !labels) return;
  LDKScriptNode candidate = graph->definitions[index];
  u32 n = 0, selected = 0;
  bool asset = kind == LDK_SCRIPT_CALLABLE_ASSET_PATH;
  for (u32 j = 0; j < count; ++j)
  {
    const LDKFunctionMeta *meta = ldk_script_callable_get(j);
    if (!meta || ldk_script_callable_kind(meta) != kind) continue;
    s_editor_schematics_set_callable(&candidate, meta);
    if (!s_editor_schematics_configuration_compatible(graph, index, &candidate)) continue;
    if (!asset)
    {
      u32 k = 0;
      while (k < n && strcmp(options[k]->category, meta->category)) ++k;
      if (k < n) continue;
    }
    if (asset ? meta == current : !strcmp(meta->category, current->category)) selected = n;
    options[n] = meta;
    labels[n++] = asset ? s_editor_schematics_type_name(meta->parameters[0].type) :
        ldk_script_callable_owner(meta);
  }
  if (!n) return;
  LDKUIRect first = rect;
  first.h = asset ? rect.h : rect.h * 0.5f;
  u32 next = ldk_ui_widget_combo_box(ui, id, labels, n, selected, first);
  if (next != selected && next < n)
  {
    s_editor_schematics_set_callable(&candidate, options[next]);
    s_editor_schematics_configure(graph, index, &candidate);
    return;
  }
  if (asset) return;
  n = selected = 0;
  for (u32 j = 0; j < count; ++j)
  {
    const LDKFunctionMeta *meta = ldk_script_callable_get(j);
    if (!meta || ldk_script_callable_kind(meta) != kind || strcmp(meta->category, current->category)) continue;
    const LDKComponentFieldMeta *field = ldk_script_callable_field(meta);
    if (!field) continue;
    s_editor_schematics_set_callable(&candidate, meta);
    if (!s_editor_schematics_configuration_compatible(graph, index, &candidate)) continue;
    if (meta == current) selected = n;
    options[n] = meta;
    labels[n++] = field->name;
  }
  if (!n) return;
  LDKUIRect second = {rect.x, rect.y + first.h, rect.w, first.h};
  next = ldk_ui_widget_combo_box(ui, s_editor_schematics_value_id(id, 1u), labels, n, selected, second);
  if (next != selected && next < n)
  {
    s_editor_schematics_set_callable(&candidate, options[next]);
    s_editor_schematics_configure(graph, index, &candidate);
  }
}

static void s_editor_schematics_configure_builtin(LDKUIContext *ui, LDKUIId id,
    LDKEditorSchematics *graph, u32 index, LDKUIRect rect)
{
  const LDKScriptNode *node = &graph->definitions[index];
  LDKScriptNode candidate = *node;
  if (node->kind == LDK_SCRIPT_NODE_SEQUENCE)
  {
    const char *labels[LDK_SCRIPT_SEQUENCE_CAPACITY];
    char text[LDK_SCRIPT_SEQUENCE_CAPACITY][24];
    u32 counts[LDK_SCRIPT_SEQUENCE_CAPACITY], count = 0, selected = 0;
    u32 current = node->sequence_count ? node->sequence_count : 2u;
    for (u32 n = 2; n <= LDK_SCRIPT_SEQUENCE_CAPACITY; ++n)
    {
      candidate.sequence_count = n;
      if (!s_editor_schematics_configuration_compatible(graph, index, &candidate)) continue;
      if (n == current) selected = count;
      counts[count] = n;
      snprintf(text[count], sizeof(text[count]), "Outputs: %u", n);
      labels[count] = text[count];
      ++count;
    }
    if (count)
    {
      u32 next = ldk_ui_widget_combo_box(ui, id, labels, count, selected, rect);
      if (next < count && next != selected)
      {
        candidate.sequence_count = counts[next];
        s_editor_schematics_configure(graph, index, &candidate);
      }
    }
    return;
  }
  if (ldk_script_node_is_collection(node->kind))
  {
    u32 available = ldk_script_collection_element_type_count();
    const char **labels = x_arena_alloc(ui->frame_arena, available * sizeof(*labels));
    LDKTypeRef *types = x_arena_alloc(ui->frame_arena, available * sizeof(*types));
    if (!labels || !types) return;
    u32 count = 0, selected = 0;
    for (u32 t = 0; t < available; ++t)
    {
      LDKTypeRef type = ldk_script_collection_element_type_get(t);
      candidate.variable_type = LDK_TYPE_COLLECTION_OF(type);
      if (!s_editor_schematics_configuration_compatible(graph, index, &candidate)) continue;
      if (candidate.variable_type == node->variable_type) selected = count;
      types[count] = candidate.variable_type;
      labels[count++] = s_editor_schematics_type_name(type);
    }
    if (count)
    {
      u32 next = ldk_ui_widget_combo_box(ui, id, labels, count, selected, rect);
      if (next != selected && next < count)
      {
        candidate.variable_type = types[next];
        s_editor_schematics_configure(graph, index, &candidate);
      }
    }
    return;
  }
  if (node->kind == LDK_SCRIPT_NODE_ON_EVENT || node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT)
  {
    u32 available = ldk_event_metadata_count();
    const char **labels = available ? x_arena_alloc(ui->frame_arena, available * sizeof(*labels)) : NULL;
    const LDKFunctionMeta **events = available ? x_arena_alloc(ui->frame_arena, available * sizeof(*events)) : NULL;
    if (!labels || !events) return;
    u32 count = 0, selected = 0;
    for (u32 v = 0; v < available; ++v)
    {
      const LDKFunctionMeta *meta = ldk_event_metadata_get(v);
      if (!meta || (node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT &&
          !ldk_event_metadata_can_emit(meta))) continue;
      snprintf(candidate.function, sizeof(candidate.function), "%s", meta->name);
      candidate.signature = meta->signature;
      if (!s_editor_schematics_configuration_compatible(graph, index, &candidate)) continue;
      if (candidate.signature == node->signature && !strcmp(candidate.function, node->function)) selected = count;
      events[count] = meta;
      labels[count++] = meta->name;
    }
    if (!count) return;
    u32 next = ldk_ui_widget_combo_box(ui, id, labels, count, selected, rect);
    if (next < count && (next != selected || !ldk_script_node_event(node)))
    {
      snprintf(candidate.function, sizeof(candidate.function), "%s", events[next]->name);
      candidate.signature = events[next]->signature;
      s_editor_schematics_configure(graph, index, &candidate);
    }
    return;
  }
  if (node->kind == LDK_SCRIPT_NODE_VARIABLE_GET || node->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
  {
    if (!graph->variable_count) return;
    const char **labels = x_arena_alloc(ui->frame_arena, (size_t)graph->variable_count * sizeof(*labels));
    u32 *variables = x_arena_alloc(ui->frame_arena, (size_t)graph->variable_count * sizeof(*variables));
    if (!labels || !variables) return;
    u32 count = 0, selected = 0;
    for (u32 v = 0; v < graph->variable_count; ++v)
    {
      if (graph->variables[v].function_id && graph->variables[v].function_id != node->function_id) continue;
      candidate.variable_id = graph->variables[v].id;
      candidate.variable_type = graph->variables[v].type;
      if (!s_editor_schematics_configuration_compatible(graph, index, &candidate)) continue;
      if (candidate.variable_id == node->variable_id) selected = count;
      variables[count] = v;
      labels[count++] = graph->variables[v].name;
    }
    if (!count) return;
    u32 next = ldk_ui_widget_combo_box(ui, id, labels, count, selected, rect);
    if (next != selected && next < count)
    {
      candidate.variable_id = graph->variables[variables[next]].id;
      candidate.variable_type = graph->variables[variables[next]].type;
      s_editor_schematics_configure(graph, index, &candidate);
    }
    return;
  }
  u32 variadic = ldk_script_node_variadic_count(node);
  const char *label = s_editor_schematics_operator_label(node->kind);
  if (label)
  {
    const char *labels[LDK_SCRIPT_NODE_COUNT];
    LDKScriptNodeKind kinds[LDK_SCRIPT_NODE_COUNT];
    u32 count = 0, selected = 0;
    LDKScriptNodeKind family = s_editor_schematics_operator_family(node->kind);
    for (u32 k = 0; k < LDK_SCRIPT_NODE_COUNT; ++k)
    {
      if (s_editor_schematics_operator_family((LDKScriptNodeKind)k) != family) continue;
      candidate.kind = (LDKScriptNodeKind)k;
      LDKTypeRef type;
      if (!ldk_script_node_pin_type(&candidate, LDK_SCRIPT_PIN_FLOAT_A, false, &type) ||
          !s_editor_schematics_configuration_compatible(graph, index, &candidate)) continue;
      if (candidate.kind == node->kind) selected = count;
      kinds[count] = candidate.kind;
      labels[count++] = s_editor_schematics_type_name(type);
    }
    LDKUIRect type_rect = rect;
    if (variadic) type_rect.w *= 0.5f;
    if (count)
    {
      u32 next = ldk_ui_widget_combo_box(ui, id, labels, count, selected, type_rect);
      if (next != selected && next < count)
      {
        candidate.kind = kinds[next];
        s_editor_schematics_configure(graph, index, &candidate);
        return;
      }
    }
    if (variadic) { rect.x += type_rect.w + 4.0f; rect.w -= type_rect.w + 4.0f; }
  }
  if (variadic)
  {
    const char *labels[LDK_FUNCTION_PARAMETER_CAPACITY];
    char text[LDK_FUNCTION_PARAMETER_CAPACITY][24];
    u32 counts[LDK_FUNCTION_PARAMETER_CAPACITY], count = 0, selected = 0;
    candidate = *node;
    for (u32 n = 2; n <= LDK_FUNCTION_PARAMETER_CAPACITY; ++n)
    {
      candidate.input_count = n;
      if (!s_editor_schematics_configuration_compatible(graph, index, &candidate)) continue;
      if (n == variadic) selected = count;
      counts[count] = n;
      snprintf(text[count], sizeof(text[count]), "Inputs: %u", n);
      labels[count] = text[count];
      ++count;
    }
    if (count)
    {
      u32 next = ldk_ui_widget_combo_box(ui, s_editor_schematics_value_id(id, 1u), labels, count, selected, rect);
      if (next != selected && next < count)
      {
        candidate.input_count = counts[next];
        s_editor_schematics_configure(graph, index, &candidate);
      }
    }
  }
}

static void s_editor_schematics_body(LDKUIContext *ui, LDKUIId id, u32 node_id,
    LDKUIRect rect, void *user)
{
  LDKEditorSchematics *graph = user;
  u32 i = s_editor_schematics_index(graph, node_id);
  if (i == graph->node_count) return;
  LDKScriptNodeKind kind = graph->definitions[i].kind;
  if (kind != LDK_SCRIPT_NODE_FLOAT && kind != LDK_SCRIPT_NODE_STRING)
  {
    const LDKFunctionMeta *meta = ldk_script_node_function(&graph->definitions[i]);
    if (meta) s_editor_schematics_configure_callable(ui, id, graph, i, rect, meta);
    else s_editor_schematics_configure_builtin(ui, id, graph, i, rect);
    return;
  }
  LDKEditorSchematicsValueControl control = {.graph = graph, .ui = ui,
      .owner = node_id, .type = kind == LDK_SCRIPT_NODE_FLOAT ? LDK_FIELD_FLOAT : LDK_FIELD_STRING,
      .id = id, .rect = rect};
  if (s_editor_schematics_value_edit(&control, graph->values[i], sizeof(graph->values[i])))
    graph->dirty = true;
}

static bool s_editor_schematics_drop(LDKUIContext *ui, LDKUIRect rect,
    u32 *type, XSmallstr *payload)
{
  if (!ui->mouse || !ui->active_id || !ui->current_window ||
      ui->hovered_window_id != ui->current_window->id ||
      !ldk_os_mouse_button_up((LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT)) return false;
  LDKPoint point = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
  return ldk_rectf_contains(&rect, (float)point.x, (float)point.y) &&
      ldk_rectf_contains(&ui->clip_rect, (float)point.x, (float)point.y) &&
      ldk_ui_drag_n_drop_payload_get_and_remove(type, payload);
}

static bool s_editor_schematics_entity_payload(const XSmallstr *payload, LDKEntity *entity)
{
  return sscanf(payload->buf, "%" SCNu32 ":%" SCNu32, &entity->index, &entity->version) == 2 &&
      ldk_ecs_entity_is_alive(*entity) &&
      !ldk_entity_internal_flags_has(ldk_ecs_entity_registry_get(), *entity, LDK_ENTITY_INTERNAL_EDITOR);
}

/* Reserve a separate hit rectangle for X so drops and selection only affect
 * the value button. Inline graph widgets use explicit screen rectangles. */
static bool s_editor_schematics_reference_button(LDKEditorContext *editor,
    LDKUIId id, const char *label, LDKUIRect *rect, bool readonly,
    bool has_value, bool *clear)
{
  LDKUIContext *ui = &editor->ui;
  LDKUIRect clear_rect = *rect;
  float width = fminf(rect->h, rect->w * 0.4f);
  float spacing = fminf(4.0f, rect->w - width);
  clear_rect.x += rect->w - width;
  clear_rect.w = width;
  rect->w -= width + spacing;

  LDKUIRect clip = ui->clip_rect;
  ui->clip_rect = ldk_rectf_intersect(&clip, rect);
  bool clicked = ldk_ui_widget_button(ui, id, label, *rect);
  ui->clip_rect = ldk_rectf_intersect(&clip, &clear_rect);
  LDKUIIcon icon = ldki_editor_reference_clear_icon(editor);
  float icon_size = fminf(icon.size.w, fminf(clear_rect.w, clear_rect.h));
  icon.size = ldk_sizef(icon_size, icon_size);
  ldk_ui_begin_disabled(ui, readonly || !has_value);
  *clear = ldk_ui_widget_icon_button(ui,
      s_editor_schematics_value_id(id, 1u), icon, NULL, clear_rect) &&
      !readonly && has_value;
  ldk_ui_end_disabled(ui);
  ui->clip_rect = clip;
  return clicked;
}

static bool s_editor_schematics_entity_field(LDKEditorContext *editor,
    char *buffer, LDKUIId id, LDKUIRect *rect, bool readonly)
{
  LDKUIContext *ui = &editor->ui;
  const char *label = buffer[0] ? buffer : "Connect Entity variable";
  bool clear = false;
  bool clicked = s_editor_schematics_reference_button(editor, id, label, rect,
      readonly, buffer[0] != 0, &clear);
  if (clear)
  {
    buffer[0] = 0;
    return true;
  }
  /* Existing explicit name literals are readable but no longer authored by dropping a scene entity. */
  if (clicked && buffer[0])
  {
    LDKEntity legacy = ldk_script_entity_reference_resolve(buffer);
    if (ldk_ecs_entity_is_alive(legacy)) ldki_editor_entity_select(editor, legacy);
  }
  if (readonly || !ui->mouse || !ui->current_window ||
      ui->hovered_window_id != ui->current_window->id) return false;
  LDKPoint point = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
  if (buffer[0] && ldk_os_mouse_button_down((LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_RIGHT) &&
      ldk_rectf_contains(rect, (float)point.x, (float)point.y) &&
      ldk_rectf_contains(&ui->clip_rect, (float)point.x, (float)point.y))
  { buffer[0] = 0; return true; }
  return false;
}

static bool s_editor_schematics_layer_pin(LDKEditorSchematics *graph,
    char *buffer, u32 capacity, LDKUIId id, LDKUIRect rect, bool readonly)
{
  LDKUIContext *ui = &graph->editor->ui;
  LDKFunctionValue value;
  bool valid = ldk_script_literal_parse(LDK_FIELD_U32, buffer, &value) &&
      value.uint32 <= UINT16_MAX;
  u16 mask = valid ? (u16)value.uint32 : 0;
  char bits[16];
  snprintf(bits, sizeof(bits), "0x%04X", (unsigned)mask);
  const char *label = !valid ? "Invalid Mask" : mask == LDK_LAYER_MASK_ALL ?
      "All Layers" : mask ? bits : "None";
  bool clicked = ldk_ui_widget_button(ui, id, label, rect);
  LDKUIId popup = id ^ 0x4C415952u;
  if (!popup) popup = 1u;
  if (readonly) { ldk_ui_close_popup(ui, popup); return false; }
  if (clicked)
  {
    graph->layer_draft = mask;
    ldk_ui_open_popup_at(ui, popup, (LDKUIPoint){rect.x, rect.y + rect.h});
  }
  if (!ldk_ui_begin_popup(ui, popup)) return false;
  bool open = true;
  bool changed = ldki_editor_layer_mask_selector(graph->editor,
      &graph->layer_draft, &open) && (!valid || graph->layer_draft != mask);
  if (changed) snprintf(buffer, capacity, "%u", (unsigned)graph->layer_draft);
  if (!open) ldk_ui_close_current_popup(ui);
  ldk_ui_end_popup(ui);
  ui->last_rect = ui->last_bounding_rect = rect;
  ui->last_id = id;
  return changed;
}

static bool s_editor_schematics_asset_pin(LDKEditorContext *editor, LDKTypeRef type,
    char *buffer, u32 capacity, LDKUIId id, LDKUIRect rect, bool readonly)
{
  LDKUIContext *ui = &editor->ui;
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath path = {0};
  const char *label = !buffer[0] ? "Select asset" :
      source && ldk_asset_source_reference_resolve(source, buffer, &path) ? path.buf : "Missing asset";
  bool clear = false;
  bool clicked = s_editor_schematics_reference_button(editor, id, label, &rect,
      readonly, buffer[0] != 0, &clear);
  LDKUIId popup = id ^ 0x41535354u;
  if (!popup) popup = 1u;
  if (readonly) { ldk_ui_close_popup(ui, popup); return false; }
  if (clear)
  {
    ldk_ui_close_popup(ui, popup);
    buffer[0] = 0;
    return true;
  }
  XSmallstr payload;
  u32 payload_type;
  if (s_editor_schematics_drop(ui, rect, &payload_type, &payload) &&
      (payload_type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_FILE_PATH ||
       payload_type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_ASSET_PATH))
    return ldki_editor_asset_reference_assign(editor, type, buffer, capacity, &payload);
  if (clicked) ldk_ui_open_popup_at(ui, popup, (LDKUIPoint){rect.x, rect.y + rect.h});
  if (!ldk_ui_begin_popup(ui, popup)) return false;
  ldk_ui_set_next_width(ui, ldk_ui_px(330.0f));
  bool changed = ldki_editor_asset_reference_field(editor, type, buffer, capacity, false);
  if (changed) ldk_ui_close_current_popup(ui);
  ldk_ui_end_popup(ui);
  ui->last_rect = ui->last_bounding_rect = rect;
  ui->last_id = id;
  return changed;
}

static bool s_editor_schematics_scene_pin(LDKUIContext *ui, LDKUIId id,
    LDKUIRect rect, char *buffer, u32 capacity)
{
  LDKSceneManager *manager = ldk_module_get(LDK_MODULE_SCENE_MANAGER);
  u32 count = ldk_scene_manager_count(manager);
  if (!count || count == UINT32_MAX)
    return (ldk_ui_widget_input_box(ui, id, buffer, capacity, rect) & LDK_UI_INPUT_BOX_CHANGED) != 0;
  const char **labels = x_arena_alloc(ui->frame_arena, ((size_t)count + 1u) * sizeof(*labels));
  if (!labels)
    return (ldk_ui_widget_input_box(ui, id, buffer, capacity, rect) & LDK_UI_INPUT_BOX_CHANGED) != 0;
  u32 selected = count;
  labels[count] = buffer[0] ? buffer : "Select scene";
  for (u32 i = 0; i < count; ++i)
  {
    const LDKScene *scene = ldk_scene_manager_at(manager, i);
    labels[i] = scene->path.buf;
    if (!strcmp(buffer, scene->path.buf)) selected = i;
  }
  u32 next = ldk_ui_widget_combo_box(ui, id, labels, count + 1u, selected, rect);
  if (next == selected || next >= count || strlen(labels[next]) >= capacity) return false;
  memcpy(buffer, labels[next], strlen(labels[next]) + 1u);
  return true;
}

static void s_editor_schematics_pin_widget(LDKUIContext *ui, LDKUIId id,
    LDKUIGraphPinRef ref, LDKUIRect rect, void *user)
{
  LDKEditorSchematics *graph = user;
  u32 i = s_editor_schematics_index(graph, ref.node);
  LDKTypeRef type;
  if (i >= graph->node_count || !s_editor_schematics_pin_type(graph, ref, false, &type)) return;
  LDKScriptNode *node = &graph->definitions[i];
  u32 root = ldk_script_pin_root(ref.pin);
  u32 p = ldk_script_node_input_index(node, ref.pin);
  if (p >= LDK_FUNCTION_PARAMETER_CAPACITY) return;
  if (ref.pin != root)
  {
    LDKTypeRef root_type;
    LDKFunctionValue value, member;
    char literal[LDK_SCRIPT_LITERAL_CAPACITY];
    if (!ldk_script_node_pin_type(node, root, false, &root_type) ||
        !ldk_script_literal_parse(root_type, node->literals[p], &value) ||
        !ldk_script_pin_value_get(&value, ref.pin, &member) ||
        !ldk_script_literal_format(&member, literal, sizeof(literal))) return;
    LDKEditorSchematicsValueControl control = {.graph = graph, .ui = ui,
        .owner = ref.node, .pin = ref.pin, .type = type, .id = id, .rect = rect};
    if (s_editor_schematics_value_edit(&control, literal, sizeof(literal)) &&
        ldk_script_literal_parse(type, literal, &member) &&
        ldk_script_pin_value_set(&value, ref.pin, &member) &&
        ldk_script_literal_format(&value, node->literals[p], sizeof(node->literals[p])))
      graph->dirty = true;
    return;
  }
  const char *fallback = ldk_script_literal_default(type);
  if (!fallback && type != LDK_FIELD_ENTITY && !ldk_script_type_is_asset(type)) return;
  const LDKFunctionMeta *meta = ldk_script_node_function(node);
  char *buffer = node->literals[p];
  u32 capacity = sizeof(node->literals[p]);
  bool readonly = graph->readonly || graph->view.interaction != LDK_UI_GRAPH_IDLE;
  if (type == LDK_FIELD_U32 && ldk_script_function_input_default(meta, p) &&
      !strcmp(meta->parameters[p].name, "layer_mask"))
  {
    if (s_editor_schematics_layer_pin(graph, buffer, capacity, id, rect, readonly))
      graph->dirty = true;
    return;
  }
  if (type == LDK_FIELD_ENTITY)
  {
    if (s_editor_schematics_entity_field(graph->editor, buffer, id, &rect, readonly))
      graph->dirty = true;
    u32 payload_type;
    XSmallstr payload;
    LDKEntity entity = x_handle_null();
    if (!readonly && s_editor_schematics_drop(ui, rect, &payload_type, &payload) &&
        payload_type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_ENTITY &&
        s_editor_schematics_entity_payload(&payload, &entity))
    {
      graph->entity_drop_target = ref;
      graph->entity_drop_value = entity;
      graph->entity_drop_pending = true;
    }
    return;
  }
  if (ldk_script_type_is_asset(type))
  {
    if (s_editor_schematics_asset_pin(graph->editor, type, buffer, capacity, id, rect, readonly)) graph->dirty = true;
    return;
  }
  if (type == LDK_FIELD_STRING && meta && p == 0u &&
      (!strcmp(meta->name, "ldk_script_scene_load") || !strcmp(meta->name, "ldk_script_scene_find")))
  {
    if (s_editor_schematics_scene_pin(ui, id, rect, buffer, capacity)) graph->dirty = true;
    return;
  }
  const LDKEnumMeta *enum_meta = ldk_script_callable_input_enum(meta, p);
  if (enum_meta && enum_meta->count && enum_meta->count < UINT32_MAX)
  {
    const char **labels = x_arena_alloc(ui->frame_arena,
        ((size_t)enum_meta->count + 1u) * sizeof(*labels));
    if (labels)
    {
      u32 selected = enum_meta->count;
      labels[selected] = "Select enum value";
      for (u32 e = 0; e < enum_meta->count; ++e)
      {
        labels[e] = enum_meta->options[e].label ? enum_meta->options[e].label : enum_meta->options[e].name;
        if (!strcmp(buffer, enum_meta->options[e].name)) selected = e;
      }
      u32 next = ldk_ui_widget_combo_box(ui, id, labels, enum_meta->count + 1u, selected, rect);
      if (next != selected && next < enum_meta->count && strlen(enum_meta->options[next].name) < capacity)
      {
        snprintf(buffer, capacity, "%s", enum_meta->options[next].name);
        graph->dirty = true;
      }
      return;
    }
  }
  LDKEditorSchematicsValueControl control = {.graph = graph, .ui = ui,
      .owner = ref.node, .pin = ref.pin, .type = type, .id = id, .rect = rect};
  if (s_editor_schematics_value_edit(&control, buffer, capacity)) graph->dirty = true;
}

static bool s_editor_schematics_pin_has_links(const LDKEditorSchematics *graph,
    LDKUIGraphPinRef ref, bool output)
{
  /* Match the pin or any descendant, never a sibling. */
  u32 mask = ref.pin >> 8u ? 0xFFFu : 0xFFu;
  if (ref.pin >> 12u) mask = 0xFFFFu;
  for (u32 i = 0; i < graph->link_count; ++i)
  {
    LDKUIGraphPinRef endpoint = output ? graph->links[i].from : graph->links[i].to;
    if (endpoint.node == ref.node && (endpoint.pin & mask) == ref.pin) return true;
  }
  return false;
}

static void s_editor_schematics_pin_popup(LDKEditorSchematics *graph, LDKUIContext *ui,
    LDKUIGraphResult result, bool readonly)
{
  if (readonly) ldk_ui_close_popup(ui, S_SCHEMATICS_PIN_POPUP_ID);
  if (!readonly && result.context_pin.node)
  {
    LDKTypeRef type;
    if (s_editor_schematics_pin_type(graph, result.context_pin, result.context_output, &type) &&
        ldk_script_type_member_count(type))
    {
      graph->pin_menu = result.context_pin;
      graph->pin_menu_output = result.context_output;
      LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
      ldk_ui_open_popup_at(ui, S_SCHEMATICS_PIN_POPUP_ID,
          (LDKUIPoint){(float)cursor.x, (float)cursor.y});
    }
  }
  if (!ldk_ui_begin_popup(ui, S_SCHEMATICS_PIN_POPUP_ID)) return;
  LDKUIGraphPinRef ref = graph->pin_menu;
  u32 i = s_editor_schematics_index(graph, ref.node);
  LDKTypeRef type;
  u32 declaration = 0;
  if (i < graph->node_count && !readonly &&
      s_editor_schematics_pin_type(graph, ref, graph->pin_menu_output, &type) &&
      ldk_script_node_pin_visible(&graph->definitions[i], ref.pin, graph->pin_menu_output) &&
      ldk_script_type_member_count(type))
  {
    LDKScriptNode *node = &graph->definitions[i];
    bool expanded = ldk_script_node_pin_expanded(node, ref.pin);
    bool connected = s_editor_schematics_pin_has_links(graph, ref, graph->pin_menu_output);
    ldk_ui_begin_disabled(ui, connected);
    if (ldk_ui_button(ui, expanded ? "Recombine Pin" : "Split Pin") && !connected &&
        ldk_script_node_pin_expand(node, ref.pin, graph->pin_menu_output, !expanded))
    {
      graph->dirty = true;
      graph->value_input.id = 0;
      ldk_ui_close_current_popup(ui);
    }
    ldk_ui_end_disabled(ui);
    if (connected) ldk_ui_label(ui, "Disconnect pins first.");
    if (node->kind == LDK_SCRIPT_NODE_LOCAL_CALL &&
        s_editor_schematics_local_find(graph, node->callee_id) &&
        ldk_ui_button(ui, "Go to declaration"))
    {
      declaration = node->callee_id;
      ldk_ui_close_current_popup(ui);
    }
  }
  else ldk_ui_close_current_popup(ui);
  ldk_ui_end_popup(ui);
  if (declaration) s_editor_schematics_go_to_declaration(graph, declaration);
}

static bool s_editor_schematics_selection_to_function(
    LDKEditorSchematics *graph);

static void s_editor_schematics_function_node_popup(LDKEditorSchematics *graph,
    LDKUIContext *ui, LDKUIGraphResult result)
{
  LDKTypeRef type;
  bool pin_menu = result.context_pin.node && !graph->readonly &&
      s_editor_schematics_pin_type(graph, result.context_pin,
          result.context_output, &type) && ldk_script_type_member_count(type);
  if ((result.context_node || result.context_group) && !pin_menu)
  {
    u32 i = s_editor_schematics_index(graph, result.context_node);
    graph->function_menu_id = 0;
    graph->function_extract_node = result.context_node;
    graph->function_extract_group = result.context_group;
    graph->function_extract_selection = false;
    if (i < graph->node_count)
    {
      if (graph->definitions[i].kind == LDK_SCRIPT_NODE_LOCAL_CALL)
        graph->function_menu_id = graph->definitions[i].callee_id;
      graph->function_extract_selection = graph->view.box_selection &&
          graph->nodes[i].selected;
    }
    if (!graph->readonly || graph->function_menu_id)
    {
      LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
      ldk_ui_close_all_popups(ui);
      ldk_ui_open_popup_at(ui, S_SCHEMATICS_FUNCTION_NODE_POPUP_ID,
          (LDKUIPoint){(float)cursor.x, (float)cursor.y});
    }
  }
  if (!ldk_ui_begin_popup(ui, S_SCHEMATICS_FUNCTION_NODE_POPUP_ID)) return;
  u32 target = 0;
  bool extract = false;
  if (s_editor_schematics_local_find(graph, graph->function_menu_id))
    if (ldk_ui_button_flat(ui, "Go to declaration"))
      target = graph->function_menu_id;
  if (!graph->readonly)
    extract = ldk_ui_button_flat(ui, "To function");
  if (target || extract || (graph->readonly && !graph->function_menu_id))
    ldk_ui_close_current_popup(ui);
  ldk_ui_end_popup(ui);
  if (target) s_editor_schematics_go_to_declaration(graph, target);
  if (extract) s_editor_schematics_selection_to_function(graph);
}

static void s_editor_schematics_link_remove(LDKEditorSchematics *graph, u32 i)
{
  graph->dirty = true;
  --graph->link_count;
  memmove(&graph->links[i], &graph->links[i + 1],
      (graph->link_count - i) * sizeof(graph->links[0]));
}

static bool s_editor_schematics_has_selection(const LDKEditorSchematics *graph)
{
  if (!graph->view.box_selection) return graph->view.selected_node != 0;
  for (u32 i = 0; i < graph->node_count; ++i)
    if (graph->nodes[i].selected) return true;
  return false;
}

static void s_editor_schematics_groups_prune(LDKEditorSchematics *graph)
{
  for (u32 g = graph->group_count; g > 0; --g)
  {
    u32 index = g - 1u;
    u32 id = graph->groups[index].id;
    bool used = false;
    for (u32 i = 0; i < graph->node_count; ++i)
      if (graph->nodes[i].group_id == id) { used = true; break; }
    if (used) continue;
    if (graph->view.selected_group == id) graph->view.selected_group = 0;
    --graph->group_count;
    memmove(&graph->groups[index], &graph->groups[index+1u],
        (size_t)(graph->group_count-index) * sizeof(*graph->groups));
    graph->dirty = true;
  }
}

static bool s_editor_schematics_extract_contains(
    const LDKEditorSchematics *graph, u32 index)
{
  if (graph->definitions[index].function_id != graph->active_function)
    return false;
  if (graph->function_extract_group)
    return graph->nodes[index].group_id == graph->function_extract_group;
  return graph->function_extract_selection ? graph->nodes[index].selected :
      graph->nodes[index].id == graph->function_extract_node;
}

/* Move existing nodes to a new graph. Crossing links are intentionally
 * disconnected; the user defines the function signature and execution flow. */
static bool s_editor_schematics_selection_to_function(
    LDKEditorSchematics *graph)
{
  u32 count = 0;
  LDKUIPoint min = {0}, max = {0};
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    if (!s_editor_schematics_extract_contains(graph, i)) continue;
    const LDKScriptNode *node = &graph->definitions[i];
    if (node->kind == LDK_SCRIPT_NODE_SCENE_START ||
        node->kind == LDK_SCRIPT_NODE_ON_EVENT ||
        node->kind == LDK_SCRIPT_NODE_LOCAL_ENTRY ||
        node->kind == LDK_SCRIPT_NODE_LOCAL_RETURN)
    {
      ldki_editor_log_warning(graph->editor,
          "Event handlers, Function Entry and Return cannot be moved.");
      return false;
    }
    if (node->kind == LDK_SCRIPT_NODE_VARIABLE_GET ||
        node->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
    {
      for (u32 v = 0; v < graph->variable_count; ++v)
        if (graph->variables[v].id == node->variable_id &&
            graph->variables[v].function_id)
        {
          ldki_editor_log_warning(graph->editor,
              "Nodes referencing function-local variables cannot be moved.");
          return false;
        }
    }
    LDKUIPoint pos = graph->nodes[i].position;
    if (!count) min = max = pos;
    min.x = fminf(min.x, pos.x);
    min.y = fminf(min.y, pos.y);
    max.x = fmaxf(max.x, pos.x + graph->nodes[i].width);
    ++count;
  }
  if (!count || graph->next_id >= UINT32_MAX - 5u ||
      graph->node_count > UINT32_MAX - 3u ||
      graph->link_count == UINT32_MAX ||
      graph->function_count == UINT32_MAX ||
      !s_editor_schematics_reserve_functions(graph, graph->function_count + 1u) ||
      !s_editor_schematics_reserve_nodes(graph, graph->node_count + 3u) ||
      !s_editor_schematics_reserve_links(graph, graph->link_count + 1u))
    return false;

  u32 old_scope = graph->active_function;
  u32 old_count = graph->node_count;
  LDKScriptFunction *f = &graph->functions[graph->function_count++];
  *f = (LDKScriptFunction){.id = ++graph->next_id};
  for (u32 n = f->id;; ++n)
  {
    snprintf(f->name, sizeof(f->name), "Function%u", n);
    bool unique = true;
    for (u32 j = 0; j + 1u < graph->function_count; ++j)
      if (!strcmp(graph->functions[j].name, f->name)) unique = false;
    if (unique) break;
  }

  /* Disconnect links crossing the extraction boundary before changing scope. */
  for (u32 i = graph->link_count; i > 0; --i)
  {
    LDKUIGraphLink *link = &graph->links[i - 1u];
    u32 a = s_editor_schematics_index(graph, link->from.node);
    u32 b = s_editor_schematics_index(graph, link->to.node);
    bool from = a < old_count && s_editor_schematics_extract_contains(graph, a);
    bool to = b < old_count && s_editor_schematics_extract_contains(graph, b);
    if (from != to) s_editor_schematics_link_remove(graph, i - 1u);
  }
  for (u32 i = 0; i < old_count; ++i)
  {
    if (!s_editor_schematics_extract_contains(graph, i)) continue;
    graph->definitions[i].function_id = f->id;
    graph->nodes[i].group_id = 0;
  }
  s_editor_schematics_groups_prune(graph);

  /* All storage and IDs were reserved before mutating the graph. */
  graph->active_function = f->id;
  s_editor_schematics_add(graph, LDK_SCRIPT_NODE_LOCAL_ENTRY,
      (LDKUIPoint){min.x - 400.0f, min.y});
  s_editor_schematics_add(graph, LDK_SCRIPT_NODE_LOCAL_RETURN,
      (LDKUIPoint){max.x + 80.0f, min.y});
  ldk_script_local_node_configure(&graph->definitions[old_count], f);
  ldk_script_local_node_configure(&graph->definitions[old_count + 1u], f);
  s_editor_schematics_append_link(graph,
      (LDKUIGraphPinRef){graph->nodes[old_count].id, LDK_SCRIPT_PIN_EXEC_OUT},
      (LDKUIGraphPinRef){graph->nodes[old_count + 1u].id, LDK_SCRIPT_PIN_EXEC_IN});

  graph->active_function = old_scope;
  s_editor_schematics_add(graph, LDK_SCRIPT_NODE_LOCAL_CALL, min);
  LDKScriptNode *call = &graph->definitions[old_count + 2u];
  call->callee_id = f->id;
  ldk_script_local_node_configure(call, f);
  graph->dirty = true;
  s_editor_schematics_scope_set(graph, f->id);
  return true;
}

static bool s_editor_schematics_group_selection(LDKEditorSchematics *graph)
{
  if (!graph->view.box_selection) return false;
  u32 count = 0;
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    if (!graph->nodes[i].selected) continue;
    if (graph->nodes[i].group_id) return false; /* No nested/overlapping membership. */
    ++count;
  }
  if (!count || graph->next_id >= UINT32_MAX-1u ||
      !s_editor_schematics_reserve_groups(graph, graph->group_count+1u)) return false;
  LDKScriptGroup *group = &graph->groups[graph->group_count++];
  *group = (LDKScriptGroup){.id = ++graph->next_id};
  snprintf(group->title, sizeof(group->title), "Group %u", group->id);
  for (u32 i = 0; i < graph->node_count; ++i)
    if (graph->nodes[i].selected) graph->nodes[i].group_id = group->id;
  graph->view.selected_group = group->id;
  graph->dirty = true;
  return true;
}

static void s_editor_schematics_delete(LDKEditorSchematics *graph)
{
  bool removed = false;
  for (u32 n = graph->node_count; n > 0; --n)
  {
    u32 index = n - 1u;
    u32 node_id = graph->nodes[index].id;
    bool selected = graph->view.box_selection ? graph->nodes[index].selected :
        graph->view.selected_node == node_id;
    if (!selected || graph->definitions[index].kind == LDK_SCRIPT_NODE_LOCAL_ENTRY ||
        graph->definitions[index].kind == LDK_SCRIPT_NODE_LOCAL_RETURN) continue;
    for (u32 i = graph->link_count; i > 0; --i)
    {
      LDKUIGraphLink *link = &graph->links[i - 1u];
      if (link->from.node == node_id || link->to.node == node_id)
        s_editor_schematics_link_remove(graph, i - 1u);
    }
    graph->dirty = true;
    removed = true;
    --graph->node_count;
    memmove(&graph->nodes[index], &graph->nodes[index + 1],
        (graph->node_count - index) * sizeof(graph->nodes[0]));
    memmove(&graph->definitions[index], &graph->definitions[index + 1],
        (graph->node_count - index) * sizeof(graph->definitions[0]));
    memmove(&graph->values[index], &graph->values[index + 1],
        (graph->node_count - index) * sizeof(graph->values[0]));
  }
  if (!removed && graph->view.selected_link)
  {
    for (u32 i = 0; i < graph->link_count; ++i)
    {
      if (graph->links[i].id == graph->view.selected_link)
      {
        s_editor_schematics_link_remove(graph, i);
        break;
      }
    }
  }
  graph->view.box_selection = false;
  graph->view.selected_node = 0;
  graph->view.selected_link = 0;
  graph->view.selected_group = 0;
  s_editor_schematics_groups_prune(graph);
}

static bool s_editor_schematics_spawn(LDKEditorSchematics *graph,
    LDKScriptNodeKind kind)
{
  float z = graph->view.zoom > 0.0f ? graph->view.zoom : 1.0f;
  float offset = (float)(graph->node_count % 8) * 18.0f;
  return s_editor_schematics_add(graph, kind,
      (LDKUIPoint){(40.0f + offset - graph->view.pan.x) / z,
          (40.0f + offset - graph->view.pan.y) / z});
}

static void s_editor_schematics_function_defaults(LDKScriptNode *node,
    const LDKFunctionMeta *meta)
{
  if (!meta) return;
  for (u32 p = 0; p < meta->parameter_count; ++p)
  {
    const char *value = ldk_script_function_input_default(meta, p);
    if (value && !node->literals[p][0])
      snprintf(node->literals[p], sizeof(node->literals[p]), "%s", value);
  }
}

static void s_editor_schematics_spawn_function(LDKEditorSchematics *graph,
    const LDKFunctionMeta *meta)
{
  if (!s_editor_schematics_spawn(graph, LDK_SCRIPT_NODE_FUNCTION)) return;
  LDKScriptNode *definition = &graph->definitions[graph->node_count - 1u];
  snprintf(definition->function, sizeof(definition->function), "%s", meta->name);
  definition->signature = meta->signature;
  s_editor_schematics_function_defaults(definition, meta);
}

/* The UI owns presentation only; the serialized graph is independent of UI. */
static XFSPath s_project_root;

static void s_editor_schematics_project_sync(LDKEditorContext *editor)
{
  if (!editor->project.loaded ||
      x_fs_path_compare(&s_project_root, &editor->project.run_root_path) != 0)
  {
    s_editor_schematics_clear(&s_schematics);
    s_editor_schematics_inspected_clear();
    s_schematics_window_ready = false;
    s_project_root = editor->project.loaded ? editor->project.run_root_path : (XFSPath){0};
  }
  if (editor->project.loaded && !s_schematics.initialized) s_editor_schematics_reset(&s_schematics);
}

static bool s_editor_schematics_discard(LDKEditorContext *editor)
{
  return !s_schematics.dirty || ldk_os_dialog_show_yes_no(editor->window,
      "Unsaved script", "Discard unsaved script changes?");
}

static bool s_editor_schematics_export(const LDKEditorSchematics *graph, LDKScript *script)
{
  if (!ldk_script_reserve(script, graph->node_count, graph->link_count, graph->variable_count) ||
      !ldk_script_reserve_groups(script, graph->group_count) ||
      !ldk_script_reserve_functions(script, graph->function_count))
    return false;
  script->node_count = graph->node_count;
  script->link_count = graph->link_count;
  script->variable_count = graph->variable_count;
  script->group_count = graph->group_count;
  script->function_count = graph->function_count;
  if (graph->function_count)
    memcpy(script->functions, graph->functions, (size_t)graph->function_count * sizeof(*script->functions));
  script->editor_next_id = graph->next_id;
  if (graph->group_count)
    memcpy(script->groups, graph->groups, (size_t)graph->group_count * sizeof(*script->groups));
  if (graph->variable_count)
    memcpy(script->variables, graph->variables, (size_t)graph->variable_count * sizeof(graph->variables[0]));
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    const LDKUIGraphNode *n = &graph->nodes[i];
    LDKScriptNode *out = &script->nodes[i];
    *out = graph->definitions[i];
    out->id = n->id;
    out->x = n->position.x;
    out->y = n->position.y;
    out->editor_group = n->group_id;
    if (out->kind == LDK_SCRIPT_NODE_FLOAT)
    {
      char *end;
      out->value = strtof(graph->values[i], &end);
      if (end == graph->values[i] || *end || !isfinite(out->value)) return false;
    }
    else if (out->kind == LDK_SCRIPT_NODE_STRING)
      snprintf(out->string, sizeof(out->string), "%s", graph->values[i]);
  }
  for (u32 i = 0; i < graph->link_count; ++i)
  {
    const LDKUIGraphLink *l = &graph->links[i];
    script->links[i] = (LDKScriptLink){l->id, l->from.node, l->from.pin, l->to.node, l->to.pin};
  }
  return true;
}

/* A dirty attached graph cannot be executed as compiled C. */
bool ldki_editor_schematics_prepare_play(LDKEditorContext *editor)
{
  s_editor_schematics_project_sync(editor);
  if (!s_schematics.dirty || !s_schematics.path.length) return true;

  const LDKSceneProperties *properties = ldk_scene_properties_get();
  const LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath path = {0};
  bool attached = false;
  if (properties && source)
    for (u32 i = 0; i < properties->script_count; ++i)
      if (ldk_asset_source_reference_resolve(source, properties->scripts[i].buf, &path) &&
          !strcmp(path.buf, s_schematics.path.buf)) { attached = true; break; }
  if (!attached) return true;

  ldki_editor_log_error(editor, "Save the modified script and rebuild the game before Play.");
  return false;
}

static bool s_editor_schematics_import(LDKEditorSchematics *graph,
    const LDKScript *script, LDKAssetPath path)
{
  LDKEditorSchematics *destination = graph;
  LDKEditorSchematics imported = {0};
  graph = &imported;
  if (!s_editor_schematics_reserve_nodes(graph, script->node_count) ||
      !s_editor_schematics_reserve_links(graph, script->link_count) ||
      !s_editor_schematics_reserve_variables(graph, script->variable_count) ||
      !s_editor_schematics_reserve_groups(graph, script->group_count) ||
      !s_editor_schematics_reserve_functions(graph, script->function_count))
  {
    s_editor_schematics_clear(graph);
    return false;
  }
  graph->initialized = true;
  graph->view.zoom = 1.0f;
  graph->path = path;
  u32 max_id = 0;
  graph->function_count = script->function_count;
  if (script->function_count)
    memcpy(graph->functions, script->functions, (size_t)script->function_count * sizeof(*graph->functions));
  for (u32 i = 0; i < graph->function_count; ++i)
    if (graph->functions[i].id > max_id) max_id = graph->functions[i].id;
  graph->group_count = script->group_count;
  if (script->group_count)
    memcpy(graph->groups, script->groups, (size_t)script->group_count * sizeof(*graph->groups));
  for (u32 i = 0; i < graph->group_count; ++i)
    if (graph->groups[i].id > max_id) max_id = graph->groups[i].id;
  graph->variable_count = script->variable_count;
  if (script->variable_count)
    memcpy(graph->variables, script->variables, (size_t)script->variable_count * sizeof(script->variables[0]));
  for (u32 i = 0; i < graph->variable_count; ++i)
    if (graph->variables[i].id > max_id) max_id = graph->variables[i].id;
  for (u32 i = 0; i < script->node_count; ++i)
  {
    const LDKScriptNode *n = &script->nodes[i];
    if (!s_editor_schematics_add(graph, n->kind, (LDKUIPoint){n->x, n->y}))
    {
      s_editor_schematics_clear(graph);
      return false;
    }
    graph->nodes[i].id = n->id;
    graph->nodes[i].group_id = n->editor_group;
    graph->definitions[i] = *n;
    if (n->kind == LDK_SCRIPT_NODE_FUNCTION)
      s_editor_schematics_function_defaults(&graph->definitions[i], ldk_script_node_function(n));
    if (n->id > max_id) max_id = n->id;
    if (n->kind == LDK_SCRIPT_NODE_FLOAT)
      snprintf(graph->values[i], sizeof(graph->values[i]), "%.9g", (double)n->value);
    else if (n->kind == LDK_SCRIPT_NODE_STRING)
      snprintf(graph->values[i], sizeof(graph->values[i]), "%s", n->string);
  }
  for (u32 i = 0; i < script->link_count; ++i)
  {
    const LDKScriptLink *l = &script->links[i];
    graph->links[graph->link_count++] = (LDKUIGraphLink){l->id,
        {l->from_node, l->from_pin}, {l->to_node, l->to_pin},
        s_editor_schematics_link_color(graph, (LDKUIGraphPinRef){l->from_node, l->from_pin})};
    if (l->id > max_id) max_id = l->id;
  }
  graph->next_id = script->editor_next_id > max_id ? script->editor_next_id : max_id;
  graph->view.selected_node = 0;
  graph->view.fit_requested = true;
  graph->dirty = false;
  s_editor_schematics_clear(destination);
  *destination = imported;
  return true;
}

static bool s_editor_schematics_extension(const char *path)
{
  size_t len = strlen(path);
  return len >= 7 && x_slice_eq_ci(x_slice(path + len - 7), x_slice(".script"));
}

static bool s_editor_schematics_path(LDKEditorContext *editor, const XFSPath *path,
    LDKAssetPath *out)
{
  if (!s_editor_schematics_extension(path->buf))
  {
    ldki_editor_log_error(editor, "Script files must have the .script extension.");
    return false;
  }
  return ldki_editor_asset_path_validate(editor, path, "Script",
      "Choose a .script inside the project runtree.", out);
}

static bool s_editor_schematics_open(LDKEditorContext *editor, const char *reference,
    bool reuse_current)
{
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath path = {0};
  LDKScript script = {0};
  LDKScriptResult result = {0};
  s_editor_schematics_project_sync(editor);
  if (!source || !ldk_asset_source_reference_resolve(source, reference, &path) ||
      !s_editor_schematics_extension(path.buf))
  {
    ldki_editor_log_error(editor, "Cannot resolve script asset.");
    return false;
  }
  /* Selecting the current script must preserve its unsaved changes. */
  if (reuse_current && s_schematics.path.length && strcmp(s_schematics.path.buf, path.buf) == 0)
    return true;
  if (!s_editor_schematics_discard(editor)) return false;
  if (!ldk_script_load(path.buf, &script, &result))
  {
    ldki_editor_log_error(editor, result.error);
    return false;
  }
  bool ok = s_editor_schematics_import(&s_schematics, &script, path);
  ldk_script_clear(&script);
  if (!ok) ldki_editor_log_error(editor, "Cannot allocate Schematics storage.");
  return ok;
}

static bool s_editor_schematics_choose(LDKEditorContext *editor, LDKAssetPath *path)
{
  XFSPath file = {0};
  return ldk_os_dialog_show_open_file(editor->window, "Open Script",
      "Scripts\0*.script\0\0", &file) && s_editor_schematics_path(editor, &file, path);
}

static bool s_editor_schematics_save(LDKEditorContext *editor, bool save_as)
{
  LDKAssetPath path = s_schematics.path;
  XFSPath file = {0};
  LDKScript script = {0};
  LDKScriptResult result = {0};
  if (save_as || !path.length)
  {
    if (!ldk_os_dialog_show_save_file_at(editor->window, "Save Script",
            "Scripts\0*.script\0\0", editor->project.run_root_path.buf, &file)) return false;
    if (!s_editor_schematics_extension(file.buf) &&
        !x_fs_path_change_extension(&file, ".script")) return false;
    if (!s_editor_schematics_path(editor, &file, &path)) return false;
  }
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetSourceFile existing;
  if (source && ldk_asset_source_find(source, path.buf, &existing) &&
      existing.origin == LDK_ASSET_SOURCE_ORIGIN_PACKAGE)
  {
    ldki_editor_log_error(editor, "Cannot overwrite a packaged script. Save As another path.");
    return false;
  }
  if (!s_editor_schematics_export(&s_schematics, &script))
  {
    ldk_script_clear(&script);
    ldki_editor_log_error(editor, "Cannot export graph (invalid literal or allocation failure).");
    return false;
  }
  bool ok = x_fs_path(&file, editor->project.run_root_path.buf, path.buf) &&
      ldk_script_save_file(file.buf, &script, &result);
  ldk_script_clear(&script);
  if (!ok)
  {
    ldki_editor_log_error(editor, result.error[0] ? result.error : "Invalid script path.");
    return false;
  }
  s_schematics.path = path;
  s_schematics.dirty = false;
  s_editor_schematics_inspected_clear();
  ldki_editor_log_info(editor, "Script saved.");
  return true;
}

static u32 s_editor_schematics_scene_script_index(const char *reference)
{
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  const LDKSceneProperties *properties = ldk_scene_properties_get();
  LDKAssetPath path = {0};
  if (!reference || !*reference || !source ||
      !ldk_asset_source_reference_resolve(source, reference, &path)) return UINT32_MAX;
  for (u32 i = 0; i < properties->script_count; ++i)
  {
    LDKAssetPath existing = {0};
    if (ldk_asset_source_reference_resolve(source, properties->scripts[i].buf, &existing) &&
        !strcmp(path.buf, existing.buf)) return i;
  }
  return UINT32_MAX;
}

static bool s_editor_schematics_scene_can_edit(const LDKEditorContext *editor)
{
  return editor && editor->project.loaded &&
         editor->editor_state == LDK_EDITOR_STATE_STOPED &&
         editor->current_scene_path.length != 0;
}

static bool s_editor_schematics_attach(LDKEditorContext *editor, LDKAssetPath path)
{
  if (!s_editor_schematics_scene_can_edit(editor))
  {
    return false;
  }

  LDKSceneProperties properties = *ldk_scene_properties_get();
  if (properties.script_count >= LDK_SCENE_SCRIPT_CAPACITY) return false;
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  for (u32 i = 0; i < properties.script_count; ++i)
  {
    LDKAssetPath existing = properties.scripts[i];
    if (source) ldk_asset_source_reference_resolve(source, properties.scripts[i].buf, &existing);
    if (!strcmp(path.buf, existing.buf))
    {
      ldki_editor_log_warning(editor, "Script is already attached to this scene.");
      return false;
    }
  }
  properties.scripts[properties.script_count++] = path;
  if (!ldk_scene_properties_set(&properties))
  {
    ldki_editor_log_error(editor, "Failed to update scene script association.");
    return false;
  }

  ldki_editor_scene_dirty_set(editor, true);
  return true;
}

bool ldki_editor_schematics_scene_attach(LDKEditorContext *editor)
{
  LDKAssetPath path = {0};
  LDKScript script = {0};
  LDKScriptResult result = {0};

  if (!s_editor_schematics_scene_can_edit(editor) ||
      ldk_scene_properties_get()->script_count >= LDK_SCENE_SCRIPT_CAPACITY ||
      !s_editor_schematics_choose(editor, &path))
  {
    return false;
  }

  if (!ldk_script_load(path.buf, &script, &result))
  {
    ldki_editor_log_error(editor, result.error);
    return false;
  }

  ldk_script_clear(&script);
  return s_editor_schematics_attach(editor, path);
}

bool ldki_editor_schematics_scene_attach_drop(LDKEditorContext *editor, u32 type,
    const XSmallstr *payload)
{
  LDKAssetPath path = {0};
  if (!payload || !s_editor_schematics_scene_can_edit(editor)) return false;
  if (type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_FILE_PATH)
  {
    XFSPath file = {0};
    if (!s_editor_schematics_extension(payload->buf) || !x_fs_path_set(&file, payload->buf) ||
        !s_editor_schematics_path(editor, &file, &path)) return false;
  }
  else if (type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_ASSET_PATH)
  {
    LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
    if (!source || !ldk_asset_source_reference_resolve(source, payload->buf, &path) ||
        !s_editor_schematics_extension(path.buf)) return false;
  }
  else return false;
  LDKScript script = {0};
  LDKScriptResult result = {0};
  if (!ldk_script_load(path.buf, &script, &result))
  {
    ldki_editor_log_error(editor, result.error);
    return false;
  }
  ldk_script_clear(&script);
  return s_editor_schematics_attach(editor, path);
}

bool ldki_editor_schematics_scene_detach(LDKEditorContext *editor, u32 index)
{
  if (!s_editor_schematics_scene_can_edit(editor)) return false;
  const LDKSceneProperties *properties = ldk_scene_properties_get();
  if (index >= properties->script_count) return false;
  if (!strcmp(editor->selected_script.buf, properties->scripts[index].buf))
    editor->selected_script = (LDKAssetPath){0};
  if (!ldk_scene_script_remove(index)) return false;
  ldki_editor_scene_dirty_set(editor, true);
  return true;
}

bool ldki_editor_schematics_open(LDKEditorContext *editor, const char *reference)
{
  if (!editor || !editor->project.loaded || !reference || !reference[0] ||
      !s_editor_schematics_open(editor, reference, true))
  {
    return false;
  }

  /* An explicit asset selection takes precedence over the scene default. */
  if (!ldki_editor_window_show(LDK_EDITOR_WINDOW_SCHEMATICS))
    return false;
  s_schematics_window_ready = true;
  return true;
}

static void s_editor_schematics_window_prepare(LDKEditorContext *editor)
{
  if (s_schematics_window_ready)
    return;

  /* Do this once per opening, not on every draw or tab activation. A failed
   * load or a cancelled discard must not keep prompting every frame. */
  s_schematics_window_ready = true;
  const LDKSceneProperties *properties = ldk_scene_properties_get();
  if (properties && properties->script_count)
    s_editor_schematics_open(editor, properties->scripts[0].buf, true);
}

static float s_editor_schematics_remaining_height(const LDKUIContext *ui)
{
  const LDKUILayout *layout = ui->current_layout;
  return fmaxf(0.0f, layout->content_rect.y + layout->content_rect.h -
      layout->cursor.y);
}

static bool s_editor_schematics_variable_name_available(const LDKEditorSchematics *graph,
    const char *name)
{
  if (!name || !name[0] || strlen(name) >= LDK_SCRIPT_VARIABLE_NAME_CAPACITY)
    return false;
  for (u32 i = 0; i < graph->variable_count; ++i)
    if (graph->variables[i].function_id == graph->active_function &&
        !strcmp(graph->variables[i].name, name)) return false;
  return true;
}

static void s_editor_schematics_variable_default_name(const LDKEditorSchematics *graph,
    char *name, size_t capacity)
{
  for (u32 n = 1u;; ++n)
  {
    snprintf(name, capacity, "Variable%u", n);
    if (s_editor_schematics_variable_name_available(graph, name)) return;
  }
}

static bool s_editor_schematics_variable_add(LDKEditorSchematics *graph,
    LDKTypeRef type, const char *name)
{
  u32 scene_index = s_editor_schematics_scene_script_index(graph->path.buf);
  if (scene_index != UINT32_MAX)
  {
    const LDKSceneProperties *properties = ldk_scene_properties_get();
    for (u32 i = 0; i < properties->script_value_count; ++i)
      if (properties->script_values[i].script_index == scene_index &&
          properties->script_values[i].variable_id > graph->next_id)
        graph->next_id = properties->script_values[i].variable_id;
  }
  if (graph->variable_count == UINT32_MAX ||
      graph->next_id >= UINT32_MAX - 1u ||
      !s_editor_schematics_variable_name_available(graph, name)) return false;
  bool supported = false;
  for (u32 i = 0; i < ldk_script_variable_type_count(); ++i)
    if (ldk_script_variable_type_get(i) == type) supported = true;
  if (!supported) return false;
  if (!s_editor_schematics_reserve_variables(graph, graph->variable_count + 1u))
  {
    ldk_log_error("[Schematics] Cannot allocate variable storage.\n");
    return false;
  }
  LDKScriptVariable *v = &graph->variables[graph->variable_count];
  *v = (LDKScriptVariable){.id = ++graph->next_id, .type = type, .function_id = graph->active_function};
  snprintf(v->name, sizeof(v->name), "%s", name);
  const char *fallback = ldk_script_literal_default(type);
  snprintf(v->initial, sizeof(v->initial), "%s", fallback ? fallback : "");
  graph->variable_collapsed[graph->variable_count] = false;
  ++graph->variable_count;
  graph->dirty = true;
  return true;
}

static bool s_editor_schematics_entity_getter(LDKEditorContext *editor,
    LDKEditorSchematics *graph, LDKEntity entity, LDKUIPoint position,
    LDKUIGraphPinRef target)
{
  u32 index = s_editor_schematics_scene_script_index(graph->path.buf);
  if (index == UINT32_MAX || !s_editor_schematics_scene_can_edit(editor))
  {
    ldki_editor_log_warning(editor, "Attach the script to the scene before assigning entities.");
    return false;
  }
  if (!ldk_ecs_entity_is_alive(entity) || graph->next_id >= UINT32_MAX - 4u ||
      graph->node_count == UINT32_MAX || graph->link_count == UINT32_MAX ||
      !s_editor_schematics_reserve_nodes(graph, graph->node_count + 1u) ||
      (target.node && !s_editor_schematics_reserve_links(graph, graph->link_count + 1u))) return false;
  if (target.node)
  {
    LDKTypeRef type;
    if (!s_editor_schematics_pin_type(graph, target, false, &type) || type != LDK_FIELD_ENTITY)
      return false;
    for (u32 i = 0; i < graph->link_count; ++i)
      if (graph->links[i].to.node == target.node && graph->links[i].to.pin == target.pin) return false;
  }
  u32 variable_id = 0;
  for (u32 i = 0; i < graph->variable_count; ++i)
  {
    const LDKScriptVariable *v = &graph->variables[i];
    if (v->function_id) continue;
    const LDKSceneScriptValue *value = ldk_scene_script_value_get(index, v->id);
    if (v->type == LDK_FIELD_ENTITY && value && value->type == LDK_FIELD_ENTITY &&
        ldki_editor_entity_equal(value->entity, entity)) { variable_id = v->id; break; }
  }
  bool created = !variable_id;
  bool was_dirty = graph->dirty;
  if (created)
  {
    char name[LDK_SCRIPT_VARIABLE_NAME_CAPACITY];
    const char *entity_name = ldk_ecs_entity_name_get(entity);
    snprintf(name, sizeof(name), "%s", entity_name && *entity_name ? entity_name : "Entity");
    u32 active = graph->active_function;
    graph->active_function = 0;
    if (!s_editor_schematics_variable_name_available(graph, name))
      s_editor_schematics_variable_default_name(graph, name, sizeof(name));
    bool added = s_editor_schematics_variable_add(graph, LDK_FIELD_ENTITY, name);
    graph->active_function = active;
    if (!added) return false;
    variable_id = graph->variables[graph->variable_count - 1u].id;
    LDKSceneScriptValue value = {.script_index = index, .variable_id = variable_id,
        .type = LDK_FIELD_ENTITY, .entity = entity};
    if (!ldk_scene_script_value_set(&value))
    {
      --graph->variable_count;
      graph->dirty = was_dirty;
      ldki_editor_log_error(editor, "Cannot assign entity to scene script.");
      return false;
    }
  }
  u32 before = graph->node_count;
  if (!s_editor_schematics_add(graph, LDK_SCRIPT_NODE_VARIABLE_GET, position)) goto rollback;
  LDKScriptNode *definition = &graph->definitions[before];
  definition->variable_id = variable_id;
  definition->variable_type = LDK_FIELD_ENTITY;
  if (target.node && !s_editor_schematics_append_link(graph,
      (LDKUIGraphPinRef){graph->nodes[before].id, LDK_SCRIPT_PIN_FLOAT_OUT}, target)) goto rollback;
  if (created) ldki_editor_scene_dirty_set(editor, true);
  return true;
rollback:
  graph->node_count = before;
  if (created)
  {
    --graph->variable_count;
    ldk_scene_script_value_remove(index, variable_id);
  }
  graph->dirty = was_dirty;
  return false;
}

static void s_editor_schematics_spawn_variable(LDKEditorSchematics *graph,
    const LDKScriptVariable *v, bool setter)
{
  if (!s_editor_schematics_spawn(graph, setter ? LDK_SCRIPT_NODE_VARIABLE_SET : LDK_SCRIPT_NODE_VARIABLE_GET)) return;
  LDKScriptNode *node = &graph->definitions[graph->node_count - 1u];
  node->variable_id = v->id;
  node->variable_type = v->type;
}

static void s_editor_schematics_variable_remove(LDKEditorSchematics *graph, u32 i)
{
  if (i >= graph->variable_count ||
      s_editor_schematics_variable_referenced(graph, graph->variables[i].id)) return;
  if (graph->variable_menu_id == graph->variables[i].id)
    graph->variable_menu_id = 0u;
  --graph->variable_count;
  memmove(&graph->variables[i], &graph->variables[i + 1u],
      (graph->variable_count - i) * sizeof(graph->variables[0]));
  memmove(&graph->variable_collapsed[i], &graph->variable_collapsed[i + 1u],
      (graph->variable_count - i) * sizeof(graph->variable_collapsed[0]));
  graph->dirty = true;
}

static void s_editor_schematics_variable_menu(LDKEditorSchematics *graph,
    LDKUIContext *ui, bool readonly)
{
  u32 i = s_editor_schematics_variable_index(graph, graph->variable_menu_id);
  if (readonly || i >= graph->variable_count)
  {
    ldk_ui_close_popup(ui, S_SCHEMATICS_VARIABLE_POPUP_ID);
    graph->variable_menu_id = 0u;
    return;
  }
  if (!ldk_ui_begin_popup(ui, S_SCHEMATICS_VARIABLE_POPUP_ID)) return;

  LDKScriptVariable *v = &graph->variables[i];
  bool referenced = s_editor_schematics_variable_referenced(graph, v->id);
  ldk_ui_push_id_u32(ui, v->id);
  ldk_ui_label(ui, "Rename");
  ldk_ui_set_next_width(ui, ldk_ui_px(200.0f));
  if (ldk_ui_input_box(ui, v->name, sizeof(v->name)) & LDK_UI_INPUT_BOX_CHANGED)
    graph->dirty = true;
  ldk_ui_horizontal_line(ui);
  ldk_ui_begin_disabled(ui, graph->next_id >= UINT32_MAX - 1u);
  if (ldk_ui_button_flat(ui, "Get"))
  {
    s_editor_schematics_spawn_variable(graph, v, false);
    ldk_ui_close_current_popup(ui);
  }
  if (ldk_ui_button_flat(ui, "Set"))
  {
    s_editor_schematics_spawn_variable(graph, v, true);
    ldk_ui_close_current_popup(ui);
  }
  ldk_ui_end_disabled(ui);
  ldk_ui_begin_disabled(ui, referenced);
  bool remove = ldk_ui_button_flat(ui, "Delete") && !referenced;
  ldk_ui_end_disabled(ui);
  if (remove)
  {
    s_editor_schematics_variable_remove(graph, i);
    ldk_ui_close_current_popup(ui);
  }
  ldk_ui_pop_id(ui);
  ldk_ui_end_popup(ui);
}


static void s_editor_schematics_variable_header_begin(LDKUIContext *ui)
{
  ldk_ui_begin_horizontal(ui);
  float width = ui->current_layout->content_rect.w -
      LDK_UI_DEFAULT_CONTROL_HEIGHT - ui->current_layout->spacing -
      LDK_UI_DEFAULT_PADDING;
  ldk_ui_set_next_width(ui, ldk_ui_px(fmaxf(0.0f, width)));
}

static bool s_editor_schematics_scene_variable_value(LDKEditorContext *editor,
    LDKEditorSchematics *graph, u32 index, const LDKScriptVariable *v, bool readonly)
{
  LDKUIContext *ui = &editor->ui;
  const LDKSceneScriptValue *stored = ldk_scene_script_value_get(index, v->id);
  LDKSceneScriptValue value = {.script_index = index, .variable_id = v->id,
      .type = v->type, .entity = x_handle_null()};
  if (stored && stored->type == v->type) value = *stored;
  else if (v->type != LDK_FIELD_ENTITY)
    snprintf(value.value, sizeof(value.value), "%s", v->initial);
  bool changed = false;
  if (v->type == LDK_FIELD_ENTITY)
    changed = ldki_editor_entity_reference_field(editor, &value.entity, readonly, true);
  else if (ldk_script_type_is_asset(v->type))
    changed = ldki_editor_asset_reference_field(editor, v->type, value.value,
        sizeof(value.value), readonly);
  else if (ldk_script_literal_default(v->type))
  {
    LDKEditorSchematicsValueControl control = {.graph = graph, .ui = ui,
        .owner = v->id, .type = v->type, .variable = true};
    ldk_ui_begin_disabled(ui, readonly);
    changed = s_editor_schematics_value_edit(&control, value.value, sizeof(value.value));
    ldk_ui_end_disabled(ui);
  }
  else ldk_ui_label(ui, "Runtime only");
  if (changed && !readonly)
  {
    if (!ldk_scene_script_value_set(&value))
      ldki_editor_log_error(editor, "Cannot store scene script variable override.");
    else
    {
      ldki_editor_scene_dirty_set(editor, true);
      return true;
    }
  }
  return false;
}

bool ldki_editor_schematics_scene_inspect(LDKEditorContext *editor, const char *reference)
{
  s_editor_schematics_project_sync(editor);
  u32 index = s_editor_schematics_scene_script_index(reference);
  if (index == UINT32_MAX) return false;
  LDKAssetPath path = {0};
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  if (!source || !ldk_asset_source_reference_resolve(source, reference, &path)) return false;
  LDKUIContext *ui = &editor->ui;
  ldk_ui_label(ui, path.buf);
  if (ldk_ui_button(ui, "Open Schematics"))
    (void)ldki_editor_schematics_open(editor, reference);
  bool open = s_schematics.path.length && !strcmp(path.buf, s_schematics.path.buf);
  if (!open)
  {
    bool reload = ldk_ui_button(ui, "Reload declarations");
    if (reload || strcmp(s_inspected_path.buf, path.buf) || s_inspected_revision != source->revision)
    {
      s_editor_schematics_inspected_clear();
      s_inspected_path = path;
      s_inspected_revision = source->revision;
      s_inspected_valid = ldk_script_load(reference, &s_inspected_script, &s_inspected_result);
    }
    if (!s_inspected_valid)
    {
      ldk_ui_label(ui, s_inspected_result.error);
      return true;
    }
  }
  static LDKEditorSchematics value_editor;
  const LDKScriptVariable *vars = open ? s_schematics.variables : s_inspected_script.variables;
  u32 count = open ? s_schematics.variable_count : s_inspected_script.variable_count;
  bool readonly = !s_editor_schematics_scene_can_edit(editor);
  ldk_ui_push_id_cstr(ui, path.buf);
  for (u32 i = 0; i < count; ++i)
  {
    const LDKScriptVariable *v = &vars[i];
    if (v->function_id) continue;
    ldk_ui_push_id_u32(ui, v->id);
    ldk_ui_label(ui, v->name);
    const LDKSceneScriptValue *stored = ldk_scene_script_value_get(index, v->id);
    (void)s_editor_schematics_scene_variable_value(editor, &value_editor, index, v, readonly);
    if (stored && v->type != LDK_FIELD_ENTITY)
    {
      ldk_ui_begin_disabled(ui, readonly);
      if (ldk_ui_button(ui, "Reset to default") && !readonly &&
          ldk_scene_script_value_remove(index, v->id)) ldki_editor_scene_dirty_set(editor, true);
      ldk_ui_end_disabled(ui);
    }
    ldk_ui_pop_id(ui);
  }
  ldk_ui_pop_id(ui);
  return true;
}

static void s_editor_schematics_variables_show(LDKEditorContext *editor,
    LDKEditorSchematics *graph, LDKUIContext *ui, bool readonly)
{
  static bool expanded = true;
  static bool edit_defaults;
  static char new_name[LDK_SCRIPT_VARIABLE_NAME_CAPACITY];
  static u32 selected_type;
  LDKUIIcon icon = {0};
  icon.size = ldk_sizef(18.0f, 18.0f);
  icon.texture = ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.color = ui->theme.colors[LDK_UI_COLOR_ICON_TINT];
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_PLUS_BUTTON];
  s_editor_schematics_variable_header_begin(ui);
  expanded = ldk_ui_tree_node(ui, "Variables", expanded, 0, 0);
  ldk_ui_begin_disabled(ui, readonly || graph->next_id >= UINT32_MAX - 1u);
  ldk_ui_set_next_size(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT),
      ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  if (ldk_ui_icon_button(ui, icon, NULL))
  {
    expanded = true;
    s_editor_schematics_variable_default_name(graph, new_name, sizeof(new_name));
    selected_type = 0u;
    ldk_ui_open_popup(ui, S_SCHEMATICS_VARIABLE_CREATE_POPUP_ID);
  }
  ldk_ui_end_disabled(ui);
  ldk_ui_end_horizontal(ui);
  if (!expanded)
  {
    ldk_ui_close_popup(ui, S_SCHEMATICS_VARIABLE_POPUP_ID);
    ldk_ui_close_popup(ui, S_SCHEMATICS_VARIABLE_CREATE_POPUP_ID);
    graph->variable_menu_id = 0u;
    return;
  }

  if (readonly) ldk_ui_close_popup(ui, S_SCHEMATICS_VARIABLE_CREATE_POPUP_ID);
  if (ldk_ui_begin_popup(ui, S_SCHEMATICS_VARIABLE_CREATE_POPUP_ID))
  {
    u32 count = ldk_script_variable_type_count();
    const char **types = x_arena_alloc(ui->frame_arena, count * sizeof(*types));
    if (!types) { ldk_ui_end_popup(ui); return; }
    for (u32 t = 0; t < count; ++t)
      types[t] = s_editor_schematics_type_name(ldk_script_variable_type_get(t));
    if (selected_type >= count) selected_type = 0u;
    ldk_ui_label(ui, "Name");
    ldk_ui_set_next_width(ui, ldk_ui_px(200.0f));
    ldk_ui_input_box(ui, new_name, sizeof(new_name));
    ldk_ui_label(ui, "Type");
    ldk_ui_set_next_width(ui, ldk_ui_px(200.0f));
    selected_type = ldk_ui_combo_box(ui, types, count, selected_type);
    bool can_create = !readonly && selected_type < count &&
        graph->next_id < UINT32_MAX - 1u &&
        s_editor_schematics_variable_name_available(graph, new_name);
    ldk_ui_begin_disabled(ui, !can_create);
    if (ldk_ui_button(ui, "Create") && can_create)
    {
      if (s_editor_schematics_variable_add(graph, ldk_script_variable_type_get(selected_type), new_name))
        ldk_ui_close_current_popup(ui);
    }
    ldk_ui_end_disabled(ui);
    ldk_ui_end_popup(ui);
  }

  u32 scene_index = s_editor_schematics_scene_script_index(graph->path.buf);
  if (scene_index != UINT32_MAX)
  {
    if (ldk_ui_button(ui, edit_defaults ? "Editing Script Defaults" : "Editing Scene Values"))
    {
      edit_defaults = !edit_defaults;
      graph->value_input.id = 0u;
    }
  }
  else ldk_ui_label(ui, "Script Defaults (not attached)");

  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_DELETE];
  for (u32 i = 0; i < graph->variable_count;)
  {
    LDKScriptVariable *v = &graph->variables[i];
    if (v->function_id && v->function_id != graph->active_function) { ++i; continue; }
    ldk_ui_push_id_u32(ui, v->id);
    char title[LDK_SCRIPT_VARIABLE_NAME_CAPACITY + 64u];
    snprintf(title, sizeof(title), "%s (%s)", v->name,
        s_editor_schematics_type_name(v->type));
    s_editor_schematics_variable_header_begin(ui);
    graph->variable_collapsed[i] = !ldk_ui_tree_node(ui, title,
        !graph->variable_collapsed[i], 1u, LDK_UI_TREE_NODE_NONE);

    if (!readonly && ui->mouse && ui->current_window &&
        ui->hovered_window_id == ui->current_window->id &&
        ldk_os_mouse_button_down((LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_RIGHT))
    {
      LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
      LDKUIRect rect = ldk_ui_last_bounding_rect(ui);
      if (ldk_rectf_contains(&rect, (float)cursor.x, (float)cursor.y) &&
          ldk_rectf_contains(&ui->clip_rect, (float)cursor.x, (float)cursor.y))
      {
        graph->variable_menu_id = v->id;
        ldk_ui_close_all_popups(ui);
        ldk_ui_open_popup_at(ui, S_SCHEMATICS_VARIABLE_POPUP_ID,
            (LDKUIPoint){(float)cursor.x, (float)cursor.y});
      }
    }

    bool referenced = s_editor_schematics_variable_referenced(graph, v->id);
    ldk_ui_begin_disabled(ui, readonly || referenced);
    ldk_ui_set_next_size(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT),
        ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
    bool remove = ldk_ui_icon_button(ui, icon, NULL) && !readonly && !referenced;
    ldk_ui_end_disabled(ui);
    ldk_ui_end_horizontal(ui);
    if (remove)
    {
      if (graph->variable_menu_id == v->id)
        ldk_ui_close_popup(ui, S_SCHEMATICS_VARIABLE_POPUP_ID);
      s_editor_schematics_variable_remove(graph, i);
      ldk_ui_pop_id(ui);
      continue;
    }

    if (!graph->variable_collapsed[i])
    {
      /* One property row: type | value. All rows share the splitter width. */
      float width = ui->current_layout->content_rect.w;
      float spacing = ui->current_layout->spacing;
      const float splitter_width = 8.0f;
      float indent = fminf(LDK_UI_TREE_NODE_INDENT_WIDTH +
          LDK_UI_TREE_NODE_CHEVRON_WIDTH + spacing, width * 0.1f);
      float available = fmaxf(0.0f, width - indent - splitter_width - 3.0f * spacing);
      float min_type = fminf(56.0f, available * 0.35f);
      float max_type = fmaxf(min_type, available - fminf(80.0f, available * 0.5f));
      float type_width = fminf(max_type, fmaxf(min_type, s_graph_variable_type_width));
      float value_width = available - type_width;
      ldk_ui_set_next_size(ui, ldk_ui_px(width), ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
      ldk_ui_begin_horizontal(ui);
      ldk_ui_set_next_width(ui, ldk_ui_px(indent));
      ldk_ui_spacer(ui);
      ldk_ui_set_next_width(ui, ldk_ui_px(type_width));
      ldk_ui_label(ui, s_editor_schematics_type_name(v->type));
      ldk_ui_set_next_size(ui, ldk_ui_px(splitter_width), ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
      float resized = ldk_ui_resize_handle_vertical(ui, type_width, min_type, max_type);
      if (resized != type_width) s_graph_variable_type_width = resized;

      ldk_ui_begin_disabled(ui, readonly);
      ldk_ui_set_next_width(ui, ldk_ui_px(value_width));
      if (scene_index != UINT32_MAX && !edit_defaults && !v->function_id)
      {
        (void)s_editor_schematics_scene_variable_value(editor, graph, scene_index, v,
            readonly || !s_editor_schematics_scene_can_edit(editor));
      }
      else if (v->type == LDK_FIELD_ENTITY)
        ldk_ui_label(ui, "Scene only");
      else if (ldk_script_type_is_asset(v->type))
      {
        if (ldki_editor_asset_reference_field(editor, v->type, v->initial, sizeof(v->initial), readonly)) graph->dirty = true;
      }
      else if (ldk_script_literal_default(v->type))
      {
        LDKEditorSchematicsValueControl control = {.graph = graph, .ui = ui,
            .owner = v->id, .type = v->type, .variable = true};
        if (s_editor_schematics_value_edit(&control, v->initial, sizeof(v->initial)))
          graph->dirty = true;
      }
      else
        ldk_ui_label(ui, LDK_TYPE_KIND(v->type) == LDK_FIELD_COLLECTION ? "None" : "Identity");
      ldk_ui_end_disabled(ui);
      ldk_ui_end_horizontal(ui);
    }
    ldk_ui_pop_id(ui);
    ++i;
  }
  s_editor_schematics_variable_menu(graph, ui, readonly);
}

static void s_editor_schematics_events_show(LDKEditorSchematics *graph, LDKUIContext *ui)
{
  static bool expanded = true;
  ldk_ui_push_id_cstr(ui, "script_events");
  expanded = ldk_ui_tree_node(ui, "Events", expanded, 0, 0);
  if (expanded)
  {
    for (u32 i = 0; i < graph->node_count; ++i)
    {
      const LDKScriptNode *definition = &graph->definitions[i];
      if (definition->kind != LDK_SCRIPT_NODE_ON_EVENT &&
          definition->kind != LDK_SCRIPT_NODE_SCENE_START) continue;
      char title[LDK_FUNCTION_NAME_CAPACITY + 16u];
      if (definition->kind == LDK_SCRIPT_NODE_SCENE_START)
        snprintf(title, sizeof(title), "On Scene Start");
      else
      {
        const LDKFunctionMeta *meta = ldk_script_node_event(definition);
        snprintf(title, sizeof(title), "On %s", meta ? meta->name :
            definition->function[0] ? definition->function : "Event");
      }
      u32 id = graph->nodes[i].id;
      u32 flags = LDK_UI_TREE_NODE_LEAF;
      if (graph->view.selected_node == id)
        flags |= LDK_UI_TREE_NODE_SELECTED;
      ldk_ui_push_id_u32(ui, id);
      if (ldk_ui_tree_node_ex(ui, title, (LDKUIIcon){0}, false, 1, flags) &
          LDK_UI_TREE_NODE_RESULT_CLICKED)
      {
        s_editor_schematics_scope_set(graph, 0);
        graph->view.focus_node_requested = id;
      }
      ldk_ui_pop_id(ui);
    }
  }
  ldk_ui_pop_id(ui);
}

static const char *s_editor_schematics_builtin_label(LDKScriptNodeKind kind)
{
  if (s_editor_schematics_operator_family(kind) != kind) return NULL;
  const char *operator_label = s_editor_schematics_operator_label(kind);
  if (operator_label) return operator_label;
  switch (kind)
  {
  case LDK_SCRIPT_NODE_SCENE_START: return NULL; /* Legacy file kind only. */
  case LDK_SCRIPT_NODE_ON_EVENT: return "OnEvent";
  case LDK_SCRIPT_NODE_TRIGGER_EVENT: return "Trigger Event";
  case LDK_SCRIPT_NODE_FLOAT: return "Float";
  case LDK_SCRIPT_NODE_STRING: return "String";
  case LDK_SCRIPT_NODE_ADD: return "Add";
  case LDK_SCRIPT_NODE_PRINT: return "Print";
  case LDK_SCRIPT_NODE_FUNCTION: return NULL;
  default: return ldk_script_builtin_name(kind);
  }
}

/* Store names, never metadata pointers: game DLL catalogs can be reloaded. */
static bool s_editor_schematics_group_open(LDKEditorSchematicsCatalog *catalog,
    LDKEditorContext *editor, LDKUIContext *ui, const char *name, bool filtering)
{
  u32 i = 0;
  while (i < catalog->group_count && strcmp(catalog->groups[i].name, name)) ++i;
  if (i == catalog->group_count && i < 128u)
  {
    snprintf(catalog->groups[i].name, sizeof(catalog->groups[i].name), "%s", name);
    ++catalog->group_count;
  }
  bool open = i < catalog->group_count ? catalog->groups[i].open : true;
  LDKUIIcon icon = {0};
  icon.texture = ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.size = ldk_sizef(10.0f, 10.0f);
  icon.color = s_editor_schematics_category_color(name);
  /* The center of the stop icon is an opaque white square in the atlas. */
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_BUTTON_STOP];
  icon.uv.x += icon.uv.w / 3.0f;
  icon.uv.y += icon.uv.h / 3.0f;
  icon.uv.w /= 3.0f;
  icon.uv.h /= 3.0f;
  bool clicked = filtering || open;
  if (ldk_ui_tree_node_ex(ui, name, icon, clicked, 0, 0) & LDK_UI_TREE_NODE_RESULT_TOGGLED)
    clicked = !clicked;
  if (!filtering && i < catalog->group_count) catalog->groups[i].open = clicked;
  return filtering || clicked;
}

static void s_editor_schematics_catalog_nodes_show(LDKEditorSchematics *graph,
    LDKUIContext *ui, bool readonly, LDKEditorSchematicsCatalog *catalog)
{
  const char *filter = catalog->filter;
  static const char *builtin_groups[] = {"Events", "Constants", "Debug", "Flow", "Operators", "Comparisons", "Logic", "Conversions", "Variable Nodes", "Collections", "Game UI"};
  u32 matches = 0;
  ldk_ui_push_id_cstr(ui, "builtin_nodes");
  for (u32 g = 0; g < sizeof(builtin_groups) / sizeof(builtin_groups[0]); ++g)
  {
    const char *category = builtin_groups[g];
    bool category_match = ldki_editor_search_matches(category, filter);
    u32 group_matches = 0;
    for (u32 k = 0; k < LDK_SCRIPT_NODE_COUNT; ++k)
    {
      if (graph->active_function && (k == LDK_SCRIPT_NODE_ON_EVENT || k == LDK_SCRIPT_NODE_SCENE_START)) continue;
      const char *name = s_editor_schematics_builtin_label((LDKScriptNodeKind)k);
      if (name && !strcmp(category, s_editor_schematics_builtin_category((LDKScriptNodeKind)k)) &&
          (category_match || ldki_editor_search_matches(name, filter))) ++group_matches;
    }
    if (!group_matches) continue;
    matches += group_matches;
    ldk_ui_push_id_cstr(ui, category);
    if (s_editor_schematics_group_open(catalog, graph->editor, ui, category, filter[0] != 0))
    {
      ldk_ui_begin_disabled(ui, readonly || graph->next_id >= UINT32_MAX - 1u);
      for (u32 k = 0; k < LDK_SCRIPT_NODE_COUNT; ++k)
      {
        if (graph->active_function && (k == LDK_SCRIPT_NODE_ON_EVENT || k == LDK_SCRIPT_NODE_SCENE_START)) continue;
        const char *name = s_editor_schematics_builtin_label((LDKScriptNodeKind)k);
        if (!name || strcmp(category, s_editor_schematics_builtin_category((LDKScriptNodeKind)k)) ||
            (!category_match && !ldki_editor_search_matches(name, filter))) continue;
        ldk_ui_push_id_u32(ui, k);
        bool variable = k == LDK_SCRIPT_NODE_VARIABLE_GET || k == LDK_SCRIPT_NODE_VARIABLE_SET;
        bool event_node = k == LDK_SCRIPT_NODE_ON_EVENT || k == LDK_SCRIPT_NODE_TRIGGER_EVENT;
        const LDKFunctionMeta *event = NULL;
        if (k == LDK_SCRIPT_NODE_ON_EVENT)
          event = ldk_event_metadata_find(LDK_EVENT_SCENE_START_NAME);
        else if (k == LDK_SCRIPT_NODE_TRIGGER_EVENT)
          for (u32 i = 0, count = ldk_event_metadata_count(); i < count; ++i)
          {
            const LDKFunctionMeta *meta = ldk_event_metadata_get(i);
            if (ldk_event_metadata_can_emit(meta))
            {
              event = meta;
              break;
            }
          }
        u32 v = 0;
        while (v < graph->variable_count && graph->variables[v].function_id &&
            graph->variables[v].function_id != graph->active_function) ++v;
        ldk_ui_begin_disabled(ui, (variable && v == graph->variable_count) ||
            (event_node && !event));
        if (ldk_ui_tree_node_ex(ui, name, (LDKUIIcon){0}, false, 1,
                LDK_UI_TREE_NODE_LEAF) & LDK_UI_TREE_NODE_RESULT_CLICKED)
        {
          if (variable && v < graph->variable_count)
            s_editor_schematics_spawn_variable(graph, &graph->variables[v], k == LDK_SCRIPT_NODE_VARIABLE_SET);
          else if (event_node)
          {
            if (event && s_editor_schematics_spawn(graph, (LDKScriptNodeKind)k))
            {
              LDKScriptNode *definition = &graph->definitions[graph->node_count - 1u];
              snprintf(definition->function, sizeof(definition->function), "%s", event->name);
              definition->signature = event->signature;
            }
          }
          else if (!variable) s_editor_schematics_spawn(graph, (LDKScriptNodeKind)k);
        }
        ldk_ui_end_disabled(ui);
        ldk_ui_pop_id(ui);
      }
      ldk_ui_end_disabled(ui);
    }
    ldk_ui_pop_id(ui);
  }
  ldk_ui_pop_id(ui);
  for (u32 imported = 0; imported < 2; ++imported)
  {
    const char *group = imported ? "Imported Functions" : "Local Functions";
    bool any = false;
    for (u32 i = 0; i < graph->function_count; ++i)
      if ((graph->functions[i].import_function_id != 0) == (imported != 0)) any = true;
    ldk_ui_push_id_cstr(ui, group);
    if (any && s_editor_schematics_group_open(catalog, graph->editor, ui, group, filter[0] != 0))
      for (u32 i = 0; i < graph->function_count; ++i)
      {
        LDKScriptFunction *f = &graph->functions[i];
        if ((f->import_function_id != 0) != (imported != 0)) continue;
        char label[LDK_ASSET_PATH_MAX_LENGTH + LDK_SCRIPT_VARIABLE_NAME_CAPACITY + 4u];
        if (imported)
        {
          LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
          LDKAssetPath path = {0};
          const char *name = source && ldk_asset_source_reference_resolve(
              source, f->import_reference, &path) ? path.buf : f->import_reference;
          const char *base = strrchr(name, '/');
          snprintf(label, sizeof(label), "%s / %s", base ? base + 1 : name, f->name);
        }
        else snprintf(label, sizeof(label), "%s", f->name);
        if (!ldki_editor_search_matches(label, filter)) continue;
        ++matches;
        ldk_ui_push_id_u32(ui, f->id);
        ldk_ui_begin_disabled(ui, readonly || f->id == graph->active_function);
        if (ldk_ui_tree_node_ex(ui, label, (LDKUIIcon){0}, false, 1, LDK_UI_TREE_NODE_LEAF) &
            LDK_UI_TREE_NODE_RESULT_CLICKED)
          if (s_editor_schematics_spawn(graph, LDK_SCRIPT_NODE_LOCAL_CALL))
          {
            LDKScriptNode *n = &graph->definitions[graph->node_count - 1u];
            n->callee_id = f->id;
            ldk_script_local_node_configure(n, f);
          }
        ldk_ui_end_disabled(ui);
        ldk_ui_pop_id(ui);
      }
    ldk_ui_pop_id(ui);
  }
  ldk_ui_push_id_cstr(ui, "native_functions");
  /* Group matching callables once rather than repeatedly scanning the full
   * catalog for each field. Property reflection can add hundreds of nodes. */
  typedef struct LDKSchematicsCatalogGroup
  {
    const char *name;
    u32 first, last;
  } LDKSchematicsCatalogGroup;
  typedef struct LDKSchematicsCatalogItem
  {
    const LDKFunctionMeta *meta;
    u32 next;
  } LDKSchematicsCatalogItem;
  bool included[LDK_SCRIPT_CALLABLE_ASSET_PATH + 1u] = {0};
  u32 count = ldk_script_callable_count();
  LDKSchematicsCatalogGroup *groups = count ? x_arena_alloc(ui->frame_arena,
      (size_t)count * sizeof(*groups)) : NULL;
  LDKSchematicsCatalogItem *items = count ? x_arena_alloc(ui->frame_arena,
      (size_t)count * sizeof(*items)) : NULL;
  if (groups && items)
  {
    u32 group_count = 0, item_count = 0;
    for (u32 i = 0; i < count; ++i)
    {
      const LDKFunctionMeta *meta = ldk_script_callable_get(i);
      if (!meta || meta->event) continue;
      LDKScriptCallableKind kind = ldk_script_callable_kind(meta);
      const char *label = s_editor_schematics_callable_label(kind);
      const char *category = s_editor_schematics_callable_category(meta);
      char friendly[LDK_FUNCTION_NAME_CAPACITY + 32u];
      s_editor_schematics_friendly_name(meta->name, friendly, sizeof(friendly));
      if (!ldki_editor_search_matches(category, filter) &&
          !ldki_editor_search_matches(s_editor_schematics_category(meta), filter) &&
          !ldki_editor_search_matches(meta->name, filter) &&
          !ldki_editor_search_matches(label ? label : friendly, filter)) continue;
      if (kind != LDK_SCRIPT_CALLABLE_NATIVE)
      {
        if (included[kind]) continue;
        included[kind] = true;
      }
      u32 group = 0;
      while (group < group_count && strcmp(groups[group].name, category)) ++group;
      u32 index = item_count++;
      items[index] = (LDKSchematicsCatalogItem){meta, UINT32_MAX};
      if (group == group_count)
        groups[group_count++] = (LDKSchematicsCatalogGroup){category, index, index};
      else
      {
        items[groups[group].last].next = index;
        groups[group].last = index;
      }
    }
    matches += item_count;
    for (u32 g = 0; g < group_count; ++g)
    {
      const char *category = groups[g].name;
      ldk_ui_push_id_cstr(ui, category);
      if (s_editor_schematics_group_open(catalog, graph->editor, ui, category, filter[0] != 0))
      {
        ldk_ui_begin_disabled(ui, readonly || graph->next_id >= UINT32_MAX - 1u);
        for (u32 j = groups[g].first; j != UINT32_MAX; j = items[j].next)
        {
          const LDKFunctionMeta *meta = items[j].meta;
          ldk_ui_push_id_cstr(ui, meta->name);
          const char *label = s_editor_schematics_callable_label(ldk_script_callable_kind(meta));
          char friendly[LDK_FUNCTION_NAME_CAPACITY + 32u];
          if (!label)
          {
            s_editor_schematics_friendly_name(meta->name, friendly, sizeof(friendly));
            label = friendly;
          }
          if (ldk_ui_tree_node_ex(ui, label, (LDKUIIcon){0}, false, 1,
                  LDK_UI_TREE_NODE_LEAF) & LDK_UI_TREE_NODE_RESULT_CLICKED)
            s_editor_schematics_spawn_function(graph, meta);
          ldk_ui_pop_id(ui);
        }
        ldk_ui_end_disabled(ui);
      }
      ldk_ui_pop_id(ui);
    }
  }
  else if (count)
  {
    ldk_ui_label(ui, "Function catalog unavailable");
  }
  ldk_ui_pop_id(ui);
  if (!matches) ldk_ui_label(ui, "No matching nodes");
}

static bool s_editor_schematics_catalog_begin(LDKUIContext *ui,
    LDKEditorSchematicsCatalog *catalog, bool focus_search)
{
  float width = ui->current_layout->content_rect.w;
  if (width <= 0.0f) return false;
  ldk_ui_set_next_width(ui, ldk_ui_px(width));
  if (focus_search) ldk_ui_set_next_focus(ui);
  if (ldk_ui_input_box(ui, catalog->filter, sizeof(catalog->filter)) & LDK_UI_INPUT_BOX_CHANGED)
    catalog->scroll = (LDKUIPoint){0};
  catalog->search_id = ui->last_id;
  float height = s_editor_schematics_remaining_height(ui);
  if (height <= 0.0f) return false;
  ldk_ui_set_next_width(ui, ldk_ui_px(width));
  ldk_ui_set_next_height(ui, ldk_ui_px(height));
  catalog->scroll = ldk_ui_begin_scrollview(ui, catalog->scroll,
      LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED);
  return true;
}

/* Keep the insertion point independent of the Library window's position. */
static LDKUIRect s_editor_schematics_library_rect(LDKUIRect rect, LDKUIRect viewport)
{
  float min_width = fminf(240.0f, viewport.w);
  float min_height = fminf(160.0f, viewport.h);
  rect.w = fminf(viewport.w, fmaxf(min_width, rect.w));
  rect.h = fminf(viewport.h, fmaxf(min_height, rect.h));
  rect.x = fminf(viewport.x + viewport.w - rect.w, fmaxf(viewport.x, rect.x));
  rect.y = fminf(viewport.y + viewport.h - rect.h, fmaxf(viewport.y, rect.y));
  return rect;
}

static void s_editor_schematics_quick_add_open(LDKEditorSchematics *graph,
    LDKUIContext *ui, LDKUIRect canvas, LDKUIPoint cursor)
{
  LDKEditorSchematicsQuickAdd *quick = &graph->quick_add;
  float zoom = graph->view.zoom > 0.0f ? graph->view.zoom : 1.0f;
  quick->region_parent = 0;
  quick->position = (LDKUIPoint){(cursor.x - canvas.x - graph->view.pan.x) / zoom,
      (cursor.y - canvas.y - graph->view.pan.y) / zoom};
  quick->rect = s_editor_schematics_library_rect((LDKUIRect){cursor.x, cursor.y,
      quick->rect.w > 0.0f ? quick->rect.w : 320.0f,
      quick->rect.h > 0.0f ? quick->rect.h : 540.0f}, ui->viewport);
  quick->catalog.filter[0] = 0;
  quick->catalog.scroll = (LDKUIPoint){0};
  quick->last_click_ticks = 0;
  quick->click_pending = false;
  quick->focus_search = true;
  quick->opened = true;
}

static bool s_editor_schematics_quick_add_double_click(LDKEditorSchematicsQuickAdd *quick,
    LDKUIPoint cursor, u64 now)
{
  float dx = cursor.x - quick->last_click.x;
  float dy = cursor.y - quick->last_click.y;
  bool double_click = quick->last_click_ticks &&
      ldk_os_time_ticks_interval_get_seconds(quick->last_click_ticks, now) <= 0.35 &&
      dx * dx + dy * dy <= 36.0f;
  quick->last_click = cursor;
  quick->last_click_ticks = double_click ? 0 : now;
  return double_click;
}

static void s_editor_schematics_quick_add_show(LDKEditorContext *editor,
    LDKEditorSchematics *graph, LDKUIContext *ui, bool readonly,
    LDKUIRect canvas, LDKUIId canvas_id)
{
  LDKEditorSchematicsQuickAdd *quick = &graph->quick_add;
  LDKKeyboardState *keyboard = (LDKKeyboardState *)ui->keyboard;
  LDKMouseState *mouse = (LDKMouseState *)ui->mouse;
  if (quick->last_frame + 1u != ui->frame_index || quick->canvas_id != canvas_id)
  {
    quick->last_click_ticks = 0;
    quick->click_pending = false;
  }
  quick->last_frame = ui->frame_index;
  quick->schematics_window_id = ui->current_window ? ui->current_window->id : 0;
  quick->canvas_id = canvas_id;
  if (!quick->opened)
  {
    bool available = !readonly && canvas_id &&
        (!ui->open_popups || x_array_ldk_ui_id_is_empty(ui->open_popups));
    bool idle = available && graph->view.interaction == LDK_UI_GRAPH_IDLE;
    LDKUIPoint cursor = {canvas.x + canvas.w * 0.5f, canvas.y + canvas.h * 0.5f};
    bool over = false;
    if (mouse)
    {
      LDKPoint point = ldk_os_mouse_cursor(mouse);
      over = ldk_rectf_contains(&canvas, (float)point.x, (float)point.y) &&
          ldk_rectf_contains(&ui->clip_rect, (float)point.x, (float)point.y) &&
          ui->current_window && ui->hovered_window_id == ui->current_window->id;
      if (over) cursor = (LDKUIPoint){(float)point.x, (float)point.y};
    }
    bool shortcut = idle && keyboard &&
        (!ui->input_box_id || ui->focused_id != ui->input_box_id) && !ui->active_id &&
        ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_SCHEMATICS) &&
        ldk_os_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_ALT) &&
        !ldk_os_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_CONTROL) &&
        !ldk_os_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_SHIFT) &&
        ldk_os_keyboard_key_down(keyboard, LDK_KEYCODE_N);
    bool double_click = false;
    /* A left-button pan may capture the canvas on mouse-down. Count only
     * completed clicks that did not become drags. */
    bool canvas_pan = graph->view.interaction == LDK_UI_GRAPH_PAN &&
        graph->view.capture_id == canvas_id && ui->active_id == canvas_id;
    bool canvas_target = available && over && ui->hot_id == canvas_id &&
        ui->focused_id == canvas_id && (canvas_pan ||
        (!graph->view.selected_node && !graph->view.selected_link));
    if (!available || !mouse ||
        graph->view.interaction == LDK_UI_GRAPH_BOX_SELECT ||
        (keyboard && ldk_os_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_SHIFT)) ||
        ldk_os_mouse_button_down(mouse, LDK_MOUSE_BUTTON_MIDDLE) ||
        ldk_os_mouse_button_is_pressed(mouse, LDK_MOUSE_BUTTON_MIDDLE) ||
        (keyboard && ldk_os_keyboard_key_down(keyboard, LDK_KEYCODE_ESCAPE)))
    {
      quick->last_click_ticks = 0;
      quick->click_pending = false;
    }
    else
    {
      if (ldk_os_mouse_button_down(mouse, LDK_MOUSE_BUTTON_LEFT))
      {
        quick->click_pending = canvas_target &&
            ((idle && !ui->active_id) || canvas_pan);
        quick->click_origin = cursor;
        if (!quick->click_pending) quick->last_click_ticks = 0;
      }
      if (quick->click_pending)
      {
        float dx = cursor.x - quick->click_origin.x;
        float dy = cursor.y - quick->click_origin.y;
        if (graph->view.pan_dragged || !canvas_target || (!idle && !canvas_pan) ||
            (ui->active_id && !canvas_pan) || dx * dx + dy * dy > 36.0f)
        {
          quick->last_click_ticks = 0;
          quick->click_pending = false;
        }
        else if (ldk_os_mouse_button_up(mouse, LDK_MOUSE_BUTTON_LEFT))
        {
          quick->click_pending = false;
          if (idle && !ui->active_id)
            double_click = s_editor_schematics_quick_add_double_click(quick, cursor,
                ldk_os_time_ticks_get());
          else quick->last_click_ticks = 0;
        }
        else if (!ldk_os_mouse_button_is_pressed(mouse, LDK_MOUSE_BUTTON_LEFT))
        {
          quick->last_click_ticks = 0;
          quick->click_pending = false;
        }
      }
    }
    if (shortcut || double_click)
      s_editor_schematics_quick_add_open(graph, ui, canvas, cursor);
  }
}

static void s_editor_schematics_library_close(LDKEditorSchematicsQuickAdd *quick,
    LDKUIContext *ui, bool restore_focus)
{
  quick->opened = false;
  quick->focus_search = false;
  quick->last_click_ticks = 0;
  quick->click_pending = false;
  if (ui->input_box_id == quick->catalog.search_id) ui->input_box_id = 0;
  if (ui->focused_id == quick->catalog.search_id) ui->focused_id = 0;
  if (restore_focus && ldk_ui_window_focus(ui, quick->schematics_window_id))
  {
    ui->focused_id = quick->canvas_id;
    for (u32 i = 0; i < x_array_ldk_ui_window_count(ui->windows); ++i)
    {
      LDKUIWindow *window = x_array_ldk_ui_window_get(ui->windows, i);
      if (window->id == quick->schematics_window_id)
      {
        window->focused_id = quick->canvas_id;
        break;
      }
    }
  }
}

/* Build this as a root window, after the dock's windows have been ended.
 * The native window implementation owns title-bar dragging and edge resizing. */
static void s_editor_schematics_library_show(LDKEditorContext *editor,
    LDKEditorSchematics *graph)
{
  LDKUIContext *ui = &editor->ui;
  LDKEditorSchematicsQuickAdd *quick = &graph->quick_add;
  if (!quick->opened) return;
  bool visible = quick->last_frame == ui->frame_index;
  bool focused = ui->focused_window_id == quick->window_id;
  if (!visible || editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      !editor->project.loaded)
  {
    s_editor_schematics_library_close(quick, ui, visible && focused);
    return;
  }
  LDKKeyboardState *keyboard = (LDKKeyboardState *)ui->keyboard;
  LDKMouseState *mouse = (LDKMouseState *)ui->mouse;
  bool opening = quick->focus_search;
  if (!opening && keyboard && ldk_os_keyboard_key_down(keyboard, LDK_KEYCODE_ESCAPE) && focused)
  {
    s_editor_schematics_library_close(quick, ui, true);
    return;
  }
  if (!opening && mouse && ldk_os_mouse_button_down(mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    LDKPoint cursor = ldk_os_mouse_cursor(mouse);
    if (!ldk_rectf_contains(&quick->rect, (float)cursor.x, (float)cursor.y) &&
        ui->dragging_window_id != quick->window_id && ui->resizing_window_id != quick->window_id)
    {
      s_editor_schematics_library_close(quick, ui, focused);
      return;
    }
  }

  quick->rect = s_editor_schematics_library_rect(quick->rect, ui->viewport);
  /* Do not nest the Library in the canvas layout or inherit its clipping. */
  ldk_ui_push_id_cstr(ui, "script_quick_add");
  quick->rect = ldk_ui_begin_window(ui, "Node Library", quick->rect, LDK_UI_WINDOW_TOOL);
  if (!ui->current_window)
  {
    ldk_ui_pop_id(ui);
    s_editor_schematics_library_close(quick, ui, true);
    return;
  }
  LDKUIId window_id = ui->current_window->id;
  bool focus_search = opening || window_id != quick->window_id;
  quick->window_id = window_id;
  bool close = ldk_ui_window_close_requested(ui);
  if (!close)
  {
    u32 count = graph->node_count;
    if (s_editor_schematics_catalog_begin(ui, &quick->catalog, focus_search))
    {
      s_editor_schematics_catalog_nodes_show(graph, ui, false, &quick->catalog);
      ldk_ui_end_scrollview(ui);
    }
    if (graph->node_count > count)
    {
      graph->nodes[count].position = quick->position;
      graph->nodes[count].region_manual_parent = quick->region_parent;
      graph->nodes[count].region_parent = quick->region_parent;
      close = true;
    }
  }
  ldk_ui_end_window(ui);
  ldk_ui_pop_id(ui);
  quick->focus_search = false;
  if (close)
    s_editor_schematics_library_close(quick, ui, true);
  else if (focus_search)
    ldk_ui_window_focus(ui, window_id);
}

void ldki_editor_schematics_library_show(LDKEditorContext *editor)
{
  s_editor_schematics_library_show(editor, &s_schematics);
}

/* A function input is a result pin on Entry and an argument on Call.
 * An output is an argument on Return and a result on Call. */
static bool s_editor_schematics_local_port_side(const LDKScriptNode *node,
    u32 function, bool output, bool *source)
{
  if (node->kind == LDK_SCRIPT_NODE_LOCAL_CALL &&
      node->callee_id == function)
  {
    *source = output;
    return true;
  }
  if (node->function_id == function &&
      node->kind == (output ? LDK_SCRIPT_NODE_LOCAL_RETURN :
                              LDK_SCRIPT_NODE_LOCAL_ENTRY))
  {
    *source = !output;
    return true;
  }
  return false;
}

static bool s_editor_schematics_local_port_linked(
    LDKEditorSchematics *graph, const LDKScriptFunction *f, bool output, u32 p)
{
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    bool source;
    if (!s_editor_schematics_local_port_side(&graph->definitions[i], f->id,
        output, &source)) continue;
    u32 root = (source ? LDK_SCRIPT_PIN_FUNCTION_RESULT :
        LDK_SCRIPT_PIN_FUNCTION_ARGUMENT) + p;
    for (u32 l = 0; l < graph->link_count; ++l)
    {
      LDKUIGraphPinRef ref = source ? graph->links[l].from : graph->links[l].to;
      if (ref.node == graph->nodes[i].id &&
          ldk_script_pin_root(ref.pin) == root) return true;
    }
  }
  return false;
}

/* Parameter indices are encoded in pin IDs. Move links (including split
 * children), split masks and input literals together when removing a port. */
static void s_editor_schematics_local_port_update(LDKEditorSchematics *graph,
    LDKScriptFunction *f, bool output, u32 p, bool remove, LDKTypeRef type)
{
  u32 *count = output ? &f->output_count : &f->input_count;
  LDKScriptFunctionPort *ports = output ? f->outputs : f->inputs;
  if (p >= *count) return;
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    LDKScriptNode *n = &graph->definitions[i];
    bool source;
    if (!s_editor_schematics_local_port_side(n, f->id, output, &source))
      continue;
    u32 base = source ? LDK_SCRIPT_PIN_FUNCTION_RESULT :
        LDK_SCRIPT_PIN_FUNCTION_ARGUMENT;
    u32 root = base + p;
    for (u32 l = graph->link_count; l > 0; --l)
    {
      LDKUIGraphLink *link = &graph->links[l - 1u];
      LDKUIGraphPinRef *ref = source ? &link->from : &link->to;
      if (ref->node != graph->nodes[i].id) continue;
      u32 pin = ldk_script_pin_root(ref->pin);
      if (pin == root)
      {
        if (graph->view.selected_link == link->id)
          graph->view.selected_link = 0;
        s_editor_schematics_link_remove(graph, l - 1u);
      }
      else if (remove && pin > root && pin < base + *count)
        --ref->pin; /* Preserve the encoded child path. */
    }
    if (remove)
    {
      u32 tail = *count - p - 1u;
      memmove(&n->split_pins[root], &n->split_pins[root + 1u], tail);
      n->split_pins[base + *count - 1u] = 0;
      if (!source)
      {
        memmove(&n->literals[p], &n->literals[p + 1u],
            tail * sizeof(n->literals[0]));
        n->literals[*count - 1u][0] = 0;
      }
    }
    else
    {
      n->split_pins[root] = 0;
      if (!source) n->literals[p][0] = 0;
    }
  }
  if (remove)
  {
    --*count;
    memmove(&ports[p], &ports[p + 1u], (*count - p) * sizeof(*ports));
    memset(&ports[*count], 0, sizeof(*ports));
  }
  else ports[p].type = type;
  for (u32 i = 0; i < graph->node_count; ++i)
    ldk_script_local_node_configure(&graph->definitions[i], f);
  graph->value_input.id = 0;
  graph->pin_menu = (LDKUIGraphPinRef){0};
  graph->pending_from = graph->pending_to = (LDKUIGraphPinRef){0};
  graph->entity_drop_pending = false;
  graph->configure_node = 0;
  graph->dirty = true;
}

static bool s_editor_schematics_local_port_name_available(
    const LDKScriptFunctionPort *ports, u32 count, u32 index, const char *name)
{
  if (!name[0]) return false;
  for (u32 i = 0; i < count; ++i)
    if (i != index && !strcmp(ports[i].name, name)) return false;
  return true;
}

static void s_editor_schematics_local_function_remove(LDKEditorSchematics *graph, u32 index)
{
  u32 id = graph->functions[index].id;
  s_editor_schematics_scope_set(graph, 0);
  for (u32 n = graph->node_count; n > 0; --n)
  {
    u32 i = n - 1u;
    LDKScriptNode *node = &graph->definitions[i];
    if (node->function_id != id &&
        !(node->kind == LDK_SCRIPT_NODE_LOCAL_CALL && node->callee_id == id)) continue;
    u32 node_id = graph->nodes[i].id;
    for (u32 l = graph->link_count; l > 0; --l)
      if (graph->links[l - 1u].from.node == node_id || graph->links[l - 1u].to.node == node_id)
        s_editor_schematics_link_remove(graph, l - 1u);
    --graph->node_count;
    memmove(&graph->nodes[i], &graph->nodes[i + 1u], (graph->node_count - i) * sizeof(*graph->nodes));
    memmove(&graph->definitions[i], &graph->definitions[i + 1u], (graph->node_count - i) * sizeof(*graph->definitions));
    memmove(&graph->values[i], &graph->values[i + 1u], (graph->node_count - i) * sizeof(*graph->values));
  }
  for (u32 v = graph->variable_count; v > 0; --v)
    if (graph->variables[v - 1u].function_id == id)
      s_editor_schematics_variable_remove(graph, v - 1u);
  --graph->function_count;
  memmove(&graph->functions[index], &graph->functions[index + 1u],
      (graph->function_count - index) * sizeof(*graph->functions));
  graph->view.selected_node = graph->view.selected_link = 0;
  graph->view.box_selection = false;
  graph->value_input.id = 0;
  s_editor_schematics_groups_prune(graph);
  graph->dirty = true;
}

static void s_editor_schematics_local_ports_show(LDKEditorContext *editor,
    LDKEditorSchematics *graph, LDKUIContext *ui, LDKScriptFunction *f,
    bool output, bool readonly)
{
  static bool expanded[2] = {true, true};
  static char draft[LDK_SCRIPT_VARIABLE_NAME_CAPACITY];
  static LDKUIId draft_id;
  static u32 draft_function, draft_port;
  static bool draft_output;
  u32 k = output ? 1u : 0u;
  u32 *count = output ? &f->output_count : &f->input_count;
  u32 capacity = output ? LDK_FUNCTION_OUTPUT_CAPACITY :
      LDK_FUNCTION_PARAMETER_CAPACITY;
  LDKScriptFunctionPort *ports = output ? f->outputs : f->inputs;
  LDKUIIcon icon = {0};
  icon.size = ldk_sizef(18.0f, 18.0f);
  icon.texture = ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.color = ui->theme.colors[LDK_UI_COLOR_ICON_TINT];
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_PLUS_BUTTON];
  ldk_ui_push_id_cstr(ui, output ? "Outputs" : "Inputs");
  s_editor_schematics_variable_header_begin(ui);
  expanded[k] = ldk_ui_tree_node(ui, output ? "Outputs" : "Inputs",
      expanded[k], 0, 0);
  ldk_ui_begin_disabled(ui, readonly || *count >= capacity);
  ldk_ui_set_next_size(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT),
      ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  if (ldk_ui_icon_button(ui, icon, NULL) && !readonly && *count < capacity)
  {
    expanded[k] = true;
    LDKScriptFunctionPort *port = &ports[*count];
    *port = (LDKScriptFunctionPort){.type = LDK_FIELD_FLOAT};
    for (u32 n = 1u;; ++n)
    {
      snprintf(port->name, sizeof(port->name), "%s%u",
          output ? "Output" : "Input", n);
      if (s_editor_schematics_local_port_name_available(ports, *count,
          *count, port->name)) break;
    }
    ++*count;
    for (u32 i = 0; i < graph->node_count; ++i)
      ldk_script_local_node_configure(&graph->definitions[i], f);
    graph->dirty = true;
  }
  ldk_ui_end_disabled(ui);
  ldk_ui_end_horizontal(ui);
  if (!expanded[k] || !*count)
  {
    ldk_ui_pop_id(ui);
    return;
  }

  u32 type_count = ldk_script_variable_type_count();
  const char **types = x_arena_alloc(ui->frame_arena,
      type_count * sizeof(*types));
  if (!types || !type_count)
  {
    ldk_ui_pop_id(ui);
    return;
  }
  for (u32 t = 0; t < type_count; ++t)
    types[t] = s_editor_schematics_type_name(ldk_script_variable_type_get(t));

  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_DELETE];
  for (u32 i = 0; i < *count; ++i)
  {
    LDKScriptFunctionPort *port = &ports[i];
    ldk_ui_push_id_u32(ui, i + 1u);
    float width = ui->current_layout->content_rect.w;
    float spacing = ui->current_layout->spacing;
    float indent = fminf(LDK_UI_TREE_NODE_INDENT_WIDTH +
        LDK_UI_TREE_NODE_CHEVRON_WIDTH, width * 0.1f);
    float available = fmaxf(0.0f, width - indent -
        LDK_UI_DEFAULT_CONTROL_HEIGHT - 3.0f * spacing -
        LDK_UI_DEFAULT_PADDING);
    float name_width = available * 0.55f;
    ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
    ldk_ui_begin_horizontal(ui);
    ldk_ui_set_next_width(ui, ldk_ui_px(indent));
    ldk_ui_spacer(ui);
    ldk_ui_begin_disabled(ui, readonly);
    ldk_ui_set_next_width(ui, ldk_ui_px(name_width));
    /* Keep an empty or duplicate intermediate edit out of the model. The
     * widget retains its draft while it owns keyboard focus. */
    char edited[LDK_SCRIPT_VARIABLE_NAME_CAPACITY];
    bool matching = draft_id && ui->focused_id == draft_id &&
        ui->input_box_id == draft_id && draft_function == f->id &&
        draft_port == i && draft_output == output;
    snprintf(edited, sizeof(edited), "%s", matching ? draft : port->name);
    u32 result = ldk_ui_input_box(ui, edited, sizeof(edited));
    LDKUIId id = ui->last_id;
    if (!readonly && (result & LDK_UI_INPUT_BOX_CHANGED) &&
        s_editor_schematics_local_port_name_available(ports, *count, i, edited))
    {
      snprintf(port->name, sizeof(port->name), "%s", edited);
      graph->dirty = true;
    }
    if (!readonly && ui->focused_id == id && ui->input_box_id == id &&
        !(result & (LDK_UI_INPUT_BOX_CANCELED | LDK_UI_INPUT_BOX_COMMITTED)))
    {
      draft_id = id;
      draft_function = f->id;
      draft_port = i;
      draft_output = output;
      snprintf(draft, sizeof(draft), "%s", edited);
    }
    else if (draft_id == id) draft_id = 0;
    u32 selected = 0;
    for (u32 t = 0; t < type_count; ++t)
      if (ldk_script_variable_type_get(t) == port->type) selected = t;
    ldk_ui_set_next_width(ui, ldk_ui_px(available - name_width));
    u32 next = ldk_ui_combo_box(ui, types, type_count, selected);
    if (!readonly && next < type_count && next != selected &&
        (!s_editor_schematics_local_port_linked(graph, f, output, i) ||
         ldk_os_dialog_show_yes_no(editor->window, "Change parameter type?",
             "Changing this type will remove its connected links. Continue?")))
      s_editor_schematics_local_port_update(graph, f, output, i, false,
          ldk_script_variable_type_get(next));
    ldk_ui_set_next_size(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT),
        ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
    bool remove = ldk_ui_icon_button(ui, icon, NULL) && !readonly;
    ldk_ui_end_disabled(ui);
    ldk_ui_end_horizontal(ui);
    ldk_ui_pop_id(ui);
    if (remove && ldk_os_dialog_show_yes_no(editor->window, "Delete parameter?",
        "Delete this parameter and its connected links?"))
    {
      s_editor_schematics_local_port_update(graph, f, output, i, true, 0);
      draft_id = 0;
      break;
    }
  }
  ldk_ui_pop_id(ui);
}

static bool s_editor_schematics_local_name_available(
    const LDKEditorSchematics *graph, u32 id, const char *name)
{
  if (!name[0]) return false;
  for (u32 i = 0; i < graph->function_count; ++i)
    if (graph->functions[i].id != id &&
        !strcmp(graph->functions[i].name, name)) return false;
  return true;
}

static void s_editor_schematics_local_rename_popup(
    LDKEditorSchematics *graph, LDKUIContext *ui, bool readonly)
{
  LDKScriptFunction *f = s_editor_schematics_local_find(graph,
      graph->function_rename_id);
  if (readonly || !f || f->import_function_id)
  {
    ldk_ui_close_popup(ui, S_SCHEMATICS_FUNCTION_RENAME_POPUP_ID);
    graph->function_rename_id = 0;
    return;
  }
  if (!ldk_ui_begin_popup(ui, S_SCHEMATICS_FUNCTION_RENAME_POPUP_ID)) return;
  ldk_ui_push_id_u32(ui, f->id);
  ldk_ui_begin_disabled(ui, f->is_final);
  ldk_ui_label(ui, "Rename");
  ldk_ui_set_next_width(ui, ldk_ui_px(200.0f));
  u32 result = ldk_ui_input_box(ui, graph->function_rename,
      sizeof(graph->function_rename));
  bool valid = s_editor_schematics_local_name_available(graph, f->id,
      graph->function_rename);
  if (!f->is_final && valid && (result & LDK_UI_INPUT_BOX_CHANGED))
  {
    snprintf(f->name, sizeof(f->name), "%s", graph->function_rename);
    graph->dirty = true;
  }
  if (!valid) ldk_ui_label(ui, "Use a unique, nonempty name.");
  bool public_value = ldk_ui_toggle_button(ui, "Public", f->is_public);
  if (!f->is_final && public_value != f->is_public)
  {
    f->is_public = public_value;
    graph->dirty = true;
  }
  ldk_ui_end_disabled(ui);
  bool final_value = ldk_ui_toggle_button(ui, "Final", f->is_final);
  if (final_value != f->is_final)
  {
    f->is_final = final_value;
    graph->dirty = true;
    if (graph->active_function == f->id)
    {
      s_editor_schematics_release_capture(graph);
      graph->quick_add.opened = false;
      graph->configure_node = 0;
      graph->value_input.id = 0;
      ldk_ui_close_popup(ui, S_SCHEMATICS_VARIABLE_POPUP_ID);
      ldk_ui_close_popup(ui, S_SCHEMATICS_VARIABLE_CREATE_POPUP_ID);
      ldk_ui_close_popup(ui, S_SCHEMATICS_CONNECTION_POPUP_ID);
      ldk_ui_close_popup(ui, S_SCHEMATICS_PIN_POPUP_ID);
    }
  }
  ldk_ui_pop_id(ui);
  ldk_ui_end_popup(ui);
}

static void s_editor_schematics_local_functions_show(LDKEditorContext *editor,
    LDKEditorSchematics *graph, LDKUIContext *ui, bool readonly)
{
  static bool expanded = true;
  static char name[LDK_SCRIPT_VARIABLE_NAME_CAPACITY] = "Function";
  LDKUIIcon icon = {0};
  icon.size = ldk_sizef(18.0f, 18.0f);
  icon.texture = ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.color = ui->theme.colors[LDK_UI_COLOR_ICON_TINT];
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_PLUS_BUTTON];
  s_editor_schematics_variable_header_begin(ui);
  expanded = ldk_ui_tree_node(ui, "Functions", expanded, 0, 0);
  ldk_ui_begin_disabled(ui, readonly || graph->next_id >= UINT32_MAX - 5u);
  ldk_ui_set_next_size(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT),
      ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  if (ldk_ui_icon_button(ui, icon, NULL))
  {
    expanded = true;
    snprintf(name, sizeof(name), "Function%u", graph->next_id + 1u);
    ldk_ui_open_popup(ui, S_SCHEMATICS_FUNCTION_CREATE_POPUP_ID);
  }
  ldk_ui_end_disabled(ui);
  ldk_ui_end_horizontal(ui);
  if (!expanded || readonly) ldk_ui_close_popup(ui, S_SCHEMATICS_FUNCTION_CREATE_POPUP_ID);
  if (!expanded)
  {
    ldk_ui_close_popup(ui, S_SCHEMATICS_FUNCTION_RENAME_POPUP_ID);
    graph->function_rename_id = 0;
    return;
  }
  u32 created = 0, previous = graph->active_function;
  if (ldk_ui_begin_popup(ui, S_SCHEMATICS_FUNCTION_CREATE_POPUP_ID))
  {
    ldk_ui_label(ui, "Name");
    ldk_ui_set_next_width(ui, ldk_ui_px(200.0f));
    ldk_ui_input_box(ui, name, sizeof(name));
    bool unique = !readonly && name[0] != 0;
    for (u32 i = 0; i < graph->function_count; ++i)
      if (!strcmp(graph->functions[i].name, name)) unique = false;
    ldk_ui_begin_disabled(ui, !unique || graph->next_id >= UINT32_MAX - 5u);
    if (ldk_ui_button(ui, "Create") && unique &&
        s_editor_schematics_reserve_functions(graph, graph->function_count + 1u) &&
        s_editor_schematics_reserve_nodes(graph, graph->node_count + 2u) &&
        s_editor_schematics_reserve_links(graph, graph->link_count + 1u))
    {
      LDKScriptFunction *f = &graph->functions[graph->function_count++];
      *f = (LDKScriptFunction){.id = ++graph->next_id};
      snprintf(f->name, sizeof(f->name), "%s", name);
      ldk_ui_close_current_popup(ui);
      created = f->id;
      graph->active_function = f->id;
      u32 n = graph->node_count;
      if (s_editor_schematics_add(graph, LDK_SCRIPT_NODE_LOCAL_ENTRY, (LDKUIPoint){0,0}) &&
          s_editor_schematics_add(graph, LDK_SCRIPT_NODE_LOCAL_RETURN, (LDKUIPoint){400,0}))
      {
        ldk_script_local_node_configure(&graph->definitions[n], f);
        ldk_script_local_node_configure(&graph->definitions[n + 1u], f);
        s_editor_schematics_append_link(graph,
            (LDKUIGraphPinRef){graph->nodes[n].id, LDK_SCRIPT_PIN_EXEC_OUT},
            (LDKUIGraphPinRef){graph->nodes[n+1u].id, LDK_SCRIPT_PIN_EXEC_IN});
        graph->dirty = true;
      }
    }
    ldk_ui_end_disabled(ui);
    ldk_ui_end_popup(ui);
  }
  if (created)
  {
    graph->active_function = previous;
    s_editor_schematics_scope_set(graph, created);
  }
  if (ldk_ui_tree_node_ex(ui, "Main Graph", (LDKUIIcon){0}, false, 1,
      LDK_UI_TREE_NODE_LEAF | (!graph->active_function ? LDK_UI_TREE_NODE_SELECTED : 0)) &
      LDK_UI_TREE_NODE_RESULT_CLICKED)
    s_editor_schematics_scope_set(graph, 0);
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_DELETE];
  for (u32 i = 0; i < graph->function_count;)
  {
    LDKScriptFunction *f = &graph->functions[i];
    if (f->import_function_id) { ++i; continue; }
    char label[LDK_SCRIPT_VARIABLE_NAME_CAPACITY + 24u];
    snprintf(label, sizeof(label), "%s%s%s", f->name,
        f->is_public ? " [Public]" : "", f->is_final ? " [Final]" : "");
    ldk_ui_push_id_u32(ui, f->id);
    s_editor_schematics_variable_header_begin(ui);
    bool select = (ldk_ui_tree_node_ex(ui, label, (LDKUIIcon){0}, false, 1,
        LDK_UI_TREE_NODE_LEAF | (graph->active_function == f->id ? LDK_UI_TREE_NODE_SELECTED : 0)) &
        LDK_UI_TREE_NODE_RESULT_CLICKED) != 0;
    if (!readonly && ui->mouse && ui->current_window &&
        ui->hovered_window_id == ui->current_window->id &&
        ldk_os_mouse_button_down((LDKMouseState *)ui->mouse,
            LDK_MOUSE_BUTTON_RIGHT))
    {
      LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
      LDKUIRect rect = ldk_ui_last_bounding_rect(ui);
      if (ldk_rectf_contains(&rect, (float)cursor.x, (float)cursor.y) &&
          ldk_rectf_contains(&ui->clip_rect, (float)cursor.x, (float)cursor.y))
      {
        graph->function_rename_id = f->id;
        snprintf(graph->function_rename, sizeof(graph->function_rename),
            "%s", f->name);
        ldk_ui_close_all_popups(ui);
        ldk_ui_open_popup_at(ui, S_SCHEMATICS_FUNCTION_RENAME_POPUP_ID,
            (LDKUIPoint){(float)cursor.x, (float)cursor.y});
      }
    }
    bool protected = readonly || f->is_final ||
        s_editor_schematics_has_final_caller(graph, f->id);
    ldk_ui_begin_disabled(ui, protected);
    ldk_ui_set_next_size(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT),
        ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
    bool remove = ldk_ui_icon_button(ui, icon, NULL) && !protected;
    ldk_ui_end_disabled(ui);
    ldk_ui_end_horizontal(ui);
    ldk_ui_pop_id(ui);
    if (remove && ldk_os_dialog_show_yes_no(editor->window, "Delete function?",
        "Delete this function, its local variables and all calls to it? Connected links will also be removed."))
    {
      s_editor_schematics_local_function_remove(graph, i);
      continue;
    }
    if (select) s_editor_schematics_scope_set(graph, f->id);
    ++i;
  }
  s_editor_schematics_local_rename_popup(graph, ui, readonly);
  ldk_ui_begin_disabled(ui, readonly);
  LDKScriptFunction *f = s_editor_schematics_local_find(graph, graph->active_function);
  if (f)
  {
    ldk_ui_push_id_u32(ui, f->id);
    bool locked = readonly || f->is_final || s_editor_schematics_has_final_caller(graph, f->id);
    s_editor_schematics_local_ports_show(editor, graph, ui, f, false, locked);
    s_editor_schematics_local_ports_show(editor, graph, ui, f, true, locked);
    ldk_ui_pop_id(ui);
  }
  ldk_ui_end_disabled(ui);
  ldk_ui_horizontal_line(ui);
}

static void s_editor_schematics_import_add(LDKEditorContext *editor,
    LDKEditorSchematics *graph, const LDKAssetPath *path)
{
  LDKScript script = {0};
  LDKScriptResult result = {0};
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
  if (!strcmp(path->buf, graph->path.buf))
  {
    ldki_editor_log_warning(editor, "Cannot import the current script.");
    return;
  }
  if (!source || !ldki_editor_asset_registry_prepare(editor) ||
      !ldk_asset_source_reference_ensure(source, path->buf, reference))
  {
    ldki_editor_log_error(editor, "Cannot resolve imported script GUID.");
    return;
  }
  if (!ldk_script_load(path->buf, &script, &result))
  {
    ldki_editor_log_error(editor, result.error);
    return;
  }
  u32 count = 0;
  for (u32 i = 0; i < script.function_count; ++i)
  {
    const LDKScriptFunction *f = &script.functions[i];
    if (!f->is_public || f->import_function_id) continue;
    bool exists = false;
    for (u32 j = 0; j < graph->function_count; ++j)
      if (graph->functions[j].import_function_id == f->id &&
          !strcmp(graph->functions[j].import_reference, reference)) exists = true;
    if (!exists) ++count;
  }
  if (!count) ldki_editor_log_warning(editor, "No new public functions to import.");
  else if (count >= UINT32_MAX - graph->next_id ||
      count > UINT32_MAX - graph->function_count ||
      !s_editor_schematics_reserve_functions(graph, graph->function_count + count))
    ldki_editor_log_error(editor, "Cannot allocate imported declarations.");
  else
  {
    for (u32 i = 0; i < script.function_count; ++i)
    {
      const LDKScriptFunction *f = &script.functions[i];
      if (!f->is_public || f->import_function_id) continue;
      bool exists = false;
      for (u32 j = 0; j < graph->function_count; ++j)
        if (graph->functions[j].import_function_id == f->id &&
            !strcmp(graph->functions[j].import_reference, reference)) exists = true;
      if (exists) continue;
      LDKScriptFunction *imported = &graph->functions[graph->function_count++];
      *imported = *f;
      imported->id = ++graph->next_id;
      imported->is_public = imported->is_final = false;
      imported->import_function_id = f->id;
      snprintf(imported->import_reference, sizeof(imported->import_reference),
          "%s", reference);
    }
    graph->dirty = true;
  }
  ldk_script_clear(&script);
}

static void s_editor_schematics_imports_show(LDKEditorContext *editor,
    LDKEditorSchematics *graph, LDKUIContext *ui, bool readonly)
{
  static bool expanded = true;
  LDKUIIcon icon = {0};
  icon.size = ldk_sizef(18.0f, 18.0f);
  icon.texture = ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.color = ui->theme.colors[LDK_UI_COLOR_ICON_TINT];
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_PLUS_BUTTON];
  s_editor_schematics_variable_header_begin(ui);
  expanded = ldk_ui_tree_node(ui, "Imports", expanded, 0, 0);
  ldk_ui_begin_disabled(ui, readonly);
  ldk_ui_set_next_size(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT),
      ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  if (ldk_ui_icon_button(ui, icon, NULL) && !readonly)
  {
    LDKAssetPath path = {0};
    expanded = true;
    if (s_editor_schematics_choose(editor, &path))
      s_editor_schematics_import_add(editor, graph, &path);
  }
  ldk_ui_end_disabled(ui);
  ldk_ui_end_horizontal(ui);
  if (!expanded) return;
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_DELETE];
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  for (u32 i = 0; i < graph->function_count; ++i)
  {
    LDKScriptFunction *f = &graph->functions[i];
    if (!f->import_function_id) continue;
    bool first = true, locked = readonly;
    for (u32 j = 0; j < graph->function_count; ++j)
    {
      LDKScriptFunction *other = &graph->functions[j];
      if (!other->import_function_id ||
          strcmp(other->import_reference, f->import_reference)) continue;
      if (j < i) first = false;
      if (s_editor_schematics_has_final_caller(graph, other->id)) locked = true;
    }
    if (!first) continue;
    LDKAssetPath path = {0};
    const char *label = source && ldk_asset_source_reference_resolve(source,
        f->import_reference, &path) ? path.buf : f->import_reference;
    ldk_ui_push_id_u32(ui, f->id);
    s_editor_schematics_variable_header_begin(ui);
    ldk_ui_tree_node_ex(ui, label, (LDKUIIcon){0}, false, 1, LDK_UI_TREE_NODE_LEAF);
    ldk_ui_begin_disabled(ui, locked);
    ldk_ui_set_next_size(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT),
        ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
    bool remove = ldk_ui_icon_button(ui, icon, NULL) && !locked;
    ldk_ui_end_disabled(ui);
    ldk_ui_end_horizontal(ui);
    ldk_ui_pop_id(ui);
    if (remove && ldk_os_dialog_show_yes_no(editor->window, "Remove import?",
        "Remove this import and all calls to its functions?"))
    {
      char reference[sizeof(f->import_reference)];
      snprintf(reference, sizeof(reference), "%s", f->import_reference);
      for (u32 j = graph->function_count; j > 0; --j)
        if (graph->functions[j - 1u].import_function_id &&
            !strcmp(graph->functions[j - 1u].import_reference, reference))
          s_editor_schematics_local_function_remove(graph, j - 1u);
      break;
    }
  }
}

/* Match the manifest written by ldk_script_sources, not the asset basename:
 * different directories can contain scripts with the same name. */
bool ldki_editor_schematics_codegen_unit_find(const XFSPath *directory,
    const XFSPath *source, char name[64])
{
  XFSPath manifest = {0};
  name[0] = 0;
  if (!directory->length || !source->length ||
      !x_fs_path(&manifest, directory->buf, "ldk_script_codegen_targets.txt"))
    return false;

  FILE *file = fopen(manifest.buf, "rb");
  if (!file)
    return false;

  char line[X_FS_PATH_MAX_LENGTH + 64u + 4u];
  bool found = false;
  while (fgets(line, sizeof(line), file))
  {
    /* Ignore an oversized record rather than treating its tail as a unit. */
    if (!strchr(line, '\n') && !feof(file))
    {
      int c;
      while ((c = fgetc(file)) != EOF && c != '\n')
      {
      }
      continue;
    }
    line[strcspn(line, "\r\n")] = 0;
    char *path = strchr(line, '\t');
    if (!path)
      continue;
    *path++ = 0;
    size_t name_length = strlen(line);
    if (!name_length || name_length > 63u ||
        line[strspn(line, "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                          "abcdefghijklmnopqrstuvwxyz_0123456789")])
      continue;

    XFSPath candidate = {0};
    if (!x_fs_path_set(&candidate, path))
      continue;
    x_fs_path_normalize(&candidate);
#ifdef _WIN32
    if (!x_slice_eq_ci(x_slice(candidate.buf), x_slice(source->buf)))
#else
    if (x_fs_path_compare(&candidate, source) != 0)
#endif
      continue;

    memcpy(name, line, name_length + 1u);
    found = true;
    break;
  }
  fclose(file);
  return found;
}

void ldki_editor_schematics_generated_c_open(LDKEditorContext *editor,
    const XFSPath *directory, const XFSPath *source)
{
  const LDKEditorFileAssociation *tool = ldki_editor_source_editor_get(editor);
  XFSPath output = {0};
  char name[64], filename[64u + sizeof(".c")];
  if (!tool)
  {
    ldki_editor_log_error(editor, "No Source Viewer configured.");
    return;
  }
  if (!ldki_editor_schematics_codegen_unit_find(directory, source, name))
  {
    ldki_editor_log_error(editor, "Generated C unit not found for the requested script.");
    return;
  }
  snprintf(filename, sizeof(filename), "%s.c", name);
  if (!x_fs_path(&output, directory->buf, filename) || !x_fs_path_is_file(&output))
  {
    ldki_editor_log_error(editor, "Generated C not found for the requested script.");
    return;
  }

  ldki_editor_external_program_launch(editor, tool, output.buf, 1u);
}

static void s_editor_schematics_generated_c_button(LDKEditorContext *editor,
    const LDKEditorSchematics *graph)
{
  XFSPath directory = {0}, source = {0};
  const char *config = editor->project.build_config.buf[0] ?
      editor->project.build_config.buf : LDK_PROJECT_DEFAULT_CONFIG;
  bool available = ldki_editor_source_editor_get(editor) &&
      editor->project.loaded && graph->path.length &&
      !editor->project_build.active &&
      editor->pending_project_action.type == LDK_EDITOR_PROJECT_ACTION_NONE &&
      editor->project.cmake_root_path.length &&
      editor->project.run_root_path.length &&
      x_fs_path(&directory, editor->project.cmake_root_path.buf,
          "scripts", "game", config) &&
      x_fs_path(&source, editor->project.run_root_path.buf, graph->path.buf);

  LDKUIContext *ui = &editor->ui;
  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  ldk_ui_set_next_disabled(ui, !available);
  if (ldk_ui_button(ui, "View Generated C") && available)
  {
    if (graph->dirty)
    {
      ldki_editor_log_warning(editor, "Save the script before viewing generated C.");
      return;
    }
    x_fs_path_normalize(&directory);
    x_fs_path_normalize(&source);
    if (!x_fs_path_is_file(&source))
    {
      ldki_editor_log_error(editor, "The script must be saved in the project runtree.");
      return;
    }

    /* A new asset (or a workspace without per-unit targets) needs configure.
     * A missing C output alone does not. */
    char name[64];
    bool configure = !ldki_editor_schematics_codegen_unit_find(
        &directory, &source, name);
    if (!ldki_editor_project_script_codegen_request(editor, &source, configure))
      ldki_editor_log_error(editor, "Could not request script C generation.");
  }
}

static void s_editor_schematics_sidebar_show(LDKEditorContext *editor,
    LDKEditorSchematics *graph, bool readonly)
{
  LDKUIContext *ui = &editor->ui;
  ldk_ui_begin_disabled(ui, readonly);
  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  if (ldk_ui_button(ui, "New") && s_editor_schematics_discard(editor))
  {
    s_editor_schematics_reset(graph);
  }
  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  if (ldk_ui_button(ui, "Open"))
  {
    LDKAssetPath path;
    if (s_editor_schematics_choose(editor, &path))
      s_editor_schematics_open(editor, path.buf, false);
  }
  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  if (ldk_ui_button(ui, "Save"))
    s_editor_schematics_save(editor, false);
  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  if (ldk_ui_button(ui, "Save As"))
    s_editor_schematics_save(editor, true);
  ldk_ui_end_disabled(ui);
  s_editor_schematics_generated_c_button(editor, graph);
  ldk_ui_horizontal_line(ui);
  static LDKUIPoint scroll;
  float height = s_editor_schematics_remaining_height(ui);
  if (height > 0.0f)
  {
    ldk_ui_set_next_height(ui, ldk_ui_px(height));
    scroll = ldk_ui_begin_scrollview(ui, scroll,
        LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED);
    for (u32 i = 0; i < graph->group_count; ++i)
    {
      LDKScriptGroup *group = &graph->groups[i];
      if (group->id != graph->view.selected_group) continue;
      ldk_ui_push_id_u32(ui, group->id);
      ldk_ui_begin_disabled(ui, readonly || s_editor_schematics_scope_final(graph));
      ldk_ui_label(ui, "Group title");
      if (ldk_ui_input_box(ui, group->title, sizeof(group->title)) & LDK_UI_INPUT_BOX_CHANGED)
        graph->dirty = true;
      ldk_ui_label(ui, "Group description");
      if (ldk_ui_input_box(ui, group->description, sizeof(group->description)) & LDK_UI_INPUT_BOX_CHANGED)
        graph->dirty = true;
      if (ldk_ui_button(ui, group->folded ? "Unfold group" : "Fold group"))
      {
        group->folded = !group->folded;
        graph->dirty = true;
      }
      if (ldk_ui_button(ui, "Ungroup"))
      {
        for (u32 n = 0; n < graph->node_count; ++n)
          if (graph->nodes[n].group_id == group->id) graph->nodes[n].group_id = 0;
        s_editor_schematics_groups_prune(graph);
      }
      ldk_ui_end_disabled(ui);
      ldk_ui_pop_id(ui);
      ldk_ui_horizontal_line(ui);
      break;
    }
    s_editor_schematics_imports_show(editor, graph, ui, readonly);
    s_editor_schematics_local_functions_show(editor, graph, ui, readonly);
    s_editor_schematics_variables_show(editor, graph, ui,
        readonly || s_editor_schematics_scope_final(graph));
    s_editor_schematics_events_show(graph, ui);
    ldk_ui_end_scrollview(ui);
  }
}

static u32 s_editor_schematics_region_insert(LDKEditorSchematics *graph,
    const LDKUIGraphNode *visible, u32 count, LDKUIPoint *position)
{
  u32 best = count, anchor = count;
  for (u32 i = 0; i < count; ++i)
  {
    const LDKUIGraphNode *r = &visible[i];
    if (r->region_hidden) continue;
    if (!r->region_parent && r->position.y <= position->y &&
        (anchor == count || r->position.y > visible[anchor].position.y)) anchor = i;
    if (!r->region || r->region_folded) continue;
    LDKUISize base = ldk_ui_graph_node_size(r);
    if (position->x >= s_regions_left(r) && position->x < s_regions_right(r) &&
        position->y >= r->position.y+base.h && position->y < r->position.y+r->region_height &&
        (best == count || r->region_depth > visible[best].region_depth)) best = i;
  }
  u32 chosen = best != count ? best : anchor;
  if (chosen != count)
  {
    u32 index = s_editor_schematics_index(graph,visible[chosen].id);
    position->x += graph->nodes[index].position.x - visible[chosen].position.x;
    position->y += graph->nodes[index].position.y - visible[chosen].position.y;
  }
  return best != count ? visible[best].id : 0;
}

static void s_editor_schematics_toolbar_show(LDKEditorContext *editor,
    LDKEditorSchematics *graph, bool readonly)
{
  LDKUIContext *ui = &editor->ui;
  float width = ui->current_layout->content_rect.w;
  float spacing = LDK_UI_DEFAULT_SPACING;
  float height = LDK_UI_DEFAULT_CONTROL_HEIGHT;
  bool active = readonly && ldk_script_scene_is_active(graph->path.buf);
  const char *status = active ? " [PLAY: compiled]" :
      readonly ? " [Not active]" : "";
  char title[sizeof(graph->path.buf) + 32];
  snprintf(title, sizeof(title), "%s%s%s", graph->path.length ? graph->path.buf : "Untitled.script",
      graph->dirty ? " *" : "", status);

  /* Keep the same controls on narrow docks, using a second row for actions. */
  bool separate_title = width < 330.0f;
  if (separate_title)
  {
    ldk_ui_set_next_height(ui, ldk_ui_px(height));
    ldk_ui_label(ui, title);
  }
  ldk_ui_set_next_height(ui, ldk_ui_px(height));
  ldk_ui_begin_horizontal(ui);
  float button_width = separate_title ? fmaxf(0.0f, (width - spacing) / 2.0f) : 100.0f;
  float delete_width = separate_title ? button_width : 128.0f;
  if (!separate_title)
  {
    ldk_ui_set_next_width(ui, ldk_ui_px(width - button_width - delete_width - 2.0f * spacing));
    ldk_ui_label(ui, title);
  }
  ldk_ui_begin_disabled(ui, readonly);
  ldk_ui_begin_disabled(ui, !s_editor_schematics_has_selection(graph) && !graph->view.selected_link);
  ldk_ui_set_next_width(ui, ldk_ui_px(delete_width));
  if (ldk_ui_button(ui, "Delete selected"))
    s_editor_schematics_delete(graph);
  ldk_ui_end_disabled(ui);
  ldk_ui_end_disabled(ui);
  ldk_ui_set_next_width(ui, ldk_ui_px(button_width));
  if (ldk_ui_button(ui, "Fit View"))
    graph->view.fit_requested = true;
  ldk_ui_end_horizontal(ui);

  ldk_ui_set_next_height(ui, ldk_ui_px(height));
  ldk_ui_begin_horizontal(ui);
  ldk_ui_begin_disabled(ui, readonly || !graph->node_count ||
      graph->view.interaction != LDK_UI_GRAPH_IDLE);
  float layout_width = fmaxf(0.0f, fminf(168.0f, (width - 2*spacing) / 3.0f));
  ldk_ui_begin_disabled(ui, s_schematics_regions_enabled);
  ldk_ui_set_next_width(ui, ldk_ui_px(layout_width));
  bool vertical = ldk_ui_button(ui, "Auto Layout V");
  ldk_ui_set_next_width(ui, ldk_ui_px(layout_width));
  bool horizontal = ldk_ui_button(ui, "Auto Layout H");
  ldk_ui_end_disabled(ui);
  ldk_ui_end_disabled(ui);
  ldk_ui_begin_disabled(ui, graph->view.interaction != LDK_UI_GRAPH_IDLE);
  ldk_ui_set_next_width(ui, ldk_ui_px(layout_width));
  if (ldk_ui_button(ui, s_schematics_regions_enabled ? "Regions: On" : "Regions: Off"))
  {
    s_schematics_regions_enabled = !s_schematics_regions_enabled;
    graph->view.fit_requested = true;
  }
  ldk_ui_end_disabled(ui);
  ldk_ui_end_horizontal(ui);
  if (vertical || horizontal)
  {
    s_editor_schematics_functions_refresh(graph);
    if (!s_editor_schematics_auto_layout(graph, vertical))
      ldki_editor_log_error(editor, "Cannot arrange graph nodes.");
    else if (!graph->view.box_selection)
      graph->horizontal_execution = !vertical;
  }
}

void ldki_editor_schematics_window_show(LDKEditor *opaque_editor, void *data)
{
  (void)data;
  LDKEditorContext *editor = (LDKEditorContext *)opaque_editor;
  LDKUIContext *ui = &editor->ui;
  LDKEditorSchematics *graph = &s_schematics;
  s_editor_schematics_project_sync(editor);
  if (!editor->project.loaded)
  {
    ldk_ui_label(ui, "Open a project to edit scripts.");
    return;
  }
  if (!ui->current_layout)
    return;

  s_editor_schematics_window_prepare(editor);
  bool readonly = editor->editor_state != LDK_EDITOR_STATE_STOPED;
  graph->editor = editor;
  graph->readonly = readonly;
  float width = ui->current_layout->content_rect.w;
  float height = s_editor_schematics_remaining_height(ui);
  if (width <= 0.0f || height <= 0.0f)
    return;

  if (!readonly && !s_editor_schematics_scope_final(graph) &&
      graph->view.interaction == LDK_UI_GRAPH_IDLE && ui->keyboard && ui->input_box_id == 0 &&
      ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_SCHEMATICS) &&
      (!ui->open_popups || x_array_ldk_ui_id_is_empty(ui->open_popups)) &&
      ldk_os_keyboard_key_down((LDKKeyboardState *)ui->keyboard, LDK_KEYCODE_DELETE))
  {
    s_editor_schematics_delete(graph);
  }

  /* Explicit dimensions avoid relying on the previous frame's measured
   * layout for the two columns, especially when docking or resizing. */
  ldk_ui_set_next_size(ui, ldk_ui_px(width), ldk_ui_px(height));
  ldk_ui_begin_horizontal(ui);
  float spacing = ui->current_layout->spacing;
  const float splitter_width = 8.0f;
  float available = fmaxf(0.0f, width - splitter_width - 2.0f * spacing);
  float min_sidebar = fminf(120.0f, available * 0.34f);
  float max_sidebar = fmaxf(min_sidebar, available - fminf(200.0f, available * 0.5f));
  float requested_sidebar = s_graph_sidebar_width > 0.0f ? s_graph_sidebar_width :
      fminf(276.0f, available * 0.34f);
  float sidebar_width = fminf(max_sidebar, fmaxf(min_sidebar, requested_sidebar));
  float canvas_width = available - sidebar_width;
  ldk_ui_set_next_size(ui, ldk_ui_px(sidebar_width), ldk_ui_px(height));
  ldk_ui_begin_vertical(ui);
  ldk_ui_push_id_cstr(ui, "script_sidebar");
  s_editor_schematics_sidebar_show(editor, graph, readonly);
  ldk_ui_pop_id(ui);
  ldk_ui_end_vertical(ui);

  ldk_ui_set_next_size(ui, ldk_ui_px(splitter_width), ldk_ui_px(height));
  float resized = ldk_ui_resize_handle_vertical(ui, sidebar_width,
      min_sidebar, max_sidebar);
  if (resized != sidebar_width)
    s_graph_sidebar_width = resized;

  ldk_ui_set_next_size(ui, ldk_ui_px(canvas_width), ldk_ui_px(height));
  ldk_ui_begin_vertical(ui);
  ldk_ui_push_id_cstr(ui, "script_canvas");
  readonly = readonly || s_editor_schematics_scope_final(graph);
  graph->readonly = readonly;
  s_editor_schematics_toolbar_show(editor, graph, readonly);
  float canvas_height = s_editor_schematics_remaining_height(ui);
  if (canvas_height > 0.0f)
  {
    graph->editor = editor;
    graph->readonly = readonly;
    ldk_ui_begin_disabled(ui, readonly);
    s_editor_schematics_functions_refresh(graph);
    ldk_ui_set_next_height(ui, ldk_ui_px(canvas_height));
    graph->view.window_flow_shortcuts = true;
    graph->view.inspect_disabled = s_editor_schematics_scope_final(graph);
    graph->view.mouse_window = editor->camera_navigation_captured ? NULL : editor->window;
    graph->view.mouse_scale = editor->ui_frame_scale;
    LDKUIGraphGroup *groups = graph->group_count ? x_arena_alloc(ui->frame_arena,
        (size_t)graph->group_count * sizeof(*groups)) : NULL;
    u32 visible_groups = 0;
    if (groups)
      for (u32 i = 0; i < graph->group_count; ++i)
        for (u32 n = 0; n < graph->node_count; ++n)
          if (graph->nodes[n].group_id == graph->groups[i].id &&
              graph->definitions[n].function_id == graph->active_function)
          {
            groups[visible_groups++] = (LDKUIGraphGroup){graph->groups[i].id, graph->groups[i].title,
                graph->groups[i].description, graph->groups[i].folded};
            break;
          }
    graph->view.groups = s_schematics_regions_enabled ? NULL : groups;
    graph->view.group_count = s_schematics_regions_enabled ? 0 : visible_groups;
    LDKUIGraphNode *visible = graph->nodes;
    LDKUIGraphLink *links = graph->links;
    u32 node_count = graph->node_count, link_count = graph->link_count;
    if (graph->function_count || s_schematics_regions_enabled)
    {
      visible = x_arena_alloc(ui->frame_arena, (size_t)node_count * sizeof(*visible));
      links = x_arena_alloc(ui->frame_arena, (size_t)link_count * sizeof(*links));
      node_count = link_count = 0;
      if (visible)
        for (u32 i = 0; i < graph->node_count; ++i)
          if (graph->definitions[i].function_id == graph->active_function) visible[node_count++] = graph->nodes[i];
      if (links && visible)
        for (u32 i = 0; i < graph->link_count; ++i)
        {
          u32 from = s_editor_schematics_index(graph, graph->links[i].from.node);
          if (from < graph->node_count && graph->definitions[from].function_id == graph->active_function)
            links[link_count++] = graph->links[i];
        }
    }
    bool regions = false;
    LDKUIPoint *projected = NULL;
    if (s_schematics_regions_enabled && node_count && visible && (links || !graph->link_count))
    {
      LDKScriptNodeKind *kinds = x_arena_alloc(ui->frame_arena, (size_t)node_count*sizeof(*kinds));
      u32 *manual = x_arena_alloc(ui->frame_arena, (size_t)node_count*sizeof(*manual));
      projected = x_arena_alloc(ui->frame_arena, (size_t)node_count*sizeof(*projected));
      if (kinds && manual && projected)
      {
        for (u32 i = 0; i < node_count; ++i)
        {
          u32 index = s_editor_schematics_index(graph,visible[i].id);
          kinds[i] = graph->definitions[index].kind;
          manual[i] = visible[i].region_manual_parent;
        }
        regions = s_regions_layout(visible,node_count,links,link_count,kinds,manual);
        if (regions)
        {
          for (u32 i = 0; i < node_count; ++i)
          {
            u32 index = s_editor_schematics_index(graph,visible[i].id);
            LDKUIGraphNode *node = &graph->nodes[index];
            if (!readonly && (node->position.x != visible[i].position.x || node->position.y != visible[i].position.y))
            {
              node->position = visible[i].position;
              graph->dirty = true;
            }
            node->region_parent = visible[i].region_parent;
            node->region_left = visible[i].region_left;
            node->region_width = visible[i].region_width;
            node->region_height = visible[i].region_height;
          }
          s_regions_project(visible,node_count);
          for (u32 i = 0; i < node_count; ++i) projected[i] = visible[i].position;
        }
      }
    }
    if (!regions && visible)
      for (u32 i = 0; i < node_count; ++i)
      {
        visible[i].region = false;
        visible[i].region_hidden = false;
        /* Classic mode must not move nodes as region subtrees. */
        if (visible != graph->nodes) visible[i].region_parent = 0;
      }
    /* The classic graph can be passed directly; clear only the presentation
       parent in this case, not the manual ownership hint/fold state. */
    if (!regions && visible == graph->nodes)
      for (u32 i = 0; i < node_count; ++i) visible[i].region_parent = 0;
    LDKUIGraphResult result = ldk_ui_graph_ex(ui, &graph->view, visible,
        node_count, links, link_count, s_editor_schematics_body,
        s_editor_schematics_pin_widget, s_editor_schematics_can_connect, graph);
    if (visible != graph->nodes && visible)
      for (u32 i = 0; i < node_count; ++i)
      {
        u32 index = s_editor_schematics_index(graph, visible[i].id);
        if (index >= graph->node_count) continue;
        LDKUIGraphNode *node = &graph->nodes[index];
        node->selected = visible[i].selected && !visible[i].region_hidden;
        if (regions)
        {
          if (!readonly && result.node_moved)
          {
            node->position.x += visible[i].position.x - projected[i].x;
            node->position.y += visible[i].position.y - projected[i].y;
          }
          if (result.region_toggle == node->id)
          {
            node->region_folded = !node->region_folded;
            if (node->region_folded)
            {
              for (u32 j = 0; j < node_count; ++j)
                if (s_regions_descendant(visible,node_count,j,node->id))
                {
                  u32 child = s_editor_schematics_index(graph,visible[j].id);
                  graph->nodes[child].selected = false;
                  if (graph->view.selected_node == visible[j].id) graph->view.selected_node = node->id;
                }
            }
          }
        }
        else node->position = visible[i].position;
      }
    LDKUIRect canvas_rect = ui->last_rect;
    LDKUIId canvas_id = ui->last_id;
    s_editor_schematics_apply_configuration(graph);
    if (result.group_changed && groups)
    {
      for (u32 i = 0; i < graph->group_count; ++i)
        for (u32 j = 0; j < visible_groups; ++j)
          if (graph->groups[i].id == groups[j].id) graph->groups[i].folded = groups[j].folded;
      graph->dirty = true;
    }
    graph->view.groups = NULL;
    graph->view.group_count = 0;
    if (result.node_moved)
      graph->dirty = true;
    if (!readonly && !regions && graph->view.interaction == LDK_UI_GRAPH_IDLE &&
        ui->focused_id == canvas_id && !ui->input_box_id && !ui->active_id && ui->keyboard &&
        (!ui->open_popups || x_array_ldk_ui_id_is_empty(ui->open_popups)) &&
        ldk_os_keyboard_key_is_pressed((LDKKeyboardState *)ui->keyboard, LDK_KEYCODE_CONTROL) &&
        ldk_os_keyboard_key_down((LDKKeyboardState *)ui->keyboard, LDK_KEYCODE_G))
    {
      if (!s_editor_schematics_group_selection(graph))
        ldki_editor_log_warning(editor, "Select ungrouped nodes to create a group.");
    }
    if (!readonly && (result.link_requested || result.execution_conflict) &&
        s_editor_schematics_can_connect(result.from, result.to, graph))
    {
      if (result.execution_conflict)
      {
        graph->pending_from = result.from;
        graph->pending_to = result.to;
        ldk_ui_open_popup(ui, S_SCHEMATICS_CONNECTION_POPUP_ID);
      }
      else if (!s_editor_schematics_append_link(graph, result.from, result.to))
        ldk_log_error("[Schematics] Cannot allocate link storage.\n");
    }
    ldk_ui_end_disabled(ui);
    s_editor_schematics_connection_popup(graph, ui, readonly);
    s_editor_schematics_pin_popup(graph, ui, result, readonly);
    s_editor_schematics_function_node_popup(graph, ui, result);
    /* Mutate the graph only after the pin widgets have finished rendering. */
    if (graph->entity_drop_pending)
    {
      LDKUIGraphPinRef target = graph->entity_drop_target;
      graph->entity_drop_pending = false;
      u32 node = s_editor_schematics_index(graph, target.node);
      if (!readonly && node < graph->node_count)
      {
        LDKUIPoint position = graph->nodes[node].position;
        position.x -= 280.0f;
        (void)s_editor_schematics_entity_getter(editor, graph, graph->entity_drop_value, position, target);
      }
    }
    /* A drop on the canvas creates a Get Variable node, not a name literal. */
    if (!readonly && graph->view.last_frame == ui->frame_index &&
        graph->view.interaction == LDK_UI_GRAPH_IDLE && ui->hot_id == canvas_id &&
        (!ui->open_popups || x_array_ldk_ui_id_is_empty(ui->open_popups)))
    {
      u32 payload_type;
      XSmallstr payload;
      LDKEntity entity = x_handle_null();
      if (s_editor_schematics_drop(ui, canvas_rect, &payload_type, &payload) &&
          payload_type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_ENTITY &&
          s_editor_schematics_entity_payload(&payload, &entity))
      {
        LDKPoint point = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
        float zoom = graph->view.zoom;
        LDKUIPoint position = {(point.x - canvas_rect.x - graph->view.pan.x) / zoom,
            (point.y - canvas_rect.y - graph->view.pan.y) / zoom};
        u32 parent = regions ? s_editor_schematics_region_insert(graph,visible,node_count,&position) : 0;
        u32 before = graph->node_count;
        (void)s_editor_schematics_entity_getter(editor, graph, entity, position, (LDKUIGraphPinRef){0});
        if (graph->node_count > before)
        {
          graph->nodes[before].region_manual_parent = parent;
          graph->nodes[before].region_parent = parent;
        }
      }
    }
    if (graph->view.last_frame == ui->frame_index)
    {
      bool was_open = graph->quick_add.opened;
      s_editor_schematics_quick_add_show(editor, graph, ui, readonly, canvas_rect, canvas_id);
      if (regions && !was_open && graph->quick_add.opened)
        graph->quick_add.region_parent = s_editor_schematics_region_insert(graph,visible,node_count,&graph->quick_add.position);
    }
    else
    {
      graph->quick_add.last_click_ticks = 0;
      graph->quick_add.click_pending = false;
    }
  }
  else
  {
    graph->quick_add.last_click_ticks = 0;
    graph->quick_add.click_pending = false;
  }
  ldk_ui_pop_id(ui);
  ldk_ui_end_vertical(ui);
  ldk_ui_end_horizontal(ui);
  if (graph->declaration_function)
  {
    char reference[sizeof(graph->declaration_reference)];
    snprintf(reference, sizeof(reference), "%s", graph->declaration_reference);
    u32 id = graph->declaration_function;
    graph->declaration_function = 0;
    if (s_editor_schematics_open(editor, reference, true))
    {
      if (s_editor_schematics_local_find(graph, id))
        s_editor_schematics_scope_set(graph, id);
      else ldki_editor_log_warning(editor, "Imported function no longer exists.");
    }
  }
}
