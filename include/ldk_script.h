/**
 * # Scene scripts
 * Minimal serializable graph and native runtime for scene scripts.
 */
#ifndef LDK_SCRIPT_H
#define LDK_SCRIPT_H

#include <ldk_common.h>
#include <ldk_asset.h>
#include <ldk_function.h>
#include <editor/ldk_component_metadata.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LDK_SCRIPT_TML_VERSION 7u
#define LDK_SCRIPT_VARIABLE_NAME_CAPACITY 64u
#define LDK_SCRIPT_LITERAL_CAPACITY 96u

typedef enum LDKScriptNodeKind
{
  LDK_SCRIPT_NODE_SCENE_START,
  LDK_SCRIPT_NODE_FLOAT,
  LDK_SCRIPT_NODE_ADD,
  LDK_SCRIPT_NODE_PRINT,
  LDK_SCRIPT_NODE_FUNCTION,
  LDK_SCRIPT_NODE_STRING,
  LDK_SCRIPT_NODE_SUBTRACT,
  LDK_SCRIPT_NODE_MULTIPLY,
  LDK_SCRIPT_NODE_DIVIDE,
  LDK_SCRIPT_NODE_MODULO,
  LDK_SCRIPT_NODE_NEGATE,
  LDK_SCRIPT_NODE_I32_ADD,
  LDK_SCRIPT_NODE_I32_SUBTRACT,
  LDK_SCRIPT_NODE_I32_MULTIPLY,
  LDK_SCRIPT_NODE_I32_DIVIDE,
  LDK_SCRIPT_NODE_I32_MODULO,
  LDK_SCRIPT_NODE_U32_ADD,
  LDK_SCRIPT_NODE_U32_SUBTRACT,
  LDK_SCRIPT_NODE_U32_MULTIPLY,
  LDK_SCRIPT_NODE_U32_DIVIDE,
  LDK_SCRIPT_NODE_U32_MODULO,
  LDK_SCRIPT_NODE_U64_ADD,
  LDK_SCRIPT_NODE_U64_SUBTRACT,
  LDK_SCRIPT_NODE_U64_MULTIPLY,
  LDK_SCRIPT_NODE_U64_DIVIDE,
  LDK_SCRIPT_NODE_U64_MODULO,
  LDK_SCRIPT_NODE_FLOAT_EQUAL,
  LDK_SCRIPT_NODE_FLOAT_NOT_EQUAL,
  LDK_SCRIPT_NODE_FLOAT_LESS,
  LDK_SCRIPT_NODE_FLOAT_LESS_EQUAL,
  LDK_SCRIPT_NODE_FLOAT_GREATER,
  LDK_SCRIPT_NODE_FLOAT_GREATER_EQUAL,
  LDK_SCRIPT_NODE_I32_EQUAL,
  LDK_SCRIPT_NODE_I32_NOT_EQUAL,
  LDK_SCRIPT_NODE_I32_LESS,
  LDK_SCRIPT_NODE_I32_LESS_EQUAL,
  LDK_SCRIPT_NODE_I32_GREATER,
  LDK_SCRIPT_NODE_I32_GREATER_EQUAL,
  LDK_SCRIPT_NODE_U32_EQUAL,
  LDK_SCRIPT_NODE_U32_NOT_EQUAL,
  LDK_SCRIPT_NODE_U32_LESS,
  LDK_SCRIPT_NODE_U32_LESS_EQUAL,
  LDK_SCRIPT_NODE_U32_GREATER,
  LDK_SCRIPT_NODE_U32_GREATER_EQUAL,
  LDK_SCRIPT_NODE_U64_EQUAL,
  LDK_SCRIPT_NODE_U64_NOT_EQUAL,
  LDK_SCRIPT_NODE_U64_LESS,
  LDK_SCRIPT_NODE_U64_LESS_EQUAL,
  LDK_SCRIPT_NODE_U64_GREATER,
  LDK_SCRIPT_NODE_U64_GREATER_EQUAL,
  LDK_SCRIPT_NODE_AND,
  LDK_SCRIPT_NODE_OR,
  LDK_SCRIPT_NODE_XOR,
  LDK_SCRIPT_NODE_BOOL_EQUAL,
  LDK_SCRIPT_NODE_NOT,
  LDK_SCRIPT_NODE_ENTITY_EQUAL,
  LDK_SCRIPT_NODE_I32_TO_FLOAT,
  LDK_SCRIPT_NODE_U32_TO_FLOAT,
  LDK_SCRIPT_NODE_U64_TO_FLOAT,
  LDK_SCRIPT_NODE_BRANCH,
  LDK_SCRIPT_NODE_FOR_RANGE,
  LDK_SCRIPT_NODE_FOR_EACH_ENTITY,
  LDK_SCRIPT_NODE_FOR_EACH_COMPONENT,
  LDK_SCRIPT_NODE_VARIABLE_GET,
  LDK_SCRIPT_NODE_VARIABLE_SET,
  LDK_SCRIPT_NODE_ON_EVENT,
  LDK_SCRIPT_NODE_TRIGGER_EVENT,
  LDK_SCRIPT_NODE_COUNT
} LDKScriptNodeKind;

