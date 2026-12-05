#include <module/ldk_scene_manager.h>
#include <module/ldk_ecs.h>
#include <module/ldk_asset_source.h>
#include <ldk_script.h>
#include <module/ldk_eventqueue.h>
#include <ldk.h>
#include <ldk_scene.h>
#include <ldk_scene_systems.h>

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <ctype.h>
#include <stdx/stdx_ini.h>

typedef struct LDKSceneEntityList
{
  LDKEntity *entities;
  u32 count;
  u32 capacity;
  bool ok;
} LDKSceneEntityList;

static bool s_path_equal(const LDKAssetPath *left, const LDKAssetPath *right)
{
  if (!left || !right)
  {
    return false;
  }

  return strcmp(left->buf, right->buf) == 0;
}

static void s_scene_name_set(LDKScene *scene)
{
  const char *path;
  const char *filename;
  const char *end;
  const char *cursor;
  char name[X_SMALLSTR_MAX_LENGTH];
  size_t length;

  X_ASSERT(scene != NULL);

  path = scene->path.buf;
  filename = path;
  cursor = path;

  while (*cursor)
  {
    if (*cursor == '/' || *cursor == '\\')
    {
      filename = cursor + 1;
    }

    cursor++;
  }

  end = cursor;
  cursor = end;

  while (cursor > filename)
  {
    cursor--;

    if (*cursor == '.')
    {
      end = cursor;
      break;
    }
  }

  length = (size_t)(end - filename);
  if (length >= sizeof(name))
  {
    length = sizeof(name) - 1u;
  }

  memcpy(name, filename, length);
  name[length] = 0;

  x_smallstr_from_cstr(&scene->name, name);
}

static void s_scene_set(LDKScene *scene, const LDKAssetPath *path, u32 index)
{
  X_ASSERT(scene != NULL);
  X_ASSERT(path != NULL);

  memset(scene, 0, sizeof(*scene));

  scene->path = *path;
  scene->index = index;

  s_scene_name_set(scene);
}

static bool s_catalog_is_valid(const LDKSceneManagerConfig *config)
{
  u32 i;
  u32 j;

  if (!config || (config->scene_count && !config->scenes))
  {
    return false;
  }

  for (i = 0; i < config->scene_count; i++)
  {
    LDKAssetPath path;

    if (!ldk_asset_path_set(&path, config->scenes[i].buf))
    {
      return false;
    }

    for (j = i + 1u; j < config->scene_count; j++)
    {
      LDKAssetPath other;

      if (!ldk_asset_path_set(&other, config->scenes[j].buf) ||
          s_path_equal(&path, &other))
      {
        return false;
      }
    }
  }

  return true;
}

static LDKScene *s_catalog_copy(const LDKSceneManagerConfig *config)
{
  LDKScene *scenes;
  u32 i;

  X_ASSERT(config != NULL);

  scenes = (LDKScene *)calloc((size_t)config->scene_count, sizeof(LDKScene));

  if (!scenes)
  {
    return NULL;
  }

  for (i = 0; i < config->scene_count; i++)
  {
    s_scene_set(&scenes[i], &config->scenes[i], i);
    if (config->names && config->names[i].buf[0])
    {
      scenes[i].name = config->names[i];
    }
  }

  return scenes;
}

static bool s_entity_list_reserve(LDKSceneEntityList *list, u32 min_capacity)
{
  LDKEntity *entities;
  u32 capacity;

  if (!list)
  {
    return false;
  }

  if (list->capacity >= min_capacity)
  {
    return true;
  }

  capacity = list->capacity ? list->capacity * 2u : 64u;
  while (capacity < min_capacity)
  {
    capacity *= 2u;
  }

  entities = (LDKEntity *)realloc(
      list->entities, sizeof(LDKEntity) * (size_t)capacity);

  if (!entities)
  {
    return false;
  }

  list->entities = entities;
  list->capacity = capacity;
  return true;
}

static bool s_entity_collect(LDKEntity entity, void *user)
{
  LDKSceneEntityList *list = (LDKSceneEntityList *)user;

  if (!list || !list->ok)
  {
    return false;
  }

  if (!s_entity_list_reserve(list, list->count + 1u))
  {
    list->ok = false;
    return false;
  }

  list->entities[list->count] = entity;
  list->count += 1u;
  return true;
}

