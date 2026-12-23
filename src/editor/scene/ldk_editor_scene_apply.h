#ifndef LDK_EDITOR_SCENE_APPLY_H
#define LDK_EDITOR_SCENE_APPLY_H

#include <module/ldk_entity.h>
#include <stdbool.h>

struct LDKEditorContext;

/* Apply to Scene records selected serializable values during Play Current
 * Scene and copies them onto the editor scene after Play is stopped.
 */
bool ldki_editor_scene_play_apply_begin(struct LDKEditorContext *editor);
bool ldki_editor_scene_play_apply_restore(struct LDKEditorContext *editor);
void ldki_editor_scene_play_apply_discard(struct LDKEditorContext *editor);
bool ldki_editor_scene_play_apply_available(
    const struct LDKEditorContext *editor);
bool ldki_editor_scene_play_apply_scene_properties(
    struct LDKEditorContext *editor);
bool ldki_editor_scene_play_component_can_apply(
    const struct LDKEditorContext *editor, LDKEntity entity);
bool ldki_editor_scene_play_apply_component(
    struct LDKEditorContext *editor, LDKEntity entity, u32 component_type);
bool ldki_editor_scene_play_apply_terrain_layer(
    struct LDKEditorContext *editor, LDKEntity entity, u64 layer_id);
bool ldki_editor_scene_play_apply_system(
    struct LDKEditorContext *editor, u64 system_id);

#endif // LDK_EDITOR_SCENE_APPLY_H
