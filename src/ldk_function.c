#include <ldk_function.h>
#include "ldk_engine_internal.h"
#include <string.h>

/* Engine-owned receive-only schemas are not C emitters. Keep their stable names
 * and signature hashes in the same catalog as generated declarations. */
static const LDKFunctionMeta s_lifecycle_events[] = {
    {.name = LDK_EVENT_SCENE_START_NAME, .signature = 3785029463u,
        .return_type = LDK_FIELD_VOID, .category = "Events", .event = true},
    {.name = LDK_EVENT_SCENE_UPDATE_NAME, .signature = 249121864u,
        .return_type = LDK_FIELD_VOID, .category = "Events", .event = true,
        .parameter_count = 1u, .parameters = {{"delta_time", LDK_FIELD_FLOAT}}},
    {.name = LDK_EVENT_SCENE_STOP_NAME, .signature = 2147316065u,
        .return_type = LDK_FIELD_VOID, .category = "Events", .event = true},
    {.name = LDK_EVENT_SCENE_UI_NAME, .signature = 2766608113u,
        .return_type = LDK_FIELD_VOID, .category = "Events", .event = true,
        .parameter_count = 1u, .parameters = {{"delta_time", LDK_FIELD_FLOAT}}},
    {.name = LDK_EVENT_TIMER_ELAPSED_NAME, .signature = 2131040957u,
        .return_type = LDK_FIELD_VOID, .category = "Timers", .event = true,
        .parameter_count = 2u, .parameters = {{"timer", LDK_FIELD_U64}, {"tag", LDK_FIELD_STRING}}},
};

static u32 s_lifecycle_count(void)
{
  return (u32)(sizeof(s_lifecycle_events) / sizeof(s_lifecycle_events[0]));
}

const LDKFunctionMeta *ldki_event_lifecycle_metadata_find(const char *name)
{
  if (!name) return NULL;
  for (u32 i = 0; i < s_lifecycle_count(); ++i)
    if (!strcmp(name, s_lifecycle_events[i].name)) return &s_lifecycle_events[i];
  return NULL;
}

bool ldk_event_metadata_can_emit(const LDKFunctionMeta *meta)
{
  return meta && meta->event && meta->return_type == LDK_FIELD_BOOL;
}

u32 ldk_function_metadata_count(void)
{
  const LDKGame *game = ldki_engine_game_metadata_get();
  return s_lifecycle_count() + ldk_engine_function_metadata_count() +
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
  return index < s_lifecycle_count() ? &s_lifecycle_events[index] : NULL;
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
         !memchr(args[i].string, 0, sizeof(args[i].string)))) return false;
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
