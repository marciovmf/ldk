#include "ldk.h"
#include <ldk_profiler.h>
#include <ldk_material_asset.h>
#include "ldk_editor_internal.h"
#include "ldk_editor_console.h"
#include "ldk_editor_search.h"
#include "ldk_editor_hierarchy_viewer.h"
#include "schematics/ldk_editor_schematics.h"
#include "scene/ldk_editor_scene_ops.h"
#include <component/ldk_transform.h>
#include <module/ldk_scenegraph.h>
#include <module/ldk_scene_manager.h>
#include <module/ldk_asset_source.h>
#include "ldk_ui_drag_n_drop.h"
#include <inttypes.h> // for PRIu64
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LDK_EDITOR_HIERARCHY_ICON_SIZE 18

typedef struct LDKEditorHierarchyDropTarget
{
  LDKEntity entity;
  bool detach;
  bool valid;
} LDKEditorHierarchyDropTarget;

static u64 s_editor_entity_id(LDKEntity entity)
{
  u64 id = 0;
  size_t copy_size = sizeof(entity) < sizeof(id) ? sizeof(entity) : sizeof(id);
  memcpy(&id, &entity, copy_size);
  return id;
}

static bool s_editor_hierarchy_node_pressed(LDKUIContext *ui, LDKUIId id)
{
  return ui != NULL && ui->mouse != NULL && ui->active_id == id &&
         ldk_os_mouse_button_down(
             (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
}

static bool s_editor_hierarchy_node_drop(LDKUIContext *ui, LDKUIId id)
{
  return ui != NULL && ui->mouse != NULL && ui->active_id != 0 &&
         ui->active_id != id && ui->hot_id == id &&
         ldk_os_mouse_button_up(
             (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
}

static bool s_editor_hierarchy_window_empty_drop(LDKUIContext *ui)
{
  return ui != NULL && ui->mouse != NULL && ui->current_window != NULL &&
         ui->active_id != 0 && ui->hot_id == 0 &&
         ui->hovered_window_id == ui->current_window->id &&
         ldk_os_mouse_button_up(
             (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
}

static bool s_editor_hierarchy_scripts_can_edit(const LDKEditorContext *editor)
{
  return editor != NULL && editor->project.loaded &&
         editor->editor_state == LDK_EDITOR_STATE_STOPED &&
         editor->current_scene_path.length != 0;
}

static void s_editor_hierarchy_entity_payload_set(LDKEntity entity)
{
  XSmallstr payload = {0};

  x_smallstr_format(
      &payload, "%" PRIu32 ":%" PRIu32, entity.index, entity.version);
  ldk_ui_drag_n_drop_payload_set(
      LDK_EDITOR_DRAG_N_DROP_PAYLOAD_ENTITY, &payload);
}

static bool s_editor_hierarchy_entity_payload_parse(
    const XSmallstr *payload, LDKEntity *out_entity)
{
  LDKEntity entity = x_handle_null();

  if (payload == NULL || out_entity == NULL ||
      sscanf(payload->buf, "%" SCNu32 ":%" SCNu32, &entity.index,
          &entity.version) != 2)
  {
    return false;
  }

  *out_entity = entity;
  return true;
}

static void s_editor_hierarchy_drop_commit(LDKEditorContext *editor,
    LDKECS *ecs, const LDKEditorHierarchyDropTarget *target)
{
  XSmallstr payload = {0};
  LDKEntity source = x_handle_null();
  u32 type = 0;

  if (ecs == NULL || target == NULL || !target->valid ||
      !ldk_ui_drag_n_drop_payload_get_and_remove(&type, &payload) ||
      type != LDK_EDITOR_DRAG_N_DROP_PAYLOAD_ENTITY ||
      !s_editor_hierarchy_entity_payload_parse(&payload, &source))
  {
    return;
  }

  if (!ldk_entity_is_alive(&ecs->entity, source))
  {
    return;
  }

  if (target->detach)
  {
    const LDKTransform *transform =
        ldk_entity_transform_get_const(&ecs->entity, &ecs->component, source);
    if (transform && !x_handle_is_null(transform->parent) &&
        ldk_scenegraph_detach(source))
    {
      ldki_editor_scene_dirty_set(editor, true);
    }
    return;
  }

  if ((source.index == target->entity.index &&
          source.version == target->entity.version) ||
      !ldk_entity_is_alive(&ecs->entity, target->entity))
  {
    return;
  }

  const LDKTransform *transform =
      ldk_entity_transform_get_const(&ecs->entity, &ecs->component, source);
  if (transform && !ldki_editor_entity_equal(transform->parent, target->entity) &&
      ldk_scenegraph_set_parent(source, target->entity))
  {
    ldki_editor_scene_dirty_set(editor, true);
  }
}

bool ldki_editor_entity_equal(LDKEntity a, LDKEntity b)
{
  return memcmp(&a, &b, sizeof(a)) == 0;
}

bool ldki_editor_selected_entity_get(
    LDKEditorContext *editor, LDKECS *ecs, LDKEntity *out_entity)
{
  if (!editor || !ecs ||
      !ldk_entity_is_alive(&ecs->entity, editor->selected_entity))
  {
    if (editor)
    {
      editor->selected_entity = x_handle_null();
    }
    return false;
  }

  if (out_entity)
  {
    *out_entity = editor->selected_entity;
  }
  return true;
}

static void s_editor_entity_display_name(
    const LDKEntityInfo *info, LDKEntity entity, char *out, size_t out_size)
{
  const char *name = NULL;

#if defined(_DEBUG) || defined(LDK_EDITOR)
  if (info && info->name[0] != 0)
  {
    name = (const char *)info->name;
  }
#endif

  if (name)
  {
    snprintf(out, out_size, "%s", name);
  }
  else
  {
    snprintf(out, out_size, "Entity 0x%016" PRIx64, s_editor_entity_id(entity));
  }
}

static bool s_editor_hierarchy_initialize(LDKEditorContext *editor)
{
  if (editor->hierarchy_expanded_entities == NULL)
  {
    editor->hierarchy_expanded_entities = x_array_create(sizeof(LDKEntity), 32);
  }

  return editor->hierarchy_expanded_entities != NULL;
}

static i32 s_editor_hierarchy_expanded_index(
    LDKEditorContext *editor, LDKEntity entity)
{
  if (editor->hierarchy_expanded_entities == NULL)
  {
    return -1;
  }

  for (u32 i = 0; i < x_array_count(editor->hierarchy_expanded_entities); ++i)
  {
    LDKEntity *expanded = x_array_get(editor->hierarchy_expanded_entities, i);
    if (expanded != NULL && ldki_editor_entity_equal(*expanded, entity))
    {
      return (i32)i;
    }
  }

  return -1;
}

static bool s_editor_hierarchy_expanded_get(
    LDKEditorContext *editor, LDKEntity entity)
{
  return s_editor_hierarchy_expanded_index(editor, entity) >= 0;
}

static void s_editor_hierarchy_expanded_set(
    LDKEditorContext *editor, LDKEntity entity, bool expanded)
{
  i32 index = s_editor_hierarchy_expanded_index(editor, entity);

  if (expanded)
  {
    if (index < 0)
    {
      x_array_add(editor->hierarchy_expanded_entities, &entity);
    }
    return;
  }

  if (index >= 0)
  {
    x_array_delete_at(editor->hierarchy_expanded_entities, (u32)index);
  }
}

bool ldki_editor_entity_select(LDKEditorContext *editor, LDKEntity entity)
{
  if (!editor || !ldk_ecs_entity_is_alive(entity)) return false;
  editor->selected_entity = entity;
  editor->selected_system_id = 0;
  editor->selected_script = (LDKAssetPath){0};
  editor->scene_properties_selected = false;
  editor->selected_material_file = (XFSPath){0};
  editor->selected_material_asset = ldk_asset_material_null();
  if (s_editor_hierarchy_initialize(editor))
  {
    LDKEntity parent = ldk_scenegraph_get_parent(entity);
    while (!x_handle_is_null(parent) && ldk_ecs_entity_is_alive(parent))
    {
      s_editor_hierarchy_expanded_set(editor, parent, true);
      parent = ldk_scenegraph_get_parent(parent);
    }
  }
  return true;
}

bool ldki_editor_entity_add(
    LDKEditorContext *editor, LDKECS *ecs)
{
  LDKEntity entity;

  if (!ecs || !ldki_editor_scene_entities_can_edit(editor))
  {
    return false;
  }

  entity = ldk_ecs_entity_create();
  if (x_handle_is_null(entity))
  {
    ldki_editor_log_error(editor, "Failed to create entity.");
    return false;
  }

  if (!ldk_ecs_entity_name_set(entity, "Entity"))
  {
    ldki_editor_log_warning(editor, "Failed to name new entity.");
  }

  editor->selected_entity = entity;
  editor->selected_system_id = 0;
  editor->selected_script = (LDKAssetPath){0};
  editor->scene_properties_selected = false;
  if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
  {
    ldki_editor_scene_dirty_set(editor, true);
  }
  return true;
}

static void s_editor_hierarchy_entity_destroy_subtree(
    LDKEditorContext *editor, LDKECS *ecs, LDKEntity entity)
{
  const LDKTransform *transform =
      ldk_entity_transform_get_const(&ecs->entity, &ecs->component, entity);
  LDKEntity child =
      transform != NULL ? transform->first_child : x_handle_null();

  while (!x_handle_is_null(child))
  {
    const LDKTransform *child_transform =
        ldk_entity_transform_get_const(&ecs->entity, &ecs->component, child);
    LDKEntity next_sibling = child_transform != NULL
                                 ? child_transform->next_sibling
                                 : x_handle_null();

    s_editor_hierarchy_entity_destroy_subtree(editor, ecs, child);
    child = next_sibling;
  }

  s_editor_hierarchy_expanded_set(editor, entity, false);
  ldk_ecs_entity_destroy(entity);
}

static bool s_editor_hierarchy_entity_remove(
    LDKEditorContext *editor, LDKECS *ecs, LDKEntity entity)
{
  if (!ecs || !ldki_editor_scene_entities_can_edit(editor) ||
      !ldk_entity_is_alive(&ecs->entity, entity) ||
      ldk_entity_internal_flags_has(
          &ecs->entity, entity, LDK_ENTITY_INTERNAL_EDITOR))
  {
    return false;
  }

  s_editor_hierarchy_entity_destroy_subtree(editor, ecs, entity);
  if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
  {
    ldki_editor_scene_dirty_set(editor, true);
  }
  if (!x_handle_is_null(editor->selected_entity) &&
      !ldk_entity_is_alive(&ecs->entity, editor->selected_entity))
  {
    editor->selected_entity = x_handle_null();
    editor->selected_system_id = 0;
  }
  return true;
}

bool ldki_editor_selected_entity_remove(
    LDKEditorContext *editor, LDKECS *ecs)
{
  LDKEntity entity;

  if (!editor || !ecs || !ldki_editor_selected_entity_get(editor, ecs, &entity))
  {
    return false;
  }

  return s_editor_hierarchy_entity_remove(editor, ecs, entity);
}

static void s_editor_hierarchy_row_begin(LDKUIContext *ui)
{
  ldk_ui_begin_horizontal(ui);
  float width = ui->current_layout->content_rect.w -
                LDK_UI_DEFAULT_CONTROL_HEIGHT - LDK_UI_DEFAULT_SPACING -
                LDK_UI_DEFAULT_PADDING;
  ldk_ui_set_next_width(ui, ldk_ui_px(width > 0.0f ? width : 0.0f));
}

static void s_editor_hierarchy_entity_draw(LDKEditorContext *editor,
    LDKECS *ecs, LDKEntity entity, u32 depth, LDKEntity *selected_entity,
    bool *has_selection, LDKEditorHierarchyDropTarget *drop_target,
    LDKEntity *remove_entity)
{
  if (ldk_entity_internal_flags_has(
          &ecs->entity, entity, LDK_ENTITY_INTERNAL_EDITOR))
  {
    return;
  }

  LDK_PROFILE_COUNTER_ADD("Hierarchy Entity Rows Drawn", 1);

  LDKUIContext *ui = &editor->ui;
  const LDKEntityInfo *info = ldk_entity_info_get(&ecs->entity, entity);
  const LDKTransform *transform =
      ldk_entity_transform_get_const(&ecs->entity, &ecs->component, entity);
  LDKEntity first_child =
      transform != NULL ? transform->first_child : x_handle_null();
  bool has_children = !x_handle_is_null(first_child) &&
                      ldk_entity_is_alive(&ecs->entity, first_child);
  bool expanded =
      has_children && s_editor_hierarchy_expanded_get(editor, entity);
  u32 flags = has_children ? LDK_UI_TREE_NODE_NONE : LDK_UI_TREE_NODE_LEAF;
  char label[LDK_ENTITY_NAME_MAX_LEN + 32];
  u64 id = s_editor_entity_id(entity);

  LDKUIIcon icon = {0};
  icon.size =
      ldk_sizef(LDK_EDITOR_HIERARCHY_ICON_SIZE, LDK_EDITOR_HIERARCHY_ICON_SIZE);
  icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.color = editor->ui.theme.colors[LDK_UI_COLOR_ICON_TINT];
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_OBJECT];

  s_editor_entity_display_name(info, entity, label, sizeof(label));

  if (*has_selection && ldki_editor_entity_equal(*selected_entity, entity))
  {
    flags |= LDK_UI_TREE_NODE_SELECTED;
  }

  ldk_ui_push_id_u32(ui, (u32)id);
  ldk_ui_push_id_u32(ui, (u32)(id >> 32));

  LDKUIIcon delete_icon = icon;
  delete_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_DELETE];
  bool can_edit = ldki_editor_scene_entities_can_edit(editor) &&
                  !ldk_entity_internal_flags_has(
                      &ecs->entity, entity, LDK_ENTITY_INTERNAL_EDITOR);

  s_editor_hierarchy_row_begin(ui);
  u32 result = ldk_ui_tree_node_ex(ui, label, icon, expanded, depth, flags);
  LDKUIId node_id = ui->last_id;

  ldk_ui_set_next_disabled(ui, !can_edit);
  ldk_ui_set_next_size(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT),
      ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  if (ldk_ui_icon_button(ui, delete_icon, NULL) && can_edit &&
      remove_entity != NULL)
  {
    *remove_entity = entity;
  }
  ldk_ui_end_horizontal(ui);

  if (s_editor_hierarchy_node_pressed(ui, node_id))
  {
    // Arm the drag without changing the Inspector selection.
    s_editor_hierarchy_entity_payload_set(entity);
  }

  // Tree nodes report clicks on release. A drag released over its own
  // source row is not a click, even if the cursor returned to that row.
  bool clicked = (result & LDK_UI_TREE_NODE_RESULT_CLICKED) != 0;
  if (clicked && ui->mouse != NULL && ui->active_id == node_id &&
      ldk_os_mouse_button_up(
          (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT) &&
      ldk_ui_drag_n_drop_payload_get_and_remove(NULL, NULL))
  {
    clicked = false;
    result = LDK_UI_TREE_NODE_RESULT_NONE;
  }

  if (clicked)
  {
    editor->selected_entity = entity;
    editor->selected_system_id = 0;
    editor->selected_script = (LDKAssetPath){0};
    editor->scene_properties_selected = false;
    *selected_entity = entity;
    *has_selection = true;
  }

  if (ui->mouse != NULL && ui->active_id == node_id &&
      ldk_os_mouse_button_is_pressed(
          (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    ldk_ui_drag_n_drop_preview_draw(ui, icon);
  }

  if (drop_target != NULL && s_editor_hierarchy_node_drop(ui, node_id))
  {
    drop_target->entity = entity;
    drop_target->detach = false;
    drop_target->valid = true;
  }

  if ((result & LDK_UI_TREE_NODE_RESULT_TOGGLED) != 0)
  {
    expanded = !expanded;
    s_editor_hierarchy_expanded_set(editor, entity, expanded);
  }

  ldk_ui_pop_id(ui);
  ldk_ui_pop_id(ui);

  if (!has_children || !expanded)
  {
    return;
  }

  LDKEntity child = first_child;
  while (!x_handle_is_null(child))
  {
    if (!ldk_entity_is_alive(&ecs->entity, child))
    {
      break;
    }

    const LDKTransform *child_transform =
        ldk_entity_transform_get_const(&ecs->entity, &ecs->component, child);
    LDKEntity next_sibling = child_transform != NULL
                                 ? child_transform->next_sibling
                                 : x_handle_null();

    s_editor_hierarchy_entity_draw(editor, ecs, child, depth + 1,
        selected_entity, has_selection, drop_target, remove_entity);

    child = next_sibling;
  }
}

static void s_editor_hierarchy_scene_properties_draw(
    LDKEditorContext *editor, LDKUIIcon icon)
{
  if (!editor || editor->current_scene_path.length == 0)
  {
    if (editor)
    {
      editor->scene_properties_selected = false;
    }
    return;
  }

  LDKUIContext *ui = &editor->ui;
  u32 flags = LDK_UI_TREE_NODE_LEAF;
  if (editor->scene_properties_selected)
  {
    flags |= LDK_UI_TREE_NODE_SELECTED;
  }

  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_DATA_OBJECT];

  ldk_ui_push_id_cstr(ui, "scene_properties");
  ldk_ui_tree_node_ex(ui, "Scene Properties", icon, false, 0, flags);
  LDKUIId node_id = ui->last_id;

  if (s_editor_hierarchy_node_pressed(ui, node_id))
  {
    editor->selected_script = (LDKAssetPath){0};
    editor->scene_properties_selected = true;
    editor->selected_entity = x_handle_null();
    editor->selected_system_id = 0;
  }

  ldk_ui_pop_id(ui);
}

static void s_editor_hierarchy_scripts_draw(
    LDKEditorContext *editor, LDKUIIcon icon)
{
  if (!editor->current_scene_path.length)
  {
    return;
  }

  static bool scripts_expanded = true;
  const LDKUIId ADD_SCRIPT_BUTTON = 0x53435241u;
  LDKUIContext *ui = &editor->ui;
  const LDKSceneProperties *properties = ldk_scene_properties_get();
  bool can_edit = s_editor_hierarchy_scripts_can_edit(editor);

  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_CODE];
  ldk_ui_push_id_cstr(ui, "scripts");
  u32 result = ldk_ui_tree_node_ex(
      ui, "Scripts", icon, scripts_expanded, 0, LDK_UI_TREE_NODE_NONE);

  LDKUIRect fold_rect = ldk_ui_last_bounding_rect(ui);
  LDKUIRect add_button_rect = ldk_ui_last_rect(ui);
  add_button_rect.x +=
      add_button_rect.w - LDK_UI_DEFAULT_CONTROL_HEIGHT - LDK_UI_DEFAULT_PADDING;
  add_button_rect.w = LDK_UI_DEFAULT_CONTROL_HEIGHT;
  add_button_rect.h = LDK_UI_DEFAULT_CONTROL_HEIGHT;
  if (can_edit && ui->mouse && ui->current_window &&
      ui->hovered_window_id == ui->current_window->id &&
      ldk_os_mouse_button_up((LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    LDKPoint point = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
    u32 type;
    XSmallstr payload;
    if (ldk_rectf_contains(&fold_rect, (float)point.x, (float)point.y) &&
        ldk_rectf_contains(&ui->clip_rect, (float)point.x, (float)point.y) &&
        ldk_ui_drag_n_drop_payload_get_and_remove(&type, &payload) &&
        ldki_editor_schematics_scene_attach_drop(editor, type, &payload))
    {
      scripts_expanded = true;
      properties = ldk_scene_properties_get();
    }
  }

  if ((result & LDK_UI_TREE_NODE_RESULT_TOGGLED) != 0)
  {
    scripts_expanded = !scripts_expanded;
  }

  LDKUIIcon add_icon = icon;
  add_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_PLUS_BUTTON];
  ldk_ui_begin_disabled(ui, !can_edit || properties->script_count >= LDK_SCENE_SCRIPT_CAPACITY);
  if (ldk_ui_widget_icon_button(
          ui, ADD_SCRIPT_BUTTON, add_icon, NULL, add_button_rect) &&
      ldki_editor_schematics_scene_attach(editor))
  {
    scripts_expanded = true;
    properties = ldk_scene_properties_get();
  }
  ldk_ui_end_disabled(ui);

  for (u32 i = 0; scripts_expanded && i < properties->script_count; ++i)
  {
    LDKAssetPath reference = properties->scripts[i];
    LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
    LDKAssetPath display = {0};
    if (!source ||
        !ldk_asset_source_reference_resolve(source, reference.buf, &display))
    {
      display = reference;
    }

    const char *label = strrchr(display.buf, '/');
    label = label ? label + 1 : display.buf;
    LDKUIIcon delete_icon = icon;
    delete_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_DELETE];

    ldk_ui_push_id_cstr(ui, reference.buf);
    s_editor_hierarchy_row_begin(ui);
    ldk_ui_begin_disabled(ui, !can_edit);
    u32 script_flags = LDK_UI_TREE_NODE_LEAF;
    if (!strcmp(editor->selected_script.buf, reference.buf)) script_flags |= LDK_UI_TREE_NODE_SELECTED;
    u32 script_result = ldk_ui_tree_node_ex(ui, label, icon, false, 1, script_flags);
    ldk_ui_end_disabled(ui);
    LDKUIRect script_rect = ldk_ui_last_bounding_rect(ui);
    LDKUIId popup = ui->last_id ^ 0x5343524du;
    if (!popup) popup = 1u;
    if (can_edit && ui->mouse && ui->current_window &&
        ui->hovered_window_id == ui->current_window->id &&
        ldk_os_mouse_button_down((LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_RIGHT))
    {
      LDKPoint point = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
      if (ldk_rectf_contains(&script_rect, (float)point.x, (float)point.y) &&
          ldk_rectf_contains(&ui->clip_rect, (float)point.x, (float)point.y))
        ldk_ui_open_popup_at(ui, popup, (LDKUIPoint){(float)point.x, (float)point.y});
    }

    if (can_edit && (script_result & LDK_UI_TREE_NODE_RESULT_CLICKED))
    {
      static u64 last_click_ticks;
      u64 now = ldk_os_time_ticks_get();
      bool double_click = last_click_ticks && !strcmp(editor->selected_script.buf, reference.buf) &&
          ldk_os_time_ticks_interval_get_seconds(last_click_ticks, now) <= 0.35;
      last_click_ticks = double_click ? 0 : now;
      editor->selected_script = reference;
      editor->selected_entity = x_handle_null();
      editor->selected_system_id = 0;
      editor->scene_properties_selected = false;
      editor->selected_material_file = (XFSPath){0};
      editor->selected_material_asset = ldk_asset_material_null();
      if (double_click) (void)ldki_editor_schematics_open(editor, reference.buf);
    }

    ldk_ui_set_next_disabled(ui, !can_edit);
    ldk_ui_set_next_size(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT),
        ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
    bool removed = ldk_ui_icon_button(ui, delete_icon, NULL) && can_edit &&
        ldki_editor_schematics_scene_detach(editor, i);
    ldk_ui_end_horizontal(ui);
    if (!can_edit || removed) ldk_ui_close_popup(ui, popup);
    if (!removed && ldk_ui_begin_popup(ui, popup))
    {
      if (can_edit && ldk_ui_button_flat(ui, "Remove from scene"))
      {
        removed = ldki_editor_schematics_scene_detach(editor, i);
        ldk_ui_close_current_popup(ui);
      }
      ldk_ui_end_popup(ui);
    }
    ldk_ui_pop_id(ui);
    if (removed) break;
  }

  ldk_ui_pop_id(ui);
}

static void s_editor_hierarchy_systems_draw(
    LDKEditorContext *editor, LDKUIIcon icon)
{
  LDKUIContext *ui = &editor->ui;
  LDKSceneSystems *systems = &editor->current_scene_systems;
  LDKSceneManager *manager = ldk_module_get(LDK_MODULE_SCENE_MANAGER);
  if (editor->editor_state != LDK_EDITOR_STATE_STOPED && manager &&
      ldk_scene_manager_current(manager))
  {
    systems = &manager->current_systems;
  }

  LDKGame *game = ldk_game_get();
  u32 metadata_count =
      game && game->system_metadata_count ? game->system_metadata_count() : 0;
  static LDKEditorSearch search;
  static bool systems_expanded = true;
  const LDKUIId ADD_SYSTEM_POPUP = 0x53595341u;
  bool can_edit = editor->project.loaded &&
                  editor->editor_state == LDK_EDITOR_STATE_STOPED &&
                  editor->current_scene_path.length != 0;

  const LDKUIId ADD_SYSTEM_BUTTON = 0x53595342u;

  ldk_ui_push_id_cstr(ui, "systems");
  u32 systems_result = ldk_ui_tree_node_ex(
      ui, "Systems", icon, systems_expanded, 0, LDK_UI_TREE_NODE_NONE);

  LDKUIRect systems_rect = ldk_ui_last_rect(ui);
  float popup_content_width =
      systems_rect.w > LDK_UI_DEFAULT_PADDING * 2.0f
          ? systems_rect.w - LDK_UI_DEFAULT_PADDING * 2.0f
          : 0.0f;
  LDKUIRect add_button_rect = systems_rect;
  add_button_rect.x +=
      add_button_rect.w - LDK_UI_DEFAULT_CONTROL_HEIGHT - LDK_UI_DEFAULT_PADDING;
  add_button_rect.w = LDK_UI_DEFAULT_CONTROL_HEIGHT;
  add_button_rect.h = LDK_UI_DEFAULT_CONTROL_HEIGHT;

  LDKUIIcon add_icon = icon;
  add_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_PLUS_BUTTON];
  ldk_ui_begin_disabled(ui, !can_edit);
  if (ldk_ui_widget_icon_button(
          ui, ADD_SYSTEM_BUTTON, add_icon, NULL, add_button_rect))
  {
    LDKUIPoint popup_position = {
        systems_rect.x,
        systems_rect.y + systems_rect.h,
    };
    ldki_editor_search_reset(&search);
    search.focus_requested = true;
    ldk_ui_open_popup_at(ui, ADD_SYSTEM_POPUP, popup_position);
  }
  ldk_ui_end_disabled(ui);

  if ((systems_result & LDK_UI_TREE_NODE_RESULT_TOGGLED) != 0)
  {
    systems_expanded = !systems_expanded;
  }

  if (systems_expanded)
  {
    for (u32 i = 0; i < systems->count; ++i)
    {
      u64 id = systems->ids[i];
      const LDKSystemMeta *meta = NULL;
      char label[256];

      for (u32 j = 0; j < metadata_count && game->system_metadata_get; ++j)
      {
        const LDKSystemMeta *candidate = game->system_metadata_get(j);
        if (candidate && candidate->id == id)
        {
          meta = candidate;
          break;
        }
      }

      if (meta)
      {
        snprintf(label, sizeof(label), "%s",
            meta->name != NULL ? meta->name : "<unnamed system>");
      }
      else
      {
        snprintf(label, sizeof(label), "<missing system> 0x%016" PRIx64, id);
      }

      LDKUIIcon system_icon = icon;
      system_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_SYSTEM];
      LDKUIIcon delete_icon = icon;
      delete_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_DELETE];
      u32 node_flags = LDK_UI_TREE_NODE_LEAF;
      if (editor->selected_system_id == id)
      {
        node_flags |= LDK_UI_TREE_NODE_SELECTED;
      }

      ldk_ui_push_id_u32(ui, (u32)id);
      ldk_ui_push_id_u32(ui, (u32)(id >> 32));
      s_editor_hierarchy_row_begin(ui);
      ldk_ui_tree_node_ex(ui, label, system_icon, false, 1, node_flags);
      LDKUIId node_id = ui->last_id;

      if (s_editor_hierarchy_node_pressed(ui, node_id))
      {
        editor->selected_script = (LDKAssetPath){0};
        editor->selected_system_id = id;
        editor->selected_entity = x_handle_null();
        editor->scene_properties_selected = false;
      }

      ldk_ui_set_next_disabled(ui, !can_edit);
      ldk_ui_set_next_size(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT),
          ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
      if (ldk_ui_icon_button(ui, delete_icon, NULL) && can_edit)
      {
        if (!ldk_scene_systems_remove(systems, id))
        {
          ldki_editor_log_error(editor, "Failed to remove scene system.");
        }
        else
        {
          if (editor->selected_system_id == id)
          {
            editor->selected_system_id = 0;
          }
          ldki_editor_log_info(editor, "Scene system removed.");
        }
        ldk_ui_end_horizontal(ui);
        ldk_ui_pop_id(ui);
        ldk_ui_pop_id(ui);
        break;
      }
      ldk_ui_end_horizontal(ui);
      ldk_ui_pop_id(ui);
      ldk_ui_pop_id(ui);
    }
  }

  if (!can_edit) ldk_ui_close_popup(ui, ADD_SYSTEM_POPUP);
  if (ldki_editor_search_popup_begin(ui, &search, ADD_SYSTEM_POPUP,
          popup_content_width))
  {
    u32 available_count = 0;
    u32 count = metadata_count;

    for (u32 i = 0; i < count; ++i)
    {
      const LDKSystemMeta *meta =
          game->system_metadata_get ? game->system_metadata_get(i) : NULL;
      if (!meta || ldk_scene_systems_contains(systems, meta->id))
      {
        continue;
      }

      const char *name = meta->name ? meta->name : "<unnamed system>";
      if (!ldki_editor_search_matches(name, search.filter)) continue;
      u32 index = available_count++;
      ldk_ui_push_id_u32(ui, (u32)meta->id);
      ldk_ui_push_id_u32(ui, (u32)(meta->id >> 32));
      if (ldki_editor_search_popup_item(ui, &search, name, index))
      {
        if (!can_edit || !ldk_scene_systems_add(systems, meta->id))
        {
          ldki_editor_log_error(editor, "Failed to associate scene system.");
        }
        else
        {
          editor->selected_script = (LDKAssetPath){0};
          editor->selected_system_id = meta->id;
          editor->selected_entity = x_handle_null();
          editor->scene_properties_selected = false;
          ldki_editor_log_info(editor, "Scene system associated.");
        }
        ldk_ui_close_current_popup(ui);
      }
      ldk_ui_pop_id(ui);
      ldk_ui_pop_id(ui);
      if (!ldk_ui_popup_is_open(ui, ADD_SYSTEM_POPUP)) break;
    }

    if (!available_count)
    {
      ldk_ui_label(ui, search.filter[0] ? "No matching systems."
                                       : "No more systems in game metadata.");
    }

    ldki_editor_search_popup_end(ui, &search, ADD_SYSTEM_POPUP, available_count);
  }
  ldk_ui_pop_id(ui);
}

void s_editor_entity_list_window(LDKEditorContext *editor, LDKECS *ecs)
{
  LDKUIContext *ui = &editor->ui;
  static LDKUIRect window_rect = {10, 60, 100, 100};
  static LDKUIPoint scroll = {0};
  bool owns_window = ui->current_window == NULL;
  LDKEntity selected_entity = x_handle_null();
  bool has_selection = false;
  LDKEditorHierarchyDropTarget drop_target = {0};

  LDKUIIcon icon = {0};
  icon.size =
      ldk_sizef(LDK_EDITOR_HIERARCHY_ICON_SIZE, LDK_EDITOR_HIERARCHY_ICON_SIZE);
  icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.color = editor->ui.theme.colors[LDK_UI_COLOR_ICON_TINT];
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_SYSTEM];

  if (editor == NULL || ecs == NULL)
  {
    return;
  }

  has_selection = ldki_editor_selected_entity_get(editor, ecs, &selected_entity);
  if (has_selection)
  {
    editor->selected_script = (LDKAssetPath){0};
    editor->scene_properties_selected = false;
  }

  if (owns_window)
  {
    window_rect =
        ldk_ui_begin_window(ui, "HIERARCHY", window_rect, LDK_UI_WINDOW_TOOL);
  }

  if (!s_editor_hierarchy_initialize(editor))
  {
    ldk_ui_label(ui, "Hierarchy allocation failed.");
    if (owns_window)
    {
      ldk_ui_end_window(ui);
    }
    return;
  }

  bool add_entity_requested = false;
  LDKEntity remove_entity = x_handle_null();
  bool can_edit = ldki_editor_scene_entities_can_edit(editor);

  scroll = ldk_ui_begin_scrollview(
      ui, scroll, LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED);

  static bool entities_expanded = true;

  LDK_PROFILE_BEGIN("Hierarchy Scene Properties");
  s_editor_hierarchy_scene_properties_draw(editor, icon);
  LDK_PROFILE_END();
  LDK_PROFILE_BEGIN("Hierarchy Scripts");
  s_editor_hierarchy_scripts_draw(editor, icon);
  LDK_PROFILE_END();
  LDK_PROFILE_BEGIN("Hierarchy Systems");
  s_editor_hierarchy_systems_draw(editor, icon);
  LDK_PROFILE_END();
  has_selection = ldki_editor_selected_entity_get(editor, ecs, &selected_entity);

  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_HIERARCHY];
  ldk_ui_push_id_cstr(ui, "entity");
  u32 entities_result = ldk_ui_tree_node_ex(
      ui, "Entities", icon, entities_expanded, 0, LDK_UI_TREE_NODE_NONE);
  LDKUIId entities_node_id = ui->last_id;
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_OBJECT];

  if (s_editor_hierarchy_node_drop(ui, entities_node_id))
  {
    drop_target.detach = true;
    drop_target.valid = true;
  }

  const LDKUIId ADD_ENTITY_BUTTON = 0x454E5441u;

  LDKUIRect add_button_rect = ldk_ui_last_rect(ui);
  add_button_rect.x +=
      add_button_rect.w - LDK_UI_DEFAULT_CONTROL_HEIGHT - LDK_UI_DEFAULT_PADDING;
  add_button_rect.w = LDK_UI_DEFAULT_CONTROL_HEIGHT;
  add_button_rect.h = LDK_UI_DEFAULT_CONTROL_HEIGHT;

  LDKUIIcon add_icon = icon;
  add_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_PLUS_BUTTON];
  ldk_ui_begin_disabled(ui, !can_edit);
  if (ldk_ui_widget_icon_button(
          ui, ADD_ENTITY_BUTTON, add_icon, NULL, add_button_rect))
  {
    add_entity_requested = true;
  }
  ldk_ui_end_disabled(ui);

  if ((entities_result & LDK_UI_TREE_NODE_RESULT_TOGGLED) != 0)
  {
    entities_expanded = !entities_expanded;
  }
  ldk_ui_pop_id(ui);

  // Create before starting the entity iterator to avoid invalidating it.
  if (add_entity_requested && can_edit)
  {
    if (ldki_editor_entity_add(editor, ecs))
    {
      selected_entity = editor->selected_entity;
      has_selection = true;
    }
  }

  if (entities_expanded)
  {
    LDK_PROFILE_BEGIN("Hierarchy Entity Tree");
    LDKEntityIterator it = ldk_entity_iterator_begin(&ecs->entity);
    LDKEntity entity;

    while (ldk_entity_iterator_next(&it, &entity))
    {
      if (ldk_entity_internal_flags_has(
              &ecs->entity, entity, LDK_ENTITY_INTERNAL_EDITOR))
      {
        continue;
      }

      const LDKTransform *transform =
          ldk_entity_transform_get_const(&ecs->entity, &ecs->component, entity);

      if (transform != NULL && !x_handle_is_null(transform->parent) &&
          ldk_entity_is_alive(&ecs->entity, transform->parent))
      {
        continue;
      }

      s_editor_hierarchy_entity_draw(editor, ecs, entity, 1, &selected_entity,
          &has_selection, &drop_target, &remove_entity);
    }

    ldk_entity_iterator_end(&it);
    LDK_PROFILE_END();
  }
  ldk_ui_spacer(ui);
  ldk_ui_end_scrollview(ui);

  if (!drop_target.valid && s_editor_hierarchy_window_empty_drop(ui))
  {
    drop_target.detach = true;
    drop_target.valid = true;
  }

  // Row buttons set the request during traversal. Destroy only afterwards.
  if (!x_handle_is_null(remove_entity) && can_edit)
  {
    (void)s_editor_hierarchy_entity_remove(editor, ecs, remove_entity);
  }
  else
  {
    s_editor_hierarchy_drop_commit(editor, ecs, &drop_target);
  }

  if (owns_window)
  {
    ldk_ui_end_window(ui);
  }
}

void ldk_editor_hierarchy_show(LDKEditor *editor, LDKECS *ecs)
{
  s_editor_entity_list_window((LDKEditorContext *)editor, ecs);
}