typedef enum LDKScriptPin
{
  LDK_SCRIPT_PIN_EXEC_IN = 1,
  LDK_SCRIPT_PIN_EXEC_OUT,
  LDK_SCRIPT_PIN_FLOAT_A,
  LDK_SCRIPT_PIN_FLOAT_B,
  LDK_SCRIPT_PIN_FLOAT_OUT,
  LDK_SCRIPT_PIN_STRING_OUT = 6,
  LDK_SCRIPT_PIN_EXEC_BODY = 7,
  LDK_SCRIPT_PIN_EXEC_FALSE = 8,
  LDK_SCRIPT_PIN_FUNCTION_ARGUMENT = 16,
  LDK_SCRIPT_PIN_FUNCTION_RESULT = 32,
  LDK_SCRIPT_PIN_EXTRA_ARGUMENT = 64,
  LDK_SCRIPT_PIN_EVENT_ARGUMENT = 96
} LDKScriptPin;

typedef struct LDKScriptNode
{
  u32 id;
  LDKScriptNodeKind kind;
  float x, y;
  float value;
  char function[LDK_FUNCTION_NAME_CAPACITY];
  u32 signature;
  char string[LDK_FUNCTION_STRING_CAPACITY]; /* string node or the single reflected string argument */
  char literals[LDK_FUNCTION_PARAMETER_CAPACITY][LDK_SCRIPT_LITERAL_CAPACITY];
  char float_array[LDK_FUNCTION_STRING_CAPACITY];
  char quat_array[LDK_FUNCTION_STRING_CAPACITY];
  u32 variable_id;
  LDKTypeRef variable_type;
  u32 input_count; /* zero means the original binary signature */
} LDKScriptNode;

typedef struct LDKScriptLink
{
  u32 id;
  u32 from_node, from_pin;
  u32 to_node, to_pin;
} LDKScriptLink;

typedef struct LDKScriptVariable
{
  u32 id;
  LDKTypeRef type;
  char name[LDK_SCRIPT_VARIABLE_NAME_CAPACITY];
  char initial[LDK_FUNCTION_STRING_CAPACITY];
} LDKScriptVariable;

/** Owning graph. Zero-initialize before use; clear when finished.
 * Do not shallow-copy. Reserve before writing elements, then update counts. */
typedef struct LDKScript
{
  LDKScriptNode *nodes;
  LDKScriptLink *links;
  LDKScriptVariable *variables;
  u32 node_count, link_count, variable_count;
  u32 node_capacity, link_capacity, variable_capacity;
} LDKScript;

typedef struct LDKScriptResult
{
  char error[256];
} LDKScriptResult;

/** Classification of dynamically reflected callables, not a second type system. */
typedef enum LDKScriptCallableKind
{
  LDK_SCRIPT_CALLABLE_NATIVE,
  LDK_SCRIPT_CALLABLE_COMPONENT_GET,
  LDK_SCRIPT_CALLABLE_COMPONENT_SET,
  LDK_SCRIPT_CALLABLE_SYSTEM_GET,
  LDK_SCRIPT_CALLABLE_SYSTEM_SET,
  LDK_SCRIPT_CALLABLE_ASSET_PATH
} LDKScriptCallableKind;

