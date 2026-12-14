#if defined(LDK_SHAREDLIB)
#define X_IMPL_FILESYSTEM
#define X_IMPL_STRING
#endif

#include <ldk_package.h>
#include <module/ldk_asset_source.h>
#include <stdx/stdx_filesystem.h>

#define X_IMPL_TEST
#include <stdx/stdx_test.h>

#include <stdio.h>
#include <string.h>

static bool s_write_file(const XFSPath *path, const void *data, size_t size)
{
  FILE *file = fopen(x_fs_path_cstr(path), "wb");
  if (!file)
  {
    return false;
  }

  bool ok = size == 0 || fwrite(data, 1, size, file) == size;
  if (fclose(file) != 0)
  {
    ok = false;
  }
  return ok;
}

static bool s_test_root_create(const char *name, XFSPath *out_root)
{
  XFSPath temp;

  if (x_fs_get_temp_folder(&temp) == 0 ||
      !x_fs_path(out_root, x_fs_path_cstr(&temp), name))
  {
    return false;
  }

  x_fs_path_normalize(out_root);
  if (x_fs_path_exists(out_root) &&
      !x_fs_directory_delete_recursive(x_fs_path_cstr(out_root)))
  {
    return false;
  }

  return x_fs_directory_create_recursive(x_fs_path_cstr(out_root));
}

static bool s_package_create(const XFSPath *box_path,
    const XFSPath *source_path, const char *package_path)
{
  LDKPackageWriter *writer =
      ldk_package_writer_create(x_fs_path_cstr(box_path));
  if (!writer)
  {
    return false;
  }

  bool ok = ldk_package_writer_add_file(writer,
                x_fs_path_cstr(source_path), package_path,
                LDK_PACKAGE_COMPRESSION_NONE) &&
            ldk_package_writer_finalize(writer);
  ldk_package_writer_destroy(writer);
  return ok;
}

static int test_asset_source_package_precedes_filesystem(void)
{
  static const char filesystem_data[] = "filesystem";
  static const char package_data[] = "package";
  XFSPath root;
  XFSPath assets;
  XFSPath local_path;
  XFSPath package_source_path;
  XFSPath box_path;
  LDKAssetSource source;
  LDKAssetSourceFile file;
  char buffer[32] = {0};

  ASSERT_TRUE(s_test_root_create("ldk-asset-source-priority", &root));
  ASSERT_TRUE(x_fs_path(&assets, x_fs_path_cstr(&root), "assets"));
  ASSERT_TRUE(x_fs_directory_create_recursive(x_fs_path_cstr(&assets)));
  ASSERT_TRUE(x_fs_path(
      &local_path, x_fs_path_cstr(&assets), "value.bin"));
  ASSERT_TRUE(x_fs_path(
      &package_source_path, x_fs_path_cstr(&root), "package-source.bin"));
  ASSERT_TRUE(x_fs_path(&box_path, x_fs_path_cstr(&root), "base.box"));
  ASSERT_TRUE(s_write_file(
      &local_path, filesystem_data, sizeof(filesystem_data) - 1));
  ASSERT_TRUE(s_write_file(
      &package_source_path, package_data, sizeof(package_data) - 1));
  ASSERT_TRUE(s_package_create(
      &box_path, &package_source_path, "assets/value.bin"));

  ASSERT_TRUE(ldk_asset_source_initialize(
      &source, x_fs_path_cstr(&root)));
  LDKAssetSourcePackage *package =
      ldk_asset_source_package_open(&source, x_fs_path_cstr(&box_path));
  ASSERT_TRUE(package != NULL);

  ASSERT_TRUE(ldk_asset_source_find(&source, "assets/value.bin", &file));
  ASSERT_EQ(file.origin, LDK_ASSET_SOURCE_ORIGIN_PACKAGE);
  ASSERT_EQ(ldk_asset_source_file_size(&file), sizeof(package_data) - 1);
  ASSERT_TRUE(ldk_asset_source_file_read(&file, buffer, sizeof(buffer)));
  ASSERT_TRUE(memcmp(buffer, package_data, sizeof(package_data) - 1) == 0);

  memset(buffer, 0, sizeof(buffer));
  u64 partial_size = 0;
  ASSERT_TRUE(ldk_asset_source_file_read_at(
      &file, 1, buffer, 3, &partial_size));
  ASSERT_EQ(partial_size, 3u);
  ASSERT_TRUE(memcmp(buffer, package_data + 1, 3) == 0);

  ASSERT_TRUE(ldk_asset_source_package_close(&source, package));
  memset(buffer, 0, sizeof(buffer));
  ASSERT_TRUE(ldk_asset_source_find(&source, "assets/value.bin", &file));
  ASSERT_EQ(file.origin, LDK_ASSET_SOURCE_ORIGIN_FILESYSTEM);
  ASSERT_EQ(ldk_asset_source_file_size(&file), sizeof(filesystem_data) - 1);
  ASSERT_TRUE(ldk_asset_source_file_read(&file, buffer, sizeof(buffer)));
  ASSERT_TRUE(
      memcmp(buffer, filesystem_data, sizeof(filesystem_data) - 1) == 0);

  memset(buffer, 0, sizeof(buffer));
  ASSERT_TRUE(ldk_asset_source_file_read_at(
      &file, 2, buffer, sizeof(buffer), &partial_size));
  ASSERT_EQ(partial_size, sizeof(filesystem_data) - 3);
  ASSERT_TRUE(memcmp(
      buffer, filesystem_data + 2, sizeof(filesystem_data) - 3) == 0);

  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(x_fs_path_cstr(&root)));
  return 0;
}

