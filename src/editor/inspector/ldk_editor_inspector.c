#include <ldk_profiler.h>
#include "ldk_editor_inspector.h"
#define LDK_BUILTIN_COMPONENT_INFO_EDITOR
#include <ldk_builtin_component_info.h>
#undef LDK_BUILTIN_COMPONENT_INFO_EDITOR
#include "ldk_editor_inspector_private.h"
#include "../ldk_editor_callbacks_internal.h"
#include "../ldk_editor_console.h"
#include "../ldk_editor_search.h"
#include "../ldk_editor_entity_ops.h"
#include "../file_explorer/ldk_editor_file_explorer.h"
#include "../ldk_editor_hierarchy_viewer.h"
#include "../schematics/ldk_editor_schematics.h"
#include "../ldk_editor_tag_catalog.h"
#include "../ldk_editor_layer_catalog.h"
#include "../ldk_editor_settings.h"
#include "../ldk_editor_terrain.h"
#include "../scene/ldk_editor_scene_ops.h"
#include "../scene/ldk_editor_scene_apply.h"
#include "../ldk_ui_drag_n_drop.h"
#include <ldk_material_asset.h>
#include "../ldk_editor_asset_field.h"
#include <ldk_scene.h>
#include <ldk_property.h>
#include <module/ldk_asset_source.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scene_manager.h>
#include <component/ldk_transform.h>
#include <component/ldk_material_instance.h>
#include <component/ldk_instanced_mesh_source.h>
#include <component/ldk_keyframe_animation_source.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_terrain_component.h>
#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LDK_INSPECTOR_LIKE_BUTTON_ID 0x4150504Cu

static void s_editor_inspector_prefab_save(
    LDKEditorContext *editor, LDKEntity root, const char *asset_path)
{
  XFSPath path = {0};
  LDKAssetPath relative = {0};
  LDKSceneResult result;
  const bool updating = asset_path != NULL && asset_path[0] != '\0';

  if (!editor || !editor->project.loaded ||
      editor->editor_state != LDK_EDITOR_STATE_STOPED)
  {
    return;
  }

  if (!ldki_editor_asset_registry_prepare(editor))
  {
    ldki_editor_log_error(editor,
        "Cannot initialize the asset registry from the project manifest.");
    return;
  }
  if (updating)
  {
    /* Resolve the displayed logical path to the actual file. Package-backed
     * assets cannot be overwritten by an editor save. */
    LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
    LDKAssetSourceFile file = {0};
    if (!source || !ldk_asset_source_find(source, asset_path, &file) ||
        file.origin != LDK_ASSET_SOURCE_ORIGIN_FILESYSTEM)
    {
      ldki_editor_log_error(editor,
          "Cannot update prefab: asset is missing or package-backed.");
      return;
    }
    path = file.location.filesystem_path;
  }
  else
  {
    if (!ldk_os_dialog_show_save_file(
            editor->window, "Save Prefab", "*.prefab", &path))
    {
      return;
    }
  }

  x_fs_path_normalize(&path);
  if (!updating)
  {
    x_fs_path_change_extension(&path, ".prefab");
  }
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  if (!source || !ldk_asset_source_path_from_filesystem(
          source, &path, &relative))
  {
    ldk_os_dialog_show_error(editor->window, "Invalid prefab path",
        "Prefab files must be saved inside the project runtree.");
    return;
  }
  if (!ldk_prefab_save_tml_file(root, path.buf, &result))
  {
    ldki_editor_log_error(editor, result.error);
    return;
  }

  /* The prefab asset manager caches parsed source by logical path. Without
   * refreshing that source, another instance in this editor session would
   * still be created from the previous version of the file. */
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  if (!assets || !ldk_asset_manager_prefab_reload(assets, relative.buf))
  {
    ldki_editor_log_error(editor,
        "Prefab saved to disk, but failed to refresh cached prefab.");
    return;
  }

  /* Report success only after both disk and in-memory source are updated. */
  char message[X_FS_PATH_MAX_LENGTH + 48];
  snprintf(message, sizeof(message), "Prefab %s: %s",
      updating ? "updated" : "saved", relative.buf);
  ldki_editor_log_info(editor, message);
}

static const LDKComponentFieldMeta s_editor_scene_properties_fields[] =
{
  {
    "Sky Ambient Color",
    LDK_FIELD_U32,
    offsetof(LDKSceneProperties, ambient_sky_color),
    LDK_FIELD_FLAG_NONE,
    LDK_FIELD_WIDGET_COLOR,
    0.0f,
    0.0f,
    NULL,
    NULL,
    "Sky Ambient Color",
  },
  {
    "Ground Ambient Color",
    LDK_FIELD_U32,
    offsetof(LDKSceneProperties, ambient_ground_color),
    LDK_FIELD_FLAG_NONE,
    LDK_FIELD_WIDGET_COLOR,
    0.0f,
    0.0f,
    NULL,
    NULL,
    "Ground Ambient Color",
  },
  {
    "Ambient Intensity",
    LDK_FIELD_FLOAT,
    offsetof(LDKSceneProperties, ambient_intensity),
    LDK_FIELD_FLAG_NONE,
    LDK_FIELD_WIDGET_FLOAT,
    0.0f,
    0.0f,
    NULL,
    NULL,
    "Ambient Intensity",
  },
  {
    "Environment Intensity",
    LDK_FIELD_FLOAT,
    offsetof(LDKSceneProperties, environment_intensity),
    LDK_FIELD_FLAG_NONE,
    LDK_FIELD_WIDGET_FLOAT,
    0.0f,
    0.0f,
    NULL,
    NULL,
    "Environment Intensity",
  },
  {
    "Fog Enabled",
    LDK_FIELD_BOOL,
    offsetof(LDKSceneProperties, fog_enabled),
    LDK_FIELD_FLAG_NONE,
    LDK_FIELD_WIDGET_DEFAULT,
    0.0f,
    0.0f,
    NULL,
    NULL,
    "Fog Enabled",
  },
  {
    "Fog Color",
    LDK_FIELD_U32,
    offsetof(LDKSceneProperties, fog_color),
    LDK_FIELD_FLAG_NONE,
    LDK_FIELD_WIDGET_COLOR,
    0.0f,
    0.0f,
    NULL,
    NULL,
    "Fog Color",
  },
  {
    "Fog Density",
    LDK_FIELD_FLOAT,
    offsetof(LDKSceneProperties, fog_density),
    LDK_FIELD_FLAG_NONE,
    LDK_FIELD_WIDGET_FLOAT,
    0.0f,
    0.0f,
    NULL,
    NULL,
    "Fog Density",
  },
  {
    "Fog Start",
    LDK_FIELD_FLOAT,
    offsetof(LDKSceneProperties, fog_start),
    LDK_FIELD_FLAG_NONE,
    LDK_FIELD_WIDGET_FLOAT,
    0.0f,
    0.0f,
    NULL,
    NULL,
    "Fog Start",
  },
};

static const LDKComponentMeta s_editor_scene_properties_meta =
{
  "Scene Properties",
  0,
  sizeof(LDKSceneProperties),
  s_editor_scene_properties_fields,
  7,
  NULL,
  0,
  NULL,
  0,
};

typedef struct LDKEditorInspectorAreaState
{
  LDKEntity entity;
  u32 collapsed_component_types[LDK_ENTITY_MAX_COMPONENTS];
  bool component_expanded[LDK_ENTITY_MAX_COMPONENTS];
  u32 collapsed_component_count;
  bool valid;
} LDKEditorInspectorAreaState;

typedef struct LDKEditorInspectorFlagsState
{
  LDKEntity entity;
  LDKUIId input_id;
  char input[16];
  u16 draft_value;
  bool valid;
  bool selector_open;
} LDKEditorInspectorFlagsState;

typedef struct LDKEditorInspectorCollapsedGroup
{
  u64 owner_id;
  u32 group_index;
  u32 domain;
  bool expanded;
} LDKEditorInspectorCollapsedGroup;

typedef enum LDKEditorInspectorSelectionKind
{
  LDK_EDITOR_INSPECTOR_SELECTION_NONE,
  LDK_EDITOR_INSPECTOR_SELECTION_ENTITY,
  LDK_EDITOR_INSPECTOR_SELECTION_SYSTEM,
  LDK_EDITOR_INSPECTOR_SELECTION_SCENE,
  LDK_EDITOR_INSPECTOR_SELECTION_MATERIAL,
  LDK_EDITOR_INSPECTOR_SELECTION_SCRIPT,
} LDKEditorInspectorSelectionKind;

typedef struct LDKEditorInspectorSelection
{
  u64 owner;
  LDKEditorInspectorSelectionKind kind;
} LDKEditorInspectorSelection;

static LDKEditorInspectorAreaState s_editor_inspector_area_state = {0};
static LDKEditorInspectorFlagsState s_editor_inspector_flags_state = {0};
/* Visible and collision layers can be edited on the same entity. */
static LDKEditorInspectorFlagsState s_editor_inspector_layers_state[3] = {0};
static LDKEditorInspectorCollapsedGroup *s_editor_inspector_collapsed_groups = NULL;
static u32 s_editor_inspector_collapsed_group_count = 0u;
static u32 s_editor_inspector_collapsed_group_capacity = 0u;
/* Global defaults; a selected entity or system may override them. */
static bool s_editor_inspector_expand_systems = true;
static bool s_editor_inspector_expand_components = true;
static bool s_editor_inspector_expand_groups = true;
static bool s_editor_inspector_expand_arrays = false;
static LDKEditorInspectorSelection s_editor_inspector_selection = {0};
static bool s_editor_inspector_selection_override_valid = false;
static bool s_editor_inspector_selection_override_expanded = false;
void ldki_editor_inspector_defaults_load(XIni *ini)
{
  s_editor_inspector_expand_systems =
      x_ini_get_bool(ini, ".editor", "inspector_expand_systems", true);
  s_editor_inspector_expand_components =
      x_ini_get_bool(ini, ".editor", "inspector_expand_components", true);
  s_editor_inspector_expand_groups =
      x_ini_get_bool(ini, ".editor", "inspector_expand_groups", true);
  s_editor_inspector_expand_arrays =
      x_ini_get_bool(ini, ".editor", "inspector_expand_arrays", false);
}

