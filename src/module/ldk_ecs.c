#include "component/ldk_mesh_source.h"
#include <component/ldk_line.h>
#include <component/ldk_trail.h>
#include <component/ldk_text3d.h>
#include <component/ldk_instanced_mesh_source.h>
#include <component/ldk_particle_emitter.h>
#include <component/ldk_post_processing.h>
#include <component/ldk_audio_source.h>
#include <component/ldk_grass_interact.h>
#include <component/ldk_occlusion_reveal.h>
#include <component/ldk_terrain_follower.h>
#include <component/ldk_creature.h>
#include <component/ldk_spring_arm.h>
#include <component/ldk_character_controller.h>
#include <component/ldk_character_movement.h>
#include <component/ldk_collider.h>
#include <component/ldk_terrain_component.h>
#include <component/ldk_keyframe_animation_source.h>
#include <component/ldk_material_instance.h>
#include <module/ldk_system.h>
#include <module/ldk_ecs.h>
#include <module/ldk_entity.h>
#include <component/ldk_transform.h>
#include <component/ldk_camera.h>
#include <component/ldk_light.h>
#include <ldk.h>
#include <ldk_scene.h>
#include "../ldk_scene_internal.h"

#include <stdx/stdx_hashtable.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef LDK_DEFAULT_TRANSFORM_COUNT
#define LDK_DEFAULT_TRANSFORM_COUNT 64
#endif

#ifndef LDK_DEFAULT_CAMERA_COUNT
#define LDK_DEFAULT_CAMERA_COUNT 4
#endif

#ifndef LDK_DEFAULT_MESHSOURCE_COUNT
#define LDK_DEFAULT_MESHSOURCE_COUNT 4
#define LDK_DEFAULT_TEXT3D_COUNT 4
#endif

#ifndef LDK_DEFAULT_PARTICLE_EMITTER_COUNT
#define LDK_DEFAULT_PARTICLE_EMITTER_COUNT 16
#endif

#ifndef LDK_DEFAULT_POST_PROCESSING_COUNT
#define LDK_DEFAULT_POST_PROCESSING_COUNT 4
#endif

#ifndef LDK_DEFAULT_AUDIO_SOURCE_COUNT
#define LDK_DEFAULT_AUDIO_SOURCE_COUNT 16
#endif

#ifndef LDK_DEFAULT_GRASS_INTERACT_COUNT
#define LDK_DEFAULT_GRASS_INTERACT_COUNT 32
#endif

#ifndef LDK_DEFAULT_TERRAIN_FOLLOWER_COUNT
#define LDK_DEFAULT_TERRAIN_FOLLOWER_COUNT 32
#endif

#define LDK_DEFAULT_TERRAIN_COUNT 8

#define LDK_DEFAULT_KEYFRAME_ANIMATION_SOURCE_COUNT 16

X_HASHTABLE_TYPE_NAMED(u64, u32, grouping_slot);

typedef struct LDKRegisteredGrouping
{
  LDKGroupingDesc desc;
  char *name;
  u32 *component_types;
  LDKEntity *entities;
  u32 entity_count;
  u32 entity_capacity;
  XHashtable_grouping_slot *slots;
  LDKEntityGroup view;
} LDKRegisteredGrouping;

typedef struct LDKGroupingRegistryInternal
{
  LDKRegisteredGrouping **groupings;
  u32 count;
  u32 capacity;
  LDKEntity *dirty_entities;
  u32 dirty_count;
  u32 dirty_capacity;
  XHashtable_grouping_slot *dirty_set;
  bool rebuild_pending;
} LDKGroupingRegistryInternal;

typedef struct LDKGroupingBuildContext
{
  LDKECS *ecs;
  LDKRegisteredGrouping *grouping;
  bool ok;
} LDKGroupingBuildContext;

static LDKECS *s_ecs(void)
{
  return (LDKECS *)ldk_module_get(LDK_MODULE_ECS);
}

static LDKGroupingRegistryInternal *s_grouping_internal(LDKECS *ecs)
{
  return ecs ? (LDKGroupingRegistryInternal *)ecs->grouping_internal : NULL;
}

static u64 s_entity_key(LDKEntity entity)
{
  return ((u64)entity.version << 32u) | (u64)entity.index;
}

static char *s_string_copy(const char *source)
{
  char *copy;
  size_t length;

  if (!source)
  {
    return NULL;
  }

  length = strlen(source);
  if (length == SIZE_MAX)
  {
    return NULL;
  }

  copy = (char *)malloc(length + 1u);
  if (!copy)
  {
    return NULL;
  }

  memcpy(copy, source, length + 1u);
  return copy;
}

static bool s_grouping_registry_reserve(
    LDKGroupingRegistryInternal *internal, u32 min_capacity)
{
  LDKRegisteredGrouping **groupings;
  u32 capacity;

  if (!internal)
  {
    return false;
  }

  if (internal->capacity >= min_capacity)
  {
    return true;
  }

  capacity = internal->capacity ? internal->capacity : 8u;
  if (capacity < min_capacity && capacity <= UINT32_MAX / 2u)
  {
    capacity *= 2u;
  }
  while (capacity < min_capacity)
  {
    if (capacity > UINT32_MAX / 2u)
    {
      capacity = min_capacity;
      break;
    }
    capacity *= 2u;
  }

  if ((size_t)capacity > SIZE_MAX / sizeof(*groupings))
  {
    return false;
  }

  groupings = (LDKRegisteredGrouping **)realloc(
      internal->groupings, sizeof(*groupings) * (size_t)capacity);
  if (!groupings)
  {
    return false;
  }

  internal->groupings = groupings;
  internal->capacity = capacity;
  return true;
}

static bool s_grouping_entities_reserve(
    LDKRegisteredGrouping *grouping, u32 min_capacity)
{
  LDKEntity *entities;
  u32 capacity;

  if (!grouping)
  {
    return false;
  }

  if (grouping->entity_capacity >= min_capacity)
  {
    return true;
  }

  capacity = grouping->entity_capacity ? grouping->entity_capacity : 32u;
  if (capacity < min_capacity && capacity <= UINT32_MAX / 2u)
  {
    capacity *= 2u;
  }
  while (capacity < min_capacity)
  {
    if (capacity > UINT32_MAX / 2u)
    {
      capacity = min_capacity;
      break;
    }
    capacity *= 2u;
  }

  if ((size_t)capacity > SIZE_MAX / sizeof(*entities))
  {
    return false;
  }

  entities = (LDKEntity *)realloc(
      grouping->entities, sizeof(*entities) * (size_t)capacity);
  if (!entities)
  {
    return false;
  }

  grouping->entities = entities;
  grouping->entity_capacity = capacity;
  grouping->view.entities = grouping->entities;
  return true;
}

