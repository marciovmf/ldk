# Comet

Comet is LDK's build-time metadata generator. It scans annotated C headers and
source files and generates a C header containing component registration,
system descriptors, reflected fields, enum values, editor callback metadata and
native function metadata and invocation wrappers, and typed custom-event
metadata and emitters.

C does not provide built-in reflection. Comet keeps C declarations as the single
source of truth for the ECS, scene serialization, editor Inspector and visual
scripting, avoiding manual registration and duplicated type and property
descriptions. It is a lightweight
source parser, not a full C compiler.

## Annotation syntax

Annotations are ordinary C line comments beginning with `//@`. Place them
before the declaration they describe. Options are separated by whitespace and
use either a standalone keyword or `key=value`. Comma-separated lists must not
contain spaces. Inspector labels and group names support quoted strings.

```c
//@enum
typedef enum MovementMode
{
  MOVEMENT_WALK,
  MOVEMENT_RUN
} MovementMode;

//@component
typedef struct Movement
{
  //@begin_group "Movement Settings"
  //@inspect slider min=0 max=100 label="Movement Speed"
  float speed;
  MovementMode mode;
  //@end_group

  //@inspect hidden runtime
  bool dirty;
} Movement;
```

Supported field types are reflected automatically; `//@inspect` is only needed
to customize their metadata. Unsupported unannotated fields are skipped.

## Declaration annotations

| Annotation | Purpose |
| --- | --- |
| `//@component` | Registers a component struct and generates field metadata. |
| `//@component systems=A,B` | Associates systems with the scene when the editor adds the component. This is not a runtime dependency. |
| `//@enum` | Reflects a typedef enum for use in fields and Inspector selection. |
| `//@system` | Registers a stateful system struct or a function-based system. |
| `//@function` | Exposes an externally linked native function to scripting. |
| `//@event` | Declares a typed custom event and generates its C emitter and reflected signature. |
| `//@editor_callback` | Exposes a function as a component or system editor callback. |
| `//@inspect ...` | Customizes the following field. |
| `//@begin_group "Name"` | Opens an Inspector property group. Groups may be nested. |
| `//@end_group` | Closes the current property group. |

### Systems

```c
void test_comet_system_update(
    void *data, const LDKEntityGroup *group, float dt);

//@system name=TestCometSystem update=test_comet_system_update
typedef struct TestCometSystem
{
  float rate;
} TestCometSystem;
```

System options:

- `name=Name`: system name (defaults to the typedef or function name).
- `initialize=fn` (or `init=fn`), `update=fn`, `terminate=fn`: lifecycle callbacks.
- `components=ID,ID`: required component type identifiers (up to 16).
- `flags=EXPR`: system flags (default `LDK_SYSTEM_FLAG_ENABLED`).
- `bucket=EXPR`: execution bucket (default `LDK_SYSTEM_BUCKET_UPDATE`).
- `order=EXPR`: execution order (default `0`).

A stateful system needs at least one lifecycle callback. For a function-based
system, annotate the update function directly and omit `update=`. Expressions
in options must not contain whitespace.

### Editor callbacks

```c
//@editor_callback component=Movement flags=Manual label=Reset_Movement
void movement_reset(LDKEntity entity, float dt);
```

Specify exactly one owner (`component=Type` or `system=Name`) and one or both
flags: `Manual` (Inspector action) and `OnEditorUpdate` (editor update callback).
Combine flags using a comma: `flags=Manual,OnEditorUpdate`. The optional `label=`
uses underscores for spaces and defaults to the function name.

Required signatures:

- Component: `void fn(LDKEntity entity, float dt)`
- System: `void fn(u64 system_id, void *data, float dt)`

### Native functions

```c
//@function pure
X_MATH_API float float_lerp(float a, float b, float t);
```

Place the annotation on a named function prototype in a header included in the
Comet metadata input set. Comet generates a typed C invocation wrapper and a
reflected signature. The editor discovers functions and their typed pins
through the runtime catalog (`ldk_function_metadata_count`, `ldk_function_metadata_get` and
`ldk_function_metadata_find`). Names and signature hashes identify function
nodes in scripts. Engine and game metadata are combined at runtime. There is
no need to implement a node or register an invocation wrapper manually.

For example, expose a game function in a scanned header:

```c
//@function category=Gameplay
bool character_damage(LDKEntity entity, float amount);
```

