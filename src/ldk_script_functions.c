#include "ldk_script_runtime.h"
#include "ldk_script_ui_canvas.h"
#include "ldk_engine_internal.h"
#include <ldk.h>
#include <ldk_scene.h>
#include <component/ldk_particle_emitter.h>
#include <component/ldk_camera.h>
#include <component/ldk_line.h>
#include <component/ldk_trail.h>
#include <ldk_raycast.h>
#include <ldk_spatial_query.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_instanced_mesh_source.h>
#include <ldk_mesh_asset.h>
#include <ldk_image.h>
#include <component/ldk_terrain_component.h>
#include <ldk_debug_draw.h>
#include <module/ldk_audio.h>
#include <module/ldk_renderer.h>
#include <module/ldk_ui.h>
#include <ldk_ttf.h>
#include <ldk_material_asset.h>
#include <ldk_skybox_asset.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>
#include <component/ldk_transform.h>
#include <stdx/stdx_string.h>
#include <inttypes.h>
#include <math.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct LDKScriptMeshBuilder
{
  struct LDKScriptMeshBuilder *next;
  u64 id;
  LDKMeshData mesh;
  u32 vertex_capacity;
  u32 index_capacity;
};

struct LDKScriptProceduralAsset
{
  struct LDKScriptProceduralAsset *next;
  LDKAssetHandle asset;
  LDKAssetType type;
  u8 *pending_pixels; /* Image-only, allocated on first edit. */
};

struct LDKScriptAudioVoice
{
  struct LDKScriptAudioVoice *next;
  u64 id;
  LDKAudioVoice voice;
};

typedef enum LDKScriptDebugKind
{
  S_DEBUG_LINE, S_DEBUG_ARROW, S_DEBUG_BOX, S_DEBUG_SPHERE,
  S_DEBUG_CIRCLE, S_DEBUG_CONE, S_DEBUG_AXES, S_DEBUG_FRUSTUM
} LDKScriptDebugKind;

struct LDKScriptDebugShape
{
  LDKScriptDebugKind kind;
  Vec3 a, b;
  Mat4 matrix;
  float height, radius, thickness;
  u32 segments, color;
  bool depth_test;
};

struct LDKScriptRandomGenerator
{
  struct LDKScriptRandomGenerator *next;
  u64 id;
  u64 state;
};

static bool s_ui_mouse_capture, s_ui_keyboard_capture;
static u64 s_builder_next_id;
static u64 s_random_next_id;
static u64 s_voice_next_id;
static LDKAudio *s_script_audio(void);

LDKAssetMesh ldk_script_mesh_load(const char *path)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  return assets ? ldk_asset_manager_mesh_load_shared(assets, path, NULL) :
      (LDKAssetMesh){x_handle_null()};
}

LDKAssetMaterial ldk_script_material_load(const char *path)
{
  LDKMaterialIOContext context = {.assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER)};
  return context.assets ? ldk_asset_manager_material_load_shared(&context, path, NULL) :
      (LDKAssetMaterial){x_handle_null()};
}

LDKAssetSkybox ldk_script_skybox_load(const char *path)
{
  LDKSkyboxIOContext context = {.assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER)};
  return context.assets ? ldk_asset_manager_skybox_load_shared(&context, path, NULL) :
      (LDKAssetSkybox){x_handle_null()};
}

bool ldk_script_material_is_alive(LDKAssetMaterial asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  return assets && ldk_asset_manager_material_get_const(assets, asset) != NULL;
}

bool ldk_script_skybox_is_alive(LDKAssetSkybox asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  return assets && ldk_asset_manager_skybox_get_const(assets, asset) != NULL;
}

bool ldk_script_audio_play(LDKAssetAudio asset)
{
  LDKAudio *audio = ldk_module_get(LDK_MODULE_AUDIO);
  return audio && ldk_audio_voice_is_alive(audio, ldk_audio_asset_play(audio, asset, NULL));
}

bool ldk_script_image_size(LDKAssetImage asset, u32 *width, u32 *height)
{
  if (!width || !height) return false;
  *width = *height = 0u;
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKAssetImageData *data = assets ? ldk_asset_manager_image_get_const(assets, asset) : NULL;
  if (!data || !data->image) return false;
  *width = ldk_image_get_width(data->image);
  *height = ldk_image_get_height(data->image);
  return true;
}

u32 ldk_script_atlas_region_count(LDKAssetTextureAtlas asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKAssetTextureAtlasData *data = assets ?
      ldk_asset_manager_texture_atlas_get_const(assets, asset) : NULL;
  return data ? data->atlas.region_count : 0u;
}

LDKAssetImage ldk_script_atlas_image(LDKAssetTextureAtlas asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKAssetTextureAtlasData *data = assets ?
      ldk_asset_manager_texture_atlas_get_const(assets, asset) : NULL;
  return data ? data->image : (LDKAssetImage){x_handle_null()};
}

static const LDKAssetTextureAtlasData *s_script_atlas_data(LDKAssetTextureAtlas asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  return assets ? ldk_asset_manager_texture_atlas_get_const(assets, asset) : NULL;
}

u64 ldk_script_atlas_region_id(LDKAssetTextureAtlas asset, u32 index)
{
  const LDKAssetTextureAtlasData *data = s_script_atlas_data(asset);
  return data && index < data->atlas.region_count ? data->atlas.regions[index].id : 0u;
}

u64 ldk_script_atlas_region_find(LDKAssetTextureAtlas asset, const char *name)
{
  const LDKAssetTextureAtlasData *data = s_script_atlas_data(asset);
  if (!data || !name || !name[0]) return 0u;
  for (u32 i = 0; i < data->atlas.region_count; ++i)
    if (!strcmp(data->atlas.regions[i].name, name)) return data->atlas.regions[i].id;
  return 0u;
}

bool ldk_script_atlas_region_info(LDKAssetTextureAtlas asset, u64 region,
    Vec4 *rect, Vec2 *pivot)
{
  if (rect) *rect = (Vec4){0};
  if (pivot) *pivot = (Vec2){0};
  const LDKAssetTextureAtlasData *data = s_script_atlas_data(asset);
  const LDKTextureAtlasRegion *entry = data ?
      ldk_texture_atlas_region_find_const(&data->atlas, region) : NULL;
  if (!entry || !rect || !pivot) return false;
  *rect = (Vec4){(float)entry->x, (float)entry->y, (float)entry->width, (float)entry->height};
  *pivot = (Vec2){entry->pivot_x, entry->pivot_y};
  return true;
}

bool ldk_script_atlas_region_uv(LDKAssetTextureAtlas asset, u64 region, Vec4 *uv)
{
  if (!uv) return false;
  *uv = (Vec4){0};
  const LDKAssetTextureAtlasData *data = s_script_atlas_data(asset);
  const LDKTextureAtlasRegion *entry = data ?
      ldk_texture_atlas_region_find_const(&data->atlas, region) : NULL;
  u32 width, height;
  float values[4];
  if (!entry || !ldk_script_image_size(data->image, &width, &height) ||
      !ldk_texture_atlas_region_uv(entry, width, height, values)) return false;
  *uv = (Vec4){values[0], values[1], values[2], values[3]};
  return true;
}

/* Validation and editing do not acquire assets. Resolve only at execution. */

u32 ldk_script_component_type_find(const char *name)
{
  if (!name || !name[0]) return 0;
  const LDKGame *game = ldki_engine_game_metadata_get();
  for (u32 pass = 0; pass < 2; ++pass)
  {
    u32 count = pass ? ldk_engine_component_metadata_count() :
        game && game->metadata_count && game->metadata_get ? game->metadata_count() : 0;
    for (u32 i = 0; i < count; ++i)
    {
      const LDKComponentMeta *meta = pass ? ldk_engine_component_metadata_get(i) : game->metadata_get(i);
      if (meta && meta->name && !strcmp(meta->name, name)) return ldk_scene_component_meta_runtime_type(meta);
    }
  }
  return 0;
}

/* The canonical keycode list is also used by the editor's enum selector. */
static bool s_script_keycode(const char *name, LDKKeycode *out)
{
  if (!name || !out) return false;
#define X(key, label, value) \
  if ((value) != 0 && (value) < LDK_NUM_KEYCODES && !strcmp(name, #key)) \
  { *out = key; return true; }
  LDK_KEYBOARD_KEYCODES
#undef X
  return false;
}

static bool s_script_mouse_button(const char *name, LDKMouseButton *out)
{
  static const char *names[] = {"LDK_MOUSE_BUTTON_LEFT", "LDK_MOUSE_BUTTON_RIGHT",
      "LDK_MOUSE_BUTTON_MIDDLE", "LDK_MOUSE_BUTTON_EXTRA_0", "LDK_MOUSE_BUTTON_EXTRA_1"};
  if (!name || !out) return false;
  for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
    if (!strcmp(name, names[i])) { *out = (LDKMouseButton)i; return true; }
  return false;
}

#define S_SCRIPT_KEY(name, query) \
  bool name(const char *key) \
  { \
    LDKKeycode code; \
    if (!s_script_keycode(key, &code)) return false; \
    LDKKeyboardState state; \
    ldk_input_keyboard_state_get(&state); \
    return query(&state, code); \
  }
S_SCRIPT_KEY(ldk_script_key_is_pressed, ldk_input_keyboard_key_is_pressed)
S_SCRIPT_KEY(ldk_script_key_down, ldk_input_keyboard_key_down)
S_SCRIPT_KEY(ldk_script_key_up, ldk_input_keyboard_key_up)
#undef S_SCRIPT_KEY

#define S_SCRIPT_MOUSE(name, query) \
  bool name(const char *button) \
  { \
    LDKMouseButton code; \
    if (!s_script_mouse_button(button, &code)) return false; \
    LDKMouseState state; \
    ldk_input_mouse_state_get(&state); \
    return query(&state, code); \
  }
S_SCRIPT_MOUSE(ldk_script_mouse_is_pressed, ldk_input_mouse_button_is_pressed)
S_SCRIPT_MOUSE(ldk_script_mouse_down, ldk_input_mouse_button_down)
S_SCRIPT_MOUSE(ldk_script_mouse_up, ldk_input_mouse_button_up)
#undef S_SCRIPT_MOUSE

i32 ldk_script_mouse_wheel_delta(void)
{
  LDKMouseState state;
  ldk_input_mouse_state_get(&state);
  return ldk_input_mouse_wheel_delta(&state);
}

Vec2 ldk_script_mouse_position(void)
{
  LDKMouseState state;
  ldk_input_mouse_state_get(&state);
  LDKPoint point = ldk_input_mouse_cursor(&state);
  return (Vec2){(float)point.x, (float)point.y};
}

Vec2 ldk_script_mouse_delta(void)
{
  LDKMouseState state;
  ldk_input_mouse_state_get(&state);
  LDKPoint point = ldk_input_mouse_cursor_relative(&state);
  return (Vec2){(float)point.x, (float)point.y};
}

bool ldk_script_component_add(LDKEntity entity, u32 component_type)
{
  component_type = ldki_builtin_component_type_from_serialized(component_type);
  return ldk_ecs_component_add(entity, component_type, NULL) != NULL;
}

bool ldk_script_component_has(LDKEntity entity, u32 component_type)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  component_type = ldki_builtin_component_type_from_serialized(component_type);
  return registry && ldk_entity_component_has(registry, entity, component_type);
}

u64 ldk_script_entity_name_hash(LDKEntity entity)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  return registry ? ldk_entity_name_hash_get(registry, entity) : 0u;
}

static const LDKTransform *s_script_transform(LDKEntity entity)
{
  return ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_TRANSFORM);
}

LDKEntity ldk_script_first_child(LDKEntity entity)
{
  const LDKTransform *transform = s_script_transform(entity);
  return transform ? transform->first_child : x_handle_null();
}

LDKEntity ldk_script_next_sibling(LDKEntity entity)
{
  const LDKTransform *transform = s_script_transform(entity);
  return transform ? transform->next_sibling : x_handle_null();
}

u32 ldk_script_child_count(LDKEntity entity)
{
  u32 count = 0;
  for (LDKEntity child = ldk_script_first_child(entity); !x_handle_is_null(child);
      child = ldk_script_next_sibling(child)) ++count;
  return count;
}

LDKEntity ldk_script_child_at(LDKEntity entity, u32 index)
{
  LDKEntity child = ldk_script_first_child(entity);
  while (index && !x_handle_is_null(child))
  {
    child = ldk_script_next_sibling(child);
    --index;
  }
  return child;
}

static bool s_script_entity_matches(const LDKEntityInfo *info, u64 hash)
{
  return info && hash && info->name_hash == hash &&
      !(info->internal_flags & (LDK_ENTITY_INTERNAL_EDITOR | LDK_ENTITY_INTERNAL_PENDING_DELETE));
}

typedef struct LDKScriptEntityReference
{
  u64 hash;
  LDKEntity entity;
  bool ambiguous;
} LDKScriptEntityReference;

static bool s_script_entity_reference_visit(LDKEntity entity, LDKEntityInfo *info, void *user)
{
  LDKScriptEntityReference *reference = user;
  if (!s_script_entity_matches(info, reference->hash)) return true;
  if (!x_handle_is_null(reference->entity))
  {
    reference->ambiguous = true;
    return false;
  }
  reference->entity = entity;
  return true;
}

LDKEntity ldk_script_entity_get(LDKEntity entity)
{
  return entity;
}

LDKEntity ldk_script_entity_reference_resolve(const char *name)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  LDKScriptEntityReference reference = {.hash = ldk_entity_name_hash(name),
      .entity = x_handle_null()};
  if (registry && reference.hash)
    ldk_entity_foreach(registry, s_script_entity_reference_visit, &reference);
  return reference.ambiguous ? x_handle_null() : reference.entity;
}

LDKEntity ldk_script_child_find(LDKEntity entity, const char *name)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  u64 hash = ldk_entity_name_hash(name);
  LDKEntity found = x_handle_null();
  if (!registry || !hash) return found;
  for (LDKEntity child = ldk_script_first_child(entity); !x_handle_is_null(child);
      child = ldk_script_next_sibling(child))
  {
    if (!s_script_entity_matches(ldk_entity_info_get(registry, child), hash)) continue;
    if (!x_handle_is_null(found)) return x_handle_null();
    found = child;
  }
  return found;
}

bool ldk_script_world_position_get(LDKEntity entity, Vec3 *position)
{
  return ldk_transform_get_world_position(entity, position);
}

bool ldk_script_world_rotation_get(LDKEntity entity, Quat *rotation)
{
  return ldk_transform_get_world_rotation(entity, rotation);
}

bool ldk_script_world_rotation_set(LDKEntity entity, Quat rotation)
{
  return ldk_transform_set_world_rotation(entity, rotation);
}

bool ldk_script_world_position_set(LDKEntity entity, Vec3 position)
{
  return ldk_transform_set_world_position(entity, position);
}

bool ldk_script_scene_ambient_set(u32 sky_color, u32 ground_color, float intensity)
{
  LDKSceneProperties properties = *ldk_scene_properties_get();
  properties.ambient_sky_color = sky_color;
  properties.ambient_ground_color = ground_color;
  properties.ambient_intensity = intensity;
  return ldk_scene_properties_set(&properties);
}

bool ldk_script_scene_fog_set(bool enabled, u32 color, float density, float start)
{
  LDKSceneProperties properties = *ldk_scene_properties_get();
  properties.fog_enabled = enabled;
  properties.fog_color = color;
  properties.fog_density = density;
  properties.fog_start = start;
  return ldk_scene_properties_set(&properties);
}

static LDKMeshSource *s_script_mesh_source(LDKEntity entity)
{
  LDKMeshSource *mesh = ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_MESH_SOURCE);
  if (!mesh)
  {
    LDKInstancedMeshSource *source = ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE);
    if (source) mesh = &source->source;
  }
  return mesh;
}

bool ldk_script_mesh_material_set(LDKEntity entity, u32 slot, LDKAssetMaterial asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  LDKMeshSource *mesh = s_script_mesh_source(entity);
  return assets && mesh && ldk_mesh_source_set_material_asset_at(mesh, assets, slot, asset);
}

