#include "ldk_editor_inspector_private.h"
#include "../ldk_editor_asset_field.h"
#include "../ldk_editor_console.h"
#include "../scene/ldk_editor_scene_ops.h"
#include <ldk_mesh_asset.h>
#include <ldk_skybox_asset.h>
#include <ldk_texture_atlas.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

void ldki_editor_inspector_mesh_selector(
    LDKEditorContext *editor, LDKMeshSource *mesh, bool readonly)
{
  LDKUIContext *ui;
  LDKAssetManager *assets;
  const char **names;
  u32 mesh_count;
  u32 selected_index;

  if (!editor || !mesh)
  {
    return;
  }

  ui = &editor->ui;
  assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  if (!assets || x_handle_is_null(mesh->source_asset.h))
  {
    return;
  }

  mesh_count = ldk_asset_manager_mesh_count(assets, mesh->source_asset);
  if (mesh_count == 0 || mesh->mesh_index >= mesh_count)
  {
    return;
  }

  selected_index = mesh->mesh_index;
  ldki_editor_inspector_row_begin(editor, "Mesh");

  if (mesh_count == 1)
  {
    const char *name = ldk_asset_manager_mesh_name(
        assets, mesh->source_asset, 0);
    char display[LDK_MESH_NAME_CAPACITY];
    snprintf(display, sizeof(display), "%s",
        name && name[0] ? name : "<unnamed>");
    ldk_ui_begin_disabled(ui, true);
    ldk_ui_input_box(ui, display, (u32)sizeof(display));
    ldk_ui_end_disabled(ui);
    ldk_ui_end_horizontal(ui);
    return;
  }

  names = (const char **)x_arena_alloc(
      ui->frame_arena, (size_t)mesh_count * sizeof(*names));
  if (!names)
  {
    ldk_ui_end_horizontal(ui);
    return;
  }

  for (u32 i = 0; i < mesh_count; i++)
  {
    names[i] = ldk_asset_manager_mesh_name(
        assets, mesh->source_asset, i);
    if (!names[i] || !names[i][0])
    {
      ldk_ui_end_horizontal(ui);
      return;
    }
  }

  ldk_ui_begin_disabled(ui, readonly);
  u32 next = ldk_ui_combo_box(ui, names, mesh_count, selected_index);
  ldk_ui_end_disabled(ui);
  ldk_ui_end_horizontal(ui);

  if (!readonly && next < mesh_count && next != selected_index &&
      !ldk_mesh_source_set_mesh_index(mesh, assets, next))
  {
    ldki_editor_log_error(editor, "Failed to select mesh from asset.");
  }
}

bool ldki_editor_inspector_mesh_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetMesh *value, bool readonly, bool optional)
{
  LDKAssetManager *assets;
  LDKAssetHandle handle;
  const LDKAssetInfo *info;
  XFSPath path = {0};

  if (!editor || !value)
  {
    return false;
  }

  assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  handle.h = value->h;
  info = assets && !x_handle_is_null(value->h)
      ? ldk_asset_get_info_const(assets, handle)
      : NULL;

  LDKEditorUIRowSlotAction action;
  if (optional)
  {
    LDKUIVirtualRowToken token;
    if (!ldki_editor_ui_asset_row_should_draw(editor, label,
            ldki_editor_inspector_row_group_depth(), readonly, true,
            !x_handle_is_null(value->h), &token))
      return false;
    ldki_editor_inspector_row_begin(editor, label);
    action = ldk_editor_ui_asset_slot(editor, info, readonly, true,
        !x_handle_is_null(value->h), "Choose mesh", "Meshes\0*.mesh\0\0",
        &path);
    ldk_ui_end_horizontal(&editor->ui);
    ldk_ui_virtual_row_end(&editor->ui, &token);
  }
  else
  {
    action = ldk_editor_ui_row_slot_mesh(editor, label,
        ldki_editor_inspector_row_group_depth(), info, readonly, &path, NULL);
  }

  if (action == LDK_EDITOR_UI_ROW_SLOT_CLEAR)
  {
    *value = ldk_asset_mesh_null();
    return true;
  }
  if (action != LDK_EDITOR_UI_ROW_SLOT_ASSIGN)
  {
    return false;
  }

  LDKAssetPath asset_path;
  if (!ldki_editor_asset_path_validate(editor, &path, "Mesh",
          "Choose a mesh inside the project's runtree folder.", &asset_path))
  {
    return false;
  }

  if (!assets)
  {
    ldki_editor_log_error(editor, "Asset manager is unavailable.");
    return false;
  }

  LDKMeshAssetResult result;
  LDKAssetMesh asset =
      ldk_asset_manager_mesh_load_shared(assets, asset_path.buf, &result);
  if (x_handle_is_null(asset.h))
  {
    ldki_editor_log_error(editor, result.error);
    return false;
  }

  *value = asset;
  return true;
}

