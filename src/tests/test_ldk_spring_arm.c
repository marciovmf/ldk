/* Exercise the native component and system with synthetic ECS transforms. */
#include <stddef.h>
#define X_IMPL_MATH
#define X_IMPL_HPOOL
#define X_IMPL_TEST
#include <stdx/stdx_math.h>
#include <stdx/stdx_hpool.h>
#include <stdx/stdx_test.h>
#include <component/ldk_spring_arm.h>
#include <ldk_spatial_query.h>
#include <component/ldk_transform.h>
#include <system/ldk_spring_arm_system.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>

#include <math.h>
#include <string.h>

static LDKSpringArmComponent s_arm;
static LDKTransform s_transforms[4];
static bool s_alive[4];
static bool s_enabled;
static const LDKEntity s_owner = {0, 1};
static const LDKEntity s_target = {1, 1};
static const LDKEntity s_parent = {2, 1};
static const LDKEntity s_other = {3, 1};

/* The standalone system test controls the nearest contact and checks
 * the probe arguments. Geometry is covered by test_ldk_spatial_query. */
static struct
{
  u32 calls;
  Vec3 center;
  Vec3 direction;
  float radius;
  float length;
  u16 mask;
  LDKEntity ignored;
  bool blocked;
  float distance;
} s_probe;

bool ldk_spatial_sphere_cast(Vec3 center, float radius, Vec3 direction,
    float max_distance, u16 layer_mask, LDKEntity ignore_entity,
    LDKSpatialRaycastHit *out_hit)
{
  ++s_probe.calls;
  s_probe.center = center;
  s_probe.radius = radius;
  s_probe.direction = direction;
  s_probe.length = max_distance;
  s_probe.mask = layer_mask;
  s_probe.ignored = ignore_entity;
  if (!s_probe.blocked || s_probe.distance > max_distance)
  {
    return false;
  }
  *out_hit = (LDKSpatialRaycastHit){.entity = s_other,
      .hit = {.distance = s_probe.distance}};
  return true;
}

static LDKTransform *s_transform(LDKEntity entity)
{
  return entity.index < 4u && entity.version == 1u && s_alive[entity.index] ?
      &s_transforms[entity.index] : NULL;
}

void *ldk_ecs_component_get(LDKEntity entity, u32 type)
{
  if (!s_transform(entity)) return NULL;
  if (type == LDK_COMPONENT_TYPE_TRANSFORM) return s_transform(entity);
  if (type == LDK_COMPONENT_TYPE_SPRING_ARM && entity.index == s_owner.index)
    return &s_arm;
  return NULL;
}

const void *ldk_ecs_component_get_const(LDKEntity entity, u32 type)
{
  return ldk_ecs_component_get(entity, type);
}

bool ldk_ecs_component_is_enabled(LDKEntity entity, u32 type)
{
  return ldk_ecs_component_get(entity, type) &&
      (type != LDK_COMPONENT_TYPE_SPRING_ARM || s_enabled);
}

bool ldk_scenegraph_update_entity(LDKEntity entity)
{
  LDKTransform *t = s_transform(entity);
  if (!t) return false;
  t->world_matrix = mat4_compose(t->local_position, t->local_rotation,
      t->local_scale);
  if (!x_handle_is_null(t->parent))
  {
    if (!ldk_scenegraph_update_entity(t->parent)) return false;
    t->world_matrix = mat4_mul(s_transform(t->parent)->world_matrix,
        t->world_matrix);
  }
  return true;
}

bool ldk_transform_get_world_matrix(LDKEntity entity, Mat4 *out)
{
  LDKTransform *t = s_transform(entity);
  if (!t || !out) return false;
  *out = t->world_matrix;
  return true;
}

bool ldk_transform_set_local_position(LDKEntity entity, Vec3 position)
{
  LDKTransform *t = s_transform(entity);
  if (!t) return false;
  t->local_position = position;
  return true;
}

bool ldk_transform_set_local_rotation(LDKEntity entity, Quat rotation)
{
  LDKTransform *t = s_transform(entity);
  if (!t) return false;
  t->local_rotation = rotation;
  return true;
}