static LDKUIPoint s_editor_inspector_scroll_begin(
    LDKUIContext *ui, LDKUIPoint scroll)
{
  scroll = ldk_ui_begin_scrollview(
      ui, scroll, LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED);
#ifdef LDK_UI_AREA_HEADER_HEIGHT
  /* The themed area API also supplies panel padding. Older UI versions keep
   * the padding configured by their scrollview implementation. */
  ldk_ui_set_padding(ui, ui->theme.panel_padding);
#endif
  return scroll;
}

static void s_editor_inspector_component_title(
    const char *name, char *buffer, size_t capacity)
{
  const char *source = name != NULL ? name : "Unknown component";
  size_t used = 0u;

  if (buffer == NULL || capacity == 0u)
  {
    return;
  }

  if (strncmp(source, "LDK", 3u) == 0 && isupper((unsigned char)source[3]))
  {
    source += 3;
  }
  for (size_t i = 0u; source[i] != '\0' && used + 1u < capacity; ++i)
  {
    unsigned char letter = (unsigned char)source[i];
    if (i > 0u && isupper(letter) &&
        (islower((unsigned char)source[i - 1u]) ||
            (isupper((unsigned char)source[i - 1u]) &&
                islower((unsigned char)source[i + 1u]))) &&
        used + 2u < capacity)
    {
      buffer[used++] = ' ';
    }
    buffer[used++] = letter < 128u ? (char)toupper(letter) : (char)letter;
  }
  buffer[used] = '\0';
}

static void s_editor_inspector_column_update(LDKEditorContext *editor)
{
  ldk_editor_ui_row_column_update(editor);
}

void ldki_editor_inspector_row_begin(
    LDKEditorContext *editor, const char *label)
{
  ldk_editor_ui_row_begin(editor, label, ldki_editor_inspector_row_group_depth());
}

static void s_editor_inspector_area_state_sync(LDKEntity entity)
{
  if (s_editor_inspector_area_state.valid &&
      ldki_editor_entity_equal(s_editor_inspector_area_state.entity, entity))
  {
    return;
  }

  ldki_editor_inspector_edit_state_clear();
  memset(
      &s_editor_inspector_area_state, 0, sizeof(s_editor_inspector_area_state));
  s_editor_inspector_area_state.entity = entity;
  s_editor_inspector_area_state.valid = true;
}

static i32 s_editor_inspector_collapsed_component_index(u32 component_type)
{
  for (u32 i = 0; i < s_editor_inspector_area_state.collapsed_component_count;
      i++)
  {
    if (s_editor_inspector_area_state.collapsed_component_types[i] ==
        component_type)
    {
      return (i32)i;
    }
  }

  return -1;
}

static bool s_editor_inspector_default_for_domain(u32 domain)
{
  if (domain == LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_ARRAY ||
      domain == LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_TERRAIN_ITEM)
  {
    return s_editor_inspector_expand_arrays;
  }
  if (domain == LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_SYSTEM_HEADER)
  {
    return s_editor_inspector_expand_systems;
  }
  return s_editor_inspector_expand_groups;
}

static bool s_editor_inspector_default_or_selection(bool global_default)
{
  return s_editor_inspector_selection_override_valid
      ? s_editor_inspector_selection_override_expanded
      : global_default;
}

static bool s_editor_inspector_component_expanded(u32 component_type)
{
  i32 index = s_editor_inspector_collapsed_component_index(component_type);
  return index >= 0
      ? s_editor_inspector_area_state.component_expanded[index]
      : s_editor_inspector_default_or_selection(
            s_editor_inspector_expand_components);
}

static void s_editor_inspector_component_expanded_set(
    u32 component_type, bool expanded)
{
  i32 index = s_editor_inspector_collapsed_component_index(component_type);
  if (index >= 0)
  {
    s_editor_inspector_area_state.component_expanded[index] = expanded;
    return;
  }
  if (expanded == s_editor_inspector_default_or_selection(
          s_editor_inspector_expand_components) ||
      s_editor_inspector_area_state.collapsed_component_count >=
          LDK_ENTITY_MAX_COMPONENTS)
  {
    return;
  }
  u32 entry = s_editor_inspector_area_state.collapsed_component_count++;
  s_editor_inspector_area_state.collapsed_component_types[entry] =
      component_type;
  s_editor_inspector_area_state.component_expanded[entry] = expanded;
}


static i32 s_editor_inspector_collapsed_group_index(
    u32 domain, u64 owner_id, u32 group_index)
{
  for (u32 i = 0; i < s_editor_inspector_collapsed_group_count; ++i)
  {
    const LDKEditorInspectorCollapsedGroup *group =
        &s_editor_inspector_collapsed_groups[i];
    if (group->domain == domain && group->owner_id == owner_id &&
        group->group_index == group_index)
    {
      return (i32)i;
    }
  }
  return -1;
}

bool ldki_editor_inspector_group_expanded(
    u32 domain, u64 owner_id, u32 group_index)
{
  i32 index = s_editor_inspector_collapsed_group_index(
      domain, owner_id, group_index);
  return index >= 0
      ? s_editor_inspector_collapsed_groups[index].expanded
      : s_editor_inspector_default_or_selection(
            s_editor_inspector_default_for_domain(domain));
}

void ldki_editor_inspector_group_expanded_set(
    u32 domain, u64 owner_id, u32 group_index, bool expanded)
{
  i32 index = s_editor_inspector_collapsed_group_index(
      domain, owner_id, group_index);
  if (index >= 0)
  {
    s_editor_inspector_collapsed_groups[index].expanded = expanded;
    return;
  }
  if (expanded == s_editor_inspector_default_or_selection(
          s_editor_inspector_default_for_domain(domain)))
  {
    return;
  }
  if (s_editor_inspector_collapsed_group_count ==
      s_editor_inspector_collapsed_group_capacity)
  {
    u32 capacity = s_editor_inspector_collapsed_group_capacity == 0u
        ? 32u : s_editor_inspector_collapsed_group_capacity * 2u;
    LDKEditorInspectorCollapsedGroup *groups =
        (LDKEditorInspectorCollapsedGroup *)realloc(
            s_editor_inspector_collapsed_groups, sizeof(*groups) * capacity);
    if (!groups)
    {
      return;
    }
    s_editor_inspector_collapsed_groups = groups;
    s_editor_inspector_collapsed_group_capacity = capacity;
  }
  LDKEditorInspectorCollapsedGroup *group =
      &s_editor_inspector_collapsed_groups[
          s_editor_inspector_collapsed_group_count++];
  group->domain = domain;
  group->owner_id = owner_id;
  group->group_index = group_index;
  group->expanded = expanded;
}

/* Built-in TerrainComponent collections participate in the same group
 * expansion store as reflected component groups. The key is stable within
 * a selection; selection changes clear these overrides automatically. */
static u32 s_editor_inspector_terrain_fold_domain(u32 fold_group)
{
  return fold_group >= LDK_EDITOR_TERRAIN_FOLD_FIRST_ITEM
      ? LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_TERRAIN_ITEM
      : LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_TERRAIN;
}

bool ldki_editor_inspector_terrain_fold_expanded(u32 fold_group, u64 key)
{
  return ldki_editor_inspector_group_expanded(
      s_editor_inspector_terrain_fold_domain(fold_group), key, fold_group);
}

void ldki_editor_inspector_terrain_fold_expanded_set(
    u32 fold_group, u64 key, bool expanded)
{
  ldki_editor_inspector_group_expanded_set(
      s_editor_inspector_terrain_fold_domain(fold_group), key, fold_group, expanded);
}

void ldki_editor_inspector_terrain_fold_forget(u32 fold_group, u64 key)
{
  i32 index = s_editor_inspector_collapsed_group_index(
      s_editor_inspector_terrain_fold_domain(fold_group), key, fold_group);
  if (index < 0) return;
  const u32 slot = (u32)index;
  if (slot + 1u < s_editor_inspector_collapsed_group_count)
    memmove(&s_editor_inspector_collapsed_groups[slot],
        &s_editor_inspector_collapsed_groups[slot + 1u],
        (size_t)(s_editor_inspector_collapsed_group_count - slot - 1u) *
            sizeof(s_editor_inspector_collapsed_groups[0]));
  --s_editor_inspector_collapsed_group_count;
}

