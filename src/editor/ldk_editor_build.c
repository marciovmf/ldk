#include "ldk_editor_internal.h"
#include "ldk_editor_build.h"
#include "../ldk_project_cmake_cache.h"
#include "ldk_editor_console.h"
#include "dock/ldk_editor_dock.h"
#include "project/ldk_editor_project_create.h"
#include "ldk_editor_game_module.h"
#include "schematics/ldk_editor_schematics.h"
#include <ldk_os.h>
#include <ldk_game.h>
#include <ldk_package.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdx/stdx_ini.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <stdx/stdx_thread.h>
#include <unistd.h>
#endif

/*
 * Resolve CMake paths independently of PATHEXT and shell aliases. CMake must
 * be a directly launchable executable, not a .cmd/.bat wrapper.
 */
static bool s_editor_cmake_path_absolute(const char *path)
{
  if (!path || !path[0])
    return false;
#if defined(_WIN32)
  return (path[0] == '\\' && path[1] == '\\') ||
      (path[0] && path[1] == ':' &&
       (path[2] == '\\' || path[2] == '/'));
#else
  return path[0] == '/';
#endif
}

static bool s_editor_cmake_path_resolve(const char *path, XFSPath *out_path)
{
  if (!path || !path[0] || !out_path)
    return false;

#if defined(_WIN32)
  wchar_t input[X_FS_PATH_MAX_LENGTH];
  wchar_t absolute[X_FS_PATH_MAX_LENGTH];
  DWORD length;
  DWORD attributes;
  int utf8_length;

  /* ldk_os_process_start uses UTF-8 paths converted to UTF-16. Use the same
   * encoding here rather than testing an ANSI representation of the path. */
  if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1,
          input, (int)(sizeof(input) / sizeof(input[0]))))
    return false;

  length = GetFullPathNameW(input, (DWORD)(sizeof(absolute) / sizeof(absolute[0])),
      absolute, NULL);
  if (!length || length >= (sizeof(absolute) / sizeof(absolute[0])))
    return false;

  attributes = GetFileAttributesW(absolute);
  if (attributes == INVALID_FILE_ATTRIBUTES ||
      (attributes & FILE_ATTRIBUTE_DIRECTORY))
    return false;

  utf8_length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
      absolute, -1, out_path->buf, (int)sizeof(out_path->buf), NULL, NULL);
  if (!utf8_length)
    return false;

  out_path->length = (size_t)utf8_length - 1;
  return true;
#else
  XFSPath candidate = {0};
  if (s_editor_cmake_path_absolute(path))
  {
    if (!x_fs_path_set(&candidate, path))
      return false;
  }
  else
  {
    if (!getcwd(candidate.buf, sizeof(candidate.buf)))
      return false;
    candidate.length = strlen(candidate.buf);
    if (!x_fs_path_join(&candidate, path))
      return false;
  }
  x_fs_path_normalize(&candidate);
  if (!x_fs_path_is_file(&candidate) || access(candidate.buf, X_OK) != 0)
    return false;
  *out_path = candidate;
  return true;
#endif
}

