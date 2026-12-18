/* Property callables use the same pin and execution model as native functions,
 * but are bound to existing Comet fields, not generated C entry points. */
#include <ldk_script.h>
#include <component/ldk_transform.h>
#include <ldk.h>
#include "ldk_engine_internal.h"
#include "ldk_script_runtime.h"
#include <string.h>
#include <ldk_property.h>
#include <ldk_scene.h>
#include <module/ldk_ecs.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_audio.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>

typedef struct LDKScriptPropertyCallable
{
  LDKFunctionMeta meta;
  char name[LDK_FUNCTION_NAME_CAPACITY];
  char category[64];
  const LDKComponentFieldMeta *field;
  const char *owner;
  u32 component_type;
  u64 system_id;
  LDKFieldType asset_type;
  bool setter;
  bool conversion;
} LDKScriptPropertyCallable;

static LDKScriptPropertyCallable *s_property_catalog;
static u32 s_property_catalog_count;
static u32 s_property_catalog_capacity;
static bool s_property_catalog_ready;

void ldki_script_property_catalog_clear(void)
{
  free(s_property_catalog);
  s_property_catalog = NULL;
  s_property_catalog_count = 0;
  s_property_catalog_capacity = 0;
  s_property_catalog_ready = false;
}

static u32 s_property_signature(const char *name, LDKFieldType type, const char *enum_name)
{
  u32 hash = 2166136261u;
  for (const char *p = name; *p; ++p) hash = (hash ^ (u8)*p) * 16777619u;
  hash = (hash ^ (u32)type) * 16777619u;
  if (enum_name)
    for (const char *p = enum_name; *p; ++p) hash = (hash ^ (u8)*p) * 16777619u;
  return hash ? hash : 1u;
}

static bool s_property_catalog_append(const LDKScriptPropertyCallable *entry)
{
  for (u32 i = 0; i < s_property_catalog_count; ++i)
    if (!strcmp(s_property_catalog[i].name, entry->name)) return true;
  if (s_property_catalog_count == s_property_catalog_capacity)
  {
    if (s_property_catalog_capacity > UINT32_MAX / 2u) return false;
    u32 capacity = s_property_catalog_capacity ? s_property_catalog_capacity * 2u : 64u;
    if ((size_t)capacity > SIZE_MAX / sizeof(*s_property_catalog)) return false;
    void *memory = realloc(s_property_catalog, (size_t)capacity * sizeof(*s_property_catalog));
    if (!memory) return false;
    s_property_catalog = memory;
    s_property_catalog_capacity = capacity;
  }
  s_property_catalog[s_property_catalog_count++] = *entry;
  return true;
}

static bool s_property_catalog_fields(const char *name, const LDKComponentFieldMeta *fields,
    u32 count, u32 component_type, u64 system_id)
{
  if (!name || !fields || (!component_type && !system_id)) return true;
  for (u32 i = 0; i < count; ++i)
  {
    const LDKComponentFieldMeta *field = &fields[i];
    if (!field->name || !ldk_property_field_accessible(field, false)) continue;
    bool writable = ldk_property_field_accessible(field, true);
    /* Do not expose internal Transform flags or array capacity controls. */
    if (component_type == LDK_COMPONENT_TYPE_TRANSFORM && !strcmp(field->name, "flags")) writable = false;
    for (u32 j = 0; j < count; ++j)
      if (fields[j].array_meta && fields[j].array_meta->limit_field &&
          !strcmp(fields[j].array_meta->limit_field, field->name)) writable = false;
    LDKTypeRef type = field->type == LDK_FIELD_ENUM ? LDK_FIELD_STRING : field->type;
    for (u32 set = 0; set <= (u32)writable; ++set)
    {
      LDKScriptPropertyCallable entry = {0};
      int n = snprintf(entry.name, sizeof(entry.name), "%s %s.%s (%s)",
          set ? "Set" : "Get", name, field->name, component_type ? "Component" : "System");
      int c = snprintf(entry.category, sizeof(entry.category), "%s: %s",
          component_type ? "Component" : "System", name);
      if (n < 0 || (size_t)n >= sizeof(entry.name) || c < 0 || (size_t)c >= sizeof(entry.category)) continue;
      entry.field = field;
      entry.owner = name;
      entry.component_type = component_type;
      entry.system_id = system_id;
      entry.setter = set != 0;
      entry.meta.signature = s_property_signature(entry.name, field->type,
          field->enum_meta ? field->enum_meta->name : NULL);
      entry.meta.return_type = set ? LDK_FIELD_BOOL : type;
      /* Reads observe mutable state, so they also have execution pins. */
      if (component_type)
        entry.meta.parameters[entry.meta.parameter_count++] = (LDKFunctionParameter){"Entity", LDK_FIELD_ENTITY};
      if (set)
        entry.meta.parameters[entry.meta.parameter_count++] = (LDKFunctionParameter){
            field->type == LDK_FIELD_ENUM ? "Enum name" : "Value", type};
      if (!s_property_catalog_append(&entry)) return false;
    }
  }
  return true;
}

