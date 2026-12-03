#ifndef LDK_EDITOR_ANIMATION_H
#define LDK_EDITOR_ANIMATION_H

#include "ldk_editor_internal.h"

void ldki_editor_animation_window_show(LDKEditor *editor, void *data);
void ldki_editor_animation_preview_stop(void);
void ldki_editor_animation_scene_reset(void);
void ldki_editor_animation_preview_tick(LDKEditorContext *editor, float dt);
void ldki_editor_animation_terminate(void);

#endif // LDK_EDITOR_ANIMATION_H
