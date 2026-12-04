#include "ldk_comet_internal.h"

const char* ldk_meta_find_matching_brace(const char* open_brace)
{
  const char* p = open_brace;
  int depth = 0;

  while (*p)
  {
    if (*p == '{')
    {
      depth += 1;
    }
    else if (*p == '}')
    {
      depth -= 1;
      if (depth == 0)
      {
        return p;
      }
    }

    p += 1;
  }

  return NULL;
}

/* Component annotations use public system names or generated symbol names. */
static bool ldk_meta_parse_component_options(LDKMetaState *state,
    const char *marker, LDKMetaComponent *component)
{
  const char *cursor = marker + strlen("//@component");
  while (*cursor == ' ' || *cursor == '\t') ++cursor;
  if (!*cursor || *cursor == '\r' || *cursor == '\n') return true;
  if (strncmp(cursor, "systems=", 8) != 0)
  {
    ldk_meta_set_error(state, "expected systems= in component annotation");
    return false;
  }
  cursor += 8;
  for (;;)
  {
    const char *begin = cursor;
    if (!isalpha((unsigned char)*cursor) && *cursor != '_')
      goto invalid;
    while (ldk_meta_is_ident_char(*cursor) && *cursor) ++cursor;
    size_t length = (size_t)(cursor - begin);
    if (length >= sizeof(component->systems[0]) ||
        component->system_count >= 16u)
      goto invalid;
    char *name = component->systems[component->system_count];
    memcpy(name, begin, length);
    name[length] = 0;
    for (u32 i = 0; i < component->system_count; ++i)
    {
      if (strcmp(name, component->systems[i]) == 0)
      {
        ldk_meta_set_error(state, "duplicate system requirement");
        return false;
      }
    }
    ++component->system_count;
    if (*cursor != ',') break;
    ++cursor;
  }
  while (*cursor == ' ' || *cursor == '\t') ++cursor;
  if (!*cursor || *cursor == '\r' || *cursor == '\n') return true;
invalid:
  ldk_meta_set_error(state,
      "systems expects comma-separated C identifiers (maximum 16)");
  return false;
}

bool ldk_meta_parse_component_at(LDKMetaState* state, const char* marker)
{
  const char* typedef_struct = NULL;
  const char* open_brace = NULL;
  const char* close_brace = NULL;
  const char* name_begin = NULL;
  const char* name_end = NULL;
  LDKMetaComponent component;
  u32 first_field = 0;

  memset(&component, 0, sizeof(component));
  component.source_path = state->source_path;
  component.source_line = ldk_meta_line_at(state->source_text, marker);
  if (!ldk_meta_parse_component_options(state, marker, &component))
    return false;

  typedef_struct = strstr(marker, "typedef");
  if (!typedef_struct)
  {
    ldk_meta_set_error(state, "expected typedef after //@component");
    return false;
  }

  typedef_struct = strstr(typedef_struct, "struct");
  if (!typedef_struct)
  {
    ldk_meta_set_error(state, "expected struct after //@component");
    return false;
  }

  open_brace = strchr(typedef_struct, '{');
  if (!open_brace)
  {
    ldk_meta_set_error(state, "expected '{' in component struct");
    return false;
  }

  close_brace = ldk_meta_find_matching_brace(open_brace);
  if (!close_brace)
  {
    ldk_meta_set_error(state, "unclosed component struct");
    return false;
  }

  name_begin = close_brace + 1;
  while (*name_begin && isspace((unsigned char)*name_begin))
  {
    name_begin += 1;
  }

  name_end = name_begin;
  while (*name_end && ldk_meta_is_ident_char(*name_end))
  {
    name_end += 1;
  }

  if (name_begin == name_end)
  {
    ldk_meta_set_error(state, "expected typedef name after component struct");
    return false;
  }

  ldk_meta_copy_ident(component.type_name, sizeof(component.type_name), name_begin, name_end);
  snprintf(component.meta_fn_name, sizeof(component.meta_fn_name), "%s_component_meta", component.type_name);
  component.type_id = ldk_meta_hash_fnv1a32(component.type_name);
  component.first_field = state->field_count;
  component.first_group = state->group_count;

  first_field = state->field_count;
  if (!ldk_meta_parse_struct_body(state, component.type_name, open_brace + 1,
          close_brace, component.first_group))
  {
    return false;
  }

  component.field_count = state->field_count - first_field;
  component.group_count = state->group_count - component.first_group;

  if (!ldk_meta_push_component(state, &component))
  {
    ldk_meta_set_error(state, "failed to push metadata component");
    return false;
  }

  return true;
}

