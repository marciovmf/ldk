#if defined(LDK_SHAREDLIB)
#define X_IMPL_FILESYSTEM
#define X_IMPL_HPOOL
#define X_IMPL_STRING
#endif

#include <module/ldk_asset_manager.h>

#define X_IMPL_TEST
#include <stdx/stdx_test.h>

#include <stdio.h>
#include <string.h>
#include <time.h>

static int test_prefab_asset_loads_and_is_shared(void)
{
  static const char prefab_source[] =
      "prefab:\n"
      "  version: 1\n"
      "  root: 0\n"
      "  entities:\n"
      "    - entity: 0\n"
      "      parent: -1\n"
      "      components:\n";
  LDKAssetSource source = {0};
  LDKAssetManager manager = {0};
  XFSPath runtree = {0};
  XFSPath path = {0};
  char name[96];
  FILE *file;

  ASSERT_TRUE(x_fs_cwd_get(&runtree) != 0);
  snprintf(name, sizeof(name), "ldk-prefab-%llu-%lu.prefab",
      (unsigned long long)time(NULL), (unsigned long)clock());
  ASSERT_TRUE(x_fs_path(&path, runtree.buf, name));
  file = fopen(path.buf, "wb");
  ASSERT_TRUE(file != NULL);
  ASSERT_EQ(fwrite(prefab_source, 1, sizeof(prefab_source) - 1u, file),
      sizeof(prefab_source) - 1u);
  ASSERT_EQ(fclose(file), 0);

  ASSERT_TRUE(ldk_asset_source_initialize(&source, runtree.buf));
  ASSERT_TRUE(ldk_asset_manager_initialize(&manager, &source, 16, 1));
  LDKAssetPrefab first =
      ldk_asset_manager_prefab_load_shared(&manager, name);
  LDKAssetPrefab second =
      ldk_asset_manager_prefab_load_shared(&manager, name);
  ASSERT_FALSE(x_handle_is_null(first.h));
  ASSERT_TRUE(ldk_asset_manager_prefab_is_alive(&manager, first));
  ASSERT_EQ(first.h.index, second.h.index);
  ASSERT_EQ(first.h.version, second.h.version);
  const LDKAssetPrefabData *data =
      ldk_asset_manager_prefab_get_const(&manager, first);
  ASSERT_TRUE(data != NULL && data->source != NULL);
  ASSERT_TRUE(strcmp(data->source, prefab_source) == 0);
  ASSERT_TRUE(x_handle_is_null(
      ldk_asset_manager_prefab_load_shared(&manager, "invalid.scene").h));

  ldk_asset_manager_terminate(&manager);
  ldk_asset_source_terminate(&source);
  ASSERT_EQ(remove(path.buf), 0);
  return 0;
}

static bool s_write_text(const XFSPath *path, const char *text)
{
  FILE *file = fopen(path->buf, "wb");
  if (!file) return false;
  size_t length = strlen(text);
  bool ok = fwrite(text, 1u, length, file) == length;
  return fclose(file) == 0 && ok;
}

