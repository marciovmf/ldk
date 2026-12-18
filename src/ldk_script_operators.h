#ifndef LDK_SCRIPT_OPERATORS_H
#define LDK_SCRIPT_OPERATORS_H

#include <module/ldk_entity.h>
#include <math.h>
#include <stdint.h>

/* Shared by native script code and the interpreter. Evaluate inputs in pin
 * order before calling. A NULL return means that the output is valid. */

#define LDKI_SCRIPT_DIVISION_BY_ZERO "division by zero"
#define LDKI_SCRIPT_OVERFLOW "arithmetic overflow or non-finite result"

static inline const char *ldki_script_op_float_result(float value, float *out)
{
  *out = value;
  return isfinite(*out) ? NULL : LDKI_SCRIPT_OVERFLOW;
}

static inline const char *ldki_script_op_i32_result(int64_t value, i32 *out)
{
  if (value < INT32_MIN || value > INT32_MAX)
    return LDKI_SCRIPT_OVERFLOW;
  *out = (i32)value;
  return NULL;
}

static inline const char *ldki_script_op_float_add(float a, float b, float *out)
{
  return ldki_script_op_float_result(a + b, out);
}

static inline const char *ldki_script_op_float_subtract(
    float a, float b, float *out)
{
  return ldki_script_op_float_result(a - b, out);
}

static inline const char *ldki_script_op_float_multiply(
    float a, float b, float *out)
{
  return ldki_script_op_float_result(a * b, out);
}

static inline const char *ldki_script_op_float_divide(
    float a, float b, float *out)
{
  if (b == 0.0f)
    return LDKI_SCRIPT_DIVISION_BY_ZERO;
  return ldki_script_op_float_result(a / b, out);
}

static inline const char *ldki_script_op_float_modulo(
    float a, float b, float *out)
{
  if (b == 0.0f)
    return LDKI_SCRIPT_DIVISION_BY_ZERO;
  return ldki_script_op_float_result(fmodf(a, b), out);
}

static inline const char *ldki_script_op_float_negate(float a, float *out)
{
  return ldki_script_op_float_result(-a, out);
}

static inline const char *ldki_script_op_i32_add(i32 a, i32 b, i32 *out)
{
  return ldki_script_op_i32_result((int64_t)a + (int64_t)b, out);
}

static inline const char *ldki_script_op_i32_subtract(i32 a, i32 b, i32 *out)
{
  return ldki_script_op_i32_result((int64_t)a - (int64_t)b, out);
}

static inline const char *ldki_script_op_i32_multiply(i32 a, i32 b, i32 *out)
{
  return ldki_script_op_i32_result((int64_t)a * (int64_t)b, out);
}

static inline const char *ldki_script_op_i32_divide(i32 a, i32 b, i32 *out)
{
  if (!b)
    return LDKI_SCRIPT_DIVISION_BY_ZERO;
  /* Widen before division so INT32_MIN / -1 is checked safely. */
  return ldki_script_op_i32_result((int64_t)a / (int64_t)b, out);
}

static inline const char *ldki_script_op_i32_modulo(i32 a, i32 b, i32 *out)
{
  if (!b)
    return LDKI_SCRIPT_DIVISION_BY_ZERO;
  return ldki_script_op_i32_result((int64_t)a % (int64_t)b, out);
}

static inline const char *ldki_script_op_u32_add(u32 a, u32 b, u32 *out)
{
  if (a > UINT32_MAX - b)
    return LDKI_SCRIPT_OVERFLOW;
  *out = a + b;
  return NULL;
}

static inline const char *ldki_script_op_u32_subtract(u32 a, u32 b, u32 *out)
{
  if (a < b)
    return LDKI_SCRIPT_OVERFLOW;
  *out = a - b;
  return NULL;
}

static inline const char *ldki_script_op_u32_multiply(u32 a, u32 b, u32 *out)
{
  if (b && a > UINT32_MAX / b)
    return LDKI_SCRIPT_OVERFLOW;
  *out = a * b;
  return NULL;
}

static inline const char *ldki_script_op_u32_divide(u32 a, u32 b, u32 *out)
{
  if (!b)
    return LDKI_SCRIPT_DIVISION_BY_ZERO;
  *out = a / b;
  return NULL;
}

static inline const char *ldki_script_op_u32_modulo(u32 a, u32 b, u32 *out)
{
  if (!b)
    return LDKI_SCRIPT_DIVISION_BY_ZERO;
  *out = a % b;
  return NULL;
}

static inline const char *ldki_script_op_u64_add(u64 a, u64 b, u64 *out)
{
  if (a > UINT64_MAX - b)
    return LDKI_SCRIPT_OVERFLOW;
  *out = a + b;
  return NULL;
}

static inline const char *ldki_script_op_u64_subtract(u64 a, u64 b, u64 *out)
{
  if (a < b)
    return LDKI_SCRIPT_OVERFLOW;
  *out = a - b;
  return NULL;
}

static inline const char *ldki_script_op_u64_multiply(u64 a, u64 b, u64 *out)
{
  if (b && a > UINT64_MAX / b)
    return LDKI_SCRIPT_OVERFLOW;
  *out = a * b;
  return NULL;
}

