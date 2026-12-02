#include <ldk_common.h>

#define X_IMPL_TIME
#include <stdx/stdx_time.h>

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <float.h>

typedef uint32_t u32;
typedef uint64_t u64;

typedef struct LDKMetaField
{
  char component_name[128];
  char type_name[128];
  char field_name[128];
  char field_kind[64];
  char widget[64];
  char display_name[128];
  char widget_source[128];
  char element_type[128];
  char array_changed[128];
  char array_initializer[128];
  char array_limit[128];
  u32 array_max_count;
  bool array_stable;
  u32 flags;
  float min_value;
  float max_value;
  i32 group_index;
  bool has_min;
  bool has_max;
  const char *source_path;
  u32 source_line;
} LDKMetaField;

typedef struct LDKMetaGroup
{
  char name[128];
  i32 parent_index;
} LDKMetaGroup;

typedef struct LDKMetaComponent
{
  char type_name[128];
  char meta_fn_name[160];
  u32 type_id;
  u32 first_field;
  u32 field_count;
  u32 first_group;
  u32 group_count;
  bool scalar;
  char systems[16][128];
  u64 system_ids[16];
  u32 system_count;
  const char *source_path;
  u32 source_line;
} LDKMetaComponent;

typedef struct LDKMetaSystem
{
  char symbol_name[128];
  char name[128];
  char type_name[128];
  char update[128];
  char initialize[128];
  char terminate[128];
  char flags[256];
  char bucket[128];
  char order[64];
  char components[16][128];
  u32 component_count;
  char source_path[1024];
  u64 id;
  u32 first_field;
  u32 field_count;
  u32 first_group;
  u32 group_count;
  bool stateful;
  const char *metadata_path;
  u32 metadata_line;
} LDKMetaSystem;

typedef struct LDKMetaEditorCallback
{
  char symbol[128];
  char label[128];
  char component[128];
  char system[128];
  u32 flags;
  const char *source_path;
  u32 source_line;
} LDKMetaEditorCallback;

typedef struct LDKMetaEnum
{
  char name[128];
  char items[256][128];
  u32 count;
} LDKMetaEnum;

typedef struct LDKMetaState
{
  LDKMetaComponent* structures;
  u32 structure_count;
  u32 structure_capacity;

  LDKMetaComponent* components;
  u32 component_count;
  u32 component_capacity;

  LDKMetaField* fields;
  u32 field_count;
  u32 field_capacity;

  LDKMetaGroup *groups;
  u32 group_count;
  u32 group_capacity;

  LDKMetaSystem *systems;
  u32 system_count;

  LDKMetaEditorCallback *editor_callbacks;
  u32 editor_callback_count;
  u32 editor_callback_capacity;

  LDKMetaEnum *enums;
  u32 enum_count;

  char error[512];
  const char *source_path;
  const char *source_text;
  const char *error_path;
  u32 error_line;
} LDKMetaState;

#define LDK_META_FLAG_READONLY 1u
#define LDK_META_FLAG_RUNTIME  2u
#define LDK_META_FLAG_HIDDEN   4u
#define LDK_META_FLAG_HEADLINE 8u
#define LDK_META_FLAG_HEADER_TOGGLE 16u

static u32 ldk_meta_hash_fnv1a32(const char* text)
{
  u32 hash = 2166136261u;

  while (*text)
  {
    hash ^= (u8)*text;
    hash *= 16777619u;
    text += 1;
  }

  if (hash == 0u)
  {
    hash = 1u;
  }

  return hash;
}

static u64 ldk_meta_hash_fnv1a64(const char *text)
{
  u64 hash = UINT64_C(14695981039346656037);

  while (*text)
  {
    hash ^= (u8)*text;
    hash *= UINT64_C(1099511628211);
    text += 1;
  }

  return hash;
}

static void ldk_meta_set_error(LDKMetaState* state, const char* msg)
{
  if (!state || !msg)
  {
    return;
  }

  snprintf(state->error, sizeof(state->error), "%s", msg);
}

/* Diagnostics refer to source declarations, not the generated header. */
static u32 ldk_meta_line_at(const char *text, const char *at)
{
  u32 line = 1u;
  if (!text || !at)
  {
    return 0u;
  }
  while (text < at)
  {
    if (*text++ == '\n')
    {
      ++line;
    }
  }
  return line;
}

static void ldk_meta_error_location(LDKMetaState *state,
    const char *path, u32 line)
{
  state->error_path = path;
  state->error_line = line;
}

static void ldk_meta_error_at(LDKMetaState *state, const char *at,
    const char *message)
{
  ldk_meta_error_location(state, state->source_path,
      ldk_meta_line_at(state->source_text, at));
  ldk_meta_set_error(state, message);
}

static void ldk_meta_error_field(LDKMetaState *state,
    const LDKMetaField *field, const char *message)
{
  ldk_meta_error_location(state, field->source_path, field->source_line);
  ldk_meta_set_error(state, message);
}

static bool ldk_meta_read_file(const char* path, char** out_text, size_t* out_size)
{
  FILE* file = NULL;
  long size = 0;
  char* text = NULL;
  size_t read_size = 0;

  if (!path || !out_text || !out_size)
  {
    return false;
  }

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

  text = (char*)malloc((size_t)size + 1u);
  if (!text)
  {
    fclose(file);
    return false;
  }

  read_size = fread(text, 1u, (size_t)size, file);
  fclose(file);

  text[read_size] = 0;

  *out_text = text;
  *out_size = read_size;
  return true;
}

static void ldk_meta_display_name_from_field_name(
    char *out, size_t out_size, const char *name)
{
  size_t write_index = 0u;
  bool capitalize = true;

  if (!out || out_size == 0u)
  {
    return;
  }

  out[0] = 0;
  if (!name)
  {
    return;
  }

  for (size_t i = 0u; name[i] != 0 && write_index + 1u < out_size; ++i)
  {
    unsigned char c = (unsigned char)name[i];

    if (c == '_')
    {
      out[write_index++] = ' ';
      capitalize = true;
      continue;
    }

    if (capitalize)
    {
      c = (unsigned char)toupper(c);
      capitalize = false;
    }

    out[write_index++] = (char)c;
  }

  out[write_index] = 0;
}

static char* ldk_meta_trim(char* text)
{
  char* end = NULL;

  while (*text && isspace((unsigned char)*text))
  {
    text += 1;
  }

  end = text + strlen(text);
  while (end > text && isspace((unsigned char)end[-1]))
  {
    end -= 1;
  }

  *end = 0;
  return text;
}

static bool ldk_meta_is_ident_char(char c)
{
  return isalnum((unsigned char)c) || c == '_';
}

static void ldk_meta_copy_ident(char* dst, size_t dst_size, const char* begin, const char* end)
{
  size_t size = 0;

  if (!dst || dst_size == 0)
  {
    return;
  }

  size = (size_t)(end - begin);
  if (size >= dst_size)
  {
    size = dst_size - 1u;
  }

  memcpy(dst, begin, size);
  dst[size] = 0;
}

static bool ldk_meta_push_component(LDKMetaState* state, const LDKMetaComponent* component)
{
  LDKMetaComponent* new_components = NULL;
  u32 new_capacity = 0;

  if (state->component_count == state->component_capacity)
  {
    new_capacity = state->component_capacity == 0u ? 16u : state->component_capacity * 2u;
    new_components = (LDKMetaComponent*)realloc(
        state->components,
        sizeof(LDKMetaComponent) * new_capacity);

    if (!new_components)
    {
      return false;
    }

    state->components = new_components;
    state->component_capacity = new_capacity;
  }

  state->components[state->component_count] = *component;
  state->component_count += 1u;
  return true;
}

static bool ldk_meta_push_field(LDKMetaState* state, const LDKMetaField* field)
{
  LDKMetaField* new_fields = NULL;
  u32 new_capacity = 0;

  if (state->field_count == state->field_capacity)
  {
    new_capacity = state->field_capacity == 0u ? 64u : state->field_capacity * 2u;
    new_fields = (LDKMetaField*)realloc(
        state->fields,
        sizeof(LDKMetaField) * new_capacity);

    if (!new_fields)
    {
      return false;
    }

    state->fields = new_fields;
    state->field_capacity = new_capacity;
  }

  state->fields[state->field_count] = *field;
  state->field_count += 1u;
  return true;
}

static bool ldk_meta_push_group(LDKMetaState *state, const LDKMetaGroup *group)
{
  LDKMetaGroup *new_groups = NULL;
  u32 new_capacity = 0;

  if (state->group_count == state->group_capacity)
  {
    new_capacity = state->group_capacity == 0u ? 32u : state->group_capacity * 2u;
    new_groups = (LDKMetaGroup *)realloc(
        state->groups, sizeof(LDKMetaGroup) * new_capacity);
    if (!new_groups)
    {
      return false;
    }

    state->groups = new_groups;
    state->group_capacity = new_capacity;
  }

  state->groups[state->group_count] = *group;
  state->group_count += 1u;
  return true;
}

static bool ldk_meta_kind_from_type(const char* type_name, char* out_kind, size_t out_size, char* out_widget, size_t out_widget_size)
{
  if (strcmp(type_name, "bool") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_BOOL");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_CHECKBOX");
    return true;
  }

  if (strcmp(type_name, "i32") == 0 || strcmp(type_name, "int") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_I32");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_I32");
    return true;
  }

  if (strcmp(type_name, "u64") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_U64");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_DEFAULT");
    return true;
  }

  if (strcmp(type_name, "u32") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_U32");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_U32");
    return true;
  }

  if (strcmp(type_name, "float") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_FLOAT");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_FLOAT");
    return true;
  }

  if (strcmp(type_name, "XSmallstr") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_STRING");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_STRING");
    return true;
  }

  if (strcmp(type_name, "Vec2") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_VEC2");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_VEC2");
    return true;
  }

  if (strcmp(type_name, "Vec3") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_VEC3");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_VEC3");
    return true;
  }

  if (strcmp(type_name, "Vec4") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_VEC4");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_VEC4");
    return true;
  }

  if (strcmp(type_name, "Quat") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_QUAT");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_QUAT");
    return true;
  }

  if (strcmp(type_name, "Mat4") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_MAT4");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_MAT4");
    return true;
  }

  if (strcmp(type_name, "LDKEntity") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_ENTITY");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_ENTITY");
    return true;
  }

  if (strcmp(type_name, "LDKAssetMesh") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_ASSET_MESH");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_ASSET_MESH");
    return true;
  }

  if (strcmp(type_name, "LDKAssetFont") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_ASSET_FONT");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_ASSET_FONT");
    return true;
  }

  if (strcmp(type_name, "LDKAssetTextureAtlas") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_ASSET_TEXTURE_ATLAS");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_ASSET_TEXTURE_ATLAS");
    return true;
  }

  if (strcmp(type_name, "LDKAssetImage") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_ASSET_IMAGE");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_ASSET_IMAGE");
    return true;
  }

  if (strcmp(type_name, "LDKAssetPrefab") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_ASSET_PREFAB");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_ASSET_PREFAB");
    return true;
  }

  if (strcmp(type_name, "LDKAssetMaterial") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_ASSET_MATERIAL");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_ASSET_MATERIAL");
    return true;
  }

  if (strcmp(type_name, "LDKAssetSkybox") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_ASSET_SKYBOX");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_ASSET_SKYBOX");
    return true;
  }

  if (strcmp(type_name, "LDKAssetKeyframeAnimation") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_ASSET_KEYFRAME_ANIMATION");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_ASSET_KEYFRAME_ANIMATION");
    return true;
  }

  if (strcmp(type_name, "LDKAssetAudio") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_ASSET_AUDIO");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_ASSET_AUDIO");
    return true;
  }

  if (strcmp(type_name, "LDKResourceMesh") == 0)
  {
    snprintf(out_kind, out_size, "LDK_FIELD_RESOURCE_MESH");
    snprintf(out_widget, out_widget_size, "LDK_FIELD_WIDGET_RESOURCE_MESH");
    return true;
  }

  return false;
}

static bool ldk_meta_copy_option(LDKMetaState *state, char *dst,
    size_t capacity, const char *value, const char *name)
{
  if (!*value || strlen(value) >= capacity)
  {
    snprintf(state->error, sizeof(state->error),
        "invalid or oversized //@inspect %s value", name);
    return false;
  }
  snprintf(dst, capacity, "%s", value);
  return true;
}

static bool ldk_meta_float_option(LDKMetaState *state, const char *value,
    float *out, const char *name)
{
  char *end = NULL;
  errno = 0;
  float parsed = strtof(value, &end);
  if (end == value || *end || errno == ERANGE || !(parsed >= -FLT_MAX && parsed <= FLT_MAX))
  {
    snprintf(state->error, sizeof(state->error),
        "invalid //@inspect %s value '%s'", name, value);
    return false;
  }
  *out = parsed;
  return true;
}

