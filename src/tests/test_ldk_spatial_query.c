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
#include "../ldk_terrain_geometry.h"
#include <ldk.h>
#include <ldk_mesh_asset.h>
#include <component/ldk_collider.h>
#include <component/ldk_character_movement.h>
#include <system/ldk_character_movement_system.h>
#include <system/ldk_grass_system.h>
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
  bool terrain_enabled;
} TestOwner;

static LDKECS s_ecs;
static LDKAssetManager s_assets;
static XArray *s_owners;
static TestOwner s_objects[4];
static XArray *s_terrain_owners;
static LDKTerrainComponent s_terrain[4];
static LDKImageInfo s_images[4];

bool ldki_terrain_query_heightmap(const LDKTerrainComponent *component,
    LDKImageInfo *out)
{
  *out = s_images[component - s_terrain];
  if (!out->pixels)
  {
    out->width = component->terrain.width;
    out->height = component->terrain.height;
  }
  return true;
}

static bool s_initialized = true;
static bool s_graph_ok = true;
static u32 s_graph_updates;
static u32 s_mesh_queries;
static LDKAssetMesh s_mesh_asset = {{2u, 1u}};
static LDKMeshSource s_mesh_source;
static LDKMeshVertex s_vertices[3];
static u32 s_indices[] = {0, 1, 2};
static LDKMeshData s_mesh;
static LDKCharacterMovement s_controller;
static LDKCharacterMovementSystem s_movement_system;
static LDKDecorationHit s_decoration;
static bool s_has_decoration;
static XLogger s_controller_logger;

/* The real query is supplied by GrassSystem; synthetic retained instance. */
u32 ldk_decoration_query_internal(LDKEntity terrain_entity,
    float x, float z, float radius, LDKDecorationQueryFn fn, void *user, ...)
{
  if (!s_has_decoration || terrain_entity.index != s_decoration.terrain_entity.index ||
      terrain_entity.version != s_decoration.terrain_entity.version ||
      hypotf(x - s_decoration.position.x, z - s_decoration.position.z) > radius)
    return 0;
  fn(&s_decoration, user);
  return 1;
}
static u32 s_shape_errors;

static void s_log(XLogLevel level, const char *message, void *user)
{
  (void)user;
  if (level == XLOG_LEVEL_ERROR && strstr(message, "Sphere or Capsule"))
  {
    ++s_shape_errors;
  }
}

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
  if (type == LDK_MODULE_LOG)
  {
    return &s_controller_logger;
  }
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
  if (registry == &s_ecs.component && type == LDK_COMPONENT_TYPE_TERRAIN)
  {
    return s_terrain_owners;
  }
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
  return object && ((type == LDK_COMPONENT_TYPE_COLLIDER && object->enabled) ||
      (type == LDK_COMPONENT_TYPE_TERRAIN && object->terrain_enabled) ||
      type == LDK_COMPONENT_TYPE_TRANSFORM ||
      (type == LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT && object == s_objects));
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
  if (type == LDK_COMPONENT_TYPE_TERRAIN)
  {
    return &s_terrain[object - s_objects];
  }
  if (type == LDK_COMPONENT_TYPE_MESH_SOURCE)
  {
    return &s_mesh_source;
  }
  return NULL;
}

void *ldk_ecs_component_get(LDKEntity entity, u32 type)
{
  return type == LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT &&
      s_find(entity) == s_objects ? &s_controller : NULL;
}

bool ldk_scenegraph_update_entity(LDKEntity entity)
{
  return s_find(entity) && s_graph_ok;
}

bool ldk_transform_set_world_position(LDKEntity entity, Vec3 position)
{
  TestOwner *object = s_find(entity);
  if (!object)
  {
    return false;
  }
  object->world.m[12] = position.x;
  object->world.m[13] = position.y;
  object->world.m[14] = position.z;
  return true;
}

bool ldk_transform_get_world_rotation(LDKEntity entity, Quat *rotation)
{
  TestOwner *object = s_find(entity);
  if (!object) return false;
  mat4_decompose(object->world, NULL, rotation, NULL);
  return true;
}
bool ldk_transform_set_world_rotation(LDKEntity entity, Quat rotation)
{
  TestOwner *object = s_find(entity);
  if (!object) return false;
  Vec3 position, scale;
  mat4_decompose(object->world, &position, NULL, &scale);
  object->world = mat4_mul(mat4_translate(position),
      mat4_mul(mat4_from_quat(rotation), mat4_scale(scale)));
  return true;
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
    x_array_destroy(s_terrain_owners);
  }
  if (s_controller.blocker_decorations)
  {
    x_array_destroy(s_controller.blocker_decorations);
    s_controller.blocker_decorations = NULL;
  }
  s_movement_system.terrain_entity = x_handle_null();
  s_has_decoration = false;
  memset(s_terrain, 0, sizeof(s_terrain));
  memset(s_images, 0, sizeof(s_images));
  s_terrain_owners = x_array_create(sizeof(LDKEntity), 4);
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

