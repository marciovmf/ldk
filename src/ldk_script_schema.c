#include "ldk_script_schema.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Engine-owned receive-only schemas are not C emitters. Keep their stable names
 * and signature hashes in the same catalog as generated declarations. */
static const LDKFunctionMeta s_lifecycle_events[] = {
    {.name = LDK_EVENT_SCENE_START_NAME, .signature = 3785029463u,
        .return_type = LDK_FIELD_VOID, .category = "Events", .event = true},
    {.name = LDK_EVENT_SCENE_UPDATE_NAME, .signature = 249121864u,
        .return_type = LDK_FIELD_VOID, .category = "Events", .event = true,
        .parameter_count = 1u, .parameters = {{"delta_time", LDK_FIELD_FLOAT}}},
    {.name = LDK_EVENT_SCENE_STOP_NAME, .signature = 2147316065u,
        .return_type = LDK_FIELD_VOID, .category = "Events", .event = true},
    {.name = LDK_EVENT_SCENE_UI_NAME, .signature = 2766608113u,
        .return_type = LDK_FIELD_VOID, .category = "Events", .event = true,
        .parameter_count = 1u, .parameters = {{"delta_time", LDK_FIELD_FLOAT}}},
    {.name = LDK_EVENT_TIMER_ELAPSED_NAME, .signature = 2131040957u,
        .return_type = LDK_FIELD_VOID, .category = "Timers", .event = true,
        .parameter_count = 2u, .parameters = {{"timer", LDK_FIELD_U64}, {"tag", LDK_FIELD_STRING}}},
};

u32 ldki_script_lifecycle_count(void)
{
  return (u32)(sizeof(s_lifecycle_events) / sizeof(s_lifecycle_events[0]));
}

const LDKFunctionMeta *ldki_event_lifecycle_metadata_find(const char *name)
{
  if (!name) return NULL;
  for (u32 i = 0; i < ldki_script_lifecycle_count(); ++i)
    if (!strcmp(name, s_lifecycle_events[i].name)) return &s_lifecycle_events[i];
  return NULL;
}

bool ldk_event_metadata_can_emit(const LDKFunctionMeta *meta)
{
  return meta && meta->event && meta->return_type == LDK_FIELD_BOOL;
}

const LDKFunctionMeta *ldki_script_lifecycle_get(u32 index)
{
  return index < ldki_script_lifecycle_count() ? &s_lifecycle_events[index] : NULL;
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

static bool s_append(LDKScriptPropertyCatalog *catalog,
    const LDKScriptPropertyCallable *entry)
{
  for (u32 i = 0; i < catalog->count; ++i)
    if (!strcmp(catalog->items[i].name, entry->name)) return true;
  if (catalog->count == catalog->capacity)
  {
    if (catalog->capacity > UINT32_MAX / 2u) return false;
    u32 capacity = catalog->capacity ? catalog->capacity * 2u : 64u;
    if (sizeof(*catalog->items) > SIZE_MAX / capacity) return false;
    void *memory = realloc(catalog->items, (size_t)capacity * sizeof(*catalog->items));
    if (!memory) return false;
    catalog->items = memory;
    catalog->capacity = capacity;
  }
  catalog->items[catalog->count++] = *entry;
  return true;
}

bool ldki_script_property_add(LDKScriptPropertyCatalog *catalog,
    const char *name, u32 component_type, u64 system_id,
    const char *field_name, LDKFieldType field_type, const char *enum_name,
    bool writable, const LDKComponentFieldMeta *field)
{
  if (component_type && !strcmp(name, "LDKTransform") && !strcmp(field_name, "flags"))
    writable = false;
  LDKTypeRef type = field_type == LDK_FIELD_ENUM ? LDK_FIELD_STRING : field_type;
  for (u32 set = 0; set <= (u32)writable; ++set)
  {
    LDKScriptPropertyCallable entry = {0};
    int n = snprintf(entry.name, sizeof(entry.name), "%s %s.%s (%s)",
        set ? "Set" : "Get", name, field_name, component_type ? "Component" : "System");
    int c = snprintf(entry.category, sizeof(entry.category), "%s: %s",
        component_type ? "Component" : "System", name);
    if (n < 0 || (size_t)n >= sizeof(entry.name) || c < 0 || (size_t)c >= sizeof(entry.category)) continue;
    entry.field = field;
    entry.field_name = field_name;
    entry.owner = name;
    entry.component_type = component_type;
    entry.system_id = system_id;
    entry.setter = set != 0;
    entry.meta.signature = s_property_signature(entry.name, field_type,
        enum_name);
    entry.meta.return_type = set ? LDK_FIELD_BOOL : type;
    /* Reads observe mutable state, so they also have execution pins. */
    if (component_type)
      entry.meta.parameters[entry.meta.parameter_count++] = (LDKFunctionParameter){"Entity", LDK_FIELD_ENTITY};
    if (set)
      entry.meta.parameters[entry.meta.parameter_count++] = (LDKFunctionParameter){
          field_type == LDK_FIELD_ENUM ? "Enum name" : "Value", type};
    if (!s_append(catalog, &entry)) return false;
  }
  return true;
}

/* Finalize self-references only after the last possible realloc. */
bool ldki_script_property_finish(LDKScriptPropertyCatalog *catalog)
{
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
    if (!s_append(catalog, &entry)) return false;
  }
  for (u32 i = 0; i < catalog->count; ++i)
  {
    catalog->items[i].meta.name = catalog->items[i].name;
    catalog->items[i].meta.category = catalog->items[i].category;
  }
  return true;
}

void ldki_script_property_clear(LDKScriptPropertyCatalog *catalog)
{
  free(catalog->items);
  *catalog = (LDKScriptPropertyCatalog){0};
}