bool ldk_script_mesh_set(LDKEntity entity, LDKAssetMesh asset)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  LDKMeshSource *mesh = s_script_mesh_source(entity);
  if (!assets || !mesh || !ldk_asset_manager_mesh_data_at(assets, asset, 0u)) return false;
  return ldk_mesh_source_set_data(mesh, asset) && ldk_mesh_source_materials_sync(mesh, assets);
}

bool ldk_script_mesh_index_set(LDKEntity entity, u32 index)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  LDKMeshSource *mesh = s_script_mesh_source(entity);
  return assets && mesh && ldk_mesh_source_set_mesh_index(mesh, assets, index);
}

u32 ldk_script_mesh_material_count(LDKEntity entity)
{
  return ldk_mesh_source_material_count(s_script_mesh_source(entity));
}

static LDKAssetMesh s_script_mesh_primitive_get(LDKMeshPrimitive primitive)
{
  LDKAssetManager *assets = ldk_engine_is_initialized() ?
      ldk_module_get(LDK_MODULE_ASSET_MANAGER) : NULL;
  return ldk_mesh_primitive_asset_get(assets, primitive);
}

LDKAssetMesh ldk_script_mesh_cube_get(void)
{
  return s_script_mesh_primitive_get(LDK_MESH_PRIMITIVE_CUBE);
}

LDKAssetMesh ldk_script_mesh_cone_get(void)
{
  return s_script_mesh_primitive_get(LDK_MESH_PRIMITIVE_CONE);
}

LDKAssetMesh ldk_script_mesh_sphere_get(void)
{
  return s_script_mesh_primitive_get(LDK_MESH_PRIMITIVE_SPHERE);
}

LDKAssetMesh ldk_script_mesh_capsule_get(void)
{
  return s_script_mesh_primitive_get(LDK_MESH_PRIMITIVE_CAPSULE);
}

LDKAssetMesh ldk_script_mesh_plane_get(void)
{
  return s_script_mesh_primitive_get(LDK_MESH_PRIMITIVE_PLANE);
}

LDKAssetMesh ldk_script_mesh_quad_get(void)
{
  return s_script_mesh_primitive_get(LDK_MESH_PRIMITIVE_QUAD);
}

static bool s_script_vec3_finite(Vec3 value)
{
  return isfinite(value.x) && isfinite(value.y) && isfinite(value.z);
}

/* Procedural resources are local to the currently executing script instance.
 * Their CPU data and assets are released even if Scene.Start or Stop fails. */
#define S_SCRIPT_MESH_VERTEX_LIMIT 1048576u
#define S_SCRIPT_MESH_INDEX_LIMIT 3145728u

static LDKAssetManager *s_procedural_manager(void)
{
  return ldk_engine_is_initialized() ? ldk_module_get(LDK_MODULE_ASSET_MANAGER) : NULL;
}

static void s_builder_free(LDKScriptMeshBuilder *builder)
{
  ldk_mesh_data_destroy(&builder->mesh);
  free(builder);
}

static bool s_procedural_asset_destroy(LDKAssetManager *assets,
    const LDKScriptProceduralAsset *entry)
{
  if (!assets || !entry) return false;
  if (entry->type == LDK_ASSET_TYPE_MESH)
  {
    LDKAssetMesh mesh = {entry->asset.h};
    if (!ldk_asset_manager_mesh_is_alive(assets, mesh)) return false;
    ldk_asset_manager_mesh_unload(assets, mesh);
    return true;
  }
  if (entry->type == LDK_ASSET_TYPE_MATERIAL)
    return ldk_asset_manager_material_runtime_destroy(assets, (LDKAssetMaterial){entry->asset.h});
  if (entry->type == LDK_ASSET_TYPE_IMAGE)
  {
    LDKAssetImage image = {entry->asset.h};
    if (!ldk_asset_manager_image_is_alive(assets, image)) return false;
    ldk_asset_manager_image_unload(assets, image);
    return true;
  }
  return false;
}

void ldki_script_resources_clear(LDKScriptRuntime *instance)
{
  while (instance->collections)
  {
    LDKScriptCollection *entry = instance->collections;
    instance->collections = entry->next;
    ldki_script_collection_clear(entry);
    x_array_destroy(entry->values);
    free(entry);
  }
  while (instance->random_generators)
  {
    LDKScriptRandomGenerator *entry = instance->random_generators;
    instance->random_generators = entry->next;
    free(entry);
  }
  LDKAudio *audio = instance->voices ? s_script_audio() : NULL;
  while (instance->voices)
  {
    LDKScriptAudioVoice *entry = instance->voices;
    instance->voices = entry->next;
    if (audio && ldk_audio_voice_is_alive(audio, entry->voice))
      ldk_audio_voice_stop(audio, entry->voice);
    free(entry);
  }
  free(instance->debug_shapes);
  instance->debug_shapes = NULL;
  instance->debug_shape_count = instance->debug_shape_capacity = instance->debug_line_budget = 0;
  for (u32 i = 0; i < LDK_JOYSTICK_MAX; ++i)
  {
    if (!(instance->joystick_vibration_mask & (1u << i))) continue;
    ldk_os_joystick_vibration_left_set((LDKJoystickID)i, 0.0f);
    ldk_os_joystick_vibration_right_set((LDKJoystickID)i, 0.0f);
  }
  instance->joystick_vibration_mask = 0;
  while (instance->builders)
  {
    LDKScriptMeshBuilder *builder = instance->builders;
    instance->builders = builder->next;
    s_builder_free(builder);
  }
  LDKAssetManager *assets = s_procedural_manager();
  while (instance->procedural_assets)
  {
    LDKScriptProceduralAsset *entry = instance->procedural_assets;
    instance->procedural_assets = entry->next;
    s_procedural_asset_destroy(assets, entry);
    free(entry->pending_pixels);
    free(entry);
  }
}

static LDKScriptProceduralAsset *s_procedural_find(LDKAssetHandle asset, LDKAssetType type)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  if (!runtime || x_handle_is_null(asset.h)) return NULL;
  for (LDKScriptProceduralAsset *entry = runtime->procedural_assets;
       entry; entry = entry->next)
    if (entry->type == type && entry->asset.h.index == asset.h.index &&
        entry->asset.h.version == asset.h.version) return entry;
  return NULL;
}

static bool s_procedural_owns(LDKAssetHandle asset, LDKAssetType type)
{
  return s_procedural_find(asset, type) != NULL;
}

static bool s_procedural_track(LDKAssetHandle asset, LDKAssetType type)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  if (!runtime || x_handle_is_null(asset.h)) return false;
  LDKScriptProceduralAsset *entry = malloc(sizeof(*entry));
  if (!entry) return false;
  entry->asset = asset;
  entry->type = type;
  entry->pending_pixels = NULL;
  entry->next = runtime->procedural_assets;
  runtime->procedural_assets = entry;
  return true;
}

static bool s_procedural_destroy(LDKAssetHandle asset, LDKAssetType type)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  if (!runtime || x_handle_is_null(asset.h)) return false;
  LDKScriptProceduralAsset **link = &runtime->procedural_assets;
  while (*link)
  {
    LDKScriptProceduralAsset *entry = *link;
    if (entry->type == type && entry->asset.h.index == asset.h.index &&
        entry->asset.h.version == asset.h.version)
    {
      if (!s_procedural_asset_destroy(s_procedural_manager(), entry)) return false;
      *link = entry->next;
      free(entry->pending_pixels);
      free(entry);
      return true;
    }
    link = &entry->next;
  }
  return false;
}

bool ldk_script_mesh_destroy(LDKAssetMesh mesh)
{
  return s_procedural_destroy((LDKAssetHandle){mesh.h}, LDK_ASSET_TYPE_MESH);
}

bool ldk_script_material_destroy(LDKAssetMaterial material)
{
  return s_procedural_destroy((LDKAssetHandle){material.h}, LDK_ASSET_TYPE_MATERIAL);
}

bool ldk_script_image_destroy(LDKAssetImage image)
{
  return s_procedural_destroy((LDKAssetHandle){image.h}, LDK_ASSET_TYPE_IMAGE);
}

/* Images are normal assets. Stage edits separately so later acquisitions
 * cannot accidentally upload unpublished pixels. */
#define S_SCRIPT_IMAGE_DIMENSION_LIMIT 4096u

static float s_script_unit(float value)
{
  return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

static const char *s_string_publish(const char *text, size_t length)
{
  if (!text || !length)
    return "";
  char *result = ldki_script_string_alloc(length + 1u);
  if (!result)
    return "";
  memcpy(result, text, length);
  result[length] = 0;
  return result;
}

static bool s_string_valid(const char *text)
{
  if (!text) return false;
  size_t length = strlen(text);
  if (length > UINT32_MAX) return false;
  const char *end = text + length;
  while (text < end)
  {
    size_t bytes = 0;
    if (x_utf8_decode(text, end, &bytes) < 0 || !bytes) return false;
    text += bytes;
  }
  return true;
}

u32 ldk_script_string_length(const char *text)
{
  return s_string_valid(text) ? (u32)x_utf8_strlen(text) : 0u;
}

bool ldk_script_string_equal(const char *a, const char *b)
{
  return s_string_valid(a) && s_string_valid(b) && !strcmp(a, b);
}

const char *ldk_script_string_concat(const char *a, const char *b)
{
  if (!s_string_valid(a) || !s_string_valid(b))
    return "";
  size_t left = strlen(a), right = strlen(b);
  if (left > SIZE_MAX - right - 1u)
    return "";
  char *result = ldki_script_string_alloc(left + right + 1u);
  if (!result)
    return "";
  memcpy(result, a, left);
  memcpy(result + left, b, right + 1u);
  return result;
}

bool ldk_script_string_contains(const char *text, const char *needle)
{
  return s_string_valid(text) && s_string_valid(needle) && strstr(text, needle) != NULL;
}

bool ldk_script_string_starts_with(const char *text, const char *prefix)
{
  return s_string_valid(text) && s_string_valid(prefix) &&
      !strncmp(text, prefix, strlen(prefix));
}

bool ldk_script_string_ends_with(const char *text, const char *suffix)
{
  if (!s_string_valid(text) || !s_string_valid(suffix)) return false;
  size_t length = strlen(text), suffix_length = strlen(suffix);
  return suffix_length <= length && !strcmp(text + length - suffix_length, suffix);
}

const char *ldk_script_string_substring(const char *text, u32 start, u32 count)
{
  if (!s_string_valid(text))
    return "";
  const char *end = text + strlen(text);
  size_t bytes;
  while (start && text < end)
  {
    x_utf8_decode(text, end, &bytes);
    text += bytes;
    --start;
  }
  const char *first = text;
  while (count && text < end)
  {
    x_utf8_decode(text, end, &bytes);
    text += bytes;
    --count;
  }
  return s_string_publish(first, (size_t)(text - first));
}

const char *ldk_script_string_replace(const char *text, const char *needle, const char *replacement)
{
  if (!s_string_valid(text) || !s_string_valid(needle) ||
      !s_string_valid(replacement))
    return "";
  size_t length = strlen(needle);
  if (!length)
    return s_string_publish(text, strlen(text));
  size_t size = strlen(text), added = strlen(replacement);
  const char *match;
  for (const char *p = text; (match = strstr(p, needle)); p = match + length)
  {
    size -= length;
    if (added >= SIZE_MAX - size)
      return "";
    size += added;
  }
  char *result = ldki_script_string_alloc(size + 1u);
  if (!result)
    return "";
  char *dst = result;
  while ((match = strstr(text, needle)) != NULL)
  {
    size_t prefix = (size_t)(match - text);
    memcpy(dst, text, prefix);
    dst += prefix;
    memcpy(dst, replacement, added);
    dst += added;
    text = match + length;
  }
  memcpy(dst, text, strlen(text) + 1u);
  return result;
}

static const char *s_string_case(const char *text, bool upper)
{
  if (!s_string_valid(text))
    return "";
  size_t length = strlen(text);
  char *buffer = ldki_script_string_alloc(length + 1u);
  if (!buffer)
    return "";
  for (size_t i = 0; i < length; ++i)
  {
    unsigned char c = (unsigned char)text[i];
    if (upper && c >= 'a' && c <= 'z') c -= 'a' - 'A';
    if (!upper && c >= 'A' && c <= 'Z') c += 'a' - 'A';
    buffer[i] = (char)c;
  }
  buffer[length] = 0;
  return buffer;
}

const char *ldk_script_string_upper(const char *text)
{
  return s_string_case(text, true);
}

const char *ldk_script_string_lower(const char *text)
{
  return s_string_case(text, false);
}

bool ldk_script_string_to_float(const char *text, float *value)
{
  if (!value) return false;
  *value = 0.0f;
  if (!s_string_valid(text)) return false;
  char *end;
  errno = 0;
  float parsed = strtof(text, &end);
  if (end == text || errno == ERANGE || !isfinite(parsed)) return false;
  while (isspace((unsigned char)*end)) ++end;
  if (*end) return false;
  *value = parsed;
  return true;
}

bool ldk_script_string_to_integer(const char *text, i32 *value)
{
  if (!value) return false;
  *value = 0;
  if (!s_string_valid(text)) return false;
  char *end;
  errno = 0;
  long long parsed = strtoll(text, &end, 10);
  if (end == text || errno == ERANGE || parsed < INT32_MIN || parsed > INT32_MAX) return false;
  while (isspace((unsigned char)*end)) ++end;
  if (*end) return false;
  *value = (i32)parsed;
  return true;
}

const char *ldk_script_string_from_float(float value, u32 decimals)
{
  char buffer[64];
  if (!isfinite(value) || decimals > 9u) return "";
  int count = snprintf(buffer, sizeof(buffer), "%.*f", (int)decimals, (double)value);
  return count < 0 || (size_t)count >= sizeof(buffer) ? "" : s_string_publish(buffer, (size_t)count);
}

const char *ldk_script_string_from_integer(i32 value)
{
  char buffer[16];
  int count = snprintf(buffer, sizeof(buffer), "%" PRId32, value);
  return count < 0 || (size_t)count >= sizeof(buffer) ? "" : s_string_publish(buffer, (size_t)count);
}

const char *ldk_script_string_format(const char *format, const char *a, const char *b, const char *c)
{
  if (!s_string_valid(format) || !s_string_valid(a) ||
      !s_string_valid(b) || !s_string_valid(c))
    return "";
  const char *args[] = {a, b, c};
  const size_t lengths[] = {strlen(a), strlen(b), strlen(c)};
  /* Measure before allocating so no append invalidates an earlier result. */
  char *result = NULL;
  for (u32 pass = 0; pass < 2; ++pass)
  {
    size_t used = 0;
    for (const char *p = format; *p;)
    {
      const char *part = p;
      size_t length = 1u;
      if ((*p == '{' || *p == '}') && p[1] == *p)
        p += 2;
      else if (*p == '{' && p[1] >= '0' && p[1] <= '2' && p[2] == '}')
      {
        u32 index = (u32)(p[1] - '0');
        part = args[index];
        length = lengths[index];
        p += 3;
      }
      else
      {
        if (*p == '{' || *p == '}')
          return "";
        ++p;
      }
      if (length >= SIZE_MAX - used)
        return "";
      if (result)
        memcpy(result + used, part, length);
      used += length;
    }
    if (result)
      result[used] = 0;
    else
    {
      result = ldki_script_string_alloc(used + 1u);
      if (!result)
        return "";
    }
  }
  return result;
}

/* PCG XSH RR 64/32, fixed odd increment. Separate state per generator. */
static u32 s_script_random_next(LDKScriptRandomGenerator *generator)
{
  u64 old = generator->state;
  generator->state = old * UINT64_C(6364136223846793005) + UINT64_C(1442695040888963407);
  u32 bits = (u32)(((old >> 18u) ^ old) >> 27u);
  u32 rotation = (u32)(old >> 59u);
  return (bits >> rotation) | (bits << ((0u - rotation) & 31u));
}

static void s_script_random_seed(LDKScriptRandomGenerator *generator, u64 seed)
{
  generator->state = 0;
  (void)s_script_random_next(generator);
  generator->state += seed;
  (void)s_script_random_next(generator);
}

static LDKScriptRandomGenerator *s_script_random_find(u64 id)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  if (!runtime || !id) return NULL;
  for (LDKScriptRandomGenerator *entry = runtime->random_generators; entry; entry = entry->next)
    if (entry->id == id) return entry;
  return NULL;
}

