#include <ldk_common.h>

#if defined(LDK_SHAREDLIB)
#define X_IMPL_MATH
#define X_IMPL_ARRAY
#define X_IMPL_STRING
#define X_IMPL_FILESYSTEM
#define X_IMPL_LOG
#define X_IMPL_HASHTABLE
#define X_IMPL_HPOOL
#define X_IMPL_MATH
#define X_IMPL_FILESYSTEM
#endif // LDK_SHAREDLIB

#include <ldk_game.h>
#include <ldk_mesh.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_ui.h>
#include <component/ldk_transform.h>
#include <stdx/stdx_math.h>

#include "src/component/tftf_bulb_plant_ai.h"
#include "src/component/tftf_projectile.h"
#include "src/component/tftf_player_character.h"
#include "src/system/hello.h"
#include "src/system/tftf_island_system.h"
#include "src/system/tftf_decoration_system.h"
#include "src/system/tftf_bulb_plant_ai_system.h"
#include "src/system/tftf_bullet_system.h"
#include "src/system/tftf_player_character_system.h"
#include <generated_component_metadata.h>

/* Comet generates the emitter and exposes its parameter types to OnEvent. */
//@event
bool demo_button_pressed(u32 button, float value);

LDKGame game = {0};

void hello_system_update(void *data, const LDKEntityGroup *group, float dt)
{
  Hello *system = (Hello *)data;
  (void)dt;

  if (!system)
  {
    return;
  }

  system->update_count += 1u;
  if (system->log_every_n_updates == 0u ||
      system->update_count % system->log_every_n_updates == 0u)
  {
    ldk_log_info("HELLO! Received %d entities\n", group->count);
  }
}

bool on_window_event(const LDKEvent *event, void *state)
{
  if (event->window_event.type == LDK_WINDOW_EVENT_CLOSE)
  {
    ldk_log_info("Closing game window\n");
    ldk_engine_stop(0);
    return true;
  }

  return false;
}

bool game_initialize(LDKGame *game)
{
  ldk_log_info("Game initialize!!\n");
  if (!tftf_player_character_component_register())
  {
    ldk_log_error("Failed to register TFTFPlayerCharacterComponent.\n");
    return false;
  }

  if (!tftf_projectile_component_register())
  {
    ldk_log_error("Failed to register TFTFProjectileComponent.\n");
    return false;
  }

  if (!tftf_bulb_plant_ai_component_register())
  {
    ldk_log_error("Failed to register TFTFBulbPlantAIComponent.\n");
    return false;
  }

  if (!game_register_systems())
  {
    ldk_log_error("Failed to register game systems.\n");
    return false;
  }

  LDKEventQueue *q = ldk_module_get(LDK_MODULE_EVENT);
  ldk_event_handler_add(q, on_window_event, LDK_EVENT_TYPE_WINDOW, NULL);
  return true;
}

bool game_start(LDKGame *game)
{
  ldk_log_info("Game start\n");
  const LDKConfig *cfg = ldk_engine_config_get();
  return true;
}

void game_ui(LDKGame *game, LDKUIContext *ui)
{
  (void)game;

  ldk_ui_begin_window_fixed(ui, "Game UI Test",
      ldk_rectf(24.0f, 24.0f, 260.0f, 184.0f),
      LDK_UI_WINDOW_TOOL);

  ldk_ui_label(ui, "Game UI is rendering.");

  if (ldk_ui_button(ui, "Test button"))
  {
    ldk_log_info("Game UI test button clicked.\n");
  }

  ldk_ui_begin_disabled(ui, ldk_game_instance_is_paused());
  if (ldk_ui_button(ui, "Button A (0.25)"))
  {
    demo_button_pressed(1u, 0.25f);
  }
  if (ldk_ui_button(ui, "Button B (1.0)"))
  {
    demo_button_pressed(2u, 1.0f);
  }
  ldk_ui_end_disabled(ui);

  ldk_ui_end_window(ui);
}

void game_update(LDKGame *game, float delta_time)
{
  (void)delta_time;
}

void game_terminate(LDKGame *game)
{
  LDKEventQueue *q = ldk_module_get(LDK_MODULE_EVENT);
  ldk_event_handler_remove(q, on_window_event);
  ldk_log_info("Game terminate\n");
}

void game_stop(LDKGame *game)
{
  ldk_log_info("Game stop\n");
}
