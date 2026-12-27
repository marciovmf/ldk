#ifndef LDK_SCRIPT_TEST_COMPILE_H
#define LDK_SCRIPT_TEST_COMPILE_H

#include "ldk_script_bundle.h"
#include "ldk_script_fingerprint.h"
#include "ldk_script_test_config.h"
#include <ldk_os.h>
#include <stdx/stdx_string.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <stdx/stdx_thread.h>
#endif

static bool s_test_process_expect(const char *executable, const char *args,
    const char *diagnostic)
{
  LDKOSProcessDesc desc = {.executable = executable,
      .arguments = args,
      .working_directory = LDK_TEST_DIR};
  LDKOSProcessResult result = {0};
  LDKOSProcess *process = ldk_os_process_start(&desc, &result);
  char chunk[4096];
  char *output = NULL;
  size_t size = 0;
  bool captured = true, polled = false;
  if (process)
  {
    for (;;)
    {
      size_t count;
      /* Drain the pipe while the child runs, and once more after exit. */
      while ((count = ldk_os_process_output_read(process, chunk, sizeof(chunk))) != 0)
      {
        if (captured)
        {
          char *next = count <= (size_t)-1 - size ? realloc(output, size + count) : NULL;
          if (next)
          {
            output = next;
            memcpy(output + size, chunk, count);
            size += count;
          }
          else
            captured = false;
        }
      }
      if (result.completed) break;
      polled = ldk_os_process_poll(process, &result);
      if (!polled) break;
      if (!result.completed)
      {
#if defined(_WIN32)
        Sleep(1);
#else
        x_thread_sleep_ms(1);
#endif
      }
    }
    /* Detect any pipe error encountered during the final drain. */
    if (polled) polled = ldk_os_process_poll(process, &result);
    ldk_os_process_destroy(process);
  }
  bool ok = polled && captured && result.started &&
      result.completed && result.exit_code == (diagnostic ? 1u : 0u);
  if (ok && diagnostic)
  {
    size_t length = strlen(diagnostic);
    ok = false;
    for (size_t i = 0; length <= size && i <= size - length; ++i)
      if (!memcmp(output + i, diagnostic, length)) { ok = true; break; }
  }
  if (!ok)
  {
    fprintf(stderr, "\nScript fixture process failed: %s %s\n"
        "Exit code: %u, OS error: %u\n", executable, args,
        result.exit_code, result.os_error);
    if (size) fwrite(output, 1, size, stderr);
    if (!captured) fprintf(stderr, "\nProcess output capture ran out of memory.\n");
    fputc('\n', stderr);
    fflush(stderr);
  }
  free(output);
  return ok;
}

static bool s_test_process(const char *executable, const char *args)
{
  return s_test_process_expect(executable, args, NULL);
}

typedef struct ScriptTestBytes
{
  unsigned char *data;
  size_t size;
} ScriptTestBytes;

typedef struct ScriptTestFixture
{
  struct ScriptTestFixture *next;
  ScriptTestBytes script;
  char name[32];
  const LDKScriptUnit *unit;
} ScriptTestFixture;

typedef struct ScriptTestInstance
{
  struct ScriptTestInstance *next;
  LDKScriptInstance *instance;
} ScriptTestInstance;

static ScriptTestFixture *s_test_fixtures;
static ScriptTestInstance *s_test_instances;
static LDKLibrary *s_test_library;
static u32 s_test_fixture_count;
static bool s_test_collecting, s_test_collection_failed;

static bool s_test_read(const char *path, ScriptTestBytes *bytes)
{
  FILE *file = fopen(path, "rb");
  if (!file) return false;
  bool ok = false;
  if (!fseek(file, 0, SEEK_END))
  {
    long size = ftell(file);
    if (size >= 0 && !fseek(file, 0, SEEK_SET))
    {
      bytes->size = (size_t)size;
      bytes->data = malloc(bytes->size + 1u);
      ok = bytes->data && fread(bytes->data, 1, bytes->size, file) == bytes->size;
      if (ok) bytes->data[bytes->size] = 0;
    }
  }
  fclose(file);
  if (!ok)
  {
    free(bytes->data);
    *bytes = (ScriptTestBytes){0};
  }
  return ok;
}