u64 ldk_script_random_create(u64 seed)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  if (!runtime || s_random_next_id == UINT64_MAX) return 0;
  LDKScriptRandomGenerator *generator = malloc(sizeof(*generator));
  if (!generator) return 0;
  generator->id = ++s_random_next_id;
  s_script_random_seed(generator, seed);
  generator->next = runtime->random_generators;
  runtime->random_generators = generator;
  return generator->id;
}

bool ldk_script_random_seed_set(u64 generator, u64 seed)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  if (!entry) return false;
  s_script_random_seed(entry, seed);
  return true;
}

bool ldk_script_random_destroy(u64 generator)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  if (!runtime || !generator) return false;
  LDKScriptRandomGenerator **link = &runtime->random_generators;
  while (*link && (*link)->id != generator) link = &(*link)->next;
  if (!*link) return false;
  LDKScriptRandomGenerator *entry = *link;
  *link = entry->next;
  free(entry);
  return true;
}

static float s_script_random_unit(LDKScriptRandomGenerator *generator)
{
  return (float)(s_script_random_next(generator) >> 8u) * (1.0f / 16777216.0f);
}

static bool s_script_random_range_valid(float minimum, float maximum)
{
  return isfinite(minimum) && isfinite(maximum) && minimum <= maximum;
}

static float s_script_random_range(LDKScriptRandomGenerator *generator, float minimum, float maximum)
{
  return (float)((double)minimum + ((double)maximum - minimum) * s_script_random_unit(generator));
}

float ldk_script_random_float(u64 generator)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  return entry ? s_script_random_unit(entry) : 0.0f;
}

float ldk_script_random_float_range(u64 generator, float minimum, float maximum)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  return entry && s_script_random_range_valid(minimum, maximum) ?
      s_script_random_range(entry, minimum, maximum) : 0.0f;
}

i32 ldk_script_random_integer(u64 generator, i32 minimum, i32 maximum)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  if (!entry || maximum < minimum) return 0;
  u64 count = (u64)((i64)maximum - minimum) + 1u;
  /* Reject the incomplete modulo interval, including correct handling of
   * the complete signed 32-bit range (count == 2^32). */
  u64 limit = (UINT64_C(1) << 32u) - ((UINT64_C(1) << 32u) % count);
  u32 value;
  do { value = s_script_random_next(entry); } while ((u64)value >= limit);
  return (i32)((i64)minimum + (i64)((u64)value % count));
}

bool ldk_script_random_boolean(u64 generator)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  return entry && (s_script_random_next(entry) >> 31u) != 0u;
}

Vec2 ldk_script_random_vec2(u64 generator, Vec2 minimum, Vec2 maximum)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  Vec2 result = {0};
  if (!entry || !s_script_random_range_valid(minimum.x, maximum.x) ||
      !s_script_random_range_valid(minimum.y, maximum.y)) return result;
  result.x = s_script_random_range(entry, minimum.x, maximum.x);
  result.y = s_script_random_range(entry, minimum.y, maximum.y);
  return result;
}

Vec3 ldk_script_random_vec3(u64 generator, Vec3 minimum, Vec3 maximum)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  Vec3 result = {0};
  if (!entry || !s_script_random_range_valid(minimum.x, maximum.x) ||
      !s_script_random_range_valid(minimum.y, maximum.y) ||
      !s_script_random_range_valid(minimum.z, maximum.z)) return result;
  result.x = s_script_random_range(entry, minimum.x, maximum.x);
  result.y = s_script_random_range(entry, minimum.y, maximum.y);
  result.z = s_script_random_range(entry, minimum.z, maximum.z);
  return result;
}

Vec2 ldk_script_random_circle(u64 generator, float radius)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  Vec2 p = {0};
  if (!entry || !isfinite(radius) || radius <= 0.0f) return p;
  do
  {
    p.x = s_script_random_range(entry, -1.0f, 1.0f);
    p.y = s_script_random_range(entry, -1.0f, 1.0f);
  } while (p.x * p.x + p.y * p.y > 1.0f);
  return (Vec2){p.x * radius, p.y * radius};
}

Vec3 ldk_script_random_sphere(u64 generator, float radius)
{
  LDKScriptRandomGenerator *entry = s_script_random_find(generator);
  Vec3 p = {0};
  if (!entry || !isfinite(radius) || radius <= 0.0f) return p;
  do
  {
    p.x = s_script_random_range(entry, -1.0f, 1.0f);
    p.y = s_script_random_range(entry, -1.0f, 1.0f);
    p.z = s_script_random_range(entry, -1.0f, 1.0f);
  } while (p.x * p.x + p.y * p.y + p.z * p.z > 1.0f);
  return (Vec3){p.x * radius, p.y * radius, p.z * radius};
}

/* Noise is stateless: the lattice hash depends only on seed and integer
 * coordinates. All coordinate-to-integer conversions are bounded first. */
static u32 s_noise_mix(u32 h)
{
  h ^= h >> 16u;
  h *= 0x7feb352du;
  h ^= h >> 15u;
  h *= 0x846ca68bu;
  return h ^ (h >> 16u);
}

static u32 s_noise_hash(i32 x, i32 y, i32 z, u32 seed)
{
  u32 h = s_noise_mix(seed ^ 0x9e3779b9u);
  h = s_noise_mix(h ^ (u32)x);
  h = s_noise_mix(h ^ (u32)y);
  return s_noise_mix(h ^ (u32)z);
}

static float s_noise_unit(u32 h)
{
  return (float)(h >> 8u) * (1.0f / 16777216.0f);
}

static bool s_noise_valid(Vec3 p)
{
  return isfinite(p.x) && isfinite(p.y) && isfinite(p.z) &&
      fabsf(p.x) <= 1000000.0f && fabsf(p.y) <= 1000000.0f && fabsf(p.z) <= 1000000.0f;
}

static float s_noise_lerp(float a, float b, float t)
{
  return a + (b - a) * t;
}

static float s_noise_fade(float t)
{
  return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

static float s_noise_gradient(u32 hash, float x, float y, float z, bool three_dimensional)
{
  static const i32 gradients[12][3] = {
      {1,1,0}, {-1,1,0}, {1,-1,0}, {-1,-1,0},
      {1,0,1}, {-1,0,1}, {1,0,-1}, {-1,0,-1},
      {0,1,1}, {0,-1,1}, {0,1,-1}, {0,-1,-1}};
  const i32 *g = gradients[hash % 12u];
  return g[0] * x + g[1] * y + (three_dimensional ? g[2] * z : 0.0f);
}

static float s_noise_grid(Vec3 p, u32 seed, bool three_dimensional, bool gradient)
{
  if (!s_noise_valid(p)) return 0.0f;
  i32 x = (i32)floorf(p.x), y = (i32)floorf(p.y), z = (i32)floorf(p.z);
  float dx = p.x - x, dy = p.y - y, dz = p.z - z;
  float a[2] = {0};
  for (i32 k = 0; k < (three_dimensional ? 2 : 1); ++k)
  {
    float b[2];
    for (i32 j = 0; j < 2; ++j)
    {
      float c[2];
      for (i32 i = 0; i < 2; ++i)
      {
        u32 h = s_noise_hash(x + i, y + j, z + k, seed);
        c[i] = gradient ? s_noise_gradient(h, dx - i, dy - j, dz - k, three_dimensional) : s_noise_unit(h);
      }
      b[j] = s_noise_lerp(c[0], c[1], s_noise_fade(dx));
    }
    a[k] = s_noise_lerp(b[0], b[1], s_noise_fade(dy));
  }
  float result = three_dimensional ? s_noise_lerp(a[0], a[1], s_noise_fade(dz)) : a[0];
  return s_script_unit(gradient ? 0.5f + 0.5f * result : result);
}

float ldk_script_noise_value2(Vec2 position, u32 seed)
{
  return s_noise_grid((Vec3){position.x, position.y, 0.0f}, seed, false, false);
}

float ldk_script_noise_value3(Vec3 position, u32 seed)
{
  return s_noise_grid(position, seed, true, false);
}

float ldk_script_noise_perlin2(Vec2 position, u32 seed)
{
  return s_noise_grid((Vec3){position.x, position.y, 0.0f}, seed, false, true);
}

float ldk_script_noise_perlin3(Vec3 position, u32 seed)
{
  return s_noise_grid(position, seed, true, true);
}

static float s_noise_simplex_corner(i32 x, i32 y, i32 z, float dx, float dy, float dz,
    u32 seed, bool three_dimensional)
{
  float t = (three_dimensional ? 0.6f : 0.5f) - dx * dx - dy * dy - dz * dz;
  if (t <= 0.0f) return 0.0f;
  t *= t;
  return t * t * s_noise_gradient(s_noise_hash(x, y, z, seed), dx, dy, dz, three_dimensional);
}

float ldk_script_noise_simplex2(Vec2 position, u32 seed)
{
  if (!s_noise_valid((Vec3){position.x, position.y, 0.0f})) return 0.0f;
  /* Skew the square grid into equilateral triangles. Use double for the
   * cell origin to avoid catastrophic cancellation at large coordinates. */
  const double f = 0.36602540378443864676, g = 0.21132486540518711775;
  double skew = ((double)position.x + position.y) * f;
  i32 i = (i32)floor(position.x + skew), j = (i32)floor(position.y + skew);
  double unskew = ((double)i + j) * g;
  float x = (float)(position.x - (i - unskew)), y = (float)(position.y - (j - unskew));
  i32 a = x > y ? 1 : 0, b = 1 - a;
  float n = s_noise_simplex_corner(i, j, 0, x, y, 0, seed, false) +
      s_noise_simplex_corner(i + a, j + b, 0, x - a + (float)g, y - b + (float)g, 0, seed, false) +
      s_noise_simplex_corner(i + 1, j + 1, 0, x - 1 + (float)(2 * g), y - 1 + (float)(2 * g), 0, seed, false);
  return s_script_unit(0.5f + 35.0f * n);
}

float ldk_script_noise_simplex3(Vec3 position, u32 seed)
{
  if (!s_noise_valid(position)) return 0.0f;
  double skew = ((double)position.x + position.y + position.z) / 3.0;
  i32 i = (i32)floor(position.x + skew), j = (i32)floor(position.y + skew), k = (i32)floor(position.z + skew);
  double unskew = ((double)i + j + k) / 6.0;
  float x = (float)(position.x - (i - unskew)), y = (float)(position.y - (j - unskew)), z = (float)(position.z - (k - unskew));
  i32 rx = 0, ry = 0, rz = 0;
  if (x >= y) ++rx; else ++ry;
  if (x >= z) ++rx; else ++rz;
  if (y >= z) ++ry; else ++rz;
  i32 a = rx == 2, b = ry == 2, c = rz == 2;
  i32 d = rx >= 1, e = ry >= 1, f = rz >= 1;
  const float g = 1.0f / 6.0f;
  float n = s_noise_simplex_corner(i, j, k, x, y, z, seed, true) +
      s_noise_simplex_corner(i + a, j + b, k + c, x - a + g, y - b + g, z - c + g, seed, true) +
      s_noise_simplex_corner(i + d, j + e, k + f, x - d + 2 * g, y - e + 2 * g, z - f + 2 * g, seed, true) +
      s_noise_simplex_corner(i + 1, j + 1, k + 1, x - 0.5f, y - 0.5f, z - 0.5f, seed, true);
  return s_script_unit(0.5f + 16.0f * n);
}

static float s_noise_voronoi(Vec3 p, u32 seed, bool three_dimensional)
{
  if (!s_noise_valid(p)) return 0.0f;
  i32 x = (i32)floorf(p.x), y = (i32)floorf(p.y), z = (i32)floorf(p.z);
  float dx = p.x - x, dy = p.y - y, dz = p.z - z;
  float best = three_dimensional ? 3.0f : 2.0f;
  /* The feature in the current cell is at most sqrt(dimension) away;
   * cells beyond +/-2 cannot contain a closer point. */
  for (i32 k = three_dimensional ? -2 : 0; k <= (three_dimensional ? 2 : 0); ++k)
    for (i32 j = -2; j <= 2; ++j)
      for (i32 i = -2; i <= 2; ++i)
      {
        u32 h = s_noise_hash(x + i, y + j, z + k, seed);
        float a = i + s_noise_unit(h) - dx;
        float b = j + s_noise_unit(s_noise_mix(h ^ 0x68bc21ebu)) - dy;
        float c = three_dimensional ? k + s_noise_unit(s_noise_mix(h ^ 0x02e5be93u)) - dz : 0.0f;
        float distance = a * a + b * b + c * c;
        if (distance < best) best = distance;
      }
  return sqrtf(best / (three_dimensional ? 3.0f : 2.0f));
}

float ldk_script_noise_voronoi2(Vec2 position, u32 seed)
{
  return s_noise_voronoi((Vec3){position.x, position.y, 0.0f}, seed, false);
}

float ldk_script_noise_voronoi3(Vec3 position, u32 seed)
{
  return s_noise_voronoi(position, seed, true);
}

static float s_noise_fbm(Vec3 p, u32 seed, u32 octaves, float lacunarity, float gain, bool three_dimensional)
{
  if (!s_noise_valid(p) || !octaves || octaves > 16u || !isfinite(lacunarity) ||
      lacunarity < 1.0f || !isfinite(gain) || gain < 0.0f || gain > 1.0f) return 0.0f;
  double sum = 0.0, weight = 1.0, total = 0.0;
  for (u32 i = 0; i < octaves; ++i)
  {
    if (!s_noise_valid(p)) return 0.0f;
    sum += weight * s_noise_grid(p, seed + i, three_dimensional, true);
    total += weight;
    weight *= gain;
    if (i + 1u == octaves || weight == 0.0) break;
    double x = (double)p.x * lacunarity, y = (double)p.y * lacunarity, z = (double)p.z * lacunarity;
    if (fabs(x) > 1000000.0 || fabs(y) > 1000000.0 || fabs(z) > 1000000.0) return 0.0f;
    p = (Vec3){(float)x, (float)y, (float)z};
  }
  return s_script_unit((float)(sum / total));
}

float ldk_script_noise_fbm2(Vec2 position, u32 seed, u32 octaves, float lacunarity, float gain)
{
  return s_noise_fbm((Vec3){position.x, position.y, 0.0f}, seed, octaves, lacunarity, gain, false);
}

float ldk_script_noise_fbm3(Vec3 position, u32 seed, u32 octaves, float lacunarity, float gain)
{
  return s_noise_fbm(position, seed, octaves, lacunarity, gain, true);
}

/* Game UI image cache retains a renderer acquisition across consecutive
 * frames. Entries not submitted this frame are released after rendering. */
#define S_SCRIPT_UI_IMAGE_LIMIT 1024u
static struct
{
  LDKAssetImage image;
  LDKResourceTexture texture;
  bool seen;
} s_ui_images[S_SCRIPT_UI_IMAGE_LIMIT];
static u32 s_ui_image_count;

void ldki_script_ui_release_images(void)
{
  LDKRenderer *renderer = ldk_module_get(LDK_MODULE_RENDERER);
  for (u32 i = 0; i < s_ui_image_count; )
  {
    if (s_ui_images[i].seen)
    {
      s_ui_images[i++].seen = false;
      continue;
    }
    if (renderer) ldk_renderer_image_release(renderer, s_ui_images[i].texture);
    s_ui_images[i] = s_ui_images[--s_ui_image_count];
  }
}

void ldki_script_ui_clear_images(void)
{
  LDKRenderer *renderer = ldk_module_get(LDK_MODULE_RENDERER);
  if (renderer)
    for (u32 i = 0; i < s_ui_image_count; ++i)
      ldk_renderer_image_release(renderer, s_ui_images[i].texture);
  s_ui_image_count = 0;
}

static bool s_ui_layout_active(const LDKUIContext *ui)
{
  return ui && ui->current_layout;
}

void ldk_script_ui_label(const char *text)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (s_ui_layout_active(ui)) ldk_ui_label(ui, text ? text : "");
}