static void s_editor_inspector_selection_sync(LDKEditorContext *editor)
{
  LDKEditorInspectorSelection selection = {0};
  if (editor->scene_properties_selected)
  {
    selection.kind = LDK_EDITOR_INSPECTOR_SELECTION_SCENE;
  }
  else if (editor->selected_system_id != 0u)
  {
    selection.kind = LDK_EDITOR_INSPECTOR_SELECTION_SYSTEM;
    selection.owner = editor->selected_system_id;
  }
  else if (!x_handle_is_null(editor->selected_entity))
  {
    selection.kind = LDK_EDITOR_INSPECTOR_SELECTION_ENTITY;
    selection.owner = ((u64)editor->selected_entity.version << 32) |
        editor->selected_entity.index;
  }
  else if (editor->selected_material_file.length != 0 &&
           !x_handle_is_null(editor->selected_material_asset.h))
  {
    selection.kind = LDK_EDITOR_INSPECTOR_SELECTION_MATERIAL;
    selection.owner = ((u64)editor->selected_material_asset.h.version << 32) |
        editor->selected_material_asset.h.index;
  }

  if (selection.kind != LDK_EDITOR_INSPECTOR_SELECTION_NONE)
    editor->selected_script = (LDKAssetPath){0};
  else if (editor->selected_script.length)
    selection.kind = LDK_EDITOR_INSPECTOR_SELECTION_SCRIPT;

  /* A new hierarchy selection supersedes File Explorer's material Inspector. */
  if (selection.kind != LDK_EDITOR_INSPECTOR_SELECTION_MATERIAL &&
      selection.kind != LDK_EDITOR_INSPECTOR_SELECTION_NONE)
  {
    editor->selected_material_asset = ldk_asset_material_null();
    editor->selected_material_file = (XFSPath){0};
    editor->selected_material_readonly = false;
  }

  if (selection.kind == s_editor_inspector_selection.kind &&
      selection.owner == s_editor_inspector_selection.owner)
  {
    return;
  }
  s_editor_inspector_selection = selection;
  memset(&s_editor_inspector_layers_state, 0,
      sizeof(s_editor_inspector_layers_state));
  s_editor_inspector_selection_override_valid = false;
  s_editor_inspector_area_state.collapsed_component_count = 0u;
  s_editor_inspector_collapsed_group_count = 0u;
  ldki_editor_inspector_material_folds_set(s_editor_inspector_expand_groups);
}

/* Expand/Contract are scoped to the current Inspector selection and never
 * modify the global defaults shown in the dropdown. */
static void s_editor_inspector_folds_set(bool expanded)
{
  if (s_editor_inspector_selection.kind == LDK_EDITOR_INSPECTOR_SELECTION_NONE)
  {
    return;
  }
  s_editor_inspector_selection_override_valid = true;
  s_editor_inspector_selection_override_expanded = expanded;
  s_editor_inspector_area_state.collapsed_component_count = 0u;
  s_editor_inspector_collapsed_group_count = 0u;
  ldki_editor_inspector_material_folds_set(expanded);
}

static void s_editor_inspector_default_option(LDKEditorContext *editor,
    const char *label, const char *key, bool *expanded)
{
  LDKUIContext *ui = &editor->ui;
  ldk_ui_push_id_cstr(ui, label);
  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  ldk_ui_begin_horizontal(ui);
  ldk_ui_set_next_weight(ui, 0.0f);
  bool next = ldk_ui_toggle(ui, *expanded);
  if (next != *expanded)
  {
    if (ldki_editor_ini_bool_write(&editor->editor_config_path, key, next))
    {
      *expanded = next;
    }
    else
    {
      ldki_editor_log_warning(
          editor, "Could not save the Inspector On Show preference.");
    }
  }
  ldk_ui_set_next_weight(ui, 1.0f);
  ldk_ui_label(ui, label);
  ldk_ui_end_horizontal(ui);
  ldk_ui_pop_id(ui);
}

static void s_editor_inspector_folds_toolbar_draw(LDKEditorContext *editor)
{
  const LDKUIId popup_id = 0x49464F50u;
  LDKUIContext *ui = &editor->ui;
  ldk_ui_push_id_cstr(ui, "inspector_folds_toolbar");
  ldk_ui_set_next_height(ui, ldk_ui_px(
      LDK_UI_DEFAULT_CONTROL_HEIGHT + 2.0f * LDK_UI_DEFAULT_PADDING));
  ldk_ui_begin_horizontal(ui);
  ldk_ui_begin_disabled(ui,
      s_editor_inspector_selection.kind == LDK_EDITOR_INSPECTOR_SELECTION_NONE);
  ldk_ui_set_next_weight(ui, 0.0f);
  bool expand = ldk_ui_button_flat(ui, "Expand all");
  ldk_ui_set_next_weight(ui, 0.0f);
  bool contract = ldk_ui_button_flat(ui, "Contract all");
  ldk_ui_end_disabled(ui);
  ldk_ui_set_next_weight(ui, 1.0f);
  ldk_ui_combo_box_popup(ui, "On Show", popup_id);
  LDKUIRect combo_rect = ldk_ui_last_bounding_rect(ui);
  ldk_ui_end_horizontal(ui);

  if (expand || contract)
  {
    s_editor_inspector_folds_set(expand);
  }

  if (ldk_ui_begin_popup(ui, popup_id))
  {
    float popup_width = combo_rect.w > 190.0f ? combo_rect.w : 190.0f;
    ldk_ui_set_next_width(ui, ldk_ui_px(popup_width));
    s_editor_inspector_default_option(
        editor, "Expand Systems", "inspector_expand_systems",
        &s_editor_inspector_expand_systems);
    ldk_ui_set_next_width(ui, ldk_ui_px(popup_width));
    s_editor_inspector_default_option(
        editor, "Expand Components", "inspector_expand_components",
        &s_editor_inspector_expand_components);
    ldk_ui_set_next_width(ui, ldk_ui_px(popup_width));
    s_editor_inspector_default_option(
        editor, "Expand Groups", "inspector_expand_groups",
        &s_editor_inspector_expand_groups);
    ldk_ui_set_next_width(ui, ldk_ui_px(popup_width));
    s_editor_inspector_default_option(
        editor, "Expand Arrays", "inspector_expand_arrays",
        &s_editor_inspector_expand_arrays);
    ldk_ui_end_popup(ui);
  }
  ldk_ui_pop_id(ui);
}

static bool s_editor_inspector_parse_flags(const char *text, u16 *out_value)
{
  char *end = NULL;
  unsigned long value;

  if (!text || !out_value)
  {
    return false;
  }

  value = strtoul(text, &end, 0);

  if (end == text || value > 0xfffful)
  {
    return false;
  }

  *out_value = (u16)value;
  return true;
}

static void s_editor_inspector_flags_format(
    char *out, size_t out_size, u16 value)
{
  snprintf(out, out_size, "0x%04X", (u32)value);
}

static bool s_editor_inspector_flag_button(
    LDKUIContext *ui, const char *label, bool active)
{
  rgba32 bg;
  rgba32 bg_hovered;
  rgba32 border;
  rgba32 border_hovered;
  rgba32 text;
  rgba32 text_hovered;
  bool clicked;

  if (!active)
  {
    return ldk_ui_button(ui, label);
  }

  bg = ui->theme.colors[LDK_UI_COLOR_CONTROL_BG];
  bg_hovered = ui->theme.colors[LDK_UI_COLOR_CONTROL_BG_HOVERED];
  border = ui->theme.colors[LDK_UI_COLOR_CONTROL_BORDER];
  border_hovered = ui->theme.colors[LDK_UI_COLOR_CONTROL_BORDER_HOVERED];
  text = ui->theme.colors[LDK_UI_COLOR_CONTROL_TEXT];
  text_hovered = ui->theme.colors[LDK_UI_COLOR_CONTROL_TEXT_HOVERED];

  ui->theme.colors[LDK_UI_COLOR_CONTROL_BG] =
      ui->theme.colors[LDK_UI_COLOR_CONTROL_BG_ACTIVE];
  ui->theme.colors[LDK_UI_COLOR_CONTROL_BG_HOVERED] =
      ui->theme.colors[LDK_UI_COLOR_CONTROL_BG_ACTIVE_HOVERED];
  ui->theme.colors[LDK_UI_COLOR_CONTROL_BORDER] =
      ui->theme.colors[LDK_UI_COLOR_CONTROL_BORDER_ACTIVE];
  ui->theme.colors[LDK_UI_COLOR_CONTROL_BORDER_HOVERED] =
      ui->theme.colors[LDK_UI_COLOR_CONTROL_BORDER_ACTIVE_HOVERED];
  ui->theme.colors[LDK_UI_COLOR_CONTROL_TEXT] =
      ui->theme.colors[LDK_UI_COLOR_CONTROL_TEXT_ACTIVE];
  ui->theme.colors[LDK_UI_COLOR_CONTROL_TEXT_HOVERED] =
      ui->theme.colors[LDK_UI_COLOR_CONTROL_TEXT_ACTIVE_HOVERED];

  clicked = ldk_ui_button(ui, label);

  ui->theme.colors[LDK_UI_COLOR_CONTROL_BG] = bg;
  ui->theme.colors[LDK_UI_COLOR_CONTROL_BG_HOVERED] = bg_hovered;
  ui->theme.colors[LDK_UI_COLOR_CONTROL_BORDER] = border;
  ui->theme.colors[LDK_UI_COLOR_CONTROL_BORDER_HOVERED] = border_hovered;
  ui->theme.colors[LDK_UI_COLOR_CONTROL_TEXT] = text;
  ui->theme.colors[LDK_UI_COLOR_CONTROL_TEXT_HOVERED] = text_hovered;

  return clicked;
}

static void s_editor_inspector_flags_state_sync(LDKEntity entity, u16 value)
{
  if (s_editor_inspector_flags_state.valid &&
      ldki_editor_entity_equal(s_editor_inspector_flags_state.entity, entity))
  {
    return;
  }

  memset(&s_editor_inspector_flags_state, 0,
      sizeof(s_editor_inspector_flags_state));
  s_editor_inspector_flags_state.entity = entity;
  s_editor_inspector_flags_state.draft_value = value;
  s_editor_inspector_flags_state.valid = true;
  s_editor_inspector_flags_format(s_editor_inspector_flags_state.input,
      sizeof(s_editor_inspector_flags_state.input), value);
}

