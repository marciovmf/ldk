#include "ldk_script_internal.h"
#include "ldk_script_runtime.h"
#include "ldk_script_ui_canvas.h"
#include "ldk_script_native_ui.h"
#include <ldk.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_ecs.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static bool s_collection_value_valid(
    LDKScriptCollection *entry, LDKFunctionValue *value)
{
  return entry && value->type == LDK_TYPE_ELEMENT(entry->type) &&
         ldki_script_collection_payload(value) &&
         (value->type != LDK_FIELD_STRING || value->string != NULL);
}

static LDKFunctionValue s_collection_default(LDKTypeRef element)
{
  LDKFunctionValue value = {.type = element};
  if (element == LDK_FIELD_STRING)
    value.string = "";
  if (ldki_script_reference_type(element))
    (void)ldki_script_reference_initial(element, "", &value);
  return value;
}

/* Array elements outlive dispatch. Copy before replacing the old value. */
static bool s_collection_store(
    LDKScriptCollection *entry, u32 at, LDKFunctionValue *value, bool replace)
{
  u32 count = entry ? x_array_count(entry->values) : 0u;
  if (!s_collection_value_valid(entry, value) ||
      (replace ? at >= count : at > count || count >= entry->limit))
    return false;
  void *payload = ldki_script_collection_payload(value);
  char *copy = NULL, *old = NULL;
  size_t total = entry->string_bytes;
  if (value->type == LDK_FIELD_STRING)
  {
    if (replace)
    {
      old = *(char **)x_array_get(entry->values, at);
      total -= strlen(old) + 1u;
    }
    size_t bytes = strlen(value->string) + 1u;
    size_t slots = (size_t)(replace ? count : count + 1u) * entry->stride;
    if (bytes > LDKI_SCRIPT_COLLECTION_STORAGE_LIMIT - slots - total)
      return false;
    copy = malloc(bytes);
    if (!copy)
      return false;
    memcpy(copy, value->string, bytes);
    payload = &copy;
    total += bytes;
  }
  if (replace)
  {
    memcpy(x_array_get(entry->values, at), payload, entry->stride);
    free(old);
  }
  else if ((at == count
                   ? x_array_add(entry->values, payload)
                   : x_array_insert(entry->values, payload, at)) != XARRAY_OK)
  {
    free(copy);
    return false;
  }
  entry->string_bytes = total;
  return true;
}

