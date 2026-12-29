#include <ldk_common.h>
#include <ldk.h>
#include <ldk_game.h>
#include <ldk_project.h>
#include <module/ldk_scene_manager.h>
#include <module/ldk_asset_source.h>

#ifdef LDK_EDITOR
#include <ldk_os.h>
#include "ldk_project_cmake_cache.h"
#include <stdx/stdx_filesystem.h>
#include <stdx/stdx_ini.h>
#include <stdx/stdx_strbuilder.h>
#include <stdx/stdx_string.h>

#include <ctype.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>

static LDKProjectDiagnosticFn s_project_diagnostic_handler;
static void *s_project_diagnostic_user;

void ldk_project_diagnostic_handler_set(
    LDKProjectDiagnosticFn handler, void *user)
{
  s_project_diagnostic_handler = handler;
  s_project_diagnostic_user = user;
}

static void s_project_load_error(const char *format, ...)
{
  char message[512];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  ldk_log_error("[Project] %s\n", message);
  if (s_project_diagnostic_handler)
  {
    s_project_diagnostic_handler(message, s_project_diagnostic_user);
  }
}

#ifndef LDK_PROJECT_DEFAULT_CMAKE_GENERATOR
#define LDK_PROJECT_DEFAULT_CMAKE_GENERATOR "Visual Studio 18 2026"
#endif

static bool s_string_is_empty(const char *str)
{
  return str == NULL || str[0] == 0;
}

static bool s_file_write_text(const XFSPath *path, const char *text)
{
  FILE *file;
  size_t len;

  if (path == NULL || text == NULL)
  {
    return false;
  }

  file = fopen(x_fs_path_cstr(path), "wb");
  if (file == NULL)
  {
    return false;
  }

  len = strlen(text);
  if (fwrite(text, 1, len, file) != len)
  {
    fclose(file);
    return false;
  }

  fclose(file);
  return true;
}

static bool s_builder_write_text(
    const XFSPath *path, const XStrBuilder *builder)
{
  if (builder == NULL)
  {
    return false;
  }

  return s_file_write_text(path, x_strbuilder_to_string(builder));
}

static void s_project_resolve_path(
    XFSPath *out_path, const XFSPath *base_path, const char *value)
{
  X_ASSERT(out_path != NULL);
  X_ASSERT(base_path != NULL);

  if (s_string_is_empty(value))
  {
    x_fs_path_set(out_path, "");
    return;
  }

  if (x_fs_path_is_absolute_cstr(value))
  {
    x_fs_path_set(out_path, value);
  }
  else
  {
    x_fs_path(out_path, x_fs_path_cstr(base_path), value);
  }

  x_fs_path_normalize(out_path);
}

static const char *s_project_build_config(const char *config)
{
  return s_string_is_empty(config) ? LDK_PROJECT_DEFAULT_CONFIG : config;
}

static void s_project_game_dll_path_set(
    LDKProject *project, const char *config)
{
  XFSPath game_dll_path;
  XFSPath legacy_game_dll_path;
  const char *build_config;

  X_ASSERT(project != NULL);

  build_config = s_project_build_config(config);

  x_fs_path(&game_dll_path, x_fs_path_cstr(&project->cache_path), build_config,
      "game.dll");
  x_fs_path_normalize(&game_dll_path);

  x_fs_path(&legacy_game_dll_path, x_fs_path_cstr(&project->cache_path),
      build_config, "game.dll");
  x_fs_path_normalize(&legacy_game_dll_path);

  if (x_fs_path_is_file(&game_dll_path) ||
      !x_fs_path_is_file(&legacy_game_dll_path))
  {
    project->game_dll_path = game_dll_path;
  }
  else
  {
    project->game_dll_path = legacy_game_dll_path;
  }
}

static void s_project_set_derived_paths(
    LDKProject *project, const char *config)
{
  X_ASSERT(project != NULL);

  x_fs_path(&project->source_root_path,
      x_fs_path_cstr(&project->project_root_path), "src");
  x_fs_path_normalize(&project->source_root_path);

  x_fs_path(&project->assets_path, x_fs_path_cstr(&project->run_root_path),
      "assets");
  x_fs_path_normalize(&project->assets_path);

  x_fs_path(&project->cache_path, x_fs_path_cstr(&project->project_root_path),
      ".ldk");
  x_fs_path_normalize(&project->cache_path);

  x_fs_path(&project->runtime_ini_path,
      x_fs_path_cstr(&project->run_root_path), "game.ini");
  x_fs_path_normalize(&project->runtime_ini_path);

  x_fs_path(&project->game_cmake_path,
      x_fs_path_cstr(&project->project_root_path), "ldk_game.cmake");
  x_fs_path_normalize(&project->game_cmake_path);

  s_project_game_dll_path_set(project, config);
}

static bool s_line_is_private_section(const char *line, bool *out_is_section)
{
  const char *p;

  X_ASSERT(out_is_section != NULL);

  *out_is_section = false;

  if (line == NULL)
  {
    return false;
  }

  p = line;
  if (strncmp(p, "\xef\xbb\xbf", 3) == 0)
  {
    p += 3;
  }
  while (*p && isspace((unsigned char)*p))
  {
    p++;
  }

  if (*p != '[')
  {
    return false;
  }

  p++;
  *out_is_section = true;

  while (*p && isspace((unsigned char)*p))
  {
    p++;
  }

  return *p == '.';
}

static bool s_line_is_section_named(const char *line, const char *name)
{
  const char *p;
  const char *end;
  size_t name_length;

  if (!line || !name)
  {
    return false;
  }

  p = line;
  if (strncmp(p, "\xef\xbb\xbf", 3) == 0)
  {
    p += 3;
  }
  while (*p && isspace((unsigned char)*p))
  {
    ++p;
  }
  if (*p != '[')
  {
    return false;
  }

  end = strchr(p + 1, ']');
  if (!end)
  {
    return false;
  }

  ++p;
  while (p < end && isspace((unsigned char)*p))
  {
    ++p;
  }
  while (end > p && isspace((unsigned char)end[-1]))
  {
    --end;
  }

  name_length = strlen(name);
  return (size_t)(end - p) == name_length &&
         memcmp(p, name, name_length) == 0;
}

static bool s_copy_runtime_sections(FILE *in_file, FILE *out_file)
{
  char line[4096];
  bool skip_section = false;
  bool wrote_any_line = false;

  if (!in_file || !out_file)
  {
    return false;
  }

  while (fgets(line, sizeof(line), in_file))
  {
    bool is_section;
    bool private_section = s_line_is_private_section(line, &is_section);

    if (is_section)
    {
      skip_section = private_section ||
                     s_line_is_section_named(line, "packages") ||
                     s_line_is_section_named(line, "groupings");
    }

    if (!skip_section)
    {
      if (fputs(line, out_file) == EOF)
      {
        return false;
      }
      wrote_any_line = true;
    }
  }

  return wrote_any_line;
}

static bool s_project_create_directory(const char *label, const XFSPath *path)
{
  ldk_log_info("[Project] Creating directory (%s): '%s'.\n", label,
      x_fs_path_cstr(path));
  if (!x_fs_directory_create_recursive(x_fs_path_cstr(path)))
  {
    ldk_log_error("[Project] Failed to create directory (%s): '%s'.\n",
        label, x_fs_path_cstr(path));
    return false;
  }
  ldk_log_info("[Project] Directory ready (%s): '%s'.\n", label,
      x_fs_path_cstr(path));
  return true;
}

