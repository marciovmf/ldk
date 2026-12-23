#ifndef LDK_EDITOR_FILE_EXPLORER_PRIVATE_H
#define LDK_EDITOR_FILE_EXPLORER_PRIVATE_H

#include "../ldk_editor_internal.h"
#include <ldk_package.h>
#include <stdx/stdx_filesystem.h>

enum
{
  PROJECT_EXPLORER_INITIAL_CAPACITY = 32,
};

typedef struct ProjectExplorerEntry
{
  XFSPath path;
  XSmallstr name;
  LDKAssetPath asset_path;
  size_t size;
  time_t last_modified;
  LDKPackage *package;
  bool package_backed;
  bool is_directory;
} ProjectExplorerEntry;

typedef struct ProjectExplorerDirectorySnapshot
{
  XFSPath path;
  LDKPackage *package;
  XArray *dirs;
  XArray *files;
} ProjectExplorerDirectorySnapshot;

typedef struct ProjectExplorerDirectoryCache
{
  XArray *snapshots;
  XFSWatch *watch;
  u64 dirty_ticks;
  u64 asset_source_revision;
  bool dirty;
} ProjectExplorerDirectoryCache;

/* Private interfaces shared only by the File Explorer implementation. */
typedef enum ProjectExplorerRenameResult
{
  PROJECT_EXPLORER_RENAME_SUCCESS,
  PROJECT_EXPLORER_RENAME_PATH_FAILED,
  PROJECT_EXPLORER_RENAME_REGISTRY_FAILED,
} ProjectExplorerRenameResult;

void ldki_editor_file_explorer_thumbnail_cache_clear(void);
bool ldki_editor_file_explorer_thumbnail_renderer_changed(
    LDKRenderer *renderer);
void ldki_editor_file_explorer_thumbnail_frame_begin(LDKRenderer *renderer);
bool ldki_editor_file_explorer_thumbnail_process(void);
LDKUIIcon ldki_editor_file_explorer_thumbnail_icon_get(LDKRenderer *renderer,
    const ProjectExplorerEntry *entry, LDKUIIcon fallback);

bool ldki_editor_file_explorer_directory_cache_initialize(
    ProjectExplorerDirectoryCache *cache);
void ldki_editor_file_explorer_directory_cache_close(
    ProjectExplorerDirectoryCache *cache);
void ldki_editor_file_explorer_directory_cache_watch_open(
    ProjectExplorerDirectoryCache *cache, const XFSPath *root);
void ldki_editor_file_explorer_directory_cache_dirty(
    ProjectExplorerDirectoryCache *cache);
ProjectExplorerDirectorySnapshot *
ldki_editor_file_explorer_directory_snapshot_get(
    ProjectExplorerDirectoryCache *cache, const XFSPath *path,
    LDKPackage *package);
/* Resolve an exact directory prefix from the displayed root, then return
 * the final (possibly partial) entry name to filter in that snapshot. */
ProjectExplorerDirectorySnapshot *
ldki_editor_file_explorer_search_snapshot(ProjectExplorerDirectoryCache *cache,
    const XFSPath *root, const XFSPath *current, LDKPackage *package,
    const char *query, const char **filter);
bool ldki_editor_file_explorer_directory_cache_update(
    ProjectExplorerDirectoryCache *cache, const XFSPath *root);

bool ldki_editor_file_explorer_open_default(
    LDKEditorContext *editor, const char *path);
bool ldki_editor_file_explorer_file_open(
    LDKEditorContext *editor, const XFSPath *path);
bool ldki_editor_file_explorer_path_duplicate(
    const XFSPath *path, bool is_directory, XFSPath *out_path);
bool ldki_editor_file_explorer_path_is_within(
    const XFSPath *directory, const XFSPath *path);
ProjectExplorerRenameResult ldki_editor_file_explorer_path_rename(
    LDKEditorContext *editor, const XFSPath *old_path, bool is_directory,
    const char *new_name, XFSPath *renamed);
bool ldki_editor_file_explorer_path_move(LDKEditorContext *editor,
    const XFSPath *root, const XFSPath *directory, const char *source_path,
    XFSPath *out_path, bool *out_is_directory);
bool ldki_editor_file_explorer_prefab_create(LDKEditorContext *editor,
    const XFSPath *directory, LDKEntity entity, XFSPath *prefab_path);
bool ldki_editor_file_explorer_directory_create(
    const XFSPath *parent, XFSPath *created);
bool ldki_editor_file_explorer_scene_create(LDKEditorContext *editor,
    const XFSPath *parent, XFSPath *created);
bool ldki_editor_file_explorer_material_create(LDKEditorContext *editor,
    const XFSPath *parent, XFSPath *created);
bool ldki_editor_file_explorer_script_create(LDKEditorContext *editor,
    const XFSPath *parent, XFSPath *created);
bool ldki_editor_file_explorer_animation_create(
    const XFSPath *parent, XFSPath *created);
bool ldki_editor_file_explorer_atlas_create(
    const XFSPath *parent, XFSPath *created);
bool ldki_editor_file_explorer_path_delete(
    const XFSPath *path, bool is_directory);

#endif // LDK_EDITOR_FILE_EXPLORER_PRIVATE_H
