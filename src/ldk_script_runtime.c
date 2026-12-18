#include "ldk_script_runtime.h"
#include "ldk_script_interpreter.h"
#include "ldk_engine_internal.h"
#include <ldk.h>
#include <ldk_scene.h>
#include <ldk_mesh_asset.h>
#include <ldk_material_asset.h>
#include <ldk_skybox_asset.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scene_manager.h>
#include <module/ldk_asset_source.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct LDKScriptTimer
{
  struct LDKScriptTimer *next;
  u64 id;
  double interval, remaining;
  bool repeat, paused;
  char tag[];
} LDKScriptTimer;

#define S_SCRIPT_TIMER_LIMIT 1024u
#define S_SCRIPT_TIMER_DISPATCH_LIMIT 1024u

struct LDKScriptInstance
{
  LDKScriptTimer *timers;
  u32 timer_count;
  LDKScriptRuntime runtime;
  LDKScript script;
  LDKPreparedScript prepared;
  LDKScriptSlot *variables;
  LDKScriptExecution execution;
  bool started;
  bool executing;
  bool tick_budget_active;
  u32 tick_steps;
  u64 ui_namespace;
#ifdef LDK_EDITOR
  LDKAssetPath debug_path;
  bool debug_snapshot;
#endif
};

/* Script dispatch runs on the gameplay thread. Nested calls restore the
 * previous owner, so unrelated instances never share procedural resources. */
static LDKScriptInstance *s_current_instance;
static LDKUIContext *s_script_ui;
static LDKScriptInstance *s_script_ui_owner;
static u64 s_ui_next_namespace;

LDKScriptRuntime *ldki_script_runtime_current(void)
{
  return s_current_instance ? &s_current_instance->runtime : NULL;
}

/* Outside script dispatch native calls share an explicitly released scope
 * on the gameplay thread. Nested instances always have separate arenas. */
static XArena *s_native_strings;

void ldk_script_strings_clear(void)
{
  if (s_current_instance)
    return;
  x_arena_destroy(s_native_strings);
  s_native_strings = NULL;
}

static char *s_string_alloc(LDKScriptRuntime *owner, size_t bytes)
{
  XArena **arena = owner ? &owner->strings : &s_native_strings;
  if (!*arena)
    *arena = x_arena_create(4096u);
  char *data = NULL;
  if (*arena && (!owner || bytes <= LDKI_SCRIPT_STRING_LIMIT - owner->string_bytes))
    data = x_arena_alloc(*arena, bytes);
  if (owner)
  {
    if (data)
      owner->string_bytes += bytes;
    else
      owner->string_error = true;
  }
  return data;
}

char *ldki_script_string_alloc(size_t bytes)
{
  return s_string_alloc(ldki_script_runtime_current(), bytes);
}

const char *ldki_script_string_copy(const char *text)
{
  if (!text || !*text)
    return text ? "" : NULL;
  size_t bytes = strlen(text) + 1u;
  char *copy = ldki_script_string_alloc(bytes);
  if (copy)
    memcpy(copy, text, bytes);
  return copy;
}

bool ldki_script_slot_set(LDKScriptSlot *slot, LDKFunctionValue value)
{
  if (value.type == LDK_FIELD_STRING)
  {
    if (!value.string)
      return false;
    size_t length = strlen(value.string);
    XStrBuilder *builder = slot->text;
    if (!builder || length >= builder->capacity)
    {
      /* Grow transactionally. STDX append leaves length unchanged on OOM. */
      XStrBuilder *next = x_strbuilder_create();
      if (!next)
        return false;
      x_strbuilder_append_substring(next, value.string, length);
      if (x_strbuilder_length(next) != length)
      {
        x_strbuilder_destroy(next);
        return false;
      }
      if (builder)
        x_strbuilder_destroy(builder);
      slot->text = next;
    }
    else
    {
      memmove(builder->data, value.string, length + 1u);
      builder->length = length;
    }
    value.string = x_strbuilder_to_string(slot->text);
  }
  slot->value = value;
  return true;
}

LDKUIContext *ldki_script_ui_context(void)
{
  return s_current_instance && s_current_instance == s_script_ui_owner ? s_script_ui : NULL;
}

bool ldki_script_ui_id_push(LDKUIContext *ui, u32 id)
{
  u32 count = x_array_ldk_ui_id_count(ui->id_stack);
  ldk_ui_push_id_u32(ui, id);
  return x_array_ldk_ui_id_count(ui->id_stack) == count + 1u;
}

bool ldki_script_ui_node_push(LDKUIContext *ui, u32 id)
{
  if (!ldki_script_ui_id_push(ui, id)) return false;
  ui->stable_next_item_id = true;
  return true;
}

void ldki_script_ui_node_pop(LDKUIContext *ui)
{
  ui->stable_next_item_id = false;
  ldk_ui_pop_id(ui);
}

