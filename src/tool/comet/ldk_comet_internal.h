#ifndef LDK_TOOL_COMET_INTERNAL_H
#define LDK_TOOL_COMET_INTERNAL_H

#include <ldk_common.h>
#include <ldk_type.h>
#include <ldk_function_arrays.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <float.h>

typedef uint32_t u32;
typedef uint64_t u64;

typedef struct LDKMetaField
{
  char component_name[128];
  char type_name[128];
  char field_name[128];
  char field_kind[64];
  char widget[64];
  char display_name[128];
  char widget_source[128];
  char element_type[128];
  char array_changed[128];
  char array_initializer[128];
  char array_limit[128];
  u32 array_max_count;
  bool array_stable;
  u32 flags;
  float min_value;
  float max_value;
  i32 group_index;
  bool has_min;
  bool has_max;
  const char *source_path;
  u32 source_line;
} LDKMetaField;

typedef struct LDKMetaGroup
{
  char name[128];
  i32 parent_index;
} LDKMetaGroup;

typedef struct LDKMetaComponent
{
  char type_name[128];
  char meta_fn_name[160];
  u32 type_id;
  u32 first_field;
  u32 field_count;
  u32 first_group;
  u32 group_count;
  bool scalar;
  char systems[16][128];
  u64 system_ids[16];
  u32 system_count;
  const char *source_path;
  u32 source_line;
} LDKMetaComponent;

typedef struct LDKMetaSystem
{
  char symbol_name[128];
  char name[128];
  char type_name[128];
  char update[128];
  char initialize[128];
  char terminate[128];
  char flags[256];
  char bucket[128];
  char order[64];
  char components[16][128];
  u32 component_count;
  char source_path[1024];
  u64 id;
  u32 first_field;
  u32 field_count;
  u32 first_group;
  u32 group_count;
  bool stateful;
  const char *metadata_path;
  u32 metadata_line;
} LDKMetaSystem;

typedef struct LDKMetaEditorCallback
{
  char symbol[128];
  char label[128];
  char component[128];
  char system[128];
  u32 flags;
  const char *source_path;
  u32 source_line;
} LDKMetaEditorCallback;

typedef struct LDKMetaEnum
{
  char name[128];
  char items[256][128];
  u32 count;
} LDKMetaEnum;

#define LDK_META_FUNCTION_PARAMETER_CAPACITY 16u
#define LDK_META_FUNCTION_OUTPUT_CAPACITY 4u

/* The native signature stays in declaration order. Pin and count references
 * are one-based. Zero means absent. Input and output may coexist. */
#define LDK_META_NATIVE_CAPACITY (2u * LDK_META_FUNCTION_PARAMETER_CAPACITY + \
    LDK_META_FUNCTION_OUTPUT_CAPACITY + 1u)

typedef struct LDKMetaNativeParameter
{
  char type[64];
  char name[128];
  bool pointer, is_const;
  u32 input, output;
  u32 count_parameter;
  bool is_count, is_context;
} LDKMetaNativeParameter;

typedef struct LDKMetaArray
{
  char name[64];
  char element[32];
  u32 capacity;
} LDKMetaArray;

typedef struct LDKMetaFunctionParameter
{
  char type[64];
  char name[128];
} LDKMetaFunctionParameter;

typedef struct LDKMetaFunction
{
  char name[128];
  char return_type[64];
  char annotation[4096];
  LDKMetaNativeParameter native[LDK_META_NATIVE_CAPACITY];
  u32 native_count;
  LDKMetaFunctionParameter parameters[LDK_META_FUNCTION_PARAMETER_CAPACITY];
  u32 parameter_count;
  LDKMetaFunctionParameter outputs[LDK_META_FUNCTION_OUTPUT_CAPACITY];
  u32 output_count;
  u32 signature;
  bool pure;
  bool event;
  char context[32];
  char category[64];
  const char *source_path;
  u32 source_line;
} LDKMetaFunction;

typedef struct LDKMetaState
{
  LDKMetaComponent* structures;
  u32 structure_count;
  u32 structure_capacity;

  LDKMetaComponent* components;
  u32 component_count;
  u32 component_capacity;

  LDKMetaField* fields;
  u32 field_count;
  u32 field_capacity;

  LDKMetaGroup *groups;
  u32 group_count;
  u32 group_capacity;

  LDKMetaSystem *systems;
  u32 system_count;

  LDKMetaEditorCallback *editor_callbacks;
  u32 editor_callback_count;
  u32 editor_callback_capacity;

  LDKMetaArray *arrays;
  u32 array_count;
  const struct LDKMetaState *external;

  LDKMetaFunction *functions;
  u32 function_count;
  u32 function_capacity;

  LDKMetaEnum *enums;
  u32 enum_count;

  char error[512];
  const char *source_path;
  const char *source_text;
  const char *error_path;
  u32 error_line;
} LDKMetaState;

#define LDK_META_FLAG_READONLY 1u
#define LDK_META_FLAG_RUNTIME  2u
#define LDK_META_FLAG_HIDDEN   4u
#define LDK_META_FLAG_HEADLINE 8u
#define LDK_META_FLAG_HEADER_TOGGLE 16u


