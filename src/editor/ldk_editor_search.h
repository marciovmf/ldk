#ifndef LDK_EDITOR_SEARCH_H
#define LDK_EDITOR_SEARCH_H

#include <module/ldk_ui.h>
#include <ldk_os.h>
#include <ctype.h>
#include <math.h>
#include <string.h>

/* Shared with the Script Editor's node catalog. */
static inline bool ldki_editor_search_matches(const char *name, const char *filter)
{
  if (!filter[0]) return true;
  if (!name) return false;
  for (; *name; ++name)
  {
    const char *a = name;
    const char *b = filter;
    while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b))
    {
      ++a;
      ++b;
    }
    if (!*b) return true;
  }
  return false;
}

typedef struct LDKEditorSearch
{
  char filter[X_SMALLSTR_MAX_LENGTH + 1];
  LDKUIId input_id;
  u32 selected;
  u32 count;
  bool focused;
  bool commit;
  bool reveal;
  bool focus_requested;
  LDKUIPoint scroll;
} LDKEditorSearch;

static inline void ldki_editor_search_reset(LDKEditorSearch *search)
{
  *search = (LDKEditorSearch){0};
}

static inline u32 ldki_editor_search_input(LDKUIContext *ui,
    LDKEditorSearch *search)
{
  if (search->focus_requested)
  {
    ldk_ui_set_next_focus(ui);
    search->focus_requested = false;
  }
  u32 result = ldk_ui_input_box(ui, search->filter, sizeof(search->filter));
  search->input_id = ui->last_id;
  search->focused = ui->focused_id == search->input_id;
  search->commit = search->focused && (result & LDK_UI_INPUT_BOX_COMMITTED);
  search->reveal = false;

  if (result & LDK_UI_INPUT_BOX_CHANGED)
  {
    search->selected = 0;
    search->count = 0;
    search->scroll = (LDKUIPoint){0};
  }
  else if (search->focused && ui->keyboard && search->count)
  {
    LDKKeyboardState *keyboard = (LDKKeyboardState *)ui->keyboard;
    if (ldk_os_keyboard_key_down(keyboard, LDK_KEYCODE_DOWN) &&
        search->selected + 1 < search->count)
    {
      ++search->selected;
      search->reveal = true;
    }
    else if (ldk_os_keyboard_key_down(keyboard, LDK_KEYCODE_UP) &&
        search->selected > 0)
    {
      --search->selected;
      search->reveal = true;
    }
  }
  return result;
}

static inline bool ldki_editor_search_selected(
    const LDKEditorSearch *search, u32 index)
{
  return search->focused && search->selected == index;
}

static inline void ldki_editor_search_reveal(LDKUIContext *ui,
    LDKEditorSearch *search, u32 index, LDKUIRect rect, LDKUIPoint *scroll)
{
  if (!search->reveal || !ldki_editor_search_selected(search, index))
    return;
  LDKUIRect view = ui->clip_rect;
  if (rect.y < view.y)
    scroll->y = fmaxf(0.0f, scroll->y + rect.y - view.y);
  else if (rect.y + rect.h > view.y + view.h)
    scroll->y += rect.y + rect.h - view.y - view.h;
  search->reveal = false;
}

static inline void ldki_editor_search_count_set(
    LDKEditorSearch *search, u32 count)
{
  search->count = count;
  if (search->selected >= count)
    search->selected = count ? count - 1 : 0;
}

static inline void ldki_editor_search_release_focus(
    LDKUIContext *ui, LDKEditorSearch *search)
{
  if (search->input_id && ui->input_box_id == search->input_id)
    ui->input_box_id = 0;
  if (search->input_id && ui->focused_id == search->input_id)
    ui->focused_id = 0;
  if (ui->current_window && search->input_id &&
      ui->current_window->focused_id == search->input_id)
    ui->current_window->focused_id = 0;
  search->focused = false;
}

/* Popup catalogs share a focused input and a scrollable list. The owner
 * still decides which entries are eligible and how to add them. */
static inline bool ldki_editor_search_popup_begin(LDKUIContext *ui,
    LDKEditorSearch *search, LDKUIId popup, float width)
{
  if (!ldk_ui_begin_popup(ui, popup))
  {
    ldki_editor_search_release_focus(ui, search);
    return false;
  }
  ldk_ui_set_next_width(ui, ldk_ui_px(width));
  u32 result = ldki_editor_search_input(ui, search);
  if ((result & LDK_UI_INPUT_BOX_CANCELED) ||
      (ui->keyboard && ldk_os_keyboard_key_down(
          (LDKKeyboardState *)ui->keyboard, LDK_KEYCODE_ESCAPE)))
  {
    ldk_ui_close_current_popup(ui);
    ldki_editor_search_release_focus(ui, search);
    ldk_ui_end_popup(ui);
    return false;
  }

  ldk_ui_set_next_width(ui, ldk_ui_px(width));
  ldk_ui_set_next_height(ui, ldk_ui_px(fminf(
      10.0f * (LDK_UI_DEFAULT_CONTROL_HEIGHT + LDK_UI_DEFAULT_SPACING),
      ui->viewport.h * 0.6f)));
  search->scroll = ldk_ui_begin_scrollview(ui, search->scroll,
      LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED);
  return true;
}

static inline bool ldki_editor_search_popup_item(LDKUIContext *ui,
    LDKEditorSearch *search, const char *name, u32 index)
{
  bool selected = ldki_editor_search_selected(search, index);
  ldk_ui_set_next_width(ui, ldk_ui_fill());
  bool clicked = selected
      ? !ldk_ui_toggle_button(ui, name, true)
      : ldk_ui_button_flat(ui, name);
  ldki_editor_search_reveal(ui, search, index,
      ldk_ui_last_bounding_rect(ui), &search->scroll);
  return clicked || (selected && search->commit);
}

static inline void ldki_editor_search_popup_end(LDKUIContext *ui,
    LDKEditorSearch *search, LDKUIId popup, u32 count)
{
  ldki_editor_search_count_set(search, count);
  ldk_ui_end_scrollview(ui);
  ldk_ui_end_popup(ui);
  if (!ldk_ui_popup_is_open(ui, popup))
    ldki_editor_search_release_focus(ui, search);
}

#endif
