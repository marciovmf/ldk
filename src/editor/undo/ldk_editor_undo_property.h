#ifndef LDK_EDITOR_UNDO_PROPERTY_H
#define LDK_EDITOR_UNDO_PROPERTY_H

#include "../ldk_editor_internal.h"
#include <component/ldk_collider.h>

/* Generic array undo keys: 0x8..0xE = element field, 0xFF = list
 * structure. The remaining bits encode reflected list field, element index
 * and reflected element field. Indices stay stable across reversed
 * structural operations in the Undo history. */
#define LDK_EDITOR_ARRAY_FIELD_BASE 0x80000000u
#define LDK_EDITOR_ARRAY_STRUCT_BASE 0xff000000u
/* Material undo snapshots carry complete descriptors. Their keys use a
 * reserved property domain, independent of ECS field offsets and system IDs. */
enum
{
  LDK_EDITOR_UNDO_MATERIAL_ASSET = UINT32_MAX,
  LDK_EDITOR_UNDO_MATERIAL_MESH = UINT32_MAX - 1u,
  LDK_EDITOR_UNDO_MATERIAL_INSTANCED_MESH = UINT32_MAX - 2u,
};
typedef enum LDKEditorArrayUndoAction
{
  LDK_EDITOR_ARRAY_INSERT = 1,
  LDK_EDITOR_ARRAY_REMOVE = 2,
  LDK_EDITOR_ARRAY_SWAP = 3,
  LDK_EDITOR_ARRAY_SWAP_INVERSE = 4,
  LDK_EDITOR_ARRAY_RESTORE_ALL = 5,
  LDK_EDITOR_ARRAY_CLEAR_ALL = 6,
} LDKEditorArrayUndoAction;

/* Undo identities use the versioned entity handle and reflected field offset. */
size_t ldki_editor_undo_field_size(
    const LDKComponentFieldMeta *field);
/* Undo records structural edits as inverse operation pairs with a copy of
 * the element. There are no persistent pointers into XArray storage. */
bool ldki_editor_array_undo_record(LDKEditorContext *editor,
    LDKEntity entity, u32 component_type, u32 array_field_index,
    u32 index, const LDKComponentMeta *element_meta,
    LDKEditorArrayUndoAction before_action,
    LDKEditorArrayUndoAction after_action, const void *element);
bool ldki_editor_array_undo_clear_record(LDKEditorContext *editor,
    LDKEntity entity, u32 component_type, u32 array_field_index,
    const LDKComponentMeta *element_meta, XArray *array);
/* Apply the fitted geometry as one undoable edit, preserving shape and
 * the mesh reference. */
bool ldki_editor_collider_fit_apply(LDKEditorContext *editor,
    LDKEntity entity, const LDKCollider *fitted);
void *ldki_editor_undo_property_resolve(
    void *user, LDKEditorUndoKey key, LDKFieldType type, size_t size);
bool ldki_editor_undo_property_apply(void *user, LDKEditorUndoKey key,
    LDKFieldType type, const void *value, size_t size);

#endif // LDK_EDITOR_UNDO_PROPERTY_H
