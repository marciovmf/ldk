/* Compatibility for renamed post-processing scene fields. */
#ifndef LDK_POST_PROCESSING_SCENE_H
#define LDK_POST_PROCESSING_SCENE_H
#include <component/ldk_post_processing.h>
#include <stdx/stdx_tml.h>
#include <string.h>

static void s_post_processing_scene_migrate(const TMLDocument *doc,
    const TMLNode *fields, const LDKComponentMeta *meta, void *component)
{
  if (!meta->name || strcmp(meta->name, "LDKPostProcessing") != 0)
    return;
  const TMLEntry *legacy = tml_node_find_entry(doc, fields, "retro_enabled");
  u8 enabled;
  if (!legacy || !tml_entry_get_bool(legacy, &enabled))
    return;
  LDKPostProcessing *p = component;
  if (!tml_node_find_entry(doc, fields, "pixelation_enabled"))
    p->pixelation_enabled = enabled != 0;
  if (!tml_node_find_entry(doc, fields, "dither_enabled"))
    p->dither_enabled = enabled != 0;
}

/* NULL means intentionally consumed or superseded legacy field. */
static const char *s_post_processing_scene_field_name(const TMLDocument *doc,
    const TMLNode *fields, const LDKComponentMeta *meta, const char *name)
{
  if (!meta->name || strcmp(meta->name, "LDKPostProcessing") != 0)
    return name;
  if (strcmp(name, "retro_enabled") == 0 ||
      strcmp(name, "retro_dither_contrast") == 0)
    return NULL;
  static const struct { const char *old_name; const char *new_name; } aliases[] = {
    {"dof_scale_with_viewport", "blur_scale_with_viewport"},
    {"retro_pixel_size", "pixelation_size"},
    {"retro_color_levels", "dither_color_levels"},
    {"retro_dither_strength", "dither_strength"},
    {"retro_pattern_scale", "dither_pattern_scale"},
    {"retro_dither_pattern", "dither_pattern"},
    {"retro_dither_radial_enabled", "dither_radial_enabled"},
    {"retro_dither_horizontal_band_enabled", "dither_horizontal_band_enabled"},
    {"retro_dither_radius", "dither_radius"},
    {"retro_dither_band_half_height", "dither_band_half_height"},
    {"retro_dither_feather", "dither_feather"},
    {"retro_dither_offset_x", "dither_offset_x"},
    {"retro_dither_offset_y", "dither_offset_y"},
  };
  for (size_t i = 0; i < sizeof(aliases) / sizeof(aliases[0]); ++i)
    if (strcmp(name, aliases[i].old_name) == 0)
      return tml_node_find_entry(doc, fields, aliases[i].new_name)
          ? NULL : aliases[i].new_name;
  return name;
}
#endif
