#include "ldk_editor_internal.h"
#include "ldk_editor_gizmo.h"
#include "ldk_editor_collider_gizmo.h"
#include "ldk_editor_hierarchy_viewer.h"
#include "ldk_editor_input.h"
#include "undo/ldk_editor_undo_property.h"
#include "scene/ldk_editor_scene_ops.h"

#include <ldk.h>
#include <ldk_mesh.h>
#include <ldk_debug_draw.h>
#include <component/ldk_light.h>
#include <component/ldk_occlusion_reveal.h>
#include <component/ldk_camera.h>
#include <component/ldk_instanced_mesh_source.h>
#include <component/ldk_transform.h>
#include <component/ldk_audio_source.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_particle_emitter.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define LDK_EDITOR_GIZMO_AXIS_COUNT 3u
#define LDK_EDITOR_GIZMO_PIXEL_LENGTH 96.0f
#define LDK_EDITOR_GIZMO_PICK_RADIUS 12.0f
#define LDK_EDITOR_GIZMO_CENTER_PICK_RADIUS 12.0f
#define LDK_EDITOR_GIZMO_MAX_HIERARCHY_DEPTH 256u
#define LDK_EDITOR_GIZMO_INTERSECTION_EPSILON 0.00001f
#define LDK_EDITOR_GIZMO_ROTATION_RING_SEGMENTS 32u
#define LDK_EDITOR_GIZMO_ROTATION_RING_INNER_RADIUS 0.947384f
#define LDK_EDITOR_GIZMO_ROTATION_RING_HALF_DEPTH 0.023540f
#define LDK_EDITOR_GIZMO_ROTATION_RADIUS_SCALE 0.88f
#define LDK_EDITOR_GIZMO_ROTATION_ORIGIN_LINE_SCALE 0.1f
#define LDK_EDITOR_GIZMO_PI 3.14159265358979323846f
#define LDK_EDITOR_SELECTION_LINE_WIDTH_BASE 3.0f

typedef struct LDKEditorGizmoRay
{
  Vec3 origin;
  Vec3 direction;
} LDKEditorGizmoRay;

typedef struct LDKEditorGizmoTarget
{
  LDKEntity entity;
  LDKInstancedMeshSource *instances;
  u32 instance_index;
} LDKEditorGizmoTarget;

static const u32 s_gizmo_axis_colors[LDK_EDITOR_GIZMO_AXIS_COUNT] = {
    0xFF4040FFu,
    0xFF40D040u,
    0xFFFF6040u,
};

static const u32 s_gizmo_highlight_color = 0xFF80FFFFu;
static const u32 s_gizmo_center_color = 0xE0E0E0FFu;

static bool s_editor_gizmo_world_rotation_get(
    LDKEntity entity, u32 depth, Quat *out_rotation)
{
  LDKEntity parent;
  Quat local_rotation;
  Quat parent_rotation;

  if (out_rotation == NULL ||
      depth >= LDK_EDITOR_GIZMO_MAX_HIERARCHY_DEPTH ||
      !ldk_transform_get_local_rotation(entity, &local_rotation))
  {
    return false;
  }

  parent = ldk_transform_get_parent(entity);
  if (x_handle_is_null(parent))
  {
    *out_rotation = quat_norm(local_rotation);
    return true;
  }

  if (!s_editor_gizmo_world_rotation_get(
          parent, depth + 1u, &parent_rotation))
  {
    return false;
  }

  *out_rotation = quat_norm(quat_mul(parent_rotation, local_rotation));
  return true;
}

static void s_editor_gizmo_axes_from_orientation(
    Mat4 orientation, Vec3 out_axes[3])
{
  out_axes[0] = vec3_make(
      orientation.m[0], orientation.m[1], orientation.m[2]);
  out_axes[1] = vec3_make(
      orientation.m[4], orientation.m[5], orientation.m[6]);
  out_axes[2] = vec3_make(
      orientation.m[8], orientation.m[9], orientation.m[10]);
}

static void s_editor_gizmo_instance_selection_clear(
    LDKEditorContext *editor)
{
  if (editor == NULL)
  {
    return;
  }

  editor->selected_instance_entity = x_handle_null();
  editor->selected_instance = 0;
}

static bool s_editor_gizmo_target_get(LDKEditorContext *editor,
    LDKECS *ecs, LDKEditorGizmoTarget *out_target)
{
  LDKEntity selected;

  if (editor == NULL || ecs == NULL || out_target == NULL ||
      !ldki_editor_selected_entity_get(editor, ecs, &selected))
  {
    return false;
  }

  memset(out_target, 0, sizeof(*out_target));
  out_target->entity = selected;

  if (x_handle_is_null(editor->selected_instance_entity))
  {
    return true;
  }

  if (!ldki_editor_entity_equal(
          editor->selected_instance_entity, selected))
  {
    s_editor_gizmo_instance_selection_clear(editor);
    return true;
  }

  LDKInstancedMeshSource *instances = ldk_ecs_component_get(
      selected, LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE);
  if (instances == NULL ||
      ldk_entity_component_flags_has(&ecs->entity, selected,
          LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE,
          LDK_COMPONENT_INSTANCE_FLAG_HIDE_IN_EDITOR) ||
      instances->instances == NULL ||
      editor->selected_instance >= instances->instance_count)
  {
    s_editor_gizmo_instance_selection_clear(editor);
    return true;
  }

  out_target->instances = instances;
  out_target->instance_index = editor->selected_instance;
  return true;
}

static bool s_editor_gizmo_target_world_get(
    const LDKEditorGizmoTarget *target, Mat4 *out_world)
{
  Mat4 owner_world;

  if (target == NULL || out_world == NULL ||
      !ldk_transform_get_world_matrix(target->entity, &owner_world))
  {
    return false;
  }

  if (target->instances == NULL)
  {
    *out_world = owner_world;
    return true;
  }

  if (target->instances->instances == NULL ||
      target->instance_index >= target->instances->instance_count)
  {
    return false;
  }

  *out_world = mat4_mul(owner_world,
      target->instances->instances[target->instance_index]);
  return true;
}

static bool s_editor_gizmo_target_local_trs_get(
    const LDKEditorGizmoTarget *target, Vec3 *out_position,
    Quat *out_rotation, Vec3 *out_scale)
{
  Vec3 position;
  Vec3 scale;
  Quat rotation;

  if (target == NULL)
  {
    return false;
  }

  if (target->instances == NULL)
  {
    if (!ldk_transform_get_local_position(target->entity, &position) ||
        !ldk_transform_get_local_rotation(target->entity, &rotation) ||
        !ldk_transform_get_local_scale(target->entity, &scale))
    {
      return false;
    }
  }
  else
  {
    if (target->instances->instances == NULL ||
        target->instance_index >= target->instances->instance_count)
    {
      return false;
    }

    mat4_decompose(target->instances->instances[target->instance_index],
        &position, &rotation, &scale);
  }

  if (out_position != NULL)
  {
    *out_position = position;
  }
  if (out_rotation != NULL)
  {
    *out_rotation = rotation;
  }
  if (out_scale != NULL)
  {
    *out_scale = scale;
  }
  return true;
}

static bool s_editor_gizmo_target_world_rotation_get(
    const LDKEditorGizmoTarget *target, Quat *out_rotation)
{
  Quat owner_rotation;
  Quat local_rotation;

  if (target == NULL || out_rotation == NULL)
  {
    return false;
  }

  if (target->instances == NULL)
  {
    return s_editor_gizmo_world_rotation_get(
        target->entity, 0u, out_rotation);
  }

  if (!s_editor_gizmo_world_rotation_get(
          target->entity, 0u, &owner_rotation) ||
      !s_editor_gizmo_target_local_trs_get(
          target, NULL, &local_rotation, NULL))
  {
    return false;
  }

  *out_rotation = quat_norm(quat_mul(owner_rotation, local_rotation));
  return true;
}

static bool s_editor_gizmo_target_parent_world_rotation_get(
    const LDKEditorGizmoTarget *target, Quat *out_rotation)
{
  LDKEntity parent;

  if (target == NULL || out_rotation == NULL)
  {
    return false;
  }

  if (target->instances != NULL)
  {
    return s_editor_gizmo_world_rotation_get(
        target->entity, 0u, out_rotation);
  }

  parent = ldk_transform_get_parent(target->entity);
  if (x_handle_is_null(parent))
  {
    *out_rotation = quat_id();
    return true;
  }

  return s_editor_gizmo_world_rotation_get(parent, 0u, out_rotation);
}

static bool s_editor_gizmo_orientation_get(LDKEditorContext *editor,
    const LDKEditorGizmoTarget *target, Mat4 *out_orientation,
    Vec3 out_axes[3])
{
  Mat4 orientation = mat4_identity();

  if (editor == NULL || target == NULL || out_orientation == NULL ||
      out_axes == NULL)
  {
    return false;
  }

  // Component-wise scale is stored in local TRS space. A world-aligned scale
  // of a rotated object would require shear, which neither LDKTransform nor
  // an instance-local TRS can represent.
  if (editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_SCALE ||
      editor->gizmo.space == LDK_EDITOR_GIZMO_SPACE_LOCAL)
  {
    Quat world_rotation;

    if (!s_editor_gizmo_target_world_rotation_get(
            target, &world_rotation))
    {
      return false;
    }

    orientation = mat4_from_quat(world_rotation);
  }

  s_editor_gizmo_axes_from_orientation(orientation, out_axes);
  *out_orientation = orientation;
  return true;
}

static bool s_editor_gizmo_meshes_are_valid(LDKEditorContext *editor)
{
  if (editor == NULL || editor->renderer == NULL ||
      !editor->gizmo.initialized)
  {
    return false;
  }

  for (u32 i = 0; i < LDK_EDITOR_GIZMO_AXIS_COUNT; ++i)
  {
    if (!ldk_renderer_mesh_is_valid(
            editor->renderer, editor->gizmo.axis_cube_meshes[i]) ||
        !ldk_renderer_mesh_is_valid(
            editor->renderer, editor->gizmo.axis_cone_meshes[i]) ||
        !ldk_renderer_mesh_is_valid(
            editor->renderer, editor->gizmo.rotation_arc_meshes[i]) ||
        !ldk_renderer_mesh_is_valid(editor->renderer,
            editor->gizmo.rotation_arc_highlight_meshes[i]))
    {
      return false;
    }
  }

  return ldk_renderer_mesh_is_valid(
             editor->renderer, editor->gizmo.cube_highlight_mesh) &&
         ldk_renderer_mesh_is_valid(
             editor->renderer, editor->gizmo.cone_highlight_mesh) &&
         ldk_renderer_mesh_is_valid(
             editor->renderer, editor->gizmo.center_cube_mesh);
}

static void s_editor_gizmo_resources_destroy(LDKEditorContext *editor)
{
  if (editor == NULL || editor->renderer == NULL)
  {
    return;
  }

  for (u32 i = 0; i < LDK_EDITOR_GIZMO_AXIS_COUNT; ++i)
  {
    ldk_renderer_mesh_destroy(
        editor->renderer, editor->gizmo.axis_cube_meshes[i]);
    ldk_renderer_mesh_destroy(
        editor->renderer, editor->gizmo.axis_cone_meshes[i]);
    ldk_renderer_mesh_destroy(
        editor->renderer, editor->gizmo.rotation_arc_meshes[i]);
    ldk_renderer_mesh_destroy(editor->renderer,
        editor->gizmo.rotation_arc_highlight_meshes[i]);
  }

  ldk_renderer_mesh_destroy(
      editor->renderer, editor->gizmo.cube_highlight_mesh);
  ldk_renderer_mesh_destroy(
      editor->renderer, editor->gizmo.cone_highlight_mesh);
  ldk_renderer_mesh_destroy(
      editor->renderer, editor->gizmo.center_cube_mesh);

  memset(editor->gizmo.axis_cube_meshes, 0,
      sizeof(editor->gizmo.axis_cube_meshes));
  memset(editor->gizmo.axis_cone_meshes, 0,
      sizeof(editor->gizmo.axis_cone_meshes));
  memset(editor->gizmo.rotation_arc_meshes, 0,
      sizeof(editor->gizmo.rotation_arc_meshes));
  memset(editor->gizmo.rotation_arc_highlight_meshes, 0,
      sizeof(editor->gizmo.rotation_arc_highlight_meshes));
  editor->gizmo.cube_highlight_mesh = ldk_renderer_mesh_null();
  editor->gizmo.cone_highlight_mesh = ldk_renderer_mesh_null();
  editor->gizmo.center_cube_mesh = ldk_renderer_mesh_null();
  editor->gizmo.initialized = false;
}