const char *ldki_script_runtime_invoke(u32 node_id, const LDKFunctionMeta *meta,
    const LDKFunctionValue *args, LDKFunctionValue *results)
{
  LDKUIContext *ui = ldki_script_ui_context();
  bool ui_call = !strncmp(meta->name, "ldk_script_ui_", sizeof("ldk_script_ui_") - 1u) &&
      strcmp(meta->name, "ldk_script_ui_mouse_captured") &&
      strcmp(meta->name, "ldk_script_ui_keyboard_captured");
  if (ui_call && !ui)
    return "Game UI nodes require Scene.UI";
  if (ui_call && !ui->current_layout &&
      (!strcmp(meta->name, "ldk_script_ui_label") || !strcmp(meta->name, "ldk_script_ui_button") ||
       !strcmp(meta->name, "ldk_script_ui_checkbox") || !strcmp(meta->name, "ldk_script_ui_toggle") ||
       !strcmp(meta->name, "ldk_script_ui_slider") || !strcmp(meta->name, "ldk_script_ui_text_input") ||
       !strcmp(meta->name, "ldk_script_ui_image") || !strcmp(meta->name, "ldk_script_ui_progress") ||
       !strcmp(meta->name, "ldk_script_ui_spacer") || !strcmp(meta->name, "ldk_script_ui_separator")))
    return "UI widget requires an active window or layout";
  if (ui_call && !ldki_script_ui_node_push(ui, node_id))
    return "cannot allocate UI ID scope";
  LDKScriptRuntime *owner = ldki_script_runtime_current();
  u32 previous_node = owner ? owner->active_node : 0;
  if (owner) owner->active_node = node_id;
  bool invoked = ldki_script_callable_invoke(meta, args, results);
  if (owner) owner->active_node = previous_node;
  if (ui_call) ldki_script_ui_node_pop(ui);
  if (owner && owner->string_error) return "temporary string allocation failed";
  if (!invoked) return "native invocation failed";
  /* An asset or scene may be released by the next node. Stabilize borrowed
   * native text once. Results already in this dispatch arena stay in place. */
  if (owner && meta->invoke && meta->return_type == LDK_FIELD_STRING)
  {
    const char *text = results[0].string;
    if (!text || !*text)
      results[0].string = "";
    else if (!owner->strings || !x_arena_has_pointer(owner->strings, (void *)text))
    {
      results[0].string = ldki_script_string_copy(text);
      if (!results[0].string)
        return "cannot snapshot native string result";
    }
  }
  return NULL;
}

static u64 s_timer_next_id;
static u64 s_collection_next_id;

#define S_COLLECTION_ELEMENT_LIMIT 1048576u

LDKScriptCollection *ldki_script_collection_find(const LDKFunctionValue *ref)
{
  if (!s_current_instance || !ref || !ref->uint64 || !ldki_script_collection_type_valid(ref->type)) return NULL;
  for (LDKScriptCollection *entry = s_current_instance->runtime.collections; entry; entry = entry->next)
    if (entry->id == ref->uint64 && entry->type == ref->type) return entry;
  return NULL;
}

LDKFunctionValue ldki_script_collection_create(LDKTypeRef type)
{
  LDKFunctionValue result = {.type = type};
  if (!s_current_instance || !ldki_script_collection_type_valid(type) || s_collection_next_id == UINT64_MAX)
    return result;
  size_t stride = ldki_script_collection_stride(type);
  if (!stride) return result;
  LDKScriptCollection *entry = calloc(1, sizeof(*entry));
  if (!entry) return result;
  entry->values = x_array_create(stride, 0);
  if (!entry->values) { free(entry); return result; }
  entry->id = ++s_collection_next_id;
  entry->type = type;
  entry->stride = stride;
  /* XArray doubles its capacity; a power-of-two limit bounds backing bytes. */
  entry->limit = 1u;
  while (entry->limit < S_COLLECTION_ELEMENT_LIMIT &&
      (size_t)entry->limit * 2u * stride <= LDKI_SCRIPT_COLLECTION_STORAGE_LIMIT)
    entry->limit *= 2u;
  entry->next = s_current_instance->runtime.collections;
  s_current_instance->runtime.collections = entry;
  result.uint64 = entry->id;
  return result;
}

void ldki_script_collection_clear(LDKScriptCollection *entry)
{
  if (LDK_TYPE_ELEMENT(entry->type) == LDK_FIELD_STRING)
  {
    for (u32 i = 0; i < x_array_count(entry->values); ++i)
      free(*(char **)x_array_get(entry->values, i));
    entry->string_bytes = 0;
  }
  x_array_clear(entry->values);
}

bool ldki_script_collection_destroy(LDKScriptCollection *entry)
{
  if (!entry || !s_current_instance) return false;
  LDKScriptCollection **link = &s_current_instance->runtime.collections;
  while (*link && *link != entry) link = &(*link)->next;
  if (!*link) return false;
  *link = entry->next;
  ldki_script_collection_clear(entry);
  x_array_destroy(entry->values);
  free(entry);
  return true;
}

static bool s_reference_runtime_initial(LDKTypeRef type, const char *reference,
    LDKFunctionValue *out)
{
  if (!ldki_script_reference_initial(type, reference, out)) return false;
  if (!reference[0]) return true;
  if (type == LDK_FIELD_ENTITY)
  {
    out->entity = ldk_script_entity_reference_resolve(reference);
    return !x_handle_is_null(out->entity);
  }
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath path;
  if (!assets || !source || !ldk_asset_source_reference_resolve(source,
          reference, &path)) return false;
  switch (type)
  {
  case LDK_FIELD_ASSET_PREFAB:
    out->prefab = ldk_asset_manager_prefab_load_shared(assets, path.buf);
    return !x_handle_is_null(out->prefab.h);
  case LDK_FIELD_ASSET_FONT:
    out->font = ldk_asset_manager_font_load_shared(assets, path.buf);
    return !x_handle_is_null(out->font.h);
  case LDK_FIELD_ASSET_TEXTURE_ATLAS:
    out->atlas = ldk_asset_manager_texture_atlas_load_shared(assets, path.buf);
    return !x_handle_is_null(out->atlas.h);
  case LDK_FIELD_ASSET_IMAGE:
    out->image = ldk_asset_manager_image_load_shared(assets, path.buf);
    return !x_handle_is_null(out->image.h);
  case LDK_FIELD_ASSET_AUDIO:
    out->audio = ldk_asset_manager_audio_load_shared(assets, path.buf);
    return !x_handle_is_null(out->audio.h);
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION:
    out->animation = ldk_asset_manager_keyframe_animation_load_shared(assets, path.buf);
    return !x_handle_is_null(out->animation.h);
  case LDK_FIELD_ASSET_MESH:
    out->mesh = ldk_script_mesh_load(path.buf);
    return !x_handle_is_null(out->mesh.h);
  case LDK_FIELD_ASSET_MATERIAL:
    out->material = ldk_script_material_load(path.buf);
    return !x_handle_is_null(out->material.h);
  case LDK_FIELD_ASSET_SKYBOX:
    out->skybox = ldk_script_skybox_load(path.buf);
    return !x_handle_is_null(out->skybox.h);
  default: return false;
  }
}

