#!/bin/bash
set -e
if [ "$#" -ne 1 ]; then
  echo "usage: $0 /path/to/third_person_controller.script" >&2; exit 2
fi
controller="$(realpath "$1")"
cd "$(dirname "$0")/../../.."
testdir="$(mktemp -d)"
trap 'rm -rf "$testdir"' EXIT
common='src/ldk_script.c src/ldk_script_operators.c src/ldk_script_io.c src/ldk_script_validate.c src/ldk_script_schema.c src/ldk_value_serialization.c src/ldk_asset_path.c src/ldk_script_prepare.c'
comet="$(find src/tool/comet -name '*.c' ! -name ldk_comet_main.c) src/tool/ldk_script_nodes.c src/tool/script/ldk_script_stdx.c src/tool/script/ldk_script_catalog.c"
flags='-std=gnu11 -DLDK_MONOLITHIC -Iinclude -Isrc -include stddef.h'
engine="$(find include/component include/system -name '*.h' | sort) include/module/ldk_audio.h include/module/ldk_ecs.h include/module/ldk_scenegraph.h include/module/ldk_asset_manager.h include/ldk_mesh_asset.h include/ldk_material_asset.h include/ldk_skybox_asset.h include/ldk_script.h include/ldk_input_action.h src/ldk_script_math.h include/ldk_mesh_geometry.h"
gcc $flags -Wall -Wformat=2 src/tool/script/ldk_script_main.c src/tool/script/ldk_script_emit.c src/tool/script/ldk_script_native_emit.c $common $comet -lm -o "$testdir"/compiler >"$testdir"/gcc.log 2>&1 || { cat "$testdir"/gcc.log; exit 1; }
"$testdir"/compiler --emit-native-c "$controller" "$testdir"/controller.c --name controller --asset asset/script/third_person_controller.script --engine $engine
"$testdir"/compiler --emit-c "$controller" "$testdir"/controller_reference.c --name controller_reference --asset asset/script/third_person_controller.script --engine $engine
gcc $flags -Werror=implicit-function-declaration -c "$testdir"/controller.c -o "$testdir"/controller.o
gcc $flags -c "$testdir"/controller_reference.c -o "$testdir"/controller_reference.o
"$testdir"/compiler --emit-native-c src/tests/ldk_script_local_functions.script "$testdir"/local.c --name local --engine $engine
gcc $flags -Werror=implicit-function-declaration -c "$testdir"/local.c -o "$testdir"/local.o
cat > "$testdir"/run_local.c <<'LOCAL'
#include "local.c"
int main(void)
{
  local_State state;
  local_init(&state);
  local_on_scene_start_1(&state);
  return 0;
}
LOCAL
gcc $flags "$testdir"/run_local.c -o "$testdir"/run_local
test "$("$testdir"/run_local)" = 14
"$testdir"/compiler --emit-native-c src/tests/native_c/scene_fog.script "$testdir"/fog.c --name fog --engine $engine
grep -q 'ldk_script_scene_fog_set(' "$testdir"/fog.c
gcc $flags -Werror=implicit-function-declaration -fsyntax-only "$testdir"/fog.c
gcc $flags -I"$testdir" src/tests/native_c/test_controller.c "$testdir"/controller_reference.c $common $comet -lm -o "$testdir"/test_controller
"$testdir"/test_controller
# Existing generator regression tests
for fixture in emission local_functions; do
  name=fixture; if [ "$fixture" = local_functions ]; then name=local; fi
  "$testdir"/compiler --emit-c "src/tests/ldk_script_$fixture.script" "$testdir/$fixture.c" --name "$name" --engine $engine
  gcc $flags "src/tests/test_ldk_script_$fixture.c" "$testdir/$fixture.c" -lm -o "$testdir/test_$fixture"
  "$testdir/test_$fixture"
done
# Preview mode does not own persistent instance strings.
printf 'sentinel' > "$testdir/rejected.c"
if "$testdir/compiler" --emit-native-c src/tests/ldk_script_emission.script "$testdir/rejected.c" --name rejected --engine $engine; then
  exit 1