static bool s_grouping_dirty_reserve(
    LDKGroupingRegistryInternal *internal, u32 min_capacity)
{
  LDKEntity *entities;
  u32 capacity;

  if (!internal)
  {
    return false;
  }

  if (internal->dirty_capacity >= min_capacity)
  {
    return true;
  }

  capacity = internal->dirty_capacity ? internal->dirty_capacity : 64u;
  if (capacity < min_capacity && capacity <= UINT32_MAX / 2u)
  {
    capacity *= 2u;
  }
  while (capacity < min_capacity)
  {
    if (capacity > UINT32_MAX / 2u)
    {
      capacity = min_capacity;
      break;
    }
    capacity *= 2u;
  }

  if ((size_t)capacity > SIZE_MAX / sizeof(*entities))
  {
    return false;
  }

  entities = (LDKEntity *)realloc(
      internal->dirty_entities, sizeof(*entities) * (size_t)capacity);
  if (!entities)
  {
    return false;
  }

  internal->dirty_entities = entities;
  internal->dirty_capacity = capacity;
  return true;
}

static LDKRegisteredGrouping *s_grouping_find(
    LDKGroupingRegistryInternal *internal, u64 id)
{
  if (!internal || id == 0)
  {
    return NULL;
  }

  for (u32 i = 0; i < internal->count; ++i)
  {
    if (internal->groupings[i]->desc.id == id)
    {
      return internal->groupings[i];
    }
  }

  return NULL;
}

static const LDKRegisteredGrouping *s_grouping_find_const(
    const LDKGroupingRegistryInternal *internal, u64 id)
{
  return s_grouping_find((LDKGroupingRegistryInternal *)internal, id);
}

static bool s_grouping_matches_entity(
    LDKECS *ecs, const LDKRegisteredGrouping *grouping, LDKEntity entity)
{
  if (!ecs || !grouping || !ldk_entity_is_alive(&ecs->entity, entity) ||
      ldk_entity_internal_flags_has(
          &ecs->entity, entity, LDK_ENTITY_INTERNAL_EDITOR))
  {
    return false;
  }

  if (!grouping->desc.component_count)
  {
    return false;
  }
  for (u32 i = 0; i < grouping->desc.component_count; ++i)
  {
    if (!ldk_entity_component_has(
            &ecs->entity, entity, grouping->desc.component_types[i]) ||
        ldk_entity_component_flags_has(&ecs->entity, entity,
            grouping->desc.component_types[i],
            LDK_COMPONENT_INSTANCE_FLAG_DISABLED))
    {
      return false;
    }
  }

  return true;
}

static bool s_grouping_add_entity(
    LDKRegisteredGrouping *grouping, LDKEntity entity)
{
  u64 key;
  u32 slot;

  if (!grouping || !grouping->slots)
  {
    return false;
  }

  key = s_entity_key(entity);
  if (x_hashtable_grouping_slot_has(grouping->slots, key))
  {
    return true;
  }

  if (!s_grouping_entities_reserve(grouping, grouping->entity_count + 1u))
  {
    return false;
  }

  slot = grouping->entity_count;
  grouping->entities[slot] = entity;
  if (!x_hashtable_grouping_slot_set(grouping->slots, key, slot))
  {
    return false;
  }

  grouping->entity_count += 1u;
  grouping->view.entities = grouping->entities;
  grouping->view.count = grouping->entity_count;
  return true;
}

static bool s_grouping_remove_entity(
    LDKRegisteredGrouping *grouping, LDKEntity entity)
{
  u64 key;
  u32 slot;
  u32 last;

  if (!grouping || !grouping->slots)
  {
    return false;
  }

  key = s_entity_key(entity);
  if (!x_hashtable_grouping_slot_get(grouping->slots, key, &slot))
  {
    return true;
  }

  if (slot >= grouping->entity_count)
  {
    return false;
  }

  last = grouping->entity_count - 1u;
  if (slot != last)
  {
    LDKEntity moved = grouping->entities[last];
    grouping->entities[slot] = moved;
    if (!x_hashtable_grouping_slot_set(
            grouping->slots, s_entity_key(moved), slot))
    {
      return false;
    }
  }

  if (!x_hashtable_grouping_slot_remove(grouping->slots, key))
  {
    return false;
  }

  grouping->entity_count = last;
  grouping->view.count = grouping->entity_count;
  return true;
}

static bool s_grouping_sync_entity(
    LDKECS *ecs, LDKRegisteredGrouping *grouping, LDKEntity entity)
{
  if (s_grouping_matches_entity(ecs, grouping, entity))
  {
    return s_grouping_add_entity(grouping, entity);
  }
  return s_grouping_remove_entity(grouping, entity);
}

static bool s_grouping_build_entity(
    LDKEntity entity, LDKEntityInfo *info, void *user)
{
  LDKGroupingBuildContext *context = (LDKGroupingBuildContext *)user;
  (void)info;

  if (!context || !context->ok)
  {
    return false;
  }

  if (!s_grouping_sync_entity(context->ecs, context->grouping, entity))
  {
    context->ok = false;
    return false;
  }

  return true;
}

static void s_grouping_clear_membership(LDKRegisteredGrouping *grouping)
{
  if (!grouping || !grouping->slots)
  {
    return;
  }

  for (u32 i = 0; i < grouping->entity_count; ++i)
  {
    x_hashtable_grouping_slot_remove(
        grouping->slots, s_entity_key(grouping->entities[i]));
  }

  grouping->entity_count = 0;
  grouping->view.count = 0;
}

static bool s_grouping_rebuild(
    LDKECS *ecs, LDKRegisteredGrouping *grouping)
{
  LDKGroupingBuildContext context;

  if (!ecs || !grouping)
  {
    return false;
  }

  s_grouping_clear_membership(grouping);
  context.ecs = ecs;
  context.grouping = grouping;
  context.ok = true;
  ldk_entity_foreach(&ecs->entity, s_grouping_build_entity, &context);
  return context.ok;
}

static void s_grouping_destroy(LDKRegisteredGrouping *grouping)
{
  if (!grouping)
  {
    return;
  }

  x_hashtable_grouping_slot_destroy(grouping->slots);
  free(grouping->entities);
  free(grouping->component_types);
  free(grouping->name);
  free(grouping);
}

static LDKRegisteredGrouping *s_grouping_create(
    LDKECS *ecs, const LDKGroupingDesc *desc)
{
  LDKRegisteredGrouping *grouping;

  if (!ecs || !desc)
  {
    return NULL;
  }

  grouping = (LDKRegisteredGrouping *)calloc(1, sizeof(*grouping));
  if (!grouping)
  {
    return NULL;
  }

  grouping->name = s_string_copy(desc->name);
  grouping->slots = x_hashtable_grouping_slot_create();
  if (!grouping->name || !grouping->slots)
  {
    s_grouping_destroy(grouping);
    return NULL;
  }

  if (desc->component_count)
  {
    grouping->component_types =
        (u32 *)malloc(sizeof(u32) * (size_t)desc->component_count);
    if (!grouping->component_types)
    {
      s_grouping_destroy(grouping);
      return NULL;
    }
    memcpy(grouping->component_types, desc->component_types,
        sizeof(u32) * (size_t)desc->component_count);
  }

  grouping->desc.id = desc->id;
  grouping->desc.name = grouping->name;
  grouping->desc.component_types = grouping->component_types;
  grouping->desc.component_count = desc->component_count;
  grouping->view.grouping_id = desc->id;

  if (!s_grouping_rebuild(ecs, grouping))
  {
    s_grouping_destroy(grouping);
    return NULL;
  }

  return grouping;
}