static bool s_property_catalog_build(void)
{
  if (s_property_catalog_ready) return true;
  const LDKGame *game = ldki_engine_game_metadata_get();
  for (u32 pass = 0; pass < 2; ++pass)
  {
    u32 count = pass ? ldk_engine_component_metadata_count() :
        game && game->metadata_count && game->metadata_get ? game->metadata_count() : 0;
    for (u32 i = 0; i < count; ++i)
    {
      const LDKComponentMeta *meta = pass ? ldk_engine_component_metadata_get(i) : game->metadata_get(i);
      if (!meta) continue;
      u32 type = ldk_scene_component_meta_runtime_type(meta);
      /* Match the same precedence as ldk_property_component_meta(). */
      if (ldk_property_component_meta(type) != meta) continue;
      if (!s_property_catalog_fields(meta->name, meta->fields, meta->field_count, type, 0)) goto fail;
    }
    count = pass ? ldk_engine_system_metadata_count() :
        game && game->system_metadata_count && game->system_metadata_get ? game->system_metadata_count() : 0;
    for (u32 i = 0; i < count; ++i)
    {
      const LDKSystemMeta *meta = pass ? ldk_engine_system_metadata_get(i) : game->system_metadata_get(i);
      if (!meta || !meta->size) continue;
      if (pass && game && game->system_metadata_count && game->system_metadata_get)
      {
        bool overridden = false;
        for (u32 j = 0; j < game->system_metadata_count(); ++j)
        {
          const LDKSystemMeta *other = game->system_metadata_get(j);
          if (other && other->id == meta->id) { overridden = true; break; }
        }
        if (overridden) continue;
      }
      if (!s_property_catalog_fields(meta->name, meta->fields, meta->field_count, 0, meta->id)) goto fail;
    }
  }
  static const struct { LDKFieldType type; const char *name; } assets[] = {
      {LDK_FIELD_ASSET_PREFAB, "Prefab"}, {LDK_FIELD_ASSET_FONT, "Font"},
      {LDK_FIELD_ASSET_IMAGE, "Image"}, {LDK_FIELD_ASSET_TEXTURE_ATLAS, "TextureAtlas"},
      {LDK_FIELD_ASSET_AUDIO, "Audio"}, {LDK_FIELD_ASSET_KEYFRAME_ANIMATION, "KeyframeAnimation"},
      {LDK_FIELD_ASSET_MESH, "Mesh"}, {LDK_FIELD_ASSET_MATERIAL, "Material"},
      {LDK_FIELD_ASSET_SKYBOX, "Skybox"}};
  for (u32 i = 0; i < sizeof(assets) / sizeof(assets[0]); ++i)
  {
    LDKScriptPropertyCallable entry = {0};
    snprintf(entry.name, sizeof(entry.name), "%s to String (Asset Path)", assets[i].name);
    snprintf(entry.category, sizeof(entry.category), "Conversions");
    entry.conversion = true;
    entry.asset_type = assets[i].type;
    entry.meta.signature = s_property_signature(entry.name, entry.asset_type, NULL);
    entry.meta.return_type = LDK_FIELD_BOOL;
    entry.meta.parameter_count = 1;
    entry.meta.parameters[0] = (LDKFunctionParameter){"Asset", entry.asset_type};
    entry.meta.output_count = 1;
    entry.meta.outputs[0] = (LDKFunctionParameter){"Path", LDK_FIELD_STRING};
    if (!s_property_catalog_append(&entry)) goto fail;
  }
  for (u32 i = 0; i < s_property_catalog_count; ++i)
  {
    s_property_catalog[i].meta.name = s_property_catalog[i].name;
    s_property_catalog[i].meta.category = s_property_catalog[i].category;
  }
  s_property_catalog_ready = true;
  return true;
fail:
  ldki_script_property_catalog_clear();
  return false;
}

