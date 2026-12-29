#define LDK_IMPL_STDX
#include "ldk_stdx.h"
#include "ldk_engine_internal.h"
#include "ldk_script_ui_canvas.h"

#include <ldk.h>
#include <math.h>
#include <ldk_game.h>
#include <ldk_os.h>
#include <ldk_mesh_asset.h>
#include <ldk_scene.h>
#include <ldk_script.h>
#include <ldk_skybox_asset.h>

#include <ldk_event.h>
#include <component/ldk_audio_source.h>
#include <component/ldk_camera.h>
#include <component/ldk_light.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_line.h>
#include <component/ldk_trail.h>
#include <component/ldk_material_instance.h>
#include <ldk_texture_atlas.h>
#include <component/ldk_post_processing.h>
#include <component/ldk_occlusion_reveal.h>
#include <component/ldk_instanced_mesh_source.h>
#include <component/ldk_particle_emitter.h>
#include <component/ldk_transform.h>
#include <component/ldk_text3d.h>
#include <component/ldk_keyframe_animation_source.h>

#include <system/ldk_creature_system.h>
#include <module/ldk_system.h>
#include <module/ldk_audio.h>
#include <ldk_scene_systems.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_asset_source.h>
#include <module/ldk_component.h>
#include <module/ldk_ecs.h>
#include <module/ldk_entity.h>
#include <module/ldk_jobs.h>
#include <module/ldk_renderer.h>
#ifdef LDK_EDITOR
#include "module/ldk_renderer_scene_view.h"
#endif
#include <ldk_profiler.h>
#include <module/ldk_scenegraph.h>
#include <module/ldk_scene_manager.h>

#include "ldk_rhi_gl33.h" // we only have one backend inplementation at the moment

#include <signal.h>
#include <string.h>
#include <stdio.h>

#define LDK_GAME_UI_DEFAULT_FONT "asset/InterDisplay-Regular.ttf"
#define LDK_GAME_UI_DEFAULT_FONT_SIZE 18

struct LDKRoot
{
  // Engine Modules
  LDKAudio audio;
  LDKJobs jobs;
  LDKAssetManager asset_manager;
  LDKAssetSource asset_source;
  LDKSceneManager scene_manager;
  LDKECS ecs;
  LDKConfig config;
  u32 post_process_reference_height;
  bool vsync_applied;
#ifdef LDK_EDITOR
  LDKUIRect editor_presentation_area;
  bool editor_use_game_view_resolution;
  u32 editor_preview_aspect_width, editor_preview_aspect_height;
#endif
  LDKEventQueue event_queue;
  bool typed_backlog_reported;
  LDKGame game;
  LDKUIContext game_ui;
  LDKScriptUICanvas game_ui_canvas;
  LDKFontInstance *game_ui_font_instance;
  LDKRHIContext rhi;
  LDKRenderer renderer;
  LDKAssetPath environment_path;
  u64 environment_source_revision;
  u64 environment_registry_revision;
  LDKAssetSkybox environment_asset;
  u64 environment_asset_revision;
  LDKResourceSkybox environment_resource;
  XLogger logger;
  i32 exit_code;
  bool running;
  bool game_started;
  bool game_paused;
  bool game_step_requested;
  bool game_updating;
  bool game_stop_requested;
  bool game_ui_initialized;
  bool game_ui_attempted;
  bool game_ui_input_focused;
  bool input_window_focused;
  bool game_mouse_capture_engaged;
  bool game_mouse_capture_stopping;
  u32 game_mouse_capture_discard_frames;
  bool game_mouse_capture_suppressed_delta;
  LDKPoint game_mouse_capture_center;
  LDKPoint game_mouse_capture_delta;
  LDKUITextInputState game_ui_text_input;
  LDKWindow window;
  LDKGCtx graphics;
  u64 previous_ticks;
};

static void s_camera_skybox_runtime_clear(LDKCamera *camera)
{
  if (!camera)
  {
    return;
  }

  camera->renderer_skybox = LDK_RESOURCE_SKYBOX_INVALID;
  camera->skybox_revision = 0;
  camera->runtime_skybox_asset = ldk_asset_skybox_null();
}

static void s_camera_skybox_runtime_sync(LDKRoot *e, LDKCamera *camera)
{
  const LDKAssetSkyboxData *skybox_data;

  if (!e || !camera)
  {
    return;
  }

  camera->renderer = &e->renderer;

  if (x_handle_is_null(camera->skybox_asset.h))
  {
    ldk_renderer_skybox_destroy(&e->renderer, camera->renderer_skybox);
    s_camera_skybox_runtime_clear(camera);
    return;
  }

  skybox_data = ldk_asset_manager_skybox_get_const(
      &e->asset_manager, camera->skybox_asset);
  if (!skybox_data)
  {
    ldk_renderer_skybox_destroy(&e->renderer, camera->renderer_skybox);
    s_camera_skybox_runtime_clear(camera);
    return;
  }

  if (ldk_renderer_skybox_is_valid(&e->renderer, camera->renderer_skybox) &&
      skybox_data->revision == camera->skybox_revision &&
      camera->runtime_skybox_asset.h.index == camera->skybox_asset.h.index &&
      camera->runtime_skybox_asset.h.version == camera->skybox_asset.h.version)
  {
    return;
  }

  ldk_renderer_skybox_destroy(&e->renderer, camera->renderer_skybox);
  s_camera_skybox_runtime_clear(camera);

  camera->renderer_skybox = ldk_renderer_skybox_create(
      &e->renderer, &e->asset_manager, &skybox_data->descriptor);
  if (ldk_renderer_skybox_is_valid(&e->renderer, camera->renderer_skybox))
  {
    camera->skybox_revision = skybox_data->revision;
    camera->runtime_skybox_asset = camera->skybox_asset;
  }
}


static void s_environment_sync(LDKRoot *e, const LDKSceneProperties *properties)
{
  const LDKAssetPath *path = &properties->environment_map;
  if (strcmp(e->environment_path.buf, path->buf) ||
      e->environment_source_revision != e->asset_source.revision ||
      e->environment_registry_revision != e->asset_source.registry_revision)
  {
    ldk_renderer_skybox_destroy(&e->renderer, e->environment_resource);
    e->environment_resource = ldk_renderer_skybox_null();
    e->environment_asset_revision = 0;
    e->environment_asset = ldk_asset_skybox_null();
    e->environment_path = *path;
    e->environment_source_revision = e->asset_source.revision;
    e->environment_registry_revision = e->asset_source.registry_revision;
    LDKAssetPath resolved;
    if (path->length && ldk_asset_source_reference_resolve(
            &e->asset_source, path->buf, &resolved))
    {
      LDKSkyboxIOContext context = {0};
      context.assets = &e->asset_manager;
      e->environment_asset = ldk_asset_manager_skybox_load_shared(
          &context, resolved.buf, NULL);
    }
    if (path->length && x_handle_is_null(e->environment_asset.h))
    {
      ldk_log_warning("Cannot load environment map '%s'. Reflections disabled.\n",
          path->buf);
    }
  }
  const LDKAssetSkyboxData *data = path->length &&
      !x_handle_is_null(e->environment_asset.h)
      ? ldk_asset_manager_skybox_get_const(&e->asset_manager, e->environment_asset)
      : NULL;
  if (data && (!ldk_renderer_skybox_is_valid(&e->renderer, e->environment_resource) ||
                  data->revision != e->environment_asset_revision))
  {
    ldk_renderer_skybox_destroy(&e->renderer, e->environment_resource);
    e->environment_resource = ldk_renderer_skybox_create(
        &e->renderer, &e->asset_manager, &data->descriptor);
    e->environment_asset_revision = data->revision;
  }
  if (!data)
  {
    ldk_renderer_skybox_destroy(&e->renderer, e->environment_resource);
    e->environment_resource = ldk_renderer_skybox_null();
  }
  ldk_renderer_environment_set(&e->renderer, e->environment_resource,
      properties->environment_intensity);
}

static LDKRoot g_engine;
static bool g_engine_initialized = false;

LDKScriptUICanvas *ldki_script_ui_canvas_for(LDKUIContext *ui)
{
  return g_engine.game_ui_initialized && ui == &g_engine.game_ui ?
      &g_engine.game_ui_canvas : NULL;
}

typedef struct LDKInputGameView
{
  float x;
  float y;
  float width;
  float height;
  u32 game_width;
  u32 game_height;
  bool valid;
} LDKInputGameView;

#ifdef LDK_EDITOR
static LDKInputGameView g_input_game_view;
#endif

static volatile sig_atomic_t g_handling_signal = 0;
static volatile sig_atomic_t g_signal_requested_stop = 0;
static volatile sig_atomic_t g_last_signal = 0;

static LDKRendererViewId s_renderer_view_id_from_entity(LDKEntity entity)
{
  return ((u64)entity.version << 32u) | ((u64)entity.index + 1u);
}

static bool s_mesh_source_material_resolve_values(LDKRoot *engine,
    const LDKMaterialDesc *material_desc,
    LDKResourceMaterial *renderer_material,
    LDKResourceTexture *renderer_texture,
    LDKResourceTexture *renderer_normal_map,
    LDKResourceTexture *renderer_specular_map, bool *material_dirty)
{
  if (!engine || !material_desc || !renderer_material || !renderer_texture ||
      !renderer_normal_map || !renderer_specular_map || !material_dirty)
  {
    return false;
  }

  if (!ldk_renderer_material_resolve(&engine->renderer, &engine->asset_manager,
          material_desc, renderer_material, renderer_texture,
          renderer_normal_map, renderer_specular_map))
  {
    return false;
  }

  *material_dirty = false;
  return true;
}
static bool s_mesh_source_material_resolve(
    LDKRoot *engine, LDKMeshSource *mesh_source, u32 material_slot)
{
  if (!engine || !mesh_source || material_slot >= mesh_source->material_count)
  {
    return false;
  }

  if (material_slot == 0)
  {
    return s_mesh_source_material_resolve_values(engine, &mesh_source->material,
        &mesh_source->renderer_material, &mesh_source->renderer_texture,
        &mesh_source->renderer_normal_map, &mesh_source->renderer_specular_map,
        &mesh_source->material_dirty);
  }

  LDKMeshSourceMaterialBinding *binding =
      ldk_mesh_source_additional_material_binding(
          mesh_source, material_slot);
  if (!binding)
  {
    return false;
  }

  return s_mesh_source_material_resolve_values(engine, &binding->material,
      &binding->renderer_material, &binding->renderer_texture,
      &binding->renderer_normal_map, &binding->renderer_specular_map,
      &binding->material_dirty);
}

/* Resolve once per sprite change or atlas reload; unchanged animations only
 * copy their cached rectangle to the render submission. The MaterialInstance
 * never owns the atlas or GPU material. */
static bool s_mesh_sprite_uv_rect(LDKRoot *engine, LDKEntity entity,
    const LDKMaterialDesc *material, bool allow_override, Vec4 *out_rect)
{
  const Vec4 identity = vec4_make(0.0f, 0.0f, 1.0f, 1.0f);
  /* Only the primary MeshSource material has a per-entity override. */
  LDKMaterialInstance *instance = allow_override ? ldk_ecs_component_get(
      entity, LDK_COMPONENT_TYPE_MATERIAL_INSTANCE) : NULL;
  *out_rect = identity;
  if (!material || x_handle_is_null(material->texture_atlases[0].h))
  {
    if (instance)
    {
      instance->atlas.h = x_handle_null();
      instance->cache_valid = false;
    }
    return true;
  }

  LDKAssetTextureAtlas asset = material->texture_atlases[0];
  const LDKAssetTextureAtlasData *data =
      ldk_asset_manager_texture_atlas_get_const(&engine->asset_manager, asset);
  if (instance)
  {
    instance->atlas = asset;
  }
  if (!data)
  {
    if (instance)
    {
      instance->cache_valid = false;
    }
    return true; /* Preserve the missing-texture fallback. */
  }

  const LDKAssetImageData *image =
      ldk_asset_manager_image_get_const(&engine->asset_manager, data->image);
  u32 image_width = image && image->image
      ? ldk_image_get_width(image->image) : 0u;
  u32 image_height = image && image->image
      ? ldk_image_get_height(image->image) : 0u;
  u64 default_id = material->texture_regions[0];
  u64 sprite_id = instance && instance->sprite_id
      ? instance->sprite_id : default_id;

  if (instance && instance->cache_valid &&
      instance->cached_atlas.h.index == asset.h.index &&
      instance->cached_atlas.h.version == asset.h.version &&
      instance->cached_revision == data->revision &&
      instance->cached_sprite_id == sprite_id &&
      instance->cached_default_sprite_id == default_id &&
      instance->cached_image_width == image_width &&
      instance->cached_image_height == image_height)
  {
    *out_rect = instance->cached_uv_rect;
    return instance->cached_drawable;
  }

  bool drawable = true;
  Vec4 rect = identity;
  u64 resolved_id = sprite_id;
  if (sprite_id)
  {
    float uv[4];
    const LDKTextureAtlasRegion *region =
        ldk_texture_atlas_region_find_const(&data->atlas, sprite_id);
    bool valid = region && ldk_texture_atlas_region_uv(
        region, image_width, image_height, uv);

    /* Prefer the authored default when an override is unavailable. */
    if (!valid && default_id && default_id != sprite_id)
    {
      region = ldk_texture_atlas_region_find_const(&data->atlas, default_id);
      valid = region && ldk_texture_atlas_region_uv(
          region, image_width, image_height, uv);
      if (valid)
      {
        resolved_id = default_id;
      }
    }

    /* An invalid region must never display the whole atlas by accident. */
    if (!valid)
    {
      for (u32 i = 0; i < data->atlas.region_count; ++i)
      {
        region = &data->atlas.regions[i];
        if (ldk_texture_atlas_region_uv(
                region, image_width, image_height, uv))
        {
          valid = true;
          resolved_id = region->id;
          break;
        }
      }
    }

    if (valid)
    {
      rect = vec4_make(uv[0], uv[1], uv[2], uv[3]);
    }
    else
    {
      drawable = false;
    }

    /* An invalid override is reported once per cache state, not per draw. */
    if (instance && resolved_id != sprite_id)
    {
      ldk_log_warning("Sprite region %llu is unavailable; using region %llu.\n",
          (unsigned long long)sprite_id,
          (unsigned long long)resolved_id);
    }
    else if (instance && !drawable)
    {
      ldk_log_warning("Sprite region %llu is unavailable and atlas has no "
          "usable regions; skipping draw.\n", (unsigned long long)sprite_id);
    }
  }

  if (instance)
  {
    instance->cached_atlas = asset;
    instance->cached_revision = data->revision;
    instance->cached_sprite_id = sprite_id;
    instance->cached_default_sprite_id = default_id;
    instance->cached_image_width = image_width;
    instance->cached_image_height = image_height;
    instance->cached_uv_rect = rect;
    instance->cached_drawable = drawable;
    instance->cache_valid = true;
  }
  *out_rect = rect;
  return drawable;
}

