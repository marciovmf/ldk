/* Shared reflected property access for runtime and editor. */
#include <ldk_property.h>
#include <ldk.h>
#include "ldk_engine_internal.h"
#include <ldk_scene.h>
#include <component/ldk_transform.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_keyframe_animation_source.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_system.h>
#include <module/ldk_ecs.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#include <stdlib.h>

const LDKComponentMeta *ldk_property_component_meta(u32 component_type)
{
  const LDKGame *game = ldki_engine_game_metadata_get();
  if (game && game->metadata_count && game->metadata_get)
  {
    u32 count = game->metadata_count();
    for (u32 i = 0; i < count; ++i)
    {
      const LDKComponentMeta *meta = game->metadata_get(i);
      if (meta && ldk_scene_component_meta_runtime_type(meta) == component_type)
        return meta;
    }
  }
  /* Engine components remain animatable when the loaded game supplies its
   * own Comet metadata instead of including the engine metadata. */
  for (u32 i = 0; i < ldk_engine_component_metadata_count(); ++i)
  {
    const LDKComponentMeta *meta = ldk_engine_component_metadata_get(i);
    if (meta && ldk_scene_component_meta_runtime_type(meta) == component_type)
      return meta;
  }
  return NULL;
}

const LDKComponentFieldMeta *ldk_property_field_find(
    u32 component_type, const char *field_name)
{
  const LDKComponentMeta *meta = ldk_property_component_meta(component_type);
  if (!meta || !field_name)
  {
    return NULL;
  }
  for (u32 i = 0; i < meta->field_count; ++i)
  {
    if (strcmp(meta->fields[i].name, field_name) == 0)
    {
      return &meta->fields[i];
    }
  }
  return NULL;
}

bool ldk_property_field_supported(const LDKComponentFieldMeta *field)
{
  if (!field || (field->flags & (LDK_FIELD_FLAG_READONLY | LDK_FIELD_FLAG_RUNTIME)))
  {
    return false;
  }
  switch (field->type)
  {
  case LDK_FIELD_BOOL:
  case LDK_FIELD_I32:
  case LDK_FIELD_U32:
  case LDK_FIELD_U64:
  case LDK_FIELD_FLOAT:
  case LDK_FIELD_VEC2:
  case LDK_FIELD_VEC3:
  case LDK_FIELD_VEC4:
  case LDK_FIELD_QUAT:
  case LDK_FIELD_STRING:
    return true;
  case LDK_FIELD_ENUM:
    return field->enum_meta && field->enum_meta->read && field->enum_meta->write;
  default:
    return false;
  }
}

LDKAssetType ldk_property_asset_type(LDKFieldType type)
{
  switch (type)
  {
  case LDK_FIELD_ASSET_MESH: return LDK_ASSET_TYPE_MESH;
  case LDK_FIELD_ASSET_FONT: return LDK_ASSET_TYPE_FONT;
  case LDK_FIELD_ASSET_IMAGE: return LDK_ASSET_TYPE_IMAGE;
  case LDK_FIELD_ASSET_MATERIAL: return LDK_ASSET_TYPE_MATERIAL;
  case LDK_FIELD_ASSET_SKYBOX: return LDK_ASSET_TYPE_SKYBOX;
  case LDK_FIELD_ASSET_AUDIO: return LDK_ASSET_TYPE_AUDIO;
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION: return LDK_ASSET_TYPE_KEYFRAME_ANIMATION;
  case LDK_FIELD_ASSET_TEXTURE_ATLAS: return LDK_ASSET_TYPE_TEXTURE_ATLAS;
  case LDK_FIELD_ASSET_PREFAB: return LDK_ASSET_TYPE_PREFAB;
  default: return LDK_ASSET_TYPE_NULL;
  }
}

