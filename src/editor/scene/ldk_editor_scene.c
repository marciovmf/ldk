#include <ldk_common.h>
#include <ldk_game.h>
#include <editor/ldk_editor_scene.h>
#include <component/ldk_transform.h>
#include <module/ldk_component.h>
#include <module/ldk_ecs.h>
#include <module/ldk_entity.h>
#include <stdx/stdx_hpool.h>
#include <stdx/stdx_string.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../ldk_post_processing_scene.h"

typedef struct LDKSceneEntityMapEntry
{
  LDKEntity entity;
  i32 scene_id;
} LDKSceneEntityMapEntry;

typedef struct LDKSceneEntityMap
{
  LDKSceneEntityMapEntry *entries;
  u32 count;
  u32 capacity;
} LDKSceneEntityMap;

typedef struct LDKScenePendingParent
{
  LDKEntity entity;
  i32 parent_id;
} LDKScenePendingParent;

typedef struct LDKScenePendingParentList
{
  LDKScenePendingParent *entries;
  u32 count;
  u32 capacity;
} LDKScenePendingParentList;

typedef struct LDKSceneSaveContext
{
  LDKGame *game;
  LDKSceneResult *result;
  LDKSceneEntityMap map;
  XStrBuilder *out;
  bool ok;
} LDKSceneSaveContext;

static bool s_entity_eq(LDKEntity a, LDKEntity b)
{
  return a.index == b.index && a.version == b.version;
}

static bool s_map_reserve(LDKSceneEntityMap *map, u32 min_capacity)
{
  LDKSceneEntityMapEntry *new_entries = NULL;
  u32 new_capacity = 0;

  if (!map)
  {
    return false;
  }

  if (map->capacity >= min_capacity)
  {
    return true;
  }

  new_capacity = map->capacity ? map->capacity * 2u : 64u;
  while (new_capacity < min_capacity)
  {
    new_capacity *= 2u;
  }

  new_entries = (LDKSceneEntityMapEntry *)realloc(
      map->entries, sizeof(LDKSceneEntityMapEntry) * new_capacity);

  if (!new_entries)
  {
    return false;
  }

  map->entries = new_entries;
  map->capacity = new_capacity;
  return true;
}

static void s_map_free(LDKSceneEntityMap *map)
{
  if (!map)
  {
    return;
  }

  free(map->entries);
  memset(map, 0, sizeof(*map));
}

static bool s_map_push(LDKSceneEntityMap *map, LDKEntity entity, i32 scene_id)
{
  if (!s_map_reserve(map, map->count + 1u))
  {
    return false;
  }

  map->entries[map->count].entity = entity;
  map->entries[map->count].scene_id = scene_id;
  map->count += 1u;
  return true;
}

static bool s_map_find_id_by_entity(
    const LDKSceneEntityMap *map, LDKEntity entity, i32 *out_scene_id)
{
  u32 i = 0;

  if (!map || !out_scene_id)
  {
    return false;
  }

  for (i = 0; i < map->count; ++i)
  {
    if (s_entity_eq(map->entries[i].entity, entity))
    {
      *out_scene_id = map->entries[i].scene_id;
      return true;
    }
  }

  return false;
}

static bool s_map_find_entity_by_id(
    const LDKSceneEntityMap *map, i32 scene_id, LDKEntity *out_entity)
{
  u32 i = 0;

  if (!map || !out_entity)
  {
    return false;
  }

  for (i = 0; i < map->count; ++i)
  {
    if (map->entries[i].scene_id == scene_id)
    {
      *out_entity = map->entries[i].entity;
      return true;
    }
  }

  return false;
}

static bool s_pending_parent_reserve(
    LDKScenePendingParentList *list, u32 min_capacity)
{
  LDKScenePendingParent *new_entries = NULL;
  u32 new_capacity = 0;

  if (!list)
  {
    return false;
  }

  if (list->capacity >= min_capacity)
  {
    return true;
  }

  new_capacity = list->capacity ? list->capacity * 2u : 64u;
  while (new_capacity < min_capacity)
  {
    new_capacity *= 2u;
  }

  new_entries = (LDKScenePendingParent *)realloc(
      list->entries, sizeof(LDKScenePendingParent) * new_capacity);

  if (!new_entries)
  {
    return false;
  }

  list->entries = new_entries;
  list->capacity = new_capacity;
  return true;
}

static bool s_pending_parent_push(
    LDKScenePendingParentList *list, LDKEntity entity, i32 parent_id)
{
  if (!s_pending_parent_reserve(list, list->count + 1u))
  {
    return false;
  }

  list->entries[list->count].entity = entity;
  list->entries[list->count].parent_id = parent_id;
  list->count += 1u;
  return true;
}

