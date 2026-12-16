/**
 * @file ldk_transform.c
 * @brief Transform component data and transform helper API.
 */

#include <component/ldk_transform.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>

static int s_entity_eq(LDKEntity a, LDKEntity b)
{
  return a.index == b.index && a.version == b.version;
}

static LDKTransform* s_transform_get_ptr(LDKEntity entity)
{
  return (LDKTransform*)ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_TRANSFORM);
}

static const LDKTransform* s_transform_get_ptr_const(LDKEntity entity)
{
  return (const LDKTransform*)ldk_ecs_component_get_const(entity, LDK_COMPONENT_TYPE_TRANSFORM);
}

static bool s_transform_mark_subtree_dirty(LDKEntity entity)
{
  LDKTransform* transform = s_transform_get_ptr(entity);

  if (!transform)
  {
    return false;
  }

  transform->flags |= LDK_TRANSFORM_FLAG_WORLD_DIRTY;

  LDKEntity child = transform->first_child;
  while (!x_handle_is_null(child))
  {
    const LDKTransform* child_transform = s_transform_get_ptr_const(child);

    if (!child_transform)
    {
      break;
    }

    LDKEntity next_child = child_transform->next_sibling;
    s_transform_mark_subtree_dirty(child);
    child = next_child;
  }

  return true;
}

static bool s_transform_is_ancestor(LDKEntity entity, LDKEntity possible_ancestor)
{
  LDKEntity current = entity;

  while (!x_handle_is_null(current))
  {
    const LDKTransform* transform = s_transform_get_ptr_const(current);

    if (!transform)
    {
      return false;
    }

    if (s_entity_eq(transform->parent, possible_ancestor))
    {
      return true;
    }

    current = transform->parent;
  }

  return false;
}

static bool s_transform_unlink_from_parent(LDKTransform* child)
{
  if (!child)
  {
    return false;
  }

  if (x_handle_is_null(child->parent))
  {
    child->prev_sibling = x_handle_null();
    child->next_sibling = x_handle_null();
    return true;
  }

  if (x_handle_is_null(child->prev_sibling))
  {
    LDKTransform* parent_transform = s_transform_get_ptr(child->parent);

    if (parent_transform)
    {
      parent_transform->first_child = child->next_sibling;
    }
  }
  else
  {
    LDKTransform* prev_transform = s_transform_get_ptr(child->prev_sibling);

    if (prev_transform)
    {
      prev_transform->next_sibling = child->next_sibling;
    }
  }

  if (!x_handle_is_null(child->next_sibling))
  {
    LDKTransform* next_transform = s_transform_get_ptr(child->next_sibling);

    if (next_transform)
    {
      next_transform->prev_sibling = child->prev_sibling;
    }
  }

  child->parent = x_handle_null();
  child->prev_sibling = x_handle_null();
  child->next_sibling = x_handle_null();
  return true;
}

static bool s_transform_orphan_children(LDKTransform* transform)
{
  if (!transform)
  {
    return false;
  }

  LDKEntity child = transform->first_child;
  transform->first_child = x_handle_null();

  while (!x_handle_is_null(child))
  {
    LDKTransform* child_transform = s_transform_get_ptr(child);

    if (!child_transform)
    {
      break;
    }

    LDKEntity next_child = child_transform->next_sibling;
    child_transform->parent = x_handle_null();
    child_transform->prev_sibling = x_handle_null();
    child_transform->next_sibling = x_handle_null();
    child_transform->flags |= LDK_TRANSFORM_FLAG_WORLD_DIRTY;
    s_transform_mark_subtree_dirty(child);
    child = next_child;
  }

  return true;
}

static bool s_transform_attach(LDKEntityRegistry* entity_registry, LDKComponentRegistry* component_registry,
    LDKEntity entity, void* component, u32 component_index, const void* initial_value, void* user)
{
  LDKTransform* transform = (LDKTransform*)component;

  (void)component_registry;
  (void)component_index;
  (void)user;

  if (!entity_registry || !transform)
  {
    return false;
  }

  if (!initial_value)
  {
    *transform = ldk_transform_make_default();
  }

  ldk_entity_internal_flags_add(entity_registry, entity, LDK_ENTITY_INTERNAL_HAS_TRANSFORM);
  return true;
}

