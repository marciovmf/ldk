#ifndef LDK_SCRIPT_TEST_COMPILE_H
#define LDK_SCRIPT_TEST_COMPILE_H

#include "ldk_script_bundle.h"
#include "ldk_script_test_config.h"
#include <ldk_os.h>
#include <stdio.h>
#include <stdlib.h>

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
  LDKOSProcessResult result = ldk_os_process_run(&desc);
  return result.started && result.completed && !result.exit_code;
}

static LDKScriptInstance *s_test_instance_create(
    const LDKScript *graph, LDKScriptResult *result)
{
  /* Save validates against the live catalog before the offline compiler
   * validates against declarations. The resulting C is the only executable. */
  if (!ldk_script_save_file(LDK_TEST_DIR "/fixture.script", graph, result))
    return NULL;
  if (!s_test_process(LDK_TEST_COMPILER,
          "--inputs \"" LDK_TEST_INPUTS
          "\" --emit-c fixture.script fixture.c --name fixture"))
  {
    snprintf(
        result->error, sizeof(result->error), "Test graph C emission failed.");
    return NULL;
  }
  const char *build = LDK_TEST_CONFIGURATION[0]
                          ? "--build . --config \"" LDK_TEST_CONFIGURATION
                            "\" --target fixture"
                          : "--build . --target fixture";
  if (!s_test_process(LDK_TEST_CMAKE, build))
  {
    snprintf(
        result->error, sizeof(result->error), "Test fixture C build failed.");
    return NULL;
  }
  ScriptTestModule *module = calloc(1, sizeof(*module));
  if (!module)
    return NULL;
  /* Windows cannot replace a loaded DLL. Borrow a private copy per instance. */
  snprintf(module->path, sizeof(module->path),
      LDK_TEST_DIR "/copy_%u_" LDK_TEST_MODULE, ++s_test_module_id);
  char args[4096];
  snprintf(args, sizeof(args), "-E copy \"out/%s/%s\" \"%s\"",
      LDK_TEST_CONFIGURATION, LDK_TEST_MODULE, module->path);
  if (!s_test_process(LDK_TEST_CMAKE, args))
    goto failed;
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
}

#endif