static int test_prefab_asset_identity_survives_reload_and_path_reuse(void)
{
  static const char initial[] =
      "prefab:\n  version: 1\n  root: 0\n  entities:\n"
      "    - entity: 0\n      parent: -1\n      components:\n";
  static const char updated[] =
      "prefab:\n  version: 1\n  root: 1\n  entities:\n"
      "    - entity: 1\n      parent: -1\n      components:\n";
  static const char replacement[] =
      "prefab:\n  version: 1\n  root: 2\n  entities:\n"
      "    - entity: 2\n      parent: -1\n      components:\n";
  XFSPath temp = {0}, root = {0}, path = {0}, manifest = {0};
  LDKAssetSource source = {0};
  LDKAssetManager manager = {0};
  char first[LDK_ASSET_REFERENCE_LENGTH + 1u];
  char second[LDK_ASSET_REFERENCE_LENGTH + 1u];
  ASSERT_TRUE(x_fs_get_temp_folder(&temp) != 0);
  ASSERT_TRUE(x_fs_path(&root, temp.buf, "ldk-prefab-registry-cache"));
  if (x_fs_path_exists(&root))
    ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  ASSERT_TRUE(x_fs_directory_create_recursive(root.buf));
  ASSERT_TRUE(x_fs_path(&path, root.buf, "player.prefab"));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "project.ldk"));
  ASSERT_TRUE(s_write_text(&manifest, "[.project]\nname = Example\n"));
  ASSERT_TRUE(s_write_text(&path, initial));
  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, true));
  ASSERT_TRUE(ldk_asset_source_registry_register_path(&source, "player.prefab", false, true));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "player.prefab", first));
  ASSERT_TRUE(ldk_asset_manager_initialize(&manager, &source, 16, 1));
  LDKAssetPrefab old = ldk_asset_manager_prefab_load_shared(&manager, "player.prefab");
  LDKAssetPrefab alias = ldk_asset_manager_prefab_load_shared(&manager, first);
  ASSERT_FALSE(x_handle_is_null(old.h));
  ASSERT_EQ(old.h.index, alias.h.index);
  ASSERT_EQ(old.h.version, alias.h.version);
  const LDKAssetInfo *info = ldk_asset_get_info_const(&manager, (LDKAssetHandle){old.h});
  ASSERT_TRUE(info && strcmp(info->asset_path.buf, first) == 0);
  ASSERT_TRUE(s_write_text(&path, updated));
  ASSERT_TRUE(ldk_asset_source_registry_register_path(&source, "player.prefab", false, false));
  ASSERT_TRUE(ldk_asset_manager_prefab_reload(&manager, "player.prefab"));
  const LDKAssetPrefabData *data = ldk_asset_manager_prefab_get_const(&manager, old);
  ASSERT_TRUE(data && strcmp(data->source, updated) == 0);
  ASSERT_TRUE(ldk_asset_source_registry_delete(&source, "player.prefab", false));
  ASSERT_TRUE(x_handle_is_null(ldk_asset_manager_prefab_load_shared(&manager, first).h));
  ASSERT_TRUE(x_handle_is_null(ldk_asset_manager_prefab_load_shared(&manager, "player.prefab").h));
  ASSERT_TRUE(s_write_text(&path, replacement));
  ASSERT_TRUE(ldk_asset_source_registry_register_path(&source, "player.prefab", false, true));
  ASSERT_TRUE(ldk_asset_source_reference_for_path(&source, "player.prefab", second));
  ASSERT_TRUE(strcmp(first, second) != 0);
  LDKAssetPrefab fresh = ldk_asset_manager_prefab_load_shared(&manager, "player.prefab");
  ASSERT_FALSE(x_handle_is_null(fresh.h));
  ASSERT_TRUE(old.h.index != fresh.h.index || old.h.version != fresh.h.version);
  ASSERT_TRUE(x_handle_is_null(ldk_asset_manager_prefab_load_shared(&manager, first).h));
  data = ldk_asset_manager_prefab_get_const(&manager, fresh);
  ASSERT_TRUE(data && strcmp(data->source, replacement) == 0);
  data = ldk_asset_manager_prefab_get_const(&manager, old);
  ASSERT_TRUE(data && strcmp(data->source, updated) == 0);
  ldk_asset_manager_terminate(&manager);
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

