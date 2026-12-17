#include "ldk_editor_collider_gizmo.h"

#include <component/ldk_collider.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_transform.h>
#include <ldk_debug_draw.h>
#include <module/ldk_ecs.h>

#include <math.h>

#define LDK_EDITOR_COLLIDER_RING_SEGMENTS 32u
#define LDK_EDITOR_COLLIDER_WIREFRAME_WIDTH 2.0f

typedef struct LDKEditorColliderPreview
{
  LDKAssetMesh asset;
  u32 mesh_index;
  LDKResourceMesh mesh;
  bool used;
} LDKEditorColliderPreview;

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
  if (!editor || !editor->gizmo.collider_previews)
  {
    return;
  }

  XArray *previews = editor->gizmo.collider_previews;
  if (editor->renderer)
  {
    for (u32 i = 0u; i < x_array_count(previews); ++i)
    {
      LDKEditorColliderPreview *preview = x_array_get(previews, i);
      ldk_renderer_mesh_destroy(editor->renderer, preview->mesh);
    }
  }
  x_array_destroy(previews);
  editor->gizmo.collider_previews = NULL;
}

static void s_collider_previews_end_frame(LDKEditorContext *editor)
{
  XArray *previews = editor->gizmo.collider_previews;
  if (!previews)
  {
    return;
  }

  for (u32 i = 0u; i < x_array_count(previews);)
  {
    LDKEditorColliderPreview *preview = x_array_get(previews, i);
    if (!preview->used)
    {
      ldk_renderer_mesh_destroy(editor->renderer, preview->mesh);
      x_array_delete_at(previews, i);
      continue;
    }
    preview->used = false;
    ++i;
  }
}

static LDKResourceMesh s_collider_preview_get(LDKEditorContext *editor,
    LDKAssetMesh asset, u32 mesh_index, const LDKMeshData *data)
{
  LDKEditorGizmoState *gizmo = &editor->gizmo;
  if (!gizmo->collider_previews)
  {
    gizmo->collider_previews =
        x_array_create(sizeof(LDKEditorColliderPreview), 4u);
    if (!gizmo->collider_previews)
    {
      return ldk_renderer_mesh_null();
    }
  }

  for (u32 i = 0u; i < x_array_count(gizmo->collider_previews); ++i)
  {
    LDKEditorColliderPreview *preview = x_array_get(gizmo->collider_previews, i);
    if (preview->asset.h.index == asset.h.index &&
        preview->asset.h.version == asset.h.version &&
        preview->mesh_index == mesh_index)
    {
      if (ldk_renderer_mesh_is_valid(editor->renderer, preview->mesh))
      {
        preview->used = true;
        return preview->mesh;
      }
      x_array_delete_at(gizmo->collider_previews, i);
      break;
    }
  }

  LDKRendererMeshDesc desc = {
      .vertices = data->vertices,
      .vertex_count = data->vertex_count,
      .indices = data->indices,
      .index_count = data->index_count,
      .has_tangents = data->has_tangents};
  /* One preview reference per asset/index, shared by every Collider using it. */
  LDKResourceMesh mesh = ldk_renderer_mesh_asset_acquire(
      editor->renderer, asset, mesh_index, &desc);
  if (!ldk_renderer_mesh_is_valid(editor->renderer, mesh))
  {
    return ldk_renderer_mesh_null();
  }

  LDKEditorColliderPreview preview = {asset, mesh_index, mesh, true};
  if (x_array_add(gizmo->collider_previews, &preview) != XARRAY_OK)
  {
    ldk_renderer_mesh_destroy(editor->renderer, mesh);
    return ldk_renderer_mesh_null();
  }
  return mesh;
}

static void s_collider_mesh_draw(LDKEditorContext *editor, LDKEntity entity,
    const LDKCollider *collider, Mat4 world, u32 color)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKMeshData *data =
      ldk_collider_mesh_data_get(assets, entity, collider);
  if (!data)
  {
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
      return;
    }
    asset = source->source_asset;
    mesh_index = source->mesh_index;
  }

  LDKResourceMesh mesh = s_collider_preview_get(editor, asset, mesh_index, data);
  if (ldk_renderer_mesh_is_valid(editor->renderer, mesh))
  {
    ldk_renderer_submit_wireframe_mesh_to_view(editor->renderer,
        editor->scene_view, mesh, world, color,
        LDK_EDITOR_COLLIDER_WIREFRAME_WIDTH * editor->debug_line_width,
        LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY);
  }
}

static void s_collider_gizmo_draw(
    LDKEditorContext *editor, LDKEntity entity, Mat4 world, bool selected)
{
  const LDKCollider *collider =
      ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_COLLIDER);
  if (!ldk_collider_is_valid(collider) || !s_collider_world_valid(world))
  {
    return;
  }

  Vec3 center = mat4_mul_point(world, collider->center);
  world.m[12] = center.x;
  world.m[13] = center.y;
  world.m[14] = center.z;
  if (!s_collider_world_valid(world))
  {
    return;
  }

  bool enabled =
      ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_COLLIDER);
  rgba32 color = !enabled ? editor->collider_disabled_color
      : selected ? editor->collider_selected_color : editor->collider_color;
  if (collider->shape == LDK_COLLIDER_SHAPE_MESH_FILE ||
      collider->shape == LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE)
  {
    s_collider_mesh_draw(editor, entity, collider, world, color);
    return;
  }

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

static bool s_collider_entity_equal(LDKEntity a, LDKEntity b)
{
  return a.index == b.index && a.version == b.version;
}

static void s_collider_entity_draw(LDKEditorContext *editor, LDKECS *ecs,
    LDKEntity entity, bool selected)
{
  Mat4 world;
  if (!ldk_entity_is_alive(&ecs->entity, entity) ||
      ldk_entity_internal_flags_has(
          &ecs->entity, entity, LDK_ENTITY_INTERNAL_EDITOR) ||
      !ldk_transform_get_world_matrix(entity, &world))
  {
    return;
  }
  s_collider_gizmo_draw(editor, entity, world, selected);
}

void ldki_editor_collider_gizmo_submit(
    LDKEditorContext *editor, LDKECS *ecs, LDKEntity selected)
{
  if (!editor || !ecs || !editor->renderer ||
      !editor->gizmo.scene_view_visible ||
      editor->scene_view == LDK_RENDERER_VIEW_INVALID ||
      editor->scene_view == LDK_RENDERER_VIEW_ALL)
  {
    ldki_editor_collider_gizmo_release(editor);
    return;
  }

  if (editor->show_all_colliders)
  {
    XArray *owners = ldk_component_owners_get(
        &ecs->component, LDK_COMPONENT_TYPE_COLLIDER);
    if (owners)
    {
      for (u32 i = 0u; i < x_array_count(owners); ++i)
      {
        const LDKEntity *entity = x_array_get(owners, i);
        if (entity && !s_collider_entity_equal(*entity, selected))
        {
          s_collider_entity_draw(editor, ecs, *entity, false);
        }
      }
    }
  }

  /* Draw the selected entity last and exactly once, even in All mode.
   * A Collider belongs to its entity, not an individual mesh instance. */
  if (!x_handle_is_null(selected))
  {
    s_collider_entity_draw(editor, ecs, selected, true);
  }
  s_collider_previews_end_frame(editor);
}
