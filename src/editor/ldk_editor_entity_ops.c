#include "ldk_editor_internal.h"
#include "ldk_editor_console.h"
#include "ldk_editor_entity_ops.h"
#include "ldk_editor_hierarchy_viewer.h"
#include "scene/ldk_editor_scene_ops.h"
#include <ldk_scene.h>
#include <component/ldk_transform.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>
#include <stdlib.h>
#include <string.h>

/* Authoring convenience only. Do not alter live gameplay systems. */
void ldki_editor_entity_required_systems_add(LDKEditorContext *editor,
    LDKEntity entity, u32 first_component, bool recursive)
{
  if (!editor || editor->editor_state != LDK_EDITOR_STATE_STOPED)
    return;

  LDKECS *ecs = ldk_module_get(LDK_MODULE_ECS);
  LDKGame *game = ldk_game_get();
  const LDKEntityInfo *info = ecs
      ? ldk_entity_info_get(&ecs->entity, entity) : NULL;
  if (!info || !game) return;

  for (u32 i = first_component; i < info->components.component_count; ++i)
  {
    const LDKComponentMeta *meta = ldk_scene_component_meta_find_by_type(
        game, info->components.component_type[i]);
    if (!meta) continue;
    for (u32 j = 0; j < meta->required_system_count; ++j)
    {
      u32 old_count = editor->current_scene_systems.count;
      if (!ldk_scene_systems_add(&editor->current_scene_systems,
              meta->required_systems[j]))
      {
        ldki_editor_log_error(editor, "Failed to associate required scene system.");
      }
      else if (editor->current_scene_systems.count != old_count)
      {
        ldki_editor_scene_dirty_set(editor, true);
      }
    }
  }

  if (!recursive) return;
  const LDKTransform *transform = ldk_entity_transform_get_const(
      &ecs->entity, &ecs->component, entity);
  LDKEntity child = transform ? transform->first_child : x_handle_null();
  while (!x_handle_is_null(child))
  {
    const LDKTransform *child_transform = ldk_entity_transform_get_const(
        &ecs->entity, &ecs->component, child);
    if (!child_transform) break;
    LDKEntity next = child_transform->next_sibling;
    ldki_editor_entity_required_systems_add(editor, child, 0u, true);
    child = next;
  }
}

// Clone entity
static bool s_editor_entity_component_copy(LDKECS *ecs, LDKEntity source,
    LDKEntity duplicate, u32 component_type)
{
  LDKRegisteredComponent registered = {0};
  const void *source_component;
  const void *initial_value;
  XArray *snapshot;
  bool result;

  if (!ecs || component_type == LDK_COMPONENT_TYPE_TRANSFORM ||
      !ecs->component.table ||
      !x_hashtable_u32_registered_component_get(
          ecs->component.table, component_type, &registered) ||
      registered.desc.entry_size == 0)
  {
    return component_type == LDK_COMPONENT_TYPE_TRANSFORM;
  }

  source_component = ldk_ecs_component_get_const(source, component_type);
  if (!source_component)
  {
    return false;
  }

  /*
   * Adding a component can grow its packed store and invalidate a pointer to
   * the source component. Snapshot it before calling ldk_ecs_component_add().
   * Component attach callbacks still receive an ordinary initial_value and
   * can perform any component-specific deep copy they require.
   */
  snapshot = x_array_create(registered.desc.entry_size, 1);
  if (!snapshot)
  {
    return false;
  }

  if (x_array_add(snapshot, (void *)source_component) != XARRAY_OK)
  {
    x_array_destroy(snapshot);
    return false;
  }

  initial_value = x_array_get(snapshot, 0);
  result = initial_value != NULL &&
           ldk_ecs_component_add(duplicate, component_type, initial_value) !=
               NULL;
  x_array_destroy(snapshot);
  return result;
}