static bool s_grouping_registry_initialize(LDKECS *ecs)
{
  LDKGroupingRegistryInternal *internal;

  if (!ecs || ecs->grouping_internal)
  {
    return false;
  }

  internal = (LDKGroupingRegistryInternal *)calloc(1, sizeof(*internal));
  if (!internal)
  {
    return false;
  }

  internal->dirty_set = x_hashtable_grouping_slot_create();
  if (!internal->dirty_set)
  {
    free(internal);
    return false;
  }

  ecs->grouping_internal = internal;
  return true;
}

static void s_grouping_registry_terminate(LDKECS *ecs)
{
  LDKGroupingRegistryInternal *internal = s_grouping_internal(ecs);

  if (!internal)
  {
    return;
  }

  for (u32 i = 0; i < internal->count; ++i)
  {
    s_grouping_destroy(internal->groupings[i]);
  }

  x_hashtable_grouping_slot_destroy(internal->dirty_set);
  free(internal->dirty_entities);
  free(internal->groupings);
  free(internal);
  ecs->grouping_internal = NULL;
}

static void s_grouping_entity_dirty(LDKECS *ecs, LDKEntity entity)
{
  LDKGroupingRegistryInternal *internal = s_grouping_internal(ecs);
  u64 key;

  if (!internal)
  {
    return;
  }

  key = s_entity_key(entity);
  if (x_hashtable_grouping_slot_has(internal->dirty_set, key))
  {
    return;
  }

  if (!s_grouping_dirty_reserve(internal, internal->dirty_count + 1u) ||
      !x_hashtable_grouping_slot_set(
          internal->dirty_set, key, internal->dirty_count))
  {
    internal->rebuild_pending = true;
    return;
  }

  internal->dirty_entities[internal->dirty_count++] = entity;
}

static void s_component_state_changed(void *user, LDKEntity entity)
{
  s_grouping_entity_dirty((LDKECS *)user, entity);
}

static bool s_grouping_flush(LDKECS *ecs)
{
  LDKGroupingRegistryInternal *internal = s_grouping_internal(ecs);
  bool rebuild;

  if (!ecs || !internal)
  {
    return false;
  }

  rebuild = internal->rebuild_pending;
  if (!rebuild)
  {
    for (u32 dirty_index = 0; dirty_index < internal->dirty_count;
         ++dirty_index)
    {
      LDKEntity entity = internal->dirty_entities[dirty_index];
      for (u32 grouping_index = 0; grouping_index < internal->count;
           ++grouping_index)
      {
        if (!s_grouping_sync_entity(
                ecs, internal->groupings[grouping_index], entity))
        {
          rebuild = true;
          break;
        }
      }

      if (rebuild)
      {
        break;
      }
    }
  }

  if (rebuild)
  {
    for (u32 i = 0; i < internal->count; ++i)
    {
      if (!s_grouping_rebuild(ecs, internal->groupings[i]))
      {
        internal->rebuild_pending = true;
        return false;
      }
    }
  }

  for (u32 i = 0; i < internal->dirty_count; ++i)
  {
    x_hashtable_grouping_slot_remove(
        internal->dirty_set, s_entity_key(internal->dirty_entities[i]));
  }
  internal->dirty_count = 0;
  internal->rebuild_pending = false;
  return true;
}

static bool s_grouping_callback_sync(void *user)
{
  return s_grouping_flush((LDKECS *)user);
}

static bool s_grouping_runtime_reset(LDKECS *ecs)
{
  LDKGroupingRegistryInternal *internal = s_grouping_internal(ecs);
  XHashtable_grouping_slot *new_dirty_set = NULL;
  XHashtable_grouping_slot **new_slots = NULL;

  if (!ecs || !internal)
  {
    return false;
  }

  /*
   * Grouping definitions live with the ECS registry, but membership is derived
   * scene/runtime state. A full scene clear must not carry entity handles,
   * slot maps, or pending dirty handles into the next scene instance. Build
   * replacement hash tables first so a failed reset leaves the old state
   * intact instead of partially clearing the registry.
   */
  new_dirty_set = x_hashtable_grouping_slot_create();
  if (!new_dirty_set)
  {
    return false;
  }

  if (internal->count)
  {
    new_slots = (XHashtable_grouping_slot **)calloc(
        internal->count, sizeof(*new_slots));
    if (!new_slots)
    {
      x_hashtable_grouping_slot_destroy(new_dirty_set);
      return false;
    }

    for (u32 i = 0; i < internal->count; ++i)
    {
      new_slots[i] = x_hashtable_grouping_slot_create();
      if (!new_slots[i])
      {
        for (u32 j = 0; j < i; ++j)
        {
          x_hashtable_grouping_slot_destroy(new_slots[j]);
        }
        free(new_slots);
        x_hashtable_grouping_slot_destroy(new_dirty_set);
        return false;
      }
    }
  }

  x_hashtable_grouping_slot_destroy(internal->dirty_set);
  internal->dirty_set = new_dirty_set;
  internal->dirty_count = 0;
  internal->rebuild_pending = false;

  for (u32 i = 0; i < internal->count; ++i)
  {
    LDKRegisteredGrouping *grouping = internal->groupings[i];
    x_hashtable_grouping_slot_destroy(grouping->slots);
    grouping->slots = new_slots[i];
    grouping->entity_count = 0;
    grouping->view.entities = grouping->entities;
    grouping->view.count = 0;
  }

  free(new_slots);
  return true;
}

static void s_grouping_systems_unbind_group(
    LDKECS *ecs, const LDKEntityGroup *group)
{
  u32 count;

  if (!ecs || !group)
  {
    return;
  }

  count = ldk_system_registry_count(&ecs->system);
  for (u32 i = 0; i < count; ++i)
  {
    LDKSystemDesc desc = {0};
    if (ldk_system_registry_at(&ecs->system, i, &desc) &&
        ldk_system_registry_system_group_get(&ecs->system, desc.id) == group)
    {
      ldk_system_registry_system_group_set(&ecs->system, desc.id, NULL);
    }
  }
}

typedef struct LDKECSEntityForeachContext
{
  bool (*fn)(LDKEntity entity, void *user);
  void *user;
} LDKECSEntityForeachContext;

typedef struct LDKECSComponentTypeAtContext
{
  LDKEntity entity;
  u32 component_index;
  u32 *out_component_type;
  bool found;
} LDKECSComponentTypeAtContext;

static bool s_ecs_entity_foreach_adapter(
    LDKEntity entity, LDKEntityInfo *info, void *user)
{
  LDKECSEntityForeachContext *context =
      (LDKECSEntityForeachContext *)user;

  (void)info;

  if (!context || !context->fn)
  {
    return false;
  }

  return context->fn(entity, context->user);
}

