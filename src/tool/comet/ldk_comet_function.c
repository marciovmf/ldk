#include "ldk_comet_internal.h"

static bool s_error(LDKMetaState *state, const char *message)
{
  ldk_meta_set_error(state, message);
  return false;
}

static bool s_identifier(const char **p, char *out, size_t capacity)
{
  char token[128];
  if (!ldk_meta_token(p, token) ||
      (!isalpha((unsigned char)token[0]) && token[0] != '_') ||
      strlen(token) >= capacity)
    return false;
  strcpy(out, token);
  return true;
}

static bool s_take(const char **p, const char *expected)
{
  const char *next = *p;
  char token[128];
  if (!ldk_meta_token(&next, token) || strcmp(token, expected))
    return false;
  *p = next;
  return true;
}

const LDKMetaArray *ldk_meta_array_find(const LDKMetaState *state,
    const char *name)
{
  /* Existing game projects can supply only their own headers. */
  static const LDKMetaArray known[] = {
      {"LDKFunctionFloatArray", "float", LDK_FUNCTION_ARRAY_CAPACITY},
      {"LDKFunctionQuatArray", "Quat", LDK_FUNCTION_ARRAY_CAPACITY}};
  for (; state; state = state->external)
    for (u32 i = 0; i < state->array_count; ++i)
      if (!strcmp(state->arrays[i].name, name))
        return &state->arrays[i];
  for (size_t i = 0; i < sizeof(known) / sizeof(*known); ++i)
    if (!strcmp(known[i].name, name))
      return &known[i];
  return NULL;
}

const LDKMetaTypeInfo *ldk_meta_function_type(const LDKMetaState *state,
    const char *name)
{
  const LDKMetaTypeInfo *type = ldk_meta_type_find(name);
  if (!type)
  {
    const LDKMetaArray *array = ldk_meta_array_find(state, name);
    if (!array)
      return NULL;
    char spelling[64];
    snprintf(spelling, sizeof(spelling), "const %s *", array->element);
    type = ldk_meta_type_find(spelling);
  }
  return type && type->member ? type : NULL;
}

static bool s_array(LDKMetaState *state, const char *p)
{
  LDKMetaArray array = {0};
  char token[128], tag[64] = {0};
  if (!s_take(&p, "typedef") || !s_take(&p, "struct"))
    return s_error(state, "@array requires a typedef struct");
  if (!s_take(&p, "{") &&
      (!s_identifier(&p, tag, sizeof(tag)) || !s_take(&p, "{")))
    return s_error(state, "invalid @array struct declaration");
  if (!s_take(&p, "u32") || !s_take(&p, "count") || !s_take(&p, ";") ||
      !s_identifier(&p, array.element, sizeof(array.element)) ||
      !s_take(&p, "values") || !s_take(&p, "[") || !ldk_meta_token(&p, token))
    return s_error(state, "@array expects u32 count and T values[capacity]");
  if (!strcmp(token, "LDK_FUNCTION_ARRAY_CAPACITY"))
    array.capacity = LDK_FUNCTION_ARRAY_CAPACITY;
  else
  {
    char *end;
    unsigned long n = strtoul(token, &end, 10);
    if (*end == 'U' || *end == 'u')
      ++end;
    if (*end || token[0] == '0' || !n || n > LDK_FUNCTION_ARRAY_CAPACITY)
      return s_error(state, "unsupported @array capacity");
    array.capacity = (u32)n;
  }
  if (!s_take(&p, "]") || !s_take(&p, ";") || !s_take(&p, "}") ||
      !s_identifier(&p, array.name, sizeof(array.name)) || !s_take(&p, ";"))
    return s_error(state, "invalid @array layout or missing typedef name");
  char spelling[64];
  snprintf(spelling, sizeof(spelling), "const %s *", array.element);
  if (!strcmp(array.element, "char") || !ldk_meta_type_find(spelling))
    return s_error(state, "unsupported @array element type");
  if (ldk_meta_type_find(array.name))
    return s_error(state, "@array name conflicts with a reflected type");
  for (u32 i = 0; i < state->array_count; ++i)
    if (!strcmp(state->arrays[i].name, array.name))
      return s_error(state, "duplicate @array type");
  const LDKMetaArray *known = ldk_meta_array_find(state->external, array.name);
  if (known && (strcmp(known->element, array.element) ||
          known->capacity != array.capacity))
    return s_error(state, "conflicting @array layout");
  LDKMetaArray *items = realloc(state->arrays,
      (state->array_count + 1u) * sizeof(*items));
  if (!items)
    return s_error(state, "cannot allocate @array metadata");
  state->arrays = items;
  items[state->array_count++] = array;
  return true;
}

