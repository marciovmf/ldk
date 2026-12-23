#include <system/ldk_character_movement_system.h>
#include <component/ldk_character_movement.h>
#include <component/ldk_transform.h>
#include <component/ldk_terrain_component.h>
#include <system/ldk_grass_system.h>
#include <string.h>
#include <module/ldk_ecs.h>
#include <module/ldk_scenegraph.h>
#include <ldk.h>
#include "../ldk_spatial_query_internal.h"
#include <math.h>

/* All probes use trial positions. Publish one transform after resolving the
 * movement so that later systems and the SpringArm see the final pose. */
typedef struct CharacterMotion
{
  LDKEntity entity;
  const LDKCollider *collider;
  LDKCharacterMovement *movement;
  Mat4 world;
  float margin;
  float min_up;
  LDKEntity terrain_entity;
  const LDKCharacterDecorationBlocker *blockers[LDK_TERRAIN_VEGETATION_LAYER_COUNT];
  u64 layer_ids[LDK_TERRAIN_VEGETATION_LAYER_COUNT];
  u32 blocker_count;
  float max_blocker_radius;
  float character_radius;
  float character_half_height;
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
      (u16)m->movement->collision_layer_mask, m->entity, hit);
}

/* TFTF uses swept circles against retained mesh-backed decorations.
 * Bound the transformed character's sphere/capsule footprint conservatively. */
static void s_prepare_blockers(CharacterMotion *m)
{
  const LDKCharacterMovement *c = m->movement;
  if (x_handle_is_null(m->terrain_entity) || !c->blocker_decorations ||
      !x_array_count(c->blocker_decorations) ||
      !ldk_ecs_component_is_enabled(m->terrain_entity, LDK_COMPONENT_TYPE_TERRAIN))
    return;
  const LDKTerrainComponent *terrain = ldk_ecs_component_get_const(
      m->terrain_entity, LDK_COMPONENT_TYPE_TERRAIN);
  if (!terrain) return;
  for (u32 i = 0; i < terrain->terrain.vegetation_layer_count &&
      i < LDK_TERRAIN_VEGETATION_LAYER_COUNT; ++i)
  {
    const LDKTerrainVegetationLayer *layer = &terrain->terrain.vegetation_layers[i];
    if (!layer->id || layer->type.kind == LDK_GRASS_LAYER_VEGETATION) continue;
    for (u32 j = 0; j < x_array_count(c->blocker_decorations); ++j)
    {
      const LDKCharacterDecorationBlocker *b = x_array_get(c->blocker_decorations, j);
      if (!b->layer_name.buf[0] || strcmp(layer->type.name.buf, b->layer_name.buf) ||
          !isfinite(b->radius) || b->radius <= 0 ||
          !isfinite(b->height) || b->height <= 0) continue;
      float scale = fmaxf(fmaxf(fabsf(layer->type.scale_min.x),
          fabsf(layer->type.scale_min.z)), fmaxf(fabsf(layer->type.scale_max.x),
          fabsf(layer->type.scale_max.z)));
      m->max_blocker_radius = fmaxf(m->max_blocker_radius, b->radius * scale);
      m->layer_ids[m->blocker_count] = layer->id;
      m->blockers[m->blocker_count++] = b;
      break; /* First matching rule wins. */
    }
  }
  Vec3 row_x = {m->world.m[0], m->world.m[4], m->world.m[8]};
  Vec3 row_y = {m->world.m[1], m->world.m[5], m->world.m[9]};
  Vec3 row_z = {m->world.m[2], m->world.m[6], m->world.m[10]};
  float xx = vec3_len2(row_x), zz = vec3_len2(row_z), xz = vec3_dot(row_x, row_z);
  float planar_scale = sqrtf(0.5f * (xx + zz + hypotf(xx - zz, 2 * xz)));
  float segment = m->collider->shape == LDK_COLLIDER_SHAPE_CAPSULE ?
      fmaxf(0, 0.5f * m->collider->height - m->collider->radius) : 0;
  m->character_radius = m->collider->radius * planar_scale +
      segment * hypotf(m->world.m[4], m->world.m[6]);
  m->character_half_height = m->collider->radius * vec3_len(row_y) +
      segment * fabsf(m->world.m[5]);
}

typedef struct DecorationSweep
{
  const CharacterMotion *motion;
  Vec3 center;
  Vec3 direction;
  float distance;
  float best;
  Vec3 normal;
  u64 layer_id;
  LDKCharacterBlockerResponse response;
} DecorationSweep;

