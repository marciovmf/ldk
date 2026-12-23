#if defined(LDK_SHAREDLIB)
#define X_IMPL_HPOOL
#define X_IMPL_FILESYSTEM
#define X_IMPL_MATH
#define X_IMPL_STRING
#endif

#include <ldk_material.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_instanced_mesh_source.h>
#include <math.h>
#include <module/ldk_renderer.h>
#include <stdx/stdx_math.h>

#define X_IMPL_TEST
#include <stdx/stdx_test.h>
#include <ldk.h>

#include <stdlib.h>
#include <string.h>

static int test_renderer_hemisphere_ambient(void)
{
  LDKRenderer renderer = {0};
  renderer.is_initialized = true;

  ASSERT_TRUE(ldk_renderer_ambient_light_set(
      &renderer, 0xb0d0ffffu, 0x806040ffu, 0.4f));
  ASSERT_EQ(renderer.ambient_light.sky_color, 0xb0d0ffffu);
  ASSERT_EQ(renderer.ambient_light.ground_color, 0x806040ffu);
  ASSERT_EQ(renderer.ambient_light.intensity, 0.4f);
  ASSERT_FALSE(ldk_renderer_ambient_light_set(
      &renderer, 0xffffffffu, 0xffffffffu, -0.1f));
  ASSERT_FALSE(ldk_renderer_ambient_light_set(
      &renderer, 0xffffffffu, 0xffffffffu, NAN));
  ASSERT_EQ(renderer.ambient_light.sky_color, 0xb0d0ffffu);
  ASSERT_EQ(renderer.ambient_light.ground_color, 0x806040ffu);
  ASSERT_EQ(renderer.ambient_light.intensity, 0.4f);
  renderer.is_initialized = false;
  ASSERT_FALSE(ldk_renderer_ambient_light_set(
      &renderer, 0xffffffffu, 0xffffffffu, 1.0f));
  return 0;
}

static int test_renderer_fog(void)
{
  LDKRenderer renderer = {0};
  renderer.is_initialized = true;

  ASSERT_TRUE(ldk_renderer_fog_set(
      &renderer, true, 0x8090a0ffu, 0.02f, 30.0f));
  ASSERT_TRUE(renderer.fog.enabled);
  ASSERT_EQ(renderer.fog.color, 0x8090a0ffu);
  ASSERT_EQ(renderer.fog.density, 0.02f);
  ASSERT_EQ(renderer.fog.start, 30.0f);
  ASSERT_FALSE(ldk_renderer_fog_set(
      &renderer, true, 0xffffffffu, -0.1f, 0.0f));
  ASSERT_FALSE(ldk_renderer_fog_set(
      &renderer, true, 0xffffffffu, NAN, 0.0f));
  ASSERT_FALSE(ldk_renderer_fog_set(
      &renderer, true, 0xffffffffu, 0.1f, INFINITY));
  ASSERT_FALSE(ldk_renderer_fog_set(
      &renderer, true, 0xffffffffu, 0.1f, -1.0f));
  ASSERT_TRUE(renderer.fog.enabled);
  ASSERT_EQ(renderer.fog.color, 0x8090a0ffu);
  ASSERT_EQ(renderer.fog.density, 0.02f);
  ASSERT_EQ(renderer.fog.start, 30.0f);
  ASSERT_TRUE(ldk_renderer_fog_set(
      &renderer, false, 0xb0c4d8ffu, 0.01f, 10.0f));
  ASSERT_FALSE(renderer.fog.enabled);
  renderer.is_initialized = false;
  ASSERT_FALSE(ldk_renderer_fog_set(
      &renderer, true, 0xffffffffu, 0.1f, 0.0f));
  return 0;
}

static int test_material_types(void)
{
  ASSERT_FALSE(ldk_material_type_is_valid(LDK_MATERIAL_TYPE_INVALID));
  ASSERT_TRUE(ldk_material_type_is_valid(LDK_MATERIAL_TYPE_TEXTURED_UNLIT));
  ASSERT_TRUE(ldk_material_type_is_valid(LDK_MATERIAL_TYPE_TEXTURED));
  ASSERT_TRUE(ldk_material_type_is_valid(LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT));
  ASSERT_TRUE(ldk_material_type_is_valid(LDK_MATERIAL_TYPE_VERTEX_COLOR));
  ASSERT_FALSE(ldk_material_type_is_valid((LDKMaterialType)5));
  return 0;
}

static int test_material_defaults(void)
{
  LDKMaterialDesc desc;
  LDKMaterialType types[] = {
      LDK_MATERIAL_TYPE_TEXTURED_UNLIT,
      LDK_MATERIAL_TYPE_TEXTURED,
      LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT,
      LDK_MATERIAL_TYPE_VERTEX_COLOR,
  };

  for (u32 i = 0; i < sizeof(types) / sizeof(types[0]); i++)
  {
    memset(&desc, 0xff, sizeof(desc));
    ASSERT_TRUE(ldk_material_desc_defaults(types[i], &desc));
    ASSERT_EQ(desc.type, types[i]);
    ASSERT_EQ(desc.surface.specular, 0.0f);
    ASSERT_EQ(desc.surface.shininess, 32.0f);
    ASSERT_EQ(desc.surface.emission, 0.0f);
    ASSERT_EQ(desc.surface.emission_fog_resistance, 0.0f);
    ASSERT_EQ(desc.surface.normal_strength, 1.0f);
    ASSERT_EQ(desc.surface.emission_color, 0u);
    ASSERT_EQ(desc.surface.metallic, 0.0f);
    ASSERT_EQ(desc.surface.ao_strength, 0.0f);
    ASSERT_EQ(desc.surface.normal_map.h.index, X_HPOOL_NULL_INDEX);
    ASSERT_EQ(desc.surface.normal_map.h.version, 0u);
    ASSERT_EQ(desc.surface.specular_map.h.index, X_HPOOL_NULL_INDEX);
    ASSERT_EQ(desc.surface.specular_map.h.version, 0u);
    for (u32 slot = 0u; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
    {
      ASSERT_TRUE(x_handle_is_null(desc.texture_atlases[slot].h));
      ASSERT_EQ(desc.texture_regions[slot], 0u);
      if (slot >= 3u)
      {
        LDKAssetImage image = ldk_material_texture_slot_get(&desc, slot);
        ASSERT_EQ(image.h.index, X_HPOOL_NULL_INDEX);
        ASSERT_EQ(image.h.version, 0u);
      }
    }
    if (types[i] == LDK_MATERIAL_TYPE_VERTEX_COLOR ||
        types[i] == LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT)
    {
      ASSERT_TRUE(x_handle_is_null(ldk_material_texture_slot_get(
          &desc, LDK_MATERIAL_TEXTURE_SLOT_ALBEDO).h));
    }
    ASSERT_EQ(desc.alpha_mode, LDK_MATERIAL_ALPHA_MODE_OPAQUE);
    ASSERT_FALSE(desc.occlusion_reveal);
    ASSERT_EQ(desc.alpha_cutoff, 0.5f);

    if (types[i] == LDK_MATERIAL_TYPE_TEXTURED_UNLIT ||
        types[i] == LDK_MATERIAL_TYPE_TEXTURED)
    {
      ASSERT_EQ(desc.args.textured.texture.h.index, X_HPOOL_NULL_INDEX);
      ASSERT_EQ(desc.args.textured.texture.h.version, 0u);
      ASSERT_EQ(desc.args.textured.filter, LDK_MATERIAL_TEXTURE_FILTER_NEAREST);
      ASSERT_EQ(desc.args.textured.mip_filter,
          LDK_MATERIAL_TEXTURE_MIP_FILTER_NONE);
      ASSERT_EQ(desc.args.textured.wrap_u, LDK_MATERIAL_TEXTURE_WRAP_CLAMP);
      ASSERT_EQ(desc.args.textured.wrap_v, LDK_MATERIAL_TEXTURE_WRAP_CLAMP);
      ASSERT_EQ(desc.args.textured.uv_scale.x, 1.0f);
      ASSERT_EQ(desc.args.textured.uv_scale.y, 1.0f);
      ASSERT_EQ(desc.args.textured.uv_offset.x, 0.0f);
      ASSERT_EQ(desc.args.textured.uv_offset.y, 0.0f);
      ASSERT_EQ(desc.args.textured.color, 0xffffffffu);
    }
    else
    {
      ASSERT_EQ(desc.args.vertex_color.color, 0xffffffffu);
    }
  }

  memset(&desc, 0xff, sizeof(desc));
  ASSERT_FALSE(ldk_material_desc_defaults(LDK_MATERIAL_TYPE_INVALID, &desc));
  ASSERT_EQ(desc.type, LDK_MATERIAL_TYPE_INVALID);
  ASSERT_FALSE(ldk_material_desc_is_valid(&desc));
  ASSERT_FALSE(
      ldk_material_desc_defaults(LDK_MATERIAL_TYPE_VERTEX_COLOR, NULL));
  return 0;
}

static int test_material_equality(void)
{
  LDKMaterialDesc a;
  LDKMaterialDesc b;

  memset(&a, 0xaa, sizeof(a));
  memset(&b, 0xbb, sizeof(b));
  a.texture_slot_mask = b.texture_slot_mask = 0;
  memset(a.texture_settings, 0, sizeof(a.texture_settings));
  memset(b.texture_settings, 0, sizeof(b.texture_settings));
  for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
  {
    a.texture_atlases[slot].h = x_handle_null();
    b.texture_atlases[slot].h = x_handle_null();
    a.texture_regions[slot] = b.texture_regions[slot] = 0u;
  }
  a.type = LDK_MATERIAL_TYPE_VERTEX_COLOR;
  b.type = LDK_MATERIAL_TYPE_VERTEX_COLOR;
  a.args.vertex_color.color = 0x10203040u;
  b.args.vertex_color.color = 0x10203040u;
  a.alpha_mode = b.alpha_mode = LDK_MATERIAL_ALPHA_MODE_OPAQUE;
  a.occlusion_reveal = b.occlusion_reveal = false;
  a.alpha_cutoff = b.alpha_cutoff = 0.5f;
  a.surface.specular = b.surface.specular = 0.0f;
  a.surface.shininess = b.surface.shininess = 32.0f;
  a.surface.emission = b.surface.emission = 0.0f;
  a.surface.emission_fog_resistance = b.surface.emission_fog_resistance = 0.0f;
  a.surface.normal_strength = b.surface.normal_strength = 1.0f;
  a.surface.emission_color = b.surface.emission_color = 0u;
  a.surface.metallic = b.surface.metallic = 0.0f;
  a.surface.ao_strength = b.surface.ao_strength = 0.0f;
  a.additional_textures[LDK_MATERIAL_TEXTURE_SLOT_AO - 3u].h = x_handle_null();
  b.additional_textures[LDK_MATERIAL_TEXTURE_SLOT_AO - 3u].h = x_handle_null();
  a.surface.normal_map.h = b.surface.normal_map.h = x_handle_null();
  a.surface.specular_map.h = b.surface.specular_map.h = x_handle_null();

  ASSERT_TRUE(ldk_material_desc_equal(&a, &b));
  ASSERT_EQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));

  b.surface.metallic = 0.5f;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.surface.ao_strength = 0.5f;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  LDKAssetImage ao_image = {0};
  ao_image.h.index = 9u;
  ao_image.h.version = 1u;
  ASSERT_TRUE(ldk_material_texture_slot_set(&b, LDK_MATERIAL_TEXTURE_SLOT_AO, ao_image));
  ASSERT_EQ(ldk_material_texture_slot_get(&b, LDK_MATERIAL_TEXTURE_SLOT_AO).h.index, 9u);
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.surface.shininess = 0.0f;
  ASSERT_TRUE(ldk_material_desc_is_valid(&b));
  ASSERT_TRUE(ldk_material_desc_equal(&a, &b));
  ASSERT_EQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b.surface.shininess = a.surface.shininess;
  b.surface.normal_strength = 0.0f;
  ASSERT_TRUE(ldk_material_desc_is_valid(&b));
  ASSERT_TRUE(ldk_material_desc_equal(&a, &b));
  ASSERT_EQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b.surface.normal_strength = a.surface.normal_strength;
  b.surface.specular = -0.0f;
  b.surface.emission = -0.0f;
  ASSERT_TRUE(ldk_material_desc_equal(&a, &b));
  ASSERT_EQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));

  b.args.vertex_color.color = 0x10203041u;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));

  b = a;
  b.alpha_mode = LDK_MATERIAL_ALPHA_MODE_BLEND;
  ASSERT_TRUE(ldk_material_desc_is_valid(&b));
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));

  b = a;
  b.surface.specular = 0.5f;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.surface.shininess = 64.0f;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.surface.emission = 0.25f;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.surface.emission_fog_resistance = 0.5f;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.surface.normal_strength = 0.5f;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.surface.emission_color = 0xffffffffu;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.surface.normal_map.h.index = 9u;
  b.surface.normal_map.h.version = 2u;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.surface.specular_map.h.index = 10u;
  b.surface.specular_map.h.version = 3u;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));

  ASSERT_TRUE(ldk_material_desc_defaults(LDK_MATERIAL_TYPE_TEXTURED, &a));
  ASSERT_TRUE(ldk_material_desc_defaults(LDK_MATERIAL_TYPE_TEXTURED, &b));
  a.args.textured.texture.h.index = 3u;
  a.args.textured.texture.h.version = 7u;
  b.args.textured.texture = a.args.textured.texture;

  ASSERT_TRUE(ldk_material_desc_equal(&a, &b));
  ASSERT_EQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));

  b.args.textured.texture.h.version++;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));

  b = a;
  LDKAssetImage extra = {0};
  extra.h.index = 13u;
  extra.h.version = 2u;
  ASSERT_TRUE(ldk_material_texture_slot_set(
      &b, LDK_MATERIAL_TEXTURE_SLOT_3, extra));
  ASSERT_EQ(ldk_material_texture_slot_get(
      &b, LDK_MATERIAL_TEXTURE_SLOT_3).h.index, 13u);
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  ASSERT_FALSE(ldk_material_texture_slot_set(
      &b, LDK_MATERIAL_TEXTURE_SLOT_COUNT, extra));

  b = a;
  b.args.textured.filter = LDK_MATERIAL_TEXTURE_FILTER_LINEAR;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.args.textured.mip_filter = LDK_MATERIAL_TEXTURE_MIP_FILTER_LINEAR;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.args.textured.wrap_u = LDK_MATERIAL_TEXTURE_WRAP_REPEAT;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.args.textured.wrap_v = LDK_MATERIAL_TEXTURE_WRAP_MIRROR;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.args.textured.uv_scale.x = 4.0f;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  b = a;
  b.args.textured.uv_offset.y = -0.25f;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));

  b = a;
  b.alpha_cutoff = 0.75f;
  ASSERT_TRUE(ldk_material_desc_equal(&a, &b));
  ASSERT_EQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));

  b = a;
  b.alpha_mode = LDK_MATERIAL_ALPHA_MODE_CUTOUT;
  b.alpha_cutoff = 0.25f;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  a = b;
  b.alpha_cutoff = 0.75f;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));

  b = a;
  b.type = LDK_MATERIAL_TYPE_TEXTURED_UNLIT;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));

  ASSERT_TRUE(ldk_material_desc_defaults(
      LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT, &a));
  b = a;
  b.surface.specular = 3.0f;
  b.surface.shininess = 128.0f;
  b.surface.emission = 2.0f;
  b.surface.normal_strength = 0.5f;
  b.surface.emission_color = 0xffffffffu;
  b.surface.metallic = 1.0f;
  b.surface.ao_strength = 1.0f;
  b.surface.normal_map.h.index = 11u;
  b.surface.specular_map.h.index = 12u;
  ASSERT_TRUE(ldk_material_desc_equal(&a, &b));
  ASSERT_EQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  return 0;
}

