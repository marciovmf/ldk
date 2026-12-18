/* Engine-private accessors shared by independently compiled modules. */
#ifndef LDK_ENGINE_INTERNAL_H
#define LDK_ENGINE_INTERNAL_H

#include <ldk_game.h>

/* Valid after engine state construction, including before game.initialized. */
const LDKGame *ldki_engine_game_metadata_get(void);

const LDKFunctionMeta *ldki_event_lifecycle_metadata_find(const char *name);
/* Lifecycle entry points execute outside ECS iteration, but may request game
 * stop or a scene change. Defer those requests until the callback returns. */
bool ldki_script_lifecycle_is_executing(void);
bool ldki_engine_game_stop_requested(void);
void ldki_input_actions_update(float delta_time, bool enabled, bool edges,
    Vec2 mouse_delta, float mouse_wheel);
void ldki_input_actions_clear(void);
Vec2 ldki_input_game_view_size(void);
void ldki_script_current_scene_update(float delta_time);
bool ldki_script_current_scene_has_ui(void);
void ldki_script_current_scene_ui(LDKUIContext *ui, float delta_time);
void ldki_script_ui_release_images(void);
void ldki_script_ui_clear_images(void);
void ldki_script_ui_capture_set(bool mouse, bool keyboard);
void ldki_script_debug_submit(bool has_main_camera);
void ldki_script_current_scene_tick_begin(float delta_time);
bool ldki_script_current_scene_timer_dispatch(void);
bool ldki_script_current_scene_tick_can_dispatch(void);
void ldki_script_current_scene_tick_end(void);

void ldki_script_property_catalog_clear(void);
bool ldki_script_callable_invoke(const LDKFunctionMeta *meta, const LDKFunctionValue *args,
    LDKFunctionValue *out);

#endif /* LDK_ENGINE_INTERNAL_H */
