/* Exercise the Collider without initializing the renderer or loading a game. */
#include <stddef.h>
#define X_IMPL_MATH
#define X_IMPL_HPOOL
#define X_IMPL_TEST
#include <stdx/stdx_hpool.h>
#include <stdx/stdx_math.h>
#include <stdx/stdx_test.h>
#include <component/ldk_collider.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_transform.h>
#include <ldk_mesh_asset.h>
#include <module/ldk_ecs.h>

#include <float.h>
#include <math.h>
#include <string.h>

static LDKAssetManager s_assets;
static LDKMeshSource s_source;
static bool s_has_source;
static const LDKEntity s_owner = {1u, 1u};
static const LDKAssetMesh s_mesh_asset = {{2u, 1u}};
static LDKMeshVertex s_vertices[3];
static u32 s_indices[] = {0u, 1u, 2u};
static LDKMeshData s_mesh[2];

LDKAssetMesh ldk_asset_mesh_null(void)
{
  LDKAssetMesh asset = {x_handle_null()};
  return asset;
}

const void *ldk_ecs_component_get_const(LDKEntity entity, u32 type)
{
  if (s_has_source && entity.index == s_owner.index &&
      entity.version == s_owner.version && type == LDK_COMPONENT_TYPE_MESH_SOURCE)
  {
    return &s_source;
  }
  return NULL;
}

const LDKMeshData *ldk_asset_manager_mesh_data_at(
    LDKAssetManager *assets, LDKAssetMesh asset, u32 index)
{
  if (assets == &s_assets && asset.h.index == s_mesh_asset.h.index &&
      asset.h.version == s_mesh_asset.h.version && index < 2u)
  {
    return &s_mesh[index];
  }
  return NULL;
}

static void s_setup(void)
{
  s_source = (LDKMeshSource){0};
  s_source.source_asset = s_mesh_asset;
  s_source.mesh_index = 1u;
  s_has_source = true;
  s_mesh[0] = (LDKMeshData){s_vertices, 3u, s_indices, 3u, false};
  s_mesh[1] = s_mesh[0];
}

static int test_defaults_and_attach(void)
{
  LDKCollider collider = ldk_collider_make_default();
  ASSERT_EQ(collider.shape, LDK_COLLIDER_SHAPE_SPHERE);
  ASSERT_TRUE(ldk_collider_is_valid(&collider));
  ASSERT_TRUE(x_handle_is_null(collider.mesh_asset.h));
  ASSERT_TRUE(collider.radius == 0.5f);

  LDKComponentDesc desc = ldk_collider_component_desc(16u);
  ASSERT_EQ(desc.type, LDK_COMPONENT_TYPE_COLLIDER);
  ASSERT_EQ(desc.entry_size, sizeof(LDKCollider));
  ASSERT_EQ(desc.initial_capacity, 16u);
  ASSERT_EQ(desc.required_component_count, 1u);
  ASSERT_EQ(desc.required_components[0], LDK_COMPONENT_TYPE_TRANSFORM);
  ASSERT_TRUE(desc.destroy == NULL);

  LDKCollider copy = {0};
  ASSERT_TRUE(desc.attach(NULL, NULL, s_owner, &copy, 0u, NULL, NULL));
  ASSERT_TRUE(ldk_collider_is_valid(&copy));
  collider.shape = LDK_COLLIDER_SHAPE_CAPSULE;
  collider.center.y = 1.0f;
  ASSERT_TRUE(desc.attach(NULL, NULL, s_owner, &copy, 0u, &collider, NULL));
  ASSERT_EQ(copy.shape, LDK_COLLIDER_SHAPE_CAPSULE);
  ASSERT_TRUE(copy.center.y == 1.0f);
  ASSERT_FALSE(desc.attach(NULL, NULL, s_owner, NULL, 0u, NULL, NULL));
  return 0;
}

static int test_shape_validation(void)
{
  LDKCollider collider = ldk_collider_make_default();
  ASSERT_FALSE(ldk_collider_is_valid(NULL));
  collider.radius = 0.0f;
  ASSERT_FALSE(ldk_collider_is_valid(&collider));
  collider.radius = NAN;
  ASSERT_FALSE(ldk_collider_is_valid(&collider));
  collider.shape = LDK_COLLIDER_SHAPE_AABB;
  ASSERT_TRUE(ldk_collider_is_valid(&collider));
  collider.shape = LDK_COLLIDER_SHAPE_OBB;
  ASSERT_TRUE(ldk_collider_is_valid(&collider));
  collider.half_extents.z = -1.0f;
  ASSERT_FALSE(ldk_collider_is_valid(&collider));
  collider.shape = LDK_COLLIDER_SHAPE_CAPSULE;
  collider.radius = 0.5f;
  collider.height = 1.0f;
  ASSERT_TRUE(ldk_collider_is_valid(&collider));
  collider.height = 0.9f;
  ASSERT_FALSE(ldk_collider_is_valid(&collider));
  collider.height = INFINITY;
  ASSERT_FALSE(ldk_collider_is_valid(&collider));
  collider.shape = LDK_COLLIDER_SHAPE_MESH_FILE;
  ASSERT_FALSE(ldk_collider_is_valid(&collider));
  collider.mesh_asset = s_mesh_asset;
  ASSERT_TRUE(ldk_collider_is_valid(&collider));
  collider.shape = LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE;
  ASSERT_TRUE(ldk_collider_is_valid(&collider));
  collider.center.x = NAN;
  ASSERT_FALSE(ldk_collider_is_valid(&collider));
  collider.center.x = 0.0f;
  collider.shape = (LDKColliderShape)99;
  ASSERT_FALSE(ldk_collider_is_valid(&collider));
  return 0;
}

