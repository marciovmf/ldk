#include "ldk_editor_file_explorer_private.h"
#include <ldk_image.h>
#include <module/ldk_jobs.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum
{
  PROJECT_EXPLORER_THUMBNAIL_SIZE = 128,
  PROJECT_EXPLORER_THUMBNAIL_CAPACITY = 128,
  PROJECT_EXPLORER_THUMBNAIL_MAX_JOBS = 4,
};

typedef enum ProjectExplorerThumbnailStatus
{
  PROJECT_EXPLORER_THUMBNAIL_EMPTY,
  PROJECT_EXPLORER_THUMBNAIL_PENDING,
  PROJECT_EXPLORER_THUMBNAIL_READY,
  PROJECT_EXPLORER_THUMBNAIL_FAILED,
} ProjectExplorerThumbnailStatus;

typedef struct ProjectExplorerThumbnailJob
{
  XFSPath path;
  LDKPackage *package;
  u8 *pixels;
  u32 width;
  u32 height;
} ProjectExplorerThumbnailJob;

typedef struct ProjectExplorerThumbnail
{
  XFSPath path;
  size_t size;
  time_t last_modified;
  LDKPackage *package;
  LDKResourceTexture texture;
  LDKAsyncResult job;
  ProjectExplorerThumbnailJob *job_data;
  u32 width;
  u32 height;
  u64 last_used;
  u64 last_seen_frame;
  ProjectExplorerThumbnailStatus status;
} ProjectExplorerThumbnail;

typedef struct ProjectExplorerThumbnailCache
{
  LDKRenderer *renderer;
  ProjectExplorerThumbnail entries[PROJECT_EXPLORER_THUMBNAIL_CAPACITY];
  u64 frame;
  u64 access_counter;
} ProjectExplorerThumbnailCache;

static ProjectExplorerThumbnailCache s_project_explorer_thumbnail_cache;

// Thumbnail textures are editor-owned renderer resources. The renderer also
// releases any remaining entries when it terminates.
static void s_project_explorer_thumbnail_release(
    ProjectExplorerThumbnailCache *cache, ProjectExplorerThumbnail *thumbnail)
{
  if (ldk_async_result_is_valid(thumbnail->job))
  {
    ldk_async_result_release(&thumbnail->job);
  }

  if (thumbnail->job_data)
  {
    free(thumbnail->job_data->pixels);
    free(thumbnail->job_data);
  }

  if (cache->renderer && thumbnail->status == PROJECT_EXPLORER_THUMBNAIL_READY)
  {
    ldk_renderer_texture_destroy(cache->renderer, thumbnail->texture);
  }

  memset(thumbnail, 0, sizeof(*thumbnail));
}

void ldki_editor_file_explorer_thumbnail_cache_clear(void)
{
  ProjectExplorerThumbnailCache *cache = &s_project_explorer_thumbnail_cache;
  for (u32 i = 0; i < PROJECT_EXPLORER_THUMBNAIL_CAPACITY; i++)
  {
    s_project_explorer_thumbnail_release(cache, &cache->entries[i]);
  }
}

static bool s_project_explorer_thumbnail_is_image(const XFSPath *path)
{
  if (!path)
  {
    return false;
  }

  XSlice extension = x_fs_path_extension_as_slice(path);
  static const char *extensions[] = {
      "png", "jpg", "jpeg", "bmp", "tga", "gif", "hdr"};

  for (u32 i = 0; i < sizeof(extensions) / sizeof(extensions[0]); i++)
  {
    if (x_slice_eq_ci(extension, x_slice(extensions[i])))
    {
      return true;
    }
  }

  return false;
}