static void s_setup(void)
{
  memset(&s_probe, 0, sizeof(s_probe));
  s_arm = ldk_spring_arm_component_make_default();
  s_arm.target = s_target;
  s_enabled = true;
  memset(s_transforms, 0, sizeof(s_transforms));
  for (u32 i = 0u; i < 4u; ++i)
  {
    s_alive[i] = true;
    s_transforms[i].parent = x_handle_null();
    s_transforms[i].local_rotation = quat_id();
    s_transforms[i].local_scale = vec3_make(1.0f, 1.0f, 1.0f);
  }
}

static void s_update(float dt)
{
  LDKEntityGroup group = {0};
  group.entities = &s_owner;
  group.count = 1u;
  ldk_spring_arm_system_update(NULL, &group, dt);
}

static bool s_near(float a, float b)
{
  return fabsf(a - b) < 0.0001f;
}

static bool s_vec_near(Vec3 a, Vec3 b)
{
  return s_near(a.x, b.x) && s_near(a.y, b.y) && s_near(a.z, b.z);
}

static Vec3 s_owner_world(void)
{
  return mat4_mul_point(s_transforms[0].world_matrix, (Vec3){0});
}

static int test_defaults_and_attach(void)
{
  LDKSpringArmComponent arm = ldk_spring_arm_component_make_default();
  ASSERT_TRUE(x_handle_is_null(arm.target));
  ASSERT_TRUE(arm.length == 5.0f);
  ASSERT_TRUE(arm.rotation.w == 1.0f);
  ASSERT_FALSE(arm.runtime_initialized);
  ASSERT_FALSE(arm.collision_enabled);
  ASSERT_EQ(arm.collision_layer_mask, LDK_LAYER_MASK_ALL);
  ASSERT_TRUE(s_near(arm.collision_radius, 0.2f));
  ASSERT_TRUE(s_near(arm.collision_margin, 0.05f));
  ASSERT_TRUE(s_near(arm.collision_recovery_speed, 10.0f));
  LDKComponentDesc desc = ldk_spring_arm_component_desc(4);
  ASSERT_EQ(desc.type, LDK_COMPONENT_TYPE_SPRING_ARM);
  ASSERT_EQ(desc.entry_size, sizeof(arm));
  ASSERT_EQ(desc.required_component_count, 1u);
  ASSERT_EQ(desc.required_components[0], LDK_COMPONENT_TYPE_TRANSFORM);
  arm.runtime_initialized = true;
  arm.runtime_shortened = true;
  arm.runtime_length = 1.0f;
  arm.collision_enabled = true;
  LDKSpringArmComponent copy;
  ASSERT_TRUE(desc.attach(NULL, NULL, s_owner, &copy, 0, &arm, NULL));
  ASSERT_FALSE(copy.runtime_initialized);
  ASSERT_FALSE(copy.runtime_shortened);
  ASSERT_TRUE(copy.runtime_length == 0.0f);
  ASSERT_TRUE(copy.collision_enabled);
  ASSERT_TRUE(copy.length == arm.length);
  return 0;
}

static int test_position_and_orbit(void)
{
  s_setup();
  s_transforms[1].local_position = vec3_make(2, 3, 4);
  s_transforms[1].local_scale = vec3_make(2, 3, 4);
  s_arm.pivot_offset = vec3_make(0, 2, 0);
  s_update(0.0f);
  ASSERT_TRUE(s_vec_near(s_owner_world(), vec3_make(2, 5, 9)));
  ASSERT_TRUE(ldk_spring_arm_set_orbit(s_owner, 1.57079632679f, 0));
  s_update(0.016f);
  ASSERT_TRUE(s_vec_near(s_owner_world(), vec3_make(7, 5, 4)));
  Vec3 forward = quat_mul_vec3(s_transforms[0].local_rotation, vec3_make(0, 0, -1));
  ASSERT_TRUE(s_vec_near(forward, vec3_make(-1, 0, 0)));
  return 0;
}