static int test_invalid_material_descriptors(void)
{
  LDKMaterialDesc invalid = {0};
  LDKMaterialDesc valid;

  ASSERT_TRUE(
      ldk_material_desc_defaults(LDK_MATERIAL_TYPE_VERTEX_COLOR, &valid));
  ASSERT_FALSE(ldk_material_desc_equal(NULL, &valid));
  ASSERT_FALSE(ldk_material_desc_equal(&valid, NULL));
  ASSERT_FALSE(ldk_material_desc_equal(&invalid, &valid));
  ASSERT_EQ(ldk_material_desc_hash(NULL), 0u);
  ASSERT_EQ(ldk_material_desc_hash(&invalid), 0u);

  invalid = valid;
  invalid.surface.specular = -1.0f;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.surface.shininess = -1.0f;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.surface.emission = -1.0f;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.surface.emission_fog_resistance = -0.1f;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid.surface.emission_fog_resistance = 1.1f;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid.surface.emission_fog_resistance = NAN;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid.surface.emission_fog_resistance = 1.0f;
  ASSERT_TRUE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.surface.normal_strength = -1.0f;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.surface.metallic = -0.1f;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid.surface.metallic = 1.1f;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.surface.ao_strength = NAN;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid.surface.ao_strength = 1.1f;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.alpha_mode = LDK_MATERIAL_ALPHA_MODE_CUTOUT;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));

  ASSERT_TRUE(ldk_material_desc_defaults(LDK_MATERIAL_TYPE_TEXTURED, &valid));
  invalid = valid;
  invalid.args.textured.filter = (LDKMaterialTextureFilter)99;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.args.textured.mip_filter = (LDKMaterialTextureMipFilter)99;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.args.textured.wrap_u = (LDKMaterialTextureWrap)99;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.args.textured.wrap_v = (LDKMaterialTextureWrap)99;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.args.textured.uv_scale.x = NAN;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.args.textured.uv_offset.y = INFINITY;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.alpha_mode = (LDKMaterialAlphaMode)99;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid = valid;
  invalid.alpha_mode = LDK_MATERIAL_ALPHA_MODE_CUTOUT;
  invalid.alpha_cutoff = -0.1f;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  invalid.alpha_cutoff = 1.1f;
  ASSERT_FALSE(ldk_material_desc_is_valid(&invalid));
  return 0;
}

static int test_renderer_material_lifecycle(void)
{
  LDKRenderer renderer = {0};
  LDKRendererMaterialDesc desc = {0};
  renderer.is_initialized = true;

  desc.type = LDK_MATERIAL_TYPE_VERTEX_COLOR;
  desc.texture.id = 77u;
  desc.color = 0x10203040u;
  desc.specular = 0.25f;
  desc.shininess = 0.0f;
  desc.emission = 0.5f;
  desc.emission_fog_resistance = 0.75f;
  desc.occlusion_reveal = true;

  LDKResourceMaterial material = ldk_renderer_material_create(&renderer, &desc);
  ASSERT_TRUE(ldk_renderer_material_is_valid(&renderer, material));
  ASSERT_EQ(renderer.material_count, 1u);
  ASSERT_EQ(renderer.materials[0].desc.type, LDK_MATERIAL_TYPE_VERTEX_COLOR);
  ASSERT_EQ(renderer.materials[0].desc.texture.id, LDK_RHI_INVALID_RESOURCE);
  ASSERT_EQ(renderer.materials[0].desc.normal_map.id, LDK_RHI_INVALID_RESOURCE);
  ASSERT_EQ(
      renderer.materials[0].desc.specular_map.id, LDK_RHI_INVALID_RESOURCE);
  ASSERT_EQ(renderer.materials[0].desc.color, 0x10203040u);
  ASSERT_EQ(renderer.materials[0].desc.specular, 0.25f);
  ASSERT_EQ(renderer.materials[0].desc.shininess, 32.0f);
  ASSERT_EQ(renderer.materials[0].desc.emission, 0.5f);
  ASSERT_EQ(renderer.materials[0].desc.emission_fog_resistance, 0.75f);
  ASSERT_EQ(renderer.materials[0].desc.alpha_mode,
      LDK_MATERIAL_ALPHA_MODE_OPAQUE);
  ASSERT_EQ(renderer.materials[0].desc.alpha_cutoff, 0.5f);
  ASSERT_TRUE(renderer.materials[0].desc.occlusion_reveal);
  ASSERT_EQ(renderer.materials[0].selection,
      LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR);
  ASSERT_NEQ(renderer.materials[0].render_key, 0u);

  renderer.default_material = material;
  ASSERT_EQ(ldk_renderer_material_default_get(&renderer).id, material.id);

  ldk_renderer_material_destroy(&renderer, material);
  ASSERT_FALSE(ldk_renderer_material_is_valid(&renderer, material));
  ASSERT_EQ(ldk_renderer_material_default_get(&renderer).id,
      LDK_RHI_INVALID_RESOURCE);
  ldk_renderer_material_destroy(&renderer, material);

  LDKResourceMaterial null_material = ldk_renderer_material_null();
  ASSERT_FALSE(ldk_renderer_material_is_valid(&renderer, null_material));

  free(renderer.materials);
  return 0;
}

static int test_renderer_mesh_submission_requires_material(void)
{
  LDKRenderer renderer = {0};
  LDKRendererMaterialDesc material_desc = {0};
  LDKResourceMesh mesh = {0};
  Mat4 world = {0};
  renderer.is_initialized = true;

  renderer.meshes =
      (LDKRendererMeshResource *)calloc(1, sizeof(LDKRendererMeshResource));
  ASSERT_TRUE(renderer.meshes != NULL);
  renderer.mesh_count = 1;
  renderer.mesh_capacity = 1;
  renderer.meshes[0].alive = true;
  renderer.meshes[0].index_count = 3;
  mesh.id = 1u;

  material_desc.type = LDK_MATERIAL_TYPE_VERTEX_COLOR;
  material_desc.color = 0xffffffffu;
  LDKResourceMaterial material =
      ldk_renderer_material_create(&renderer, &material_desc);
  ASSERT_TRUE(ldk_renderer_material_is_valid(&renderer, material));

  ASSERT_TRUE(ldk_renderer_submit_mesh(&renderer, mesh, material, world));
  ASSERT_EQ(renderer.submitted_mesh_count, 1u);
  ASSERT_EQ(renderer.submitted_meshes[0].mesh.id, mesh.id);
  ASSERT_EQ(renderer.submitted_meshes[0].material.id, material.id);
  ASSERT_EQ(renderer.submitted_meshes[0].view_id, LDK_RENDERER_VIEW_ALL);

  ASSERT_FALSE(ldk_renderer_submit_mesh(
      &renderer, mesh, ldk_renderer_material_null(), world));
  ASSERT_EQ(renderer.submitted_mesh_count, 1u);

  ldk_renderer_material_destroy(&renderer, material);
  free(renderer.submitted_meshes);
  free(renderer.materials);
  free(renderer.meshes);
  return 0;
}