static size_t s_property_field_size(const LDKComponentFieldMeta *field)
{
  if (!field) return 0;
  switch (field->type)
  {
  case LDK_FIELD_BOOL: return sizeof(bool);
  case LDK_FIELD_I32: return sizeof(i32);
  case LDK_FIELD_U32: return sizeof(u32);
  case LDK_FIELD_U64: return sizeof(u64);
  case LDK_FIELD_FLOAT: return sizeof(float);
  case LDK_FIELD_VEC2: return sizeof(Vec2);
  case LDK_FIELD_VEC3: return sizeof(Vec3);
  case LDK_FIELD_VEC4: return sizeof(Vec4);
  case LDK_FIELD_QUAT: return sizeof(Quat);
  case LDK_FIELD_MAT4: return sizeof(Mat4);
  case LDK_FIELD_STRING: return sizeof(XSmallstr);
  case LDK_FIELD_ENTITY: return sizeof(LDKEntity);
  case LDK_FIELD_ENUM:
    return field->enum_meta && field->enum_meta->read && field->enum_meta->write ?
        field->enum_meta->size : 0;
  default: return ldk_property_asset_type(field->type) != LDK_ASSET_TYPE_NULL ?
      sizeof(LDKHandle) : 0;
  }
}

bool ldk_property_field_accessible(const LDKComponentFieldMeta *field, bool write)
{
  return field && s_property_field_size(field) &&
      (!write || !(field->flags & (LDK_FIELD_FLAG_READONLY | LDK_FIELD_FLAG_RUNTIME)));
}

static bool s_property_field_bounds(const LDKComponentFieldMeta *field, size_t size)
{
  size_t field_size = s_property_field_size(field);
  return field_size && field_size <= size && field->offset <= size - field_size;
}

static bool s_property_value_valid(const LDKComponentFieldMeta *field,
    const LDKPropertyValue *value)
{
  if (!ldk_property_field_accessible(field, false) || !value ||
      value->type != field->type)
  {
    return false;
  }
  switch (value->type)
  {
  case LDK_FIELD_FLOAT:
  case LDK_FIELD_VEC2:
  case LDK_FIELD_VEC3:
  case LDK_FIELD_VEC4:
  case LDK_FIELD_QUAT:
    return isfinite(value->vector.x) && isfinite(value->vector.y) &&
        isfinite(value->vector.z) && isfinite(value->vector.w);
  case LDK_FIELD_U32:
    return value->integer >= 0 && value->integer <= UINT32_MAX;
  case LDK_FIELD_I32:
    return value->integer >= INT32_MIN && value->integer <= INT32_MAX;
  case LDK_FIELD_BOOL:
    return value->integer == 0 || value->integer == 1;
  case LDK_FIELD_STRING:
    return value->string.length <= X_SMALLSTR_MAX_LENGTH &&
        value->string.buf[value->string.length] == 0 &&
        strlen(value->string.buf) == value->string.length;
  case LDK_FIELD_MAT4:
  {
    float elements[16];
    memcpy(elements, &value->matrix, sizeof(elements));
    for (u32 i = 0; i < 16u; ++i) if (!isfinite(elements[i])) return false;
    return true;
  }
  default:
    return true;
  }
}

