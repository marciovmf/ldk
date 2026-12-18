/* CPU-only tests using the real raycast/Collider code and synthetic ECS. */
#include <stddef.h>
#define X_IMPL_MATH
#define X_IMPL_ARRAY
#define X_IMPL_HPOOL
#define X_IMPL_TEST
#include <stdx/stdx_math.h>
#include <stdx/stdx_array.h>
#include <stdx/stdx_hpool.h>
#include <stdx/stdx_test.h>
#include <ldk_spatial_query.h>
#include <ldk.h>
#include <ldk_mesh_asset.h>
#include <component/ldk_collider.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_transform.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>

#include <math.h>
#include <string.h>

typedef struct TestOwner
{
  LDKEntity entity;
  Mat4 world;
  LDKCollider collider;
  u16 flags;
  u8 layer;
  bool enabled;
  bool alive;
} TestOwner;

static LDKECS s_ecs;
static LDKAssetManager s_assets;
static XArray *s_owners;
static TestOwner s_objects[4];
static bool s_initialized = true;
static bool s_graph_ok = true;
static u32 s_graph_updates;
static u32 s_mesh_queries;
static LDKAssetMesh s_mesh_asset = {{2u, 1u}};
static LDKMeshSource s_mesh_source;
static LDKMeshVertex s_vertices[3];
static u32 s_indices[] = {0, 1, 2};
static LDKMeshData s_mesh;

static TestOwner *s_find(LDKEntity entity)
{
  for (u32 i = 0; i < 4; ++i)
  {
    TestOwner *object = &s_objects[i];
    if (object->alive && object->entity.index == entity.index &&
        object->entity.version == entity.version)
    {
      return object;
    }
  }
  return NULL;
}

bool ldk_engine_is_initialized(void)
{
  return s_initialized;
}

void *ldk_module_get(LDKModuleType type)
{
  return type == LDK_MODULE_ASSET_MANAGER ? &s_assets : NULL;
}

LDKEntityRegistry *ldk_ecs_entity_registry_get(void)
{
  return &s_ecs.entity;
}

LDKComponentRegistry *ldk_ecs_component_registry_get(void)
{
  return &s_ecs.component;
}

XArray *ldk_component_owners_get(LDKComponentRegistry *registry, u32 type)
{
  return registry == &s_ecs.component && type == LDK_COMPONENT_TYPE_COLLIDER
      ? s_owners : NULL;
}

bool ldk_entity_is_alive(LDKEntityRegistry *registry, LDKEntity entity)
{
  return registry == &s_ecs.entity && s_find(entity) != NULL;
}

bool ldk_entity_internal_flags_has(
    LDKEntityRegistry *registry, LDKEntity entity, u16 flags)
{
  TestOwner *object = s_find(entity);
  return registry == &s_ecs.entity && object &&
      (object->flags & flags) == flags;
}

u16 ldk_entity_layer_mask_get(LDKEntityRegistry *registry, LDKEntity entity)
{
  TestOwner *object = s_find(entity);
  return registry == &s_ecs.entity && object ? (u16)(1u << object->layer) : 0;
}

bool ldk_ecs_component_is_enabled(LDKEntity entity, u32 type)
{
  TestOwner *object = s_find(entity);
  return object && type == LDK_COMPONENT_TYPE_COLLIDER && object->enabled;
}

const void *ldk_ecs_component_get_const(LDKEntity entity, u32 type)
{
  TestOwner *object = s_find(entity);
  if (!object)
  {
    return NULL;
  }
  if (type == LDK_COMPONENT_TYPE_COLLIDER)
  {
    return &object->collider;
  }
  if (type == LDK_COMPONENT_TYPE_MESH_SOURCE)
  {
    return &s_mesh_source;
  }
  return NULL;
}

bool ldk_scenegraph_update(float dt)
{
  (void)dt;
  ++s_graph_updates;
  return s_graph_ok;
}

bool ldk_transform_get_world_matrix(LDKEntity entity, Mat4 *out)
{
  TestOwner *object = s_find(entity);
  if (!object)
  {
    return false;
  }
  *out = object->world;
  return true;
}

