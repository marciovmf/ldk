#include "ldk_editor_graph.h"
#include "ldk_editor_console.h"
#include "ldk_editor_asset_field.h"
#include "ldk_editor_dock.h"
#include "ldk_editor_scene_ops.h"
#include <ldk_script.h>
#include <ldk_scene.h>
#include <module/ldk_asset_source.h>
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <module/ldk_ui_graph.h>
#include <stdio.h>
#include <string.h>

#define S_GRAPH_NODE_CAPACITY LDK_SCRIPT_NODE_CAPACITY
#define S_GRAPH_LINK_CAPACITY LDK_SCRIPT_LINK_CAPACITY
#define S_GRAPH_EXEC_COLOR 0xD6D6D6FFu
#define S_GRAPH_FLOAT_COLOR 0x75B5DBFFu
#define S_GRAPH_FUNCTION_PIN_CAPACITY (LDK_FUNCTION_PARAMETER_CAPACITY + LDK_FUNCTION_OUTPUT_CAPACITY + 2u)

static const LDKUIGraphPin s_start_pins[] = {
    {LDK_SCRIPT_PIN_EXEC_OUT, "Exec", S_GRAPH_EXEC_COLOR, true},
};
static const LDKUIGraphPin s_float_pins[] = {
    {LDK_SCRIPT_PIN_FLOAT_OUT, "Value", S_GRAPH_FLOAT_COLOR, true},
};
static const LDKUIGraphPin s_string_pins[] = {
    {LDK_SCRIPT_PIN_STRING_OUT, "Value", 0xD6A8E3FFu, true},
};
static const LDKUIGraphPin s_add_pins[] = {
    {LDK_SCRIPT_PIN_FLOAT_A, "A", S_GRAPH_FLOAT_COLOR, false},
    {LDK_SCRIPT_PIN_FLOAT_B, "B", S_GRAPH_FLOAT_COLOR, false},
    {LDK_SCRIPT_PIN_FLOAT_OUT, "Result", S_GRAPH_FLOAT_COLOR, true},
};
static const LDKUIGraphPin s_print_pins[] = {
    {LDK_SCRIPT_PIN_EXEC_IN, "Exec", S_GRAPH_EXEC_COLOR, false},
    {LDK_SCRIPT_PIN_EXEC_OUT, "Then", S_GRAPH_EXEC_COLOR, true},
    {LDK_SCRIPT_PIN_FLOAT_A, "Value", S_GRAPH_FLOAT_COLOR, false},
};

typedef struct LDKEditorGraphDemo
{
  LDKUIGraphState view;
  LDKUIGraphNode nodes[S_GRAPH_NODE_CAPACITY];
  LDKScriptNode definitions[S_GRAPH_NODE_CAPACITY];
  LDKUIGraphPin function_pins[S_GRAPH_NODE_CAPACITY][S_GRAPH_FUNCTION_PIN_CAPACITY];
  char function_labels[S_GRAPH_NODE_CAPACITY][S_GRAPH_FUNCTION_PIN_CAPACITY][160];
  LDKUIGraphLink links[S_GRAPH_LINK_CAPACITY];
  char values[S_GRAPH_NODE_CAPACITY][LDK_FUNCTION_STRING_CAPACITY];
  LDKScriptVariable variables[LDK_SCRIPT_VARIABLE_CAPACITY];
  u32 variable_count;
  char variable_titles[S_GRAPH_NODE_CAPACITY][LDK_SCRIPT_VARIABLE_NAME_CAPACITY + 8u];
  u32 node_count;
  u32 link_count;
  u32 next_id;
  bool initialized;
  bool dirty;
  LDKAssetPath path;
} LDKEditorGraphDemo;

static LDKEditorGraphDemo s_graph;
static float s_graph_sidebar_width;

static u32 s_editor_graph_index(LDKEditorGraphDemo *graph, u32 node_id)
{
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    if (graph->nodes[i].id == node_id)
      return i;
  }
  return graph->node_count;
}

static u32 s_editor_graph_variable_index(const LDKEditorGraphDemo *graph, u32 id)
{
  for (u32 i = 0; i < graph->variable_count; ++i)
    if (graph->variables[i].id == id) return i;
  return graph->variable_count;
}

static bool s_editor_graph_variable_referenced(const LDKEditorGraphDemo *graph, u32 id)
{
  for (u32 i = 0; i < graph->node_count; ++i)
    if (graph->definitions[i].variable_id == id) return true;
  return false;
}

static bool s_editor_graph_add(LDKEditorGraphDemo *graph,
    LDKScriptNodeKind kind, LDKUIPoint position)
{
  if ((u32)kind >= LDK_SCRIPT_NODE_COUNT || graph->node_count >= S_GRAPH_NODE_CAPACITY || graph->next_id >= UINT32_MAX - 1u)
    return false;
  u32 index = graph->node_count++;
  LDKUIGraphNode *node = &graph->nodes[index];
  *node = (LDKUIGraphNode){.id = ++graph->next_id,
      .position = position, .width = 180.0f};
  graph->values[index][0] = 0;
  graph->definitions[index] = (LDKScriptNode){.kind = kind};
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
  graph->view.selected_node = node->id;
  graph->view.selected_link = 0;
  return true;
}

static void s_editor_graph_reset(LDKEditorGraphDemo *graph)
{
  memset(graph, 0, sizeof(*graph));
  graph->view.zoom = 1.0f;
  graph->initialized = true;
  s_editor_graph_add(graph, LDK_SCRIPT_NODE_SCENE_START, (LDKUIPoint){20, 20});
  s_editor_graph_add(graph, LDK_SCRIPT_NODE_FLOAT, (LDKUIPoint){20, 145});
  s_editor_graph_add(graph, LDK_SCRIPT_NODE_ADD, (LDKUIPoint){270, 145});
  s_editor_graph_add(graph, LDK_SCRIPT_NODE_PRINT, (LDKUIPoint){520, 20});
  graph->view.selected_node = 0;
  graph->dirty = false;
}

