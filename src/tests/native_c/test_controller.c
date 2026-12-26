#include "ldk_script_bundle.h"
#include <ldk_input_action.h>
#include <component/ldk_character_movement.h>
#include <component/ldk_spring_arm.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef LDK_TEST_NATIVE_UNIT
#include "controller.c"
#else
extern const LDKScriptBundle *ldk_scripts_get(void);
#endif
extern const LDKScriptUnit ldk_unit_controller_old;
typedef struct Trace {
  unsigned define, bind, move, get_rotation, set_rotation, orbit, capture;
  Vec3 displacement;
  Quat rotation;
  float yaw, pitch;
  bool captured;
} Trace;
static Trace trace;
static bool moving, rotation_ok, mouse_captured, key;
static unsigned invocations;
bool ldk_script_input_action_define_axis2d(const char *a, bool delta)
{ (void)a; (void)delta; ++trace.define; return true; }
bool ldk_script_input_action_bind_key(const char *a,const char *k,Vec2 scale)
{ (void)a; (void)k; (void)scale; ++trace.bind; return true; }
bool ldk_script_input_action_bind_joystick_stick(const char *a,u32 j,bool r,Vec2 s,float d)
{ (void)a; (void)j; (void)r; (void)s; (void)d; ++trace.bind; return true; }
bool ldk_script_input_action_bind_mouse_delta(const char *a,Vec2 scale)
{ (void)a; (void)scale; ++trace.bind; return true; }
Vec2 ldk_input_action_axis2d_get(const char *a)
{
  if (!strcmp(a,"TPC.Move")) return moving ? (Vec2){0.8f,0.3f} : (Vec2){0,0};
  if (!strcmp(a,"TPC.LookStick")) return (Vec2){0.08f,0.04f};
  if (!strcmp(a,"TPC.LookMouse")) return (Vec2){-0.1f,0.05f};
  abort();
}
bool ldk_input_mouse_capture_is_active(void) { return mouse_captured; }
bool ldk_script_key_down(const char *k) { (void)k; return key; }
bool ldk_script_mouse_down(const char *b) { (void)b; return !key; }
bool ldk_input_mouse_capture_set(bool c) { ++trace.capture; trace.captured=c; return true; }
bool ldk_spring_arm_set_orbit(LDKEntity e,float yaw,float pitch)
{ (void)e; ++trace.orbit; trace.yaw=yaw; trace.pitch=pitch; return true; }
bool ldk_character_controller_move(LDKEntity e,Vec3 d)
{ (void)e; ++trace.move; trace.displacement=d; return true; }
bool ldk_script_world_rotation_get(LDKEntity e,Quat *r)
{ (void)e; ++trace.get_rotation; if (rotation_ok) *r=quat_id(); return rotation_ok; }
bool ldk_script_world_rotation_set(LDKEntity e,Quat r)
{ (void)e; ++trace.set_rotation; trace.rotation=r; return true; }
#define CALL(n,member,expr) if (!strcmp(name,#n)) { out[0].member=(expr); return NULL; }
static const char *invoke(u32 id,const char *name,u32 sig,const LDKFunctionValue *a,LDKFunctionValue *out)
{
  (void)id; (void)sig; ++invocations;
  memset(out,0,sizeof(*out)*LDK_FUNCTION_OUTPUT_CAPACITY);
  CALL(ldk_script_input_action_define_axis2d,boolean,ldk_script_input_action_define_axis2d(a[0].string,a[1].boolean))
  CALL(ldk_script_input_action_bind_key,boolean,ldk_script_input_action_bind_key(a[0].string,a[1].string,a[2].vec2))
  CALL(ldk_script_input_action_bind_joystick_stick,boolean,ldk_script_input_action_bind_joystick_stick(a[0].string,a[1].uint32,a[2].boolean,a[3].vec2,a[4].f32))
  CALL(ldk_script_input_action_bind_mouse_delta,boolean,ldk_script_input_action_bind_mouse_delta(a[0].string,a[1].vec2))
  CALL(ldk_input_action_axis2d_get,vec2,ldk_input_action_axis2d_get(a[0].string))
  CALL(ldk_input_mouse_capture_is_active,boolean,ldk_input_mouse_capture_is_active())
  CALL(ldk_script_key_down,boolean,ldk_script_key_down(a[0].string))
  CALL(ldk_script_mouse_down,boolean,ldk_script_mouse_down(a[0].string))
  CALL(ldk_input_mouse_capture_set,boolean,ldk_input_mouse_capture_set(a[0].boolean))
  CALL(ldk_spring_arm_set_orbit,boolean,ldk_spring_arm_set_orbit(a[0].entity,a[1].f32,a[2].f32))
  CALL(ldk_character_controller_move,boolean,ldk_character_controller_move(a[0].entity,a[1].vec3))
  CALL(ldk_script_world_rotation_set,boolean,ldk_script_world_rotation_set(a[0].entity,a[1].quat))
  if (!strcmp(name,"ldk_script_world_rotation_get")) {out[0].boolean=ldk_script_world_rotation_get(a[0].entity,&out[1].quat);return NULL;}
  CALL(float_clamp,f32,float_clamp(a[0].f32,a[1].f32,a[2].f32))
  CALL(vec2_add,vec2,vec2_add(a[0].vec2,a[1].vec2))
  CALL(vec3_len2,f32,vec3_len2(a[0].vec3))
  CALL(vec3_mul,vec3,vec3_mul(a[0].vec3,a[1].f32))
  CALL(quat_axis_angle,quat,quat_axis_angle(a[0].vec3,a[1].f32))
  CALL(quat_from_to,quat,quat_from_to(a[0].vec3,a[1].vec3))
  CALL(quat_slerp,quat,quat_slerp(a[0].quat,a[1].quat,a[2].f32))
  CALL(quat_mul_vec3,vec3,quat_mul_vec3(a[0].quat,a[1].vec3))
  return "unknown callable";
}
static const LDKCompiledScriptHost host={.invoke=invoke,.pin_get=ldk_script_pin_value_get,.pin_set=ldk_script_pin_value_set};
#define CHECK(x) do {if(!(x)){fprintf(stderr,"Fail line %d: %s\n",__LINE__,#x);return 1;}}while(0)