bool ldki_editor_inspector_font_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetFont *value, bool readonly)
{
  LDKAssetManager *assets;
  LDKAssetHandle handle;
  const LDKAssetInfo *info;
  XFSPath path = {0};

  if (!editor || !value)
  {
    return false;
  }

  assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  handle.h = value->h;
  info = assets && !x_handle_is_null(value->h)
      ? ldk_asset_get_info_const(assets, handle)
      : NULL;
  LDKEditorUIRowSlotAction action = ldk_editor_ui_row_slot_font(editor, label,
      ldki_editor_inspector_row_group_depth(), info, readonly,
      !x_handle_is_null(value->h), &path, NULL);

  if (action == LDK_EDITOR_UI_ROW_SLOT_CLEAR)
  {
    *value = ldk_asset_font_null();
    return true;
  }

  if (action != LDK_EDITOR_UI_ROW_SLOT_ASSIGN)
  {
    return false;
  }

  LDKAssetPath asset_path;
  if (!ldki_editor_asset_path_validate(editor, &path, "Font",
          "Choose a font inside the project's runtree folder.", &asset_path))
  {
    return false;
  }
  if (!assets)
  {
    ldki_editor_log_error(editor, "Asset manager is unavailable.");
    return false;
  }

  LDKAssetFont asset =
      ldk_asset_manager_font_load_shared(assets, asset_path.buf);
  if (x_handle_is_null(asset.h))
  {
    ldki_editor_log_error(editor, "Failed to load font asset.");
    return false;
  }

  *value = asset;
  return true;
}

bool ldki_editor_inspector_prefab_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetPrefab *value, bool readonly)
{
  if (!editor || !value)
  {
    return false;
  }

  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  LDKAssetHandle handle = {value->h};
  const LDKAssetInfo *info = assets && !x_handle_is_null(value->h)
      ? ldk_asset_get_info_const(assets, handle) : NULL;
  XFSPath path = {0};
  LDKEditorUIRowSlotAction action = ldk_editor_ui_row_slot_prefab(
      editor, label, ldki_editor_inspector_row_group_depth(), info, readonly,
      true, !x_handle_is_null(value->h), &path, NULL);

  if (action == LDK_EDITOR_UI_ROW_SLOT_CLEAR)
  {
    *value = ldk_asset_prefab_null();
    ldki_editor_scene_dirty_set(editor, true);
    return true;
  }
  if (action != LDK_EDITOR_UI_ROW_SLOT_ASSIGN)
  {
    return false;
  }

  LDKAssetPath asset_path;
  if (!ldki_editor_asset_path_validate(editor, &path, "Prefab",
          "Choose a prefab inside the project's runtree or a mounted box.",
          &asset_path))
  {
    return false;
  }
  const char *extension = strrchr(asset_path.buf, '.');
  if (!extension || !x_slice_eq_ci(x_slice(extension), x_slice(".prefab")))
  {
    ldki_editor_log_error(editor, "Choose a .prefab asset.");
    return false;
  }
  if (!assets)
  {
    ldki_editor_log_error(editor, "Asset manager is unavailable.");
    return false;
  }
  LDKAssetPrefab asset = ldk_asset_manager_prefab_load_shared(
      assets, asset_path.buf);
  if (x_handle_is_null(asset.h))
  {
    char error[LDK_ASSET_PATH_MAX_LENGTH + 96u];
    snprintf(error, sizeof(error), "Failed to load prefab asset '%s' "
        "(see [Prefab] error above).", asset_path.buf);
    ldki_editor_log_error(editor, error);
    return false;
  }
  if (asset.h.index == value->h.index &&
      asset.h.version == value->h.version)
  {
    return false;
  }
  *value = asset;
  ldki_editor_scene_dirty_set(editor, true);
  return true;
}