const char *ldki_script_collection_execute(u32 kind, LDKTypeRef type,
    const LDKFunctionValue *args, LDKFunctionValue *out)
{
  if (kind == LDK_SCRIPT_NODE_ARRAY_CREATE)
  {
    out[0] = ldki_script_collection_create(type);
    return out[0].uint64 ? NULL : "cannot create array";
  }
  LDKScriptCollection *entry =
      args[0].type == type ? ldki_script_collection_find(&args[0]) : NULL;
  bool indexed = kind == LDK_SCRIPT_NODE_ARRAY_INSERT ||
                 kind == LDK_SCRIPT_NODE_ARRAY_REMOVE ||
                 kind == LDK_SCRIPT_NODE_ARRAY_GET ||
                 kind == LDK_SCRIPT_NODE_ARRAY_SET;
  LDKFunctionValue value = args[indexed ? 2 : 1];
  LDKFunctionValue index = args[1];
  u32 count = entry ? x_array_count(entry->values) : 0u;
  u32 at = indexed ? index.uint32 : count;
  bool ok = false;
  switch (kind)
  {
  case LDK_SCRIPT_NODE_ARRAY_DESTROY:
    ok = ldki_script_collection_destroy(entry);
    break;
  case LDK_SCRIPT_NODE_ARRAY_IS_ALIVE:
    ok = entry != NULL;
    break;
  case LDK_SCRIPT_NODE_ARRAY_COUNT:
    out[0] = (LDKFunctionValue){.type = LDK_FIELD_U32, .uint32 = count};
    return NULL;
  case LDK_SCRIPT_NODE_ARRAY_CLEAR:
    if (entry)
    {
      ldki_script_collection_clear(entry);
      ok = true;
    }
    break;
  case LDK_SCRIPT_NODE_ARRAY_ADD:
  case LDK_SCRIPT_NODE_ARRAY_INSERT:
    ok = s_collection_store(entry, at, &value, false);
    break;
  case LDK_SCRIPT_NODE_ARRAY_REMOVE:
    if (entry && at < count)
    {
      if (LDK_TYPE_ELEMENT(entry->type) == LDK_FIELD_STRING)
      {
        char *text = *(char **)x_array_get(entry->values, at);
        entry->string_bytes -= strlen(text) + 1u;
        free(text);
      }
      x_array_delete_at(entry->values, at);
      ok = true;
    }
    break;
  case LDK_SCRIPT_NODE_ARRAY_GET:
    out[0] = s_collection_default(LDK_TYPE_ELEMENT(type));
    ok = entry && at < count;
    if (ok && out[0].type == LDK_FIELD_STRING)
    {
      out[0].string =
          ldki_script_string_copy(*(char **)x_array_get(entry->values, at));
      if (!out[0].string)
        return "cannot snapshot array element";
    }
    else if (ok)
      memcpy(ldki_script_collection_payload(&out[0]),
          x_array_get(entry->values, at), entry->stride);
    out[1] = (LDKFunctionValue){.type = LDK_FIELD_BOOL, .boolean = ok};
    return NULL;
  case LDK_SCRIPT_NODE_ARRAY_SET:
    ok = s_collection_store(entry, at, &value, true);
    break;
  default:
    return "unknown array operation";
  }
  out[0] = (LDKFunctionValue){.type = LDK_FIELD_BOOL, .boolean = ok};
  return NULL;
}

LDKCompiledScriptError ldk_script_native_array_snapshot(LDKScriptUIScope *scope,
    u32 id, LDKTypeRef type, u64 array, u32 *steps)
{
  *scope = (LDKScriptUIScope){0};
  LDKFunctionValue ref = {.type = type, .uint64 = array};
  LDKScriptCollection *entry = ldki_script_collection_find(&ref);
  if (!entry)
    return (LDKCompiledScriptError){id, "invalid array reference"};
  const u32 count = x_array_count(entry->values);
  const size_t stride = entry->stride;
  const LDKTypeRef element = LDK_TYPE_ELEMENT(entry->type);
  if (!count)
    return (LDKCompiledScriptError){0};
  if (!steps || *steps >= LDKI_SCRIPT_EXECUTION_BUDGET ||
      count > LDKI_SCRIPT_EXECUTION_BUDGET - *steps)
    return (LDKCompiledScriptError){
        id, "array iteration exceeds remaining execution budget"};
  /* No borrowed storage survives execution of Body: it may resize or destroy
   * this very array. Snapshot values, not the objects referenced by handles. */
  size_t bytes = (size_t)count * stride + entry->string_bytes;
  LDKScriptRuntime *owner = ldki_script_runtime_current();
  if (!owner || bytes > LDKI_SCRIPT_COLLECTION_STORAGE_LIMIT -
                            owner->collection_snapshot_bytes)
    return (LDKCompiledScriptError){
        id, "array iteration snapshot budget exceeded"};
  u8 *snapshot = malloc((size_t)count * stride);
  if (!snapshot)
    return (LDKCompiledScriptError){
        id, "cannot allocate array iteration snapshot"};
  if (element == LDK_FIELD_STRING)
  {
    /* Copy all bytes in one allocation. The loop may destroy its source. */
    char *text = ldki_script_string_alloc(entry->string_bytes);
    if (!text)
    {
      free(snapshot);
      return (LDKCompiledScriptError){
          id, "cannot snapshot string array"};
    }
    const char **items = (const char **)snapshot;
    for (u32 j = 0; j < count; ++j)
    {
      const char *item = *(char **)x_array_get(entry->values, j);
      size_t length = strlen(item) + 1u;
      memcpy(text, item, length);
      items[j] = text;
      text += length;
    }
  }
  else
    memcpy(snapshot, x_array_data(entry->values), bytes);
  owner->collection_snapshot_bytes += bytes;
  scope->snapshot = snapshot;
  scope->owner = owner;
  scope->snapshot_bytes = bytes;
  scope->snapshot_stride = stride;
  scope->snapshot_element = element;
  scope->snapshot_count = count;
  return (LDKCompiledScriptError){0};
}

