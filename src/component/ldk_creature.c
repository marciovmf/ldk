#include <component/ldk_creature.h>
#include <component/ldk_transform.h>
#include <system/ldk_creature_system.h>
#include <module/ldk_ecs.h>
#include <ldk.h>
#include <ldk_material_asset.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Zero-initialized components retain the existing system's lazy defaults,
 * including anchor-dependent limb defaults. */
static LDKComponentDesc creature_desc(char *name, u32 type, u32 size, u32 capacity)
{
  static const u32 required[] = { LDK_COMPONENT_TYPE_TRANSFORM };
  LDKComponentDesc desc = {0};
  desc.name = name;
  desc.type = type;
  desc.entry_size = size;
  desc.initial_capacity = capacity;
  desc.required_components = required;
  desc.required_component_count = 1;
  return desc;
}
static bool creature_attach(LDKEntityRegistry *entities,
    LDKComponentRegistry *components, LDKEntity entity, void *component,
    u32 index, const void *initial_value, void *user)
{
  (void)entities; (void)components; (void)entity; (void)index; (void)user;
  LDKCreatureComponent value = initial_value
      ? *(const LDKCreatureComponent *)initial_value : (LDKCreatureComponent){
          .action_speed_multiplier=1.f,.dash_distance_multiplier=1.f,
          .movement_speed=1.4f,.body_height=1.55f,.authored_body_height=1.55f,
          .locomotion_enabled=true,.step_distance=.55f,.step_height=.30f,
          .stride_length=.65f,.step_speed_multiplier=1.4f,
          .prism_width_scale=1.f,.prism_tip_ratio=.22f};
  if(value.authored_body_height<=0.f||!isfinite(value.authored_body_height))
    value.authored_body_height=value.body_height>0.f&&isfinite(value.body_height)
        ? value.body_height:1.55f;
  XArray_LDKCreatureLimbDefinition *source = value.limbs;
  const u32 count = source ? x_array_count(source) : 0u;
  if (count > LDK_CREATURE_MAX_LIMBS) return false;
  value.limbs = x_array_LDKCreatureLimbDefinition_create(count);
  if (!value.limbs) return false;
  for (u32 i = 0; i < count; ++i)
    if (x_array_LDKCreatureLimbDefinition_add_ptr(value.limbs,
        x_array_get(source, i)) != XARRAY_OK)
    {
      x_array_destroy(value.limbs);
      return false;
    }
  for (u32 i = 0; i < count; ++i)
  {
    LDKCreatureLimbDefinition *limb = x_array_get(value.limbs, i);
    if (!limb->material.h.version) limb->material = ldk_asset_material_null();
  }
  *(LDKCreatureComponent *)component = value;
  return true;
}

static void creature_destroy(LDKEntityRegistry *entities,
    LDKComponentRegistry *components, LDKEntity entity, void *component,
    u32 index, void *user)
{
  (void)entities; (void)components; (void)entity; (void)index; (void)user;
  LDKCreatureComponent *c = component;
  if (c && c->limbs) x_array_destroy(c->limbs);
  if (c) c->limbs = NULL;
}

LDKComponentDesc ldk_creature_component_desc(u32 initial_capacity)
{
  LDKComponentDesc desc = creature_desc("CreatureComponent",
      LDK_COMPONENT_TYPE_CREATURE, sizeof(LDKCreatureComponent), initial_capacity);
  desc.attach = creature_attach;
  desc.destroy = creature_destroy;
  return desc;
}

static bool limb_attach(LDKEntityRegistry *entities,
    LDKComponentRegistry *components, LDKEntity entity, void *component,
    u32 index, const void *initial_value, void *user)
{
  (void)entities;(void)components;(void)entity;(void)index;(void)initial_value;(void)user;
  LDKCreatureLimbComponent *limb = component;
  if (!limb->material.h.version) limb->material = ldk_asset_material_null();
  return true;
}

