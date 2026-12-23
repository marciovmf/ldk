#if defined(LDK_SHAREDLIB)
#define X_IMPL_HPOOL
#define X_IMPL_FILESYSTEM
#define X_IMPL_STRING
#define X_IMPL_STRBUILDER
#define X_IMPL_TML
#endif

#include <ldk_material_io.h>

#define X_IMPL_TEST
#include <stdx/stdx_test.h>

#include <string.h>

static u32 s_diagnostics;
static u32 s_neutral_diagnostics;

static void s_diagnostic(const char *message, void *user)
{
  (void)user;
  if (strstr(message, "magenta checkerboard"))
    ++s_diagnostics;
  if (strstr(message, "neutral fallback"))
    ++s_neutral_diagnostics;
}

static bool s_read(const char *text, LDKMaterialIOContext *context,
    LDKMaterialDesc *desc, LDKMaterialIOResult *result)
{
  TMLParseResult parsed = tml_parse(text);
  if (!parsed.ok)
    return false;
  bool ok = ldk_material_desc_read(context, parsed.document,
      tml_root_node_at(parsed.document, 0), desc, result);
  tml_document_free(parsed.document);
  return ok;
}

static int test_material_io_round_trip(void)
{
  LDKMaterialIOContext context = {0};
  LDKMaterialIOResult result;
  LDKMaterialDesc desc, loaded;
  ASSERT_TRUE(s_read("material:\n  material_type: 4\n", &context,
      &desc, &result));
  ASSERT_EQ(desc.args.vertex_color.color, 0xffffffffu);
  ASSERT_EQ(desc.surface.specular, 0.0f);
  ASSERT_EQ(desc.surface.shininess, 32.0f);
  ASSERT_EQ(desc.surface.emission, 0.0f);
  ASSERT_EQ(desc.surface.emission_fog_resistance, 0.0f);
  ASSERT_TRUE(x_handle_is_null(desc.surface.normal_map.h));
  ASSERT_TRUE(x_handle_is_null(desc.surface.specular_map.h));

  ASSERT_TRUE(s_read("material:\n  material_type: 4\n  material_shininess: 0\n",
      &context, &loaded, &result));
  ASSERT_EQ(loaded.surface.shininess, 32.0f);

  XStrBuilder *out = x_strbuilder_create();
  ASSERT_TRUE(out != NULL);
  desc.args.vertex_color.color = 0xAABBCCFFu;
  desc.surface.specular = 0.25f;
  desc.surface.shininess = 64.0f;
  desc.surface.emission = 0.5f;
  x_strbuilder_append(out, "material:\n");
  ASSERT_TRUE(ldk_material_desc_write(&context, &desc, out, 1, &result));

  ASSERT_TRUE(strcmp(out->data,
      "material:\n"
      "  material_type: 4\n"
      "  material_color: 0xaabbccff\n"
      "  material_specular: 0.25\n"
      "  material_shininess: 64\n"
      "  material_emission: 0.5\n") == 0);
  ASSERT_TRUE(s_read(out->data, &context, &loaded, &result));
  ASSERT_TRUE(ldk_material_desc_equal(&desc, &loaded));
  ASSERT_TRUE(s_read("material:\n  material_type: 4\n"
      "  material_normal_strength: 0.5\n"
      "  material_emission_color: 0x112233ff\n"
      "  material_emission_fog_resistance: 0.75\n"
      "  material_metallic: 0.75\n"
      "  material_ao_strength: 0.5\n", &context, &loaded, &result));
  ASSERT_EQ(loaded.surface.normal_strength, 0.5f);
  ASSERT_EQ(loaded.surface.emission_color, 0x112233ffu);
  ASSERT_EQ(loaded.surface.emission_fog_resistance, 0.75f);
  ASSERT_EQ(loaded.surface.metallic, 0.75f);
  ASSERT_EQ(loaded.surface.ao_strength, 0.5f);
  XStrBuilder *custom = x_strbuilder_create();
  ASSERT_TRUE(custom != NULL);
  x_strbuilder_append(custom, "material:\n");
  ASSERT_TRUE(ldk_material_desc_write(&context, &loaded, custom, 1, &result));
  ASSERT_TRUE(strstr(custom->data, "  material_emission_fog_resistance: 0.75\n") != NULL);
  ASSERT_TRUE(s_read(custom->data, &context, &desc, &result));
  ASSERT_TRUE(ldk_material_desc_equal(&desc, &loaded));
  ASSERT_EQ(ldk_material_desc_hash(&desc), ldk_material_desc_hash(&loaded));
  x_strbuilder_destroy(custom);
  x_strbuilder_destroy(out);
  return 0;
}

