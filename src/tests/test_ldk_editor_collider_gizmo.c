/* Exercise selected Collider geometry and preview ownership without a GPU. */
#include <stddef.h>
#define X_IMPL_MATH
#define X_IMPL_HPOOL
#define X_IMPL_TEST
#include <stdx/stdx_math.h>
#include <stdx/stdx_hpool.h>
#include <stdx/stdx_test.h>
#include "../editor/ldk_editor_collider_gizmo.h"
#include <component/ldk_collider.h>
#include <component/ldk_mesh_source.h>
#include <ldk_mesh_asset.h>
#include <ldk.h>
#include <module/ldk_ecs.h>

#include <assert.h>
#include <math.h>
#include <string.h>

typedef struct TestColliderLine
{
  Vec3 a, b;
  u32 color;
} TestColliderLine;

static LDKEditorContext s_editor;
static LDKRenderer s_renderer;
static LDKAssetManager s_assets;
static LDKCollider s_collider;
static LDKMeshSource s_source;
static const LDKEntity s_entity = {1u, 1u};
static const LDKAssetMesh s_asset = {{2u, 1u}};
static LDKMeshVertex s_vertices[3];
static u32 s_indices[] = {0u, 1u, 2u};
static LDKMeshData s_mesh;

static TestColliderLine s_lines[256];
static u32 s_line_count;
static u32 s_acquire_count;
static u32 s_release_count;
static u32 s_wireframe_count;
static u32 s_wireframe_color;
static u32 s_wireframe_flags;
static u32 s_acquired_mesh_index;
static Mat4 s_wireframe_world;
static bool s_has_collider;
static bool s_enabled;
static bool s_has_source;
static LDKResourceMesh s_preview;

void *ldk_module_get(LDKModuleType type)
{
  return type == LDK_MODULE_ASSET_MANAGER ? &s_assets : NULL;
}

const void *ldk_ecs_component_get_const(LDKEntity entity, u32 type)
{
  if (entity.index != s_entity.index || entity.version != s_entity.version)
  {
    return NULL;
  }
  if (type == LDK_COMPONENT_TYPE_COLLIDER && s_has_collider)
  {
    return &s_collider;
  }
  if (type == LDK_COMPONENT_TYPE_MESH_SOURCE && s_has_source)
  {
    return &s_source;
  }
  return NULL;
}

bool ldk_ecs_component_is_enabled(LDKEntity entity, u32 type)
{
  return ldk_ecs_component_get_const(entity, type) && s_enabled;
}

LDKAssetMesh ldk_asset_mesh_null(void)
{
  return (LDKAssetMesh){x_handle_null()};
}

const LDKMeshData *ldk_asset_manager_mesh_data_at(
    LDKAssetManager *assets, LDKAssetMesh asset, u32 index)
{
  return assets == &s_assets && asset.h.index == s_asset.h.index &&
      asset.h.version == s_asset.h.version && index < 2u ? &s_mesh : NULL;
}

bool ldk_renderer_draw_line(LDKRenderer *renderer, LDKRendererViewId view,
    Vec3 a, Vec3 b, float thickness, u32 color, bool depth_test)
{
  assert(renderer == &s_renderer && view == s_editor.scene_view);
  assert(!depth_test && thickness > 0.0f);
  assert(s_line_count < sizeof(s_lines) / sizeof(s_lines[0]));
  s_lines[s_line_count++] = (TestColliderLine){a, b, color};
  return true;
}

LDKResourceMesh ldk_renderer_mesh_null(void)
{
  return LDK_RESOURCE_MESH_INVALID;
}

bool ldk_renderer_mesh_is_valid(LDKRenderer *renderer, LDKResourceMesh mesh)
{
  return renderer == &s_renderer && mesh.id != LDK_RHI_INVALID_RESOURCE &&
      mesh.id == s_preview.id;
}

LDKResourceMesh ldk_renderer_mesh_asset_acquire(LDKRenderer *renderer,
    LDKAssetMesh asset, u32 mesh_index, const LDKRendererMeshDesc *desc)
{
  assert(renderer == &s_renderer && asset.h.index == s_asset.h.index);
  assert(asset.h.version == s_asset.h.version && mesh_index < 2u);
  assert(desc->vertices == s_mesh.vertices && desc->indices == s_mesh.indices);
  assert(desc->has_tangents == s_mesh.has_tangents);
  assert(!ldk_renderer_mesh_is_valid(renderer, s_preview));
  s_acquired_mesh_index = mesh_index;
  s_preview.id = ++s_acquire_count;
  return s_preview;
}

