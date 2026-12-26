#ifndef LDK_TOOL_SCRIPT_CATALOG_H
#define LDK_TOOL_SCRIPT_CATALOG_H

#include "ldk_script_internal.h"
#include "tool/comet/ldk_comet_internal.h"

/* One immutable catalog per tool invocation. The input paths are borrowed.
 * Release all prepared graphs before closing the catalog. */
bool ldki_script_catalog_open(const char **engine, u32 engine_count,
    const char **game, u32 game_count);
void ldki_script_catalog_close(void);
u32 ldki_script_catalog_count(void);
const LDKFunctionMeta *ldki_script_catalog_get(u32 index);
const LDKMetaFunction *ldki_script_catalog_native(const LDKFunctionMeta *meta);
const LDKMetaState *ldki_script_catalog_native_state(const LDKMetaFunction *function);
bool ldki_script_catalog_native_is_game(const LDKMetaFunction *function);
const LDKScriptPropertyCallable *ldki_script_catalog_property(
    const LDKFunctionMeta *meta);

#endif /* LDK_TOOL_SCRIPT_CATALOG_H */