static int test_spatial_ground_contact(void)
{
  s_setup();
  TestOwner *floor = s_add(0, mat4_translate((Vec3){0, -0.5f, 0}), 0);
  floor->collider.shape = LDK_COLLIDER_SHAPE_AABB;
  floor->collider.half_extents = (Vec3){10, 0.5f, 10};
  LDKEntity none = x_handle_null();
  Vec3 a = {1, 0.5f, 2}, b = {1, 1.5f, 2};
  Vec3 right = {1, 0, 0}, up = {0, 1, 0}, down = {0, -1, 0};
  LDKSpatialContact contact;
  LDKSpatialRaycastHit hit;
  ASSERT_TRUE(ldk_spatial_contact_capsule(a, b, 0.5f, 1, none, &contact));
  ASSERT_TRUE(s_near(contact.position.y, 0));
  ASSERT_TRUE(s_near(contact.normal.y, 1));
  ASSERT_EQ(contact.penetration_depth, 0.0f);
  ASSERT_EQ(contact.triangle_index, UINT32_MAX);
  ASSERT_EQ(ldk_spatial_overlap_capsule(a, b, 0.5f, 1, none, NULL, NULL), 1u);
  ASSERT_TRUE(ldk_spatial_capsule_cast(a, b, 0.5f, down, 2, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.normal.y, 1));
  ASSERT_EQ(hit.hit.distance, 0.0f);
  ASSERT_FALSE(ldk_spatial_capsule_cast(a, b, 0.5f, up, 2, 1, none, &hit));
  ASSERT_FALSE(ldk_spatial_capsule_cast(a, b, 0.5f, right, 2, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.normal.y, 1));

  /* A non-blocking floor must not hide a later hit on the same cast. */
  TestOwner *wall = s_add(1, mat4_translate((Vec3){4, 1, 2}), 1);
  wall->collider.shape = LDK_COLLIDER_SHAPE_OBB;
  ASSERT_TRUE(ldk_spatial_capsule_cast(a, b, 0.5f, right, 5, 3, none, &hit));
  ASSERT_EQ(hit.entity.index, wall->entity.index);
  ASSERT_TRUE(s_near(hit.hit.distance, 2));
  ASSERT_TRUE(hit.hit.normal.x < -0.99f);
  ASSERT_FALSE(ldk_spatial_capsule_cast(a, b, 0.5f, right, 5, 1, none, &hit));

  a.y -= 0.125f;
  b.y -= 0.125f;
  ASSERT_TRUE(ldk_spatial_contact_capsule(a, b, 0.5f, 1, none, &contact));
  ASSERT_TRUE(s_near(contact.penetration_depth, 0.125f));
  ASSERT_TRUE(s_near(contact.normal.y, 1));
  ASSERT_TRUE(ldk_spatial_capsule_cast(a, b, 0.5f, right, 5, 1, none, &hit));
  ASSERT_EQ(hit.hit.distance, 0.0f);
  ASSERT_TRUE(s_near(hit.hit.normal.y, 1));
  Vec3 shift = vec3_mul(contact.normal, contact.penetration_depth);
  ASSERT_FALSE(ldk_spatial_capsule_cast(vec3_add(a, shift), vec3_add(b, shift),
      0.5f, right, 5, 1, none, NULL));
  return 0;
}

static int test_spatial_penetration(void)
{
  s_setup();
  LDKEntity none = x_handle_null();
  TestOwner *first = s_add(0, mat4_identity(), 0);
  TestOwner *second = s_add(1, mat4_translate((Vec3){0.25f, 0, 0}), 15);
  Vec3 center = {0.75f, 0, 0};
  LDKSpatialContact c;
  ASSERT_TRUE(ldk_spatial_contact_sphere(center, 0.5f, UINT16_MAX, none, &c));
  ASSERT_EQ(c.entity.index, second->entity.index);
  ASSERT_TRUE(s_near(c.penetration_depth, 0.5f));
  ASSERT_TRUE(s_near(c.position.x, 0.75f) && s_near(c.normal.x, 1));
  ASSERT_TRUE(ldk_spatial_contact_sphere(center, 0.5f, UINT16_MAX,
      second->entity, &c));
  ASSERT_EQ(c.entity.index, first->entity.index);
  ASSERT_TRUE(s_near(c.penetration_depth, 0.25f));
  ASSERT_FALSE(ldk_spatial_contact_sphere(center, 0.5f, 0, none, &c));
  ASSERT_FALSE(ldk_spatial_contact_sphere(center, -1, 1, none, &c));
  ASSERT_FALSE(ldk_spatial_contact_sphere((Vec3){4, 0, 0}, 0.5f, 1, none, &c));
  ASSERT_TRUE(s_near(c.penetration_depth, 0.25f)); /* Miss leaves output intact. */
  second->enabled = false;
  ASSERT_FALSE(ldk_spatial_contact_sphere(center, 0.5f, 0x8000, none, NULL));
  ASSERT_TRUE(ldk_spatial_contact_sphere((Vec3){0}, 0.5f, 1, none, &c));
  ASSERT_TRUE(s_near(c.penetration_depth, 1) && s_near(vec3_len(c.normal), 1));

  first->collider.shape = LDK_COLLIDER_SHAPE_OBB;
  first->collider.half_extents = (Vec3){1, 2, 3};
  first->world = mat4_rot_z(0.7f);
  Vec3 axis = mat4_mul_dir(first->world, (Vec3){1, 0, 0});
  Vec3 half = {0.25f, 0.25f, 0.25f};
  Quat rotation = quat_axis_angle((Vec3){0, 0, 1}, 0.7f);
  ASSERT_TRUE(ldk_spatial_contact_box(vec3_mul(axis, 0.5f), half, rotation,
      1, none, &c));
  ASSERT_TRUE(s_near(c.penetration_depth, 0.75f));
  ASSERT_TRUE(s_near(vec3_dot(c.normal, axis), 1));
  ASSERT_TRUE(s_near(vec3_dot(c.position, axis), 1));
  ASSERT_FALSE(ldk_spatial_box_cast(vec3_mul(axis, 1.25f), half, rotation,
      (Vec3){0, 0, 1}, 1, 1, none, NULL));
  return 0;
}

