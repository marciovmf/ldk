#include "ldk_comet_internal.h"

static bool ldk_meta_system_name_is_valid(const char *name)
{
  const char *cursor;

  if (!name || (!isalpha((unsigned char)name[0]) && name[0] != '_'))
  {
    return false;
  }

  cursor = name + 1;
  while (*cursor)
  {
    if (!ldk_meta_is_ident_char(*cursor))
    {
      return false;
    }
    ++cursor;
  }

  return true;
}

static bool ldk_meta_system_callbacks_are_valid(
    LDKMetaState *state, const LDKMetaSystem *system)
{
  if (!state || !system)
  {
    return false;
  }

  if ((system->update[0] && !ldk_meta_system_name_is_valid(system->update)) ||
      (system->initialize[0] &&
          !ldk_meta_system_name_is_valid(system->initialize)) ||
      (system->terminate[0] &&
          !ldk_meta_system_name_is_valid(system->terminate)))
  {
    ldk_meta_set_error(
        state, "system callbacks must be C identifiers");
    return false;
  }

  return true;
}

static bool ldk_meta_system_option_copy(char *out, size_t out_size,
    const char *value, const char *error, LDKMetaState *state)
{
  size_t length;

  if (!out || out_size == 0 || !value || !value[0])
  {
    ldk_meta_set_error(state, error);
    return false;
  }

  length = strlen(value);
  if (length >= out_size)
  {
    ldk_meta_set_error(state, error);
    return false;
  }

  memcpy(out, value, length + 1u);
  return true;
}

static bool ldk_meta_parse_system_options(LDKMetaState *state,
    const char *begin, const char *end, LDKMetaSystem *system)
{
  char buffer[1024];
  char *token;
  size_t length;

  if (!state || !begin || !end || !system || end < begin)
  {
    return false;
  }

  length = (size_t)(end - begin);
  if (length >= sizeof(buffer))
  {
    ldk_meta_set_error(state, "system annotation is too long");
    return false;
  }

  memcpy(buffer, begin, length);
  buffer[length] = 0;
  token = strtok(buffer, " \t\r");
  while (token)
  {
    char *equals = strchr(token, '=');
    char *key;
    char *value;

    if (!equals)
    {
      ldk_meta_set_error(state, "expected key=value in //@system annotation");
      return false;
    }

    *equals = 0;
    key = token;
    value = equals + 1;
    if (!value[0])
    {
      ldk_meta_set_error(state, "empty //@system option value");
      return false;
    }

    if (strcmp(key, "name") == 0)
    {
      if (!ldk_meta_system_option_copy(system->name, sizeof(system->name),
              value, "system name is too long", state))
      {
        return false;
      }
    }
    else if (strcmp(key, "update") == 0)
    {
      if (!ldk_meta_system_option_copy(system->update, sizeof(system->update),
              value, "system update callback is too long", state))
      {
        return false;
      }
    }
    else if (strcmp(key, "initialize") == 0 || strcmp(key, "init") == 0)
    {
      if (!ldk_meta_system_option_copy(system->initialize,
              sizeof(system->initialize), value,
              "system initialize callback is too long", state))
      {
        return false;
      }
    }
    else if (strcmp(key, "terminate") == 0)
    {
      if (!ldk_meta_system_option_copy(system->terminate,
              sizeof(system->terminate), value,
              "system terminate callback is too long", state))
      {
        return false;
      }
    }
    else if (strcmp(key, "components") == 0)
    {
      if (system->component_count)
      {
        ldk_meta_set_error(state, "duplicate components option");
        return false;
      }
      /* components=ID,ID : identifiers only, no spaces or expressions.
       * Do not nest strtok: it would corrupt the outer options parser. */
      const char *cursor = value;
      while (*cursor)
      {
        const char *begin_id = cursor;
        if (!isalpha((unsigned char)*cursor) && *cursor != '_')
        {
          ldk_meta_set_error(state,
              "components expects comma-separated C identifiers without spaces");
          return false;
        }
        while (isalnum((unsigned char)*cursor) || *cursor == '_')
        {
          ++cursor;
        }
        size_t size = (size_t)(cursor - begin_id);
        if (size >= sizeof(system->components[0]) ||
            system->component_count >= 16 ||
            (*cursor && *cursor != ','))
        {
          ldk_meta_set_error(
              state, "invalid components list (maximum 16 identifiers)");
          return false;
        }
        char *id = system->components[system->component_count];
        memcpy(id, begin_id, size);
        id[size] = 0;
        for (u32 n = 0; n < system->component_count; ++n)
        {
          if (strcmp(id, system->components[n]) == 0)
          {
            ldk_meta_set_error(state, "duplicate component requirement");
            return false;
          }
        }
        ++system->component_count;
        if (*cursor == ',')
        {
          ++cursor;
          if (!*cursor)
          {
            ldk_meta_set_error(state, "trailing comma in components list");
            return false;
          }
        }
      }
    }
    else if (strcmp(key, "flags") == 0)
    {
      if (!ldk_meta_system_option_copy(system->flags, sizeof(system->flags),
              value, "system flags expression is too long", state))
      {
        return false;
      }
    }
    else if (strcmp(key, "bucket") == 0)
    {
      if (!ldk_meta_system_option_copy(system->bucket, sizeof(system->bucket),
              value, "system bucket expression is too long", state))
      {
        return false;
      }
    }
    else if (strcmp(key, "order") == 0)
    {
      if (!ldk_meta_system_option_copy(system->order, sizeof(system->order),
              value, "system order expression is too long", state))
      {
        return false;
      }
    }
    else
    {
      ldk_meta_set_error(state, "unknown //@system option");
      return false;
    }

    token = strtok(NULL, " \t\r");
  }

  return true;
}