static void s_pending_parent_free(LDKScenePendingParentList *list)
{
  if (!list)
  {
    return;
  }

  free(list->entries);
  memset(list, 0, sizeof(*list));
}

static void s_result_error(LDKSceneResult *result, const char *error)
{
  ldk_scene_result_set_error(result, error);
}

static void s_result_error_format(
    LDKSceneResult *result, const char *format, const char *a, const char *b)
{
  char message[256];
  snprintf(message, sizeof(message), format, a ? a : "", b ? b : "");
  ldk_scene_result_set_error(result, message);
}

static bool s_tml_string_eq(TMLString string, const char *cstr)
{
  size_t len = 0;

  if (!cstr)
  {
    return false;
  }

  len = strlen(cstr);
  return string.size == (u32)len && memcmp(string.data, cstr, len) == 0;
}

static const TMLNode *s_node_find_child(
    const TMLDocument *doc, const TMLNode *node, const char *name)
{
  return tml_node_find_child(doc, node, name);
}

static const TMLEntry *s_node_find_entry(
    const TMLDocument *doc, const TMLNode *node, const char *name)
{
  return tml_node_find_entry(doc, node, name);
}

static bool s_entry_get_i32(const TMLEntry *entry, i32 *out_value)
{
  i64 value = 0;

  if (!entry || !out_value)
  {
    return false;
  }

  if (!tml_entry_get_i64(entry, &value))
  {
    return false;
  }

  *out_value = (i32)value;
  return true;
}

static bool s_node_get_i32(const TMLDocument *doc, const TMLNode *node,
    const char *name, i32 *out_value)
{
  const TMLEntry *entry = s_node_find_entry(doc, node, name);
  return s_entry_get_i32(entry, out_value);
}

static bool s_node_get_u32(const TMLDocument *doc, const TMLNode *node,
    const char *name, u32 *out_value)
{
  i64 value = 0;
  const TMLEntry *entry = NULL;

  if (!out_value)
  {
    return false;
  }

  entry = s_node_find_entry(doc, node, name);
  if (!entry || !tml_entry_get_i64(entry, &value))
  {
    return false;
  }

  if (value < 0)
  {
    return false;
  }

  *out_value = (u32)value;
  return true;
}

static void s_append_indent(XStrBuilder *out, u32 indent)
{
  u32 i = 0;

  for (i = 0; i < indent; ++i)
  {
    x_strbuilder_append(out, "  ");
  }
}

static void s_append_escaped_string(XStrBuilder *out, const char *text)
{
  const char *p = text;

  x_strbuilder_append_char(out, '"');

  if (p)
  {
    while (*p)
    {
      switch (*p)
      {
      case '\n':
        x_strbuilder_append(out, "\\n");
        break;

      case '\r':
        x_strbuilder_append(out, "\\r");
        break;

      case '\t':
        x_strbuilder_append(out, "\\t");
        break;

      case '"':
        x_strbuilder_append(out, "\\\"");
        break;

      case '\\':
        x_strbuilder_append(out, "\\\\");
        break;

      default:
        x_strbuilder_append_char(out, *p);
        break;
      }

      p += 1;
    }
  }

  x_strbuilder_append_char(out, '"');
}

static bool s_write_scene_entity_reference(
    XStrBuilder *out, const LDKSceneEntityMap *map, LDKEntity entity)
{
  i32 scene_id = LDK_SCENE_NULL_ENTITY_ID;

  if (x_handle_is_null(entity))
  {
    x_strbuilder_append_format(out, "%d", LDK_SCENE_NULL_ENTITY_ID);
    return true;
  }

  if (!s_map_find_id_by_entity(map, entity, &scene_id))
  {
    return false;
  }

  x_strbuilder_append_format(out, "%d", scene_id);
  return true;
}

