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

#define LDK_SCRIPT_TML_VERSION 14u
#define LDK_SCRIPT_VARIABLE_NAME_CAPACITY 64u
#define LDK_SCRIPT_LITERAL_CAPACITY 288u
#define LDK_SCRIPT_SPLIT_PIN_CAPACITY 128u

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
  LDK_SCRIPT_NODE_ARRAY_CREATE,
  LDK_SCRIPT_NODE_ARRAY_DESTROY,
  LDK_SCRIPT_NODE_ARRAY_IS_ALIVE,
  LDK_SCRIPT_NODE_ARRAY_COUNT,
  LDK_SCRIPT_NODE_ARRAY_CLEAR,
  LDK_SCRIPT_NODE_ARRAY_ADD,
  LDK_SCRIPT_NODE_ARRAY_INSERT,
  LDK_SCRIPT_NODE_ARRAY_REMOVE,
  LDK_SCRIPT_NODE_ARRAY_GET,
  LDK_SCRIPT_NODE_ARRAY_SET,
  LDK_SCRIPT_NODE_ARRAY_FOR_EACH,
  LDK_SCRIPT_NODE_UI_WINDOW,
  LDK_SCRIPT_NODE_UI_HORIZONTAL,
  LDK_SCRIPT_NODE_UI_VERTICAL,
  LDK_SCRIPT_NODE_UI_PANEL,
  LDK_SCRIPT_NODE_UI_SCROLLVIEW,
  LDK_SCRIPT_NODE_UI_FONT,
  LDK_SCRIPT_NODE_UI_TEXT_COLOR,
  LDK_SCRIPT_NODE_UI_COMBO,
  LDK_SCRIPT_NODE_SEQUENCE,
  LDK_SCRIPT_NODE_LOCAL_ENTRY,
  LDK_SCRIPT_NODE_LOCAL_RETURN,
  LDK_SCRIPT_NODE_LOCAL_CALL,
  LDK_SCRIPT_NODE_COUNT
} LDKScriptNodeKind;

#define LDK_SCRIPT_SEQUENCE_CAPACITY 16u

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
  LDK_SCRIPT_PIN_ARRAY_AUX = 9, /* Get: Success; For Each: Index. */
  LDK_SCRIPT_PIN_FUNCTION_ARGUMENT = 16,
  LDK_SCRIPT_PIN_FUNCTION_RESULT = 32,
  LDK_SCRIPT_PIN_EXTRA_ARGUMENT = 64,
  LDK_SCRIPT_PIN_EVENT_ARGUMENT = 96,
  LDK_SCRIPT_PIN_SEQUENCE_FIRST = 128
} LDKScriptPin;

typedef struct LDKScriptFunctionPort
{
  char name[LDK_SCRIPT_VARIABLE_NAME_CAPACITY];
  LDKTypeRef type;
} LDKScriptFunctionPort;

typedef struct LDKScriptFunction
{
  u32 id;
  char name[LDK_SCRIPT_VARIABLE_NAME_CAPACITY];
  u32 input_count, output_count;
  bool is_public, is_final;
  char import_reference[LDK_ASSET_PATH_MAX_LENGTH + 1u];
  u32 import_function_id; /* Nonzero for a reference to another script. */
  LDKScriptFunctionPort inputs[LDK_FUNCTION_PARAMETER_CAPACITY];
  LDKScriptFunctionPort outputs[LDK_FUNCTION_OUTPUT_CAPACITY];
} LDKScriptFunction;

typedef struct LDKScriptNode
{
  u32 id;
  LDKScriptNodeKind kind;
  float x, y;
  float value;
  char function[LDK_FUNCTION_NAME_CAPACITY];
  u32 signature;
  char string[LDK_FUNCTION_STRING_CAPACITY]; /* String constant node only. */
  char literals[LDK_FUNCTION_PARAMETER_CAPACITY][LDK_SCRIPT_LITERAL_CAPACITY]; /* indexed by input pin */
  u32 variable_id;
  LDKTypeRef variable_type; /* Also configured collection type on Array nodes. */
  u32 input_count; /* zero means the original binary signature */
  u32 sequence_count; /* Zero means two ordered execution outputs. */
  u32 function_id; /* Owner layer: zero is the main graph. */
  u32 callee_id; /* LocalCall only. */
  /* Derived from the function declaration, not serialized. Allows existing
   * context-free pin APIs to handle local nodes without a global catalog. */
  u32 local_input_count, local_output_count;
  LDKTypeRef local_inputs[LDK_FUNCTION_PARAMETER_CAPACITY];
  LDKTypeRef local_outputs[LDK_FUNCTION_OUTPUT_CAPACITY];
  u32 editor_group; /* Optional presentation-only group ID. */
  u8 split_pins[LDK_SCRIPT_SPLIT_PIN_CAPACITY]; /* Root bit 0, child bits 1..4. */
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
  u32 function_id; /* Private persistent variable; zero is script scope. */
  char initial[LDK_FUNCTION_STRING_CAPACITY]; /* Empty for Entity; bound by the scene. */
} LDKScriptVariable;

typedef struct LDKScriptGroup
{
  u32 id;
  bool folded;
  char title[128];
  char description[512];
} LDKScriptGroup;

/** Owning graph. Zero-initialize before use; clear when finished.
 * Do not shallow-copy. Reserve before writing elements, then update counts. */
