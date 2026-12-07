#include <ldk_scene_systems.h>
#include <ldk.h>
#include <ldk_game.h>
#include <ldk_material_asset.h>
#include <ldk_skybox_asset.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_asset_source.h>
#include <module/ldk_ecs.h>

#include <stdx/stdx_tml.h>

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const LDKSystemMeta *s_scene_system_meta_find(u64 id)
{
  LDKGame *game = ldk_game_get();

  if (!game || !game->system_metadata_count || !game->system_metadata_get)
  {
    return NULL;
  }

  u32 count = game->system_metadata_count();
  for (u32 i = 0; i < count; ++i)
  {
    const LDKSystemMeta *meta = game->system_metadata_get(i);
    if (meta && meta->id == id)
    {
      return meta;
    }
  }

  return NULL;
}

static bool s_scene_system_data_initialize_handles(
    void *data, u32 data_size, const LDKSystemMeta *meta)
{
  u8 *base;

  if (!data || !meta || meta->size != data_size ||
      (meta->field_count && !meta->fields))
  {
    return false;
  }

  base = (u8 *)data;
  for (u32 i = 0; i < meta->field_count; ++i)
  {
    const LDKComponentFieldMeta *field = &meta->fields[i];
    u32 field_size;
    u32 alignment;

    switch (field->type)
    {
    case LDK_FIELD_ENTITY:
      field_size = sizeof(LDKEntity);
      alignment = _Alignof(LDKEntity);
      break;
    case LDK_FIELD_ASSET_MESH:
      field_size = sizeof(LDKAssetMesh);
      alignment = _Alignof(LDKAssetMesh);
      break;
    case LDK_FIELD_ASSET_FONT:
      field_size = sizeof(LDKAssetFont);
      alignment = _Alignof(LDKAssetFont);
      break;
    case LDK_FIELD_ASSET_TEXTURE_ATLAS:
      field_size = sizeof(LDKAssetTextureAtlas);
      alignment = _Alignof(LDKAssetTextureAtlas);
      break;
    case LDK_FIELD_ASSET_IMAGE:
      field_size = sizeof(LDKAssetImage);
      alignment = _Alignof(LDKAssetImage);
      break;
    case LDK_FIELD_ASSET_PREFAB:
      field_size = sizeof(LDKAssetPrefab);
      alignment = _Alignof(LDKAssetPrefab);
      break;
    case LDK_FIELD_ASSET_MATERIAL:
      field_size = sizeof(LDKAssetMaterial);
      alignment = _Alignof(LDKAssetMaterial);
      break;
    case LDK_FIELD_ASSET_SKYBOX:
      field_size = sizeof(LDKAssetSkybox);
      alignment = _Alignof(LDKAssetSkybox);
      break;
    default:
      continue;
    }

    if (field->offset > data_size || field_size > data_size - field->offset ||
        field->offset % alignment != 0)
    {
      return false;
    }

    switch (field->type)
    {
    case LDK_FIELD_ENTITY:
      *(LDKEntity *)(base + field->offset) = x_handle_null();
      break;
    case LDK_FIELD_ASSET_MESH:
      *(LDKAssetMesh *)(base + field->offset) = ldk_asset_mesh_null();
      break;
    case LDK_FIELD_ASSET_FONT:
      *(LDKAssetFont *)(base + field->offset) = ldk_asset_font_null();
      break;
    case LDK_FIELD_ASSET_TEXTURE_ATLAS:
      *(LDKAssetTextureAtlas *)(base + field->offset) =
          ldk_asset_texture_atlas_null();
      break;
    case LDK_FIELD_ASSET_IMAGE:
      *(LDKAssetImage *)(base + field->offset) = ldk_asset_image_null();
      break;
    case LDK_FIELD_ASSET_PREFAB:
      *(LDKAssetPrefab *)(base + field->offset) = ldk_asset_prefab_null();
      break;
    case LDK_FIELD_ASSET_MATERIAL:
      *(LDKAssetMaterial *)(base + field->offset) =
          ldk_asset_material_null();
      break;
    case LDK_FIELD_ASSET_SKYBOX:
      *(LDKAssetSkybox *)(base + field->offset) =
          ldk_asset_skybox_null();
      break;
    default:
      break;
    }
  }

  return true;
}

