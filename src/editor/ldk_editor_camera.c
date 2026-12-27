#include "ldk_editor_internal.h"
#include "ldk_editor_camera.h"
#include "ldk_editor_console.h"
#include "dock/ldk_editor_dock.h"
#include "ldk_editor_hierarchy_viewer.h"
#include "ldk_editor_input.h"
#include "ldk_ui_drag_n_drop.h"

#include <ldk.h>
#include <ldk_mesh_asset.h>
#include <ldk_raycast.h>
#include <component/ldk_camera.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_instanced_mesh_source.h>
#include <component/ldk_transform.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <ldk_scene.h>

#define LDK_EDITOR_CAMERA_ORBIT_SENSITIVITY 0.005f
#define LDK_EDITOR_CAMERA_ZOOM_STEP 0.85f
#define LDK_EDITOR_CAMERA_MIN_DISTANCE 0.05f
#define LDK_EDITOR_CAMERA_MAX_DISTANCE 10000.0f
#define LDK_EDITOR_CAMERA_MAX_PITCH 1.55334306f
#define LDK_EDITOR_CAMERA_NAVIGATION_SPEED 0.8f
#define LDK_EDITOR_CAMERA_FREE_LOOK_SENSITIVITY 0.003f
#define LDK_EDITOR_SCENE_PICK_DISTANCE_EPSILON 0.0001f

static bool s_editor_scene_view_drop_block_pick;

static bool s_editor_scene_view_ray_get(
    LDKEditorContext *editor, LDKPoint cursor, LDKRay *out_ray);
static bool s_editor_camera_controller_initialize(
    LDKEditorContext *editor);

static bool s_editor_scene_view_path_is_mesh(const XFSPath *path)
{
  XSlice extension;

  if (!path)
  {
    return false;
  }

  extension = x_fs_path_extension_as_slice(path);
  return x_slice_eq_ci(extension, x_slice("mesh"));
}

static bool s_editor_scene_view_asset_path(
    LDKEditorContext *editor, const XFSPath *path, LDKAssetPath *out_path)
{
  XFSPath runtree = {0};
  XFSPath relative = {0};

  if (!editor || !editor->project.loaded || !path || !out_path)
  {
    return false;
  }

  x_fs_path_set(&runtree, editor->project.run_root_path.buf);
  x_fs_path_normalize(&runtree);

  if (!x_fs_path_common_prefix(
          x_fs_path_cstr(&runtree), x_fs_path_cstr(path), &relative))
  {
    return false;
  }

  for (size_t i = 0; relative.buf[i]; ++i)
  {
    if (relative.buf[i] == '\\')
    {
      relative.buf[i] = '/';
    }
  }

  return ldk_asset_path_set(out_path, relative.buf);
}

static void s_editor_scene_view_entities_destroy(
    LDKEntity *entities, u32 count)
{
  if (!entities)
  {
    return;
  }

  for (u32 i = count; i-- > 0;)
  {
    if (!x_handle_is_null(entities[i]))
    {
      ldk_ecs_entity_destroy(entities[i]);
    }
  }
}

static bool s_editor_scene_view_mesh_instantiate(
    LDKEditorContext *editor, const LDKAssetPath *path, Vec3 drop_position)
{
  LDKAssetManager *assets;
  LDKMeshAssetResult result = {0};
  LDKAssetMesh asset;
  LDKEntity *entities = NULL;
  LDKEntity selected = x_handle_null();
  u32 mesh_count;
  u32 node_count;
  bool ok = false;

  if (!editor || !path || !editor->project.loaded ||
      editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      editor->current_scene_path.length == 0)
  {
    ldki_editor_log_error(
        editor, "Open a scene before adding a mesh asset.");
    return false;
  }

  assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  if (!assets)
  {
    ldki_editor_log_error(editor, "Asset manager is not available.");
    return false;
  }

  asset = ldk_asset_manager_mesh_load_shared(
      assets, path->buf, &result);
  if (x_handle_is_null(asset.h))
  {
    ldki_editor_log_error(editor,
        result.error[0] ? result.error : "Failed to load mesh asset.");
    return false;
  }

  mesh_count = ldk_asset_manager_mesh_count(assets, asset);
  node_count = ldk_asset_manager_mesh_node_count(assets, asset);
  if (!mesh_count || !node_count)
  {
    ldki_editor_log_error(
        editor, "Mesh asset contains no authored hierarchy.");
    return false;
  }

  entities = calloc(node_count, sizeof(*entities));
  if (!entities)
  {
    ldki_editor_log_error(editor, "Failed to allocate mesh hierarchy.");
    return false;
  }

  for (u32 i = 0; i < node_count; ++i)
  {
    entities[i] = x_handle_null();
  }

  for (u32 i = 0; i < node_count; ++i)
  {
    const LDKMeshNode *node =
        ldk_asset_manager_mesh_node_at(assets, asset, i);
    LDKMeshSource *mesh_source;
    Vec3 local_position;

    if (!node || node->parent_index < LDK_MESH_NODE_NONE ||
        node->parent_index >= (i32)i ||
        node->mesh_index < LDK_MESH_INDEX_NONE ||
        node->mesh_index >= (i32)mesh_count)
    {
      ldki_editor_log_error(editor, "Mesh asset hierarchy is invalid.");
      goto cleanup;
    }

    entities[i] = ldk_ecs_entity_create();
    if (x_handle_is_null(entities[i]))
    {
      ldki_editor_log_error(editor, "Failed to create mesh node entity.");
      goto cleanup;
    }

    if (node->name[0] && !ldk_ecs_entity_name_set(entities[i], node->name))
    {
      ldki_editor_log_error(editor, "Failed to name mesh node entity.");
      goto cleanup;
    }

    local_position = node->local_position;
    if (node->parent_index == LDK_MESH_NODE_NONE)
    {
      local_position = vec3_add(local_position, drop_position);
      if (x_handle_is_null(selected))
      {
        selected = entities[i];
      }
    }

    if (!ldk_transform_set_local_position(entities[i], local_position) ||
        !ldk_transform_set_local_rotation(
            entities[i], node->local_rotation) ||
        !ldk_transform_set_local_scale(entities[i], node->local_scale))
    {
      ldki_editor_log_error(editor, "Failed to set mesh node transform.");
      goto cleanup;
    }

    if (node->mesh_index == LDK_MESH_INDEX_NONE)
    {
      continue;
    }

    mesh_source = ldk_ecs_component_add(
        entities[i], LDK_COMPONENT_TYPE_MESH_SOURCE, NULL);
    if (!mesh_source || !ldk_mesh_source_set_data(mesh_source, asset) ||
        !ldk_mesh_source_set_mesh_index(
            mesh_source, assets, (u32)node->mesh_index))
    {
      ldki_editor_log_error(editor, "Failed to create mesh source.");
      goto cleanup;
    }
  }

  /* ldk_transform_set_parent inserts at the head of the child list. Walking
   * nodes backwards preserves the authored sibling order. */
  for (u32 i = node_count; i-- > 0;)
  {
    const LDKMeshNode *node =
        ldk_asset_manager_mesh_node_at(assets, asset, i);

    if (!node)
    {
      ldki_editor_log_error(editor, "Mesh asset hierarchy is invalid.");
      goto cleanup;
    }

    if (node->parent_index != LDK_MESH_NODE_NONE &&
        !ldk_transform_set_parent(
            entities[i], entities[(u32)node->parent_index]))
    {
      ldki_editor_log_error(editor, "Failed to parent mesh node entity.");
      goto cleanup;
    }
  }

  for (u32 i = 0; i < node_count; ++i)
  {
    const LDKMeshNode *node =
        ldk_asset_manager_mesh_node_at(assets, asset, i);

    if (node && node->parent_index == LDK_MESH_NODE_NONE &&
        !ldk_scenegraph_update_entity(entities[i]))
    {
      ldki_editor_log_error(editor, "Failed to update mesh hierarchy.");
      goto cleanup;
    }
  }

  editor->selected_entity = selected;
  editor->selected_system_id = 0;
  ok = true;

cleanup:
  if (!ok)
  {
    s_editor_scene_view_entities_destroy(entities, node_count);
  }
  free(entities);
  return ok;
}