static bool s_entity_matches(
    LDKEntityRegistry *registry, LDKEntity entity, bool filter, u32 component)
{
  LDKEntityInfo *info = ldk_entity_info_get(registry, entity);
  return info &&
         !(info->internal_flags & (LDK_ENTITY_INTERNAL_EDITOR |
                                      LDK_ENTITY_INTERNAL_PENDING_DELETE)) &&
         (!filter || ldk_entity_component_has(registry, entity, component));
}

LDKCompiledScriptError ldk_script_native_entity_snapshot(LDKScriptUIScope *scope,
    u32 id, bool filter, u32 component, u32 *steps)
{
  *scope = (LDKScriptUIScope){0};
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  if (!registry)
    return (LDKCompiledScriptError){id, "entity registry unavailable"};
  LDKEntity *entities = NULL;
  u32 count = 0, capacity = 0;
  LDKCompiledScriptError error = {0};
  LDKEntityIterator iterator = ldk_entity_iterator_begin(registry);
  LDKEntity entity;
  while (ldk_entity_iterator_next(&iterator, &entity))
  {
    if (!steps || *steps >= LDKI_SCRIPT_EXECUTION_BUDGET)
    {
      error = (LDKCompiledScriptError){id, "execution budget exceeded"};
      break;
    }
    ++*steps;
    if (!s_entity_matches(registry, entity, filter, component))
      continue;
    if (count == LDKI_SCRIPT_EXECUTION_BUDGET)
    {
      error = (LDKCompiledScriptError){
          id, "entity iteration budget exceeded"};
      break;
    }
    if (count == capacity)
    {
      u32 next = capacity ? capacity * 2u : 64u;
      LDKEntity *grown = realloc(entities, (size_t)next * sizeof(*entities));
      if (!grown)
      {
        error = (LDKCompiledScriptError){
            id, "cannot allocate entity snapshot"};
        break;
      }
      entities = grown;
      capacity = next;
    }
    entities[count++] = entity;
  }
  ldk_entity_iterator_end(&iterator);
  if (error.message) { free(entities); return error; }
  scope->snapshot = entities;
  scope->snapshot_count = count;
  scope->snapshot_stride = sizeof(LDKEntity);
  scope->snapshot_element = LDK_FIELD_ENTITY;
  scope->filter = filter; scope->component = component;
  return error;
}

bool ldk_script_native_snapshot_get(LDKScriptUIScope *scope, u32 index, LDKFunctionValue *out)
{
  if (!scope || !out || index >= scope->snapshot_count) return false;
  *out = (LDKFunctionValue){.type = scope->snapshot_element};
  memcpy(ldki_script_collection_payload(out), (u8 *)scope->snapshot + index * scope->snapshot_stride,
      scope->snapshot_stride);
  if (scope->snapshot_element == LDK_FIELD_ENTITY && !scope->owner)
  {
    LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
    if (!registry || !s_entity_matches(registry,out->entity,scope->filter,scope->component)) return false;
  }
  return true;
}

LDKUIContext *ldk_script_ui_context_get(void)
{
  return ldki_script_ui_context();
}

const char *ldk_script_ui_widget_begin(u32 id, bool requires_layout)
{
  LDKUIContext *ui = ldk_script_ui_context_get();
  if (!ui) return "Game UI nodes require Scene.UI";
  if (requires_layout && !ui->current_layout)
    return "UI widget requires an active window or layout";
  if (!ldki_script_ui_node_push(ui, id))
    return "cannot allocate UI ID scope";
  return NULL;
}