bool ldki_editor_inspector_audio_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetAudio *value, bool readonly)
{
  LDKAssetManager *assets;
  LDKAssetHandle handle;
  const LDKAssetInfo *info;
  XFSPath path = {0};
  bool assign = false;

  if (!editor || !value)
  {
    return false;
  }

  assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  handle.h = value->h;
  info = assets && !x_handle_is_null(value->h)
      ? ldk_asset_get_info_const(assets, handle)
      : NULL;
  assign = ldk_editor_ui_row_slot_audio(editor, label,
      ldki_editor_inspector_row_group_depth(), info, readonly, &path, NULL) ==
      LDK_EDITOR_UI_ROW_SLOT_ASSIGN;

  if (!assign)
  {
    return false;
  }

  LDKAssetPath asset_path;
  if (!ldki_editor_asset_path_validate(editor, &path, "Audio",
          "Choose an audio file inside the project's runtree folder.",
          &asset_path))
  {
    return false;
  }

  if (!assets)
  {
    ldki_editor_log_error(editor, "Asset manager is unavailable.");
    return false;
  }

  LDKAssetAudio asset =
      ldk_asset_manager_audio_load_shared(assets, asset_path.buf);
  if (x_handle_is_null(asset.h))
  {
    ldki_editor_log_error(editor, "Failed to load audio asset.");
    return false;
  }

  *value = asset;
  return true;
}

bool ldki_editor_inspector_keyframe_animation_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetKeyframeAnimation *value, bool readonly)
{
  LDKAssetManager *assets;
  LDKAssetHandle handle;
  const LDKAssetInfo *info;
  XFSPath path = {0};
  bool assign = false;

  if (!editor || !value)
  {
    return false;
  }

  assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  handle.h = value->h;
  info = assets && !x_handle_is_null(value->h)
      ? ldk_asset_get_info_const(assets, handle)
      : NULL;
  assign = ldk_editor_ui_row_slot_animation(editor, label,
      ldki_editor_inspector_row_group_depth(), info, readonly, &path, NULL) ==
      LDK_EDITOR_UI_ROW_SLOT_ASSIGN;

  if (!assign)
  {
    return false;
  }

  LDKAssetPath asset_path;
  if (!ldki_editor_asset_path_validate(editor, &path, "Animation",
          "Choose an animation file inside the project's runtree folder.",
          &asset_path))
  {
    return false;
  }

  const char *suffix = strrchr(asset_path.buf, '.');
  if (!suffix || strcmp(suffix, ".anim") != 0)
  {
    ldki_editor_log_error(editor, "Choose a .anim asset.");
    return false;
  }

  if (!assets)
  {
    ldki_editor_log_error(editor, "Asset manager is unavailable.");
    return false;
  }

  LDKAssetKeyframeAnimation asset =
      ldk_asset_manager_keyframe_animation_load_shared(assets, asset_path.buf);
  if (x_handle_is_null(asset.h))
  {
    ldki_editor_log_error(editor, "Failed to load animation asset.");
    return false;
  }

  *value = asset;
  return true;
}