static bool ldk_meta_inspect_widget_known(const char *name)
{
  static const char *widgets[] = {
    "DEFAULT", "CHECKBOX", "I32", "U32", "FLOAT", "SLIDER", "VEC2",
    "VEC3", "VEC4", "QUAT", "MAT4", "ENUM", "ENTITY", "ASSET_MESH",
    "ASSET_FONT", "ASSET_IMAGE", "RESOURCE_MESH", "EULER", "COLOR",
    "ASSET_MATERIAL", "ASSET_SKYBOX", "STRING", "ASSET_AUDIO",
    "ASSET_KEYFRAME_ANIMATION", "ASSET_TEXTURE_ATLAS", "ATLAS_REGION",
    "ASSET_PREFAB"
  };
  for (size_t i = 0u; i < sizeof(widgets) / sizeof(widgets[0]); ++i)
  {
    if (strcmp(name, widgets[i]) == 0)
    {
      return true;
    }
  }
  return false;
}

static bool ldk_meta_apply_inspect_annotation(LDKMetaState *state,
    LDKMetaField *field, const char *annotation)
{
  char buffer[512];
  char *token = NULL;
  char *cursor;
  if (!annotation || !*annotation)
  {
    ldk_meta_set_error(state, "empty //@inspect annotation");
    return false;
  }
  if (strlen(annotation) >= sizeof(buffer))
  {
    ldk_meta_set_error(state, "//@inspect annotation is too long");
    return false;
  }
  snprintf(buffer, sizeof(buffer), "%s", annotation);
  cursor = buffer;
  while (isspace((unsigned char)*cursor)) ++cursor;
  token = cursor;
  if (!*token)
  {
    ldk_meta_set_error(state, "empty //@inspect annotation");
    return false;
  }
  while (*cursor)
  {
    token = cursor;
    if (strncmp(token, "label=\"", 7) == 0)
    {
      char *end = strchr(token + 7, '"');
      if (!end || (end[1] && !isspace((unsigned char)end[1])))
      {
        ldk_meta_set_error(state, "invalid quoted //@inspect label");
        return false;
      }
      *end = 0;
      if (!ldk_meta_copy_option(state, field->display_name,
              sizeof(field->display_name), token + 7, "label")) return false;
      cursor = end + 1;
      while (isspace((unsigned char)*cursor)) ++cursor;
      continue;
    }
    while (*cursor && !isspace((unsigned char)*cursor)) ++cursor;
    if (*cursor) *cursor++ = 0;
    if (strcmp(token, "readonly") == 0)
    {
      field->flags |= LDK_META_FLAG_READONLY;
    }
    else if (strcmp(token, "runtime") == 0)
    {
      field->flags |= LDK_META_FLAG_RUNTIME;
    }
    else if (strcmp(token, "hidden") == 0)
    {
      field->flags |= LDK_META_FLAG_HIDDEN;
    }
    else if (strcmp(token, "headline") == 0)
    {
      field->flags |= LDK_META_FLAG_HEADLINE;
    }
    else if (strcmp(token, "header_toggle") == 0)
    {
      field->flags |= LDK_META_FLAG_HEADER_TOGGLE;
    }
    else if (strcmp(token, "slider") == 0)
    {
      snprintf(field->widget, sizeof(field->widget), "LDK_FIELD_WIDGET_SLIDER");
    }
    else if (strcmp(token, "enum") == 0)
    {
      snprintf(field->field_kind, sizeof(field->field_kind), "LDK_FIELD_ENUM");
      snprintf(field->widget, sizeof(field->widget), "LDK_FIELD_WIDGET_ENUM");
    }
    else if (strncmp(token, "min=", 4) == 0)
    {
      if (!ldk_meta_float_option(state, token + 4, &field->min_value, "min"))
      {
        return false;
      }
      field->has_min = true;
    }
    else if (strncmp(token, "max=", 4) == 0)
    {
      if (!ldk_meta_float_option(state, token + 4, &field->max_value, "max"))
      {
        return false;
      }
      field->has_max = true;
    }
    else if (strncmp(token, "widget=", 7) == 0)
    {
      if (!ldk_meta_inspect_widget_known(token + 7))
      {
        snprintf(state->error, sizeof(state->error),
            "unknown //@inspect widget '%s'", token + 7);
        return false;
      }
      snprintf(field->widget, sizeof(field->widget), "LDK_FIELD_WIDGET_%s", token + 7);
    }
    else if (strncmp(token, "source=", 7) == 0)
    {
      if (!ldk_meta_copy_option(state, field->widget_source,
              sizeof(field->widget_source), token + 7, "source")) return false;
    }
    else if (strncmp(token, "label=", 6) == 0)
    {
      if (!ldk_meta_copy_option(state, field->display_name,
              sizeof(field->display_name), token + 6, "label")) return false;
    }
    else if (strncmp(token, "element_type=", 13) == 0)
    {
      if (!ldk_meta_copy_option(state, field->element_type,
              sizeof(field->element_type), token + 13, "element_type")) return false;
    }
    else if (strncmp(token, "on_change=", 10) == 0)
    {
      if (!ldk_meta_copy_option(state, field->array_changed,
              sizeof(field->array_changed), token + 10, "on_change")) return false;
    }
    else if (strncmp(token, "initializer=", 12) == 0)
    {
      if (!ldk_meta_copy_option(state, field->array_initializer,
              sizeof(field->array_initializer), token + 12, "initializer")) return false;
    }
    else if (strcmp(token, "stable") == 0)
    {
      field->array_stable = true;
    }
    else if (strncmp(token, "max_count=", 10) == 0)
    {
      char *end = NULL;
      const char *value = token + 10;
      errno = 0;
      unsigned long count = strtoul(value, &end, 10);
      if (!*value || value[0] == '-' || *end || errno == ERANGE || count > UINT32_MAX)
      {
        snprintf(state->error, sizeof(state->error),
            "invalid //@inspect max_count value '%s'", value);
        return false;
      }
      field->array_max_count = (u32)count;
    }
    else if (strncmp(token, "limit_field=", 12) == 0)
    {
      if (!ldk_meta_copy_option(state, field->array_limit,
              sizeof(field->array_limit), token + 12, "limit_field")) return false;
    }
    else
    {
      snprintf(state->error, sizeof(state->error),
          "unknown //@inspect option '%s'", token);
      return false;
    }
    while (isspace((unsigned char)*cursor)) ++cursor;
  }
  return true;
}

/* Reflected enums use C identifiers as persistent names. Initializer
 * expressions are left to the C compiler, never evaluated by Comet. */
static bool ldk_meta_enum_token(const char **cursor, char token[128])
{
  const char *p = *cursor;
  size_t n = 0;
  for (;;)
  {
    while (isspace((unsigned char)*p))
    {
      ++p;
    }
    if (p[0] == '/' && p[1] == '/')
    {
      while (*p && *p != '\n')
      {
        ++p;
      }
      continue;
    }
    if (p[0] == '/' && p[1] == '*')
    {
      const char *end = strstr(p + 2, "*/");
      if (!end)
      {
        return false;
      }
      p = end + 2;
      continue;
    }
    break;
  }
  if (!*p)
  {
    return false;
  }
  if (*p == '\'' || *p == '"')
  {
    char quote = *p++;
    while (*p && *p != quote)
    {
      if (*p == '\\' && p[1])
      {
        ++p;
      }
      ++p;
    }
    if (!*p)
    {
      return false;
    }
    ++p;
    token[n++] = quote;
  }
  else if (ldk_meta_is_ident_char(*p))
  {
    while (ldk_meta_is_ident_char(*p))
    {
      if (n + 1 >= 128)
      {
        return false;
      }
      token[n++] = *p++;
    }
  }
  else
  {
    token[n++] = *p++;
  }
  token[n] = 0;
  *cursor = p;
  return true;
}

static LDKMetaEnum *ldk_meta_enum_find(LDKMetaState *state, const char *type)
{
  for (u32 i = 0; i < state->enum_count; ++i)
  {
    if (strcmp(state->enums[i].name, type) == 0)
    {
      return &state->enums[i];
    }
  }
  return NULL;
}

static bool ldk_meta_parse_enums(LDKMetaState *state, const char *path)
{
  char *text;
  size_t size;
  if (!ldk_meta_read_file(path, &text, &size))
  {
    ldk_meta_error_location(state, path, 0u);
    ldk_meta_set_error(state, "failed to read input file");
    return false;
  }
  state->source_path = path;
  state->source_text = text;
  const char *marker = text;
  bool ok = true;
  while ((marker = strstr(marker, "//@enum")) != NULL)
  {
    ldk_meta_error_location(state, path, ldk_meta_line_at(text, marker));
    marker += strlen("//@enum");
    if (ldk_meta_is_ident_char(*marker))
    {
      continue;
    }
    const char *p = strchr(marker, '\n');
    char token[128];
    LDKMetaEnum item = {0};
    if (!p || !ldk_meta_enum_token(&p, token) || strcmp(token, "typedef") ||
        !ldk_meta_enum_token(&p, token) || strcmp(token, "enum") ||
        !ldk_meta_enum_token(&p, token))
    {
      goto invalid;
    }
    if (strcmp(token, "{") != 0)
    {
      if (!ldk_meta_enum_token(&p, token) || strcmp(token, "{"))
      {
        goto invalid;
      }
    }
    if (!ldk_meta_enum_token(&p, token))
    {
      goto invalid;
    }
    while (strcmp(token, "}") != 0)
    {
      if (!(isalpha((unsigned char)token[0]) || token[0] == '_') ||
          item.count == 256)
      {
        goto invalid;
      }
      snprintf(item.items[item.count++], 128, "%s", token);
      if (!ldk_meta_enum_token(&p, token))
      {
        goto invalid;
      }
      if (strcmp(token, "=") == 0)
      {
        int depth = 0;
        bool expression = false;
        for (;;)
        {
          if (!ldk_meta_enum_token(&p, token) || !strcmp(token, "#"))
          {
            goto invalid;
          }
          if (!depth && (!strcmp(token, ",") || !strcmp(token, "}")))
          {
            break;
          }
          expression = true;
          if (!strcmp(token, "(") || !strcmp(token, "["))
          {
            ++depth;
          }
          if (!strcmp(token, ")") || !strcmp(token, "]"))
          {
            --depth;
          }
          if (depth < 0)
          {
            goto invalid;
          }
        }
        if (!expression)
        {
          goto invalid;
        }
      }
      if (!strcmp(token, "}"))
      {
        break;
      }
      if (strcmp(token, ",") || !ldk_meta_enum_token(&p, token))
      {
        goto invalid;
      }
    }
    if (!item.count || !ldk_meta_enum_token(&p, token) ||
        !(isalpha((unsigned char)token[0]) || token[0] == '_'))
    {
      goto invalid;
    }
    snprintf(item.name, sizeof(item.name), "%s", token);
    if (!ldk_meta_enum_token(&p, token) || strcmp(token, ";"))
    {
      goto invalid;
    }
    LDKMetaEnum *existing = ldk_meta_enum_find(state, item.name);
    if (existing)
    {
      if (memcmp(existing, &item, sizeof(item)))
      {
        goto invalid;
      }
    }
    else
    {
      LDKMetaEnum *items = realloc(state->enums,
          (state->enum_count + 1u) * sizeof(*items));
      if (!items)
      {
        goto invalid;
      }
      state->enums = items;
      items[state->enum_count++] = item;
    }
    marker = p;
    continue;
  invalid:
    ldk_meta_set_error(state,
        "invalid //@enum: expected typedef enum with 1..256 options; "
        "conditional declarations are unsupported");
    ok = false;
    break;
  }
  free(text);
  return ok;
}

static void ldk_meta_write_enums(FILE *out, LDKMetaState *state)
{
  for (u32 i = 0; i < state->enum_count; ++i)
  {
    const LDKMetaEnum *item = &state->enums[i];
    fprintf(out, "static i64 ldk_enum_%s_read(const void *ptr)\n{\n"
        "  %s value;\n  memcpy(&value, ptr, sizeof(value));\n"
        "  return (i64)value;\n}\n", item->name, item->name);
    fprintf(out, "static void ldk_enum_%s_write(void *ptr, i64 raw)\n{\n"
        "  %s value = (%s)raw;\n  memcpy(ptr, &value, sizeof(value));\n}\n",
        item->name, item->name, item->name);
    for (u32 j = 0; j < item->count; ++j)
    {
      fprintf(out, "X_STATIC_ASSERT((%s) <= INT64_MAX, "
          "ldk_enum_%s_%s_fits_i64);\n",
          item->items[j], item->name, item->items[j]);
    }
    size_t common = strlen(item->items[0]);
    for (u32 j = 1; j < item->count; ++j)
    {
      size_t k = 0;
      while (k < common && item->items[0][k] == item->items[j][k])
      {
        ++k;
      }
      common = k;
    }
    while (common && item->items[0][common - 1] != '_')
    {
      --common;
    }
    fprintf(out, "static const LDKEnumOption ldk_enum_%s_options[] =\n{\n",
        item->name);
    for (u32 j = 0; j < item->count; ++j)
    {
      char label[128];
      snprintf(label, sizeof(label), "%s", item->items[j] + common);
      bool word_start = true;
      for (char *c = label; *c; ++c)
      {
        if (*c == '_')
        {
          *c = ' ';
          word_start = true;
        }
        else
        {
          *c = word_start ? (char)toupper((unsigned char)*c)
                          : (char)tolower((unsigned char)*c);
          word_start = false;
        }
      }
      fprintf(out, "  {\"%s\", \"%s\", (i64)%s},\n",
          item->items[j], label, item->items[j]);
    }
    fprintf(out, "};\nstatic const LDKEnumMeta ldk_enum_%s =\n{\n"
        "  \"%s\", ldk_enum_%s_options, %uu, sizeof(%s), _Alignof(%s),\n"
        "  ldk_enum_%s_read, ldk_enum_%s_write\n};\n\n",
        item->name, item->name, item->name, item->count, item->name,
        item->name, item->name, item->name);
  }
}