static bool s_editor_entity_duplicate_data(LDKECS *ecs, LDKEntity source,
    LDKEntity duplicate, LDKEntity parent)
{
  const LDKEntityInfo *source_info;
  const LDKTransform *source_transform;
  u32 component_types[LDK_ENTITY_MAX_COMPONENTS] = {0};
  char source_name[LDK_ENTITY_NAME_MAX_LEN] = {0};
  u32 component_count;
  u16 source_flags;
  u8 source_layer;
  Vec3 local_position;
  Quat local_rotation;
  Vec3 local_scale;
  const char *name;

  if (!ecs)
  {
    return false;
  }

  source_info = ldk_entity_info_get(&ecs->entity, source);
  source_transform = ldk_entity_transform_get_const(
      &ecs->entity, &ecs->component, source);
  if (!source_info || !source_transform)
  {
    return false;
  }

  component_count = source_info->components.component_count;
  for (u32 i = 0; i < component_count; ++i)
  {
    component_types[i] = source_info->components.component_type[i];
  }

  name = ldk_ecs_entity_name_get(source);
  if (name)
  {
    snprintf(source_name, sizeof(source_name), "%s", name);
  }

  source_flags = ldk_entity_flags_get(&ecs->entity, source);
  source_layer = ldk_entity_layer_get(&ecs->entity, source);
  local_position = source_transform->local_position;
  local_rotation = source_transform->local_rotation;
  local_scale = source_transform->local_scale;

  /*
   * Preserve authored local TRS. Do not use ldk_scenegraph_set_parent() here:
   * that operation preserves world space and would rewrite the copied local
   * transform.
   */
  if ((source_name[0] != 0 &&
          !ldk_ecs_entity_name_set(duplicate, source_name)) ||
      !ldk_transform_set_local_position(duplicate, local_position) ||
      !ldk_transform_set_local_rotation(duplicate, local_rotation) ||
      !ldk_transform_set_local_scale(duplicate, local_scale) ||
      (!x_handle_is_null(parent) &&
          !ldk_transform_set_parent(duplicate, parent)))
  {
    return false;
  }

  ldk_entity_flags_set(&ecs->entity, duplicate, source_flags);
  ldk_entity_layer_set(&ecs->entity, duplicate, source_layer);

  for (u32 i = 0; i < component_count; ++i)
  {
    if (!s_editor_entity_component_copy(
            ecs, source, duplicate, component_types[i]))
    {
      return false;
    }
  }

  return true;
}

static bool s_editor_entity_duplicate_recursive(LDKECS *ecs,
    LDKEntity source, LDKEntity parent, XArray *sources, XArray *duplicates,
    LDKEntity *out_duplicate)
{
  LDKEntity duplicate;
  const LDKTransform *source_transform;
  LDKEntity child;
  LDKEntity last_child = x_handle_null();

  if (!ecs || !sources || !duplicates ||
      !ldk_entity_is_alive(&ecs->entity, source) ||
      ldk_entity_internal_flags_has(
          &ecs->entity, source, LDK_ENTITY_INTERNAL_EDITOR))
  {
    return false;
  }

  duplicate = ldk_ecs_entity_create();
  if (x_handle_is_null(duplicate))
  {
    return false;
  }

  if (x_array_add(sources, &source) != XARRAY_OK)
  {
    ldk_ecs_entity_destroy(duplicate);
    return false;
  }

  if (x_array_add(duplicates, &duplicate) != XARRAY_OK)
  {
    x_array_pop(sources);
    ldk_ecs_entity_destroy(duplicate);
    return false;
  }

  if (!s_editor_entity_duplicate_data(ecs, source, duplicate, parent))
  {
    return false;
  }

  if (out_duplicate)
  {
    *out_duplicate = duplicate;
  }

  source_transform = ldk_entity_transform_get_const(
      &ecs->entity, &ecs->component, source);
  if (!source_transform)
  {
    return false;
  }

  child = source_transform->first_child;
  while (!x_handle_is_null(child))
  {
    const LDKTransform *child_transform;

    if (!ldk_entity_is_alive(&ecs->entity, child))
    {
      return false;
    }

    child_transform = ldk_entity_transform_get_const(
        &ecs->entity, &ecs->component, child);
    if (!child_transform)
    {
      return false;
    }

    last_child = child;
    child = child_transform->next_sibling;
  }

  /*
   * ldk_transform_set_parent() inserts at first_child. Duplicate siblings from
   * last to first so the authored hierarchy order remains unchanged.
   */
  child = last_child;
  while (!x_handle_is_null(child))
  {
    const LDKTransform *child_transform =
        ldk_entity_transform_get_const(
            &ecs->entity, &ecs->component, child);
    LDKEntity previous_child;

    if (!child_transform)
    {
      return false;
    }

    previous_child = child_transform->prev_sibling;
    if (!ldk_entity_internal_flags_has(
            &ecs->entity, child, LDK_ENTITY_INTERNAL_EDITOR) &&
        !s_editor_entity_duplicate_recursive(
            ecs, child, duplicate, sources, duplicates, NULL))
    {
      return false;
    }

    child = previous_child;
  }

  return true;
}

