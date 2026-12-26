#include "ldk_editor_project_create.h"
#include "../ldk_editor_internal.h"
#include "../ldk_editor_build.h"
#include "../ldk_editor_console.h"
#include "../dock/ldk_editor_dock.h"
#include "ldk_editor_project.h"
#include "ldk_editor_project_options.h"
#include "ldk_editor_project_window.h"
#include "ldk_os.h"
#include <module/ldk_ui.h>

static XSmallstr s_project_name = {0};
static XFSPath s_project_path = {0};
static u32 s_generator = 0;
static XFSPath s_generated_project_file = {0};

static void s_editor_project_create_draft_clear(void)
{
  s_project_name = (XSmallstr){0};
  s_project_path = (XFSPath){0};
  s_generated_project_file = (XFSPath){0};
  s_generator = 0;
}

void ldki_editor_project_create_window_success(LDKEditorContext *editor)
{
  s_editor_project_create_draft_clear();
  editor->create_project_window_close_requested = true;
}

void ldki_editor_project_create_window_mark_generated(const XFSPath *path)
{
  s_generated_project_file = *path;
}

bool ldki_editor_project_create_window_can_resume(const XFSPath *path)
{
  return s_generated_project_file.length != 0 &&
      x_fs_path_compare(&s_generated_project_file, path) == 0 &&
      x_fs_path_is_file(path);
}

static void s_editor_project_create_show(LDKEditorContext *editor)
{
  LDKUIContext *ui;
  const LDKEditorProjectGenerator *generator;
  const char *cmake_arch;

  if (editor == NULL)
  {
    return;
  }

  bool is_busy = editor->project_build.active ||
      editor->pending_project_action.type != LDK_EDITOR_PROJECT_ACTION_NONE;

  ui = &editor->ui;
  ldk_ui_begin_disabled(ui, is_busy);

  ldki_editor_project_row_begin(editor, "Project name");
  ldk_ui_input_box(ui, s_project_name.buf, (u32)sizeof(s_project_name.buf));
  ldk_ui_end_horizontal(ui);

  ldki_editor_project_row_begin(editor, "Generator");
  s_generator = ldk_ui_combo_box(ui, ldki_editor_project_generator_labels_get(),
      ldki_editor_project_generator_count(), s_generator);
  ldk_ui_end_horizontal(ui);

  if (s_generator >= ldki_editor_project_generator_count())
  {
    s_generator = 0;
  }
  generator = ldki_editor_project_generator_get(s_generator);

  ldki_editor_project_row_begin(editor, "Project path");
  {
    ldk_ui_set_next_disabled(ui, true);
    ldk_ui_input_box(ui, s_project_path.buf, (u32)sizeof(s_project_path.buf));

    ldk_ui_set_next_width(ui, ldk_ui_px(32.0f));
    if (ldk_ui_button(ui, "..."))
    {
      ldk_os_dialog_show_open_folder(editor->window, "Project Location", "",
          s_project_path.buf, (u32)sizeof(s_project_path.buf));
    }
  }
  ldk_ui_end_horizontal(ui);

  //----------------------------------------------------------------------
  // Actions
  //----------------------------------------------------------------------

  ldk_ui_spacer(ui);
  ldk_ui_horizontal_line(ui);

  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
  ldk_ui_begin_horizontal(ui);
  {
    ldk_ui_spacer(ui);
    ldk_ui_set_next_width(ui, ldk_ui_px(80.0f));

    if (ldk_ui_button(ui, "OK"))
    {
      cmake_arch = generator->uses_platform
                       ? ldki_editor_cmake_native_arch_get()
                       : "";

      if (!ldki_editor_project_create_request(editor, s_project_name.buf,
              s_project_path.buf, generator->cmake_generator, cmake_arch))
      {
        ldki_editor_log_error(editor, "Failed to queue project creation.");
      }
    }

    ldk_ui_set_next_width(ui, ldk_ui_px(80.0f));
    
    if (ldk_ui_button(ui, "CANCEL"))
    {
      s_editor_project_create_draft_clear();
      editor->create_project_window_close_requested = true;
    }
  }
  ldk_ui_end_horizontal(ui);
  ldk_ui_end_disabled(ui);
}

void ldki_editor_project_create_window(LDKEditor *opaque_editor, void *data)
{
  (void)data;
  s_editor_project_create_show((LDKEditorContext *)opaque_editor);
}

bool ldki_editor_project_create_window_open(LDKEditorContext *editor)
{
  if (editor == NULL)
  {
    return false;
  }

  if (editor->create_project_window_show)
  {
    return ldki_editor_window_show(LDK_EDITOR_WINDOW_CREATE_PROJECT);
  }

  if (editor->create_project_window_open_requested)
  {
    return true;
  }

  editor->create_project_window_open_requested = true;
  return true;
}

void ldki_editor_project_create_window_update(LDKEditorContext *editor)
{
  if (editor->create_project_window_close_requested)
  {
    ldki_editor_window_remove(LDK_EDITOR_WINDOW_CREATE_PROJECT);
    editor->create_project_window_show = false;
    editor->create_project_window_close_requested = false;
  }

  if (editor->create_project_window_open_requested &&
      !editor->create_project_window_show)
  {
    LDKEditorWindow window = {.id = LDK_EDITOR_WINDOW_CREATE_PROJECT,
        .title = "Create Project",
        .function = ldki_editor_project_create_window,
        .data = NULL};

    if (ldki_editor_window_add((LDKEditor *)editor, &window))
    {
      editor->create_project_window_show = true;
    }
    else
    {
      ldki_editor_log_error(editor, "Failed to open Create Project window.");
    }

    editor->create_project_window_open_requested = false;
  }
}
