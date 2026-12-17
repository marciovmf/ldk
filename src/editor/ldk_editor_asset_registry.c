#include "ldk_editor_asset_registry.h"
#include <component/ldk_instanced_mesh_source.h>
#include <component/ldk_keyframe_animation_source.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_terrain_component.h>
#include "ldk_editor_internal.h"
#include "ldk_editor_console.h"

#include <ldk_package.h>
#include <ldk_scene.h>
#include <module/ldk_asset_source.h>
#include <module/ldk_jobs.h>
#include <module/ldk_entity.h>
#include <stdx/stdx_tml.h>
#include <stdx/stdx_io.h>

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A validation job owns an immutable snapshot. It never touches editor state,
 * Asset Source, scene memory, or the project INI from a worker thread. */
/* The worker only records immutable references and source locations. Applying
 * fixes, creating GUIDs and writing files always happens on the editor thread. */
typedef struct LDKEditorAssetLegacyReference
{
  XFSPath file;
  LDKAssetPath path;
  char field[128];
  u64 file_hash;
  size_t value_start;
  size_t value_end;
  bool quoted;
} LDKEditorAssetLegacyReference;

typedef struct LDKEditorAssetSerializedField
{
  u64 owner;
  bool is_system;
  char name[128];
} LDKEditorAssetSerializedField;

typedef struct LDKEditorAssetRegistryScan
{
  LDKAsyncResult async;
  XFSPath runtree;
  XFSPath project_manifest;
  LDKAssetRegistryEntry *entries;
  char (*candidates)[LDK_ASSET_GUID_LENGTH + 1u];
  u8 *referenced;
  u32 entry_count;
  u32 candidate_count;
  u64 registry_revision;
  u64 editor_revision;
  LDKEditorAssetLegacyReference *legacy;
  u32 legacy_count;
  u32 legacy_capacity;
  LDKEditorAssetSerializedField *asset_fields;
  u32 field_count;
  u32 field_capacity;
} LDKEditorAssetRegistryScan;

static i32 s_registry_scan_find_guid(
    const LDKEditorAssetRegistryScan *scan, const char *guid)
{
  i32 low = 0, high = (i32)scan->entry_count - 1;
  while (low <= high)
  {
    i32 middle = low + (high - low) / 2;
    int cmp = strcmp(scan->entries[middle].guid, guid);
    if (!cmp) return middle;
    if (cmp < 0) low = middle + 1;
    else high = middle - 1;
  }
  return -1;
}

static u64 s_registry_scan_hash(const char *text, size_t size)
{
  u64 hash = UINT64_C(14695981039346656037);
  for (size_t i = 0; i < size; ++i)
  {
    hash ^= (unsigned char)text[i];
    hash *= UINT64_C(1099511628211);
  }
  return hash;
}

/* The names are copied while the game module is loaded. The worker must not
 * call metadata callbacks from a potentially unloaded game DLL. */
static bool s_registry_scan_field_add(LDKEditorAssetRegistryScan *scan,
    u64 owner, bool system, const char *name)
{
  if (!name || !*name || strlen(name) >=
      sizeof(scan->asset_fields[0].name)) return false;
  for (u32 i = 0; i < scan->field_count; ++i)
  {
    const LDKEditorAssetSerializedField *field = &scan->asset_fields[i];
    if (field->owner == owner && field->is_system == system &&
        strcmp(field->name, name) == 0) return true;
  }
  if (scan->field_count == scan->field_capacity)
  {
    u32 capacity = scan->field_capacity ? scan->field_capacity * 2u : 32u;
    if (capacity <= scan->field_capacity ||
        (size_t)capacity > SIZE_MAX / sizeof(*scan->asset_fields)) return false;
    void *next = realloc(scan->asset_fields,
        (size_t)capacity * sizeof(*scan->asset_fields));
    if (!next) return false;
    scan->asset_fields = next;
    scan->field_capacity = capacity;
  }
  LDKEditorAssetSerializedField *field =
      &scan->asset_fields[scan->field_count++];
  field->owner = owner;
  field->is_system = system;
  snprintf(field->name, sizeof(field->name), "%s", name);
  return true;
}

static bool s_registry_scan_field_is_asset(LDKFieldType type)
{
  switch (type)
  {
  case LDK_FIELD_ASSET_MESH:
  case LDK_FIELD_ASSET_FONT:
  case LDK_FIELD_ASSET_IMAGE:
  case LDK_FIELD_ASSET_MATERIAL:
  case LDK_FIELD_ASSET_SKYBOX:
  case LDK_FIELD_ASSET_AUDIO:
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION:
  case LDK_FIELD_ASSET_TEXTURE_ATLAS:
  case LDK_FIELD_ASSET_PREFAB:
    return true;
  default:
    return false;
  }
}