static void s_transform_destroy(LDKEntityRegistry* entity_registry, LDKComponentRegistry* component_registry,
    LDKEntity entity, void* component, u32 component_index, void* user)
{
  LDKTransform* transform = (LDKTransform*)component;

  (void)component_registry;
  (void)component_index;
  (void)user;

  if (!entity_registry || !transform)
  {
    return;
  }

  s_transform_unlink_from_parent(transform);
  s_transform_orphan_children(transform);
  ldk_entity_internal_flags_remove(entity_registry, entity, LDK_ENTITY_INTERNAL_HAS_TRANSFORM);
}

LDKTransform ldk_transform_make_default(void)
{
  LDKTransform transform = {0};

  transform.local_position = vec3_make(0.0f, 0.0f, 0.0f);
  transform.local_rotation = quat_id();
  transform.local_scale = vec3_make(1.0f, 1.0f, 1.0f);
  transform.world_matrix = mat4_identity();
  transform.parent = x_handle_null();
  transform.first_child = x_handle_null();
  transform.next_sibling = x_handle_null();
  transform.prev_sibling = x_handle_null();
  transform.flags = LDK_TRANSFORM_FLAG_WORLD_DIRTY;
  return transform;
}

bool ldk_transform_set_local_position(LDKEntity entity, Vec3 position)
{
  LDKTransform* transform = s_transform_get_ptr(entity);

  LDK_ASSERT(transform);

  transform->local_position = position;
  return s_transform_mark_subtree_dirty(entity);
}

bool ldk_transform_set_local_rotation(LDKEntity entity, Quat rotation)
{
  LDKTransform* transform = s_transform_get_ptr(entity);

  if (!transform)
  {
    return false;
  }

  transform->local_rotation = rotation;
  return s_transform_mark_subtree_dirty(entity);
}

bool ldk_transform_set_local_scale(LDKEntity entity, Vec3 scale)
{
  LDKTransform* transform = s_transform_get_ptr(entity);

  if (!transform)
  {
    return false;
  }

  transform->local_scale = scale;
  return s_transform_mark_subtree_dirty(entity);
}

bool ldk_transform_get_local_position(LDKEntity entity, Vec3* out_position)
{
  if (!out_position)
  {
    return false;
  }

  const LDKTransform* transform = s_transform_get_ptr_const(entity);
  if (!transform)
  {
    return false;
  }

  *out_position = transform->local_position;
  return true;
}

bool ldk_transform_get_local_rotation(LDKEntity entity, Quat* out_rotation)
{
  if (!out_rotation)
  {
    return false;
  }

  const LDKTransform* transform = s_transform_get_ptr_const(entity);
  if (!transform)
  {
    return false;
  }

  *out_rotation = transform->local_rotation;
  return true;
}

bool ldk_transform_get_local_scale(LDKEntity entity, Vec3* out_scale)
{
  if (!out_scale)
  {
    return false;
  }

  const LDKTransform* transform = s_transform_get_ptr_const(entity);
  if (!transform)
  {
    return false;
  }

  *out_scale = transform->local_scale;
  return true;
}

bool ldk_transform_get_world_matrix(LDKEntity entity, Mat4* out_world_matrix)
{
  if (!out_world_matrix)
  {
    return false;
  }

  const LDKTransform* transform = s_transform_get_ptr_const(entity);
  if (!transform)
  {
    return false;
  }

  *out_world_matrix = transform->world_matrix;
  return true;
}

bool ldk_transform_get_world_position(LDKEntity entity, Vec3 *position)
{
  Mat4 world;
  if (!position || !ldk_scenegraph_update_entity(entity) ||
      !ldk_transform_get_world_matrix(entity, &world)) return false;
  *position = mat4_mul_point(world, (Vec3){0});
  return true;
}

bool ldk_transform_get_world_rotation(LDKEntity entity, Quat *rotation)
{
  if (!rotation || x_handle_is_null(entity)) return false;
  Quat world = quat_id();
  /* Compose the hierarchy's orientations, not a decomposition of a
   * potentially sheared world matrix. This matches the setter. */
  while (!x_handle_is_null(entity))
  {
    const LDKTransform *transform = s_transform_get_ptr_const(entity);
    if (!transform) return false;
    world = quat_mul(transform->local_rotation, world);
    entity = transform->parent;
  }
  *rotation = quat_norm(world);
  return true;
}

bool ldk_transform_set_world_rotation(LDKEntity entity, Quat rotation)
{
  const LDKTransform *transform = s_transform_get_ptr_const(entity);
  if (!transform) return false;
  if (!x_handle_is_null(transform->parent))
  {
    Quat parent_rotation;
    if (!ldk_transform_get_world_rotation(transform->parent, &parent_rotation)) return false;
    rotation = quat_mul(quat_unit_inverse(parent_rotation), rotation);
  }
  return ldk_transform_set_local_rotation(entity, quat_norm(rotation));
}