/* UVs are per submission; neither the shared material nor the mesh changes.
 * A missing region with no valid fallback must not submit a full-atlas quad. */
static void s_mesh_entity_submit_finalize(LDKRoot *engine, LDKEntity entity,
    const LDKMaterialDesc *material, bool allow_override, u32 previous_count)
{
  if (engine->renderer.submitted_mesh_count > previous_count)
  {
    Vec4 rect;
    if (s_mesh_sprite_uv_rect(engine, entity, material, allow_override, &rect))
    {
      LDKRendererMeshSubmit *submit = &engine->renderer.submitted_meshes[
          engine->renderer.submitted_mesh_count - 1u];
      submit->uv_rect = rect;
      submit->layer_mask = ldk_entity_layer_mask_get(&engine->ecs.entity, entity);
    }
    else
    {
      --engine->renderer.submitted_mesh_count;
    }
  }
}

static bool s_mesh_source_material_runtime(
    LDKRoot *engine, LDKMeshSource *mesh_source, u32 material_slot,
    LDKResourceMaterial *out_material)
{
  LDKResourceMaterial renderer_material;
  bool *material_dirty;

  if (!engine || !mesh_source || !out_material ||
      material_slot >= mesh_source->material_count)
  {
    return false;
  }

  if (material_slot == 0)
  {
    renderer_material = mesh_source->renderer_material;
    material_dirty = &mesh_source->material_dirty;
  }
  else
  {
    LDKMeshSourceMaterialBinding *binding =
        ldk_mesh_source_additional_material_binding(
            mesh_source, material_slot);
    if (!binding)
    {
      return false;
    }

    renderer_material = binding->renderer_material;
    material_dirty = &binding->material_dirty;
  }

  if (!ldk_renderer_material_is_valid(
          &engine->renderer, renderer_material) ||
      !ldk_renderer_material_atlases_current(
          &engine->renderer, &engine->asset_manager, renderer_material))
  {
    *material_dirty = true;
  }

  if (*material_dirty &&
      !s_mesh_source_material_resolve(engine, mesh_source, material_slot))
  {
    return false;
  }

  if (material_slot == 0)
  {
    *out_material = mesh_source->renderer_material;
  }
  else
  {
    LDKMeshSourceMaterialBinding *binding =
        ldk_mesh_source_additional_material_binding(
            mesh_source, material_slot);
    if (!binding)
    {
      return false;
    }
    *out_material = binding->renderer_material;
  }

  return ldk_renderer_material_is_valid(
      &engine->renderer, *out_material);
}

// Stub game callbacks
static bool s_stub_game_initialize(LDKGame *game)
{
  (void)game;
  return true;
}

static bool s_stub_game_start(LDKGame *game)
{
  (void)game;
  return true;
}

static void s_stub_game_update(LDKGame *game, float delta_time)
{
  (void)game;
  (void)delta_time;
}

#ifdef LDK_MONOLITHIC
#if defined(_MSC_VER)
void ldk_game_ui_optional_stub(LDKGame *game, LDKUIContext *ui)
{
  (void)game;
  (void)ui;
}

#if defined(_M_IX86)
#pragma comment(linker, "/alternatename:_game_ui=_ldk_game_ui_optional_stub")
#else
#pragma comment(linker, "/alternatename:game_ui=ldk_game_ui_optional_stub")
#endif
#elif defined(__GNUC__) || defined(__clang__)
extern void game_ui(LDKGame *game, LDKUIContext *ui) __attribute__((weak));
#endif
#endif

static void s_stub_game_terminate(LDKGame *game)
{
  (void)game;
}

static void s_stub_game_stop(LDKGame *game)
{
  (void)game;
}

/* Stable owner token, private to the engine's gameplay input layer. */
static char s_game_mouse_capture_owner;

bool ldk_input_mouse_capture_is_active(void)
{
  return g_engine_initialized && g_engine.game_mouse_capture_engaged &&
      ldk_os_mouse_capture_is_active_owned(&s_game_mouse_capture_owner);
}

static void s_game_mouse_capture_release(LDKRoot *e)
{
  if (e->game_mouse_capture_engaged)
  {
    ldk_os_mouse_capture_end_owned(&s_game_mouse_capture_owner);
    /* Release may warp the cursor after this frame's event pump. */
    e->game_mouse_capture_discard_frames = 2u;
  }
  e->game_mouse_capture_engaged = false;
  e->game_mouse_capture_delta = (LDKPoint){0, 0};
}

static bool s_game_mouse_capture_center(LDKRoot *e, LDKPoint *out)
{
  if (!e->window)
  {
    return false;
  }
  LDKSize size = ldk_os_window_client_area_size_get(e->window);
  if (size.w <= 0 || size.h <= 0)
  {
    return false;
  }
#ifdef LDK_EDITOR
  const LDKInputGameView *view = &g_input_game_view;
  if (!e->game_ui_input_focused || !view->valid ||
      !view->game_width || !view->game_height ||
      !isfinite(view->x) || !isfinite(view->y) ||
      !isfinite(view->width) || !isfinite(view->height) ||
      view->width <= 0.0f || view->height <= 0.0f)
  {
    return false;
  }
  /* The visible part of the view must intersect the physical client area. */
  float left = fmaxf(0.0f, view->x);
  float top = fmaxf(0.0f, view->y);
  float right = fminf((float)size.w, view->x + view->width);
  float bottom = fminf((float)size.h, view->y + view->height);
  if (right - left < 1.0f || bottom - top < 1.0f)
  {
    return false;
  }
  *out = (LDKPoint){(i32)(left + (right - left) * 0.5f),
      (i32)(top + (bottom - top) * 0.5f)};
#else
  *out = (LDKPoint){size.w / 2, size.h / 2};
#endif
  return true;
}

bool ldk_input_mouse_capture_set(bool captured)
{
  LDKRoot *e = &g_engine;
  if (!captured)
  {
    s_game_mouse_capture_release(e);
    return true;
  }
  LDKPoint center;
  if (!g_engine_initialized || !e->game_started || e->game_paused ||
      e->game_stop_requested || e->game_mouse_capture_stopping || !e->running ||
      !s_game_mouse_capture_center(e, &center))
  {
    return false;
  }
  if (ldk_input_mouse_capture_is_active())
  {
    return true;
  }
  s_game_mouse_capture_release(e);
  if (!ldk_os_mouse_capture_begin_owned(e->window, center,
          &s_game_mouse_capture_owner))
  {
    return false;
  }
  e->game_mouse_capture_engaged = true;
  e->input_window_focused = true;
  e->game_mouse_capture_center = center;
  e->game_mouse_capture_discard_frames = 2u;
  e->game_mouse_capture_delta = (LDKPoint){0, 0};
  return true;
}

/* Replace event deltas with the one relative sample for this frame. Warps
 * on acquire/release must never become gameplay look input. */
static void s_game_mouse_capture_update(LDKRoot *e, Vec2 *mouse_delta)
{
  e->game_mouse_capture_delta = (LDKPoint){0, 0};
  e->game_mouse_capture_suppressed_delta = false;
  if (e->game_mouse_capture_engaged)
  {
    LDKPoint center;
    if (!e->game_started || e->game_paused || e->game_stop_requested ||
        !e->input_window_focused || !s_game_mouse_capture_center(e, &center) ||
        center.x != e->game_mouse_capture_center.x ||
        center.y != e->game_mouse_capture_center.y ||
        !ldk_os_mouse_capture_delta_owned(&e->game_mouse_capture_delta,
            &s_game_mouse_capture_owner))
    {
      s_game_mouse_capture_release(e);
    }
    else
    {
      *mouse_delta = (Vec2){(float)e->game_mouse_capture_delta.x,
          (float)e->game_mouse_capture_delta.y};
      e->game_mouse_capture_discard_frames = 0u;
      return;
    }
  }
  if (e->game_mouse_capture_discard_frames)
  {
    *mouse_delta = (Vec2){0};
    e->game_mouse_capture_suppressed_delta = true;
    --e->game_mouse_capture_discard_frames;
  }
}

/* Match the renderer's aspect-fit rectangle, including rounding of the
 * expanded internal extent. Coordinates are physical client pixels. */
static LDKInputGameView s_presentation_input_view(LDKRoot *e, LDKUIRect area)
{
  LDKInputGameView view = {0};
  if (area.w <= 0.0f || area.h <= 0.0f ||
      !e->renderer.game_width || !e->renderer.game_height)
    return view;

  float aspect = (float)e->renderer.game_width / (float)e->renderer.game_height;
  view.x = area.x;
  view.y = area.y;
  view.width = area.w;
  view.height = area.h;
  if (area.w / area.h > aspect)
  {
    view.width = area.h * aspect;
    view.x += (area.w - view.width) * 0.5f;
  }
  else
  {
    view.height = area.w / aspect;
    view.y += (area.h - view.height) * 0.5f;
  }
  view.game_width = e->renderer.game_width;
  view.game_height = e->renderer.game_height;
  view.valid = true;
  return view;
}

static LDKUIRect s_window_presentation_area(LDKRoot *e)
{
  LDKSize size = ldk_os_window_client_area_size_get(e->window);
  return (LDKUIRect){0.0f, 0.0f, (float)size.w, (float)size.h};
}

Vec2 ldki_input_game_view_size(void)
{
  if (!g_engine_initialized) return (Vec2){0};
#ifdef LDK_EDITOR
  const LDKInputGameView *view = &g_input_game_view;
  if (!view->valid || view->width <= 0 || view->height <= 0) return (Vec2){0};
  return (Vec2){(float)view->game_width, (float)view->game_height};
#else
  if (!g_engine.window) return (Vec2){0};
  if (g_engine.config.presentation_mode == LDK_PRESENTATION_MODE_EXPAND)
    return (Vec2){(float)g_engine.renderer.game_width,
        (float)g_engine.renderer.game_height};
  LDKSize size = ldk_os_window_client_area_size_get(g_engine.window);
  return (Vec2){(float)size.w, (float)size.h};
#endif
}

void ldk_input_mouse_state_get(LDKMouseState *out_state)
{
  X_ASSERT(out_state != NULL);
  ldk_os_mouse_state_get(out_state);
  LDKRoot *e = &g_engine;
  if (ldk_input_mouse_capture_is_active())
  {
    /* Absolute pointer events may still refer to the pre-warp position. */
    out_state->cursor = e->game_mouse_capture_center;
    out_state->cursor_relative = e->game_mouse_capture_delta;
  }
  else if (e->game_mouse_capture_engaged || e->game_mouse_capture_discard_frames ||
      e->game_mouse_capture_suppressed_delta)
  {
    out_state->cursor_relative = (LDKPoint){0, 0};
  }

#ifdef LDK_EDITOR
  const LDKInputGameView *view = &g_input_game_view;
#else
  /* Keep the legacy standalone input contract for Pillarbox. Expand uses
   * framebuffer coordinates, matching game UI and screen-ray helpers. */
  if (e->config.presentation_mode != LDK_PRESENTATION_MODE_EXPAND)
    return;
  LDKInputGameView window_view =
      s_presentation_input_view(e, s_window_presentation_area(e));
  const LDKInputGameView *view = &window_view;
#endif
  if (!view->valid || view->width <= 0.0f || view->height <= 0.0f ||
      view->game_width == 0 || view->game_height == 0)
  {
    out_state->wheel_delta = 0;
    out_state->cursor = (LDKPoint){-1, -1};
    out_state->cursor_relative = (LDKPoint){0, 0};
    memset(out_state->button, 0, sizeof(out_state->button));
    return;
  }

  float local_x = (float)out_state->cursor.x - view->x;
  float local_y = (float)out_state->cursor.y - view->y;
  bool inside = local_x >= 0.0f && local_y >= 0.0f && local_x < view->width &&
                local_y < view->height;

  if (!inside)
  {
    out_state->wheel_delta = 0;
    out_state->cursor = (LDKPoint){-1, -1};
    out_state->cursor_relative = (LDKPoint){0, 0};
    memset(out_state->button, 0, sizeof(out_state->button));
    return;
  }

  out_state->cursor.x = (i32)(local_x * (float)view->game_width / view->width);
  out_state->cursor.y =
      (i32)(local_y * (float)view->game_height / view->height);
}

bool ldk_input_mouse_button_is_pressed(
    LDKMouseState *state, LDKMouseButton button)
{
  return ldk_os_mouse_button_is_pressed(state, button);
}

bool ldk_input_mouse_button_down(LDKMouseState *state, LDKMouseButton button)
{
  return ldk_os_mouse_button_down(state, button);
}

bool ldk_input_mouse_button_up(LDKMouseState *state, LDKMouseButton button)
{
  return ldk_os_mouse_button_up(state, button);
}

i32 ldk_input_mouse_wheel_delta(LDKMouseState *state)
{
  return ldk_os_mouse_wheel_delta(state);
}

LDKPoint ldk_input_mouse_cursor(LDKMouseState *state)
{
  return ldk_os_mouse_cursor(state);
}

LDKPoint ldk_input_mouse_cursor_relative(LDKMouseState *state)
{
  return ldk_os_mouse_cursor_relative(state);
}

void ldk_input_keyboard_state_get(LDKKeyboardState *out_state)
{
  X_ASSERT(out_state != NULL);
  ldk_os_keyboard_state_get(out_state);
}

bool ldk_input_keyboard_key_is_pressed(
    LDKKeyboardState *state, LDKKeycode keycode)
{
  return ldk_os_keyboard_key_is_pressed(state, keycode);
}

bool ldk_input_keyboard_key_down(LDKKeyboardState *state, LDKKeycode keycode)
{
  return ldk_os_keyboard_key_down(state, keycode);
}

bool ldk_input_keyboard_key_up(LDKKeyboardState *state, LDKKeycode keycode)
{
  return ldk_os_keyboard_key_up(state, keycode);
}

#ifdef LDK_EDITOR
void ldk_input_game_view_set(float x, float y, float width, float height,
    u32 game_width, u32 game_height)
{
  g_input_game_view = (LDKInputGameView){.x = x,
      .y = y,
      .width = width,
      .height = height,
      .game_width = game_width,
      .game_height = game_height,
      .valid = true};
}

bool ldk_input_game_ui_has_text_focus(void)
{
  LDKRoot *e = &g_engine;
  return e->game_started && (e->game.ui || ldki_script_current_scene_has_ui()) &&
      e->game_ui_initialized && e->game_ui_input_focused &&
      e->game_ui.input_box_id != 0 && e->game_ui.focused_id == e->game_ui.input_box_id;
}

void ldk_engine_editor_presentation_area_set(
    float x, float y, float width, float height)
{
  g_engine.editor_presentation_area = (LDKUIRect){0};
  if (isfinite(x) && isfinite(y) && isfinite(width) && isfinite(height) &&
      width >= 1.0f && height >= 1.0f &&
      width < (float)INT32_MAX && height < (float)INT32_MAX)
    g_engine.editor_presentation_area = (LDKUIRect){x, y, width, height};
}

