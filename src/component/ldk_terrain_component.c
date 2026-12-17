#include <component/ldk_terrain_component.h>
#include <component/ldk_transform.h>

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

LDKTerrainComponent ldk_terrain_component_make_default(void)
{
  LDKTerrainComponent component = {0};
  ldk_terrain_init(&component.terrain);
  component.chunk_size = 16u;
  component.mesh_sample_step = 1u;
  component.cull = true;
  component.casts_shadows = true;
  /* Match the previous New Terrain authoring default. */
  component.terrain.height_scale = 64.0f;
  component.revision = 1u;
  component.heightmap_revision = 1u;
  component.surface_paint_revision = 1u;
  return component;
}

static bool s_terrain_component_image_valid(const LDKTerrain *terrain,
    const LDKImageInfo *info)
{
  return info && info->pixels &&
      info->width == terrain->width && info->height == terrain->height &&
      info->channel_count == 4u &&
      (info->format == LDK_IMAGE_FORMAT_RGBA8_UNORM ||
       info->format == LDK_IMAGE_FORMAT_RGBA16_UNORM) &&
      info->bytes_per_channel ==
          (info->format == LDK_IMAGE_FORMAT_RGBA16_UNORM ? 2u : 1u) &&
      info->byte_count == (u64)info->width * info->height * 4u *
          info->bytes_per_channel;
}

bool ldk_terrain_component_set(LDKTerrainComponent *component,
    const LDKTerrain *terrain, const LDKImageInfo *heightmap)
{
  if (!component || !ldk_terrain_validate(terrain) ||
      terrain->heightmap_path.length ||
      (heightmap && !s_terrain_component_image_valid(terrain, heightmap)))
  {
    return false;
  }

  LDKImage *owned = NULL;
  if (heightmap)
  {
    owned = ldk_image_create_format(heightmap->width, heightmap->height,
        heightmap->format, heightmap->pixels);
    if (!owned)
    {
      return false;
    }
  }

  /* Preserve masks for unchanged layer IDs, but never retain a mask whose
   * dimensions no longer match the replaced terrain grid. */
  LDKTerrainVegetationDensity ordered = {0};
  const bool same_grid = component->terrain.width == terrain->width &&
      component->terrain.height == terrain->height;
  LDKTerrainVegetationDensity *density = component->vegetation_density;
  if (density)
  {
    if (same_grid)
      for (u32 i = 0u; i < terrain->vegetation_layer_count; ++i)
        for (u32 j = 0u; j < component->terrain.vegetation_layer_count; ++j)
          if (terrain->vegetation_layers[i].id ==
              component->terrain.vegetation_layers[j].id)
          {
            ordered.samples[i] = density->samples[j];
            ordered.revisions[i] = density->revisions[j];
            /* A full terrain replacement invalidates any pending region. */
            density->samples[j] = NULL;
            break;
          }
    for (u32 i = 0u; i < LDK_TERRAIN_VEGETATION_LAYER_COUNT; ++i)
      free(density->samples[i]);
    *density = ordered;
  }
  if (!same_grid)
  {
    free(component->surface_paint);
    component->surface_paint = NULL;
    ++component->surface_paint_revision;
    component->surface_paint_dirty_valid = false;
  }
  LDKImage *old = component->heightmap;
  component->terrain = *terrain;
  component->heightmap = owned;
  component->revision = component->revision == UINT64_MAX
      ? 1u : component->revision + 1u;
  component->heightmap_revision = component->heightmap_revision == UINT64_MAX
      ? 1u : component->heightmap_revision + 1u;
  component->heightmap_dirty_valid = false;
  component->heightmap_grass_dirty_valid = false;
  ldk_image_destroy(old);
  return true;
}

