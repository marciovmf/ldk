# Offline script compiler

`ldk_script_compiler` reads, validates and prepares visual
scripts without loading LDK, a game DLL, a scene or any assets. It uses Comet
to read annotated declarations. Its C generator is the sole execution backend.
Building either engine target from source (`ldk` or `ldk_monolithic`) also builds
the compiler. A game build compiles every .script below its runtree, using
the engine and game metadata inputs for that target.
## Editor and launcher builds

Build the engine and editor once after applying this change. A game built
against an older prebuilt engine cannot use the new module loader.

- Building the game DLL target also builds scripts.dll beside game.dll,
  in the project's .ldk/<configuration> directory. The scripts target can
  be rebuilt independently. On Play, the editor loads a private copy and
  releases it after the scene's final Stop handler and instance destruction.
  The next Play picks up a rebuild even when game.dll has not changed.
- The launcher links the generated units through game_static. A direct
  reference to the registry keeps every unit reachable in the final link.
  The launcher does not need scripts.dll.
- The registry uses normalized paths relative to the project runtree.
  Scene GUIDs are resolved through Asset Source first. Keep project GUID
  mappings and package metadata. Missing or incompatible compiled units fail
  scene startup; the launcher never executes a TML graph.
- Save script edits before Play. With Build on Play enabled, the existing
  game build also rebuilds scripts.dll. Otherwise rebuild the game or the
  scripts target manually. An attached dirty graph or a changed source
  compared with its compiled unit prevents Play, rather than running stale C.
- Unsupported nodes, invalid graphs and lowering errors fail the build.
  Node execution highlighting is not available in the compiled path yet.
- CMake watches additions and removals below runtree. The compiler writes
  one translation unit per asset under `scripts/<target>/<config>/`. The generated name includes
  the sanitized script basename and a relative-path hash, for example
  `s_third_person_controller_<hash>.c`. Relative path hashes distinguish equal
  filenames in different directories. A change to a declaration input
  invalidates generated scripts that use its catalog.
## Command line

CMake generates metadata input lists in the build tree. With no explicit
input groups the compiler selects the configured game's list by runtree,
the built-in demo list for demo scripts, or the engine list elsewhere.
Keep the build tree available. Pass --inputs with the path to
script_inputs/<configuration>/game.txt or game_static.txt to select
a particular build explicitly. Each manifest contains engine paths, a
[game] line and then game paths, one per line. Explicit --engine and
--game groups bypass automatic discovery.

From the LDK root after building RelWithDebInfo, these commands exercise
both the engine input actions and a game event.

```bat
bin\RelWithDebInfo\ldk_script_compiler.exe --emit-c demo\runtree\asset\script\third_person_controller.script controller.c --name controller
bin\RelWithDebInfo\ldk_script_compiler.exe --emit-c demo\runtree\test.script test.c --name test
```

The result always defines ldk_unit_<suffix> and ldk_compiled_<suffix>.
The build supplies --asset with the exact path relative to the runtree.

Each input group accepts a space-separated list of paths. Enclose individual
paths containing spaces in quotes. Give each group at most once.

- `--engine` supplies annotated engine files.
- `--game` supplies annotated game files. Their declarations can use types
  and systems from the engine group. Supply the actual metadata inputs.
  Comet does not follow C includes.
- `--catalog` prints tab-separated names, signatures, event and pure flags,
  return types, categories and typed pins. It can run without `--check`.
- `--check` loads one or more files, validates the graph and reports the
  counts of nodes, links, event entries and literal bindings.
- `--emit-c input.script output.c` validates one script and writes C11.
  Use it instead of `--check`. The destination directory must exist. The tool
  creates `output.c.tmp` exclusively and replaces the output on success.
- `--name` chooses the suffix of the generated symbol. It defaults to `script`
  and accepts 1 to 63 ASCII letters, digits or underscores. Give each script
  a distinct suffix when linking several scripts.
- `--deps` lists nodes in dependency order, including each incoming data
  or execution link with its original node and pin IDs. Native declarations
  include their source file and line. Conditional branches, loops and event
  dispatch still determine the runtime execution order.

