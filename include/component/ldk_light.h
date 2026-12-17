/**
 * # Light components
 *
 * Scene light components. Spot angles are half-cone angles in radians.
 * Position and direction come from Transform; forward is local -Z.
 */

#ifndef LDK_LIGHT_H
#define LDK_LIGHT_H

#include <ldk_common.h>
#include <ldk_builtin_component_info.h>
#include <module/ldk_component.h>

#define LDK_COMPONENT_TYPE_POINT_LIGHT LDK_BUILTIN_COMPONENT_TYPE_POINT_LIGHT
#define LDK_COMPONENT_TYPE_SPOT_LIGHT LDK_BUILTIN_COMPONENT_TYPE_SPOT_LIGHT
#define LDK_COMPONENT_TYPE_DIRECTIONAL_LIGHT LDK_BUILTIN_COMPONENT_TYPE_DIRECTIONAL_LIGHT

#ifdef __cplusplus
extern "C"
{
#endif

  /** @group ldk.component.light */
  //@component
  typedef struct LDKPointLight
  {
    //@inspect widget=COLOR
    u32 color;
    float intensity;
    float range;
    bool enabled;
  } LDKPointLight;

  /** @group ldk.component.light */
  //@component
  typedef struct LDKSpotLight
  {
    //@inspect widget=COLOR
    u32 color;
    float intensity;
    float range;
    float inner_angle;
    float outer_angle;
    bool enabled;
  } LDKSpotLight;

  /** @group ldk.component.light */
  //@component
  typedef struct LDKDirectionalLight
  {
    //@inspect widget=COLOR
    u32 color;
    float intensity;
    bool enabled;
    bool casts_shadows;
  } LDKDirectionalLight;

#ifdef LDK_ENGINE
  /**
   * @brief Build the ECS registration descriptor for the point light component.
   * @param initial_capacity Initial number of entries reserved in the registry.
   * @return A descriptor for the requested component or resource.
   * @group ldk.component.light
   */
  LDK_API LDKComponentDesc ldk_point_light_component_desc(u32 initial_capacity);
  /**
   * @brief Build the ECS registration descriptor for the spot light component.
   * @param initial_capacity Initial number of entries reserved in the registry.
   * @return A descriptor for the requested component or resource.
   * @group ldk.component.light
   */
  LDK_API LDKComponentDesc ldk_spot_light_component_desc(u32 initial_capacity);
  /**
   * @brief Build the ECS registration descriptor for the directional light component.
   * @param initial_capacity Initial number of entries reserved in the registry.
   * @return A descriptor for the requested component or resource.
   * @group ldk.component.light
   */
  LDK_API LDKComponentDesc ldk_directional_light_component_desc(
      u32 initial_capacity);
#endif

#ifdef __cplusplus
}
#endif
#endif // LDK_LIGHT_H