const char *ldk_script_ui_widget_end(void)
{
  LDKUIContext *ui = ldk_script_ui_context_get();
  if (ui) ldki_script_ui_node_pop(ui);
  LDKScriptRuntime *owner = ldki_script_runtime_current();
  return owner && owner->string_error ? "temporary string allocation failed" : NULL;
}

/* Typed UI container operations and cleanup. */
static LDKCompiledScriptError s_ui_begin(LDKScriptUIScope *scope, u32 id,
    LDKScriptNodeKind kind, LDKScriptUIScopeArgs args,
    const LDKFunctionValue *combo_args, LDKFunctionValue *combo_out)
{
  *scope = (LDKScriptUIScope){0};
  LDKUIContext *ui = ldk_script_ui_context_get();
  if (!ui)
    return (LDKCompiledScriptError){id, "Game UI nodes require Scene.UI"};
  if (kind == LDK_SCRIPT_NODE_UI_WINDOW && ui->current_window)
    return (LDKCompiledScriptError){id, "nested UI windows are not supported"};
  if ((kind == LDK_SCRIPT_NODE_UI_PANEL ||
          kind == LDK_SCRIPT_NODE_UI_SCROLLVIEW ||
          kind == LDK_SCRIPT_NODE_UI_COMBO) &&
      !ui->current_layout)
    return (LDKCompiledScriptError){
        id, "UI item requires an active window or layout"};
  if (!ldki_script_ui_node_push(ui, id))
    return (LDKCompiledScriptError){id, "cannot allocate UI ID scope"};
  u32 layouts = x_array_ldk_ui_layout_count(ui->layout_stack);
  if (layouts + 4u >= LDK_UI_LAYOUT_STACK_CAPACITY)
  {
    ldki_script_ui_node_pop(ui);
    return (LDKCompiledScriptError){id, "UI layout nesting limit exceeded"};
  }
  u32 windows = x_array_ldk_ui_window_stack_entry_count(ui->window_stack);
  u32 areas = x_array_ldk_ui_area_stack_entry_count(ui->area_stack);
  u32 scrolls =
      x_array_ldk_ui_scrollview_stack_entry_count(ui->scrollview_stack);
  LDKFontInstance *previous_font = ui->font;
  rgba32 previous_color = ui->theme.colors[LDK_UI_COLOR_TEXT];
  *scope = (LDKScriptUIScope){
      .ui = ui, .kind = kind, .layouts = layouts, .windows = windows,
      .areas = areas, .scrolls = scrolls, .previous_font = previous_font,
      .previous_color = previous_color, .body = true};
  bool ok = true, body = true;
  switch (kind)
  {
  case LDK_SCRIPT_NODE_UI_WINDOW:
  {
    Vec4 rect = args.rect;
    if (!isfinite(rect.x) || !isfinite(rect.y) || !isfinite(rect.z) ||
        !isfinite(rect.w) || rect.z <= 0.0f || rect.w <= 0.0f)
    {
      ok = false;
      break;
    }
    u32 flags = args.title_bar ? LDK_UI_WINDOW_TITLE_BAR : LDK_UI_WINDOW_NONE;
    flags |= args.transparent ? LDK_UI_WINDOW_NO_BG : LDK_UI_WINDOW_BORDER;
    LDKUIRect requested = {rect.x, rect.y, rect.z, rect.w};
    if (!ldki_script_ui_canvas_add_window(ldki_script_ui_canvas_for(ui), &requested))
    {
      ok = false;
      break;
    }
    ldk_ui_begin_window_fixed(ui, args.title, requested, flags);
    ok = x_array_ldk_ui_window_stack_entry_count(ui->window_stack) ==
             windows + 1u &&
         x_array_ldk_ui_layout_count(ui->layout_stack) == layouts + 1u;
    break;
  }
  case LDK_SCRIPT_NODE_UI_HORIZONTAL:
    ldk_ui_begin_horizontal(ui);
    ok = x_array_ldk_ui_layout_count(ui->layout_stack) == layouts + 1u;
    break;
  case LDK_SCRIPT_NODE_UI_VERTICAL:
    ldk_ui_begin_vertical(ui);
    ok = x_array_ldk_ui_layout_count(ui->layout_stack) == layouts + 1u;
    break;
  case LDK_SCRIPT_NODE_UI_PANEL:
    body = ldk_ui_begin_area(ui, args.title, args.expanded);
    ok = x_array_ldk_ui_area_stack_entry_count(ui->area_stack) == areas + 1u &&
         (!body ||
             x_array_ldk_ui_layout_count(ui->layout_stack) == layouts + 1u);
    break;
  case LDK_SCRIPT_NODE_UI_SCROLLVIEW:
  {
    Vec2 p = args.scroll;
    if (!isfinite(p.x) || !isfinite(p.y))
    {
      ok = false;
      break;
    }
    u32 flags = LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED;
    if (args.horizontal)
      flags |= LDK_UI_SCROLL_HORIZONTAL;
    LDKUIPoint next =
        ldk_ui_begin_scrollview(ui, (LDKUIPoint){p.x, p.y}, flags);
    scope->scroll = (Vec2){next.x, next.y};
    ok = x_array_ldk_ui_scrollview_stack_entry_count(ui->scrollview_stack) ==
         scrolls + 1u;
    break;
  }
  case LDK_SCRIPT_NODE_UI_FONT:
  {
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    LDKAssetFontData *font =
        assets ? ldk_asset_manager_font_get(assets, args.font) : NULL;
    float height = args.height;
    if (!font || !font->face || !isfinite(height) || height < 6.0f ||
        height > 96.0f)
    {
      ok = false;
      break;
    }
    LDKFontInstance *instance = ldk_ttf_get_instance(font->face, height, NULL);
    if (!instance)
    {
      ok = false;
      break;
    }
    ui->font = instance;
    break;
  }
  case LDK_SCRIPT_NODE_UI_TEXT_COLOR:
    ui->theme.colors[LDK_UI_COLOR_TEXT] = args.color;
    break;
  case LDK_SCRIPT_NODE_UI_COMBO:
  {
    if (!combo_args || !combo_out) { ok = false; break; }
    LDKScriptCollection *entry = ldki_script_collection_find(&combo_args[0]);
    u32 count = entry ? x_array_count(entry->values) : 0u;
    /* UI list limit is independent of the collection storage limit. */
    if (!entry || count > 4096u)
    {
      ok = false;
      break;
    }
    u32 selected = combo_args[1].uint32;
    if (count)
    {
      const char **items = malloc((size_t)count * sizeof(*items));
      if (!items)
      {
        ok = false;
        break;
      }
      for (u32 j = 0; j < count; ++j)
        items[j] = *(char **)x_array_get(entry->values, j);
      if (selected >= count)
        selected = 0;
      selected = ldk_ui_combo_box(ui, items, count, selected);
      free(items);
    }
    else
      selected = UINT32_MAX;
    *combo_out = (LDKFunctionValue){.type = LDK_FIELD_U32, .uint32 = selected};
    body = false;
    break;
  }
  default:
    ok = false;
    break;
  }
  ui->stable_next_item_id = false;
  scope->body = ok && body;
  if (ok) return (LDKCompiledScriptError){0};
  ldk_script_ui_scope_end(scope);
  return (LDKCompiledScriptError){
      id, "invalid UI scope arguments or unavailable native UI scope"};
}

