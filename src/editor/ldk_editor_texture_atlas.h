#ifndef LDK_EDITOR_TEXTURE_ATLAS_H
#define LDK_EDITOR_TEXTURE_ATLAS_H

#include "ldk_editor_internal.h"

void ldki_editor_texture_atlas_window_show(LDKEditor *editor, void *data);
bool ldki_editor_texture_atlas_open(LDKEditorContext *editor,
    const char *filename, const char *logical_path, bool read_only);
void ldki_editor_texture_atlas_terminate(LDKEditorContext *editor);
bool ldki_editor_texture_atlas_project_close(LDKEditorContext *editor);
void ldki_editor_texture_atlas_asset_moved(LDKEditorContext *editor,
    const XFSPath *old_physical, const XFSPath *new_physical,
    const char *old_logical, const char *new_logical, bool directory);

#endif // LDK_EDITOR_TEXTURE_ATLAS_H