LDKComponentDesc ldk_creature_limb_component_desc(u32 initial_capacity)
{
  LDKComponentDesc desc = creature_desc("CreatureLimbComponent",
      LDK_COMPONENT_TYPE_CREATURE_LIMB, sizeof(LDKCreatureLimbComponent),
      initial_capacity);
  desc.attach = limb_attach;
  return desc;
}

LDKComponentDesc ldk_creature_socket_component_desc(u32 initial_capacity)
{
  return creature_desc("CreatureSocketComponent", LDK_COMPONENT_TYPE_CREATURE_SOCKET,
      sizeof(LDKCreatureSocketComponent), initial_capacity);
}


static bool chain_attach(LDKEntityRegistry *entities, LDKComponentRegistry *components,
    LDKEntity entity, void *component, u32 index, const void *initial_value, void *user)
{
  (void)entities;(void)components;(void)entity;(void)index;(void)user;
  LDKCreatureChainComponent *c=component;
  if (!initial_value) {
    *c=(LDKCreatureChainComponent){.animation_enabled=true,.wave_amplitude=30,
        .wave_frequency=1,.wave_length=2,.amplitude_start=.2f,.amplitude_end=1,
        .radial_segments=12,.color=0x789b97ffu};
  }
  if (!c->material.h.version) c->material = ldk_asset_material_null();
  return true;
}
static bool chain_node_attach(LDKEntityRegistry *entities, LDKComponentRegistry *components,
    LDKEntity entity, void *component, u32 index, const void *initial_value, void *user)
{
  (void)entities;(void)components;(void)entity;(void)index;(void)user;
  if (!initial_value) {
    LDKCreatureChainNodeComponent *c=component;
    *c=(LDKCreatureChainNodeComponent){.length=.3f,.radius=.15f,.max_bend_angle=25};
  }
  return true;
}
LDKComponentDesc ldk_creature_chain_component_desc(u32 initial_capacity)
{
  LDKComponentDesc desc=creature_desc("CreatureChainComponent",LDK_COMPONENT_TYPE_CREATURE_CHAIN,sizeof(LDKCreatureChainComponent),initial_capacity);
  desc.attach=chain_attach;return desc;
}
LDKComponentDesc ldk_creature_chain_node_component_desc(u32 initial_capacity)
{
  LDKComponentDesc desc=creature_desc("CreatureChainNodeComponent",LDK_COMPONENT_TYPE_CREATURE_CHAIN_NODE,sizeof(LDKCreatureChainNodeComponent),initial_capacity);
  desc.attach=chain_node_attach;return desc;
}

static void limb_from_definition(LDKCreatureLimbComponent *dst,
    const LDKCreatureLimbDefinition *src)
{
  dst->managed_limb_id = src->id;
  dst->ground_contact = src->ground_contact;
  dst->gait_group = src->gait_group;
  dst->rest_target = src->rest_target;
  dst->bend_hint = src->bend_hint;
  dst->step_threshold = src->step_threshold;
  dst->step_height = src->step_height;
  dst->swing_amplitude = src->swing_amplitude;
  dst->first_length = src->first_length;
  dst->second_length = src->second_length;
  dst->first_base_width = src->first_base_width;
  dst->first_tip_width = src->first_tip_width;
  dst->second_base_width = src->second_base_width;
  dst->second_tip_width = src->second_tip_width;
  dst->geometry_mode = src->geometry_mode;
  dst->base_radius = src->base_radius;
  dst->tip_radius = src->tip_radius;
  dst->radial_segments = src->radial_segments;
  dst->longitudinal_segments = src->longitudinal_segments;
  dst->start_cap = src->start_cap;
  dst->end_cap = src->end_cap;
  dst->start_cap_depth = src->start_cap_depth;
  dst->end_cap_depth = src->end_cap_depth;
  dst->color = src->color;
  dst->material = src->material;
  dst->casts_shadows = src->casts_shadows;
  dst->preview_target_enabled = src->preview_target_enabled;
  dst->preview_target = src->preview_target;
}