/* Shared 16-bit selector for tags and camera layers. Draft changes are
 * committed only by OK; Cancel is non-destructive. */
static bool s_editor_inspector_mask_selector(LDKEditorContext *editor,
    LDKEditorInspectorFlagsState *state, bool layers, bool popup)
{
  LDKUIContext *ui = &editor->ui;
  for (u32 row = 0; row < 8; row++)
  {
    ldk_ui_begin_horizontal(ui);

    for (u32 column = 0; column < 2; column++)
    {
      u32 bit = row * 2u + column;
      u16 mask = (u16)(1u << bit);
      char label[LDK_EDITOR_TAG_NAME_CAPACITY + 16];

      snprintf(label, sizeof(label), "%u: %s", bit,
          layers ? ldki_editor_layer_name_get(editor, bit)
                 : ldki_editor_tag_name_get(editor, bit));

      ldk_ui_push_id_u32(ui, bit);
      ldk_ui_set_next_width(ui, popup ? ldk_ui_px(170.0f) : ldk_ui_fill());
      if (s_editor_inspector_flag_button(ui, label,
              (state->draft_value & mask) != 0))
      {
        state->draft_value ^= mask;
        s_editor_inspector_flags_format(state->input,
            sizeof(state->input),
            state->draft_value);
      }
      ldk_ui_pop_id(ui);
    }

    ldk_ui_end_horizontal(ui);
  }

  ldk_ui_begin_horizontal(ui);
  ldk_ui_spacer(ui);
  ldk_ui_set_next_width(ui, ldk_ui_px(80.0f));
  bool cancel = ldk_ui_button(ui, "Cancel");
  ldk_ui_set_next_width(ui, ldk_ui_px(80.0f));
  bool ok = ldk_ui_button(ui, "OK");
  ldk_ui_end_horizontal(ui);

  if (ok || cancel)
    state->selector_open = false;
  return ok && !cancel;
}

bool ldki_editor_layer_mask_selector(LDKEditorContext *editor,
    u16 *draft, bool *open)
{
  LDKEditorInspectorFlagsState state = {.draft_value = *draft, .selector_open = true};
  bool commit = s_editor_inspector_mask_selector(editor, &state, true, true);
  *draft = state.draft_value;
  *open = state.selector_open;
  return commit;
}

static void s_editor_inspector_flags_selector(
    LDKEditorContext *editor, LDKECS *ecs, LDKEntity entity)
{
  LDKUIContext *ui = &editor->ui;
  ldk_ui_push_id_cstr(ui, "entity_flags_selector");
  if (s_editor_inspector_mask_selector(editor,
          &s_editor_inspector_flags_state, false, false) &&
      ldk_entity_flags_get(&ecs->entity, entity) !=
          s_editor_inspector_flags_state.draft_value)
  {
    ldk_entity_flags_set(&ecs->entity, entity,
        s_editor_inspector_flags_state.draft_value);
    ldki_editor_scene_dirty_set(editor, true);
  }
  if (!s_editor_inspector_flags_state.selector_open)
    s_editor_inspector_flags_format(s_editor_inspector_flags_state.input,
        sizeof(s_editor_inspector_flags_state.input),
        ldk_entity_flags_get(&ecs->entity, entity));
  ldk_ui_pop_id(ui);
}

bool ldki_editor_inspector_layer_mask_draw(LDKEditorContext *editor,
    LDKEntity entity, u32 component_type, const char *field_label,
    u32 current, u32 *out_value)
{
  LDKUIContext *ui = &editor->ui;
  u32 index = component_type == LDK_BUILTIN_COMPONENT_TYPE_CAMERA ? 0u :
      component_type == LDK_BUILTIN_COMPONENT_TYPE_SPRING_ARM ? 1u : 2u;
  LDKEditorInspectorFlagsState *state = &s_editor_inspector_layers_state[index];
  u16 value = (u16)current;
  if (!state->valid || !ldki_editor_entity_equal(state->entity, entity))
  {
    memset(state, 0, sizeof(*state));
    state->entity = entity;
    state->valid = true;
  }
  ldk_ui_push_id_u32(ui, entity.index);
  ldk_ui_push_id_u32(ui, entity.version);
  ldki_editor_inspector_row_begin(editor, field_label);
  u16 shown = state->selector_open ? state->draft_value : value;
  char label[32];
  if (shown == LDK_LAYER_MASK_ALL)
    snprintf(label, sizeof(label), "All Layers");
  else if (!shown)
    snprintf(label, sizeof(label), "None");
  else
    s_editor_inspector_flags_format(label, sizeof(label), shown);
  if (ldk_ui_button(ui, label))
  {
    state->selector_open = !state->selector_open;
    state->draft_value = value;
  }
  ldk_ui_end_horizontal(ui);

  bool changed = false;
  if (state->selector_open &&
      s_editor_inspector_mask_selector(editor, state, true, false))
  {
    *out_value = state->draft_value;
    changed = *out_value != current;
  }
  ldk_ui_pop_id(ui);
  ldk_ui_pop_id(ui);
  return changed;
}

static void s_editor_inspector_flags_draw(
    LDKEditorContext *editor, LDKECS *ecs, LDKEntity entity)
{
  LDKUIContext *ui = &editor->ui;
  u16 flags = ldk_entity_flags_get(&ecs->entity, entity);
  u16 shown_value;
  u32 result;

  s_editor_inspector_flags_state_sync(entity, flags);
  shown_value = s_editor_inspector_flags_state.selector_open
      ? s_editor_inspector_flags_state.draft_value
      : flags;

  if (s_editor_inspector_flags_state.input_id == 0 ||
      ui->focused_id != s_editor_inspector_flags_state.input_id)
  {
    s_editor_inspector_flags_format(s_editor_inspector_flags_state.input,
        sizeof(s_editor_inspector_flags_state.input), shown_value);
  }

  ldk_ui_push_id_cstr(ui, "entity_flags");
  ldk_ui_push_id_u32(ui, entity.index);
  ldk_ui_push_id_u32(ui, entity.version);
  ldki_editor_inspector_row_begin(editor, "Flags");

  result = ldk_ui_input_box(ui, s_editor_inspector_flags_state.input,
      (u32)sizeof(s_editor_inspector_flags_state.input));
  s_editor_inspector_flags_state.input_id = ui->last_id;

  if ((result & LDK_UI_INPUT_BOX_CHANGED) != 0)
  {
    u16 parsed;

    if (s_editor_inspector_parse_flags(
            s_editor_inspector_flags_state.input, &parsed))
    {
      if (s_editor_inspector_flags_state.selector_open)
      {
        s_editor_inspector_flags_state.draft_value = parsed;
      }
      else if (parsed != flags)
      {
        ldk_entity_flags_set(&ecs->entity, entity, parsed);
        ldki_editor_scene_dirty_set(editor, true);
      }
    }
  }

  if ((result & (LDK_UI_INPUT_BOX_COMMITTED | LDK_UI_INPUT_BOX_CANCELED)) != 0)
  {
    u16 value = s_editor_inspector_flags_state.selector_open
        ? s_editor_inspector_flags_state.draft_value
        : ldk_entity_flags_get(&ecs->entity, entity);
    s_editor_inspector_flags_format(s_editor_inspector_flags_state.input,
        sizeof(s_editor_inspector_flags_state.input), value);
  }

  ldk_ui_set_next_width(ui, ldk_ui_px(28.0f));
  if (ldk_ui_button(ui, "..."))
  {
    if (s_editor_inspector_flags_state.selector_open)
    {
      s_editor_inspector_flags_state.selector_open = false;
      s_editor_inspector_flags_format(s_editor_inspector_flags_state.input,
          sizeof(s_editor_inspector_flags_state.input),
          ldk_entity_flags_get(&ecs->entity, entity));
    }
    else
    {
      s_editor_inspector_flags_state.draft_value =
          ldk_entity_flags_get(&ecs->entity, entity);
      s_editor_inspector_flags_state.selector_open = true;
      s_editor_inspector_flags_format(s_editor_inspector_flags_state.input,
          sizeof(s_editor_inspector_flags_state.input),
          s_editor_inspector_flags_state.draft_value);
    }
  }
  ldk_ui_end_horizontal(ui);
  ldk_ui_pop_id(ui);
  ldk_ui_pop_id(ui);
  ldk_ui_pop_id(ui);

  if (s_editor_inspector_flags_state.selector_open)
  {
    s_editor_inspector_flags_selector(editor, ecs, entity);
  }
}

static void s_editor_inspector_environment_map_draw(
    LDKEditorContext *editor, LDKAssetPath *reference)
{
  LDKAssetInfo info = {0};
  info.asset_path = *reference;
  XFSPath selected = {0};
  LDKEditorUIRowSlotAction action = ldk_editor_ui_row_slot_skybox(editor,
      "Environment Map", 0, reference->length ? &info : NULL, false, true,
      reference->length != 0, &selected, NULL);
  if (action == LDK_EDITOR_UI_ROW_SLOT_CLEAR)
  {
    memset(reference, 0, sizeof(*reference));
  }
  else if (action == LDK_EDITOR_UI_ROW_SLOT_ASSIGN &&
      ldki_editor_asset_reference_assign(editor, LDK_FIELD_ASSET_SKYBOX,
          reference->buf, sizeof(reference->buf), &selected))
  {
    reference->length = strlen(reference->buf);
  }
}

