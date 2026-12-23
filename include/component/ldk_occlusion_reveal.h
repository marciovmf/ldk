/**
 * # Occlusion reveal component
 *
 * Occlusion reveal component.
 */

#ifndef LDK_OCCLUSION_REVEAL_H
#define LDK_OCCLUSION_REVEAL_H

#include <ldk_common.h>
#include <ldk_builtin_component_info.h>
#include <module/ldk_component.h>
#include <stdx/stdx_math.h>

#define LDK_COMPONENT_TYPE_OCCLUSION_REVEAL LDK_BUILTIN_COMPONENT_TYPE_OCCLUSION_REVEAL

#ifdef __cplusplus
extern "C" {
#endif

/** @group ldk.component.occlusion_reveal */
//@component
typedef struct LDKOcclusionRevealComponent
{
  bool enabled;
  //@inspect min=0
  float radius;
  //@inspect min=0
  float feather;
  /* Entity-local center; radius and feather remain world-space distances. */
  Vec3 offset;
} LDKOcclusionRevealComponent;

/**
 * @brief Create default settings for occlusion reveal component.
 * @return A value initialized with the engine defaults.
 * @group ldk.component.occlusion_reveal
 */
LDK_API LDKOcclusionRevealComponent ldk_occlusion_reveal_component_make_default(
    void);

#ifdef LDK_ENGINE
/**
 * @brief Build the ECS registration descriptor for the occlusion reveal component.
 * @param initial_capacity Initial number of entries reserved in the registry.
 * @return A descriptor for the requested component or resource.
 * @group ldk.component.occlusion_reveal
 */
LDK_API LDKComponentDesc ldk_occlusion_reveal_component_desc(
    u32 initial_capacity);
#endif

#ifdef __cplusplus
}
#endif

#endif // LDK_OCCLUSION_REVEAL_H