static bool s_variable_runtime_initial(const LDKScriptVariable *variable,
    LDKFunctionValue *out)
{
  if (ldk_script_type_is_asset(variable->type))
    return s_reference_runtime_initial(variable->type, variable->initial, out);
  return ldki_script_variable_initial(variable, out);
}

/* Resolve asset and entity references only when creating the instance.
 * Preserve lazy errors for inputs that are never read by this execution. */
static bool s_bind_literals(const LDKScript *script,
    LDKPreparedScript *prepared)
{
  u32 capacity = 0;
  for (u32 i = 0; i < script->node_count; ++i)
  {
    const LDKScriptNode *node = &script->nodes[i];
    LDKPreparedScriptNode *resolved = &prepared->nodes[i];
    bool callable = node->kind == LDK_SCRIPT_NODE_FUNCTION ||
        node->kind == LDK_SCRIPT_NODE_TRIGGER_EVENT;
    u32 count = callable ? resolved->meta->parameter_count :
        LDK_FUNCTION_PARAMETER_CAPACITY;
    for (u32 p = 0; p < count; ++p)
    {
      if (resolved->inputs[p]) continue;
      LDKTypeRef type;
      if (callable) type = resolved->meta->parameters[p].type;
      else if (!ldk_script_node_input_type(node, p, &type)) continue;
      /* Matrices and dual quaternions were link-only in older scripts. Keep
       * missing, unsplit arguments invalid unless a literal was authored. */
      u32 pin = callable ? LDK_SCRIPT_PIN_FUNCTION_ARGUMENT + p : ldk_script_variadic_pin(p);
      if ((type == LDK_FIELD_MAT2 || type == LDK_FIELD_MAT3 || type == LDK_FIELD_MAT4 ||
          type == LDK_FIELD_QUATDUAL) && !node->literals[p][0] &&
          !ldk_script_node_pin_expanded(node, pin)) continue;
      const char *fallback = callable ?
          ldk_script_function_input_default(resolved->meta, p) : NULL;
      /* Preserve the error for an unconnected reference without a selection. */
      if (!fallback && !ldk_script_literal_default(type) &&
          !(ldki_script_reference_type(type) && node->literals[p][0])) continue;
      resolved->literal_mask |= 1u << p;
      const char *literal = node->literals[p];
      LDKFunctionValue value;
      if (fallback && !literal[0]) literal = fallback;
      /* As before, report an invalid literal only if its input is read. */
      if (!(ldki_script_reference_type(type) ? s_reference_runtime_initial(type, literal, &value) :
          ldk_script_literal_parse(type, literal, &value))) continue;
      if (prepared->literal_count == UINT32_MAX) return false;
      if (prepared->literal_count == capacity)
      {
        u32 next = capacity < 16u ? 16u :
            capacity > UINT32_MAX / 2u ? UINT32_MAX : capacity * 2u;
        LDKFunctionValue *grown = ldki_script_reserve_array(prepared->literals,
            &capacity, next, sizeof(*grown));
        if (!grown) return false;
        prepared->literals = grown;
      }
      prepared->literals[prepared->literal_count++] = value;
      resolved->inputs[p] = prepared->literal_count;
    }
  }
  return true;
}

static LDKScriptInstance *s_instance_create(const LDKScript *script,
    LDKScriptResult *result, u32 scene_script_index)
{
  if (!ldk_script_validate(script, result)) return NULL;
  LDKScriptInstance *instance = calloc(1, sizeof(*instance));
  if (!instance)
  {
    ldki_script_error(result, "Cannot allocate script instance.");
    return NULL;
  }
  if (!ldk_script_copy(&instance->script, script) ||
      !ldki_script_prepare(&instance->script, &instance->prepared) ||
      !s_bind_literals(&instance->script, &instance->prepared))
    goto allocation_failed;
  if (script->variable_count)
  {
    instance->variables = calloc(script->variable_count, sizeof(*instance->variables));
    if (!instance->variables) goto allocation_failed;
  }
  if (!ldki_script_interpreter_init(&instance->execution, &instance->script,
          &instance->prepared, instance->variables))
    goto allocation_failed;
  for (u32 i = 0; i < script->variable_count; ++i)
  {
    const LDKScriptVariable *variable = &script->variables[i];
    const LDKSceneScriptValue *override = scene_script_index != UINT32_MAX ?
        ldk_scene_script_value_get(scene_script_index, variable->id) : NULL;
    LDKScriptVariable initial = *variable;
    if (variable->type == LDK_FIELD_ENTITY)
    {
      /* Without an explicit scene binding, an entity variable is null. */
      LDKEntity entity = override && override->type == LDK_FIELD_ENTITY ?
          override->entity : x_handle_null();
      instance->variables[i].value = (LDKFunctionValue){.type = LDK_FIELD_ENTITY,
          .entity = !x_handle_is_null(entity) && ldk_ecs_entity_is_alive(entity) ?
              entity : x_handle_null()};
      continue;
    }
    if (override && override->type == variable->type)
      snprintf(initial.initial, sizeof(initial.initial), "%s", override->value);
    LDKFunctionValue value;
    if (!s_variable_runtime_initial(&initial, &value) ||
        !ldki_script_slot_set(&instance->variables[i], value))
    {
      if (result) snprintf(result->error, sizeof(result->error),
          "Cannot initialize variable '%s'. Check its entity/asset reference or initial value.",
          script->variables[i].name);
      ldk_script_instance_destroy(instance);
      return NULL;
    }
  }
  return instance;

allocation_failed:
  ldk_script_instance_destroy(instance);
  ldki_script_error(result, "Cannot allocate script instance storage.");
  return NULL;
}

