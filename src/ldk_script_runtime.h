#ifndef LDK_SCRIPT_RUNTIME_H
#define LDK_SCRIPT_RUNTIME_H

#include <ldk_script.h>
#include <module/ldk_ui.h>
#include <stdx/stdx_array.h>
#include <stdx/stdx_arena.h>
#include <stdx/stdx_strbuilder.h>
#include "ldk_script_compiled.h"

typedef struct LDKScriptSlot
{
  LDKFunctionValue value;
  XStrBuilder *text;
} LDKScriptSlot;

bool ldki_script_slot_set(LDKScriptSlot *slot, LDKFunctionValue value);
char *ldki_script_string_alloc(size_t bytes);
const char *ldki_script_string_copy(const char *text);

/* Instance-owned services used by compiled scripts. */
typedef struct LDKScriptMeshBuilder LDKScriptMeshBuilder;
typedef struct LDKScriptProceduralAsset LDKScriptProceduralAsset;
typedef struct LDKScriptAudioVoice LDKScriptAudioVoice;
typedef struct LDKScriptDebugShape LDKScriptDebugShape;
typedef struct LDKScriptRandomGenerator LDKScriptRandomGenerator;

typedef struct LDKScriptCollection
{
  struct LDKScriptCollection *next;
  u32 query_node;
  u64 id;
  LDKTypeRef type;
  XArray *values;
  size_t stride;
  size_t string_bytes;
  u32 limit;
} LDKScriptCollection;

typedef struct LDKScriptRuntime
{
  XArena *strings;
  size_t string_bytes;
  bool string_error;
  LDKScriptCollection *collections;
  u32 active_node;
  size_t collection_snapshot_bytes;
  LDKScriptRandomGenerator *random_generators;
  LDKScriptAudioVoice *voices;
  LDKScriptDebugShape *debug_shapes;
  u32 debug_shape_count, debug_shape_capacity, debug_line_budget;
  LDKScriptMeshBuilder *builders;
  LDKScriptProceduralAsset *procedural_assets;
  u32 joystick_vibration_mask;
} LDKScriptRuntime;

#define LDKI_SCRIPT_STRING_LIMIT (64u * 1024u * 1024u)
#define LDKI_SCRIPT_COLLECTION_STORAGE_LIMIT (64u * 1024u * 1024u)

LDKScriptRuntime *ldki_script_runtime_current(void);
/* NULL on success, otherwise a diagnostic for the calling node. */
const char *ldki_script_runtime_invoke(u32 node_id, const LDKFunctionMeta *meta,
    const LDKFunctionValue *args, LDKFunctionValue *results);
void ldki_script_resources_clear(LDKScriptRuntime *instance);
void ldki_script_runtime_debug_submit(LDKScriptRuntime *instance,
    bool has_main_camera);

LDKUIContext *ldki_script_ui_context(void);
bool ldki_script_ui_id_push(LDKUIContext *ui, u32 id);
bool ldki_script_ui_node_push(LDKUIContext *ui, u32 id);
void ldki_script_ui_node_pop(LDKUIContext *ui);
LDKScriptCollection *ldki_script_collection_find(const LDKFunctionValue *ref);
LDKFunctionValue ldki_script_collection_create(LDKTypeRef type);
void ldki_script_collection_clear(LDKScriptCollection *entry);
bool ldki_script_collection_destroy(LDKScriptCollection *entry);

/* Built-in operations shared by compiled scripts. The body
 * callback is synchronous and may mutate the collection or UI state. */
const char *ldki_script_collection_execute(u32 kind, LDKTypeRef type,
    const LDKFunctionValue *args, LDKFunctionValue *out);
LDKCompiledScriptError ldki_script_scope_execute(u32 node_id, u32 kind,
    LDKTypeRef type, const LDKFunctionValue *args, LDKFunctionValue *out,
    u32 *steps, LDKCompiledScriptBody body, void *user);

#endif /* LDK_SCRIPT_RUNTIME_H */