static bool s_ecs_clear(void)
{
  LDKSceneEntityList list;
  u32 i;

  memset(&list, 0, sizeof(list));
  list.ok = true;

  if (!ldk_ecs_entity_foreach(s_entity_collect, &list))
  {
    free(list.entities);
    return false;
  }

  if (!list.ok)
  {
    free(list.entities);
    return false;
  }

  for (i = 0; i < list.count; i++)
  {
    ldk_ecs_entity_destroy(list.entities[i]);
  }

  free(list.entities);

  /* Entity Group membership is derived scene state. Do not carry handles or
   * pending dirty entries from the previous scene into the next one. */
  if (!ldk_ecs_grouping_runtime_reset())
  {
    return false;
  }

  ldk_scene_properties_reset();
  return true;
}

static bool s_manager_is_configured(const LDKSceneManager *manager)
{
  return manager && manager->is_initialized && manager->scenes &&
         manager->scene_count > 0;
}

static const LDKScene *s_scene_load(LDKSceneManager *manager,
    const LDKScene *scene, LDKSceneResult *result)
{
  LDKSceneSystems systems = {0};
  LDKAssetSource *source;
  LDKAssetSourceFile file;
  LDKECS *ecs;
  char *text;
  u64 size;
  bool session_started;

  ldk_scene_result_clear(result);

  if (!manager || !manager->is_initialized)
  {
    ldk_scene_result_set_error(result, "Scene Manager is not initialized");
    return NULL;
  }

  if (!s_manager_is_configured(manager))
  {
    ldk_scene_result_set_error(result, "Scene Manager is not configured");
    return NULL;
  }

  if (!scene)
  {
    ldk_scene_result_set_error(result, "invalid scene");
    return NULL;
  }

  source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  if (!source || !ldk_asset_source_find(source, scene->path.buf, &file))
  {
    char message[256];
    snprintf(message, sizeof(message), "cannot find scene asset '%s'%s",
        scene->path.buf, source ? "" : " (asset source unavailable)");
    ldk_scene_result_set_error(result, message);
    return NULL;
  }

  size = ldk_asset_source_file_size(&file);
  if (size > (u64)SIZE_MAX - 1u)
  {
    char message[256];
    snprintf(message, sizeof(message), "scene asset '%s' is too large",
        scene->path.buf);
    ldk_scene_result_set_error(result, message);
    return NULL;
  }

  text = malloc((size_t)size + 1u);
  if (!text)
  {
    char message[256];
    snprintf(message, sizeof(message),
        "cannot allocate %llu bytes for scene asset '%s'",
        (unsigned long long)size + 1u, scene->path.buf);
    ldk_scene_result_set_error(result, message);
    return NULL;
  }
  if (!ldk_asset_source_file_read(&file, text, size))
  {
    char message[256];
    free(text);
    snprintf(message, sizeof(message), "cannot read scene asset '%s'",
        scene->path.buf);
    ldk_scene_result_set_error(result, message);
    return NULL;
  }
  text[size] = 0;

  /* Read and validate the target before destroying the current scene. */
  if (!ldk_scene_systems_from_tml(text, &systems, result))
  {
    ldk_log_error("[Scene] Systems preflight failed for asset '%s': %s\n",
        scene->path.buf,
        result ? result->error : "see previous scene diagnostic");
    free(text);
    return NULL;
  }

  ecs = ldk_module_get(LDK_MODULE_ECS);
  session_started = ldk_game_instance_is_started();

  if (ecs && !ldk_scene_systems_validate_bindings(&ecs->system, &systems))
  {
    ldk_scene_result_set_error(result, "invalid scene system configuration");
    ldk_scene_systems_clear(&systems);
    free(text);
    return NULL;
  }

  /* The outgoing script must still see the old systems and entities. */
  if (session_started)
  {
    ldk_script_current_scene_stop();
  }

  if (ecs && ecs->system.is_started &&
      !ldk_scene_systems_stop_missing(&ecs->system, NULL))
  {
    ldk_scene_result_set_error(result, "failed to stop previous scene systems");
    ldk_scene_systems_clear(&systems);
    if (session_started) ldk_game_instance_stop();
    free(text);
    return NULL;
  }

  if (session_started)
  {
    /* Discard notifications from both the old script and system teardown,
     * before creating anything that belongs to the new scene. */
    ldk_event_queue_broadcast_typed(ldk_module_get(LDK_MODULE_EVENT), false);
  }

  if (!s_ecs_clear())
  {
    ldk_scene_result_set_error(result, "failed to clear ECS");
    ldk_scene_systems_clear(&systems);
    if (session_started)
    {
      ldk_game_instance_stop();
    }
    free(text);
    return NULL;
  }

  manager->current_scene = NULL;
  ldk_scene_systems_clear(&manager->current_systems);

  if (!ldk_scene_from_tml_with_systems(text, &systems, result))
  {
    ldk_log_error("[Scene] Deserialization failed for asset '%s': %s\n",
        scene->path.buf,
        result ? result->error : "see previous scene diagnostic");
    free(text);
    /* The low-level loader can leave partially deserialized entities. */
    if (session_started)
    {
      ldk_game_instance_stop();
    }
    s_ecs_clear();
    ldk_scene_systems_clear(&systems);
    return NULL;
  }

  free(text);
  manager->current_systems = systems;
  manager->current_scene = scene;

  if (session_started && ecs &&
      !ldk_scene_systems_start(&ecs->system, &manager->current_systems))
  {
    ldk_scene_result_set_error(result, "failed to initialize scene systems");
    ldk_game_instance_stop();
    s_ecs_clear();
    ldk_scene_systems_clear(&manager->current_systems);
    manager->current_scene = NULL;
    return NULL;
  }

  if (session_started && !ldk_script_current_scene_start())
  {
    ldk_scene_result_set_error(result, "failed to start scene script");
    ldk_game_instance_stop();
    s_ecs_clear();
    ldk_scene_systems_clear(&manager->current_systems);
    manager->current_scene = NULL;
    return NULL;
  }

  return scene;
}