LDKScriptInstance *ldk_script_instance_create(const LDKScript *script, LDKScriptResult *result)
{
  return s_instance_create(script, result, UINT32_MAX);
}

void ldk_script_instance_destroy(LDKScriptInstance *instance)
{
  if (!instance || instance->executing) return;
  ldki_script_interpreter_clear(&instance->execution);
  while (instance->timers)
  {
    LDKScriptTimer *timer = instance->timers;
    instance->timers = timer->next;
    free(timer);
  }
  instance->timer_count = 0;
  ldki_script_resources_clear(&instance->runtime);
  if (instance->variables)
    for (u32 i = 0; i < instance->script.variable_count; ++i)
      if (instance->variables[i].text)
        x_strbuilder_destroy(instance->variables[i].text);
  free(instance->variables);
  x_arena_destroy(instance->runtime.strings);
  ldki_script_prepared_clear(&instance->prepared);
  ldk_script_clear(&instance->script);
  free(instance);
}

static bool s_instance_dispatch(LDKScriptInstance *instance,
    const LDKTypedEvent *event, LDKScriptResult *result)
{
  if (result) result->error[0] = 0;
  if (!instance || instance->executing)
    return ldki_script_error(result, "Invalid or reentrant script instance execution.");
  instance->executing = true;
  LDKScriptInstance *previous_owner = s_current_instance;
  s_current_instance = instance;
  bool starting = !strcmp(event->name, LDK_EVENT_SCENE_START_NAME);
  u32 local_steps = 0;
  u32 *steps = instance->tick_budget_active ? &instance->tick_steps : &local_steps;
  bool ok = true;
  for (u32 entry = 0; entry < instance->prepared.entry_count; ++entry)
  {
    u32 i = instance->prepared.entries[entry];
    const LDKFunctionMeta *meta = instance->prepared.nodes[i].meta;
    if (meta->signature != event->signature || strcmp(meta->name, event->name)) continue;
    LDKScriptResult entry_result = {0};
    bool executed = ldki_script_interpreter_run(&instance->execution, i, event,
        steps, &entry_result);
    instance->runtime.string_error = false;
    /* Independent entry points all receive the notification, even if a
     * preceding entry point fails. Preserve the first diagnostic. */
    if (!executed)
    {
      if (ok && result) *result = entry_result;
      ok = false;
      if (starting || *steps >= LDKI_SCRIPT_EXECUTION_BUDGET) break;
    }
  }
  /* All entry points have finished, including the error path. */
  LDKScriptRuntime *runtime = &instance->runtime;
  if (runtime->string_bytes > 1024u * 1024u)
  {
    x_arena_destroy(runtime->strings);
    runtime->strings = NULL;
  }
  else
    x_arena_reset_keep_head(runtime->strings);
  runtime->string_bytes = 0;
  runtime->string_error = false;
  s_current_instance = previous_owner;
  instance->executing = false;
  return ok;
}

/* Lifecycle hooks are engine-owned boundaries, not queued gameplay events.
 * The same interpreter dispatches their OnEvent entry points. */
static bool s_lifecycle_executing;

bool ldki_script_lifecycle_is_executing(void)
{
  return s_lifecycle_executing;
}

static bool s_instance_lifecycle(LDKScriptInstance *instance,
    const char *name, float delta_time, LDKScriptResult *result)
{
  const LDKFunctionMeta *meta = ldki_event_lifecycle_metadata_find(name);
  if (!instance || !meta || s_lifecycle_executing)
    return ldki_script_error(result, "Invalid or reentrant scene lifecycle event.");
  LDKTypedEvent event = {.signature = meta->signature, .count = meta->parameter_count};
  snprintf(event.name, sizeof(event.name), "%s", meta->name);
  if (event.count)
    event.args[0] = (LDKFunctionValue){.type = LDK_FIELD_FLOAT, .f32 = delta_time};
  s_lifecycle_executing = true;
  bool ok = s_instance_dispatch(instance, &event, result);
  s_lifecycle_executing = false;
  return ok;
}

static LDKScriptTimer **s_timer_find(LDKScriptInstance *instance, u64 id)
{
  if (!instance || !id) return NULL;
  for (LDKScriptTimer **link = &instance->timers; *link; link = &(*link)->next)
    if ((*link)->id == id) return link;
  return NULL;
}

static void s_timer_remove(LDKScriptInstance *instance, LDKScriptTimer **link)
{
  LDKScriptTimer *timer = *link;
  *link = timer->next;
  free(timer);
  --instance->timer_count;
}

u64 ldk_script_timer_start(float seconds, bool repeat, const char *tag)
{
  LDKScriptInstance *instance = s_current_instance;
  if (!instance || instance->timer_count >= S_SCRIPT_TIMER_LIMIT ||
      s_timer_next_id == UINT64_MAX || !isfinite(seconds) || seconds <= 0.0f ||
      !tag) return 0;
  size_t bytes = strlen(tag) + 1u;
  if (bytes > SIZE_MAX - sizeof(LDKScriptTimer)) return 0;
  LDKScriptTimer *timer = calloc(1, sizeof(*timer) + bytes);
  if (!timer) return 0;
  timer->id = ++s_timer_next_id;
  timer->interval = timer->remaining = seconds;
  timer->repeat = repeat;
  memcpy(timer->tag, tag, bytes);
  timer->next = instance->timers;
  instance->timers = timer;
  ++instance->timer_count;
  return timer->id;
}

