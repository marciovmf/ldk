#ifndef LDK_SCRIPT_TEST_COMPILE_H
#define LDK_SCRIPT_TEST_COMPILE_H

#include "ldk_script_bundle.h"
#include "ldk_script_test_config.h"
#include <ldk_os.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <stdx/stdx_thread.h>
#endif

typedef struct ScriptTestModule
{
  struct ScriptTestModule *next;
  LDKLibrary *library;
  LDKScriptInstance *instance;
  char path[2048];
} ScriptTestModule;

static ScriptTestModule *s_test_modules;
static u32 s_test_module_id;

static bool s_test_process(const char *executable, const char *args)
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
      result.completed && !result.exit_code;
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

/* Cache only within this test run: the compiler, headers, toolchain and
 * offline catalog are fixed for the duration of the suite. Never trust a
 * DLL left by a previous run without letting the build system check it. */
typedef struct ScriptTestBytes
{
  unsigned char *data;
  size_t size;
} ScriptTestBytes;

typedef struct ScriptTestFixture
{
  struct ScriptTestFixture *next;
  ScriptTestBytes script, source, header, binary;
} ScriptTestFixture;

static ScriptTestFixture *s_test_fixtures;
static u32 s_test_build_count, s_test_emission_count, s_test_cache_hits;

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
      bytes->data = malloc(bytes->size ? bytes->size : 1u);
      ok = bytes->data && fread(bytes->data, 1, bytes->size, file) == bytes->size;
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

static ScriptTestFixture *s_test_fixture_build(
    const LDKScript *graph, LDKScriptResult *result)
{
  const char *script_path = LDK_TEST_DIR "/fixture.script";
  const char *source_path = LDK_TEST_DIR "/fixture.c";
  const char *header_path = LDK_TEST_DIR "/fixture.h";
  /* Keep the same basename as the actual C input so its include is stable. */
  const char *candidate_path = LDK_TEST_DIR "/candidate/fixture.c";
  const char *candidate_header = LDK_TEST_DIR "/candidate/fixture.h";
  ScriptTestBytes script = {0}, source = {0}, header = {0}, binary = {0};
  ScriptTestFixture *fixture = NULL;
  /* Always validate against the live catalog, including on cache hits. */
  if (!ldk_script_save_file(script_path, graph, result)) return NULL;
  if (!s_test_read(script_path, &script)) goto failed;
  for (fixture = s_test_fixtures; fixture; fixture = fixture->next)
    if (s_test_bytes_equal(&fixture->script, &script)) goto hit;

  ++s_test_emission_count;
  if (!s_test_process(LDK_TEST_COMPILER,
          "--inputs \"" LDK_TEST_INPUTS
          "\" --emit-c fixture.script candidate/fixture.c --name fixture"))
  {
    snprintf(result->error, sizeof(result->error), "Test graph C emission failed.");
    goto cleanup;
  }
  if (!s_test_read(candidate_path, &source) ||
      !s_test_read(candidate_header, &header)) goto failed;
  for (fixture = s_test_fixtures; fixture; fixture = fixture->next)
    if (s_test_bytes_equal(&fixture->source, &source) &&
        s_test_bytes_equal(&fixture->header, &header)) goto hit;

  /* Ninja can reuse the object across runs if both generated inputs and
   * the remaining dependencies have not changed. */
  if (!s_test_update(header_path, &header) ||
      !s_test_update(source_path, &source))
    goto failed;
  const char *build = LDK_TEST_CONFIGURATION[0]
                          ? "--build . --config \"" LDK_TEST_CONFIGURATION
                            "\" --target fixture"
                          : "--build . --target fixture";
  ++s_test_build_count;
  if (!s_test_process(LDK_TEST_CMAKE, build))
  {
    snprintf(result->error, sizeof(result->error), "Test fixture C build failed.");
    goto cleanup;
  }
  if (!s_test_read(LDK_TEST_DIR "/out/" LDK_TEST_CONFIGURATION "/" LDK_TEST_MODULE,
          &binary) || !binary.size) goto failed;
  fixture = calloc(1, sizeof(*fixture));
  if (!fixture) goto failed;
  fixture->script = script;
  fixture->source = source;
  fixture->header = header;
  fixture->binary = binary;
  fixture->next = s_test_fixtures;
  s_test_fixtures = fixture;
  script = source = header = binary = (ScriptTestBytes){0};
  goto cleanup;
hit:
  ++s_test_cache_hits;
  goto cleanup;
failed:
  fixture = NULL;
  snprintf(result->error, sizeof(result->error), "Cannot prepare compiled test fixture.");
cleanup:
  free(script.data);
  free(source.data);
  free(header.data);
  free(binary.data);
  remove(candidate_path);
  remove(candidate_header);
  return fixture;
}

