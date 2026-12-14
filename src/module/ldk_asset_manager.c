#include <module/ldk_asset_manager.h>
#include <ldk.h>
#include <stdx/stdx_io.h>
#include <stdx/stdx_tml.h>

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define LDK_AUDIO_MEMORY_CACHE_MAX_SIZE (256u * 1024u)

static void *s_asset_source_read(LDKAssetManager *manager, const char *path,
    LDKAssetPath *out_path, u64 *out_size, bool text)
{
  LDKAssetPath asset_path;
  LDKAssetSourceFile file;
  u64 size;
  size_t allocation_size;
  void *data;

  if (!manager || !manager->source || !out_path || !out_size ||
      !ldk_asset_path_set(&asset_path, path) ||
      !ldk_asset_source_find(manager->source, asset_path.buf, &file))
  {
    return NULL;
  }

  size = ldk_asset_source_file_size(&file);
  if (size > (u64)SIZE_MAX - (text ? 1u : 0u))
  {
    return NULL;
  }

  allocation_size = (size_t)size + (text ? 1u : 0u);
  data = malloc(allocation_size ? allocation_size : 1u);
  if (!data || !ldk_asset_source_file_read(&file, data, size))
  {
    free(data);
    return NULL;
  }

  if (text)
  {
    ((char *)data)[size] = 0;
  }

  *out_path = asset_path;
  *out_size = size;
  return data;
}

static LDKAssetHandle s_asset_handle_from_x(XHandle h)
{
  LDKAssetHandle out = { h };
  return out;
}

static LDKAssetTextFile s_asset_text_file_from_x(XHandle h)
{
  LDKAssetTextFile out = { h };
  return out;
}

static void s_asset_info_destroy(LDKAssetInfo* info)
{
  if (!info)
  {
    return;
  }

  if (info->type == LDK_ASSET_TYPE_TEXT_FILE)
  {
    LDKAssetTextFileData* data = (LDKAssetTextFileData*)info->data;

    if (data)
    {
      if (data->text)
      {
        free(data->text);
      }

      free(data);
    }
  }
  else if (info->type == LDK_ASSET_TYPE_KEYFRAME_ANIMATION)
  {
    LDKAssetKeyframeAnimationData *data = info->data;
    if (data)
    {
      ldk_keyframe_animation_clear(&data->clip);
      free(data);
    }
  }
  else if (info->type == LDK_ASSET_TYPE_TEXTURE_ATLAS)
  {
    LDKAssetTextureAtlasData *data = info->data;
    if (data)
    {
      ldk_texture_atlas_clear(&data->atlas);
      free(data);
    }
  }
  else if (info->type == LDK_ASSET_TYPE_PREFAB)
  {
    LDKAssetPrefabData *data = info->data;
    if (data)
    {
      free(data->source);
      free(data);
    }
  }
  else if (info->type == LDK_ASSET_TYPE_FONT)
  {
    LDKAssetFontData* data = (LDKAssetFontData*)info->data;

    if (data)
    {
      if (data->face)
      {
        ldk_ttf_face_destroy(data->face);
      }

      free(data);
    }
  }
  else if (info->type == LDK_ASSET_TYPE_IMAGE)
  {
    LDKAssetImageData* data = (LDKAssetImageData*)info->data;

    if (data)
    {
      if (data->image)
      {
        ldk_image_destroy(data->image);
      }

      free(data);
    }
  }
  else if (info->type == LDK_ASSET_TYPE_MESH)
  {
    LDKAssetMeshData* data = (LDKAssetMeshData*)info->data;

    if (data)
    {
      free(data->mesh.vertices);
      free(data->mesh.indices);



      free(data);
    }
  }
  else if (info->type == LDK_ASSET_TYPE_AUDIO)
  {
    LDKAssetAudioData* data = (LDKAssetAudioData*)info->data;

    if (data)
    {
      free(data->encoded_data);
      free(data);
    }
  }

  else if (info->type == LDK_ASSET_TYPE_MATERIAL ||
           info->type == LDK_ASSET_TYPE_SKYBOX)
  {
    free(info->data); /* Image references are owned by the manager. */
  }

  memset(info, 0, sizeof(*info));
}

static void s_asset_ctor(void* user, void* item)
{
  (void)user;

  memset(item, 0, sizeof(LDKAssetInfo));
}

static void s_asset_dtor(void* user, void* item)
{
  (void)user;

  s_asset_info_destroy((LDKAssetInfo*)item);
}

bool ldk_asset_manager_initialize(LDKAssetManager* manager, LDKAssetSource* source, u32 page_capacity, u32 initial_pages)
{
  if (!manager || !source)
  {
    return false;
  }

  memset(manager, 0, sizeof(*manager));
  manager->source = source;

  XHPoolConfig config = {0};
  config.page_capacity = page_capacity ? page_capacity : 1024;
  config.initial_pages = initial_pages ? initial_pages : 1;

  return x_hpool_init(
      &manager->pool,
      sizeof(LDKAssetInfo),
      config,
      s_asset_ctor,
      s_asset_dtor,
      NULL) != 0;
}

void ldk_asset_manager_terminate(LDKAssetManager* manager)
{
  if (!manager)
  {
    return;
  }

  x_hpool_term(&manager->pool);
  memset(manager, 0, sizeof(*manager));
}

static bool s_asset_is_referenced_audio(const LDKAssetInfo *info)
{
  const LDKAssetAudioData *audio;

  if (!info || info->type != LDK_ASSET_TYPE_AUDIO)
  {
    return false;
  }

  audio = (const LDKAssetAudioData *)info->data;
  return audio && audio->ref_count > 0;
}

void ldk_asset_manager_clear(LDKAssetManager* manager)
{
  XHPoolIter it;
  XHandle handle;
  LDKAssetInfo *info;
  XHandle *to_release;
  u32 release_count = 0;
  u32 capacity;

  if (!manager)
  {
    return;
  }

  capacity = x_hpool_alive_count(&manager->pool);
  if (capacity == 0)
  {
    return;
  }

  to_release = (XHandle *)malloc(sizeof(*to_release) * capacity);
  if (!to_release)
  {
    return;
  }

  for (info = (LDKAssetInfo *)x_hpool_iter_begin(
           &manager->pool, &it, &handle);
       info;
       info = (LDKAssetInfo *)x_hpool_iter_next(
           &manager->pool, &it, &handle))
  {
    if (!s_asset_is_referenced_audio(info))
    {
      to_release[release_count++] = handle;
    }
  }

  for (u32 i = 0; i < release_count; ++i)
  {
    x_hpool_free(&manager->pool, to_release[i]);
  }

  free(to_release);
}

