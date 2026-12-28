#include "ldk_editor_inspector_private.h"
#include "../ldk_editor_value.h"
#include "../../module/ldk_ui_clip.h"
#include "../undo/ldk_editor_undo_property.h"
#include "../ldk_editor_asset_field.h"
#include "../ldk_editor_console.h"
#include "../ldk_editor_entity_ops.h"
#include "../ldk_editor_hierarchy_viewer.h"
#include "../scene/ldk_editor_scene_ops.h"
#include "../ldk_editor_terrain.h"
#include <ldk_property.h>
#include <component/ldk_post_processing.h>
#include <component/ldk_material_instance.h>
#include <component/ldk_collider.h>
#include <component/ldk_creature.h>
#include <component/ldk_camera.h>
#include <component/ldk_spring_arm.h>
#include <component/ldk_character_movement.h>
#include <component/ldk_instanced_mesh_source.h>
#include <component/ldk_keyframe_animation_source.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_terrain_component.h>
#include <component/ldk_transform.h>
#include <ldk_mesh_asset.h>
#include <module/ldk_ecs.h>
#include <stdx/stdx_array.h>
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct LDKEditorInspectorInputState
{
  LDKEntity entity;
  u32 component_type;
  u32 field_offset;
  u32 value_index;
  LDKUIId widget_id;
  char buffer[LDK_EDITOR_INSPECTOR_INPUT_CAPACITY];
  bool valid;
} LDKEditorInspectorInputState;

typedef struct LDKEditorInspectorEulerState
{
  LDKEntity entity;
  u32 component_type;
  u32 field_offset;
  const void *component;
  Vec3 degrees;
  Quat rotation;
  Vec3 edit_original_degrees;
  Quat edit_original_rotation;
  LDKUIId edit_widget_id;
  bool editing;
  bool valid;
} LDKEditorInspectorEulerState;

static LDKEditorInspectorInputState s_editor_inspector_input_state = {0};
static LDKEditorInspectorEulerState s_editor_inspector_euler_state = {0};
static u32 s_editor_inspector_row_group_depth = 0u;

u32 ldki_editor_inspector_row_group_depth(void)
{
  return s_editor_inspector_row_group_depth;
}

static char
    s_editor_inspector_input_buffer[LDK_EDITOR_INSPECTOR_INPUT_CAPACITY] = {0};
typedef struct LDKInspectorArrayEditContext
{
  LDKEntity entity;
  u32 component_type;
  u32 array_field_index;
  u32 element_index;
  const LDKComponentMeta *element_meta;
  const LDKArrayFieldMeta *array_meta;
  void *component;
  void *element;
} LDKInspectorArrayEditContext;

/* Only active while rendering a single reflected array element. */
static LDKInspectorArrayEditContext s_editor_array_edit;
static void s_editor_inspector_input_state_clear(void)
{
  memset(&s_editor_inspector_input_state, 0,
      sizeof(s_editor_inspector_input_state));
}

void ldki_editor_inspector_edit_state_clear(void)
{
  memset(&s_editor_inspector_euler_state, 0,
      sizeof(s_editor_inspector_euler_state));
  s_editor_inspector_input_state_clear();
}

static bool s_editor_inspector_input_state_matches(LDKEntity entity,
    u32 component_type, const LDKComponentFieldMeta *field, u32 value_index)
{
  return s_editor_inspector_input_state.valid &&
         ldki_editor_entity_equal(
             s_editor_inspector_input_state.entity, entity) &&
         s_editor_inspector_input_state.component_type == component_type &&
         s_editor_inspector_input_state.field_offset == field->offset &&
         s_editor_inspector_input_state.value_index == value_index;
}

static u32 s_editor_inspector_field_input_box(LDKUIContext *ui,
    LDKEntity entity, u32 component_type, const LDKComponentFieldMeta *field,
    u32 value_index, char *buffer, u32 buffer_size, const float *float_value)
{
  bool state_matches;
  char *input_buffer;
  LDKUIRect rect;
  LDKUIId id;
  u32 result;

  if (!ui || !field || !buffer || buffer_size == 0)
  {
    return LDK_UI_INPUT_BOX_NONE;
  }

  state_matches = s_editor_inspector_input_state_matches(
      entity, component_type, field, value_index);

  if (state_matches && s_editor_inspector_input_state.widget_id != 0 &&
      ui->focused_id != s_editor_inspector_input_state.widget_id)
  {
    s_editor_inspector_input_state_clear();
    state_matches = false;
  }

  /* Reserve the ordinary input slot before building its display string.
   * Keep the existing stale-edit cleanup above even when the box is culled. */
  if (!ldki_ui_input_box_prepare(ui, &rect, &id))
  {
    return LDK_UI_INPUT_BOX_NONE;
  }

  if (state_matches)
  {
    input_buffer = s_editor_inspector_input_state.buffer;
  }
  else
  {
    input_buffer = s_editor_inspector_input_buffer;
    if (float_value)
    {
      ldk_ui_format_float(input_buffer,
          LDK_EDITOR_INSPECTOR_INPUT_CAPACITY, *float_value);
    }
    else
    {
      snprintf(input_buffer, LDK_EDITOR_INSPECTOR_INPUT_CAPACITY, "%s", buffer);
    }
  }

  LDKUIInputType input_type = ldki_editor_value_input_type(
      float_value ? LDK_FIELD_FLOAT : field->type);

  result = ldk_ui_widget_input_box_typed(ui, id, input_buffer,
      LDK_EDITOR_INSPECTOR_INPUT_CAPACITY, rect, input_type);

  if ((result & LDK_UI_INPUT_BOX_CHANGED) != 0)
  {
    snprintf(buffer, buffer_size, "%s", input_buffer);
  }

  if ((result & LDK_UI_INPUT_BOX_CANCELED) != 0)
  {
    s_editor_inspector_input_state_clear();
  }
  else if (ui->focused_id == ui->last_id)
  {
    if (!state_matches)
    {
      s_editor_inspector_input_state.entity = entity;
      s_editor_inspector_input_state.component_type = component_type;
      s_editor_inspector_input_state.field_offset = field->offset;
      s_editor_inspector_input_state.value_index = value_index;
      s_editor_inspector_input_state.widget_id = ui->last_id;
      snprintf(s_editor_inspector_input_state.buffer,
          sizeof(s_editor_inspector_input_state.buffer), "%s", input_buffer);
      s_editor_inspector_input_state.valid = true;
    }
  }

  return result;
}

bool ldki_editor_inspector_parse_float(const char *text, float *out_value)
{
  return ldki_editor_value_parse_float(text, out_value, false);
}

static void s_editor_inspector_field_value_format(char *out, size_t out_size,
    const LDKComponentFieldMeta *field, const void *value)
{
  if (field->type == LDK_FIELD_ENUM && field->enum_meta)
  {
    const LDKEnumMeta *meta = field->enum_meta;
    i64 raw = meta->read(value);
    for (u32 i = 0; i < meta->count; ++i)
    {
      if (meta->options[i].value == raw)
      {
        snprintf(out, out_size, "%s", meta->options[i].label);
        return;
      }
    }
    snprintf(out, out_size, "Unknown (%" PRId64 ")", raw);
    return;
  }
  switch (field->type)
  {
  case LDK_FIELD_BOOL:
    snprintf(out, out_size, "%s", *(const bool *)value ? "true" : "false");
    break;
  case LDK_FIELD_I32:
  case LDK_FIELD_ENUM:
    snprintf(out, out_size, "%d", *(const i32 *)value);
    break;
  case LDK_FIELD_U64:
    snprintf(out, out_size, "%" PRIu64, *(const u64 *)value);
    break;
  case LDK_FIELD_U32:
    snprintf(out, out_size, "%u", *(const u32 *)value);
    break;
  case LDK_FIELD_FLOAT:
    ldk_ui_format_float(out, (u32)out_size, *(const float *)value);
    break;
  case LDK_FIELD_STRING:
  {
    const XSmallstr *string = (const XSmallstr *)value;

    if (string->length > X_SMALLSTR_MAX_LENGTH ||
        string->buf[string->length] != 0 ||
        strlen(string->buf) != string->length)
    {
      snprintf(out, out_size, "<invalid string>");
    }
    else
    {
      snprintf(out, out_size, "%s", string->buf);
    }
    break;
  }
  case LDK_FIELD_VEC2:
  {
    const Vec2 *v = (const Vec2 *)value;
    char x[32];
    char y[32];
    ldk_ui_format_float(x, (u32)sizeof(x), v->x);
    ldk_ui_format_float(y, (u32)sizeof(y), v->y);
    snprintf(out, out_size, "%s, %s", x, y);
    break;
  }
  case LDK_FIELD_VEC3:
  {
    const Vec3 *v = (const Vec3 *)value;
    char x[32];
    char y[32];
    char z[32];
    ldk_ui_format_float(x, (u32)sizeof(x), v->x);
    ldk_ui_format_float(y, (u32)sizeof(y), v->y);
    ldk_ui_format_float(z, (u32)sizeof(z), v->z);
    snprintf(out, out_size, "%s, %s, %s", x, y, z);
    break;
  }
  case LDK_FIELD_VEC4:
  {
    const Vec4 *v = (const Vec4 *)value;
    char x[32];
    char y[32];
    char z[32];
    char w[32];
    ldk_ui_format_float(x, (u32)sizeof(x), v->x);
    ldk_ui_format_float(y, (u32)sizeof(y), v->y);
    ldk_ui_format_float(z, (u32)sizeof(z), v->z);
    ldk_ui_format_float(w, (u32)sizeof(w), v->w);
    snprintf(out, out_size, "%s, %s, %s, %s", x, y, z, w);
    break;
  }
  case LDK_FIELD_QUAT:
  {
    const Quat *q = (const Quat *)value;
    char x[32];
    char y[32];
    char z[32];
    char w[32];
    ldk_ui_format_float(x, (u32)sizeof(x), q->x);
    ldk_ui_format_float(y, (u32)sizeof(y), q->y);
    ldk_ui_format_float(z, (u32)sizeof(z), q->z);
    ldk_ui_format_float(w, (u32)sizeof(w), q->w);
    snprintf(out, out_size, "%s, %s, %s, %s", x, y, z, w);
    break;
  }
  case LDK_FIELD_MAT4:
    snprintf(out, out_size, "<mat4>");
    break;
  case LDK_FIELD_ENTITY:
  {
    LDKEntity entity;
    memcpy(&entity, value, sizeof(entity));
    // snprintf(out, out_size, "0x%016" PRIx64, s_editor_entity_id(entity));
    break;
  }
  case LDK_FIELD_ASSET_MESH:
    snprintf(out, out_size, "<asset mesh>");
    break;
  case LDK_FIELD_ASSET_FONT:
    snprintf(out, out_size, "<asset font>");
    break;
  case LDK_FIELD_ASSET_IMAGE:
    snprintf(out, out_size, "<asset image>");
    break;
  case LDK_FIELD_RESOURCE_MESH:
    snprintf(out, out_size, "<resource mesh>");
    break;
  case LDK_FIELD_ASSET_PREFAB:
    snprintf(out, out_size, "<asset prefab>");
    break;
  case LDK_FIELD_ASSET_MATERIAL:
    snprintf(out, out_size, "<asset material>");
    break;
  case LDK_FIELD_ASSET_SKYBOX:
    snprintf(out, out_size, "<asset skybox>");
    break;
  case LDK_FIELD_ASSET_AUDIO:
  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION:
    snprintf(out, out_size, "<asset audio>");
    break;
  default:
    snprintf(out, out_size, "<unsupported>");
    break;
  }
}

