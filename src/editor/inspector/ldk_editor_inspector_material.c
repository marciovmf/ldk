#include "ldk_editor_inspector_private.h"
#include <component/ldk_instanced_mesh_source.h>
#include <component/ldk_mesh_source.h>
#include "../undo/ldk_editor_undo_property.h"
#include "../ldk_editor_asset_field.h"
#include "../ldk_editor_console.h"
#include "../ldk_editor_color_picker.h"
#include <ldk_texture_atlas.h>
#include <module/ldk_asset_source.h>
#include <math.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static bool s_editor_inspector_material_textures_expanded[
    LDK_MATERIAL_TEXTURE_SLOT_COUNT] = {0};

void ldki_editor_inspector_material_folds_set(bool expanded)
{
  for (u32 i = 0u; i < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++i)
  {
    s_editor_inspector_material_textures_expanded[i] = expanded;
  }
}

static void s_editor_material_row_begin(
    LDKEditorContext *editor, const char *title)
{
  ldki_editor_inspector_row_begin(editor, title);
}

static const LDKMeshSourceMaterialBinding *
s_editor_mesh_material_binding_const(
    const LDKMeshSource *mesh, u32 material_slot)
{
  return ldk_mesh_source_additional_material_binding_const(
      mesh, material_slot);
}

static LDKMaterialDesc s_editor_mesh_material_desc(
    const LDKMeshSource *mesh, u32 material_slot)
{
  LDKMaterialDesc desc = {0};

  if (!mesh)
  {
    return desc;
  }

  if (material_slot == 0)
  {
    return mesh->material;
  }

  const LDKMeshSourceMaterialBinding *binding =
      s_editor_mesh_material_binding_const(mesh, material_slot);
  return binding ? binding->material : desc;
}

static LDKAssetMaterial s_editor_mesh_material_asset(
    const LDKMeshSource *mesh, u32 material_slot)
{
  if (!mesh)
  {
    return ldk_asset_material_null();
  }

  if (material_slot == 0)
  {
    return mesh->material_asset;
  }

  const LDKMeshSourceMaterialBinding *binding =
      s_editor_mesh_material_binding_const(mesh, material_slot);
  return binding ? binding->material_asset : ldk_asset_material_null();
}

static u64 s_editor_mesh_material_revision(
    const LDKMeshSource *mesh, u32 material_slot)
{
  if (!mesh)
  {
    return 0;
  }

  if (material_slot == 0)
  {
    return mesh->material_revision;
  }

  const LDKMeshSourceMaterialBinding *binding =
      s_editor_mesh_material_binding_const(mesh, material_slot);
  return binding ? binding->material_revision : 0;
}

static bool s_editor_material_asset_equal(
    LDKAssetMaterial a, LDKAssetMaterial b)
{
  return a.h.index == b.h.index && a.h.version == b.h.version;
}

static LDKEditorUIUndoProperty s_editor_material_undo_property(
    LDKEditorContext *editor, const LDKMaterialDesc *desc,
    LDKAssetMaterial asset, LDKEntity entity, u32 component_type, u32 slot)
{
  LDKEditorUIUndoProperty property = {0};
  u32 domain;

  if (!editor || !desc || editor->editor_state != LDK_EDITOR_STATE_STOPED)
  {
    return property;
  }

  if (!x_handle_is_null(asset.h))
  {
    domain = LDK_EDITOR_UNDO_MATERIAL_ASSET;
    property.key.owner = ((u64)asset.h.version << 32) | asset.h.index;
    slot = 0;
  }
  else if (component_type == LDK_COMPONENT_TYPE_MESH_SOURCE ||
      component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE)
  {
    domain = component_type == LDK_COMPONENT_TYPE_MESH_SOURCE
        ? LDK_EDITOR_UNDO_MATERIAL_MESH
        : LDK_EDITOR_UNDO_MATERIAL_INSTANCED_MESH;
    property.key.owner = ((u64)entity.version << 32) | entity.index;
  }
  else
  {
    return property; /* Unsaved drafts have no restorable identity. */
  }

  property.key.property = ((u64)domain << 32) | slot;
  property.type = LDK_FIELD_ASSET_MATERIAL;
  property.value = desc;
  property.size = sizeof(*desc);
  return property;
}

/* An interaction edits a temporary descriptor. Capture its value before the
 * control writes it, but finalize only after the owning setter has run. */