u32 ldk_script_callable_count(void)
{
  return ldk_function_metadata_count() + (s_property_catalog_build() ? s_property_catalog_count : 0);
}

const LDKFunctionMeta *ldk_script_callable_get(u32 index)
{
  u32 count = ldk_function_metadata_count();
  if (index < count) return ldk_function_metadata_get(index);
  return s_property_catalog_build() && index - count < s_property_catalog_count ?
      &s_property_catalog[index - count].meta : NULL;
}

const LDKFunctionMeta *ldk_script_callable_find(const char *name)
{
  const LDKFunctionMeta *native = ldk_function_metadata_find(name);
  if (native || !name || !s_property_catalog_build()) return native;
  for (u32 i = 0; i < s_property_catalog_count; ++i)
    if (!strcmp(s_property_catalog[i].name, name)) return &s_property_catalog[i].meta;
  return NULL;
}

static const LDKScriptPropertyCallable *s_callable_entry(const LDKFunctionMeta *meta)
{
  if (!meta || meta->invoke || !s_property_catalog_build()) return NULL;
  for (u32 i = 0; i < s_property_catalog_count; ++i)
    if (&s_property_catalog[i].meta == meta) return &s_property_catalog[i];
  return NULL;
}

LDKScriptCallableKind ldk_script_callable_kind(const LDKFunctionMeta *meta)
{
  const LDKScriptPropertyCallable *entry = s_callable_entry(meta);
  if (!entry) return LDK_SCRIPT_CALLABLE_NATIVE;
  if (entry->conversion) return LDK_SCRIPT_CALLABLE_ASSET_PATH;
  if (entry->component_type)
    return entry->setter ? LDK_SCRIPT_CALLABLE_COMPONENT_SET : LDK_SCRIPT_CALLABLE_COMPONENT_GET;
  return entry->setter ? LDK_SCRIPT_CALLABLE_SYSTEM_SET : LDK_SCRIPT_CALLABLE_SYSTEM_GET;
}

const LDKComponentFieldMeta *ldk_script_callable_field(const LDKFunctionMeta *meta)
{
  const LDKScriptPropertyCallable *entry = s_callable_entry(meta);
  return entry ? entry->field : NULL;
}

const char *ldk_script_callable_owner(const LDKFunctionMeta *meta)
{
  const LDKScriptPropertyCallable *entry = s_callable_entry(meta);
  return entry ? entry->owner : NULL;
}

static bool s_script_asset_handle(const LDKFunctionValue *v, LDKHandle *out)
{
  switch (v->type)
  {
  case LDK_FIELD_ASSET_PREFAB: *out = v->prefab.h; break;
  case LDK_FIELD_ASSET_FONT: *out = v->font.h; break;
  case LDK_FIELD_ASSET_IMAGE: *out = v->image.h; break;
  case LDK_FIELD_ASSET_TEXTURE_ATLAS: *out = v->atlas.h; break;
  case LDK_FIELD_ASSET_AUDIO: *out = v->audio.h; break;
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION: *out = v->animation.h; break;
  case LDK_FIELD_ASSET_MESH: *out = v->mesh.h; break;
  case LDK_FIELD_ASSET_MATERIAL: *out = v->material.h; break;
  case LDK_FIELD_ASSET_SKYBOX: *out = v->skybox.h; break;
  default: return false;
  }
  return true;
}

