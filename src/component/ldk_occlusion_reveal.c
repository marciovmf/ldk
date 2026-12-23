#include <component/ldk_occlusion_reveal.h>
#include <component/ldk_transform.h>

#include <module/ldk_entity.h>

#include <string.h>

LDKOcclusionRevealComponent ldk_occlusion_reveal_component_make_default(void)
{
  LDKOcclusionRevealComponent component;

  memset(&component, 0, sizeof(component));
  component.enabled = true;
  component.radius = 2.0f;
  component.feather = 0.5f;
  component.offset = vec3_make(0.0f, 0.8f, 0.0f);
  return component;
}

#ifdef LDK_ENGINE
static bool s_occlusion_reveal_attach(LDKEntityRegistry *entities,
    LDKComponentRegistry *components, LDKEntity entity, void *component,
    u32 index, const void *initial_value, void *user)
{
  LDKOcclusionRevealComponent *occlusion_reveal =
      (LDKOcclusionRevealComponent *)component;

  (void)entities;
  (void)components;
  (void)entity;
  (void)index;
  (void)user;

  if (!occlusion_reveal)
  {
    return false;
  }

  *occlusion_reveal = initial_value
      ? *(const LDKOcclusionRevealComponent *)initial_value
      : ldk_occlusion_reveal_component_make_default();
  return true;
}

LDKComponentDesc ldk_occlusion_reveal_component_desc(u32 initial_capacity)
{
  static const u32 required_components[] = {
      LDK_COMPONENT_TYPE_TRANSFORM};
  LDKComponentDesc desc = {0};

  desc.name = "OcclusionRevealComponent";
  desc.type = LDK_COMPONENT_TYPE_OCCLUSION_REVEAL;
  desc.entry_size = sizeof(LDKOcclusionRevealComponent);
  desc.initial_capacity = initial_capacity;
  desc.required_components = required_components;
  desc.required_component_count =
      (u32)(sizeof(required_components) / sizeof(required_components[0]));
  desc.attach = s_occlusion_reveal_attach;
  return desc;
}
#endif