static int test_spatial_contact_targets(void)
{
  s_setup();
  TestOwner *object = s_add(0, mat4_identity(), 0);
  LDKEntity none = x_handle_null();
  LDKSpatialContact c;
  for (u32 i = 0; i <= LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE; ++i)
  {
    object->collider.shape = (LDKColliderShape)i;
    object->collider.mesh_asset = s_mesh_asset;
    bool mesh = i >= LDK_COLLIDER_SHAPE_MESH_FILE;
    float surface = mesh ? 0.0f : 0.5f;
    Vec3 center = {0, 0, surface + 0.375f};
    ASSERT_TRUE(ldk_spatial_contact_sphere(center, 0.5f, 1, none, &c));
    ASSERT_EQ(c.triangle_index, mesh ? 0u : UINT32_MAX);
    ASSERT_TRUE(s_near(c.penetration_depth, 0.125f));
    ASSERT_TRUE(s_near(c.normal.z, 1) && s_near(c.position.z, surface));
    center.z = surface + 0.5f;
    ASSERT_FALSE(ldk_spatial_sphere_cast(center, 0.5f, (Vec3){1, 0, 0},
        2, 1, none, NULL));
  }

  /* An ellipsoid touched by the corner of a box. */
  object->collider.shape = LDK_COLLIDER_SHAPE_SPHERE;
  object->world = mat4_scale((Vec3){2, 1, 1});
  Vec3 half = {0.5f, 0.5f, 0.5f};
  Vec3 p = {1.1f, 0.9f, 0};
  Vec3 normal = vec3_norm((Vec3){0.3f, 0.8f, 0});
  ASSERT_TRUE(ldk_spatial_contact_box(p, half, quat_id(), 1, none, &c));
  ASSERT_EQ(c.penetration_depth, 0.0f);
  ASSERT_TRUE(s_near(vec3_dot(c.normal, normal), 1));
  ASSERT_FALSE(ldk_spatial_box_cast(p, half, quat_id(),
      (Vec3){normal.y, -normal.x, 0}, 2, 1, none, NULL));
  return 0;
}

static LDKEntity s_character(float y)
{
  s_setup();
  s_controller = ldk_character_movement_make_default();
  TestOwner *owner = s_add(0, mat4_translate((Vec3){0, y, 0}), 0);
  owner->collider.shape = LDK_COLLIDER_SHAPE_CAPSULE;
  owner->collider.center.y = 1;
  owner->collider.height = 2;
  owner->collider.radius = 0.5f;
  return owner->entity;
}

static TestOwner *s_block(u32 index, Vec3 center, Vec3 half)
{
  TestOwner *owner = s_add(index, mat4_translate(center), 0);
  owner->collider.shape = LDK_COLLIDER_SHAPE_AABB;
  owner->collider.half_extents = half;
  return owner;
}

static TestOwner *s_floor(void)
{
  return s_block(1, (Vec3){0, -0.5f, 0}, (Vec3){10, 0.5f, 10});
}

static void s_tick(float dt)
{
  LDKEntityGroup group = {.entities = &s_objects[0].entity, .count = 1};
  ldk_character_movement_system_update(&s_movement_system, &group, dt);
}

static int test_controller_commands(void)
{
  LDKEntity e = s_character(0);
  LDKComponentDesc desc = ldk_character_movement_component_desc(4);
  ASSERT_EQ(desc.type, LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT);
  ASSERT_EQ(desc.required_component_count, 2u);
  ASSERT_EQ(desc.required_components[1], LDK_COMPONENT_TYPE_COLLIDER);
  LDKCharacterMovement copy = s_controller;
  copy.is_grounded = true;
  copy.velocity.x = 9;
  copy.use_gravity = false;
  ASSERT_TRUE(desc.attach(NULL, NULL, e, &s_controller, 0, &copy, NULL));
  ASSERT_FALSE(s_controller.is_grounded || s_controller.use_gravity);
  ASSERT_EQ(s_controller.velocity.x, 0.0f);
  ASSERT_FALSE(ldk_character_movement_move(e, (Vec3){NAN, 0, 0}));
  ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){1, 0, 0}));
  ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){0, 0, 2}));
  ASSERT_TRUE(ldk_character_movement_set_velocity(e, (Vec3){0, 2, 0}));
  s_tick(0);
  s_tick(0.5f);
  Vec3 d = ldk_character_movement_get_displacement(e);
  ASSERT_TRUE(s_near(d.x, 1) && s_near(d.y, 1) && s_near(d.z, 2));
  s_tick(0.5f);
  d = ldk_character_movement_get_displacement(e);
  ASSERT_TRUE(s_near(d.x, 0) && s_near(d.y, 1) && s_near(d.z, 0));
  s_objects[0].enabled = false;
  ASSERT_FALSE(ldk_character_movement_move(e, (Vec3){1, 0, 0}));
  s_tick(0.5f);
  ASSERT_EQ(s_objects[0].world.m[13], 2.0f);
  s_objects[0].enabled = true;
  s_objects[0].collider.shape = LDK_COLLIDER_SHAPE_OBB;
  s_shape_errors = 0;
  x_log_listener_set(&s_controller_logger, s_log, NULL);
  ASSERT_FALSE(ldk_character_movement_move(e, (Vec3){1, 0, 0}));
  s_tick(0.5f);
  s_tick(0.5f);
  x_log_listener_set(&s_controller_logger, NULL, NULL);
  ASSERT_EQ(s_shape_errors, 1u);
  ASSERT_EQ(s_objects[0].world.m[13], 2.0f);
  return 0;
}

