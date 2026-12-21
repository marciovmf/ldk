#include <ldk.h>
#include "../ldk_engine_internal.h"
#include <module/ldk_eventqueue.h>
#include <stdx/stdx_log.h>
#include <stdlib.h>
#include <string.h>

typedef struct LDKQueuedEvent
{
  LDKEvent event;
  void *owned_payload;
  bool discarded;
} LDKQueuedEvent;

typedef struct LDKEventRegistration
{
  LDKEventHandler callback;
  LDKEventType mask;
  void *data;
} LDKEventRegistration;

bool ldk_event_queue_initialize(LDKEventQueue *queue)
{
  if (!queue) return false;
  memset(queue, 0, sizeof(*queue));
  queue->events = x_array_create(sizeof(LDKQueuedEvent), 256u);
  queue->handlers = x_array_create(sizeof(LDKEventRegistration), 32u);
  if (!queue->events || !queue->handlers)
  {
    ldk_event_queue_terminate(queue);
    return false;
  }
  return true;
}

void ldk_event_queue_terminate(LDKEventQueue *queue)
{
  if (!queue) return;
  if (queue->broadcasting)
  {
    ldk_log_error("Cannot terminate event queue during dispatch.\n");
    return;
  }
  ldk_event_queue_clear(queue);
  if (queue->events) x_array_destroy(queue->events);
  if (queue->handlers) x_array_destroy(queue->handlers);
  memset(queue, 0, sizeof(*queue));
}

u32 ldk_event_queue_count(const LDKEventQueue *queue)
{
  return queue && queue->events ? x_array_count(queue->events) : 0u;
}

u32 ldk_event_handler_count(const LDKEventQueue *queue)
{
  if (!queue || !queue->handlers) return 0u;
  u32 count = 0;
  for (u32 i = 0; i < x_array_count(queue->handlers); ++i)
  {
    const LDKEventRegistration *registration = x_array_get(queue->handlers, i);
    if (registration->callback) ++count;
  }
  return count;
}

static bool s_event_is_typed(const LDKEvent *event)
{
  return event->type == LDK_EVENT_TYPE_CUSTOM &&
      event->custom_event.type == LDK_CUSTOM_EVENT_TYPED;
}

const LDKTypedEvent *ldk_event_typed_get(const LDKEvent *event)
{
  return event && s_event_is_typed(event) ? event->custom_event.data : NULL;
}

static bool s_event_push(LDKEventQueue *queue, const LDKEvent *event,
    void *owned_payload)
{
  if (!queue || !queue->events || !event ||
      x_array_count(queue->events) == UINT32_MAX)
    return false;
  LDKQueuedEvent entry = {*event, owned_payload, false};
  return x_array_add_range(queue->events, &entry, 1u) == XARRAY_OK;
}

void ldk_event_push(LDKEventQueue *queue, LDKEvent *event)
{
  /* The typed subtype is reserved for the copying API. Legacy custom
   * events keep their existing borrowed-pointer contract. */
  if (!event || s_event_is_typed(event) || !s_event_push(queue, event, NULL))
    ldk_log_error("Failed to push event (invalid event or allocation failed).\n");
}

bool ldk_event_queue_push_typed(LDKEventQueue *queue, const char *name,
    u32 signature, const LDKFunctionValue *args, u32 count)
{
  if (!queue || !queue->events || !name || !name[0] || strlen(name) >= LDK_FUNCTION_NAME_CAPACITY ||
      !signature || count > LDK_FUNCTION_PARAMETER_CAPACITY || (count && !args) ||
      ldki_event_lifecycle_metadata_find(name))
    return false;
  /* Store text after the fixed payload so discard and delivery share one free. */
  size_t lengths[LDK_FUNCTION_PARAMETER_CAPACITY] = {0};
  size_t bytes = sizeof(LDKTypedEvent);
  for (u32 i = 0; i < count; ++i)
  {
    if (args[i].type != LDK_FIELD_STRING)
      continue;
    if (!args[i].string)
      return false;
    lengths[i] = strlen(args[i].string) + 1u;
    if (lengths[i] > SIZE_MAX - bytes)
      return false;
    bytes += lengths[i];
  }
  if (queue->typed_pending_limit && queue->typed_pending >= queue->typed_pending_limit)
  {
    if (!queue->typed_overload_reported)
      ldk_log_error("[Event] Typed event backlog limit reached; new events rejected.\n");
    queue->typed_overload_reported = true;
    return false;
  }
  LDKTypedEvent *payload = calloc(1, bytes);
  if (!payload) return false;
  memcpy(payload->name, name, strlen(name) + 1u);
  payload->signature = signature;
  payload->count = count;
  char *text = (char *)(payload + 1);
  for (u32 i = 0; i < count; ++i)
  {
    payload->args[i] = args[i];
    if (lengths[i])
    {
      memcpy(text, args[i].string, lengths[i]);
      payload->args[i].string = text;
      text += lengths[i];
    }
  }
  LDKEvent event = {.type = LDK_EVENT_TYPE_CUSTOM};
  event.custom_event.type = LDK_CUSTOM_EVENT_TYPED;
  event.custom_event.tag = signature;
  event.custom_event.data = payload;
  if (!s_event_push(queue, &event, payload))
  {
    free(payload);
    return false;
  }
  ++queue->typed_pending;
  return true;
}