static void ldk_meta_write_enum_reference(FILE *out, LDKMetaState *state,
    const LDKMetaField *field)
{
  if (ldk_meta_enum_find(state, field->type_name))
  {
    fprintf(out, "&ldk_enum_%s", field->type_name);
  }
  else
  {
    fprintf(out, "NULL");
  }
}

static void ldk_meta_write_c_string(FILE *out, const char *text)
{
  const unsigned char *p = (const unsigned char *)(text ? text : "");
  fputc('"', out);
  while (*p)
  {
    switch (*p)
    {
    case '\\': fprintf(out, "\\\\"); break;
    case '"': fprintf(out, "\\\""); break;
    case '\n': fprintf(out, "\\n"); break;
    case '\r': fprintf(out, "\\r"); break;
    case '\t': fprintf(out, "\\t"); break;
    default: fputc((int)*p, out); break;
    }
    ++p;
  }
  fputc('"', out);
}

static bool ldk_meta_parse_field_line(
    LDKMetaState* state,
    const char* component_name,
    char* line,
    const char* pending_annotation,
    i32 group_index,
    const char *declaration_at,
    const char *annotation_at)
{
  LDKMetaField field;
  char* semi = NULL;
  char* text = NULL;
  char* comment = NULL;
  char* last_space = NULL;
  char* name = NULL;
  char* type = NULL;
  const bool inspected = pending_annotation != NULL;
  char requested_widget[64] = {0};
  bool requested_enum = false;

  memset(&field, 0, sizeof(field));
  field.group_index = group_index;
  field.source_path = state->source_path;
  field.source_line = ldk_meta_line_at(state->source_text,
      inspected ? annotation_at : declaration_at);
  comment = strstr(line, "//");
  if (comment)
  {
    *comment = 0;
  }
  text = ldk_meta_trim(line);
  if (!*text)
  {
    return true;
  }

  semi = strchr(text, ';');
  if (!semi)
  {
    return true;
  }
  *semi = 0;

  if (strchr(text, '[') || strchr(text, '('))
  {
    if (inspected)
    {
      ldk_meta_error_at(state, annotation_at,
          "//@inspect does not support C arrays or function declarations");
      return false;
    }
    return true;
  }

  last_space = strrchr(text, ' ');
  char *last_tab = strrchr(text, '\t');
  if (last_tab && (!last_space || last_tab > last_space)) last_space = last_tab;
  if (!last_space)
  {
    if (inspected)
    {
      ldk_meta_error_at(state, annotation_at,
          "//@inspect requires a supported 'type field;' declaration");
      return false;
    }
    return true;
  }

  bool pointer_field = strchr(last_space + 1, '*') != NULL ||
      strchr(text, '*') != NULL;
  *last_space = 0;
  type = ldk_meta_trim(text);
  name = ldk_meta_trim(last_space + 1);
  while (*name == '*') name++;
  if (!*type || !*name)
  {
    if (inspected)
    {
      ldk_meta_error_at(state, annotation_at,
          "//@inspect requires a supported 'type field;' declaration");
      return false;
    }
    return true;
  }

  snprintf(field.component_name, sizeof(field.component_name), "%s", component_name);
  snprintf(field.type_name, sizeof(field.type_name), "%s", type);
  snprintf(field.field_name, sizeof(field.field_name), "%s", name);
  ldk_meta_display_name_from_field_name(
      field.display_name, sizeof(field.display_name), name);

  if (inspected && !ldk_meta_apply_inspect_annotation(state, &field, pending_annotation))
  {
    char detail[sizeof(state->error)];
    snprintf(detail, sizeof(detail), "%s", state->error);
    snprintf(state->error, sizeof(state->error), "%s.%s: %.350s",
        component_name, name, detail);
    ldk_meta_error_location(state, state->source_path, field.source_line);
    return false;
  }
  requested_enum = strcmp(field.field_kind, "LDK_FIELD_ENUM") == 0;
  snprintf(requested_widget, sizeof(requested_widget), "%s", field.widget);
  if (field.flags & LDK_META_FLAG_HIDDEN)
  {
    /* Hidden fields can hold private pointers or opaque internal types. */
    return true;
  }
  if (field.element_type[0])
  {
    if (!(strcmp(type, "XArray") == 0 || strncmp(type, "XArray_", 7) == 0) ||
        !pointer_field)
    {
      snprintf(state->error, sizeof(state->error),
          "%s.%s: element_type requires an XArray pointer", component_name, name);
      ldk_meta_error_location(state, field.source_path, field.source_line);
      return false;
    }
    snprintf(field.field_kind, sizeof(field.field_kind), "LDK_FIELD_ARRAY");
    snprintf(field.widget, sizeof(field.widget), "LDK_FIELD_WIDGET_DEFAULT");
  }
  else if (pointer_field)
  {
    if (inspected)
    {
      snprintf(state->error, sizeof(state->error),
          "%s.%s: unsupported pointer; inspected XArray requires element_type=<known type>",
          component_name, name);
      ldk_meta_error_location(state, field.source_path, field.source_line);
      return false;
    }
    return true;
  }
  else if (!ldk_meta_kind_from_type(type, field.field_kind,
          sizeof(field.field_kind), field.widget, sizeof(field.widget)))
  {
    if (ldk_meta_enum_find(state, type))
    {
      snprintf(field.field_kind, sizeof(field.field_kind), "LDK_FIELD_ENUM");
      snprintf(field.widget, sizeof(field.widget), "LDK_FIELD_WIDGET_ENUM");
    }
    else
    {
      if (inspected)
      {
        snprintf(state->error, sizeof(state->error),
            "%s.%s: unsupported reflected type '%s'", component_name, name, type);
        ldk_meta_error_location(state, field.source_path, field.source_line);
        return false;
      }
      return true;
    }
  }

  /* Preserve an explicitly requested widget after resolving the C type. */
  if (requested_widget[0])
  {
    snprintf(field.widget, sizeof(field.widget), "%s", requested_widget);
  }
  if (requested_enum)
  {
    snprintf(field.field_kind, sizeof(field.field_kind), "LDK_FIELD_ENUM");
  }
  if (inspected && !field.element_type[0] &&
      (field.array_initializer[0] || field.array_changed[0] ||
          field.array_limit[0] || field.array_stable || field.array_max_count))
  {
    ldk_meta_error_field(state, &field,
        "array-only //@inspect option requires element_type=<known type>");
    return false;
  }
  if (inspected && strcmp(field.field_kind, "LDK_FIELD_ENUM") == 0 &&
      !ldk_meta_enum_find(state, type))
  {
    ldk_meta_error_field(state, &field,
        "//@inspect enum requires a reflected //@enum type");
    return false;
  }
  if (!ldk_meta_push_field(state, &field))
  {
    ldk_meta_error_field(state, &field, "failed to push metadata field");
    return false;
  }
  return true;
}

static bool ldk_meta_group_stack_push(
    i32 **stack, u32 *count, u32 *capacity, i32 value)
{
  i32 *new_stack;
  u32 new_capacity;

  if (*count == *capacity)
  {
    new_capacity = *capacity == 0u ? 8u : *capacity * 2u;
    new_stack = (i32 *)realloc(*stack, sizeof(i32) * new_capacity);
    if (!new_stack)
    {
      return false;
    }
    *stack = new_stack;
    *capacity = new_capacity;
  }

  (*stack)[(*count)++] = value;
  return true;
}

static bool ldk_meta_parse_group_name(
    LDKMetaState *state, const char *annotation, char *out_name, size_t out_size)
{
  const char *p = annotation;
  const char *begin;
  const char *end;
  size_t len;

  while (*p && isspace((unsigned char)*p))
  {
    ++p;
  }
  if (*p != '"')
  {
    ldk_meta_set_error(state, "expected quoted name after //@begin_group");
    return false;
  }

  begin = ++p;
  while (*p && *p != '"')
  {
    ++p;
  }
  if (*p != '"')
  {
    ldk_meta_set_error(state, "unterminated quoted name in //@begin_group");
    return false;
  }
  end = p;
  len = (size_t)(end - begin);
  if (len == 0u)
  {
    ldk_meta_set_error(state, "//@begin_group name cannot be empty");
    return false;
  }
  if (len >= out_size)
  {
    ldk_meta_set_error(state, "//@begin_group name is too long");
    return false;
  }

  memcpy(out_name, begin, len);
  out_name[len] = 0;
  return true;
}

static bool ldk_meta_parse_struct_body(
    LDKMetaState* state,
    const char* component_name,
    const char* body_begin,
    const char* body_end,
    u32 first_group)
{
  char pending_annotation[512];
  const char *pending_at = NULL;
  const char* cursor = body_begin;
  i32 *group_stack = NULL;
  u32 group_stack_count = 0u;
  u32 group_stack_capacity = 0u;
  bool ok = true;

  pending_annotation[0] = 0;
  while (cursor < body_end)
  {
    char line[1024];
    char* inspect = NULL;
    char* begin_group = NULL;
    char* end_group = NULL;
    const char* next = cursor;
    size_t len = 0;
    bool field_ended;

    while (next < body_end && *next != '\n')
    {
      ++next;
    }
    len = (size_t)(next - cursor);
    if (len >= sizeof(line))
    {
      ldk_meta_error_at(state, cursor, "reflected declaration line is too long");
      ok = false;
      break;
    }
    memcpy(line, cursor, len);
    line[len] = 0;
    field_ended = strchr(line, ';') != NULL;
    begin_group = strstr(line, "//@begin_group");
    end_group = strstr(line, "//@end_group");
    inspect = strstr(line, "//@inspect");

    if (begin_group || end_group)
    {
      if (pending_at)
      {
        ldk_meta_error_at(state, pending_at,
            "//@inspect is not followed by a field declaration");
        ok = false;
        break;
      }
      if (begin_group)
      {
        LDKMetaGroup group;
        i32 local_index = (i32)(state->group_count - first_group);
        memset(&group, 0, sizeof(group));
        group.parent_index = group_stack_count > 0u
            ? group_stack[group_stack_count - 1u] : -1;
        if (!ldk_meta_parse_group_name(state,
                begin_group + strlen("//@begin_group"), group.name, sizeof(group.name)) ||
            !ldk_meta_push_group(state, &group) ||
            !ldk_meta_group_stack_push(&group_stack, &group_stack_count,
                &group_stack_capacity, local_index))
        {
          if (!state->error[0])
          {
            ldk_meta_set_error(state, "failed to allocate metadata group");
          }
          ldk_meta_error_location(state, state->source_path,
              ldk_meta_line_at(state->source_text, cursor));
          ok = false;
          break;
        }
      }
      else if (group_stack_count == 0u)
      {
        ldk_meta_error_at(state, cursor,
            "//@end_group without matching //@begin_group");
        ok = false;
        break;
      }
      else
      {
        group_stack_count -= 1u;
      }
    }
    else if (inspect)
    {
      if (pending_at)
      {
        ldk_meta_error_at(state, pending_at,
            "consecutive //@inspect annotations without a field");
        ok = false;
        break;
      }
      if (strlen(inspect + strlen("//@inspect")) >= sizeof(pending_annotation))
      {
        ldk_meta_error_at(state, cursor, "//@inspect annotation is too long");
        ok = false;
        break;
      }
      snprintf(pending_annotation, sizeof(pending_annotation), "%s",
          inspect + strlen("//@inspect"));
      pending_at = cursor + (inspect - line);
    }
    else
    {
      char *trimmed = ldk_meta_trim(line);
      /* Comments between an annotation and a field are harmless. */
      if (*trimmed && strncmp(trimmed, "//", 2) != 0 &&
          strncmp(trimmed, "/*", 2) != 0 &&
          *trimmed != '*' && strncmp(trimmed, "*/", 2) != 0)
      {
        i32 group_index = group_stack_count > 0u
            ? group_stack[group_stack_count - 1u] : -1;
        if (pending_at && !field_ended && *trimmed != '#')
        {
          ldk_meta_error_at(state, pending_at,
              "//@inspect requires a single-line field declaration");
          ok = false;
          break;
        }
        if (pending_at && *trimmed == '#')
        {
          ldk_meta_error_at(state, pending_at,
              "preprocessor directives between //@inspect and field are unsupported");
          ok = false;
          break;
        }
        if (!ldk_meta_parse_field_line(state, component_name, line,
                pending_at ? pending_annotation : NULL, group_index,
                cursor, pending_at))
        {
          ok = false;
          break;
        }
        if (field_ended)
        {
          pending_annotation[0] = 0;
          pending_at = NULL;
        }
      }
    }
    cursor = next;
    if (cursor < body_end && *cursor == '\n')
    {
      ++cursor;
    }
  }
  if (ok && pending_at)
  {
    ldk_meta_error_at(state, pending_at,
        "//@inspect is not followed by a field declaration");
    ok = false;
  }
  if (ok && group_stack_count != 0u)
  {
    ldk_meta_error_at(state, body_end,
        "unclosed //@begin_group in reflected struct");
    ok = false;
  }
  free(group_stack);
  return ok;
}