static rgba32 s_editor_graph_type_color(LDKFunctionType type)
{
  switch (type)
  {
  case LDK_FUNCTION_VOID: return S_GRAPH_EXEC_COLOR;
  case LDK_FUNCTION_FLOAT: return S_GRAPH_FLOAT_COLOR;
  case LDK_FUNCTION_BOOL: return 0x8EC779FFu;
  case LDK_FUNCTION_U32: case LDK_FUNCTION_U64: return 0xBE99E0FFu;
  case LDK_FUNCTION_ENTITY: return 0xD4A45AFFu;
  case LDK_FUNCTION_I32: return 0xBE99E0FFu;
  case LDK_FUNCTION_VEC2: return 0x70A8D8FFu;
  case LDK_FUNCTION_VEC3: return 0x68C4BCFFu;
  case LDK_FUNCTION_VEC4: return 0x59B9A1FFu;
  case LDK_FUNCTION_QUAT: return 0xD6B775FFu;
  case LDK_FUNCTION_QUATDUAL: return 0xCFA070FFu;
  case LDK_FUNCTION_FLOAT_ARRAY: return 0x75B5DBFFu;
  case LDK_FUNCTION_QUAT_ARRAY: return 0xD6B775FFu;
  case LDK_FUNCTION_MAT2: case LDK_FUNCTION_MAT3: case LDK_FUNCTION_MAT4: return 0xB49AD9FFu;
  case LDK_FUNCTION_PREFAB: return 0xD49D82FFu;
  case LDK_FUNCTION_STRING: return 0xD6A8E3FFu;
  default: return S_GRAPH_FLOAT_COLOR;
  }
}

static const char *s_editor_graph_type_name(LDKFunctionType type)
{
  switch (type)
  {
  case LDK_FUNCTION_FLOAT: return "float";
  case LDK_FUNCTION_BOOL: return "bool";
  case LDK_FUNCTION_U32: return "u32";
  case LDK_FUNCTION_U64: return "u64";
  case LDK_FUNCTION_ENTITY: return "Entity";
  case LDK_FUNCTION_I32: return "i32";
  case LDK_FUNCTION_VEC2: return "Vec2";
  case LDK_FUNCTION_VEC3: return "Vec3";
  case LDK_FUNCTION_VEC4: return "Vec4";
  case LDK_FUNCTION_QUAT: return "Quat";
  case LDK_FUNCTION_QUATDUAL: return "QuatDual";
  case LDK_FUNCTION_FLOAT_ARRAY: return "float[]";
  case LDK_FUNCTION_QUAT_ARRAY: return "Quat[]";
  case LDK_FUNCTION_MAT2: return "Mat2";
  case LDK_FUNCTION_MAT3: return "Mat3";
  case LDK_FUNCTION_MAT4: return "Mat4";
  case LDK_FUNCTION_PREFAB: return "Prefab";
  case LDK_FUNCTION_STRING: return "String";
  default: return "";
  }
}

static bool s_editor_graph_pin_type(LDKEditorGraphDemo *graph, LDKUIGraphPinRef ref,
    bool output, LDKFunctionType *type)
{
  u32 i = s_editor_graph_index(graph, ref.node);
  return i < graph->node_count &&
      ldk_script_node_pin_type(&graph->definitions[i], ref.pin, output, type);
}

static rgba32 s_editor_graph_link_color(LDKEditorGraphDemo *graph, LDKUIGraphPinRef from)
{
  LDKFunctionType type;
  return s_editor_graph_pin_type(graph, from, true, &type) ?
      s_editor_graph_type_color(type) : S_GRAPH_EXEC_COLOR;
}

static bool s_editor_graph_pin_connected(const LDKEditorGraphDemo *graph, u32 node, u32 pin)
{
  for (u32 i = 0; i < graph->link_count; ++i)
    if (graph->links[i].to.node == node && graph->links[i].to.pin == pin) return true;
  return false;
}

static float s_editor_graph_widget_width(LDKFunctionType type)
{
  switch (type)
  {
  case LDK_FUNCTION_BOOL: return 30.0f;
  case LDK_FUNCTION_FLOAT: case LDK_FUNCTION_U32: case LDK_FUNCTION_I32: return 92.0f;
  case LDK_FUNCTION_U64: return 180.0f;
  case LDK_FUNCTION_VEC2: case LDK_FUNCTION_VEC3: case LDK_FUNCTION_VEC4:
  case LDK_FUNCTION_QUAT: return 180.0f;
  case LDK_FUNCTION_STRING: return 220.0f;
  case LDK_FUNCTION_FLOAT_ARRAY: case LDK_FUNCTION_QUAT_ARRAY: return 260.0f;
  default: return 0.0f;
  }
}

static void s_editor_graph_function_pin(LDKEditorGraphDemo *graph, u32 index,
    u32 id, const char *name, LDKFunctionType type, bool output)
{
  LDKUIGraphNode *node = &graph->nodes[index];
  u32 p = node->pin_count++;
  char *label = graph->function_labels[index][p];
  if (type == LDK_FUNCTION_VOID)
    snprintf(label, sizeof(graph->function_labels[index][p]), "%s", name);
  else
    snprintf(label, sizeof(graph->function_labels[index][p]), "%s (%s)", name,
        s_editor_graph_type_name(type));
  graph->function_pins[index][p] = (LDKUIGraphPin){id, label,
      s_editor_graph_type_color(type), output, 0.0f};
  if (!output && !s_editor_graph_pin_connected(graph, node->id, id))
    graph->function_pins[index][p].widget_width = s_editor_graph_widget_width(type);
}

/* Resolve on each draw; the editor never retains a pointer into game DLL
 * metadata across frames or hot reload. The labels are editor-owned. */