bool ldk_scene_manager_initialize(LDKSceneManager *manager)
{
  if (!manager)
  {
    return false;
  }

  memset(manager, 0, sizeof(*manager));
  manager->is_initialized = true;
  return true;
}

bool ldk_scene_manager_override(
    LDKSceneManager *manager, const LDKSceneManagerConfig *config)
{
  LDKScene *new_scenes = NULL;
  u32 new_scene_count = 0;

  if (!manager || !manager->is_initialized || ldk_game_instance_is_started() ||
      ldk_game_instance_is_updating())
  {
    return false;
  }

  if (config)
  {
    if (!s_catalog_is_valid(config))
    {
      return false;
    }

    new_scenes = config->scene_count ? s_catalog_copy(config) : NULL;
    if (config->scene_count && !new_scenes)
    {
      return false;
    }

    new_scene_count = config->scene_count;
  }

  if (!ldk_scene_manager_unload(manager))
  {
    free(new_scenes);
    return false;
  }

  free(manager->scenes);
  manager->scenes = new_scenes;
  manager->scene_count = new_scene_count;
  return true;
}

bool ldk_scene_manager_catalog_validate(const LDKScene *scenes, u32 count)
{
  if (count && !scenes)
  {
    return false;
  }
  for (u32 i = 0; i < count; ++i)
  {
    LDKAssetPath path;
    if (!ldk_asset_path_set(&path, scenes[i].path.buf))
    {
      return false;
    }
    for (u32 j = 0; j < i; ++j)
    {
      if (strcmp(path.buf, scenes[j].path.buf) == 0)
      {
        return false;
      }
    }
  }
  return true;
}

