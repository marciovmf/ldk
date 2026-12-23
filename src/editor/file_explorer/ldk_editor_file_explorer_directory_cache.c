#include "ldk_editor_file_explorer_private.h"
#include "../ldk_editor_search.h"
#include <module/ldk_asset_source.h>
#include <ldk_profiler.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROJECT_EXPLORER_CACHE_REFRESH_SECONDS 0.5
#define PROJECT_EXPLORER_WATCH_EVENT_CAPACITY 32

static int s_project_explorer_entry_compare(const void *a, const void *b)
{
  const ProjectExplorerEntry *entry_a = (const ProjectExplorerEntry *)a;
  const ProjectExplorerEntry *entry_b = (const ProjectExplorerEntry *)b;
  return strcmp(entry_a->name.buf, entry_b->name.buf);
}

static void s_project_explorer_entries_sort(XArray *entries)
{
  u32 count = entries ? x_array_count(entries) : 0;
  if (count > 1)
  {
    qsort(x_array_data(entries), count, sizeof(ProjectExplorerEntry),
        s_project_explorer_entry_compare);
  }
}

static void s_project_explorer_directory_snapshot_destroy(
    ProjectExplorerDirectorySnapshot *snapshot)
{
  if (!snapshot)
  {
    return;
  }

  if (snapshot->dirs)
  {
    x_array_destroy(snapshot->dirs);
  }
  if (snapshot->files)
  {
    x_array_destroy(snapshot->files);
  }
  memset(snapshot, 0, sizeof(*snapshot));
}

static void s_project_explorer_directory_snapshots_clear(
    ProjectExplorerDirectoryCache *cache)
{
  if (!cache || !cache->snapshots)
  {
    return;
  }

  for (u32 i = 0; i < x_array_count(cache->snapshots); ++i)
  {
    ProjectExplorerDirectorySnapshot *snapshot =
        x_array_get(cache->snapshots, i);
    s_project_explorer_directory_snapshot_destroy(snapshot);
  }
  x_array_clear(cache->snapshots);
}

void ldki_editor_file_explorer_directory_cache_dirty(
    ProjectExplorerDirectoryCache *cache)
{
  if (!cache || cache->dirty)
  {
    return;
  }

  cache->dirty = true;
  cache->dirty_ticks = ldk_os_time_ticks_get();
}

bool ldki_editor_file_explorer_directory_cache_initialize(
    ProjectExplorerDirectoryCache *cache)
{
  if (cache->snapshots == NULL)
  {
    cache->snapshots = x_array_create(sizeof(ProjectExplorerDirectorySnapshot),
        PROJECT_EXPLORER_INITIAL_CAPACITY);
  }
  return cache->snapshots != NULL;
}

static void s_project_explorer_watch_close(ProjectExplorerDirectoryCache *cache)
{
  if (cache->watch)
  {
    x_fs_watch_close(cache->watch);
    cache->watch = NULL;
  }
}

void ldki_editor_file_explorer_directory_cache_close(
    ProjectExplorerDirectoryCache *cache)
{
  s_project_explorer_directory_snapshots_clear(cache);
  s_project_explorer_watch_close(cache);
}

void ldki_editor_file_explorer_directory_cache_watch_open(
    ProjectExplorerDirectoryCache *cache, const XFSPath *root)
{
  if (!cache->watch)
  {
    cache->watch = x_fs_watch_open(root->buf);
  }
}

static void s_project_explorer_watch_reset(ProjectExplorerDirectoryCache *cache,
    const XFSPath *root)
{
  s_project_explorer_watch_close(cache);
  if (root->length != 0)
  {
    ldki_editor_file_explorer_directory_cache_watch_open(cache, root);
  }
}

static bool s_project_explorer_filesystem_snapshot_build(
    ProjectExplorerDirectorySnapshot *snapshot)
{
  XFSDireEntry fs_entry = {0};
  XFSDireHandle *dir;

  if (!snapshot || !snapshot->dirs || !snapshot->files)
  {
    return false;
  }

  dir = x_fs_find_first_file(snapshot->path.buf, &fs_entry);
  LDK_PROFILE_COUNTER_ADD("File Explorer Directory Enumerations", 1);

  while (dir != NULL)
  {
    LDK_PROFILE_COUNTER_ADD("File Explorer Filesystem Entries Enumerated", 1);
    bool special_entry =
        strcmp(fs_entry.name, ".") == 0 || strcmp(fs_entry.name, "..") == 0;

    if (!special_entry)
    {
      ProjectExplorerEntry entry = {0};
      XArray *target = fs_entry.is_directory ? snapshot->dirs : snapshot->files;
      entry.path = snapshot->path;
      x_fs_path_join(&entry.path, fs_entry.name);
      x_smallstr_from_cstr(&entry.name, fs_entry.name);
      entry.size = fs_entry.size;
      entry.last_modified = fs_entry.last_modified;
      entry.is_directory = fs_entry.is_directory != 0;
      if (x_array_add(target, &entry) != XARRAY_OK)
      {
        x_fs_find_close(dir);
        return false;
      }
    }

    if (!x_fs_find_next_file(dir, &fs_entry))
    {
      break;
    }
  }

  if (dir != NULL)
  {
    x_fs_find_close(dir);
  }

  s_project_explorer_entries_sort(snapshot->dirs);
  s_project_explorer_entries_sort(snapshot->files);
  return true;
}

