#include "ldk_comet_internal.h"

u32 ldk_meta_hash_fnv1a32(const char* text)
{
  u32 hash = 2166136261u;

  while (*text)
  {
    hash ^= (u8)*text;
    hash *= 16777619u;
    text += 1;
  }

  if (hash == 0u)
  {
    hash = 1u;
  }

  return hash;
}

u64 ldk_meta_hash_fnv1a64(const char *text)
{
  u64 hash = UINT64_C(14695981039346656037);

  while (*text)
  {
    hash ^= (u8)*text;
    hash *= UINT64_C(1099511628211);
    text += 1;
  }

  return hash;
}

void ldk_meta_set_error(LDKMetaState* state, const char* msg)
{
  if (!state || !msg)
  {
    return;
  }

  snprintf(state->error, sizeof(state->error), "%s", msg);
}

/* Diagnostics refer to source declarations, not the generated header. */
u32 ldk_meta_line_at(const char *text, const char *at)
{
  u32 line = 1u;
  if (!text || !at)
  {
    return 0u;
  }
  while (text < at)
  {
    if (*text++ == '\n')
    {
      ++line;
    }
  }
  return line;
}

void ldk_meta_error_location(LDKMetaState *state,
    const char *path, u32 line)
{
  state->error_path = path;
  state->error_line = line;
}

void ldk_meta_error_at(LDKMetaState *state, const char *at,
    const char *message)
{
  ldk_meta_error_location(state, state->source_path,
      ldk_meta_line_at(state->source_text, at));
  ldk_meta_set_error(state, message);
}

void ldk_meta_error_field(LDKMetaState *state,
    const LDKMetaField *field, const char *message)
{
  ldk_meta_error_location(state, field->source_path, field->source_line);
  ldk_meta_set_error(state, message);
}

bool ldk_meta_read_file(const char* path, char** out_text, size_t* out_size)
{
  FILE* file = NULL;
  long size = 0;
  char* text = NULL;
  size_t read_size = 0;

  if (!path || !out_text || !out_size)
  {
    return false;
  }

  file = fopen(path, "rb");
  if (!file)
  {
    return false;
  }

  fseek(file, 0, SEEK_END);
  size = ftell(file);
  fseek(file, 0, SEEK_SET);

  if (size < 0)
  {
    fclose(file);
    return false;
  }

  text = (char*)malloc((size_t)size + 1u);
  if (!text)
  {
    fclose(file);
    return false;
  }

  read_size = fread(text, 1u, (size_t)size, file);
  fclose(file);

  text[read_size] = 0;

  *out_text = text;
  *out_size = read_size;
  return true;
}

void ldk_meta_display_name_from_field_name(
    char *out, size_t out_size, const char *name)
{
  size_t write_index = 0u;
  bool capitalize = true;

  if (!out || out_size == 0u)
  {
    return;
  }

  out[0] = 0;
  if (!name)
  {
    return;
  }

  for (size_t i = 0u; name[i] != 0 && write_index + 1u < out_size; ++i)
  {
    unsigned char c = (unsigned char)name[i];

    if (c == '_')
    {
      out[write_index++] = ' ';
      capitalize = true;
      continue;
    }

    if (capitalize)
    {
      c = (unsigned char)toupper(c);
      capitalize = false;
    }

    out[write_index++] = (char)c;
  }

  out[write_index] = 0;
}

char* ldk_meta_trim(char* text)
{
  char* end = NULL;

  while (*text && isspace((unsigned char)*text))
  {
    text += 1;
  }

  end = text + strlen(text);
  while (end > text && isspace((unsigned char)end[-1]))
  {
    end -= 1;
  }

  *end = 0;
  return text;
}

bool ldk_meta_is_ident_char(char c)
{
  return isalnum((unsigned char)c) || c == '_';
}

void ldk_meta_copy_ident(char* dst, size_t dst_size, const char* begin, const char* end)
{
  size_t size = 0;

  if (!dst || dst_size == 0)
  {
    return;
  }

  size = (size_t)(end - begin);
  if (size >= dst_size)
  {
    size = dst_size - 1u;
  }

  memcpy(dst, begin, size);
  dst[size] = 0;
}

bool ldk_meta_push_component(LDKMetaState* state, const LDKMetaComponent* component)
{
  LDKMetaComponent* new_components = NULL;
  u32 new_capacity = 0;

  if (state->component_count == state->component_capacity)
  {
    new_capacity = state->component_capacity == 0u ? 16u : state->component_capacity * 2u;
    new_components = (LDKMetaComponent*)realloc(
        state->components,
        sizeof(LDKMetaComponent) * new_capacity);

    if (!new_components)
    {
      return false;
    }

    state->components = new_components;
    state->component_capacity = new_capacity;
  }

  state->components[state->component_count] = *component;
  state->component_count += 1u;
  return true;
}

bool ldk_meta_push_field(LDKMetaState* state, const LDKMetaField* field)
{
  LDKMetaField* new_fields = NULL;
  u32 new_capacity = 0;

  if (state->field_count == state->field_capacity)
  {
    new_capacity = state->field_capacity == 0u ? 64u : state->field_capacity * 2u;
    new_fields = (LDKMetaField*)realloc(
        state->fields,
        sizeof(LDKMetaField) * new_capacity);

    if (!new_fields)
    {
      return false;
    }

    state->fields = new_fields;
    state->field_capacity = new_capacity;
  }

  state->fields[state->field_count] = *field;
  state->field_count += 1u;
  return true;
}

bool ldk_meta_push_group(LDKMetaState *state, const LDKMetaGroup *group)
{
  LDKMetaGroup *new_groups = NULL;
  u32 new_capacity = 0;

  if (state->group_count == state->group_capacity)
  {
    new_capacity = state->group_capacity == 0u ? 32u : state->group_capacity * 2u;
    new_groups = (LDKMetaGroup *)realloc(
        state->groups, sizeof(LDKMetaGroup) * new_capacity);
    if (!new_groups)
    {
      return false;
    }

    state->groups = new_groups;
    state->group_capacity = new_capacity;
  }

  state->groups[state->group_count] = *group;
  state->group_count += 1u;
  return true;
}

bool ldk_meta_token(const char **cursor, char token[128])
{
  const char *p = *cursor;
  size_t n = 0;
  for (;;)
  {
    while (isspace((unsigned char)*p))
    {
      ++p;
    }
    if (p[0] == '/' && p[1] == '/')
    {
      while (*p && *p != '\n')
      {
        ++p;
      }
      continue;
    }
    if (p[0] == '/' && p[1] == '*')
    {
      const char *end = strstr(p + 2, "*/");
      if (!end)
      {
        return false;
      }
      p = end + 2;
      continue;
    }
    break;
  }
  if (!*p)
  {
    return false;
  }
  if (*p == '\'' || *p == '"')
  {
    char quote = *p++;
    while (*p && *p != quote)
    {
      if (*p == '\\' && p[1])
      {
        ++p;
      }
      ++p;
    }
    if (!*p)
    {
      return false;
    }
    ++p;
    token[n++] = quote;
  }
  else if (ldk_meta_is_ident_char(*p))
  {
    while (ldk_meta_is_ident_char(*p))
    {
      if (n + 1 >= 128)
      {
        return false;
      }
      token[n++] = *p++;
    }
  }
  else
  {
    token[n++] = *p++;
  }
  token[n] = 0;
  *cursor = p;
  return true;
}