static int test_controller_gravity(void)
{
  LDKEntity e = s_character(3);
  TestOwner *floor = s_floor();
  s_controller.terminal_velocity = 2;
  s_tick(1);
  ASSERT_FALSE(ldk_character_movement_is_grounded(e));
  ASSERT_EQ(ldk_character_movement_get_velocity(e).y, -2.0f);
  s_tick(1);
  ASSERT_TRUE(ldk_character_movement_is_grounded(e));
  ASSERT_TRUE(s_near(s_objects[0].world.m[13], 0.01f));
  ASSERT_TRUE(s_near(ldk_character_movement_get_ground_normal(e).y, 1));
  ASSERT_EQ(ldk_character_movement_get_ground_entity(e).index,
      floor->entity.index);
  ASSERT_FALSE(ldk_character_movement_jump(e, -1));
  ASSERT_TRUE(ldk_character_movement_jump(e, 5));
  ASSERT_FALSE(ldk_character_movement_jump(e, 5));
  ASSERT_TRUE(x_handle_is_null(ldk_character_movement_get_ground_entity(e)));
  s_tick(0.005f);
  ASSERT_FALSE(ldk_character_movement_is_grounded(e));
  s_block(2, (Vec3){0, 2.5f, 0}, (Vec3){2, 0.25f, 2});
  s_tick(0.1f);
  ASSERT_TRUE(ldk_character_movement_is_on_ceiling(e));
  ASSERT_TRUE(s_near(s_objects[0].world.m[13], 0.24f));
  ASSERT_EQ(ldk_character_movement_get_velocity(e).y, 0.0f);
  s_tick(0.5f);
  ASSERT_TRUE(ldk_character_movement_is_grounded(e));
  ASSERT_FALSE(ldk_character_movement_is_on_ceiling(e));
  floor->layer = 15;
  s_controller.collision_layer_mask = 1;
  s_tick(0.5f);
  ASSERT_FALSE(ldk_character_movement_is_grounded(e));
  ASSERT_TRUE(s_objects[0].world.m[13] < 0);
  return 0;
}

static int test_controller_wall_and_snap(void)
{
  LDKEntity e = s_character(-0.15f);
  TestOwner *floor = s_floor();
  s_block(2, (Vec3){2, 1, 0}, (Vec3){0.05f, 1, 10});
  ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){4, 0, 2}));
  s_tick(0.1f);
  ASSERT_EQ(s_graph_updates, 1u);
  ASSERT_TRUE(ldk_character_movement_is_grounded(e));
  ASSERT_TRUE(ldk_character_movement_is_on_wall(e));
  ASSERT_TRUE(fabsf(s_objects[0].world.m[12] - 1.44f) < 0.01f);
  ASSERT_TRUE(s_near(s_objects[0].world.m[13], 0.01f));
  ASSERT_TRUE(s_near(s_objects[0].world.m[14], 2));
  floor->world.m[14] = -7;
  s_block(3, (Vec3){0, -0.65f, 5}, (Vec3){10, 0.5f, 2});
  ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){0, 0, 2}));
  s_tick(0.016f);
  ASSERT_TRUE(ldk_character_movement_is_grounded(e));
  ASSERT_TRUE(s_near(s_objects[0].world.m[13], -0.14f));
  ASSERT_FALSE(ldk_character_movement_is_on_wall(e));
  return 0;
}

static int test_controller_ramp(void)
{
  for (int i = 0; i < 3; ++i)
  {
    float angle = i == 0 ? 30.0f : 60.0f;
    float radians = deg_to_rad(angle);
    LDKEntity e = s_character(0.5f / cosf(radians) - 0.5f);
    TestOwner *floor = s_floor();
    floor->collider.shape = LDK_COLLIDER_SHAPE_OBB;
    floor->world = mat4_mul(mat4_rot_z(radians), floor->world);
    s_controller.slide_on_steep_slopes = i != 2;
    float y = s_objects[0].world.m[13];
    s_tick(0.1f);
    if (i == 0)
    {
      ASSERT_TRUE(ldk_character_movement_is_grounded(e));
      ASSERT_TRUE(s_near(ldk_character_movement_get_slope_angle(e), angle));
      ASSERT_TRUE(s_near(s_objects[0].world.m[13], y));
      ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){0.4f, 0, 0}));
      s_tick(0.1f);
      ASSERT_TRUE(s_objects[0].world.m[13] > y + 0.1f);
      ASSERT_TRUE(ldk_character_movement_is_grounded(e));
    }
    else
    {
      ASSERT_FALSE(ldk_character_movement_is_grounded(e));
      ASSERT_TRUE(i == 1 ? s_objects[0].world.m[13] < y :
          s_near(s_objects[0].world.m[13], y));
      ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){1, 0, 0}));
      s_tick(0.1f);
      ASSERT_TRUE(s_objects[0].world.m[13] <= y + 0.001f);
      ASSERT_FALSE(ldk_character_movement_is_grounded(e));
    }
  }
  return 0;
}