static bool s_ecs_entity_component_type_at_adapter(
    LDKEntity entity, LDKEntityInfo *info, void *user)
{
  LDKECSComponentTypeAtContext *context =
      (LDKECSComponentTypeAtContext *)user;

  if (!context || !info)
  {
    return false;
  }

  if (entity.index != context->entity.index ||
      entity.version != context->entity.version)
  {
    return true;
  }

  if (context->component_index >= info->components.component_count)
  {
    return false;
  }

  *context->out_component_type =
      info->components.component_type[context->component_index];
  context->found = true;
  return false;
}



// ---------------------------------------------------------------------------
// ECS lifecycle
// ---------------------------------------------------------------------------

bool ldk_ecs_initialize(
    LDKECS *context, u32 entity_page_capacity, u32 entity_initial_pages)
{
  LDKEntityRegistry *entity_registry;
  LDKComponentRegistry *component_registry;
  LDKSystemRegistry *system_registry;
  bool error = false;

  if (!context)
  {
    return false;
  }

  entity_registry = &context->entity;
  component_registry = &context->component;
  system_registry = &context->system;
  context->grouping_internal = NULL;

  if (!ldk_entity_module_initialize(
          entity_registry, entity_page_capacity, entity_initial_pages))
  {
    return false;
  }

  if (!ldk_component_registry_initialize(component_registry))
  {
    ldk_entity_module_terminate(entity_registry);
    return false;
  }

  if (!ldk_system_registry_initialize(system_registry))
  {
    ldk_component_registry_terminate(component_registry);
    ldk_entity_module_terminate(entity_registry);
    return false;
  }

  if (!s_grouping_registry_initialize(context))
  {
    ldk_system_registry_terminate(system_registry);
    ldk_component_registry_terminate(component_registry);
    ldk_entity_module_terminate(entity_registry);
    return false;
  }

  context->entity.component_state_changed = s_component_state_changed;
  context->entity.component_state_user = context;

  if (!ldk_system_registry_callback_sync_set(
          system_registry, s_grouping_callback_sync, context))
  {
    s_grouping_registry_terminate(context);
    ldk_system_registry_terminate(system_registry);
    ldk_component_registry_terminate(component_registry);
    ldk_entity_module_terminate(entity_registry);
    return false;
  }

  LDKComponentDesc lights[] = {
      ldk_point_light_component_desc(16),
      ldk_spot_light_component_desc(16),
      ldk_directional_light_component_desc(4)};
  for (u32 i = 0; i < 3; i++)
  {
    if (!ldk_component_register(&context->component, &lights[i]))
    {
      ldk_log_error("Failed to register component: %s.", lights[i].name);
      error = true;
    }
  }

  // Register internal components
  LDKComponentDesc transform_component_desc =
      ldk_transform_component_desc(LDK_DEFAULT_TRANSFORM_COUNT);
  if (!ldk_component_register(&context->component, &transform_component_desc))
  {
    ldk_log_error("Failed to register component: Transform.");
    error = true;
  }

  LDKComponentDesc camera_component_desc =
      ldk_camera_component_desc(LDK_DEFAULT_CAMERA_COUNT);
  if (!ldk_component_register(&context->component, &camera_component_desc))
  {
    ldk_log_error("Failed to register component: Camera.");
    error = true;
  }

  LDKComponentDesc post_processing_component_desc =
      ldk_post_processing_component_desc(LDK_DEFAULT_POST_PROCESSING_COUNT);
  if (!ldk_component_register(
          &context->component, &post_processing_component_desc))
  {
    ldk_log_error("Failed to register component: PostProcessing.");
    error = true;
  }

  LDKComponentDesc meshsource_component_desc =
      ldk_mesh_source_component_desc(LDK_DEFAULT_MESHSOURCE_COUNT);
  if (!ldk_component_register(&context->component, &meshsource_component_desc))
  {
    ldk_log_error("Failed to register component: MeshSource.");
    error = true;
  }

  LDKComponentDesc line_component_desc =
      ldk_line_component_desc(LDK_DEFAULT_MESHSOURCE_COUNT);
  if (!ldk_component_register(&context->component, &line_component_desc))
  {
    ldk_log_error("Failed to register component: Line.");
    error = true;
  }

  LDKComponentDesc trail_component_desc =
      ldk_trail_component_desc(LDK_DEFAULT_MESHSOURCE_COUNT);
  if (!ldk_component_register(&context->component, &trail_component_desc))
  {
    ldk_log_error("Failed to register component: Trail.");
    error = true;
  }

  LDKComponentDesc material_instance_desc =
      ldk_material_instance_component_desc(LDK_DEFAULT_MESHSOURCE_COUNT);
  if (!ldk_component_register(&context->component, &material_instance_desc))
  {
    ldk_log_error("Failed to register component: MaterialInstance.");
    error = true;
  }

  LDKComponentDesc text3d_component_desc =
      ldk_text3d_component_desc(LDK_DEFAULT_TEXT3D_COUNT);
  if (!ldk_component_register(&context->component, &text3d_component_desc))
  {
    ldk_log_error("Failed to register component: Text3D.");
    error = true;
  }

  LDKComponentDesc instanced_desc =
      ldk_instanced_mesh_source_component_desc(LDK_DEFAULT_MESHSOURCE_COUNT);
  if (!ldk_component_register(&context->component, &instanced_desc))
  {
    ldk_log_error("Failed to register component: InstancedMeshSource.");
    error = true;
  }

  LDKComponentDesc particle_emitter_desc =
      ldk_particle_emitter_component_desc(LDK_DEFAULT_PARTICLE_EMITTER_COUNT);
  if (!ldk_component_register(&context->component, &particle_emitter_desc))
  {
    ldk_log_error("Failed to register component: ParticleEmitter.");
    error = true;
  }

  LDKComponentDesc audio_source_desc =
      ldk_audio_source_component_desc(LDK_DEFAULT_AUDIO_SOURCE_COUNT);
  if (!ldk_component_register(&context->component, &audio_source_desc))
  {
    ldk_log_error("Failed to register component: AudioSource.");
    error = true;
  }

  LDKComponentDesc grass_interact_desc =
      ldk_grass_interact_component_desc(LDK_DEFAULT_GRASS_INTERACT_COUNT);
  if (!ldk_component_register(&context->component, &grass_interact_desc))
  {
    ldk_log_error("Failed to register component: GrassInteractComponent.");
    error = true;
  }

  LDKComponentDesc occlusion_reveal_desc =
      ldk_occlusion_reveal_component_desc(4);
  if (!ldk_component_register(&context->component, &occlusion_reveal_desc))
  {
    ldk_log_error("Failed to register component: OcclusionRevealComponent.");
    error = true;
  }

  LDKComponentDesc terrain_component_desc =
      ldk_terrain_component_desc(LDK_DEFAULT_TERRAIN_COUNT);
  if (!ldk_component_register(&context->component, &terrain_component_desc))
  {
    ldk_log_error("Failed to register component: Terrain.\n");
    error = true;
  }

  LDKComponentDesc terrain_follower_desc =
      ldk_terrain_follower_component_desc(LDK_DEFAULT_TERRAIN_FOLLOWER_COUNT);
  if (!ldk_component_register(&context->component, &terrain_follower_desc))
  {
    ldk_log_error("Failed to register component: TerrainFollower.\n");
    error = true;
  }

  LDKComponentDesc creature_desc = ldk_creature_component_desc(16);
  if (!ldk_component_register(&context->component, &creature_desc))
  {
    ldk_log_error("Failed to register component: creature.\n");
    error = true;
  }

  LDKComponentDesc creature_limb_desc = ldk_creature_limb_component_desc(64);
  if (!ldk_component_register(&context->component, &creature_limb_desc))
  {
    ldk_log_error("Failed to register component: creature_limb.\n");
    error = true;
  }

  LDKComponentDesc creature_socket_desc = ldk_creature_socket_component_desc(16);
  if (!ldk_component_register(&context->component, &creature_socket_desc))
  {
    ldk_log_error("Failed to register component: creature_socket.\n");
    error = true;
  }

  LDKComponentDesc creature_chain_desc = ldk_creature_chain_component_desc(16);
  if (!ldk_component_register(&context->component, &creature_chain_desc))
  {
    ldk_log_error("Failed to register component: creature_chain.\n");
    error = true;
  }

  LDKComponentDesc creature_chain_node_desc = ldk_creature_chain_node_component_desc(128);
  if (!ldk_component_register(&context->component, &creature_chain_node_desc))
  {
    ldk_log_error("Failed to register component: creature_chain_node.\n");
    error = true;
  }

  LDKComponentDesc spring_arm_desc = ldk_spring_arm_component_desc(4);
  if (!ldk_component_register(&context->component, &spring_arm_desc))
  {
    ldk_log_error("Failed to register component: SpringArm.\n");
    error = true;
  }

  LDKComponentDesc collider_desc = ldk_collider_component_desc(16);
  if (!ldk_component_register(&context->component, &collider_desc))
  {
    ldk_log_error("Failed to register component: Collider.");
    error = true;
  }

  LDKComponentDesc movement_desc = ldk_character_movement_component_desc(4);
  if (!ldk_component_register(&context->component, &movement_desc))
  {
    ldk_log_error("Failed to register component: CharacterMovement.");
    error = true;
  }

  LDKComponentDesc controller_desc =
      ldk_character_controller_component_desc(4);
  if (!ldk_component_register(&context->component, &controller_desc))
  {
    ldk_log_error("Failed to register component: CharacterController.");
    error = true;
  }

  LDKComponentDesc keyframe_source_desc =
      ldk_keyframe_animation_source_component_desc(
          LDK_DEFAULT_KEYFRAME_ANIMATION_SOURCE_COUNT);
  if (!ldk_component_register(&context->component, &keyframe_source_desc))
  {
    ldk_log_error("Failed to register component: KeyFrameAnimationSource.");
    error = true;
  }

  if (error)
  {
    s_grouping_registry_terminate(context);
    ldk_component_registry_terminate(&context->component);
    ldk_entity_module_terminate(&context->entity);
    ldk_system_registry_terminate(&context->system);
    return false;
  }

  return true;
}

