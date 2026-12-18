/**
 * # Camera component
 *
 * Camera component data.
 */

#ifndef LDK_CAMERA_H
#define LDK_CAMERA_H

#include <ldk_common.h>
#include <ldk_builtin_component_info.h>
#include <ldk_resource.h>
#include <ldk_skybox_asset.h>
#include <module/ldk_entity.h>
#include <module/ldk_component.h>
#include <stdx/stdx_math.h>

#include <stdbool.h>

#define LDK_COMPONENT_TYPE_CAMERA LDK_BUILTIN_COMPONENT_TYPE_CAMERA

#ifdef __cplusplus
extern "C" {
#endif

  /** @group ldk.component.camera */
  //@enum
  typedef enum LDKCameraProjection
  {
    LDK_CAMERA_PROJECTION_PERSPECTIVE = 0,
    LDK_CAMERA_PROJECTION_ORTHOGRAPHIC
  } LDKCameraProjection;

  /** @group ldk.component.camera */
  //@enum
  typedef enum LDKCameraRole
  {
    LDK_CAMERA_ROLE_NONE = 0,
    LDK_CAMERA_ROLE_MAIN,
    LDK_CAMERA_ROLE_EDITOR,
    LDK_CAMERA_ROLE_RENDER_TARGET
  } LDKCameraRole;

  /** @group ldk.component.camera */
  //@enum
  typedef enum LDKCameraBackgroundMode
  {
    LDK_CAMERA_BACKGROUND_COLOR = 0,
    LDK_CAMERA_BACKGROUND_SKYBOX,
    LDK_CAMERA_BACKGROUND_NONE
  } LDKCameraBackgroundMode;

  /** @group ldk.component.camera */
  //@component
  typedef struct LDKCamera
  {
    LDKCameraProjection projection;
    LDKCameraRole role;
    float fov_y;
    float orthographic_height;
    float near_plane;
    float far_plane;
    bool enabled;
    /* Low 16 bits select visible entity layers. u32 is required by Comet's
     * reflected field types; the renderer consumes only the low 16 bits. */
    //@inspect label="Visible Layers"
    u32 layer_mask;
    LDKCameraBackgroundMode background_mode;
    //@inspect widget=COLOR
    u32 background_color;
    LDKAssetSkybox skybox_asset;
    //@inspect hidden runtime
    u64 skybox_revision;
    //@inspect hidden runtime
    LDKAssetSkybox runtime_skybox_asset;
    //@inspect hidden runtime
    LDKResourceSkybox renderer_skybox;
    //@inspect hidden runtime
    struct LDKRenderer* renderer;
  } LDKCamera;

#ifdef LDK_ENGINE
  /**
   * @brief Build the ECS registration descriptor for the camera component.
   * @param initial_capacity Initial number of entries reserved in the registry.
   * @return A descriptor for the requested component or resource.
   * @group ldk.component.camera
   */
  LDK_API LDKComponentDesc ldk_camera_component_desc(u32 initial_capacity);
#endif // LDK_ENGINE

/**
 * @brief Orient a camera entity so it looks toward a world-space target.
 * @param entity Entity to inspect or modify.
 * @param target Target used by this operation.
 * @return True if the operation succeeds; false otherwise.
 * @group ldk.component.camera
 */
//@node
LDK_API bool ldk_camera_look_at(LDKEntity entity, Vec3 target);
/**
 * @brief Get camera world matrix.
 * @param entity Entity to inspect or modify.
 * @param out_world Receives the computed world transformation matrix.
 * @return True if the operation succeeds; false otherwise.
 * @group ldk.component.camera
 */
//@node output=out_world
LDK_API bool ldk_camera_get_world_matrix(LDKEntity entity, Mat4* out_world);
/**
 * @brief Get camera view matrix.
 * @param entity Entity to inspect or modify.
 * @param out_view Receives the camera view matrix.
 * @return True if the operation succeeds; false otherwise.
 * @group ldk.component.camera
 */
//@node output=out_view
LDK_API bool ldk_camera_get_view_matrix(LDKEntity entity, Mat4* out_view);
/**
 * @brief Get camera projection matrix.
 * @param entity Entity to inspect or modify.
 * @param aspect Viewport aspect ratio.
 * @param out_projection Receives the projection matrix.
 * @return True if the operation succeeds; false otherwise.
 * @group ldk.component.camera
 */
//@node output=out_projection
LDK_API bool ldk_camera_get_projection_matrix(LDKEntity entity, float aspect, Mat4* out_projection);

/** @brief Project a world point to viewport-local pixels (top-left origin).
 * Returns false for points behind the camera; off-screen pixels are allowed.
 * @group ldk.component.camera
 */
//@node output=out_position
LDK_API bool ldk_camera_world_to_screen(LDKEntity entity, Vec3 world_position, Vec2 viewport_size, Vec2* out_position);
/** @brief Unproject viewport-local pixels at normalized depth (0 near, 1 far).
 * @group ldk.component.camera
 */
//@node output=out_position
LDK_API bool ldk_camera_screen_to_world(LDKEntity entity, Vec2 screen_position, Vec2 viewport_size, float depth, Vec3* out_position);
/** @brief Intersect a viewport-local screen ray with a world-space plane.
 * @group ldk.component.camera
 */
//@node output=out_position
LDK_API bool ldk_camera_screen_to_world_on_plane(LDKEntity entity, Vec2 screen_position, Vec2 viewport_size, Vec3 plane_point, Vec3 plane_normal, Vec3* out_position);
/** @brief Unproject the mouse at normalized depth; viewport origin is in mouse coordinates.
 * @group ldk.component.camera
 */
//@node output=out_position
LDK_API bool ldk_camera_mouse_to_world(LDKEntity entity, Vec2 viewport_origin, Vec2 viewport_size, float depth, Vec3* out_position);
/** @brief Intersect the mouse ray with a world-space plane.
 * @group ldk.component.camera
 */
//@node output=out_position
LDK_API bool ldk_camera_mouse_to_world_on_plane(LDKEntity entity, Vec2 viewport_origin, Vec2 viewport_size, Vec3 plane_point, Vec3 plane_normal, Vec3* out_position);
/* Native implementation of the existing Screen To Ray node. */
LDK_API bool ldk_camera_screen_to_ray(LDKEntity entity, Vec2 screen_position, Vec2 viewport_size, Vec3* origin, Vec3* direction);

#ifdef __cplusplus
}
#endif

#endif // LDK_CAMERA_H
