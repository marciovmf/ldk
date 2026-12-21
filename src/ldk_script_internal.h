#ifndef LDK_SCRIPT_INTERNAL_H
#define LDK_SCRIPT_INTERNAL_H

#include <ldk_script.h>
#include "ldk_script_schema.h"

/* Limits shared by the compiler and native runtime. */
#define LDKI_SCRIPT_EXECUTION_BUDGET 100000u
#define LDKI_SCRIPT_NESTING_LIMIT 64u

/* Supplied by the live module catalog or by the tool's Comet adapter. */
const LDKFunctionMeta *ldki_script_lookup(const char *name);

typedef struct LDKScriptOperator
{
  const char *name;
  LDKTypeRef input, output;
  bool unary, variadic;
  const char *function;
} LDKScriptOperator;

/* Private graph operations shared by validation, TML and preparation. */
extern const char *const ldki_script_kind_names[];

/* Optional order is an owned array of node indices. Free it with free(). */
bool ldki_script_validate_ordered(const LDKScript *script,
    LDKScriptResult *result, u32 **order);
bool ldki_script_from_tml_ordered(const char *text, LDKScript *out,
    LDKScriptResult *result, u32 **order);
bool ldki_script_error(LDKScriptResult *result, const char *message);
u32 ldki_script_node_index(const LDKScript *script, u32 id);
bool ldki_script_graph_storage_valid(const LDKScript *script);
void *ldki_script_reserve_array(void *data, u32 *capacity,
    u32 count, size_t stride);
u32 ldki_script_variable_index(const LDKScript *script, u32 id);
bool ldki_script_variable_type_supported(LDKTypeRef type);
bool ldki_script_split_pins_valid(const LDKScriptNode *node);
bool ldki_script_ui_pin_type(LDKScriptNodeKind kind, u32 pin, bool output,
    LDKTypeRef *type);
const LDKScriptOperator *ldki_script_operator(LDKScriptNodeKind kind);
bool ldki_script_reference_type(LDKTypeRef type);
bool ldki_script_reference_initial(LDKTypeRef type, const char *reference,
    LDKFunctionValue *out);
bool ldki_script_variable_initial(const LDKScriptVariable *variable,
    LDKFunctionValue *out);
bool ldki_script_collection_type_valid(LDKTypeRef type);
size_t ldki_script_collection_stride(LDKTypeRef type);
void *ldki_script_collection_payload(LDKFunctionValue *value);

/* Text belongs to the graph or to a static default. Asset and entity
 * references stay symbolic until a runtime instance binds them. */
typedef struct LDKPreparedScriptLiteral
{
  LDKTypeRef type;
  const char *text;
} LDKPreparedScriptLiteral;

typedef struct LDKPreparedScriptNode
{
  const LDKFunctionMeta *meta;
  u32 variable_index;
  u32 output_start, output_count;
  /* One-based indices into links or literals. Zero means no value. */
  u32 inputs[LDK_FUNCTION_PARAMETER_CAPACITY];
  /* One-based first member link. */
  u32 sub_inputs[LDK_FUNCTION_PARAMETER_CAPACITY];
  u32 literal_mask;
} LDKPreparedScriptNode;

typedef struct LDKPreparedScriptLink
{
  u32 from, to, from_pin, to_pin;
  u32 next_sub_input;
  bool execution;
} LDKPreparedScriptLink;

typedef struct LDKPreparedScript
{
  LDKPreparedScriptNode *nodes;
  LDKPreparedScriptLink *links;
  u32 *outputs, *entries;
  LDKPreparedScriptLiteral *literals;
  u32 entry_count, literal_count;
} LDKPreparedScript;

/* Pass a validated graph and zeroed storage. Clear even on failure.
 * Keep the graph and its catalog alive and unchanged until clear. */
bool ldki_script_prepare(const LDKScript *script, LDKPreparedScript *prepared);
void ldki_script_prepared_clear(LDKPreparedScript *prepared);

#endif /* LDK_SCRIPT_INTERNAL_H */