bool ldk_terrain_component_metadata_set(
    LDKTerrainComponent *component, const LDKTerrain *terrain)
{
  if (!component || !ldk_terrain_validate(terrain) ||
      terrain->heightmap_path.length ||
      terrain->width != component->terrain.width ||
      terrain->height != component->terrain.height)
    return false;

  /* A metadata-only edit must not copy pixels, increment the heightmap
   * revision or invalidate the terrain's geometry cache. Keep masks matched
   * by stable layer ID if the inspector adds or removes a layer. */
  LDKTerrainVegetationDensity *density = component->vegetation_density;
  if (density)
  {
    LDKTerrainVegetationDensity ordered = {0};
    bool retained[LDK_TERRAIN_VEGETATION_LAYER_COUNT] = {0};
    for (u32 i = 0u; i < terrain->vegetation_layer_count; ++i)
      for (u32 j = 0u; j < component->terrain.vegetation_layer_count; ++j)
        if (terrain->vegetation_layers[i].id ==
            component->terrain.vegetation_layers[j].id)
        {
          ordered.samples[i] = density->samples[j];
          ordered.revisions[i] = density->revisions[j];
          ordered.dirty_regions[i] = density->dirty_regions[j];
          ordered.dirty_base_revisions[i] = density->dirty_base_revisions[j];
          ordered.dirty_valid[i] = density->dirty_valid[j];
          retained[j] = true;
          break;
        }
    for (u32 i = 0u; i < LDK_TERRAIN_VEGETATION_LAYER_COUNT; ++i)
      if (!retained[i]) free(density->samples[i]);
    *density = ordered;
  }
  component->terrain = *terrain;
  component->revision = component->revision == UINT64_MAX
      ? 1u : component->revision + 1u;
  return true;
}

bool ldk_terrain_component_heightmap_set(
    LDKTerrainComponent *component, const LDKImageInfo *heightmap)
{
  if (!component)
  {
    return false;
  }
  return ldk_terrain_component_set(component, &component->terrain, heightmap);
}

static void s_terrain_region_accumulate(LDKTerrainHeightmapRegion *region,
    u64 *base_revision, bool *valid, u64 current_revision,
    u32 x, u32 y, u32 width, u32 height)
{
  if (!*valid)
  {
    *base_revision = current_revision;
    *region = (LDKTerrainHeightmapRegion){x, y, width, height};
    *valid = true;
    return;
  }
  const u32 x0 = region->x < x ? region->x : x;
  const u32 y0 = region->y < y ? region->y : y;
  const u32 x1 = region->x + region->width > x + width
      ? region->x + region->width : x + width;
  const u32 y1 = region->y + region->height > y + height
      ? region->y + region->height : y + height;
  *region = (LDKTerrainHeightmapRegion){x0, y0, x1-x0, y1-y0};
}

bool ldk_terrain_component_heightmap_region_set(
    LDKTerrainComponent *component, const LDKImageInfo *heightmap,
    u32 x, u32 y, u32 width, u32 height)
{
  if (!component || !component->heightmap ||
      !s_terrain_component_image_valid(&component->terrain, heightmap) ||
      !width || !height || x >= component->terrain.width ||
      y >= component->terrain.height ||
      width > component->terrain.width - x ||
      height > component->terrain.height - y ||
      !ldk_image_pixels_region_set(component->heightmap, heightmap,
          x, y, width, height))
    return false;

  s_terrain_region_accumulate(&component->heightmap_dirty_region,
      &component->heightmap_dirty_base_revision,
      &component->heightmap_dirty_valid, component->heightmap_revision,
      x, y, width, height);
  s_terrain_region_accumulate(&component->heightmap_grass_dirty_region,
      &component->heightmap_grass_dirty_base_revision,
      &component->heightmap_grass_dirty_valid, component->heightmap_revision,
      x, y, width, height);
  component->revision = component->revision == UINT64_MAX
      ? 1u : component->revision + 1u;
  component->heightmap_revision = component->heightmap_revision == UINT64_MAX
      ? 1u : component->heightmap_revision + 1u;
  return true;
}

bool ldk_terrain_component_heightmap_info_get(
    const LDKTerrainComponent *component, LDKImageInfo *out_info)
{
  if (!component || !component->heightmap || !out_info)
  {
    return false;
  }
  return ldk_image_get_info(component->heightmap, out_info);
}


static bool s_surface_paint_region_valid(const LDKTerrainComponent *c,
    u32 x, u32 y, u32 width, u32 height)
{
  return c && width && height && x < c->terrain.width &&
      y < c->terrain.height && width <= c->terrain.width - x &&
      height <= c->terrain.height - y &&
      (u64)c->terrain.width * c->terrain.height <= SIZE_MAX / 8u;
}