static void *s_scene_system_data_create(
    u64 system_id, u32 data_size, const LDKSystemMeta *meta)
{
  void *data;

  if (!data_size || !meta || meta->id != system_id || meta->size != data_size)
  {
    return NULL;
  }

  data = calloc(1, data_size);
  if (!data)
  {
    return NULL;
  }

  if (!s_scene_system_data_initialize_handles(data, data_size, meta))
  {
    free(data);
    return NULL;
  }

  return data;
}

static bool s_scene_system_find_index(
    const LDKSceneSystems *systems, u64 id, u32 *out_index)
{
  if (!systems || id == 0)
  {
    return false;
  }

  for (u32 i = 0; i < systems->count; ++i)
  {
    if (systems->ids[i] == id)
    {
      if (out_index)
      {
        *out_index = i;
      }
      return true;
    }
  }

  return false;
}

static bool s_scene_systems_reserve(
    LDKSceneSystems *systems, u32 min_capacity)
{
  u64 *ids;
  void **data;
  u32 *data_sizes;
  u32 capacity;

  if (!systems)
  {
    return false;
  }

  if (systems->capacity >= min_capacity && systems->ids &&
      systems->data && systems->data_sizes)
  {
    return true;
  }

  capacity = systems->capacity ? systems->capacity : 8u;
  if (systems->ids && capacity < min_capacity &&
      capacity <= UINT32_MAX / 2u)
  {
    capacity *= 2u;
  }
  while (capacity < min_capacity)
  {
    if (capacity > UINT32_MAX / 2u)
    {
      capacity = min_capacity;
      break;
    }
    capacity *= 2u;
  }

  if (capacity < min_capacity ||
      (capacity && sizeof(*ids) > SIZE_MAX / (size_t)capacity))
  {
    return false;
  }

  ids = (u64 *)malloc(sizeof(*ids) * (size_t)capacity);
  data = (void **)calloc(capacity, sizeof(*data));
  data_sizes = (u32 *)calloc(capacity, sizeof(*data_sizes));
  if (!ids || !data || !data_sizes)
  {
    free(data_sizes);
    free(data);
    free(ids);
    return false;
  }

  if (systems->count)
  {
    if (systems->data)
    {
      memcpy(data, systems->data, sizeof(*data) * (size_t)systems->count);
      memcpy(data_sizes, systems->data_sizes,
          sizeof(*data_sizes) * (size_t)systems->count);
    }
    memcpy(ids, systems->ids, sizeof(*ids) * (size_t)systems->count);
  }

  free(systems->ids);
  free(systems->data);
  free(systems->data_sizes);
  systems->data = data;
  systems->data_sizes = data_sizes;
  systems->ids = ids;
  systems->capacity = capacity;
  return true;
}

static void s_scene_system_data_arrays_release(u64 id, void *data, u32 size)
{
  const LDKSystemMeta *meta = s_scene_system_meta_find(id);
  if (!data || !meta || meta->size != size) return;
  for (u32 i = 0; i < meta->field_count; ++i)
  {
    const LDKComponentFieldMeta *field = &meta->fields[i];
    if (field->type != LDK_FIELD_ARRAY ||
        field->offset > size || sizeof(XArray *) > size - field->offset)
      continue;
    XArray **array = (XArray **)((u8 *)data + field->offset);
    if (*array) x_array_destroy(*array);
    *array = NULL;
  }
}

static bool s_scene_system_data_release(LDKSceneSystems *systems, u32 index)
{
  void *data = systems->data ? systems->data[index] : NULL;
  LDKSystemRegistry *registry =
      ldk_engine_is_initialized() ? ldk_ecs_system_registry_get() : NULL;
  if (data && registry &&
      ldk_system_registry_system_data_get(
          registry, systems->ids[index]) == data)
  {
    if ((ldk_system_registry_system_is_started(registry, systems->ids[index]) &&
         !ldk_system_registry_system_stop(registry, systems->ids[index])) ||
        !ldk_system_registry_system_data_set(
            registry, systems->ids[index], NULL))
    {
      return false;
    }
  }
  s_scene_system_data_arrays_release(systems->ids[index], data,
      systems->data_sizes[index]);
  free(data);
  if (systems->data)
  {
    systems->data[index] = NULL;
    systems->data_sizes[index] = 0;
  }
  return true;
}

