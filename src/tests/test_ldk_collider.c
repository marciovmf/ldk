/* Exercise the Collider without initializing the renderer or loading a game. */
#include <stddef.h>
#define X_IMPL_HPOOL
#define X_IMPL_TEST
#include <stdx/stdx_hpool.h>
#include <stdx/stdx_test.h>
#include <component/ldk_collider.h>
#include <component/ldk_mesh_source.h>
#include <ldk_mesh_asset.h>
#include <module/ldk_ecs.h>

#include <math.h>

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

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_defaults_and_attach),
      X_TEST(test_shape_validation),
      X_TEST(test_mesh_file),
      X_TEST(test_from_mesh_source),
  };
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