void ldk_engine_editor_game_preview_set(bool use_game_view_resolution,
    u32 aspect_width, u32 aspect_height)
{
  g_engine.editor_use_game_view_resolution = use_game_view_resolution;
  g_engine.editor_preview_aspect_width = aspect_width;
  g_engine.editor_preview_aspect_height = aspect_height;
}

void ldk_input_game_view_clear(void)
{
  memset(&g_input_game_view, 0, sizeof(g_input_game_view));
}
#endif

static void s_log_signal_info(i32 signal)
{
  const char *signal_name = "Unknown signal";

  switch (signal)
  {
  case SIGABRT:
    signal_name = (const char *)"SIGABRT";
    break;
  case SIGFPE:
    signal_name = (const char *)"SIGFPE";
    break;
  case SIGILL:
    signal_name = (const char *)"SIGILL";
    break;
  case SIGINT:
    signal_name = (const char *)"SIGINT";
    break;
  case SIGSEGV:
    signal_name = (const char *)"SIGSEGV";
    break;
  case SIGTERM:
    signal_name = (const char *)"SIGTERM";
    break;
  }

  ldk_log_error("Signal %s\n", signal_name);
  ldk_os_stack_trace_print();
  ldk_engine_stop(signal);
}

static void s_on_signal(i32 signal)
{
  if (g_handling_signal)
  {
    return;
  }

  g_handling_signal = 1;
  g_last_signal = signal;
  g_signal_requested_stop = 1;
}

static void s_jobs_shutdown_report(
    const XThreadPoolShutdownStatus *status, void *user_data)
{
  (void)user_data;

  if (status->event == X_THREADPOOL_SHUTDOWN_JOIN_WAITING)
  {
    ldk_log_warning("Jobs shutdown: worker %d/%d (thread %u) still active; "
                    "running jobs=%d, queued jobs=%d.\n",
        status->worker_index + 1, status->worker_count, status->thread_id,
        status->active_tasks, status->queued_tasks);
  }
  else if (status->event == X_THREADPOOL_SHUTDOWN_JOIN_ERROR)
  {
    ldk_log_error("Jobs shutdown: unable to wait for worker %d "
                  "(thread %u).\n",
        status->worker_index + 1, status->thread_id);
  }
  else
  {
    ldk_log_info("Jobs shutdown: worker %d/%d (thread %u) %s; "
                 "running jobs=%d, queued jobs=%d.\n",
        status->worker_index + 1, status->worker_count, status->thread_id,
        status->event == X_THREADPOOL_SHUTDOWN_JOIN_BEGIN ? "joining" : "joined",
        status->active_tasks, status->queued_tasks);
  }
}

static void s_jobs_terminate_with_diagnostics(LDKJobs *jobs)
{
  ldk_log_info("Jobs shutdown: stopping worker pool.\n");
  ldk_jobs_terminate_with_diagnostics(jobs, s_jobs_shutdown_report, NULL);
  ldk_log_info("Jobs shutdown: worker pool terminated.\n");
}

static void s_terminate_all_modules(LDKRoot *e)
{
#define LDK_SHUTDOWN_STEP(label, expr)                                         \
  do                                                                          \
  {                                                                           \
    ldk_log_info("Shutdown: %s begin.\n", label);                            \
    expr;                                                                     \
    ldk_log_info("Shutdown: %s complete.\n", label);                         \
  } while (0)

  LDK_SHUTDOWN_STEP("ECS systems", ldk_ecs_system_registry_stop(&e->ecs));
  LDK_SHUTDOWN_STEP("Audio", ldk_audio_terminate(&e->audio));
  LDK_SHUTDOWN_STEP("Jobs", s_jobs_terminate_with_diagnostics(&e->jobs));
  /* Scene Manager owns scene state backed by the ECS. */
  LDK_SHUTDOWN_STEP(
      "Scene Manager", ldk_scene_manager_terminate(&e->scene_manager));
  LDK_SHUTDOWN_STEP("ECS", ldk_ecs_terminate());
  LDK_SHUTDOWN_STEP("Event Queue", ldk_event_queue_terminate(&e->event_queue));
  LDK_SHUTDOWN_STEP("Renderer", ldk_renderer_terminate(&e->renderer));
  LDK_SHUTDOWN_STEP(
      "Asset Manager", ldk_asset_manager_terminate(&e->asset_manager));
  LDK_SHUTDOWN_STEP(
      "Asset Source", ldk_asset_source_terminate(&e->asset_source));
  LDK_SHUTDOWN_STEP("RHI", ldk_rhi_terminate(&e->rhi));
  LDK_SHUTDOWN_STEP("OS", ldk_os_terminate());

#undef LDK_SHUTDOWN_STEP

  ldk_log_info("LDK Terminated\n");
  x_log_close(&e->logger);
}

static bool s_config_resolve_path(
    XFSPath *out_path, const XFSPath *base_path, const char *value)
{
  X_ASSERT(out_path != NULL);
  X_ASSERT(base_path != NULL);

  if (value == NULL || value[0] == 0)
  {
    x_fs_path_set(out_path, "");
    return true;
  }

  if (x_fs_path_is_absolute_cstr(value))
  {
    x_fs_path_set(out_path, value);
  }
  else
  {
    x_fs_path(out_path, x_fs_path_cstr(base_path), value);
  }

  x_fs_path_normalize(out_path);
  return true;
}

static inline void s_broadcast_frame_event(
    LDKEventType type, float ticks, float delta_time)
{
  LDKRoot *e = &g_engine;
  LDKEvent event = (LDKEvent){.type = LDK_EVENT_TYPE_FRAME,
      .frame_event.type = type,
      .frame_event.ticks = ticks,
      .frame_event.delta_time = delta_time};

  ldk_event_push(&e->event_queue, &event);
  ldk_event_queue_broadcast(&e->event_queue);
}

static bool s_ecs_reinitialize(LDKRoot *e)
{
  X_ASSERT(e != NULL);

  ldk_ecs_terminate();

  if (!ldk_ecs_initialize(&e->ecs, 64, 1))
  {
    ldk_log_error("Failed to reinitialize ECS.\n");
    return false;
  }

  // The new registry remains unprepared until a game module is initialized.
  return true;
}

void s_game_instance_init_default(LDKGame *game)
{
  if (game == NULL)
  {
    return;
  }

  ldki_script_property_catalog_clear();
  game->lib = NULL;
  game->initialized = false;
  game->start = s_stub_game_start;
  game->update = s_stub_game_update;
  game->ui = NULL;
  game->stop = s_stub_game_stop;
  game->terminate = s_stub_game_terminate;
  game->metadata_count = NULL;
  game->metadata_get = NULL;
  game->system_metadata_count = NULL;
  game->system_metadata_get = NULL;
  game->function_metadata_count = NULL;
  game->function_metadata_get = NULL;
}

#ifdef LDK_MONOLITHIC
bool ldk_game_instance_load_static(void)
{
  X_ASSERT(g_engine_initialized);
  LDKGame *game = &g_engine.game;

  if (game->initialized)
  {
    return false;
  }

  s_game_instance_init_default(game);

  game->lib = NULL;
  game->initialize = game_initialize;
  game->start = game_start;
  game->update = game_update;
#if defined(_MSC_VER)
  game->ui = game_ui == ldk_game_ui_optional_stub ? NULL : game_ui;
#elif defined(__GNUC__) || defined(__clang__)
  game->ui = game_ui ? game_ui : NULL;
#else
  game->ui = NULL;
#endif
  game->stop = game_stop;
  game->terminate = game_terminate;
  game->metadata_count = game_component_metadata_count;
  game->metadata_get = game_component_metadata_get;
  game->system_metadata_count = game_system_metadata_count;
  game->system_metadata_get = game_system_metadata_get;
  game->function_metadata_count = game_function_metadata_count;
  game->function_metadata_get = game_function_metadata_get;

  return true;
}
#endif

u32 ldk_engine_game_abi_version_get(void)
{
  return LDK_GAME_ABI_VERSION;
}

const char *ldk_engine_build_config_get(void)
{
  return LDK_BUILD_TYPE;
}

bool ldk_game_instance_load_from_shared_lib(const char *path)
{
  LDKGame *game = &g_engine.game;
  LDKLibrary *lib;
  void *func_ptr;

  X_ASSERT(g_engine_initialized);

  if (path == NULL || path[0] == 0)
  {
    return false;
  }

  if (game->initialized)
  {
    return false;
  }

  if (game->lib)
  {
    return false;
  }

  lib = ldk_os_library_load(path);
  if (lib == NULL)
  {
    ldk_log_error("Failed to load '%s'\n", path);
    return false;
  }

  LDKGameABIVersionFunc abi_version = (LDKGameABIVersionFunc)
      ldk_os_library_fuction_ptr_get(lib, LDK_GAME_ABI_VERSION_NAME);
  const u32 game_abi = abi_version ? abi_version() : 0u;
  if (!abi_version || game_abi != LDK_GAME_ABI_VERSION)
  {
    if (!abi_version)
    {
      ldk_log_error("Incompatible game DLL ABI: '%s' does not export '%s'. "
                    "Engine expects ABI %u (build: %s). "
                    "Rebuild engine, editor and game together.\n",
          path, LDK_GAME_ABI_VERSION_NAME, (unsigned int)LDK_GAME_ABI_VERSION,
          LDK_BUILD_TYPE);
    }
    else
    {
      ldk_log_error("Incompatible game DLL ABI: '%s' reports ABI %u, "
                    "but the running engine expects ABI %u (build: %s). "
                    "Rebuild engine, editor and game together.\n",
          path, (unsigned int)game_abi, (unsigned int)LDK_GAME_ABI_VERSION,
          LDK_BUILD_TYPE);
    }
    if (!ldk_os_library_unload(lib))
    {
      ldk_log_error("Failed to unload incompatible game DLL.\n");
    }
    return false;
  }

  ldk_log_info("Game DLL ABI validated: '%s' (ABI %u, engine build: %s).\n",
      path, (unsigned int)game_abi, LDK_BUILD_TYPE);
  s_game_instance_init_default(game);

  game->lib = lib;

  func_ptr = ldk_os_library_fuction_ptr_get(lib, LDK_GAME_INITIALIZE_FUNC_NAME);
  if (func_ptr)
  {
    game->initialize = (LDKGameInitializeFunc)func_ptr;
  }

  func_ptr = ldk_os_library_fuction_ptr_get(lib, LDK_GAME_START_FUNC_NAME);
  if (func_ptr)
  {
    game->start = (LDKGameStartFunc)func_ptr;
  }

  func_ptr = ldk_os_library_fuction_ptr_get(lib, LDK_GAME_UPDATE_FUNC_NAME);
  if (func_ptr)
  {
    game->update = (LDKGameUpdateFunc)func_ptr;
  }

  func_ptr = ldk_os_library_fuction_ptr_get(lib, LDK_GAME_UI_FUNC_NAME);
  if (func_ptr)
  {
    game->ui = (LDKGameUIFunc)func_ptr;
  }

  func_ptr = ldk_os_library_fuction_ptr_get(lib, LDK_GAME_STOP_FUNC_NAME);
  if (func_ptr)
  {
    game->stop = (LDKGameStopFunc)func_ptr;
  }

  func_ptr = ldk_os_library_fuction_ptr_get(lib, LDK_GAME_TERMINATE_FUNC_NAME);
  if (func_ptr)
  {
    game->terminate = (LDKGameTerminateFunc)func_ptr;
  }

  // Mandatory metadata functions
  game->metadata_count =
      (LDKGameComponentMetadataCountFunc)ldk_os_library_fuction_ptr_get(
          lib, LDK_GAME_COMPONENT_METADATA_COUNT_NAME);

  game->metadata_get =
      (LDKGameComponentMetadataGetFunc)ldk_os_library_fuction_ptr_get(
          lib, LDK_GAME_COMPONENT_METADATA_GET_NAME);

  if (!game->metadata_get)
  {
    ldk_log_error(
        "Game module does not export LDK_GAME_COMPONENT_METADATA_GET_NAME\n");
  }

  if (!game->metadata_count)
  {
    ldk_log_error(
        "Game module does not export LDK_GAME_COMPONENT_METADATA_COUNT_NAME\n");
  }

  game->system_metadata_count =
      (LDKGameSystemMetadataCountFunc)ldk_os_library_fuction_ptr_get(
          lib, LDK_GAME_SYSTEM_METADATA_COUNT_NAME);
  game->system_metadata_get =
      (LDKGameSystemMetadataGetFunc)ldk_os_library_fuction_ptr_get(
          lib, LDK_GAME_SYSTEM_METADATA_GET_NAME);
  if (!game->system_metadata_count || !game->system_metadata_get)
  {
    ldk_log_error(
        "Game module is missing system metadata. Rebuild the game.\n");
  }

  game->function_metadata_count =
      (LDKGameFunctionMetadataCountFunc)ldk_os_library_fuction_ptr_get(
          lib, LDK_GAME_FUNCTION_METADATA_COUNT_NAME);
  game->function_metadata_get =
      (LDKGameFunctionMetadataGetFunc)ldk_os_library_fuction_ptr_get(
          lib, LDK_GAME_FUNCTION_METADATA_GET_NAME);
  if (!game->function_metadata_count || !game->function_metadata_get)
    ldk_log_error("Game module is missing function metadata. Rebuild the game.\n");

  if (!game->metadata_get || !game->metadata_count ||
      !game->system_metadata_count || !game->system_metadata_get ||
      !game->function_metadata_count || !game->function_metadata_get)
  {
    if (!ldk_os_library_unload(lib))
    {
      ldk_log_error("Failed to unload invalid game module '%s'\n", path);
      return false;
    }

    s_game_instance_init_default(game);
    return false;
  }

  return true;
}

