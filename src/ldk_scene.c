#include <ldk_scene.h>
#include <ldk_script.h>
#include <stdx/stdx_array.h>
#include "ldk_scene_internal.h"
#include "ldk_value_serialization.h"
#include <ldk_scene_systems.h>
#include <inttypes.h>
#include <ldk.h>
#include <ldk_game.h>
#include <ldk_mesh.h>
#include <ldk_mesh_asset.h>
#include <ldk_material_io.h>
#include <ldk_material_asset.h>
#include <ldk_skybox_asset.h>

#include <component/ldk_camera.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_particle_emitter.h>
#include <component/ldk_instanced_mesh_source.h>
#include <component/ldk_line.h>
#include <component/ldk_trail.h>
#include <component/ldk_transform.h>
#include <component/ldk_grass_interact.h>
#include <component/ldk_occlusion_reveal.h>
#include <component/ldk_terrain_component.h>
#include <component/ldk_keyframe_animation_source.h>
#include <component/ldk_audio_source.h>
#include <component/ldk_collider.h>
#include <component/ldk_light.h>
#include <component/ldk_material_instance.h>
#include <component/ldk_post_processing.h>
#include <component/ldk_spring_arm.h>
#include <component/ldk_character_controller.h>
#include <component/ldk_character_movement.h>
#include <component/ldk_terrain_follower.h>
#include <component/ldk_creature.h>
#include <component/ldk_text3d.h>

#include <module/ldk_asset_manager.h>
#include <module/ldk_asset_source.h>
#include <module/ldk_component.h>
#include <module/ldk_ecs.h>
#include <module/ldk_entity.h>
#include <module/ldk_scene_manager.h>

#include <stdx/stdx_hpool.h>
#include <stdx/stdx_string.h>
#include <stdx/stdx_tml.h>

#include <errno.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ldk_post_processing_scene.h"

typedef struct LDKSceneEntityMapEntry
{
  LDKEntity entity;
  i32 scene_id;
} LDKSceneEntityMapEntry;

typedef struct LDKSceneEntityMap
{
  LDKSceneEntityMapEntry *entries;
  u32 count;
  u32 capacity;
} LDKSceneEntityMap;

typedef struct LDKScenePendingParent
{
  LDKEntity entity;
  i32 parent_id;
} LDKScenePendingParent;

typedef struct LDKScenePendingParentList
{
  LDKScenePendingParent *entries;
  u32 count;
  u32 capacity;
} LDKScenePendingParentList;

#ifdef LDK_EDITOR
typedef struct LDKSceneSaveContext
{
  LDKGame *game;
  LDKSceneResult *result;
  LDKSceneEntityMap map;
  XStrBuilder *out;
  LDKEntity root;
  bool prefab;
  bool ok;
} LDKSceneSaveContext;

static bool s_scene_entity_is_editor_only(LDKEntity entity)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();

  return registry != NULL && ldk_entity_internal_flags_has(
      registry, entity, LDK_ENTITY_INTERNAL_EDITOR);
}
#endif

static LDKSceneDiagnosticFn s_scene_diagnostic_handler;
static void *s_scene_diagnostic_user;
static LDKSceneProperties s_scene_properties = {
    .ambient_sky_color = 0xc4dcffffu, .ambient_ground_color = 0x786c60ffu,
    .ambient_intensity = 0.3f, .fog_color = 0xb0c4d8ffu, .fog_density = 0.01f,
    .fog_start = 10.0f, .environment_intensity = 1.0f};

void ldk_scene_diagnostic_handler_set(
    LDKSceneDiagnosticFn handler, void *user)
{
  s_scene_diagnostic_handler = handler;
  s_scene_diagnostic_user = user;
}

void ldk_scene_properties_defaults(LDKSceneProperties *properties)
{
  if (!properties)
  {
    return;
  }

  properties->ambient_sky_color = 0xc4dcffffu;
  properties->ambient_ground_color = 0x786c60ffu;
  properties->ambient_intensity = 0.3f;
  memset(&properties->environment_map, 0, sizeof(properties->environment_map));
  properties->environment_intensity = 1.0f;
  properties->fog_enabled = false;
  properties->fog_color = 0xb0c4d8ffu;
  properties->fog_density = 0.01f;
  properties->fog_start = 10.0f;
  properties->script_count = 0;
  memset(properties->scripts, 0, sizeof(properties->scripts));
  properties->script_value_count = 0;
  memset(properties->script_values, 0, sizeof(properties->script_values));
}

const LDKSceneProperties *ldk_scene_properties_get(void)
{
  return &s_scene_properties;
}

static bool s_scene_script_value_valid(const LDKSceneScriptValue *value, u32 count)
{
  if (!value || value->script_index >= count || !value->variable_id ||
      !memchr(value->value, 0, sizeof(value->value))) return false;
  if (value->type == LDK_FIELD_ENTITY) return !value->value[0];
  LDKFunctionValue parsed;
  if (ldk_script_type_is_asset(value->type))
  {
    LDKAssetPath path;
    return !value->value[0] || ldk_asset_path_set(&path, value->value);
  }
  return ldk_script_literal_default(value->type) &&
      ldk_script_literal_parse(value->type, value->value, &parsed);
}

bool ldk_scene_properties_set(const LDKSceneProperties *properties)
{
  if (!properties || !isfinite(properties->ambient_intensity) ||
      properties->ambient_intensity < 0.0f ||
      !isfinite(properties->environment_intensity) ||
      properties->environment_intensity < 0.0f ||
      !isfinite(properties->fog_density) || properties->fog_density < 0.0f ||
      !isfinite(properties->fog_start) || properties->fog_start < 0.0f)
  {
    return false;
  }

  if (properties->script_count > LDK_SCENE_SCRIPT_CAPACITY) return false;
  LDKSceneProperties normalized = *properties;
  memset(&normalized.environment_map, 0, sizeof(normalized.environment_map));
  const LDKAssetPath *environment = &properties->environment_map;
  if (environment->length &&
      (environment->length > LDK_ASSET_PATH_MAX_LENGTH ||
          environment->buf[environment->length] != 0 ||
          memchr(environment->buf, 0, environment->length) ||
          !ldk_asset_path_set(&normalized.environment_map, environment->buf)))
  {
    return false;
  }
  memset(normalized.scripts, 0, sizeof(normalized.scripts));
  for (u32 i = 0; i < properties->script_count; ++i)
  {
    const LDKAssetPath *path = &properties->scripts[i];
    if (!path->length || path->length > LDK_ASSET_PATH_MAX_LENGTH ||
        path->buf[path->length] != 0 || memchr(path->buf, 0, path->length) ||
        !ldk_asset_path_set(&normalized.scripts[i], path->buf) ||
        normalized.scripts[i].length != path->length) return false;
    for (u32 j = 0; j < i; ++j)
      if (!strcmp(normalized.scripts[j].buf, normalized.scripts[i].buf)) return false;
  }
  if (properties->script_value_count > LDK_SCENE_SCRIPT_VALUE_CAPACITY) return false;
  for (u32 i = 0; i < properties->script_value_count; ++i)
  {
    const LDKSceneScriptValue *v = &properties->script_values[i];
    if (!s_scene_script_value_valid(v, properties->script_count)) return false;
    for (u32 j = 0; j < i; ++j)
      if (properties->script_values[j].script_index == v->script_index &&
          properties->script_values[j].variable_id == v->variable_id) return false;
  }
  s_scene_properties = normalized;
  return true;
}

const LDKSceneScriptValue *ldk_scene_script_value_get(u32 script_index, u32 variable_id)
{
  for (u32 i = 0; i < s_scene_properties.script_value_count; ++i)
  {
    const LDKSceneScriptValue *v = &s_scene_properties.script_values[i];
    if (v->script_index == script_index && v->variable_id == variable_id) return v;
  }
  return NULL;
}

bool ldk_scene_script_value_set(const LDKSceneScriptValue *value)
{
  if (!s_scene_script_value_valid(value, s_scene_properties.script_count)) return false;
  if (value->type == LDK_FIELD_ENTITY && !x_handle_is_null(value->entity) &&
      !ldk_ecs_entity_is_alive(value->entity)) return false;
  LDKSceneScriptValue copy = *value;
  const LDKSceneScriptValue *old = ldk_scene_script_value_get(copy.script_index, copy.variable_id);
  if (old)
  {
    s_scene_properties.script_values[old - s_scene_properties.script_values] = copy;
    return true;
  }
  if (s_scene_properties.script_value_count >= LDK_SCENE_SCRIPT_VALUE_CAPACITY) return false;
  s_scene_properties.script_values[s_scene_properties.script_value_count++] = copy;
  return true;
}

bool ldk_scene_script_value_remove(u32 script_index, u32 variable_id)
{
  const LDKSceneScriptValue *v = ldk_scene_script_value_get(script_index, variable_id);
  if (!v) return false;
  u32 i = (u32)(v - s_scene_properties.script_values);
  --s_scene_properties.script_value_count;
  memmove(&s_scene_properties.script_values[i], &s_scene_properties.script_values[i + 1u],
      (s_scene_properties.script_value_count - i) * sizeof(*v));
  return true;
}

bool ldk_scene_script_remove(u32 script_index)
{
  if (script_index >= s_scene_properties.script_count) return false;
  for (u32 i = 0; i < s_scene_properties.script_value_count;)
  {
    LDKSceneScriptValue *v = &s_scene_properties.script_values[i];
    if (v->script_index == script_index)
    {
      ldk_scene_script_value_remove(script_index, v->variable_id);
      continue;
    }
    if (v->script_index > script_index) --v->script_index;
    ++i;
  }
  --s_scene_properties.script_count;
  memmove(&s_scene_properties.scripts[script_index], &s_scene_properties.scripts[script_index + 1u],
      (s_scene_properties.script_count - script_index) * sizeof(LDKAssetPath));
  s_scene_properties.scripts[s_scene_properties.script_count] = (LDKAssetPath){0};
  return true;
}

void ldk_scene_properties_reset(void)
{
  ldk_scene_properties_defaults(&s_scene_properties);
}

void ldk_scene_result_clear(LDKSceneResult *result)
{
  if (!result)
  {
    return;
  }

  result->ok = true;
  result->error[0] = 0;
}

void ldk_scene_result_set_error(
    LDKSceneResult *result, const char *error)
{
  const char *message = error && error[0] ? error : "unspecified scene error";

  if (result)
  {
    result->ok = false;
    snprintf(result->error, sizeof(result->error), "%s", message);
  }

  /* Diagnostics must not depend on callers inspecting LDKSceneResult. The
   * editor observer mirrors the message to its Console; the logger also
   * writes it to the process console and configured log file. */
  ldk_log_error("[Scene] %s\n", message);
  if (s_scene_diagnostic_handler)
  {
    s_scene_diagnostic_handler(message, s_scene_diagnostic_user);
  }
}

u32 ldk_scene_component_meta_runtime_type(const LDKComponentMeta *meta)
{
  if (!meta)
  {
    return 0u;
  }

  /*
   * Comet-generated metadata can use hashed component ids, while the ECS uses
   * the built-in component ids below. Normalize known built-ins by name.
   */
  if (meta->name)
  {
    if (strcmp(meta->name, "LDKTransform") == 0)
    {
      return LDK_COMPONENT_TYPE_TRANSFORM;
    }

    if (strcmp(meta->name, "LDKCamera") == 0)
    {
      return LDK_COMPONENT_TYPE_CAMERA;
    }

    if (strcmp(meta->name, "LDKPointLight") == 0)
    {
      return LDK_COMPONENT_TYPE_POINT_LIGHT;
    }

    if (strcmp(meta->name, "LDKSpotLight") == 0)
    {
      return LDK_COMPONENT_TYPE_SPOT_LIGHT;
    }

    if (strcmp(meta->name, "LDKDirectionalLight") == 0)
    {
      return LDK_COMPONENT_TYPE_DIRECTIONAL_LIGHT;
    }

    if (strcmp(meta->name, "LDKInstancedMeshSource") == 0)
    {
      return LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE;
    }

    if (strcmp(meta->name, "LDKMeshSource") == 0)
    {
      return LDK_COMPONENT_TYPE_MESH_SOURCE;
    }

    if (strcmp(meta->name, "LDKLineComponent") == 0)
    {
      return LDK_COMPONENT_TYPE_LINE;
    }

    if (strcmp(meta->name, "LDKTrailComponent") == 0)
    {
      return LDK_COMPONENT_TYPE_TRAIL;
    }

    if (strcmp(meta->name, "LDKMaterialInstance") == 0)
    {
      return LDK_COMPONENT_TYPE_MATERIAL_INSTANCE;
    }

    if (strcmp(meta->name, "LDKParticleEmitter") == 0)
    {
      return LDK_COMPONENT_TYPE_PARTICLE_EMITTER;
    }

    if (strcmp(meta->name, "LDKPostProcessing") == 0)
    {
      return LDK_COMPONENT_TYPE_POST_PROCESSING;
    }

    if (strcmp(meta->name, "LDKText3DComponent") == 0)
    {
      return LDK_COMPONENT_TYPE_TEXT3D;
    }

    if (strcmp(meta->name, "LDKAudioSource") == 0)
    {
      return LDK_COMPONENT_TYPE_AUDIO_SOURCE;
    }

    if (strcmp(meta->name, "LDKGrassInteractComponent") == 0)
    {
      return LDK_COMPONENT_TYPE_GRASS_INTERACT;
    }

    if (strcmp(meta->name, "LDKOcclusionRevealComponent") == 0)
    {
      return LDK_COMPONENT_TYPE_OCCLUSION_REVEAL;
    }

    if (strcmp(meta->name, "LDKTerrainComponent") == 0)
    {
      return LDK_COMPONENT_TYPE_TERRAIN;
    }

    if (strcmp(meta->name, "LDKTerrainFollowerComponent") == 0)
    {
      return LDK_COMPONENT_TYPE_TERRAIN_FOLLOWER;
    }

    if (strcmp(meta->name, "LDKSpringArmComponent") == 0)
    {
      return LDK_COMPONENT_TYPE_SPRING_ARM;
    }

    if (strcmp(meta->name, "LDKCreatureComponent") == 0)
    {
      return LDK_COMPONENT_TYPE_CREATURE;
    }

    if (strcmp(meta->name, "LDKCreatureLimbComponent") == 0)
    {
      return LDK_COMPONENT_TYPE_CREATURE_LIMB;
    }

    if (strcmp(meta->name, "LDKCreatureChainComponent") == 0)
    {
      return LDK_COMPONENT_TYPE_CREATURE_CHAIN;
    }

    if (strcmp(meta->name, "LDKCreatureChainNodeComponent") == 0)
    {
      return LDK_COMPONENT_TYPE_CREATURE_CHAIN_NODE;
    }

    if (strcmp(meta->name, "LDKCreatureSocketComponent") == 0)
    {
      return LDK_COMPONENT_TYPE_CREATURE_SOCKET;
    }

    if (strcmp(meta->name, "LDKCharacterMovement") == 0)
    {
      return LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT;
    }

    if (strcmp(meta->name, "LDKCharacterController") == 0)
    {
      return LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER;
    }

    if (strcmp(meta->name, "LDKCollider") == 0)
    {
      return LDK_COMPONENT_TYPE_COLLIDER;
    }

    if (strcmp(meta->name, "LDKKeyFrameAnimationSource") == 0)
    {
      return LDK_COMPONENT_TYPE_KEYFRAME_ANIMATION_SOURCE;
    }
  }

  return meta->type;
}

const LDKComponentMeta *ldk_scene_component_meta_find_by_type(
    LDKGame *game, u32 component_type)
{
  u32 i;
  u32 count;

  if (!game || !game->metadata_count || !game->metadata_get)
  {
    return NULL;
  }

  count = game->metadata_count();

  for (i = 0; i < count; i++)
  {
    const LDKComponentMeta *meta = game->metadata_get(i);

    if (ldk_scene_component_meta_runtime_type(meta) == component_type)
    {
      return meta;
    }
  }

  return NULL;
}

const LDKComponentFieldMeta *ldk_scene_component_field_find(
    const LDKComponentMeta *meta, const char *field_name)
{
  u32 i;

  if (!meta || !field_name)
  {
    return NULL;
  }

  for (i = 0; i < meta->field_count; i++)
  {
    const LDKComponentFieldMeta *field = &meta->fields[i];

    if (field->name && strcmp(field->name, field_name) == 0)
    {
      return field;
    }
  }

  return NULL;
}

bool ldk_scene_component_field_is_serializable(
    const LDKComponentMeta *meta, const LDKComponentFieldMeta *field)
{
  if (!meta || !field)
  {
    return false;
  }

  if (field->flags & LDK_FIELD_FLAG_RUNTIME)
  {
    return false;
  }

  /*
   * Transform hierarchy/cache fields are runtime graph state. Parenting is
   * serialized as the scene-level "parent:" field instead.
   */
  if (meta->name && strcmp(meta->name, "LDKTransform") == 0)
  {
    if (strcmp(field->name, "parent") == 0 ||
        strcmp(field->name, "first_child") == 0 ||
        strcmp(field->name, "next_sibling") == 0 ||
        strcmp(field->name, "prev_sibling") == 0 ||
        strcmp(field->name, "world_matrix") == 0 ||
        strcmp(field->name, "flags") == 0)
    {
      return false;
    }
  }

  if (meta->name && strcmp(meta->name, "LDKMeshSource") == 0)
  {
    if (strcmp(field->name, "material") == 0 ||
        strcmp(field->name, "material_asset") == 0 ||
        strcmp(field->name, "material_revision") == 0 ||
        strcmp(field->name, "renderer_mesh") == 0 ||
        strcmp(field->name, "renderer_material") == 0 ||
        strcmp(field->name, "renderer_texture") == 0 ||
        strcmp(field->name, "renderer") == 0 ||
        strcmp(field->name, "dirty") == 0 ||
        strcmp(field->name, "material_dirty") == 0 ||
        strcmp(field->name, "additional_materials") == 0 ||
        strcmp(field->name, "material_count") == 0)
    {
      return false;
    }
  }

  if (field->type == LDK_FIELD_RESOURCE_MESH)
  {
    return false;
  }

  return true;
}