void ldk_ecs_terminate(void)
{
  LDKECS *ecs = s_ecs();
  LDKEntityRegistry *entity_registry = ldk_ecs_entity_registry_get();
  LDKComponentRegistry *component_registry = ldk_ecs_component_registry_get();
  LDKSystemRegistry *system_registry = ldk_ecs_system_registry_get();

  if (system_registry)
  {
    ldk_system_registry_terminate(system_registry);
  }

  if (ecs)
  {
    s_grouping_registry_terminate(ecs);
  }

  if (component_registry)
  {
    /* Registry storage teardown does not invoke component callbacks. Release
     * mesh-owned renderer resources while their owners and renderer live.
     * Do not detach here: iteration must not swap/remove store entries.
     */
    const u32 mesh_types[] = {LDK_COMPONENT_TYPE_MESH_SOURCE,
        LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE, LDK_COMPONENT_TYPE_LINE};
    for (u32 type_index = 0; type_index < 3; ++type_index)
    {
      XArray *owners = ldk_component_owners_get(
          component_registry, mesh_types[type_index]);
      if (owners && entity_registry)
      {
        for (u32 i = 0; i < x_array_count(owners); i++)
        {
          LDKEntity *owner = x_array_get(owners, i);
          ldk_component_destroy_data(component_registry, entity_registry,
              *owner, mesh_types[type_index], i);
        }
      }
    }

    XArray *particle_owners = ldk_component_owners_get(
        component_registry, LDK_COMPONENT_TYPE_PARTICLE_EMITTER);
    if (particle_owners && entity_registry)
    {
      for (u32 i = 0; i < x_array_count(particle_owners); ++i)
      {
        LDKEntity *owner = x_array_get(particle_owners, i);
        ldk_component_destroy_data(component_registry, entity_registry,
            *owner, LDK_COMPONENT_TYPE_PARTICLE_EMITTER, i);
      }
    }
    XArray *trail_owners = ldk_component_owners_get(
        component_registry, LDK_COMPONENT_TYPE_TRAIL);
    if (trail_owners && entity_registry)
    {
      for (u32 i = 0; i < x_array_count(trail_owners); ++i)
      {
        LDKEntity *owner = x_array_get(trail_owners, i);
        ldk_component_destroy_data(component_registry, entity_registry,
            *owner, LDK_COMPONENT_TYPE_TRAIL, i);
      }
    }
    ldk_component_registry_terminate(component_registry);
  }

  if (entity_registry)
  {
    ldk_entity_module_terminate(entity_registry);
  }
}

bool ldk_ecs_grouping_runtime_reset(void)
{
  LDKECS *ecs = s_ecs();

  if (!ecs || ldk_system_registry_is_busy(&ecs->system))
  {
    return false;
  }

  return s_grouping_runtime_reset(ecs);
}

// ---------------------------------------------------------------------------
// Entity lifecycle
// ---------------------------------------------------------------------------

LDKEntity ldk_ecs_entity_create(void)
{
  LDKECS *ecs = s_ecs();
  LDKEntityRegistry *entity_registry = ldk_ecs_entity_registry_get();
  LDKComponentRegistry *component_registry = ldk_ecs_component_registry_get();

  if (!ecs || !entity_registry || !component_registry)
  {
    return x_handle_null();
  }

  LDKEntity entity = ldk_entity_create(entity_registry);

  if (x_handle_is_null(entity))
  {
    return entity;
  }

  // Entities always have a transform component
  if (!ldk_entity_component_add(entity_registry, component_registry, entity,
          LDK_COMPONENT_TYPE_TRANSFORM, NULL))
  {
    ldk_entity_destroy(entity_registry, entity);
    return x_handle_null();
  }

  s_grouping_entity_dirty(ecs, entity);
  return entity;
}

