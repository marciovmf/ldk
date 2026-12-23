#include "ldk_editor_file_explorer.h"
#include "ldk_editor_file_explorer_private.h"
#include "../ldk_editor_console.h"
#include "../ldk_editor_search.h"
#include "../dock/ldk_editor_dock.h"
#include "../schematics/ldk_editor_schematics.h"
#include "../ldk_editor_asset_field.h"
#include "../ldk_editor_entity_ops.h"
#include "../ldk_editor_texture_atlas.h"
#include "../scene/ldk_editor_scene_ops.h"
#include "../ldk_editor_package_catalog.h"
#include "../ldk_ui_drag_n_drop.h"
#include <ldk_profiler.h>
#include <ldk_material_io.h>
#include <ldk_material_asset.h>
#include <ldk_scene.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_asset_source.h>

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum
{
  PROJECT_EXPLORER_TREE_ICON_SIZE = 20,
  PROJECT_EXPLORER_MIN_ICON_SIZE = 20,
  PROJECT_EXPLORER_TILE_LABEL_LINE_COUNT = 2,
  PROJECT_EXPLORER_CONTEXT_POPUP_ID = 0x50454301u,
  PROJECT_EXPLORER_TREE_RENAME_INPUT_ID = 0x54524901u,
  PROJECT_EXPLORER_TILE_RENAME_INPUT_ID = 0x54494901u,
};

#define PROJECT_EXPLORER_DOUBLE_CLICK_SECONDS 0.35
#define PROJECT_EXPLORER_TREE_WIDTH_MIN 100.0f
#define PROJECT_EXPLORER_FILES_WIDTH_MIN 120.0f

typedef struct ProjectExplorerTileResult
{
  bool clicked;
  bool pressed;
  bool right_clicked;
} ProjectExplorerTileResult;

typedef struct ProjectExplorerFileIcon
{
  const char *extension;
  LDKEditorIcon atlas_id;
} ProjectExplorerFileIcon;

typedef struct ProjectExplorerNode
{
  XFSPath path;
  XSmallstr name;
  u32 depth;
  u32 package_index;
  bool root;
  bool package_backed;
} ProjectExplorerNode;

typedef struct ProjectExplorerPackageExpandedPath
{
  LDKPackage *package;
  XFSPath path;
} ProjectExplorerPackageExpandedPath;

typedef struct ProjectExplorerPackageMount
{
  XFSPath path;
  XSmallstr name;
  LDKPackage *package;
  LDKAssetSourcePackage *asset_source_package;
} ProjectExplorerPackageMount;

typedef enum ProjectExplorerSurface
{
  PROJECT_EXPLORER_SURFACE_TREE,
  PROJECT_EXPLORER_SURFACE_FILES,
} ProjectExplorerSurface;

typedef struct ProjectExplorerContextTarget
{
  XFSPath path;
  bool is_directory;
  ProjectExplorerSurface surface;
} ProjectExplorerContextTarget;

typedef struct ProjectExplorerState
{
  LDKUIRect window_rect;
  LDKUIPoint tree_scroll;
  LDKUIPoint file_scroll;
  LDKEditorSearch search;
  char directory_query[sizeof(((LDKEditorSearch *)0)->filter)];
  bool search_caret_reset;
  bool search_selection_visible;
  XFSPath root;
  XFSPath selected_directory;
  XFSPath selected_file;
  bool reveal_scroll_pending;
  LDKPackage *last_click_package;
  u64 last_click_ticks;
  XArray *expanded_paths;
  XArray *package_expanded_paths;
  XArray *stack;
  ProjectExplorerDirectoryCache directory_cache;
  XArray *package_mounts;
  u32 last_update_frame;
  bool root_available;
  bool redraw_dirty;
  i32 selected_package;
  XSmallstr selected_package_directory;
  ProjectExplorerContextTarget context_target;
  LDKUIRect rename_input_rect;
  LDKUIId rename_input_id;
  char rename_buffer[X_SMALLSTR_MAX_LENGTH + 1];
  bool rename_active;
  bool rename_focus_requested;
  bool rename_had_focus;
  bool root_expanded;
  float icon_size;
  float tree_width;
} ProjectExplorerState;

static ProjectExplorerState s_project_explorer_state = {
    .window_rect = {10.0f, 60.0f, 640.0f, 420.0f},
    .root_expanded = true,
    .selected_package = -1,
    .icon_size = 48.0f,
    .tree_width = LDK_EDITOR_FILE_EXPLORER_TREE_WIDTH_DEFAULT,
};

float ldki_editor_file_explorer_zoom_get(void)
{
  return s_project_explorer_state.icon_size;
}

void ldki_editor_file_explorer_zoom_set(float zoom)
{
  if (zoom < PROJECT_EXPLORER_MIN_ICON_SIZE)
  {
    zoom = PROJECT_EXPLORER_MIN_ICON_SIZE;
  }
  else if (zoom > 72.0f)
  {
    zoom = 72.0f;
  }

  s_project_explorer_state.icon_size = zoom;
  s_project_explorer_state.redraw_dirty = true;
}

float ldki_editor_file_explorer_tree_width_get(void)
{
  return s_project_explorer_state.tree_width;
}

void ldki_editor_file_explorer_tree_width_set(float width)
{
  if (width < PROJECT_EXPLORER_TREE_WIDTH_MIN)
  {
    width = PROJECT_EXPLORER_TREE_WIDTH_MIN;
  }

  s_project_explorer_state.tree_width = width;
  s_project_explorer_state.redraw_dirty = true;
}

static const ProjectExplorerFileIcon s_project_explorer_file_icons[] = {
    {"c", LDK_EDITOR_ICON_CODE},
    {"cc", LDK_EDITOR_ICON_CODE},
    {"cpp", LDK_EDITOR_ICON_CODE},
    {"cxx", LDK_EDITOR_ICON_CODE},
    {"frag", LDK_EDITOR_ICON_CODE},
    {"glsl", LDK_EDITOR_ICON_CODE},
    {"h", LDK_EDITOR_ICON_CODE},
    {"hh", LDK_EDITOR_ICON_CODE},
    {"hpp", LDK_EDITOR_ICON_CODE},
    {"hxx", LDK_EDITOR_ICON_CODE},
    {"inl", LDK_EDITOR_ICON_CODE},
    {"ini", LDK_EDITOR_ICON_FILE_TYPE_INI},
    {"vert", LDK_EDITOR_ICON_CODE},
    {"png", LDK_EDITOR_ICON_FILE_TYPE_IMAGE},
    {"jpg", LDK_EDITOR_ICON_FILE_TYPE_IMAGE},
    {"jpeg", LDK_EDITOR_ICON_FILE_TYPE_IMAGE},
    {"bmp", LDK_EDITOR_ICON_FILE_TYPE_IMAGE},
    {"tga", LDK_EDITOR_ICON_FILE_TYPE_IMAGE},
    {"gif", LDK_EDITOR_ICON_FILE_TYPE_IMAGE},
    {"hdr", LDK_EDITOR_ICON_FILE_TYPE_IMAGE},
    {"anim", LDK_EDITOR_ICON_FILE_TYPE_ANIMATION},
    {"wav", LDK_EDITOR_ICON_FILE_TYPE_AUDIO},
    {"ogg", LDK_EDITOR_ICON_FILE_TYPE_AUDIO},
    {"mp3", LDK_EDITOR_ICON_FILE_TYPE_AUDIO},
    {"flac", LDK_EDITOR_ICON_FILE_TYPE_AUDIO},
    {"scene", LDK_EDITOR_ICON_FILE_TYPE_SCENE},
    {"prefab", LDK_EDITOR_ICON_PREFAB},
    {"ldk", LDK_EDITOR_ICON_DATA_OBJECT},
    {"log", LDK_EDITOR_ICON_FILE_TYPE_LOG},
    {"tml", LDK_EDITOR_ICON_DATA_OBJECT},
    {"material", LDK_EDITOR_ICON_FILE_TYPE_MATERIAL},
    {"skybox", LDK_EDITOR_ICON_FILE_TYPE_SKYBOX},
    {"atlas", LDK_EDITOR_ICON_FILE_TYPE_ATLAS},
    {"json", LDK_EDITOR_ICON_DATA_OBJECT},
    {"mesh", LDK_EDITOR_ICON_FILE_TYPE_MESH},
    {"obj", LDK_EDITOR_ICON_OBJECT},
    {"fbx", LDK_EDITOR_ICON_OBJECT},
    {"gltf", LDK_EDITOR_ICON_OBJECT},
    {"glb", LDK_EDITOR_ICON_OBJECT},
    {"box", LDK_EDITOR_ICON_BOX},
};

static LDKEditorIcon s_project_explorer_file_icon_get(const XFSPath *path)
{
  XSlice extension;

  if (!path)
  {
    return LDK_EDITOR_ICON_FILE;
  }

  extension = x_fs_path_extension_as_slice(path);
  for (u32 i = 0; i < sizeof(s_project_explorer_file_icons) /
                          sizeof(s_project_explorer_file_icons[0]);
       i++)
  {
    if (x_slice_eq_ci(
            extension, x_slice(s_project_explorer_file_icons[i].extension)))
    {
      return s_project_explorer_file_icons[i].atlas_id;
    }
  }

  return LDK_EDITOR_ICON_FILE;
}

static void s_project_explorer_on_right_click(LDKUIContext *ui,
    ProjectExplorerState *state, const ProjectExplorerEntry *entry,
    bool is_directory, ProjectExplorerSurface surface);
static u32 s_project_explorer_rename_input_draw(LDKEditorContext *editor,
    ProjectExplorerState *state, LDKUIContext *ui, LDKUIId id, LDKUIRect rect);
static void s_project_explorer_path_drag_source(
    LDKUIContext *ui, const ProjectExplorerEntry *entry, LDKUIIcon icon);
static bool s_project_explorer_drop_commit(LDKEditorContext *editor,
    ProjectExplorerState *state, LDKUIContext *ui,
    const XFSPath *directory, bool read_only);
static bool s_project_explorer_rename_matches(ProjectExplorerState *state,
    const XFSPath *path, ProjectExplorerSurface surface)
{
  return state && path && state->rename_active &&
         state->context_target.surface == surface &&
         x_fs_path_compare(&state->context_target.path, path) == 0;
}

static bool s_project_explorer_initialize(ProjectExplorerState *state)
{
  if (state->expanded_paths == NULL)
  {
    state->expanded_paths =
        x_array_create(sizeof(XFSPath), PROJECT_EXPLORER_INITIAL_CAPACITY);
  }

  if (state->package_expanded_paths == NULL)
  {
    state->package_expanded_paths = x_array_create(
        sizeof(ProjectExplorerPackageExpandedPath),
        PROJECT_EXPLORER_INITIAL_CAPACITY);
  }

  if (state->stack == NULL)
  {
    state->stack = x_array_create(
        sizeof(ProjectExplorerNode), PROJECT_EXPLORER_INITIAL_CAPACITY);
  }

  bool cache_initialized =
      ldki_editor_file_explorer_directory_cache_initialize(
          &state->directory_cache);

  if (state->package_mounts == NULL)
  {
    state->package_mounts = x_array_create(
        sizeof(ProjectExplorerPackageMount), 8);
  }

  return state->expanded_paths != NULL &&
         state->package_expanded_paths != NULL && state->stack != NULL &&
         cache_initialized && state->package_mounts != NULL;
}

static i32 s_project_explorer_expanded_path_index(
    ProjectExplorerState *state, const XFSPath *path)
{
  for (u32 i = 0; i < x_array_count(state->expanded_paths); i++)
  {
    XFSPath *expanded_path = x_array_get(state->expanded_paths, i);
    if (x_fs_path_compare(expanded_path, path) == 0)
    {
      return (i32)i;
    }
  }

  return -1;
}

static i32 s_project_explorer_package_expanded_path_index(
    ProjectExplorerState *state, LDKPackage *package, const XFSPath *path)
{
  for (u32 i = 0; i < x_array_count(state->package_expanded_paths); ++i)
  {
    ProjectExplorerPackageExpandedPath *expanded =
        x_array_get(state->package_expanded_paths, i);
    if (expanded->package == package &&
        x_fs_path_compare(&expanded->path, path) == 0)
    {
      return (i32)i;
    }
  }

  return -1;
}

