/**
 * # Game module interface
 *
 * Umbrella header for LDK games
 *
 * This header centralizes all required includes and ensures proper integration
 * with the stdx libraries, whether the engine is used as a shared library or
 * statically linked into the game.
 */

#ifndef LDK_GAME_H
#define LDK_GAME_H

#include <ldk_common.h>
#include <ldk_argparse.h>
#include <ldk_event.h>
#include <ldk_function.h>
#include <ldk_mesh.h>
#include <ldk_os.h>
#include <ldk_profiler.h>

#include <component/ldk_camera.h>
#include <component/ldk_light.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_instanced_mesh_source.h>
#include <component/ldk_text3d.h>
#include <component/ldk_particle_emitter.h>
#include <component/ldk_transform.h>
#include <ldk_keyframe_animation.h>
#include <component/ldk_keyframe_animation_source.h>
#include <component/ldk_grass_interact.h>
#include <component/ldk_occlusion_reveal.h>

#include <module/ldk_asset_manager.h>
#include <module/ldk_component.h>
#include <module/ldk_ecs.h>
#include <module/ldk_entity.h>
#include <module/ldk_eventqueue.h>
#include <module/ldk_eventqueue.h>
#include <module/ldk_system.h>
#include <module/ldk_ui.h>

#include <stdx/stdx_log.h>
#include <stdx/stdx_filesystem.h>
#include <stdx/stdx_math.h>

#include <ldk.h>
#include <editor/ldk_component_metadata.h>
#include <editor/ldk_system_metadata.h>

#if defined(LDK_GAME_STATIC) && (LDK_EDITOR)
#error "Incompatible defines: LDK_GAME_STATIC and LDK_EDITOR"
#endif

/* Increment when shared engine/game layouts or calling contracts change. */
/** @group ldk.game */
#define LDK_GAME_ABI_VERSION 29u
/** @group ldk.game */
#define LDK_GAME_ABI_VERSION_NAME "game_abi_version" 
/**
 * @brief Game-module entry point reporting the supported ABI version.
 * @return The resulting numeric value.
 * @group ldk.game
 */
typedef u32 (*LDKGameABIVersionFunc)(void);
LDK_GAME_API u32 game_abi_version(void);

LDK_GAME_API bool game_initialize(struct LDKGame* game);
/* Registers engine-provided and game-defined systems for this game. Call once
 * during game_initialize, after registering game components and before systems
 * start. Failure removes only systems
 * registered by this call. Existing registrations are preserved; a duplicate
 * registration is an error, not an update.
 */
LDK_GAME_API bool game_register_systems(void);

LDK_GAME_API bool game_start(struct LDKGame* game);
LDK_GAME_API void game_update(struct LDKGame* game, float delta_time);
/* Optional per-frame game UI callback. When exported, the engine owns the
 * LDKUIContext lifecycle and invokes this independently of the simulation
 * tick, including while gameplay is paused.
 */
LDK_GAME_API void game_ui(struct LDKGame *game, LDKUIContext *ui);
LDK_GAME_API void game_stop(struct LDKGame* game);
LDK_GAME_API void game_terminate(struct LDKGame* game);
LDK_GAME_API u32 game_component_metadata_count(void);
LDK_GAME_API const LDKComponentMeta* game_component_metadata_get(u32 index);

LDK_GAME_API u32 game_system_metadata_count(void);
LDK_GAME_API const LDKSystemMeta *game_system_metadata_get(u32 index);
/**
 * @brief Game-module entry point reporting the system metadata count.
 * @return The resulting numeric value.
 * @group ldk.game
 */
typedef u32 (*LDKGameSystemMetadataCountFunc)(void);
/**
 * @brief Game-module entry point retrieving system metadata by index.
 * @param index Zero-based index of the selected item.
 * @return Pointer to the requested object or data; NULL when unavailable.
 * @group ldk.game
 */
typedef const LDKSystemMeta *(*LDKGameSystemMetadataGetFunc)(u32 index);
/** @group ldk.game */
#define LDK_GAME_SYSTEM_METADATA_COUNT_NAME "game_system_metadata_count"
/** @group ldk.game */
#define LDK_GAME_SYSTEM_METADATA_GET_NAME "game_system_metadata_get"

/**
 * @brief Game-module entry point called to initialize a game instance.
 * @param game Game instance associated with this operation.
 * @return True if the operation succeeds; false otherwise.
 * @group ldk.game
 */
typedef bool (*LDKGameInitializeFunc)(struct LDKGame* game);
/**
 * @brief Game-module entry point called when gameplay starts.
 * @param game Game instance associated with this operation.
 * @return True if the operation succeeds; false otherwise.
 * @group ldk.game
 */