static int test_asset_source_walks_open_packages(void)
{
  static const char first_data[] = "first";
  static const char second_data[] = "second";
  XFSPath root;
  XFSPath first_source;
  XFSPath second_source;
  XFSPath first_box;
  XFSPath second_box;
  LDKAssetSource source;
  LDKAssetSourceFile file;
  char buffer[16] = {0};

  ASSERT_TRUE(s_test_root_create("ldk-asset-source-chain", &root));
  ASSERT_TRUE(x_fs_path(&first_source, x_fs_path_cstr(&root), "first.dat"));
  ASSERT_TRUE(
      x_fs_path(&second_source, x_fs_path_cstr(&root), "second.dat"));
  ASSERT_TRUE(x_fs_path(&first_box, x_fs_path_cstr(&root), "first.box"));
  ASSERT_TRUE(x_fs_path(&second_box, x_fs_path_cstr(&root), "second.box"));
  ASSERT_TRUE(s_write_file(&first_source, first_data, sizeof(first_data) - 1));
  ASSERT_TRUE(
      s_write_file(&second_source, second_data, sizeof(second_data) - 1));
  ASSERT_TRUE(s_package_create(&first_box, &first_source, "first/item.dat"));
  ASSERT_TRUE(
      s_package_create(&second_box, &second_source, "second/item.dat"));

  ASSERT_TRUE(ldk_asset_source_initialize(&source, x_fs_path_cstr(&root)));
  ASSERT_TRUE(ldk_asset_source_package_open(
      &source, x_fs_path_cstr(&first_box)) != NULL);
  ASSERT_TRUE(ldk_asset_source_package_open(
      &source, x_fs_path_cstr(&second_box)) != NULL);

  ASSERT_TRUE(ldk_asset_source_find(&source, "first/item.dat", &file));
  ASSERT_EQ(file.origin, LDK_ASSET_SOURCE_ORIGIN_PACKAGE);
  const XFSPath *first_box_path = ldk_asset_source_package_path_get(
      &source, file.location.package.package);
  ASSERT_TRUE(first_box_path != NULL);
  ASSERT_EQ(x_fs_path_compare(first_box_path, &first_box), 0);
  ASSERT_TRUE(ldk_asset_source_file_read(&file, buffer, sizeof(buffer)));
  ASSERT_TRUE(memcmp(buffer, first_data, sizeof(first_data) - 1) == 0);

  memset(buffer, 0, sizeof(buffer));
  ASSERT_TRUE(ldk_asset_source_find(&source, "second/item.dat", &file));
  ASSERT_EQ(file.origin, LDK_ASSET_SOURCE_ORIGIN_PACKAGE);
  const XFSPath *second_box_path = ldk_asset_source_package_path_get(
      &source, file.location.package.package);
  ASSERT_TRUE(second_box_path != NULL);
  ASSERT_EQ(x_fs_path_compare(second_box_path, &second_box), 0);
  ASSERT_TRUE(ldk_asset_source_file_read(&file, buffer, sizeof(buffer)));
  ASSERT_TRUE(memcmp(buffer, second_data, sizeof(second_data) - 1) == 0);

  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(x_fs_path_cstr(&root)));
  return 0;
}

static int test_asset_source_missing_and_invalid_paths(void)
{
  XFSPath root;
  LDKAssetSource source;
  LDKAssetSourceFile file;

  ASSERT_TRUE(s_test_root_create("ldk-asset-source-invalid", &root));
  ASSERT_TRUE(ldk_asset_source_initialize(&source, x_fs_path_cstr(&root)));

  ASSERT_TRUE(ldk_asset_source_package_path_get(NULL, NULL) == NULL);
  ASSERT_TRUE(ldk_asset_source_package_path_get(&source, NULL) == NULL);
  ASSERT_FALSE(ldk_asset_source_find(&source, "missing.bin", &file));
  ASSERT_FALSE(ldk_asset_source_find(&source, "../outside.bin", &file));
  ASSERT_FALSE(ldk_asset_source_find(&source, "/absolute.bin", &file));
  ASSERT_FALSE(ldk_asset_source_find(&source, "folder\\file.bin", &file));

  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(x_fs_path_cstr(&root)));
  return 0;
}


