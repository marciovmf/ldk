#include "ldk_editor_file_explorer_private.h"
#include <module/ldk_asset_source.h>
#include "../ldk_editor_console.h"
#include "../scene/ldk_editor_scene_ops.h"
#include "../ldk_editor_texture_atlas.h"
#include <ldk_material_io.h>
#include <ldk_material_asset.h>
#include <ldk_keyframe_animation.h>
#include <ldk_texture_atlas.h>
#include <ldk_scene.h>
#include <ldk_script.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_scene_manager.h>
#include <stdx/stdx_io.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool ldki_editor_file_explorer_open_default(
    LDKEditorContext *editor, const char *path)
{
  if (path == NULL || path[0] == 0 || !ldk_os_open_default(path))
  {
    ldki_editor_log_error(editor,
        "Failed to open path with the operating system default handler.");
    return false;
  }

  return true;
}

static bool s_project_explorer_extension_list_contains(
    const char *extensions, XSlice extension)
{
  const char *cursor;

  if (extensions == NULL || extension.ptr == NULL || extension.length == 0)
  {
    return false;
  }

  cursor = extensions;
  while (*cursor != 0)
  {
    const char *begin;
    const char *end;
    size_t length;

    while (*cursor != 0 &&
           (*cursor == ',' || *cursor == ';' || isspace((u8)*cursor)))
    {
      ++cursor;
    }

    begin = cursor;
    while (*cursor != 0 && *cursor != ',' && *cursor != ';' &&
           !isspace((u8)*cursor))
    {
      ++cursor;
    }
    end = cursor;

    while (begin < end && (*begin == '*' || *begin == '.'))
    {
      ++begin;
    }
    while (end > begin && isspace((u8)end[-1]))
    {
      --end;
    }

    length = (size_t)(end - begin);
    if (length == extension.length)
    {
      bool matches = true;
      for (size_t i = 0; i < length; ++i)
      {
        if (tolower((u8)begin[i]) != tolower((u8)extension.ptr[i]))
        {
          matches = false;
          break;
        }
      }

      if (matches)
      {
        return true;
      }
    }
  }

  return false;
}

static const LDKEditorFileAssociation *s_project_explorer_association_find(
    const LDKEditorContext *editor, const XFSPath *path)
{
  XSlice extension;

  if (editor == NULL || path == NULL)
  {
    return NULL;
  }

  extension = x_fs_path_extension_as_slice(path);
  if (extension.length == 0)
  {
    return NULL;
  }

  for (u32 i = 0; i < editor->file_association_count; ++i)
  {
    const LDKEditorFileAssociation *association = &editor->file_associations[i];
    if (association->program[0] != 0 &&
        s_project_explorer_extension_list_contains(
            association->extensions, extension))
    {
      return association;
    }
  }

  return NULL;
}

static bool s_project_explorer_arguments_expand(const char *arguments,
    const char *path, u32 line, char *out, size_t capacity)
{
  static const char placeholder[] = "%file%";
  size_t used = 0;
  bool replaced = false;
  const char *cursor = arguments != NULL ? arguments : "";

  if (path == NULL || out == NULL || capacity == 0)
  {
    return false;
  }

  out[0] = 0;
  while (*cursor != 0)
  {
    if (strncmp(cursor, "%line%", 6) == 0)
    {
      int written = snprintf(out + used, capacity - used, "%u", line ? line : 1u);
      if (written < 0 || (size_t)written >= capacity - used) return false;
      used += (size_t)written;
      cursor += 6;
      continue;
    }
    if (strncmp(cursor, placeholder, sizeof(placeholder) - 1u) == 0)
    {
      int written = snprintf(out + used, capacity - used, "\"%s\"", path);
      if (written < 0 || (size_t)written >= capacity - used)
      {
        return false;
      }
      used += (size_t)written;
      cursor += sizeof(placeholder) - 1u;
      replaced = true;
      continue;
    }

    if (used + 1 >= capacity)
    {
      return false;
    }
    out[used++] = *cursor++;
    out[used] = 0;
  }

  if (!replaced)
  {
    int written = snprintf(out + used, capacity - used, "%s\"%s\"",
        used > 0 ? " " : "", path);
    if (written < 0 || (size_t)written >= capacity - used)
    {
      return false;
    }
  }

  return true;
}

