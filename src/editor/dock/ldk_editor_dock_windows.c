#include "../../ldk_stdx.h"
#include "ldk_editor_dock_private.h"
#include "../ldk_editor_animation.h"
#include "../schematics/ldk_editor_schematics.h"
#include "../file_explorer/ldk_editor_file_explorer.h"
#include "../ldk_editor_game_viewer.h"
#include "../inspector/ldk_editor_inspector.h"
#include "../ldk_editor_package_catalog.h"
#include "../scene/ldk_editor_scene_catalog.h"
#include "../ldk_editor_tag_catalog.h"
#include "../ldk_editor_layer_catalog.h"
#include "../scene/ldk_editor_scene_viewer.h"
#include "../ldk_editor_terrain.h"
#include "../ldk_editor_texture_atlas.h"
#include "../ldk_editor_settings.h"
#include "../project/ldk_editor_project_window.h"
#include <ldk.h>
#include <ldk_profiler.h>
#include <ldk_os.h>
#include "../../module/ldk_ui_cost.h"
#include <math.h>

static void s_editor_inspector_content_window(
    LDKEditor *opaque_editor, void *data)
{
  (void)data;
  ldki_editor_inspector_show((LDKEditorContext *)opaque_editor);
}

static void s_editor_hierarchy_window(LDKEditor *opaque_editor, void *data)
{
  (void)data;
  LDKECS *ecs = ldk_module_get(LDK_MODULE_ECS);
  ldk_editor_hierarchy_show(opaque_editor, ecs);
}

static void s_editor_profiler_window(LDKEditor *opaque_editor, void *data)
{
  (void)data;
  ldk_editor_profiler_show(opaque_editor);
}

