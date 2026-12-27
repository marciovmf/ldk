#include "ldk_script_compiled.h"
#include "ldk_script_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const LDKCompiledScript ldk_compiled_fixture;
  /* This test uses one literal assignment; ownership/aliasing is exercised
   * separately against the real instance runtime in test_persistent_strings. */
  const char *ldk_script_native_store_string(u32 id, const char *text)
  {
    static char buffer[128];
    (void)id;
    snprintf(buffer,sizeof buffer,"%s",text);
    return buffer;
  }
  const char *ldk_script_native_copy_string(const char *text) { return text; }
  

#define CHECK(test)                                                            \
  do                                                                           \
  {                                                                            \
    if (!(test))                                                               \
    {                                                                          \
      fprintf(stderr, "Line %d: %s\n", __LINE__, #test);                       \
      return false;                                                            \
    }                                                                          \
  } while (0)

typedef struct Observation
{
  u32 count;
  float value;
} Observation;

static void s_print(float value, void *user)
{
  Observation *observation = user;
  ++observation->count;
  observation->value = value;
}

static bool s_test(const LDKCompiledScript *script, void *a, void *b)
{
  CHECK(a && b && script->entry_count == 3);
  script->initialize(a);
  script->initialize(b);
  LDKFunctionValue value;
  CHECK(script->read(a, 70, &value) && value.type == LDK_FIELD_FLOAT &&
        value.f32 == 1.0f);
  CHECK(script->read(a, 71, &value) && value.type == LDK_FIELD_STRING &&
        !strcmp(value.string, "before"));
  CHECK(!script->read(a, 99, &value));

  const LDKCompiledScriptEntry *entries = script->entries;
  LDKTypedEvent event = {
      .name = LDK_EVENT_SCENE_START_NAME, .signature = 3785029463u};
  Observation observed = {0};
  u32 steps = LDKI_SCRIPT_EXECUTION_BUDGET;
  LDKCompiledScriptError exhausted =
      entries[0].run(a, &event, s_print, &observed, &steps);
  CHECK(exhausted.message &&
        !strcmp(exhausted.message, "execution budget exceeded"));
  CHECK(observed.count == 0 && steps == LDKI_SCRIPT_EXECUTION_BUDGET);
  steps = 0;
  CHECK(!entries[0].run(a, &event, s_print, &observed, &steps).message);
  CHECK(steps > 0);
  CHECK(observed.count == 1 && observed.value == 7.0f);
  CHECK(script->read(a, 71, &value) && !strcmp(value.string, "A\"B\\C?9"));

  event = (LDKTypedEvent){.name = LDK_EVENT_SCENE_UPDATE_NAME,
      .signature = 249121864u,
      .count = 1,
      .args = {{.type = LDK_FIELD_FLOAT, .f32 = 0.5f}}};
  CHECK(!entries[1].run(a, &event, s_print, &observed, NULL).message);
  CHECK(observed.count == 2 && observed.value == 11.0f);
  event.args[0].f32 = 0.25f;
  CHECK(!entries[1].run(a, &event, s_print, &observed, NULL).message);
  CHECK(observed.count == 3 && observed.value == 19.0f);

  event.args[0].f32 = 0.0f;
  LDKCompiledScriptError error =
      entries[1].run(a, &event, s_print, &observed, NULL);
  CHECK(error.node_id == 10 && error.message &&
        !strcmp(error.message, "division by zero"));
  ++event.signature;
  CHECK(entries[1].run(a, &event, s_print, &observed, NULL).message);
  CHECK(observed.count == 3);
  CHECK(script->read(a, 70, &value) && value.f32 == 19.0f);
  CHECK(script->read(b, 70, &value) && value.f32 == 1.0f);
  CHECK(script->read(b, 71, &value) && !strcmp(value.string, "before"));

  event = (LDKTypedEvent){
      .name = LDK_EVENT_SCENE_STOP_NAME, .signature = 2147316065u};
  CHECK(!entries[2].run(a, &event, s_print, &observed, NULL).message);
  CHECK(observed.count == 4 && observed.value == -19.0f);
  return true;
}

int main(void)
{
  const LDKCompiledScript *script = &ldk_compiled_fixture;
  void *a = malloc(script->state_size);
  void *b = malloc(script->state_size);
  bool ok = s_test(script, a, b);
  free(a);
  free(b);
  return ok ? 0 : 1;
}