bool ldk_script_ui_button(const char *text)
{
  LDKUIContext *ui = ldki_script_ui_context();
  return s_ui_layout_active(ui) && ldk_ui_button(ui, text ? text : "");
}

bool ldk_script_ui_checkbox(bool value)
{
  LDKUIContext *ui = ldki_script_ui_context();
  return s_ui_layout_active(ui) ? ldk_ui_toggle(ui, value) : value;
}

bool ldk_script_ui_toggle(const char *text, bool value)
{
  LDKUIContext *ui = ldki_script_ui_context();
  return s_ui_layout_active(ui) ? ldk_ui_toggle_button(ui, text ? text : "", value) : value;
}

float ldk_script_ui_slider(float value, float minimum, float maximum)
{
  LDKUIContext *ui = ldki_script_ui_context();
  return s_ui_layout_active(ui) && isfinite(value) && isfinite(minimum) && isfinite(maximum) &&
      minimum < maximum ? ldk_ui_slider(ui, fmaxf(minimum, fminf(maximum, value)), minimum, maximum) : value;
}

const char *ldk_script_ui_text_input(const char *text, bool *changed, bool *committed)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (changed) *changed = false;
  if (committed) *committed = false;
  if (!s_string_valid(text))
    return "";
  size_t length = strlen(text);
  if (length > UINT32_MAX - LDK_FUNCTION_STRING_CAPACITY)
    return "";
  u32 capacity = (u32)length + LDK_FUNCTION_STRING_CAPACITY;
  char *buffer = ldki_script_string_alloc(capacity);
  if (!buffer)
    return "";
  memcpy(buffer, text, length + 1u);
  if (s_ui_layout_active(ui))
  {
    u32 result = ldk_ui_input_box(ui, buffer, capacity);
    if (changed) *changed = (result & LDK_UI_INPUT_BOX_CHANGED) != 0;
    if (committed) *committed = (result & LDK_UI_INPUT_BOX_COMMITTED) != 0;
  }
  return buffer;
}

bool ldk_script_ui_image(LDKAssetImage image, Vec2 size, Vec4 uv)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (!s_ui_layout_active(ui) || !isfinite(size.x) || !isfinite(size.y) || size.x < 0 || size.y < 0 ||
      !isfinite(uv.x) || !isfinite(uv.y) || !isfinite(uv.z) || !isfinite(uv.w)) return false;
  if (uv.x == 0 && uv.y == 0 && uv.z == 0 && uv.w == 0) uv = (Vec4){0,0,1,1};
  if (uv.x < 0 || uv.y < 0 || uv.z <= 0 || uv.w <= 0 || uv.x + uv.z > 1.00001f || uv.y + uv.w > 1.00001f)
    return false;
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  LDKRenderer *renderer = ldk_module_get(LDK_MODULE_RENDERER);
  const LDKAssetImageData *data = assets ? ldk_asset_manager_image_get_const(assets, image) : NULL;
  LDKImageInfo info;
  if (!renderer || !data || !ldk_image_get_info(data->image, &info)) return false;
  if (!size.x) size.x = (float)info.width * uv.z;
  if (!size.y) size.y = (float)info.height * uv.w;
  u32 i;
  for (i = 0; i < s_ui_image_count; ++i)
    if (s_ui_images[i].image.h.index == image.h.index && s_ui_images[i].image.h.version == image.h.version) break;
  if (i < s_ui_image_count && !ldk_renderer_texture_is_valid(renderer, s_ui_images[i].texture))
  {
    s_ui_images[i] = s_ui_images[--s_ui_image_count];
    i = s_ui_image_count;
  }
  if (i == s_ui_image_count)
  {
    if (i == S_SCRIPT_UI_IMAGE_LIMIT) return false;
    LDKResourceTexture texture = ldk_renderer_image_acquire(renderer, assets, image);
    if (!ldk_renderer_texture_is_valid(renderer, texture)) return false;
    s_ui_images[i].image = image;
    s_ui_images[i].texture = texture;
    ++s_ui_image_count;
  }
  LDKUITextureHandle texture = ldk_renderer_texture_ui_handle(renderer, s_ui_images[i].texture);
  if (!texture) return false;
  s_ui_images[i].seen = true;
  ldk_ui_image(ui, texture, (LDKUIRect){uv.x, uv.y, uv.z, uv.w}, (LDKUISize){size.x, size.y});
  return true;
}

void ldk_script_ui_progress(float fraction)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (s_ui_layout_active(ui)) ldk_ui_progress_bar(ui, fraction);
}
void ldk_script_ui_spacer(void)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (s_ui_layout_active(ui)) ldk_ui_spacer(ui);
}
void ldk_script_ui_separator(void)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (s_ui_layout_active(ui)) ldk_ui_horizontal_line(ui);
}
void ldk_script_ui_width(float pixels)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (ui && isfinite(pixels) && pixels >= 0) ldk_ui_set_next_width(ui, ldk_ui_px(pixels));
}
void ldk_script_ui_height(float pixels)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (ui && isfinite(pixels) && pixels >= 0) ldk_ui_set_next_height(ui, ldk_ui_px(pixels));
}
void ldk_script_ui_size(Vec2 pixels)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (ui && isfinite(pixels.x) && isfinite(pixels.y) && pixels.x >= 0 && pixels.y >= 0)
    ldk_ui_set_next_size(ui, ldk_ui_px(pixels.x), ldk_ui_px(pixels.y));
}
void ldk_script_ui_fill_width(void)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (ui) ldk_ui_set_next_width(ui, ldk_ui_fill());
}
void ldk_script_ui_fill_height(void)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (ui) ldk_ui_set_next_height(ui, ldk_ui_fill());
}
void ldk_script_ui_weight(float weight)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (ui && isfinite(weight) && weight >= 0) ldk_ui_set_next_weight(ui, weight);
}
void ldk_script_ui_padding(float pixels)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (s_ui_layout_active(ui) && isfinite(pixels) && pixels >= 0) ldk_ui_set_padding(ui, pixels);
}
void ldk_script_ui_disabled(bool disabled)
{
  LDKUIContext *ui = ldki_script_ui_context();
  if (ui) ldk_ui_set_next_disabled(ui, disabled);
}
Vec2 ldk_script_ui_viewport(void)
{
  LDKUIContext *ui = ldki_script_ui_context();
  /* Return the real viewport, not the fitted canvas: feeding the latter
     back into an authored layout would make its size drift each frame. */
  LDKScriptUICanvas *canvas = ldki_script_ui_canvas_for(ui);
  if (canvas) return (Vec2){canvas->physical_viewport.w, canvas->physical_viewport.h};
  return ui ? (Vec2){ui->viewport.w, ui->viewport.h} : (Vec2){0};
}
void ldki_script_ui_capture_set(bool mouse, bool keyboard)
{
  s_ui_mouse_capture = mouse;
  s_ui_keyboard_capture = keyboard;
}

bool ldk_script_ui_mouse_captured(void)
{
  return s_ui_mouse_capture;
}
bool ldk_script_ui_keyboard_captured(void)
{
  return s_ui_keyboard_capture;
}

static bool s_script_pixel_encode(Vec4 color, u32 bytes_per_channel, u8 *pixel)
{
  const float channels[] = {color.x, color.y, color.z, color.w};
  for (u32 i = 0; i < 4u; ++i)
  {
    if (!isfinite(channels[i])) return false;
    float value = s_script_unit(channels[i]);
    if (bytes_per_channel == 1u)
      pixel[i] = (u8)(value * 255.0f + 0.5f);
    else if (bytes_per_channel == 2u)
    {
      u16 channel = (u16)(value * 65535.0f + 0.5f);
      memcpy(pixel + i * 2u, &channel, sizeof(channel));
    }
    else return false;
  }
  return true;
}

static Vec4 s_script_pixel_decode(const u8 *pixel, u32 bytes_per_channel)
{
  float channels[4];
  for (u32 i = 0; i < 4u; ++i)
  {
    if (bytes_per_channel == 1u) channels[i] = pixel[i] / 255.0f;
    else
    {
      u16 channel;
      memcpy(&channel, pixel + i * 2u, sizeof(channel));
      channels[i] = channel / 65535.0f;
    }
  }
  return (Vec4){channels[0], channels[1], channels[2], channels[3]};
}

static bool s_script_image_dimensions_valid(u32 width, u32 height)
{
  return width && height && width <= S_SCRIPT_IMAGE_DIMENSION_LIMIT &&
      height <= S_SCRIPT_IMAGE_DIMENSION_LIMIT;
}

static bool s_script_image_info(LDKAssetManager *assets, LDKAssetImage image,
    LDKImageInfo *info)
{
  const LDKAssetImageData *data = assets ? ldk_asset_manager_image_get_const(assets, image) : NULL;
  return data && data->image && ldk_image_get_info(data->image, info) &&
      info->pixels && info->channel_count == 4u &&
      (info->format == LDK_IMAGE_FORMAT_RGBA8_UNORM || info->format == LDK_IMAGE_FORMAT_RGBA16_UNORM) &&
      (info->bytes_per_channel == 1u || info->bytes_per_channel == 2u) &&
      info->byte_count <= SIZE_MAX;
}

static LDKAssetImage s_script_image_create(LDKAssetManager *assets, u32 width,
    u32 height, LDKImageFormat format, const u8 *pixels)
{
  LDKAssetImage image = ldk_asset_manager_image_create_format(assets, width, height, format, pixels);
  if (!s_procedural_track((LDKAssetHandle){image.h}, LDK_ASSET_TYPE_IMAGE))
  {
    if (!x_handle_is_null(image.h)) ldk_asset_manager_image_unload(assets, image);
    return ldk_asset_image_null();
  }
  return image;
}

LDKAssetImage ldk_script_image_create(u32 width, u32 height, bool high_precision, Vec4 color)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  LDKAssetManager *assets = s_procedural_manager();
  if (!assets || !runtime || !s_script_image_dimensions_valid(width, height))
    return ldk_asset_image_null();
  u32 channel_bytes = high_precision ? 2u : 1u;
  u32 pixel_bytes = channel_bytes * 4u;
  u8 pixel[8];
  if (!s_script_pixel_encode(color, channel_bytes, pixel)) return ldk_asset_image_null();
  size_t byte_count = (size_t)width * height * pixel_bytes;
  u8 *pixels = malloc(byte_count);
  if (!pixels) return ldk_asset_image_null();
  for (size_t offset = 0; offset < byte_count; offset += pixel_bytes)
    memcpy(pixels + offset, pixel, pixel_bytes);
  LDKAssetImage image = s_script_image_create(assets, width, height,
      high_precision ? LDK_IMAGE_FORMAT_RGBA16_UNORM : LDK_IMAGE_FORMAT_RGBA8_UNORM, pixels);
  free(pixels);
  return image;
}

LDKAssetImage ldk_script_image_clone(LDKAssetImage source)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  LDKAssetManager *assets = s_procedural_manager();
  LDKImageInfo info;
  if (!runtime || !s_script_image_info(assets, source, &info) ||
      !s_script_image_dimensions_valid(info.width, info.height)) return ldk_asset_image_null();
  LDKScriptProceduralAsset *entry = s_procedural_find((LDKAssetHandle){source.h}, LDK_ASSET_TYPE_IMAGE);
  return s_script_image_create(assets, info.width, info.height, info.format,
      entry && entry->pending_pixels ? entry->pending_pixels : info.pixels);
}

bool ldk_script_image_pixel_get(LDKAssetImage image, u32 x, u32 y, Vec4 *color)
{
  if (!color) return false;
  *color = (Vec4){0};
  LDKImageInfo info;
  if (!s_script_image_info(s_procedural_manager(), image, &info) ||
      x >= info.width || y >= info.height) return false;
  LDKScriptProceduralAsset *entry = s_procedural_find((LDKAssetHandle){image.h}, LDK_ASSET_TYPE_IMAGE);
  const u8 *pixels = entry && entry->pending_pixels ? entry->pending_pixels : info.pixels;
  size_t offset = ((size_t)y * info.width + x) * 4u * info.bytes_per_channel;
  *color = s_script_pixel_decode(pixels + offset, info.bytes_per_channel);
  return true;
}

bool ldk_script_image_region_fill(LDKAssetImage image, u32 x, u32 y,
    u32 width, u32 height, Vec4 color)
{
  LDKScriptProceduralAsset *entry = s_procedural_find((LDKAssetHandle){image.h}, LDK_ASSET_TYPE_IMAGE);
  LDKImageInfo info;
  if (!entry || !s_script_image_info(s_procedural_manager(), image, &info) ||
      !width || !height || x >= info.width || y >= info.height ||
      width > info.width - x || height > info.height - y) return false;
  u8 pixel[8];
  if (!s_script_pixel_encode(color, info.bytes_per_channel, pixel)) return false;
  if (!entry->pending_pixels)
  {
    entry->pending_pixels = malloc((size_t)info.byte_count);
    if (!entry->pending_pixels) return false;
    memcpy(entry->pending_pixels, info.pixels, (size_t)info.byte_count);
  }
  size_t pixel_bytes = 4u * info.bytes_per_channel;
  size_t stride = (size_t)info.width * pixel_bytes;
  u8 *row = entry->pending_pixels + (size_t)y * stride + (size_t)x * pixel_bytes;
  for (u32 col = 0; col < width; ++col)
    memcpy(row + (size_t)col * pixel_bytes, pixel, pixel_bytes);
  for (u32 i = 1u; i < height; ++i)
    memcpy(row + (size_t)i * stride, row, (size_t)width * pixel_bytes);
  return true;
}

bool ldk_script_image_pixel_set(LDKAssetImage image, u32 x, u32 y, Vec4 color)
{
  return ldk_script_image_region_fill(image, x, y, 1u, 1u, color);
}

bool ldk_script_image_fill(LDKAssetImage image, Vec4 color)
{
  LDKImageInfo info;
  return s_script_image_info(s_procedural_manager(), image, &info) &&
      ldk_script_image_region_fill(image, 0u, 0u, info.width, info.height, color);
}

bool ldk_script_image_apply(LDKAssetImage image)
{
  LDKScriptProceduralAsset *entry = s_procedural_find((LDKAssetHandle){image.h}, LDK_ASSET_TYPE_IMAGE);
  LDKAssetManager *assets = s_procedural_manager();
  LDKAssetImageData *data = assets ? ldk_asset_manager_image_get(assets, image) : NULL;
  if (!entry || !data || !data->image) return false;
  if (!entry->pending_pixels) return true;
  if (!ldk_image_pixels_set(data->image, entry->pending_pixels, ldk_image_get_byte_count(data->image)))
    return false;
  LDKRenderer *renderer = ldk_module_get(LDK_MODULE_RENDERER);
  /* CPU data is published even if an upload fails. Retain the staged data so
   * the caller can retry Apply and update all cached variants again. */
  if (renderer && renderer->is_initialized && !ldk_renderer_image_refresh(renderer, assets, image))
    return false;
  free(entry->pending_pixels);
  entry->pending_pixels = NULL;
  return true;
}

static bool s_script_joystick_button(const char *name, LDKJoystickButton *out)
{
  if (!name || !out) return false;
#define X(key, label, value) if (!strcmp(name, #key)) { *out = key; return true; }
  LDK_JOYSTICK_BUTTONS
#undef X
  return false;
}

static bool s_script_joystick_axis(const char *name, LDKJoystickAxis *out)
{
  if (!name || !out) return false;
#define X(key, label, value) if (!strcmp(name, #key)) { *out = key; return true; }
  LDK_JOYSTICK_AXIS
#undef X
  return false;
}

bool ldk_script_input_action_define_digital(const char *action)
{
  return ldk_input_action_define(action, LDK_INPUT_ACTION_DIGITAL, false);
}