static bool s_write_field_value(XStrBuilder *out,
    const LDKSceneEntityMap *entity_map, const LDKComponentFieldMeta *field,
    const void *component)
{
  const u8 *base = (const u8 *)component;
  const void *ptr = base + field->offset;

  switch (field->type)
  {
  case LDK_FIELD_BOOL:
  {
    const bool *value = (const bool *)ptr;
    x_strbuilder_append(out, *value ? "true" : "false");
  }
  break;

  case LDK_FIELD_I32:
  case LDK_FIELD_ENUM:
  {
    const i32 *value = (const i32 *)ptr;
    x_strbuilder_append_format(out, "%d", *value);
  }
  break;

  case LDK_FIELD_U32:
  {
    const u32 *value = (const u32 *)ptr;
    x_strbuilder_append_format(out, "%u", *value);
  }
  break;

  case LDK_FIELD_FLOAT:
  {
    const float *value = (const float *)ptr;
    x_strbuilder_append_format(out, "%.9g", (double)*value);
  }
  break;

  case LDK_FIELD_STRING:
  {
    const XSmallstr *value = (const XSmallstr *)ptr;

    if (value->length > X_SMALLSTR_MAX_LENGTH ||
        value->buf[value->length] != 0 ||
        strlen(value->buf) != value->length)
    {
      return false;
    }

    s_append_escaped_string(out, value->buf);
  }
  break;

  case LDK_FIELD_VEC2:
  {
    const Vec2 *value = (const Vec2 *)ptr;
    x_strbuilder_append_format(
        out, "%.9g, %.9g", (double)value->x, (double)value->y);
  }
  break;

  case LDK_FIELD_VEC3:
  {
    const Vec3 *value = (const Vec3 *)ptr;
    x_strbuilder_append_format(out, "%.9g, %.9g, %.9g", (double)value->x,
        (double)value->y, (double)value->z);
  }
  break;

  case LDK_FIELD_VEC4:
  {
    const Vec4 *value = (const Vec4 *)ptr;
    x_strbuilder_append_format(out, "%.9g, %.9g, %.9g, %.9g", (double)value->x,
        (double)value->y, (double)value->z, (double)value->w);
  }
  break;

  case LDK_FIELD_QUAT:
  {
    const Quat *value = (const Quat *)ptr;
    x_strbuilder_append_format(out, "%.9g, %.9g, %.9g, %.9g", (double)value->x,
        (double)value->y, (double)value->z, (double)value->w);
  }
  break;

  case LDK_FIELD_MAT4:
  {
    u32 i = 0;
    const Mat4 *value = (const Mat4 *)ptr;

    for (i = 0; i < 16u; ++i)
    {
      if (i > 0u)
      {
        x_strbuilder_append(out, ", ");
      }

      x_strbuilder_append_format(out, "%.9g", (double)value->m[i]);
    }
  }
  break;

  case LDK_FIELD_ENTITY:
  {
    const LDKEntity *value = (const LDKEntity *)ptr;

    if (!s_write_scene_entity_reference(out, entity_map, *value))
    {
      return false;
    }
  }
  break;

  case LDK_FIELD_ASSET_MESH:
  {
    const LDKAssetMesh *value = (const LDKAssetMesh *)ptr;
    i32 asset_id = -1;

    if (x_handle_is_null(value->h))
    {
      asset_id = -1;
    }
    else
    {
      return false;
    }

    x_strbuilder_append_format(out, "%d", asset_id);
  }
  break;

  case LDK_FIELD_ASSET_FONT:
  {
    const LDKAssetFont *value = (const LDKAssetFont *)ptr;
    if (!x_handle_is_null(value->h))
    {
      return false;
    }
    x_strbuilder_append_format(out, "%d", -1);
  }
  break;

  case LDK_FIELD_ASSET_AUDIO:
  {
    const LDKAssetAudio *value = (const LDKAssetAudio *)ptr;
    if (!x_handle_is_null(value->h))
    {
      return false;
    }
    x_strbuilder_append_format(out, "%d", -1);
  }
  break;

  case LDK_FIELD_RESOURCE_MESH:
    return false;

  default:
    return false;
  }

  return true;
}

static bool s_read_f32_array(const TMLDocument *doc, const TMLEntry *entry,
    float *out_values, u32 expected_count)
{
  u32 i = 0;

  if (!entry || !out_values)
  {
    return false;
  }

  if (entry->type == TML_VALUE_ARRAY_F64)
  {
    TMLF64Slice slice;

    if (!tml_entry_get_f64_array(doc, entry, &slice))
    {
      return false;
    }

    if (slice.count != expected_count)
    {
      return false;
    }

    for (i = 0; i < expected_count; ++i)
    {
      out_values[i] = (float)slice.data[i];
    }

    return true;
  }

  if (entry->type == TML_VALUE_ARRAY_I64)
  {
    TMLI64Slice slice;

    if (!tml_entry_get_i64_array(doc, entry, &slice))
    {
      return false;
    }

    if (slice.count != expected_count)
    {
      return false;
    }

    for (i = 0; i < expected_count; ++i)
    {
      out_values[i] = (float)slice.data[i];
    }

    return true;
  }

  return false;
}

static bool s_read_scene_entity_reference(
    const LDKSceneEntityMap *map, const TMLEntry *entry, LDKEntity *out_entity)
{
  i32 scene_id = LDK_SCENE_NULL_ENTITY_ID;

  if (!entry || !out_entity)
  {
    return false;
  }

  if (!s_entry_get_i32(entry, &scene_id))
  {
    return false;
  }

  if (scene_id == LDK_SCENE_NULL_ENTITY_ID)
  {
    *out_entity = x_handle_null();
    return true;
  }

  if (scene_id < 0)
  {
    return false;
  }

  return s_map_find_entity_by_id(map, scene_id, out_entity);
}