static bool s_map_reserve(LDKSceneEntityMap *map, u32 min_capacity)
{
  LDKSceneEntityMapEntry *entries;
  u32 capacity;

  if (!map)
  {
    return false;
  }

  if (map->capacity >= min_capacity)
  {
    return true;
  }

  capacity = map->capacity ? map->capacity * 2u : 64u;
  while (capacity < min_capacity)
  {
    capacity *= 2u;
  }

  entries = (LDKSceneEntityMapEntry *)realloc(
      map->entries, sizeof(LDKSceneEntityMapEntry) * (size_t)capacity);

  if (!entries)
  {
    return false;
  }

  map->entries = entries;
  map->capacity = capacity;
  return true;
}

static void s_map_free(LDKSceneEntityMap *map)
{
  if (!map)
  {
    return;
  }

  free(map->entries);
  memset(map, 0, sizeof(*map));
}

static bool s_map_push(
    LDKSceneEntityMap *map, LDKEntity entity, i32 scene_id)
{
  if (!s_map_reserve(map, map->count + 1u))
  {
    return false;
  }

  map->entries[map->count].entity = entity;
  map->entries[map->count].scene_id = scene_id;
  map->count += 1u;
  return true;
}

static bool s_map_find_entity_by_id(
    const LDKSceneEntityMap *map, i32 scene_id, LDKEntity *out_entity)
{
  u32 i;

  if (!map || !out_entity)
  {
    return false;
  }

  for (i = 0; i < map->count; i++)
  {
    if (map->entries[i].scene_id == scene_id)
    {
      *out_entity = map->entries[i].entity;
      return true;
    }
  }

  return false;
}

static bool s_pending_parent_reserve(
    LDKScenePendingParentList *list, u32 min_capacity)
{
  LDKScenePendingParent *entries;
  u32 capacity;

  if (!list)
  {
    return false;
  }

  if (list->capacity >= min_capacity)
  {
    return true;
  }

  capacity = list->capacity ? list->capacity * 2u : 64u;
  while (capacity < min_capacity)
  {
    capacity *= 2u;
  }

  entries = (LDKScenePendingParent *)realloc(
      list->entries, sizeof(LDKScenePendingParent) * (size_t)capacity);

  if (!entries)
  {
    return false;
  }

  list->entries = entries;
  list->capacity = capacity;
  return true;
}

static bool s_pending_parent_push(
    LDKScenePendingParentList *list, LDKEntity entity, i32 parent_id)
{
  if (!s_pending_parent_reserve(list, list->count + 1u))
  {
    return false;
  }

  list->entries[list->count].entity = entity;
  list->entries[list->count].parent_id = parent_id;
  list->count += 1u;
  return true;
}

static void s_pending_parent_free(LDKScenePendingParentList *list)
{
  if (!list)
  {
    return;
  }

  free(list->entries);
  memset(list, 0, sizeof(*list));
}

static void s_result_error(LDKSceneResult *result, const char *error)
{
  ldk_scene_result_set_error(result, error);
}

static void s_recoverable_error(const char *error)
{
  ldk_scene_result_set_error(NULL, error);
}

static void s_recoverable_error_format(
    const char *format, const char *first, const char *second)
{
  char message[256];
  snprintf(message, sizeof(message), format,
      first ? first : "", second ? second : "");
  s_recoverable_error(message);
}

static const char *s_mesh_primitive_asset_reference(
    LDKMeshPrimitive primitive)
{
  static const char *references[LDK_MESH_PRIMITIVE_COUNT] =
  {
    "builtin:mesh/cube",
    "builtin:mesh/cone",
    "builtin:mesh/sphere",
    "builtin:mesh/capsule",
    "builtin:mesh/plane",
    "builtin:mesh/quad",
  };

  if ((u32)primitive >= LDK_MESH_PRIMITIVE_COUNT)
  {
    return NULL;
  }

  return references[primitive];
}

static bool s_mesh_primitive_from_asset_reference(
    const char *reference, LDKMeshPrimitive *out_primitive)
{
  u32 i;

  if (!reference)
  {
    return false;
  }

  for (i = 0; i < LDK_MESH_PRIMITIVE_COUNT; i++)
  {
    if (strcmp(reference,
            s_mesh_primitive_asset_reference((LDKMeshPrimitive)i)) != 0)
    {
      continue;
    }

    if (out_primitive)
    {
      *out_primitive = (LDKMeshPrimitive)i;
    }

    return true;
  }

  return false;
}

static const TMLNode *s_node_find_child(
    const TMLDocument *doc, const TMLNode *node, const char *name)
{
  return tml_node_find_child(doc, node, name);
}

static const TMLEntry *s_node_find_entry(
    const TMLDocument *doc, const TMLNode *node, const char *name)
{
  return tml_node_find_entry(doc, node, name);
}

static bool s_entry_get_i32(const TMLEntry *entry, i32 *out_value)
{
  i64 value;

  if (!entry || !out_value)
  {
    return false;
  }

  if (!tml_entry_get_i64(entry, &value))
  {
    return false;
  }

  *out_value = (i32)value;
  return true;
}

static bool s_node_get_i32(const TMLDocument *doc, const TMLNode *node,
    const char *name, i32 *out_value)
{
  const TMLEntry *entry = s_node_find_entry(doc, node, name);
  return s_entry_get_i32(entry, out_value);
}

static bool s_node_get_u32(const TMLDocument *doc, const TMLNode *node,
    const char *name, u32 *out_value)
{
  const TMLEntry *entry;
  i64 value;

  if (!out_value)
  {
    return false;
  }

  entry = s_node_find_entry(doc, node, name);
  if (!entry || !tml_entry_get_i64(entry, &value) || value < 0 ||
      (u64)value > UINT32_MAX)
  {
    return false;
  }

  *out_value = (u32)value;
  return true;
}

static bool s_entry_get_float(const TMLEntry *entry, float *out_value)
{
  f64 value;

  if (!entry || !out_value)
  {
    return false;
  }

  if (entry->type == TML_VALUE_F64)
  {
    if (!tml_entry_get_f64(entry, &value))
    {
      return false;
    }
  }
  else if (entry->type == TML_VALUE_I64)
  {
    i64 integer;
    if (!tml_entry_get_i64(entry, &integer))
    {
      return false;
    }
    value = (f64)integer;
  }
  else
  {
    return false;
  }

  *out_value = (float)value;
  return isfinite(*out_value);
}

static bool s_read_scene_properties(const TMLDocument *doc,
    const TMLNode *scene, LDKSceneProperties *out_properties,
    LDKSceneResult *result)
{
  const TMLNode *node;
  const TMLEntry *entry;

  if (!doc || !scene || !out_properties)
  {
    s_result_error(result, "invalid scene properties arguments");
    return false;
  }

  ldk_scene_properties_defaults(out_properties);
  node = s_node_find_child(doc, scene, "properties");
  if (!node)
  {
    return true;
  }

  /* Legacy scenes contain one optional script; new scenes use an ordered list. */
  entry = s_node_find_entry(doc, node, "script");
  const TMLNode *scripts = s_node_find_child(doc, node, "scripts");
  if (scripts && (entry || scripts->child_count > LDK_SCENE_SCRIPT_CAPACITY))
  {
    s_result_error(result, "invalid scene scripts list");
    return false;
  }
  u32 count = scripts ? scripts->child_count : entry ? 1u : 0u;
  for (u32 i = 0; i < count; ++i)
  {
    const TMLNode *item = scripts ? tml_node_child_at(doc, scripts, i) : node;
    TMLString script;
    if (!item || !tml_node_get_string(doc, item, scripts ? "path" : "script", &script) ||
        script.size > LDK_ASSET_PATH_MAX_LENGTH || memchr(script.data, 0, script.size) ||
        (scripts && !script.size))
    {
      s_result_error(result, "invalid scene script reference");
      return false;
    }
    if (!script.size) continue;
    char path[LDK_ASSET_PATH_MAX_LENGTH + 1u];
    memcpy(path, script.data, script.size);
    path[script.size] = 0;
    if (!ldk_asset_path_set(&out_properties->scripts[i], path))
    {
      s_result_error(result, "invalid scene script reference");
      return false;
    }
    for (u32 j = 0; j < i; ++j)
      if (!strcmp(out_properties->scripts[j].buf, out_properties->scripts[i].buf))
      {
        s_result_error(result, "duplicate scene script reference");
        return false;
      }
    ++out_properties->script_count;
  }

  entry = s_node_find_entry(doc, node, "ambient_sky_color");
  if (entry && !s_node_get_u32(
          doc, node, "ambient_sky_color", &out_properties->ambient_sky_color))
  {
    s_result_error(result, "invalid scene ambient sky color");
    return false;
  }

  entry = s_node_find_entry(doc, node, "ambient_ground_color");
  if (entry && !s_node_get_u32(doc, node, "ambient_ground_color",
          &out_properties->ambient_ground_color))
  {
    s_result_error(result, "invalid scene ambient ground color");
    return false;
  }

  entry = s_node_find_entry(doc, node, "ambient_intensity");
  if (entry && (!s_entry_get_float(entry, &out_properties->ambient_intensity) ||
                   out_properties->ambient_intensity < 0.0f))
  {
    s_result_error(result, "invalid scene ambient intensity");
    return false;
  }

  entry = s_node_find_entry(doc, node, "environment_map");
  if (entry)
  {
    TMLString reference;
    if (!tml_node_get_string(doc, node, "environment_map", &reference) ||
        reference.size > LDK_ASSET_PATH_MAX_LENGTH ||
        memchr(reference.data, 0, reference.size))
    {
      s_result_error(result, "invalid scene environment map");
      return false;
    }
    char path[LDK_ASSET_PATH_MAX_LENGTH + 1u];
    memcpy(path, reference.data, reference.size);
    path[reference.size] = 0;
    if (reference.size && !ldk_asset_path_set(&out_properties->environment_map, path))
    {
      s_result_error(result, "invalid scene environment map");
      return false;
    }
  }
  entry = s_node_find_entry(doc, node, "environment_intensity");
  if (entry && (!s_entry_get_float(entry, &out_properties->environment_intensity) ||
                   !isfinite(out_properties->environment_intensity) ||
                   out_properties->environment_intensity < 0.0f))
  {
    s_result_error(result, "invalid scene environment intensity");
    return false;
  }

  entry = s_node_find_entry(doc, node, "fog_enabled");
  u8 fog_enabled = 0;
  if (entry && !tml_entry_get_bool(entry, &fog_enabled))
  {
    s_result_error(result, "invalid scene fog enabled");
    return false;
  }
  if (entry)
  {
    out_properties->fog_enabled = fog_enabled != 0;
  }

  entry = s_node_find_entry(doc, node, "fog_color");
  if (entry && !s_node_get_u32(doc, node, "fog_color", &out_properties->fog_color))
  {
    s_result_error(result, "invalid scene fog color");
    return false;
  }

  entry = s_node_find_entry(doc, node, "fog_density");
  if (entry && (!s_entry_get_float(entry, &out_properties->fog_density) ||
                   out_properties->fog_density < 0.0f))
  {
    s_result_error(result, "invalid scene fog density");
    return false;
  }

  entry = s_node_find_entry(doc, node, "fog_start");
  if (entry && (!s_entry_get_float(entry, &out_properties->fog_start) ||
                   out_properties->fog_start < 0.0f))
  {
    s_result_error(result, "invalid scene fog start");
    return false;
  }

  return true;
}

static bool s_read_scene_entity_reference(
    const LDKSceneEntityMap *map, const TMLEntry *entry,
    LDKEntity *out_entity)
{
  i32 scene_id;

  if (!entry || !out_entity || !s_entry_get_i32(entry, &scene_id))
  {
    return false;
  }

  if (scene_id == LDK_SCENE_NULL_ENTITY_ID)
  {
    *out_entity = x_handle_null();
    return true;
  }

  if (scene_id < 0)
  {
    return false;
  }

  return s_map_find_entity_by_id(map, scene_id, out_entity);
}

static bool s_read_scene_script_values(const TMLDocument *doc, const TMLNode *scene,
    const LDKSceneEntityMap *map, LDKSceneProperties *properties, LDKSceneResult *result)
{
  const TMLNode *node = s_node_find_child(doc, scene, "properties");
  const TMLNode *scripts = node ? s_node_find_child(doc, node, "scripts") : NULL;
  if (!scripts) return true;
  for (u32 i = 0; i < scripts->child_count; ++i)
  {
    const TMLNode *item = tml_node_child_at(doc, scripts, i);
    const TMLNode *values = item ? s_node_find_child(doc, item, "variables") : NULL;
    if (!values) continue;
    for (u32 j = 0; j < values->child_count; ++j)
    {
      const TMLNode *entry = tml_node_child_at(doc, values, j);
      LDKSceneScriptValue v = {.script_index = i, .entity = x_handle_null()};
      if (!entry || properties->script_value_count >= LDK_SCENE_SCRIPT_VALUE_CAPACITY ||
          !s_node_get_u32(doc, entry, "id", &v.variable_id) ||
          !s_node_get_u32(doc, entry, "type", &v.type)) goto invalid;
      if (v.type == LDK_FIELD_ENTITY)
      {
        const TMLEntry *ref = s_node_find_entry(doc, entry, "entity");
        if (!s_read_scene_entity_reference(map, ref, &v.entity)) goto invalid;
      }
      else
      {
        TMLString text;
        if (!tml_node_get_string(doc, entry, "value", &text) ||
            text.size >= sizeof(v.value) || memchr(text.data, 0, text.size)) goto invalid;
        memcpy(v.value, text.data, text.size);
      }
      if (!s_scene_script_value_valid(&v, properties->script_count)) goto invalid;
      for (u32 k = 0; k < properties->script_value_count; ++k)
        if (properties->script_values[k].script_index == i &&
            properties->script_values[k].variable_id == v.variable_id) goto invalid;
      properties->script_values[properties->script_value_count++] = v;
    }
  }
  return true;
invalid:
  s_result_error(result, "invalid scene script variable override");
  return false;
}

static void s_result_error_format(LDKSceneResult *result,
    const char *format, const char *first, const char *second)
{
  char message[256];
  snprintf(message, sizeof(message), format,
      first ? first : "", second ? second : "");
  ldk_scene_result_set_error(result, message);
}

static LDKMaterialIOContext s_material_io_context(void);

