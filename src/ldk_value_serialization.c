#include "ldk_value_serialization.h"
#include <stdx/stdx_math.h>
#include <stdx/stdx_string.h>
#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

bool ldki_tml_read_string(const TMLEntry *entry, size_t max_length, TMLString *out)
{
  TMLString value;
  if (!out || !tml_entry_get_string(entry, &value) || value.size > max_length ||
      (value.size && memchr(value.data, 0, value.size))) return false;
  *out = value;
  return true;
}

static bool s_float_from_f64(f64 value, float *out, bool strict)
{
  if (strict)
  {
    /* The scene writer uses nine significant decimal digits. Its decimal
     * representation of FLT_MAX may lie slightly above the exact maximum,
     * yet still round to it. Reject only values outside that rounding range. */
    const f64 max = (f64)FLT_MAX;
    const f64 limit = max + ldexp(1.0, FLT_MAX_EXP - FLT_MANT_DIG - 1);
    if (!isfinite(value) || fabs(value) >= limit) return false;
    if (fabs(value) > max) value = copysign(max, value);
  }
  *out = (float)value;
  return true;
}

bool ldki_tml_read_f32_array(const TMLDocument *doc,
    const TMLEntry *entry, float *out_values, u32 expected_count, bool strict)
{
  u32 i;

  if (!entry || !out_values)
  {
    return false;
  }

  if (entry->type == TML_VALUE_ARRAY_F64)
  {
    TMLF64Slice slice;

    if (!tml_entry_get_f64_array(doc, entry, &slice) ||
        slice.count != expected_count)
    {
      return false;
    }

    for (i = 0; i < expected_count; i++)
    {
      if (!s_float_from_f64((f64)slice.data[i], &out_values[i], strict)) return false;
    }

    return true;
  }

  if (entry->type == TML_VALUE_ARRAY_I64)
  {
    TMLI64Slice slice;

    if (!tml_entry_get_i64_array(doc, entry, &slice) ||
        slice.count != expected_count)
    {
      return false;
    }

    for (i = 0; i < expected_count; i++)
    {
      if (!s_float_from_f64((f64)slice.data[i], &out_values[i], strict)) return false;
    }

    return true;
  }

  return false;
}

static bool s_apply_enum_value(const TMLEntry *entry,
    const LDKEnumMeta *meta, void *ptr)
{
  for (u32 i = 0; i < meta->count; ++i)
  {
    const LDKEnumOption *option = &meta->options[i];
    TMLString name;
    i64 raw;
    bool matches = entry->type == TML_VALUE_STRING
        ? (tml_entry_get_string(entry, &name) &&
            name.size == strlen(option->name) &&
            memcmp(name.data, option->name, name.size) == 0)
        : (tml_entry_get_i64(entry, &raw) && raw == option->value);
    if (matches)
    {
      meta->write(ptr, option->value);
      return true;
    }
  }
  return false; /* Unknown names/numbers must not silently become zero. */
}

bool ldki_tml_value_read(const TMLDocument *doc, const TMLEntry *entry,
    LDKFieldType type, const LDKEnumMeta *enum_meta, void *ptr, bool strict)
{
  if (!entry || !ptr) return false;
  switch (type)
  {
  case LDK_FIELD_BOOL:
  {
    u8 value;

    if (!tml_entry_get_bool(entry, &value))
    {
      return false;
    }

    *(bool *)ptr = value != 0u;
  }
  break;

  case LDK_FIELD_ENUM:
    if (enum_meta)
    {
      return s_apply_enum_value(entry, enum_meta, ptr);
    }
    /* Legacy enum metadata uses i32 storage. */
    /* fall through */
  case LDK_FIELD_I32:
  {
    i64 value;

    if (!tml_entry_get_i64(entry, &value))
    {
      return false;
    }

    if (strict && (value < INT32_MIN || value > INT32_MAX)) return false;
    *(i32 *)ptr = (i32)value;
  }
  break;

  case LDK_FIELD_U64:
  {
    /* Quoted decimal text keeps the full 64-bit unsigned range in TML. */
    TMLString text;
    u64 value = 0u;
    if (tml_entry_get_string(entry, &text))
    {
      if (!text.size || text.size > 20u) return false;
      for (size_t i = 0; i < text.size; ++i)
      {
        unsigned char ch = (unsigned char)text.data[i];
        if (ch < '0' || ch > '9' || value > (UINT64_MAX - (u64)(ch - '0')) / 10u)
          return false;
        value = value * 10u + (u64)(ch - '0');
      }
    }
    else
    {
      i64 signed_value;
      if (!tml_entry_get_i64(entry, &signed_value) || signed_value < 0)
        return false;
      value = (u64)signed_value;
    }
    *(u64 *)ptr = value;
  }
  break;

  case LDK_FIELD_U32:
  {
    i64 value;

    if (!tml_entry_get_i64(entry, &value) || value < 0)
    {
      return false;
    }

    if (strict && (u64)value > UINT32_MAX) return false;
    *(u32 *)ptr = (u32)value;
  }
  break;

  case LDK_FIELD_FLOAT:
  {
    f64 value;

    if (entry->type == TML_VALUE_F64)
    {
      if (!tml_entry_get_f64(entry, &value))
      {
        return false;
      }
    }
    else if (entry->type == TML_VALUE_I64)
    {
      i64 integer;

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

    return s_float_from_f64(value, (float *)ptr, strict);
  }

  case LDK_FIELD_STRING:
  {
    TMLString value;
    XSmallstr *string = (XSmallstr *)ptr;
    XSlice slice;

    if (!ldki_tml_read_string(entry, X_SMALLSTR_MAX_LENGTH, &value))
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

    if (!ldki_tml_read_f32_array(doc, entry, data, 2u, strict))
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

    if (!ldki_tml_read_f32_array(doc, entry, data, 3u, strict))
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

    if (!ldki_tml_read_f32_array(doc, entry, data, 4u, strict))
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

    if (!ldki_tml_read_f32_array(doc, entry, data, 4u, strict))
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

    if (!ldki_tml_read_f32_array(doc, entry, value->m, 16u, strict))
    {
      return false;
    }
  }
  break;

  default: return false;
  }
  return true;
}

void ldki_tml_write_string(XStrBuilder *out, const char *text)
{
  const char *cursor = text;

  x_strbuilder_append_char(out, '"');

  if (cursor)
  {
    while (*cursor)
    {
      switch (*cursor)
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
        x_strbuilder_append_char(out, *cursor);
        break;
      }

      cursor++;
    }
  }

  x_strbuilder_append_char(out, '"');
}