static void s_editor_inspector_scene_properties_draw(
    LDKEditorContext *editor)
{
  const LDKSceneProperties *current;
  LDKSceneProperties properties;
  LDKComponentMeta meta = s_editor_scene_properties_meta;
  LDKEntity key = x_handle_null();

  if (!editor)
  {
    return;
  }

  current = ldk_scene_properties_get();
  if (!current)
  {
    ldk_ui_label(&editor->ui, "Scene properties unavailable.");
    return;
  }

  properties = *current;

  ldk_ui_push_id_cstr(&editor->ui, "scene_properties");
  ldk_ui_set_next_height(&editor->ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  ldk_ui_begin_horizontal(&editor->ui);
  ldk_ui_set_next_weight(&editor->ui, 1.0f);
  ldk_ui_label(&editor->ui, "Scene Properties");

  if (editor->editor_state != LDK_EDITOR_STATE_STOPED)
  {
    LDKUIIcon apply_icon = {0};
    apply_icon.size = ldk_sizef(
        LDK_UI_DEFAULT_CONTROL_HEIGHT, LDK_UI_DEFAULT_CONTROL_HEIGHT);
    apply_icon.texture =
        ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
    apply_icon.color =
        editor->ui.theme.colors[LDK_UI_COLOR_ICON_TINT];
    apply_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_HEART];

    ldk_ui_set_next_width(&editor->ui, ldk_ui_px(24.0f));
    ldk_ui_begin_disabled(&editor->ui,
        !ldki_editor_scene_play_apply_available(editor));
    if (ldk_ui_icon_button(&editor->ui, apply_icon, "") &&
        !ldki_editor_scene_play_apply_scene_properties(editor))
    {
      ldki_editor_log_error(
          editor, "Failed to apply Scene Properties changes.");
    }
    ldk_ui_end_disabled(&editor->ui);
  }

  ldk_ui_end_horizontal(&editor->ui);
  ldk_ui_horizontal_line(&editor->ui);

  for (u32 i = 0; i < meta.field_count; ++i)
  {
    if (meta.fields[i].offset == offsetof(LDKSceneProperties, environment_intensity))
    {
      s_editor_inspector_environment_map_draw(editor, &properties.environment_map);
    }
    ldki_editor_inspector_field_draw(
        editor, key, 0, &meta, &meta.fields[i], &properties);
  }

  if (isfinite(properties.ambient_intensity) &&
      properties.ambient_intensity >= 0.0f &&
      isfinite(properties.fog_density) && properties.fog_density >= 0.0f &&
      isfinite(properties.fog_start) && properties.fog_start >= 0.0f &&
      (properties.ambient_sky_color != current->ambient_sky_color ||
          properties.ambient_ground_color != current->ambient_ground_color ||
          properties.ambient_intensity != current->ambient_intensity ||
          properties.environment_intensity != current->environment_intensity ||
          strcmp(properties.environment_map.buf, current->environment_map.buf) ||
          properties.fog_enabled != current->fog_enabled ||
          properties.fog_color != current->fog_color ||
          properties.fog_density != current->fog_density ||
          properties.fog_start != current->fog_start))
  {
    if (ldk_scene_properties_set(&properties) &&
        editor->editor_state == LDK_EDITOR_STATE_STOPED)
    {
      ldki_editor_scene_dirty_set(editor, true);
    }
  }

  ldk_ui_pop_id(&editor->ui);
}

static LDKEntity s_editor_inspector_system_key(u64 id)
{
  LDKEntity key = x_handle_null();
  key.index = (u32)id;
  key.version = (u32)(id >> 32u);
  return key;
}

static void s_editor_inspector_system_grouping_draw(
    LDKEditorContext *editor, LDKSceneSystems *systems, u64 system_id)
{
  (void)systems;
  LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
  LDKSystemDesc desc = {0};
  if (!editor || !registry || !registry->is_initialized ||
      !ldk_system_registry_find_by_id(registry, system_id, &desc))
  {
    return;
  }
  LDKUIContext *ui = &editor->ui;
  char label[64];
  snprintf(label, sizeof(label), "0x%016" PRIx64,
      ldk_ecs_grouping_id(desc.component_types, desc.component_count));
  ldk_editor_ui_row_label(editor, "Group ID",
      ldki_editor_inspector_row_group_depth(), label);
  if (!desc.component_count)
  {
    ldk_editor_ui_row_label(editor, "Components",
        ldki_editor_inspector_row_group_depth(), "None (global system)");
  }
  for (u32 i = 0; i < desc.component_count; ++i)
  {
    const char *name = ldk_component_name_get(
        ldk_ecs_component_registry_get(), desc.component_types[i]);
    snprintf(label, sizeof(label), "0x%08x", desc.component_types[i]);
    ldk_editor_ui_row_label(editor, i == 0 ? "Components" : "",
        ldki_editor_inspector_row_group_depth(), name ? name : label);
  }
}

static bool s_editor_inspector_system_draw(
    LDKEditorContext *editor, LDKGame *game, u64 system_id)
{
  LDKSceneSystems *systems;
  const LDKSystemMeta *meta;
  u32 system_index;
  LDKUIContext *ui;
  LDKUIIcon icon = {0};
  char name[256];

  if (!editor || system_id == 0)
  {
    return false;
  }

  systems = ldki_editor_scene_systems_current(editor);
  if (!ldki_editor_scene_system_index(systems, system_id, &system_index))
  {
    return false;
  }

  ui = &editor->ui;
  meta = ldki_editor_scene_system_meta(game, system_id);
  if (meta && meta->name)
  {
    snprintf(name, sizeof(name), "%s", meta->name);
  }
  else
  {
    snprintf(name, sizeof(name), "<missing system> 0x%016" PRIx64, system_id);
  }

  icon.size =
      ldk_sizef(LDK_UI_DEFAULT_CONTROL_HEIGHT, LDK_UI_DEFAULT_CONTROL_HEIGHT);
  icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.color = editor->ui.theme.colors[LDK_UI_COLOR_ICON_TINT];
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_SYSTEM];

  ldk_ui_push_id_cstr(ui, "system");
  ldk_ui_push_id_u32(ui, (u32)system_id);
  ldk_ui_push_id_u32(ui, (u32)(system_id >> 32u));

  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  ldk_ui_begin_horizontal(ui);
  ldk_ui_set_next_width(ui, ldk_ui_px(icon.size.w));
  ldk_ui_icon_label(ui, icon, "");
  bool expanded = ldki_editor_inspector_group_expanded(
      LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_SYSTEM_HEADER, system_id, 0u);
  bool next = ldk_ui_tree_node(
      ui, name, expanded, 0u, LDK_UI_TREE_NODE_NONE);
  if (next != expanded)
  {
    ldki_editor_inspector_group_expanded_set(
        LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_SYSTEM_HEADER, system_id, 0u, next);
  }
  ldk_ui_end_horizontal(ui);

  if (editor->editor_state != LDK_EDITOR_STATE_STOPED)
  {
    const LDKUIId apply_id = LDK_INSPECTOR_LIKE_BUTTON_ID;
    LDKUIRect header_rect = ldk_ui_last_rect(ui);
    LDKUIRect apply_rect = header_rect;
    LDKUIIcon apply_icon = icon;
    bool can_apply = ldki_editor_scene_play_apply_available(editor);

    apply_rect.x += apply_rect.w - 24.0f - LDK_UI_DEFAULT_PADDING;
    apply_rect.w = 24.0f;
    apply_rect.h = LDK_UI_DEFAULT_CONTROL_HEIGHT;
    apply_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_HEART];
    apply_icon.color = editor->ui.theme.colors[LDK_UI_COLOR_ICON_TINT];

    ldk_ui_begin_disabled(ui, !can_apply);
    if (ldk_ui_widget_icon_button(
            ui, apply_id, apply_icon, "", apply_rect) &&
        !ldki_editor_scene_play_apply_system(editor, system_id))
    {
      ldki_editor_log_error(
          editor, "Failed to apply system changes to scene.");
    }
    ldk_ui_end_disabled(ui);

    /* Runtime-only per-system suspension; preserve initialization and data. */
    LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
    if (registry && ldk_system_registry_system_is_started(registry, system_id))
    {
      LDKUIRect pause_rect = header_rect;
      LDKUIIcon pause_icon = icon;
      bool paused = ldk_system_registry_system_is_paused(registry, system_id);
      pause_rect.x += pause_rect.w - 48.0f -
                      2.0f * LDK_UI_DEFAULT_PADDING;
      pause_rect.w = 24.0f;
      pause_rect.h = LDK_UI_DEFAULT_CONTROL_HEIGHT;
      pause_icon.uv = ldk_editor_icon_rects[paused
          ? LDK_EDITOR_ICON_BUTTON_PLAY
          : LDK_EDITOR_ICON_BUTTON_PAUSE];
      if (ldk_ui_widget_icon_button(
              ui, 0x53504155u, pause_icon, "", pause_rect) &&
          !ldk_system_registry_system_pause_set(registry, system_id, !paused))
      {
        ldki_editor_log_error(editor, "Failed to change system pause state.");
      }
    }
  }

  if (!next)
  {
    ldk_ui_pop_id(ui);
    ldk_ui_pop_id(ui);
    ldk_ui_pop_id(ui);
    return true;
  }

  s_editor_inspector_system_grouping_draw(editor, systems, system_id);
  ldk_ui_horizontal_line(ui);

  if (!meta)
  {
    ldk_ui_label(ui, "System metadata unavailable.");
  }
  else if (meta->size == 0)
  {
    ldk_ui_label(ui, "This system has no data fields.");
  }
  else
  {
    void *data = ldk_scene_systems_data_get(systems, system_id);
    u32 data_size = systems->data_sizes ? systems->data_sizes[system_index] : 0;

    if (!data || data_size != meta->size)
    {
      ldk_ui_label(ui, "System data unavailable.");
    }
    else if (!meta->fields || meta->field_count == 0)
    {
      ldk_ui_label(ui, "No inspectable data fields.");
    }
    else
    {
      LDKComponentMeta field_meta = {0};
      LDKEntity key = s_editor_inspector_system_key(system_id);
      field_meta.name = meta->name;
      field_meta.size = meta->size;
      field_meta.fields = meta->fields;
      field_meta.field_count = meta->field_count;
      field_meta.groups = meta->groups;
      field_meta.group_count = meta->group_count;

      ldki_editor_inspector_fields_draw(editor, key, 0, &field_meta, data,
          LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_SYSTEM, system_id);
    }
  }

  ldk_ui_pop_id(ui);
  ldk_ui_pop_id(ui);
  ldk_ui_pop_id(ui);
  return true;
}

