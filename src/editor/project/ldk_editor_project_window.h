#ifndef LDK_EDITOR_PROJECT_WINDOW_H
#define LDK_EDITOR_PROJECT_WINDOW_H

#include <editor/ldk_editor.h>

struct LDKEditorContext;
void ldki_editor_project_row_begin(struct LDKEditorContext *editor, const char *label);

void ldki_editor_project_window_show(LDKEditor *editor, void *data);

#endif // LDK_EDITOR_PROJECT_WINDOW_H