static bool s_apply_field_value(const TMLDocument *doc,
    const TMLEntry *entry, const LDKSceneEntityMap *entity_map,
    const LDKComponentFieldMeta *field, void *component)
{
  u8 *base;
  void *ptr;

  if (!entry || !field || !component)
  {
    return false;
  }

#ifdef LDK_EDITOR
  if (entry->type == TML_VALUE_STRING &&
      field->type >= LDK_FIELD_ASSET_MESH &&
      (field->type <= LDK_FIELD_ASSET_SKYBOX ||
       field->type == LDK_FIELD_ASSET_AUDIO ||
       field->type == LDK_FIELD_ASSET_KEYFRAME_ANIMATION ||
       field->type == LDK_FIELD_ASSET_TEXTURE_ATLAS ||
       field->type == LDK_FIELD_ASSET_PREFAB))
  {
    TMLString reference;
    if (tml_entry_get_string(entry, &reference) &&
        reference.size && reference.size <= LDK_ASSET_PATH_MAX_LENGTH &&
        !memchr(reference.data, 0, reference.size))
    {
      char text[LDK_ASSET_PATH_MAX_LENGTH + 1u] = {0};
      memcpy(text, reference.data, reference.size);
      LDKMeshPrimitive primitive;
      bool builtin_mesh = field->type == LDK_FIELD_ASSET_MESH &&
          s_mesh_primitive_from_asset_reference(text, &primitive);
      if (!ldk_asset_reference_is_guid(text) && !builtin_mesh &&
          strncmp(text, "@primitive:", 11) != 0)
        ldk_log_error("[Asset Registry] Direct path in %s: '%s'. "
            "Valid legacy reference; prefer GUID.\n", field->name, text);
    }
  }
#endif

  base = (u8 *)component;
  ptr = base + field->offset;

  /* Legacy scenes may serialize unassigned assets as an empty string. */
  if (entry->type == TML_VALUE_STRING)
  {
    TMLString reference;
    if (tml_entry_get_string(entry, &reference) && reference.size == 0)
    {
      switch (field->type)
      {
      case LDK_FIELD_ASSET_MESH:
        *(LDKAssetMesh *)ptr = ldk_asset_mesh_null();
        return true;
      case LDK_FIELD_ASSET_FONT:
        *(LDKAssetFont *)ptr = ldk_asset_font_null();
        return true;
      case LDK_FIELD_ASSET_TEXTURE_ATLAS:
        *(LDKAssetTextureAtlas *)ptr = ldk_asset_texture_atlas_null();
        return true;
      case LDK_FIELD_ASSET_IMAGE:
        *(LDKAssetImage *)ptr = ldk_asset_image_null();
        return true;
      case LDK_FIELD_ASSET_PREFAB:
        *(LDKAssetPrefab *)ptr = ldk_asset_prefab_null();
        return true;
      case LDK_FIELD_ASSET_MATERIAL:
        *(LDKAssetMaterial *)ptr = ldk_asset_material_null();
        return true;
      case LDK_FIELD_ASSET_SKYBOX:
        *(LDKAssetSkybox *)ptr = ldk_asset_skybox_null();
        return true;
      case LDK_FIELD_ASSET_AUDIO:
        *(LDKAssetAudio *)ptr = ldk_asset_audio_null();
        return true;
      case LDK_FIELD_ASSET_KEYFRAME_ANIMATION:
        *(LDKAssetKeyframeAnimation *)ptr = ldk_asset_keyframe_animation_null();
        return true;
      default:
        break;
      }
    }
  }

  switch (field->type)
  {
  case LDK_FIELD_BOOL:
  case LDK_FIELD_ENUM:
  case LDK_FIELD_I32:
  case LDK_FIELD_U32:
  case LDK_FIELD_U64:
  case LDK_FIELD_FLOAT:
  case LDK_FIELD_STRING:
  case LDK_FIELD_VEC2:
  case LDK_FIELD_VEC3:
  case LDK_FIELD_VEC4:
  case LDK_FIELD_QUAT:
  case LDK_FIELD_MAT4:
    return ldki_tml_value_read(doc, entry, field->type, field->enum_meta, ptr, false);

  case LDK_FIELD_ENTITY:
  {
    LDKEntity value;

    if (!s_read_scene_entity_reference(entity_map, entry, &value))
    {
      return false;
    }

    *(LDKEntity *)ptr = value;
  }
  break;

  case LDK_FIELD_ASSET_MESH:
  {
    if (entry->type == TML_VALUE_I64)
    {
      i32 asset_id;

      if (!s_entry_get_i32(entry, &asset_id) || asset_id != -1)
      {
        return false;
      }

      *(LDKAssetMesh *)ptr = ldk_asset_mesh_null();
      break;
    }

    if (entry->type == TML_VALUE_STRING)
    {
      TMLString reference;
      char reference_path[LDK_ASSET_PATH_MAX_LENGTH + 1u] = {0};
      LDKMeshPrimitive primitive;
      LDKAssetManager *asset_manager;
      LDKAssetMesh asset;

      if (!tml_entry_get_string(entry, &reference) || !reference.size ||
          reference.size >= sizeof(reference_path) ||
          memchr(reference.data, 0, reference.size))
      {
        return false;
      }

      memcpy(reference_path, reference.data, reference.size);
      asset_manager = (LDKAssetManager *)ldk_module_get(
          LDK_MODULE_ASSET_MANAGER);
      if (!asset_manager)
      {
        return false;
      }

      if (s_mesh_primitive_from_asset_reference(reference_path, &primitive))
      {
        asset = ldk_mesh_primitive_asset_get(asset_manager, primitive);
      }
      else
      {
        LDKAssetPath asset_path;
        LDKMeshAssetResult mesh_result;

        if (!ldk_asset_path_set(&asset_path, reference_path))
        {
          return false;
        }

        asset = ldk_asset_manager_mesh_load_shared(
            asset_manager, asset_path.buf, &mesh_result);
      }

      if (x_handle_is_null(asset.h))
      {
        s_recoverable_error_format(
            "asset reference could not be loaded for field %s: %s; using null",
            field->name, reference_path);
      }

      *(LDKAssetMesh *)ptr = asset;
      break;
    }

    return false;
  }

  case LDK_FIELD_ASSET_FONT:
  {
    if (entry->type == TML_VALUE_I64)
    {
      i32 asset_id;
      if (!s_entry_get_i32(entry, &asset_id) || asset_id != -1)
      {
        return false;
      }
      *(LDKAssetFont *)ptr = ldk_asset_font_null();
      break;
    }

    if (entry->type == TML_VALUE_STRING)
    {
      TMLString reference;
      char reference_path[LDK_ASSET_PATH_MAX_LENGTH + 1u] = {0};
      LDKAssetManager *asset_manager;
      LDKAssetFont asset;

      if (!tml_entry_get_string(entry, &reference) || !reference.size ||
          reference.size >= sizeof(reference_path) ||
          memchr(reference.data, 0, reference.size))
      {
        return false;
      }
      memcpy(reference_path, reference.data, reference.size);
      LDKAssetPath asset_path;
      if (!ldk_asset_path_set(&asset_path, reference_path)) return false;
      asset_manager = (LDKAssetManager *)ldk_module_get(
          LDK_MODULE_ASSET_MANAGER);
      if (!asset_manager)
      {
        return false;
      }
      asset = ldk_asset_manager_font_load_shared(
          asset_manager, reference_path);
      if (x_handle_is_null(asset.h))
      {
        s_recoverable_error_format(
            "asset reference could not be loaded for field %s: %s; using null",
            field->name, reference_path);
      }
      *(LDKAssetFont *)ptr = asset;
      break;
    }
    return false;
  }

  case LDK_FIELD_ASSET_TEXTURE_ATLAS:
  {
    i64 empty;
    TMLString reference;
    char path[LDK_ASSET_PATH_MAX_LENGTH + 1u];
    LDKAssetManager *assets;
    LDKAssetTextureAtlas atlas;
    if (tml_entry_get_i64(entry, &empty))
    {
      if (empty != -1) return false;
      *(LDKAssetTextureAtlas *)ptr = ldk_asset_texture_atlas_null();
      break;
    }
    if (!tml_entry_get_string(entry, &reference) || !reference.size ||
        reference.size > LDK_ASSET_PATH_MAX_LENGTH ||
        memchr(reference.data, 0, reference.size)) return false;
    memcpy(path, reference.data, reference.size);
    path[reference.size] = 0;
    LDKAssetPath asset_path;
    if (!ldk_asset_path_set(&asset_path, path)) return false;
    assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    if (!assets) return false;
    atlas = ldk_asset_manager_texture_atlas_load_shared(assets, path);
    if (x_handle_is_null(atlas.h))
    {
      s_recoverable_error_format(
          "asset reference could not be loaded for field %s: %s; using null",
          field->name, path);
    }
    *(LDKAssetTextureAtlas *)ptr = atlas;
  }
  break;

  case LDK_FIELD_ASSET_IMAGE:
  {
    if (entry->type == TML_VALUE_I64)
    {
      i32 asset_id;
      if (!s_entry_get_i32(entry, &asset_id) || asset_id != -1)
        return false;
      *(LDKAssetImage *)ptr = ldk_asset_image_null();
      break;
    }

    if (entry->type == TML_VALUE_STRING)
    {
      TMLString reference;
      char reference_path[LDK_ASSET_PATH_MAX_LENGTH + 1u] = {0};
      LDKAssetManager *asset_manager;
      LDKAssetImage asset;
      if (!tml_entry_get_string(entry, &reference) || !reference.size ||
          reference.size >= sizeof(reference_path) ||
          memchr(reference.data, 0, reference.size))
        return false;
      memcpy(reference_path, reference.data, reference.size);
      LDKAssetPath asset_path;
      if (!ldk_asset_path_set(&asset_path, reference_path)) return false;
      asset_manager = (LDKAssetManager *)ldk_module_get(
          LDK_MODULE_ASSET_MANAGER);
      if (!asset_manager)
        return false;
      asset = ldk_asset_manager_image_load_shared(asset_manager, reference_path);
      if (x_handle_is_null(asset.h))
      {
        s_recoverable_error_format(
            "asset reference could not be loaded for field %s: %s; using null",
            field->name, reference_path);
      }
      *(LDKAssetImage *)ptr = asset;
      break;
    }
    return false;
  }

  case LDK_FIELD_ASSET_PREFAB:
  {
    i64 empty;
    TMLString reference;
    char path[LDK_ASSET_PATH_MAX_LENGTH + 1u];
    LDKAssetManager *assets;
    LDKAssetPrefab prefab;
    if (tml_entry_get_i64(entry, &empty))
    {
      if (empty != -1) return false;
      *(LDKAssetPrefab *)ptr = ldk_asset_prefab_null();
      break;
    }
    if (!tml_entry_get_string(entry, &reference) || !reference.size ||
        reference.size > LDK_ASSET_PATH_MAX_LENGTH ||
        memchr(reference.data, 0, reference.size)) return false;
    memcpy(path, reference.data, reference.size);
    path[reference.size] = 0;
    LDKAssetPath asset_path;
    if (!ldk_asset_path_set(&asset_path, path)) return false;
    assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    if (!assets) return false;
    prefab = ldk_asset_manager_prefab_load_shared(assets, path);
    if (x_handle_is_null(prefab.h))
    {
      s_recoverable_error_format(
          "asset reference could not be loaded for field %s: %s; using null",
          field->name, path);
    }
    *(LDKAssetPrefab *)ptr = prefab;
  }
  break;

  case LDK_FIELD_ASSET_MATERIAL:
  {
    if (entry->type == TML_VALUE_I64)
    {
      i32 asset_id;

      if (!s_entry_get_i32(entry, &asset_id) || asset_id != -1)
      {
        return false;
      }

      *(LDKAssetMaterial *)ptr = ldk_asset_material_null();
      break;
    }

    if (entry->type == TML_VALUE_STRING)
    {
      TMLString reference;
      char reference_path[LDK_ASSET_PATH_MAX_LENGTH + 1u] = {0};
      LDKAssetPath asset_path;
      LDKMaterialIOContext context;
      LDKMaterialIOResult material_result;
      LDKAssetMaterial asset;

      if (!tml_entry_get_string(entry, &reference) || !reference.size ||
          reference.size >= sizeof(reference_path) ||
          memchr(reference.data, 0, reference.size))
      {
        return false;
      }

      memcpy(reference_path, reference.data, reference.size);
      if (!ldk_asset_path_set(&asset_path, reference_path))
      {
        return false;
      }

      context = s_material_io_context();
      if (!context.assets)
      {
        return false;
      }

      asset = ldk_asset_manager_material_load_shared(
          &context, asset_path.buf, &material_result);
      if (x_handle_is_null(asset.h))
      {
        s_recoverable_error_format(
            "asset reference could not be loaded for field %s: %s; using null",
            field->name, reference_path);
      }

      *(LDKAssetMaterial *)ptr = asset;
      break;
    }

    return false;
  }

  case LDK_FIELD_ASSET_SKYBOX:
  {
    if (entry->type == TML_VALUE_I64)
    {
      i32 asset_id;

      if (!s_entry_get_i32(entry, &asset_id) || asset_id != -1)
      {
        return false;
      }

      *(LDKAssetSkybox *)ptr = ldk_asset_skybox_null();
      break;
    }

    if (entry->type == TML_VALUE_STRING)
    {
      TMLString reference;
      char reference_path[LDK_ASSET_PATH_MAX_LENGTH + 1u] = {0};
      LDKAssetPath asset_path;
      LDKSkyboxIOContext context = {0};
      LDKSkyboxIOResult skybox_result;
      LDKAssetSkybox asset;

      if (!tml_entry_get_string(entry, &reference) || !reference.size ||
          reference.size >= sizeof(reference_path) ||
          memchr(reference.data, 0, reference.size))
      {
        return false;
      }

      memcpy(reference_path, reference.data, reference.size);
      if (!ldk_asset_path_set(&asset_path, reference_path))
      {
        return false;
      }

      context.assets = (LDKAssetManager *)ldk_module_get(
          LDK_MODULE_ASSET_MANAGER);
      if (!context.assets)
      {
        return false;
      }

      asset = ldk_asset_manager_skybox_load_shared(
          &context, asset_path.buf, &skybox_result);
      if (x_handle_is_null(asset.h))
      {
        s_recoverable_error_format(
            "asset reference could not be loaded for field %s: %s; using null",
            field->name, reference_path);
      }

      *(LDKAssetSkybox *)ptr = asset;
      break;
    }

    return false;
  }

  case LDK_FIELD_ASSET_AUDIO:
  {
    if (entry->type == TML_VALUE_I64)
    {
      i32 asset_id;

      if (!s_entry_get_i32(entry, &asset_id) || asset_id != -1)
      {
        return false;
      }

      *(LDKAssetAudio *)ptr = ldk_asset_audio_null();
      break;
    }

    if (entry->type == TML_VALUE_STRING)
    {
      TMLString reference;
      char reference_path[LDK_ASSET_PATH_MAX_LENGTH + 1u] = {0};
      LDKAssetManager *asset_manager;
      LDKAssetAudio asset;

      if (!tml_entry_get_string(entry, &reference) || !reference.size ||
          reference.size >= sizeof(reference_path) ||
          memchr(reference.data, 0, reference.size))
      {
        return false;
      }

      memcpy(reference_path, reference.data, reference.size);
      LDKAssetPath asset_path;
      if (!ldk_asset_path_set(&asset_path, reference_path)) return false;
      asset_manager = (LDKAssetManager *)ldk_module_get(
          LDK_MODULE_ASSET_MANAGER);
      if (!asset_manager)
      {
        return false;
      }

      asset = ldk_asset_manager_audio_load_shared(
          asset_manager, reference_path);
      if (x_handle_is_null(asset.h))
      {
        s_recoverable_error_format(
            "asset reference could not be loaded for field %s: %s; using null",
            field->name, reference_path);
      }

      *(LDKAssetAudio *)ptr = asset;
      break;
    }

    return false;
  }

  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION:
  {
    i64 null_value;
    LDKAssetManager *assets;
    LDKAssetKeyframeAnimation animation;
    TMLString saved_path;
    char path[LDK_ASSET_PATH_MAX_LENGTH + 1u];

    *(LDKAssetKeyframeAnimation *)ptr = ldk_asset_keyframe_animation_null();
    if (tml_entry_get_i64(entry, &null_value))
    {
      return null_value == -1;
    }
    if (!tml_entry_get_string(entry, &saved_path) ||
        saved_path.size == 0 || saved_path.size > LDK_ASSET_PATH_MAX_LENGTH ||
        memchr(saved_path.data, 0, saved_path.size))
    {
      return false;
    }
    memcpy(path, saved_path.data, saved_path.size);
    path[saved_path.size] = 0;
    LDKAssetPath asset_path;
    if (!ldk_asset_path_set(&asset_path, path)) return false;
    assets = (LDKAssetManager *)ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    if (!assets)
    {
      return false;
    }
    animation = ldk_asset_manager_keyframe_animation_load_shared(assets, path);
    if (x_handle_is_null(animation.h))
    {
      s_recoverable_error_format(
          "asset reference could not be loaded for field %s: %s; using null",
          field->name, path);
    }
    *(LDKAssetKeyframeAnimation *)ptr = animation;
  }
  break;

  case LDK_FIELD_RESOURCE_MESH:
    return false;

  default:
    return false;
  }

  return true;
}