bool ldk_transform_set_world_position(LDKEntity entity, Vec3 position)
{
  const LDKTransform *transform = s_transform_get_ptr_const(entity);
  if (!transform) return false;
  if (!x_handle_is_null(transform->parent))
  {
    Mat4 world;
    bool ok = false;
    if (!ldk_scenegraph_update_entity(transform->parent) ||
        !ldk_transform_get_world_matrix(transform->parent, &world)) return false;
    Mat4 inverse = mat4_inverse_full(world, &ok);
    if (!ok) return false;
    position = mat4_mul_point(inverse, position);
  }
  return ldk_transform_set_local_position(entity, position);
}

bool ldk_transform_look_to(LDKEntity entity, Vec3 direction, Vec3 up)
{
  Vec3 forward = vec3_norm(direction);
  Vec3 right = vec3_norm(vec3_cross(vec3_norm(up), forward));
  if (vec3_len2(forward) < STDXM_EPS || vec3_len2(right) < STDXM_EPS)
    return false;
  return ldk_transform_set_world_rotation(entity, quat_look_rotation(forward, up));
}

bool ldk_transform_look_at(LDKEntity entity, Vec3 target, Vec3 up)
{
  Vec3 position;
  if (!ldk_transform_get_world_position(entity, &position)) return false;
  return ldk_transform_look_to(entity, vec3_sub(target, position), up);
}

bool ldk_transform_translate_by(LDKEntity entity, Vec3 displacement, bool local_space)
{
  Vec3 position;
  if (!ldk_transform_get_world_position(entity, &position)) return false;
  if (local_space)
  {
    Quat rotation;
    if (!ldk_transform_get_world_rotation(entity, &rotation)) return false;
    displacement = quat_mul_vec3(rotation, displacement);
  }
  return ldk_transform_set_world_position(entity, vec3_add(position, displacement));
}

bool ldk_transform_rotate_by(LDKEntity entity, Quat rotation, bool local_space)
{
  Quat current;
  if (local_space)
  {
    if (!ldk_transform_get_local_rotation(entity, &current)) return false;
    return ldk_transform_set_local_rotation(entity, quat_norm(quat_mul(current, rotation)));
  }
  if (!ldk_transform_get_world_rotation(entity, &current)) return false;
  return ldk_transform_set_world_rotation(entity, quat_mul(rotation, current));
}

bool ldk_transform_scale_by(LDKEntity entity, Vec3 scale)
{
  Vec3 current;
  if (!ldk_transform_get_local_scale(entity, &current)) return false;
  return ldk_transform_set_local_scale(entity,
      vec3_make(current.x * scale.x, current.y * scale.y, current.z * scale.z));
}

bool ldk_transform_rotate_around(LDKEntity entity, Vec3 pivot, Quat rotation)
{
  Vec3 position;
  Quat current;
  if (!ldk_transform_get_world_position(entity, &position) ||
      !ldk_transform_get_world_rotation(entity, &current)) return false;
  rotation = quat_norm(rotation);
  position = vec3_add(pivot, quat_mul_vec3(rotation, vec3_sub(position, pivot)));
  // Resolve the new local position before changing either transform field.
  const LDKTransform* transform = s_transform_get_ptr_const(entity);
  if (!transform) return false;
  Quat local_rotation = quat_mul(rotation, current);
  if (!x_handle_is_null(transform->parent))
  {
    Mat4 world;
    Quat parent_rotation;
    bool ok = false;
    if (!ldk_scenegraph_update_entity(transform->parent) ||
        !ldk_transform_get_world_matrix(transform->parent, &world) ||
        !ldk_transform_get_world_rotation(transform->parent, &parent_rotation)) return false;
    Mat4 inverse = mat4_inverse_full(world, &ok);
    if (!ok) return false;
    position = mat4_mul_point(inverse, position);
    local_rotation = quat_mul(quat_unit_inverse(parent_rotation), local_rotation);
  }
  LDKTransform* writable = s_transform_get_ptr(entity);
  if (!writable) return false;
  writable->local_position = position;
  writable->local_rotation = quat_norm(local_rotation);
  return s_transform_mark_subtree_dirty(entity);
}

bool ldk_transform_transform_point(LDKEntity entity, Vec3 point, Vec3 *out_point)
{
  Mat4 world;
  if (!out_point || !ldk_scenegraph_update_entity(entity) ||
      !ldk_transform_get_world_matrix(entity, &world))
  {
    return false;
  }
  *out_point = mat4_mul_point(world, point);
  return true;
}

