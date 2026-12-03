#ifndef LDK_EDITOR_CAMERA_H
#define LDK_EDITOR_CAMERA_H

#include "ldk_editor_internal.h"

bool ldki_editor_camera_navigation_has_focus(LDKEditorContext *editor);
void ldki_editor_camera_navigation_stop(LDKEditorContext *editor);
void ldki_editor_camera_update(LDKEditorContext *editor, float delta_time);
bool ldki_editor_camera_focus_selected(LDKEditorContext *editor);
bool ldki_editor_camera_projection_toggle(LDKEditorContext *editor);
bool ldki_editor_selected_align_with_view(LDKEditorContext *editor);
void ldki_editor_scene_view_pick(LDKEditorContext *editor, LDKPoint cursor);
bool ldki_editor_camera_ensure(LDKEditorContext *editor);

#endif // LDK_EDITOR_CAMERA_H
