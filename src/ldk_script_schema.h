#ifndef LDK_SCRIPT_SCHEMA_H
#define LDK_SCRIPT_SCHEMA_H

#include <ldk_script.h>

u32 ldki_script_lifecycle_count(void);
const LDKFunctionMeta *ldki_script_lifecycle_get(u32 index);
const LDKFunctionMeta *ldki_event_lifecycle_metadata_find(const char *name);

/* The live catalog supplies a reflected field for invocation. Tools only
 * need its identity, signature and pins. */
typedef struct LDKScriptPropertyCallable
{
  LDKFunctionMeta meta;
  char name[LDK_FUNCTION_NAME_CAPACITY];
  char category[64];
  const LDKComponentFieldMeta *field;
  const char *owner, *field_name;
  u32 component_type;
  u64 system_id;
  LDKFieldType asset_type;
  bool setter;
  bool conversion;
} LDKScriptPropertyCallable;

typedef struct LDKScriptPropertyCatalog
{
  LDKScriptPropertyCallable *items;
  u32 count, capacity;
} LDKScriptPropertyCatalog;

bool ldki_script_property_add(LDKScriptPropertyCatalog *catalog,
    const char *name, u32 component_type, u64 system_id,
    const char *field_name, LDKFieldType field_type, const char *enum_name,
    bool writable, const LDKComponentFieldMeta *field);
bool ldki_script_property_finish(LDKScriptPropertyCatalog *catalog);
void ldki_script_property_clear(LDKScriptPropertyCatalog *catalog);

#endif /* LDK_SCRIPT_SCHEMA_H */