static inline const char *ldki_script_op_u64_divide(u64 a, u64 b, u64 *out)
{
  if (!b)
    return LDKI_SCRIPT_DIVISION_BY_ZERO;
  *out = a / b;
  return NULL;
}

static inline const char *ldki_script_op_u64_modulo(u64 a, u64 b, u64 *out)
{
  if (!b)
    return LDKI_SCRIPT_DIVISION_BY_ZERO;
  *out = a % b;
  return NULL;
}

static inline const char *ldki_script_op_float_equal(
    float a, float b, bool *out)
{
  *out = a == b;
  return NULL;
}

static inline const char *ldki_script_op_float_not_equal(
    float a, float b, bool *out)
{
  *out = a != b;
  return NULL;
}

static inline const char *ldki_script_op_float_less(float a, float b, bool *out)
{
  *out = a < b;
  return NULL;
}

static inline const char *ldki_script_op_float_less_equal(
    float a, float b, bool *out)
{
  *out = a <= b;
  return NULL;
}

static inline const char *ldki_script_op_float_greater(
    float a, float b, bool *out)
{
  *out = a > b;
  return NULL;
}

static inline const char *ldki_script_op_float_greater_equal(
    float a, float b, bool *out)
{
  *out = a >= b;
  return NULL;
}

static inline const char *ldki_script_op_i32_equal(i32 a, i32 b, bool *out)
{
  *out = a == b;
  return NULL;
}

static inline const char *ldki_script_op_i32_not_equal(i32 a, i32 b, bool *out)
{
  *out = a != b;
  return NULL;
}

static inline const char *ldki_script_op_i32_less(i32 a, i32 b, bool *out)
{
  *out = a < b;
  return NULL;
}

static inline const char *ldki_script_op_i32_less_equal(i32 a, i32 b, bool *out)
{
  *out = a <= b;
  return NULL;
}

static inline const char *ldki_script_op_i32_greater(i32 a, i32 b, bool *out)
{
  *out = a > b;
  return NULL;
}

static inline const char *ldki_script_op_i32_greater_equal(
    i32 a, i32 b, bool *out)
{
  *out = a >= b;
  return NULL;
}

static inline const char *ldki_script_op_u32_equal(u32 a, u32 b, bool *out)
{
  *out = a == b;
  return NULL;
}

static inline const char *ldki_script_op_u32_not_equal(u32 a, u32 b, bool *out)
{
  *out = a != b;
  return NULL;
}

static inline const char *ldki_script_op_u32_less(u32 a, u32 b, bool *out)
{
  *out = a < b;
  return NULL;
}

static inline const char *ldki_script_op_u32_less_equal(u32 a, u32 b, bool *out)
{
  *out = a <= b;
  return NULL;
}

static inline const char *ldki_script_op_u32_greater(u32 a, u32 b, bool *out)
{
  *out = a > b;
  return NULL;
}

static inline const char *ldki_script_op_u32_greater_equal(
    u32 a, u32 b, bool *out)
{
  *out = a >= b;
  return NULL;
}

static inline const char *ldki_script_op_u64_equal(u64 a, u64 b, bool *out)
{
  *out = a == b;
  return NULL;
}

static inline const char *ldki_script_op_u64_not_equal(u64 a, u64 b, bool *out)
{
  *out = a != b;
  return NULL;
}

static inline const char *ldki_script_op_u64_less(u64 a, u64 b, bool *out)
{
  *out = a < b;
  return NULL;
}

static inline const char *ldki_script_op_u64_less_equal(u64 a, u64 b, bool *out)
{
  *out = a <= b;
  return NULL;
}

static inline const char *ldki_script_op_u64_greater(u64 a, u64 b, bool *out)
{
  *out = a > b;
  return NULL;
}

static inline const char *ldki_script_op_u64_greater_equal(
    u64 a, u64 b, bool *out)
{
  *out = a >= b;
  return NULL;
}

static inline const char *ldki_script_op_bool_and(bool a, bool b, bool *out)
{
  *out = a && b;
  return NULL;
}

static inline const char *ldki_script_op_bool_or(bool a, bool b, bool *out)
{
  *out = a || b;
  return NULL;
}

static inline const char *ldki_script_op_bool_xor(bool a, bool b, bool *out)
{
  *out = a != b;
  return NULL;
}

static inline const char *ldki_script_op_bool_equal(bool a, bool b, bool *out)
{
  *out = a == b;
  return NULL;
}

static inline const char *ldki_script_op_bool_not(bool a, bool *out)
{
  *out = !a;
  return NULL;
}

static inline const char *ldki_script_op_entity_equal(
    LDKEntity a, LDKEntity b, bool *out)
{
  *out = a.index == b.index && a.version == b.version;
  return NULL;
}

static inline const char *ldki_script_op_i32_to_float(i32 a, float *out)
{
  return ldki_script_op_float_result((float)a, out);
}

static inline const char *ldki_script_op_u32_to_float(u32 a, float *out)
{
  return ldki_script_op_float_result((float)a, out);
}

static inline const char *ldki_script_op_u64_to_float(u64 a, float *out)
{
  return ldki_script_op_float_result((float)a, out);
}

#undef LDKI_SCRIPT_OVERFLOW
#undef LDKI_SCRIPT_DIVISION_BY_ZERO

#endif /* LDK_SCRIPT_OPERATORS_H */