static bool s_editor_entity_duplicate_references(LDKGame *game, LDKECS *ecs,
    XArray *sources, XArray *duplicates)
{
  u32 pair_count;

  if (!game || !ecs || !sources || !duplicates)
  {
    return true;
  }

  pair_count = x_array_count(sources);
  if (pair_count != x_array_count(duplicates))
  {
    return false;
  }

  for (u32 i = 0; i < pair_count; ++i)
  {
    LDKEntity *duplicate = x_array_get(duplicates, i);
    const LDKEntityInfo *duplicate_info;
    u32 component_types[LDK_ENTITY_MAX_COMPONENTS] = {0};
    u32 component_count;

    if (!duplicate)
    {
      return false;
    }

    duplicate_info = ldk_entity_info_get(&ecs->entity, *duplicate);
    if (!duplicate_info)
    {
      return false;
    }

    component_count = duplicate_info->components.component_count;
    for (u32 component_i = 0; component_i < component_count; ++component_i)
    {
      component_types[component_i] =
          duplicate_info->components.component_type[component_i];
    }

    for (u32 component_i = 0; component_i < component_count; ++component_i)
    {
      u32 component_type = component_types[component_i];
      const LDKComponentMeta *meta;
      LDKRegisteredComponent registered = {0};
      void *component;

      if (component_type == LDK_COMPONENT_TYPE_TRANSFORM)
      {
        continue;
      }

      meta = ldk_scene_component_meta_find_by_type(game, component_type);
      if (!meta)
      {
        continue;
      }

      if (!ecs->component.table ||
          !x_hashtable_u32_registered_component_get(
              ecs->component.table, component_type, &registered) ||
          registered.desc.entry_size == 0)
      {
        return false;
      }

      component = ldk_ecs_component_get(*duplicate, component_type);
      if (!component)
      {
        return false;
      }

      for (u32 field_i = 0; field_i < meta->field_count; ++field_i)
      {
        const LDKComponentFieldMeta *field = &meta->fields[field_i];
        LDKEntity *entity_ref;

        if (field->type != LDK_FIELD_ENTITY ||
            field->offset > registered.desc.entry_size ||
            sizeof(LDKEntity) > registered.desc.entry_size - field->offset)
        {
          continue;
        }

        entity_ref = (LDKEntity *)((u8 *)component + field->offset);
        if (x_handle_is_null(*entity_ref))
        {
          continue;
        }

        for (u32 pair_i = 0; pair_i < pair_count; ++pair_i)
        {
          LDKEntity *mapped_source = x_array_get(sources, pair_i);
          LDKEntity *mapped_duplicate = x_array_get(duplicates, pair_i);

          if (mapped_source && mapped_duplicate &&
              ldki_editor_entity_equal(*entity_ref, *mapped_source))
          {
            *entity_ref = *mapped_duplicate;
            break;
          }
        }
      }
    }
  }

  return true;
}

static void s_editor_entity_duplicate_rollback(
    LDKECS *ecs, XArray *duplicates)
{
  if (!ecs || !duplicates)
  {
    return;
  }

  for (u32 i = x_array_count(duplicates); i > 0; --i)
  {
    LDKEntity *duplicate = x_array_get(duplicates, i - 1u);
    if (duplicate && ldk_entity_is_alive(&ecs->entity, *duplicate))
    {
      ldk_ecs_entity_destroy(*duplicate);
    }
  }
}

bool ldki_editor_selected_entity_duplicate(LDKEditorContext *editor)
{
  LDKECS *ecs;
  LDKEntity source = x_handle_null();
  LDKEntity duplicate = x_handle_null();
  const LDKTransform *source_transform;
  LDKEntity source_parent;
  XArray *sources;
  XArray *duplicates;
  bool result;

  if (!ldki_editor_scene_entities_can_edit(editor))
  {
    return false;
  }

  ecs = ldk_module_get(LDK_MODULE_ECS);
  if (!ecs || !ldki_editor_selected_entity_get(editor, ecs, &source) ||
      ldk_entity_internal_flags_has(
          &ecs->entity, source, LDK_ENTITY_INTERNAL_EDITOR))
  {
    return false;
  }

  source_transform = ldk_entity_transform_get_const(
      &ecs->entity, &ecs->component, source);
  if (!source_transform)
  {
    return false;
  }
  source_parent = source_transform->parent;

  sources = x_array_create(sizeof(LDKEntity), 16);
  duplicates = x_array_create(sizeof(LDKEntity), 16);
  if (!sources || !duplicates)
  {
    if (sources)
    {
      x_array_destroy(sources);
    }
    if (duplicates)
    {
      x_array_destroy(duplicates);
    }
    ldki_editor_log_error(editor, "Failed to duplicate selected entity.");
    return false;
  }

  result = s_editor_entity_duplicate_recursive(
      ecs, source, source_parent, sources, duplicates, &duplicate);
  if (result)
  {
    result = s_editor_entity_duplicate_references(
        ldk_game_get(), ecs, sources, duplicates);
  }
  if (result)
  {
    result = ldk_scenegraph_update_entity(duplicate);
  }

  if (!result)
  {
    s_editor_entity_duplicate_rollback(ecs, duplicates);
    ldki_editor_log_error(editor, "Failed to duplicate selected entity.");
  }
  else
  {
    ldki_editor_entity_required_systems_add(editor, duplicate, 0u, true);
    editor->selected_entity = duplicate;
    editor->selected_system_id = 0;
    if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
    {
      ldki_editor_scene_dirty_set(editor, true);
    }
  }

  x_array_destroy(duplicates);
  x_array_destroy(sources);
  return result;
}