static void s_project_explorer_package_expanded_path_set(
    ProjectExplorerState *state, LDKPackage *package, const XFSPath *path,
    bool expanded)
{
  i32 index =
      s_project_explorer_package_expanded_path_index(state, package, path);
  if (expanded)
  {
    if (index < 0)
    {
      ProjectExplorerPackageExpandedPath value = {0};
      value.package = package;
      value.path = *path;
      x_array_add(state->package_expanded_paths, &value);
    }
  }
  else if (index >= 0)
  {
    x_array_delete_at(state->package_expanded_paths, (u32)index);
  }
}

static bool s_project_explorer_search_active(const ProjectExplorerState *state)
{
  return state->search.filter[0] &&
      strcmp(state->search.filter, state->directory_query) != 0;
}

static void s_project_explorer_search_clear(ProjectExplorerState *state)
{
  LDKUIId input_id = state->search.input_id;
  ldki_editor_search_reset(&state->search);
  state->search.input_id = input_id;
  memcpy(state->search.filter, state->directory_query,
      sizeof(state->search.filter));
  state->search_caret_reset = true;
  state->search_selection_visible = false;
  state->file_scroll = (LDKUIPoint){0};
}

static void s_project_explorer_search_directory_sync(ProjectExplorerState *state)
{
  XFSPath relative = {0};
  const char *path = NULL;
  if (state->selected_package >= 0)
  {
    path = state->selected_package_directory.buf;
  }
  else if (x_fs_path_compare(&state->root, &state->selected_directory) == 0)
  {
    path = "";
  }
  else if (x_fs_path_relative_to(
      &state->root, &state->selected_directory, &relative) > 0)
  {
    path = relative.buf;
  }

  /* Path queries are relative to the filesystem or package root. Use ./
   * as a local fallback rather than inserting a truncated path. */
  if (!path || strlen(path) + 2 > sizeof(state->directory_query) ||
      !strcmp(path, "..") || !strncmp(path, "../", 3) ||
      !strncmp(path, "..\\", 3))
    path = ".";

  size_t length = strlen(path);
  memset(state->directory_query, 0, sizeof(state->directory_query));
  for (size_t i = 0; i < length; ++i)
    state->directory_query[i] = path[i] == '\\' ? '/' : path[i];
  while (length && state->directory_query[length - 1] == '/') --length;
  state->directory_query[length++] = '/';
  state->directory_query[length] = 0;
  s_project_explorer_search_clear(state);
}

/* Avoid resolving every ancestor again when the field contains the current
 * directory or a filename appended to its displayed path. */
static const char *s_project_explorer_search_query(
    const ProjectExplorerState *state, const char *query)
{
  size_t length = strlen(state->directory_query);
  if (length && !strncmp(query, state->directory_query, length) &&
      !strpbrk(query + length, "/\\"))
    return query + length;
  return query;
}

static void s_project_explorer_package_mounts_clear(
    ProjectExplorerState *state)
{
  if (!state)
  {
    return;
  }

  ldki_editor_file_explorer_directory_cache_close(&state->directory_cache);

  if (!state->package_mounts)
  {
    state->selected_package = -1;
    memset(&state->selected_package_directory, 0,
        sizeof(state->selected_package_directory));
    s_project_explorer_search_directory_sync(state);
    return;
  }

  LDKAssetSource *asset_source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  for (u32 i = 0; i < x_array_count(state->package_mounts); ++i)
  {
    ProjectExplorerPackageMount *mount = x_array_get(state->package_mounts, i);
    if (asset_source && mount->asset_source_package)
    {
      ldk_asset_source_package_close(asset_source, mount->asset_source_package);
    }
    if (mount->package)
    {
      ldk_package_close(mount->package);
    }
  }
  x_array_clear(state->package_mounts);
  if (state->package_expanded_paths)
  {
    x_array_clear(state->package_expanded_paths);
  }
  state->selected_package = -1;
  memset(&state->selected_package_directory, 0,
      sizeof(state->selected_package_directory));
  state->directory_cache.asset_source_revision =
      asset_source ? asset_source->revision : 0;
  s_project_explorer_search_directory_sync(state);
}

static bool s_project_explorer_root_set(
    ProjectExplorerState *state, const char *root_path)
{
  if (root_path == NULL)
  {
    return false;
  }

  XFSPath root = {0};
  x_fs_path_set(&root, root_path);
  x_fs_path_normalize(&root);

  if (!x_fs_path_is_directory(&root))
  {
    return false;
  }

  if (state->root.length == 0 || x_fs_path_compare(&state->root, &root) != 0)
  {
    ldki_editor_file_explorer_thumbnail_cache_clear();
    s_project_explorer_package_mounts_clear(state);
    state->root = root;
    state->selected_directory = root;
    memset(&state->selected_file, 0, sizeof(state->selected_file));
    memset(&state->context_target, 0, sizeof(state->context_target));
    memset(&state->rename_input_rect, 0, sizeof(state->rename_input_rect));
    state->rename_input_id = 0;
    state->rename_buffer[0] = 0;
    state->rename_active = false;
    state->rename_focus_requested = false;
    state->rename_had_focus = false;
    x_array_clear(state->expanded_paths);
    state->last_click_ticks = 0;
    state->last_click_package = NULL;
    state->root_expanded = true;
    state->selected_package = -1;
    memset(&state->selected_package_directory, 0,
        sizeof(state->selected_package_directory));
    state->directory_cache.dirty = false;
    state->directory_cache.dirty_ticks = 0;
    s_project_explorer_search_directory_sync(state);

    LDKAssetSource *asset_source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
    state->directory_cache.asset_source_revision =
        asset_source ? asset_source->revision : 0;
  }

  ldki_editor_file_explorer_directory_cache_watch_open(
      &state->directory_cache, &state->root);

  return true;
}

static void s_project_explorer_directory_select(
    ProjectExplorerState *state, const XFSPath *path, bool expand)
{
  state->selected_directory = *path;
  state->selected_package = -1;
  memset(&state->selected_package_directory, 0,
      sizeof(state->selected_package_directory));
  memset(&state->selected_file, 0, sizeof(state->selected_file));
  state->last_click_ticks = 0;
  state->last_click_package = NULL;
  s_project_explorer_search_directory_sync(state);

  if (!expand)
  {
    return;
  }

  if (x_fs_path_compare(&state->root, path) == 0)
  {
    state->root_expanded = true;
    return;
  }

  if (s_project_explorer_expanded_path_index(state, path) < 0)
  {
    x_array_add(state->expanded_paths, (XFSPath *)path);
  }
}

static void s_project_explorer_update(
    LDKEditorContext *editor, const char *root_path)
{
  ProjectExplorerState *state = &s_project_explorer_state;
  XFSPath previous_root;
  bool previous_root_available;
  bool renderer_changed;
  bool changed = false;

  if (editor == NULL || state->last_update_frame == editor->ui.frame_index)
  {
    return;
  }

  state->last_update_frame = editor->ui.frame_index;
  ldki_editor_package_catalog_sync(editor);

  if (!s_project_explorer_initialize(state))
  {
    return;
  }

  previous_root = state->root;
  previous_root_available = state->root_available;
  renderer_changed =
      ldki_editor_file_explorer_thumbnail_renderer_changed(editor->renderer);

  state->root_available =
      root_path != NULL && s_project_explorer_root_set(state, root_path);

  /* Folder navigation, deletion, rename and project changes may invalidate
   * File Explorer's selection without passing through a file click. */
  if (editor->selected_material_file.length != 0 &&
      (state->selected_file.length == 0 ||
          x_fs_path_compare(&state->selected_file,
              &editor->selected_material_file) != 0))
  {
    editor->selected_material_asset = ldk_asset_material_null();
    editor->selected_material_file = (XFSPath){0};
    editor->selected_material_readonly = false;
  }

  if (state->root_available != previous_root_available ||
      (state->root_available &&
          x_fs_path_compare(&state->root, &previous_root) != 0))
  {
    changed = true;
  }

  if (state->root_available &&
      ldki_editor_file_explorer_directory_cache_update(
          &state->directory_cache, &state->root))
  {
    changed = true;
  }

  if (!renderer_changed &&
      ldki_editor_file_explorer_thumbnail_process())
  {
    changed = true;
  }

  if (renderer_changed || state->redraw_dirty)
  {
    changed = true;
  }

  state->redraw_dirty = false;

  if (changed)
  {
    ldki_editor_window_invalidate(editor, LDK_EDITOR_WINDOW_PROJECT_EXPLORER);
  }
}

void ldki_editor_file_explorer_update(LDKEditorContext *editor)
{
  const char *root_path = NULL;

  if (editor == NULL)
  {
    return;
  }

  if (editor->project.loaded && editor->project.run_root_path.length)
  {
    root_path = editor->project.run_root_path.buf;
  }
  else if (editor->engine_runtree.length > 0)
  {
    root_path = editor->engine_runtree.buf;
  }

  s_project_explorer_update(editor, root_path);
}

void ldki_editor_file_explorer_package_mounts_clear(void)
{
  s_project_explorer_package_mounts_clear(&s_project_explorer_state);
  s_project_explorer_state.redraw_dirty = true;
}

void ldki_editor_file_explorer_focus_runtree(LDKEditorContext *editor)
{
  ProjectExplorerState *state = &s_project_explorer_state;

  if (editor == NULL || !editor->project.loaded ||
      !s_project_explorer_initialize(state) ||
      !s_project_explorer_root_set(state, editor->project.run_root_path.buf))
  {
    return;
  }

  s_project_explorer_directory_select(state, &state->root, true);
  state->tree_scroll = (LDKUIPoint){0};
  state->file_scroll = (LDKUIPoint){0};
  state->redraw_dirty = true;
}

bool ldki_editor_file_explorer_package_mount(
    LDKEditorContext *editor, const XFSPath *package_path)
{
  ProjectExplorerState *state = &s_project_explorer_state;
  if (!editor || !package_path || !x_fs_path_is_file(package_path) ||
      !s_project_explorer_initialize(state))
  {
    return false;
  }

  if (editor->project.loaded &&
      !s_project_explorer_root_set(state, editor->project.run_root_path.buf))
  {
    return false;
  }

  XFSPath normalized = *package_path;
  x_fs_path_normalize(&normalized);
  for (u32 i = 0; i < x_array_count(state->package_mounts); ++i)
  {
    ProjectExplorerPackageMount *existing =
        x_array_get(state->package_mounts, i);
    if (x_fs_path_compare(&existing->path, &normalized) == 0)
    {
      memset(&state->selected_file, 0, sizeof(state->selected_file));
      state->last_click_ticks = 0;
      state->last_click_package = NULL;
      state->selected_package = (i32)i;
      memset(&state->selected_package_directory, 0,
          sizeof(state->selected_package_directory));
      s_project_explorer_search_directory_sync(state);
      state->redraw_dirty = true;
      return true;
    }
  }

  LDKPackage *package = ldk_package_open(normalized.buf);
  if (!package) return false;

  LDKAssetSource *asset_source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetSourcePackage *source_package = asset_source
      ? ldk_asset_source_package_open(asset_source, normalized.buf) : NULL;
  if (asset_source && !source_package)
  {
    ldk_package_close(package);
    return false;
  }

  ProjectExplorerPackageMount mount = {0};
  mount.path = normalized;
  mount.package = package;
  mount.asset_source_package = source_package;
  x_fs_path_basename(&normalized, &mount.name);
  if (x_array_add(state->package_mounts, &mount) != 0)
  {
    if (source_package) ldk_asset_source_package_close(asset_source, source_package);
    ldk_package_close(package);
    return false;
  }

  state->last_click_ticks = 0;
  state->last_click_package = NULL;
  state->selected_package = (i32)x_array_count(state->package_mounts) - 1;
  memset(&state->selected_package_directory, 0,
      sizeof(state->selected_package_directory));
  memset(&state->selected_file, 0, sizeof(state->selected_file));
  s_project_explorer_search_directory_sync(state);
  state->redraw_dirty = true;
  return true;
}

