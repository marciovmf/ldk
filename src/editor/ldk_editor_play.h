#ifndef LDK_EDITOR_PLAY_H
#define LDK_EDITOR_PLAY_H

#include "ldk_editor_internal.h"

bool ldki_editor_state_enter_play(LDKEditorContext *editor);
bool ldki_editor_state_set_play(LDKEditorContext *editor);
void ldki_editor_state_set_stop(LDKEditorContext *editor);
void ldki_editor_play_busy_close(LDKEditorContext *editor);

#endif // LDK_EDITOR_PLAY_H