static bool s_registry_scan_meta_add(LDKEditorAssetRegistryScan *scan,
    const LDKComponentMeta *meta, u64 component_type)
{
  if (!meta || (meta->field_count && !meta->fields)) return true;
  for (u32 i = 0; i < meta->field_count; ++i)
  {
    const LDKComponentFieldMeta *field = &meta->fields[i];
    if (s_registry_scan_field_is_asset(field->type) &&
        !s_registry_scan_field_add(
            scan, component_type, false, field->name)) return false;
    if (field->type == LDK_FIELD_ARRAY && field->array_meta &&
        field->array_meta->element_meta &&
        !s_registry_scan_meta_add(scan,
            field->array_meta->element_meta(), component_type)) return false;
  }
  return true;
}

static bool s_registry_scan_system_meta_add(LDKEditorAssetRegistryScan *scan,
    const LDKSystemMeta *meta)
{
  if (!meta || (meta->field_count && !meta->fields)) return true;
  for (u32 i = 0; i < meta->field_count; ++i)
  {
    const LDKComponentFieldMeta *field = &meta->fields[i];
    if (s_registry_scan_field_is_asset(field->type) &&
        !s_registry_scan_field_add(scan, meta->id, true, field->name))
      return false;
    if (field->type == LDK_FIELD_ARRAY && field->array_meta &&
        field->array_meta->element_meta)
    {
      const LDKComponentMeta *element = field->array_meta->element_meta();
      if (!element || (element->field_count && !element->fields)) return false;
      for (u32 j = 0; j < element->field_count; ++j)
        if (s_registry_scan_field_is_asset(element->fields[j].type) &&
            !s_registry_scan_field_add(scan, meta->id, true,
                element->fields[j].name)) return false;
    }
  }
  return true;
}

static bool s_registry_scan_fields_prepare(LDKEditorAssetRegistryScan *scan)
{
  LDKGame *game = ldk_game_get();
  for (u32 i = 0; i < ldk_engine_component_metadata_count(); ++i)
  {
    const LDKComponentMeta *meta = ldk_engine_component_metadata_get(i);
    if (meta && !s_registry_scan_meta_add(
            scan, meta, ldk_scene_component_meta_runtime_type(meta)))
      return false;
  }
  for (u32 i = 0; i < ldk_engine_system_metadata_count(); ++i)
    if (!s_registry_scan_system_meta_add(
            scan, ldk_engine_system_metadata_get(i))) return false;
  if (!game) return true;
  if (game->metadata_count && game->metadata_get)
  {
    for (u32 i = 0; i < game->metadata_count(); ++i)
    {
      const LDKComponentMeta *meta = game->metadata_get(i);
      if (meta && !s_registry_scan_meta_add(
            scan, meta, ldk_scene_component_meta_runtime_type(meta)))
        return false;
    }
  }
  if (game->system_metadata_count && game->system_metadata_get)
  {
    for (u32 i = 0; i < game->system_metadata_count(); ++i)
      if (!s_registry_scan_system_meta_add(scan,
              game->system_metadata_get(i))) return false;
  }
  return true;
}

static bool s_registry_scan_is_material_reference(const char *key)
{
  if (!strcmp(key, "material_asset") ||
      !strcmp(key, "material_texture") ||
      !strcmp(key, "material_normal_map") ||
      !strcmp(key, "material_specular_map")) return true;
  if (strncmp(key, "material_texture_", 17) != 0) return false;
  const char *number = key + 17;
  if (!isdigit((unsigned char)*number)) return false;
  while (isdigit((unsigned char)*number)) ++number;
  return !*number || !strcmp(number, "_atlas");
}

static bool s_registry_scan_is_terrain_reference(const char *key)
{
  if (!strcmp(key, "heightmap") || !strcmp(key, "material") ||
      !strcmp(key, "texture_atlas") || !strcmp(key, "color_noise") ||
      !strcmp(key, "paint_mask") || !strcmp(key, "mesh")) return true;
  if (strncmp(key, "material_", 9) != 0 || !isdigit((unsigned char)key[9]))
    return false;
  const char *digit = key + 9;
  while (isdigit((unsigned char)*digit)) ++digit;
  return *digit == 0;
}

static bool s_registry_scan_is_skybox_reference(const char *key)
{
  static const char *names[] = {
      "positive_x", "negative_x", "positive_y", "negative_y",
      "positive_z", "negative_z"};
  for (u32 i = 0; i < sizeof(names) / sizeof(*names); ++i)
    if (!strcmp(key, names[i])) return true;
  return false;
}

static bool s_registry_scan_is_field(
    const LDKEditorAssetRegistryScan *scan, const char *key,
    bool is_system, u64 owner)
{
  for (u32 i = 0; i < scan->field_count; ++i)
  {
    const LDKEditorAssetSerializedField *field = &scan->asset_fields[i];
    if (field->is_system == is_system && field->owner == owner &&
        strcmp(field->name, key) == 0) return true;
  }
  return false;
}

/* A source-preserving migration: identify only TML string-valued asset
 * properties, never arbitrary strings or path accesses made by a System.
 * TML is parsed before scanning; lines containing escapes are left alone
 * rather than risking a mismatched raw replacement. */
