/**
 * # Native function reflection
 * Metadata and typed invocation of functions exposed by Comet.
 */
#ifndef LDK_FUNCTION_H
#define LDK_FUNCTION_H

#include <ldk_common.h>
#include <ldk_type.h>
#include <ldk_function_arrays.h>
#include <ldk_asset.h>
#include <module/ldk_entity.h>
#include <stdx/stdx_math.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LDK_FUNCTION_PARAMETER_CAPACITY 16u
#define LDK_FUNCTION_OUTPUT_CAPACITY 5u /* return (even void) + up to four out parameters */
#define LDK_FUNCTION_NAME_CAPACITY 128u
/* Fixed authoring buffers only. Runtime strings are borrowed pointers. */
#define LDK_FUNCTION_STRING_CAPACITY (LDK_ASSET_PATH_MAX_LENGTH + 1u)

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
  LDKTypeRef type;
  union
  {
    float f32;
    bool boolean;
    u32 uint32;
    u64 uint64; /* Also the opaque token for LDK_FIELD_COLLECTION. */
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
#define X(type, kind, member, array) \
    struct { u32 count; type values[LDK_FUNCTION_ARRAY_CAPACITY]; } array;
    LDK_FUNCTION_EXTRA_ARRAY_TYPES(X)
#undef X
    LDKAssetPrefab prefab;
    LDKAssetFont font;
    LDKAssetTextureAtlas atlas;
    LDKAssetImage image;
    LDKAssetAudio audio;
    LDKAssetKeyframeAnimation animation;
    LDKAssetMesh mesh;
    LDKAssetMaterial material;
    LDKAssetSkybox skybox;
    const char *string; /* Immutable, NUL-terminated. Copy to retain. */
  };
} LDKFunctionValue;

typedef struct LDKFunctionParameter
{
  const char *name;
  LDKTypeRef type;
} LDKFunctionParameter;

/** Generated invoker writes slot 0 (return) and output_count additional slots. */
typedef bool (*LDKFunctionInvokeFn)(const LDKFunctionValue *args,
    LDKFunctionValue *out);

typedef struct LDKFunctionMeta
{
  const char *name;
  u32 signature;
  bool pure;
  LDKTypeRef return_type;
  u32 parameter_count;
  LDKFunctionParameter parameters[LDK_FUNCTION_PARAMETER_CAPACITY];
  LDKFunctionInvokeFn invoke;
  u32 output_count; /* additional out parameters, after the return slot */
  LDKFunctionParameter outputs[LDK_FUNCTION_OUTPUT_CAPACITY - 1u];
  const char *category; /* Editor grouping; not part of the call signature. */
  bool event; /* Event schema; parameters describe the notification. */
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

/** Stable names for engine-owned scene lifecycle events. */
#define LDK_EVENT_SCENE_START_NAME "Scene.Start"
#define LDK_EVENT_SCENE_UPDATE_NAME "Scene.Update"
#define LDK_EVENT_SCENE_STOP_NAME "Scene.Stop"
#define LDK_EVENT_SCENE_UI_NAME "Scene.UI"
/* Instance-owned notification; cannot be emitted by the global event queue. */
#define LDK_EVENT_TIMER_ELAPSED_NAME "Timer.Elapsed"

/** Event declarations share the native parameter metadata and type identities.
 * Bool-returning events have emitters; void-returning events are receive-only. */
LDK_API bool ldk_event_metadata_can_emit(const LDKFunctionMeta *meta);
LDK_API u32 ldk_event_metadata_count(void);
LDK_API const LDKFunctionMeta *ldk_event_metadata_get(u32 index);
LDK_API const LDKFunctionMeta *ldk_event_metadata_find(const char *name);

LDK_API u32 ldk_engine_function_metadata_count(void);
LDK_API const LDKFunctionMeta *ldk_engine_function_metadata_get(u32 index);

#ifdef __cplusplus
}
#endif
#endif // LDK_FUNCTION_H