static bool s_read_entity_headers(const TMLDocument *doc,
    const TMLNode *entities_node, LDKSceneEntityMap *map,
    LDKScenePendingParentList *parents, LDKSceneResult *result)
{
  u32 i;

  for (i = 0; i < entities_node->child_count; i++)
  {
    const TMLNode *entity_node =
        tml_node_child_at(doc, entities_node, i);
    i32 scene_id = LDK_SCENE_NULL_ENTITY_ID;
    i32 parent_id = LDK_SCENE_NULL_ENTITY_ID;
    LDKEntity entity = x_handle_null();

    if (!entity_node)
    {
      continue;
    }

    if (!s_node_get_i32(doc, entity_node, "entity", &scene_id) ||
        scene_id < 0)
    {
      s_result_error(
          result, "entity is missing a valid non-negative scene id");
      return false;
    }

    if (s_map_find_entity_by_id(map, scene_id, &entity))
    {
      s_result_error(result, "duplicate entity scene id");
      return false;
    }

    entity = ldk_ecs_entity_create();
    if (x_handle_is_null(entity))
    {
      s_result_error(result, "failed to create runtime entity");
      return false;
    }

    if (!s_map_push(map, entity, scene_id))
    {
      ldk_ecs_entity_destroy(entity);
      s_result_error(result, "failed to allocate scene entity map");
      return false;
    }

#if defined(_DEBUG) || defined(LDK_EDITOR)
    {
      TMLString name;

      if (tml_node_get_string(doc, entity_node, "name", &name))
      {
        char buffer[LDK_ENTITY_NAME_MAX_LEN];
        u32 copy_size = name.size;

        if (copy_size >= LDK_ENTITY_NAME_MAX_LEN)
        {
          copy_size = LDK_ENTITY_NAME_MAX_LEN - 1u;
        }

        memcpy(buffer, name.data, copy_size);
        buffer[copy_size] = 0;
        ldk_ecs_entity_name_set(entity, buffer);
      }
    }
#endif

#ifdef LDK_EDITOR
    /* Scene metadata. Prefab files omit their own root's origin, so
     * instantiating a prefab never links its root to itself. */
    {
      TMLString source;
      if (tml_node_get_string(doc, entity_node, "prefab_source", &source))
      {
        char path[LDK_ASSET_PATH_MAX_LENGTH + 1u] = {0};
        if (!source.size || source.size >= sizeof(path) ||
            memchr(source.data, 0, source.size))
        {
          s_recoverable_error("invalid prefab source path; ignoring origin");
        }
        else
        {
          memcpy(path, source.data, source.size);
          LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
          LDKAssetPrefab asset = assets
              ? ldk_asset_manager_prefab_load_shared(assets, path)
              : ldk_asset_prefab_null();
          if (!x_handle_is_null(asset.h))
          {
            LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
            LDKEntityInfo *info = registry
                ? ldk_entity_info_get(registry, entity) : NULL;
            if (info)
            {
              info->prefab_source = asset.h;
              info->prefab_source_valid = true;
            }
          }
          else
          {
            s_recoverable_error("prefab source could not be resolved");
          }
        }
      }
    }
#endif

    {
      TMLString saved_hash;
      if (tml_node_get_string(doc, entity_node, "name_hash", &saved_hash))
      {
        char text[32];
        char *end = NULL;
        unsigned long long number;
        if (saved_hash.size >= sizeof(text))
        {
          s_recoverable_error(
              "invalid entity name hash; using the runtime default");
          text[0] = 0;
        }
        else
        {
          memcpy(text, saved_hash.data, saved_hash.size);
          text[saved_hash.size] = 0;
          number = strtoull(text, &end, 0);
          if (!end || *end ||
              !ldk_ecs_entity_name_hash_set(entity, (u64)number))
          {
            s_recoverable_error(
                "invalid entity name hash; using the runtime default");
          }
        }
      }
      else
      {
        /* Backwards compatible scenes saved before name_hash was added. */
        TMLString name;
        if (tml_node_get_string(doc, entity_node, "name", &name))
        {
          char buffer[LDK_ENTITY_NAME_MAX_LEN];
          u32 length = name.size < sizeof(buffer)
              ? name.size : sizeof(buffer) - 1u;
          memcpy(buffer, name.data, length);
          buffer[length] = 0;
          ldk_ecs_entity_name_hash_set(
              entity, ldk_entity_name_hash(buffer));
        }
      }
    }

    {
      const TMLEntry *flags_entry =
          s_node_find_entry(doc, entity_node, "flags");

      if (flags_entry)
      {
        u32 flags;

        if (!s_node_get_u32(doc, entity_node, "flags", &flags) ||
            flags > UINT16_MAX)
        {
          s_recoverable_error("entity flags are invalid; using defaults");
        }
        else
        {
          ldk_entity_flags_set(
              ldk_ecs_entity_registry_get(), entity, (u16)flags);
        }
      }
    }

    if (s_node_find_entry(doc, entity_node, "layer"))
    {
      u32 layer;
      if (!s_node_get_u32(doc, entity_node, "layer", &layer) ||
          !ldk_entity_layer_set(ldk_ecs_entity_registry_get(), entity, layer))
      {
        s_recoverable_error("entity layer is invalid; using Default");
      }
    }

    if (s_node_get_i32(doc, entity_node, "parent", &parent_id))
    {
      if (!s_pending_parent_push(parents, entity, parent_id))
      {
        s_result_error(result, "failed to allocate pending parent list");
        return false;
      }
    }
  }

  return true;
}

static bool s_mesh_material_field_name(const char *name)
{
  static const char *const fields[] = {
      "material_asset",
      "material_type",
      "material_color",
      "material_alpha_mode",
      "material_alpha_cutoff",
      "material_occlusion_reveal",
      "material_texture",
      "material_texture_filter",
      "material_texture_mip_filter",
      "material_texture_anisotropy",
      "material_texture_wrap_u",
      "material_texture_wrap_v",
      "material_uv_scale_u",
      "material_uv_scale_v",
      "material_uv_offset_u",
      "material_uv_offset_v",
      "material_specular",
      "material_shininess",
      "material_emission",
      "material_emission_fog_resistance",
      "material_normal_strength",
      "material_emission_color",
      "material_metallic",
      "material_ao_strength",
      "material_normal_map",
      "material_specular_map",
      "material_texture_slots",
  };
  static const char *const slot_suffixes[] = {
      "",
      "_filter",
      "_mip_filter",
      "_anisotropy",
      "_wrap_u",
      "_wrap_v",
      "_uv_scale_x",
      "_uv_scale_y",
      "_uv_offset_x",
      "_uv_offset_y",
      "_atlas",
      "_region",
  };
  char field[64];

  if (!name)
  {
    return false;
  }

  for (u32 i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i)
  {
    if (strcmp(name, fields[i]) == 0)
    {
      return true;
    }
  }

  for (u32 slot = 0; slot < LDK_MATERIAL_TEXTURE_SLOT_COUNT; ++slot)
  {
    for (u32 suffix = 0;
        suffix < sizeof(slot_suffixes) / sizeof(slot_suffixes[0]); ++suffix)
    {
      snprintf(field, sizeof(field), "material_texture_%u%s",
          slot, slot_suffixes[suffix]);
      if (strcmp(name, field) == 0)
      {
        return true;
      }
    }
  }

  return false;
}

static bool s_array_field_error(LDKSceneResult *result,
    const LDKComponentMeta *meta, const LDKComponentFieldMeta *field,
    const char *reason)
{
  char message[256];
  snprintf(message, sizeof(message), "%s.%s: %s",
      meta->name ? meta->name : "<unnamed>", field->name, reason);
  s_result_error(result, message);
  return false;
}

/* Restore an XArray through its Comet element metadata. Build a new list
 * completely before replacing the old one so invalid TML cannot corrupt it.
 * Missing fields retain the element initializer's defaults. */
static bool s_apply_array_field(const TMLDocument *doc,
    const TMLNode *fields, const LDKComponentMeta *component_meta,
    const LDKComponentFieldMeta *field, void *component,
    const LDKSceneEntityMap *entity_map, LDKSceneResult *result)
{
  const TMLNode *node = s_node_find_child(doc, fields, field->name);
  const LDKArrayFieldMeta *array_meta = field->array_meta;
  const LDKComponentMeta *item_meta = array_meta && array_meta->element_meta
      ? array_meta->element_meta() : NULL;
  const char *owner = component_meta->name ? component_meta->name : "<unnamed>";
  if (!node || !item_meta || !item_meta->size || !item_meta->field_count ||
      !item_meta->fields || field->offset > component_meta->size ||
      sizeof(XArray *) > component_meta->size - field->offset)
  {
    return s_array_field_error(result, component_meta, field,
        "invalid array metadata or node");
  }
  if (node->entry_count)
  {
    return s_array_field_error(result, component_meta, field,
        "expected array elements, not scalar fields");
  }
  if (array_meta->max_count && node->child_count > array_meta->max_count)
  {
    return s_array_field_error(result, component_meta, field,
        "array exceeds max_count");
  }
  if (array_meta->limit_field)
  {
    for (u32 i = 0; i < component_meta->field_count; ++i)
    {
      const LDKComponentFieldMeta *limit = &component_meta->fields[i];
      if (strcmp(limit->name, array_meta->limit_field) == 0 &&
          limit->type == LDK_FIELD_U32 &&
          limit->offset <= component_meta->size - sizeof(u32) &&
          node->child_count > *(u32 *)((u8 *)component + limit->offset))
      {
        char message[256];
        snprintf(message, sizeof(message),
            "%s.%s: array exceeds limit_field '%s'",
            owner, field->name, limit->name);
        s_result_error(result, message);
        return false;
      }
    }
  }
  XArray *parsed = x_array_create(item_meta->size, node->child_count);
  if (!parsed)
  {
    return s_array_field_error(result, component_meta, field,
        "failed to allocate array");
  }
  for (u32 i = 0; i < node->child_count; ++i)
  {
    const TMLNode *item_node = tml_node_child_at(doc, node, i);
    void *item = calloc(1, item_meta->size);
    if (!item || !item_node || item_node->name.size)
    {
      char message[256];
      snprintf(message, sizeof(message), "%s.%s[%u]: %s",
          owner, field->name, i, !item_node || item_node->name.size
              ? "invalid array element node" : "failed to allocate element");
      free(item);
      x_array_destroy(parsed);
      s_result_error(result, message);
      return false;
    }
    if (array_meta->element_initialize)
    {
      array_meta->element_initialize(item);
    }
    for (u32 j = 0; j < item_meta->field_count; ++j)
    {
      const LDKComponentFieldMeta *subfield = &item_meta->fields[j];
      if (!ldk_scene_component_field_is_serializable(item_meta, subfield))
      {
        continue;
      }
      const TMLEntry *entry = s_node_find_entry(doc, item_node, subfield->name);
      if (!entry && !s_node_find_child(doc, item_node, subfield->name))
      {
        continue;
      }
      if (!entry || !s_apply_field_value(doc, entry, entity_map, subfield, item))
      {
        char message[256];
        snprintf(message, sizeof(message), "%s.%s[%u].%s: invalid value",
            owner, field->name, i, subfield->name);
        free(item);
        x_array_destroy(parsed);
        s_result_error(result, message);
        return false;
      }
    }
    bool ok = x_array_add(parsed, item) == XARRAY_OK;
    free(item);
    if (!ok)
    {
      char message[256];
      snprintf(message, sizeof(message),
          "%s.%s[%u]: failed to append array element", owner, field->name, i);
      x_array_destroy(parsed);
      s_result_error(result, message);
      return false;
    }
  }
  XArray **destination = (XArray **)((u8 *)component + field->offset);
  if (*destination)
  {
    x_array_destroy(*destination);
  }
  *destination = parsed;
  if (array_meta->on_change)
  {
    array_meta->on_change(component);
  }
  return true;
}

static bool s_apply_component_fields(const TMLDocument *doc,
    const TMLNode *fields_node, const LDKSceneEntityMap *map,
    const LDKComponentMeta *meta, void *component, LDKSceneResult *result)
{
  u32 i;

  (void)result;

  if (!fields_node)
  {
    return true;
  }

  s_post_processing_scene_migrate(doc, fields_node, meta, component);

  for (i = 0; i < fields_node->entry_count; i++)
  {
    const TMLEntry *entry = tml_node_entry_at(doc, fields_node, i);
    const LDKComponentFieldMeta *field;
    char field_name[128];

    if (!entry)
    {
      continue;
    }

    if (entry->name.size >= sizeof(field_name))
    {
      s_recoverable_error("component field name is too long; skipping field");
      continue;
    }

    memcpy(field_name, entry->name.data, entry->name.size);
    field_name[entry->name.size] = 0;

    /* Mesh material entries are owned by s_apply_materials(). They are not
     * reflected ECS fields, even though they live in the same TML node. */
    if (meta->name && strcmp(meta->name, "LDKMeshSource") == 0 &&
        s_mesh_material_field_name(field_name))
    {
      continue;
    }

    const char *effective_name = s_post_processing_scene_field_name(
        doc, fields_node, meta, field_name);
    if (!effective_name)
      continue;
    field = ldk_scene_component_field_find(meta, effective_name);
    if (!field)
    {
      /* Tolerate metadata differences between scene and runtime. */
      s_recoverable_error_format(
          "component field is not present at runtime: %s.%s",
          meta->name, field_name);
      continue;
    }

    if (!ldk_scene_component_field_is_serializable(meta, field))
    {
      continue;
    }

    if (!s_apply_field_value(doc, entry, map, field, component))
    {
      s_recoverable_error_format(
          "invalid value for component field; keeping default: %s.%s",
          meta->name, field->name);
      continue;
    }
  }

  for (u32 i = 0; i < meta->field_count; ++i)
  {
    const LDKComponentFieldMeta *field = &meta->fields[i];
    if (field->type != LDK_FIELD_ARRAY ||
        !ldk_scene_component_field_is_serializable(meta, field)) continue;
    if (!s_node_find_child(doc, fields_node, field->name)) continue;
    /* Array loading reports its own diagnostic and preserves the old value
     * on failure. Component field errors remain recoverable. */
    s_apply_array_field(doc, fields_node, meta, field, component, map, NULL);
  }
  return true;
}

static LDKMaterialIOContext s_material_io_context(void)
{
  LDKMaterialIOContext context = {0};
  context.assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  context.diagnostic = s_scene_diagnostic_handler;
  context.user = s_scene_diagnostic_user;
  return context;
}

static bool s_apply_instances(const TMLDocument *doc, const TMLNode *fields,
    LDKInstancedMeshSource *source, LDKSceneResult *result)
{
  const TMLNode *node =
      fields ? s_node_find_child(doc, fields, "instances") : NULL;
  u32 count = node ? node->child_count : 0;
  if (count > UINT32_MAX / sizeof(Mat4))
  {
    s_result_error(result, "too many mesh instances");
    return false;
  }
  Mat4 *matrices = count ? malloc((size_t)count * sizeof(Mat4)) : NULL;
  if (count && !matrices)
  {
    s_result_error(result, "failed to allocate mesh instances");
    return false;
  }
  for (u32 i = 0; i < count; ++i)
  {
    const TMLNode *item = tml_node_child_at(doc, node, i);
    const TMLEntry *entry =
        item ? s_node_find_entry(doc, item, "transform") : NULL;
    if (!ldki_tml_read_f32_array(doc, entry, matrices[i].m, 16u, false))
    {
      free(matrices);
      s_result_error(result, "invalid instance transform");
      return false;
    }
  }
  bool ok = ldk_instanced_mesh_source_set_instances(source, matrices, count);
  free(matrices);
  if (!ok)
  {
    s_result_error(result, "failed to set mesh instances");
  }
  return ok;
}

static bool s_apply_material_slot(const TMLDocument *doc,
    const TMLNode *fields, LDKMeshSource *mesh, u32 material_slot,
    LDKSceneResult *result)
{
  if (fields && s_node_find_entry(doc, fields, "material_asset"))
  {
    TMLString value;
    char path[LDK_ASSET_PATH_MAX_LENGTH + 1u] = {0};
    LDKAssetPath asset_path;
    if (!tml_node_get_string(doc, fields, "material_asset", &value) ||
        !value.size || value.size >= sizeof(path) ||
        memchr(value.data, 0, value.size))
    {
      s_result_error(result, "invalid material asset path");
      return false;
    }
    memcpy(path, value.data, value.size);
    if (!ldk_asset_path_set(&asset_path, path))
    {
      s_result_error(result, "invalid material asset path");
      return false;
    }
    LDKMaterialIOContext context = s_material_io_context();
    LDKMaterialIOResult io_result;
    LDKAssetMaterial asset = ldk_asset_manager_material_load_shared(
        &context, asset_path.buf, &io_result);
    if (x_handle_is_null(asset.h))
    {
      s_result_error(result, io_result.error);
      return false;
    }
    return ldk_mesh_source_set_material_asset_at(
        mesh, context.assets, material_slot, asset);
  }

  if (!fields || !s_node_find_entry(doc, fields, "material_type"))
  {
    return true;
  }

  LDKMaterialIOContext context = s_material_io_context();
  LDKMaterialIOResult io_result;
  LDKMaterialDesc desc;
  if (!ldk_material_desc_read(&context, doc, fields, &desc, &io_result))
  {
    s_result_error(result, io_result.error);
    return false;
  }
  return ldk_mesh_source_set_material_at(mesh, material_slot, &desc);
}

static bool s_apply_materials(const TMLDocument *doc, const TMLNode *fields,
    LDKMeshSource *mesh, LDKSceneResult *result)
{
  const TMLNode *materials;
  u32 material_count;
  bool *assigned;

  if (!mesh)
  {
    return false;
  }

  material_count = ldk_mesh_source_material_count(mesh);
  if (material_count == 0)
  {
    s_result_error(result, "mesh source has no material bindings");
    return false;
  }

  materials = fields ? s_node_find_child(doc, fields, "materials") : NULL;
  if (!materials)
  {
    /* Legacy/single-material scenes author slot zero directly in fields. */
    return s_apply_material_slot(doc, fields, mesh, 0, result);
  }

  assigned = (bool *)calloc(material_count, sizeof(bool));
  if (!assigned)
  {
    s_result_error(result, "failed to allocate material binding map");
    return false;
  }

  for (u32 i = 0; i < materials->child_count; i++)
  {
    const TMLNode *material_node =
        tml_node_child_at(doc, materials, i);
    u32 slot;

    if (!material_node || !s_node_get_u32(doc, material_node, "slot", &slot) ||
        slot >= material_count || assigned[slot])
    {
      free(assigned);
      s_result_error(result, "invalid mesh material slot");
      return false;
    }

    assigned[slot] = true;
    if (!s_apply_material_slot(doc, material_node, mesh, slot, result))
    {
      free(assigned);
      return false;
    }
  }

  free(assigned);
  return true;
}

