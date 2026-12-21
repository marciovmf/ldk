#include "ldk_script_bundle.h"

#define LDK_SCRIPT_UNIT(name) extern const LDKScriptUnit ldk_unit_##name;
#include "ldk_script_units.inc"
#undef LDK_SCRIPT_UNIT

static const LDKScriptUnit *const s_units[] = {
#define LDK_SCRIPT_UNIT(name) &ldk_unit_##name,
#include "ldk_script_units.inc"
#undef LDK_SCRIPT_UNIT
    NULL};

#if defined(_WIN32) && defined(LDK_SCRIPTS_DLL)
X_PLAT_EXPORT
#endif
const LDKScriptBundle *ldk_scripts_get(void)
{
  static const LDKScriptBundle bundle = {LDKI_SCRIPT_BUNDLE_ABI,
      sizeof(LDKFunctionValue), sizeof(LDKTypedEvent), s_units};
  return &bundle;
}