static bool ldk_meta_push_system(LDKMetaState *state, LDKMetaSystem *system)
{
  LDKMetaSystem *systems;
  const char *identity;

  if (!state || !system)
  {
    return false;
  }

  identity = system->symbol_name;
  system->id = ldk_meta_hash_fnv1a64(identity);
  if (system->id < UINT64_C(0x100))
  {
    ldk_meta_set_error(state, "system hash falls in the reserved ID range");
    return false;
  }

  for (u32 i = 0; i < state->system_count; ++i)
  {
    if (strcmp(state->systems[i].symbol_name, system->symbol_name) == 0 ||
        state->systems[i].id == system->id)
    {
      ldk_meta_error_location(state, system->metadata_path, system->metadata_line);
      ldk_meta_set_error(state, "duplicate system name or system id");
      return false;
    }
  }

  systems = (LDKMetaSystem *)realloc(state->systems,
      ((size_t)state->system_count + 1u) * sizeof(*systems));
  if (!systems)
  {
    ldk_meta_set_error(state, "failed to allocate system metadata");
    return false;
  }

  state->systems = systems;
  state->systems[state->system_count++] = *system;
  return true;
}

static bool ldk_meta_path_is_header(const char *path)
{
  const char *dot = path ? strrchr(path, '.') : NULL;
  return dot && (strcmp(dot, ".h") == 0 || strcmp(dot, ".hpp") == 0 ||
                    strcmp(dot, ".hh") == 0);
}

static bool ldk_meta_parse_system_struct(LDKMetaState *state,
    const char *declaration, const char *path, LDKMetaSystem *system)
{
  const char *cursor = declaration;
  const char *open_brace;
  const char *close_brace;
  const char *name_begin;
  const char *name_end;
  u32 first_field;

  if (strncmp(cursor, "typedef", strlen("typedef")) != 0 ||
      ldk_meta_is_ident_char(cursor[strlen("typedef")]))
  {
    return false;
  }
  cursor += strlen("typedef");
  while (isspace((unsigned char)*cursor))
  {
    ++cursor;
  }
  if (strncmp(cursor, "struct", strlen("struct")) != 0 ||
      ldk_meta_is_ident_char(cursor[strlen("struct")]))
  {
    return false;
  }

  if (!ldk_meta_path_is_header(path))
  {
    ldk_meta_set_error(state, "stateful //@system structs must be declared in a header");
    return false;
  }

  open_brace = strchr(cursor, '{');
  if (!open_brace)
  {
    ldk_meta_set_error(state, "expected '{' in system struct");
    return false;
  }
  close_brace = ldk_meta_find_matching_brace(open_brace);
  if (!close_brace)
  {
    ldk_meta_set_error(state, "unclosed system struct");
    return false;
  }

  name_begin = close_brace + 1;
  while (*name_begin && isspace((unsigned char)*name_begin))
  {
    ++name_begin;
  }
  name_end = name_begin;
  while (*name_end && ldk_meta_is_ident_char(*name_end))
  {
    ++name_end;
  }
  if (name_begin == name_end)
  {
    ldk_meta_set_error(state, "expected typedef name after system struct");
    return false;
  }

  ldk_meta_copy_ident(system->type_name, sizeof(system->type_name),
      name_begin, name_end);
  snprintf(system->symbol_name, sizeof(system->symbol_name), "%s",
      system->type_name);
  if (!system->name[0])
  {
    snprintf(system->name, sizeof(system->name), "%s", system->type_name);
  }
  if (!ldk_meta_system_name_is_valid(system->name))
  {
    ldk_meta_set_error(state, "system name must be a C identifier");
    return false;
  }
  if (!ldk_meta_system_callbacks_are_valid(state, system))
  {
    return false;
  }
  snprintf(system->source_path, sizeof(system->source_path), "%s", path);
  for (char *c = system->source_path; *c; ++c)
  {
    if (*c == '\\')
    {
      *c = '/';
    }
    else if (*c == '"')
    {
      ldk_meta_set_error(state, "system header path contains a quote");
      return false;
    }
  }
  system->stateful = true;
  system->first_field = state->field_count;
  system->first_group = state->group_count;
  first_field = state->field_count;
  if (!ldk_meta_parse_struct_body(state, system->type_name, open_brace + 1,
          close_brace, system->first_group))
  {
    return false;
  }
  system->field_count = state->field_count - first_field;
  system->group_count = state->group_count - system->first_group;

  if (!system->update[0] && !system->initialize[0] && !system->terminate[0])
  {
    ldk_meta_set_error(state,
        "stateful //@system requires update, initialize/init or terminate");
    return false;
  }

  return true;
}

