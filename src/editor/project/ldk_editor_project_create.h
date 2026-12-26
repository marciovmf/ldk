#ifndef LDK_EDITOR_PROJECT_CREATE_H
#define LDK_EDITOR_PROJECT_CREATE_H

#include <editor/ldk_editor.h>
#include <stdx/stdx_filesystem.h>

struct LDKEditorContext;

void ldki_editor_project_create_window(LDKEditor *editor, void *data);

bool ldki_editor_project_create_window_open(struct LDKEditorContext *editor);
void ldki_editor_project_create_window_update(struct LDKEditorContext *editor);
void ldki_editor_project_create_window_success(struct LDKEditorContext *editor);
void ldki_editor_project_create_window_mark_generated(const XFSPath *path);
bool ldki_editor_project_create_window_can_resume(const XFSPath *path);

#endif // LDK_EDITOR_PROJECT_CREATE_H