void ldki_editor_gizmo_terminate(LDKEditorContext *editor)
{
  if (editor == NULL)
  {
    return;
  }

  ldki_editor_collider_gizmo_release(editor);
  s_editor_gizmo_resources_destroy(editor);
  memset(&editor->gizmo, 0, sizeof(editor->gizmo));
}

static bool s_editor_gizmo_mesh_create(LDKEditorContext *editor,
    LDKMeshPrimitive primitive, u32 color, LDKResourceMesh *out_mesh)
{
  LDKMeshData mesh = {0};
  LDKRendererMeshDesc desc = {0};

  if (editor == NULL || editor->renderer == NULL || out_mesh == NULL ||
      !ldk_mesh_primitive_create(primitive, &mesh))
  {
    return false;
  }

  for (u32 vertex = 0; vertex < mesh.vertex_count; ++vertex)
  {
    mesh.vertices[vertex].color = color;
  }

  desc.vertices = mesh.vertices;
  desc.vertex_count = mesh.vertex_count;
  desc.indices = mesh.indices;
  desc.index_count = mesh.index_count;
  *out_mesh = ldk_renderer_mesh_create(editor->renderer, &desc);
  ldk_mesh_data_destroy(&mesh);

  return ldk_renderer_mesh_is_valid(editor->renderer, *out_mesh);
}

static Vec3 s_editor_gizmo_rotation_ring_direction(float angle)
{
  return vec3_make(cosf(angle), sinf(angle), 0.0f);
}

static Mat4 s_editor_gizmo_rotation_ring_orientation(
    Mat4 orientation, u32 axis)
{
  Mat4 axis_orientation = mat4_identity();

  if (axis == 0u)
  {
    axis_orientation = mat4_rot_y(LDK_EDITOR_GIZMO_PI * 0.5f);
  }
  else if (axis == 1u)
  {
    axis_orientation = mat4_rot_x(-LDK_EDITOR_GIZMO_PI * 0.5f);
  }

  return mat4_mul(orientation, axis_orientation);
}

static bool s_editor_gizmo_rotation_ring_mesh_create(
    LDKEditorContext *editor, u32 color,
    LDKResourceMesh *out_mesh)
{
  LDKMeshData mesh = {0};
  LDKRendererMeshDesc desc = {0};
  Vec3 ring_normal = vec3_make(0.0f, 0.0f, 1.0f);
  float radial_depth =
      1.0f - LDK_EDITOR_GIZMO_ROTATION_RING_INNER_RADIUS;
  u32 vertex_count;
  u32 index_count;
  u32 index = 0u;

  if (editor == NULL || editor->renderer == NULL || out_mesh == NULL)
  {
    return false;
  }

  vertex_count =
      (LDK_EDITOR_GIZMO_ROTATION_RING_SEGMENTS + 1u) * 4u;
  index_count = LDK_EDITOR_GIZMO_ROTATION_RING_SEGMENTS * 12u;
  mesh.vertices = (LDKMeshVertex *)calloc(
      vertex_count, sizeof(LDKMeshVertex));
  mesh.indices = (u32 *)calloc(index_count, sizeof(u32));
  if (mesh.vertices == NULL || mesh.indices == NULL)
  {
    ldk_mesh_data_destroy(&mesh);
    return false;
  }

  mesh.vertex_count = vertex_count;
  mesh.index_count = index_count;

  for (u32 segment = 0u;
       segment <= LDK_EDITOR_GIZMO_ROTATION_RING_SEGMENTS; ++segment)
  {
    float t = (float)segment /
              (float)LDK_EDITOR_GIZMO_ROTATION_RING_SEGMENTS;
    float angle = t * LDK_EDITOR_GIZMO_PI * 2.0f;
    Vec3 direction =
        s_editor_gizmo_rotation_ring_direction(angle);
    Vec3 front_normal = vec3_norm(vec3_add(
        vec3_mul(direction,
            LDK_EDITOR_GIZMO_ROTATION_RING_HALF_DEPTH),
        vec3_mul(ring_normal, radial_depth)));
    Vec3 back_normal = vec3_norm(vec3_sub(
        vec3_mul(direction,
            LDK_EDITOR_GIZMO_ROTATION_RING_HALF_DEPTH),
        vec3_mul(ring_normal, radial_depth)));
    Vec3 outer_position = direction;
    Vec3 inner_position = vec3_mul(direction,
        LDK_EDITOR_GIZMO_ROTATION_RING_INNER_RADIUS);
    u32 vertex = segment * 4u;
    LDKMeshVertex *front_outer = &mesh.vertices[vertex];
    LDKMeshVertex *front_inner = &mesh.vertices[vertex + 1u];
    LDKMeshVertex *back_outer = &mesh.vertices[vertex + 2u];
    LDKMeshVertex *back_inner = &mesh.vertices[vertex + 3u];

    front_outer->position = outer_position;
    front_outer->normal = front_normal;
    front_outer->uv = vec2_make(t, 1.0f);
    front_outer->color = color;

    front_inner->position = vec3_add(inner_position,
        vec3_mul(ring_normal,
            LDK_EDITOR_GIZMO_ROTATION_RING_HALF_DEPTH));
    front_inner->normal = front_normal;
    front_inner->uv = vec2_make(t, 0.0f);
    front_inner->color = color;

    back_outer->position = outer_position;
    back_outer->normal = back_normal;
    back_outer->uv = vec2_make(t, 1.0f);
    back_outer->color = color;

    back_inner->position = vec3_sub(inner_position,
        vec3_mul(ring_normal,
            LDK_EDITOR_GIZMO_ROTATION_RING_HALF_DEPTH));
    back_inner->normal = back_normal;
    back_inner->uv = vec2_make(t, 0.0f);
    back_inner->color = color;
  }

  for (u32 segment = 0u;
       segment < LDK_EDITOR_GIZMO_ROTATION_RING_SEGMENTS; ++segment)
  {
    u32 vertex = segment * 4u;
    u32 next_vertex = vertex + 4u;

    mesh.indices[index++] = vertex;
    mesh.indices[index++] = next_vertex;
    mesh.indices[index++] = vertex + 1u;
    mesh.indices[index++] = vertex + 1u;
    mesh.indices[index++] = next_vertex;
    mesh.indices[index++] = next_vertex + 1u;

    mesh.indices[index++] = vertex + 2u;
    mesh.indices[index++] = vertex + 3u;
    mesh.indices[index++] = next_vertex + 2u;
    mesh.indices[index++] = vertex + 3u;
    mesh.indices[index++] = next_vertex + 3u;
    mesh.indices[index++] = next_vertex + 2u;
  }

  desc.vertices = mesh.vertices;
  desc.vertex_count = mesh.vertex_count;
  desc.indices = mesh.indices;
  desc.index_count = mesh.index_count;
  *out_mesh = ldk_renderer_mesh_create(editor->renderer, &desc);
  ldk_mesh_data_destroy(&mesh);

  return ldk_renderer_mesh_is_valid(editor->renderer, *out_mesh);
}

static bool s_editor_gizmo_initialize(LDKEditorContext *editor)
{
  if (s_editor_gizmo_meshes_are_valid(editor))
  {
    return true;
  }

  s_editor_gizmo_resources_destroy(editor);
  if (editor == NULL || editor->renderer == NULL)
  {
    return false;
  }

  for (u32 axis = 0; axis < LDK_EDITOR_GIZMO_AXIS_COUNT; ++axis)
  {
    if (!s_editor_gizmo_mesh_create(editor, LDK_MESH_PRIMITIVE_CUBE,
            s_gizmo_axis_colors[axis],
            &editor->gizmo.axis_cube_meshes[axis]) ||
        !s_editor_gizmo_mesh_create(editor, LDK_MESH_PRIMITIVE_CONE,
            s_gizmo_axis_colors[axis],
            &editor->gizmo.axis_cone_meshes[axis]) ||
        !s_editor_gizmo_rotation_ring_mesh_create(editor,
            s_gizmo_axis_colors[axis],
            &editor->gizmo.rotation_arc_meshes[axis]) ||
        !s_editor_gizmo_rotation_ring_mesh_create(editor,
            s_gizmo_highlight_color,
            &editor->gizmo.rotation_arc_highlight_meshes[axis]))
    {
      s_editor_gizmo_resources_destroy(editor);
      return false;
    }
  }

  if (!s_editor_gizmo_mesh_create(editor, LDK_MESH_PRIMITIVE_CUBE,
          s_gizmo_highlight_color,
          &editor->gizmo.cube_highlight_mesh) ||
      !s_editor_gizmo_mesh_create(editor, LDK_MESH_PRIMITIVE_CONE,
          s_gizmo_highlight_color,
          &editor->gizmo.cone_highlight_mesh) ||
      !s_editor_gizmo_mesh_create(editor, LDK_MESH_PRIMITIVE_CUBE,
          s_gizmo_center_color, &editor->gizmo.center_cube_mesh))
  {
    s_editor_gizmo_resources_destroy(editor);
    return false;
  }

  editor->gizmo.initialized = true;
  return true;
}

static bool s_editor_gizmo_world_to_scene(
    LDKEditorContext *editor, Mat4 view_projection,
    Vec3 world_position, LDKUIPoint *out_position);

/* Screen-space gizmos have fixed dimensions, not world-space dimensions.
 * Their orientation is the entity's world rotation expressed in camera axes.
 * The renderer uses an orthographic pass with one unit per target pixel. */
static bool s_editor_gizmo_screen_transform_get(
    LDKEditorContext *editor, Vec3 world_origin, Mat4 world_orientation,
    Vec3 *out_origin, Mat4 *out_orientation, LDKUIPoint *out_ui_origin)
{
  const LDKUIRect *rect;
  Mat4 view;
  Mat4 projection;
  Mat4 view_rotation;
  LDKUIPoint ui_origin;
  u32 width;
  u32 height;

  if (editor == NULL || editor->renderer == NULL ||
      !ldk_renderer_view_extent_get(
          editor->renderer, editor->scene_view, &width, &height))
  {
    return false;
  }
  rect = &editor->gizmo.scene_view_rect;
  if (rect->w <= 0.0f || rect->h <= 0.0f ||
      !ldk_camera_get_view_matrix(editor->editor_camera, &view) ||
      !ldk_camera_get_projection_matrix(
          editor->editor_camera, (float)width / (float)height, &projection))
  {
    return false;
  }

  if (!s_editor_gizmo_world_to_scene(editor, mat4_mul(projection, view),
          world_origin, &ui_origin))
  {
    return false;
  }

  if (out_ui_origin)
  {
    *out_ui_origin = ui_origin;
  }
  if (out_origin)
  {
    *out_origin = vec3_make(
        (ui_origin.x - rect->x) * (float)width / rect->w,
        (rect->y + rect->h - ui_origin.y) * (float)height / rect->h,
        0.0f);
  }
  if (out_orientation)
  {
    /* Remove only camera translation: keep its rotation to orient axes. */
    view_rotation = view;
    view_rotation.m[12] = 0.0f;
    view_rotation.m[13] = 0.0f;
    view_rotation.m[14] = 0.0f;
    *out_orientation = mat4_mul(view_rotation, world_orientation);
  }
  return true;
}