static bool s_property_from_argument(const LDKComponentFieldMeta *field,
    const LDKFunctionValue *in, LDKPropertyValue *out)
{
  *out = (LDKPropertyValue){.type = field->type};
  if (field->type == LDK_FIELD_ENUM)
  {
    if (in->type != LDK_FIELD_STRING || !field->enum_meta) return false;
    for (u32 i = 0; i < field->enum_meta->count; ++i)
    {
      const LDKEnumOption *option = &field->enum_meta->options[i];
      if (!strcmp(in->string, option->name)) { out->integer = option->value; return true; }
    }
    return false;
  }
  if (in->type != field->type) return false;
  switch (in->type)
  {
  case LDK_FIELD_BOOL: out->integer = in->boolean; break;
  case LDK_FIELD_I32: out->integer = in->int32; break;
  case LDK_FIELD_U32: out->integer = in->uint32; break;
  case LDK_FIELD_U64: memcpy(&out->integer, &in->uint64, sizeof(u64)); break;
  case LDK_FIELD_FLOAT: out->vector.x = in->f32; break;
  case LDK_FIELD_VEC2: out->vector = vec4_make(in->vec2.x, in->vec2.y, 0, 0); break;
  case LDK_FIELD_VEC3: out->vector = vec4_make(in->vec3.x, in->vec3.y, in->vec3.z, 0); break;
  case LDK_FIELD_VEC4: out->vector = in->vec4; break;
  case LDK_FIELD_QUAT: out->vector = vec4_make(in->quat.x, in->quat.y, in->quat.z, in->quat.w); break;
  case LDK_FIELD_MAT4: out->matrix = in->mat4; break;
  case LDK_FIELD_ENTITY: out->handle = in->entity; break;
  case LDK_FIELD_STRING:
  {
    size_t n = strlen(in->string);
    if (n > X_SMALLSTR_MAX_LENGTH) return false;
    memcpy(out->string.buf, in->string, n + 1u);
    out->string.length = n;
    break;
  }
  default: return s_script_asset_handle(in, &out->handle);
  }
  return true;
}

static bool s_property_to_result(const LDKComponentFieldMeta *field,
    const LDKPropertyValue *in, LDKFunctionValue *out)
{
  *out = (LDKFunctionValue){.type = in->type};
  switch (in->type)
  {
  case LDK_FIELD_ENUM:
    out->type = LDK_FIELD_STRING;
    for (u32 i = 0; i < field->enum_meta->count; ++i)
    {
      const LDKEnumOption *option = &field->enum_meta->options[i];
      if (option->value == in->integer)
      {
        out->string = option->name;
        return true;
      }
    }
    return false;
  case LDK_FIELD_BOOL: out->boolean = in->integer != 0; break;
  case LDK_FIELD_I32: out->int32 = (i32)in->integer; break;
  case LDK_FIELD_U32: out->uint32 = (u32)in->integer; break;
  case LDK_FIELD_U64: memcpy(&out->uint64, &in->integer, sizeof(u64)); break;
  case LDK_FIELD_FLOAT: out->f32 = in->vector.x; break;
  case LDK_FIELD_VEC2: out->vec2 = vec2_make(in->vector.x, in->vector.y); break;
  case LDK_FIELD_VEC3: out->vec3 = vec3_make(in->vector.x, in->vector.y, in->vector.z); break;
  case LDK_FIELD_VEC4: out->vec4 = in->vector; break;
  case LDK_FIELD_QUAT: out->quat = quat_make(in->vector.x, in->vector.y, in->vector.z, in->vector.w); break;
  case LDK_FIELD_MAT4: out->mat4 = in->matrix; break;
  case LDK_FIELD_ENTITY: out->entity = in->handle; break;
  case LDK_FIELD_STRING:
    if (in->string.length >= sizeof(in->string.buf) || in->string.buf[in->string.length])
      return false;
    out->string = ldki_script_string_copy(in->string.buf);
    return out->string != NULL;
  case LDK_FIELD_ASSET_PREFAB: out->prefab.h = in->handle; break;
  case LDK_FIELD_ASSET_FONT: out->font.h = in->handle; break;
  case LDK_FIELD_ASSET_IMAGE: out->image.h = in->handle; break;
  case LDK_FIELD_ASSET_TEXTURE_ATLAS: out->atlas.h = in->handle; break;
  case LDK_FIELD_ASSET_AUDIO: out->audio.h = in->handle; break;
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION: out->animation.h = in->handle; break;
  case LDK_FIELD_ASSET_MESH: out->mesh.h = in->handle; break;
  case LDK_FIELD_ASSET_MATERIAL: out->material.h = in->handle; break;
  case LDK_FIELD_ASSET_SKYBOX: out->skybox.h = in->handle; break;
  default: return false;
  }
  return true;
}

