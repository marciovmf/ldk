#include "ldk_editor_internal.h"
#include "ldk_editor_build.h"
#include "ldk_editor_console.h"
#include "ldk_editor_game_module.h"
#include <ldk_os.h>
#include <ldk_package.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdx/stdx_ini.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <stdx/stdx_thread.h>
#endif

bool ldki_editor_cmake_path_validate(const char *path, XFSPath *out_path)
{
  XFSPath candidate = {0};
  LDKOSProcessDesc desc = {0};
  LDKOSProcessResult result = {0};
  char version[256] = {0};
  char chunk[512];
  size_t used = 0, count;
  i32 major, minor;
  if (!path || !out_path || !x_fs_path_set(&candidate, path) ||
      !x_fs_path_is_absolute(&candidate))
    return false;
  x_fs_path_normalize(&candidate);
  if (!x_fs_path_is_file(&candidate)) return false;
  desc.executable = candidate.buf;
  desc.arguments = "--version";
  LDKOSProcess *process = ldk_os_process_start(&desc, &result);
  if (!process) return false;
  u64 start = ldk_os_time_ticks_get();
  bool ok = false;
  for (;;)
  {
    while ((count = ldk_os_process_output_read(process, chunk, sizeof(chunk))) != 0)
    {
      size_t copy = count < sizeof(version) - 1 - used ? count : sizeof(version) - 1 - used;
      memcpy(version + used, chunk, copy);
      used += copy;
      if (ldk_os_time_ticks_interval_get_seconds(start, ldk_os_time_ticks_get()) >= 5.0) break;
    }
    if (!ldk_os_process_poll(process, &result)) break;
    if (result.completed)
    {
      while (used < sizeof(version) - 1 &&
          (count = ldk_os_process_output_read(process, version + used,
              sizeof(version) - 1 - used)) != 0) used += count;
      ok = result.exit_code == 0 &&
          sscanf(version, "cmake version %d.%d", &major, &minor) == 2 &&
          (major > 4 || (major == 4 && minor >= 3));
      break;
    }
    if (ldk_os_time_ticks_interval_get_seconds(start, ldk_os_time_ticks_get()) >= 5.0) break;
#if defined(_WIN32)
    Sleep(1);
#else
    x_thread_sleep_ms(1);
#endif
  }
  if (!result.completed) ldk_os_process_cancel(process);
  ldk_os_process_destroy(process);
  if (ok) *out_path = candidate;
  return ok;
}

void ldki_editor_cmake_discover(LDKEditorContext *editor)
{
  XFSPath found = {0}, validated = {0};
  XIni ini = {0};
  XIniError error = {0};
  if (editor->cmake_path.length != 0 ||
      !x_fs_executable_find("cmake", &found) ||
      !ldki_editor_cmake_path_validate(found.buf, &validated)) return;
  if (!x_ini_load_file(editor->editor_config_path.buf, &ini, &error)) return;
  bool saved = x_ini_set(&ini, ".editor", "cmake_path", validated.buf) &&
      x_ini_write_file(editor->editor_config_path.buf, &ini, &error);
  x_ini_free(&ini);
  if (saved) editor->cmake_path = validated;
  else ldk_log_warning("Failed to persist detected CMake path.\n");
}

const char *ldki_editor_cmake_native_arch_get(void)
{
#if defined(X_ARCH_X64)
  return "x64";
#elif defined(X_ARCH_X86)
  return "Win32";
#elif defined(X_ARCH_ARM64)
  return "ARM64";
#elif defined(X_ARCH_ARM32)
  return "ARM";
#else
  return "";
#endif
}

static bool s_editor_project_build_desc_init(LDKEditorContext *editor,
    const char *config, LDKProjectBuildDesc *out_desc)
{
  if (editor == NULL || out_desc == NULL)
  {
    return false;
  }

  if (editor->cmake_path.length == 0 ||
      !x_fs_path_is_absolute(&editor->cmake_path) ||
      !x_fs_path_is_file(&editor->cmake_path))
  {
    ldk_os_dialog_show_error(editor->window, "CMake not configured",
        "Configure CMake 4.3 or newer in Editor Settings > Build Tools.");
    return false;
  }

  if (editor->engine_root.length == 0)
  {
    return false;
  }

  *out_desc = (LDKProjectBuildDesc){0};
  out_desc->cmake_path = x_fs_path_cstr(&editor->cmake_path);
  out_desc->ldk_root_path = x_fs_path_cstr(&editor->engine_root);
  out_desc->config = config;
  out_desc->new_console = false;
  return true;
}

