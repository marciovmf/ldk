#include "ldk_script_internal.h"
#include "ldk_script_runtime.h"
#include "ldk_script_ui_canvas.h"
#include <ldk.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_ecs.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct ScriptScope
{
  u32 id, kind;
  LDKFunctionValue *out;
  u32 *steps;
  LDKCompiledScriptBody body;
  void *user;
} ScriptScope;

static bool s_scope_step(ScriptScope *scope)
{
  if (*scope->steps >= LDKI_SCRIPT_EXECUTION_BUDGET)
    return false;
  ++*scope->steps;
  return true;
}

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

static LDKCompiledScriptError s_loop_body(
    ScriptScope *scope, LDKFunctionValue value)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (!s_scope_step(scope))
    return (LDKCompiledScriptError){scope->id, "execution budget exceeded"};
  scope->out[0] = value;
  u32 pushed = 0;
  LDKCompiledScriptError error = {0};
  if (ui)
  {
    bool array = scope->kind == LDK_SCRIPT_NODE_ARRAY_FOR_EACH;
    bool entity = !array && value.type == LDK_FIELD_ENTITY;
    u32 key = array    ? scope->out[1].uint32
              : entity ? value.entity.index
                       : (u32)value.int32;
    u32 keys[] = {scope->id, key, entity ? value.entity.version : 0u};
    for (; pushed < 3u; ++pushed)
      if (!ldki_script_ui_id_push(ui, keys[pushed]))
      {
        error = (LDKCompiledScriptError){
            scope->id, "cannot allocate loop UI ID scope"};
        break;
      }
  }
  if (!error.message)
    error = scope->body(scope->user);
  while (pushed)
  {
    ldk_ui_pop_id(ui);
    --pushed;
  }
  return error;
}