static int test_mesh_file(void)
{
  s_setup();
  LDKCollider collider = ldk_collider_make_default();
  ASSERT_TRUE(ldk_collider_mesh_data_get(&s_assets, s_owner, &collider) == NULL);
  collider.shape = LDK_COLLIDER_SHAPE_MESH_FILE;
  ASSERT_TRUE(ldk_collider_mesh_data_get(&s_assets, s_owner, &collider) == NULL);

  /* A standalone asset does not require the presence of a MeshSource. */
  s_has_source = false;
  collider.mesh_asset = s_mesh_asset;
  collider.mesh_index = 0u;
  ASSERT_TRUE(ldk_collider_mesh_data_get(&s_assets, s_owner, &collider) ==
      &s_mesh[0]);
  collider.mesh_index = 1u;
  ASSERT_TRUE(ldk_collider_mesh_data_get(&s_assets, s_owner, &collider) ==
      &s_mesh[1]);
  ASSERT_TRUE(ldk_collider_mesh_data_get(NULL, s_owner, &collider) == NULL);
  s_mesh[1].index_count = 2u;
  ASSERT_TRUE(ldk_collider_mesh_data_get(&s_assets, s_owner, &collider) == NULL);
  collider.mesh_index = 2u;
  ASSERT_TRUE(ldk_collider_mesh_data_get(&s_assets, s_owner, &collider) == NULL);
  collider.mesh_index = 0u;
  collider.mesh_asset.h.version++;
  ASSERT_TRUE(ldk_collider_mesh_data_get(&s_assets, s_owner, &collider) == NULL);
  return 0;
}

static int test_from_mesh_source(void)
{
  s_setup();
  LDKCollider collider = ldk_collider_make_default();
  collider.shape = LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE;
  ASSERT_TRUE(ldk_collider_mesh_data_get(&s_assets, s_owner, &collider) ==
      &s_mesh[1]);
  s_source.mesh_index = 0u;
  ASSERT_TRUE(ldk_collider_mesh_data_get(&s_assets, s_owner, &collider) ==
      &s_mesh[0]);
  s_source.mesh_index = 2u;
  ASSERT_TRUE(ldk_collider_mesh_data_get(&s_assets, s_owner, &collider) == NULL);
  s_source.source_asset = ldk_asset_mesh_null();
  ASSERT_TRUE(ldk_collider_mesh_data_get(&s_assets, s_owner, &collider) == NULL);
  s_has_source = false;
  ASSERT_TRUE(ldk_collider_mesh_data_get(&s_assets, s_owner, &collider) == NULL);
  return 0;
}

static int test_fit_box_and_sphere(void)
{
  LDKMeshVertex vertices[] = {
      {.position = {2.0f, -3.0f, 5.0f}},
      {.position = {6.0f, 1.0f, 7.0f}},
      {.position = {4.0f, -1.0f, 6.0f}},
      {.position = {4.0f, -1.0f, 6.0f}},
  };
  LDKMeshData mesh = {vertices, 4u, NULL, 0u, false};
  LDKCollider collider = ldk_collider_make_default();
  collider.mesh_asset = s_mesh_asset;
  collider.mesh_index = 7u;
  collider.shape = LDK_COLLIDER_SHAPE_AABB;
  ASSERT_TRUE(ldk_collider_fit_mesh(&collider, &mesh));
  ASSERT_TRUE(collider.center.x == 4.0f && collider.center.y == -1.0f &&
      collider.center.z == 6.0f);
  ASSERT_TRUE(collider.half_extents.x == 2.0f &&
      collider.half_extents.y == 2.0f && collider.half_extents.z == 1.0f);
  collider.shape = LDK_COLLIDER_SHAPE_OBB;
  collider.half_extents = (Vec3){0};
  ASSERT_TRUE(ldk_collider_fit_mesh(&collider, &mesh));
  ASSERT_EQ(collider.shape, LDK_COLLIDER_SHAPE_OBB);
  ASSERT_TRUE(collider.half_extents.x == 2.0f &&
      collider.half_extents.y == 2.0f && collider.half_extents.z == 1.0f);

  collider.shape = LDK_COLLIDER_SHAPE_SPHERE;
  ASSERT_TRUE(ldk_collider_fit_mesh(&collider, &mesh));
  ASSERT_TRUE(collider.radius == 3.0f);
  ASSERT_EQ(collider.mesh_asset.h.index, s_mesh_asset.h.index);
  ASSERT_EQ(collider.mesh_asset.h.version, s_mesh_asset.h.version);
  ASSERT_EQ(collider.mesh_index, 7u);
  /* The farthest vertex, not the diagonal of an empty bounding-box corner. */
  vertices[0].position = (Vec3){0.0f, 0.0f, 3.0f};
  vertices[1].position = (Vec3){2.0f, 0.0f, 3.0f};
  vertices[2].position = (Vec3){1.0f, 1.0f, 3.0f};
  vertices[3].position = (Vec3){1.0f, -1.0f, 3.0f};
  ASSERT_TRUE(ldk_collider_fit_mesh(&collider, &mesh));
  ASSERT_TRUE(collider.center.x == 1.0f && collider.center.y == 0.0f &&
      collider.center.z == 3.0f);
  ASSERT_TRUE(collider.radius == 1.0f);
  return 0;
}

