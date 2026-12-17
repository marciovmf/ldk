#ifndef LDK_EDITOR_TAG_CATALOG_H
#define LDK_EDITOR_TAG_CATALOG_H

#include "ldk_editor_internal.h"

void ldki_editor_tag_catalog_sync(LDKEditorContext *editor);
void ldki_editor_tag_catalog_show(LDKEditor *editor, void *data);
const char *ldki_editor_tag_name_get(LDKEditorContext *editor, u32 bit);

#endif // LDK_EDITOR_TAG_CATALOG_H