void *ldk_scene_systems_data_get(const LDKSceneSystems *systems, u64 system_id)
{
  u32 index;
  return s_scene_system_find_index(systems, system_id, &index) && systems->data
      ? systems->data[index] : NULL;
}

bool ldk_scene_systems_prepare(
    LDKSystemRegistry *registry, LDKSceneSystems *systems)
{
  if (!registry || !systems || ldk_system_registry_is_busy(registry))
  {
    return false;
  }
  for (u32 i = 0; i < systems->count; ++i)
  {
    LDKSystemDesc desc = {0};
    if (!ldk_system_registry_find_by_id(registry, systems->ids[i], &desc))
    {
      continue;
    }
    if (systems->data[i])
    {
      if (systems->data_sizes[i] != desc.data_size)
      {
        return false;
      }
      continue;
    }
    if (desc.data_size)
    {
      const LDKSystemMeta *meta =
          s_scene_system_meta_find(systems->ids[i]);
      systems->data[i] = s_scene_system_data_create(
          systems->ids[i], desc.data_size, meta);
      if (!systems->data[i])
      {
        return false;
      }
      systems->data_sizes[i] = desc.data_size;
    }
  }
  return true;
}

void ldk_scene_systems_clear(LDKSceneSystems *systems)
{
  if (!systems)
  {
    return;
  }

  LDKSystemRegistry *registry =
      ldk_engine_is_initialized() ? ldk_ecs_system_registry_get() : NULL;
  if (registry && ldk_system_registry_is_busy(registry))
  {
    return;
  }
  for (u32 i = systems->count; i > 0; --i)
  {
    if (!s_scene_system_data_release(systems, i - 1u))
    {
      return;
    }
  }
  free(systems->data);
  free(systems->data_sizes);
  free(systems->ids);
  memset(systems, 0, sizeof(*systems));
}

bool ldk_scene_systems_contains(const LDKSceneSystems *systems, u64 id)
{
  return s_scene_system_find_index(systems, id, NULL);
}

bool ldk_scene_systems_add(LDKSceneSystems *systems, u64 id)
{
  if (!systems || id == 0)
  {
    return false;
  }

  if (ldk_scene_systems_contains(systems, id))
  {
    return true;
  }

  if (systems->count == UINT32_MAX ||
      !s_scene_systems_reserve(systems, systems->count + 1u))
  {
    return false;
  }

  systems->ids[systems->count] = id;
  systems->data[systems->count] = NULL;
  systems->data_sizes[systems->count] = 0;
  systems->count += 1u;
  LDKSystemRegistry *registry =
      ldk_engine_is_initialized() ? ldk_ecs_system_registry_get() : NULL;
  LDKSystemDesc desc = {0};
  if (registry && ldk_system_registry_find_by_id(registry, id, &desc) &&
      desc.data_size)
  {
    const LDKSystemMeta *meta = s_scene_system_meta_find(id);
    if (meta)
    {
      void *data = s_scene_system_data_create(id, desc.data_size, meta);
      if (!data)
      {
        systems->count -= 1u;
        return false;
      }
      systems->data[systems->count - 1u] = data;
      systems->data_sizes[systems->count - 1u] = desc.data_size;
    }
  }
  return true;
}

bool ldk_scene_systems_remove(LDKSceneSystems *systems, u64 id)
{
  u32 index;

  LDKSystemRegistry *registry =
      ldk_engine_is_initialized() ? ldk_ecs_system_registry_get() : NULL;
  if ((registry && ldk_system_registry_is_busy(registry)) ||
      !s_scene_system_find_index(systems, id, &index))
  {
    return false;
  }

  if (!s_scene_system_data_release(systems, index))
  {
    return false;
  }
  memmove(&systems->data[index], &systems->data[index + 1u],
      sizeof(*systems->data) * (size_t)(systems->count - index - 1u));
  memmove(&systems->data_sizes[index], &systems->data_sizes[index + 1u],
      sizeof(*systems->data_sizes) * (size_t)(systems->count - index - 1u));
  memmove(&systems->ids[index], &systems->ids[index + 1u],
      sizeof(*systems->ids) * (size_t)(systems->count - index - 1u));
  systems->count -= 1u;
  return true;
}