static const char* ldk_meta_find_matching_brace(const char* open_brace)
{
  const char* p = open_brace;
  int depth = 0;

  while (*p)
  {
    if (*p == '{')
    {
      depth += 1;
    }
    else if (*p == '}')
    {
      depth -= 1;
      if (depth == 0)
      {
        return p;
      }
    }

    p += 1;
  }

  return NULL;
}

/* Component annotations use public system names or generated symbol names. */
static bool ldk_meta_parse_component_options(LDKMetaState *state,
    const char *marker, LDKMetaComponent *component)
{
  const char *cursor = marker + strlen("//@component");
  while (*cursor == ' ' || *cursor == '\t') ++cursor;
  if (!*cursor || *cursor == '\r' || *cursor == '\n') return true;
  if (strncmp(cursor, "systems=", 8) != 0)
  {
    ldk_meta_set_error(state, "expected systems= in component annotation");
    return false;
  }
  cursor += 8;
  for (;;)
  {
    const char *begin = cursor;
    if (!isalpha((unsigned char)*cursor) && *cursor != '_')
      goto invalid;
    while (ldk_meta_is_ident_char(*cursor) && *cursor) ++cursor;
    size_t length = (size_t)(cursor - begin);
    if (length >= sizeof(component->systems[0]) ||
        component->system_count >= 16u)
      goto invalid;
    char *name = component->systems[component->system_count];
    memcpy(name, begin, length);
    name[length] = 0;
    for (u32 i = 0; i < component->system_count; ++i)
    {
      if (strcmp(name, component->systems[i]) == 0)
      {
        ldk_meta_set_error(state, "duplicate system requirement");
        return false;
      }
    }
    ++component->system_count;
    if (*cursor != ',') break;
    ++cursor;
  }
  while (*cursor == ' ' || *cursor == '\t') ++cursor;
  if (!*cursor || *cursor == '\r' || *cursor == '\n') return true;
invalid:
  ldk_meta_set_error(state,
      "systems expects comma-separated C identifiers (maximum 16)");
  return false;
}

static bool ldk_meta_parse_component_at(LDKMetaState* state, const char* marker)
{
  const char* typedef_struct = NULL;
  const char* open_brace = NULL;
  const char* close_brace = NULL;
  const char* name_begin = NULL;
  const char* name_end = NULL;
  LDKMetaComponent component;
  u32 first_field = 0;

  memset(&component, 0, sizeof(component));
  component.source_path = state->source_path;
  component.source_line = ldk_meta_line_at(state->source_text, marker);
  if (!ldk_meta_parse_component_options(state, marker, &component))
    return false;

  typedef_struct = strstr(marker, "typedef");
  if (!typedef_struct)
  {
    ldk_meta_set_error(state, "expected typedef after //@component");
    return false;
  }

  typedef_struct = strstr(typedef_struct, "struct");
  if (!typedef_struct)
  {
    ldk_meta_set_error(state, "expected struct after //@component");
    return false;
  }

  open_brace = strchr(typedef_struct, '{');
  if (!open_brace)
  {
    ldk_meta_set_error(state, "expected '{' in component struct");
    return false;
  }

  close_brace = ldk_meta_find_matching_brace(open_brace);
  if (!close_brace)
  {
    ldk_meta_set_error(state, "unclosed component struct");
    return false;
  }

  name_begin = close_brace + 1;
  while (*name_begin && isspace((unsigned char)*name_begin))
  {
    name_begin += 1;
  }

  name_end = name_begin;
  while (*name_end && ldk_meta_is_ident_char(*name_end))
  {
    name_end += 1;
  }

  if (name_begin == name_end)
  {
    ldk_meta_set_error(state, "expected typedef name after component struct");
    return false;
  }

  ldk_meta_copy_ident(component.type_name, sizeof(component.type_name), name_begin, name_end);
  snprintf(component.meta_fn_name, sizeof(component.meta_fn_name), "%s_component_meta", component.type_name);
  component.type_id = ldk_meta_hash_fnv1a32(component.type_name);
  component.first_field = state->field_count;
  component.first_group = state->group_count;

  first_field = state->field_count;
  if (!ldk_meta_parse_struct_body(state, component.type_name, open_brace + 1,
          close_brace, component.first_group))
  {
    return false;
  }

  component.field_count = state->field_count - first_field;
  component.group_count = state->group_count - component.first_group;

  if (!ldk_meta_push_component(state, &component))
  {
    ldk_meta_set_error(state, "failed to push metadata component");
    return false;
  }

  return true;
}

static bool ldk_meta_system_name_is_valid(const char *name)
{
  const char *cursor;

  if (!name || (!isalpha((unsigned char)name[0]) && name[0] != '_'))
  {
    return false;
  }

  cursor = name + 1;
  while (*cursor)
  {
    if (!ldk_meta_is_ident_char(*cursor))
    {
      return false;
    }
    ++cursor;
  }

  return true;
}

static bool ldk_meta_system_callbacks_are_valid(
    LDKMetaState *state, const LDKMetaSystem *system)
{
  if (!state || !system)
  {
    return false;
  }

  if ((system->update[0] && !ldk_meta_system_name_is_valid(system->update)) ||
      (system->initialize[0] &&
          !ldk_meta_system_name_is_valid(system->initialize)) ||
      (system->terminate[0] &&
          !ldk_meta_system_name_is_valid(system->terminate)))
  {
    ldk_meta_set_error(
        state, "system callbacks must be C identifiers");
    return false;
  }

  return true;
}

static bool ldk_meta_system_option_copy(char *out, size_t out_size,
    const char *value, const char *error, LDKMetaState *state)
{
  size_t length;

  if (!out || out_size == 0 || !value || !value[0])
  {
    ldk_meta_set_error(state, error);
    return false;
  }

  length = strlen(value);
  if (length >= out_size)
  {
    ldk_meta_set_error(state, error);
    return false;
  }

  memcpy(out, value, length + 1u);
  return true;
}

static bool ldk_meta_parse_system_options(LDKMetaState *state,
    const char *begin, const char *end, LDKMetaSystem *system)
{
  char buffer[1024];
  char *token;
  size_t length;

  if (!state || !begin || !end || !system || end < begin)
  {
    return false;
  }

  length = (size_t)(end - begin);
  if (length >= sizeof(buffer))
  {
    ldk_meta_set_error(state, "system annotation is too long");
    return false;
  }

  memcpy(buffer, begin, length);
  buffer[length] = 0;
  token = strtok(buffer, " \t\r");
  while (token)
  {
    char *equals = strchr(token, '=');
    char *key;
    char *value;

    if (!equals)
    {
      ldk_meta_set_error(state, "expected key=value in //@system annotation");
      return false;
    }

    *equals = 0;
    key = token;
    value = equals + 1;
    if (!value[0])
    {
      ldk_meta_set_error(state, "empty //@system option value");
      return false;
    }

    if (strcmp(key, "name") == 0)
    {
      if (!ldk_meta_system_option_copy(system->name, sizeof(system->name),
              value, "system name is too long", state))
      {
        return false;
      }
    }
    else if (strcmp(key, "update") == 0)
    {
      if (!ldk_meta_system_option_copy(system->update, sizeof(system->update),
              value, "system update callback is too long", state))
      {
        return false;
      }
    }
    else if (strcmp(key, "initialize") == 0 || strcmp(key, "init") == 0)
    {
      if (!ldk_meta_system_option_copy(system->initialize,
              sizeof(system->initialize), value,
              "system initialize callback is too long", state))
      {
        return false;
      }
    }
    else if (strcmp(key, "terminate") == 0)
    {
      if (!ldk_meta_system_option_copy(system->terminate,
              sizeof(system->terminate), value,
              "system terminate callback is too long", state))
      {
        return false;
      }
    }
    else if (strcmp(key, "components") == 0)
    {
      if (system->component_count)
      {
        ldk_meta_set_error(state, "duplicate components option");
        return false;
      }
      /* components=ID,ID : identifiers only, no spaces or expressions.
       * Do not nest strtok: it would corrupt the outer options parser. */
      const char *cursor = value;
      while (*cursor)
      {
        const char *begin_id = cursor;
        if (!isalpha((unsigned char)*cursor) && *cursor != '_')
        {
          ldk_meta_set_error(state,
              "components expects comma-separated C identifiers without spaces");
          return false;
        }
        while (isalnum((unsigned char)*cursor) || *cursor == '_')
        {
          ++cursor;
        }
        size_t size = (size_t)(cursor - begin_id);
        if (size >= sizeof(system->components[0]) ||
            system->component_count >= 16 ||
            (*cursor && *cursor != ','))
        {
          ldk_meta_set_error(
              state, "invalid components list (maximum 16 identifiers)");
          return false;
        }
        char *id = system->components[system->component_count];
        memcpy(id, begin_id, size);
        id[size] = 0;
        for (u32 n = 0; n < system->component_count; ++n)
        {
          if (strcmp(id, system->components[n]) == 0)
          {
            ldk_meta_set_error(state, "duplicate component requirement");
            return false;
          }
        }
        ++system->component_count;
        if (*cursor == ',')
        {
          ++cursor;
          if (!*cursor)
          {
            ldk_meta_set_error(state, "trailing comma in components list");
            return false;
          }
        }
      }
    }
    else if (strcmp(key, "flags") == 0)
    {
      if (!ldk_meta_system_option_copy(system->flags, sizeof(system->flags),
              value, "system flags expression is too long", state))
      {
        return false;
      }
    }
    else if (strcmp(key, "bucket") == 0)
    {
      if (!ldk_meta_system_option_copy(system->bucket, sizeof(system->bucket),
              value, "system bucket expression is too long", state))
      {
        return false;
      }
    }
    else if (strcmp(key, "order") == 0)
    {
      if (!ldk_meta_system_option_copy(system->order, sizeof(system->order),
              value, "system order expression is too long", state))
      {
        return false;
      }
    }
    else
    {
      ldk_meta_set_error(state, "unknown //@system option");
      return false;
    }

    token = strtok(NULL, " \t\r");
  }

  return true;
}

static bool ldk_meta_push_system(LDKMetaState *state, LDKMetaSystem *system)
{
  LDKMetaSystem *systems;
  const char *identity;

  if (!state || !system)
  {
    return false;
  }

  identity = system->symbol_name;
  system->id = ldk_meta_hash_fnv1a64(identity);
  if (system->id < UINT64_C(0x100))
  {
    ldk_meta_set_error(state, "system hash falls in the reserved ID range");
    return false;
  }

  for (u32 i = 0; i < state->system_count; ++i)
  {
    if (strcmp(state->systems[i].symbol_name, system->symbol_name) == 0 ||
        state->systems[i].id == system->id)
    {
      ldk_meta_error_location(state, system->metadata_path, system->metadata_line);
      ldk_meta_set_error(state, "duplicate system name or system id");
      return false;
    }
  }

  systems = (LDKMetaSystem *)realloc(state->systems,
      ((size_t)state->system_count + 1u) * sizeof(*systems));
  if (!systems)
  {
    ldk_meta_set_error(state, "failed to allocate system metadata");
    return false;
  }

  state->systems = systems;
  state->systems[state->system_count++] = *system;
  return true;
}

static bool ldk_meta_path_is_header(const char *path)
{
  const char *dot = path ? strrchr(path, '.') : NULL;
  return dot && (strcmp(dot, ".h") == 0 || strcmp(dot, ".hpp") == 0 ||
                    strcmp(dot, ".hh") == 0);
}