static void definition_from_limb(LDKCreatureLimbDefinition *dst,
    const LDKCreatureLimbComponent *src)
{
  dst->id = src->managed_limb_id;
  dst->ground_contact = src->ground_contact;
  dst->gait_group = src->gait_group;
  dst->rest_target = src->rest_target;
  dst->bend_hint = src->bend_hint;
  dst->step_threshold = src->step_threshold;
  dst->step_height = src->step_height;
  dst->swing_amplitude = src->swing_amplitude;
  dst->first_length = src->first_length;
  dst->second_length = src->second_length;
  dst->first_base_width = src->first_base_width;
  dst->first_tip_width = src->first_tip_width;
  dst->second_base_width = src->second_base_width;
  dst->second_tip_width = src->second_tip_width;
  dst->geometry_mode = src->geometry_mode;
  dst->base_radius = src->base_radius;
  dst->tip_radius = src->tip_radius;
  dst->radial_segments = src->radial_segments;
  dst->longitudinal_segments = src->longitudinal_segments;
  dst->start_cap = src->start_cap;
  dst->end_cap = src->end_cap;
  dst->start_cap_depth = src->start_cap_depth;
  dst->end_cap_depth = src->end_cap_depth;
  dst->color = src->color;
  dst->material = src->material;
  dst->casts_shadows = src->casts_shadows;
  dst->preview_target_enabled = src->preview_target_enabled;
  dst->preview_target = src->preview_target;
}

void ldk_creature_limb_definition_initialize(void *element)
{
  LDKCreatureLimbDefinition *d = element;
  if (!d) return;
  *d = (LDKCreatureLimbDefinition){
      .ground_contact = true, .bend_hint = {0, 0, 1},
      .first_length = .75f, .second_length = .75f,
      .first_base_width = .22f, .second_base_width = .17f,
      .color = 0xB7B0A8FFu};
  d->material = ldk_asset_material_null();
  x_smallstr_init(&d->name, "Limb");
}

typedef struct CreatureChild
{
  LDKEntity entity;
  u64 id;
  bool matched;
} CreatureChild;

/* Snapshot only authored limb anchors; generated preview geometry has no
 * CreatureLimbComponent and is not owned by Apply. */
static bool creature_children(LDKEntity root, CreatureChild *children,
    u32 *count)
{
  *count = 0;
  const LDKTransform *transform = ldk_ecs_component_get_const(
      root, LDK_COMPONENT_TYPE_TRANSFORM);
  if (!transform) return false;
  LDKEntity child = transform->first_child;
  while (!x_handle_is_null(child))
  {
    const LDKTransform *t = ldk_ecs_component_get_const(
        child, LDK_COMPONENT_TYPE_TRANSFORM);
    if (!t) return false;
    LDKEntity next = t->next_sibling;
    const LDKCreatureLimbComponent *limb = ldk_ecs_component_get_const(
        child, LDK_COMPONENT_TYPE_CREATURE_LIMB);
    if (limb)
    {
      if (*count >= LDK_CREATURE_MAX_LIMBS)
      {
        ldk_log_warning("Creature: too many limb children (limit %u).",
            LDK_CREATURE_MAX_LIMBS);
        return false;
      }
      children[(*count)++] = (CreatureChild){child, limb->managed_limb_id, false};
    }
    child = next;
  }
  return true;
}

static bool creature_new_id(u64 *last, u64 *out)
{
  if (*last == UINT64_MAX) return false;
  *out = ++*last; /* zero is reserved for unmanaged/unapplied limbs */
  return true;
}

static bool creature_can_remove(LDKEntity entity)
{
  const LDKTransform *t = ldk_ecs_component_get_const(
      entity, LDK_COMPONENT_TYPE_TRANSFORM);
  /* Never delete weapons, sockets, extra components or authored descendants
   * as a side effect of changing the anatomy list. */
  return t && x_handle_is_null(t->first_child) &&
      ldk_ecs_entity_component_count(entity) <= 2u;
}