static bool s_scene_system_id_parse(
    const TMLEntry *entry, u64 *out_id)
{
  i64 integer;
  TMLString string;
  unsigned long long value;
  char *end;

  if (!entry || !out_id)
  {
    return false;
  }

  if (tml_entry_get_i64(entry, &integer))
  {
    if (integer <= 0)
    {
      return false;
    }

    *out_id = (u64)integer;
    return true;
  }

  if (!tml_entry_get_string(entry, &string) || !string.data ||
      string.size == 0 || string.data[0] == '-')
  {
    return false;
  }

  errno = 0;
  value = strtoull(string.data, &end, 0);
  if (errno == ERANGE || end == string.data || *end != 0 ||
      value == 0)
  {
    return false;
  }

  *out_id = (u64)value;
  return true;
}

bool ldk_scene_systems_from_tml(
    const char *source, LDKSceneSystems *out, LDKSceneResult *result)
{
  TMLParseResult parse;
  const TMLNode *scene;
  const TMLNode *node;
  LDKSceneSystems systems = {0};

  ldk_scene_result_clear(result);

  LDKSystemRegistry *registry =
      ldk_engine_is_initialized() ? ldk_ecs_system_registry_get() : NULL;
  if (!source || !out || (registry && ldk_system_registry_is_busy(registry)))
  {
    ldk_scene_result_set_error(result, "invalid scene systems arguments");
    return false;
  }

  parse = tml_parse(source);
  if (!parse.ok)
  {
    char error[256];
    snprintf(error, sizeof(error), "TML parse error at %u:%u: %s", parse.line,
        parse.column, parse.error);
    ldk_scene_result_set_error(result, error);
    return false;
  }

  scene = tml_path_find_node(parse.document, "scene");
  if (!scene)
  {
    ldk_scene_result_set_error(result, "scene node is missing");
    tml_document_free(parse.document);
    return false;
  }

  if (!tml_node_find_child(parse.document, scene, "entities"))
  {
    ldk_scene_result_set_error(result, "scene.entities node is missing");
    tml_document_free(parse.document);
    return false;
  }

  node = tml_node_find_child(parse.document, scene, "systems");
  if (node)
  {
    if (node->entry_count != 0)
    {
      ldk_scene_result_set_error(
          result, "scene.systems must contain system nodes");
      goto failed;
    }

    for (u32 i = 0; i < node->child_count; ++i)
    {
      const TMLNode *child = tml_node_child_at(parse.document, node, i);
      const TMLEntry *entry;
      u64 id;

      if (!child)
      {
        ldk_scene_result_set_error(result, "invalid system node");
        goto failed;
      }

      entry = tml_node_find_entry(parse.document, child, "id");
      if (!s_scene_system_id_parse(entry, &id))
      {
        ldk_scene_result_set_error(result, "invalid scene system id");
        goto failed;
      }

      /* Legacy grouping entries are deliberately ignored. */

      if (ldk_scene_systems_contains(&systems, id))
      {
        ldk_scene_result_set_error(result, "duplicate scene system id");
        goto failed;
      }

      if (!ldk_scene_systems_add(&systems, id))
      {
        ldk_scene_result_set_error(result, "failed to allocate scene systems");
        goto failed;
      }
    }
  }

  tml_document_free(parse.document);
  ldk_scene_systems_clear(out);
  *out = systems;
  return true;

failed:
  tml_document_free(parse.document);
  ldk_scene_systems_clear(&systems);
  return false;
}

static void s_scene_systems_file_error(LDKSceneResult *result,
    const char *stage, const char *path, int os_error)
{
  char message[256];
  if (os_error)
  {
    snprintf(message, sizeof(message),
        "scene systems preflight: cannot %s '%s': %s", stage,
        path ? path : "<null>", strerror(os_error));
  }
  else
  {
    snprintf(message, sizeof(message),
        "scene systems preflight: cannot %s '%s'", stage,
        path ? path : "<null>");
  }
  ldk_scene_result_set_error(result, message);
}

