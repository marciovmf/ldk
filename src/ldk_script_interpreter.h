#ifndef LDK_SCRIPT_INTERPRETER_H
#define LDK_SCRIPT_INTERPRETER_H

#include "ldk_script_internal.h"
#include "ldk_script_runtime.h"
#include <module/ldk_eventqueue.h>

typedef struct LDKScriptNodeStorage
{
  size_t value_offset, argument_offset;
} LDKScriptNodeStorage;

/* Pure values are evaluated on demand. Reading an impure output uses the
 * result of a previous execution and never invokes the producer. */
typedef struct LDKScriptExecution
{
  const LDKScript *script;
  LDKScriptResult *result;
  const LDKPreparedScript *prepared;
  LDKScriptNodeStorage *storage;
  LDKFunctionValue *literals;
  LDKFunctionValue *values;
  LDKFunctionValue *arguments;
  bool *executed;
  u32 *evaluated;
  u32 evaluation_generation;
  bool *loop_active;
  bool *visited;
  u32 *pending;
  u32 depth;
  u32 *steps;
  LDKScriptSlot *variables;
  u32 event_node;
  const LDKTypedEvent *event;
#ifdef LDK_EDITOR
  u64 debug_tick;
  u64 *debug_executed;
  bool *debug_error;
#endif
} LDKScriptExecution;

bool ldki_script_interpreter_init(LDKScriptExecution *execution,
    const LDKScript *script, const LDKPreparedScript *prepared,
    LDKScriptSlot *variables);
void ldki_script_interpreter_clear(LDKScriptExecution *execution);
bool ldki_script_interpreter_run(LDKScriptExecution *execution, u32 entry,
    const LDKTypedEvent *event, u32 *steps, LDKScriptResult *result);

#ifdef LDK_EDITOR
void ldki_script_interpreter_debug_tick(LDKScriptExecution *execution);
LDKScriptDebugState ldki_script_interpreter_debug_node(
    const LDKScriptExecution *execution, u32 node_id);
#endif

#endif /* LDK_SCRIPT_INTERPRETER_H */