Implement it normally in a C source file linked into the game. The editor
shows it under Gameplay, with execution input/output pins, an Entity and a
Float input, and a Bool result. Unlike an event emitter, the implementation is
provided by the developer. The wrapper calls the native function when the
node executes. An annotated header must be part of the Comet input set (see
Running Comet below).

Supported values are `float`, `bool`, `int` / `int32_t` / `i32`, `u32`, `u64`,
`Vec2`, `Vec3`, `Vec4`, `Quat`, `QuatDual`, `Mat2`, `Mat3`, `Mat4`,
`LDKEntity`, all nine supported asset handles (`LDKAssetPrefab`, `LDKAssetFont`,
`LDKAssetTextureAtlas`, `LDKAssetImage`, `LDKAssetAudio`,
`LDKAssetKeyframeAnimation`, `LDKAssetMesh`, `LDKAssetMaterial`,
`LDKAssetSkybox`), and `void` (return only). Strings and bounded lists require
explicit adapters. Functions have at most 16 reflected input arguments. Options:

- `category=Name`: explicit editor group (letters, digits, `_`, `-`, up to
  63 characters). Overrides the group inferred from the module context or
  known native name prefix. Category changes do not change the signature hash.
- `pure`: no side effects or external mutable state; evaluated on demand.
  Pure functions must have a return value or an output parameter. Other
  functions have execution pins.
- `context=audio` or `context=asset_manager`: resolve the matching first
  module pointer at invocation time, without an input pin.
- `string=parameter_name`: pass a script-owned, null-terminated string as
  a `const char *` argument. Repeat `string=` for each string parameter,
  for example `string=a string=b`. Each name must refer to a distinct string
  input. The function must not retain these pointers.
- `out`: explicitly declares that trailing mutable pointer parameters are
  single-value outputs (up to three). They must not be retained by the native
  function. For example, `//@function pure out` on `mat4_decompose` produces
  three output pins. Return slot 0 is reserved for the C return type, including
  `void`; output parameters occupy subsequent slots. The invocation initializes
  outputs to zero; callers must check any native success return before using
  them. Use `ldk_function_invoke_outputs` for functions with extra outputs.
- `array_count=count`: exposes `const float *` and/or `const Quat *` inputs as
  bounded typed lists, one of each type, and derives the final `int count`
  argument. Generated wrappers reject empty, oversized or unequal-length lists.
  The lists hold at most `LDK_FUNCTION_ARRAY_CAPACITY` (8) entries and their
  pointers must not be retained. Example: `quat_interpolate`.

For example, `//@function category=Gameplay string=name` exposes a function
with a `const char *name` parameter as a String input. A function annotated
`//@function out` with a final `Vec3 *position` parameter exposes a Vec3 output
in addition to its native return value. The `pure` keyword is a contract, not
an automatic analysis of the implementation: do not mark a mutable property
read, random number generation or an operation with side effects as pure.

Other pointer parameters, pointer returns, C variadic functions and unsupported
types are rejected. Intrinsic visual-script operators with configurable numbers
of pins are not C variadic functions. `src/ldk_script_math.h` redeclares the public STDX math
functions, including the inline scalar helpers, with annotations. No math
implementation is duplicated.

Field and function reflection use the same native type recognition table and
`LDKFieldType` identifiers (`include/ldk_type.h`). `LDKTypeRef` qualifies an
array with its element kind using `LDK_TYPE_ARRAY_OF`. Native invocation
storage (`LDKFunctionValue`) is independent of the reflected type identity;
for example, `XSmallstr` fields and `const char *` inputs share String identity.
The same type table is used for event declarations. Existing function and
custom-event signature hashes retain their original encoding for compatibility.
Parameter names, types and order matter; changing a reflected signature can
invalidate existing nodes, while changing `category` does not. Rebuild the
metadata and the game module after editing an annotation.

### Visual script values and reflected properties

Script graphs use TML version 10. Versions 1 through 9 are read; saving writes
the current version. Version 4 introduced the shared scene value codec and
unified type identities, version 5 configurable nodes, version 6 `OnEvent`,
version 7 `Trigger Event`, version 8 collections, version 9 UI scope nodes,
and version 10 compound pins. A saved node references its reflected name and
signature, not an address or catalog index. The editor generates pins from
metadata and validates links against `LDKTypeRef`.