static bool s_project_create_required_dirs(const LDKProject *project)
{
  ldk_log_info("[Project] Creating required project directories.\n");
  if (!s_project_create_directory("project root", &project->project_root_path) ||
      !s_project_create_directory("editor cache", &project->cache_path) ||
      !s_project_create_directory("CMake workspace", &project->cmake_root_path) ||
      !s_project_create_directory("source", &project->source_root_path) ||
      !s_project_create_directory("runtime", &project->run_root_path) ||
      !s_project_create_directory("assets", &project->assets_path))
  {
    ldk_log_error("[Project] Project directory creation aborted.\n");
    return false;
  }
  ldk_log_info("[Project] All required project directories created.\n");
  return true;
}

static void s_project_append_project_file_text(
    XStrBuilder *builder, const LDKProject *project)
{
  bool has_arch = !s_string_is_empty(project->cmake_arch.buf);

  x_strbuilder_append_format(builder,
      "[.project]\n"
      "project_name = \"%s\"\n"
      "project_game_root = \".\"\n"
      "project_cmake_root = \"workspace\"\n"
      "project_run_root = \"runtree\"\n"
      "project_cmake_generator = \"%s\"\n"
      "project_cmake_arch = \"%s\"\n"
      "project_build_config = \"%s\"\n"
      "\n"
      "[.editor]\n"
      "play_current_scene = false\n"
      "build_on_play = false\n"
      "screenshot_location = \"%s\"\n"
      "\n"
      "[.flags]\n"
      "tag_0 = \"tag_0\"\n"
      "tag_1 = \"tag_1\"\n"
      "tag_2 = \"tag_2\"\n"
      "tag_3 = \"tag_3\"\n"
      "tag_4 = \"tag_4\"\n"
      "tag_5 = \"tag_5\"\n"
      "tag_6 = \"tag_6\"\n"
      "tag_7 = \"tag_7\"\n"
      "tag_8 = \"tag_8\"\n"
      "tag_9 = \"tag_9\"\n"
      "tag_10 = \"tag_10\"\n"
      "tag_11 = \"tag_11\"\n"
      "tag_12 = \"tag_12\"\n"
      "tag_13 = \"tag_13\"\n"
      "tag_14 = \"tag_14\"\n"
      "tag_15 = \"tag_15\"\n"
      "\n"
      "[.layers]\n"
      "layer_0 = \"Default\"\n"
      "layer_1 = \"layer_1\"\n"
      "layer_2 = \"layer_2\"\n"
      "layer_3 = \"layer_3\"\n"
      "layer_4 = \"layer_4\"\n"
      "layer_5 = \"layer_5\"\n"
      "layer_6 = \"layer_6\"\n"
      "layer_7 = \"layer_7\"\n"
      "layer_8 = \"layer_8\"\n"
      "layer_9 = \"layer_9\"\n"
      "layer_10 = \"layer_10\"\n"
      "layer_11 = \"layer_11\"\n"
      "layer_12 = \"layer_12\"\n"
      "layer_13 = \"layer_13\"\n"
      "layer_14 = \"layer_14\"\n"
      "layer_15 = \"layer_15\"\n"
      "\n"
      "[general]\n"
      "asset_root = \"assets\"\n"
      "log_file = \"ldk.log\"\n"
      "\n"
      "[ui]\n"
      "font = \"assets/InterDisplay-Regular.ttf\"\n"
      "font_size = 18\n"
      "\n"
      "[graphics]\n"
      "resolution_width = 1280\n"
      "resolution_height = 720\n"
      "vsync = true\n"
      "presentation_filter = \"linear\"\n"
      "presentation_mode = \"pillarbox\"\n"
      "shadow_map_resolution = 2048\n"
      "shadow_distance = 60.0\n"
      "\n"
      "[display]\n"
      "title = \"%s\"\n"
      "icon_path = \"%s\"\n"
      "width = 1280\n"
      "height = 720\n"
      "fullscreen = false\n",
      project->name.buf, project->cmake_generator.buf,
      has_arch ? project->cmake_arch.buf : "", project->build_config.buf,
      project->screenshot_location.buf, project->game_name.buf, project->icon_path.buf);
}

static void s_project_append_game_cmake_text(XStrBuilder *builder)
{
x_strbuilder_append(builder,
    "# Add system headers here; compile their .c files too when not header-only.\n"
    "list(APPEND LDK_GAME_SOURCES\n"
    "  \"${CMAKE_CURRENT_LIST_DIR}/src/game.c\"\n"
    ")\n\n"
    "list(APPEND LDK_GAME_INCLUDE_DIRS\n"
    "  \"${CMAKE_CURRENT_LIST_DIR}/src\"\n"
    ")\n\n"
    "list(APPEND LDK_GAME_DEFINITIONS\n"
    "  \"LDK_GAME\"\n"
    ")\n\n"
    "list(APPEND LDK_GAME_LIBRARIES\n"
    "  \"\"\n"
    ")\n\n"
    "# Where to look for game components\n"
    "list(APPEND LDK_GAME_COMPONENT_DIRS\n"
    "  \"${OPTION_GAME_DIR}/src/component\"\n"
    ")\n\n"
    "# Where to look for annotated system declarations\n"
    "list(APPEND LDK_GAME_SYSTEM_DIRS\n"
    "  \"${OPTION_GAME_DIR}/src/system\"\n"
    ")\n\n");
}

static void s_project_append_game_c_text(XStrBuilder *builder)
{
x_strbuilder_append(builder,
    "#include <ldk_common.h>\n"
    "\n"
    "#if defined(LDK_SHAREDLIB)\n"
    "#define X_IMPL_MATH\n"
    "#define X_IMPL_ARRAY\n"
    "#define X_IMPL_STRING\n"
    "#define X_IMPL_FILESYSTEM\n"
    "#define X_IMPL_LOG\n"
    "#define X_IMPL_HASHTABLE\n"
    "#define X_IMPL_HPOOL\n"
    "#define X_IMPL_MATH\n"
    "#define X_IMPL_FILESYSTEM\n"
    "#endif // LDK_SHAREDLIB\n"
    "\n"
    "#include <ldk_game.h>\n"
    "#include <generated_component_metadata_includes.h>\n"
    "\n"
    "bool game_initialize(LDKGame *game)\n"
    "{\n"
    "  (void)game;\n"
    "  return game_register_systems();\n"
    "}\n"
    "\n"
    "bool game_start(LDKGame *game)\n"
    "{\n"
    "  (void)game;\n"
    "  return true;\n"
    "}\n"
    "\n"
    "void game_update(LDKGame *game, float delta_time)\n"
    "{\n"
    "  (void)game;\n"
    "  (void)delta_time;\n"
    "}\n"
    "\n"
    "void game_stop(LDKGame *game)\n"
    "{\n"
    "  (void)game;\n"
    "}\n"
    "\n"
    "void game_terminate(LDKGame *game)\n"
    "{\n"
    "  (void)game;\n"
    "}\n");
}

static bool s_project_start_scene_reference(const LDKProject *project,
    char reference[LDK_ASSET_REFERENCE_LENGTH + 1u])
{
  LDKAssetSource source = {0};
  /* The new manifest does not exist yet. Build its registry entry in
   * isolation, then write it together with the scene catalog below. */
  source.registry_manifest_path = project->project_file_path;
  bool ok = ldk_asset_source_reference_for_path(
      &source, LDK_PROJECT_START_SCENE_PATH, reference);
  ldk_asset_source_registry_clear(&source);
  return ok;
}