static u32 s_editor_inspector_numeric_row_input(LDKUIContext *ui, void *user,
    u32 index, char *buffer, u32 capacity, const float *float_value)
{
  LDKInspectorNumericRowContext *context = user;
  return s_editor_inspector_field_input_box(ui, context->entity,
      context->component_type, context->field, index, buffer, capacity,
      float_value);
}

typedef struct LDKInspectorValueAxis
{
  LDKUIContext *ui;
  LDKInspectorNumericRowContext *context;
  bool readonly;
} LDKInspectorValueAxis;

static u32 s_editor_inspector_axis_number(void *user, LDKFieldType type,
    u32 index, char *buffer, u32 capacity, const float *value)
{
  (void)type;
  LDKInspectorValueAxis *axis = user;
  ldk_ui_begin_disabled(axis->ui, axis->readonly);
  u32 result = s_editor_inspector_numeric_row_input(axis->ui, axis->context,
      index, buffer, capacity, value);
  ldk_ui_end_disabled(axis->ui);
  return axis->readonly ? LDK_UI_INPUT_BOX_NONE : result;
}

bool ldki_editor_inspector_vector_row_input(LDKUIContext *ui, void *user,
    u32 index, float *value, bool readonly)
{
  LDKInspectorValueAxis axis = {ui, user, readonly};
  LDKEditorValueControls controls = {.user = &axis,
      .defer_float_format = true,
      .number = s_editor_inspector_axis_number};
  return ldki_editor_value_float_edit(&controls, index, value);
}

/* Generic reflected edits use the same writer as animation playback.
 * Scene properties (component_type == 0) are edited in a temporary copy. */
static bool s_editor_inspector_property_write(LDKEntity entity,
    u32 component_type, const LDKComponentFieldMeta *field, const void *raw)
{
  if (!field || !raw)
  {
    return false;
  }
  if (s_editor_array_edit.element &&
      s_editor_array_edit.component_type == component_type &&
      s_editor_array_edit.element_meta &&
      field >= s_editor_array_edit.element_meta->fields &&
      field < s_editor_array_edit.element_meta->fields +
          s_editor_array_edit.element_meta->field_count)
  {
    size_t size = ldki_editor_undo_field_size(field);
    if (!size || field->offset > s_editor_array_edit.element_meta->size ||
        size > s_editor_array_edit.element_meta->size - field->offset)
      return false;
    void *destination = (u8 *)s_editor_array_edit.element + field->offset;
    if (memcmp(destination, raw, size) != 0)
      memcpy(destination, raw, size);
    return true;
  }
  if (!component_type)
  {
    return false;
  }
  /* An array limit is an ordinary reflected u32 field. Validate it against
   * all collections that use it, rather than special-casing a component. */
  if (field->type == LDK_FIELD_U32)
  {
    const LDKComponentMeta *meta =
        ldk_property_component_meta(component_type);
    void *component = ldk_ecs_component_get(entity, component_type);
    if (meta && component)
    {
      for (u32 i = 0; i < meta->field_count; ++i)
      {
        const LDKComponentFieldMeta *array_field = &meta->fields[i];
        if (array_field->type != LDK_FIELD_ARRAY ||
            !array_field->array_meta ||
            !array_field->array_meta->limit_field ||
            strcmp(array_field->array_meta->limit_field, field->name) != 0 ||
            array_field->offset > meta->size ||
            sizeof(XArray *) > meta->size - array_field->offset)
          continue;
        XArray *array = *(XArray **)((u8 *)component + array_field->offset);
        if (array && x_array_count(array) > *(const u32 *)raw)
          return false;
      }
    }
  }
  LDKPropertyValue value = {0};
  value.type = field->type;
  switch (field->type)
  {
  case LDK_FIELD_BOOL: value.integer = *(const bool *)raw; break;
  case LDK_FIELD_I32: value.integer = *(const i32 *)raw; break;
  case LDK_FIELD_U32: value.integer = *(const u32 *)raw; break;
  case LDK_FIELD_ENUM:
    if (!field->enum_meta || !field->enum_meta->read) return false;
    value.integer = field->enum_meta->read(raw);
    break;
  case LDK_FIELD_FLOAT: value.vector.x = *(const float *)raw; break;
  case LDK_FIELD_VEC2:
  {
    const Vec2 *v = (const Vec2 *)raw;
    value.vector = vec4_make(v->x, v->y, 0.0f, 0.0f);
    break;
  }
  case LDK_FIELD_VEC3:
  {
    const Vec3 *v = (const Vec3 *)raw;
    value.vector = vec4_make(v->x, v->y, v->z, 0.0f);
    break;
  }
  case LDK_FIELD_VEC4: value.vector = *(const Vec4 *)raw; break;
  case LDK_FIELD_QUAT:
  {
    const Quat *q = (const Quat *)raw;
    value.vector = vec4_make(q->x, q->y, q->z, q->w);
    break;
  }
  case LDK_FIELD_STRING: value.string = *(const XSmallstr *)raw; break;
  default: return false;
  }
  return ldk_property_set(entity, component_type, field->name, &value);
}

bool ldki_editor_inspector_euler_quat_equal(Quat a, Quat b)
{
  return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}

static bool s_editor_inspector_euler_quat_finite(Quat q)
{
  return isfinite(q.x) && isfinite(q.y) && isfinite(q.z) && isfinite(q.w);
}

static Vec3 s_editor_inspector_euler_radians(Quat rotation)
{
  double x = (double)rotation.x;
  double y = (double)rotation.y;
  double z = (double)rotation.z;
  double w = (double)rotation.w;
  double length = sqrt(x * x + y * y + z * z + w * w);
  double sinp;

  if (!isfinite(length) || length <= (double)STDXM_EPS)
  {
    return vec3_make(0.0f, 0.0f, 0.0f);
  }

  x /= length;
  y /= length;
  z /= length;
  w /= length;
  sinp = 2.0 * (w * y - z * x);
  sinp = fmax(-1.0, fmin(1.0, sinp));

  if (1.0 - fabs(sinp) > 1e-10)
  {
    return quat_to_euler_xyz(quat_norm(rotation));
  }

  return vec3_make((float)atan2(copysign(1.0, sinp) *
                                    2.0 * (x * y - w * z),
                                1.0 - 2.0 * (x * x + z * z)),
      (float)copysign((double)STDXM_PI * 0.5, sinp), 0.0f);
}

static Vec3 s_editor_inspector_euler_degrees(Quat rotation)
{
  Vec3 radians = s_editor_inspector_euler_radians(rotation);
  return vec3_make(rad_to_deg(radians.x), rad_to_deg(radians.y),
      rad_to_deg(radians.z));
}

static Quat s_editor_inspector_euler_from_degrees(Vec3 degrees)
{
  float x = deg_to_rad(remainderf(degrees.x, 360.0f));
  float y = deg_to_rad(remainderf(degrees.y, 360.0f));
  float z = deg_to_rad(remainderf(degrees.z, 360.0f));
  Quat qx = quat_axis_angle(vec3_make(1.0f, 0.0f, 0.0f), x);
  Quat qy = quat_axis_angle(vec3_make(0.0f, 1.0f, 0.0f), y);
  Quat qz = quat_axis_angle(vec3_make(0.0f, 0.0f, 1.0f), z);

  return quat_norm(quat_mul(qz, quat_mul(qy, qx)));
}

static float s_editor_inspector_euler_axis_get(Vec3 degrees, u32 axis)
{
  if (axis == 0)
  {
    return degrees.x;
  }
  if (axis == 1)
  {
    return degrees.y;
  }
  return degrees.z;
}

static void s_editor_inspector_euler_axis_set(
    Vec3 *degrees, u32 axis, float value)
{
  if (axis == 0)
  {
    degrees->x = value;
  }
  else if (axis == 1)
  {
    degrees->y = value;
  }
  else
  {
    degrees->z = value;
  }
}

static bool s_editor_inspector_euler_parse_float(
    const char *text, float *out_value)
{
  char *end = NULL;
  float value;

  if (!text || !out_value)
  {
    return false;
  }

  errno = 0;
  value = strtof(text, &end);
  if (end == text || errno == ERANGE || !isfinite(value))
  {
    return false;
  }

  while (isspace((unsigned char)*end))
  {
    end++;
  }

  if (*end != '\0')
  {
    return false;
  }

  *out_value = value;
  return true;
}

static bool s_editor_inspector_euler_state_matches(
    const LDKEditorInspectorEulerState *state, LDKEntity entity,
    u32 component_type, const LDKComponentFieldMeta *field,
    const void *component)
{
  return state->valid && ldki_editor_entity_equal(state->entity, entity) &&
         state->component_type == component_type &&
         state->field_offset == field->offset &&
         state->component == component;
}

static void s_editor_inspector_euler_state_init(
    LDKEditorInspectorEulerState *state, LDKEntity entity,
    u32 component_type, const LDKComponentFieldMeta *field,
    const void *component, Quat rotation)
{
  memset(state, 0, sizeof(*state));
  state->entity = entity;
  state->component_type = component_type;
  state->field_offset = field->offset;
  state->component = component;
  state->rotation = rotation;
  state->degrees = s_editor_inspector_euler_degrees(rotation);
  state->valid = true;
}

static bool s_editor_inspector_euler_rotation_apply(LDKEntity entity,
    u32 component_type, const LDKComponentFieldMeta *field,
    void *field_value, Quat rotation)
{
  if (component_type)
  {
    return s_editor_inspector_property_write(
        entity, component_type, field, &rotation);
  }
  *(Quat *)field_value = rotation;
  return true;
}

