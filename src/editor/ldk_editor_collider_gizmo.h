#ifndef LDK_EDITOR_COLLIDER_GIZMO_H
#define LDK_EDITOR_COLLIDER_GIZMO_H

#include "ldk_editor_internal.h"

void ldki_editor_collider_gizmo_submit(
    LDKEditorContext *editor, LDKEntity entity, Mat4 world);
void ldki_editor_collider_gizmo_release(LDKEditorContext *editor);

#endif // LDK_EDITOR_COLLIDER_GIZMO_H