static bool s_project_create_files(
    const LDKProject *project, const XFSPath *game_c_path)
{
  XStrBuilder *project_text;
  XStrBuilder *game_cmake_text;
  XStrBuilder *game_c_text;
  XFSPath scene_path = {0};
  char scene_reference[LDK_ASSET_REFERENCE_LENGTH + 1u] = {0};
  char scene_text[1024];
  bool result;

  if (!x_fs_path(&scene_path, project->run_root_path.buf,
          LDK_PROJECT_START_SCENE_PATH) || x_fs_path_exists(&scene_path))
  {
    ldk_log_error("[Project] Invalid or occupied initial scene path '%s'.\n",
        scene_path.buf);
    return false;
  }
  if (!s_project_start_scene_reference(project, scene_reference))
  {
    ldk_log_error("[Project] Failed to generate a GUID for the initial scene.\n");
    return false;
  }

  /* TML matches the scene serializer. Components are initialized by their
   * normal ECS attach handlers; only override the camera role and position. */
  int scene_size = snprintf(scene_text, sizeof(scene_text),
      "scene:\n"
      "  version: %u\n"
      "  entities:\n"
      "    - entity: 0\n"
      "      parent: -1\n"
      "      name: \"Main Camera\"\n"
      "      components:\n"
      "        - type: %u # LDKTransform\n"
      "          fields:\n"
      "            local_position: 0.0, 0.0, 5.0\n"
      "        - type: %u # LDKCamera\n"
      "          fields:\n"
      "            role: %u\n",
      (unsigned int)LDK_SCENE_TML_VERSION,
      (unsigned int)LDK_COMPONENT_TYPE_TRANSFORM,
      (unsigned int)LDK_COMPONENT_TYPE_CAMERA,
      (unsigned int)LDK_CAMERA_ROLE_MAIN);
  if (scene_size < 0 || (size_t)scene_size >= sizeof(scene_text))
    return false;

  project_text = x_strbuilder_create();
  game_cmake_text = x_strbuilder_create();
  game_c_text = x_strbuilder_create();

  if (project_text == NULL || game_cmake_text == NULL || game_c_text == NULL)
  {
    ldk_log_error("[Project] Failed to allocate text builders for initial project files.\n");
    x_strbuilder_destroy(project_text);
    x_strbuilder_destroy(game_cmake_text);
    x_strbuilder_destroy(game_c_text);
    return false;
  }

  s_project_append_project_file_text(project_text, project);
  x_strbuilder_append_format(project_text,
      "\n[assets]\n%s = \"%s\"\n"
      "\n[scenes]\ncount = 1\n0.path = \"%s\"\n0.name = \"Start\"\n",
      scene_reference + 5, LDK_PROJECT_START_SCENE_PATH, scene_reference);
  s_project_append_game_cmake_text(game_cmake_text);
  s_project_append_game_c_text(game_c_text);

  ldk_log_info("[Project] Writing initial scene: '%s'.\n", scene_path.buf);
  result = s_file_write_text(&scene_path, scene_text);
  if (!result)
    ldk_log_error("[Project] Failed to write initial scene: '%s'.\n", scene_path.buf);
  if (result)
  {
    ldk_log_info("[Project] Writing project descriptor and scene catalog: '%s'.\n",
        project->project_file_path.buf);
    result = s_builder_write_text(&project->project_file_path, project_text);
    if (!result)
      ldk_log_error("[Project] Failed to write project descriptor: '%s'.\n",
          project->project_file_path.buf);
  }

  if (result)
  {
    ldk_log_info("[Project] Writing game CMake configuration: '%s'.\n",
        project->game_cmake_path.buf);
    result = s_builder_write_text(&project->game_cmake_path, game_cmake_text);
    if (!result)
      ldk_log_error("[Project] Failed to write game CMake configuration: '%s'.\n",
          project->game_cmake_path.buf);
  }

  if (result && !x_fs_path_is_file(game_c_path))
  {
    ldk_log_info("[Project] Writing initial game source: '%s'.\n",
        game_c_path->buf);
    result = s_builder_write_text(game_c_path, game_c_text);
    if (!result)
      ldk_log_error("[Project] Failed to write initial game source: '%s'.\n",
          game_c_path->buf);
  }

  x_strbuilder_destroy(project_text);
  x_strbuilder_destroy(game_cmake_text);
  x_strbuilder_destroy(game_c_text);
  return result;
}

static bool s_project_generator_supports_platform(const char *generator)
{
  return generator != NULL && strncmp(generator, "Visual Studio ", 14) == 0;
}

/* Use CMake itself to reset only its cache/metadata, and only when the
 * requested generator or platform actually conflicts with the cache.
 * Both editor and synchronous project builds use the same policy. */
static void s_project_configure_arguments(XStrBuilder *arguments,
    const LDKProject *project, const LDKProjectBuildDesc *desc,
    const XFSPath *workspace)
{
  XFSPath cache_path = {0};
  bool fresh = false;
  const char *platform = s_project_generator_supports_platform(
      project->cmake_generator.buf) ? project->cmake_arch.buf : "";
  if (x_fs_path(&cache_path, workspace->buf, "CMakeCache.txt"))
  {
    FILE *cache = fopen(cache_path.buf, "rb");
    if (cache)
    {
      fresh = ldki_project_cmake_cache_mismatch(cache,
          project->cmake_generator.buf, platform);
      fclose(cache);
    }
  }
  if (fresh)
    ldk_log_info("[Project] CMake generator/platform changed. "
        "Reconfiguring '%s' with --fresh (%s, platform: %s).\n",
        workspace->buf, project->cmake_generator.buf,
        platform[0] ? platform : "<default>");
  x_strbuilder_append_format(arguments, "%s-S \"%s\" -B \"%s\"",
      fresh ? "--fresh " : "", desc->ldk_root_path, workspace->buf);
  if (!s_string_is_empty(project->cmake_generator.buf))
    x_strbuilder_append_format(arguments, " -G \"%s\"",
        project->cmake_generator.buf);
  if (platform[0])
    x_strbuilder_append_format(arguments, " -A \"%s\"", platform);
}

static bool s_project_process_succeeded(LDKOSProcessResult result)
{
  return result.started && result.completed && result.exit_code == 0;
}

static LDKOSProcess *s_project_process_start(const LDKProject *project,
    const LDKProjectBuildDesc *desc, XStrBuilder *arguments,
    const char *reason, LDKOSProcessResult *out_result)
{
  LDKOSProcessDesc process_desc = {0};
  LDKOSProcess *process;

  if (project == NULL || desc == NULL || arguments == NULL)
  {
    x_strbuilder_destroy(arguments);
    return NULL;
  }

  process_desc.executable = desc->cmake_path;
  process_desc.arguments = x_strbuilder_to_string(arguments);
  process_desc.working_directory = x_fs_path_cstr(&project->project_root_path);
  process_desc.new_console = desc->new_console;

  ldk_log_info("%s\n\"%s\" %s", reason, process_desc.executable,
      process_desc.arguments);
  process = ldk_os_process_start(&process_desc, out_result);
  x_strbuilder_destroy(arguments);
  return process;
}