static bool s_apply_keyframe_animations(const TMLDocument *doc,
    const TMLNode *fields, LDKEntity entity, LDKSceneResult *result)
{
  const TMLNode *list = fields
      ? s_node_find_child(doc, fields, "animations") : NULL;
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  LDKKeyFrameAnimationSource *source = ldk_ecs_component_get(
      entity, LDK_COMPONENT_TYPE_KEYFRAME_ANIMATION_SOURCE);
  if (!source)
  {
    return false;
  }
  if (list)
  {
    for (u32 i = 0; i < list->child_count; ++i)
    {
      const TMLNode *item = tml_node_child_at(doc, list, i);
      TMLString string;
      char path[LDK_ASSET_PATH_MAX_LENGTH + 1u];
      LDKAssetKeyframeAnimation animation;
      if (!item || !tml_node_get_string(doc, item, "path", &string) ||
          !string.size || string.size > LDK_ASSET_PATH_MAX_LENGTH ||
          memchr(string.data, 0, string.size) || !assets)
      {
        s_result_error(result, "invalid animation asset reference");
        return false;
      }
      memcpy(path, string.data, string.size);
      path[string.size] = 0;
      animation = ldk_asset_manager_keyframe_animation_load_shared(
          assets, path);
      if (x_handle_is_null(animation.h) ||
          !ldk_keyframe_animation_source_add(entity, animation))
      {
        s_result_error(result, "failed to load animation asset");
        return false;
      }
    }
  }
  else if (fields)
  {
    /* Accept scenes written by the original single-clip component. */
    const TMLEntry *legacy = s_node_find_entry(doc, fields, "animation");
    TMLString string;
    if (legacy && tml_entry_get_string(legacy, &string) && string.size &&
        string.size <= LDK_ASSET_PATH_MAX_LENGTH &&
        !memchr(string.data, 0, string.size) && assets)
    {
      char path[LDK_ASSET_PATH_MAX_LENGTH + 1u];
      memcpy(path, string.data, string.size);
      path[string.size] = 0;
      LDKAssetKeyframeAnimation animation =
          ldk_asset_manager_keyframe_animation_load_shared(assets, path);
      if (!x_handle_is_null(animation.h) &&
          !ldk_keyframe_animation_source_add(entity, animation))
      {
        s_result_error(result, "failed to restore legacy animation");
        return false;
      }
    }
  }
  if (!source->animation_count)
  {
    source->current_animation = -1;
  }
  else if (source->current_animation < 0 ||
      (u32)source->current_animation >= source->animation_count)
  {
    source->current_animation = 0;
  }
  return true;
}

static bool s_apply_entity_components(const TMLDocument *doc,
    const TMLNode *entities_node, LDKGame *game,
    const LDKSceneEntityMap *map, LDKSceneResult *result)
{
  u32 entity_index;

  for (entity_index = 0; entity_index < entities_node->child_count;
      entity_index++)
  {
    const TMLNode *entity_node =
        tml_node_child_at(doc, entities_node, entity_index);
    const TMLNode *components_node;
    LDKEntity entity = x_handle_null();
    i32 scene_id = LDK_SCENE_NULL_ENTITY_ID;
    u32 component_index;

    if (!entity_node)
    {
      continue;
    }

    if (!s_node_get_i32(doc, entity_node, "entity", &scene_id))
    {
      s_result_error(result, "entity is missing scene id");
      return false;
    }

    if (!s_map_find_entity_by_id(map, scene_id, &entity))
    {
      s_result_error(result, "entity id was not created");
      return false;
    }

    components_node = s_node_find_child(doc, entity_node, "components");
    if (!components_node)
    {
      continue;
    }

    for (component_index = 0;
        component_index < components_node->child_count; component_index++)
    {
      const TMLNode *component_node =
          tml_node_child_at(doc, components_node, component_index);
      const TMLNode *fields_node;
      const LDKComponentMeta *meta;
      u32 component_type;
      void *component;

      if (!component_node)
      {
        continue;
      }

      if (!s_node_get_u32(doc, component_node, "type", &component_type))
      {
        s_recoverable_error("component is missing type; skipping component");
        continue;
      }

      component_type = ldki_builtin_component_type_from_serialized(component_type);
      if (!ldk_component_is_registered(
              ldk_ecs_component_registry_get(), component_type))
      {
        ldk_log_warning("Scene component 0x%08x is not registered. Skipping.\n",
            component_type);
        s_recoverable_error("component is not registered; skipping component");
        continue;
      }
      meta = ldk_scene_component_meta_find_by_type(game, component_type);
      if (!meta)
      {
        /* Tolerate component types unknown to this runtime. */
        s_recoverable_error(
            "component metadata is unavailable; skipping component");
        continue;
      }

      component = ldk_ecs_component_get(entity, component_type);
      if (!component && component_type != LDK_COMPONENT_TYPE_TRANSFORM)
      {
        component = ldk_ecs_component_add(entity, component_type, NULL);
      }

      if (!component)
      {
        s_recoverable_error("failed to create component; skipping component");
        continue;
      }

      const TMLEntry *enabled_entry =
          tml_node_find_entry(doc, component_node, "enabled");
      u8 enabled = 1;
      if (enabled_entry && !tml_entry_get_bool(enabled_entry, &enabled))
      {
        s_recoverable_error(
            "invalid component enabled state; keeping component enabled");
        enabled = 1;
      }
      if (!ldk_ecs_component_enabled_set(entity, component_type, enabled))
      {
        s_recoverable_error(
            "component enabled state could not be restored; keeping default");
      }

      fields_node = s_node_find_child(doc, component_node, "fields");
      if (component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE)
      {
        // The embedded source deliberately reuses ordinary mesh metadata.
        meta = ldk_scene_component_meta_find_by_type(
            game, LDK_COMPONENT_TYPE_MESH_SOURCE);
        if (!meta || !s_apply_instances(doc, fields_node, component, NULL))
        {
          s_recoverable_error(
              "failed to restore mesh instances; keeping defaults");
          continue;
        }
      }
      if (!s_apply_component_fields(
              doc, fields_node, map, meta, component, result))
      {
        continue;
      }
      if (component_type == LDK_COMPONENT_TYPE_CREATURE)
      {
        /* Old scenes authored the current pose without a separate baseline.
         * Do not interpret that saved height as a new visual displacement. */
        LDKCreatureComponent *creature = component;
        if (!fields_node ||
            !tml_node_find_entry(doc, fields_node, "authored_body_height") ||
            !isfinite(creature->authored_body_height) ||
            creature->authored_body_height <= 0.f)
        {
          creature->authored_body_height = isfinite(creature->body_height) &&
              creature->body_height > 0.f ? creature->body_height : 1.55f;
        }
      }
      if (component_type == LDK_COMPONENT_TYPE_TERRAIN)
      {
        const TMLNode *terrain_node = fields_node
            ? s_node_find_child(doc, fields_node, "terrain") : NULL;
        if (!terrain_node)
        {
          /* Older scene writes accidentally indented the terrain at the
           * entity level instead of inside the component's fields. Read
           * those files so existing sculpted heightmaps are not lost. */
          terrain_node = s_node_find_child(doc, entity_node, "terrain");
        }
        if (terrain_node)
        {
          LDKTerrain terrain;
          LDKImage *image = NULL;
          u8 *masks[LDK_TERRAIN_VEGETATION_LAYER_COUNT] = {0};
          u8 *surface_paint = NULL;
          LDKImageInfo info = {0};
          bool valid = ldk_terrain_from_tml_node_with_surface_paint(
              &terrain, &image, masks, &surface_paint, doc, terrain_node) &&
              (!image || ldk_image_get_info(image, &info)) &&
              ldk_terrain_component_set((LDKTerrainComponent *)component,
                  &terrain, image ? &info : NULL);
          if (valid)
            for (u32 i = 0u; i < terrain.vegetation_layer_count; ++i)
              if (masks[i] &&
                  !ldk_terrain_component_vegetation_density_set(
                      (LDKTerrainComponent *)component,
                      terrain.vegetation_layers[i].id, masks[i]))
              {
                valid = false;
                break;
              }
          if (valid && surface_paint)
            valid = ldk_terrain_component_surface_paint_set(
                (LDKTerrainComponent *)component, surface_paint);
          free(surface_paint);
          for (u32 i = 0u; i < LDK_TERRAIN_VEGETATION_LAYER_COUNT; ++i)
            free(masks[i]);
          ldk_image_destroy(image);
          if (!valid)
          {
            /* Never silently substitute a flat terrain for authored
             * height samples: this would lose data on the next Save Scene. */
            s_result_error(result, "failed to restore embedded terrain data");
            return false;
          }
        }
        else if (fields_node)
        {
          const TMLEntry *legacy = tml_node_find_entry(
              doc, fields_node, "terrain");
          if (legacy)
          {
            /* The old terrain asset loader has been retired. Fail instead of
             * silently replacing an external authored terrain with a flat
             * grid on the next scene save. A null old reference is harmless. */
            i64 empty = 0;
            if (!tml_entry_get_i64(legacy, &empty) || empty != -1)
            {
              s_result_error(result,
                  "scene references an obsolete external .terrain asset");
              return false;
            }
          }
        }
      }
      if (component_type == LDK_COMPONENT_TYPE_KEYFRAME_ANIMATION_SOURCE &&
          !s_apply_keyframe_animations(doc, fields_node, entity, NULL))
      {
        s_recoverable_error(
            "failed to restore animation source; keeping available values");
        continue;
      }
      if (component_type == LDK_COMPONENT_TYPE_MESH_SOURCE ||
          component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE)
      {
        LDKMeshSource *mesh_source = (LDKMeshSource *)component;
        LDKAssetManager *assets =
            (LDKAssetManager *)ldk_module_get(LDK_MODULE_ASSET_MANAGER);

        if (!assets || !ldk_mesh_source_materials_sync(mesh_source, assets) ||
            !s_apply_materials(doc, fields_node, mesh_source, NULL))
        {
          s_recoverable_error(
              "failed to restore mesh materials; keeping available values");
          continue;
        }
      }
    }
  }

  return true;
}

static bool s_resolve_parent_links(const LDKSceneEntityMap *map,
    const LDKScenePendingParentList *parents, LDKSceneResult *result)
{
  u32 i;

  (void)result;

  for (i = 0; i < parents->count; i++)
  {
    LDKEntity entity = parents->entries[i].entity;
    i32 parent_id = parents->entries[i].parent_id;
    LDKEntity parent = x_handle_null();

    if (parent_id == LDK_SCENE_NULL_ENTITY_ID)
    {
      continue;
    }

    if (parent_id < 0)
    {
      s_recoverable_error(
          "invalid negative parent id; leaving entity unparented");
      continue;
    }

    if (!s_map_find_entity_by_id(map, parent_id, &parent))
    {
      s_recoverable_error(
          "parent id does not resolve to an entity; leaving entity unparented");
      continue;
    }

    if (!ldk_transform_set_parent(entity, parent))
    {
      s_recoverable_error(
          "failed to set entity parent; leaving entity unparented");
      continue;
    }
  }

  return true;
}

static void s_destroy_mapped_entities(LDKSceneEntityMap *map)
{
  if (!map)
  {
    return;
  }

  for (u32 i = 0; i < map->count; ++i)
  {
    (void)ldk_transform_set_parent(map->entries[i].entity, x_handle_null());
  }
  for (u32 i = map->count; i > 0; --i)
  {
    ldk_ecs_entity_destroy(map->entries[i - 1u].entity);
  }
  map->count = 0;
}

LDKEntity ldki_prefab_instantiate_tml(
    const char *source, LDKSceneResult *result)
{
  LDKEntity root = x_handle_null();
  LDKGame *game;
  TMLParseResult parse;
  TMLDocument *doc = NULL;
  const TMLNode *prefab_node;
  const TMLNode *entities_node;
  LDKSceneEntityMap map = {0};
  LDKScenePendingParentList parents = {0};
  i32 root_id;
  u32 version;

  if (result)
  {
    ldk_scene_result_clear(result);
  }
  game = ldk_game_get();
  if (!source || !game || !game->metadata_count || !game->metadata_get)
  {
    s_result_error(result, "invalid prefab instantiation context");
    return root;
  }

  parse = tml_parse(source);
  if (!parse.ok)
  {
    char error[256];
    snprintf(error, sizeof(error), "Prefab TML parse error at %u:%u: %s",
        parse.line, parse.column, parse.error);
    s_result_error(result, error);
    return root;
  }
  doc = parse.document;
  prefab_node = tml_path_find_node(doc, "prefab");
  entities_node = prefab_node
      ? s_node_find_child(doc, prefab_node, "entities") : NULL;
  if (!prefab_node || !entities_node ||
      !s_node_get_u32(doc, prefab_node, "version", &version) ||
      version != LDK_SCENE_TML_VERSION ||
      !s_node_get_i32(doc, prefab_node, "root", &root_id) || root_id < 0)
  {
    s_result_error(result, "invalid prefab structure");
    goto cleanup;
  }
  if (!s_read_entity_headers(doc, entities_node, &map, &parents, result) ||
      !s_map_find_entity_by_id(&map, root_id, &root))
  {
    if (result && result->ok)
    {
      s_result_error(result, "prefab root does not resolve to an entity");
    }
    root = x_handle_null();
    goto cleanup;
  }
  if (!s_apply_entity_components(doc, entities_node, game, &map, result) ||
      !s_resolve_parent_links(&map, &parents, result))
  {
    root = x_handle_null();
    goto cleanup;
  }

cleanup:
  if (x_handle_is_null(root))
  {
    s_destroy_mapped_entities(&map);
  }
  s_map_free(&map);
  s_pending_parent_free(&parents);
  tml_document_free(doc);
  return root;
}

static const LDKSystemMeta *s_system_meta_find(LDKGame *game, u64 id)
{
  if (game && game->system_metadata_count && game->system_metadata_get)
  {
    for (u32 i = 0; i < game->system_metadata_count(); ++i)
    {
      const LDKSystemMeta *meta = game->system_metadata_get(i);
      if (meta && meta->id == id)
      {
        return meta;
      }
    }
  }
  return NULL;
}

static bool s_system_field_is_serializable(const LDKComponentFieldMeta *field)
{
  return !(field->flags & LDK_FIELD_FLAG_RUNTIME) &&
      field->type != LDK_FIELD_RESOURCE_MESH;
}

static bool s_system_meta_validate(const LDKSystemMeta *meta, u32 size)
{
  if (!meta || meta->size != size || (meta->field_count && !meta->fields))
  {
    return false;
  }
  for (u32 i = 0; i < meta->field_count; ++i)
  {
    const LDKComponentFieldMeta *field = &meta->fields[i];
    u32 field_size;
    u32 alignment;
    if (!field->name || !field->name[0])
    {
      return false;
    }
    if (!s_system_field_is_serializable(field))
    {
      continue;
    }
    switch (field->type)
    {
    case LDK_FIELD_ARRAY:
      field_size = sizeof(XArray *);
      alignment = _Alignof(XArray *);
      if (!field->array_meta || !field->array_meta->element_meta) return false;
      break;
    case LDK_FIELD_BOOL:
      field_size = sizeof(bool);
      alignment = _Alignof(bool);
      break;
    case LDK_FIELD_ENUM:
      if (field->enum_meta)
      {
        field_size = field->enum_meta->size;
        alignment = field->enum_meta->alignment;
        break;
      }
      /* fall through */
    case LDK_FIELD_I32:
      field_size = sizeof(i32);
      alignment = _Alignof(i32);
      break;
    case LDK_FIELD_U64:
      field_size = sizeof(u64);
      alignment = _Alignof(u64);
      break;
    case LDK_FIELD_U32:
      field_size = sizeof(u32);
      alignment = _Alignof(u32);
      break;
    case LDK_FIELD_FLOAT:
      field_size = sizeof(float);
      alignment = _Alignof(float);
      break;
    case LDK_FIELD_STRING:
      field_size = sizeof(XSmallstr);
      alignment = _Alignof(XSmallstr);
      break;
    case LDK_FIELD_VEC2:
      field_size = sizeof(Vec2);
      alignment = _Alignof(Vec2);
      break;
    case LDK_FIELD_VEC3:
      field_size = sizeof(Vec3);
      alignment = _Alignof(Vec3);
      break;
    case LDK_FIELD_VEC4:
      field_size = sizeof(Vec4);
      alignment = _Alignof(Vec4);
      break;
    case LDK_FIELD_QUAT:
      field_size = sizeof(Quat);
      alignment = _Alignof(Quat);
      break;
    case LDK_FIELD_MAT4:
      field_size = sizeof(Mat4);
      alignment = _Alignof(Mat4);
      break;
    case LDK_FIELD_ENTITY:
      field_size = sizeof(LDKEntity);
      alignment = _Alignof(LDKEntity);
      break;
    case LDK_FIELD_ASSET_MESH:
      field_size = sizeof(LDKAssetMesh);
      alignment = _Alignof(LDKAssetMesh);
      break;
    case LDK_FIELD_ASSET_FONT:
      field_size = sizeof(LDKAssetFont);
      alignment = _Alignof(LDKAssetFont);
      break;
    case LDK_FIELD_ASSET_TEXTURE_ATLAS:
      field_size = sizeof(LDKAssetTextureAtlas);
      alignment = _Alignof(LDKAssetTextureAtlas);
      break;
    case LDK_FIELD_ASSET_IMAGE:
      field_size = sizeof(LDKAssetImage);
      alignment = _Alignof(LDKAssetImage);
      break;
    case LDK_FIELD_ASSET_PREFAB:
      field_size = sizeof(LDKAssetPrefab);
      alignment = _Alignof(LDKAssetPrefab);
      break;
    case LDK_FIELD_ASSET_MATERIAL:
      field_size = sizeof(LDKAssetMaterial);
      alignment = _Alignof(LDKAssetMaterial);
      break;
    case LDK_FIELD_ASSET_SKYBOX:
      field_size = sizeof(LDKAssetSkybox);
      alignment = _Alignof(LDKAssetSkybox);
      break;
    case LDK_FIELD_ASSET_AUDIO:
      field_size = sizeof(LDKAssetAudio);
      alignment = _Alignof(LDKAssetAudio);
      break;
    case LDK_FIELD_ASSET_KEYFRAME_ANIMATION:
      field_size = sizeof(LDKAssetKeyframeAnimation);
      alignment = _Alignof(LDKAssetKeyframeAnimation);
      break;
    default:
      return false;
    }
    if (field->offset > size || field_size > size - field->offset ||
        field->offset % alignment != 0)
    {
      return false;
    }
  }
  return true;
}