LDK_API LDKScriptCallableKind ldk_script_callable_kind(const LDKFunctionMeta *meta);
LDK_API const LDKComponentFieldMeta *ldk_script_callable_field(const LDKFunctionMeta *meta);
/** Reflected owner name, borrowed with the callable metadata. */
LDK_API const char *ldk_script_callable_owner(const LDKFunctionMeta *meta);
/** Returns zero for non-variadic operators. Binary is the default. */
LDK_API u32 ldk_script_node_variadic_count(const LDKScriptNode *node);
LDK_API u32 ldk_script_variadic_pin(u32 index);

/** Script catalog: native functions plus reflected property access and conversions.
 * Entries are borrowed until game metadata is unloaded. */
LDK_API u32 ldk_script_callable_count(void);
LDK_API const LDKFunctionMeta *ldk_script_callable_get(u32 index);
LDK_API const LDKFunctionMeta *ldk_script_callable_find(const char *name);
/** Enum-backed property setters currently use symbolic String inputs.
 * Returns the existing Comet enum metadata for the corresponding input. */
LDK_API const LDKEnumMeta *ldk_script_callable_input_enum(const LDKFunctionMeta *meta, u32 parameter);
/** Resolve a reflected function by name and verify its saved signature. */
LDK_API const LDKFunctionMeta *ldk_script_node_function(const LDKScriptNode *node);
/** Resolve the reflected event selected in an OnEvent or Trigger Event node. */
LDK_API const LDKFunctionMeta *ldk_script_node_event(const LDKScriptNode *node);
/** Execution pins have type LDK_FIELD_VOID; false means unknown pin. */
LDK_API bool ldk_script_node_pin_type(const LDKScriptNode *node, u32 pin,
    bool output, LDKTypeRef *type);
/** Names and pins of additional intrinsic nodes; NULL for legacy/native nodes. */
LDK_API const char *ldk_script_builtin_name(LDKScriptNodeKind kind);
LDK_API const char *ldk_script_builtin_pin_name(LDKScriptNodeKind kind, u32 pin, bool output);
/** True for reflected asset handles supported by script variables. */
LDK_API bool ldk_script_type_is_asset(LDKTypeRef type);
/** Types supported by the current script value storage, excluding execution. */
LDK_API u32 ldk_script_variable_type_count(void);
LDK_API LDKTypeRef ldk_script_variable_type_get(u32 index);
/** Default text for inline-editable scalar/vector types; NULL for link-only types. */
LDK_API const char *ldk_script_literal_default(LDKTypeRef type);
/** Parse a scalar/vector literal, or a string, without exposing pointers. */
LDK_API bool ldk_script_literal_parse(LDKTypeRef type, const char *text, LDKFunctionValue *out);
/** Format an editable scalar/vector/string using the shared value codec. */
LDK_API bool ldk_script_literal_format(const LDKFunctionValue *value, char *out, size_t capacity);
/* Value-based adapters for native asset operations requiring pointer contexts
 * or returning borrowed data. Assets remain manager-owned. */
//@function category=Mesh string=path
LDK_API LDKAssetMesh ldk_script_mesh_load(const char *path);
//@function category=Material string=path
LDK_API LDKAssetMaterial ldk_script_material_load(const char *path);
//@function category=Skybox string=path
LDK_API LDKAssetSkybox ldk_script_skybox_load(const char *path);
//@function category=Material
LDK_API bool ldk_script_material_is_alive(LDKAssetMaterial asset);
//@function category=Skybox
LDK_API bool ldk_script_skybox_is_alive(LDKAssetSkybox asset);
//@function category=Audio
LDK_API bool ldk_script_audio_play(LDKAssetAudio asset);
//@function category=Image out
LDK_API bool ldk_script_image_size(LDKAssetImage asset, u32 *width, u32 *height);
//@function category=TextureAtlas
LDK_API u32 ldk_script_atlas_region_count(LDKAssetTextureAtlas asset);
//@function category=TextureAtlas
LDK_API LDKAssetImage ldk_script_atlas_image(LDKAssetTextureAtlas asset);

