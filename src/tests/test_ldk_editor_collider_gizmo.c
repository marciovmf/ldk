/* Exercise selected Collider geometry and preview ownership without a GPU. */
#include <stddef.h>
#define X_IMPL_ARRAY
#define X_IMPL_MATH
#define X_IMPL_HPOOL
#define X_IMPL_TEST
#include <stdx/stdx_array.h>
#include <stdx/stdx_math.h>
#include <component/ldk_transform.h>
#include <stdx/stdx_hpool.h>
#include <stdx/stdx_test.h>
#include "../editor/ldk_editor_collider_gizmo.h"
#define LDK_BUILTIN_COMPONENT_INFO_EDITOR
#include <ldk_builtin_component_info.h>
#undef LDK_BUILTIN_COMPONENT_INFO_EDITOR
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
static LDKECS s_ecs;
static XArray *s_owners;
static Mat4 s_world;
static LDKCollider s_collider;
static LDKCollider s_other_collider;
static LDKCollider s_third_collider;
static LDKMeshSource s_source;
static LDKEntity s_entity = {1u, 1u};
static LDKEntity s_other = {2u, 1u};
static LDKEntity s_third = {3u, 1u};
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
static bool s_active_previews[32];
static bool s_other_present;
static bool s_third_present;
static bool s_other_internal;

bool ldk_entity_is_alive(LDKEntityRegistry *registry, LDKEntity entity)
{
  assert(registry == &s_ecs.entity);
  return entity.version == 1u &&
      (entity.index == s_entity.index ||
       (entity.index == s_other.index && s_other_present) ||
       (entity.index == s_third.index && s_third_present));
}

bool ldk_entity_internal_flags_has(
    LDKEntityRegistry *registry, LDKEntity entity, u16 flags)
{
  assert(registry == &s_ecs.entity && flags == LDK_ENTITY_INTERNAL_EDITOR);
  return entity.index == s_other.index && s_other_internal;
}

XArray *ldk_component_owners_get(LDKComponentRegistry *registry, u32 type)
{
  assert(registry == &s_ecs.component && type == LDK_COMPONENT_TYPE_COLLIDER);
  return s_owners;
}

bool ldk_transform_get_world_matrix(LDKEntity entity, Mat4 *out)
{
  if (!ldk_entity_is_alive(&s_ecs.entity, entity))
    return false;
  *out = entity.index == s_entity.index ? s_world : mat4_identity();
  return true;
}

static void s_submit_selected(Mat4 world)
{
  s_world = world;
  ldki_editor_collider_gizmo_submit(&s_editor, &s_ecs, s_entity);
}

void *ldk_module_get(LDKModuleType type)
{
  return type == LDK_MODULE_ASSET_MANAGER ? &s_assets : NULL;
}

const void *ldk_ecs_component_get_const(LDKEntity entity, u32 type)
{
  if (!ldk_entity_is_alive(&s_ecs.entity, entity))
  {
    return NULL;
  }
  if (entity.index == s_other.index)
    return type == LDK_COMPONENT_TYPE_COLLIDER ? &s_other_collider : NULL;
  if (entity.index == s_third.index)
    return type == LDK_COMPONENT_TYPE_COLLIDER ? &s_third_collider : NULL;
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
      mesh.id < sizeof(s_active_previews) / sizeof(s_active_previews[0]) &&
      s_active_previews[mesh.id];
}

LDKResourceMesh ldk_renderer_mesh_asset_acquire(LDKRenderer *renderer,
    LDKAssetMesh asset, u32 mesh_index, const LDKRendererMeshDesc *desc)
{
  assert(renderer == &s_renderer && asset.h.index == s_asset.h.index);
  assert(asset.h.version == s_asset.h.version && mesh_index < 2u);
  assert(desc->vertices == s_mesh.vertices && desc->indices == s_mesh.indices);
  assert(desc->has_tangents == s_mesh.has_tangents);
  s_acquired_mesh_index = mesh_index;
  LDKResourceMesh preview = {0};
  preview.id = ++s_acquire_count;
  assert(preview.id < sizeof(s_active_previews) / sizeof(s_active_previews[0]));
  s_active_previews[preview.id] = true;
  return preview;
}

