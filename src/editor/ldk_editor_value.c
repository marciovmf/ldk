#include "ldk_editor_value.h"
#include <stdx/stdx_math.h>
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

size_t ldki_editor_value_size(LDKTypeRef type)
{
  switch (type)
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
  default: return 0u;
  }
}

bool ldki_editor_value_supported(LDKTypeRef type)
{
  return type == LDK_FIELD_STRING || ldki_editor_value_size(type) != 0u;
}

LDKUIInputType ldki_editor_value_input_type(LDKFieldType type)
{
  switch (type)
  {
  case LDK_FIELD_I32: case LDK_FIELD_ENUM: return LDK_UI_INPUT_TYPE_INTEGER;
  case LDK_FIELD_U32: case LDK_FIELD_U64: return LDK_UI_INPUT_TYPE_UNSIGNED_INTEGER;
  case LDK_FIELD_FLOAT: return LDK_UI_INPUT_TYPE_DECIMAL;
  default: return LDK_UI_INPUT_TYPE_TEXT;
  }
}

bool ldki_editor_value_parse_float(const char *text, float *out, bool strict)
{
  if (!text || !out) return false;
  char *end;
  float value = strtof(text, &end);
  if (end == text) return false;
  if (strict)
  {
    while (isspace((unsigned char)*end)) ++end;
    if (*end || !isfinite(value)) return false;
  }
  *out = value;
  return true;
}

bool ldki_editor_value_float_edit(const LDKEditorValueControls *controls,
    u32 index, float *value)
{
  char buffer[64];
  float parsed;
  if (!controls || !controls->number || !value) return false;
  if (controls->defer_float_format) buffer[0] = 0;
  else if (controls->strict) snprintf(buffer, sizeof(buffer), "%.9g", (double)*value);
  else ldk_ui_format_float(buffer, sizeof(buffer), *value);
  u32 result = controls->number(controls->user, LDK_FIELD_FLOAT, index,
      buffer, sizeof(buffer), value);
  if (!(result & LDK_UI_INPUT_BOX_CHANGED) ||
      !ldki_editor_value_parse_float(buffer, &parsed, controls->strict)) return false;
  *value = parsed;
  return true;
}

static bool s_value_integer_edit(const LDKEditorValueControls *controls,
    LDKFieldType type, void *value)
{
  char buffer[64];
  if (!controls->number) return false;
  if (type == LDK_FIELD_I32) snprintf(buffer, sizeof(buffer), "%d", *(i32 *)value);
  else if (type == LDK_FIELD_U32) snprintf(buffer, sizeof(buffer), "%u", *(u32 *)value);
  else snprintf(buffer, sizeof(buffer), "%" PRIu64, *(u64 *)value);
  if (!(controls->number(controls->user, type, 0u, buffer,
          sizeof(buffer), NULL) & LDK_UI_INPUT_BOX_CHANGED)) return false;
  char *end;
  errno = 0;
  if (type == LDK_FIELD_I32)
  {
    long long n = controls->strict ? strtoll(buffer, &end, 10) : strtol(buffer, &end, 10);
    if (end == buffer || (controls->strict && (errno || *end || n < INT32_MIN || n > INT32_MAX)))
      return false;
    *(i32 *)value = (i32)n;
  }
  else
  {
    const char *start = buffer;
    if (controls->strict)
    {
      while (isspace((unsigned char)*start)) ++start;
      if (*start == '-') return false;
    }
    unsigned long long n = type == LDK_FIELD_U64 || controls->strict ?
        strtoull(start, &end, 10) : strtoul(start, &end, 10);
    if (end == start || (controls->strict && (errno || *end ||
        (type == LDK_FIELD_U32 && n > UINT32_MAX)))) return false;
    if (type == LDK_FIELD_U32) *(u32 *)value = (u32)n;
    else *(u64 *)value = (u64)n;
  }
  return true;
}

static bool s_value_vector_edit(const LDKEditorValueControls *controls,
    float **values, u32 count)
{
  if (controls->vector) return controls->vector(controls->user, values, count);
  bool changed = false;
  for (u32 i = 0; i < count; ++i)
    changed |= ldki_editor_value_float_edit(controls, i, values[i]);
  return changed;
}

bool ldki_editor_value_edit(const LDKEditorValueControls *controls,
    LDKTypeRef type, void *value, u32 string_capacity)
{
  if (!controls || !value) return false;
  switch (type)
  {
  case LDK_FIELD_BOOL:
  {
    if (!controls->toggle) return false;
    bool previous = *(bool *)value;
    *(bool *)value = controls->toggle(controls->user, previous);
    return previous != *(bool *)value;
  }
  case LDK_FIELD_I32: case LDK_FIELD_U32: case LDK_FIELD_U64:
    return s_value_integer_edit(controls, LDK_TYPE_KIND(type), value);
  case LDK_FIELD_FLOAT:
    return ldki_editor_value_float_edit(controls, 0u, value);
  case LDK_FIELD_STRING:
    return controls->text && string_capacity &&
        (controls->text(controls->user, value, string_capacity) & LDK_UI_INPUT_BOX_CHANGED);
  case LDK_FIELD_VEC2:
  {
    Vec2 *v = value;
    float *values[] = {&v->x, &v->y};
    return s_value_vector_edit(controls, values, 2u);
  }
  case LDK_FIELD_VEC3:
  {
    Vec3 *v = value;
    float *values[] = {&v->x, &v->y, &v->z};
    return s_value_vector_edit(controls, values, 3u);
  }
  case LDK_FIELD_VEC4:
  {
    Vec4 *v = value;
    float *values[] = {&v->x, &v->y, &v->z, &v->w};
    return s_value_vector_edit(controls, values, 4u);
  }
  case LDK_FIELD_QUAT:
  {
    Quat *v = value;
    float *values[] = {&v->x, &v->y, &v->z, &v->w};
    return s_value_vector_edit(controls, values, 4u);
  }
  default: return false;
  }
}