int main(void)
{
  const LDKScriptUnit *unit = &ldk_unit_controller_old;
#ifdef LDK_TEST_NATIVE_UNIT
  const LDKScriptBundle *bundle = ldk_scripts_get();
  CHECK(bundle && bundle->abi == LDKI_SCRIPT_BUNDLE_ABI);
  CHECK(bundle->value_size == sizeof(LDKFunctionValue));
  CHECK(bundle->event_size == sizeof(LDKTypedEvent));
  CHECK(bundle->units[0] && bundle->units[1] && !bundle->units[2]);
  const LDKScriptUnit *direct = bundle->units[0];
  CHECK(!strcmp(bundle->units[1]->path, "fallback.script"));
  CHECK(direct->source_size == unit->source_size && direct->source_hash == unit->source_hash);
  CHECK(!strcmp(direct->path, "asset/script/third_person_controller.script"));
  CHECK(direct->native->entry_count == unit->native->entry_count);
  void *state = calloc(1, direct->native->state_size);
  void *other = calloc(1, direct->native->state_size);
  CHECK(state && other);
  direct->native->initialize(state);
  direct->native->initialize(other);
#else
  controller_State state;
  controller_init(&state);
#endif
  void *legacy = calloc(1, unit->native->state_size);
  CHECK(legacy);
  unit->native->initialize(legacy);
  LDKFunctionValue ent = {.type=LDK_FIELD_ENTITY,.entity={.index=4,.version=1}};
  CHECK(unit->bind(legacy,1086,&ent));
  CHECK(unit->bind(legacy,1082,&ent));
#ifdef LDK_TEST_NATIVE_UNIT
  CHECK(direct->bind(state,1086,&ent));
  CHECK(direct->bind(state,1082,&ent));
  CHECK(!direct->bind(state,123456u,&ent));
  LDKFunctionValue wrong = {.type=LDK_FIELD_BOOL};
  CHECK(!direct->bind(state,1082,&wrong));
  LDKFunctionValue bound = {0}, unbound = {0};
  CHECK(direct->native->read(state,1082,&bound));
  CHECK(direct->native->read(other,1082,&unbound));
  CHECK(bound.entity.index == ent.entity.index && unbound.entity.index != ent.entity.index);
#else
  state.v_player = state.v_camera_entity = ent.entity;
#endif
  for (int frame=-1; frame<16; ++frame)
  {
    moving=(frame&1)!=0; rotation_ok=(frame&2)!=0;
    mouse_captured=(frame&4)!=0; key=(frame&8)!=0;
    memset(&trace,0,sizeof trace);
#ifndef LDK_TEST_NATIVE_UNIT
    if(frame<0) controller_on_scene_start_1(&state);
    else controller_on_scene_update_13(&state, .025f);
    Trace actual=trace;
    memset(&trace,0,sizeof trace);
#endif
    const LDKCompiledScript *code=unit->native;
    const char *name=frame<0?LDK_EVENT_SCENE_START_NAME:LDK_EVENT_SCENE_UPDATE_NAME;
    u32 idx=0; while(idx<code->entry_count&&strcmp(code->entries[idx].name,name))idx++;
    CHECK(idx<code->entry_count);
    LDKTypedEvent ev={.signature=code->entries[idx].signature};
    snprintf(ev.name,sizeof ev.name,"%s",name);
    if(frame>=0){ev.count=1;ev.args[0]=(LDKFunctionValue){.type=LDK_FIELD_FLOAT,.f32=.025f};}
#ifdef LDK_TEST_NATIVE_UNIT
    CHECK(direct->native->entries[idx].signature == code->entries[idx].signature);
    CHECK(direct->native->entries[idx].node_id == code->entries[idx].node_id);
    unsigned before = invocations;
    u32 native_steps = 0;
    LDKCompiledScriptError direct_error=direct->native->entries[idx].run(state,&ev,NULL,NULL,&host,&native_steps);
    CHECK(!direct_error.message && native_steps && before==invocations);
    Trace actual=trace;
    LDKTypedEvent invalid=ev;
    invalid.signature ^= 1u;
    CHECK(direct->native->entries[idx].run(state,&invalid,NULL,NULL,&host,NULL).message);
    CHECK(!memcmp(&actual,&trace,sizeof trace));
    memset(&trace,0,sizeof trace);
#endif
    u32 steps=0;
    LDKCompiledScriptError err=code->entries[idx].run(legacy,&ev,NULL,NULL,&host,&steps);
    CHECK(!err.message);
    CHECK(!memcmp(&actual,&trace,sizeof trace));
    LDKFunctionValue orbit={0},look={0},speed={0},turn={0};
    CHECK(code->read(legacy,300,&orbit) && code->read(legacy,301,&look));
    CHECK(code->read(legacy,302,&speed) && code->read(legacy,303,&turn));
#ifdef LDK_TEST_NATIVE_UNIT
    LDKFunctionValue n[4] = {0};
    CHECK(direct->native->read(state,300,&n[0]) && direct->native->read(state,301,&n[1]));
    CHECK(direct->native->read(state,302,&n[2]) && direct->native->read(state,303,&n[3]));
    CHECK(n[0].vec2.x==orbit.vec2.x && n[0].vec2.y==orbit.vec2.y);
    CHECK(n[1].vec2.x==look.vec2.x && n[1].vec2.y==look.vec2.y);
    CHECK(n[2].f32==speed.f32 && n[3].f32==turn.f32);
#else
    CHECK(orbit.vec2.x==state.v_orbit_yaw_pitch.x && orbit.vec2.y==state.v_orbit_yaw_pitch.y);
    CHECK(look.vec2.x==state.v_look_delta.x && look.vec2.y==state.v_look_delta.y);
    CHECK(speed.f32==state.v_move_speed && turn.f32==state.v_turn_response);
#endif
  }
  free(legacy);
#ifdef LDK_TEST_NATIVE_UNIT
  free(state); free(other);
  puts("Single game module native unit: start + 16 updates match legacy; bindings, event validation, instance isolation, no host invoke.");
#else
  puts("Native preview matches legacy emitter: one start + 16 updates, identical traces and persistent numeric variables.");
#endif
  return 0;
}