static int test_controller_step(void)
{
  static const struct
  {
    float height;
    int frames;
    bool low_ceiling;
    bool climb;
  } cases[] = {
      {0.25f, 1, false, true},
      {0.60f, 1, false, false},
      {0.25f, 1, true, false},
      {0.25f, 30, false, true},
      {0.40f, 30, false, false},
      {0.25f, 30, true, false},
      {0.10f, 1, false, true},
  };
  for (u32 i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
  {
    LDKEntity e = s_character(0);
    s_floor();
    float h = cases[i].height;
    s_block(2, (Vec3){2, h / 2, 0}, (Vec3){1, h / 2, 2});
    if (cases[i].low_ceiling)
    {
      s_block(3, (Vec3){0, 2.2f, 0}, (Vec3){5, 0.1f, 2});
    }
    int frames = cases[i].frames;
    for (int j = 0; j < frames; ++j)
    {
      Vec3 delta = {1.5f / frames, 0, 0};
      ASSERT_TRUE(ldk_character_movement_move(e, delta));
      s_tick(0.016f);
    }
    if (cases[i].climb)
    {
      ASSERT_TRUE(s_near(s_objects[0].world.m[12], 1.5f));
      ASSERT_TRUE(s_near(s_objects[0].world.m[13], h + 0.01f));
      ASSERT_TRUE(ldk_character_movement_is_grounded(e));
    }
    else
    {
      ASSERT_TRUE(s_objects[0].world.m[12] < 0.6f);
      ASSERT_TRUE(ldk_character_movement_is_on_wall(e));
    }
  }
  return 0;
}

static int test_controller_sphere_and_ledge(void)
{
  LDKEntity e = s_character(1);
  TestOwner *owner = &s_objects[0];
  owner->collider.shape = LDK_COLLIDER_SHAPE_SPHERE;
  owner->collider.center.y = 0.5f;
  owner->world.m[0] = 2;
  owner->world.m[5] = 1;
  owner->world.m[10] = 1;
  s_floor();
  s_block(2, (Vec3){2, 1, 0}, (Vec3){0.05f, 1, 5});
  s_tick(0.5f);
  ASSERT_TRUE(ldk_character_movement_is_grounded(e));
  ASSERT_TRUE(s_near(owner->world.m[13], 0.01f));
  ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){12, 0, 0}));
  s_tick(0.016f);
  ASSERT_TRUE(s_near(owner->world.m[12], 0.94f));
  s_objects[2].enabled = false;
  ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){12, 0, 0}));
  s_tick(0.1f);
  ASSERT_FALSE(ldk_character_movement_is_grounded(e));
  ASSERT_TRUE(owner->world.m[13] < 0);
  return 0;
}

static int test_controller_no_snap(void)
{
  LDKEntity e = s_character(0);
  s_controller.snap_to_ground = false;
  TestOwner *floor = s_floor();
  floor->world.m[12] = -9;
  s_block(2, (Vec3){3, -0.65f, 0}, (Vec3){2, 0.5f, 2});
  ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){2, 0, 0}));
  s_tick(0.016f);
  ASSERT_FALSE(ldk_character_movement_is_grounded(e));
  ASSERT_TRUE(s_objects[0].world.m[13] > -0.01f);
  for (int i = 0; i < 30; ++i)
  {
    s_tick(0.016f);
  }
  ASSERT_TRUE(ldk_character_movement_is_grounded(e));
  ASSERT_TRUE(s_near(s_objects[0].world.m[13], -0.14f));
  return 0;
}

static int test_controller_mesh_ground(void)
{
  for (int i = 0; i < 2; ++i)
  {
    LDKEntity e = s_character(1.0f);
    TestOwner *floor = s_add(1, mat4_identity(), 0);
    floor->collider.mesh_asset = s_mesh_asset;
    floor->collider.shape = i ? LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE :
        LDK_COLLIDER_SHAPE_MESH_FILE;
    s_vertices[0].position = (Vec3){-10, 0, -10};
    s_vertices[1].position = (Vec3){0, 0, 10};
    s_vertices[2].position = (Vec3){10, 0, -10};
    s_tick(0.5f);
    ASSERT_TRUE(ldk_character_movement_is_grounded(e));
    ASSERT_EQ(ldk_character_movement_get_ground_entity(e).index,
        floor->entity.index);
    ASSERT_TRUE(s_near(s_objects[0].world.m[13], 0.01f));
    ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){1, 0, 0}));
    s_tick(0.016f);
    ASSERT_TRUE(s_near(s_objects[0].world.m[12], 1));
    ASSERT_TRUE(ldk_character_movement_is_grounded(e));
  }
  return 0;
}

static TestOwner *s_add_terrain(u32 i, Mat4 world, u8 layer)
{
  TestOwner *owner = &s_objects[i];
  /* Freshly allocated ECS handles have version zero. */
  owner->entity = (LDKEntity){i + 1u, 0u};
  owner->world = world;
  owner->alive = owner->terrain_enabled = true;
  owner->layer = layer;
  LDKTerrainComponent *component = &s_terrain[i];
  component->mesh_sample_step = 1;
  component->terrain.width = component->terrain.height = 16;
  component->terrain.center_on_origin = true;
  component->terrain.height_scale = component->terrain.cell_size = 1;
  x_array_add(s_terrain_owners, &owner->entity);
  return owner;
}

static int test_terrain_filters(void)
{
  s_setup();
  TestOwner *floor = s_add_terrain(0, mat4_identity(), 15);
  LDKEntity none = x_handle_null();
  LDKRay ray = {{0, 3, 0}, {0, -2, 0}};
  LDKSpatialRaycastHit hit = {0};
  ASSERT_FALSE(ldk_spatial_raycast(ray, 4, 1, none, &hit));
  ASSERT_FALSE(ldk_spatial_raycast(ray, 4, 0x8000, floor->entity, &hit));
  ASSERT_FALSE(ldk_spatial_raycast(ray, 2, 0x8000, none, &hit));
  ASSERT_TRUE(ldk_spatial_raycast(ray, 3, 0x8000, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 3) && s_near(hit.hit.normal.y, 1));
  TestOwner *upper = s_add_terrain(1, mat4_translate((Vec3){0, 1, 0}), 0);
  ASSERT_TRUE(ldk_spatial_raycast(ray, 4, LDK_LAYER_MASK_ALL, none, &hit));
  ASSERT_EQ(hit.entity.index, upper->entity.index);
  upper->terrain_enabled = false;
  ASSERT_TRUE(ldk_spatial_raycast(ray, 4, LDK_LAYER_MASK_ALL, none, &hit));
  ASSERT_EQ(hit.entity.index, floor->entity.index);
  floor->flags = LDK_ENTITY_INTERNAL_PENDING_DELETE;
  ASSERT_FALSE(ldk_spatial_raycast(ray, 4, LDK_LAYER_MASK_ALL, none, NULL));
  floor->flags = LDK_ENTITY_INTERNAL_EDITOR;
  ASSERT_FALSE(ldk_spatial_raycast(ray, 4, LDK_LAYER_MASK_ALL, none, NULL));
  floor->flags = 0;
  floor->collider = ldk_collider_make_default();
  floor->enabled = true;
  x_array_add(s_owners, &floor->entity);
  ASSERT_TRUE(ldk_spatial_raycast(ray, 4, 0x8000, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 2.5f));
  ASSERT_EQ(ldk_spatial_overlap_sphere((Vec3){0}, 1, 0x8000, none,
      NULL, NULL), 1u);
  floor->collider.center.y = -2;
  ASSERT_TRUE(ldk_spatial_raycast(ray, 6, 0x8000, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 3));
  ASSERT_EQ(ldk_spatial_overlap_sphere((Vec3){0}, 1, 0x8000, none,
      NULL, NULL), 1u);
  return 0;
}