void ldk_renderer_mesh_destroy(LDKRenderer *renderer, LDKResourceMesh mesh)
{
  if (ldk_renderer_mesh_is_valid(renderer, mesh))
  {
    ++s_release_count;
    s_preview = ldk_renderer_mesh_null();
  }
}

bool ldk_renderer_submit_wireframe_mesh_to_view(LDKRenderer *renderer,
    LDKRendererViewId view, LDKResourceMesh mesh, Mat4 world, u32 color,
    float width, u32 flags)
{
  assert(ldk_renderer_mesh_is_valid(renderer, mesh));
  assert(view == s_editor.scene_view && width > 0.0f);
  ++s_wireframe_count;
  s_wireframe_flags = flags;
  s_wireframe_color = color;
  s_wireframe_world = world;
  return true;
}

static void s_setup(void)
{
  memset(&s_editor, 0, sizeof(s_editor));
  memset(&s_renderer, 0, sizeof(s_renderer));
  s_renderer.is_initialized = true;
  s_editor.renderer = &s_renderer;
  s_editor.scene_view = 1u;
  s_editor.debug_color = LDK_EDITOR_DEBUG_COLOR_DEFAULT;
  s_editor.debug_line_width = 1.0f;
  s_collider = ldk_collider_make_default();
  s_source = (LDKMeshSource){0};
  s_source.source_asset = s_asset;
  s_source.mesh_index = 1u;
  s_mesh = (LDKMeshData){s_vertices, 3u, s_indices, 3u, true};
  s_has_collider = true;
  s_has_source = true;
  s_enabled = true;
  s_line_count = 0u;
  s_acquire_count = 0u;
  s_release_count = 0u;
  s_wireframe_count = 0u;
  s_preview = ldk_renderer_mesh_null();
}

static bool s_vec_near(Vec3 a, Vec3 b)
{
  return fabsf(a.x - b.x) < 0.0001f &&
      fabsf(a.y - b.y) < 0.0001f && fabsf(a.z - b.z) < 0.0001f;
}

static void s_line_bounds(Vec3 *minimum, Vec3 *maximum)
{
  *minimum = s_lines[0].a;
  *maximum = s_lines[0].a;
  for (u32 i = 0u; i < s_line_count; ++i)
  {
    Vec3 points[2] = {s_lines[i].a, s_lines[i].b};
    for (u32 p = 0u; p < 2u; ++p)
    {
      Vec3 v = points[p];
      minimum->x = fminf(minimum->x, v.x);
      minimum->y = fminf(minimum->y, v.y);
      minimum->z = fminf(minimum->z, v.z);
      maximum->x = fmaxf(maximum->x, v.x);
      maximum->y = fmaxf(maximum->y, v.y);
      maximum->z = fmaxf(maximum->z, v.z);
    }
  }
}

static int test_box_geometry(void)
{
  s_setup();
  s_collider.shape = LDK_COLLIDER_SHAPE_AABB;
  s_collider.half_extents = (Vec3){1, 2, 3};
  s_collider.center = (Vec3){1, 0, 0};
  Mat4 world = mat4_compose((Vec3){5, 6, 7},
      quat_axis_angle((Vec3){0, 0, 1}, STDXM_PI * 0.25f),
      (Vec3){2, 1, 0.5f});
  ldki_editor_collider_gizmo_submit(&s_editor, s_entity, world);
  ASSERT_EQ(s_line_count, 12u);

  Vec3 minimum, maximum;
  s_line_bounds(&minimum, &maximum);
  Vec3 center = mat4_mul_point(world, s_collider.center);
  Vec3 extent = {sqrtf(8.0f), sqrtf(8.0f), 1.5f};
  ASSERT_TRUE(s_vec_near(minimum, vec3_sub(center, extent)));
  ASSERT_TRUE(s_vec_near(maximum, vec3_add(center, extent)));
  for (u32 i = 0u; i < s_line_count; ++i)
  {
    Vec3 d = vec3_sub(s_lines[i].b, s_lines[i].a);
    u32 nonzero = (fabsf(d.x) > 0.0001f) +
        (fabsf(d.y) > 0.0001f) + (fabsf(d.z) > 0.0001f);
    ASSERT_EQ(nonzero, 1u);
  }

  s_collider.shape = LDK_COLLIDER_SHAPE_OBB;
  s_line_count = 0u;
  ldki_editor_collider_gizmo_submit(&s_editor, s_entity, world);
  ASSERT_EQ(s_line_count, 12u);
  ASSERT_TRUE(s_vec_near(s_lines[0].a, mat4_mul_point(world,
      vec3_add(s_collider.center, (Vec3){-1, -2, -3}))));
  ASSERT_TRUE(s_vec_near(s_lines[0].b, mat4_mul_point(world,
      vec3_add(s_collider.center, (Vec3){1, -2, -3}))));
  ASSERT_EQ(s_acquire_count, 0u);
  return 0;
}