static bool s_decoration_visit(const LDKDecorationHit *hit, void *user)
{
  DecorationSweep *s = user;
  const CharacterMotion *m = s->motion;
  const LDKCharacterDecorationBlocker *b = NULL;
  for (u32 i = 0; i < m->blocker_count; ++i)
    if (m->layer_ids[i] == hit->layer_id) { b = m->blockers[i]; break; }
  if (!b) return true;
  float radius = b->radius * fmaxf(
      vec3_len((Vec3){hit->world.m[0],hit->world.m[1],hit->world.m[2]}),
      vec3_len((Vec3){hit->world.m[8],hit->world.m[9],hit->world.m[10]}));
  float height = b->height * vec3_len(
      (Vec3){hit->world.m[4],hit->world.m[5],hit->world.m[6]});
  radius += m->character_radius;
  if (!isfinite(radius) || !isfinite(height) || radius <= 0 || height <= 0)
    return true;

  /* Solve the horizontal swept-circle intersection using a normalized ray.
   * If already overlapping, allow exit but reject inward movement. */
  Vec3 offset = {s->center.x-hit->position.x,0,s->center.z-hit->position.z};
  Vec3 d = {s->direction.x,0,s->direction.z};
  float a = vec3_len2(d), q = vec3_dot(offset, d);
  float c = vec3_len2(offset) - radius * radius;
  float t = 0;
  if (a <= STDXM_EPS || q >= 0) return true;
  if (c > 0)
  {
    float disc = q*q - a*c;
    if (disc < 0) return true;
    t = (-q - sqrtf(disc)) / a;
  }
  if (t < 0 || t > s->best || t > s->distance) return true;
  /* Do not treat a tree below a bridge as a wall on top of the bridge. */
  float cy = s->center.y + s->direction.y * t;
  if (cy - m->character_half_height >= hit->position.y + height ||
      cy + m->character_half_height <= hit->position.y) return true;
  Vec3 normal = vec3_norm(vec3_add(offset, vec3_mul(d, t)));
  if (vec3_len2(normal) <= STDXM_EPS) return true;
  if (s->layer_id && t == s->best &&
      s->response == LDK_CHARACTER_BLOCKER_BLOCK) return true;
  s->best = t;
  s->normal = normal;
  s->layer_id = hit->layer_id;
  s->response = b->response;
  return true;
}

