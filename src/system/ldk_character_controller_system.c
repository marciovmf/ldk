#include <system/ldk_character_controller_system.h>
#include <component/ldk_character_controller.h>
#include <component/ldk_transform.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>
#include <ldk.h>
#include "../ldk_spatial_query_internal.h"
#include <math.h>

/* All probes use trial positions. Publish one transform after resolving the
 * movement so that later controllers and the SpringArm see the final pose. */
typedef struct CharacterMotion
{
  LDKEntity entity;
  const LDKCollider *collider;
  LDKCharacterController *controller;
  Mat4 world;
  float margin;
  float min_up;
} CharacterMotion;

static const Vec3 s_up = {0, 1, 0};
static const Vec3 s_down = {0, -1, 0};

static bool s_probe(const CharacterMotion *m, Vec3 position, Vec3 direction,
    float distance, LDKSpatialRaycastHit *hit)
{
  Mat4 world = m->world;
  world.m[12] = position.x;
  world.m[13] = position.y;
  world.m[14] = position.z;
  return ldki_spatial_probe_round(m->collider, world, direction, distance,
      (u16)m->controller->collision_layer_mask, m->entity, hit);
}

static bool s_walkable(const CharacterMotion *m, Vec3 normal)
{
  return normal.y >= m->min_up - STDXM_EPS;
}

static bool s_ground(const CharacterMotion *m, Vec3 position, float range,
    float base_y, LDKSpatialRaycastHit *hit)
{
  if (!s_probe(m, position, s_down, range + m->margin, hit))
  {
    return false;
  }
  if (s_walkable(m, hit->hit.normal))
  {
    return true;
  }

  /* At low speed a rounded foot first rests on the lip of a step. Its
   * contact normal can be too steep even on a flat tread. Verify the top
   * directly above that contact without advancing the character to it. */
  float height = m->controller->max_step_height;
  if (!(height > 0) || hit->hit.normal.y <= STDXM_EPS)
  {
    return false;
  }
  Vec3 center = mat4_mul_dir(m->world, m->collider->center);
  float clearance = m->margin + 0.001f;
  Vec3 above = {hit->hit.position.x - center.x, base_y + height + clearance,
      hit->hit.position.z - center.z};
  LDKSpatialRaycastHit top;
  if (!s_probe(m, above, s_down, height + clearance + range, &top) ||
      top.entity.index != hit->entity.index ||
      top.entity.version != hit->entity.version ||
      top.hit.distance + STDXM_EPS < clearance ||
      !s_walkable(m, top.hit.normal))
  {
    return false;
  }
  hit->hit.normal = top.hit.normal;
  return true;
}

/* Never accept a step without clearance on all three legs and a walkable
 * landing. The caller only commits the trial position on success. */
static bool s_step(const CharacterMotion *m, Vec3 *position, Vec3 motion)
{
  float height = m->controller->max_step_height;
  motion.y = 0;
  float length = vec3_len(motion);
  if (!(height > 0) || length <= STDXM_EPS)
  {
    return false;
  }
  Vec3 trial = *position;
  LDKSpatialRaycastHit hit;
  if (s_probe(m, trial, s_up, height + m->margin, &hit))
  {
    height = hit.hit.distance - m->margin;
    if (height <= STDXM_EPS)
    {
      return false;
    }
  }
  trial.y += height;
  if (s_probe(m, trial, vec3_div(motion, length), length, &hit))
  {
    return false;
  }
  trial = vec3_add(trial, motion);
  if (!s_ground(m, trial, height, position->y, &hit))
  {
    return false;
  }
  trial.y -= fmaxf(0, hit.hit.distance - m->margin);
  if (trial.y <= position->y + STDXM_EPS)
  {
    return false;
  }
  *position = trial;
  return true;
}

/* Remove only the inward component of each remaining displacement. Keeping
 * the vertical pass separate prevents horizontal input climbing steep slopes
 * and stops gravity from pulling a resting character down a walkable ramp. */
static void s_move(const CharacterMotion *m, Vec3 *position, Vec3 motion,
    bool supported, bool vertical)
{
  LDKCharacterController *c = m->controller;
  for (u32 i = 0; i < 4; ++i)
  {
    float length = vec3_len(motion);
    if (!isfinite(length) || length <= STDXM_EPS)
    {
      break;
    }
    Vec3 direction = vec3_div(motion, length);
    LDKSpatialRaycastHit hit;
    if (!s_probe(m, *position, direction, length, &hit))
    {
      *position = vec3_add(*position, motion);
      break;
    }
    Vec3 n = hit.hit.normal;
    float travel = fmaxf(0, hit.hit.distance - m->margin);
    Vec3 advance = vec3_mul(direction, travel);
    *position = vec3_add(*position, advance);
    motion = vec3_sub(motion, advance);
    /* A low curb can give a walkable edge normal. Try the actual landing
     * first so projecting a long move onto that tangent cannot launch us. */
    if (supported && !vertical && n.y >= -STDXM_EPS &&
        s_step(m, position, motion))
    {
      break;
    }
    if (s_walkable(m, n))
    {
      if (vertical)
      {
        c->velocity.y = fmaxf(0, c->velocity.y);
        break;
      }
    }
    else if (n.y < -STDXM_EPS && motion.y > 0)
    {
      c->is_on_ceiling = true;
      c->velocity.y = fminf(0, c->velocity.y);
      break;
    }
    else
    {
      c->is_on_wall = true;
      if (!vertical)
      {
        n.y = 0;
        n = vec3_norm(n);
        motion.y = 0;
      }
      else if (n.y > 0 && !c->slide_on_steep_slopes)
      {
        c->velocity.y = fmaxf(0, c->velocity.y);
        break;
      }
    }
    float inward = vec3_dot(motion, n);
    if (inward >= 0)
    {
      break;
    }
    motion = vec3_sub(motion, vec3_mul(n, inward));
  }
}

