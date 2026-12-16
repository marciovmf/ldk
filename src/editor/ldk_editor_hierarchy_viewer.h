#ifndef LDK_EDITOR_HIERARCHY_VIEWER_H
#define LDK_EDITOR_HIERARCHY_VIEWER_H

#include "ldk_editor_internal.h"

bool ldki_editor_entity_equal(LDKEntity a, LDKEntity b);
bool ldki_editor_entity_select(LDKEditorContext *editor, LDKEntity entity);
bool ldki_editor_selected_entity_get(
    LDKEditorContext *editor, LDKECS *ecs, LDKEntity *out_entity);
bool ldki_editor_entity_add(LDKEditorContext *editor, LDKECS *ecs);
bool ldki_editor_selected_entity_remove(
    LDKEditorContext *editor, LDKECS *ecs);

#endif // LDK_EDITOR_HIERARCHY_VIEWER_H
