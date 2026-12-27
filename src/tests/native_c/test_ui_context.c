/* Compile the real runtime/service scope code against a minimal, deterministic
 * UI backend. No renderer or OS window is required. Including the runtime
 * here lets the test exercise the actual private instance ownership rule. */
#include <assert.h>
#include <stddef.h>
#define X_IMPL_ARRAY
#include <stdx/stdx_array.h>
#include "../../ldk_script_runtime.c"
#include "../../ldk_script_ui_canvas.h"
#include "../../ldk_script_native_ui.h"
#include <module/ldk_audio.h>

extern const LDKScriptUnit ldk_unit_ui_context, ldk_unit_scopes,
    ldk_unit_iterator_scope;
static bool scope_fixture;
static int registry_token;
LDKEntityRegistry *ldk_ecs_entity_registry_get(void) { return (LDKEntityRegistry *)&registry_token; }
LDKEntityIterator ldk_entity_iterator_begin(LDKEntityRegistry *registry)
{ return (LDKEntityIterator){.registry=registry}; }
bool ldk_entity_iterator_next(LDKEntityIterator *iterator, LDKEntity *out)
{
  if (iterator->current.index >= 2) return false;
  *out = (LDKEntity){.index=++iterator->current.index,.version=1};
  return true;
}
void ldk_entity_iterator_end(LDKEntityIterator *iterator) { (void)iterator; }
LDKEntityInfo *ldk_entity_info_get(LDKEntityRegistry *registry, LDKEntity entity)
{ static LDKEntityInfo info; (void)registry; return entity.index<=2 ? &info : NULL; }
bool ldk_entity_component_has(LDKEntityRegistry *registry, LDKEntity entity, u32 component)
{ (void)registry; return component==1 && entity.index==1; }
bool ldk_ecs_entity_is_alive(LDKEntity entity) { (void)entity; assert(0); return false; }
static bool resolve_fixture(void *user,u32 id,LDKTypeRef type,const char *reference,LDKFunctionValue *out)
{
  (void)user;
  if (id==71 && type==LDK_FIELD_ASSET_PREFAB && !reference[0])
  { *out=(LDKFunctionValue){.type=type,.prefab.h={42,1}}; return true; }
  return false;
}

static LDKUIContext ui;
static LDKScriptUICanvas canvas;
static LDKUILayout layout;
static LDKUIWindow window;
static LDKScriptInstance owner, other;
static bool collapsed, fail_text, missing_audio, fail_id, font_available;
static bool area_open;
static int audio_token, assets_token, face_token, font_token, previous_font_token;
static float volume, printed[16];
static unsigned prints, labels, progress, loads;