static int test_fit_capsule(void)
{
  LDKMeshVertex vertices[] = {
      {.position = {5.0f, 6.0f, -2.0f}},
      {.position = {3.0f, 4.0f, -2.0f}},
      {.position = {4.0f, 5.0f, -1.0f}},
      {.position = {4.0f, 5.0f, -3.0f}},
      {.position = {4.0f, 7.0f, -2.0f}},
      {.position = {4.0f, 3.0f, -2.0f}},
  };
  LDKMeshData mesh = {vertices, 6u, NULL, 0u, false};
  LDKCollider collider = ldk_collider_make_default();
  collider.shape = LDK_COLLIDER_SHAPE_CAPSULE;
  ASSERT_TRUE(ldk_collider_fit_mesh(&collider, &mesh));
  ASSERT_TRUE(collider.center.x == 4.0f && collider.center.y == 5.0f &&
      collider.center.z == -2.0f);
  ASSERT_TRUE(collider.radius == 1.0f && collider.height == 4.0f);
  /* Wider, asymmetric geometry must still be contained by the Y capsule. */
  vertices[0].position = (Vec3){6.0f, 7.0f, -1.0f};
  ASSERT_TRUE(ldk_collider_fit_mesh(&collider, &mesh));
  double half_segment = (double)collider.height * 0.5 - collider.radius;
  for (u32 i = 0u; i < mesh.vertex_count; ++i)
  {
    Vec3 point = mesh.vertices[i].position;
    double x = (double)point.x - collider.center.x;
    double y = fmax(0.0, fabs((double)point.y - collider.center.y) - half_segment);
    double z = (double)point.z - collider.center.z;
    ASSERT_TRUE(x * x + y * y + z * z <=
        (double)collider.radius * collider.radius + 1e-10);
  }
  return 0;
}

static int test_fit_invalid_and_degenerate(void)
{
  LDKMeshVertex vertices[] = {{.position = {2.0f, 4.0f, 6.0f}},
      {.position = {2.0f, 4.0f, 6.0f}}};
  LDKMeshData mesh = {vertices, 2u, NULL, 0u, false};
  LDKCollider collider = ldk_collider_make_default();
  for (u32 shape = LDK_COLLIDER_SHAPE_SPHERE;
      shape <= LDK_COLLIDER_SHAPE_CAPSULE; ++shape)
  {
    collider.shape = (LDKColliderShape)shape;
    ASSERT_TRUE(ldk_collider_fit_mesh(&collider, &mesh));
    ASSERT_TRUE(ldk_collider_is_valid(&collider));
    ASSERT_TRUE(collider.center.x == 2.0f && collider.center.y == 4.0f &&
        collider.center.z == 6.0f);
  }

  collider.shape = LDK_COLLIDER_SHAPE_SPHERE;
  LDKCollider before = collider;
  ASSERT_FALSE(ldk_collider_fit_mesh(NULL, &mesh));
  ASSERT_FALSE(ldk_collider_fit_mesh(&collider, NULL));
  mesh.vertex_count = 0u;
  ASSERT_FALSE(ldk_collider_fit_mesh(&collider, &mesh));
  mesh.vertex_count = 2u;
  vertices[1].position.x = NAN;
  ASSERT_FALSE(ldk_collider_fit_mesh(&collider, &mesh));
  vertices[0].position = (Vec3){-FLT_MAX, -FLT_MAX, -FLT_MAX};
  vertices[1].position = (Vec3){FLT_MAX, FLT_MAX, FLT_MAX};
  ASSERT_FALSE(ldk_collider_fit_mesh(&collider, &mesh));
  ASSERT_TRUE(memcmp(&collider, &before, sizeof(collider)) == 0);
  collider.shape = LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE;
  before = collider;
  ASSERT_FALSE(ldk_collider_fit_mesh(&collider, &mesh));
  ASSERT_TRUE(memcmp(&collider, &before, sizeof(collider)) == 0);
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_defaults_and_attach),
      X_TEST(test_shape_validation),
      X_TEST(test_mesh_file),
      X_TEST(test_from_mesh_source),
      X_TEST(test_fit_box_and_sphere),
      X_TEST(test_fit_capsule),
      X_TEST(test_fit_invalid_and_degenerate),
  };
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