LDKAssetHandle ldk_asset_handle_null(void)
{
  return s_asset_handle_from_x(x_handle_null());
}

bool ldk_asset_handle_is_alive(LDKAssetManager* manager, LDKAssetHandle asset)
{
  if (!manager)
  {
    return false;
  }

  return x_hpool_is_alive(&manager->pool, asset.h) != 0;
}

LDKAssetInfo* ldk_asset_get_info(LDKAssetManager* manager, LDKAssetHandle asset)
{
  if (!manager)
  {
    return NULL;
  }

  return (LDKAssetInfo*)x_hpool_get(&manager->pool, asset.h);
}

const LDKAssetInfo* ldk_asset_get_info_const(LDKAssetManager* manager, LDKAssetHandle asset)
{
  return ldk_asset_get_info(manager, asset);
}

LDKAssetType ldk_asset_get_type(LDKAssetManager* manager, LDKAssetHandle asset)
{
  LDKAssetInfo* info = ldk_asset_get_info(manager, asset);

  if (!info)
  {
    return LDK_ASSET_TYPE_NULL;
  }

  return info->type;
}

u32 ldk_asset_alive_count(LDKAssetManager* manager)
{
  if (!manager)
  {
    return 0;
  }

  return x_hpool_alive_count(&manager->pool);
}

void ldk_asset_foreach(LDKAssetManager* manager, LDKAssetIterFn fn, void* user)
{
  if (!manager)
  {
    return;
  }

  if (!fn)
  {
    return;
  }

  XHPoolIter it = {0};
  XHandle h = x_handle_null();

  for (
      LDKAssetInfo* info = (LDKAssetInfo*)x_hpool_iter_begin(&manager->pool, &it, &h);
      info;
      info = (LDKAssetInfo*)x_hpool_iter_next(&manager->pool, &it, &h))
  {
    if (!fn(s_asset_handle_from_x(h), info, user))
    {
      break;
    }
  }
}

// ---------------------------------------------------------------------------
// Text file asset
// ---------------------------------------------------------------------------

LDKAssetTextFile ldk_asset_text_file_null(void)
{
  return s_asset_text_file_from_x(x_handle_null());
}

bool ldk_asset_manager_text_file_is_alive(LDKAssetManager* manager, LDKAssetTextFile asset)
{
  LDKAssetHandle generic = { asset.h };

  if (!ldk_asset_handle_is_alive(manager, generic))
  {
    return false;
  }

  return ldk_asset_get_type(manager, generic) == LDK_ASSET_TYPE_TEXT_FILE;
}

LDKAssetTextFile ldk_asset_manager_text_file_create(LDKAssetManager* manager, const char* text, u64 byte_count)
{
  LDKAssetTextFile result = ldk_asset_text_file_null();

  if (!manager)
  {
    return result;
  }

  if (!text && byte_count > 0)
  {
    return result;
  }

  char* copy = (char*)malloc((size_t)byte_count + 1);

  if (!copy)
  {
    return result;
  }

  if (byte_count > 0)
  {
    memcpy(copy, text, (size_t)byte_count);
  }

  copy[byte_count] = 0;

  LDKAssetTextFileData* data = (LDKAssetTextFileData*)malloc(sizeof(LDKAssetTextFileData));

  if (!data)
  {
    free(copy);
    return result;
  }

  data->text = copy;
  data->byte_count = byte_count;

  XHandle h = x_hpool_alloc(&manager->pool);

  if (x_handle_is_null(h))
  {
    free(copy);
    free(data);
    return result;
  }

  LDKAssetInfo* info = (LDKAssetInfo*)x_hpool_get(&manager->pool, h);

  if (!info)
  {
    free(copy);
    free(data);
    x_hpool_free(&manager->pool, h);
    return result;
  }

  info->type = LDK_ASSET_TYPE_TEXT_FILE;
  info->data = data;
  info->asset_path.buf[0] = 0;
  info->asset_path.length = 0;
  info->load_timestamp = (u64)time(NULL);

  return s_asset_text_file_from_x(h);
}

LDKAssetTextFile ldk_asset_manager_text_file_load(LDKAssetManager* manager, const char* path)
{
  LDKAssetTextFile result = ldk_asset_text_file_null();
  LDKAssetPath asset_path;
  u64 text_file_size = 0;
  char* text_file_data = s_asset_source_read(
      manager, path, &asset_path, &text_file_size, true);

  if (!text_file_data)
  {
    return result;
  }

  result = ldk_asset_manager_text_file_create(
      manager, text_file_data, text_file_size);
  free(text_file_data);

  LDKAssetInfo* info = ldk_asset_get_info(manager, s_asset_handle_from_x(result.h));
  if (info)
  {
    info->asset_path = asset_path;
    info->source_revision = manager->source->revision;
#ifdef LDK_DEBUG
    info->load_timestamp = (u64)time(NULL);
#endif
  }

  return result;
}

void ldk_asset_manager_text_file_unload(LDKAssetManager* manager, LDKAssetTextFile asset)
{
  if (!manager)
  {
    return;
  }

  if (!ldk_asset_manager_text_file_is_alive(manager, asset))
  {
    return;
  }

  x_hpool_free(&manager->pool, asset.h);
}

LDKAssetTextFileData* ldk_asset_manager_text_file_get(LDKAssetManager* manager, LDKAssetTextFile asset)
{
  LDKAssetHandle generic = { asset.h };
  LDKAssetInfo* info = ldk_asset_get_info(manager, generic);

  if (!info)
  {
    return NULL;
  }

  if (info->type != LDK_ASSET_TYPE_TEXT_FILE)
  {
    return NULL;
  }

  return (LDKAssetTextFileData*)info->data;
}

const LDKAssetTextFileData* ldk_asset_manager_text_file_get_const(LDKAssetManager* manager, LDKAssetTextFile asset)
{
  return ldk_asset_manager_text_file_get(manager, asset);
}


// ---------------------------------------------------------------------------
// Keyframe animation (.anim)
// ---------------------------------------------------------------------------

LDKAssetKeyframeAnimation ldk_asset_keyframe_animation_null(void)
{
  LDKAssetKeyframeAnimation result = {x_handle_null()};
  return result;
}

bool ldk_asset_manager_keyframe_animation_is_alive(
    LDKAssetManager *manager, LDKAssetKeyframeAnimation asset)
{
  LDKAssetHandle generic = {asset.h};
  return ldk_asset_handle_is_alive(manager, generic) &&
      ldk_asset_get_type(manager, generic) == LDK_ASSET_TYPE_KEYFRAME_ANIMATION;
}