bool ldk_engine_config_from_ini(
    LDKConfig *out_config, XIni *ini, const char *config_ini_path)
{
  X_ASSERT(out_config != NULL);

  memset(out_config, 0, sizeof(*out_config));

  x_fs_path_set(&out_config->config_file_path, config_ini_path);
  x_fs_path_normalize(&out_config->config_file_path);

  x_fs_path_dirname(&out_config->config_file_path, &out_config->runtree_path);
  x_fs_path_normalize(&out_config->runtree_path);

  XFSPath config_dir;
  const char *project_run_root;

  x_fs_path_dirname(&out_config->config_file_path, &config_dir);
  x_fs_path_normalize(&config_dir);
  ldk_log_info("Game config file: %s\n", config_dir.buf);

  // scetion: general
  out_config->initial_ui_index_capacity =
      x_ini_get_i32(ini, "general", "initial_ui_index_capacity", 256);
  out_config->initial_ui_vertex_capacity =
      x_ini_get_i32(ini, "general", "initial_ui_vertex_capacity", 256);
  const char *asset_root = x_ini_get(ini, "general", "asset_root", "assets");
  const char *log_file = x_ini_get(ini, "general", "log_file", "ldk.log");
  const char *game_dll = x_ini_get(ini, "general", "game_dll", "");

  s_config_resolve_path(
      &out_config->asset_root, &out_config->runtree_path, asset_root);
  s_config_resolve_path(
      &out_config->log_file, &out_config->runtree_path, log_file);
  s_config_resolve_path(
      &out_config->game_dll, &out_config->runtree_path, game_dll);

  // section: ui
  const char *ui_font =
      x_ini_get(ini, "ui", "font", LDK_GAME_UI_DEFAULT_FONT);
  if (ui_font == NULL || ui_font[0] == 0)
  {
    ui_font = LDK_GAME_UI_DEFAULT_FONT;
  }
  if (!ldk_asset_path_set(&out_config->ui_font, ui_font))
  {
    ldk_log_error("Invalid game UI font asset path: '%s'.\n", ui_font);
    return false;
  }

  out_config->ui_font_size =
      x_ini_get_i32(ini, "ui", "font_size", LDK_GAME_UI_DEFAULT_FONT_SIZE);
  if (out_config->ui_font_size < 6 || out_config->ui_font_size > 96)
  {
    ldk_log_error("Invalid game UI font size: %d.\n",
        out_config->ui_font_size);
    return false;
  }

  // scetion: graphics
  out_config->resolution_width =
      x_ini_get_i32(ini, "graphics", "resolution_width", 400);
  out_config->resolution_height =
      x_ini_get_i32(ini, "graphics", "resolution_height", 400);
  out_config->vsync = x_ini_get_bool(ini, "graphics", "vsync", true);
  out_config->presentation_filter =
      strcmp(x_ini_get(ini, "graphics", "presentation_filter", "linear"),
          "nearest") == 0 ? LDK_PRESENTATION_FILTER_NEAREST
                          : LDK_PRESENTATION_FILTER_LINEAR;
  out_config->presentation_mode =
      strcmp(x_ini_get(ini, "graphics", "presentation_mode", "pillarbox"),
          "expand") == 0 ? LDK_PRESENTATION_MODE_EXPAND
                         : LDK_PRESENTATION_MODE_PILLARBOX;
  out_config->shadow_map_resolution =
      (u32)x_ini_get_i32(ini, "graphics", "shadow_map_resolution", 2048);
  out_config->shadow_distance =
      x_ini_get_f32(ini, "graphics", "shadow_distance", 60.0f);
  if (out_config->shadow_map_resolution < 256 ||
      out_config->shadow_map_resolution > 8192 ||
      (out_config->shadow_map_resolution &
          (out_config->shadow_map_resolution - 1)) != 0 ||
      !isfinite(out_config->shadow_distance) ||
      out_config->shadow_distance <= 0)
  {
    ldk_log_error("Invalid graphics shadow settings.\n");
    return false;
  }

  // scetion: display
  x_smallstr_from_cstr(&out_config->title,
      x_ini_get(ini, "display", "title", "LDK Game"));
  out_config->display_width = x_ini_get_i32(ini, "display", "width", 800);
  out_config->display_height = x_ini_get_i32(ini, "display", "height", 600);
  out_config->fullscreen = x_ini_get_bool(ini, "display", "fullscreen", false);
  const char *icon_path =
      x_ini_get(ini, "display", "icon_path", "assets/ldk.ico");
  s_config_resolve_path(
      &out_config->icon_path, &out_config->runtree_path, icon_path);

  return true;
}

static void s_game_ui_terminate(LDKRoot *e)
{
  if (e == NULL) return;
  e->game_ui_attempted = false;
  e->game_ui_canvas = (LDKScriptUICanvas){0};
  e->game_ui_input_focused = false;
  e->game_ui_text_input.codepoint_count = 0;
  ldki_script_ui_capture_set(false, false);
  ldki_script_ui_clear_images();
  if (!e->game_ui_initialized) return;
  ldk_renderer_submit_game_ui(&e->renderer, NULL);
  ldk_ui_terminate(&e->game_ui);
  e->game_ui_font_instance = NULL;
  e->game_ui_initialized = false;
}

static bool s_game_ui_initialize(LDKRoot *e)
{
  const char *font_path;
  i32 font_size;
  LDKAssetFont font;
  LDKAssetFontData *font_data;
  LDKFontAtlasDesc font_atlas_desc = {0};
  LDKUIConfig ui_config = {0};

  if (e == NULL || e->game_ui_initialized)
  {
    return true;
  }

  e->game_ui_attempted = true;
  if (e->config.ui_font.buf[0] != 0)
  {
    font_path = e->config.ui_font.buf;
  }
  else
  {
    font_path = LDK_GAME_UI_DEFAULT_FONT;
  }

  if (e->config.ui_font_size >= 6 && e->config.ui_font_size <= 96)
  {
    font_size = e->config.ui_font_size;
  }
  else
  {
    font_size = LDK_GAME_UI_DEFAULT_FONT_SIZE;
  }

  font = ldk_asset_manager_font_load_shared(&e->asset_manager, font_path);
  if (!ldk_asset_manager_font_is_alive(&e->asset_manager, font))
  {
    ldk_log_error("Failed to load game UI font '%s'.\n", font_path);
    return false;
  }

  font_data = ldk_asset_manager_font_get(&e->asset_manager, font);
  if (font_data == NULL || font_data->face == NULL)
  {
    ldk_log_error("Failed to resolve game UI font '%s'.\n", font_path);
    return false;
  }

  font_atlas_desc.padding = 1;
  font_atlas_desc.page_width = 256;
  font_atlas_desc.page_height = 256;
  e->game_ui_font_instance = ldk_ttf_get_instance(
      font_data->face, (float)font_size, &font_atlas_desc);
  if (e->game_ui_font_instance == NULL)
  {
    ldk_log_error("Failed to create game UI font instance for '%s'.\n",
        font_path);
    return false;
  }

  ui_config.frame_arena_size = 1024 * 4;
  ui_config.initial_vertex_capacity =
      e->config.initial_ui_vertex_capacity > 0
          ? (u32)e->config.initial_ui_vertex_capacity
          : 1024u;
  ui_config.initial_index_capacity =
      e->config.initial_ui_index_capacity > 0
          ? (u32)e->config.initial_ui_index_capacity
          : 256u;
  ui_config.initial_command_capacity = 32;
  ui_config.initial_window_capacity = 16;
  ui_config.initial_id_stack_capacity = 16;
  ui_config.font = e->game_ui_font_instance;
  ui_config.font_texture_user = &e->renderer;
  ui_config.get_font_page_texture =
      ldk_renderer_get_font_page_texture_callback;

  if (!ldk_ui_initialize(&e->game_ui, &ui_config))
  {
    ldk_ui_terminate(&e->game_ui);
    e->game_ui_font_instance = NULL;
    ldk_log_error("Failed to initialize game UI.\n");
    return false;
  }

  ldk_ui_clipboard_window_set(&e->game_ui, e->window);
  e->game_ui_initialized = true;
  return true;
}

static void s_game_ui_frame(LDKRoot *e, float delta_time)
{
  LDKMouseState mouse_state;
  LDKKeyboardState keyboard_state;
  LDKUIRect viewport;

  if (e == NULL || !e->game_started || e->game_stop_requested ||
      (!e->game.ui && !ldki_script_current_scene_has_ui()) ||
      e->renderer.game_width == 0 || e->renderer.game_height == 0)
  {
    ldki_script_ui_capture_set(false, false);
    if (e && e->game_ui_initialized)
    {
      e->game_ui_canvas = (LDKScriptUICanvas){0};
      e->game_ui.focused_id = e->game_ui.input_box_id = e->game_ui.active_id = 0;
      ldk_renderer_submit_game_ui(&e->renderer, NULL);
    }
    return;
  }

  /* Script-only scenes initialize lazily, so games without UI do not need a font. */
  if (!e->game_ui_initialized && (e->game_ui_attempted || !s_game_ui_initialize(e))) return;
  ldk_input_mouse_state_get(&mouse_state);
  ldk_input_keyboard_state_get(&keyboard_state);
#ifdef LDK_EDITOR
  if (!e->game_ui_input_focused)
  {
    memset(&keyboard_state, 0, sizeof(keyboard_state));
    e->game_ui_text_input.codepoint_count = 0;
  }
#endif

  viewport = ldk_rectf(0.0f, 0.0f, (float)e->renderer.game_width,
      (float)e->renderer.game_height);
  ldki_script_ui_canvas_begin(&e->game_ui_canvas, &e->game_ui, delta_time, &mouse_state, &keyboard_state,
      &e->game_ui_text_input, viewport);
  e->game_updating = true;
  if (e->game.ui) e->game.ui(&e->game, &e->game_ui);
  if (!e->game_stop_requested) ldki_script_current_scene_ui(&e->game_ui, delta_time);
  e->game_updating = false;
  ldk_ui_end_frame(&e->game_ui);
  /* A focused button must not block continuous gameplay keys. Text input
   * (including typed numeric controls) owns the keyboard while editing. */
  bool mouse_captured = e->game_ui.next_hot_id != 0 || e->game_ui.active_id != 0 ||
      e->game_ui.hovered_window_id != 0;
  if (!mouse_captured && ldk_os_mouse_button_down(&mouse_state, LDK_MOUSE_BUTTON_LEFT))
    e->game_ui.focused_id = e->game_ui.input_box_id = 0;
  bool keyboard_captured = e->game_ui_input_focused && e->game_ui.input_box_id != 0 &&
      e->game_ui.focused_id == e->game_ui.input_box_id;
  ldki_script_ui_capture_set(mouse_captured, keyboard_captured);
  ldk_renderer_submit_game_ui(
      &e->renderer, ldk_ui_get_render_data(&e->game_ui));
}

bool ldk_game_instance_initialize(void)
{
  LDKRoot *e = &g_engine;

  X_ASSERT(g_engine_initialized);

  if (e->game.initialized)
  {
    return true;
  }

  if (!ldk_ecs_system_registry_stop(&e->ecs))
  {
    return false;
  }

  if (!e->game.initialize(&e->game))
  {
    return false;
  }

  if (!ldk_ecs_system_registry_start(&e->ecs))
  {
    e->game.terminate(&e->game);
    e->game.initialized = false;
    return false;
  }

  e->game.initialized = true;
  e->game_started = false;
  e->game_paused = false;
  e->game_step_requested = false;
  e->game_stop_requested = false;
  return true;
}

void ldk_game_instance_terminate(void)
{
  LDKRoot *e = &g_engine;

  X_ASSERT(g_engine_initialized);

  if (!e->game.initialized)
  {
    return;
  }

  if (!ldk_game_instance_stop() ||
      !ldk_ecs_system_registry_stop(&e->ecs))
  {
    ldk_log_error(
        "Failed to stop ECS system registry before game termination.\n");
    return;
  }

  e->game.terminate(&e->game);
  s_game_ui_terminate(e);
  e->game.initialized = false;
}

bool ldk_game_instance_unload(void)
{
  LDKRoot *e = &g_engine;
  LDKLibrary *lib;
  bool result = true;

  X_ASSERT(g_engine_initialized);

  /* Game-owned data and callbacks must be released before their ECS is gone. */
  if (e->game.initialized)
  {
    ldk_game_instance_terminate();
    if (e->game.initialized)
    {
      return false;
    }
  }
  else if (!ldk_ecs_system_registry_stop(&e->ecs))
  {
    return false;
  }

  if (!ldk_scene_manager_override(&e->scene_manager, NULL))
  {
    ldk_log_error("Failed to clear Scene Manager before unloading game.\n");
    return false;
  }

  lib = e->game.lib;

  if (!s_ecs_reinitialize(e))
  {
    return false;
  }

  /* Custom component writers may point into the game DLL. */
  ldki_script_property_catalog_clear();
  ldk_property_writers_clear();
  if (lib)
  {
    result = ldk_os_library_unload(lib);
  }

  if (result)
  {
    s_game_instance_init_default(&e->game);
  }

  e->game_started = false;
  e->game_paused = false;
  e->game_step_requested = false;
  e->game_stop_requested = false;
  return result;
}

const LDKGame *ldki_engine_game_metadata_get(void)
{
  return &g_engine.game;
}

LDKGame *ldk_game_get(void)
{
  LDKRoot *e = &g_engine;
  if (!e->game.initialized)
    return NULL;

  return &e->game;
}

bool ldk_engine_is_initialized(void)
{
  return g_engine_initialized;
}

bool ldk_game_instance_start(void)
{
  LDKRoot *e = &g_engine;
  bool ok;
  bool game_start_called = false;
  LDK_ASSERT(g_engine_initialized);

  if (!e->game.initialized || !e->ecs.system.is_started ||
      ldk_game_instance_is_updating())
  {
    return false;
  }

  if (e->game_started)
  {
    return true;
  }

  ldk_event_queue_broadcast_typed(&e->event_queue, false);
  e->game_started = true;
  e->game_paused = true;
  e->game_step_requested = false;
  e->game_stop_requested = false;
  e->game_updating = true;

  ok = ldk_scene_systems_start(
      &e->ecs.system, &e->scene_manager.current_systems);
  if (ok && !e->game_stop_requested)
  {
    game_start_called = true;
    ok = e->game.start(&e->game);
  }

  if (ok && !e->game_stop_requested && e->game.ui)
  {
    ok = s_game_ui_initialize(e);
  }

  if (!ok || e->game_stop_requested)
  {
    /* A failed initializer did not call game_start. */
    if (game_start_called)
    {
      e->game.stop(&e->game);
    }
    s_game_ui_terminate(e);

    e->game_updating = false;
    e->game_started = false;
    ldki_input_actions_clear();
    ldk_keyframe_animation_source_reset_all();
    e->game_paused = false;
    ldk_scene_systems_stop_missing(&e->ecs.system, NULL);
    ldk_system_registry_pause(&e->ecs.system);
    ldk_scene_manager_pending_clear(&e->scene_manager);
    ldk_event_queue_broadcast_typed(&e->event_queue, false);
    ldk_script_play_scene_path_set(NULL);
    e->game_stop_requested = false;
    return false;
  }

  e->game_updating = false;
  e->game_paused = false;
  if (!ldk_system_registry_resume(&e->ecs.system))
  {
    ldk_game_instance_stop();
    return false;
  }

  if (!ldk_script_current_scene_start())
  {
    ldk_game_instance_stop();
    return false;
  }

  if (e->game_stop_requested)
  {
    ldk_game_instance_stop();
    return false;
  }

  /* Scene requests made by game_start and Scene.Start are applied after their callbacks. */
  if (!ldk_scene_manager_process_pending(&e->scene_manager) &&
      !e->game_started)
  {
    return false;
  }

  if (e->game_stop_requested)
  {
    ldk_game_instance_stop();
    return false;
  }
  return e->game_started;
}

