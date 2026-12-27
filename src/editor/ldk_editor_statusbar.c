#include "ldk_editor_internal.h"
#include "ldk_editor_build.h"
#include "ldk_editor_console.h"
#include "ldk_editor_statusbar.h"
#include <module/ldk_ui.h>
#include <math.h>
#include <stdio.h>

static LDKUIIcon s_editor_status_message_icon(
    LDKEditorContext *editor, LDKEditorConsoleEntryType type)
{
  LDKUIIcon icon = {0};

  if (editor == NULL || type == LDK_EDITOR_CONSOLE_ENTRY_RAW)
  {
    return icon;
  }

  icon.size = ldk_sizef(
      LDK_UI_DEFAULT_CONTROL_HEIGHT, LDK_UI_DEFAULT_CONTROL_HEIGHT);
  icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.color = editor->ui.theme.colors[LDK_UI_COLOR_ICON_TINT];

  if (type == LDK_EDITOR_CONSOLE_ENTRY_INFO)
  {
    icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_INFO];
    icon.color = editor->ui.theme.colors[LDK_UI_COLOR_ICON_INFO];
  }
  else if (type == LDK_EDITOR_CONSOLE_ENTRY_WARNING)
  {
    icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_WARNING];
    icon.color = editor->ui.theme.colors[LDK_UI_COLOR_ICON_WARNING];
  }
  else if (type == LDK_EDITOR_CONSOLE_ENTRY_ERROR)
  {
    icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_ERROR];
    icon.color = editor->ui.theme.colors[LDK_UI_COLOR_ICON_ERROR];
  }

  return icon;
}

static const char *s_editor_job_action_label(
    LDKEditorProjectActionType action_type)
{
  switch (action_type)
  {
  case LDK_EDITOR_PROJECT_ACTION_CREATE:
    return "Creating project";
  case LDK_EDITOR_PROJECT_ACTION_BUILD:
    return "Building game DLL";
  case LDK_EDITOR_PROJECT_ACTION_CLEAN:
    return "Cleaning game build";
  case LDK_EDITOR_PROJECT_ACTION_RELEASE:
    return "Building game launcher";
  case LDK_EDITOR_PROJECT_ACTION_PACKAGE:
    return "Packaging game";
  case LDK_EDITOR_PROJECT_ACTION_SCRIPT_CODEGEN:
    return "Generating script C";
  default:
    return "Project task";
  }
}

static const char *s_editor_job_status_label(LDKEditorJobStatus status)
{
  switch (status)
  {
  case LDK_EDITOR_JOB_STATUS_BUSY:
    return "BUSY";
  case LDK_EDITOR_JOB_STATUS_DONE:
    return "DONE";
  case LDK_EDITOR_JOB_STATUS_FAILED:
    return "FAILED";
  case LDK_EDITOR_JOB_STATUS_CANCELLED:
    return "CANCELLED";
  default:
    return "";
  }
}

static const char *s_editor_job_stage_label(LDKEditorProjectBuildStage stage)
{
  switch (stage)
  {
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CONFIGURE:
    return "CMake configure";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_BUILD:
    return "Game build";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CLEAN:
    return "CMake clean";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_CONFIGURE:
    return "Release configure";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_BUILD:
    return "Release build";
  case LDK_EDITOR_PROJECT_BUILD_STAGE_PACKAGE:
    return "Package build";
  default:
    return "";
  }
}

static void s_editor_jobs_popup(LDKEditorContext *editor, LDKUIId popup_id)
{
  LDKUIContext *ui = &editor->ui;

  if (!ldk_ui_begin_popup(ui, popup_id))
  {
    return;
  }

  ldk_ui_set_next_width(ui, ldk_ui_px(420.0f));
  ldk_ui_label(ui, "Processes");
  ldk_ui_horizontal_line(ui);

  if (editor->project_build.active)
  {
    char label[256];
    const char *action_label =
        s_editor_job_action_label(editor->project_build.action_type);
    const char *stage_label =
        s_editor_job_stage_label(editor->project_build.stage);

    if (stage_label[0] != 0)
    {
      snprintf(label, sizeof(label), "%s - %s", action_label, stage_label);
    }
    else
    {
      snprintf(label, sizeof(label), "%s", action_label);
    }

    ldk_ui_begin_horizontal(ui);
    ldk_ui_set_next_width(ui, ldk_ui_px(260.0f));
    ldk_ui_label(ui, label);
    ldk_ui_set_next_width(ui, ldk_ui_px(70.0f));
    ldk_ui_label(ui, s_editor_job_status_label(LDK_EDITOR_JOB_STATUS_BUSY));
    ldk_ui_set_next_width(ui, ldk_ui_px(80.0f));
    ldk_ui_set_next_disabled(ui, editor->project_build.cancel_requested);
    if (ldk_ui_button(ui, "Cancel"))
    {
      ldki_editor_project_build_cancel_request(editor);
    }
    ldk_ui_end_horizontal(ui);
  }

  for (u32 i = 0; i < editor->job_history_count; ++i)
  {
    const LDKEditorJobHistoryEntry *entry = &editor->job_history[i];

    ldk_ui_begin_horizontal(ui);
    ldk_ui_set_next_width(ui, ldk_ui_px(330.0f));
    ldk_ui_label(ui, s_editor_job_action_label(entry->action_type));
    ldk_ui_set_next_width(ui, ldk_ui_px(80.0f));
    ldk_ui_label(ui, s_editor_job_status_label(entry->status));
    ldk_ui_end_horizontal(ui);
  }

  ldk_ui_end_popup(ui);
}