static bool s_property_read(const void *component, size_t size,
    const LDKComponentFieldMeta *field, LDKPropertyValue *out)
{
  if (!out || !component || !ldk_property_field_accessible(field, false) ||
      !s_property_field_bounds(field, size)) return false;
  const char *p = (const char *)component + field->offset;
  LDKPropertyValue v = {0};
  v.type = field->type;
  switch (field->type)
  {
  case LDK_FIELD_BOOL: v.integer = *(const bool *)p; break;
  case LDK_FIELD_I32: v.integer = *(const i32 *)p; break;
  case LDK_FIELD_U32: v.integer = *(const u32 *)p; break;
  case LDK_FIELD_U64: v.integer = (i64)*(const u64 *)p; break;
  case LDK_FIELD_ENUM: v.integer = field->enum_meta->read(p); break;
  case LDK_FIELD_FLOAT: v.vector.x = *(const float *)p; break;
  case LDK_FIELD_VEC2:
  {
    const Vec2 *vec = (const Vec2 *)p;
    v.vector.x = vec->x;
    v.vector.y = vec->y;
    break;
  }
  case LDK_FIELD_VEC3:
  {
    const Vec3 *vec = (const Vec3 *)p;
    v.vector.x = vec->x;
    v.vector.y = vec->y;
    v.vector.z = vec->z;
    break;
  }
  case LDK_FIELD_VEC4: v.vector = *(const Vec4 *)p; break;
  case LDK_FIELD_QUAT:
  {
    const Quat *q = (const Quat *)p;
    v.vector = vec4_make(q->x, q->y, q->z, q->w);
    break;
  }
  case LDK_FIELD_STRING: v.string = *(const XSmallstr *)p; break;
  case LDK_FIELD_MAT4: memcpy(&v.matrix, p, sizeof(v.matrix)); break;
  case LDK_FIELD_ENTITY: memcpy(&v.handle, p, sizeof(v.handle)); break;
  default:
    if (ldk_property_asset_type(field->type) == LDK_ASSET_TYPE_NULL) return false;
    memcpy(&v.handle, p, sizeof(v.handle)); break;
  }
  if (!s_property_value_valid(field, &v))
  {
    return false;
  }
  *out = v;
  return true;
}


static bool s_property_component_size_matches(const LDKComponentMeta *meta, u32 component_type)
{
  LDKComponentRegistry *registry = ldk_ecs_component_registry_get();
  LDKComponentDesc desc;
  return meta && registry && ldk_component_desc_get(registry, component_type, &desc) &&
      desc.entry_size == meta->size;
}

bool ldk_property_get(LDKEntity entity, u32 component_type,
    const char *field_name, LDKPropertyValue *out)
{
  const LDKComponentMeta *meta = ldk_property_component_meta(component_type);
  return s_property_component_size_matches(meta, component_type) &&
      s_property_read(ldk_ecs_component_get_const(entity, component_type),
      meta->size, ldk_property_field_find(component_type, field_name), out);
}

typedef struct LDKPropertyWriter
{
  u32 component_type;
  char field_name[96];
  LDKPropertyWriterFn callback;
  void *user;
} LDKPropertyWriter;

static LDKPropertyWriter *s_property_writers;
static u32 s_property_writer_count;

bool ldk_property_writer_register(u32 component_type,
    const char *field_name, LDKPropertyWriterFn callback, void *user)
{
  if (!callback || !field_name || !field_name[0] ||
      strlen(field_name) >= sizeof(s_property_writers[0].field_name) ||
      !ldk_property_field_accessible(
          ldk_property_field_find(component_type, field_name), true))
  {
    return false;
  }
  for (u32 i = 0; i < s_property_writer_count; ++i)
  {
    LDKPropertyWriter *w = &s_property_writers[i];
    if (w->component_type == component_type &&
        strcmp(w->field_name, field_name) == 0)
    {
      w->callback = callback;
      w->user = user;
      return true;
    }
  }
  if (s_property_writer_count == UINT32_MAX ||
      (size_t)(s_property_writer_count + 1u) >
          SIZE_MAX / sizeof(*s_property_writers))
  {
    return false;
  }
  void *memory = realloc(s_property_writers,
      (s_property_writer_count + 1u) * sizeof(*s_property_writers));
  if (!memory)
  {
    return false;
  }
  s_property_writers = memory;
  LDKPropertyWriter *w = &s_property_writers[s_property_writer_count++];
  *w = (LDKPropertyWriter){0};
  w->component_type = component_type;
  memcpy(w->field_name, field_name, strlen(field_name) + 1);
  w->callback = callback;
  w->user = user;
  return true;
}

void ldk_property_writers_clear(void)
{
  free(s_property_writers);
  s_property_writers = NULL;
  s_property_writer_count = 0;
}