static const char *s_editor_project_build_config(
    const LDKEditorProjectBuild *build)
{
  if (build != NULL && build->action_type == LDK_EDITOR_PROJECT_ACTION_RELEASE)
  {
    return "Release";
  }

  if (build != NULL && build->project.build_config.buf[0] != 0)
  {
    return build->project.build_config.buf;
  }

  return "Debug";
}

static const char *s_editor_project_build_stage_label(
    LDKEditorProjectBuildStage stage)
{
  switch (stage)
  {
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CONFIGURE:
    return "CMake configure";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_BUILD:
    return "Game build";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CLEAN:
    return "Game clean";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_CONFIGURE:
    return "Release configure";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_BUILD:
    return "Release build";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_PACKAGE:
    return "Package build";
  default:
    return "Build";
  }
}

static const char *s_editor_project_build_log_name(
    LDKEditorProjectBuildStage stage)
{
  switch (stage)
  {
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CONFIGURE:
    return "configure.log";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_BUILD:
    return "build.log";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CLEAN:
    return "clean.log";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_CONFIGURE:
    return "release-configure.log";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_BUILD:
    return "release-build.log";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_PACKAGE:
    return "package-build.log";
  default:
    return "build.log";
  }
}

static bool s_editor_project_build_log_begin(LDKEditorProjectBuild *build)
{
  XFSPath logs_path;
  FILE *file;

  if (build == NULL || !build->project.loaded)
  {
    return false;
  }

  x_fs_path(&logs_path, x_fs_path_cstr(&build->project.cache_path), "logs");
  x_fs_path_normalize(&logs_path);
  if (!x_fs_directory_create_recursive(logs_path.buf))
  {
    return false;
  }

  x_fs_path(&build->log_path, logs_path.buf,
      s_editor_project_build_log_name(build->stage));
  x_fs_path_normalize(&build->log_path);

  file = fopen(build->log_path.buf, "wb");
  if (file == NULL)
  {
    build->log_path = (XFSPath){0};
    return false;
  }

  fclose(file);
  return true;
}

static void s_editor_project_build_output_drain(LDKEditorContext *editor)
{
  LDKEditorProjectBuild *build;
  char buffer[4096];
  size_t bytes_read;
  FILE *log_file = NULL;

  if (editor == NULL || !editor->project_build.active ||
      editor->project_build.process == NULL)
  {
    return;
  }

  build = &editor->project_build;
  if (build->log_path.length > 0)
  {
    log_file = fopen(build->log_path.buf, "ab");
  }

  while ((bytes_read = ldk_os_process_output_read(
              build->process, buffer, sizeof(buffer))) > 0)
  {
    if (editor->console_sb != NULL)
    {
      x_strbuilder_append_substring(editor->console_sb, buffer, bytes_read);
    }

    if (log_file != NULL)
    {
      fwrite(buffer, 1, bytes_read, log_file);
    }
  }

  if (log_file != NULL)
  {
    fclose(log_file);
  }
}

static void s_editor_job_history_push(LDKEditorContext *editor,
    LDKEditorProjectActionType action_type, LDKEditorJobStatus status)
{
  u32 count;

  if (editor == NULL || action_type == LDK_EDITOR_PROJECT_ACTION_NONE)
  {
    return;
  }

  count = editor->job_history_count;
  if (count < LDK_EDITOR_JOB_HISTORY_CAPACITY)
  {
    count += 1;
  }

  for (u32 i = count; i > 1; --i)
  {
    editor->job_history[i - 1] = editor->job_history[i - 2];
  }

  editor->job_history[0].action_type = action_type;
  editor->job_history[0].status = status;
  editor->job_history_count = count;
}

void ldki_editor_project_build_state_clear(LDKEditorContext *editor)
{
  LDKEditorProjectBuild *build;

  if (editor == NULL)
  {
    return;
  }

  build = &editor->project_build;
  if (build->process != NULL)
  {
    ldk_os_process_destroy(build->process);
    build->process = NULL;
  }

  if (build->package_arguments != NULL)
  {
    x_strbuilder_destroy(build->package_arguments);
    build->package_arguments = NULL;
  }

  ldk_project_unload(&build->project);
  *build = (LDKEditorProjectBuild){0};
}

