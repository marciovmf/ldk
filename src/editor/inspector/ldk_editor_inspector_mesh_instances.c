#include "ldk_editor_inspector_private.h"
#include <component/ldk_instanced_mesh_source.h>
#include "../ldk_editor_console.h"
#include "../ldk_editor_entity_ops.h"
#include "../ldk_editor_hierarchy_viewer.h"
#include "../scene/ldk_editor_scene_ops.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

enum
{
  LDK_EDITOR_INSPECTOR_INSTANCE_FIELD_POSITION = 0,
  LDK_EDITOR_INSPECTOR_INSTANCE_FIELD_ROTATION,
  LDK_EDITOR_INSPECTOR_INSTANCE_FIELD_SCALE,
  LDK_EDITOR_INSPECTOR_INSTANCE_FIELD_COUNT,
  LDK_EDITOR_INSPECTOR_INSTANCE_FIELD_OFFSET_BASE = 0x80000000u,
};

static u32 s_editor_inspector_instance_field_offset(
    u32 instance_index, u32 field_index)
{
  return LDK_EDITOR_INSPECTOR_INSTANCE_FIELD_OFFSET_BASE +
         instance_index * LDK_EDITOR_INSPECTOR_INSTANCE_FIELD_COUNT +
         field_index;
}

static bool s_editor_inspector_instance_vec3_draw(LDKEditorContext *editor,
    LDKEntity entity, const char *label, u32 field_offset, Vec3 *value)
{
  LDKComponentFieldMeta field = {0};

  if (!editor || !label || !value)
  {
    return false;
  }

  field.name = label;
  field.type = LDK_FIELD_VEC3;
  field.offset = field_offset;
  field.flags = LDK_FIELD_FLAG_NONE;
  field.widget = LDK_FIELD_WIDGET_VEC3;

  LDKInspectorNumericRowContext context = {
      entity, LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE, &field};
  float *values[] = {&value->x, &value->y, &value->z};
  return ldk_editor_ui_row_vec3(editor, label,
      ldki_editor_inspector_row_group_depth(), values, false,
      ldki_editor_inspector_vector_row_input, &context, NULL);
}

static bool s_editor_inspector_instance_rotation_draw(LDKEditorContext *editor,
    LDKEntity entity, u32 field_offset, Mat4 *instance, Quat *rotation)
{
  LDKComponentFieldMeta field = {0};
  Quat original;

  if (!editor || !instance || !rotation)
  {
    return false;
  }

  field.name = "Rotation";
  field.type = LDK_FIELD_QUAT;
  field.offset = field_offset;
  field.flags = LDK_FIELD_FLAG_NONE;
  field.widget = LDK_FIELD_WIDGET_EULER;
  original = *rotation;

  LDKInspectorEulerRowContext context = {entity,
      LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE, &field, instance,
      rotation, false};
  ldk_editor_ui_row_euler(editor, field.name,
      ldki_editor_inspector_row_group_depth(),
      ldki_editor_inspector_euler_row_content, &context, NULL);

  return !ldki_editor_inspector_euler_quat_equal(original, *rotation);
}

static bool s_editor_inspector_instance_matrix_finite(Mat4 matrix)
{
  for (u32 i = 0; i < 16; ++i)
  {
    if (!isfinite(matrix.m[i]))
    {
      return false;
    }
  }

  return true;
}

bool ldki_editor_inspector_instance_add(LDKInstancedMeshSource *source)
{
  if (!source || source->instance_count == UINT32_MAX)
  {
    return false;
  }

  return ldk_instanced_mesh_source_resize_instances(
      source, source->instance_count + 1u);
}

static bool s_editor_inspector_instance_remove(
    LDKInstancedMeshSource *source, u32 index)
{
  if (!source || index >= source->instance_count ||
      (source->instance_count &&
          (!source->instances || !source->instance_colors)))
  {
    return false;
  }

  if (index + 1u < source->instance_count)
  {
    u32 move_count = source->instance_count - index - 1u;
    memmove(&source->instances[index], &source->instances[index + 1u],
        (size_t)move_count * sizeof(*source->instances));
    memmove(&source->instance_colors[index],
        &source->instance_colors[index + 1u],
        (size_t)move_count * sizeof(*source->instance_colors));
  }

  return ldk_instanced_mesh_source_resize_instances(
      source, source->instance_count - 1u);
}

void ldki_editor_inspector_instance_selection_clear(
    LDKEditorContext *editor)
{
  if (!editor)
  {
    return;
  }

  editor->selected_instance_entity = x_handle_null();
  editor->selected_instance = 0;
}

