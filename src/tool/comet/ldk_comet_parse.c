#include "ldk_comet_internal.h"

bool ldk_meta_parse_file(LDKMetaState* state, const char* path)
{
  char* text = NULL;
  size_t size = 0;
  const char* cursor = NULL;

  if (!ldk_meta_read_file(path, &text, &size))
  {
    ldk_meta_error_location(state, path, 0u);
    ldk_meta_set_error(state, "failed to read input file");
    return false;
  }

  state->source_path = path;
  state->source_text = text;
  cursor = text;
  while (true)
  {
    const char* marker = strstr(cursor, "//@component");

    if (!marker)
    {
      break;
    }

    ldk_meta_error_location(state, path, ldk_meta_line_at(text, marker));
    if (!ldk_meta_parse_component_at(state, marker))
    {
      free(text);
      return false;
    }

    cursor = marker + strlen("//@component");
  }

  cursor = text;
  while ((cursor = strstr(cursor, "//@system")) != NULL)
  {
    ldk_meta_error_location(state, path, ldk_meta_line_at(text, cursor));
    if (!ldk_meta_parse_system_at(state, cursor, path))
    {
      free(text);
      return false;
    }
    cursor += strlen("//@system");
  }

  cursor = text;
  while ((cursor = strstr(cursor, "//@editor_callback")) != NULL)
  {
    ldk_meta_error_location(state, path, ldk_meta_line_at(text, cursor));
    if (!ldk_meta_parse_editor_callback_at(state, cursor))
    {
      free(text);
      return false;
    }
    cursor += strlen("//@editor_callback");
  }

  cursor = text;
  while ((cursor = strstr(cursor, "//@function")) != NULL)
  {
    const char *marker = cursor;
    cursor += strlen("//@function");
    if (*cursor && !isspace((unsigned char)*cursor)) continue;
    ldk_meta_error_location(state, path, ldk_meta_line_at(text, marker));
    if (!ldk_meta_parse_function_at(state, marker))
    {
      free(text);
      return false;
    }
  }

  cursor = text;
  while ((cursor = strstr(cursor, "//@event")) != NULL)
  {
    const char *marker = cursor;
    cursor += strlen("//@event");
    if (*cursor && !isspace((unsigned char)*cursor)) continue;
    ldk_meta_error_location(state, path, ldk_meta_line_at(text, marker));
    if (!ldk_meta_parse_function_at(state, marker))
    {
      free(text);
      return false;
    }
  }

  free(text);
  return true;
}

/* Resolve element types from ordinary typedef structs found in the input
 * headers. No second annotation on the element struct is required. */
static bool ldk_meta_parse_element_struct(LDKMetaState *state,
    const char **files, u32 file_count, const char *type)
{
  LDKMetaComponent meta = {0};
  snprintf(meta.type_name, sizeof(meta.type_name), "%s", type);
  meta.first_field = state->field_count;
  meta.first_group = state->group_count;

  /* Fundamental reflected types are stored directly; the generic Inspector
   * treats each scalar item as a one-field value. */
  LDKMetaField scalar = {0};
  if (ldk_meta_kind_from_type(type, scalar.field_kind,
          sizeof(scalar.field_kind), scalar.widget, sizeof(scalar.widget)) ||
      ldk_meta_enum_find(state, type))
  {
    if (!scalar.field_kind[0])
    {
      snprintf(scalar.field_kind, sizeof(scalar.field_kind), "LDK_FIELD_ENUM");
      snprintf(scalar.widget, sizeof(scalar.widget), "LDK_FIELD_WIDGET_ENUM");
    }
    snprintf(scalar.type_name, sizeof(scalar.type_name), "%s", type);
    snprintf(scalar.field_name, sizeof(scalar.field_name), "value");
    snprintf(scalar.display_name, sizeof(scalar.display_name), "Value");
    if (!ldk_meta_push_field(state, &scalar)) return false;
    meta.field_count = 1u;
    meta.scalar = true;
  }
  else
  {
    bool found = false;
    for (u32 j = 0; j < file_count && !found; ++j)
    {
      char *source = NULL;
      size_t size = 0;
      if (!ldk_meta_read_file(files[j], &source, &size)) return false;
      state->source_path = files[j];
      state->source_text = source;
      const char *cursor = source;
      while ((cursor = strstr(cursor, "typedef struct")) != NULL)
      {
        const char *brace = strchr(cursor, '{');
        if (!brace) break;
        const char *semicolon = strchr(cursor, ';');
        if (semicolon && semicolon < brace) { ++cursor; continue; }
        const char *end = ldk_meta_find_matching_brace(brace);
        if (!end) break;
        const char *tail = end + 1;
        while (isspace((unsigned char)*tail)) ++tail;
        if (strncmp(tail, type, strlen(type)) == 0 &&
            !ldk_meta_is_ident_char(tail[strlen(type)]))
        {
          found = ldk_meta_parse_struct_body(state, type, brace + 1, end,
              meta.first_group);
          if (found)
          {
            meta.field_count = state->field_count - meta.first_field;
            meta.group_count = state->group_count - meta.first_group;
          }
          break;
        }
        cursor = end + 1;
      }
      free(source);
    }
    if (!found)
    {
      snprintf(state->error, sizeof(state->error),
          "unknown array element type '%s' (expected reflected type)", type);
      return false;
    }
  }
  LDKMetaComponent *tmp = realloc(state->structures,
      (state->structure_count + 1u) * sizeof(*tmp));
  if (!tmp) return false;
  state->structures = tmp;
  state->structures[state->structure_count++] = meta;
  return true;
}

bool ldk_meta_resolve_array_structs(LDKMetaState *state,
    const char **files, u32 file_count)
{
  /* Fields can be appended while parsing element structs. */
  for (u32 i = 0; i < state->field_count; ++i)
  {
    LDKMetaField *field = &state->fields[i];
    if (!field->element_type[0]) continue;
    bool found = false;
    for (u32 j = 0; j < state->structure_count; ++j)
      if (strcmp(state->structures[j].type_name, field->element_type) == 0)
        found = true;
    if (!found)
    {
      /* Resolving this element can append to state->fields, which may move
       * under realloc. Keep the type name outside that array for the entire
       * parse, rather than passing a pointer into field->element_type. */
      char element_type[sizeof(field->element_type)];
      memcpy(element_type, field->element_type, sizeof(element_type));
      ldk_meta_error_location(state, field->source_path, field->source_line);
      if (!ldk_meta_parse_element_struct(state, files, file_count,
              element_type)) return false;
    }
  }
  for (u32 n = 0; n < state->structure_count; ++n)
  {
    const LDKMetaComponent *element = &state->structures[n];
    for (u32 f = 0; f < element->field_count; ++f)
    {
      if (state->fields[element->first_field + f].element_type[0])
      {
        snprintf(state->error, sizeof(state->error),
            "nested reflected XArray fields are not yet supported (%s)",
            element->type_name);
        ldk_meta_error_location(state,
            state->fields[element->first_field + f].source_path,
            state->fields[element->first_field + f].source_line);
        return false;
      }
    }
  }
  return true;
}