// Area averaging avoids aliasing when a large source is reduced to a small tile.
// RGB is accumulated premultiplied by alpha to avoid transparent edge halos.
static void s_project_explorer_thumbnail_resize(const LDKImageInfo *source,
    u8 *pixels, u32 width, u32 height)
{
  double scale_x = (double)source->width / (double)width;
  double scale_y = (double)source->height / (double)height;
  double area = scale_x * scale_y;

  for (u32 y = 0; y < height; y++)
  {
    double y0 = (double)y * scale_y;
    double y1 = (double)(y + 1) * scale_y;

    for (u32 x = 0; x < width; x++)
    {
      double x0 = (double)x * scale_x;
      double x1 = (double)(x + 1) * scale_x;
      double rgba[4] = {0};

      for (u32 sy = (u32)y0; sy < source->height && (double)sy < y1; sy++)
      {
        double top = y0 > (double)sy ? y0 : (double)sy;
        double bottom = y1 < (double)(sy + 1) ? y1 : (double)(sy + 1);
        double wy = bottom - top;

        for (u32 sx = (u32)x0; sx < source->width && (double)sx < x1; sx++)
        {
          double left = x0 > (double)sx ? x0 : (double)sx;
          double right = x1 < (double)(sx + 1) ? x1 : (double)(sx + 1);
          double weight = (right - left) * wy;
          const u8 *src = source->pixels +
              ((size_t)sy * source->width + sx) * 4u;
          double alpha = (double)src[3] / 255.0;

          rgba[0] += (double)src[0] * alpha * weight;
          rgba[1] += (double)src[1] * alpha * weight;
          rgba[2] += (double)src[2] * alpha * weight;
          rgba[3] += (double)src[3] * weight;
        }
      }

      u8 *dst = pixels + ((size_t)y * width + x) * 4u;
      if (rgba[3] > 0.0)
      {
        double alpha_weight = rgba[3] / 255.0;
        dst[0] = (u8)(rgba[0] / alpha_weight + 0.5);
        dst[1] = (u8)(rgba[1] / alpha_weight + 0.5);
        dst[2] = (u8)(rgba[2] / alpha_weight + 0.5);
      }
      else
      {
        dst[0] = dst[1] = dst[2] = 0;
      }
      dst[3] = (u8)(rgba[3] / area + 0.5);
    }
  }
}

static bool s_project_explorer_thumbnail_job_execute(void *user_data)
{
  ProjectExplorerThumbnailJob *job =
      (ProjectExplorerThumbnailJob *)user_data;
  LDKImage *image = NULL;
  void *package_data = NULL;

  if (!job)
  {
    return false;
  }

  if (job->package)
  {
    const LDKPackageEntry *package_entry =
        ldk_package_entry_find(job->package, x_fs_path_cstr(&job->path));
    if (!package_entry)
    {
      return false;
    }

    u64 package_data_size = ldk_package_entry_get_size(package_entry);
    if (package_data_size == 0 || package_data_size > UINT32_MAX ||
        package_data_size > SIZE_MAX)
    {
      return false;
    }

    package_data = malloc((size_t)package_data_size);
    if (!package_data)
    {
      return false;
    }

    if (!ldk_package_entry_read(
            job->package, package_entry, package_data, package_data_size))
    {
      free(package_data);
      return false;
    }

    image = ldk_image_create_from_memory(package_data, (u32)package_data_size);
    free(package_data);
  }
  else
  {
    image = ldk_image_load(x_fs_path_cstr(&job->path));
  }

  LDKImageInfo info = {0};
  if (!image)
  {
    return false;
  }

  if (!ldk_image_get_info(image, &info) || !info.pixels ||
      info.width == 0 || info.height == 0 || info.channel_count != 4)
  {
    ldk_image_destroy(image);
    return false;
  }

  u32 width = info.width;
  u32 height = info.height;
  if (width > PROJECT_EXPLORER_THUMBNAIL_SIZE ||
      height > PROJECT_EXPLORER_THUMBNAIL_SIZE)
  {
    if (width >= height)
    {
      height = (u32)((u64)height * PROJECT_EXPLORER_THUMBNAIL_SIZE / width);
      width = PROJECT_EXPLORER_THUMBNAIL_SIZE;
    }
    else
    {
      width = (u32)((u64)width * PROJECT_EXPLORER_THUMBNAIL_SIZE / height);
      height = PROJECT_EXPLORER_THUMBNAIL_SIZE;
    }
  }
  if (width == 0)
  {
    width = 1;
  }
  if (height == 0)
  {
    height = 1;
  }

  size_t pixel_size = (size_t)width * height * 4u;
  job->pixels = (u8 *)malloc(pixel_size);
  if (!job->pixels)
  {
    ldk_image_destroy(image);
    return false;
  }

  if (width != info.width || height != info.height)
  {
    s_project_explorer_thumbnail_resize(&info, job->pixels, width, height);
  }
  else
  {
    memcpy(job->pixels, info.pixels, pixel_size);
  }

  job->width = width;
  job->height = height;
  ldk_image_destroy(image);
  return true;
}