static void s_editor_status_bar(LDKEditorContext *editor)
{
  static u8 alpha = 0;
  static double acc = 0.0f;
  const LDKUIId jobs_popup_id = 0x4A4F4253u;

  LDKUIContext *ui = &editor->ui;
  LDKEditorConsoleEntryType message_type = LDK_EDITOR_CONSOLE_ENTRY_RAW;
  const char *message =
      ldki_editor_console_last_message_get(editor, &message_type);
  LDKUIIcon message_icon =
      s_editor_status_message_icon(editor, message_type);
  LDKUIIcon build_icon = {0};
  bool has_jobs =
      editor->project_build.active || editor->job_history_count > 0;

  build_icon.size = ldk_sizef(LDK_UI_DEFAULT_CONTROL_HEIGHT,
      LDK_UI_DEFAULT_CONTROL_HEIGHT);
  build_icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  build_icon.color = ui->theme.colors[LDK_UI_COLOR_ICON_TINT];
  build_icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_HEXAGON];

  if (!editor->project_build.active && editor->job_history_count > 0)
  {
    if (editor->job_history[0].status == LDK_EDITOR_JOB_STATUS_FAILED)
    {
      build_icon.color = editor->ui.theme.colors[LDK_UI_COLOR_ICON_ERROR];
    }
    else if (editor->job_history[0].status == LDK_EDITOR_JOB_STATUS_CANCELLED)
    {
      build_icon.color = editor->ui.theme.colors[LDK_UI_COLOR_ICON_WARNING];
    }
  }

  const float status_bar_height = LDK_EDITOR_STATUS_BAR_HEIGHT(ui);
  LDKUIRect rect = {ui->viewport.x,
      ui->viewport.y + ui->viewport.h - status_bar_height, ui->viewport.w,
      status_bar_height};

  ldk_ui_begin_window(ui, "", rect, 0);
  ldk_ui_horizontal_line(ui);
  ldk_ui_begin_horizontal(ui);

  if (message != NULL && message[0] != 0)
  {
    ldk_ui_set_next_weight(ui, 1.0f);
    ldk_ui_icon_label(ui, message_icon, message);
  }
  else
  {
    ldk_ui_spacer(ui);
  }

  if (has_jobs)
  {
    bool open_popup;
    LDKUIRect icon_rect;

    if (editor->project_build.active)
    {
      acc += editor->ui.delta_time * 2;
      alpha = (u8)(127 + (127 * sinf(acc)));

      build_icon.color &= 0xFFFFFF00;
      build_icon.color |= alpha;
    }

    ldk_ui_set_next_weight(ui, 0.0f);
    open_popup = ldk_ui_icon_button(ui, build_icon, NULL);
    icon_rect = ldk_ui_last_rect(ui);

    if (open_popup && ldk_ui_popup_is_open(ui, jobs_popup_id))
    {
      ldk_ui_close_popup(ui, jobs_popup_id);
    }
    else if (open_popup || editor->jobs_popup_open_requested)
    {
      u32 popup_row_count = editor->job_history_count +
                            (editor->project_build.active ? 1u : 0u);
      float popup_height =
          LDK_UI_DEFAULT_CONTROL_HEIGHT * (2.0f + (float)popup_row_count) +
          LDK_UI_DEFAULT_PADDING * 4.0f;
      LDKUIPoint popup_position = {icon_rect.x + icon_rect.w - 420.0f,
          icon_rect.y - popup_height};
      ldk_ui_open_popup_at(ui, jobs_popup_id, popup_position);
      editor->jobs_popup_open_requested = false;
    }
  }

  ldk_ui_end_horizontal(ui);
  ldk_ui_end_window(ui);

  s_editor_jobs_popup(editor, jobs_popup_id);
}

void ldki_editor_status_show(LDKEditorContext *editor)
{
  s_editor_status_bar(editor);
}
