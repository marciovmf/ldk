#include "ldk_comet_internal.h"

void ldk_meta_catalog_clear(LDKMetaState *state)
{
  free(state->structures);
  free(state->components);
  free(state->fields);
  free(state->groups);
  free(state->systems);
  free(state->enums);
  free(state->editor_callbacks);
  free(state->functions);
  free(state->arrays);
  memset(state, 0, sizeof(*state));
}

bool ldk_meta_catalog_read(LDKMetaState *state, const char **files, u32 count,
    const LDKMetaState *external)
{
  if (!state || (count && !files) || state == external)
    return false;
  state->external = external;
  /* Discover types before binding prototypes, regardless of file order. */
  for (u32 pass = 0; pass < 2; ++pass)
  {
    for (u32 i = 0; i < count; ++i)
    {
      bool ok = pass ? ldk_meta_parse_file(state, files[i]) :
                       ldk_meta_parse_types(state, files[i]);
      state->source_text = NULL;
      if (!ok)
      {
        ldk_meta_print_error(state, files[i]);
        return false;
      }
    }
  }
  if (!ldk_meta_validate_functions(state, external))
  {
    ldk_meta_print_error(state, NULL);
    return false;
  }
  return true;
}

bool ldk_meta_catalog_validate(LDKMetaState *state, const char **files, u32 count)
{
  bool ok = true;
  if (!state || (count && !files)) return false;
  if (ok && !ldk_meta_resolve_array_structs(state, files, count))
  {
    ldk_meta_print_error(state, NULL);
    ok = false;
  }

  if (ok && !ldk_meta_check_collisions(state))
  {
    ldk_meta_print_error(state, NULL);
    ok = false;
  }

  if (ok && !ldk_meta_resolve_component_systems(state, state->external))
  {
    ldk_meta_print_error(state, NULL);
    ok = false;
  }

  if (ok && !ldk_meta_validate_editor_callbacks(state))
  {
    ldk_meta_print_error(state, NULL);
    ok = false;
  }

  if (ok)
  {
    for (u32 j = 0; j < state->field_count; ++j)
    {
      const LDKMetaField *field = &state->fields[j];
      if (!field->element_type[0] || !field->array_limit[0]) continue;
      bool found = false;
      for (u32 k = 0; k < state->field_count; ++k)
      {
        const LDKMetaField *candidate = &state->fields[k];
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
        snprintf(state->error, sizeof(state->error),
            "%s.%s: limit_field must reference a reflected u32 field (%s)",
            field->component_name, field->field_name, field->array_limit);
        ldk_meta_error_location(state, field->source_path, field->source_line);
        ok = false;
        break;
      }
    }
    if (!ok) ldk_meta_print_error(state, NULL);
  }

  if (ok && !ldk_meta_validate_atlas_region_fields(state))
  {
    ldk_meta_print_error(state, NULL);
    ok = false;
  }

  return ok;
}

bool ldk_meta_generate_header_with_external_systems(
    const char **input_files, u32 input_file_count, const char *output_header_path,
    const char **external_files, u32 external_file_count)
{
  LDKMetaState state;
  LDKMetaState external = {0};
  bool ok = true;

  memset(&state, 0, sizeof(state));

  if (!input_files || input_file_count == 0u || !output_header_path)
  {
    return false;
  }

  ok = ldk_meta_catalog_read(&external, external_files, external_file_count, NULL)
      && ldk_meta_catalog_read(&state, input_files, input_file_count, &external);

  if (ok) ok = ldk_meta_catalog_validate(&state, input_files, input_file_count);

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

  ldk_meta_catalog_clear(&state);
  ldk_meta_catalog_clear(&external);

  return ok;
}


bool ldk_meta_generate_header(const char **input_files, u32 input_file_count,
    const char *output_header_path)
{
  return ldk_meta_generate_header_with_external_systems(input_files,
      input_file_count, output_header_path, NULL, 0u);
}

