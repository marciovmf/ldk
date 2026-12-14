#ifndef LDK_EDITOR_ASSET_FIELD_H
#define LDK_EDITOR_ASSET_FIELD_H

#include "ldk_editor_internal.h"

bool ldki_editor_asset_registry_prepare(LDKEditorContext *editor);
bool ldki_editor_asset_path_validate(
    LDKEditorContext *editor, const XFSPath *path, const char *title,
    const char *message, LDKAssetPath *out_asset_path);
bool ldki_editor_image_asset_field_ex(LDKEditorContext *editor,
    const char *label, const char *dialog_title, LDKAssetImage *image,
    bool readonly, bool optional, bool *expanded, bool *removed,
    u32 group_depth, LDKAssetManager *assets);
/* Shared image picker for editor tools outside the Inspector. */
bool ldki_editor_image_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetImage *image, bool readonly);

/* Shared serialized asset reference selection (GUID or logical path). */
bool ldki_editor_asset_reference_assign(LDKEditorContext *editor,
    LDKTypeRef type, char *value, u32 capacity, const XFSPath *selected);
bool ldki_editor_asset_reference_field(LDKEditorContext *editor,
    LDKTypeRef type, char *value, u32 capacity, bool readonly);

#endif // LDK_EDITOR_ASSET_FIELD_H
