#ifndef LDK_EDITOR_GAME_VIEWER_H
#define LDK_EDITOR_GAME_VIEWER_H

#include "ldk_editor_internal.h"

void ldki_editor_game_screenshot_save(LDKEditorContext *editor);
void ldki_editor_game_only_update(LDKEditorContext *editor);
void ldki_editor_game_window(LDKEditor *opaque_editor, void *data);
void ldki_editor_statistics_time_update(
    LDKEditorContext *editor, float delta_time);
void ldki_editor_statistics_only(LDKEditorContext *editor, i32 window_width,
    i32 window_height, float delta_time);

#endif // LDK_EDITOR_GAME_VIEWER_H