bool ldk_terrain_component_surface_paint_region_set(
    LDKTerrainComponent *c, const u8 *samples,
    u32 x, u32 y, u32 width, u32 height)
{
  if (!samples || !s_surface_paint_region_valid(c, x, y, width, height))
    return false;
  const size_t bytes = (size_t)c->terrain.width * c->terrain.height * 8u;
  if (!c->surface_paint)
  {
    c->surface_paint = calloc(bytes, 1u);
    if (!c->surface_paint) return false;
  }
  for (u32 row = y; row < y + height; ++row)
  {
    const size_t offset = ((size_t)row * c->terrain.width + x) * 8u;
    memcpy(c->surface_paint + offset, samples + offset, (size_t)width * 8u);
  }
  s_terrain_region_accumulate(&c->surface_paint_dirty_region,
      &c->surface_paint_dirty_base_revision,
      &c->surface_paint_dirty_valid, c->surface_paint_revision,
      x, y, width, height);
  /* Surface-paint pixels do not change metadata, geometry or vegetation.
   * Do not invalidate their caches through the generic component revision. */
  ++c->surface_paint_revision;
  return true;
}

bool ldk_terrain_component_surface_paint_set(
    LDKTerrainComponent *c, const u8 *samples)
{
  if (!c || (u64)c->terrain.width * c->terrain.height > SIZE_MAX / 8u)
    return false;
  const size_t bytes = (size_t)c->terrain.width * c->terrain.height * 8u;
  u8 *owned = NULL;
  if (samples)
  {
    owned = malloc(bytes);
    if (!owned) return false;
    memcpy(owned, samples, bytes);
  }
  free(c->surface_paint);
  c->surface_paint = owned;
  c->surface_paint_dirty_valid = false;
  ++c->surface_paint_revision;
  ++c->revision;
  return true;
}

bool ldk_terrain_component_surface_paint_swap(
    LDKTerrainComponent *c, u32 a, u32 b)
{
  if (!c || a >= c->terrain.surface_count ||
      b >= c->terrain.surface_count) return false;
  if (a == b || !c->surface_paint) return true;
  const size_t count = (size_t)c->terrain.width * c->terrain.height;
  for (size_t i = 0u; i < count; ++i)
  {
    u8 *at = c->surface_paint + i * 8u;
    u8 tmp = at[a]; at[a] = at[b]; at[b] = tmp;
  }
  c->surface_paint_dirty_valid = false;
  ++c->surface_paint_revision;
  ++c->revision;
  return true;
}

bool ldk_terrain_component_surface_paint_remove(
    LDKTerrainComponent *c, u32 index)
{
  if (!c || index >= LDK_TERRAIN_SURFACE_COUNT) return false;
  if (!c->surface_paint) return true;
  const size_t count = (size_t)c->terrain.width * c->terrain.height;
  for (size_t i = 0u; i < count; ++i)
  {
    u8 *at = c->surface_paint + i * 8u;
    for (u32 j = index; j + 1u < LDK_TERRAIN_SURFACE_COUNT; ++j)
      at[j] = at[j + 1u];
    at[LDK_TERRAIN_SURFACE_COUNT - 1u] = 0u;
  }
  c->surface_paint_dirty_valid = false;
  ++c->surface_paint_revision;
  ++c->revision;
  return true;
}

static i32 s_terrain_vegetation_index(const LDKTerrainComponent *component,
    u64 layer_id)
{
  if (!component || !layer_id) return -1;
  for (u32 i = 0u; i < component->terrain.vegetation_layer_count; ++i)
    if (component->terrain.vegetation_layers[i].id == layer_id)
      return (i32)i;
  return -1;
}

const u8 *ldk_terrain_component_vegetation_density_get(
    const LDKTerrainComponent *component, u64 layer_id)
{
  i32 i = s_terrain_vegetation_index(component, layer_id);
  return i < 0 || !component->vegetation_density ? NULL :
      component->vegetation_density->samples[i];
}