void ldk_renderer_mesh_destroy(LDKRenderer *renderer, LDKResourceMesh mesh)
{
  if (ldk_renderer_mesh_is_valid(renderer, mesh))
  {
    ++s_release_count;
    s_active_previews[mesh.id] = false;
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
  ldki_editor_collider_gizmo_release(&s_editor);
  if (s_owners) x_array_destroy(s_owners);
  s_owners = x_array_create(sizeof(LDKEntity), 4u);
  assert(s_owners);
  XArrayError result = x_array_add(s_owners, &s_entity);
  assert(result == XARRAY_OK);
  (void)result;
  memset(&s_editor, 0, sizeof(s_editor));
  memset(&s_renderer, 0, sizeof(s_renderer));
  s_renderer.is_initialized = true;
  s_editor.renderer = &s_renderer;
  s_editor.scene_view = 1u;
  s_editor.gizmo.scene_view_visible = true;
  s_world = mat4_identity();
  s_editor.debug_color = LDK_EDITOR_DEBUG_COLOR_DEFAULT;
  /* Non-default settings ensure submissions use the configured colors. */
  s_editor.collider_color = 0x123456FFu;
  s_editor.collider_selected_color = 0xABCDEFEEu;
  s_editor.collider_disabled_color = 0x135724DDu;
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
  memset(s_active_previews, 0, sizeof(s_active_previews));
  s_other_present = false;
  s_third_present = false;
  s_other_internal = false;
  s_other_collider = ldk_collider_make_default();
  s_third_collider = ldk_collider_make_default();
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
  s_submit_selected(world);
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
  s_submit_selected(world);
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
  s_submit_selected(world);
  ASSERT_EQ(s_line_count, 96u);
  Vec3 minimum, maximum;
  s_line_bounds(&minimum, &maximum);
  Vec3 extent = {1, 1.5f, 2};
  ASSERT_TRUE(s_vec_near(minimum, vec3_sub(center, extent)));
  ASSERT_TRUE(s_vec_near(maximum, vec3_add(center, extent)));

  s_collider.shape = LDK_COLLIDER_SHAPE_CAPSULE;
  s_collider.height = 2.0f;
  s_line_count = 0u;
  s_submit_selected(world);
  ASSERT_EQ(s_line_count, 132u);
  s_line_bounds(&minimum, &maximum);
  extent.y = 3.0f;
  ASSERT_TRUE(s_vec_near(minimum, vec3_sub(center, extent)));
  ASSERT_TRUE(s_vec_near(maximum, vec3_add(center, extent)));

  s_collider.height = 1.0f;
  s_line_count = 0u;
  s_submit_selected(world);
  ASSERT_EQ(s_line_count, 96u);
  s_collider.height = 0.9f;
  s_line_count = 0u;
  s_submit_selected(world);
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
  s_submit_selected(world);
  ASSERT_EQ(s_acquire_count, 1u);
  ASSERT_EQ(s_wireframe_count, 1u);
  ASSERT_EQ(s_line_count, 0u);
  ASSERT_EQ(s_wireframe_flags, LDK_RENDERER_MESH_SUBMIT_FLAG_OVERLAY);
  ASSERT_EQ(s_wireframe_color, s_editor.collider_selected_color);
  ASSERT_TRUE(s_vec_near(mat4_mul_point(s_wireframe_world, (Vec3){0}),
      mat4_mul_point(world, s_collider.center)));

  s_submit_selected(world);
  ASSERT_EQ(s_acquire_count, 1u);
  ASSERT_EQ(s_wireframe_count, 2u);
  s_collider.shape = LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE;
  s_has_source = true;
  s_enabled = false;
  s_submit_selected(world);
  ASSERT_EQ(s_release_count, 1u);
  ASSERT_EQ(s_acquire_count, 2u);
  ASSERT_EQ(s_acquired_mesh_index, 1u);
  ASSERT_EQ(s_wireframe_color, s_editor.collider_disabled_color);

  s_has_source = false;
  s_submit_selected(world);
  ASSERT_EQ(s_wireframe_count, 3u);
  ASSERT_EQ(s_release_count, 2u);
  ASSERT_EQ(x_array_count(s_editor.gizmo.collider_previews), 0u);

  s_has_source = true;
  s_submit_selected(world);
  ASSERT_EQ(s_acquire_count, 3u);
  s_has_collider = false;
  s_submit_selected(world);
  ASSERT_EQ(s_release_count, 3u);
  ldki_editor_collider_gizmo_release(&s_editor);
  ASSERT_EQ(s_release_count, 3u);
  return 0;
}

static int test_show_all_geometry(void)
{
  s_setup();
  s_collider.shape = LDK_COLLIDER_SHAPE_AABB;
  s_other_collider.shape = LDK_COLLIDER_SHAPE_AABB;
  s_other_present = true;
  ASSERT_EQ(x_array_add(s_owners, &s_other), XARRAY_OK);

  ldki_editor_collider_gizmo_submit(&s_editor, &s_ecs, x_handle_null());
  ASSERT_EQ(s_line_count, 0u);
  s_submit_selected(mat4_identity());
  ASSERT_EQ(s_line_count, 12u);
  ASSERT_EQ(s_lines[0].color, s_editor.collider_selected_color);

  s_editor.show_all_colliders = true;
  s_line_count = 0u;
  ldki_editor_collider_gizmo_submit(&s_editor, &s_ecs, x_handle_null());
  ASSERT_EQ(s_line_count, 24u);
  ASSERT_EQ(s_lines[0].color, s_editor.collider_color);
  ASSERT_EQ(s_lines[12].color, s_editor.collider_color);
  s_line_count = 0u;
  s_submit_selected(mat4_identity());
  ASSERT_EQ(s_line_count, 24u);
  ASSERT_EQ(s_lines[0].color, s_editor.collider_color);
  ASSERT_EQ(s_lines[12].color, s_editor.collider_selected_color);

  s_enabled = false;
  s_line_count = 0u;
  s_submit_selected(mat4_identity());
  ASSERT_EQ(s_line_count, 24u);
  ASSERT_EQ(s_lines[0].color, s_editor.collider_disabled_color);
  ASSERT_EQ(s_lines[12].color, s_editor.collider_disabled_color);
  s_enabled = true;

  s_other_internal = true;
  s_line_count = 0u;
  s_submit_selected(mat4_identity());
  ASSERT_EQ(s_line_count, 12u);
  s_editor.gizmo.scene_view_visible = false;
  s_line_count = 0u;
  s_submit_selected(mat4_identity());
  ASSERT_EQ(s_line_count, 0u);
  return 0;
}

static int test_show_all_mesh_cache(void)
{
  s_setup();
  s_editor.show_all_colliders = true;
  s_other_present = true;
  s_third_present = true;
  ASSERT_EQ(x_array_add(s_owners, &s_other), XARRAY_OK);
  ASSERT_EQ(x_array_add(s_owners, &s_third), XARRAY_OK);
  s_collider.shape = LDK_COLLIDER_SHAPE_MESH_FILE;
  s_collider.mesh_asset = s_asset;
  s_other_collider = s_collider;
  s_third_collider = s_collider;
  s_third_collider.mesh_index = 1u;

  s_submit_selected(mat4_identity());
  ASSERT_EQ(s_wireframe_count, 3u);
  ASSERT_EQ(s_acquire_count, 2u);
  ASSERT_EQ(s_release_count, 0u);
  ASSERT_EQ(x_array_count(s_editor.gizmo.collider_previews), 2u);

  s_submit_selected(mat4_identity());
  ASSERT_EQ(s_wireframe_count, 6u);
  ASSERT_EQ(s_acquire_count, 2u);
  ASSERT_EQ(s_release_count, 0u);

  s_editor.show_all_colliders = false;
  s_submit_selected(mat4_identity());
  ASSERT_EQ(s_wireframe_count, 7u);
  ASSERT_EQ(s_release_count, 1u);
  ASSERT_EQ(s_acquire_count, 2u);

  ldki_editor_collider_gizmo_submit(&s_editor, &s_ecs, x_handle_null());
  ASSERT_EQ(s_release_count, 2u);
  ASSERT_EQ(s_wireframe_count, 7u);

  s_editor.show_all_colliders = true;
  ldki_editor_collider_gizmo_submit(&s_editor, &s_ecs, x_handle_null());
  ASSERT_EQ(s_wireframe_count, 10u);
  ASSERT_EQ(s_acquire_count, 4u);
  s_editor.gizmo.scene_view_visible = false;
  ldki_editor_collider_gizmo_submit(&s_editor, &s_ecs, x_handle_null());
  ASSERT_EQ(s_release_count, 4u);
  ASSERT_TRUE(s_editor.gizmo.collider_previews == NULL);
  return 0;
}

static int test_builtin_component_icons(void)
{
  const LDKEditorIcon expected[] = {
      LDK_EDITOR_ICON_OBJECT, // Reserved index 0.
      LDK_EDITOR_ICON_TRANSFORM,
      LDK_EDITOR_ICON_GIZMO_CAMERA,
      LDK_EDITOR_ICON_MESH,
      LDK_EDITOR_ICON_LIGHT_POINT,
      LDK_EDITOR_ICON_LIGHT_SPOT,
      LDK_EDITOR_ICON_LIGHT_DIRECTIONAL,
      LDK_EDITOR_ICON_MESH,
      LDK_EDITOR_ICON_PARTICLE,
      LDK_EDITOR_ICON_POSTFX,
      LDK_EDITOR_ICON_TEXT,
      LDK_EDITOR_ICON_AUDIO,
      LDK_EDITOR_ICON_OBJECT,
      LDK_EDITOR_ICON_OBJECT, // Retired index 13.
      LDK_EDITOR_ICON_OBJECT,
      LDK_EDITOR_ICON_FILE_TYPE_ANIMATION,
      LDK_EDITOR_ICON_FILE_TYPE_MATERIAL,
      LDK_EDITOR_ICON_OBJECT,
      LDK_EDITOR_ICON_OBJECT,
      LDK_EDITOR_ICON_TERRAIN,
      LDK_EDITOR_ICON_OBJECT,
      LDK_EDITOR_ICON_COLLIDER,
      LDK_EDITOR_ICON_OBJECT,
      LDK_EDITOR_ICON_OBJECT, // Creature.
      LDK_EDITOR_ICON_OBJECT, // Creature limb.
      LDK_EDITOR_ICON_OBJECT, // Creature socket.
      LDK_EDITOR_ICON_OBJECT, // Creature chain.
      LDK_EDITOR_ICON_OBJECT, // Creature chain node.
      LDK_EDITOR_ICON_OBJECT, // Character controller.
      LDK_EDITOR_ICON_OBJECT, // Occlusion reveal.
  };

  ASSERT_EQ(sizeof(expected) / sizeof(expected[0]),
      LDK_BUILTIN_COMPONENT_TYPE_COUNT);
  for (u32 i = 0; i < LDK_BUILTIN_COMPONENT_TYPE_COUNT; ++i)
  {
    const LDKEditorComponentInfo *info = &ldk_editor_component_infos[i];
    ASSERT_EQ(info->type, (i == 0u || i == 13u) ? 0u : UINT32_MAX - i);
    ASSERT_EQ(info->icon, expected[i]);
  }
  ASSERT_EQ(ldki_builtin_component_type_from_serialized(0x8296452Au),
      LDK_BUILTIN_COMPONENT_TYPE_SPRING_ARM);
  ASSERT_EQ(ldki_builtin_component_type_from_serialized(0x2A36461Au),
      LDK_COMPONENT_TYPE_COLLIDER);
  ASSERT_EQ(ldki_builtin_component_type_from_serialized(123u), 123u);
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_builtin_component_icons),
      X_TEST(test_box_geometry),
      X_TEST(test_round_geometry),
      X_TEST(test_mesh_preview_lifetime),
      X_TEST(test_show_all_geometry),
      X_TEST(test_show_all_mesh_cache),
  };
  int result = x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
  ldki_editor_collider_gizmo_release(&s_editor);
  if (s_owners) x_array_destroy(s_owners);
  return result;
}