static bool s_editor_scene_view_mesh_drop(
    LDKEditorContext *editor, LDKPoint cursor)
{
  XSmallstr payload = {0};
  XFSPath path = {0};
  LDKRay ray;
  LDKRaycastHit hit;
  u32 type = 0;

  if (!editor ||
      !ldk_ui_drag_n_drop_payload_get_and_remove(&type, &payload) ||
      type != LDK_EDITOR_DRAG_N_DROP_PAYLOAD_FILE_PATH)
  {
    return false;
  }

  x_fs_path_set(&path, payload.buf);
  x_fs_path_normalize(&path);
  if (!s_editor_scene_view_path_is_mesh(&path))
  {
    return false;
  }

  if (!x_fs_path_is_file(&path))
  {
    ldki_editor_log_error(editor, "Dropped mesh file does not exist.");
    return true;
  }

  LDKAssetPath asset_path;
  if (!s_editor_scene_view_asset_path(editor, &path, &asset_path))
  {
    ldki_editor_log_error(editor,
        "Dropped mesh file must be inside the project runtree.");
    return true;
  }

  if (!s_editor_scene_view_ray_get(editor, cursor, &ray) ||
      !ldk_raycast_plane(ray, vec3_make(0.0f, 0.0f, 0.0f),
          vec3_make(0.0f, 1.0f, 0.0f), &hit))
  {
    ldki_editor_log_error(editor, "Could not resolve mesh drop position.");
    return true;
  }

  (void)s_editor_scene_view_mesh_instantiate(
      editor, &asset_path, hit.position);
  return true;
}

static bool s_editor_camera_rect_contains(
    LDKUIRect const *rect, LDKPoint point)
{
  return rect != NULL && (float)point.x >= rect->x &&
         (float)point.y >= rect->y &&
         (float)point.x < rect->x + rect->w &&
         (float)point.y < rect->y + rect->h;
}

static bool s_editor_scene_view_ray_get(
    LDKEditorContext *editor, LDKPoint cursor, LDKRay *out_ray)
{
  LDKUIRect const *rect;
  Mat4 view;
  Mat4 projection;
  Mat4 inverse_view_projection;
  Vec3 near_position;
  Vec3 far_position;
  u32 view_width;
  u32 view_height;
  float aspect;
  float ndc_x;
  float ndc_y;
  bool inverse_ok;

  if (editor == NULL || editor->renderer == NULL || out_ray == NULL ||
      !ldk_renderer_view_extent_get(
          editor->renderer, editor->scene_view, &view_width, &view_height))
  {
    return false;
  }

  rect = &editor->gizmo.scene_view_rect;
  if (rect->w <= 0.0f || rect->h <= 0.0f ||
      !s_editor_camera_rect_contains(rect, cursor))
  {
    return false;
  }

  aspect = (float)view_width / (float)view_height;
  if (!ldk_camera_get_view_matrix(editor->editor_camera, &view) ||
      !ldk_camera_get_projection_matrix(
          editor->editor_camera, aspect, &projection))
  {
    return false;
  }

  inverse_view_projection =
      mat4_inverse_full(mat4_mul(projection, view), &inverse_ok);
  if (!inverse_ok)
  {
    return false;
  }

  // UI coordinates grow downward while NDC grows upward. Keep this mapping
  // symmetrical with the gizmo's world-to-scene projection.
  ndc_x = (((float)cursor.x - rect->x) / rect->w) * 2.0f - 1.0f;
  ndc_y = 1.0f - (((float)cursor.y - rect->y) / rect->h) * 2.0f;
  near_position = mat4_mul_point(
      inverse_view_projection, vec3_make(ndc_x, ndc_y, -1.0f));
  far_position = mat4_mul_point(
      inverse_view_projection, vec3_make(ndc_x, ndc_y, 1.0f));

  return ldk_ray_make(
      near_position, vec3_sub(far_position, near_position), out_ray);
}

