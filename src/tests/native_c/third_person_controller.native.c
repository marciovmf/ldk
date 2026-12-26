/* Generated native C: script bodies above the bundle adapters. */
#include "ldk_script_bundle.h"
#include "ldk_script_operators.h"
#include <string.h>
#include <ldk_script.h>
#include <math.h>
#include <stdio.h>
#include <ldk_input_action.h>
#include <component/ldk_spring_arm.h>
#include <component/ldk_character_movement.h>

static inline float native_float_min(float a,float b){return a<b?a:b;}
static inline float native_float_max(float a,float b){return a>b?a:b;}
static inline i32 native_i32_min(i32 a,i32 b){return a<b?a:b;}
static inline i32 native_i32_max(i32 a,i32 b){return a>b?a:b;}
static inline Mat2 native_mat2_columns(Vec2 a, Vec2 b) { return (Mat2){.m={a.x,a.y,b.x,b.y}}; }
static inline Mat3 native_mat3_columns(Vec3 a, Vec3 b, Vec3 c) { return (Mat3){.m={a.x,a.y,a.z,b.x,b.y,b.z,c.x,c.y,c.z}}; }
static inline Mat4 native_mat4_columns(Vec4 a, Vec4 b, Vec4 c, Vec4 d) { return (Mat4){.m={a.x,a.y,a.z,a.w,b.x,b.y,b.z,b.w,c.x,c.y,c.z,c.w,d.x,d.y,d.z,d.w}}; }
static inline Vec2 native_mat2_column(Mat2 a,u32 c) { return (Vec2){a.m[2*c],a.m[2*c+1]}; }
static inline Vec3 native_mat3_column(Mat3 a,u32 c) { return (Vec3){a.m[3*c],a.m[3*c+1],a.m[3*c+2]}; }
static inline Vec4 native_mat4_column(Mat4 a,u32 c) { return (Vec4){a.m[4*c],a.m[4*c+1],a.m[4*c+2],a.m[4*c+3]}; }
static inline u32 native_node_key(u32 parent,u32 id) { if(!parent) return id; u32 k=((parent*16777619u)^id)*16777619u; return k?k:1u; }
typedef struct controller_State
{
    LDKCompiledScriptPrint print;
    void *print_user;
    u32 *steps;
    u32 depth, key;
    LDKCompiledScriptError execution_error;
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
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){3u, "execution budget exceeded"}; return; }
    ++*self->steps;
    ldk_script_input_action_define_axis2d("TPC.Move", false);
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){4u, "execution budget exceeded"}; return; }
    ++*self->steps;
    ldk_script_input_action_bind_key("TPC.Move", "LDK_KEYCODE_W", (Vec2){.x = 0.0f, .y = 1.0f});
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){5u, "execution budget exceeded"}; return; }
    ++*self->steps;
    ldk_script_input_action_bind_key("TPC.Move", "LDK_KEYCODE_S", (Vec2){.x = 0.0f, .y = -1.0f});
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){6u, "execution budget exceeded"}; return; }
    ++*self->steps;
    ldk_script_input_action_bind_key("TPC.Move", "LDK_KEYCODE_A", (Vec2){.x = -1.0f, .y = 0.0f});
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){7u, "execution budget exceeded"}; return; }
    ++*self->steps;
    ldk_script_input_action_bind_key("TPC.Move", "LDK_KEYCODE_D", (Vec2){.x = 1.0f, .y = 0.0f});
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){8u, "execution budget exceeded"}; return; }
    ++*self->steps;
    ldk_script_input_action_bind_joystick_stick(
        "TPC.Move",
        0u,
        false,
        (Vec2){.x = 1.0f, .y = 1.0f},
        0.2f
    );
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){9u, "execution budget exceeded"}; return; }
    ++*self->steps;
    ldk_script_input_action_define_axis2d("TPC.LookMouse", true);
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){10u, "execution budget exceeded"}; return; }
    ++*self->steps;
    ldk_script_input_action_bind_mouse_delta("TPC.LookMouse", (Vec2){.x = -0.002f, .y = -0.002f});
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){11u, "execution budget exceeded"}; return; }
    ++*self->steps;
    ldk_script_input_action_define_axis2d("TPC.LookStick", true);
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){12u, "execution budget exceeded"}; return; }
    ++*self->steps;
    ldk_script_input_action_bind_joystick_stick(
        "TPC.LookStick",
        0u,
        true,
        (Vec2){.x = -2.0f, .y = 2.0f},
        0.2f
    );
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){1095u, "execution budget exceeded"}; return; }
    ++*self->steps;
    return;
}

static void fn_read_look_input(controller_State *self)
{
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){15u, "execution budget exceeded"}; return; }
    ++*self->steps;
    Vec2 result_15 = ldk_input_action_axis2d_get("TPC.LookStick");
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){16u, "execution budget exceeded"}; return; }
    ++*self->steps;
    self->v_look_delta = result_15;
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){17u, "execution budget exceeded"}; return; }
    ++*self->steps;
    bool result_17 = ldk_input_mouse_capture_is_active();
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){18u, "execution budget exceeded"}; return; }
    ++*self->steps;
    if (result_17)
    {
        if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){19u, "execution budget exceeded"}; return; }
        ++*self->steps;
        Vec2 result_19 = ldk_input_action_axis2d_get("TPC.LookMouse");
        if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){22u, "execution budget exceeded"}; return; }
        ++*self->steps;
        self->v_look_delta = vec2_add(self->v_look_delta, result_19);
    }
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){1103u, "execution budget exceeded"}; return; }
    ++*self->steps;
    return;
}