static bool ldk_meta_parse_system_struct(LDKMetaState *state,
    const char *declaration, const char *path, LDKMetaSystem *system)
{
  const char *cursor = declaration;
  const char *open_brace;
  const char *close_brace;
  const char *name_begin;
  const char *name_end;
  u32 first_field;

  if (strncmp(cursor, "typedef", strlen("typedef")) != 0 ||
      ldk_meta_is_ident_char(cursor[strlen("typedef")]))
  {
    return false;
  }
  cursor += strlen("typedef");
  while (isspace((unsigned char)*cursor))
  {
    ++cursor;
  }
  if (strncmp(cursor, "struct", strlen("struct")) != 0 ||
      ldk_meta_is_ident_char(cursor[strlen("struct")]))
  {
    return false;
  }

  if (!ldk_meta_path_is_header(path))
  {
    ldk_meta_set_error(state, "stateful //@system structs must be declared in a header");
    return false;
  }

  open_brace = strchr(cursor, '{');
  if (!open_brace)
  {
    ldk_meta_set_error(state, "expected '{' in system struct");
    return false;
  }
  close_brace = ldk_meta_find_matching_brace(open_brace);
  if (!close_brace)
  {
    ldk_meta_set_error(state, "unclosed system struct");
    return false;
  }

  name_begin = close_brace + 1;
  while (*name_begin && isspace((unsigned char)*name_begin))
  {
    ++name_begin;
  }
  name_end = name_begin;
  while (*name_end && ldk_meta_is_ident_char(*name_end))
  {
    ++name_end;
  }
  if (name_begin == name_end)
  {
    ldk_meta_set_error(state, "expected typedef name after system struct");
    return false;
  }

  ldk_meta_copy_ident(system->type_name, sizeof(system->type_name),
      name_begin, name_end);
  snprintf(system->symbol_name, sizeof(system->symbol_name), "%s",
      system->type_name);
  if (!system->name[0])
  {
    snprintf(system->name, sizeof(system->name), "%s", system->type_name);
  }
  if (!ldk_meta_system_name_is_valid(system->name))
  {
    ldk_meta_set_error(state, "system name must be a C identifier");
    return false;
  }
  if (!ldk_meta_system_callbacks_are_valid(state, system))
  {
    return false;
  }
  snprintf(system->source_path, sizeof(system->source_path), "%s", path);
  for (char *c = system->source_path; *c; ++c)
  {
    if (*c == '\\')
    {
      *c = '/';
    }
    else if (*c == '"')
    {
      ldk_meta_set_error(state, "system header path contains a quote");
      return false;
    }
  }
  system->stateful = true;
  system->first_field = state->field_count;
  system->first_group = state->group_count;
  first_field = state->field_count;
  if (!ldk_meta_parse_struct_body(state, system->type_name, open_brace + 1,
          close_brace, system->first_group))
  {
    return false;
  }
  system->field_count = state->field_count - first_field;
  system->group_count = state->group_count - system->first_group;

  if (!system->update[0] && !system->initialize[0] && !system->terminate[0])
  {
    ldk_meta_set_error(state,
        "stateful //@system requires update, initialize/init or terminate");
    return false;
  }

  return true;
}

static bool ldk_meta_parse_system_function(LDKMetaState *state,
    const char *declaration, LDKMetaSystem *system)
{
  const char *open_paren = strchr(declaration, '(');
  const char *name_end;
  const char *name_begin;
  char function_name[128];

  if (!open_paren)
  {
    ldk_meta_set_error(state, "expected function declaration after //@system");
    return false;
  }

  name_end = open_paren;
  while (name_end > declaration && isspace((unsigned char)name_end[-1]))
  {
    --name_end;
  }
  name_begin = name_end;
  while (name_begin > declaration && ldk_meta_is_ident_char(name_begin[-1]))
  {
    --name_begin;
  }
  if (name_begin == name_end ||
      (!isalpha((unsigned char)*name_begin) && *name_begin != '_'))
  {
    ldk_meta_set_error(state, "expected function identifier after //@system");
    return false;
  }

  ldk_meta_copy_ident(function_name, sizeof(function_name), name_begin, name_end);
  if (system->update[0])
  {
    ldk_meta_set_error(state,
        "function //@system uses the annotated function as update; remove update=");
    return false;
  }
  snprintf(system->update, sizeof(system->update), "%s", function_name);
  if (!ldk_meta_system_callbacks_are_valid(state, system))
  {
    return false;
  }

  if (system->name[0])
  {
    if (!ldk_meta_system_name_is_valid(system->name))
    {
      ldk_meta_set_error(state,
          "function //@system name must be a C identifier");
      return false;
    }
    snprintf(system->symbol_name, sizeof(system->symbol_name), "%s",
        system->name);
  }
  else
  {
    snprintf(system->symbol_name, sizeof(system->symbol_name), "%s",
        function_name);
    snprintf(system->name, sizeof(system->name), "%s", function_name);
  }

  system->stateful = false;
  return true;
}

static bool ldk_meta_parse_system_at(
    LDKMetaState *state, const char *marker, const char *path)
{
  const char *annotation_begin = marker + strlen("//@system");
  const char *annotation_end = strchr(annotation_begin, '\n');
  const char *declaration;
  LDKMetaSystem system;

  memset(&system, 0, sizeof(system));
  system.metadata_path = state->source_path;
  system.metadata_line = ldk_meta_line_at(state->source_text, marker);
  snprintf(system.flags, sizeof(system.flags), "LDK_SYSTEM_FLAG_ENABLED");
  snprintf(system.bucket, sizeof(system.bucket), "LDK_SYSTEM_BUCKET_UPDATE");
  snprintf(system.order, sizeof(system.order), "0");

  if (!annotation_end)
  {
    annotation_end = annotation_begin + strlen(annotation_begin);
  }
  if (!ldk_meta_parse_system_options(
          state, annotation_begin, annotation_end, &system))
  {
    return false;
  }

  declaration = annotation_end;
  while (*declaration && isspace((unsigned char)*declaration))
  {
    ++declaration;
  }
  if (!*declaration)
  {
    ldk_meta_set_error(state, "missing declaration after //@system");
    return false;
  }

  if (!ldk_meta_parse_system_struct(state, declaration, path, &system))
  {
    if (state->error[0])
    {
      return false;
    }
    if (!ldk_meta_parse_system_function(state, declaration, &system))
    {
      return false;
    }
  }

  return ldk_meta_push_system(state, &system);
}

/* Only the two editor callback signatures are supported. Check types and
 * argument counts independently of parameter names or pointer whitespace.
 * This also prevents emitting an incompatible prototype into the metadata. */
static bool ldk_meta_editor_callback_parameter_matches(
    const char *begin, const char *end, const char *type, bool pointer)
{
  while (begin < end && isspace((unsigned char)*begin)) ++begin;
  size_t length = strlen(type);
  if ((size_t)(end - begin) < length ||
      strncmp(begin, type, length) != 0 ||
      (begin + length < end && ldk_meta_is_ident_char(begin[length])))
  {
    return false;
  }
  begin += length;
  while (begin < end && isspace((unsigned char)*begin)) ++begin;
  if (pointer)
  {
    if (begin >= end || *begin != '*') return false;
    ++begin;
    while (begin < end && isspace((unsigned char)*begin)) ++begin;
  }
  else if (begin < end && *begin == '*')
  {
    return false;
  }
  if (begin >= end || (!isalpha((unsigned char)*begin) && *begin != '_'))
  {
    return false;
  }
  while (begin < end && ldk_meta_is_ident_char(*begin)) ++begin;
  while (begin < end && isspace((unsigned char)*begin)) ++begin;
  return begin == end;
}

static bool ldk_meta_editor_callback_signature_valid(
    const char *declaration, const char *name_begin, const char *open,
    bool system)
{
  const char *end = strchr(open, ')');
  const char *ret_end = name_begin;
  if (!end) return false;
  while (ret_end > declaration && isspace((unsigned char)ret_end[-1])) --ret_end;
  const char *ret_begin = ret_end;
  while (ret_begin > declaration && ldk_meta_is_ident_char(ret_begin[-1])) --ret_begin;
  if ((size_t)(ret_end - ret_begin) != 4u ||
      strncmp(ret_begin, "void", 4u) != 0)
  {
    return false;
  }

  const char *types[3] = {system ? "u64" : "LDKEntity",
      system ? "void" : "float", "float"};
  const bool pointers[3] = {false, system, false};
  const u32 count = system ? 3u : 2u;
  const char *start = open + 1;
  for (u32 i = 0; i < count; ++i)
  {
    const char *stop = start;
    while (stop < end && *stop != ',') ++stop;
    if (!ldk_meta_editor_callback_parameter_matches(
            start, stop, types[i], pointers[i]))
    {
      return false;
    }
    if (i + 1u < count)
    {
      if (stop >= end) return false;
      start = stop + 1;
    }
    else if (stop != end)
    {
      return false;
    }
  }
  return true;
}

/* Editor callbacks are discovered in game sources like function systems.
 * Their names stay as strings in generated metadata: the launcher never
 * acquires a link dependency on editor-only callback implementations. */
static bool ldk_meta_parse_editor_callback_at(
    LDKMetaState *state, const char *marker)
{
  LDKMetaEditorCallback desc = {0};
  desc.source_path = state->source_path;
  desc.source_line = ldk_meta_line_at(state->source_text, marker);
  const char *begin = marker + strlen("//@editor_callback");
  const char *end = strchr(begin, '\n');
  char options[512];
  bool have_owner = false;
  if (!end)
  {
    ldk_meta_set_error(state, "unterminated //@editor_callback");
    return false;
  }
  size_t length = (size_t)(end - begin);
  if (length >= sizeof(options))
  {
    ldk_meta_set_error(state, "editor callback annotation is too long");
    return false;
  }
  memcpy(options, begin, length);
  options[length] = 0;
  char *token = strtok(options, " \t\r");
  while (token)
  {
    char *eq = strchr(token, '=');
    if (!eq || !eq[1])
    {
      ldk_meta_set_error(state, "editor callback requires key=value");
      return false;
    }
    *eq = 0;
    const char *value = eq + 1;
    if (strcmp(token, "component") == 0 || strcmp(token, "system") == 0)
    {
      if (have_owner || strlen(value) >= sizeof(desc.component))
      {
        ldk_meta_set_error(state, "editor callback requires one owner");
        return false;
      }
      have_owner = true;
      snprintf(strcmp(token, "component") == 0 ? desc.component : desc.system,
          sizeof(desc.component), "%s", value);
    }
    else if (strcmp(token, "flags") == 0)
    {
      const char *at = value;
      while (*at)
      {
        const char *comma = strchr(at, ',');
        size_t part = comma ? (size_t)(comma - at) : strlen(at);
        if (part == strlen("Manual") && strncmp(at, "Manual", part) == 0)
        {
          desc.flags |= 1u;
        }
        else if (part == strlen("OnEditorUpdate") &&
            strncmp(at, "OnEditorUpdate", part) == 0)
        {
          desc.flags |= 2u;
        }
        else
        {
          ldk_meta_set_error(state, "invalid editor callback flag");
          return false;
        }
        at += part;
        if (*at == ',') ++at;
      }
    }
    else if (strcmp(token, "label") == 0)
    {
      if (strlen(value) >= sizeof(desc.label))
      {
        ldk_meta_set_error(state, "editor callback label too long");
        return false;
      }
      snprintf(desc.label, sizeof(desc.label), "%s", value);
      for (char *c = desc.label; *c; ++c)
      {
        if (*c == '_') *c = ' ';
      }
    }
    else
    {
      ldk_meta_set_error(state, "unknown editor callback option");
      return false;
    }
    token = strtok(NULL, " \t\r");
  }
  if (!have_owner || desc.flags == 0u)
  {
    ldk_meta_set_error(state, "editor callback requires an owner and flags");
    return false;
  }
  const char *declaration = end + 1;
  while (*declaration && isspace((unsigned char)*declaration)) ++declaration;
  const char *open = strchr(declaration, '(');
  if (!open)
  {
    ldk_meta_set_error(state, "missing editor callback function");
    return false;
  }
  const char *ident_end = open;
  while (ident_end > declaration && isspace((unsigned char)ident_end[-1])) --ident_end;
  const char *ident_begin = ident_end;
  while (ident_begin > declaration && ldk_meta_is_ident_char(ident_begin[-1])) --ident_begin;
  if (ident_end == ident_begin ||
      (size_t)(ident_end - ident_begin) >= sizeof(desc.symbol))
  {
    ldk_meta_set_error(state, "invalid editor callback function identifier");
    return false;
  }
  ldk_meta_copy_ident(desc.symbol, sizeof(desc.symbol), ident_begin, ident_end);
  if (!ldk_meta_editor_callback_signature_valid(
          declaration, ident_begin, open, desc.system[0] != 0))
  {
    snprintf(state->error, sizeof(state->error),
        "editor callback '%s': expected void (%s)", desc.symbol,
        desc.system[0] ? "u64 system_id, void *data, float dt" :
            "LDKEntity entity, float dt");
    return false;
  }
  if (!desc.label[0])
  {
    snprintf(desc.label, sizeof(desc.label), "%s", desc.symbol);
  }
  for (u32 i = 0; i < state->editor_callback_count; ++i)
  {
    if (strcmp(state->editor_callbacks[i].symbol, desc.symbol) == 0)
    {
      ldk_meta_set_error(state, "duplicate editor callback function");
      return false;
    }
  }
  if (state->editor_callback_count == state->editor_callback_capacity)
  {
    u32 next = state->editor_callback_capacity ?
        state->editor_callback_capacity * 2u : 8u;
    LDKMetaEditorCallback *items = realloc(state->editor_callbacks,
        (size_t)next * sizeof(*items));
    if (!items)
    {
      ldk_meta_set_error(state, "out of memory for editor callbacks");
      return false;
    }
    state->editor_callbacks = items;
    state->editor_callback_capacity = next;
  }
  state->editor_callbacks[state->editor_callback_count++] = desc;
  return true;
}