static bool s_property_write_valid(const LDKComponentFieldMeta *field,
    const LDKPropertyValue *value)
{
  if (!ldk_property_field_accessible(field, true) || !s_property_value_valid(field, value)) return false;
  LDKAssetType asset_type = ldk_property_asset_type(field->type);
  if (asset_type != LDK_ASSET_TYPE_NULL && !x_handle_is_null(value->handle))
  {
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    const LDKAssetInfo *info = assets ? ldk_asset_get_info_const(assets,
        (LDKAssetHandle){value->handle}) : NULL;
    if (!info || info->type != asset_type) return false;
  }
  if (field->type == LDK_FIELD_ENTITY && !x_handle_is_null(value->handle) &&
      !ldk_ecs_entity_is_alive(value->handle)) return false;
  return true;
}

static bool s_property_write(void *component, const LDKComponentFieldMeta *field,
    const LDKPropertyValue *value)
{
  char *p = (char *)component + field->offset;
  switch (value->type)
  {
  case LDK_FIELD_BOOL: *(bool *)p = value->integer != 0; break;
  case LDK_FIELD_I32: *(i32 *)p = (i32)value->integer; break;
  case LDK_FIELD_U32: *(u32 *)p = (u32)value->integer; break;
  case LDK_FIELD_U64: *(u64 *)p = (u64)value->integer; break;
  case LDK_FIELD_ENUM: field->enum_meta->write(p, value->integer); break;
  case LDK_FIELD_FLOAT: *(float *)p = value->vector.x; break;
  case LDK_FIELD_VEC2: *(Vec2 *)p = vec2_make(value->vector.x, value->vector.y); break;
  case LDK_FIELD_VEC3: *(Vec3 *)p = vec3_make(value->vector.x,
      value->vector.y, value->vector.z); break;
  case LDK_FIELD_VEC4: *(Vec4 *)p = value->vector; break;
  case LDK_FIELD_QUAT: *(Quat *)p = quat_make(value->vector.x,
      value->vector.y, value->vector.z, value->vector.w); break;
  case LDK_FIELD_STRING: *(XSmallstr *)p = value->string; break;
  case LDK_FIELD_MAT4: memcpy(p, &value->matrix, sizeof(value->matrix)); break;
  case LDK_FIELD_ENTITY: memcpy(p, &value->handle, sizeof(value->handle)); break;
  default:
    if (ldk_property_asset_type(value->type) == LDK_ASSET_TYPE_NULL) return false;
    memcpy(p, &value->handle, sizeof(value->handle)); break;
  }
  return true;
}