static int test_renderer_textured_material(void)
{
  LDKRenderer renderer = {0};
  LDKRendererMaterialDesc desc = {0};
  renderer.is_initialized = true;

  desc.type = LDK_MATERIAL_TYPE_TEXTURED;
  desc.color = 0xffffffffu;
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));

  renderer.textures = (LDKRendererTextureResource *)calloc(
      3, sizeof(LDKRendererTextureResource));
  ASSERT_TRUE(renderer.textures != NULL);
  renderer.texture_count = 3;
  renderer.texture_capacity = 3;
  renderer.textures[0].alive = true;
  renderer.textures[1].alive = true;
  renderer.textures[2].alive = true;
  desc.texture.id = 1u;
  desc.normal_map.id = 2u;
  desc.specular_map.id = 3u;
  desc.alpha_mode = LDK_MATERIAL_ALPHA_MODE_OPAQUE;
  desc.alpha_cutoff = 0.5f;

  LDKResourceMaterial material = ldk_renderer_material_create(&renderer, &desc);
  ASSERT_TRUE(ldk_renderer_material_is_valid(&renderer, material));
  ASSERT_EQ(renderer.materials[0].desc.texture.id, 1u);
  ASSERT_EQ(renderer.materials[0].desc.normal_map.id, 2u);
  ASSERT_EQ(renderer.materials[0].desc.specular_map.id, 3u);
  ASSERT_EQ(renderer.materials[0].desc.color, 0xffffffffu);
  ASSERT_EQ(renderer.materials[0].desc.shininess, 32.0f);
  ASSERT_EQ(renderer.materials[0].selection,
      LDK_RENDERER_MATERIAL_SELECTION_TEXTURED);
  ASSERT_NEQ(renderer.materials[0].render_key, 0u);

  desc.type = LDK_MATERIAL_TYPE_TEXTURED_UNLIT;
  desc.emission_fog_resistance = 1.0f;
  LDKResourceMaterial unlit_material =
      ldk_renderer_material_create(&renderer, &desc);
  ASSERT_TRUE(ldk_renderer_material_is_valid(&renderer, unlit_material));
  ASSERT_EQ(renderer.materials[1].desc.normal_map.id, LDK_RHI_INVALID_RESOURCE);
  ASSERT_EQ(
      renderer.materials[1].desc.specular_map.id, LDK_RHI_INVALID_RESOURCE);
  ASSERT_EQ(renderer.materials[1].desc.shininess, 32.0f);
  ASSERT_EQ(renderer.materials[1].desc.emission_fog_resistance, 0.0f);
  ASSERT_EQ(renderer.materials[1].selection,
      LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_UNLIT);
  ASSERT_NEQ(renderer.materials[0].render_key,
      renderer.materials[1].render_key);

  desc.type = LDK_MATERIAL_TYPE_TEXTURED;
  desc.alpha_mode = LDK_MATERIAL_ALPHA_MODE_CUTOUT;
  desc.alpha_cutoff = 0.35f;
  LDKResourceMaterial cutout_material =
      ldk_renderer_material_create(&renderer, &desc);
  ASSERT_TRUE(ldk_renderer_material_is_valid(&renderer, cutout_material));
  ASSERT_EQ(renderer.materials[2].desc.alpha_mode,
      LDK_MATERIAL_ALPHA_MODE_CUTOUT);
  ASSERT_EQ(renderer.materials[2].desc.alpha_cutoff, 0.35f);
  ASSERT_EQ(renderer.materials[2].selection,
      LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_CUTOUT);
  ASSERT_NEQ(renderer.materials[0].render_key,
      renderer.materials[2].render_key);

  desc.type = LDK_MATERIAL_TYPE_TEXTURED_UNLIT;
  LDKResourceMaterial unlit_cutout_material =
      ldk_renderer_material_create(&renderer, &desc);
  ASSERT_TRUE(
      ldk_renderer_material_is_valid(&renderer, unlit_cutout_material));
  ASSERT_EQ(renderer.materials[3].selection,
      LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_UNLIT_CUTOUT);

  desc.type = LDK_MATERIAL_TYPE_TEXTURED;
  desc.alpha_mode = LDK_MATERIAL_ALPHA_MODE_BLEND;
  LDKResourceMaterial blend_material =
      ldk_renderer_material_create(&renderer, &desc);
  ASSERT_TRUE(ldk_renderer_material_is_valid(&renderer, blend_material));
  ASSERT_EQ(renderer.materials[4].selection,
      LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_BLEND);

  desc.type = LDK_MATERIAL_TYPE_TEXTURED_UNLIT;
  LDKResourceMaterial unlit_blend_material =
      ldk_renderer_material_create(&renderer, &desc);
  ASSERT_TRUE(ldk_renderer_material_is_valid(&renderer, unlit_blend_material));
  ASSERT_EQ(renderer.materials[5].selection,
      LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_UNLIT_BLEND);

  ldk_renderer_material_destroy(&renderer, material);
  ldk_renderer_material_destroy(&renderer, unlit_material);
  ldk_renderer_material_destroy(&renderer, cutout_material);
  ldk_renderer_material_destroy(&renderer, unlit_cutout_material);
  ldk_renderer_material_destroy(&renderer, blend_material);
  ldk_renderer_material_destroy(&renderer, unlit_blend_material);
  free(renderer.materials);
  free(renderer.textures);
  return 0;
}

static int test_renderer_material_selection_and_render_key(void)
{
  LDKRenderer renderer = {0};
  LDKRendererMaterialDesc desc = {0};
  renderer.is_initialized = true;

  desc.type = LDK_MATERIAL_TYPE_VERTEX_COLOR;
  desc.color = 0xffffffffu;
  LDKResourceMaterial lit_white =
      ldk_renderer_material_create(&renderer, &desc);

  desc.color = 0xff0000ffu;
  LDKResourceMaterial lit_red =
      ldk_renderer_material_create(&renderer, &desc);

  desc.type = LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT;
  LDKResourceMaterial unlit_red =
      ldk_renderer_material_create(&renderer, &desc);

  desc.type = LDK_MATERIAL_TYPE_VERTEX_COLOR;
  desc.alpha_mode = LDK_MATERIAL_ALPHA_MODE_BLEND;
  LDKResourceMaterial lit_blend =
      ldk_renderer_material_create(&renderer, &desc);

  desc.type = LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT;
  LDKResourceMaterial unlit_blend =
      ldk_renderer_material_create(&renderer, &desc);

  ASSERT_TRUE(ldk_renderer_material_is_valid(&renderer, lit_white));
  ASSERT_TRUE(ldk_renderer_material_is_valid(&renderer, lit_red));
  ASSERT_TRUE(ldk_renderer_material_is_valid(&renderer, unlit_red));
  ASSERT_TRUE(ldk_renderer_material_is_valid(&renderer, lit_blend));
  ASSERT_TRUE(ldk_renderer_material_is_valid(&renderer, unlit_blend));

  LDKRendererMaterialResource* lit_white_resource =
      &renderer.materials[lit_white.id - 1u];
  LDKRendererMaterialResource* lit_red_resource =
      &renderer.materials[lit_red.id - 1u];
  LDKRendererMaterialResource* unlit_red_resource =
      &renderer.materials[unlit_red.id - 1u];
  LDKRendererMaterialResource* lit_blend_resource =
      &renderer.materials[lit_blend.id - 1u];
  LDKRendererMaterialResource* unlit_blend_resource =
      &renderer.materials[unlit_blend.id - 1u];

  ASSERT_EQ(lit_white_resource->selection,
      LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR);
  ASSERT_EQ(lit_red_resource->selection,
      LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR);
  ASSERT_EQ(unlit_red_resource->selection,
      LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR_UNLIT);
  ASSERT_EQ(lit_blend_resource->selection,
      LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR_BLEND);
  ASSERT_EQ(unlit_blend_resource->selection,
      LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR_UNLIT_BLEND);
  ASSERT_EQ(lit_white_resource->render_key, lit_red_resource->render_key);
  ASSERT_NEQ(lit_white_resource->render_key, lit_blend_resource->render_key);
  ASSERT_NEQ(lit_white_resource->render_key, unlit_red_resource->render_key);

  free(renderer.materials);
  return 0;
}

static int test_renderer_material_rejects_invalid_input(void)
{
  LDKRenderer renderer = {0};
  LDKRendererMaterialDesc desc = {0};

  desc.type = LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT;
  desc.color = 0xffffffffu;

  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));

  renderer.is_initialized = true;
  desc.type = LDK_MATERIAL_TYPE_INVALID;
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, NULL)));
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(NULL, &desc)));

  desc.type = LDK_MATERIAL_TYPE_VERTEX_COLOR;
  desc.alpha_mode = LDK_MATERIAL_ALPHA_MODE_CUTOUT;
  desc.alpha_cutoff = 0.5f;
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));
  desc.alpha_mode = LDK_MATERIAL_ALPHA_MODE_OPAQUE;
  desc.shininess = -1.0f;
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));
  desc.shininess = 32.0f;
  desc.specular = -1.0f;
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));
  desc.specular = 0.0f;
  desc.emission = -1.0f;
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));
  desc.emission = 0.0f;
  desc.emission_fog_resistance = -0.1f;
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));
  desc.emission_fog_resistance = 1.1f;
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));
  desc.emission_fog_resistance = NAN;
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));
  desc.emission_fog_resistance = 0.0f;
  desc.normal_map.id = 1u;
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));

  renderer.textures = (LDKRendererTextureResource *)calloc(
      1, sizeof(LDKRendererTextureResource));
  ASSERT_TRUE(renderer.textures != NULL);
  renderer.texture_count = 1;
  renderer.texture_capacity = 1;
  renderer.textures[0].alive = true;
  desc = (LDKRendererMaterialDesc){0};
  desc.type = LDK_MATERIAL_TYPE_TEXTURED_UNLIT;
  desc.texture.id = 1u;
  desc.alpha_mode = (LDKMaterialAlphaMode)99;
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));
  desc.alpha_mode = LDK_MATERIAL_ALPHA_MODE_CUTOUT;
  desc.alpha_cutoff = -0.1f;
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));
  desc.alpha_cutoff = 1.1f;
  ASSERT_FALSE(ldk_renderer_material_is_valid(
      &renderer, ldk_renderer_material_create(&renderer, &desc)));
  free(renderer.textures);

  return 0;
}

static int test_mesh_source_authored_material(void)
{
  LDKMeshSource mesh_source = {0};
  LDKMaterialDesc material = {0};

  ASSERT_TRUE(ldk_material_desc_defaults(
      LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT, &material));
  material.args.vertex_color.color = 0x204060ffu;

  ASSERT_TRUE(ldk_mesh_source_set_material(&mesh_source, &material));
  ASSERT_TRUE(mesh_source.material_dirty);
  ASSERT_TRUE(ldk_material_desc_equal(&mesh_source.material, &material));

  mesh_source.material_dirty = false;
  ASSERT_TRUE(ldk_mesh_source_set_material(&mesh_source, &material));
  ASSERT_FALSE(mesh_source.material_dirty);

  LDKMaterialDesc invalid = {0};
  ASSERT_FALSE(ldk_mesh_source_set_material(&mesh_source, &invalid));
  ASSERT_FALSE(ldk_mesh_source_set_material(NULL, &material));
  ASSERT_FALSE(ldk_mesh_source_set_material(&mesh_source, NULL));
  ASSERT_TRUE(ldk_material_desc_equal(&mesh_source.material, &material));

  LDKAssetMesh asset = {0};
  asset.h.index = 3u;
  asset.h.version = 7u;
  mesh_source.renderer_mesh.id = 12u;
  ASSERT_TRUE(ldk_mesh_source_set_data(&mesh_source, asset));
  ASSERT_TRUE(mesh_source.dirty);
  ASSERT_EQ(mesh_source.renderer_mesh.id, LDK_RHI_INVALID_RESOURCE);
  ASSERT_EQ(mesh_source.source_asset.h.index, asset.h.index);
  ASSERT_EQ(mesh_source.source_asset.h.version, asset.h.version);
  ASSERT_TRUE(ldk_material_desc_equal(&mesh_source.material, &material));

  /* Assigning the same asset and mesh index keeps the renderer resource. */
  mesh_source.renderer_mesh.id = 12u;
  ASSERT_TRUE(ldk_mesh_source_set_data(&mesh_source, asset));
  ASSERT_EQ(mesh_source.renderer_mesh.id, 12u);

  /* A different asset generation must invalidate the old resource. */
  asset.h.version += 1u;
  ASSERT_TRUE(ldk_mesh_source_set_data(&mesh_source, asset));
  ASSERT_EQ(mesh_source.renderer_mesh.id, LDK_RHI_INVALID_RESOURCE);

  return 0;
}

typedef struct TestImageBackend
{
  u32 texture_create_count;
  u32 sampler_create_count;
  LDKRHITextureDesc last_texture_desc;
  LDKRHISamplerDesc sampler_descs[8];
} TestImageBackend;

static LDKRHITexture s_test_image_upload(
    void* user, const LDKRHITextureDesc* desc)
{
  TestImageBackend* backend = (TestImageBackend*)user;
  backend->last_texture_desc = *desc;
  backend->texture_create_count += 1;
  return backend->texture_create_count;
}

static LDKRHISampler s_test_image_sampler(
    void* user, const LDKRHISamplerDesc* desc)
{
  TestImageBackend* backend = (TestImageBackend*)user;
  if (backend->sampler_create_count <
      sizeof(backend->sampler_descs) / sizeof(backend->sampler_descs[0]))
  {
    backend->sampler_descs[backend->sampler_create_count] = *desc;
  }
  backend->sampler_create_count += 1;
  return 100u + backend->sampler_create_count;
}

static void s_test_image_destroy(void* user, LDKRHIResource resource)
{
  (void)user;
  (void)resource;
}