bool ldk_terrain_component_vegetation_density_set(
    LDKTerrainComponent *component, u64 layer_id, const u8 *samples)
{
  i32 i = s_terrain_vegetation_index(component, layer_id);
  if (i < 0) return false;
  u64 count = (u64)component->terrain.width * component->terrain.height;
  if (!count || count > SIZE_MAX) return false;
  u8 *owned = NULL;
  if (samples)
  {
    owned = malloc((size_t)count);
    if (!owned) return false;
    memcpy(owned, samples, (size_t)count);
  }
  if (!component->vegetation_density)
  {
    component->vegetation_density = calloc(1u,
        sizeof(*component->vegetation_density));
    if (!component->vegetation_density)
    {
      free(owned);
      return false;
    }
  }
  LDKTerrainVegetationDensity *density = component->vegetation_density;
  free(density->samples[i]);
  density->samples[i] = owned;
  density->revisions[i] = density->revisions[i] == UINT64_MAX
      ? 1u : density->revisions[i] + 1u;
  density->dirty_valid[i] = false; /* Whole-mask replacement. */
  component->revision = component->revision == UINT64_MAX
      ? 1u : component->revision + 1u;
  return true;
}

bool ldk_terrain_component_vegetation_density_region_set(
    LDKTerrainComponent *component, u64 layer_id, const u8 *samples,
    u32 x, u32 y, u32 width, u32 height)
{
  const i32 index = s_terrain_vegetation_index(component, layer_id);
  if (index < 0 || !samples || !width || !height ||
      x >= component->terrain.width || y >= component->terrain.height ||
      width > component->terrain.width - x ||
      height > component->terrain.height - y)
    return false;
  const u64 count = (u64)component->terrain.width * component->terrain.height;
  if (!count || count > SIZE_MAX) return false;
  if (!component->vegetation_density)
  {
    component->vegetation_density = calloc(1u,
        sizeof(*component->vegetation_density));
    if (!component->vegetation_density) return false;
  }
  LDKTerrainVegetationDensity *density = component->vegetation_density;
  if (!density->samples[index])
  {
    density->samples[index] = calloc((size_t)count, 1u);
    if (!density->samples[index]) return false;
  }
  for (u32 row = y; row < y + height; ++row)
  {
    const size_t offset = (size_t)row * component->terrain.width + x;
    memcpy(density->samples[index] + offset, samples + offset, width);
  }
  s_terrain_region_accumulate(&density->dirty_regions[index],
      &density->dirty_base_revisions[index], &density->dirty_valid[index],
      density->revisions[index], x, y, width, height);
  density->revisions[index] = density->revisions[index] == UINT64_MAX
      ? 1u : density->revisions[index] + 1u;
  component->revision = component->revision == UINT64_MAX
      ? 1u : component->revision + 1u;
  return true;
}

bool ldk_terrain_component_vegetation_layer_add(
    LDKTerrainComponent *component, const LDKGrassTypeDesc *type,
    float density_scale, u32 seed, u64 *out_id)
{
  if (!component) return false;
  LDKTerrain updated = component->terrain;
  if (!ldk_terrain_vegetation_layer_add(&updated, type,
          density_scale, seed, out_id)) return false;
  component->terrain = updated;
  component->revision = component->revision == UINT64_MAX
      ? 1u : component->revision + 1u;
  return true;
}

bool ldk_terrain_component_vegetation_layer_remove(
    LDKTerrainComponent *component, u64 layer_id)
{
  i32 i = s_terrain_vegetation_index(component, layer_id);
  if (i < 0) return false;
  LDKTerrain updated = component->terrain;
  if (!ldk_terrain_vegetation_layer_remove(&updated, layer_id)) return false;
  if (component->vegetation_density)
  {
    LDKTerrainVegetationDensity *density = component->vegetation_density;
    free(density->samples[i]);
    const size_t remaining =
        component->terrain.vegetation_layer_count - (u32)i - 1u;
#define SHIFT_DENSITY_FIELD(field) \
    memmove(density->field + i, density->field + i + 1, \
        remaining * sizeof(density->field[0])); \
    memset(&density->field[updated.vegetation_layer_count], 0, \
        sizeof(density->field[0]))
    SHIFT_DENSITY_FIELD(samples);
    SHIFT_DENSITY_FIELD(revisions);
    SHIFT_DENSITY_FIELD(dirty_regions);
    SHIFT_DENSITY_FIELD(dirty_base_revisions);
    SHIFT_DENSITY_FIELD(dirty_valid);
#undef SHIFT_DENSITY_FIELD
  }
  component->terrain = updated;
  component->revision = component->revision == UINT64_MAX
      ? 1u : component->revision + 1u;
  return true;
}