bool ldk_project_create(const LDKProjectCreateDesc *desc)
{
  LDKProject project = {0};
  LDKProject loaded_project = {0};
  XFSPath game_c_path;
  const char *project_name;
  const char *cmake_generator;
  bool result;

  if (desc == NULL || s_string_is_empty(desc->project_root_path))
  {
    ldk_log_error("[Project] Creation rejected: descriptor or project root path is invalid.\n");
    return false;
  }

  project_name =
      s_string_is_empty(desc->project_name) ? "Game" : desc->project_name;
  cmake_generator = s_string_is_empty(desc->cmake_generator)
                        ? LDK_PROJECT_DEFAULT_CMAKE_GENERATOR
                        : desc->cmake_generator;

  x_smallstr_from_cstr(&project.name, project_name);
  x_smallstr_from_cstr(&project.game_name, project_name);
  x_smallstr_from_cstr(&project.build_config, LDK_PROJECT_DEFAULT_CONFIG);
  x_smallstr_from_cstr(&project.cmake_generator, cmake_generator);
  x_smallstr_from_cstr(&project.cmake_arch,
      s_string_is_empty(desc->cmake_arch) ? "" : desc->cmake_arch);
  x_fs_path_set(&project.icon_path, "assets/ldk.ico");
  x_fs_path_set(&project.screenshot_location, LDK_PROJECT_DEFAULT_SCREENSHOT_LOCATION);

  x_fs_path_set(&project.project_root_path, desc->project_root_path);
  x_fs_path_normalize(&project.project_root_path);
  ldk_log_info("[Project] Begin creation. Name: '%s'; root: '%s'; generator: '%s'; architecture: '%s'; build configuration: '%s'.\n",
      project.name.buf, project.project_root_path.buf,
      project.cmake_generator.buf, project.cmake_arch.buf,
      project.build_config.buf);

  x_fs_path(&project.project_file_path,
      x_fs_path_cstr(&project.project_root_path), project_name);
  x_fs_path_change_extension(&project.project_file_path, "ldk");
  x_fs_path_normalize(&project.project_file_path);

  if (x_fs_path_exists(&project.project_file_path))
  {
    ldk_log_error("[Project] Creation rejected: project descriptor already exists: '%s'.\n",
        project.project_file_path.buf);
    return false;
  }

  x_fs_path(&project.cmake_root_path,
      x_fs_path_cstr(&project.project_root_path), "workspace");
  x_fs_path_normalize(&project.cmake_root_path);

  x_fs_path(&project.run_root_path, x_fs_path_cstr(&project.project_root_path),
      "runtree");
  x_fs_path_normalize(&project.run_root_path);

  s_project_set_derived_paths(&project, project.build_config.buf);

  if (x_fs_path_exists(&project.game_cmake_path))
  {
    ldk_log_error("[Project] Creation rejected: game CMake file already exists: '%s'.\n",
        project.game_cmake_path.buf);
    return false;
  }

  if (!s_project_create_required_dirs(&project))
  {
    ldk_log_error("[Project] Creation failed during directory setup.\n");
    return false;
  }

  x_fs_path(&game_c_path, x_fs_path_cstr(&project.source_root_path), "game.c");
  x_fs_path_normalize(&game_c_path);

  if (!s_project_create_files(&project, &game_c_path))
  {
    ldk_log_error("[Project] Creation failed while writing initial project files.\n");
    return false;
  }

  ldk_log_info("[Project] Loading newly generated descriptor: '%s'.\n",
      project.project_file_path.buf);
  if (!ldk_project_load(
          &loaded_project, x_fs_path_cstr(&project.project_file_path)))
  {
    ldk_log_error("[Project] Creation failed while validating the generated project descriptor.\n");
    return false;
  }

  ldk_log_info("[Project] Writing initial runtime configuration: '%s'.\n",
      loaded_project.runtime_ini_path.buf);
  result = ldk_project_write_runtime_ini(&loaded_project);
  ldk_project_unload(&loaded_project);
  if (!result)
  {
    ldk_log_error("[Project] Creation failed while writing runtime configuration.\n");
    return false;
  }
  ldk_log_info("[Project] Initial project files and runtime configuration created successfully.\n");
  return true;
}

bool ldk_project_load(LDKProject *project, const char *project_file_path)
{
  XIni ini = {0};
  XIniError ini_error = {0};
  XFSPath manifest_root;
  const char *project_name;
  const char *project_game_root;
  const char *cmake_root;
  const char *run_root;
  const char *cmake_generator;
  const char *cmake_arch;
  const char *build_config;
  const char *game_name;
  const char *icon_path;

  if (project == NULL || s_string_is_empty(project_file_path))
  {
    s_project_load_error("Cannot load project: %s. Path: '%s'.",
        project == NULL ? "output project is NULL" : "empty project path",
        project_file_path ? project_file_path : "<null>");
    return false;
  }

  memset(project, 0, sizeof(*project));

  x_fs_path_set(&project->project_file_path, project_file_path);
  x_fs_path_normalize(&project->project_file_path);

  if (!x_fs_path_is_file(&project->project_file_path))
  {
    s_project_load_error("Project file does not exist or is not a file: '%s'.",
        project->project_file_path.buf);
    return false;
  }

  x_fs_path_dirname(&project->project_file_path, &manifest_root);
  x_fs_path_normalize(&manifest_root);

  if (!x_ini_load_file(
          x_fs_path_cstr(&project->project_file_path), &ini, &ini_error))
  {
    s_project_load_error("Could not parse project INI '%s' at %d:%d "
        "(error %d): %s.", project->project_file_path.buf,
        ini_error.line, ini_error.column, (int)ini_error.code,
        ini_error.message ? ini_error.message : "unknown INI error");
    x_ini_free(&ini);
    return false;
  }

  project_name = x_ini_get(&ini, ".project", "project_name", "Game");
  project_game_root =
      x_ini_get(&ini, ".project", "project_game_root", NULL);
  if (s_string_is_empty(project_game_root))
  {
    project_game_root =
        x_ini_get(&ini, ".project", "project_source_root_path", ".");
  }

  if (x_fs_path_is_absolute_cstr(project_game_root))
  {
    s_project_load_error("Invalid project_game_root '%s' in '%s': "
        "path must be relative.", project_game_root,
        project->project_file_path.buf);
    x_ini_free(&ini);
    memset(project, 0, sizeof(*project));
    return false;
  }

  cmake_root =
      x_ini_get(&ini, ".project", "project_cmake_root", "workspace");
  run_root = x_ini_get(&ini, ".project", "project_run_root", "runtree");
  cmake_generator = x_ini_get(&ini, ".project", "project_cmake_generator", "");
  cmake_arch = x_ini_get(&ini, ".project", "project_cmake_arch", "");
  build_config = x_ini_get(&ini, ".project", "project_build_config",
      LDK_PROJECT_DEFAULT_CONFIG);
  game_name = x_ini_get(&ini, "display", "title", project_name);
  icon_path = x_ini_get(&ini, "display", "icon_path", "assets/ldk.ico");
  if (s_string_is_empty(build_config))
  {
    build_config = LDK_PROJECT_DEFAULT_CONFIG;
  }
  if (s_string_is_empty(game_name))
  {
    game_name = project_name;
  }
  if (s_string_is_empty(icon_path))
  {
    icon_path = "assets/ldk.ico";
  }

  project->play_current_scene =
      x_ini_get_bool(&ini, ".editor", "play_current_scene", false);
  project->build_on_play =
      x_ini_get_bool(&ini, ".editor", "build_on_play", false);

  const char *screenshot_location = x_ini_get(&ini, ".editor",
      "screenshot_location", LDK_PROJECT_DEFAULT_SCREENSHOT_LOCATION);
  if (s_string_is_empty(screenshot_location) ||
      !x_fs_path_set(&project->screenshot_location, screenshot_location))
    x_fs_path_set(&project->screenshot_location, LDK_PROJECT_DEFAULT_SCREENSHOT_LOCATION);

  project->project_resolution_width =
      x_ini_get_i32(&ini, "graphics", "resolution_width", 1024);
  project->project_resolution_height =
      x_ini_get_i32(&ini, "graphics", "resolution_height", 760);
  project->vsync = x_ini_get_bool(&ini, "graphics", "vsync", true);
  project->presentation_filter =
      strcmp(x_ini_get(&ini, "graphics", "presentation_filter", "linear"),
          "nearest") == 0 ? LDK_PRESENTATION_FILTER_NEAREST
                          : LDK_PRESENTATION_FILTER_LINEAR;
  project->presentation_mode =
      strcmp(x_ini_get(&ini, "graphics", "presentation_mode", "pillarbox"),
          "expand") == 0 ? LDK_PRESENTATION_MODE_EXPAND
                         : LDK_PRESENTATION_MODE_PILLARBOX;
  project->shadow_map_resolution =
      (u32)x_ini_get_i32(&ini, "graphics", "shadow_map_resolution", 2048);
  project->shadow_distance =
      x_ini_get_f32(&ini, "graphics", "shadow_distance", 60.0f);

  x_smallstr_from_cstr(&project->name, project_name);
  x_smallstr_from_cstr(&project->game_name, game_name);
  x_smallstr_from_cstr(&project->build_config, build_config);
  x_smallstr_from_cstr(&project->cmake_generator, cmake_generator);
  x_smallstr_from_cstr(&project->cmake_arch, cmake_arch);
  x_fs_path_set(&project->icon_path, icon_path);

  s_project_resolve_path(
      &project->project_root_path, &manifest_root, project_game_root);
  s_project_resolve_path(
      &project->cmake_root_path, &project->project_root_path, cmake_root);
  s_project_resolve_path(
      &project->run_root_path, &project->project_root_path, run_root);
  /* Existing externally configured workspaces are the default for legacy manifests. */
  if (s_string_is_empty(project->cmake_generator.buf))
  {
    XFSPath cache_path = {0};
    char generator[256], platform[256];
    FILE *cache = x_fs_path(&cache_path, project->cmake_root_path.buf, "CMakeCache.txt")
        ? fopen(cache_path.buf, "rb") : NULL;
    if (ldki_project_cmake_cache_get(cache, "CMAKE_GENERATOR", generator, sizeof(generator)) && generator[0])
    {
      x_smallstr_from_cstr(&project->cmake_generator, generator);
      if (s_string_is_empty(project->cmake_arch.buf) &&
          ldki_project_cmake_cache_get(cache, "CMAKE_GENERATOR_PLATFORM", platform, sizeof(platform)))
        x_smallstr_from_cstr(&project->cmake_arch, platform);
    }
    else
      x_smallstr_from_cstr(&project->cmake_generator, LDK_PROJECT_DEFAULT_CMAKE_GENERATOR);
    if (cache) fclose(cache);
  }
  s_project_set_derived_paths(project, project->build_config.buf);

  x_ini_free(&ini);

  if (!x_fs_path_is_file(&project->game_cmake_path))
  {
    s_project_load_error("Missing game CMakeLists.txt at '%s' "
        "while loading '%s'. Check project_game_root.",
        project->game_cmake_path.buf, project->project_file_path.buf);
    memset(project, 0, sizeof(*project));
    return false;
  }

  project->loaded = true;
  return true;
}