bool ldk_script_input_action_define_axis(const char *action, bool delta)
{
  return ldk_input_action_define(action, LDK_INPUT_ACTION_AXIS1D, delta);
}

bool ldk_script_input_action_define_axis2d(const char *action, bool delta)
{
  return ldk_input_action_define(action, LDK_INPUT_ACTION_AXIS2D, delta);
}

bool ldk_script_input_action_bind_key(const char *action, const char *key, Vec2 scale)
{
  LDKKeycode code;
  return s_script_keycode(key, &code) && ldk_input_action_bind(action,
      (LDKInputBinding){LDK_INPUT_BINDING_KEY, (u32)code, 0, scale, 0.0f});
}

bool ldk_script_input_action_bind_mouse(const char *action, const char *button, Vec2 scale)
{
  LDKMouseButton code;
  return s_script_mouse_button(button, &code) && ldk_input_action_bind(action,
      (LDKInputBinding){LDK_INPUT_BINDING_MOUSE_BUTTON, (u32)code, 0, scale, 0.0f});
}

bool ldk_script_input_action_bind_joystick_button(const char *action, u32 joystick,
    const char *button, Vec2 scale)
{
  LDKJoystickButton code;
  return s_script_joystick_button(button, &code) && ldk_input_action_bind(action,
      (LDKInputBinding){LDK_INPUT_BINDING_JOYSTICK_BUTTON, (u32)code, joystick, scale, 0.0f});
}

bool ldk_script_input_action_bind_joystick_axis(const char *action, u32 joystick,
    const char *axis, Vec2 scale, float dead_zone)
{
  LDKJoystickAxis code;
  return s_script_joystick_axis(axis, &code) && ldk_input_action_bind(action,
      (LDKInputBinding){LDK_INPUT_BINDING_JOYSTICK_AXIS, (u32)code, joystick, scale, dead_zone});
}

bool ldk_script_input_action_bind_joystick_stick(const char *action, u32 joystick,
    bool right_stick, Vec2 scale, float dead_zone)
{
  return ldk_input_action_bind(action, (LDKInputBinding){LDK_INPUT_BINDING_JOYSTICK_STICK,
      right_stick ? LDK_JOYSTICK_AXIS_RX : LDK_JOYSTICK_AXIS_LX, joystick, scale, dead_zone});
}

bool ldk_script_input_action_bind_mouse_delta(const char *action, Vec2 scale)
{
  return ldk_input_action_bind(action,
      (LDKInputBinding){LDK_INPUT_BINDING_MOUSE_DELTA, 0, 0, scale, 0.0f});
}

bool ldk_script_input_action_bind_mouse_wheel(const char *action, Vec2 scale)
{
  return ldk_input_action_bind(action,
      (LDKInputBinding){LDK_INPUT_BINDING_MOUSE_WHEEL, 0, 0, scale, 0.0f});
}

u32 ldk_script_joystick_count(void)
{
  return ldk_os_joystick_count();
}

bool ldk_script_joystick_is_connected(u32 joystick)
{
  return joystick < LDK_JOYSTICK_MAX && ldk_os_joystick_is_connected((LDKJoystickID)joystick) != 0;
}

#define S_SCRIPT_JOYSTICK_BUTTON(name, query) \
  bool name(u32 joystick, const char *button) \
  { \
    LDKJoystickButton code; \
    if (joystick >= LDK_JOYSTICK_MAX || !s_script_joystick_button(button, &code)) return false; \
    LDKJoystickState state; \
    ldk_os_joystick_state_get(&state, (LDKJoystickID)joystick); \
    return query(&state, code); \
  }
S_SCRIPT_JOYSTICK_BUTTON(ldk_script_joystick_button_is_pressed, ldk_os_joystick_button_is_pressed)
S_SCRIPT_JOYSTICK_BUTTON(ldk_script_joystick_button_down, ldk_os_joystick_button_down)
S_SCRIPT_JOYSTICK_BUTTON(ldk_script_joystick_button_up, ldk_os_joystick_button_up)
#undef S_SCRIPT_JOYSTICK_BUTTON

float ldk_script_joystick_axis_get(u32 joystick, const char *axis)
{
  LDKJoystickAxis code;
  if (joystick >= LDK_JOYSTICK_MAX || !s_script_joystick_axis(axis, &code)) return 0.0f;
  LDKJoystickState state;
  ldk_os_joystick_state_get(&state, (LDKJoystickID)joystick);
  return ldk_os_joystick_axis_get(&state, code);
}

bool ldk_script_joystick_vibration_set(u32 joystick, float left, float right)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  if (!isfinite(left) || !isfinite(right) || !ldk_script_joystick_is_connected(joystick)) return false;
  ldk_os_joystick_vibration_left_set((LDKJoystickID)joystick, s_script_unit(left));
  ldk_os_joystick_vibration_right_set((LDKJoystickID)joystick, s_script_unit(right));
  if (runtime) runtime->joystick_vibration_mask |= 1u << joystick;
  return true;
}

static LDKScriptMeshBuilder *s_builder_find(u64 id)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  if (!runtime || !id) return NULL;
  for (LDKScriptMeshBuilder *builder = runtime->builders;
       builder; builder = builder->next)
    if (builder->id == id) return builder;
  return NULL;
}

u64 ldk_script_mesh_builder_create(void)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  if (!runtime || s_builder_next_id == UINT64_MAX) return 0;
  LDKScriptMeshBuilder *builder = calloc(1, sizeof(*builder));
  if (!builder) return 0;
  builder->id = ++s_builder_next_id;
  builder->next = runtime->builders;
  runtime->builders = builder;
  return builder->id;
}

bool ldk_script_mesh_builder_destroy(u64 builder)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  if (!runtime || !builder) return false;
  LDKScriptMeshBuilder **link = &runtime->builders;
  while (*link && (*link)->id != builder) link = &(*link)->next;
  if (!*link) return false;
  LDKScriptMeshBuilder *entry = *link;
  *link = entry->next;
  s_builder_free(entry);
  return true;
}

bool ldk_script_mesh_builder_clear(u64 builder)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  if (!entry) return false;
  entry->mesh.vertex_count = 0;
  entry->mesh.index_count = 0;
  return true;
}

static bool s_builder_reserve(void **data, u32 *capacity, u32 required,
    u32 limit, size_t stride)
{
  if (required > limit) return false;
  if (required <= *capacity) return true;
  u32 count = *capacity ? *capacity : 16u;
  while (count < required)
    count = count > limit / 2u ? limit : count * 2u;
  if ((size_t)count > SIZE_MAX / stride) return false;
  void *allocation = realloc(*data, (size_t)count * stride);
  if (!allocation) return false;
  *data = allocation;
  *capacity = count;
  return true;
}

static bool s_builder_vertex_make(Vec3 position, Vec3 normal, Vec2 uv,
    u32 color, LDKMeshVertex *vertex)
{
  if (!s_script_vec3_finite(position) || !s_script_vec3_finite(normal) ||
      !isfinite(uv.x) || !isfinite(uv.y)) return false;
  *vertex = (LDKMeshVertex){0};
  vertex->position = position;
  vertex->normal = normal;
  vertex->uv = uv;
  vertex->color = LDK_RGBA32(color);
  return true;
}

u32 ldk_script_mesh_builder_vertex_add(u64 builder, Vec3 position,
    Vec3 normal, Vec2 uv, u32 color)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  LDKMeshVertex vertex;
  if (!entry || !s_builder_vertex_make(position, normal, uv, color, &vertex))
    return UINT32_MAX;
  void *vertices = entry->mesh.vertices;
  if (!s_builder_reserve(&vertices, &entry->vertex_capacity,
          entry->mesh.vertex_count + 1u, S_SCRIPT_MESH_VERTEX_LIMIT,
          sizeof(LDKMeshVertex))) return UINT32_MAX;
  entry->mesh.vertices = vertices;
  u32 index = entry->mesh.vertex_count++;
  entry->mesh.vertices[index] = vertex;
  return index;
}

bool ldk_script_mesh_builder_vertex_set(u64 builder, u32 index, Vec3 position,
    Vec3 normal, Vec2 uv, u32 color)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  return entry && index < entry->mesh.vertex_count &&
      s_builder_vertex_make(position, normal, uv, color, &entry->mesh.vertices[index]);
}

bool ldk_script_mesh_builder_triangle_add(u64 builder, u32 a, u32 b, u32 c)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  if (!entry || a >= entry->mesh.vertex_count || b >= entry->mesh.vertex_count ||
      c >= entry->mesh.vertex_count || a == b || b == c || c == a) return false;
  void *indices = entry->mesh.indices;
  if (!s_builder_reserve(&indices, &entry->index_capacity,
          entry->mesh.index_count + 3u, S_SCRIPT_MESH_INDEX_LIMIT,
          sizeof(u32))) return false;
  entry->mesh.indices = indices;
  entry->mesh.indices[entry->mesh.index_count++] = a;
  entry->mesh.indices[entry->mesh.index_count++] = b;
  entry->mesh.indices[entry->mesh.index_count++] = c;
  return true;
}

u32 ldk_script_mesh_builder_vertex_count(u64 builder)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  return entry ? entry->mesh.vertex_count : 0u;
}

u32 ldk_script_mesh_builder_triangle_count(u64 builder)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  return entry ? entry->mesh.index_count / 3u : 0u;
}

bool ldk_script_mesh_builder_normals_recalculate(u64 builder)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  if (!entry || !entry->mesh.vertex_count || !entry->mesh.index_count) return false;
  LDKMeshData *mesh = &entry->mesh;
  /* Area-weighted normals, with a temporary buffer so failure never changes
   * the existing normals. Unreferenced or degenerate vertices get zero. */
  Vec3 *normals = calloc(mesh->vertex_count, sizeof(*normals));
  if (!normals) return false;
  bool ok = true;
  for (u32 i = 0; i < mesh->index_count; i += 3u)
  {
    u32 a = mesh->indices[i], b = mesh->indices[i + 1u], c = mesh->indices[i + 2u];
    Vec3 normal = vec3_cross(vec3_sub(mesh->vertices[b].position, mesh->vertices[a].position),
        vec3_sub(mesh->vertices[c].position, mesh->vertices[a].position));
    normals[a] = vec3_add(normals[a], normal);
    normals[b] = vec3_add(normals[b], normal);
    normals[c] = vec3_add(normals[c], normal);
    if (!s_script_vec3_finite(normals[a]) || !s_script_vec3_finite(normals[b]) ||
        !s_script_vec3_finite(normals[c])) { ok = false; break; }
  }
  if (ok)
    for (u32 i = 0; i < mesh->vertex_count; ++i)
    {
      Vec3 n = normals[i];
      double length = sqrt((double)n.x * n.x + (double)n.y * n.y + (double)n.z * n.z);
      mesh->vertices[i].normal = length > 0.0 ?
          (Vec3){(float)(n.x / length), (float)(n.y / length), (float)(n.z / length)} : (Vec3){0};
    }
  free(normals);
  return ok;
}

LDKAssetMesh ldk_script_mesh_builder_build(u64 builder)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  LDKAssetManager *assets = s_procedural_manager();
  if (!entry || !assets || !entry->mesh.vertex_count || !entry->mesh.index_count)
    return ldk_asset_mesh_null();
  LDKAssetMesh mesh = ldk_asset_manager_mesh_create(assets, entry->mesh.vertices,
      entry->mesh.vertex_count, entry->mesh.indices, entry->mesh.index_count);
  if (!s_procedural_track((LDKAssetHandle){mesh.h}, LDK_ASSET_TYPE_MESH))
  {
    ldk_asset_manager_mesh_unload(assets, mesh);
    return ldk_asset_mesh_null();
  }
  return mesh;
}

bool ldk_script_mesh_builder_update(u64 builder, LDKAssetMesh mesh)
{
  LDKScriptMeshBuilder *entry = s_builder_find(builder);
  LDKAssetManager *assets = s_procedural_manager();
  if (!entry || !assets || !entry->mesh.vertex_count || !entry->mesh.index_count ||
      !s_procedural_owns((LDKAssetHandle){mesh.h}, LDK_ASSET_TYPE_MESH)) return false;
  LDKAssetMeshData *data = ldk_asset_manager_mesh_get(assets, mesh);
  if (!data || data->mesh_count || data->primitive != LDK_MESH_PRIMITIVE_COUNT) return false;
  size_t vb = (size_t)entry->mesh.vertex_count * sizeof(LDKMeshVertex);
  size_t ib = (size_t)entry->mesh.index_count * sizeof(u32);
  LDKMeshVertex *vertices = malloc(vb);
  u32 *indices = malloc(ib);
  if (!vertices || !indices) { free(vertices); free(indices); return false; }
  memcpy(vertices, entry->mesh.vertices, vb);
  memcpy(indices, entry->mesh.indices, ib);
  LDKRendererMeshDesc desc = {0};
  desc.vertices = vertices;
  desc.vertex_count = entry->mesh.vertex_count;
  desc.indices = indices;
  desc.index_count = entry->mesh.index_count;
  LDKRenderer *renderer = ldk_module_get(LDK_MODULE_RENDERER);
  if (renderer && !ldk_renderer_mesh_asset_update(renderer, mesh, 0u, &desc))
  {
    free(vertices);
    free(indices);
    return false;
  }
  ldk_mesh_data_destroy(&data->mesh);
  data->mesh = (LDKMeshData){vertices, entry->mesh.vertex_count, indices, entry->mesh.index_count, false};
  return true;
}

static LDKInstancedMeshSource *s_script_instances(LDKEntity entity)
{
  return ldk_engine_is_initialized() ?
      ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE) : NULL;
}

static bool s_instance_transform_valid(Mat4 transform)
{
  for (u32 i = 0; i < 16u; ++i)
    if (!isfinite(transform.m[i])) return false;
  return true;
}

bool ldk_script_instance_count_set(LDKEntity entity, u32 count)
{
  return ldk_instanced_mesh_source_resize_instances(s_script_instances(entity), count);
}

u32 ldk_script_instance_count_get(LDKEntity entity)
{
  LDKInstancedMeshSource *source = s_script_instances(entity);
  return source ? source->instance_count : 0u;
}

bool ldk_script_instance_transform_set(LDKEntity entity, u32 index, Mat4 transform)
{
  LDKInstancedMeshSource *source = s_script_instances(entity);
  if (!source || index >= source->instance_count || !s_instance_transform_valid(transform)) return false;
  source->instances[index] = transform;
  return true;
}

bool ldk_script_instance_transform_get(LDKEntity entity, u32 index, Mat4 *transform)
{
  if (!transform) return false;
  *transform = mat4_identity();
  LDKInstancedMeshSource *source = s_script_instances(entity);
  if (!source || index >= source->instance_count) return false;
  *transform = source->instances[index];
  return true;
}

bool ldk_script_instance_color_set(LDKEntity entity, u32 index, u32 color)
{
  LDKInstancedMeshSource *source = s_script_instances(entity);
  if (!source || index >= source->instance_count) return false;
  source->instance_colors[index] = color;
  return true;
}

bool ldk_script_instance_color_get(LDKEntity entity, u32 index, u32 *color)
{
  if (!color) return false;
  *color = 0u;
  LDKInstancedMeshSource *source = s_script_instances(entity);
  if (!source || index >= source->instance_count) return false;
  *color = source->instance_colors[index];
  return true;
}

u32 ldk_script_instance_add(LDKEntity entity, Mat4 transform, u32 color)
{
  LDKInstancedMeshSource *source = s_script_instances(entity);
  if (!source || source->instance_count == UINT32_MAX ||
      !s_instance_transform_valid(transform)) return UINT32_MAX;
  u32 index = source->instance_count;
  if (!ldk_instanced_mesh_source_resize_instances(source, index + 1u)) return UINT32_MAX;
  source->instances[index] = transform;
  source->instance_colors[index] = color;
  return index;
}