u32 ldk_meta_hash_fnv1a32(const char* text);

u64 ldk_meta_hash_fnv1a64(const char *text);

void ldk_meta_set_error(LDKMetaState* state, const char* msg);

u32 ldk_meta_line_at(const char *text, const char *at);

void ldk_meta_error_location(LDKMetaState *state,
    const char *path, u32 line);

void ldk_meta_error_at(LDKMetaState *state, const char *at,
    const char *message);

void ldk_meta_error_field(LDKMetaState *state,
    const LDKMetaField *field, const char *message);

bool ldk_meta_read_file(const char* path, char** out_text, size_t* out_size);

void ldk_meta_display_name_from_field_name(
    char *out, size_t out_size, const char *name);

char* ldk_meta_trim(char* text);

bool ldk_meta_is_ident_char(char c);

void ldk_meta_copy_ident(char* dst, size_t dst_size, const char* begin, const char* end);

bool ldk_meta_push_component(LDKMetaState* state, const LDKMetaComponent* component);

bool ldk_meta_push_field(LDKMetaState* state, const LDKMetaField* field);

bool ldk_meta_push_group(LDKMetaState *state, const LDKMetaGroup *group);

typedef struct LDKMetaTypeInfo
{
  const char *name;
  const char *kind;
  const char *widget; /* NULL if not supported as a serialized field. */
  const char *member; /* NULL if no native invocation adapter exists. */
  LDKTypeRef type; /* The same identity as the emitted C expression. */
} LDKMetaTypeInfo;
const LDKMetaTypeInfo *ldk_meta_type_find(const char *name);
bool ldk_meta_kind_from_type(const char* type_name, char* out_kind, size_t out_size, char* out_widget, size_t out_widget_size);

bool ldk_meta_apply_inspect_annotation(LDKMetaState *state,
    LDKMetaField *field, const char *annotation);

bool ldk_meta_token(const char **cursor, char token[128]);
const LDKMetaArray *ldk_meta_array_find(const LDKMetaState *state,
    const char *name);
const LDKMetaTypeInfo *ldk_meta_function_type(const LDKMetaState *state,
    const char *name);
bool ldki_script_bind_node(LDKMetaState *state, LDKMetaFunction *function);
void ldki_script_write_invoker(FILE *out, const LDKMetaState *state,
    const LDKMetaFunction *function, u32 index);

/* Zero-initialize before reading. Keep paths and external catalog alive.
 * Clear on success or failure. No runtime, DLL or output file is required. */
bool ldk_meta_catalog_read(LDKMetaState *state, const char **files, u32 count,
    const LDKMetaState *external);
bool ldk_meta_catalog_validate(LDKMetaState *state, const char **files, u32 count);
void ldk_meta_catalog_clear(LDKMetaState *state);

bool ldk_meta_parse_arrays(LDKMetaState *state, const char *text);
bool ldk_meta_parse_types(LDKMetaState *state, const char *path);

void ldk_meta_write_enums(FILE *out, LDKMetaState *state);

void ldk_meta_write_enum_reference(FILE *out, LDKMetaState *state,
    const LDKMetaField *field);

void ldk_meta_write_c_string(FILE *out, const char *text);

bool ldk_meta_parse_struct_body(
    LDKMetaState* state,
    const char* component_name,
    const char* body_begin,
    const char* body_end,
    u32 first_group);

const char* ldk_meta_find_matching_brace(const char* open_brace);

bool ldk_meta_parse_component_at(LDKMetaState* state, const char* marker);

bool ldk_meta_parse_system_at(
    LDKMetaState *state, const char *marker, const char *path);

bool ldk_meta_parse_editor_callback_at(
    LDKMetaState *state, const char *marker);

bool ldk_meta_validate_editor_callbacks(LDKMetaState *state);

bool ldk_meta_parse_function_at(LDKMetaState *state, const char *marker);
bool ldk_meta_validate_functions(LDKMetaState *state, const LDKMetaState *external);
void ldk_meta_write_functions(FILE *out, const LDKMetaState *state);

bool ldk_meta_parse_file(LDKMetaState* state, const char* path);

bool ldk_meta_resolve_array_structs(LDKMetaState *state,
    const char **files, u32 file_count);

bool ldk_meta_check_collisions(LDKMetaState* state);

bool ldk_meta_write_header(LDKMetaState* state, const char* output_path);

void ldk_meta_print_error(const LDKMetaState *state, const char *fallback);

bool ldk_meta_validate_atlas_region_fields(LDKMetaState *state);

bool ldk_meta_resolve_component_systems(LDKMetaState *state,
    const LDKMetaState *external);

bool ldk_meta_generate_header_with_external_systems(
    const char **input_files, u32 input_file_count, const char *output_header_path,
    const char **external_files, u32 external_file_count);

bool ldk_meta_generate_header(const char **input_files, u32 input_file_count,
    const char *output_header_path);



LDKMetaEnum *ldk_meta_enum_find(LDKMetaState *state, const char *type);

#endif // LDK_TOOL_COMET_INTERNAL_H