bool ldki_editor_cmake_path_validate(const char *path, XFSPath *out_path)
{
  XFSPath candidate = {0};
  LDKOSProcessDesc desc = {0};
  LDKOSProcessResult result = {0};
  char version[512] = {0};
  char chunk[512];
  size_t used = 0, count;
  i32 major = 0, minor = 0;
  bool ok = false;

  if (!out_path || !s_editor_cmake_path_absolute(path))
  {
    ldk_log_error("[CMake] Expected an absolute executable path, got '%s'.\n",
        path ? path : "<null>");
    return false;
  }

  if (!s_editor_cmake_path_resolve(path, &candidate))
  {
    ldk_log_error("[CMake] Executable does not exist, cannot be accessed, "
        "or its path is too long: '%s'.\n", path);
    return false;
  }

  ldk_log_info("[CMake] Validating '%s' with --version.\n", candidate.buf);
  desc.executable = candidate.buf;
  desc.arguments = "--version";
  LDKOSProcess *process = ldk_os_process_start(&desc, &result);
  if (!process)
  {
    ldk_log_error("[CMake] Could not launch '%s --version' (OS error %u).\n",
        candidate.buf, result.os_error);
    return false;
  }

  u64 start = ldk_os_time_ticks_get();
  for (;;)
  {
    while ((count = ldk_os_process_output_read(process, chunk, sizeof(chunk))) != 0)
    {
      size_t available = sizeof(version) - 1 - used;
      size_t copy = count < available ? count : available;
      memcpy(version + used, chunk, copy);
      used += copy;
      version[used] = '\0';
      if (ldk_os_time_ticks_interval_get_seconds(
              start, ldk_os_time_ticks_get()) >= 5.0)
        break;
    }

    if (!ldk_os_process_poll(process, &result))
    {
      ldk_log_error("[CMake] Version process polling failed for '%s' "
          "(OS error %u).\n", candidate.buf, result.os_error);
      break;
    }

    if (result.completed)
    {
      while (used < sizeof(version) - 1 &&
          (count = ldk_os_process_output_read(process, version + used,
              sizeof(version) - 1 - used)) != 0)
        used += count;
      version[used] = '\0';

      if (result.exit_code != 0)
      {
        ldk_log_error("[CMake] '%s --version' exited with code %u. Output: %s\n",
            candidate.buf, result.exit_code, version);
      }
      else if (sscanf(version, " cmake version %d.%d", &major, &minor) != 2)
      {
        ldk_log_error("[CMake] Could not parse the version of '%s'. Output: %s\n",
            candidate.buf, version[0] ? version : "<no output>");
      }
      else if (major < 4 || (major == 4 && minor < 3))
      {
        ldk_log_error("[CMake] '%s' reports %d.%d; CMake 4.3 or newer is required.\n",
            candidate.buf, major, minor);
      }
      else
      {
        ldk_log_info("[CMake] Accepted version %d.%d at '%s'.\n",
            major, minor, candidate.buf);
        ok = true;
      }
      break;
    }

    if (ldk_os_time_ticks_interval_get_seconds(
            start, ldk_os_time_ticks_get()) >= 5.0)
    {
      ldk_log_error("[CMake] '%s --version' timed out after 5 seconds.\n",
          candidate.buf);
      break;
    }
#if defined(_WIN32)
    Sleep(1);
#else
    x_thread_sleep_ms(1);
#endif
  }

  if (!result.completed)
    ldk_os_process_cancel(process);
  ldk_os_process_destroy(process);

  if (ok)
    *out_path = candidate;
  return ok;
}

/* Resolve the default command through the editor process's inherited PATH.
 * On Windows request the actual .exe, regardless of PATHEXT. */
static bool s_editor_cmake_find_on_path(XFSPath *out_path)
{
  XFSPath found = {0};
  XFSPath absolute = {0};

#if defined(_WIN32)
  DWORD capacity = GetEnvironmentVariableW(L"PATH", NULL, 0);
  if (!capacity)
  {
    ldk_log_warning("[CMake] The editor process has no readable PATH.\n");
    return false;
  }

  wchar_t *path = malloc((size_t)capacity * sizeof(*path));
  if (!path)
  {
    ldk_log_error("[CMake] Failed to allocate PATH buffer.\n");
    return false;
  }

  DWORD length = GetEnvironmentVariableW(L"PATH", path, capacity);
  if (!length || length >= capacity)
  {
    free(path);
    ldk_log_warning("[CMake] Failed to read the editor process's PATH.\n");
    return false;
  }

  wchar_t executable[X_FS_PATH_MAX_LENGTH];
  DWORD executable_capacity = (DWORD)(sizeof(executable) / sizeof(executable[0]));
  /* Pass PATH explicitly: do not search the current directory or other
   * Windows default search locations before PATH. */
  length = SearchPathW(path, L"cmake.exe", NULL, executable_capacity,
      executable, NULL);
  DWORD search_error = length == 0 ? GetLastError() : 0;
  free(path);

  if (!length || length >= executable_capacity)
  {
    ldk_log_warning("[CMake] cmake.exe was not found on the PATH inherited "
        "by this editor process, or its path is too long (OS error %u).\n",
        (u32)search_error);
    return false;
  }

  int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
      executable, -1, found.buf, (int)sizeof(found.buf), NULL, NULL);
  if (!bytes)
  {
    ldk_log_error("[CMake] The discovered executable path cannot be stored "
        "as UTF-8 (OS error %u).\n", (u32)GetLastError());
    return false;
  }
  found.length = (size_t)bytes - 1;
#else
  if (!x_fs_executable_find("cmake", &found))
  {
    ldk_log_warning("[CMake] cmake was not found on the PATH inherited "
        "by this editor process.\n");
    return false;
  }