bool ldki_editor_file_explorer_reveal_asset(
    LDKEditorContext *editor, const char *asset_path)
{
  ProjectExplorerState *state = &s_project_explorer_state;
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetSourceFile file;
  XFSPath path = {0};
  XFSPath directory = {0};
  LDKPackage *package = NULL;

  if (!editor || !editor->project.loaded ||
      !s_project_explorer_initialize(state) ||
      !s_project_explorer_root_set(state, editor->project.run_root_path.buf) ||
      !ldk_asset_source_find(source, asset_path, &file))
  {
    return false;
  }

  if (file.origin == LDK_ASSET_SOURCE_ORIGIN_PACKAGE)
  {
    const XFSPath *package_path = ldk_asset_source_package_path_get(
        source, file.location.package.package);
    if (!package_path ||
        !ldki_editor_file_explorer_package_mount(editor, package_path))
    {
      return false;
    }
    ProjectExplorerPackageMount *mount =
        x_array_get(state->package_mounts, (u32)state->selected_package);
    package = mount->package;
    if (!x_fs_path_set(&path,
            ldk_package_entry_get_path(file.location.package.entry))) return false;
    x_fs_path_dirname(&path, &directory);
    x_smallstr_from_cstr(&state->selected_package_directory, directory.buf);
    s_project_explorer_search_directory_sync(state);
    XFSPath ancestor = directory;
    for (;;)
    {
      s_project_explorer_package_expanded_path_set(state, package, &ancestor, true);
      if (ancestor.length == 0) break;
      XFSPath parent = {0};
      x_fs_path_dirname(&ancestor, &parent);
      ancestor = parent;
    }
  }
  else
  {
    path = file.location.filesystem_path;
    x_fs_path_dirname(&path, &directory);
    s_project_explorer_directory_select(state, &directory, true);
    XFSPath ancestor = directory;
    while (x_fs_path_compare(&ancestor, &state->root) != 0)
    {
      if (s_project_explorer_expanded_path_index(state, &ancestor) < 0)
        x_array_add(state->expanded_paths, &ancestor);
      XFSPath parent = {0};
      if (!x_fs_path_dirname(&ancestor, &parent) ||
          x_fs_path_compare(&ancestor, &parent) == 0) break;
      ancestor = parent;
    }
    state->root_expanded = true;
  }

  state->selected_file = path;
  state->last_click_package = package;
  state->last_click_ticks = 0;
  state->file_scroll = (LDKUIPoint){0};
  state->reveal_scroll_pending = true;
  state->redraw_dirty = true;
  return ldki_editor_window_activate(LDK_EDITOR_WINDOW_PROJECT_EXPLORER);
}

static bool s_project_explorer_rect_visible(LDKUIRect rect, LDKUIRect clip)
{
  return rect.w > 0.0f && rect.h > 0.0f &&
         rect.x < clip.x + clip.w && rect.x + rect.w > clip.x &&
         rect.y < clip.y + clip.h && rect.y + rect.h > clip.y;
}

static bool s_project_explorer_rect_button_down(
    LDKUIContext *ui, LDKUIRect rect, LDKMouseButton button)
{
  LDKMouseState *mouse;
  LDKPoint cursor;

  if (!ui || !ui->mouse)
  {
    return false;
  }

  mouse = (LDKMouseState *)ui->mouse;
  cursor = ldk_os_mouse_cursor(mouse);
  return ldk_os_mouse_button_down(mouse, button) &&
         ldk_rectf_contains(&rect, (float)cursor.x, (float)cursor.y);
}

static bool s_project_explorer_rect_button_up(
    LDKUIContext *ui, LDKUIRect rect, LDKMouseButton button)
{
  LDKMouseState *mouse;
  LDKPoint cursor;

  if (!ui || !ui->mouse)
  {
    return false;
  }

  mouse = (LDKMouseState *)ui->mouse;
  cursor = ldk_os_mouse_cursor(mouse);
  return ldk_os_mouse_button_up(mouse, button) &&
         ldk_rectf_contains(&rect, (float)cursor.x, (float)cursor.y);
}

static bool s_project_explorer_icon_valid(LDKUIIcon icon)
{
  return icon.texture != 0 && icon.uv.w > 0.0f && icon.uv.h > 0.0f &&
         icon.size.w > 0.0f && icon.size.h > 0.0f;
}

static LDKUIRect s_project_explorer_tree_rename_rect(LDKUIContext *ui,
    LDKUIRect row_rect, const ProjectExplorerNode *node, LDKUIIcon folder_icon,
    bool expanded)
{
  LDKUIIcon chevron =
      ui->theme.icons[expanded ? LDK_UI_THEME_ICON_TREE_NODE_EXPANDED
                               : LDK_UI_THEME_ICON_TREE_NODE_COLLAPSED];
  float chevron_width = s_project_explorer_icon_valid(chevron)
                            ? chevron.size.w
                            : LDK_UI_TREE_NODE_CHEVRON_WIDTH;
  float input_x = row_rect.x +
                  (float)node->depth * LDK_UI_TREE_NODE_INDENT_WIDTH +
                  chevron_width + LDK_UI_DEFAULT_SPACING;

  if (s_project_explorer_icon_valid(folder_icon))
  {
    input_x += folder_icon.size.w + LDK_UI_DEFAULT_SPACING;
  }

  LDKUIRect input_rect = row_rect;
  input_rect.x = input_x;
  input_rect.w = row_rect.x + row_rect.w - input_x;
  if (input_rect.w < 0.0f)
  {
    input_rect.w = 0.0f;
  }

  return input_rect;
}

static bool s_project_explorer_tree_node(LDKEditorContext *editor,
    ProjectExplorerState *state, LDKUIContext *ui,
    const ProjectExplorerNode *node, LDKUIIcon folder_icon)
{
  i32 expanded_index =
      node->root ? -1
                 : s_project_explorer_expanded_path_index(state, &node->path);
  bool was_expanded = node->root ? state->root_expanded : expanded_index >= 0;
  u32 flags = 0;

  if (x_fs_path_compare(&state->selected_directory, &node->path) == 0)
  {
    flags |= LDK_UI_TREE_NODE_SELECTED;
  }

  bool renaming = s_project_explorer_rename_matches(
      state, &node->path, PROJECT_EXPLORER_SURFACE_TREE);
  if (renaming)
  {
    ldk_ui_set_next_width(ui, ldk_ui_fill());
  }

  u32 result = ldk_ui_tree_node_ex(ui, renaming ? "" : node->name.buf,
      folder_icon, was_expanded, node->depth, flags);
  LDKUIRect row_rect = ldk_ui_last_bounding_rect(ui);
  LDKUIId node_id = ui->last_id;
  bool expanded = was_expanded;

  if (!renaming)
  {
    ProjectExplorerEntry drag_entry = {0};
    drag_entry.path = node->path;
    drag_entry.is_directory = true;
    s_project_explorer_path_drag_source(ui, &drag_entry, folder_icon);

    if (s_project_explorer_rect_button_up(
            ui, row_rect, LDK_MOUSE_BUTTON_LEFT))
    {
      (void)s_project_explorer_drop_commit(
          editor, state, ui, &node->path, false);
    }
  }

  if (renaming)
  {
    LDKUIRect input_rect = s_project_explorer_tree_rename_rect(
        ui, row_rect, node, folder_icon, was_expanded);
    s_project_explorer_rename_input_draw(editor, state, ui,
        node_id ^ PROJECT_EXPLORER_TREE_RENAME_INPUT_ID, input_rect);
  }
  else if (s_project_explorer_rect_button_down(
               ui, row_rect, LDK_MOUSE_BUTTON_RIGHT))
  {
    ProjectExplorerEntry entry = {0};
    entry.path = node->path;
    entry.name = node->name;
    s_project_explorer_on_right_click(
        ui, state, &entry, true, PROJECT_EXPLORER_SURFACE_TREE);
  }

  if (renaming)
  {
    return was_expanded;
  }

  if (result & LDK_UI_TREE_NODE_RESULT_CLICKED)
  {
    s_project_explorer_directory_select(state, &node->path, false);
  }

  if (result & LDK_UI_TREE_NODE_RESULT_TOGGLED)
  {
    expanded = !was_expanded;
  }

  if (expanded == was_expanded)
  {
    return expanded;
  }

  s_project_explorer_directory_select(state, &node->path, false);

  if (node->root)
  {
    state->root_expanded = expanded;
  }
  else if (expanded)
  {
    x_array_add(state->expanded_paths, (ProjectExplorerNode *)&node->path);
  }
  else
  {
    x_array_delete_at(state->expanded_paths, (u32)expanded_index);
  }

  return expanded;
}

static bool s_project_explorer_package_tree_node(
    LDKEditorContext *editor, ProjectExplorerState *state, LDKUIContext *ui,
    const ProjectExplorerNode *node, LDKUIIcon icon)
{
  ProjectExplorerPackageMount *mount =
      x_array_get(state->package_mounts, node->package_index);
  bool was_expanded = s_project_explorer_package_expanded_path_index(
          state, mount->package, &node->path) >= 0;
  u32 flags = 0;

  if (state->selected_package == (i32)node->package_index &&
      strcmp(state->selected_package_directory.buf, node->path.buf) == 0)
  {
    flags |= LDK_UI_TREE_NODE_SELECTED;
  }

  u32 result = ldk_ui_tree_node_ex(
      ui, node->name.buf, icon, was_expanded, node->depth, flags);
  LDKUIRect row_rect = ldk_ui_last_bounding_rect(ui);
  bool expanded = was_expanded;

  if (s_project_explorer_rect_button_up(
          ui, row_rect, LDK_MOUSE_BUTTON_LEFT))
  {
    (void)s_project_explorer_drop_commit(
        editor, state, ui, &node->path, true);
  }

  if (result & LDK_UI_TREE_NODE_RESULT_CLICKED)
  {
    state->last_click_ticks = 0;
    state->last_click_package = NULL;
    state->selected_package = (i32)node->package_index;
    x_smallstr_from_cstr(&state->selected_package_directory, node->path.buf);
    s_project_explorer_search_directory_sync(state);
    memset(&state->selected_file, 0, sizeof(state->selected_file));
  }

  if (result & LDK_UI_TREE_NODE_RESULT_TOGGLED)
  {
    expanded = !was_expanded;
  }

  if (expanded != was_expanded)
  {
    s_project_explorer_package_expanded_path_set(
        state, mount->package, &node->path, expanded);
  }

  return expanded;
}

static void s_project_explorer_tree_draw(LDKEditorContext *editor,
    ProjectExplorerState *state, LDKUIContext *ui, LDKUIIcon folder_icon)
{
  state->tree_scroll = ldk_ui_begin_scrollview(
      ui, state->tree_scroll, LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED);

  x_array_clear(state->stack);

  ProjectExplorerNode root_node = {0};
  root_node.path = state->root;
  x_fs_path_basename(&state->root, &root_node.name);
  if (root_node.name.length == 0)
  {
    x_smallstr_from_cstr(&root_node.name, x_fs_path_cstr(&state->root));
  }
  root_node.root = true;
  x_array_add(state->stack, &root_node);

  while (x_array_count(state->stack) > 0)
  {
    u32 stack_index = x_array_count(state->stack) - 1;
    ProjectExplorerNode *node_ptr = x_array_get(state->stack, stack_index);
    ProjectExplorerNode node = *node_ptr;
    x_array_delete_at(state->stack, stack_index);

    if (!s_project_explorer_tree_node(editor, state, ui, &node, folder_icon))
    {
      continue;
    }

    ProjectExplorerDirectorySnapshot *snapshot =
        ldki_editor_file_explorer_directory_snapshot_get(
            &state->directory_cache, &node.path, NULL);
    if (!snapshot)
    {
      continue;
    }

    for (u32 i = x_array_count(snapshot->dirs); i > 0; i--)
    {
      ProjectExplorerEntry *entry = x_array_get(snapshot->dirs, i - 1);
      ProjectExplorerNode child = {0};
      child.path = entry->path;
      child.name = entry->name;
      child.depth = node.depth + 1;
      x_array_add(state->stack, &child);
    }
  }

  for (u32 i = 0; i < x_array_count(state->package_mounts); ++i)
  {
    ProjectExplorerPackageMount *mount = x_array_get(state->package_mounts, i);
    LDKUIIcon package_icon = folder_icon;
    package_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_BOX];

    x_array_clear(state->stack);
    ProjectExplorerNode package_root = {0};
    package_root.name = mount->name;
    package_root.package_index = i;
    package_root.package_backed = true;
    package_root.root = true;
    x_array_add(state->stack, &package_root);

    while (x_array_count(state->stack) > 0)
    {
      u32 stack_index = x_array_count(state->stack) - 1;
      ProjectExplorerNode *node_ptr = x_array_get(state->stack, stack_index);
      ProjectExplorerNode node = *node_ptr;
      x_array_delete_at(state->stack, stack_index);

      LDKUIIcon node_icon = node.root ? package_icon : folder_icon;
      if (!s_project_explorer_package_tree_node(
              editor, state, ui, &node, node_icon))
      {
        continue;
      }

      ProjectExplorerDirectorySnapshot *snapshot =
          ldki_editor_file_explorer_directory_snapshot_get(
              &state->directory_cache, &node.path, mount->package);
      if (!snapshot)
      {
        continue;
      }

      for (u32 d = x_array_count(snapshot->dirs); d > 0; --d)
      {
        ProjectExplorerEntry *entry = x_array_get(snapshot->dirs, d - 1);
        ProjectExplorerNode child = {0};
        child.path = entry->path;
        child.name = entry->name;
        child.depth = node.depth + 1;
        child.package_index = i;
        child.package_backed = true;
        x_array_add(state->stack, &child);
      }
    }
  }

  ldk_ui_spacer(ui);
  ldk_ui_end_scrollview(ui);
}