static int test_prefab_asset_registers_legacy_identity(void)
{
  static const char initial[] =
      "prefab:\n  version: 1\n  root: 0\n  entities:\n"
      "    - entity: 0\n      parent: -1\n      components:\n";
  static const char updated[] =
      "prefab:\n  version: 1\n  root: 1\n  entities:\n"
      "    - entity: 1\n      parent: -1\n      components:\n";
  XFSPath temp = {0}, root = {0}, path = {0}, manifest = {0}, runtime = {0};
  LDKAssetSource source = {0}, recovered = {0};
  LDKAssetManager manager = {0};
  LDKAssetPath resolved = {0};
  char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
  ASSERT_TRUE(x_fs_get_temp_folder(&temp) != 0);
  ASSERT_TRUE(x_fs_path(&root, temp.buf, "ldk-prefab-legacy-identity"));
  if (x_fs_path_exists(&root))
    ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  ASSERT_TRUE(x_fs_directory_create_recursive(root.buf));
  ASSERT_TRUE(x_fs_path(&path, root.buf, "legacy.prefab"));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "project.ldk"));
  ASSERT_TRUE(x_fs_path(&runtime, root.buf, "game.ini"));
  ASSERT_TRUE(s_write_text(&manifest, "[.project]\nname = Example\n"));
  ASSERT_TRUE(s_write_text(&path, initial));
  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_TRUE(ldk_asset_manager_initialize(&manager, &source, 16, 1));

  /* Runtime / unconfigured sources must not create persistent identities. */
  LDKAssetPrefab old = ldk_asset_manager_prefab_load_shared(&manager, "legacy.prefab");
  ASSERT_FALSE(x_handle_is_null(old.h));
  ASSERT_EQ(source.registry_count, 0u);
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, true));
  LDKAssetPrefab loaded = ldk_asset_manager_prefab_load_shared(&manager, "legacy.prefab");
  ASSERT_EQ(old.h.index, loaded.h.index);
  ASSERT_EQ(old.h.version, loaded.h.version);
  ASSERT_EQ(source.registry_count, 1u);
  ASSERT_FALSE(source.registry_dirty);
  ASSERT_FALSE(x_fs_path_exists(&runtime));
  const LDKAssetInfo *info = ldk_asset_get_info_const(&manager, (LDKAssetHandle){loaded.h});
  ASSERT_TRUE(info && ldk_asset_reference_is_guid(info->asset_path.buf));
  memcpy(reference, info->asset_path.buf, sizeof(reference));
  LDKAssetPrefab alias = ldk_asset_manager_prefab_load_shared(&manager, reference);
  ASSERT_EQ(old.h.index, alias.h.index);
  ASSERT_EQ(old.h.version, alias.h.version);
  ASSERT_TRUE(s_write_text(&path, updated));
  ASSERT_TRUE(ldk_asset_manager_prefab_reload(&manager, "legacy.prefab"));
  const LDKAssetPrefabData *data = ldk_asset_manager_prefab_get_const(&manager, old);
  ASSERT_TRUE(data && strcmp(data->source, updated) == 0);
  ASSERT_TRUE(strcmp(info->asset_path.buf, reference) == 0);
  ASSERT_TRUE(ldk_asset_source_initialize(&recovered, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&recovered, manifest.buf, false));
  ASSERT_TRUE(ldk_asset_source_reference_resolve(&recovered, reference, &resolved));
  ASSERT_TRUE(strcmp(resolved.buf, "legacy.prefab") == 0);
  ldk_asset_source_terminate(&recovered);

  /* Also cover an uncached legacy prefab in an already editable project. */
  ASSERT_TRUE(x_fs_path(&path, root.buf, "new_legacy.prefab"));
  ASSERT_TRUE(s_write_text(&path, initial));
  LDKAssetPrefab fresh = ldk_asset_manager_prefab_load_shared(&manager, "new_legacy.prefab");
  ASSERT_FALSE(x_handle_is_null(fresh.h));
  ASSERT_EQ(source.registry_count, 2u);
  ASSERT_FALSE(source.registry_dirty);
  ASSERT_TRUE(x_fs_path(&path, root.buf, "invalid.prefab"));
  ASSERT_TRUE(s_write_text(&path, "invalid"));
  ASSERT_TRUE(x_handle_is_null(ldk_asset_manager_prefab_load_shared(&manager, "invalid.prefab").h));
  ASSERT_EQ(source.registry_count, 2u);
  ldk_asset_manager_terminate(&manager);
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