static LDKUIId s_editor_inspector_euler_field_draw(LDKUIContext *ui,
    LDKEntity entity, u32 component_type,
    const LDKComponentFieldMeta *field, void *component,
    void *field_value, bool readonly)
{
  static const char *const axis_names[3] = {"X", "Y", "Z"};
  LDKEditorInspectorEulerState local_state;
  LDKEditorInspectorEulerState *state = &local_state;
  Quat source = *(const Quat *)field_value;
  LDKUIId focused_input = 0;

  if (s_editor_inspector_euler_state_matches(
          &s_editor_inspector_euler_state, entity, component_type, field,
          component))
  {
    state = &s_editor_inspector_euler_state;
    if (!ldki_editor_inspector_euler_quat_equal(source, state->rotation))
    {
      /* A gizmo, script, or another editor operation changed the source. */
      s_editor_inspector_euler_state_init(
          state, entity, component_type, field, component, source);
      if (s_editor_inspector_input_state_matches(
              entity, component_type, field,
              s_editor_inspector_input_state.value_index))
      {
        s_editor_inspector_input_state_clear();
      }
    }
  }
  else
  {
    s_editor_inspector_euler_state_init(
        state, entity, component_type, field, component, source);
  }

  if (readonly || (state->editing &&
                      ui->focused_id != state->edit_widget_id))
  {
    state->editing = false;
  }

  for (u32 axis = 0; axis < 3; axis++)
  {
    char buffer[LDK_EDITOR_INSPECTOR_INPUT_CAPACITY];
    float axis_value;
    float parsed;
    u32 result;
    bool focused;

    ldk_ui_push_id_u32(ui, axis);
    ldk_ui_set_next_width(ui, ldk_ui_px(12.0f));
    ldk_ui_label(ui, axis_names[axis]);
    axis_value = s_editor_inspector_euler_axis_get(state->degrees, axis);

    ldk_ui_begin_disabled(ui, readonly);
    result = s_editor_inspector_field_input_box(ui, entity, component_type,
        field, axis, buffer, (u32)sizeof(buffer), &axis_value);
    ldk_ui_end_disabled(ui);

    focused = !readonly && ui->focused_id == ui->last_id &&
        ui->input_box_id == ui->last_id;
    if (focused)
    {
      focused_input = ui->last_id;
    }
    if (!readonly &&
        (focused || (result & LDK_UI_INPUT_BOX_CHANGED) != 0))
    {
      if (state != &s_editor_inspector_euler_state)
      {
        s_editor_inspector_euler_state = *state;
        state = &s_editor_inspector_euler_state;
      }

      if (!state->editing || state->edit_widget_id != ui->last_id)
      {
        state->edit_original_degrees = state->degrees;
        state->edit_original_rotation = state->rotation;
        state->edit_widget_id = ui->last_id;
        state->editing = true;
      }
    }

    if (!readonly && (result & LDK_UI_INPUT_BOX_CHANGED) != 0 &&
        s_editor_inspector_euler_parse_float(buffer, &parsed) &&
        parsed != s_editor_inspector_euler_axis_get(state->degrees, axis))
    {
      Vec3 degrees = state->degrees;
      Quat rotation;

      s_editor_inspector_euler_axis_set(&degrees, axis, parsed);
      rotation = s_editor_inspector_euler_from_degrees(degrees);
      if (s_editor_inspector_euler_quat_finite(rotation) &&
          (ldki_editor_inspector_euler_quat_equal(
               *(const Quat *)field_value, rotation) ||
              s_editor_inspector_euler_rotation_apply(
                  entity, component_type, field, field_value, rotation)))
      {
        state->degrees = degrees;
        state->rotation = *(const Quat *)field_value;
      }
    }

    if ((result & LDK_UI_INPUT_BOX_CANCELED) != 0 && state->editing &&
        state->edit_widget_id == ui->last_id)
    {
      if (ldki_editor_inspector_euler_quat_equal(
              *(const Quat *)field_value, state->rotation) &&
          (ldki_editor_inspector_euler_quat_equal(
               *(const Quat *)field_value, state->edit_original_rotation) ||
              s_editor_inspector_euler_rotation_apply(entity, component_type,
                  field, field_value, state->edit_original_rotation)))
      {
        state->degrees = state->edit_original_degrees;
        state->rotation = *(const Quat *)field_value;
      }
      state->editing = false;
    }
    else if ((result & LDK_UI_INPUT_BOX_COMMITTED) != 0 &&
             state->editing && state->edit_widget_id == ui->last_id)
    {
      state->editing = false;
      s_editor_inspector_input_state_clear();
    }

    ldk_ui_pop_id(ui);
  }
  return focused_input;
}

LDKUIId ldki_editor_inspector_euler_row_content(LDKUIContext *ui, void *user)
{
  LDKInspectorEulerRowContext *context = user;
  return s_editor_inspector_euler_field_draw(ui, context->entity,
      context->component_type, context->field, context->component,
      context->field_value, context->readonly);
}

const char *ldki_editor_inspector_field_display_name(
    const LDKComponentFieldMeta *field)
{
  if (!field)
  {
    return "";
  }

  if (field->display_name && field->display_name[0] != 0)
  {
    return field->display_name;
  }

  return field->name ? field->name : "";
}

/* Use a reflected scalar as the title of a collapsed group or array item.
 * Fall back to the ordinary title for empty, missing, or invalid values. */
static bool s_editor_inspector_headline_format(
    const LDKComponentFieldMeta *field, const void *data, size_t data_size,
    char *out, size_t out_size)
{
  if (!field || !data || !out || !out_size ||
      !(field->flags & LDK_FIELD_FLAG_HEADLINE))
  {
    return false;
  }

  size_t size = 0u;
  switch (field->type)
  {
  case LDK_FIELD_BOOL: size = sizeof(bool); break;
  case LDK_FIELD_I32: size = sizeof(i32); break;
  case LDK_FIELD_U32: size = sizeof(u32); break;
  case LDK_FIELD_U64: size = sizeof(u64); break;
  case LDK_FIELD_FLOAT: size = sizeof(float); break;
  case LDK_FIELD_VEC2: size = sizeof(Vec2); break;
  case LDK_FIELD_VEC3: size = sizeof(Vec3); break;
  case LDK_FIELD_VEC4: size = sizeof(Vec4); break;
  case LDK_FIELD_QUAT: size = sizeof(Quat); break;
  case LDK_FIELD_STRING: size = sizeof(XSmallstr); break;
  case LDK_FIELD_ENUM:
    size = field->enum_meta ? field->enum_meta->size : 0u;
    break;
  default: break;
  }
  if (!size || field->offset > data_size || size > data_size - field->offset)
  {
    return false;
  }

  out[0] = 0;
  s_editor_inspector_field_value_format(
      out, out_size, field, (const u8 *)data + field->offset);
  return out[0] != 0 && strcmp(out, "<invalid string>") != 0;
}

static LDKEditorUIUndoProperty s_editor_inspector_undo_property(
    LDKEntity entity, u32 component_type, const LDKComponentMeta *meta,
    const LDKComponentFieldMeta *field, const void *value)
{
  LDKEditorUIUndoProperty property = {0};
  size_t size = ldki_editor_undo_field_size(field);
  /* A zero component type identifies a scene system. Scene properties use
   * the null entity handle and are not currently tracked by undo. */
  if (component_type == 0 && x_handle_is_null(entity))
  {
    return property;
  }
  if (!size || !value || !meta || size > meta->size ||
      field->offset > meta->size - size)
  {
    return property;
  }
  property.key.owner = ((u64)entity.version << 32) | entity.index;
  if (s_editor_array_edit.element &&
      s_editor_array_edit.element_meta == meta &&
      s_editor_array_edit.array_field_index < 112u &&
      s_editor_array_edit.element_index < 65536u &&
      field >= meta->fields && field < meta->fields + meta->field_count &&
      (u32)(field - meta->fields) < 256u)
  {
    property.key.property = ((u64)component_type << 32) |
        LDK_EDITOR_ARRAY_FIELD_BASE |
        (s_editor_array_edit.array_field_index << 24) |
        (s_editor_array_edit.element_index << 8) |
        (u32)(field - meta->fields);
  }
  else
  {
    property.key.property = ((u64)component_type << 32) | field->offset;
  }
  property.type = field->type;
  property.value = value;
  property.size = size;
  return property;
}

/* Property-row geometry and undo stay in the Inspector adapter. */
typedef struct LDKInspectorValueRow
{
  LDKEditorContext *editor;
  const char *label;
  LDKInspectorNumericRowContext numeric;
  bool readonly;
  const LDKEditorUIUndoProperty *undo;
} LDKInspectorValueRow;

static u32 s_editor_inspector_value_number(void *user, LDKFieldType type,
    u32 index, char *buffer, u32 capacity, const float *value)
{
  (void)index;
  LDKInspectorValueRow *row = user;
  u32 result;
  if (type == LDK_FIELD_FLOAT)
    result = ldk_editor_ui_row_float(row->editor, row->label,
        s_editor_inspector_row_group_depth, buffer, capacity, value,
        row->readonly, s_editor_inspector_numeric_row_input, &row->numeric, row->undo);
  else if (type == LDK_FIELD_I32)
    result = ldk_editor_ui_row_int(row->editor, row->label,
        s_editor_inspector_row_group_depth, buffer, capacity,
        row->readonly, s_editor_inspector_numeric_row_input, &row->numeric, row->undo);
  else
    result = ldk_editor_ui_row_uint(row->editor, row->label,
        s_editor_inspector_row_group_depth, buffer, capacity,
        row->readonly, s_editor_inspector_numeric_row_input, &row->numeric, row->undo);
  return row->readonly ? LDK_UI_INPUT_BOX_NONE : result;
}

static bool s_editor_inspector_value_vector(void *user, float **values, u32 count)
{
  LDKInspectorValueRow *row = user;
  if (count == 2u)
    return ldk_editor_ui_row_vec2(row->editor, row->label,
        s_editor_inspector_row_group_depth, values, row->readonly,
        ldki_editor_inspector_vector_row_input, &row->numeric, row->undo);
  if (count == 3u)
    return ldk_editor_ui_row_vec3(row->editor, row->label,
        s_editor_inspector_row_group_depth, values, row->readonly,
        ldki_editor_inspector_vector_row_input, &row->numeric, row->undo);
  return ldk_editor_ui_row_vec4(row->editor, row->label,
      s_editor_inspector_row_group_depth, values, row->readonly,
      ldki_editor_inspector_vector_row_input, &row->numeric, row->undo);
}

static bool s_editor_inspector_value_toggle(void *user, bool value)
{
  LDKInspectorValueRow *row = user;
  bool next = ldk_editor_ui_row_bool(row->editor, row->label,
      s_editor_inspector_row_group_depth, value, row->readonly, row->undo);
  return row->readonly ? value : next;
}

static u32 s_editor_inspector_value_text(void *user, char *buffer, u32 capacity)
{
  LDKInspectorValueRow *row = user;
  u32 result = ldk_editor_ui_row_text(row->editor, row->label,
      s_editor_inspector_row_group_depth, buffer, capacity, row->readonly, row->undo);
  return row->readonly ? LDK_UI_INPUT_BOX_NONE : result;
}

static bool s_editor_collider_field_visible(const LDKCollider *collider,
    const LDKComponentFieldMeta *field)
{
  if (field->offset == offsetof(LDKCollider, half_extents))
  {
    return collider->shape == LDK_COLLIDER_SHAPE_AABB ||
        collider->shape == LDK_COLLIDER_SHAPE_OBB;
  }
  if (field->offset == offsetof(LDKCollider, radius))
  {
    return collider->shape == LDK_COLLIDER_SHAPE_SPHERE ||
        collider->shape == LDK_COLLIDER_SHAPE_CAPSULE;
  }
  if (field->offset == offsetof(LDKCollider, height))
  {
    return collider->shape == LDK_COLLIDER_SHAPE_CAPSULE;
  }
  if (field->offset == offsetof(LDKCollider, mesh_asset) ||
      field->offset == offsetof(LDKCollider, mesh_index))
  {
    return collider->shape == LDK_COLLIDER_SHAPE_MESH_FILE;
  }
  return true;
}