static bool s_apply_field_value(const TMLDocument *doc, const TMLEntry *entry,
    const LDKSceneEntityMap *entity_map, const LDKComponentFieldMeta *field,
    void *component)
{
  u8 *base = (u8 *)component;
  void *ptr = base + field->offset;

  switch (field->type)
  {
  case LDK_FIELD_BOOL:
  {
    u8 value = 0;

    if (!tml_entry_get_bool(entry, &value))
    {
      return false;
    }

    *(bool *)ptr = value != 0u;
  }
  break;

  case LDK_FIELD_I32:
  case LDK_FIELD_ENUM:
  {
    i64 value = 0;

    if (!tml_entry_get_i64(entry, &value))
    {
      return false;
    }

    *(i32 *)ptr = (i32)value;
  }
  break;

  case LDK_FIELD_U32:
  {
    i64 value = 0;

    if (!tml_entry_get_i64(entry, &value) || value < 0)
    {
      return false;
    }

    *(u32 *)ptr = (u32)value;
  }
  break;

  case LDK_FIELD_FLOAT:
  {
    f64 value = 0.0;

    if (entry->type == TML_VALUE_F64)
    {
      if (!tml_entry_get_f64(entry, &value))
      {
        return false;
      }
    }
    else if (entry->type == TML_VALUE_I64)
    {
      i64 integer = 0;

      if (!tml_entry_get_i64(entry, &integer))
      {
        return false;
      }

      value = (f64)integer;
    }
    else
    {
      return false;
    }

    *(float *)ptr = (float)value;
  }
  break;

  case LDK_FIELD_STRING:
  {
    TMLString value;
    XSmallstr *string = (XSmallstr *)ptr;
    XSlice slice;

    if (!tml_entry_get_string(entry, &value) ||
        value.size > X_SMALLSTR_MAX_LENGTH ||
        (value.size > 0u && memchr(value.data, 0, value.size)))
    {
      return false;
    }

    slice.ptr = value.data;
    slice.length = value.size;
    (void)x_smallstr_from_slice(slice, string);
  }
  break;

  case LDK_FIELD_VEC2:
  {
    Vec2 *value = (Vec2 *)ptr;
    float data[2];

    if (!s_read_f32_array(doc, entry, data, 2u))
    {
      return false;
    }

    value->x = data[0];
    value->y = data[1];
  }
  break;

  case LDK_FIELD_VEC3:
  {
    Vec3 *value = (Vec3 *)ptr;
    float data[3];

    if (!s_read_f32_array(doc, entry, data, 3u))
    {
      return false;
    }

    value->x = data[0];
    value->y = data[1];
    value->z = data[2];
  }
  break;

  case LDK_FIELD_VEC4:
  {
    Vec4 *value = (Vec4 *)ptr;
    float data[4];

    if (!s_read_f32_array(doc, entry, data, 4u))
    {
      return false;
    }

    value->x = data[0];
    value->y = data[1];
    value->z = data[2];
    value->w = data[3];
  }
  break;

  case LDK_FIELD_QUAT:
  {
    Quat *value = (Quat *)ptr;
    float data[4];

    if (!s_read_f32_array(doc, entry, data, 4u))
    {
      return false;
    }

    value->x = data[0];
    value->y = data[1];
    value->z = data[2];
    value->w = data[3];
  }
  break;

  case LDK_FIELD_MAT4:
  {
    Mat4 *value = (Mat4 *)ptr;

    if (!s_read_f32_array(doc, entry, value->m, 16u))
    {
      return false;
    }
  }
  break;

  case LDK_FIELD_ENTITY:
  {
    LDKEntity value;

    if (!s_read_scene_entity_reference(entity_map, entry, &value))
    {
      return false;
    }

    *(LDKEntity *)ptr = value;
  }
  break;

  case LDK_FIELD_ASSET_MESH:
  {
    i32 asset_id = -1;

    if (!s_entry_get_i32(entry, &asset_id))
    {
      return false;
    }

    if (asset_id == -1)
    {
      *(LDKAssetMesh *)ptr = ldk_asset_mesh_null();
    }
    else
    {
      return false;
    }
  }
  break;

  case LDK_FIELD_ASSET_FONT:
  {
    i32 asset_id = -1;
    if (!s_entry_get_i32(entry, &asset_id) || asset_id != -1)
    {
      return false;
    }
    *(LDKAssetFont *)ptr = ldk_asset_font_null();
  }
  break;

  case LDK_FIELD_ASSET_AUDIO:
  {
    i32 asset_id = -1;
    if (!s_entry_get_i32(entry, &asset_id) || asset_id != -1)
    {
      return false;
    }
    *(LDKAssetAudio *)ptr = ldk_asset_audio_null();
  }
  break;

  case LDK_FIELD_RESOURCE_MESH:
    return false;

  default:
    return false;
  }

  return true;
}

