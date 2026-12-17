#include "ldk_editor_tag_catalog.h"
#include "ldk_editor_name_catalog.h"

static LDKEditorNameCatalogState s_tag_catalog = {0};

static const LDKEditorNameCatalogDesc s_tag_catalog_desc = {
    .count = LDK_EDITOR_TAG_COUNT,
    .name = "tag",
    .title = "Tag",
    .section = ".flags",
    .key_prefix = "tag",
    .row_label = "Bit",
    .description =
        "Names below are editor-only aliases for LDKEntityInfo::flags bits 0-15.\n"
        "Runtime/game code continues to use the u16 bit mask directly.",
};

const char *ldki_editor_tag_name_get(LDKEditorContext *editor, u32 bit)
{
  const char *name = ldki_editor_name_catalog_name_get(
      &s_tag_catalog, &s_tag_catalog_desc, editor, bit);
  return name ? name : "tag";
}

void ldki_editor_tag_catalog_sync(LDKEditorContext *editor)
{
  ldki_editor_name_catalog_sync(&s_tag_catalog, &s_tag_catalog_desc,
      editor, LDK_EDITOR_WINDOW_TAG_CATALOG);
}

void ldki_editor_tag_catalog_show(LDKEditor *instance, void *data)
{
  (void)data;
  ldki_editor_name_catalog_draw(
      &s_tag_catalog, &s_tag_catalog_desc, (LDKEditorContext *)instance);
}