Right-click a compound input or output pin in Schematics to select `Split Pin`.
Vectors and quaternions expose scalar components; matrices expose column
vectors, and dual quaternions expose real and dual quaternions. Matrix columns
and dual quaternion components may themselves be split. Expanded parents are
non-connectable group rows. Disconnect a pin and its descendants before using
`Split Pin` or `Recombine Pin`. The optional `split_N` field stores the root and
child expansion bits; compound link IDs encode the member path. Member reads
use the existing value slot and evaluation rules; member input links replace
only the corresponding portions of the root literal. The schema covers these
fixed-size native value types, not arbitrary C structs or collections.

The temporary output-only v10 format (`split_outputs_N` bitsets) is read on a
best-effort lossless basis: member links are translated to the compound pin
IDs, and parents with only whole-value links are recombined. Graphs with both
whole-value and member links on the same output cannot be represented by the
original compound design and are rejected without modifying the loaded graph.

Inline values are retained in `input_N` fields, where N is the zero-based
reflected input index. Scalars and supported vector and quaternion values use
the shared scene TML value codec. The first string input uses `input_string`;
additional string inputs use `input_N` (their parameter index). Additional
inline strings have the normal `LDK_SCRIPT_LITERAL_CAPACITY`; connect a String
node or variable for longer text. Bounded lists retain `input_float_array` and
`input_quat_array` text encoding. A link overrides its inline value without
deleting it. Unlinked scalar and vector inputs use zero, quaternions use
identity, strings use empty text, and lists default to one identity quaternion /
weight 1. Split matrix and dual quaternion inputs assemble values from identity
defaults, explicit root literals, and linked members; existing unsplit native
arguments of those types still require a connection or explicit literal.
Compound literals for matrices and dual quaternions use comma-separated
components; quaternion lists use semicolons between quaternions. Opaque handles
require a connection or a supported reference selection.

Variables retain stable IDs, names, types and initial values, using shared type
kinds and a separate `element_type` field for bounded arrays. Get Variable and
Set Variable select a variable by ID and type. Asset variables store asset
references rather than runtime handles; their references are resolved at scene
start. The Asset Path node converts a live supported asset handle to its
Asset Source path as String, with a success result. Inspector and script value
widgets share the underlying scalar/vector value editor.

The runtime also builds configurable component and system property Get/Set
nodes from existing `//@component`, `//@system`, `//@enum` and `//@inspect`
metadata. No separate `//@function` declaration is needed for each field.
Component property access takes an Entity input; system property access uses
the registered system ID. Only supported reflected fields are exposed; hidden
fields have no metadata, and readonly/runtime fields have no setter. Enum
properties use symbolic String values with the reflected choices. Component
writes respect registered property writers. Generic aggregate/array property
access is not supported. These nodes are runtime-generated callables, not
additional functions emitted by Comet.

A scene script is instantiated when the scene starts, with its variables
initialized once. All entry points share these runtime values, including
successive events and simulation ticks. Pause/resume preserves them; scene
replacement or STOP destroys the instance. Runtime assignments are not
serialized. During editor PLAY the matching unsaved graph can be used as a
private snapshot, leaving the authoring graph and asset file unchanged.

`LDKScript` owns dynamically allocated node, link and variable storage. C callers
zero-initialize it, use `ldk_script_reserve` before adding entries, use
`ldk_script_copy` for independent snapshots (not assignment), and call
`ldk_script_clear` when finished. Loading replaces an initialized destination
only on success. A runtime instance owns its copy and resolves metadata,
variable indices and link adjacency at creation. Its execution storage is reused
between entry points and sized by the actual graph. Metadata must remain valid
until instances are destroyed. The prepared graph is not a bytecode VM; the
serialized format remains version 7.

## Inspector options

Multiple options can be combined in a single `//@inspect` annotation.

| Option | Meaning |
| --- | --- |
| `readonly` | Prevent editing in the Inspector. |
| `runtime` | Exclude the field from scene serialization. |
| `hidden` | Omit the field from generated field metadata entirely. |
| `headline` | Use the field value as the collapsed group or array element title. |
| `header_toggle` | Display a boolean in its group header. |
| `slider` | Use a slider widget. |
| `enum` | Explicitly select a reflected enum field. |
| `min=N`, `max=N` | Set numeric bounds. |
| `label=Name`, `label="Display Name"` | Override the display name. |
| `widget=NAME` | Override the inferred Inspector widget. |
| `source=field` | Reference the atlas field used by an `ATLAS_REGION` widget. |