LDKAssetMesh ldk_asset_mesh_null(void)
{
  LDKAssetMesh asset = {x_handle_null()};
  return asset;
}

const LDKMeshData *ldk_asset_manager_mesh_data_at(
    LDKAssetManager *assets, LDKAssetMesh asset, u32 index)
{
  ++s_mesh_queries;
  return assets == &s_assets && asset.h.index == s_mesh_asset.h.index &&
      asset.h.version == s_mesh_asset.h.version && index == 0 ? &s_mesh : NULL;
}

static void s_setup(void)
{
  if (s_owners)
  {
    x_array_destroy(s_owners);
  }
  s_owners = x_array_create(sizeof(LDKEntity), 4);
  memset(s_objects, 0, sizeof(s_objects));
  s_initialized = true;
  s_graph_ok = true;
  s_graph_updates = 0;
  s_mesh_queries = 0;
  s_mesh_source.source_asset = s_mesh_asset;
  s_mesh_source.mesh_index = 0;
  s_vertices[0].position = (Vec3){-1, -1, 0};
  s_vertices[1].position = (Vec3){1, -1, 0};
  s_vertices[2].position = (Vec3){0, 1, 0};
  s_mesh = (LDKMeshData){s_vertices, 3, s_indices, 3, false};
}

static TestOwner *s_add(u32 index, Mat4 world, u8 layer)
{
  TestOwner *object = &s_objects[index];
  object->entity = (LDKEntity){index + 1u, 1u};
  object->collider = ldk_collider_make_default();
  object->world = world;
  object->layer = layer;
  object->enabled = object->alive = true;
  x_array_add(s_owners, &object->entity);
  return object;
}

static bool s_near(float a, float b)
{
  return fabsf(a - b) < 0.0001f;
}

static int test_sphere(void)
{
  LDKRaycastHit hit = {0};
  LDKRay ray = {{-3, 0, 0}, {2, 0, 0}};
  ASSERT_TRUE(ldk_raycast_sphere(ray, (Vec3){0}, 1, &hit));
  ASSERT_TRUE(s_near(hit.distance, 2) && s_near(hit.normal.x, -1));
  ASSERT_EQ(hit.triangle_index, UINT32_MAX);
  ray.origin = (Vec3){0};
  ASSERT_TRUE(ldk_raycast_sphere(ray, (Vec3){0}, 1, &hit));
  ASSERT_TRUE(s_near(hit.distance, 1) && s_near(hit.normal.x, 1));
  ray.origin = (Vec3){-3, 1, 0};
  ASSERT_TRUE(ldk_raycast_sphere(ray, (Vec3){0}, 1, &hit));
  ASSERT_TRUE(s_near(hit.distance, 3) && s_near(hit.normal.y, 1));
  ray.origin.y = 2;
  ASSERT_FALSE(ldk_raycast_sphere(ray, (Vec3){0}, 1, &hit));
  ASSERT_TRUE(s_near(hit.distance, 3));
  ray.direction.x = NAN;
  ASSERT_FALSE(ldk_raycast_sphere(ray, (Vec3){0}, 1, &hit));
  return 0;
}

static int test_aabb(void)
{
  LDKRaycastHit hit;
  Vec3 min = {-1, -1, -1}, max = {1, 1, 1};
  LDKRay ray = {{3, 0, 0}, {-1, 0, 0}};
  ASSERT_TRUE(ldk_raycast_aabb(ray, min, max, &hit));
  ASSERT_TRUE(s_near(hit.distance, 2) && s_near(hit.normal.x, 1));
  ray.origin = (Vec3){0};
  ASSERT_TRUE(ldk_raycast_aabb(ray, min, max, &hit));
  ASSERT_TRUE(s_near(hit.distance, 1) && s_near(hit.normal.x, -1));
  ray.origin.y = 2;
  ASSERT_FALSE(ldk_raycast_aabb(ray, min, max, &hit));
  ASSERT_FALSE(ldk_raycast_aabb(ray, max, min, NULL));
  ray.origin = (Vec3){3, 0, 0};
  ray.direction = (Vec3){1, 0, 0};
  ASSERT_FALSE(ldk_raycast_aabb(ray, min, max, NULL));
  return 0;
}

