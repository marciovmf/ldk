#ifndef LDK_CHARACTER_CONTROLLER_SYSTEM_H
#define LDK_CHARACTER_CONTROLLER_SYSTEM_H

#include <module/ldk_system.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef LDK_ENGINE
/* Resolve world motion after gameplay and before SpringArm. */
//@system components=LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER name=LDKCharacterControllerSystem flags=LDK_SYSTEM_FLAG_ENABLED|LDK_SYSTEM_FLAG_ENGINE_NATIVE bucket=LDK_SYSTEM_BUCKET_POST_UPDATE order=50
void ldk_character_controller_system_update(
    void *data, const LDKEntityGroup *group, float dt);
#endif

#ifdef __cplusplus
}
#endif
#endif