static int test_prefab_asset_load_after_editor_registration(void)
{
  static const char prefab_source[] =
      "prefab:\n  version: 1\n  root: 0\n  entities:\n"
      "    - entity: 0\n      parent: -1\n      components:\n"
      "    - entity: 1\n      parent: 0\n      components:\n";
  static const char logical[] = "asset/prefab/dungeon/nacre_hero.prefab";
  XFSPath temp = {0}, root = {0}, folder = {0}, path = {0}, manifest = {0};
  XFSPath cwd = {0}, selected_path = {0};
  LDKAssetPath selected_logical = {0};
  LDKAssetSource source = {0};
  LDKAssetManager manager = {0};
  char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
  ASSERT_TRUE(x_fs_get_temp_folder(&temp) != 0);
  ASSERT_TRUE(x_fs_path(&root, temp.buf, "ldk-prefab-editor-registration"));
  if (x_fs_path_exists(&root))
    ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  ASSERT_TRUE(x_fs_path(&folder, root.buf, "runtree/asset/prefab/dungeon"));
  ASSERT_TRUE(x_fs_directory_create_recursive(folder.buf));
  ASSERT_TRUE(x_fs_path(&path, root.buf, "runtree/asset/prefab/dungeon/nacre_hero.prefab"));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "project.ldk"));
  ASSERT_TRUE(s_write_text(&manifest, "[.project]\nname = Example\n"));
  ASSERT_TRUE(s_write_text(&path, prefab_source));
  ASSERT_TRUE(x_fs_cwd_get(&cwd) != 0);
  ASSERT_TRUE(x_fs_cwd_set(root.buf));
  ASSERT_TRUE(ldk_asset_source_initialize(&source, "runtree"));
  /* The physical relative path from the File Explorer must be converted
   * before registration or loading. This is not a logical asset name. */
  ASSERT_TRUE(x_fs_path_set(&selected_path,
      "runtree/asset/prefab/dungeon/nacre_hero.prefab"));
  ASSERT_TRUE(ldk_asset_source_path_from_filesystem(
      &source, &selected_path, &selected_logical));
  ASSERT_TRUE(strcmp(selected_logical.buf, logical) == 0);
  ASSERT_TRUE(ldk_asset_source_path_from_filesystem(
      &source, &path, &selected_logical));
  ASSERT_TRUE(strcmp(selected_logical.buf, logical) == 0);
  ASSERT_TRUE(x_fs_path_set(&selected_path,
      "runtree\\asset\\prefab\\dungeon\\nacre_hero.prefab"));
  ASSERT_TRUE(ldk_asset_source_path_from_filesystem(
      &source, &selected_path, &selected_logical));
  ASSERT_TRUE(strcmp(selected_logical.buf, logical) == 0);
  ASSERT_TRUE(x_fs_path_set(&selected_path, "runtree2/hero.prefab"));
  ASSERT_FALSE(ldk_asset_source_path_from_filesystem(
      &source, &selected_path, &selected_logical));
  ASSERT_TRUE(x_fs_path_set(&selected_path, "runtree/../hero.prefab"));
  ASSERT_FALSE(ldk_asset_source_path_from_filesystem(
      &source, &selected_path, &selected_logical));
  ASSERT_TRUE(x_fs_path_set(&selected_path, "runtree"));
  ASSERT_FALSE(ldk_asset_source_path_from_filesystem(
      &source, &selected_path, &selected_logical));
  ASSERT_TRUE(x_fs_path_set(&selected_path,
      "runtree/asset/prefab/dungeon/nacre_hero.prefab"));
  ASSERT_TRUE(ldk_asset_source_path_from_filesystem(
      &source, &selected_path, &selected_logical));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, true));
  ASSERT_TRUE(ldk_asset_manager_initialize(&manager, &source, 16, 1));
  ASSERT_EQ(source.registry_count, 0u);
  /* Match the Inspector: ensure a GUID before the first asset load. */
  ASSERT_TRUE(ldk_asset_source_reference_ensure(&source, selected_logical.buf, reference));
  ASSERT_EQ(source.registry_count, 1u);
  ASSERT_FALSE(source.registry_dirty);
  LDKAssetPrefab selected = ldk_asset_manager_prefab_load_shared(&manager, selected_logical.buf);
  ASSERT_FALSE(x_handle_is_null(selected.h));
  LDKAssetPrefab alias = ldk_asset_manager_prefab_load_shared(&manager, reference);
  ASSERT_EQ(selected.h.index, alias.h.index);
  ASSERT_EQ(selected.h.version, alias.h.version);
  const LDKAssetPrefabData *data = ldk_asset_manager_prefab_get_const(&manager, selected);
  ASSERT_TRUE(data && strcmp(data->source, prefab_source) == 0);
  ldk_asset_manager_terminate(&manager);
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_cwd_set(cwd.buf));
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

