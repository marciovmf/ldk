#include "ldk_comet_internal.h"

bool ldk_meta_generate_header_with_external_systems(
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

  if (ok && !ldk_meta_validate_functions(&state, &external))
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
  free(state.functions);
  free(external.structures);
  free(external.components);
  free(external.fields);
  free(external.groups);
  free(external.systems);
  free(external.enums);
  free(external.editor_callbacks);
  free(external.functions);

  return ok;
}


bool ldk_meta_generate_header(const char **input_files, u32 input_file_count,
    const char *output_header_path)
{
  return ldk_meta_generate_header_with_external_systems(input_files,
      input_file_count, output_header_path, NULL, 0u);
}

