#include "ldk_script_catalog.h"

/* This target only needs pin descriptions. No invokers, native offsets or
 * addresses from the game module are needed to resolve a saved script. */
typedef struct LDKScriptDeclaration
{
  LDKFunctionMeta meta;
  const LDKMetaFunction *native;
} LDKScriptDeclaration;

static LDKMetaState s_engine, s_game;
static LDKScriptDeclaration *s_nodes;
static u32 s_count;
static LDKScriptPropertyCatalog s_properties;

void ldki_script_catalog_close(void)
{
  ldki_script_property_clear(&s_properties);
  free(s_nodes);
  s_nodes = NULL;
  s_count = 0;
  ldk_meta_catalog_clear(&s_game);
  ldk_meta_catalog_clear(&s_engine);
}

static bool s_functions(const LDKMetaState *state)
{
  for (u32 i = 0; i < state->function_count; ++i)
  {
    const LDKMetaFunction *fn = &state->functions[i];
    LDKScriptDeclaration *node = &s_nodes[s_count++];
    LDKFunctionMeta *meta = &node->meta;
    const LDKMetaTypeInfo *result = ldk_meta_function_type(state, fn->return_type);
    if (!result || fn->parameter_count > LDK_FUNCTION_PARAMETER_CAPACITY ||
        fn->output_count >= LDK_FUNCTION_OUTPUT_CAPACITY)
      return false;
    node->native = fn;
    meta->name = fn->name;
    meta->category = fn->category;
    meta->signature = fn->signature;
    meta->event = fn->event;
    meta->pure = fn->pure;
    meta->return_type = result->type;
    meta->parameter_count = fn->parameter_count;
    meta->output_count = fn->output_count;
    for (u32 p = 0; p < fn->parameter_count + fn->output_count; ++p)
    {
      bool input = p < fn->parameter_count;
      u32 index = input ? p : p - fn->parameter_count;
      const LDKMetaFunctionParameter *source = input ?
          &fn->parameters[index] : &fn->outputs[index];
      const LDKMetaTypeInfo *type = ldk_meta_function_type(state, source->type);
      if (!type) return false;
      LDKFunctionParameter *pin = input ?
          &meta->parameters[index] : &meta->outputs[index];
      *pin = (LDKFunctionParameter){source->name, type->type};
    }
  }
  return true;
}

static bool s_fields(LDKMetaState *state, const char *name,
    u32 first, u32 count, u32 component, u64 system)
{
  for (u32 i = 0; i < count; ++i)
  {
    const LDKMetaField *field = &state->fields[first + i];
    if (field->element_type[0]) continue;
    const LDKMetaEnum *enumeration = ldk_meta_enum_find(state, field->type_name);
    LDKFieldType kind;
    if (!strcmp(field->field_kind, "LDK_FIELD_ENUM"))
    {
      if (!enumeration) return false;
      kind = LDK_FIELD_ENUM;
    }
    else
    {
      const LDKMetaTypeInfo *type = ldk_meta_type_find(field->type_name);
      if (!type || !type->widget || type->type == LDK_FIELD_RESOURCE_MESH)
        continue;
      kind = (LDKFieldType)type->type;
    }
    bool writable = !(field->flags & (LDK_META_FLAG_READONLY | LDK_META_FLAG_RUNTIME));
    for (u32 j = 0; writable && j < count; ++j)
      if (!strcmp(state->fields[first + j].array_limit, field->field_name))
        writable = false;
    if (!ldki_script_property_add(&s_properties, name, component, system,
            field->field_name, kind, enumeration ? enumeration->name : NULL,
            writable, NULL))
      return false;
  }
  return true;
}

static bool s_properties_read(LDKMetaState *state, const LDKMetaState *overrides)
{
  for (u32 i = 0; i < state->component_count; ++i)
  {
    const LDKMetaComponent *c = &state->components[i];
    bool skip = false;
    for (u32 j = 0; overrides && j < overrides->component_count; ++j)
      if (overrides->components[j].type_id == c->type_id) skip = true;
    if (!skip && !s_fields(state, c->type_name, c->first_field,
            c->field_count, c->type_id, 0))
      return false;
  }
  for (u32 i = 0; i < state->system_count; ++i)
  {
    const LDKMetaSystem *system = &state->systems[i];
    bool skip = !system->stateful;
    for (u32 j = 0; overrides && j < overrides->system_count; ++j)
      if (overrides->systems[j].id == system->id) skip = true;
    if (!skip && !s_fields(state, system->name, system->first_field,
            system->field_count, 0, system->id))
      return false;
  }
  return true;
}

bool ldki_script_catalog_open(const char **engine, u32 engine_count,
    const char **game, u32 game_count)
{
  if (s_properties.items) return false;
  if (!ldk_meta_catalog_read(&s_engine, engine, engine_count, NULL) ||
      !ldk_meta_catalog_validate(&s_engine, engine, engine_count) ||
      !ldk_meta_catalog_read(&s_game, game, game_count, &s_engine) ||
      !ldk_meta_catalog_validate(&s_game, game, game_count) ||
      s_game.function_count > UINT32_MAX - s_engine.function_count)
    goto fail;
  u32 count = s_engine.function_count + s_game.function_count;
  if (count)
  {
    s_nodes = calloc(count, sizeof(*s_nodes));
    if (!s_nodes) goto fail;
  }
  /* Native functions are engine-first. Property overrides are game-first. */
  if (s_functions(&s_engine) && s_functions(&s_game) &&
      s_properties_read(&s_game, NULL) && s_properties_read(&s_engine, &s_game) &&
      ldki_script_property_finish(&s_properties))
    return true;
fail:
  ldki_script_catalog_close();
  return false;
}

u32 ldki_script_catalog_count(void)
{
  return s_count + ldki_script_lifecycle_count() + s_properties.count;
}

const LDKFunctionMeta *ldki_script_catalog_get(u32 index)
{
  if (index < s_count) return &s_nodes[index].meta;
  index -= s_count;
  if (index < ldki_script_lifecycle_count()) return ldki_script_lifecycle_get(index);
  index -= ldki_script_lifecycle_count();
  return index < s_properties.count ? &s_properties.items[index].meta : NULL;
}

const LDKFunctionMeta *ldki_script_lookup(const char *name)
{
  if (!name) return NULL;
  const LDKFunctionMeta *event = ldki_event_lifecycle_metadata_find(name);
  if (event) return event;
  for (u32 i = 0; i < s_count; ++i)
    if (!strcmp(s_nodes[i].meta.name, name)) return &s_nodes[i].meta;
  for (u32 i = 0; i < s_properties.count; ++i)
    if (!strcmp(s_properties.items[i].name, name)) return &s_properties.items[i].meta;
  return NULL;
}

const LDKMetaFunction *ldki_script_catalog_native(const LDKFunctionMeta *meta)
{
  for (u32 i = 0; i < s_count; ++i)
    if (&s_nodes[i].meta == meta) return s_nodes[i].native;
  return NULL;
}

bool ldki_script_catalog_native_is_game(const LDKMetaFunction *function)
{
  for (u32 i = 0; i < s_game.function_count; ++i)
    if (&s_game.functions[i] == function) return true;
  return false;
}

const LDKScriptPropertyCallable *ldki_script_catalog_property(
    const LDKFunctionMeta *meta)
{
  for (u32 i = 0; i < s_properties.count; ++i)
    if (&s_properties.items[i].meta == meta) return &s_properties.items[i];
  return NULL;
}

const LDKMetaState *ldki_script_catalog_native_state(const LDKMetaFunction *function)
{
  return ldki_script_catalog_native_is_game(function) ? &s_game : &s_engine;
}