static void s_editor_graph_functions_refresh(LDKEditorGraphDemo *graph)
{
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    LDKScriptNode *definition = &graph->definitions[i];
    LDKUIGraphNode *node = &graph->nodes[i];
    if (definition->kind == LDK_SCRIPT_NODE_ADD || definition->kind == LDK_SCRIPT_NODE_PRINT)
    {
      const LDKUIGraphPin *pins = definition->kind == LDK_SCRIPT_NODE_ADD ? s_add_pins : s_print_pins;
      node->width = 320.0f;
      node->pin_count = 0;
      node->pins = graph->function_pins[i];
      for (u32 p = 0; p < 3u; ++p)
        s_editor_graph_function_pin(graph, i, pins[p].id, pins[p].label,
            pins[p].id <= LDK_SCRIPT_PIN_EXEC_OUT ? LDK_FUNCTION_VOID : LDK_FUNCTION_FLOAT, pins[p].output);
      continue;
    }
    const char *builtin = ldk_script_builtin_name(definition->kind);
    if (builtin)
    {
      node->title = builtin;
      if (definition->kind == LDK_SCRIPT_NODE_VARIABLE_GET || definition->kind == LDK_SCRIPT_NODE_VARIABLE_SET)
      {
        u32 v = s_editor_graph_variable_index(graph, definition->variable_id);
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
      node->pins = graph->function_pins[i];
      for (u32 direction = 0; direction < 2u; ++direction)
        for (u32 p = LDK_SCRIPT_PIN_EXEC_IN; p <= LDK_SCRIPT_PIN_EXEC_FALSE; ++p)
        {
          LDKFunctionType type;
          bool output = direction != 0;
          const char *name = ldk_script_builtin_pin_name(definition->kind, p, output);
          if (!name || !ldk_script_node_pin_type(definition, p, output, &type)) continue;
          s_editor_graph_function_pin(graph, i, p, name, type, output);
          float width = s_editor_graph_widget_width(type);
          if (!output && width > 0.0f && node->width < 280.0f + width)
            node->width = 280.0f + width;
        }
      continue;
    }
    if (definition->kind != LDK_SCRIPT_NODE_FUNCTION) continue;
    node->width = 320.0f;
    node->title = definition->function;
    node->pins = graph->function_pins[i];
    node->pin_count = 0;
    const LDKFunctionMeta *meta = ldk_script_node_function(definition);
    if (!meta)
    {
      node->title = "Unavailable function (signature changed)";
      continue;
    }
    if (!meta->pure)
    {
      s_editor_graph_function_pin(graph, i, LDK_SCRIPT_PIN_EXEC_IN, "Exec", LDK_FUNCTION_VOID, false);
      s_editor_graph_function_pin(graph, i, LDK_SCRIPT_PIN_EXEC_OUT, "Then", LDK_FUNCTION_VOID, true);
    }
    for (u32 p = 0; p < meta->parameter_count; ++p)
    {
      s_editor_graph_function_pin(graph, i, LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + p,
          meta->parameters[p].name, meta->parameters[p].type, false);
      float width = s_editor_graph_widget_width(meta->parameters[p].type);
      if (width > 0.0f && node->width < 280.0f + width)
        node->width = 280.0f + width;
    }
    if (meta->return_type != LDK_FUNCTION_VOID)
      s_editor_graph_function_pin(graph, i, LDK_SCRIPT_PIN_FUNCTION_RESULT, "Result", meta->return_type, true);
    for (u32 p = 0; p < meta->output_count; ++p)
      s_editor_graph_function_pin(graph, i, LDK_SCRIPT_PIN_FUNCTION_RESULT + p + 1u,
          meta->outputs[p].name, meta->outputs[p].type, true);
  }
}

static bool s_editor_graph_can_connect(
    LDKUIGraphPinRef from, LDKUIGraphPinRef to, void *user)
{
  LDKEditorGraphDemo *graph = user;
  LDKFunctionType from_type, to_type;
  if (graph->link_count >= S_GRAPH_LINK_CAPACITY || graph->next_id >= UINT32_MAX - 1u || from.node == to.node ||
      !s_editor_graph_pin_type(graph, from, true, &from_type) ||
      !s_editor_graph_pin_type(graph, to, false, &to_type) || from_type != to_type)
    return false;
  for (u32 i = 0; i < graph->link_count; ++i)
  {
    const LDKUIGraphLink *link = &graph->links[i];
    // Input pins accept one source; output pins can fan out.
    if (link->to.node == to.node && link->to.pin == to.pin)
      return false;
  }
  return true;
}

static void s_editor_graph_body(LDKUIContext *ui, LDKUIId id, u32 node_id,
    LDKUIRect rect, void *user)
{
  LDKEditorGraphDemo *graph = user;
  u32 i = s_editor_graph_index(graph, node_id);
  if (i == graph->node_count) return;
  u32 changed = 0;
  if (graph->definitions[i].kind == LDK_SCRIPT_NODE_FLOAT)
    changed = ldk_ui_widget_input_box_typed(ui, id, graph->values[i],
        32u, rect, LDK_UI_INPUT_TYPE_DECIMAL);
  else if (graph->definitions[i].kind == LDK_SCRIPT_NODE_STRING)
    changed = ldk_ui_widget_input_box(ui, id, graph->values[i],
        sizeof(graph->values[i]), rect);
  if (changed & LDK_UI_INPUT_BOX_CHANGED) graph->dirty = true;
}

static void s_editor_graph_pin_widget(LDKUIContext *ui, LDKUIId id,
    LDKUIGraphPinRef ref, LDKUIRect rect, void *user)
{
  LDKEditorGraphDemo *graph = user;
  u32 i = s_editor_graph_index(graph, ref.node);
  LDKFunctionType type;
  if (i >= graph->node_count || !s_editor_graph_pin_type(graph, ref, false, &type)) return;
  LDKScriptNode *node = &graph->definitions[i];
  u32 p = node->kind == LDK_SCRIPT_NODE_FUNCTION ? ref.pin - LDK_SCRIPT_PIN_FUNCTION_ARGUMENT :
      ref.pin == LDK_SCRIPT_PIN_FLOAT_B ? 1u : 0u;
  if (p >= LDK_FUNCTION_PARAMETER_CAPACITY) return;
  const char *fallback = ldk_script_literal_default(type);
  if (!fallback) return;
  char *buffer = type == LDK_FUNCTION_STRING ? node->string :
      type == LDK_FUNCTION_FLOAT_ARRAY ? node->float_array :
      type == LDK_FUNCTION_QUAT_ARRAY ? node->quat_array : node->literals[p];
  u32 capacity = (type == LDK_FUNCTION_STRING || type == LDK_FUNCTION_FLOAT_ARRAY ||
      type == LDK_FUNCTION_QUAT_ARRAY) ? LDK_FUNCTION_STRING_CAPACITY : LDK_SCRIPT_LITERAL_CAPACITY;
  if (type == LDK_FUNCTION_BOOL)
  {
    bool previous = strcmp(buffer, "true") == 0;
    bool value = ldk_ui_widget_toggle(ui, id, previous, rect);
    if (previous != value)
    {
      snprintf(buffer, capacity, "%s", value ? "true" : "false");
      graph->dirty = true;
    }
    return;
  }
  /* Empty numeric fields use their implicit default. Seed only before drawing,
   * and keep the edit buffer stable while the widget owns keyboard focus. */
  if (!buffer[0] && ui->input_box_id != id)
    snprintf(buffer, capacity, "%s", fallback);
  LDKUIInputType input_type = LDK_UI_INPUT_TYPE_TEXT;
  if (type == LDK_FUNCTION_FLOAT) input_type = LDK_UI_INPUT_TYPE_DECIMAL;
  else if (type == LDK_FUNCTION_I32) input_type = LDK_UI_INPUT_TYPE_INTEGER;
  else if (type == LDK_FUNCTION_U32 || type == LDK_FUNCTION_U64)
    input_type = LDK_UI_INPUT_TYPE_UNSIGNED_INTEGER;
  if (ldk_ui_widget_input_box_typed(ui, id, buffer, capacity, rect, input_type) & LDK_UI_INPUT_BOX_CHANGED)
    graph->dirty = true;
}