static void s_editor_inspector_add_component_draw(
    LDKEditorContext *editor, LDKECS *ecs, LDKGame *game, LDKEntity entity)
{
  static LDKEditorSearch search;
  const LDKUIId popup_id = 0x41434D50u;
  LDKUIContext *ui;
  LDKUIRect button_rect;
  float popup_content_width;
  u32 available_count = 0;
  bool added = false;
  bool open_popup;

  if (!editor || !ecs || !game)
  {
    return;
  }

  ui = &editor->ui;

  ldk_ui_set_next_width(ui, ldk_ui_fill());
  open_popup = ldk_ui_button(ui, "+ Add Component");
  button_rect = ldk_ui_last_bounding_rect(ui);
  if (open_popup)
  {
    LDKUIPoint popup_position = {
        button_rect.x,
        button_rect.y + button_rect.h,
    };
    ldki_editor_search_reset(&search);
    search.focus_requested = true;
    ldk_ui_open_popup_at(ui, popup_id, popup_position);
  }

  popup_content_width =
      button_rect.w > LDK_UI_DEFAULT_PADDING * 2.0f
          ? button_rect.w - LDK_UI_DEFAULT_PADDING * 2.0f
          : 0.0f;

  if (!ldki_editor_search_popup_begin(ui, &search, popup_id,
          popup_content_width))
  {
    return;
  }

  if (!game->metadata_count || !game->metadata_get)
  {
    ldk_ui_label(ui, "Component metadata unavailable.");
    ldki_editor_search_popup_end(ui, &search, popup_id, 0);
    return;
  }

  u32 metadata_count = game->metadata_count();
  for (u32 i = 0; i < metadata_count; ++i)
  {
    const LDKComponentMeta *meta = game->metadata_get(i);
    const char *component_name;
    u32 component_type;

    if (!meta)
    {
      continue;
    }

    component_type = ldk_scene_component_meta_runtime_type(meta);
    LDKComponentDesc component_desc = {0};
    if (!ldk_component_desc_get(
            &ecs->component, component_type, &component_desc) ||
        (component_desc.flags & LDK_COMPONENT_FLAG_HIDE_IN_INSPECTOR) != 0u ||
        ldk_entity_component_has(&ecs->entity, entity, component_type))
    {
      continue;
    }

    component_name = meta->name;
    if (!component_name || component_name[0] == 0)
    {
      component_name = ldk_component_name_get(&ecs->component, component_type);
    }

    if (!component_name || component_name[0] == 0)
    {
      continue;
    }

    if (!ldki_editor_search_matches(component_name, search.filter))
    {
      continue;
    }

    u32 index = available_count++;
    ldk_ui_push_id_u32(ui, component_type);
    if (ldki_editor_search_popup_item(ui, &search, component_name, index))
    {
      u32 first_component = ldk_entity_component_count(&ecs->entity, entity);
      void *component = ldk_ecs_component_add(entity, component_type, NULL);
      bool initialized = component != NULL;

      if (initialized &&
          component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE)
      {
        initialized = ldki_editor_inspector_instance_add(
            (LDKInstancedMeshSource *)component);
        if (!initialized)
        {
          (void)ldk_ecs_component_remove(entity, component_type);
        }
      }

      if (initialized)
      {
        if (component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE)
        {
          editor->selected_entity = entity;
          editor->selected_instance_entity = entity;
          editor->selected_instance = 0;
        }

        ldki_editor_entity_required_systems_add(editor, entity,
            first_component, false);
        s_editor_inspector_component_expanded_set(component_type, true);
        if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
        {
          ldki_editor_scene_dirty_set(editor, true);
        }
        ldk_ui_close_current_popup(ui);
        added = true;
      }
      else
      {
        ldki_editor_log_error(editor, "Failed to add the selected component.");
        ldk_os_dialog_show_error(editor->window, "Add Component",
            "Failed to add the selected component.");
      }
    }
    ldk_ui_pop_id(ui);

    if (added)
    {
      break;
    }
  }

  if (!added && available_count == 0)
  {
    ldk_ui_label(ui, search.filter[0] ? "No matching components."
                                     : "No components available.");
  }

  ldki_editor_search_popup_end(ui, &search, popup_id, available_count);
}

