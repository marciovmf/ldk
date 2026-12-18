#ifndef LDK_EDITOR_INSPECTOR_PRIVATE_H
#define LDK_EDITOR_INSPECTOR_PRIVATE_H

#include "../ldk_editor_internal.h"
#include "../ldk_editor_ui.h"
#include <ldk_material_asset.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_instanced_mesh_source.h>
#include <component/ldk_keyframe_animation_source.h>

enum
{
  LDK_EDITOR_INSPECTOR_INPUT_CAPACITY = 64,
};


enum
{
  LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_COMPONENT = 1u,
  LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_SYSTEM = 2u,
  LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_ARRAY = 3u,
  LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_SYSTEM_HEADER = 4u,
  LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_TERRAIN = 5u,
  LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_TERRAIN_ITEM = 6u,
};

typedef struct LDKInspectorNumericRowContext
{
  LDKEntity entity;
  u32 component_type;
  const LDKComponentFieldMeta *field;
} LDKInspectorNumericRowContext;

typedef struct LDKInspectorEulerRowContext
{
  LDKEntity entity;
  u32 component_type;
  const LDKComponentFieldMeta *field;
  void *component;
  void *field_value;
  bool readonly;
} LDKInspectorEulerRowContext;


bool ldki_editor_inspector_layer_mask_draw(LDKEditorContext *editor,
    LDKEntity entity, u32 component_type, const char *field_label,
    u32 current, u32 *out_value);
void ldki_editor_inspector_row_begin(
    LDKEditorContext *editor, const char *label);
bool ldki_editor_inspector_group_expanded(
    u32 domain, u64 owner_id, u32 group_index);
void ldki_editor_inspector_group_expanded_set(
    u32 domain, u64 owner_id, u32 group_index, bool expanded);

bool ldki_editor_inspector_parse_float(const char *text, float *out_value);
bool ldki_editor_inspector_vector_row_input(LDKUIContext *ui, void *user,
    u32 index, float *value, bool readonly);
bool ldki_editor_inspector_euler_quat_equal(Quat a, Quat b);
LDKUIId ldki_editor_inspector_euler_row_content(LDKUIContext *ui, void *user);
const char *ldki_editor_inspector_field_display_name(
    const LDKComponentFieldMeta *field);
void ldki_editor_inspector_field_draw(
    LDKEditorContext *editor, LDKEntity entity,
    u32 component_type, const LDKComponentMeta *meta,
    const LDKComponentFieldMeta *field, void *component);
void ldki_editor_inspector_header_toggle_write(LDKEditorContext *editor,
    LDKEntity entity, u32 component_type, const LDKComponentMeta *meta,
    const LDKComponentFieldMeta *field, void *component, bool next);
void ldki_editor_inspector_fields_draw(
    LDKEditorContext *editor, LDKEntity entity, u32 component_type,
    const LDKComponentMeta *meta, void *component, u32 group_domain,
    u64 group_owner_id);

void ldki_editor_inspector_mesh_selector(
    LDKEditorContext *editor, LDKMeshSource *mesh, bool readonly);
bool ldki_editor_inspector_mesh_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetMesh *value, bool readonly, bool optional);
bool ldki_editor_inspector_font_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetFont *value, bool readonly);
bool ldki_editor_inspector_prefab_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetPrefab *value, bool readonly);
bool ldki_editor_inspector_audio_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetAudio *value, bool readonly);
bool ldki_editor_inspector_keyframe_animation_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetKeyframeAnimation *value, bool readonly);
bool ldki_editor_inspector_material_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetMaterial *value, bool readonly, bool optional);
bool ldki_editor_inspector_skybox_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetSkybox *value, bool readonly, bool optional);
/* Both the runtime source and the Animation window use the same index. */
void ldki_editor_inspector_keyframe_current_draw(
    LDKEditorContext *editor, LDKEntity entity,
    const LDKKeyFrameAnimationSource *source, bool readonly);
void ldki_editor_inspector_keyframe_animations_draw(
    LDKEditorContext *editor, LDKEntity entity,
    LDKKeyFrameAnimationSource *source, bool readonly);
/* Atlas region selection uses a persistent region ID rather than the atlas
 * index. The atlas itself is an LDKAssetTextureAtlas field of the same system
 * or component, referenced by the widget's source= annotation. */
void ldki_editor_inspector_atlas_region_field_draw(
    LDKEditorContext *editor, LDKEntity entity, u32 component_type,
    const LDKComponentMeta *meta, const LDKComponentFieldMeta *field,
    void *component, bool readonly);
bool ldki_editor_inspector_texture_atlas_asset_field(
    LDKEditorContext *editor, const char *label,
    LDKAssetTextureAtlas *value, bool readonly);

bool ldki_editor_inspector_material_asset_editor(LDKEditorContext *editor,
    LDKAssetMaterial *material_asset, bool readonly,
    const LDKMaterialIOContext *context);
void ldki_editor_inspector_material(
    LDKEditorContext *editor, LDKEntity entity,
    u32 component_type, LDKMeshSource *mesh);

bool ldki_editor_inspector_instance_add(LDKInstancedMeshSource *source);
void ldki_editor_inspector_instance_selection_clear(
    LDKEditorContext *editor);
void ldki_editor_inspector_instanced_mesh_instances_draw(
    LDKEditorContext *editor, LDKEntity entity, LDKInstancedMeshSource *source);
u32 ldki_editor_inspector_row_group_depth(void);
void ldki_editor_inspector_edit_state_clear(void);
void ldki_editor_inspector_material_folds_set(bool expanded);

#endif // LDK_EDITOR_INSPECTOR_PRIVATE_H