bool ldk_creature_apply(LDKEntity entity)
{
  LDKCreatureComponent *c = ldk_ecs_component_get(
      entity, LDK_COMPONENT_TYPE_CREATURE);
  if (!c) return false;
  CreatureChild children[LDK_CREATURE_MAX_LIMBS] = {0};
  u32 child_count = 0;
  if (!creature_children(entity, children, &child_count)) return false;
  const u32 count = c->limbs ? x_array_count(c->limbs) : 0u;
  if (count > LDK_CREATURE_MAX_LIMBS) return false;

  /* Work on a snapshot. All allocations and validation precede changing
   * existing entities or published IDs. This is safe across ECS reallocations. */
  LDKCreatureLimbDefinition defs[LDK_CREATURE_MAX_LIMBS] = {0};
  LDKEntity targets[LDK_CREATURE_MAX_LIMBS];
  LDKEntity created[LDK_CREATURE_MAX_LIMBS];
  u32 created_count = 0;
  u64 last = c->next_limb_id;
  const float body_height = c->body_height > 0 && isfinite(c->body_height)
      ? c->body_height : 1.55f;
  for (u32 j = 0; j < child_count; ++j)
  {
    if (!children[j].id)
    {
      ldk_log_warning("Creature Apply: import existing limbs first.");
      return false;
    }
    for (u32 k = 0; k < j; ++k)
      if (children[k].id == children[j].id)
      {
        ldk_log_warning("Creature Apply: duplicate child limb identity.");
        return false;
      }
    if (children[j].id > last) last = children[j].id;
  }
  for (u32 i = 0; i < count; ++i)
  {
    defs[i] = *(LDKCreatureLimbDefinition *)x_array_get(c->limbs, i);
    targets[i] = x_handle_null();
    if (defs[i].id > last) last = defs[i].id;
    if (defs[i].id)
      for (u32 j = 0; j < i; ++j)
        if (defs[i].id == defs[j].id)
        {
          ldk_log_warning("Creature Apply: duplicate definition identity.");
          return false;
        }
  }
  for (u32 i = 0; i < count; ++i)
  {
    if (!defs[i].id && !creature_new_id(&last, &defs[i].id)) return false;
    for (u32 j = 0; j < child_count; ++j)
      if (children[j].id == defs[i].id)
      {
        targets[i] = children[j].entity;
        children[j].matched = true;
        break;
      }
  }
  for (u32 j = 0; j < child_count; ++j)
    if (!children[j].matched && !creature_can_remove(children[j].entity))
    {
      ldk_log_warning("Creature Apply: limb has attachments or extra components. "
          "Move or remove them before applying deletion.");
      return false;
    }

  for (u32 i = 0; i < count; ++i)
  {
    if (!x_handle_is_null(targets[i])) continue;
    LDKEntity child = ldk_ecs_entity_create();
    if (x_handle_is_null(child)) goto fail;
    created[created_count++] = child;
    targets[i] = child;
    LDKCreatureLimbComponent limb = {0};
    limb_from_definition(&limb, &defs[i]);
    /* Initial anchor only: subsequent Apply never writes a Transform. */
    const float reach = limb.first_length + limb.second_length;
    const float y = reach > 0 && isfinite(reach)
        ? fminf(body_height, reach * .8f) : body_height;
    if (!ldk_transform_set_parent(child, entity) ||
        !ldk_transform_set_local_position(child, (Vec3){0, y, 0}) ||
        !ldk_ecs_component_add(child, LDK_COMPONENT_TYPE_CREATURE_LIMB, &limb))
      goto fail;
  }

  /* No cached component pointers survived create/add above. */
  c = ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_CREATURE);
  if (!c) goto fail;
  for (u32 i = 0; i < count; ++i)
  {
    LDKCreatureLimbComponent *limb = ldk_ecs_component_get(
        targets[i], LDK_COMPONENT_TYPE_CREATURE_LIMB);
    /* All targets were validated or created above. */
    if (!limb) goto fail;
  }
  for (u32 i = 0; i < count; ++i)
  {
    LDKCreatureLimbComponent *limb = ldk_ecs_component_get(
        targets[i], LDK_COMPONENT_TYPE_CREATURE_LIMB);
    limb_from_definition(limb, &defs[i]);
    const char *name = x_smallstr_cstr(&defs[i].name);
    (void)ldk_ecs_entity_name_set(targets[i], name && *name ? name : "Limb");
    ((LDKCreatureLimbDefinition *)x_array_get(c->limbs, i))->id = defs[i].id;
  }
  c->next_limb_id = last;
  for (u32 j = 0; j < child_count; ++j)
    if (!children[j].matched) ldk_ecs_entity_destroy(children[j].entity);
  return true;