bool ldki_editor_inspector_material_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetMaterial *value, bool readonly, bool optional)
{
  LDKAssetManager *assets;
  LDKAssetHandle handle;
  const LDKAssetInfo *info;
  XFSPath path = {0};
  bool assign = false;
  bool clear = false;

  if (!editor || !value)
  {
    return false;
  }

  assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  handle.h = value->h;
  info = assets && !x_handle_is_null(value->h)
      ? ldk_asset_get_info_const(assets, handle)
      : NULL;

  LDKEditorUIRowSlotAction action = ldk_editor_ui_row_slot_material(editor,
      label, ldki_editor_inspector_row_group_depth(), info, readonly, optional,
      !x_handle_is_null(value->h), &path, NULL);
  clear = action == LDK_EDITOR_UI_ROW_SLOT_CLEAR;
  assign = action == LDK_EDITOR_UI_ROW_SLOT_ASSIGN;

  if (clear)
  {
    *value = ldk_asset_material_null();
    return true;
  }

  if (!assign)
  {
    return false;
  }

  LDKAssetPath asset_path;
  if (!ldki_editor_asset_path_validate(editor, &path, "Material",
          "Choose a material inside the project's runtree folder.",
          &asset_path))
  {
    return false;
  }

  if (!assets)
  {
    ldki_editor_log_error(editor, "Asset manager is unavailable.");
    return false;
  }

  LDKMaterialIOContext context = {0};
  LDKMaterialIOResult result;
  context.assets = assets;

  LDKAssetMaterial asset = ldk_asset_manager_material_load_shared(
      &context, asset_path.buf, &result);
  if (x_handle_is_null(asset.h))
  {
    ldki_editor_log_error(editor, result.error);
    return false;
  }

  *value = asset;
  return true;
}

bool ldki_editor_inspector_skybox_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetSkybox *value, bool readonly, bool optional)
{
  LDKAssetManager *assets;
  LDKAssetHandle handle;
  const LDKAssetInfo *info;
  XFSPath path = {0};
  bool assign = false;
  bool clear = false;

  if (!editor || !value)
  {
    return false;
  }

  assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  handle.h = value->h;
  info = assets && !x_handle_is_null(value->h)
      ? ldk_asset_get_info_const(assets, handle)
      : NULL;

  LDKEditorUIRowSlotAction action = ldk_editor_ui_row_slot_skybox(editor,
      label, ldki_editor_inspector_row_group_depth(), info, readonly, optional,
      !x_handle_is_null(value->h), &path, NULL);
  clear = action == LDK_EDITOR_UI_ROW_SLOT_CLEAR;
  assign = action == LDK_EDITOR_UI_ROW_SLOT_ASSIGN;

  if (clear)
  {
    *value = ldk_asset_skybox_null();
    return true;
  }

  if (!assign)
  {
    return false;
  }

  LDKAssetPath asset_path;
  if (!ldki_editor_asset_path_validate(editor, &path, "Skybox",
          "Choose a skybox inside the project's runtree folder.",
          &asset_path))
  {
    return false;
  }

  if (!assets)
  {
    ldki_editor_log_error(editor, "Asset manager is unavailable.");
    return false;
  }

  LDKSkyboxIOContext context = {0};
  LDKSkyboxIOResult result;
  context.assets = assets;

  LDKAssetSkybox asset = ldk_asset_manager_skybox_load_shared(
      &context, asset_path.buf, &result);
  if (x_handle_is_null(asset.h))
  {
    ldki_editor_log_error(editor, result.error);
    return false;
  }

  *value = asset;
  return true;
}

