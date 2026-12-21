#ifndef LDK_SCRIPT_COMPILED_H
#define LDK_SCRIPT_COMPILED_H

#include <module/ldk_eventqueue.h>

/* Internal interface for separately compiled scripts. The host owns the
 * instance and dispatches matching entries in the order stored in the graph. */
typedef struct LDKCompiledScriptError
{
  u32 node_id;
  const char *message; /* NULL on success. */
} LDKCompiledScriptError;

typedef void (*LDKCompiledScriptPrint)(float value, void *user);
typedef LDKCompiledScriptError (*LDKCompiledScriptBody)(void *user);
typedef bool (*LDKCompiledScriptResolve)(void *user, u32 variable_id,
    LDKTypeRef type, const char *reference, LDKFunctionValue *out);

/* The engine owns callable resolution, strings and event dispatch. Generated
 * code only sees the functions exported through the live Comet catalog. */
typedef struct LDKCompiledScriptHost
{
  const char *(*invoke)(u32 node_id, const char *name, u32 signature,
      const LDKFunctionValue *args, LDKFunctionValue *results);
  bool (*emit)(
      const char *name, u32 signature, const LDKFunctionValue *args, u32 count);
  bool (*pin_get)(const LDKFunctionValue *root, u32 pin, LDKFunctionValue *out);
  bool (*pin_set)(
      LDKFunctionValue *root, u32 pin, const LDKFunctionValue *value);
  const char *(*copy_string)(const char *text);
  const char *(*store_string)(u32 id, const char *text);
  const char *(*collection)(u32 kind, LDKTypeRef type,
      const LDKFunctionValue *args, LDKFunctionValue *out);
  LDKCompiledScriptError (*scope)(u32 node_id, u32 kind, LDKTypeRef type,
      const LDKFunctionValue *args, LDKFunctionValue *out, u32 *steps,
      LDKCompiledScriptBody body, void *user);
} LDKCompiledScriptHost;

/* Shared ABI for calls between generated script translation units. It carries
 * the caller's execution resources, never another script's persistent state. */
typedef struct LDKCompiledScriptCall
{
  const LDKCompiledScriptHost *host;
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
      const LDKCompiledScriptHost *host, u32 *steps);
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