/* Keep authored values when switching representation; only hide controls
 * that cannot affect the currently selected representation. */
static bool s_editor_creature_limb_field_visible(u32 component_type,
    const LDKComponentMeta *meta,const LDKComponentFieldMeta *field,
    const void *component)
{
  LDKCreatureLimbGeometry mode;
  float base_radius,tip_radius;
  LDKMeshTubeCap start_cap,end_cap;
  if(component_type==LDK_COMPONENT_TYPE_CREATURE&&
      strcmp(meta->name,"LDKCreatureLimbDefinition")==0)
  {
    const LDKCreatureLimbDefinition *limb=component;
    mode=limb->geometry_mode;base_radius=limb->base_radius;
    tip_radius=limb->tip_radius;start_cap=limb->start_cap;end_cap=limb->end_cap;
  }
  else if(component_type==LDK_COMPONENT_TYPE_CREATURE_LIMB&&
      strcmp(meta->name,"LDKCreatureLimbComponent")==0)
  {
    const LDKCreatureLimbComponent *limb=component;
    mode=limb->geometry_mode;base_radius=limb->base_radius;
    tip_radius=limb->tip_radius;start_cap=limb->start_cap;end_cap=limb->end_cap;
  }
  else return true;
  const char *name=field->name;
  if(mode==LDK_CREATURE_LIMB_SMOOTH||mode==LDK_CREATURE_LIMB_STRAIGHT)
  {
    if(strcmp(name,"first_tip_width")==0||strcmp(name,"second_base_width")==0)
      return false;
    if(strcmp(name,"first_base_width")==0&&base_radius>0.f)return false;
    if(strcmp(name,"second_tip_width")==0&&tip_radius>0.f)return false;
    if(strcmp(name,"start_cap_depth")==0)
      return start_cap==LDK_MESH_TUBE_CAP_ROUNDED||start_cap==LDK_MESH_TUBE_CAP_POINTED;
    if(strcmp(name,"end_cap_depth")==0)
      return end_cap==LDK_MESH_TUBE_CAP_ROUNDED||end_cap==LDK_MESH_TUBE_CAP_POINTED;
  }
  else if(strcmp(name,"base_radius")==0||strcmp(name,"tip_radius")==0||
      strcmp(name,"radial_segments")==0||strcmp(name,"longitudinal_segments")==0||
      strcmp(name,"start_cap")==0||strcmp(name,"end_cap")==0||
      strcmp(name,"start_cap_depth")==0||strcmp(name,"end_cap_depth")==0)
    return false;
  return true;
}

static bool s_editor_dof_auto_field(u32 component_type,
    const LDKComponentFieldMeta* field, const void* component)
{
  if (component_type != LDK_COMPONENT_TYPE_POST_PROCESSING ||
      field->type != LDK_FIELD_FLOAT)
    return false;
  const LDKPostProcessing* p = component;
  return p->blur_enabled && p->blur_mode == LDK_BLUR_MODE_DOF &&
      p->dof_auto_focus && !x_handle_is_null(p->dof_focus_target) &&
      (field->offset == offsetof(LDKPostProcessing, dof_focus_distance) ||
       field->offset == offsetof(LDKPostProcessing, dof_focus_range) ||
       field->offset == offsetof(LDKPostProcessing, dof_near_transition) ||
       field->offset == offsetof(LDKPostProcessing, dof_far_transition));
}

static void s_editor_dof_effective_draw(LDKEditorContext* editor,
    LDKEntity entity, const LDKComponentFieldMeta* field,
    const char* label)
{
  LDKDOFFocusParams focus = {0};
  LDKRendererPostProcessing effective;
  LDKRendererViewId view_id = ((u64)entity.version << 32u) | ((u64)entity.index + 1u);
  if (ldk_renderer_view_post_processing_get(editor->renderer, view_id, &effective) &&
      effective.enabled && effective.blur_enabled &&
      effective.blur_mode == LDK_BLUR_MODE_DOF && effective.dof_auto_focus_requested)
  {
    focus.distance = effective.dof_focus_distance;
    focus.range = effective.dof_focus_range;
    focus.near_transition = effective.dof_near_transition;
    focus.far_transition = effective.dof_far_transition;
    focus.target_resolved = effective.dof_target_resolved;
    focus.collider_bounds = effective.dof_collider_bounds;
  }
  else
  {
    // No effective values exist until this camera submits a view.
    // Avoid recalculating transforms/bounds from the Inspector.
    ldk_editor_ui_row_label(editor, label, s_editor_inspector_row_group_depth,
        "Awaiting camera view");
    return;
  }
  float value = focus.distance;
  if (field->offset == offsetof(LDKPostProcessing, dof_focus_range))
    value = focus.range;
  else if (field->offset == offsetof(LDKPostProcessing, dof_near_transition))
    value = focus.near_transition;
  else if (field->offset == offsetof(LDKPostProcessing, dof_far_transition))
    value = focus.far_transition;
  char text[96];
  snprintf(text, sizeof(text), "%.2f (%s)", value,
      !focus.target_resolved ? "manual fallback" :
      focus.collider_bounds ? "auto" : "auto, approx.");
  // A label cannot acquire focus, create an undo transaction, or write a property.
  ldk_editor_ui_row_label(editor, label, s_editor_inspector_row_group_depth, text);
}