static bool s_editor_project_build_stage_start(LDKEditorContext *editor)
{
  LDKEditorProjectBuild *build;
  LDKProjectBuildDesc build_desc;
  LDKOSProcessResult process_result = {0};
  const char *config;

  if (editor == NULL || !editor->project_build.active)
  {
    return false;
  }

  build = &editor->project_build;
  config = s_editor_project_build_config(build);
  if (build->stage != LDK_EDITOR_PROJECT_BUILD_STAGE_PACKAGE &&
      !s_editor_project_build_desc_init(editor, config, &build_desc))
  {
    return false;
  }

  if (!s_editor_project_build_log_begin(build))
  {
    ldki_editor_log_warning(editor, "Failed to create build log file.");
  }

  if (editor->console_sb != NULL)
  {
    x_strbuilder_append_format(editor->console_sb, "\n[%s]\n",
        s_editor_project_build_stage_label(build->stage));
    if (build->log_path.length > 0)
    {
      x_strbuilder_append_format(
          editor->console_sb, "Log: %s\n", build->log_path.buf);
    }
  }

  switch (build->stage)
  {
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CONFIGURE:
    build->process = ldk_project_generate_game_module_start(
        &build->project, &build_desc, &process_result);
    break;
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_BUILD:
    build->process = ldk_project_build_game_module_start(
        &build->project, &build_desc, &process_result);
    break;
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CLEAN:
    build->process = ldk_project_clean_game_module_start(
        &build->project, &build_desc, &process_result);
    break;
  case LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_CONFIGURE:
    build->process = ldk_project_generate_game_launcher_start(
        &build->project, &build_desc, &process_result);
    break;
  case LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_BUILD:
    build->process = ldk_project_build_game_launcher_start(
        &build->project, &build_desc, &process_result);
    break;
  case LDK_EDITOR_PROJECT_BUILD_STAGE_PACKAGE:
  {
    XFSPath executable = {0};
    LDKOSProcessDesc process_desc = {0};
#ifdef _WIN32
    const char *executable_name = "box.exe";
#else
    const char *executable_name = "box";
#endif
    XFSPath executable_directory = {0};
    if (build->package_arguments == NULL ||
        !x_fs_path_from_executable(&executable_directory) ||
        !x_fs_path_dirname(&executable_directory, &executable_directory) ||
        !x_fs_path(&executable, x_fs_path_cstr(&executable_directory),
            executable_name) ||
        !x_fs_path_is_file(&executable))
    {
      return false;
    }

    process_desc.executable = x_fs_path_cstr(&executable);
    process_desc.arguments =
        x_strbuilder_to_string(build->package_arguments);
    process_desc.working_directory =
        x_fs_path_cstr(&build->project.project_root_path);
    process_desc.new_console = false;
    ldk_log_info("Packaging game\n\"%s\" %s",
        process_desc.executable, process_desc.arguments);
    build->process = ldk_os_process_start(&process_desc, &process_result);
    break;
  }
  default:
    return false;
  }

  if (build->process == NULL)
  {
    if (editor->console_sb != NULL)
    {
      x_strbuilder_append_format(editor->console_sb,
          "Failed to start process. OS error: %u\n", process_result.os_error);
    }
    return false;
  }

  return true;
}

static LDKEditorProjectBuildResult s_editor_project_build_report_finish(
    LDKEditorContext *editor, LDKEditorJobStatus status)
{
  LDKEditorProjectBuild *build = &editor->project_build;
  LDKEditorProjectBuildResult result = {0};
  const char *stage_label = s_editor_project_build_stage_label(build->stage);

  result.action_type = build->action_type;
  result.continuation = build->continuation;
  result.status = status;
  result.project_file_path = build->project_file_path;
  result.project_name = build->project.name;

  s_editor_job_history_push(editor, result.action_type, status);
  ldki_editor_project_build_state_clear(editor);

  if (status == LDK_EDITOR_JOB_STATUS_FAILED)
  {
    ldk_log_error("Project operation failed: '%s' for '%s'.\n",
        stage_label, result.project_file_path.buf);
  }
  else
  {
    ldk_log_info("Project operation '%s' for '%s' (%s).\n",
        stage_label, result.project_file_path.buf,
        status == LDK_EDITOR_JOB_STATUS_CANCELLED ? "cancelled" : "completed");
  }

  return result;
}

static bool s_editor_project_build_output_validate(
    LDKEditorProjectBuild *build)
{
  XFSPath output_path;
  const char *config;

  if (build == NULL || !build->project.loaded)
  {
    return false;
  }

  config = s_editor_project_build_config(build);
  if (build->action_type == LDK_EDITOR_PROJECT_ACTION_RELEASE)
  {
    if (!ldk_project_game_launcher_output_path_get(
            &build->project, config, &output_path))
    {
      return false;
    }
  }
  else
  {
    if (!ldk_project_game_module_output_path_get(
            &build->project, config, &output_path))
    {
      return false;
    }
  }

  return x_fs_path_is_file(&output_path);
}

