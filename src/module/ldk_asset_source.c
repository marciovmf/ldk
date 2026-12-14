#ifdef _WIN32
#define _CRT_RAND_S
#endif
#include <module/ldk_asset_source.h>

#include <ldk.h>

#include <stdx/stdx_io.h>
#include <stdx/stdx_ini.h>
#include <ctype.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#ifndef _WIN32
#include <sys/types.h>
#endif
#include <stdlib.h>
#include <string.h>

struct LDKAssetSourcePackage
{
  LDKPackage *package;
  XFSPath path;
  LDKAssetSourcePackage *next;
};

static void s_asset_source_revision_increment(LDKAssetSource *source)
{
  source->revision = source->revision == UINT64_MAX ? 1 : source->revision + 1;
}

bool ldk_asset_reference_is_guid(const char *reference)
{
  if (!reference || strncmp(reference, "guid:", 5) != 0 ||
      strlen(reference) != LDK_ASSET_REFERENCE_LENGTH)
    return false;
  for (u32 i = 5; i < LDK_ASSET_REFERENCE_LENGTH; ++i)
    if (!isxdigit((unsigned char)reference[i])) return false;
  return true;
}

bool ldk_asset_path_set(LDKAssetPath *out_path, const char *path)
{
  if (!out_path || (!ldk_package_path_is_valid(path) &&
                      !ldk_asset_reference_is_guid(path)))
  {
    return false;
  }

  size_t length = strlen(path);
  memcpy(out_path->buf, path, length + 1);
  out_path->length = length;
  return true;
}


static bool s_asset_source_absolute_path(const XFSPath *path, XFSPath *out)
{
  if (!path || !path->length) return false;
  if (x_fs_path_is_absolute(path))
  {
    *out = *path;
  }
  else
  {
    XFSPath cwd = {0};
    if (!x_fs_cwd_get(&cwd) || cwd.length >= sizeof(cwd.buf) ||
        !x_fs_path(out, cwd.buf, path->buf)) return false;
  }
  x_fs_path_normalize(out);
  return x_fs_path_is_absolute(out);
}

bool ldk_asset_source_path_from_filesystem(const LDKAssetSource *source,
    const XFSPath *path, LDKAssetPath *out_path)
{
  XFSPath root = {0}, physical = {0}, relative = {0};
  if (!source || !out_path ||
      !s_asset_source_absolute_path(&source->runtree_path, &root) ||
      !s_asset_source_absolute_path(path, &physical) ||
      !x_fs_path_relative_to(&root, &physical, &relative) ||
      !ldk_package_path_is_valid(relative.buf)) return false;
  return ldk_asset_path_set(out_path, relative.buf);
}

static i32 s_registry_find_guid(const LDKAssetSource *source, const char *guid)
{
  i32 low = 0, high = (i32)source->registry_count - 1;
  while (low <= high)
  {
    i32 mid = low + (high - low) / 2;
    i32 cmp = strcmp(source->registry[mid].guid, guid);
    if (cmp == 0) return mid;
    if (cmp < 0) low = mid + 1;
    else high = mid - 1;
  }
  return -low - 1;
}

static i32 s_registry_find_path(const LDKAssetSource *source, const char *path)
{
  for (u32 i = 0; i < source->registry_count; ++i)
    if (strcmp(source->registry[i].path.buf, path) == 0) return (i32)i;
  return -1;
}

/* Package identities are authoritative; referenced identities are also
 * persisted in the editable project registry. */
static const LDKPackageEntry *s_package_guid_find(
    const LDKAssetSource *source, const char *guid)
{
  for (const LDKAssetSourcePackage *node = source->packages; node; node = node->next)
  {
    const LDKPackageEntry *entry = ldk_package_entry_find_guid(node->package, guid);
    if (entry) return entry;
  }
  return NULL;
}

static const char *s_package_path_guid(const LDKAssetSource *source,
    const char *path)
{
  for (const LDKAssetSourcePackage *node = source->packages; node; node = node->next)
  {
    const LDKPackageEntry *entry = ldk_package_entry_find(node->package, path);
    if (entry) return ldk_package_entry_get_guid(entry);
  }
  return NULL;
}

static bool s_registry_insert(LDKAssetSource *source, const char *guid,
    const char *path)
{
  i32 pos = s_registry_find_guid(source, guid);
  const LDKPackageEntry *packaged = s_package_guid_find(source, guid);
  if (packaged && strcmp(ldk_package_entry_get_path(packaged), path) != 0)
    return false;
  LDKAssetPath validated = {0};
  if (pos >= 0 || ldk_asset_reference_is_guid(path) ||
      !ldk_package_path_is_valid(path) ||
      !ldk_asset_path_set(&validated, path)) return false;
  if (source->registry_count == source->registry_capacity)
  {
    u32 capacity = source->registry_capacity ? source->registry_capacity * 2u : 32u;
    if (capacity <= source->registry_capacity ||
        (size_t)capacity > SIZE_MAX / sizeof(*source->registry)) return false;
    LDKAssetRegistryEntry *next = realloc(source->registry,
        (size_t)capacity * sizeof(*next));
    if (!next) return false;
    source->registry = next;
    source->registry_capacity = capacity;
  }
  u32 index = (u32)(-pos - 1);
  memmove(&source->registry[index + 1], &source->registry[index],
      (size_t)(source->registry_count - index) * sizeof(*source->registry));
  LDKAssetRegistryEntry *entry = &source->registry[index];
  memcpy(entry->guid, guid, LDK_ASSET_GUID_LENGTH + 1u);
  entry->path = validated;
  ++source->registry_count;
  return true;
}