static ProjectExplorerEntry *s_project_explorer_entry_get(
    XArray *dirs, XArray *files, u32 index, bool *is_directory)
{
  u32 directory_count = x_array_count(dirs);
  *is_directory = index < directory_count;

  if (*is_directory)
  {
    return x_array_get(dirs, index);
  }

  return x_array_get(files, index - directory_count);
}

/* Files with .tml are not necessarily materials. Let the existing material
 * loader validate their root node before changing the Inspector selection. */
static void s_project_explorer_material_inspect(
    LDKEditorContext *editor, const ProjectExplorerEntry *entry)
{
  XFSPath relative = {0};
  const char *logical = NULL;
  LDKAssetManager *assets;
  LDKAssetSource *source;
  LDKAssetSourceFile file = {0};
  LDKMaterialIOContext context = {0};
  LDKMaterialIOResult result = {0};
  LDKAssetMaterial material;

  if (!editor)
  {
    return;
  }

  editor->selected_material_asset = ldk_asset_material_null();
  editor->selected_material_file = (XFSPath){0};
  editor->selected_material_readonly = false;

  if (!entry || entry->is_directory)
  {
    return;
  }

  XSlice extension = x_fs_path_extension_as_slice(&entry->path);
  if (!x_slice_eq_ci(extension, x_slice("tml")) &&
      !x_slice_eq_ci(extension, x_slice("material")))
  {
    return;
  }

  if (entry->package_backed)
  {
    logical = entry->asset_path.buf;
  }
  else if (x_fs_path_relative_to(
               editor->project.loaded ? &editor->project.run_root_path
                                      : &editor->engine_runtree,
               &entry->path, &relative) > 0)
  {
    logical = relative.buf;
  }

  assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  if (!logical || !logical[0] || !assets || !source ||
      !ldk_asset_source_find(source, logical, &file))
  {
    return;
  }

  context.assets = assets;
  material = ldk_asset_manager_material_load_shared(
      &context, logical, &result);
  const LDKAssetMaterialData *data =
      ldk_asset_manager_material_get_const(assets, material);
  if (!data || data->is_missing)
  {
    return;
  }

  editor->selected_material_asset = material;
  editor->selected_material_file = entry->path;
  editor->selected_material_readonly = entry->package_backed ||
      file.origin != LDK_ASSET_SOURCE_ORIGIN_FILESYSTEM;
  editor->selected_entity = x_handle_null();
  editor->selected_system_id = 0;
  editor->scene_properties_selected = false;
}

static void s_project_explorer_on_file_double_click(
    LDKEditorContext *editor, const ProjectExplorerEntry *entry)
{
  if (!editor || !entry)
  {
    return;
  }

  XSlice extension = x_fs_path_extension_as_slice(&entry->path);
  if (x_slice_eq_ci(extension, x_slice("box")))
  {
    if (!ldki_editor_file_explorer_package_mount(editor, &entry->path))
    {
      ldki_editor_log_error(editor, "Failed to mount package.");
    }
  }
  else if (ldki_editor_scene_path_is_scene(&entry->path))
  {
    ldki_editor_scene_load(editor, &entry->path);
  }
  else if (x_slice_eq_ci(extension, x_slice("script")))
  {
    LDKAssetPath path = {0};
    if (!editor->project.loaded)
    {
      ldki_editor_log_error(editor, "Open a project to edit scripts.");
    }
    else if (entry->package_backed)
    {
      if (entry->asset_path.length)
        ldki_editor_schematics_open(editor, entry->asset_path.buf);
    }
    else if (ldki_editor_asset_path_validate(editor, &entry->path, "Script",
                 "Choose a .script inside the project runtree.", &path))
    {
      ldki_editor_schematics_open(editor, path.buf);
    }
  }
  else if (x_slice_eq_ci(extension, x_slice("prefab")))
  {
    XFSPath relative = {0};
    LDKAssetPath asset_path = {0};
    const char *logical = NULL;
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);

    if (editor->project.loaded)
    {
      /* Package entries already carry a logical path, not a physical file. */
      XFSPath selected = {0};
      LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
      LDKAssetPath physical_logical = {0};
      if ((entry->package_backed
              ? x_fs_path_set(&selected, entry->asset_path.buf)
              : source && ldk_asset_source_path_from_filesystem(
                    source, &entry->path, &physical_logical) &&
                  x_fs_path_set(&selected, physical_logical.buf)) &&
          ldki_editor_asset_path_validate(editor, &selected, "Prefab",
              "Choose a prefab inside the project's runtree or a mounted box.",
              &asset_path))
      {
        logical = asset_path.buf;
      }
    }
    else if (entry->package_backed)
    {
      logical = entry->asset_path.buf[0] ? entry->asset_path.buf : NULL;
    }
    else if (x_fs_path_relative_to(&editor->engine_runtree,
                 &entry->path, &relative) > 0)
    {
      logical = relative.buf;
    }

    if ((editor->editor_state != LDK_EDITOR_STATE_STOPED &&
            !ldki_editor_scene_entities_can_edit(editor)) || !assets ||
        !logical)
    {
      ldki_editor_log_error(editor, "Prefab cannot be instantiated here.");
    }
    else
    {
      LDKAssetPrefab prefab =
          ldk_asset_manager_prefab_load_shared(assets, logical);
      LDKEntity root = x_handle_is_null(prefab.h)
          ? x_handle_null() : ldk_ecs_prefab_instantiate(prefab);
      if (x_handle_is_null(root))
      {
        ldki_editor_log_error(editor, "Failed to instantiate prefab.");
      }
      else
      {
        ldki_editor_entity_required_systems_add(editor, root, 0u, true);
        editor->selected_entity = root;
        editor->selected_system_id = 0;
        editor->scene_properties_selected = false;
        ldki_editor_log_info(editor, "Prefab instantiated.");
      }
    }
  }
  else if (x_slice_eq_ci(extension, x_slice("atlas")))
  {
    /* Package-backed entries are metadata-only and cannot be saved in-place. */
    XFSPath relative = {0};
    bool read_only = entry->package_backed ||
        !x_fs_path_is_file(&entry->path);
    const char *logical = NULL;
    if (read_only)
    {
      logical = entry->asset_path.buf[0] ?
          entry->asset_path.buf : entry->path.buf;
    }
    else if (x_fs_path_relative_to(
            editor->project.loaded ? &editor->project.run_root_path :
            &editor->engine_runtree, &entry->path, &relative) > 0)
    {
      logical = relative.buf;
    }
    if (!logical || !ldki_editor_texture_atlas_open(
            editor, entry->path.buf, logical, read_only))
    {
      ldki_editor_log_error(editor, "Failed to open texture atlas.");
    }
  }
  else
  {
    ldki_editor_file_explorer_file_open(editor, &entry->path);
  }
}

static bool s_project_explorer_entry_double_click(
    ProjectExplorerState *state, const ProjectExplorerEntry *entry)
{
  u64 now;
  bool same_entry;
  bool double_click;

  if (state == NULL || entry == NULL)
  {
    return false;
  }

  now = ldk_os_time_ticks_get();
  same_entry = state->selected_file.length != 0 &&
               state->last_click_package == entry->package &&
               x_fs_path_compare(&state->selected_file, &entry->path) == 0;
  double_click =
      same_entry && state->last_click_ticks != 0 &&
      ldk_os_time_ticks_interval_get_seconds(state->last_click_ticks, now) <=
          PROJECT_EXPLORER_DOUBLE_CLICK_SECONDS;

  state->selected_file = entry->path;
  state->last_click_package = entry->package;
  state->last_click_ticks = double_click ? 0 : now;
  return double_click;
}

static void s_project_explorer_entry_activate(LDKEditorContext *editor,
    ProjectExplorerState *state, const ProjectExplorerEntry *entry,
    bool is_directory, bool force)
{
  bool activate = false;

  if (editor == NULL || state == NULL || entry == NULL)
  {
    return;
  }

  if (is_directory)
  {
    activate = force || editor->file_explorer_open_folders_single_click ||
               s_project_explorer_entry_double_click(state, entry);
    if (!activate)
    {
      return;
    }

    if (entry->package_backed)
    {
      x_smallstr_from_cstr(
          &state->selected_package_directory, entry->path.buf);
      s_project_explorer_search_directory_sync(state);
      memset(&state->selected_file, 0, sizeof(state->selected_file));
      state->last_click_ticks = 0;
      state->last_click_package = NULL;
    }
    else
    {
      s_project_explorer_directory_select(state, &entry->path, true);
    }
    return;
  }

  bool double_click = s_project_explorer_entry_double_click(state, entry);
  if (force) state->last_click_ticks = 0;
  s_project_explorer_material_inspect(editor, entry);
  if (force || double_click)
  {
    s_project_explorer_on_file_double_click(editor, entry);
  }
}

static void s_project_explorer_on_right_click(LDKUIContext *ui,
    ProjectExplorerState *state, const ProjectExplorerEntry *entry,
    bool is_directory, ProjectExplorerSurface surface)
{
  LDKPoint cursor;
  LDKUIPoint position;

  if (!ui || !ui->mouse || !state || !entry || state->rename_active)
  {
    return;
  }

  state->context_target.path = entry->path;
  state->context_target.is_directory = is_directory;
  state->context_target.surface = surface;
  state->last_click_ticks = 0;
  state->last_click_package = NULL;

  cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
  position.x = (float)cursor.x;
  position.y = (float)cursor.y;

  ldk_ui_close_all_popups(ui);
  ldk_ui_open_popup_at(ui, PROJECT_EXPLORER_CONTEXT_POPUP_ID, position);
}

static void s_project_explorer_rename_end(ProjectExplorerState *state)
{
  if (!state)
  {
    return;
  }

  state->rename_active = false;
  state->rename_focus_requested = false;
  state->rename_had_focus = false;
  state->rename_input_id = 0;
  memset(&state->rename_input_rect, 0, sizeof(state->rename_input_rect));
  state->rename_buffer[0] = 0;
}

static bool s_project_explorer_rename_commit(
    LDKEditorContext *editor, ProjectExplorerState *state)
{
  XFSPath old_path;
  XFSPath renamed = {0};

  if (!editor || !state || !state->rename_active)
  {
    return false;
  }

  old_path = state->context_target.path;
  ProjectExplorerRenameResult result = ldki_editor_file_explorer_path_rename(
      editor, &old_path, state->context_target.is_directory,
      state->rename_buffer, &renamed);
  if (result != PROJECT_EXPLORER_RENAME_SUCCESS)
  {
    if (result == PROJECT_EXPLORER_RENAME_PATH_FAILED)
    {
      state->rename_focus_requested = true;
      state->rename_had_focus = false;
    }
    return false;
  }

  state->context_target.path = renamed;

  if (state->context_target.is_directory)
  {
    s_project_explorer_directory_select(state, &renamed, false);
    x_array_clear(state->expanded_paths);
  }
  else if (x_fs_path_compare(&state->selected_file, &old_path) == 0)
  {
    state->selected_file = renamed;
    ProjectExplorerEntry selected = {.path = renamed};
    s_project_explorer_material_inspect(editor, &selected);
  }

  ldki_editor_file_explorer_directory_cache_dirty(&state->directory_cache);
  s_project_explorer_rename_end(state);
  return true;
}

