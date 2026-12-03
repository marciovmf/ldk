#ifndef LDK_EDITOR_GAME_MODULE_H
#define LDK_EDITOR_GAME_MODULE_H

#include "ldk_editor_internal.h"

bool ldki_editor_project_game_module_editor_path_get(
    const LDKProject *project, const char *filename, XFSPath *out_path);
bool ldki_editor_project_editor_game_dll_path_get(
    const LDKProject *project, XFSPath *out_path);
void ldki_editor_project_game_module_watch_close(void);
bool ldki_editor_project_game_module_watch_open(LDKEditorContext *editor);
bool ldki_editor_project_game_module_load(LDKEditorContext *editor);
bool ldki_editor_project_game_module_refresh(LDKEditorContext *editor);
void ldki_editor_project_game_module_watch_update(LDKEditorContext *editor);

#endif // LDK_EDITOR_GAME_MODULE_H