void ldk_asset_source_registry_clear(LDKAssetSource *source)
{
  if (!source) return;
  free(source->registry);
  source->registry = NULL;
  source->registry_count = 0;
  source->registry_capacity = 0;
  source->registry_manifest_path = (XFSPath){0};
  source->registry_dirty = false;
  ++source->registry_revision;
}

bool ldk_asset_source_registry_load(
    LDKAssetSource *source, const char *ini_path, bool editable)
{
  XIni ini = {0};
  XIniError error = {0};
  int section = -1;
  if (!source || !ini_path || !x_ini_load_file(ini_path, &ini, &error))
  {
    ldk_log_error("[Asset Registry] Cannot read '%s'.\n",
        ini_path ? ini_path : "<null>");
    return false;
  }
  ldk_asset_source_registry_clear(source);
  for (int i = 0; i < x_ini_section_count(&ini); ++i)
    if (strcmp(x_ini_section_name(&ini, i), "assets") == 0) section = i;
  if (section >= 0)
  {
    for (int i = 0; i < x_ini_key_count(&ini, section); ++i)
    {
      const char *key = x_ini_key_name(&ini, section, i);
      const char *path = x_ini_get(&ini, "assets", key, NULL);
      char guid[LDK_ASSET_GUID_LENGTH + 1u];
      if (strlen(key) != LDK_ASSET_GUID_LENGTH || !path)
      {
        ldk_log_error("[Asset Registry] Invalid GUID in '%s': '%s'.\n",
            ini_path, key);
        goto failed;
      }
      for (u32 j = 0; j < LDK_ASSET_GUID_LENGTH; ++j)
      {
        if (!isxdigit((unsigned char)key[j]))
        {
          ldk_log_error("[Asset Registry] Invalid GUID in '%s': '%s'.\n",
              ini_path, key);
          goto failed;
        }
        guid[j] = (char)tolower((unsigned char)key[j]);
      }
      guid[LDK_ASSET_GUID_LENGTH] = 0;
      if (!s_registry_insert(source, guid, path))
      {
        ldk_log_error("[Asset Registry] Duplicate/invalid asset '%s' in '%s'.\n",
            key, ini_path);
        goto failed;
      }
    }
  }
  if (editable && !x_fs_path_set(&source->registry_manifest_path, ini_path))
    goto failed;
  source->registry_dirty = false;
  x_ini_free(&ini);
  return true;
failed:
  x_ini_free(&ini);
  ldk_asset_source_registry_clear(source);
  return false;
}

bool ldk_asset_source_reference_resolve(const LDKAssetSource *source,
    const char *reference, LDKAssetPath *out_path)
{
  if (!source || !out_path || !reference) return false;
  if (ldk_asset_reference_is_guid(reference))
  {
    char guid[LDK_ASSET_GUID_LENGTH + 1u];
    for (u32 i = 0; i < LDK_ASSET_GUID_LENGTH; ++i)
      guid[i] = (char)tolower((unsigned char)reference[i + 5]);
    guid[LDK_ASSET_GUID_LENGTH] = 0;
    i32 index = s_registry_find_guid(source, guid);
    if (index < 0)
    {
      const LDKPackageEntry *entry = s_package_guid_find(source, guid);
      return entry && ldk_asset_path_set(out_path, ldk_package_entry_get_path(entry));
    }
    *out_path = source->registry[index].path;
    return true;
  }
  return ldk_package_path_is_valid(reference) &&
      ldk_asset_path_set(out_path, reference);
}

/* UUIDv4, with cryptographically random bytes from the operating system. */
static bool s_registry_generate_guid(char out[LDK_ASSET_GUID_LENGTH + 1u])
{
  u8 bytes[16];
#ifdef _WIN32
  for (size_t i = 0; i < sizeof(bytes); i += sizeof(unsigned int))
  {
    unsigned int value = 0;
    if (rand_s(&value) != 0) return false;
    memcpy(bytes + i, &value, sizeof(value));
  }
#else
  FILE *random = fopen("/dev/urandom", "rb");
  if (!random) return false;
  bool ok = fread(bytes, 1, sizeof(bytes), random) == sizeof(bytes);
  fclose(random);
  if (!ok) return false;
#endif
  bytes[6] = (u8)((bytes[6] & 0x0fu) | 0x40u);
  bytes[8] = (u8)((bytes[8] & 0x3fu) | 0x80u);
  static const char hex[] = "0123456789abcdef";
  for (u32 i = 0; i < 16; ++i)
  {
    out[i * 2] = hex[bytes[i] >> 4];
    out[i * 2 + 1] = hex[bytes[i] & 15];
  }
  out[32] = 0;
  return true;
}