bool ldk_scene_systems_load_tml_file(
    const char *path, LDKSceneSystems *out, LDKSceneResult *result)
{
  FILE *file;
  long size;
  char *source;
  bool ok;
  int os_error;

  ldk_scene_result_clear(result);

  if (!path || !path[0] || !out)
  {
    ldk_scene_result_set_error(result, "invalid scene systems arguments");
    return false;
  }

  file = fopen(path, "rb");
  if (!file)
  {
    s_scene_systems_file_error(result, "open", path, errno);
    return false;
  }

  if (fseek(file, 0, SEEK_END) != 0)
  {
    os_error = errno;
    fclose(file);
    s_scene_systems_file_error(result, "seek", path, os_error);
    return false;
  }
  size = ftell(file);
  if (size < 0)
  {
    os_error = errno;
    fclose(file);
    s_scene_systems_file_error(result, "determine size of", path, os_error);
    return false;
  }
  if (fseek(file, 0, SEEK_SET) != 0)
  {
    os_error = errno;
    fclose(file);
    s_scene_systems_file_error(result, "rewind", path, os_error);
    return false;
  }
  if ((unsigned long long)size >= (unsigned long long)SIZE_MAX)
  {
    fclose(file);
    s_scene_systems_file_error(result, "allocate (too large)", path, 0);
    return false;
  }

  source = (char *)malloc((size_t)size + 1u);
  if (!source)
  {
    fclose(file);
    s_scene_systems_file_error(result, "allocate memory for", path, 0);
    return false;
  }

  ok = fread(source, 1, (size_t)size, file) == (size_t)size;
  os_error = ok ? 0 : (ferror(file) ? errno : 0);
  if (fclose(file) != 0 && ok)
  {
    ok = false;
    os_error = errno;
  }
  if (!ok)
  {
    free(source);
    s_scene_systems_file_error(result, "read completely", path, os_error);
    return false;
  }

  source[size] = 0;
  ok = ldk_scene_systems_from_tml(source, out, result);
  if (!ok)
  {
    ldk_log_error("[Scene] Systems preflight failed for '%s': %s\n", path,
        result ? result->error : "see previous scene diagnostic");
  }
  free(source);
  return ok;
}

bool ldk_scene_systems_validate_bindings(
    LDKSystemRegistry *registry, const LDKSceneSystems *systems)
{
  if (!registry || !systems)
  {
    return false;
  }

  for (u32 i = 0; i < systems->count; ++i)
  {
    u64 id = systems->ids[i];

    LDKSystemDesc desc = {0};
    if (!ldk_system_registry_find_by_id(registry, id, &desc))
    {
      ldk_log_error("Scene references unregistered system 0x%016" PRIx64
                    ". Skipping.\n",
          id);
      continue;
    }

  }

  return true;
}

bool ldk_scene_systems_stop_missing(
    LDKSystemRegistry *registry, const LDKSceneSystems *systems)
{
  u32 count;

  if (!registry || !registry->is_started)
  {
    return false;
  }

  count = ldk_system_registry_count(registry);
  for (u32 i = count; i > 0; --i)
  {
    LDKSystemDesc desc = {0};
    if (!ldk_system_registry_at(registry, i - 1u, &desc))
    {
      return false;
    }

    if (systems && ldk_scene_systems_contains(systems, desc.id))
    {
      continue;
    }

    if (!ldk_system_registry_system_stop(registry, desc.id))
    {
      ldk_log_error("Failed to stop system 0x%016" PRIx64 ".\n", desc.id);
      return false;
    }

    if (!ldk_system_registry_system_data_set(registry, desc.id, NULL))
    {
      return false;
    }
  }

  return true;
}