bool ldk_property_set(LDKEntity entity, u32 component_type,
    const char *field_name, const LDKPropertyValue *value)
{
  const LDKComponentFieldMeta *field =
      ldk_property_field_find(component_type, field_name);
  const LDKComponentMeta *meta = ldk_property_component_meta(component_type);
  if (!s_property_component_size_matches(meta, component_type)) return false;
  void *component = ldk_ecs_component_get(entity, component_type);
  if (!component || !s_property_write_valid(field, value) ||
      !s_property_field_bounds(field, meta->size))
  {
    return false;
  }
  /* Step tracks should not repeatedly trigger setters or component
   * callbacks when the discrete value has not changed. */
  LDKPropertyValue previous;
  if (ldk_property_get(entity, component_type, field_name, &previous))
  {
    bool equal = false;
    switch (value->type)
    {
    case LDK_FIELD_BOOL:
    case LDK_FIELD_I32:
    case LDK_FIELD_U32:
    case LDK_FIELD_U64:
    case LDK_FIELD_ENUM:
      equal = previous.integer == value->integer;
      break;
    case LDK_FIELD_STRING:
      equal = previous.string.length == value->string.length &&
          memcmp(previous.string.buf, value->string.buf,
              previous.string.length + 1) == 0;
      break;
    case LDK_FIELD_FLOAT:
      equal = previous.vector.x == value->vector.x;
      break;
    case LDK_FIELD_VEC2:
      equal = previous.vector.x == value->vector.x &&
          previous.vector.y == value->vector.y;
      break;
    case LDK_FIELD_VEC3:
      equal = previous.vector.x == value->vector.x &&
          previous.vector.y == value->vector.y &&
          previous.vector.z == value->vector.z;
      break;
    case LDK_FIELD_VEC4:
    case LDK_FIELD_QUAT:
      equal = previous.vector.x == value->vector.x &&
          previous.vector.y == value->vector.y &&
          previous.vector.z == value->vector.z &&
          previous.vector.w == value->vector.w;
      break;
    case LDK_FIELD_MAT4:
      equal = memcmp(&previous.matrix, &value->matrix, sizeof(value->matrix)) == 0;
      break;
    default:
      if (value->type == LDK_FIELD_ENTITY ||
          ldk_property_asset_type(value->type) != LDK_ASSET_TYPE_NULL)
        equal = previous.handle.index == value->handle.index &&
            previous.handle.version == value->handle.version;
      break;
    }
    if (equal)
    {
      return true;
    }
  }
  for (u32 i = 0; i < s_property_writer_count; ++i)
  {
    LDKPropertyWriter *w = &s_property_writers[i];
    if (w->component_type == component_type &&
        strcmp(w->field_name, field_name) == 0)
    {
      return w->callback(entity, value, w->user);
    }
  }
  if (component_type == LDK_COMPONENT_TYPE_TRANSFORM)
  {
    if (strcmp(field->name, "local_position") == 0 &&
        value->type == LDK_FIELD_VEC3)
    {
      return ldk_transform_set_local_position(entity,
          vec3_make(value->vector.x, value->vector.y, value->vector.z));
    }
    if (strcmp(field->name, "local_scale") == 0 &&
        value->type == LDK_FIELD_VEC3)
    {
      return ldk_transform_set_local_scale(entity,
          vec3_make(value->vector.x, value->vector.y, value->vector.z));
    }
    if (strcmp(field->name, "local_rotation") == 0 &&
        value->type == LDK_FIELD_QUAT)
    {
      return ldk_transform_set_local_rotation(entity, quat_norm(quat_make(
          value->vector.x, value->vector.y, value->vector.z,
          value->vector.w)));
    }
  }
  if (component_type == LDK_COMPONENT_TYPE_TRANSFORM && !strcmp(field->name, "flags")) return false;
  if (component_type == LDK_COMPONENT_TYPE_MESH_SOURCE)
  {
    LDKMeshSource *mesh = component;
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    if (!strcmp(field->name, "source_asset"))
      return assets && ldk_mesh_source_set_data(mesh, (LDKAssetMesh){value->handle}) &&
          ldk_mesh_source_materials_sync(mesh, assets);
    if (!strcmp(field->name, "mesh_index"))
      return assets && ldk_mesh_source_set_mesh_index(mesh, assets, (u32)value->integer);
  }
  if (component_type == LDK_COMPONENT_TYPE_KEYFRAME_ANIMATION_SOURCE &&
      !strcmp(field->name, "current_animation"))
    return ldk_keyframe_animation_source_set_current(entity, (i32)value->integer);
  return s_property_write(component, field, value);
}

static const LDKSystemMeta *s_property_system_meta(u64 id)
{
  const LDKGame *game = ldki_engine_game_metadata_get();
  if (game && game->system_metadata_count && game->system_metadata_get)
    for (u32 i = 0; i < game->system_metadata_count(); ++i)
    {
      const LDKSystemMeta *meta = game->system_metadata_get(i);
      if (meta && meta->id == id) return meta;
    }
  for (u32 i = 0; i < ldk_engine_system_metadata_count(); ++i)
  {
    const LDKSystemMeta *meta = ldk_engine_system_metadata_get(i);
    if (meta && meta->id == id) return meta;
  }
  return NULL;
}

static const LDKComponentFieldMeta *s_property_system_field(const LDKSystemMeta *meta,
    const char *name)
{
  if (meta && name)
    for (u32 i = 0; i < meta->field_count; ++i)
      if (!strcmp(meta->fields[i].name, name)) return &meta->fields[i];
  return NULL;
}

