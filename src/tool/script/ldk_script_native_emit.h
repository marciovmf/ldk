#ifndef LDK_TOOL_SCRIPT_NATIVE_EMIT_H
#define LDK_TOOL_SCRIPT_NATIVE_EMIT_H

#include "ldk_script_emit.h"
#include <stdio.h>

/* Standalone C translation experiment, not the compiled-script module ABI. */
bool ldki_script_emit_native_c(const LDKScript *graph,
    const LDKPreparedScript *prepared, const char *name, const char *path,
    LDKScriptResult *result);

/* Writes a native body plus the existing bundle ABI into an open temporary.
 * unsupported is set only for a rejected lowering, never for I/O or OOM. */
bool ldki_script_emit_native_body(const LDKScript *graph,
    const LDKPreparedScript *prepared, const char *name, FILE *file,
    const LDKScriptEmission *unit, LDKScriptResult *result, bool *unsupported);

#endif