static bool s_project_explorer_package_snapshot_build(
    ProjectExplorerDirectorySnapshot *snapshot)
{
  XArray *raw_dirs;
  size_t directory_length;

  if (!snapshot || !snapshot->package || !snapshot->dirs || !snapshot->files)
  {
    return false;
  }

  raw_dirs = x_array_create(
      sizeof(ProjectExplorerEntry), PROJECT_EXPLORER_INITIAL_CAPACITY);
  if (!raw_dirs)
  {
    return false;
  }

  directory_length = strlen(snapshot->path.buf);
  LDK_PROFILE_COUNTER_ADD("File Explorer Package Directory Enumerations", 1);

  for (u32 i = 0; i < ldk_package_entry_count(snapshot->package); ++i)
  {
    const LDKPackageEntry *package_entry =
        ldk_package_entry_at(snapshot->package, i);
    const char *entry_path = ldk_package_entry_get_path(package_entry);
    const char *relative;
    const char *slash;
    ProjectExplorerEntry entry = {0};
    size_t name_length;
    char name[X_SMALLSTR_MAX_LENGTH + 1];
    char logical[LDK_ASSET_PATH_MAX_LENGTH + 1];
    int written;

    LDK_PROFILE_COUNTER_ADD("File Explorer Package Entries Scanned", 1);
    if (!entry_path)
    {
      continue;
    }

    relative = entry_path;
    if (directory_length)
    {
      if (strncmp(entry_path, snapshot->path.buf, directory_length) != 0 ||
          entry_path[directory_length] != '/')
      {
        continue;
      }
      relative = entry_path + directory_length + 1;
    }

    if (!relative[0])
    {
      continue;
    }

    slash = strchr(relative, '/');
    name_length = slash ? (size_t)(slash - relative) : strlen(relative);
    if (name_length == 0 || name_length > X_SMALLSTR_MAX_LENGTH)
    {
      continue;
    }

    memcpy(name, relative, name_length);
    name[name_length] = 0;
    x_smallstr_from_cstr(&entry.name, name);
    entry.package = snapshot->package;
    entry.package_backed = true;
    entry.is_directory = slash != NULL;

    written = directory_length
        ? snprintf(logical, sizeof(logical), "%s/%s", snapshot->path.buf, name)
        : snprintf(logical, sizeof(logical), "%s", name);
    if (written <= 0 || (size_t)written >= sizeof(logical) ||
        !x_fs_path_set(&entry.path, logical))
    {
      continue;
    }

    if (entry.is_directory)
    {
      if (x_array_add(raw_dirs, &entry) != XARRAY_OK)
      {
        x_array_destroy(raw_dirs);
        return false;
      }
    }
    else if (ldk_asset_path_set(&entry.asset_path, entry_path))
    {
      entry.size = (size_t)ldk_package_entry_get_size(package_entry);
      if (x_array_add(snapshot->files, &entry) != XARRAY_OK)
      {
        x_array_destroy(raw_dirs);
        return false;
      }
    }
  }

  s_project_explorer_entries_sort(raw_dirs);
  s_project_explorer_entries_sort(snapshot->files);

  const char *previous_name = NULL;
  for (u32 i = 0; i < x_array_count(raw_dirs); ++i)
  {
    ProjectExplorerEntry *entry = x_array_get(raw_dirs, i);
    if (!previous_name || strcmp(previous_name, entry->name.buf) != 0)
    {
      if (x_array_add(snapshot->dirs, entry) != XARRAY_OK)
      {
        x_array_destroy(raw_dirs);
        return false;
      }
      previous_name = entry->name.buf;
    }
  }

  x_array_destroy(raw_dirs);
  return true;
}