static bool s_apply_system_fields(const TMLDocument *doc,
    const TMLNode *scene, const LDKSceneEntityMap *map, LDKGame *game,
    LDKSceneSystems *systems, LDKSceneResult *result)
{
  const TMLNode *node = tml_node_find_child(doc, scene, "systems");
  LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
  if (systems->count &&
      (!registry || !ldk_scene_systems_prepare(registry, systems)))
  {
    s_result_error(result, "failed to allocate scene system data");
    return false;
  }
  for (u32 i = 0; i < systems->count; ++i)
  {
    const TMLNode *child = tml_node_child_at(doc, node, i);
    const TMLNode *data = tml_node_find_child(doc, child, "data");
    const LDKSystemMeta *meta = s_system_meta_find(game, systems->ids[i]);
    if (!systems->data_sizes[i])
    {
      if (data && (data->entry_count || data->child_count))
      {
        s_result_error(result, "system data has no registered stateful system");
        return false;
      }
      continue;
    }
    /* An older scene may list a system that has since become stateful,
     * without containing any authored data for it. In that case the
     * prepared system defaults are sufficient; there are no scene fields
     * to validate or deserialize. */
    if (!data)
    {
      continue;
    }
    if (!s_system_meta_validate(meta, systems->data_sizes[i]))
    {
      char error[256];
      snprintf(error, sizeof(error),
          "missing or incompatible system field metadata for 0x%016" PRIx64
          " (%s; registered size=%u, metadata size=%u)",
          systems->ids[i], meta && meta->name ? meta->name : "unregistered",
          systems->data_sizes[i], meta ? meta->size : 0u);
      ldk_scene_result_set_error(result, error);
      return false;
    }
    LDKComponentMeta field_meta = {0};
    field_meta.name = meta->name;
    field_meta.size = meta->size;
    field_meta.fields = meta->fields;
    field_meta.field_count = meta->field_count;
    for (u32 j = 0; j < data->entry_count; ++j)
    {
      const TMLEntry *entry = tml_node_entry_at(doc, data, j);
      const LDKComponentFieldMeta *field = NULL;
      for (u32 k = 0; k < meta->field_count; ++k)
      {
        if (strlen(meta->fields[k].name) == entry->name.size &&
            memcmp(meta->fields[k].name, entry->name.data,
                entry->name.size) == 0)
        {
          field = &meta->fields[k];
          break;
        }
      }
      if (!field || !s_system_field_is_serializable(field))
      {
        continue;
      }
      /* Reject narrowing integers instead of silently truncating scene data. */
      if ((field->type == LDK_FIELD_I32 ||
              (field->type == LDK_FIELD_ENUM && !field->enum_meta)) &&
          (entry->type != TML_VALUE_I64 || entry->integer < INT32_MIN ||
           entry->integer > INT32_MAX))
      {
        s_result_error(result, "system integer field is out of range");
        return false;
      }
      if (field->type == LDK_FIELD_U32 &&
          (entry->type != TML_VALUE_I64 || entry->integer < 0 ||
           (u64)entry->integer > UINT32_MAX))
      {
        s_result_error(result, "system unsigned field is out of range");
        return false;
      }
      if (!s_apply_field_value(doc, entry, map, field, systems->data[i]))
      {
        s_result_error_format(result, "invalid value for system field: %s.%s",
            meta->name, field->name);
        return false;
      }
    }
    /* Process arrays after scalars so a sibling limit_field is initialized.
     * Unknown nested data used to be rejected; only declared arrays are valid. */
    for (u32 j = 0; j < data->child_count; ++j)
    {
      const TMLNode *array = tml_node_child_at(doc, data, j);
      const LDKComponentFieldMeta *field = NULL;
      if (!array)
      {
        char error[256];
        snprintf(error, sizeof(error), "%s: invalid system data node",
            meta->name);
        s_result_error(result, error);
        return false;
      }
      for (u32 k = 0; k < meta->field_count; ++k)
      {
        if (strlen(meta->fields[k].name) == array->name.size &&
            memcmp(meta->fields[k].name, array->name.data,
                array->name.size) == 0)
        {
          field = &meta->fields[k];
          break;
        }
      }
      if (!field || field->type != LDK_FIELD_ARRAY ||
          !s_system_field_is_serializable(field))
      {
        char error[256];
        snprintf(error, sizeof(error), "%s.%.*s: invalid system array field",
            meta->name, (int)array->name.size,
            array->name.data ? array->name.data : "");
        s_result_error(result, error);
        return false;
      }
      if (!s_apply_array_field(doc, data, &field_meta, field,
              systems->data[i], map, result))
      {
        return false;
      }
    }
  }
  return true;
}

static bool s_scene_from_tml(const char *source,
    LDKSceneSystems *systems, LDKSceneResult *result)
{
  LDKGame *game;
  TMLParseResult parse;
  TMLDocument *doc;
  const TMLNode *scene_node;
  const TMLNode *entities_node;
  LDKSceneEntityMap map;
  LDKScenePendingParentList parents;
  LDKSceneSystems loaded_systems = {0};
  LDKSceneProperties loaded_properties;
  bool ok;

  if (result)
  {
    ldk_scene_result_clear(result);
  }

  if (!source)
  {
    s_result_error(result, "invalid scene load arguments");
    return false;
  }

  if (systems && ldk_system_registry_is_busy(ldk_ecs_system_registry_get()))
  {
    s_result_error(result, "cannot load system data during a system callback");
    return false;
  }

  game = ldk_game_get();
  if (!game || !game->metadata_count || !game->metadata_get)
  {
    s_result_error(result, "game component metadata is not available");
    return false;
  }

  memset(&map, 0, sizeof(map));
  memset(&parents, 0, sizeof(parents));
  ldk_scene_properties_defaults(&loaded_properties);
  doc = NULL;
  ok = false;

  parse = tml_parse(source);
  if (!parse.ok)
  {
    char error[256];
    snprintf(error, sizeof(error), "TML parse error at %u:%u: %s",
        parse.line, parse.column, parse.error);
    s_result_error(result, error);
    return false;
  }

  doc = parse.document;
  scene_node = tml_path_find_node(doc, "scene");
  if (!scene_node)
  {
    s_result_error(result, "missing scene root node");
    goto cleanup;
  }

  if (!s_read_scene_properties(
          doc, scene_node, &loaded_properties, result))
  {
    goto cleanup;
  }

  entities_node = s_node_find_child(doc, scene_node, "entities");
  if (!entities_node)
  {
    s_result_error(result, "missing scene.entities node");
    goto cleanup;
  }

  if (systems && !ldk_scene_systems_from_tml(source, &loaded_systems, result))
  {
    goto cleanup;
  }

  if (!s_read_entity_headers(doc, entities_node, &map, &parents, result))
  {
    goto cleanup;
  }

  if (!s_apply_entity_components(doc, entities_node, game, &map, result))
  {
    goto cleanup;
  }

  if (!s_resolve_parent_links(&map, &parents, result) ||
      !s_read_scene_script_values(doc, scene_node, &map, &loaded_properties, result))
  {
    goto cleanup;
  }

  if (systems)
  {
    if (!s_apply_system_fields(
            doc, scene_node, &map, game, &loaded_systems, result))
    {
      goto cleanup;
    }
    ldk_scene_systems_clear(systems);
    *systems = loaded_systems;
    memset(&loaded_systems, 0, sizeof(loaded_systems));
  }

  if (!ldk_scene_properties_set(&loaded_properties))
  {
    s_result_error(result, "failed to apply scene properties");
    goto cleanup;
  }

  ok = true;

cleanup:
  ldk_scene_systems_clear(&loaded_systems);
  if (!ok)
  {
    s_destroy_mapped_entities(&map);
  }
  s_map_free(&map);
  s_pending_parent_free(&parents);
  tml_document_free(doc);
  return ok;
}

bool ldk_scene_from_tml(const char *source, LDKSceneResult *result)
{
  return s_scene_from_tml(source, NULL, result);
}

bool ldk_scene_from_tml_with_systems(const char *source,
    LDKSceneSystems *systems, LDKSceneResult *result)
{
  if (!systems)
  {
    s_result_error(result, "invalid scene systems argument");
    return false;
  }
  return s_scene_from_tml(source, systems, result);
}

static bool s_scene_file_read_error(LDKSceneResult *result,
    const char *stage, const char *path, int error_number)
{
  char message[256];
  if (error_number)
  {
    snprintf(message, sizeof(message), "cannot %s scene file '%s': %s",
        stage, path ? path : "<null>", strerror(error_number));
  }
  else
  {
    snprintf(message, sizeof(message), "cannot %s scene file '%s'",
        stage, path ? path : "<null>");
  }
  ldk_scene_result_set_error(result, message);
  return false;
}

static bool s_file_read_text(const char *path, char **out_text,
    LDKSceneResult *result)
{
  FILE *file;
  long size;
  char *text;
  size_t read_size;
  int os_error;

  if (!path || !path[0] || !out_text)
  {
    return s_scene_file_read_error(result, "read (invalid arguments)",
        path, 0);
  }

  *out_text = NULL;
  file = fopen(path, "rb");
  if (!file)
  {
    return s_scene_file_read_error(result, "open", path, errno);
  }

  if (fseek(file, 0, SEEK_END) != 0)
  {
    os_error = errno;
    fclose(file);
    return s_scene_file_read_error(result, "seek", path, os_error);
  }

  size = ftell(file);
  if (size < 0)
  {
    os_error = errno;
    fclose(file);
    return s_scene_file_read_error(result, "determine size of", path,
        os_error);
  }
  if (fseek(file, 0, SEEK_SET) != 0)
  {
    os_error = errno;
    fclose(file);
    return s_scene_file_read_error(result, "rewind", path, os_error);
  }
  if ((unsigned long long)size >= (unsigned long long)SIZE_MAX)
  {
    fclose(file);
    return s_scene_file_read_error(result, "allocate (too large)", path, 0);
  }

  text = (char *)malloc((size_t)size + 1u);
  if (!text)
  {
    fclose(file);
    return s_scene_file_read_error(result, "allocate memory for", path, 0);
  }

  read_size = fread(text, 1u, (size_t)size, file);
  if (read_size != (size_t)size)
  {
    os_error = ferror(file) ? errno : 0;
    free(text);
    fclose(file);
    return s_scene_file_read_error(result, "read completely", path,
        os_error);
  }
  if (fclose(file) != 0)
  {
    os_error = errno;
    free(text);
    return s_scene_file_read_error(result, "close", path, os_error);
  }

  text[read_size] = 0;
  *out_text = text;
  return true;
}

bool ldk_scene_load_tml_file(
    const char *path, LDKSceneResult *result)
{
  char *text;
  bool ok;

  if (result)
  {
    ldk_scene_result_clear(result);
  }

  if (!path)
  {
    s_result_error(result, "invalid scene load path");
    return false;
  }

  if (!s_file_read_text(path, &text, result))
  {
    return false;
  }

  ok = ldk_scene_from_tml(text, result);
  if (!ok)
  {
    ldk_log_error("[Scene] Loading '%s' failed: %s\n", path,
        result ? result->error : "see previous scene diagnostic");
  }
  free(text);
  return ok;
}

bool ldk_scene_load_tml_file_with_systems(const char *path,
    LDKSceneSystems *systems, LDKSceneResult *result)
{
  char *text;
  bool ok;
  ldk_scene_result_clear(result);
  if (!systems)
  {
    s_result_error(result, "invalid scene systems argument");
    return false;
  }
  if (!s_file_read_text(path, &text, result))
  {
    return false;
  }
  ok = ldk_scene_from_tml_with_systems(text, systems, result);
  if (!ok)
  {
    ldk_log_error("[Scene] Loading '%s' failed: %s\n", path,
        result ? result->error : "see previous scene diagnostic");
  }
  free(text);
  return ok;
}

#ifdef LDK_EDITOR

static bool s_entity_equal(LDKEntity left, LDKEntity right)
{
  return left.index == right.index && left.version == right.version;
}

static bool s_map_find_id_by_entity(
    const LDKSceneEntityMap *map, LDKEntity entity, i32 *out_scene_id)
{
  u32 i;

  if (!map || !out_scene_id)
  {
    return false;
  }

  for (i = 0; i < map->count; i++)
  {
    if (s_entity_equal(map->entries[i].entity, entity))
    {
      *out_scene_id = map->entries[i].scene_id;
      return true;
    }
  }

  return false;
}

static void s_append_indent(XStrBuilder *out, u32 indent)
{
  u32 i;

  for (i = 0; i < indent; i++)
  {
    x_strbuilder_append(out, "  ");
  }
}

static void s_append_asset_reference(XStrBuilder *out, const char *path)
{
  LDKAssetSource *source = (LDKAssetSource *)ldk_module_get(
      LDK_MODULE_ASSET_SOURCE);
  char reference[LDK_ASSET_REFERENCE_LENGTH + 1u];
  if (path && path[0] && source &&
      ldk_asset_source_reference_for_path(source, path, reference))
  {
    ldki_tml_write_string(out, reference);
    return;
  }
  if (path && path[0] && source &&
      source->registry_manifest_path.length &&
      !ldk_asset_reference_is_guid(path))
    ldk_log_error("[Asset Registry] Cannot register '%s'; "
        "writing a direct path instead.\n", path);
  ldki_tml_write_string(out, path);
}


static bool s_write_scene_entity_reference(XStrBuilder *out,
    const LDKSceneEntityMap *map, LDKEntity entity)
{
  i32 scene_id;

  if (x_handle_is_null(entity))
  {
    x_strbuilder_append_format(out, "%d", LDK_SCENE_NULL_ENTITY_ID);
    return true;
  }

  if (!s_map_find_id_by_entity(map, entity, &scene_id))
  {
    return false;
  }

  x_strbuilder_append_format(out, "%d", scene_id);
  return true;
}

static bool s_component_uses_engine_metadata(const LDKComponentMeta *meta)
{
  for (u32 i = 0; i < ldk_engine_component_metadata_count(); ++i)
  {
    const LDKComponentMeta *engine = ldk_engine_component_metadata_get(i);
    if (engine && meta->name && engine->name &&
        strcmp(meta->name, engine->name) == 0)
    {
      return true;
    }
  }
  return false;
}