static int test_shared_image_cache(void)
{
  LDKAssetManager assets = {0};
  XHPoolConfig config = {0};
  config.page_capacity = 4;
  config.initial_pages = 1;
  ASSERT_TRUE(x_hpool_init(&assets.pool, sizeof(LDKAssetInfo), config,
      NULL, NULL, NULL));
  u32 pixel = 0xffffffffu;
  LDKAssetImageData data = {ldk_image_create(1, 1, &pixel)};
  ASSERT_TRUE(data.image != NULL);
  LDKAssetImage image = {x_hpool_alloc(&assets.pool)};
  LDKAssetInfo* info = x_hpool_get(&assets.pool, image.h);
  memset(info, 0, sizeof(*info));
  info->type = LDK_ASSET_TYPE_IMAGE;
  info->data = &data;

  TestImageBackend backend = {0};
  LDKRHIContext rhi = {0};
  LDKRHIContextDesc rhi_desc = {0};
  LDKRHIFunctions functions = {0};
  rhi_desc.backend_type = LDK_RHI_BACKEND_OPENGL33;
  rhi_desc.backend_user_data = &backend;
  functions.texture_create = s_test_image_upload;
  functions.create_sampler = s_test_image_sampler;
  functions.texture_destroy = s_test_image_destroy;
  functions.destroy_sampler = s_test_image_destroy;
  ASSERT_TRUE(ldk_rhi_initialize(&rhi, &rhi_desc, &functions));
  LDKRenderer renderer = {0};
  renderer.rhi = &rhi;
  renderer.is_initialized = true;
  LDKResourceTexture a = ldk_renderer_image_acquire(&renderer, &assets, image);
  LDKResourceTexture b = ldk_renderer_image_acquire(&renderer, &assets, image);
  ASSERT_TRUE(ldk_renderer_texture_is_valid(&renderer, a));
  ASSERT_EQ(a.id, b.id);
  ASSERT_EQ(backend.texture_create_count, 1u);
  ldk_renderer_texture_destroy(&renderer, a);
  ASSERT_TRUE(ldk_renderer_texture_is_valid(&renderer, a));
  ldk_renderer_image_release(&renderer, a);
  ASSERT_TRUE(ldk_renderer_texture_is_valid(&renderer, b));

  x_hpool_free(&assets.pool, image.h);
  ASSERT_EQ(ldk_renderer_image_acquire(&renderer, &assets, image).id, 0u);
  LDKAssetImage replacement = {x_hpool_alloc(&assets.pool)};
  info = x_hpool_get(&assets.pool, replacement.h);
  memset(info, 0, sizeof(*info));
  info->type = LDK_ASSET_TYPE_IMAGE;
  info->data = &data;
  LDKResourceTexture c =
      ldk_renderer_image_acquire(&renderer, &assets, replacement);
  ASSERT_NEQ(c.id, b.id);
  ASSERT_EQ(backend.texture_create_count, 2u);
  ldk_renderer_image_release(&renderer, b);
  ASSERT_FALSE(ldk_renderer_texture_is_valid(&renderer, b));
  ldk_renderer_image_release(&renderer, c);
  ASSERT_FALSE(ldk_renderer_texture_is_valid(&renderer, c));
  ldk_renderer_image_release(&renderer, c);
  ldk_rhi_terminate(&rhi);
  free(renderer.textures);
  ldk_image_destroy(data.image);
  x_hpool_term(&assets.pool);
  return 0;
}

static int test_material_sampling_reuses_image_texture(void)
{
  LDKAssetManager assets = {0};
  XHPoolConfig config = {0};
  config.page_capacity = 4;
  config.initial_pages = 1;
  ASSERT_TRUE(x_hpool_init(&assets.pool, sizeof(LDKAssetInfo), config,
      NULL, NULL, NULL));

  u32 pixels[16];
  for (u32 i = 0; i < 16u; ++i)
  {
    pixels[i] = 0xffffffffu;
  }
  LDKAssetImageData data = {ldk_image_create(4, 4, pixels)};
  ASSERT_TRUE(data.image != NULL);
  LDKAssetImage image = {x_hpool_alloc(&assets.pool)};
  LDKAssetInfo* info = x_hpool_get(&assets.pool, image.h);
  memset(info, 0, sizeof(*info));
  info->type = LDK_ASSET_TYPE_IMAGE;
  info->data = &data;

  TestImageBackend backend = {0};
  LDKRHIContext rhi = {0};
  LDKRHIContextDesc rhi_desc = {0};
  LDKRHIFunctions functions = {0};
  rhi_desc.backend_type = LDK_RHI_BACKEND_OPENGL33;
  rhi_desc.backend_user_data = &backend;
  functions.texture_create = s_test_image_upload;
  functions.create_sampler = s_test_image_sampler;
  functions.texture_destroy = s_test_image_destroy;
  functions.destroy_sampler = s_test_image_destroy;
  ASSERT_TRUE(ldk_rhi_initialize(&rhi, &rhi_desc, &functions));

  LDKRenderer renderer = {0};
  renderer.rhi = &rhi;
  renderer.is_initialized = true;

  LDKMaterialDesc default_desc;
  LDKMaterialDesc repeated_desc;
  ASSERT_TRUE(ldk_material_desc_defaults(
      LDK_MATERIAL_TYPE_TEXTURED_UNLIT, &default_desc));
  default_desc.args.textured.texture = image;
  default_desc.additional_textures[0] = image;
  repeated_desc = default_desc;
  repeated_desc.args.textured.filter = LDK_MATERIAL_TEXTURE_FILTER_LINEAR;
  repeated_desc.args.textured.mip_filter =
      LDK_MATERIAL_TEXTURE_MIP_FILTER_LINEAR;
  repeated_desc.args.textured.anisotropy = 8u;
  repeated_desc.args.textured.wrap_u = LDK_MATERIAL_TEXTURE_WRAP_REPEAT;
  repeated_desc.args.textured.wrap_v = LDK_MATERIAL_TEXTURE_WRAP_REPEAT;
  repeated_desc.args.textured.uv_scale = (Vec2){4.0f, 2.0f};
  repeated_desc.args.textured.uv_offset = (Vec2){0.25f, -0.5f};

  LDKResourceMaterial material_a = ldk_renderer_material_null();
  LDKResourceMaterial material_b = ldk_renderer_material_null();
  LDKResourceMaterial material_c = ldk_renderer_material_null();
  LDKResourceTexture texture_a = ldk_renderer_texture_null();
  LDKResourceTexture texture_b = ldk_renderer_texture_null();
  LDKResourceTexture texture_c = ldk_renderer_texture_null();
  LDKResourceTexture normal_a = ldk_renderer_texture_null();
  LDKResourceTexture normal_b = ldk_renderer_texture_null();
  LDKResourceTexture normal_c = ldk_renderer_texture_null();
  LDKResourceTexture specular_a = ldk_renderer_texture_null();
  LDKResourceTexture specular_b = ldk_renderer_texture_null();
  LDKResourceTexture specular_c = ldk_renderer_texture_null();

  ASSERT_TRUE(ldk_renderer_material_resolve(&renderer, &assets, &default_desc,
      &material_a, &texture_a, &normal_a, &specular_a));
  ASSERT_TRUE(ldk_renderer_material_resolve(&renderer, &assets, &repeated_desc,
      &material_b, &texture_b, &normal_b, &specular_b));
  ASSERT_TRUE(ldk_renderer_material_resolve(&renderer, &assets, &repeated_desc,
      &material_c, &texture_c, &normal_c, &specular_c));

  ASSERT_EQ(texture_a.id, texture_b.id);
  ASSERT_EQ(texture_b.id, texture_c.id);
  ASSERT_EQ(backend.texture_create_count, 2u);
  /* Identical materials share the renderer material and acquire optional
   * texture slots only once. Albedo is still acquired per caller. */
  ASSERT_EQ(material_b.id, material_c.id);
  ASSERT_EQ(renderer.materials[material_b.id - 1u].ref_count, 2u);
  ASSERT_EQ(renderer.textures[texture_a.id - 1u].image_references, 3u);
  ASSERT_EQ(renderer.textures[texture_a.id - 1u].format,
      LDK_RHI_FORMAT_RGBA8_SRGB);
  ASSERT_EQ(backend.last_texture_desc.mip_count, 3u);
  /* sRGB albedo and linear data use separate GPU textures, each with a
   * default sampler. Customized material sampling adds a third sampler. */
  ASSERT_EQ(backend.sampler_create_count, 3u);
  ASSERT_EQ(backend.sampler_descs[0].mip_filter, LDK_RHI_FILTER_NONE);
  ASSERT_EQ(backend.sampler_descs[1].mip_filter, LDK_RHI_FILTER_NONE);
  ASSERT_EQ(backend.sampler_descs[2].mip_filter, LDK_RHI_FILTER_LINEAR);
  ASSERT_EQ(backend.sampler_descs[2].min_filter, LDK_RHI_FILTER_LINEAR);
  ASSERT_EQ(backend.sampler_descs[2].anisotropy, 8u);

  LDKRendererMaterialResource* resource_a =
      &renderer.materials[material_a.id - 1u];
  LDKRendererMaterialResource* resource_b =
      &renderer.materials[material_b.id - 1u];
  LDKRendererMaterialResource* resource_c =
      &renderer.materials[material_c.id - 1u];
  LDKResourceTexture data_texture = resource_a->desc.additional_textures[0];
  ASSERT_NEQ(data_texture.id, texture_a.id);
  ASSERT_EQ(renderer.textures[data_texture.id - 1u].format,
      LDK_RHI_FORMAT_RGBA8_UNORM);
  ASSERT_EQ(renderer.textures[data_texture.id - 1u].image_references, 2u);
  ASSERT_EQ(resource_b->desc.additional_textures[0].id, data_texture.id);
  ASSERT_EQ(resource_c->desc.additional_textures[0].id, data_texture.id);
  ASSERT_EQ(resource_a->texture_sampler, LDK_RHI_INVALID_RESOURCE);
  ASSERT_NEQ(resource_b->texture_sampler, LDK_RHI_INVALID_RESOURCE);
  ASSERT_EQ(resource_b->texture_sampler, resource_c->texture_sampler);
  ASSERT_EQ(resource_b->uv_scale.x, 4.0f);
  ASSERT_EQ(resource_b->uv_scale.y, 2.0f);
  ASSERT_EQ(resource_b->uv_offset.x, 0.25f);
  ASSERT_EQ(resource_b->uv_offset.y, -0.5f);

  repeated_desc.texture_settings[3] =
      ldk_material_texture_settings_get(&repeated_desc, 3);
  repeated_desc.texture_settings[3].independent = true;
  repeated_desc.texture_settings[3].wrap_u = LDK_MATERIAL_TEXTURE_WRAP_MIRROR;
  repeated_desc.texture_settings[3].uv_scale.x = 8.0f;
  ASSERT_TRUE(ldk_renderer_material_resolve(&renderer, &assets, &repeated_desc,
      &material_c, &texture_c, &normal_c, &specular_c));
  resource_c = &renderer.materials[material_c.id - 1u];
  ASSERT_EQ(resource_c->texture_samplers[0], resource_b->texture_samplers[0]);
  ASSERT_NEQ(resource_c->texture_samplers[3], resource_c->texture_samplers[0]);
  ASSERT_EQ(resource_c->texture_uv_scales[0].x, 4.0f);
  ASSERT_EQ(resource_c->texture_uv_scales[3].x, 8.0f);
  ASSERT_EQ(resource_c->render_key, resource_b->render_key);
  ASSERT_EQ(backend.texture_create_count, 2u);
  ASSERT_EQ(backend.sampler_create_count, 4u);

  ldk_renderer_material_destroy(&renderer, material_a);
  ldk_renderer_material_destroy(&renderer, material_b);
  ldk_renderer_material_destroy(&renderer, material_c);
  ASSERT_EQ(renderer.textures[texture_a.id - 1u].image_references, 3u);
  ldk_renderer_image_release(&renderer, texture_a);
  ldk_renderer_image_release(&renderer, texture_b);
  ldk_renderer_image_release(&renderer, texture_c);
  for (u32 i = 0; i < renderer.material_sampler_count; ++i)
  {
    ldk_rhi_sampler_destroy(&rhi, renderer.material_samplers[i].sampler);
  }
  ldk_rhi_terminate(&rhi);
  free(renderer.material_samplers);
  free(renderer.materials);
  free(renderer.textures);
  ldk_image_destroy(data.image);
  x_hpool_term(&assets.pool);
  return 0;
}