static bool s_editor_inspector_instance_selected(
    LDKEditorContext *editor, LDKEntity entity, u32 instance_index)
{
  return editor &&
         !x_handle_is_null(editor->selected_instance_entity) &&
         ldki_editor_entity_equal(editor->selected_entity, entity) &&
         ldki_editor_entity_equal(editor->selected_instance_entity, entity) &&
         editor->selected_instance == instance_index;
}

void ldki_editor_inspector_instanced_mesh_instances_draw(
    LDKEditorContext *editor, LDKEntity entity, LDKInstancedMeshSource *source)
{
  LDKUIContext *ui;
  char label[64];

  if (!editor || !source)
  {
    return;
  }

  if (!x_handle_is_null(editor->selected_instance_entity) &&
      ldki_editor_entity_equal(editor->selected_instance_entity, entity) &&
      editor->selected_instance >= source->instance_count)
  {
    ldki_editor_inspector_instance_selection_clear(editor);
  }

  ui = &editor->ui;
  ldk_ui_horizontal_line(ui);
  ldk_ui_begin_horizontal(ui);
  snprintf(label, sizeof(label), "Instances (%u)", source->instance_count);
  ldk_ui_label(ui, label);
  if (ldk_ui_button(ui, "+ Add Instance"))
  {
    if (!ldki_editor_inspector_instance_add(source))
    {
      ldk_os_dialog_show_error(
          editor->window, "Add Instance", "Failed to add mesh instance.");
    }
    else
    {
      editor->selected_entity = entity;
      editor->selected_instance_entity = entity;
      editor->selected_instance = source->instance_count - 1u;
      ldki_editor_scene_dirty_set(editor, true);
      ldki_editor_inspector_edit_state_clear();
    }
  }
  ldk_ui_end_horizontal(ui);

  for (u32 i = 0; i < source->instance_count; ++i)
  {
    Vec3 position;
    Vec3 scale;
    Quat rotation;
    bool changed = false;
    bool remove = false;
    bool selected = s_editor_inspector_instance_selected(editor, entity, i);

    ldk_ui_push_id_u32(ui, i);
    ldk_ui_begin_horizontal(ui);
    snprintf(label, sizeof(label),
        selected ? "> Instance %u" : "Instance %u", i);
    if (ldk_ui_button_flat(ui, label))
    {
      editor->selected_entity = entity;
      editor->selected_instance_entity = entity;
      editor->selected_instance = i;
    }
    remove = ldk_ui_button_flat(ui, "Remove");
    ldk_ui_end_horizontal(ui);

    if (remove)
    {
      bool selection_owned =
          !x_handle_is_null(editor->selected_instance_entity) &&
          ldki_editor_entity_equal(editor->selected_instance_entity, entity);
      u32 selected_index = editor->selected_instance;

      if (!s_editor_inspector_instance_remove(source, i))
      {
        ldk_os_dialog_show_error(editor->window, "Remove Instance",
            "Failed to remove mesh instance.");
      }
      else
      {
        ldki_editor_scene_dirty_set(editor, true);
        if (selection_owned)
        {
          if (selected_index == i)
          {
            ldki_editor_inspector_instance_selection_clear(editor);
          }
          else if (selected_index > i)
          {
            editor->selected_instance = selected_index - 1u;
          }
        }

        ldki_editor_inspector_edit_state_clear();
      }
      ldk_ui_pop_id(ui);
      break;
    }

    mat4_decompose(source->instances[i], &position, &rotation, &scale);

    changed |= s_editor_inspector_instance_vec3_draw(editor, entity,
        "Position",
        s_editor_inspector_instance_field_offset(
            i, LDK_EDITOR_INSPECTOR_INSTANCE_FIELD_POSITION),
        &position);
    changed |= s_editor_inspector_instance_rotation_draw(editor, entity,
        s_editor_inspector_instance_field_offset(
            i, LDK_EDITOR_INSPECTOR_INSTANCE_FIELD_ROTATION),
        &source->instances[i], &rotation);
    changed |= s_editor_inspector_instance_vec3_draw(editor, entity, "Scale",
        s_editor_inspector_instance_field_offset(
            i, LDK_EDITOR_INSPECTOR_INSTANCE_FIELD_SCALE),
        &scale);

    if (changed)
    {
      Mat4 matrix = mat4_compose(position, rotation, scale);
      if (s_editor_inspector_instance_matrix_finite(matrix))
      {
        if (memcmp(&source->instances[i], &matrix, sizeof(matrix)) != 0)
        {
          source->instances[i] = matrix;
          ldki_editor_scene_dirty_set(editor, true);
        }
      }
      else
      {
        ldki_editor_log_error(
            editor, "Instance transform produced an invalid matrix.");
      }
    }

    if (i + 1u < source->instance_count)
    {
      ldk_ui_horizontal_line(ui);
    }
    ldk_ui_pop_id(ui);
  }
}
