#include "ldk_comet_internal.h"

static bool ldk_meta_parse_field_line(
    LDKMetaState* state,
    const char* component_name,
    char* line,
    const char* pending_annotation,
    i32 group_index,
    const char *declaration_at,
    const char *annotation_at)
{
  LDKMetaField field;
  char* semi = NULL;
  char* text = NULL;
  char* comment = NULL;
  char* last_space = NULL;
  char* name = NULL;
  char* type = NULL;
  const bool inspected = pending_annotation != NULL;
  char requested_widget[64] = {0};
  bool requested_enum = false;

  memset(&field, 0, sizeof(field));
  field.group_index = group_index;
  field.source_path = state->source_path;
  field.source_line = ldk_meta_line_at(state->source_text,
      inspected ? annotation_at : declaration_at);
  comment = strstr(line, "//");
  if (comment)
  {
    *comment = 0;
  }
  text = ldk_meta_trim(line);
  if (!*text)
  {
    return true;
  }

  semi = strchr(text, ';');
  if (!semi)
  {
    return true;
  }
  *semi = 0;

  if (strchr(text, '[') || strchr(text, '('))
  {
    if (inspected)
    {
      ldk_meta_error_at(state, annotation_at,
          "//@inspect does not support C arrays or function declarations");
      return false;
    }
    return true;
  }

  last_space = strrchr(text, ' ');
  char *last_tab = strrchr(text, '\t');
  if (last_tab && (!last_space || last_tab > last_space)) last_space = last_tab;
  if (!last_space)
  {
    if (inspected)
    {
      ldk_meta_error_at(state, annotation_at,
          "//@inspect requires a supported 'type field;' declaration");
      return false;
    }
    return true;
  }

  bool pointer_field = strchr(last_space + 1, '*') != NULL ||
      strchr(text, '*') != NULL;
  *last_space = 0;
  type = ldk_meta_trim(text);
  name = ldk_meta_trim(last_space + 1);
  while (*name == '*') name++;
  if (!*type || !*name)
  {
    if (inspected)
    {
      ldk_meta_error_at(state, annotation_at,
          "//@inspect requires a supported 'type field;' declaration");
      return false;
    }
    return true;
  }

  snprintf(field.component_name, sizeof(field.component_name), "%s", component_name);
  snprintf(field.type_name, sizeof(field.type_name), "%s", type);
  snprintf(field.field_name, sizeof(field.field_name), "%s", name);
  ldk_meta_display_name_from_field_name(
      field.display_name, sizeof(field.display_name), name);

  if (inspected && !ldk_meta_apply_inspect_annotation(state, &field, pending_annotation))
  {
    char detail[sizeof(state->error)];
    snprintf(detail, sizeof(detail), "%s", state->error);
    snprintf(state->error, sizeof(state->error), "%s.%s: %.350s",
        component_name, name, detail);
    ldk_meta_error_location(state, state->source_path, field.source_line);
    return false;
  }
  requested_enum = strcmp(field.field_kind, "LDK_FIELD_ENUM") == 0;
  snprintf(requested_widget, sizeof(requested_widget), "%s", field.widget);
  if (field.flags & LDK_META_FLAG_HIDDEN)
  {
    /* Hidden fields can hold private pointers or opaque internal types. */
    return true;
  }
  if (field.element_type[0])
  {
    if (!(strcmp(type, "XArray") == 0 || strncmp(type, "XArray_", 7) == 0) ||
        !pointer_field)
    {
      snprintf(state->error, sizeof(state->error),
          "%s.%s: element_type requires an XArray pointer", component_name, name);
      ldk_meta_error_location(state, field.source_path, field.source_line);
      return false;
    }
    snprintf(field.field_kind, sizeof(field.field_kind), "LDK_FIELD_ARRAY");
    snprintf(field.widget, sizeof(field.widget), "LDK_FIELD_WIDGET_DEFAULT");
  }
  else if (pointer_field)
  {
    if (inspected)
    {
      snprintf(state->error, sizeof(state->error),
          "%s.%s: unsupported pointer; inspected XArray requires element_type=<known type>",
          component_name, name);
      ldk_meta_error_location(state, field.source_path, field.source_line);
      return false;
    }
    return true;
  }
  else if (!ldk_meta_kind_from_type(type, field.field_kind,
          sizeof(field.field_kind), field.widget, sizeof(field.widget)))
  {
    if (ldk_meta_enum_find(state, type))
    {
      snprintf(field.field_kind, sizeof(field.field_kind), "LDK_FIELD_ENUM");
      snprintf(field.widget, sizeof(field.widget), "LDK_FIELD_WIDGET_ENUM");
    }
    else
    {
      if (inspected)
      {
        snprintf(state->error, sizeof(state->error),
            "%s.%s: unsupported reflected type '%s'", component_name, name, type);
        ldk_meta_error_location(state, field.source_path, field.source_line);
        return false;
      }
      return true;
    }
  }

  /* Preserve an explicitly requested widget after resolving the C type. */
  if (requested_widget[0])
  {
    snprintf(field.widget, sizeof(field.widget), "%s", requested_widget);
  }
  if (requested_enum)
  {
    snprintf(field.field_kind, sizeof(field.field_kind), "LDK_FIELD_ENUM");
  }
  if (inspected && !field.element_type[0] &&
      (field.array_initializer[0] || field.array_changed[0] ||
          field.array_limit[0] || field.array_stable || field.array_max_count))
  {
    ldk_meta_error_field(state, &field,
        "array-only //@inspect option requires element_type=<known type>");
    return false;
  }
  if (inspected && strcmp(field.field_kind, "LDK_FIELD_ENUM") == 0 &&
      !ldk_meta_enum_find(state, type))
  {
    ldk_meta_error_field(state, &field,
        "//@inspect enum requires a reflected //@enum type");
    return false;
  }
  if (!ldk_meta_push_field(state, &field))
  {
    ldk_meta_error_field(state, &field, "failed to push metadata field");
    return false;
  }
  return true;
}

