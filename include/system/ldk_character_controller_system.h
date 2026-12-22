#ifndef LDK_CHARACTER_CONTROLLER_SYSTEM_H
#define LDK_CHARACTER_CONTROLLER_SYSTEM_H

#include <module/ldk_system.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef LDK_ENGINE
/* Input commands before gameplay and before movement's post-update. */
int ldk_character_controller_system_initialize(void *data);
//@system components=LDK_COMPONENT_TYPE_CHARACTER_CONTROLLER name=LDKCharacterControllerSystem initialize=ldk_character_controller_system_initialize flags=LDK_SYSTEM_FLAG_ENABLED|LDK_SYSTEM_FLAG_ENGINE_NATIVE bucket=LDK_SYSTEM_BUCKET_PRE_UPDATE
void ldk_character_controller_system_update(
    void *data, const LDKEntityGroup *group, float dt);
#endif

#ifdef __cplusplus
}
#endif
#endif