static int test_asset_registry_identity_survives_move(void)
{
  XFSPath root = {0}, source_dir = {0}, moved_dir = {0};
  XFSPath asset = {0}, manifest = {0}, runtime = {0};
  LDKAssetSource source = {0}, recovered = {0};
  LDKAssetSourceFile file = {0};
  char reference[LDK_ASSET_REFERENCE_LENGTH + 1u] = {0};
  char reference_again[LDK_ASSET_REFERENCE_LENGTH + 1u] = {0};
  static const char content[] = "asset-data";
  static const char ini[] = "[.project]\nname = Example\n";

  ASSERT_TRUE(s_test_root_create("ldk-asset-registry-move", &root));
  ASSERT_TRUE(x_fs_path(&source_dir, root.buf, "old"));
  ASSERT_TRUE(x_fs_path(&moved_dir, root.buf, "new"));
  ASSERT_TRUE(x_fs_directory_create_recursive(source_dir.buf));
  ASSERT_TRUE(x_fs_path(&asset, source_dir.buf, "stone.material"));
  ASSERT_TRUE(s_write_file(&asset, content, sizeof(content) - 1u));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "game.ldk"));
  ASSERT_TRUE(x_fs_path(&runtime, root.buf, "game.ini"));
  ASSERT_TRUE(s_write_file(&manifest, ini, sizeof(ini) - 1u));
  ASSERT_TRUE(s_write_file(&runtime, ini, sizeof(ini) - 1u));
  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, true));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(
      &source, "old/stone.material", reference));
  ASSERT_TRUE(ldk_asset_reference_is_guid(reference));
  ASSERT_TRUE(ldk_asset_source_registry_flush(&source));
  ASSERT_EQ(ldk_asset_source_registry_count(&source), 1u);
  ASSERT_TRUE(ldk_asset_source_find(&source, reference, &file));
  ASSERT_EQ(file.origin, LDK_ASSET_SOURCE_ORIGIN_FILESYSTEM);

  ASSERT_TRUE(x_fs_directory_rename(source_dir.buf, moved_dir.buf));
  ASSERT_TRUE(ldk_asset_source_registry_move(
      &source, "old", "new", true));
  ASSERT_TRUE(ldk_asset_source_find(&source, reference, &file));
  ASSERT_FALSE(ldk_asset_source_find(
      &source, "old/stone.material", &file));
  ASSERT_TRUE(ldk_asset_source_find(
      &source, "new/stone.material", &file));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(
      &source, "new/stone.material", reference_again));
  ASSERT_TRUE(strcmp(reference, reference_again) == 0);

  ASSERT_TRUE(ldk_asset_source_initialize(&recovered, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&recovered, manifest.buf, false));
  ASSERT_TRUE(ldk_asset_source_find(&recovered, reference, &file));
  ASSERT_TRUE(ldk_asset_source_registry_load(&recovered, runtime.buf, false));
  ASSERT_EQ(recovered.registry_count, 0u);
  ASSERT_FALSE(ldk_asset_source_find(&recovered, reference, &file));
  ldk_asset_source_terminate(&recovered);
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

static int test_asset_registry_prune_only_missing(void)
{
  XFSPath root = {0}, asset = {0}, manifest = {0};
  LDKAssetSource source = {0};
  char reference[LDK_ASSET_REFERENCE_LENGTH + 1u] = {0};
  char candidate[1][LDK_ASSET_GUID_LENGTH + 1u] = {{0}};
  static const char ini[] = "[.project]\nname = Example\n";
  ASSERT_TRUE(s_test_root_create("ldk-asset-registry-prune", &root));
  ASSERT_TRUE(x_fs_path(&asset, root.buf, "stone.material"));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "game.ldk"));
  ASSERT_TRUE(s_write_file(&asset, "data", 4));
  ASSERT_TRUE(s_write_file(&manifest, ini, sizeof(ini) - 1u));
  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, true));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(
      &source, "stone.material", reference));
  ASSERT_TRUE(ldk_asset_source_registry_flush(&source));
  memcpy(candidate[0], reference + 5u, sizeof(candidate[0]));
  ASSERT_TRUE(ldk_asset_source_registry_prune(&source,
      (const char (*)[LDK_ASSET_GUID_LENGTH + 1u])candidate, 1u,
      source.registry_revision));
  ASSERT_EQ(ldk_asset_source_registry_count(&source), 1u);
  ASSERT_TRUE(x_fs_file_delete(asset.buf));
  ASSERT_TRUE(ldk_asset_source_registry_prune(&source,
      (const char (*)[LDK_ASSET_GUID_LENGTH + 1u])candidate, 1u,
      source.registry_revision));
  ASSERT_EQ(ldk_asset_source_registry_count(&source), 0u);
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

static int test_asset_registry_failed_write_does_not_change_manifest(void)
{
  XFSPath root = {0}, manifest = {0}, blocked = {0};
  XFSPath old_dir = {0}, new_dir = {0}, asset = {0};
  LDKAssetSource source = {0}, recovered = {0};
  LDKAssetPath resolved = {0};
  char reference[LDK_ASSET_REFERENCE_LENGTH + 1u] = {0};
  static const char ini[] = "[.project]\nname = Example\n";
  ASSERT_TRUE(s_test_root_create("ldk-asset-registry-rollback", &root));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "game.ldk"));
  ASSERT_TRUE(x_fs_path(&blocked, root.buf, "game.ldk.asset-registry.tmp"));
  ASSERT_TRUE(s_write_file(&manifest, ini, sizeof(ini) - 1u));
  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, true));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(
      &source, "old/stone.material", reference));
  ASSERT_TRUE(ldk_asset_source_registry_flush(&source));

  ASSERT_TRUE(x_fs_path(&old_dir, root.buf, "old"));
  ASSERT_TRUE(x_fs_path(&new_dir, root.buf, "new"));
  ASSERT_TRUE(x_fs_directory_create(old_dir.buf));
  ASSERT_TRUE(x_fs_path(&asset, old_dir.buf, "stone.material"));
  ASSERT_TRUE(s_write_file(&asset, "data", 4));
  ASSERT_TRUE(x_fs_directory_rename(old_dir.buf, new_dir.buf));
  u64 revision = source.registry_revision;
  /* An existing staging file prevents a safe manifest transaction. */
  ASSERT_TRUE(s_write_file(&blocked, "blocked", 7u));
  ASSERT_FALSE(ldk_asset_source_registry_move(
      &source, "old", "new", true));
  ASSERT_FALSE(source.registry_dirty);
  ASSERT_EQ(source.registry_revision, revision);
  ASSERT_TRUE(x_fs_directory_rename(new_dir.buf, old_dir.buf));
  ASSERT_TRUE(ldk_asset_source_reference_resolve(
      &source, reference, &resolved));
  ASSERT_TRUE(strcmp(resolved.buf, "old/stone.material") == 0);

  ASSERT_TRUE(ldk_asset_source_initialize(&recovered, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&recovered, manifest.buf, false));
  ASSERT_TRUE(ldk_asset_source_reference_resolve(
      &recovered, reference, &resolved));
  ASSERT_TRUE(strcmp(resolved.buf, "old/stone.material") == 0);
  ldk_asset_source_terminate(&recovered);
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