bool ldki_editor_dock_windows_register(LDKEditorContext *editor)
{
  LDKEditorWindow game_window = {.id = LDK_EDITOR_WINDOW_GAME,
      .title = "Game",
      .function = ldki_editor_game_window,
      .data = NULL};

  if (!ldki_editor_window_add((LDKEditor *)editor, &game_window))
  {
    ldk_log_error("Failed to register the Game editor window.\n");
    return false;
  }

  LDKEditorWindow inspector_window = {.id = LDK_EDITOR_WINDOW_INSPECTOR,
      .title = "Inspector",
      .function = s_editor_inspector_content_window,
      .data = NULL};

  if (!ldki_editor_window_add((LDKEditor *)editor, &inspector_window))
  {
    ldk_log_error("Failed to register the Inspector editor window.\n");
    return false;
  }

  LDKEditorWindow hierarchy_window = {.id = LDK_EDITOR_WINDOW_HIERARCHY,
      .title = "Hierarchy",
      .function = s_editor_hierarchy_window,
      .data = NULL};

  if (!ldki_editor_window_add((LDKEditor *)editor, &hierarchy_window))
  {
    ldk_log_error("Failed to register the Hierarchy editor window.\n");
    return false;
  }

  LDKEditorWindow profiler_window = {.id = LDK_EDITOR_WINDOW_PROFILER,
      .title = "Profiler",
      .function = s_editor_profiler_window,
      .data = NULL};

  if (!ldki_editor_window_add((LDKEditor *)editor, &profiler_window))
  {
    ldk_log_error("Failed to register the Profiler editor window.\n");
    return false;
  }
  ldki_editor_window_hide(LDK_EDITOR_WINDOW_PROFILER);

  LDKEditorWindow animation_window = {.id = LDK_EDITOR_WINDOW_ANIMATION,
      .title = "Animation",
      .function = ldki_editor_animation_window_show,
      .data = NULL};

  if (!ldki_editor_window_add((LDKEditor *)editor, &animation_window))
  {
    ldk_log_error("Failed to register the Animation editor window.\n");
    return false;
  }
  ldki_editor_window_hide(LDK_EDITOR_WINDOW_ANIMATION);

  LDKEditorWindow schematics_window = {.id = LDK_EDITOR_WINDOW_SCHEMATICS,
      .title = "Schematics",
      .function = ldki_editor_schematics_window_show,
      .data = NULL};
  if (!ldki_editor_window_add((LDKEditor *)editor, &schematics_window))
  {
    ldk_log_error("Failed to register the Schematics window.\n");
    return false;
  }
  ldki_editor_window_hide(LDK_EDITOR_WINDOW_SCHEMATICS);

  LDKEditorWindow atlas_window = {.id = LDK_EDITOR_WINDOW_TEXTURE_ATLAS,
      .title = "Texture Atlas",
      .function = ldki_editor_texture_atlas_window_show,
      .data = NULL};
  if (!ldki_editor_window_add((LDKEditor *)editor, &atlas_window))
  {
    ldk_log_error("Failed to register the Texture Atlas editor window.\n");
    return false;
  }
  ldki_editor_window_hide(LDK_EDITOR_WINDOW_TEXTURE_ATLAS);

  LDKEditorWindow catalog_window = {.id = LDK_EDITOR_WINDOW_SCENE_CATALOG,
      .title = "Scene Catalog",
      .function = ldki_editor_scene_catalog_show,
      .data = NULL};

  if (!ldki_editor_window_add((LDKEditor *)editor, &catalog_window))
  {
    ldk_log_error("Failed to register the Scene Catalog editor window.\n");
    return false;
  }
  ldki_editor_window_hide(LDK_EDITOR_WINDOW_SCENE_CATALOG);

  LDKEditorWindow tag_catalog_window = {.id = LDK_EDITOR_WINDOW_TAG_CATALOG,
      .title = "Tag Catalog",
      .function = ldki_editor_tag_catalog_show,
      .data = NULL};

  if (!ldki_editor_window_add((LDKEditor *)editor, &tag_catalog_window))
  {
    ldk_log_error("Failed to register the Tag Catalog editor window.\n");
    return false;
  }
  ldki_editor_window_hide(LDK_EDITOR_WINDOW_TAG_CATALOG);

  LDKEditorWindow layer_catalog_window = {.id = LDK_EDITOR_WINDOW_LAYER_CATALOG,
      .title = "Layer Catalog",
      .function = ldki_editor_layer_catalog_show,
      .data = NULL};
  if (!ldki_editor_window_add((LDKEditor *)editor, &layer_catalog_window))
  {
    ldk_log_error("Failed to register the Layer Catalog editor window.\n");
    return false;
  }
  ldki_editor_window_hide(LDK_EDITOR_WINDOW_LAYER_CATALOG);

  LDKEditorWindow package_catalog_window = {.id = LDK_EDITOR_WINDOW_PACKAGE_CATALOG,
      .title = "Packages",
      .function = ldki_editor_package_catalog_show,
      .data = NULL};

  if (!ldki_editor_window_add((LDKEditor *)editor, &package_catalog_window))
  {
    ldk_log_error("Failed to register the Packages editor window.\n");
    return false;
  }
  ldki_editor_window_hide(LDK_EDITOR_WINDOW_PACKAGE_CATALOG);

  return true;
}

//----------------------------------------------------------
// Built-in editor windows
//----------------------------------------------------------

static void s_editor_project_explorer_window(
    LDKEditor *opaque_editor, void *data)
{
  LDKEditorContext *editor = (LDKEditorContext *)opaque_editor;
  const char *root_path = NULL;
  (void)data;

  if (editor->project.loaded && editor->project.run_root_path.length)
  {
    root_path = editor->project.run_root_path.buf;
  }
  else if (editor->engine_runtree.length > 0)
  {
    root_path = editor->engine_runtree.buf;
  }

  ldk_editor_file_explorer_show(opaque_editor, root_path);
}

static void s_editor_inspector_window(LDKEditor *opaque_editor, void *data)
{
  LDKEditorContext *editor = (LDKEditorContext *)opaque_editor;
  LDKEditorInspectorWindowData *state = (LDKEditorInspectorWindowData *)data;
  LDKUIContext *ui = &editor->ui;

  ldk_ui_label(ui, "Inspector placeholder");
  ldk_ui_horizontal_line(ui);
  ldk_ui_label(ui, "Name: Selected Entity");
  state->enabled = ldk_ui_toggle(ui, state->enabled);
  ldk_ui_label(ui, state->enabled ? "Enabled" : "Disabled");
  ldk_ui_button(ui, "Add Component");
  ldk_ui_spacer(ui);
}

static void s_editor_console_window(LDKEditor *opaque_editor, void *data)
{
  (void)data;
  ldk_editor_console_show(opaque_editor);
}