bool ldk_game_instance_stop(void)
{
  LDKRoot *e = &g_engine;
  bool ok = true;

  if (!g_engine_initialized)
  {
    return false;
  }

  s_game_mouse_capture_release(e);
  if (ldk_game_instance_is_updating())
  {
    e->game_stop_requested = true;
    return true;
  }

  e->game_stop_requested = false;
  e->game_mouse_capture_stopping = true;
  e->game_step_requested = false;
  ldk_scene_manager_pending_clear(&e->scene_manager);
  ldk_script_current_scene_stop();
  ldk_script_play_scene_path_set(NULL);
  ldk_event_queue_broadcast_typed(&e->event_queue, false);

  if (e->game_started)
  {
    e->game_started = false;
    e->game_updating = true;
    e->game.stop(&e->game);
    e->game_updating = false;
  }
  s_game_ui_terminate(e);
  ldki_input_actions_clear();

  if (e->ecs.system.is_started)
  {
    ok = ldk_scene_systems_stop_missing(&e->ecs.system, NULL);
    if (ok)
    {
      ok = ldk_system_registry_pause(&e->ecs.system);
    }
  }

  ldk_scene_manager_pending_clear(&e->scene_manager);
  ldk_keyframe_animation_source_reset_all();
  ldk_event_queue_broadcast_typed(&e->event_queue, false);
  e->game_paused = false;
  e->game_stop_requested = false;
  e->game_mouse_capture_stopping = false;
  return ok;
}

bool ldk_game_instance_pause(void)
{
  LDKRoot *e = &g_engine;

  if (!g_engine_initialized || !e->game_started)
  {
    return false;
  }

  if (!ldk_game_instance_is_updating() &&
      !ldk_system_registry_pause(&e->ecs.system))
  {
    return false;
  }

  e->game_paused = true;
  e->game_step_requested = false;
  s_game_mouse_capture_release(e);
  return true;
}

bool ldk_game_instance_resume(void)
{
  LDKRoot *e = &g_engine;

  if (!g_engine_initialized || !e->game_started)
  {
    return false;
  }

  if (!ldk_game_instance_is_updating() &&
      !ldk_system_registry_resume(&e->ecs.system))
  {
    return false;
  }

  e->game_paused = false;
  e->game_step_requested = false;
  return true;
}

bool ldk_game_instance_step(void)
{
  LDKRoot *e = &g_engine;

  if (!g_engine_initialized || !e->game_started || !e->game_paused ||
      ldk_game_instance_is_updating())
  {
    return false;
  }

  e->game_step_requested = true;
  return true;
}

bool ldki_engine_game_stop_requested(void)
{
  return g_engine.game_stop_requested;
}

bool ldk_game_instance_is_started(void)
{
  return g_engine_initialized && g_engine.game_started;
}

bool ldk_game_instance_is_paused(void)
{
  return g_engine_initialized && g_engine.game_started &&
         g_engine.game_paused;
}

bool ldk_game_instance_is_stepping(void)
{
  return g_engine_initialized && g_engine.game_step_requested;
}

bool ldk_game_instance_is_updating(void)
{
  return g_engine_initialized &&
         (g_engine.game_updating || ldki_script_lifecycle_is_executing() ||
          ldk_system_registry_is_busy(&g_engine.ecs.system));
}

void *ldk_module_get(LDKModuleType module_type)
{

  X_ASSERT(g_engine_initialized || module_type == LDK_MODULE_LOG);

  switch (module_type)
  {
  case LDK_MODULE_AUDIO:
    return &g_engine.audio;

  case LDK_MODULE_JOBS:
    return &g_engine.jobs;

  case LDK_MODULE_ECS:
    return &g_engine.ecs;

  case LDK_MODULE_EVENT:
    return &g_engine.event_queue;

  case LDK_MODULE_LOG:
    return &g_engine.logger;

  case LDK_MODULE_RENDERER:
    return &g_engine.renderer;

  case LDK_MODULE_ASSET_MANAGER:
    return &g_engine.asset_manager;

  case LDK_MODULE_ASSET_SOURCE:
    return &g_engine.asset_source;

  case LDK_MODULE_SCENE_MANAGER:
    return &g_engine.scene_manager;

  default:
    break;
  }

  return NULL;
}

static bool s_package_hash_parse(const char *text, u64 *out_hash)
{
  u64 value = 0;

  if (!text || !out_hash || strlen(text) != 16u)
  {
    return false;
  }

  for (u32 i = 0; i < 16u; ++i)
  {
    unsigned char c = (unsigned char)text[i];
    u64 digit;
    if (c >= '0' && c <= '9')
    {
      digit = (u64)(c - '0');
    }
    else if (c >= 'a' && c <= 'f')
    {
      digit = (u64)(c - 'a' + 10u);
    }
    else if (c >= 'A' && c <= 'F')
    {
      digit = (u64)(c - 'A' + 10u);
    }
    else
    {
      return false;
    }
    value = (value << 4u) | digit;
  }

  *out_hash = value;
  return true;
}

static bool s_asset_packages_open(
    LDKAssetSource *source, const XIni *ini)
{
  XFSPath executable_path = {0};
  XFSPath executable_directory = {0};
  int section = -1;

  for (int i = 0; i < x_ini_section_count(ini); ++i)
  {
    if (strcmp(x_ini_section_name(ini, i), "packages") == 0)
    {
      section = i;
      break;
    }
  }

  if (section < 0)
  {
    return true;
  }

  if (!x_fs_path_from_executable(&executable_path) ||
      !x_fs_path_dirname(&executable_path, &executable_directory))
  {
    ldk_log_error("Failed to resolve executable directory for asset packages.\n");
    return false;
  }

  for (int i = 0; i < x_ini_key_count(ini, section); ++i)
  {
    const char *name = x_ini_key_name(ini, section, i);
    const char *hash_text = x_ini_value_at(ini, section, i);
    XFSPath package_path = {0};
    u64 expected_hash;
    u64 actual_hash;

    if (!name || !name[0] ||
        !s_package_hash_parse(hash_text, &expected_hash) ||
        !x_fs_path(&package_path, executable_directory.buf, name) ||
        !ldk_package_file_hash(package_path.buf, &actual_hash) ||
        actual_hash != expected_hash)
    {
      ldk_log_error("Asset package '%s' is missing, invalid, or does not match its manifest hash.\n",
          name ? name : "");
      return false;
    }

    if (!ldk_asset_source_package_open(source, package_path.buf))
    {
      ldk_log_error("Failed to open asset package '%s'.\n", name);
      return false;
    }
  }

  return true;
}

bool ldk_engine_initialize(const char *config_ini_path)
{
  X_ASSERT(config_ini_path != NULL);
  LDKConfig config;
  XIni ini;
  XIniError ini_error;
  memset(&ini, 0, sizeof(ini));
  memset(&ini_error, 0, sizeof(ini_error));
  if (!x_ini_load_file(config_ini_path, &ini, &ini_error))
  {
    x_log_error(&g_engine.logger,
        "Failed to load config file '%s'. Syntax error at %d:%d: %s",
        config_ini_path, ini_error.line, ini_error.column,
        ini_error.message ? ini_error.message : "Unknown error");
    return false;
  }

  if (!ldk_engine_config_from_ini(&config, &ini, config_ini_path))
  {
    return false;
  }

  x_fs_path_set(&config.config_file_path, config_ini_path);
  x_fs_path_normalize(&config.config_file_path);

  if (!ldk_engine_initialize_with_config(&config))
  {
    return false;
  }

  if (!ldk_asset_source_registry_load(
          &g_engine.asset_source, config_ini_path, false))
  {
    ldk_engine_terminate();
    return false;
  }

  if (!s_asset_packages_open(&g_engine.asset_source, &ini))
  {
    ldk_engine_terminate();
    return false;
  }

  return true;
}

/* Set only after the actual window/context is current. The configuration
 * represents the requested policy; driver rejection is non-fatal. */
static bool s_engine_vsync_apply(LDKRoot *e, bool vsync)
{
  e->config.vsync = vsync;
  e->vsync_applied = ldk_os_graphics_vsync_set(vsync);
  if (!e->vsync_applied)
  {
    ldk_log_warning("Could not apply VSync %s.\n", vsync ? "ON" : "OFF");
    return false;
  }

  ldk_log_info("VSync %s (reported swap interval %d).\n",
      vsync ? "ON" : "OFF", ldk_os_graphics_vsync_get());
  return true;
}

bool ldk_engine_initialize_with_config(const LDKConfig *config)
{
  LDKRoot *e = &g_engine;
  bool engine_init_failed = false;

  signal(SIGABRT, s_on_signal);
  signal(SIGFPE, s_on_signal);
  signal(SIGILL, s_on_signal);
  signal(SIGINT, s_on_signal);
  signal(SIGSEGV, s_on_signal);
  signal(SIGTERM, s_on_signal);

  if (g_engine_initialized)
  {
    return true;
  }

  X_ASSERT(config != NULL);
  if (config->presentation_mode != LDK_PRESENTATION_MODE_PILLARBOX &&
      config->presentation_mode != LDK_PRESENTATION_MODE_EXPAND)
    return false;

  memset(e, 0, sizeof(*e));
  e->config = *config;
  e->post_process_reference_height = config->resolution_height > 0
      ? (u32)config->resolution_height : 1080u;

  x_log_init(&e->logger, XLOG_OUTPUT_BOTH, XLOG_LEVEL_DEBUG,
      x_fs_path_cstr(&e->config.log_file));
  x_log_info(&e->logger, "========= LDK v%d.%d.%d =========\n",
      LDK_VERSION_MAJOR, LDK_VERSION_MINOR, LDK_VERSION_PATCH);

  if (!ldk_os_initialize())
  {
    ldk_log_error("Failed to initialize module: OS layer.");
    engine_init_failed = true;
  }

  e->graphics = ldk_os_graphics_context_opengl_create(3, 3, 24, 8);

  if (!ldk_rhi_gl33_initialize(&e->rhi))
  {
    ldk_log_error("Failed to initialize module: RHI.");
    ldk_engine_terminate();
    return false;
  }

  e->window = ldk_os_window_create_with_flags(e->config.title.buf,
      e->config.display_width, e->config.display_height,
      LDK_WINDOW_FLAG_HIDDEN | LDK_WINDOW_FLAG_CENTERED);
  ldk_os_window_icon_set(e->window, e->config.icon_path.buf);
  ldk_os_graphics_context_make_current(e->window, e->graphics);
  (void)s_engine_vsync_apply(e, e->config.vsync);

  ldk_log_info("Engine init: event queue.\n");
  if (!ldk_event_queue_initialize(&e->event_queue))
  {
    ldk_log_error("Failed to initialize module: Event Queue.");
    engine_init_failed = true;
  }

  ldk_event_queue_typed_pending_limit_set(&e->event_queue, 4096u);

  ldk_log_info("Engine init: jobs.\n");
  if (!ldk_jobs_initialize(&e->jobs, LDK_JOBS_DEFAULT_WORKER_COUNT))
  {
    ldk_log_error("Failed to initialize module: Jobs.");
    engine_init_failed = true;
  }

  ldk_log_info("Engine init: asset source.\n");
  if (!ldk_asset_source_initialize(
          &e->asset_source, x_fs_path_cstr(&e->config.runtree_path)))
  {
    ldk_log_error("Failed to initialize module: Asset Source.");
    engine_init_failed = true;
  }

  ldk_log_info("Engine init: asset manager.\n");
  if (!ldk_asset_manager_initialize(
          &e->asset_manager, &e->asset_source, 16, 1))
  {
    ldk_log_error("Failed to initialize module: Asset Manager.");
    engine_init_failed = true;
  }

  ldk_log_info("Engine init: audio.\n");
  if (!ldk_audio_initialize(&e->audio, &e->asset_manager))
  {
    ldk_log_error("Failed to initialize module: Audio.");
    engine_init_failed = true;
  }

  ldk_log_info("Engine init: scene manager.\n");
  if (!ldk_scene_manager_initialize(&e->scene_manager))
  {
    ldk_log_error("Failed to initialize module: Scene Manager.");
    engine_init_failed = true;
  }

  ldk_log_info("Engine init: ECS.\n");
  if (!ldk_ecs_initialize(&e->ecs, 64, 1))
  {
    ldk_log_error("Failed to initialize module: ECS.");
    engine_init_failed = true;
  }

  LDKRendererConfig renderer_config;
  renderer_config.rhi = &e->rhi;
  renderer_config.initial_ui_index_capacity = config->initial_ui_index_capacity;
  renderer_config.initial_ui_vertex_capacity =
      config->initial_ui_vertex_capacity;
  renderer_config.game_width = (u32)config->resolution_width;
  renderer_config.game_height = (u32)config->resolution_height;
  renderer_config.presentation_filter = config->presentation_filter;
  renderer_config.shadow_map_resolution = config->shadow_map_resolution;
  renderer_config.shadow_distance = config->shadow_distance;
#ifdef LDK_EDITOR
  renderer_config.present_game = false;
#else
  renderer_config.present_game = true;
#endif
  ldk_log_info("Engine init: renderer.\n");
  if (!ldk_renderer_initialize(&e->renderer, &renderer_config))
  {
    ldk_log_error("Failed to initialize module: UI Renderer.");
    ldk_engine_terminate();
    return false;
  }

  g_engine_initialized = true;
  e->previous_ticks = 0;
  e->running = true;
  s_game_instance_init_default(&e->game);

  LDK_ASSERT(!e->game.initialized);
  LDK_ASSERT(!e->ecs.system.is_started);

  // The registry is initialized, but no game systems are prepared or active.
  if (engine_init_failed)
  {
    ldk_engine_terminate();
    return false;
  }

  ldk_log_info("LDK initialized\n");
  return true;
}

LDKWindow ldk_engine_main_window_get(void)
{
  LDK_ASSERT(g_engine_initialized);
  return g_engine.window;
}

bool ldk_engine_shadow_settings_set(u32 resolution, float distance)
{
  if (!g_engine_initialized || !ldk_renderer_shadow_settings_set(
                                   &g_engine.renderer, resolution, distance))
  {
    return false;
  }
  g_engine.config.shadow_map_resolution = resolution;
  g_engine.config.shadow_distance = distance;
  return true;
}

bool ldk_engine_render_resolution_set(i32 width, i32 height)
{
  if (!g_engine_initialized || width <= 0 || height <= 0)
  {
    return false;
  }

  LDKRoot *e = &g_engine;
  e->config.resolution_width = width;
  e->config.resolution_height = height;
  e->post_process_reference_height = (u32)height;
  return true;
}

#ifdef LDK_EDITOR
bool ldk_engine_editor_render_resolution_override_set(i32 width, i32 height)
{
  if (!g_engine_initialized || width <= 0 || height <= 0)
    return false;
  g_engine.config.resolution_width = width;
  g_engine.config.resolution_height = height;
  return true;
}
#endif

bool ldk_engine_vsync_set(bool vsync)
{
  if (!g_engine_initialized)
  {
    return false;
  }
  return s_engine_vsync_apply(&g_engine, vsync);
}

bool ldk_engine_presentation_filter_set(LDKPresentationFilter filter)
{
  if (!g_engine_initialized ||
      !ldk_renderer_presentation_filter_set(&g_engine.renderer, filter))
  {
    return false;
  }
  g_engine.config.presentation_filter = filter;
  return true;
}