static int test_parent_and_inheritance(void)
{
  s_setup();
  s_transforms[0].parent = s_parent;
  s_transforms[2].local_position = vec3_make(8, -2, 3);
  s_transforms[2].local_scale = vec3_make(2, 3, 4);
  s_transforms[2].local_rotation = quat_axis_angle(vec3_make(0, 1, 0), 0.7f);
  s_transforms[1].local_rotation = quat_axis_angle(vec3_make(0, 1, 0), 1.57079632679f);
  s_update(0.016f);
  ASSERT_TRUE(s_vec_near(s_owner_world(), vec3_make(0, 0, 5)));
  s_arm.inherit_target_rotation = true;
  s_update(0.016f);
  ASSERT_TRUE(s_vec_near(s_owner_world(), vec3_make(5, 0, 0)));
  Quat world = quat_mul(s_transforms[2].local_rotation, s_transforms[0].local_rotation);
  ASSERT_TRUE(s_vec_near(quat_mul_vec3(world, vec3_make(0, 0, -1)), vec3_make(-1, 0, 0)));
  s_arm.target = x_handle_null();
  s_arm.inherit_target_rotation = false;
  s_update(0.016f);
  ASSERT_TRUE(s_vec_near(s_owner_world(), vec3_make(8, -2, 8)));
  return 0;
}

static Vec3 s_damped_position(u32 steps)
{
  s_setup();
  s_arm.position_damping = 4.0f;
  s_arm.rotation_damping = 3.0f;
  s_update(0.016f);
  s_transforms[1].local_position = vec3_make(10, 0, 0);
  ldk_spring_arm_set_orbit(s_owner, 1.2f, 0.0f);
  for (u32 i = 0; i < steps; ++i) s_update(0.5f / steps);
  return s_owner_world();
}

static int test_damping(void)
{
  Vec3 one = s_damped_position(1);
  Vec3 many = s_damped_position(30);
  ASSERT_TRUE(s_vec_near(one, many));
  ASSERT_TRUE(s_near(vec3_len(vec3_sub(many, s_arm.runtime_pivot)), s_arm.length));
  ASSERT_TRUE(s_near(s_arm.runtime_pivot.x, 10.0f * (1.0f - expf(-2.0f))));
  Vec3 before = s_owner_world();
  s_update(0.0f);
  ASSERT_TRUE(s_vec_near(before, s_owner_world()));
  ASSERT_TRUE(ldk_spring_arm_reset(s_owner));
  s_update(0.016f);
  ASSERT_TRUE(s_near(s_arm.runtime_pivot.x, 10.0f));
  s_arm.target = s_other;
  s_transforms[3].local_position = vec3_make(100, 0, 0);
  s_update(0.016f);
  ASSERT_TRUE(s_near(s_arm.runtime_pivot.x, 100.0f));
  return 0;
}

static int test_invalid_targets(void)
{
  s_setup();
  s_update(0.016f);
  Vec3 old = s_transforms[0].local_position;
  s_arm.target = s_owner;
  s_update(0.016f);
  ASSERT_FALSE(s_arm.runtime_initialized);
  ASSERT_TRUE(s_vec_near(old, s_transforms[0].local_position));
  s_arm.target = s_target;
  s_transforms[1].parent = s_owner;
  s_update(0.016f);
  ASSERT_FALSE(s_arm.runtime_initialized);
  s_transforms[1].parent = x_handle_null();
  s_alive[1] = false;
  s_update(0.016f);
  ASSERT_FALSE(s_arm.runtime_initialized);
  s_alive[1] = true;
  s_enabled = false;
  s_update(0.016f);
  ASSERT_FALSE(s_arm.runtime_initialized);
  s_enabled = true;
  s_transforms[0].parent = s_parent;
  s_transforms[2].local_scale.x = 0.0f;
  s_update(0.016f);
  ASSERT_FALSE(s_arm.runtime_initialized);
  ASSERT_TRUE(s_vec_near(old, s_transforms[0].local_position));
  return 0;
}

