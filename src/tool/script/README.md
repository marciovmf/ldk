# Native script compiler

`ldk_script_compiler` validates and lowers .script graphs to C11 without
loading the engine, a game DLL, scene, or assets. Comet supplies metadata,
not a graph executor.

## Build and loading

The game DLL and game_static compile the generated sources as independent
translation units of the same game target. There is no script DLL, compiled
script host, interpreter, compatibility emitter or fallback. A failed
lowering is a build error; a failed emission leaves the previous C output
untouched. Rebuild the engine, editor, game and launcher together for game
ABI 30 / script bundle ABI 6. Bundles with earlier ABIs or untagged
source fingerprints are rejected. Reconfigure once and rebuild the game
module and engine to update the existing build graph.

The existing Event System, scene registrations, lifecycle order, instance
ownership, scene bindings, timers and resource disposal remain in the
runtime. Generated TriggerEvent calls the Event System directly. The runtime
runs the generated entry for a matching typed event; scripts do not install
a second set of lifecycle callbacks. The bundle contains metadata, state
initializers and entry points, not a graph executor or native invocation table.

The compiler writes one .c and .h per asset into:

    <build>/scripts/game/<configuration>/s_<script-name>_<path-hash>.c

The launcher uses scripts/game_static/<configuration>/. The file
ldk_script_units.txt maps generated names to source paths. View Generated C
uses the per-unit targets exposed in ldk_script_codegen_targets.txt. It
configures the workspace if necessary, generates only the selected script
and opens its C output after success, without building the game DLL. The
aggregate target remains the dependency of the normal game build. Native
units use ScriptState and static private names without the path hash;
only cross-unit symbols and generated filenames retain it. Identical generated files
retain timestamps, including after layout-only script edits. CMake continues
to track source, metadata, generated headers and depfiles; changes to one
script compile one changed object plus impacted dependencies. Existing
MSVC incremental link flags remain enabled for Debug and RelWithDebInfo.

## Native lowering

- Events, sequences, branches, typed persistent variables, private/public
  local functions, imports, returns, Print, scalar/vector/matrix operations,
  symbolic references and checked arithmetic.
- ForRange, ForEachEntity, ForEachComponent and ArrayForEach emit C loops.
  Entity/array iteration takes a snapshot before executing its body. The
  engine filters deleted and editor-only entities and releases snapshots
  on success, error or early Return. Array mutations cannot invalidate
  snapshot values.
- Fixed-size C arrays and dynamic collections are distinct. Dynamic
  collections retain their per-instance runtime ownership. Their dedicated
  collection operation service does not look up or invoke native function
  metadata.
- UI scopes are lexical regions; generated C closes the active scopes
  even on errors and Return. UI IDs include local call-site keys and loop
  keys. Implicit engine modules are resolved through ldk_module_get.
- Ordinary native API calls use their named C functions. Special signatures
  (fixed arrays by value, pointer/count inputs, mutable pointer inputs and
  pure multi-output functions) get static, per-call-site C adapters generated
  from Comet declarations. The adapters invoke the concrete C function
  directly; no runtime lookup or function-pointer dispatch is used.
- Synthetic property/asset-path nodes retain the existing property metadata
  and validation service because these field operations are reflected by
  design. It rejects ordinary native functions. There is no generic fallback.
- Persistent String storage is instance-owned, using a STDX string builder
  keyed by variable ID. Dynamic temporary strings use the dispatch arena.
  Scene bindings, snapshots and destruction retain their previous ownership.
- Symbolic entity/asset literals are resolved during initialization; an
  unresolved literal fails only when an executed statement evaluates it.
  Asset variable initialization failures still prevent instance creation.

## CLI

- --emit-c input.script output.c: native bundle unit; the sole build mode.
- --emit-native-c: standalone preview using the same emitter, without
  bundle/instance services; for inspection and emitter regression tests.
- --inputs: generated metadata manifest; --engine / --game: explicit
  annotated files. --root / --registry / --units resolve script imports.
- --include-dir directory...: ordered C compiler include directories (CMake
  supplies these from the target). Native headers are emitted relative to
  these directories; game headers outside them are rejected instead of
  embedding machine-specific absolute paths. For direct engine-only CLI
  invocations, the standard engine include/ tree is recognized.
- --asset supplies the exact runtree-relative path, --name chooses the
  generated symbol suffix, --depfile records dependencies.
- --check validates, --catalog prints the callable catalog, --deps reports
  graph dependencies. A check alone does not compile or link an engine API.

## Validation and limitations of this migration

Portable regression command, run from the project root:

    bash src/tests/native_c/test.sh /path/to/third_person_controller.script

The test exercises the supplied third_person_controller.script and the
repository fixtures: start + 16 update combinations, direct API calls,
event signature validation, instance isolation, public/imported functions and
TriggerEvent argument transport, strings (including 256 updates and aliasing),
UI scope unwinding and module access, bounded arrays, dynamic array snapshot
mutation, ranges, entity/component iteration, unresolved references, special
C API signatures, strict rejection/I/O failures, semantic hashes and
incremental GNU make object compilation/relinking. The script-model
regression executable also passed with comet_fixture.h.

The source snapshot contains src/, include/, cmake/ and CMakeLists.txt,
not the demo game/runtree or required external dependencies. This test
environment has GCC and GNU make, but no CMake or Visual Studio. The complete
Windows engine/editor/game build, actual renderer, full test_ldk_script suite
and testbed demo scripts have NOT been run. In particular, actual reflected
property access, UICombo interaction, every annotated callable, matrix split
combinations and actual Event System dispatch are not exhaustively exercised.
The bundle smoke test now checks the engine fixtures independently of the
optional demo; demo scripts compile with their actual game target, where
their native symbols are available. Controller/scope execution tests moved
from host mocks to the portable native test suite.

The emitter uses lexical result lifetimes. Reading an iterator output outside
its Body is a runtime error on the executed path, including after an empty
loop. Active scopes are unwound. Other execution results that escape a
conditional/loop body or are read before their producing node may still be
rejected instead of receiving the previous runtime validity error.
This is a remaining coverage issue; no compatibility fallback is supplied.
The current entry budget is conservative: expanded static cost is reserved
and dynamic statements/loop iterations also consume steps, so budget
exhaustion can occur sooner than under the old per-node executor. Native
symbols must be linkable; game functions declared only in .c can have a
generated extern prototype but private static functions and types visible
only within that translation unit need an appropriate header/export or
non-static definition. The standalone preview intentionally cannot execute
instance-owned services. Generated source and public headers are individually
replaced atomically, not a two-file filesystem transaction. A successful
translation does not prove a platform-specific link succeeds.

The retired interpreter sources have been removed from the source tree.
No CMake target references them.
