#ifndef LDK_SCRIPT_COMPILED_H
#define LDK_SCRIPT_COMPILED_H

#include <module/ldk_eventqueue.h>

/* Internal interface for compiled script units. The runtime owns the
 * instance and dispatches matching entries in graph order. */
typedef struct LDKCompiledScriptError
{
  u32 node_id;
  const char *message; /* NULL on success. */
} LDKCompiledScriptError;

typedef void (*LDKCompiledScriptPrint)(float value, void *user);
typedef bool (*LDKCompiledScriptResolve)(void *user, u32 variable_id,
    LDKTypeRef type, const char *reference, LDKFunctionValue *out);

/* Direct instance-owned services for generated code. */
LDK_API const char *ldk_script_native_copy_string(const char *text);
LDK_API const char *ldk_script_native_store_string(u32 id, const char *text);

LDK_API const char *ldki_script_collection_execute(u32 kind, LDKTypeRef type,
    const LDKFunctionValue *args, LDKFunctionValue *out);

/* The property catalog is reflection by design; this service does not
 * dispatch ordinary native functions. */
LDK_API bool ldk_script_native_property(const char *name, u32 signature,
    const LDKFunctionValue *args, LDKFunctionValue *out);
LDK_API u32 ldk_script_native_node_enter(u32 key);
LDK_API void ldk_script_native_node_leave(u32 previous);

/* Shared ABI for calls between generated script translation units. It carries
 * the caller's execution resources, never another script's persistent state. */
typedef struct LDKCompiledScriptCall
{
  LDKCompiledScriptPrint print;
  void *user;
  u32 *steps;
  u32 depth, key, node_id;
} LDKCompiledScriptCall;

typedef struct LDKCompiledScriptEntry
{
  const char *name;
  u32 signature;
  u32 node_id;
  LDKCompiledScriptError (*run)(void *state, const LDKTypedEvent *event,
      LDKCompiledScriptPrint print, void *user,
      u32 *steps);
} LDKCompiledScriptEntry;

typedef struct LDKCompiledScript
{
  size_t state_size;
  void (*initialize)(void *state);
  bool (*read)(const void *state, u32 variable_id, LDKFunctionValue *out);
  const LDKCompiledScriptEntry *entries;
  u32 entry_count;
  bool (*resolve)(void *state, LDKCompiledScriptResolve resolve, void *user);
} LDKCompiledScript;

#endif /* LDK_SCRIPT_COMPILED_H */