bool ldk_script_timer_cancel(u64 timer)
{
  LDKScriptTimer **link = s_timer_find(s_current_instance, timer);
  if (!link) return false;
  s_timer_remove(s_current_instance, link);
  return true;
}

bool ldk_script_timer_pause(u64 timer)
{
  LDKScriptTimer **link = s_timer_find(s_current_instance, timer);
  if (!link) return false;
  (*link)->paused = true;
  return true;
}

bool ldk_script_timer_resume(u64 timer)
{
  LDKScriptTimer **link = s_timer_find(s_current_instance, timer);
  if (!link) return false;
  (*link)->paused = false;
  return true;
}

bool ldk_script_timer_is_alive(u64 timer)
{
  return s_timer_find(s_current_instance, timer) != NULL;
}

bool ldk_script_timer_is_paused(u64 timer)
{
  LDKScriptTimer **link = s_timer_find(s_current_instance, timer);
  return link && (*link)->paused;
}

float ldk_script_timer_remaining(u64 timer)
{
  LDKScriptTimer **link = s_timer_find(s_current_instance, timer);
  return link && (*link)->remaining > 0.0 ? (float)(*link)->remaining : 0.0f;
}

/* Called once at the beginning of a simulation tick, before any callbacks.
 * A timer created by an event or Scene.Update starts aging next tick. */
static void s_instance_timers_advance(LDKScriptInstance *instance, float delta_time)
{
  if (!instance || !isfinite(delta_time) || delta_time < 0.0f) return;
  for (LDKScriptTimer *timer = instance->timers; timer; timer = timer->next)
    if (!timer->paused) timer->remaining -= (double)delta_time;
}

/* Due timers are a private pending queue. Select the earliest deadline, with
 * creation order breaking ties. Never keep a pointer across dispatch: a
 * handler may cancel, pause, or create any timer owned by this instance. */
static bool s_instance_timer_dispatch(LDKScriptInstance *instance, LDKScriptResult *result)
{
  if (result) result->error[0] = 0;
  if (!instance || !instance->started || instance->executing || s_lifecycle_executing)
    return false;
  LDKScriptTimer **due = NULL;
  for (LDKScriptTimer **link = &instance->timers; *link; link = &(*link)->next)
  {
    LDKScriptTimer *timer = *link;
    if (timer->paused || timer->remaining > 0.0) continue;
    if (!due || timer->remaining < (*due)->remaining ||
        (timer->remaining == (*due)->remaining && timer->id < (*due)->id)) due = link;
  }
  if (!due) return false;
  const LDKFunctionMeta *meta = ldki_event_lifecycle_metadata_find(LDK_EVENT_TIMER_ELAPSED_NAME);
  if (!meta) return false;
  LDKScriptTimer *timer = *due;
  LDKTypedEvent event = {.signature = meta->signature, .count = 2u};
  snprintf(event.name, sizeof(event.name), "%s", meta->name);
  event.args[0] = (LDKFunctionValue){.type = LDK_FIELD_U64, .uint64 = timer->id};
  event.args[1].type = LDK_FIELD_STRING;
  /* A repeating timer may cancel itself while its event is in flight. */
  size_t bytes = strlen(timer->tag) + 1u;
  char *tag = s_string_alloc(&instance->runtime, bytes);
  if (tag)
    memcpy(tag, timer->tag, bytes);
  if (timer->repeat)
    timer->remaining = timer->interval - fmod(-timer->remaining, timer->interval);
  else
    s_timer_remove(instance, due);
  if (!tag)
  {
    instance->runtime.string_error = false;
    ldki_script_error(result, "Cannot copy timer tag.");
    return true;
  }
  event.args[1].string = tag;
  s_lifecycle_executing = true;
  if (!s_instance_dispatch(instance, &event, result) && result && !result->error[0])
    ldki_script_error(result, "Timer handler failed.");
  s_lifecycle_executing = false;
  return true;
}

bool ldk_script_instance_update(LDKScriptInstance *instance, float delta_time,
    LDKScriptResult *result)
{
  if (result) result->error[0] = 0;
  if (!instance || !instance->started || instance->executing || s_lifecycle_executing ||
      instance->tick_budget_active || !isfinite(delta_time) || delta_time < 0.0f)
    return ldki_script_error(result, "Invalid or reentrant script instance update.");
  s_instance_timers_advance(instance, delta_time);
  instance->tick_steps = 0;
  instance->tick_budget_active = true;
#ifdef LDK_EDITOR
  ldki_script_interpreter_debug_tick(&instance->execution);
#endif
  bool ok = true;
  for (u32 i = 0; i < S_SCRIPT_TIMER_DISPATCH_LIMIT && instance->tick_steps < LDKI_SCRIPT_EXECUTION_BUDGET; ++i)
  {
    LDKScriptResult timer_result = {0};
    if (!s_instance_timer_dispatch(instance, &timer_result)) break;
    if (timer_result.error[0])
    {
      if (ok && result) *result = timer_result;
      ok = false;
    }
  }
  instance->tick_budget_active = false;
  LDKScriptResult update_result = {0};
  if (!s_instance_lifecycle(instance, LDK_EVENT_SCENE_UPDATE_NAME, delta_time, &update_result))
  {
    if (ok && result) *result = update_result;
    ok = false;
  }
  return ok;
}

