/* Standalone integration test: use the actual runtime's instance, STDX
 * builders and temporary arena. The only omitted subsystem is resource
 * cleanup for unrelated engine assets, collections and audio. */
#include "ldk_script_runtime.c"
#include <assert.h>

extern const LDKScriptUnit ldk_unit_strings;

void ldki_script_resources_clear(LDKScriptRuntime *runtime)
{
  assert(!runtime->collections && !runtime->random_generators && !runtime->voices);
}

static LDKScriptInstance *create(void)
{
  LDKScriptInstance *instance = calloc(1, sizeof(*instance));
  assert(instance);
  instance->native = ldk_unit_strings.native;
  instance->state = malloc(instance->native->state_size);
  assert(instance->state);
  instance->native->initialize(instance->state);
  return instance;
}

static const char *read_text(LDKScriptInstance *instance, u32 id)
{
  LDKFunctionValue value;
  assert(instance->native->read(instance->state, id, &value));
  assert(value.type == LDK_FIELD_STRING);
  return value.string;
}

static LDKCompiledScriptError run(LDKScriptInstance *instance, u32 index,
    const LDKCompiledScriptHost *host)
{
  const LDKCompiledScriptEntry *entry = &instance->native->entries[index];
  LDKTypedEvent event = {.signature = entry->signature};
  strcpy(event.name, entry->name);
  if (index == 1)
  {
    event.count = 1;
    event.args[0] = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = .016f};
  }
  s_current_instance = instance;
  LDKCompiledScriptError error = entry->run(instance->state, &event, NULL, NULL, host, NULL);
  /* Match dispatch lifetime: no temporary string survives this boundary. */
  x_arena_destroy(instance->runtime.strings);
  instance->runtime.strings = NULL;
  instance->runtime.string_bytes = 0;
  instance->runtime.string_error = false;
  s_current_instance = NULL;
  return error;
}

static const char *fail_store(u32 id, const char *text)
{
  if (id == 70 && !strcmp(text, "changed")) return NULL;
  return s_native_store_string(id, text);
}

int main(void)
{
  LDKCompiledScriptHost host = {
    .copy_string = s_native_copy_string,
    .store_string = s_native_store_string
  };
  LDKScriptInstance *a = create(), *b = create();
  assert(!strcmp(read_text(a, 70), "before"));
  assert(!strcmp(read_text(a, 71), "initial mirror"));
  /* Scene binding uses the instance's persistent builder in s_native_instance
   * before calling the generated bind adapter. */
  char source[] = "bound";
  LDKFunctionValue binding = {.type = LDK_FIELD_STRING,
    .string = s_instance_store_string(a, 70, source)};
  assert(binding.string);
  assert(ldk_unit_strings.bind(a->state, 70, &binding));
  memset(source, '!', sizeof(source)-1);
  assert(!strcmp(read_text(a, 70), "bound"));
  assert(!strcmp(read_text(b, 70), "before"));
  assert(run(a, 0, NULL).message);
  assert(!run(a, 0, &host).message);
  assert(!strcmp(read_text(a, 70), "changed"));
  assert(!strcmp(read_text(a, 71), "bound!"));
  assert(!run(b, 0, &host).message);
  assert(!strcmp(read_text(b, 71), "before!"));

  for (u32 j = 0; j < 256; ++j)
    assert(!run(a, 1, &host).message);
  assert(strlen(read_text(a, 70)) == 7 + 256);
  assert(!strcmp(read_text(a, 71), "bound!"));
  assert(!strcmp(read_text(b, 70), "changed"));
  u32 builders = 0;
  for (LDKScriptNativeString *slot = a->native_strings; slot; slot = slot->next)
  {
    assert(slot->slot.text);
    ++builders;
  }
  assert(builders == 2);

  /* Direct builder aliasing, including pointer into the same allocation. */
  s_current_instance = b;
  const char *original = s_native_store_string(99, "abcdef");
  assert(original && !strcmp(s_native_store_string(99, original), "abcdef"));
  assert(!strcmp(s_native_store_string(99, original + 2), "cdef"));
  assert(!strcmp(s_native_store_string(99, ""), ""));
  s_current_instance = NULL;

  LDKScriptInstance *failed = create();
  host.store_string = fail_store;
  LDKCompiledScriptError error = run(failed, 0, &host);
  assert(error.message && error.node_id == 11);
  assert(!strcmp(read_text(failed, 70), "before!"));
  assert(!strcmp(read_text(failed, 71), "initial mirror"));
  host.store_string = s_native_store_string;
  /* Exhaust the temporary string limit without allocating gigabytes. The
   * failing snapshot must stop the entry and leave the old value intact. */
  failed->runtime.string_bytes = LDKI_SCRIPT_STRING_LIMIT;
  error = run(failed, 1, &host);
  assert(error.message && error.node_id == 22);
  assert(!strcmp(read_text(failed, 70), "before!"));
  assert(!run(failed, 0, &host).message);
  assert(!strcmp(read_text(failed, 71), "before!!"));
  ldk_script_instance_destroy(failed);
  ldk_script_instance_destroy(a);
  assert(!strcmp(read_text(b, 71), "before!"));
  ldk_script_instance_destroy(b);
  puts("Persistent native strings: initial/bound values, aliasing, growth, isolation, failure propagation and destruction OK");
}
