#include "ldk_comet_internal.h"

bool ldk_meta_kind_from_type(const char* type_name, char* out_kind, size_t out_size, char* out_widget, size_t out_widget_size)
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

bool ldk_meta_apply_inspect_annotation(LDKMetaState *state,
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