bool ldk_scene_systems_start(
    LDKSystemRegistry *registry, LDKSceneSystems *systems)
{
  u32 registry_count;
  u32 started_count = 0;
  u64 *started;

  if (!registry || !registry->is_started || !systems ||
      !ldk_scene_systems_validate_bindings(registry, systems) ||
      !ldk_scene_systems_prepare(registry, systems))
  {
    return false;
  }

  registry_count = ldk_system_registry_count(registry);
  started = registry_count
      ? (u64 *)calloc(registry_count, sizeof(*started))
      : NULL;
  if (registry_count && !started)
  {
    ldk_log_error("[Scene] Failed to allocate startup tracking for %u systems.\n",
        registry_count);
    return false;
  }

  for (u32 i = 0; i < registry_count; ++i)
  {
    LDKSystemDesc desc = {0};
    u32 index;
    if (!ldk_system_registry_at(registry, i, &desc))
    {
      ldk_log_error("[Scene] Failed to retrieve system at registry index %u.\n", i);
      goto failed;
    }
    if (!s_scene_system_find_index(systems, desc.id, &index))
    {
      continue;
    }
    if (ldk_system_registry_system_data_get(registry, desc.id) !=
            systems->data[index] &&
        !ldk_system_registry_system_stop(registry, desc.id))
    {
      ldk_log_error("[Scene] Failed to stop system '%s' (0x%016" PRIx64
                    ") before rebinding data.\n",
          desc.name ? desc.name : "<unnamed system>", desc.id);
      goto failed;
    }
    if (ldk_system_registry_system_is_started(registry, desc.id))
    {
      continue;
    }
    if (!ldk_system_registry_system_data_set(
            registry, desc.id, systems->data[index]))
    {
      ldk_log_error("[Scene] Failed to bind data for system '%s' (0x%016" PRIx64
                    ").\n", desc.name ? desc.name : "<unnamed system>", desc.id);
      goto failed;
    }
    /* Include a failed initializer in unbinding. The registry itself invokes
     * its terminate callback exactly once on initialization failure. */
    started[started_count++] = desc.id;
    if (!ldk_system_registry_system_start(registry, desc.id))
    {
      ldk_log_error("Failed to initialize scene system '%s' "
                    "(0x%016" PRIx64 ").\n",
          desc.name ? desc.name : "<unnamed system>", desc.id);
      goto failed;
    }
  }
  free(started);
  return true;

failed:
  while (started_count)
  {
    u64 id = started[--started_count];
    ldk_system_registry_system_stop(registry, id);
    ldk_system_registry_system_data_set(registry, id, NULL);

  }
  free(started);
  return false;
}

#ifdef LDK_EDITOR

#include <stdx/stdx_strbuilder.h>

/* Protect persistent references when an incomplete scene was loaded with
 * missing assets. A failed asset load can leave a null handle which otherwise
 * serializes as -1, permanently replacing the original GUID. */
static bool s_scene_systems_guid_references_check(const char *text,
    size_t size, LDKAssetSource *source, LDKSceneResult *result,
    bool existing_scene)
{
  if (!source || !text)
  {
    return true;
  }

  const size_t quoted_length = LDK_ASSET_REFERENCE_LENGTH + 2u;
  for (size_t i = 0; i + quoted_length <= size; ++i)
  {
    if (text[i] != '"' ||
        memcmp(text + i + 1u, "guid:", 5u) != 0 ||
        text[i + quoted_length - 1u] != '"')
    {
      continue;
    }

    char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
    memcpy(reference, text + i + 1u, LDK_ASSET_REFERENCE_LENGTH);
    reference[LDK_ASSET_REFERENCE_LENGTH] = 0;
    if (!ldk_asset_reference_is_guid(reference))
    {
      continue;
    }

    /* Scene properties retain their original reference even if loading the
     * asset fails. A changed environment_map therefore represents an actual
     * replacement or clear, not a missing handle serialized as null. */
    if (existing_scene)
    {
      static const char prefix[] = "    environment_map: ";
      const size_t prefix_size = sizeof(prefix) - 1u;
      const LDKSceneProperties *properties = ldk_scene_properties_get();
      if (properties && i >= prefix_size &&
          (i == prefix_size || text[i - prefix_size - 1u] == '\n') &&
          memcmp(text + i - prefix_size, prefix, prefix_size) == 0 &&
          strcmp(properties->environment_map.buf, reference) != 0)
      {
        i += quoted_length - 1u;
        continue;
      }
    }

    LDKAssetSourceFile file = {0};
    if (!ldk_asset_source_find(source, reference, &file))
    {
      LDKAssetPath resolved = {0};
      bool registered = ldk_asset_source_reference_resolve(
          source, reference, &resolved);
      char message[256];
      if (!registered)
      {
        ldk_log_error("[Scene Asset Check] GUID '%s' not registered; "
            "registry entries=%u; manifest='%s'\n", reference,
            source->registry_count, source->registry_manifest_path.buf);
        snprintf(message, sizeof(message),
            "Scene save blocked: GUID '%s' is not registered.", reference);
      }
      else
      {
        ldk_log_error("[Scene Asset Check] GUID '%s' resolves to '%s'; "
            "file not found; mounted packages=%s; runtree='%s'\n",
            reference, resolved.buf, source->packages ? "yes" : "no",
            source->runtree_path.buf);
        snprintf(message, sizeof(message),
            "Scene save blocked: AssetPath '%.160s' not found.", resolved.buf);
      }
      ldk_scene_result_set_error(result, message);
      return false;
    }
    /* Persist identities referenced by the new scene, including GUIDs
     * resolved directly from a mounted BOX. Never mint a replacement GUID. */
    if (!existing_scene && source->registry_manifest_path.length)
    {
      char canonical[LDK_ASSET_REFERENCE_LENGTH + 1u];
      if (!ldk_asset_source_reference_for_path(source, reference, canonical))
      {
        ldk_scene_result_set_error(result,
            "failed to register scene asset reference");
        return false;
      }
    }
    i += quoted_length - 1u;
  }
  return true;
}