static bool s_registry_scan_legacy_tml(LDKEditorAssetRegistryScan *scan,
    const char *filename, const char *text, size_t length)
{
  const char *extension = strrchr(filename, '.');
  if (!extension) return true;
  bool scene = !strcmp(extension, ".scene") ||
      !strcmp(extension, ".prefab");
  bool material = !strcmp(extension, ".material");
  bool skybox = !strcmp(extension, ".skybox");
  bool atlas = !strcmp(extension, ".atlas");
  bool tml = !strcmp(extension, ".tml") ||
      !strcmp(extension, ".terrain");
  bool tml_terrain = false;
  if (!scene && !material && !skybox && !atlas && !tml) return true;
  if (tml)
  {
    const char *head = text;
    while (*head == ' ' || *head == '\n' || *head == '\r' ||
        *head == '\t') ++head;
    if (strncmp(head, "terrain:", 8u) &&
        strncmp(head, "texture_atlas:", 14u) &&
        strncmp(head, "material:", 9u)) return true;
  }
  if (memchr(text, '\0', length)) return false;
  TMLParseResult parsed = tml_parse(text);
  if (!parsed.ok) return false;
  if (tml)
  {
    const TMLNode *root = tml_root_node_at(parsed.document, 0u);
    if (root && root->name.size == 7u &&
        memcmp(root->name.data, "terrain", 7u) == 0) tml_terrain = true;
    else if (root && root->name.size == 13u &&
        memcmp(root->name.data, "texture_atlas", 13u) == 0) atlas = true;
    else if (root && root->name.size == 8u &&
        memcmp(root->name.data, "material", 8u) == 0) material = true;
    else { tml_document_free(parsed.document); return true; }
  }
  tml_document_free(parsed.document);

  /* The owner type is read from the serialized component/system record.
   * Names alone are insufficient: BoxSystem and user Components may use
   * identically named ordinary path or string fields. */
  struct { size_t indent; char key[96]; } nodes[64];
  u32 depth = 0u;
  size_t offset = 0u;
  u32 component_type = 0u;
  u64 system_id = 0u;
  bool has_component = false;
  bool has_system = false;
  const u64 hash = s_registry_scan_hash(text, length);
  while (offset < length)
  {
    size_t end = offset;
    while (end < length && text[end] != '\n') ++end;
    const size_t next = end + (end < length);
    /* CRLF and trailing whitespace must not hide a TML parent node, such
     * as components: or fields:, from the indentation stack. */
    while (end > offset && (text[end - 1u] == '\r' ||
        text[end - 1u] == ' ' || text[end - 1u] == '\t')) --end;
    size_t cursor = offset;
    while (cursor < end && text[cursor] == ' ') ++cursor;
    size_t indent = cursor - offset;
    while (depth && nodes[depth - 1u].indent >= indent) --depth;
    bool list_item = cursor + 2u <= end &&
        text[cursor] == '-' && text[cursor + 1u] == ' ';
    if (list_item) cursor += 2u;
    size_t key_start = cursor;
    while (cursor < end &&
        (isalnum((unsigned char)text[cursor]) || text[cursor] == '_'))
      ++cursor;
    size_t key_length = cursor - key_start;
    if (!key_length || key_length >= sizeof(nodes[0].key) ||
        cursor >= end || text[cursor] != ':')
    { offset = next; continue; }
    char key[96];
    memcpy(key, text + key_start, key_length);
    key[key_length] = 0;
    ++cursor;
    while (cursor < end && (text[cursor] == ' ' || text[cursor] == '\t'))
      ++cursor;
    bool under_fields = false, under_data = false;
    bool under_components = false, under_systems = false;
    bool under_entities = false, under_terrain = false;
    bool under_animations = false;
    for (u32 j = 0; j < depth; ++j)
    {
      under_fields |= !strcmp(nodes[j].key, "fields");
      under_data |= !strcmp(nodes[j].key, "data");
      under_components |= !strcmp(nodes[j].key, "components");
      under_systems |= !strcmp(nodes[j].key, "systems");
      under_entities |= !strcmp(nodes[j].key, "entities");
      under_terrain |= !strcmp(nodes[j].key, "terrain");
      under_animations |= !strcmp(nodes[j].key, "animations");
    }
    if (scene && list_item && under_components && !under_fields &&
        !strcmp(key, "type") && cursor < end)
    {
      char *after = NULL;
      unsigned long number = strtoul(text + cursor, &after, 10);
      has_component = after != text + cursor && number <= UINT32_MAX &&
          after <= text + end;
      if (has_component)
        component_type = ldki_builtin_component_type_from_serialized((u32)number);
    }
    if (scene && list_item && under_systems && !under_data &&
        !strcmp(key, "id") && cursor + 3u < end && text[cursor] == '"')
    {
      char *after = NULL;
      unsigned long long number = strtoull(text + cursor + 1u, &after, 0);
      has_system = after != text + cursor + 1u &&
          after < text + end && *after == '"';
      if (has_system) system_id = (u64)number;
    }
    bool mesh_component = has_component &&
        (component_type == LDK_COMPONENT_TYPE_MESH_SOURCE ||
         component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE);
    bool terrain_component = has_component &&
        component_type == LDK_COMPONENT_TYPE_TERRAIN;
    bool animations_component = has_component &&
        component_type == LDK_COMPONENT_TYPE_KEYFRAME_ANIMATION_SOURCE;
    bool reference =
        (scene && (
            (under_components && under_fields && has_component &&
                s_registry_scan_is_field(scan, key, false, component_type)) ||
            (under_systems && under_data && has_system &&
                s_registry_scan_is_field(scan, key, true, system_id)) ||
            (under_components && under_fields && mesh_component &&
                s_registry_scan_is_material_reference(key)) ||
            (under_components && under_fields && terrain_component &&
                under_terrain && s_registry_scan_is_terrain_reference(key)) ||
            (under_entities && !under_fields &&
                !strcmp(key, "prefab_source")) ||
            (under_components && under_fields && animations_component &&
                under_animations && !strcmp(key, "path")))) ||
        (material && s_registry_scan_is_material_reference(key)) ||
        (skybox && s_registry_scan_is_skybox_reference(key)) ||
        (atlas && !strcmp(key, "texture")) ||
        (tml_terrain && s_registry_scan_is_terrain_reference(key));
    if (reference && cursor < end && text[cursor] == '"')
    {
      size_t begin = cursor++;
      size_t value_start = cursor;
      bool escaped = false;
      while (cursor < end && text[cursor] != '"')
      {
        if (text[cursor] == '\\') escaped = true;
        ++cursor;
      }
      if (!escaped && cursor < end && cursor - value_start &&
          cursor - value_start <= LDK_ASSET_PATH_MAX_LENGTH)
      {
        char path[LDK_ASSET_PATH_MAX_LENGTH + 1u];
        memcpy(path, text + value_start, cursor - value_start);
        path[cursor - value_start] = 0;
        if (!ldk_asset_reference_is_guid(path) &&
            strncmp(path, "@primitive:", 11) != 0 &&
            strncmp(path, "builtin:mesh/", 13) != 0 &&
            ldk_package_path_is_valid(path))
        {
          if (scan->legacy_count == scan->legacy_capacity)
          {
            u32 cap = scan->legacy_capacity ? scan->legacy_capacity * 2u : 32u;
            if (cap <= scan->legacy_capacity ||
                (size_t)cap > SIZE_MAX / sizeof(*scan->legacy)) return false;
            void *next = realloc(scan->legacy,
                (size_t)cap * sizeof(*scan->legacy));
            if (!next) return false;
            scan->legacy = next;
            scan->legacy_capacity = cap;
          }
          LDKEditorAssetLegacyReference *ref =
              &scan->legacy[scan->legacy_count++];
          memset(ref, 0, sizeof(*ref));
          if (!x_fs_path_set(&ref->file, filename) ||
              !ldk_asset_path_set(&ref->path, path)) return false;
          memcpy(ref->field, key, key_length + 1u);
          ref->file_hash = hash;
          ref->value_start = begin;
          ref->value_end = cursor + 1u;
          ref->quoted = true;
          /* A legacy path still references a registered asset, even if its
           * physical file has disappeared. Never prune that GUID. */
          for (u32 i = 0; i < scan->entry_count; ++i)
            if (!strcmp(scan->entries[i].path.buf, path))
              scan->referenced[i] = true;
        }
      }
    }
    if ((cursor == end || list_item) && depth < 64u)
    {
      nodes[depth].indent = indent;
      memcpy(nodes[depth].key, key, key_length + 1u);
      ++depth;
    }
    offset = next;
  }
  return true;
}