static bool s_write_field_value(XStrBuilder *out,
    const LDKSceneEntityMap *entity_map,
    const LDKComponentFieldMeta *field, const void *component,
    bool symbolic_enums)
{
  const u8 *base;
  const void *ptr;

  if (!out || !field || !component)
  {
    return false;
  }

  base = (const u8 *)component;
  ptr = base + field->offset;

  switch (field->type)
  {
  case LDK_FIELD_BOOL:
  case LDK_FIELD_ENUM:
  case LDK_FIELD_I32:
  case LDK_FIELD_U64:
  case LDK_FIELD_U32:
  case LDK_FIELD_FLOAT:
  case LDK_FIELD_STRING:
  case LDK_FIELD_VEC2:
  case LDK_FIELD_VEC3:
  case LDK_FIELD_VEC4:
  case LDK_FIELD_QUAT:
  case LDK_FIELD_MAT4:
    return ldki_tml_value_write(out, field->type, field->enum_meta, ptr, symbolic_enums);

  case LDK_FIELD_ENTITY:
  {
    const LDKEntity *value = (const LDKEntity *)ptr;
    return s_write_scene_entity_reference(out, entity_map, *value);
  }

  case LDK_FIELD_ASSET_MESH:
  {
    const LDKAssetMesh *value = (const LDKAssetMesh *)ptr;
    LDKAssetManager *asset_manager;
    const LDKAssetInfo *info;
    const LDKAssetMeshData *data;
    LDKAssetHandle generic;
    const char *reference;

    if (x_handle_is_null(value->h))
    {
      x_strbuilder_append_format(out, "%d", -1);
      break;
    }

    asset_manager = (LDKAssetManager *)ldk_module_get(
        LDK_MODULE_ASSET_MANAGER);
    if (!asset_manager)
    {
      return false;
    }

    generic.h = value->h;
    info = ldk_asset_get_info_const(asset_manager, generic);
    if (!info || info->type != LDK_ASSET_TYPE_MESH)
    {
      return false;
    }

    data = ldk_asset_manager_mesh_get_const(asset_manager, *value);
    reference = data
        ? s_mesh_primitive_asset_reference(data->primitive)
        : NULL;
    if (reference)
    {
      ldki_tml_write_string(out, reference);
    }
    else
    {
      LDKAssetPath asset_path;

      if (!asset_manager->source ||
          info->source_revision != asset_manager->source->revision ||
          !ldk_asset_path_set(&asset_path, info->asset_path.buf))
      {
        return false;
      }

      s_append_asset_reference(out, asset_path.buf);
    }
  }
  break;

  case LDK_FIELD_ASSET_FONT:
  {
    const LDKAssetFont *value = (const LDKAssetFont *)ptr;
    LDKAssetManager *asset_manager;
    const LDKAssetInfo *info;
    LDKAssetHandle generic;
    LDKAssetPath asset_path;

    if (x_handle_is_null(value->h))
    {
      x_strbuilder_append_format(out, "%d", -1);
      break;
    }

    asset_manager = (LDKAssetManager *)ldk_module_get(
        LDK_MODULE_ASSET_MANAGER);
    if (!asset_manager)
    {
      return false;
    }
    generic.h = value->h;
    info = ldk_asset_get_info_const(asset_manager, generic);
    if (!info || info->type != LDK_ASSET_TYPE_FONT)
    {
      return false;
    }
    if (!asset_manager->source ||
        info->source_revision != asset_manager->source->revision ||
        !ldk_asset_path_set(&asset_path, info->asset_path.buf))
    {
      return false;
    }
    s_append_asset_reference(out, asset_path.buf);
  }
  break;

  case LDK_FIELD_ASSET_TEXTURE_ATLAS:
  {
    const LDKAssetTextureAtlas *value = (const LDKAssetTextureAtlas *)ptr;
    LDKAssetManager *assets;
    const LDKAssetInfo *info;
    LDKAssetHandle handle;
    if (x_handle_is_null(value->h))
    {
      x_strbuilder_append(out, "-1");
      break;
    }
    assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    handle.h = value->h;
    info = assets ? ldk_asset_get_info_const(assets, handle) : NULL;
    if (!info || info->type != LDK_ASSET_TYPE_TEXTURE_ATLAS ||
        !assets->source || info->source_revision != assets->source->revision ||
        !info->asset_path.length) return false;
    s_append_asset_reference(out, info->asset_path.buf);
  }
  break;

  case LDK_FIELD_ASSET_IMAGE:
  {
    const LDKAssetImage *value = (const LDKAssetImage *)ptr;
    LDKAssetManager *asset_manager;
    const LDKAssetInfo *info;
    LDKAssetHandle generic;
    LDKAssetPath asset_path;

    if (x_handle_is_null(value->h))
    {
      x_strbuilder_append_format(out, "%d", -1);
      break;
    }
    asset_manager = (LDKAssetManager *)ldk_module_get(
        LDK_MODULE_ASSET_MANAGER);
    if (!asset_manager)
      return false;
    generic.h = value->h;
    info = ldk_asset_get_info_const(asset_manager, generic);
    if (!info || info->type != LDK_ASSET_TYPE_IMAGE ||
        !asset_manager->source ||
        info->source_revision != asset_manager->source->revision ||
        !ldk_asset_path_set(&asset_path, info->asset_path.buf))
      return false;
    s_append_asset_reference(out, asset_path.buf);
  }
  break;

  case LDK_FIELD_ASSET_PREFAB:
  {
    const LDKAssetPrefab *value = (const LDKAssetPrefab *)ptr;
    LDKAssetManager *assets;
    LDKAssetHandle handle;
    const LDKAssetInfo *info;
    if (x_handle_is_null(value->h))
    {
      x_strbuilder_append(out, "-1");
      break;
    }
    assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    handle.h = value->h;
    info = assets ? ldk_asset_get_info_const(assets, handle) : NULL;
    if (!info || info->type != LDK_ASSET_TYPE_PREFAB ||
        !assets->source || info->source_revision != assets->source->revision ||
        !info->asset_path.length ||
        info->asset_path.length > LDK_ASSET_PATH_MAX_LENGTH ||
        info->asset_path.buf[info->asset_path.length] != 0)
    {
      return false;
    }
    s_append_asset_reference(out, info->asset_path.buf);
  }
  break;

  case LDK_FIELD_ASSET_MATERIAL:
  {
    const LDKAssetMaterial *value = (const LDKAssetMaterial *)ptr;
    LDKAssetManager *asset_manager;
    const LDKAssetInfo *info;
    LDKAssetHandle generic;
    LDKAssetPath asset_path;

    if (x_handle_is_null(value->h))
    {
      x_strbuilder_append_format(out, "%d", -1);
      break;
    }

    asset_manager = (LDKAssetManager *)ldk_module_get(
        LDK_MODULE_ASSET_MANAGER);
    if (!asset_manager)
    {
      return false;
    }

    generic.h = value->h;
    info = ldk_asset_get_info_const(asset_manager, generic);
    if (!info || info->type != LDK_ASSET_TYPE_MATERIAL)
    {
      return false;
    }

    if (!asset_manager->source ||
        info->source_revision != asset_manager->source->revision ||
        !ldk_asset_path_set(&asset_path, info->asset_path.buf))
    {
      return false;
    }

    s_append_asset_reference(out, asset_path.buf);
  }
  break;

  case LDK_FIELD_ASSET_SKYBOX:
  {
    const LDKAssetSkybox *value = (const LDKAssetSkybox *)ptr;
    LDKAssetManager *asset_manager;
    const LDKAssetInfo *info;
    LDKAssetHandle generic;
    LDKAssetPath asset_path;

    if (x_handle_is_null(value->h))
    {
      x_strbuilder_append_format(out, "%d", -1);
      break;
    }

    asset_manager = (LDKAssetManager *)ldk_module_get(
        LDK_MODULE_ASSET_MANAGER);
    if (!asset_manager)
    {
      return false;
    }

    generic.h = value->h;
    info = ldk_asset_get_info_const(asset_manager, generic);
    if (!info || info->type != LDK_ASSET_TYPE_SKYBOX)
    {
      return false;
    }

    if (!asset_manager->source ||
        info->source_revision != asset_manager->source->revision ||
        !ldk_asset_path_set(&asset_path, info->asset_path.buf))
    {
      return false;
    }

    s_append_asset_reference(out, asset_path.buf);
  }
  break;

  case LDK_FIELD_ASSET_AUDIO:
  {
    const LDKAssetAudio *value = (const LDKAssetAudio *)ptr;
    LDKAssetManager *asset_manager;
    const LDKAssetInfo *info;
    LDKAssetHandle generic;
    LDKAssetPath asset_path;

    if (x_handle_is_null(value->h))
    {
      x_strbuilder_append_format(out, "%d", -1);
      break;
    }

    asset_manager = (LDKAssetManager *)ldk_module_get(
        LDK_MODULE_ASSET_MANAGER);
    if (!asset_manager)
    {
      return false;
    }

    generic.h = value->h;
    info = ldk_asset_get_info_const(asset_manager, generic);
    if (!info || info->type != LDK_ASSET_TYPE_AUDIO)
    {
      return false;
    }

    if (!asset_manager->source ||
        info->source_revision != asset_manager->source->revision ||
        !ldk_asset_path_set(&asset_path, info->asset_path.buf))
    {
      return false;
    }

    s_append_asset_reference(out, asset_path.buf);
  }
  break;

  case LDK_FIELD_ASSET_KEYFRAME_ANIMATION:
  {
    const LDKAssetKeyframeAnimation *value = (const LDKAssetKeyframeAnimation *)ptr;
    LDKAssetManager *assets;
    const LDKAssetInfo *info;
    LDKAssetHandle generic;
    if (x_handle_is_null(value->h))
    {
      x_strbuilder_append_format(out, "%d", -1);
      break;
    }
    assets = (LDKAssetManager *)ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    generic.h = value->h;
    info = assets ? ldk_asset_get_info_const(assets, generic) : NULL;
    if (!info || info->type != LDK_ASSET_TYPE_KEYFRAME_ANIMATION ||
        !assets->source || info->source_revision != assets->source->revision)
    {
      return false;
    }
    s_append_asset_reference(out, info->asset_path.buf);
  }
  break;

  case LDK_FIELD_RESOURCE_MESH:
    return false;

  default:
    return false;
  }

  return true;
}

static bool s_collect_entity_id_callback(LDKEntity entity, void *user)
{
  LDKSceneSaveContext *context = (LDKSceneSaveContext *)user;
  i32 scene_id;

  if (!context || !context->ok)
  {
    return false;
  }

  if (s_scene_entity_is_editor_only(entity))
  {
    return true;
  }

  scene_id = (i32)context->map.count;

  if (!s_map_push(&context->map, entity, scene_id))
  {
    s_result_error(context->result, "failed to allocate scene entity map");
    context->ok = false;
    return false;
  }

  return true;
}

static bool s_write_material_binding(LDKSceneSaveContext *context,
    const LDKMaterialDesc *material, LDKAssetMaterial material_asset,
    u64 material_revision, u32 indent)
{
  LDKMaterialIOContext io_context = s_material_io_context();
  LDKMaterialIOResult io_result;

  if (material_revision)
  {
    LDKAssetHandle handle = {material_asset.h};
    const LDKAssetInfo *info =
        ldk_asset_get_info_const(io_context.assets, handle);
    const LDKAssetMaterialData *data = ldk_asset_manager_material_get_const(
        io_context.assets, material_asset);
    LDKAssetPath asset_path;

    if (!info || !data || !io_context.assets->source ||
        info->source_revision != io_context.assets->source->revision ||
        !ldk_asset_path_set(&asset_path, info->asset_path.buf))
    {
      s_result_error(context->result, "invalid material asset reference");
      return false;
    }

    if (data->dirty && !ldk_asset_manager_material_save(
            &io_context, material_asset, &io_result))
    {
      s_result_error(context->result, io_result.error);
      return false;
    }

    s_append_indent(context->out, indent);
    x_strbuilder_append(context->out, "material_asset: ");
    s_append_asset_reference(context->out, asset_path.buf);
    x_strbuilder_append_char(context->out, '\n');
    return true;
  }

  if (!ldk_material_desc_write(&io_context, material,
          context->out, indent, &io_result))
  {
    s_result_error(context->result, io_result.error);
    return false;
  }

  return true;
}

static bool s_write_materials(LDKSceneSaveContext *context,
    const LDKMeshSource *mesh)
{
  u32 material_count;

  if (!context || !mesh)
  {
    return false;
  }

  material_count = ldk_mesh_source_material_count(mesh);
  if (material_count == 0)
  {
    material_count = 1;
  }

  if (material_count == 1)
  {
    return s_write_material_binding(context, &mesh->material,
        mesh->material_asset, mesh->material_revision, 6u);
  }

  s_append_indent(context->out, 6u);
  x_strbuilder_append(context->out, "materials:\n");

  for (u32 slot = 0; slot < material_count; slot++)
  {
    const LDKMaterialDesc *material;
    LDKAssetMaterial material_asset;
    u64 material_revision;

    if (slot == 0)
    {
      material = &mesh->material;
      material_asset = mesh->material_asset;
      material_revision = mesh->material_revision;
    }
    else
    {
      const LDKMeshSourceMaterialBinding *binding =
          ldk_mesh_source_additional_material_binding_const(mesh, slot);
      if (!binding)
      {
        s_result_error(context->result, "invalid mesh material binding");
        return false;
      }
      material = &binding->material;
      material_asset = binding->material_asset;
      material_revision = binding->material_revision;
    }

    s_append_indent(context->out, 7u);
    x_strbuilder_append_format(context->out, "- slot: %u\n", slot);
    if (!s_write_material_binding(context, material, material_asset,
            material_revision, 8u))
    {
      return false;
    }
  }

  return true;
}

/* Standard scene representation for an XArray of reflected structs. */
static bool s_write_array_field(LDKSceneSaveContext *context,
    const LDKComponentFieldMeta *field, const void *component, bool symbolic,
    u32 indent)
{
  const LDKArrayFieldMeta *array_meta = field->array_meta;
  const LDKComponentMeta *item_meta = array_meta && array_meta->element_meta
      ? array_meta->element_meta() : NULL;
  if (!item_meta || !item_meta->field_count) return false;
  XArray *const *array = (XArray *const *)((const u8 *)component + field->offset);
  u32 count = *array ? x_array_count(*array) : 0u;
  s_append_indent(context->out, indent);
  x_strbuilder_append_format(context->out, "%s:\n", field->name);
  for (u32 i = 0u; i < count; ++i)
  {
    const void *item = x_array_get(*array, i);
    if (!item) return false;
    bool first = true;
    for (u32 j = 0u; j < item_meta->field_count; ++j)
    {
      const LDKComponentFieldMeta *subfield = &item_meta->fields[j];
      if (!ldk_scene_component_field_is_serializable(item_meta, subfield))
        continue;
      s_append_indent(context->out, first ? indent + 1u : indent + 2u);
      x_strbuilder_append_format(context->out, "%s%s: ",
          first ? "- " : "", subfield->name);
      if (!s_write_field_value(context->out, &context->map,
              subfield, item, symbolic)) return false;
      x_strbuilder_append_char(context->out, '\n');
      first = false;
    }
    if (first) return false;
  }
  return true;
}

/* Terrain data use the existing heightfield TML schema, nested under the
 * component's fields node. Sample data is never routed through XSmallstr.
 * Prefix only the indentation: the encoded 16-bit samples are unchanged. */
static bool s_write_embedded_terrain(XStrBuilder *out,
    const LDKTerrainComponent *component)
{
  if (!out || !component) return false;
  LDKImageInfo image = {0};
  if (component->heightmap &&
      !ldk_image_get_info(component->heightmap, &image)) return false;
  char *text = NULL;
  if (!ldk_terrain_to_tml_with_surface_paint(&component->terrain,
          component->heightmap ? &image : NULL,
          component->vegetation_density
              ? (const u8 *const *)component->vegetation_density->samples
              : NULL, component->surface_paint, &text))
    return false;
  static const char header[] = "terrain:\n";
  if (strncmp(text, header, sizeof(header) - 1u) != 0)
  {
    free(text);
    return false;
  }
  /* s_write_component() puts fields at depth five. The terrain node is
   * a field child at depth six; source lines already have relative TML
   * indentation. Use the same two-spaces-per-level convention as the
   * other scene fields instead of a literal six-space prefix. */
  s_append_indent(out, 6u);
  x_strbuilder_append(out, "terrain:\n");
  const char *line = text + sizeof(header) - 1u;
  while (*line)
  {
    const char *newline = strchr(line, '\n');
    s_append_indent(out, 6u);
    if (newline)
    {
      x_strbuilder_append_substring(out, line,
          (size_t)(newline - line) + 1u);
      line = newline + 1u;
    }
    else
    {
      x_strbuilder_append(out, line);
      x_strbuilder_append_char(out, '\n');
      break;
    }
  }
  free(text);
  return true;
}

static bool s_write_component(LDKSceneSaveContext *context,
    LDKEntity entity, u32 component_type, bool *out_wrote_any)
{
  const LDKComponentMeta *meta;
  const void *component;
  u32 i;
  bool wrote_any_field;

  meta = ldk_scene_component_meta_find_by_type(
      context->game, component_type);

  if (!meta)
  {
    /* No metadata means the component's binary layout is unknown. */
    return true;
  }

  component = ldk_ecs_component_get_const(entity, component_type);
  if (!component)
  {
    return false;
  }

  s_append_indent(context->out, 4u);
  x_strbuilder_append_format(context->out, "- type: %u # %s\n",
      component_type, meta->name ? meta->name : "component");

  if (!ldk_ecs_component_is_enabled(entity, component_type))
  {
    s_append_indent(context->out, 5u);
    x_strbuilder_append(context->out, "enabled: false\n");
  }
  s_append_indent(context->out, 5u);
  x_strbuilder_append(context->out, "fields:\n");

  if (out_wrote_any)
  {
    *out_wrote_any = true;
  }

  wrote_any_field = false;
  if (component_type == LDK_COMPONENT_TYPE_TERRAIN)
  {
    if (!s_write_embedded_terrain(context->out,
            (const LDKTerrainComponent *)component))
    {
      s_result_error(context->result,
          "failed to serialize embedded terrain component");
      return false;
    }
    wrote_any_field = true;
  }
  if (component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE)
  {
    meta = ldk_scene_component_meta_find_by_type(
        context->game, LDK_COMPONENT_TYPE_MESH_SOURCE);
    if (!meta)
    {
      s_result_error(context->result, "mesh source metadata unavailable");
      return false;
    }
  }

  for (i = 0; i < meta->field_count; i++)
  {
    const LDKComponentFieldMeta *field = &meta->fields[i];

    if (!ldk_scene_component_field_is_serializable(meta, field))
    {
      continue;
    }

    if (field->type == LDK_FIELD_ARRAY)
    {
      if (!field->array_meta ||
          !s_write_array_field(context, field, component,
              !s_component_uses_engine_metadata(meta), 6u))
      {
        s_result_error_format(context->result,
            "failed to serialize component array: %s.%s", meta->name,
            field->name);
        return false;
      }
      wrote_any_field = true;
      continue;
    }

    s_append_indent(context->out, 6u);
    x_strbuilder_append_format(context->out, "%s: ", field->name);

    if (!s_write_field_value(
            context->out, &context->map, field, component,
            !s_component_uses_engine_metadata(meta)))
    {
      s_result_error_format(context->result,
          "failed to serialize component field: %s.%s", meta->name,
          field->name);
      return false;
    }

    x_strbuilder_append_char(context->out, '\n');
    wrote_any_field = true;
  }

  if (component_type == LDK_COMPONENT_TYPE_MESH_SOURCE ||
      component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE)
  {
    if (!s_write_materials(context, component))
    {
      return false;
    }
    wrote_any_field = true;
  }

  if (component_type == LDK_COMPONENT_TYPE_KEYFRAME_ANIMATION_SOURCE)
  {
    const LDKKeyFrameAnimationSource *source = component;
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    s_append_indent(context->out, 6u);
    x_strbuilder_append(context->out, "animations:\n");
    for (u32 index = 0; index < source->animation_count; ++index)
    {
      LDKAssetHandle handle = {.h = source->animations[index].h};
      const LDKAssetInfo *info = assets
          ? ldk_asset_get_info_const(assets, handle) : NULL;
      if (!info || info->type != LDK_ASSET_TYPE_KEYFRAME_ANIMATION ||
          !assets->source || info->source_revision != assets->source->revision)
      {
        s_result_error(context->result, "invalid animation asset in source");
        return false;
      }
      s_append_indent(context->out, 7u);
      x_strbuilder_append(context->out, "- path: ");
      s_append_asset_reference(context->out, info->asset_path.buf);
      x_strbuilder_append_char(context->out, '\n');
    }
    wrote_any_field = true;
  }


  if (component_type == LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE)
  {
    const LDKInstancedMeshSource *source = component;
    s_append_indent(context->out, 6u);
    x_strbuilder_append(context->out, "instances:\n");
    for (u32 instance = 0; instance < source->instance_count; ++instance)
    {
      s_append_indent(context->out, 7u);
      x_strbuilder_append(context->out, "- transform: ");
      for (u32 element = 0; element < 16; ++element)
      {
        x_strbuilder_append_format(context->out, "%s%#.9g",
            element ? ", " : "",
            (double)source->instances[instance].m[element]);
      }
      x_strbuilder_append_char(context->out, '\n');
    }
  }

  if (!wrote_any_field)
  {
    s_append_indent(context->out, 6u);
    x_strbuilder_append(context->out, "# no serializable fields\n");
  }

  return true;
}

