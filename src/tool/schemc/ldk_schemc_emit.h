#ifndef LDK_TOOL_SCHEMC_EMIT_H
#define LDK_TOOL_SCHEMC_EMIT_H

#include "ldk_script_internal.h"

typedef struct LDKSchemcEmission
{
  const char *asset;
  u32 size, hash; /* Encoded source identity, see ldk_script_fingerprint.h. */
  const char **include_dirs; /* normalized C compiler search directories */
  u32 include_dir_count;
  const char **import_names; /* indexed by graph function */
} LDKSchemcEmission;

/* The validated graph and its prepared bindings must remain alive. */
bool ldki_schemc_emit_native_unit(const LDKScript *graph,
    const LDKPreparedScript *prepared, const char *name, const char *path,
    const LDKSchemcEmission *unit, LDKScriptResult *result);

#endif /* LDK_TOOL_SCHEMC_EMIT_H */