Recognized `widget=` values (case-sensitive):

```text
DEFAULT CHECKBOX I32 U32 FLOAT SLIDER VEC2 VEC3 VEC4 QUAT MAT4
ENUM ENTITY EULER COLOR STRING RESOURCE_MESH ATLAS_REGION
ASSET_MESH ASSET_FONT ASSET_IMAGE ASSET_MATERIAL ASSET_SKYBOX
ASSET_AUDIO ASSET_KEYFRAME_ANIMATION ASSET_TEXTURE_ATLAS ASSET_PREFAB
```

Automatically recognized field types include `bool`, `int`, `i32`, `u32`,
`u64`, `float`, `XSmallstr`, `Vec2`, `Vec3`, `Vec4`, `Quat`, `Mat4`,
`LDKEntity`, supported LDK asset handles, `LDKResourceMesh` and annotated enums.

### Dynamic arrays

STDX `XArray` and `XArray_T` pointer fields require `element_type=T` to be
reflected. The element type must be supported or a resolvable struct.

```c
//@inspect element_type=TestCometElement max_count=8 stable
XArray_TestCometElement *elements;
```

Additional array options:

| Option | Meaning |
| --- | --- |
| `element_type=T` | Declares the array element type. |
| `initializer=fn` | Initializes newly added elements. |
| `on_change=fn` | Callback for array changes. |
| `max_count=N` | Sets the maximum element count. |
| `limit_field=field` | Uses a reflected `u32` field in the same struct as the count limit. |
| `stable` | Preserves index identity: append and remove-last only, no reordering. |

## Typed custom events

Declare an event using a named prototype in a scanned game source or header.
Do not provide an implementation: Comet generates the emitter.

```c
//@event
bool demo_button_pressed(u32 button, float value);

//@event string=name
bool demo_item_collected(const char *name, u32 count);

//@event
bool demo_finished(void);
```

The return type must be `bool`. An event supports up to 16 named by-value
parameters of the supported function reflection types. Zero parameters are
written as `(void)`. Use one `string=parameter_name` annotation for each `const char *` input;
the emitter rejects a null or oversized string and copies valid text into the
payload. `category=Name` is accepted (the default is Events). `pure`, context
parameters, output parameters and array adapters are not supported.

The generated metadata uses `LDKFunctionMeta` with `event=true`, the event
name, a signature hash and the reflected parameter list. It does not expose a
native invocation wrapper for a normal Function node. The generated C emitter
packs its arguments into `LDKFunctionValue` and calls `ldk_event_emit`. No
separate event registration is required. The event catalog is available through
`ldk_event_metadata_count`, `ldk_event_metadata_get` and
`ldk_event_metadata_find`.

For example, the demo UI can call `demo_button_pressed(1u, 0.25f)` when a button
is pressed. The return value reports whether the event was queued, not whether
any listener ran or succeeded. Rebuild the game module after adding or
changing a declaration so that the generated emitter and editor metadata agree.

### OnEvent and Trigger Event

Both are configurable nodes in the Events category:

| Node | Pins and behavior |
| --- | --- |
| OnEvent | No input pins. Exec output and one typed output for each reflected parameter. Executes when the selected event is delivered. |
| Trigger Event | Exec input, one typed input per parameter, Then output, and Bool Success output. Queues the event using `ldk_event_emit`. Then continues after the emission attempt, even if Success is false. |

For `demo_button_pressed`, OnEvent has `button (u32)` and `value (float)`
outputs; Trigger Event has corresponding inputs. Connect the execution pins
as well as the data pins. Event parameters are only available during the
matching OnEvent execution. Success is available only after Trigger Event
executes. The node combo and pins are derived from metadata; adding an event
requires no Schematics or interpreter changes. A signature change may require
reconfiguring the affected nodes. A graph may contain several entry points
for the same event.

C emitters and Trigger Event share the same Event System. C callbacks may
register with `ldk_event_handler_add` or `ldk_event_handler_try_add`, using
`LDK_EVENT_TYPE_CUSTOM` and `ldk_event_typed_get()` to inspect the event during
the callback. The payload includes its name, signature, count and typed values.
Do not retain a pointer to the event or its payload after returning from the
callback. Unlike platform events, typed notifications are not consumed by a
handler returning true.