static int test_numeric_validation(void)
{
  s_setup();
  s_update(0.016f);
  Vec3 old = s_transforms[0].local_position;
  ASSERT_FALSE(ldk_spring_arm_set_orbit(s_owner, NAN, 0));
  s_arm.length = NAN;
  s_update(0.016f);
  ASSERT_FALSE(s_arm.runtime_initialized);
  ASSERT_TRUE(s_vec_near(old, s_transforms[0].local_position));
  s_arm.length = -3.0f;
  s_update(0.016f);
  ASSERT_TRUE(s_arm.runtime_initialized);
  ASSERT_TRUE(s_vec_near(s_owner_world(), (Vec3){0}));
  s_arm.rotation = (Quat){0};
  s_update(0.016f);
  ASSERT_FALSE(s_arm.runtime_initialized);
  return 0;
}

static int test_collision_probe(void)
{
  s_setup();
  s_probe.blocked = true;
  s_probe.distance = 2.0f;
  s_update(0.1f);
  ASSERT_EQ(s_probe.calls, 0u);
  ASSERT_TRUE(s_near(s_owner_world().z, 5.0f));

  s_arm.collision_enabled = true;
  s_arm.collision_layer_mask = 0x8001u;
  s_arm.collision_radius = 0.35f;
  s_arm.collision_margin = 0.1f;
  s_arm.pivot_offset = vec3_make(0, 1, 0);
  s_transforms[1].local_position = vec3_make(2, 1, 0);
  s_transforms[0].parent = s_parent;
  s_transforms[2].local_scale = vec3_make(3, 2, 4);
  s_transforms[2].local_rotation = quat_axis_angle(vec3_make(0, 1, 0), 0.4f);
  ASSERT_TRUE(ldk_spring_arm_set_orbit(s_owner, STDXM_PI * 0.5f, 0));
  s_update(0.0f);
  ASSERT_EQ(s_probe.calls, 1u);
  ASSERT_TRUE(s_vec_near(s_probe.center, vec3_make(2, 2, 0)));
  ASSERT_TRUE(s_vec_near(s_probe.direction, vec3_make(1, 0, 0)));
  ASSERT_TRUE(s_near(s_probe.radius, 0.35f));
  ASSERT_TRUE(s_near(s_probe.length, 5.0f));
  ASSERT_EQ(s_probe.mask, 0x8001u);
  ASSERT_EQ(s_probe.ignored.index, s_target.index);
  ASSERT_EQ(s_probe.ignored.version, s_target.version);
  ASSERT_TRUE(s_vec_near(s_owner_world(), vec3_make(3.9f, 2, 0)));
  ASSERT_TRUE(s_near(s_arm.length, 5.0f));

  s_arm.target = x_handle_null();
  s_probe.distance = 0.0f;
  s_update(0.1f);
  ASSERT_EQ(s_probe.ignored.index, s_parent.index);
  ASSERT_TRUE(s_vec_near(s_owner_world(), s_probe.center));
  s_arm.collision_layer_mask = 0;
  s_update(0.1f);
  ASSERT_EQ(s_probe.calls, 2u);
  ASSERT_TRUE(s_near(s_arm.runtime_length, s_arm.length));
  return 0;
}

static float s_recovered_length(u32 steps)
{
  s_setup();
  s_arm.collision_enabled = true;
  s_probe.blocked = true;
  s_probe.distance = 2.05f;
  s_update(0.0f);
  s_probe.blocked = false;
  for (u32 i = 0; i < steps; ++i)
  {
    s_update(0.1f / (float)steps);
  }
  return s_owner_world().z;
}

