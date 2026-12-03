#ifndef LDK_EDITOR_CONSOLE_H
#define LDK_EDITOR_CONSOLE_H

#include "ldk_editor_internal.h"

bool ldki_editor_console_initialize(LDKEditorContext *editor);
void ldki_editor_console_terminate(LDKEditorContext *editor);
void ldki_editor_console_update(LDKEditorContext *editor);
const char *ldki_editor_console_last_message_get(LDKEditorContext *editor,
    LDKEditorConsoleEntryType *out_type);
void ldki_editor_log_error(LDKEditorContext *editor, const char *msg);
void ldki_editor_log_warning(LDKEditorContext *editor, const char *msg);
void ldki_editor_log_info(LDKEditorContext *editor, const char *msg);

#endif // LDK_EDITOR_CONSOLE_H