bool ldk_scene_manager_catalog_exchange(
    LDKSceneManager *manager, LDKScene **scenes, u32 *count)
{
  if (!manager || !manager->is_initialized || !scenes || !count ||
      ldk_game_instance_is_started() || ldk_game_instance_is_updating() ||
      !ldk_scene_manager_catalog_validate(*scenes, *count))
  {
    return false;
  }
  LDKAssetPath current_path = {0};
  if (manager->current_scene)
  {
    current_path = manager->current_scene->path;
  }
  for (u32 i = 0; i < *count; ++i)
  {
    (*scenes)[i].index = i;
    if (!(*scenes)[i].name.buf[0])
    {
      s_scene_name_set(&(*scenes)[i]);
    }
  }
  LDKScene *old_scenes = manager->scenes;
  u32 old_count = manager->scene_count;
  manager->scenes = *scenes;
  manager->scene_count = *count;
  manager->current_scene = current_path.length
                               ? ldk_scene_manager_find(manager, current_path.buf)
                               : NULL;
  *scenes = old_scenes;
  *count = old_count;
  ldk_scene_manager_pending_clear(manager);
  return true;
}

bool ldk_scene_manager_configure_file(LDKSceneManager *manager,
    const char *ini_path, LDKSceneResult *result)
{
  XIni ini = {0};
  XIniError error = {0};
  LDKSceneManagerConfig config = {0};
  LDKAssetPath *paths = NULL;
  XSmallstr *names = NULL;
  bool ok = false;
  int section = -1;
  unsigned long count = 0;
  char *end;
  char invalid_detail[128] = "invalid or missing [scenes] entry";

  ldk_scene_result_clear(result);
  if (!manager || !ini_path)
  {
    ldk_scene_result_set_error(result, "invalid scene catalog arguments");
    return false;
  }
  if (!x_ini_load_file(ini_path, &ini, &error))
  {
    char message[256];
    snprintf(message, sizeof(message),
        "cannot load scene catalog INI '%s' at %d:%d: %s",
        ini_path, error.line, error.column,
        error.message ? error.message : "unknown INI error");
    ldk_scene_result_set_error(result, message);
    x_ini_free(&ini);
    return false;
  }


  for (int i = 0; i < x_ini_section_count(&ini); ++i)
  {
    if (strcmp(x_ini_section_name(&ini, i), "scenes") == 0)
    {
      section = i;
      break;
    }
  }
  if (section >= 0)
  {
    const char *value = x_ini_get(&ini, "scenes", "count", NULL);
    if (!value || !isdigit((unsigned char)*value))
    {
      snprintf(invalid_detail, sizeof(invalid_detail),
          "[scenes].count must be a nonnegative integer");
      goto invalid;
    }
    errno = 0;
    count = strtoul(value, &end, 10);
    /* At least one path key per entry; also bound allocations by input size. */
    if (errno || *end || count > (unsigned long)x_ini_key_count(&ini, section))
    {
      snprintf(invalid_detail, sizeof(invalid_detail),
          "[scenes].count is malformed or exceeds available entries");
      goto invalid;
    }
    for (int i = 0; i < x_ini_key_count(&ini, section); ++i)
    {
      const char *key = x_ini_key_name(&ini, section, i);
      char canonical[48];
      unsigned long index;
      if (strcmp(key, "count") == 0)
      {
        continue;
      }
      if (!isdigit((unsigned char)*key))
      {
        snprintf(invalid_detail, sizeof(invalid_detail),
            "invalid [scenes] key '%.85s'", key);
        goto invalid;
      }
      errno = 0;
      index = strtoul(key, &end, 10);
      if (errno || index >= count ||
          (strcmp(end, ".path") != 0 && strcmp(end, ".name") != 0))
      {
        snprintf(invalid_detail, sizeof(invalid_detail),
            "out-of-range or malformed [scenes] key '%.80s'", key);
        goto invalid;
      }
      snprintf(canonical, sizeof(canonical), "%lu%s", index, end);
      if (strcmp(canonical, key) != 0)
      {
        snprintf(invalid_detail, sizeof(invalid_detail),
            "noncanonical [scenes] key '%.85s'", key);
        goto invalid;
      }
    }
  }
  if (count)
  {
    paths = calloc(count, sizeof(*paths));
    names = calloc(count, sizeof(*names));
    if (!paths || !names)
    {
      ldk_scene_result_set_error(result, "failed to allocate scene catalog");
      goto done;
    }
  }
  for (u32 i = 0; i < (u32)count; ++i)
  {
    char key[48];
    const char *value;
    snprintf(key, sizeof(key), "%u.path", i);
    value = x_ini_get(&ini, "scenes", key, NULL);
#ifdef LDK_EDITOR
    if (value && !ldk_asset_reference_is_guid(value))
      ldk_log_error("[Asset Registry] Direct scene catalog path '%s' "
          "is valid but should use a GUID.\n", value);
#endif
    LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
    if (!value || (ldk_asset_reference_is_guid(value) &&
                      (!source || !ldk_asset_source_reference_resolve(
                           source, value, &paths[i]))) ||
        (!ldk_asset_reference_is_guid(value) &&
            !ldk_asset_path_set(&paths[i], value)))
    {
      snprintf(invalid_detail, sizeof(invalid_detail),
          "invalid or missing [scenes].%u.path", i);
      goto invalid;
    }
    snprintf(key, sizeof(key), "%u.name", i);
    value = x_ini_get(&ini, "scenes", key, "");
    if (strlen(value) >= sizeof(names[i].buf))
    {
      snprintf(invalid_detail, sizeof(invalid_detail),
          "[scenes].%u.name is too long", i);
      goto invalid;
    }
    x_smallstr_from_cstr(&names[i], value);
  }
  config.scenes = paths;
  config.names = names;
  config.scene_count = (u32)count;
  if (!s_catalog_is_valid(&config))
  {
    snprintf(invalid_detail, sizeof(invalid_detail),
        "duplicate or invalid scene asset paths");
    goto invalid;
  }

  ok = ldk_scene_manager_override(manager, &config);
  if (!ok)
  {
    ldk_scene_result_set_error(result, "failed to apply scene catalog");
  }
  goto done;

invalid:
  {
    char message[256];
    snprintf(message, sizeof(message),
        "invalid scene catalog '%s': %s", ini_path, invalid_detail);
    ldk_scene_result_set_error(result, message);
  }
done:
  free(paths);
  free(names);
  x_ini_free(&ini);
  return ok;
}