static void s_clear_contacts(LDKCharacterController *c)
{
  c->actual_displacement = (Vec3){0};
  c->is_grounded = c->is_on_wall = c->is_on_ceiling = false;
  c->ground_entity = x_handle_null();
  c->ground_normal = (Vec3){0};
  c->slope_angle = 0;
}

static bool s_update(LDKEntity entity, LDKCharacterController *c, float dt)
{
  if (!ldk_ecs_component_is_enabled(
          entity, LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER) ||
      !ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_TRANSFORM) ||
      !ldk_ecs_component_is_enabled(entity, LDK_COMPONENT_TYPE_COLLIDER))
  {
    return false;
  }
  const LDKCollider *collider = ldk_ecs_component_get_const(
      entity, LDK_COMPONENT_TYPE_COLLIDER);
  if (!ldk_collider_is_valid(collider) ||
      (collider->shape != LDK_COLLIDER_SHAPE_CAPSULE &&
          collider->shape != LDK_COLLIDER_SHAPE_SPHERE))
  {
    if (!c->reported_invalid_shape)
    {
      ldk_log_error("CharacterController on entity %u requires a valid "
                    "Sphere or Capsule Collider.", (unsigned)entity.index);
      c->reported_invalid_shape = true;
    }
    return false;
  }
  c->reported_invalid_shape = false;
  CharacterMotion m = {.entity = entity, .controller = c, .collider = collider,
      .margin = fmaxf(0, c->collision_margin),
      .min_up = cosf(deg_to_rad(fmaxf(0, fminf(c->max_slope_angle, 89))))};
  if (!ldk_transform_get_world_matrix(entity, &m.world))
  {
    return false;
  }
  for (u32 i = 0; i < 16; ++i)
  {
    if (!isfinite(m.world.m[i]))
    {
      return false;
    }
  }
  Vec3 start = {m.world.m[12], m.world.m[13], m.world.m[14]};
  Vec3 position = start;
  LDKSpatialRaycastHit hit;
  /* Small bounded recovery for a spawn or teleport inside another collider. */
  for (u32 i = 0; i < 3; ++i)
  {
    if (!s_probe(&m, position, (Vec3){0}, 0, &hit) || hit.hit.distance >= 0)
    {
      break;
    }
    position = vec3_add(position,
        vec3_mul(hit.hit.normal, m.margin - hit.hit.distance));
  }

  float detection = fmaxf(0, c->ground_detection_distance);
  Vec3 delta = vec3_add(c->pending_displacement, vec3_mul(c->velocity, dt));
  bool ascending = delta.y > 0;
  bool supported = !ascending &&
      s_ground(&m, position, detection, position.y, &hit);
  float range = supported && c->snap_to_ground ?
      fmaxf(detection, c->ground_snap_distance) : detection;
  if (delta.x != 0 || delta.z != 0)
  {
    s_move(&m, &position, (Vec3){delta.x, 0, delta.z}, supported, false);
    supported = !ascending && s_ground(&m, position, range, position.y, &hit);
  }

  /* Detection alone must not arrest a fall above the surface when snap is
   * disabled. Keep integrating down to the actual collision margin. */
  if (supported &&
      (c->snap_to_ground || hit.hit.distance <= m.margin + STDXM_EPS))
  {
    c->velocity.y = 0;
    delta.y = fminf(0, c->pending_displacement.y);
  }
  else if (c->use_gravity)
  {
    c->velocity.y = fmaxf(-fmaxf(0, c->terminal_velocity),
        c->velocity.y - 9.81f * fmaxf(0, c->gravity_scale) * dt);
    delta.y = c->pending_displacement.y + c->velocity.y * dt;
  }
  if (delta.y != 0)
  {
    s_move(&m, &position, (Vec3){0, delta.y, 0}, false, true);
    supported = delta.y <= 0 && s_ground(&m, position, range, position.y, &hit);
  }
  if (supported &&
      (c->snap_to_ground || hit.hit.distance <= m.margin + STDXM_EPS))
  {
    if (c->snap_to_ground)
    {
      position.y -= fmaxf(0, hit.hit.distance - m.margin);
    }
    c->velocity.y = 0;
    c->is_grounded = true;
    c->ground_entity = hit.entity;
    c->ground_normal = hit.hit.normal;
    c->slope_angle = rad_to_deg(acosf(fminf(1, hit.hit.normal.y)));
  }
  c->actual_displacement = vec3_sub(position, start);
  return vec3_len2(c->actual_displacement) == 0 ||
      (isfinite(position.x) && isfinite(position.y) && isfinite(position.z) &&
          ldk_transform_set_world_position(entity, position) &&
          ldk_scenegraph_update_entity(entity));
}

void ldk_character_controller_system_update(
    void *data, const LDKEntityGroup *group, float dt)
{
  (void)data;
  if (!group || !group->count || !isfinite(dt) || dt <= 0)
  {
    return;
  }
  bool ready = ldk_scenegraph_update(0);
  for (u32 i = 0; i < group->count; ++i)
  {
    LDKEntity entity = group->entities[i];
    LDKCharacterController *c = ldk_ecs_component_get(
        entity, LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER);
    if (c)
    {
      s_clear_contacts(c);
      if (!ready || !s_update(entity, c, dt))
      {
        s_clear_contacts(c);
        c->velocity = (Vec3){0};
      }
      c->pending_displacement = (Vec3){0};
    }
  }
}
