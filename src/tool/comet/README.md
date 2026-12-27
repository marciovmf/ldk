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
use either a standalone keyword or `key=value`. Node parameter lists allow spaces around commas and colons.
Use compact lists for other annotations. Inspector labels and group names support quoted strings.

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
| `//@node` | Exposes a native function as a visual script node. |
| `//@array` | Registers a bounded array typedef for use in native signatures. |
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

Place `//@node` on a named prototype in a scanned header. Implement the
function in the engine or game. Comet records the C declaration and the
annotation. The visual scripting code in `src/tool/schemc/ldk_schemc_nodes.c`
binds parameters to pins and emits typed C wrappers during metadata generation.
The runtime catalog exposes these nodes to the editor through
`ldk_function_metadata_count`, `ldk_function_metadata_get` and
`ldk_function_metadata_find`.

```c
//@node category=Transform output=rotation
LDK_API bool ldk_script_world_rotation_get(LDKEntity entity, Quat *rotation);

//@node input=entity,direction output=rotation
bool look_at(LDKEntity entity, const Vec3 *direction, Quat *rotation);

//@node pure input=value,scale output=value
void scale_vector(Vec3 *value, float scale);
```

- By default, values and pointers to const data are inputs. A `const char *`
  is a String input. An explicit `input=` list names every visible input.
- Declare each mutable pointer in `input=`, `output=` or both. The wrapper
  copies inputs into local storage and zeroes output-only values. Listing a
  parameter in both directions publishes its updated copy. The native
  function must never retain pointers to these values.
- The C declaration determines pin order. A node accepts up to 16 inputs and
  four pointer outputs. Slot zero holds the C return value, including the
  reserved slot for `void`. Use `ldk_function_invoke_outputs` for extra outputs.
  Check a native success flag before using the values it guards.
- `pure` requests evaluation on demand and requires at least one result.
  The developer guarantees that the function has no side effects and reads
  no mutable external state. Other nodes have execution pins.
- `category=Name` overrides the inferred editor group without affecting the
  signature. Use up to 63 letters, digits, underscores or hyphens.
- `context=audio` and `context=asset_manager` supply the matching first
  module pointer at invocation time. The pointer has no pin. These functions
  must have execution pins.

Supported values include scalars, vectors, quaternions, matrices, entities,
asset handles and bounded arrays. See `ldk_meta_type_find` for the type table.
A `const char *` return is an immutable borrowed string. Its storage must
remain readable through the caller's consumption of the result.
A null result becomes an empty string. Other pointer returns, variadic
declarations and unsupported types are rejected.
Event declarations have their own options, including explicit string bindings.

#### Bounded arrays

```c
//@node pure array=qs:count,ws:count
X_MATH_API Quat quat_interpolate(const Quat *qs, const float *ws, int count);

//@node array=vertices:vertex_count,indices:index_count
void draw_mesh(const Vec3 *vertices, u32 vertex_count,
    const u32 *indices, u32 index_count);
```

Each pair maps a const element pointer to a hidden `int`, `i32` or `u32`
parameter. The wrapper derives each count from the corresponding pin. In
`quat_interpolate`, each quaternion needs one weight, so the wrapper rejects
unequal lengths before calling C. In `draw_mesh`, the counts are independent.
Each pointer must receive between one and `LDK_FUNCTION_ARRAY_CAPACITY` (8)
elements. Multiple pins may have the same element type.

`LDKFunctionFloatArray` and `LDKFunctionQuatArray` are built in. Mark other
bounded array types once on the typedef. Use the same field names and order.

```c
//@array
typedef struct TestCometPoints
{
  u32 count;
  Vec3 values[3];
} TestCometPoints;

//@node pure
TestCometPoints test_comet_points(TestCometPoints points);
```

The capacity may be a decimal size from 1 to 8 or
`LDK_FUNCTION_ARRAY_CAPACITY`. Supported elements are `bool`, `i32`, `u32`,
`u64`, `float`, `Vec2`, `Vec3`, `Vec4` and `Quat`. Structs carry their own
count and can be inputs, outputs or return values. The wrapper checks the
declared capacity on conversion. Script types use `LDK_TYPE_ARRAY_OF` with
the element identity. Dynamic collections are separate.

#### Tool catalog and rebuilds

Tools read declarations with `ldk_meta_catalog_read`, resolve and validate
them with `ldk_meta_catalog_validate`, and release the catalog with
`ldk_meta_catalog_clear`. Type discovery precedes function binding.
`LDKMetaFunction` retains the annotation, return type and native parameters
in C order, including qualifiers, hidden parameters and pin mappings.
The native parameter mappings are one-based with zero for an absent mapping.

Rebuild metadata after editing a declaration. Replace old function markers
with `//@node` and update any affected script signatures. The count binding
changes the hash of `quat_interpolate`. Rebuild the editor and game together
for game ABI 26. Regenerate the engine and game headers. The layout of
`LDKFunctionValue` and every typed event containing it has changed.