void ldki_editor_scene_view_pick(
    LDKEditorContext *editor, LDKPoint cursor)
{
  LDKECS *ecs;
  LDKAssetManager *asset_manager;
  XArray *mesh_sources;
  XArray *mesh_owners;
  LDKRay ray;
  LDKEntity picked_entity = x_handle_null();
  u32 picked_instance = 0;
  bool picked_is_instance = false;
  float nearest_distance = FLT_MAX;
  u32 mesh_count;

  if (s_editor_scene_view_drop_block_pick)
  {
    return;
  }

  if (editor == NULL || editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_PAN ||
      editor->camera_controller.pan_block_pick ||
      !s_editor_scene_view_ray_get(editor, cursor, &ray))
  {
    return;
  }

  ecs = ldk_module_get(LDK_MODULE_ECS);
  asset_manager = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  if (ecs == NULL || asset_manager == NULL)
  {
    return;
  }

  /*
   * Test explicit instances first. If an entity happens to contain both a
   * regular MeshSource and an InstancedMeshSource at the same transform,
   * the instance is the more specific editor selection target.
   */
  const u32 mesh_types[] = {
      LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE,
      LDK_COMPONENT_TYPE_MESH_SOURCE};

  for (u32 type_index = 0; type_index < 2; ++type_index)
  {
    bool is_instanced_type =
        mesh_types[type_index] ==
        LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE;

    mesh_sources = ldk_component_store_get(
        &ecs->component, mesh_types[type_index]);
    mesh_owners = ldk_component_owners_get(
        &ecs->component, mesh_types[type_index]);

    if (mesh_sources == NULL || mesh_owners == NULL)
    {
      continue;
    }

    mesh_count = x_array_count(mesh_sources);
    if (x_array_count(mesh_owners) < mesh_count)
    {
      mesh_count = x_array_count(mesh_owners);
    }

    for (u32 i = 0; i < mesh_count; ++i)
    {
      const void *component = x_array_get(mesh_sources, i);
      const LDKInstancedMeshSource *instances =
          is_instanced_type ? component : NULL;
      const LDKMeshSource *mesh_source =
          instances ? &instances->source : component;
      const LDKEntity *entity = x_array_get(mesh_owners, i);
      const LDKMeshData *mesh_data;
      LDKRaycastHit hit;
      Mat4 world;

      if (mesh_source == NULL || entity == NULL ||
          !ldk_entity_is_alive(&ecs->entity, *entity) ||
          ldk_entity_internal_flags_has(
              &ecs->entity, *entity, LDK_ENTITY_INTERNAL_EDITOR) ||
          ldk_entity_component_flags_has(&ecs->entity, *entity,
              mesh_types[type_index],
              LDK_COMPONENT_INSTANCE_FLAG_HIDE_IN_EDITOR) ||
          !ldk_transform_get_world_matrix(*entity, &world))
      {
        continue;
      }

      mesh_data = ldk_asset_manager_mesh_data_at(
          asset_manager, mesh_source->source_asset,
          mesh_source->mesh_index);
      if (mesh_data == NULL)
      {
        continue;
      }

      u32 count = instances ? instances->instance_count : 1u;
      if (instances != NULL && count != 0 && instances->instances == NULL)
      {
        continue;
      }

      for (u32 instance = 0; instance < count; ++instance)
      {
        Mat4 instance_world = instances != NULL
            ? mat4_mul(world, instances->instances[instance])
            : world;

        if (!ldk_raycast_mesh_transformed(
                ray, mesh_data, instance_world, &hit))
        {
          continue;
        }

        if (hit.distance < nearest_distance)
        {
          nearest_distance = hit.distance;
          picked_entity = *entity;
          picked_is_instance = instances != NULL;
          picked_instance = instance;
        }
      }
    }
  }

  editor->selected_entity = picked_entity;

  if (picked_is_instance)
  {
    editor->selected_instance_entity = picked_entity;
    editor->selected_instance = picked_instance;
  }
  else
  {
    editor->selected_instance_entity = x_handle_null();
    editor->selected_instance = 0;
  }
}

typedef struct LDKEditorSceneBounds
{
  Vec3 min;
  Vec3 max;
  bool valid;
} LDKEditorSceneBounds;

static void s_editor_scene_bounds_add_point(
    LDKEditorSceneBounds *bounds, Vec3 point)
{
  if (bounds == NULL)
  {
    return;
  }

  if (!bounds->valid)
  {
    bounds->min = point;
    bounds->max = point;
    bounds->valid = true;
    return;
  }

  bounds->min.x = float_min(bounds->min.x, point.x);
  bounds->min.y = float_min(bounds->min.y, point.y);
  bounds->min.z = float_min(bounds->min.z, point.z);
  bounds->max.x = float_max(bounds->max.x, point.x);
  bounds->max.y = float_max(bounds->max.y, point.y);
  bounds->max.z = float_max(bounds->max.z, point.z);
}

static bool s_editor_mesh_bounds_get(LDKAssetManager *assets,
    const LDKMeshSource *source, LDKEditorSceneBounds *out_bounds)
{
  const LDKMeshData *mesh;

  if (assets == NULL || source == NULL || out_bounds == NULL)
  {
    return false;
  }

  memset(out_bounds, 0, sizeof(*out_bounds));
  mesh = ldk_asset_manager_mesh_data_at(
      assets, source->source_asset, source->mesh_index);
  if (mesh == NULL || mesh->vertices == NULL || mesh->vertex_count == 0)
  {
    return false;
  }

  for (u32 i = 0; i < mesh->vertex_count; ++i)
  {
    s_editor_scene_bounds_add_point(out_bounds, mesh->vertices[i].position);
  }

  return out_bounds->valid;
}

