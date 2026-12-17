#ifndef LDK_RENDERER_PRIVATE_H
#define LDK_RENDERER_PRIVATE_H

#include <module/ldk_renderer.h>
#include <math.h>

/* Entity-free/debug submissions use zero and keep their original visibility. */
static inline bool ldki_renderer_submission_visible(
    const LDKRendererView *view, LDKRendererViewId view_id, u16 layer_mask)
{
  return (view_id == LDK_RENDERER_VIEW_ALL || view_id == view->id) &&
      (layer_mask == 0u || (layer_mask & view->layer_mask) != 0u);
}

typedef struct LDKRendererSkyboxParams
{
  Mat4 view;
  Mat4 projection;
  float fog_color[4];
  float fog_params[4];
} LDKRendererSkyboxParams;

/* Internal resource lookup and lifecycle operations shared by renderer
 * implementation units. */

static inline LDKRHIColor ldki_renderer_color_from_rgba32_unorm(u32 color)
{
  LDKRHIColor result = {0};
  result.r = (float)((color >> 24) & 0xffu) / 255.0f;
  result.g = (float)((color >> 16) & 0xffu) / 255.0f;
  result.b = (float)((color >> 8) & 0xffu) / 255.0f;
  result.a = (float)(color & 0xffu) / 255.0f;
  return result;
}

static inline float ldki_renderer_srgb_to_linear(float value)
{
  return value <= 0.04045f ? value / 12.92f :
      powf((value + 0.055f) / 1.055f, 2.4f);
}

static inline LDKRHIColor ldki_renderer_color_from_rgba32(u32 color)
{
  LDKRHIColor result = ldki_renderer_color_from_rgba32_unorm(color);
  result.r = ldki_renderer_srgb_to_linear(result.r);
  result.g = ldki_renderer_srgb_to_linear(result.g);
  result.b = ldki_renderer_srgb_to_linear(result.b);
  return result;
}

static inline LDKRendererInstanceSetResource *
ldki_renderer_instance_set_get_resource(
    LDKRenderer *renderer, LDKResourceInstanceSet instance_set)
{
  if (renderer == NULL || instance_set.id == LDK_RHI_INVALID_RESOURCE)
  {
    return NULL;
  }

  u32 index = (u32)instance_set.id - 1u;
  if (index >= renderer->instance_set_count ||
      !renderer->instance_sets[index].alive)
  {
    return NULL;
  }
  return &renderer->instance_sets[index];
}

static inline LDKRendererMaterialResource* ldki_renderer_material_get_resource(
    LDKRenderer* renderer, LDKResourceMaterial material)
{
  if (renderer == NULL || material.id == LDK_RHI_INVALID_RESOURCE)
  {
    return NULL;
  }

  u32 index = (u32)(material.id - 1u);
  if (index >= renderer->material_count)
  {
    return NULL;
  }

  LDKRendererMaterialResource* resource = &renderer->materials[index];
  if (!resource->alive)
  {
    return NULL;
  }

  return resource;
}

static inline LDKRendererMeshResource* ldki_renderer_mesh_get_resource(
    LDKRenderer* renderer, LDKResourceMesh mesh)
{
  if (renderer == NULL || mesh.id == LDK_RHI_INVALID_RESOURCE)
  {
    return NULL;
  }

  u32 index = (u32)(mesh.id - 1u);
  if (index >= renderer->mesh_count)
  {
    return NULL;
  }

  LDKRendererMeshResource* resource = &renderer->meshes[index];
  if (!resource->alive)
  {
    return NULL;
  }

  return resource;
}

static inline LDKRendererSkyboxResource *ldki_renderer_skybox_get_resource(
    LDKRenderer *renderer, LDKResourceSkybox skybox)
{
  if (!renderer || skybox.id == LDK_RHI_INVALID_RESOURCE)
  {
    return NULL;
  }

  u32 index = (u32)(skybox.id - 1u);
  if (index >= renderer->skybox_count)
  {
    return NULL;
  }

  LDKRendererSkyboxResource *resource = &renderer->skyboxes[index];
  return resource->alive ? resource : NULL;
}

static inline LDKRendererTextureResource* ldki_renderer_texture_get_resource(
    LDKRenderer* renderer, LDKResourceTexture texture)
{
  if (renderer == NULL || texture.id == LDK_RHI_INVALID_RESOURCE)
  {
    return NULL;
  }

  u32 index = (u32)(texture.id - 1u);
  if (index >= renderer->texture_count)
  {
    return NULL;
  }

  LDKRendererTextureResource* resource = &renderer->textures[index];
  if (!resource->alive)
  {
    return NULL;
  }

  return resource;
}

void ldki_renderer_text_pass_remove_texture_bindings(
    LDKRendererTextPass *pass, LDKRHITexture texture);
void ldki_renderer_shadow_pass_remove_texture_bindings(
    LDKRendererShadowPass *pass, LDKRHITexture texture);
void ldki_renderer_ui_pass_remove_texture_bindings(
    LDKRendererUIPass* renderer, LDKRHITexture texture);
void ldki_renderer_mesh_pass_remove_texture_bindings(
    LDKRendererMeshPass* pass, LDKRHITexture texture);

void ldki_renderer_destroy_mesh_resources(LDKRenderer* renderer);
void ldki_renderer_destroy_instance_set_resources(LDKRenderer *renderer);

void ldki_renderer_destroy_skybox_resources(LDKRenderer *renderer);

LDKRHISampler ldki_renderer_texture_sampler_from_rhi_texture(
    LDKRenderer* renderer, LDKRHITexture texture);
LDKResourceTexture ldki_renderer_image_acquire(LDKRenderer* renderer,
    struct LDKAssetManager* assets, LDKAssetImage image, bool srgb);
void ldki_renderer_destroy_texture_resources(LDKRenderer* renderer);

void ldki_renderer_destroy_material_resources(LDKRenderer* renderer);
void ldki_renderer_destroy_material_samplers(LDKRenderer *renderer);

void ldki_renderer_destroy_font_page_cache(LDKRenderer* renderer);

#endif // LDK_RENDERER_PRIVATE_H