bool ldk_engine_presentation_mode_set(LDKPresentationMode mode)
{
  if (!g_engine_initialized ||
      (mode != LDK_PRESENTATION_MODE_PILLARBOX &&
          mode != LDK_PRESENTATION_MODE_EXPAND))
    return false;
  g_engine.config.presentation_mode = mode;
  return true;
}

bool ldk_presentation_extent_calculate(LDKPresentationMode mode,
    u32 reference_width, u32 reference_height, u32 area_width, u32 area_height,
    u32 *out_width, u32 *out_height)
{
  if (!out_width || !out_height || !reference_width || !reference_height ||
      reference_width > INT32_MAX || reference_height > INT32_MAX ||
      (mode != LDK_PRESENTATION_MODE_PILLARBOX &&
          mode != LDK_PRESENTATION_MODE_EXPAND))
    return false;

  u64 width = reference_width;
  u64 height = reference_height;
  if (mode == LDK_PRESENTATION_MODE_EXPAND && area_width && area_height)
  {
    u64 horizontal = (u64)reference_height * area_width;
    u64 vertical = (u64)reference_width * area_height;
    if (horizontal > vertical)
      width = (horizontal + area_height / 2u) / area_height;
    else if (vertical > horizontal)
      height = (vertical + area_width / 2u) / area_width;
  }
  if (width > INT32_MAX || height > INT32_MAX)
    return false;
  *out_width = (u32)width;
  *out_height = (u32)height;
  return true;
}

void ldk_engine_stop(i32 exit_code)
{
  LDKRoot *e = &g_engine;
  e->exit_code = exit_code;
  e->running = false;
  s_game_mouse_capture_release(e);
}

#ifdef LDK_EDITOR
/* Fit an aspect ratio into a physical pixel extent. 64-bit products avoid
 * overflow and integer extents keep the final presentation pixel-aligned. */
static void s_editor_preview_extent_fit(u32 bound_width, u32 bound_height,
    u32 aspect_width, u32 aspect_height, u32 *width, u32 *height)
{
  *width = bound_width;
  *height = bound_height;
  if (!aspect_width || !aspect_height)
    return;
  if ((u64)bound_width * aspect_height > (u64)bound_height * aspect_width)
  {
    u32 fitted = (u32)(((u64)bound_height * aspect_width + aspect_height / 2u) / aspect_height);
    *width = fitted ? fitted : 1u;
  }
  else
  {
    u32 fitted = (u32)(((u64)bound_width * aspect_height + aspect_width / 2u) / aspect_width);
    *height = fitted ? fitted : 1u;
  }
}

static LDKUIRect s_editor_preview_pixel_area(LDKUIRect area)
{
  float x = ceilf(area.x), y = ceilf(area.y);
  float right = floorf(area.x + area.w), bottom = floorf(area.y + area.h);
  return (LDKUIRect){x, y, fmaxf(right - x, 0.0f), fmaxf(bottom - y, 0.0f)};
}

static bool s_editor_preview_active(const LDKRoot *e)
{
  return !e->renderer.present_game && (e->editor_use_game_view_resolution ||
      e->editor_preview_aspect_width || e->editor_preview_aspect_height);
}
#endif

static bool s_engine_render_resolution_apply(LDKRoot *e)
{
  LDKUIRect area = s_window_presentation_area(e);
#ifdef LDK_EDITOR
  if (!e->renderer.present_game)
    area = e->editor_presentation_area;
#endif
  u32 width, height;
#ifdef LDK_EDITOR
  bool preview = s_editor_preview_active(e);
  if (preview)
  {
    LDKUIRect pixels = s_editor_preview_pixel_area(area);
    u32 panel_width = (u32)pixels.w, panel_height = (u32)pixels.h;
    u32 rw = (u32)e->config.resolution_width;
    u32 rh = (u32)e->config.resolution_height;
    u32 aw = e->editor_preview_aspect_width;
    u32 ah = e->editor_preview_aspect_height;
    if (!aw && !ah && e->config.presentation_mode == LDK_PRESENTATION_MODE_PILLARBOX)
    {
      aw = rw;
      ah = rh;
    }
    else if (!ah) /* Free Aspect or Project Aspect with Expand. */
    {
      aw = panel_width ? panel_width : rw;
      ah = panel_height ? panel_height : rh;
    }
    bool native = e->editor_use_game_view_resolution && panel_width && panel_height;
    s_editor_preview_extent_fit(native ? panel_width : rw,
        native ? panel_height : rh, aw, ah, &width, &height);
  }
  else
#endif
  if (!ldk_presentation_extent_calculate(e->config.presentation_mode,
          (u32)e->config.resolution_width, (u32)e->config.resolution_height,
          area.w > 0.0f ? (u32)area.w : 0u,
          area.h > 0.0f ? (u32)area.h : 0u, &width, &height))
    return false;

  if (!ldk_renderer_game_resolution_set(&e->renderer, width, height))
    return false;
#ifdef LDK_EDITOR
  if (preview)
  {
    if (e->editor_use_game_view_resolution)
    {
      LDKUIRect pixels = s_editor_preview_pixel_area(area);
      if (width <= pixels.w && height <= pixels.h)
      {
        area = (LDKUIRect){pixels.x + floorf((pixels.w - width) * 0.5f),
            pixels.y + floorf((pixels.h - height) * 0.5f), (float)width, (float)height};
      }
    }
    g_input_game_view = s_presentation_input_view(e, area);
  }
  else if (e->config.presentation_mode == LDK_PRESENTATION_MODE_EXPAND ||
      (!e->renderer.present_game && g_input_game_view.valid &&
       (g_input_game_view.game_width != width || g_input_game_view.game_height != height)))
    g_input_game_view = s_presentation_input_view(e, area);
#endif
  return true;
}

static bool s_typed_dispatch_continue(void *user)
{
  struct LDKRoot *engine = user;
  return !engine->game_stop_requested && ldki_script_current_scene_tick_can_dispatch();
}

