#include <module/ldk_asset_source.h>
#include "ldk_editor_color_picker.h"
#include "ldk_editor_internal.h"
#include "file_explorer/ldk_editor_file_explorer.h"
#include "ldk_editor_ui.h"
#include "ldk_editor_hierarchy_viewer.h"
#include <inttypes.h>
#include "ldk_ui_drag_n_drop.h"
#include "ldk_os.h"
#include <module/ldk_ui.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <module/ldk_rhi.h>

#define S_EDITOR_REFERENCE_CLEAR_WIDTH 28.0f

static bool s_editor_ui_asset_clear_button(LDKEditorContext *editor,
    bool readonly, bool has_value);

bool ldki_editor_entity_reference_field(LDKEditorContext *editor, LDKEntity *entity,
    bool readonly, bool allow_clear)
{
  LDKUIContext *ui = &editor->ui;
  bool alive = ldk_ecs_entity_is_alive(*entity);
  const char *name = alive ? ldk_ecs_entity_name_get(*entity) : NULL;
  const char *label = alive ? (name && *name ? name : "Unnamed entity") :
      x_handle_is_null(*entity) ? "Drop entity here" : "Invalid entity";
  LDKUIRect clip = ui->clip_rect;
  if (allow_clear)
  {
    ldk_ui_begin_horizontal(ui);
    /* Reserve the X even for long names without making the row's current
     * allocated width its minimum width on the next layout pass. */
    LDKUILayout *layout = ui->current_layout;
    layout->has_requested_size_override = true;
    layout->requested_size_override = ldk_sizef(
        LDK_UI_DEFAULT_CONTROL_WIDTH + S_EDITOR_REFERENCE_CLEAR_WIDTH +
            layout->spacing,
        LDK_UI_DEFAULT_CONTROL_HEIGHT);
    LDKUIRect field = layout->content_rect;
    field.w = fmaxf(0.0f, field.w - S_EDITOR_REFERENCE_CLEAR_WIDTH -
        layout->spacing);
    ldk_ui_set_next_width(ui, ldk_ui_px(field.w));
    ui->clip_rect = ldk_rectf_intersect(&clip, &field);
  }
  bool clicked = ldk_ui_button(ui, label);
  LDKUIRect rect = ldk_rectf_intersect(
      &ui->last_bounding_rect, &ui->clip_rect);
  ui->clip_rect = clip;
  LDKUIId popup = ui->last_id ^ 0x454e5459u;
  if (!popup) popup = 1u;
  if (allow_clear)
  {
    bool clear = s_editor_ui_asset_clear_button(
        editor, readonly, !x_handle_is_null(*entity));
    ldk_ui_end_horizontal(ui);
    if (clear)
    {
      ldk_ui_close_popup(ui, popup);
      *entity = x_handle_null();
      return true;
    }
  }
  LDKMouseState *mouse = (LDKMouseState *)ui->mouse;
  LDKPoint point = mouse ? ldk_os_mouse_cursor(mouse) : (LDKPoint){0};
  bool hovered = mouse && ui->current_window && ui->hovered_window_id == ui->current_window->id &&
      ldk_rectf_contains(&rect, (float)point.x, (float)point.y) &&
      ldk_rectf_contains(&ui->clip_rect, (float)point.x, (float)point.y);
  if (!readonly && hovered && ldk_os_mouse_button_up(mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    u32 type;
    XSmallstr payload;
    LDKEntity dropped = x_handle_null();
    if (ldk_ui_drag_n_drop_payload_get_and_remove(&type, &payload) &&
        type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_ENTITY &&
        sscanf(payload.buf, "%" SCNu32 ":%" SCNu32, &dropped.index, &dropped.version) == 2 &&
        ldk_ecs_entity_is_alive(dropped))
    {
      LDKEntityRegistry *registry = ldk_ecs_entity_registry_get();
      if (registry && ldk_entity_internal_flags_has(registry, dropped, LDK_ENTITY_INTERNAL_EDITOR))
        return false;
      if (ldki_editor_entity_equal(*entity, dropped)) return false;
      *entity = dropped;
      return true;
    }
  }
  if (clicked && alive) ldki_editor_entity_select(editor, *entity);
  if (!readonly && allow_clear && hovered && ldk_os_mouse_button_down(mouse, LDK_MOUSE_BUTTON_RIGHT))
    ldk_ui_open_popup_at(ui, popup, (LDKUIPoint){(float)point.x, (float)point.y});
  if (readonly) ldk_ui_close_popup(ui, popup);
  if (ldk_ui_begin_popup(ui, popup))
  {
    bool clear = ldk_ui_button_flat(ui, "Clear reference") && !readonly;
    if (clear) ldk_ui_close_current_popup(ui);
    ldk_ui_end_popup(ui);
    if (clear) { *entity = x_handle_null(); return true; }
  }
  return false;
}

u32 ldki_editor_input_window(LDKEditorContext *editor, const char *title)
{
  LDKUIContext *ui;
  LDKUIRect *rect;
  u32 result;

  if (editor == NULL || title == NULL || !editor->show_input_window)
  {
    return LDK_UI_INPUT_BOX_NONE;
  }

  ui = &editor->ui;
  rect = &editor->input_window_rect;

  if (rect->w <= 0.0f || rect->h <= 0.0f)
  {
    rect->w = 400.0f;
    rect->h = 128.0f;
    rect->x = (ui->viewport.w - rect->w) * 0.5f;
    rect->y = (ui->viewport.h - rect->h) * 0.5f;
  }

  if (!ldk_ui_begin_window_open(ui, title, rect, &editor->show_input_window,
          LDK_UI_WINDOW_TITLE_BAR | LDK_UI_WINDOW_DRAGGABLE |
              LDK_UI_WINDOW_BORDER | LDK_UI_WINDOW_CLOSE_BUTTON))
  {
    return LDK_UI_INPUT_BOX_CANCELED;
  }

  result = ldk_ui_input_box(ui, editor->input_window_buffer,
      (u32)sizeof(editor->input_window_buffer));

  ldk_ui_spacer(ui);
  ldk_ui_begin_horizontal(ui);
  {
    bool confirm_requested = (result & LDK_UI_INPUT_BOX_COMMITTED) != 0;
    bool cancel_requested = (result & LDK_UI_INPUT_BOX_CANCELED) != 0;

    ldk_ui_spacer(ui);

    ldk_ui_set_next_width(ui, ldk_ui_px(80.0f));
    cancel_requested |= ldk_ui_button(ui, "CANCEL");

    ldk_ui_set_next_width(ui, ldk_ui_px(80.0f));
    confirm_requested |= ldk_ui_button(ui, "OK");

    if (cancel_requested)
    {
      editor->show_input_window = false;
      result |= LDK_UI_INPUT_BOX_CANCELED;
    }
    else if (confirm_requested)
    {
      result |= LDK_UI_INPUT_BOX_COMMITTED;
    }
  }
  ldk_ui_end_horizontal(ui);

  ldk_ui_end_window(ui);
  return result;
}

/* Inspector/property row layout, shared by editor-specific controls. */
typedef struct LDKEditorUIRowColumnState
{
  float drag_start_width;
  i32 drag_start_x;
  bool dragging;
} LDKEditorUIRowColumnState;

static LDKEditorUIRowColumnState s_editor_ui_row_column_state = {0};
static const float s_editor_ui_row_label_width_min = 60.0f;
static const float s_editor_ui_row_control_width_min = 80.0f;
static const float s_editor_ui_row_splitter_hit_width = 8.0f;
static const float s_editor_ui_row_height = LDK_EDITOR_UI_PROPERTY_ROW_HEIGHT;

static float s_editor_ui_row_label_width_clamp(
    LDKUIContext *ui, float width)
{
  float max_width = s_editor_ui_row_label_width_min;

  if (ui && ui->current_layout)
  {
    max_width = ui->current_layout->content_rect.w -
                s_editor_ui_row_control_width_min;
    if (max_width < s_editor_ui_row_label_width_min)
    {
      max_width = s_editor_ui_row_label_width_min;
    }
  }

  if (width < s_editor_ui_row_label_width_min)
  {
    return s_editor_ui_row_label_width_min;
  }
  if (width > max_width)
  {
    return max_width;
  }
  return width;
}

void ldk_editor_ui_row_column_update(LDKEditorContext *editor)
{
  LDKEditorUIRowColumnState *state = &s_editor_ui_row_column_state;
  LDKUIContext *ui;
  LDKPoint cursor;

  if (!editor)
  {
    return;
  }

  ui = &editor->ui;
  if (!isfinite(editor->inspector_label_width) ||
      editor->inspector_label_width <= 0.0f)
  {
    editor->inspector_label_width =
        LDK_EDITOR_INSPECTOR_LABEL_WIDTH_DEFAULT;
  }

  editor->inspector_label_width = s_editor_ui_row_label_width_clamp(
      ui, editor->inspector_label_width);

  if (!state->dragging)
  {
    return;
  }

  if (!ui->mouse)
  {
    state->dragging = false;
    return;
  }

  cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
  editor->inspector_label_width = s_editor_ui_row_label_width_clamp(ui,
      state->drag_start_width + (float)(cursor.x - state->drag_start_x));
  ui->cursor_type = LDK_CURSOR_SIZE_WE;

  if (!ldk_os_mouse_button_is_pressed(
          (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    state->dragging = false;
  }
}

void ldk_editor_ui_row_begin(
    LDKEditorContext *editor, const char *label, u32 group_depth)
{
  LDKEditorUIRowColumnState *state = &s_editor_ui_row_column_state;
  LDKUIContext *ui;
  LDKUIRect label_rect;
  LDKUIRect splitter_rect;
  LDKPoint cursor;
  float spacing;
  float hit_width;
  float indent_width = 0.0f;
  float label_width;
  bool hovered;

  if (!editor)
  {
    return;
  }

  ui = &editor->ui;
  if (group_depth > 0u)
  {
    indent_width = LDK_UI_TREE_NODE_CHEVRON_WIDTH + LDK_UI_DEFAULT_SPACING +
        (float)(group_depth - 1u) *
            LDK_UI_TREE_NODE_INDENT_WIDTH;
  }
  label_width = editor->inspector_label_width - indent_width;
  if (label_width < 1.0f)
  {
    label_width = 1.0f;
  }

  ldk_ui_set_next_height(ui, ldk_ui_px(s_editor_ui_row_height));
  ldk_ui_begin_horizontal(ui);
  if (indent_width > 0.0f)
  {
    ldk_ui_set_next_width(ui, ldk_ui_px(indent_width));
    ldk_ui_spacer(ui);
  }
  ldk_ui_set_next_width(ui, ldk_ui_px(label_width));
  ldk_ui_label(ui, label ? label : "");

  if (!ui->mouse || !ui->current_window)
  {
    return;
  }

  label_rect = ldk_ui_last_bounding_rect(ui);
  spacing = ui->current_layout ? ui->current_layout->spacing
                               : LDK_UI_DEFAULT_SPACING;
  hit_width = spacing > s_editor_ui_row_splitter_hit_width
                  ? spacing
                  : s_editor_ui_row_splitter_hit_width;
  splitter_rect = label_rect;
  splitter_rect.x =
      label_rect.x + label_rect.w - (hit_width - spacing);
  splitter_rect.w = hit_width;

  cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
  hovered = ui->hovered_window_id == ui->current_window->id &&
            ldk_rectf_contains(
                &splitter_rect, (float)cursor.x, (float)cursor.y) &&
            ldk_rectf_contains(
                &ui->clip_rect, (float)cursor.x, (float)cursor.y);

  if (hovered || state->dragging)
  {
    ui->cursor_type = LDK_CURSOR_SIZE_WE;
  }

  if (hovered && !state->dragging &&
      ldk_os_mouse_button_down(
          (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    state->dragging = true;
    state->drag_start_x = cursor.x;
    state->drag_start_width = editor->inspector_label_width;
  }
}

/* Rows signal interaction boundaries; final snapshots are resolved after
 * the Inspector has written the edited value, at the end of the UI build. */
static bool s_editor_ui_undo_property_matches(const LDKEditorContext *editor,
    const LDKEditorUIUndoProperty *property)
{
  return property && property->size &&
      editor->undo.active &&
      editor->undo_row_key.owner == property->key.owner &&
      editor->undo_row_key.property == property->key.property;
}

static void s_editor_ui_undo_finish(LDKEditorContext *editor)
{
  if (ldk_editor_undo_has_active_change(&editor->undo))
  {
    if (!ldk_editor_undo_end_change_resolved(&editor->undo))
    {
      /* The property may have been deleted while it was being edited. */
      ldk_editor_undo_clear(&editor->undo);
    }
  }
  editor->undo_widget_id = 0;
  editor->undo_end_requested = false;
}

void ldki_editor_undo_frame_end(LDKEditorContext *editor)
{
  if (editor && ldk_editor_undo_has_active_change(&editor->undo) &&
      (editor->undo_end_requested || !editor->undo_row_seen))
  {
    s_editor_ui_undo_finish(editor);
  }
}

static void s_editor_ui_undo_row_update(LDKEditorContext *editor,
    const LDKEditorUIUndoProperty *property, LDKUIId control_id,
    bool editing, bool changed, bool completed)
{
  if (!editor || !property || !property->size || !property->value)
  {
    return;
  }
  /* Drawing an unrelated row does not end the active edit. Only a new
   * interaction may replace it; the previous value has already been written. */
  if (ldk_editor_undo_has_active_change(&editor->undo) &&
      !s_editor_ui_undo_property_matches(editor, property) &&
      (editing || changed))
  {
    s_editor_ui_undo_finish(editor);
  }
  /* Moving from X to Y ends the X transaction before the caller writes Y. */
  if (s_editor_ui_undo_property_matches(editor, property) && editing &&
      editor->undo_widget_id && control_id != editor->undo_widget_id)
  {
    if (!ldk_editor_undo_end_change(&editor->undo, property->value))
    {
      ldk_editor_undo_clear(&editor->undo);
    }
    editor->undo_widget_id = 0;
    editor->undo_end_requested = false;
  }
  if (!ldk_editor_undo_has_active_change(&editor->undo) &&
      (editing || changed) &&
      ldk_editor_undo_begin_change(&editor->undo, property->key,
          property->type, property->value, property->size))
  {
    editor->undo_row_key = property->key;
    editor->undo_widget_id = editing ? control_id : 0;
  }
  if (s_editor_ui_undo_property_matches(editor, property))
  {
    editor->undo_row_seen = true;
    if (completed || (!editing && editor->undo_widget_id) ||
        (editing && editor->undo_widget_id &&
            editor->undo_widget_id != control_id) ||
        (!editing && changed && !editor->undo_widget_id))
    {
      editor->undo_end_requested = true;
    }
  }
}

static bool s_editor_ui_undo_input_focused(LDKUIContext *ui, LDKUIId id)
{
  return id != 0 && ui->focused_id == id && ui->input_box_id == id;
}

bool ldk_editor_ui_row_bool(LDKEditorContext *editor, const char *label,
    u32 group_depth, bool value, bool readonly, const LDKEditorUIUndoProperty *undo_property)
{
  LDKUIContext *ui;
  if (!editor)
  {
    return value;
  }

  ui = &editor->ui;
  ldk_editor_ui_row_begin(editor, label, group_depth);
  ldk_ui_begin_disabled(ui, readonly);
  bool previous = value;
  value = ldk_ui_toggle(ui, value);
  ldk_ui_end_disabled(ui);
  s_editor_ui_undo_row_update(editor, undo_property, ui->last_id,
      false, !readonly && value != previous, true);
  return value;
}

float ldk_editor_ui_row_slider_float(LDKEditorContext *editor,
    const char *label, u32 group_depth, float value, float minimum,
    float maximum, bool readonly, const LDKEditorUIUndoProperty *undo_property)
{
  LDKUIContext *ui;
  if (!editor)
  {
    return value;
  }

  ui = &editor->ui;
  ldk_editor_ui_row_begin(editor, label, group_depth);
  ldk_ui_begin_disabled(ui, readonly);
  float previous = value;
  value = ldk_ui_slider_input(ui, value, minimum, maximum);
  ldk_ui_end_disabled(ui);
  LDKUIId id = ui->last_id;
  bool mouse_pressed = ui->mouse && ldk_os_mouse_button_is_pressed(
      (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
  bool mouse_up = ui->mouse && ldk_os_mouse_button_up(
      (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
  bool dragging = mouse_pressed && ui->active_id == id;
  bool text_editing = ui->slider_input.owner_id == id &&
      s_editor_ui_undo_input_focused(ui, ui->slider_input.id);
  s_editor_ui_undo_row_update(editor, undo_property,
      text_editing ? ui->slider_input.id : id,
      !readonly && (dragging || text_editing),
      !readonly && value != previous, mouse_up ||
      (!dragging && !text_editing && value != previous));
  return value;
}

u32 ldk_editor_ui_row_text(LDKEditorContext *editor, const char *label,
    u32 group_depth, char *value, u32 capacity, bool readonly, const LDKEditorUIUndoProperty *undo_property)
{
  LDKUIContext *ui;
  u32 result;
  if (!editor || !value || !capacity)
  {
    return 0;
  }

  ui = &editor->ui;
  ldk_editor_ui_row_begin(editor, label, group_depth);
  ldk_ui_begin_disabled(ui, readonly);
  result = ldk_ui_input_box(ui, value, capacity);
  ldk_ui_end_disabled(ui);
  LDKUIId id = ui->last_id;
  s_editor_ui_undo_row_update(editor, undo_property, id,
      !readonly && s_editor_ui_undo_input_focused(ui, id),
      !readonly && (result & LDK_UI_INPUT_BOX_CHANGED) != 0,
      (result & LDK_UI_INPUT_BOX_COMMITTED) != 0);
  return result;
}

void ldk_editor_ui_row_label(LDKEditorContext *editor, const char *label,
    u32 group_depth, const char *value)
{
  if (!editor)
  {
    return;
  }

  ldk_editor_ui_row_begin(editor, label, group_depth);
  ldk_ui_label(&editor->ui, value ? value : "");
  ldk_ui_end_horizontal(&editor->ui);
}

u32 ldk_editor_ui_row_enum(LDKEditorContext *editor, const char *label,
    u32 group_depth, const char *const *options, u32 count, u32 selected,
    bool readonly, const LDKEditorUIUndoProperty *undo_property)
{
  LDKUIContext *ui;
  u32 result;
  if (!editor || !options || !count)
  {
    return selected;
  }

  ui = &editor->ui;
  ldk_editor_ui_row_begin(editor, label, group_depth);
  ldk_ui_begin_disabled(ui, readonly);
  result = ldk_ui_combo_box(ui, options, count, selected);
  ldk_ui_end_disabled(ui);
  ldk_ui_end_horizontal(ui);
  s_editor_ui_undo_row_update(editor, undo_property, ui->last_id,
      false, !readonly && result != selected, true);
  return result;
}

void ldk_editor_ui_row_euler(LDKEditorContext *editor, const char *label,
    u32 group_depth, LDKEditorUIRowEulerFn draw, void *user, const LDKEditorUIUndoProperty *undo_property)
{
  if (!editor || !draw)
  {
    return;
  }
  /* Capture the original before the drawing callback can write it. */
  unsigned char initial[sizeof(Quat)];
  LDKEditorUIUndoProperty property = {0};
  bool valid = undo_property && undo_property->value &&
      undo_property->size == sizeof(initial);
  if (valid)
  {
    memcpy(initial, undo_property->value, sizeof(initial));
    property = *undo_property;
    property.value = initial;
  }
  ldk_editor_ui_row_begin(editor, label, group_depth);
  LDKUIId focused_input = draw(&editor->ui, user);
  ldk_ui_end_horizontal(&editor->ui);
  if (valid)
  {
    LDKUIContext *ui = &editor->ui;
    bool editing = s_editor_ui_undo_input_focused(ui, focused_input);
    bool changed = memcmp(initial, undo_property->value, sizeof(initial)) != 0;
    s_editor_ui_undo_row_update(editor, &property, focused_input,
        editing, changed, false);
  }
}

u32 ldk_editor_ui_row_atlas_region(LDKEditorContext *editor,
    const char *label, u32 group_depth, const char *const *names,
    u32 count, u32 selected, bool readonly, const LDKEditorUIUndoProperty *undo_property)
{
  return ldk_editor_ui_row_enum(editor, label, group_depth,
      names, count, selected, readonly, undo_property);
}

bool ldk_editor_ui_row_color(LDKEditorContext *editor, const char *label,
    u32 group_depth, rgba32 *color, bool readonly, const LDKEditorUIUndoProperty *undo_property)
{
  bool changed;
  if (!editor || !color)
  {
    return false;
  }
  ldk_editor_ui_row_begin(editor, label, group_depth);
  changed = ldki_editor_color_field(editor, color, readonly);
  ldk_ui_end_horizontal(&editor->ui);
  LDKUIContext *ui = &editor->ui;
  bool mouse_pressed = ui->mouse && ldk_os_mouse_button_is_pressed(
      (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
  bool editing = s_editor_ui_undo_input_focused(ui, ui->last_id) ||
      (mouse_pressed && (changed ||
          s_editor_ui_undo_property_matches(editor, undo_property)));
  s_editor_ui_undo_row_update(editor, undo_property, ui->focused_id,
      !readonly && editing, !readonly && changed,
      ui->mouse && ldk_os_mouse_button_up(
          (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT) && !editing);
  return changed;
}

/* Numerical rows leave text-edit state and numeric parsing to the caller. */
static u32 s_editor_ui_row_number(LDKEditorContext *editor, const char *label,
    u32 group_depth, char *buffer, u32 capacity, const float *float_value,
    bool readonly, LDKEditorUIRowInputFn input, void *user,
    const LDKEditorUIUndoProperty *undo_property)
{
  u32 result;
  LDKUIContext *ui;
  if (!editor || !input || !buffer || !capacity)
  {
    return LDK_UI_INPUT_BOX_NONE;
  }
  ui = &editor->ui;
  ldk_editor_ui_row_begin(editor, label, group_depth);
  ldk_ui_begin_disabled(ui, readonly);
  result = input(ui, user, 0u, buffer, capacity, float_value);
  ldk_ui_end_disabled(ui);
  LDKUIId id = ui->last_id;
  s_editor_ui_undo_row_update(editor, undo_property, id,
      !readonly && s_editor_ui_undo_input_focused(ui, id),
      !readonly && (result & LDK_UI_INPUT_BOX_CHANGED) != 0,
      (result & LDK_UI_INPUT_BOX_COMMITTED) != 0);
  return result;
}

static bool s_editor_ui_row_vector(LDKEditorContext *editor, const char *label,
    u32 group_depth, float **values, u32 count, bool axis_labels,
    bool readonly, LDKEditorUIRowFloatFn input, void *user,
    const LDKEditorUIUndoProperty *undo_property)
{
  bool changed = false;
  static const char *axes[] = {"X", "Y", "Z", "W"};
  LDKUIContext *ui;
  if (!editor || !input || !values || !count || count > 4u)
  {
    return false;
  }
  ui = &editor->ui;
  LDKUIId focused_input = 0;
  ldk_editor_ui_row_begin(editor, label, group_depth);
  for (u32 i = 0; i < count; ++i)
  {
    if (axis_labels)
    {
      ldk_ui_set_next_width(ui, ldk_ui_px(12.0f));
      ldk_ui_label(ui, axes[i]);
    }
    changed |= input(ui, user, i, values[i], readonly);
    if (s_editor_ui_undo_input_focused(ui, ui->last_id))
    {
      focused_input = ui->last_id;
    }
  }
  s_editor_ui_undo_row_update(editor, undo_property, focused_input,
      !readonly && focused_input != 0, !readonly && changed, false);
  return changed;
}


u32 ldk_editor_ui_row_int(LDKEditorContext *editor, const char *label,
    u32 group_depth, char *buffer, u32 capacity, bool readonly,
    LDKEditorUIRowInputFn input, void *user, const LDKEditorUIUndoProperty *undo_property)
{
  return s_editor_ui_row_number(editor, label, group_depth, buffer,
      capacity, NULL, readonly, input, user, undo_property);
}

u32 ldk_editor_ui_row_uint(LDKEditorContext *editor, const char *label,
    u32 group_depth, char *buffer, u32 capacity, bool readonly,
    LDKEditorUIRowInputFn input, void *user, const LDKEditorUIUndoProperty *undo_property)
{
  return s_editor_ui_row_number(editor, label, group_depth, buffer,
      capacity, NULL, readonly, input, user, undo_property);
}

u32 ldk_editor_ui_row_double(LDKEditorContext *editor, const char *label,
    u32 group_depth, char *buffer, u32 capacity, bool readonly,
    LDKEditorUIRowInputFn input, void *user, const LDKEditorUIUndoProperty *undo_property)
{
  return s_editor_ui_row_number(editor, label, group_depth, buffer,
      capacity, NULL, readonly, input, user, undo_property);
}

u32 ldk_editor_ui_row_float(LDKEditorContext *editor, const char *label,
    u32 group_depth, char *buffer, u32 capacity, const float *value,
    bool readonly, LDKEditorUIRowInputFn input, void *user, const LDKEditorUIUndoProperty *undo_property)
{
  return s_editor_ui_row_number(editor, label, group_depth, buffer,
      capacity, value, readonly, input, user, undo_property);
}

bool ldk_editor_ui_row_vec2(LDKEditorContext *editor, const char *label,
    u32 group_depth, float **values, bool readonly,
    LDKEditorUIRowFloatFn input, void *user, const LDKEditorUIUndoProperty *undo_property)
{
  return s_editor_ui_row_vector(editor, label, group_depth, values, 2u,
      false, readonly, input, user, undo_property);
}

bool ldk_editor_ui_row_vec3(LDKEditorContext *editor, const char *label,
    u32 group_depth, float **values, bool readonly,
    LDKEditorUIRowFloatFn input, void *user, const LDKEditorUIUndoProperty *undo_property)
{
  return s_editor_ui_row_vector(editor, label, group_depth, values, 3u,
      true, readonly, input, user, undo_property);
}

bool ldk_editor_ui_row_vec4(LDKEditorContext *editor, const char *label,
    u32 group_depth, float **values, bool readonly,
    LDKEditorUIRowFloatFn input, void *user, const LDKEditorUIUndoProperty *undo_property)
{
  return s_editor_ui_row_vector(editor, label, group_depth, values, 4u,
      false, readonly, input, user, undo_property);
}


static const char *s_editor_asset_info_path(const LDKAssetInfo *info,
    LDKAssetPath *resolved)
{
  if (!info || !info->asset_path.length) return "";
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  if (source && ldk_asset_source_reference_resolve(
          source, info->asset_path.buf, resolved)) return resolved->buf;
  return ldk_asset_reference_is_guid(info->asset_path.buf)
      ? "(missing asset)" : info->asset_path.buf;
}

LDKUIIcon ldki_editor_reference_clear_icon(LDKEditorContext *editor)
{
  LDKUIIcon icon = {0};
  icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_CANCEL_BUTTON];
  icon.size = ldk_sizef(16.0f, 16.0f);
  icon.color_role = LDK_UI_ICON_COLOR_DEFAULT;
  return icon;
}

static bool s_editor_ui_asset_clear_button(LDKEditorContext *editor,
    bool readonly, bool has_value)
{
  LDKUIContext *ui = &editor->ui;
  LDKUIIcon icon = ldki_editor_reference_clear_icon(editor);
  ldk_ui_set_next_width(ui, ldk_ui_px(S_EDITOR_REFERENCE_CLEAR_WIDTH));
  ldk_ui_begin_disabled(ui, readonly || !has_value);
  bool clear = ldk_ui_icon_button(ui, icon, NULL);
  ldk_ui_end_disabled(ui);
  return clear && !readonly && has_value;
}

/* File Explorer drag payloads distinguish physical files from package
 * entries. Never interpret a physical relative path as a package key. */
static bool s_editor_ui_asset_filesystem_selection(
    LDKEditorContext *editor, XFSPath *path)
{
  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  LDKAssetPath logical = {0};
  if (source && ldk_asset_source_path_from_filesystem(source, path, &logical))
    return x_fs_path_set(path, logical.buf);
  ldk_os_dialog_show_error(editor->window, "Asset",
      "Choose an asset inside the runtree folder.");
  return false;
}

LDKEditorUIRowSlotAction ldk_editor_ui_asset_slot(
    LDKEditorContext *editor,
    const LDKAssetInfo *info, bool readonly, bool optional, bool has_value,
    const char *dialog_title, const char *filter, XFSPath *path)
{
  LDKUIContext *ui;
  LDKUIRect target;
  char display[X_FS_PATH_MAX_LENGTH];
  bool assign = false;
  bool clear = false;

  if (!editor || !path)
  {
    return LDK_EDITOR_UI_ROW_SLOT_NONE;
  }

  ui = &editor->ui;
  LDKAssetPath resolved_path = {0};
  snprintf(display, sizeof(display), "%s",
      s_editor_asset_info_path(info, &resolved_path));
  ldk_ui_begin_disabled(ui, true);
  ldk_ui_input_box(ui, display, sizeof(display));
  target = ldk_ui_last_bounding_rect(ui);
  ldk_ui_end_disabled(ui);

  if (info && info->asset_path.length && ui->mouse && !ui->active_id &&
      ui->current_window &&
      ui->hovered_window_id == ui->current_window->id &&
      ldk_os_mouse_button_down((LDKMouseState *)ui->mouse,
          LDK_MOUSE_BUTTON_LEFT))
  {
    LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
    if (ldk_rectf_contains(&target, (float)cursor.x, (float)cursor.y) &&
        ldk_rectf_contains(&ui->clip_rect, (float)cursor.x, (float)cursor.y))
    {
      ldki_editor_file_explorer_reveal_asset(editor, display);
    }
  }

  if (!readonly && ui->mouse && ui->active_id && ui->current_window &&
      ui->hovered_window_id == ui->current_window->id &&
      ldk_os_mouse_button_up((LDKMouseState *)ui->mouse,
          LDK_MOUSE_BUTTON_LEFT))
  {
    LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
    if (ldk_rectf_contains(&target, (float)cursor.x, (float)cursor.y) &&
        ldk_rectf_contains(&ui->clip_rect, (float)cursor.x, (float)cursor.y))
    {
      u32 payload_type = 0;
      assign = ldk_ui_drag_n_drop_payload_get_and_remove(
          &payload_type, path) &&
          (payload_type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_FILE_PATH ||
           payload_type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_ASSET_PATH);
      if (assign && payload_type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_FILE_PATH)
        assign = s_editor_ui_asset_filesystem_selection(editor, path);
    }
  }

  ldk_ui_set_next_width(ui, ldk_ui_px(28.0f));
  ldk_ui_begin_disabled(ui, readonly);
  if (ldk_ui_button(ui, "..."))
  {
    assign = ldk_os_dialog_show_open_file(
        editor->window, dialog_title, filter, path);
    if (assign) assign = s_editor_ui_asset_filesystem_selection(editor, path);
  }
  ldk_ui_end_disabled(ui);

  if (optional)
  {
    clear = s_editor_ui_asset_clear_button(editor, readonly, has_value);
  }

  return clear ? LDK_EDITOR_UI_ROW_SLOT_CLEAR
               : assign ? LDK_EDITOR_UI_ROW_SLOT_ASSIGN
                        : LDK_EDITOR_UI_ROW_SLOT_NONE;
}

/* Shared fixed-size asset slots contain a disabled path input, an
 * optional clear button and a file-picker button. Their non-widget drop
 * target is mouse-driven: keep all of these rows alive during a drag or
 * a mouse press/release, and let the generic cache protect Tab focus.
 * Revision includes every bit that changes the set of enabled controls. */
bool ldki_editor_ui_asset_row_should_draw(LDKEditorContext *editor,
    const char *label, u32 group_depth, bool readonly, bool optional,
    bool has_value, LDKUIVirtualRowToken *token)
{
  memset(token, 0, sizeof(*token));
  if (!editor) return true;
  LDKUIContext *ui = &editor->ui;
  if (ui->active_id ||
      (ui->mouse &&
       (ldk_os_mouse_button_down((LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT) ||
        ldk_os_mouse_button_up((LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT))))
    return true;

  u32 width_bits;
  memcpy(&width_bits, &editor->inspector_label_width, sizeof(width_bits));
  u64 revision = ((u64)width_bits << 32) | ((u64)group_depth << 3) |
      (readonly ? 1u : 0u) | (optional ? 2u : 0u) | (has_value ? 4u : 0u);
  /* Label can be dynamic even if its enclosing ID scope is unchanged. */
  const unsigned char *p = (const unsigned char *)(label ? label : "");
  for (; *p; ++p) revision = (revision ^ *p) * UINT64_C(1099511628211);

  return ldk_ui_virtual_row_begin(ui, LDK_EDITOR_UI_PROPERTY_ROW_HEIGHT,
      revision, editor->undo_widget_id, token);
}

static LDKEditorUIRowSlotAction s_editor_ui_row_slot_asset(
    LDKEditorContext *editor, const char *label, u32 group_depth,
    const LDKAssetInfo *info, bool readonly, bool optional, bool has_value,
    const char *dialog_title, const char *filter, XFSPath *path)
{
  if (!editor || !path) return LDK_EDITOR_UI_ROW_SLOT_NONE;
  LDKUIVirtualRowToken token;
  if (!ldki_editor_ui_asset_row_should_draw(editor, label, group_depth,
          readonly, optional, has_value, &token))
    return LDK_EDITOR_UI_ROW_SLOT_NONE;

  ldk_editor_ui_row_begin(editor, label, group_depth);
  LDKEditorUIRowSlotAction action = ldk_editor_ui_asset_slot(editor, info,
      readonly, optional, has_value, dialog_title, filter, path);
  ldk_ui_end_horizontal(&editor->ui);
  ldk_ui_virtual_row_end(&editor->ui, &token);
  return action;
}

#define S_EDITOR_SLOT_ROW(name, filter_title, filter_string) \
LDKEditorUIRowSlotAction ldk_editor_ui_row_slot_##name(LDKEditorContext *editor, \
    const char *label, u32 group_depth, const LDKAssetInfo *info, \
    bool readonly, XFSPath *path, const LDKEditorUIUndoProperty *undo_property) \
{ \
  (void)undo_property; \
  return s_editor_ui_row_slot_asset(editor, label, group_depth, info, readonly, \
      false, false, filter_title, filter_string, path); \
}

S_EDITOR_SLOT_ROW(mesh, "Choose mesh", "Meshes\0*.mesh\0\0")
S_EDITOR_SLOT_ROW(audio, "Choose audio", "Audio\0*.wav;*.mp3;*.flac\0\0")
S_EDITOR_SLOT_ROW(animation, "Choose animation", "Animation\0*.anim\0\0")

#undef S_EDITOR_SLOT_ROW

LDKEditorUIRowSlotAction ldk_editor_ui_row_slot_font(LDKEditorContext *editor,
    const char *label, u32 group_depth, const LDKAssetInfo *info,
    bool readonly, bool has_value, XFSPath *path,
    const LDKEditorUIUndoProperty *undo_property)
{
  (void)undo_property;
  return s_editor_ui_row_slot_asset(editor, label, group_depth, info, readonly,
      true, has_value, "Choose font", "Fonts\0*.ttf;*.otf\0\0", path);
}

LDKEditorUIRowSlotAction ldk_editor_ui_row_slot_prefab(LDKEditorContext *editor,
    const char *label, u32 group_depth, const LDKAssetInfo *info,
    bool readonly, bool optional, bool has_value, XFSPath *path,
    const LDKEditorUIUndoProperty *undo_property)
{
  (void)undo_property;
  return s_editor_ui_row_slot_asset(editor, label, group_depth, info, readonly,
      optional, has_value, "Choose prefab", "Prefabs\0*.prefab\0\0", path);
}

LDKEditorUIRowSlotAction ldk_editor_ui_row_slot_material(LDKEditorContext *editor,
    const char *label, u32 group_depth, const LDKAssetInfo *info,
    bool readonly, bool optional, bool has_value, XFSPath *path, const LDKEditorUIUndoProperty *undo_property)
{
  (void)undo_property;
  return s_editor_ui_row_slot_asset(editor, label, group_depth, info, readonly,
      optional, has_value, "Choose material", "Materials\0*.tml\0\0", path);
}

LDKEditorUIRowSlotAction ldk_editor_ui_row_slot_skybox(LDKEditorContext *editor,
    const char *label, u32 group_depth, const LDKAssetInfo *info,
    bool readonly, bool optional, bool has_value, XFSPath *path, const LDKEditorUIUndoProperty *undo_property)
{
  (void)undo_property;
  return s_editor_ui_row_slot_asset(editor, label, group_depth, info, readonly,
      optional, has_value, "Choose skybox", "Skyboxes\0*.skybox\0\0", path);
}

LDKEditorUIRowSlotAction ldk_editor_ui_row_slot_texture_atlas(LDKEditorContext *editor,
    const char *label, u32 group_depth, const LDKAssetInfo *info,
    bool readonly, bool has_value, XFSPath *path, const LDKEditorUIUndoProperty *undo_property)
{
  (void)undo_property;
  return s_editor_ui_row_slot_asset(editor, label, group_depth, info, readonly,
      true, has_value, "Choose texture atlas", "Texture Atlas\0*.atlas\0\0", path);
}

/* The material texture slot may reference an image OR an atlas. Keep the
 * generic image picker image-only so unrelated image fields stay type-safe. */
static LDKEditorUIRowSlotAction s_editor_ui_row_slot_image_filtered(LDKEditorContext *editor,
    const char *label, const char *dialog_title, u32 group_depth, const LDKAssetInfo *info,
    bool readonly, bool optional, bool has_value, bool *expanded,
    XFSPath *path, const LDKEditorUIUndoProperty *undo_property,
    const char *file_filter)
{
  (void)undo_property;
  LDKUIContext *ui;
  LDKUIRect target;
  char display[X_FS_PATH_MAX_LENGTH];
  bool assign = false;
  bool clear = false;

  if (!editor || !label || !dialog_title || !path)
  {
    return LDK_EDITOR_UI_ROW_SLOT_NONE;
  }

  ui = &editor->ui;
  LDKUIVirtualRowToken token = {0};
  /* Expandable thumbnails have dynamic layout/state and stay unvirtualized. */
  if (!expanded && !ldki_editor_ui_asset_row_should_draw(editor, label,
          group_depth, readonly, optional, has_value, &token))
    return LDK_EDITOR_UI_ROW_SLOT_NONE;

  LDKAssetPath resolved_path = {0};
  snprintf(display, sizeof(display), "%s", info
      ? (info->asset_path.length
          ? s_editor_asset_info_path(info, &resolved_path) : "Generated image")
      : "");

  if (expanded)
  {
    ldk_ui_begin_horizontal(ui);
    ldk_ui_set_next_width(ui, ldk_ui_px(editor->inspector_label_width));
    *expanded = ldk_ui_tree_node(ui, label, *expanded, 0, 0);
  }
  else
  {
    ldk_editor_ui_row_begin(editor, label, group_depth);
  }

  ldk_ui_begin_disabled(ui, true);
  ldk_ui_input_box(ui, display, sizeof(display));
  target = ldk_ui_last_bounding_rect(ui);
  ldk_ui_end_disabled(ui);

  if (info && info->asset_path.length && ui->mouse && !ui->active_id &&
      ui->current_window &&
      ui->hovered_window_id == ui->current_window->id &&
      ldk_os_mouse_button_down((LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
    if (ldk_rectf_contains(&target, (float)cursor.x, (float)cursor.y) &&
        ldk_rectf_contains(&ui->clip_rect, (float)cursor.x, (float)cursor.y))
    {
      ldki_editor_file_explorer_reveal_asset(editor, display);
    }
  }

  if (!readonly && ui->mouse && ui->active_id && ui->current_window &&
      ui->hovered_window_id == ui->current_window->id &&
      ldk_os_mouse_button_up((LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
    if (ldk_rectf_contains(&target, (float)cursor.x, (float)cursor.y) &&
        ldk_rectf_contains(&ui->clip_rect, (float)cursor.x, (float)cursor.y))
    {
      u32 payload_type = 0;
      assign = ldk_ui_drag_n_drop_payload_get_and_remove(&payload_type, path) &&
          (payload_type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_FILE_PATH ||
           payload_type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_ASSET_PATH);
      if (assign && payload_type == LDK_EDITOR_DRAG_N_DROP_PAYLOAD_FILE_PATH)
        assign = s_editor_ui_asset_filesystem_selection(editor, path);
    }
  }

  ldk_ui_set_next_width(ui, ldk_ui_px(28.0f));
  ldk_ui_begin_disabled(ui, readonly);
  if (ldk_ui_button(ui, "..."))
  {
    assign = ldk_os_dialog_show_open_file(editor->window, dialog_title,
        file_filter, path);
    if (assign) assign = s_editor_ui_asset_filesystem_selection(editor, path);
  }
  ldk_ui_end_disabled(ui);

  if (optional)
  {
    clear = s_editor_ui_asset_clear_button(editor, readonly, has_value);
  }

  ldk_ui_end_horizontal(ui);
  ldk_ui_virtual_row_end(ui, &token);
  return clear ? LDK_EDITOR_UI_ROW_SLOT_CLEAR
               : assign ? LDK_EDITOR_UI_ROW_SLOT_ASSIGN
                        : LDK_EDITOR_UI_ROW_SLOT_NONE;
}

LDKEditorUIRowSlotAction ldk_editor_ui_row_slot_image(LDKEditorContext *editor,
    const char *label, const char *dialog_title, u32 group_depth, const LDKAssetInfo *info,
    bool readonly, bool optional, bool has_value, bool *expanded,
    XFSPath *path, const LDKEditorUIUndoProperty *undo_property)
{
  return s_editor_ui_row_slot_image_filtered(editor, label, dialog_title,
      group_depth, info, readonly, optional, has_value, expanded, path,
      undo_property, "Images\0*.png;*.jpg;*.jpeg;*.bmp;*.tga\0\0");
}

LDKEditorUIRowSlotAction ldk_editor_ui_row_slot_material_texture(
    LDKEditorContext *editor, const char *label, const char *dialog_title,
    u32 group_depth, const LDKAssetInfo *info, bool readonly, bool optional,
    bool has_value, bool *expanded, XFSPath *path,
    const LDKEditorUIUndoProperty *undo_property)
{
  return s_editor_ui_row_slot_image_filtered(editor, label, dialog_title,
      group_depth, info, readonly, optional, has_value, expanded, path,
      undo_property,
      "Images and atlases\0*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.atlas\0\0");
}

LDKUITextureHandle ldki_editor_debug_view_texture_get(LDKEditorContext *editor,
    LDKRendererViewId view_id)
{
  const struct LDKEditorDebugViewState *state = &editor->debug_view;
  if (state->id == 0)
    return ldk_renderer_view_texture_get(editor->renderer, view_id);
  return ldk_renderer_view_debug_texture_request(editor->renderer,
      view_id, state->id, state->range_min, state->range_max);
}

void ldki_editor_debug_view_status_show(LDKEditorContext *editor,
    LDKRendererViewId view_id, LDKUITextureHandle texture,
    LDKUIRect rect, LDKUIId id)
{
  if (editor->debug_view.id == 0 || rect.w <= 0.0f || rect.h <= 0.0f)
    return;

  const char *text = NULL;
  if (texture == (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE)
    text = "Debug texture unavailable";
  else if (ldk_renderer_view_debug_status_get(editor->renderer,
               view_id, editor->debug_view.id) == LDK_RENDERER_DEBUG_UNAVAILABLE)
    text = "Pass not produced";

  if (!text)
    return;

  /* Draw in the existing image area, never create a layout row. */
  LDKUIContext *ui = &editor->ui;
  rect.x += LDK_UI_DEFAULT_SPACING;
  rect.y += LDK_UI_DEFAULT_SPACING;
  rect.w = fmaxf(0.0f, rect.w - 2.0f * LDK_UI_DEFAULT_SPACING);
  rect.h = fminf(rect.h, LDK_UI_DEFAULT_CONTROL_HEIGHT);
  rect.w = fminf(rect.w, ldk_ttf_measure_text_cstr(ui->font, text).w +
      2.0f * LDK_UI_DEFAULT_SPACING);
  rgba32 color = ui->theme.colors[LDK_UI_COLOR_TEXT];
  ldk_ui_widget_gradient(ui, 0, 0x202020FFu, 0x202020FFu,
      0x202020FFu, 0x202020FFu, rect);
  ui->theme.colors[LDK_UI_COLOR_TEXT] = 0xFFFFFFFFu;
  ldk_ui_widget_label(ui, id, text, rect);
  ui->theme.colors[LDK_UI_COLOR_TEXT] = color;
}

bool ldki_editor_view_texture_show(LDKEditorContext *editor,
    LDKUITextureHandle texture, LDKUIId panel_id, LDKUIId image_id,
    LDKUIRect *out_image_rect)
{
  LDKUIContext *ui = &editor->ui;

  if (ui->current_layout == NULL ||
      editor->renderer->game_width == 0 ||
      editor->renderer->game_height == 0)
  {
    return false;
  }

  LDKUIRect content_rect = ui->current_layout->content_rect;
  float content_bottom = content_rect.y + content_rect.h;
  content_rect.y = ui->current_layout->cursor.y;
  content_rect.h = content_bottom - content_rect.y;

  if (content_rect.w <= 0.0f || content_rect.h <= 0.0f)
  {
    return false;
  }

  // Record the full Game panel, not the letterboxed image. The engine
  // consumes its physical dimensions before target creation next frame.
  ldk_engine_editor_presentation_area_set(
      content_rect.x * editor->ui_frame_scale,
      content_rect.y * editor->ui_frame_scale,
      content_rect.w * editor->ui_frame_scale,
      content_rect.h * editor->ui_frame_scale);

  rgba32 panel_bg = ui->theme.colors[LDK_UI_COLOR_PANEL_BG];
  ui->theme.colors[LDK_UI_COLOR_PANEL_BG] = 0x000000FFu;
  ldk_ui_widget_panel(ui, panel_id, content_rect);
  ui->theme.colors[LDK_UI_COLOR_PANEL_BG] = panel_bg;

  if (texture == (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE)
  {
    if (out_image_rect != NULL)
      *out_image_rect = content_rect;
    return false;
  }

  float game_aspect = (float)editor->renderer->game_width /
                      (float)editor->renderer->game_height;
  float content_aspect = content_rect.w / content_rect.h;
  LDKUIRect image_rect = content_rect;

  if (content_aspect > game_aspect)
  {
    image_rect.w = content_rect.h * game_aspect;
    image_rect.x += (content_rect.w - image_rect.w) * 0.5f;
  }
  else
  {
    image_rect.h = content_rect.w / game_aspect;
    image_rect.y += (content_rect.h - image_rect.h) * 0.5f;
  }

  /* When the game target is sized to the panel, present exact physical
   * pixels, including at fractional editor UI/DPI scales. A resize can
   * temporarily expose the previous frame's target; then fall back to fit. */
  if (editor->use_game_view_resolution && editor->ui_frame_scale > 0.0f)
  {
    const float scale = editor->ui_frame_scale;
    const float left = ceilf(content_rect.x * scale);
    const float top = ceilf(content_rect.y * scale);
    const float right = floorf(content_rect.x * scale + content_rect.w * scale);
    const float bottom = floorf(content_rect.y * scale + content_rect.h * scale);
    const float width = (float)editor->renderer->game_width;
    const float height = (float)editor->renderer->game_height;
    if (width <= right - left && height <= bottom - top)
    {
      image_rect = (LDKUIRect){
          (left + floorf((right - left - width) * 0.5f)) / scale,
          (top + floorf((bottom - top - height) * 0.5f)) / scale,
          width / scale, height / scale};
    }
  }

  ldk_ui_widget_image(ui, image_id, texture,
      ldk_renderer_view_texture_uv_get(editor->renderer), image_rect);

  if (out_image_rect != NULL)
  {
    *out_image_rect = image_rect;
  }

  return true;
}
