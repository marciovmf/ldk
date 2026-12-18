#include "ldk_script_internal.h"
#include "ldk_script_operators.h"

/* One entry per intrinsic. Float Add predates the built-in label API and
 * the editor supplies its own labels. Keep both label queries unchanged. */
#define S_OPERATORS(X) \
  X(ADD, float_add, FLOAT, FLOAT, FOLD, NULL) \
  X(SUBTRACT, float_subtract, FLOAT, FLOAT, BINARY, "Subtract (-)") \
  X(MULTIPLY, float_multiply, FLOAT, FLOAT, FOLD, "Multiply (*)") \
  X(DIVIDE, float_divide, FLOAT, FLOAT, BINARY, "Divide (/)") \
  X(MODULO, float_modulo, FLOAT, FLOAT, BINARY, "Modulo (%)") \
  X(NEGATE, float_negate, FLOAT, FLOAT, UNARY, "Negate (-)") \
  X(I32_ADD, i32_add, I32, I32, FOLD, "Add (+) i32") \
  X(I32_SUBTRACT, i32_subtract, I32, I32, BINARY, "Subtract (-) i32") \
  X(I32_MULTIPLY, i32_multiply, I32, I32, FOLD, "Multiply (*) i32") \
  X(I32_DIVIDE, i32_divide, I32, I32, BINARY, "Divide (/) i32") \
  X(I32_MODULO, i32_modulo, I32, I32, BINARY, "Modulo (%) i32") \
  X(U32_ADD, u32_add, U32, U32, FOLD, "Add (+) u32") \
  X(U32_SUBTRACT, u32_subtract, U32, U32, BINARY, "Subtract (-) u32") \
  X(U32_MULTIPLY, u32_multiply, U32, U32, FOLD, "Multiply (*) u32") \
  X(U32_DIVIDE, u32_divide, U32, U32, BINARY, "Divide (/) u32") \
  X(U32_MODULO, u32_modulo, U32, U32, BINARY, "Modulo (%) u32") \
  X(U64_ADD, u64_add, U64, U64, FOLD, "Add (+) u64") \
  X(U64_SUBTRACT, u64_subtract, U64, U64, BINARY, "Subtract (-) u64") \
  X(U64_MULTIPLY, u64_multiply, U64, U64, FOLD, "Multiply (*) u64") \
  X(U64_DIVIDE, u64_divide, U64, U64, BINARY, "Divide (/) u64") \
  X(U64_MODULO, u64_modulo, U64, U64, BINARY, "Modulo (%) u64") \
  X(FLOAT_EQUAL, float_equal, FLOAT, BOOL, BINARY, "Equal (==) float") \
  X(FLOAT_NOT_EQUAL, float_not_equal, FLOAT, BOOL, BINARY, \
      "Not Equal (!=) float") \
  X(FLOAT_LESS, float_less, FLOAT, BOOL, BINARY, "Less (<) float") \
  X(FLOAT_LESS_EQUAL, float_less_equal, FLOAT, BOOL, BINARY, \
      "Less or Equal (<=) float") \
  X(FLOAT_GREATER, float_greater, FLOAT, BOOL, BINARY, "Greater (>) float") \
  X(FLOAT_GREATER_EQUAL, float_greater_equal, FLOAT, BOOL, BINARY, \
      "Greater or Equal (>=) float") \
  X(I32_EQUAL, i32_equal, I32, BOOL, BINARY, "Equal (==) i32") \
  X(I32_NOT_EQUAL, i32_not_equal, I32, BOOL, BINARY, "Not Equal (!=) i32") \
  X(I32_LESS, i32_less, I32, BOOL, BINARY, "Less (<) i32") \
  X(I32_LESS_EQUAL, i32_less_equal, I32, BOOL, BINARY, \
      "Less or Equal (<=) i32") \
  X(I32_GREATER, i32_greater, I32, BOOL, BINARY, "Greater (>) i32") \
  X(I32_GREATER_EQUAL, i32_greater_equal, I32, BOOL, BINARY, \
      "Greater or Equal (>=) i32") \
  X(U32_EQUAL, u32_equal, U32, BOOL, BINARY, "Equal (==) u32") \
  X(U32_NOT_EQUAL, u32_not_equal, U32, BOOL, BINARY, "Not Equal (!=) u32") \
  X(U32_LESS, u32_less, U32, BOOL, BINARY, "Less (<) u32") \
  X(U32_LESS_EQUAL, u32_less_equal, U32, BOOL, BINARY, \
      "Less or Equal (<=) u32") \
  X(U32_GREATER, u32_greater, U32, BOOL, BINARY, "Greater (>) u32") \
  X(U32_GREATER_EQUAL, u32_greater_equal, U32, BOOL, BINARY, \
      "Greater or Equal (>=) u32") \
  X(U64_EQUAL, u64_equal, U64, BOOL, BINARY, "Equal (==) u64") \
  X(U64_NOT_EQUAL, u64_not_equal, U64, BOOL, BINARY, "Not Equal (!=) u64") \
  X(U64_LESS, u64_less, U64, BOOL, BINARY, "Less (<) u64") \
  X(U64_LESS_EQUAL, u64_less_equal, U64, BOOL, BINARY, \
      "Less or Equal (<=) u64") \
  X(U64_GREATER, u64_greater, U64, BOOL, BINARY, "Greater (>) u64") \
  X(U64_GREATER_EQUAL, u64_greater_equal, U64, BOOL, BINARY, \
      "Greater or Equal (>=) u64") \
  X(AND, bool_and, BOOL, BOOL, FOLD, "And") \
  X(OR, bool_or, BOOL, BOOL, FOLD, "Or") \
  X(XOR, bool_xor, BOOL, BOOL, BINARY, "Xor") \
  X(BOOL_EQUAL, bool_equal, BOOL, BOOL, BINARY, "Equal (==) bool") \
  X(NOT, bool_not, BOOL, BOOL, UNARY, "Not") \
  X(ENTITY_EQUAL, entity_equal, ENTITY, BOOL, BINARY, "Equal (==) Entity") \
  X(I32_TO_FLOAT, i32_to_float, I32, FLOAT, UNARY, "i32 to float") \
  X(U32_TO_FLOAT, u32_to_float, U32, FLOAT, UNARY, "u32 to float") \
  X(U64_TO_FLOAT, u64_to_float, U64, FLOAT, UNARY, "u64 to float")