static bool s_collect_entity_id_callback(LDKEntity entity, void *user)
{
  LDKSceneSaveContext *context = (LDKSceneSaveContext *)user;
  i32 scene_id = 0;

  if (!context || !context->ok)
  {
    return false;
  }

  scene_id = (i32)context->map.count;

  if (!s_map_push(&context->map, entity, scene_id))
  {
    s_result_error(context->result, "failed to allocate scene entity map");
    context->ok = false;
    return false;
  }

  return true;
}

static bool s_write_component(LDKSceneSaveContext *context, LDKEntity entity,
    u32 component_type, bool *out_wrote_any)
{
  const LDKComponentMeta *meta = NULL;
  const void *component = NULL;
  u32 i = 0;
  bool wrote_any_field = false;

  meta = ldk_scene_component_meta_find_by_type(context->game, component_type);
  if (!meta)
  {
    /*
     * No metadata means we cannot safely serialize the component data.
     * Skip it rather than guessing its binary layout.
     */
    return true;
  }

  component = ldk_ecs_component_get_const(entity, component_type);

  if (!component)
  {
    return false;
  }

  s_append_indent(context->out, 4u);
  x_strbuilder_append_format(context->out, "- type: %u # %s\n",
      component_type, meta->name ? meta->name : "component");

  s_append_indent(context->out, 5u);
  x_strbuilder_append(context->out, "fields:\n");

  if (out_wrote_any)
  {
    *out_wrote_any = true;
  }

  for (i = 0; i < meta->field_count; ++i)
  {
    const LDKComponentFieldMeta *field = &meta->fields[i];

    if (!ldk_scene_component_field_is_serializable(meta, field))
    {
      continue;
    }

    s_append_indent(context->out, 6u);
    x_strbuilder_append_format(context->out, "%s: ", field->name);

    if (!s_write_field_value(context->out, &context->map, field, component))
    {
      s_result_error_format(context->result,
          "failed to serialize component field: %s.%s",
          meta->name,
          field->name);
      return false;
    }

    x_strbuilder_append_char(context->out, '\n');
    wrote_any_field = true;
  }

  if (!wrote_any_field)
  {
    s_append_indent(context->out, 6u);
    x_strbuilder_append(context->out, "# no serializable fields\n");
  }

  return true;
}

static bool s_write_entity_callback(LDKEntity entity, void *user)
{
  LDKSceneSaveContext *context = (LDKSceneSaveContext *)user;
  i32 scene_id = LDK_SCENE_NULL_ENTITY_ID;
  LDKEntity parent = x_handle_null();
  i32 parent_id = LDK_SCENE_NULL_ENTITY_ID;
  u32 component_count = 0;
  u32 i = 0;
  bool wrote_any_component = false;

  if (!context || !context->ok)
  {
    return false;
  }

  if (!s_map_find_id_by_entity(&context->map, entity, &scene_id))
  {
    s_result_error(context->result, "failed to find serialized entity id");
    context->ok = false;
    return false;
  }

  s_append_indent(context->out, 2u);
  x_strbuilder_append_format(context->out, "- entity: %d\n", scene_id);

  parent = ldk_transform_get_parent(entity);
  if (!x_handle_is_null(parent))
  {
    if (!s_map_find_id_by_entity(&context->map, parent, &parent_id))
    {
      s_result_error(
          context->result, "entity parent was not found in scene map");
      context->ok = false;
      return false;
    }
  }

  s_append_indent(context->out, 3u);
  x_strbuilder_append_format(context->out, "parent: %d\n", parent_id);

#if defined(_DEBUG) || defined(LDK_EDITOR)
  {
    const char *name = ldk_ecs_entity_name_get(entity);

    if (name && name[0])
    {
      s_append_indent(context->out, 3u);
      x_strbuilder_append(context->out, "name: ");
      s_append_escaped_string(context->out, name);
      x_strbuilder_append_char(context->out, '\n');
    }
  }
#endif

  s_append_indent(context->out, 3u);
  x_strbuilder_append(context->out, "components:\n");

  component_count = ldk_ecs_entity_component_count(entity);
  for (i = 0; i < component_count; ++i)
  {
    u32 component_type = 0;

    if (!ldk_ecs_entity_component_type_at(entity, i, &component_type))
    {
      s_result_error(context->result, "failed to enumerate entity component");
      context->ok = false;
      return false;
    }

    if (!s_write_component(context, entity, component_type, &wrote_any_component))
    {
      context->ok = false;
      return false;
    }
  }

  if (!wrote_any_component)
  {
    s_append_indent(context->out, 4u);
    x_strbuilder_append(context->out, "# no serializable components\n");
  }

  return true;
}