static int test_asset_registry_rejects_truncated_guid_keys(void)
{
  XFSPath root = {0}, manifest = {0};
  LDKAssetSource source = {0};
  static const char invalid[] =
      "[assets]\n0123456789abcdef0123456789abcdefabcd = stone.material\n";
  ASSERT_TRUE(s_test_root_create("ldk-asset-registry-invalid-key", &root));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "game.ldk"));
  ASSERT_TRUE(s_write_file(&manifest, invalid, sizeof(invalid) - 1u));
  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_FALSE(ldk_asset_source_registry_load(&source, manifest.buf, false));
  ASSERT_EQ(ldk_asset_source_registry_count(&source), 0u);
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

static int test_package_registry_lifetime_and_conflicts(void)
{
  const char *guid = "4987e0b8552a428fa2e498242e3c8b99";
  const char *reference = "guid:4987e0b8552a428fa2e498242e3c8b99";
  const char *alias = "guid:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
  const char *path = "sky/environment.skybox";
  static const char ini[] = "[assets]\naaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa = sky/environment.skybox\n";
  XFSPath root = {0}, data = {0}, box = {0}, conflict = {0}, manifest = {0};
  LDKAssetSource source = {0};
  LDKAssetSourceFile file = {0};
  LDKAssetPath resolved = {0};
  char serialized[LDK_ASSET_REFERENCE_LENGTH + 1u] = {0};
  char buffer[5] = {0};
  ASSERT_TRUE(s_test_root_create("ldk-package-guid-registry", &root));
  ASSERT_TRUE(x_fs_path(&data, root.buf, "data.bin"));
  ASSERT_TRUE(x_fs_path(&box, root.buf, "assets.box"));
  ASSERT_TRUE(x_fs_path(&conflict, root.buf, "conflict.box"));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "game.ldk"));
  ASSERT_TRUE(s_write_file(&data, "data", 4));
  ASSERT_TRUE(s_write_file(&manifest, ini, sizeof(ini) - 1u));
  LDKPackageWriter *writer = ldk_package_writer_create(box.buf);
  ASSERT_TRUE(writer != NULL);
  ASSERT_TRUE(ldk_package_writer_add_file_guid(writer, data.buf, path,
      LDK_PACKAGE_COMPRESSION_NONE, guid));
  ASSERT_TRUE(ldk_package_writer_add_file(writer, data.buf, "unregistered.bin",
      LDK_PACKAGE_COMPRESSION_NONE));
  ASSERT_TRUE(ldk_package_writer_finalize(writer));
  ldk_package_writer_destroy(writer);
  LDKPackage *check = ldk_package_open(box.buf);
  ASSERT_TRUE(check != NULL);
  ASSERT_EQ(ldk_package_entry_count(check), 2u);
  for (u32 i = 0; i < 2; ++i)
    ASSERT_TRUE(ldk_package_entry_get_guid(ldk_package_entry_at(check, i)) != NULL);
  ldk_package_close(check);
  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, true));
  ASSERT_FALSE(ldk_asset_source_reference_resolve(&source, reference, &resolved));
  LDKAssetSourcePackage *mounted = ldk_asset_source_package_open(&source, box.buf);
  ASSERT_TRUE(mounted != NULL);
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&source, reference, &resolved));
  ASSERT_TRUE(strcmp(resolved.buf, path) == 0);
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&source, alias, &resolved));
  ASSERT_TRUE(strcmp(resolved.buf, path) == 0);
  ASSERT_TRUE(ldk_asset_source_find(&source, reference, &file));
  ASSERT_EQ(file.origin, LDK_ASSET_SOURCE_ORIGIN_PACKAGE);
  ASSERT_TRUE(ldk_asset_source_file_read(&file, buffer, sizeof(buffer)));
  ASSERT_TRUE(strcmp(buffer, "data") == 0);
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, path, serialized));
  ASSERT_TRUE(strcmp(serialized, reference) == 0);
  ASSERT_EQ(ldk_asset_source_registry_count(&source), 2u);
  ASSERT_TRUE(source.registry_dirty);
  ASSERT_TRUE(ldk_asset_source_registry_flush(&source));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, alias, serialized));
  ASSERT_TRUE(strcmp(serialized, reference) == 0);
  ASSERT_FALSE(source.registry_dirty);
  ASSERT_TRUE(ldk_asset_source_reference_ensure(&source, alias, serialized));
  ASSERT_TRUE(strcmp(serialized, reference) == 0);
  ASSERT_FALSE(source.registry_dirty);
  writer = ldk_package_writer_create(conflict.buf);
  ASSERT_TRUE(writer != NULL);
  ASSERT_TRUE(ldk_package_writer_add_file_guid(writer, data.buf, "other.skybox",
      LDK_PACKAGE_COMPRESSION_NONE, guid));
  ASSERT_TRUE(ldk_package_writer_finalize(writer));
  ldk_package_writer_destroy(writer);
  ASSERT_TRUE(ldk_asset_source_package_open(&source, conflict.buf) == NULL);
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&source, reference, &resolved));
  ASSERT_TRUE(strcmp(resolved.buf, path) == 0);
  ASSERT_TRUE(ldk_asset_source_package_close(&source, mounted));
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&source, reference, &resolved));
  ASSERT_FALSE(ldk_asset_source_find(&source, reference, &file));
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&source, alias, &resolved));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, false));
  ASSERT_EQ(ldk_asset_source_registry_count(&source), 2u);
  ASSERT_TRUE(ldk_asset_source_package_open(&source, box.buf) != NULL);
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, path, serialized));
  ASSERT_TRUE(strcmp(serialized, reference) == 0);
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