/* Entity-based adapters preserve component-specific native setters. */
//@function category=ECS string=name
LDK_API u32 ldk_script_component_type_find(const char *name);
//@function category=Scene
LDK_API bool ldk_script_scene_ambient_set(u32 sky_color, u32 ground_color, float intensity);
//@function category=Scene
LDK_API bool ldk_script_scene_fog_set(bool enabled, u32 color, float density, float start);
//@function category=Mesh
LDK_API bool ldk_script_mesh_material_set(LDKEntity entity, u32 slot, LDKAssetMaterial asset);
//@function category=Particles
LDK_API bool ldk_script_particle_play(LDKEntity entity);
//@function category=Particles
LDK_API bool ldk_script_particle_restart(LDKEntity entity);
//@function category=Particles
LDK_API bool ldk_script_particle_stop(LDKEntity entity);
//@function category=Particles
LDK_API bool ldk_script_particle_emit_bursts(LDKEntity entity, u32 count);
//@function category=Particles
LDK_API bool ldk_script_particle_emit_for(LDKEntity entity, float seconds);
//@function category=Particles
LDK_API bool ldk_script_particle_clear(LDKEntity entity);

/** Grow storage without changing counts. Existing elements remain valid by
 * index, not by address. On failure the graph still owns all allocated storage. */
LDK_API bool ldk_script_reserve(LDKScript *script, u32 nodes, u32 links, u32 variables);
/** Free owned storage and zero the graph. */
LDK_API void ldk_script_clear(LDKScript *script);
/** Replace a zero-initialized or owned destination with an independent copy.
 * On failure the destination is unchanged. */
LDK_API bool ldk_script_copy(LDKScript *out, const LDKScript *script);
/** Validate structure, pin directions/types, single input sources and cycles. */
LDK_API bool ldk_script_validate(const LDKScript *script, LDKScriptResult *result);
/** Parse TML into a zero-initialized or owned graph. On failure, out is unchanged. */
LDK_API bool ldk_script_from_tml(const char *text, LDKScript *out, LDKScriptResult *result);
/** Load through the engine Asset Source, including packaged assets. Out must be zero-initialized or owned. */
LDK_API bool ldk_script_load(const char *path, LDKScript *out, LDKScriptResult *result);
#ifdef LDK_EDITOR
/** Save a validated graph to a loose file. */
LDK_API bool ldk_script_save_file(const char *path, const LDKScript *script, LDKScriptResult *result);
#endif
/** Persistent scene instance. Owns the graph and its current variables.
 * Borrowed metadata must remain valid until instance destruction. */
typedef struct LDKScriptInstance LDKScriptInstance;
struct LDKTypedEvent;
LDK_API LDKScriptInstance *ldk_script_instance_create(const LDKScript *script,
    LDKScriptResult *result);
LDK_API void ldk_script_instance_destroy(LDKScriptInstance *instance);
LDK_API bool ldk_script_instance_start(LDKScriptInstance *instance, LDKScriptResult *result);
/** Deliver a queued, emittable event. Lifecycle hooks are engine-owned. */
LDK_API bool ldk_script_instance_event(LDKScriptInstance *instance,
    const struct LDKTypedEvent *event, LDKScriptResult *result);

/** Execute all Scene.Start entry points in deterministic graph order. */
LDK_API bool ldk_script_scene_start(const LDKScript *script, LDKScriptResult *result);
/** Install a private graph snapshot for a Play session, identified by asset
 * reference. Matching scene starts use this snapshot instead of Asset Source.
 * Call before starting gameplay. The caller retains ownership of script.
 * The snapshot is released on game stop or explicitly by the caller. */
LDK_API bool ldk_script_play_override_set(const char *reference,
    const LDKScript *script, LDKScriptResult *result);
LDK_API void ldk_script_play_override_clear(void);
/** Start the script referenced by the active scene; empty reference is valid. */
LDK_API bool ldk_script_current_scene_start(void);
LDK_API void ldk_script_current_scene_stop(void);
#ifdef LDK_EDITOR
/** Runtime feedback is read-only and available for the active script asset.
 * State is sticky for errors, and recent execution is measured in ticks. */
typedef enum LDKScriptDebugState
{
  LDK_SCRIPT_DEBUG_NONE,
  LDK_SCRIPT_DEBUG_EXECUTED,
  LDK_SCRIPT_DEBUG_ERROR,
} LDKScriptDebugState;
LDK_API bool ldk_script_scene_debug_info(const char *reference, bool *from_snapshot);
LDK_API LDKScriptDebugState ldk_script_scene_debug_node(u32 node_id);
#endif

#ifdef __cplusplus
}
#endif
#endif // LDK_SCRIPT_H