bool ldk_script_instance_start(LDKScriptInstance *instance, LDKScriptResult *result)
{
  if (!instance || instance->started)
    return ldki_script_error(result, "Script instance already started or invalid.");
  instance->started = s_instance_lifecycle(instance, LDK_EVENT_SCENE_START_NAME, 0.0f, result);
  return instance->started;
}

bool ldk_script_instance_event(LDKScriptInstance *instance,
    const LDKTypedEvent *event, LDKScriptResult *result)
{
  if (!instance || !instance->started || !event ||
      !memchr(event->name, 0, sizeof(event->name)) ||
      event->count > LDK_FUNCTION_PARAMETER_CAPACITY)
    return ldki_script_error(result, "Invalid event or inactive script instance.");
  const LDKFunctionMeta *meta = ldk_event_metadata_find(event->name);
  if (!ldk_event_metadata_can_emit(meta) || meta->signature != event->signature ||
      meta->parameter_count != event->count)
    return ldki_script_error(result, "Unknown, receive-only event or changed event signature.");
  for (u32 i = 0; i < event->count; ++i)
    if (event->args[i].type != meta->parameters[i].type ||
        (event->args[i].type == LDK_FIELD_STRING &&
         !event->args[i].string))
      return ldki_script_error(result, "Invalid event argument.");
  return s_instance_dispatch(instance, event, result);
}

bool ldk_script_scene_start(const LDKScript *script, LDKScriptResult *result)
{
  LDKScriptInstance *instance = ldk_script_instance_create(script, result);
  if (!instance) return false;
  bool ok = ldk_script_instance_start(instance, result);
  ldk_script_instance_destroy(instance);
  return ok;
}

static LDKScriptInstance *s_scene_scripts[LDK_SCENE_SCRIPT_CAPACITY];
static u32 s_scene_script_count;
static u32 s_scene_timer_cursor;
static bool s_scene_script_transition;

static bool s_scene_scripts_busy(void)
{
  if (s_scene_script_transition || s_lifecycle_executing) return true;
  for (u32 i = 0; i < s_scene_script_count; ++i)
    if (s_scene_scripts[i]->executing) return true;
  return false;
}
static LDKScript *s_play_override;
static LDKAssetPath s_play_override_path;
static LDKAssetPath s_play_scene_path;

bool ldk_script_play_scene_path_set(const char *path)
{
  s_play_scene_path = (LDKAssetPath){0};
  if (!path) return true;
  size_t length = strlen(path);
  char logical[LDK_ASSET_PATH_MAX_LENGTH + 1u];
  if (length >= sizeof(logical)) return false;
  for (size_t i = 0; i <= length; ++i)
    logical[i] = path[i] == '\\' ? '/' : path[i];
  return ldk_asset_path_set(&s_play_scene_path, logical);
}

void ldk_script_play_override_clear(void)
{
  ldk_script_clear(s_play_override);
  free(s_play_override);
  s_play_override = NULL;
  s_play_override_path = (LDKAssetPath){0};
  s_play_scene_path = (LDKAssetPath){0};
}

bool ldk_script_play_override_set(const char *reference,
    const LDKScript *script, LDKScriptResult *result)
{
  const LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath path = {0};
  if (!reference || !reference[0] || !source ||
      !ldk_asset_source_reference_resolve(source, reference, &path))
    return ldki_script_error(result, "Cannot resolve Play script reference.");
  if (!ldk_script_validate(script, result)) return false;

  LDKScript *snapshot = calloc(1, sizeof(*snapshot));
  if (!snapshot || !ldk_script_copy(snapshot, script))
  {
    free(snapshot);
    return ldki_script_error(result, "Cannot allocate Play script snapshot.");
  }
  ldk_script_play_override_clear();
  s_play_override = snapshot;
  s_play_override_path = path;
  return true;
}

static const LDKScript *s_play_override_find(const char *reference)
{
  if (!s_play_override) return NULL;
  const LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath path = {0};
  if (!source || !ldk_asset_source_reference_resolve(source, reference, &path) ||
      strcmp(path.buf, s_play_override_path.buf) != 0)
    return NULL;
  return s_play_override;
}

static bool s_scene_script_event(const LDKEvent *event, void *user)
{
  (void)user;
  const LDKTypedEvent *payload = ldk_event_typed_get(event);
  if (payload && ldk_game_instance_is_started())
    for (u32 i = 0; i < s_scene_script_count; ++i)
    {
      LDKScriptResult result = {0};
      if (!ldk_script_instance_event(s_scene_scripts[i], payload, &result))
        ldk_log_error("[Script] Event '%s': %s\n", payload->name, result.error);
      if (ldki_engine_game_stop_requested()) break;
    }
  return false;
}

void ldki_script_current_scene_tick_begin(float delta_time)
{
  s_scene_timer_cursor = 0;
  for (u32 i = 0; i < s_scene_script_count; ++i)
  {
    LDKScriptInstance *instance = s_scene_scripts[i];
    s_instance_timers_advance(instance, delta_time);
    instance->tick_steps = 0;
#ifdef LDK_EDITOR
    ldki_script_interpreter_debug_tick(&instance->execution);
#endif
    instance->tick_budget_active = true;
  }
}

bool ldki_script_current_scene_tick_can_dispatch(void)
{
  /* Do not partially deliver a queued broadcast to only some instances. */
  for (u32 i = 0; i < s_scene_script_count; ++i)
    if (s_scene_scripts[i]->tick_steps >= LDKI_SCRIPT_EXECUTION_BUDGET) return false;
  return true;
}