static int test_terrain_shapes(void)
{
  s_setup();
  s_add_terrain(0, mat4_identity(), 0);
  LDKEntity none = x_handle_null();
  LDKSpatialRaycastHit hit;
  LDKSpatialContact contact;
  Vec3 down = {0, -1, 0}, half = {0.25f, 0.5f, 0.25f};
  Vec3 a = {0.2f, 2, 0.3f}, b = {0.2f, 3, 0.3f};
  ASSERT_TRUE(ldk_spatial_sphere_cast(a, 0.5f, down, 2, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 1.5f));
  ASSERT_TRUE(ldk_spatial_capsule_cast(a, b, 0.5f, down, 2, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 1.5f));
  ASSERT_TRUE(ldk_spatial_box_cast(a, half, quat_id(), down, 2, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 1.5f));
  a.y = 0.5f;
  ASSERT_FALSE(ldk_spatial_capsule_cast(a, b, 0.5f,
      (Vec3){1, 0, 1}, 8, 1, none, NULL));
  ASSERT_FALSE(ldk_spatial_sphere_cast(a, 0.5f,
      (Vec3){0, 1, 0}, 8, 1, none, NULL));
  ASSERT_TRUE(ldk_spatial_sphere_cast(a, 0.5f, down, 1, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.distance, 0));
  a.y = 0.3f;
  ASSERT_TRUE(ldk_spatial_contact_capsule(a, b, 0.5f, 1, none, &contact));
  ASSERT_TRUE(s_near(contact.penetration_depth, 0.2f));
  ASSERT_TRUE(s_near(contact.normal.y, 1));
  ASSERT_TRUE(ldk_spatial_contact_box(a, half, quat_id(), 1, none, &contact));
  ASSERT_TRUE(s_near(contact.penetration_depth, 0.2f));
  ASSERT_EQ(ldk_spatial_overlap_capsule(a, b, 0.5f, 1, none, NULL, NULL), 1u);
  ASSERT_EQ(ldk_spatial_overlap_box(a, half, quat_id(), 1, none,
      NULL, NULL), 1u);
  a.x = 8.6f;
  ASSERT_FALSE(ldk_spatial_contact_sphere(a, 0.5f, 1, none, &contact));
  a.x = 8.2f;
  ASSERT_TRUE(ldk_spatial_contact_sphere(a, 0.5f, 1, none, &contact));
  return 0;
}

static int test_terrain_grid(void)
{
  s_setup();
  Mat4 world = mat4_mul(mat4_translate((Vec3){5, 2, -3}),
      mat4_mul(mat4_rot_y(0.7f), mat4_scale((Vec3){2, 3, 1})));
  s_add_terrain(0, world, 0);
  LDKTerrain *t = &s_terrain[0].terrain;
  t->center_on_origin = false;
  t->origin_x = -2;
  t->origin_z = 1;
  t->width = 3;
  t->height = 2;
  t->height_channel = LDK_TERRAIN_CHANNEL_G;
  t->height_scale = 2;
  u16 pixels[3 * 2 * 4] = {0};
  pixels[4 * 2 + 1] = pixels[4 * 5 + 1] = 65535;
  s_images[0] = (LDKImageInfo){.width = 3, .height = 2, .channel_count = 4,
      .format = LDK_IMAGE_FORMAT_RGBA16_UNORM, .pixels = (u8 *)pixels};
  LDKEntity none = x_handle_null();
  LDKSpatialRaycastHit hit;
  LDKRay ray = {mat4_mul_point(world, (Vec3){-1, 4, 1.5f}), {0, -1, 0}};
  ASSERT_TRUE(ldk_spatial_raycast(ray, 20, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.position.y, 2));
  s_terrain[0].mesh_sample_step = 2;
  ASSERT_TRUE(ldk_spatial_raycast(ray, 20, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.position.y, 3.5f));
  ASSERT_TRUE(s_near(hit.hit.normal.y, 0.8f));
  ray.origin = mat4_mul_point(world, (Vec3){0.5f, 4, 2.25f});
  ASSERT_TRUE(ldk_spatial_raycast(ray, 20, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.position.y, 6.5f));
  ASSERT_EQ(hit.hit.triangle_index, 3u);
  memset(pixels, 0, sizeof(pixels));
  ASSERT_TRUE(ldk_spatial_raycast(ray, 20, 1, none, &hit));
  ASSERT_TRUE(s_near(hit.hit.position.y, 2));
  ray.origin = mat4_mul_point(world, (Vec3){1.01f, 4, 2.25f});
  ASSERT_FALSE(ldk_spatial_raycast(ray, 20, 1, none, &hit));
  return 0;
}