void ldk_project_unload(LDKProject *project)
{
  if (project == NULL)
  {
    return;
  }

  memset(project, 0, sizeof(*project));
}

bool ldk_project_save(LDKProject *project)
{
  XIni ini = {0};
  XIniError error = {0};
  bool ok;

  if (project == NULL || !project->loaded ||
      s_string_is_empty(project->game_name.buf) ||
      s_string_is_empty(project->build_config.buf) ||
      s_string_is_empty(project->cmake_generator.buf) ||
      project->project_resolution_width <= 0 ||
      project->project_resolution_height <= 0 ||
      (project->presentation_filter != LDK_PRESENTATION_FILTER_LINEAR &&
          project->presentation_filter != LDK_PRESENTATION_FILTER_NEAREST) ||
      (project->presentation_mode != LDK_PRESENTATION_MODE_PILLARBOX &&
          project->presentation_mode != LDK_PRESENTATION_MODE_EXPAND))
  {
    return false;
  }

  if (!x_ini_load_file(project->project_file_path.buf, &ini, &error))
  {
    return false;
  }

  /* Automatic requirements replace the legacy project grouping catalog. */
  (void)x_ini_remove_section(&ini, "groupings");

  ok = x_ini_set(&ini, ".project", "project_cmake_generator",
           project->cmake_generator.buf) &&
       x_ini_set(&ini, ".project", "project_cmake_arch",
           project->cmake_arch.buf) &&
       x_ini_set(&ini, ".project", "project_build_config",
           project->build_config.buf) &&
       x_ini_set(&ini, ".editor", "screenshot_location",
           project->screenshot_location.buf[0] ? project->screenshot_location.buf :
               LDK_PROJECT_DEFAULT_SCREENSHOT_LOCATION) &&
       x_ini_set_i32(&ini, "graphics", "resolution_width",
           project->project_resolution_width) &&
       x_ini_set_i32(&ini, "graphics", "resolution_height",
           project->project_resolution_height) &&
       x_ini_set_bool(&ini, "graphics", "vsync", project->vsync) &&
       x_ini_set(&ini, "graphics", "presentation_filter",
           project->presentation_filter == LDK_PRESENTATION_FILTER_NEAREST
               ? "nearest" : "linear") &&
       x_ini_set(&ini, "graphics", "presentation_mode",
           project->presentation_mode == LDK_PRESENTATION_MODE_EXPAND
               ? "expand" : "pillarbox") &&
       x_ini_set(&ini, "display", "title", project->game_name.buf) &&
       x_ini_set(&ini, "display", "icon_path", project->icon_path.buf) &&
       x_ini_write_file(project->project_file_path.buf, &ini, &error);

  x_ini_free(&ini);
  if (!ok)
  {
    return false;
  }

  s_project_set_derived_paths(project, project->build_config.buf);
  return ldk_project_write_runtime_ini(project);
}

bool ldk_project_write_runtime_ini(const LDKProject *project)
{
  FILE *in_file;
  FILE *out_file;
  bool ok;

  if (project == NULL || !project->loaded)
  {
    return false;
  }

  if (!x_fs_directory_create_recursive(x_fs_path_cstr(&project->run_root_path)))
  {
    return false;
  }

  in_file = fopen(x_fs_path_cstr(&project->project_file_path), "rb");
  if (in_file == NULL)
  {
    return false;
  }

  out_file = fopen(x_fs_path_cstr(&project->runtime_ini_path), "wb");
  if (out_file == NULL)
  {
    fclose(in_file);
    return false;
  }

  ok = s_copy_runtime_sections(in_file, out_file);

  fclose(out_file);
  fclose(in_file);
  return ok;
}

typedef struct LDKCatalogFile
{
  XFSPath path;
  XFSPath temporary;
  XFSPath backup;
  bool backed_up;
  bool installed;
} LDKCatalogFile;

