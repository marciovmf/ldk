#ifndef LDK_EDITOR_PROJECT_H
#define LDK_EDITOR_PROJECT_H

#include "../ldk_editor_internal.h"

bool ldki_editor_project_settings_apply(
    LDKEditorContext *editor, const LDKProject *project);
bool ldki_editor_project_clean_build_request(LDKEditorContext *editor);
bool ldki_editor_project_create_request(LDKEditorContext *editor,
    const char *project_name, const char *project_root_path,
    const char *cmake_generator, const char *cmake_arch);
bool ldki_editor_project_open_request(
    LDKEditorContext *editor, const char *project_file_path);
bool ldki_editor_project_build_request(LDKEditorContext *editor);
bool ldki_editor_project_script_codegen_request(LDKEditorContext *editor,
    const XFSPath *source_path, bool configure);
bool ldki_editor_project_release_request(LDKEditorContext *editor);
bool ldki_editor_show_open_project_dialog(
    LDKEditorContext *editor, XFSPath *project_path_out);
bool ldki_editor_project_import_packages_reload(LDKEditorContext *editor);
bool ldki_editor_project_load(
    LDKEditorContext *editor, const char *project_file_path);
bool ldki_editor_project_action_process(LDKEditorContext *editor);
bool ldki_editor_project_build_request_with_continuation(
    LDKEditorContext *editor, LDKEditorProjectBuildContinuation continuation);

#endif // LDK_EDITOR_PROJECT_H