const LDKAssetKeyframeAnimationData *ldk_asset_manager_keyframe_animation_get_const(
    LDKAssetManager *manager, LDKAssetKeyframeAnimation asset)
{
  LDKAssetHandle generic = {asset.h};
  const LDKAssetInfo *info = ldk_asset_get_info_const(manager, generic);
  return info && info->type == LDK_ASSET_TYPE_KEYFRAME_ANIMATION
      ? (const LDKAssetKeyframeAnimationData *)info->data : NULL;
}

LDKAssetKeyframeAnimation ldk_asset_manager_keyframe_animation_create(
    LDKAssetManager *manager, const LDKKeyframeAnimation *clip)
{
  LDKAssetKeyframeAnimation result = ldk_asset_keyframe_animation_null();
  if (!manager || !ldk_keyframe_animation_validate(clip))
  {
    return result;
  }
  LDKAssetKeyframeAnimationData *data = calloc(1, sizeof(*data));
  if (!data)
  {
    return result;
  }
  ldk_keyframe_animation_init(&data->clip);
  if (!ldk_keyframe_animation_copy(&data->clip, clip))
  {
    ldk_keyframe_animation_clear(&data->clip);
    free(data);
    return result;
  }
  XHandle handle = x_hpool_alloc(&manager->pool);
  if (x_handle_is_null(handle))
  {
    ldk_keyframe_animation_clear(&data->clip);
    free(data);
    return result;
  }
  LDKAssetInfo *info = x_hpool_get(&manager->pool, handle);
  if (!info)
  {
    x_hpool_free(&manager->pool, handle);
    ldk_keyframe_animation_clear(&data->clip);
    free(data);
    return result;
  }
  info->type = LDK_ASSET_TYPE_KEYFRAME_ANIMATION;
  info->data = data;
  result.h = handle;
  return result;
}

void ldk_asset_manager_keyframe_animation_unload(
    LDKAssetManager *manager, LDKAssetKeyframeAnimation asset)
{
  if (ldk_asset_manager_keyframe_animation_is_alive(manager, asset))
  {
    x_hpool_free(&manager->pool, asset.h);
  }
}

typedef struct LDKSharedKeyframeLookup
{
  LDKAssetPath path;
  u64 revision;
  LDKAssetKeyframeAnimation result;
} LDKSharedKeyframeLookup;

static bool s_shared_keyframe_find(
    LDKAssetHandle handle, LDKAssetInfo *info, void *user)
{
  LDKSharedKeyframeLookup *lookup = user;
  if (info->type == LDK_ASSET_TYPE_KEYFRAME_ANIMATION &&
      info->source_revision == lookup->revision &&
      strcmp(info->asset_path.buf, lookup->path.buf) == 0)
  {
    lookup->result.h = handle.h;
    return false;
  }
  return true;
}

static bool s_keyframe_asset_path_valid(const char *path)
{
  if (ldk_asset_reference_is_guid(path)) return true;
  const char *extension = path ? strrchr(path, '.') : NULL;
  static const char suffix[] = ".anim";
  if (!extension || strlen(extension) != sizeof(suffix) - 1u)
  {
    return false;
  }
  for (size_t i = 0; i < sizeof(suffix) - 1u; ++i)
  {
    if (tolower((unsigned char)extension[i]) != suffix[i])
    {
      return false;
    }
  }
  return true;
}

LDKAssetKeyframeAnimation ldk_asset_manager_keyframe_animation_load_shared(
    LDKAssetManager *manager, const char *path)
{
  LDKSharedKeyframeLookup lookup = {0};
  LDKAssetKeyframeAnimationData *data = NULL;
  LDKAssetInfo *info;
  char *source;
  u64 source_size;
  XHandle handle;

  lookup.result = ldk_asset_keyframe_animation_null();
  if (!manager || !manager->source ||
      !s_keyframe_asset_path_valid(path) ||
      !ldk_asset_path_set(&lookup.path, path))
  {
    return lookup.result;
  }
  lookup.revision = manager->source->revision;
  ldk_asset_foreach(manager, s_shared_keyframe_find, &lookup);
  if (!x_handle_is_null(lookup.result.h))
  {
    return lookup.result;
  }

  source = s_asset_source_read(manager, path, &lookup.path, &source_size, true);
  if (!source)
  {
    return lookup.result;
  }
  data = calloc(1, sizeof(*data));
  if (!data)
  {
    free(source);
    return lookup.result;
  }
  ldk_keyframe_animation_init(&data->clip);
  bool loaded = ldk_keyframe_animation_from_tml(&data->clip, source);
  free(source);
  if (!loaded)
  {
    ldk_keyframe_animation_clear(&data->clip);
    free(data);
    return lookup.result;
  }
  handle = x_hpool_alloc(&manager->pool);
  if (x_handle_is_null(handle))
  {
    ldk_keyframe_animation_clear(&data->clip);
    free(data);
    return lookup.result;
  }
  info = x_hpool_get(&manager->pool, handle);
  if (!info)
  {
    x_hpool_free(&manager->pool, handle);
    ldk_keyframe_animation_clear(&data->clip);
    free(data);
    return lookup.result;
  }
  info->type = LDK_ASSET_TYPE_KEYFRAME_ANIMATION;
  info->data = data;
  info->asset_path = lookup.path;
  info->source_revision = lookup.revision;
#ifdef LDK_DEBUG
  info->load_timestamp = (u64)time(NULL);
#endif
  lookup.result.h = handle;
  return lookup.result;
}

bool ldk_asset_manager_keyframe_animation_reload(
    LDKAssetManager *manager, const char *path)
{
  LDKSharedKeyframeLookup lookup = {0};
  LDKAssetKeyframeAnimationData *data;
  LDKKeyframeAnimation parsed;
  char *source;
  u64 size;
  bool ok;

  if (!manager || !manager->source || !s_keyframe_asset_path_valid(path) ||
      !ldk_asset_path_set(&lookup.path, path))
  {
    return false;
  }
  lookup.revision = manager->source->revision;
  lookup.result = ldk_asset_keyframe_animation_null();
  ldk_asset_foreach(manager, s_shared_keyframe_find, &lookup);
  /* Nothing to reload if no instance currently owns this asset. */
  if (x_handle_is_null(lookup.result.h))
  {
    return true;
  }
  source = s_asset_source_read(manager, path, &lookup.path, &size, true);
  if (!source)
  {
    return false;
  }
  ldk_keyframe_animation_init(&parsed);
  ok = ldk_keyframe_animation_from_tml(&parsed, source);
  free(source);
  if (!ok)
  {
    ldk_keyframe_animation_clear(&parsed);
    return false;
  }
  LDKAssetHandle generic = {lookup.result.h};
  LDKAssetInfo *info = ldk_asset_get_info(manager, generic);
  data = info ? (LDKAssetKeyframeAnimationData *)info->data : NULL;
  if (!data)
  {
    ldk_keyframe_animation_clear(&parsed);
    return false;
  }
  ldk_keyframe_animation_clear(&data->clip);
  data->clip = parsed;
  return true;
}