fail:
  /* Roll back only newly created empty anchors, not existing anatomy. */
  for (u32 i = 0; i < created_count; ++i)
    ldk_ecs_entity_destroy(created[i]);
  ldk_log_warning("Creature Apply: failed to create limb anchors.");
  return false;
}

bool ldk_creature_import_limbs(LDKEntity entity)
{
  LDKCreatureComponent *c = ldk_ecs_component_get(
      entity, LDK_COMPONENT_TYPE_CREATURE);
  if (!c) return false;
  if (c->limbs && x_array_count(c->limbs))
  {
    ldk_log_warning("Creature Import: clear the definition list first "
        "(without pressing Apply) to avoid overwriting staged edits.");
    return false;
  }
  CreatureChild children[LDK_CREATURE_MAX_LIMBS] = {0};
  u32 count = 0;
  if (!creature_children(entity, children, &count)) return false;

  u64 last = c->next_limb_id;
  for (u32 i = 0; i < count; ++i)
    if (children[i].id > last) last = children[i].id;
  XArray_LDKCreatureLimbDefinition *list =
      x_array_LDKCreatureLimbDefinition_create(count);
  if (!list) return false;
  for (u32 i = 0; i < count; ++i)
  {
    const LDKCreatureLimbComponent *limb = ldk_ecs_component_get_const(
        children[i].entity, LDK_COMPONENT_TYPE_CREATURE_LIMB);
    if (!limb) goto fail;
    LDKCreatureLimbDefinition d = {0};
    definition_from_limb(&d, limb);
    /* Legacy children have no ID. Repair duplicate IDs from copied entities. */
    for (u32 j = 0; j < i; ++j)
      if (children[j].id == d.id) { d.id = 0; break; }
    if (!d.id && !creature_new_id(&last, &d.id)) goto fail;
    children[i].id = d.id;
    const char *name = ldk_ecs_entity_name_get(children[i].entity);
    x_smallstr_init(&d.name, name && *name ? name : "Limb");
    if (x_array_LDKCreatureLimbDefinition_add_ptr(list, &d) != XARRAY_OK)
      goto fail;
  }
  /* Commit only after the entire snapshot has been allocated. */
  for (u32 i = 0; i < count; ++i)
  {
    LDKCreatureLimbComponent *limb = ldk_ecs_component_get(
        children[i].entity, LDK_COMPONENT_TYPE_CREATURE_LIMB);
    limb->managed_limb_id = children[i].id;
  }
  if (c->limbs) x_array_destroy(c->limbs);
  c->limbs = list;
  c->next_limb_id = last;
  return true;

fail:
  x_array_destroy(list);
  return false;
}

void ldk_creature_editor_apply(LDKEntity entity, float dt)
{
  (void)dt;
  (void)ldk_creature_apply(entity);
}

void ldk_creature_editor_import_limbs(LDKEntity entity, float dt)
{
  (void)dt;
  (void)ldk_creature_import_limbs(entity);
}
