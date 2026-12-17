#include "ldk_editor_layer_catalog.h"
#include "ldk_editor_name_catalog.h"

static LDKEditorNameCatalogState s_layer_catalog = {0};

static const LDKEditorNameCatalogDesc s_layer_catalog_desc = {
    .count = LDK_LAYER_COUNT,
    .name = "layer",
    .title = "Layer",
    .section = ".layers",
    .key_prefix = "layer",
    .row_label = "Layer",
    .description = "Each entity has one layer. Layer 0 is always Default.",
    .fixed_index = LDK_LAYER_DEFAULT,
    .fixed_name = "Default",
};

const char *ldki_editor_layer_name_get(LDKEditorContext *editor, u32 layer)
{
  if (layer >= LDK_LAYER_COUNT)
    return "Invalid";

  const char *name = ldki_editor_name_catalog_name_get(
      &s_layer_catalog, &s_layer_catalog_desc, editor, layer);
  if (name)
    return name;

  static const char *const fallback[LDK_LAYER_COUNT] = {
      "Default", "layer_1", "layer_2", "layer_3", "layer_4", "layer_5",
      "layer_6", "layer_7", "layer_8", "layer_9", "layer_10", "layer_11",
      "layer_12", "layer_13", "layer_14", "layer_15"};
  return fallback[layer];
}

void ldki_editor_layer_catalog_sync(LDKEditorContext *editor)
{
  ldki_editor_name_catalog_sync(&s_layer_catalog, &s_layer_catalog_desc,
      editor, LDK_EDITOR_WINDOW_LAYER_CATALOG);
}

void ldki_editor_layer_catalog_show(LDKEditor *instance, void *data)
{
  (void)data;
  ldki_editor_name_catalog_draw(
      &s_layer_catalog, &s_layer_catalog_desc, (LDKEditorContext *)instance);
}
