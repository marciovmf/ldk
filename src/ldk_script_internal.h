#ifndef LDK_SCRIPT_INTERNAL_H
#define LDK_SCRIPT_INTERNAL_H

#include <ldk_script.h>

typedef const char *(*LDKScriptOperatorApplyFn)(const LDKFunctionValue *a,
    const LDKFunctionValue *b, LDKFunctionValue *out);

typedef struct LDKScriptOperator
{
  const char *name;
  LDKTypeRef input, output;
  bool unary, variadic;
  const char *function;
  LDKScriptOperatorApplyFn apply;
} LDKScriptOperator;

/* Private graph operations shared by validation, TML and preparation. */
extern const char *const ldki_script_kind_names[];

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

/* Resolve immutable inputs and execution edges once per instance. The
 * original graph retains stable node IDs and editor/serialization data. */
typedef struct LDKPreparedScriptNode
{
  const LDKFunctionMeta *meta;
  u32 variable_index;
  u32 output_start, output_count;
  size_t value_offset, argument_offset;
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
  LDKFunctionValue *literals;
  u32 entry_count, literal_count;
  size_t value_count, argument_count;
} LDKPreparedScript;

/* Pass a validated graph and zeroed storage. Clear even on failure.
 * The runtime binds instance literals after resolving the graph.
 * Metadata is borrowed until the owning module is unloaded. */
bool ldki_script_prepare(const LDKScript *script, LDKPreparedScript *prepared);
void ldki_script_prepared_clear(LDKPreparedScript *prepared);

#endif /* LDK_SCRIPT_INTERNAL_H */