static bool s_test_bytes_equal(const ScriptTestBytes *a, const ScriptTestBytes *b)
{
  return a->data && b->data && a->size == b->size &&
      !memcmp(a->data, b->data, a->size);
}

static bool s_test_write(const char *path, const ScriptTestBytes *bytes)
{
  FILE *file = fopen(path, "wb");
  if (!file) return false;
  bool ok = fwrite(bytes->data, 1, bytes->size, file) == bytes->size;
  if (fclose(file)) ok = false;
  if (!ok) remove(path);
  return ok;
}

/* Preserve both generated inputs when their contents have not changed. */
static bool s_test_update(const char *path, const ScriptTestBytes *bytes)
{
  ScriptTestBytes previous = {0};
  s_test_read(path, &previous);
  bool ok = s_test_bytes_equal(bytes, &previous) || s_test_write(path, bytes);
  free(previous.data);
  return ok;
}

/* Compare the canonical serialized graph, not its pointer or test name.
 * This also handles tests which mutate their graph between invocations. */
static bool s_test_graph_bytes(const LDKScript *graph, LDKScriptResult *result,
    ScriptTestBytes *bytes)
{
  const char *path = LDK_TEST_DIR "/current.script";
  if (!ldk_script_save_file(path, graph, result)) return false;
  bool ok = s_test_read(path, bytes);
  remove(path);
  if (!ok)
    snprintf(result->error, sizeof(result->error), "Cannot read test graph.");
  return ok;
}

static ScriptTestFixture *s_test_fixture_find(const ScriptTestBytes *script)
{
  for (ScriptTestFixture *fixture = s_test_fixtures; fixture; fixture = fixture->next)
    if (s_test_bytes_equal(&fixture->script, script)) return fixture;
  return NULL;
}

static bool s_test_fixture_collect(const LDKScript *graph)
{
  LDKScriptResult result = {0};
  ScriptTestBytes script = {0};
  if (!s_test_graph_bytes(graph, &result, &script))
  {
    fprintf(stderr, "Cannot collect script fixture: %s\n", result.error);
    return false;
  }
  if (s_test_fixture_find(&script))
  {
    free(script.data);
    return true;
  }
  ScriptTestFixture *fixture = calloc(1, sizeof(*fixture));
  if (!fixture)
  {
    free(script.data);
    return false;
  }
  snprintf(fixture->name, sizeof(fixture->name), "fixture_%08u", s_test_fixture_count);
  char path[2048];
  snprintf(path, sizeof(path), LDK_TEST_DIR "/%s.script", fixture->name);
  if (!s_test_update(path, &script))
  {
    free(script.data);
    free(fixture);
    return false;
  }
  fixture->script = script;
  fixture->next = s_test_fixtures;
  s_test_fixtures = fixture;
  ++s_test_fixture_count;
  return true;
}

/* Place this guard around native execution and its assertions. During
 * preparation the same graph setup registers the fixture instead.
 * Validation-only tests do not need a fixture. */
static bool s_test_fixture_run(const LDKScript *graph)
{
  if (!s_test_collecting) return true;
  if (!s_test_fixture_collect(graph)) s_test_collection_failed = true;
  return false;
}