static int test_controller_terrain(void)
{
  LDKEntity e = s_character(1.0f);
  TestOwner *floor = s_add_terrain(1, mat4_identity(), 0);
  s_tick(0.5f);
  ASSERT_TRUE(ldk_character_movement_is_grounded(e));
  ASSERT_EQ(ldk_character_movement_get_ground_entity(e).index,
      floor->entity.index);
  ASSERT_TRUE(ldk_character_movement_jump(e, 4));
  for (int i = 0; i < 80; ++i)
  {
    ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){0.05f, 0, 0.05f}));
    s_tick(1.0f / 60.0f);
    if (i == 4)
    {
      ASSERT_FALSE(ldk_character_movement_is_grounded(e));
    }
  }
  ASSERT_TRUE(ldk_character_movement_is_grounded(e));
  ASSERT_TRUE(s_near(s_objects[0].world.m[12], 4));
  ASSERT_TRUE(s_objects[0].world.m[13] >= 0);
  ASSERT_TRUE(s_objects[0].world.m[13] <= s_controller.collision_margin + 0.0001f);
  ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){6, 0, 0}));
  s_tick(0.1f);
  ASSERT_FALSE(ldk_character_movement_is_grounded(e));
  ASSERT_TRUE(s_objects[0].world.m[13] < 0);
  return 0;
}

static int test_terrain_ramp(void)
{
  /* The red-channel gradient rises 0.5 units per cell away from its borders. */
  LDKEntity e = s_character(4);
  s_add_terrain(1, mat4_identity(), 0);
  LDKTerrain *t = &s_terrain[1].terrain;
  t->height_scale = 3.75f;
  t->width = 8;
  t->height = 4;
  u8 pixels[8 * 4 * 4] = {0};
  for (u32 i = 0; i < 32; ++i)
  {
    pixels[i * 4] = (u8)((i % 8) * 34);
  }
  s_images[1] = (LDKImageInfo){.width = 8, .height = 4, .channel_count = 4,
      .format = LDK_IMAGE_FORMAT_RGBA8_UNORM, .pixels = pixels};
  LDKSpatialRaycastHit hit;
  LDKRay ray = {{-10, 1.75f, -1}, {10, 0, 1}};
  ASSERT_TRUE(ldk_spatial_raycast(ray, 20, 1, e, &hit));
  ASSERT_TRUE(s_near(hit.hit.position.x, 0));
  ASSERT_TRUE(s_near(hit.hit.normal.y, 0.8944272f));
  s_tick(0.75f);
  ASSERT_TRUE(ldk_character_movement_is_grounded(e));
  ASSERT_TRUE(fabsf(ldk_character_movement_get_slope_angle(e) -
      26.565f) < 0.1f);
  float old_height = s_objects[0].world.m[13];
  for (int i = 0; i < 20; ++i)
  {
    ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){0.05f, 0, 0}));
    s_tick(0.016f);
    ASSERT_TRUE(ldk_character_movement_is_grounded(e));
  }
  ASSERT_TRUE(s_near(s_objects[0].world.m[12], 1));
  ASSERT_TRUE(fabsf(s_objects[0].world.m[13] - old_height - 0.5f) < 0.02f);
  s_controller.max_slope_angle = 20;
  s_tick(0.2f);
  ASSERT_FALSE(ldk_character_movement_is_grounded(e));
  ASSERT_TRUE(s_objects[0].world.m[12] < 1);
  return 0;
}

static int test_movement_direction(void)
{
  LDKEntity e = s_character(0);
  s_controller.use_gravity = false;
  s_controller.speed = 4;
  s_controller.acceleration = 2;
  ASSERT_TRUE(ldk_character_movement_set_direction(e, (Vec3){2, 1, 0}));
  s_tick(0.5f);
  ASSERT_TRUE(s_near(s_controller.velocity.x, 1));
  ASSERT_TRUE(s_near(s_controller.actual_displacement.x, 0.5f));
  ASSERT_TRUE(ldk_character_movement_set_direction(e, (Vec3){1, 0, 0}));
  s_tick(0.5f);
  ASSERT_TRUE(s_near(s_controller.velocity.x, 2));
  s_tick(0.5f);
  ASSERT_TRUE(s_near(s_controller.velocity.x, 1)); /* release brakes */
  ASSERT_TRUE(ldk_character_movement_set_velocity(e, (Vec3){0, 2, 3}));
  s_tick(0.5f);
  ASSERT_TRUE(s_near(s_controller.velocity.y, 2));
  ASSERT_TRUE(s_near(s_controller.velocity.z, 3));
  return 0;
}

static int test_movement_facing(void)
{
  LDKEntity e = s_character(0);
  s_controller.use_gravity = false;
  s_controller.rotation_mode = LDK_CHARACTER_ROTATION_FACE_INPUT;
  s_controller.facing_yaw_offset = 180;
  s_controller.rotation_speed = 0;
  ASSERT_TRUE(ldk_character_movement_set_direction(e, (Vec3){1,0,0}));
  s_tick(0.1f);
  ASSERT_TRUE(s_near(s_objects[0].world.m[8], 1));
  s_tick(0.1f);
  ASSERT_TRUE(s_near(s_objects[0].world.m[8], 1)); /* Idle retains heading. */
  s_controller.rotation_mode = LDK_CHARACTER_ROTATION_FACE_VELOCITY;
  s_controller.rotation_speed = 90;
  ASSERT_TRUE(ldk_character_movement_set_velocity(e, (Vec3){0,0,2}));
  s_tick(0.5f);
  ASSERT_TRUE(s_near(s_objects[0].world.m[8], sqrtf(0.5f)));
  s_tick(0.5f);
  ASSERT_TRUE(s_near(s_objects[0].world.m[10], 1));
  s_controller.rotation_mode = LDK_CHARACTER_ROTATION_MANUAL;
  ASSERT_TRUE(ldk_character_movement_set_velocity(e, (Vec3){1,0,0}));
  s_tick(0.5f);
  ASSERT_TRUE(s_near(s_objects[0].world.m[10], 1));
  return 0;
}

