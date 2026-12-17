#ifndef LDK_EDITOR_COLLIDER_GIZMO_H
#define LDK_EDITOR_COLLIDER_GIZMO_H

#include "ldk_editor_internal.h"

/* Submit all visible Collider gizmos for this frame; selected may be null. */
void ldki_editor_collider_gizmo_submit(
    LDKEditorContext *editor, LDKECS *ecs, LDKEntity selected);
void ldki_editor_collider_gizmo_release(LDKEditorContext *editor);

#endif // LDK_EDITOR_COLLIDER_GIZMO_H