const LDKEditorFileAssociation *ldki_editor_source_editor_get(
    const LDKEditorContext *editor)
{
  if (editor == NULL) return NULL;
  for (u32 i = 0; i < editor->file_association_count; ++i)
  {
    const LDKEditorFileAssociation *tool = &editor->file_associations[i];
    if (tool->source_editor && tool->program[0]) return tool;
  }
  return NULL;
}

bool ldki_editor_external_program_launch(LDKEditorContext *editor,
    const LDKEditorFileAssociation *association, const char *file, u32 line)
{
  char arguments[LDK_EDITOR_FILE_ASSOCIATION_ARGUMENTS_CAPACITY +
                 X_FS_PATH_MAX_LENGTH * 2u + 32u];
  XFSPath path = {0};
  XFSPath working_directory = {0};
  LDKOSProcessDesc process_desc = {0};
  LDKOSProcessResult result;

  if (editor == NULL || association == NULL || file == NULL || file[0] == 0 ||
      association->program[0] == 0 ||
      !s_project_explorer_arguments_expand(
          association->arguments, file, line, arguments, sizeof(arguments)))
  {
    ldki_editor_log_error(editor, "Invalid file association.");
    return false;
  }

  if (x_fs_path_is_absolute_cstr(file))
  {
    x_fs_path_set(&path, file);
    x_fs_path_dirname(&path, &working_directory);
  }
  process_desc.executable = association->program;
  process_desc.arguments = arguments;
  process_desc.working_directory =
      working_directory.length != 0 ? working_directory.buf : ".";
  process_desc.new_console = false;
  ldk_log_info("Opening file with associated program\n\"%s\" %s",
      process_desc.executable, process_desc.arguments);
  result = ldk_os_process_launch(&process_desc);

  if (!result.started)
  {
    char message[256];
    snprintf(message, sizeof(message),
        "Failed to launch file association '%s'.",
        association->name[0] != 0 ? association->name : association->program);
    ldki_editor_log_error(editor, message);
    return false;
  }

  return true;
}

bool ldki_editor_file_explorer_file_open(
    LDKEditorContext *editor, const XFSPath *path)
{
  const LDKEditorFileAssociation *association =
      s_project_explorer_association_find(editor, path);
  if (association != NULL)
  {
    return ldki_editor_external_program_launch(editor, association, path->buf, 1u);
  }

  return ldki_editor_file_explorer_open_default(editor, path->buf);
}

static bool s_project_explorer_path_name_valid(const char *name)
{
  if (!name || name[0] == 0 || strcmp(name, ".") == 0 ||
      strcmp(name, "..") == 0)
  {
    return false;
  }

  for (const char *cursor = name; *cursor != 0; cursor++)
  {
    if (*cursor == '/' || *cursor == '\\' || *cursor == ':' || *cursor == '*' ||
        *cursor == '?' || *cursor == '"' || *cursor == '<' || *cursor == '>' ||
        *cursor == '|')
    {
      return false;
    }
  }

  return true;
}

static bool s_project_explorer_duplicate_path_get(
    const XFSPath *path, bool is_directory, u32 copy_index, XFSPath *out_path)
{
  XFSPath directory = {0};
  XSlice basename;
  XSlice extension;
  size_t stem_length;
  char name[X_SMALLSTR_MAX_LENGTH + 1];
  int length;

  if (!path || !out_path || copy_index == 0 ||
      x_fs_path_dirname(path, &directory) == 0)
  {
    return false;
  }

  basename = x_fs_path_basename_as_slice(path);
  extension = is_directory ? x_slice("") : x_fs_path_extension_as_slice(path);
  stem_length = basename.length;

  if (extension.length > 0 && basename.length > extension.length + 1)
  {
    stem_length -= extension.length + 1;
  }
  else
  {
    extension.length = 0;
  }

  if (copy_index == 1)
  {
    length = snprintf(name, sizeof(name), "%.*s copy%s%.*s", (int)stem_length,
        basename.ptr, extension.length > 0 ? "." : "", (int)extension.length,
        extension.ptr);
  }
  else
  {
    length = snprintf(name, sizeof(name), "%.*s copy %u%s%.*s",
        (int)stem_length, basename.ptr, copy_index,
        extension.length > 0 ? "." : "", (int)extension.length, extension.ptr);
  }

  if (length <= 0 || (size_t)length >= sizeof(name))
  {
    return false;
  }

  return x_fs_path(out_path, x_fs_path_cstr(&directory), name);
}