static int test_material_io_invalid(void)
{
  const char *invalid[] = {
      "material:\n  material_type: 99\n",
      "material:\n  material_type: -1\n",
      "material:\n  material_type: 4\n  material_color: 4294967296\n",
      "material:\n  material_type: 4\n  material_color: -1\n",
      "material:\n  material_color: 1\n",
      "material:\n  material_type: 4\n  material_specular: -0.1\n",
      "material:\n  material_type: 4\n  material_shininess: -1\n",
      "material:\n  material_type: 4\n  material_emission: -1\n",
      "material:\n  material_type: 4\n  material_emission_fog_resistance: -0.1\n",
      "material:\n  material_type: 4\n  material_emission_fog_resistance: 1.1\n",
      "material:\n  material_type: 4\n  material_metallic: 1.1\n",
      "material:\n  material_type: 4\n  material_ao_strength: -0.1\n",
      "material:\n  material_type: 1\n  material_alpha_mode: 99\n",
      "material:\n  material_type: 1\n  material_texture_filter: 99\n",
      "material:\n  material_type: 1\n  material_texture_mip_filter: 99\n",
      "material:\n  material_type: 1\n  material_texture_anisotropy: 17\n",
      "material:\n  material_type: 1\n  material_texture_wrap_u: 99\n",
      "material:\n  material_type: 1\n  material_texture_wrap_v: 99\n",
      "material:\n  material_type: 1\n  material_alpha_mode: 1\n"
      "  material_alpha_cutoff: -0.1\n",
      "material:\n  material_type: 1\n  material_alpha_mode: 1\n"
      "  material_alpha_cutoff: 1.1\n",
  };
  LDKMaterialIOContext context = {0};
  LDKMaterialIOResult result;
  LDKMaterialDesc desc, original;
  ldk_material_desc_defaults(LDK_MATERIAL_TYPE_VERTEX_COLOR, &original);
  for (u32 i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i)
  {
    desc = original;
    ASSERT_FALSE(s_read(invalid[i], &context, &desc, &result));
    ASSERT_TRUE(result.error[0] != 0);
    ASSERT_TRUE(ldk_material_desc_equal(&desc, &original));
  }
  return 0;
}