static bool s_project_explorer_thumbnail_upload(
    ProjectExplorerThumbnailCache *cache, ProjectExplorerThumbnail *thumbnail)
{
  ProjectExplorerThumbnailJob *job = thumbnail->job_data;
  LDKRendererTextureOptions options;
  LDKRendererTextureDesc desc = {0};
  LDKResourceTexture texture;

  if (!cache->renderer || !job || !job->pixels ||
      job->width == 0 || job->height == 0)
  {
    return false;
  }

  ldk_renderer_texture_options_defaults(&options);
  options.min_filter = LDK_RHI_FILTER_LINEAR;
  options.mag_filter = LDK_RHI_FILTER_LINEAR;

  desc.width = job->width;
  desc.height = job->height;
  desc.channel_count = 4;
  desc.pixels = job->pixels;
  desc.byte_count = (u64)job->width * job->height * 4u;
  desc.options = &options;

  texture = ldk_renderer_texture_create(cache->renderer, &desc);
  if (!ldk_renderer_texture_is_valid(cache->renderer, texture))
  {
    return false;
  }

  thumbnail->texture = texture;
  thumbnail->width = job->width;
  thumbnail->height = job->height;
  return true;
}

void ldki_editor_file_explorer_thumbnail_frame_begin(LDKRenderer *renderer)
{
  ProjectExplorerThumbnailCache *cache = &s_project_explorer_thumbnail_cache;
  if (cache->renderer != renderer)
  {
    // The old renderer owns its resources. Never dereference it after a switch.
    for (u32 i = 0; i < PROJECT_EXPLORER_THUMBNAIL_CAPACITY; i++)
    {
      ProjectExplorerThumbnail *thumbnail = &cache->entries[i];
      if (ldk_async_result_is_valid(thumbnail->job))
      {
        ldk_async_result_release(&thumbnail->job);
      }
      if (thumbnail->job_data)
      {
        free(thumbnail->job_data->pixels);
        free(thumbnail->job_data);
      }
    }

    memset(cache, 0, sizeof(*cache));
    cache->renderer = renderer;
  }

  cache->frame++;
}

static ProjectExplorerThumbnail *s_project_explorer_thumbnail_request(
    ProjectExplorerThumbnailCache *cache, const ProjectExplorerEntry *entry)
{
  if (!cache->renderer || !s_project_explorer_thumbnail_is_image(&entry->path))
  {
    return NULL;
  }

  ProjectExplorerThumbnail *available = NULL;
  for (u32 i = 0; i < PROJECT_EXPLORER_THUMBNAIL_CAPACITY; i++)
  {
    ProjectExplorerThumbnail *it = &cache->entries[i];
    if (it->status != PROJECT_EXPLORER_THUMBNAIL_EMPTY &&
        it->package == entry->package &&
        x_fs_path_compare(&it->path, &entry->path) == 0)
    {
      if (it->size != entry->size || it->last_modified != entry->last_modified)
      {
        s_project_explorer_thumbnail_release(cache, it);
        break;
      }

      if (it->status == PROJECT_EXPLORER_THUMBNAIL_READY &&
          !ldk_renderer_texture_is_valid(cache->renderer, it->texture))
      {
        it->texture = ldk_renderer_texture_null();
        it->status = PROJECT_EXPLORER_THUMBNAIL_PENDING;
      }

      it->last_used = ++cache->access_counter;
      it->last_seen_frame = cache->frame;
      return it;
    }
  }

  for (u32 i = 0; i < PROJECT_EXPLORER_THUMBNAIL_CAPACITY; i++)
  {
    ProjectExplorerThumbnail *it = &cache->entries[i];
    if (it->status == PROJECT_EXPLORER_THUMBNAIL_EMPTY)
    {
      available = it;
      break;
    }
    if (it->last_seen_frame != cache->frame &&
        (!ldk_async_result_is_valid(it->job) ||
            ldk_async_result_is_done(it->job)) &&
        (!available || it->last_used < available->last_used))
    {
      available = it;
    }
  }

  if (!available)
  {
    return NULL;
  }

  s_project_explorer_thumbnail_release(cache, available);
  available->path = entry->path;
  available->size = entry->size;
  available->last_modified = entry->last_modified;
  available->package = entry->package;
  available->last_used = ++cache->access_counter;
  available->last_seen_frame = cache->frame;
  available->status = PROJECT_EXPLORER_THUMBNAIL_PENDING;
  return available;
}

