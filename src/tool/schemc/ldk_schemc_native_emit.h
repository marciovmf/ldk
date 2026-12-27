#ifndef LDK_TOOL_SCHEMC_NATIVE_EMIT_H
#define LDK_TOOL_SCHEMC_NATIVE_EMIT_H

#include "ldk_schemc_emit.h"
#include <stdio.h>

/* Standalone C translation experiment, not the compiled-script module ABI. */
bool ldki_schemc_emit_native_c(const LDKScript *graph,
    const LDKPreparedScript *prepared, const char *name, const char *path,
    const char **include_dirs, u32 include_dir_count, LDKScriptResult *result);

/* Writes a native body plus the bundle ABI into an open temporary. */
bool ldki_schemc_emit_native_body(const LDKScript *graph,
    const LDKPreparedScript *prepared, const char *name, FILE *file,
    const LDKSchemcEmission *unit, LDKScriptResult *result);

#endif