### Visual script values and reflected properties

Script graphs use TML version 12. Each saved native node stores its reflected
name and signature. The editor generates pins from metadata and validates
links against `LDKTypeRef`.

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

Each inline argument uses `input_N` in TML and `node->literals[N]` in C.
N is the zero-based data input index. Execution pins, implicit contexts and
hidden counts have no slot. The tag of `ldk_script_timer_start` is `input_2`
because the first two arguments are seconds and repeat. Use
`ldk_script_node_input_index` to map a data pin to its root slot and
`ldk_script_node_input_type` to query the type at that slot.

The loader rejects `input_string`, `input_float_array` and `input_quat_array`.
Move their text to the corresponding indexed input before opening old graphs.
Inline literals hold 287 bytes plus the terminator. For longer strings use a
String constant or variable and connect it to the input. The String node
stores its own value in `node->string` (up to 511 bytes). Links override
inline values without deleting them.

Use `ldk_script_literal_parse` and `ldk_script_literal_format` for scalar,
compound and bounded array values. Separate scalar array elements with commas.
For vector and quaternion arrays, use commas between components and semicolons
between elements. Unlinked arrays default to one element, with weight 1 for
floats and the identity for quaternions. A split matrix or dual quaternion
combines identity defaults, the root literal and any linked members. An
unsplit native argument of either type requires an explicit literal or a link.
Opaque handles require a connection or a supported reference selection.

#### Runtime string ownership

Scripts expose one String type. `LDKFunctionValue.string` holds a borrowed
UTF-8 `const char *`. Assign a pointer to a NUL-terminated string when
constructing a C argument. Use `""` for an empty argument. Never write into
a returned pointer. A string parsed by `ldk_script_literal_parse` borrows the
source text. A direct `ldk_function_invoke` result follows the native
function's lifetime contract.

- Each instance owns its graph constants. Temporary results and snapshots
  use an `XArena` for the duration of one event dispatch, including all its
  entry points. Nested instances have separate arenas. A dispatch can request
  up to 64 MiB of temporary text. Allocation failure fails the affected node.
- Each persistent String variable owns an `XStrBuilder`. Assignments copy the
  text. A read snapshots the value so later writes cannot change an earlier
  result. String arrays own their elements, and For Each snapshots them
  before the first iteration. Timers own their tags.
- Typed event enqueue copies every string into the event allocation.
  Handlers may read those copies only during delivery.
- Native calls to string helpers outside script dispatch share a separate
  gameplay-thread arena. Call `ldk_script_strings_clear()` after the last
  consumer of a batch. Engine shutdown also releases this arena.

Runtime results can exceed the editor's fixed literal sizes. In the file
format a String constant or initial variable value holds up to 511 bytes.
Native destinations such as `XSmallstr` and asset paths retain their limits.

#### Variables and reflected properties

Variables retain stable IDs, names, types and initial values, using shared type
kinds and a separate `element_type` field for bounded arrays. Get Variable and
Set Variable select a variable by ID and type. Asset variables store asset
references rather than runtime handles; their references are resolved at scene
start. The Asset Path node converts a live supported asset handle to its
Asset Source path as String, with a success result. Inspector and script value
widgets share the underlying scalar/vector value editor.

The runtime also builds configurable component and system property Get/Set
nodes from existing `//@component`, `//@system`, `//@enum` and `//@inspect`
metadata. No separate `//@node` declaration is needed for each field.
Component property access takes an Entity input; system property access uses
the registered system ID. Only supported reflected fields are exposed; hidden
fields have no metadata, and readonly/runtime fields have no setter. Enum
properties use symbolic String values with the reflected choices. Component
writes respect registered property writers. Generic aggregate/array property
access is not supported. The runtime and offline catalog build these callables from the same
property descriptors.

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
until instances are destroyed. The offline script model uses the same prepared graph.
The current file format is TML version 12. See `src/tool/schemc/README.md`.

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
the queue rejects null strings and copies the full text into the payload. `category=Name` is accepted (the default is Events). `pure`, context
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
requires no Schematics or compiler changes. A signature change may require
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
| `Scene.Stop` | None | Once when the active scene script instance is stopped, before its compiled instance state is released and before old scene systems are stopped and before the old ECS scene is cleared. |

These are engine-owned lifecycle hooks, not generated C emitters. Their
metadata has `event=true` and `return_type=LDK_FIELD_VOID`; generated custom
events have a Bool return type. `ldk_event_metadata_can_emit` distinguishes
emittable events from receive-only hooks. They appear in OnEvent but not in
Trigger Event, and the public typed emission/queue APIs reject their reserved
names. The engine executes these hooks at its existing lifecycle boundaries,
by dispatching the compiled OnEvent handlers. They are not delivered to native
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
`//@node` declaration to this input set; including an arbitrary header from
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
