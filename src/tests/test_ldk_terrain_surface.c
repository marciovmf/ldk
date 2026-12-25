#include <ldk_terrain.h>

#define X_IMPL_TEST
#include <stdx/stdx_test.h>

#include <math.h>

static bool s_close(float a, float b)
{
  return fabsf(a - b) < 0.001f;
}

static int test_terrain_surface_flat(void)
{
  LDKTerrain terrain;
  float height = 0.0f;
  Vec3 normal;
  ldk_terrain_init(&terrain);
  terrain.height_offset = 3.0f;
  ASSERT_TRUE(ldk_terrain_surface_sample(
      &terrain, NULL, 0.0f, 0.0f, &height, &normal));
  ASSERT_TRUE(s_close(height, 3.0f));
  ASSERT_TRUE(s_close(normal.x, 0.0f));
  ASSERT_TRUE(s_close(normal.y, 1.0f));
  ASSERT_TRUE(s_close(normal.z, 0.0f));
  ASSERT_FALSE(ldk_terrain_surface_sample(
      &terrain, NULL, 40.0f, 0.0f, &height, NULL));
  return 0;
}

static int test_terrain_surface_rgba8_rgba16(void)
{
  LDKTerrain terrain;
  float height;
  Vec3 normal;
  u8 pixels[] = {
      0, 0, 0, 255, 255, 0, 0, 255,
      255, 0, 0, 255, 0, 0, 0, 255};
  u16 pixels16[] = {
      0, 0, 0, 65535, 65535, 0, 0, 65535,
      65535, 0, 0, 65535, 0, 0, 0, 65535};
  LDKImageInfo info = {0};
  ldk_terrain_init(&terrain);
  terrain.width = terrain.height = 2u;
  terrain.cell_size = 2.0f;
  terrain.height_scale = 10.0f;
  terrain.height_offset = -3.0f;
  terrain.center_on_origin = false;
  info.width = info.height = 2u;
  info.channel_count = 4u;
  info.bytes_per_channel = 1u;
  info.format = LDK_IMAGE_FORMAT_RGBA8_UNORM;
  info.pixels = pixels;
  ASSERT_TRUE(ldk_terrain_surface_sample(
      &terrain, &info, 0.0f, 0.0f, &height, NULL));
  ASSERT_TRUE(s_close(height, -3.0f));
  ASSERT_TRUE(ldk_terrain_surface_sample(
      &terrain, &info, 2.0f, 0.0f, &height, &normal));
  ASSERT_TRUE(s_close(height, 2.0f));
  ASSERT_TRUE(normal.y > 0.0f && normal.y <= 1.0f);
  ASSERT_TRUE(ldk_terrain_surface_sample(
      &terrain, &info, 2.0f, 2.0f, &height, &normal));
  ASSERT_TRUE(s_close(height, 2.0f));
  ASSERT_FALSE(ldk_terrain_surface_sample(
      &terrain, &info, 4.001f, 2.0f, &height, NULL));

  info.pixels = (const u8 *)pixels16;
  info.format = LDK_IMAGE_FORMAT_RGBA16_UNORM;
  info.bytes_per_channel = 2u;
  ASSERT_TRUE(ldk_terrain_surface_sample(
      &terrain, &info, 2.0f, 0.0f, &height, NULL));
  ASSERT_TRUE(s_close(height, 2.0f));

  /* An unrelated image size must not silently produce incorrect placement. */
  info.width = 3u;
  ASSERT_FALSE(ldk_terrain_surface_sample(
      &terrain, &info, 2.0f, 0.0f, &height, NULL));
  return 0;
}

static int test_terrain_surface_palette_elevation_slope(void)
{
  LDKTerrain t;
  rgba32 color = 0u;
  Vec3 up = {0.0f, 1.0f, 0.0f};
  ldk_terrain_init(&t);
  t.surface_count = 3u;
  t.height_scale = 10.0f;
  t.surfaces[0].color = 0x000000ffu;
  t.surfaces[1].color = 0xffffffffu;
  t.surfaces[1].min_height = 0.6f;
  t.surfaces[1].blend_width = 0.2f;
  t.surfaces[2].color = 0xff0000ffu;
  t.surfaces[2].use_slope = true;
  t.surfaces[2].min_slope_degrees = 45.0f;
  ASSERT_TRUE(ldk_terrain_surface_color_sample(&t, NULL, 0, 0, 2, up, &color));
  ASSERT_EQ(color, 0x000000ffu);
  ASSERT_TRUE(ldk_terrain_surface_color_sample(&t, NULL, 0, 0, 5, up, &color));
  /* A 50% blend in linear RGB is sRGB 188, not 128. */
  ASSERT_EQ(color, 0xbcbcbcffu);
  ASSERT_TRUE(ldk_terrain_surface_color_sample(&t, NULL, 0, 0, 7, up, &color));
  ASSERT_EQ(color, 0xffffffffu);
  Vec3 steep = {1.0f, 0.1f, 0.0f};
  ASSERT_TRUE(ldk_terrain_surface_color_sample(&t, NULL, 0, 0, 7,
      steep, &color));
  ASSERT_EQ(color, 0xff0000ffu);
  ASSERT_FALSE(ldk_terrain_surface_color_sample(&t, NULL, 100, 0, 0, up, &color));
  return 0;
}

static int test_terrain_surface_palette_paint(void)
{
  LDKTerrain t;
  rgba32 color = 0u;
  Vec3 up = {0.0f, 1.0f, 0.0f};
  ldk_terrain_init(&t);
  t.width = 2u;
  t.height = 1u;
  t.surface_count = 2u;
  t.surfaces[0].color = 0x000000ffu;
  t.surfaces[1].color = 0xffffffffu;
  /* Only the right cell is painted; the unpainted half stays procedural. */
  t.surfaces[1].min_height = 1.0f;
  u8 paint[16] = {0};
  paint[8u + 1u] = 255u;
  ASSERT_TRUE(ldk_terrain_surface_color_sample(&t, paint, -0.5f, 0, 0, up, &color));
  ASSERT_EQ(color, 0x000000ffu);
  ASSERT_TRUE(ldk_terrain_surface_color_sample(&t, paint, 0.5f, 0, 0, up, &color));
  ASSERT_EQ(color, 0xffffffffu);
  ASSERT_TRUE(ldk_terrain_surface_color_sample(&t, paint, 0, 0, 0, up, &color));
  ASSERT_EQ(color, 0xbcbcbcffu);
  /* Overlapping painted layers normalize to their relative weights. */
  paint[8u] = 255u;
  ASSERT_TRUE(ldk_terrain_surface_color_sample(&t, paint, 1.0f, 0, 0, up, &color));
  ASSERT_EQ(color, 0xbcbcbcffu);
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_terrain_surface_flat),
      X_TEST(test_terrain_surface_rgba8_rgba16),
      X_TEST(test_terrain_surface_palette_elevation_slope),
      X_TEST(test_terrain_surface_palette_paint),
  };
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
