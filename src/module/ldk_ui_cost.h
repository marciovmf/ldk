#pragma once
#include <ldk_common.h>
#ifdef LDK_EDITOR
/* Stack-owned by the dock window currently being profiled. */
typedef struct LDKIUIWindowCost
{
  u64 measure_ticks, emit_ticks;
  u32 measures, runs;
} LDKIUIWindowCost;
LDK_API LDKIUIWindowCost* ldki_ui_cost_swap(LDKIUIWindowCost* next);
#endif