#ifdef LDK_ENGINE
static bool s_terrain_attach(LDKEntityRegistry *entities,
    LDKComponentRegistry *components, LDKEntity entity, void *component,
    u32 index, const void *initial_value, void *user)
{
  (void)entities;
  (void)components;
  (void)entity;
  (void)index;
  (void)user;
  if (!component)
  {
    return false;
  }

  /* The ECS has already made a raw copy of initial_value. Never let the new
   * component retain that borrowed image pointer: deep-copy it here. */
  LDKTerrainComponent *target = component;
  if (!initial_value)
  {
    *target = ldk_terrain_component_make_default();
    return true;
  }

  const LDKTerrainComponent *source = initial_value;
  target->heightmap = NULL;
  target->vegetation_density = NULL;
  target->surface_paint = NULL;
  LDKImageInfo image = {0};
  if (source->heightmap &&
      !ldk_image_get_info(source->heightmap, &image))
  {
    return false;
  }
  target->revision = source->revision;
  if (!ldk_terrain_component_set(target, &source->terrain,
          source->heightmap ? &image : NULL)) return false;
  for (u32 i = 0u; i < source->terrain.vegetation_layer_count; ++i)
    if (source->vegetation_density &&
        source->vegetation_density->samples[i] &&
        !ldk_terrain_component_vegetation_density_set(target,
            source->terrain.vegetation_layers[i].id,
            source->vegetation_density->samples[i]))
    {
      if (target->vegetation_density)
      {
        for (u32 j = 0u; j < LDK_TERRAIN_VEGETATION_LAYER_COUNT; ++j)
          free(target->vegetation_density->samples[j]);
        free(target->vegetation_density);
        target->vegetation_density = NULL;
      }
      ldk_image_destroy(target->heightmap);
      target->heightmap = NULL;
      return false;
    }
  if (source->surface_paint &&
      !ldk_terrain_component_surface_paint_set(target, source->surface_paint))
  {
    ldk_image_destroy(target->heightmap);
    target->heightmap = NULL;
    if (target->vegetation_density)
    {
      for (u32 j = 0u; j < LDK_TERRAIN_VEGETATION_LAYER_COUNT; ++j)
        free(target->vegetation_density->samples[j]);
      free(target->vegetation_density);
      target->vegetation_density = NULL;
    }
    return false;
  }
  if (target->vegetation_density && source->vegetation_density)
    for (u32 i = 0u; i < source->terrain.vegetation_layer_count; ++i)
      target->vegetation_density->revisions[i] =
          source->vegetation_density->revisions[i];
  target->surface_paint_revision = source->surface_paint_revision;
  target->revision = source->revision;
  return true;
}

static void s_terrain_destroy(LDKEntityRegistry *entities,
    LDKComponentRegistry *components, LDKEntity entity, void *component,
    u32 index, void *user)
{
  (void)entities;
  (void)components;
  (void)entity;
  (void)index;
  (void)user;
  LDKTerrainComponent *terrain = component;
  if (!terrain)
  {
    return;
  }
  ldk_image_destroy(terrain->heightmap);
  terrain->heightmap = NULL;
  free(terrain->surface_paint);
  terrain->surface_paint = NULL;
  if (terrain->vegetation_density)
  {
    for (u32 i = 0u; i < LDK_TERRAIN_VEGETATION_LAYER_COUNT; ++i)
      free(terrain->vegetation_density->samples[i]);
    free(terrain->vegetation_density);
    terrain->vegetation_density = NULL;
  }
}

LDKComponentDesc ldk_terrain_component_desc(u32 initial_capacity)
{
  static const u32 required[] = {LDK_COMPONENT_TYPE_TRANSFORM};
  LDKComponentDesc desc = {0};
  desc.name = "TerrainComponent";
  desc.type = LDK_COMPONENT_TYPE_TERRAIN;
  desc.entry_size = sizeof(LDKTerrainComponent);
  desc.initial_capacity = initial_capacity;
  desc.required_components = required;
  desc.required_component_count = 1u;
  desc.attach = s_terrain_attach;
  desc.destroy = s_terrain_destroy;
  return desc;
}
#endif