typedef struct TestRendererInstancingBackend
{
  u64 next_resource;
  u32 draw_indexed_count;
  u32 draw_indexed_instanced_count;
  u32 instance_count;
  Vec4 captured_uv_rects[2];
  bool captured_uv_rects_valid;
  bool fail_instance_upload;
  bool fail_instance_allocation;
  u32 water_bindings_count;
  LDKRHIBindingsDesc water_bindings[3];
  u32 water_params_count;
  float water_texture_flags[4][LDK_RENDERER_WATER_TEXTURE_SILHOUETTE];
  u32 shadow_cutout_bindings_count;
  LDKRHIBindingsDesc shadow_cutout_bindings;
  u32 shadow_material_update_count;
  LDKRHIBindings last_bound_bindings;
  LDKRHIBindings previous_bound_bindings;
  float shadow_alpha;
  float shadow_alpha_cutoff;
} TestRendererInstancingBackend;

static LDKRHIBuffer s_test_renderer_instancing_buffer_create(
    void *user, const LDKRHIBufferDesc *desc)
{
  TestRendererInstancingBackend *backend =
      (TestRendererInstancingBackend *)user;
  if (backend->fail_instance_allocation &&
      (desc->usage & LDK_RHI_BUFFER_USAGE_VERTEX))
  {
    return LDK_RHI_INVALID_RESOURCE;
  }
  return ++backend->next_resource;
}

static bool s_test_renderer_instancing_buffer_update(void *user,
    LDKRHIBuffer buffer, u32 offset, u32 size, const void *data)
{
  TestRendererInstancingBackend *backend = user;
  (void)buffer;
  (void)offset;
  if (offset == 0u && size == sizeof(backend->captured_uv_rects))
  {
    memcpy(backend->captured_uv_rects, data, size);
    backend->captured_uv_rects_valid = true;
  }
  if (buffer == 204u && offset == 0u && size >= 2u * sizeof(float))
  {
    const float *alpha_and_cutoff = (const float *)data;
    backend->shadow_alpha = alpha_and_cutoff[0];
    backend->shadow_alpha_cutoff = alpha_and_cutoff[1];
    backend->shadow_material_update_count++;
  }
  if (buffer == 603u && offset == 0u &&
      backend->water_params_count < 4u &&
      size >= 368u + sizeof(backend->water_texture_flags[0]))
  {
    memcpy(backend->water_texture_flags[backend->water_params_count++],
        (const u8 *)data + 368u, sizeof(backend->water_texture_flags[0]));
  }
  return !backend->fail_instance_upload || size != 2 * sizeof(Mat4);
}

static LDKRHIBindings s_test_water_bindings_create(
    void *user, const LDKRHIBindingsDesc *desc)
{
  TestRendererInstancingBackend *backend = user;
  if (desc->layout == 604u && backend->water_bindings_count < 3u)
  {
    backend->water_bindings[backend->water_bindings_count++] = *desc;
  }
  return ++backend->next_resource;
}

static LDKRHIBindings s_test_shadow_cutout_bindings_create(
    void *user, const LDKRHIBindingsDesc *desc)
{
  TestRendererInstancingBackend *backend = user;
  if (desc->layout == 210u && desc->binding_count == 4u)
  {
    backend->shadow_cutout_bindings = *desc;
    backend->shadow_cutout_bindings_count++;
  }
  return ++backend->next_resource;
}

static void s_test_renderer_instancing_pass_begin(
    void *user, const LDKRHIPassDesc *desc)
{
  (void)user;
  (void)desc;
}

static void s_test_renderer_instancing_pass_end(void *user)
{
  (void)user;
}

static void s_test_renderer_instancing_pipeline_bind(
    void *user, LDKRHIPipeline pipeline)
{
  (void)user;
  (void)pipeline;
}

static void s_test_renderer_instancing_bindings_bind(
    void *user, LDKRHIBindings bindings)
{
  TestRendererInstancingBackend *backend = user;
  backend->previous_bound_bindings = backend->last_bound_bindings;
  backend->last_bound_bindings = bindings;
}

static void s_test_renderer_instancing_vertex_buffer_bind_at(void *user,
    u32 slot, LDKRHIBuffer buffer, u32 offset)
{
  (void)user;
  (void)slot;
  (void)buffer;
  (void)offset;
}

static void s_test_renderer_instancing_index_buffer_bind(void *user,
    LDKRHIBuffer buffer, u32 offset, LDKRHIIndexType index_type)
{
  (void)user;
  (void)buffer;
  (void)offset;
  (void)index_type;
}

static void s_test_renderer_instancing_draw_indexed(
    void *user, const LDKRHIDrawIndexedDesc *desc)
{
  TestRendererInstancingBackend *backend =
      (TestRendererInstancingBackend *)user;
  (void)desc;
  backend->draw_indexed_count++;
}

static void s_test_renderer_instancing_draw_indexed_instanced(
    void *user, const LDKRHIDrawIndexedInstancedDesc *desc)
{
  TestRendererInstancingBackend *backend =
      (TestRendererInstancingBackend *)user;
  backend->draw_indexed_instanced_count++;
  backend->instance_count += desc->instance_count;
}

static bool s_test_renderer_instancing_setup(LDKRenderer *renderer,
    LDKRHIContext *rhi, TestRendererInstancingBackend *backend,
    bool instancing_supported, bool explicit_instances)
{
  LDKRHIContextDesc rhi_desc = {0};
  LDKRHIFunctions functions = {0};
  rhi_desc.backend_type = LDK_RHI_BACKEND_OPENGL33;
  rhi_desc.backend_user_data = backend;
  functions.buffer_create = s_test_renderer_instancing_buffer_create;
  functions.buffer_update = s_test_renderer_instancing_buffer_update;
  functions.pass_begin = s_test_renderer_instancing_pass_begin;
  functions.pass_end = s_test_renderer_instancing_pass_end;
  functions.pipeline_bind = s_test_renderer_instancing_pipeline_bind;
  functions.bindings_bind = s_test_renderer_instancing_bindings_bind;
  functions.vertex_buffer_bind_at =
      s_test_renderer_instancing_vertex_buffer_bind_at;
  functions.index_buffer_bind = s_test_renderer_instancing_index_buffer_bind;
  functions.draw_indexed = s_test_renderer_instancing_draw_indexed;
  if (instancing_supported)
  {
    functions.draw_indexed_instanced =
        s_test_renderer_instancing_draw_indexed_instanced;
  }

  if (!ldk_rhi_initialize(rhi, &rhi_desc, &functions))
  {
    return false;
  }

  memset(renderer, 0, sizeof(*renderer));
  renderer->rhi = rhi;
  renderer->game_width = 640;
  renderer->game_height = 480;
  renderer->ambient_light.sky_color = 0xc4dcffffu;
  renderer->ambient_light.ground_color = 0x786c60ffu;
  renderer->is_initialized = true;

  renderer->shadow_pass.rhi = rhi;
  renderer->shadow_pass.resolution = 512;
  renderer->shadow_pass.distance = 60.0f;
  renderer->shadow_pass.depth_texture = 201;
  renderer->shadow_pass.camera_buffer = 202;
  renderer->shadow_pass.object_buffer = 203;
  renderer->shadow_pass.material_buffer = 204;
  renderer->shadow_pass.bindings = 205;
  renderer->shadow_pass.pipeline = 206;
  renderer->shadow_pass.instanced_pipeline = 207;

  renderer->mesh_pass.rhi = rhi;
  renderer->mesh_pass.is_initialized = true;
  renderer->mesh_pass.camera_buffer = 301;
  renderer->mesh_pass.object_buffer = 302;
  renderer->mesh_pass.material_buffer = 303;
  renderer->mesh_pass.lighting_buffer = 304;
  renderer->mesh_pass.bindings = 305;
  renderer->mesh_pass.vertex_color_unlit_pipeline = 306;
  renderer->mesh_pass.vertex_color_unlit_instanced_pipeline = 307;

  renderer->meshes =
      (LDKRendererMeshResource *)calloc(1, sizeof(*renderer->meshes));
  renderer->materials =
      (LDKRendererMaterialResource *)calloc(1, sizeof(*renderer->materials));
  if (!renderer->meshes || !renderer->materials)
  {
    return false;
  }

  renderer->mesh_count = renderer->mesh_capacity = 1;
  renderer->meshes[0].vertex_buffer = 401;
  renderer->meshes[0].index_buffer = 402;
  renderer->meshes[0].vertex_count = 3;
  renderer->meshes[0].index_count = 3;
  renderer->meshes[0].alive = true;

  renderer->material_count = renderer->material_capacity = 1;
  renderer->materials[0].desc.type = LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT;
  renderer->materials[0].desc.color = 0xffffffffu;
  renderer->materials[0].selection =
      LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR_UNLIT;
  renderer->materials[0].render_key = 1;
  renderer->materials[0].alive = true;

  Mat4 view = mat4_look_at_rh(vec3_make(0.0f, 0.0f, 5.0f),
      vec3_make(0.0f, 0.0f, 0.0f), vec3_make(0.0f, 1.0f, 0.0f));
  Mat4 projection = mat4_perspective_rh_no(
      STDXM_PI / 3.0f, 640.0f / 480.0f, 0.1f, 100.0f);
  if (!ldk_renderer_submit_view(renderer, 1, view, projection) ||
      !ldk_renderer_game_view_set(renderer, 1))
  {
    return false;
  }

  renderer->views[0].target.color_texture = 501;
  renderer->views[0].target.depth_texture = 502;
  renderer->views[0].target.width = 640;
  renderer->views[0].target.height = 480;
  renderer->views[0].target.color_format = LDK_RHI_FORMAT_RGBA8_UNORM;
  renderer->views[0].target.depth_format = LDK_RHI_FORMAT_D32_FLOAT;

  LDKResourceMesh mesh = {1};
  LDKResourceMaterial material = {1};
  Mat4 world = mat4_identity();
  if (explicit_instances)
  {
    Mat4 instances[] = {world, mat4_translate(vec3_make(2, 0, 0))};
    if (!ldk_renderer_submit_mesh_instances(renderer, LDK_RENDERER_VIEW_ALL,
            mesh, material, 0, 3, world, instances, 2,
            LDK_RENDERER_MESH_SUBMIT_FLAG_CAST_SHADOWS))
    {
      return false;
    }
  }
  else if (!ldk_renderer_submit_mesh(renderer, mesh, material, world) ||
      !ldk_renderer_submit_mesh(renderer, mesh, material, world))
  {
    return false;
  }

  LDKRendererLightSubmit light = {0};
  light.type = LDK_RENDERER_LIGHT_DIRECTIONAL;
  light.view_id = LDK_RENDERER_VIEW_ALL;
  light.direction = vec3_make(-1.0f, -1.0f, -1.0f);
  light.color = 0xffffffffu;
  light.intensity = 1.0f;
  light.casts_shadows = true;
  return ldk_renderer_submit_light(renderer, &light);
}

static void s_test_renderer_instancing_cleanup(
    LDKRenderer *renderer, LDKRHIContext *rhi)
{
  ldk_renderer_terminate(renderer);
  ldk_rhi_terminate(rhi);
}

