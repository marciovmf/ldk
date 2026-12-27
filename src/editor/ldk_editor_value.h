#ifndef LDK_EDITOR_VALUE_H
#define LDK_EDITOR_VALUE_H

#include <ldk_type.h>
#include <module/ldk_ui.h>

/* The caller owns native storage, input state and commit policy. The backend
 * provides geometry (property row, compact layout or explicit graph rect). */
typedef struct LDKEditorValueControls
{
  void *user;
  bool strict;
  /* The input backend formats floats itself, after its visibility test. */
  bool defer_float_format;
  u32 (*number)(void *user, LDKFieldType type, u32 index, char *buffer,
      u32 capacity, const float *value);
  bool (*vector)(void *user, float **values, u32 count);
  bool (*toggle)(void *user, bool value);
  u32 (*text)(void *user, char *buffer, u32 capacity);
} LDKEditorValueControls;

/* Native byte size of editable non-string values; zero for other types. */
size_t ldki_editor_value_size(LDKTypeRef type);
bool ldki_editor_value_supported(LDKTypeRef type);
LDKUIInputType ldki_editor_value_input_type(LDKFieldType type);
bool ldki_editor_value_parse_float(const char *text, float *out, bool strict);
bool ldki_editor_value_float_edit(const LDKEditorValueControls *controls,
    u32 index, float *value);
/* String storage is a caller-provided character buffer, not an XSmallstr.
 * All other values use the reflected native type. */
bool ldki_editor_value_edit(const LDKEditorValueControls *controls,
    LDKTypeRef type, void *value, u32 string_capacity);

#endif // LDK_EDITOR_VALUE_H