bool ldk_editor_scene_to_tml(
    XStrBuilder *out, LDKGame *game, LDKSceneResult *result)
{
  LDKSceneSaveContext context;

  if (result)
  {
    ldk_scene_result_clear(result);
  }

  if (!out || !game || !game->metadata_count || !game->metadata_get)
  {
    s_result_error(result, "invalid scene serialization arguments");
    return false;
  }

  memset(&context, 0, sizeof(context));
  context.game = game;
  context.result = result;
  context.out = out;
  context.ok = true;

  x_strbuilder_clear(out);

  if (!ldk_ecs_entity_foreach(s_collect_entity_id_callback, &context))
  {
    s_result_error(result, "ECS registries are not available");
    return false;
  }

  if (!context.ok)
  {
    s_map_free(&context.map);
    return false;
  }

  x_strbuilder_append(out, "scene:\n");
  x_strbuilder_append_format(out, "  version: %u\n", LDK_SCENE_TML_VERSION);
  x_strbuilder_append(out, "  entities:\n");

  if (!ldk_ecs_entity_foreach(s_write_entity_callback, &context))
  {
    s_map_free(&context.map);
    s_result_error(result, "ECS registries are not available");
    return false;
  }

  s_map_free(&context.map);

  if (!context.ok)
  {
    return false;
  }

  return true;
}

static bool s_read_entity_headers(const TMLDocument *doc,
    const TMLNode *entities_node, LDKSceneEntityMap *map,
    LDKScenePendingParentList *parents, LDKSceneResult *result)
{
  u32 i = 0;

  for (i = 0; i < entities_node->child_count; ++i)
  {
    const TMLNode *entity_node = tml_node_child_at(doc, entities_node, i);
    i32 scene_id = LDK_SCENE_NULL_ENTITY_ID;
    i32 parent_id = LDK_SCENE_NULL_ENTITY_ID;
    LDKEntity entity = x_handle_null();

    if (!entity_node)
    {
      continue;
    }

    if (!s_node_get_i32(doc, entity_node, "entity", &scene_id) || scene_id < 0)
    {
      s_result_error(result, "entity is missing a valid non-negative scene id");
      return false;
    }

    if (s_map_find_entity_by_id(map, scene_id, &entity))
    {
      s_result_error(result, "duplicate entity scene id");
      return false;
    }

    entity = ldk_ecs_entity_create();
    if (x_handle_is_null(entity))
    {
      s_result_error(result, "failed to create runtime entity");
      return false;
    }

#if defined(_DEBUG) || defined(LDK_EDITOR)
    {
      TMLString name;

      if (tml_node_get_string(doc, entity_node, "name", &name))
      {
        char buffer[LDK_ENTITY_NAME_MAX_LEN];
        u32 copy_size = name.size;

        if (copy_size >= LDK_ENTITY_NAME_MAX_LEN)
        {
          copy_size = LDK_ENTITY_NAME_MAX_LEN - 1u;
        }

        memcpy(buffer, name.data, copy_size);
        buffer[copy_size] = 0;
        ldk_ecs_entity_name_set(entity, buffer);
      }
    }
#endif

    if (!s_map_push(map, entity, scene_id))
    {
      s_result_error(result, "failed to allocate scene entity map");
      return false;
    }

    if (s_node_get_i32(doc, entity_node, "parent", &parent_id))
    {
      if (!s_pending_parent_push(parents, entity, parent_id))
      {
        s_result_error(result, "failed to allocate pending parent list");
        return false;
      }
    }
  }

  return true;
}

