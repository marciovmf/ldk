/**
 * # Spring arm system
 *
 * Resolves spring arm transforms after normal gameplay systems.
 */
#ifndef LDK_SPRING_ARM_SYSTEM_H
#define LDK_SPRING_ARM_SYSTEM_H

#include <module/ldk_system.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef LDK_ENGINE
//@system components=LDK_COMPONENT_TYPE_SPRING_ARM name=LDKSpringArmSystem flags=LDK_SYSTEM_FLAG_ENABLED|LDK_SYSTEM_FLAG_ENGINE_NATIVE bucket=LDK_SYSTEM_BUCKET_POST_UPDATE order=100
void ldk_spring_arm_system_update(
    void *data, const LDKEntityGroup *group, float dt);
#endif

#ifdef __cplusplus
}
#endif
#endif