bool ldk_event_emit(const char *name, u32 signature,
    const LDKFunctionValue *args, u32 count)
{
  if (!ldk_game_instance_is_started()) return false;
  /* Paused callers outside engine callbacks cannot enqueue gameplay events.
   * The engine discards queued typed events at a paused simulation boundary. */
  if (ldk_game_instance_is_paused() && !ldk_game_instance_is_updating())
    return false;
  const LDKFunctionMeta *meta = ldk_event_metadata_find(name);
  if (!ldk_event_metadata_can_emit(meta) || meta->signature != signature || meta->parameter_count != count ||
      count > LDK_FUNCTION_PARAMETER_CAPACITY || (count && !args)) return false;
  for (u32 i = 0; i < count; ++i)
    if (args[i].type != meta->parameters[i].type) return false;
  LDKEventQueue *queue = ldk_module_get(LDK_MODULE_EVENT);
  if (!ldk_event_queue_push_typed(queue, name, signature, args, count))
  {
    if (!queue || !queue->typed_overload_reported)
      ldk_log_error("[Event] '%s' rejected: cannot queue payload.\n", name);
    return false;
  }
  return true;
}

void ldk_event_queue_clear(LDKEventQueue *queue)
{
  if (!queue || !queue->events || queue->broadcasting) return;
  for (u32 i = 0; i < x_array_count(queue->events); ++i)
  {
    LDKQueuedEvent *entry = x_array_get(queue->events, i);
    free(entry->owned_payload);
  }
  x_array_clear(queue->events);
  queue->typed_pending = 0;
  queue->typed_overload_reported = false;
}

bool ldk_event_handler_try_add(LDKEventQueue *queue, LDKEventHandler handler,
    LDKEventType mask, void *data)
{
  if (!queue || !queue->handlers || !handler ||
      x_array_count(queue->handlers) == UINT32_MAX)
    return false;
  LDKEventRegistration registration = {handler, mask, data};
  return x_array_add_range(queue->handlers, &registration, 1u) == XARRAY_OK;
}

void ldk_event_handler_add(LDKEventQueue *queue, LDKEventHandler handler,
    LDKEventType mask, void *data)
{
  if (!ldk_event_handler_try_add(queue, handler, mask, data))
    ldk_log_error("Failed to register event handler (invalid handler or allocation failed).\n");
}

static void s_event_handlers_compact(LDKEventQueue *queue)
{
  LDKEventRegistration *registrations = x_array_data(queue->handlers);
  u32 count = x_array_count(queue->handlers);
  u32 write = 0;
  for (u32 i = 0; i < count; ++i)
    if (registrations[i].callback)
      registrations[write++] = registrations[i];
  if (write < count)
    x_array_delete_range(queue->handlers, write, count - 1u);
}

void ldk_event_handler_remove(LDKEventQueue *queue, LDKEventHandler handler)
{
  if (!queue || !queue->handlers || !handler) return;
  /* Keep indices stable during dispatch, but invalidate the registration
   * immediately: the owner may free its callback data after removal. */
  for (u32 i = 0; i < x_array_count(queue->handlers); ++i)
  {
    LDKEventRegistration *registration = x_array_get(queue->handlers, i);
    if (registration->callback == handler)
      *registration = (LDKEventRegistration){0};
  }
  if (!queue->broadcasting) s_event_handlers_compact(queue);
}

LDKEventType ldk_event_handler_mask_get(LDKEventQueue *queue,
    LDKEventHandler handler)
{
  if (queue && queue->handlers && handler)
    for (u32 i = 0; i < x_array_count(queue->handlers); ++i)
    {
      const LDKEventRegistration *registration = x_array_get(queue->handlers, i);
      if (registration->callback == handler) return registration->mask;
    }
  return LDK_EVENT_TYPE_NONE;
}

