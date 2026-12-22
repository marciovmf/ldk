#ifndef LDK_CHARACTER_MOVEMENT_SYSTEM_H
#define LDK_CHARACTER_MOVEMENT_SYSTEM_H

#include <component/ldk_character_movement.h>
#include <module/ldk_system.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef LDK_ENGINE
void ldk_character_movement_system_update(
    void *data, const LDKEntityGroup *group, float dt);
#endif

/* Spatial collision uses the normal entity layer mask (including terrain).
 * terrain_entity is the optional source for procedural decoration blockers. */
//@system components=LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT name=LDKCharacterMovementSystem update=ldk_character_movement_system_update flags=LDK_SYSTEM_FLAG_ENABLED|LDK_SYSTEM_FLAG_ENGINE_NATIVE bucket=LDK_SYSTEM_BUCKET_POST_UPDATE order=50
typedef struct LDKCharacterMovementSystem
{
  LDKEntity terrain_entity;
} LDKCharacterMovementSystem;

#ifdef __cplusplus
}
#endif
#endif