// ---------------------------------------------------------------------------
// Prefab (.prefab)
// ---------------------------------------------------------------------------

LDKAssetPrefab ldk_asset_prefab_null(void)
{
  LDKAssetPrefab result = {x_handle_null()};
  return result;
}

bool ldk_asset_manager_prefab_is_alive(
    LDKAssetManager *manager, LDKAssetPrefab asset)
{
  LDKAssetHandle generic = {asset.h};
  return ldk_asset_handle_is_alive(manager, generic) &&
      ldk_asset_get_type(manager, generic) == LDK_ASSET_TYPE_PREFAB;
}

const LDKAssetPrefabData *ldk_asset_manager_prefab_get_const(
    LDKAssetManager *manager, LDKAssetPrefab asset)
{
  LDKAssetHandle generic = {asset.h};
  const LDKAssetInfo *info = ldk_asset_get_info_const(manager, generic);
  return info && info->type == LDK_ASSET_TYPE_PREFAB
      ? (const LDKAssetPrefabData *)info->data : NULL;
}

typedef struct LDKSharedPrefabLookup
{
  LDKAssetPath path;
  const LDKAssetSource *source;
  u64 revision;
  LDKAssetPrefab result;
} LDKSharedPrefabLookup;

static bool s_shared_prefab_find(
    LDKAssetHandle handle, LDKAssetInfo *info, void *user)
{
  LDKSharedPrefabLookup *lookup = user;
  LDKAssetPath resolved = {0}, requested = {0};
  if (info->type == LDK_ASSET_TYPE_PREFAB &&
      info->source_revision == lookup->revision &&
      ldk_asset_source_reference_resolve(lookup->source,
          info->asset_path.buf, &resolved) &&
      ldk_asset_source_reference_resolve(lookup->source,
          lookup->path.buf, &requested) &&
      strcmp(resolved.buf, requested.buf) == 0)
  {
    lookup->result.h = handle.h;
    return false;
  }
  return true;
}

static bool s_prefab_asset_path_valid(const char *path)
{
  if (ldk_asset_reference_is_guid(path)) return true;
  const char *extension = path ? strrchr(path, '.') : NULL;
  static const char suffix[] = ".prefab";
  if (!extension || strlen(extension) != sizeof(suffix) - 1u)
  {
    return false;
  }
  for (size_t i = 0; i < sizeof(suffix) - 1u; ++i)
  {
    if (tolower((unsigned char)extension[i]) != suffix[i])
    {
      return false;
    }
  }
  return true;
}

/* Promote legacy prefabs to persistent identities in an editable project.
 * Standalone runtime loads never create or write registry entries. */
static void s_prefab_registry_identity(LDKAssetSource *source,
    LDKAssetPath *path)
{
  if (ldk_asset_reference_is_guid(path->buf)) return;
  if (source->registry_manifest_path.length)
  {
    char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
    if (ldk_asset_source_reference_ensure(source, path->buf, reference))
    {
      (void)ldk_asset_path_set(path, reference);
      return;
    }
    ldk_log_warning("[Asset Registry] Could not persist prefab '%s'; "
        "retaining its direct path.\n", path->buf);
    return;
  }
  for (u32 i = 0; i < ldk_asset_source_registry_count(source); ++i)
  {
    LDKAssetRegistryEntry entry;
    if (ldk_asset_source_registry_at(source, i, &entry) &&
        strcmp(entry.path.buf, path->buf) == 0)
    {
      char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
      snprintf(reference, sizeof(reference), "guid:%s", entry.guid);
      (void)ldk_asset_path_set(path, reference);
      return;
    }
  }
}

static bool s_prefab_source_valid(const char *source, const char *path)
{
  TMLParseResult parse;
  const TMLNode *prefab;
  const TMLNode *entities;
  const TMLEntry *version_entry;
  const TMLEntry *root_entry;
  i64 version;
  i64 root;
  bool valid;
  bool root_found = false;

  if (!source)
  {
    return false;
  }
  parse = tml_parse(source);
  if (!parse.ok)
  {
    ldk_log_error("[Prefab] TML parse error in '%s' at %u:%u: %s\n",
        path, parse.line, parse.column, parse.error);
    return false;
  }
  prefab = tml_path_find_node(parse.document, "prefab");
  entities = prefab
      ? tml_node_find_child(parse.document, prefab, "entities") : NULL;
  version_entry = prefab
      ? tml_node_find_entry(parse.document, prefab, "version") : NULL;
  root_entry = prefab
      ? tml_node_find_entry(parse.document, prefab, "root") : NULL;
  valid = entities && version_entry && root_entry &&
      tml_entry_get_i64(version_entry, &version) && version == 1 &&
      tml_entry_get_i64(root_entry, &root) && root >= 0;
  for (u32 i = 0; valid && i < entities->child_count; ++i)
  {
    const TMLNode *entity =
        tml_node_child_at(parse.document, entities, i);
    const TMLEntry *id_entry = entity
        ? tml_node_find_entry(parse.document, entity, "entity") : NULL;
    i64 id;
    valid = id_entry && tml_entry_get_i64(id_entry, &id) && id >= 0;
    root_found = root_found || (valid && id == root);
    for (u32 previous = 0; valid && previous < i; ++previous)
    {
      const TMLNode *other =
          tml_node_child_at(parse.document, entities, previous);
      const TMLEntry *other_entry = other
          ? tml_node_find_entry(parse.document, other, "entity") : NULL;
      i64 other_id;
      valid = other_entry && tml_entry_get_i64(other_entry, &other_id) &&
          other_id != id;
    }
  }
  valid = valid && root_found;
  if (!valid)
  {
    ldk_log_error("[Prefab] Invalid structure in '%s': expected version 1, "
        "a root entity and unique non-negative entity IDs.\n", path);
  }
  tml_document_free(parse.document);
  return valid;
}