bool ldk_meta_parse_arrays(LDKMetaState *state, const char *text)
{
  const char *p = text;
  while ((p = strstr(p, "//@array")) != NULL)
  {
    const char *marker = p;
    p += strlen("//@array");
    if (*p && !isspace((unsigned char)*p))
      continue;
    ldk_meta_error_location(state, state->source_path,
        ldk_meta_line_at(text, marker));
    if (!s_array(state, p))
      return false;
  }
  return true;
}

static bool s_prototype(LDKMetaState *state, LDKMetaFunction *f, const char *p)
{
  if (s_take(&p, "LDK_API") || s_take(&p, "LDK_GAME_API") ||
      s_take(&p, "X_MATH_API") || s_take(&p, "extern"))
  {
    /* Storage annotations have no effect on the parameter types. */
  }
  if (s_take(&p, "const"))
  {
    if (!s_take(&p, "char") || !s_take(&p, "*"))
      return s_error(state, "unsupported reflected function return type");
    strcpy(f->return_type, "const char *");
  }
  else if (!s_identifier(&p, f->return_type, sizeof(f->return_type)))
    return s_error(state, "missing function return type");
  if (!ldk_meta_function_type(state, f->return_type))
    return s_error(state, "unsupported reflected function return type");
  if (!s_identifier(&p, f->name, sizeof(f->name)) || !s_take(&p, "("))
    return s_error(state, "invalid reflected function declaration");
  if (!s_take(&p, "void"))
  {
    do
    {
      if (f->native_count == LDK_META_NATIVE_CAPACITY)
        return s_error(state, "too many native parameters");
      LDKMetaNativeParameter *arg = &f->native[f->native_count];
      arg->is_const = s_take(&p, "const");
      if (!s_identifier(&p, arg->type, sizeof(arg->type)))
        return s_error(state, "expected a named C parameter or (void)");
      arg->pointer = s_take(&p, "*");
      if (!s_identifier(&p, arg->name, sizeof(arg->name)))
        return s_error(state, "missing parameter name or unsupported pointer");
      for (u32 j = 0; j < f->native_count; ++j)
        if (!strcmp(f->native[j].name, arg->name))
          return s_error(state, "duplicate reflected parameter name");
      ++f->native_count;
    } while (s_take(&p, ","));
  }
  if (!s_take(&p, ")") || !s_take(&p, ";"))
    return s_error(state, "expected a reflected function prototype");
  return true;
}

static void s_signature(LDKMetaFunction *f)
{
  char signature[16384];
  size_t used = (size_t)snprintf(signature, sizeof(signature), "%s:%s:%u:%s",
      f->name, f->return_type, (unsigned)f->pure, f->context);
  for (u32 i = 0; i < f->parameter_count; ++i)
    used += (size_t)snprintf(signature + used, sizeof(signature) - used,
        ":%s:%s", f->parameters[i].type, f->parameters[i].name);
  for (u32 i = 0; i < f->output_count; ++i)
    used += (size_t)snprintf(signature + used, sizeof(signature) - used,
        ":out:%s:%s", f->outputs[i].type, f->outputs[i].name);
  /* A shared count constrains pin lengths. Include those relationships. */
  for (u32 i = 0; i < f->native_count; ++i)
  {
    const LDKMetaNativeParameter *p = &f->native[i];
    if (p->count_parameter)
      used += (size_t)snprintf(signature + used, sizeof(signature) - used,
          ":array:%s:%s", p->name, f->native[p->count_parameter - 1].name);
  }
  if (f->event)
    snprintf(signature + used, sizeof(signature) - used, ":event");
  f->signature = ldk_meta_hash_fnv1a32(signature);
  if (!f->signature || f->signature == UINT32_MAX)
    f->signature = 1u;
}