static bool s_apply_component_fields(const TMLDocument *doc,
    const TMLNode *fields_node, const LDKSceneEntityMap *map,
    const LDKComponentMeta *meta, void *component, LDKSceneResult *result)
{
  u32 i = 0;

  if (!fields_node)
  {
    return true;
  }

  s_post_processing_scene_migrate(doc, fields_node, meta, component);

  for (i = 0; i < fields_node->entry_count; ++i)
  {
    const TMLEntry *entry = tml_node_entry_at(doc, fields_node, i);
    char field_name[128];
    const LDKComponentFieldMeta *field = NULL;

    if (!entry)
    {
      continue;
    }

    if (entry->name.size >= sizeof(field_name))
    {
      s_result_error(result, "component field name is too long");
      return false;
    }

    memcpy(field_name, entry->name.data, entry->name.size);
    field_name[entry->name.size] = 0;

    const char *effective_name = s_post_processing_scene_field_name(
        doc, fields_node, meta, field_name);
    if (!effective_name)
      continue;
    field = ldk_scene_component_field_find(meta, effective_name);
    if (!field)
    {
      /*
       * Unknown field: tolerate forward/backward metadata differences.
       */
      continue;
    }

    if (!ldk_scene_component_field_is_serializable(meta, field))
    {
      continue;
    }

    if (!s_apply_field_value(doc, entry, map, field, component))
    {
      s_result_error(result, "failed to parse component field");
      return false;
    }
  }

  return true;
}

static bool s_apply_entity_components(const TMLDocument *doc,
    const TMLNode *entities_node, LDKGame *game,
    const LDKSceneEntityMap *map, LDKSceneResult *result)
{
  u32 entity_index = 0;

  for (entity_index = 0; entity_index < entities_node->child_count;
      ++entity_index)
  {
    const TMLNode *entity_node =
        tml_node_child_at(doc, entities_node, entity_index);
    const TMLNode *components_node = NULL;
    LDKEntity entity = x_handle_null();
    i32 scene_id = LDK_SCENE_NULL_ENTITY_ID;
    u32 component_index = 0;

    if (!entity_node)
    {
      continue;
    }

    if (!s_node_get_i32(doc, entity_node, "entity", &scene_id))
    {
      s_result_error(result, "entity is missing scene id");
      return false;
    }

    if (!s_map_find_entity_by_id(map, scene_id, &entity))
    {
      s_result_error(result, "entity id was not created");
      return false;
    }

    components_node = s_node_find_child(doc, entity_node, "components");
    if (!components_node)
    {
      continue;
    }

    for (component_index = 0; component_index < components_node->child_count;
        ++component_index)
    {
      const TMLNode *component_node =
          tml_node_child_at(doc, components_node, component_index);
      const TMLNode *fields_node = NULL;
      const LDKComponentMeta *meta = NULL;
      u32 component_type = 0;
      void *component = NULL;

      if (!component_node)
      {
        continue;
      }

      if (!s_node_get_u32(doc, component_node, "type", &component_type))
      {
        s_result_error(result, "component is missing type");
        return false;
      }

      if (!ldk_component_is_registered(
              ldk_ecs_component_registry_get(), component_type))
      {
        ldk_log_warning("Scene component 0x%08x is not registered. Skipping.\n",
            component_type);
        continue;
      }
      meta = ldk_scene_component_meta_find_by_type(game, component_type);
      if (!meta)
      {
        /*
         * Unknown component type. Tolerate this so old editors can load scenes
         * with newer components without corrupting known data.
         */
        continue;
      }

      if (component_type == LDK_COMPONENT_TYPE_TRANSFORM)
      {
        component = ldk_ecs_component_get(entity, component_type);
      }
      else
      {
        component = ldk_ecs_component_add(entity, component_type, NULL);
      }

      if (!component)
      {
        s_result_error(result, "failed to create component");
        return false;
      }

      const TMLEntry *enabled_entry =
          tml_node_find_entry(doc, component_node, "enabled");
      u8 enabled = 1;
      if (enabled_entry && !tml_entry_get_bool(enabled_entry, &enabled))
      {
        s_result_error(result, "invalid component enabled state");
        return false;
      }
      if (!ldk_ecs_component_enabled_set(entity, component_type, enabled))
      {
        s_result_error(result,
            "invalid component enabled state (Transform must stay enabled)");
        return false;
      }

      fields_node = s_node_find_child(doc, component_node, "fields");
      if (!s_apply_component_fields(
              doc, fields_node, map, meta, component, result))
      {
        return false;
      }
    }
  }

  return true;
}

static bool s_resolve_parent_links(const LDKSceneEntityMap *map,
    const LDKScenePendingParentList *parents, LDKSceneResult *result)
{
  u32 i = 0;

  for (i = 0; i < parents->count; ++i)
  {
    LDKEntity entity = parents->entries[i].entity;
    i32 parent_id = parents->entries[i].parent_id;
    LDKEntity parent = x_handle_null();

    if (parent_id == LDK_SCENE_NULL_ENTITY_ID)
    {
      continue;
    }

    if (parent_id < 0)
    {
      s_result_error(result, "invalid negative parent id");
      return false;
    }

    if (!s_map_find_entity_by_id(map, parent_id, &parent))
    {
      s_result_error(result, "parent id does not resolve to an entity");
      return false;
    }

    if (!ldk_transform_set_parent(entity, parent))
    {
      s_result_error(result, "failed to set entity parent");
      return false;
    }
  }

  return true;
}