static bool s_editor_builtin_windows_add(
    LDKEditorContext *editor, LDKEditorDockState *dock)
{
  if (ldki_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_PROJECT_EXPLORER) ==
      NULL)
  {
    LDKEditorWindow window = {.id = LDK_EDITOR_WINDOW_PROJECT_EXPLORER,
        .title = "Files",
        .function = s_editor_project_explorer_window,
        .data = NULL};

    if (!ldki_editor_dock_window_add(
            dock, &window, (LDKUIRect){40.0f, 90.0f, 520.0f, 400.0f}))
    {
      return false;
    }
  }

  if (ldki_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_SCENE) == NULL)
  {
    LDKEditorWindow window = {.id = LDK_EDITOR_WINDOW_SCENE,
        .title = "Scene",
        .function = ldki_editor_scene_viewer_show,
        .data = NULL};

    if (!ldki_editor_dock_window_add(
            dock, &window, (LDKUIRect){180.0f, 100.0f, 640.0f, 420.0f}))
    {
      return false;
    }
  }

  if (ldki_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_INSPECTOR) == NULL)
  {
    LDKEditorWindow window = {.id = LDK_EDITOR_WINDOW_INSPECTOR,
        .title = "Inspector",
        .function = s_editor_inspector_window,
        .data = &dock->inspector};

    if (!ldki_editor_dock_window_add(
            dock, &window, (LDKUIRect){760.0f, 100.0f, 280.0f, 420.0f}))
    {
      return false;
    }
  }

  if (ldki_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_CONSOLE) == NULL)
  {
    LDKEditorWindow window = {.id = LDK_EDITOR_WINDOW_CONSOLE,
        .title = "Console",
        .function = s_editor_console_window,
        .data = NULL};

    if (!ldki_editor_dock_window_add(
            dock, &window, (LDKUIRect){180.0f, 540.0f, 640.0f, 240.0f}))
    {
      return false;
    }
  }

  if (ldki_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_SETTINGS) == NULL)
  {
    LDKEditorWindow window = {.id = LDK_EDITOR_WINDOW_SETTINGS,
        .title = "Editor Settings",
        .function = ldki_editor_settings_show,
        .data = NULL};

    if (!ldki_editor_dock_window_add(
            dock, &window, (LDKUIRect){260.0f, 140.0f, 700.0f, 520.0f}))
    {
      return false;
    }

    LDKEditorDockWindow *settings =
        ldki_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_SETTINGS);
    if (settings != NULL)
    {
      settings->open = false;
    }
  }

  if (ldki_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_PROJECT) == NULL)
  {
    LDKEditorWindow window = {.id = LDK_EDITOR_WINDOW_PROJECT,
        .title = "Project",
        .function = ldki_editor_project_window_show,
        .data = NULL};

    if (!ldki_editor_dock_window_add(
            dock, &window, (LDKUIRect){280.0f, 150.0f, 720.0f, 560.0f}))
    {
      return false;
    }

    LDKEditorDockWindow *project =
        ldki_editor_dock_window_get(dock, LDK_EDITOR_WINDOW_PROJECT);
    if (project != NULL)
    {
      project->open = false;
    }
  }

  (void)editor;
  return true;
}

//----------------------------------------------------------
// Window drawing
//----------------------------------------------------------

