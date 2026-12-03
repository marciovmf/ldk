#ifndef LDK_EDITOR_PROFILER_H
#define LDK_EDITOR_PROFILER_H

#include "ldk_editor_internal.h"

void ldki_editor_profiler_update(void);
void ldki_editor_profiler_terminate(void);
void ldki_editor_profiler_stop(LDKEditorContext *editor);
void ldki_editor_profiler_frame_event(
    LDKEditorContext *editor, const LDKEvent *event);

#endif // LDK_EDITOR_PROFILER_H