static void fn_update_camera_orbit(controller_State *self)
{
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){28u, "execution budget exceeded"}; return; }
    ++*self->steps;
    Vec2 value_vec2_add_25_19 = vec2_add(self->v_orbit_yaw_pitch, self->v_look_delta);
    float value_arithmetic_26_19 = value_vec2_add_25_19.x;
    self->execution_error.message = ldki_script_op_float_modulo(value_arithmetic_26_19, 6.2831855f, &value_arithmetic_26_19);
    if (self->execution_error.message) { self->execution_error.node_id = 26u; return; }
    self->v_orbit_yaw_pitch = (Vec2){
        .x = value_arithmetic_26_19,
        .y = float_clamp(
            value_vec2_add_25_19.y,
            -1.2217305f,
            0.87266463f
        )
    };
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){30u, "execution budget exceeded"}; return; }
    ++*self->steps;
    ldk_spring_arm_set_orbit(self->v_camera_entity, self->v_orbit_yaw_pitch.x, self->v_orbit_yaw_pitch.y);
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){1111u, "execution budget exceeded"}; return; }
    ++*self->steps;
    return;
}

static void fn_move_and_rotate_character(controller_State *self, float arg_delta_time_0)
{
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){32u, "execution budget exceeded"}; return; }
    ++*self->steps;
    Vec2 result_32 = ldk_input_action_axis2d_get("TPC.Move");
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){39u, "execution budget exceeded"}; return; }
    ++*self->steps;
    float value_arithmetic_33_23 = result_32.y;
    self->execution_error.message = ldki_script_op_float_negate(value_arithmetic_33_23, &value_arithmetic_33_23);
    if (self->execution_error.message) { self->execution_error.node_id = 33u; return; }
    if ((vec3_len2(
        quat_mul_vec3(
            quat_axis_angle((Vec3){.x = 0.0f, .y = 1.0f, .z = 0.0f}, self->v_orbit_yaw_pitch.x),
            (Vec3){
                .x = result_32.x,
                .y = 0.0f,
                .z = value_arithmetic_33_23
            }
        )
    ) > 1e-06f))
    {
        if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){47u, "execution budget exceeded"}; return; }
        ++*self->steps;
        float value_arithmetic_33_24 = result_32.y;
        self->execution_error.message = ldki_script_op_float_negate(value_arithmetic_33_24, &value_arithmetic_33_24);
        if (self->execution_error.message) { self->execution_error.node_id = 33u; return; }
        float value_arithmetic_44_24 = self->v_move_speed;
        self->execution_error.message = ldki_script_op_float_multiply(value_arithmetic_44_24, arg_delta_time_0, &value_arithmetic_44_24);
        if (self->execution_error.message) { self->execution_error.node_id = 44u; return; }
        ldk_character_controller_move(
            self->v_player,
            vec3_mul(
                quat_mul_vec3(
                    quat_axis_angle((Vec3){.x = 0.0f, .y = 1.0f, .z = 0.0f}, self->v_orbit_yaw_pitch.x),
                    (Vec3){
                        .x = result_32.x,
                        .y = 0.0f,
                        .z = value_arithmetic_33_24
                    }
                ),
                value_arithmetic_44_24
            )
        );
        if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){48u, "execution budget exceeded"}; return; }
        ++*self->steps;
        Quat out_rotation_48_1 = (Quat){0};
        bool result_48 = ldk_script_world_rotation_get(self->v_player, &out_rotation_48_1);
        if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){49u, "execution budget exceeded"}; return; }
        ++*self->steps;
        if (result_48)
        {
            if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){55u, "execution budget exceeded"}; return; }
            ++*self->steps;
            float value_arithmetic_33_27 = result_32.y;
            self->execution_error.message = ldki_script_op_float_negate(value_arithmetic_33_27, &value_arithmetic_33_27);
            if (self->execution_error.message) { self->execution_error.node_id = 33u; return; }
            float value_arithmetic_52_27 = self->v_turn_response;
            self->execution_error.message = ldki_script_op_float_multiply(value_arithmetic_52_27, arg_delta_time_0, &value_arithmetic_52_27);
            if (self->execution_error.message) { self->execution_error.node_id = 52u; return; }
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
                                .z = value_arithmetic_33_27
                            }
                        )
                    ),
                    float_clamp(
                        value_arithmetic_52_27,
                        0.0f,
                        1.0f
                    )
                )
            );
        }
    }
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){1119u, "execution budget exceeded"}; return; }
    ++*self->steps;
    return;
}