static bool s_registry_reference_for_path(LDKAssetSource *source,
    const char *path, char out_reference[LDK_ASSET_REFERENCE_LENGTH + 1u],
    bool warn_missing)
{
  LDKAssetPath validated = {0};
  if (!source || !path || !out_reference ||
      !ldk_asset_path_set(&validated, path)) return false;
  if (ldk_asset_reference_is_guid(path))
  {
    LDKAssetPath resolved = {0};
    if (ldk_asset_source_reference_resolve(source, path, &resolved) &&
        s_package_path_guid(source, resolved.buf))
      return ldk_asset_source_reference_for_path(source, resolved.buf, out_reference);
    memcpy(out_reference, path, LDK_ASSET_REFERENCE_LENGTH + 1u);
    return true;
  }
  /* Prefer the package's original identity for new references. Existing
   * project aliases remain resolvable for backwards compatibility. */
  const char *package_guid = s_package_path_guid(source, path);
  if (package_guid)
  {
    if (source->registry_manifest_path.length &&
        s_registry_find_guid(source, package_guid) < 0)
    {
      if (!s_registry_insert(source, package_guid, path)) return false;
      ++source->registry_revision;
      source->registry_dirty = true;
    }
    snprintf(out_reference, LDK_ASSET_REFERENCE_LENGTH + 1u, "guid:%s", package_guid);
    return true;
  }
  /* No editable registry: the caller may retain the path. */
  if (!source->registry_manifest_path.length) return false;
  i32 index = s_registry_find_path(source, path);
  if (index < 0)
  {
    /* A legacy BOX must be rebuilt before assigning new identities. */
    for (const LDKAssetSourcePackage *node = source->packages; node; node = node->next)
      if (ldk_package_entry_find(node->package, path)) return false;
    char guid[LDK_ASSET_GUID_LENGTH + 1u];
    do {
      if (!s_registry_generate_guid(guid)) return false;
    } while (s_registry_find_guid(source, guid) >= 0 ||
             s_package_guid_find(source, guid));
    if (!s_registry_insert(source, guid, path)) return false;
    ++source->registry_revision;
    source->registry_dirty = true;
    index = s_registry_find_path(source, path);
    if (warn_missing)
      ldk_log_warning("[Asset Registry] Missing entry for '%s'; assigned "
          "guid:%s.\n", path, guid);
  }
  if (index < 0) return false;
  snprintf(out_reference, LDK_ASSET_REFERENCE_LENGTH + 1u,
      "guid:%s", source->registry[index].guid);
  return true;
}

bool ldk_asset_source_reference_for_path(LDKAssetSource *source,
    const char *path, char out_reference[LDK_ASSET_REFERENCE_LENGTH + 1u])
{
  return s_registry_reference_for_path(source, path, out_reference, true);
}

/* Stage the project manifest before replacing it. The runtime INI is a
 * derived build artifact, not part of the editor registry transaction. */
typedef struct LDKRegistryWriteFile
{
  XFSPath path;
  XFSPath temporary;
  XFSPath backup;
  bool backed_up;
  bool installed;
} LDKRegistryWriteFile;

static bool s_registry_write_path(
    XFSPath *out, const XFSPath *original, const char *suffix)
{
  char text[sizeof(out->buf)];
  int count = snprintf(text, sizeof(text), "%s%s", original->buf, suffix);
  return count >= 0 && (size_t)count < sizeof(text) &&
      x_fs_path_set(out, text);
}

static bool s_registry_write_prepare(
    LDKRegistryWriteFile *file, const XFSPath *path)
{
  file->path = *path;
  return x_fs_path_is_file(path) &&
      s_registry_write_path(&file->temporary, path, ".asset-registry.tmp") &&
      s_registry_write_path(&file->backup, path, ".asset-registry.bak") &&
      !x_fs_path_exists(&file->temporary) &&
      !x_fs_path_exists(&file->backup);
}

static bool s_registry_write_ini(
    const LDKAssetSource *source, const LDKRegistryWriteFile *file)
{
  XIni ini = {0};
  XIniError error = {0};
  if (!x_ini_load_file(file->path.buf, &ini, &error)) return false;
  (void)x_ini_remove_section(&ini, "assets");
  bool ok = true;
  for (u32 i = 0; i < source->registry_count && ok; ++i)
    ok = x_ini_set(&ini, "assets", source->registry[i].guid,
        source->registry[i].path.buf);
  if (ok) ok = x_ini_write_file(file->temporary.buf, &ini, &error);
  x_ini_free(&ini);
  return ok;
}

static bool s_registry_write_install(LDKRegistryWriteFile *file)
{
  if (!x_fs_file_rename(file->path.buf, file->backup.buf)) return false;
  file->backed_up = true;
  file->installed = x_fs_file_rename(file->temporary.buf, file->path.buf);
  return file->installed;
}