static LDKCompiledScriptError s_collection_foreach(
    ScriptScope *scope, LDKScriptCollection *entry)
{
  if (!entry)
    return (LDKCompiledScriptError){scope->id, "invalid array reference"};
  const u32 count = x_array_count(entry->values);
  const size_t stride = entry->stride;
  const LDKTypeRef element = LDK_TYPE_ELEMENT(entry->type);
  if (!count)
    return (LDKCompiledScriptError){0};
  if (*scope->steps >= LDKI_SCRIPT_EXECUTION_BUDGET ||
      count > LDKI_SCRIPT_EXECUTION_BUDGET - *scope->steps)
    return (LDKCompiledScriptError){
        scope->id, "array iteration exceeds remaining execution budget"};
  /* No borrowed storage survives execution of Body: it may resize or destroy
   * this very array. Snapshot values, not the objects referenced by handles. */
  size_t bytes = (size_t)count * stride + entry->string_bytes;
  LDKScriptRuntime *owner = ldki_script_runtime_current();
  if (!owner || bytes > LDKI_SCRIPT_COLLECTION_STORAGE_LIMIT -
                            owner->collection_snapshot_bytes)
    return (LDKCompiledScriptError){
        scope->id, "array iteration snapshot budget exceeded"};
  u8 *snapshot = malloc((size_t)count * stride);
  if (!snapshot)
    return (LDKCompiledScriptError){
        scope->id, "cannot allocate array iteration snapshot"};
  if (element == LDK_FIELD_STRING)
  {
    /* Copy all bytes in one allocation. The loop may destroy its source. */
    char *text = ldki_script_string_alloc(entry->string_bytes);
    if (!text)
    {
      free(snapshot);
      return (LDKCompiledScriptError){
          scope->id, "cannot snapshot string array"};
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
  LDKCompiledScriptError error = {0};
  for (u32 j = 0; j < count; ++j)
  {
    LDKFunctionValue value = {.type = element};
    memcpy(ldki_script_collection_payload(&value),
        snapshot + (size_t)j * stride, stride);
    scope->out[1] = (LDKFunctionValue){.type = LDK_FIELD_U32, .uint32 = j};
    error = s_loop_body(scope, value);
    if (error.message)
      break;
  }
  free(snapshot);
  owner->collection_snapshot_bytes -= bytes;
  return error;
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

static LDKCompiledScriptError s_for_each_entity(
    ScriptScope *scope, const LDKFunctionValue *args)
{
  bool filter = scope->kind == LDK_SCRIPT_NODE_FOR_EACH_COMPONENT;
  u32 component = filter ? args[0].uint32 : 0u;
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  if (!registry)
    return (LDKCompiledScriptError){scope->id, "entity registry unavailable"};
  LDKEntity *entities = NULL;
  u32 count = 0, capacity = 0;
  LDKCompiledScriptError error = {0};
  LDKEntityIterator iterator = ldk_entity_iterator_begin(registry);
  LDKEntity entity;
  while (ldk_entity_iterator_next(&iterator, &entity))
  {
    if (!s_scope_step(scope))
    {
      error = (LDKCompiledScriptError){scope->id, "execution budget exceeded"};
      break;
    }
    if (!s_entity_matches(registry, entity, filter, component))
      continue;
    if (count == LDKI_SCRIPT_EXECUTION_BUDGET)
    {
      error = (LDKCompiledScriptError){
          scope->id, "entity iteration budget exceeded"};
      break;
    }
    if (count == capacity)
    {
      u32 next = capacity ? capacity * 2u : 64u;
      LDKEntity *grown = realloc(entities, (size_t)next * sizeof(*entities));
      if (!grown)
      {
        error = (LDKCompiledScriptError){
            scope->id, "cannot allocate entity snapshot"};
        break;
      }
      entities = grown;
      capacity = next;
    }
    entities[count++] = entity;
  }
  ldk_entity_iterator_end(&iterator);
  for (u32 j = 0; !error.message && j < count; ++j)
  {
    if (!s_entity_matches(registry, entities[j], filter, component))
      continue;
    error = s_loop_body(scope,
        (LDKFunctionValue){.type = LDK_FIELD_ENTITY, .entity = entities[j]});
  }
  free(entities);
  return error;
}

/* Containers own the body and unwind the native UI stack on every exit. */
static LDKCompiledScriptError s_ui_execute(u32 id, u32 kind,
    const LDKFunctionValue *args, LDKFunctionValue *out,
    LDKCompiledScriptBody run, void *user)
{
  LDKUIContext *ui = ldki_script_ui_context();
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
  bool ok = true, body = true;
  LDKCompiledScriptError error = {0};
  switch (kind)
  {
  case LDK_SCRIPT_NODE_UI_WINDOW:
  {
    Vec4 rect = args[1].vec4;
    if (!isfinite(rect.x) || !isfinite(rect.y) || !isfinite(rect.z) ||
        !isfinite(rect.w) || rect.z <= 0.0f || rect.w <= 0.0f)
    {
      ok = false;
      break;
    }
    u32 flags = args[2].boolean ? LDK_UI_WINDOW_TITLE_BAR : LDK_UI_WINDOW_NONE;
    flags |= args[3].boolean ? LDK_UI_WINDOW_NO_BG : LDK_UI_WINDOW_BORDER;
    LDKUIRect requested = {rect.x, rect.y, rect.z, rect.w};
    if (!ldki_script_ui_canvas_add_window(ldki_script_ui_canvas_for(ui), &requested))
    {
      ok = false;
      break;
    }
    ldk_ui_begin_window_fixed(ui, args[0].string, requested, flags);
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
    body = ldk_ui_begin_area(ui, args[0].string, args[1].boolean);
    *out = (LDKFunctionValue){.type = LDK_FIELD_BOOL, .boolean = body};
    ok = x_array_ldk_ui_area_stack_entry_count(ui->area_stack) == areas + 1u &&
         (!body ||
             x_array_ldk_ui_layout_count(ui->layout_stack) == layouts + 1u);
    break;
  case LDK_SCRIPT_NODE_UI_SCROLLVIEW:
  {
    Vec2 p = args[0].vec2;
    if (!isfinite(p.x) || !isfinite(p.y))
    {
      ok = false;
      break;
    }
    u32 flags = LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED;
    if (args[1].boolean)
      flags |= LDK_UI_SCROLL_HORIZONTAL;
    LDKUIPoint next =
        ldk_ui_begin_scrollview(ui, (LDKUIPoint){p.x, p.y}, flags);
    *out = (LDKFunctionValue){.type = LDK_FIELD_VEC2, .vec2 = {next.x, next.y}};
    ok = x_array_ldk_ui_scrollview_stack_entry_count(ui->scrollview_stack) ==
         scrolls + 1u;
    break;
  }
  case LDK_SCRIPT_NODE_UI_FONT:
  {
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    LDKAssetFontData *font =
        assets ? ldk_asset_manager_font_get(assets, args[0].font) : NULL;
    float height = args[1].f32;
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
    ui->theme.colors[LDK_UI_COLOR_TEXT] = args[0].uint32;
    break;
  case LDK_SCRIPT_NODE_UI_COMBO:
  {
    LDKScriptCollection *entry = ldki_script_collection_find(&args[0]);
    u32 count = entry ? x_array_count(entry->values) : 0u;
    /* UI list limit is independent of the collection storage limit. */
    if (!entry || count > 4096u)
    {
      ok = false;
      break;
    }
    u32 selected = args[1].uint32;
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
    *out = (LDKFunctionValue){.type = LDK_FIELD_U32, .uint32 = selected};
    body = false;
    break;
  }
  default:
    ok = false;
    break;
  }
  /* A style scope has no layout item of its own. Do not leak its ID override
   * into the first child's invocation. The ID scope itself remains active. */
  ui->stable_next_item_id = false;
  if (ok && body)
  {
    error = run(user);
    ui->has_next_width = ui->has_next_height = false;
    ui->has_next_min_size = ui->has_next_weight = false;
    ui->next_disabled = ui->next_focus = false;
  }
  /* End only scopes that were actually opened. A failed Body cannot leave
   * the parent window or layout unbalanced. */
  switch (kind)
  {
  case LDK_SCRIPT_NODE_UI_WINDOW:
    if (x_array_ldk_ui_window_stack_entry_count(ui->window_stack) > windows)
      ldk_ui_end_window(ui);
    break;
  case LDK_SCRIPT_NODE_UI_HORIZONTAL:
    if (x_array_ldk_ui_layout_count(ui->layout_stack) > layouts)
      ldk_ui_end_horizontal(ui);
    break;
  case LDK_SCRIPT_NODE_UI_VERTICAL:
    if (x_array_ldk_ui_layout_count(ui->layout_stack) > layouts)
      ldk_ui_end_vertical(ui);
    break;
  case LDK_SCRIPT_NODE_UI_PANEL:
    if (x_array_ldk_ui_area_stack_entry_count(ui->area_stack) > areas)
      ldk_ui_end_area(ui);
    break;
  case LDK_SCRIPT_NODE_UI_SCROLLVIEW:
    if (x_array_ldk_ui_scrollview_stack_entry_count(ui->scrollview_stack) >
        scrolls)
      ldk_ui_end_scrollview(ui);
    break;
  default:
    break;
  }
  ui->font = previous_font;
  ui->theme.colors[LDK_UI_COLOR_TEXT] = previous_color;
  ldki_script_ui_node_pop(ui);
  if (error.message)
    return error;
  if (ok)
    return (LDKCompiledScriptError){0};
  return (LDKCompiledScriptError){
      id, "invalid UI scope arguments or unavailable native UI scope"};
}

LDKCompiledScriptError ldki_script_scope_execute(u32 node_id, u32 kind,
    LDKTypeRef type, const LDKFunctionValue *args, LDKFunctionValue *out,
    u32 *steps, LDKCompiledScriptBody body, void *user)
{
  if (!args || !out || (!body && kind != LDK_SCRIPT_NODE_UI_COMBO))
    return (LDKCompiledScriptError){node_id, "invalid scope arguments"};
  u32 local_steps = 0;
  ScriptScope scope = {
      node_id, kind, out, steps ? steps : &local_steps, body, user};
  if (ldk_script_node_is_ui(kind))
    return s_ui_execute(node_id, kind, args, out, body, user);
  switch (kind)
  {
  case LDK_SCRIPT_NODE_FOR_RANGE:
    for (i32 index = args[0].int32; index < args[1].int32; ++index)
    {
      LDKCompiledScriptError error = s_loop_body(
          &scope, (LDKFunctionValue){.type = LDK_FIELD_I32, .int32 = index});
      if (error.message)
        return error;
    }
    return (LDKCompiledScriptError){0};
  case LDK_SCRIPT_NODE_ARRAY_FOR_EACH:
    return s_collection_foreach(&scope,
        args[0].type == type ? ldki_script_collection_find(&args[0]) : NULL);
  case LDK_SCRIPT_NODE_FOR_EACH_ENTITY:
  case LDK_SCRIPT_NODE_FOR_EACH_COMPONENT:
    return s_for_each_entity(&scope, args);
  default:
    return (LDKCompiledScriptError){node_id, "unknown script scope"};
  }
}