static void s_editor_dock_window_profile_begin(LDKEditorWindowId window_id)
{
  static LDKProfilerSource files_source = {0};
  static LDKProfilerSource scene_source = {0};
  static LDKProfilerSource inspector_source = {0};
  static LDKProfilerSource console_source = {0};
  static LDKProfilerSource game_source = {0};
  static LDKProfilerSource hierarchy_source = {0};
  static LDKProfilerSource profiler_source = {0};
  static LDKProfilerSource scene_catalog_source = {0};
  static LDKProfilerSource tag_catalog_source = {0};
  static LDKProfilerSource layer_catalog_source = {0};
  static LDKProfilerSource package_catalog_source = {0};
  static LDKProfilerSource settings_source = {0};
  static LDKProfilerSource project_source = {0};
  static LDKProfilerSource other_source = {0};
  LDKProfilerSource *source = &other_source;
  const char *name = "Editor Window";

  switch (window_id)
  {
  case LDK_EDITOR_WINDOW_PROJECT_EXPLORER:
    source = &files_source;
    name = "Editor Window: Files";
    break;
  case LDK_EDITOR_WINDOW_SCENE:
    source = &scene_source;
    name = "Editor Window: Scene";
    break;
  case LDK_EDITOR_WINDOW_INSPECTOR:
    source = &inspector_source;
    name = "Editor Window: Inspector";
    break;
  case LDK_EDITOR_WINDOW_CONSOLE:
    source = &console_source;
    name = "Editor Window: Console";
    break;
  case LDK_EDITOR_WINDOW_GAME:
    source = &game_source;
    name = "Editor Window: Game";
    break;
  case LDK_EDITOR_WINDOW_HIERARCHY:
    source = &hierarchy_source;
    name = "Editor Window: Hierarchy";
    break;
  case LDK_EDITOR_WINDOW_PROFILER:
    source = &profiler_source;
    name = "Editor Window: Profiler";
    break;
  case LDK_EDITOR_WINDOW_SCENE_CATALOG:
    source = &scene_catalog_source;
    name = "Editor Window: Scene Catalog";
    break;
  case LDK_EDITOR_WINDOW_TAG_CATALOG:
    source = &tag_catalog_source;
    name = "Editor Window: Tag Catalog";
    break;
  case LDK_EDITOR_WINDOW_LAYER_CATALOG:
    source = &layer_catalog_source;
    name = "Editor Window: Layer Catalog";
    break;
  case LDK_EDITOR_WINDOW_PACKAGE_CATALOG:
    source = &package_catalog_source;
    name = "Editor Window: Packages";
    break;
  case LDK_EDITOR_WINDOW_SETTINGS:
    source = &settings_source;
    name = "Editor Window: Settings";
    break;
  case LDK_EDITOR_WINDOW_PROJECT:
    source = &project_source;
    name = "Editor Window: Project";
    break;
  default:
    break;
  }

  ldk_profiler_zone_begin_source(source, LDK_PROFILER_ZONE_USER, name,
      __FILE__, __func__, __LINE__);
}

bool ldki_editor_dock_window_cacheable(LDKEditorWindowId window_id)
{
  return window_id == LDK_EDITOR_WINDOW_PROJECT_EXPLORER ||
         window_id == LDK_EDITOR_WINDOW_CONSOLE;
}

void ldki_editor_dock_window_content_draw(LDKEditorDockState *dock,
    LDKEditorContext *editor, LDKEditorWindowId window_id)
{
  LDKEditorDockWindow *window = ldki_editor_dock_window_get(dock, window_id);

  if (window != NULL && window->window.function != NULL)
  {
#ifdef LDK_EDITOR
    bool track = (window_id == LDK_EDITOR_WINDOW_INSPECTOR ||
        window_id == LDK_EDITOR_WINDOW_HIERARCHY) && ldk_profiler_capture_is_active();
    LDKIUIWindowCost cost = {0};
    LDKIUIWindowCost* previous = track ? ldki_ui_cost_swap(&cost) : NULL;
    u32 boxes = editor->ui.profile_widget_box_count;
    u32 clipped = editor->ui.profile_fully_clipped_widget_box_count;
#endif
    s_editor_dock_window_profile_begin(window_id);
    window->window.function((LDKEditor *)editor, window->window.data);
    LDK_PROFILE_END();
#ifdef LDK_EDITOR
    if (track)
    {
      ldki_ui_cost_swap(previous);
      boxes = editor->ui.profile_widget_box_count - boxes;
      clipped = editor->ui.profile_fully_clipped_widget_box_count - clipped;
      double measure = ldk_os_time_ticks_interval_get_milliseconds(0, cost.measure_ticks);
      double emit = ldk_os_time_ticks_interval_get_milliseconds(0, cost.emit_ticks);
      if (window_id == LDK_EDITOR_WINDOW_INSPECTOR)
      {
        LDK_PROFILE_COUNTER_SET("Inspector widget boxes", boxes);
        LDK_PROFILE_COUNTER_SET("Inspector clipped boxes", clipped);
        LDK_PROFILE_COUNTER_SET("Inspector text measures", cost.measures);
        LDK_PROFILE_COUNTER_SET("Inspector text runs", cost.runs);
        LDK_PROFILE_COUNTER_SET("Inspector measure ms", measure);
        LDK_PROFILE_COUNTER_SET("Inspector text emit ms", emit);
      }
      else
      {
        LDK_PROFILE_COUNTER_SET("Hierarchy widget boxes", boxes);
        LDK_PROFILE_COUNTER_SET("Hierarchy clipped boxes", clipped);
        LDK_PROFILE_COUNTER_SET("Hierarchy text measures", cost.measures);
        LDK_PROFILE_COUNTER_SET("Hierarchy text runs", cost.runs);
        LDK_PROFILE_COUNTER_SET("Hierarchy measure ms", measure);
        LDK_PROFILE_COUNTER_SET("Hierarchy text emit ms", emit);
      }
    }
#endif
  }
}