static bool s_registry_write_rollback(LDKRegistryWriteFile *file)
{
  if (file->installed && !x_fs_file_delete(file->path.buf)) return false;
  if (file->backed_up && !x_fs_file_rename(file->backup.buf, file->path.buf))
    return false;
  return true;
}

bool ldk_asset_source_registry_flush(LDKAssetSource *source)
{
  LDKRegistryWriteFile manifest = {0};
  if (!source) return false;
  if (!source->registry_dirty) return true;
  if (!source->registry_manifest_path.length ||
      !s_registry_write_prepare(&manifest, &source->registry_manifest_path))
    return false;

  bool ok = s_registry_write_ini(source, &manifest) &&
      s_registry_write_install(&manifest);
  if (!ok)
  {
    if (!s_registry_write_rollback(&manifest))
      ldk_log_error("[Asset Registry] Manifest rollback failed; recover "
          "the .asset-registry.bak file before editing the project.\n");
  }
  else
  {
    source->registry_dirty = false;
    if (manifest.backed_up) x_fs_file_delete(manifest.backup.buf);
  }
  if (manifest.temporary.length) x_fs_file_delete(manifest.temporary.buf);
  return ok;
}

typedef struct LDKRegistrySnapshot
{
  LDKAssetRegistryEntry *entries;
  u32 count;
  u64 revision;
  bool dirty;
} LDKRegistrySnapshot;

static bool s_registry_snapshot_take(
    const LDKAssetSource *source, LDKRegistrySnapshot *snapshot)
{
  snapshot->count = source->registry_count;
  snapshot->revision = source->registry_revision;
  snapshot->dirty = source->registry_dirty;
  snapshot->entries = NULL;
  if (!snapshot->count) return true;
  snapshot->entries = malloc((size_t)snapshot->count * sizeof(*snapshot->entries));
  if (!snapshot->entries) return false;
  memcpy(snapshot->entries, source->registry,
      (size_t)snapshot->count * sizeof(*snapshot->entries));
  return true;
}

static void s_registry_snapshot_restore(
    LDKAssetSource *source, const LDKRegistrySnapshot *snapshot)
{
  if (snapshot->count)
    memcpy(source->registry, snapshot->entries,
        (size_t)snapshot->count * sizeof(*snapshot->entries));
  source->registry_count = snapshot->count;
  source->registry_revision = snapshot->revision;
  source->registry_dirty = snapshot->dirty;
}

bool ldk_asset_source_reference_ensure(LDKAssetSource *source,
    const char *path, char out_reference[LDK_ASSET_REFERENCE_LENGTH + 1u])
{
  LDKAssetSourceFile file = {0};
  LDKAssetPath resolved = {0};
  if (!source || !out_reference ||
      !ldk_asset_source_reference_resolve(source, path, &resolved) ||
      !ldk_asset_source_find(source, resolved.buf, &file)) return false;

  const char *package_guid = s_package_path_guid(source, resolved.buf);
  i32 index = package_guid ? s_registry_find_guid(source, package_guid) :
      s_registry_find_path(source, resolved.buf);
  if (index >= 0)
  {
    if (!ldk_asset_source_registry_flush(source)) return false;
    snprintf(out_reference, LDK_ASSET_REFERENCE_LENGTH + 1u,
        "guid:%s", source->registry[index].guid);
    return true;
  }
  if (!source->registry_manifest_path.length)
  {
    if (!package_guid) return false;
    snprintf(out_reference, LDK_ASSET_REFERENCE_LENGTH + 1u,
        "guid:%s", package_guid);
    return true;
  }

  LDKRegistrySnapshot snapshot = {0};
  char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
  if (!s_registry_snapshot_take(source, &snapshot)) return false;
  bool ok = ldk_asset_source_reference_for_path(source, resolved.buf, reference) &&
      ldk_asset_source_registry_flush(source);
  if (ok)
    memcpy(out_reference, reference, sizeof(reference));
  else
    s_registry_snapshot_restore(source, &snapshot);
  free(snapshot.entries);
  return ok;
}

static bool s_registry_path_matches(
    const char *entry, const char *path, bool directory)
{
  size_t length = strlen(path);
  return strncmp(entry, path, length) == 0 &&
      (entry[length] == 0 || (directory && entry[length] == '/'));
}

static void s_registry_remove_path(
    LDKAssetSource *source, const char *path, bool directory)
{
  u32 write = 0;
  for (u32 read = 0; read < source->registry_count; ++read)
  {
    if (s_registry_path_matches(source->registry[read].path.buf, path, directory))
      continue;
    if (write != read) source->registry[write] = source->registry[read];
    ++write;
  }
  if (write != source->registry_count)
  {
    source->registry_count = write;
    source->registry_dirty = true;
  }
}