static float s_editor_gizmo_pixel_scale(const LDKEditorContext *editor)
{
  u32 width;
  u32 height;
  if (editor == NULL || editor->renderer == NULL ||
      editor->gizmo.scene_view_rect.h <= 0.0f ||
      !ldk_renderer_view_extent_get(
          editor->renderer, editor->scene_view, &width, &height))
  {
    return 0.0f;
  }
  return (float)height / editor->gizmo.scene_view_rect.h;
}

static Mat4 s_editor_gizmo_part_world(
    Vec3 position, Mat4 orientation, Vec3 scale)
{
  return mat4_mul(
      mat4_mul(mat4_translate(position), orientation), mat4_scale(scale));
}

static Mat4 s_editor_gizmo_handle_orientation(
    Mat4 orientation, u32 axis)
{
  Mat4 axis_orientation = mat4_identity();

  if (axis == 0u)
  {
    axis_orientation = mat4_rot_z(deg_to_rad(-90.0f));
  }
  else if (axis == 2u)
  {
    axis_orientation = mat4_rot_x(deg_to_rad(90.0f));
  }

  return mat4_mul(orientation, axis_orientation);
}

static bool s_editor_gizmo_rect_contains(
    LDKUIRect const *rect, float x, float y)
{
  return rect != NULL && x >= rect->x && y >= rect->y &&
         x < rect->x + rect->w && y < rect->y + rect->h;
}

static bool s_editor_gizmo_scene_ray_get(LDKEditorContext *editor,
    LDKUIPoint cursor, LDKEditorGizmoRay *out_ray)
{
  LDKUIRect const *rect;
  Mat4 view;
  Mat4 projection;
  Mat4 inverse_view_projection;
  Vec3 near_position;
  Vec3 far_position;
  Vec3 direction;
  u32 view_width;
  u32 view_height;
  float direction_length;
  float aspect;
  float ndc_x;
  float ndc_y;
  bool inverse_ok;

  if (editor == NULL || editor->renderer == NULL || out_ray == NULL ||
      !ldk_renderer_view_extent_get(
          editor->renderer, editor->scene_view, &view_width, &view_height))
  {
    return false;
  }

  rect = &editor->gizmo.scene_view_rect;
  if (rect->w <= 0.0f || rect->h <= 0.0f)
  {
    return false;
  }

  aspect = (float)view_width / (float)view_height;
  if (!ldk_camera_get_view_matrix(editor->editor_camera, &view) ||
      !ldk_camera_get_projection_matrix(
          editor->editor_camera, aspect, &projection))
  {
    return false;
  }

  inverse_view_projection =
      mat4_inverse_full(mat4_mul(projection, view), &inverse_ok);
  if (!inverse_ok)
  {
    return false;
  }

  // UI coordinates grow downward while NDC grows upward. Keep this mapping
  // symmetrical with s_editor_gizmo_world_to_scene().
  ndc_x = ((cursor.x - rect->x) / rect->w) * 2.0f - 1.0f;
  ndc_y = 1.0f - ((cursor.y - rect->y) / rect->h) * 2.0f;
  near_position = mat4_mul_point(
      inverse_view_projection, vec3_make(ndc_x, ndc_y, -1.0f));
  far_position = mat4_mul_point(
      inverse_view_projection, vec3_make(ndc_x, ndc_y, 1.0f));
  direction = vec3_sub(far_position, near_position);
  direction_length = vec3_len(direction);

  if (direction_length <= LDK_EDITOR_GIZMO_INTERSECTION_EPSILON)
  {
    return false;
  }

  out_ray->origin = near_position;
  out_ray->direction = vec3_div(direction, direction_length);
  return true;
}

static Vec3 s_editor_gizmo_perpendicular_component(
    Vec3 direction, Vec3 axis)
{
  return vec3_sub(direction, vec3_mul(axis, vec3_dot(direction, axis)));
}

static bool s_editor_gizmo_drag_plane_normal_get(LDKEditorContext *editor,
    Vec3 origin, Vec3 axis, Vec3 *out_normal)
{
  LDKCamera *camera;
  Mat4 camera_world;
  Vec3 camera_position;
  Vec3 view_direction;
  Vec3 normal;
  Vec3 camera_right;
  Vec3 camera_up;
  Vec3 right_candidate;
  Vec3 up_candidate;
  float normal_length;

  if (editor == NULL || out_normal == NULL ||
      !ldk_camera_get_world_matrix(editor->editor_camera, &camera_world))
  {
    return false;
  }

  camera = (LDKCamera *)ldk_ecs_component_get(
      editor->editor_camera, LDK_COMPONENT_TYPE_CAMERA);
  if (camera == NULL)
  {
    return false;
  }

  if (camera->projection == LDK_CAMERA_PROJECTION_ORTHOGRAPHIC)
  {
    view_direction = vec3_make(
        -camera_world.m[8], -camera_world.m[9], -camera_world.m[10]);
  }
  else
  {
    camera_position = vec3_make(
        camera_world.m[12], camera_world.m[13], camera_world.m[14]);
    view_direction = vec3_sub(origin, camera_position);
  }

  // This projection creates a camera-facing plane that still contains the
  // selected interaction axis.
  normal = s_editor_gizmo_perpendicular_component(view_direction, axis);
  normal_length = vec3_len(normal);
  if (normal_length > LDK_EDITOR_GIZMO_INTERSECTION_EPSILON)
  {
    *out_normal = vec3_div(normal, normal_length);
    return true;
  }

  camera_right = vec3_make(
      camera_world.m[0], camera_world.m[1], camera_world.m[2]);
  camera_up = vec3_make(
      camera_world.m[4], camera_world.m[5], camera_world.m[6]);
  right_candidate =
      s_editor_gizmo_perpendicular_component(camera_right, axis);
  up_candidate = s_editor_gizmo_perpendicular_component(camera_up, axis);
  normal = vec3_len2(right_candidate) > vec3_len2(up_candidate)
               ? right_candidate
               : up_candidate;
  normal_length = vec3_len(normal);

  if (normal_length <= LDK_EDITOR_GIZMO_INTERSECTION_EPSILON)
  {
    return false;
  }

  *out_normal = vec3_div(normal, normal_length);
  return true;
}

static bool s_editor_gizmo_camera_plane_normal_get(
    LDKEditorContext *editor, Vec3 origin, Vec3 *out_normal)
{
  LDKCamera *camera;
  Mat4 camera_world;
  Vec3 camera_position;
  Vec3 normal;
  float normal_length;

  if (editor == NULL || out_normal == NULL ||
      !ldk_camera_get_world_matrix(editor->editor_camera, &camera_world))
  {
    return false;
  }

  camera = (LDKCamera *)ldk_ecs_component_get(
      editor->editor_camera, LDK_COMPONENT_TYPE_CAMERA);
  if (camera == NULL)
  {
    return false;
  }

  if (camera->projection == LDK_CAMERA_PROJECTION_ORTHOGRAPHIC)
  {
    normal = vec3_make(
        -camera_world.m[8], -camera_world.m[9], -camera_world.m[10]);
  }
  else
  {
    camera_position = vec3_make(
        camera_world.m[12], camera_world.m[13], camera_world.m[14]);
    normal = vec3_sub(origin, camera_position);
  }

  normal_length = vec3_len(normal);
  if (normal_length <= LDK_EDITOR_GIZMO_INTERSECTION_EPSILON)
  {
    return false;
  }

  *out_normal = vec3_div(normal, normal_length);
  return true;
}

static bool s_editor_gizmo_ray_plane_intersect(
    LDKEditorGizmoRay ray, Vec3 plane_point, Vec3 plane_normal,
    Vec3 *out_position)
{
  float denominator;
  float distance;

  if (out_position == NULL)
  {
    return false;
  }

  denominator = vec3_dot(ray.direction, plane_normal);
  if (fabsf(denominator) <= LDK_EDITOR_GIZMO_INTERSECTION_EPSILON)
  {
    return false;
  }

  distance =
      vec3_dot(vec3_sub(plane_point, ray.origin), plane_normal) /
      denominator;
  if (distance < 0.0f)
  {
    return false;
  }

  *out_position = vec3_add(ray.origin, vec3_mul(ray.direction, distance));
  return true;
}

/* Gizmo edits use the same reflected Transform keys as the Inspector.
 * Capture before the first update, but only create the undo entry when the
 * drag ends; no active undo session is held across UI frames. */
static bool s_editor_gizmo_undo_property(
    LDKEditorContext *editor, LDKEditorUndoKey *key,
    LDKFieldType *type, size_t *size, void **value)
{
  u32 offset;

  if (!editor || !key || !type || !size || !value ||
      editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      editor->gizmo.drag_is_instance)
  {
    return false;
  }

  switch (editor->gizmo.drag_mode)
  {
    case LDK_EDITOR_GIZMO_MODE_TRANSLATE:
      offset = offsetof(LDKTransform, local_position);
      *type = LDK_FIELD_VEC3;
      *size = sizeof(Vec3);
      break;
    case LDK_EDITOR_GIZMO_MODE_ROTATE:
      offset = offsetof(LDKTransform, local_rotation);
      *type = LDK_FIELD_QUAT;
      *size = sizeof(Quat);
      break;
    case LDK_EDITOR_GIZMO_MODE_SCALE:
      offset = offsetof(LDKTransform, local_scale);
      *type = LDK_FIELD_VEC3;
      *size = sizeof(Vec3);
      break;
    default:
      return false;
  }

  key->owner = ((u64)editor->gizmo.drag_entity.version << 32) |
      editor->gizmo.drag_entity.index;
  key->property = ((u64)LDK_COMPONENT_TYPE_TRANSFORM << 32) | offset;
  *value = ldki_editor_undo_property_resolve(editor, *key, *type, *size);
  return *value != NULL;
}

static void s_editor_gizmo_undo_capture(LDKEditorContext *editor)
{
  LDKEditorUndoKey key;
  LDKFieldType type;
  size_t size;
  void *value;

  editor->gizmo.drag_undo_valid = false;
  editor->gizmo.drag_undo_changed = false;
  if (editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      editor->gizmo.drag_is_instance)
  {
    return;
  }

  /* Finish any Inspector input before beginning a different interaction. */
  if (ldk_editor_undo_has_active_change(&editor->undo))
  {
    if (!ldk_editor_undo_end_change_resolved(&editor->undo))
    {
      return;
    }
    editor->undo_widget_id = 0;
    editor->undo_end_requested = false;
  }

  if (s_editor_gizmo_undo_property(editor, &key, &type, &size, &value))
  {
    memcpy(&editor->gizmo.drag_undo_initial, value, size);
    editor->gizmo.drag_undo_valid = true;
  }
}

static void s_editor_gizmo_undo_commit(LDKEditorContext *editor)
{
  LDKEditorUndoKey key;
  LDKFieldType type;
  size_t size;
  void *value;
  bool recorded = false;

  if (!editor->gizmo.drag_undo_changed)
  {
    return;
  }
  if (editor->gizmo.drag_undo_valid &&
      !ldk_editor_undo_has_active_change(&editor->undo) &&
      s_editor_gizmo_undo_property(editor, &key, &type, &size, &value))
  {
    if (memcmp(&editor->gizmo.drag_undo_initial, value, size) == 0)
    {
      return; /* Drag returned to its initial pose. */
    }
    if (ldk_editor_undo_begin_change(&editor->undo, key, type,
            &editor->gizmo.drag_undo_initial, size))
    {
      recorded = ldk_editor_undo_end_change(&editor->undo, value);
    }
  }

  if (!recorded)
  {
    /* The change was applied but no restorable snapshot was recorded. */
    ldki_editor_scene_dirty_set(editor, true);
  }
}