bool ldk_script_instance_remove(LDKEntity entity, u32 index)
{
  LDKInstancedMeshSource *source = s_script_instances(entity);
  if (!source || index >= source->instance_count) return false;
  u32 remaining = source->instance_count - index - 1u;
  if (remaining)
  {
    memmove(source->instances + index, source->instances + index + 1u,
        (size_t)remaining * sizeof(Mat4));
    memmove(source->instance_colors + index, source->instance_colors + index + 1u,
        (size_t)remaining * sizeof(u32));
  }
  --source->instance_count;
  return true;
}

bool ldk_script_instance_clear(LDKEntity entity)
{
  return ldk_script_instance_count_set(entity, 0u);
}

static LDKAssetMaterial s_script_material_create(const LDKMaterialDesc *desc)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  LDKAssetManager *assets = s_procedural_manager();
  if (!assets || !runtime) return ldk_asset_material_null();
  LDKAssetMaterial material = ldk_asset_manager_material_runtime_create(assets, desc);
  if (!s_procedural_track((LDKAssetHandle){material.h}, LDK_ASSET_TYPE_MATERIAL))
  {
    ldk_asset_manager_material_runtime_destroy(assets, material);
    return ldk_asset_material_null();
  }
  return material;
}

LDKAssetMaterial ldk_script_material_create(bool textured, bool lit)
{
  LDKMaterialDesc desc;
  LDKMaterialType type = textured ?
      (lit ? LDK_MATERIAL_TYPE_TEXTURED : LDK_MATERIAL_TYPE_TEXTURED_UNLIT) :
      (lit ? LDK_MATERIAL_TYPE_VERTEX_COLOR : LDK_MATERIAL_TYPE_VERTEX_COLOR_UNLIT);
  if (!ldk_material_desc_defaults(type, &desc)) return ldk_asset_material_null();
  return s_script_material_create(&desc);
}

LDKAssetMaterial ldk_script_material_clone(LDKAssetMaterial source)
{
  LDKAssetManager *assets = s_procedural_manager();
  const LDKAssetMaterialData *data = assets ? ldk_asset_manager_material_get_const(assets, source) : NULL;
  return data ? s_script_material_create(&data->descriptor) : ldk_asset_material_null();
}

static bool s_script_material_edit(LDKAssetMaterial material, LDKMaterialDesc *desc)
{
  LDKAssetManager *assets = s_procedural_manager();
  if (!assets || !s_procedural_owns((LDKAssetHandle){material.h}, LDK_ASSET_TYPE_MATERIAL)) return false;
  const LDKAssetMaterialData *data = ldk_asset_manager_material_get_const(assets, material);
  if (!data) return false;
  *desc = data->descriptor;
  return true;
}

static bool s_script_material_commit(LDKAssetMaterial material, const LDKMaterialDesc *desc)
{
  return ldk_asset_manager_material_update(s_procedural_manager(), material, desc);
}

static bool s_script_material_textured(const LDKMaterialDesc *desc)
{
  return desc->type == LDK_MATERIAL_TYPE_TEXTURED || desc->type == LDK_MATERIAL_TYPE_TEXTURED_UNLIT;
}

bool ldk_script_material_color_set(LDKAssetMaterial material, u32 color)
{
  LDKMaterialDesc desc;
  if (!s_script_material_edit(material, &desc)) return false;
  if (s_script_material_textured(&desc)) desc.args.textured.color = color;
  else desc.args.vertex_color.color = color;
  return s_script_material_commit(material, &desc);
}

bool ldk_script_material_texture_set(LDKAssetMaterial material, u32 slot, LDKAssetImage image)
{
  LDKMaterialDesc desc;
  if (!s_script_material_edit(material, &desc) ||
      (slot == LDK_MATERIAL_TEXTURE_SLOT_ALBEDO && !s_script_material_textured(&desc)) ||
      (!x_handle_is_null(image.h) && !ldk_asset_manager_image_is_alive(s_procedural_manager(), image))) return false;
  return ldk_material_texture_slot_set(&desc, slot, image) && s_script_material_commit(material, &desc);
}

LDKAssetImage ldk_script_material_texture_get(LDKAssetMaterial material, u32 slot)
{
  LDKAssetManager *assets = s_procedural_manager();
  const LDKAssetMaterialData *data = assets ? ldk_asset_manager_material_get_const(assets, material) : NULL;
  return data ? ldk_material_texture_slot_get(&data->descriptor, slot) : ldk_asset_image_null();
}

bool ldk_script_material_specular_set(LDKAssetMaterial material, float value)
{
  LDKMaterialDesc desc;
  if (!isfinite(value) || value < 0.0f || !s_script_material_edit(material, &desc)) return false;
  desc.surface.specular = value;
  return s_script_material_commit(material, &desc);
}

bool ldk_script_material_shininess_set(LDKAssetMaterial material, float value)
{
  LDKMaterialDesc desc;
  if (!isfinite(value) || value < 0.0f || !s_script_material_edit(material, &desc)) return false;
  desc.surface.shininess = value;
  return s_script_material_commit(material, &desc);
}

bool ldk_script_material_emission_set(LDKAssetMaterial material, float value)
{
  LDKMaterialDesc desc;
  if (!isfinite(value) || value < 0.0f || !s_script_material_edit(material, &desc)) return false;
  desc.surface.emission = value;
  return s_script_material_commit(material, &desc);
}

static bool s_script_material_uv_set(LDKAssetMaterial material, u32 slot, Vec2 value, bool scale)
{
  LDKMaterialDesc desc;
  if (slot >= LDK_MATERIAL_TEXTURE_SLOT_COUNT || !isfinite(value.x) || !isfinite(value.y) ||
      !s_script_material_edit(material, &desc) ||
      (slot == LDK_MATERIAL_TEXTURE_SLOT_ALBEDO && !s_script_material_textured(&desc))) return false;
  LDKMaterialTextureSettings settings = ldk_material_texture_settings_get(&desc, slot);
  settings.independent = true;
  if (scale) settings.uv_scale = value;
  else settings.uv_offset = value;
  desc.texture_settings[slot] = settings;
  return s_script_material_commit(material, &desc);
}

bool ldk_script_material_uv_scale_set(LDKAssetMaterial material, u32 slot, Vec2 scale)
{
  return s_script_material_uv_set(material, slot, scale, true);
}

bool ldk_script_material_uv_offset_set(LDKAssetMaterial material, u32 slot, Vec2 offset)
{
  return s_script_material_uv_set(material, slot, offset, false);
}

static bool s_script_ray_make(Vec3 origin, Vec3 direction, LDKRay *ray)
{
  return s_script_vec3_finite(origin) && s_script_vec3_finite(direction) &&
      isfinite(vec3_len2(direction)) && ldk_ray_make(origin, direction, ray);
}

static bool s_script_ray_hit_valid(const LDKRaycastHit *hit)
{
  return s_script_vec3_finite(hit->position) && s_script_vec3_finite(hit->normal) &&
      isfinite(hit->distance) && hit->distance >= 0.0f;
}

static bool s_script_ray_outputs(bool found, const LDKRaycastHit *hit,
    Vec3 *position, Vec3 *normal, float *distance)
{
  found = found && s_script_ray_hit_valid(hit);
  if (position) *position = found ? hit->position : (Vec3){0};
  if (normal) *normal = found ? hit->normal : (Vec3){0};
  if (distance) *distance = found ? hit->distance : 0.0f;
  return found;
}

bool ldk_script_raycast_plane(Vec3 origin, Vec3 direction, Vec3 plane_point,
    Vec3 plane_normal, Vec3 *position, Vec3 *normal, float *distance)
{
  LDKRay ray;
  LDKRaycastHit hit = {0};
  bool found = s_script_ray_make(origin, direction, &ray) &&
      s_script_vec3_finite(plane_point) && s_script_vec3_finite(plane_normal) &&
      isfinite(vec3_len2(plane_normal)) && ldk_raycast_plane(ray, plane_point, plane_normal, &hit);
  return s_script_ray_outputs(found, &hit, position, normal, distance);
}

bool ldk_script_raycast_triangle(Vec3 origin, Vec3 direction, Vec3 a, Vec3 b,
    Vec3 c, Vec3 *position, Vec3 *normal, float *distance)
{
  LDKRay ray;
  LDKRaycastHit hit = {0};
  bool found = s_script_ray_make(origin, direction, &ray) && s_script_vec3_finite(a) &&
      s_script_vec3_finite(b) && s_script_vec3_finite(c) && ldk_raycast_triangle(ray, a, b, c, &hit);
  return s_script_ray_outputs(found, &hit, position, normal, distance);
}

bool ldk_script_raycast_mesh(Vec3 origin, Vec3 direction, LDKAssetMesh asset,
    u32 mesh_index, Vec3 *position, Vec3 *normal, float *distance)
{
  LDKRay ray;
  LDKRaycastHit hit = {0};
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKMeshData *mesh = assets ? ldk_asset_manager_mesh_data_at(assets, asset, mesh_index) : NULL;
  bool found = mesh && s_script_ray_make(origin, direction, &ray) && ldk_raycast_mesh(ray, mesh, &hit);
  return s_script_ray_outputs(found, &hit, position, normal, distance);
}

bool ldk_script_raycast_mesh_transformed(Vec3 origin, Vec3 direction, LDKAssetMesh asset,
    u32 mesh_index, Mat4 world, Vec3 *position, Vec3 *normal, float *distance)
{
  LDKRay ray;
  LDKRaycastHit hit = {0};
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKMeshData *mesh = assets ? ldk_asset_manager_mesh_data_at(assets, asset, mesh_index) : NULL;
  bool found = mesh && s_script_ray_make(origin, direction, &ray) &&
      ldk_raycast_mesh_transformed(ray, mesh, world, &hit);
  return s_script_ray_outputs(found, &hit, position, normal, distance);
}

static bool s_script_raycast_entity(LDKAssetManager *assets, LDKRay ray,
    LDKEntity entity, LDKRaycastHit *hit)
{
  const LDKMeshSource *source = ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_MESH_SOURCE);
  if (!source || !ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_MESH_SOURCE)) return false;
  const LDKMeshData *mesh = ldk_asset_manager_mesh_data_at(assets, source->source_asset, source->mesh_index);
  Mat4 world;
  return mesh && ldk_scenegraph_update_entity(entity) && ldk_transform_get_world_matrix(entity, &world) &&
      ldk_raycast_mesh_transformed(ray, mesh, world, hit) && s_script_ray_hit_valid(hit);
}

bool ldk_script_raycast_entity(Vec3 origin, Vec3 direction, LDKEntity entity,
    Vec3 *position, Vec3 *normal, float *distance)
{
  LDKRay ray;
  LDKRaycastHit hit = {0};
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  bool found = assets && s_script_ray_make(origin, direction, &ray) && s_script_raycast_entity(assets, ray, entity, &hit);
  return s_script_ray_outputs(found, &hit, position, normal, distance);
}

typedef struct LDKScriptRaycastScene
{
  LDKAssetManager *assets;
  LDKRay ray;
  float max_distance;
  LDKEntity entity;
  LDKRaycastHit hit;
} LDKScriptRaycastScene;

static bool s_script_raycast_scene_visit(LDKEntity entity, LDKEntityInfo *info, void *user)
{
  LDKScriptRaycastScene *query = user;
  if (info->internal_flags & (LDK_ENTITY_INTERNAL_EDITOR | LDK_ENTITY_INTERNAL_PENDING_DELETE)) return true;
  LDKRaycastHit hit;
  if (s_script_raycast_entity(query->assets, query->ray, entity, &hit) &&
      hit.distance <= query->max_distance &&
      (x_handle_is_null(query->entity) || hit.distance < query->hit.distance))
  {
    query->entity = entity;
    query->hit = hit;
  }
  return true;
}

LDKEntity ldk_script_raycast_scene_meshes(Vec3 origin, Vec3 direction, float max_distance,
    Vec3 *position, Vec3 *normal, float *distance)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  LDKScriptRaycastScene query = {.assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER),
      .max_distance = max_distance, .entity = x_handle_null()};
  if (registry && query.assets && isfinite(max_distance) && max_distance >= 0.0f &&
      s_script_ray_make(origin, direction, &query.ray))
    ldk_entity_foreach(registry, s_script_raycast_scene_visit, &query);
  s_script_ray_outputs(!x_handle_is_null(query.entity), &query.hit, position, normal, distance);
  return query.entity;
}

bool ldk_script_screen_ray(LDKEntity camera, Vec2 screen_position, Vec2 viewport_size,
    Vec3 *origin, Vec3 *direction)
{
  return ldk_camera_screen_to_ray(camera, screen_position, viewport_size, origin, direction);
}

static bool s_spatial_result(bool found, const LDKSpatialRaycastHit *hit,
    LDKEntity *entity, Vec3 *position, Vec3 *normal, float *distance)
{
  if (entity) *entity = found ? hit->entity : x_handle_null();
  if (position) *position = found ? hit->hit.position : (Vec3){0};
  if (normal) *normal = found ? hit->hit.normal : (Vec3){0};
  if (distance) *distance = found ? hit->hit.distance : 0.0f;
  return found;
}

bool ldk_script_raycast(Vec3 origin, Vec3 direction, float max_distance,
    u32 layer_mask, LDKEntity ignore_entity, LDKEntity *entity,
    Vec3 *position, Vec3 *normal, float *distance)
{
  LDKSpatialRaycastHit hit;
  bool found = layer_mask <= UINT16_MAX &&
      ldk_spatial_raycast((LDKRay){origin, direction},
          max_distance, (u16)layer_mask, ignore_entity, &hit);
  return s_spatial_result(found, &hit, entity, position, normal, distance);
}

bool ldk_script_screen_raycast(LDKEntity camera, Vec2 screen_position,
    float max_distance, u32 layer_mask, LDKEntity ignore_entity,
    LDKEntity *entity, Vec3 *position, Vec3 *normal, float *distance)
{
  Vec2 size = ldki_input_game_view_size();
  Vec3 origin, direction;
  if (screen_position.x >= 0 && screen_position.y >= 0 &&
      screen_position.x < size.x && screen_position.y < size.y &&
      ldk_camera_screen_to_ray(camera, screen_position, size, &origin, &direction))
    return ldk_script_raycast(origin, direction, max_distance, layer_mask,
        ignore_entity, entity, position, normal, distance);
  return s_spatial_result(false, NULL, entity, position, normal, distance);
}

bool ldk_script_mouse_raycast(LDKEntity camera, float max_distance,
    u32 layer_mask, LDKEntity ignore_entity, LDKEntity *entity,
    Vec3 *position, Vec3 *normal, float *distance)
{
  if (!ldk_engine_is_initialized())
    return s_spatial_result(false, NULL, entity, position, normal, distance);
  return ldk_script_screen_raycast(camera, ldk_script_mouse_position(),
      max_distance, layer_mask, ignore_entity, entity, position, normal, distance);
}

bool ldk_script_sphere_cast(Vec3 center, float radius, Vec3 direction,
    float max_distance, u32 layer_mask, LDKEntity ignore_entity,
    LDKEntity *entity, Vec3 *position, Vec3 *normal, float *distance)
{
  LDKSpatialRaycastHit hit;
  bool found = layer_mask <= UINT16_MAX &&
      ldk_spatial_sphere_cast(center, radius, direction,
          max_distance, (u16)layer_mask, ignore_entity, &hit);
  return s_spatial_result(found, &hit, entity, position, normal, distance);
}

bool ldk_script_box_cast(Vec3 center, Vec3 half_extents, Quat rotation,
    Vec3 direction, float max_distance, u32 layer_mask,
    LDKEntity ignore_entity, LDKEntity *entity, Vec3 *position, Vec3 *normal,
    float *distance)
{
  LDKSpatialRaycastHit hit;
  bool found = layer_mask <= UINT16_MAX &&
      ldk_spatial_box_cast(center, half_extents, rotation, direction,
          max_distance, (u16)layer_mask, ignore_entity, &hit);
  return s_spatial_result(found, &hit, entity, position, normal, distance);
}