/* Both the runtime source and the Animation window use the same index. */
void ldki_editor_inspector_keyframe_current_draw(
    LDKEditorContext *editor, LDKEntity entity,
    const LDKKeyFrameAnimationSource *source, bool readonly)
{
  LDKUIContext *ui = &editor->ui;
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  ldki_editor_inspector_row_begin(editor, "Current Animation");
  if (!source->animation_count)
  {
    ldk_ui_label(ui, "(none)");
  }
  else
  {
    const char **names = calloc(source->animation_count, sizeof(*names));
    if (names)
    {
      for (u32 i = 0; i < source->animation_count; ++i)
      {
        LDKAssetHandle handle = {.h = source->animations[i].h};
        const LDKAssetInfo *info = assets
            ? ldk_asset_get_info_const(assets, handle) : NULL;
        names[i] = info ? info->asset_path.buf : "(missing)";
      }
      u32 current = source->current_animation >= 0 &&
          (u32)source->current_animation < source->animation_count
          ? (u32)source->current_animation : 0u;
      ldk_ui_begin_disabled(ui, readonly);
      u32 next = ldk_ui_combo_box(ui, names, source->animation_count, current);
      if (!readonly && next != current)
      {
        if (ldk_keyframe_animation_source_set_current(entity, (i32)next))
          ldki_editor_scene_dirty_set(editor, true);
      }
      ldk_ui_end_disabled(ui);
      free(names);
    }
  }
  ldk_ui_end_horizontal(ui);
}

void ldki_editor_inspector_keyframe_animations_draw(
    LDKEditorContext *editor, LDKEntity entity,
    LDKKeyFrameAnimationSource *source, bool readonly)
{
  LDKUIContext *ui = &editor->ui;
  ldk_ui_label(ui, "Animations");
  for (u32 i = 0; i < source->animation_count; ++i)
  {
    char label[32];
    snprintf(label, sizeof(label), "Animation %u", i);
    ldk_ui_push_id_u32(ui, i);
    LDKAssetKeyframeAnimation asset = source->animations[i];
    if (ldki_editor_inspector_keyframe_animation_asset_field(
            editor, label, &asset, readonly))
    {
      if (!ldk_keyframe_animation_source_replace(entity, i, asset))
        ldki_editor_log_error(editor, "Unable to replace animation (already assigned?).");
      else
        ldki_editor_scene_dirty_set(editor, true);
    }
    ldk_ui_begin_disabled(ui, readonly);
    if (ldk_ui_button(ui, "Remove"))
    {
      if (ldk_keyframe_animation_source_remove(entity, i))
        ldki_editor_scene_dirty_set(editor, true);
      ldk_ui_end_disabled(ui);
      ldk_ui_pop_id(ui);
      break;
    }
    ldk_ui_end_disabled(ui);
    ldk_ui_pop_id(ui);
  }
  LDKAssetKeyframeAnimation addition = ldk_asset_keyframe_animation_null();
  if (ldki_editor_inspector_keyframe_animation_asset_field(
          editor, "Add Animation", &addition, readonly))
  {
    if (!ldk_keyframe_animation_source_add(entity, addition))
      ldki_editor_log_error(editor, "Unable to add animation (already assigned?).");
    else
      ldki_editor_scene_dirty_set(editor, true);
  }
}

/* Atlas region selection uses a persistent region ID rather than the atlas
 * index. The atlas itself is an LDKAssetTextureAtlas field of the same system
 * or component, referenced by the widget's source= annotation. */