static int test_package_rejects_duplicate_guids(void)
{
  const char *guid = "4987e0b8552a428fa2e498242e3c8b99";
  XFSPath root = {0}, data = {0}, box = {0};
  ASSERT_TRUE(s_test_root_create("ldk-package-duplicate-guids", &root));
  ASSERT_TRUE(x_fs_path(&data, root.buf, "data.bin"));
  ASSERT_TRUE(x_fs_path(&box, root.buf, "assets.box"));
  ASSERT_TRUE(s_write_file(&data, "data", 4));
  LDKPackageWriter *writer = ldk_package_writer_create(box.buf);
  ASSERT_TRUE(writer != NULL);
  ASSERT_FALSE(ldk_package_writer_add_file_guid(writer, data.buf, "bad.bin",
      LDK_PACKAGE_COMPRESSION_NONE, "invalid"));
  ASSERT_TRUE(ldk_package_writer_add_file_guid(writer, data.buf, "one.bin",
      LDK_PACKAGE_COMPRESSION_NONE, guid));
  ASSERT_TRUE(ldk_package_writer_add_file_guid(writer, data.buf, "two.bin",
      LDK_PACKAGE_COMPRESSION_NONE, guid));
  ASSERT_FALSE(ldk_package_writer_finalize(writer));
  ldk_package_writer_destroy(writer);
  ASSERT_FALSE(x_fs_path_exists(&box));
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

static int test_asset_registry_prefab_delete_move_recreate(void)
{
  XFSPath root = {0}, x = {0}, y = {0}, a = {0}, b = {0};
  XFSPath manifest = {0}, runtime = {0};
  LDKAssetSource source = {0}, recovered = {0};
  LDKAssetPath resolved = {0};
  LDKAssetSourceFile file = {0};
  char first[LDK_ASSET_REFERENCE_LENGTH + 1u];
  char second[LDK_ASSET_REFERENCE_LENGTH + 1u];
  char third[LDK_ASSET_REFERENCE_LENGTH + 1u];
  static const char ini[] = "[.project]\nname = Example\n";
  ASSERT_TRUE(s_test_root_create("ldk-asset-registry-prefab-lifecycle", &root));
  ASSERT_TRUE(x_fs_path(&x, root.buf, "x"));
  ASSERT_TRUE(x_fs_path(&y, root.buf, "y"));
  ASSERT_TRUE(x_fs_directory_create(x.buf));
  ASSERT_TRUE(x_fs_directory_create(y.buf));
  ASSERT_TRUE(x_fs_path(&a, x.buf, "player.prefab"));
  ASSERT_TRUE(x_fs_path(&b, y.buf, "player.prefab"));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "game.ldk"));
  ASSERT_TRUE(x_fs_path(&runtime, root.buf, "game.ini"));
  ASSERT_TRUE(s_write_file(&manifest, ini, sizeof(ini) - 1u));
  ASSERT_TRUE(s_write_file(&runtime, ini, sizeof(ini) - 1u));
  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, true));
  ASSERT_TRUE(s_write_file(&a, "first", 5));
  ASSERT_TRUE(ldk_asset_source_registry_register_path(
      &source, "x/player.prefab", false, true));
  ASSERT_EQ(source.registry_count, 1u);
  ASSERT_FALSE(source.registry_dirty);
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "x/player.prefab", first));
  ASSERT_TRUE(s_write_file(&b, "second", 6));
  ASSERT_TRUE(ldk_asset_source_registry_register_path(
      &source, "y/player.prefab", false, true));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "y/player.prefab", second));
  ASSERT_TRUE(strcmp(first, second) != 0);
  ASSERT_EQ(source.registry_count, 2u);

  /* Saving the same prefab updates its content, not its identity. */
  ASSERT_TRUE(s_write_file(&b, "updated", 7));
  ASSERT_TRUE(ldk_asset_source_registry_register_path(
      &source, "y/player.prefab", false, false));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "y/player.prefab", third));
  ASSERT_TRUE(strcmp(second, third) == 0);

  ASSERT_TRUE(ldk_asset_source_registry_delete(&source, "x/player.prefab", false));
  ASSERT_FALSE(x_fs_path_exists(&a));
  ASSERT_FALSE(ldk_asset_source_reference_resolve(&source, first, &resolved));
  ASSERT_TRUE(x_fs_file_rename(b.buf, a.buf));
  ASSERT_TRUE(ldk_asset_source_registry_move(
      &source, "y/player.prefab", "x/player.prefab", false));
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&source, second, &resolved));
  ASSERT_TRUE(strcmp(resolved.buf, "x/player.prefab") == 0);
  ASSERT_FALSE(ldk_asset_source_find(&source, first, &file));
  ASSERT_TRUE(ldk_asset_source_find(&source, second, &file));

  /* Duplication creates a new identity even when contents are identical. */
  ASSERT_TRUE(x_fs_file_copy(a.buf, b.buf));
  ASSERT_TRUE(ldk_asset_source_registry_register_path(
      &source, "y/player.prefab", false, true));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "y/player.prefab", third));
  ASSERT_TRUE(strcmp(first, third) != 0 && strcmp(second, third) != 0);
  ASSERT_FALSE(source.registry_dirty);
  ASSERT_EQ(source.registry_count, 2u);

  ASSERT_TRUE(ldk_asset_source_initialize(&recovered, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&recovered, manifest.buf, false));
  ASSERT_FALSE(ldk_asset_source_reference_resolve(&recovered, first, &resolved));
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&recovered, second, &resolved));
  ASSERT_TRUE(strcmp(resolved.buf, "x/player.prefab") == 0);
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&recovered, third, &resolved));
  ASSERT_TRUE(strcmp(resolved.buf, "y/player.prefab") == 0);
  ASSERT_TRUE(ldk_asset_source_registry_load(&recovered, runtime.buf, false));
  ASSERT_EQ(recovered.registry_count, 0u);
  ldk_asset_source_terminate(&recovered);
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