static void s_editor_gizmo_drag_end(LDKEditorContext *editor)
{
  if (editor == NULL)
  {
    return;
  }

  s_editor_gizmo_undo_commit(editor);
  editor->gizmo.drag_undo_valid = false;
  editor->gizmo.drag_undo_changed = false;
  editor->gizmo.drag_entity = x_handle_null();
  editor->gizmo.drag_instance = 0;
  editor->gizmo.drag_is_instance = false;
  editor->gizmo.active_axis = LDK_EDITOR_GIZMO_AXIS_NONE;
  editor->gizmo.dragging = false;
}

static bool s_editor_gizmo_rotation_drag_state_get(
    const LDKEditorGizmoTarget *target, Quat *out_world_rotation,
    Quat *out_parent_world_rotation)
{
  if (target == NULL || out_world_rotation == NULL ||
      out_parent_world_rotation == NULL ||
      !s_editor_gizmo_target_world_rotation_get(target, out_world_rotation))
  {
    return false;
  }

  return s_editor_gizmo_target_parent_world_rotation_get(
      target, out_parent_world_rotation);
}

static bool s_editor_gizmo_plane_axes_get(
    LDKEditorGizmoAxis plane, u32 *first, u32 *second, u32 *normal)
{
  switch (plane)
  {
    case LDK_EDITOR_GIZMO_AXIS_XY:
      *first = 0u; *second = 1u; *normal = 2u;
      return true;
    case LDK_EDITOR_GIZMO_AXIS_XZ:
      *first = 0u; *second = 2u; *normal = 1u;
      return true;
    case LDK_EDITOR_GIZMO_AXIS_YZ:
      *first = 1u; *second = 2u; *normal = 0u;
      return true;
    default:
      return false;
  }
}

static bool s_editor_gizmo_plane_screen_hit(LDKUIPoint cursor,
    LDKUIPoint origin, Vec3 const axes[3], float length,
    u32 first, u32 second)
{
  float ax = axes[first].x * length;
  float ay = -axes[first].y * length;
  float bx = axes[second].x * length;
  float by = -axes[second].y * length;
  float det = ax * by - ay * bx;
  float dx = cursor.x - origin.x;
  float dy = cursor.y - origin.y;
  float u;
  float v;

  if (fabsf(det) < length * length * 0.025f)
  {
    return false;
  }

  u = (dx * by - dy * bx) / det;
  v = (ax * dy - ay * dx) / det;
  return u >= 0.22f && u <= 0.48f &&
         v >= 0.22f && v <= 0.48f;
}

static bool s_editor_gizmo_drag_begin(LDKEditorContext *editor,
    const LDKEditorGizmoTarget *target, Vec3 origin, Mat4 orientation,
    Vec3 const axes[3], LDKMouseState const *mouse)
{
  LDKEditorGizmoAxis active_axis;
  LDKEditorGizmoRay ray;
  Vec3 axis;
  Vec3 plane_normal;
  Vec3 hit_position;
  LDKUIPoint cursor;
  u32 axis_index;

  if (editor == NULL || target == NULL || axes == NULL || mouse == NULL ||
      editor->gizmo.hovered_axis == LDK_EDITOR_GIZMO_AXIS_NONE)
  {
    return false;
  }

  active_axis = editor->gizmo.hovered_axis;
  cursor = ldk_pointf((float)mouse->cursor.x, (float)mouse->cursor.y);

  if (active_axis == LDK_EDITOR_GIZMO_AXIS_ALL)
  {
    if (editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_SCALE)
    {
      if (!s_editor_gizmo_target_local_trs_get(
              target, NULL, NULL, &editor->gizmo.drag_initial_scale))
      {
        return false;
      }
    }
    else if (editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_TRANSLATE)
    {
      if (!s_editor_gizmo_scene_ray_get(editor, cursor, &ray) ||
          !s_editor_gizmo_camera_plane_normal_get(
              editor, origin, &plane_normal) ||
          !s_editor_gizmo_ray_plane_intersect(
              ray, origin, plane_normal, &hit_position))
      {
        return false;
      }

      editor->gizmo.drag_initial_hit = hit_position;
      editor->gizmo.drag_plane_normal = plane_normal;
    }
    else
    {
      return false;
    }

    editor->gizmo.drag_orientation = orientation;
    editor->gizmo.drag_entity = target->entity;
    editor->gizmo.drag_instance = target->instance_index;
    editor->gizmo.drag_is_instance = target->instances != NULL;
    editor->gizmo.drag_origin = origin;
    editor->gizmo.drag_initial_cursor = cursor;
    editor->gizmo.drag_world_length =
        LDK_EDITOR_GIZMO_PIXEL_LENGTH;
    editor->gizmo.active_axis = active_axis;
    editor->gizmo.drag_mode = editor->gizmo.mode;
    editor->gizmo.dragging = true;
    return true;
  }

  {
    u32 first, second, normal;
    if (editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_TRANSLATE &&
        s_editor_gizmo_plane_axes_get(
            active_axis, &first, &second, &normal))
    {
      if (!s_editor_gizmo_scene_ray_get(editor, cursor, &ray) ||
          !s_editor_gizmo_ray_plane_intersect(ray, origin,
              vec3_norm(axes[normal]), &hit_position))
      {
        return false;
      }

      editor->gizmo.drag_initial_hit = hit_position;
      editor->gizmo.drag_plane_normal = vec3_norm(axes[normal]);
      editor->gizmo.drag_orientation = orientation;
      editor->gizmo.drag_entity = target->entity;
      editor->gizmo.drag_instance = target->instance_index;
      editor->gizmo.drag_is_instance = target->instances != NULL;
      editor->gizmo.drag_origin = origin;
      editor->gizmo.drag_initial_cursor = cursor;
      editor->gizmo.drag_world_length = LDK_EDITOR_GIZMO_PIXEL_LENGTH;
      editor->gizmo.active_axis = active_axis;
      editor->gizmo.drag_mode = editor->gizmo.mode;
      editor->gizmo.dragging = true;
      return true;
    }
  }

  axis_index = (u32)(active_axis - LDK_EDITOR_GIZMO_AXIS_X);
  if (axis_index >= LDK_EDITOR_GIZMO_AXIS_COUNT)
  {
    return false;
  }

  axis = vec3_norm(axes[axis_index]);
  if (editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_ROTATE)
  {
    Vec3 initial_direction;
    float initial_direction_length;

    if (!s_editor_gizmo_scene_ray_get(editor, cursor, &ray) ||
        !s_editor_gizmo_ray_plane_intersect(
            ray, origin, axis, &hit_position) ||
        !s_editor_gizmo_rotation_drag_state_get(target,
            &editor->gizmo.drag_initial_world_rotation,
            &editor->gizmo.drag_parent_world_rotation))
    {
      return false;
    }

    initial_direction = vec3_sub(hit_position, origin);
    initial_direction_length = vec3_len(initial_direction);
    if (initial_direction_length <=
        LDK_EDITOR_GIZMO_INTERSECTION_EPSILON)
    {
      return false;
    }

    editor->gizmo.drag_orientation = orientation;
    editor->gizmo.drag_entity = target->entity;
    editor->gizmo.drag_instance = target->instance_index;
    editor->gizmo.drag_is_instance = target->instances != NULL;
    editor->gizmo.drag_axis = axis;
    editor->gizmo.drag_origin = origin;
    editor->gizmo.drag_initial_direction =
        vec3_div(initial_direction, initial_direction_length);
    editor->gizmo.drag_plane_normal = axis;
    editor->gizmo.drag_initial_cursor = cursor;
    editor->gizmo.drag_previous_angle = 0.0f;
    editor->gizmo.drag_accumulated_angle = 0.0f;
    editor->gizmo.drag_world_length =
        LDK_EDITOR_GIZMO_PIXEL_LENGTH;
    editor->gizmo.active_axis = active_axis;
    editor->gizmo.drag_mode = editor->gizmo.mode;
    editor->gizmo.dragging = true;
    return true;
  }

  if (!s_editor_gizmo_scene_ray_get(editor, cursor, &ray) ||
      !s_editor_gizmo_drag_plane_normal_get(
          editor, origin, axis, &plane_normal) ||
      !s_editor_gizmo_ray_plane_intersect(
          ray, origin, plane_normal, &hit_position))
  {
    return false;
  }

  if (editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_SCALE &&
      !s_editor_gizmo_target_local_trs_get(
          target, NULL, NULL, &editor->gizmo.drag_initial_scale))
  {
    return false;
  }

  editor->gizmo.drag_orientation = orientation;
  editor->gizmo.drag_entity = target->entity;
  editor->gizmo.drag_instance = target->instance_index;
  editor->gizmo.drag_is_instance = target->instances != NULL;
  editor->gizmo.drag_axis = axis;
  editor->gizmo.drag_origin = origin;
  editor->gizmo.drag_plane_normal = plane_normal;
  editor->gizmo.drag_initial_parameter =
      vec3_dot(vec3_sub(hit_position, origin), axis);
  editor->gizmo.drag_initial_cursor = cursor;
  editor->gizmo.drag_world_length =
      LDK_EDITOR_GIZMO_PIXEL_LENGTH;
  editor->gizmo.active_axis = active_axis;
  editor->gizmo.drag_mode = editor->gizmo.mode;
  editor->gizmo.dragging = true;
  return true;
}

static bool s_editor_gizmo_target_world_position_set(
    const LDKEditorGizmoTarget *target, Vec3 world_position)
{
  if (target == NULL)
  {
    return false;
  }

  if (target->instances == NULL)
  {
    LDKEntity parent = ldk_transform_get_parent(target->entity);
    Vec3 local_position;

    if (x_handle_is_null(parent))
    {
      local_position = world_position;
    }
    else
    {
      Mat4 parent_world;
      Mat4 inverse_parent_world;
      bool inverse_ok;

      if (!ldk_transform_get_world_matrix(parent, &parent_world))
      {
        return false;
      }

      // A TRS hierarchy can produce shear when rotation and non-uniform scale
      // are combined, so the general inverse is required here.
      inverse_parent_world = mat4_inverse_full(parent_world, &inverse_ok);
      if (!inverse_ok)
      {
        return false;
      }

      local_position = mat4_mul_point(inverse_parent_world, world_position);
    }

    return ldk_transform_set_local_position(target->entity, local_position) &&
           ldk_scenegraph_update_entity(target->entity);
  }

  if (target->instances->instances == NULL ||
      target->instance_index >= target->instances->instance_count)
  {
    return false;
  }

  Mat4 owner_world;
  bool inverse_ok;
  if (!ldk_transform_get_world_matrix(target->entity, &owner_world))
  {
    return false;
  }

  Mat4 inverse_owner_world = mat4_inverse_full(owner_world, &inverse_ok);
  if (!inverse_ok)
  {
    return false;
  }

  Vec3 local_position =
      mat4_mul_point(inverse_owner_world, world_position);
  Vec3 local_scale;
  Quat local_rotation;
  if (!s_editor_gizmo_target_local_trs_get(
          target, NULL, &local_rotation, &local_scale))
  {
    return false;
  }
  target->instances->instances[target->instance_index] =
      mat4_compose(local_position, local_rotation, local_scale);
  return true;
}