void ldki_editor_inspector_show(LDKEditorContext *editor)
{
  static LDKUIPoint scroll = {0};
  LDKECS *ecs;
  LDKGame *game;
  LDKEntity entity;
  LDKEntityInfo *info;
  char entity_name[LDK_ENTITY_NAME_MAX_LEN];

  if (!editor)
  {
    return;
  }

  LDKUIContext *ui = &editor->ui;
  if (!x_handle_is_null(editor->selected_instance_entity) &&
      !ldki_editor_entity_equal(
          editor->selected_instance_entity, editor->selected_entity))
  {
    ldki_editor_inspector_instance_selection_clear(editor);
  }
  LDK_PROFILE_BEGIN("Inspector Selection + Toolbar");
  s_editor_inspector_selection_sync(editor);
  s_editor_inspector_column_update(editor);
  s_editor_inspector_folds_toolbar_draw(editor);
  LDK_PROFILE_END();
  ecs = ldk_module_get(LDK_MODULE_ECS);
  game = ldk_game_get();

  if (editor->selected_script.length)
  {
    scroll = s_editor_inspector_scroll_begin(ui, scroll);
    LDK_PROFILE_BEGIN("Inspector Script");
    bool found = ldki_editor_schematics_scene_inspect(editor, editor->selected_script.buf);
    LDK_PROFILE_END();
    ldk_ui_end_scrollview(ui);
    s_editor_inspector_column_update(editor);
    if (found) return;
    editor->selected_script = (LDKAssetPath){0};
  }

  if (editor->scene_properties_selected)
  {
    if (editor->current_scene_path.length == 0)
    {
      editor->scene_properties_selected = false;
    }
    else
    {
      scroll = s_editor_inspector_scroll_begin(ui, scroll);
      LDK_PROFILE_BEGIN("Inspector Scene");
      s_editor_inspector_scene_properties_draw(editor);
      LDK_PROFILE_END();
      ldk_ui_end_scrollview(ui);
      s_editor_inspector_column_update(editor);
      return;
    }
  }

  if (editor->selected_system_id != 0)
  {
    LDKSceneSystems *systems = ldki_editor_scene_systems_current(editor);
    if (ldki_editor_scene_system_index(
            systems, editor->selected_system_id, NULL))
    {
      scroll = s_editor_inspector_scroll_begin(ui, scroll);
      LDK_PROFILE_BEGIN("Inspector System");
      (void)s_editor_inspector_system_draw(
          editor, game, editor->selected_system_id);
      if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
      {
        (void)ldki_editor_callbacks_draw(game, ui, systems, x_handle_null(),
            editor->selected_system_id, 0u);
      }
      LDK_PROFILE_END();
      ldk_ui_end_scrollview(ui);
      s_editor_inspector_column_update(editor);
      return;
    }
    editor->selected_system_id = 0;
  }

  if (editor->selected_material_file.length != 0 &&
      !x_handle_is_null(editor->selected_material_asset.h))
  {
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
    LDKAssetHandle handle = {.h = editor->selected_material_asset.h};
    const LDKAssetInfo *asset = assets
        ? ldk_asset_get_info_const(assets, handle) : NULL;
    if (asset && source && asset->type == LDK_ASSET_TYPE_MATERIAL &&
        asset->source_revision == source->revision)
    {
      LDKMaterialIOContext context = {.assets = assets};
      scroll = s_editor_inspector_scroll_begin(ui, scroll);
      LDK_PROFILE_BEGIN("Inspector Material Asset");
      ldk_ui_label(ui, asset->asset_path.buf);
      ldk_ui_push_id_cstr(ui, "explorer_material");
      if (ldki_editor_inspector_material_asset_editor(editor,
              &editor->selected_material_asset,
              editor->selected_material_readonly, &context))
      {
        /* Save As changes the asset binding. Reveal the new selected file. */
        handle.h = editor->selected_material_asset.h;
        asset = ldk_asset_get_info_const(assets, handle);
        if (asset && asset->type == LDK_ASSET_TYPE_MATERIAL &&
            ldki_editor_file_explorer_reveal_asset(
                editor, asset->asset_path.buf))
        {
          LDKAssetSourceFile file = {0};
          if (ldk_asset_source_find(
                  source, asset->asset_path.buf, &file) &&
              file.origin == LDK_ASSET_SOURCE_ORIGIN_FILESYSTEM)
          {
            editor->selected_material_file = file.location.filesystem_path;
            editor->selected_material_readonly = false;
          }
        }
      }
      ldk_ui_pop_id(ui);
      LDK_PROFILE_END();
      ldk_ui_end_scrollview(ui);
      s_editor_inspector_column_update(editor);
      return;
    }

    editor->selected_material_asset = ldk_asset_material_null();
    editor->selected_material_file = (XFSPath){0};
    editor->selected_material_readonly = false;
  }

  if (!ecs || !game || !ldki_editor_selected_entity_get(editor, ecs, &entity))
  {
    ldki_editor_inspector_edit_state_clear();
    ldk_ui_label(ui, "No entity selected.");
    s_editor_inspector_column_update(editor);
    return;
  }

  info = ldk_entity_info_get(&ecs->entity, entity);
  if (!info)
  {
    editor->selected_entity = x_handle_null();
    ldki_editor_inspector_edit_state_clear();
    ldk_ui_label(ui, "No entity selected.");
    s_editor_inspector_column_update(editor);
    return;
  }

  scroll = s_editor_inspector_scroll_begin(ui, scroll);

  LDK_PROFILE_BEGIN("Inspector Name + Flags");
  const char *name = ldk_ecs_entity_name_get(entity);
  snprintf(entity_name, sizeof(entity_name), "%s", name ? name : "");

  LDKUIIcon icon = {0};
  icon.size =
      ldk_sizef(LDK_UI_DEFAULT_CONTROL_HEIGHT, LDK_UI_DEFAULT_CONTROL_HEIGHT);

  const rgba32 flat_color = editor->ui.theme.colors[LDK_UI_COLOR_ICON_TINT];

  icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.color = flat_color;
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_OBJECT];
  ldk_ui_push_id_cstr(ui, "entity_name");
  ldk_ui_push_id_u32(ui, entity.index);
  ldk_ui_push_id_u32(ui, entity.version);
  ldk_ui_set_next_height(ui, ldk_ui_px(30.0f));
  ldk_ui_begin_horizontal(ui);
  ldk_ui_set_next_width(ui, ldk_ui_px(icon.size.w));
  ldk_ui_icon_label(ui, icon, "");
  u32 name_result = ldk_ui_input_box(ui, entity_name, sizeof(entity_name));
  if ((name_result & LDK_UI_INPUT_BOX_CHANGED) != 0 &&
      strcmp(name ? name : "", entity_name) != 0)
  {
    if (!ldk_ecs_entity_name_set(entity, entity_name))
      ldki_editor_log_error(editor, "Failed to rename the selected entity.");
    else
      ldki_editor_scene_dirty_set(editor, true);
  }
  ldk_ui_end_horizontal(ui);
  ldk_ui_pop_id(ui);
  ldk_ui_pop_id(ui);
  ldk_ui_pop_id(ui);

  s_editor_inspector_flags_draw(editor, ecs, entity);
  LDK_PROFILE_END();

  {
    char labels[LDK_LAYER_COUNT][LDK_EDITOR_TAG_NAME_CAPACITY + 16];
    const char *names[LDK_LAYER_COUNT];
    LDK_PROFILE_BEGIN("Inspector Layer");
    for (u32 i = 0u; i < LDK_LAYER_COUNT; ++i)
    {
      snprintf(labels[i], sizeof(labels[i]), "%u: %s", i,
          ldki_editor_layer_name_get(editor, i));
      names[i] = labels[i];
    }
    u32 layer = ldk_entity_layer_get(&ecs->entity, entity);
    ldk_ui_push_id_cstr(ui, "entity_layer");
    ldk_ui_push_id_u32(ui, entity.index);
    ldk_ui_push_id_u32(ui, entity.version);
    ldki_editor_inspector_row_begin(editor, "Layer");
    u32 next = ldk_ui_combo_box(ui, names, LDK_LAYER_COUNT, layer);
    ldk_ui_end_horizontal(ui);
    if (next != layer && ldk_entity_layer_set(&ecs->entity, entity, next))
    {
      if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
        ldki_editor_scene_dirty_set(editor, true);
    }
    ldk_ui_pop_id(ui);
    LDK_PROFILE_END();
    ldk_ui_pop_id(ui);
    ldk_ui_pop_id(ui);
  }

  /* Prefab origin is editor-only metadata on the instantiated root.
   * A child can reveal its ancestor's asset, but cannot save itself as
   * a separate prefab through this control. */
  {
    bool child_of_prefab = false;
    const LDKEntityInfo *prefab_info = info;
    LDKEntity ancestor = ldk_transform_get_parent(entity);
    LDK_PROFILE_BEGIN("Inspector Prefab");
    for (u32 depth = 0; depth < 128 && !x_handle_is_null(ancestor); ++depth)
    {
      const LDKEntityInfo *parent_info =
          ldk_entity_info_get(&ecs->entity, ancestor);
      if (parent_info && parent_info->prefab_source_valid)
      {
        prefab_info = parent_info;
        child_of_prefab = true;
        break;
      }
      ancestor = ldk_transform_get_parent(ancestor);
    }

    const char *path = "";
    if (prefab_info && prefab_info->prefab_source_valid)
    {
      LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
      LDKAssetHandle asset_handle = {.h = prefab_info->prefab_source};
      const LDKAssetInfo *asset = assets
          ? ldk_asset_get_info_const(assets, asset_handle) : NULL;
      if (asset && asset->type == LDK_ASSET_TYPE_PREFAB)
        path = asset->asset_path.buf;
    }

    ldk_ui_push_id_cstr(ui, "prefab_section");
    /* Matches other Inspector sections and keeps the Path read-only. */
    static bool prefab_expanded = true;
    icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_PREFAB]; 
    prefab_expanded = ldk_ui_begin_area_ex(
        ui, "Prefab", icon, prefab_expanded);
    if (prefab_expanded)
    {
      /* Reuse the Inspector's standard label/splitter/field row. The field
       * is read-only, but clicking it still reveals its asset in Explorer. */
      char display[X_FS_PATH_MAX_LENGTH];
      LDKAssetPath resolved = {0};
      LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
      const char *display_path = path;
      if (ldk_asset_reference_is_guid(path))
      {
        display_path = source && ldk_asset_source_reference_resolve(
            source, path, &resolved) ? resolved.buf : "(missing asset)";
      }
      snprintf(display, sizeof(display), "%s", display_path);
      ldki_editor_inspector_row_begin(editor, "Path");
      ldk_ui_begin_disabled(ui, true);
      (void)ldk_ui_input_box(ui, display, sizeof(display));
      LDKUIRect target = ldk_ui_last_bounding_rect(ui);
      ldk_ui_end_disabled(ui);
      ldk_ui_end_horizontal(ui);

      if (path[0] && ui->mouse && !ui->active_id &&
          ui->current_window &&
          ui->hovered_window_id == ui->current_window->id &&
          ldk_os_mouse_button_down(
              (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT))
      {
        LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
        if (ldk_rectf_contains(&target, (float)cursor.x, (float)cursor.y) &&
            ldk_rectf_contains(
                &ui->clip_rect, (float)cursor.x, (float)cursor.y) &&
            !ldki_editor_file_explorer_reveal_asset(editor, path))
        {
          ldki_editor_log_error(
              editor, "Unable to reveal prefab in Project Explorer.");
        }
      }

      if (!child_of_prefab)
      {
        ldk_ui_begin_disabled(ui, !editor->project.loaded ||
            editor->editor_state != LDK_EDITOR_STATE_STOPED);
        if (ldk_ui_button(ui, "Save Prefab"))
        {
          s_editor_inspector_prefab_save(editor, entity, path);
        }
        ldk_ui_end_disabled(ui);
      }
    }
    ldk_ui_end_area(ui);
    LDK_PROFILE_END();
    ldk_ui_pop_id(ui);
  }

  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_COMPONENT];
  s_editor_inspector_area_state_sync(entity);
  bool stop_inspector = false;

  LDK_PROFILE_BEGIN("Inspector Components");
  for (u32 component_i = 0; component_i < info->components.component_count;
      component_i++)
  {
    u32 component_type = info->components.component_type[component_i];
    LDKComponentDesc component_desc = {0};
    bool has_delete_button = true;
    bool action_invoked = false;

    if ((ldk_component_desc_get(
             &ecs->component, component_type, &component_desc) &&
            (component_desc.flags &
                LDK_COMPONENT_FLAG_HIDE_IN_INSPECTOR) != 0u) ||
        ldk_entity_component_flags_has(&ecs->entity, entity, component_type,
            LDK_COMPONENT_INSTANCE_FLAG_HIDE_IN_EDITOR))
    {
      if (component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE &&
          !x_handle_is_null(editor->selected_instance_entity) &&
          ldki_editor_entity_equal(
              editor->selected_instance_entity, entity))
      {
        ldki_editor_inspector_instance_selection_clear(editor);
      }
      continue;
    }

    u32 builtin_index = UINT32_MAX - component_type;
    LDKEditorIcon component_icon = LDK_EDITOR_ICON_OBJECT;
    if (builtin_index < LDK_BUILTIN_COMPONENT_TYPE_COUNT &&
        ldk_editor_component_infos[builtin_index].type == component_type)
    {
      component_icon = ldk_editor_component_infos[builtin_index].icon;
    }
    icon.uv = ldk_editor_icon_rects[component_icon];
    icon.color = flat_color;
    has_delete_button = component_type != LDK_COMPONENT_TYPE_TRANSFORM;

    LDK_PROFILE_BEGIN("Inspector Metadata");
    const LDKComponentMeta *meta =
        ldk_scene_component_meta_find_by_type(game, component_type);
    const char *component_name =
        meta ? meta->name
             : ldk_component_name_get(&ecs->component, component_type);
    char component_title[128];
    s_editor_inspector_component_title(
        component_name, component_title, sizeof(component_title));
    void *component = ldk_ecs_component_get(entity, component_type);
    LDK_PROFILE_END();

    LDK_PROFILE_BEGIN("Inspector Component Header");
    ldk_ui_push_id_u32(ui, component_type);
    bool expanded = s_editor_inspector_component_expanded(component_type);

    expanded = ldk_ui_begin_area_ex(ui, component_title, icon, expanded);
    s_editor_inspector_component_expanded_set(component_type, expanded);

#ifndef LDK_UI_AREA_HEADER_HEIGHT
    ldk_ui_horizontal_line(ui);
#endif

    // Header buttons positioned over the area bar.
    // Explicit-rectangle widgets require their own stable, nonzero IDs.
    LDKUIId delete_id = 2166136261u;
    delete_id = (delete_id ^ 0x44454C45u) * 16777619u;
    delete_id = (delete_id ^ entity.index) * 16777619u;
    delete_id = (delete_id ^ entity.version) * 16777619u;
    delete_id = (delete_id ^ component_type) * 16777619u;
    if (delete_id == 0u)
      delete_id = 1u;
    ldk_ui_push_id_u32(ui, component_type + component_i); // layout ID scope
#ifdef LDK_UI_AREA_HEADER_HEIGHT
    LDKUIRect delete_rect = ldk_ui_area_header_rect(ui);
#else
    LDKUIRect delete_rect = ldk_ui_last_rect(ui);
#endif
    delete_rect.x += delete_rect.w - 24.0f - LDK_UI_DEFAULT_PADDING;
#ifdef LDK_UI_AREA_HEADER_HEIGHT
    delete_rect.y += (delete_rect.h - LDK_UI_DEFAULT_CONTROL_HEIGHT) * 0.5f;
#else
    delete_rect.y -= LDK_UI_DEFAULT_CONTROL_HEIGHT + LDK_UI_DEFAULT_SPACING;
    if (expanded && meta && component)
    {
      delete_rect.x += LDK_UI_DEFAULT_PADDING;
      delete_rect.y -= LDK_UI_DEFAULT_PADDING;
    }
#endif
    delete_rect.w = 24.0f;
    delete_rect.h = LDK_UI_DEFAULT_CONTROL_HEIGHT;
    if (component_type != LDK_COMPONENT_TYPE_TRANSFORM)
    {
      LDKUIRect enabled_rect = delete_rect;
      enabled_rect.x -= 24.0f + LDK_UI_DEFAULT_SPACING;
      if (editor->editor_state != LDK_EDITOR_STATE_STOPED)
      {
        enabled_rect.x -= 24.0f + LDK_UI_DEFAULT_SPACING;
      }
      bool enabled = ldk_ecs_component_is_enabled(entity, component_type);
      // Explicit-rectangle widgets use the supplied ID directly: unlike
      // layout widgets, ldk_ui_widget_toggle() does not hash the ID stack.
      // Include the entity handle and component type so each enabled checkbox
      // owns independent hover/active/click state.
      LDKUIId enabled_id = 2166136261u;
      enabled_id = (enabled_id ^ 0x454e4142u) * 16777619u;
      enabled_id = (enabled_id ^ entity.index) * 16777619u;
      enabled_id = (enabled_id ^ entity.version) * 16777619u;
      enabled_id = (enabled_id ^ component_type) * 16777619u;
      if (enabled_id == 0u)
        enabled_id = 1u;
      bool next = ldk_ui_widget_toggle(ui, enabled_id, enabled, enabled_rect);
      if (next != enabled)
      {
        if (!ldk_ecs_component_enabled_set(entity, component_type, next))
          ldki_editor_log_error(editor, "Failed to change component enabled state.");
        else
          ldki_editor_scene_dirty_set(editor, true);
      }
    }

    if (editor->editor_state != LDK_EDITOR_STATE_STOPED)
    {
      LDKUIId apply_id = 2166136261u;
      apply_id = (apply_id ^ LDK_INSPECTOR_LIKE_BUTTON_ID) * 16777619u;
      apply_id = (apply_id ^ entity.index) * 16777619u;
      apply_id = (apply_id ^ entity.version) * 16777619u;
      apply_id = (apply_id ^ component_type) * 16777619u;
      if (apply_id == 0u)
        apply_id = 1u;
      LDKUIRect apply_rect = delete_rect;
      LDKUIIcon apply_icon = icon;
      bool can_apply =
          ldki_editor_scene_play_component_can_apply(editor, entity);

      if (has_delete_button)
      {
        apply_rect.x -= 24.0f + LDK_UI_DEFAULT_SPACING;
      }
      apply_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_HEART];
      apply_icon.color = flat_color;

      ldk_ui_begin_disabled(ui, !can_apply);

      if (ldk_ui_widget_icon_button(
              ui, apply_id, apply_icon, "", apply_rect) &&
          !ldki_editor_scene_play_apply_component(
              editor, entity, component_type))
      {
        ldki_editor_log_error(
            editor, "Failed to apply component changes to scene.");
      }
      ldk_ui_end_disabled(ui);
    }

    icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_DELETE];
    icon.color = flat_color;
    LDK_PROFILE_END();

    if (expanded && !meta)
    {
      if (component_type == LDK_COMPONENT_TYPE_TERRAIN && component)
      {
        /* Fallback when Comet metadata is unavailable. */
        if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
        {
          ldki_editor_terrain_geometry_inspector_draw(editor, entity);
        }
        ldki_editor_terrain_inspector_draw(editor, entity);
      }
      else
        ldk_ui_icon_label(ui, icon, "Component metadata unavailable.");
    }
    else if (expanded && !component)
    {
      ldk_ui_icon_label(ui, icon, "Component data unavailable.");
    }
    else if (expanded)
    {
      /*
       * Inspector visibility follows Comet metadata. It intentionally does
       * not use scene serialization rules: runtime/non-serialized fields may
       * still be useful to inspect.
       */
      const LDKComponentMeta *fields_meta = meta;
      void *fields_component = component;
      u32 fields_type = component_type;
      if (component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE)
      {
        LDKInstancedMeshSource *instances = component;
        fields_meta = ldk_scene_component_meta_find_by_type(
            game, LDK_COMPONENT_TYPE_MESH_SOURCE);
        fields_component = &instances->source;
      }
      if (fields_meta)
      {
        u64 group_owner_id = fields_meta->type != 0u
            ? (u64)fields_meta->type
            : (u64)fields_type;
        LDK_PROFILE_BEGIN("Inspector Component Fields");
        ldki_editor_inspector_fields_draw(editor, entity, fields_type,
            fields_meta, fields_component,
            LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_COMPONENT, group_owner_id);
        LDK_PROFILE_END();
      }
      if (fields_type == LDK_COMPONENT_TYPE_MESH_SOURCE ||
          fields_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE)
      {
        LDK_PROFILE_BEGIN("Inspector Mesh Material");
        ldki_editor_inspector_material(
            editor, entity, fields_type, fields_component);
        LDK_PROFILE_END();
      }
      if (component_type == LDK_COMPONENT_TYPE_TERRAIN)
      {
        /* The component's terrain grid and Max Height are edited here,
         * alongside the ordinary reflected fields when metadata exists. */
        ldki_editor_terrain_inspector_draw(editor, entity);
      }
      if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
      {
        LDK_PROFILE_BEGIN("Inspector Callbacks");
        action_invoked = ldki_editor_callbacks_draw(game, ui,
            &editor->current_scene_systems, entity, 0u, component_type);
        LDK_PROFILE_END();
      }
      if (!action_invoked &&
          component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE)
      {
        ldki_editor_inspector_instanced_mesh_instances_draw(
            editor, entity, (LDKInstancedMeshSource *)component);
      }
      if (!action_invoked &&
          component_type == LDK_COMPONENT_TYPE_KEYFRAME_ANIMATION_SOURCE)
      {
        ldki_editor_inspector_keyframe_animations_draw(editor, entity,
            (LDKKeyFrameAnimationSource *)component,
            editor->editor_state != LDK_EDITOR_STATE_STOPED);
      }
    }

    bool remove_requested = !action_invoked && has_delete_button &&
        ldk_ui_widget_icon_button(ui, delete_id, icon, "", delete_rect);

    ldk_ui_end_area(ui);
    ldk_ui_pop_id(ui);
    ldk_ui_pop_id(ui);

    if (remove_requested &&
        ldk_os_dialog_show_yes_no(editor->window, "Delete Component ?",
            "Are you sure you want to delete this component instance ?"))
    {
      if (!ldk_ecs_component_remove(entity, component_type))
      {
        ldk_os_dialog_show_error(
            editor->window, "Error", "Error removing component.");
      }
      else
      {
        if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
        {
          ldki_editor_scene_dirty_set(editor, true);
        }
        // Removing a component changes the directory being traversed.
        stop_inspector = true;
        break;
      }
    }

    if (action_invoked)
    {
      /* Manual callbacks may create/delete children or replace reflected
       * arrays. The void callback ABI cannot report a change or an Undo
       * transaction, so conservatively invalidate this component's property
       * history and mark the scene dirty. Preserve unrelated history. */
      ldki_editor_scene_dirty_set(editor, true);
      ldk_editor_undo_discard_component(&editor->undo,
          ((u64)entity.version << 32) | entity.index, component_type);
      stop_inspector = true;
      break;
    }
  }
  LDK_PROFILE_END();

  if (!stop_inspector)
  {
    LDK_PROFILE_BEGIN("Inspector Add Component");
    s_editor_inspector_add_component_draw(editor, ecs, game, entity);
    LDK_PROFILE_END();
  }

  ldk_ui_end_scrollview(ui);
  s_editor_inspector_column_update(editor);
}
