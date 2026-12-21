#include "ldk_script_compiled.h"
#include "library.h"
#include "facade.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const LDKCompiledScript ldk_compiled_caller;

static void s_print(float value, void *user)
{
  *(float *)user = value;
}

static u32 s_event_count;

static bool s_emit(
    const char *name, u32 signature, const LDKFunctionValue *args, u32 count)
{
  if (!strcmp(name, "ldk_animation_event_integer") && signature == 2093035u &&
      count == 3 && args[0].type == LDK_FIELD_ENTITY &&
      args[0].entity.index == 17u && args[0].entity.version == 3u &&
      args[1].type == LDK_FIELD_FLOAT && args[1].f32 == 2.5f &&
      args[2].type == LDK_FIELD_I32 && args[2].int32 == 7)
    ++s_event_count;
  return true;
}

int main(void)
{
  /* Call the exported declarations directly without instantiating either
   * library. The caller also calls both units from its graph. */
  LDKCompiledScriptCall call = {.node_id = 42};
  LDKFunctionValue args = {.type = LDK_FIELD_FLOAT, .f32 = 6.0f};
  LDKFunctionValue out = {0};
  if (ldk_public_library_101(&call, &args, &out).message ||
      out.type != LDK_FIELD_FLOAT || out.f32 != 12.0f ||
      ldk_public_facade_100(&call, &args, &out).message ||
      out.type != LDK_FIELD_FLOAT || out.f32 != 12.0f)
    return 1;
  u32 steps = 100000u;
  call.steps = &steps;
  if (!ldk_public_facade_100(&call, &args, &out).message)
    return 1;
  call.steps = NULL;
  const LDKCompiledScriptHost host = {.emit = s_emit};
  call.host = &host;
  LDKFunctionValue entity = {
      .type = LDK_FIELD_ENTITY, .entity = {.index = 17u, .version = 3u}};
  if (ldk_public_facade_103(&call, &entity, NULL).message || s_event_count != 1)
    return 1;

  const LDKCompiledScript *script = &ldk_compiled_caller;
  void *state = calloc(1, script->state_size);
  if (!state || script->entry_count != 1)
  {
    free(state);
    return 1;
  }
  script->initialize(state);
  LDKTypedEvent event = {
      .name = LDK_EVENT_SCENE_START_NAME, .signature = 3785029463u};
  for (u32 i = 0; i < 2; ++i)
  {
    float value = 0.0f;
    LDKCompiledScriptError error =
        script->entries[0].run(state, &event, s_print, &value, NULL, NULL);
    if (error.message || value != 14.0f)
    {
      fprintf(stderr, "Local function: %s (%f)\n",
          error.message ? error.message : "incorrect result", (double)value);
      free(state);
      return 1;
    }
  }
  free(state);
  puts("Imported functions OK");
  return 0;
}