static bool s_registry_register_tree(LDKAssetSource *source,
    const char *path, bool directory, u32 depth, bool warn_missing)
{
  XFSPath physical = {0};
  if (depth > 48u || !ldk_package_path_is_valid(path) ||
      !x_fs_path(&physical, source->runtree_path.buf, path)) return false;
  if (!directory)
  {
    char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
    return x_fs_path_is_file(&physical) &&
        s_registry_reference_for_path(source, path, reference, warn_missing);
  }
  /* Do not follow directory links outside the project. */
  if (x_fs_is_symlink(physical.buf)) return false;
  XFSDireEntry entry = {0};
  XFSDireHandle *handle = x_fs_find_first_file(physical.buf, &entry);
  if (!handle) return false;
  bool ok = true;
  do
  {
    if (!strcmp(entry.name, ".") || !strcmp(entry.name, "..")) continue;
    char child[LDK_ASSET_PATH_MAX_LENGTH + 1u];
    int length = snprintf(child, sizeof(child), "%s/%s", path, entry.name);
    if (length < 0 || (size_t)length >= sizeof(child) ||
        !s_registry_register_tree(source, child, entry.is_directory != 0,
            depth + 1u, warn_missing))
    {
      ok = false;
      break;
    }
  } while (x_fs_find_next_file(handle, &entry));
  x_fs_find_close(handle);
  return ok;
}

bool ldk_asset_source_registry_register_path(LDKAssetSource *source,
    const char *path, bool directory, bool created)
{
  LDKRegistrySnapshot snapshot = {0};
  if (!source || !source->registry_manifest_path.length ||
      !ldk_package_path_is_valid(path) ||
      !s_registry_snapshot_take(source, &snapshot)) return false;
  if (created) s_registry_remove_path(source, path, directory);
  bool ok = s_registry_register_tree(source, path, directory, 0, !created) &&
      ldk_asset_source_registry_flush(source);
  if (!ok) s_registry_snapshot_restore(source, &snapshot);
  else ++source->registry_revision;
  free(snapshot.entries);
  return ok;
}

bool ldk_asset_source_registry_delete(LDKAssetSource *source,
    const char *path, bool directory)
{
  LDKRegistrySnapshot snapshot = {0};
  XFSPath physical = {0}, staged = {0};
  if (!source || !source->registry_manifest_path.length ||
      !ldk_package_path_is_valid(path) || !strcmp(path, "game.ini") ||
      !x_fs_path(&physical, source->runtree_path.buf, path) ||
      !(directory ? x_fs_path_is_directory(&physical)
                  : x_fs_path_is_file(&physical)) ||
      !s_registry_write_path(&staged, &physical, ".asset-registry-delete") ||
      x_fs_path_exists(&staged) ||
      !s_registry_snapshot_take(source, &snapshot)) return false;
  bool moved = directory ? x_fs_directory_rename(physical.buf, staged.buf)
                         : x_fs_file_rename(physical.buf, staged.buf);
  if (!moved)
  {
    free(snapshot.entries);
    return false;
  }
  s_registry_remove_path(source, path, directory);
  bool ok = ldk_asset_source_registry_flush(source);
  if (!ok)
  {
    s_registry_snapshot_restore(source, &snapshot);
    bool restored = directory ? x_fs_directory_rename(staged.buf, physical.buf)
                              : x_fs_file_rename(staged.buf, physical.buf);
    if (!restored)
      ldk_log_error("[Asset Registry] Delete rollback failed: '%s'.\n", staged.buf);
  }
  else
  {
    ++source->registry_revision;
    /* The original name and GUID are now retired. A failed cleanup must
     * not resurrect them; the staging path can be removed manually. */
    bool deleted = directory ? x_fs_directory_delete_recursive(staged.buf)
                             : x_fs_file_delete(staged.buf);
    if (!deleted)
      ldk_log_error("[Asset Registry] Could not remove staged deletion '%s'.\n",
          staged.buf);
  }
  free(snapshot.entries);
  return ok;
}