static int test_asset_registry_duplicate_move_delete_tree(void)
{
  XFSPath root = {0}, original = {0}, copy = {0}, moved = {0};
  XFSPath child = {0}, manifest = {0}, file = {0};
  LDKAssetSource source = {0};
  LDKAssetPath resolved = {0};
  char a[LDK_ASSET_REFERENCE_LENGTH + 1u], b[LDK_ASSET_REFERENCE_LENGTH + 1u];
  char c[LDK_ASSET_REFERENCE_LENGTH + 1u], d[LDK_ASSET_REFERENCE_LENGTH + 1u];
  static const char ini[] = "[.project]\nname = Example\n";
  ASSERT_TRUE(s_test_root_create("ldk-asset-registry-tree", &root));
  ASSERT_TRUE(x_fs_path(&original, root.buf, "original"));
  ASSERT_TRUE(x_fs_path(&copy, root.buf, "original copy"));
  ASSERT_TRUE(x_fs_path(&moved, root.buf, "moved"));
  ASSERT_TRUE(x_fs_path(&child, original.buf, "nested"));
  ASSERT_TRUE(x_fs_directory_create_recursive(child.buf));
  ASSERT_TRUE(x_fs_path(&file, original.buf, "a.prefab"));
  ASSERT_TRUE(s_write_file(&file, "a", 1));
  ASSERT_TRUE(x_fs_path(&file, child.buf, "b.material"));
  ASSERT_TRUE(s_write_file(&file, "b", 1));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "game.ldk"));
  ASSERT_TRUE(s_write_file(&manifest, ini, sizeof(ini) - 1u));
  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, true));
  ASSERT_TRUE(ldk_asset_source_registry_register_path(&source, "original", true, true));
  ASSERT_EQ(source.registry_count, 2u);
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "original/a.prefab", a));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "original/nested/b.material", b));
  ASSERT_TRUE(x_fs_directory_copy(original.buf, copy.buf));
  ASSERT_TRUE(ldk_asset_source_registry_register_path(&source, "original copy", true, true));
  ASSERT_EQ(source.registry_count, 4u);
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "original copy/a.prefab", c));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "original copy/nested/b.material", d));
  ASSERT_TRUE(strcmp(a, c) != 0 && strcmp(b, d) != 0);
  ASSERT_TRUE(x_fs_directory_rename(copy.buf, moved.buf));
  ASSERT_TRUE(ldk_asset_source_registry_move(&source, "original copy", "moved", true));
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&source, d, &resolved));
  ASSERT_TRUE(strcmp(resolved.buf, "moved/nested/b.material") == 0);
  ASSERT_TRUE(ldk_asset_source_registry_delete(&source, "original", true));
  ASSERT_FALSE(x_fs_path_exists(&original));
  ASSERT_FALSE(ldk_asset_source_reference_resolve(&source, a, &resolved));
  ASSERT_FALSE(ldk_asset_source_reference_resolve(&source, b, &resolved));
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&source, c, &resolved));
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&source, d, &resolved));
  ASSERT_EQ(source.registry_count, 2u);
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

