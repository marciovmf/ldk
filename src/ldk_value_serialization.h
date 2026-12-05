#ifndef LDK_VALUE_SERIALIZATION_H
#define LDK_VALUE_SERIALIZATION_H

#include <editor/ldk_component_metadata.h>
#include <stdx/stdx_tml.h>
#include <stdx/stdx_strbuilder.h>

/* Context-free TML encoding for reflected values. Scene-specific entity and
 * asset references, aggregate XArrays and property writes remain with their
 * callers. Strict mode is used for script values; existing scene conversions
 * keep their original behavior. */
bool ldki_tml_value_read(const TMLDocument *doc, const TMLEntry *entry,
    LDKFieldType type, const LDKEnumMeta *enum_meta, void *ptr, bool strict);
bool ldki_tml_value_write(XStrBuilder *out, LDKFieldType type,
    const LDKEnumMeta *enum_meta, const void *ptr, bool symbolic_enums);

bool ldki_tml_read_string(const TMLEntry *entry, size_t max_length, TMLString *out);
void ldki_tml_write_string(XStrBuilder *out, const char *text);
bool ldki_tml_read_f32_array(const TMLDocument *doc, const TMLEntry *entry,
    float *out_values, u32 expected_count, bool strict);
/* Compact, round-trippable text for numeric editor controls. */
bool ldki_value_write_text(XStrBuilder *out, LDKFieldType type, const void *ptr);

#endif // LDK_VALUE_SERIALIZATION_H