void ldk_scene_manager_terminate(LDKSceneManager *manager)
{
  if (!manager)
  {
    return;
  }

  if (manager->is_initialized && !ldk_scene_manager_unload(manager))
  {
    return;
  }

  free(manager->scenes);
  ldk_scene_systems_clear(&manager->current_systems);
  memset(manager, 0, sizeof(*manager));
}

u32 ldk_scene_manager_count(const LDKSceneManager *manager)
{
  if (!manager || !manager->is_initialized)
  {
    return 0;
  }

  return manager->scene_count;
}

const LDKScene *ldk_scene_manager_at(
    const LDKSceneManager *manager, u32 index)
{
  if (!s_manager_is_configured(manager) || index >= manager->scene_count)
  {
    return NULL;
  }

  return &manager->scenes[index];
}

const LDKScene *ldk_scene_manager_find(
    const LDKSceneManager *manager, const char *path)
{
  LDKAssetPath asset_path;
  u32 i;

  if (!s_manager_is_configured(manager) ||
      !ldk_asset_path_set(&asset_path, path))
  {
    return NULL;
  }

  for (i = 0; i < manager->scene_count; i++)
  {
    if (s_path_equal(&manager->scenes[i].path, &asset_path))
    {
      return &manager->scenes[i];
    }
  }

  return NULL;
}

const LDKScene *ldk_scene_manager_load(
    LDKSceneManager *manager, u32 index, LDKSceneResult *result)
{
  const LDKScene *scene;

  if (!manager || !manager->is_initialized)
  {
    ldk_scene_result_set_error(result, "Scene Manager is not initialized");
    return NULL;
  }

  if (!s_manager_is_configured(manager))
  {
    ldk_scene_result_set_error(result, "Scene Manager is not configured");
    return NULL;
  }

  scene = ldk_scene_manager_at(manager, index);
  if (!scene)
  {
    ldk_scene_result_set_error(result, "scene index is out of range");
    return NULL;
  }

  if (ldk_game_instance_is_updating())
  {
    manager->pending_scene_index = index;
    manager->has_pending_scene = true;
    ldk_scene_result_clear(result);
    return scene;
  }

  return s_scene_load(manager, scene, result);
}

