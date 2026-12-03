#ifndef LDK_EDITOR_ENTITY_OPS_H
#define LDK_EDITOR_ENTITY_OPS_H

#include "ldk_editor_internal.h"

void ldki_editor_entity_required_systems_add(LDKEditorContext *editor,
    LDKEntity entity, u32 first_component, bool recursive);
bool ldki_editor_selected_entity_duplicate(LDKEditorContext *editor);

#endif // LDK_EDITOR_ENTITY_OPS_H