static int test_material_io_missing_texture(void)
{
  LDKAssetSource source = {0};
  LDKAssetManager assets = {0};
  /* This path deliberately does not exist; no checkerboard file is needed. */
#ifdef _WIN32
  ASSERT_TRUE(ldk_asset_source_initialize(
      &source, "C:/ldk-material-io-test/runtree"));
#else
  ASSERT_TRUE(ldk_asset_source_initialize(
      &source, "/ldk-material-io-test/runtree"));
#endif
  ASSERT_TRUE(ldk_asset_manager_initialize(&assets, &source, 16, 1));
  LDKMaterialIOContext context = {0};
  context.assets = &assets;
  context.diagnostic = s_diagnostic;
  LDKMaterialIOResult result;
  LDKMaterialDesc first, second;
  s_diagnostics = 0;
  s_neutral_diagnostics = 0;
  const char *text = "material:\n  material_type: 2\n"
                     "  material_color: 0xa1b2c3ff\n"
                     "  material_texture: \"missing.png\"\n"
                     "  material_texture_3: \"missing_extra.png\"\n"
                     "  material_texture_filter: 1\n"
                     "  material_texture_mip_filter: 2\n"
                     "  material_texture_anisotropy: 8\n"
                     "  material_texture_wrap_u: 0\n"
                     "  material_texture_wrap_v: 2\n"
                     "  material_uv_scale_u: 4\n"
                     "  material_uv_scale_v: 2\n"
                     "  material_uv_offset_u: 0.25\n"
                     "  material_uv_offset_v: -0.5\n"
                     "  material_alpha_mode: 1\n"
                     "  material_alpha_cutoff: 0.35\n"
                     "  material_occlusion_reveal: 1\n"
                     "  material_normal_map: \"missing_normal.png\"\n"
                     "  material_specular_map: \"missing_specular.png\"\n";
  ASSERT_TRUE(s_read(text, &context, &first, &result));
  ASSERT_EQ(s_diagnostics, 2u);
  ASSERT_EQ(s_neutral_diagnostics, 2u);
  ASSERT_EQ(first.surface.specular, 0.0f);
  ASSERT_EQ(first.surface.shininess, 32.0f);
  ASSERT_EQ(first.surface.emission, 0.0f);
  ASSERT_EQ(first.alpha_mode, LDK_MATERIAL_ALPHA_MODE_CUTOUT);
  ASSERT_EQ(first.alpha_cutoff, 0.35f);
  ASSERT_TRUE(first.occlusion_reveal);
  ASSERT_EQ(first.args.textured.filter, LDK_MATERIAL_TEXTURE_FILTER_LINEAR);
  ASSERT_EQ(first.args.textured.mip_filter,
      LDK_MATERIAL_TEXTURE_MIP_FILTER_LINEAR);
  ASSERT_EQ(first.args.textured.anisotropy, 8u);
  ASSERT_EQ(ldk_material_texture_settings_get(&first, 1).anisotropy, 8u);
  ASSERT_EQ(first.args.textured.wrap_u, LDK_MATERIAL_TEXTURE_WRAP_REPEAT);
  ASSERT_EQ(first.args.textured.wrap_v, LDK_MATERIAL_TEXTURE_WRAP_MIRROR);
  ASSERT_EQ(first.args.textured.uv_scale.x, 4.0f);
  ASSERT_EQ(first.args.textured.uv_scale.y, 2.0f);
  ASSERT_EQ(first.args.textured.uv_offset.x, 0.25f);
  ASSERT_EQ(first.args.textured.uv_offset.y, -0.5f);
  const LDKAssetImageData *image = ldk_asset_manager_image_get_const(
      &assets, first.args.textured.texture);
  ASSERT_TRUE(image && image->image && image->is_missing);
  const LDKAssetImageData *extra = ldk_asset_manager_image_get_const(
      &assets, first.additional_textures[0]);
  ASSERT_TRUE(extra && extra->image && extra->is_missing);
  const LDKAssetImageData *normal =
      ldk_asset_manager_image_get_const(&assets, first.surface.normal_map);
  const LDKAssetImageData *specular =
      ldk_asset_manager_image_get_const(&assets, first.surface.specular_map);
  ASSERT_TRUE(normal && normal->is_missing);
  ASSERT_TRUE(specular && specular->is_missing);
  ASSERT_TRUE(s_read(text, &context, &second, &result));
  ASSERT_EQ(s_diagnostics, 4u);
  ASSERT_EQ(s_neutral_diagnostics, 4u);
  ASSERT_TRUE(ldk_material_desc_equal(&first, &second));
  XStrBuilder *out = x_strbuilder_create();
  ASSERT_TRUE(out != NULL);
  x_strbuilder_append(out, "material:\n");
  ASSERT_TRUE(ldk_material_desc_write(&context, &first, out, 1, &result));
  ASSERT_TRUE(strcmp(out->data,
                  "material:\n  material_type: 2\n"
                  "  material_color: 0xa1b2c3ff\n"
                  "  material_occlusion_reveal: 1\n"
                  "  material_texture: \"missing.png\"\n"
                  "  material_texture_3: \"missing_extra.png\"\n"
                  "  material_texture_filter: 1\n"
                  "  material_texture_mip_filter: 2\n"
                  "  material_texture_anisotropy: 8\n"
                  "  material_texture_wrap_u: 0\n"
                  "  material_texture_wrap_v: 2\n"
                  "  material_uv_scale_u: 4\n"
                  "  material_uv_scale_v: 2\n"
                  "  material_uv_offset_u: 0.25\n"
                  "  material_uv_offset_v: -0.5\n"
                  "  material_alpha_mode: 1\n"
                  "  material_alpha_cutoff: 0.349999994\n"
                  "  material_specular: 0\n"
                  "  material_shininess: 32\n"
                  "  material_emission: 0\n"
                  "  material_normal_map: \"missing_normal.png\"\n"
                  "  material_specular_map: \"missing_specular.png\"\n") == 0);
  x_strbuilder_destroy(out);
  ASSERT_TRUE(s_read("material:\n  material_type: 1\n", &context,
      &second, &result));
  ASSERT_EQ(s_diagnostics, 5u);
  ASSERT_EQ(second.args.textured.color, 0xffffffffu);
  ASSERT_EQ(second.args.textured.filter, LDK_MATERIAL_TEXTURE_FILTER_NEAREST);
  ASSERT_EQ(second.args.textured.mip_filter,
      LDK_MATERIAL_TEXTURE_MIP_FILTER_NONE);
  ASSERT_EQ(second.args.textured.anisotropy, 0u);
  ASSERT_EQ(second.args.textured.wrap_u, LDK_MATERIAL_TEXTURE_WRAP_CLAMP);
  ASSERT_EQ(second.args.textured.wrap_v, LDK_MATERIAL_TEXTURE_WRAP_CLAMP);
  ASSERT_EQ(second.args.textured.uv_scale.x, 1.0f);
  ASSERT_EQ(second.args.textured.uv_scale.y, 1.0f);
  ASSERT_EQ(second.args.textured.uv_offset.x, 0.0f);
  ASSERT_EQ(second.args.textured.uv_offset.y, 0.0f);
  ASSERT_EQ(second.alpha_mode, LDK_MATERIAL_ALPHA_MODE_OPAQUE);
  ASSERT_EQ(second.alpha_cutoff, 0.5f);
  ASSERT_FALSE(second.occlusion_reveal);

  ASSERT_TRUE(s_read("material:\n  material_type: 1\n"
                     "  material_texture: \"missing.png\"\n"
                     "  material_alpha_mode: 2\n",
      &context, &second, &result));
  ASSERT_EQ(second.alpha_mode, LDK_MATERIAL_ALPHA_MODE_BLEND);
  out = x_strbuilder_create();
  ASSERT_TRUE(out != NULL);
  x_strbuilder_append(out, "material:\n");
  ASSERT_TRUE(ldk_material_desc_write(&context, &second, out, 1, &result));
  ASSERT_TRUE(strstr(out->data, "  material_alpha_mode: 2\n") != NULL);
  ASSERT_TRUE(strstr(out->data, "material_alpha_cutoff") == NULL);
  x_strbuilder_destroy(out);

  ASSERT_TRUE(s_read("material:\n  material_type: 4\n"
                     "  material_color: 0x4080c080\n"
                     "  material_alpha_mode: 2\n",
      &context, &second, &result));
  ASSERT_EQ(second.args.vertex_color.color, 0x4080c080u);
  ASSERT_EQ(second.alpha_mode, LDK_MATERIAL_ALPHA_MODE_BLEND);
  out = x_strbuilder_create();
  ASSERT_TRUE(out != NULL);
  x_strbuilder_append(out, "material:\n");
  ASSERT_TRUE(ldk_material_desc_write(&context, &second, out, 1, &result));
  ASSERT_TRUE(strstr(out->data, "  material_alpha_mode: 2\n") != NULL);
  x_strbuilder_destroy(out);

  u32 neutral_before = s_neutral_diagnostics;
  ASSERT_TRUE(s_read("material:\n  material_type: 4\n"
                     "  material_texture_3: \"missing_ao.png\"\n"
                     "  material_ao_strength: 0.75\n",
      &context, &first, &result));
  ASSERT_EQ(s_neutral_diagnostics, neutral_before + 1u);
  ASSERT_EQ(first.surface.ao_strength, 0.75f);
  ASSERT_FALSE(x_handle_is_null(ldk_material_texture_slot_get(
      &first, LDK_MATERIAL_TEXTURE_SLOT_AO).h));
  out = x_strbuilder_create();
  ASSERT_TRUE(out != NULL);
  x_strbuilder_append(out, "material:\n");
  ASSERT_TRUE(ldk_material_desc_write(&context, &first, out, 1, &result));
  ASSERT_TRUE(s_read(out->data, &context, &second, &result));
  ASSERT_TRUE(ldk_material_desc_equal(&first, &second));
  x_strbuilder_destroy(out);

  ldk_asset_manager_terminate(&assets);
  ldk_asset_source_terminate(&source);
  return 0;
}