static void s_editor_scene_bounds_add_transformed_box(
    LDKEditorSceneBounds *bounds, const LDKEditorSceneBounds *local_bounds,
    Mat4 world)
{
  Vec3 min;
  Vec3 max;

  if (bounds == NULL || local_bounds == NULL || !local_bounds->valid)
  {
    return;
  }

  min = local_bounds->min;
  max = local_bounds->max;
  for (u32 i = 0; i < 8; ++i)
  {
    Vec3 corner = vec3_make((i & 1u) ? max.x : min.x,
        (i & 2u) ? max.y : min.y, (i & 4u) ? max.z : min.z);
    s_editor_scene_bounds_add_point(bounds, mat4_mul_point(world, corner));
  }
}

static bool s_editor_scene_bounds_add_entity_recursive(LDKECS *ecs,
    LDKAssetManager *assets, LDKEntity entity, LDKEditorSceneBounds *bounds)
{
  const LDKTransform *transform;
  const LDKMeshSource *mesh_source;
  const LDKInstancedMeshSource *instanced_source;
  LDKEntity child;

  if (ecs == NULL || assets == NULL || bounds == NULL ||
      !ldk_entity_is_alive(&ecs->entity, entity))
  {
    return false;
  }

  transform = ldk_entity_transform_get_const(
      &ecs->entity, &ecs->component, entity);
  if (transform == NULL)
  {
    return false;
  }

  mesh_source = ldk_ecs_component_get_const(
      entity, LDK_COMPONENT_TYPE_MESH_SOURCE);
  if (mesh_source != NULL)
  {
    LDKEditorSceneBounds local_bounds;

    if (s_editor_mesh_bounds_get(assets, mesh_source, &local_bounds))
    {
      s_editor_scene_bounds_add_transformed_box(
          bounds, &local_bounds, transform->world_matrix);
    }
  }

  instanced_source = ldk_ecs_component_get_const(
      entity, LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE);
  if (instanced_source != NULL)
  {
    LDKEditorSceneBounds local_bounds;

    if (s_editor_mesh_bounds_get(
            assets, &instanced_source->source, &local_bounds))
    {
      for (u32 i = 0; i < instanced_source->instance_count; ++i)
      {
        Mat4 world = mat4_mul(
            transform->world_matrix, instanced_source->instances[i]);
        s_editor_scene_bounds_add_transformed_box(
            bounds, &local_bounds, world);
      }
    }
  }

  child = transform->first_child;
  while (!x_handle_is_null(child))
  {
    const LDKTransform *child_transform;
    LDKEntity next_child;

    child_transform = ldk_entity_transform_get_const(
        &ecs->entity, &ecs->component, child);
    if (child_transform == NULL)
    {
      return false;
    }

    next_child = child_transform->next_sibling;
    if (!s_editor_scene_bounds_add_entity_recursive(
            ecs, assets, child, bounds))
    {
      return false;
    }
    child = next_child;
  }

  return true;
}

static bool s_editor_camera_controller_ensure(LDKEditorContext *editor)
{
  LDKEditorCameraControllerState *controller;

  if (editor == NULL || x_handle_is_null(editor->editor_camera))
  {
    return false;
  }

  controller = &editor->camera_controller;
  if (controller->initialized &&
      ldki_editor_entity_equal(controller->entity, editor->editor_camera))
  {
    return true;
  }

  return s_editor_camera_controller_initialize(editor);
}

static Vec3 s_editor_camera_offset(
    LDKEditorCameraControllerState const *controller)
{
  float horizontal = controller->distance * cosf(controller->pitch);

  return vec3_make(
      horizontal * sinf(controller->yaw),
      controller->distance * sinf(controller->pitch),
      horizontal * cosf(controller->yaw));
}

static bool s_editor_camera_controller_initialize(
    LDKEditorContext *editor)
{
  LDKEditorCameraControllerState *controller;
  Mat4 camera_world;
  Vec3 camera_position;
  Vec3 offset;

  if (editor == NULL ||
      !ldk_camera_get_world_matrix(editor->editor_camera, &camera_world))
  {
    return false;
  }

  controller = &editor->camera_controller;
  memset(controller, 0, sizeof(*controller));
  controller->entity = editor->editor_camera;
  controller->pivot = vec3_make(0.0f, 0.0f, 0.0f);

  camera_position = vec3_make(
      camera_world.m[12], camera_world.m[13], camera_world.m[14]);
  offset = vec3_sub(camera_position, controller->pivot);
  controller->distance = vec3_len(offset);
  if (controller->distance <= LDK_EDITOR_CAMERA_MIN_DISTANCE)
  {
    controller->distance = 10.0f;
    offset = vec3_make(0.0f, 0.0f, controller->distance);
  }

  controller->yaw = atan2f(offset.x, offset.z);
  controller->pitch = asinf(float_clamp(
      offset.y / controller->distance, -1.0f, 1.0f));
  controller->initialized = true;
  return true;
}

static bool s_editor_camera_apply(LDKEditorContext *editor)
{
  LDKEditorCameraControllerState *controller;
  Vec3 position;

  if (editor == NULL)
  {
    return false;
  }

  controller = &editor->camera_controller;
  position = vec3_add(
      controller->pivot, s_editor_camera_offset(controller));

  return ldk_transform_set_local_position(
             editor->editor_camera, position) &&
         ldk_camera_look_at(editor->editor_camera, controller->pivot) &&
         ldk_scenegraph_update_entity(editor->editor_camera);
}