static void s_editor_graph_link_remove(LDKEditorGraphDemo *graph, u32 i)
{
  graph->dirty = true;
  --graph->link_count;
  memmove(&graph->links[i], &graph->links[i + 1],
      (graph->link_count - i) * sizeof(graph->links[0]));
}

static void s_editor_graph_delete(LDKEditorGraphDemo *graph)
{
  u32 node_id = graph->view.selected_node;
  u32 link_id = graph->view.selected_link;
  u32 index = s_editor_graph_index(graph, node_id);
  if (node_id && index < graph->node_count)
  {
    for (u32 i = graph->link_count; i > 0; --i)
    {
      LDKUIGraphLink *link = &graph->links[i - 1];
      if (link->from.node == node_id || link->to.node == node_id)
        s_editor_graph_link_remove(graph, i - 1);
    }
    graph->dirty = true;
    --graph->node_count;
    memmove(&graph->nodes[index], &graph->nodes[index + 1],
        (graph->node_count - index) * sizeof(graph->nodes[0]));
    memmove(&graph->definitions[index], &graph->definitions[index + 1],
        (graph->node_count - index) * sizeof(graph->definitions[0]));
    memmove(&graph->values[index], &graph->values[index + 1],
        (graph->node_count - index) * sizeof(graph->values[0]));
  }
  else if (link_id)
  {
    for (u32 i = 0; i < graph->link_count; ++i)
    {
      if (graph->links[i].id == link_id)
      {
        s_editor_graph_link_remove(graph, i);
        break;
      }
    }
  }
  graph->view.selected_node = 0;
  graph->view.selected_link = 0;
}

static bool s_editor_graph_spawn(LDKEditorGraphDemo *graph,
    LDKScriptNodeKind kind)
{
  float z = graph->view.zoom > 0.0f ? graph->view.zoom : 1.0f;
  float offset = (float)(graph->node_count % 8) * 18.0f;
  return s_editor_graph_add(graph, kind,
      (LDKUIPoint){(40.0f + offset - graph->view.pan.x) / z,
          (40.0f + offset - graph->view.pan.y) / z});
}

static void s_editor_graph_spawn_function(LDKEditorGraphDemo *graph,
    const LDKFunctionMeta *meta)
{
  if (!s_editor_graph_spawn(graph, LDK_SCRIPT_NODE_FUNCTION)) return;
  LDKScriptNode *definition = &graph->definitions[graph->node_count - 1u];
  snprintf(definition->function, sizeof(definition->function), "%s", meta->name);
  definition->signature = meta->signature;
}

/* The UI owns presentation only; the serialized graph is independent of UI. */
static XFSPath s_project_root;

static void s_editor_graph_project_sync(LDKEditorContext *editor)
{
  if (!editor->project.loaded ||
      x_fs_path_compare(&s_project_root, &editor->project.run_root_path) != 0)
  {
    memset(&s_graph, 0, sizeof(s_graph));
    s_project_root = editor->project.loaded ? editor->project.run_root_path : (XFSPath){0};
  }
  if (!s_graph.initialized) s_editor_graph_reset(&s_graph);
}

static bool s_editor_graph_discard(LDKEditorContext *editor)
{
  return !s_graph.dirty || ldk_os_dialog_show_yes_no(editor->window,
      "Unsaved script", "Discard unsaved script changes?");
}