bool ldk_transform_inverse_transform_point(LDKEntity entity, Vec3 point, Vec3 *out_point)
{
  Mat4 world;
  if (!out_point || !ldk_scenegraph_update_entity(entity) ||
      !ldk_transform_get_world_matrix(entity, &world))
  {
    return false;
  }
  bool ok = false;
  world = mat4_inverse_full(world, &ok);
  if (!ok)
  {
    return false;
  }
  *out_point = mat4_mul_point(world, point);
  return true;
}

bool ldk_transform_transform_vector(LDKEntity entity, Vec3 vector, Vec3 *out_vector)
{
  Mat4 world;
  if (!out_vector || !ldk_scenegraph_update_entity(entity) ||
      !ldk_transform_get_world_matrix(entity, &world))
  {
    return false;
  }
  *out_vector = mat4_mul_dir(world, vector);
  return true;
}

bool ldk_transform_inverse_transform_vector(LDKEntity entity, Vec3 vector, Vec3 *out_vector)
{
  Mat4 world;
  if (!out_vector || !ldk_scenegraph_update_entity(entity) ||
      !ldk_transform_get_world_matrix(entity, &world))
  {
    return false;
  }
  bool ok = false;
  world = mat4_inverse_full(world, &ok);
  if (!ok)
  {
    return false;
  }
  *out_vector = mat4_mul_dir(world, vector);
  return true;
}

bool ldk_transform_transform_direction(LDKEntity entity, Vec3 direction, Vec3 *out_direction)
{
  Quat rotation;
  if (!out_direction || !ldk_transform_get_world_rotation(entity, &rotation))
  {
    return false;
  }
  *out_direction = quat_mul_vec3(rotation, direction);
  return true;
}

bool ldk_transform_inverse_transform_direction(LDKEntity entity, Vec3 direction, Vec3 *out_direction)
{
  Quat rotation;
  if (!out_direction || !ldk_transform_get_world_rotation(entity, &rotation))
  {
    return false;
  }
  rotation = quat_unit_inverse(rotation);
  *out_direction = quat_mul_vec3(rotation, direction);
  return true;
}

LDKEntity ldk_transform_get_parent(LDKEntity entity)
{
  const LDKTransform* transform = s_transform_get_ptr_const(entity);

  if (!transform)
  {
    return x_handle_null();
  }

  return transform->parent;
}

bool ldk_transform_set_parent(LDKEntity child_entity, LDKEntity parent_entity)
{
  LDKTransform* child_transform = s_transform_get_ptr(child_entity);

  if (!child_transform)
  {
    return false;
  }

  if (!x_handle_is_null(parent_entity))
  {
    if (s_entity_eq(child_entity, parent_entity))
    {
      return false;
    }

    LDKTransform* parent_transform = s_transform_get_ptr(parent_entity);
    if (!parent_transform)
    {
      return false;
    }

    if (s_transform_is_ancestor(parent_entity, child_entity))
    {
      return false;
    }
  }

  if (s_entity_eq(child_transform->parent, parent_entity))
  {
    return true;
  }

  s_transform_unlink_from_parent(child_transform);

  if (!x_handle_is_null(parent_entity))
  {
    LDKTransform* parent_transform = s_transform_get_ptr(parent_entity);

    if (!parent_transform)
    {
      return false;
    }

    child_transform->parent = parent_entity;
    child_transform->prev_sibling = x_handle_null();
    child_transform->next_sibling = parent_transform->first_child;

    if (!x_handle_is_null(parent_transform->first_child))
    {
      LDKTransform* first_child_transform =
          s_transform_get_ptr(parent_transform->first_child);

      if (first_child_transform)
      {
        first_child_transform->prev_sibling = child_entity;
      }
    }

    parent_transform->first_child = child_entity;
  }

  return s_transform_mark_subtree_dirty(child_entity);
}

bool ldk_transform_mark_dirty(LDKEntity entity)
{
  return s_transform_mark_subtree_dirty(entity);
}

#ifdef LDK_ENGINE
LDKComponentDesc ldk_transform_component_desc(u32 initial_capacity)
{
  LDKComponentDesc desc = {0};

  desc.name = "Transform";
  desc.type = LDK_COMPONENT_TYPE_TRANSFORM;
  desc.entry_size = sizeof(LDKTransform);
  desc.initial_capacity = initial_capacity;
  desc.attach = s_transform_attach;
  desc.destroy = s_transform_destroy;
  desc.user = NULL;
  return desc;
}
#endif // LDK_ENGINE