LDKAssetPrefab ldk_asset_manager_prefab_load_shared(
    LDKAssetManager *manager, const char *path)
{
  LDKSharedPrefabLookup lookup = {0};
  LDKAssetPrefabData *data;
  LDKAssetInfo *info;
  u64 source_size;
  XHandle handle;

  lookup.result = ldk_asset_prefab_null();
  if (!manager || !manager->source || !s_prefab_asset_path_valid(path) ||
      !ldk_asset_path_set(&lookup.path, path))
  {
    ldk_log_error("[Prefab] Invalid load context or reference '%s'.\n",
        path ? path : "<null>");
    return lookup.result;
  }
  LDKAssetSourceFile file = {0};
  if (!ldk_asset_source_find(manager->source, path, &file))
  {
    LDKAssetPath resolved = {0};
    bool known = ldk_asset_source_reference_resolve(
        manager->source, path, &resolved);
    ldk_log_error("[Prefab] Asset not found: '%s' (resolved: '%s', "
        "runtree: '%s').\n", path, known ? resolved.buf : "<unresolved>",
        manager->source->runtree_path.buf);
    return lookup.result;
  }
  lookup.source = manager->source;
  lookup.revision = manager->source->revision;
  ldk_asset_foreach(manager, s_shared_prefab_find, &lookup);
  if (!x_handle_is_null(lookup.result.h))
  {
    LDKAssetHandle handle = {lookup.result.h};
    LDKAssetInfo *cached = ldk_asset_get_info(manager, handle);
    if (cached) s_prefab_registry_identity(manager->source, &cached->asset_path);
    return lookup.result;
  }

  data = calloc(1, sizeof(*data));
  if (!data)
  {
    ldk_log_error("[Prefab] Failed to allocate data for '%s'.\n", path);
    return lookup.result;
  }
  data->source = s_asset_source_read(
      manager, path, &lookup.path, &source_size, true);
  if (!data->source)
  {
    const XFSPath *physical_path = file.origin == LDK_ASSET_SOURCE_ORIGIN_PACKAGE
        ? ldk_asset_source_package_path_get(manager->source,
              file.location.package.package)
        : &file.location.filesystem_path;
    ldk_log_error("[Prefab] Failed to read '%s' (%llu bytes) from %s '%s'.\n",
        path, (unsigned long long)file.size,
        file.origin == LDK_ASSET_SOURCE_ORIGIN_PACKAGE ? "box" : "filesystem",
        physical_path ? physical_path->buf : "<unknown>");
  }
  if (!data->source || !s_prefab_source_valid(data->source, path))
  {
    free(data->source);
    free(data);
    return lookup.result;
  }

  handle = x_hpool_alloc(&manager->pool);
  info = x_handle_is_null(handle) ? NULL : x_hpool_get(&manager->pool, handle);
  if (!info)
  {
    ldk_log_error("[Prefab] Failed to allocate asset handle for '%s'.\n", path);
    if (!x_handle_is_null(handle))
    {
      x_hpool_free(&manager->pool, handle);
    }
    free(data->source);
    free(data);
    return lookup.result;
  }
  info->type = LDK_ASSET_TYPE_PREFAB;
  info->data = data;
  s_prefab_registry_identity(manager->source, &lookup.path);
  info->asset_path = lookup.path;
  info->source_revision = lookup.revision;
#ifdef LDK_DEBUG
  info->load_timestamp = (u64)time(NULL);
#endif
  lookup.result.h = handle;
  return lookup.result;
}

bool ldk_asset_manager_prefab_reload(
    LDKAssetManager *manager, const char *path)
{
  LDKSharedPrefabLookup lookup = {0};
  LDKAssetInfo *info;
  LDKAssetPrefabData *data;
  char *source;
  u64 source_size;

  if (!manager || !manager->source || !s_prefab_asset_path_valid(path) ||
      !ldk_asset_path_set(&lookup.path, path))
  {
    return false;
  }

  LDKAssetSourceFile file = {0};
  if (!ldk_asset_source_find(manager->source, path, &file)) return false;
  lookup.source = manager->source;
  lookup.revision = manager->source->revision;
  lookup.result = ldk_asset_prefab_null();
  ldk_asset_foreach(manager, s_shared_prefab_find, &lookup);
  if (x_handle_is_null(lookup.result.h))
  {
    /* The next load_shared() will read the file from disk. */
    return true;
  }

  source = s_asset_source_read(
      manager, path, &lookup.path, &source_size, true);
  if (!source)
  {
    return false;
  }
  if (!s_prefab_source_valid(source, path))
  {
    free(source);
    return false;
  }

  LDKAssetHandle handle = {lookup.result.h};
  info = ldk_asset_get_info(manager, handle);
  data = info && info->type == LDK_ASSET_TYPE_PREFAB
      ? (LDKAssetPrefabData *)info->data : NULL;
  if (!data)
  {
    free(source);
    return false;
  }

  /* Keep the handle stable: scene instance origins reference this asset. */
  s_prefab_registry_identity(manager->source, &info->asset_path);
  free(data->source);
  data->source = source;
  return true;
}

// ---------------------------------------------------------------------------
// Image asset
// ---------------------------------------------------------------------------

static LDKAssetImage s_ldk_asset_image_from_handle(XHandle h)
{
  LDKAssetImage out = { h };
  return out;
}

LDKAssetImage ldk_asset_image_null(void)
{
  LDKAssetImage out = { x_handle_null() };
  return out;
}

bool ldk_asset_manager_image_is_alive(LDKAssetManager* manager, LDKAssetImage asset)
{
  LDKAssetHandle generic = { asset.h };

  if (!ldk_asset_handle_is_alive(manager, generic))
  {
    return false;
  }

  return ldk_asset_get_type(manager, generic) == LDK_ASSET_TYPE_IMAGE;
}

LDKAssetImage ldk_asset_manager_image_create_format(LDKAssetManager* manager,
    u32 width, u32 height, LDKImageFormat format, const void* pixels)
{
  LDKAssetImage result = ldk_asset_image_null();

  if (!manager || !pixels)
  {
    return result;
  }

  LDKImage* image = ldk_image_create_format(width, height, format, pixels);
  if (!image)
  {
    return result;
  }

  LDKAssetImageData* image_data = malloc(sizeof(LDKAssetImageData));
  if (!image_data)
  {
    ldk_image_destroy(image);
    return result;
  }

  image_data->image = image;
  image_data->is_missing = false;

  XHandle h = x_hpool_alloc(&manager->pool);
  if (x_handle_is_null(h))
  {
    ldk_image_destroy(image);
    free(image_data);
    return result;
  }

  LDKAssetInfo* info = x_hpool_get(&manager->pool, h);
  if (!info)
  {
    x_hpool_free(&manager->pool, h);
    ldk_image_destroy(image);
    free(image_data);
    return result;
  }

  info->type = LDK_ASSET_TYPE_IMAGE;
  info->data = image_data;

#ifdef LDK_DEBUG
  info->asset_path.buf[0] = 0;
  info->asset_path.length = 0;
  info->load_timestamp = (u64)time(NULL);
#endif

  return s_ldk_asset_image_from_handle(h);
}