static bool s_write_entity_callback(LDKEntity entity, void *user)
{
  LDKSceneSaveContext *context = (LDKSceneSaveContext *)user;
  i32 scene_id;
  LDKEntity parent;
  i32 parent_id;
  u32 component_count;
  u32 i;
  bool wrote_any_component;

  if (!context || !context->ok)
  {
    return false;
  }

  if (s_scene_entity_is_editor_only(entity))
  {
    return true;
  }

  if (!s_map_find_id_by_entity(&context->map, entity, &scene_id))
  {
    s_result_error(context->result, "failed to find serialized entity id");
    context->ok = false;
    return false;
  }

  s_append_indent(context->out, 2u);
  x_strbuilder_append_format(context->out, "- entity: %d\n", scene_id);

  parent = ldk_transform_get_parent(entity);
  parent_id = LDK_SCENE_NULL_ENTITY_ID;

  if (!x_handle_is_null(parent) &&
      !(context->prefab && s_entity_equal(entity, context->root)) &&
      !s_map_find_id_by_entity(&context->map, parent, &parent_id))
  {
    s_result_error(
        context->result, "entity parent was not found in scene map");
    context->ok = false;
    return false;
  }

  s_append_indent(context->out, 3u);
  x_strbuilder_append_format(context->out, "parent: %d\n", parent_id);

  s_append_indent(context->out, 3u);
  x_strbuilder_append_format(context->out, "flags: %u\n",
      (u32)ldk_entity_flags_get(ldk_ecs_entity_registry_get(), entity));
  s_append_indent(context->out, 3u);
  x_strbuilder_append_format(context->out, "layer: %u\n",
      (u32)ldk_entity_layer_get(ldk_ecs_entity_registry_get(), entity));

  {
    const char *name = ldk_ecs_entity_name_get(entity);

    if (name && name[0])
    {
      s_append_indent(context->out, 3u);
      x_strbuilder_append(context->out, "name: ");
      ldki_tml_write_string(context->out, name);
      x_strbuilder_append_char(context->out, '\n');
    }
  }

  s_append_indent(context->out, 3u);
  x_strbuilder_append_format(context->out, "name_hash: \"0x%016" PRIx64 "\"\n",
      ldk_ecs_entity_name_hash_get(entity));

#ifdef LDK_EDITOR
  /* Persist prefab origin only in the containing scene. The root of a
   * prefab asset must not refer back to the file being written. */
  if (!context->prefab || !s_entity_equal(entity, context->root))
  {
    LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
    const LDKEntityInfo *info = registry
        ? ldk_entity_info_get(registry, entity) : NULL;
    if (info && info->prefab_source_valid)
    {
      LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
      LDKAssetHandle handle = {.h = info->prefab_source};
      const LDKAssetInfo *asset = assets
          ? ldk_asset_get_info_const(assets, handle) : NULL;
      if (asset && asset->type == LDK_ASSET_TYPE_PREFAB &&
          asset->asset_path.buf[0])
      {
        s_append_indent(context->out, 3u);
        x_strbuilder_append(context->out, "prefab_source: ");
        s_append_asset_reference(context->out, asset->asset_path.buf);
        x_strbuilder_append_char(context->out, '\n');
      }
    }
  }
#endif

  s_append_indent(context->out, 3u);
  x_strbuilder_append(context->out, "components:\n");

  component_count = ldk_ecs_entity_component_count(entity);
  wrote_any_component = false;

  for (i = 0; i < component_count; i++)
  {
    u32 component_type;

    if (!ldk_ecs_entity_component_type_at(entity, i, &component_type))
    {
      s_result_error(context->result,
          "failed to enumerate entity component");
      context->ok = false;
      return false;
    }

    if (!s_write_component(
            context, entity, component_type, &wrote_any_component))
    {
      context->ok = false;
      return false;
    }
  }

  if (!wrote_any_component)
  {
    s_append_indent(context->out, 4u);
    x_strbuilder_append(context->out, "# no serializable components\n");
  }

  return true;
}

static bool s_write_systems(LDKSceneSaveContext *context,
    const LDKSceneSystems *systems)
{
  if (!systems || !systems->count)
  {
    return true;
  }
  x_strbuilder_append(context->out, "  systems:\n");
  for (u32 i = 0; i < systems->count; ++i)
  {
    const LDKSystemMeta *meta =
        s_system_meta_find(context->game, systems->ids[i]);
    u32 size = systems->data_sizes ? systems->data_sizes[i] : 0;
    LDKSystemDesc desc = {0};
    LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
    if (registry &&
        ldk_system_registry_find_by_id(registry, systems->ids[i], &desc) &&
        size != desc.data_size)
    {
      s_result_error(context->result, "scene system data has not been prepared");
      return false;
    }
    x_strbuilder_append_format(context->out,
        "    - id: \"0x%016" PRIx64 "\"\n", systems->ids[i]);

    if (!size)
    {
      continue;
    }
    if (!systems->data || !systems->data[i] ||
        !s_system_meta_validate(meta, size))
    {
      s_result_error(context->result,
          "missing or incompatible system field metadata");
      return false;
    }
    x_strbuilder_append(context->out, "      data:\n");
    for (u32 j = 0; j < meta->field_count; ++j)
    {
      const LDKComponentFieldMeta *field = &meta->fields[j];
      if (!s_system_field_is_serializable(field))
      {
        continue;
      }
      if (field->type == LDK_FIELD_ARRAY)
      {
        if (!s_write_array_field(context, field, systems->data[i], true, 4u))
        {
          s_result_error(context->result, "failed to serialize system array");
          return false;
        }
        continue;
      }
      x_strbuilder_append_format(context->out, "        %s: ", field->name);
      if (!s_write_field_value(
              context->out, &context->map, field, systems->data[i], true))
      {
        s_result_error_format(context->result,
            "failed to serialize system field: %s.%s",
            meta->name ? meta->name : "<unnamed system>", field->name);
        return false;
      }
      x_strbuilder_append_char(context->out, '\n');
    }
  }
  return true;
}

static void s_write_scene_scripts(XStrBuilder *out,
    const LDKSceneProperties *properties, const LDKSceneEntityMap *map)
{
  if (properties->script_count)
  {
    x_strbuilder_append(out, "    scripts:\n");
    for (u32 i = 0; i < properties->script_count; ++i)
    {
      x_strbuilder_append(out, "      - path: ");
      s_append_asset_reference(out, properties->scripts[i].buf);
      x_strbuilder_append(out, "\n");
      bool header = false;
      for (u32 j = 0; j < properties->script_value_count; ++j)
      {
        const LDKSceneScriptValue *v = &properties->script_values[j];
        if (v->script_index != i) continue;
        if (!header) { x_strbuilder_append(out, "        variables:\n"); header = true; }
        x_strbuilder_append_format(out, "          - id: %u\n            type: %u\n",
            v->variable_id, v->type);
        if (v->type == LDK_FIELD_ENTITY)
        {
          x_strbuilder_append(out, "            entity: ");
          /* Deleted or excluded entities become explicit null, never a name lookup. */
          if (!s_write_scene_entity_reference(out, map, v->entity))
            x_strbuilder_append_format(out, "%d", LDK_SCENE_NULL_ENTITY_ID);
        }
        else
        {
          x_strbuilder_append(out, "            value: ");
          if (ldk_script_type_is_asset(v->type) && v->value[0])
            s_append_asset_reference(out, v->value);
          else ldki_tml_write_string(out, v->value);
        }
        x_strbuilder_append(out, "\n");
      }
    }
  }
}

static bool s_scene_to_tml(XStrBuilder *out,
    const LDKSceneSystems *systems, LDKSceneResult *result)
{
  LDKGame *game;
  LDKSceneSaveContext context;
  const LDKSceneProperties *properties;

  if (result)
  {
    ldk_scene_result_clear(result);
  }

  if (!out)
  {
    s_result_error(result, "invalid scene serialization arguments");
    return false;
  }

  game = ldk_game_get();
  if (!game || !game->metadata_count || !game->metadata_get)
  {
    s_result_error(result, "game component metadata is not available");
    return false;
  }

  memset(&context, 0, sizeof(context));
  context.game = game;
  context.result = result;
  context.out = out;
  context.ok = true;

  x_strbuilder_clear(out);

  if (!ldk_ecs_entity_foreach(s_collect_entity_id_callback, &context))
  {
    s_result_error(result, "ECS registries are not available");
    return false;
  }

  if (!context.ok)
  {
    s_map_free(&context.map);
    return false;
  }

  properties = ldk_scene_properties_get();

  x_strbuilder_append(out, "scene:\n");
  x_strbuilder_append_format(
      out, "  version: %u\n", LDK_SCENE_TML_VERSION);
  x_strbuilder_append(out, "  properties:\n");
  x_strbuilder_append_format(out, "    ambient_sky_color: %u\n",
      properties->ambient_sky_color);
  x_strbuilder_append_format(out, "    ambient_ground_color: %u\n",
      properties->ambient_ground_color);
  x_strbuilder_append_format(out, "    ambient_intensity: %#.9g\n",
      (double)properties->ambient_intensity);
  if (properties->environment_map.length)
  {
    x_strbuilder_append(out, "    environment_map: ");
    s_append_asset_reference(out, properties->environment_map.buf);
    x_strbuilder_append(out, "\n");
  }
  x_strbuilder_append_format(out, "    environment_intensity: %#.9g\n",
      (double)properties->environment_intensity);
  x_strbuilder_append_format(out, "    fog_enabled: %s\n",
      properties->fog_enabled ? "true" : "false");
  x_strbuilder_append_format(out, "    fog_color: %u\n", properties->fog_color);
  x_strbuilder_append_format(out, "    fog_density: %#.9g\n",
      (double)properties->fog_density);
  x_strbuilder_append_format(out, "    fog_start: %#.9g\n",
      (double)properties->fog_start);
  s_write_scene_scripts(out, properties, &context.map);
  x_strbuilder_append(out, "  entities:\n");

  if (!ldk_ecs_entity_foreach(s_write_entity_callback, &context))
  {
    s_map_free(&context.map);
    s_result_error(result, "ECS registries are not available");
    return false;
  }

  if (context.ok && !s_write_systems(&context, systems))
  {
    context.ok = false;
  }
  s_map_free(&context.map);
  return context.ok;
}

bool ldk_scene_to_tml(XStrBuilder *out, LDKSceneResult *result)
{
  return s_scene_to_tml(out, NULL, result);
}

bool ldk_scene_to_tml_with_systems(XStrBuilder *out,
    const LDKSceneSystems *systems, LDKSceneResult *result)
{
  if (!systems)
  {
    s_result_error(result, "invalid scene systems argument");
    return false;
  }
  return s_scene_to_tml(out, systems, result);
}

static bool s_collect_prefab_hierarchy(LDKSceneSaveContext *context)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();

  if (!context || !registry || x_handle_is_null(context->root) ||
      !ldk_entity_is_alive(registry, context->root) ||
      s_scene_entity_is_editor_only(context->root) ||
      !s_map_push(&context->map, context->root, 0))
  {
    return false;
  }

  for (u32 index = 0; index < context->map.count; ++index)
  {
    const LDKTransform *transform = ldk_ecs_component_get_const(
        context->map.entries[index].entity, LDK_COMPONENT_TYPE_TRANSFORM);
    LDKEntity child = transform ? transform->first_child : x_handle_null();
    while (!x_handle_is_null(child))
    {
      const LDKTransform *child_transform = ldk_ecs_component_get_const(
          child, LDK_COMPONENT_TYPE_TRANSFORM);
      i32 existing_id;
      if (!child_transform)
      {
        s_result_error(context->result,
            "prefab hierarchy contains an invalid child");
        return false;
      }
      if (!s_scene_entity_is_editor_only(child) &&
          !s_map_find_id_by_entity(&context->map, child, &existing_id) &&
          !s_map_push(&context->map, child, (i32)context->map.count))
      {
        s_result_error(context->result,
            "failed to allocate prefab entity map");
        return false;
      }
      child = child_transform->next_sibling;
    }
  }
  return true;
}

bool ldk_prefab_to_tml(
    LDKEntity root, XStrBuilder *out, LDKSceneResult *result)
{
  LDKSceneSaveContext context = {0};

  if (result)
  {
    ldk_scene_result_clear(result);
  }
  context.game = ldk_game_get();
  context.result = result;
  context.out = out;
  context.root = root;
  context.prefab = true;
  context.ok = true;
  if (!out || !context.game || !context.game->metadata_count ||
      !context.game->metadata_get || !s_collect_prefab_hierarchy(&context))
  {
    if (!result || result->ok)
    {
      s_result_error(result, "invalid prefab serialization context");
    }
    s_map_free(&context.map);
    return false;
  }

  x_strbuilder_clear(out);
  x_strbuilder_append(out, "prefab:\n");
  x_strbuilder_append_format(
      out, "  version: %u\n", LDK_SCENE_TML_VERSION);
  x_strbuilder_append(out, "  root: 0\n");
  x_strbuilder_append(out, "  entities:\n");
  for (u32 i = 0; i < context.map.count && context.ok; ++i)
  {
    (void)s_write_entity_callback(context.map.entries[i].entity, &context);
  }
  s_map_free(&context.map);
  return context.ok;
}

static bool s_file_write_text(const char *path, const char *text)
{
  FILE *file;
  size_t length;

  if (!path || !text)
  {
    return false;
  }

  file = fopen(path, "wb");
  if (!file)
  {
    return false;
  }

  length = strlen(text);
  if (fwrite(text, 1u, length, file) != length)
  {
    fclose(file);
    return false;
  }

  return fclose(file) == 0;
}

bool ldk_scene_save_tml_file(
    const char *path, LDKSceneResult *result)
{
  XStrBuilder *builder;
  bool ok;

  if (result)
  {
    ldk_scene_result_clear(result);
  }

  if (!path)
  {
    s_result_error(result, "invalid scene save path");
    return false;
  }

  builder = x_strbuilder_create();
  if (!builder)
  {
    s_result_error(result, "failed to create TML string builder");
    return false;
  }

  if (!ldk_scene_to_tml(builder, result))
  {
    x_strbuilder_destroy(builder);
    return false;
  }

  LDKAssetSource *registry_source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  if (registry_source && !ldk_asset_source_registry_flush(registry_source))
  {
    x_strbuilder_destroy(builder);
    s_result_error(result, "failed to save asset GUID registry");
    return false;
  }

  ok = s_file_write_text(path, x_strbuilder_to_string(builder));
  x_strbuilder_destroy(builder);

  if (ok && registry_source)
    ldk_asset_source_registry_touch(registry_source);

  if (!ok)
  {
    s_result_error(result, "failed to write scene TML file");
    return false;
  }

  return true;
}

bool ldk_prefab_save_tml_file(
    LDKEntity root, const char *path, LDKSceneResult *result)
{
  XStrBuilder *builder;
  bool ok;

  if (!path)
  {
    s_result_error(result, "invalid prefab save path");
    return false;
  }
  builder = x_strbuilder_create();
  if (!builder)
  {
    s_result_error(result, "failed to create prefab TML string builder");
    return false;
  }
  LDKAssetSource *registry_source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  XFSPath physical = {0};
  LDKAssetPath relative = {0};
  bool editable = registry_source && registry_source->registry_manifest_path.length;
  if (editable && (!x_fs_path_set(&physical, path) ||
          !ldk_asset_source_path_from_filesystem(
              registry_source, &physical, &relative)))
  {
    x_strbuilder_destroy(builder);
    s_result_error(result, "prefab path must be inside the project runtree");
    return false;
  }
  bool created = editable && !x_fs_path_exists(&physical);
  ok = ldk_prefab_to_tml(root, builder, result) &&
      (!registry_source || ldk_asset_source_registry_flush(registry_source));
  if (ok && editable && !created &&
      !ldk_asset_source_registry_register_path(
          registry_source, relative.buf, false, false))
  {
    s_result_error(result, "failed to register prefab asset GUID");
    ok = false;
  }
  if (ok)
  {
    ok = s_file_write_text(path, x_strbuilder_to_string(builder));
    if (ok && created && !ldk_asset_source_registry_register_path(
            registry_source, relative.buf, false, true))
    {
      s_result_error(result, "failed to register prefab asset GUID");
      ok = false;
    }
    if (!ok && created && x_fs_path_exists(&physical) &&
        !x_fs_file_delete(physical.buf))
      ldk_log_error("Failed to remove unsuccessful prefab creation: '%s'.\n", path);
  }
  x_strbuilder_destroy(builder);
  if (ok && registry_source && !editable)
    ldk_asset_source_registry_touch(registry_source);
  if (!ok && (!result || result->ok))
  {
    s_result_error(result, "failed to write prefab TML file");
  }
  return ok;
}

#endif // LDK_EDITOR