LDKCompiledScriptError ldk_script_ui_scope_begin(LDKScriptUIScope *scope,
    u32 id, LDKScriptNodeKind kind, LDKScriptUIScopeArgs args)
{
  return s_ui_begin(scope, id, kind, args, NULL, NULL);
}

LDKCompiledScriptError ldk_script_native_loop_begin(LDKScriptUIScope *scope,
    u32 id, u32 key, u32 version, u32 *steps)
{
  *scope = (LDKScriptUIScope){0};
  if (!steps || *steps >= LDKI_SCRIPT_EXECUTION_BUDGET)
    return (LDKCompiledScriptError){id, "execution budget exceeded"};
  ++*steps;
  scope->ui = ldki_script_ui_context();
  if (!scope->ui) return (LDKCompiledScriptError){0};
  u32 keys[] = {id, key, version};
  for (; scope->loop_ids < 3; ++scope->loop_ids)
    if (!ldki_script_ui_id_push(scope->ui, keys[scope->loop_ids]))
    {
      while (scope->loop_ids) { ldk_ui_pop_id(scope->ui); --scope->loop_ids; }
      scope->ui = NULL;
      return (LDKCompiledScriptError){id, "cannot allocate loop UI ID scope"};
    }
  return (LDKCompiledScriptError){0};
}