void ldk_ecs_entity_destroy(LDKEntity entity)
{
  LDKECS *ecs = s_ecs();
  LDKEntityRegistry *entity_registry = ldk_ecs_entity_registry_get();
  LDKComponentRegistry *component_registry = ldk_ecs_component_registry_get();

  if (!ecs || !entity_registry || !component_registry)
  {
    return;
  }

  if (!ldk_entity_is_alive(entity_registry, entity))
  {
    return;
  }

  ldk_component_registry_remove_all(component_registry, entity_registry, entity);
  ldk_entity_destroy(entity_registry, entity);
  s_grouping_entity_dirty(ecs, entity);
}

LDKEntity ldk_ecs_prefab_instantiate(LDKAssetPrefab prefab)
{
  LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  const LDKAssetPrefabData *data;
  LDKSceneResult result;

  ldk_scene_result_clear(&result);
  data = assets ? ldk_asset_manager_prefab_get_const(assets, prefab) : NULL;
  if (!data || !data->source)
  {
    ldk_scene_result_set_error(&result, "invalid prefab asset handle");
    return x_handle_null();
  }

  LDKEntity root = ldki_prefab_instantiate_tml(data->source, &result);
#ifdef LDK_EDITOR
  /* Preserve the asset origin on the instance root, not on its children.
   * The scene writer persists the asset path instead of this handle. */
  if (!x_handle_is_null(root))
  {
    LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
    LDKEntityInfo *info = registry ? ldk_entity_info_get(registry, root) : NULL;
    if (info)
    {
      info->prefab_source = prefab.h;
      info->prefab_source_valid = true;
    }
  }
#endif
  return root;
}

// ---------------------------------------------------------------------------
// Component management
// ---------------------------------------------------------------------------

void *ldk_ecs_component_add(
    LDKEntity entity, u32 component_type, const void *initial_value)
{
  LDKECS *ecs = s_ecs();
  LDKEntityRegistry *entity_registry = ldk_ecs_entity_registry_get();
  LDKComponentRegistry *component_registry = ldk_ecs_component_registry_get();
  void *component;

  // We disallow attaching TRANSFORMS via this facade since it always attaches a
  // transform when creating an entity in ldk_ecs_entity_create().
  if (component_type == LDK_COMPONENT_TYPE_TRANSFORM)
  {
    return NULL;
  }

  if (!ecs || !entity_registry || !component_registry)
  {
    return NULL;
  }

  component = ldk_entity_component_add(entity_registry, component_registry,
      entity, component_type, initial_value);
  if (component)
  {
    s_grouping_entity_dirty(ecs, entity);
  }
  return component;
}

void *ldk_ecs_component_get(LDKEntity entity, u32 component_type)
{
  LDKEntityRegistry *entity_registry = ldk_ecs_entity_registry_get();
  LDKComponentRegistry *component_registry = ldk_ecs_component_registry_get();

  if (!entity_registry || !component_registry)
  {
    return NULL;
  }

  return ldk_entity_component_get(
      entity_registry, component_registry, entity, component_type);
}

const void *ldk_ecs_component_get_const(LDKEntity entity, u32 component_type)
{
  return (const void *)ldk_ecs_component_get(entity, component_type);
}

bool ldk_ecs_entity_foreach(
    bool (*fn)(LDKEntity entity, void *user), void *user)
{
  LDKEntityRegistry *entity_registry = ldk_ecs_entity_registry_get();
  LDKECSEntityForeachContext context;

  if (!entity_registry || !fn)
  {
    return false;
  }

  context.fn = fn;
  context.user = user;

  ldk_entity_foreach(entity_registry, s_ecs_entity_foreach_adapter, &context);
  return true;
}

u32 ldk_ecs_entity_component_count(LDKEntity entity)
{
  LDKEntityRegistry *entity_registry = ldk_ecs_entity_registry_get();

  if (!entity_registry)
  {
    return 0;
  }

  return ldk_entity_component_count(entity_registry, entity);
}

bool ldk_ecs_entity_component_type_at(
    LDKEntity entity, u32 component_index, u32 *out_component_type)
{
  LDKEntityRegistry *entity_registry = ldk_ecs_entity_registry_get();
  LDKECSComponentTypeAtContext context;

  if (out_component_type)
  {
    *out_component_type = 0;
  }

  if (!entity_registry || !out_component_type)
  {
    return false;
  }

  context.entity = entity;
  context.component_index = component_index;
  context.out_component_type = out_component_type;
  context.found = false;

  ldk_entity_foreach(
      entity_registry, s_ecs_entity_component_type_at_adapter, &context);
  return context.found;
}

const char *ldk_ecs_entity_name_get(LDKEntity entity)
{
  LDKEntityRegistry *entity_registry = ldk_ecs_entity_registry_get();

  if (!entity_registry)
  {
    return NULL;
  }

  return ldk_entity_name_get(entity_registry, entity);
}

bool ldk_ecs_entity_name_set(LDKEntity entity, const char *name)
{
  LDKEntityRegistry *entity_registry = ldk_ecs_entity_registry_get();

  if (!entity_registry)
  {
    return false;
  }

  return ldk_entity_name_set(entity_registry, entity, name);
}

u64 ldk_ecs_entity_name_hash_get(LDKEntity entity)
{
  return ldk_entity_name_hash_get(ldk_ecs_entity_registry_get(), entity);
}

bool ldk_ecs_entity_layer_set(LDKEntity entity, u32 layer)
{
  return ldk_entity_layer_set(ldk_ecs_entity_registry_get(), entity, layer);
}

u8 ldk_ecs_entity_layer_get(LDKEntity entity)
{
  return ldk_entity_layer_get(ldk_ecs_entity_registry_get(), entity);
}

u16 ldk_ecs_entity_layer_mask_get(LDKEntity entity)
{
  return ldk_entity_layer_mask_get(ldk_ecs_entity_registry_get(), entity);
}

bool ldk_ecs_entity_is_alive(LDKEntity entity)
{
  return ldk_entity_is_alive(ldk_ecs_entity_registry_get(), entity);
}

typedef struct LDKECSEntityFindContext
{
  LDKEntity entity;
  u64 name_hash;
  u32 component_type;
  bool by_component;
} LDKECSEntityFindContext;

static bool s_ecs_entity_find(LDKEntity entity, LDKEntityInfo *info, void *user)
{
  LDKECSEntityFindContext *context = user;
  if (info->internal_flags &
      (LDK_ENTITY_INTERNAL_EDITOR | LDK_ENTITY_INTERNAL_PENDING_DELETE))
  {
    return true;
  }
  if (context->by_component ?
          ldk_entity_component_has(ldk_ecs_entity_registry_get(), entity, context->component_type) :
          info->name_hash == context->name_hash)
  {
    context->entity = entity;
    return false;
  }
  return true;
}

LDKEntity ldk_ecs_entity_find_by_name_hash(u64 hash)
{
  LDKECSEntityFindContext context = {.entity = x_handle_null(), .name_hash = hash};
  if (hash)
  {
    ldk_entity_foreach(ldk_ecs_entity_registry_get(), s_ecs_entity_find, &context);
  }
  return context.entity;
}