static bool ldk_meta_validate_editor_callbacks(LDKMetaState *state)
{
  for (u32 i = 0; i < state->editor_callback_count; ++i)
  {
    const LDKMetaEditorCallback *cb = &state->editor_callbacks[i];
    bool exists = false;
    if (cb->component[0])
    {
      for (u32 j = 0; j < state->component_count; ++j)
      {
        if (strcmp(cb->component, state->components[j].type_name) == 0)
        {
          exists = true;
          break;
        }
      }
    }
    else
    {
      for (u32 j = 0; j < state->system_count; ++j)
      {
        if (strcmp(cb->system, state->systems[j].symbol_name) == 0)
        {
          exists = true;
          break;
        }
      }
    }
    if (!exists)
    {
      ldk_meta_error_location(state, cb->source_path, cb->source_line);
      snprintf(state->error, sizeof(state->error),
          "editor callback '%s': unknown %s '%s'", cb->symbol,
          cb->component[0] ? "component" : "system",
          cb->component[0] ? cb->component : cb->system);
      return false;
    }
  }
  return true;
}

static bool ldk_meta_parse_file(LDKMetaState* state, const char* path)
{
  char* text = NULL;
  size_t size = 0;
  const char* cursor = NULL;

  if (!ldk_meta_read_file(path, &text, &size))
  {
    ldk_meta_error_location(state, path, 0u);
    ldk_meta_set_error(state, "failed to read input file");
    return false;
  }

  state->source_path = path;
  state->source_text = text;
  cursor = text;
  while (true)
  {
    const char* marker = strstr(cursor, "//@component");

    if (!marker)
    {
      break;
    }

    ldk_meta_error_location(state, path, ldk_meta_line_at(text, marker));
    if (!ldk_meta_parse_component_at(state, marker))
    {
      free(text);
      return false;
    }

    cursor = marker + strlen("//@component");
  }

  cursor = text;
  while ((cursor = strstr(cursor, "//@system")) != NULL)
  {
    ldk_meta_error_location(state, path, ldk_meta_line_at(text, cursor));
    if (!ldk_meta_parse_system_at(state, cursor, path))
    {
      free(text);
      return false;
    }
    cursor += strlen("//@system");
  }

  cursor = text;
  while ((cursor = strstr(cursor, "//@editor_callback")) != NULL)
  {
    ldk_meta_error_location(state, path, ldk_meta_line_at(text, cursor));
    if (!ldk_meta_parse_editor_callback_at(state, cursor))
    {
      free(text);
      return false;
    }
    cursor += strlen("//@editor_callback");
  }

  free(text);
  return true;
}

/* Resolve element types from ordinary typedef structs found in the input
 * headers. No second annotation on the element struct is required. */
static bool ldk_meta_parse_element_struct(LDKMetaState *state,
    const char **files, u32 file_count, const char *type)
{
  LDKMetaComponent meta = {0};
  snprintf(meta.type_name, sizeof(meta.type_name), "%s", type);
  meta.first_field = state->field_count;
  meta.first_group = state->group_count;

  /* Fundamental reflected types are stored directly; the generic Inspector
   * treats each scalar item as a one-field value. */
  LDKMetaField scalar = {0};
  if (ldk_meta_kind_from_type(type, scalar.field_kind,
          sizeof(scalar.field_kind), scalar.widget, sizeof(scalar.widget)) ||
      ldk_meta_enum_find(state, type))
  {
    if (!scalar.field_kind[0])
    {
      snprintf(scalar.field_kind, sizeof(scalar.field_kind), "LDK_FIELD_ENUM");
      snprintf(scalar.widget, sizeof(scalar.widget), "LDK_FIELD_WIDGET_ENUM");
    }
    snprintf(scalar.type_name, sizeof(scalar.type_name), "%s", type);
    snprintf(scalar.field_name, sizeof(scalar.field_name), "value");
    snprintf(scalar.display_name, sizeof(scalar.display_name), "Value");
    if (!ldk_meta_push_field(state, &scalar)) return false;
    meta.field_count = 1u;
    meta.scalar = true;
  }
  else
  {
    bool found = false;
    for (u32 j = 0; j < file_count && !found; ++j)
    {
      char *source = NULL;
      size_t size = 0;
      if (!ldk_meta_read_file(files[j], &source, &size)) return false;
      state->source_path = files[j];
      state->source_text = source;
      const char *cursor = source;
      while ((cursor = strstr(cursor, "typedef struct")) != NULL)
      {
        const char *brace = strchr(cursor, '{');
        if (!brace) break;
        const char *semicolon = strchr(cursor, ';');
        if (semicolon && semicolon < brace) { ++cursor; continue; }
        const char *end = ldk_meta_find_matching_brace(brace);
        if (!end) break;
        const char *tail = end + 1;
        while (isspace((unsigned char)*tail)) ++tail;
        if (strncmp(tail, type, strlen(type)) == 0 &&
            !ldk_meta_is_ident_char(tail[strlen(type)]))
        {
          found = ldk_meta_parse_struct_body(state, type, brace + 1, end,
              meta.first_group);
          if (found)
          {
            meta.field_count = state->field_count - meta.first_field;
            meta.group_count = state->group_count - meta.first_group;
          }
          break;
        }
        cursor = end + 1;
      }
      free(source);
    }
    if (!found)
    {
      snprintf(state->error, sizeof(state->error),
          "unknown array element type '%s' (expected reflected type)", type);
      return false;
    }
  }
  LDKMetaComponent *tmp = realloc(state->structures,
      (state->structure_count + 1u) * sizeof(*tmp));
  if (!tmp) return false;
  state->structures = tmp;
  state->structures[state->structure_count++] = meta;
  return true;
}

static bool ldk_meta_resolve_array_structs(LDKMetaState *state,
    const char **files, u32 file_count)
{
  /* Fields can be appended while parsing element structs. */
  for (u32 i = 0; i < state->field_count; ++i)
  {
    LDKMetaField *field = &state->fields[i];
    if (!field->element_type[0]) continue;
    bool found = false;
    for (u32 j = 0; j < state->structure_count; ++j)
      if (strcmp(state->structures[j].type_name, field->element_type) == 0)
        found = true;
    if (!found)
    {
      /* Resolving this element can append to state->fields, which may move
       * under realloc. Keep the type name outside that array for the entire
       * parse, rather than passing a pointer into field->element_type. */
      char element_type[sizeof(field->element_type)];
      memcpy(element_type, field->element_type, sizeof(element_type));
      ldk_meta_error_location(state, field->source_path, field->source_line);
      if (!ldk_meta_parse_element_struct(state, files, file_count,
              element_type)) return false;
    }
  }
  for (u32 n = 0; n < state->structure_count; ++n)
  {
    const LDKMetaComponent *element = &state->structures[n];
    for (u32 f = 0; f < element->field_count; ++f)
    {
      if (state->fields[element->first_field + f].element_type[0])
      {
        snprintf(state->error, sizeof(state->error),
            "nested reflected XArray fields are not yet supported (%s)",
            element->type_name);
        ldk_meta_error_location(state,
            state->fields[element->first_field + f].source_path,
            state->fields[element->first_field + f].source_line);
        return false;
      }
    }
  }
  return true;
}

static u32 ldk_meta_emit_flags(u32 flags)
{
  u32 result = 0u;

  if ((flags & LDK_META_FLAG_READONLY) != 0u)
  {
    result |= 1u;
  }

  if ((flags & LDK_META_FLAG_RUNTIME) != 0u)
  {
    result |= 2u;
  }

  if ((flags & LDK_META_FLAG_HEADLINE) != 0u)
  {
    result |= 4u;
  }

  if ((flags & LDK_META_FLAG_HEADER_TOGGLE) != 0u)
  {
    result |= 8u;
  }

  return result;
}

static bool ldk_meta_check_collisions(LDKMetaState* state)
{
  u32 i = 0;

  for (i = 0; i < state->component_count; i++)
  {
    u32 j = i + 1u;

    while (j < state->component_count)
    {
      if (state->components[i].type_id == state->components[j].type_id)
      {
        ldk_meta_error_location(state,
            state->components[j].source_path, state->components[j].source_line);
        snprintf(
            state->error,
            sizeof(state->error),
            "component type hash collision: %s and %s",
            state->components[i].type_name,
            state->components[j].type_name);
        return false;
      }

      j += 1u;
    }
  }

  return true;
}

static void ldk_meta_write_groups(FILE *out, LDKMetaState *state,
    u32 first_group, u32 group_count)
{
  if (!group_count)
  {
    return;
  }

  fprintf(out, "  static const LDKComponentGroupMeta groups[] =\n");
  fprintf(out, "  {\n");
  for (u32 i = 0; i < group_count; ++i)
  {
    const LDKMetaGroup *group = &state->groups[first_group + i];
    fprintf(out, "    { ");
    ldk_meta_write_c_string(out, group->name);
    fprintf(out, ", ");
    if (group->parent_index >= 0)
    {
      fprintf(out, "&groups[%d]", group->parent_index);
    }
    else
    {
      fprintf(out, "NULL");
    }
    fprintf(out, " },\n");
  }
  fprintf(out, "  };\n\n");
}