static int test_collision_recovery(void)
{
  float one = s_recovered_length(1);
  ASSERT_TRUE(s_near(one, 5.0f - 3.0f * expf(-1.0f)));
  ASSERT_TRUE(s_near(one, s_recovered_length(30)));
  ASSERT_TRUE(s_near(s_probe.length, 5.0f));
  s_probe.blocked = true;
  s_probe.distance = 1.05f;
  s_update(0.0f);
  ASSERT_TRUE(s_near(s_owner_world().z, 1.0f));
  s_probe.distance = 2.05f;
  s_update(0.1f);
  ASSERT_TRUE(s_near(s_owner_world().z, 2.0f - expf(-1.0f)));
  s_probe.blocked = false;
  s_update(0.0f);
  ASSERT_TRUE(s_near(s_owner_world().z, 2.0f - expf(-1.0f)));
  ASSERT_TRUE(ldk_spring_arm_reset(s_owner));
  s_update(0.0f);
  ASSERT_TRUE(s_near(s_owner_world().z, 5.0f));

  s_arm.length = 8.0f;
  s_update(0.016f);
  ASSERT_TRUE(s_near(s_owner_world().z, 8.0f));
  s_probe.blocked = true;
  s_update(0.016f);
  s_arm.target = s_parent;
  s_probe.blocked = false;
  s_update(0.016f);
  ASSERT_TRUE(s_near(s_owner_world().z, 8.0f));
  s_probe.blocked = true;
  s_update(0.016f);
  s_arm.collision_recovery_speed = 0.0f;
  s_probe.blocked = false;
  s_update(0.016f);
  ASSERT_TRUE(s_near(s_owner_world().z, 8.0f));
  return 0;
}

static int test_collision_damping_and_validation(void)
{
  s_setup();
  s_arm.collision_enabled = true;
  s_arm.position_damping = 2.0f;
  s_arm.rotation_damping = 2.0f;
  s_update(0.0f);
  s_transforms[1].local_position.x = 8.0f;
  ASSERT_TRUE(ldk_spring_arm_set_orbit(s_owner, STDXM_PI * 0.5f, 0));
  s_probe.blocked = true;
  s_probe.distance = 1.05f;
  s_update(logf(2.0f) * 0.5f);
  ASSERT_TRUE(s_near(s_probe.center.x, 4.0f));
  ASSERT_TRUE(s_near(s_probe.direction.x, sqrtf(0.5f)));
  ASSERT_TRUE(s_vec_near(s_owner_world(),
      vec3_add(s_probe.center, s_probe.direction)));
  Vec3 old = s_owner_world();
  s_arm.collision_radius = NAN;
  s_update(0.1f);
  ASSERT_FALSE(s_arm.runtime_initialized);
  ASSERT_TRUE(s_vec_near(s_owner_world(), old));
  s_arm.collision_enabled = false;
  s_update(0.1f);
  ASSERT_TRUE(s_arm.runtime_initialized);
  ASSERT_TRUE(s_near(s_arm.runtime_length, s_arm.length));
  ASSERT_EQ(s_probe.calls, 2u);
  return 0;
}

static int test_orbit_steps(void)
{
  s_setup();
  ASSERT_FALSE(ldk_spring_arm_orbit_step(s_owner, 1));
  s_arm.orbit_step = 90;
  ASSERT_TRUE(ldk_spring_arm_set_orbit(s_owner, 0, -STDXM_PI/3));
  Vec3 initial = quat_mul_vec3(s_arm.rotation, (Vec3){0,0,1});
  ASSERT_TRUE(ldk_spring_arm_orbit_step(s_owner, 1));
  Vec3 back = quat_mul_vec3(s_arm.rotation, (Vec3){0,0,1});
  ASSERT_TRUE(s_near(back.x, initial.z) && s_near(back.y, initial.y));
  ASSERT_TRUE(ldk_spring_arm_orbit_step(s_owner, 3));
  ASSERT_TRUE(s_vec_near(quat_mul_vec3(s_arm.rotation, (Vec3){0,0,1}), initial));
  ASSERT_TRUE(ldk_spring_arm_orbit_step(s_owner, -1));
  back = quat_mul_vec3(s_arm.rotation, (Vec3){0,0,1});
  ASSERT_TRUE(s_near(back.x, -initial.z) && s_near(back.y, initial.y));
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_defaults_and_attach),
      X_TEST(test_position_and_orbit),
      X_TEST(test_orbit_steps),
      X_TEST(test_parent_and_inheritance),
      X_TEST(test_damping),
      X_TEST(test_invalid_targets),
      X_TEST(test_numeric_validation),
      X_TEST(test_collision_probe),
      X_TEST(test_collision_recovery),
      X_TEST(test_collision_damping_and_validation),
  };
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
