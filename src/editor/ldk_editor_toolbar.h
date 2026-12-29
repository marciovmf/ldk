#ifndef LDK_EDITOR_TOOLBAR_H
#define LDK_EDITOR_TOOLBAR_H

#include "ldk_editor_internal.h"
#include <stdx/stdx_ini.h>

void ldki_editor_toolbar_show(LDKEditorContext *editor);
void ldki_editor_game_preview_config_load(
    LDKEditorContext *editor, const XIni *ini);
bool ldki_editor_layout_save_as(LDKEditorContext *editor);

#endif // LDK_EDITOR_TOOLBAR_H