bool ldk_asset_source_registry_move(LDKAssetSource *source,
    const char *old_path, const char *new_path, bool directory)
{
  LDKRegistrySnapshot snapshot = {0};
  LDKAssetPath *previous = NULL;
  if (!source || !source->registry_manifest_path.length ||
      ldk_asset_reference_is_guid(old_path) ||
      ldk_asset_reference_is_guid(new_path) ||
      !ldk_package_path_is_valid(old_path) ||
      !ldk_package_path_is_valid(new_path) ||
      !s_registry_snapshot_take(source, &snapshot)) return false;
  if (!strcmp(old_path, new_path))
  {
    free(snapshot.entries);
    return ldk_asset_source_registry_register_path(source, new_path,
        directory, false);
  }
  XFSPath old_physical = {0};
  if ((directory && (s_registry_path_matches(new_path, old_path, true) ||
                        s_registry_path_matches(old_path, new_path, true))) ||
      !x_fs_path(&old_physical, source->runtree_path.buf, old_path) ||
      x_fs_path_exists(&old_physical)) goto rollback;
  /* The caller checked the destination did not exist before moving. Any
   * previous mapping there belongs to a deleted asset, not the moved one. */
  s_registry_remove_path(source, new_path, directory);
  size_t old_len = strlen(old_path);
  previous = malloc(sizeof(*previous) *
      (source->registry_count ? source->registry_count : 1u));
  if (!previous) goto rollback;
  for (u32 i = 0; i < source->registry_count; ++i)
    previous[i] = source->registry[i].path;
  for (u32 i = 0; i < source->registry_count; ++i)
  {
    LDKAssetRegistryEntry *entry = &source->registry[i];
    if (!s_registry_path_matches(entry->path.buf, old_path, directory))
      continue;
    char joined[LDK_ASSET_PATH_MAX_LENGTH + 1u];
    int length = snprintf(joined, sizeof(joined), "%s%s", new_path,
        entry->path.buf + old_len);
    if (length < 0 || (size_t)length >= sizeof(joined) ||
        !ldk_package_path_is_valid(joined) ||
        !ldk_asset_path_set(&entry->path, joined)) goto rollback;
    const LDKPackageEntry *packaged = s_package_guid_find(source, entry->guid);
    if (packaged && strcmp(ldk_package_entry_get_path(packaged), entry->path.buf) != 0)
      goto rollback;
    source->registry_dirty = true;
  }
  for (u32 i = 0; i < source->registry_count; ++i)
    for (u32 j = i + 1; j < source->registry_count; ++j)
      if (strcmp(source->registry[i].path.buf,
              source->registry[j].path.buf) == 0 &&
          strcmp(previous[i].buf, previous[j].buf) != 0)
        goto rollback;
  /* Register previously unreferenced files too. The caller has already
   * moved the filesystem path, so discovery uses the destination. */
  if (!s_registry_register_tree(source, new_path, directory, 0, true) ||
      !ldk_asset_source_registry_flush(source)) goto rollback;
  ++source->registry_revision;
  free(previous);
  free(snapshot.entries);
  return true;
rollback:
  free(previous);
  s_registry_snapshot_restore(source, &snapshot);
  free(snapshot.entries);
  return false;
}

void ldk_asset_source_registry_touch(LDKAssetSource *source)
{
  if (source) ++source->registry_revision;
}

u32 ldk_asset_source_registry_count(const LDKAssetSource *source)
{
  return source ? source->registry_count : 0;
}

bool ldk_asset_source_registry_at(const LDKAssetSource *source,
    u32 index, LDKAssetRegistryEntry *out_entry)
{
  if (!source || !out_entry || index >= source->registry_count) return false;
  *out_entry = source->registry[index];
  return true;
}

bool ldk_asset_source_registry_prune(LDKAssetSource *source,
    const char (*guids)[LDK_ASSET_GUID_LENGTH + 1u], u32 count,
    u64 expected_revision)
{
  if (!source || (count && !guids) ||
      expected_revision != source->registry_revision) return false;
  u32 original_count = source->registry_count;
  LDKAssetRegistryEntry *original = NULL;
  if (count && original_count)
  {
    original = malloc((size_t)original_count * sizeof(*original));
    if (!original) return false;
    memcpy(original, source->registry,
        (size_t)original_count * sizeof(*original));
  }
  u32 removed = 0;
  for (u32 i = 0; i < count; ++i)
  {
    i32 index = s_registry_find_guid(source, guids[i]);
    if (index < 0) continue;
    LDKAssetSourceFile file = {0};
    if (ldk_asset_source_find(source, source->registry[index].path.buf, &file))
      continue;
    memmove(&source->registry[index], &source->registry[index + 1],
        (size_t)(source->registry_count - (u32)index - 1u) *
            sizeof(*source->registry));
    --source->registry_count;
    ++removed;
  }
  if (!removed)
  {
    free(original);
    return true;
  }
  bool was_dirty = source->registry_dirty;
  source->registry_dirty = true;
  if (!ldk_asset_source_registry_flush(source))
  {
    memcpy(source->registry, original,
        (size_t)original_count * sizeof(*original));
    source->registry_count = original_count;
    source->registry_dirty = was_dirty;
    free(original);
    return false;
  }
  ++source->registry_revision;
  free(original);
  return true;
}

bool ldk_asset_source_initialize(
    LDKAssetSource *source, const char *runtree_path)
{
  if (!source || !runtree_path || !runtree_path[0])
  {
    return false;
  }

  memset(source, 0, sizeof(*source));
  return ldk_asset_source_runtree_set(source, runtree_path);
}

void ldk_asset_source_terminate(LDKAssetSource *source)
{
  if (!source)
  {
    return;
  }

  LDKAssetSourcePackage *node = source->packages;
  while (node)
  {
    LDKAssetSourcePackage *next = node->next;
    ldk_package_close(node->package);
    free(node);
    node = next;
  }

  ldk_asset_source_registry_clear(source);
  memset(source, 0, sizeof(*source));
}

bool ldk_asset_source_runtree_set(
    LDKAssetSource *source, const char *runtree_path)
{
  XFSPath path;

  if (!source || !runtree_path || !runtree_path[0] ||
      !x_fs_path_set(&path, runtree_path))
  {
    return false;
  }

  x_fs_path_normalize(&path);
  ldk_asset_source_registry_clear(source);
  source->runtree_path = path;
  s_asset_source_revision_increment(source);
  return true;
}