bool ldki_script_current_scene_timer_dispatch(void)
{
  for (u32 i = 0; i < s_scene_script_count; ++i)
  {
    u32 index = (s_scene_timer_cursor + i) % s_scene_script_count;
    LDKScriptInstance *instance = s_scene_scripts[index];
    if (!instance->tick_budget_active || instance->tick_steps >= LDKI_SCRIPT_EXECUTION_BUDGET) continue;
    LDKScriptResult result = {0};
    bool dispatched = s_instance_timer_dispatch(instance, &result);
    if (result.error[0]) ldk_log_error("[Script] Timer.Elapsed: %s\n", result.error);
    if (dispatched)
    {
      s_scene_timer_cursor = (index + 1u) % s_scene_script_count;
      return true;
    }
  }
  return false;
}

void ldki_script_current_scene_tick_end(void)
{
  for (u32 i = 0; i < s_scene_script_count; ++i)
    s_scene_scripts[i]->tick_budget_active = false;
}

void ldki_script_current_scene_update(float delta_time)
{
  for (u32 i = 0; i < s_scene_script_count; ++i)
  {
    LDKScriptResult result = {0};
    if (!s_instance_lifecycle(s_scene_scripts[i], LDK_EVENT_SCENE_UPDATE_NAME, delta_time, &result))
      ldk_log_error("[Script] Scene.Update: %s\n", result.error);
    if (ldki_engine_game_stop_requested()) break;
  }
}

static bool s_scene_instance_has_ui(const LDKScriptInstance *instance)
{
  for (u32 entry = 0; entry < instance->prepared.entry_count; ++entry)
  {
    u32 i = instance->prepared.entries[entry];
    if (!strcmp(instance->prepared.nodes[i].meta->name, LDK_EVENT_SCENE_UI_NAME)) return true;
  }
  return false;
}

bool ldki_script_current_scene_has_ui(void)
{
  for (u32 i = 0; i < s_scene_script_count; ++i)
    if (s_scene_instance_has_ui(s_scene_scripts[i])) return true;
  return false;
}

bool ldk_script_instance_ui(LDKScriptInstance *instance, LDKUIContext *ui,
    float delta_time, LDKScriptResult *result)
{
  if (!instance || !instance->started || instance->executing || !ui || !ui->id_stack ||
      !ui->frame_index || s_script_ui || !isfinite(delta_time) || delta_time < 0.0f)
    return ldki_script_error(result, "Invalid or reentrant script UI frame.");
  s_script_ui = ui;
  s_script_ui_owner = instance;
  if (!instance->ui_namespace)
  {
    instance->ui_namespace = ++s_ui_next_namespace;
    /* Unique namespaces isolate controls without clearing another script's focus. */
  }
  u32 keys[] = {0x53435255u, (u32)instance->ui_namespace, (u32)(instance->ui_namespace >> 32)};
  u32 pushed = 0;
  for (; pushed < 3u; ++pushed)
    if (!ldki_script_ui_id_push(ui, keys[pushed])) break;
  bool ok = pushed == 3u ? s_instance_lifecycle(instance, LDK_EVENT_SCENE_UI_NAME, delta_time, result) :
      ldki_script_error(result, "Cannot allocate UI instance ID scope.");
  while (pushed) { ldk_ui_pop_id(ui); --pushed; }
  s_script_ui_owner = NULL;
  s_script_ui = NULL;
  return ok;
}

void ldki_script_current_scene_ui(LDKUIContext *ui, float delta_time)
{
  for (u32 i = 0; i < s_scene_script_count; ++i)
  {
    LDKScriptInstance *instance = s_scene_scripts[i];
    if (!s_scene_instance_has_ui(instance)) continue;
    LDKScriptResult result = {0};
#ifdef LDK_EDITOR
    ldki_script_interpreter_debug_tick(&instance->execution);
#endif
    if (!ldk_script_instance_ui(instance, ui, delta_time, &result))
      ldk_log_error("[Script] Scene.UI: %s\n", result.error);
    if (ldki_engine_game_stop_requested()) break;
  }
}

static void s_scene_scripts_clear(void)
{
  LDKEventQueue *queue = ldk_module_get(LDK_MODULE_EVENT);
  ldk_event_handler_remove(queue, s_scene_script_event);
  ldki_script_ui_capture_set(false, false);
  /* Run all Stop callbacks before destroying any instance-owned resources. */
  for (u32 i = s_scene_script_count; i > 0; --i)
  {
    LDKScriptInstance *instance = s_scene_scripts[i - 1u];
    LDKScriptResult result = {0};
    if (instance->started && !s_instance_lifecycle(instance, LDK_EVENT_SCENE_STOP_NAME, 0.0f, &result))
      ldk_log_error("[Script] Scene.Stop: %s\n", result.error);
  }
  while (s_scene_script_count)
  {
    u32 i = --s_scene_script_count;
    ldk_script_instance_destroy(s_scene_scripts[i]);
    s_scene_scripts[i] = NULL;
  }
  s_scene_timer_cursor = 0;
}

void ldk_script_current_scene_stop(void)
{
  if (!s_scene_script_count || s_scene_scripts_busy()) return;
  s_scene_script_transition = true;
  s_scene_scripts_clear();
  s_scene_script_transition = false;
}