static void s_editor_material_undo_update(LDKEditorContext *editor,
    const LDKEditorUIUndoProperty *property,
    const LDKMaterialDesc *initial, bool changed)
{
  LDKUIContext *ui;
  LDKEditorUndo *undo;
  bool matches;
  bool mouse_pressed;
  bool mouse_up;
  bool text_focused;
  bool enter_pressed;

  if (!editor || !property || !property->size || !initial)
  {
    return;
  }

  ui = &editor->ui;
  undo = &editor->undo;
  mouse_pressed = ui->mouse && ldk_os_mouse_button_is_pressed(
      (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
  mouse_up = ui->mouse && ldk_os_mouse_button_up(
      (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
  text_focused = ui->input_box_id != 0 &&
      ui->focused_id == ui->input_box_id;
  enter_pressed = text_focused && ui->keyboard &&
      ldk_os_keyboard_key_down(
          (LDKKeyboardState *)ui->keyboard, LDK_KEYCODE_ENTER);
  matches = ldk_editor_undo_has_active_change(undo) &&
      editor->undo_row_key.owner == property->key.owner &&
      editor->undo_row_key.property == property->key.property;

  if (changed && !matches)
  {
    if (ldk_editor_undo_has_active_change(undo) &&
        !ldk_editor_undo_end_change_resolved(undo))
    {
      ldk_editor_undo_clear(undo);
    }
    if (ldk_editor_undo_begin_change(undo, property->key,
            property->type, initial, property->size))
    {
      editor->undo_row_key = property->key;
      editor->undo_widget_id = 0;
      editor->undo_end_requested = false;
      matches = true;
    }
  }

  if (!matches)
  {
    return;
  }

  editor->undo_row_seen = true;
  if (changed && text_focused)
  {
    editor->undo_widget_id = ui->focused_id;
  }
  if (mouse_up || enter_pressed ||
      (editor->undo_widget_id &&
          editor->undo_widget_id != ui->focused_id) ||
      (!mouse_pressed && !text_focused))
  {
    editor->undo_end_requested = true;
  }
}

static bool s_editor_material_vec2_editor(LDKEditorContext *editor,
    const char *label, Vec2 *value, bool readonly)
{
  LDKUIContext *ui;
  char x_buffer[LDK_EDITOR_INSPECTOR_INPUT_CAPACITY];
  char y_buffer[LDK_EDITOR_INSPECTOR_INPUT_CAPACITY];
  float parsed;
  u32 result;
  bool changed = false;

  if (!editor || !label || !value)
  {
    return false;
  }

  ui = &editor->ui;
  ldk_ui_format_float(x_buffer, (u32)sizeof(x_buffer), value->x);
  ldk_ui_format_float(y_buffer, (u32)sizeof(y_buffer), value->y);

  ldk_ui_push_id_cstr(ui, label);
  s_editor_material_row_begin(editor, label);

  ldk_ui_set_next_width(ui, ldk_ui_px(12.0f));
  ldk_ui_label(ui, "X");
  ldk_ui_begin_disabled(ui, readonly);
  result = ldk_ui_input_box_typed(
      ui, x_buffer, sizeof(x_buffer), LDK_UI_INPUT_TYPE_DECIMAL);
  ldk_ui_end_disabled(ui);
  if (!readonly && (result & LDK_UI_INPUT_BOX_CHANGED) != 0 &&
      ldki_editor_inspector_parse_float(x_buffer, &parsed) && isfinite(parsed) &&
      parsed != value->x)
  {
    value->x = parsed;
    changed = true;
  }

  ldk_ui_set_next_width(ui, ldk_ui_px(12.0f));
  ldk_ui_label(ui, "Y");
  ldk_ui_begin_disabled(ui, readonly);
  result = ldk_ui_input_box_typed(
      ui, y_buffer, sizeof(y_buffer), LDK_UI_INPUT_TYPE_DECIMAL);
  ldk_ui_end_disabled(ui);
  if (!readonly && (result & LDK_UI_INPUT_BOX_CHANGED) != 0 &&
      ldki_editor_inspector_parse_float(y_buffer, &parsed) && isfinite(parsed) &&
      parsed != value->y)
  {
    value->y = parsed;
    changed = true;
  }

  ldk_ui_end_horizontal(ui);
  ldk_ui_pop_id(ui);
  return changed;
}

static bool s_editor_material_texture_settings_editor(
    LDKEditorContext *editor, LDKMaterialTextureSettings *settings, bool readonly)
{
  LDKUIContext *ui = &editor->ui;
  bool changed = false;
  static const char *const filter_names[] = {"Nearest", "Linear"};
  u32 filter = (u32)settings->filter;
  if (filter > (u32)LDK_MATERIAL_TEXTURE_FILTER_LINEAR)
  {
    filter = (u32)LDK_MATERIAL_TEXTURE_FILTER_NEAREST;
  }
  u32 next_filter = ldk_editor_ui_row_enum(editor, "Filter",
      ldki_editor_inspector_row_group_depth(), filter_names, 2, filter, readonly, NULL);
  if (!readonly && next_filter < 2u && next_filter != filter)
  {
    settings->filter = (LDKMaterialTextureFilter)next_filter;
    if (settings->filter != LDK_MATERIAL_TEXTURE_FILTER_LINEAR)
      settings->anisotropy = 0u;
    changed = true;
  }

  static const char *const mip_filter_names[] = {"None", "Nearest", "Linear (Trilinear)"};
  u32 mip_filter = (u32)settings->mip_filter;
  if (mip_filter > (u32)LDK_MATERIAL_TEXTURE_MIP_FILTER_LINEAR)
  {
    mip_filter = (u32)LDK_MATERIAL_TEXTURE_MIP_FILTER_NONE;
  }
  static const char *const nearest_mip_filter_names[] = {"None", "Nearest", "Linear"};
  u32 next_mip_filter = ldk_editor_ui_row_enum(editor, "Mip Filter",
      ldki_editor_inspector_row_group_depth(),
      settings->filter == LDK_MATERIAL_TEXTURE_FILTER_LINEAR
          ? mip_filter_names : nearest_mip_filter_names, 3, mip_filter,
      readonly, NULL);
  if (!readonly && next_mip_filter < 3u && next_mip_filter != mip_filter)
  {
    settings->mip_filter =
        (LDKMaterialTextureMipFilter)next_mip_filter;
    if (settings->mip_filter != LDK_MATERIAL_TEXTURE_MIP_FILTER_LINEAR)
      settings->anisotropy = 0u;
    changed = true;
  }

  static const char *const anisotropy_names[] = {"Off", "2x", "4x", "8x", "16x"};
  static const u32 anisotropy_values[] = {0u, 2u, 4u, 8u, 16u};
  u32 anisotropy = 0u;
  for (u32 i = 1u; i < 5u; ++i)
    if (settings->anisotropy >= anisotropy_values[i])
      anisotropy = i;
  u32 next_anisotropy = ldk_editor_ui_row_enum(editor, "Anisotropy",
      ldki_editor_inspector_row_group_depth(), anisotropy_names, 5,
      anisotropy, readonly, NULL);
  if (!readonly && next_anisotropy < 5u && next_anisotropy != anisotropy)
  {
    settings->anisotropy = anisotropy_values[next_anisotropy];
    if (settings->anisotropy > 1u)
    {
      settings->filter = LDK_MATERIAL_TEXTURE_FILTER_LINEAR;
      settings->mip_filter = LDK_MATERIAL_TEXTURE_MIP_FILTER_LINEAR;
    }
    changed = true;
  }

  static const char *const wrap_names[] = {"Repeat", "Clamp", "Mirror"};
  u32 wrap_u = (u32)settings->wrap_u;
  if (wrap_u > (u32)LDK_MATERIAL_TEXTURE_WRAP_MIRROR)
  {
    wrap_u = (u32)LDK_MATERIAL_TEXTURE_WRAP_CLAMP;
  }
  u32 wrap_v = (u32)settings->wrap_v;
  s_editor_material_row_begin(editor, "Wrap");
  ldk_ui_set_next_width(ui, ldk_ui_px(12.0f));
  ldk_ui_label(ui, "U");
  ldk_ui_begin_disabled(ui, readonly);
  u32 next_wrap_u = ldk_ui_combo_box(ui, wrap_names, 3, wrap_u);
  ldk_ui_end_disabled(ui);
  ldk_ui_set_next_width(ui, ldk_ui_px(12.0f));
  ldk_ui_label(ui, "V");
  ldk_ui_begin_disabled(ui, readonly);
  u32 next_wrap_v = ldk_ui_combo_box(ui, wrap_names, 3, wrap_v);
  ldk_ui_end_disabled(ui);
  ldk_ui_end_horizontal(ui);
  if (!readonly && next_wrap_u < 3u && next_wrap_u != wrap_u)
  {
    settings->wrap_u = (LDKMaterialTextureWrap)next_wrap_u;
    changed = true;
  }
  if (!readonly && next_wrap_v < 3u && next_wrap_v != wrap_v)
  {
    settings->wrap_v = (LDKMaterialTextureWrap)next_wrap_v;
    changed = true;
  }

  if (s_editor_material_vec2_editor(
          editor, "UV Scale", &settings->uv_scale, readonly))
  {
    changed = true;
  }
  if (s_editor_material_vec2_editor(
          editor, "UV Offset", &settings->uv_offset, readonly))
  {
    changed = true;
  }

  return changed;
}

/* A material slot has TWO mutually exclusive asset sources: a direct image
 * or a texture atlas. Both are already supported by LDKMaterialDesc and the
 * renderer; only the editor's picker was restricted to LDKAssetImage.
 *
 * Resolve and assign by asset type. Never pass a .atlas path to the image
 * loader: it cannot produce the LDKAssetTextureAtlas handle needed by the
 * material and the MaterialInstance sprite selector. */
static bool s_editor_material_texture_asset_editor(
    LDKEditorContext *editor, const char *label, const char *dialog_title,
    LDKMaterialDesc *desc, u32 slot, bool readonly, bool *expanded,
    bool *removed, const LDKMaterialIOContext *context)
{
  LDKAssetManager *assets;
  LDKAssetTextureAtlas atlas;
  LDKAssetImage image;
  LDKAssetHandle asset;
  const LDKAssetInfo *info;
  XFSPath path = {0};
  LDKEditorUIRowSlotAction action;
  LDKAssetPath asset_path;
  const char *ext;

  if (!editor || !desc || slot >= LDK_MATERIAL_TEXTURE_SLOT_COUNT ||
      !label || !dialog_title || !context || !context->assets)
    return false;

  assets = context->assets;
  atlas = desc->texture_atlases[slot];
  image = ldk_material_texture_slot_get(desc, slot);
  asset.h = !x_handle_is_null(atlas.h) ? atlas.h : image.h;
  info = !x_handle_is_null(asset.h)
      ? ldk_asset_get_info_const(assets, asset) : NULL;

  ldk_ui_push_id_cstr(&editor->ui, label);
  action = ldk_editor_ui_row_slot_material_texture(editor, label,
      dialog_title, ldki_editor_inspector_row_group_depth(), info, readonly,
      true, !x_handle_is_null(asset.h), expanded, &path, NULL);
  ldk_ui_pop_id(&editor->ui);

  if (action == LDK_EDITOR_UI_ROW_SLOT_CLEAR)
  {
    LDKAssetImage null_image = ldk_asset_image_null();
    if (removed)
      *removed = true;
    return ldk_material_texture_slot_set(desc, slot, null_image);
  }
  if (action != LDK_EDITOR_UI_ROW_SLOT_ASSIGN)
    return false;

  if (!ldki_editor_asset_path_validate(editor, &path, dialog_title,
          "Choose an image or .atlas inside the project's runtree folder.",
          &asset_path))
    return false;

  ext = strrchr(asset_path.buf, '.');
  if (ext && x_slice_eq_ci(x_slice(ext), x_slice(".atlas")))
  {
    LDKAssetTextureAtlas selected =
        ldk_asset_manager_texture_atlas_load_shared(assets, asset_path.buf);
    if (x_handle_is_null(selected.h))
    {
      ldki_editor_log_error(editor, "Failed to load material texture atlas.");
      return false;
    }
    if (!x_handle_is_null(atlas.h) &&
        selected.h.index == atlas.h.index &&
        selected.h.version == atlas.h.version)
      return false;
    /* Region zero means the complete image; MaterialInstance can select
     * its own sprite region later without altering this shared material. */
    return ldk_material_texture_atlas_set(desc, slot, selected, 0);
  }

  if (!ext || (!x_slice_eq_ci(x_slice(ext), x_slice(".png")) &&
          !x_slice_eq_ci(x_slice(ext), x_slice(".jpg")) &&
          !x_slice_eq_ci(x_slice(ext), x_slice(".jpeg")) &&
          !x_slice_eq_ci(x_slice(ext), x_slice(".bmp")) &&
          !x_slice_eq_ci(x_slice(ext), x_slice(".tga"))))
  {
    ldki_editor_log_error(editor,
        "Material texture must be an image or .atlas file.");
    return false;
  }

  LDKAssetImage selected =
      ldk_asset_manager_image_load_shared(assets, asset_path.buf);
  if (x_handle_is_null(selected.h))
  {
    ldki_editor_log_error(editor, "Failed to load material texture image.");
    return false;
  }
  if (x_handle_is_null(atlas.h) && selected.h.index == image.h.index &&
      selected.h.version == image.h.version)
    return false;
  return ldk_material_texture_slot_set(desc, slot, selected);
}

/* Optional material-level default region; the MaterialInstance's sprite
 * selection is separate and continues to override it per entity. */
static bool s_editor_material_texture_atlas_region_editor(
    LDKEditorContext *editor, LDKMaterialDesc *desc, u32 slot,
    bool readonly, const LDKMaterialIOContext *context)
{
  const LDKAssetTextureAtlasData *data;
  const LDKTextureAtlas *atlas;
  const char **names;
  u32 count, selected, next;
  u64 region_id;
  char missing[96];

  if (!editor || !desc || !context || !context->assets ||
      slot >= LDK_MATERIAL_TEXTURE_SLOT_COUNT ||
      x_handle_is_null(desc->texture_atlases[slot].h))
    return false;
  data = ldk_asset_manager_texture_atlas_get_const(
      context->assets, desc->texture_atlases[slot]);
  if (!data)
    return false;
  atlas = &data->atlas;
  region_id = desc->texture_regions[slot];
  names = x_arena_alloc(editor->ui.frame_arena,
      (size_t)(atlas->region_count + 2u) * sizeof(*names));
  if (!names)
    return false;

  names[0] = "(Full atlas)";
  selected = region_id ? atlas->region_count + 1u : 0u;
  for (u32 i = 0; i < atlas->region_count; ++i)
  {
    names[i + 1u] = atlas->regions[i].name;
    if (region_id && region_id == atlas->regions[i].id)
      selected = i + 1u;
  }
  count = atlas->region_count + 1u;
  if (selected == count)
  {
    snprintf(missing, sizeof(missing), "Missing region: 0x%016" PRIx64,
        region_id);
    names[count++] = missing;
  }

  next = ldk_editor_ui_row_atlas_region(editor, "Atlas Region",
      ldki_editor_inspector_row_group_depth(), names, count, selected,
      readonly, NULL);
  if (next == selected || next > atlas->region_count)
    return false;
  return ldk_material_texture_atlas_set(desc, slot,
      desc->texture_atlases[slot],
      next ? atlas->regions[next - 1u].id : 0u);
}

static bool s_editor_material_textures_editor(LDKEditorContext *editor,
    LDKMaterialDesc *desc, bool readonly, const LDKMaterialIOContext *context)
{
  const char *labels[LDK_MATERIAL_TEXTURE_SLOT_COUNT] = {
      "Albedo", "Normal", "Specular", "Texture 3", "Texture 4",
      "Texture 5", "Texture 6", "Texture 7"};
  bool *expanded = s_editor_inspector_material_textures_expanded;
  LDKUIContext *ui = &editor->ui;
  bool changed = false;
  bool textured = desc->type == LDK_MATERIAL_TYPE_TEXTURED ||
      desc->type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT;
  bool lit = desc->type == LDK_MATERIAL_TYPE_TEXTURED ||
      desc->type == LDK_MATERIAL_TYPE_VERTEX_COLOR;
  if (lit)
    labels[LDK_MATERIAL_TEXTURE_SLOT_AO] = "Ambient Occlusion";
  u32 active = desc->texture_slot_mask;
  u32 available = 0;

  ldk_ui_push_id_cstr(ui, "material_textures");
  for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
  {
    if ((textured || ((slot == 1u || slot == 2u || slot == LDK_MATERIAL_TEXTURE_SLOT_AO) && lit)) &&
        (!x_handle_is_null(ldk_material_texture_slot_get(desc, slot).h) ||
         !x_handle_is_null(desc->texture_atlases[slot].h)))
      active |= 1u << slot;
    if ((textured || ((slot == 1u || slot == 2u || slot == LDK_MATERIAL_TEXTURE_SLOT_AO) && lit)) &&
        !(active & (1u << slot)))
      available |= 1u << slot;
  }
  s_editor_material_row_begin(editor, "Textures");
  ldk_ui_begin_disabled(ui, readonly || !available);
  bool open = ldk_ui_button(ui, "Add");
  const LDKUIId popup_id = ui->last_id;
  LDKUIRect button = ldk_ui_last_bounding_rect(ui);
  ldk_ui_end_disabled(ui);
  ldk_ui_end_horizontal(ui);
  if (open)
    ldk_ui_open_popup_at(ui, popup_id,
        (LDKUIPoint){button.x, button.y + button.h});
  if (ldk_ui_begin_popup(ui, popup_id))
  {
    for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
    {
      if (!(available & (1u << slot)))
        continue;
      ldk_ui_push_id_u32(ui, slot);
      ldk_ui_set_next_width(ui, ldk_ui_px(button.w));
      ldk_ui_begin_disabled(ui, readonly);
      bool add = ldk_ui_button_flat(ui, labels[slot]);
      ldk_ui_end_disabled(ui);
      ldk_ui_pop_id(ui);
      if (add)
      {
        if (lit && slot == LDK_MATERIAL_TEXTURE_SLOT_AO)
          desc->surface.ao_strength = 1.0f;
        desc->texture_slot_mask = active | (1u << slot);
        active = desc->texture_slot_mask;
        desc->texture_settings[slot] =
            ldk_material_texture_settings_get(desc, slot);
        desc->texture_settings[slot].independent = true;
        expanded[slot] = true;
        changed = true;
        ldk_ui_close_current_popup(ui);
        break;
      }
    }
    ldk_ui_end_popup(ui);
  }

  for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
  {
    if (!(active & (1u << slot)) ||
        !(textured || ((slot == 1u || slot == 2u || slot == LDK_MATERIAL_TEXTURE_SLOT_AO) && lit)))
      continue;
    bool removed = false;
    char prompt[64];
    snprintf(prompt, sizeof(prompt), "Choose %s texture", labels[slot]);
    ldk_ui_push_id_u32(ui, slot);
    if (s_editor_material_texture_asset_editor(editor, labels[slot], prompt,
            desc, slot, readonly, &expanded[slot], &removed, context))
      changed = true;
    if (removed)
    {
      if (lit && slot == LDK_MATERIAL_TEXTURE_SLOT_AO)
        desc->surface.ao_strength = 0.0f;
      active &= ~(1u << slot);
      desc->texture_slot_mask = active;
      memset(&desc->texture_settings[slot], 0,
          sizeof(desc->texture_settings[slot]));
      expanded[slot] = false;
    }
    else if (expanded[slot])
    {
      if (s_editor_material_texture_atlas_region_editor(
              editor, desc, slot, readonly, context))
        changed = true;
      LDKMaterialTextureSettings settings =
          ldk_material_texture_settings_get(desc, slot);
      if (s_editor_material_texture_settings_editor(editor, &settings, readonly))
      {
        settings.independent = true;
        desc->texture_settings[slot] = settings;
        changed = true;
      }
    }
    ldk_ui_pop_id(ui);
  }
  ldk_ui_pop_id(ui);
  return changed;
}

static bool s_editor_material_desc_editor(LDKEditorContext *editor,
    LDKMaterialDesc *desc, bool readonly,
    const LDKMaterialIOContext *context,
    const LDKEditorUIUndoProperty *undo_property)
{
  static const char *const names[] = {
      "Textured Unlit", "Textured", "Vertex Color Unlit", "Vertex Color"};
  static const LDKMaterialType types[] = {
      LDK_MATERIAL_TYPE_TEXTURED_UNLIT, LDK_MATERIAL_TYPE_TEXTURED,
      LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT, LDK_MATERIAL_TYPE_VERTEX_COLOR};
  LDKUIContext *ui;
  bool changed = false;
  u32 selected = 3;
  LDKMaterialDesc initial;

  if (!editor || !desc || !context || !context->assets)
  {
    return false;
  }

  ui = &editor->ui;
  initial = *desc;
  for (u32 i = 0; i < 4; ++i)
  {
    if (desc->type == types[i])
    {
      selected = i;
    }
  }

  u32 next = ldk_editor_ui_row_enum(editor, "Type",
      ldki_editor_inspector_row_group_depth(), names, 4, selected, readonly, NULL);
  if (!readonly && next < 4 && next != selected &&
      ldk_material_desc_defaults(types[next], desc))
  {
    changed = true;
  }

  bool textured = desc->type == LDK_MATERIAL_TYPE_TEXTURED ||
      desc->type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT;
  bool lit = desc->type == LDK_MATERIAL_TYPE_TEXTURED ||
      desc->type == LDK_MATERIAL_TYPE_VERTEX_COLOR;
  rgba32 *color = textured ? &desc->args.textured.color
                           : &desc->args.vertex_color.color;

  s_editor_material_row_begin(editor, "Tint");
  if (ldki_editor_color_field(editor, color, readonly))
  {
    changed = true;
  }
  ldk_ui_end_horizontal(ui);

  s_editor_material_row_begin(editor, "Alpha");
  u32 previous_alpha = (u32)(*color & 255u);
  ldk_ui_begin_disabled(ui, readonly);
  u32 alpha =
      (u32)(ldk_ui_slider_input(ui, (float)previous_alpha, 0, 255) + 0.5f);
  ldk_ui_end_disabled(ui);
  if (!readonly && alpha != previous_alpha)
  {
    *color = (*color & 0xffffff00u) | alpha;
    changed = true;
  }
  ldk_ui_end_horizontal(ui);

  {
    static const char *const textured_alpha_mode_names[] = {
        "Opaque", "Cutout", "Blend"};
    static const char *const vertex_alpha_mode_names[] = {
        "Opaque", "Blend"};
    static const LDKMaterialAlphaMode vertex_alpha_modes[] = {
        LDK_MATERIAL_ALPHA_MODE_OPAQUE, LDK_MATERIAL_ALPHA_MODE_BLEND};

    u32 selected_alpha_mode = 0;
    const char *const *alpha_mode_names = textured
        ? textured_alpha_mode_names : vertex_alpha_mode_names;
    u32 alpha_mode_count = textured ? 3u : 2u;
    if (textured)
    {
      selected_alpha_mode = desc->alpha_mode <= LDK_MATERIAL_ALPHA_MODE_BLEND
          ? (u32)desc->alpha_mode : 0u;
    }
    else if (desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_BLEND)
    {
      selected_alpha_mode = 1u;
    }

    u32 next_alpha_mode = ldk_editor_ui_row_enum(editor, "Alpha Mode",
        ldki_editor_inspector_row_group_depth(), alpha_mode_names,
        alpha_mode_count, selected_alpha_mode, readonly, NULL);
    if (!readonly && next_alpha_mode < alpha_mode_count &&
        next_alpha_mode != selected_alpha_mode)
    {
      desc->alpha_mode = textured
          ? (LDKMaterialAlphaMode)next_alpha_mode
          : vertex_alpha_modes[next_alpha_mode];
      changed = true;
    }

    if (desc->alpha_mode == LDK_MATERIAL_ALPHA_MODE_CUTOUT)
    {
      s_editor_material_row_begin(editor, "Alpha Cutoff");
      ldk_ui_begin_disabled(ui, readonly);
      float alpha_cutoff =
          ldk_ui_slider_input(ui, desc->alpha_cutoff, 0.0f, 1.0f);
      ldk_ui_end_disabled(ui);
      if (!readonly && alpha_cutoff != desc->alpha_cutoff)
      {
        desc->alpha_cutoff = alpha_cutoff;
        changed = true;
      }
      ldk_ui_end_horizontal(ui);
    }
  }

  bool occlusion_reveal = ldk_editor_ui_row_bool(editor, "Occlusion Reveal",
      ldki_editor_inspector_row_group_depth(), desc->occlusion_reveal,
      readonly, NULL);
  ldk_ui_end_horizontal(ui);
  if (!readonly && occlusion_reveal != desc->occlusion_reveal)
  {
    desc->occlusion_reveal = occlusion_reveal;
    changed = true;
  }

  if (lit)
  {
    s_editor_material_row_begin(editor, "Specular");
    ldk_ui_begin_disabled(ui, readonly);
    float specular =
        ldk_ui_slider_input(ui, desc->surface.specular, 0.0f, 1.0f);
    ldk_ui_end_disabled(ui);
    if (!readonly && specular != desc->surface.specular)
    {
      desc->surface.specular = specular;
      changed = true;
    }
    ldk_ui_end_horizontal(ui);

    s_editor_material_row_begin(editor, "Roughness");
    float shininess =
        desc->surface.shininess == 0.0f ? 32.0f : desc->surface.shininess;
    float roughness = sqrtf(2.0f / (shininess + 2.0f));
    ldk_ui_begin_disabled(ui, readonly);
    float next_roughness = ldk_ui_slider_input(ui, roughness,
        sqrtf(2.0f / 258.0f), sqrtf(2.0f / 3.0f));
    ldk_ui_end_disabled(ui);
    if (!readonly && next_roughness != roughness)
    {
      desc->surface.shininess =
          2.0f / (next_roughness * next_roughness) - 2.0f;
      changed = true;
    }
    ldk_ui_end_horizontal(ui);

    if (textured)
    {
      s_editor_material_row_begin(editor, "Normal Strength");
      float strength = desc->surface.normal_strength == 0.0f
          ? 1.0f : desc->surface.normal_strength;
      ldk_ui_begin_disabled(ui, readonly);
      float next_strength = ldk_ui_slider_input(ui, strength, 0.01f, 2.0f);
      ldk_ui_end_disabled(ui);
      if (!readonly && next_strength != strength)
      {
        desc->surface.normal_strength = next_strength;
        changed = true;
      }
      ldk_ui_end_horizontal(ui);
    }

    s_editor_material_row_begin(editor, "Metallic");
    ldk_ui_begin_disabled(ui, readonly);
    float metallic = ldk_ui_slider_input(ui, desc->surface.metallic, 0.0f, 1.0f);
    ldk_ui_end_disabled(ui);
    if (!readonly && metallic != desc->surface.metallic)
    {
      desc->surface.metallic = metallic;
      changed = true;
    }
    ldk_ui_end_horizontal(ui);

    {
      s_editor_material_row_begin(editor, "AO Strength");
      ldk_ui_begin_disabled(ui, readonly);
      float ao_strength = ldk_ui_slider_input(ui, desc->surface.ao_strength, 0.0f, 1.0f);
      ldk_ui_end_disabled(ui);
      if (!readonly && ao_strength != desc->surface.ao_strength)
      {
        desc->surface.ao_strength = ao_strength;
        changed = true;
      }
      ldk_ui_end_horizontal(ui);
    }

    s_editor_material_row_begin(editor, "Emission");
    ldk_ui_begin_disabled(ui, readonly);
    float emission =
        ldk_ui_slider_input(ui, desc->surface.emission, 0.0f, 4.0f);
    ldk_ui_end_disabled(ui);
    if (!readonly && emission != desc->surface.emission)
    {
      desc->surface.emission = emission;
      changed = true;
    }
    ldk_ui_end_horizontal(ui);

    s_editor_material_row_begin(editor, "Emission Fog Resistance");
    ldk_ui_begin_disabled(ui, readonly);
    float emission_fog_resistance = ldk_ui_slider_input(ui,
        desc->surface.emission_fog_resistance, 0.0f, 1.0f);
    ldk_ui_end_disabled(ui);
    if (!readonly &&
        emission_fog_resistance != desc->surface.emission_fog_resistance)
    {
      desc->surface.emission_fog_resistance = emission_fog_resistance;
      changed = true;
    }
    ldk_ui_end_horizontal(ui);

    s_editor_material_row_begin(editor, "Custom Emission Color");
    bool custom_emission = desc->surface.emission_color != 0u;
    ldk_ui_begin_disabled(ui, readonly);
    bool next_custom_emission = ldk_ui_toggle(ui, custom_emission);
    ldk_ui_end_disabled(ui);
    if (!readonly && next_custom_emission != custom_emission)
    {
      desc->surface.emission_color = next_custom_emission ? 0xffffffffu : 0u;
      changed = true;
    }
    ldk_ui_end_horizontal(ui);
    if (desc->surface.emission_color != 0u)
    {
      s_editor_material_row_begin(editor, "Emission Color");
      rgba32 emission_color = desc->surface.emission_color;
      if (ldki_editor_color_field(editor, &emission_color, readonly) && !readonly)
      {
        desc->surface.emission_color = emission_color | 0xffu;
        changed = true;
      }
      ldk_ui_end_horizontal(ui);
    }
  }

  if (textured || lit)
  {
    changed |= s_editor_material_textures_editor(editor, desc, readonly, context);
  }

  s_editor_material_undo_update(editor, undo_property, &initial, changed);
  return changed;
}

bool ldki_editor_inspector_material_asset_editor(LDKEditorContext *editor,
    LDKAssetMaterial *material_asset, bool readonly,
    const LDKMaterialIOContext *context)
{
  typedef struct MaterialDraft
  {
    LDKAssetMaterial *binding;
    LDKMaterialDesc descriptor;
    struct MaterialDraft *next;
  } MaterialDraft;

  static MaterialDraft *drafts = NULL;

  LDKUIContext *ui;
  const LDKAssetMaterialData *data;
  LDKMaterialDesc desc;
  MaterialDraft *draft = NULL;
  MaterialDraft *previous_draft = NULL;
  bool binding_changed = false;

  if (!editor || !material_asset || !context || !context->assets)
  {
    return false;
  }

  ui = &editor->ui;

  for (draft = drafts; draft; draft = draft->next)
  {
    if (draft->binding == material_asset)
    {
      break;
    }

    previous_draft = draft;
  }

  /*
   * An assigned asset owns the descriptor. Any draft that previously
   * belonged to this binding is no longer needed.
   */
  if (!x_handle_is_null(material_asset->h))
  {
    if (draft)
    {
      if (previous_draft)
      {
        previous_draft->next = draft->next;
      }
      else
      {
        drafts = draft->next;
      }

      free(draft);
      draft = NULL;
    }

    data = ldk_asset_manager_material_get_const(
        context->assets, *material_asset);
    if (!data)
    {
      return false;
    }

    ldk_ui_horizontal_line(ui);

    if (data->is_missing)
    {
      s_editor_material_row_begin(editor, "Status");
      ldk_ui_label(ui, "Missing material (magenta checker)");
      ldk_ui_end_horizontal(ui);
      return false;
    }

    desc = data->descriptor;
    LDKEditorUIUndoProperty material_undo = s_editor_material_undo_property(
        editor, &desc, *material_asset, x_handle_null(), 0, 0);

    if (s_editor_material_desc_editor(editor, &desc, readonly,
            context, material_undo.size ? &material_undo : NULL) &&
        !ldk_asset_manager_material_update(
            context->assets, *material_asset, &desc))
    {
      ldki_editor_log_error(
          editor, "Failed to update material asset.");
    }

    data = ldk_asset_manager_material_get_const(
        context->assets, *material_asset);

    s_editor_material_row_begin(
        editor, data ? (data->dirty ? "Shared *" : "Shared") : "");

    ldk_ui_begin_disabled(ui, readonly);

    if (data && ldk_ui_button(ui, "Save Material"))
    {
      LDKMaterialIOResult result;

      if (!ldk_asset_manager_material_save(
              context, *material_asset, &result))
      {
        ldki_editor_log_error(editor, result.error);
      }
    }

    if (ldk_ui_button(ui, "Save As..."))
    {
      XFSPath path = {0};

      if (ldk_os_dialog_show_save_file(
              editor->window, "Create material", "Materials\0*.material\0\0", &path))
      {
        LDKAssetPath asset_path;
        if (ldki_editor_asset_path_validate(editor, &path,
                "Create material",
                "Create the material inside the project's runtree folder.",
                &asset_path))
        {
          LDKMaterialIOResult result;
          LDKAssetMaterial asset =
              ldk_asset_manager_material_create(
                  context, asset_path.buf, &desc, &result);

          if (x_handle_is_null(asset.h))
          {
            ldki_editor_log_error(editor, result.error);
          }
          else
          {
            *material_asset = asset;
            binding_changed = true;

            if (!ldk_asset_manager_material_save(
                    context, asset, &result))
            {
              ldki_editor_log_error(editor, result.error);
            }
          }
        }
      }
    }

    ldk_ui_end_disabled(ui);
    ldk_ui_end_horizontal(ui);
    return binding_changed;
  }

  /*
   * No asset is assigned. Keep an editor-only descriptor until the user
   * chooses Save As..., at which point it becomes a real material asset.
   */
  if (!draft)
  {
    draft = calloc(1, sizeof(*draft));
    if (!draft)
    {
      return false;
    }

    draft->binding = material_asset;

    if (!ldk_material_desc_defaults(
            LDK_MATERIAL_TYPE_VERTEX_COLOR, &draft->descriptor))
    {
      free(draft);
      return false;
    }

    draft->next = drafts;
    drafts = draft;
    previous_draft = NULL;
  }

  ldk_ui_horizontal_line(ui);

  (void)s_editor_material_desc_editor(
      editor, &draft->descriptor, readonly, context, NULL);

  s_editor_material_row_begin(editor, "Draft");
  ldk_ui_begin_disabled(ui, readonly);

  if (ldk_ui_button(ui, "Save As..."))
  {
    XFSPath path = {0};

    if (ldk_os_dialog_show_save_file(
            editor->window, "Create material", "Materials\0*.material\0\0", &path))
    {
      LDKAssetPath asset_path;
      if (ldki_editor_asset_path_validate(editor, &path,
              "Create material",
              "Create the material inside the project's runtree folder.",
              &asset_path))
      {
        LDKMaterialIOResult result;
        LDKAssetMaterial asset =
            ldk_asset_manager_material_create(
                context, asset_path.buf, &draft->descriptor, &result);

        if (x_handle_is_null(asset.h))
        {
          ldki_editor_log_error(editor, result.error);
        }
        else
        {
          *material_asset = asset;
          binding_changed = true;

          if (!ldk_asset_manager_material_save(
                  context, asset, &result))
          {
            ldki_editor_log_error(editor, result.error);
          }

          if (previous_draft)
          {
            previous_draft->next = draft->next;
          }
          else
          {
            drafts = draft->next;
          }

          free(draft);
        }
      }
    }
  }

  ldk_ui_end_disabled(ui);
  ldk_ui_end_horizontal(ui);

  return binding_changed;
}

static void s_editor_inspector_material_slot(LDKEditorContext *editor,
    LDKEntity entity, u32 component_type, LDKMeshSource *mesh,
    u32 material_slot, const char *slot_label,
    const LDKMaterialIOContext *context)
{
  LDKUIContext *ui = &editor->ui;
  LDKAssetMaterial material_asset;
  LDKAssetMaterial selected_asset;
  u64 material_revision;

  ldk_ui_push_id_u32(ui, material_slot);
  ldk_ui_horizontal_line(ui);

  material_asset = s_editor_mesh_material_asset(mesh, material_slot);
  selected_asset = material_asset;
  if (ldki_editor_inspector_material_asset_field(
          editor, slot_label, &selected_asset, false, true))
  {
    if (x_handle_is_null(selected_asset.h))
    {
      LDKMaterialDesc desc = s_editor_mesh_material_desc(mesh, material_slot);
      if (!ldk_mesh_source_set_material_at(mesh, material_slot, &desc))
      {
        ldki_editor_log_error(editor, "Failed to clear material asset.");
      }
    }
    else if (!ldk_mesh_source_set_material_asset_at(
                 mesh, context->assets, material_slot, selected_asset))
    {
      ldki_editor_log_error(editor, "Failed to assign material asset.");
    }
    material_asset = s_editor_mesh_material_asset(mesh, material_slot);
  }

  material_revision = s_editor_mesh_material_revision(mesh, material_slot);
  if (material_revision != 0)
  {
    selected_asset = material_asset;
    if (ldki_editor_inspector_material_asset_editor(
            editor, &selected_asset, false, context) &&
        !s_editor_material_asset_equal(selected_asset, material_asset))
    {
      if (!ldk_mesh_source_set_material_asset_at(
              mesh, context->assets, material_slot, selected_asset))
      {
        ldki_editor_log_error(editor, "Failed to assign material asset.");
      }
    }

    (void)ldk_mesh_source_material_sync(mesh, context->assets);
    ldk_ui_pop_id(ui);
    return;
  }

  LDKMaterialDesc desc = s_editor_mesh_material_desc(mesh, material_slot);
  LDKEditorUIUndoProperty material_undo = s_editor_material_undo_property(
      editor, &desc, ldk_asset_material_null(), entity,
      component_type, material_slot);
  if (s_editor_material_desc_editor(editor, &desc, false,
          context, material_undo.size ? &material_undo : NULL) &&
      !ldk_mesh_source_set_material_at(mesh, material_slot, &desc))
  {
    ldki_editor_log_error(editor, "Failed to update inline material.");
  }

  s_editor_material_row_begin(editor, "");
  if (ldk_ui_button(ui, "Save As..."))
  {
    XFSPath path = {0};
    if (ldk_os_dialog_show_save_file(
            editor->window, "Create material", "Materials\0*.material\0\0", &path))
    {
      LDKAssetPath asset_path;
      if (ldki_editor_asset_path_validate(editor, &path,
              "Create material",
              "Create the material inside the project's runtree folder.",
              &asset_path))
      {
        LDKMaterialIOResult result;
        LDKAssetMaterial asset = ldk_asset_manager_material_create(
            context, asset_path.buf, &desc, &result);
        if (x_handle_is_null(asset.h))
        {
          ldki_editor_log_error(editor, result.error);
        }
        else
        {
          if (!ldk_mesh_source_set_material_asset_at(
                  mesh, context->assets, material_slot, asset))
          {
            ldki_editor_log_error(editor, "Failed to assign material asset.");
          }
          if (!ldk_asset_manager_material_save(context, asset, &result))
          {
            ldki_editor_log_error(editor, result.error);
          }
        }
      }
    }
  }
  ldk_ui_end_horizontal(ui);
  ldk_ui_pop_id(ui);
}

void ldki_editor_inspector_material(
    LDKEditorContext *editor, LDKEntity entity,
    u32 component_type, LDKMeshSource *mesh)
{
  LDKUIContext *ui;
  LDKMaterialIOContext context = {0};
  LDKAssetManager *assets;
  u32 material_count;

  if (!editor || !mesh)
  {
    return;
  }

  ui = &editor->ui;
  assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  if (!assets)
  {
    return;
  }

  context.assets = assets;

  if (!ldk_mesh_source_materials_sync(mesh, assets) ||
      !ldk_mesh_source_material_sync(mesh, assets))
  {
    return;
  }

  material_count = ldk_mesh_source_material_count(mesh);

  ldk_ui_push_id_cstr(ui, "material");
  for (u32 slot = 0; slot < material_count; slot++)
  {
    s_editor_inspector_material_slot(
        editor, entity, component_type, mesh, slot, "Material", &context);
  }
  ldk_ui_pop_id(ui);
}
