/**
 * # Native function reflection
 * Metadata and typed invocation of functions exposed by Comet.
 */
#ifndef LDK_FUNCTION_H
#define LDK_FUNCTION_H

#include <ldk_common.h>
#include <ldk_asset.h>
#include <module/ldk_entity.h>
#include <stdx/stdx_math.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LDK_FUNCTION_PARAMETER_CAPACITY 16u
#define LDK_FUNCTION_OUTPUT_CAPACITY 4u /* return (even void) + up to three out parameters */
#define LDK_FUNCTION_ARRAY_CAPACITY 8u
#define LDK_FUNCTION_NAME_CAPACITY 128u
#define LDK_FUNCTION_STRING_CAPACITY (LDK_ASSET_PATH_MAX_LENGTH + 1u)

typedef enum LDKFunctionType
{
  LDK_FUNCTION_VOID,
  LDK_FUNCTION_FLOAT,
  LDK_FUNCTION_BOOL,
  LDK_FUNCTION_U32,
  LDK_FUNCTION_ENTITY,
  LDK_FUNCTION_VEC3,
  LDK_FUNCTION_PREFAB,
  LDK_FUNCTION_STRING,
  LDK_FUNCTION_I32,
  LDK_FUNCTION_VEC2,
  LDK_FUNCTION_VEC4,
  LDK_FUNCTION_QUAT,
  LDK_FUNCTION_QUATDUAL,
  LDK_FUNCTION_MAT2,
  LDK_FUNCTION_MAT3,
  LDK_FUNCTION_MAT4,
  LDK_FUNCTION_FLOAT_ARRAY,
  LDK_FUNCTION_QUAT_ARRAY,
  LDK_FUNCTION_U64
} LDKFunctionType;

typedef struct LDKFunctionFloatArray
{
  u32 count;
  float values[LDK_FUNCTION_ARRAY_CAPACITY];
} LDKFunctionFloatArray;

typedef struct LDKFunctionQuatArray
{
  u32 count;
  Quat values[LDK_FUNCTION_ARRAY_CAPACITY];
} LDKFunctionQuatArray;

typedef struct LDKFunctionValue
{
  LDKFunctionType type;
  union
  {
    float f32;
    bool boolean;
    u32 uint32;
    u64 uint64;
    LDKEntity entity;
    Vec3 vec3;
    i32 int32;
    Vec2 vec2;
    Vec4 vec4;
    Quat quat;
    QuatDual quatdual;
    Mat2 mat2;
    Mat3 mat3;
    Mat4 mat4;
    LDKFunctionFloatArray float_array;
    LDKFunctionQuatArray quat_array;
    LDKAssetPrefab prefab;
    char string[LDK_FUNCTION_STRING_CAPACITY];
  };
} LDKFunctionValue;

typedef struct LDKFunctionParameter
{
  const char *name;
  LDKFunctionType type;
} LDKFunctionParameter;

/** Generated invoker writes slot 0 (return) and output_count additional slots. */
typedef bool (*LDKFunctionInvokeFn)(const LDKFunctionValue *args,
    LDKFunctionValue *out);

typedef struct LDKFunctionMeta
{
  const char *name;
  u32 signature;
  bool pure;
  LDKFunctionType return_type;
  u32 parameter_count;
  LDKFunctionParameter parameters[LDK_FUNCTION_PARAMETER_CAPACITY];
  LDKFunctionInvokeFn invoke;
  u32 output_count; /* additional out parameters, after the return slot */
  LDKFunctionParameter outputs[LDK_FUNCTION_OUTPUT_CAPACITY - 1u];
  const char *category; /* Editor grouping; not part of the call signature. */
} LDKFunctionMeta;

/** Catalog entries are borrowed until the next game DLL unload. */
LDK_API u32 ldk_function_metadata_count(void);
LDK_API const LDKFunctionMeta *ldk_function_metadata_get(u32 index);
LDK_API const LDKFunctionMeta *ldk_function_metadata_find(const char *name);
LDK_API bool ldk_function_invoke(const LDKFunctionMeta *meta,
    const LDKFunctionValue *args, u32 count, LDKFunctionValue *out);

/** Output slot 0 is the C return, including void. Additional slots follow. */
LDK_API bool ldk_function_invoke_outputs(const LDKFunctionMeta *meta,
    const LDKFunctionValue *args, u32 count, LDKFunctionValue *out, u32 capacity);

LDK_API u32 ldk_engine_function_metadata_count(void);
LDK_API const LDKFunctionMeta *ldk_engine_function_metadata_get(u32 index);

#ifdef __cplusplus
}
#endif
#endif // LDK_FUNCTION_H
