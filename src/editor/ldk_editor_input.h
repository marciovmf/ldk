#ifndef LDK_EDITOR_INPUT_H
#define LDK_EDITOR_INPUT_H

#include "ldk_editor_internal.h"

void ldki_editor_mouse_state_get(
    const LDKEditorContext *editor, LDKMouseState *out_state);
float ldki_editor_ui_scale_validated(float scale);
float ldki_editor_ui_scale_get(const LDKEditorContext *editor);
void ldki_editor_ui_scale_update(LDKEditorContext *editor);
bool ldki_editor_event_keyboard(const LDKEvent *event, void *state);
bool ldki_editor_event_text(const LDKEvent *event, void *state);

#endif // LDK_EDITOR_INPUT_H