static bool s_editor_gizmo_target_local_scale_set(
    const LDKEditorGizmoTarget *target, Vec3 local_scale)
{
  if (target == NULL)
  {
    return false;
  }

  if (target->instances == NULL)
  {
    return ldk_transform_set_local_scale(target->entity, local_scale) &&
           ldk_scenegraph_update_entity(target->entity);
  }

  Vec3 local_position;
  Quat local_rotation;
  if (!s_editor_gizmo_target_local_trs_get(
          target, &local_position, &local_rotation, NULL))
  {
    return false;
  }

  target->instances->instances[target->instance_index] =
      mat4_compose(local_position, local_rotation, local_scale);
  return true;
}

static bool s_editor_gizmo_target_local_rotation_set(
    const LDKEditorGizmoTarget *target, Quat local_rotation)
{
  if (target == NULL)
  {
    return false;
  }

  local_rotation = quat_norm(local_rotation);
  if (target->instances == NULL)
  {
    return ldk_transform_set_local_rotation(
               target->entity, local_rotation) &&
           ldk_scenegraph_update_entity(target->entity);
  }

  Vec3 local_position;
  Vec3 local_scale;
  if (!s_editor_gizmo_target_local_trs_get(
          target, &local_position, NULL, &local_scale))
  {
    return false;
  }

  target->instances->instances[target->instance_index] =
      mat4_compose(local_position, local_rotation, local_scale);
  return true;
}

static bool s_editor_gizmo_world_to_scene(
    LDKEditorContext *editor, Mat4 view_projection,
    Vec3 world_position, LDKUIPoint *out_position)
{
  LDKUIRect const *rect;
  float clip_x;
  float clip_y;
  float clip_w;

  if (editor == NULL || out_position == NULL)
  {
    return false;
  }

  rect = &editor->gizmo.scene_view_rect;
  if (rect->w <= 0.0f || rect->h <= 0.0f)
  {
    return false;
  }

  clip_x = view_projection.m[0] * world_position.x +
           view_projection.m[4] * world_position.y +
           view_projection.m[8] * world_position.z +
           view_projection.m[12];
  clip_y = view_projection.m[1] * world_position.x +
           view_projection.m[5] * world_position.y +
           view_projection.m[9] * world_position.z +
           view_projection.m[13];
  clip_w = view_projection.m[3] * world_position.x +
           view_projection.m[7] * world_position.y +
           view_projection.m[11] * world_position.z +
           view_projection.m[15];

  if (clip_w <= 0.0f)
  {
    return false;
  }

  clip_x /= clip_w;
  clip_y /= clip_w;
  out_position->x = rect->x + (clip_x + 1.0f) * 0.5f * rect->w;
  out_position->y = rect->y + (1.0f - clip_y) * 0.5f * rect->h;
  return true;
}

typedef struct LDKEditorComponentIconRule
{
  u32 component_type;
  LDKEditorIcon icon;
} LDKEditorComponentIconRule;

/* First matching component wins. Extend this table for lights and other
 * components without changing projection, drawing or selection behavior. */
static const LDKEditorComponentIconRule s_component_icon_rules[] = {
    {LDK_COMPONENT_TYPE_CAMERA, LDK_EDITOR_ICON_GIZMO_CAMERA},
    {LDK_COMPONENT_TYPE_POINT_LIGHT, LDK_EDITOR_ICON_LIGHT_POINT},
    {LDK_COMPONENT_TYPE_SPOT_LIGHT, LDK_EDITOR_ICON_LIGHT_SPOT},
    {LDK_COMPONENT_TYPE_DIRECTIONAL_LIGHT, LDK_EDITOR_ICON_LIGHT_DIRECTIONAL},
    {LDK_COMPONENT_TYPE_PARTICLE_EMITTER, LDK_EDITOR_ICON_PARTICLE},
    {LDK_COMPONENT_TYPE_AUDIO_SOURCE, LDK_EDITOR_ICON_AUDIO},
};

typedef struct LDKEditorComponentIconContext
{
  LDKEditorContext *editor;
  Mat4 view_projection;
  LDKUIPoint cursor;
  LDKEntity hit;
  float hit_depth;
  LDKUIRect hit_rect;
  LDKUIIcon hit_icon;
  bool interactive;
} LDKEditorComponentIconContext;

static bool s_editor_component_icon_draw(LDKEntity entity, void *user)
{
  LDKEditorComponentIconContext *context = user;
  LDKEditorContext *editor = context->editor;
  LDKECS *ecs = ldk_module_get(LDK_MODULE_ECS);
  if (ldk_entity_internal_flags_has(
          &ecs->entity, entity, LDK_ENTITY_INTERNAL_EDITOR))
    return true;

  const LDKEditorComponentIconRule *rule = NULL;
  for (u32 i = 0; i < sizeof(s_component_icon_rules) /
                            sizeof(s_component_icon_rules[0]); ++i)
  {
    if (ldk_ecs_component_get(entity, s_component_icon_rules[i].component_type))
    {
      rule = &s_component_icon_rules[i];
      break;
    }
  }
  Mat4 world;
  if (!rule || !ldk_transform_get_world_matrix(entity, &world))
    return true;
  Vec3 position = vec3_make(world.m[12], world.m[13], world.m[14]);
  Mat4 vp = context->view_projection;
  float w = vp.m[3] * position.x + vp.m[7] * position.y +
      vp.m[11] * position.z + vp.m[15];
  float z = vp.m[2] * position.x + vp.m[6] * position.y +
      vp.m[10] * position.z + vp.m[14];
  /* Reject points behind the camera and outside its near/far planes. */
  if (!isfinite(w) || !isfinite(z) || w <= 0.0f || z < -w || z > w)
    return true;
  LDKUIPoint screen;
  if (!s_editor_gizmo_world_to_scene(editor, vp, position, &screen) ||
      !isfinite(screen.x) || !isfinite(screen.y))
    return true;

  const float size = 64.0f;
  LDKUIRect rect = {screen.x - size * 0.5f, screen.y - size * 0.5f, size, size};
  LDKUIContext *ui = &editor->ui;
  LDKUIRect visible = ldk_rectf_intersect(&rect, &ui->clip_rect);
  if (visible.w <= 0.0f || visible.h <= 0.0f)
    return true;
  LDKUIIcon icon = {0};
  icon.size = ldk_sizef(size, size);
  icon.texture = ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.uv = ldk_editor_icon_rects[rule->icon];
  icon.color = ldki_editor_entity_equal(editor->selected_entity, entity)
      ? editor->selection_color_1 : 0xFFFFFFFFu;
  /* UI composition over the scene image gives camera-facing icons with no
   * scene depth test, at a constant screen size. */
  ldk_ui_widget_icon_label(ui, 0, icon, "", rect);
  if (context->interactive && z / w < context->hit_depth &&
      ldk_rectf_contains(&visible, context->cursor.x, context->cursor.y))
  {
    context->hit = entity;
    context->hit_depth = z / w;
    context->hit_rect = rect;
    context->hit_icon = icon;
  }
  return true;
}

bool ldki_editor_component_icons_show(
    LDKEditorContext *editor, LDKEntity *out_hovered)
{
  if (out_hovered)
    *out_hovered = x_handle_null();
  if (!editor || !editor->renderer || !ldk_module_get(LDK_MODULE_ECS))
    return false;
  LDKUIContext *ui = &editor->ui;
  Mat4 view, projection;
  LDKUIRect scene = editor->gizmo.scene_view_rect;
  if (scene.w <= 0.0f || scene.h <= 0.0f ||
      !ldk_camera_get_view_matrix(editor->editor_camera, &view) ||
      !ldk_camera_get_projection_matrix(
          editor->editor_camera, scene.w / scene.h, &projection))
    return false;
  LDKEditorComponentIconContext context = {0};
  context.editor = editor;
  context.view_projection = mat4_mul(projection, view);
  context.hit = x_handle_null();
  context.hit_depth = 2.0f;
  context.interactive = ui->mouse && ui->current_window &&
      ui->hovered_window_id == ui->current_window->id &&
      ui->hot_id == 0 && !editor->gizmo.dragging &&
      editor->gizmo.mode != LDK_EDITOR_GIZMO_MODE_PAN &&
      !editor->camera_controller.pan_block_pick &&
      editor->gizmo.hovered_axis == LDK_EDITOR_GIZMO_AXIS_NONE;
  if (ui->mouse)
  {
    LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
    context.cursor = ldk_pointf((float)cursor.x, (float)cursor.y);
  }
  LDKUIRect previous_clip = ui->clip_rect;
  ui->clip_rect = ldk_rectf_intersect(&previous_clip, &scene);
  ldk_ecs_entity_foreach(s_editor_component_icon_draw, &context);
  bool hovered = !x_handle_is_null(context.hit);
  if (hovered)
  {
    /* In overlapping hit regions the nearest icon is drawn last and selected. */
    context.hit_icon.color = editor->selection_color_1;
    ldk_ui_widget_icon_label(ui, 0, context.hit_icon, "", context.hit_rect);
    editor->gizmo.hovered_axis = LDK_EDITOR_GIZMO_AXIS_NONE;
    if (out_hovered)
      *out_hovered = context.hit;
  }
  ui->clip_rect = previous_clip;
  return hovered;
}

static float s_editor_gizmo_point_segment_distance(LDKUIPoint point,
    LDKUIPoint segment_start, LDKUIPoint segment_end)
{
  float segment_x = segment_end.x - segment_start.x;
  float segment_y = segment_end.y - segment_start.y;
  float point_x = point.x - segment_start.x;
  float point_y = point.y - segment_start.y;
  float segment_length_squared =
      segment_x * segment_x + segment_y * segment_y;
  float segment_t = 0.0f;

  if (segment_length_squared > 0.0f)
  {
    segment_t = (point_x * segment_x + point_y * segment_y) /
                segment_length_squared;
    segment_t = float_clamp(segment_t, 0.0f, 1.0f);
  }

  float closest_x = segment_start.x + segment_x * segment_t;
  float closest_y = segment_start.y + segment_y * segment_t;
  float distance_x = point.x - closest_x;
  float distance_y = point.y - closest_y;
  return sqrtf(distance_x * distance_x + distance_y * distance_y);
}

static float s_editor_gizmo_point_distance(
    LDKUIPoint a, LDKUIPoint b)
{
  float x = a.x - b.x;
  float y = a.y - b.y;
  return sqrtf(x * x + y * y);
}

/* Hit-test the exact orthographic arc in UI pixel coordinates. */
static bool s_editor_gizmo_rotation_ring_distance_get(
    Mat4 screen_orientation, LDKUIPoint ui_origin, u32 axis,
    float radius, LDKUIPoint cursor, float *out_distance)
{
  float best_distance = LDK_EDITOR_GIZMO_PICK_RADIUS;
  float center_radius = radius *
      (1.0f + LDK_EDITOR_GIZMO_ROTATION_RING_INNER_RADIUS) * 0.5f;
  Mat4 ring_orientation;

  if (out_distance == NULL || axis >= LDK_EDITOR_GIZMO_AXIS_COUNT)
  {
    return false;
  }

  ring_orientation =
      s_editor_gizmo_rotation_ring_orientation(screen_orientation, axis);
  for (u32 segment = 0; segment < LDK_EDITOR_GIZMO_ROTATION_RING_SEGMENTS;
       ++segment)
  {
    float a = 2.0f * LDK_EDITOR_GIZMO_PI * (float)segment /
        (float)LDK_EDITOR_GIZMO_ROTATION_RING_SEGMENTS;
    float b = 2.0f * LDK_EDITOR_GIZMO_PI * (float)(segment + 1u) /
        (float)LDK_EDITOR_GIZMO_ROTATION_RING_SEGMENTS;
    Vec3 pa = mat4_mul_dir(ring_orientation,
        s_editor_gizmo_rotation_ring_direction(a));
    Vec3 pb = mat4_mul_dir(ring_orientation,
        s_editor_gizmo_rotation_ring_direction(b));
    LDKUIPoint start = ldk_pointf(
        ui_origin.x + pa.x * center_radius,
        ui_origin.y - pa.y * center_radius);
    LDKUIPoint end = ldk_pointf(
        ui_origin.x + pb.x * center_radius,
        ui_origin.y - pb.y * center_radius);
    float distance =
        s_editor_gizmo_point_segment_distance(cursor, start, end);
    if (distance < best_distance)
    {
      best_distance = distance;
    }
  }
  *out_distance = best_distance;
  return true;
}