/* The .ldk scene catalog is also an authored reference container. Only
 * [scenes] entries with a numeric N.path key are treated as asset references;
 * unrelated runtime or tool paths are left untouched. */
static bool s_registry_scan_legacy_ini(LDKEditorAssetRegistryScan *scan,
    const char *filename, const char *text, size_t length)
{
  if (strcmp(filename, scan->project_manifest.buf) != 0) return true;
  bool in_scenes = false;
  size_t offset = 0u;
  const u64 hash = s_registry_scan_hash(text, length);
  while (offset < length)
  {
    size_t end = offset;
    while (end < length && text[end] != '\n') ++end;
    size_t pos = offset;
    while (pos < end && (text[pos] == ' ' || text[pos] == '\t')) ++pos;
    if (pos < end && text[pos] == '[')
    {
      in_scenes = end - pos >= 8u &&
          !strncmp(text + pos, "[scenes]", 8u);
    }
    else if (in_scenes && pos < end && isdigit((unsigned char)text[pos]))
    {
      size_t start = pos;
      while (pos < end && isdigit((unsigned char)text[pos])) ++pos;
      if (pos > start && end - pos >= 5u &&
          !strncmp(text + pos, ".path", 5u))
      {
        pos += 5u;
        while (pos < end && (text[pos] == ' ' || text[pos] == '\t')) ++pos;
        if (pos < end && text[pos] == '=')
        {
          ++pos;
          while (pos < end && (text[pos] == ' ' || text[pos] == '\t')) ++pos;
          bool quoted = pos < end && text[pos] == '"';
          size_t begin = pos;
          size_t value_start = quoted ? ++pos : pos;
          bool escaped = false;
          if (quoted)
          {
            while (pos < end && text[pos] != '"')
            {
              if (text[pos] == '\\') escaped = true;
              ++pos;
            }
          }
          else
          {
            /* Existing project INIs commonly use unquoted paths. */
            while (pos < end && text[pos] != '\r' &&
                text[pos] != '\n' && text[pos] != ';' &&
                text[pos] != '#') ++pos;
            while (pos > value_start &&
                (text[pos - 1u] == ' ' || text[pos - 1u] == '\t')) --pos;
          }
          size_t n = pos - value_start;
          if (!escaped && (!quoted || pos < end) && n != 0u &&
              n <= LDK_ASSET_PATH_MAX_LENGTH)
          {
            char path[LDK_ASSET_PATH_MAX_LENGTH + 1u];
            memcpy(path, text + value_start, n);
            path[n] = 0;
            if (!ldk_asset_reference_is_guid(path) &&
                ldk_package_path_is_valid(path))
            {
              if (scan->legacy_count == scan->legacy_capacity)
              {
                u32 cap = scan->legacy_capacity ?
                    scan->legacy_capacity * 2u : 32u;
                if (cap <= scan->legacy_capacity ||
                    (size_t)cap > SIZE_MAX / sizeof(*scan->legacy))
                  return false;
                void *next = realloc(scan->legacy,
                    (size_t)cap * sizeof(*scan->legacy));
                if (!next) return false;
                scan->legacy = next;
                scan->legacy_capacity = cap;
              }
              LDKEditorAssetLegacyReference *ref =
                  &scan->legacy[scan->legacy_count++];
              memset(ref, 0, sizeof(*ref));
              if (!x_fs_path_set(&ref->file, filename) ||
                  !ldk_asset_path_set(&ref->path, path)) return false;
              memcpy(ref->field, "scenes.path", sizeof("scenes.path"));
              ref->file_hash = hash;
              ref->value_start = begin;
              ref->value_end = pos + (quoted ? 1u : 0u);
              ref->quoted = quoted;
              for (u32 i = 0; i < scan->entry_count; ++i)
                if (!strcmp(scan->entries[i].path.buf, path))
                  scan->referenced[i] = true;
            }
          }
        }
      }
    }
    offset = end + (end < length);
  }
  return true;
}

