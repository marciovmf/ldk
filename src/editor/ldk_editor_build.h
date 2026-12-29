#ifndef LDK_EDITOR_BUILD_H
#define LDK_EDITOR_BUILD_H

#include "ldk_editor_internal.h"

typedef struct LDKEditorProjectBuildResult
{
  LDKEditorProjectActionType action_type;
  LDKEditorProjectBuildContinuation continuation;
  LDKEditorJobStatus status;
  XFSPath project_file_path;
  XSmallstr project_name;
  XFSPath script_source_path;
  XFSPath script_output_directory;
} LDKEditorProjectBuildResult;

X_PLAT_EXPORT u32 ldk_editor_abi_get(void);
X_PLAT_EXPORT const char *ldk_editor_build_config_get(void);
const char *ldki_editor_cmake_native_arch_get(void);
bool ldki_editor_package_build_request(
    LDKEditorContext *editor, const char *arguments);
bool ldki_editor_project_build_cancel_request(LDKEditorContext *editor);
bool ldki_editor_cmake_path_validate(const char *path, XFSPath *out_path);
void ldki_editor_cmake_discover(LDKEditorContext *editor);
bool ldki_editor_project_cmake_gui_open(LDKEditorContext *editor);
void ldki_editor_project_build_state_clear(LDKEditorContext *editor);
bool ldki_editor_project_build_update(LDKEditorContext *editor,
    LDKEditorProjectBuildResult *completion);
bool ldki_editor_project_build_begin(
    LDKEditorContext *editor, const LDKEditorProjectAction *action);

#endif // LDK_EDITOR_BUILD_H