static void fn_update_mouse_capture(controller_State *self)
{
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){56u, "execution budget exceeded"}; return; }
    ++*self->steps;
    bool result_56 = ldk_script_key_down("LDK_KEYCODE_ESCAPE");
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){57u, "execution budget exceeded"}; return; }
    ++*self->steps;
    if (result_56)
    {
        if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){58u, "execution budget exceeded"}; return; }
        ++*self->steps;
        ldk_input_mouse_capture_set(false);
    }
    else
    {
        if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){59u, "execution budget exceeded"}; return; }
        ++*self->steps;
        bool result_59 = ldk_script_mouse_down("LDK_MOUSE_BUTTON_LEFT");
        if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){60u, "execution budget exceeded"}; return; }
        ++*self->steps;
        if (result_59)
        {
            if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){61u, "execution budget exceeded"}; return; }
            ++*self->steps;
            ldk_input_mouse_capture_set(true);
        }
    }
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){1130u, "execution budget exceeded"}; return; }
    ++*self->steps;
    return;
}

static void controller_on_scene_start_1(controller_State *self)
{
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){1099u, "execution budget exceeded"}; return; }
    ++*self->steps;
    u32 previous_key_36 = self->key; self->key = native_node_key(self->key,1099u);
    fn_configure_input(self);
    self->key = previous_key_36;
    if (self->execution_error.message) { return; }
}

static void controller_on_scene_update_13(controller_State *self, float arg_delta_time_0)
{
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){1107u, "execution budget exceeded"}; return; }
    ++*self->steps;
    u32 previous_key_37 = self->key; self->key = native_node_key(self->key,1107u);
    fn_read_look_input(self);
    self->key = previous_key_37;
    if (self->execution_error.message) { return; }
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){1115u, "execution budget exceeded"}; return; }
    ++*self->steps;
    u32 previous_key_38 = self->key; self->key = native_node_key(self->key,1115u);
    fn_update_camera_orbit(self);
    self->key = previous_key_38;
    if (self->execution_error.message) { return; }
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){1123u, "execution budget exceeded"}; return; }
    ++*self->steps;
    u32 previous_key_39 = self->key; self->key = native_node_key(self->key,1123u);
    fn_move_and_rotate_character(self, arg_delta_time_0);
    self->key = previous_key_39;
    if (self->execution_error.message) { return; }
    if (*self->steps >= 100000u) { self->execution_error = (LDKCompiledScriptError){1134u, "execution budget exceeded"}; return; }
    ++*self->steps;
    u32 previous_key_40 = self->key; self->key = native_node_key(self->key,1134u);
    fn_update_mouse_capture(self);
    self->key = previous_key_40;
    if (self->execution_error.message) { return; }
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
    LDKCompiledScriptPrint print, void *user, u32 *steps)
{
    controller_State *self = state;
    if (!self || !event || strncmp(event->name, "Scene.Start", sizeof(event->name)) ||
        event->signature != 3785029463u || event->count != 0u)
        return (LDKCompiledScriptError){1u, "invalid script state or event"};
    u32 local_steps = 0; if (!steps) steps = &local_steps;
    if (steps && *steps > 100000u - 46u)
        return (LDKCompiledScriptError){1u, "execution budget exceeded"};
    if (steps) *steps += 46u;
    self->execution_error = (LDKCompiledScriptError){0};
    self->print = print; self->print_user = user; self->steps = steps; self->depth = 0; self->key = 0;
    controller_on_scene_start_1(self);
    self->print = NULL; self->print_user = NULL; self->steps = NULL;
    return self->execution_error;
}

static LDKCompiledScriptError s_entry_13(void *state, const LDKTypedEvent *event,
    LDKCompiledScriptPrint print, void *user, u32 *steps)
{
    controller_State *self = state;
    if (!self || !event || strncmp(event->name, "Scene.Update", sizeof(event->name)) ||
        event->signature != 249121864u || event->count != 1u ||
        event->args[0].type != 3u ||
        !isfinite(event->args[0].f32) || event->args[0].f32 < 0.0f)
        return (LDKCompiledScriptError){13u, "invalid script state or event"};
    u32 local_steps = 0; if (!steps) steps = &local_steps;
    if (steps && *steps > 100000u - 207u)
        return (LDKCompiledScriptError){13u, "execution budget exceeded"};
    if (steps) *steps += 207u;
    self->execution_error = (LDKCompiledScriptError){0};
    self->print = print; self->print_user = user; self->steps = steps; self->depth = 0; self->key = 0;
    controller_on_scene_update_13(self, event->args[0].f32);
    self->print = NULL; self->print_user = NULL; self->steps = NULL;
    return self->execution_error;
}

static const LDKCompiledScriptEntry s_entries[] = {
    {"Scene.Start", 3785029463u, 1u, s_entry_1},
    {"Scene.Update", 249121864u, 13u, s_entry_13},
};

const LDKCompiledScript ldk_compiled_controller = {
    sizeof(controller_State), s_initialize, s_read, s_entries, 2u, s_resolve};

const LDKScriptUnit ldk_unit_controller = {
    "asset/script/third_person_controller.script", 2955186131u, 3492453989u,
    &ldk_compiled_controller, s_bind};