static bool ldk_meta_write_header(LDKMetaState* state, const char* output_path)
{
  FILE* out = NULL;
  u32 i = 0;

  out = fopen(output_path, "wb");
  if (!out)
  {
    ldk_meta_set_error(state, "failed to open output header");
    return false;
  }

  fprintf(out, "#ifndef LDK_COMPONENTS_GENERATED_H\n");
  fprintf(out, "#define LDK_COMPONENTS_GENERATED_H\n");
  fprintf(out, "//----------------------------------------------------------\n");
  fprintf(out, "// Generated by ldk comet tool.\n");
  fprintf(out, "// DO NOT EDIT MANUALLY!\n");
  fprintf(out, "// ----------------------------------------------------------\n\n");
  fprintf(out, "#include <ldk_common.h>\n");
  fprintf(out, "#include <ldk_game.h>\n");
  fprintf(out, "#include <stddef.h>\n#include <string.h>\n");
  fprintf(out, "#include <editor/ldk_component_metadata.h>\n");
  fprintf(out, "#include <editor/ldk_editor_callback.h>\n\n");


  for (i = 0; i < state->component_count; i++)
  {
    LDKMetaComponent* component = &state->components[i];

    fprintf(
        out,
        "#define LDK_COMPONENT_%s 0x%08Xu\n",
        component->type_name,
        component->type_id);
  }

  fprintf(out, "\n#define ldk_component_type(T) LDK_COMPONENT_##T\n\n");
  for (i = 0; i < state->system_count; ++i)
  {
    LDKMetaSystem *system = &state->systems[i];
    const char *initialize = system->initialize[0] ? system->initialize : "NULL";
    const char *update = system->update[0] ? system->update : "NULL";
    const char *terminate = system->terminate[0] ? system->terminate : "NULL";
    fprintf(out, "#define LDK_SYSTEM_%s 0x%016llxULL\n",
        system->symbol_name, (unsigned long long)system->id);
    char requirements[180] = "NULL";
    if (system->component_count)
    {
      snprintf(requirements, sizeof(requirements),
          "ldk_system_components_%s", system->symbol_name);
      fprintf(out, "static const u32 %s[] = {", requirements);
      for (u32 n = 0; n < system->component_count; ++n)
      {
        fprintf(out, "%s%s", n ? ", " : "", system->components[n]);
      }
      fprintf(out, "};\n");
    }
    if (system->stateful)
    {
      fprintf(out,
          "#define LDK_SYSTEM_DESC_%s "
          "(&(const LDKSystemDesc){.id = LDK_SYSTEM_%s, .name = \"%s\", "
          ".flags = %s, .bucket = %s, .order = %s, .data_size = sizeof(%s), "
          ".initialize = %s, .update = %s, .terminate = %s, "
          ".component_types = %s, .component_count = %uu})\n",
          system->symbol_name, system->symbol_name, system->name,
          system->flags, system->bucket, system->order, system->type_name,
          initialize, update, terminate, requirements, system->component_count);
    }
    else
    {
      fprintf(out,
          "#define LDK_SYSTEM_DESC_%s "
          "(&(const LDKSystemDesc){.id = LDK_SYSTEM_%s, .name = \"%s\", "
          ".flags = %s, .bucket = %s, .order = %s, .data_size = 0u, "
          ".initialize = %s, .update = %s, .terminate = %s, "
          ".component_types = %s, .component_count = %uu})\n",
          system->symbol_name, system->symbol_name, system->name,
          system->flags, system->bucket, system->order,
          initialize, update, terminate, requirements, system->component_count);
    }
  }
  fprintf(out, "\n#define ldk_system_id(T) LDK_SYSTEM_##T\n");
  fprintf(out, "#define ldk_system_desc(T) LDK_SYSTEM_DESC_##T\n\n");
  if (state->editor_callback_count)
  {
    fprintf(out, "#ifdef LDK_EDITOR\n");
    for (i = 0; i < state->editor_callback_count; ++i)
    {
      const LDKMetaEditorCallback *cb = &state->editor_callbacks[i];
      if (cb->system[0])
      {
        fprintf(out, "LDK_GAME_API void %s(u64 system_id, void *data, float dt);\n",
            cb->symbol);
      }
      else
      {
        fprintf(out, "LDK_GAME_API void %s(LDKEntity entity, float dt);\n",
            cb->symbol);
      }
    }
    fprintf(out, "#endif\n\n");
  }
  fprintf(out, "\n#ifdef LDK_COMPONENT_METADATA_IMPLEMENTATION\n\n");
  ldk_meta_write_enums(out, state);

  for (u32 n = 0; n < state->structure_count; ++n)
    fprintf(out, "static const LDKComponentMeta *ldk_array_element_%s(void);\n",
        state->structures[n].type_name);
  fprintf(out, "\n");
  for (u32 n = 0; n < state->structure_count; ++n)
  {
    const LDKMetaComponent *element = &state->structures[n];
    fprintf(out, "static const LDKComponentMeta *ldk_array_element_%s(void)\n{\n",
        element->type_name);
    fprintf(out, "  static const LDKComponentFieldMeta fields[] = {\n");
    for (u32 f = 0; f < element->field_count; ++f)
    {
      const LDKMetaField *field = &state->fields[element->first_field + f];
      fprintf(out, "    { \"%s\", %s, ", field->field_name, field->field_kind);
      if (element->scalar) fprintf(out, "0u");
      else fprintf(out, "offsetof(%s, %s)", element->type_name,
          field->field_name);
      fprintf(out, ", %uu, %s, %.9ff, %.9ff, ",
          ldk_meta_emit_flags(field->flags), field->widget,
          field->has_min ? field->min_value : 0.0f,
          field->has_max ? field->max_value : 0.0f);
      ldk_meta_write_enum_reference(out, state, field);
      fprintf(out, ", NULL, ");
      ldk_meta_write_c_string(out, field->display_name);
      fprintf(out, ", NULL, NULL },\n");
    }
    fprintf(out, "  };\n  static const LDKComponentMeta meta = {\"%s\", 0u, sizeof(%s), fields, %uu, NULL, 0u, NULL, 0u};\n",
        element->type_name, element->type_name, element->field_count);
    fprintf(out, "  return &meta;\n}\n\n");
  }

  for (i = 0; i < state->component_count; i++)
  {
    LDKMetaComponent* component = &state->components[i];
    u32 field_index = 0;

    fprintf(out, "static inline const LDKComponentMeta* %s(void)\n", component->meta_fn_name);
    fprintf(out, "{\n");
    ldk_meta_write_groups(out, state, component->first_group, component->group_count);
    if (component->system_count)
    {
      fprintf(out, "  static const u64 required_systems[] = {");
      for (u32 n = 0; n < component->system_count; ++n)
        fprintf(out, "%s0x%016llxULL", n ? ", " : "",
            (unsigned long long)component->system_ids[n]);
      fprintf(out, "};\n");
    }
    for (u32 f = 0; f < component->field_count; ++f)
    {
      const LDKMetaField *field = &state->fields[component->first_field + f];
      if (!field->element_type[0]) continue;
      fprintf(out, "  static const LDKArrayFieldMeta array_%u = {ldk_array_element_%s, ",
          f, field->element_type);
      fprintf(out, "%s, %s, ", field->array_initializer[0] ? field->array_initializer : "NULL",
          field->array_changed[0] ? field->array_changed : "NULL");
      if (field->array_limit[0]) ldk_meta_write_c_string(out, field->array_limit);
      else fprintf(out, "NULL");
      fprintf(out, ", %uu, %s", field->array_max_count,
          field->array_stable ? "true" : "false");
      fprintf(out, "};\n");
    }
    /* A component can expose no reflected fields (for example, an opaque
     * built-in editor component). Do not emit a zero-length C array: MSVC
     * does not guarantee support for that extension. */
    if (component->field_count)
    {
      fprintf(out, "  static const LDKComponentFieldMeta fields[] =\n");
      fprintf(out, "  {\n");
    }

    for (field_index = 0; field_index < component->field_count; field_index++)
    {
      LDKMetaField* field = &state->fields[component->first_field + field_index];
      u32 emitted_flags = ldk_meta_emit_flags(field->flags);
      float min_value = field->has_min ? field->min_value : 0.0f;
      float max_value = field->has_max ? field->max_value : 0.0f;

      fprintf(
          out,
          "    { \"%s\", %s, offsetof(%s, %s), %uu, %s, %.9ff, %.9ff, ",
          field->field_name,
          field->field_kind,
          component->type_name,
          field->field_name,
          emitted_flags,
          field->widget,
          min_value,
          max_value);
      ldk_meta_write_enum_reference(out, state, field);
      fprintf(out, ", ");
      if (field->group_index >= 0)
      {
        fprintf(out, "&groups[%d]", field->group_index);
      }
      else
      {
        fprintf(out, "NULL");
      }
      fprintf(out, ", ");
      ldk_meta_write_c_string(out, field->display_name);
      fprintf(out, ", ");
      if (field->widget_source[0])
      {
        ldk_meta_write_c_string(out, field->widget_source);
      }
      else
      {
        fprintf(out, "NULL");
      }
      fprintf(out, ", %s", field->element_type[0] ? "" : "NULL");
      if (field->element_type[0]) fprintf(out, "&array_%u", field_index);
      fprintf(out, " },\n");
    }

    if (component->field_count)
      fprintf(out, "  };\n\n");
    fprintf(out, "  static const LDKComponentMeta meta =\n");
    fprintf(out, "  {\n");
    fprintf(out, "    \"%s\",\n", component->type_name);
    fprintf(out, "    ldk_component_type(%s),\n", component->type_name);
    fprintf(out, "    sizeof(%s),\n", component->type_name);
    fprintf(out, "    %s,\n", component->field_count ? "fields" : "NULL");
    fprintf(out, "    %uu,\n", component->field_count);
    if (component->group_count)
    {
      fprintf(out, "    groups,\n");
    }
    else
    {
      fprintf(out, "    NULL,\n");
    }
    fprintf(out, "    %uu,\n", component->group_count);
    fprintf(out, "    %s,\n", component->system_count ? "required_systems" : "NULL");
    fprintf(out, "    %uu\n", component->system_count);
    fprintf(out, "  };\n\n");
    fprintf(out, "  return &meta;\n");
    fprintf(out, "}\n\n");
  }

  fprintf(out, "u32 game_component_metadata_count(void)\n");
  fprintf(out, "{\n");
  fprintf(out, "  return %uu;\n", state->component_count);
  fprintf(out, "}\n\n");

  fprintf(out, "const LDKComponentMeta* game_component_metadata_get(u32 index)\n");
  fprintf(out, "{\n");
  fprintf(out, "  switch (index)\n");
  fprintf(out, "  {\n");

  for (i = 0; i < state->component_count; i++)
  {
    LDKMetaComponent* component = &state->components[i];

    fprintf(out, "    case %uu:\n", i);
    fprintf(out, "      return %s();\n\n", component->meta_fn_name);
  }

  fprintf(out, "    default:\n");
  fprintf(out, "      return NULL;\n");
  fprintf(out, "  }\n");
  fprintf(out, "}\n\n");

  for (i = 0; i < state->system_count; ++i)
  {
    LDKMetaSystem *system = &state->systems[i];

    fprintf(out, "static inline const LDKSystemMeta *%s_system_meta(void)\n",
        system->symbol_name);
    fprintf(out, "{\n");
    if (system->stateful)
    {
      ldk_meta_write_groups(out, state, system->first_group, system->group_count);
    }
    if (system->stateful && system->field_count)
    {
      for (u32 f = 0; f < system->field_count; ++f)
      {
        const LDKMetaField *field = &state->fields[system->first_field + f];
        if (!field->element_type[0]) continue;
        fprintf(out, "  static const LDKArrayFieldMeta array_%u = {ldk_array_element_%s, ",
            f, field->element_type);
        fprintf(out, "%s, %s, ", field->array_initializer[0]
            ? field->array_initializer : "NULL", field->array_changed[0]
            ? field->array_changed : "NULL");
        if (field->array_limit[0]) ldk_meta_write_c_string(out, field->array_limit);
        else fprintf(out, "NULL");
        fprintf(out, ", %uu, %s};\n", field->array_max_count,
            field->array_stable ? "true" : "false");
      }
      fprintf(out, "  static const LDKComponentFieldMeta fields[] =\n");
      fprintf(out, "  {\n");
      for (u32 field_index = 0; field_index < system->field_count; ++field_index)
      {
        LDKMetaField *field =
            &state->fields[system->first_field + field_index];
        u32 emitted_flags = ldk_meta_emit_flags(field->flags);
        float min_value = field->has_min ? field->min_value : 0.0f;
        float max_value = field->has_max ? field->max_value : 0.0f;

        fprintf(out,
            "    { \"%s\", %s, offsetof(%s, %s), %uu, %s, %.9ff, %.9ff, ",
            field->field_name, field->field_kind, system->type_name,
            field->field_name, emitted_flags, field->widget, min_value,
            max_value);
        ldk_meta_write_enum_reference(out, state, field);
        fprintf(out, ", ");
        if (field->group_index >= 0)
        {
          fprintf(out, "&groups[%d]", field->group_index);
        }
        else
        {
          fprintf(out, "NULL");
        }
        fprintf(out, ", ");
        ldk_meta_write_c_string(out, field->display_name);
        fprintf(out, ", ");
        if (field->widget_source[0])
        {
          ldk_meta_write_c_string(out, field->widget_source);
        }
        else
        {
          fprintf(out, "NULL");
        }
        if (field->element_type[0]) fprintf(out, ", &array_%u", field_index);
        else fprintf(out, ", NULL");
        fprintf(out, " },\n");
      }
      fprintf(out, "  };\n\n");
    }

    fprintf(out, "  static const LDKSystemMeta meta =\n");
    fprintf(out, "  {\n");
    fprintf(out, "    \"%s\",\n", system->name);
    fprintf(out, "    ldk_system_id(%s),\n", system->symbol_name);
    fprintf(out, "    %s,\n", system->flags);
    if (system->stateful)
    {
      fprintf(out, "    sizeof(%s),\n", system->type_name);
    }
    else
    {
      fprintf(out, "    0u,\n");
    }
    if (system->stateful && system->field_count)
    {
      fprintf(out, "    fields,\n");
    }
    else
    {
      fprintf(out, "    NULL,\n");
    }
    fprintf(out, "    %uu,\n", system->field_count);
    if (system->stateful && system->group_count)
    {
      fprintf(out, "    groups,\n");
    }
    else
    {
      fprintf(out, "    NULL,\n");
    }
    fprintf(out, "    %uu\n", system->group_count);
    fprintf(out, "  };\n\n");
    fprintf(out, "  return &meta;\n");
    fprintf(out, "}\n\n");
  }

  fprintf(out, "u32 game_system_metadata_count(void)\n");
  fprintf(out, "{\n");
  fprintf(out, "  return %uu;\n", state->system_count);
  fprintf(out, "}\n\n");
  fprintf(out, "const LDKSystemMeta *game_system_metadata_get(u32 index)\n");
  fprintf(out, "{\n");
  fprintf(out, "  switch (index)\n");
  fprintf(out, "  {\n");
  for (i = 0; i < state->system_count; ++i)
  {
    fprintf(out, "    case %uu:\n", i);
    fprintf(out, "      return %s_system_meta();\n\n",
        state->systems[i].symbol_name);
  }
  fprintf(out, "    default:\n");
  fprintf(out, "      return NULL;\n");
  fprintf(out, "  }\n");
  fprintf(out, "}\n\n");

  for (i = 0; i < state->system_count; ++i)
  {
    const LDKMetaSystem *system = &state->systems[i];
    if (system->initialize[0])
    {
      fprintf(out, "extern int %s(void *data);\n", system->initialize);
    }
    if (system->update[0])
    {
      fprintf(out,
          "extern void %s(void *data, "
          "const LDKEntityGroup *group, float dt);\n",
          system->update);
    }
    if (system->terminate[0])
    {
      fprintf(out, "extern void %s(void *data);\n", system->terminate);
    }
  }
  if (state->system_count)
  {
    fprintf(out, "\n");
  }

  fprintf(out, "u32 game_system_descriptor_count(void)\n");
  fprintf(out, "{\n");
  fprintf(out, "  return %uu;\n", state->system_count);
  fprintf(out, "}\n\n");

  fprintf(out,
      "bool game_system_descriptor_get(u32 index, LDKSystemDesc *out)\n");
  fprintf(out, "{\n");
  fprintf(out, "  if (!out)\n");
  fprintf(out, "  {\n");
  fprintf(out, "    return false;\n");
  fprintf(out, "  }\n\n");
  fprintf(out, "  switch (index)\n");
  fprintf(out, "  {\n");
  for (i = 0; i < state->system_count; ++i)
  {
    fprintf(out, "    case %uu:\n", i);
    fprintf(out, "      *out = *ldk_system_desc(%s);\n",
        state->systems[i].symbol_name);
    fprintf(out, "      return true;\n\n");
  }
  fprintf(out, "    default:\n");
  fprintf(out, "      return false;\n");
  fprintf(out, "  }\n");
  fprintf(out, "}\n\n");

  fprintf(out, "u32 game_editor_callback_metadata_count(void)\n");
  fprintf(out, "{\n  return %uu;\n}\n\n", state->editor_callback_count);
  fprintf(out, "const LDKEditorCallbackMeta *game_editor_callback_metadata_get(u32 index)\n");
  fprintf(out, "{\n");
  if (state->editor_callback_count)
  {
    fprintf(out, "  static const LDKEditorCallbackMeta callbacks[] =\n  {\n");
    for (i = 0; i < state->editor_callback_count; ++i)
    {
      const LDKMetaEditorCallback *cb = &state->editor_callbacks[i];
      fprintf(out, "    { ");
      ldk_meta_write_c_string(out, cb->label);
      fprintf(out, ", ");
      ldk_meta_write_c_string(out, cb->symbol);
      fprintf(out, ", %s, %uu, ", cb->component[0] ?
          "LDK_EDITOR_CALLBACK_COMPONENT" : "LDK_EDITOR_CALLBACK_SYSTEM",
          cb->flags);
      if (cb->component[0])
      {
        fprintf(out, "ldk_component_type(%s), 0ULL", cb->component);
      }
      else
      {
        fprintf(out, "0u, ldk_system_id(%s)", cb->system);
      }
      fprintf(out, " },\n");
    }
    fprintf(out, "  };\n");
    fprintf(out, "  return index < %uu ? &callbacks[index] : NULL;\n",
        state->editor_callback_count);
  }
  else
  {
    fprintf(out, "  (void)index;\n  return NULL;\n");
  }
  fprintf(out, "}\n\n");

  /* Engine metadata can dispatch engine-owned editor callbacks directly.
   * Game callbacks retain their existing DLL symbol lookup. */
  fprintf(out, "#ifdef LDK_EDITOR\n");
  fprintf(out, "LDKEditorComponentCallbackFn game_editor_component_callback_function_get(u32 index)\n{\n  switch (index)\n  {\n");
  for (i = 0; i < state->editor_callback_count; ++i)
  {
    if (state->editor_callbacks[i].component[0])
    {
      fprintf(out, "    case %uu: return %s;\n", i,
          state->editor_callbacks[i].symbol);
    }
  }
  fprintf(out, "    default: return NULL;\n  }\n}\n\n");
  fprintf(out, "LDKEditorSystemCallbackFn game_editor_system_callback_function_get(u32 index)\n{\n  switch (index)\n  {\n");
  for (i = 0; i < state->editor_callback_count; ++i)
  {
    if (state->editor_callbacks[i].system[0])
    {
      fprintf(out, "    case %uu: return %s;\n", i,
          state->editor_callbacks[i].symbol);
    }
  }
  fprintf(out, "    default: return NULL;\n  }\n}\n#endif\n\n");

  fprintf(out, "#endif // LDK_COMPONENT_METADATA_IMPLEMENTATION \n");
  fprintf(out, "#endif // LDK_COMPONENTS_GENERATED_H\n");

  fclose(out);
  return true;
}