LDKAssetImage ldk_asset_manager_image_create(
    LDKAssetManager* manager, u32 width, u32 height, const void* pixels)
{
  return ldk_asset_manager_image_create_format(manager, width, height,
      LDK_IMAGE_FORMAT_RGBA8_UNORM, pixels);
}

LDKAssetImage ldk_asset_manager_image_load(LDKAssetManager* manager, const char* path)
{
  LDKAssetImage result = ldk_asset_image_null();
  LDKAssetPath asset_path;
  u64 image_file_size = 0;
  void* image_file_data = s_asset_source_read(
      manager, path, &asset_path, &image_file_size, false);

  if (!image_file_data || image_file_size > UINT32_MAX)
  {
    free(image_file_data);
    return result;
  }

  LDKImage* image = ldk_image_create_from_memory(
      image_file_data, (u32)image_file_size);
  free(image_file_data);

  if (!image)
  {
    return result;
  }

  LDKAssetImageData* image_data = malloc(sizeof(LDKAssetImageData));

  if (!image_data)
  {
    ldk_image_destroy(image);
    return result;
  }

  image_data->image = image;
  image_data->is_missing = false;

  XHandle h = x_hpool_alloc(&manager->pool);

  if (x_handle_is_null(h))
  {
    ldk_image_destroy(image);
    free(image_data);
    return result;
  }

  LDKAssetInfo* info = x_hpool_get(&manager->pool, h);

  if (!info)
  {
    x_hpool_free(&manager->pool, h);
    ldk_image_destroy(image);
    free(image_data);
    return result;
  }

  info->type = LDK_ASSET_TYPE_IMAGE;
  info->data = image_data;
  info->asset_path = asset_path;
  info->source_revision = manager->source->revision;
#ifdef LDK_DEBUG
  info->load_timestamp = (u64)time(NULL);
#endif

  return s_ldk_asset_image_from_handle(h);
}

typedef struct LDKSharedImageLookup
{
  LDKAssetPath path;
  u64 source_revision;
  LDKAssetImage image;
} LDKSharedImageLookup;

static bool s_shared_image_find(
    LDKAssetHandle asset, LDKAssetInfo *info, void *user)
{
  LDKSharedImageLookup *lookup = user;
  if (info->type == LDK_ASSET_TYPE_IMAGE &&
      info->source_revision == lookup->source_revision &&
      strcmp(info->asset_path.buf, lookup->path.buf) == 0)
  {
    lookup->image.h = asset.h;
    return false;
  }
  return true;
}

static bool s_missing_image_find(
    LDKAssetHandle asset, LDKAssetInfo *info, void *user)
{
  LDKSharedImageLookup *lookup = user;
  if (info->type == LDK_ASSET_TYPE_IMAGE &&
      info->source_revision == lookup->source_revision &&
      strcmp(info->asset_path.buf, lookup->path.buf) == 0)
  {
    LDKAssetImage image = {asset.h};
    const LDKAssetImageData *data =
        (const LDKAssetImageData *)info->data;
    if (data && data->is_missing)
    {
      lookup->image = image;
      return false;
    }
  }
  return true;
}

LDKAssetImage ldk_asset_manager_image_load_shared(
    LDKAssetManager *manager, const char *path)
{
  LDKSharedImageLookup lookup = {0};
  lookup.image = ldk_asset_image_null();
  if (!manager || !manager->source ||
      !ldk_asset_path_set(&lookup.path, path))
  {
    return lookup.image;
  }
  lookup.source_revision = manager->source->revision;
  ldk_asset_foreach(manager, s_shared_image_find, &lookup);
  if (x_handle_is_null(lookup.image.h))
  {
    lookup.image = ldk_asset_manager_image_load(manager, lookup.path.buf);
  }
  return lookup.image;
}

LDKAssetImage ldk_asset_manager_image_missing(
    LDKAssetManager *manager, const char *path)
{
  LDKSharedImageLookup lookup = {0};
  lookup.image = ldk_asset_image_null();
  if (!manager || !manager->source)
    return lookup.image;
  if (path)
  {
    if (!ldk_asset_path_set(&lookup.path, path))
      return lookup.image;
    lookup.source_revision = manager->source->revision;
  }
  ldk_asset_foreach(manager, s_missing_image_find, &lookup);
  if (!x_handle_is_null(lookup.image.h))
    return lookup.image;

  u8 pixels[8 * 8 * 4];
  for (u32 y = 0; y < 8; ++y)
  {
    for (u32 x = 0; x < 8; ++x)
    {
      u32 offset = (y * 8 + x) * 4;
      u8 bright = ((x / 2) ^ (y / 2)) & 1 ? 255 : 0;
      pixels[offset] = bright;
      pixels[offset + 1] = 0;
      pixels[offset + 2] = bright;
      pixels[offset + 3] = 255;
    }
  }
  lookup.image = ldk_asset_manager_image_create(manager, 8, 8, pixels);
  if (!x_handle_is_null(lookup.image.h))
  {
    LDKAssetHandle generic = {lookup.image.h};
    LDKAssetInfo *info = ldk_asset_get_info(manager, generic);
    info->asset_path = lookup.path;
    info->source_revision = lookup.source_revision;
    ldk_asset_manager_image_get(manager, lookup.image)->is_missing = true;
  }
  return lookup.image;
}

void ldk_asset_manager_image_unload(LDKAssetManager* manager, LDKAssetImage asset)
{
  if (!manager)
  {
    return;
  }

  if (!ldk_asset_manager_image_is_alive(manager, asset))
  {
    return;
  }

  x_hpool_free(&manager->pool, asset.h);
}

LDKAssetImageData* ldk_asset_manager_image_get(LDKAssetManager* manager, LDKAssetImage asset)
{
  LDKAssetHandle generic = { asset.h };
  LDKAssetInfo* info = ldk_asset_get_info(manager, generic);

  if (!info || info->type != LDK_ASSET_TYPE_IMAGE)
  {
    return NULL;
  }

  return (LDKAssetImageData*)info->data;
}

const LDKAssetImageData* ldk_asset_manager_image_get_const(LDKAssetManager* manager, LDKAssetImage asset)
{
  return ldk_asset_manager_image_get(manager, asset);
}


// ---------------------------------------------------------------------------
// Font asset
// ---------------------------------------------------------------------------

static LDKAssetFont s_asset_font_from_handle(XHandle h)
{
  LDKAssetFont out = { h };
  return out;
}