static bool s_project_explorer_registry_register_created(
    const XFSPath *path, bool directory)
{
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  XFSPath relative = {0};
  if (!source || !source->registry_manifest_path.length) return true;
  if (!x_fs_path_relative_to(&source->runtree_path, path, &relative) ||
      !ldk_package_path_is_valid(relative.buf)) return true;
  if (ldk_asset_source_registry_register_path(source, relative.buf,
          directory, true)) return true;
  bool removed = directory ? x_fs_directory_delete_recursive(path->buf)
                           : x_fs_file_delete(path->buf);
  if (!removed)
    ldk_log_error("[Asset Registry] Creation rollback failed: '%s'.\n", path->buf);
  return false;
}

bool ldki_editor_file_explorer_path_duplicate(
    const XFSPath *path, bool is_directory, XFSPath *out_path)
{
  XFSPath destination = {0};

  if (!path || !out_path || !x_fs_path_exists(path))
  {
    return false;
  }

  for (u32 copy_index = 1; copy_index < 1000; copy_index++)
  {
    if (!s_project_explorer_duplicate_path_get(
            path, is_directory, copy_index, &destination))
    {
      return false;
    }

    if (!x_fs_path_exists(&destination))
    {
      bool copied = is_directory
                        ? x_fs_directory_copy(path->buf, destination.buf)
                        : x_fs_file_copy(path->buf, destination.buf);

      if (!copied) return false;
      if (!s_project_explorer_registry_register_created(&destination, is_directory))
        return false;
      *out_path = destination;
      return true;
    }
  }

  return false;
}

static bool s_project_explorer_path_rename(const XFSPath *path,
    bool is_directory, const char *new_name, XFSPath *out_path)
{
  XFSPath directory = {0};
  XFSPath destination = {0};

  if (!path || !out_path || !s_project_explorer_path_name_valid(new_name) ||
      x_fs_path_dirname(path, &directory) == 0 ||
      !x_fs_path(&destination, directory.buf, new_name))
  {
    return false;
  }

  if (x_fs_path_compare(path, &destination) == 0)
  {
    *out_path = *path;
    return true;
  }

  if (x_fs_path_exists(&destination))
  {
    return false;
  }

  bool renamed = is_directory
                     ? x_fs_directory_rename(path->buf, destination.buf)
                     : x_fs_file_rename(path->buf, destination.buf);
  if (!renamed)
  {
    return false;
  }

  *out_path = destination;
  return true;
}

static void s_project_explorer_current_scene_renamed(
    LDKEditorContext *editor, const XFSPath *old_path,
    const XFSPath *new_path)
{
  XFSPath current = {0};
  XFSPath relative = {0};

  if (editor == NULL || old_path == NULL || new_path == NULL ||
      !editor->project.loaded || editor->current_scene_path.length == 0)
  {
    return;
  }

  x_fs_path(&current, editor->project.run_root_path.buf,
      editor->current_scene_path.buf);
  x_fs_path_normalize(&current);
  if (x_fs_path_compare(&current, old_path) != 0)
  {
    return;
  }

  if (x_fs_path_relative_to(
          &editor->project.run_root_path, new_path, &relative) > 0)
  {
    editor->current_scene_path = relative;
  }
}

/* Keep already-loaded asset metadata in sync with the new filesystem path.
 * Handles must remain valid while the editor is open; otherwise saving a scene
 * after a move can accidentally register the old path under a new GUID. */
typedef struct ProjectExplorerAssetMove
{
  const char *old_path;
  const char *new_path;
  size_t old_length;
  bool directory;
} ProjectExplorerAssetMove;

static bool s_project_explorer_asset_path_relocate(
    LDKAssetPath *path, const ProjectExplorerAssetMove *move)
{
  const char *suffix;
  char relocated[LDK_ASSET_PATH_MAX_LENGTH + 1u];
  int count;

  if (!path || !path->length ||
      strncmp(path->buf, move->old_path, move->old_length) != 0)
    return true;
  suffix = path->buf + move->old_length;
  if (move->directory ? (*suffix && *suffix != '/') : (*suffix != 0))
    return true;
  count = snprintf(relocated, sizeof(relocated), "%s%s",
      move->new_path, suffix);
  return count >= 0 && (size_t)count < sizeof(relocated) &&
      ldk_asset_path_set(path, relocated);
}

