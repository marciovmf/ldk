#ifndef LDK_EDITOR_FONT_H
#define LDK_EDITOR_FONT_H

#include "ldk_editor_internal.h"

bool ldki_editor_font_apply(
    LDKEditorContext *editor, const char *font_path, i32 font_size);
void ldki_editor_retired_fonts_release(LDKEditorContext *editor);
bool ldki_editor_font_load(LDKEditorContext *editor);

#endif // LDK_EDITOR_FONT_H