/* Keep the 64 MiB limit before allocating memory for a serialized file. */
static char *s_registry_read_text(const char *filename, size_t *out_size)
{
  XFile *file = x_io_open(filename, "rb");
  if (!file) return NULL;

  bool ok = x_io_seek(file, 0, SEEK_END);
  long length = ok ? x_io_tell(file) : -1;
  ok = length >= 0 && (u64)length <= UINT64_C(64) * 1024u * 1024u &&
      x_io_seek(file, 0, SEEK_SET);
  char *data = ok ? malloc((size_t)length + 1u) : NULL;
  if (ok && !data) ok = false;
  if (ok && (x_io_read(file, data, (size_t)length) != (size_t)length ||
                x_io_error(file)))
    ok = false;
  x_io_close(file);
  if (!ok)
  {
    free(data);
    return NULL;
  }
  data[length] = 0;
  if (out_size) *out_size = (size_t)length;
  return data;
}

static bool s_registry_scan_text(const char *filename,
    LDKEditorAssetRegistryScan *scan)
{
  size_t file_size = 0u;
  char *text = s_registry_read_text(filename, &file_size);
  if (!text) return false;
  bool ok = true;
  for (size_t i = 0; i + LDK_ASSET_REFERENCE_LENGTH <= file_size; ++i)
  {
    if (memcmp(text + i, "guid:", 5) != 0) continue;
    char guid[LDK_ASSET_GUID_LENGTH + 1u];
    bool valid = true;
    for (u32 j = 0; j < LDK_ASSET_GUID_LENGTH; ++j)
    {
      unsigned char digit = (unsigned char)text[i + 5u + j];
      if (!isxdigit(digit)) { valid = false; break; }
      guid[j] = (char)tolower(digit);
    }
    if (!valid) continue;
    guid[LDK_ASSET_GUID_LENGTH] = 0;
    i32 index = s_registry_scan_find_guid(scan, guid);
    if (index >= 0) scan->referenced[index] = true;
    i += LDK_ASSET_REFERENCE_LENGTH - 1u;
  }
  if (!s_registry_scan_legacy_tml(scan, filename, text, file_size) ||
      !s_registry_scan_legacy_ini(scan, filename, text, file_size))
    ok = false;
  free(text);
  return ok;
}

