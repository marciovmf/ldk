# Comet

Comet is LDK's build-time metadata generator. It scans annotated C headers and
source files and generates a C header containing component registration,
system descriptors, reflected fields, enum values, editor callback metadata and
native function metadata and invocation wrappers.

C does not provide built-in reflection. Comet keeps C declarations as the single
source of truth for the ECS, scene serialization and editor Inspector, avoiding
manual registration and duplicated property descriptions. It is a lightweight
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
reflected signature. The editor discovers functions and their pins through the
runtime catalog. Names and signature hashes identify function nodes in scripts.

Supported values are `float`, `bool`, `int` / `int32_t` / `i32`, `u32`, `u64`,
`Vec2`, `Vec3`, `Vec4`, `Quat`, `QuatDual`, `Mat2`, `Mat3`, `Mat4`,
`LDKEntity`, `LDKAssetPrefab`, and `void` (return only). Functions have at most
16 reflected input arguments. Options:

- `category=Name`: explicit editor group (letters, digits, `_`, `-`, up to
  63 characters). Overrides the group inferred from the module context or
  known native name prefix. Category changes do not change the signature hash.
- `pure`: no side effects or external mutable state; evaluated on demand.
  Pure functions must have a return value or an output parameter. Other
  functions have execution pins.
- `context=audio` or `context=asset_manager`: resolve the matching first
  module pointer at invocation time, without an input pin.
- `string=parameter_name`: pass a script-owned, null-terminated string as
  a `const char *` argument. The function must not retain this pointer.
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

Other pointer parameters, pointer returns, variadic functions and unsupported
types are rejected. `src/ldk_script_math.h` redeclares the public STDX math
functions, including the inline scalar helpers, with annotations. No math
implementation is duplicated.

Field and function reflection use the same native type recognition table and
`LDKFieldType` identifiers (`include/ldk_type.h`). `LDKTypeRef` qualifies an
array with its element kind using `LDK_TYPE_ARRAY_OF`. Native invocation
storage (`LDKFunctionValue`) is independent of the reflected type identity;
for example, `XSmallstr` fields and `const char *` inputs share String identity.
Existing signature hashes retain their original encoding for compatibility.

Script graphs saved as TML version 4 retain inline values in `input_N` fields,
where N is the zero-based reflected input index. Scalars and supported vector
and quaternion values use the shared scene TML value codec. Strings use
`input_string`; bounded lists retain `input_float_array` and `input_quat_array`
text encoding. Versions 1 through 3 are read and migrated on save. A link
overrides its inline value without deleting it. Unlinked scalar and vector
inputs use zero, quaternions use identity, strings use empty text, and lists
default to one identity quaternion / weight 1. Matrices, dual quaternions and
handles must be connected. Editor text for vector and quaternion literals uses
comma-separated components; quaternion lists use semicolons between quaternions.

Variables retain stable IDs, names, types and initial values. Version 4 stores
shared type kinds and, for bounded arrays, a separate `element_type` field.
GetVariable and SetVariable nodes reference the variable ID and type.
Variables are initialized once per scene-start run, shared by its entry points,
and reset on the next scene start. Runtime assignments are not serialized.
Scene-specific reference resolution, aggregate XArrays, and native invocation
storage remain with their consumers. Shared Inspector value widgets and
reflected component/system property access are not part of this migration.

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

Declare an event using a single-line prototype in a scanned game source or
header. Do not provide an implementation: Comet generates the emitter.

```c
//@event
bool demo_button_pressed(u32 button, float value);
```

Call `demo_button_pressed(1u, 0.25f)` on the engine thread during a game
session. The returned boolean reports whether the event was queued. The
payload is copied, delivered at the next simulation dispatch boundary, and
released after delivery. `OnEvent` exposes the reflected parameters as output
pins. Native custom-event handlers can use `ldk_event_typed_get()` to inspect
this payload during the callback. Unlike platform events, typed notifications
are not consumed by a handler returning true.

Use supported by-value function reflection types. Context parameters, output
parameters and array adapters are not supported for event declarations.
Strings passed using the `string=parameter` option are copied into the event
payload. The existing untyped custom-event API retains its borrowed-pointer
contract. No separate registration of an emitter is required.

## Running Comet

Comet runs automatically through LDK's CMake build. It can also be invoked directly:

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