/* Event declarations retain their own grammar and emitters. */
static bool s_event(LDKMetaState *state, LDKMetaFunction *f)
{
  if (strcmp(f->return_type, "bool") ||
      f->native_count > LDK_META_FUNCTION_PARAMETER_CAPACITY)
    return s_error(state, "event requires a bool emitter with value inputs");
  const char *p = f->annotation;
  while (*p)
  {
    while (isspace((unsigned char)*p))
      ++p;
    if (!*p)
      break;
    size_t len = strcspn(p, " \t");
    if (len > 9 && len - 9 < sizeof(f->category) &&
        !strncmp(p, "category=", 9) && !f->category[0])
    {
      for (size_t j = 9; j < len; ++j)
        if (!isalnum((unsigned char)p[j]) && p[j] != '_' && p[j] != '-')
          return s_error(state, "invalid event category");
      memcpy(f->category, p + 9, len - 9);
    }
    else if (len > 7 && !strncmp(p, "string=", 7))
    {
      u32 i = 0;
      while (i < f->native_count && (strlen(f->native[i].name) != len - 7 ||
          strncmp(p + 7, f->native[i].name, len - 7)))
        ++i;
      if (i == f->native_count || f->native[i].input)
        return s_error(state, "unknown or duplicate event string parameter");
      f->native[i].input = i + 1u;
    }
    else
      return s_error(state, "unsupported event annotation option");
    p += len;
  }
  for (u32 i = 0; i < f->native_count; ++i)
  {
    LDKMetaNativeParameter *arg = &f->native[i];
    bool string = arg->is_const && arg->pointer && !strcmp(arg->type, "char");
    const char *type = string ? "const char *" : arg->type;
    if (string != (arg->input != 0) || (!string && arg->pointer) ||
        !strcmp(type, "void") || ldk_meta_array_find(state, type) ||
        !ldk_meta_function_type(state, type))
      return s_error(state, "events require value inputs or marked strings");
    arg->input = i + 1u;
    strcpy(f->parameters[i].name, arg->name);
    strcpy(f->parameters[i].type, type);
  }
  f->parameter_count = f->native_count;
  if (!f->category[0])
    strcpy(f->category, "Events");
  return true;
}

bool ldk_meta_parse_function_at(LDKMetaState *state, const char *marker)
{
  LDKMetaFunction f = {0};
  f.source_path = state->source_path;
  f.source_line = ldk_meta_line_at(state->source_text, marker);
  f.event = !strncmp(marker, "//@event", 8);
  const char *tag = f.event ? "//@event" : "//@node";
  if (strncmp(marker, tag, strlen(tag)) ||
      !isspace((unsigned char)marker[strlen(tag)]))
    return s_error(state, "expected a node or event annotation");
  const char *ext = strrchr(state->source_path, '.');
  if (!f.event && (!ext || (strcmp(ext, ".h") && strcmp(ext, ".hpp") &&
          strcmp(ext, ".hh"))))
    return s_error(state, "nodes require a visible header declaration");
  const char *p = marker + strlen(tag);
  size_t len = strcspn(p, "\r\n");
  if (len >= sizeof(f.annotation) || !p[len])
    return s_error(state, "invalid annotation length or missing prototype");
  memcpy(f.annotation, p, len);
  if (!s_prototype(state, &f, p + len))
    return false;
  if (!(f.event ? s_event(state, &f) : ldki_script_bind_node(state, &f)))
    return false;
  s_signature(&f);

  if (state->function_count == state->function_capacity)
  {
    u32 capacity = state->function_capacity;
    u32 next = capacity ? capacity * 2u : 8u;
    if (next <= capacity || SIZE_MAX / next < sizeof(f))
      return s_error(state, "too many function declarations");
    LDKMetaFunction *functions = realloc(state->functions,
        (size_t)next * sizeof(*functions));
    if (!functions)
      return s_error(state, "out of memory for function metadata");
    state->functions = functions;
    state->function_capacity = next;
  }
  state->functions[state->function_count++] = f;
  return true;
}