#define S_MEMBER_FLOAT f32
#define S_MEMBER_I32 int32
#define S_MEMBER_U32 uint32
#define S_MEMBER_U64 uint64
#define S_MEMBER_ENTITY entity
#define S_MEMBER_BOOL boolean

/* Only the interpreter needs to unpack LDKFunctionValue. */
#define S_UNARY(fn, in, result) \
  (void)b; \
  return ldki_script_op_##fn(a->S_MEMBER_##in, &out->S_MEMBER_##result)
#define S_BINARY(fn, in, result) \
  return ldki_script_op_##fn( \
      a->S_MEMBER_##in, b->S_MEMBER_##in, &out->S_MEMBER_##result)
#define S_FOLD S_BINARY

#define S_ADAPTER(kind, fn, in, result, form, label) \
  static const char *s_##fn(const LDKFunctionValue *a, \
      const LDKFunctionValue *b, LDKFunctionValue *out) \
  { \
    *out = (LDKFunctionValue){.type = LDK_FIELD_##result}; \
    S_##form(fn, in, result); \
  }
S_OPERATORS(S_ADAPTER)
#undef S_ADAPTER

#undef S_UNARY
#undef S_BINARY
#undef S_FOLD
#undef S_MEMBER_FLOAT
#undef S_MEMBER_I32
#undef S_MEMBER_U32
#undef S_MEMBER_U64
#undef S_MEMBER_ENTITY
#undef S_MEMBER_BOOL

#define S_UNARY true, false
#define S_BINARY false, false
#define S_FOLD false, true
#define S_ENTRY(kind, fn, in, result, form, label) \
  [LDK_SCRIPT_NODE_##kind] = {label, LDK_FIELD_##in, LDK_FIELD_##result, \
      S_##form, "ldki_script_op_" #fn, s_##fn},

static const LDKScriptOperator s_operators[LDK_SCRIPT_NODE_COUNT] = {
    S_OPERATORS(S_ENTRY)};

#undef S_ENTRY
#undef S_UNARY
#undef S_BINARY
#undef S_FOLD

#define S_COUNT(kind, fn, in, result, form, label) +1
LDK_STATIC_ASSERT((0 S_OPERATORS(S_COUNT)) ==
    1 + LDK_SCRIPT_NODE_BRANCH - LDK_SCRIPT_NODE_SUBTRACT,
    script_operator_coverage);
#undef S_COUNT
#undef S_OPERATORS

const LDKScriptOperator *ldki_script_operator(LDKScriptNodeKind kind)
{
  if ((u32)kind >= LDK_SCRIPT_NODE_COUNT || !s_operators[kind].apply)
    return NULL;
  return &s_operators[kind];
}

u32 ldk_script_node_variadic_count(const LDKScriptNode *node)
{
  if (!node)
    return 0;
  const LDKScriptOperator *op = ldki_script_operator(node->kind);
  if (!op || !op->variadic)
    return 0;
  return node->input_count ? node->input_count : 2u;
}