static void s_editor_inspector_field_draw_impl(
    LDKEditorContext *editor, LDKEntity entity,
    u32 component_type, const LDKComponentMeta *meta,
    const LDKComponentFieldMeta *field, void *component, bool readonly)
{
  LDKUIContext *ui = &editor->ui;
  char value_text[128];
  const char *display_name;
  u8 *field_value;
  LDKEditorUIUndoProperty undo_property;
  const LDKEditorUIUndoProperty *undo_meta = NULL;

  display_name = ldki_editor_inspector_field_display_name(field);
  if (component_type == LDK_COMPONENT_TYPE_TRANSFORM)
  {
    if (field->offset == offsetof(LDKTransform, local_position))
      display_name = "Position";
    else if (field->offset == offsetof(LDKTransform, local_scale))
      display_name = "Scale";
    else if (field->offset == offsetof(LDKTransform, local_rotation))
      display_name = "Rotation";
  }

  if (s_editor_dof_auto_field(component_type, field, component))
  {
    s_editor_dof_effective_draw(editor, entity, field, display_name);
    return;
  }

  field_value = (u8 *)component + field->offset;
  if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
  {
    undo_property = s_editor_inspector_undo_property(
        entity, component_type, meta, field, field_value);
    if (undo_property.size) undo_meta = &undo_property;
  }

  bool collision_mask =
      (component_type == LDK_COMPONENT_TYPE_SPRING_ARM &&
          field->offset == offsetof(LDKSpringArmComponent, collision_layer_mask)) ||
      (component_type == LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT &&
          field->offset == offsetof(LDKCharacterMovement, collision_layer_mask));
  bool camera_mask = component_type == LDK_COMPONENT_TYPE_CAMERA &&
      field->offset == offsetof(LDKCamera, layer_mask);
  if (field->type == LDK_FIELD_U32 && (camera_mask || collision_mask))
  {
    u32 next = *(u32 *)field_value;
    ldk_ui_begin_disabled(ui, readonly);
    bool changed = ldki_editor_inspector_layer_mask_draw(editor, entity,
        component_type, display_name, next, &next);
    ldk_ui_end_disabled(ui);
    if (changed && !readonly)
    {
      bool undo_started = false;
      if (undo_meta)
      {
        if (ldk_editor_undo_has_active_change(&editor->undo) &&
            !ldk_editor_undo_end_change_resolved(&editor->undo))
          ldk_editor_undo_clear(&editor->undo);
        editor->undo_widget_id = 0;
        editor->undo_end_requested = false;
        undo_started = ldk_editor_undo_begin_change(&editor->undo,
            undo_meta->key, undo_meta->type, field_value, undo_meta->size);
      }
      if (s_editor_inspector_property_write(entity, component_type, field, &next)
          && editor->editor_state == LDK_EDITOR_STATE_STOPED)
        ldki_editor_scene_dirty_set(editor, true);
      if (undo_started && !ldk_editor_undo_end_change_resolved(&editor->undo))
        ldk_editor_undo_clear(&editor->undo);
    }
    return;
  }

  /* Keep the serialized water shininess, but edit perceptual roughness. */
  if (component_type == 0 && meta->name &&
      strcmp(meta->name, "LDKWaterSystem") == 0 &&
      field->type == LDK_FIELD_FLOAT && strcmp(field->name, "shininess") == 0)
  {
    float shininess = *(float *)field_value;
    float roughness = sqrtf(2.0f / (fmaxf(shininess == 0.0f ? 64.0f :
        shininess, 1.0f) + 2.0f));
    float minimum = 0.045f;
    float maximum = sqrtf(2.0f / 3.0f);
    roughness = fminf(fmaxf(roughness, minimum), maximum);
    float next = ldk_editor_ui_row_slider_float(editor, "Roughness",
        s_editor_inspector_row_group_depth, roughness, minimum, maximum,
        readonly, undo_meta);
    if (!readonly && next != roughness)
    {
      *(float *)field_value = fmaxf(2.0f / (next * next) - 2.0f, 1.0f);
    }
    ldk_ui_end_horizontal(ui);
    return;
  }

  if ((component_type == LDK_COMPONENT_TYPE_MESH_SOURCE ||
        component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE) &&
      field->type == LDK_FIELD_U32 &&
      field->offset == offsetof(LDKMeshSource, mesh_index))
  {
    return;
  }

  if (field->type == LDK_FIELD_ENTITY)
  {
    LDKEntity next = *(LDKEntity *)field_value;
    ldki_editor_inspector_row_begin(editor, display_name);
    if (ldki_editor_entity_reference_field(editor, &next, readonly, true))
    {
      bool changed = true;
      if (component_type)
      {
        LDKPropertyValue value = {.type = LDK_FIELD_ENTITY, .handle = next};
        changed = ldk_property_set(entity, component_type, field->name, &value);
      }
      else memcpy(field_value, &next, sizeof(next));
      if (changed && editor->editor_state == LDK_EDITOR_STATE_STOPED)
        ldki_editor_scene_dirty_set(editor, true);
    }
    ldk_ui_end_horizontal(ui);
    return;
  }

  if (field->type == LDK_FIELD_ASSET_TEXTURE_ATLAS)
  {
    (void)ldki_editor_inspector_texture_atlas_asset_field(editor, display_name,
        (LDKAssetTextureAtlas *)field_value, readonly);
    return;
  }
  if (field->widget == LDK_FIELD_WIDGET_ATLAS_REGION &&
      field->type == LDK_FIELD_U64 &&
      field->offset <= meta->size &&
      sizeof(u64) <= meta->size - field->offset)
  {
    ldki_editor_inspector_atlas_region_field_draw(editor, entity, component_type,
        meta, field, component, readonly);
    return;
  }

  if (component_type == LDK_COMPONENT_TYPE_COLLIDER &&
      field->offset == offsetof(LDKCollider, mesh_index))
  {
    LDKCollider *collider = (LDKCollider *)component;
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    u32 count = assets && !x_handle_is_null(collider->mesh_asset.h)
        ? ldk_asset_manager_mesh_count(assets, collider->mesh_asset) : 0u;
    if (count)
    {
      const char **names = x_arena_alloc(ui->frame_arena,
          ((size_t)count + 1u) * sizeof(*names));
      if (names)
      {
        for (u32 i = 0; i < count; ++i)
        {
          const char *name =
              ldk_asset_manager_mesh_name(assets, collider->mesh_asset, i);
          names[i] = name && name[0] ? name : "<unnamed>";
        }
        names[count] = "<invalid mesh index>";
        u32 selected = collider->mesh_index < count
            ? collider->mesh_index : count;
        u32 next = ldk_editor_ui_row_enum(editor, "Mesh",
            s_editor_inspector_row_group_depth, names,
            count + (selected == count ? 1u : 0u), selected,
            readonly, undo_meta);
        if (!readonly && next < count && next != selected &&
            s_editor_inspector_property_write(entity, component_type,
                field, &next) &&
            editor->editor_state == LDK_EDITOR_STATE_STOPED)
        {
          ldki_editor_scene_dirty_set(editor, true);
        }
      }
    }
    return;
  }

  if (field->type == LDK_FIELD_ASSET_MESH)
  {
    LDKAssetMesh value = *(LDKAssetMesh *)field_value;
    bool collider_asset = component_type == LDK_COMPONENT_TYPE_COLLIDER &&
        field->offset == offsetof(LDKCollider, mesh_asset);
    bool changed = ldki_editor_inspector_mesh_asset_field(
        editor, display_name, &value, readonly, collider_asset);

    if ((component_type == LDK_COMPONENT_TYPE_MESH_SOURCE ||
        component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE) &&
        field->offset == offsetof(LDKMeshSource, source_asset))
    {
      LDKMeshSource *mesh = (LDKMeshSource *)component;
      LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);

      if (changed &&
          (!assets || !ldk_mesh_source_set_data(mesh, value) ||
              !ldk_mesh_source_materials_sync(mesh, assets)))
      {
        ldki_editor_log_error(editor, "Failed to assign mesh asset.");
      }

      ldki_editor_inspector_mesh_selector(editor, mesh, readonly);
    }
    else if (changed && collider_asset)
    {
      LDKCollider *collider = (LDKCollider *)component;
      collider->mesh_asset = value;
      collider->mesh_index = 0u;
      if (editor->editor_state == LDK_EDITOR_STATE_STOPED)
        ldki_editor_scene_dirty_set(editor, true);
    }
    else if (changed)
    {
      *(LDKAssetMesh *)field_value = value;
    }

    return;
  }

  if (field->type == LDK_FIELD_ASSET_FONT)
  {
    LDKAssetFont *value = (LDKAssetFont *)field_value;
    (void)ldki_editor_inspector_font_asset_field(
        editor, display_name, value, readonly);
    return;
  }

  if (field->type == LDK_FIELD_ASSET_IMAGE)
  {
    LDKAssetImage *value = (LDKAssetImage *)field_value;
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    (void)ldki_editor_image_asset_field_ex(editor, display_name,
        "Choose image", value, readonly, true, NULL, NULL,
        s_editor_inspector_row_group_depth, assets);
    return;
  }

  if (field->type == LDK_FIELD_ASSET_PREFAB)
  {
    (void)ldki_editor_inspector_prefab_asset_field(editor, display_name,
        (LDKAssetPrefab *)field_value, readonly);
    return;
  }

  if (field->type == LDK_FIELD_ASSET_AUDIO)
  {
    LDKAssetAudio *value = (LDKAssetAudio *)field_value;
    (void)ldki_editor_inspector_audio_asset_field(
        editor, display_name, value, readonly);
    return;
  }

  if (field->type == LDK_FIELD_ASSET_KEYFRAME_ANIMATION)
  {
    LDKAssetKeyframeAnimation *value = (LDKAssetKeyframeAnimation *)field_value;
    (void)ldki_editor_inspector_keyframe_animation_asset_field(
        editor, display_name, value, readonly);
    return;
  }

  if (field->type == LDK_FIELD_ASSET_MATERIAL)
  {
    LDKAssetMaterial *value = (LDKAssetMaterial *)field_value;
    LDKMaterialIOContext context = {0};

    (void)ldki_editor_inspector_material_asset_field(
        editor, display_name, value, readonly, true);

    context.assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    (void)ldki_editor_inspector_material_asset_editor(
        editor, value, readonly, &context);

    return;
  }

  if (field->type == LDK_FIELD_ASSET_SKYBOX)
  {
    LDKAssetSkybox *value = (LDKAssetSkybox *)field_value;

    (void)ldki_editor_inspector_skybox_asset_field(
        editor, display_name, value, readonly, true);

    return;
  }

  /* Preserve the Inspector's current read-only presentation of raw u64
   * fields (atlas-region fields are handled above). */
  bool specialized_row = field->type == LDK_FIELD_ENUM ||
      (field->type != LDK_FIELD_U64 && ldki_editor_value_supported(field->type));
  if (!specialized_row)
  {
    ldki_editor_inspector_row_begin(editor, display_name);
  }

  if (field->type == LDK_FIELD_ENUM && field->enum_meta)
  {
    const LDKEnumMeta *meta = field->enum_meta;
    const char **labels = (const char **)x_arena_alloc(
        ui->frame_arena, (size_t)(meta->count + 1u) * sizeof(*labels));
    if (labels)
    {
      char unknown[64];
      i64 raw = meta->read(field_value);
      u32 selected = meta->count;
      for (u32 i = 0; i < meta->count; ++i)
      {
        labels[i] = meta->options[i].label;
        if (selected == meta->count && meta->options[i].value == raw)
        {
          selected = i;
        }
      }
      snprintf(unknown, sizeof(unknown), "Unknown (%" PRId64 ")", raw);
      labels[meta->count] = unknown;
      u32 count = meta->count + (selected == meta->count ? 1u : 0u);
      u32 next = ldk_editor_ui_row_enum(editor, display_name,
          s_editor_inspector_row_group_depth, labels, count, selected,
          readonly, undo_meta);
      if (!readonly && next != selected && next < meta->count)
      {
        const bool array_element =
            s_editor_array_edit.element == component &&
            s_editor_array_edit.component_type == component_type;
        if (component_type && !array_element)
        {
          LDKPropertyValue chosen = {0};
          chosen.type = LDK_FIELD_ENUM;
          chosen.integer = meta->options[next].value;
          (void)ldk_property_set(entity, component_type, field->name, &chosen);
        }
        else
        {
          /* A reflected array element is not a top-level ECS property.
           * Write its native enum value; array undo/on_change own the commit,
           * just as for other editable element fields. */
          meta->write(field_value, meta->options[next].value);
        }
      }
    }
    else
    {
      ldki_editor_inspector_row_begin(editor, display_name);
      ldk_ui_label(ui, "Enum options unavailable");
      ldk_ui_end_horizontal(ui);
    }
    return;
  }

  if (field->type == LDK_FIELD_U32 && field->widget == LDK_FIELD_WIDGET_COLOR)
  {
    rgba32 color = *(rgba32 *)field_value;
    if (ldk_editor_ui_row_color(editor, display_name,
            s_editor_inspector_row_group_depth, &color, readonly, undo_meta))
    {
      if (component_type)
        (void)s_editor_inspector_property_write(entity, component_type, field, &color);
      else
        *(rgba32 *)field_value = color;
    }
    return;
  }
  if (field->type == LDK_FIELD_FLOAT && field->widget == LDK_FIELD_WIDGET_SLIDER &&
      field->min_value < field->max_value)
  {
    float previous = *(float *)field_value;
    float value = ldk_editor_ui_row_slider_float(editor, display_name,
        s_editor_inspector_row_group_depth, previous,
        field->min_value, field->max_value, readonly, undo_meta);
    if (!readonly && value != previous)
    {
      if (component_type)
        (void)s_editor_inspector_property_write(entity, component_type, field, &value);
      else
        *(float *)field_value = value;
    }
  }
  else if (field->type == LDK_FIELD_QUAT && field->widget == LDK_FIELD_WIDGET_EULER)
  {
    LDKInspectorEulerRowContext context = {
        entity, component_type, field, component, field_value, readonly};
    ldk_editor_ui_row_euler(editor, display_name,
        s_editor_inspector_row_group_depth,
        ldki_editor_inspector_euler_row_content, &context, undo_meta);
  }
  else if (specialized_row)
  {
    LDKInspectorValueRow row = {editor, display_name,
        {entity, component_type, field}, readonly, undo_meta};
    LDKEditorValueControls controls = {.user = &row,
        .defer_float_format = true,
        .number = s_editor_inspector_value_number,
        .vector = s_editor_inspector_value_vector,
        .toggle = s_editor_inspector_value_toggle,
        .text = s_editor_inspector_value_text};
    /* Edit a native temporary. Property writers and array undo own commits. */
    union
    {
      bool boolean;
      i32 int32;
      u32 uint32;
      float scalar;
      Vec2 vec2;
      Vec3 vec3;
      Vec4 vec4;
      Quat quat;
      XSmallstr string;
    } value;
    LDKTypeRef type = field->type == LDK_FIELD_ENUM ? LDK_FIELD_I32 : field->type;
    size_t size = type == LDK_FIELD_STRING ? sizeof(value.string) :
        ldki_editor_value_size(type);
    if (size && size <= sizeof(value) && size <= meta->size - field->offset)
    {
      memcpy(&value, field_value, size);
      if (type == LDK_FIELD_STRING && (value.string.length > X_SMALLSTR_MAX_LENGTH ||
          value.string.buf[value.string.length] != 0 ||
          strlen(value.string.buf) != value.string.length))
      {
        ldki_editor_inspector_row_begin(editor, display_name);
        ldk_ui_label(ui, "<invalid string>");
      }
      else if (ldki_editor_value_edit(&controls, type,
          type == LDK_FIELD_STRING ? (void *)value.string.buf : (void *)&value,
          sizeof(value.string.buf)) && !readonly)
      {
        if (type == LDK_FIELD_STRING)
        {
          value.string.buf[X_SMALLSTR_MAX_LENGTH] = 0;
          value.string.length = strlen(value.string.buf);
        }
        if (component_type)
          (void)s_editor_inspector_property_write(entity, component_type, field, &value);
        else
          memcpy(field_value, &value, size);
      }
    }
    else
    {
      ldki_editor_inspector_row_begin(editor, display_name);
      ldk_ui_label(ui, "<invalid field>");
    }
  }
  else
  {
    s_editor_inspector_field_value_format(value_text, sizeof(value_text), field, field_value);
    ldk_ui_label(ui, value_text);
  }

  if (field->type != LDK_FIELD_QUAT ||
      field->widget != LDK_FIELD_WIDGET_EULER)
  {
    ldk_ui_end_horizontal(ui);
  }
}

