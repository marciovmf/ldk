#ifndef LDK_SCRIPT_BUNDLE_H
#define LDK_SCRIPT_BUNDLE_H

#include "ldk_script_compiled.h"
#include <ldk_script.h>

/* Bump when changing the module contract. */
#define LDKI_SCRIPT_BUNDLE_ABI 5u
#define LDKI_SCRIPT_BUNDLE_SYMBOL "ldk_scripts_get"

typedef struct LDKScriptUnit
{
  const char *path;
  /* Legacy raw byte count/hash, or tagged semantic fingerprint.
   * See ldk_script_fingerprint.h; the binary layout is unchanged. */
  u32 source_size, source_hash;
  const LDKCompiledScript *native;
  bool (*bind)(void *state, u32 id, const LDKFunctionValue *value);
} LDKScriptUnit;

typedef struct LDKScriptBundle
{
  u32 abi, value_size, event_size;
  const LDKScriptUnit *const *units; /* NULL-terminated, sorted by path. */
} LDKScriptBundle;

typedef const LDKScriptBundle *(*LDKScriptBundleGet)(void);
#ifdef LDK_STATIC_SCRIPTS
const LDKScriptBundle *ldk_scripts_get(void);
#endif

#endif
