#ifndef LDK_EDITOR_NAME_CATALOG_H
#define LDK_EDITOR_NAME_CATALOG_H

#include "ldk_editor_internal.h"
#include "dock/ldk_editor_dock.h"
#include <module/ldk_entity.h>

#define LDK_EDITOR_NAME_CATALOG_COUNT_MAX \
  (LDK_EDITOR_TAG_COUNT > LDK_LAYER_COUNT ? LDK_EDITOR_TAG_COUNT : LDK_LAYER_COUNT)

typedef struct LDKEditorNameCatalogState
{
  XFSPath project_path;
  char names[LDK_EDITOR_NAME_CATALOG_COUNT_MAX][LDK_EDITOR_TAG_NAME_CAPACITY];
  char draft[LDK_EDITOR_NAME_CATALOG_COUNT_MAX][LDK_EDITOR_TAG_NAME_CAPACITY];
  LDKUIPoint scroll;
  float label_width;
  char error[256];
  bool cache_loaded;
  bool draft_loaded;
  bool close_requested;
} LDKEditorNameCatalogState;

/* Description of an indexed name list stored in its own project INI section.
 * Set fixed_name to NULL if every entry can be edited. */
typedef struct LDKEditorNameCatalogDesc
{
  u32 count;
  const char *name;
  const char *title;
  const char *section;
  const char *key_prefix;
  const char *row_label;
  const char *description;
  u32 fixed_index;
  const char *fixed_name;
} LDKEditorNameCatalogDesc;

const char *ldki_editor_name_catalog_name_get(LDKEditorNameCatalogState *catalog,
    const LDKEditorNameCatalogDesc *desc, LDKEditorContext *editor, u32 index);
void ldki_editor_name_catalog_sync(LDKEditorNameCatalogState *catalog,
    const LDKEditorNameCatalogDesc *desc, LDKEditorContext *editor,
    LDKEditorWindowId window);
void ldki_editor_name_catalog_draw(LDKEditorNameCatalogState *catalog,
    const LDKEditorNameCatalogDesc *desc, LDKEditorContext *editor);

#endif // LDK_EDITOR_NAME_CATALOG_H
