#ifndef LDK_TOOL_SCRIPT_EMIT_H
#define LDK_TOOL_SCRIPT_EMIT_H

#include "ldk_script_internal.h"

typedef struct LDKScriptEmission
{
  const char *asset;
  u32 size, hash; /* Encoded source identity, see ldk_script_fingerprint.h. */
  const char **import_names; /* indexed by graph function */
} LDKScriptEmission;

/* The validated graph and its prepared bindings must remain alive. */
bool ldki_script_emit_c(const LDKScript *graph,
    const LDKPreparedScript *prepared, const char *name, const char *path,
    const LDKScriptEmission *unit, LDKScriptResult *result);

bool ldki_script_emit_native_unit(const LDKScript *graph,
    const LDKPreparedScript *prepared, const char *name, const char *path,
    const LDKScriptEmission *unit, LDKScriptResult *result, bool *unsupported);

#endif /* LDK_TOOL_SCRIPT_EMIT_H */
