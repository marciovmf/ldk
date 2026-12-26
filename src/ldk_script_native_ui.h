#ifndef LDK_SCRIPT_NATIVE_UI_H
#define LDK_SCRIPT_NATIVE_UI_H

/* Typed UI and iteration scopes for generated native C. No reflective invocation. */
#include <ldk_script.h>
#include <module/ldk_ui.h>
#include "ldk_script_compiled.h"

typedef struct LDKScriptUIScope
{
  LDKUIContext *ui;
  u32 kind, layouts, windows, areas, scrolls;
  LDKFontInstance *previous_font;
  rgba32 previous_color;
  bool body;
  u32 loop_ids;
  void *snapshot, *owner;
  size_t snapshot_bytes, snapshot_stride;
  LDKTypeRef snapshot_element;
  u32 snapshot_count, component;
  bool filter;
  Vec2 scroll;
} LDKScriptUIScope;

typedef struct LDKScriptUIScopeArgs
{
  const char *title;
  Vec4 rect;
  bool title_bar, transparent, expanded, horizontal;
  Vec2 scroll;
  LDKAssetFont font;
  float height;
  rgba32 color;
} LDKScriptUIScopeArgs;

LDK_API LDKUIContext *ldk_script_ui_context_get(void);
LDK_API const char *ldk_script_ui_widget_begin(u32 id, bool requires_layout);
LDK_API const char *ldk_script_ui_widget_end(void);
LDK_API LDKCompiledScriptError ldk_script_ui_scope_begin(LDKScriptUIScope *scope,
    u32 id, LDKScriptNodeKind kind, LDKScriptUIScopeArgs args);
LDK_API LDKCompiledScriptError ldk_script_native_loop_begin(LDKScriptUIScope *scope,
    u32 id, u32 key, u32 version, u32 *steps);
LDK_API LDKCompiledScriptError ldk_script_native_array_snapshot(LDKScriptUIScope *scope,
    u32 id, LDKTypeRef type, u64 array, u32 *steps);
LDK_API LDKCompiledScriptError ldk_script_native_entity_snapshot(LDKScriptUIScope *scope,
    u32 id, bool filter, u32 component, u32 *steps);
LDK_API bool ldk_script_native_snapshot_get(LDKScriptUIScope *scope, u32 index, LDKFunctionValue *out);
LDK_API LDKCompiledScriptError ldk_script_native_combo(u32 id, u64 array, u32 selected, u32 *out);
LDK_API void ldk_script_ui_scope_end(LDKScriptUIScope *scope);

#endif
