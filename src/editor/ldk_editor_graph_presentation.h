#ifndef LDK_EDITOR_GRAPH_PRESENTATION_H
#define LDK_EDITOR_GRAPH_PRESENTATION_H

#include <string.h>

/* Optional presentation overrides. The reflected callable identity and
 * generated signature remain unchanged. Other functions need no entry. */
static const char *s_editor_graph_presentation_name(const char *name)
{
  static const struct { const char *symbol; const char *title; } names[] = {
      {"ldk_transform_set_local_position", "Set Local Position"},
      {"ldk_transform_set_local_rotation", "Set Local Rotation"},
      {"ldk_transform_set_local_scale", "Set Local Scale"},
      {"ldk_transform_get_local_position", "Get Local Position"},
      {"ldk_transform_get_local_rotation", "Get Local Rotation"},
      {"ldk_transform_get_local_scale", "Get Local Scale"},
      {"ldk_transform_get_world_matrix", "Get World Matrix"},
      {"ldk_transform_set_parent", "Set Parent"},
      {"ldk_transform_get_parent", "Get Parent"},
      {"ldk_transform_mark_dirty", "Mark Transform Dirty"},
      {"ldk_camera_look_at", "Camera Look At"},
      {"ldk_camera_get_world_matrix", "Get Camera World Matrix"},
      {"ldk_camera_get_view_matrix", "Get View Matrix"},
      {"ldk_camera_get_projection_matrix", "Get Projection Matrix"},
      {"ldk_ecs_entity_create", "Create Entity"},
      {"ldk_ecs_entity_destroy", "Destroy Entity"},
      {"ldk_ecs_prefab_instantiate", "Instantiate Prefab"},
      {"ldk_ecs_entity_find_by_name", "Find Entity by Name"},
      {"ldk_ecs_entity_find_by_name_hash", "Find Entity by Name Hash"},
      {"ldk_ecs_entity_find_by_component", "Find Entity by Component"},
      {"ldk_ecs_entity_name_set", "Set Entity Name"},
      {"ldk_ecs_entity_is_alive", "Is Entity Alive"},
      {"ldk_ecs_component_enabled_set", "Set Component Enabled"},
      {"ldk_ecs_component_is_enabled", "Is Component Enabled"},
      {"ldk_ecs_component_remove", "Remove Component"},
      {"ldk_ecs_system_find_by_name", "Find System by Name"},
      {"ldk_ecs_system_start", "Start System"},
      {"ldk_ecs_system_stop", "Stop System"},
      {"ldk_ecs_system_pause_set", "Set System Paused"},
      {"ldk_script_component_type_find", "Find Component Type"},
      {"ldk_script_scene_ambient_set", "Set Ambient Lighting"},
      {"ldk_script_scene_fog_set", "Set Fog"},
      {"ldk_script_mesh_material_set", "Set Mesh Material"},
      {"ldk_script_particle_play", "Play Particles"},
      {"ldk_script_particle_restart", "Restart Particles"},
      {"ldk_script_particle_stop", "Stop Particles"},
      {"ldk_script_particle_emit_bursts", "Emit Particle Bursts"},
      {"ldk_script_particle_emit_for", "Emit Particles for Duration"},
      {"ldk_script_particle_clear", "Clear Particles"},
      {"ldk_script_audio_play", "Play Audio Asset"},
      {"ldk_audio_master_volume_set", "Set Master Volume"},
      {"ldk_audio_master_volume_get", "Get Master Volume"},
      {"ldk_audio_source_play", "Play Audio Source"},
      {"ldk_audio_source_stop", "Stop Audio Source"},
      {"ldk_audio_source_is_playing", "Is Audio Source Playing"},
      {"ldk_script_image_size", "Get Image Size"},
      {"ldk_script_atlas_region_count", "Get Atlas Region Count"},
      {"ldk_script_atlas_image", "Get Atlas Image"},
      {"ldk_script_mesh_load", "Load Mesh"},
      {"ldk_script_material_load", "Load Material"},
      {"ldk_script_skybox_load", "Load Skybox"},
      {"ldk_asset_manager_prefab_load_shared", "Load Prefab"},
      {"ldk_asset_manager_font_load_shared", "Load Font"},
      {"ldk_asset_manager_image_load_shared", "Load Image"},
      {"ldk_asset_manager_audio_load_shared", "Load Audio"},
      {"ldk_asset_manager_texture_atlas_load_shared", "Load Texture Atlas"},
      {"ldk_asset_manager_keyframe_animation_load_shared", "Load Keyframe Animation"},
  };
  for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
    if (!strcmp(names[i].symbol, name)) return names[i].title;
  return NULL;
}

#endif // LDK_EDITOR_GRAPH_PRESENTATION_H
