/**
 * @file ldk_camera.c
 * @brief Camera component data.
 */

#include <component/ldk_transform.h>
#include <component/ldk_camera.h>
#include <module/ldk_ecs.h>
#include <module/ldk_renderer.h>
#include <stdx/stdx_math.h>
#include <module/ldk_scenegraph.h>
#include <ldk_raycast.h>
#include <ldk.h>
#include <math.h>

static LDKCamera s_camera_make_default(void)
{
  LDKCamera camera = {0};

  camera.projection = LDK_CAMERA_PROJECTION_PERSPECTIVE;
  camera.role = LDK_CAMERA_ROLE_NONE;
  camera.fov_y = deg_to_rad(60.0f);
  camera.orthographic_height = 10.0f;
  camera.near_plane = 0.1f;
  camera.far_plane = 1000.0f;
  camera.enabled = true;
  camera.layer_mask = LDK_LAYER_MASK_ALL;
  camera.background_mode = LDK_CAMERA_BACKGROUND_COLOR;
  camera.background_color = 0xABABABFFu;
  camera.skybox_asset = ldk_asset_skybox_null();
  camera.skybox_revision = 0;
  camera.runtime_skybox_asset = ldk_asset_skybox_null();
  camera.renderer_skybox = LDK_RESOURCE_SKYBOX_INVALID;
  camera.renderer = NULL;
  return camera;
}

#ifdef LDK_ENGINE
static bool s_camera_attach(LDKEntityRegistry* entity_registry, LDKComponentRegistry* component_registry,
    LDKEntity entity, void* component, u32 component_index, const void* initial_value, void* user)
{
  LDKCamera* camera = (LDKCamera*)component;

  (void)component_registry;
  (void)component_index;
  (void)user;

  if (!entity_registry || !camera)
  {
    return false;
  }

  if (!ldk_entity_internal_flags_has(entity_registry, entity, LDK_ENTITY_INTERNAL_HAS_TRANSFORM))
  {
    return false;
  }

  if (!initial_value)
  {
    *camera = s_camera_make_default();
  }
  else
  {
    if (camera->background_mode < LDK_CAMERA_BACKGROUND_COLOR ||
        camera->background_mode > LDK_CAMERA_BACKGROUND_NONE)
    {
      camera->background_mode = LDK_CAMERA_BACKGROUND_COLOR;
    }

    camera->skybox_revision = 0;
    camera->runtime_skybox_asset = ldk_asset_skybox_null();
    camera->renderer_skybox = LDK_RESOURCE_SKYBOX_INVALID;
    camera->renderer = NULL;
  }

  ldk_entity_internal_flags_add(
      entity_registry,
      entity,
      LDK_ENTITY_INTERNAL_HAS_CAMERA);

  return true;
}

static void s_camera_destroy(LDKEntityRegistry* entity_registry, LDKComponentRegistry* component_registry,
    LDKEntity entity, void* component, u32 component_index, void* user)
{
  (void)component_registry;
  (void)component;
  (void)component_index;
  (void)user;

  if (!entity_registry)
  {
    return;
  }

  if (component)
  {
    LDKCamera* camera = (LDKCamera*)component;

    if (camera->renderer)
    {
      ldk_renderer_skybox_destroy(camera->renderer, camera->renderer_skybox);
    }

    camera->renderer_skybox = LDK_RESOURCE_SKYBOX_INVALID;
    camera->skybox_revision = 0;
    camera->runtime_skybox_asset = ldk_asset_skybox_null();
    camera->renderer = NULL;
  }

  ldk_entity_internal_flags_remove(
      entity_registry,
      entity,
      LDK_ENTITY_INTERNAL_HAS_CAMERA);
}

LDKComponentDesc ldk_camera_component_desc(u32 initial_capacity)
{
  LDKComponentDesc desc = {0};

  desc.name = "Camera";
  desc.type = LDK_COMPONENT_TYPE_CAMERA;
  desc.entry_size = sizeof(LDKCamera);
  desc.initial_capacity = initial_capacity;
  desc.attach = s_camera_attach;
  desc.destroy = s_camera_destroy;
  desc.user = NULL;
  return desc;
}

#endif // LDK_ENGINE

bool ldk_camera_look_at(LDKEntity entity, Vec3 target)
{
  Vec3 position;
  if (!ldk_transform_get_world_position(entity, &position)) return false;
  // The right-handed camera views along local -Z, unlike Transform Look At.
  return ldk_transform_look_to(entity, vec3_sub(position, target), vec3_make(0.0f, 1.0f, 0.0f));
}

