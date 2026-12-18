#ifndef LDK_EDITOR_INSPECTOR_H
#define LDK_EDITOR_INSPECTOR_H

#include "../ldk_editor_internal.h"

/* Group IDs 1-4 are headings, while item folds 5-6 follow the Inspector's
 * Expand Arrays default (collapsed until opened by the user). */
#define LDK_EDITOR_TERRAIN_FOLD_FIRST_ITEM 5u


bool ldki_editor_layer_mask_selector(LDKEditorContext *editor,
    u16 *draft, bool *open);
void ldki_editor_inspector_show(LDKEditorContext *editor);
void ldki_editor_inspector_defaults_load(XIni *ini);
/* Terrain collections reuse the Inspector's persisted per-selection fold state. */
bool ldki_editor_inspector_terrain_fold_expanded(u32 fold_group, u64 key);
void ldki_editor_inspector_terrain_fold_expanded_set(
    u32 fold_group, u64 key, bool expanded);
void ldki_editor_inspector_terrain_fold_forget(u32 fold_group, u64 key);

#endif // LDK_EDITOR_INSPECTOR_H