bool ldki_editor_project_build_update(LDKEditorContext *editor,
    LDKEditorProjectBuildResult *completion)
{
  LDKEditorProjectBuild *build;
  LDKOSProcessResult process_result = {0};
  bool poll_ok;
  bool process_cancelled;

  if (editor == NULL || !editor->project_build.active)
  {
    return true;
  }

  build = &editor->project_build;
  if (build->process == NULL)
  {
    *completion = s_editor_project_build_report_finish(
        editor, LDK_EDITOR_JOB_STATUS_FAILED);
    return false;
  }

  s_editor_project_build_output_drain(editor);

  if (build->cancel_requested && !build->cancel_sent)
  {
    if (ldk_os_process_cancel(build->process))
    {
      build->cancel_sent = true;
      if (editor->console_sb != NULL)
      {
        x_strbuilder_append(editor->console_sb,
            "\n[build cancellation requested]\n");
      }
    }
  }

  poll_ok = ldk_os_process_poll(build->process, &process_result);
  s_editor_project_build_output_drain(editor);

  if (!poll_ok)
  {
    if (editor->console_sb != NULL)
    {
      x_strbuilder_append_format(editor->console_sb,
          "\nProcess polling failed. OS error: %u\n", process_result.os_error);
    }
    ldk_log_error("Build process polling failed for '%s' at '%s' "
                  "(OS error %u).\n", build->project_file_path.buf,
        s_editor_project_build_stage_label(build->stage),
        process_result.os_error);
    *completion = s_editor_project_build_report_finish(
        editor, LDK_EDITOR_JOB_STATUS_FAILED);
    return false;
  }

  if (!process_result.completed)
  {
    return true;
  }

  process_cancelled = ldk_os_process_was_cancelled(build->process);
  ldk_os_process_destroy(build->process);
  build->process = NULL;

  if (build->cancel_requested || process_cancelled)
  {
    *completion = s_editor_project_build_report_finish(
        editor, LDK_EDITOR_JOB_STATUS_CANCELLED);
    return true;
  }

  if (process_result.exit_code != 0)
  {
    if (editor->console_sb != NULL)
    {
      x_strbuilder_append_format(editor->console_sb,
          "\nProcess exited with code %u.\n", process_result.exit_code);
    }
    ldk_log_error("Build process failed for '%s' at '%s' "
                  "(exit code %u, log: %s).\n",
        build->project_file_path.buf,
        s_editor_project_build_stage_label(build->stage),
        process_result.exit_code, build->log_path.buf);
    *completion = s_editor_project_build_report_finish(
        editor, LDK_EDITOR_JOB_STATUS_FAILED);
    return false;
  }

  switch (build->stage)
  {
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CONFIGURE:
    build->stage = LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_BUILD;
    break;
  case LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_CONFIGURE:
    build->stage = LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_BUILD;
    break;
  case LDK_EDITOR_PROJECT_BUILD_STAGE_PACKAGE:
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CLEAN:
    *completion = s_editor_project_build_report_finish(
        editor, LDK_EDITOR_JOB_STATUS_DONE);
    return true;
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_BUILD:
  case LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_BUILD:
    if (!s_editor_project_build_output_validate(build))
    {
      *completion = s_editor_project_build_report_finish(
          editor, LDK_EDITOR_JOB_STATUS_FAILED);
      return false;
    }

    *completion = s_editor_project_build_report_finish(
        editor, LDK_EDITOR_JOB_STATUS_DONE);
    return true;
  default:
    *completion = s_editor_project_build_report_finish(
        editor, LDK_EDITOR_JOB_STATUS_FAILED);
    return false;
  }

  if (!s_editor_project_build_stage_start(editor))
  {
    *completion = s_editor_project_build_report_finish(
        editor, LDK_EDITOR_JOB_STATUS_FAILED);
    return false;
  }

  return true;
}