static bool ldk_meta_parse_system_function(LDKMetaState *state,
    const char *declaration, LDKMetaSystem *system)
{
  const char *open_paren = strchr(declaration, '(');
  const char *name_end;
  const char *name_begin;
  char function_name[128];

  if (!open_paren)
  {
    ldk_meta_set_error(state, "expected function declaration after //@system");
    return false;
  }

  name_end = open_paren;
  while (name_end > declaration && isspace((unsigned char)name_end[-1]))
  {
    --name_end;
  }
  name_begin = name_end;
  while (name_begin > declaration && ldk_meta_is_ident_char(name_begin[-1]))
  {
    --name_begin;
  }
  if (name_begin == name_end ||
      (!isalpha((unsigned char)*name_begin) && *name_begin != '_'))
  {
    ldk_meta_set_error(state, "expected function identifier after //@system");
    return false;
  }

  ldk_meta_copy_ident(function_name, sizeof(function_name), name_begin, name_end);
  if (system->update[0])
  {
    ldk_meta_set_error(state,
        "function //@system uses the annotated function as update; remove update=");
    return false;
  }
  snprintf(system->update, sizeof(system->update), "%s", function_name);
  if (!ldk_meta_system_callbacks_are_valid(state, system))
  {
    return false;
  }

  if (system->name[0])
  {
    if (!ldk_meta_system_name_is_valid(system->name))
    {
      ldk_meta_set_error(state,
          "function //@system name must be a C identifier");
      return false;
    }
    snprintf(system->symbol_name, sizeof(system->symbol_name), "%s",
        system->name);
  }
  else
  {
    snprintf(system->symbol_name, sizeof(system->symbol_name), "%s",
        function_name);
    snprintf(system->name, sizeof(system->name), "%s", function_name);
  }

  system->stateful = false;
  return true;
}

bool ldk_meta_parse_system_at(
    LDKMetaState *state, const char *marker, const char *path)
{
  const char *annotation_begin = marker + strlen("//@system");
  const char *annotation_end = strchr(annotation_begin, '\n');
  const char *declaration;
  LDKMetaSystem system;

  memset(&system, 0, sizeof(system));
  system.metadata_path = state->source_path;
  system.metadata_line = ldk_meta_line_at(state->source_text, marker);
  snprintf(system.flags, sizeof(system.flags), "LDK_SYSTEM_FLAG_ENABLED");
  snprintf(system.bucket, sizeof(system.bucket), "LDK_SYSTEM_BUCKET_UPDATE");
  snprintf(system.order, sizeof(system.order), "0");

  if (!annotation_end)
  {
    annotation_end = annotation_begin + strlen(annotation_begin);
  }
  if (!ldk_meta_parse_system_options(
          state, annotation_begin, annotation_end, &system))
  {
    return false;
  }

  declaration = annotation_end;
  while (*declaration && isspace((unsigned char)*declaration))
  {
    ++declaration;
  }
  if (!*declaration)
  {
    ldk_meta_set_error(state, "missing declaration after //@system");
    return false;
  }

  if (!ldk_meta_parse_system_struct(state, declaration, path, &system))
  {
    if (state->error[0])
    {
      return false;
    }
    if (!ldk_meta_parse_system_function(state, declaration, &system))
    {
      return false;
    }
  }

  return ldk_meta_push_system(state, &system);
}