ProjectExplorerDirectorySnapshot *
ldki_editor_file_explorer_directory_snapshot_get(
    ProjectExplorerDirectoryCache *cache, const XFSPath *path,
    LDKPackage *package)
{
  ProjectExplorerDirectorySnapshot snapshot = {0};
  bool built;

  if (!cache || !cache->snapshots || !path)
  {
    return NULL;
  }

  for (u32 i = 0; i < x_array_count(cache->snapshots); ++i)
  {
    ProjectExplorerDirectorySnapshot *it =
        x_array_get(cache->snapshots, i);
    if (it->package == package && x_fs_path_compare(&it->path, path) == 0)
    {
      return it;
    }
  }

  snapshot.path = *path;
  snapshot.package = package;
  snapshot.dirs = x_array_create(
      sizeof(ProjectExplorerEntry), PROJECT_EXPLORER_INITIAL_CAPACITY);
  snapshot.files = x_array_create(
      sizeof(ProjectExplorerEntry), PROJECT_EXPLORER_INITIAL_CAPACITY);
  if (!snapshot.dirs || !snapshot.files)
  {
    s_project_explorer_directory_snapshot_destroy(&snapshot);
    return NULL;
  }

  built = package ? s_project_explorer_package_snapshot_build(&snapshot)
                  : s_project_explorer_filesystem_snapshot_build(&snapshot);
  if (!built || x_array_add(cache->snapshots, &snapshot) != XARRAY_OK)
  {
    s_project_explorer_directory_snapshot_destroy(&snapshot);
    return NULL;
  }

  return x_array_get(cache->snapshots,
      x_array_count(cache->snapshots) - 1u);
}

ProjectExplorerDirectorySnapshot *
ldki_editor_file_explorer_search_snapshot(ProjectExplorerDirectoryCache *cache,
    const XFSPath *root, const XFSPath *current, LDKPackage *package,
    const char *query, const char **filter)
{
  const char *separator = strpbrk(query, "/\\");
  *filter = query;
  if (!separator)
  {
    return ldki_editor_file_explorer_directory_snapshot_get(
        cache, current, package);
  }

  /* Path searches are rooted at the filesystem or package root. Walk only
   * the explicitly named directory components, reusing cached snapshots.
   * Never traverse the whole tree on every keystroke. */
  XFSPath directory = *root;
  const char *segment = query;
  while (separator)
  {
    size_t length = (size_t)(separator - segment);
    *filter = separator + 1;
    if (length)
    {
      if (length == 1 && segment[0] == '.')
      {
        if (segment == query) directory = *current;
      }
      else
      {
        if ((length == 2 && segment[0] == '.' && segment[1] == '.') ||
            length >= sizeof(directory.buf))
          return NULL;

        char name[sizeof(directory.buf)];
        memcpy(name, segment, length);
        name[length] = 0;

        ProjectExplorerDirectorySnapshot *snapshot =
            ldki_editor_file_explorer_directory_snapshot_get(
                cache, &directory, package);
        if (!snapshot) return NULL;
        const ProjectExplorerEntry *match = NULL;
        for (u32 i = 0; i < x_array_count(snapshot->dirs); ++i)
        {
          const ProjectExplorerEntry *entry = x_array_get(snapshot->dirs, i);
          if (!strcmp(entry->name.buf, name))
          {
            match = entry;
            break;
          }
          if (!match && strlen(entry->name.buf) == length &&
              ldki_editor_search_matches(entry->name.buf, name))
            match = entry;
        }
        if (!match) return NULL;
        directory = match->path;
      }
    }
    segment = separator + 1;
    separator = strpbrk(segment, "/\\");
  }
  return ldki_editor_file_explorer_directory_snapshot_get(
      cache, &directory, package);
}

bool ldki_editor_file_explorer_directory_cache_update(
    ProjectExplorerDirectoryCache *cache, const XFSPath *root)
{
  XFSWatchEvent events[PROJECT_EXPLORER_WATCH_EVENT_CAPACITY];
  LDKAssetSource *asset_source;
  u64 now;

  if (!cache)
  {
    return false;
  }

  if (cache->watch)
  {
    int32_t event_count = x_fs_watch_poll(
        cache->watch, events, PROJECT_EXPLORER_WATCH_EVENT_CAPACITY);
    if (event_count < 0)
    {
      s_project_explorer_watch_reset(cache, root);
      ldki_editor_file_explorer_directory_cache_dirty(cache);
    }
    else if (event_count > 0)
    {
      ldki_editor_file_explorer_directory_cache_dirty(cache);
    }
  }

  asset_source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  if (asset_source && asset_source->revision != cache->asset_source_revision)
  {
    cache->asset_source_revision = asset_source->revision;
    ldki_editor_file_explorer_directory_cache_dirty(cache);
  }

  if (!cache->dirty)
  {
    return false;
  }

  now = ldk_os_time_ticks_get();
  if (ldk_os_time_ticks_interval_get_seconds(cache->dirty_ticks, now) <
      PROJECT_EXPLORER_CACHE_REFRESH_SECONDS)
  {
    return false;
  }

  s_project_explorer_directory_snapshots_clear(cache);
  cache->dirty = false;
  cache->dirty_ticks = 0;
  LDK_PROFILE_COUNTER_ADD("File Explorer Cache Refreshes", 1);
  return true;
}
