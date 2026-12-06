#include "ldk_comet_internal.h"

static const LDKMetaTypeInfo *s_type(const char *name)
{
  const LDKMetaTypeInfo *type = ldk_meta_type_find(name);
  return type && type->member ? type : NULL;
}

static bool s_array_type(const char *name)
{
  return !strcmp(name, "const float *") || !strcmp(name, "const Quat *");
}

static void s_space(const char **p)
{
  while (isspace((unsigned char)**p)) ++*p;
}

static bool s_word(const char **p, char *out, size_t capacity)
{
  s_space(p);
  const char *begin = *p;
  if (!isalpha((unsigned char)**p) && **p != '_') return false;
  while (ldk_meta_is_ident_char(**p)) ++*p;
  size_t size = (size_t)(*p - begin);
  if (size >= capacity) return false;
  memcpy(out, begin, size);
  out[size] = 0;
  return true;
}

static bool s_take(const char **p, char ch)
{
  s_space(p);
  if (**p != ch) return false;
  ++*p;
  return true;
}

static bool s_error(LDKMetaState *state, const char *message)
{
  ldk_meta_set_error(state, message);
  return false;
}

bool ldk_meta_parse_function_at(LDKMetaState *state, const char *marker)
{
  LDKMetaFunction f = {0};
  f.source_path = state->source_path;
  f.source_line = ldk_meta_line_at(state->source_text, marker);
  f.event = !strncmp(marker, "//@event", strlen("//@event"));
  const char *ext = strrchr(state->source_path, '.');
  if (!f.event && (!ext || (strcmp(ext, ".h") && strcmp(ext, ".hpp") && strcmp(ext, ".hh"))))
    return s_error(state, "reflected functions require an externally visible header declaration");
  const char *p = marker + strlen(f.event ? "//@event" : "//@function");
  bool trailing_out = false;
  bool array_count_found = false;
  while (*p && *p != '\n' && *p != '\r')
  {
    while (*p == ' ' || *p == '\t') ++p;
    if (!*p || *p == '\n' || *p == '\r') break;
    const char *begin = p;
    while (*p && !isspace((unsigned char)*p)) ++p;
    size_t size = (size_t)(p - begin);
    if (size == 4 && !strncmp(begin, "pure", size) && !f.pure) f.pure = true;
    else if (size > 9 && size - 9 < sizeof(f.category) &&
        !strncmp(begin, "category=", 9) && !f.category[0])
    {
      for (size_t j = 9; j < size; ++j)
        if (!isalnum((unsigned char)begin[j]) && begin[j] != '_' && begin[j] != '-')
          return s_error(state, "invalid function category");
      memcpy(f.category, begin + 9, size - 9);
      f.category[size - 9] = 0;
    }
    else if (size == 3 && !strncmp(begin, "out", size) && !trailing_out) trailing_out = true;
    else if (size == 13 && !strncmp(begin, "context=audio", size) && !f.context[0])
      strcpy(f.context, "audio");
    else if (size == 21 && !strncmp(begin, "context=asset_manager", size) && !f.context[0])
      strcpy(f.context, "asset_manager");
    else if (size > 12 && size - 12 < sizeof(f.array_count_parameter) &&
        !strncmp(begin, "array_count=", 12) && !f.array_count_parameter[0])
    {
      memcpy(f.array_count_parameter, begin + 12, size - 12);
      f.array_count_parameter[size - 12] = 0;
    }
    else if (size > 7 && size - 7 < sizeof(f.string_parameters[0]) &&
        !strncmp(begin, "string=", 7) &&
        f.string_parameter_count < LDK_META_FUNCTION_PARAMETER_CAPACITY)
    {
      char *name = f.string_parameters[f.string_parameter_count];
      memcpy(name, begin + 7, size - 7);
      name[size - 7] = 0;
      for (u32 j = 0; j < f.string_parameter_count; ++j)
        if (!strcmp(name, f.string_parameters[j]))
          return s_error(state, "duplicate string parameter annotation");
      ++f.string_parameter_count;
    }
    else return s_error(state, "unsupported or duplicate function annotation option");
  }
  char word[128];
  if (!s_word(&p, word, sizeof(word))) return s_error(state, "missing function declaration");
  if (!strcmp(word, "LDK_API") || !strcmp(word, "LDK_GAME_API") ||
      !strcmp(word, "X_MATH_API") || !strcmp(word, "extern"))
    if (!s_word(&p, word, sizeof(word))) return s_error(state, "missing function return type");
  if (!strcmp(word, "const"))
  {
    if (!s_word(&p, word, sizeof(word)) || strcmp(word, "char") || !s_take(&p, '*'))
      return s_error(state, "unsupported reflected function return type");
    strcpy(word, "const char *");
  }
  if (!s_type(word))
    return s_error(state, "unsupported reflected function return type");
  strcpy(f.return_type, word);
  if (!s_word(&p, f.name, sizeof(f.name)) || !s_take(&p, '('))
    return s_error(state, "invalid reflected function declaration");
  if (f.context[0])
  {
    const char *context_type = !strcmp(f.context, "audio") ? "LDKAudio" : "LDKAssetManager";
    if (f.pure || !s_word(&p, word, sizeof(word)) || strcmp(word, context_type) ||
        !s_take(&p, '*') || !s_word(&p, word, sizeof(word)))
      return s_error(state, "context requires the matching module pointer as the first parameter and an impure function");
    if (s_take(&p, ')')) goto end;
    if (!s_take(&p, ',')) return s_error(state, "invalid audio context parameter");
  }
  else if (s_take(&p, ')'))
    return s_error(state, "use (void) for a function with no parameters");
  for (;;)
  {
    if (!s_word(&p, word, sizeof(word))) return s_error(state, "invalid reflected parameter type");
    if (!strcmp(word, "void") && !f.parameter_count && !f.context[0] && s_take(&p, ')')) break;
    LDKMetaFunctionParameter parameter = {0};
    LDKMetaFunctionParameter *param = &parameter;
    bool output = false;
    if (!strcmp(word, "const"))
    {
      if (!s_word(&p, word, sizeof(word)) || !s_take(&p, '*'))
        return s_error(state, "unsupported const pointer parameter");
      if (!strcmp(word, "char")) strcpy(param->type, "const char *");
      else if (f.array_count_parameter[0] && (!strcmp(word, "float") || !strcmp(word, "Quat")))
        snprintf(param->type, sizeof(param->type), "const %s *", word);
      else return s_error(state, "unsupported const pointer parameter");
    }
    else
    {
      if (!s_type(word) || !strcmp(word, "void")) return s_error(state, "unsupported reflected parameter type");
      strcpy(param->type, word);
      output = s_take(&p, '*');
      if (output && (!trailing_out || f.output_count >= LDK_META_FUNCTION_OUTPUT_CAPACITY))
        return s_error(state, "pointer output requires out annotation and supported output capacity");
    }
    if (!s_word(&p, param->name, sizeof(param->name)))
      return s_error(state, "reflected parameters must be named values; pointers require an explicit supported adapter");
    if (!strcmp(param->type, "const char *"))
    {
      bool found = false;
      for (u32 j = 0; j < f.string_parameter_count; ++j)
        if (!strcmp(param->name, f.string_parameters[j])) found = true;
      if (!found) return s_error(state, "const char * requires string=parameter_name");
    }
    for (u32 i = 0; i < f.parameter_count; ++i)
      if (!strcmp(param->name, f.parameters[i].name)) return s_error(state, "duplicate reflected parameter name");
    if (f.array_count_parameter[0] && !strcmp(param->name, f.array_count_parameter))
    {
      if (output || strcmp(param->type, "int") || f.output_count || !s_take(&p, ')'))
        return s_error(state, "array_count must identify a trailing int count parameter");
      array_count_found = true;
      break;
    }
    if (s_array_type(param->type))
      for (u32 i = 0; i < f.parameter_count; ++i)
        if (!strcmp(param->type, f.parameters[i].type))
          return s_error(state, "only one array input of each supported type is allowed");
    for (u32 i = 0; i < f.output_count; ++i)
      if (!strcmp(param->name, f.outputs[i].name)) return s_error(state, "duplicate reflected parameter name");
    if (output) f.outputs[f.output_count++] = parameter;
    else
    {
      if (f.output_count || f.parameter_count >= LDK_META_FUNCTION_PARAMETER_CAPACITY)
        return s_error(state, "outputs must follow all inputs; too many input parameters");
      f.parameters[f.parameter_count++] = parameter;
    }
    if (s_take(&p, ')')) break;
    if (!s_take(&p, ',')) return s_error(state, "invalid reflected parameter declaration");
  }
end:
  if (f.array_count_parameter[0])
  {
    bool found_array = false;
    for (u32 i = 0; i < f.parameter_count; ++i)
      if (s_array_type(f.parameters[i].type)) found_array = true;
    if (!array_count_found || !found_array || f.output_count)
      return s_error(state, "array_count requires array inputs, a trailing count, and no pointer outputs");
  }
  if ((trailing_out && !f.output_count) || (f.pure && !strcmp(f.return_type, "void") && !f.output_count))
    return s_error(state, "missing function output");
  if (!s_take(&p, ';')) return s_error(state, "expected a reflected function prototype");
  for (u32 j = 0; j < f.string_parameter_count; ++j)
  {
    bool found = false;
    for (u32 i = 0; i < f.parameter_count; ++i)
      if (!strcmp(f.parameters[i].name, f.string_parameters[j]) && !strcmp(f.parameters[i].type, "const char *"))
        found = true;
    if (!found) return s_error(state, "string option must name a const char * parameter");
  }
  if (f.event && (strcmp(f.return_type, "bool") || f.pure || f.context[0] ||
      f.output_count || f.array_count_parameter[0]))
    return s_error(state, "event requires a bool emitter prototype with value parameters (optional string adapter)");
  if (f.event && !f.category[0]) strcpy(f.category, "Events");
  /* Include parameter names as well as types to detect reordered same-type pins. */
  char signature[4096];
  size_t used = (size_t)snprintf(signature, sizeof(signature), "%s:%s:%u:%s",
      f.name, f.return_type, (unsigned)f.pure, f.context);
  for (u32 i = 0; i < f.parameter_count; ++i)
    used += (size_t)snprintf(signature + used, sizeof(signature) - used,
        ":%s:%s", f.parameters[i].type, f.parameters[i].name);
  for (u32 i = 0; i < f.output_count; ++i)
    used += (size_t)snprintf(signature + used, sizeof(signature) - used,
        ":out:%s:%s", f.outputs[i].type, f.outputs[i].name);
  if (f.array_count_parameter[0])
    snprintf(signature + used, sizeof(signature) - used, ":array_count:%s", f.array_count_parameter);
  if (f.event) snprintf(signature + used, sizeof(signature) - used, ":event");
  f.signature = ldk_meta_hash_fnv1a32(signature);
  if (!f.signature || f.signature == UINT32_MAX) f.signature = 1u;
  if (!f.category[0])
  {
    static const struct { const char *prefix, *category; } categories[] = {
      {"vec2_", "Vec2"}, {"vec3_", "Vec3"}, {"vec4_", "Vec4"},
      {"mat2_", "Mat2"}, {"mat3_", "Mat3"}, {"mat4_", "Mat4"},
      {"quat_", "Quat"}, {"quatdual_", "QuatDual"}, {"float_", "Math"},
      {"int_", "Math"}, {"i32_", "Math"}, {"deg_", "Math"}, {"rad_", "Math"},
      {"ldk_transform_", "Transform"},
      {"ldk_camera_", "Camera"}, {"ldk_audio_", "Audio"},
      {"ldk_asset_manager_", "Assets"}, {"ldk_ecs_system_", "Systems"},
      {"ldk_ecs_", "ECS"}, {"ldk_terrain_", "Terrain"},
      {"ldk_water_", "Water"}, {"ldk_grass_", "Grass"}
    };
    const char *category = !strcmp(f.context, "audio") ? "Audio" :
        !strcmp(f.context, "asset_manager") ? "Assets" : "Functions";
    if (!f.context[0])
      for (u32 j = 0; j < sizeof(categories) / sizeof(categories[0]); ++j)
        if (!strncmp(f.name, categories[j].prefix, strlen(categories[j].prefix)))
        {
          category = categories[j].category;
          break;
        }
    snprintf(f.category, sizeof(f.category), "%s", category);
  }
  LDKMetaFunction *functions = realloc(state->functions,
      (state->function_count + 1u) * sizeof(*functions));
  if (!functions) return s_error(state, "out of memory for function metadata");
  state->functions = functions;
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
          const LDKMetaTypeInfo *type = s_type(f->parameters[j].type);
          fprintf(out, "  args[%u].type = %s;\n", j, type->kind);
          if (!strcmp(f->parameters[j].type, "const char *"))
          {
            fprintf(out, "  if (!ldk_event_arg_%u || strlen(ldk_event_arg_%u) >= sizeof(args[%u].string)) return false;\n", j, j, j);
            fprintf(out, "  memcpy(args[%u].string, ldk_event_arg_%u, strlen(ldk_event_arg_%u) + 1u);\n", j, j, j);
          }
          else fprintf(out, "  args[%u].%s = ldk_event_arg_%u;\n", j, type->member, j);
        }
      }
      fprintf(out, "  return ldk_event_emit(\"%s\", %uu, %s, %uu);\n}\n\n",
          f->name, f->signature, f->parameter_count ? "args" : "NULL", f->parameter_count);
      continue;
    }
    const LDKMetaTypeInfo *result = s_type(f->return_type);
    fprintf(out, "static bool ldk_generated_invoke_%u(const LDKFunctionValue *args, LDKFunctionValue *out)\n{\n", i);
    if (!f->parameter_count) fprintf(out, "  (void)args;\n");
    if (f->context[0])
    {
      bool audio = !strcmp(f->context, "audio");
      fprintf(out, "  %s *context = ldk_module_get(%s);\n  if (!context) return false;\n",
          audio ? "LDKAudio" : "LDKAssetManager",
          audio ? "LDK_MODULE_AUDIO" : "LDK_MODULE_ASSET_MANAGER");
    }
    if (f->array_count_parameter[0])
    {
      bool first = true;
      for (u32 j = 0; j < f->parameter_count; ++j)
      {
        if (!s_array_type(f->parameters[j].type)) continue;
        const char *member = s_type(f->parameters[j].type)->member;
        if (first)
        {
          fprintf(out, "  u32 count = args[%u].%s.count;\n"
              "  if (!count || count > LDK_FUNCTION_ARRAY_CAPACITY) return false;\n", j, member);
          first = false;
        }
        else fprintf(out, "  if (args[%u].%s.count != count) return false;\n", j, member);
      }
    }
    fprintf(out, "  out->type = %s;\n  ", result->kind);
    bool string_result = !strcmp(f->return_type, "const char *");
    if (string_result) fprintf(out, "const char *returned = ");
    else if (result->member[0]) fprintf(out, "out->%s = ", result->member);
    fprintf(out, "%s(", f->name);
    if (f->context[0]) fprintf(out, "context");
    for (u32 j = 0; j < f->parameter_count; ++j)
      fprintf(out, "%sargs[%u].%s%s", j || f->context[0] ? ", " : "", j,
          s_type(f->parameters[j].type)->member,
          s_array_type(f->parameters[j].type) ? ".values" : "");
    if (f->array_count_parameter[0]) fprintf(out, ", (int)count");
    for (u32 j = 0; j < f->output_count; ++j)
      fprintf(out, "%s&out[%u].%s", j || f->parameter_count || f->context[0] ? ", " : "", j + 1u,
          s_type(f->outputs[j].type)->member);
    fprintf(out, ");\n");
    if (string_result)
      fprintf(out, "  if (!returned) returned = \"\";\n"
          "  size_t length = strlen(returned);\n"
          "  if (length >= sizeof(out->string)) return false;\n"
          "  memcpy(out->string, returned, length + 1u);\n");
    for (u32 j = 0; j < f->output_count; ++j)
      fprintf(out, "  out[%u].type = %s;\n", j + 1u, s_type(f->outputs[j].type)->kind);
    fprintf(out, "  return true;\n}\n\n");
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
          f->name, f->signature, f->pure ? "true" : "false", s_type(f->return_type)->kind, f->parameter_count);
      if (f->parameter_count)
      {
        fprintf(out, "      .parameters = {");
        for (u32 j = 0; j < f->parameter_count; ++j)
          fprintf(out, "%s{\"%s\", %s}", j ? ", " : "", f->parameters[j].name,
              s_type(f->parameters[j].type)->kind);
        fprintf(out, "},\n");
      }
      if (f->output_count)
      {
        fprintf(out, "      .output_count = %uu, .outputs = {", f->output_count);
        for (u32 j = 0; j < f->output_count; ++j)
          fprintf(out, "%s{\"%s\", %s}", j ? ", " : "", f->outputs[j].name,
              s_type(f->outputs[j].type)->kind);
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