static bool s_registry_scan_is_serialized(const char *name)
{
  const char *suffix = strrchr(name, '.');
  if (!suffix) return false;
  static const char *extensions[] = {
      ".scene", ".prefab", ".material", ".skybox", ".anim",
      ".atlas", ".tml", ".terrain", ".ini"};
  for (u32 i = 0; i < sizeof(extensions) / sizeof(*extensions); ++i)
  {
    if (strcmp(suffix, extensions[i]) == 0) return true;
  }
  return false;
}

static bool s_registry_scan_directory(LDKEditorAssetRegistryScan *scan,
    const XFSPath *directory, u32 depth)
{
  XFSDireEntry entry = {0};
  XFSDireHandle *handle;
  if (depth > 48u) return false;
  handle = x_fs_find_first_file(directory->buf, &entry);
  if (!handle) return x_fs_path_is_directory(directory);
  bool ok = true;
  do
  {
    if (strcmp(entry.name, ".") == 0 ||
        strcmp(entry.name, "..") == 0) continue;
    XFSPath file = *directory;
    if (!x_fs_path_join(&file, entry.name)) { ok = false; break; }
    if (entry.is_directory)
    {
      if (!s_registry_scan_directory(scan, &file, depth + 1u))
      {
        ok = false;
        break;
      }
    }
    else if (s_registry_scan_is_serialized(entry.name) &&
        !s_registry_scan_text(file.buf, scan))
    {
      ok = false;
      break;
    }
  } while (x_fs_find_next_file(handle, &entry));
  x_fs_find_close(handle);
  return ok;
}

static bool s_registry_scan_execute(void *user)
{
  LDKEditorAssetRegistryScan *scan = user;
  if (!scan || !s_registry_scan_directory(scan, &scan->runtree, 0) ||
      !s_registry_scan_text(scan->project_manifest.buf, scan))
    return false;
  for (u32 i = 0; i < scan->entry_count; ++i)
  {
    if (scan->referenced[i]) continue;
    XFSPath path;
    if (!x_fs_path(&path, scan->runtree.buf,
            scan->entries[i].path.buf)) return false;
    if (!x_fs_path_is_file(&path))
    {
      memcpy(scan->candidates[scan->candidate_count++],
          scan->entries[i].guid, LDK_ASSET_GUID_LENGTH + 1u);
    }
  }
  return true;
}

void ldki_editor_asset_registry_scan_dispose(LDKEditorContext *editor)
{
  if (!editor) return;
  editor->asset_registry_scan_pending = false;
  if (!editor->asset_registry_scan) return;
  LDKEditorAssetRegistryScan *scan = editor->asset_registry_scan;
  /* release waits for the job: no worker can outlive the project snapshot. */
  if (ldk_async_result_is_valid(scan->async))
    ldk_async_result_release(&scan->async);
  free(scan->entries);
  free(scan->candidates);
  free(scan->referenced);
  free(scan->legacy);
  free(scan->asset_fields);
  free(scan);
  editor->asset_registry_scan = NULL;
}

void ldki_editor_asset_registry_scan_start(LDKEditorContext *editor)
{
  if (!editor || !editor->project.loaded) return;
  editor->asset_registry_scan_pending = true;
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKJobs *jobs = ldk_module_get(LDK_MODULE_JOBS);
  if (!source || !jobs || editor->asset_registry_scan ||
      editor->scene_dirty || source->registry_dirty) return;
  LDKEditorAssetRegistryScan *scan = calloc(1, sizeof(*scan));
  if (!scan) return;
  scan->entry_count = ldk_asset_source_registry_count(source);
  scan->runtree = source->runtree_path;
  scan->project_manifest = editor->project.project_file_path;
  scan->registry_revision = source->registry_revision;
  scan->editor_revision = editor->asset_registry_edit_revision;
  scan->entries = calloc(scan->entry_count, sizeof(*scan->entries));
  scan->referenced = calloc(scan->entry_count, sizeof(*scan->referenced));
  scan->candidates = calloc(scan->entry_count, sizeof(*scan->candidates));
  if ((scan->entry_count &&
          (!scan->entries || !scan->referenced || !scan->candidates)) ||
      !s_registry_scan_fields_prepare(scan))
  {
    editor->asset_registry_scan = scan;
    ldki_editor_asset_registry_scan_dispose(editor);
    return;
  }
  for (u32 i = 0; i < scan->entry_count; ++i)
    if (!ldk_asset_source_registry_at(source, i, &scan->entries[i]))
    {
      editor->asset_registry_scan = scan;
      ldki_editor_asset_registry_scan_dispose(editor);
      return;
    }
  scan->async = ldk_jobs_submit(jobs, s_registry_scan_execute, scan);
  editor->asset_registry_scan = scan;
  if (!ldk_async_result_is_valid(scan->async))
  {
    ldki_editor_log_error(editor, "Failed to queue Asset Registry validation.");
    ldki_editor_asset_registry_scan_dispose(editor);
    return;
  }
  editor->asset_registry_scan_pending = false;
}