static bool ldk_meta_group_stack_push(
    i32 **stack, u32 *count, u32 *capacity, i32 value)
{
  i32 *new_stack;
  u32 new_capacity;

  if (*count == *capacity)
  {
    new_capacity = *capacity == 0u ? 8u : *capacity * 2u;
    new_stack = (i32 *)realloc(*stack, sizeof(i32) * new_capacity);
    if (!new_stack)
    {
      return false;
    }
    *stack = new_stack;
    *capacity = new_capacity;
  }

  (*stack)[(*count)++] = value;
  return true;
}

static bool ldk_meta_parse_group_name(
    LDKMetaState *state, const char *annotation, char *out_name, size_t out_size)
{
  const char *p = annotation;
  const char *begin;
  const char *end;
  size_t len;

  while (*p && isspace((unsigned char)*p))
  {
    ++p;
  }
  if (*p != '"')
  {
    ldk_meta_set_error(state, "expected quoted name after //@begin_group");
    return false;
  }

  begin = ++p;
  while (*p && *p != '"')
  {
    ++p;
  }
  if (*p != '"')
  {
    ldk_meta_set_error(state, "unterminated quoted name in //@begin_group");
    return false;
  }
  end = p;
  len = (size_t)(end - begin);
  if (len == 0u)
  {
    ldk_meta_set_error(state, "//@begin_group name cannot be empty");
    return false;
  }
  if (len >= out_size)
  {
    ldk_meta_set_error(state, "//@begin_group name is too long");
    return false;
  }

  memcpy(out_name, begin, len);
  out_name[len] = 0;
  return true;
}