void *ldk_module_get(LDKModuleType type)
{
  if (type == LDK_MODULE_AUDIO) return missing_audio ? NULL : &audio_token;
  if (type == LDK_MODULE_ASSET_MANAGER) return &assets_token;
  return NULL;
}
bool ldk_audio_master_volume_set(LDKAudio *audio, float value)
{
  assert((void *)audio == &audio_token); volume = value; return true;
}
float ldk_audio_master_volume_get(LDKAudio *audio)
{
  assert((void *)audio == &audio_token); return volume;
}
LDKAssetAudio ldk_asset_manager_audio_load_shared(LDKAssetManager *assets,
    const char *path)
{
  assert((void *)assets == &assets_token && !strcmp(path, "asset/test.wav"));
  ++loads; return (LDKAssetAudio){0};
}
LDKAssetFontData *ldk_asset_manager_font_get(LDKAssetManager *assets,
    LDKAssetFont font)
{
  assert((void *)assets == &assets_token); (void)font;
  static LDKAssetFontData data;
  data.face = (LDKFontFace *)&face_token;
  return font_available ? &data : NULL;
}
LDKFontInstance *ldk_ttf_get_instance(LDKFontFace *face, float height,
    const LDKFontAtlasDesc *atlas)
{
  assert((void *)face == &face_token && height == 16 && !atlas);
  return (LDKFontInstance *)&font_token;
}
LDKScriptUICanvas *ldki_script_ui_canvas_for(LDKUIContext *ctx)
{
  assert(ctx == &ui); return &canvas;
}
void ldk_ui_push_id_u32(LDKUIContext *ctx, u32 id)
{
  assert(ctx == &ui);
  if (!fail_id) x_array_ldk_ui_id_add(ctx->id_stack, id);
}
void ldk_ui_pop_id(LDKUIContext *ctx)
{
  assert(x_array_ldk_ui_id_count(ctx->id_stack));
  x_array_ldk_ui_id_pop(ctx->id_stack);
}
static void push_layout(LDKUIContext *ctx)
{
  x_array_ldk_ui_layout_add(ctx->layout_stack, (LDKUILayout){0});
  ctx->current_layout = &layout;
}
static void pop_layout(LDKUIContext *ctx)
{
  assert(x_array_ldk_ui_layout_count(ctx->layout_stack));
  x_array_ldk_ui_layout_pop(ctx->layout_stack);
  ctx->current_layout = x_array_ldk_ui_layout_count(ctx->layout_stack) ? &layout : NULL;
}
LDKUIRect ldk_ui_begin_window_fixed(LDKUIContext *ctx, const char *title,
    LDKUIRect rect, u32 flags)
{
  assert(!ctx->current_window && ctx->stable_next_item_id);
  assert(!strcmp(title, scope_fixture?"Native HUD":"Native UI") && flags & LDK_UI_WINDOW_TITLE_BAR);
  assert(rect.w == 300 && rect.h == 200);
  x_array_ldk_ui_window_stack_entry_add(ctx->window_stack, (LDKUIWindowStackEntry){0});
  ctx->current_window = &window; push_layout(ctx); return rect;
}
void ldk_ui_end_window(LDKUIContext *ctx)
{
  assert(x_array_ldk_ui_layout_count(ctx->layout_stack) == 1);
  x_array_ldk_ui_window_stack_entry_pop(ctx->window_stack);
  ctx->current_window = NULL; pop_layout(ctx);
}
void ldk_ui_begin_horizontal(LDKUIContext *ctx) { push_layout(ctx); }
void ldk_ui_end_horizontal(LDKUIContext *ctx) { pop_layout(ctx); }
void ldk_ui_begin_vertical(LDKUIContext *ctx) { push_layout(ctx); }
void ldk_ui_end_vertical(LDKUIContext *ctx) { pop_layout(ctx); }
bool ldk_ui_begin_area(LDKUIContext *ctx, const char *title, bool expanded)
{
  assert(!strcmp(title, "Details") && expanded);
  x_array_ldk_ui_area_stack_entry_add(ctx->area_stack, (LDKUIAreaStackEntry){0});
  area_open = !collapsed;
  if (area_open) push_layout(ctx);
  return area_open;
}
void ldk_ui_end_area(LDKUIContext *ctx)
{
  assert(x_array_ldk_ui_area_stack_entry_count(ctx->area_stack) == 1);
  x_array_ldk_ui_area_stack_entry_pop(ctx->area_stack);
  if (area_open) pop_layout(ctx);
}
LDKUIPoint ldk_ui_begin_scrollview(LDKUIContext *ctx, LDKUIPoint scroll, u32 flags)
{
  assert(scroll.x == 0 && scroll.y == 0 && flags & LDK_UI_SCROLL_VERTICAL);
  x_array_ldk_ui_scrollview_stack_entry_add(ctx->scrollview_stack, (LDKUIScrollViewStackEntry){0});
  push_layout(ctx); return (LDKUIPoint){.25f, .5f};
}
void ldk_ui_end_scrollview(LDKUIContext *ctx)
{
  x_array_ldk_ui_scrollview_stack_entry_pop(ctx->scrollview_stack);
  pop_layout(ctx);
}
u32 ldk_ui_combo_box(LDKUIContext *ctx, const char *const *items, u32 count, u32 selected)
{
  (void)ctx; (void)items; (void)count; (void)selected; assert(0); return 0;
}
static void item(u32 id)
{
  assert(ui.current_layout && ui.stable_next_item_id);
  u32 n = x_array_ldk_ui_id_count(ui.id_stack);
  assert(n && *x_array_ldk_ui_id_get(ui.id_stack, n-1) == ((6u * 16777619u) ^ id) * 16777619u);
  assert(ui.theme.colors[LDK_UI_COLOR_TEXT] == 16711935u);
  ui.stable_next_item_id = false;
}
void ldk_ui_label(LDKUIContext *ctx, const char *text)
{
  assert(ctx == &ui && !strcmp(text, "Details")); item(33); ++labels;
}
void ldk_ui_progress_bar(LDKUIContext *ctx, float fraction)
{
  if (scope_fixture) { assert(ctx == &ui && fraction == .5f); ui.stable_next_item_id = false; return; }
  assert(ctx == &ui && fraction == .75f); item(34); ++progress;
}
bool ldk_ui_button(LDKUIContext *ctx, const char *text)
{
  (void)ctx; (void)text; assert(0); return false;
}
const char *ldk_script_ui_text_input(const char *text, bool *changed, bool *committed)
{
  assert(!strcmp(text, "Edit")); item(36);
  *changed = *committed = false;
  if (fail_text) owner.runtime.string_error = true;
  return text;
}
static void capture(float value, void *user)
{
  (void)user; assert(prints < 16); printed[prints++] = value;
}
static LDKCompiledScriptError run(const LDKCompiledScript *c, void *state,
    const char *name, float delta)
{
  for (u32 j = 0; j < c->entry_count; ++j)
  {
    const LDKCompiledScriptEntry *entry = &c->entries[j];
    if (strcmp(entry->name, name)) continue;
    LDKTypedEvent event = {.signature=entry->signature};
    strcpy(event.name, name);
    if (strcmp(name, "Scene.Start") && strcmp(name,"Scene.Stop"))
    {
      event.count = 1;
      event.args[0] = (LDKFunctionValue){.type=LDK_FIELD_FLOAT, .f32=delta};
    }
    prints = 0; owner.runtime.string_error = false;
    LDKCompiledScriptError error = entry->run(state, &event, capture, NULL, NULL);
    x_arena_destroy(owner.runtime.strings); owner.runtime.strings = NULL; owner.runtime.string_bytes = 0;
    return error;
  }
  assert(0); return (LDKCompiledScriptError){0};
}
static void balanced(void)
{
  assert(!ui.current_window && !ui.current_layout && !ui.stable_next_item_id);
  assert(!x_array_ldk_ui_id_count(ui.id_stack));
  assert(!x_array_ldk_ui_layout_count(ui.layout_stack));
  assert(!x_array_ldk_ui_window_stack_entry_count(ui.window_stack));
  assert(!x_array_ldk_ui_area_stack_entry_count(ui.area_stack));
  assert(!x_array_ldk_ui_scrollview_stack_entry_count(ui.scrollview_stack));
  assert(ui.theme.colors[LDK_UI_COLOR_TEXT] == 123u);
  assert((void *)ui.font == &previous_font_token);
}
int main(void)
{
  ui.id_stack = x_array_ldk_ui_id_create(16);
  ui.layout_stack = x_array_ldk_ui_layout_create(16);
  ui.window_stack = x_array_ldk_ui_window_stack_entry_create(4);
  ui.area_stack = x_array_ldk_ui_area_stack_entry_create(4);
  ui.scrollview_stack = x_array_ldk_ui_scrollview_stack_entry_create(4);
  ui.theme.colors[LDK_UI_COLOR_TEXT] = 123u;
  ui.font = (LDKFontInstance *)&previous_font_token;
  s_current_instance = &owner; s_script_ui = &ui; s_script_ui_owner = &owner;
  const LDKCompiledScript *c = ldk_unit_ui_context.native;
  void *state = malloc(c->state_size);
  assert(state); c->initialize(state);
  LDKCompiledScriptError error = run(c, state, "Scene.Start", 0);
  assert(!error.message && prints == 1 && printed[0] == .4f && loads == 1);
  missing_audio = true;
  error = run(c, state, "Scene.Start", 0);
  assert(error.message && error.node_id == 21 && !prints && loads == 1);
  missing_audio = false;
  error = run(c, state, "Scene.UI", .1f);
  assert(!error.message && prints == 4 && printed[0] == 7 &&
      printed[1] == .25f && printed[2] == 1 && printed[3] == 99);
  assert(labels == 1 && progress == 1); balanced();
  collapsed = true;
  error = run(c, state, "Scene.UI", .1f);
  assert(!error.message && prints == 2 && printed[0] == 0 && printed[1] == 99);
  assert(labels == 1 && progress == 1); balanced();
  collapsed = false;
  error = run(c, state, "Scene.UI", .8f);
  assert(error.message && error.node_id == 14 && prints == 3); balanced();
  fail_text = true;
  error = run(c, state, "Scene.UI", .1f);
  assert(error.message && error.node_id == 36 && !prints); balanced();
  fail_text = false;
  s_current_instance = &other;
  error = run(c, state, "Scene.UI", .1f);
  assert(error.message && error.node_id == 2 && !prints); balanced();
  s_current_instance = &owner; s_script_ui = NULL;
  error = run(c, state, "Scene.Update", .1f);
  assert(error.message && error.node_id == 41 && !prints); balanced();
  s_script_ui = &ui;
  error = run(c, state, "Scene.UI", .1f);
  assert(!error.message && prints == 4); balanced();
  /* Actual shared scope API: font override and restoration, invalid rect,
   * and ID-stack allocation failure must not damage the parent context. */
  LDKScriptUIScope scope;
  font_available = true;
  error = ldk_script_ui_scope_begin(&scope, 50, LDK_SCRIPT_NODE_UI_FONT,
      (LDKScriptUIScopeArgs){.height=16});
  assert(!error.message && (void *)ui.font == &font_token);
  ldk_script_ui_scope_end(&scope); balanced();
  font_available = false;
  error = ldk_script_ui_scope_begin(&scope, 51, LDK_SCRIPT_NODE_UI_FONT,
      (LDKScriptUIScopeArgs){.height=16});
  assert(error.message && error.node_id == 51); balanced();
  error = ldk_script_ui_scope_begin(&scope, 52, LDK_SCRIPT_NODE_UI_WINDOW,
      (LDKScriptUIScopeArgs){.rect={0,0,-1,50}});
  assert(error.message && error.node_id == 52); balanced();
  fail_id = true;
  error = run(c, state, "Scene.UI", .1f);
  assert(error.message && error.node_id == 2 && !prints); balanced();
  fail_id = false;
  free(state);
  scope_fixture = true;
  c = ldk_unit_scopes.native;
  state = malloc(c->state_size); assert(state); c->initialize(state);
  assert(c->resolve(state,resolve_fixture,NULL));
  LDKFunctionValue value;
  assert(c->read(state,70,&value) && value.u32_array.count==3 && value.u32_array.values[2]==33);
  error=run(c, state,"Scene.Start",0);
  const float expected[]={3,0,5,1,1,2,3,99};
  assert(!error.message && prints==8 && !memcmp(printed,expected,sizeof expected)); balanced();
  assert(c->read(state,70,&value) && value.u32_array.count==2 && value.u32_array.values[0]==7 && value.u32_array.values[1]==8);
  assert(owner.runtime.collection_snapshot_bytes==0);
  while (owner.runtime.collections) assert(ldki_script_collection_destroy(owner.runtime.collections));
  error=run(c, state,"Scene.Stop",0);
  assert(!error.message && prints==3 && printed[0]==77 && printed[1]==77 && printed[2]==66); balanced();
  error=run(c, state,"Scene.Update",.25f);
  assert(!error.message && prints==1 && printed[0]==55);
  error=run(c, state,"Scene.Update",1.0f);
  assert(error.message && error.node_id==27);
  error=run(c, state,"Scene.UI",.25f);
  assert(!error.message && prints==2 && printed[0]==44 && printed[1]==88); balanced();
  error=run(c, state,"Scene.UI",1.0f);
  assert(error.message && error.node_id==21); balanced();
  free(state);
  puts("Native array snapshot mutation, ranges, bounded arrays, entity/component iteration and unresolved references OK");
  /* Reading a loop result outside its Body fails only if the read executes.
   * Check both empty and completed loops, and an error inside a different
   * active loop. The UI ID stack must unwind and the state remains reusable. */
  c = ldk_unit_iterator_scope.native;
  state = malloc(c->state_size);
  assert(state); c->initialize(state);
  error = run(c, state, "Scene.Start", 0);
  assert(error.node_id == 2 && error.message &&
      !strcmp(error.message, "iterator output read outside its Body") && !prints);
  balanced();
  error = run(c, state, "Scene.Stop", 0);
  assert(error.node_id == 11 && error.message &&
      !strcmp(error.message, "iterator output read outside its Body"));
  assert(prints == 2 && printed[0] == 1 && printed[1] == 2);
  balanced();
  error = run(c, state, "Scene.UI", .25f);
  assert(!error.message && prints == 3 && printed[0] == 1 &&
      printed[1] == 2 && printed[2] == 99);
  balanced();
  error = run(c, state, "Scene.UI", .75f);
  assert(error.node_id == 22 && error.message &&
      !strcmp(error.message, "iterator output read outside its Body") && !prints);
  balanced();
  error = run(c, state, "Scene.UI", .25f);
  assert(!error.message && prints == 3 && printed[2] == 99);
  balanced();
  error = run(c, state, "Scene.Update", .25f);
  assert(error.node_id == 32 && error.message &&
      strstr(error.message, "overflow") && !prints);
  balanced();
  free(state);
  puts("Native iterator lifetime: empty/completed loops, skipped error path and outer scope cleanup OK");
  x_array_ldk_ui_id_destroy(ui.id_stack);
  x_array_ldk_ui_layout_destroy(ui.layout_stack);
  x_array_ldk_ui_window_stack_entry_destroy(ui.window_stack);
  x_array_ldk_ui_area_stack_entry_destroy(ui.area_stack);
  x_array_ldk_ui_scrollview_stack_entry_destroy(ui.scrollview_stack);
  puts("Native UI and module contexts: direct calls, scope cleanup, collapsed panel, scroll output, error/return propagation and instance ownership OK");
  return 0;
}