/* A text migration is installed via temporary/backup files, never by writing
 * over an original. This also preserves any unrelated TML entries and layout. */
static bool s_registry_migrate_write(
    const XFSPath *path, const char *data, size_t size)
{
  XFSPath temporary = {0}, backup = {0};
  char text[sizeof(path->buf)];
  int count = snprintf(text, sizeof(text), "%s.asset-guid.tmp", path->buf);
  if (count < 0 || (size_t)count >= sizeof(text) ||
      !x_fs_path_set(&temporary, text)) return false;
  count = snprintf(text, sizeof(text), "%s.asset-guid.bak", path->buf);
  if (count < 0 || (size_t)count >= sizeof(text) ||
      !x_fs_path_set(&backup, text) ||
      x_fs_path_exists(&temporary) || x_fs_path_exists(&backup))
    return false;
  XFile *out = x_io_open(temporary.buf, "wbx");
  if (!out) return false;
  /* x_io_close() has no status, so check the write and flush first. */
  bool ok = x_io_write(out, data, size) == size &&
      x_io_flush(out) && !x_io_error(out);
  x_io_close(out);
  if (!ok) { x_fs_file_delete(temporary.buf); return false; }
  if (!x_fs_file_rename(path->buf, backup.buf))
  {
    x_fs_file_delete(temporary.buf);
    return false;
  }
  if (!x_fs_file_rename(temporary.buf, path->buf))
  {
    (void)x_fs_file_delete(temporary.buf);
    if (!x_fs_file_rename(backup.buf, path->buf))
      ldk_log_error("[Asset Registry] Backup recovery required: '%s'.\n",
          backup.buf);
    return false;
  }
  if (!x_fs_file_delete(backup.buf))
    ldk_log_warning("[Asset Registry] Could not delete backup '%s'.\n",
        backup.buf);
  return true;
}

/* All registrations and file writes happen on the editor thread. Empty asset
 * fields were never added to legacy[] and never generate errors. */
static void s_registry_migrate_legacy(LDKEditorContext *editor,
    LDKAssetSource *source, const LDKEditorAssetRegistryScan *scan)
{
  if (!source->registry_manifest_path.length || !scan->legacy_count) return;
  u32 migrated = 0u;
  /* The .ldk is migrated first, before any registry flush can change its
   * bytes. All other authored assets follow in the second pass. */
  for (u32 pass = 0u; pass < 2u; ++pass)
  for (u32 begin = 0u; begin < scan->legacy_count;)
  {
    u32 end = begin + 1u;
    while (end < scan->legacy_count &&
        !strcmp(scan->legacy[begin].file.buf, scan->legacy[end].file.buf))
      ++end;
    const XFSPath *file = &scan->legacy[begin].file;
    const bool project_file =
        strcmp(file->buf, scan->project_manifest.buf) == 0;
    if ((pass == 0u) != project_file)
    {
      begin = end;
      continue;
    }
    size_t source_size = 0u;
    char *original = s_registry_read_text(file->buf, &source_size);
    if (!original ||
        scan->legacy[begin].file_hash !=
            s_registry_scan_hash(original, source_size))
    {
      ldki_editor_log_warning(editor,
          "Asset Registry: file changed during validation; migration skipped.");
      free(original);
      begin = end;
      continue;
    }

    /* Build the edit stream in memory; offsets refer to the unmodified file. */
    XStrBuilder *output = x_strbuilder_create();
    bool ok = output != NULL;
    u32 changed = 0u;
    size_t expected_size = source_size;
    size_t cursor = 0u;
    for (u32 i = begin; ok && i < end; ++i)
    {
      const LDKEditorAssetLegacyReference *ref = &scan->legacy[i];
      size_t length = ref->path.length;
      if (ref->value_start < cursor ||
          ref->value_end > source_size ||
          ref->value_end - ref->value_start !=
              length + (ref->quoted ? 2u : 0u) ||
          (ref->quoted && (original[ref->value_start] != '"' ||
              original[ref->value_end - 1u] != '"')) ||
          memcmp(original + ref->value_start + (ref->quoted ? 1u : 0u),
              ref->path.buf, length) != 0)
      {
        ok = false;
        break;
      }
      x_strbuilder_append_substring(output, original + cursor,
          ref->value_start - cursor);
      LDKAssetSourceFile found = {0};
      char guid[LDK_ASSET_REFERENCE_LENGTH + 1u];
      bool known_path = false;
      for (u32 j = 0u; j < source->registry_count; ++j)
      {
        if (strcmp(source->registry[j].path.buf, ref->path.buf) == 0)
        {
          known_path = true;
          break;
        }
      }
      /* A previously registered asset retains its identity even when its
       * file is temporarily missing. Otherwise, only existing assets can
       * receive a newly generated GUID. Empty fields never reach this loop. */
      if ((known_path || ldk_asset_source_find(
              source, ref->path.buf, &found)) &&
          ldk_asset_source_reference_for_path(
              source, ref->path.buf, guid))
      {
        char message[640];
        snprintf(message, sizeof(message),
            "[Asset Registry] Direct asset path in '%s' (%s): '%s'. "
            "Migrating to %s.", file->buf, ref->field,
            ref->path.buf, guid);
        ldki_editor_log_error(editor, message);
        if (ref->quoted) x_strbuilder_append_char(output, '"');
        x_strbuilder_append(output, guid);
        if (ref->quoted) x_strbuilder_append_char(output, '"');
        if (LDK_ASSET_REFERENCE_LENGTH >= length)
          expected_size += LDK_ASSET_REFERENCE_LENGTH - length;
        else
          expected_size -= length - LDK_ASSET_REFERENCE_LENGTH;
        ++changed;
      }
      else
      {
        char message[640];
        snprintf(message, sizeof(message),
            "[Asset Registry] Unresolved direct asset path in '%s' (%s): "
            "'%s'. Reference preserved.",
            file->buf, ref->field, ref->path.buf);
        ldki_editor_log_error(editor, message);
        x_strbuilder_append_substring(output,
            original + ref->value_start,
            ref->value_end - ref->value_start);
      }
      cursor = ref->value_end;
    }
    if (ok && changed)
    {
      x_strbuilder_append_substring(output,
          original + cursor, source_size - cursor);
      const char *result = x_strbuilder_to_string(output);
      if (!result || x_strbuilder_length(output) != expected_size)
        ok = false;
      if (ok && !project_file)
      {
        TMLParseResult parsed = tml_parse(result);
        ok = parsed.ok != 0;
        if (parsed.document) tml_document_free(parsed.document);
      }
      /* Synchronize the mapping before placing newly-referenced GUIDs on
       * disk. Saving an authored file must not create unknown identities. */
      if (ok && !project_file &&
          !ldk_asset_source_registry_flush(source)) ok = false;
      if (ok && !s_registry_migrate_write(file, result, strlen(result)))
        ok = false;
      if (ok && project_file &&
          !ldk_asset_source_registry_flush(source))
      {
        /* Restore the project catalog if its GUID registry could not be
         * committed. Do not retain references to unregistered GUIDs. */
        if (!s_registry_migrate_write(file, original, source_size))
          ldki_editor_log_error(editor,
              "Asset Registry: project manifest recovery failed.");
        ok = false;
      }
      if (ok) migrated += changed;
      else
      {
        char message[512];
        snprintf(message, sizeof(message),
            "[Asset Registry] Could not migrate '%s'; "
            "check its original or backup.", file->buf);
        ldki_editor_log_error(editor, message);
      }
    }
    if (output) x_strbuilder_destroy(output);
    free(original);
    begin = end;
  }
  if (migrated)
    ldki_editor_log_info(editor,
        "Asset Registry: legacy asset references migrated to GUIDs.");
}