static LDKScriptInstance *s_test_instance_create(
    const LDKScript *graph, LDKScriptResult *result)
{
  ScriptTestFixture *fixture = s_test_fixture_build(graph, result);
  if (!fixture) return NULL;
  ScriptTestModule *module = calloc(1, sizeof(*module));
  if (!module) return NULL;
  /* Each instance still receives its own DLL and independent native state.
   * Copy bytes directly instead of spawning another CMake process. */
  snprintf(module->path, sizeof(module->path),
      LDK_TEST_DIR "/copy_%u_" LDK_TEST_MODULE, ++s_test_module_id);
  if (!s_test_write(module->path, &fixture->binary)) goto failed;
  module->library = ldk_os_library_load(module->path);
  if (!module->library)
    goto failed;
  LDKScriptBundleGet get = (LDKScriptBundleGet)ldk_os_library_fuction_ptr_get(
      module->library, LDKI_SCRIPT_BUNDLE_SYMBOL);
  const LDKScriptBundle *bundle = get ? get() : NULL;
  if (!bundle || bundle->abi != LDKI_SCRIPT_BUNDLE_ABI ||
      bundle->value_size != sizeof(LDKFunctionValue) ||
      bundle->event_size != sizeof(LDKTypedEvent) || !bundle->units ||
      !bundle->units[0] || !bundle->units[0]->native)
    goto failed;
  module->instance =
      ldk_script_instance_create(bundle->units[0]->native, result);
  if (!module->instance)
  {
    ldk_os_library_unload(module->library);
    remove(module->path);
    free(module);
    return NULL;
  }
  module->next = s_test_modules;
  s_test_modules = module;
  return module->instance;
failed:
  if (module->library)
    ldk_os_library_unload(module->library);
  remove(module->path);
  free(module);
  snprintf(result->error, sizeof(result->error),
      "Cannot load compiled test fixture.");
  return NULL;
}

static void s_test_instance_destroy(LDKScriptInstance *instance)
{
  if (!instance)
    return;
  ScriptTestModule **link = &s_test_modules;
  while (*link && (*link)->instance != instance)
    link = &(*link)->next;
  if (!*link)
    return;
  ScriptTestModule *module = *link;
  *link = module->next;
  ldk_script_instance_destroy(instance);
  ldk_os_library_unload(module->library);
  remove(module->path);
  free(module);
}

static bool s_test_scene_start(const LDKScript *graph, LDKScriptResult *result)
{
  LDKScriptInstance *instance = s_test_instance_create(graph, result);
  if (!instance)
    return false;
  bool ok = ldk_script_instance_start(instance, result);
  s_test_instance_destroy(instance);
  return ok;
}

static void s_test_modules_clear(void)
{
  while (s_test_modules)
    s_test_instance_destroy(s_test_modules->instance);
  while (s_test_fixtures)
  {
    ScriptTestFixture *fixture = s_test_fixtures;
    s_test_fixtures = fixture->next;
    free(fixture->script.data);
    free(fixture->source.data);
    free(fixture->header.data);
    free(fixture->binary.data);
    free(fixture);
  }
  printf("Script fixtures: %u emissions, %u build invocations, %u cache hits\n",
      s_test_emission_count, s_test_build_count, s_test_cache_hits);
}

#endif
