#ifndef LDK_EDITOR_SETTINGS_H
#define LDK_EDITOR_SETTINGS_H

#include <editor/ldk_editor.h>
#include <stdx/stdx_filesystem.h>
#include <stdx/stdx_ini.h>

struct LDKEditorContext;

void ldki_editor_settings_show(LDKEditor *editor, void *data);

bool ldki_editor_ini_bool_write(
    const XFSPath *path, const char *key, bool value);
void ldki_editor_game_view_expanded_set(
    struct LDKEditorContext *editor, bool expanded);
/* Persists the current scene as the last scene of the current project. */
void ldki_editor_last_scene_path_update(struct LDKEditorContext *editor);
bool ldki_editor_last_project_path_write(
    struct LDKEditorContext *editor, const XFSPath *project_path);
void ldki_editor_last_project_path_update(struct LDKEditorContext *editor);
bool ldki_editor_config_load_from_ini(
    struct LDKEditorContext *editor, XIni *ini);

#endif // LDK_EDITOR_SETTINGS_H