/* Only fixed-shape, side-effect-free property rows are virtualized here.
 * Asset slots are virtualized separately at their own row boundary, so
 * adjacent mesh selectors and material editors still run normally. */
static bool s_editor_inspector_field_can_virtualize(
    LDKEntity entity, u32 component_type, const LDKComponentMeta *meta,
    const LDKComponentFieldMeta *field, const void *component)
{
  if (field->widget == LDK_FIELD_WIDGET_COLOR ||
      field->widget == LDK_FIELD_WIDGET_ATLAS_REGION)
    return false;

  if (field->type == LDK_FIELD_U32 &&
      (component_type == LDK_COMPONENT_TYPE_CAMERA ||
       component_type == LDK_COMPONENT_TYPE_SPRING_ARM ||
       component_type == LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT ||
       component_type == LDK_COMPONENT_TYPE_COLLIDER ||
       component_type == LDK_COMPONENT_TYPE_MESH_SOURCE ||
       component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE))
    return false;

  /* The water shininess row uses a special slider regardless of metadata. */
  if (component_type == 0 && meta->name &&
      strcmp(meta->name, "LDKWaterSystem") == 0 &&
      strcmp(field->name, "shininess") == 0)
    return false;

  if (field->type == LDK_FIELD_ENUM)
  {
    const LDKEnumMeta *e = field->enum_meta;
    return e && e->read && e->write &&
        (e->count == 0 || e->options) && e->size != 0 &&
        e->size <= meta->size - field->offset;
  }

  /* Keep clamping/repair behavior for bad or externally changed values. */
  if (field->type == LDK_FIELD_FLOAT &&
      field->widget == LDK_FIELD_WIDGET_SLIDER &&
      field->min_value < field->max_value)
  {
    if (sizeof(float) > meta->size - field->offset)
      return false;
    float value;
    memcpy(&value, (const u8 *)component + field->offset, sizeof(value));
    if (!isfinite(value) || !isfinite(field->min_value) ||
        !isfinite(field->max_value) ||
        value < field->min_value || value > field->max_value)
      return false;
  }

  /* Preserve the one persistent Euler edit/source state even when its
   * input is no longer focused. Other Euler rows use only local state. */
  if (field->type == LDK_FIELD_QUAT &&
      field->widget == LDK_FIELD_WIDGET_EULER &&
      s_editor_inspector_euler_state_matches(&s_editor_inspector_euler_state,
          entity, component_type, field, component))
    return false;

  switch (field->type)
  {
    case LDK_FIELD_BOOL:
    case LDK_FIELD_I32:
    case LDK_FIELD_U32:
    case LDK_FIELD_FLOAT:
    case LDK_FIELD_VEC2:
    case LDK_FIELD_VEC3:
    case LDK_FIELD_VEC4:
    case LDK_FIELD_QUAT:
      break;
    default:
      return false;
  }
  size_t size = ldki_editor_value_size(field->type);
  return size != 0 && field->offset < meta->size &&
      size <= meta->size - field->offset;
}

void ldki_editor_inspector_field_draw(
    LDKEditorContext *editor, LDKEntity entity,
    u32 component_type, const LDKComponentMeta *meta,
    const LDKComponentFieldMeta *field, void *component)
{
  LDKUIContext *ui;
  bool readonly;

  if (!editor || !meta || !field || !component || field->offset >= meta->size)
  {
    return;
  }

  if (component_type == LDK_COMPONENT_TYPE_COLLIDER &&
      !s_editor_collider_field_visible((const LDKCollider *)component, field))
  {
    return;
  }

  if (!s_editor_creature_limb_field_visible(component_type,meta,field,component))
    return;

  ui = &editor->ui;
  if (component_type == LDK_COMPONENT_TYPE_KEYFRAME_ANIMATION_SOURCE &&
      strcmp(field->name, "current_animation") == 0)
  {
    ldki_editor_inspector_keyframe_current_draw(editor, entity,
        (const LDKKeyFrameAnimationSource *)component,
        (field->flags & LDK_FIELD_FLAG_READONLY) != 0);
    return;
  }
  readonly = (field->flags & LDK_FIELD_FLAG_READONLY) != 0 ||
      s_editor_dof_auto_field(component_type, field, component);
  if (component_type == LDK_COMPONENT_TYPE_CREATURE &&
      strcmp(meta->name,"LDKCreatureComponent")==0 &&
      ldk_ecs_component_is_enabled(entity,LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT) &&
      (strcmp(field->name,"base_action")==0||strcmp(field->name,"movement_speed")==0))
    readonly = true;

  ldk_ui_push_id_cstr(ui, field->name);

  LDKUIVirtualRowToken token = {0};
  bool undo_active = ldk_editor_undo_has_active_change(&editor->undo);
  if (s_editor_inspector_field_can_virtualize(entity, component_type,
          meta, field, component) &&
      (!undo_active || editor->undo_widget_id != 0))
  {
    /* Row ID already encodes the field's scope and its parent position.
     * Revision encodes the shape and the label-column geometry. */
    u32 width_bits;
    memcpy(&width_bits, &editor->inspector_label_width, sizeof(width_bits));
    u64 revision = ((u64)width_bits << 32) |
        ((u64)(s_editor_inspector_row_group_depth & 0xFFFFu) << 16) |
        ((u64)(field->type & 0xFFu) << 8) |
        ((u64)(field->widget & 0x7Fu) << 1) | (readonly ? 1u : 0u);
    if (field->type == LDK_FIELD_ENUM)
    {
      /* Combo minimum size depends on the selected label, unlike an
       * input box. Invalidate if the value changes externally. The raw
       * value also covers the formatted unknown-enum fallback. */
      const LDKEnumMeta *e = field->enum_meta;
      i64 raw = e->read((const u8 *)component + field->offset);
      revision ^= (u64)raw + UINT64_C(0x9e3779b97f4a7c15) +
          (revision << 6) + (revision >> 2);
      for (u32 i = 0; i < e->count; ++i)
      {
        if (e->options[i].value == raw)
        {
          const unsigned char *p = (const unsigned char *)e->options[i].label;
          if (p) for (; *p; ++p)
            revision = (revision ^ *p) * UINT64_C(1099511628211);
          break;
        }
      }
      LDKUIIcon icon = ui->theme.icons[LDK_UI_THEME_ICON_TREE_NODE_EXPANDED];
      u32 icon_w, icon_h;
      memcpy(&icon_w, &icon.size.w, sizeof(icon_w));
      memcpy(&icon_h, &icon.size.h, sizeof(icon_h));
      revision ^= ((u64)icon_w << 32) | icon_h;
      revision ^= (u64)(uintptr_t)icon.texture;
    }

    if (!ldk_ui_virtual_row_begin(ui, LDK_EDITOR_UI_PROPERTY_ROW_HEIGHT,
            revision, undo_active ? editor->undo_widget_id : 0, &token))
    {
      ldk_ui_pop_id(ui);
      return;
    }
  }

  s_editor_inspector_field_draw_impl(editor, entity, component_type,
      meta, field, component, readonly);
  ldk_ui_virtual_row_end(ui, &token);
  ldk_ui_pop_id(ui);
}

static bool s_editor_inspector_group_pointer_index(
    const LDKComponentMeta *meta, const LDKComponentGroupMeta *group,
    u32 *out_index)
{
  ptrdiff_t index;

  if (!meta || !meta->groups || meta->group_count == 0u || !group ||
      !out_index)
  {
    return false;
  }

  if (group < meta->groups || group >= meta->groups + meta->group_count)
  {
    return false;
  }

  index = group - meta->groups;
  if (index < 0 || (u32)index >= meta->group_count)
  {
    return false;
  }

  *out_index = (u32)index;
  return true;
}

static u32 s_editor_inspector_group_path_build(
    const LDKComponentMeta *meta, const LDKComponentGroupMeta *group,
    u32 *path, u32 capacity)
{
  u32 count = 0u;

  while (group)
  {
    u32 index;
    if (count >= capacity ||
        !s_editor_inspector_group_pointer_index(meta, group, &index))
    {
      return 0u;
    }

    path[count++] = index;
    group = group->parent;
  }

  for (u32 i = 0; i < count / 2u; ++i)
  {
    u32 opposite = count - 1u - i;
    u32 tmp = path[i];
    path[i] = path[opposite];
    path[opposite] = tmp;
  }

  return count;
}

static void s_editor_inspector_array_draw(LDKEditorContext *editor,
    LDKEntity entity, u32 component_type, const LDKComponentMeta *component_meta,
    void *component, u32 array_index);

static void s_editor_inspector_field_or_array_draw(LDKEditorContext *editor,
    LDKEntity entity, u32 component_type, const LDKComponentMeta *meta,
    const LDKComponentFieldMeta *field, void *component)
{
  if (field->type == LDK_FIELD_ARRAY && field->array_meta)
  {
    if (field >= meta->fields && field < meta->fields + meta->field_count)
      s_editor_inspector_array_draw(editor, entity, component_type,
          meta, component, (u32)(field - meta->fields));
  }
  else ldki_editor_inspector_field_draw(editor, entity, component_type,
      meta, field, component);
}

/* MaterialInstance.atlas is a derived, read-only inspector source, not an
 * authored asset. The renderer also resolves it when submitting a mesh, but
 * that path is not guaranteed to run before the inspector (or at all when the
 * entity is culled/hidden). Resolve it from the primary MeshSource material
 * here, so the Sprite region selector works independently of rendering.
 *
 * Use the same material synchronization as the MeshSource inspector. This
 * picks up edits to shared .material assets without changing sprite IDs or
 * making the atlas a second source of truth. */
static void s_editor_material_instance_atlas_sync(
    LDKEntity entity, LDKMaterialInstance *instance)
{
  LDKAssetTextureAtlas atlas = ldk_asset_texture_atlas_null();
  LDKMeshSource *mesh;
  LDKAssetManager *assets;

  if (!instance)
    return;

  mesh = ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_MESH_SOURCE);
  assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  if (mesh)
  {
    if (assets)
      (void)ldk_mesh_source_material_sync(mesh, assets);
    atlas = mesh->material.texture_atlases[0];
  }

  if (instance->atlas.h.index != atlas.h.index ||
      instance->atlas.h.version != atlas.h.version)
  {
    instance->atlas = atlas;
    instance->cache_valid = false;
  }
}