static bool s_catalog_file_prepare(LDKCatalogFile *file, const XFSPath *path)
{
  file->path = *path;
  if (x_fs_path_exists_cstr(path->buf) && !x_fs_path_is_file(path))
  {
    return false;
  }
  if (strlen(path->buf) + strlen(".scene-catalog.tmp") >=
      sizeof(file->temporary.buf))
  {
    return false;
  }
  char buffer[sizeof(file->temporary.buf)];
  size_t length = strlen(path->buf);
  memcpy(buffer, path->buf, length);
  memcpy(buffer + length, ".scene-catalog.tmp", sizeof(".scene-catalog.tmp"));
  x_fs_path_set(&file->temporary, buffer);
  memcpy(buffer + length, ".scene-catalog.bak", sizeof(".scene-catalog.bak"));
  x_fs_path_set(&file->backup, buffer);
  return !x_fs_path_exists_cstr(file->temporary.buf) &&
         !x_fs_path_exists_cstr(file->backup.buf);
}

static bool s_catalog_file_install(LDKCatalogFile *file)
{
  if (x_fs_path_exists_cstr(file->path.buf))
  {
    if (!x_fs_file_rename(file->path.buf, file->backup.buf))
    {
      return false;
    }
    file->backed_up = true;
  }
  file->installed = x_fs_file_rename(file->temporary.buf, file->path.buf);
  return file->installed;
}

static bool s_catalog_file_rollback(LDKCatalogFile *file)
{
  if (file->installed && !x_fs_file_delete(file->path.buf))
  {
    return false;
  }
  return !file->backed_up || x_fs_file_rename(file->backup.buf, file->path.buf);
}

static void s_catalog_ini_string(FILE *out, const char *text)
{
  fputc('"', out);
  for (; *text; ++text)
  {
    switch (*text)
    {
    case '\\':
      fputs("\\\\", out);
      break;
    case '"':
      fputs("\\\"", out);
      break;
    case '\n':
      fputs("\\n", out);
      break;
    case '\r':
      break;
    case '\t':
      fputs("\\t", out);
      break;
    default:
      fputc((unsigned char)*text, out);
      break;
    }
  }
  fputc('"', out);
}

bool ldk_project_scene_catalog_save(const LDKProject *project,
    const LDKScene *scenes, u32 count, LDKSceneResult *result)
{
  LDKCatalogFile manifest = {0}, runtime = {0};
  FILE *in = NULL, *out = NULL;
  char *source = NULL;
  bool ok = false, skip = false;
  bool manifest_temp = false, runtime_temp = false;
  ldk_scene_result_clear(result);
  if (!project || !project->loaded ||
      !ldk_scene_manager_catalog_validate(scenes, count))
  {
    ldk_scene_result_set_error(result, "Invalid scene catalog.");
    return false;
  }
  LDKAssetSource *asset_source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  if (asset_source && asset_source->registry_manifest_path.length)
  {
    for (u32 i = 0; i < count; ++i)
    {
      char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
      if (!ldk_asset_source_reference_for_path(asset_source,
              scenes[i].path.buf, reference))
      {
        ldk_scene_result_set_error(result,
            "Failed to register scene reference in Asset Registry.");
        return false;
      }
    }
    if (!ldk_asset_source_registry_flush(asset_source))
    {
      ldk_scene_result_set_error(result,
          "Failed to save scene GUIDs in Asset Registry.");
      return false;
    }
  }

  if (!s_catalog_file_prepare(&manifest, &project->project_file_path) ||
      !s_catalog_file_prepare(&runtime, &project->runtime_ini_path))
  {
    ldk_scene_result_set_error(result,
        "Catalog save blocked: invalid target/path or .scene-catalog.tmp/.bak "
        "already exists. Preserve/recover those files before retrying.");
    return false;
  }
  in = fopen(manifest.path.buf, "rb");
  if (!in || fseek(in, 0, SEEK_END) != 0)
  {
    goto done;
  }
  long size = ftell(in);
  if (size < 0 || (source = malloc((size_t)size + 1)) == NULL ||
      fseek(in, 0, SEEK_SET) != 0 ||
      fread(source, 1, (size_t)size, in) != (size_t)size)
  {
    goto done;
  }
  source[size] = 0;
  fclose(in);
  in = NULL;
  out = fopen(manifest.temporary.buf, "wbx");
  if (!out)
  {
    goto done;
  }
  manifest_temp = true;
  const char *begin = source;
  if ((size_t)size >= 3 && memcmp(begin, "\xef\xbb\xbf", 3) == 0)
  {
    if (fwrite(begin, 1, 3, out) != 3)
      goto done;
    begin += 3;
  }
  /* Preserve unrelated sections; retire the legacy grouping catalog. */
  for (const char *line = begin; *line;)
  {
    const char *end = strchr(line, '\n');
    end = end ? end + 1 : line + strlen(line);
    const char *p = line;
    while (p < end && (*p == ' ' || *p == '\t'))
      ++p;
    if (p < end && *p == '[')
    {
      const char *close = memchr(p, ']', (size_t)(end - p));
      if (close)
      {
        ++p;
        while (p < close && isspace((unsigned char)*p))
          ++p;
        while (close > p && isspace((unsigned char)close[-1]))
          --close;
        skip = (close - p == 6 && memcmp(p, "scenes", 6) == 0) ||
               (close - p == 9 && memcmp(p, "groupings", 9) == 0);
      }
    }
    if (!skip &&
        fwrite(line, 1, (size_t)(end - line), out) != (size_t)(end - line))
      goto done;
    line = end;
  }
  fprintf(out, "\n[scenes]\ncount = %u\n", count);
  for (u32 i = 0; i < count; ++i)
  {
    fprintf(out, "%u.path = ", i);
    char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
    const char *serial_path = scenes[i].path.buf;
    if (asset_source && asset_source->registry_manifest_path.length &&
        ldk_asset_source_reference_for_path(
            asset_source, serial_path, reference))
      serial_path = reference;
    s_catalog_ini_string(out, serial_path);
    fprintf(out, "\n%u.name = ", i);
    s_catalog_ini_string(out, scenes[i].name.buf);
    fputc('\n', out);
  }
  bool write_ok = !ferror(out);
  if (fclose(out) != 0)
    write_ok = false;
  out = NULL;
  if (!write_ok)
    goto done;
  XIni check = {0};
  XIniError check_error = {0};
  if (!x_ini_load_file(manifest.temporary.buf, &check, &check_error))
    goto done;
  x_ini_free(&check);
  in = fopen(manifest.temporary.buf, "rb");
  out = fopen(runtime.temporary.buf, "wbx");
  runtime_temp = out != NULL;
  if (!in || !out || !s_copy_runtime_sections(in, out) || ferror(in) ||
      ferror(out))
    goto done;
  write_ok = fclose(out) == 0;
  out = NULL;
  fclose(in);
  in = NULL;
  if (!write_ok)
    goto done;

  if (!s_catalog_file_install(&manifest) || !s_catalog_file_install(&runtime))
  {
    bool runtime_ok = s_catalog_file_rollback(&runtime);
    bool manifest_ok = s_catalog_file_rollback(&manifest);
    if (!runtime_ok || !manifest_ok)
    {
      ldk_scene_result_set_error(result,
          "Catalog save/rollback failed. Recover the originals from the "
          ".scene-catalog.bak files; the in-memory catalog was not changed.");
    }
    goto done;
  }
  ok = true;
  if (asset_source)
    ldk_asset_source_registry_touch(asset_source);
  if (manifest.backed_up)
    x_fs_file_delete(manifest.backup.buf);
  if (runtime.backed_up)
    x_fs_file_delete(runtime.backup.buf);
done:
  if (in)
    fclose(in);
  if (out)
    fclose(out);
  free(source);
  if (manifest_temp)
    x_fs_file_delete(manifest.temporary.buf);
  if (runtime_temp)
    x_fs_file_delete(runtime.temporary.buf);
  if (!ok && (!result || result->ok))
  {
    ldk_scene_result_set_error(result, "Failed to save scene catalog files.");
  }
  return ok;
}

