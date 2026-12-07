#ifndef LDK_EDITOR_PROJECT_CREATE_H
#define LDK_EDITOR_PROJECT_CREATE_H

#include <editor/ldk_editor.h>

struct LDKEditorContext;

void ldki_editor_project_create_window(LDKEditor *editor, void *data);

bool ldki_editor_project_create_window_open(struct LDKEditorContext *editor);
void ldki_editor_project_create_window_update(struct LDKEditorContext *editor);

#endif // LDK_EDITOR_PROJECT_CREATE_H