static bool s_scene_systems_existing_guids_check(const char *path,
    LDKAssetSource *source, LDKSceneResult *result)
{
  if (!source)
  {
    return true;
  }

  FILE *file = fopen(path, "rb");
  if (!file)
  {
    if (errno == ENOENT)
    {
      return true;
    }
    ldk_scene_result_set_error(result,
        "failed to inspect existing scene before saving");
    return false;
  }

  bool ok = fseek(file, 0, SEEK_END) == 0;
  long length = ok ? ftell(file) : -1;
  ok = length >= 0 && (u64)length <= UINT64_C(64) * 1024u * 1024u &&
      fseek(file, 0, SEEK_SET) == 0;
  char *data = ok ? malloc((size_t)length + 1u) : NULL;
  if (!data)
  {
    ok = false;
  }
  if (ok)
  {
    ok = fread(data, 1, (size_t)length, file) == (size_t)length;
  }
  if (fclose(file) != 0)
  {
    ok = false;
  }
  if (ok)
  {
    data[length] = 0;
    ok = s_scene_systems_guid_references_check(
        data, (size_t)length, source, result, true);
  }
  else
  {
    ldk_scene_result_set_error(result,
        "failed to read existing scene before saving");
  }
  free(data);
  return ok;
}

bool ldk_scene_systems_to_tml(XStrBuilder *out,
    const LDKSceneSystems *systems, LDKSceneResult *result)
{
  return ldk_scene_to_tml_with_systems(out, systems, result);
}

bool ldk_scene_systems_save_tml_file(const char *path,
    const LDKSceneSystems *systems, LDKSceneResult *result)
{
  XStrBuilder *out;
  FILE *file;
  const char *source;
  size_t size;
  bool ok;

  ldk_scene_result_clear(result);

  if (!path || !systems)
  {
    ldk_scene_result_set_error(result, "invalid scene systems arguments");
    return false;
  }

  out = x_strbuilder_create();
  if (!out)
  {
    ldk_scene_result_set_error(result, "failed to allocate scene serializer");
    return false;
  }

  /* The editor saves through this function, not ldk_scene_save_tml_file.
   * Flush GUID registrations before the scene can reference them on disk. */
  LDKAssetSource *asset_source =
      (LDKAssetSource *)ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  if (!ldk_scene_systems_to_tml(out, systems, result))
  {
    x_strbuilder_destroy(out);
    return false;
  }

  source = x_strbuilder_to_string(out);
  size = x_strbuilder_length(out);
  if (!s_scene_systems_guid_references_check(
          source, size, asset_source, result, false) ||
      !s_scene_systems_existing_guids_check(path, asset_source, result) ||
      (asset_source && !ldk_asset_source_registry_flush(asset_source)))
  {
    x_strbuilder_destroy(out);
    if (!result || result->ok)
    {
      ldk_scene_result_set_error(result,
          "failed to save asset GUID registry");
    }
    return false;
  }

  file = fopen(path, "wb");
  if (!file)
  {
    x_strbuilder_destroy(out);
    ldk_scene_result_set_error(result, "failed to open scene file for writing");
    return false;
  }

  ok = fwrite(source, 1, size, file) == size;
  if (fclose(file) != 0)
  {
    ok = false;
  }
  x_strbuilder_destroy(out);

  if (!ok)
  {
    ldk_scene_result_set_error(result, "failed to write scene TML file");
  }
  else if (asset_source)
  {
    ldk_asset_source_registry_touch(asset_source);
  }
  return ok;
}

#endif // LDK_EDITOR