static int test_capsule(void)
{
  Vec3 a = {0, -1, 0}, b = {0, 1, 0};
  LDKRaycastHit hit;
  LDKRay ray = {{3, 0, 0}, {-1, 0, 0}};
  ASSERT_TRUE(ldk_raycast_capsule(ray, a, b, 0.5f, &hit));
  ASSERT_TRUE(s_near(hit.distance, 2.5f) && s_near(hit.normal.x, 1));
  ray = (LDKRay){{0, 3, 0}, {0, -1, 0}};
  ASSERT_TRUE(ldk_raycast_capsule(ray, a, b, 0.5f, &hit));
  ASSERT_TRUE(s_near(hit.distance, 1.5f) && s_near(hit.normal.y, 1));
  ray.origin = (Vec3){0};
  ASSERT_TRUE(ldk_raycast_capsule(ray, a, b, 0.5f, &hit));
  ASSERT_TRUE(s_near(hit.distance, 1.5f) && s_near(hit.normal.y, -1));
  ASSERT_TRUE(ldk_raycast_capsule(ray, a, a, 0.5f, &hit));
  ASSERT_TRUE(s_near(hit.distance, 0.5f));
  ray.origin = (Vec3){1, 3, 0};
  ASSERT_FALSE(ldk_raycast_capsule(ray, a, b, 0.5f, NULL));
  return 0;
}

static int test_affine_primitives(void)
{
  LDKRaycastHit hit;
  LDKRay ray = {{5, 0, 0}, {-1, 0, 0}};
  Mat4 world = mat4_scale((Vec3){-2, 0.5f, 3});
  ASSERT_TRUE(ldk_raycast_sphere_transformed(ray, 1, world, &hit));
  ASSERT_TRUE(s_near(hit.distance, 3) && s_near(hit.normal.x, 1));
  ASSERT_TRUE(ldk_raycast_capsule_transformed(ray, (Vec3){0, -1, 0},
      (Vec3){0, 1, 0}, 1, world, &hit));
  ASSERT_TRUE(s_near(hit.distance, 3));
  world = mat4_scale((Vec3){0.01f, 0.01f, 0.01f});
  ASSERT_TRUE(ldk_raycast_obb(ray, (Vec3){1, 1, 1}, world, &hit));
  ASSERT_TRUE(s_near(hit.distance, 4.99f));
  world = mat4_rot_z(STDXM_PI * 0.5f);
  ASSERT_TRUE(ldk_raycast_obb(ray, (Vec3){1, 2, 1}, world, &hit));
  ASSERT_TRUE(s_near(hit.distance, 3) && s_near(hit.normal.x, 1));
  world = mat4_identity();
  world.m[4] = 0.5f; /* Affine shear, e.g. a scaled parent. */
  ASSERT_TRUE(ldk_raycast_obb(ray, (Vec3){1, 1, 1}, world, &hit));
  ASSERT_TRUE(s_near(hit.distance, 4));
  ASSERT_TRUE(s_near(hit.normal.x, 2.0f / sqrtf(5.0f)));
  ASSERT_TRUE(s_near(hit.normal.y, -1.0f / sqrtf(5.0f)));
  ASSERT_FALSE(ldk_raycast_obb(ray, (Vec3){1, 1, 1},
      mat4_scale((Vec3){1, 0, 1}), NULL));
  return 0;
}

