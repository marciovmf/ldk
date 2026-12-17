/**
 * # 3D text component
 *
 * World-space text source component data.
 */

#ifndef LDK_TEXT3D_H
#define LDK_TEXT3D_H

#include <ldk_asset.h>
#include <ldk_common.h>
#include <ldk_builtin_component_info.h>
#include <module/ldk_component.h>
#include <stdx/stdx_string.h>

#define LDK_COMPONENT_TYPE_TEXT3D LDK_BUILTIN_COMPONENT_TYPE_TEXT3D

#ifdef __cplusplus
extern "C" {
#endif

  /** @group ldk.component.text3d */
  //@component
  typedef struct LDKText3DComponent
  {
    XSmallstr text;
    LDKAssetFont font;
    //@inspect slider min=1 max=256
    float pixel_height;
    //@inspect widget=COLOR
    u32 color;
    bool billboard;
    bool depth_test;
  } LDKText3DComponent;

#ifdef LDK_ENGINE
  /**
   * @brief Build the ECS registration descriptor for the text3d component.
   * @param initial_capacity Initial number of entries reserved in the registry.
   * @return A descriptor for the requested component or resource.
   * @group ldk.component.text3d
   */
  LDK_API LDKComponentDesc ldk_text3d_component_desc(u32 initial_capacity);
#endif // LDK_ENGINE

#ifdef __cplusplus
}
#endif

#endif // LDK_TEXT3D_H
