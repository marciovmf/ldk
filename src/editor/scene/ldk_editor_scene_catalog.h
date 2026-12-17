#ifndef LDK_EDITOR_SCENE_CATALOG_H
#define LDK_EDITOR_SCENE_CATALOG_H

#include "../ldk_editor_internal.h"

void ldki_editor_scene_catalog_open(LDKEditorContext *editor);
void ldki_editor_scene_catalog_close(LDKEditorContext *editor);
void ldki_editor_scene_catalog_show(LDKEditor *editor, void *data);
void ldki_editor_scene_catalog_sync(LDKEditorContext *editor);

#endif // LDK_EDITOR_SCENE_CATALOG_H