static int test_scene_filters(void)
{
  s_setup();
  TestOwner *near_object = s_add(0, mat4_translate((Vec3){0, 0, 2}), 1);
  TestOwner *far_object = s_add(1, mat4_translate((Vec3){0, 0, 5}), 0);
  TestOwner *editor = s_add(2, mat4_translate((Vec3){0, 0, 1}), 0);
  TestOwner *pending = s_add(3, mat4_translate((Vec3){0, 0, 1}), 0);
  editor->flags = LDK_ENTITY_INTERNAL_EDITOR;
  pending->flags = LDK_ENTITY_INTERNAL_PENDING_DELETE;

  LDKRay ray = {{0}, {0, 0, 1}};
  LDKSpatialRaycastHit hit;
  LDKEntity none = x_handle_null();
  ASSERT_TRUE(ldk_spatial_raycast(ray, 10, LDK_LAYER_MASK_ALL, none, &hit));
  ASSERT_EQ(hit.entity.index, near_object->entity.index);
  ASSERT_TRUE(s_near(hit.hit.distance, 1.5f));
  ASSERT_EQ(s_graph_updates, 1u);
  ASSERT_EQ(s_mesh_queries, 0u);
  ASSERT_TRUE(ldk_spatial_raycast(ray, 1.5f, LDK_LAYER_MASK_ALL, none, NULL));
  ASSERT_FALSE(ldk_spatial_raycast(ray, 1.49f, LDK_LAYER_MASK_ALL, none, NULL));
  ASSERT_TRUE(ldk_spatial_raycast(ray, 10, 1u, none, &hit));
  ASSERT_EQ(hit.entity.index, far_object->entity.index);
  ASSERT_TRUE(ldk_spatial_raycast(ray, 10, LDK_LAYER_MASK_ALL, near_object->entity, &hit));
  ASSERT_EQ(hit.entity.index, far_object->entity.index);
  near_object->enabled = false;
  ASSERT_TRUE(ldk_spatial_raycast(ray, 10, LDK_LAYER_MASK_ALL, none, &hit));
  ASSERT_EQ(hit.entity.index, far_object->entity.index);
  ASSERT_FALSE(ldk_spatial_raycast(ray, 4, LDK_LAYER_MASK_ALL, none, &hit));
  ASSERT_EQ(hit.entity.index, far_object->entity.index); /* miss preserves result */
  ASSERT_FALSE(ldk_spatial_raycast(ray, 10, 0, none, NULL));
  ASSERT_FALSE(ldk_spatial_raycast(ray, NAN, 1, none, NULL));
  ASSERT_FALSE(ldk_spatial_raycast(ray, -1, 1, none, NULL));
  ASSERT_FALSE(ldk_spatial_raycast((LDKRay){{0}, {0}}, 10, 1, none, NULL));
  s_graph_ok = false;
  ASSERT_FALSE(ldk_spatial_raycast(ray, 10, 1, none, NULL));
  s_initialized = false;
  ASSERT_FALSE(ldk_spatial_raycast(ray, 10, 1, none, NULL));
  return 0;
}

static int test_scene_shapes_and_local_center(void)
{
  s_setup();
  TestOwner *object = s_add(0, mat4_scale((Vec3){2, 1, 1}), 0);
  object->collider.center = (Vec3){2, 0, 0};
  object->collider.radius = 1;
  LDKRay ray = {{0}, {1, 0, 0}};
  LDKSpatialRaycastHit hit;
  LDKEntity none = x_handle_null();
  ASSERT_TRUE(ldk_spatial_raycast(ray, 10, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 2));
  object->collider.shape = LDK_COLLIDER_SHAPE_CAPSULE;
  object->collider.height = 4;
  ASSERT_TRUE(ldk_spatial_raycast(ray, 10, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 2));

  object->world = mat4_rot_z(STDXM_PI * 0.25f);
  object->collider.center = (Vec3){0};
  object->collider.half_extents = (Vec3){1, 1, 1};
  ray = (LDKRay){{-3, 1.3f, 0}, {1, 0, 0}};
  object->collider.shape = LDK_COLLIDER_SHAPE_AABB;
  ASSERT_TRUE(ldk_spatial_raycast(ray, 10, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 3 - sqrtf(2.0f)));
  object->collider.shape = LDK_COLLIDER_SHAPE_OBB;
  ASSERT_TRUE(ldk_spatial_raycast(ray, 10, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 4.3f - sqrtf(2.0f)));
  return 0;
}