fi
test "$(cat "$testdir/rejected.c")" = sentinel
test ! -e "$testdir/rejected.c.tmp"
# Removed aliases must fail without generating or modifying output.
for option in --emit-auto-c --emit-native-unit; do
  printf sentinel > "$testdir/retired.c"
  status=0
  "$testdir/compiler" "$option" "$controller" "$testdir/retired.c" --engine $engine >"$testdir/retired.log" 2>&1 || status=$?
  test "$status" = 2
  test "$(cat "$testdir/retired.c")" = sentinel
  test ! -e "$testdir/retired.h"
done
# Stage 2: real bundle units, including a second native unit, linked into one module.
cp "$controller" "$testdir/controller.script"
cp src/tests/ldk_script_local_functions.script "$testdir/secondary.script"
printf 'controller_native\t%s/controller.script\nsecondary\t%s/secondary.script\n' "$testdir" "$testdir" > "$testdir/units.txt"
emit_native() {
  "$testdir/compiler" --emit-c "$testdir/controller.script" "$testdir/controller_native.c" --name controller_native --asset asset/script/third_person_controller.script --units "$testdir/units.txt" --depfile "$testdir/controller_native.d" --engine $engine
}
"$testdir/compiler" --emit-c "$testdir/controller.script" "$testdir/strict.c" --name strict --asset asset/script/third_person_controller.script --engine $engine
gcc $flags -Werror=implicit-function-declaration -fsyntax-only "$testdir/strict.c"
emit_native
grep -q 'ldk_character_controller_move(' "$testdir/controller_native.c"
if grep -q 'host->invoke' "$testdir/controller_native.c"; then exit 1; fi
grep -q 'controller.script' "$testdir/controller_native.d"
grep -q 'ldk_unit_controller_native' "$testdir/controller_native.c"
grep -q '^typedef struct ScriptState$' "$testdir/controller_native.c"
grep -q '^static void s_init(ScriptState \*self)' "$testdir/controller_native.c"
grep -q '^static void s_on_scene_start_' "$testdir/controller_native.c"
grep -q '^#include <ldk_input_action.h>$' "$testdir/controller_native.c"
if grep -E '^static .*controller_native_|^typedef struct controller_native_' "$testdir/controller_native.c"; then exit 1; fi
test -f "$testdir/controller_native.h"
# A no-op re-emission must not touch the C or header.
stat -c '%y' "$testdir/controller_native.c" "$testdir/controller_native.h" > "$testdir/timestamps"
sleep 1
emit_native
stat -c '%y' "$testdir/controller_native.c" "$testdir/controller_native.h" > "$testdir/timestamps2"
cmp "$testdir/timestamps" "$testdir/timestamps2"
"$testdir/compiler" --emit-c "$testdir/secondary.script" "$testdir/secondary.c" --name secondary --asset secondary.script --units "$testdir/units.txt" --depfile "$testdir/secondary.d" --engine $engine
# I/O errors must fail, not invoke any alternate backend.
if "$testdir/compiler" --emit-c "$controller" "$testdir/missing/output.c" --engine $engine 2>"$testdir/io.log"; then
  echo 'unexpected success on missing output directory'; exit 1