void ldk_engine_frame(void)
{
  LDKRoot *e = &g_engine;
  u64 current_ticks;
  float delta_time;
  LDKEvent event;

  X_ASSERT(g_engine_initialized);

  if (!e->running)
  {
    return;
  }

  ldk_audio_update(&e->audio);

  if (g_signal_requested_stop)
  {
    g_signal_requested_stop = 0;
    s_log_signal_info((i32)g_last_signal);
  }

  e->game_ui_text_input.codepoint_count = 0;
  ldk_os_events_pump();
  if (!s_engine_render_resolution_apply(e))
  {
    ldk_log_error("Failed to apply render resolution %dx%d.\n",
        e->config.resolution_width, e->config.resolution_height);
  }
#ifdef LDK_EDITOR
  LDKMouseState game_mouse, raw_mouse;
  ldk_os_mouse_state_get(&raw_mouse);
  ldk_input_mouse_state_get(&game_mouse);
  if (!g_input_game_view.valid) e->game_ui_input_focused = false;
  if (ldk_os_mouse_button_down(&raw_mouse, LDK_MOUSE_BUTTON_LEFT))
    e->game_ui_input_focused = g_input_game_view.valid && game_mouse.cursor.x >= 0 && game_mouse.cursor.y >= 0;
#else
  e->game_ui_input_focused = true;
#endif
  Vec2 action_mouse_delta = {0};
  float action_mouse_wheel = 0.0f;
  while (ldk_os_event_next(&event))
  {
    if (event.window == e->window)
    {
      if (event.type == LDK_EVENT_TYPE_WINDOW)
      {
        if (event.window_event.type == LDK_WINDOW_EVENT_ACTIVATE)
          e->input_window_focused = true;
        else if (event.window_event.type == LDK_WINDOW_EVENT_DEACTIVATE)
        {
          e->input_window_focused = false;
          s_game_mouse_capture_release(e);
          action_mouse_delta = (Vec2){0};
          action_mouse_wheel = 0.0f;
        }
        else if (event.window_event.type == LDK_WINDOW_EVENT_MINIMIZED ||
            event.window_event.type == LDK_WINDOW_EVENT_RESIZED ||
            event.window_event.type == LDK_WINDOW_EVENT_MAXIMIZED)
        {
          s_game_mouse_capture_release(e);
        }
      }
#ifdef LDK_EDITOR
      else if (e->game_mouse_capture_engaged &&
          event.type == LDK_EVENT_TYPE_KEYBOARD &&
          event.keyboard_event.type == LDK_KEYBOARD_EVENT_KEY_DOWN &&
          event.keyboard_event.keyCode == LDK_KEYCODE_ESCAPE)
      {
        /* Editor escape hatch. A new click in the Game View is required
         * before the game may acquire capture again. */
        s_game_mouse_capture_release(e);
        e->game_ui_input_focused = false;
      }
#endif
      else if (e->input_window_focused && (event.type == LDK_EVENT_TYPE_MOUSE_MOVE ||
          event.type == LDK_EVENT_TYPE_MOUSE_BUTTON || event.type == LDK_EVENT_TYPE_MOUSE_WHEEL))
      {
        action_mouse_delta.x += (float)event.mouse_event.xRel;
        action_mouse_delta.y += (float)event.mouse_event.yRel;
        if (event.type == LDK_EVENT_TYPE_MOUSE_WHEEL)
          action_mouse_wheel += (float)event.mouse_event.wheel_delta;
      }
    }
    if (event.type == LDK_EVENT_TYPE_WINDOW && event.window_event.type == LDK_WINDOW_EVENT_DEACTIVATE)
    {
      e->game_ui_input_focused = false;
      e->game_ui_text_input.codepoint_count = 0;
    }
    if (e->game_started && e->game_ui_input_focused &&
        event.type == LDK_EVENT_TYPE_TEXT && event.text_event.type == LDK_TEXT_EVENT_CHARACTER_INPUT &&
        e->game_ui_text_input.codepoint_count < LDK_UI_INPUT_CODEPOINTS_CAPACITY)
      e->game_ui_text_input.codepoints[e->game_ui_text_input.codepoint_count++] = event.text_event.character;
    ldk_event_push(&e->event_queue, &event);
  }

  ldk_event_queue_broadcast(&e->event_queue);
  current_ticks = ldk_os_time_ticks_get();

  if (e->previous_ticks == 0)
  {
    e->previous_ticks = current_ticks;
  }

  delta_time = (float)ldk_os_time_ticks_interval_get_milliseconds(
                   e->previous_ticks, current_ticks) /
               1000.0f;
  e->previous_ticks = current_ticks;
  LDKSize window_size = ldk_os_window_client_area_size_get(e->window);

  s_game_mouse_capture_update(e, &action_mouse_delta);
  ldki_input_actions_update(delta_time, e->game_started && e->input_window_focused &&
      e->game_ui_input_focused && !e->game_stop_requested,
      !e->game_paused || e->game_step_requested, action_mouse_delta, action_mouse_wheel);

  e->game_updating = true;
  s_broadcast_frame_event(
      LDK_FRAME_EVENT_UPDATE_BEFORE, current_ticks, delta_time);
  { // Update simulation
    bool step = e->game_step_requested;
    bool tick = e->game_started && !e->game_stop_requested &&
                (!e->game_paused || step);

    if (tick)
    {
      if (!ldk_system_registry_resume(&e->ecs.system))
      {
        e->game_stop_requested = true;
        tick = false;
      }
    }
    else if (e->game_started && e->ecs.system.is_started)
    {
      ldk_system_registry_pause(&e->ecs.system);
    }

    /* Deliver gameplay notifications outside ECS iteration and UI drawing.
     * During PAUSE/STOP, discard the batch instead of replaying old clicks. */
    if (tick && !e->game_stop_requested)
    {
      ldki_script_current_scene_tick_begin(delta_time);
      bool complete = ldk_event_queue_broadcast_typed_limited(&e->event_queue,
          1024u, s_typed_dispatch_continue, e);
      /* Instance-local timers use the same event dispatch budget. No timer
       * notification survives destruction of its owning script. */
      while (!e->game_stop_requested && ldki_script_current_scene_timer_dispatch())
      {
        /* Each dispatch may cancel timers or request game stop. */
      }
      ldki_script_current_scene_tick_end();
      if (!complete && !e->typed_backlog_reported && !e->game_stop_requested)
        ldk_log_warning("[Event] Tick budget exhausted; pending typed events deferred.\n");
      e->typed_backlog_reported = !complete;
    }
    else
    {
      ldk_event_queue_broadcast_typed(&e->event_queue, false);
      e->typed_backlog_reported = false;
    }
    if (tick && !e->game_stop_requested)
    {
      ldki_script_current_scene_update(delta_time);
    }

    /* No gameplay bucket runs outside a session. The scenegraph and renderer
     * remain available to the editor independently of gameplay systems. */
    if (e->game_started && !e->game_stop_requested &&
        e->ecs.system.is_started)
    {
      ldk_ecs_system_bucket_run(
          &e->ecs, LDK_SYSTEM_BUCKET_PRE_UPDATE, delta_time);
    }

    if (tick && !e->game_stop_requested)
    {
      /* Native implicit animation pass: before game update and scenegraph. */
      ldk_keyframe_animation_source_update_all(delta_time);
      e->game.update(&e->game, delta_time);
    }

    ldk_scenegraph_update(delta_time); // Update scenegraph

    if (e->game_started && !e->game_stop_requested &&
        e->ecs.system.is_started)
    {
      ldk_ecs_system_bucket_run(&e->ecs, LDK_SYSTEM_BUCKET_UPDATE, delta_time);
      if (!e->game_stop_requested)
      {
        ldk_ecs_system_bucket_run(
            &e->ecs, LDK_SYSTEM_BUCKET_POST_UPDATE, delta_time);
      }
    }

    /* Implicit trail pass follows all gameplay systems so sampled transforms
     * reflect the final position of the entity for this frame. */
    if (tick && !e->game_stop_requested)
    {
      ldk_trail_update_all(delta_time);
    }

    if (step)
    {
      e->game_step_requested = false;
      if (e->ecs.system.is_started)
      {
        ldk_system_registry_pause(&e->ecs.system);
      }
    }
  }
  e->game_updating = false;

  if (e->game_stop_requested)
  {
    ldk_game_instance_stop();
  }
  else
  {
    bool transition_ok =
        ldk_scene_manager_process_pending(&e->scene_manager);

    if (e->game_stop_requested)
    {
      ldk_game_instance_stop();
    }
    else if (!transition_ok && !e->game_started)
    {
      ldk_log_error("Scene transition stopped the game session.\n");
    }
  }

  s_broadcast_frame_event(
      LDK_FRAME_EVENT_UPDATE_AFTER, current_ticks, delta_time);

  ldk_audio_source_update_all();

  s_broadcast_frame_event(
      LDK_FRAME_EVENT_SUBMIT_BEFORE, current_ticks, delta_time);
#ifdef LDK_EDITOR
  /* Exclusive play can alter the presentation destination during UPDATE_AFTER. */
  if (e->config.presentation_mode == LDK_PRESENTATION_MODE_EXPAND)
    (void)s_engine_render_resolution_apply(e);
#endif
#ifdef LDK_EDITOR
  LDKRendererViewId editor_scene_view = LDK_RENDERER_VIEW_INVALID;
#endif
  { // Submit scene

    // Collect scene data from game
    LDKComponentRegistry *component_registry = ldk_ecs_component_registry_get();
    LDKEntityRegistry *entity_registry = ldk_ecs_entity_registry_get();
    const LDKSceneProperties *scene_properties = ldk_scene_properties_get();

    if (scene_properties)
    {
      s_environment_sync(e, scene_properties);
      ldk_renderer_ambient_light_set(&e->renderer,
          scene_properties->ambient_sky_color,
          scene_properties->ambient_ground_color,
          scene_properties->ambient_intensity);
      ldk_renderer_fog_set(&e->renderer, scene_properties->fog_enabled,
          scene_properties->fog_color, scene_properties->fog_density,
          scene_properties->fog_start);
    }

    // Active cameras
    bool has_main_camera = false;
    Mat4 camera_view;
    Mat4 camera_projection;
    XArray *all_camera =
        ldk_component_store_get(component_registry, LDK_COMPONENT_TYPE_CAMERA);
    XArray *camera_owners =
        ldk_component_owners_get(component_registry, LDK_COMPONENT_TYPE_CAMERA);

    u32 camera_count = x_array_count(all_camera);

    for (u32 i = 0; i < camera_count; i++)
    {
      LDKCamera *camera = x_array_get(all_camera, i);
      LDKEntity *entity = x_array_get(camera_owners, i);
      LDK_ASSERT(camera);
      LDK_ASSERT(entity);
      if (!camera->enabled || camera->role == LDK_CAMERA_ROLE_NONE ||
          !ldk_ecs_component_is_enabled(*entity, LDK_COMPONENT_TYPE_CAMERA))
      {
        continue;
      }

      LDKRendererViewId view_id =
          s_renderer_view_id_from_entity(*entity);
      u32 view_width;
      u32 view_height;
      if (!ldk_renderer_view_extent_get(
              &e->renderer, view_id, &view_width, &view_height))
      {
        continue;
      }

      float aspect = (float)view_width / (float)view_height;
      if (!ldk_camera_get_view_matrix(*entity, &camera_view) ||
          !ldk_camera_get_projection_matrix(
              *entity, aspect, &camera_projection))
      {
        continue;
      }

      if (!ldk_renderer_submit_view(
              &e->renderer, view_id, camera_view, camera_projection))
      {
        continue;
      }

      if (camera->role == LDK_CAMERA_ROLE_EDITOR)
      {
        LDK_PROFILE_COUNTER_ADD("Editor cameras submitted", 1);
#ifdef LDK_EDITOR
        if (ldk_entity_internal_flags_has(entity_registry, *entity, LDK_ENTITY_INTERNAL_EDITOR))
          editor_scene_view = view_id;
#endif
      }
      (void)ldk_renderer_view_layer_mask_set(&e->renderer, view_id,
          camera->role == LDK_CAMERA_ROLE_EDITOR
              ? LDK_LAYER_MASK_ALL : (u16)camera->layer_mask);

      /* One active reveal per view; pick the first valid visible component. */
      XArray *reveals = ldk_component_store_get(component_registry,
          LDK_COMPONENT_TYPE_OCCLUSION_REVEAL);
      XArray *reveal_owners = ldk_component_owners_get(component_registry,
          LDK_COMPONENT_TYPE_OCCLUSION_REVEAL);
      if (reveals && reveal_owners)
      {
        const u16 camera_mask = camera->role == LDK_CAMERA_ROLE_EDITOR
            ? LDK_LAYER_MASK_ALL : (u16)camera->layer_mask;
        for (u32 j = 0; j < x_array_count(reveals); ++j)
        {
          const LDKOcclusionRevealComponent *reveal = x_array_get(reveals, j);
          const LDKEntity *owner = x_array_get(reveal_owners, j);
          Vec3 position;
          if (!reveal || !owner || !reveal->enabled ||
              !ldk_ecs_component_is_enabled(*owner,
                  LDK_COMPONENT_TYPE_OCCLUSION_REVEAL) ||
              !(ldk_entity_layer_mask_get(entity_registry, *owner) & camera_mask) ||
              !ldk_transform_transform_point(*owner, reveal->offset, &position))
          {
            continue;
          }
          LDKRendererOcclusionReveal region = {0};
          region.enabled = true;
          region.position = position;
          region.radius = reveal->radius;
          region.feather = reveal->feather;
          if (ldk_renderer_view_occlusion_reveal_set(
                  &e->renderer, view_id, &region))
          {
            break;
          }
        }
      }

      rgba32 background_color = camera->background_mode ==
          LDK_CAMERA_BACKGROUND_NONE ? 0x00000000u : camera->background_color;
      (void)ldk_renderer_view_clear_color_set(
          &e->renderer, view_id, background_color);

      if (camera->background_mode == LDK_CAMERA_BACKGROUND_SKYBOX)
      {
        s_camera_skybox_runtime_sync(e, camera);
        if (ldk_renderer_skybox_is_valid(
                &e->renderer, camera->renderer_skybox))
        {
          (void)ldk_renderer_submit_skybox_to_view(
              &e->renderer, view_id, camera->renderer_skybox);
        }
      }
      else if (ldk_renderer_skybox_is_valid(
                   &e->renderer, camera->renderer_skybox))
      {
        ldk_renderer_skybox_destroy(
            &e->renderer, camera->renderer_skybox);
        s_camera_skybox_runtime_clear(camera);
      }

      const LDKPostProcessing *post_processing =
          (const LDKPostProcessing *)ldk_ecs_component_get_const(
              *entity, LDK_COMPONENT_TYPE_POST_PROCESSING);
      LDKRendererPostProcessing renderer_post_processing = {0};
      if (post_processing != NULL &&
          ldk_ecs_component_is_enabled(
              *entity, LDK_COMPONENT_TYPE_POST_PROCESSING))
      {
        renderer_post_processing.enabled = true;
        renderer_post_processing.viewport_reference_height =
            e->post_process_reference_height;
        renderer_post_processing.blur_scale_with_viewport =
            post_processing->blur_scale_with_viewport;
        renderer_post_processing.ssao_enabled = post_processing->ssao_enabled;
        renderer_post_processing.ssao_radius = post_processing->ssao_radius;
        renderer_post_processing.ssao_intensity = post_processing->ssao_intensity;
        renderer_post_processing.ssao_bias = post_processing->ssao_bias;
        renderer_post_processing.ssao_half_resolution = post_processing->ssao_half_resolution;
        renderer_post_processing.tonemapping_enabled =
            post_processing->tonemapping_enabled;
        renderer_post_processing.exposure = post_processing->exposure;
        renderer_post_processing.bloom_enabled =
            post_processing->bloom_enabled;
        renderer_post_processing.bloom_threshold =
            post_processing->bloom_threshold;
        renderer_post_processing.bloom_intensity =
            post_processing->bloom_intensity;
        renderer_post_processing.bloom_radius =
            post_processing->bloom_radius;
        renderer_post_processing.bloom_soft_knee =
            post_processing->bloom_soft_knee;
        renderer_post_processing.blur_enabled =
            post_processing->blur_enabled;
        renderer_post_processing.blur_mode = (u32)post_processing->blur_mode;
        renderer_post_processing.dof_focus_distance = post_processing->dof_focus_distance;
        renderer_post_processing.dof_focus_range = post_processing->dof_focus_range;
        renderer_post_processing.dof_near_transition = post_processing->dof_near_transition;
        renderer_post_processing.dof_far_transition = post_processing->dof_far_transition;
        if (post_processing->blur_enabled &&
            post_processing->blur_mode == LDK_BLUR_MODE_DOF)
        {
          LDKDOFFocusParams focus = ldk_post_processing_dof_resolve(
              post_processing, camera_view);
          renderer_post_processing.dof_focus_distance = focus.distance;
          renderer_post_processing.dof_focus_range = focus.range;
          renderer_post_processing.dof_near_transition = focus.near_transition;
          renderer_post_processing.dof_far_transition = focus.far_transition;
          renderer_post_processing.dof_auto_focus_requested =
              post_processing->dof_auto_focus &&
              !x_handle_is_null(post_processing->dof_focus_target);
          renderer_post_processing.dof_target_resolved = focus.target_resolved;
          renderer_post_processing.dof_collider_bounds = focus.collider_bounds;
          if (!has_main_camera && camera->role == LDK_CAMERA_ROLE_MAIN)
          {
            LDK_PROFILE_COUNTER_SET("DOF focus target assigned",
                !x_handle_is_null(post_processing->dof_focus_target) ? 1 : 0);
            LDK_PROFILE_COUNTER_SET("DOF focus target resolved", focus.target_resolved ? 1 : 0);
            LDK_PROFILE_COUNTER_SET("DOF auto focus", renderer_post_processing.dof_auto_focus_requested ? 1 : 0);
            LDK_PROFILE_COUNTER_SET("DOF focus distance", focus.distance);
            LDK_PROFILE_COUNTER_SET("DOF focus range", focus.range);
            LDK_PROFILE_COUNTER_SET("DOF near transition", focus.near_transition);
            LDK_PROFILE_COUNTER_SET("DOF far transition", focus.far_transition);
            LDK_PROFILE_COUNTER_SET("DOF strength", post_processing->blur_strength);
            LDK_PROFILE_COUNTER_SET("DOF blur order", (u32)post_processing->blur_order);
          }
        }
        renderer_post_processing.blur_resolution =
            (u32)post_processing->blur_resolution;
        renderer_post_processing.blur_strength =
            post_processing->blur_strength;
        renderer_post_processing.blur_focus_x =
            0.5f + post_processing->blur_focus_offset_x;
        renderer_post_processing.blur_focus_y =
            0.5f + post_processing->blur_focus_offset_y;
        renderer_post_processing.blur_focus_size =
            post_processing->blur_focus_size;
        renderer_post_processing.blur_focus_feather =
            post_processing->blur_focus_feather;
        renderer_post_processing.blur_inverted =
            post_processing->blur_inverted;
        renderer_post_processing.blur_order =
            (u32)post_processing->blur_order;
        renderer_post_processing.color_enabled =
            post_processing->color_enabled;
        renderer_post_processing.brightness = post_processing->brightness;
        renderer_post_processing.contrast = post_processing->contrast;
        renderer_post_processing.saturation = post_processing->saturation;
        renderer_post_processing.vignette_enabled =
            post_processing->vignette_enabled;
        renderer_post_processing.vignette_intensity =
            post_processing->vignette_intensity;
        renderer_post_processing.vignette_radius =
            post_processing->vignette_radius;
        renderer_post_processing.vignette_softness =
            post_processing->vignette_softness;
        renderer_post_processing.screen_distortion_enabled =
            post_processing->screen_distortion_enabled;
        renderer_post_processing.screen_distortion_strength =
            post_processing->screen_distortion_strength;
        renderer_post_processing.chromatic_aberration_enabled =
            post_processing->chromatic_aberration_enabled;
        renderer_post_processing.chromatic_aberration_strength =
            post_processing->chromatic_aberration_strength;
        renderer_post_processing.heat_enabled =
            post_processing->heat_enabled;
        renderer_post_processing.heat_strength =
            post_processing->heat_strength;
        renderer_post_processing.heat_amplitude =
            post_processing->heat_amplitude;
        renderer_post_processing.heat_scale =
            post_processing->heat_scale;
        renderer_post_processing.heat_speed =
            post_processing->heat_speed;
        renderer_post_processing.inverse_enabled =
            post_processing->inverse_enabled;
        renderer_post_processing.black_and_white_enabled =
            post_processing->black_and_white_enabled;
        renderer_post_processing.pixelation_enabled =
            post_processing->pixelation_enabled;
        renderer_post_processing.dither_enabled =
            post_processing->dither_enabled;
        renderer_post_processing.pixelation_size =
            post_processing->pixelation_size;
        renderer_post_processing.dither_color_levels =
            post_processing->dither_color_levels;
        renderer_post_processing.dither_strength =
            post_processing->dither_strength;
        renderer_post_processing.dither_transition_width =
            post_processing->dither_transition_width;
        renderer_post_processing.dither_scale_with_viewport =
            post_processing->dither_scale_with_viewport;
        renderer_post_processing.dither_pattern_scale =
            post_processing->dither_pattern_scale;
        renderer_post_processing.dither_pattern =
            (u32)post_processing->dither_pattern;
        renderer_post_processing.drunk_enabled =
            post_processing->drunk_enabled;
        renderer_post_processing.drunk_strength =
            post_processing->drunk_strength;
        renderer_post_processing.drunk_speed =
            post_processing->drunk_speed;
        renderer_post_processing.drunk_ghosting =
            post_processing->drunk_ghosting;
        renderer_post_processing.drunk_chromatic_aberration =
            post_processing->drunk_chromatic_aberration;
        renderer_post_processing.drunk_movement =
            post_processing->drunk_movement;
        renderer_post_processing.dither_radial_enabled =
            post_processing->dither_radial_enabled;
        renderer_post_processing.dither_horizontal_band_enabled =
            post_processing->dither_horizontal_band_enabled;
        renderer_post_processing.dither_radius =
            post_processing->dither_radius;
        renderer_post_processing.dither_band_half_height =
            post_processing->dither_band_half_height;
        renderer_post_processing.dither_feather =
            post_processing->dither_feather;
        renderer_post_processing.dither_offset_x =
            post_processing->dither_offset_x;
        renderer_post_processing.dither_offset_y =
            post_processing->dither_offset_y;
      }
      (void)ldk_renderer_view_post_processing_set(
          &e->renderer, view_id, &renderer_post_processing);

      if (!has_main_camera && camera->role == LDK_CAMERA_ROLE_MAIN)
      {
        has_main_camera = ldk_renderer_game_view_set(&e->renderer, view_id);

        if (has_main_camera)
        {
          Mat4 listener_world;

          if (ldk_transform_get_world_matrix(*entity, &listener_world))
          {
            Vec3 listener_position = vec3_make(listener_world.m[12],
                listener_world.m[13], listener_world.m[14]);
            Vec3 listener_direction = vec3_norm(vec3_make(
                -listener_world.m[8], -listener_world.m[9],
                -listener_world.m[10]));
            Vec3 listener_up = vec3_norm(vec3_make(listener_world.m[4],
                listener_world.m[5], listener_world.m[6]));

            ldk_audio_listener_set(&e->audio, listener_position,
                listener_direction, listener_up);
          }
        }
      }
    }

    if (!has_main_camera && e->game.initialized)
    {
      ldk_log_error("No main camera found!\n");
    }

#ifdef LDK_EDITOR
    /* PLAY (including paused PLAY) inspects the same visible world from two
     * viewpoints. Configure CPU culling after all cameras are submitted and
     * before render systems run. Do not change auxiliary camera visibility. */
    bool shared_game_culling = false;
    (void)ldk_renderer_view_share_game_culling(
        &e->renderer, LDK_RENDERER_VIEW_INVALID);
    if (e->game_started && !e->game_stop_requested && has_main_camera &&
        editor_scene_view != LDK_RENDERER_VIEW_INVALID)
    {
      shared_game_culling = ldk_renderer_view_share_game_culling(
          &e->renderer, editor_scene_view);
    }
    LDK_PROFILE_COUNTER_SET("Scene shares game frustum", shared_game_culling ? 1 : 0);
#endif
    ldki_script_debug_submit(has_main_camera);

    // Collect all scene lights before editor views are submitted.
    const u32 light_types[] = {LDK_COMPONENT_TYPE_POINT_LIGHT,
        LDK_COMPONENT_TYPE_SPOT_LIGHT, LDK_COMPONENT_TYPE_DIRECTIONAL_LIGHT};
    for (u32 type = 0; type < 3; type++)
    {
      XArray *lights = ldk_component_store_get(component_registry,
          light_types[type]);
      XArray *owners = ldk_component_owners_get(component_registry,
          light_types[type]);
      if (!lights || !owners)
      {
        continue;
      }
      for (u32 i = 0; i < x_array_count(lights); i++)
      {
        LDKEntity *owner = x_array_get(owners, i);
        void *component = x_array_get(lights, i);
        Mat4 world;
        if (!owner || !component ||
            !ldk_ecs_component_is_enabled(*owner, light_types[type]) ||
            !ldk_transform_get_world_matrix(*owner, &world))
        {
          continue;
        }
        LDKRendererLightSubmit light = {0};
        light.view_id = LDK_RENDERER_VIEW_ALL;
        light.layer_mask = ldk_entity_layer_mask_get(entity_registry, *owner);
        light.position = mat4_mul_point(world, vec3_make(0, 0, 0));
        light.direction = mat4_mul_dir(world, vec3_make(0, 0, -1));
        if (light_types[type] == LDK_COMPONENT_TYPE_POINT_LIGHT)
        {
          const LDKPointLight *point = component;
          if (!point->enabled)
          {
            continue;
          }
          light.type = LDK_RENDERER_LIGHT_POINT;
          light.color = point->color;
          light.intensity = point->intensity;
          light.range = point->range;
        }
        else if (light_types[type] == LDK_COMPONENT_TYPE_SPOT_LIGHT)
        {
          const LDKSpotLight *spot = component;
          if (!spot->enabled)
          {
            continue;
          }
          light.type = LDK_RENDERER_LIGHT_SPOT;
          light.color = spot->color;
          light.intensity = spot->intensity;
          light.range = spot->range;
          light.inner_angle = spot->inner_angle;
          light.outer_angle = spot->outer_angle;
        }
        else
        {
          const LDKDirectionalLight *directional = component;
          if (!directional->enabled)
          {
            continue;
          }
          light.type = LDK_RENDERER_LIGHT_DIRECTIONAL;
          light.color = directional->color;
          light.intensity = directional->intensity;
          light.casts_shadows = directional->casts_shadows;
        }
        ldk_renderer_submit_light(&e->renderer, &light);
      }
    }

    // Ordinary meshes, instance sets and procedural lines share asset resolution.
    const u32 mesh_types[] = {LDK_COMPONENT_TYPE_MESH_SOURCE,
        LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE, LDK_COMPONENT_TYPE_LINE};
    for (u32 type_index = 0; type_index < 3; ++type_index)
    {
      XArray *all_mesh = ldk_component_store_get(
          component_registry, mesh_types[type_index]);
      XArray *mesh_owners = ldk_component_owners_get(
          component_registry, mesh_types[type_index]);
      u32 mesh_count = x_array_count(all_mesh);

      for (u32 i = 0; i < mesh_count; i++)
      {
        void *component = x_array_get(all_mesh, i);
        LDKInstancedMeshSource *instances = type_index == 1 ? component : NULL;
        LDKLineComponent *line = type_index == 2 ? component : NULL;
        LDKMeshSource *mesh = instances ? &instances->source
            : line ? &line->source : component;
        LDKEntity *entity = x_array_get(mesh_owners, i);

        if (!mesh || !entity ||
            !ldk_ecs_component_is_enabled(*entity, mesh_types[type_index]))
        {
          continue;
        }

        /* An emitter owns its instance proxy. Hide it even while paused,
         * before the particle update has had a chance to clear instances. */
        if (instances && ldk_entity_component_has(&e->ecs.entity, *entity,
                             LDK_COMPONENT_TYPE_PARTICLE_EMITTER) &&
            !ldk_ecs_component_is_enabled(
                *entity, LDK_COMPONENT_TYPE_PARTICLE_EMITTER))
        {
          continue;
        }

        mesh->renderer = &e->renderer;
        if (line && (!ldk_line_mesh_sync(line, &e->asset_manager) ||
                        !ldk_line_segment_count(line)))
        {
          continue;
        }
        if (instances && !instances->instance_count)
        {
          continue;
        }

        Mat4 mesh_world = mat4_identity();

        if (!ldk_transform_get_world_matrix(*entity, &mesh_world))
        {
          continue;
        }

        /* Creature visual elevation is independent of physics transforms. */
        mesh_world.m[13] += ldk_creature_mesh_height_offset_get(*entity);

        const LDKMeshData *mesh_data = ldk_asset_manager_mesh_data_at(
            &e->asset_manager, mesh->source_asset, mesh->mesh_index);
        if (mesh_data == NULL)
        {
          continue;
        }

        LDKRendererMeshDesc mesh_desc = {0};
        mesh_desc.vertices = mesh_data->vertices;
        mesh_desc.vertex_count = mesh_data->vertex_count;
        mesh_desc.indices = mesh_data->indices;
        mesh_desc.index_count = mesh_data->index_count;
        mesh_desc.has_tangents = mesh_data->has_tangents;

        if (!ldk_renderer_mesh_is_valid(&e->renderer, mesh->renderer_mesh))
        {
          mesh->renderer_mesh = ldk_renderer_mesh_asset_acquire(&e->renderer,
              mesh->source_asset, mesh->mesh_index, &mesh_desc);
          mesh->dirty = false;
        }
        else if (mesh->dirty)
        {
          if (ldk_renderer_mesh_update(
                  &e->renderer, mesh->renderer_mesh, &mesh_desc))
          {
            mesh->dirty = false;
          }
        }

        if (!ldk_renderer_mesh_is_valid(&e->renderer, mesh->renderer_mesh))
        {
          continue;
        }

        if (!ldk_mesh_source_materials_sync(mesh, &e->asset_manager) ||
            !ldk_mesh_source_material_sync(mesh, &e->asset_manager))
        {
          continue;
        }

        u32 submit_flags = mesh->casts_shadows
                               ? LDK_RENDERER_MESH_SUBMIT_FLAG_CAST_SHADOWS
                               : LDK_RENDERER_MESH_SUBMIT_FLAG_NONE;
        if (mesh->billboard ||
            (instances &&
                ldk_ecs_component_get_const(
                    *entity, LDK_COMPONENT_TYPE_PARTICLE_EMITTER)))
        {
          submit_flags |= LDK_RENDERER_MESH_SUBMIT_FLAG_BILLBOARD;
        }
        u32 submesh_count = ldk_asset_manager_mesh_submesh_count(
            &e->asset_manager, mesh->source_asset, mesh->mesh_index);
        if (submesh_count == 0)
        {
          LDKResourceMaterial renderer_material;
          if (!s_mesh_source_material_runtime(
                  e, mesh, 0, &renderer_material))
          {
            continue;
          }

          u32 previous_submits = e->renderer.submitted_mesh_count;
          if (instances)
          {
            ldk_renderer_submit_mesh_instances_colored(&e->renderer,
                LDK_RENDERER_VIEW_ALL, mesh->renderer_mesh, renderer_material,
                0, mesh_data->index_count, mesh_world, instances->instances,
                instances->instance_colors, instances->instance_count,
                submit_flags);
          }
          else
          {
            ldk_renderer_submit_mesh_with_flags(&e->renderer,
                mesh->renderer_mesh, renderer_material, mesh_world, submit_flags);
          }
          s_mesh_entity_submit_finalize(e, *entity, &mesh->material, true,
              previous_submits);
          continue;
        }

        for (u32 submesh_index = 0;
             submesh_index < submesh_count; ++submesh_index)
        {
          const LDKMeshSubmesh *submesh = ldk_asset_manager_mesh_submesh_at(
              &e->asset_manager, mesh->source_asset, mesh->mesh_index,
              submesh_index);
          LDKResourceMaterial renderer_material;

          if (!submesh || !s_mesh_source_material_runtime(e, mesh,
                  submesh->material_slot, &renderer_material))
          {
            continue;
          }

          u32 previous_submits = e->renderer.submitted_mesh_count;
          if (instances)
          {
            ldk_renderer_submit_mesh_instances_colored(&e->renderer,
                LDK_RENDERER_VIEW_ALL, mesh->renderer_mesh, renderer_material,
                submesh->first_index, submesh->index_count, mesh_world,
                instances->instances, instances->instance_colors,
                instances->instance_count, submit_flags);
          }
          else
          {
            ldk_renderer_submit_mesh_range_with_flags(&e->renderer,
                mesh->renderer_mesh, renderer_material, submesh->first_index,
                submesh->index_count, mesh_world, submit_flags);
          }
          const LDKMaterialDesc *material = &mesh->material;
          if (submesh->material_slot)
          {
            const LDKMeshSourceMaterialBinding *binding =
                ldk_mesh_source_additional_material_binding(
                    mesh, submesh->material_slot);
            if (binding)
              material = &binding->material;
          }
          s_mesh_entity_submit_finalize(e, *entity, material,
              submesh->material_slot == 0u, previous_submits);
        }
      }
    }

    XArray *all_text = ldk_component_store_get(
        component_registry, LDK_COMPONENT_TYPE_TEXT3D);
    XArray *text_owners = ldk_component_owners_get(
        component_registry, LDK_COMPONENT_TYPE_TEXT3D);
    if (all_text && text_owners)
    {
      u32 text_count = x_array_count(all_text);
      for (u32 i = 0; i < text_count; ++i)
      {
        LDKText3DComponent *text = x_array_get(all_text, i);
        LDKEntity *entity = x_array_get(text_owners, i);
        if (!text || !entity || !text->text.length ||
            !ldk_ecs_component_is_enabled(*entity, LDK_COMPONENT_TYPE_TEXT3D) ||
            x_handle_is_null(text->font.h) ||
            !isfinite(text->pixel_height) || text->pixel_height <= 0.0f)
        {
          continue;
        }

        LDKAssetFontData *font_data =
            ldk_asset_manager_font_get(&e->asset_manager, text->font);
        if (!font_data || !font_data->face)
        {
          continue;
        }

        LDKFontInstance *font = ldk_ttf_get_instance(
            font_data->face, text->pixel_height, NULL);
        Mat4 world = mat4_identity();
        if (!font || !ldk_transform_get_world_matrix(*entity, &world))
        {
          continue;
        }

        u32 flags = LDK_RENDERER_TEXT_SUBMIT_FLAG_NONE;
        if (text->billboard)
        {
          flags |= LDK_RENDERER_TEXT_SUBMIT_FLAG_BILLBOARD;
        }
        if (!text->depth_test)
        {
          flags |= LDK_RENDERER_TEXT_SUBMIT_FLAG_NO_DEPTH_TEST;
        }
        u32 previous_submits = e->renderer.submitted_text_count;
        if (ldk_renderer_submit_text(&e->renderer, LDK_RENDERER_VIEW_ALL,
                font, text->text.buf, world, text->color, flags))
        {
          u16 layer_mask = ldk_entity_layer_mask_get(entity_registry, *entity);
          for (u32 j = previous_submits; j < e->renderer.submitted_text_count; ++j)
            e->renderer.submitted_texts[j].layer_mask = layer_mask;
        }
      }
    }

    if (e->game_started && !e->game_stop_requested &&
        e->ecs.system.is_started)
    {
      ldk_ecs_system_bucket_run(
          &e->ecs, LDK_SYSTEM_BUCKET_RENDER, delta_time);
    }

    /* Game UI is presentation, not simulation. Keep it active while the
     * gameplay update and system registry are paused. */
    s_game_ui_frame(e, delta_time);
  }
  s_broadcast_frame_event(
      LDK_FRAME_EVENT_SUBMIT_AFTER, current_ticks, delta_time);

  s_broadcast_frame_event(
      LDK_FRAME_EVENT_RENDER_BEFORE, current_ticks, delta_time);
  { // Render scene
    current_ticks = ldk_os_time_ticks_get();
    LDKRendererFrameDesc frame_desc;
    frame_desc.framebuffer_width = window_size.w;
    frame_desc.framebuffer_height = window_size.h;
    frame_desc.clear_color = 0xABABABFFu;
    frame_desc.clear_color_enabled = true;
    LDK_PROFILE_BEGIN("Renderer CPU");
#ifdef LDK_EDITOR
    ldki_renderer_render_frame_with_scene_view(&e->renderer, &frame_desc, editor_scene_view);
#else
    ldk_renderer_render_frame(&e->renderer, &frame_desc);
#endif
    LDK_PROFILE_END();
    ldki_script_ui_release_images();

    if (ldk_profiler_capture_is_active())
    {
      LDK_PROFILE_COUNTER_SET("Present VSync requested", e->config.vsync);
      LDK_PROFILE_COUNTER_SET("Present VSync applied", e->vsync_applied);
      /* The WGL getter supplies the nominal driver interval, not GPU timing. */
      LDK_PROFILE_COUNTER_SET("Present swap interval",
          e->vsync_applied ? ldk_os_graphics_vsync_get() : -1);
    }
    LDK_PROFILE_BEGIN("SwapBuffers");
    ldk_os_window_buffers_swap(e->window);
    LDK_PROFILE_END();
  }
  s_broadcast_frame_event(
      LDK_FRAME_EVENT_RENDER_AFTER, current_ticks, delta_time);
}

void ldk_engine_terminate(void)
{
  LDKRoot *e = &g_engine;

  if (!g_engine_initialized)
  {
    return;
  }

  ldk_log_info("Shutdown: game instance unload begin.\n");
  ldk_game_instance_unload();
  ldk_log_info("Shutdown: game instance unload complete.\n");

  ldki_script_property_catalog_clear();
  s_terminate_all_modules(e);
  ldk_script_strings_clear();

  memset(e, 0, sizeof(*e));
  g_engine_initialized = false;
  g_handling_signal = 0;
  g_signal_requested_stop = 0;
  g_last_signal = 0;
}

i32 ldk_engine_run(void)
{
  LDKRoot *e = &g_engine;

  X_ASSERT(g_engine_initialized);

  e->running = true;

  ldk_os_window_maximize(e->window);
  ldk_os_window_fullscreen_set(e->window, e->config.fullscreen);

  while (e->running)
  {
    ldk_engine_frame();

    if (ldk_os_window_should_close(e->window))
    {
      e->running = false;
    }
  }

  return e->exit_code;
}

LDKWindow ldk_main_window(void)
{
  return g_engine.window;
}

const LDKConfig *ldk_engine_config_get(void)
{
  return (const LDKConfig *)&g_engine.config;
}