bool ldki_editor_file_explorer_thumbnail_process(void)
{
  ProjectExplorerThumbnailCache *cache = &s_project_explorer_thumbnail_cache;
  u32 active_jobs = 0;
  bool changed = false;

  for (u32 i = 0; i < PROJECT_EXPLORER_THUMBNAIL_CAPACITY; i++)
  {
    ProjectExplorerThumbnail *thumbnail = &cache->entries[i];
    if (!ldk_async_result_is_valid(thumbnail->job))
    {
      continue;
    }

    if (!ldk_async_result_is_done(thumbnail->job))
    {
      active_jobs++;
      continue;
    }

    bool succeeded = ldk_async_result_wait(thumbnail->job);
    ldk_async_result_release(&thumbnail->job);
    if (succeeded)
    {
      succeeded = s_project_explorer_thumbnail_upload(cache, thumbnail);
    }

    if (thumbnail->job_data)
    {
      free(thumbnail->job_data->pixels);
      free(thumbnail->job_data);
      thumbnail->job_data = NULL;
    }

    thumbnail->status = succeeded ? PROJECT_EXPLORER_THUMBNAIL_READY
                                  : PROJECT_EXPLORER_THUMBNAIL_FAILED;
    changed = true;
  }

  while (active_jobs < PROJECT_EXPLORER_THUMBNAIL_MAX_JOBS)
  {
    ProjectExplorerThumbnail *pending = NULL;
    for (u32 i = 0; i < PROJECT_EXPLORER_THUMBNAIL_CAPACITY; i++)
    {
      ProjectExplorerThumbnail *it = &cache->entries[i];
      if (it->status == PROJECT_EXPLORER_THUMBNAIL_PENDING &&
          !ldk_async_result_is_valid(it->job) &&
          it->last_seen_frame == cache->frame &&
          (!pending || it->last_used < pending->last_used))
      {
        pending = it;
      }
    }

    if (!pending)
    {
      break;
    }

    LDKJobs *jobs = (LDKJobs *)ldk_module_get(LDK_MODULE_JOBS);
    if (!jobs)
    {
      pending->status = PROJECT_EXPLORER_THUMBNAIL_FAILED;
      changed = true;
      break;
    }

    pending->job_data =
        (ProjectExplorerThumbnailJob *)calloc(1, sizeof(*pending->job_data));
    if (!pending->job_data)
    {
      pending->status = PROJECT_EXPLORER_THUMBNAIL_FAILED;
      changed = true;
      continue;
    }

    pending->job_data->path = pending->path;
    pending->job_data->package = pending->package;
    pending->job = ldk_jobs_submit(
        jobs, s_project_explorer_thumbnail_job_execute, pending->job_data);
    if (!ldk_async_result_is_valid(pending->job))
    {
      free(pending->job_data);
      pending->job_data = NULL;
      pending->status = PROJECT_EXPLORER_THUMBNAIL_FAILED;
      changed = true;
      continue;
    }

    active_jobs++;
  }

  return changed;
}

static LDKUIIcon s_project_explorer_thumbnail_icon(LDKRenderer *renderer,
    const ProjectExplorerThumbnail *thumbnail, LDKUIIcon fallback)
{
  if (!thumbnail || thumbnail->status != PROJECT_EXPLORER_THUMBNAIL_READY)
  {
    return fallback;
  }

  LDKUITextureHandle texture =
      ldk_renderer_texture_ui_handle(renderer, thumbnail->texture);
  if (texture == 0)
  {
    return fallback;
  }

  LDKUIIcon icon = fallback;
  icon.texture = texture;
  icon.uv = (LDKUIRect){0.0f, 0.0f, 1.0f, 1.0f};
  icon.color = 0xffffffffu;
  if (thumbnail->width >= thumbnail->height)
  {
    icon.size.h = fallback.size.h *
        (float)thumbnail->height / (float)thumbnail->width;
  }
  else
  {
    icon.size.w = fallback.size.w *
        (float)thumbnail->width / (float)thumbnail->height;
  }
  return icon;
}

bool ldki_editor_file_explorer_thumbnail_renderer_changed(
    LDKRenderer *renderer)
{
  return s_project_explorer_thumbnail_cache.renderer != renderer;
}

LDKUIIcon ldki_editor_file_explorer_thumbnail_icon_get(LDKRenderer *renderer,
    const ProjectExplorerEntry *entry, LDKUIIcon fallback)
{
  ProjectExplorerThumbnail *thumbnail = s_project_explorer_thumbnail_request(
      &s_project_explorer_thumbnail_cache, entry);
  return s_project_explorer_thumbnail_icon(renderer, thumbnail, fallback);
}