bool ldki_editor_camera_focus_selected(LDKEditorContext *editor)
{
  LDKECS *ecs;
  LDKAssetManager *assets;
  LDKEditorCameraControllerState *controller;
  LDKEditorSceneBounds bounds = {0};
  const LDKTransform *selected_transform;
  LDKCamera *camera;
  LDKEntity selected;
  Vec3 center;
  Vec3 half_extents;
  float radius;
  float framed_radius;
  float aspect;
  float min_distance;
  float max_distance;
  
  if (editor == NULL || !s_editor_camera_controller_ensure(editor))
  {
    return false;
  }

  ecs = ldk_module_get(LDK_MODULE_ECS);
  assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  if (ecs == NULL || assets == NULL ||
      !ldki_editor_selected_entity_get(editor, ecs, &selected) ||
      ldk_entity_internal_flags_has(
          &ecs->entity, selected, LDK_ENTITY_INTERNAL_EDITOR))
  {
    return false;
  }

  if (!ldk_scenegraph_update_entity(selected) ||
      !s_editor_scene_bounds_add_entity_recursive(
          ecs, assets, selected, &bounds))
  {
    return false;
  }

  selected_transform = ldk_entity_transform_get_const(
      &ecs->entity, &ecs->component, selected);
  if (selected_transform == NULL)
  {
    return false;
  }

  if (!bounds.valid)
  {
    center = vec3_make(selected_transform->world_matrix.m[12],
        selected_transform->world_matrix.m[13],
        selected_transform->world_matrix.m[14]);
    radius = 0.5f;
  }
  else
  {
    center = vec3_mul(vec3_add(bounds.min, bounds.max), 0.5f);
    half_extents = vec3_mul(vec3_sub(bounds.max, bounds.min), 0.5f);
    radius = float_max(vec3_len(half_extents), 0.05f);
  }

  camera = ldk_ecs_component_get(
      editor->editor_camera, LDK_COMPONENT_TYPE_CAMERA);
  if (camera == NULL)
  {
    return false;
  }

  if (editor->gizmo.scene_view_rect.w > 0.0f &&
      editor->gizmo.scene_view_rect.h > 0.0f)
  {
    aspect = editor->gizmo.scene_view_rect.w /
             editor->gizmo.scene_view_rect.h;
  }
  else if (editor->renderer != NULL && editor->renderer->game_width > 0 &&
           editor->renderer->game_height > 0)
  {
    aspect = (float)editor->renderer->game_width /
             (float)editor->renderer->game_height;
  }
  else
  {
    aspect = 1.0f;
  }

  controller = &editor->camera_controller;
  controller->pivot = center;
  framed_radius = radius * 1.15f;
  min_distance = float_max(
      LDK_EDITOR_CAMERA_MIN_DISTANCE, camera->near_plane + framed_radius);
  max_distance = float_min(
      LDK_EDITOR_CAMERA_MAX_DISTANCE, camera->far_plane - framed_radius);

  if (camera->projection == LDK_CAMERA_PROJECTION_ORTHOGRAPHIC)
  {
    float aspect_scale = float_min(aspect, 1.0f);
    float height;

    if (aspect_scale <= 0.0f)
    {
      aspect_scale = 1.0f;
    }

    height = (2.0f * framed_radius) / aspect_scale;
    camera->orthographic_height = float_clamp(height,
        LDK_EDITOR_CAMERA_MIN_DISTANCE, LDK_EDITOR_CAMERA_MAX_DISTANCE);

    if (max_distance >= min_distance)
    {
      controller->distance = float_clamp(
          controller->distance, min_distance, max_distance);
    }
    else
    {
      controller->distance = float_max(controller->distance, min_distance);
    }
  }
  else
  {
    float half_vertical_fov = camera->fov_y * 0.5f;
    float half_horizontal_fov =
        atanf(tanf(half_vertical_fov) * aspect);
    float half_fov = float_min(half_vertical_fov, half_horizontal_fov);
    float distance;

    if (half_fov <= 0.001f)
    {
      return false;
    }

    distance = framed_radius / sinf(half_fov);
    if (max_distance >= min_distance)
    {
      controller->distance = float_clamp(
          distance, min_distance, max_distance);
    }
    else
    {
      controller->distance = float_clamp(distance,
          LDK_EDITOR_CAMERA_MIN_DISTANCE,
          LDK_EDITOR_CAMERA_MAX_DISTANCE);
    }
  }

  return s_editor_camera_apply(editor);
}

bool ldki_editor_camera_projection_toggle(LDKEditorContext *editor)
{
  LDKEditorCameraControllerState *controller;
  LDKCamera *camera;
  float tangent;

  if (editor == NULL || !s_editor_camera_controller_ensure(editor))
  {
    return false;
  }

  camera = ldk_ecs_component_get(
      editor->editor_camera, LDK_COMPONENT_TYPE_CAMERA);
  if (camera == NULL)
  {
    return false;
  }

  controller = &editor->camera_controller;
  tangent = tanf(camera->fov_y * 0.5f);
  if (tangent <= 0.0f)
  {
    return false;
  }

  if (camera->projection == LDK_CAMERA_PROJECTION_PERSPECTIVE)
  {
    camera->orthographic_height = float_clamp(
        2.0f * controller->distance * tangent,
        LDK_EDITOR_CAMERA_MIN_DISTANCE, LDK_EDITOR_CAMERA_MAX_DISTANCE);
    camera->projection = LDK_CAMERA_PROJECTION_ORTHOGRAPHIC;
    return true;
  }

  controller->distance = float_clamp(
      camera->orthographic_height / (2.0f * tangent),
      LDK_EDITOR_CAMERA_MIN_DISTANCE, LDK_EDITOR_CAMERA_MAX_DISTANCE);
  camera->projection = LDK_CAMERA_PROJECTION_PERSPECTIVE;
  return s_editor_camera_apply(editor);
}

