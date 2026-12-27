/* Translate native declarations into pins and invocation wrappers. */
#include "../comet/ldk_comet_internal.h"

static bool s_error(LDKMetaState *state, const char *message)
{
  ldk_meta_set_error(state, message);
  return false;
}

static LDKMetaNativeParameter *s_find(LDKMetaFunction *f, const char *name)
{
  for (u32 i = 0; i < f->native_count; ++i)
    if (!strcmp(f->native[i].name, name))
      return &f->native[i];
  return NULL;
}

static bool s_list(LDKMetaFunction *f, char *text, bool input, bool array)
{
  while (text)
  {
    char *next = strchr(text, ',');
    if (next)
      *next++ = 0;
    char *count = array ? strchr(text, ':') : NULL;
    if (count)
      *count++ = 0;
    LDKMetaNativeParameter *p = s_find(f, text);
    if (!p)
      return false;
    if (array)
    {
      LDKMetaNativeParameter *n = count ? s_find(f, count) : NULL;
      if (!n || n == p || p->count_parameter || p->is_count || n->count_parameter)
        return false;
      p->count_parameter = (u32)(n - f->native) + 1u;
      n->is_count = true;
    }
    else
    {
      u32 *slot = input ? &p->input : &p->output;
      if (*slot)
        return false;
      *slot = 1u;
    }
    text = next;
  }
  return true;
}

static bool s_options(LDKMetaState *state, LDKMetaFunction *f,
    bool *inputs)
{
  bool outputs = false, arrays = false;
  char options[sizeof(f->annotation)];
  char *dst = options;
  /* Spaces around a comma or colon belong to the same option. */
  for (const char *p = f->annotation; *p;)
  {
    if (!isspace((unsigned char)*p))
    {
      *dst++ = *p++;
      continue;
    }
    while (isspace((unsigned char)*p))
      ++p;
    if (dst > options && *p && !strchr(",:", *p) && !strchr(",:", dst[-1]))
      *dst++ = ' ';
  }
  *dst = 0;
  for (char *p = options; p && *p;)
  {
    char *word = p;
    p = strchr(word, ' ');
    if (p)
      *p++ = 0;
    char *value = strchr(word, '=');
    if (value)
    {
      *value++ = 0;
      if (!*value)
        return s_error(state, "empty annotation option");
    }
    if (!value && !strcmp(word, "pure") && !f->pure)
      f->pure = true;
    else if (value && !strcmp(word, "category") && !f->category[0] &&
        strlen(value) < sizeof(f->category))
    {
      for (const char *c = value; *c; ++c)
        if (!isalnum((unsigned char)*c) && *c != '_' && *c != '-')
          return s_error(state, "invalid function category");
      strcpy(f->category, value);
    }
    else if (value && !strcmp(word, "context") && !f->context[0] &&
        (!strcmp(value, "audio") || !strcmp(value, "asset_manager")))
      strcpy(f->context, value);
    else if (value && !strcmp(word, "input") && !*inputs)
    {
      if (!s_list(f, value, true, false))
        return s_error(state, "unknown or duplicate input parameter");
      *inputs = true;
    }
    else if (value && !strcmp(word, "output") && !outputs)
    {
      if (!s_list(f, value, false, false))
        return s_error(state, "unknown or duplicate output parameter");
      outputs = true;
    }
    else if (value && !strcmp(word, "array") && !arrays)
    {
      if (!s_list(f, value, false, true))
        return s_error(state, "invalid array list, expected pointer:count pairs");
      arrays = true;
    }
    else
      return s_error(state, "unsupported or duplicate annotation option");
  }
  return true;
}