bool ldk_camera_get_world_matrix(LDKEntity entity, Mat4* out_world)
{
  if (!out_world)
  {
    return false;
  }

  return ldk_transform_get_world_matrix(entity, out_world);
}

bool ldk_camera_get_view_matrix(LDKEntity entity, Mat4* out_view)
{
  if (!out_view)
  {
    return false;
  }

  Mat4 world = mat4_identity();

  if (!ldk_camera_get_world_matrix(entity, &world))
  {
    return false;
  }

  *out_view = mat4_inverse_affine(world);
  return true;
}

bool ldk_camera_get_projection_matrix(LDKEntity entity, float aspect, Mat4* out_projection)
{
  if (!out_projection)
  {
    return false;
  }

  if (aspect <= 0.0f)
  {
    return false;
  }

  LDKCamera* camera = (LDKCamera*)ldk_ecs_component_get(
      entity,
      LDK_COMPONENT_TYPE_CAMERA);

  if (!camera)
  {
    return false;
  }

  /* Expand retains the reference framing. Wider views keep vertical FOV;
   * narrower views keep horizontal FOV by expanding the vertical extent.
   * Applying this here also keeps camera ray/projection helpers consistent. */
  float height_scale = 1.0f;
  const LDKConfig *config = ldk_engine_config_get();
  if (camera->role == LDK_CAMERA_ROLE_MAIN &&
      config->presentation_mode == LDK_PRESENTATION_MODE_EXPAND &&
      config->resolution_width > 0 && config->resolution_height > 0)
  {
    float reference_aspect =
        (float)config->resolution_width / (float)config->resolution_height;
    height_scale = fmaxf(1.0f, reference_aspect / aspect);
  }

  if (camera->projection == LDK_CAMERA_PROJECTION_ORTHOGRAPHIC)
  {
    float half_height = camera->orthographic_height * 0.5f * height_scale;
    float half_width = half_height * aspect;

    *out_projection = mat4_orthographic_rh_no(
        -half_width,
         half_width,
        -half_height,
         half_height,
         camera->near_plane,
         camera->far_plane);

    return true;
  }

  *out_projection = mat4_perspective_rh_no(
      camera->fov_y,
      aspect,
      camera->near_plane,
      camera->far_plane);
  out_projection->m[0] /= height_scale;
  out_projection->m[5] /= height_scale;
  return true;
}