static void s_project_explorer_rename_begin(ProjectExplorerState *state)
{
  XFSPath basename = {0};

  if (!state || x_fs_path_basename(&state->context_target.path, &basename) == 0)
  {
    return;
  }

  snprintf(
      state->rename_buffer, sizeof(state->rename_buffer), "%s", basename.buf);
  state->rename_active = true;
  state->rename_focus_requested = true;
  state->rename_had_focus = false;
  state->rename_input_id = 0;
  memset(&state->rename_input_rect, 0, sizeof(state->rename_input_rect));
}

static void s_project_explorer_rename_input_prepare(
    ProjectExplorerState *state, LDKUIContext *ui)
{
  if (state->rename_focus_requested)
  {
    ldk_ui_set_next_focus(ui);
    state->rename_focus_requested = false;
  }
}

static u32 s_project_explorer_rename_input_finish(LDKEditorContext *editor,
    ProjectExplorerState *state, LDKUIContext *ui, LDKUIId id, LDKUIRect rect,
    u32 result)
{
  state->rename_input_id = id;
  state->rename_input_rect = rect;

  if (ui->focused_id == id)
  {
    state->rename_had_focus = true;
  }

  if ((result & LDK_UI_INPUT_BOX_CANCELED) != 0)
  {
    s_project_explorer_rename_end(state);
  }
  else if ((result & LDK_UI_INPUT_BOX_COMMITTED) != 0)
  {
    s_project_explorer_rename_commit(editor, state);
  }

  return result;
}

static u32 s_project_explorer_rename_input_draw(LDKEditorContext *editor,
    ProjectExplorerState *state, LDKUIContext *ui, LDKUIId id, LDKUIRect rect)
{
  if (!editor || !state || !ui || !state->rename_active)
  {
    return LDK_UI_INPUT_BOX_NONE;
  }

  s_project_explorer_rename_input_prepare(state, ui);
  u32 result = ldk_ui_widget_input_label(
      ui, id, state->rename_buffer, (u32)sizeof(state->rename_buffer), rect);
  return s_project_explorer_rename_input_finish(
      editor, state, ui, id, rect, result);
}

static u32 s_project_explorer_rename_input_layout_draw(
    LDKEditorContext *editor, ProjectExplorerState *state, LDKUIContext *ui)
{
  if (!editor || !state || !ui || !state->rename_active)
  {
    return LDK_UI_INPUT_BOX_NONE;
  }

  s_project_explorer_rename_input_prepare(state, ui);
  u32 result = ldk_ui_input_label(
      ui, state->rename_buffer, (u32)sizeof(state->rename_buffer));
  return s_project_explorer_rename_input_finish(
      editor, state, ui, ui->last_id, ldk_ui_last_bounding_rect(ui), result);
}