bool ldki_editor_selected_align_with_view(LDKEditorContext *editor)
{
  LDKECS *ecs;
  const LDKTransform *selected_transform;
  LDKEntity selected;
  Mat4 camera_world;
  Vec3 camera_position;
  Quat camera_rotation;
  Vec3 local_position;
  Quat local_rotation;

  if (editor == NULL || editor->editor_state != LDK_EDITOR_STATE_STOPED)
  {
    return false;
  }

  ecs = ldk_module_get(LDK_MODULE_ECS);
  if (ecs == NULL ||
      !ldki_editor_selected_entity_get(editor, ecs, &selected) ||
      ldk_entity_internal_flags_has(
          &ecs->entity, selected, LDK_ENTITY_INTERNAL_EDITOR) ||
      !ldk_camera_get_world_matrix(editor->editor_camera, &camera_world))
  {
    return false;
  }

  selected_transform = ldk_entity_transform_get_const(
      &ecs->entity, &ecs->component, selected);
  if (selected_transform == NULL)
  {
    return false;
  }

  mat4_decompose(camera_world, &camera_position, &camera_rotation, NULL);
  local_position = camera_position;
  local_rotation = camera_rotation;

  if (!x_handle_is_null(selected_transform->parent))
  {
    Mat4 parent_world;
    Mat4 parent_inverse;
    Quat parent_rotation;

    if (!ldk_transform_get_world_matrix(
            selected_transform->parent, &parent_world))
    {
      return false;
    }

    parent_inverse = mat4_inverse_affine(parent_world);
    local_position = mat4_mul_point(parent_inverse, camera_position);
    mat4_decompose(parent_world, NULL, &parent_rotation, NULL);
    local_rotation = quat_mul(
        quat_unit_inverse(parent_rotation), camera_rotation);
  }

  return ldk_transform_set_local_position(selected, local_position) &&
         ldk_transform_set_local_rotation(selected, local_rotation) &&
         ldk_scenegraph_update_entity(selected);
}

static bool s_editor_camera_pan(LDKEditorContext *editor,
    LDKCamera const *camera, float cursor_x, float cursor_y)
{
  LDKEditorCameraControllerState *controller;
  Mat4 camera_world;
  Vec3 right;
  Vec3 up;
  Vec3 movement;
  float units_per_pixel;

  if (editor == NULL || camera == NULL ||
      editor->gizmo.scene_view_rect.h <= 0.0f ||
      !ldk_camera_get_world_matrix(editor->editor_camera, &camera_world))
  {
    return false;
  }

  controller = &editor->camera_controller;
  if (camera->projection == LDK_CAMERA_PROJECTION_ORTHOGRAPHIC)
  {
    units_per_pixel = camera->orthographic_height /
                      editor->gizmo.scene_view_rect.h;
  }
  else
  {
    units_per_pixel =
        2.0f * controller->distance * tanf(camera->fov_y * 0.5f) /
        editor->gizmo.scene_view_rect.h;
  }

  right = vec3_make(
      camera_world.m[0], camera_world.m[1], camera_world.m[2]);
  up = vec3_make(
      camera_world.m[4], camera_world.m[5], camera_world.m[6]);
  movement = vec3_add(
      vec3_mul(right, -cursor_x * units_per_pixel),
      vec3_mul(up, cursor_y * units_per_pixel));
  controller->pivot = vec3_add(controller->pivot, movement);
  return true;
}

bool ldki_editor_camera_navigation_has_focus(LDKEditorContext *editor)
{
  return editor != NULL && editor->gizmo.scene_view_visible &&
         !editor->game_only_active &&
         ldki_editor_window_is_focused(editor, LDK_EDITOR_WINDOW_SCENE) &&
         !(editor->ui.input_box_id != 0 &&
             editor->ui.focused_id == editor->ui.input_box_id) &&
         (!editor->ui.open_popups ||
             x_array_ldk_ui_id_is_empty(editor->ui.open_popups));
}

void ldki_editor_camera_navigation_stop(LDKEditorContext *editor)
{
  if (editor->camera_navigation_captured)
  {
    ldk_os_mouse_capture_end();
    editor->camera_navigation_captured = false;
  }
  editor->camera_navigation_enabled = false;
}

static bool s_editor_camera_navigate(LDKEditorContext *editor,
    const LDKCamera *camera, LDKKeyboardState *keyboard, float delta_time)
{
  LDKEditorCameraControllerState *controller = &editor->camera_controller;
  LDKPoint delta = {0};
  float forward;
  float strafe;
  bool changed = false;

  if (!editor->camera_navigation_captured)
  {
    LDKUIRect rect = editor->gizmo.scene_view_rect;
    float scale = editor->ui_frame_scale;
    LDKPoint center = {(i32)((rect.x + rect.w * 0.5f) * scale),
        (i32)((rect.y + rect.h * 0.5f) * scale)};
    if (!ldk_os_mouse_capture_begin(editor->window, center))
    {
      ldki_editor_camera_navigation_stop(editor);
      return false;
    }
    editor->camera_navigation_captured = true;
    controller->orbiting = false;
    controller->panning = false;
  }
  else if (!ldk_os_mouse_capture_delta(&delta))
  {
    ldki_editor_camera_navigation_stop(editor);
    return false;
  }

  if (delta.x != 0 || delta.y != 0)
  {
    Vec3 position = vec3_add(
        controller->pivot, s_editor_camera_offset(controller));
    controller->yaw -= (float)delta.x *
        LDK_EDITOR_CAMERA_FREE_LOOK_SENSITIVITY;
    controller->pitch = float_clamp(controller->pitch + (float)delta.y *
        LDK_EDITOR_CAMERA_FREE_LOOK_SENSITIVITY,
        -LDK_EDITOR_CAMERA_MAX_PITCH, LDK_EDITOR_CAMERA_MAX_PITCH);
    controller->pivot = vec3_sub(position, s_editor_camera_offset(controller));
    changed = true;
  }

  if (delta_time <= 0.0f ||
      ldk_os_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_CONTROL) ||
      ldk_os_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_ALT))
  {
    return changed;
  }

  forward = (float)ldk_os_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_W) -
            (float)ldk_os_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_S);
  strafe = (float)ldk_os_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_D) -
           (float)ldk_os_keyboard_key_is_pressed(keyboard, LDK_KEYCODE_A);

  if (forward != 0.0f || strafe != 0.0f)
  {
    float scale = camera->projection == LDK_CAMERA_PROJECTION_ORTHOGRAPHIC
                      ? camera->orthographic_height : controller->distance;
    float speed = float_max(scale, 0.1f) *
                  LDK_EDITOR_CAMERA_NAVIGATION_SPEED;
    float yaw_sin = sinf(controller->yaw);
    float yaw_cos = cosf(controller->yaw);
    float pitch_sin = sinf(controller->pitch);
    float pitch_cos = cosf(controller->pitch);
    Vec3 movement = vec3_make(
        strafe * yaw_cos - forward * yaw_sin * pitch_cos,
        -forward * pitch_sin,
        -strafe * yaw_sin - forward * yaw_cos * pitch_cos);
    float length = vec3_len(movement);
    controller->pivot = vec3_add(controller->pivot,
        vec3_mul(movement, speed * delta_time / length));
    changed = true;
  }
  return changed;
}

