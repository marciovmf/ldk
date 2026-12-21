#include <ldk_function.h>
#include "ldk_script_schema.h"
#include "ldk_engine_internal.h"
#include <string.h>

u32 ldk_function_metadata_count(void)
{
  const LDKGame *game = ldki_engine_game_metadata_get();
  return ldki_script_lifecycle_count() + ldk_engine_function_metadata_count() +
      (game && game->function_metadata_count ? game->function_metadata_count() : 0u);
}

const LDKFunctionMeta *ldk_function_metadata_get(u32 index)
{
  u32 count = ldk_engine_function_metadata_count();
  if (index < count) return ldk_engine_function_metadata_get(index);
  const LDKGame *game = ldki_engine_game_metadata_get();
  index -= count;
  count = game && game->function_metadata_count ? game->function_metadata_count() : 0u;
  if (index < count) return game->function_metadata_get ? game->function_metadata_get(index) : NULL;
  index -= count;
  return ldki_script_lifecycle_get(index);
}

const LDKFunctionMeta *ldk_function_metadata_find(const char *name)
{
  if (!name) return NULL;
  const LDKFunctionMeta *lifecycle = ldki_event_lifecycle_metadata_find(name);
  if (lifecycle) return lifecycle;
  u32 count = ldk_function_metadata_count();
  for (u32 i = 0; i < count; ++i)
  {
    const LDKFunctionMeta *meta = ldk_function_metadata_get(i);
    if (meta && strcmp(meta->name, name) == 0) return meta;
  }
  return NULL;
}

bool ldk_function_invoke(const LDKFunctionMeta *meta,
    const LDKFunctionValue *args, u32 count, LDKFunctionValue *out)
{
  if (!meta || meta->output_count) return false;
  return ldk_function_invoke_outputs(meta, args, count, out, 1u);
}

bool ldk_function_invoke_outputs(const LDKFunctionMeta *meta,
    const LDKFunctionValue *args, u32 count, LDKFunctionValue *out, u32 capacity)
{
  if (!meta || !meta->invoke || !out || count != meta->parameter_count ||
      meta->output_count >= LDK_FUNCTION_OUTPUT_CAPACITY || capacity <= meta->output_count ||
      count > LDK_FUNCTION_PARAMETER_CAPACITY || (count && !args)) return false;
  for (u32 i = 0; i < count; ++i)
    if (args[i].type != meta->parameters[i].type ||
        (args[i].type == LDK_FIELD_STRING &&
         !args[i].string)) return false;
  LDKFunctionValue values[LDK_FUNCTION_OUTPUT_CAPACITY] = {0};
  for (u32 i = 0; i < LDK_FUNCTION_OUTPUT_CAPACITY; ++i) values[i].type = LDK_FIELD_VOID;
  if (!meta->invoke(args, values) || values[0].type != meta->return_type) return false;
  for (u32 i = 0; i < meta->output_count; ++i)
    if (values[i + 1u].type != meta->outputs[i].type) return false;
  memcpy(out, values, (meta->output_count + 1u) * sizeof(*out));
  return true;
}

u32 ldk_event_metadata_count(void)
{
  u32 count = 0;
  for (u32 i = 0, n = ldk_function_metadata_count(); i < n; ++i)
  {
    const LDKFunctionMeta *meta = ldk_function_metadata_get(i);
    if (meta && meta->event) ++count;
  }
  return count;
}

const LDKFunctionMeta *ldk_event_metadata_get(u32 index)
{
  for (u32 i = 0, n = ldk_function_metadata_count(); i < n; ++i)
  {
    const LDKFunctionMeta *meta = ldk_function_metadata_get(i);
    if (meta && meta->event && index-- == 0u) return meta;
  }
  return NULL;
}

const LDKFunctionMeta *ldk_event_metadata_find(const char *name)
{
  const LDKFunctionMeta *meta = ldk_function_metadata_find(name);
  return meta && meta->event ? meta : NULL;
}