static bool s_project_explorer_asset_move_loaded(
    LDKAssetHandle handle, LDKAssetInfo *info, void *user)
{
  ProjectExplorerAssetMove *move = user;
  (void)handle;
  if (!info ||
      !s_project_explorer_asset_path_relocate(&info->asset_path, move))
    return false;
  if (info->type == LDK_ASSET_TYPE_TEXTURE_ATLAS && info->data)
  {
    LDKAssetTextureAtlasData *atlas = info->data;
    if (!s_project_explorer_asset_path_relocate(
            &atlas->atlas.texture_path, move))
      return false;
  }
  return true;
}

/* Update only registered assets; paths without GUIDs are intentionally not
 * rewritten. Both arguments are physical paths below the project's RunTree. */
static bool s_project_explorer_registry_move(LDKEditorContext *editor,
    const XFSPath *old_path, const XFSPath *new_path, bool directory)
{
  XFSPath old_relative = {0}, new_relative = {0};
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  if (!editor || !old_path || !new_path)
    return false;
  if (!editor->project.loaded || !source)
    return true;
  bool old_in_runtree = x_fs_path_relative_to(
      &editor->project.run_root_path, old_path, &old_relative) != 0 &&
      ldk_package_path_is_valid(old_relative.buf);
  bool new_in_runtree = x_fs_path_relative_to(
      &editor->project.run_root_path, new_path, &new_relative) != 0 &&
      ldk_package_path_is_valid(new_relative.buf);
  if (!old_in_runtree && !new_in_runtree)
    return true;
  if (!old_in_runtree || !new_in_runtree)
    return false;
  if (!ldk_asset_source_registry_move(
          source, old_relative.buf, new_relative.buf, directory))
    return false;

  /* Asset handles loaded through paths must not retain the old location.
   * GUID-backed handles remain untouched and resolve through the registry. */
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  if (assets)
  {
    ProjectExplorerAssetMove move = {
        old_relative.buf, new_relative.buf, strlen(old_relative.buf), directory};
    ldk_asset_foreach(assets, s_project_explorer_asset_move_loaded, &move);
  }
  ldki_editor_texture_atlas_asset_moved(editor, old_path, new_path,
      old_relative.buf, new_relative.buf, directory);

  /* The scene manager keeps resolved paths in memory. Keep its catalog
   * consistent with the registry until the next project reload. */
  LDKSceneManager *manager = ldk_module_get(LDK_MODULE_SCENE_MANAGER);
  size_t old_length = old_relative.length;
  if (manager)
  {
    for (u32 i = 0; i < manager->scene_count; ++i)
    {
      LDKScene *scene = &manager->scenes[i];
      if (strncmp(scene->path.buf, old_relative.buf, old_length) != 0)
        continue;
      const char *suffix = scene->path.buf + old_length;
      if (directory ? (*suffix && *suffix != '/') : (*suffix != 0))
        continue;
      char moved[LDK_ASSET_PATH_MAX_LENGTH + 1u];
      int length = snprintf(moved, sizeof(moved), "%s%s",
          new_relative.buf, suffix);
      if (length > 0 && (size_t)length < sizeof(moved))
        (void)ldk_asset_path_set(&scene->path, moved);
    }
  }
  return true;
}

static bool s_project_explorer_unique_child_path(const XFSPath *directory,
    const char *base_name, const char *extension, XFSPath *out_path)
{
  char name[X_SMALLSTR_MAX_LENGTH + 32];

  if (directory == NULL || base_name == NULL || extension == NULL ||
      out_path == NULL)
  {
    return false;
  }

  for (u32 i = 0; i < 10000; ++i)
  {
    int written =
        i == 0
            ? snprintf(name, sizeof(name), "%s%s", base_name, extension)
            : snprintf(name, sizeof(name), "%s %u%s", base_name, i + 1u,
                  extension);
    if (written <= 0 || (size_t)written >= sizeof(name))
    {
      return false;
    }

    x_fs_path(out_path, directory->buf, name);
    x_fs_path_normalize(out_path);
    if (!x_fs_path_exists(out_path))
    {
      return true;
    }
  }

  return false;
}