fi
grep -q 'Cannot create temporary output' "$testdir/io.log"
test ! -e "$testdir/missing/output.c"
# One actual dynamic module with a two native units.
printf 'LDK_SCRIPT_UNIT(controller_native)\nLDK_SCRIPT_UNIT(secondary)\n' > "$testdir/ldk_script_units.inc"
gcc $flags -fPIC -Werror=implicit-function-declaration -c "$testdir/controller_native.c" -o "$testdir/controller_native.o"
gcc $flags -fPIC -c "$testdir/secondary.c" -o "$testdir/secondary.o"
gcc $flags -fPIC -I"$testdir" -c src/ldk_script_bundle.c -o "$testdir/bundle.o"
gcc -shared "$testdir/controller_native.o" "$testdir/secondary.o" "$testdir/bundle.o" -lm -o "$testdir/game.so"
gcc $flags -DLDK_TEST_NATIVE_UNIT -rdynamic src/tests/native_c/test_controller.c "$testdir/controller_reference.c" $common $comet -L"$testdir" -Wl,-rpath,"$testdir" -l:game.so -lm -o "$testdir/test_integrated"
"$testdir/test_integrated"
# Print uses the runtime diagnostic callback, including nested local functions.
"$testdir/compiler" --emit-c src/tests/ldk_script_local_functions.script "$testdir/local_unit.c" --name local_unit --engine $engine
cat > "$testdir/run_local_unit.c" <<'LOCAL'
#include "ldk_script_bundle.h"
#include <stdlib.h>
#include <string.h>
extern const LDKScriptUnit ldk_unit_local_unit;
static float printed;
static void capture(float v, void *u) { (void)u; printed = v; }
int main(void)
{
  const LDKCompiledScript *c = ldk_unit_local_unit.native;
  void *s = malloc(c->state_size);
  c->initialize(s);
  LDKTypedEvent event = {.signature=c->entries[0].signature};
  strcpy(event.name,c->entries[0].name);
  LDKCompiledScriptError error = c->entries[0].run(s,&event,capture,NULL,NULL);
  free(s);
  return error.message || printed != 14;
}
LOCAL
gcc $flags "$testdir/run_local_unit.c" "$testdir/local_unit.c" -o "$testdir/run_local_unit"
"$testdir/run_local_unit"
# Whitespace and node positions must not regenerate even the C timestamp.
stat -c '%y' "$testdir/controller_native.c" "$testdir/controller_native.h" > "$testdir/layout_before"
cp "$testdir/controller_native.c" "$testdir/native.saved"
sed -i '0,/      x: /s/      x: .*/      x: 12345/' "$testdir/controller.script"
printf '\n' >> "$testdir/controller.script"
sleep 1
emit_native
cmp "$testdir/controller_native.c" "$testdir/native.saved"
stat -c '%y' "$testdir/controller_native.c" "$testdir/controller_native.h" > "$testdir/layout_after"
cmp "$testdir/layout_before" "$testdir/layout_after"
# A functional edit updates its own translation unit, not the other unit.
stat -c '%y' "$testdir/secondary.c" "$testdir/secondary.h" "$testdir/controller_native.h" > "$testdir/unchanged"
sed -i '0,/input_0: "TPC.Move"/s/input_0: "TPC.Move"/input_0: "TPC.MoveChanged"/' "$testdir/controller.script"
sleep 1
emit_native
if cmp -s "$testdir/controller_native.c" "$testdir/native.saved"; then
  echo 'semantic source fingerprint did not change'; exit 1
fi
stat -c '%y' "$testdir/secondary.c" "$testdir/secondary.h" "$testdir/controller_native.h" > "$testdir/unchanged2"
cmp "$testdir/unchanged" "$testdir/unchanged2"
echo 'Native unit and second native unit, semantic hashes and incremental output timestamps OK'
# Game functions use the same DLL, with no reflective invoker or exported wrapper.
mkdir -p "$testdir/project/include/custom"
cat > "$testdir/project/include/custom/game_node.h" <<'GAME'
#ifndef GAME_NODE_H
#define GAME_NODE_H
#include <ldk_script.h>
//@node category=Game
bool game_fog(bool enabled, u32 color, float density, float start);
#endif
GAME
game_header="$testdir/project/include/custom/game_node.h"
signature=$("$testdir/compiler" --catalog --engine $engine --game "$game_header" | awk -F '\t' '$1=="game_fog"{print $2}')
test -n "$signature"
sed -e 's/ldk_script_scene_fog_set/game_fog/' -e "s/2099266079/$signature/" src/tests/native_c/scene_fog.script > "$testdir/game_node.script"
"$testdir/compiler" --emit-c "$testdir/game_node.script" "$testdir/game_node.c" --name game_node --engine $engine --game "$game_header" --include-dir include src "$testdir/project/include"
grep -q 'game_fog(' "$testdir/game_node.c"
grep -q '^#include <custom/game_node.h>$' "$testdir/game_node.c"
# An earlier include directory that hides the declaration must not silently
# emit an include resolving to a different game header.
mkdir -p "$testdir/shadow/custom"
touch "$testdir/shadow/custom/game_node.h"
printf sentinel > "$testdir/shadowed.c"
if "$testdir/compiler" --emit-c "$testdir/game_node.script" "$testdir/shadowed.c" --engine $engine --game "$game_header" --include-dir include src "$testdir/shadow" "$testdir/project/include" 2>"$testdir/shadowed.log"; then
  exit 1