bool ldk_editor_scene_from_tml(
    const char *source, LDKGame *game, LDKSceneResult *result)
{
  TMLParseResult parse;
  TMLDocument *doc = NULL;
  const TMLNode *scene_node = NULL;
  const TMLNode *entities_node = NULL;
  LDKSceneEntityMap map;
  LDKScenePendingParentList parents;
  bool ok = false;

  if (result)
  {
    ldk_scene_result_clear(result);
  }

  if (!source || !game || !game->metadata_count || !game->metadata_get)
  {
    s_result_error(result, "invalid scene load arguments");
    return false;
  }

  memset(&map, 0, sizeof(map));
  memset(&parents, 0, sizeof(parents));

  parse = tml_parse(source);
  if (!parse.ok)
  {
    if (result)
    {
      result->ok = false;
      snprintf(result->error, sizeof(result->error),
          "TML parse error at %u:%u: %s", parse.line, parse.column,
          parse.error);
    }

    return false;
  }

  doc = parse.document;
  scene_node = tml_path_find_node(doc, "scene");
  if (!scene_node)
  {
    s_result_error(result, "missing scene root node");
    goto cleanup;
  }

  entities_node = s_node_find_child(doc, scene_node, "entities");
  if (!entities_node)
  {
    s_result_error(result, "missing scene.entities node");
    goto cleanup;
  }

  if (!s_read_entity_headers(doc, entities_node, &map, &parents, result))
  {
    goto cleanup;
  }

  if (!s_apply_entity_components(doc, entities_node, game, &map, result))
  {
    goto cleanup;
  }

  if (!s_resolve_parent_links(&map, &parents, result))
  {
    goto cleanup;
  }

  ok = true;

cleanup:
  s_map_free(&map);
  s_pending_parent_free(&parents);
  tml_document_free(doc);
  return ok;
}

static bool s_file_read_text(const char *path, char **out_text)
{
  FILE *file = NULL;
  long size = 0;
  char *text = NULL;
  size_t read_size = 0;

  if (!path || !out_text)
  {
    return false;
  }

  *out_text = NULL;

  file = fopen(path, "rb");
  if (!file)
  {
    return false;
  }

  fseek(file, 0, SEEK_END);
  size = ftell(file);
  fseek(file, 0, SEEK_SET);

  if (size < 0)
  {
    fclose(file);
    return false;
  }

  text = (char *)malloc((size_t)size + 1u);
  if (!text)
  {
    fclose(file);
    return false;
  }

  read_size = fread(text, 1u, (size_t)size, file);
  fclose(file);

  text[read_size] = 0;
  *out_text = text;
  return true;
}

static bool s_file_write_text(const char *path, const char *text)
{
  FILE *file = NULL;
  size_t len = 0;

  if (!path || !text)
  {
    return false;
  }

  file = fopen(path, "wb");
  if (!file)
  {
    return false;
  }

  len = strlen(text);
  if (fwrite(text, 1u, len, file) != len)
  {
    fclose(file);
    return false;
  }

  fclose(file);
  return true;
}

bool ldk_editor_scene_save_tml_file(
    const char *path, LDKGame *game, LDKSceneResult *result)
{
  XStrBuilder *builder = NULL;
  bool ok = false;

  if (result)
  {
    ldk_scene_result_clear(result);
  }

  if (!path)
  {
    s_result_error(result, "invalid scene save path");
    return false;
  }

  builder = x_strbuilder_create();
  if (!builder)
  {
    s_result_error(result, "failed to create TML string builder");
    return false;
  }

  if (!ldk_editor_scene_to_tml(builder, game, result))
  {
    x_strbuilder_destroy(builder);
    return false;
  }

  ok = s_file_write_text(path, x_strbuilder_to_string(builder));
  x_strbuilder_destroy(builder);

  if (!ok)
  {
    s_result_error(result, "failed to write scene TML file");
    return false;
  }

  return true;
}

bool ldk_editor_scene_load_tml_file(
    const char *path, LDKGame *game, LDKSceneResult *result)
{
  char *text = NULL;
  bool ok = false;

  if (result)
  {
    ldk_scene_result_clear(result);
  }

  if (!path)
  {
    s_result_error(result, "invalid scene load path");
    return false;
  }

  if (!s_file_read_text(path, &text))
  {
    s_result_error(result, "failed to read scene TML file");
    return false;
  }

  ok = ldk_editor_scene_from_tml(text, game, result);
  free(text);
  return ok;
}