static bool s_bind_parameters(LDKMetaState *state, LDKMetaFunction *f,
    bool inputs)
{
  if (f->context[0])
  {
    const char *type = !strcmp(f->context, "audio") ?
        "LDKAudio" : "LDKAssetManager";
    LDKMetaNativeParameter *arg = f->native;
    if (!f->native_count || !arg->pointer || arg->is_const ||
        strcmp(arg->type, type) || f->pure || arg->input || arg->output ||
        arg->count_parameter || arg->is_count)
      return s_error(state, "invalid implicit module parameter");
    arg->is_context = true;
  }
  for (u32 i = 0; i < f->native_count; ++i)
  {
    LDKMetaNativeParameter *p = &f->native[i];
    if (p->is_context)
      continue;
    if (p->is_count)
    {
      if (p->pointer || p->input || p->output ||
          (strcmp(p->type, "int") && strcmp(p->type, "i32") &&
              strcmp(p->type, "u32")))
        return s_error(state, "array count must be a hidden int, i32 or u32");
      continue;
    }
    bool string = p->is_const && p->pointer && !strcmp(p->type, "char");
    const LDKMetaArray *array = ldk_meta_array_find(state, p->type);
    if (p->output && (!p->pointer || p->is_const))
      return s_error(state, "output requires a mutable pointer");
    if (p->pointer && !p->is_const && !p->input && !p->output)
      return s_error(state, "annotate mutable pointers as input or output");
    if (inputs && !p->input && !p->output)
      return s_error(state, "incomplete input list");
    char type[64];
    if (p->count_parameter)
    {
      if (!p->pointer || !p->is_const || string || array ||
          strlen(p->type) >= sizeof(type) - 8u)
        return s_error(state, "array requires a const element pointer");
      snprintf(type, sizeof(type), "const %.55s *", p->type);
    }
    else
      strcpy(type, string ? "const char *" : p->type);
    if (!strcmp(type, "void") || !ldk_meta_function_type(state, type))
      return s_error(state, "unsupported node parameter type");
    if (!p->output || p->input)
    {
      if (f->parameter_count >= LDK_META_FUNCTION_PARAMETER_CAPACITY)
        return s_error(state, "too many node inputs");
      LDKMetaFunctionParameter *pin = &f->parameters[f->parameter_count++];
      strcpy(pin->type, type);
      strcpy(pin->name, p->name);
      p->input = f->parameter_count;
    }
    if (p->output)
    {
      if (f->output_count >= LDK_META_FUNCTION_OUTPUT_CAPACITY)
        return s_error(state, "too many node outputs");
      LDKMetaFunctionParameter *pin = &f->outputs[f->output_count++];
      strcpy(pin->type, type);
      strcpy(pin->name, p->name);
      p->output = f->output_count;
    }
  }
  if (f->pure && !strcmp(f->return_type, "void") && !f->output_count)
    return s_error(state, "missing function output");
  return true;
}

bool ldki_schemc_bind_node(LDKMetaState *state, LDKMetaFunction *f)
{
  bool inputs = false;
  if (!s_options(state, f, &inputs) ||
      !s_bind_parameters(state, f, inputs))
    return false;
  if (!f->category[0])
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
    const char *category = !strcmp(f->context, "audio") ? "Audio" :
        !strcmp(f->context, "asset_manager") ? "Assets" : "Functions";
    if (!f->context[0])
      for (u32 j = 0; j < sizeof(categories) / sizeof(categories[0]); ++j)
        if (!strncmp(f->name, categories[j].prefix, strlen(categories[j].prefix)))
        {
          category = categories[j].category;
          break;
        }
    snprintf(f->category, sizeof(f->category), "%s", category);
  }
  return true;
}

static void s_count_name(const LDKMetaFunction *f, u32 index, char name[32])
{
  if (index + 1u == f->native_count)
    strcpy(name, "count");
  else
    snprintf(name, 32, "count_%u", index);
}

static void s_write_counts(FILE *out, const LDKMetaState *state,
    const LDKMetaFunction *f)
{
  for (u32 n = 0; n < f->native_count; ++n)
  {
    if (!f->native[n].is_count)
      continue;
    char name[32];
    s_count_name(f, n, name);
    bool first = true;
    for (u32 j = 0; j < f->native_count; ++j)
    {
      const LDKMetaNativeParameter *p = &f->native[j];
      if (p->count_parameter != n + 1u)
        continue;
      const char *type = f->parameters[p->input - 1].type;
      const char *member = ldk_meta_function_type(state, type)->member;
      if (first)
      {
        fprintf(out, "  u32 %s = args[%u].%s.count;\n"
            "  if (!%s || %s > LDK_FUNCTION_ARRAY_CAPACITY) return false;\n",
            name, p->input - 1, member, name, name);
        first = false;
      }
      else
        fprintf(out, "  if (args[%u].%s.count != %s) return false;\n",
            p->input - 1, member, name);
    }
  }
}

static void s_write_arguments(FILE *out, const LDKMetaState *state,
    const LDKMetaFunction *f)
{
  for (u32 i = 0; i < f->native_count; ++i)
  {
    const LDKMetaNativeParameter *p = &f->native[i];
    if (i)
      fputs(", ", out);
    if (p->is_context)
      fputs("context", out);
    else if (p->is_count)
    {
      char name[32];
      s_count_name(f, i, name);
      fprintf(out, "(%s)%s", p->type, name);
    }
    else if (ldk_meta_array_find(state, p->type))
      fprintf(out, "%sarray_%u", p->pointer ? "&" : "", i);
    else if (p->output)
      fprintf(out, "&out[%u].%s", p->output,
          ldk_meta_function_type(state, p->type)->member);
    else if (p->pointer && !p->is_const)
      fprintf(out, "&input_%u", i);
    else
    {
      const char *type = f->parameters[p->input - 1].type;
      bool address = p->pointer && !p->count_parameter &&
          strcmp(type, "const char *");
      fprintf(out, "%sargs[%u].%s%s", address ? "&" : "", p->input - 1,
          ldk_meta_function_type(state, type)->member,
          p->count_parameter ? ".values" : "");
    }
  }
}