static bool s_camera_vec3_finite(Vec3 v)
{
  return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static bool s_camera_view_projection(LDKEntity entity, Vec2 size, Mat4* out)
{
  Mat4 view, projection;
  if (!isfinite(size.x) || !isfinite(size.y) || size.x <= 0.0f || size.y <= 0.0f)
    return false;
  float aspect = size.x / size.y;
  if (!isfinite(aspect) || aspect <= 0.0f || !ldk_scenegraph_update_entity(entity) ||
      !ldk_camera_get_view_matrix(entity, &view) ||
      !ldk_camera_get_projection_matrix(entity, aspect, &projection))
    return false;
  *out = mat4_mul(projection, view);
  return true;
}

static bool s_camera_homogeneous_point(Mat4 m, Vec3 p, Vec3* out)
{
  float w = m.m[3]*p.x + m.m[7]*p.y + m.m[11]*p.z + m.m[15];
  if (!isfinite(w) || w == 0.0f) return false;
  Vec3 result = vec3_make(
      (m.m[0]*p.x + m.m[4]*p.y + m.m[8]*p.z + m.m[12])/w,
      (m.m[1]*p.x + m.m[5]*p.y + m.m[9]*p.z + m.m[13])/w,
      (m.m[2]*p.x + m.m[6]*p.y + m.m[10]*p.z + m.m[14])/w);
  if (!s_camera_vec3_finite(result)) return false;
  *out = result;
  return true;
}

bool ldk_camera_world_to_screen(LDKEntity entity, Vec3 world_position, Vec2 viewport_size, Vec2* out_position)
{
  if (!out_position) return false;
  *out_position = (Vec2){0};
  Mat4 vp, view;
  if (!s_camera_vec3_finite(world_position) || !s_camera_view_projection(entity, viewport_size, &vp) ||
      !ldk_camera_get_view_matrix(entity, &view)) return false;
  Vec3 camera_position = mat4_mul_point(view, world_position);
  if (!s_camera_vec3_finite(camera_position) || camera_position.z >= 0.0f) return false;
  Vec3 ndc;
  if (!s_camera_homogeneous_point(vp, world_position, &ndc)) return false;
  Vec2 result = {(ndc.x + 1.0f)*0.5f*viewport_size.x, (1.0f - ndc.y)*0.5f*viewport_size.y};
  if (!isfinite(result.x) || !isfinite(result.y)) return false;
  *out_position = result;
  return true;
}

static bool s_camera_unproject_prepare(LDKEntity entity, Vec2 screen, Vec2 size, Mat4* inverse, Vec2* ndc)
{
  Mat4 vp;
  if (!isfinite(screen.x) || !isfinite(screen.y) || !s_camera_view_projection(entity, size, &vp)) return false;
  bool ok = false;
  *inverse = mat4_inverse_full(vp, &ok);
  if (!ok) return false;
  *ndc = (Vec2){2.0f*(screen.x/size.x)-1.0f, 1.0f-2.0f*(screen.y/size.y)};
  return isfinite(ndc->x) && isfinite(ndc->y);
}

bool ldk_camera_screen_to_world(LDKEntity entity, Vec2 screen_position, Vec2 viewport_size, float depth, Vec3* out_position)
{
  if (!out_position) return false;
  *out_position = (Vec3){0};
  Mat4 inverse;
  Vec2 ndc;
  if (!isfinite(depth) || depth < 0.0f || depth > 1.0f ||
      !s_camera_unproject_prepare(entity, screen_position, viewport_size, &inverse, &ndc)) return false;
  return s_camera_homogeneous_point(inverse, vec3_make(ndc.x, ndc.y, 2.0f*depth-1.0f), out_position);
}

bool ldk_camera_screen_to_ray(LDKEntity entity, Vec2 screen_position, Vec2 viewport_size, Vec3* origin, Vec3* direction)
{
  if (origin) *origin = (Vec3){0};
  if (direction) *direction = (Vec3){0};
  Mat4 inverse;
  Vec2 ndc;
  Vec3 near_point, far_point;
  if (!s_camera_unproject_prepare(entity, screen_position, viewport_size, &inverse, &ndc) ||
      !s_camera_homogeneous_point(inverse, vec3_make(ndc.x, ndc.y, -1.0f), &near_point) ||
      !s_camera_homogeneous_point(inverse, vec3_make(ndc.x, ndc.y, 1.0f), &far_point)) return false;
  Vec3 delta = vec3_sub(far_point, near_point);
  LDKRay ray;
  if (!s_camera_vec3_finite(delta) || !isfinite(vec3_len2(delta)) || !ldk_ray_make(near_point, delta, &ray)) return false;
  if (origin) *origin = ray.origin;
  if (direction) *direction = ray.direction;
  return true;
}

bool ldk_camera_screen_to_world_on_plane(LDKEntity entity, Vec2 screen_position, Vec2 viewport_size, Vec3 plane_point, Vec3 plane_normal, Vec3* out_position)
{
  if (!out_position) return false;
  *out_position = (Vec3){0};
  LDKRay ray;
  LDKRaycastHit hit = {0};
  if (!s_camera_vec3_finite(plane_point) || !s_camera_vec3_finite(plane_normal) || !isfinite(vec3_len2(plane_normal)) ||
      !ldk_camera_screen_to_ray(entity, screen_position, viewport_size, &ray.origin, &ray.direction) ||
      !ldk_raycast_plane(ray, plane_point, plane_normal, &hit) || !s_camera_vec3_finite(hit.position)) return false;
  *out_position = hit.position;
  return true;
}

static Vec2 s_camera_mouse_position(Vec2 viewport_origin)
{
  LDKMouseState state;
  ldk_input_mouse_state_get(&state);
  LDKPoint point = ldk_input_mouse_cursor(&state);
  return (Vec2){(float)point.x - viewport_origin.x, (float)point.y - viewport_origin.y};
}

bool ldk_camera_mouse_to_world(LDKEntity entity, Vec2 viewport_origin, Vec2 viewport_size, float depth, Vec3* out_position)
{
  return ldk_camera_screen_to_world(entity, s_camera_mouse_position(viewport_origin), viewport_size, depth, out_position);
}

bool ldk_camera_mouse_to_world_on_plane(LDKEntity entity, Vec2 viewport_origin, Vec2 viewport_size, Vec3 plane_point, Vec3 plane_normal, Vec3* out_position)
{
  return ldk_camera_screen_to_world_on_plane(entity, s_camera_mouse_position(viewport_origin), viewport_size, plane_point, plane_normal, out_position);
}
