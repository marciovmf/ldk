#include "ldk_editor_collider_gizmo.h"

#include <component/ldk_collider.h>
#include <component/ldk_mesh_source.h>
#include <ldk_debug_draw.h>
#include <module/ldk_ecs.h>

#include <math.h>

#define LDK_EDITOR_COLLIDER_RING_SEGMENTS 32u
#define LDK_EDITOR_COLLIDER_WIREFRAME_WIDTH 2.0f

static bool s_collider_world_valid(Mat4 world)
{
  for (u32 i = 0; i < 16u; ++i)
  {
    if (!isfinite(world.m[i]))
    {
      return false;
    }
  }
  return true;
}

static void s_collider_line(const LDKDebugDraw *draw, Mat4 world,
    Vec3 a, Vec3 b)
{
  ldk_debug_draw_line(
      draw, mat4_mul_point(world, a), mat4_mul_point(world, b));
}

static void s_collider_box_draw(const LDKDebugDraw *draw, Mat4 world,
    Vec3 half, bool axis_aligned)
{
  if (axis_aligned)
  {
    /* World enclosure of the transformed local box, including parent scale
     * and orientation. */
    Vec3 center = mat4_mul_point(world, (Vec3){0});
    Vec3 extent = {
        fabsf(world.m[0]) * half.x + fabsf(world.m[4]) * half.y +
            fabsf(world.m[8]) * half.z,
        fabsf(world.m[1]) * half.x + fabsf(world.m[5]) * half.y +
            fabsf(world.m[9]) * half.z,
        fabsf(world.m[2]) * half.x + fabsf(world.m[6]) * half.y +
            fabsf(world.m[10]) * half.z};
    ldk_debug_draw_box(draw, vec3_sub(center, extent),
        vec3_add(center, extent));
    return;
  }

  Vec3 corners[8] = {
      {-half.x, -half.y, -half.z}, {half.x, -half.y, -half.z},
      {half.x, half.y, -half.z}, {-half.x, half.y, -half.z},
      {-half.x, -half.y, half.z}, {half.x, -half.y, half.z},
      {half.x, half.y, half.z}, {-half.x, half.y, half.z}};
  static const u32 edges[12][2] = {
      {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4},
      {0, 4}, {1, 5}, {2, 6}, {3, 7}};
  for (u32 i = 0; i < 12u; ++i)
  {
    s_collider_line(draw, world,
        corners[edges[i][0]], corners[edges[i][1]]);
  }
}

static Vec3 s_collider_arc_point(Vec3 center, Vec3 a, Vec3 b,
    float radius, float angle)
{
  return vec3_add(center, vec3_add(vec3_mul(a, radius * cosf(angle)),
      vec3_mul(b, radius * sinf(angle))));
}

/* Construct the curves in local space, then apply the full world transform.
 * This preserves local dimensions under nonuniform and negative scale. */
static void s_collider_arc_draw(const LDKDebugDraw *draw, Mat4 world,
    Vec3 center, Vec3 a, Vec3 b, float radius, float sweep, u32 segments)
{
  Vec3 first = s_collider_arc_point(center, a, b, radius, 0.0f);
  Vec3 previous = first;
  for (u32 i = 1u; i <= segments; ++i)
  {
    Vec3 next = i == segments && sweep == 2.0f * STDXM_PI
        ? first : s_collider_arc_point(center, a, b, radius,
            sweep * (float)i / (float)segments);
    s_collider_line(draw, world, previous, next);
    previous = next;
  }
}

static void s_collider_sphere_draw(const LDKDebugDraw *draw, Mat4 world,
    float radius)
{
  const Vec3 x = {1, 0, 0}, y = {0, 1, 0}, z = {0, 0, 1};
  const Vec3 center = {0};
  float sweep = 2.0f * STDXM_PI;
  s_collider_arc_draw(draw, world, center, x, y, radius,
      sweep, LDK_EDITOR_COLLIDER_RING_SEGMENTS);
  s_collider_arc_draw(draw, world, center, x, z, radius,
      sweep, LDK_EDITOR_COLLIDER_RING_SEGMENTS);
  s_collider_arc_draw(draw, world, center, y, z, radius,
      sweep, LDK_EDITOR_COLLIDER_RING_SEGMENTS);
}

static void s_collider_capsule_draw(const LDKDebugDraw *draw, Mat4 world,
    float radius, float height)
{
  float half_segment = height * 0.5f - radius;
  if (half_segment == 0.0f)
  {
    s_collider_sphere_draw(draw, world, radius);
    return;
  }

  const Vec3 y = {0, 1, 0};
  const Vec3 radial[2] = {{1, 0, 0}, {0, 0, 1}};
  Vec3 top = {0, half_segment, 0};
  Vec3 bottom = {0, -half_segment, 0};
  s_collider_arc_draw(draw, world, top, radial[0], radial[1], radius,
      2.0f * STDXM_PI, LDK_EDITOR_COLLIDER_RING_SEGMENTS);
  s_collider_arc_draw(draw, world, bottom, radial[0], radial[1], radius,
      2.0f * STDXM_PI, LDK_EDITOR_COLLIDER_RING_SEGMENTS);

  for (u32 i = 0u; i < 2u; ++i)
  {
    s_collider_arc_draw(draw, world, top, radial[i], y, radius,
        STDXM_PI, LDK_EDITOR_COLLIDER_RING_SEGMENTS / 2u);
    s_collider_arc_draw(draw, world, bottom, radial[i],
        vec3_mul(y, -1.0f), radius, STDXM_PI,
        LDK_EDITOR_COLLIDER_RING_SEGMENTS / 2u);
    Vec3 offset = vec3_mul(radial[i], radius);
    s_collider_line(draw, world, vec3_add(top, offset),
        vec3_add(bottom, offset));
    s_collider_line(draw, world, vec3_sub(top, offset),
        vec3_sub(bottom, offset));
  }
}