void ldki_editor_asset_registry_scan_poll(LDKEditorContext *editor)
{
  if (!editor) return;
  LDKEditorAssetRegistryScan *scan = editor->asset_registry_scan;
  if (!scan)
  {
    if (editor->asset_registry_scan_pending && editor->project.loaded &&
        !editor->scene_dirty)
      ldki_editor_asset_registry_scan_start(editor);
    return;
  }
  if (!ldk_async_result_is_done(scan->async)) return;
  bool ok = ldk_async_result_wait(scan->async);
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  bool current = editor->project.loaded && !editor->scene_dirty &&
      source && source->registry_revision == scan->registry_revision &&
      editor->asset_registry_edit_revision == scan->editor_revision;
  if (ok && current)
  {
    s_registry_migrate_legacy(editor, source, scan);
    /* Scan only covers files in the RunTree. Imports mounted as packages
     * may also contain references, so pruning is disabled in that case. */
    if (!source->packages && scan->candidate_count &&
        !ldk_asset_source_registry_prune(source,
            (const char (*)[LDK_ASSET_GUID_LENGTH + 1u])scan->candidates,
            scan->candidate_count, source->registry_revision))
      ldki_editor_log_error(editor, "Could not save cleaned Asset Registry.");
    else if (!source->packages && scan->candidate_count)
      ldki_editor_log_info(editor, "Asset Registry orphan cleanup completed.");
  }
  else if (!ok)
    ldki_editor_log_error(editor,
        "Asset Registry validation incomplete; no entries were deleted.");

  /* A stale snapshot must be rescanned, otherwise a scene edit made during
   * startup can permanently skip migration of unrelated prefab files. */
  bool retry = ok && !current;
  ldki_editor_asset_registry_scan_dispose(editor);
  if (retry && editor->project.loaded)
    editor->asset_registry_scan_pending = true;
  if (editor->asset_registry_scan_pending && editor->project.loaded &&
      !editor->scene_dirty)
    ldki_editor_asset_registry_scan_start(editor);
}

void ldki_editor_asset_registry_invalidate(LDKEditorContext *editor)
{
  if (editor)
  {
    ++editor->asset_registry_edit_revision;
    if (editor->asset_registry_scan)
      editor->asset_registry_scan_pending = true;
  }
}