void ldki_editor_inspector_atlas_region_field_draw(
    LDKEditorContext *editor, LDKEntity entity, u32 component_type,
    const LDKComponentMeta *meta, const LDKComponentFieldMeta *field,
    void *component, bool readonly)
{
  LDKUIContext *ui = &editor->ui;
  const LDKComponentFieldMeta *source = NULL;
  const LDKTextureAtlas *atlas = NULL;
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  u64 *chosen = (u64 *)((u8 *)component + field->offset);
  LDKEditorUIUndoProperty undo_property = {0};
  if (component_type && !readonly && ldk_property_field_supported(field))
  {
    undo_property.key.owner = ((u64)entity.version << 32) | entity.index;
    undo_property.key.property = ((u64)component_type << 32) | field->offset;
    undo_property.type = field->type;
    undo_property.value = chosen;
    undo_property.size = sizeof(*chosen);
  }

  if (field->widget_source)
  {
    for (u32 i = 0; i < meta->field_count; ++i)
    {
      const LDKComponentFieldMeta *candidate = &meta->fields[i];
      if (candidate->name &&
          strcmp(candidate->name, field->widget_source) == 0 &&
          candidate->type == LDK_FIELD_ASSET_TEXTURE_ATLAS &&
          candidate->offset <= meta->size &&
          sizeof(LDKAssetTextureAtlas) <= meta->size - candidate->offset)
      {
        source = candidate;
        break;
      }
    }
  }

  if (source && assets)
  {
    const LDKAssetTextureAtlas *asset =
        (const LDKAssetTextureAtlas *)((const u8 *)component + source->offset);
    const LDKAssetTextureAtlasData *data =
        ldk_asset_manager_texture_atlas_get_const(assets, *asset);
    atlas = data ? &data->atlas : NULL;
  }

  u32 region_count = atlas ? atlas->region_count : 0u;
  const char **names = x_arena_alloc(ui->frame_arena,
      (size_t)(region_count + 2u) * sizeof(*names));
  if (!names)
  {
    ldki_editor_inspector_row_begin(editor,
        ldki_editor_inspector_field_display_name(field));
    ldk_ui_label(ui, "Atlas regions unavailable");
    ldk_ui_end_horizontal(ui);
    return;
  }

  names[0] = "(None)";
  u32 selected = *chosen ? region_count + 1u : 0u;
  char missing[96];
  for (u32 i = 0; i < region_count; ++i)
  {
    const LDKTextureAtlasRegion *region = &atlas->regions[i];
    names[i + 1u] = region->name;
    if (*chosen == region->id)
      selected = i + 1u;
  }
  if (selected == region_count + 1u)
  {
    snprintf(missing, sizeof(missing), "Missing sprite ID: %" PRIu64, *chosen);
    names[selected] = missing;
  }

  u32 count = region_count + 1u +
      (selected == region_count + 1u ? 1u : 0u);
  u32 next = ldk_editor_ui_row_atlas_region(editor,
      ldki_editor_inspector_field_display_name(field),
      ldki_editor_inspector_row_group_depth(), names, count, selected,
      readonly || !atlas || !source,
      undo_property.size ? &undo_property : NULL);
  if (!readonly && atlas && source && next != selected && next <= region_count)
    *chosen = next == 0u ? 0u : atlas->regions[next - 1u].id;
}

bool ldki_editor_inspector_texture_atlas_asset_field(
    LDKEditorContext *editor, const char *label,
    LDKAssetTextureAtlas *value, bool readonly)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  LDKAssetHandle handle = {value->h};
  const LDKAssetInfo *info = assets && !x_handle_is_null(value->h)
      ? ldk_asset_get_info_const(assets, handle) : NULL;
  XFSPath path = {0};
  bool assign = false;
  bool clear = false;

  LDKEditorUIRowSlotAction action = ldk_editor_ui_row_slot_texture_atlas(editor,
      label, ldki_editor_inspector_row_group_depth(), info, readonly,
      !x_handle_is_null(value->h), &path, NULL);
  clear = action == LDK_EDITOR_UI_ROW_SLOT_CLEAR;
  assign = action == LDK_EDITOR_UI_ROW_SLOT_ASSIGN;

  if (clear)
  {
    *value = ldk_asset_texture_atlas_null();
    return true;
  }
  if (!assign)
    return false;
  LDKAssetPath asset_path;
  if (!ldki_editor_asset_path_validate(editor, &path, "Texture Atlas",
          "Choose an atlas inside the project's runtree folder.",
          &asset_path))
    return false;
  const char *ext = strrchr(asset_path.buf, '.');
  if (!ext || !x_slice_eq_ci(x_slice(ext), x_slice(".atlas")))
  {
    ldki_editor_log_error(editor, "Choose a .atlas asset.");
    return false;
  }
  if (!assets)
    return false;
  LDKAssetTextureAtlas selected =
      ldk_asset_manager_texture_atlas_load_shared(assets, asset_path.buf);
  if (x_handle_is_null(selected.h))
  {
    ldki_editor_log_error(editor, "Failed to load texture atlas.");
    return false;
  }
  if (selected.h.index == value->h.index &&
      selected.h.version == value->h.version)
    return false;
  *value = selected;
  return true;
}