bool ldk_meta_validate_functions(LDKMetaState *state, const LDKMetaState *external)
{
  for (u32 i = 0; i < state->function_count; ++i)
  {
    const LDKMetaFunction *f = &state->functions[i];
    for (u32 j = 0; j < i + (external ? external->function_count : 0u); ++j)
    {
      const LDKMetaFunction *other = j < i ? &state->functions[j] : &external->functions[j - i];
      if (!strcmp(f->name, other->name))
      {
        ldk_meta_error_location(state, f->source_path, f->source_line);
        return s_error(state, "duplicate reflected function name");
      }
    }
  }
  return true;
}

void ldk_meta_write_functions(FILE *out, const LDKMetaState *state)
{
  for (u32 i = 0; i < state->function_count; ++i)
  {
    const LDKMetaFunction *f = &state->functions[i];
    if (f->event)
    {
      /* The declaration itself is the event schema. Comet implements the
       * emitter, so user code only declares and calls it. */
      fprintf(out, "bool %s(", f->name);
      if (!f->parameter_count) fprintf(out, "void");
      for (u32 j = 0; j < f->parameter_count; ++j)
        fprintf(out, "%s%s ldk_event_arg_%u", j ? ", " : "", f->parameters[j].type, j);
      fprintf(out, ")\n{\n");
      if (f->parameter_count)
      {
        fprintf(out, "  LDKFunctionValue args[%u] = {0};\n", f->parameter_count);
        for (u32 j = 0; j < f->parameter_count; ++j)
        {
          const LDKMetaTypeInfo *type = ldk_meta_function_type(state, f->parameters[j].type);
          fprintf(out, "  args[%u].type = %s;\n", j, type->kind);
          fprintf(out, "  args[%u].%s = ldk_event_arg_%u;\n", j, type->member, j);
        }
      }
      fprintf(out, "  return ldk_event_emit(\"%s\", %uu, %s, %uu);\n}\n\n",
          f->name, f->signature, f->parameter_count ? "args" : "NULL", f->parameter_count);
      continue;
    }
    ldki_script_write_invoker(out, state, f, i);
  }
  fprintf(out, "u32 game_function_metadata_count(void)\n{\n  return %uu;\n}\n\n", state->function_count);
  fprintf(out, "const LDKFunctionMeta *game_function_metadata_get(u32 index)\n{\n");
  if (state->function_count)
  {
    fprintf(out, "  static const LDKFunctionMeta functions[] = {\n");
    for (u32 i = 0; i < state->function_count; ++i)
    {
      const LDKMetaFunction *f = &state->functions[i];
      fprintf(out, "    { .name = \"%s\", .signature = %uu, .pure = %s, .return_type = %s, .parameter_count = %uu,\n",
          f->name, f->signature, f->pure ? "true" : "false", ldk_meta_function_type(state, f->return_type)->kind, f->parameter_count);
      if (f->parameter_count)
      {
        fprintf(out, "      .parameters = {");
        for (u32 j = 0; j < f->parameter_count; ++j)
          fprintf(out, "%s{\"%s\", %s}", j ? ", " : "", f->parameters[j].name,
              ldk_meta_function_type(state, f->parameters[j].type)->kind);
        fprintf(out, "},\n");
      }
      if (f->output_count)
      {
        fprintf(out, "      .output_count = %uu, .outputs = {", f->output_count);
        for (u32 j = 0; j < f->output_count; ++j)
          fprintf(out, "%s{\"%s\", %s}", j ? ", " : "", f->outputs[j].name,
              ldk_meta_function_type(state, f->outputs[j].type)->kind);
        fprintf(out, "},\n");
      }
      if (f->event)
        fprintf(out, "      .category = \"%s\", .event = true },\n", f->category);
      else
        fprintf(out, "      .category = \"%s\", .invoke = ldk_generated_invoke_%u },\n", f->category, i);
    }
    fprintf(out, "  };\n  return index < %uu ? &functions[index] : NULL;\n", state->function_count);
  }
  else fprintf(out, "  (void)index;\n  return NULL;\n");
  fprintf(out, "}\n\n");
}