void ldki_editor_gizmo_begin_ui_frame(LDKEditorContext *editor)
{
  if (editor != NULL)
  {
    editor->gizmo.scene_view_visible = false;
    editor->gizmo.hovered_axis = editor->gizmo.dragging
                                     ? editor->gizmo.active_axis
                                     : LDK_EDITOR_GIZMO_AXIS_NONE;
  }
}

void ldki_editor_gizmo_scene_view_set(
    LDKEditorContext *editor, LDKUIRect scene_view_rect)
{
  if (editor == NULL)
  {
    return;
  }

  editor->gizmo.scene_view_rect = scene_view_rect;
  editor->gizmo.scene_view_visible =
      scene_view_rect.w > 0.0f && scene_view_rect.h > 0.0f;
}

static bool s_editor_gizmo_target_matches_drag(
    const LDKEditorContext *editor, const LDKEditorGizmoTarget *target)
{
  if (editor == NULL || target == NULL ||
      !ldki_editor_entity_equal(target->entity, editor->gizmo.drag_entity) ||
      (target->instances != NULL) != editor->gizmo.drag_is_instance)
  {
    return false;
  }

  return !editor->gizmo.drag_is_instance ||
         target->instance_index == editor->gizmo.drag_instance;
}

void ldki_editor_gizmo_hover_update(LDKEditorContext *editor)
{
  if (editor && editor->terrain_editor.enabled) return;

  LDKECS *ecs;
  LDKMouseState mouse;
  LDKEditorGizmoTarget target;
  Mat4 target_world;
  Mat4 orientation;
  Mat4 screen_orientation;
  Vec3 axes[LDK_EDITOR_GIZMO_AXIS_COUNT];
  Vec3 screen_axes[LDK_EDITOR_GIZMO_AXIS_COUNT];
  Vec3 origin;
  LDKUIPoint cursor;
  LDKUIPoint origin_screen;
  LDKEditorGizmoMode mode;
  float length;
  float best_distance;

  if (editor == NULL)
  {
    return;
  }

  if (editor->gizmo.dragging)
  {
    editor->gizmo.hovered_axis = editor->gizmo.active_axis;
    return;
  }

  editor->gizmo.hovered_axis = LDK_EDITOR_GIZMO_AXIS_NONE;
  if (editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_PAN ||
      editor->camera_controller.pan_block_pick ||
      !editor->gizmo.scene_view_visible || editor->renderer == NULL)
  {
    return;
  }

  ldki_editor_mouse_state_get(editor, &mouse);
  if (!s_editor_gizmo_rect_contains(&editor->gizmo.scene_view_rect,
          (float)mouse.cursor.x, (float)mouse.cursor.y))
  {
    return;
  }

  ecs = ldk_module_get(LDK_MODULE_ECS);
  if (ecs == NULL || !s_editor_gizmo_target_get(editor, ecs, &target) ||
      !s_editor_gizmo_target_world_get(&target, &target_world))
  {
    return;
  }

  origin = vec3_make(
      target_world.m[12], target_world.m[13], target_world.m[14]);
  if (!s_editor_gizmo_orientation_get(
          editor, &target, &orientation, axes))
  {
    return;
  }

  // Picking uses camera-space directions, but dragging must preserve the
  // original world-space orientation and axes. Do not overwrite them here.
  length = LDK_EDITOR_GIZMO_PIXEL_LENGTH;
  if (!s_editor_gizmo_screen_transform_get(
          editor, origin, orientation, NULL, &screen_orientation,
          &origin_screen))
  {
    return;
  }
  s_editor_gizmo_axes_from_orientation(screen_orientation, screen_axes);

  cursor = ldk_pointf((float)mouse.cursor.x, (float)mouse.cursor.y);
  mode = editor->gizmo.mode;
  best_distance = LDK_EDITOR_GIZMO_PICK_RADIUS;

  if (mode == LDK_EDITOR_GIZMO_MODE_ROTATE)
  {
    float radius = length * LDK_EDITOR_GIZMO_ROTATION_RADIUS_SCALE;

    for (u32 axis = 0u; axis < LDK_EDITOR_GIZMO_AXIS_COUNT; ++axis)
    {
      float distance;

      if (s_editor_gizmo_rotation_ring_distance_get(
              screen_orientation, origin_screen, axis, radius,
              cursor, &distance) &&
          distance < best_distance)
      {
        best_distance = distance;
        editor->gizmo.hovered_axis =
            (LDKEditorGizmoAxis)(axis + LDK_EDITOR_GIZMO_AXIS_X);
      }
    }
  }
  else
  {
    if (s_editor_gizmo_point_distance(cursor, origin_screen) <=
        LDK_EDITOR_GIZMO_CENTER_PICK_RADIUS)
    {
      editor->gizmo.hovered_axis = LDK_EDITOR_GIZMO_AXIS_ALL;
    }

    if (mode == LDK_EDITOR_GIZMO_MODE_TRANSLATE &&
        editor->gizmo.hovered_axis == LDK_EDITOR_GIZMO_AXIS_NONE)
    {
      for (u32 plane = 0u; plane < 3u; ++plane)
      {
        LDKEditorGizmoAxis plane_axis =
            (LDKEditorGizmoAxis)(LDK_EDITOR_GIZMO_AXIS_XY + plane);
        u32 first, second, normal;
        if (s_editor_gizmo_plane_axes_get(
                plane_axis, &first, &second, &normal) &&
            s_editor_gizmo_plane_screen_hit(cursor, origin_screen,
                screen_axes, length, first, second))
        {
          editor->gizmo.hovered_axis = plane_axis;
          break;
        }
      }
    }

    if (editor->gizmo.hovered_axis == LDK_EDITOR_GIZMO_AXIS_NONE)
    {
      for (u32 axis = 0; axis < LDK_EDITOR_GIZMO_AXIS_COUNT; ++axis)
      {
        LDKUIPoint end_screen = ldk_pointf(
            origin_screen.x + screen_axes[axis].x * length,
            origin_screen.y - screen_axes[axis].y * length);

        float distance = s_editor_gizmo_point_segment_distance(
            cursor, origin_screen, end_screen);

        if (distance < best_distance)
        {
          best_distance = distance;
          editor->gizmo.hovered_axis =
              (LDKEditorGizmoAxis)(axis + LDK_EDITOR_GIZMO_AXIS_X);
        }
      }
    }
  }

  if (editor->gizmo.hovered_axis != LDK_EDITOR_GIZMO_AXIS_NONE &&
      ldk_os_mouse_button_down(&mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    if (s_editor_gizmo_drag_begin(
            editor, &target, origin, orientation, axes, &mouse))
    {
      s_editor_gizmo_undo_capture(editor);
    }
  }
}

static bool s_editor_gizmo_drag_parameter_get(
    LDKEditorContext *editor, LDKMouseState const *mouse,
    float *out_parameter)
{
  LDKEditorGizmoRay ray;
  Vec3 hit_position;

  if (editor == NULL || mouse == NULL || out_parameter == NULL ||
      !s_editor_gizmo_scene_ray_get(editor,
          ldk_pointf((float)mouse->cursor.x, (float)mouse->cursor.y), &ray) ||
      !s_editor_gizmo_ray_plane_intersect(ray, editor->gizmo.drag_origin,
          editor->gizmo.drag_plane_normal, &hit_position))
  {
    return false;
  }

  *out_parameter = vec3_dot(
      vec3_sub(hit_position, editor->gizmo.drag_origin),
      editor->gizmo.drag_axis);
  return true;
}

static bool s_editor_gizmo_translate_drag_update(
    LDKEditorContext *editor, const LDKEditorGizmoTarget *target,
    LDKMouseState const *mouse)
{
  LDKEditorGizmoRay ray;
  Vec3 hit_position;
  float current_parameter;
  float translation;
  Vec3 world_position;

  if (editor == NULL || target == NULL || mouse == NULL)
  {
    return false;
  }

  if (editor->gizmo.active_axis == LDK_EDITOR_GIZMO_AXIS_ALL ||
      (editor->gizmo.active_axis >= LDK_EDITOR_GIZMO_AXIS_XY &&
       editor->gizmo.active_axis <= LDK_EDITOR_GIZMO_AXIS_YZ))
  {
    if (!s_editor_gizmo_scene_ray_get(editor,
            ldk_pointf(
                (float)mouse->cursor.x, (float)mouse->cursor.y), &ray) ||
        !s_editor_gizmo_ray_plane_intersect(ray,
            editor->gizmo.drag_origin, editor->gizmo.drag_plane_normal,
            &hit_position))
    {
      return true;
    }

    world_position = vec3_add(editor->gizmo.drag_origin,
        vec3_sub(hit_position, editor->gizmo.drag_initial_hit));
    return s_editor_gizmo_target_world_position_set(
        target, world_position);
  }

  if (!s_editor_gizmo_drag_parameter_get(
          editor, mouse, &current_parameter))
  {
    return true;
  }

  translation = current_parameter - editor->gizmo.drag_initial_parameter;
  world_position = vec3_add(editor->gizmo.drag_origin,
      vec3_mul(editor->gizmo.drag_axis, translation));
  return s_editor_gizmo_target_world_position_set(target, world_position);
}

static bool s_editor_gizmo_scale_drag_update(LDKEditorContext *editor,
    const LDKEditorGizmoTarget *target, LDKMouseState const *mouse)
{
  LDKEditorGizmoAxis axis;
  Vec3 local_scale;
  float factor;

  if (editor == NULL || target == NULL || mouse == NULL)
  {
    return false;
  }

  axis = editor->gizmo.active_axis;
  if (axis != LDK_EDITOR_GIZMO_AXIS_X &&
      axis != LDK_EDITOR_GIZMO_AXIS_Y &&
      axis != LDK_EDITOR_GIZMO_AXIS_Z &&
      axis != LDK_EDITOR_GIZMO_AXIS_ALL)
  {
    return false;
  }

  if (axis == LDK_EDITOR_GIZMO_AXIS_ALL)
  {
    float delta_x =
        (float)mouse->cursor.x - editor->gizmo.drag_initial_cursor.x;
    float delta_y =
        editor->gizmo.drag_initial_cursor.y - (float)mouse->cursor.y;
    factor = 1.0f +
             (delta_x + delta_y) /
                 (LDK_EDITOR_GIZMO_PIXEL_LENGTH * 2.0f);
  }
  else
  {
    float current_parameter;

    if (fabsf(editor->gizmo.drag_initial_parameter) <=
            LDK_EDITOR_GIZMO_INTERSECTION_EPSILON ||
        !s_editor_gizmo_drag_parameter_get(
            editor, mouse, &current_parameter))
    {
      return true;
    }

    // Both parameters are signed distances from the gizmo origin along the
    // active axis. Their ratio is 1 at drag start, 0 at the origin and
    // negative immediately after the cursor crosses the origin. Using the
    // full gizmo length here would move the zero point whenever the user
    // grabbed the bar anywhere other than its endpoint.
    factor = current_parameter / editor->gizmo.drag_initial_parameter;
  }

  local_scale = editor->gizmo.drag_initial_scale;

  if (axis == LDK_EDITOR_GIZMO_AXIS_X ||
      axis == LDK_EDITOR_GIZMO_AXIS_ALL)
  {
    local_scale.x *= factor;
  }
  if (axis == LDK_EDITOR_GIZMO_AXIS_Y ||
      axis == LDK_EDITOR_GIZMO_AXIS_ALL)
  {
    local_scale.y *= factor;
  }
  if (axis == LDK_EDITOR_GIZMO_AXIS_Z ||
      axis == LDK_EDITOR_GIZMO_AXIS_ALL)
  {
    local_scale.z *= factor;
  }

  return s_editor_gizmo_target_local_scale_set(target, local_scale);
}

static bool s_editor_gizmo_rotation_drag_update(LDKEditorContext *editor,
    const LDKEditorGizmoTarget *target, LDKMouseState const *mouse)
{
  LDKEditorGizmoRay ray;
  Vec3 hit_position;
  Vec3 current_direction;
  Vec3 cross;
  Quat delta_rotation;
  Quat world_rotation;
  Quat local_rotation;
  float current_direction_length;
  float current_angle;
  float angle_delta;

  if (editor == NULL || target == NULL || mouse == NULL ||
      !s_editor_gizmo_scene_ray_get(editor,
          ldk_pointf((float)mouse->cursor.x,
              (float)mouse->cursor.y),
          &ray) ||
      !s_editor_gizmo_ray_plane_intersect(ray,
          editor->gizmo.drag_origin, editor->gizmo.drag_plane_normal,
          &hit_position))
  {
    return true;
  }

  current_direction =
      vec3_sub(hit_position, editor->gizmo.drag_origin);
  current_direction_length = vec3_len(current_direction);
  if (current_direction_length <= LDK_EDITOR_GIZMO_INTERSECTION_EPSILON)
  {
    return true;
  }

  current_direction =
      vec3_div(current_direction, current_direction_length);
  cross = vec3_cross(
      editor->gizmo.drag_initial_direction, current_direction);
  current_angle = atan2f(
      vec3_dot(editor->gizmo.drag_axis, cross),
      vec3_dot(editor->gizmo.drag_initial_direction, current_direction));
  angle_delta = current_angle - editor->gizmo.drag_previous_angle;

  if (angle_delta > LDK_EDITOR_GIZMO_PI)
  {
    angle_delta -= LDK_EDITOR_GIZMO_PI * 2.0f;
  }
  else if (angle_delta < -LDK_EDITOR_GIZMO_PI)
  {
    angle_delta += LDK_EDITOR_GIZMO_PI * 2.0f;
  }

  editor->gizmo.drag_accumulated_angle += angle_delta;
  editor->gizmo.drag_previous_angle = current_angle;

  delta_rotation = quat_axis_angle(editor->gizmo.drag_axis,
      editor->gizmo.drag_accumulated_angle);
  world_rotation = quat_norm(quat_mul(delta_rotation,
      editor->gizmo.drag_initial_world_rotation));
  local_rotation = quat_norm(quat_mul(
      quat_inverse(editor->gizmo.drag_parent_world_rotation),
      world_rotation));

  return s_editor_gizmo_target_local_rotation_set(target, local_rotation);
}

void ldki_editor_gizmo_update(LDKEditorContext *editor)
{
  LDKECS *ecs;
  LDKEditorGizmoTarget target;
  LDKMouseState mouse;
  bool update_ok;
  bool released;
  Vec3 initial_position = {0};
  Vec3 initial_scale = {0};
  Quat initial_rotation = {0};
  Vec3 final_position = {0};
  Vec3 final_scale = {0};
  Quat final_rotation = {0};
  bool has_initial;

  if (editor == NULL)
  {
    return;
  }

  /* Keep ownership of this MouseUP for the rest of the frame. */
  editor->gizmo.drag_block_pick = editor->gizmo.dragging;

  if (!editor->gizmo.dragging)
  {
    return;
  }

  ldki_editor_mouse_state_get(editor, &mouse);
  released = ldk_os_mouse_button_up(&mouse, LDK_MOUSE_BUTTON_LEFT);
  if (!released &&
      !ldk_os_mouse_button_is_pressed(&mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    s_editor_gizmo_drag_end(editor);
    return;
  }

  ecs = ldk_module_get(LDK_MODULE_ECS);
  if (ecs == NULL || !editor->gizmo.scene_view_visible ||
      !s_editor_gizmo_target_get(editor, ecs, &target) ||
      !ldk_entity_is_alive(&ecs->entity, target.entity) ||
      !s_editor_gizmo_target_matches_drag(editor, &target))
  {
    s_editor_gizmo_drag_end(editor);
    return;
  }

  has_initial = s_editor_gizmo_target_local_trs_get(
      &target, &initial_position, &initial_rotation, &initial_scale);

  if (editor->gizmo.drag_mode == LDK_EDITOR_GIZMO_MODE_TRANSLATE)
  {
    update_ok =
        s_editor_gizmo_translate_drag_update(editor, &target, &mouse);
  }
  else if (editor->gizmo.drag_mode == LDK_EDITOR_GIZMO_MODE_ROTATE)
  {
    update_ok =
        s_editor_gizmo_rotation_drag_update(editor, &target, &mouse);
  }
  else if (editor->gizmo.drag_mode == LDK_EDITOR_GIZMO_MODE_SCALE)
  {
    update_ok = s_editor_gizmo_scale_drag_update(editor, &target, &mouse);
  }
  else
  {
    update_ok = false;
  }

  if (!update_ok)
  {
    s_editor_gizmo_drag_end(editor);
    return;
  }

  if (has_initial && s_editor_gizmo_target_local_trs_get(&target,
          &final_position, &final_rotation, &final_scale) &&
      (memcmp(&initial_position, &final_position, sizeof(Vec3)) != 0 ||
          memcmp(&initial_rotation, &final_rotation, sizeof(Quat)) != 0 ||
          memcmp(&initial_scale, &final_scale, sizeof(Vec3)) != 0))
  {
    editor->gizmo.drag_undo_changed = true;
    if (!editor->gizmo.drag_undo_valid)
    {
      ldki_editor_scene_dirty_set(editor, true);
    }
  }

  if (released)
  {
    s_editor_gizmo_drag_end(editor);
  }
}

static void s_editor_gizmo_rotation_submit(LDKEditorContext *editor,
    Vec3 origin, Mat4 orientation, float length)
{
  if (editor == NULL)
  {
    return;
  }

  float radius = length * LDK_EDITOR_GIZMO_ROTATION_RADIUS_SCALE;

  for (u32 axis = 0u; axis < LDK_EDITOR_GIZMO_AXIS_COUNT; ++axis)
  {
    bool highlighted =
        editor->gizmo.hovered_axis ==
        (LDKEditorGizmoAxis)(axis + LDK_EDITOR_GIZMO_AXIS_X);
    LDKResourceMesh arc_mesh = highlighted
        ? editor->gizmo.rotation_arc_highlight_meshes[axis]
        : editor->gizmo.rotation_arc_meshes[axis];
    Mat4 ring_orientation =
        s_editor_gizmo_rotation_ring_orientation(orientation, axis);

    ldk_renderer_submit_orthographic_overlay_mesh_to_view(
        editor->renderer, editor->scene_view, arc_mesh,
        ldk_renderer_material_default_get(editor->renderer),
        s_editor_gizmo_part_world(origin, ring_orientation,
            vec3_make(radius, radius, radius)));
  }
}

static void s_editor_spot_volume_draw(const LDKDebugDraw *draw,
    Vec3 origin, Vec3 direction, float range, float angle)
{
  // Range in the lighting shader is radial, not distance along the axis.
  float height = fmaxf(0.0f, range * cosf(angle));
  float radius = range * sinf(angle);
  ldk_debug_draw_cone(draw, origin, direction, height, radius, 32);
  Vec3 reference = fabsf(direction.y) < 0.9f
      ? vec3_make(0, 1, 0) : vec3_make(1, 0, 0);
  Vec3 axes[2];
  axes[0] = vec3_norm(vec3_cross(reference, direction));
  axes[1] = vec3_cross(direction, axes[0]);
  // Two meridian arcs show the curved range boundary beyond the cone rim.
  for (u32 axis = 0; axis < 2; ++axis)
  {
    Vec3 previous = vec3_add(origin,
        vec3_add(vec3_mul(direction, height), vec3_mul(axes[axis], -radius)));
    for (u32 i = 1; i <= 16; ++i)
    {
      float a = -angle + 2.0f * angle * (float)i / 16.0f;
      Vec3 next = vec3_add(origin, vec3_add(
          vec3_mul(direction, range * cosf(a)),
          vec3_mul(axes[axis], range * sinf(a))));
      ldk_debug_draw_line(draw, previous, next);
      previous = next;
    }
  }
}

static rgba32 s_editor_color_rgb_lerp(rgba32 a, rgba32 b, float t)
{
  u32 ar;
  u32 ag;
  u32 ab;
  u32 br;
  u32 bg;
  u32 bb;
  u32 r;
  u32 g;
  u32 blue;

  t = float_clamp(t, 0.0f, 1.0f);
  ar = (a >> 24) & 0xffu;
  ag = (a >> 16) & 0xffu;
  ab = (a >> 8) & 0xffu;
  br = (b >> 24) & 0xffu;
  bg = (b >> 16) & 0xffu;
  bb = (b >> 8) & 0xffu;

  r = (u32)((float)ar + ((float)br - (float)ar) * t + 0.5f);
  g = (u32)((float)ag + ((float)bg - (float)ag) * t + 0.5f);
  blue = (u32)((float)ab + ((float)bb - (float)ab) * t + 0.5f);
  return (r << 24) | (g << 16) | (blue << 8) | (a & 0xffu);
}

static void s_editor_selected_mesh_draw(LDKEditorContext *editor,
    const LDKEditorGizmoTarget *target, Mat4 world)
{
  if (!editor || !target || !editor->renderer)
  {
    return;
  }

  const LDKMeshSource *source = target->instances
      ? &target->instances->source
      : ldk_ecs_component_get(
            target->entity, LDK_COMPONENT_TYPE_MESH_SOURCE);
  if (!source ||
      !ldk_renderer_mesh_is_valid(editor->renderer, source->renderer_mesh))
  {
    return;
  }

  rgba32 color = editor->selection_color_1;
  if (editor->selection_pulse_seconds > 0.0f)
  {
    float phase = editor->renderer->animation_time_seconds *
        (LDK_EDITOR_GIZMO_PI * 2.0f / editor->selection_pulse_seconds);
    float pulse = 0.5f - 0.5f * cosf(phase);
    color = s_editor_color_rgb_lerp(
        editor->selection_color_1, editor->selection_color_2, pulse);
  }

  u32 flags = source->billboard
      ? LDK_RENDERER_MESH_SUBMIT_FLAG_BILLBOARD
      : LDK_RENDERER_MESH_SUBMIT_FLAG_NONE;
  ldk_renderer_submit_wireframe_mesh_to_view(editor->renderer,
      editor->scene_view, source->renderer_mesh, world, color,
      LDK_EDITOR_SELECTION_LINE_WIDTH_BASE * editor->selection_line_width,
      flags);
}

static rgba32 s_editor_color_rgb_scale(rgba32 color, float scale)
{
  u32 r;
  u32 g;
  u32 b;

  scale = float_clamp(scale, 0.0f, 1.0f);
  r = (u32)((float)((color >> 24) & 0xffu) * scale + 0.5f);
  g = (u32)((float)((color >> 16) & 0xffu) * scale + 0.5f);
  b = (u32)((float)((color >> 8) & 0xffu) * scale + 0.5f);
  return (r << 24) | (g << 16) | (b << 8) | (color & 0xffu);
}

static void s_editor_selected_component_draw(LDKEditorContext *editor,
    LDKEntity selected, Mat4 world)
{
  LDKDebugDraw draw = ldk_debug_draw_make(editor->renderer, editor->scene_view);
  draw.thickness *= editor->debug_line_width;
  draw.color = editor->debug_color;
  Vec3 origin = vec3_make(world.m[12], world.m[13], world.m[14]);
  const LDKOcclusionRevealComponent *reveal =
      ldk_ecs_component_get(selected, LDK_COMPONENT_TYPE_OCCLUSION_REVEAL);
  if (reveal && isfinite(reveal->radius) && reveal->radius > 0.0f)
  {
    Vec3 center = mat4_mul_point(world, reveal->offset);
    if (isfinite(center.x) && isfinite(center.y) && isfinite(center.z))
    {
      draw.color = reveal->enabled && ldk_ecs_component_is_enabled(selected,
          LDK_COMPONENT_TYPE_OCCLUSION_REVEAL) ? editor->debug_color : 0x808080ffu;
      ldk_debug_draw_sphere(&draw, center, reveal->radius, 32);
      if (isfinite(reveal->feather) && reveal->feather > 0.0f &&
          isfinite(reveal->radius + reveal->feather))
      {
        draw.color = s_editor_color_rgb_scale(draw.color, 0.65f);
        ldk_debug_draw_sphere(&draw, center, reveal->radius + reveal->feather, 32);
      }
      draw.color = editor->debug_color;
    }
  }
  const LDKPointLight *point =
      ldk_ecs_component_get(selected, LDK_COMPONENT_TYPE_POINT_LIGHT);
  const LDKSpotLight *spot =
      ldk_ecs_component_get(selected, LDK_COMPONENT_TYPE_SPOT_LIGHT);
  const LDKDirectionalLight *directional =
      ldk_ecs_component_get(selected, LDK_COMPONENT_TYPE_DIRECTIONAL_LIGHT);
  if (point)
  {
    if (!point->enabled)
    {
      draw.color = 0x808080ffu;
    }
    ldk_debug_draw_sphere(&draw, origin, point->range, 32);
  }
  else if (spot || directional)
  {
    Vec3 direction = mat4_mul_dir(world, vec3_make(0, 0, -1));
    float length_squared = vec3_dot(direction, direction);
    if (isfinite(length_squared) && length_squared >= 1e-12f)
    {
      direction = vec3_mul(direction, 1.0f / sqrtf(length_squared));
      if (spot)
      {
        if (!spot->enabled)
        {
          draw.color = 0x808080ffu;
        }
        // Match the renderer's validation of authored light parameters.
        if (isfinite(spot->range) && spot->range > 0.0f &&
            isfinite(spot->inner_angle) && isfinite(spot->outer_angle) &&
            spot->inner_angle >= 0.0f && spot->outer_angle > 0.0f &&
            spot->inner_angle <= spot->outer_angle &&
            spot->outer_angle <= STDXM_PI * 0.5f)
        {
          ldk_debug_draw_arrow(&draw, origin,
              vec3_add(origin, vec3_mul(direction, spot->range)));
          s_editor_spot_volume_draw(&draw, origin, direction,
              spot->range, spot->outer_angle);
          if (spot->inner_angle != spot->outer_angle)
          {
            draw.color = spot->enabled
                ? s_editor_color_rgb_scale(editor->debug_color, 0.7f)
                : 0x606060ffu;
            s_editor_spot_volume_draw(&draw, origin, direction,
                spot->range, spot->inner_angle);
          }
        }
      }
      else
      {
        if (!directional->enabled)
        {
          draw.color = 0x808080ffu;
        }
        ldk_debug_draw_arrow(&draw, origin,
            vec3_add(origin, vec3_mul(direction, 2.0f)));
      }
    }
  }

  const LDKCamera *camera =
      ldk_ecs_component_get(selected, LDK_COMPONENT_TYPE_CAMERA);
  if (camera && camera->role != LDK_CAMERA_ROLE_EDITOR &&
      !ldki_editor_entity_equal(selected, editor->editor_camera) &&
      editor->renderer->game_width && editor->renderer->game_height)
  {
    Mat4 view, projection;
    float aspect = (float)editor->renderer->game_width /
        (float)editor->renderer->game_height;
    if (ldk_camera_get_view_matrix(selected, &view) &&
        ldk_camera_get_projection_matrix(selected, aspect, &projection))
    {
      bool invertible = false;
      Mat4 inverse = mat4_inverse_full(mat4_mul(projection, view), &invertible);
      if (invertible)
      {
        draw.color = editor->debug_color;
        ldk_debug_draw_frustum(&draw, inverse);
      }
    }
  }
}

void ldki_editor_gizmo_submit(LDKEditorContext *editor)
{
  if (editor && editor->terrain_editor.enabled)
  {
    ldki_editor_collider_gizmo_release(editor);
    return;
  }

  LDKECS *ecs;
  LDKEditorGizmoTarget target;
  Mat4 target_world;
  Mat4 orientation;
  Vec3 axes[LDK_EDITOR_GIZMO_AXIS_COUNT];
  Vec3 origin;
  LDKEditorGizmoMode mode;
  float length;
  float bar_length;
  float bar_thickness;
  float handle_size;
  float center_size;

  if (editor == NULL || editor->renderer == NULL ||
      editor->scene_view == LDK_RENDERER_VIEW_INVALID ||
      editor->scene_view == LDK_RENDERER_VIEW_ALL)
  {
    ldki_editor_collider_gizmo_release(editor);
    return;
  }

  ecs = ldk_module_get(LDK_MODULE_ECS);
  bool has_target = ecs != NULL &&
      s_editor_gizmo_target_get(editor, ecs, &target);
  ldki_editor_collider_gizmo_submit(
      editor, ecs, has_target ? target.entity : x_handle_null());
  if (!has_target || !s_editor_gizmo_target_world_get(&target, &target_world))
  {
    return;
  }

  s_editor_selected_mesh_draw(editor, &target, target_world);

  if (target.instances == NULL)
  {
    s_editor_selected_component_draw(editor, target.entity, target_world);
  }

  if (editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_PAN ||
      !s_editor_gizmo_initialize(editor))
  {
    return;
  }

  // Keep the interaction orientation fixed during a drag. Local mode uses
  // the target orientation captured at drag start and adopts the resulting
  // local orientation after the drag ends.
  if (editor->gizmo.dragging &&
      s_editor_gizmo_target_matches_drag(editor, &target))
  {
    orientation = editor->gizmo.drag_orientation;
    s_editor_gizmo_axes_from_orientation(orientation, axes);
  }
  else if (!s_editor_gizmo_orientation_get(
               editor, &target, &orientation, axes))
  {
    return;
  }

  origin = vec3_make(
      target_world.m[12], target_world.m[13], target_world.m[14]);
  if (!s_editor_gizmo_screen_transform_get(editor, origin, orientation,
          &origin, &orientation, NULL))
  {
    return;
  }
  s_editor_gizmo_axes_from_orientation(orientation, axes);
  mode = editor->gizmo.dragging
             ? editor->gizmo.drag_mode
             : editor->gizmo.mode;
  length = LDK_EDITOR_GIZMO_PIXEL_LENGTH *
      s_editor_gizmo_pixel_scale(editor);
  if (length <= 0.0f)
  {
    return;
  }

  if (mode == LDK_EDITOR_GIZMO_MODE_ROTATE)
  {
    s_editor_gizmo_rotation_submit(
        editor, origin, orientation, length);
    return;
  }

  bar_length = length * 0.78f;
  bar_thickness = length * 0.055f;
  handle_size = length * 0.22f;
  center_size = length * 0.18f;

  for (u32 axis = 0; axis < LDK_EDITOR_GIZMO_AXIS_COUNT; ++axis)
  {
    bool highlighted =
        editor->gizmo.hovered_axis ==
        (LDKEditorGizmoAxis)(axis + LDK_EDITOR_GIZMO_AXIS_X);
    LDKResourceMesh bar_mesh = highlighted
        ? editor->gizmo.cube_highlight_mesh
        : editor->gizmo.axis_cube_meshes[axis];
    LDKResourceMesh handle_mesh = mode == LDK_EDITOR_GIZMO_MODE_SCALE
        ? (highlighted ? editor->gizmo.cube_highlight_mesh
                       : editor->gizmo.axis_cube_meshes[axis])
        : (highlighted ? editor->gizmo.cone_highlight_mesh
                       : editor->gizmo.axis_cone_meshes[axis]);
    Vec3 direction = axes[axis];
    Vec3 bar_position =
        vec3_add(origin, vec3_mul(direction, bar_length * 0.5f));
    Vec3 bar_scale = vec3_make(
        bar_thickness, bar_thickness, bar_thickness);
    Vec3 handle_position = vec3_add(
        origin, vec3_mul(direction, bar_length + handle_size * 0.5f));
    Vec3 handle_scale =
        vec3_make(handle_size, handle_size, handle_size);
    Mat4 handle_orientation = mode == LDK_EDITOR_GIZMO_MODE_SCALE
        ? orientation
        : s_editor_gizmo_handle_orientation(orientation, axis);

    if (axis == 0)
    {
      bar_scale.x = bar_length;
    }
    else if (axis == 1)
    {
      bar_scale.y = bar_length;
    }
    else
    {
      bar_scale.z = bar_length;
    }

    ldk_renderer_submit_orthographic_overlay_mesh_to_view(
        editor->renderer, editor->scene_view,
        bar_mesh,
        ldk_renderer_material_default_get(editor->renderer),
        s_editor_gizmo_part_world(bar_position, orientation, bar_scale));
    ldk_renderer_submit_orthographic_overlay_mesh_to_view(
        editor->renderer, editor->scene_view,
        handle_mesh,
        ldk_renderer_material_default_get(editor->renderer),
        s_editor_gizmo_part_world(
            handle_position, handle_orientation, handle_scale));
  }

  if (mode == LDK_EDITOR_GIZMO_MODE_TRANSLATE)
  {
    for (u32 plane = 0u; plane < 3u; ++plane)
    {
      LDKEditorGizmoAxis plane_axis =
          (LDKEditorGizmoAxis)(LDK_EDITOR_GIZMO_AXIS_XY + plane);
      u32 first, second, normal;
      Vec3 position;
      Vec3 scale = vec3_make(length * 0.025f,
          length * 0.025f, length * 0.025f);
      bool highlighted = editor->gizmo.hovered_axis == plane_axis;

      if (!s_editor_gizmo_plane_axes_get(
              plane_axis, &first, &second, &normal))
      {
        continue;
      }

      position = vec3_add(origin,
          vec3_add(vec3_mul(axes[first], length * 0.35f),
              vec3_mul(axes[second], length * 0.35f)));
      if (first == 0u || second == 0u) scale.x = length * 0.26f;
      if (first == 1u || second == 1u) scale.y = length * 0.26f;
      if (first == 2u || second == 2u) scale.z = length * 0.26f;

      ldk_renderer_submit_orthographic_overlay_mesh_to_view(
          editor->renderer, editor->scene_view,
          highlighted ? editor->gizmo.cube_highlight_mesh
                      : editor->gizmo.axis_cube_meshes[normal],
          ldk_renderer_material_default_get(editor->renderer),
          s_editor_gizmo_part_world(position, orientation, scale));
    }
  }

  {
    bool highlighted =
        editor->gizmo.hovered_axis == LDK_EDITOR_GIZMO_AXIS_ALL;
    LDKResourceMesh center_mesh = highlighted
        ? editor->gizmo.cube_highlight_mesh
        : editor->gizmo.center_cube_mesh;
    Vec3 center_scale =
        vec3_make(center_size, center_size, center_size);

    ldk_renderer_submit_orthographic_overlay_mesh_to_view(
        editor->renderer, editor->scene_view, center_mesh,
        ldk_renderer_material_default_get(editor->renderer),
        s_editor_gizmo_part_world(origin, orientation, center_scale));
  }
}