typedef bool (*LDKGameStartFunc)(struct LDKGame* game);
/**
 * @brief Game-module entry point called for a gameplay update.
 * @param game Game instance associated with this operation.
 * @param delta_time Elapsed time since the preceding update, in seconds.
 * @group ldk.game
 */
typedef void (*LDKGameUpdateFunc)(struct LDKGame* game, float delta_time);
/**
 * @brief Optional game-module entry point called to build screen-space UI.
 * @param game Game instance associated with this operation.
 * @param ui Engine-owned UI context for the game view.
 * @group ldk.game
 */
typedef void (*LDKGameUIFunc)(struct LDKGame *game, LDKUIContext *ui);
/**
 * @brief Game-module entry point called when gameplay stops.
 * @param game Game instance associated with this operation.
 * @group ldk.game
 */
typedef void (*LDKGameStopFunc)(struct LDKGame* game);
/**
 * @brief Game-module entry point called when the game instance is terminated.
 * @param game Game instance associated with this operation.
 * @group ldk.game
 */
typedef void (*LDKGameTerminateFunc)(struct LDKGame* game);
/**
 * @brief Game-module entry point reporting the component metadata count.
 * @return The resulting numeric value.
 * @group ldk.game
 */
typedef u32 (*LDKGameComponentMetadataCountFunc)(void);
/**
 * @brief Game-module entry point retrieving component metadata by index.
 * @param index Zero-based index of the selected item.
 * @return Pointer to the requested object or data; NULL when unavailable.
 * @group ldk.game
 */
typedef const LDKComponentMeta* (*LDKGameComponentMetadataGetFunc)(u32 index);

#ifndef LDK_GAME_INITIALIZE_FUNC_NAME
/** @group ldk.game */
#define LDK_GAME_INITIALIZE_FUNC_NAME "game_initialize"
#endif

#ifndef LDK_GAME_START_FUNC_NAME
/** @group ldk.game */
#define LDK_GAME_START_FUNC_NAME "game_start"
#endif

#ifndef LDK_GAME_UPDATE_FUNC_NAME
/** @group ldk.game */
#define LDK_GAME_UPDATE_FUNC_NAME "game_update"
#endif

#ifndef LDK_GAME_UI_FUNC_NAME
/** @group ldk.game */
#define LDK_GAME_UI_FUNC_NAME "game_ui"
#endif

#ifndef LDK_GAME_STOP_FUNC_NAME
/** @group ldk.game */
#define LDK_GAME_STOP_FUNC_NAME "game_stop"
#endif

#ifndef LDK_GAME_TERMINATE_FUNC_NAME
/** @group ldk.game */
#define LDK_GAME_TERMINATE_FUNC_NAME "game_terminate"
#endif

#ifndef LDK_GAME_COMPONENT_METADATA_COUNT_NAME
/** @group ldk.game */
#define LDK_GAME_COMPONENT_METADATA_COUNT_NAME "game_component_metadata_count"
#endif

#ifndef LDK_GAME_COMPONENT_METADATA_GET_NAME
/** @group ldk.game */
#define LDK_GAME_COMPONENT_METADATA_GET_NAME "game_component_metadata_get"
#endif

/** @group ldk.game */
typedef u32 (*LDKGameFunctionMetadataCountFunc)(void);
typedef const LDKFunctionMeta *(*LDKGameFunctionMetadataGetFunc)(u32 index);
#define LDK_GAME_FUNCTION_METADATA_COUNT_NAME "game_function_metadata_count"
#define LDK_GAME_FUNCTION_METADATA_GET_NAME "game_function_metadata_get"
LDK_GAME_API u32 game_function_metadata_count(void);
LDK_GAME_API const LDKFunctionMeta *game_function_metadata_get(u32 index);

typedef struct LDKGame
{
  bool initialized;
  void* user_data;
  LDKLibrary* lib;
  LDKGameInitializeFunc initialize;
  LDKGameStartFunc      start;
  LDKGameUpdateFunc     update;
  LDKGameUIFunc         ui;
  LDKGameStopFunc       stop;
  LDKGameTerminateFunc  terminate;
  LDKGameComponentMetadataCountFunc metadata_count;
  LDKGameComponentMetadataGetFunc metadata_get;
  LDKGameSystemMetadataCountFunc system_metadata_count;
  LDKGameSystemMetadataGetFunc system_metadata_get;
  LDKGameFunctionMetadataCountFunc function_metadata_count;
  LDKGameFunctionMetadataGetFunc function_metadata_get;

} LDKGame;

#endif //LDK_GAME_H