static bool s_test_bundle_build(void)
{
  /* The manifest is a CMake configure dependency. Do not touch it (or the
   * generated scripts) when unchanged, so incremental builds stay cheap. */
  const char *path = LDK_TEST_DIR "/fixtures.txt";
  size_t capacity = (size_t)s_test_fixture_count * 32u + 1u;
  char *manifest = malloc(capacity);
  if (!manifest) return false;
  size_t size = 0;
  for (u32 i = 0; i < s_test_fixture_count; ++i)
    size += (size_t)snprintf(manifest + size, capacity - size, "fixture_%08u\n", i);
  ScriptTestBytes bytes = {(unsigned char *)manifest, size};
  bool ok = s_test_fixture_count && s_test_update(path, &bytes);
  free(manifest);
  if (!ok) return false;

  printf("Building scripting test bundle: %u unique fixtures (one library)\n",
      s_test_fixture_count);
  fflush(stdout);
  const char *build = LDK_TEST_CONFIGURATION[0]
                          ? "--build . --config \"" LDK_TEST_CONFIGURATION
                            "\" --target fixture"
                          : "--build . --target fixture";
  if (!s_test_process(LDK_TEST_CMAKE, build)) return false;
  s_test_library = ldk_os_library_load(
      LDK_TEST_DIR "/out/" LDK_TEST_CONFIGURATION "/" LDK_TEST_MODULE);
  if (!s_test_library) goto failed;
  LDKScriptBundleGet get = (LDKScriptBundleGet)ldk_os_library_fuction_ptr_get(
      s_test_library, LDKI_SCRIPT_BUNDLE_SYMBOL);
  const LDKScriptBundle *bundle = get ? get() : NULL;
  if (!bundle || bundle->abi != LDKI_SCRIPT_BUNDLE_ABI ||
      bundle->value_size != sizeof(LDKFunctionValue) ||
      bundle->event_size != sizeof(LDKTypedEvent) || !bundle->units)
    goto failed;
  u32 count = 0;
  for (const LDKScriptUnit *const *unit = bundle->units; *unit; ++unit)
  {
    ScriptTestFixture *fixture;
    for (fixture = s_test_fixtures; fixture; fixture = fixture->next)
    {
      char asset[64];
      snprintf(asset, sizeof(asset), "%s.script", fixture->name);
      if (!strcmp((*unit)->path, asset)) break;
    }
    if (!fixture || fixture->unit || !(*unit)->native ||
        !ldki_script_unit_source_matches(*unit, (const char *)fixture->script.data,
            fixture->script.size))
      goto failed;
    fixture->unit = *unit;
    ++count;
  }
  if (count != s_test_fixture_count) goto failed;
  return true;
failed:
  fprintf(stderr, "Cannot load scripting test bundle or its fixture index.\n");
  return false;
}

static LDKScriptInstance *s_test_instance_create(
    const LDKScript *graph, LDKScriptResult *result)
{
  ScriptTestBytes script = {0};
  /* Validate against the live catalog even for already compiled graphs. */
  if (!s_test_graph_bytes(graph, result, &script)) return NULL;
  ScriptTestFixture *fixture = s_test_fixture_find(&script);
  free(script.data);
  if (!fixture || !fixture->unit)
  {
    snprintf(result->error, sizeof(result->error),
        "Test graph is not in the compiled fixture bundle.");
    fprintf(stderr, "%s\n", result->error);
    return NULL;
  }
  ScriptTestInstance *entry = calloc(1, sizeof(*entry));
  if (!entry) return NULL;
  entry->instance = ldk_script_instance_create(fixture->unit->native, result);
  if (!entry->instance)
  {
    free(entry);
    return NULL;
  }
  entry->next = s_test_instances;
  s_test_instances = entry;
  return entry->instance;
}

static void s_test_instance_destroy(LDKScriptInstance *instance)
{
  if (!instance) return;
  ScriptTestInstance **link = &s_test_instances;
  while (*link && (*link)->instance != instance)
    link = &(*link)->next;
  if (!*link) return;
  ScriptTestInstance *entry = *link;
  *link = entry->next;
  ldk_script_instance_destroy(instance);
  free(entry);
}

static bool s_test_scene_start(const LDKScript *graph, LDKScriptResult *result)
{
  LDKScriptInstance *instance = s_test_instance_create(graph, result);
  if (!instance) return false;
  bool ok = ldk_script_instance_start(instance, result);
  s_test_instance_destroy(instance);
  return ok;
}

static void s_test_modules_clear(void)
{
  while (s_test_instances)
    s_test_instance_destroy(s_test_instances->instance);
  if (s_test_library)
  {
    ldk_os_library_unload(s_test_library);
    s_test_library = NULL;
  }
  while (s_test_fixtures)
  {
    ScriptTestFixture *fixture = s_test_fixtures;
    s_test_fixtures = fixture->next;
    free(fixture->script.data);
    free(fixture);
  }
  s_test_fixture_count = 0;
}

#endif