static void *s_property_system_data(const LDKSystemMeta *meta)
{
  LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
  LDKSystemDesc desc;
  return meta && registry && ldk_system_registry_find_by_id(registry, meta->id, &desc) &&
      desc.data_size == meta->size ? ldk_system_registry_system_data_get(registry, meta->id) : NULL;
}

bool ldk_property_system_get(u64 system_id, const char *field_name, LDKPropertyValue *out)
{
  const LDKSystemMeta *meta = s_property_system_meta(system_id);
  return meta && s_property_read(s_property_system_data(meta), meta->size,
      s_property_system_field(meta, field_name), out);
}

bool ldk_property_system_set(u64 system_id, const char *field_name, const LDKPropertyValue *value)
{
  const LDKSystemMeta *meta = s_property_system_meta(system_id);
  const LDKComponentFieldMeta *field = s_property_system_field(meta, field_name);
  void *data = s_property_system_data(meta);
  if (!data || !s_property_write_valid(field, value) || !s_property_field_bounds(field, meta->size)) return false;
  for (u32 i = 0; i < meta->field_count; ++i)
    if (meta->fields[i].array_meta && meta->fields[i].array_meta->limit_field &&
        !strcmp(meta->fields[i].array_meta->limit_field, field_name)) return false;
  return s_property_write(data, field, value);
}

bool ldk_property_interpolate(const LDKComponentFieldMeta *field,
    const LDKPropertyValue *a, const LDKPropertyValue *b,
    float alpha, LDKPropertyValue *out)
{
  if (!out || !ldk_property_field_supported(field) || !s_property_value_valid(field, a) ||
      !s_property_value_valid(field, b) || !isfinite(alpha))
  {
    return false;
  }
  alpha = fmaxf(0.0f, fminf(1.0f, alpha));
  *out = *a;
  if (a->type == LDK_FIELD_FLOAT || a->type == LDK_FIELD_VEC2 ||
      a->type == LDK_FIELD_VEC3 || a->type == LDK_FIELD_VEC4)
  {
    out->vector = vec4_lerp(a->vector, b->vector, alpha);
  }
  else if (a->type == LDK_FIELD_QUAT)
  {
    Quat qa = quat_make(a->vector.x, a->vector.y, a->vector.z, a->vector.w);
    Quat qb = quat_make(b->vector.x, b->vector.y, b->vector.z, b->vector.w);
    float dot = qa.x * qb.x + qa.y * qb.y + qa.z * qb.z + qa.w * qb.w;
    if (dot < 0.0f)
    {
      qb = quat_make(-qb.x, -qb.y, -qb.z, -qb.w);
    }
    Quat q = quat_norm(quat_make(qa.x + (qb.x - qa.x) * alpha,
        qa.y + (qb.y - qa.y) * alpha,
        qa.z + (qb.z - qa.z) * alpha,
        qa.w + (qb.w - qa.w) * alpha));
    out->vector = vec4_make(q.x, q.y, q.z, q.w);
  }
  else if (a->type == LDK_FIELD_U32 && field->widget == LDK_FIELD_WIDGET_COLOR)
  {
    u32 ca = (u32)a->integer;
    u32 cb = (u32)b->integer;
    u32 result = 0;
    for (u32 i = 0; i < 4; ++i)
    {
      u32 shift = i * 8;
      float va = (float)((ca >> shift) & 255u);
      float vb = (float)((cb >> shift) & 255u);
      result |= (u32)lroundf(va + (vb - va) * alpha) << shift;
    }
    out->integer = result;
  }
  else if ((a->type == LDK_FIELD_I32 || a->type == LDK_FIELD_U32) &&
      field->widget != LDK_FIELD_WIDGET_ATLAS_REGION)
  {
    double delta = (double)b->integer - (double)a->integer;
    out->integer = (i64)llround((double)a->integer + delta * alpha);
  }
  else if (alpha >= 1.0f)
  {
    *out = *b;
  }
  return true;
}
