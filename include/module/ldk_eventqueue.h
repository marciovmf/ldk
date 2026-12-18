/**
 * # Event queues
 *
 * Event queue and dispatch system
 *
 * Provides event buffering, handler registration, and propagation control.
 */

#ifndef LDK_EVENT_QUEUE_H
#define LDK_EVENT_QUEUE_H

#include <ldk_common.h>
#include <ldk_event.h>
#include <ldk_function.h>

#include <stdx/stdx_array.h>

/**
 * @brief Callback handling an engine event.
 * @param event Event to inspect or receive.
 * @param optional Optional used by this operation.
 * @return True if the operation succeeds; false otherwise.
 * @group ldk.module.eventqueue
 */
typedef bool (*LDKEventHandler)(const LDKEvent* event, void* optional);

#ifdef __cplusplus
extern "C" {
#endif

/** Queue-owned storage; do not copy an initialized queue.
 * @group ldk.module.eventqueue */
typedef struct
{
  XArray* events;
  XArray* handlers;
  bool broadcasting;
  bool discard_typed;
  u32 typed_pending;
  u32 typed_pending_limit;
  bool typed_overload_reported;
} LDKEventQueue;

/**
 * @brief Initialize the event queue.
 * @param queue Queue used by this operation.
 * @return True if the operation succeeds; false otherwise.
 * @group ldk.module.eventqueue
 */
LDK_API bool ldk_event_queue_initialize(LDKEventQueue* queue);
/**
 * @brief Shut down the event queue. Call outside dispatch.
 * @param queue Queue used by this operation.
 * @group ldk.module.eventqueue
 */
LDK_API void ldk_event_queue_terminate(LDKEventQueue* queue);
/**
 * @brief Push the event onto its stack or queue.
 * @param queue Queue used by this operation.
 * @param event Event to inspect or receive.
 * @group ldk.module.eventqueue
 */
LDK_API void ldk_event_push(LDKEventQueue* queue, LDKEvent* event);
/**
 * @brief Register a callback for engine events.
 * @param queue Queue used by this operation.
 * @param handler Handler called for the corresponding event or diagnostic.
 * @param mask Mask used by this operation.
 * @param optional Optional used by this operation.
 * @group ldk.module.eventqueue
 */
LDK_API void ldk_event_handler_add(LDKEventQueue* queue, LDKEventHandler handler, LDKEventType mask, void* optional);
/** Register a callback, returning false if registration fails. A callback added
 * during dispatch is eligible starting with the next event. */
LDK_API bool ldk_event_handler_try_add(LDKEventQueue* queue,
    LDKEventHandler handler, LDKEventType mask, void* optional);
/** Number of queued entries. During dispatch, includes the current batch
 * until it is compacted. */
LDK_API u32 ldk_event_queue_count(const LDKEventQueue* queue);
/** Number of active registrations. */
LDK_API u32 ldk_event_handler_count(const LDKEventQueue* queue);
/**
 * @brief Remove all registrations of an engine event callback. Removal takes
 * effect immediately, including during dispatch.
 * @param queue Queue used by this operation.
 * @param handler Handler called for the corresponding event or diagnostic.
 * @group ldk.module.eventqueue
 */
LDK_API void ldk_event_handler_remove(LDKEventQueue* queue, LDKEventHandler handler);
/**
 * @brief Read the event mask associated with a handler.
 * @param queue Queue used by this operation.
 * @param handler Handler called for the corresponding event or diagnostic.
 * @return The requested value.
 * @group ldk.module.eventqueue
 */
LDK_API LDKEventType ldk_event_handler_mask_get(LDKEventQueue* queue, LDKEventHandler handler);
/**
 * @brief Change the event mask associated with a handler.
 * @param queue Queue used by this operation.
 * @param handler Handler called for the corresponding event or diagnostic.
 * @param mask Mask used by this operation.
 * @group ldk.module.eventqueue
 */
LDK_API void ldk_event_handler_mask_set(LDKEventQueue* queue, LDKEventHandler handler, LDKEventType mask);
/**
 * @brief Clear the state of the event queue.
 * @param queue Queue used by this operation.
 * @group ldk.module.eventqueue
 */
LDK_API void ldk_event_queue_clear(LDKEventQueue* queue);
/**
 * @brief Broadcast an event to subscribers of its type.
 * @param queue Queue used by this operation.
 * @group ldk.module.eventqueue
 */
LDK_API void ldk_event_queue_broadcast(LDKEventQueue* queue);

/** A typed custom event is borrowed only during its handler callback. */
typedef struct LDKTypedEvent
{
  char name[LDK_FUNCTION_NAME_CAPACITY];
  u32 signature;
  u32 count;
  LDKFunctionValue args[LDK_FUNCTION_PARAMETER_CAPACITY];
} LDKTypedEvent;

/** Queue a deep copy including all String arguments. The caller retains args.
 * Engine-owned lifecycle names are reserved and cannot be queued here. */
LDK_API bool ldk_event_queue_push_typed(LDKEventQueue *queue, const char *name,
    u32 signature, const LDKFunctionValue *args, u32 count);
/** Emit a reflected custom event on the engine thread. Used by generated emitters. */
LDK_API bool ldk_event_emit(const char *name, u32 signature,
    const LDKFunctionValue *args, u32 count);
LDK_API const LDKTypedEvent *ldk_event_typed_get(const LDKEvent *event);
/** Deliver (or discard) the current batch of typed events at a safe simulation point.
 * Events emitted by handlers are deferred to the next tick. */
LDK_API void ldk_event_queue_broadcast_typed(LDKEventQueue *queue, bool deliver);
/** Set a gameplay admission policy, independent of allocated capacity.
 * Zero disables the limit. Existing queued events are not discarded. */
LDK_API void ldk_event_queue_typed_pending_limit_set(LDKEventQueue *queue, u32 limit);
typedef bool (*LDKEventDispatchContinue)(void *user);
/** Deliver at most max_events from the initial typed batch. Return false
 * when work is deferred. Unprocessed events retain FIFO order. */
LDK_API bool ldk_event_queue_broadcast_typed_limited(LDKEventQueue *queue,
    u32 max_events, LDKEventDispatchContinue can_continue, void *user);

#ifdef __cplusplus
}
#endif

#endif //LDK_EVENT_QUEUE_H

