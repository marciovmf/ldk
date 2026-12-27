#ifndef LDKI_SCRIPT_UI_CANVAS_H
#define LDKI_SCRIPT_UI_CANVAS_H

#include <module/ldk_ui.h>
#include <ldk_os.h>
#include <math.h>
#include <limits.h>

/* The canvas belongs to the engine's private game state. No changes to the
 * public LDKUIContext layout or to the game DLL ABI are needed. */
typedef struct LDKScriptUICanvas
{
  LDKUIRect bounds;
  LDKUIPoint offset;
  LDKUISize physical_viewport;
  float scale;
} LDKScriptUICanvas;

/* Other UI contexts keep their ordinary pixel coordinates. */
LDKScriptUICanvas *ldki_script_ui_canvas_for(LDKUIContext *ui);

/* Accumulate the authored window rectangles, not their displayed positions.
 * Include the origin so intentional positive margins remain intact. */
static inline bool ldki_script_ui_canvas_add_window(LDKScriptUICanvas *canvas,
    LDKUIRect *rect)
{
  if (!canvas) return true;
  LDKUIRect b = canvas->bounds;
  float left = fminf(b.x, rect->x), top = fminf(b.y, rect->y);
  float right = fmaxf(b.x + b.w, rect->x + rect->w);
  float bottom = fmaxf(b.y + b.h, rect->y + rect->h);
  LDKUIRect bounds = {left, top, right - left, bottom - top};
  float x = rect->x + canvas->offset.x;
  float y = rect->y + canvas->offset.y;
  if (!isfinite(bounds.w) || !isfinite(bounds.h) ||
      !isfinite(x) || !isfinite(y)) return false;
  canvas->bounds = bounds;
  rect->x = x;
  rect->y = y;
  return true;
}

/* The renderer maps the logical viewport to the game framebuffer.
 * One scale for both axes preserves window geometry and spacing. */
static inline LDKUIRect ldki_script_ui_canvas_fit(LDKUIRect physical,
    LDKUIRect bounds, float *units_per_pixel, LDKUIPoint *offset)
{
  *units_per_pixel = 1.0f;
  *offset = (LDKUIPoint){0};
  if (physical.w <= 0.0f || physical.h <= 0.0f ||
      !isfinite(physical.w) || !isfinite(physical.h)) return physical;
  float factor = fmaxf(1.0f,
      fmaxf(bounds.w / physical.w, bounds.h / physical.h));
  float width = physical.w * factor, height = physical.h * factor;
  if (!isfinite(width) || !isfinite(height)) return physical;
  *units_per_pixel = factor;
  *offset = (LDKUIPoint){-bounds.x, -bounds.y};
  physical.w = width;
  physical.h = height;
  return physical;
}

static inline i32 ldki_script_ui_canvas_mouse_coord(i32 value, float scale)
{
  double result = (double)value * scale;
  if (result > INT_MAX) return INT_MAX;
  if (result < INT_MIN) return INT_MIN;
  return (i32)result;
}

/* Use the previous frame's bounds: running Scene.UI twice would duplicate
 * script side effects. Mouse is the caller's per-frame local copy. */
static inline void ldki_script_ui_canvas_begin(LDKScriptUICanvas *canvas,
    LDKUIContext *ui, float delta,
    LDKMouseState *mouse, const LDKKeyboardState *keyboard,
    const LDKUITextInputState *input, LDKUIRect physical)
{
  float scale;
  LDKUIPoint offset;
  LDKUIRect logical = ldki_script_ui_canvas_fit(physical,
      canvas->bounds, &scale, &offset);
  float previous_scale = canvas->scale > 0.0f ? canvas->scale : 1.0f;
  if (fabsf(scale - previous_scale) > 0.00001f ||
      offset.x != canvas->offset.x ||
      offset.y != canvas->offset.y)
    ui->next_hot_id = 0;
  if (mouse && scale != 1.0f)
  {
    mouse->cursor.x = ldki_script_ui_canvas_mouse_coord(mouse->cursor.x, scale);
    mouse->cursor.y = ldki_script_ui_canvas_mouse_coord(mouse->cursor.y, scale);
    mouse->cursor_relative.x = ldki_script_ui_canvas_mouse_coord(mouse->cursor_relative.x, scale);
    mouse->cursor_relative.y = ldki_script_ui_canvas_mouse_coord(mouse->cursor_relative.y, scale);
  }
  ldk_ui_begin_frame(ui, delta, mouse, keyboard, input, logical);
  canvas->bounds = (LDKUIRect){0};
  canvas->offset = offset;
  canvas->scale = scale;
  canvas->physical_viewport = (LDKUISize){physical.w, physical.h};
}

#endif