static int test_renderer_presentation_extent(void)
{
  const struct {u32 w, h, expected_w, expected_h;} cases[] = {
      {1920, 1080, 960, 540},
      {2560, 1440, 960, 540},
      {3440, 1440, 1290, 540},
      {5120, 1440, 1920, 540},
      {1280, 1024, 960, 768},
      {540, 960, 960, 1707},
      {0, 0, 960, 540},
      {3840, 2160, 960, 540},
  };
  u32 w, h;
  for (u32 i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
  {
    ASSERT_TRUE(ldk_presentation_extent_calculate(LDK_PRESENTATION_MODE_EXPAND,
        960, 540, cases[i].w, cases[i].h, &w, &h));
    ASSERT_EQ(w, cases[i].expected_w);
    ASSERT_EQ(h, cases[i].expected_h);
    ASSERT_TRUE(ldk_presentation_extent_calculate(LDK_PRESENTATION_MODE_PILLARBOX,
        960, 540, cases[i].w, cases[i].h, &w, &h));
    ASSERT_EQ(w, 960u);
    ASSERT_EQ(h, 540u);
  }
  ASSERT_FALSE(ldk_presentation_extent_calculate(LDK_PRESENTATION_MODE_EXPAND,
      0, 540, 3440, 1440, &w, &h));
  ASSERT_FALSE(ldk_presentation_extent_calculate(LDK_PRESENTATION_MODE_EXPAND,
      960, 540, UINT32_MAX, 1, &w, &h));
  ASSERT_FALSE(ldk_presentation_extent_calculate((LDKPresentationMode)42,
      960, 540, 3440, 1440, &w, &h));
  return 0;
}

static int test_renderer_presentation_filter(void)
{
  ASSERT_EQ(LDK_PRESENTATION_FILTER_LINEAR, 0);
  ASSERT_FALSE(ldk_renderer_presentation_filter_set(
      NULL, LDK_PRESENTATION_FILTER_NEAREST));

  for (u32 direct = 0u; direct < 2u; ++direct)
  {
    TestRendererInstancingBackend backend = {0};
    LDKRHIContext rhi = {0};
    LDKRenderer renderer = {0};
    LDKRendererFrameDesc frame = {0};
    backend.next_resource = 1000;
    ASSERT_TRUE(s_test_renderer_instancing_setup(
        &renderer, &rhi, &backend, true, true));

    rhi.functions.bindings_create = s_test_water_bindings_create;
    LDKRendererUIPass *ui = &renderer.ui_pass;
    ui->rhi = &rhi;
    ui->is_initialized = true;
    ui->params_buffer = 701u;
    ui->vertex_buffer = 702u;
    ui->index_buffer = 703u;
    ui->pipeline = 704u;
    ui->bindings_layout = 705u;
    ui->sampler = 706u;
    ui->presentation_nearest_sampler = 707u;
    ui->white_texture = 708u;
    ui->vertex_capacity = 4;
    ui->index_capacity = 12;

    renderer.present_game = direct != 0u;
    frame.framebuffer_width = 1280;
    frame.framebuffer_height = 960;
    frame.clear_color = 0x000000ffu;
    frame.clear_color_enabled = true;

    LDKUIVertex vertices[4] = {0};
    u32 indices[12] = {0, 1, 2, 0, 2, 3, 0, 1, 2, 0, 2, 3};
    // Ordinary window UI first, game texture second in the docked Game panel.
    LDKUIDrawCmd commands[2] = {0};
    commands[0].clip_rect = (LDKUIRect){0.0f, 0.0f, 1280.0f, 960.0f};
    commands[0].index_count = 6;
    commands[1] = commands[0];
    commands[1].index_offset = 6;
    commands[1].texture = ldk_renderer_game_texture_get(&renderer);
    ASSERT_EQ(commands[1].texture, 501u);

    LDKUIRenderData data = {0};
    data.vertices = vertices;
    data.vertex_count = 4;
    data.indices = indices;
    data.index_count = 12;
    data.commands = commands;
    data.command_count = direct ? 1u : 2u;
    data.viewport_size = (LDKUISize){1280.0f, 960.0f};

    const LDKPresentationFilter filters[] = {
        LDK_PRESENTATION_FILTER_LINEAR, LDK_PRESENTATION_FILTER_NEAREST,
        LDK_PRESENTATION_FILTER_LINEAR};
    LDKRHIBindings game_bindings[2] = {0};
    LDKRHIBindings white_bindings = LDK_RHI_INVALID_RESOURCE;

    for (u32 i = 0; i < 3u; ++i)
    {
      ASSERT_TRUE(ldk_renderer_presentation_filter_set(&renderer, filters[i]));
      ASSERT_FALSE(ldk_renderer_presentation_filter_set(
          &renderer, (LDKPresentationFilter)42));
      ASSERT_EQ(renderer.presentation_filter, filters[i]);

      Mat4 view = mat4_look_at_rh(vec3_make(0.0f, 0.0f, 5.0f),
          vec3_make(0.0f, 0.0f, 0.0f), vec3_make(0.0f, 1.0f, 0.0f));
      Mat4 projection = mat4_perspective_rh_no(
          STDXM_PI / 3.0f, 640.0f / 480.0f, 0.1f, 100.0f);
      ASSERT_TRUE(ldk_renderer_submit_view(&renderer, 1, view, projection));
      ASSERT_TRUE(ldk_renderer_game_view_set(&renderer, 1));
      ldk_renderer_submit_ui(&renderer, &data);
      ldk_renderer_render_frame(&renderer, &frame);

      ASSERT_EQ(renderer.game_width, 640u);
      ASSERT_EQ(renderer.game_height, 480u);
      ASSERT_EQ(ui->bindings_cache_count, i == 0 ? 2u : 3u);

      LDKRHISampler expected = filters[i] == LDK_PRESENTATION_FILTER_NEAREST
          ? ui->presentation_nearest_sampler : ui->sampler;
      LDKRHIBindings selected = LDK_RHI_INVALID_RESOURCE;
      for (u32 b = 0; b < ui->bindings_cache_count; ++b)
      {
        const LDKRendererBindingsCacheEntry *entry = &ui->bindings_cache[b];
        if (entry->texture == 501u && entry->sampler == expected)
          selected = entry->bindings;
        if (entry->texture == ui->white_texture)
        {
          ASSERT_EQ(entry->sampler, ui->sampler);
          if (i == 0)
            white_bindings = entry->bindings;
          ASSERT_EQ(entry->bindings, white_bindings);
        }
      }
      ASSERT_NEQ(selected, LDK_RHI_INVALID_RESOURCE);
      ASSERT_NEQ(white_bindings, LDK_RHI_INVALID_RESOURCE);
      if (i < 2u)
        game_bindings[i] = selected;
      else
        ASSERT_EQ(selected, game_bindings[0]);
      // The window UI follows the present pass in direct mode.
      ASSERT_EQ(backend.last_bound_bindings,
          direct ? white_bindings : selected);
      if (direct)
        ASSERT_EQ(backend.previous_bound_bindings, selected);
    }
    ASSERT_NEQ(game_bindings[0], game_bindings[1]);
    s_test_renderer_instancing_cleanup(&renderer, &rhi);
  }

  return 0;
}

static int test_renderer_instancing_batches_color_and_shadow(void)
{
  TestRendererInstancingBackend backend = {0};
  LDKRHIContext rhi = {0};
  LDKRenderer renderer = {0};
  LDKRendererFrameDesc frame = {0};

  backend.next_resource = 1000;
  ASSERT_TRUE(s_test_renderer_instancing_setup(
      &renderer, &rhi, &backend, true, true));

  frame.framebuffer_width = 640;
  frame.framebuffer_height = 480;
  frame.clear_color = 0x000000ffu;
  frame.clear_color_enabled = true;
  ldk_renderer_render_frame(&renderer, &frame);

  LDKRendererFrameStats stats = ldk_renderer_last_frame_stats_get(&renderer);
  ASSERT_EQ(backend.draw_indexed_instanced_count, 2u);
  ASSERT_EQ(backend.draw_indexed_count, 0u);
  ASSERT_EQ(stats.game.shadow_draw_call_count, 1u);
  ASSERT_EQ(stats.game.opaque_mesh_draw_call_count, 1u);
  ASSERT_EQ(stats.game.instanced_batch_count, 1u);
  ASSERT_EQ(stats.game.instanced_instance_count, 2u);

  s_test_renderer_instancing_cleanup(&renderer, &rhi);
  return 0;
}

static int test_renderer_camera_layers(void)
{
  for (u32 mask = 0u; mask < 4u; ++mask)
  {
    TestRendererInstancingBackend backend = {0};
    LDKRHIContext rhi = {0};
    LDKRenderer renderer = {0};
    LDKRendererFrameDesc frame = {0};
    backend.next_resource = 1000;
    ASSERT_TRUE(s_test_renderer_instancing_setup(
        &renderer, &rhi, &backend, true, true));
    ASSERT_EQ(renderer.views[0].layer_mask, UINT16_MAX);
    ASSERT_EQ(renderer.submitted_mesh_count, 1u);
    ASSERT_EQ(renderer.submitted_meshes[0].layer_mask, 0u);
    renderer.submitted_meshes[0].layer_mask = 2u;
    ASSERT_TRUE(ldk_renderer_view_layer_mask_set(&renderer, 1, (u16)mask));
    ASSERT_FALSE(ldk_renderer_view_layer_mask_set(&renderer, 999, 1u));
    frame.framebuffer_width = 640;
    frame.framebuffer_height = 480;
    frame.clear_color = 0x000000ffu;
    frame.clear_color_enabled = true;
    ldk_renderer_render_frame(&renderer, &frame);
    LDKRendererFrameStats stats = ldk_renderer_last_frame_stats_get(&renderer);
    u32 expected = (mask & 2u) ? 1u : 0u;
    ASSERT_EQ(stats.game.opaque_mesh_draw_call_count, expected);
    ASSERT_EQ(stats.game.shadow_draw_call_count, expected);
    s_test_renderer_instancing_cleanup(&renderer, &rhi);
  }
  return 0;
}

static int test_renderer_textured_alpha_shadows(void)
{
  /* Include singleton and auto-instanced paths for both CUTOUT and BLEND.
   * Textured BLEND keeps its normal color-pass blending, but casts a
   * binary alpha-tested shadow if CAST_SHADOWS is set. */
  for (u32 mode = 0u; mode < 2u; ++mode)
  {
    for (u32 instanced = 0u; instanced < 2u; ++instanced)
    {
      TestRendererInstancingBackend backend = {0};
      LDKRHIContext rhi = {0};
      LDKRenderer renderer = {0};
      backend.next_resource = 1000u;
      ASSERT_TRUE(s_test_renderer_instancing_setup(
          &renderer, &rhi, &backend, instanced != 0u, false));
      rhi.functions.bindings_create = s_test_shadow_cutout_bindings_create;
      renderer.shadow_pass.bindings_layout = 210u;
      renderer.shadow_pass.cutout_pipeline = 211u;
      renderer.shadow_pass.cutout_instanced_pipeline = 212u;
      if (!instanced)
      {
        renderer.submitted_mesh_count = 1u;
      }

      LDKRendererMaterialResource *material = &renderer.materials[0];
      material->desc.type = LDK_MATERIAL_TYPE_TEXTURED_UNLIT;
      material->desc.texture.id = 1u;
      material->desc.color = 0xffffff80u;
      material->desc.alpha_cutoff = mode == 0u ? 0.35f : 0.5f;
      material->selection = mode == 0u
          ? LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_UNLIT_CUTOUT
          : LDK_RENDERER_MATERIAL_SELECTION_TEXTURED_UNLIT_BLEND;
      material->render_key = (LDKRendererRenderKey)material->selection;
      renderer.textures = calloc(1u, sizeof(*renderer.textures));
      ASSERT_TRUE(renderer.textures != NULL);
      renderer.texture_count = renderer.texture_capacity = 1u;
      renderer.textures[0].texture = 213u;
      renderer.textures[0].sampler = 214u;
      renderer.textures[0].alive = true;

      LDKRendererFrameDesc frame = {0};
      frame.framebuffer_width = 640;
      frame.framebuffer_height = 480;
      ldk_renderer_render_frame(&renderer, &frame);
      LDKRendererFrameStats stats =
          ldk_renderer_last_frame_stats_get(&renderer);
      ASSERT_EQ(stats.game.shadow_draw_call_count, 1u);
      ASSERT_EQ(backend.shadow_cutout_bindings_count, 1u);
      ASSERT_EQ(backend.shadow_cutout_bindings.bindings[1].slot, 1u);
      ASSERT_EQ(backend.shadow_cutout_bindings.bindings[1].buffer_size,
          sizeof(Mat4) + sizeof(Vec4));
      ASSERT_EQ(backend.shadow_cutout_bindings.bindings[3].texture, 213u);
      ASSERT_EQ(backend.shadow_cutout_bindings.bindings[3].sampler, 214u);
      ASSERT_TRUE(backend.shadow_material_update_count > 0u);
      ASSERT_EQ(backend.shadow_alpha, 128.0f / 255.0f);
      ASSERT_EQ(backend.shadow_alpha_cutoff,
          mode == 0u ? 0.35f : 0.5f);
      if (instanced)
      {
        ASSERT_EQ(backend.draw_indexed_instanced_count, 1u);
        ASSERT_EQ(backend.draw_indexed_count, 0u);
      }
      else
      {
        ASSERT_EQ(backend.draw_indexed_count, 1u);
        ASSERT_EQ(backend.draw_indexed_instanced_count, 0u);
      }
      s_test_renderer_instancing_cleanup(&renderer, &rhi);
    }
  }
  return 0;
}

static int test_renderer_vertex_color_blend_shadow_exclusion(void)
{
  TestRendererInstancingBackend backend = {0};
  LDKRHIContext rhi = {0};
  LDKRenderer renderer = {0};
  backend.next_resource = 1000u;
  ASSERT_TRUE(s_test_renderer_instancing_setup(
      &renderer, &rhi, &backend, true, false));
  renderer.materials[0].selection =
      LDK_RENDERER_MATERIAL_SELECTION_VERTEX_COLOR_UNLIT_BLEND;
  renderer.materials[0].render_key =
      (LDKRendererRenderKey)renderer.materials[0].selection;
  LDKRendererFrameDesc frame = {0};
  frame.framebuffer_width = 640;
  frame.framebuffer_height = 480;
  ldk_renderer_render_frame(&renderer, &frame);
  LDKRendererFrameStats stats = ldk_renderer_last_frame_stats_get(&renderer);
  ASSERT_EQ(stats.game.shadow_draw_call_count, 0u);
  s_test_renderer_instancing_cleanup(&renderer, &rhi);
  return 0;
}

static int test_renderer_water_texture_bindings_and_optional_maps(void)
{
  TestRendererInstancingBackend backend = {0};
  backend.next_resource = 1000u;
  LDKRHIContext rhi = {0};
  LDKRenderer renderer = {0};
  ASSERT_TRUE(s_test_renderer_instancing_setup(
      &renderer, &rhi, &backend, false, false));
  rhi.functions.bindings_create = s_test_water_bindings_create;
  renderer.water_pass.rhi = &rhi;
  renderer.water_pass.is_initialized = true;
  renderer.water_pass.params_buffer = 603u;
  renderer.water_pass.bindings_layout = 604u;
  renderer.water_pass.depth_sampler = 605u;
  renderer.water_pass.texture_sampler = 606u;
  renderer.water_pass.fallback_texture = 607u;
  renderer.water_pass.ldr_pipeline = 608u;
  renderer.water_pass.hdr_pipeline = 609u;
  renderer.texture_count = renderer.texture_capacity =
      LDK_RENDERER_WATER_TEXTURE_SILHOUETTE;
  renderer.textures = calloc(
      renderer.texture_capacity, sizeof(*renderer.textures));
  ASSERT_TRUE(renderer.textures != NULL);
  LDKRendererWaterDesc desc;
  ldk_renderer_water_desc_defaults(&desc);
  LDKResourceMesh mesh = {1u};
  desc.textures[LDK_RENDERER_WATER_TEXTURE_NOISE].id = 99u;
  ASSERT_FALSE(
      ldk_renderer_submit_water(&renderer, LDK_RENDERER_VIEW_ALL, mesh, &desc));
  ASSERT_EQ(renderer.submitted_water_count, 0u);
  for (u32 i = 0u; i < LDK_RENDERER_WATER_TEXTURE_SILHOUETTE; ++i)
  {
    renderer.textures[i].alive = true;
    renderer.textures[i].texture = 801u + i;
    desc.textures[i].id = 1u + i;
  }
  ASSERT_TRUE(
      ldk_renderer_submit_water(&renderer, LDK_RENDERER_VIEW_ALL, mesh, &desc));
  ASSERT_TRUE(
      ldk_renderer_submit_water(&renderer, LDK_RENDERER_VIEW_ALL, mesh, &desc));
  desc.textures[LDK_RENDERER_WATER_TEXTURE_FOAM] = ldk_renderer_texture_null();
  ASSERT_TRUE(
      ldk_renderer_submit_water(&renderer, LDK_RENDERER_VIEW_ALL, mesh, &desc));
  memset(desc.textures, 0, sizeof(desc.textures));
  ASSERT_TRUE(
      ldk_renderer_submit_water(&renderer, LDK_RENDERER_VIEW_ALL, mesh, &desc));

  LDKRendererFrameDesc frame = {0};
  frame.framebuffer_width = 640;
  frame.framebuffer_height = 480;
  ldk_renderer_render_frame(&renderer, &frame);
  /* Equal texture sets share bindings across chunks. Each changed set must
   * bind every slot again, including neutral maps for cleared textures. */
  ASSERT_EQ(backend.water_bindings_count, 3u);
  ASSERT_EQ(backend.water_params_count, 4u);
  const u32 slots[LDK_RENDERER_WATER_TEXTURE_COUNT] = {
      6u, 9u, 10u, 11u, 12u};
  for (u32 b = 0u; b < 3u; ++b)
  {
    const LDKRHIBindingsDesc *bindings = &backend.water_bindings[b];
    ASSERT_EQ(bindings->binding_count,
        2u + LDK_RENDERER_WATER_TEXTURE_COUNT);
    ASSERT_EQ(bindings->bindings[1].texture, 502u);
    ASSERT_EQ(bindings->bindings[1].sampler, 605u);
    for (u32 t = 0u; t < LDK_RENDERER_WATER_TEXTURE_COUNT; ++t)
    {
      ASSERT_EQ(bindings->bindings[2u + t].slot, slots[t]);
      ASSERT_EQ(bindings->bindings[2u + t].sampler, 606u);
      bool present = t < LDK_RENDERER_WATER_TEXTURE_SILHOUETTE &&
          (b == 0u || (b == 1u && t != LDK_RENDERER_WATER_TEXTURE_FOAM));
      ASSERT_EQ(bindings->bindings[2u + t].texture, present ? 801u + t : 607u);
    }
  }
  for (u32 draw = 0u; draw < 4u; ++draw)
  {
    for (u32 t = 0u; t < LDK_RENDERER_WATER_TEXTURE_SILHOUETTE; ++t)
    {
      bool present = draw < 2u ||
          (draw == 2u && t != LDK_RENDERER_WATER_TEXTURE_FOAM);
      ASSERT_EQ(backend.water_texture_flags[draw][t], present ? 1.0f : 0.0f);
    }
  }
  for (u32 t = 0u; t < LDK_RENDERER_WATER_TEXTURE_SILHOUETTE; ++t)
  {
    LDKResourceTexture texture = {1u + t};
    ASSERT_TRUE(ldk_renderer_texture_is_valid(&renderer, texture));
  }
  s_test_renderer_instancing_cleanup(&renderer, &rhi);
  return 0;
}

static int test_renderer_ordinary_batches_use_instancing(void)
{
  TestRendererInstancingBackend backend = {0};
  LDKRHIContext rhi = {0};
  LDKRenderer renderer = {0};
  ASSERT_TRUE(s_test_renderer_instancing_setup(
      &renderer, &rhi, &backend, true, false));
  renderer.submitted_meshes[0].uv_rect = vec4_make(0.0f, 0.0f, 0.5f, 1.0f);
  renderer.submitted_meshes[1].uv_rect = vec4_make(0.5f, 0.0f, 1.0f, 1.0f);
  LDKRendererFrameDesc frame = {0};
  frame.framebuffer_width = 640;
  frame.framebuffer_height = 480;
  ldk_renderer_render_frame(&renderer, &frame);
  LDKRendererFrameStats stats = ldk_renderer_last_frame_stats_get(&renderer);
  /* Both the shadow pass and the opaque color pass instance this run. */
  ASSERT_EQ(backend.draw_indexed_instanced_count, 2u);
  ASSERT_EQ(backend.draw_indexed_count, 0u);
  ASSERT_EQ(backend.instance_count, 4u);
  ASSERT_TRUE(backend.captured_uv_rects_valid);
  ASSERT_EQ(backend.captured_uv_rects[0].z, 0.5f);
  ASSERT_EQ(backend.captured_uv_rects[1].x, 0.5f);
  ASSERT_EQ(stats.game.shadow_draw_call_count, 1u);
  ASSERT_EQ(stats.game.opaque_mesh_draw_call_count, 1u);
  ASSERT_EQ(stats.game.batch_count, 1u);
  ASSERT_EQ(stats.game.max_batch_size, 2u);
  s_test_renderer_instancing_cleanup(&renderer, &rhi);
  return 0;
}

static int test_renderer_instances_copy_transform_and_validate(void)
{
  TestRendererInstancingBackend backend = {0};
  LDKRHIContext rhi = {0};
  LDKRenderer renderer = {0};
  ASSERT_TRUE(s_test_renderer_instancing_setup(
      &renderer, &rhi, &backend, true, false));
  LDKResourceMesh mesh = {1};
  LDKResourceMaterial material = {1};
  Mat4 parent = mat4_translate(vec3_make(10, 0, 0));
  Mat4 local = mat4_translate(vec3_make(3, 0, 0));
  ASSERT_TRUE(ldk_renderer_submit_mesh_instances(&renderer,
      LDK_RENDERER_VIEW_ALL, mesh, material, 0, 3, parent, &local, 1, 0));
  local.m[12] = 99;
  ASSERT_EQ(renderer.submitted_mesh_count, 3u);
  ASSERT_EQ(renderer.submitted_instance_worlds[0].m[12], 13.0f);
  ASSERT_EQ(renderer.submitted_instance_colors[0].r, 1.0f);
  ASSERT_EQ(renderer.submitted_instance_colors[0].g, 1.0f);
  ASSERT_EQ(renderer.submitted_instance_colors[0].b, 1.0f);
  ASSERT_EQ(renderer.submitted_instance_colors[0].a, 1.0f);
  ASSERT_FALSE(ldk_renderer_submit_mesh_instances(&renderer,
      LDK_RENDERER_VIEW_ALL, mesh, material, 0, 3, parent, NULL, 1, 0));
  ASSERT_FALSE(ldk_renderer_submit_mesh_instances(&renderer,
      LDK_RENDERER_VIEW_ALL, mesh, material, 2, 3, parent, &local, 1, 0));
  ASSERT_TRUE(ldk_renderer_submit_mesh_instances(&renderer,
      LDK_RENDERER_VIEW_ALL, mesh, material, 0, 3, parent, NULL, 0, 0));
  ASSERT_EQ(renderer.submitted_mesh_count, 3u);
  LDKRendererFrameDesc frame = {0};
  frame.framebuffer_width = 640;
  frame.framebuffer_height = 480;
  ldk_renderer_render_frame(&renderer, &frame);
  /* Ordinary submissions are batched in both passes; the explicit instance
   * submission forms a separate batch in the color pass. */
  LDKRendererFrameStats stats = ldk_renderer_last_frame_stats_get(&renderer);
  ASSERT_EQ(backend.draw_indexed_count, 0u);
  ASSERT_EQ(backend.draw_indexed_instanced_count, 3u);
  ASSERT_EQ(backend.instance_count, 5u);
  ASSERT_EQ(stats.game.shadow_draw_call_count, 1u);
  ASSERT_EQ(stats.game.opaque_mesh_draw_call_count, 2u);
  ASSERT_EQ(stats.game.batch_count, 2u);
  ASSERT_EQ(renderer.submitted_instance_count, 0u);
  ASSERT_EQ(renderer.submitted_mesh_count, 0u);
  s_test_renderer_instancing_cleanup(&renderer, &rhi);
  return 0;
}

static int test_renderer_instances_copy_colors(void)
{
  TestRendererInstancingBackend backend = {0};
  LDKRHIContext rhi = {0};
  LDKRenderer renderer = {0};
  ASSERT_TRUE(s_test_renderer_instancing_setup(
      &renderer, &rhi, &backend, true, false));
  LDKResourceMesh mesh = {1};
  LDKResourceMaterial material = {1};
  Mat4 local = mat4_identity();
  u32 color = 0x80402010u;
  ASSERT_TRUE(ldk_renderer_submit_mesh_instances_colored(&renderer,
      LDK_RENDERER_VIEW_ALL, mesh, material, 0, 3, mat4_identity(), &local,
      &color, 1, 0));
  color = 0xffffffffu;
  ASSERT_TRUE(fabsf(renderer.submitted_instance_colors[0].r -
      0.2158605f) < 1e-5f);
  ASSERT_TRUE(fabsf(renderer.submitted_instance_colors[0].g -
      0.05126946f) < 1e-5f);
  ASSERT_TRUE(fabsf(renderer.submitted_instance_colors[0].b -
      0.01444384f) < 1e-5f);
  ASSERT_EQ(renderer.submitted_instance_colors[0].a, 16.0f / 255.0f);
  s_test_renderer_instancing_cleanup(&renderer, &rhi);
  return 0;
}

static int test_renderer_instances_fallback_resources(void)
{
  for (u32 failure = 0; failure < 3; ++failure)
  {
    TestRendererInstancingBackend backend = {0};
    LDKRHIContext rhi = {0};
    LDKRenderer renderer = {0};
    ASSERT_TRUE(s_test_renderer_instancing_setup(
        &renderer, &rhi, &backend, true, true));
    if (failure == 0)
    {
      backend.fail_instance_upload = true;
    }
    else if (failure == 1)
    {
      renderer.mesh_pass.vertex_color_unlit_instanced_pipeline = 0;
      renderer.shadow_pass.instanced_pipeline = 0;
    }
    else
    {
      backend.fail_instance_allocation = true;
    }
    LDKRendererFrameDesc frame = {0};
    frame.framebuffer_width = 640;
    frame.framebuffer_height = 480;
    ldk_renderer_render_frame(&renderer, &frame);
    ASSERT_EQ(backend.draw_indexed_count, 4u);
    ASSERT_EQ(backend.draw_indexed_instanced_count, 0u);
    s_test_renderer_instancing_cleanup(&renderer, &rhi);
  }
  return 0;
}

static int test_renderer_instancing_falls_back_without_backend_support(void)
{
  TestRendererInstancingBackend backend = {0};
  LDKRHIContext rhi = {0};
  LDKRenderer renderer = {0};
  LDKRendererFrameDesc frame = {0};

  backend.next_resource = 1000;
  ASSERT_TRUE(s_test_renderer_instancing_setup(
      &renderer, &rhi, &backend, false, true));

  frame.framebuffer_width = 640;
  frame.framebuffer_height = 480;
  frame.clear_color = 0x000000ffu;
  frame.clear_color_enabled = true;
  ldk_renderer_render_frame(&renderer, &frame);

  LDKRendererFrameStats stats = ldk_renderer_last_frame_stats_get(&renderer);
  ASSERT_EQ(backend.draw_indexed_instanced_count, 0u);
  ASSERT_EQ(backend.draw_indexed_count, 4u);
  ASSERT_EQ(stats.game.shadow_draw_call_count, 2u);
  ASSERT_EQ(stats.game.opaque_mesh_draw_call_count, 2u);
  ASSERT_EQ(stats.game.instanced_batch_count, 0u);
  ASSERT_EQ(stats.game.instanced_instance_count, 0u);

  s_test_renderer_instancing_cleanup(&renderer, &rhi);
  return 0;
}

static int test_missing_image_checker(void)
{
  LDKAssetManager assets = {0};
  LDKAssetSource source = {0};
  XHPoolConfig config = {0};
  config.page_capacity = 4;
  config.initial_pages = 1;
  ASSERT_TRUE(x_hpool_init(&assets.pool, sizeof(LDKAssetInfo), config,
      NULL, NULL, NULL));
  assets.source = &source;
  LDKAssetImage a = ldk_asset_manager_image_missing(
      &assets, "missing.png");
  LDKAssetImage b = ldk_asset_manager_image_missing(
      &assets, "missing.png");
  ASSERT_FALSE(x_handle_is_null(a.h));
  ASSERT_EQ(a.h.index, b.h.index);
  ASSERT_EQ(a.h.version, b.h.version);
  LDKAssetHandle handle = {a.h};
  const LDKAssetInfo *info = ldk_asset_get_info_const(&assets, handle);
  ASSERT_TRUE(strcmp(info->asset_path.buf, "missing.png") == 0);
  LDKAssetImageData *data = ldk_asset_manager_image_get(&assets, a);
  ASSERT_TRUE(data->is_missing);
  ASSERT_EQ(ldk_image_get_width(data->image), 8u);
  ASSERT_EQ(ldk_image_get_height(data->image), 8u);
  const u8 *pixels = ldk_image_get_pixels(data->image);
  for (u32 y = 0; y < 8; ++y)
    for (u32 x = 0; x < 8; ++x)
    {
      u32 offset = (y * 8 + x) * 4;
      u8 bright = ((x / 2) ^ (y / 2)) & 1 ? 255 : 0;
      ASSERT_EQ(pixels[offset], bright);
      ASSERT_EQ(pixels[offset + 1], 0);
      ASSERT_EQ(pixels[offset + 2], bright);
      ASSERT_EQ(pixels[offset + 3], 255);
    }
  ldk_image_destroy(data->image);
  free(data);
  x_hpool_term(&assets.pool);
  return 0;
}

static int test_instanced_mesh_source_owns_transforms(void)
{
  LDKInstancedMeshSource source = {0};
  Mat4 local[2] = {mat4_identity(), mat4_translate(vec3_make(1, 2, 3))};
  ASSERT_TRUE(ldk_instanced_mesh_source_set_instances(&source, local, 2));
  ASSERT_TRUE(source.instances != local);
  ASSERT_TRUE(source.instance_colors != NULL);
  ASSERT_EQ(source.instance_colors[0], 0xffffffffu);
  ASSERT_EQ(source.instance_colors[1], 0xffffffffu);
  u32 colors[2] = {0x10203040u, 0x50607080u};
  ASSERT_TRUE(ldk_instanced_mesh_source_set_instance_colors(
      &source, colors, 2));
  colors[0] = 0xffffffffu;
  ASSERT_EQ(source.instance_colors[0], 0x10203040u);
  ASSERT_FALSE(ldk_instanced_mesh_source_set_instance_colors(
      &source, colors, 1));
  local[1].m[12] = 8;
  ASSERT_EQ(source.instances[1].m[12], 1.0f);
  ASSERT_TRUE(ldk_instanced_mesh_source_set_instances(
      &source, source.instances + 1, 1));
  ASSERT_EQ(source.instance_count, 1u);
  ASSERT_EQ(source.instances[0].m[14], 3.0f);
  local[0].m[0] = NAN;
  ASSERT_FALSE(ldk_instanced_mesh_source_set_instances(&source, local, 2));
  ASSERT_FALSE(ldk_instanced_mesh_source_set_instances(&source, NULL, 1));
  ASSERT_EQ(source.instance_count, 1u);
  ASSERT_TRUE(ldk_instanced_mesh_source_set_instances(&source, NULL, 0));
  ASSERT_TRUE(source.instances != NULL);
  ASSERT_TRUE(source.instance_colors != NULL);
  ASSERT_TRUE(source.instance_capacity >= 2u);
  ASSERT_EQ(source.instance_count, 0u);
  free(source.instances);
  free(source.instance_colors);
  return 0;
}

static int test_independent_texture_settings(void)
{
  LDKMaterialDesc a, b;
  ASSERT_TRUE(ldk_material_desc_defaults(LDK_MATERIAL_TYPE_TEXTURED, &a));
  a.args.textured.wrap_u = LDK_MATERIAL_TEXTURE_WRAP_REPEAT;
  a.args.textured.uv_scale = (Vec2){4.0f, 2.0f};
  b = a;
  LDKMaterialTextureSettings normal = ldk_material_texture_settings_get(&a, 1);
  ASSERT_EQ(normal.wrap_u, LDK_MATERIAL_TEXTURE_WRAP_REPEAT);
  ASSERT_EQ(normal.uv_scale.x, 4.0f);
  normal.independent = true;
  normal.filter = LDK_MATERIAL_TEXTURE_FILTER_LINEAR;
  normal.uv_scale.x = 8.0f;
  b.texture_settings[1] = normal;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  ASSERT_EQ(ldk_material_texture_settings_get(&b, 0).uv_scale.x, 4.0f);
  ASSERT_EQ(ldk_material_texture_settings_get(&b, 1).uv_scale.x, 8.0f);
  LDKMaterialDesc c = b;
  c.texture_settings[1].anisotropy = 1u;
  ASSERT_TRUE(ldk_material_desc_equal(&b, &c));
  ASSERT_EQ(ldk_material_desc_hash(&b), ldk_material_desc_hash(&c));
  b.texture_settings[1].anisotropy = 8u;
  ASSERT_FALSE(ldk_material_desc_equal(&b, &c));
  ASSERT_NEQ(ldk_material_desc_hash(&b), ldk_material_desc_hash(&c));
  ASSERT_EQ(ldk_material_texture_settings_get(&b, 1).anisotropy, 8u);
  ASSERT_EQ(ldk_material_texture_settings_get(&b, 0).anisotropy, 0u);
  b.texture_settings[1].anisotropy = 17u;
  ASSERT_FALSE(ldk_material_desc_is_valid(&b));
  b.texture_settings[1].anisotropy = 8u;
  b.texture_settings[1].uv_scale.x = NAN;
  ASSERT_FALSE(ldk_material_desc_is_valid(&b));
  b = a;
  b.texture_slot_mask = 1u << 7;
  ASSERT_TRUE(ldk_material_desc_is_valid(&b));
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));
  return 0;
}