void ldki_editor_collider_gizmo_release(LDKEditorContext *editor)
{
  if (!editor)
  {
    return;
  }
  if (editor->renderer)
  {
    ldk_renderer_mesh_destroy(
        editor->renderer, editor->gizmo.collider_preview_mesh);
  }
  editor->gizmo.collider_preview_mesh = ldk_renderer_mesh_null();
  editor->gizmo.collider_preview_asset = ldk_asset_mesh_null();
  editor->gizmo.collider_preview_mesh_index = 0u;
}

static void s_collider_mesh_draw(LDKEditorContext *editor, LDKEntity entity,
    const LDKCollider *collider, Mat4 world, u32 color)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKMeshData *data =
      ldk_collider_mesh_data_get(assets, entity, collider);
  if (!data)
  {
    ldki_editor_collider_gizmo_release(editor);
    return;
  }

  LDKAssetMesh asset = collider->mesh_asset;
  u32 mesh_index = collider->mesh_index;
  if (collider->shape == LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE)
  {
    const LDKMeshSource *source =
        ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_MESH_SOURCE);
    if (!source)
    {
      ldki_editor_collider_gizmo_release(editor);
      return;
    }
    asset = source->source_asset;
    mesh_index = source->mesh_index;
  }

  LDKEditorGizmoState *gizmo = &editor->gizmo;
  if (!ldk_renderer_mesh_is_valid(editor->renderer,
          gizmo->collider_preview_mesh) ||
      gizmo->collider_preview_asset.h.index != asset.h.index ||
      gizmo->collider_preview_asset.h.version != asset.h.version ||
      gizmo->collider_preview_mesh_index != mesh_index)
  {
    ldki_editor_collider_gizmo_release(editor);
    LDKRendererMeshDesc desc = {
        .vertices = data->vertices,
        .vertex_count = data->vertex_count,
        .indices = data->indices,
        .index_count = data->index_count,
        .has_tangents = data->has_tangents};
    /* Reuse the renderer's shared asset/index cache when possible.
     * Hold only a preview reference while the mesh Collider is selected. */
    gizmo->collider_preview_mesh = ldk_renderer_mesh_asset_acquire(
        editor->renderer, asset, mesh_index, &desc);
    gizmo->collider_preview_asset = asset;
    gizmo->collider_preview_mesh_index = mesh_index;
  }

  if (ldk_renderer_mesh_is_valid(
          editor->renderer, gizmo->collider_preview_mesh))
  {
    ldk_renderer_submit_wireframe_mesh_to_view(editor->renderer,
        editor->scene_view, gizmo->collider_preview_mesh, world, color,
        LDK_EDITOR_COLLIDER_WIREFRAME_WIDTH * editor->debug_line_width,
        LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY);
  }
}

void ldki_editor_collider_gizmo_submit(
    LDKEditorContext *editor, LDKEntity entity, Mat4 world)
{
  if (!editor || !editor->renderer ||
      editor->scene_view == LDK_RENDERER_VIEW_INVALID ||
      editor->scene_view == LDK_RENDERER_VIEW_ALL)
  {
    ldki_editor_collider_gizmo_release(editor);
    return;
  }

  const LDKCollider *collider =
      ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_COLLIDER);
  if (!ldk_collider_is_valid(collider) || !s_collider_world_valid(world))
  {
    ldki_editor_collider_gizmo_release(editor);
    return;
  }

  Vec3 center = mat4_mul_point(world, collider->center);
  world.m[12] = center.x;
  world.m[13] = center.y;
  world.m[14] = center.z;
  if (!s_collider_world_valid(world))
  {
    ldki_editor_collider_gizmo_release(editor);
    return;
  }

  u32 color = ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_COLLIDER)
      ? editor->debug_color : 0x808080ffu;
  if (collider->shape == LDK_COLLIDER_SHAPE_MESH_FILE ||
      collider->shape == LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE)
  {
    s_collider_mesh_draw(editor, entity, collider, world, color);
    return;
  }

  ldki_editor_collider_gizmo_release(editor);
  LDKDebugDraw draw = ldk_debug_draw_make(editor->renderer, editor->scene_view);
  draw.thickness *= editor->debug_line_width;
  draw.color = color;
  draw.depth_test = false;

  switch (collider->shape)
  {
  case LDK_COLLIDER_SHAPE_AABB:
  case LDK_COLLIDER_SHAPE_OBB:
    s_collider_box_draw(&draw, world, collider->half_extents,
        collider->shape == LDK_COLLIDER_SHAPE_AABB);
    break;
  case LDK_COLLIDER_SHAPE_SPHERE:
    s_collider_sphere_draw(&draw, world, collider->radius);
    break;
  case LDK_COLLIDER_SHAPE_CAPSULE:
    s_collider_capsule_draw(&draw, world, collider->radius, collider->height);
    break;
  default:
    break;
  }
}