/* A region picker reads another reflected field in the same object. Enforce
 * that both fields have the required types before generating C metadata. */
static void ldk_meta_print_error(const LDKMetaState *state, const char *fallback)
{
  const char *path = state->error_path ? state->error_path : fallback;
  if (path && state->error_line)
  {
    fprintf(stderr, "%s:%u: error: %s\n", path, state->error_line, state->error);
  }
  else
  {
    fprintf(stderr, "%s: error: %s\n", path ? path : "comet", state->error);
  }
}

static bool ldk_meta_validate_atlas_region_fields(LDKMetaState *state)
{
  u32 owner_count = state->component_count + state->system_count;
  for (u32 owner = 0; owner < owner_count; ++owner)
  {
    u32 start;
    u32 count;
    const char *owner_name;
    if (owner < state->component_count)
    {
      const LDKMetaComponent *component = &state->components[owner];
      start = component->first_field;
      count = component->field_count;
      owner_name = component->type_name;
    }
    else
    {
      const LDKMetaSystem *system =
          &state->systems[owner - state->component_count];
      start = system->first_field;
      count = system->field_count;
      owner_name = system->type_name;
    }
    for (u32 i = 0; i < count; ++i)
    {
      const LDKMetaField *field = &state->fields[start + i];
      bool is_region = strcmp(field->widget,
          "LDK_FIELD_WIDGET_ATLAS_REGION") == 0;
      if (!is_region && !field->widget_source[0])
      {
        continue;
      }
      if (!is_region || strcmp(field->field_kind, "LDK_FIELD_U64") != 0 ||
          !field->widget_source[0])
      {
        snprintf(state->error, sizeof(state->error),
            "%s.%s: ATLAS_REGION requires a u64 field with source=<atlas field>",
            owner_name, field->field_name);
        ldk_meta_error_location(state, field->source_path, field->source_line);
        return false;
      }
      bool found = false;
      for (u32 j = 0; j < count; ++j)
      {
        const LDKMetaField *source = &state->fields[start + j];
        if (strcmp(source->field_name, field->widget_source) == 0 &&
            strcmp(source->field_kind, "LDK_FIELD_ASSET_TEXTURE_ATLAS") == 0)
        {
          found = true;
          break;
        }
      }
      if (!found)
      {
        snprintf(state->error, sizeof(state->error),
            "%s.%s: atlas source '%s' must be a reflected LDKAssetTextureAtlas field",
            owner_name, field->field_name, field->widget_source);
        ldk_meta_error_location(state, field->source_path, field->source_line);
        return false;
      }
    }
  }
  return true;
}

static bool ldk_meta_resolve_component_systems(LDKMetaState *state,
    const LDKMetaState *external)
{
  for (u32 i = 0; i < state->component_count; ++i)
  {
    LDKMetaComponent *component = &state->components[i];
    for (u32 n = 0; n < component->system_count; ++n)
    {
      const char *name = component->systems[n];
      u64 id = 0;
      const LDKMetaState *catalogs[] = {state, external};
      bool ambiguous = false;
      for (u32 c = 0; c < 2u; ++c)
      {
        const LDKMetaState *catalog = catalogs[c];
        if (!catalog) continue;
        for (u32 j = 0; j < catalog->system_count; ++j)
        {
          const LDKMetaSystem *system = &catalog->systems[j];
          if (strcmp(name, system->name) != 0 &&
              strcmp(name, system->symbol_name) != 0) continue;
          if (id) ambiguous = true;
          id = system->id;
        }
      }
      bool duplicate = false;
      for (u32 j = 0; j < n; ++j)
        if (component->system_ids[j] == id) duplicate = true;
      if (!id || ambiguous || duplicate)
      {
        ldk_meta_error_location(state, component->source_path,
            component->source_line);
        snprintf(state->error, sizeof(state->error),
            "component '%s': %s system '%s'", component->type_name,
            ambiguous ? "ambiguous" : duplicate ? "duplicate" : "unknown", name);
        return false;
      }
      component->system_ids[n] = id;
    }
  }
  return true;
}

static bool ldk_meta_generate_header_with_external_systems(
    const char **input_files, u32 input_file_count, const char *output_header_path,
    const char **external_files, u32 external_file_count)
{
  LDKMetaState state;
  LDKMetaState external = {0};
  u32 i = 0;
  bool ok = true;

  memset(&state, 0, sizeof(state));

  if (!input_files || input_file_count == 0u || !output_header_path)
  {
    return false;
  }

  /* Discover enum types before fields, independent of input order. */
  for (i = 0; i < input_file_count; ++i)
  {
    if (!ldk_meta_parse_enums(&state, input_files[i]))
    {
      ldk_meta_print_error(&state, input_files[i]);
      ok = false;
      break;
    }
  }

  for (i = 0; ok && i < input_file_count; i++)
  {
    if (!ldk_meta_parse_file(&state, input_files[i]))
    {
      ldk_meta_print_error(&state, input_files[i]);
      ok = false;
      break;
    }
  }

  if (ok && !ldk_meta_resolve_array_structs(&state, input_files, input_file_count))
  {
    ldk_meta_print_error(&state, NULL);
    ok = false;
  }

  if (ok && !ldk_meta_check_collisions(&state))
  {
    ldk_meta_print_error(&state, NULL);
    ok = false;
  }

  /* Parse native declarations in a separate catalog: they must not be
   * emitted again in the game-generated metadata. */
  for (u32 j = 0; ok && j < external_file_count; ++j)
  {
    if (!ldk_meta_parse_enums(&external, external_files[j]))
    {
      ldk_meta_print_error(&external, external_files[j]);
      ok = false;
    }
  }
  for (u32 j = 0; ok && j < external_file_count; ++j)
  {
    if (!ldk_meta_parse_file(&external, external_files[j]))
    {
      ldk_meta_print_error(&external, external_files[j]);
      ok = false;
    }
  }
  if (ok && !ldk_meta_resolve_component_systems(&state, &external))
  {
    ldk_meta_print_error(&state, NULL);
    ok = false;
  }

  if (ok && !ldk_meta_validate_editor_callbacks(&state))
  {
    ldk_meta_print_error(&state, NULL);
    ok = false;
  }

  if (ok)
  {
    for (u32 j = 0; j < state.field_count; ++j)
    {
      const LDKMetaField *field = &state.fields[j];
      if (!field->element_type[0] || !field->array_limit[0]) continue;
      bool found = false;
      for (u32 k = 0; k < state.field_count; ++k)
      {
        const LDKMetaField *candidate = &state.fields[k];
        if (strcmp(candidate->component_name, field->component_name) == 0 &&
            strcmp(candidate->field_name, field->array_limit) == 0 &&
            strcmp(candidate->field_kind, "LDK_FIELD_U32") == 0)
        {
          found = true;
          break;
        }
      }
      if (!found)
      {
        snprintf(state.error, sizeof(state.error),
            "%s.%s: limit_field must reference a reflected u32 field (%s)",
            field->component_name, field->field_name, field->array_limit);
        ldk_meta_error_location(&state, field->source_path, field->source_line);
        ok = false;
        break;
      }
    }
    if (!ok) ldk_meta_print_error(&state, NULL);
  }

  if (ok && !ldk_meta_validate_atlas_region_fields(&state))
  {
    ldk_meta_print_error(&state, NULL);
    ok = false;
  }

  // print components found
  for (u32 i = 0; i < state.component_count; i++)
  {
    LDKMetaComponent* meta = &state.components[i];
    printf(" Component %d/%d - %s : 0x%X\n",
           (i+1), state.component_count,
           (const char*)&meta->type_name[0],
           state.components[i].type_id);
  }

  for (u32 i = 0; i < state.system_count; ++i)
  {
    printf(" System %u/%u - %s : 0x%016llX\n", i + 1u,
        state.system_count, state.systems[i].name,
        (unsigned long long)state.systems[i].id);
  }

  if (ok && !ldk_meta_write_header(&state, output_header_path))
  {
    ldk_meta_print_error(&state, NULL);
    ok = false;
  }

  free(state.structures);
  free(state.components);
  free(state.fields);
  free(state.groups);
  free(state.systems);
  free(state.enums);
  free(state.editor_callbacks);
  free(external.structures);
  free(external.components);
  free(external.fields);
  free(external.groups);
  free(external.systems);
  free(external.enums);
  free(external.editor_callbacks);

  return ok;
}


bool ldk_meta_generate_header(const char **input_files, u32 input_file_count,
    const char *output_header_path)
{
  return ldk_meta_generate_header_with_external_systems(input_files,
      input_file_count, output_header_path, NULL, 0u);
}

#ifndef LDK_COMET_NO_MAIN
void show_usage()
{
  printf("usage\ncmg output_file <files>\n");
  printf("<files> is a list of C headers and sources\n");
  printf("Optional: --external-systems <native headers>\n");
}

int main(i32 argc, const char** argv)
{
  if (argc < 3)
  {
    show_usage();
    return 1;
  }

  u32 num_files = (u32)(argc - 2);
  const char** files = &argv[2];
  const char **external_files = NULL;
  u32 external_count = 0;
  for (u32 i = 0; i < num_files; ++i)
  {
    if (strcmp(files[i], "--external-systems") == 0)
    {
      external_files = files + i + 1u;
      external_count = num_files - i - 1u;
      num_files = i;
      break;
    }
  }
  XTimer timer;

  x_timer_start(&timer);
  bool success = ldk_meta_generate_header_with_external_systems(
      files, num_files, argv[1], external_files, external_count);
  XTime elapsed = x_timer_elapsed(&timer);
  double milliseconds = x_time_milliseconds(elapsed);

  if (success)
  {
    printf("Component/system metadata extraction finished in %f milliseconds\n", milliseconds);
    return 0;
  }

  fprintf(stderr, "Metadata extraction failed.\n");
  return 1;
}

#endif // LDK_COMET_NO_MAIN