static int test_scene_mesh_shapes(void)
{
  s_setup();
  TestOwner *object = s_add(0, mat4_translate((Vec3){0, 0, 4}), 0);
  object->collider.center = (Vec3){0, 0, 1};
  object->collider.shape = LDK_COLLIDER_SHAPE_MESH_FILE;
  object->collider.mesh_asset = s_mesh_asset;
  LDKRay ray = {{0}, {0, 0, 1}};
  LDKSpatialRaycastHit hit;
  ASSERT_TRUE(ldk_spatial_raycast(ray, 10, 1, x_handle_null(), &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 5));
  ASSERT_EQ(hit.hit.triangle_index, 0u);
  object->collider.shape = LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE;
  /* The synthetic MeshSource is disabled; only Collider enablement matters. */
  ASSERT_TRUE(ldk_spatial_raycast(ray, 10, 1, x_handle_null(), &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 5));
  object->enabled = false;
  ASSERT_FALSE(ldk_spatial_raycast(ray, 10, 1, x_handle_null(), NULL));
  ASSERT_EQ(s_mesh_queries, 2u);
  object->enabled = true;
  s_mesh_source.mesh_index = 99u;
  ASSERT_FALSE(ldk_spatial_raycast(ray, 10, 1, x_handle_null(), NULL));
  return 0;
}

static bool s_stop_after_first(LDKEntity entity, void *user)
{
  *(LDKEntity *)user = entity;
  return false;
}

static int test_spatial_overlaps(void)
{
  s_setup();
  TestOwner *first = s_add(0, mat4_identity(), 0);
  TestOwner *second = s_add(1, mat4_translate((Vec3){1, 0, 0}), 15);
  second->collider.shape = LDK_COLLIDER_SHAPE_OBB;
  LDKEntity none = x_handle_null(), found = none;
  Vec3 center = {0};
  ASSERT_EQ(ldk_spatial_overlap_sphere(center, 0.6f, UINT16_MAX, none,
      NULL, NULL), 2u);
  ASSERT_EQ(ldk_spatial_overlap_sphere(center, 0.6f, UINT16_MAX, none,
      s_stop_after_first, &found), 1u);
  ASSERT_EQ(found.index, first->entity.index);
  ASSERT_EQ(ldk_spatial_overlap_sphere(center, 0.4f, 0x8000, none,
      NULL, NULL), 0u);
  ASSERT_EQ(ldk_spatial_overlap_sphere(center, 0.5f, 0x8000, none,
      NULL, NULL), 1u);
  ASSERT_EQ(ldk_spatial_overlap_sphere(center, 1, 0, none, NULL, NULL), 0u);
  ASSERT_EQ(ldk_spatial_overlap_box(center, (Vec3){1, 1, 1}, quat_id(),
      UINT16_MAX, first->entity, NULL, NULL), 1u);
  ASSERT_EQ(ldk_spatial_overlap_capsule(center, (Vec3){0, 1, 0}, 0.1f,
      UINT16_MAX, none, NULL, NULL), 1u);
  second->enabled = false;
  ASSERT_EQ(ldk_spatial_overlap_sphere(center, 5, UINT16_MAX, none,
      NULL, NULL), 1u);
  ASSERT_EQ(ldk_spatial_overlap_box(center, (Vec3){-1, 1, 1}, quat_id(),
      UINT16_MAX, none, NULL, NULL), 0u);
  return 0;
}

