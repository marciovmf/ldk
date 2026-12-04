#include "ldk_comet_internal.h"

/* Reflected enums use C identifiers as persistent names. Initializer
 * expressions are left to the C compiler, never evaluated by Comet. */
static bool ldk_meta_enum_token(const char **cursor, char token[128])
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

LDKMetaEnum *ldk_meta_enum_find(LDKMetaState *state, const char *type)
{
  for (u32 i = 0; i < state->enum_count; ++i)
  {
    if (strcmp(state->enums[i].name, type) == 0)
    {
      return &state->enums[i];
    }
  }
  return NULL;
}

bool ldk_meta_parse_enums(LDKMetaState *state, const char *path)
{
  char *text;
  size_t size;
  if (!ldk_meta_read_file(path, &text, &size))
  {
    ldk_meta_error_location(state, path, 0u);
    ldk_meta_set_error(state, "failed to read input file");
    return false;
  }
  state->source_path = path;
  state->source_text = text;
  const char *marker = text;
  bool ok = true;
  while ((marker = strstr(marker, "//@enum")) != NULL)
  {
    ldk_meta_error_location(state, path, ldk_meta_line_at(text, marker));
    marker += strlen("//@enum");
    if (ldk_meta_is_ident_char(*marker))
    {
      continue;
    }
    const char *p = strchr(marker, '\n');
    char token[128];
    LDKMetaEnum item = {0};
    if (!p || !ldk_meta_enum_token(&p, token) || strcmp(token, "typedef") ||
        !ldk_meta_enum_token(&p, token) || strcmp(token, "enum") ||
        !ldk_meta_enum_token(&p, token))
    {
      goto invalid;
    }
    if (strcmp(token, "{") != 0)
    {
      if (!ldk_meta_enum_token(&p, token) || strcmp(token, "{"))
      {
        goto invalid;
      }
    }
    if (!ldk_meta_enum_token(&p, token))
    {
      goto invalid;
    }
    while (strcmp(token, "}") != 0)
    {
      if (!(isalpha((unsigned char)token[0]) || token[0] == '_') ||
          item.count == 256)
      {
        goto invalid;
      }
      snprintf(item.items[item.count++], 128, "%s", token);
      if (!ldk_meta_enum_token(&p, token))
      {
        goto invalid;
      }
      if (strcmp(token, "=") == 0)
      {
        int depth = 0;
        bool expression = false;
        for (;;)
        {
          if (!ldk_meta_enum_token(&p, token) || !strcmp(token, "#"))
          {
            goto invalid;
          }
          if (!depth && (!strcmp(token, ",") || !strcmp(token, "}")))
          {
            break;
          }
          expression = true;
          if (!strcmp(token, "(") || !strcmp(token, "["))
          {
            ++depth;
          }
          if (!strcmp(token, ")") || !strcmp(token, "]"))
          {
            --depth;
          }
          if (depth < 0)
          {
            goto invalid;
          }
        }
        if (!expression)
        {
          goto invalid;
        }
      }
      if (!strcmp(token, "}"))
      {
        break;
      }
      if (strcmp(token, ",") || !ldk_meta_enum_token(&p, token))
      {
        goto invalid;
      }
    }
    if (!item.count || !ldk_meta_enum_token(&p, token) ||
        !(isalpha((unsigned char)token[0]) || token[0] == '_'))
    {
      goto invalid;
    }
    snprintf(item.name, sizeof(item.name), "%s", token);
    if (!ldk_meta_enum_token(&p, token) || strcmp(token, ";"))
    {
      goto invalid;
    }
    LDKMetaEnum *existing = ldk_meta_enum_find(state, item.name);
    if (existing)
    {
      if (memcmp(existing, &item, sizeof(item)))
      {
        goto invalid;
      }
    }
    else
    {
      LDKMetaEnum *items = realloc(state->enums,
          (state->enum_count + 1u) * sizeof(*items));
      if (!items)
      {
        goto invalid;
      }
      state->enums = items;
      items[state->enum_count++] = item;
    }
    marker = p;
    continue;
  invalid:
    ldk_meta_set_error(state,
        "invalid //@enum: expected typedef enum with 1..256 options; "
        "conditional declarations are unsupported");
    ok = false;
    break;
  }
  free(text);
  return ok;
}

void ldk_meta_write_enums(FILE *out, LDKMetaState *state)
{
  for (u32 i = 0; i < state->enum_count; ++i)
  {
    const LDKMetaEnum *item = &state->enums[i];
    fprintf(out, "static i64 ldk_enum_%s_read(const void *ptr)\n{\n"
        "  %s value;\n  memcpy(&value, ptr, sizeof(value));\n"
        "  return (i64)value;\n}\n", item->name, item->name);
    fprintf(out, "static void ldk_enum_%s_write(void *ptr, i64 raw)\n{\n"
        "  %s value = (%s)raw;\n  memcpy(ptr, &value, sizeof(value));\n}\n",
        item->name, item->name, item->name);
    for (u32 j = 0; j < item->count; ++j)
    {
      fprintf(out, "X_STATIC_ASSERT((%s) <= INT64_MAX, "
          "ldk_enum_%s_%s_fits_i64);\n",
          item->items[j], item->name, item->items[j]);
    }
    size_t common = strlen(item->items[0]);
    for (u32 j = 1; j < item->count; ++j)
    {
      size_t k = 0;
      while (k < common && item->items[0][k] == item->items[j][k])
      {
        ++k;
      }
      common = k;
    }
    while (common && item->items[0][common - 1] != '_')
    {
      --common;
    }
    fprintf(out, "static const LDKEnumOption ldk_enum_%s_options[] =\n{\n",
        item->name);
    for (u32 j = 0; j < item->count; ++j)
    {
      char label[128];
      snprintf(label, sizeof(label), "%s", item->items[j] + common);
      bool word_start = true;
      for (char *c = label; *c; ++c)
      {
        if (*c == '_')
        {
          *c = ' ';
          word_start = true;
        }
        else
        {
          *c = word_start ? (char)toupper((unsigned char)*c)
                          : (char)tolower((unsigned char)*c);
          word_start = false;
        }
      }
      fprintf(out, "  {\"%s\", \"%s\", (i64)%s},\n",
          item->items[j], label, item->items[j]);
    }
    fprintf(out, "};\nstatic const LDKEnumMeta ldk_enum_%s =\n{\n"
        "  \"%s\", ldk_enum_%s_options, %uu, sizeof(%s), _Alignof(%s),\n"
        "  ldk_enum_%s_read, ldk_enum_%s_write\n};\n\n",
        item->name, item->name, item->name, item->count, item->name,
        item->name, item->name, item->name);
  }
}

void ldk_meta_write_enum_reference(FILE *out, LDKMetaState *state,
    const LDKMetaField *field)
{
  if (ldk_meta_enum_find(state, field->type_name))
  {
    fprintf(out, "&ldk_enum_%s", field->type_name);
  }
  else
  {
    fprintf(out, "NULL");
  }
}

void ldk_meta_write_c_string(FILE *out, const char *text)
{
  const unsigned char *p = (const unsigned char *)(text ? text : "");
  fputc('"', out);
  while (*p)
  {
    switch (*p)
    {
    case '\\': fprintf(out, "\\\\"); break;
    case '"': fprintf(out, "\\\""); break;
    case '\n': fprintf(out, "\\n"); break;
    case '\r': fprintf(out, "\\r"); break;
    case '\t': fprintf(out, "\\t"); break;
    default: fputc((int)*p, out); break;
    }
    ++p;
  }
  fputc('"', out);
}