fi
grep -q 'outside or shadowed by include directories' "$testdir/shadowed.log"
test "$(cat "$testdir/shadowed.c")" = sentinel
test ! -e "$testdir/shadowed.h"
cat > "$testdir/game_node_test.c" <<'GAME'
#include "ldk_script_bundle.h"
#include <stdlib.h>
#include <string.h>
extern const LDKScriptUnit ldk_unit_game_node;
static bool called;
bool game_fog(bool enabled, u32 color, float density, float start)
{
  called = enabled && color == 4294967295u && density == .1f && start == 2.0f;
  return called;
}
int main(void)
{
  const LDKCompiledScript *c = ldk_unit_game_node.native;
  void *s = malloc(c->state_size);
  c->initialize(s);
  LDKTypedEvent ev = {.signature=c->entries[0].signature};
  strcpy(ev.name,c->entries[0].name);
  LDKCompiledScriptError error = c->entries[0].run(s,&ev,NULL,NULL,NULL);
  free(s);
  return error.message || !called;
}
GAME
gcc $flags -I"$testdir/project/include" -Werror=implicit-function-declaration "$testdir/game_node_test.c" "$testdir/game_node.c" -lm -o "$testdir/game_node_test"
"$testdir/game_node_test"
echo 'Native call to game implementation verified'
# Special C signatures must lower to static direct adapters, not reflection.
complex_header="$(realpath src/tests/native_c/complex_api.h)"
"$testdir/compiler" --emit-c src/tests/native_c/complex.script "$testdir/complex.c" --name complex --engine $engine --game "$complex_header" --include-dir include src src/tests/native_c
gcc $flags -Isrc/tests/native_c -Werror=implicit-function-declaration src/tests/native_c/test_complex.c "$testdir/complex.c" -lm -o "$testdir/test_complex"
"$testdir/test_complex"
echo 'Native arrays by value, pointer/count and pure multiple outputs OK'
# Public/imported units must retain the existing ABI and dependent headers.
mkdir -p "$testdir/imports"
fixture="$(realpath src/tests/script_imports)"
for unit in caller library facade; do
  printf '%s\t%s/%s.script\n' "$unit" "$fixture" "$unit"
done > "$testdir/imports/units.txt"
for unit in caller library facade; do
  "$testdir/compiler" --emit-c "$fixture/$unit.script" "$testdir/imports/$unit.c" --name "$unit" --asset "$unit.script" --root "$fixture" --registry "$fixture/test.ldk" --units "$testdir/imports/units.txt" --depfile "$testdir/imports/$unit.d" --engine $engine 2>"$testdir/imports/$unit.log"
done
gcc $flags -I"$testdir/imports" src/tests/test_ldk_script_imports.c "$testdir/imports/caller.c" "$testdir/imports/library.c" "$testdir/imports/facade.c" -lm -o "$testdir/test_imports"
"$testdir/test_imports"
# Exercise actual object compilation and relinking incrementally under GNU make.
# This is a portable build surrogate, not a claim about MSVC link timings.
printf 'int game_user_code(void) { return 7; }\n' > "$testdir/game_user.c"
cat > "$testdir/Makefile" <<MAKE
CC = gcc
CFLAGS = $flags -I$testdir -I$(pwd)/include -I$(pwd)/src -fPIC
all: game.so
game.so: controller_native.o secondary.o bundle.o game_user.o
	\$(CC) -shared \$^ -lm -o \$@
bundle.o: $(pwd)/src/ldk_script_bundle.c ldk_script_units.inc
	\$(CC) \$(CFLAGS) -c \$< -o \$@
