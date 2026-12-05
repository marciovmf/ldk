#ifndef LDK_EDITOR_GRAPH_H
#define LDK_EDITOR_GRAPH_H

#include "ldk_editor_internal.h"

bool ldki_editor_graph_scene_attach(LDKEditorContext *editor);
bool ldki_editor_graph_scene_detach(LDKEditorContext *editor);
bool ldki_editor_graph_scene_open(LDKEditorContext *editor);
bool ldki_editor_graph_open(LDKEditorContext *editor, const char *reference);
void ldki_editor_graph_window_closed(void);
bool ldki_editor_graph_prepare_play(LDKEditorContext *editor);
void ldki_editor_graph_terminate(void);
void ldki_editor_graph_window_show(LDKEditor *editor, void *data);
void ldki_editor_graph_library_show(LDKEditorContext *editor);

#endif // LDK_EDITOR_GRAPH_H