void ldk_event_handler_mask_set(LDKEventQueue *queue, LDKEventHandler handler,
    LDKEventType mask)
{
  if (!queue || !queue->handlers || !handler) return;
  for (u32 i = 0; i < x_array_count(queue->handlers); ++i)
  {
    LDKEventRegistration *registration = x_array_get(queue->handlers, i);
    if (registration->callback == handler)
    {
      registration->mask = mask;
      break;
    }
  }
}

static void s_event_deliver(LDKEventQueue *queue, const LDKEvent *event,
    bool typed)
{
  /* Snapshot the number of registrations, not pointers into the array.
   * Appended registrations begin with the next event. Removed entries
   * remain tombstones until the end of the batch. */
  u32 count = x_array_count(queue->handlers);
  for (u32 i = 0; i < count; ++i)
  {
    LDKEventRegistration registration =
        *(LDKEventRegistration *)x_array_get(queue->handlers, i);
    if (registration.callback && (registration.mask & event->type) &&
        registration.callback(event, registration.data) && !typed)
      return;
  }
}

static bool s_event_broadcast(LDKEventQueue *queue, bool typed, bool deliver,
    u32 max_events, LDKEventDispatchContinue can_continue, void *user)
{
  if (!queue || !queue->events || !queue->handlers || queue->broadcasting)
    return false;
  queue->broadcasting = true;
  bool completed = true;
  u32 delivered = 0;
  u32 count = x_array_count(queue->events);
  for (u32 i = 0; i < count; ++i)
  {
    /* A callback may grow either array. Keep the current event by value;
     * its independently allocated typed payload remains valid. */
    LDKQueuedEvent entry = *(LDKQueuedEvent *)x_array_get(queue->events, i);
    if (entry.discarded || s_event_is_typed(&entry.event) != typed)
      continue;
    if (deliver && typed && (delivered >= max_events ||
            (can_continue && !can_continue(user))))
    {
      completed = false;
      break;
    }
    /* Mark before callbacks: a callback can request a discard or grow the
     * array. Keep the payload alive until compaction. */
    ((LDKQueuedEvent *)x_array_get(queue->events, i))->discarded = true;
    if (typed) --queue->typed_pending;
    if (deliver)
    {
      ++delivered;
      s_event_deliver(queue, &entry.event, typed);
    }
  }
  /* Compact once, freeing processed events and entries explicitly discarded
   * by a callback. Events appended after a discard request are preserved. */
  u32 end = x_array_count(queue->events);
  LDKQueuedEvent *entries = x_array_data(queue->events);
  u32 write = 0;
  for (u32 i = 0; i < end; ++i)
  {
    if (entries[i].discarded)
      free(entries[i].owned_payload);
    else
      entries[write++] = entries[i];
  }
  if (write < end)
    x_array_delete_range(queue->events, write, end - 1u);
  s_event_handlers_compact(queue);
  queue->discard_typed = false;
  queue->broadcasting = false;
  if (!queue->typed_pending_limit || queue->typed_pending <= queue->typed_pending_limit / 2u)
    queue->typed_overload_reported = false;
  return completed;
}

void ldk_event_queue_broadcast(LDKEventQueue *queue)
{
  s_event_broadcast(queue, false, true, UINT32_MAX, NULL, NULL);
}

void ldk_event_queue_broadcast_typed(LDKEventQueue *queue, bool deliver)
{
  if (queue && queue->broadcasting && !deliver)
  {
    /* Discard only the events present at this request. PLAY can be entered
     * inside an editor frame callback: its new Scene Start events must not
     * be discarded together with notifications from the previous session.
     * Defer freeing the payloads until the active broadcast returns. */
    queue->discard_typed = true;
    u32 count = ldk_event_queue_count(queue);
    for (u32 i = 0; i < count; ++i)
    {
      LDKQueuedEvent *entry = x_array_get(queue->events, i);
      if (!entry->discarded && s_event_is_typed(&entry->event))
      {
        entry->discarded = true;
        --queue->typed_pending;
      }
    }
    return;
  }
  s_event_broadcast(queue, true, deliver, UINT32_MAX, NULL, NULL);
}

void ldk_event_queue_typed_pending_limit_set(LDKEventQueue *queue, u32 limit)
{
  if (!queue) return;
  queue->typed_pending_limit = limit;
  queue->typed_overload_reported = false;
}

bool ldk_event_queue_broadcast_typed_limited(LDKEventQueue *queue,
    u32 max_events, LDKEventDispatchContinue can_continue, void *user)
{
  return s_event_broadcast(queue, true, true, max_events, can_continue, user);
}
