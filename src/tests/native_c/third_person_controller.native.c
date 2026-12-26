/* Generated native C: script bodies above the bundle adapters. */
#include "ldk_script_bundle.h"
#include <string.h>
#include <ldk_script.h>
#include <math.h>
#include <stdio.h>
#include <ldk_input_action.h>
#include <component/ldk_spring_arm.h>
#include <component/ldk_character_movement.h>

typedef struct controller_State
{
    Vec2 v_orbit_yaw_pitch;
    Vec2 v_look_delta;
    float v_move_speed;
    float v_turn_response;
    LDKEntity v_camera_entity;
    LDKEntity v_player;
} controller_State;

static void controller_init(controller_State *self)
{
    *self = (controller_State){0};
    self->v_orbit_yaw_pitch = (Vec2){.x = 0.0f, .y = -0.2617994f};
    self->v_look_delta = (Vec2){.x = 0.0f, .y = 0.0f};
    self->v_move_speed = 4.0f;
    self->v_turn_response = 12.0f;
    self->v_camera_entity = (LDKEntity){.index = 4294967295u, .version = 0u};
    self->v_player = (LDKEntity){.index = 4294967295u, .version = 0u};
}

static void fn_configure_input(controller_State *self);
static void fn_read_look_input(controller_State *self);
static void fn_update_camera_orbit(controller_State *self);
static void fn_move_and_rotate_character(controller_State *self, float arg_delta_time_0);
static void fn_update_mouse_capture(controller_State *self);

static void fn_configure_input(controller_State *self)
{
    ldk_script_input_action_define_axis2d("TPC.Move", false);
    ldk_script_input_action_bind_key("TPC.Move", "LDK_KEYCODE_W", (Vec2){.x = 0.0f, .y = 1.0f});
    ldk_script_input_action_bind_key("TPC.Move", "LDK_KEYCODE_S", (Vec2){.x = 0.0f, .y = -1.0f});
    ldk_script_input_action_bind_key("TPC.Move", "LDK_KEYCODE_A", (Vec2){.x = -1.0f, .y = 0.0f});
    ldk_script_input_action_bind_key("TPC.Move", "LDK_KEYCODE_D", (Vec2){.x = 1.0f, .y = 0.0f});
    ldk_script_input_action_bind_joystick_stick(
        "TPC.Move",
        0u,
        false,
        (Vec2){.x = 1.0f, .y = 1.0f},
        0.2f
    );
    ldk_script_input_action_define_axis2d("TPC.LookMouse", true);
    ldk_script_input_action_bind_mouse_delta("TPC.LookMouse", (Vec2){.x = -0.002f, .y = -0.002f});
    ldk_script_input_action_define_axis2d("TPC.LookStick", true);
    ldk_script_input_action_bind_joystick_stick(
        "TPC.LookStick",
        0u,
        true,
        (Vec2){.x = -2.0f, .y = 2.0f},
        0.2f
    );
    return;
}

static void fn_read_look_input(controller_State *self)
{
    Vec2 result_15 = ldk_input_action_axis2d_get("TPC.LookStick");
    self->v_look_delta = result_15;
    bool result_17 = ldk_input_mouse_capture_is_active();
    if (result_17)
    {
        Vec2 result_19 = ldk_input_action_axis2d_get("TPC.LookMouse");
        self->v_look_delta = vec2_add(self->v_look_delta, result_19);
    }
    return;
}

static void fn_update_camera_orbit(controller_State *self)
{
    Vec2 value_vec2_add_25_19 = vec2_add(self->v_orbit_yaw_pitch, self->v_look_delta);
    self->v_orbit_yaw_pitch = (Vec2){
        .x = fmodf(value_vec2_add_25_19.x, 6.2831855f),
        .y = float_clamp(
            value_vec2_add_25_19.y,
            -1.2217305f,
            0.87266463f
        )
    };
    ldk_spring_arm_set_orbit(self->v_camera_entity, self->v_orbit_yaw_pitch.x, self->v_orbit_yaw_pitch.y);
    return;
}

static void fn_move_and_rotate_character(controller_State *self, float arg_delta_time_0)
{
    Vec2 result_32 = ldk_input_action_axis2d_get("TPC.Move");
    if ((vec3_len2(
        quat_mul_vec3(
            quat_axis_angle((Vec3){.x = 0.0f, .y = 1.0f, .z = 0.0f}, self->v_orbit_yaw_pitch.x),
            (Vec3){
                .x = result_32.x,
                .y = 0.0f,
                .z = (-result_32.y)
            }
        )
    ) > 1e-06f))
    {
        ldk_character_controller_move(
            self->v_player,
            vec3_mul(
                quat_mul_vec3(
                    quat_axis_angle((Vec3){.x = 0.0f, .y = 1.0f, .z = 0.0f}, self->v_orbit_yaw_pitch.x),
                    (Vec3){
                        .x = result_32.x,
                        .y = 0.0f,
                        .z = (-result_32.y)
                    }
                ),
                (self->v_move_speed * arg_delta_time_0)
            )
        );
        Quat out_rotation_48_1 = (Quat){0};
        bool result_48 = ldk_script_world_rotation_get(self->v_player, &out_rotation_48_1);
        if (result_48)
        {
            ldk_script_world_rotation_set(
                self->v_player,
                quat_slerp(
                    out_rotation_48_1,
                    quat_from_to(
                        (Vec3){.x = 0.0f, .y = 0.0f, .z = -1.0f},
                        quat_mul_vec3(
                            quat_axis_angle((Vec3){.x = 0.0f, .y = 1.0f, .z = 0.0f}, self->v_orbit_yaw_pitch.x),
                            (Vec3){
                                .x = result_32.x,
                                .y = 0.0f,
                                .z = (-result_32.y)
                            }
                        )
                    ),
                    float_clamp(
                        (self->v_turn_response * arg_delta_time_0),
                        0.0f,
                        1.0f
                    )
                )
            );
        }
    }
    return;
}