void ldki_editor_camera_update(LDKEditorContext *editor, float delta_time)
{
  LDKEditorCameraControllerState *controller;
  LDKMouseState mouse;
  LDKKeyboardState keyboard;
  LDKCamera *camera;
  LDKPoint cursor;
  bool inside;
  bool orbit_pressed;
  bool pan_pressed;
  bool pan_modifier;
  bool changed = false;
  float cursor_x;
  float cursor_y;

  if (editor == NULL)
    return;

  s_editor_scene_view_drop_block_pick = false;
  // Keep the release frame blocked so a pan cannot select an object/icon.
  editor->camera_controller.pan_block_pick =
      editor->camera_controller.panning &&
      editor->camera_controller.pan_with_left;
  ldki_editor_mouse_state_get(editor, &mouse);
  ldk_os_keyboard_state_get(&keyboard);
  pan_modifier = ldk_os_keyboard_key_is_pressed(
      &keyboard, LDK_KEYCODE_LEFT_CONTROL);

  if (editor->camera_navigation_enabled &&
      (!ldki_editor_camera_navigation_has_focus(editor) ||
          editor->gizmo.dragging || editor->terrain_editor.stroke_active))
  {
    ldki_editor_camera_navigation_stop(editor);
  }
  if (!editor->camera_navigation_enabled && editor->camera_navigation_captured)
  {
    ldki_editor_camera_navigation_stop(editor);
  }

  if (!editor->gizmo.scene_view_visible ||
      x_handle_is_null(editor->editor_camera))
  {
    return;
  }

  controller = &editor->camera_controller;
  if (!controller->initialized ||
      !ldki_editor_entity_equal(controller->entity, editor->editor_camera))
  {
    if (!s_editor_camera_controller_initialize(editor))
    {
      return;
    }
  }

  camera = (LDKCamera *)ldk_ecs_component_get(
      editor->editor_camera, LDK_COMPONENT_TYPE_CAMERA);
  if (camera == NULL)
  {
    return;
  }

  if (editor->camera_navigation_enabled)
  {
    if (s_editor_camera_navigate(editor, camera, &keyboard, delta_time))
    {
      s_editor_camera_apply(editor);
    }
    controller->pan_block_pick = true;
    return;
  }

  cursor = ldk_os_mouse_cursor(&mouse);
  inside = s_editor_camera_rect_contains(
      &editor->gizmo.scene_view_rect, cursor);

  if (editor->debug_view.id == 0 && !editor->gizmo.dragging && inside &&
      ldk_os_mouse_button_up(&mouse, LDK_MOUSE_BUTTON_LEFT) &&
      s_editor_scene_view_mesh_drop(editor, cursor))
  {
    s_editor_scene_view_drop_block_pick = true;
  }

  orbit_pressed = ldk_os_mouse_button_is_pressed(
      &mouse, LDK_MOUSE_BUTTON_RIGHT);
  pan_pressed = ldk_os_mouse_button_is_pressed(&mouse,
      controller->pan_with_left ? LDK_MOUSE_BUTTON_LEFT : LDK_MOUSE_BUTTON_MIDDLE);

  if (!orbit_pressed)
  {
    controller->orbiting = false;
  }
  if (!pan_pressed)
  {
    controller->panning = false;
  }

  if (!editor->gizmo.dragging && inside &&
      ldk_os_mouse_button_down(&mouse, LDK_MOUSE_BUTTON_RIGHT))
  {
    controller->orbiting = true;
    controller->panning = false;
    controller->last_cursor = cursor;
  }
  else if (!editor->gizmo.dragging && inside &&
      (ldk_os_mouse_button_down(&mouse, LDK_MOUSE_BUTTON_MIDDLE) ||
          ((editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_PAN || pan_modifier) &&
              ldk_os_mouse_button_down(&mouse, LDK_MOUSE_BUTTON_LEFT))))
  {
    controller->pan_with_left =
        !ldk_os_mouse_button_down(&mouse, LDK_MOUSE_BUTTON_MIDDLE);
    controller->panning = true;
    controller->pan_block_pick = controller->pan_with_left;
    controller->orbiting = false;
    controller->last_cursor = cursor;
    pan_pressed = true;
  }

  cursor_x = (float)(cursor.x - controller->last_cursor.x);
  cursor_y = (float)(cursor.y - controller->last_cursor.y);
  if (controller->orbiting && orbit_pressed)
  {
    controller->yaw -= cursor_x * LDK_EDITOR_CAMERA_ORBIT_SENSITIVITY;
    controller->pitch += cursor_y * LDK_EDITOR_CAMERA_ORBIT_SENSITIVITY;
    controller->pitch = float_clamp(controller->pitch,
        -LDK_EDITOR_CAMERA_MAX_PITCH, LDK_EDITOR_CAMERA_MAX_PITCH);
    controller->last_cursor = cursor;
    changed = cursor_x != 0.0f || cursor_y != 0.0f;
  }
  else if (controller->panning && pan_pressed)
  {
    changed = s_editor_camera_pan(editor, camera, cursor_x, cursor_y) &&
              (cursor_x != 0.0f || cursor_y != 0.0f);
    controller->last_cursor = cursor;
  }

  if (!editor->gizmo.dragging && inside && mouse.wheel_delta != 0)
  {
    float wheel_steps = (float)mouse.wheel_delta / 120.0f;

    if (camera->projection == LDK_CAMERA_PROJECTION_ORTHOGRAPHIC)
    {
      camera->orthographic_height = float_clamp(
          camera->orthographic_height *
              powf(LDK_EDITOR_CAMERA_ZOOM_STEP, wheel_steps),
          LDK_EDITOR_CAMERA_MIN_DISTANCE,
          LDK_EDITOR_CAMERA_MAX_DISTANCE);
    }
    else
    {
      controller->distance = float_clamp(
          controller->distance *
              powf(LDK_EDITOR_CAMERA_ZOOM_STEP, wheel_steps),
          LDK_EDITOR_CAMERA_MIN_DISTANCE,
          LDK_EDITOR_CAMERA_MAX_DISTANCE);
    }
    changed = true;
  }

  if (changed)
  {
    s_editor_camera_apply(editor);
  }

}

