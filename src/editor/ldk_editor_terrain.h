#ifndef LDK_EDITOR_TERRAIN_H
#define LDK_EDITOR_TERRAIN_H

#include "ldk_editor_internal.h"

/* Terrain authoring UI is a built-in inspector for LDKTerrainComponent. */
void ldki_editor_terrain_inspector_draw(LDKEditorContext *editor,
    LDKEntity entity);
void ldki_editor_terrain_geometry_inspector_draw(LDKEditorContext *editor,
    LDKEntity entity);
void ldki_editor_terrain_view_update(
    LDKEditorContext *editor, LDKUIRect scene_view_rect);
void ldki_editor_terrain_submit(LDKEditorContext *editor);
void ldki_editor_terrain_frame_end(LDKEditorContext *editor);
void ldki_editor_terrain_terminate(LDKEditorContext *editor);
bool ldki_editor_terrain_project_close(LDKEditorContext *editor);
void *ldki_editor_terrain_undo_resolve(LDKEditorContext *editor,
    LDKEditorUndoKey key, LDKFieldType type, size_t size);
bool ldki_editor_terrain_undo_apply(LDKEditorContext *editor,
    LDKEditorUndoKey key, LDKFieldType type, const void *value, size_t size);
bool ldki_editor_terrain_undo_is_key(LDKEditorUndoKey key);

#endif // LDK_EDITOR_TERRAIN_H