static bool s_editor_graph_export(const LDKEditorGraphDemo *graph, LDKScript *script)
{
  memset(script, 0, sizeof(*script));
  script->node_count = graph->node_count;
  script->link_count = graph->link_count;
  script->variable_count = graph->variable_count;
  memcpy(script->variables, graph->variables, graph->variable_count * sizeof(graph->variables[0]));
  for (u32 i = 0; i < graph->node_count; ++i)
  {
    const LDKUIGraphNode *n = &graph->nodes[i];
    LDKScriptNode *out = &script->nodes[i];
    *out = graph->definitions[i];
    out->id = n->id;
    out->x = n->position.x;
    out->y = n->position.y;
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

static void s_editor_graph_import(LDKEditorGraphDemo *graph,
    const LDKScript *script, LDKAssetPath path)
{
  memset(graph, 0, sizeof(*graph));
  graph->initialized = true;
  graph->view.zoom = 1.0f;
  graph->path = path;
  u32 max_id = 0;
  graph->variable_count = script->variable_count;
  memcpy(graph->variables, script->variables, script->variable_count * sizeof(script->variables[0]));
  for (u32 i = 0; i < graph->variable_count; ++i)
    if (graph->variables[i].id > max_id) max_id = graph->variables[i].id;
  for (u32 i = 0; i < script->node_count; ++i)
  {
    const LDKScriptNode *n = &script->nodes[i];
    s_editor_graph_add(graph, n->kind, (LDKUIPoint){n->x, n->y});
    graph->nodes[i].id = n->id;
    graph->definitions[i] = *n;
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
        s_editor_graph_link_color(graph, (LDKUIGraphPinRef){l->from_node, l->from_pin})};
    if (l->id > max_id) max_id = l->id;
  }
  graph->next_id = max_id;
  graph->view.selected_node = 0;
  graph->dirty = false;
}

static bool s_editor_graph_extension(const char *path)
{
  size_t len = strlen(path);
  return len >= 7 && strcmp(path + len - 7, ".script") == 0;
}

static bool s_editor_graph_path(LDKEditorContext *editor, const XFSPath *path,
    LDKAssetPath *out)
{
  if (!s_editor_graph_extension(path->buf))
  {
    ldki_editor_log_error(editor, "Script files must have the .script extension.");
    return false;
  }
  return ldki_editor_asset_path_validate(editor, path, "Script",
      "Choose a .script inside the project runtree.", out);
}

static bool s_editor_graph_open(LDKEditorContext *editor, const char *reference)
{
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath path = {0};
  LDKScript script;
  LDKScriptResult result = {0};
  s_editor_graph_project_sync(editor);
  if (!source || !ldk_asset_source_reference_resolve(source, reference, &path) ||
      !s_editor_graph_extension(path.buf))
  {
    ldki_editor_log_error(editor, "Cannot resolve script asset.");
    return false;
  }
  if (!s_editor_graph_discard(editor)) return false;
  if (!ldk_script_load(path.buf, &script, &result))
  {
    ldki_editor_log_error(editor, result.error);
    return false;
  }
  s_editor_graph_import(&s_graph, &script, path);
  return true;
}

static bool s_editor_graph_choose(LDKEditorContext *editor, LDKAssetPath *path)
{
  XFSPath file = {0};
  return ldk_os_dialog_show_open_file(editor->window, "Open Script",
      "Scripts\0*.script\0\0", &file) && s_editor_graph_path(editor, &file, path);
}

static bool s_editor_graph_save(LDKEditorContext *editor, bool save_as)
{
  LDKAssetPath path = s_graph.path;
  XFSPath file = {0};
  LDKScript script;
  LDKScriptResult result = {0};
  if (!s_editor_graph_export(&s_graph, &script))
  {
    ldki_editor_log_error(editor, "Invalid Float constant in script.");
    return false;
  }
  if (save_as || !path.length)
  {
    if (!ldk_os_dialog_show_save_file_at(editor->window, "Save Script",
            "Scripts\0*.script\0\0", editor->project.run_root_path.buf, &file)) return false;
    if (!s_editor_graph_extension(file.buf) &&
        !x_fs_path_change_extension(&file, ".script")) return false;
    if (!s_editor_graph_path(editor, &file, &path)) return false;
  }
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetSourceFile existing;
  if (source && ldk_asset_source_find(source, path.buf, &existing) &&
      existing.origin == LDK_ASSET_SOURCE_ORIGIN_PACKAGE)
  {
    ldki_editor_log_error(editor, "Cannot overwrite a packaged script. Save As another path.");
    return false;
  }
  if (!x_fs_path(&file, editor->project.run_root_path.buf, path.buf) ||
      !ldk_script_save_file(file.buf, &script, &result))
  {
    ldki_editor_log_error(editor, result.error[0] ? result.error : "Invalid script path.");
    return false;
  }
  s_graph.path = path;
  s_graph.dirty = false;
  ldki_editor_log_info(editor, "Script saved.");
  return true;
}

static bool s_editor_graph_scene_can_edit(const LDKEditorContext *editor)
{
  return editor && editor->project.loaded &&
         editor->editor_state == LDK_EDITOR_STATE_STOPED &&
         editor->current_scene_path.length != 0;
}

static bool s_editor_graph_attach(LDKEditorContext *editor, LDKAssetPath path)
{
  if (!s_editor_graph_scene_can_edit(editor))
  {
    return false;
  }

  LDKSceneProperties properties = *ldk_scene_properties_get();
  properties.script = path;
  if (!ldk_scene_properties_set(&properties))
  {
    ldki_editor_log_error(editor, "Failed to update scene script association.");
    return false;
  }

  ldki_editor_scene_dirty_set(editor, true);
  return true;
}

bool ldki_editor_graph_scene_attach(LDKEditorContext *editor)
{
  LDKAssetPath path = {0};
  LDKScript script;
  LDKScriptResult result = {0};

  if (!s_editor_graph_scene_can_edit(editor) ||
      ldk_scene_properties_get()->script.length ||
      !s_editor_graph_choose(editor, &path))
  {
    return false;
  }

  if (!ldk_script_load(path.buf, &script, &result))
  {
    ldki_editor_log_error(editor, result.error);
    return false;
  }

  return s_editor_graph_attach(editor, path);
}

bool ldki_editor_graph_scene_detach(LDKEditorContext *editor)
{
  return s_editor_graph_scene_can_edit(editor) &&
         ldk_scene_properties_get()->script.length &&
         s_editor_graph_attach(editor, (LDKAssetPath){0});
}

bool ldki_editor_graph_scene_open(LDKEditorContext *editor)
{
  if (!s_editor_graph_scene_can_edit(editor))
  {
    return false;
  }

  LDKAssetPath reference = ldk_scene_properties_get()->script;
  LDKAssetPath path = {0};
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  if (!reference.length)
  {
    return false;
  }

  s_editor_graph_project_sync(editor);
  // Reopening the graph already being edited must not discard unsaved changes.
  if (!source ||
      !ldk_asset_source_reference_resolve(source, reference.buf, &path) ||
      !s_graph.path.length || strcmp(path.buf, s_graph.path.buf) != 0)
  {
    if (!s_editor_graph_open(editor, reference.buf))
    {
      return false;
    }
  }

  return ldki_editor_window_show(LDK_EDITOR_WINDOW_GRAPH);
}

static float s_editor_graph_remaining_height(const LDKUIContext *ui)
{
  const LDKUILayout *layout = ui->current_layout;
  return fmaxf(0.0f, layout->content_rect.y + layout->content_rect.h -
      layout->cursor.y);
}

static bool s_editor_graph_filter_matches(const char *name, const char *filter)
{
  if (!filter[0])
    return true;
  for (; *name; ++name)
  {
    const char *a = name;
    const char *b = filter;
    while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b))
    {
      ++a;
      ++b;
    }
    if (!*b)
      return true;
  }
  return false;
}