static bool s_package_registry_validate(const LDKAssetSource *source,
    const LDKPackage *package, const char *filename)
{
  for (u32 i = 0; i < ldk_package_entry_count(package); ++i)
  {
    const LDKPackageEntry *entry = ldk_package_entry_at(package, i);
    const char *guid = ldk_package_entry_get_guid(entry);
    if (!guid) continue;
    const char *path = ldk_package_entry_get_path(entry);
    i32 local = s_registry_find_guid(source, guid);
    const LDKPackageEntry *other = s_package_guid_find(source, guid);
    const char *path_guid = s_package_path_guid(source, path);
    if ((local >= 0 && strcmp(source->registry[local].path.buf, path) != 0) ||
        (other && strcmp(ldk_package_entry_get_path(other), path) != 0) ||
        (path_guid && strcmp(path_guid, guid) != 0))
    {
      ldk_log_error("[Asset Registry] Conflicting BOX identity in '%s': guid:%s -> '%s'.\n",
          filename, guid, path);
      return false;
    }
  }
  return true;
}

LDKAssetSourcePackage *ldk_asset_source_package_open(
    LDKAssetSource *source, const char *path)
{
  XFSPath physical_path;
  LDKPackage *package;
  LDKAssetSourcePackage *node;

  if (!source || !path || !path[0] ||
      !x_fs_path_set(&physical_path, path))
  {
    return NULL;
  }

  x_fs_path_normalize(&physical_path);
  package = ldk_package_open(x_fs_path_cstr(&physical_path));
  if (!package)
  {
    return NULL;
  }

  if (!s_package_registry_validate(source, package, physical_path.buf))
  {
    ldk_package_close(package);
    return NULL;
  }
  node = (LDKAssetSourcePackage *)malloc(sizeof(*node));
  if (!node)
  {
    ldk_package_close(package);
    return NULL;
  }

  node->package = package;
  node->path = physical_path;
  node->next = source->packages;
  source->packages = node;
  ++source->registry_revision;
  s_asset_source_revision_increment(source);
  return node;
}

bool ldk_asset_source_package_close(
    LDKAssetSource *source, LDKAssetSourcePackage *package)
{
  LDKAssetSourcePackage **link;

  if (!source || !package)
  {
    return false;
  }

  link = &source->packages;
  while (*link)
  {
    if (*link == package)
    {
      LDKAssetSourcePackage *node = *link;
      *link = node->next;
      ldk_package_close(node->package);
      free(node);
      ++source->registry_revision;
      s_asset_source_revision_increment(source);
      return true;
    }
    link = &(*link)->next;
  }

  return false;
}

const XFSPath *ldk_asset_source_package_path_get(
    const LDKAssetSource *source, const LDKPackage *package)
{
  if (!source || !package) return NULL;
  for (LDKAssetSourcePackage *node = source->packages; node; node = node->next)
  {
    if (node->package == package) return &node->path;
  }
  return NULL;
}

bool ldk_asset_source_find(const LDKAssetSource *source, const char *path,
    LDKAssetSourceFile *out_file)
{
  LDKAssetPath asset_path;
  LDKAssetSourcePackage *node;
  const LDKPackageEntry *entry;
  XFSPath filesystem_path;
  FSFileStat stat;

  if (!source || !out_file ||
      !ldk_asset_source_reference_resolve(source, path, &asset_path))
  {
    return false;
  }

  memset(out_file, 0, sizeof(*out_file));

  node = source->packages;
  while (node)
  {
    entry = ldk_package_entry_find(node->package, asset_path.buf);
    if (entry)
    {
      out_file->origin = LDK_ASSET_SOURCE_ORIGIN_PACKAGE;
      out_file->size = ldk_package_entry_get_size(entry);
      out_file->location.package.package = node->package;
      out_file->location.package.entry = entry;
      return true;
    }
    node = node->next;
  }

  if (!x_fs_path(&filesystem_path,
          x_fs_path_cstr(&source->runtree_path), asset_path.buf))
  {
    return false;
  }

  x_fs_path_normalize(&filesystem_path);
  if (!x_fs_path_is_file(&filesystem_path) ||
      !x_fs_file_stat(x_fs_path_cstr(&filesystem_path), &stat))
  {
    return false;
  }

  out_file->origin = LDK_ASSET_SOURCE_ORIGIN_FILESYSTEM;
  out_file->size = (u64)stat.size;
  out_file->location.filesystem_path = filesystem_path;
  return true;
}

u64 ldk_asset_source_file_size(const LDKAssetSourceFile *file)
{
  return file ? file->size : 0;
}

typedef struct LDKAssetSourceAsyncReadContext
{
  LDKAssetSourceFile file;
  u64 offset;
  void *out_data;
  u64 size;
  u64 *out_read;
} LDKAssetSourceAsyncReadContext;

static bool s_filesystem_seek(FILE *file, u64 offset)
{
#ifdef _WIN32
  return offset <= (u64)INT64_MAX &&
         _fseeki64(file, (int64_t)offset, SEEK_SET) == 0;
#else
  return offset <= (u64)INT64_MAX &&
         fseeko(file, (off_t)offset, SEEK_SET) == 0;
#endif
}