static void s_setup_decoration(void)
{
  TestOwner *terrain = s_add_terrain(1, mat4_identity(), 0);
  s_movement_system.terrain_entity = terrain->entity;
  LDKTerrain *t = &s_terrain[1].terrain;
  t->vegetation_layer_count = 1;
  t->vegetation_layers[0].id = 18;
  t->vegetation_layers[0].type.kind = LDK_GRASS_LAYER_TREE;
  memcpy(t->vegetation_layers[0].type.name.buf, "trees", 6);
  t->vegetation_layers[0].type.name.length = 5;
  t->vegetation_layers[0].type.scale_min = (Vec3){1,1,1};
  t->vegetation_layers[0].type.scale_max = (Vec3){1,1,1};
  s_decoration = (LDKDecorationHit){.terrain_entity = terrain->entity,
      .layer_id = 18, .position = {2,0,0},
      .world = mat4_translate((Vec3){2,0,0})};
  s_has_decoration = true;
}

static int test_movement_decoration(void)
{
  LDKEntity e = s_character(0);
  s_setup_decoration();
  ASSERT_TRUE(ldk_character_movement_set_blocker(e, "trees", 0.5f, 1,
      LDK_CHARACTER_BLOCKER_BLOCK));
  ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){4,0,0}));
  s_tick(0.1f);
  ASSERT_TRUE(s_near(s_objects[0].world.m[12], 0.99f));
  ASSERT_EQ(s_controller.blocking_decoration_layer_id, 18u);
  ASSERT_TRUE(s_controller.is_on_wall);
  ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){-1,0,0}));
  s_tick(0.1f);
  ASSERT_TRUE(s_near(s_objects[0].world.m[12], -0.01f));

  /* A bridge above the blocker remains traversable. */
  e = s_character(3);
  s_setup_decoration();
  TestOwner *bridge = s_block(2, (Vec3){1.5f,2.5f,0}, (Vec3){5,0.5f,2});
  ASSERT_TRUE(ldk_character_movement_set_blocker(e, "trees", 0.5f, 1,
      LDK_CHARACTER_BLOCKER_SLIDE));
  ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){4,0,0}));
  s_tick(0.1f);
  ASSERT_TRUE(s_near(s_objects[0].world.m[12], 4));
  ASSERT_EQ(s_controller.ground_entity.index, bridge->entity.index);
  ASSERT_EQ(s_controller.blocking_decoration_layer_id, 0u);

  e = s_character(0);
  s_setup_decoration();
  ASSERT_TRUE(ldk_character_movement_set_blocker(e, "trees", 0.5f, 2,
      LDK_CHARACTER_BLOCKER_SLIDE));
  ASSERT_TRUE(ldk_character_movement_move(e, (Vec3){4,0,1.2f}));
  s_tick(0.1f);
  ASSERT_TRUE(s_controller.is_on_wall);
  ASSERT_TRUE(s_objects[0].world.m[14] > 1.2f);
  ASSERT_TRUE(ldk_character_movement_set_blocker(e, "trees", 0, 0,
      LDK_CHARACTER_BLOCKER_SLIDE));
  ASSERT_EQ(x_array_count(s_controller.blocker_decorations), 0u);
  return 0;
}

static int test_legacy_character_controller_api(void)
{
  LDKEntity e = s_character(0);
  TestOwner *floor = s_floor();
  s_tick(0.1f);
  ASSERT_TRUE(ldk_character_controller_is_grounded(e));
  ASSERT_EQ(ldk_character_controller_get_ground_entity(e).index,
      floor->entity.index);
  ASSERT_TRUE(s_near(ldk_character_controller_get_ground_normal(e).y, 1));
  ASSERT_TRUE(s_near(ldk_character_controller_get_slope_angle(e), 0));
  ASSERT_FALSE(ldk_character_controller_is_on_wall(e));
  ASSERT_FALSE(ldk_character_controller_is_on_ceiling(e));
  ASSERT_TRUE(ldk_character_controller_set_velocity(e, (Vec3){1,0,0}));
  ASSERT_TRUE(s_near(ldk_character_controller_get_velocity(e).x, 1));
  ASSERT_TRUE(ldk_character_controller_move(e, (Vec3){0,0,1}));
  s_tick(0.1f);
  Vec3 displacement = ldk_character_controller_get_displacement(e);
  ASSERT_TRUE(s_near(displacement.x, 0.1f));
  ASSERT_TRUE(s_near(displacement.z, 1));
  ASSERT_TRUE(ldk_character_controller_jump(e, 5));
  ASSERT_FALSE(ldk_character_controller_is_grounded(e));
  ASSERT_TRUE(s_near(ldk_character_controller_get_velocity(e).y, 5));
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
      X_TEST(test_spatial_ground_contact),
      X_TEST(test_spatial_penetration),
      X_TEST(test_spatial_contact_targets),
      X_TEST(test_controller_commands),
      X_TEST(test_controller_gravity),
      X_TEST(test_controller_wall_and_snap),
      X_TEST(test_controller_ramp),
      X_TEST(test_controller_step),
      X_TEST(test_controller_sphere_and_ledge),
      X_TEST(test_controller_no_snap),
      X_TEST(test_controller_mesh_ground),
      X_TEST(test_terrain_filters),
      X_TEST(test_terrain_shapes),
      X_TEST(test_terrain_grid),
      X_TEST(test_controller_terrain),
      X_TEST(test_terrain_ramp),
      X_TEST(test_movement_direction),
      X_TEST(test_movement_facing),
      X_TEST(test_movement_decoration),
      X_TEST(test_legacy_character_controller_api),
  };
  int result = x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
  if (s_owners)
  {
    x_array_destroy(s_owners);
    x_array_destroy(s_terrain_owners);
  }
  if (s_controller.blocker_decorations) x_array_destroy(s_controller.blocker_decorations);
  return result;
}
