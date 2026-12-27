#ifndef LDK_EDITOR_DOCK_H
#define LDK_EDITOR_DOCK_H

#include "../ldk_editor_internal.h"

// Editor window IDs are stored in the docking layout and must therefore be
// stable across runs. The value is intentionally just an application-defined
// integer. It must be non-zero and unique among the windows registered by the
// editor and its tools. Do not use an address as an ID.

typedef enum LDKEditorEventTag
{
  LDK_EDITOR_EVENT_WINDOW_CLOSED = 1
} LDKEditorEventTag;

typedef void (*LDKEditorWindowFunction)(LDKEditor *editor, void *data);
typedef u32 LDKEditorWindowId;

typedef struct LDKEditorWindow
{
  LDKEditorWindowId id;
  const char *title;
  LDKEditorWindowFunction function;
  void *data;
} LDKEditorWindow;

// Stable IDs reserved by the editor. User tools should define their own
// persistent non-zero values outside this range.

#define LDK_EDITOR_WINDOW_PROJECT_EXPLORER ((LDKEditorWindowId)0x4C444B01u)
#define LDK_EDITOR_WINDOW_SCENE ((LDKEditorWindowId)0x4C444B02u)
#define LDK_EDITOR_WINDOW_INSPECTOR ((LDKEditorWindowId)0x4C444B03u)
#define LDK_EDITOR_WINDOW_CONSOLE ((LDKEditorWindowId)0x4C444B04u)
#define LDK_EDITOR_WINDOW_GAME ((LDKEditorWindowId)0x4C444B05u)
#define LDK_EDITOR_WINDOW_HIERARCHY ((LDKEditorWindowId)0x4C444B06u)
#define LDK_EDITOR_WINDOW_CREATE_PROJECT ((LDKEditorWindowId)0x4C444B07u)
#define LDK_EDITOR_WINDOW_SCENE_CATALOG ((LDKEditorWindowId)0x4C444B08u)
#define LDK_EDITOR_WINDOW_TAG_CATALOG ((LDKEditorWindowId)0x4C444B09u)
#define LDK_EDITOR_WINDOW_PACKAGE_CATALOG ((LDKEditorWindowId)0x4C444B0Bu)

#define LDK_EDITOR_WINDOW_PROFILER ((LDKEditorWindowId)0x4C444B0Cu)
#define LDK_EDITOR_WINDOW_SETTINGS ((LDKEditorWindowId)0x4C444B0Du)
#define LDK_EDITOR_WINDOW_PROJECT ((LDKEditorWindowId)0x4C444B0Eu)
#define LDK_EDITOR_WINDOW_THEME_EDITOR ((LDKEditorWindowId)0x4C444B0Fu)
#define LDK_EDITOR_WINDOW_ANIMATION ((LDKEditorWindowId)0x4C444B10u)
#define LDK_EDITOR_WINDOW_TEXTURE_ATLAS ((LDKEditorWindowId)0x4C444B11u)
#define LDK_EDITOR_WINDOW_SCHEMATICS ((LDKEditorWindowId)0x4C444B12u)
#define LDK_EDITOR_WINDOW_LAYER_CATALOG ((LDKEditorWindowId)0x4C444B13u)

u32 ldki_editor_dock_layout_count(void);
const char *ldki_editor_dock_layout_name_get(u32 index);
const char *ldki_editor_dock_layout_current_name_get(void);
/* Saves the dock TML representation to the dock file under a specific name. */
bool ldki_editor_dock_layout_save(XStrBuilder *out);
/* Loads the dock TML representation from the dock file under a specific name. */
bool ldki_editor_dock_layout_load(const char *layout_name);
/* Makes the named dock layout the default layout. */
bool ldki_editor_dock_set_current(const char *layout_name);
bool ldki_editor_dock_layout_create(const char *layout_name);
bool ldki_editor_dock_layout_delete(const char *layout_name);
bool ldki_editor_window_remove(LDKEditorWindowId window_id);
bool ldki_editor_window_is_focused(
    LDKEditorContext *editor, LDKEditorWindowId window_id);
u32 ldki_editor_window_count(void);
const LDKEditorWindow *ldki_editor_window_at(u32 index);
bool ldki_editor_window_show(LDKEditorWindowId window_id);
bool ldki_editor_window_activate(LDKEditorWindowId window_id);
bool ldki_editor_window_is_open(LDKEditorWindowId window_id);
void ldki_editor_window_invalidate(
    LDKEditorContext *editor, LDKEditorWindowId window_id);
bool ldki_editor_window_hide(LDKEditorWindowId window_id);
bool ldki_editor_window_add(LDKEditor *editor, const LDKEditorWindow *window);
bool ldki_editor_dock_windows_register(LDKEditorContext *editor);
bool ldki_editor_dock_init(LDKEditorContext *editor);
void ldki_editor_dock_update(LDKEditorContext *editor);
/* Commit a flyout's requested focus after the entire editor UI is built. */
void ldki_editor_dock_frame_end(LDKEditorContext *editor);
void ldki_editor_dock_terminate(LDKEditorContext *editor);
bool ldki_editor_dock_switcher_key(
    LDKEditorContext *editor, const LDKKeyboardEvent *key);
void ldki_editor_dock_switcher_cancel(LDKEditorContext *editor);
void ldki_editor_dock_switcher_filter_input(LDKEditorContext *editor,
    LDKKeyboardState *keyboard, LDKMouseState *mouse);
void ldki_editor_dock_switcher_draw(LDKEditorContext *editor);

#endif // LDK_EDITOR_DOCK_H
