#include "ldk_comet_internal.h"

/* A region picker reads another reflected field in the same object. Enforce
 * that both fields have the required types before generating C metadata. */
void ldk_meta_print_error(const LDKMetaState *state, const char *fallback)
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

bool ldk_meta_validate_atlas_region_fields(LDKMetaState *state)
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

bool ldk_meta_resolve_component_systems(LDKMetaState *state,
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