void ldk_script_ui_scope_end(LDKScriptUIScope *scope)
{
  if (scope && scope->snapshot)
  {
    if (scope->owner)
      ((LDKScriptRuntime *)scope->owner)->collection_snapshot_bytes -= scope->snapshot_bytes;
    free(scope->snapshot); scope->snapshot = NULL;
    return;
  }
  if (scope && scope->loop_ids)
  {
    while (scope->loop_ids) { ldk_ui_pop_id(scope->ui); --scope->loop_ids; }
    scope->ui = NULL;
    return;
  }
  LDKUIContext *ui = scope->ui;
  if (!ui) return;
  if (scope->body)
  {
    ui->has_next_width = ui->has_next_height = false;
    ui->has_next_min_size = ui->has_next_weight = false;
    ui->next_disabled = ui->next_focus = false;
  }
  /* End only scopes that were actually opened. A failed Body cannot leave
   * the parent window or layout unbalanced. */
  switch (scope->kind)
  {
  case LDK_SCRIPT_NODE_UI_WINDOW:
    if (x_array_ldk_ui_window_stack_entry_count(ui->window_stack) > scope->windows)
      ldk_ui_end_window(ui);
    break;
  case LDK_SCRIPT_NODE_UI_HORIZONTAL:
    if (x_array_ldk_ui_layout_count(ui->layout_stack) > scope->layouts)
      ldk_ui_end_horizontal(ui);
    break;
  case LDK_SCRIPT_NODE_UI_VERTICAL:
    if (x_array_ldk_ui_layout_count(ui->layout_stack) > scope->layouts)
      ldk_ui_end_vertical(ui);
    break;
  case LDK_SCRIPT_NODE_UI_PANEL:
    if (x_array_ldk_ui_area_stack_entry_count(ui->area_stack) > scope->areas)
      ldk_ui_end_area(ui);
    break;
  case LDK_SCRIPT_NODE_UI_SCROLLVIEW:
    if (x_array_ldk_ui_scrollview_stack_entry_count(ui->scrollview_stack) >
        scope->scrolls)
      ldk_ui_end_scrollview(ui);
    break;
  default:
    break;
  }
  ui->font = scope->previous_font;
  ui->theme.colors[LDK_UI_COLOR_TEXT] = scope->previous_color;
  ldki_script_ui_node_pop(ui);
  scope->ui = NULL;
}

LDKCompiledScriptError ldk_script_native_combo(u32 id, u64 array, u32 selected, u32 *out)
{
  LDKScriptUIScope scope;
  LDKFunctionValue args[2] = {{.type = LDK_TYPE_COLLECTION_OF(LDK_FIELD_STRING), .uint64 = array},
      {.type = LDK_FIELD_U32, .uint32 = selected}}, value = {0};
  LDKCompiledScriptError error = s_ui_begin(&scope,id,LDK_SCRIPT_NODE_UI_COMBO,
      (LDKScriptUIScopeArgs){0},args,&value);
  if (!error.message) { *out = value.uint32; ldk_script_ui_scope_end(&scope); }
  return error;
}