bool ldk_asset_source_file_read_at(const LDKAssetSourceFile *file,
    u64 offset, void *out_data, u64 size, u64 *out_read)
{
  u64 read_size;

  if (out_read)
  {
    *out_read = 0;
  }

  if (!file || file->origin == LDK_ASSET_SOURCE_ORIGIN_NONE ||
      offset > file->size)
  {
    return false;
  }

  read_size = file->size - offset;
  if (read_size > size)
  {
    read_size = size;
  }

  if (read_size > 0 && !out_data)
  {
    return false;
  }

  if (file->origin == LDK_ASSET_SOURCE_ORIGIN_PACKAGE)
  {
    return ldk_package_entry_read_at(file->location.package.package,
        file->location.package.entry, offset, out_data, read_size, out_read);
  }

  if (file->origin == LDK_ASSET_SOURCE_ORIGIN_FILESYSTEM)
  {
    FILE *input = fopen(
        x_fs_path_cstr(&file->location.filesystem_path), "rb");
    u8 *cursor = (u8 *)out_data;
    u64 total = 0;

    if (!input)
    {
      return false;
    }

    if (read_size > 0 && !s_filesystem_seek(input, offset))
    {
      fclose(input);
      return false;
    }

    while (total < read_size)
    {
      u64 remaining = read_size - total;
      size_t chunk = remaining > (u64)SIZE_MAX ? SIZE_MAX : (size_t)remaining;
      size_t count = fread(cursor, 1, chunk, input);
      cursor += count;
      total += (u64)count;
      if (count < chunk)
      {
        if (ferror(input))
        {
          fclose(input);
          return false;
        }
        break;
      }
    }

    fclose(input);
    if (out_read)
    {
      *out_read = total;
    }
    return true;
  }

  return false;
}

static bool s_asset_source_file_read_async(void *user_data)
{
  LDKAssetSourceAsyncReadContext *context =
      (LDKAssetSourceAsyncReadContext *)user_data;
  bool result = ldk_asset_source_file_read_at(&context->file,
      context->offset, context->out_data, context->size, context->out_read);
  free(context);
  return result;
}

LDKAsyncRead ldk_asset_source_file_read_at_async(
    const LDKAssetSourceFile *file, u64 offset, void *out_data, u64 size,
    u64 *out_read)
{
  LDKAsyncRead result = {0};
  LDKAssetSourceAsyncReadContext *context;
  LDKJobs *jobs;

  if (out_read)
  {
    *out_read = 0;
  }

  if (!file || file->origin == LDK_ASSET_SOURCE_ORIGIN_NONE ||
      offset > file->size ||
      (size > 0 && offset < file->size && !out_data))
  {
    return result;
  }

  jobs = (LDKJobs *)ldk_module_get(LDK_MODULE_JOBS);
  if (!jobs)
  {
    return result;
  }

  context = (LDKAssetSourceAsyncReadContext *)malloc(sizeof(*context));
  if (!context)
  {
    return result;
  }

  context->file = *file;
  context->offset = offset;
  context->out_data = out_data;
  context->size = size;
  context->out_read = out_read;

  result = ldk_jobs_submit(jobs, s_asset_source_file_read_async, context);
  if (!ldk_async_result_is_valid(result))
  {
    free(context);
  }

  return result;
}

LDKAsyncRead ldk_asset_source_file_read_async(
    const LDKAssetSourceFile *file, void *out_data, u64 out_size)
{
  LDKAsyncRead result = {0};

  if (!file || out_size < file->size ||
      (file->size > 0 && !out_data))
  {
    return result;
  }

  return ldk_asset_source_file_read_at_async(
      file, 0, out_data, file->size, NULL);
}

bool ldk_asset_source_file_read(
    const LDKAssetSourceFile *file, void *out_data, u64 out_size)
{
  u64 read_size = 0;

  if (!file || out_size < file->size ||
      (file->size > 0 && !out_data))
  {
    return false;
  }

  return ldk_asset_source_file_read_at(
             file, 0, out_data, file->size, &read_size) &&
         read_size == file->size;
}

bool ldk_asset_source_file_write(const LDKAssetSource *source,
    const char *path, const void *data, u64 size)
{
  LDKAssetPath asset_path;
  XFSPath filesystem_path;
  XFile *output;

  if (!source || !ldk_asset_source_reference_resolve(source, path, &asset_path) ||
      size > (u64)SIZE_MAX || (size > 0 && !data) ||
      !x_fs_path(&filesystem_path,
          x_fs_path_cstr(&source->runtree_path), asset_path.buf))
  {
    return false;
  }

  x_fs_path_normalize(&filesystem_path);
  output = x_io_open(x_fs_path_cstr(&filesystem_path), "wb");
  if (!output)
  {
    return false;
  }

  bool ok = x_io_write(output, data, (size_t)size) == (size_t)size;
  x_io_close(output);
  return ok;
}