static int test_round_geometry(void)
{
  s_setup();
  s_collider.center = (Vec3){1, 1, 1};
  Mat4 world = mat4_compose((Vec3){10, 20, 30}, quat_id(),
      (Vec3){-2, 3, 4});
  Vec3 center = mat4_mul_point(world, s_collider.center);
  ldki_editor_collider_gizmo_submit(&s_editor, s_entity, world);
  ASSERT_EQ(s_line_count, 96u);
  Vec3 minimum, maximum;
  s_line_bounds(&minimum, &maximum);
  Vec3 extent = {1, 1.5f, 2};
  ASSERT_TRUE(s_vec_near(minimum, vec3_sub(center, extent)));
  ASSERT_TRUE(s_vec_near(maximum, vec3_add(center, extent)));

  s_collider.shape = LDK_COLLIDER_SHAPE_CAPSULE;
  s_collider.height = 2.0f;
  s_line_count = 0u;
  ldki_editor_collider_gizmo_submit(&s_editor, s_entity, world);
  ASSERT_EQ(s_line_count, 132u);
  s_line_bounds(&minimum, &maximum);
  extent.y = 3.0f;
  ASSERT_TRUE(s_vec_near(minimum, vec3_sub(center, extent)));
  ASSERT_TRUE(s_vec_near(maximum, vec3_add(center, extent)));

  s_collider.height = 1.0f;
  s_line_count = 0u;
  ldki_editor_collider_gizmo_submit(&s_editor, s_entity, world);
  ASSERT_EQ(s_line_count, 96u);
  s_collider.height = 0.9f;
  s_line_count = 0u;
  ldki_editor_collider_gizmo_submit(&s_editor, s_entity, world);
  ASSERT_EQ(s_line_count, 0u);
  return 0;
}

static int test_mesh_preview_lifetime(void)
{
  s_setup();
  s_has_source = false;
  s_collider.shape = LDK_COLLIDER_SHAPE_MESH_FILE;
  s_collider.mesh_asset = s_asset;
  s_collider.center = (Vec3){2, 3, 4};
  Mat4 world = mat4_compose((Vec3){10, 20, 30}, quat_id(),
      (Vec3){2, 3, 4});
  ldki_editor_collider_gizmo_submit(&s_editor, s_entity, world);
  ASSERT_EQ(s_acquire_count, 1u);
  ASSERT_EQ(s_wireframe_count, 1u);
  ASSERT_EQ(s_line_count, 0u);
  ASSERT_EQ(s_wireframe_flags, LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY);
  ASSERT_EQ(s_wireframe_color, s_editor.debug_color);
  ASSERT_TRUE(s_vec_near(mat4_mul_point(s_wireframe_world, (Vec3){0}),
      mat4_mul_point(world, s_collider.center)));

  ldki_editor_collider_gizmo_submit(&s_editor, s_entity, world);
  ASSERT_EQ(s_acquire_count, 1u);
  ASSERT_EQ(s_wireframe_count, 2u);
  s_collider.shape = LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE;
  s_has_source = true;
  s_enabled = false;
  ldki_editor_collider_gizmo_submit(&s_editor, s_entity, world);
  ASSERT_EQ(s_release_count, 1u);
  ASSERT_EQ(s_acquire_count, 2u);
  ASSERT_EQ(s_acquired_mesh_index, 1u);
  ASSERT_EQ(s_wireframe_color, 0x808080ffu);

  s_has_source = false;
  ldki_editor_collider_gizmo_submit(&s_editor, s_entity, world);
  ASSERT_EQ(s_wireframe_count, 3u);
  ASSERT_EQ(s_release_count, 2u);
  ASSERT_FALSE(ldk_renderer_mesh_is_valid(&s_renderer,
      s_editor.gizmo.collider_preview_mesh));

  s_has_source = true;
  ldki_editor_collider_gizmo_submit(&s_editor, s_entity, world);
  ASSERT_EQ(s_acquire_count, 3u);
  s_has_collider = false;
  ldki_editor_collider_gizmo_submit(&s_editor, s_entity, world);
  ASSERT_EQ(s_release_count, 3u);
  ldki_editor_collider_gizmo_release(&s_editor);
  ASSERT_EQ(s_release_count, 3u);
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_box_geometry),
      X_TEST(test_round_geometry),
      X_TEST(test_mesh_preview_lifetime),
  };
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