LDKEntity ldk_ecs_entity_find_by_name(const char *name)
{
  return ldk_ecs_entity_find_by_name_hash(ldk_entity_name_hash(name));
}

LDKEntity ldk_ecs_entity_find_by_component(u32 component_type)
{
  LDKECSEntityFindContext context = {.entity = x_handle_null(),
      .component_type = component_type, .by_component = true};
  ldk_entity_foreach(ldk_ecs_entity_registry_get(), s_ecs_entity_find, &context);
  return context.entity;
}

bool ldk_ecs_entity_name_hash_set(LDKEntity entity, u64 hash)
{
  return ldk_entity_name_hash_set(
      ldk_ecs_entity_registry_get(), entity, hash);
}

bool ldk_ecs_component_remove(LDKEntity entity, u32 component_type)
{
  LDKECS *ecs = s_ecs();
  LDKEntityRegistry *entity_registry = ldk_ecs_entity_registry_get();
  LDKComponentRegistry *component_registry = ldk_ecs_component_registry_get();
  bool removed;

  // Transform components can not be removed
  if (component_type == LDK_COMPONENT_TYPE_TRANSFORM)
  {
    return false;
  }

  if (!ecs || !entity_registry || !component_registry)
  {
    return false;
  }

  removed = ldk_entity_component_remove(
      entity_registry, component_registry, entity, component_type);
  if (removed)
  {
    s_grouping_entity_dirty(ecs, entity);
  }
  return removed;
}

bool ldk_ecs_component_register(const LDKComponentDesc *desc)
{
  LDKComponentRegistry *component_registry = ldk_ecs_component_registry_get();

  if (!component_registry)
  {
    return false;
  }
  return ldk_component_register(component_registry, desc);
}

// ---------------------------------------------------------------------------
// Grouping management
// ---------------------------------------------------------------------------

static bool s_grouping_types_sort(const u32 *types, u32 count, u32 *sorted)
{
  if (count > LDK_ENTITY_MAX_COMPONENTS || (count && !types))
  {
    return false;
  }
  for (u32 i = 0; i < count; ++i)
  {
    u32 type = ldki_builtin_component_type_from_serialized(types[i]);
    if (!type)
    {
      return false;
    }
    u32 j = i;
    while (j && sorted[j - 1] > type)
    {
      sorted[j] = sorted[j - 1];
      --j;
    }
    sorted[j] = type;
  }
  for (u32 i = 1; i < count; ++i)
  {
    if (sorted[i] == sorted[i - 1])
    {
      return false;
    }
  }
  return true;
}

u64 ldk_ecs_grouping_id(const u32 *types, u32 count)
{
  u32 sorted[LDK_ENTITY_MAX_COMPONENTS];
  u64 hash = UINT64_C(14695981039346656037);
  if (!count || !s_grouping_types_sort(types, count, sorted))
  {
    return 0;
  }
  /* FNV-1a, fixed byte order independent of host architecture. */
  for (u32 i = 0; i <= count; ++i)
  {
    u32 value = i ? sorted[i - 1] : count;
    for (u32 byte = 0; byte < 4; ++byte)
    {
      hash ^= (value >> (byte * 8)) & 255u;
      hash *= UINT64_C(1099511628211);
    }
  }
  return hash ? hash : UINT64_C(1);
}

bool ldk_ecs_grouping_register(const LDKGroupingDesc *desc)
{
  LDKECS *ecs = (LDKECS *)ldk_module_get(LDK_MODULE_ECS);
  LDKGroupingRegistryInternal *internal = s_grouping_internal(ecs);
  u32 sorted[LDK_ENTITY_MAX_COMPONENTS];
  if (!ecs || !internal || !desc || ldk_system_registry_is_busy(&ecs->system) ||
      !s_grouping_types_sort(
          desc->component_types, desc->component_count, sorted))
  {
    ldk_log_error("Invalid grouping requirements.\n");
    return false;
  }
  if (!desc->component_count)
  {
    return true;
  }
  LDKGroupingDesc canonical = *desc;
  canonical.id = ldk_ecs_grouping_id(sorted, desc->component_count);
  canonical.component_types = sorted;
  canonical.name = desc->name && desc->name[0] ? desc->name : "Automatic";
  for (u32 i = 0; i < canonical.component_count; ++i)
  {
    if (!ldk_component_is_registered(&ecs->component, sorted[i]))
    {
      ldk_log_error("Grouping %s requires unregistered component 0x%08x.\n",
          canonical.name, sorted[i]);
      return false;
    }
  }
  LDKRegisteredGrouping *existing = s_grouping_find(internal, canonical.id);
  if (existing)
  {
    if (existing->desc.component_count == canonical.component_count &&
        memcmp(existing->component_types, sorted,
            sizeof(u32) * canonical.component_count) == 0)
    {
      return true;
    }
    ldk_log_error("Grouping hash collision.\n");
    return false;
  }
  if (!s_grouping_registry_reserve(internal, internal->count + 1u))
  {
    return false;
  }
  LDKRegisteredGrouping *grouping = s_grouping_create(ecs, &canonical);
  if (!grouping)
  {
    return false;
  }
  internal->groupings[internal->count++] = grouping;
  return true;
}


bool ldk_ecs_grouping_unregister(u64 id)
{
  LDKECS *ecs = s_ecs();
  LDKGroupingRegistryInternal *internal = s_grouping_internal(ecs);

  if (!ecs || !internal || id == 0 || ldk_game_instance_is_started() ||
      ldk_system_registry_is_busy(&ecs->system))
  {
    return false;
  }

  for (u32 i = 0; i < internal->count; ++i)
  {
    if (internal->groupings[i]->desc.id == id)
    {
      for (u32 n = 0; n < ldk_system_registry_count(&ecs->system); ++n)
      {
        LDKSystemDesc system = {0};
        if (ldk_system_registry_at(&ecs->system, n, &system) &&
            ldk_ecs_grouping_id(
                system.component_types, system.component_count) == id)
        {
          ldk_log_error(
              "Cannot remove a grouping required by a registered system.\n");
          return false;
        }
      }
      s_grouping_systems_unbind_group(ecs, &internal->groupings[i]->view);
      s_grouping_destroy(internal->groupings[i]);
      memmove(&internal->groupings[i], &internal->groupings[i + 1u],
          sizeof(*internal->groupings) *
              (size_t)(internal->count - i - 1u));
      internal->count -= 1u;
      return true;
    }
  }

  return false;
}

bool ldk_ecs_grouping_find_by_id(u64 id, LDKGroupingDesc *out)
{
  LDKECS *ecs = s_ecs();
  const LDKGroupingRegistryInternal *internal = s_grouping_internal(ecs);
  const LDKRegisteredGrouping *grouping;

  if (!out)
  {
    return false;
  }

  grouping = s_grouping_find_const(internal, id);
  if (!grouping)
  {
    return false;
  }

  *out = grouping->desc;
  return true;
}

