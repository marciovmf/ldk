#include <ldk_common.h>
#include <component/ldk_transform.h>
#include <module/ldk_entity.h>
#include <module/ldk_component.h>
#include <stdx/stdx_array.h>
#include <stdx/stdx_hashtable.h>

#include <string.h>

bool ldk_component_registry_initialize(LDKComponentRegistry* registry)
{
  if (!registry)
  {
    return false;
  }

  memset(registry, 0, sizeof(*registry));

  registry->table = x_hashtable_u32_registered_component_create();

  return registry->table != NULL;
}

void ldk_component_registry_terminate(LDKComponentRegistry* registry)
{
  XHashtableIter it;
  void* key;
  void* value;

  if (!registry || !registry->table)
  {
    return;
  }

  if (x_hashtable_iter_begin((XHashtable*)registry->table, &it))
  {
    while (x_hashtable_iter_next(&it, &key, &value))
    {
      LDKRegisteredComponent* comp = (LDKRegisteredComponent*)value;

      if (comp->store)
      {
        x_array_destroy(comp->store);
      }

      if (comp->owners)
      {
        x_array_destroy(comp->owners);
      }
    }
  }

  x_hashtable_u32_registered_component_destroy(registry->table);
  memset(registry, 0, sizeof(*registry));
}

bool ldk_component_is_registered(LDKComponentRegistry* registry, u32 type)
{
  if (!registry || !registry->table)
  {
    return false;
  }

  return x_hashtable_u32_registered_component_has(registry->table, type);
}

bool ldk_component_desc_get(LDKComponentRegistry* registry, u32 type,
    LDKComponentDesc* out_desc)
{
  LDKRegisteredComponent entry = {0};

  if (!registry || !registry->table || !out_desc)
  {
    return false;
  }

  if (!x_hashtable_u32_registered_component_get(
        registry->table, type, &entry))
  {
    return false;
  }

  *out_desc = entry.desc;
  return true;
}

XArray* ldk_component_store_get(LDKComponentRegistry* registry, u32 type)
{
  LDKRegisteredComponent entry;

  if (!registry || !registry->table)
  {
    return NULL;
  }

  if (!x_hashtable_u32_registered_component_get(registry->table, type, &entry))
  {
    return NULL;
  }

  return entry.store;
}

XArray* ldk_component_owners_get(LDKComponentRegistry* registry, u32 type)
{
  LDKRegisteredComponent entry;

  if (!registry || !registry->table)
  {
    return NULL;
  }

  if (!x_hashtable_u32_registered_component_get(registry->table, type, &entry))
  {
    return NULL;
  }

  return entry.owners;
}

bool ldk_component_detach(LDKComponentRegistry* registry,
    LDKEntityRegistry* entity_system, LDKEntity entity, u32 component_type)
{
  if (!registry)
  {
    return false;
  }

  if (!entity_system)
  {
    return false;
  }

  return ldk_entity_component_remove(entity_system, registry,
      entity, component_type);
}

void ldk_component_registry_remove_all(LDKComponentRegistry* registry,
    LDKEntityRegistry* entity_system, LDKEntity entity)
{
  // WARNING: removes ALL components, including core ones (Transform).
  // Intended for entity destruction only.

  LDKEntityInfo* info;

  if (!registry || !entity_system)
  {
    return;
  }

  info = ldk_entity_info_get(entity_system, entity);
  if (!info)
  {
    return;
  }

  while (info->components.component_count > 0)
  {
    u32 last;
    u32 component_type;

    last = (u32)info->components.component_count - 1;
    component_type = info->components.component_type[last];

    if (!ldk_component_detach(registry, entity_system, entity, component_type))
    {
      break;
    }
  }
}

void* ldk_component_create(LDKComponentRegistry* module, u32 component_type, u32* component_index)
{
  LDKRegisteredComponent registered_component = {0};

  if (!module)
  {
    return NULL;
  }

  if (!module->table)
  {
    return NULL;
  }

  if (!component_index)
  {
    return NULL;
  }

  if (!x_hashtable_u32_registered_component_get(module->table,
        component_type, &registered_component))
  {
    return NULL;
  }

  if (!registered_component.store)
  {
    return NULL;
  }

  if (!registered_component.owners)
  {
    return NULL;
  }

  if (x_array_count(registered_component.store) !=
      x_array_count(registered_component.owners))
  {
    return NULL;
  }

  u32 new_index = (u32)x_array_count(registered_component.store);
  LDKEntity owner = x_handle_null();
  void* component = NULL;

  x_array_push(registered_component.store, NULL);
  x_array_push(registered_component.owners, &owner);
  component = x_array_get(registered_component.store, new_index);

  if (!component)
  {
    x_array_pop(registered_component.owners);
    x_array_pop(registered_component.store);
    return NULL;
  }

  memset(component, 0, registered_component.desc.entry_size);
  *component_index = new_index;
  return component;
}

void* ldk_component_get(LDKComponentRegistry* module, u32 component_type, u32 component_index)
{
  LDKRegisteredComponent registered_component = {0};

  if (!module)
  {
    return NULL;
  }

  if (!module->table)
  {
    return NULL;
  }

  if (!x_hashtable_u32_registered_component_get(module->table, component_type, &registered_component))
  {
    return NULL;
  }

  if (!registered_component.store)
  {
    return NULL;
  }

  if (component_index >= (u32)x_array_count(registered_component.store))
  {
    return NULL;
  }

  return x_array_get(registered_component.store, component_index);
}