bool ldk_project_game_module_output_path_get(
    const LDKProject *project, const char *config, XFSPath *out_path)
{
  if (project == NULL || out_path == NULL || !project->loaded)
  {
    return false;
  }

  x_fs_path(out_path, x_fs_path_cstr(&project->cache_path),
      s_project_build_config(config), "game.dll");
  x_fs_path_normalize(out_path);
  return out_path->length > 0;
}

bool ldk_project_generate_game_module(
    const LDKProject *project, const LDKProjectBuildDesc *desc)
{
  XStrBuilder *arguments;
  LDKOSProcessDesc process_desc = {0};
  LDKOSProcessResult process_result;

  if (project == NULL || desc == NULL || !project->loaded ||
      s_string_is_empty(desc->cmake_path) ||
      s_string_is_empty(desc->ldk_root_path))
  {
    return false;
  }

  if (!x_fs_directory_create_recursive(
          x_fs_path_cstr(&project->cmake_root_path)))
  {
    return false;
  }

  arguments = x_strbuilder_create();
  if (arguments == NULL)
  {
    return false;
  }

  s_project_configure_arguments(arguments, project, desc, &project->cmake_root_path);

  x_strbuilder_append_format(arguments,
      " -DOPTION_LDK_PROJECT_BUILD_CONFIG=\"%s\""
      " -DOPTION_LDK_USE_PREBUILT=ON"
      " -DOPTION_LDK_EXPECTED_GAME_ABI=%u"
      " -DOPTION_LDK_PREBUILT_DIR=\"%s\""
      " -DOPTION_BUILD_GAME=ON"
      " -DOPTION_BUILD_GAME_LAUNCHER=OFF"
      " -DOPTION_BUILD_EDITOR=OFF"
      " -DOPTION_BUILD_TESTS=OFF"
      " -DOPTION_GAME_DIR=\"%s\"",
      s_project_build_config(desc->config),
      (unsigned int)LDK_GAME_ABI_VERSION,
      desc->ldk_root_path,
      x_fs_path_cstr(&project->project_root_path));

  process_desc.executable = desc->cmake_path;
  process_desc.arguments = x_strbuilder_to_string(arguments);
  process_desc.working_directory = x_fs_path_cstr(&project->project_root_path);
  process_desc.new_console = desc->new_console;

  ldk_log_info("Configuring game module\n\"%s\" %s",
      process_desc.executable, process_desc.arguments);
  process_result = ldk_os_process_run(&process_desc);
  x_strbuilder_destroy(arguments);
  return s_project_process_succeeded(process_result);
}

bool ldk_project_build_game_module(
    const LDKProject *project, const LDKProjectBuildDesc *desc)
{
  XStrBuilder *arguments;
  LDKOSProcessDesc process_desc = {0};
  LDKOSProcessResult process_result;
  XFSPath expected_game_dll_path;
  const char *config;

  if (project == NULL || desc == NULL || !project->loaded ||
      s_string_is_empty(desc->cmake_path))
  {
    return false;
  }

  config = s_project_build_config(desc->config);

  arguments = x_strbuilder_create();
  if (arguments == NULL)
  {
    return false;
  }

  x_strbuilder_append_format(arguments,
      "--build \"%s\" --config \"%s\" --target game",
      x_fs_path_cstr(&project->cmake_root_path), config);

  process_desc.executable = desc->cmake_path;
  process_desc.arguments = x_strbuilder_to_string(arguments);
  process_desc.working_directory = x_fs_path_cstr(&project->project_root_path);
  process_desc.new_console = desc->new_console;

  ldk_log_info("Building game module and visual scripts\n\"%s\" %s",
      process_desc.executable, process_desc.arguments);
  process_result = ldk_os_process_run(&process_desc);
  x_strbuilder_destroy(arguments);

  if (!s_project_process_succeeded(process_result))
  {
    return false;
  }

  x_fs_path(&expected_game_dll_path, x_fs_path_cstr(&project->cache_path),
      config, "game.dll");
  x_fs_path_normalize(&expected_game_dll_path);
  return x_fs_path_is_file(&expected_game_dll_path);
}

LDKOSProcess *ldk_project_generate_game_module_start(
    const LDKProject *project, const LDKProjectBuildDesc *desc,
    LDKOSProcessResult *out_result)
{
  XStrBuilder *arguments;

  if (project == NULL || desc == NULL || !project->loaded ||
      s_string_is_empty(desc->cmake_path) ||
      s_string_is_empty(desc->ldk_root_path))
  {
    return NULL;
  }

  if (!x_fs_directory_create_recursive(
          x_fs_path_cstr(&project->cmake_root_path)))
  {
    return NULL;
  }

  arguments = x_strbuilder_create();
  if (arguments == NULL)
  {
    return NULL;
  }

  s_project_configure_arguments(arguments, project, desc, &project->cmake_root_path);

  x_strbuilder_append_format(arguments,
      " -DOPTION_LDK_PROJECT_BUILD_CONFIG=\"%s\""
      " -DOPTION_LDK_USE_PREBUILT=ON"
      " -DOPTION_LDK_EXPECTED_GAME_ABI=%u"
      " -DOPTION_LDK_PREBUILT_DIR=\"%s\""
      " -DOPTION_BUILD_GAME=ON"
      " -DOPTION_BUILD_GAME_LAUNCHER=OFF"
      " -DOPTION_BUILD_EDITOR=OFF"
      " -DOPTION_BUILD_TESTS=OFF"
      " -DOPTION_GAME_DIR=\"%s\"",
      s_project_build_config(desc->config),
      (unsigned int)LDK_GAME_ABI_VERSION,
      desc->ldk_root_path,
      x_fs_path_cstr(&project->project_root_path));

  return s_project_process_start(project, desc, arguments,
      "Configuring game module", out_result);
}

LDKOSProcess *ldk_project_build_game_module_start(
    const LDKProject *project, const LDKProjectBuildDesc *desc,
    LDKOSProcessResult *out_result)
{
  XStrBuilder *arguments;
  const char *config;

  if (project == NULL || desc == NULL || !project->loaded ||
      s_string_is_empty(desc->cmake_path))
  {
    return NULL;
  }

  config = s_project_build_config(desc->config);
  arguments = x_strbuilder_create();
  if (arguments == NULL)
  {
    return NULL;
  }

  x_strbuilder_append_format(arguments,
      "--build \"%s\" --config \"%s\" --target game",
      x_fs_path_cstr(&project->cmake_root_path), config);

  return s_project_process_start(project, desc, arguments,
      "Building game module and visual scripts", out_result);
}

LDKOSProcess *ldk_project_clean_game_module_start(
    const LDKProject *project, const LDKProjectBuildDesc *desc,
    LDKOSProcessResult *out_result)
{
  XStrBuilder *arguments;
  const char *config;

  if (project == NULL || desc == NULL || !project->loaded ||
      s_string_is_empty(desc->cmake_path))
  {
    return NULL;
  }

  config = s_project_build_config(desc->config);
  arguments = x_strbuilder_create();
  if (arguments == NULL)
  {
    return NULL;
  }

  x_strbuilder_append_format(arguments,
      "--build \"%s\" --config \"%s\" --target clean",
      x_fs_path_cstr(&project->cmake_root_path), config);

  return s_project_process_start(project, desc, arguments,
      "Cleaning game module", out_result);
}