typedef struct LDKScript
{
  LDKScriptNode *nodes;
  LDKScriptLink *links;
  LDKScriptVariable *variables;
  u32 node_count, link_count, variable_count;
  u32 node_capacity, link_capacity, variable_capacity;
  LDKScriptGroup *groups;
  u32 group_count, group_capacity;
  LDKScriptFunction *functions;
  u32 function_count, function_capacity;
  u32 editor_next_id; /* High-water mark; optional in existing script files. */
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
/** Compound pin paths are stable IDs derived from the native root pin.
 * Expanded parents are presentation rows, not connectable endpoints.
 * Pin type queries also work for hidden children; use pin_visible to test
 * whether a row is exposed. Callers must disconnect a pin and its descendants
 * before changing its expansion state; graph validation enforces this. */
LDK_API u32 ldk_script_pin_root(u32 pin);
LDK_API u32 ldk_script_pin_child(u32 pin, u32 index);
LDK_API u32 ldk_script_type_member_count(LDKTypeRef type);
LDK_API const char *ldk_script_type_member_name(LDKTypeRef type, u32 index);
LDK_API bool ldk_script_node_pin_expanded(const LDKScriptNode *node, u32 pin);
LDK_API bool ldk_script_node_pin_visible(const LDKScriptNode *node, u32 pin, bool output);
LDK_API bool ldk_script_node_pin_expand(LDKScriptNode *node, u32 pin, bool output, bool expand);
/** Read or replace a member within an existing root value. */
LDK_API bool ldk_script_pin_value_get(const LDKFunctionValue *root, u32 pin, LDKFunctionValue *out);
LDK_API bool ldk_script_pin_value_set(LDKFunctionValue *root, u32 pin, const LDKFunctionValue *value);
/** Map a data input pin or one of its members to the root literals[] slot.
 * This decodes the pin layout. Check pin existence with ldk_script_node_pin_type. */
LDK_API u32 ldk_script_node_input_index(const LDKScriptNode *node, u32 pin);
/** Resolve a zero-based literals[] index to its input type. */
LDK_API bool ldk_script_node_input_type(const LDKScriptNode *node, u32 index,
    LDKTypeRef *type);
/** Names and pins of additional intrinsic nodes; NULL for legacy/native nodes. */
LDK_API const char *ldk_script_builtin_name(LDKScriptNodeKind kind);
LDK_API const char *ldk_script_builtin_pin_name(LDKScriptNodeKind kind, u32 pin, bool output);
/** True for reflected asset handles supported by script variables. */
LDK_API bool ldk_script_type_is_asset(LDKTypeRef type);
/** Dynamic arrays are script-owned, homogeneous and reference-semantic.
 * Their tokens are not serializable values and do not own contained assets.
 * A variable starts with a null token; Create Array allocates storage.
 * For Each visits a snapshot in index order; Get reports Success separately.
 * Each array is limited to 1,048,576 elements and 64 MiB of backing storage.
 * Nested arrays are not supported. The existing native fixed arrays are unchanged. */
LDK_API bool ldk_script_node_is_collection(LDKScriptNodeKind kind);
LDK_API bool ldk_script_node_is_ui(LDKScriptNodeKind kind);
LDK_API u32 ldk_script_collection_element_type_count(void);
LDK_API LDKTypeRef ldk_script_collection_element_type_get(u32 index);
/** Types supported by the current script value storage, excluding execution. */
LDK_API u32 ldk_script_variable_type_count(void);
LDK_API LDKTypeRef ldk_script_variable_type_get(u32 index);
/** Default text for editable value types; NULL for types without a literal codec. */
/* NULL inherits the type default. An empty string allows a null reference. */
LDK_API const char *ldk_script_function_input_default(const LDKFunctionMeta *meta, u32 index);
LDK_API const char *ldk_script_literal_default(LDKTypeRef type);
/** String results borrow text. Keep it alive while using the value. */
LDK_API bool ldk_script_literal_parse(LDKTypeRef type, const char *text, LDKFunctionValue *out);
/** Format an editable value using the shared value codec. */
LDK_API bool ldk_script_literal_format(const LDKFunctionValue *value, char *out, size_t capacity);
/* Value-based adapters for native asset operations requiring pointer contexts
 * or returning borrowed data. Assets remain manager-owned. */
//@node category=Mesh
LDK_API LDKAssetMesh ldk_script_mesh_load(const char *path);
//@node category=Material
LDK_API LDKAssetMaterial ldk_script_material_load(const char *path);
//@node category=Skybox
LDK_API LDKAssetSkybox ldk_script_skybox_load(const char *path);
//@node category=Material
LDK_API bool ldk_script_material_is_alive(LDKAssetMaterial asset);
//@node category=Skybox
LDK_API bool ldk_script_skybox_is_alive(LDKAssetSkybox asset);
//@node category=Audio
LDK_API bool ldk_script_audio_play(LDKAssetAudio asset);
//@node category=Image output=width,height
LDK_API bool ldk_script_image_size(LDKAssetImage asset, u32 *width, u32 *height);
//@node category=TextureAtlas
LDK_API u32 ldk_script_atlas_region_count(LDKAssetTextureAtlas asset);
//@node category=TextureAtlas
LDK_API LDKAssetImage ldk_script_atlas_image(LDKAssetTextureAtlas asset);
/* Regions are addressed by stable IDs (0 is invalid). Names are case-sensitive.
 * Rect is (x,y,width,height) in pixels; pivot is fractional. UV is (left,top,right,bottom). */
//@node category=TextureAtlas
LDK_API u64 ldk_script_atlas_region_id(LDKAssetTextureAtlas asset, u32 index);
//@node category=TextureAtlas
LDK_API u64 ldk_script_atlas_region_find(LDKAssetTextureAtlas asset, const char *name);
//@node category=TextureAtlas output=rect,pivot
LDK_API bool ldk_script_atlas_region_info(LDKAssetTextureAtlas asset, u64 region, Vec4 *rect, Vec2 *pivot);
//@node category=TextureAtlas output=uv
LDK_API bool ldk_script_atlas_region_uv(LDKAssetTextureAtlas asset, u64 region, Vec4 *uv);

/* Entity-based adapters preserve component-specific native setters. */
//@node category=ECS
LDK_API u32 ldk_script_component_type_find(const char *name);
/* Catalog queries return UINT32_MAX or an empty string when unavailable.
 * Scene load results report acceptance of the deferred request. */
//@node category=Scene
LDK_API u32 ldk_script_scene_count(void);
//@node category=Scene
LDK_API u32 ldk_script_scene_current(void);
//@node category=Scene
LDK_API const char *ldk_script_scene_current_path(void);
//@node category=Scene
LDK_API const char *ldk_script_scene_name(u32 index);
//@node category=Scene
LDK_API const char *ldk_script_scene_path(u32 index);
//@node category=Scene
LDK_API u32 ldk_script_scene_find(const char *path);
//@node category=Scene
LDK_API bool ldk_script_scene_load_index(u32 index);
//@node category=Scene
LDK_API bool ldk_script_scene_load(const char *path);
//@node category=Scene
LDK_API bool ldk_script_scene_load_next(void);
//@node category=Scene
LDK_API bool ldk_script_scene_reload(void);

/* Input names use the existing keyboard/mouse identifiers, not platform codes. */
//@node category=Input
LDK_API bool ldk_script_key_is_pressed(const char *key);
//@node category=Input
LDK_API bool ldk_script_key_down(const char *key);
//@node category=Input
LDK_API bool ldk_script_key_up(const char *key);
//@node category=Input
LDK_API bool ldk_script_mouse_is_pressed(const char *button);
//@node category=Input
LDK_API bool ldk_script_mouse_down(const char *button);
//@node category=Input
LDK_API bool ldk_script_mouse_up(const char *button);
//@node category=Input
LDK_API i32 ldk_script_mouse_wheel_delta(void);
//@node category=Input
LDK_API Vec2 ldk_script_mouse_position(void);
//@node category=Input
LDK_API Vec2 ldk_script_mouse_delta(void);
//@node category=Input
LDK_API bool ldk_input_mouse_capture_set(bool captured);
//@node category=Input
LDK_API bool ldk_input_mouse_capture_is_active(void);

/* Input action definitions and bindings are session-wide. Axis delta actions
 * combine incremental mouse values and continuous inputs scaled by dt. */
//@node category=Input
LDK_API bool ldk_script_input_action_define_digital(const char *action);
//@node category=Input
LDK_API bool ldk_script_input_action_define_axis(const char *action, bool delta);
//@node category=Input
LDK_API bool ldk_script_input_action_define_axis2d(const char *action, bool delta);
//@node category=Input
LDK_API bool ldk_script_input_action_bind_key(const char *action, const char *key, Vec2 scale);
//@node category=Input
LDK_API bool ldk_script_input_action_bind_mouse(const char *action, const char *button, Vec2 scale);
//@node category=Input
LDK_API bool ldk_script_input_action_bind_joystick_button(const char *action, u32 joystick,
    const char *button, Vec2 scale);
//@node category=Input
LDK_API bool ldk_script_input_action_bind_joystick_axis(const char *action, u32 joystick,
    const char *axis, Vec2 scale, float dead_zone);
//@node category=Input
LDK_API bool ldk_script_input_action_bind_joystick_stick(const char *action, u32 joystick,
    bool right_stick, Vec2 scale, float dead_zone);
//@node category=Input
LDK_API bool ldk_script_input_action_bind_mouse_delta(const char *action, Vec2 scale);
//@node category=Input
LDK_API bool ldk_script_input_action_bind_mouse_wheel(const char *action, Vec2 scale);

//@node category=ECS
LDK_API bool ldk_script_component_add(LDKEntity entity, u32 component_type);
//@node category=ECS
LDK_API bool ldk_script_component_has(LDKEntity entity, u32 component_type);
//@node category=ECS
LDK_API u64 ldk_script_entity_name_hash(LDKEntity entity);

//@node category=Hierarchy
LDK_API LDKEntity ldk_script_first_child(LDKEntity entity);
//@node category=Hierarchy
LDK_API LDKEntity ldk_script_next_sibling(LDKEntity entity);
//@node category=Hierarchy
LDK_API u32 ldk_script_child_count(LDKEntity entity);
//@node category=Hierarchy
LDK_API LDKEntity ldk_script_child_at(LDKEntity entity, u32 index);
//@node category=Hierarchy
LDK_API LDKEntity ldk_script_child_find(LDKEntity entity, const char *name);
/* Expose a prepared entity reference as a data-only node. */
//@node category=ECS pure
LDK_API LDKEntity ldk_script_entity_get(LDKEntity entity);
/* Resolve a unique authoring name among live non-editor entities. */
//@node category=ECS
LDK_API LDKEntity ldk_script_entity_reference_resolve(const char *name);
//@node category=Transform output=position
LDK_API bool ldk_script_world_position_get(LDKEntity entity, Vec3 *position);
//@node category=Transform output=rotation
LDK_API bool ldk_script_world_rotation_get(LDKEntity entity, Quat *rotation);
/* World orientation composes local rotations, independently of scale/shear. */
//@node category=Transform
LDK_API bool ldk_script_world_rotation_set(LDKEntity entity, Quat rotation);
//@node category=Transform
LDK_API bool ldk_script_world_position_set(LDKEntity entity, Vec3 position);

//@node category=Scene
LDK_API bool ldk_script_scene_ambient_set(u32 sky_color, u32 ground_color, float intensity);
//@node category=Scene
LDK_API bool ldk_script_scene_fog_set(bool enabled, u32 color, float density, float start);
//@node category=Mesh
LDK_API bool ldk_script_mesh_material_set(LDKEntity entity, u32 slot, LDKAssetMaterial asset);
/* MeshSource setters also support the embedded source in InstancedMeshSource. */
//@node category=Mesh
LDK_API bool ldk_script_mesh_set(LDKEntity entity, LDKAssetMesh asset);
//@node category=Mesh
LDK_API bool ldk_script_mesh_index_set(LDKEntity entity, u32 index);
//@node category=Mesh
LDK_API u32 ldk_script_mesh_material_count(LDKEntity entity);

/* Shared built-in geometry, owned by the asset manager. */
//@node category=Mesh
LDK_API LDKAssetMesh ldk_script_mesh_cube_get(void);
//@node category=Mesh
LDK_API LDKAssetMesh ldk_script_mesh_cone_get(void);
//@node category=Mesh
LDK_API LDKAssetMesh ldk_script_mesh_sphere_get(void);
//@node category=Mesh
LDK_API LDKAssetMesh ldk_script_mesh_capsule_get(void);
//@node category=Mesh
LDK_API LDKAssetMesh ldk_script_mesh_plane_get(void);
//@node category=Mesh
LDK_API LDKAssetMesh ldk_script_mesh_quad_get(void);

/* Procedural resources belong to the executing script instance and are released
 * after Scene.Stop. Builder IDs are opaque u64 values (0 is invalid).
 * Add Vertex and Add Instance return UINT32_MAX on failure. Build copies CPU
 * geometry; Update replaces only meshes created by this instance. */
//@node category=MeshBuilder
LDK_API u64 ldk_script_mesh_builder_create(void);
//@node category=MeshBuilder
LDK_API bool ldk_script_mesh_builder_destroy(u64 builder);
//@node category=MeshBuilder
LDK_API bool ldk_script_mesh_builder_clear(u64 builder);
//@node category=MeshBuilder
LDK_API u32 ldk_script_mesh_builder_vertex_add(u64 builder, Vec3 position, Vec3 normal, Vec2 uv, u32 color);
//@node category=MeshBuilder
LDK_API bool ldk_script_mesh_builder_vertex_set(u64 builder, u32 index, Vec3 position, Vec3 normal, Vec2 uv, u32 color);
//@node category=MeshBuilder
LDK_API bool ldk_script_mesh_builder_triangle_add(u64 builder, u32 a, u32 b, u32 c);
//@node category=MeshBuilder
LDK_API u32 ldk_script_mesh_builder_vertex_count(u64 builder);
//@node category=MeshBuilder
LDK_API u32 ldk_script_mesh_builder_triangle_count(u64 builder);
//@node category=MeshBuilder
LDK_API bool ldk_script_mesh_builder_normals_recalculate(u64 builder);
//@node category=MeshBuilder
LDK_API LDKAssetMesh ldk_script_mesh_builder_build(u64 builder);
//@node category=MeshBuilder
LDK_API bool ldk_script_mesh_builder_update(u64 builder, LDKAssetMesh mesh);
//@node category=InstancedMesh
LDK_API bool ldk_script_instance_count_set(LDKEntity entity, u32 count);
//@node category=InstancedMesh
LDK_API u32 ldk_script_instance_count_get(LDKEntity entity);
//@node category=InstancedMesh
LDK_API bool ldk_script_instance_transform_set(LDKEntity entity, u32 index, Mat4 transform);
//@node category=InstancedMesh output=transform
LDK_API bool ldk_script_instance_transform_get(LDKEntity entity, u32 index, Mat4 *transform);
//@node category=InstancedMesh
LDK_API bool ldk_script_instance_color_set(LDKEntity entity, u32 index, u32 color);
//@node category=InstancedMesh output=color
LDK_API bool ldk_script_instance_color_get(LDKEntity entity, u32 index, u32 *color);
//@node category=InstancedMesh
LDK_API u32 ldk_script_instance_add(LDKEntity entity, Mat4 transform, u32 color);
//@node category=InstancedMesh
LDK_API bool ldk_script_instance_remove(LDKEntity entity, u32 index);
//@node category=InstancedMesh
LDK_API bool ldk_script_instance_clear(LDKEntity entity);
//@node category=Material
LDK_API LDKAssetMaterial ldk_script_material_create(bool textured, bool lit);
//@node category=Material
LDK_API LDKAssetMaterial ldk_script_material_clone(LDKAssetMaterial source);
//@node category=Material
LDK_API bool ldk_script_material_color_set(LDKAssetMaterial material, u32 color);
//@node category=Material
LDK_API bool ldk_script_material_texture_set(LDKAssetMaterial material, u32 slot, LDKAssetImage image);
//@node category=Material
LDK_API LDKAssetImage ldk_script_material_texture_get(LDKAssetMaterial material, u32 slot);
//@node category=Material
LDK_API bool ldk_script_material_specular_set(LDKAssetMaterial material, float value);
//@node category=Material
LDK_API bool ldk_script_material_shininess_set(LDKAssetMaterial material, float value);
//@node category=Material
LDK_API bool ldk_script_material_emission_set(LDKAssetMaterial material, float value);
//@node category=Material
LDK_API bool ldk_script_material_uv_scale_set(LDKAssetMaterial material, u32 slot, Vec2 scale);
//@node category=Material
LDK_API bool ldk_script_material_uv_offset_set(LDKAssetMaterial material, u32 slot, Vec2 offset);

/* Procedural images use normalized RGBA colors (clamped to [0,1]).
 * High precision selects RGBA16 UNORM; otherwise RGBA8 UNORM.
 * Maximum dimensions: 4096 x 4096. Writes are staged on the CPU and only
 * published by Apply. Get Pixel reads staged values for the owning script.
 * Disk/shared images are read-only; clone before editing. Images are released
 * after Scene.Stop. Apply refreshes the renderer's shared image textures.
 * Terrain owns a separate heightmap copy; assign it again after Apply. */
//@node category=Image
LDK_API LDKAssetImage ldk_script_image_create(u32 width, u32 height, bool high_precision, Vec4 color);
//@node category=Image
LDK_API LDKAssetImage ldk_script_image_clone(LDKAssetImage source);
//@node category=Image output=color
LDK_API bool ldk_script_image_pixel_get(LDKAssetImage image, u32 x, u32 y, Vec4 *color);
//@node category=Image
LDK_API bool ldk_script_image_pixel_set(LDKAssetImage image, u32 x, u32 y, Vec4 color);
//@node category=Image
LDK_API bool ldk_script_image_fill(LDKAssetImage image, Vec4 color);
//@node category=Image
LDK_API bool ldk_script_image_region_fill(LDKAssetImage image, u32 x, u32 y, u32 width, u32 height, Vec4 color);
//@node category=Image
LDK_API bool ldk_script_image_apply(LDKAssetImage image);

/* Explicitly destroy assets owned by the executing script only. Detach all
 * consumers first (entities, material textures, etc.). Handles become invalid;
 * renderer resources held by consumers retain their own lifetime. Pending
 * image edits are discarded. Already destroyed or foreign assets return false. */
//@node category=Mesh
LDK_API bool ldk_script_mesh_destroy(LDKAssetMesh mesh);
//@node category=Material
LDK_API bool ldk_script_material_destroy(LDKAssetMaterial material);
//@node category=Image
LDK_API bool ldk_script_image_destroy(LDKAssetImage image);

/* Joystick slots are zero-based, may be sparse, and use the OS identifiers.
 * Invalid/disconnected slots return false or zero. Vibration is clamped
 * to [0,1] and stopped when the controlling script instance is destroyed. */
//@node category=Gamepad
LDK_API u32 ldk_script_joystick_count(void);
//@node category=Gamepad
LDK_API bool ldk_script_joystick_is_connected(u32 joystick);
//@node category=Gamepad
LDK_API bool ldk_script_joystick_button_is_pressed(u32 joystick, const char *button);
//@node category=Gamepad
LDK_API bool ldk_script_joystick_button_down(u32 joystick, const char *button);
//@node category=Gamepad
LDK_API bool ldk_script_joystick_button_up(u32 joystick, const char *button);
//@node category=Gamepad
LDK_API float ldk_script_joystick_axis_get(u32 joystick, const char *axis);
//@node category=Gamepad
LDK_API bool ldk_script_joystick_vibration_set(u32 joystick, float left, float right);

/* Audio voice IDs are instance-owned runtime u64 tokens (zero is invalid).
 * Play Audio retains its original signature. Tracked voices stop at Scene.Stop. */
//@node category=Audio
LDK_API u64 ldk_script_audio_voice_play(LDKAssetAudio asset, float volume, bool loop, bool spatialized, Vec3 position, float range);
//@node category=Audio
LDK_API bool ldk_script_audio_voice_stop(u64 voice);
//@node category=Audio
LDK_API bool ldk_script_audio_voice_is_alive(u64 voice);
//@node category=Audio
LDK_API bool ldk_script_audio_voice_is_playing(u64 voice);
//@node category=Audio
LDK_API bool ldk_script_audio_voice_volume_set(u64 voice, float volume);
//@node category=Audio
LDK_API bool ldk_script_audio_voice_position_set(u64 voice, Vec3 position);
//@node category=Audio
LDK_API bool ldk_script_audio_voice_range_set(u64 voice, float range);
//@node category=Audio
LDK_API bool ldk_script_audio_voice_loop_set(u64 voice, bool loop);
//@node category=Audio
LDK_API bool ldk_script_audio_voice_priority_set(u64 voice, const char *priority);

/* Terrain edits address a terrain entity. Masks use the published red channel
 * of a full-size image; a null mask clears the requested layer. Surface paint
 * preserves other weights and clamps the new weight to the remaining capacity.
 * Layer IDs are stable; layer configuration belongs to the editor. A null
 * whole-layer density mask restores the unmasked distribution. */
//@node category=Terrain output=width,height,has_heightmap
LDK_API bool ldk_script_terrain_heightmap_info(LDKEntity entity, u32 *width, u32 *height, bool *has_heightmap);
/* Full assignment may resize the terrain and discard incompatible masks. */
//@node category=Terrain
LDK_API bool ldk_script_terrain_heightmap_set(LDKEntity entity, LDKAssetImage image);
//@node category=Terrain
LDK_API bool ldk_script_terrain_heightmap_region_set(LDKEntity entity, LDKAssetImage image, u32 x, u32 y, u32 width, u32 height);
//@node category=Terrain
LDK_API bool ldk_script_terrain_surface_paint_set(LDKEntity entity, u32 surface, LDKAssetImage mask);
//@node category=Terrain
LDK_API bool ldk_script_terrain_vegetation_density_set(LDKEntity entity, u64 layer, LDKAssetImage mask);
/* Regional edits use full-size published masks; a null mask writes zero in
 * the rectangle. Samples outside the rectangle and other layers are retained.
 * An unmasked vegetation layer has implicit density 255 outside the edit. */
//@node category=Terrain
LDK_API bool ldk_script_terrain_surface_paint_region_set(LDKEntity entity, u32 surface, LDKAssetImage mask, u32 x, u32 y, u32 width, u32 height);
//@node category=Terrain
LDK_API bool ldk_script_terrain_vegetation_density_region_set(LDKEntity entity, u64 layer, LDKAssetImage mask, u32 x, u32 y, u32 width, u32 height);
//@node category=Terrain
LDK_API u32 ldk_script_terrain_vegetation_layer_count(LDKEntity entity);
//@node category=Terrain
LDK_API u64 ldk_script_terrain_vegetation_layer_id(LDKEntity entity, u32 index);

/* Debug shapes are queued for one game-view submission, not persistent.
 * Success means accepted for submission, not that GPU rendering succeeded. */
//@node category=Debug_Draw
LDK_API bool ldk_script_debug_line(Vec3 start, Vec3 end, u32 color, float thickness, bool depth_test);
//@node category=Debug_Draw
LDK_API bool ldk_script_debug_arrow(Vec3 start, Vec3 end, u32 color, float thickness, bool depth_test);
//@node category=Debug_Draw
LDK_API bool ldk_script_debug_box(Vec3 minimum, Vec3 maximum, u32 color, float thickness, bool depth_test);
//@node category=Debug_Draw
LDK_API bool ldk_script_debug_sphere(Vec3 center, float radius, u32 segments, u32 color, float thickness, bool depth_test);
//@node category=Debug_Draw
LDK_API bool ldk_script_debug_circle(Vec3 center, Vec3 normal, float radius, u32 segments, u32 color, float thickness, bool depth_test);
//@node category=Debug_Draw
LDK_API bool ldk_script_debug_cone(Vec3 apex, Vec3 direction, float height, float radius, u32 segments, u32 color, float thickness, bool depth_test);
//@node category=Debug_Draw
LDK_API bool ldk_script_debug_axes(Mat4 world, float length, float thickness, bool depth_test);
//@node category=Debug_Draw
LDK_API bool ldk_script_debug_frustum(Mat4 inverse_view_projection, u32 color, float thickness, bool depth_test);

/* String nodes read immutable UTF-8. Generated text lives through dispatch.
 * For direct gameplay-thread calls outside dispatch, release temporary results
 * with ldk_script_strings_clear once all consumers are done. The engine also
 * clears this storage on shutdown. This never clears an active event arena.
 * Length and substring use code points. Case conversion is ASCII-only.
 * Invalid input yields empty text. Numeric parsers reject invalid values.
 * Format substitutes {0}, {1}, {2}. Double braces escape braces. */
LDK_API void ldk_script_strings_clear(void);
//@node pure category=Strings
LDK_API u32 ldk_script_string_length(const char *text);
//@node pure category=Strings
LDK_API bool ldk_script_string_equal(const char *a, const char *b);
//@node pure category=Strings
LDK_API const char * ldk_script_string_concat(const char *a, const char *b);
//@node pure category=Strings
LDK_API bool ldk_script_string_contains(const char *text, const char *needle);
//@node pure category=Strings
LDK_API bool ldk_script_string_starts_with(const char *text, const char *prefix);
//@node pure category=Strings
LDK_API bool ldk_script_string_ends_with(const char *text, const char *suffix);
//@node pure category=Strings
LDK_API const char * ldk_script_string_substring(const char *text, u32 start, u32 count);
//@node pure category=Strings
LDK_API const char * ldk_script_string_replace(const char *text, const char *needle, const char *replacement);
//@node pure category=Strings
LDK_API const char * ldk_script_string_upper(const char *text);
//@node pure category=Strings
LDK_API const char * ldk_script_string_lower(const char *text);
//@node pure category=Strings output=value
LDK_API bool ldk_script_string_to_float(const char *text, float *value);
//@node pure category=Strings output=value
LDK_API bool ldk_script_string_to_integer(const char *text, i32 *value);
//@node pure category=Strings
LDK_API const char * ldk_script_string_from_float(float value, u32 decimals);
//@node pure category=Strings
LDK_API const char * ldk_script_string_from_integer(i32 value);
//@node pure category=Strings
LDK_API const char * ldk_script_string_format(const char *format, const char *a, const char *b, const char *c);

/* Instance-owned simulation timers. Zero is an invalid ID; a one-shot
 * expires before Timer.Elapsed is dispatched. Repeating timers emit at most
 * once per tick, skipping missed periods while preserving their phase.
 * Delay must be finite and positive. Timer.Elapsed carries the ID and tag.
 * Cancel and pause can suppress a due notification not yet dispatched.
 * Invalid IDs return false or zero; paused timers remain alive.
 * Timers advance only on simulation ticks. New timers start aging on the
 * next tick. Notifications are deferred if the event step budget is exhausted.
 * Maximum 1024 live timers per instance, automatically freed at destruction. */
//@node category=Timers
LDK_API u64 ldk_script_timer_start(float seconds, bool repeat, const char *tag);
//@node category=Timers
LDK_API bool ldk_script_timer_cancel(u64 timer);
//@node category=Timers
LDK_API bool ldk_script_timer_pause(u64 timer);
//@node category=Timers
LDK_API bool ldk_script_timer_resume(u64 timer);
//@node pure category=Timers
LDK_API bool ldk_script_timer_is_alive(u64 timer);
//@node pure category=Timers
LDK_API bool ldk_script_timer_is_paused(u64 timer);
//@node pure category=Timers
LDK_API float ldk_script_timer_remaining(u64 timer);

/* Game UI calls are valid only in Scene.UI, with a window or layout active
 * for widgets. Scope nodes own matching Begin/End even on graph failure.
 * Layout hints apply to the next item. Colors use the engine's packed RGBA.
 * Image UV is (x,y,width,height), normalized; zero size selects image size.
 * Input Box returns the edited text; store it in a script variable each frame.
 * Capture queries describe the last completed UI frame and are also valid
 * during Scene.Update. Keyboard capture means text input has focus, not a
 * merely focused button. They do not automatically suppress gameplay input. */
//@node category=Game_UI
LDK_API void ldk_script_ui_label(const char *text);
//@node category=Game_UI
LDK_API bool ldk_script_ui_button(const char *text);
//@node category=Game_UI
LDK_API bool ldk_script_ui_checkbox(bool value);
//@node category=Game_UI
LDK_API bool ldk_script_ui_toggle(const char *text, bool value);
//@node category=Game_UI
LDK_API float ldk_script_ui_slider(float value, float minimum, float maximum);
//@node category=Game_UI output=changed,committed
LDK_API const char * ldk_script_ui_text_input(const char *text, bool *changed, bool *committed);
//@node category=Game_UI
LDK_API bool ldk_script_ui_image(LDKAssetImage image, Vec2 size, Vec4 uv);
//@node category=Game_UI
LDK_API void ldk_script_ui_progress(float fraction);
//@node category=Game_UI
LDK_API void ldk_script_ui_spacer(void);
//@node category=Game_UI
LDK_API void ldk_script_ui_separator(void);
//@node category=Game_UI
LDK_API void ldk_script_ui_width(float pixels);
//@node category=Game_UI
LDK_API void ldk_script_ui_height(float pixels);
//@node category=Game_UI
LDK_API void ldk_script_ui_size(Vec2 pixels);
//@node category=Game_UI
LDK_API void ldk_script_ui_fill_width(void);
//@node category=Game_UI
LDK_API void ldk_script_ui_fill_height(void);
//@node category=Game_UI
LDK_API void ldk_script_ui_weight(float weight);
//@node category=Game_UI
LDK_API void ldk_script_ui_padding(float pixels);
//@node category=Game_UI
LDK_API void ldk_script_ui_disabled(bool disabled);
//@node category=Game_UI
LDK_API Vec2 ldk_script_ui_viewport(void);
//@node pure category=Game_UI
LDK_API bool ldk_script_ui_mouse_captured(void);
//@node pure category=Game_UI
LDK_API bool ldk_script_ui_keyboard_captured(void);

/* Independent deterministic PCG32 generators owned by the executing instance.
 * Zero is an invalid ID; automatically released with the instance. Invalid
 * sampling inputs return zero without advancing state. Integers are inclusive,
 * Random Float is in [0,1); point samples are uniform inside the shape. */
//@node category=Random
LDK_API u64 ldk_script_random_create(u64 seed);
//@node category=Random
LDK_API bool ldk_script_random_seed_set(u64 generator, u64 seed);
//@node category=Random
LDK_API bool ldk_script_random_destroy(u64 generator);
//@node category=Random
LDK_API float ldk_script_random_float(u64 generator);
//@node category=Random
LDK_API float ldk_script_random_float_range(u64 generator, float minimum, float maximum);
//@node category=Random
LDK_API i32 ldk_script_random_integer(u64 generator, i32 minimum, i32 maximum);
//@node category=Random
LDK_API bool ldk_script_random_boolean(u64 generator);
//@node category=Random
LDK_API Vec2 ldk_script_random_vec2(u64 generator, Vec2 minimum, Vec2 maximum);
//@node category=Random
LDK_API Vec3 ldk_script_random_vec3(u64 generator, Vec3 minimum, Vec3 maximum);
//@node category=Random
LDK_API Vec2 ldk_script_random_circle(u64 generator, float radius);
//@node category=Random
LDK_API Vec3 ldk_script_random_sphere(u64 generator, float radius);

/* Stateless seeded noise in [0,1]. Voronoi returns normalized nearest-point
 * distance. FBM combines Perlin octaves (1..16), lacunarity >= 1, gain [0,1].
 * Non-finite or out-of-range coordinates (absolute value > 1000000) and
 * invalid FBM settings return zero. */
//@node pure category=Noise
LDK_API float ldk_script_noise_value2(Vec2 position, u32 seed);
//@node pure category=Noise
LDK_API float ldk_script_noise_value3(Vec3 position, u32 seed);
//@node pure category=Noise
LDK_API float ldk_script_noise_perlin2(Vec2 position, u32 seed);
//@node pure category=Noise
LDK_API float ldk_script_noise_perlin3(Vec3 position, u32 seed);
//@node pure category=Noise
LDK_API float ldk_script_noise_simplex2(Vec2 position, u32 seed);
//@node pure category=Noise
LDK_API float ldk_script_noise_simplex3(Vec3 position, u32 seed);
//@node pure category=Noise
LDK_API float ldk_script_noise_voronoi2(Vec2 position, u32 seed);
//@node pure category=Noise
LDK_API float ldk_script_noise_voronoi3(Vec3 position, u32 seed);
//@node pure category=Noise
LDK_API float ldk_script_noise_fbm2(Vec2 position, u32 seed, u32 octaves, float lacunarity, float gain);
//@node pure category=Noise
LDK_API float ldk_script_noise_fbm3(Vec3 position, u32 seed, u32 octaves, float lacunarity, float gain);

/* Raycast distances are in the coordinate space of the normalized ray.
 * On failure, output values are zero. Mesh queries use indexed triangles,
 * not physics colliders. Entity queries use enabled ordinary MeshSources. */
//@node category=Raycast pure output=position,normal,distance
LDK_API bool ldk_script_raycast_plane(Vec3 origin, Vec3 direction,
    Vec3 plane_point, Vec3 plane_normal, Vec3 *position, Vec3 *normal, float *distance);
//@node category=Raycast pure output=position,normal,distance
LDK_API bool ldk_script_raycast_triangle(Vec3 origin, Vec3 direction,
    Vec3 a, Vec3 b, Vec3 c, Vec3 *position, Vec3 *normal, float *distance);
//@node category=Raycast output=position,normal,distance
LDK_API bool ldk_script_raycast_mesh(Vec3 origin, Vec3 direction,
    LDKAssetMesh asset, u32 mesh_index, Vec3 *position, Vec3 *normal, float *distance);
//@node category=Raycast output=position,normal,distance
LDK_API bool ldk_script_raycast_mesh_transformed(Vec3 origin, Vec3 direction,
    LDKAssetMesh asset, u32 mesh_index, Mat4 world, Vec3 *position, Vec3 *normal, float *distance);
//@node category=Raycast output=position,normal,distance
LDK_API bool ldk_script_raycast_entity(Vec3 origin, Vec3 direction,
    LDKEntity entity, Vec3 *position, Vec3 *normal, float *distance);
/* Brute-force closest hit against enabled non-editor ordinary MeshSources.
 * Null entity indicates no hit within max_distance. */
//@node category=Raycast output=position,normal,distance
LDK_API LDKEntity ldk_script_raycast_scene_meshes(Vec3 origin, Vec3 direction,
    float max_distance, Vec3 *position, Vec3 *normal, float *distance);
/* Pixel coordinates relative to the supplied viewport, origin at top left.
 * Ray starts at the camera near plane; supports perspective and orthographic. */
//@node category=Raycast output=origin,direction
LDK_API bool ldk_script_screen_ray(LDKEntity camera, Vec2 screen_position,
    Vec2 viewport_size, Vec3 *origin, Vec3 *direction);

/* Spatial queries against enabled colliders. Screen and mouse coordinates
 * use game-view pixels. Overlap returns a script-owned entity array, reused
 * on the next execution of the same node. Copy it for a persistent snapshot.
 * A zero token indicates failure. A valid empty array means no overlap. */
typedef u64 LDKScriptEntityArray;

//@node category=Spatial output=entity,position,normal,distance
LDK_API bool ldk_script_raycast(Vec3 origin, Vec3 direction, float max_distance,
    u32 layer_mask, LDKEntity ignore_entity, LDKEntity *entity,
    Vec3 *position, Vec3 *normal, float *distance);
//@node category=Spatial output=entity,position,normal,distance
LDK_API bool ldk_script_screen_raycast(LDKEntity camera, Vec2 screen_position,
    float max_distance, u32 layer_mask, LDKEntity ignore_entity,
    LDKEntity *entity, Vec3 *position, Vec3 *normal, float *distance);
//@node category=Spatial output=entity,position,normal,distance
LDK_API bool ldk_script_mouse_raycast(LDKEntity camera, float max_distance,
    u32 layer_mask, LDKEntity ignore_entity, LDKEntity *entity,
    Vec3 *position, Vec3 *normal, float *distance);
//@node category=Spatial output=entity,position,normal,distance
LDK_API bool ldk_script_sphere_cast(Vec3 center, float radius, Vec3 direction,
    float max_distance, u32 layer_mask, LDKEntity ignore_entity,
    LDKEntity *entity, Vec3 *position, Vec3 *normal, float *distance);
//@node category=Spatial output=entity,position,normal,distance
LDK_API bool ldk_script_box_cast(Vec3 center, Vec3 half_extents, Quat rotation,
    Vec3 direction, float max_distance, u32 layer_mask,
    LDKEntity ignore_entity, LDKEntity *entity, Vec3 *position, Vec3 *normal,
    float *distance);
//@node category=Spatial output=entity,position,normal,distance
LDK_API bool ldk_script_capsule_cast(Vec3 a, Vec3 b, float radius, Vec3 direction,
    float max_distance, u32 layer_mask, LDKEntity ignore_entity,
    LDKEntity *entity, Vec3 *position, Vec3 *normal, float *distance);
//@node category=Spatial output=count
LDK_API LDKScriptEntityArray ldk_script_overlap_sphere(Vec3 center, float radius,
    u32 layer_mask, LDKEntity ignore_entity, u32 *count);
//@node category=Spatial output=count
LDK_API LDKScriptEntityArray ldk_script_overlap_box(Vec3 center, Vec3 half_extents,
    Quat rotation, u32 layer_mask, LDKEntity ignore_entity, u32 *count);
//@node category=Spatial output=count
LDK_API LDKScriptEntityArray ldk_script_overlap_capsule(Vec3 a, Vec3 b, float radius,
    u32 layer_mask, LDKEntity ignore_entity, u32 *count);

/* RHI diagnostics use the last completed renderer frame, not the current pass. */
//@node category=RHI
LDK_API const char *ldk_script_rhi_backend_name(void);
//@node category=RHI output=created,destroyed,updated
LDK_API bool ldk_script_rhi_buffer_activity(u32 *created, u32 *destroyed, u32 *updated);
//@node category=RHI output=created,destroyed
LDK_API bool ldk_script_rhi_texture_activity(u32 *created, u32 *destroyed);
//@node category=RHI output=created,destroyed
LDK_API bool ldk_script_rhi_framebuffer_activity(u32 *created, u32 *destroyed);
//@node category=RHI
LDK_API u64 ldk_script_rhi_buffer_upload_bytes(void);
//@node category=RHI output=vertex,index,instance
LDK_API bool ldk_script_rhi_geometry_upload_bytes(u64 *vertex, u64 *index, u64 *instance);
//@node category=RHI output=uniform,other
LDK_API bool ldk_script_rhi_other_upload_bytes(u64 *uniform, u64 *other);

/* Line segments are local to the entity. Colors use 0xRRGGBBAA. */
//@node category=Line output=index
LDK_API bool ldk_script_line_add(LDKEntity entity, Vec3 start, Vec3 end,
    u32 start_color, u32 end_color, float start_width, float end_width,
    float start_alpha, float end_alpha, u32 *index);
//@node category=Line
LDK_API bool ldk_script_line_set(LDKEntity entity, u32 index, Vec3 start, Vec3 end,
    u32 start_color, u32 end_color, float start_width, float end_width,
    float start_alpha, float end_alpha);
//@node category=Line output=start,end
LDK_API bool ldk_script_line_positions_get(LDKEntity entity, u32 index, Vec3 *start, Vec3 *end);
//@node category=Line output=start_color,end_color
LDK_API bool ldk_script_line_colors_get(LDKEntity entity, u32 index, u32 *start_color, u32 *end_color);
//@node category=Line output=start_width,end_width
LDK_API bool ldk_script_line_widths_get(LDKEntity entity, u32 index, float *start_width, float *end_width);
//@node category=Line output=start_alpha,end_alpha
LDK_API bool ldk_script_line_alphas_get(LDKEntity entity, u32 index, float *start_alpha, float *end_alpha);
//@node category=Line
LDK_API bool ldk_script_line_remove(LDKEntity entity, u32 index);
//@node category=Line
LDK_API u32 ldk_script_line_count(LDKEntity entity);
//@node category=Line
LDK_API bool ldk_script_line_clear(LDKEntity entity);
//@node category=Line
LDK_API bool ldk_script_line_max_segments_set(LDKEntity entity, u32 maximum);
//@node category=Trail
LDK_API bool ldk_script_trail_clear(LDKEntity entity);

//@node category=Particles
LDK_API bool ldk_script_particle_play(LDKEntity entity);
//@node category=Particles
LDK_API bool ldk_script_particle_restart(LDKEntity entity);
//@node category=Particles
LDK_API bool ldk_script_particle_stop(LDKEntity entity);
//@node category=Particles
LDK_API bool ldk_script_particle_emit_bursts(LDKEntity entity, u32 count);
//@node category=Particles
LDK_API bool ldk_script_particle_emit_for(LDKEntity entity, float seconds);
//@node category=Particles
LDK_API bool ldk_script_particle_clear(LDKEntity entity);

/** Grow storage without changing counts. Existing elements remain valid by
 * index, not by address. On failure the graph still owns all allocated storage. */
LDK_API bool ldk_script_reserve(LDKScript *script, u32 nodes, u32 links, u32 variables);
LDK_API bool ldk_script_reserve_groups(LDKScript *script, u32 groups);
LDK_API bool ldk_script_reserve_functions(LDKScript *script, u32 functions);
LDK_API const LDKScriptFunction *ldk_script_function_find(
    const LDKScript *script, u32 id);
/* Update the derived pin types after loading or editing a declaration. */
LDK_API bool ldk_script_local_node_configure(LDKScriptNode *node,
    const LDKScriptFunction *function);
/** Free owned storage and zero the graph. */
LDK_API void ldk_script_clear(LDKScript *script);
/** Replace a zero-initialized or owned destination with an independent copy.
 * On failure the destination is unchanged. */
LDK_API bool ldk_script_copy(LDKScript *out, const LDKScript *script);
/** Validate structure, pin directions/types, single input sources and cycles. */
LDK_API bool ldk_script_validate(const LDKScript *script, LDKScriptResult *result);
/** Parse TML into a zero-initialized or owned graph. On failure, out is unchanged. */
LDK_API bool ldk_script_from_tml(const char *text, LDKScript *out, LDKScriptResult *result);
#ifdef LDK_EDITOR
/** Load through the engine Asset Source for editing. Out must be zero-initialized or owned. */
LDK_API bool ldk_script_load(const char *path, LDKScript *out, LDKScriptResult *result);
/** Save a validated graph to a loose file. */
LDK_API bool ldk_script_save_file(const char *path, const LDKScript *script, LDKScriptResult *result);
#endif
/** Persistent instance of compiled C code. The compiled module must remain
 * loaded until the instance is destroyed. */
typedef struct LDKScriptInstance LDKScriptInstance;
struct LDKTypedEvent;
struct LDKCompiledScript;
LDK_API LDKScriptInstance *ldk_script_instance_create(const struct LDKCompiledScript *code,
    LDKScriptResult *result);
LDK_API void ldk_script_instance_destroy(LDKScriptInstance *instance);
LDK_API bool ldk_script_instance_start(LDKScriptInstance *instance, LDKScriptResult *result);
/** Advance a standalone started instance by one simulation tick, dispatching
 * due timers before Scene.Update. The engine drives its scene instance itself. */
LDK_API bool ldk_script_instance_update(LDKScriptInstance *instance, float delta_time,
    LDKScriptResult *result);
/** Execute Scene.UI for a started standalone instance between UI BeginFrame
 * and EndFrame. The engine calls this for its active scene. Does not advance
 * simulation timers. The caller owns the initialized UI context. */
struct LDKUIContext;
LDK_API bool ldk_script_instance_ui(LDKScriptInstance *instance, struct LDKUIContext *ui,
    float delta_time, LDKScriptResult *result);
/** Deliver a queued, emittable event. Receive-only hooks are engine-owned. */
LDK_API bool ldk_script_instance_event(LDKScriptInstance *instance,
    const struct LDKTypedEvent *event, LDKScriptResult *result);

/* Set the authoring path for Play Current Scene without transferring scene ownership. */
LDK_API bool ldk_script_play_scene_path_set(const char *path);
/** Start the script referenced by the active scene; empty reference is valid. */
LDK_API bool ldk_script_current_scene_start(void);
LDK_API void ldk_script_current_scene_stop(void);
#if defined(LDK_EDITOR) && !defined(LDK_MONOLITHIC)
/** Set the editor source DLL and the private copy loaded for Play.
 * Pass two NULL pointers to detach the current project. */
LDK_API bool ldk_script_editor_module_set(const char *source, const char *copy);
/** Check the compiled bundle against the current project script files. */
LDK_API bool ldk_script_editor_build_required(const char *runtree);
#endif
#ifdef LDK_EDITOR
/** Whether a compiled script asset has an active scene instance. */
LDK_API bool ldk_script_scene_is_active(const char *reference);
#endif

#ifdef __cplusplus
}
#endif
#endif // LDK_SCRIPT_H
