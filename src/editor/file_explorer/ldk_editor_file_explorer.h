#ifndef LDK_EDITOR_FILE_EXPLORER_H
#define LDK_EDITOR_FILE_EXPLORER_H

#include "../ldk_editor_internal.h"

/* Mounts a physical .box file as a read-only root in Project Explorer. */
bool ldki_editor_file_explorer_package_mount(
    LDKEditorContext *editor, const XFSPath *package_path);
void ldki_editor_file_explorer_package_mounts_clear(void);
void ldki_editor_file_explorer_update(LDKEditorContext *editor);
void ldki_editor_file_explorer_delete_selected(LDKEditorContext *editor);
void ldki_editor_file_explorer_focus_runtree(LDKEditorContext *editor);
bool ldki_editor_file_explorer_reveal_asset(
    LDKEditorContext *editor, const char *asset_path);
float ldki_editor_file_explorer_zoom_get(void);
void ldki_editor_file_explorer_zoom_set(float zoom);
float ldki_editor_file_explorer_tree_width_get(void);
void ldki_editor_file_explorer_tree_width_set(float width);

#endif // LDK_EDITOR_FILE_EXPLORER_H