u32 ldk_ecs_grouping_count(void)
{
  LDKECS *ecs = s_ecs();
  const LDKGroupingRegistryInternal *internal = s_grouping_internal(ecs);
  return internal ? internal->count : 0;
}

bool ldk_ecs_grouping_at(u32 index, LDKGroupingDesc *out)
{
  LDKECS *ecs = s_ecs();
  const LDKGroupingRegistryInternal *internal = s_grouping_internal(ecs);

  if (!internal || !out || index >= internal->count)
  {
    return false;
  }

  *out = internal->groupings[index]->desc;
  return true;
}

const LDKEntityGroup *ldk_ecs_grouping_get(u64 id)
{
  static const LDKEntityGroup empty = {0};
  if (!id)
  {
    return &empty;
  }
  LDKECS *ecs = s_ecs();
  LDKGroupingRegistryInternal *internal = s_grouping_internal(ecs);
  LDKRegisteredGrouping *grouping;

  if (!ecs || !internal || id == 0)
  {
    return NULL;
  }

  if (!ldk_system_registry_is_busy(&ecs->system) && !s_grouping_flush(ecs))
  {
    return NULL;
  }

  grouping = s_grouping_find(internal, id);
  return grouping ? &grouping->view : NULL;
}

// ---------------------------------------------------------------------------
// System management
// ---------------------------------------------------------------------------

bool ldk_ecs_system_register(const LDKSystemDesc *desc)
{
  LDKECS *ecs = s_ecs();
  LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
  u32 sorted[LDK_ENTITY_MAX_COMPONENTS];
  if (!ecs || !registry || !desc ||
      !s_grouping_types_sort(
          desc->component_types, desc->component_count, sorted))
  {
    ldk_log_error("Invalid system requirements.\n");
    return false;
  }
  u64 grouping_id = ldk_ecs_grouping_id(sorted, desc->component_count);
  bool existed = !grouping_id ||
      s_grouping_find(s_grouping_internal(ecs), grouping_id) != NULL;
  if (!ldk_system_registry_register(registry, desc))
  {
    ldk_log_error("Failed to register system descriptor %s.\n",
        desc->name ? desc->name : "<unnamed>");
    return false;
  }
  LDKGroupingDesc grouping = {0};
  grouping.name = desc->name;
  grouping.component_types = sorted;
  grouping.component_count = desc->component_count;
  if (!ldk_ecs_grouping_register(&grouping))
  {
    ldk_system_registry_unregister(registry, desc->id);
    return false;
  }
  const LDKEntityGroup *group = ldk_ecs_grouping_get(grouping_id);
  if (!group ||
      !ldk_system_registry_system_group_set(registry, desc->id, group))
  {
    ldk_system_registry_unregister(registry, desc->id);
    if (!existed)
    {
      ldk_ecs_grouping_unregister(grouping_id);
    }
    return false;
  }
  return true;
}


bool ldk_ecs_system_unregister(u64 id)
{
  LDKSystemRegistry *system_registry = ldk_ecs_system_registry_get();

  if (!system_registry)
  {
    return false;
  }

  return ldk_system_registry_unregister(system_registry, id);
}

bool ldk_ecs_system_start(u64 id)
{
  LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
  return registry && ldk_system_registry_system_start(registry, id);
}

bool ldk_ecs_system_stop(u64 id)
{
  LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
  return registry && ldk_system_registry_system_stop(registry, id);
}

bool ldk_ecs_system_is_started(u64 id)
{
  LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
  return registry && ldk_system_registry_system_is_started(registry, id);
}

u64 ldk_ecs_system_find_by_name(const char *name)
{
  LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
  if (!registry || !name || !name[0])
  {
    return 0;
  }
  u32 count = ldk_system_registry_count(registry);
  for (u32 i = 0; i < count; ++i)
  {
    LDKSystemDesc desc;
    if (ldk_system_registry_at(registry, i, &desc) && desc.name &&
        strcmp(desc.name, name) == 0)
    {
      return desc.id;
    }
  }
  return 0;
}

bool ldk_ecs_system_pause_set(u64 id, bool paused)
{
  LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
  return registry && ldk_system_registry_system_pause_set(registry, id, paused);
}

bool ldk_ecs_system_is_paused_by_id(u64 id)
{
  LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
  return registry && ldk_system_registry_system_is_paused(registry, id);
}

bool ldk_ecs_system_pause(void)
{
  LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
  return registry && ldk_system_registry_pause(registry);
}

bool ldk_ecs_system_resume(void)
{
  LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
  return registry && ldk_system_registry_resume(registry);
}

bool ldk_ecs_system_is_paused(void)
{
  LDKSystemRegistry *registry = ldk_ecs_system_registry_get();
  return registry && ldk_system_registry_is_paused(registry);
}

// ---------------------------------------------------------------------------
//  Engine internal utility
// ---------------------------------------------------------------------------

#ifdef LDK_ENGINE

LDKEntityRegistry *ldk_ecs_entity_registry_get(void)
{
  LDKECS *ecs = (LDKECS *)ldk_module_get(LDK_MODULE_ECS);
  return ecs ? &ecs->entity : NULL;
}

LDKComponentRegistry *ldk_ecs_component_registry_get(void)
{
  LDKECS *ecs = (LDKECS *)ldk_module_get(LDK_MODULE_ECS);
  return ecs ? &ecs->component : NULL;
}

LDKSystemRegistry *ldk_ecs_system_registry_get(void)
{
  LDKECS *ecs = (LDKECS *)ldk_module_get(LDK_MODULE_ECS);
  return ecs ? &ecs->system : NULL;
}

bool ldk_ecs_system_registry_start(LDKECS *context)
{
  return context && ldk_system_registry_start(&context->system);
}

bool ldk_ecs_system_registry_stop(LDKECS *context)
{
  return context && ldk_system_registry_stop(&context->system);
}

bool ldk_ecs_system_bucket_run(
    LDKECS *context, LDKSystemBucket bucket, float dt)
{
  bool result;

  if (!context || !context->system.is_started)
  {
    return false;
  }

  if (!s_grouping_flush(context))
  {
    return false;
  }

  result = ldk_system_registry_run_bucket(&context->system, bucket, dt);

  if (!s_grouping_flush(context))
  {
    return false;
  }

  return result;
}

#endif

bool ldk_ecs_component_is_enabled(LDKEntity entity, u32 component_type)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  return registry &&
      ldk_entity_component_has(registry, entity, component_type) &&
      !ldk_entity_component_flags_has(registry, entity, component_type,
          LDK_COMPONENT_INSTANCE_FLAG_DISABLED);
}

bool ldk_ecs_component_enabled_set(
    LDKEntity entity, u32 component_type, bool enabled)
{
  LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
  if (!registry || !ldk_entity_component_has(registry, entity, component_type))
  {
    return false;
  }
  return enabled
      ? ldk_entity_component_flags_remove(registry, entity, component_type,
            LDK_COMPONENT_INSTANCE_FLAG_DISABLED)
      : ldk_entity_component_flags_add(registry, entity, component_type,
            LDK_COMPONENT_INSTANCE_FLAG_DISABLED);
}
