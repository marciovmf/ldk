#pragma once
#include <module/ldk_ui.h>

/* Internal two-phase input submission for callers that format values lazily.
 * Reserves the exact same layout slot as ldk_ui_input_box_typed().
 * False: no further submission is needed (including clipped idle inputs).
 * True: submit once with ldk_ui_widget_input_box_typed(), using rect and id.
 * Do not change the UI context between prepare and submit. */
LDK_API bool ldki_ui_input_box_prepare(
    LDKUIContext *ctx, LDKUIRect *rect, LDKUIId *id);
