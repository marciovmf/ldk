#include "ldk_script_bundle.h"
#include "ldk_script_fingerprint.h"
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
extern const LDKScriptUnit ldk_unit_controller_reference;
typedef struct Trace {
  unsigned define, bind, move, get_rotation, set_rotation, orbit, capture;
  Vec3 displacement;
  Quat rotation;
  float yaw, pitch;
  bool captured;
} Trace;
static Trace trace;
static bool moving, rotation_ok, mouse_captured, key;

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
#define CHECK(x) do {if(!(x)){fprintf(stderr,"Fail line %d: %s\n",__LINE__,#x);return 1;}}while(0)

int main(void)
{
  const LDKScriptUnit *unit = &ldk_unit_controller_reference;
  const char source[] = "script:\n  version: 13\n  nodes:\n  links:\n";
  LDKScript graph = {0};
  LDKScriptResult result = {0};
  CHECK(ldk_script_from_tml(source, &graph, &result));
  LDKScriptFingerprint fingerprint = ldki_script_fingerprint(&graph);
  ldk_script_clear(&graph);
  LDKScriptUnit semantic = {.source_size = fingerprint.size,
      .source_hash = fingerprint.hash};
  LDKScriptUnit raw = {.source_size = sizeof(source) - 1u,
      .source_hash = x_cstr_hash(source)};
  CHECK(ldki_script_unit_source_matches(&semantic, source, sizeof(source) - 1u));
  CHECK(!ldki_script_unit_source_matches(&raw, source, sizeof(source) - 1u));
  CHECK(!ldki_script_unit_source_matches(&semantic, "invalid", 7u));
#ifdef LDK_TEST_NATIVE_UNIT
  const LDKScriptBundle *bundle = ldk_scripts_get();
  CHECK(bundle && bundle->abi == LDKI_SCRIPT_BUNDLE_ABI);
  CHECK(bundle->value_size == sizeof(LDKFunctionValue));
  CHECK(bundle->event_size == sizeof(LDKTypedEvent));
  CHECK(bundle->units[0] && bundle->units[1] && !bundle->units[2]);
  const LDKScriptUnit *direct = bundle->units[0];
  CHECK(!strcmp(bundle->units[1]->path, "secondary.script"));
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
  void *reference = calloc(1, unit->native->state_size);
  CHECK(reference);
  unit->native->initialize(reference);
  LDKFunctionValue ent = {.type=LDK_FIELD_ENTITY,.entity={.index=4,.version=1}};
  CHECK(unit->bind(reference,1086,&ent));
  CHECK(unit->bind(reference,1082,&ent));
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
    u32 native_steps = 0;
    LDKCompiledScriptError direct_error=direct->native->entries[idx].run(state,&ev,NULL,NULL,&native_steps);
    CHECK(!direct_error.message && native_steps);
    Trace actual=trace;
    LDKTypedEvent invalid=ev;
    invalid.signature ^= 1u;
    CHECK(direct->native->entries[idx].run(state,&invalid,NULL,NULL,NULL).message);
    CHECK(!memcmp(&actual,&trace,sizeof trace));
    memset(&trace,0,sizeof trace);
#endif
    u32 steps=0;
    LDKCompiledScriptError err=code->entries[idx].run(reference,&ev,NULL,NULL,&steps);
    CHECK(!err.message);
    CHECK(!memcmp(&actual,&trace,sizeof trace));
    LDKFunctionValue orbit={0},look={0},speed={0},turn={0};
    CHECK(code->read(reference,300,&orbit) && code->read(reference,301,&look));
    CHECK(code->read(reference,302,&speed) && code->read(reference,303,&turn));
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
  free(reference);
#ifdef LDK_TEST_NATIVE_UNIT
  free(state); free(other);
  puts("Single game module native unit: start + 16 updates match independent unit; bindings, event validation, instance isolation, direct API calls.");
#else
  puts("Native preview matches reference emitter: one start + 16 updates, identical traces and persistent numeric variables.");
#endif
  return 0;
}
