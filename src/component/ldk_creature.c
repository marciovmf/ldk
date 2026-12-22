#include <component/ldk_creature.h>
#include <component/ldk_transform.h>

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
LDKComponentDesc ldk_creature_component_desc(u32 initial_capacity)
{
  return creature_desc("CreatureComponent", LDK_COMPONENT_TYPE_CREATURE,
      sizeof(LDKCreatureComponent), initial_capacity);
}

LDKComponentDesc ldk_creature_limb_component_desc(u32 initial_capacity)
{
  return creature_desc("CreatureLimbComponent", LDK_COMPONENT_TYPE_CREATURE_LIMB,
      sizeof(LDKCreatureLimbComponent), initial_capacity);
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
  if (!initial_value) {
    LDKCreatureChainComponent *c=component;
    *c=(LDKCreatureChainComponent){.animation_enabled=true,.wave_amplitude=30,
        .wave_frequency=1,.wave_length=2,.amplitude_start=.2f,.amplitude_end=1,
        .radial_segments=12,.color=0x789b97ffu};
  }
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
