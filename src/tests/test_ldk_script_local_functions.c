#include "ldk_script_compiled.h"
#include <stdio.h>
#include <stdlib.h>

extern const LDKCompiledScript ldk_compiled_local;

static void s_print(float value, void *user)
{
  *(float *)user = value;
}

int main(void)
{
  const LDKCompiledScript *script = &ldk_compiled_local;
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
  puts("Local functions OK");
  return 0;
}