#endif

  if (!s_editor_cmake_path_resolve(found.buf, &absolute))
  {
    ldk_log_error("[CMake] PATH resolved to an inaccessible executable: '%s'.\n",
        found.buf);
    return false;
  }

  ldk_log_info("[CMake] PATH resolved to '%s'.\n", absolute.buf);
  return ldki_editor_cmake_path_validate(absolute.buf, out_path);
}

void ldki_editor_cmake_discover(LDKEditorContext *editor)
{
  XFSPath validated = {0};
  XIni ini = {0};
  XIniError error = {0};

  if (!editor)
    return;

  if (editor->cmake_path.length != 0)
  {
    ldk_log_info("[CMake] Using saved executable '%s'.\n",
        editor->cmake_path.buf);
    return;
  }

  ldk_log_info("[CMake] No saved path. Searching the editor's PATH.\n");
  if (!s_editor_cmake_find_on_path(&validated))
    return;

  /* The executable is already validated. Failure to persist the setting
   * must not prevent this editor session from using it. */
  editor->cmake_path = validated;
  ldk_log_info("[CMake] Active executable: '%s'.\n", validated.buf);

  if (!x_ini_load_file(editor->editor_config_path.buf, &ini, &error))
  {
    ldk_log_warning("[CMake] Cannot read settings '%s' to persist discovery: %s. "
        "Using the detected CMake for this session.\n",
        editor->editor_config_path.buf,
        error.message ? error.message : "unknown INI error");
    x_ini_free(&ini);
    return;
  }

  if (!x_ini_set(&ini, ".editor", "cmake_path", validated.buf))
  {
    ldk_log_warning("[CMake] Failed to update .editor/cmake_path in '%s'. "
        "Using the detected CMake for this session.\n",
        editor->editor_config_path.buf);
  }
  else if (!x_ini_write_file(editor->editor_config_path.buf, &ini, &error))
  {
    ldk_log_warning("[CMake] Cannot save settings '%s': %s. "
        "Using the detected CMake for this session.\n",
        editor->editor_config_path.buf,
        error.message ? error.message : "unknown INI error");
  }
  else
  {
    ldk_log_info("[CMake] Saved executable to '%s'.\n",
        editor->editor_config_path.buf);
  }

  x_ini_free(&ini);
}

/* The GUI runs with the project as its working directory. Resolve any
 * relative paths against the editor's current directory before launching it. */
static bool s_editor_cmake_gui_absolute_path(
    const XFSPath *path, XFSPath *out)
{
  if (path->length == 0)
    return false;

  if (s_editor_cmake_path_absolute(path->buf))
  {
    *out = *path;
    return true;
  }

  return x_fs_cwd_get(out) > 0 && out->length < sizeof(out->buf) &&
      x_fs_path_join(out, path->buf) > 0;
}