bool ldki_editor_dock_windows_initialize(
    LDKEditorContext *editor, LDKEditorDockState *dock)
{
  if (!isfinite(editor->inspector_label_width) ||
      editor->inspector_label_width <= 0.0f)
  {
    editor->inspector_label_width =
        LDK_EDITOR_INSPECTOR_LABEL_WIDTH_DEFAULT;
  }
  if (!isfinite(editor->project_label_width) ||
      editor->project_label_width <= 0.0f)
  {
    editor->project_label_width =
        LDK_EDITOR_PROJECT_LABEL_WIDTH_DEFAULT;
  }
  if (!isfinite(editor->settings_label_width) ||
      editor->settings_label_width <= 0.0f)
  {
    editor->settings_label_width =
        LDK_EDITOR_SETTINGS_LABEL_WIDTH_DEFAULT;
  }

  if (!s_editor_builtin_windows_add(editor, dock))
  {
    return false;
  }

  i32 project_leaf =
      ldki_editor_dock_leaf_create(dock, LDK_EDITOR_WINDOW_PROJECT_EXPLORER);
  i32 scene_leaf = ldki_editor_dock_leaf_create(dock, LDK_EDITOR_WINDOW_SCENE);

  const LDKEditorWindowId bottom_windows[] = {
      LDK_EDITOR_WINDOW_INSPECTOR, LDK_EDITOR_WINDOW_CONSOLE};

  i32 bottom_leaf = ldki_editor_dock_leaf_create_tabs(dock, bottom_windows,
      (u32)(sizeof(bottom_windows) / sizeof(bottom_windows[0])),
      LDK_EDITOR_WINDOW_INSPECTOR);

  if (project_leaf == LDK_EDITOR_DOCK_INVALID_NODE ||
      scene_leaf == LDK_EDITOR_DOCK_INVALID_NODE ||
      bottom_leaf == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return false;
  }

  i32 right_split = ldki_editor_dock_split_create(
      dock, LDK_EDITOR_DOCK_SPLIT_VERTICAL, 0.66f, scene_leaf, bottom_leaf);

  if (right_split == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return false;
  }

  i32 root = ldki_editor_dock_split_create(
      dock, LDK_EDITOR_DOCK_SPLIT_HORIZONTAL, 0.25f, project_leaf, right_split);

  if (root == LDK_EDITOR_DOCK_INVALID_NODE)
  {
    return false;
  }

  dock->root = root;
  dock->nodes[root].parent = LDK_EDITOR_DOCK_INVALID_NODE;
  ldki_editor_dock_window_locations_refresh(dock);
  return true;
}

i32 ldki_editor_dock_window_preferred_leaf(const LDKEditorDockState *dock)
{
  /* Prefer Scene when no dock has been focused in this layout yet. */
  for (i32 i = 0; i < LDK_EDITOR_DOCK_NODE_CAPACITY; ++i)
  {
    const LDKEditorDockNode *node = &dock->nodes[i];
    if (ldki_editor_dock_leaf_can_add(dock, i) &&
        node->data.leaf.active_window == LDK_EDITOR_WINDOW_SCENE)
    {
      return i;
    }
  }
  return LDK_EDITOR_DOCK_INVALID_NODE;
}

void ldki_editor_dock_window_hidden(LDKEditorWindowId window_id)
{
  if (window_id == LDK_EDITOR_WINDOW_ANIMATION)
  {
    ldki_editor_animation_preview_stop();
  }
}

void ldki_editor_dock_windows_terminate(LDKEditorContext *editor)
{
  ldki_editor_animation_terminate();
  ldki_editor_texture_atlas_terminate(editor);
  ldki_editor_terrain_terminate(editor);
}