### Delivery and lifetime

Emitters run on the engine thread during a game session. They copy their
payload into the dynamic event queue; no handler executes recursively from
an emitter. Typed gameplay events are delivered as a batch at the simulation
boundary, before the gameplay update. Events emitted by handlers during that
batch remain queued until the next eligible tick. PAUSE discards queued typed
gameplay events instead of replaying old clicks; STEP runs one simulation tick.
Pending events from the previous scene/session are discarded during scene
replacement or STOP. A discard requested during broadcast affects only the
entries present at that request, not events emitted by the new scene afterward.
The existing untyped custom-event API retains its borrowed-pointer contract.

The queue and handler registry use dynamic STDX arrays; the previous fixed
255-event and 32-handler storage limits no longer apply. The engine applies a
separate typed-event admission policy (4096 pending events) and delivers at most
1024 events from the initial batch per simulation tick. The active scene script
shares a 100000-step budget across custom events in that batch. Lifecycle hooks
retain independent 100000-step budgets, so a custom event flood cannot consume
the entire Scene.Update allowance. An event interrupted by a script error is not
replayed; remaining queued events stay FIFO for a later tick. New events rejected
by the admission policy return false and produce an overload diagnostic. The
low-level queue limit is configurable through
`ldk_event_queue_typed_pending_limit_set` (zero disables the limit). Native
function calls are not time-limited, and these safeguards do not detect logical
cycles. The editor highlights recently executed/evaluated nodes and sticky node
errors, and identifies whether PLAY uses a saved asset or an in-memory snapshot.

### Engine-owned scene lifecycle events

The same event metadata catalog includes three receive-only events:

| Event | Parameters | When |
| --- | --- | --- |
| `Scene.Start` | None | Once when the scene script instance starts, after variable initialization and scene-system initialization. |
| `Scene.Update` | `delta_time` (float, seconds) | Once per eligible simulation tick, after queued typed events are delivered and before gameplay systems and game update. Not during ordinary PAUSE; STEP executes it once. |
| `Scene.Stop` | None | Once when the active scene script instance is stopped, before its variables and graph are released and before old scene systems are stopped and before the old ECS scene is cleared. |

These are engine-owned lifecycle hooks, not generated C emitters. Their
metadata has `event=true` and `return_type=LDK_FIELD_VOID`; generated custom
events have a Bool return type. `ldk_event_metadata_can_emit` distinguishes
emittable events from receive-only hooks. They appear in OnEvent but not in
Trigger Event, and the public typed emission/queue APIs reject their reserved
names. The engine executes these hooks at its existing lifecycle boundaries,
using the same OnEvent interpreter dispatch. They are not delivered to native
custom-event queue handlers. C game code keeps its existing lifecycle APIs.
Custom events emitted from a lifecycle handler still use the deferred queue;
notifications emitted during Scene.Stop are discarded on teardown.

New scripts use OnEvent with `Scene.Start` instead of a dedicated On Scene
Start node. Legacy `OnSceneStart` file nodes migrate to this selection when
loaded (preserving IDs, positions and execution links); saving persists the
new representation. The old intrinsic kind is still supported for C-authored
legacy graphs. No extra event node is required for each lifecycle hook.

## Running Comet

Comet runs automatically through LDK's CMake build. The game metadata input
set includes component/system headers and explicitly listed game sources,
including headers listed as game sources. Add a header containing a
`//@function` declaration to this input set; including an arbitrary header from
a scanned source does not make Comet recursively parse it. Event prototypes
may also be declared directly in a scanned `.c` file, as in the demo.
Generated metadata is compiled into the engine or game module; do not define
an event emitter a second time or include generated implementations in multiple
translation units.

Comet can also be invoked directly:

```sh
comet output.h input1.h input2.c
comet output.h game.h --external-systems native.h
```

`--external-systems` makes native system declarations available for resolving
component associations without emitting their metadata again.

Keep annotated declarations simple: explicitly inspected fields must use
supported single-line declarations; ordinary C arrays and arbitrary pointers
are not supported. Comet reports invalid annotations and unresolved metadata
references as generation errors. Edit the source declarations rather than the
generated header.

See `src/tests/comet_fixture.h` and `src/tests/test_ldk_comet.c` for working
examples and parser tests.