bool ldki_editor_file_explorer_path_is_within(
    const XFSPath *directory, const XFSPath *path)
{
  XFSPath relative = {0};

  if (!directory || !path ||
      x_fs_path_relative_to(directory, path, &relative) == 0)
  {
    return false;
  }

  return !(relative.buf[0] == '.' && relative.buf[1] == '.' &&
      (relative.buf[2] == 0 || relative.buf[2] == '/' ||
          relative.buf[2] == '\\'));
}

static void s_project_explorer_prefab_name(
    LDKEntity entity, char *out_name, size_t out_size)
{
  const char *source = ldk_ecs_entity_name_get(entity);
  size_t write = 0;

  if (!out_name || out_size == 0)
  {
    return;
  }
  if (!source || !source[0])
  {
    source = "New Prefab";
  }

  while (*source && write + 1u < out_size)
  {
    char value = *source++;
    if (value == '/' || value == '\\' || value == ':' || value == '*' ||
        value == '?' || value == '"' || value == '<' || value == '>' ||
        value == '|')
    {
      value = '_';
    }
    out_name[write++] = value;
  }
  out_name[write] = 0;
}

static void s_project_explorer_current_scene_directory_moved(
    LDKEditorContext *editor, const XFSPath *old_directory,
    const XFSPath *new_directory)
{
  XFSPath current = {0};
  XFSPath child = {0};
  XFSPath moved = {0};

  if (!editor || !old_directory || !new_directory ||
      !editor->project.loaded || editor->current_scene_path.length == 0)
  {
    return;
  }
  x_fs_path(&current, editor->project.run_root_path.buf,
      editor->current_scene_path.buf);
  x_fs_path_normalize(&current);
  if (!ldki_editor_file_explorer_path_is_within(old_directory, &current) ||
      x_fs_path_relative_to(old_directory, &current, &child) == 0 ||
      !x_fs_path(&moved, new_directory->buf, child.buf))
  {
    return;
  }
  s_project_explorer_current_scene_renamed(editor, &current, &moved);
}

ProjectExplorerRenameResult ldki_editor_file_explorer_path_rename(
    LDKEditorContext *editor, const XFSPath *old_path, bool is_directory,
    const char *new_name, XFSPath *renamed)
{
  if (!s_project_explorer_path_rename(
          old_path, is_directory, new_name, renamed))
  {
    ldki_editor_log_error(editor, "Failed to rename path.");
    return PROJECT_EXPLORER_RENAME_PATH_FAILED;
  }

  if (!s_project_explorer_registry_move(
          editor, old_path, renamed, is_directory))
  {
    bool rolled_back = is_directory
        ? x_fs_directory_rename(renamed->buf, old_path->buf)
        : x_fs_file_rename(renamed->buf, old_path->buf);
    ldki_editor_log_error(editor, rolled_back
        ? "Asset registry update failed; rename was rolled back."
        : "Asset registry update failed; rename rollback also failed.");
    return PROJECT_EXPLORER_RENAME_REGISTRY_FAILED;
  }

  if (!is_directory)
  {
    s_project_explorer_current_scene_renamed(editor, old_path, renamed);
  }
  return PROJECT_EXPLORER_RENAME_SUCCESS;
}