static int test_asset_registry_create_delete_rollback(void)
{
  XFSPath root = {0}, manifest = {0}, blocked = {0}, asset = {0}, copy = {0};
  LDKAssetSource source = {0};
  LDKAssetPath resolved = {0};
  char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
  static const char ini[] = "[.project]\nname = Example\n";
  ASSERT_TRUE(s_test_root_create("ldk-asset-registry-create-rollback", &root));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "game.ldk"));
  ASSERT_TRUE(x_fs_path(&blocked, root.buf, "game.ldk.asset-registry.tmp"));
  ASSERT_TRUE(x_fs_path(&asset, root.buf, "asset.prefab"));
  ASSERT_TRUE(x_fs_path(&copy, root.buf, "copy.prefab"));
  ASSERT_TRUE(s_write_file(&manifest, ini, sizeof(ini) - 1u));
  ASSERT_TRUE(s_write_file(&asset, "asset", 5));
  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, true));
  ASSERT_TRUE(ldk_asset_source_registry_register_path(&source, "asset.prefab", false, true));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "asset.prefab", reference));
  u64 revision = source.registry_revision;
  ASSERT_TRUE(s_write_file(&blocked, "blocked", 7u));
  ASSERT_TRUE(x_fs_file_copy(asset.buf, copy.buf));
  ASSERT_FALSE(ldk_asset_source_registry_register_path(&source, "copy.prefab", false, true));
  ASSERT_EQ(source.registry_count, 1u);
  ASSERT_EQ(source.registry_revision, revision);
  ASSERT_FALSE(source.registry_dirty);
  /* Registration is called after creation; the caller owns the new file. */
  ASSERT_TRUE(x_fs_file_delete(copy.buf));
  ASSERT_FALSE(ldk_asset_source_registry_delete(&source, "asset.prefab", false));
  ASSERT_TRUE(x_fs_path_is_file(&asset));
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&source, reference, &resolved));
  ASSERT_EQ(source.registry_count, 1u);
  ASSERT_EQ(source.registry_revision, revision);
  ASSERT_FALSE(source.registry_dirty);
  ASSERT_TRUE(x_fs_file_delete(blocked.buf));
  ASSERT_TRUE(ldk_asset_source_registry_delete(&source, "asset.prefab", false));
  ASSERT_FALSE(x_fs_path_exists(&asset));
  ASSERT_FALSE(ldk_asset_source_reference_resolve(&source, reference, &resolved));
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

static int test_asset_registry_legacy_orphan_paths(void)
{
  XFSPath root = {0}, manifest = {0}, old = {0}, moved = {0};
  LDKAssetSource source = {0};
  LDKAssetPath resolved = {0};
  char orphan[LDK_ASSET_REFERENCE_LENGTH + 1u];
  char current[LDK_ASSET_REFERENCE_LENGTH + 1u];
  char fresh[LDK_ASSET_REFERENCE_LENGTH + 1u];
  static const char ini[] = "[.project]\nname = Example\n";
  ASSERT_TRUE(s_test_root_create("ldk-asset-registry-legacy-orphan", &root));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "game.ldk"));
  ASSERT_TRUE(x_fs_path(&old, root.buf, "old.prefab"));
  ASSERT_TRUE(x_fs_path(&moved, root.buf, "moved.prefab"));
  ASSERT_TRUE(s_write_file(&manifest, ini, sizeof(ini) - 1u));
  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, true));
  /* Old editor deleted a file without retiring its GUID. */
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "moved.prefab", orphan));
  ASSERT_TRUE(ldk_asset_source_registry_flush(&source));
  ASSERT_TRUE(s_write_file(&old, "new", 3));
  ASSERT_TRUE(ldk_asset_source_registry_register_path(&source, "old.prefab", false, true));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "old.prefab", current));
  ASSERT_TRUE(x_fs_file_rename(old.buf, moved.buf));
  ASSERT_TRUE(ldk_asset_source_registry_move(&source, "old.prefab", "moved.prefab", false));
  ASSERT_FALSE(ldk_asset_source_reference_resolve(&source, orphan, &resolved));
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&source, current, &resolved));
  ASSERT_TRUE(strcmp(resolved.buf, "moved.prefab") == 0);
  /* A legacy prefab with no registry entry must be registered on move. */
  ASSERT_TRUE(s_write_file(&old, "legacy", 6));
  ASSERT_TRUE(ldk_asset_source_registry_delete(&source, "moved.prefab", false));
  ASSERT_TRUE(x_fs_file_rename(old.buf, moved.buf));
  ASSERT_TRUE(ldk_asset_source_registry_move(&source, "old.prefab", "moved.prefab", false));
  ASSERT_EQ(source.registry_count, 1u);
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "moved.prefab", fresh));
  ASSERT_TRUE(strcmp(fresh, current) != 0 && strcmp(fresh, orphan) != 0);
  /* Recreation must never inherit an orphan's identity. */
  ASSERT_TRUE(x_fs_file_delete(moved.buf));
  ASSERT_TRUE(s_write_file(&moved, "replacement", 11));
  ASSERT_TRUE(ldk_asset_source_registry_register_path(&source, "moved.prefab", false, true));
  ASSERT_FALSE(ldk_asset_source_reference_resolve(&source, fresh, &resolved));
  ASSERT_EQ(source.registry_count, 1u);
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