static bool s_editor_graph_variable_add(LDKEditorGraphDemo *graph)
{
  if (graph->variable_count >= LDK_SCRIPT_VARIABLE_CAPACITY || graph->next_id >= UINT32_MAX - 1u)
    return false;
  LDKScriptVariable *v = &graph->variables[graph->variable_count];
  *v = (LDKScriptVariable){.id = ++graph->next_id, .type = LDK_FUNCTION_FLOAT};
  for (u32 n = 1u;; ++n)
  {
    snprintf(v->name, sizeof(v->name), "Variable%u", n);
    bool exists = false;
    for (u32 i = 0; i < graph->variable_count; ++i)
      if (!strcmp(graph->variables[i].name, v->name)) exists = true;
    if (!exists) break;
  }
  snprintf(v->initial, sizeof(v->initial), "0.0");
  ++graph->variable_count;
  graph->dirty = true;
  return true;
}

static void s_editor_graph_spawn_variable(LDKEditorGraphDemo *graph,
    const LDKScriptVariable *v, bool setter)
{
  if (!s_editor_graph_spawn(graph, setter ? LDK_SCRIPT_NODE_VARIABLE_SET : LDK_SCRIPT_NODE_VARIABLE_GET)) return;
  LDKScriptNode *node = &graph->definitions[graph->node_count - 1u];
  node->variable_id = v->id;
  node->variable_type = v->type;
}

static void s_editor_graph_variables_show(LDKEditorGraphDemo *graph, LDKUIContext *ui, bool readonly)
{
  static bool expanded = true;
  expanded = ldk_ui_tree_node(ui, "Variables", expanded, 0, 0);
  if (!expanded) return;
  ldk_ui_begin_disabled(ui, readonly);
  ldk_ui_begin_disabled(ui, graph->variable_count >= LDK_SCRIPT_VARIABLE_CAPACITY);
  if (ldk_ui_button(ui, "+ Variable")) s_editor_graph_variable_add(graph);
  ldk_ui_end_disabled(ui);
  for (u32 i = 0; i < graph->variable_count;)
  {
    LDKScriptVariable *v = &graph->variables[i];
    ldk_ui_push_id_u32(ui, v->id);
    ldk_ui_label(ui, "Name");
    if (ldk_ui_input_box(ui, v->name, sizeof(v->name)) & LDK_UI_INPUT_BOX_CHANGED)
      graph->dirty = true;
    const char *types[LDK_FUNCTION_U64];
    for (u32 t = 0; t < LDK_FUNCTION_U64; ++t)
      types[t] = s_editor_graph_type_name((LDKFunctionType)(t + 1u));
    bool referenced = s_editor_graph_variable_referenced(graph, v->id);
    ldk_ui_begin_disabled(ui, referenced);
    ldk_ui_label(ui, "Type");
    u32 type = ldk_ui_combo_box(ui, types, LDK_FUNCTION_U64, (u32)v->type - 1u) + 1u;
    if (!readonly && !referenced && type <= LDK_FUNCTION_U64 && type != (u32)v->type)
    {
      v->type = (LDKFunctionType)type;
      const char *fallback = ldk_script_literal_default(v->type);
      snprintf(v->initial, sizeof(v->initial), "%s", fallback ? fallback : "");
      graph->dirty = true;
    }
    ldk_ui_end_disabled(ui);
    ldk_ui_label(ui, "Initial value");
    if (v->type == LDK_FUNCTION_BOOL)
    {
      bool previous = !strcmp(v->initial, "true");
      bool value = ldk_ui_toggle(ui, previous);
      if (previous != value)
      {
        snprintf(v->initial, sizeof(v->initial), "%s", value ? "true" : "false");
        graph->dirty = true;
      }
    }
    else if (ldk_script_literal_default(v->type))
    {
      LDKUIInputType input_type = LDK_UI_INPUT_TYPE_TEXT;
      if (v->type == LDK_FUNCTION_FLOAT) input_type = LDK_UI_INPUT_TYPE_DECIMAL;
      else if (v->type == LDK_FUNCTION_I32) input_type = LDK_UI_INPUT_TYPE_INTEGER;
      else if (v->type == LDK_FUNCTION_U32 || v->type == LDK_FUNCTION_U64)
        input_type = LDK_UI_INPUT_TYPE_UNSIGNED_INTEGER;
      if (ldk_ui_input_box_typed(ui, v->initial, sizeof(v->initial), input_type) & LDK_UI_INPUT_BOX_CHANGED)
        graph->dirty = true;
    }
    else ldk_ui_label(ui, v->type == LDK_FUNCTION_ENTITY || v->type == LDK_FUNCTION_PREFAB ? "None" : "Identity");
    ldk_ui_begin_horizontal(ui);
    ldk_ui_begin_disabled(ui, graph->node_count >= S_GRAPH_NODE_CAPACITY);
    if (ldk_ui_button(ui, "Get")) s_editor_graph_spawn_variable(graph, v, false);
    if (ldk_ui_button(ui, "Set")) s_editor_graph_spawn_variable(graph, v, true);
    ldk_ui_end_disabled(ui);
    ldk_ui_begin_disabled(ui, referenced);
    bool remove = ldk_ui_button(ui, "Delete") && !referenced && !readonly;
    ldk_ui_end_disabled(ui);
    ldk_ui_end_horizontal(ui);
    ldk_ui_pop_id(ui);
    ldk_ui_horizontal_line(ui);
    if (remove)
    {
      --graph->variable_count;
      memmove(v, v + 1, (graph->variable_count - i) * sizeof(*v));
      graph->dirty = true;
    }
    else ++i;
  }
  ldk_ui_end_disabled(ui);
}

static const char *s_editor_graph_builtin_label(LDKScriptNodeKind kind)
{
  switch (kind)
  {
  case LDK_SCRIPT_NODE_SCENE_START: return "On Scene Start";
  case LDK_SCRIPT_NODE_FLOAT: return "Float";
  case LDK_SCRIPT_NODE_STRING: return "String";
  case LDK_SCRIPT_NODE_ADD: return "Add";
  case LDK_SCRIPT_NODE_PRINT: return "Print";
  case LDK_SCRIPT_NODE_VARIABLE_GET: case LDK_SCRIPT_NODE_VARIABLE_SET: case LDK_SCRIPT_NODE_FUNCTION: return NULL;
  default: return ldk_script_builtin_name(kind);
  }
}