bool ldki_editor_file_explorer_path_move(LDKEditorContext *editor,
    const XFSPath *root, const XFSPath *directory, const char *source_path,
    XFSPath *out_path, bool *out_is_directory)
{
  XFSPath source = {0};
  XFSPath destination = {0};
  XFSPath name = {0};
  bool is_directory;
  bool moved;

  if (!x_fs_path_set(&source, source_path) ||
      (!x_fs_path_is_file(&source) && !x_fs_path_is_directory(&source)) ||
      !x_fs_path_basename(&source, &name) ||
      !x_fs_path(&destination, directory->buf, name.buf))
  {
    ldki_editor_log_error(editor, "Invalid file drag payload.");
    return false;
  }
  x_fs_path_normalize(&source);
  x_fs_path_normalize(&destination);
  is_directory = x_fs_path_is_directory(&source);

  if (!ldki_editor_file_explorer_path_is_within(root, &source))
  {
    ldki_editor_log_error(editor, "The source is outside the explorer root.");
    return false;
  }
  if (x_fs_path_compare(&source, root) == 0 ||
      (is_directory &&
          ldki_editor_file_explorer_path_is_within(&source, directory)))
  {
    ldki_editor_log_error(editor, "Cannot move a folder into itself.");
    return false;
  }
  if (x_fs_path_compare(&source, &destination) == 0)
  {
    return false;
  }
  if (x_fs_path_exists(&destination))
  {
    ldki_editor_log_error(editor,
        "A file or folder with that name already exists.");
    return false;
  }

  moved = is_directory
      ? x_fs_directory_rename(source.buf, destination.buf)
      : x_fs_file_rename(source.buf, destination.buf);
  if (!moved)
  {
    ldki_editor_log_error(editor, "Failed to move file or folder.");
    return false;
  }

  if (!s_project_explorer_registry_move(editor, &source, &destination,
          is_directory))
  {
    bool rolled_back = is_directory
        ? x_fs_directory_rename(destination.buf, source.buf)
        : x_fs_file_rename(destination.buf, source.buf);
    ldki_editor_log_error(editor, rolled_back
        ? "Asset registry update failed; move was rolled back."
        : "Asset registry update failed; move rollback also failed.");
    return false;
  }

  if (is_directory)
  {
    s_project_explorer_current_scene_directory_moved(
        editor, &source, &destination);
  }
  else
  {
    s_project_explorer_current_scene_renamed(
        editor, &source, &destination);
  }
  *out_path = destination;
  *out_is_directory = is_directory;
  return true;
}

bool ldki_editor_file_explorer_prefab_create(LDKEditorContext *editor,
    const XFSPath *directory, LDKEntity entity, XFSPath *prefab_path)
{
  LDKSceneResult result = {0};
  char base_name[LDK_ENTITY_NAME_MAX_LEN];
  s_project_explorer_prefab_name(entity, base_name, sizeof(base_name));
  if (!s_project_explorer_unique_child_path(
          directory, base_name, ".prefab", prefab_path) ||
      !ldk_prefab_save_tml_file(entity, prefab_path->buf, &result))
  {
    ldki_editor_log_error(editor,
        result.error[0] ? result.error : "Failed to create prefab.");
    return false;
  }

  return true;
}

bool ldki_editor_file_explorer_directory_create(
    const XFSPath *parent, XFSPath *created)
{
  if (!s_project_explorer_unique_child_path(
          parent, "New Folder", "", created) ||
      !x_fs_directory_create(created->buf))
  {
    return false;
  }
  return true;
}

bool ldki_editor_file_explorer_scene_create(LDKEditorContext *editor,
    const XFSPath *parent, XFSPath *created)
{
  if (!s_project_explorer_unique_child_path(
          parent, "New Scene", ".scene", created) ||
      !ldki_editor_scene_new_at_path(editor, created))
  {
    return false;
  }
  return true;
}

bool ldki_editor_file_explorer_material_create(LDKEditorContext *editor,
    const XFSPath *parent, XFSPath *created)
{
  LDKMaterialDesc material = {0};
  LDKMaterialIOContext context = {0};
  LDKMaterialIOResult result = {0};
  XStrBuilder *out;
  bool written;

  if (!s_project_explorer_unique_child_path(
          parent, "New Material", ".tml", created) ||
      !ldk_material_desc_defaults(LDK_MATERIAL_TYPE_VERTEX_COLOR, &material))
  {
    return false;
  }

  context.assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  out = x_strbuilder_create();
  if (out == NULL)
  {
    return false;
  }

  x_strbuilder_append(out, "material:\n");
  written = ldk_material_desc_write(&context, &material, out, 1, &result) &&
            x_io_write_text(created->buf, x_strbuilder_to_string(out));
  x_strbuilder_destroy(out);

  if (!written)
  {
    if (result.error[0] != 0)
    {
      ldki_editor_log_error(editor, result.error);
    }
    return false;
  }
  return s_project_explorer_registry_register_created(created, false);
}

bool ldki_editor_file_explorer_script_create(LDKEditorContext *editor,
    const XFSPath *parent, XFSPath *created)
{
  LDKScript script = {0};
  LDKScriptResult result = {0};

  if (!s_project_explorer_unique_child_path(
          parent, "New Script", ".script", created))
  {
    return false;
  }

  if (!ldk_script_save_file(created->buf, &script, &result))
  {
    ldki_editor_log_error(editor, result.error);
    return false;
  }
  return s_project_explorer_registry_register_created(created, false);
}