static void s_write_f32_array(XStrBuilder *out, const float *values, u32 count, bool tml)
{
  for (u32 i = 0; i < count; ++i)
  {
    if (i) x_strbuilder_append(out, ", ");
    x_strbuilder_append_format(out, tml ? "%#.9g" : "%.9g", (double)values[i]);
  }
}

static bool s_write_enum_value(XStrBuilder *out,
    const LDKEnumMeta *meta, const void *ptr, bool symbolic_enums)
{
  i64 raw = meta->read(ptr);
  if (!symbolic_enums)
  {
    x_strbuilder_append_format(out, "%" PRId64, raw);
    return true;
  }
  for (u32 i = 0; i < meta->count; ++i)
  {
    if (meta->options[i].value == raw)
    {
      ldki_tml_write_string(out, meta->options[i].name);
      return true;
    }
  }
  return false;
}

static bool s_value_write(XStrBuilder *out, LDKFieldType type,
    const LDKEnumMeta *enum_meta, const void *ptr, bool symbolic_enums, bool tml)
{
  if (!out || !ptr) return false;
  switch (type)
  {
  case LDK_FIELD_BOOL:
  {
    const bool *value = (const bool *)ptr;
    x_strbuilder_append(out, *value ? "true" : "false");
  }
  break;

  case LDK_FIELD_ENUM:
    if (enum_meta)
    {
      return s_write_enum_value(out, enum_meta, ptr, symbolic_enums);
    }
    /* fall through */
  case LDK_FIELD_I32:
  {
    const i32 *value = (const i32 *)ptr;
    x_strbuilder_append_format(out, "%d", *value);
  }
  break;

  case LDK_FIELD_U64:
  {
    char digits[32];
    snprintf(digits, sizeof(digits), "%" PRIu64, *(const u64 *)ptr);
    if (tml) ldki_tml_write_string(out, digits);
    else x_strbuilder_append(out, digits);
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
    s_write_f32_array(out, value, 1u, tml);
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

    if (tml) ldki_tml_write_string(out, value->buf);
    else x_strbuilder_append(out, value->buf);
  }
  break;

  case LDK_FIELD_VEC2:
  {
    const Vec2 *value = (const Vec2 *)ptr;
    const float data[] = {value->x, value->y};
    s_write_f32_array(out, data, 2u, tml);
  }
  break;

  case LDK_FIELD_VEC3:
  {
    const Vec3 *value = (const Vec3 *)ptr;
    const float data[] = {value->x, value->y, value->z};
    s_write_f32_array(out, data, 3u, tml);
  }
  break;

  case LDK_FIELD_VEC4:
  {
    const Vec4 *value = (const Vec4 *)ptr;
    const float data[] = {value->x, value->y, value->z, value->w};
    s_write_f32_array(out, data, 4u, tml);
  }
  break;

  case LDK_FIELD_QUAT:
  {
    const Quat *value = (const Quat *)ptr;
    const float data[] = {value->x, value->y, value->z, value->w};
    s_write_f32_array(out, data, 4u, tml);
  }
  break;

  case LDK_FIELD_MAT4:
  {
    const Mat4 *value = (const Mat4 *)ptr;
    s_write_f32_array(out, value->m, 16u, tml);
  }
  break;

  default: return false;
  }
  return true;
}

bool ldki_tml_value_write(XStrBuilder *out, LDKFieldType type,
    const LDKEnumMeta *enum_meta, const void *ptr, bool symbolic_enums)
{
  return s_value_write(out, type, enum_meta, ptr, symbolic_enums, true);
}

bool ldki_value_write_text(XStrBuilder *out, LDKFieldType type, const void *ptr)
{
  return s_value_write(out, type, NULL, ptr, false, false);
}