bool ldk_script_current_scene_start(void)
{
  if (s_scene_scripts_busy()) return false;
  ldk_script_current_scene_stop();
  if (ldk_scene_manager_current(ldk_module_get(LDK_MODULE_SCENE_MANAGER)))
    s_play_scene_path = (LDKAssetPath){0};
  const LDKSceneProperties *properties = ldk_scene_properties_get();
  if (!properties || !properties->script_count) return true;
  if (properties->script_count > LDK_SCENE_SCRIPT_CAPACITY) return false;
  const LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath paths[LDK_SCENE_SCRIPT_CAPACITY] = {0};
  LDKScriptResult result = {0};
  u32 count = properties->script_count;
  s_scene_script_transition = true;
  /* Prepare every graph before executing any Start callback. */
  for (u32 i = 0; i < count; ++i)
  {
    const char *reference = properties->scripts[i].buf;
    if (!source || !ldk_asset_source_reference_resolve(source, reference, &paths[i]))
    {
      ldki_script_error(&result, "Cannot resolve scene script reference.");
      goto failed;
    }
    for (u32 j = 0; j < i; ++j)
      if (!strcmp(paths[i].buf, paths[j].buf))
      {
        ldki_script_error(&result, "Duplicate scene script asset.");
        goto failed;
      }
    const LDKScript *snapshot = s_play_override_find(reference);
    LDKScriptInstance *instance = NULL;
    if (snapshot) instance = s_instance_create(snapshot, &result, i);
    else
    {
      LDKScript *script = calloc(1, sizeof(*script));
      if (!script) { ldki_script_error(&result, "Cannot allocate scene script."); goto failed; }
      if (ldk_script_load(reference, script, &result))
        instance = s_instance_create(script, &result, i);
      ldk_script_clear(script);
      free(script);
    }
    if (!instance) goto failed;
#ifdef LDK_EDITOR
    instance->debug_path = paths[i];
    instance->debug_snapshot = snapshot != NULL;
#endif
    s_scene_scripts[s_scene_script_count++] = instance;
  }
  if (!ldk_game_instance_is_started() ||
      !ldk_event_handler_try_add(ldk_module_get(LDK_MODULE_EVENT), s_scene_script_event,
          LDK_EVENT_TYPE_CUSTOM, NULL))
  {
    ldki_script_error(&result, "Cannot register scene script event handler.");
    goto failed;
  }
  for (u32 i = 0; i < count; ++i)
  {
    if (!ldk_script_instance_start(s_scene_scripts[i], &result)) goto failed;
    if (ldki_engine_game_stop_requested()) break;
  }
  s_scene_script_transition = false;
  return true;

failed:
  ldk_log_error("[Script] Scene startup: %s\n", result.error);
  s_scene_scripts_clear();
  s_scene_script_transition = false;
  return false;
}

#ifdef LDK_EDITOR
static LDKScriptInstance *s_scene_debug_find(const char *reference)
{
  const LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath path = {0};
  if (!reference || !reference[0] || !source ||
      !ldk_asset_source_reference_resolve(source, reference, &path)) return NULL;
  for (u32 i = 0; i < s_scene_script_count; ++i)
    if (!strcmp(path.buf, s_scene_scripts[i]->debug_path.buf)) return s_scene_scripts[i];
  return NULL;
}

bool ldk_script_scene_debug_info(const char *reference, bool *from_snapshot)
{
  LDKScriptInstance *instance = s_scene_debug_find(reference);
  if (!instance) return false;
  if (from_snapshot) *from_snapshot = instance->debug_snapshot;
  return true;
}

LDKScriptDebugState ldk_script_scene_debug_node(const char *reference, u32 node_id)
{
  LDKScriptInstance *instance = s_scene_debug_find(reference);
  if (!instance) return LDK_SCRIPT_DEBUG_NONE;
  return ldki_script_interpreter_debug_node(&instance->execution, node_id);
}
#endif

static LDKSceneManager *s_script_scene_manager(void)
{
  return ldk_module_get(LDK_MODULE_SCENE_MANAGER);
}

u32 ldk_script_scene_count(void)
{
  return ldk_scene_manager_count(s_script_scene_manager());
}

u32 ldk_script_scene_current(void)
{
  LDKSceneManager *manager = s_script_scene_manager();
  const LDKScene *scene = ldk_scene_manager_current(manager);
  if (!scene && s_play_scene_path.length)
    scene = ldk_scene_manager_find(manager, s_play_scene_path.buf);
  return scene ? scene->index : UINT32_MAX;
}

const char *ldk_script_scene_current_path(void)
{
  const LDKScene *scene = ldk_scene_manager_current(s_script_scene_manager());
  return scene ? scene->path.buf : s_play_scene_path.buf;
}

const char *ldk_script_scene_name(u32 index)
{
  const LDKScene *scene = ldk_scene_manager_at(s_script_scene_manager(), index);
  return scene ? scene->name.buf : "";
}

const char *ldk_script_scene_path(u32 index)
{
  const LDKScene *scene = ldk_scene_manager_at(s_script_scene_manager(), index);
  return scene ? scene->path.buf : "";
}

u32 ldk_script_scene_find(const char *path)
{
  const LDKScene *scene = ldk_scene_manager_find(s_script_scene_manager(), path);
  return scene ? scene->index : UINT32_MAX;
}

bool ldk_script_scene_load_index(u32 index)
{
  return ldk_scene_manager_load(s_script_scene_manager(), index, NULL) != NULL;
}

bool ldk_script_scene_load(const char *path)
{
  return ldk_scene_manager_load_path(s_script_scene_manager(), path, NULL) != NULL;
}

bool ldk_script_scene_load_next(void)
{
  LDKSceneManager *manager = s_script_scene_manager();
  if (manager && !manager->current_scene && !manager->has_pending_scene)
  {
    u32 index = ldk_script_scene_current();
    return index != UINT32_MAX && ldk_script_scene_load_index(index + 1u);
  }
  return ldk_scene_manager_load_next(manager, NULL) != NULL;
}

bool ldk_script_scene_reload(void)
{
  u32 index = ldk_script_scene_current();
  return index != UINT32_MAX && ldk_script_scene_load_index(index);
}

void ldki_script_debug_submit(bool has_main_camera)
{
  for (u32 i = 0; i < s_scene_script_count; ++i)
    ldki_script_runtime_debug_submit(&s_scene_scripts[i]->runtime, has_main_camera);
}