static void s_project_explorer_rename_before_draw(
    LDKEditorContext *editor, ProjectExplorerState *state, LDKUIContext *ui)
{
  if (!editor || !state || !ui || !state->rename_active ||
      !state->rename_had_focus)
  {
    return;
  }

  bool focus_lost = ui->focused_id != state->rename_input_id;
  bool clicked_outside = false;

  if (ui->mouse && ldk_os_mouse_button_down(
                       (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
    clicked_outside = !ldk_rectf_contains(
        &state->rename_input_rect, (float)cursor.x, (float)cursor.y);
  }

  if (focus_lost || clicked_outside)
  {
    s_project_explorer_rename_commit(editor, state);
  }
}

static bool s_project_explorer_entity_payload_parse(
    const XSmallstr *payload, LDKEntity *out_entity)
{
  LDKEntity entity = x_handle_null();

  if (!payload || !out_entity ||
      sscanf(payload->buf, "%" SCNu32 ":%" SCNu32,
          &entity.index, &entity.version) != 2)
  {
    return false;
  }
  *out_entity = entity;
  return true;
}

static bool s_project_explorer_drop_commit(LDKEditorContext *editor,
    ProjectExplorerState *state, LDKUIContext *ui,
    const XFSPath *directory, bool read_only)
{
  XSmallstr payload = {0};
  u32 type = 0;

  if (!editor || !state || !ui || !directory ||
      !ldk_ui_drag_n_drop_payload_get_and_remove(&type, &payload))
  {
    return false;
  }
  if (read_only)
  {
    ldki_editor_log_error(editor, "Package contents are read-only.");
    return true;
  }
  if (!x_fs_path_is_directory(directory))
  {
    ldki_editor_log_error(editor, "The drop target is not a directory.");
    return true;
  }
  if (!ldki_editor_file_explorer_path_is_within(&state->root, directory))
  {
    ldki_editor_log_error(
        editor, "The drop target is outside the explorer root.");
    return true;
  }

  if (type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_ENTITY)
  {
    LDKEntity entity = x_handle_null();
    XFSPath prefab_path = {0};

    if (!editor->project.loaded ||
        editor->editor_state != LDK_EDITOR_STATE_STOPED)
    {
      ldki_editor_log_error(editor,
          "Prefabs can only be created while editing a project scene.");
      return true;
    }
    if (!s_project_explorer_entity_payload_parse(&payload, &entity))
    {
      ldki_editor_log_error(editor, "Invalid entity drag payload.");
      return true;
    }
    if (!ldki_editor_file_explorer_prefab_create(editor, directory, entity,
            &prefab_path))
    {
      return true;
    }

    ldki_editor_file_explorer_directory_cache_dirty(&state->directory_cache);
    state->selected_file = prefab_path;
    state->last_click_package = NULL;
    ldki_editor_log_info(editor, "Prefab created.");
    return true;
  }

  if (type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_FILE_PATH)
  {
    XFSPath destination = {0};
    bool is_directory;

    if (!ldki_editor_file_explorer_path_move(editor, &state->root, directory,
            payload.buf, &destination, &is_directory))
    {
      return true;
    }
    if (is_directory)
    {
      x_array_clear(state->expanded_paths);
    }
    s_project_explorer_directory_select(state, directory, true);
    ldki_editor_file_explorer_directory_cache_dirty(&state->directory_cache);
    state->selected_file = destination;
    state->last_click_package = NULL;
    ldki_editor_log_info(editor, "File moved.");
    return true;
  }

  return true;
}

static bool s_project_explorer_create_directory(
    LDKEditorContext *editor, ProjectExplorerState *state)
{
  XFSPath parent;
  XFSPath created = {0};
  (void)editor;

  if (state == NULL || !state->context_target.is_directory)
  {
    return false;
  }

  parent = state->context_target.path;
  if (!ldki_editor_file_explorer_directory_create(&parent, &created))
  {
    return false;
  }

  s_project_explorer_directory_select(state, &parent, true);
  ldki_editor_file_explorer_directory_cache_dirty(&state->directory_cache);
  state->context_target.path = created;
  state->context_target.is_directory = true;
  state->context_target.surface = PROJECT_EXPLORER_SURFACE_FILES;
  s_project_explorer_rename_begin(state);
  return true;
}

static bool s_project_explorer_create_scene(
    LDKEditorContext *editor, ProjectExplorerState *state)
{
  XFSPath parent;
  XFSPath created = {0};

  if (editor == NULL || state == NULL || !state->context_target.is_directory)
  {
    return false;
  }

  parent = state->context_target.path;
  if (!ldki_editor_file_explorer_scene_create(editor, &parent, &created))
  {
    return false;
  }

  s_project_explorer_directory_select(state, &parent, true);
  ldki_editor_file_explorer_directory_cache_dirty(&state->directory_cache);
  state->selected_file = created;
  state->context_target.path = created;
  state->context_target.is_directory = false;
  state->context_target.surface = PROJECT_EXPLORER_SURFACE_FILES;
  s_project_explorer_rename_begin(state);
  return true;
}

static bool s_project_explorer_create_material(
    LDKEditorContext *editor, ProjectExplorerState *state)
{
  XFSPath parent;
  XFSPath created = {0};

  if (editor == NULL || state == NULL || !state->context_target.is_directory)
  {
    return false;
  }

  parent = state->context_target.path;
  if (!ldki_editor_file_explorer_material_create(editor, &parent, &created))
  {
    return false;
  }

  s_project_explorer_directory_select(state, &parent, true);
  ldki_editor_file_explorer_directory_cache_dirty(&state->directory_cache);
  state->selected_file = created;
  ProjectExplorerEntry selected = {.path = created};
  s_project_explorer_material_inspect(editor, &selected);
  state->context_target.path = created;
  state->context_target.is_directory = false;
  state->context_target.surface = PROJECT_EXPLORER_SURFACE_FILES;
  s_project_explorer_rename_begin(state);
  return true;
}

static bool s_project_explorer_create_animation(
    LDKEditorContext *editor, ProjectExplorerState *state)
{
  XFSPath parent;
  XFSPath created = {0};

  if (!editor || !state || !state->context_target.is_directory)
  {
    return false;
  }
  parent = state->context_target.path;
  if (!ldki_editor_file_explorer_animation_create(&parent, &created))
  {
    return false;
  }

  s_project_explorer_directory_select(state, &parent, true);
  ldki_editor_file_explorer_directory_cache_dirty(&state->directory_cache);
  state->selected_file = created;
  state->context_target.path = created;
  state->context_target.is_directory = false;
  state->context_target.surface = PROJECT_EXPLORER_SURFACE_FILES;
  s_project_explorer_rename_begin(state);
  return true;
}

static bool s_project_explorer_create_atlas(
    LDKEditorContext *editor, ProjectExplorerState *state)
{
  XFSPath parent;
  XFSPath created = {0};

  if (!editor || !state || !state->context_target.is_directory)
  {
    return false;
  }
  parent = state->context_target.path;
  if (!ldki_editor_file_explorer_atlas_create(&parent, &created))
  {
    return false;
  }

  s_project_explorer_directory_select(state, &parent, true);
  ldki_editor_file_explorer_directory_cache_dirty(&state->directory_cache);
  state->selected_file = created;
  state->context_target.path = created;
  state->context_target.is_directory = false;
  state->context_target.surface = PROJECT_EXPLORER_SURFACE_FILES;
  s_project_explorer_rename_begin(state);
  return true;
}

static bool s_project_explorer_create_script(
    LDKEditorContext *editor, ProjectExplorerState *state)
{
  XFSPath parent;
  XFSPath created = {0};

  if (!editor || !state || !state->context_target.is_directory)
  {
    return false;
  }
  parent = state->context_target.path;
  if (!ldki_editor_file_explorer_script_create(editor, &parent, &created))
  {
    return false;
  }

  s_project_explorer_directory_select(state, &parent, true);
  ldki_editor_file_explorer_directory_cache_dirty(&state->directory_cache);
  state->selected_file = created;
  state->context_target.path = created;
  state->context_target.is_directory = false;
  state->context_target.surface = PROJECT_EXPLORER_SURFACE_FILES;
  s_project_explorer_rename_begin(state);
  return true;
}

static void s_project_explorer_context_menu_draw(
    LDKEditorContext *editor, ProjectExplorerState *state, LDKUIContext *ui)
{
  if (ldk_ui_begin_popup(ui, PROJECT_EXPLORER_CONTEXT_POPUP_ID))
  {
    bool is_directory = state->context_target.is_directory;
    bool is_root =
        x_fs_path_compare(&state->root, &state->context_target.path) == 0;

    if (ldk_ui_button_flat(ui, is_directory ? "Open Folder" : "Open"))
    {
      if (is_directory)
      {
        s_project_explorer_directory_select(
            state, &state->context_target.path, true);
      }
      else
      {
        ProjectExplorerEntry entry = {0};
        entry.path = state->context_target.path;
        s_project_explorer_on_file_double_click(editor, &entry);
      }
      ldk_ui_close_current_popup(ui);
    }

    if (ldk_ui_button_flat(ui, "Copy Path"))
    {
      if (!ldk_os_clipboard_text_set(
              editor->window, state->context_target.path.buf))
      {
        ldki_editor_log_error(editor, "Failed to copy path.");
      }
      ldk_ui_close_current_popup(ui);
    }

    if (editor->project.loaded)
    {
      bool can_package = !editor->project_build.active &&
                         editor->editor_state == LDK_EDITOR_STATE_STOPED &&
                         ldki_editor_package_catalog_path_is_packageable(
                             editor, &state->context_target.path);
      u32 package_count = ldki_editor_package_catalog_count(editor);

      ldk_ui_horizontal_line(ui);
      ldk_ui_label(ui, "Add to Package...");
      ldk_ui_begin_disabled(ui, !can_package);
      for (u32 package_i = 0; package_i < package_count; ++package_i)
      {
        const char *package_name =
            ldki_editor_package_catalog_name_get(editor, package_i);
        if (package_name && ldk_ui_button_flat(ui, package_name))
        {
          if (!ldki_editor_package_catalog_add_path(editor, package_i,
                  &state->context_target.path, is_directory))
          {
            ldki_editor_log_error(
                editor, "Failed to add path to package.");
          }
          ldk_ui_close_current_popup(ui);
        }
      }
      ldk_ui_end_disabled(ui);

      if (package_count == 0)
      {
        ldk_ui_label(ui, "No packages defined.");
      }

      if (ldk_ui_button_flat(ui, "Manage Packages..."))
      {
        ldki_editor_package_catalog_open(editor);
        ldk_ui_close_current_popup(ui);
      }
      ldk_ui_horizontal_line(ui);
    }

    ldk_ui_begin_disabled(ui, is_root);

    if (ldk_ui_button_flat(ui, "Duplicate"))
    {
      XFSPath duplicate = {0};

      if (!ldki_editor_file_explorer_path_duplicate(
              &state->context_target.path, is_directory, &duplicate))
      {
        ldki_editor_log_error(editor, "Failed to duplicate path.");
      }
      else
      {
        ldki_editor_file_explorer_directory_cache_dirty(&state->directory_cache);
        if (!is_directory)
        {
          state->selected_file = duplicate;
        }
      }
      ldk_ui_close_current_popup(ui);
    }

    if (ldk_ui_button_flat(ui, "Rename"))
    {
      s_project_explorer_rename_begin(state);
      ldk_ui_close_current_popup(ui);
    }

    if (ldk_ui_button_flat(ui, "Delete"))
    {
      const char *message = is_directory
                                ? "Delete this folder and all its contents?"
                                : "Delete this file?";

      if (ldk_os_dialog_show_yes_no(editor->window, "Delete path?", message))
      {
        bool deleted = ldki_editor_file_explorer_path_delete(
            &state->context_target.path, is_directory);

        if (!deleted)
        {
          ldki_editor_log_error(editor, "Failed to delete path.");
        }
        else if (is_directory)
        {
          ldki_editor_file_explorer_directory_cache_dirty(&state->directory_cache);
          XFSPath parent = {0};
          if (x_fs_path_dirname(&state->context_target.path, &parent) > 0)
          {
            s_project_explorer_directory_select(state, &parent, false);
          }
          x_array_clear(state->expanded_paths);
        }
        else
        {
          ldki_editor_file_explorer_directory_cache_dirty(&state->directory_cache);
          if (x_fs_path_compare(
                  &state->selected_file, &state->context_target.path) == 0)
          {
            memset(&state->selected_file, 0, sizeof(state->selected_file));
          }
        }
      }
      ldk_ui_close_current_popup(ui);
    }
    ldk_ui_end_disabled(ui);

    if (is_directory)
    {
      ldk_ui_horizontal_line(ui);
      if (ldk_ui_button_flat(ui, "Create Directory"))
      {
        if (!s_project_explorer_create_directory(editor, state))
        {
          ldki_editor_log_error(editor, "Failed to create directory.");
        }
        ldk_ui_close_current_popup(ui);
      }

      bool can_create_asset = editor->project.loaded &&
                              editor->editor_state == LDK_EDITOR_STATE_STOPED;
      ldk_ui_begin_disabled(ui, !can_create_asset);
      if (ldk_ui_button_flat(ui, "New Scene"))
      {
        if (!s_project_explorer_create_scene(editor, state))
        {
          ldki_editor_log_error(editor, "Failed to create scene.");
        }
        ldk_ui_close_current_popup(ui);
      }

      if (ldk_ui_button_flat(ui, "New Material"))
      {
        if (!s_project_explorer_create_material(editor, state))
        {
          ldki_editor_log_error(editor, "Failed to create material.");
        }
        ldk_ui_close_current_popup(ui);
      }

      if (ldk_ui_button_flat(ui, "New Texture Atlas"))
      {
        if (!s_project_explorer_create_atlas(editor, state))
        {
          ldki_editor_log_error(editor, "Failed to create texture atlas.");
        }
        ldk_ui_close_current_popup(ui);
      }

      if (ldk_ui_button_flat(ui, "Create Script"))
      {
        if (!s_project_explorer_create_script(editor, state))
        {
          ldki_editor_log_error(editor, "Failed to create script.");
        }
        ldk_ui_close_current_popup(ui);
      }

      if (ldk_ui_button_flat(ui, "New Animation"))
      {
        if (!s_project_explorer_create_animation(editor, state))
        {
          ldki_editor_log_error(editor, "Failed to create animation.");
        }
        ldk_ui_close_current_popup(ui);
      }
      ldk_ui_end_disabled(ui);

      ldk_ui_horizontal_line(ui);

      if (ldk_ui_button_flat(ui, "Open Explorer here"))
      {
        ldk_ui_close_current_popup(ui);
        ldki_editor_file_explorer_open_default(editor, state->context_target.path.buf);
      }
    }
    else
    {
      if (ldk_ui_button_flat(ui, "Open default program"))
      {
        ldk_ui_close_current_popup(ui);
        ldki_editor_file_explorer_open_default(editor, state->context_target.path.buf);
      }
    }
    ldk_ui_end_popup(ui);
  }
}

static u32 s_project_explorer_text_prefix_fit(    LDKFontInstance *font, const char *text, float max_width)
{
  const char *cursor = text;
  const char *last_fit = text;

  if (font == NULL || text == NULL || max_width <= 0.0f)
  {
    return 0;
  }

  while (*cursor != '\0')
  {
    const char *next = cursor;
    u32 codepoint = 0;

    if (!ldk_ttf_utf8_consume_codepoint(&next, &codepoint) || next <= cursor)
    {
      break;
    }

    u32 byte_count = (u32)(next - text);
    LDKTextSize text_size = ldk_ttf_measure_text_cstrn(font, text, byte_count);

    if (text_size.w > max_width)
    {
      break;
    }

    last_fit = next;
    cursor = next;
  }

  return (u32)(last_fit - text);
}

static void s_project_explorer_text_copy(
    char *destination, u32 capacity, const char *source, u32 length)
{
  if (destination == NULL || capacity == 0)
  {
    return;
  }

  destination[0] = '\0';

  if (source == NULL)
  {
    return;
  }

  if (length >= capacity)
  {
    length = capacity - 1;
  }

  memcpy(destination, source, length);
  destination[length] = '\0';
}

static u32 s_project_explorer_tile_text_wrap(LDKUIContext *ui, const char *text,
    float max_width, char *first_line, u32 first_capacity, char *second_line,
    u32 second_capacity)
{
  static const char ellipsis[] = "...";
  const u32 ellipsis_length = (u32)(sizeof(ellipsis) - 1);

  if (first_line == NULL || first_capacity == 0 || second_line == NULL ||
      second_capacity == 0)
  {
    return 0;
  }

  first_line[0] = '\0';
  second_line[0] = '\0';

  if (ui == NULL || ui->font == NULL || text == NULL || text[0] == '\0')
  {
    return 0;
  }

  u32 text_length = (u32)strlen(text);
  LDKTextSize text_size = ldk_ttf_measure_text_cstr(ui->font, text);

  if (text_size.w <= max_width)
  {
    s_project_explorer_text_copy(first_line, first_capacity, text, text_length);
    return 1;
  }

  u32 first_length =
      s_project_explorer_text_prefix_fit(ui->font, text, max_width);
  s_project_explorer_text_copy(first_line, first_capacity, text, first_length);

  const char *remaining = text + first_length;
  while (*remaining == ' ' || *remaining == '\t')
  {
    remaining++;
  }

  if (*remaining == '\0')
  {
    return first_line[0] != '\0' ? 1 : 0;
  }

  u32 remaining_length = (u32)strlen(remaining);
  text_size = ldk_ttf_measure_text_cstr(ui->font, remaining);

  if (text_size.w <= max_width)
  {
    s_project_explorer_text_copy(
        second_line, second_capacity, remaining, remaining_length);
    return first_line[0] != '\0' ? 2 : 1;
  }

  LDKTextSize ellipsis_size = ldk_ttf_measure_text_cstr(ui->font, ellipsis);
  float second_width = max_width - ellipsis_size.w;
  u32 second_length =
      s_project_explorer_text_prefix_fit(ui->font, remaining, second_width);
  u32 second_prefix_capacity = second_capacity - 1;

  if (second_prefix_capacity >= ellipsis_length)
  {
    second_prefix_capacity -= ellipsis_length;
  }
  else
  {
    second_prefix_capacity = 0;
  }

  if (second_length > second_prefix_capacity)
  {
    second_length = second_prefix_capacity;

    while (
        second_length > 0 && (((u8)remaining[second_length] & 0xC0u) == 0x80u))
    {
      second_length--;
    }
  }

  s_project_explorer_text_copy(
      second_line, second_capacity, remaining, second_length);

  if (second_capacity - (u32)strlen(second_line) > ellipsis_length)
  {
    strcat(second_line, ellipsis);
  }

  return first_line[0] != '\0' ? 2 : 1;
}

static void s_project_explorer_tile_label_draw(LDKUIContext *ui,
    const char *text, LDKUIRect tile_rect, float label_y, float line_height)
{
  char lines[PROJECT_EXPLORER_TILE_LABEL_LINE_COUNT]
            [sizeof(((ProjectExplorerEntry *)0)->name.buf)] = {0};
  float max_width = tile_rect.w - LDK_UI_DEFAULT_SPACING * 2.0f;
  u32 line_count = s_project_explorer_tile_text_wrap(ui, text, max_width,
      lines[0], (u32)sizeof(lines[0]), lines[1], (u32)sizeof(lines[1]));

  for (u32 line_i = 0; line_i < line_count; line_i++)
  {
    LDKTextSize text_size = ldk_ttf_measure_text_cstr(ui->font, lines[line_i]);
    LDKUIRect line_rect = {
        tile_rect.x + (tile_rect.w - text_size.w) * 0.5f,
        label_y + line_height * (float)line_i,
        text_size.w,
        line_height,
    };

    ldk_ui_widget_label(ui, 0, lines[line_i], line_rect);
  }
}

static bool s_project_explorer_entry_selected(
    ProjectExplorerState *state, const ProjectExplorerEntry *entry)
{
  return state->selected_file.length != 0 &&
         state->last_click_package == entry->package &&
         x_fs_path_compare(&state->selected_file, &entry->path) == 0;
}

static bool s_project_explorer_file_button(LDKUIContext *ui,
    ProjectExplorerState *state, const ProjectExplorerEntry *entry,
    const char *text, bool keyboard_selected)
{
  if (!keyboard_selected && !s_project_explorer_entry_selected(state, entry))
    return ldk_ui_button_flat(ui, text);

  rgba32 background = ui->theme.colors[LDK_UI_COLOR_CONTROL_BG];
  ui->theme.colors[LDK_UI_COLOR_CONTROL_BG] =
      ui->theme.colors[LDK_UI_COLOR_FOCUS];
  bool clicked = ldk_ui_button(ui, text);
  ui->theme.colors[LDK_UI_COLOR_CONTROL_BG] = background;
  return clicked;
}

static void s_project_explorer_reveal_scroll(ProjectExplorerState *state,
    LDKUIContext *ui, const ProjectExplorerEntry *entry, LDKUIRect rect)
{
  if (!state->reveal_scroll_pending ||
      !s_project_explorer_entry_selected(state, entry)) return;

  LDKUIRect view = ui->clip_rect;
  if (view.h <= 0.0f) return;
  if (rect.y < view.y || rect.h > view.h)
    state->file_scroll.y = fmaxf(0.0f, state->file_scroll.y + rect.y - view.y);
  else if (rect.y + rect.h > view.y + view.h)
    state->file_scroll.y += rect.y + rect.h - view.y - view.h;
  else
    state->reveal_scroll_pending = false;
}

static ProjectExplorerTileResult s_project_explorer_tile(
    LDKEditorContext *editor, ProjectExplorerState *state, LDKUIContext *ui,
    const ProjectExplorerEntry *entry, LDKUIIcon icon, float tile_width,
    float tile_height, float line_height, bool keyboard_selected)
{
  ProjectExplorerTileResult result = {0};

  if (ui == NULL || entry == NULL)
  {
    return result;
  }

  ldk_ui_push_id_cstr(ui, x_fs_path_cstr(&entry->path));

  ldk_ui_set_next_size(ui, ldk_ui_px(tile_width), ldk_ui_px(tile_height));
  result.clicked = s_project_explorer_file_button(
      ui, state, entry, "", keyboard_selected);
  LDKUIRect tile_rect = ldk_ui_last_rect(ui);
  LDKUIRect tile_bounding_rect = ldk_ui_last_bounding_rect(ui);
  LDKUIId tile_id = ui->last_id;
  s_project_explorer_reveal_scroll(state, ui, entry, tile_bounding_rect);
  result.pressed = ui->mouse != NULL && ui->active_id == tile_id &&
                   ldk_os_mouse_button_down(
                       (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
  result.right_clicked = s_project_explorer_rect_button_down(
      ui, tile_bounding_rect, LDK_MOUSE_BUTTON_RIGHT);

  LDKUIRect icon_rect = {
      tile_rect.x + (tile_rect.w - icon.size.w) * 0.5f,
      tile_rect.y + LDK_UI_DEFAULT_SPACING,
      icon.size.w,
      icon.size.h,
  };

  LDKUIRect image_rect = icon_rect;
  if (s_project_explorer_rect_visible(tile_bounding_rect, ui->clip_rect))
  {
    icon = ldki_editor_file_explorer_thumbnail_icon_get(
        editor->renderer, entry, icon);
    image_rect.x += (image_rect.w - icon.size.w) * 0.5f;
    image_rect.y += (image_rect.h - icon.size.h) * 0.5f;
    image_rect.w = icon.size.w;
    image_rect.h = icon.size.h;
  }

  ldk_ui_widget_icon_label(ui, 0, icon, "", image_rect);

  float label_y = icon_rect.y + icon_rect.h + LDK_UI_DEFAULT_SPACING;
  if (s_project_explorer_rename_matches(
          state, &entry->path, PROJECT_EXPLORER_SURFACE_FILES))
  {
    LDKUIRect input_rect = {tile_rect.x + LDK_UI_DEFAULT_SPACING, label_y,
        tile_rect.w - LDK_UI_DEFAULT_SPACING * 2.0f, line_height};
    s_project_explorer_rename_input_draw(editor, state, ui,
        tile_id ^ PROJECT_EXPLORER_TILE_RENAME_INPUT_ID, input_rect);
  }
  else
  {
    s_project_explorer_tile_label_draw(
        ui, entry->name.buf, tile_rect, label_y, line_height);
  }

  ui->last_rect = tile_rect;
  ui->last_bounding_rect = tile_bounding_rect;
  ui->last_id = tile_id;

  ldk_ui_pop_id(ui);
  return result;
}

static void s_project_explorer_path_drag_source(
    LDKUIContext *ui, const ProjectExplorerEntry *entry, LDKUIIcon icon)
{
  if (ui == NULL || entry == NULL || ui->mouse == NULL ||
      ui->active_id != ui->last_id)
  {
    return;
  }

  LDKMouseState *mouse = (LDKMouseState *)ui->mouse;

  if (ldk_os_mouse_button_down(mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    if (entry->package_backed && !entry->is_directory && entry->asset_path.length)
    {
      XSmallstr payload = {0};
      x_smallstr_from_cstr(&payload, entry->asset_path.buf);
      ldk_ui_drag_n_drop_payload_set(
          LDK_EDITOR_DRAG_N_DROP_PAYLOAD_ASSET_PATH, &payload);
    }
    else if (!entry->package_backed)
    {
      ldk_ui_drag_n_drop_payload_set(
          LDK_EDITOR_DRAG_N_DROP_PAYLOAD_FILE_PATH, &entry->path);
    }
  }

  ldk_ui_drag_n_drop_preview_draw(ui, icon);
}

static ProjectExplorerEntry *s_project_explorer_search_next(
    ProjectExplorerState *state, XArray *dirs, XArray *files,
    const char *filter, u32 *index, bool *is_directory)
{
  u32 count = x_array_count(dirs) + x_array_count(files);
  while (*index < count)
  {
    ProjectExplorerEntry *entry = s_project_explorer_entry_get(
        dirs, files, (*index)++, is_directory);
    if (ldki_editor_search_matches(entry->name.buf, filter) ||
        s_project_explorer_rename_matches(
            state, &entry->path, PROJECT_EXPLORER_SURFACE_FILES))
      return entry;
  }
  return NULL;
}

static bool s_project_explorer_entries_draw(LDKEditorContext *editor,
    ProjectExplorerState *state, LDKUIContext *ui, XArray *dirs, XArray *files,
    LDKUIIcon folder_icon, LDKUIIcon file_icon, const char *filter,
    bool *out_drop_surface_hit)
{
  u32 entry_index = 0;
  u32 matches = 0;
  bool is_directory = false;
  ProjectExplorerEntry *entry = NULL;
  ProjectExplorerEntry *keyboard_activate = NULL;
  bool compact_mode = state->icon_size <= PROJECT_EXPLORER_MIN_ICON_SIZE;
  bool right_click_handled = false;

  if (compact_mode)
  {
    while ((entry = s_project_explorer_search_next(
        state, dirs, files, filter, &entry_index, &is_directory)) != NULL)
    {
      u32 match_index = matches++;
      bool keyboard_selected =
          ldki_editor_search_selected(&state->search, match_index);
      if (keyboard_selected && state->search.commit)
        keyboard_activate = entry;
      ldk_ui_push_id_cstr(ui, entry->path.buf);
      LDKUIIcon entry_icon = is_directory ? folder_icon : file_icon;
      LDKUIMark entry_mark = ldk_ui_mark(ui);

      if (!is_directory)
      {
        entry_icon.uv = ldk_editor_icon_rects[s_project_explorer_file_icon_get(
            &entry->path)];
      }

      ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
      ldk_ui_begin_horizontal(ui);

      ldk_ui_set_next_weight(ui, 0.0f);
      bool icon_clicked = ldk_ui_icon_button(ui, entry_icon, NULL);
      s_project_explorer_path_drag_source(
          ui, entry, entry_icon);
      bool renaming = s_project_explorer_rename_matches(
          state, &entry->path, PROJECT_EXPLORER_SURFACE_FILES);
      bool label_clicked = false;
      if (renaming)
      {
        s_project_explorer_rename_input_layout_draw(editor, state, ui);
      }
      else
      {
        ldk_ui_set_next_weight(ui, 0.0f);
        label_clicked = s_project_explorer_file_button(
            ui, state, entry, entry->name.buf, keyboard_selected);
        s_project_explorer_path_drag_source(
            ui, entry, entry_icon);
      }

      ldk_ui_end_horizontal(ui);
      LDKUIRect entry_rect = ldk_ui_measure_from(ui, entry_mark);
      s_project_explorer_reveal_scroll(
          state, ui, entry, entry_rect);
      ldki_editor_search_reveal(ui, &state->search, match_index,
          entry_rect, &state->file_scroll);

      bool right_clicked = s_project_explorer_rect_button_down(
          ui, entry_rect, LDK_MOUSE_BUTTON_RIGHT);

      if (s_project_explorer_rect_button_up(
              ui, entry_rect, LDK_MOUSE_BUTTON_LEFT))
      {
        if (out_drop_surface_hit)
        {
          *out_drop_surface_hit = true;
        }
        if (is_directory)
        {
          (void)s_project_explorer_drop_commit(
              editor, state, ui, &entry->path, entry->package_backed);
        }
        else
        {
          (void)ldk_ui_drag_n_drop_payload_get_and_remove(NULL, NULL);
        }
      }

      if (icon_clicked || label_clicked)
      {
        s_project_explorer_entry_activate(editor, state, entry, is_directory, false);
      }

      if (right_clicked && !entry->package_backed)
      {
        s_project_explorer_on_right_click(
            ui, state, entry, is_directory, PROJECT_EXPLORER_SURFACE_FILES);
        right_click_handled = true;
      }
      ldk_ui_pop_id(ui);
      if (s_project_explorer_entry_selected(state, entry))
        state->search_selection_visible = true;
    }
  }
  else
  {
    float tile_w = state->icon_size + 32.0f;
    float line_height = ldk_ttf_get_line_height(ui->font);
    float tile_h = state->icon_size +
                   line_height * PROJECT_EXPLORER_TILE_LABEL_LINE_COUNT +
                   LDK_UI_DEFAULT_SPACING * 3.0f;
    float available_w =
        ui->current_layout != NULL ? ui->current_layout->content_rect.w : tile_w;
    u32 column_count = (u32)(available_w / tile_w);
    if (column_count == 0)
    {
      column_count = 1;
    }
    entry = s_project_explorer_search_next(
        state, dirs, files, filter, &entry_index, &is_directory);
    while (entry)
    {
      ldk_ui_set_next_height(ui, ldk_ui_px(tile_h));
      ldk_ui_begin_horizontal(ui);

      for (u32 column = 0; column < column_count && entry; ++column)
      {
        u32 match_index = matches++;
        bool keyboard_selected =
            ldki_editor_search_selected(&state->search, match_index);
        if (keyboard_selected && state->search.commit)
          keyboard_activate = entry;
        LDKUIIcon entry_icon = is_directory ? folder_icon : file_icon;

        if (!is_directory)
        {
          entry_icon.uv = ldk_editor_icon_rects[s_project_explorer_file_icon_get(
              &entry->path)];
        }

        ProjectExplorerTileResult result = s_project_explorer_tile(
            editor, state, ui, entry, entry_icon, tile_w, tile_h, line_height,
            keyboard_selected);
        LDKUIRect entry_rect = ldk_ui_last_bounding_rect(ui);
        ldki_editor_search_reveal(ui, &state->search, match_index,
            entry_rect, &state->file_scroll);
        s_project_explorer_path_drag_source(
            ui, entry, entry_icon);

        if (s_project_explorer_rect_button_up(
                ui, entry_rect, LDK_MOUSE_BUTTON_LEFT))
        {
          if (out_drop_surface_hit)
          {
            *out_drop_surface_hit = true;
          }
          if (is_directory)
          {
            (void)s_project_explorer_drop_commit(
                editor, state, ui, &entry->path, entry->package_backed);
          }
          else
          {
            (void)ldk_ui_drag_n_drop_payload_get_and_remove(NULL, NULL);
          }
        }

        //if ((is_directory && result.clicked) || (!is_directory && result.pressed))
        if (result.clicked)
        {
          s_project_explorer_entry_activate(editor, state, entry, is_directory, false);
        }

        if (result.right_clicked && !entry->package_backed)
        {
          s_project_explorer_on_right_click(
              ui, state, entry, is_directory, PROJECT_EXPLORER_SURFACE_FILES);
          right_click_handled = true;
        }
        if (s_project_explorer_entry_selected(state, entry))
          state->search_selection_visible = true;
        entry = s_project_explorer_search_next(
            state, dirs, files, filter, &entry_index, &is_directory);
      }

      ldk_ui_spacer(ui);
      ldk_ui_end_horizontal(ui);
    }
  }

  ldki_editor_search_count_set(&state->search, matches);
  if (!matches)
    ldk_ui_label(ui, filter[0] ? "No matching files." : "Empty folder.");
  if (keyboard_activate && state->search.commit)
  {
    ProjectExplorerEntry chosen = *keyboard_activate;
    s_project_explorer_entry_activate(editor, state, &chosen,
        chosen.is_directory, true);
    if (s_project_explorer_entry_selected(state, &chosen))
      state->search_selection_visible = true;
  }
  return right_click_handled;
}

static void s_project_explorer_files_draw(LDKEditorContext *editor,
    ProjectExplorerState *state, LDKUIContext *ui, LDKUIIcon folder_icon,
    LDKUIIcon file_icon)
{
  ldk_ui_begin_vertical(ui);

  //
  // File area Toolbar
  //
  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  ldk_ui_begin_horizontal(ui);
  LDKUIIcon up_dir_icon = {0};
  up_dir_icon.size = ldk_sizef(24, 24);
  up_dir_icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  up_dir_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_FOLDER_UP];
  up_dir_icon.color = ui->theme.colors[LDK_UI_COLOR_ICON_TINT];

  ldk_ui_set_next_width(ui, ldk_ui_px(24.0f));

  // Up one directory. The tree indicates the current location.
  bool toplevel = state->selected_package >= 0
      ? state->selected_package_directory.length == 0
      : x_fs_path_compare(&state->root, &state->selected_directory) == 0;
  ldk_ui_begin_disabled(ui, toplevel);
  if (ldk_ui_icon_button(ui, up_dir_icon, NULL))
  {
    if (state->selected_package >= 0)
    {
      char parent[LDK_ASSET_PATH_MAX_LENGTH + 1];
      snprintf(parent, sizeof(parent), "%s", state->selected_package_directory.buf);
      char *slash = strrchr(parent, '/');
      if (slash) *slash = 0; else parent[0] = 0;
      x_smallstr_from_cstr(&state->selected_package_directory, parent);
      s_project_explorer_search_directory_sync(state);
      memset(&state->selected_file, 0, sizeof(state->selected_file));
    }
    else
    {
      XFSPath up_path = {0};
      x_fs_directory_parent(&state->selected_directory, &up_path);
      s_project_explorer_directory_select(state, &up_path, true);
    }
    ldk_ui_end_disabled(ui);
    ldk_ui_end_horizontal(ui);
    ldk_ui_end_vertical(ui);
    return;
  }
  ldk_ui_end_disabled(ui);

  // The search field occupies the old path label's space.
  ldk_ui_push_id_cstr(ui, "file_search");
  if (state->search_caret_reset)
  {
    if (state->search.input_id &&
        ui->input_box_id == state->search.input_id)
      ui->input_box_id = 0; // the input widget resets the caret to the new end
    state->search_caret_reset = false;
  }
  ldk_ui_set_next_width(ui, ldk_ui_fill());
  ldk_ui_set_next_disabled(ui, state->rename_active);
  u32 search_result = ldki_editor_search_input(ui, &state->search);
  ldk_ui_set_next_width(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  ldk_ui_set_next_weight(ui, 0.0f);
  ldk_ui_set_next_disabled(ui, state->rename_active ||
      strcmp(state->search.filter, state->directory_query) == 0);
  bool clear_search = ldk_ui_button(ui, "X") ||
      (search_result & LDK_UI_INPUT_BOX_CANCELED);
  if (clear_search)
    s_project_explorer_search_clear(state);
  if (clear_search || (search_result & LDK_UI_INPUT_BOX_CHANGED))
  {
    state->file_scroll = (LDKUIPoint){0};
    state->reveal_scroll_pending = false;
    state->last_click_ticks = 0;
    state->last_click_package = NULL;
    memset(&state->selected_file, 0, sizeof(state->selected_file));
  }
  ldk_ui_pop_id(ui);

  // Leave room for the search field even in a narrow explorer pane.
  float toolbar_width = ui->current_layout->content_rect.w;
  float zoom_width = fminf(160.0f, toolbar_width * 0.4f);
  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  ldk_ui_set_next_width(ui, ldk_ui_px(zoom_width));
  ldk_ui_set_next_weight(ui, 0.0f);
  state->icon_size = ldk_ui_slider_input(
      ui, state->icon_size, PROJECT_EXPLORER_MIN_ICON_SIZE, 72.0f);
  ldk_ui_end_horizontal(ui);

  // A slash selects a path relative to the displayed root; ./ is local.
  // Keep the query stable while activation may reset the search.
  char query[sizeof(state->search.filter)];
  memcpy(query, state->search.filter, sizeof(query));
  const char *search_query = s_project_explorer_search_query(state, query);
  const char *filter = search_query;
  XFSPath package_root = {0};
  ProjectExplorerDirectorySnapshot *snapshot = NULL;
  bool package_backed = state->selected_package >= 0;
  if (package_backed &&
      (u32)state->selected_package < x_array_count(state->package_mounts))
  {
    ProjectExplorerPackageMount *mount =
        x_array_get(state->package_mounts, (u32)state->selected_package);
    snapshot = ldki_editor_file_explorer_search_snapshot(
        &state->directory_cache, &package_root,
        &state->selected_package_directory, mount->package, search_query, &filter);
  }
  else if (!package_backed)
  {
    snapshot = ldki_editor_file_explorer_search_snapshot(
        &state->directory_cache, &state->root, &state->selected_directory,
        NULL, search_query, &filter);
  }
  XFSPath view_directory = snapshot ? snapshot->path : (XFSPath){0};

  //
  // File area content
  //

  folder_icon.size = ldk_sizef(state->icon_size, state->icon_size);
  file_icon.size = folder_icon.size;

  state->file_scroll = ldk_ui_begin_scrollview(
      ui, state->file_scroll, LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED);
  LDKUIRect file_view_rect = ui->clip_rect;
  bool drop_surface_hit = false;

  state->search_selection_visible = false;
  bool right_click_handled = false;
  if (snapshot)
  {
    right_click_handled = s_project_explorer_entries_draw(
        editor, state, ui, snapshot->dirs, snapshot->files, folder_icon,
        file_icon, filter, &drop_surface_hit);
  }
  else
  {
    ldki_editor_search_count_set(&state->search, 0);
    ldk_ui_label(ui, query[0] ? "Folder not found." : "Folder unavailable.");
  }

  if (snapshot && !drop_surface_hit && s_project_explorer_rect_button_up(
          ui, file_view_rect, LDK_MOUSE_BUTTON_LEFT))
  {
    (void)s_project_explorer_drop_commit(editor, state, ui, &view_directory,
        package_backed);
  }

  if (snapshot && !package_backed && !right_click_handled &&
      s_project_explorer_rect_button_down(
          ui, file_view_rect, LDK_MOUSE_BUTTON_RIGHT))
  {
    ProjectExplorerEntry directory_entry = {0};
    directory_entry.path = view_directory;
    x_fs_path_basename(&directory_entry.path, &directory_entry.name);
    s_project_explorer_on_right_click(
        ui, state, &directory_entry, true, PROJECT_EXPLORER_SURFACE_TREE);
  }

  ldk_ui_spacer(ui);
  ldk_ui_end_scrollview(ui);
  s_project_explorer_context_menu_draw(editor, state, ui);
  ldk_ui_end_vertical(ui);
}

static void s_editor_project_explorer(LDKEditorContext *editor)
{
  ProjectExplorerState *state = &s_project_explorer_state;
  LDKUIContext *ui = &editor->ui;
  bool owns_window = ui->current_window == NULL;

  if (owns_window)
  {
    state->window_rect = ldk_ui_begin_window(
        ui, "Project Explorer", state->window_rect, LDK_UI_WINDOW_TOOL);
  }

  if (!s_project_explorer_initialize(state))
  {
    ldk_ui_label(ui, "Project explorer allocation failed.");

    if (owns_window)
    {
      ldk_ui_end_window(ui);
    }
    return;
  }

  ldki_editor_file_explorer_thumbnail_frame_begin(editor->renderer);

  if (!state->root_available)
  {
    ldk_ui_label(ui, "No project root.");

    if (owns_window)
    {
      ldk_ui_end_window(ui);
    }
    return;
  }

  s_project_explorer_rename_before_draw(editor, state, ui);

  LDKUIIcon file_icon = {0};
  file_icon.size = ldk_sizef(state->icon_size, state->icon_size);
  file_icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  file_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_FILE];
  file_icon.color = LDK_EDITOR_COLOR_FILE;

  LDKUIIcon folder_icon = file_icon;
  folder_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_FOLDER];
  folder_icon.color = LDK_EDITOR_COLOR_FOLDER;

  LDKUIIcon tree_folder_icon = folder_icon;
  tree_folder_icon.size = ldk_sizef(
      PROJECT_EXPLORER_TREE_ICON_SIZE, PROJECT_EXPLORER_TREE_ICON_SIZE);

  ldk_ui_begin_horizontal(ui);
  {
    float spacing = ui->current_layout != NULL
                        ? ui->current_layout->spacing
                        : LDK_UI_DEFAULT_SPACING;
    float max_tree_width = ui->current_layout != NULL
                               ? ui->current_layout->content_rect.w -
                                     PROJECT_EXPLORER_FILES_WIDTH_MIN -
                                     2.0f * spacing
                               : state->tree_width;

    if (max_tree_width < PROJECT_EXPLORER_TREE_WIDTH_MIN)
    {
      max_tree_width = PROJECT_EXPLORER_TREE_WIDTH_MIN;
    }
    if (state->tree_width < PROJECT_EXPLORER_TREE_WIDTH_MIN)
    {
      state->tree_width = PROJECT_EXPLORER_TREE_WIDTH_MIN;
    }
    if (state->tree_width > max_tree_width)
    {
      state->tree_width = max_tree_width;
    }

    ldk_ui_set_next_width(ui, ldk_ui_px(state->tree_width));
    s_project_explorer_tree_draw(editor, state, ui, tree_folder_icon);
    state->tree_width = ldk_ui_resize_handle_vertical(ui, state->tree_width,
        PROJECT_EXPLORER_TREE_WIDTH_MIN, max_tree_width);
    s_project_explorer_files_draw(editor, state, ui, folder_icon, file_icon);
  }
  ldk_ui_end_horizontal(ui);

  if (owns_window)
  {
    ldk_ui_end_window(ui);
  }
}

void ldki_editor_file_explorer_delete_selected(LDKEditorContext *editor)
{
  ProjectExplorerState *state = &s_project_explorer_state;
  const XFSPath *path;
  XFSPath parent = {0};
  bool is_directory;

  if (!editor || !state->root_available || state->rename_active ||
      state->selected_package >= 0)
  {
    return;
  }

  if (s_project_explorer_search_active(state) &&
      (!state->selected_file.length || !state->search_selection_visible))
  {
    return;
  }

  path = state->selected_file.length != 0
             ? &state->selected_file
             : &state->selected_directory;
  if (!path->length || x_fs_path_compare(path, &state->root) == 0)
  {
    return;
  }

  // Package-backed entries must never be deleted from the virtual explorer.
  if (state->selected_file.length != 0 && state->last_click_package != NULL)
  {
    return;
  }

  is_directory = x_fs_path_is_directory(path);
  if (!is_directory && !x_fs_path_is_file(path))
  {
    return;
  }

  if (!ldk_os_dialog_show_yes_no(editor->window, "Delete path?",
          is_directory ? "Delete this folder and all its contents?"
                       : "Delete this file?"))
  {
    return;
  }

  // Copy the path before changing the current explorer selection.
  XFSPath deleted_path = *path;
  bool deleted =
      ldki_editor_file_explorer_path_delete(&deleted_path, is_directory);
  if (!deleted)
  {
    ldki_editor_log_error(editor, "Failed to delete path.");
    return;
  }

  ldki_editor_file_explorer_directory_cache_dirty(&state->directory_cache);
  if (is_directory)
  {
    if (x_fs_path_dirname(&deleted_path, &parent) > 0)
    {
      s_project_explorer_directory_select(state, &parent, false);
    }
    x_array_clear(state->expanded_paths);
  }
  else
  {
    memset(&state->selected_file, 0, sizeof(state->selected_file));
  }
}

void ldk_editor_file_explorer_show(LDKEditor *editor, const char *root_path)
{
  LDKEditorContext *context = (LDKEditorContext *)editor;
  s_project_explorer_update(context, root_path);
  s_editor_project_explorer(context);
}