static const char *s_editor_graph_builtin_category(LDKScriptNodeKind kind)
{
  if (kind == LDK_SCRIPT_NODE_SCENE_START) return "Events";
  if (kind == LDK_SCRIPT_NODE_FLOAT || kind == LDK_SCRIPT_NODE_STRING) return "Constants";
  if (kind == LDK_SCRIPT_NODE_PRINT) return "Debug";
  if (kind >= LDK_SCRIPT_NODE_BRANCH) return "Flow";
  if (kind >= LDK_SCRIPT_NODE_I32_TO_FLOAT) return "Conversions";
  if (kind >= LDK_SCRIPT_NODE_AND) return "Logic";
  if (kind >= LDK_SCRIPT_NODE_FLOAT_EQUAL) return "Comparisons";
  return "Operators";
}

static const char *s_editor_graph_category(const LDKFunctionMeta *meta)
{
  return meta->category && meta->category[0] ? meta->category : "Functions";
}

/* Store names, never metadata pointers: game DLL catalogs can be reloaded. */
static bool s_editor_graph_group_open(LDKUIContext *ui, const char *name, bool filtering)
{
  static struct { char name[64]; bool open; } groups[128];
  static u32 count;
  u32 i = 0;
  while (i < count && strcmp(groups[i].name, name)) ++i;
  if (i == count && count < 128u)
  {
    snprintf(groups[count].name, sizeof(groups[count].name), "%s", name);
    ++count;
  }
  bool open = i < count ? groups[i].open : true;
  bool clicked = ldk_ui_tree_node(ui, name, filtering || open, 0, 0);
  if (!filtering && i < count) groups[i].open = clicked;
  return filtering || clicked;
}

static void s_editor_graph_catalog_show(LDKEditorGraphDemo *graph,
    LDKUIContext *ui, bool readonly)
{
  static char filter[128];
  static LDKUIPoint scroll;
  static const char *builtin_groups[] = {"Events", "Constants", "Debug", "Flow", "Operators", "Comparisons", "Logic", "Conversions"};
  u32 matches = 0;
  ldk_ui_label(ui, "Nodes / Variables");
  if (ldk_ui_input_box(ui, filter, sizeof(filter)) & LDK_UI_INPUT_BOX_CHANGED)
    scroll = (LDKUIPoint){0};
  float height = s_editor_graph_remaining_height(ui);
  if (height <= 0.0f) return;
  ldk_ui_set_next_height(ui, ldk_ui_px(height));
  scroll = ldk_ui_begin_scrollview(ui, scroll, LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED);
  s_editor_graph_variables_show(graph, ui, readonly);
  ldk_ui_horizontal_line(ui);
  ldk_ui_push_id_cstr(ui, "builtin_nodes");
  for (u32 g = 0; g < sizeof(builtin_groups) / sizeof(builtin_groups[0]); ++g)
  {
    const char *category = builtin_groups[g];
    bool category_match = s_editor_graph_filter_matches(category, filter);
    u32 group_matches = 0;
    for (u32 k = 0; k < LDK_SCRIPT_NODE_COUNT; ++k)
    {
      const char *name = s_editor_graph_builtin_label((LDKScriptNodeKind)k);
      if (name && !strcmp(category, s_editor_graph_builtin_category((LDKScriptNodeKind)k)) &&
          (category_match || s_editor_graph_filter_matches(name, filter))) ++group_matches;
    }
    if (!group_matches) continue;
    matches += group_matches;
    ldk_ui_push_id_cstr(ui, category);
    if (s_editor_graph_group_open(ui, category, filter[0] != 0))
    {
      ldk_ui_begin_disabled(ui, readonly || graph->node_count >= S_GRAPH_NODE_CAPACITY);
      for (u32 k = 0; k < LDK_SCRIPT_NODE_COUNT; ++k)
      {
        const char *name = s_editor_graph_builtin_label((LDKScriptNodeKind)k);
        if (!name || strcmp(category, s_editor_graph_builtin_category((LDKScriptNodeKind)k)) ||
            (!category_match && !s_editor_graph_filter_matches(name, filter))) continue;
        ldk_ui_push_id_u32(ui, k);
        if (ldk_ui_tree_node_ex(ui, name, (LDKUIIcon){0}, false, 1,
                LDK_UI_TREE_NODE_LEAF) & LDK_UI_TREE_NODE_RESULT_CLICKED)
          s_editor_graph_spawn(graph, (LDKScriptNodeKind)k);
        ldk_ui_pop_id(ui);
      }
      ldk_ui_end_disabled(ui);
    }
    ldk_ui_pop_id(ui);
  }
  ldk_ui_pop_id(ui);
  ldk_ui_push_id_cstr(ui, "native_functions");
  u32 count = ldk_function_metadata_count();
  for (u32 i = 0; i < count; ++i)
  {
    const LDKFunctionMeta *meta = ldk_function_metadata_get(i);
    if (!meta) continue;
    const char *category = s_editor_graph_category(meta);
    bool seen = false;
    for (u32 j = 0; j < i; ++j)
    {
      const LDKFunctionMeta *other = ldk_function_metadata_get(j);
      if (other && !strcmp(category, s_editor_graph_category(other))) { seen = true; break; }
    }
    if (seen) continue;
    bool category_match = s_editor_graph_filter_matches(category, filter);
    u32 group_matches = 0;
    for (u32 j = i; j < count; ++j)
    {
      const LDKFunctionMeta *other = ldk_function_metadata_get(j);
      if (other && !strcmp(category, s_editor_graph_category(other)) &&
          (category_match || s_editor_graph_filter_matches(other->name, filter))) ++group_matches;
    }
    if (!group_matches) continue;
    matches += group_matches;
    ldk_ui_push_id_cstr(ui, category);
    if (s_editor_graph_group_open(ui, category, filter[0] != 0))
    {
      ldk_ui_begin_disabled(ui, readonly || graph->node_count >= S_GRAPH_NODE_CAPACITY);
      for (u32 j = i; j < count; ++j)
      {
        const LDKFunctionMeta *other = ldk_function_metadata_get(j);
        if (!other || strcmp(category, s_editor_graph_category(other)) ||
            (!category_match && !s_editor_graph_filter_matches(other->name, filter))) continue;
        ldk_ui_push_id_cstr(ui, other->name);
        if (ldk_ui_tree_node_ex(ui, other->name, (LDKUIIcon){0}, false, 1,
                LDK_UI_TREE_NODE_LEAF) & LDK_UI_TREE_NODE_RESULT_CLICKED)
          s_editor_graph_spawn_function(graph, other);
        ldk_ui_pop_id(ui);
      }
      ldk_ui_end_disabled(ui);
    }
    ldk_ui_pop_id(ui);
  }
  ldk_ui_pop_id(ui);
  if (!matches) ldk_ui_label(ui, "No matching nodes");
  ldk_ui_end_scrollview(ui);
}