const LDKScene *ldk_scene_manager_load_path(
    LDKSceneManager *manager, const char *path, LDKSceneResult *result)
{
  const LDKScene *scene;

  if (!manager || !manager->is_initialized)
  {
    ldk_scene_result_set_error(result, "Scene Manager is not initialized");
    return NULL;
  }

  if (!s_manager_is_configured(manager))
  {
    ldk_scene_result_set_error(result, "Scene Manager is not configured");
    return NULL;
  }

  scene = ldk_scene_manager_find(manager, path);
  if (!scene)
  {
    ldk_scene_result_set_error(result, "scene path is not registered");
    return NULL;
  }

  return ldk_scene_manager_load(manager, scene->index, result);
}

const LDKScene *ldk_scene_manager_load_next(
    LDKSceneManager *manager, LDKSceneResult *result)
{
  u32 next_index;

  if (!manager || !manager->is_initialized)
  {
    ldk_scene_result_set_error(result, "Scene Manager is not initialized");
    return NULL;
  }

  if (!s_manager_is_configured(manager))
  {
    ldk_scene_result_set_error(result, "Scene Manager is not configured");
    return NULL;
  }

  if (!manager->current_scene && !manager->has_pending_scene)
  {
    ldk_scene_result_set_error(result, "there is no current scene");
    return NULL;
  }

  next_index = manager->has_pending_scene
                   ? manager->pending_scene_index + 1u
                   : manager->current_scene->index + 1u;

  if (next_index >= manager->scene_count)
  {
    ldk_scene_result_set_error(
        result, "the current scene is the last registered scene");
    return NULL;
  }

  return ldk_scene_manager_load(manager, next_index, result);
}

bool ldk_scene_manager_unload(LDKSceneManager *manager)
{
  LDKECS *ecs;

  if (!manager || !manager->is_initialized || ldk_game_instance_is_updating())
  {
    return false;
  }

  /* Unloading the active scene ends its session, unlike a transition. */
  if (ldk_game_instance_is_started() && !ldk_game_instance_stop())
    return false;

  ecs = ldk_engine_is_initialized() ? ldk_module_get(LDK_MODULE_ECS) : NULL;
  if (ecs && ecs->system.is_started &&
      !ldk_scene_systems_stop_missing(&ecs->system, NULL))
  {
    return false;
  }

  if (!s_ecs_clear())
  {
    return false;
  }

  manager->current_scene = NULL;
  ldk_scene_systems_clear(&manager->current_systems);
  ldk_scene_manager_pending_clear(manager);
  return true;
}

const LDKScene *ldk_scene_manager_current(const LDKSceneManager *manager)
{
  if (!manager || !manager->is_initialized)
  {
    return NULL;
  }

  return manager->current_scene;
}

const LDKSceneSystems *ldk_scene_manager_systems_get(
    const LDKSceneManager *manager)
{
  return manager && manager->is_initialized ? &manager->current_systems : NULL;
}

bool ldk_scene_manager_current_reset(LDKSceneManager *manager)
{
  if (!manager || !manager->is_initialized || ldk_game_instance_is_started() ||
      ldk_game_instance_is_updating())
  {
    return false;
  }

  manager->current_scene = NULL;
  ldk_scene_systems_clear(&manager->current_systems);
  ldk_scene_manager_pending_clear(manager);
  ldk_scene_properties_reset();
  return true;
}

bool ldk_scene_manager_process_pending(LDKSceneManager *manager)
{
  u32 index;
  LDKSceneResult result;

  if (!manager || !manager->is_initialized || ldk_game_instance_is_updating())
  {
    return false;
  }

  if (!manager->has_pending_scene)
  {
    return true;
  }

  index = manager->pending_scene_index;
  ldk_scene_manager_pending_clear(manager);

  if (!ldk_scene_manager_load(manager, index, &result))
  {
    ldk_log_error("Deferred scene load failed: %s\n", result.error);
    return false;
  }

  return true;
}

void ldk_scene_manager_pending_clear(LDKSceneManager *manager)
{
  if (!manager)
  {
    return;
  }

  manager->has_pending_scene = false;
  manager->pending_scene_index = 0;
}
