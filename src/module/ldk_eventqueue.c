#include <ldk.h>
#include <module/ldk_eventqueue.h>
#include <stdx/stdx_log.h>
#include <stdlib.h>
#include <string.h>

bool ldk_event_queue_initialize(LDKEventQueue *queue)
{
  if (!queue) return false;
  memset(queue, 0, sizeof(*queue));
  return true;
}

void ldk_event_queue_terminate(LDKEventQueue *queue)
{
  ldk_event_queue_clear(queue);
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
  if (!queue || !event || queue->numEvents >= LDK_EVENT_QUEUE_SIZE)
    return false;
  u32 index = queue->numEvents++;
  queue->events[index] = *event;
  queue->owned_payloads[index] = owned_payload;
  return true;
}

void ldk_event_push(LDKEventQueue *queue, LDKEvent *event)
{
  /* The typed subtype is reserved for the copying API. Legacy custom
   * events keep their existing borrowed-pointer contract. */
  if (!event || s_event_is_typed(event) || !s_event_push(queue, event, NULL))
    ldk_log_error("Failed to push event (invalid event or queue full).\n");
}

bool ldk_event_queue_push_typed(LDKEventQueue *queue, const char *name,
    u32 signature, const LDKFunctionValue *args, u32 count)
{
  if (!queue || !name || !name[0] || strlen(name) >= LDK_FUNCTION_NAME_CAPACITY ||
      !signature || count > LDK_FUNCTION_PARAMETER_CAPACITY || (count && !args) ||
      queue->numEvents >= LDK_EVENT_QUEUE_SIZE)
    return false;
  for (u32 i = 0; i < count; ++i)
    if (args[i].type == LDK_FIELD_STRING &&
        !memchr(args[i].string, 0, sizeof(args[i].string))) return false;
  LDKTypedEvent *payload = calloc(1, sizeof(*payload));
  if (!payload) return false;
  memcpy(payload->name, name, strlen(name) + 1u);
  payload->signature = signature;
  payload->count = count;
  if (count) memcpy(payload->args, args, count * sizeof(*args));
  LDKEvent event = {.type = LDK_EVENT_TYPE_CUSTOM};
  event.custom_event.type = LDK_CUSTOM_EVENT_TYPED;
  event.custom_event.tag = signature;
  event.custom_event.data = payload;
  if (!s_event_push(queue, &event, payload))
  {
    free(payload);
    return false;
  }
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
  if (!meta || meta->signature != signature || meta->parameter_count != count ||
      count > LDK_FUNCTION_PARAMETER_CAPACITY || (count && !args)) return false;
  for (u32 i = 0; i < count; ++i)
    if (args[i].type != meta->parameters[i].type) return false;
  return ldk_event_queue_push_typed(ldk_module_get(LDK_MODULE_EVENT),
      name, signature, args, count);
}

void ldk_event_queue_clear(LDKEventQueue *queue)
{
  if (!queue || queue->broadcasting) return;
  for (u32 i = 0; i < queue->numEvents; ++i)
  {
    free(queue->owned_payloads[i]);
    queue->owned_payloads[i] = NULL;
  }
  queue->numEvents = 0;
}

void ldk_event_handler_add(LDKEventQueue *queue, LDKEventHandler handler,
    LDKEventType mask, void *data)
{
  if (!queue || !handler || queue->numHandlers >= LDK_EVENT_HANDLERS_MAX)
  {
    ldk_log_error("Failed to register event handler (invalid handler or registry full).\n");
    return;
  }
  u32 index = queue->numHandlers++;
  queue->callbacks[index] = handler;
  queue->data[index] = data;
  queue->mask[index] = mask;
}

void ldk_event_handler_remove(LDKEventQueue *queue, LDKEventHandler handler)
{
  if (!queue) return;
  u32 write = 0;
  for (u32 i = 0; i < queue->numHandlers; ++i)
  {
    if (queue->callbacks[i] == handler) continue;
    queue->callbacks[write] = queue->callbacks[i];
    queue->data[write] = queue->data[i];
    queue->mask[write] = queue->mask[i];
    ++write;
  }
  for (u32 i = write; i < queue->numHandlers; ++i)
  {
    queue->callbacks[i] = NULL;
    queue->mask[i] = LDK_EVENT_TYPE_NONE;
    queue->data[i] = NULL;
  }
  queue->numHandlers = write;
}

LDKEventType ldk_event_handler_mask_get(LDKEventQueue *queue,
    LDKEventHandler handler)
{
  if (queue)
    for (u32 i = 0; i < queue->numHandlers; ++i)
      if (queue->callbacks[i] == handler) return queue->mask[i];
  return LDK_EVENT_TYPE_NONE;
}

void ldk_event_handler_mask_set(LDKEventQueue *queue, LDKEventHandler handler,
    LDKEventType mask)
{
  if (!queue) return;
  for (u32 i = 0; i < queue->numHandlers; ++i)
    if (queue->callbacks[i] == handler)
    {
      queue->mask[i] = mask;
      break;
    }
}

static void s_event_deliver(LDKEventQueue *queue, const LDKEvent *event,
    bool typed)
{
  /* Snapshot registrations per event. A listener removed during the callback
   * is not invoked afterwards. Added listeners begin with the next event. */
  LDKEventHandler callbacks[LDK_EVENT_HANDLERS_MAX];
  void *data[LDK_EVENT_HANDLERS_MAX];
  u32 count = queue->numHandlers;
  memcpy(callbacks, queue->callbacks, count * sizeof(*callbacks));
  memcpy(data, queue->data, count * sizeof(*data));
  for (u32 i = 0; i < count; ++i)
    for (u32 j = 0; j < queue->numHandlers; ++j)
      if (queue->callbacks[j] == callbacks[i] && queue->data[j] == data[i])
      {
        if ((queue->mask[j] & event->type) && callbacks[i](event, data[i]) && !typed)
          return;
        break;
      }
}

static void s_event_broadcast(LDKEventQueue *queue, bool typed, bool deliver)
{
  if (!queue || queue->broadcasting) return;
  queue->broadcasting = true;
  u32 count = queue->numEvents;
  u32 write = 0;
  for (u32 i = 0; i < count; ++i)
  {
    if (s_event_is_typed(&queue->events[i]) != typed)
    {
      queue->events[write] = queue->events[i];
      queue->owned_payloads[write++] = queue->owned_payloads[i];
      continue;
    }
    if (deliver) s_event_deliver(queue, &queue->events[i], typed);
    free(queue->owned_payloads[i]);
  }
  /* Pushes from handlers append past the snapshot, never reenter this batch. */
  for (u32 i = count; i < queue->numEvents; ++i)
  {
    queue->events[write] = queue->events[i];
    queue->owned_payloads[write++] = queue->owned_payloads[i];
  }
  for (u32 i = write; i < queue->numEvents; ++i)
    queue->owned_payloads[i] = NULL;
  queue->numEvents = write;
  queue->broadcasting = false;
  if (queue->discard_typed)
  {
    queue->discard_typed = false;
    s_event_broadcast(queue, true, false);
  }
}

void ldk_event_queue_broadcast(LDKEventQueue *queue)
{
  s_event_broadcast(queue, false, true);
}

void ldk_event_queue_broadcast_typed(LDKEventQueue *queue, bool deliver)
{
  if (queue && queue->broadcasting && !deliver)
  {
    queue->discard_typed = true;
    return;
  }
  s_event_broadcast(queue, true, deliver);
}
