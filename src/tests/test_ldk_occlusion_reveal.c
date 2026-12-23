#include <stddef.h>
#define X_IMPL_MATH
#include <stdx/stdx_math.h>
#include <component/ldk_occlusion_reveal.h>
#include <component/ldk_transform.h>
#define X_IMPL_TEST
#include <stdx/stdx_test.h>

static int test_component(void)
{
  LDKOcclusionRevealComponent value =
      ldk_occlusion_reveal_component_make_default();
  ASSERT_TRUE(value.enabled);
  ASSERT_EQ(value.radius, 2.0f);
  ASSERT_EQ(value.feather, 0.5f);
  ASSERT_EQ(value.offset.y, 0.8f);

  LDKComponentDesc desc = ldk_occlusion_reveal_component_desc(4u);
  ASSERT_EQ(desc.type, LDK_COMPONENT_TYPE_OCCLUSION_REVEAL);
  ASSERT_EQ(desc.entry_size, sizeof(value));
  ASSERT_EQ(desc.required_component_count, 1u);
  ASSERT_EQ(desc.required_components[0], LDK_COMPONENT_TYPE_TRANSFORM);
  LDKEntity owner = {1u, 1u};
  LDKOcclusionRevealComponent copy = {0};
  ASSERT_TRUE(desc.attach(NULL, NULL, owner, &copy, 0u, NULL, NULL));
  ASSERT_TRUE(copy.enabled);
  ASSERT_EQ(copy.radius, value.radius);
  value.radius = 3.0f;
  value.enabled = false;
  ASSERT_TRUE(desc.attach(NULL, NULL, owner, &copy, 0u, &value, NULL));
  ASSERT_FALSE(copy.enabled);
  ASSERT_EQ(copy.radius, 3.0f);
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {X_TEST(test_component)};
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