The exit status is 0 for success, 1 for catalog, graph or emission errors and 2 for
invalid command syntax. A failed graph does not stop the remaining checks.
A successful check verifies the structure, types and saved signatures.
Existence of referenced entities, assets and native implementations is
checked later by the runtime or linker.
## Generating native C
- Allocate `state_size` bytes with malloc for each instance, call `initialize`
  once and free the allocation when the instance ends. Read variables by
  saved ID with `read`. String literals are immutable and live until the
  module unloads. The runtime snapshots dynamic strings into the dispatch
  arena and owns persistent variable strings separately. Entity variables
  start null and can be bound by the scene. The optional resolve callback
  initializes asset variables and reference literals against the running
  scene and asset source. Unresolved literals fail only when evaluated,
  while an unresolved asset variable fails instance initialization.
- The host selects entries by name and signature in saved order. Pass the
  matching `LDKTypedEvent` to each entry's `run` function. An optional callback
  receives Print values. The host supplies the live callable lookup, dispatch,
  split pin, string, collection and scope services. A non-null error message identifies the failed
  node and stops that entry. Earlier assignments remain visible.
- Supported entries include scene lifecycle, custom events and Timer.Elapsed.
  Sequence runs its output chains in pin order, Branch selects a chain,
  and TriggerEvent enqueues a notification via the Event System. Reflected
  function nodes call existing Comet invokers (including out parameters) or
  the script property adapters, after checking the saved signature.
  Inputs support Float, String, GetVariable, typed literals, split pins and
  built-in operators. Supported variable types are float, i32, u32, u64,
  bool, String, Entity, vectors, quaternions, matrices, assets, bounded
  native arrays and dynamic collections.
- ForRange, ForEachEntity, ForEachComponent and ArrayForEach run compiled
  Body callbacks through the shared scope service. Entity and collection
  snapshots permit mutation during iteration. The compiler emits explicit
  validity resets for values produced inside Body. Scene.UI scopes use the
  shared runtime UI service, including stable item IDs and
  guaranteed scope cleanup on errors. No native handler traverses graph
  nodes or links at runtime.
- Each statement evaluates data dependencies on demand, in pin order. Shared
  producers are reused within that statement. The next statement reads the
  current variable values. The compiler bounds nesting and code expansion.
  The runtime enforces an execution step budget.
- C emission rejects unsupported nodes even if disconnected, as well
  as graphs that cannot be lowered within the code generation limits.
  The broader `--check` command still validates these graphs. Rebuild both
  engine and script modules after this ABI change.
## Ownership and extension points

The standalone `ldk_script_model` library and the engine compile the same
`LDK_SCRIPT_MODEL_SOURCES`. Each target provides its own `ldki_script_lookup`.
The engine uses the live callable catalog. The tool builds an immutable
catalog with no native invokers and supports one open catalog per process.

1. Open the catalog with `ldki_script_catalog_open`. Keep source paths alive.
   For a resolved node use `ldki_script_catalog_native` to retrieve the
   original C signature, parameter mapping, context and array counts.
   Use `ldki_script_catalog_property` for the owner and field identity of
   synthetic callables. Offline component IDs are Comet IDs. The engine
   maps built-in IDs to the ECS when it binds live fields.
2. Load into a zero-initialized `LDKScript` with `ldki_script_from_tml_ordered`.
   Its optional order array contains graph indices, independent of saved IDs.
   Pass NULL when only validation is needed.
3. Call `ldki_script_prepare` with a validated graph and zeroed storage.
   `LDKPreparedScript` borrows the graph and catalog. It stores event entries,
   variable indices, links, split member chains and typed literal text.
   Each input uses a one-based index. A bit in `literal_mask` selects the
   literal table, otherwise the index identifies a link. Zero means unbound.
   Preparation is compiler-only execution planning; the runtime owns only
   compiled state and resolved references. Preparation preserves the saved
   order of execution links.
4. Free the order array, call `ldki_script_prepared_clear` even after failed
   preparation, then `ldk_script_clear`. Close the catalog only after releasing
   every graph that uses it.