bool ldk_script_capsule_cast(Vec3 a, Vec3 b, float radius, Vec3 direction,
    float max_distance, u32 layer_mask, LDKEntity ignore_entity,
    LDKEntity *entity, Vec3 *position, Vec3 *normal, float *distance)
{
  LDKSpatialRaycastHit hit;
  bool found = layer_mask <= UINT16_MAX &&
      ldk_spatial_capsule_cast(a, b, radius, direction,
          max_distance, (u16)layer_mask, ignore_entity, &hit);
  return s_spatial_result(found, &hit, entity, position, normal, distance);
}

static LDKScriptCollection *s_overlap_array(u32 *count)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  if (count) *count = 0;
  if (!runtime || !runtime->active_node) return NULL;
  u32 id = runtime->active_node;
  for (LDKScriptCollection *entry = runtime->collections;
      entry; entry = entry->next)
  {
    if (entry->query_node == id)
    {
      x_array_clear(entry->values);
      return entry;
    }
  }
  LDKFunctionValue ref =
      ldki_script_collection_create(LDK_TYPE_COLLECTION_OF(LDK_FIELD_ENTITY));
  LDKScriptCollection *entry = ldki_script_collection_find(&ref);
  if (entry) entry->query_node = id;
  return entry;
}

static bool s_overlap_add(LDKEntity entity, void *user)
{
  LDKScriptCollection *entry = user;
  return x_array_count(entry->values) < entry->limit &&
      x_array_add(entry->values, &entity) == XARRAY_OK;
}

static LDKScriptEntityArray s_overlap_finish(LDKScriptCollection *entry,
    u32 visited, u32 *count)
{
  if (visited != x_array_count(entry->values))
  {
    x_array_clear(entry->values);
    return 0;
  }
  if (count) *count = visited;
  return entry->id;
}

LDKScriptEntityArray ldk_script_overlap_sphere(Vec3 center, float radius,
    u32 layer_mask, LDKEntity ignore_entity, u32 *count)
{
  LDKScriptCollection *entry = s_overlap_array(count);
  if (!entry || layer_mask > UINT16_MAX) return 0;
  u32 visited = ldk_spatial_overlap_sphere(center, radius,
      (u16)layer_mask, ignore_entity, s_overlap_add, entry);
  return s_overlap_finish(entry, visited, count);
}

LDKScriptEntityArray ldk_script_overlap_box(Vec3 center, Vec3 half_extents,
    Quat rotation, u32 layer_mask, LDKEntity ignore_entity, u32 *count)
{
  LDKScriptCollection *entry = s_overlap_array(count);
  if (!entry || layer_mask > UINT16_MAX) return 0;
  u32 visited = ldk_spatial_overlap_box(center, half_extents, rotation,
      (u16)layer_mask, ignore_entity, s_overlap_add, entry);
  return s_overlap_finish(entry, visited, count);
}

LDKScriptEntityArray ldk_script_overlap_capsule(Vec3 a, Vec3 b, float radius,
    u32 layer_mask, LDKEntity ignore_entity, u32 *count)
{
  LDKScriptCollection *entry = s_overlap_array(count);
  if (!entry || layer_mask > UINT16_MAX) return 0;
  u32 visited = ldk_spatial_overlap_capsule(a, b, radius,
      (u16)layer_mask, ignore_entity, s_overlap_add, entry);
  return s_overlap_finish(entry, visited, count);
}

static const LDKRenderer *s_script_rhi_renderer(void)
{
  const LDKRenderer *renderer = ldk_engine_is_initialized() ?
      ldk_module_get(LDK_MODULE_RENDERER) : NULL;
  return renderer && renderer->rhi &&
      renderer->rhi->backend_type != LDK_RHI_BACKEND_NONE ? renderer : NULL;
}

const char *ldk_script_rhi_backend_name(void)
{
  const LDKRenderer *renderer = s_script_rhi_renderer();
  if (!renderer) return "None";
  switch (renderer->rhi->backend_type)
  {
  case LDK_RHI_BACKEND_OPENGL33: return "OpenGL 3.3";
  default: return "Unknown";
  }
}

static bool s_script_rhi_stats(LDKRHIFrameStats *stats)
{
  const LDKRenderer *renderer = s_script_rhi_renderer();
  *stats = (LDKRHIFrameStats){0};
  if (!renderer) return false;
  *stats = ldk_renderer_last_frame_stats_get(renderer).rhi;
  return true;
}

bool ldk_script_rhi_buffer_activity(u32 *created, u32 *destroyed, u32 *updated)
{
  LDKRHIFrameStats stats;
  bool ok = s_script_rhi_stats(&stats);
  if (created) *created = stats.buffer_create_count;
  if (destroyed) *destroyed = stats.buffer_destroy_count;
  if (updated) *updated = stats.buffer_update_count;
  return ok;
}

bool ldk_script_rhi_texture_activity(u32 *created, u32 *destroyed)
{
  LDKRHIFrameStats stats;
  bool ok = s_script_rhi_stats(&stats);
  if (created) *created = stats.texture_create_count;
  if (destroyed) *destroyed = stats.texture_destroy_count;
  return ok;
}

bool ldk_script_rhi_framebuffer_activity(u32 *created, u32 *destroyed)
{
  LDKRHIFrameStats stats;
  bool ok = s_script_rhi_stats(&stats);
  if (created) *created = stats.framebuffer_create_count;
  if (destroyed) *destroyed = stats.framebuffer_destroy_count;
  return ok;
}

u64 ldk_script_rhi_buffer_upload_bytes(void)
{
  LDKRHIFrameStats stats;
  s_script_rhi_stats(&stats);
  return stats.buffer_update_bytes;
}

bool ldk_script_rhi_geometry_upload_bytes(u64 *vertex, u64 *index, u64 *instance)
{
  LDKRHIFrameStats stats;
  bool ok = s_script_rhi_stats(&stats);
  if (vertex) *vertex = stats.vertex_buffer_update_bytes;
  if (index) *index = stats.index_buffer_update_bytes;
  if (instance) *instance = stats.instance_buffer_update_bytes;
  return ok;
}

bool ldk_script_rhi_other_upload_bytes(u64 *uniform, u64 *other)
{
  LDKRHIFrameStats stats;
  bool ok = s_script_rhi_stats(&stats);
  if (uniform) *uniform = stats.uniform_buffer_update_bytes;
  if (other) *other = stats.other_buffer_update_bytes;
  return ok;
}

static LDKLineComponent *s_script_line(LDKEntity entity)
{
  return ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_LINE);
}

static LDKLineSegment s_script_line_segment(Vec3 start, Vec3 end,
    u32 start_color, u32 end_color, float start_width, float end_width,
    float start_alpha, float end_alpha)
{
  return (LDKLineSegment){.pos_start = start, .pos_end = end,
      .initial_color = start_color, .final_color = end_color,
      .initial_width = start_width, .final_width = end_width,
      .initial_alpha = start_alpha, .final_alpha = end_alpha};
}

bool ldk_script_line_add(LDKEntity entity, Vec3 start, Vec3 end,
    u32 start_color, u32 end_color, float start_width, float end_width,
    float start_alpha, float end_alpha, u32 *index)
{
  if (index) *index = UINT32_MAX;
  LDKLineSegment segment = s_script_line_segment(start, end, start_color, end_color,
      start_width, end_width, start_alpha, end_alpha);
  return ldk_line_segment_add(s_script_line(entity), &segment, index);
}

bool ldk_script_line_set(LDKEntity entity, u32 index, Vec3 start, Vec3 end,
    u32 start_color, u32 end_color, float start_width, float end_width,
    float start_alpha, float end_alpha)
{
  LDKLineSegment segment = s_script_line_segment(start, end, start_color, end_color,
      start_width, end_width, start_alpha, end_alpha);
  return ldk_line_segment_set(s_script_line(entity), index, &segment);
}

bool ldk_script_line_positions_get(LDKEntity entity, u32 index, Vec3 *start, Vec3 *end)
{
  const LDKLineSegment *segment = ldk_line_segment_get(s_script_line(entity), index);
  if (start) *start = segment ? segment->pos_start : (Vec3){0};
  if (end) *end = segment ? segment->pos_end : (Vec3){0};
  return segment != NULL;
}

bool ldk_script_line_colors_get(LDKEntity entity, u32 index, u32 *start_color, u32 *end_color)
{
  const LDKLineSegment *segment = ldk_line_segment_get(s_script_line(entity), index);
  if (start_color) *start_color = segment ? segment->initial_color : 0u;
  if (end_color) *end_color = segment ? segment->final_color : 0u;
  return segment != NULL;
}

bool ldk_script_line_widths_get(LDKEntity entity, u32 index, float *start_width, float *end_width)
{
  const LDKLineSegment *segment = ldk_line_segment_get(s_script_line(entity), index);
  if (start_width) *start_width = segment ? segment->initial_width : 0.0f;
  if (end_width) *end_width = segment ? segment->final_width : 0.0f;
  return segment != NULL;
}

bool ldk_script_line_alphas_get(LDKEntity entity, u32 index, float *start_alpha, float *end_alpha)
{
  const LDKLineSegment *segment = ldk_line_segment_get(s_script_line(entity), index);
  if (start_alpha) *start_alpha = segment ? segment->initial_alpha : 0.0f;
  if (end_alpha) *end_alpha = segment ? segment->final_alpha : 0.0f;
  return segment != NULL;
}

bool ldk_script_line_remove(LDKEntity entity, u32 index)
{
  return ldk_line_segment_remove(s_script_line(entity), index);
}

u32 ldk_script_line_count(LDKEntity entity)
{
  return ldk_line_segment_count(s_script_line(entity));
}

bool ldk_script_line_clear(LDKEntity entity)
{
  LDKLineComponent *line = s_script_line(entity);
  if (!line) return false;
  ldk_line_clear(line);
  return true;
}

bool ldk_script_line_max_segments_set(LDKEntity entity, u32 maximum)
{
  return ldk_line_max_segments_set(s_script_line(entity), maximum);
}

bool ldk_script_trail_clear(LDKEntity entity)
{
  LDKTrailComponent *trail = ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_TRAIL);
  LDKLineComponent *line = s_script_line(entity);
  if (!trail || !line) return false;
  ldk_trail_clear(trail, line);
  return true;
}

static LDKParticleEmitter *s_script_emitter(LDKEntity entity)
{
  return ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_PARTICLE_EMITTER);
}

bool ldk_script_particle_play(LDKEntity entity)
{
  LDKParticleEmitter *emitter = s_script_emitter(entity);
  return emitter && ldk_particle_emitter_play(emitter);
}

bool ldk_script_particle_restart(LDKEntity entity)
{
  LDKParticleEmitter *emitter = s_script_emitter(entity);
  return emitter && ldk_particle_emitter_restart(emitter);
}

bool ldk_script_particle_stop(LDKEntity entity)
{
  LDKParticleEmitter *emitter = s_script_emitter(entity);
  if (!emitter) return false;
  ldk_particle_emitter_stop(emitter);
  return true;
}

bool ldk_script_particle_emit_bursts(LDKEntity entity, u32 count)
{
  LDKParticleEmitter *emitter = s_script_emitter(entity);
  return emitter && ldk_particle_emitter_emit_bursts(emitter, count);
}

bool ldk_script_particle_emit_for(LDKEntity entity, float seconds)
{
  LDKParticleEmitter *emitter = s_script_emitter(entity);
  return emitter && ldk_particle_emitter_emit_for(emitter, seconds);
}

bool ldk_script_particle_clear(LDKEntity entity)
{
  LDKParticleEmitter *emitter = s_script_emitter(entity);
  if (!emitter) return false;
  ldk_particle_emitter_clear(emitter);
  return true;
}

static LDKAudio *s_script_audio(void)
{
  return ldk_engine_is_initialized() ? ldk_module_get(LDK_MODULE_AUDIO) : NULL;
}

/* Remove retired native voices before resolving an ID or allocating another.
 * The monotonic script ID is never reused, even if the native slot is reused. */
static LDKScriptAudioVoice *s_script_voice_find(LDKAudio *audio, u64 id)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  if (!audio || !runtime) return NULL;
  LDKScriptAudioVoice *found = NULL;
  LDKScriptAudioVoice **link = &runtime->voices;
  while (*link)
  {
    LDKScriptAudioVoice *entry = *link;
    if (!ldk_audio_voice_is_alive(audio, entry->voice))
    {
      *link = entry->next;
      free(entry);
      continue;
    }
    if (entry->id == id) found = entry;
    link = &entry->next;
  }
  return found;
}

u64 ldk_script_audio_voice_play(LDKAssetAudio asset, float volume, bool loop,
    bool spatialized, Vec3 position, float range)
{
  LDKScriptRuntime *runtime = ldki_script_runtime_current();
  LDKAudio *audio = s_script_audio();
  if (!audio || !runtime || s_voice_next_id == UINT64_MAX ||
      !isfinite(volume) || volume < 0.0f || !isfinite(range) || range <= 0.0f ||
      !s_script_vec3_finite(position)) return 0;
  (void)s_script_voice_find(audio, 0);
  LDKScriptAudioVoice *entry = calloc(1, sizeof(*entry));
  if (!entry) return 0;
  LDKAudioPlayDesc desc = ldk_audio_play_desc_default();
  desc.volume = volume;
  desc.loop = loop;
  desc.spatialized = spatialized;
  desc.position = position;
  desc.range = range;
  entry->voice = ldk_audio_asset_play(audio, asset, &desc);
  if (!ldk_audio_voice_is_alive(audio, entry->voice))
  {
    free(entry);
    return 0;
  }
  entry->id = ++s_voice_next_id;
  entry->next = runtime->voices;
  runtime->voices = entry;
  return entry->id;
}

bool ldk_script_audio_voice_stop(u64 voice)
{
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  if (!entry) return false;
  ldk_audio_voice_stop(audio, entry->voice);
  (void)s_script_voice_find(audio, 0);
  return true;
}

bool ldk_script_audio_voice_is_alive(u64 voice)
{
  return s_script_voice_find(s_script_audio(), voice) != NULL;
}

bool ldk_script_audio_voice_is_playing(u64 voice)
{
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  return entry && ldk_audio_voice_is_playing(audio, entry->voice);
}

bool ldk_script_audio_voice_volume_set(u64 voice, float volume)
{
  if (!isfinite(volume) || volume < 0.0f) return false;
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  return entry && ldk_audio_voice_volume_set(audio, entry->voice, volume);
}

bool ldk_script_audio_voice_position_set(u64 voice, Vec3 position)
{
  if (!s_script_vec3_finite(position)) return false;
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  return entry && ldk_audio_voice_position_set(audio, entry->voice, position);
}

bool ldk_script_audio_voice_range_set(u64 voice, float range)
{
  if (!isfinite(range) || range <= 0.0f) return false;
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  return entry && ldk_audio_voice_range_set(audio, entry->voice, range);
}

bool ldk_script_audio_voice_loop_set(u64 voice, bool loop)
{
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  return entry && ldk_audio_voice_loop_set(audio, entry->voice, loop);
}

bool ldk_script_audio_voice_priority_set(u64 voice, const char *priority)
{
  if (!priority) return false;
  LDKAudioPriority value;
  if (!strcmp(priority, "LDK_AUDIO_PRIORITY_LOW")) value = LDK_AUDIO_PRIORITY_LOW;
  else if (!strcmp(priority, "LDK_AUDIO_PRIORITY_NORMAL")) value = LDK_AUDIO_PRIORITY_NORMAL;
  else if (!strcmp(priority, "LDK_AUDIO_PRIORITY_HIGH")) value = LDK_AUDIO_PRIORITY_HIGH;
  else if (!strcmp(priority, "LDK_AUDIO_PRIORITY_CRITICAL")) value = LDK_AUDIO_PRIORITY_CRITICAL;
  else return false;
  LDKAudio *audio = s_script_audio();
  LDKScriptAudioVoice *entry = s_script_voice_find(audio, voice);
  return entry && ldk_audio_voice_priority_set(audio, entry->voice, value);
}

static LDKTerrainComponent *s_script_terrain(LDKEntity entity)
{
  return ldk_engine_is_initialized() && ldk_ecs_entity_is_alive(entity) ?
      ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_TERRAIN) : NULL;
}