MAKE
make -s -C "$testdir"
stat -c '%y' "$testdir/secondary.o" "$testdir/bundle.o" "$testdir/game_user.o" > "$testdir/obj.times"
stat -c '%y' "$testdir/controller_native.o" "$testdir/game.so" > "$testdir/changed.times"
printf '\n' >> "$testdir/controller.script"
sleep 1
emit_native
make -s -C "$testdir"
stat -c '%y' "$testdir/controller_native.o" "$testdir/game.so" > "$testdir/layout_obj.times"
cmp "$testdir/changed.times" "$testdir/layout_obj.times"
sed -i '0,/input_0: "TPC.MoveChanged"/s/input_0: "TPC.MoveChanged"/input_0: "TPC.MoveAgain"/' "$testdir/controller.script"
sleep 1
emit_native
make -s -C "$testdir"
stat -c '%y' "$testdir/secondary.o" "$testdir/bundle.o" "$testdir/game_user.o" > "$testdir/obj.times2"
stat -c '%y' "$testdir/controller_native.o" "$testdir/game.so" > "$testdir/changed.times2"
cmp "$testdir/obj.times" "$testdir/obj.times2"
if cmp -s "$testdir/changed.times" "$testdir/changed.times2"; then exit 1; fi
echo 'Incremental build: changed script object and game.so relinked, other objects untouched'
# Persistent strings: use the actual native instance runtime and STDX arena,
# and the engine's string API. Link only the relevant functions on GNU/Linux.
"$testdir/compiler" --emit-c src/tests/native_c/persistent_strings.script "$testdir/strings.c" --name strings --asset persistent_strings.script --engine $engine
grep -q 'ldk_script_string_concat(' "$testdir/strings.c"
if grep -q 'host->invoke' "$testdir/strings.c"; then exit 1; fi
cat > "$testdir/strings_stdx.c" <<'STDX'
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#define X_IMPL_ARENA
#define X_IMPL_HPOOL
#define X_IMPL_STRBUILDER
#define X_IMPL_STRING
#include <stdx/stdx_arena.h>
#include <stdx/stdx_hpool.h>
#include <stdx/stdx_strbuilder.h>
#include <stdx/stdx_string.h>
STDX
# Rename the general resource cleanup symbol so the harness can stub unrelated
# asset/audio cleanup while still exercising the true instance destructor.
gcc $flags -DLDK_EDITOR -ffunction-sections -fdata-sections -Dldki_script_resources_clear=unused_resource_cleanup -c src/ldk_script_functions.c -o "$testdir/string_functions.o"
gcc $flags -ffunction-sections -fdata-sections src/tests/native_c/test_persistent_strings.c "$testdir/strings.c" "$testdir/strings_stdx.c" "$testdir/string_functions.o" -Wl,--gc-sections -lm -o "$testdir/test_strings"
"$testdir/test_strings"
# Native UI scopes and implicit module context. The real runtime/service scope
# implementation is linked with a deterministic headless UI test backend.
"$testdir/compiler" --emit-c src/tests/native_c/ui_context.script "$testdir/ui_context.c" --name ui_context --engine $engine
grep -q 'ldk_audio_master_volume_set(ldk_module_get(LDK_MODULE_AUDIO)' "$testdir/ui_context.c"
grep -q 'ldk_asset_manager_audio_load_shared(ldk_module_get(LDK_MODULE_ASSET_MANAGER)' "$testdir/ui_context.c"
grep -q 'ldk_ui_label(ldk_script_ui_context_get()' "$testdir/ui_context.c"
if grep -q 'host->invoke' "$testdir/ui_context.c"; then exit 1; fi
"$testdir/compiler" --emit-c src/tests/ldk_script_scopes.script "$testdir/scopes.c" --name scopes --engine $engine
"$testdir/compiler" --emit-c src/tests/native_c/iterator_scope.script "$testdir/iterator_scope.c" --name iterator_scope --engine $engine
gcc $flags -DLDK_ENGINE -Werror=implicit-function-declaration -ffunction-sections -fdata-sections \
  src/tests/native_c/test_ui_context.c src/ldk_script_services.c src/ldk_script.c src/ldk_asset_path.c \
  "$testdir/ui_context.c" "$testdir/scopes.c" "$testdir/iterator_scope.c" "$testdir/strings_stdx.c" -Wl,--gc-sections -lm -o "$testdir/test_ui_context"
"$testdir/test_ui_context"