static bool s_editor_inspector_toggle_candidate(
    const LDKComponentMeta *meta, const LDKComponentFieldMeta *field)
{
  return field->type == LDK_FIELD_BOOL &&
      (field->flags & LDK_FIELD_FLAG_HEADER_TOGGLE) != 0 &&
      meta->size >= sizeof(bool) && field->offset <= meta->size - sizeof(bool);
}

static const LDKComponentFieldMeta *s_editor_inspector_header_toggle_find(
    const LDKComponentMeta *meta, const LDKComponentGroupMeta *group,
    const LDKComponentFieldMeta *const *toggles)
{
  u32 index;
  if (toggles && s_editor_inspector_group_pointer_index(meta, group, &index))
    return toggles[index];
  /* Preserve the original first-match rule if the arena is exhausted. */
  for (u32 i = 0; i < meta->field_count; ++i)
  {
    const LDKComponentFieldMeta *field = &meta->fields[i];
    if (field->group == group && s_editor_inspector_toggle_candidate(meta, field))
      return field;
  }
  return NULL;
}

void ldki_editor_inspector_header_toggle_write(LDKEditorContext *editor,
    LDKEntity entity, u32 component_type, const LDKComponentMeta *meta,
    const LDKComponentFieldMeta *field, void *component, bool next)
{
  bool *value = (bool *)((u8 *)component + field->offset);
  if ((field->flags & LDK_FIELD_FLAG_READONLY) || next == *value)
    return;

  LDKEditorUIUndoProperty property = s_editor_inspector_undo_property(
      entity, component_type, meta, field, value);
  bool undo_started = false;
  if (editor->editor_state == LDK_EDITOR_STATE_STOPED && property.size)
  {
    if (ldk_editor_undo_has_active_change(&editor->undo) &&
        !ldk_editor_undo_end_change_resolved(&editor->undo))
      ldk_editor_undo_clear(&editor->undo);
    editor->undo_widget_id = 0;
    editor->undo_end_requested = false;
    undo_started = ldk_editor_undo_begin_change(&editor->undo, property.key,
        property.type, value, property.size);
  }

  (void)s_editor_inspector_property_write(entity, component_type, field, &next);
  if (undo_started && !ldk_editor_undo_end_change_resolved(&editor->undo))
    ldk_editor_undo_clear(&editor->undo);
}

static void s_editor_collider_fit_draw(LDKEditorContext *editor,
    LDKEntity entity, LDKCollider *collider)
{
  if (collider->shape != LDK_COLLIDER_SHAPE_AABB &&
      collider->shape != LDK_COLLIDER_SHAPE_OBB &&
      collider->shape != LDK_COLLIDER_SHAPE_SPHERE &&
      collider->shape != LDK_COLLIDER_SHAPE_CAPSULE)
  {
    return;
  }

  const LDKMeshSource *source =
      ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_MESH_SOURCE);
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKMeshData *mesh = assets && source &&
      !x_handle_is_null(source->source_asset.h)
      ? ldk_asset_manager_mesh_data_at(
          assets, source->source_asset, source->mesh_index)
      : NULL;
  bool enabled = editor->editor_state == LDK_EDITOR_STATE_STOPED &&
      mesh && mesh->vertices && mesh->vertex_count != 0u;
  LDKUIContext *ui = &editor->ui;
  ldk_ui_push_id_cstr(ui, "collider_fit");
  ldki_editor_inspector_row_begin(editor, "MeshSource");
  ldk_ui_begin_disabled(ui, !enabled);
  bool clicked = ldk_ui_button(ui, "Auto Fit");
  ldk_ui_end_disabled(ui);
  ldk_ui_end_horizontal(ui);
  ldk_ui_pop_id(ui);

  if (clicked && enabled)
  {
    LDKCollider fitted = *collider;
    if (!ldk_collider_fit_mesh(&fitted, mesh) ||
        !ldki_editor_collider_fit_apply(editor, entity, &fitted))
    {
      ldki_editor_log_error(editor, "Failed to fit Collider to MeshSource.");
    }
  }
}