bool ldki_editor_file_explorer_animation_create(
    const XFSPath *parent, XFSPath *created)
{
  LDKKeyframeAnimation clip;
  char *text = NULL;
  bool ok;

  if (!s_project_explorer_unique_child_path(
          parent, "New Animation", ".anim", created))
  {
    return false;
  }
  ldk_keyframe_animation_init(&clip);
  ok = ldk_keyframe_animation_to_tml(&clip, &text) && text &&
      x_io_write_text(created->buf, text);
  free(text);
  ldk_keyframe_animation_clear(&clip);
  if (!ok)
  {
    return false;
  }
  return s_project_explorer_registry_register_created(created, false);
}

bool ldki_editor_file_explorer_atlas_create(
    const XFSPath *parent, XFSPath *created)
{
  LDKTextureAtlas atlas;

  if (!s_project_explorer_unique_child_path(
          parent, "New Texture Atlas", ".atlas", created))
  {
    return false;
  }
  ldk_texture_atlas_init(&atlas);
  bool ok = ldk_texture_atlas_save(&atlas, created->buf);
  ldk_texture_atlas_clear(&atlas);
  if (!ok)
  {
    return false;
  }
  return s_project_explorer_registry_register_created(created, false);
}

typedef struct ProjectExplorerAssetDelete
{
  LDKAssetSource *source;
  const char *path;
  size_t length;
  bool directory;
  bool ok;
} ProjectExplorerAssetDelete;

static bool s_project_explorer_asset_path_retire(
    LDKAssetPath *path, const ProjectExplorerAssetDelete *operation)
{
  if (!path->length || ldk_asset_reference_is_guid(path->buf) ||
      strncmp(path->buf, operation->path, operation->length) != 0)
    return true;
  const char *suffix = path->buf + operation->length;
  if (*suffix && (!operation->directory || *suffix != '/')) return true;

  /* Preserve the old identity even for a loaded legacy path. After deletion
   * this GUID will no longer resolve, rather than aliasing a new asset. */
  char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
  for (u32 i = 0; i < ldk_asset_source_registry_count(operation->source); ++i)
  {
    LDKAssetRegistryEntry entry;
    if (ldk_asset_source_registry_at(operation->source, i, &entry) &&
        strcmp(entry.path.buf, path->buf) == 0)
    {
      snprintf(reference, sizeof(reference), "guid:%s", entry.guid);
      return ldk_asset_path_set(path, reference);
    }
  }
  return ldk_asset_source_registry_register_path(operation->source,
             path->buf, false, false) &&
      ldk_asset_source_reference_for_path(
          operation->source, path->buf, reference) &&
      ldk_asset_path_set(path, reference);
}

static bool s_project_explorer_asset_retire_loaded(
    LDKAssetHandle handle, LDKAssetInfo *info, void *user)
{
  ProjectExplorerAssetDelete *operation = user;
  (void)handle;
  if (!info || info->source_revision != operation->source->revision)
    return true;
  operation->ok = s_project_explorer_asset_path_retire(&info->asset_path, operation);
  if (operation->ok && info->type == LDK_ASSET_TYPE_TEXTURE_ATLAS && info->data)
  {
    LDKAssetTextureAtlasData *atlas = info->data;
    operation->ok = s_project_explorer_asset_path_retire(
        &atlas->atlas.texture_path, operation);
  }
  return operation->ok;
}

bool ldki_editor_file_explorer_path_delete(
    const XFSPath *path, bool is_directory)
{
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  XFSPath relative = {0};
  if (source && source->registry_manifest_path.length &&
      x_fs_path_relative_to(&source->runtree_path, path, &relative) &&
      ldk_package_path_is_valid(relative.buf))
  {
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    ProjectExplorerAssetDelete operation = {
        source, relative.buf, relative.length, is_directory, true};
    if (assets) ldk_asset_foreach(assets, s_project_explorer_asset_retire_loaded,
        &operation);
    if (!operation.ok) return false;
    return ldk_asset_source_registry_delete(source, relative.buf, is_directory);
  }
  return is_directory ? x_fs_directory_delete_recursive(path->buf)
                      : x_fs_file_delete(path->buf);
}