LDKAssetFont ldk_asset_font_null(void)
{
  LDKAssetFont out = { x_handle_null() };
  return out;
}

bool ldk_asset_manager_font_is_alive(LDKAssetManager* manager, LDKAssetFont asset)
{
  LDKAssetHandle generic = { asset.h };

  if (!ldk_asset_handle_is_alive(manager, generic))
  {
    return false;
  }

  return ldk_asset_get_type(manager, generic) == LDK_ASSET_TYPE_FONT;
}

LDKAssetFont ldk_asset_manager_font_create(LDKAssetManager* manager, const void* data, u32 data_size)
{
  LDKAssetFont result = ldk_asset_font_null();

  if (!manager || !data || data_size == 0)
  {
    return result;
  }

  LDKFontFace* face = ldk_ttf_face_create(data, data_size);

  if (!face)
  {
    return result;
  }

  LDKAssetFontData* font_data = (LDKAssetFontData*)malloc(sizeof(LDKAssetFontData));

  if (!font_data)
  {
    ldk_ttf_face_destroy(face);
    return result;
  }

  font_data->face = face;

  XHandle h = x_hpool_alloc(&manager->pool);

  if (x_handle_is_null(h))
  {
    ldk_ttf_face_destroy(face);
    free(font_data);
    return result;
  }

  LDKAssetInfo* info = (LDKAssetInfo*)x_hpool_get(&manager->pool, h);

  if (!info)
  {
    x_hpool_free(&manager->pool, h);
    ldk_ttf_face_destroy(face);
    free(font_data);
    return result;
  }

  info->type = LDK_ASSET_TYPE_FONT;
  info->data = font_data;

#ifdef LDK_DEBUG
  info->asset_path.buf[0] = 0;
  info->asset_path.length = 0;
  info->load_timestamp = (u64)time(NULL);
#endif

  return s_asset_font_from_handle(h);
}

LDKAssetFont ldk_asset_manager_font_load(LDKAssetManager* manager, const char* path)
{
  LDKAssetFont result = ldk_asset_font_null();
  LDKAssetPath asset_path;
  u64 font_file_size = 0;
  void* font_file_data = s_asset_source_read(
      manager, path, &asset_path, &font_file_size, false);

  if (!font_file_data || font_file_size > UINT32_MAX)
  {
    free(font_file_data);
    return result;
  }

  result = ldk_asset_manager_font_create(
      manager, font_file_data, (u32)font_file_size);
  free(font_file_data);

  LDKAssetHandle generic = { result.h };
  LDKAssetInfo* info = ldk_asset_get_info(manager, generic);
  if (info)
  {
    info->asset_path = asset_path;
    info->source_revision = manager->source->revision;
#ifdef LDK_DEBUG
    info->load_timestamp = (u64)time(NULL);
#endif
  }

  return result;
}

typedef struct LDKSharedFontLookup
{
  LDKAssetPath path;
  u64 source_revision;
  LDKAssetFont font;
} LDKSharedFontLookup;

static bool s_shared_font_find(
    LDKAssetHandle asset, LDKAssetInfo *info, void *user)
{
  LDKSharedFontLookup *lookup = user;
  if (info->type == LDK_ASSET_TYPE_FONT &&
      info->source_revision == lookup->source_revision &&
      strcmp(info->asset_path.buf, lookup->path.buf) == 0)
  {
    lookup->font.h = asset.h;
    return false;
  }
  return true;
}

LDKAssetFont ldk_asset_manager_font_load_shared(
    LDKAssetManager *manager, const char *path)
{
  LDKSharedFontLookup lookup = {0};
  lookup.font = ldk_asset_font_null();
  if (!manager || !manager->source ||
      !ldk_asset_path_set(&lookup.path, path))
  {
    return lookup.font;
  }

  lookup.source_revision = manager->source->revision;
  ldk_asset_foreach(manager, s_shared_font_find, &lookup);
  if (x_handle_is_null(lookup.font.h))
  {
    lookup.font = ldk_asset_manager_font_load(manager, lookup.path.buf);
  }
  return lookup.font;
}

void ldk_asset_manager_font_unload(LDKAssetManager* manager, LDKAssetFont asset)
{
  if (!manager)
  {
    return;
  }

  if (!ldk_asset_manager_font_is_alive(manager, asset))
  {
    return;
  }

  x_hpool_free(&manager->pool, asset.h);
}

LDKAssetFontData* ldk_asset_manager_font_get(LDKAssetManager* manager, LDKAssetFont asset)
{
  LDKAssetHandle generic = { asset.h };
  LDKAssetInfo* info = ldk_asset_get_info(manager, generic);

  if (!info || info->type != LDK_ASSET_TYPE_FONT)
  {
    return NULL;
  }

  return (LDKAssetFontData*)info->data;
}

const LDKAssetFontData* ldk_asset_manager_font_get_const(LDKAssetManager* manager, LDKAssetFont asset)
{
  return ldk_asset_manager_font_get(manager, asset);
}

// ---------------------------------------------------------------------------
// Audio asset
// ---------------------------------------------------------------------------

static LDKAssetAudio s_asset_audio_from_handle(XHandle h)
{
  LDKAssetAudio out = { h };
  return out;
}

LDKAssetAudio ldk_asset_audio_null(void)
{
  return s_asset_audio_from_handle(x_handle_null());
}

bool ldk_asset_manager_audio_is_alive(
    LDKAssetManager* manager, LDKAssetAudio asset)
{
  LDKAssetHandle generic = { asset.h };

  if (!ldk_asset_handle_is_alive(manager, generic))
  {
    return false;
  }

  return ldk_asset_get_type(manager, generic) == LDK_ASSET_TYPE_AUDIO;
}

typedef struct LDKSharedAudioLookup
{
  LDKAssetPath path;
  u64 source_revision;
  LDKAssetAudio audio;
} LDKSharedAudioLookup;

static bool s_shared_audio_find(
    LDKAssetHandle asset, LDKAssetInfo* info, void* user)
{
  LDKSharedAudioLookup* lookup = user;

  if (info->type == LDK_ASSET_TYPE_AUDIO &&
      info->source_revision == lookup->source_revision &&
      strcmp(info->asset_path.buf, lookup->path.buf) == 0)
  {
    lookup->audio.h = asset.h;
    return false;
  }

  return true;
}