bool ldki_script_callable_invoke(const LDKFunctionMeta *meta, const LDKFunctionValue *args,
    LDKFunctionValue *out)
{
  if (!meta || !out) return false;
  if (meta->invoke)
    return ldk_function_invoke_outputs(meta, args, meta->parameter_count, out, LDK_FUNCTION_OUTPUT_CAPACITY);
  if (!s_property_catalog_build()) return false;
  const LDKScriptPropertyCallable *entry = NULL;
  for (u32 i = 0; i < s_property_catalog_count; ++i)
    if (&s_property_catalog[i].meta == meta) { entry = &s_property_catalog[i]; break; }
  if (!entry || (meta->parameter_count && !args)) return false;
  for (u32 i = 0; i < meta->parameter_count; ++i)
    if (args[i].type != meta->parameters[i].type ||
        (args[i].type == LDK_FIELD_STRING && !args[i].string)) return false;
  if (entry->conversion)
  {
    LDKHandle handle;
    if (!s_script_asset_handle(args, &handle)) return false;
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    const LDKAssetInfo *info = assets && !x_handle_is_null(handle) ?
        ldk_asset_get_info_const(assets, (LDKAssetHandle){handle}) : NULL;
    out[0] = (LDKFunctionValue){.type = LDK_FIELD_BOOL};
    out[1] = (LDKFunctionValue){.type = LDK_FIELD_STRING, .string = ""};
    if (info && info->type == ldk_property_asset_type(entry->asset_type) &&
        info->asset_path.length && info->asset_path.length < sizeof(info->asset_path.buf) &&
        info->asset_path.buf[info->asset_path.length] == 0)
    {
      out[1].string = ldki_script_string_copy(info->asset_path.buf);
      if (!out[1].string) return false;
      out[0].boolean = true;
    }
    return true;
  }
  LDKEntity entity = entry->component_type ? args[0].entity : x_handle_null();
  LDKPropertyValue value;
  if (entry->setter)
  {
    out[0] = (LDKFunctionValue){.type = LDK_FIELD_BOOL};
    if (!s_property_from_argument(entry->field, &args[entry->component_type ? 1 : 0], &value)) return true;
    out[0].boolean = entry->component_type ?
        ldk_property_set(entity, entry->component_type, entry->field->name, &value) :
        ldk_property_system_set(entry->system_id, entry->field->name, &value);
    return true;
  }
  bool ok = entry->component_type ? ldk_property_get(entity, entry->component_type, entry->field->name, &value) :
      ldk_property_system_get(entry->system_id, entry->field->name, &value);
  return ok && s_property_to_result(entry->field, &value, out);
}

/* Input adapters take persistent identifiers as strings, just like reflected
 * enum properties. The key list comes from ldk_os.h, not platform literals. */
static const LDKEnumOption s_script_key_options[] = {
#define X(key, label, value) {#key, label, key},
  LDK_KEYBOARD_KEYCODES
#undef X
};
static const LDKEnumOption s_script_button_options[] = {
  {"LDK_MOUSE_BUTTON_LEFT", "Left", LDK_MOUSE_BUTTON_LEFT},
  {"LDK_MOUSE_BUTTON_RIGHT", "Right", LDK_MOUSE_BUTTON_RIGHT},
  {"LDK_MOUSE_BUTTON_MIDDLE", "Middle", LDK_MOUSE_BUTTON_MIDDLE},
  {"LDK_MOUSE_BUTTON_EXTRA_0", "Extra 0", LDK_MOUSE_BUTTON_EXTRA_0},
  {"LDK_MOUSE_BUTTON_EXTRA_1", "Extra 1", LDK_MOUSE_BUTTON_EXTRA_1},
};
static const LDKEnumMeta s_script_key_enum = {.name = "LDKKeycode",
    .options = s_script_key_options + 1u, /* Skip INVALID and the final sentinel. */
    .count = sizeof(s_script_key_options) / sizeof(s_script_key_options[0]) - 2u};
static const LDKEnumMeta s_script_button_enum = {.name = "LDKMouseButton",
    .options = s_script_button_options,
    .count = sizeof(s_script_button_options) / sizeof(s_script_button_options[0])};