static void s_editor_graph_sidebar_show(LDKEditorContext *editor,
    LDKEditorGraphDemo *graph, bool readonly)
{
  LDKUIContext *ui = &editor->ui;
  ldk_ui_begin_disabled(ui, readonly);
  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  if (ldk_ui_button(ui, "New") && s_editor_graph_discard(editor))
  {
    memset(graph, 0, sizeof(*graph));
    graph->initialized = true;
    graph->view.zoom = 1.0f;
    s_editor_graph_add(graph, LDK_SCRIPT_NODE_SCENE_START, (LDKUIPoint){20, 20});
  }
  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  if (ldk_ui_button(ui, "Open"))
  {
    LDKAssetPath path;
    if (s_editor_graph_choose(editor, &path))
      s_editor_graph_open(editor, path.buf);
  }
  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  if (ldk_ui_button(ui, "Save As"))
    s_editor_graph_save(editor, true);
  ldk_ui_end_disabled(ui);
  ldk_ui_horizontal_line(ui);
  s_editor_graph_catalog_show(graph, ui, readonly);
}

static void s_editor_graph_toolbar_show(LDKEditorContext *editor,
    LDKEditorGraphDemo *graph, bool readonly)
{
  LDKUIContext *ui = &editor->ui;
  float width = ui->current_layout->content_rect.w;
  float spacing = LDK_UI_DEFAULT_SPACING;
  float height = LDK_UI_DEFAULT_CONTROL_HEIGHT;
  char title[sizeof(graph->path.buf) + 4];
  snprintf(title, sizeof(title), "%s%s", graph->path.length ? graph->path.buf : "Untitled.script",
      graph->dirty ? " *" : "");

  /* Keep the same controls on narrow docks, using a second row for actions. */
  bool separate_title = width < 440.0f;
  if (separate_title)
  {
    ldk_ui_set_next_height(ui, ldk_ui_px(height));
    ldk_ui_label(ui, title);
  }
  ldk_ui_set_next_height(ui, ldk_ui_px(height));
  ldk_ui_begin_horizontal(ui);
  float button_width = separate_title ? fmaxf(0.0f, (width - 2.0f * spacing) / 3.0f) : 100.0f;
  float delete_width = separate_title ? button_width : 128.0f;
  if (!separate_title)
  {
    ldk_ui_set_next_width(ui, ldk_ui_px(width - 2.0f * button_width - delete_width - 3.0f * spacing));
    ldk_ui_label(ui, title);
  }
  ldk_ui_begin_disabled(ui, readonly);
  ldk_ui_set_next_width(ui, ldk_ui_px(button_width));
  if (ldk_ui_button(ui, "Save"))
    s_editor_graph_save(editor, false);
  ldk_ui_begin_disabled(ui, !graph->view.selected_node && !graph->view.selected_link);
  ldk_ui_set_next_width(ui, ldk_ui_px(delete_width));
  if (ldk_ui_button(ui, "Delete selected"))
    s_editor_graph_delete(graph);
  ldk_ui_end_disabled(ui);
  ldk_ui_set_next_width(ui, ldk_ui_px(button_width));
  if (ldk_ui_button(ui, "Reset view"))
  {
    graph->view.pan = (LDKUIPoint){0};
    graph->view.zoom = 1.0f;
  }
  ldk_ui_end_disabled(ui);
  ldk_ui_end_horizontal(ui);
}

void ldki_editor_graph_window_show(LDKEditor *opaque_editor, void *data)
{
  (void)data;
  LDKEditorContext *editor = (LDKEditorContext *)opaque_editor;
  LDKUIContext *ui = &editor->ui;
  LDKEditorGraphDemo *graph = &s_graph;
  s_editor_graph_project_sync(editor);
  if (!editor->project.loaded)
  {
    ldk_ui_label(ui, "Open a project to edit scripts.");
    return;
  }
  if (!ui->current_layout)
    return;

  bool readonly = editor->editor_state != LDK_EDITOR_STATE_STOPED;
  float width = ui->current_layout->content_rect.w;
  float height = s_editor_graph_remaining_height(ui);
  if (width <= 0.0f || height <= 0.0f)
    return;

  if (!readonly && graph->view.interaction == LDK_UI_GRAPH_IDLE &&
      ui->keyboard && ui->input_box_id == 0 &&
      ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_GRAPH) &&
      (!ui->open_popups || x_array_ldk_ui_id_is_empty(ui->open_popups)) &&
      ldk_os_keyboard_key_down((LDKKeyboardState *)ui->keyboard, LDK_KEYCODE_DELETE))
  {
    s_editor_graph_delete(graph);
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
  s_editor_graph_sidebar_show(editor, graph, readonly);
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
  s_editor_graph_toolbar_show(editor, graph, readonly);
  float canvas_height = s_editor_graph_remaining_height(ui);
  if (canvas_height > 0.0f)
  {
    ldk_ui_begin_disabled(ui, readonly);
    s_editor_graph_functions_refresh(graph);
    ldk_ui_set_next_height(ui, ldk_ui_px(canvas_height));
    LDKUIGraphResult result = ldk_ui_graph_ex(ui, &graph->view, graph->nodes,
        graph->node_count, graph->links, graph->link_count, s_editor_graph_body,
        s_editor_graph_pin_widget, s_editor_graph_can_connect, graph);
    if (result.node_moved)
      graph->dirty = true;
    if (result.link_requested &&
        s_editor_graph_can_connect(result.from, result.to, graph))
    {
      graph->dirty = true;
      graph->links[graph->link_count++] = (LDKUIGraphLink){
          .id = ++graph->next_id, .from = result.from, .to = result.to,
          .color = s_editor_graph_link_color(graph, result.from)};
    }
    ldk_ui_end_disabled(ui);
  }
  ldk_ui_pop_id(ui);
  ldk_ui_end_vertical(ui);
  ldk_ui_end_horizontal(ui);
}