static bool s_project_launcher_cmake_root_path_get(
    const LDKProject *project, XFSPath *out_path)
{
  char path[X_FS_PATH_MAX_LENGTH];
  int length;

  if (project == NULL || out_path == NULL)
  {
    return false;
  }

  length = snprintf(path, sizeof(path), "%s_launcher",
      x_fs_path_cstr(&project->cmake_root_path));
  if (length < 0 || (size_t)length >= sizeof(path))
  {
    return false;
  }

  x_fs_path_set(out_path, path);
  x_fs_path_normalize(out_path);
  return true;
}

bool ldk_project_game_launcher_output_path_get(
    const LDKProject *project, const char *config, XFSPath *out_path)
{
  if (project == NULL || out_path == NULL || !project->loaded)
  {
    return false;
  }

  x_fs_path(out_path, x_fs_path_cstr(&project->project_root_path), "bin",
      s_project_build_config(config), "ldk_launcher.exe");
  x_fs_path_normalize(out_path);
  return out_path->length > 0;
}

bool ldk_project_generate_game_launcher(
    const LDKProject *project, const LDKProjectBuildDesc *desc)
{
  XStrBuilder *arguments;
  LDKOSProcessDesc process_desc = {0};
  LDKOSProcessResult process_result;
  XFSPath launcher_cmake_root;

  if (project == NULL || desc == NULL || !project->loaded ||
      s_string_is_empty(desc->cmake_path) ||
      s_string_is_empty(desc->ldk_root_path) ||
      !s_project_launcher_cmake_root_path_get(
          project, &launcher_cmake_root))
  {
    return false;
  }

  if (!x_fs_directory_create_recursive(
          x_fs_path_cstr(&launcher_cmake_root)))
  {
    return false;
  }

  arguments = x_strbuilder_create();
  if (arguments == NULL)
  {
    return false;
  }

  s_project_configure_arguments(arguments, project, desc, &launcher_cmake_root);

  x_strbuilder_append_format(arguments,
      " -DOPTION_LDK_PROJECT_BUILD_CONFIG=\"%s\""
      " -DOPTION_LDK_USE_PREBUILT=OFF"
      " -DOPTION_BUILD_GAME=OFF"
      " -DOPTION_BUILD_GAME_LAUNCHER=ON"
      " -DOPTION_BUILD_EDITOR=OFF"
      " -DOPTION_BUILD_TESTS=OFF"
      " -DOPTION_GAME_DIR=\"%s\"",
      s_project_build_config(desc->config),
      x_fs_path_cstr(&project->project_root_path));

  process_desc.executable = desc->cmake_path;
  process_desc.arguments = x_strbuilder_to_string(arguments);
  process_desc.working_directory = x_fs_path_cstr(&project->project_root_path);
  process_desc.new_console = desc->new_console;

  ldk_log_info("Configuring game launcher\n\"%s\" %s",
      process_desc.executable, process_desc.arguments);
  process_result = ldk_os_process_run(&process_desc);
  x_strbuilder_destroy(arguments);
  return s_project_process_succeeded(process_result);
}

bool ldk_project_build_game_launcher(
    const LDKProject *project, const LDKProjectBuildDesc *desc)
{
  XStrBuilder *arguments;
  LDKOSProcessDesc process_desc = {0};
  LDKOSProcessResult process_result;
  XFSPath launcher_cmake_root;
  XFSPath expected_launcher_path;
  const char *config;

  if (project == NULL || desc == NULL || !project->loaded ||
      s_string_is_empty(desc->cmake_path) ||
      !s_project_launcher_cmake_root_path_get(
          project, &launcher_cmake_root))
  {
    return false;
  }

  config = s_project_build_config(desc->config);

  arguments = x_strbuilder_create();
  if (arguments == NULL)
  {
    return false;
  }

  x_strbuilder_append_format(arguments,
      "--build \"%s\" --config \"%s\" --target ldk_launcher",
      x_fs_path_cstr(&launcher_cmake_root), config);

  process_desc.executable = desc->cmake_path;
  process_desc.arguments = x_strbuilder_to_string(arguments);
  process_desc.working_directory = x_fs_path_cstr(&project->project_root_path);
  process_desc.new_console = desc->new_console;

  ldk_log_info("Building game launcher and visual scripts\n\"%s\" %s",
      process_desc.executable, process_desc.arguments);
  process_result = ldk_os_process_run(&process_desc);
  x_strbuilder_destroy(arguments);

  if (!s_project_process_succeeded(process_result))
  {
    return false;
  }

  x_fs_path(&expected_launcher_path,
      x_fs_path_cstr(&project->project_root_path), "bin", config,
      "ldk_launcher.exe");
  x_fs_path_normalize(&expected_launcher_path);
  return x_fs_path_is_file(&expected_launcher_path);
}

LDKOSProcess *ldk_project_generate_game_launcher_start(
    const LDKProject *project, const LDKProjectBuildDesc *desc,
    LDKOSProcessResult *out_result)
{
  XStrBuilder *arguments;
  XFSPath launcher_cmake_root;

  if (project == NULL || desc == NULL || !project->loaded ||
      s_string_is_empty(desc->cmake_path) ||
      s_string_is_empty(desc->ldk_root_path) ||
      !s_project_launcher_cmake_root_path_get(
          project, &launcher_cmake_root))
  {
    return NULL;
  }

  if (!x_fs_directory_create_recursive(
          x_fs_path_cstr(&launcher_cmake_root)))
  {
    return NULL;
  }

  arguments = x_strbuilder_create();
  if (arguments == NULL)
  {
    return NULL;
  }

  s_project_configure_arguments(arguments, project, desc, &launcher_cmake_root);

  x_strbuilder_append_format(arguments,
      " -DOPTION_LDK_PROJECT_BUILD_CONFIG=\"%s\""
      " -DOPTION_LDK_USE_PREBUILT=OFF"
      " -DOPTION_BUILD_GAME=OFF"
      " -DOPTION_BUILD_GAME_LAUNCHER=ON"
      " -DOPTION_BUILD_EDITOR=OFF"
      " -DOPTION_BUILD_TESTS=OFF"
      " -DOPTION_GAME_DIR=\"%s\"",
      s_project_build_config(desc->config),
      x_fs_path_cstr(&project->project_root_path));

  return s_project_process_start(project, desc, arguments,
      "Configuring game launcher", out_result);
}

LDKOSProcess *ldk_project_build_game_launcher_start(
    const LDKProject *project, const LDKProjectBuildDesc *desc,
    LDKOSProcessResult *out_result)
{
  XStrBuilder *arguments;
  XFSPath launcher_cmake_root;
  const char *config;

  if (project == NULL || desc == NULL || !project->loaded ||
      s_string_is_empty(desc->cmake_path) ||
      !s_project_launcher_cmake_root_path_get(
          project, &launcher_cmake_root))
  {
    return NULL;
  }

  config = s_project_build_config(desc->config);
  arguments = x_strbuilder_create();
  if (arguments == NULL)
  {
    return NULL;
  }

  x_strbuilder_append_format(arguments,
      "--build \"%s\" --config \"%s\" --target ldk_launcher",
      x_fs_path_cstr(&launcher_cmake_root), config);

  return s_project_process_start(project, desc, arguments,
      "Building game launcher and visual scripts", out_result);
}

#endif // LDK_EDITOR