static LDKRendererViewId s_editor_view_id_from_entity(LDKEntity entity)
{
  return ((u64)entity.version << 32u) | ((u64)entity.index + 1u);
}

static void s_editor_camera_settings_apply(
    const LDKEditorContext *editor, LDKCamera *camera)
{
  if (editor == NULL || camera == NULL)
  {
    return;
  }

  camera->fov_y = deg_to_rad(editor->editor_camera_fov);
  camera->near_plane = editor->editor_camera_near_clip;
  camera->far_plane = editor->editor_camera_far_clip;

  LDKCameraBackgroundMode background_mode = LDK_CAMERA_BACKGROUND_COLOR;
  u32 background_color = 0xABABABFFu;
  LDKAssetSkybox skybox_asset = ldk_asset_skybox_null();
  LDKComponentRegistry *registry = ldk_ecs_component_registry_get();

  if (registry != NULL)
  {
    XArray *cameras = ldk_component_store_get(
        registry, LDK_COMPONENT_TYPE_CAMERA);
    XArray *owners = ldk_component_owners_get(
        registry, LDK_COMPONENT_TYPE_CAMERA);

    if (cameras != NULL && owners != NULL)
    {
      for (u32 i = 0; i < x_array_count(cameras); ++i)
      {
        const LDKCamera *source = x_array_get(cameras, i);
        const LDKEntity *owner = x_array_get(owners, i);

        if (source == NULL || owner == NULL ||
            source->role != LDK_CAMERA_ROLE_MAIN || !source->enabled ||
            !ldk_ecs_component_is_enabled(*owner, LDK_COMPONENT_TYPE_CAMERA))
        {
          continue;
        }

        if (source->background_mode == LDK_CAMERA_BACKGROUND_SKYBOX)
        {
          background_mode = LDK_CAMERA_BACKGROUND_SKYBOX;
          background_color = source->background_color;
          skybox_asset = source->skybox_asset;
        }
        else if (source->background_mode == LDK_CAMERA_BACKGROUND_COLOR)
        {
          background_color = source->background_color;
        }

        break;
      }
    }
  }

  if (camera->skybox_asset.h.index != skybox_asset.h.index ||
      camera->skybox_asset.h.version != skybox_asset.h.version)
  {
    if (camera->renderer != NULL)
    {
      ldk_renderer_skybox_destroy(camera->renderer, camera->renderer_skybox);
    }

    camera->renderer_skybox = LDK_RESOURCE_SKYBOX_INVALID;
    camera->skybox_revision = 0;
  }

  camera->background_mode = background_mode;
  camera->background_color = background_color;
  camera->skybox_asset = skybox_asset;
}

bool ldki_editor_camera_ensure(LDKEditorContext *editor)
{
  LDKECS *ecs;
  LDKCamera *camera;
  LDKEntity entity;

  if (editor == NULL)
  {
    return false;
  }

  ecs = ldk_module_get(LDK_MODULE_ECS);
  if (ecs == NULL)
  {
    return false;
  }

  if (ldk_entity_is_alive(&ecs->entity, editor->editor_camera))
  {
    camera = (LDKCamera *)ldk_ecs_component_get(
        editor->editor_camera, LDK_COMPONENT_TYPE_CAMERA);

    if (camera != NULL && camera->role == LDK_CAMERA_ROLE_EDITOR)
    {
      s_editor_camera_settings_apply(editor, camera);
      editor->scene_view =
          s_editor_view_id_from_entity(editor->editor_camera);
      return true;
    }
  }

  editor->editor_camera = x_handle_null();
  editor->scene_view = LDK_RENDERER_VIEW_INVALID;

  entity = ldk_ecs_entity_create();
  if (x_handle_is_null(entity))
  {
    return false;
  }

  camera = (LDKCamera *)ldk_ecs_component_add(
      entity, LDK_COMPONENT_TYPE_CAMERA, NULL);
  if (camera == NULL)
  {
    ldk_ecs_entity_destroy(entity);
    return false;
  }

  camera->role = LDK_CAMERA_ROLE_EDITOR;
  camera->enabled = true;
  s_editor_camera_settings_apply(editor, camera);
  ldk_entity_internal_flags_add(
      &ecs->entity, entity, LDK_ENTITY_INTERNAL_EDITOR);
  ldk_transform_set_local_position(
      entity, vec3_make(8.0f, 8.0f, 8.0f));
  ldk_camera_look_at(entity, vec3_make(0.0f, 0.0f, 0.0f));

  if (!ldk_scenegraph_update_entity(entity))
  {
    ldk_ecs_entity_destroy(entity);
    return false;
  }

  editor->editor_camera = entity;
  editor->scene_view = s_editor_view_id_from_entity(entity);
  return true;
}