LDKAssetAudio ldk_asset_manager_audio_load_shared(
    LDKAssetManager* manager, const char* path)
{
  LDKSharedAudioLookup lookup = {0};
  LDKAssetAudioData* data;
  LDKAssetInfo* info;
  LDKAssetSourceFile source_file;
  void* encoded_data = NULL;
  XHandle handle;

  lookup.audio = ldk_asset_audio_null();
  if (!manager || !manager->source ||
      !ldk_asset_path_set(&lookup.path, path))
  {
    return lookup.audio;
  }

  lookup.source_revision = manager->source->revision;
  ldk_asset_foreach(manager, s_shared_audio_find, &lookup);
  if (!x_handle_is_null(lookup.audio.h))
  {
    return lookup.audio;
  }

  if (!ldk_asset_source_find(manager->source, lookup.path.buf, &source_file) ||
      source_file.size == 0)
  {
    return lookup.audio;
  }

  if (source_file.size <= LDK_AUDIO_MEMORY_CACHE_MAX_SIZE)
  {
    encoded_data = malloc((size_t)source_file.size);
    if (!encoded_data || !ldk_asset_source_file_read(
                             &source_file, encoded_data, source_file.size))
    {
      free(encoded_data);
      return lookup.audio;
    }
  }

  data = (LDKAssetAudioData*)calloc(1, sizeof(*data));
  if (!data)
  {
    free(encoded_data);
    return lookup.audio;
  }

  handle = x_hpool_alloc(&manager->pool);
  if (x_handle_is_null(handle))
  {
    free(encoded_data);
    free(data);
    return lookup.audio;
  }

  info = (LDKAssetInfo*)x_hpool_get(&manager->pool, handle);
  if (!info)
  {
    x_hpool_free(&manager->pool, handle);
    free(encoded_data);
    free(data);
    return lookup.audio;
  }

  data->source_file = source_file;
  data->encoded_data = encoded_data;
  data->encoded_size = encoded_data ? source_file.size : 0;
  data->ref_count = 0;

  info->type = LDK_ASSET_TYPE_AUDIO;
  info->data = data;
  info->asset_path = lookup.path;
  info->source_revision = manager->source->revision;
#ifdef LDK_DEBUG
  info->load_timestamp = (u64)time(NULL);
#endif

  return s_asset_audio_from_handle(handle);
}

LDKAssetAudioData* ldk_asset_manager_audio_get(
    LDKAssetManager* manager, LDKAssetAudio asset)
{
  LDKAssetHandle generic = { asset.h };
  LDKAssetInfo* info = ldk_asset_get_info(manager, generic);

  if (!info || info->type != LDK_ASSET_TYPE_AUDIO)
  {
    return NULL;
  }

  return (LDKAssetAudioData*)info->data;
}

const LDKAssetAudioData* ldk_asset_manager_audio_get_const(
    LDKAssetManager* manager, LDKAssetAudio asset)
{
  return ldk_asset_manager_audio_get(manager, asset);
}

// ---------------------------------------------------------------------------
// Mesh asset
// ---------------------------------------------------------------------------

static LDKAssetMesh s_asset_mesh_from_handle(XHandle h)
{
  LDKAssetMesh out = { h };
  return out;
}

LDKAssetMesh ldk_asset_mesh_null(void)
{
  LDKAssetMesh out = { x_handle_null() };
  return out;
}

bool ldk_asset_manager_mesh_is_alive(LDKAssetManager* manager, LDKAssetMesh asset)
{
  LDKAssetHandle generic = { asset.h };

  if (!ldk_asset_handle_is_alive(manager, generic))
  {
    return false;
  }

  return ldk_asset_get_type(manager, generic) == LDK_ASSET_TYPE_MESH;
}

LDKAssetMesh ldk_asset_manager_mesh_create(LDKAssetManager* manager,
    const LDKMeshVertex* vertices, u32 vertex_count, const u32* indices, u32 index_count)
{
  LDKAssetMesh result = ldk_asset_mesh_null();

  if (!manager)
  {
    return result;
  }

  if (!vertices || vertex_count == 0)
  {
    return result;
  }

  if (!indices || index_count == 0)
  {
    return result;
  }

  LDKAssetMeshData* data = (LDKAssetMeshData*)malloc(sizeof(LDKAssetMeshData));

  if (!data)
  {
    return result;
  }

  memset(data, 0, sizeof(*data));
  data->primitive = LDK_MESH_PRIMITIVE_COUNT;

  size_t vertex_bytes = (size_t)vertex_count * sizeof(LDKMeshVertex);
  size_t index_bytes = (size_t)index_count * sizeof(u32);

  data->mesh.vertices = (LDKMeshVertex*)malloc(vertex_bytes);

  if (!data->mesh.vertices)
  {
    free(data);
    return result;
  }

  data->mesh.indices = (u32*)malloc(index_bytes);

  if (!data->mesh.indices)
  {
    free(data->mesh.vertices);
    free(data);
    return result;
  }

  memcpy(data->mesh.vertices, vertices, vertex_bytes);
  memcpy(data->mesh.indices, indices, index_bytes);

  data->mesh.vertex_count = vertex_count;
  data->mesh.index_count = index_count;

  XHandle h = x_hpool_alloc(&manager->pool);

  if (x_handle_is_null(h))
  {
    free(data->mesh.vertices);
    free(data->mesh.indices);
    free(data);
    return result;
  }

  LDKAssetInfo* info = (LDKAssetInfo*)x_hpool_get(&manager->pool, h);

  if (!info)
  {
    x_hpool_free(&manager->pool, h);
    free(data->mesh.vertices);
    free(data->mesh.indices);
    free(data);
    return result;
  }

  info->type = LDK_ASSET_TYPE_MESH;
  info->data = data;

#ifdef LDK_DEBUG
  info->asset_path.buf[0] = 0;
  info->asset_path.length = 0;
  info->load_timestamp = (u64)time(NULL);
#endif

  return s_asset_mesh_from_handle(h);
}

void ldk_asset_manager_mesh_unload(LDKAssetManager* manager, LDKAssetMesh asset)
{
  if (!manager)
  {
    return;
  }

  if (!ldk_asset_manager_mesh_is_alive(manager, asset))
  {
    return;
  }

  x_hpool_free(&manager->pool, asset.h);
}

LDKAssetMeshData* ldk_asset_manager_mesh_get(LDKAssetManager* manager, LDKAssetMesh asset)
{
  LDKAssetHandle generic = { asset.h };
  LDKAssetInfo* info = ldk_asset_get_info(manager, generic);

  if (!info)
  {
    return NULL;
  }

  if (info->type != LDK_ASSET_TYPE_MESH)
  {
    return NULL;
  }

  return (LDKAssetMeshData*)info->data;
}

const LDKAssetMeshData* ldk_asset_manager_mesh_get_const(LDKAssetManager* manager, LDKAssetMesh asset)
{
  return ldk_asset_manager_mesh_get(manager, asset);
}