static int test_prefab_asset_registers_from_box(void)
{
  static const char prefab_source[] =
      "prefab:\n  version: 1\n  root: 0\n  entities:\n"
      "    - entity: 0\n      parent: -1\n      components:\n";
  static const char logical[] = "asset/prefab/dungeon/nacre_hero.prefab";
  XFSPath temp = {0}, root = {0}, path = {0}, box = {0}, manifest = {0};
  LDKAssetSource source = {0};
  LDKAssetManager manager = {0};
  LDKAssetSourceFile file = {0};
  char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
  char recovered[LDK_ASSET_REFERENCE_LENGTH + 1u];
  ASSERT_TRUE(x_fs_get_temp_folder(&temp) != 0);
  ASSERT_TRUE(x_fs_path(&root, temp.buf, "ldk-prefab-box-registration"));
  if (x_fs_path_exists(&root))
    ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  ASSERT_TRUE(x_fs_directory_create_recursive(root.buf));
  ASSERT_TRUE(x_fs_path(&path, root.buf, "source.prefab"));
  ASSERT_TRUE(x_fs_path(&box, root.buf, "assets.box"));
  ASSERT_TRUE(x_fs_path(&manifest, root.buf, "project.ldk"));
  ASSERT_TRUE(s_write_text(&manifest, "[.project]\nname = Example\n"));
  ASSERT_TRUE(s_write_text(&path, prefab_source));
  LDKPackageWriter *writer = ldk_package_writer_create(box.buf);
  ASSERT_TRUE(writer != NULL);
  ASSERT_TRUE(ldk_package_writer_add_file(writer, path.buf, logical,
      LDK_PACKAGE_COMPRESSION_NONE));
  ASSERT_TRUE(ldk_package_writer_finalize(writer));
  ldk_package_writer_destroy(writer);
  ASSERT_EQ(remove(path.buf), 0);
  ASSERT_TRUE(x_fs_path(&path, root.buf, logical));
  ASSERT_FALSE(x_fs_path_exists(&path));

  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, true));
  ASSERT_TRUE(ldk_asset_source_package_open(&source, box.buf) != NULL);
  ASSERT_TRUE(ldk_asset_manager_initialize(&manager, &source, 16, 1));
  ASSERT_TRUE(ldk_asset_source_find(&source, logical, &file));
  ASSERT_EQ(file.origin, LDK_ASSET_SOURCE_ORIGIN_PACKAGE);
  ASSERT_EQ(source.registry_count, 0u);
  ASSERT_TRUE(ldk_asset_source_reference_ensure(&source, logical, reference));
  ASSERT_EQ(source.registry_count, 1u);
  ASSERT_FALSE(source.registry_dirty);
  LDKAssetPrefab selected = ldk_asset_manager_prefab_load_shared(&manager, logical);
  ASSERT_FALSE(x_handle_is_null(selected.h));
  LDKAssetPrefab alias = ldk_asset_manager_prefab_load_shared(&manager, reference);
  ASSERT_EQ(selected.h.index, alias.h.index);
  ASSERT_EQ(selected.h.version, alias.h.version);
  const LDKAssetPrefabData *data = ldk_asset_manager_prefab_get_const(&manager, selected);
  ASSERT_TRUE(data && strcmp(data->source, prefab_source) == 0);
  ldk_asset_manager_terminate(&manager);
  ldk_asset_source_terminate(&source);

  /* Reopen with a read-only registry and no loose prefab on disk. */
  ASSERT_TRUE(ldk_asset_source_initialize(&source, root.buf));
  ASSERT_TRUE(ldk_asset_source_registry_load(&source, manifest.buf, false));
  ASSERT_TRUE(ldk_asset_source_package_open(&source, box.buf) != NULL);
  ASSERT_TRUE(ldk_asset_manager_initialize(&manager, &source, 16, 1));
  ASSERT_TRUE(ldk_asset_source_reference_ensure(&source, logical, recovered));
  ASSERT_TRUE(strcmp(reference, recovered) == 0);
  selected = ldk_asset_manager_prefab_load_shared(&manager, reference);
  ASSERT_FALSE(x_handle_is_null(selected.h));
  alias = ldk_asset_manager_prefab_load_shared(&manager, logical);
  ASSERT_EQ(selected.h.index, alias.h.index);
  ASSERT_EQ(selected.h.version, alias.h.version);
  data = ldk_asset_manager_prefab_get_const(&manager, selected);
  ASSERT_TRUE(data && strcmp(data->source, prefab_source) == 0);
  ASSERT_FALSE(source.registry_dirty);
  ldk_asset_manager_terminate(&manager);
  ldk_asset_source_terminate(&source);
  ASSERT_TRUE(x_fs_directory_delete_recursive(root.buf));
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_prefab_asset_loads_and_is_shared),
      X_TEST(test_prefab_asset_identity_survives_reload_and_path_reuse),
      X_TEST(test_prefab_asset_registers_legacy_identity),
      X_TEST(test_prefab_asset_load_after_editor_registration),
      X_TEST(test_prefab_asset_registers_from_box),
  };
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