static int test_spatial_casts(void)
{
  s_setup();
  TestOwner *object = s_add(0, mat4_translate((Vec3){0, 0, 5}), 0);
  LDKEntity none = x_handle_null();
  Vec3 origin = {0}, forward = {0, 0, 3};
  LDKSpatialRaycastHit hit = {0};
  for (u32 i = 0; i <= LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE; ++i)
  {
    object->collider.shape = (LDKColliderShape)i;
    object->collider.mesh_asset = s_mesh_asset;
    float expected = i >= LDK_COLLIDER_SHAPE_MESH_FILE ? 4.5f : 4.0f;
    ASSERT_TRUE(ldk_spatial_sphere_cast(origin, 0.5f, forward, 10, 1, none, &hit));
    ASSERT_TRUE(s_near(hit.hit.distance, expected));
    ASSERT_TRUE(s_near(hit.hit.position.z, expected + 0.5f));
    ASSERT_TRUE(hit.hit.normal.z < -0.99f);
    ASSERT_EQ(hit.hit.triangle_index,
        i >= LDK_COLLIDER_SHAPE_MESH_FILE ? 0u : UINT32_MAX);
    ASSERT_TRUE(ldk_spatial_box_cast(origin, (Vec3){0.5f, 0.5f, 0.5f},
        quat_id(), forward, 10, 1, none, &hit));
    ASSERT_TRUE(s_near(hit.hit.distance, expected));
    ASSERT_TRUE(ldk_spatial_capsule_cast((Vec3){0, -0.25f, 0},
        (Vec3){0, 0.25f, 0}, 0.5f, forward, 10, 1, none, &hit));
    ASSERT_TRUE(s_near(hit.hit.distance, expected));
    ASSERT_FALSE(ldk_spatial_sphere_cast(origin, 0.5f, forward,
        expected - 0.01f, 1, none, &hit));
    ASSERT_FALSE(ldk_spatial_sphere_cast((Vec3){3, 0, 0}, 0.5f, forward,
        10, 1, none, &hit));
    ASSERT_EQ(ldk_spatial_overlap_sphere((Vec3){0, 0, 5}, 0.25f,
        1, none, NULL, NULL), 1u);
  }
  object->collider.shape = LDK_COLLIDER_SHAPE_SPHERE;
  ASSERT_TRUE(ldk_spatial_sphere_cast((Vec3){0, 0, 5}, 1, forward, 0, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 0));
  ASSERT_FALSE(ldk_spatial_sphere_cast(origin, 1, origin, 10, 1, none, NULL));
  ASSERT_FALSE(ldk_spatial_sphere_cast(origin, 1, forward, 10, 1, object->entity, NULL));
  ASSERT_TRUE(ldk_spatial_sphere_cast((Vec3){0.6f, 0, 0}, 0.5f, forward,
      10, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 4.2f));
  return 0;
}

static int test_spatial_cast_precision(void)
{
  s_setup();
  TestOwner *object = s_add(0, mat4_identity(), 0);
  LDKSpatialRaycastHit hit;
  Vec3 origin = {0}, forward = {0, 0, 1};
  LDKEntity none = x_handle_null();
  for (u32 i = 0; i < 32; ++i)
  {
    float x = 0.03f * (float)i;
    object->world = mat4_translate((Vec3){x, 0, 900});
    ASSERT_TRUE(ldk_spatial_sphere_cast(origin, 0.5f, forward, 1000, 1, none, &hit));
    ASSERT_TRUE(s_near(hit.hit.distance, 900 - sqrtf(1 - x * x)));
  }

  object->world = mat4_translate((Vec3){0, 0, 6});
  object->collider.shape = LDK_COLLIDER_SHAPE_OBB;
  object->collider.half_extents = (Vec3){1, 1, 0.001f};
  Quat rotation = quat_axis_angle((Vec3){0, 1, 0}, STDXM_PI * 0.5f);
  Vec3 half = {1, 0.5f, 0.25f};
  ASSERT_TRUE(ldk_spatial_box_cast(origin, half, rotation, forward, 1000, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 4.999f));
  ASSERT_EQ(ldk_spatial_overlap_box((Vec3){0, 0, 5.2f}, half, rotation,
      1, none, NULL, NULL), 1u);
  ASSERT_EQ(ldk_spatial_overlap_box((Vec3){0, 0, 5.2f}, half, quat_id(),
      1, none, NULL, NULL), 0u);
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_sphere),
      X_TEST(test_aabb),
      X_TEST(test_capsule),
      X_TEST(test_affine_primitives),
      X_TEST(test_scene_filters),
      X_TEST(test_scene_shapes_and_local_center),
      X_TEST(test_scene_mesh_shapes),
      X_TEST(test_spatial_overlaps),
      X_TEST(test_spatial_casts),
      X_TEST(test_spatial_cast_precision),
  };
  int result = x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
  if (s_owners)
  {
    x_array_destroy(s_owners);
  }
  return result;
}
