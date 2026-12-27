#ifndef LDK_EDITOR_SCHEMATICS_H
#define LDK_EDITOR_SCHEMATICS_H

#include "../ldk_editor_internal.h"

bool ldki_editor_schematics_scene_attach(LDKEditorContext *editor);
bool ldki_editor_schematics_scene_attach_drop(LDKEditorContext *editor, u32 type,
    const XSmallstr *payload);
bool ldki_editor_schematics_scene_inspect(LDKEditorContext *editor, const char *reference);
bool ldki_editor_schematics_scene_detach(LDKEditorContext *editor, u32 index);
bool ldki_editor_schematics_open(LDKEditorContext *editor, const char *reference);
bool ldki_editor_schematics_codegen_unit_find(const XFSPath *directory,
    const XFSPath *source, char name[64]);
void ldki_editor_schematics_generated_c_open(LDKEditorContext *editor,
    const XFSPath *directory, const XFSPath *source);
void ldki_editor_schematics_window_closed(void);
void ldki_editor_schematics_frame_end(LDKEditorContext *editor);
void ldki_editor_schematics_capture_stop(void);
bool ldki_editor_schematics_prepare_play(LDKEditorContext *editor);
void ldki_editor_schematics_terminate(void);
void ldki_editor_schematics_window_show(LDKEditor *editor, void *data);
void ldki_editor_schematics_library_show(LDKEditorContext *editor);

#endif // LDK_EDITOR_SCHEMATICS_H
