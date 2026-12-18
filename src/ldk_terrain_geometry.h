#ifndef LDK_TERRAIN_GEOMETRY_H
#define LDK_TERRAIN_GEOMETRY_H

#include <component/ldk_terrain_component.h>
#include <string.h>

/* Borrow the embedded or procedural heightmap. A flat grid has no pixels. */
bool ldki_terrain_query_heightmap(const LDKTerrainComponent *component,
    LDKImageInfo *out);

static inline void ldki_terrain_grid_origin(const LDKTerrain *terrain,
    u32 width, u32 height, float *x, float *z)
{
  *x = terrain->origin_x;
  *z = terrain->origin_z;
  if (terrain->center_on_origin)
  {
    *x -= (float)width * terrain->cell_size * 0.5f;
    *z -= (float)height * terrain->cell_size * 0.5f;
  }
}

/* Map the rendered mesh grid onto the original heightmap grid. The final
 * cell can be shorter when the source dimensions are not divisible by step.
 * This preserves the original terrain extents and keeps chunk edges aligned. */
static inline u32 ldki_terrain_mesh_source_index(
    u32 mesh_index, u32 step, u32 source_limit)
{
  u64 index = (u64)mesh_index * (u64)step;
  return index >= (u64)source_limit ? source_limit : (u32)index;
}

static inline u32 ldki_terrain_mesh_cell_count(u32 source_cells, u32 step)
{
  return source_cells / step + (source_cells % step != 0u ? 1u : 0u);
}

/* Heightfield sampling is shared by TerrainSystem queries and terrain-linked
 * vegetation. Terrain vertices use the average of up to four neighboring
 * source pixels; mesh triangles split along tx == tz within each cell. */
static inline float ldki_terrain_height_texel(const LDKTerrain *terrain,
    const LDKImageInfo *source, u32 x, u32 z)
{
  if (!source || !source->pixels || x >= source->width || z >= source->height ||
      (u32)terrain->height_channel > LDK_TERRAIN_CHANNEL_A)
  {
    return 0.0f;
  }
  size_t index = ((size_t)z * source->width + x) * 4u +
      (u32)terrain->height_channel;
  if (source->format == LDK_IMAGE_FORMAT_RGBA16_UNORM)
  {
    u16 v;
    memcpy(&v, source->pixels + index * sizeof(v), sizeof(v));
    return (float)v * (1.0f / 65535.0f);
  }
  return (float)source->pixels[index] * (1.0f / 255.0f);
}

static inline float ldki_terrain_height_vertex(const LDKTerrain *terrain,
    const LDKImageInfo *source, u32 x, u32 z)
{
  float value = 0.0f;
  u32 count = 0u;
  if (source && source->pixels)
  {
    for (i32 dz = -1; dz <= 0; ++dz)
    {
      i64 zz = (i64)z + dz;
      if (zz < 0 || zz >= (i64)source->height)
      {
        continue;
      }
      for (i32 dx = -1; dx <= 0; ++dx)
      {
        i64 xx = (i64)x + dx;
        if (xx < 0 || xx >= (i64)source->width)
        {
          continue;
        }
        value += ldki_terrain_height_texel(terrain, source, (u32)xx, (u32)zz);
        ++count;
      }
    }
  }
  return terrain->height_offset +
      (count ? value / (float)count : 0.0f) * terrain->height_scale;
}

#endif