bool ldk_script_terrain_heightmap_info(LDKEntity entity, u32 *width,
    u32 *height, bool *has_heightmap)
{
  if (width) *width = 0;
  if (height) *height = 0;
  if (has_heightmap) *has_heightmap = false;
  const LDKTerrainComponent *terrain = s_script_terrain(entity);
  if (!terrain) return false;
  if (width) *width = terrain->terrain.width;
  if (height) *height = terrain->terrain.height;
  if (has_heightmap) *has_heightmap = terrain->heightmap != NULL;
  return true;
}

bool ldk_script_terrain_heightmap_set(LDKEntity entity, LDKAssetImage image)
{
  LDKTerrainComponent *component = s_script_terrain(entity);
  LDKImageInfo info;
  if (!component || !s_script_image_info(s_procedural_manager(), image, &info)) return false;
  LDKTerrain terrain = component->terrain;
  terrain.heightmap_path = (LDKAssetPath){0};
  terrain.width = info.width;
  terrain.height = info.height;
  return ldk_terrain_component_set(component, &terrain, &info);
}

bool ldk_script_terrain_heightmap_region_set(LDKEntity entity, LDKAssetImage image,
    u32 x, u32 y, u32 width, u32 height)
{
  LDKTerrainComponent *terrain = s_script_terrain(entity);
  LDKImageInfo info;
  return terrain && s_script_image_info(s_procedural_manager(), image, &info) &&
      ldk_terrain_component_heightmap_region_set(terrain, &info, x, y, width, height);
}

/* Read published image data only, matching the Apply Image Changes contract. */
static bool s_script_terrain_mask(const LDKTerrainComponent *terrain,
    LDKAssetImage mask, LDKImageInfo *info, size_t *count)
{
  if (!terrain || !terrain->terrain.width || !terrain->terrain.height ||
      (u64)terrain->terrain.width * terrain->terrain.height > SIZE_MAX / 8u) return false;
  *count = (size_t)terrain->terrain.width * terrain->terrain.height;
  *info = (LDKImageInfo){0};
  return x_handle_is_null(mask.h) ||
      (s_script_image_info(s_procedural_manager(), mask, info) &&
       info->width == terrain->terrain.width && info->height == terrain->terrain.height);
}

static u8 s_script_terrain_mask_weight(const LDKImageInfo *info, size_t i)
{
  if (!info->pixels) return 0;
  if (info->bytes_per_channel == 1u) return info->pixels[i * 4u];
  u16 value;
  memcpy(&value, info->pixels + i * 8u, sizeof(value));
  return (u8)(((u32)value * 255u + 32767u) / 65535u);
}

bool ldk_script_terrain_surface_paint_set(LDKEntity entity, u32 surface, LDKAssetImage mask)
{
  LDKTerrainComponent *terrain = s_script_terrain(entity);
  LDKImageInfo info;
  size_t count;
  if (!terrain || surface >= terrain->terrain.surface_count ||
      surface >= LDK_TERRAIN_SURFACE_COUNT || !s_script_terrain_mask(terrain, mask, &info, &count)) return false;
  u8 *samples = calloc(count, LDK_TERRAIN_SURFACE_COUNT);
  if (!samples) return false;
  if (terrain->surface_paint)
    memcpy(samples, terrain->surface_paint, count * LDK_TERRAIN_SURFACE_COUNT);
  for (size_t i = 0; i < count; ++i)
  {
    u8 *weights = samples + i * LDK_TERRAIN_SURFACE_COUNT;
    u32 used = 0;
    for (u32 j = 0; j < LDK_TERRAIN_SURFACE_COUNT; ++j)
      if (j != surface) used += weights[j];
    if (used > 255u) { free(samples); return false; }
    u8 weight = s_script_terrain_mask_weight(&info, i);
    weights[surface] = weight > 255u - used ? (u8)(255u - used) : weight;
  }
  bool ok = ldk_terrain_component_surface_paint_set(terrain, samples);
  free(samples);
  return ok;
}

bool ldk_script_terrain_vegetation_density_set(LDKEntity entity, u64 layer, LDKAssetImage mask)
{
  LDKTerrainComponent *terrain = s_script_terrain(entity);
  LDKImageInfo info;
  size_t count;
  if (!s_script_terrain_mask(terrain, mask, &info, &count)) return false;
  if (!info.pixels) return ldk_terrain_component_vegetation_density_set(terrain, layer, NULL);
  u8 *samples = malloc(count);
  if (!samples) return false;
  for (size_t i = 0; i < count; ++i) samples[i] = s_script_terrain_mask_weight(&info, i);
  bool ok = ldk_terrain_component_vegetation_density_set(terrain, layer, samples);
  free(samples);
  return ok;
}

static bool s_script_terrain_region_valid(const LDKTerrainComponent *terrain,
    u32 x, u32 y, u32 width, u32 height)
{
  return terrain && width && height && x < terrain->terrain.width &&
      y < terrain->terrain.height && width <= terrain->terrain.width - x &&
      height <= terrain->terrain.height - y;
}

bool ldk_script_terrain_surface_paint_region_set(LDKEntity entity, u32 surface,
    LDKAssetImage mask, u32 x, u32 y, u32 width, u32 height)
{
  LDKTerrainComponent *terrain = s_script_terrain(entity);
  LDKImageInfo info;
  size_t count;
  if (!s_script_terrain_region_valid(terrain, x, y, width, height) ||
      surface >= terrain->terrain.surface_count || surface >= LDK_TERRAIN_SURFACE_COUNT ||
      !s_script_terrain_mask(terrain, mask, &info, &count)) return false;
  u8 *samples = malloc(count * LDK_TERRAIN_SURFACE_COUNT);
  if (!samples) return false;
  /* The native region setter reads only the initialized rectangle. */
  for (u32 row = y; row < y + height; ++row)
  {
    for (u32 col = x; col < x + width; ++col)
    {
      size_t i = (size_t)row * terrain->terrain.width + col;
      u8 *weights = samples + i * LDK_TERRAIN_SURFACE_COUNT;
      if (terrain->surface_paint)
        memcpy(weights, terrain->surface_paint + i * LDK_TERRAIN_SURFACE_COUNT,
            LDK_TERRAIN_SURFACE_COUNT);
      else
        memset(weights, 0, LDK_TERRAIN_SURFACE_COUNT);
      u32 used = 0;
      for (u32 j = 0; j < LDK_TERRAIN_SURFACE_COUNT; ++j)
        if (j != surface) used += weights[j];
      if (used > 255u) { free(samples); return false; }
      u8 weight = s_script_terrain_mask_weight(&info, i);
      weights[surface] = weight > 255u - used ? (u8)(255u - used) : weight;
    }
  }
  bool ok = ldk_terrain_component_surface_paint_region_set(terrain, samples, x, y, width, height);
  free(samples);
  return ok;
}

bool ldk_script_terrain_vegetation_density_region_set(LDKEntity entity, u64 layer,
    LDKAssetImage mask, u32 x, u32 y, u32 width, u32 height)
{
  LDKTerrainComponent *terrain = s_script_terrain(entity);
  LDKImageInfo info;
  size_t count;
  if (!s_script_terrain_region_valid(terrain, x, y, width, height) ||
      !s_script_terrain_mask(terrain, mask, &info, &count)) return false;
  bool found = false;
  for (u32 i = 0; i < terrain->terrain.vegetation_layer_count; ++i)
    if (terrain->terrain.vegetation_layers[i].id == layer) { found = true; break; }
  if (!layer || !found) return false;
  const bool has_mask = ldk_terrain_component_vegetation_density_get(terrain, layer) != NULL;
  u8 *samples = malloc(count);
  if (!samples) return false;
  /* Without a mask, the grass system samples an implicit weight of 1.
   * Materialize that default on the first edit to preserve the rest. */
  if (!has_mask) memset(samples, 255, count);
  for (u32 row = y; row < y + height; ++row)
    for (u32 col = x; col < x + width; ++col)
    {
      size_t i = (size_t)row * terrain->terrain.width + col;
      samples[i] = s_script_terrain_mask_weight(&info, i);
    }
  bool ok = has_mask ?
      ldk_terrain_component_vegetation_density_region_set(terrain, layer,
          samples, x, y, width, height) :
      ldk_terrain_component_vegetation_density_set(terrain, layer, samples);
  free(samples);
  return ok;
}

u32 ldk_script_terrain_vegetation_layer_count(LDKEntity entity)
{
  const LDKTerrainComponent *terrain = s_script_terrain(entity);
  return terrain ? terrain->terrain.vegetation_layer_count : 0;
}

u64 ldk_script_terrain_vegetation_layer_id(LDKEntity entity, u32 index)
{
  const LDKTerrainComponent *terrain = s_script_terrain(entity);
  return terrain && index < terrain->terrain.vegetation_layer_count ?
      terrain->terrain.vegetation_layers[index].id : 0;
}

/* Bound queued geometry, not only shape count: a sphere expands to 3 rings. */
#define S_SCRIPT_DEBUG_LINE_LIMIT 16384u

static bool s_script_debug_push(LDKScriptDebugShape shape, u32 lines)
{
  LDKScriptRuntime *instance = ldki_script_runtime_current();
  if (!instance || !lines || lines > S_SCRIPT_DEBUG_LINE_LIMIT - instance->debug_line_budget ||
      !isfinite(shape.thickness) || shape.thickness <= 0.0f) return false;
  if (instance->debug_shape_count == instance->debug_shape_capacity)
  {
    u32 capacity = instance->debug_shape_capacity ? instance->debug_shape_capacity * 2u : 32u;
    LDKScriptDebugShape *shapes = realloc(instance->debug_shapes, (size_t)capacity * sizeof(*shapes));
    if (!shapes) return false;
    instance->debug_shapes = shapes;
    instance->debug_shape_capacity = capacity;
  }
  instance->debug_shapes[instance->debug_shape_count++] = shape;
  instance->debug_line_budget += lines;
  return true;
}

static bool s_script_debug_two_points(LDKScriptDebugKind kind, Vec3 a, Vec3 b,
    u32 color, float thickness, bool depth_test, u32 lines)
{
  return s_script_vec3_finite(a) && s_script_vec3_finite(b) &&
      s_script_debug_push((LDKScriptDebugShape){.kind = kind, .a = a, .b = b,
          .color = color, .thickness = thickness, .depth_test = depth_test}, lines);
}

bool ldk_script_debug_line(Vec3 start, Vec3 end, u32 color, float thickness, bool depth_test)
{
  return s_script_debug_two_points(S_DEBUG_LINE, start, end, color, thickness, depth_test, 1u);
}

bool ldk_script_debug_arrow(Vec3 start, Vec3 end, u32 color, float thickness, bool depth_test)
{
  return s_script_debug_two_points(S_DEBUG_ARROW, start, end, color, thickness, depth_test, 5u);
}

bool ldk_script_debug_box(Vec3 minimum, Vec3 maximum, u32 color, float thickness, bool depth_test)
{
  return minimum.x <= maximum.x && minimum.y <= maximum.y && minimum.z <= maximum.z &&
      s_script_debug_two_points(S_DEBUG_BOX, minimum, maximum, color, thickness, depth_test, 12u);
}

static bool s_script_debug_round(LDKScriptDebugKind kind, Vec3 a, Vec3 b,
    float height, float radius, u32 segments, u32 color, float thickness, bool depth_test)
{
  if (!s_script_vec3_finite(a) || !s_script_vec3_finite(b) || !isfinite(radius) ||
      radius <= 0.0f || segments < 3u || segments > 4096u ||
      (kind != S_DEBUG_SPHERE && b.x == 0.0f && b.y == 0.0f && b.z == 0.0f) ||
      (kind == S_DEBUG_CONE && (!isfinite(height) || height <= 0.0f))) return false;
  u32 lines = kind == S_DEBUG_SPHERE ? segments * 3u :
      kind == S_DEBUG_CONE ? segments + 4u : segments;
  return s_script_debug_push((LDKScriptDebugShape){.kind = kind, .a = a, .b = b,
      .height = height, .radius = radius, .segments = segments, .color = color,
      .thickness = thickness, .depth_test = depth_test}, lines);
}

bool ldk_script_debug_sphere(Vec3 center, float radius, u32 segments, u32 color,
    float thickness, bool depth_test)
{
  return s_script_debug_round(S_DEBUG_SPHERE, center, (Vec3){0}, 0, radius, segments, color, thickness, depth_test);
}

bool ldk_script_debug_circle(Vec3 center, Vec3 normal, float radius, u32 segments,
    u32 color, float thickness, bool depth_test)
{
  return s_script_debug_round(S_DEBUG_CIRCLE, center, normal, 0, radius, segments, color, thickness, depth_test);
}

bool ldk_script_debug_cone(Vec3 apex, Vec3 direction, float height, float radius,
    u32 segments, u32 color, float thickness, bool depth_test)
{
  return s_script_debug_round(S_DEBUG_CONE, apex, direction, height, radius, segments, color, thickness, depth_test);
}

static bool s_script_debug_matrix_finite(Mat4 matrix)
{
  for (u32 i = 0; i < 16u; ++i) if (!isfinite(matrix.m[i])) return false;
  return true;
}

bool ldk_script_debug_axes(Mat4 world, float length, float thickness, bool depth_test)
{
  return isfinite(length) && length > 0.0f && s_script_debug_matrix_finite(world) &&
      s_script_debug_push((LDKScriptDebugShape){.kind = S_DEBUG_AXES, .matrix = world,
          .height = length, .thickness = thickness, .depth_test = depth_test}, 15u);
}

bool ldk_script_debug_frustum(Mat4 inverse_view_projection, u32 color, float thickness, bool depth_test)
{
  return s_script_debug_matrix_finite(inverse_view_projection) &&
      s_script_debug_push((LDKScriptDebugShape){.kind = S_DEBUG_FRUSTUM, .matrix = inverse_view_projection,
          .color = color, .thickness = thickness, .depth_test = depth_test}, 12u);
}

void ldki_script_runtime_debug_submit(LDKScriptRuntime *instance,
    bool has_main_camera)
{
  if (!instance || !instance->debug_shape_count) return;
  LDKRenderer *renderer = has_main_camera ? ldk_module_get(LDK_MODULE_RENDERER) : NULL;
  bool ok = true;
  if (renderer)
  {
    LDKDebugDraw draw = ldk_debug_draw_make(renderer, renderer->game_view);
    for (u32 i = 0; i < instance->debug_shape_count; ++i)
    {
      const LDKScriptDebugShape *shape = &instance->debug_shapes[i];
      draw.color = shape->color;
      draw.thickness = shape->thickness;
      draw.depth_test = shape->depth_test;
      bool submitted = false;
      switch (shape->kind)
      {
        case S_DEBUG_LINE: submitted = ldk_debug_draw_line(&draw, shape->a, shape->b); break;
        case S_DEBUG_ARROW: submitted = ldk_debug_draw_arrow(&draw, shape->a, shape->b); break;
        case S_DEBUG_BOX: submitted = ldk_debug_draw_box(&draw, shape->a, shape->b); break;
        case S_DEBUG_SPHERE: submitted = ldk_debug_draw_sphere(&draw, shape->a, shape->radius, shape->segments); break;
        case S_DEBUG_CIRCLE: submitted = ldk_debug_draw_circle(&draw, shape->a, shape->b, shape->radius, shape->segments); break;
        case S_DEBUG_CONE: submitted = ldk_debug_draw_cone(&draw, shape->a, shape->b, shape->height, shape->radius, shape->segments); break;
        case S_DEBUG_AXES: submitted = ldk_debug_draw_axes(&draw, shape->matrix, shape->height); break;
        case S_DEBUG_FRUSTUM: submitted = ldk_debug_draw_frustum(&draw, shape->matrix); break;
      }
      if (!submitted) ok = false;
    }
  }
  instance->debug_shape_count = instance->debug_line_budget = 0;
  if (!ok) ldk_log_warning("[Script] Debug Draw submission failed.\n");
}
