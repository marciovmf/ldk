#include "ldk_script_bundle.h"
#include "ldk_script_fingerprint.h"
#include "tool/schemc/ldk_schemc_catalog.h"
#include <stdx/stdx_string.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct
{
  bool resolved_asset, resolved_literal;
} s_scopes;

static bool s_scopes_resolve(void *user, u32 id, LDKTypeRef type,
    const char *reference, LDKFunctionValue *out)
{
  (void)user;
  if (id == 71 && type == LDK_FIELD_ASSET_PREFAB && !reference[0])
  {
    s_scopes.resolved_asset = true;
    *out = (LDKFunctionValue){.type = type, .prefab.h = {42u, 1u}};
    return true;
  }
  if (!id && type == LDK_FIELD_ENTITY &&
      !strcmp(reference, "missing_entity_for_native_test"))
    s_scopes.resolved_literal = true;
  return false;
}

static bool s_check_scopes(const LDKScriptUnit *unit)
{
  const LDKCompiledScript *code = unit->native;
  if (!code || !code->resolve || code->entry_count != 4u)
    return false;
  void *state = malloc(code->state_size);
  if (!state)
    return false;
  memset(&s_scopes, 0, sizeof(s_scopes));
  code->initialize(state);
  LDKFunctionValue value;
  bool ok = code->read(state, 70, &value) &&
            value.type == LDK_TYPE_ARRAY_OF(LDK_FIELD_U32) &&
            value.u32_array.count == 3u && value.u32_array.values[2] == 33u &&
            code->resolve(state, s_scopes_resolve, NULL) &&
            s_scopes.resolved_asset && s_scopes.resolved_literal &&
            code->read(state, 71, &value) && value.prefab.h.index == 42u;
  free(state);
  return ok;
}

static bool s_check(const LDKScriptUnit *unit)
{
  char *text = NULL;
  size_t size = 0;
  LDKScript graph = {0};
  LDKScriptResult result = {0};
  bool ok = ldk_meta_read_file(unit->path, &text, &size) &&
            ldki_script_unit_source_matches(unit, text, size) &&
            ldk_script_from_tml(text, &graph, &result);
  if (ok)
    ok = unit->native && unit->bind && unit->native->initialize && unit->native->read;
  if (ok && strstr(unit->path, "/third_person_controller.script"))
    ok = unit->native->entry_count == 2u; /* execution covered by native_c/test.sh */
  if (ok && !strcmp(unit->path, "src/tests/ldk_script_scopes.script"))
    ok = s_check_scopes(unit);
  if (ok && !strcmp(unit->path, "src/tests/ldk_script_emission.script"))
  {
    void *state = unit->native ? malloc(unit->native->state_size) : NULL;
    ok = state && unit->bind;
    if (ok)
    {
      LDKFunctionValue value = {.type = LDK_FIELD_FLOAT, .f32 = 23.5f};
      unit->native->initialize(state);
      ok = unit->bind(state, 70, &value) &&
           unit->native->read(state, 70, &value) && value.f32 == 23.5f &&
           !unit->bind(state, 71, &value);
    }
    free(state);
  }
  if (!ok)
    fprintf(stderr, "Script unit failed: %s %s\n", unit->path, result.error);
  ldk_script_clear(&graph);
  free(text);
  return ok;
}

int main(int argc, char **argv)
{
  if (argc < 2)
  {
    fprintf(stderr, "Script bundle test requires engine metadata inputs\n");
    return 1;
  }
  const char **inputs = calloc((size_t)argc, sizeof(*inputs));
  if (!inputs)
  {
    fprintf(stderr, "Script bundle test could not allocate metadata inputs\n");
    return 1;
  }
  for (int i = 1; i < argc; ++i)
    inputs[i] = argv[i];
  const LDKScriptBundle *bundle = ldk_scripts_get();
  bool ok = bundle && bundle->abi == LDKI_SCRIPT_BUNDLE_ABI && bundle->units &&
            bundle->units[0];
  if (!ok)
    fprintf(stderr, "Script bundle test: missing bundle, incompatible ABI, or no units\n");
  else if (!ldki_schemc_catalog_open(inputs + 1, (u32)argc - 1u, NULL, 0))
  {
    fprintf(stderr, "Script bundle test: could not open engine metadata catalog\n");
    ok = false;
  }
  if (ok)
  {
    for (u32 i = 0; bundle->units[i]; ++i)
      if (!s_check(bundle->units[i]))
        ok = false;
    ldki_schemc_catalog_close();
  }
  free(inputs);
  if (ok)
    puts("Native script bundle OK");
  return ok ? 0 : 1;
}