bool ldki_editor_project_cmake_gui_open(LDKEditorContext *editor)
{
  if (editor == NULL || !editor->project.loaded ||
      editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      editor->project_build.active ||
      editor->pending_project_action.type != LDK_EDITOR_PROJECT_ACTION_NONE)
  {
    return false;
  }

  if (editor->cmake_path.length == 0)
    ldki_editor_cmake_discover(editor);

  XFSPath cmake = {0};
  if (!s_editor_cmake_path_absolute(editor->cmake_path.buf) ||
      !s_editor_cmake_path_resolve(editor->cmake_path.buf, &cmake))
  {
    ldki_editor_log_error(editor,
        "No valid CMake executable. Configure it in Editor Settings > Build Tools.");
    return false;
  }

#if defined(_WIN32)
  const char *gui_name = "cmake-gui.exe";
#else
  const char *gui_name = "cmake-gui";
#endif
  XFSPath gui_path = {0};
  XFSPath gui = {0};
  XSlice basename = x_fs_path_basename_cstr(cmake.buf);
  size_t directory_length = cmake.length - basename.length;
  int written = snprintf(gui_path.buf, sizeof(gui_path.buf),
      "%.*s%s", (int)directory_length, cmake.buf, gui_name);
  if (written < 0 || (size_t)written >= sizeof(gui_path.buf) ||
      !s_editor_cmake_path_resolve(gui_path.buf, &gui))
  {
    ldki_editor_log_error(editor,
        "CMake GUI not found alongside the configured CMake executable.");
    return false;
  }

  XFSPath project_root = {0};
  XFSPath source_path = {0};
  XFSPath build_path = {0};
  if (!s_editor_cmake_gui_absolute_path(
          &editor->project.project_root_path, &project_root) ||
      !s_editor_cmake_gui_absolute_path(&editor->engine_root, &source_path) ||
      !s_editor_cmake_gui_absolute_path(
          &editor->project.cmake_root_path, &build_path))
  {
    ldki_editor_log_error(editor, "Invalid CMake project or workspace path.");
    return false;
  }

  /* CMake accepts forward slashes on Windows, including at the end of a
   * path, where a backslash would otherwise escape the closing quote. */
#if defined(_WIN32)
  for (size_t i = 0; i < source_path.length; ++i)
    if (source_path.buf[i] == '\\')
      source_path.buf[i] = '/';
  for (size_t i = 0; i < build_path.length; ++i)
    if (build_path.buf[i] == '\\')
      build_path.buf[i] = '/';
#endif
  char arguments[sizeof(source_path.buf) + sizeof(build_path.buf) + 32];
  written = snprintf(arguments, sizeof(arguments), "-S \"%s\" -B \"%s\"",
      source_path.buf, build_path.buf);
  if (written < 0 || (size_t)written >= sizeof(arguments))
  {
    ldki_editor_log_error(editor, "CMake GUI arguments are too long.");
    return false;
  }

  const LDKOSProcessDesc desc = {
      .executable = gui.buf,
      .arguments = arguments,
      .working_directory = project_root.buf,
      .new_console = false};
  ldk_log_info("[CMake] Opening GUI\n\"%s\" %s\n",
      desc.executable, desc.arguments);
  LDKOSProcessResult result = ldk_os_process_launch(&desc);
  if (!result.started)
  {
    char message[128];
    snprintf(message, sizeof(message),
        "Could not open CMake GUI (OS error %u).", result.os_error);
    ldki_editor_log_error(editor, message);
    return false;
  }

  return true;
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

static void s_editor_project_create_trace(LDKEditorContext *editor,
    const char *stage, const char *detail)
{
  const char *message = detail != NULL ? detail : "";
  (void)editor;
  ldk_log_info("[Project Creation] %s%s%s\n", stage,
      message[0] != 0 ? ": " : "", message);
}

static void s_editor_project_create_error(LDKEditorContext *editor,
    const char *stage, const char *detail)
{
  const char *message = detail != NULL ? detail : "";
  char text[1024];
  snprintf(text, sizeof(text), "[Project Creation] %s%s%s", stage,
      message[0] != 0 ? ": " : "", message);
  ldki_editor_log_error(editor, text);
}

static bool s_editor_project_build_desc_init(LDKEditorContext *editor,
    const char *config, LDKProjectBuildDesc *out_desc)
{
  if (editor == NULL || out_desc == NULL)
  {
    ldk_log_error("[Project Creation] Build descriptor initialization failed: invalid editor or output descriptor.\n");
    return false;
  }

  ldk_log_info("[Project Creation] Validating build tools: CMake='%s'; engine root='%s'.\n",
      editor->cmake_path.buf, editor->engine_root.buf);

  if (editor->cmake_path.length == 0)
    ldki_editor_cmake_discover(editor);

  if (editor->cmake_path.length == 0)
  {
    ldki_editor_log_error(editor,
        "[CMake] No valid CMake executable was configured or found on PATH. "
        "Configure CMake 4.3 or newer in Editor Settings > Build Tools. "
        "See the preceding discovery diagnostics.");
    return false;
  }

  XFSPath resolved = {0};
  if (!s_editor_cmake_path_absolute(editor->cmake_path.buf) ||
      !s_editor_cmake_path_resolve(editor->cmake_path.buf, &resolved))
  {
    s_editor_project_create_error(editor,
        "Configured CMake path is invalid or inaccessible",
        editor->cmake_path.buf);
    return false;
  }

  editor->cmake_path = resolved;

  if (editor->engine_root.length == 0)
  {
    s_editor_project_create_error(editor, "Engine path validation failed",
        "Engine root path is empty.");
    return false;
  }

  *out_desc = (LDKProjectBuildDesc){0};
  out_desc->cmake_path = x_fs_path_cstr(&editor->cmake_path);
  out_desc->ldk_root_path = x_fs_path_cstr(&editor->engine_root);
  out_desc->config = config;
  out_desc->new_console = false;
  s_editor_project_create_trace(editor, "Build tools validated",
      out_desc->cmake_path);
  ldk_log_info("[Project Creation] Engine root: '%s'; configuration: '%s'.\n",
      out_desc->ldk_root_path, config != NULL ? config : "<null>");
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

  return LDK_PROJECT_DEFAULT_CONFIG;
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
  case LDK_EDITOR_PROJECT_BUILD_STAGE_SCRIPT_CODEGEN:
    return "Generate script C";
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
  case LDK_EDITOR_PROJECT_BUILD_STAGE_SCRIPT_CODEGEN:
    return "script-codegen.log";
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
    if (build->action_type == LDK_EDITOR_PROJECT_ACTION_CREATE)
      s_editor_project_create_trace(editor, "Build log creation failed",
          "The process will still be attempted, but its output may not be saved to a log file.");
  }

  if (build->action_type == LDK_EDITOR_PROJECT_ACTION_CREATE)
    s_editor_project_create_trace(editor, "Starting stage",
        s_editor_project_build_stage_label(build->stage));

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
  case LDK_EDITOR_PROJECT_BUILD_STAGE_SCRIPT_CODEGEN:
  {
    XFSPath directory = {0};
    char name[64];
    if (!x_fs_path(&directory, build->project.cmake_root_path.buf,
            "scripts", "game", config) ||
        !ldki_editor_schematics_codegen_unit_find(&directory,
            &build->script_source_path, name))
    {
      ldki_editor_log_error(editor, "No code generation target for the selected script.");
      return false;
    }

    XStrBuilder *arguments = x_strbuilder_create();
    if (arguments == NULL)
      return false;

    x_strbuilder_append_format(arguments,
        "--build \"%s\" --config \"%s\" --target game_script_codegen_%s",
        build->project.cmake_root_path.buf, config, name);
    LDKOSProcessDesc process_desc = {0};
    process_desc.executable = build_desc.cmake_path;
    process_desc.arguments = x_strbuilder_to_string(arguments);
    process_desc.working_directory = build->project.project_root_path.buf;
    ldk_log_info("Generating script C\n\"%s\" %s",
        process_desc.executable, process_desc.arguments);
    build->process = ldk_os_process_start(&process_desc, &process_result);
    x_strbuilder_destroy(arguments);
    break;
  }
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
    ldk_log_error("[Project Creation] Failed to start '%s'. OS error: %u.\n",
        s_editor_project_build_stage_label(build->stage), process_result.os_error);
    if (build->action_type == LDK_EDITOR_PROJECT_ACTION_CREATE)
      s_editor_project_create_error(editor, "Stage process failed to start",
          s_editor_project_build_stage_label(build->stage));
    return false;
  }

  if (build->action_type == LDK_EDITOR_PROJECT_ACTION_CREATE)
    s_editor_project_create_trace(editor, "Stage process started",
        s_editor_project_build_stage_label(build->stage));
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
  if (build->action_type == LDK_EDITOR_PROJECT_ACTION_SCRIPT_CODEGEN)
  {
    result.script_source_path = build->script_source_path;
    if (x_fs_path(&result.script_output_directory,
            build->project.cmake_root_path.buf, "scripts", "game",
            s_editor_project_build_config(build)))
      x_fs_path_normalize(&result.script_output_directory);
    else
      result.script_output_directory = (XFSPath){0};
  }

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
    if (build->action_type == LDK_EDITOR_PROJECT_ACTION_CREATE)
      s_editor_project_create_error(editor, "Stage failed",
          s_editor_project_build_stage_label(build->stage));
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

  if (build->action_type == LDK_EDITOR_PROJECT_ACTION_CREATE)
    s_editor_project_create_trace(editor, "Stage completed",
        s_editor_project_build_stage_label(build->stage));

  switch (build->stage)
  {
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CONFIGURE:
    build->stage = build->action_type == LDK_EDITOR_PROJECT_ACTION_SCRIPT_CODEGEN
        ? LDK_EDITOR_PROJECT_BUILD_STAGE_SCRIPT_CODEGEN
        : LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_BUILD;
    break;
  case LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_CONFIGURE:
    build->stage = LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_BUILD;
    break;
  case LDK_EDITOR_PROJECT_BUILD_STAGE_PACKAGE:
  case LDK_EDITOR_PROJECT_BUILD_STAGE_SCRIPT_CODEGEN:
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CLEAN:
    *completion = s_editor_project_build_report_finish(
        editor, LDK_EDITOR_JOB_STATUS_DONE);
    return true;
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_BUILD:
  case LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_BUILD:
    if (!s_editor_project_build_output_validate(build))
    {
      if (build->action_type == LDK_EDITOR_PROJECT_ACTION_CREATE)
        s_editor_project_create_error(editor, "Game build output validation failed",
            "The build process exited successfully, but the expected game module was not found.");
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

/* A normal build uses the existing generated build system. CMake itself
 * regenerates it when its input files change. */
static bool s_editor_project_configure_required(const LDKProject *project,
    const char *config, bool launcher)
{
  XFSPath workspace = project->cmake_root_path, cache_path = {0};
  if (launcher)
  {
    char path[X_FS_PATH_MAX_LENGTH];
    int n = snprintf(path, sizeof(path), "%s_launcher", workspace.buf);
    if (n < 0 || (size_t)n >= sizeof(path)) return true;
    x_fs_path_set(&workspace, path);
  }
  if (!x_fs_path(&cache_path, workspace.buf, "CMakeCache.txt")) return true;
  FILE *cache = fopen(cache_path.buf, "rb");
  if (!cache) return true;
  char abi[32];
  snprintf(abi, sizeof(abi), "%u", (unsigned int)LDK_GAME_ABI_VERSION);
  const char *platform = !strncmp(project->cmake_generator.buf, "Visual Studio ", 14)
      ? project->cmake_arch.buf : "";
  bool required = ldki_project_cmake_cache_requires_configure(cache,
      project->cmake_generator.buf, platform, config, launcher ? NULL : abi);
  fclose(cache);
  return required;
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
    ldk_log_error("[Project Creation] Cannot begin operation: invalid editor/action or another build is active.\n");
    return false;
  }

  if (action->type == LDK_EDITOR_PROJECT_ACTION_CREATE)
  {
    s_editor_project_create_trace(editor, "Creation requested",
        action->project_name.buf);
    ldk_log_info("[Project Creation] Destination: '%s'; generator: '%s'; architecture: '%s'.\n",
        action->project_root_path.buf, action->cmake_generator.buf,
        action->cmake_arch.buf);
  }

  if (action->type == LDK_EDITOR_PROJECT_ACTION_RELEASE)
  {
    config = "Release";
  }
  else if (action->type == LDK_EDITOR_PROJECT_ACTION_CREATE)
  {
    config = LDK_PROJECT_DEFAULT_CONFIG;
    ldk_log_info("[Project Creation] Editor build '%s': using project configuration '%s'.\n",
        LDK_BUILD_TYPE, config);
  }
  else
  {
    config = editor->project.loaded && editor->project.build_config.buf[0]
                 ? editor->project.build_config.buf
                 : LDK_PROJECT_DEFAULT_CONFIG;
  }
  if (!s_editor_project_build_desc_init(editor, config, &build_desc))
  {
    if (action->type == LDK_EDITOR_PROJECT_ACTION_CREATE)
      s_editor_project_create_error(editor, "Creation aborted",
          "Build descriptor initialization failed; no project files were created.");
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

    x_fs_path(&project_file_path, action->project_root_path.buf,
        action->project_name.buf);
    x_fs_path_change_extension(&project_file_path, "ldk");
    x_fs_path_normalize(&project_file_path);

    bool resume = ldki_editor_project_create_window_can_resume(&project_file_path);
    if (!resume)
    {
      s_editor_project_create_trace(editor, "Creating project structure",
          action->project_root_path.buf);
      if (!ldk_project_create(&create_desc))
      {
        s_editor_project_create_error(editor, "Project structure creation failed",
            "ldk_project_create() returned false. Check preceding [Project] diagnostics for the failing filesystem or file-generation step.");
        return false;
      }
      ldki_editor_project_create_window_mark_generated(&project_file_path);
      s_editor_project_create_trace(editor, "Project structure created",
          "Initial directories and project files were generated.");
    }
    else
    {
      s_editor_project_create_trace(editor, "Retrying existing generated project",
          project_file_path.buf);
    }

    s_editor_project_create_trace(editor, "Loading generated project descriptor",
        project_file_path.buf);
    if (!ldk_project_load(&build->project, project_file_path.buf))
    {
      s_editor_project_create_error(editor, "Project descriptor load failed",
          project_file_path.buf);
      *build = (LDKEditorProjectBuild){0};
      return false;
    }
    if (resume &&
        (strcmp(build->project.cmake_generator.buf, create_desc.cmake_generator) ||
         strcmp(build->project.cmake_arch.buf, create_desc.cmake_arch)))
    {
      s_editor_project_create_error(editor, "Cannot change generator of a partially created project",
          "Retry with the original generator, or choose a new project directory.");
      *build = (LDKEditorProjectBuild){0};
      return false;
    }

    /* The engine writes the manifest using its own compile-time default.
     * Startup verifies the editor and engine were built in the same config;
     * enforce that contract here as well, before launching CMake. */
    if (strcmp(build->project.build_config.buf, config) != 0)
    {
      ldk_log_error("[Project Creation] Configuration mismatch: editor requested '%s', generated project uses '%s'. Rebuild engine and editor together.\n",
          config, build->project.build_config.buf);
      s_editor_project_create_error(editor, "Project configuration mismatch",
          "The generated project does not match the running editor build.");
      *build = (LDKEditorProjectBuild){0};
      return false;
    }
    s_editor_project_create_trace(editor, "Project descriptor loaded",
        "Project metadata and derived paths are valid.");
    ldk_log_info("[Project Creation] Generated project configuration: '%s'.\n",
        build->project.build_config.buf);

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
      build->stage = s_editor_project_configure_required(&build->project, config, true)
          ? LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_CONFIGURE
          : LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_BUILD;
    }
    else if (action->type == LDK_EDITOR_PROJECT_ACTION_CLEAN)
    {
      build->stage = LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CLEAN;
    }
    else if (action->type == LDK_EDITOR_PROJECT_ACTION_SCRIPT_CODEGEN)
    {
      build->script_source_path = action->script_source_path;
      build->stage = action->script_codegen_configure ||
              s_editor_project_configure_required(&build->project, config, false)
          ? LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CONFIGURE
          : LDK_EDITOR_PROJECT_BUILD_STAGE_SCRIPT_CODEGEN;
    }
    else
    {
      build->stage = s_editor_project_configure_required(&build->project, config, false)
          ? LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CONFIGURE
          : LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_BUILD;
    }
  }

  if (action->type != LDK_EDITOR_PROJECT_ACTION_CLEAN &&
      action->type != LDK_EDITOR_PROJECT_ACTION_SCRIPT_CODEGEN)
  {
    if (action->type == LDK_EDITOR_PROJECT_ACTION_CREATE)
      s_editor_project_create_trace(editor, "Writing runtime configuration",
          build->project.runtime_ini_path.buf);
    if (!ldk_project_write_runtime_ini(&build->project))
    {
      if (action->type == LDK_EDITOR_PROJECT_ACTION_CREATE)
        s_editor_project_create_error(editor, "Runtime configuration failed",
            "Could not write runtree/game.ini.");
      ldk_project_unload(&build->project);
      *build = (LDKEditorProjectBuild){0};
      return false;
    }
    if (action->type == LDK_EDITOR_PROJECT_ACTION_CREATE)
      s_editor_project_create_trace(editor, "Runtime configuration written",
          "runtree/game.ini created successfully.");
  }

  if (action->type == LDK_EDITOR_PROJECT_ACTION_CLEAN)
  {
    ldki_editor_project_game_module_watch_close();
  }

  build->active = true;
  if (action->type != LDK_EDITOR_PROJECT_ACTION_SCRIPT_CODEGEN)
    editor->jobs_popup_open_requested = true;
  if (action->type == LDK_EDITOR_PROJECT_ACTION_CREATE)
  {
    if (!ldki_editor_window_show(LDK_EDITOR_WINDOW_CONSOLE))
      ldki_editor_log_warning(editor, "Could not focus the editor console.");
    s_editor_project_create_trace(editor, "Starting initial CMake configure",
        build->project.project_root_path.buf);
  }
  if (!s_editor_project_build_stage_start(editor))
  {
    if (action->type == LDK_EDITOR_PROJECT_ACTION_CREATE)
      s_editor_project_create_error(editor, "Initial CMake configure could not start",
          "See the build-tool validation and process-start diagnostics above.");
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
      editor->pending_project_action.type == LDK_EDITOR_PROJECT_ACTION_RELEASE ||
      editor->pending_project_action.type == LDK_EDITOR_PROJECT_ACTION_SCRIPT_CODEGEN)
  {
    editor->pending_project_action = (LDKEditorProjectAction){0};
    return true;
  }

  return false;
}
