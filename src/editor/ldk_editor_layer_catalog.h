#ifndef LDK_EDITOR_LAYER_CATALOG_H
#define LDK_EDITOR_LAYER_CATALOG_H

#include "ldk_editor_internal.h"

void ldki_editor_layer_catalog_sync(LDKEditorContext *editor);
void ldki_editor_layer_catalog_show(LDKEditor *editor, void *data);
const char *ldki_editor_layer_name_get(LDKEditorContext *editor, u32 layer);

#endif // LDK_EDITOR_LAYER_CATALOG_H