static void fn_update_mouse_capture(controller_State *self)
{
    bool result_56 = ldk_script_key_down("LDK_KEYCODE_ESCAPE");
    if (result_56)
    {
        ldk_input_mouse_capture_set(false);
    }
    else
    {
        bool result_59 = ldk_script_mouse_down("LDK_MOUSE_BUTTON_LEFT");
        if (result_59)
        {
            ldk_input_mouse_capture_set(true);
        }
    }
    return;
}

static void controller_on_scene_start_1(controller_State *self)
{
    fn_configure_input(self);
}

static void controller_on_scene_update_13(controller_State *self, float arg_delta_time_0)
{
    fn_read_look_input(self);
    fn_update_camera_orbit(self);
    fn_move_and_rotate_character(self, arg_delta_time_0);
    fn_update_mouse_capture(self);
}

/* LDK bundle ABI adapters (not script logic). */
static void s_initialize(void *state)
{
    controller_init(state);
}

static bool s_read(const void *state, u32 id, LDKFunctionValue *out)
{
    const controller_State *self = state;
    if (!self || !out) return false;
    switch (id)
    {
    case 300u: *out = (LDKFunctionValue){.type = 4u, .vec2 = self->v_orbit_yaw_pitch}; return true;
    case 301u: *out = (LDKFunctionValue){.type = 4u, .vec2 = self->v_look_delta}; return true;
    case 302u: *out = (LDKFunctionValue){.type = 3u, .f32 = self->v_move_speed}; return true;
    case 303u: *out = (LDKFunctionValue){.type = 3u, .f32 = self->v_turn_response}; return true;
    case 1082u: *out = (LDKFunctionValue){.type = 10u, .entity = self->v_camera_entity}; return true;
    case 1086u: *out = (LDKFunctionValue){.type = 10u, .entity = self->v_player}; return true;
    default: return false;
    }
}

static bool s_bind(void *state, u32 id, const LDKFunctionValue *value)
{
    controller_State *self = state;
    if (!self || !value) return false;
    switch (id)
    {
    case 300u: if (value->type != 4u) return false;
        self->v_orbit_yaw_pitch = value->vec2; return true;
    case 301u: if (value->type != 4u) return false;
        self->v_look_delta = value->vec2; return true;
    case 302u: if (value->type != 3u) return false;
        self->v_move_speed = value->f32; return true;
    case 303u: if (value->type != 3u) return false;
        self->v_turn_response = value->f32; return true;
    case 1082u: if (value->type != 10u) return false;
        self->v_camera_entity = value->entity; return true;
    case 1086u: if (value->type != 10u) return false;
        self->v_player = value->entity; return true;
    default: return false;
    }
}

static bool s_resolve(void *state, LDKCompiledScriptResolve resolve, void *user)
{
    controller_State *self = state;
    LDKFunctionValue value;
    (void)self; (void)resolve; (void)user; (void)value;
    return true;
}

static LDKCompiledScriptError s_entry_1(void *state, const LDKTypedEvent *event,
    LDKCompiledScriptPrint print, void *user, const LDKCompiledScriptHost *host, u32 *steps)
{
    controller_State *self = state;
    (void)host;
    if (!self || !event || strncmp(event->name, "Scene.Start", sizeof(event->name)) ||
        event->signature != 3785029463u || event->count != 0u)
        return (LDKCompiledScriptError){1u, "invalid script state or event"};
    if (steps && *steps > 100000u - 46u)
        return (LDKCompiledScriptError){1u, "script execution budget exceeded"};
    if (steps) *steps += 46u;
    (void)print; (void)user;
    controller_on_scene_start_1(self);
    return (LDKCompiledScriptError){0};
}

static LDKCompiledScriptError s_entry_13(void *state, const LDKTypedEvent *event,
    LDKCompiledScriptPrint print, void *user, const LDKCompiledScriptHost *host, u32 *steps)
{
    controller_State *self = state;
    (void)host;
    if (!self || !event || strncmp(event->name, "Scene.Update", sizeof(event->name)) ||
        event->signature != 249121864u || event->count != 1u ||
        event->args[0].type != 3u ||
        !isfinite(event->args[0].f32) || event->args[0].f32 < 0.0f)
        return (LDKCompiledScriptError){13u, "invalid script state or event"};
    if (steps && *steps > 100000u - 207u)
        return (LDKCompiledScriptError){13u, "script execution budget exceeded"};
    if (steps) *steps += 207u;
    (void)print; (void)user;
    controller_on_scene_update_13(self, event->args[0].f32);
    return (LDKCompiledScriptError){0};
}

static const LDKCompiledScriptEntry s_entries[] = {
    {"Scene.Start", 3785029463u, 1u, s_entry_1},
    {"Scene.Update", 249121864u, 13u, s_entry_13},
};

const LDKCompiledScript ldk_compiled_controller = {
    sizeof(controller_State), s_initialize, s_read, s_entries, 2u, s_resolve};

const LDKScriptUnit ldk_unit_controller = {
    "asset/script/third_person_controller.script", 24953u, 8375338u,
    &ldk_compiled_controller, s_bind};