static int test_asset_registry_ensure_legacy_reference(void)
{
  XFSPath root = {0}, manifest = {0}, runtime = {0}, blocked = {0};
  XFSPath prefab = {0}, material = {0};
  LDKAssetSource source = {0}, recovered = {0};
  LDKAssetPath resolved = {0};
  char first[LDK_ASSET_REFERENCE_LENGTH + 1u];
  char second[LDK_ASSET_REFERENCE_LENGTH + 1u];
  static const char ini[] = "[.project]\nname = Example\n";
  ASSERT_TRUE(s_test_root_create("ldk-asset-registry-ensure-legacy", &root));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "game.ldk"));
  ASSERT_TRUE(x_fs_path(&runtime, root.buf, "game.ini"));
  ASSERT_TRUE(x_fs_path(&blocked, root.buf, "game.ldk.asset-registry.tmp"));
  ASSERT_TRUE(x_fs_path(&prefab, root.buf, "legacy.prefab"));
  ASSERT_TRUE(x_fs_path(&material, root.buf, "legacy.material"));
  ASSERT_TRUE(s_write_file(&manifest, ini, sizeof(ini) - 1u));
  ASSERT_TRUE(s_write_file(&prefab, "prefab", 6u));
  ASSERT_TRUE(s_write_file(&material, "material", 8u));
  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, true));
  ASSERT_EQ(source.registry_count, 0u);

  /* A legacy asset is discovered without an [assets] section or game.ini. */
  ASSERT_TRUE(ldk_asset_source_reference_ensure(&source, "legacy.prefab", first));
  ASSERT_TRUE(ldk_asset_reference_is_guid(first));
  ASSERT_EQ(source.registry_count, 1u);
  ASSERT_FALSE(source.registry_dirty);
  ASSERT_FALSE(x_fs_path_exists(&runtime));
  ASSERT_TRUE(ldk_asset_source_reference_ensure(&source, "legacy.prefab", second));
  ASSERT_TRUE(strcmp(first, second) == 0);
  ASSERT_TRUE(ldk_asset_source_reference_ensure(&source, first, second));
  ASSERT_TRUE(strcmp(first, second) == 0);
  ASSERT_FALSE(ldk_asset_source_reference_ensure(&source, "missing.prefab", second));
  ASSERT_FALSE(ldk_asset_source_reference_ensure(&source,
      "guid:00000000000000000000000000000000", second));
  ASSERT_EQ(source.registry_count, 1u);

  /* A broken runtime INI is irrelevant; a blocked project write is not. */
  ASSERT_TRUE(s_write_file(&runtime, "[broken\n", 8u));
  ASSERT_TRUE(s_write_file(&blocked, "blocked", 7u));
  u64 revision = source.registry_revision;
  ASSERT_FALSE(ldk_asset_source_reference_ensure(&source, "legacy.material", second));
  ASSERT_EQ(source.registry_count, 1u);
  ASSERT_EQ(source.registry_revision, revision);
  ASSERT_FALSE(source.registry_dirty);
  ASSERT_TRUE(x_fs_file_delete(blocked.buf));
  ASSERT_TRUE(ldk_asset_source_reference_ensure(&source, "legacy.material", second));
  ASSERT_TRUE(strcmp(first, second) != 0);
  ASSERT_EQ(source.registry_count, 2u);
  FILE *runtime_file = fopen(runtime.buf, "rb");
  ASSERT_TRUE(runtime_file != NULL);
  char content[9] = {0};
  ASSERT_EQ(fread(content, 1u, 8u, runtime_file), 8u);
  ASSERT_EQ(fgetc(runtime_file), EOF);
  ASSERT_EQ(fclose(runtime_file), 0);
  ASSERT_TRUE(strcmp(content, "[broken\n") == 0);

  ASSERT_TRUE(ldk_asset_source_initialize(&recovered, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&recovered, manifest.buf, false));
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&recovered, first, &resolved));
  ASSERT_TRUE(strcmp(resolved.buf, "legacy.prefab") == 0);
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&recovered, second, &resolved));
  ASSERT_TRUE(strcmp(resolved.buf, "legacy.material") == 0);
  ASSERT_TRUE(s_write_file(&prefab, "updated", 7u));
  ASSERT_TRUE(ldk_asset_source_registry_register_path(&source, "legacy.prefab", false, false));
  ASSERT_TRUE(ldk_asset_source_reference_ensure(&source, "legacy.prefab", second));
  ASSERT_TRUE(strcmp(first, second) == 0);

  /* Read-only source may resolve registered paths but cannot discover new ones. */
  ASSERT_TRUE(s_write_file(&blocked, "unregistered", 12u));
  ASSERT_FALSE(ldk_asset_source_reference_ensure(&recovered,
      "game.ldk.asset-registry.tmp", second));
  ASSERT_EQ(recovered.registry_count, 2u);
  ASSERT_FALSE(recovered.registry_dirty);
  ldk_asset_source_terminate(&recovered);
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_asset_source_package_precedes_filesystem),
      X_TEST(test_asset_source_walks_open_packages),
      X_TEST(test_asset_source_missing_and_invalid_paths),
      X_TEST(test_asset_registry_identity_survives_move),
      X_TEST(test_asset_registry_prune_only_missing),
      X_TEST(test_asset_registry_failed_write_does_not_change_manifest),
      X_TEST(test_asset_registry_rejects_truncated_guid_keys),
      X_TEST(test_package_registry_lifetime_and_conflicts),
      X_TEST(test_package_rejects_duplicate_guids),
      X_TEST(test_asset_registry_prefab_delete_move_recreate),
      X_TEST(test_asset_registry_duplicate_move_delete_tree),
      X_TEST(test_asset_registry_create_delete_rollback),
      X_TEST(test_asset_registry_legacy_orphan_paths),
      X_TEST(test_asset_registry_ensure_legacy_reference),
  };
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