bool ldki_editor_project_build_begin(
    LDKEditorContext *editor, const LDKEditorProjectAction *action)
{
  LDKEditorProjectBuild *build;
  LDKProjectBuildDesc build_desc;
  LDKProjectCreateDesc create_desc = {0};
  XFSPath project_file_path;
  const char *config;

  if (editor == NULL || action == NULL || editor->project_build.active)
  {
    return false;
  }

  config = action->type == LDK_EDITOR_PROJECT_ACTION_RELEASE
               ? "Release"
               : editor->project.loaded && editor->project.build_config.buf[0]
                   ? editor->project.build_config.buf
                   : "Debug";
  if (!s_editor_project_build_desc_init(editor, config, &build_desc))
  {
    return false;
  }

  build = &editor->project_build;
  *build = (LDKEditorProjectBuild){0};
  build->action_type = action->type;
  build->continuation = action->build_continuation;

  if (action->type == LDK_EDITOR_PROJECT_ACTION_CREATE)
  {
    create_desc.project_name = action->project_name.buf;
    create_desc.project_root_path = action->project_root_path.buf;
    create_desc.cmake_generator = action->cmake_generator.buf;
    create_desc.cmake_arch = action->cmake_arch.buf;

    if (!ldk_project_create(&create_desc))
    {
      return false;
    }

    x_fs_path(&project_file_path, action->project_root_path.buf,
        action->project_name.buf);
    x_fs_path_change_extension(&project_file_path, "ldk");
    x_fs_path_normalize(&project_file_path);

    if (!ldk_project_load(&build->project, project_file_path.buf))
    {
      *build = (LDKEditorProjectBuild){0};
      return false;
    }

    build->project_file_path = project_file_path;
    build->stage = LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CONFIGURE;
  }
  else
  {
    if (!editor->project.loaded)
    {
      *build = (LDKEditorProjectBuild){0};
      return false;
    }

    build->project = editor->project;
    build->project_file_path = editor->project.project_file_path;
    if (action->type == LDK_EDITOR_PROJECT_ACTION_RELEASE)
    {
      build->stage = LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_CONFIGURE;
    }
    else if (action->type == LDK_EDITOR_PROJECT_ACTION_CLEAN)
    {
      build->stage = LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CLEAN;
    }
    else
    {
      build->stage = LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CONFIGURE;
    }
  }

  if (action->type != LDK_EDITOR_PROJECT_ACTION_CLEAN &&
      !ldk_project_write_runtime_ini(&build->project))
  {
    ldk_project_unload(&build->project);
    *build = (LDKEditorProjectBuild){0};
    return false;
  }

  if (action->type == LDK_EDITOR_PROJECT_ACTION_CLEAN)
  {
    ldki_editor_project_game_module_watch_close();
  }

  build->active = true;
  editor->jobs_popup_open_requested = true;
  if (!s_editor_project_build_stage_start(editor))
  {
    LDKEditorProjectActionType action_type = build->action_type;
    s_editor_job_history_push(
        editor, build->action_type, LDK_EDITOR_JOB_STATUS_FAILED);
    ldki_editor_project_build_state_clear(editor);
    if (action_type == LDK_EDITOR_PROJECT_ACTION_CLEAN && ldk_game_get() != NULL)
    {
      ldki_editor_project_game_module_watch_open(editor);
    }
    return false;
  }

  return true;
}

bool ldki_editor_package_build_request(
    LDKEditorContext *editor, const char *arguments)
{
  LDKEditorProjectBuild *build;

  if (editor == NULL || !editor->project.loaded || arguments == NULL ||
      arguments[0] == 0 || editor->project_build.active ||
      editor->pending_project_action.type != LDK_EDITOR_PROJECT_ACTION_NONE)
  {
    return false;
  }

  build = &editor->project_build;
  *build = (LDKEditorProjectBuild){0};
  build->package_arguments = x_strbuilder_create();
  if (build->package_arguments == NULL)
  {
    *build = (LDKEditorProjectBuild){0};
    return false;
  }
  x_strbuilder_append(build->package_arguments, arguments);

  build->project = editor->project;
  build->project_file_path = editor->project.project_file_path;
  build->action_type = LDK_EDITOR_PROJECT_ACTION_PACKAGE;
  build->stage = LDK_EDITOR_PROJECT_BUILD_STAGE_PACKAGE;
  build->active = true;
  editor->jobs_popup_open_requested = true;

  if (!s_editor_project_build_stage_start(editor))
  {
    s_editor_job_history_push(
        editor, build->action_type, LDK_EDITOR_JOB_STATUS_FAILED);
    ldki_editor_project_build_state_clear(editor);
    return false;
  }

  return true;
}

bool ldki_editor_project_build_cancel_request(LDKEditorContext *editor)
{
  if (editor == NULL)
  {
    return false;
  }

  if (editor->project_build.active)
  {
    editor->project_build.cancel_requested = true;
    return true;
  }

  if (editor->pending_project_action.type == LDK_EDITOR_PROJECT_ACTION_CREATE ||
      editor->pending_project_action.type == LDK_EDITOR_PROJECT_ACTION_BUILD ||
      editor->pending_project_action.type == LDK_EDITOR_PROJECT_ACTION_CLEAN ||
      editor->pending_project_action.type == LDK_EDITOR_PROJECT_ACTION_RELEASE)
  {
    editor->pending_project_action = (LDKEditorProjectAction){0};
    return true;
  }

  return false;
}