bool ldk_meta_parse_struct_body(
    LDKMetaState* state,
    const char* component_name,
    const char* body_begin,
    const char* body_end,
    u32 first_group)
{
  char pending_annotation[512];
  const char *pending_at = NULL;
  const char* cursor = body_begin;
  i32 *group_stack = NULL;
  u32 group_stack_count = 0u;
  u32 group_stack_capacity = 0u;
  bool ok = true;

  pending_annotation[0] = 0;
  while (cursor < body_end)
  {
    char line[1024];
    char* inspect = NULL;
    char* begin_group = NULL;
    char* end_group = NULL;
    const char* next = cursor;
    size_t len = 0;
    bool field_ended;

    while (next < body_end && *next != '\n')
    {
      ++next;
    }
    len = (size_t)(next - cursor);
    if (len >= sizeof(line))
    {
      ldk_meta_error_at(state, cursor, "reflected declaration line is too long");
      ok = false;
      break;
    }
    memcpy(line, cursor, len);
    line[len] = 0;
    field_ended = strchr(line, ';') != NULL;
    begin_group = strstr(line, "//@begin_group");
    end_group = strstr(line, "//@end_group");
    inspect = strstr(line, "//@inspect");

    if (begin_group || end_group)
    {
      if (pending_at)
      {
        ldk_meta_error_at(state, pending_at,
            "//@inspect is not followed by a field declaration");
        ok = false;
        break;
      }
      if (begin_group)
      {
        LDKMetaGroup group;
        i32 local_index = (i32)(state->group_count - first_group);
        memset(&group, 0, sizeof(group));
        group.parent_index = group_stack_count > 0u
            ? group_stack[group_stack_count - 1u] : -1;
        if (!ldk_meta_parse_group_name(state,
                begin_group + strlen("//@begin_group"), group.name, sizeof(group.name)) ||
            !ldk_meta_push_group(state, &group) ||
            !ldk_meta_group_stack_push(&group_stack, &group_stack_count,
                &group_stack_capacity, local_index))
        {
          if (!state->error[0])
          {
            ldk_meta_set_error(state, "failed to allocate metadata group");
          }
          ldk_meta_error_location(state, state->source_path,
              ldk_meta_line_at(state->source_text, cursor));
          ok = false;
          break;
        }
      }
      else if (group_stack_count == 0u)
      {
        ldk_meta_error_at(state, cursor,
            "//@end_group without matching //@begin_group");
        ok = false;
        break;
      }
      else
      {
        group_stack_count -= 1u;
      }
    }
    else if (inspect)
    {
      if (pending_at)
      {
        ldk_meta_error_at(state, pending_at,
            "consecutive //@inspect annotations without a field");
        ok = false;
        break;
      }
      if (strlen(inspect + strlen("//@inspect")) >= sizeof(pending_annotation))
      {
        ldk_meta_error_at(state, cursor, "//@inspect annotation is too long");
        ok = false;
        break;
      }
      snprintf(pending_annotation, sizeof(pending_annotation), "%s",
          inspect + strlen("//@inspect"));
      pending_at = cursor + (inspect - line);
    }
    else
    {
      char *trimmed = ldk_meta_trim(line);
      /* Comments between an annotation and a field are harmless. */
      if (*trimmed && strncmp(trimmed, "//", 2) != 0 &&
          strncmp(trimmed, "/*", 2) != 0 &&
          *trimmed != '*' && strncmp(trimmed, "*/", 2) != 0)
      {
        i32 group_index = group_stack_count > 0u
            ? group_stack[group_stack_count - 1u] : -1;
        if (pending_at && !field_ended && *trimmed != '#')
        {
          ldk_meta_error_at(state, pending_at,
              "//@inspect requires a single-line field declaration");
          ok = false;
          break;
        }
        if (pending_at && *trimmed == '#')
        {
          ldk_meta_error_at(state, pending_at,
              "preprocessor directives between //@inspect and field are unsupported");
          ok = false;
          break;
        }
        if (!ldk_meta_parse_field_line(state, component_name, line,
                pending_at ? pending_annotation : NULL, group_index,
                cursor, pending_at))
        {
          ok = false;
          break;
        }
        if (field_ended)
        {
          pending_annotation[0] = 0;
          pending_at = NULL;
        }
      }
    }
    cursor = next;
    if (cursor < body_end && *cursor == '\n')
    {
      ++cursor;
    }
  }
  if (ok && pending_at)
  {
    ldk_meta_error_at(state, pending_at,
        "//@inspect is not followed by a field declaration");
    ok = false;
  }
  if (ok && group_stack_count != 0u)
  {
    ldk_meta_error_at(state, body_end,
        "unclosed //@begin_group in reflected struct");
    ok = false;
  }
  free(group_stack);
  return ok;
}