bool ldk_component_destroy(LDKComponentRegistry* module, LDKEntityRegistry* entity_module,
    u32 component_type, u32 component_index)
{
  LDKRegisteredComponent registered_component = {0};

  if (!module || !module->table || !entity_module)
  {
    return false;
  }

  if (!x_hashtable_u32_registered_component_get(module->table, component_type, &registered_component))
  {
    return false;
  }

  if (!registered_component.store || !registered_component.owners)
  {
    return false;
  }

  if (x_array_count(registered_component.store) != x_array_count(registered_component.owners))
  {
    return false;
  }

  if (component_index >= (u32)x_array_count(registered_component.store))
  {
    return false;
  }

  {
    u32 last_index = (u32)x_array_count(registered_component.store) - 1;

    if (component_index != last_index)
    {
      void* dst_component = x_array_get(registered_component.store, component_index);
      void* src_component = x_array_get(registered_component.store, last_index);
      void* dst_owner = x_array_get(registered_component.owners, component_index);
      void* src_owner = x_array_get(registered_component.owners, last_index);

      if (!dst_component || !src_component || !dst_owner || !src_owner)
      {
        return false;
      }

      memcpy(
          dst_component,
          src_component,
          registered_component.desc.entry_size);

      memcpy(
          dst_owner,
          src_owner,
          sizeof(LDKEntity));

      // Update entity TRANSFORM index
      LDKEntity moved_entity = *(LDKEntity*)src_owner;
      LDKEntityInfo* moved_info = ldk_entity_info_get(entity_module, moved_entity);
      if (moved_info && component_type == LDK_COMPONENT_TYPE_TRANSFORM)
      {
        moved_info->transform_index = component_index;
      }
    }

    x_array_pop(registered_component.store);
    x_array_pop(registered_component.owners);
  }

  return true;
}

bool ldk_component_register(LDKComponentRegistry* registry, const LDKComponentDesc* desc)
{
  LDKRegisteredComponent entry = {0};
  XArray* owners = NULL;
  XArray* store = NULL;

  if (!registry || !registry->table || !desc || !desc->type ||
      !desc->entry_size ||
      (desc->required_component_count && !desc->required_components))
  {
    return false;
  }

  if (x_hashtable_u32_registered_component_has(registry->table, desc->type))
  {
    return false;
  }

  store = x_array_create(desc->entry_size, desc->initial_capacity);
  if (!store)
  {
    return false;
  }

  owners = x_array_create(sizeof(LDKEntity), desc->initial_capacity);
  if (!owners)
  {
    x_array_destroy(store);
    x_array_destroy(owners);
    return false;
  }

  entry.store = store;
  entry.owners = owners;
  entry.desc.name = desc->name;
  entry.desc.type = desc->type;
  entry.desc.attach = desc->attach;
  entry.desc.destroy = desc->destroy;
  entry.desc.entry_size = desc->entry_size;
  entry.desc.initial_capacity = desc->initial_capacity;
  entry.desc.flags = desc->flags;
  entry.desc.required_components = desc->required_components;
  entry.desc.required_component_count = desc->required_component_count;
  entry.desc.user = desc->user;

  if (!x_hashtable_u32_registered_component_set(registry->table, desc->type, entry))
  {
    x_array_destroy(store);
    x_array_destroy(owners);
    return false;
  }

  return true;
}

bool ldk_component_attach(LDKComponentRegistry* registry, LDKEntityRegistry* entity_registry,
    LDKEntity entity, u32 component_type, u32 component_index, const void* initial_value)
{
  LDKRegisteredComponent registered_component = {0};
  void* component = NULL;

  if (!registry || !registry->table || !entity_registry)
  {
    return false;
  }

  if (!x_hashtable_u32_registered_component_get(
        registry->table,
        component_type,
        &registered_component))
  {
    return false;
  }

  component = ldk_component_get(registry, component_type, component_index);
  if (!component)
  {
    return false;
  }

  if (initial_value)
  {
    memcpy(component, initial_value, registered_component.desc.entry_size);
  }

  if (registered_component.desc.attach)
  {
    return registered_component.desc.attach(
        entity_registry,
        registry,
        entity,
        component,
        component_index,
        initial_value,
        registered_component.desc.user);
  }

  return true;
}

void ldk_component_destroy_data(LDKComponentRegistry* registry, LDKEntityRegistry* entity_registry,
    LDKEntity entity, u32 component_type, u32 component_index)
{
  LDKRegisteredComponent registered_component = {0};
  void* component = NULL;

  if (!registry || !registry->table || !entity_registry)
  {
    return;
  }

  if (!x_hashtable_u32_registered_component_get(
        registry->table,
        component_type,
        &registered_component))
  {
    return;
  }

  component = ldk_component_get(registry, component_type, component_index);
  if (!component)
  {
    return;
  }

  if (registered_component.desc.destroy)
  {
    registered_component.desc.destroy(
        entity_registry,
        registry,
        entity,
        component,
        component_index,
        registered_component.desc.user);
  }
}


const char* ldk_component_name_get(LDKComponentRegistry* registry, u32 type)
{
  LDKRegisteredComponent entry;

  if (!registry || !registry->table)
  {
    return NULL;
  }

  if (!x_hashtable_u32_registered_component_get(registry->table, type, &entry))
  {
    return NULL;
  }

  return entry.desc.name;
}
