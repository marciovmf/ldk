#include <ldk_common.h>
#include <module/ldk_renderer.h>

#include <stdlib.h>
#include <string.h>

#include "ldk_renderer_private.h"

// ---------------------------------------------------------------------------
// Font cache
// ---------------------------------------------------------------------------

void ldki_renderer_destroy_font_page_cache(LDKRenderer* renderer)
{
  if (renderer == NULL)
  {
    return;
  }

  if (renderer->rhi != NULL)
  {
    for (u32 i = 0; i < renderer->font_page_count; i++)
    {
      ldki_renderer_ui_pass_remove_texture_bindings(
          &renderer->ui_pass, renderer->font_pages[i].texture);
      ldki_renderer_text_pass_remove_texture_bindings(
          &renderer->text_pass, renderer->font_pages[i].texture);
      ldk_rhi_texture_destroy(renderer->rhi, renderer->font_pages[i].texture);
    }
  }

  LDK_RENDERER_FREE(renderer->font_pages);
  renderer->font_pages = NULL;
  renderer->font_page_count = 0;
  renderer->font_page_capacity = 0;
}

static bool s_renderer_grow_font_page_cache(LDKRenderer* renderer)
{
  u32 new_capacity = renderer->font_page_capacity == 0
      ? 32 : renderer->font_page_capacity * 2;
  size_t new_size =
      (size_t)new_capacity * sizeof(LDKRendererFontPageCacheEntry);
  LDKRendererFontPageCacheEntry* new_pages = renderer->font_pages == NULL
      ? (LDKRendererFontPageCacheEntry*)LDK_RENDERER_ALLOC(new_size)
      : (LDKRendererFontPageCacheEntry*)LDK_RENDERER_REALLOC(
            renderer->font_pages, new_size);

  if (new_pages == NULL)
  {
    return false;
  }

  renderer->font_pages = new_pages;
  renderer->font_page_capacity = new_capacity;
  return true;
}

static LDKRHITexture s_renderer_font_page_texture_create(
    LDKRenderer *renderer, const LDKFontPageInfo *page)
{
  LDKRHITextureDesc texture_desc = {0};

  if (renderer == NULL || page == NULL || page->pixels == NULL ||
      page->width == 0 || page->height == 0)
  {
    return LDK_RHI_INVALID_RESOURCE;
  }

  ldk_rhi_texture_desc_defaults(&texture_desc);
  texture_desc.type = LDK_RHI_TEXTURE_TYPE_2D;
  texture_desc.format = LDK_RHI_FORMAT_R8_UNORM;
  texture_desc.width = page->width;
  texture_desc.height = page->height;
  texture_desc.depth = 1;
  texture_desc.mip_count = 1;
  texture_desc.layer_count = 1;
  texture_desc.usage = LDK_RHI_TEXTURE_USAGE_SAMPLED;
  texture_desc.initial_data = page->pixels;
  texture_desc.initial_data_size = page->width * page->height;
  texture_desc.swizzle_r = LDK_RHI_TEXTURE_SWIZZLE_ONE;
  texture_desc.swizzle_g = LDK_RHI_TEXTURE_SWIZZLE_ONE;
  texture_desc.swizzle_b = LDK_RHI_TEXTURE_SWIZZLE_ONE;
  texture_desc.swizzle_a = LDK_RHI_TEXTURE_SWIZZLE_R;

  return ldk_rhi_texture_create(renderer->rhi, &texture_desc);
}

LDKUITextureHandle ldk_renderer_get_font_page_texture(
    LDKRenderer *renderer, LDKFontInstance *font, u32 page_index)
{
  LDKFontPageInfo page = {0};

  if (renderer == NULL || renderer->rhi == NULL || font == NULL)
  {
    return (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE;
  }

  if (!ldk_ttf_get_page_info(font, page_index, &page) ||
      page.pixels == NULL || page.width == 0 || page.height == 0)
  {
    return (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE;
  }

  for (u32 i = 0; i < renderer->font_page_count; i++)
  {
    LDKRendererFontPageCacheEntry *entry = &renderer->font_pages[i];
    if (entry->font != font || entry->page_index != page_index)
    {
      continue;
    }

    if (entry->width != page.width || entry->height != page.height)
    {
      LDKRHITexture texture =
          s_renderer_font_page_texture_create(renderer, &page);
      if (texture == LDK_RHI_INVALID_RESOURCE)
      {
        return (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE;
      }

      ldki_renderer_ui_pass_remove_texture_bindings(
          &renderer->ui_pass, entry->texture);
      ldki_renderer_text_pass_remove_texture_bindings(
          &renderer->text_pass, entry->texture);
      ldk_rhi_texture_destroy(renderer->rhi, entry->texture);
      entry->texture = texture;
      entry->width = page.width;
      entry->height = page.height;
      ldk_ttf_clear_page_dirty(font, page_index);
    }
    else if (page.dirty)
    {
      if (!ldk_rhi_texture_update(renderer->rhi, entry->texture, 0, 0,
              page.pixels, page.width * page.height))
      {
        return (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE;
      }

      ldk_ttf_clear_page_dirty(font, page_index);
    }

    return (LDKUITextureHandle)entry->texture;
  }

  LDKRHITexture texture = s_renderer_font_page_texture_create(renderer, &page);
  if (texture == LDK_RHI_INVALID_RESOURCE)
  {
    return (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE;
  }

  if (renderer->font_page_count == renderer->font_page_capacity)
  {
    if (!s_renderer_grow_font_page_cache(renderer))
    {
      ldk_rhi_texture_destroy(renderer->rhi, texture);
      return (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE;
    }
  }

  LDKRendererFontPageCacheEntry *entry =
      &renderer->font_pages[renderer->font_page_count];
  entry->font = font;
  entry->page_index = page_index;
  entry->width = page.width;
  entry->height = page.height;
  entry->texture = texture;
  renderer->font_page_count += 1;

  ldk_ttf_clear_page_dirty(font, page_index);
  return (LDKUITextureHandle)texture;
}

void ldk_renderer_font_cache_release(
    LDKRenderer* renderer, LDKFontInstance* font)
{
  u32 i = 0;

  if (renderer == NULL || font == NULL)
  {
    return;
  }

  while (i < renderer->font_page_count)
  {
    LDKRendererFontPageCacheEntry* entry = &renderer->font_pages[i];

    if (entry->font != font)
    {
      ++i;
      continue;
    }

    if (renderer->rhi != NULL)
    {
      ldki_renderer_ui_pass_remove_texture_bindings(
          &renderer->ui_pass, entry->texture);
      ldki_renderer_text_pass_remove_texture_bindings(
          &renderer->text_pass, entry->texture);
      ldk_rhi_texture_destroy(renderer->rhi, entry->texture);
    }

    renderer->font_page_count -= 1;
    if (i != renderer->font_page_count)
    {
      renderer->font_pages[i] =
          renderer->font_pages[renderer->font_page_count];
    }
    memset(&renderer->font_pages[renderer->font_page_count], 0,
        sizeof(renderer->font_pages[renderer->font_page_count]));
  }
}

LDKUITextureHandle ldk_renderer_get_font_page_texture_callback(
    void* user, LDKFontInstance* font, u32 page_index)
{
  return ldk_renderer_get_font_page_texture(
      (LDKRenderer*)user, font, page_index);
}