static int test_material_io_texture_slots(void)
{
  LDKAssetSource source = {0};
  LDKAssetManager assets = {0};
#ifdef _WIN32
  ASSERT_TRUE(ldk_asset_source_initialize(&source, "C:/ldk-material-io-test/runtree"));
#else
  ASSERT_TRUE(ldk_asset_source_initialize(&source, "/ldk-material-io-test/runtree"));
#endif
  ASSERT_TRUE(ldk_asset_manager_initialize(&assets, &source, 16, 1));
  LDKMaterialIOContext context = {0};
  context.assets = &assets;
  LDKMaterialIOResult result;
  LDKMaterialDesc desc, loaded;
  ASSERT_TRUE(s_read("material:\n  material_type: 1\n"
      "  material_texture_slots: 138\n"
      "  material_texture_wrap_u: 0\n"
      "  material_uv_scale_u: 4\n"
      "  material_normal_map: \"missing_normal.png\"\n"
      "  material_texture_1_filter: 1\n"
      "  material_texture_1_anisotropy: 4\n"
      "  material_texture_1_uv_scale_x: 8\n"
      "  material_texture_3_wrap_v: 2\n"
      "  material_texture_7_uv_offset_y: -0.5\n", &context, &desc, &result));
  ASSERT_EQ(desc.texture_slot_mask, 138u);
  ASSERT_TRUE(x_handle_is_null(ldk_material_texture_slot_get(&desc, 7).h));
  ASSERT_FALSE(x_handle_is_null(ldk_material_texture_slot_get(&desc, 1).h));
  ASSERT_EQ(ldk_material_texture_settings_get(&desc, 0).uv_scale.x, 4.0f);
  ASSERT_EQ(ldk_material_texture_settings_get(&desc, 1).uv_scale.x, 8.0f);
  ASSERT_EQ(ldk_material_texture_settings_get(&desc, 1).anisotropy, 4u);
  ASSERT_EQ(ldk_material_texture_settings_get(&desc, 1).wrap_u,
      LDK_MATERIAL_TEXTURE_WRAP_REPEAT);
  ASSERT_EQ(ldk_material_texture_settings_get(&desc, 3).wrap_v,
      LDK_MATERIAL_TEXTURE_WRAP_MIRROR);
  ASSERT_EQ(ldk_material_texture_settings_get(&desc, 7).uv_offset.y, -0.5f);
  XStrBuilder *out = x_strbuilder_create();
  ASSERT_TRUE(out != NULL);
  x_strbuilder_append(out, "material:\n");
  ASSERT_TRUE(ldk_material_desc_write(&context, &desc, out, 1, &result));
  ASSERT_TRUE(s_read(out->data, &context, &loaded, &result));
  ASSERT_TRUE(ldk_material_desc_equal(&desc, &loaded));
  ASSERT_EQ(ldk_material_desc_hash(&desc), ldk_material_desc_hash(&loaded));
  x_strbuilder_destroy(out);
  ASSERT_FALSE(s_read("material:\n  material_type: 1\n"
      "  material_texture_slots: 256\n", &context, &loaded, &result));
  ASSERT_FALSE(s_read("material:\n  material_type: 1\n"
      "  material_texture_1_filter: 99\n", &context, &loaded, &result));
  ldk_asset_manager_terminate(&assets);
  ldk_asset_source_terminate(&source);
  return 0;
}

int main(void)
{
  STDXTestCase tests[] = {
      X_TEST(test_material_io_texture_slots),
      X_TEST(test_material_io_round_trip),
      X_TEST(test_material_io_invalid),
      X_TEST(test_material_io_missing_texture),
  };
  return x_tests_run(tests, sizeof(tests) / sizeof(tests[0]), NULL);
}