/* A game-defined array can have a smaller bound or a distinct struct tag.
 * Copy only initialized elements, never cast between unrelated C structs. */
static void s_write_array_result(FILE *out, const LDKMetaState *state,
    const char *type, const char *name, u32 slot)
{
  const char *member = ldk_meta_function_type(state, type)->member;
  const LDKMetaArray *array = ldk_meta_array_find(state, type);
  fprintf(out, "  if (%s.count > %uu) return false;\n"
      "  out[%u].%s.count = %s.count;\n"
      "  memcpy(out[%u].%s.values, %s.values, "
      "%s.count * sizeof(%s.values[0]));\n",
      name, array->capacity, slot, member, name, slot, member, name, name, name);
}

void ldki_schemc_write_invoker(FILE *out, const LDKMetaState *state,
    const LDKMetaFunction *f, u32 index)
{
  const LDKMetaTypeInfo *result = ldk_meta_function_type(state, f->return_type);
  fprintf(out, "static bool ldk_generated_invoke_%u("
      "const LDKFunctionValue *args, LDKFunctionValue *out)\n{\n", index);
  if (!f->parameter_count)
    fprintf(out, "  (void)args;\n");
  if (f->context[0])
  {
    bool audio = !strcmp(f->context, "audio");
    fprintf(out, "  %s *context = ldk_module_get(%s);\n"
        "  if (!context) return false;\n",
        audio ? "LDKAudio" : "LDKAssetManager",
        audio ? "LDK_MODULE_AUDIO" : "LDK_MODULE_ASSET_MANAGER");
  }
  s_write_counts(out, state, f);
  for (u32 i = 0; i < f->native_count; ++i)
  {
    const LDKMetaNativeParameter *p = &f->native[i];
    if (p->is_context || p->is_count || p->count_parameter)
      continue;
    const LDKMetaArray *array = ldk_meta_array_find(state, p->type);
    if (array)
    {
      const char *member = ldk_meta_function_type(state, p->type)->member;
      fprintf(out, "  %s array_%u = {0};\n", p->type, i);
      if (p->input)
        fprintf(out, "  if (args[%u].%s.count > %uu) return false;\n"
            "  array_%u.count = args[%u].%s.count;\n"
            "  memcpy(array_%u.values, args[%u].%s.values, "
            "array_%u.count * sizeof(array_%u.values[0]));\n",
            p->input - 1, member, array->capacity, i, p->input - 1, member,
            i, p->input - 1, member, i, i);
    }
    else if (p->pointer && !p->is_const && p->input)
    {
      const char *member = ldk_meta_function_type(state, p->type)->member;
      if (p->output)
        fprintf(out, "  out[%u].%s = args[%u].%s;\n",
            p->output, member, p->input - 1, member);
      else
        fprintf(out, "  %s input_%u = args[%u].%s;\n",
            p->type, i, p->input - 1, member);
    }
  }
  fprintf(out, "  out->type = %s;\n  ", result->kind);
  bool string_result = !strcmp(f->return_type, "const char *");
  bool array_result = ldk_meta_array_find(state, f->return_type) != NULL;
  if (string_result)
    fprintf(out, "const char *returned = ");
  else if (array_result)
    fprintf(out, "%s returned = ", f->return_type);
  else if (result->member[0])
    fprintf(out, "out->%s = ", result->member);
  fprintf(out, "%s(", f->name);
  s_write_arguments(out, state, f);
  fprintf(out, ");\n");
  if (string_result)
    fprintf(out, "  out->string = returned ? returned : \"\";\n");
  if (array_result)
    s_write_array_result(out, state, f->return_type, "returned", 0u);
  for (u32 i = 0; i < f->native_count; ++i)
  {
    const LDKMetaNativeParameter *p = &f->native[i];
    if (!p->output)
      continue;
    if (ldk_meta_array_find(state, p->type))
    {
      char local[32];
      snprintf(local, sizeof(local), "array_%u", i);
      s_write_array_result(out, state, p->type, local, p->output);
    }
    fprintf(out, "  out[%u].type = %s;\n", p->output,
        ldk_meta_function_type(state, p->type)->kind);
  }
  fprintf(out, "  return true;\n}\n\n");
}