static const LDKEnumOption s_script_joystick_button_options[] = {
#define X(key, label, value) {#key, label, key},
  LDK_JOYSTICK_BUTTONS
#undef X
};
static const LDKEnumOption s_script_joystick_axis_options[] = {
#define X(key, label, value) {#key, label, key},
  LDK_JOYSTICK_AXIS
#undef X
};
static const LDKEnumMeta s_script_joystick_button_enum = {
    .name = "LDKJoystickButton", .options = s_script_joystick_button_options,
    .count = sizeof(s_script_joystick_button_options) / sizeof(s_script_joystick_button_options[0])};
static const LDKEnumMeta s_script_joystick_axis_enum = {
    .name = "LDKJoystickAxis", .options = s_script_joystick_axis_options,
    .count = sizeof(s_script_joystick_axis_options) / sizeof(s_script_joystick_axis_options[0])};

static const LDKEnumOption s_script_audio_priority_options[] = {
    {"LDK_AUDIO_PRIORITY_LOW", "Low", LDK_AUDIO_PRIORITY_LOW},
    {"LDK_AUDIO_PRIORITY_NORMAL", "Normal", LDK_AUDIO_PRIORITY_NORMAL},
    {"LDK_AUDIO_PRIORITY_HIGH", "High", LDK_AUDIO_PRIORITY_HIGH},
    {"LDK_AUDIO_PRIORITY_CRITICAL", "Critical", LDK_AUDIO_PRIORITY_CRITICAL},
};
static const LDKEnumMeta s_script_audio_priority_enum = {
    .name = "LDKAudioPriority", .options = s_script_audio_priority_options,
    .count = sizeof(s_script_audio_priority_options) / sizeof(s_script_audio_priority_options[0])};

const LDKEnumMeta *ldk_script_callable_input_enum(const LDKFunctionMeta *meta, u32 parameter)
{
  if (!meta) return NULL;
  if (meta->invoke && parameter == 0u && meta->parameter_count == 1u &&
      meta->parameters[0].type == LDK_FIELD_STRING)
  {
    if (!strcmp(meta->name, "ldk_script_key_is_pressed") ||
        !strcmp(meta->name, "ldk_script_key_down") || !strcmp(meta->name, "ldk_script_key_up"))
      return &s_script_key_enum;
    if (!strcmp(meta->name, "ldk_script_mouse_is_pressed") ||
        !strcmp(meta->name, "ldk_script_mouse_down") || !strcmp(meta->name, "ldk_script_mouse_up"))
      return &s_script_button_enum;
  }
  if (meta->invoke && parameter == 1u && meta->parameter_count == 2u &&
      meta->parameters[1].type == LDK_FIELD_STRING)
  {
    if (!strcmp(meta->name, "ldk_script_joystick_button_is_pressed") ||
        !strcmp(meta->name, "ldk_script_joystick_button_down") ||
        !strcmp(meta->name, "ldk_script_joystick_button_up"))
      return &s_script_joystick_button_enum;
    if (!strcmp(meta->name, "ldk_script_joystick_axis_get"))
      return &s_script_joystick_axis_enum;
    if (!strcmp(meta->name, "ldk_script_audio_voice_priority_set"))
      return &s_script_audio_priority_enum;
  }
  if (meta->invoke && parameter < meta->parameter_count &&
      meta->parameters[parameter].type == LDK_FIELD_STRING)
  {
    if (parameter == 1u)
    {
      if (!strcmp(meta->name, "ldk_script_input_action_bind_key")) return &s_script_key_enum;
      if (!strcmp(meta->name, "ldk_script_input_action_bind_mouse")) return &s_script_button_enum;
    }
    if (parameter == 2u)
    {
      if (!strcmp(meta->name, "ldk_script_input_action_bind_joystick_button"))
        return &s_script_joystick_button_enum;
      if (!strcmp(meta->name, "ldk_script_input_action_bind_joystick_axis"))
        return &s_script_joystick_axis_enum;
    }
  }
  if (meta->invoke || !s_property_catalog_build()) return NULL;
  for (u32 i = 0; i < s_property_catalog_count; ++i)
  {
    const LDKScriptPropertyCallable *entry = &s_property_catalog[i];
    if (&entry->meta == meta && entry->setter && entry->field &&
        entry->field->type == LDK_FIELD_ENUM && parameter == (entry->component_type ? 1u : 0u))
      return entry->field->enum_meta;
  }
  return NULL;
}