static void s_editor_collider_status_draw(LDKEditorContext *editor,
    LDKEntity entity, const LDKCollider *collider)
{
  const char *message = NULL;
  if (!ldk_collider_is_valid(collider))
  {
    if (collider->shape == LDK_COLLIDER_SHAPE_MESH_FILE &&
        x_handle_is_null(collider->mesh_asset.h))
      message = "Assign a mesh asset.";
    else if (collider->shape == LDK_COLLIDER_SHAPE_CAPSULE)
      message = "Capsule needs a positive radius and height >= 2 x radius.";
    else
      message = "Invalid collider dimensions or center.";
  }
  else if (collider->shape == LDK_COLLIDER_SHAPE_MESH_FILE ||
           collider->shape == LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE)
  {
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    if (!ldk_collider_mesh_data_get(assets, entity, collider))
    {
      message = collider->shape == LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE
          ? "Requires a MeshSource with valid mesh geometry."
          : "Mesh geometry is unavailable.";
    }
  }

  if (message)
  {
    ldk_ui_set_next_height(&editor->ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
    ldk_ui_label(&editor->ui, message);
  }
}

void ldki_editor_inspector_fields_draw(
    LDKEditorContext *editor, LDKEntity entity, u32 component_type,
    const LDKComponentMeta *meta, void *component, u32 group_domain,
    u64 group_owner_id)
{
  LDKUIContext *ui;
  u32 *previous_path = NULL;
  u32 *current_path = NULL;
  u32 previous_count = 0u;

  if (!editor || !meta || !component || !meta->fields)
  {
    return;
  }

  /* The atlas is derived from a sibling component. Refresh before drawing
   * both the read-only Atlas field and its dependent Sprite selector. */
  if (component_type == LDK_COMPONENT_TYPE_MATERIAL_INSTANCE)
    s_editor_material_instance_atlas_sync(entity, component);

  ui = &editor->ui;

  if (!meta->groups || meta->group_count == 0u)
  {
    s_editor_inspector_row_group_depth = 0u;
    for (u32 field_i = 0; field_i < meta->field_count; ++field_i)
    {
      s_editor_inspector_field_or_array_draw(editor, entity, component_type,
          meta, &meta->fields[field_i], component);
    }
    if (component_type == LDK_COMPONENT_TYPE_COLLIDER)
    {
      s_editor_collider_fit_draw(editor, entity, component);
      s_editor_collider_status_draw(editor, entity, component);
    }
    return;
  }

  previous_path = (u32 *)x_arena_alloc(
      ui->frame_arena, sizeof(u32) * (size_t)meta->group_count);
  current_path = (u32 *)x_arena_alloc(
      ui->frame_arena, sizeof(u32) * (size_t)meta->group_count);
  if (!previous_path || !current_path)
  {
    s_editor_inspector_row_group_depth = 0u;
    for (u32 field_i = 0; field_i < meta->field_count; ++field_i)
    {
      s_editor_inspector_field_or_array_draw(editor, entity, component_type,
          meta, &meta->fields[field_i], component);
    }
    return;
  }

  /* Per traversal only. Metadata may change on game module reload. */
  const LDKComponentFieldMeta **toggles = NULL;
  if (group_domain == LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_COMPONENT)
  {
    size_t bytes = sizeof(*toggles) * (size_t)meta->group_count;
    toggles = (const LDKComponentFieldMeta **)x_arena_alloc(ui->frame_arena, bytes);
    if (toggles)
    {
      memset(toggles, 0, bytes);
      for (u32 i = 0; i < meta->field_count; ++i)
      {
        const LDKComponentFieldMeta *candidate = &meta->fields[i];
        u32 index;
        if (s_editor_inspector_toggle_candidate(meta, candidate) &&
            s_editor_inspector_group_pointer_index(meta, candidate->group, &index) &&
            !toggles[index])
          toggles[index] = candidate;
      }
    }
  }

  for (u32 field_i = 0; field_i < meta->field_count; ++field_i)
  {
    const LDKComponentFieldMeta *field = &meta->fields[field_i];
    if (component_type == LDK_COMPONENT_TYPE_POST_PROCESSING &&
        group_domain == LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_COMPONENT)
    {
      const LDKPostProcessing *post_processing = component;
      bool dof = post_processing->blur_mode == LDK_BLUR_MODE_DOF;
      if ((dof && !post_processing->dof_auto_focus &&
              strcmp(field->name, "dof_focus_padding") == 0) ||
          (!dof && strncmp(field->name, "dof_", 4) == 0) ||
          (dof && (strncmp(field->name, "blur_focus_", 11) == 0 ||
                      strcmp(field->name, "blur_inverted") == 0 ||
                      strcmp(field->name, "blur_resolution") == 0)))
      {
        continue;
      }
    }
    u32 current_count = s_editor_inspector_group_path_build(
        meta, field->group, current_path, meta->group_count);
    u32 common_count = 0u;
    bool visible = true;

    while (common_count < previous_count && common_count < current_count &&
           previous_path[common_count] == current_path[common_count])
    {
      ++common_count;
    }

    for (u32 depth = 0; depth < common_count; ++depth)
    {
      if (!ldki_editor_inspector_group_expanded(
              group_domain, group_owner_id, current_path[depth]))
      {
        visible = false;
        break;
      }
    }

    for (u32 depth = common_count; depth < current_count; ++depth)
    {
      u32 group_index = current_path[depth];
      bool expanded = ldki_editor_inspector_group_expanded(
          group_domain, group_owner_id, group_index);

      if (visible)
      {
        const LDKComponentGroupMeta *group = &meta->groups[group_index];
        const char *group_title = group->name ? group->name : "<unnamed group>";
        char headline[128];
        bool next_expanded;

        if (!expanded)
        {
          for (u32 k = 0; k < meta->field_count; ++k)
          {
            const LDKComponentFieldMeta *candidate = &meta->fields[k];
            if (candidate->group == group &&
                s_editor_inspector_headline_format(candidate, component,
                    meta->size, headline, sizeof(headline)))
            {
              group_title = headline;
              break;
            }
          }
        }

        ldk_ui_push_id_cstr(ui, "property_group");
        ldk_ui_push_id_u32(ui, group_index);
        const LDKComponentFieldMeta *toggle =
            group_domain == LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_COMPONENT ?
                s_editor_inspector_header_toggle_find(meta, group, toggles) : NULL;
        if (toggle)
        {
          ldk_ui_begin_horizontal(ui);
          ldk_ui_set_next_weight(ui, 1.0f);
        }
        next_expanded = ldk_ui_tree_node(ui,
            group_title, expanded, depth, LDK_UI_TREE_NODE_NONE);
        if (toggle)
        {
          bool value = *(bool *)((u8 *)component + toggle->offset);
          ldk_ui_push_id_cstr(ui, toggle->name);
          ldk_ui_begin_disabled(ui,
              (toggle->flags & LDK_FIELD_FLAG_READONLY) != 0);
          ldk_ui_set_next_width(ui, ldk_ui_px(24.0f));
          bool next = ldk_ui_toggle(ui, value);
          ldk_ui_end_disabled(ui);
          ldk_ui_pop_id(ui);
          ldki_editor_inspector_header_toggle_write(editor, entity,
              component_type, meta, toggle, component, next);
          ldk_ui_end_horizontal(ui);
        }
        ldk_ui_pop_id(ui);
        ldk_ui_pop_id(ui);

        if (next_expanded != expanded)
        {
          ldki_editor_inspector_group_expanded_set(
              group_domain, group_owner_id, group_index, next_expanded);
          expanded = next_expanded;
        }
      }

      if (!expanded)
      {
        visible = false;
      }
    }

    if (visible && !(field->group &&
        group_domain == LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_COMPONENT &&
        s_editor_inspector_toggle_candidate(meta, field) &&
        field == s_editor_inspector_header_toggle_find(meta, field->group, toggles)))
    {
      s_editor_inspector_row_group_depth = current_count;
      s_editor_inspector_field_or_array_draw(editor, entity, component_type,
          meta, field, component);
      /* Terrain grid/import controls are edited by the built-in terrain
       * editor, but visually belong inside the reflected Geometry fold. */
      if (component_type == LDK_COMPONENT_TYPE_TERRAIN &&
          group_domain == LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_COMPONENT &&
          editor->editor_state == LDK_EDITOR_STATE_STOPED &&
          field->group && field->group->name &&
          strcmp(field->group->name, "Geometry") == 0 &&
          (field_i + 1u == meta->field_count ||
              meta->fields[field_i + 1u].group != field->group))
      {
        ldki_editor_terrain_geometry_inspector_draw(editor, entity);
      }
    }

    u32 *swap = previous_path;
    previous_path = current_path;
    current_path = swap;
    previous_count = current_count;
  }

  s_editor_inspector_row_group_depth = 0u;
}

static void s_editor_inspector_array_draw(LDKEditorContext *editor,
    LDKEntity entity, u32 component_type, const LDKComponentMeta *component_meta,
    void *component, u32 array_index)
{
  if (!editor || !component_meta || !component ||
      array_index >= component_meta->field_count) return;
  const LDKComponentFieldMeta *field = &component_meta->fields[array_index];
  const LDKArrayFieldMeta *array_meta = field->array_meta;
  const LDKComponentMeta *element_meta = array_meta && array_meta->element_meta
      ? array_meta->element_meta() : NULL;
  if (!element_meta || !element_meta->size ||
      field->offset > component_meta->size ||
      sizeof(XArray *) > component_meta->size - field->offset) return;
  XArray **array = (XArray **)((u8 *)component + field->offset);
  LDKUIContext *ui = &editor->ui;
  LDKUIIcon icon = {0};
  icon.size = ldk_sizef(LDK_UI_DEFAULT_CONTROL_HEIGHT,
      LDK_UI_DEFAULT_CONTROL_HEIGHT);
  icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.color = ui->theme.colors[LDK_UI_COLOR_ICON_TINT];
  u64 owner_id = (((u64)entity.version << 32) | entity.index) ^
      (((u64)component_type * 0x9e3779b97f4a7c15ULL) >> 1);
  u32 group_id = (array_index << 16) | 0xffffu;
  bool editable = editor->editor_state == LDK_EDITOR_STATE_STOPED &&
      (field->flags & LDK_FIELD_FLAG_READONLY) == 0u;
  u32 count = *array ? x_array_count(*array) : 0u;
  char title[128];
  if (array_meta->max_count)
    snprintf(title, sizeof(title), "%s (%u/%u)",
        ldki_editor_inspector_field_display_name(field), count,
        array_meta->max_count);
  else
    snprintf(title, sizeof(title), "%s (%u)",
        ldki_editor_inspector_field_display_name(field), count);
  ldk_ui_push_id_cstr(ui, field->name);
  bool expanded = ldki_editor_inspector_group_expanded(
      LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_ARRAY, owner_id, group_id);
  ldk_ui_begin_horizontal(ui);
  ldk_ui_set_next_weight(ui, 1.0f);
  bool next = ldk_ui_tree_node(ui, title, expanded, 0u, LDK_UI_TREE_NODE_NONE);
  if (next != expanded)
    ldki_editor_inspector_group_expanded_set(
        LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_ARRAY, owner_id, group_id, next);
  u32 limit = array_meta->max_count ? array_meta->max_count : UINT32_MAX;
  if (array_meta->limit_field)
  {
    for (u32 k = 0; k < component_meta->field_count; ++k)
    {
      const LDKComponentFieldMeta *candidate = &component_meta->fields[k];
      if (candidate->type == LDK_FIELD_U32 &&
          strcmp(candidate->name, array_meta->limit_field) == 0 &&
          candidate->offset <= component_meta->size - sizeof(u32))
      {
        u32 sibling_limit = *(u32 *)((u8 *)component + candidate->offset);
        if (sibling_limit < limit) limit = sibling_limit;
        break;
      }
    }
  }
  ldk_ui_set_next_width(ui, ldk_ui_px(28.0f));
  ldk_ui_set_next_disabled(ui, !editable || count >= limit ||
      count >= 65535u || ldk_editor_undo_has_active_change(&editor->undo));
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_PLUS_BUTTON];
  {
    if (ldk_ui_icon_button(ui, icon, NULL))
    {
      void *element = calloc(1, element_meta->size);
      if (element)
      {
        if (array_meta->element_initialize)
          array_meta->element_initialize(element);
        if (!*array) *array = x_array_create(element_meta->size, 0u);
        if (*array && x_array_add(*array, element) == XARRAY_OK)
        {
          if (ldki_editor_array_undo_record(editor, entity, component_type,
                  array_index, count, element_meta, LDK_EDITOR_ARRAY_REMOVE,
                  LDK_EDITOR_ARRAY_INSERT, element))
          {
            if (array_meta->on_change) array_meta->on_change(component);
            ++count;
          }
          else
            x_array_delete_at(*array, count);
        }
        free(element);
      }
    }
  }
  ldk_ui_set_next_width(ui, ldk_ui_px(28.0f));
  ldk_ui_set_next_disabled(ui, !editable || !count ||
      ldk_editor_undo_has_active_change(&editor->undo));
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_DELETE];
  if (ldk_ui_icon_button(ui, icon, NULL))
  {
    if (ldki_editor_array_undo_clear_record(editor, entity, component_type,
            array_index, element_meta, *array))
    {
      x_array_clear(*array);
      if (array_meta->on_change) array_meta->on_change(component);
      s_editor_inspector_input_state_clear();
      count = 0u;
    }
  }
  ldk_ui_end_horizontal(ui);
  if (!next) { ldk_ui_pop_id(ui); return; }
  for (u32 i = 0; i < count; ++i)
  {
    if (!*array) break;
    void *element = x_array_get(*array, i);
    if (!element) break;
    u32 item_group = (array_index << 16) | i;
    ldk_ui_push_id_u32(ui, i);
    bool item_open = ldki_editor_inspector_group_expanded(
        LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_ARRAY, owner_id, item_group);
    snprintf(title, sizeof(title), "Element %u", i);
    char headline[128];
    for (u32 k = 0; k < element_meta->field_count; ++k)
    {
      if (s_editor_inspector_headline_format(&element_meta->fields[k],
              element, element_meta->size, headline, sizeof(headline)))
      {
        snprintf(title, sizeof(title), "%s", headline);
        break;
      }
    }
    bool can_modify = editable &&
        !ldk_editor_undo_has_active_change(&editor->undo);
    ldk_ui_begin_horizontal(ui);
    ldk_ui_set_next_weight(ui, 1.0f);
    next = ldk_ui_tree_node(ui, title, item_open, 1u, LDK_UI_TREE_NODE_NONE);
    if (next != item_open)
      ldki_editor_inspector_group_expanded_set(
          LDK_EDITOR_INSPECTOR_GROUP_DOMAIN_ARRAY, owner_id, item_group, next);

    bool move_up = false;
    bool move_down = false;
    if (!array_meta->stable)
    {
      ldk_ui_set_next_width(ui, ldk_ui_px(24.0f));
      ldk_ui_set_next_disabled(ui, !can_modify || i == 0u);
      icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_UP_ARROW];
      move_up = ldk_ui_icon_button(ui, icon, NULL);

      ldk_ui_set_next_width(ui, ldk_ui_px(24.0f));
      ldk_ui_set_next_disabled(ui, !can_modify || i + 1u >= count);
      icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_DOWN_ARROW];
      move_down = ldk_ui_icon_button(ui, icon, NULL);
    }

    bool remove = false;
    if (!array_meta->stable || i + 1u == count)
    {
      ldk_ui_set_next_width(ui, ldk_ui_px(24.0f));
      ldk_ui_set_next_disabled(ui, !can_modify);
      icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_MINUS_BUTTON];
      remove = ldk_ui_icon_button(ui, icon, NULL);
    }
    ldk_ui_end_horizontal(ui);

    if (next)
    {
      void *old_element = x_arena_alloc(ui->frame_arena, element_meta->size);
      if (old_element) memcpy(old_element, element, element_meta->size);
      s_editor_array_edit = (LDKInspectorArrayEditContext){entity,
          component_type, array_index, i, element_meta, array_meta,
          component, element};
      for (u32 k = 0; k < element_meta->field_count; ++k)
      {
        s_editor_inspector_row_group_depth = 2u;
        ldki_editor_inspector_field_draw(editor, entity, component_type,
            element_meta, &element_meta->fields[k], element);
      }
      s_editor_inspector_row_group_depth = 0u;
      memset(&s_editor_array_edit, 0, sizeof(s_editor_array_edit));
      if (old_element && memcmp(old_element, element, element_meta->size) != 0 &&
          array_meta->on_change)
        array_meta->on_change(component);
    }
    if (can_modify)
    {
      if (move_up || move_down)
      {
        u32 a = move_up ? i - 1u : i;
        if (ldki_editor_array_undo_record(editor, entity, component_type,
                array_index, a, element_meta, LDK_EDITOR_ARRAY_SWAP,
                LDK_EDITOR_ARRAY_SWAP_INVERSE, element))
        {
          u8 *lhs = x_array_get(*array, a);
          u8 *rhs = x_array_get(*array, a + 1u);
          for (size_t j = 0; j < element_meta->size; ++j)
          {
            u8 tmp = lhs[j]; lhs[j] = rhs[j]; rhs[j] = tmp;
          }
          if (array_meta->on_change) array_meta->on_change(component);
          s_editor_inspector_input_state_clear();
          ldk_ui_pop_id(ui);
          break;
        }
      }
      if (remove)
      {
        if (ldki_editor_array_undo_record(editor, entity, component_type,
                array_index, i, element_meta, LDK_EDITOR_ARRAY_INSERT,
                LDK_EDITOR_ARRAY_REMOVE, element))
        {
          x_array_delete_at(*array, i);
          if (array_meta->on_change) array_meta->on_change(component);
          s_editor_inspector_input_state_clear();
          ldk_ui_pop_id(ui);
          break;
        }
      }
    }
    ldk_ui_pop_id(ui);
  }
  ldk_ui_pop_id(ui);
}
