/**
 * # Asset sources
 *
 * Runtime asset byte source
 *
 * Resolves logical asset paths against open .box packages first and the
 * configured runtree directory second. It is not a general virtual filesystem;
 * it only resolves packageable asset content.
 */

#ifndef LDK_ASSET_SOURCE_H
#define LDK_ASSET_SOURCE_H

#include <ldk_asset.h>
#include <ldk_common.h>
#include <ldk_package.h>
#include <module/ldk_jobs.h>
#include <stdx/stdx_filesystem.h>

#ifdef __cplusplus
extern "C"
{
#endif

  /** @group ldk.module.asset_source */
  typedef struct LDKAssetSourcePackage LDKAssetSourcePackage;
  /** @group ldk.module.asset_source */
  typedef LDKAsyncResult LDKAsyncRead;

  /** @group ldk.module.asset_source */
  typedef enum LDKAssetSourceOrigin
  {
    LDK_ASSET_SOURCE_ORIGIN_NONE = 0,
    LDK_ASSET_SOURCE_ORIGIN_PACKAGE,
    LDK_ASSET_SOURCE_ORIGIN_FILESYSTEM,
  } LDKAssetSourceOrigin;

  /** @group ldk.module.asset_source */
  typedef struct LDKAssetSourceFile
  {
    LDKAssetSourceOrigin origin;
    u64 size;
    union
    {
      struct
      {
        LDKPackage *package;
        const LDKPackageEntry *entry;
      } package;
      XFSPath filesystem_path;
    } location;
  } LDKAssetSourceFile;

  /** Persistent identifier for a project asset. */
#define LDK_ASSET_GUID_LENGTH 32u
#define LDK_ASSET_REFERENCE_LENGTH (5u + LDK_ASSET_GUID_LENGTH)

  /** @group ldk.module.asset_source */
  typedef struct LDKAssetRegistryEntry
  {
    char guid[LDK_ASSET_GUID_LENGTH + 1u];
    LDKAssetPath path;
  } LDKAssetRegistryEntry;

  /** @group ldk.module.asset_source */
  typedef struct LDKAssetSource
  {
    XFSPath runtree_path;
    LDKAssetSourcePackage *packages;
    u64 revision;
    LDKAssetRegistryEntry *registry;
    u32 registry_count;
    u32 registry_capacity;
    u64 registry_revision;
    XFSPath registry_manifest_path; /* Nonempty only for an editable project. */
    bool registry_dirty;
  } LDKAssetSource;

  /* Asset paths name packageable content below RunTree. They are always
   * relative, use '/', and never contain the RunTree directory itself. */
  /**
   * @brief Set the asset path.
   * @param out_path Receives the resulting path.
   * @param path Path identifying the file or resource.
   * @return True if the operation succeeds; false otherwise.
   * @group ldk.module.asset_source
   */
  LDK_API bool ldk_asset_path_set(LDKAssetPath *out_path, const char *path);

  /**
   * @brief Initialize the asset source.
   * @param source Source object or source data for this operation.
   * @param runtree_path Path of the runtree.
   * @return True if the operation succeeds; false otherwise.
   * @group ldk.module.asset_source
   */
  LDK_API bool ldk_asset_source_initialize(
      LDKAssetSource *source, const char *runtree_path);
  /**
   * @brief Shut down the asset source.
   * @param source Source object or source data for this operation.
   * @group ldk.module.asset_source
   */
  LDK_API void ldk_asset_source_terminate(LDKAssetSource *source);
  /**
   * @brief Set the asset source runtree.
   * @param source Source object or source data for this operation.
   * @param runtree_path Path of the runtree.
   * @return True if the operation succeeds; false otherwise.
   * @group ldk.module.asset_source
   */
  LDK_API bool ldk_asset_source_runtree_set(
      LDKAssetSource *source, const char *runtree_path);

  /* Convert an absolute or cwd-relative filesystem path below the configured
   * runtree to a logical asset path. Does not resolve packages or GUIDs and
   * does not require the file to exist (e.g. a Save As destination). */
  LDK_API bool ldk_asset_source_path_from_filesystem(
      const LDKAssetSource *source, const XFSPath *path,
      LDKAssetPath *out_path);

  /* GUID references have the form guid:<32 lowercase/uppercase hex digits>.
   * Ordinary logical paths remain valid and are never implicitly registered. */
  LDK_API bool ldk_asset_reference_is_guid(const char *reference);

  /* Load the [assets] section from a project .ldk or runtime game.ini.
   * Editable manifests may register and persist new identities. */
  LDK_API bool ldk_asset_source_registry_load(
      LDKAssetSource *source, const char *ini_path, bool editable);
  LDK_API void ldk_asset_source_registry_clear(LDKAssetSource *source);

  /* Resolve a GUID from the project registry or mounted BOX identities.
   * Ordinary paths pass through.
   * Unknown GUIDs never silently fall back to filesystem paths. */
  LDK_API bool ldk_asset_source_reference_resolve(
      const LDKAssetSource *source, const char *reference,
      LDKAssetPath *out_path);

  /* Editor serialization: persist the BOX identity for a referenced package path,
   * or register a loose project path.
   * The resulting identifier is stored in caller-provided memory. */
  LDK_API bool ldk_asset_source_reference_for_path(
      LDKAssetSource *source, const char *path,
      char out_reference[LDK_ASSET_REFERENCE_LENGTH + 1u]);

  /* Ensure an existing asset has a persistent reference. Missing entries in
   * an editable registry are added immediately. Unknown GUIDs cannot be
   * recovered without a path. A read-only registry is never modified. */
  LDK_API bool ldk_asset_source_reference_ensure(LDKAssetSource *source,
      const char *path, char out_reference[LDK_ASSET_REFERENCE_LENGTH + 1u]);

  /* Write pending registry changes to the editable project .ldk only.
   * The runtime game.ini is derived from the project during build. */
  LDK_API bool ldk_asset_source_registry_flush(LDKAssetSource *source);

  /* Register an existing filesystem asset (or a directory tree) and persist
   * its identity. A newly created/copied path replaces stale identities at
   * that path; updating an existing asset preserves its identity. */
  LDK_API bool ldk_asset_source_registry_register_path(LDKAssetSource *source,
      const char *path, bool directory, bool created);

  /* Delete a filesystem asset or directory and retire its identities.
   * Filesystem and registry changes are rolled back if persistence fails. */
  LDK_API bool ldk_asset_source_registry_delete(LDKAssetSource *source,
      const char *path, bool directory);

  /* Called after a successful, non-overwriting filesystem move. Retires
   * stale destination identities and updates all registered descendants. */
  LDK_API bool ldk_asset_source_registry_move(LDKAssetSource *source,
      const char *old_path, const char *new_path, bool directory);

  /* Project-owned entries only, for the editor's validation snapshot.
   * Only referenced BOX identities are persisted here; unreferenced entries
   * remain in the mounted package. */
  LDK_API void ldk_asset_source_registry_touch(LDKAssetSource *source);
  LDK_API u32 ldk_asset_source_registry_count(const LDKAssetSource *source);
  LDK_API bool ldk_asset_source_registry_at(const LDKAssetSource *source,
      u32 index, LDKAssetRegistryEntry *out_entry);
  LDK_API bool ldk_asset_source_registry_prune(LDKAssetSource *source,
      const char (*guids)[LDK_ASSET_GUID_LENGTH + 1u], u32 count,
      u64 expected_revision);

  /* Opens a package from a physical filesystem path and prepends it to the
   * package lookup list. Package files are not assets and are not resolved
   * relative to RunTree. */
  /**
   * @brief Attach a BOX package as an asset source.
   * @param source Source object or source data for this operation.
   * @param path Path identifying the file or resource.
   * @return Pointer to the requested object or data; NULL when unavailable.
   * @group ldk.module.asset_source
   */
  LDK_API LDKAssetSourcePackage *ldk_asset_source_package_open(
      LDKAssetSource *source, const char *path);
  /**
   * @brief Close a package currently used as an asset source.
   * @param source Source object or source data for this operation.
   * @param package Opened package used by this operation.
   * @return True if the operation succeeds; false otherwise.
   * @group ldk.module.asset_source
   */
  LDK_API bool ldk_asset_source_package_close(
      LDKAssetSource *source, LDKAssetSourcePackage *package);

  /* Physical path of an open package owned by this source. */
  /**
   * @brief Get the asset source package path.
   * @param source Source object or source data for this operation.
   * @param package Opened package used by this operation.
   * @return Pointer to the requested object or data; NULL when unavailable.
   * @group ldk.module.asset_source
   */
  LDK_API const XFSPath *ldk_asset_source_package_path_get(
      const LDKAssetSource *source, const LDKPackage *package);

  /* Resolves path using the fixed policy:
   *   1. first matching open package
   *   2. runtree/path on the local filesystem
   *   3. failure
   *
   * Logical paths use the same relative '/' path rules as package entries.
   * A package-backed result remains valid until that package is closed. */
  /**
   * @brief Find an asset by logical path in the source configuration.
   * @param source Source object or source data for this operation.
   * @param path Path identifying the file or resource.
   * @param out_file Receives the resulting file.
   * @return True if the operation succeeds; false otherwise.
   * @group ldk.module.asset_source
   */
  LDK_API bool ldk_asset_source_find(const LDKAssetSource *source,
      const char *path, LDKAssetSourceFile *out_file);

  /**
   * @brief Get the byte size of an asset-source file.
   * @param file File used by this operation.
   * @return Size of the result, in bytes where applicable.
   * @group ldk.module.asset_source
   */
  LDK_API u64 ldk_asset_source_file_size(const LDKAssetSourceFile *file);

  /* Reads up to size bytes starting at offset. Reaching the end of the file is
   * not an error; out_read receives the bytes read. */
  /**
   * @brief Read bytes from an asset source file at the given offset.
   * @param file File used by this operation.
   * @param offset Byte offset into the resource or entry.
   * @param out_data Destination buffer for the resulting data.
   * @param size Size of the data or region, in bytes where applicable.
   * @param out_read Receives the number of bytes actually read.
   * @return True if the operation succeeds; false otherwise.
   * @group ldk.module.asset_source
   */
  LDK_API bool ldk_asset_source_file_read_at(const LDKAssetSourceFile *file,
      u64 offset, void *out_data, u64 size, u64 *out_read);

  /* Schedules the same read operation on the engine Jobs module. out_data and
   * out_read, when provided, must remain valid until the result completes. */
  /**
   * @brief Begin asynchronous reading from an asset file at an offset.
   * @param file File used by this operation.
   * @param offset Byte offset into the resource or entry.
   * @param out_data Destination buffer for the resulting data.
   * @param size Size of the data or region, in bytes where applicable.
   * @param out_read Receives the number of bytes actually read.
   * @return The requested value.
   * @group ldk.module.asset_source
   */
  LDK_API LDKAsyncRead ldk_asset_source_file_read_at_async(
      const LDKAssetSourceFile *file, u64 offset, void *out_data, u64 size,
      u64 *out_read);

  /* Schedules a complete file read on the engine Jobs module. */
  /**
   * @brief Begin asynchronous reading of an asset file.
   * @param file File used by this operation.
   * @param out_data Destination buffer for the resulting data.
   * @param out_size Receives or specifies the byte size of the output buffer, as defined by the operation.
   * @return The requested value.
   * @group ldk.module.asset_source
   */
  LDK_API LDKAsyncRead ldk_asset_source_file_read_async(
      const LDKAssetSourceFile *file, void *out_data, u64 out_size);

  /* Reads the complete file into caller-owned memory. out_size must be at
   * least ldk_asset_source_file_size(file). */
  /**
   * @brief Read the asset source file.
   * @param file File used by this operation.
   * @param out_data Destination buffer for the resulting data.
   * @param out_size Receives or specifies the byte size of the output buffer, as defined by the operation.
   * @return True if the operation succeeds; false otherwise.
   * @group ldk.module.asset_source
   */
  LDK_API bool ldk_asset_source_file_read(
      const LDKAssetSourceFile *file, void *out_data, u64 out_size);

  /* Writes a loose asset below RunTree. Open packages are read-only. */
  /**
   * @brief Write the asset source file.
   * @param source Source object or source data for this operation.
   * @param path Path identifying the file or resource.
   * @param data Source data or system-owned context for this operation.
   * @param size Size of the data or region, in bytes where applicable.
   * @return True if the operation succeeds; false otherwise.
   * @group ldk.module.asset_source
   */
  LDK_API bool ldk_asset_source_file_write(const LDKAssetSource *source,
      const char *path, const void *data, u64 size);

#ifdef __cplusplus
}
#endif

#endif /* LDK_ASSET_SOURCE_H */