static bool s_decoration_probe(const CharacterMotion *m, Vec3 position,
    Vec3 direction, float distance, LDKSpatialRaycastHit *hit,
    LDKCharacterBlockerResponse *response, u64 *layer_id)
{
  if (!m->blocker_count || (direction.x == 0 && direction.z == 0)) return false;
  Vec3 center = vec3_add(position, mat4_mul_dir(m->world, m->collider->center));
  DecorationSweep sweep = {.motion = m, .center = center,
      .direction = direction, .distance = distance, .best = distance};
  float range = distance + m->character_radius + m->max_blocker_radius;
  ldk_decoration_query(m->terrain_entity, center.x, center.z, range,
      s_decoration_visit, &sweep, LDK_DECORATION_ALL);
  if (!sweep.layer_id) return false;
  *hit = (LDKSpatialRaycastHit){.entity = m->terrain_entity,
      .hit = {.distance = sweep.best, .normal = sweep.normal,
          .position = vec3_add(center, vec3_mul(direction, sweep.best))}};
  *response = sweep.response;
  *layer_id = sweep.layer_id;
  return true;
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
  float height = m->movement->max_step_height;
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
  float height = m->movement->max_step_height;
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
  LDKCharacterBlockerResponse response;
  u64 layer_id;
  Vec3 direction = vec3_div(motion, length);
  if (s_probe(m, trial, direction, length, &hit) ||
      s_decoration_probe(m, trial, direction, length, &hit, &response, &layer_id))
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
  LDKCharacterMovement *c = m->movement;
  for (u32 i = 0; i < 4; ++i)
  {
    float length = vec3_len(motion);
    if (!isfinite(length) || length <= STDXM_EPS)
    {
      break;
    }
    Vec3 direction = vec3_div(motion, length);
    LDKSpatialRaycastHit hit;
    bool collided = s_probe(m, *position, direction, length, &hit);
    LDKSpatialRaycastHit decoration;
    LDKCharacterBlockerResponse response = LDK_CHARACTER_BLOCKER_SLIDE;
    u64 layer_id = 0;
    bool decor = !vertical && s_decoration_probe(m, *position, direction,
        length, &decoration, &response, &layer_id) &&
        (!collided || decoration.hit.distance <= hit.hit.distance);
    if (decor) hit = decoration;
    if (!collided && !decor)
    {
      *position = vec3_add(*position, motion);
      break;
    }
    Vec3 n = hit.hit.normal;
    float travel = fmaxf(0, hit.hit.distance - m->margin);
    Vec3 advance = vec3_mul(direction, travel);
    *position = vec3_add(*position, advance);
    motion = vec3_sub(motion, advance);
    if (decor)
    {
      c->blocking_decoration_layer_id = layer_id;
      c->is_on_wall = true;
      if (response == LDK_CHARACTER_BLOCKER_BLOCK)
      {
        c->velocity.x = c->velocity.z = 0;
        break;
      }
    }
    /* A low curb can give a walkable edge normal. Try the actual landing
     * first so projecting a long move onto that tangent cannot launch us. */
    if (!decor && supported && !vertical && n.y >= -STDXM_EPS &&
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

static void s_clear_contacts(LDKCharacterMovement *c)
{
  c->blocking_decoration_layer_id = 0;
  c->actual_displacement = (Vec3){0};
  c->is_grounded = c->is_on_wall = c->is_on_ceiling = false;
  c->ground_entity = x_handle_null();
  c->ground_normal = (Vec3){0};
  c->slope_angle = 0;
}

static void s_update_facing(LDKEntity entity, const LDKCharacterMovement *c,
    float dt)
{
  Vec3 direction;
  if (c->rotation_mode == LDK_CHARACTER_ROTATION_FACE_INPUT)
    direction = c->use_input_direction ? c->input_direction : (Vec3){0};
  else if (c->rotation_mode == LDK_CHARACTER_ROTATION_FACE_VELOCITY)
    direction = c->actual_displacement;
  else return;
  direction.y = 0;
  if (!isfinite(direction.x) || !isfinite(direction.z) ||
      vec3_len2(direction) <= STDXM_EPS * STDXM_EPS) return;
  if (!isfinite(c->facing_yaw_offset) || !isfinite(c->rotation_speed)) return;
  float yaw = atan2f(-direction.x, -direction.z) + deg_to_rad(c->facing_yaw_offset);
  Quat target = quat_axis_angle(s_up, yaw);
  if (c->rotation_speed > 0)
  {
    Quat current;
    if (!ldk_transform_get_world_rotation(entity, &current)) return;
    target = quat_rotate_toward(current, target, deg_to_rad(c->rotation_speed) * dt);
  }
  if (ldk_transform_set_world_rotation(entity, target))
    (void)ldk_scenegraph_update_entity(entity);
}

static bool s_update(LDKEntity entity, LDKCharacterMovement *c,
    LDKEntity terrain_entity, float dt)
{
  if (!ldk_ecs_component_is_enabled(
          entity, LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT) ||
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
      ldk_log_error("CharacterMovement on entity %u requires a valid "
                    "Sphere or Capsule Collider.", (unsigned)entity.index);
      c->reported_invalid_shape = true;
    }
    return false;
  }
  c->reported_invalid_shape = false;
  CharacterMotion m = {.entity = entity, .movement = c, .collider = collider,
      .terrain_entity = terrain_entity,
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
  s_prepare_blockers(&m);
  if (c->use_input_direction)
  {
    Vec3 target = vec3_mul(c->input_direction, fmaxf(0, c->speed));
    Vec3 change = {target.x - c->velocity.x, 0, target.z - c->velocity.z};
    float length = vec3_len(change);
    float step = fmaxf(0, c->acceleration) * dt;
    if (c->acceleration > 0 && length > step)
      change = vec3_mul(change, step / length);
    c->velocity = vec3_add(c->velocity, change);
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
  if (vec3_len2(c->actual_displacement) != 0 &&
      (!isfinite(position.x) || !isfinite(position.y) || !isfinite(position.z) ||
          !ldk_transform_set_world_position(entity, position) ||
          !ldk_scenegraph_update_entity(entity))) return false;
  s_update_facing(entity, c, dt);
  return true;
}

void ldk_character_movement_system_update(
    void *data, const LDKEntityGroup *group, float dt)
{
  const LDKCharacterMovementSystem *system = data;
  LDKEntity terrain = system ? system->terrain_entity : x_handle_null();
  if (!group || !group->count || !isfinite(dt) || dt <= 0)
  {
    return;
  }
  bool ready = ldk_scenegraph_update(0);
  for (u32 i = 0; i < group->count; ++i)
  {
    LDKEntity entity = group->entities[i];
    LDKCharacterMovement *c = ldk_ecs_component_get(
        entity, LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT);
    if (c)
    {
      s_clear_contacts(c);
      if (!ready || !s_update(entity, c, terrain, dt))
      {
        s_clear_contacts(c);
        c->velocity = (Vec3){0};
      }
      c->pending_displacement = (Vec3){0};
      c->input_direction = (Vec3){0};
    }
  }
}