static int test_occlusion_reveal(void)
{
  LDKMaterialDesc a, b;
  ASSERT_TRUE(ldk_material_desc_defaults(LDK_MATERIAL_TYPE_VERTEX_COLOR, &a));
  b = a;
  b.occlusion_reveal = true;
  ASSERT_FALSE(ldk_material_desc_equal(&a, &b));
  ASSERT_NEQ(ldk_material_desc_hash(&a), ldk_material_desc_hash(&b));

  LDKRenderer renderer = {0};
  renderer.is_initialized = true;
  LDKRendererView views[2] = {0};
  views[0].id = 1u;
  views[1].id = 2u;
  views[0].submitted = views[1].submitted = true;
  renderer.views = views;
  renderer.view_count = 2u;
  LDKRendererOcclusionReveal reveal = {0};
  reveal.enabled = true;
  reveal.position = vec3_make(1.0f, 2.0f, 3.0f);
  reveal.radius = 2.0f;
  reveal.feather = 0.5f;
  ASSERT_TRUE(ldk_renderer_view_occlusion_reveal_set(&renderer, 1u, &reveal));
  ASSERT_TRUE(views[0].occlusion_reveal.enabled);
  ASSERT_EQ(views[0].occlusion_reveal.radius, 2.0f);
  ASSERT_FALSE(views[1].occlusion_reveal.enabled);
  reveal.radius = NAN;
  ASSERT_FALSE(ldk_renderer_view_occlusion_reveal_set(&renderer, 1u, &reveal));
  ASSERT_EQ(views[0].occlusion_reveal.radius, 2.0f);
  ASSERT_FALSE(ldk_renderer_view_occlusion_reveal_set(&renderer, 99u, &reveal));
  ASSERT_TRUE(ldk_renderer_view_occlusion_reveal_set(&renderer, 1u, NULL));
  ASSERT_FALSE(views[0].occlusion_reveal.enabled);
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_renderer_hemisphere_ambient),
      X_TEST(test_renderer_fog),
      X_TEST(test_renderer_presentation_filter),
      X_TEST(test_renderer_presentation_extent),
      X_TEST(test_independent_texture_settings),
      X_TEST(test_material_types),
      X_TEST(test_material_defaults),
      X_TEST(test_occlusion_reveal),
      X_TEST(test_material_equality),
      X_TEST(test_invalid_material_descriptors),
      X_TEST(test_renderer_material_lifecycle),
      X_TEST(test_renderer_mesh_submission_requires_material),
      X_TEST(test_renderer_textured_material),
      X_TEST(test_renderer_material_selection_and_render_key),
      X_TEST(test_renderer_material_rejects_invalid_input),
      X_TEST(test_mesh_source_authored_material),
      X_TEST(test_shared_image_cache),
      X_TEST(test_material_sampling_reuses_image_texture),
      X_TEST(test_renderer_instancing_batches_color_and_shadow),
      X_TEST(test_renderer_camera_layers),
      X_TEST(test_renderer_textured_alpha_shadows),
      X_TEST(test_renderer_vertex_color_blend_shadow_exclusion),
      X_TEST(test_renderer_water_texture_bindings_and_optional_maps),
      X_TEST(test_renderer_ordinary_batches_use_instancing),
      X_TEST(test_renderer_instances_copy_transform_and_validate),
      X_TEST(test_renderer_instances_copy_colors),
      X_TEST(test_renderer_instances_fallback_resources),
      X_TEST(test_renderer_instancing_falls_back_without_backend_support),
      X_TEST(test_missing_image_checker),
      X_TEST(test_instanced_mesh_source_owns_transforms),
  };

  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
