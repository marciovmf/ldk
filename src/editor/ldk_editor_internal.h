#ifndef LDK_EDITOR_INTERNAL
#define LDK_EDITOR_INTERNAL

#include <ldk_common.h>
#include <ldk_game.h>
#include <ldk_project.h>
#include <ldk_scene_systems.h>
#include <ldk_terrain.h>
#include <module/ldk_ui.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_renderer.h>
#include <editor/ldk_editor.h>
#include "ldk_editor_atlas.h"
#include "ldk_editor_theme.h"
#include "ldk_editor_undo.h"
#include "../ldk_stdx.h"

#define LDK_EDITOR_COLOR_FILE 0xFFFFFFFF
//#define LDK_EDITOR_COLOR_FOLDER 0xFAD460FF
#define LDK_EDITOR_COLOR_FOLDER 0xFFFFFFFF
#define LDK_EDITOR_COLOR_ICON_ERROR 0xE71A2DFF
#define LDK_EDITOR_COLOR_ICON_WARNING 0xF7B217FF
#define LDK_EDITOR_DEBUG_COLOR_DEFAULT 0xFFD060FFu
#define LDK_EDITOR_SELECTION_COLOR_1_DEFAULT 0xFF00FFFFu
#define LDK_EDITOR_SELECTION_COLOR_2_DEFAULT 0xFFFFFFFFu
#define LDK_EDITOR_DEBUG_LINE_WIDTH_DEFAULT 1.0f
#define LDK_EDITOR_SELECTION_LINE_WIDTH_DEFAULT 1.0f
#define LDK_EDITOR_LINE_WIDTH_MIN 0.1f
#define LDK_EDITOR_LINE_WIDTH_MAX 10.0f
#define LDK_EDITOR_SELECTION_PULSE_SECONDS_DEFAULT 3.0f
#define LDK_EDITOR_SELECTION_PULSE_SECONDS_MIN 0.0f
#define LDK_EDITOR_SELECTION_PULSE_SECONDS_MAX 10.0f

static inline float ldki_editor_bar_control_height(const LDKUIContext *ui)
{
  float height = ldk_ttf_get_line_height(ui->font);
  return height > LDK_UI_DEFAULT_CONTROL_HEIGHT
             ? height : LDK_UI_DEFAULT_CONTROL_HEIGHT;
}

#define LDK_EDITOR_TOOL_BAR_HEIGHT(ui)                                        \
  (ldki_editor_bar_control_height(ui) + 2.0f * (ui)->theme.panel_padding)
#define LDK_EDITOR_MENU_BAR_HEIGHT(ui)                                        \
  (LDK_EDITOR_TOOL_BAR_HEIGHT(ui) + LDK_UI_DEFAULT_SPACING + 1.0f)
#define LDK_EDITOR_STATUS_BAR_HEIGHT(ui) LDK_EDITOR_MENU_BAR_HEIGHT(ui)

#ifndef LDK_EDITOR_TAG_COUNT
#define LDK_EDITOR_TAG_COUNT 16
#endif

#ifndef LDK_EDITOR_TAG_NAME_CAPACITY
#define LDK_EDITOR_TAG_NAME_CAPACITY 64
#endif

typedef enum LDKEditorState
{
  LDK_EDITOR_STATE_STOPED = 0,
  LDK_EDITOR_STATE_PAUSED = 1,
  LDK_EDITOR_STATE_STEPPING = 2,
  LDK_EDITOR_STATE_PLAYING = 3
} LDKEditorState;

typedef enum LDKEditorConsoleEntryType
{
  LDK_EDITOR_CONSOLE_ENTRY_INFO = 'i',
  LDK_EDITOR_CONSOLE_ENTRY_WARNING = 'w',
  LDK_EDITOR_CONSOLE_ENTRY_ERROR = 'e',
  LDK_EDITOR_CONSOLE_ENTRY_RAW = 'r'
} LDKEditorConsoleEntryType;

#ifndef LDK_EDITOR_COMMAND_MAX_LENGTH
#define LDK_EDITOR_COMMAND_MAX_LENGTH 32
#endif

#ifndef LDK_EDITOR_COMMAND_INITIAL_CAPACITY
#define LDK_EDITOR_COMMAND_INITIAL_CAPACITY 16
#endif

#ifndef LDK_EDITOR_DOCK_LAYOUT_CAPACITY
#define LDK_EDITOR_DOCK_LAYOUT_CAPACITY 16
#endif

#ifndef LDK_EDITOR_DOCK_LAYOUT_NAME_CAPACITY
#define LDK_EDITOR_DOCK_LAYOUT_NAME_CAPACITY 64
#endif

#ifndef LDK_EDITOR_INSPECTOR_LABEL_WIDTH_DEFAULT
#define LDK_EDITOR_INSPECTOR_LABEL_WIDTH_DEFAULT 110.0f
#endif

#ifndef LDK_EDITOR_PROJECT_LABEL_WIDTH_DEFAULT
#define LDK_EDITOR_PROJECT_LABEL_WIDTH_DEFAULT 150.0f
#endif

#ifndef LDK_EDITOR_SETTINGS_LABEL_WIDTH_DEFAULT
#define LDK_EDITOR_SETTINGS_LABEL_WIDTH_DEFAULT 150.0f
#endif

#ifndef LDK_EDITOR_FILE_EXPLORER_TREE_WIDTH_DEFAULT
#define LDK_EDITOR_FILE_EXPLORER_TREE_WIDTH_DEFAULT 220.0f
#endif

typedef struct LDKEditorCommand
{
  char name[LDK_EDITOR_COMMAND_MAX_LENGTH];
  u32 hash;
  LDKEditorCommandFn cmd_func;
  XSmallstr help;
} LDKEditorCommand;

typedef enum LDKEditorGizmoAxis
{
  LDK_EDITOR_GIZMO_AXIS_NONE = 0,
  LDK_EDITOR_GIZMO_AXIS_X,
  LDK_EDITOR_GIZMO_AXIS_Y,
  LDK_EDITOR_GIZMO_AXIS_Z,
  LDK_EDITOR_GIZMO_AXIS_XY,
  LDK_EDITOR_GIZMO_AXIS_XZ,
  LDK_EDITOR_GIZMO_AXIS_YZ,
  LDK_EDITOR_GIZMO_AXIS_ALL
} LDKEditorGizmoAxis;

typedef enum LDKEditorGizmoMode
{
  LDK_EDITOR_GIZMO_MODE_TRANSLATE = 0,
  LDK_EDITOR_GIZMO_MODE_ROTATE,
  LDK_EDITOR_GIZMO_MODE_SCALE,
  LDK_EDITOR_GIZMO_MODE_PAN
} LDKEditorGizmoMode;

typedef enum LDKEditorGizmoSpace
{
  LDK_EDITOR_GIZMO_SPACE_GLOBAL = 0,
  LDK_EDITOR_GIZMO_SPACE_LOCAL
} LDKEditorGizmoSpace;

typedef struct LDKEditorGizmoState
{
  LDKResourceMesh axis_cube_meshes[3];
  LDKResourceMesh axis_cone_meshes[3];
  LDKResourceMesh rotation_arc_meshes[3];
  LDKResourceMesh rotation_arc_highlight_meshes[3];
  LDKResourceMesh cube_highlight_mesh;
  LDKResourceMesh cone_highlight_mesh;
  LDKResourceMesh center_cube_mesh;
  LDKUIRect scene_view_rect;
  Mat4 drag_orientation;
  LDKEntity drag_entity;
  u32 drag_instance;
  Vec3 drag_axis;
  Vec3 drag_origin;
  Vec3 drag_initial_hit;
  Vec3 drag_initial_direction;
  Vec3 drag_plane_normal;
  Vec3 drag_initial_scale;
  /* Snapshot of the reflected Transform field for one undoable drag. */
  Quat drag_undo_initial;
  bool drag_undo_valid;
  bool drag_undo_changed;
  Quat drag_initial_world_rotation;
  Quat drag_parent_world_rotation;
  LDKUIPoint drag_initial_cursor;
  float drag_initial_parameter;
  float drag_previous_angle;
  float drag_accumulated_angle;
  float drag_world_length;
  LDKEditorGizmoAxis hovered_axis;
  LDKEditorGizmoAxis active_axis;
  LDKEditorGizmoMode mode;
  LDKEditorGizmoMode drag_mode;
  LDKEditorGizmoSpace space;
  bool drag_is_instance;
  bool dragging;
  bool drag_block_pick;
  bool scene_view_visible;
  bool initialized;
} LDKEditorGizmoState;

typedef struct LDKEditorCameraControllerState
{
  LDKEntity entity;
  Vec3 pivot;
  LDKPoint last_cursor;
  float yaw;
  float pitch;
  float distance;
  bool orbiting;
  bool panning;
  bool pan_with_left;
  bool pan_block_pick;
  bool initialized;
} LDKEditorCameraControllerState;

typedef enum LDKEditorProjectActionType
{
  LDK_EDITOR_PROJECT_ACTION_NONE = 0,
  LDK_EDITOR_PROJECT_ACTION_OPEN,
  LDK_EDITOR_PROJECT_ACTION_CREATE,
  LDK_EDITOR_PROJECT_ACTION_BUILD,
  LDK_EDITOR_PROJECT_ACTION_CLEAN,
  LDK_EDITOR_PROJECT_ACTION_RELEASE,
  LDK_EDITOR_PROJECT_ACTION_PACKAGE
} LDKEditorProjectActionType;

typedef enum LDKEditorProjectBuildContinuation
{
  LDK_EDITOR_PROJECT_BUILD_CONTINUATION_NONE = 0,
  LDK_EDITOR_PROJECT_BUILD_CONTINUATION_LOAD_GAME_MODULE,
  LDK_EDITOR_PROJECT_BUILD_CONTINUATION_PLAY
} LDKEditorProjectBuildContinuation;

typedef struct LDKEditorProjectAction
{
  LDKEditorProjectActionType type;
  LDKEditorProjectBuildContinuation build_continuation;
  XFSPath project_file_path;
  XFSPath project_root_path;
  XSmallstr project_name;
  XSmallstr cmake_generator;
  XSmallstr cmake_arch;
} LDKEditorProjectAction;

typedef enum LDKEditorProjectBuildStage
{
  LDK_EDITOR_PROJECT_BUILD_STAGE_NONE = 0,
  LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CONFIGURE,
  LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_BUILD,
  LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CLEAN,
  LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_CONFIGURE,
  LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_BUILD,
  LDK_EDITOR_PROJECT_BUILD_STAGE_PACKAGE
} LDKEditorProjectBuildStage;

typedef struct LDKEditorProjectBuild
{
  LDKEditorProjectActionType action_type;
  LDKEditorProjectBuildContinuation continuation;
  LDKEditorProjectBuildStage stage;
  LDKOSProcess *process;
  LDKProject project;
  XFSPath project_file_path;
  XFSPath log_path;
  XStrBuilder *package_arguments;
  bool active;
  bool cancel_requested;
  bool cancel_sent;
} LDKEditorProjectBuild;

typedef enum LDKEditorJobStatus
{
  LDK_EDITOR_JOB_STATUS_BUSY = 0,
  LDK_EDITOR_JOB_STATUS_DONE,
  LDK_EDITOR_JOB_STATUS_FAILED,
  LDK_EDITOR_JOB_STATUS_CANCELLED
} LDKEditorJobStatus;

typedef struct LDKEditorJobHistoryEntry
{
  LDKEditorProjectActionType action_type;
  LDKEditorJobStatus status;
} LDKEditorJobHistoryEntry;

#define LDK_EDITOR_JOB_HISTORY_CAPACITY 8u

#ifndef LDK_EDITOR_FILE_ASSOCIATION_CAPACITY
#define LDK_EDITOR_FILE_ASSOCIATION_CAPACITY 16u
#endif

#ifndef LDK_EDITOR_FILE_ASSOCIATION_NAME_CAPACITY
#define LDK_EDITOR_FILE_ASSOCIATION_NAME_CAPACITY 64u
#endif

#ifndef LDK_EDITOR_FILE_ASSOCIATION_ARGUMENTS_CAPACITY
#define LDK_EDITOR_FILE_ASSOCIATION_ARGUMENTS_CAPACITY 512u
#endif

#ifndef LDK_EDITOR_FILE_ASSOCIATION_EXTENSIONS_CAPACITY
#define LDK_EDITOR_FILE_ASSOCIATION_EXTENSIONS_CAPACITY 512u
#endif

typedef struct LDKEditorFileAssociation
{
  char name[LDK_EDITOR_FILE_ASSOCIATION_NAME_CAPACITY];
  char program[X_FS_PATH_MAX_LENGTH];
  char arguments[LDK_EDITOR_FILE_ASSOCIATION_ARGUMENTS_CAPACITY];
  char extensions[LDK_EDITOR_FILE_ASSOCIATION_EXTENSIONS_CAPACITY];
} LDKEditorFileAssociation;

typedef struct LDKEditorSceneCatalog
{
  LDKScene *scenes;
  u32 count;
  u32 selected;
  bool open;
  bool close_requested;
  LDKUIPoint scroll;
  char error[256];
} LDKEditorSceneCatalog;

/* Scratch brush state for the scene-owned TerrainComponent. */
typedef enum LDKEditorTerrainSculptTool
{
  LDK_EDITOR_TERRAIN_RAISE = 0,
  LDK_EDITOR_TERRAIN_LOWER,
  LDK_EDITOR_TERRAIN_SMOOTH,
  LDK_EDITOR_TERRAIN_FLATTEN
} LDKEditorTerrainSculptTool;

/* Range metadata is part of a sculpt stroke: extending the height interval
 * rescales pixels, and Undo/Redo must restore the interval alongside them. */
typedef struct LDKEditorTerrainHeightSnapshot
{
  float height_scale;
  float height_offset;
  float surface_min_height[LDK_TERRAIN_SURFACE_COUNT];
  float surface_blend_width[LDK_TERRAIN_SURFACE_COUNT];
} LDKEditorTerrainHeightSnapshot;

typedef enum LDKEditorTerrainEditMode
{
  LDK_EDITOR_TERRAIN_EDIT_SCULPT = 0,
  LDK_EDITOR_TERRAIN_EDIT_PAINT,
  LDK_EDITOR_TERRAIN_EDIT_VEGETATION,
  LDK_EDITOR_TERRAIN_EDIT_DECORATION,
  LDK_EDITOR_TERRAIN_EDIT_TREES
} LDKEditorTerrainEditMode;

typedef struct LDKEditorTerrainState
{
  LDKTerrain data;
  LDKEntity owner_entity;
  LDKEntity selection_attempt;
  u64 observed_revision;
  u8 *pixels;
  u8 *stroke_start;
  /* Scratch R8 mask for the selected vegetation layer. */
  u8 *vegetation_pixels;
  /* Eight interleaved R8 weights; scratch copy of component state. */
  u8 *surface_paint_pixels;
  u32 surface_paint_index;
  bool surface_paint_erase;
  u32 stroke_kind; /* 0 sculpt, 1 distribution, 2 surface painting */
  /* Local brush bounds used by Paint and Sculpt Undo comparisons. */
  bool stroke_paint_dirty;
  bool stroke_sculpt_full_scan;
  u32 stroke_paint_x0, stroke_paint_y0;
  u32 stroke_paint_x1, stroke_paint_y1;
  u64 vegetation_layer_id;
  u64 stroke_layer_id;
  char vegetation_type_text[LDK_TERRAIN_LAYER_NAME_CAPACITY];
  LDKEditorTerrainEditMode edit_mode;
  bool vegetation_erase;
  LDKEditorTerrainHeightSnapshot stroke_height_start;
  /* Desired world-space elevation of the Flatten plane, in scene units. */
  float flatten_height;
  size_t pixel_bytes;
  LDKImageFormat image_format;
  /* Target grid dimensions for Import. They do not silently resize
   * an existing terrain; importing explicitly replaces its sampled grid. */
  u32 target_width;
  u32 target_height;
  float target_cell_size;
  float height_range;
  /* Persistent UI text allows partial numeric edits until Enter/Escape. */
  char width_text[24];
  char depth_text[24];
  char cell_size_text[32];
  char height_range_text[32];
  char flatten_height_text[32];
  float radius;
  float strength;
  float falloff;
  Vec3 hover_position;
  u64 undo_owner;
  LDKEditorTerrainSculptTool sculpt_tool;
  bool loaded;
  bool enabled;
  bool dirty;
  bool pixels_dirty;
  bool hovered;
  bool stroke_active;
} LDKEditorTerrainState;

typedef struct LDKEditorRetiredFont
{
  LDKAssetFont asset;
  LDKFontInstance *instance;
} LDKEditorRetiredFont;

typedef struct LDKEditorContext
{
  LDKWindow window;
  LDKUIContext ui;
  LDKEditorUndo undo;
  LDKEditorTerrainState terrain_editor;
  /* Scene changes not represented by the undo history. */
  bool scene_dirty;
  bool scene_load_internal;
  size_t scene_undo_position_seen;
  LDKUIId undo_widget_id;
  LDKEditorUndoKey undo_row_key;
  bool undo_row_seen;
  bool undo_end_requested;
  float ui_frame_scale;
  float inspector_label_width;
  float project_label_width;
  float settings_label_width;
  LDKAssetFont font;
  LDKFontInstance *font_instance;
  XArray *retired_fonts;
  LDKRenderer *renderer;
  XArray *commands;

  LDKUITextInputState text_input_state;
  LDKProject project;
  LDKEditorSceneCatalog scene_catalog;
  XFSPath current_scene_path;
  LDKEntity selected_entity;
  LDKEntity selected_instance_entity;
  u32 selected_instance;
  u64 selected_system_id;
  bool scene_properties_selected;
  /* Material selected in File Explorer, independent of scene entity fields. */
  LDKAssetMaterial selected_material_asset;
  XFSPath selected_material_file;
  bool selected_material_readonly;
  LDKEntity editor_camera;
  LDKRendererViewId scene_view;
  LDKEditorCameraControllerState camera_controller;
  bool camera_navigation_enabled;
  bool camera_navigation_captured;
  bool camera_navigation_tab_consumed;
  LDKEditorGizmoState gizmo;
  XArray *hierarchy_expanded_entities;
  bool initialized;
  LDKEditorState editor_state;
  bool exclusive_mode;
  bool game_only_active;
  bool game_only_previous_present_game;
  bool game_only_previous_camera_enabled;
  u32 game_only_previous_width;
  u32 game_only_previous_height;
  XFSPath engine_runtree;
  XFSPath engine_root;
  XFSPath editor_config_path;
  XFSPath cmake_path;
  LDKSceneSystems current_scene_systems;
  LDKResourceTexture ui_atlas;

  // Console output string builder
  XStrBuilder *console_sb;
  bool console_auto_scroll_disabled;
  bool console_scroll_pending;
  size_t console_observed_length;

  LDKUIRect input_window_rect;
  char input_window_buffer[X_SMALLSTR_MAX_LENGTH];
  bool show_input_window;

  bool profile;
  bool profiler_recording;
  bool profiler_frame_open;
  bool profiler_failed;
  u64 profiler_revision;
  XFSPath profiler_path;
  bool show_statistics;
  float statistics_frame_time_ms;

  LDKEditorProjectAction pending_project_action;
  struct LDKEditorAssetRegistryScan *asset_registry_scan;
  u64 asset_registry_edit_revision;
  bool asset_registry_scan_pending;
  LDKEditorProjectBuild project_build;
  LDKEditorJobHistoryEntry job_history[LDK_EDITOR_JOB_HISTORY_CAPACITY];
  u32 job_history_count;
  bool jobs_popup_open_requested;
  bool create_project_window_show;
  bool create_project_window_open_requested;
  bool create_project_window_close_requested;

  LDKEditorThemeCatalog *theme_catalog;

  // config
  XFSPath editor_font;
  XSmallstr editor_theme;
  i32 editor_font_size;
  float editor_ui_scale;
  rgba32 debug_color;
  rgba32 selection_color_1;
  rgba32 selection_color_2;
  float debug_line_width;
  float selection_line_width;
  float selection_pulse_seconds;
  bool restore_last_project;
  XFSPath last_project_path;
  XFSPath last_scene_path;
  bool restore_last_scene_pending;
  float editor_camera_fov;
  float editor_camera_near_clip;
  float editor_camera_far_clip;
  bool file_explorer_open_folders_single_click;
  char source_viewer_path[X_FS_PATH_MAX_LENGTH];
  char source_viewer_args[LDK_EDITOR_FILE_ASSOCIATION_ARGUMENTS_CAPACITY];
  LDKEditorFileAssociation
      file_associations[LDK_EDITOR_FILE_ASSOCIATION_CAPACITY];
  u32 file_association_count;
} LDKEditorContext;

void *ldki_editor_undo_property_resolve(
    void *user, LDKEditorUndoKey key, LDKFieldType type, size_t size);
bool ldki_editor_undo_property_apply(void *user, LDKEditorUndoKey key,
    LDKFieldType type, const void *value, size_t size);
void ldki_editor_undo_frame_end(LDKEditorContext *editor);
void ldki_editor_menubar_show(LDKEditorContext *editor);
void ldki_editor_toolbar_show(LDKEditorContext *editor);
void ldki_editor_status_show(LDKEditorContext *editor);
void ldki_editor_mouse_state_get(
    const LDKEditorContext *editor, LDKMouseState *out_state);
void ldki_editor_scene_view_toolbar_show(LDKEditorContext *editor);
void ldki_editor_inspector_show(LDKEditorContext *editor);
void ldki_editor_inspector_defaults_load(XIni *ini);
bool ldki_editor_ini_bool_write(
    const XFSPath *path, const char *key, bool value);
bool ldki_editor_project_settings_apply(
    LDKEditorContext *editor, const LDKProject *project);
bool ldki_editor_project_clean_build_request(LDKEditorContext *editor);
bool ldki_editor_font_apply(
    LDKEditorContext *editor, const char *font_path, i32 font_size);
void ldki_editor_font_retire(LDKEditorContext *editor, LDKAssetFont font,
    LDKFontInstance *instance);
bool ldki_editor_camera_navigation_has_focus(LDKEditorContext *editor);
void ldki_editor_camera_navigation_stop(LDKEditorContext *editor);
void ldki_editor_camera_update(LDKEditorContext *editor, float delta_time);
bool ldki_editor_camera_focus_selected(LDKEditorContext *editor);
bool ldki_editor_camera_projection_toggle(LDKEditorContext *editor);
bool ldki_editor_selected_align_with_view(LDKEditorContext *editor);
void ldki_editor_gizmo_begin_ui_frame(LDKEditorContext *editor);
void ldki_editor_gizmo_scene_view_set(
    LDKEditorContext *editor, LDKUIRect scene_view_rect);
void ldki_editor_gizmo_hover_update(LDKEditorContext *editor);
bool ldki_editor_component_icons_show(
    LDKEditorContext *editor, LDKEntity *out_hovered);
void ldki_editor_scene_view_pick(LDKEditorContext *editor, LDKPoint cursor);
void ldki_editor_gizmo_update(LDKEditorContext *editor);
void ldki_editor_gizmo_submit(LDKEditorContext *editor);
void ldki_editor_gizmo_terminate(LDKEditorContext *editor);
/* Terrain authoring uses the scene view but never captures object gizmos. */
/* Terrain authoring UI is a built-in inspector for LDKTerrainComponent. */
void ldki_editor_terrain_inspector_draw(LDKEditorContext *editor,
    LDKEntity entity);
void ldki_editor_terrain_geometry_inspector_draw(LDKEditorContext *editor,
    LDKEntity entity);
/* Group IDs 1-4 are headings, while item folds 5-6 follow the Inspector's
 * Expand Arrays default (collapsed until opened by the user). */
#define LDK_EDITOR_TERRAIN_FOLD_FIRST_ITEM 5u
/* Terrain collections reuse the Inspector's persisted per-selection fold
 * state so its Expand all / Contract all toolbar applies to custom UI. */
bool ldki_editor_inspector_terrain_fold_expanded(u32 fold_group, u64 key);
void ldki_editor_inspector_terrain_fold_expanded_set(
    u32 fold_group, u64 key, bool expanded);
void ldki_editor_inspector_terrain_fold_forget(u32 fold_group, u64 key);
void ldki_editor_terrain_view_update(
    LDKEditorContext *editor, LDKUIRect scene_view_rect);
void ldki_editor_terrain_submit(LDKEditorContext *editor);
void ldki_editor_terrain_frame_end(LDKEditorContext *editor);
void ldki_editor_terrain_terminate(LDKEditorContext *editor);
bool ldki_editor_terrain_project_close(LDKEditorContext *editor);
void *ldki_editor_terrain_undo_resolve(LDKEditorContext *editor,
    LDKEditorUndoKey key, LDKFieldType type, size_t size);
bool ldki_editor_terrain_undo_apply(LDKEditorContext *editor,
    LDKEditorUndoKey key, LDKFieldType type, const void *value, size_t size);
bool ldki_editor_terrain_undo_is_key(LDKEditorUndoKey key);
bool ldki_editor_view_texture_show(LDKEditorContext *editor,
    LDKUITextureHandle texture, LDKUIId panel_id, LDKUIId image_id,
    LDKUIRect *out_image_rect);
u32 ldki_editor_input_window(LDKEditorContext *editor, const char *title);
bool ldki_editor_layout_save_as(LDKEditorContext *editor);
void ldki_editor_theme_icons_set(LDKEditorContext *editor, LDKUITheme *theme);
const char *ldki_editor_cmake_native_arch_get(void);
bool ldki_editor_project_create_window_open(LDKEditorContext *editor);
bool ldki_editor_project_create_request(LDKEditorContext *editor,
    const char *project_name, const char *project_root_path,
    const char *cmake_generator, const char *cmake_arch);
bool ldki_editor_project_open_request(
    LDKEditorContext *editor, const char *project_file_path);
bool ldki_editor_project_build_request(LDKEditorContext *editor);
bool ldki_editor_package_build_request(
    LDKEditorContext *editor, const char *arguments);
bool ldki_editor_project_release_request(LDKEditorContext *editor);
bool ldki_editor_project_build_cancel_request(LDKEditorContext *editor);
void ldki_editor_register_commands(LDKEditorContext *editor);
void ldki_editor_scene_dirty_set(LDKEditorContext *editor, bool dirty);
void ldki_editor_entity_required_systems_add(LDKEditorContext *editor,
    LDKEntity entity, u32 first_component, bool recursive);
bool ldki_editor_scene_discard_confirm(LDKEditorContext *editor);
void ldki_editor_confirm_quit(LDKEditorContext *editor);
bool ldki_editor_show_open_project_dialog(
    LDKEditorContext *editor, XFSPath *project_path_out);

bool ldki_editor_console_initialize(LDKEditorContext *editor);
void ldki_editor_console_terminate(LDKEditorContext *editor);
void ldki_editor_console_update(LDKEditorContext *editor);
void ldki_editor_console_append(LDKEditorContext *editor,
    LDKEditorConsoleEntryType type, const char *message);
const char *ldki_editor_console_last_message_get(LDKEditorContext *editor,
    LDKEditorConsoleEntryType *out_type);
void ldki_editor_log_error(LDKEditorContext *editor, const char *msg);
void ldki_editor_log_warning(LDKEditorContext *editor, const char *msg);
void ldki_editor_log_info(LDKEditorContext *editor, const char *msg);

u32 ldki_editor_dock_layout_count(void);
const char *ldki_editor_dock_layout_name_get(u32 index);
const char *ldki_editor_dock_layout_current_name_get(void);

/**
 * saves the dock tml representation to the dock file under a specific name
 */
bool ldki_editor_dock_layout_save(XStrBuilder *out);

/**
 * loads the dock tml representation from the dock file under a specific name
 */
bool ldki_editor_dock_layout_load(const char *layout_name);

/**
 * makes the dock layout identified by layout_name, the default layout
 */
bool ldki_editor_dock_set_current(const char *layout_name);

bool ldki_editor_dock_layout_create(const char *layout_name);
bool ldki_editor_dock_layout_delete(const char *layout_name);

bool ldki_editor_entity_equal(LDKEntity a, LDKEntity b);
void ldki_editor_entity_display_name(
    const LDKEntityInfo *info, LDKEntity entity, char *out, size_t out_size);

void ldki_editor_entity_display_name(
    const LDKEntityInfo *info, LDKEntity entity, char *out, size_t out_size);
bool ldki_editor_selected_entity_get(
    LDKEditorContext *editor, LDKECS *ecs, LDKEntity *out_entity);
bool ldki_editor_entity_add(LDKEditorContext *editor, LDKECS *ecs);
bool ldki_editor_selected_entity_remove(
    LDKEditorContext *editor, LDKECS *ecs);

void ldki_editor_scene_catalog_open(LDKEditorContext *editor);
void ldki_editor_scene_catalog_close(LDKEditorContext *editor);
void ldki_editor_scene_catalog_show(LDKEditor *editor, void *data);
void ldki_editor_scene_catalog_sync(LDKEditorContext *editor);

void ldki_editor_tag_catalog_open(LDKEditorContext *editor);
void ldki_editor_tag_catalog_show(LDKEditor *editor, void *data);
void ldki_editor_tag_catalog_sync(LDKEditorContext *editor);
const char *ldki_editor_tag_name_get(LDKEditorContext *editor, u32 bit);

void ldki_editor_grouping_catalog_open(LDKEditorContext *editor);
void ldki_editor_grouping_catalog_show(LDKEditor *editor, void *data);

bool ldk_editor_scene_internal_path_is_scene(const XFSPath *path);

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

/* Image asset selector shared with the Inspector. */
bool ldki_editor_image_asset_field(LDKEditorContext *editor,
    const char *label, LDKAssetImage *image, bool readonly);
void ldki_editor_texture_atlas_window_show(LDKEditor *editor, void *data);
bool ldki_editor_texture_atlas_open(LDKEditorContext *editor,
    const char *filename, const char *logical_path, bool read_only);
void ldki_editor_texture_atlas_terminate(LDKEditorContext *editor);
bool ldki_editor_texture_atlas_project_close(LDKEditorContext *editor);
void ldki_editor_texture_atlas_asset_moved(LDKEditorContext *editor,
    const XFSPath *old_physical, const XFSPath *new_physical,
    const char *old_logical, const char *new_logical, bool directory);
/* Persist the current scene as the last scene of the current project. */
void ldki_editor_last_scene_path_update(LDKEditorContext *editor);
void ldki_editor_animation_window_show(LDKEditor *editor, void *data);
void ldki_editor_animation_preview_stop(void);
void ldki_editor_animation_scene_reset(void);
void ldki_editor_animation_preview_tick(LDKEditorContext *editor, float dt);
void ldki_editor_animation_terminate(void);
bool ldki_editor_window_remove(LDKEditorWindowId window_id);
bool ldki_editor_window_is_focused(
    LDKEditorContext *editor, LDKEditorWindowId window_id);

typedef struct LDKEditorWindow
{
  LDKEditorWindowId id;
  const char *title;
  LDKEditorWindowFunction function;
  void *data;
} LDKEditorWindow;

u32 ldki_editor_window_count(void);
const LDKEditorWindow *ldki_editor_window_at(u32 index);
bool ldki_editor_window_show(LDKEditorWindowId window_id);
bool ldki_editor_window_activate(LDKEditorWindowId window_id);
bool ldki_editor_profiler_path_get(
    const LDKEditorContext *editor, XFSPath *path);
void ldki_editor_profiler_update(void);
void ldki_editor_profiler_terminate(void);

bool ldki_editor_window_is_open(LDKEditorWindowId window_id);
void ldki_editor_window_invalidate(
    LDKEditorContext *editor, LDKEditorWindowId window_id);
bool ldki_editor_window_hide(LDKEditorWindowId window_id);
bool ldk_editor_window_add(LDKEditor *editor, const LDKEditorWindow *window);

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
#define LDK_EDITOR_WINDOW_GROUPING_CATALOG ((LDKEditorWindowId)0x4C444B0Au)
#define LDK_EDITOR_WINDOW_PACKAGE_CATALOG ((LDKEditorWindowId)0x4C444B0Bu)

#define LDK_EDITOR_WINDOW_PROFILER ((LDKEditorWindowId)0x4C444B0Cu)
#define LDK_EDITOR_WINDOW_SETTINGS ((LDKEditorWindowId)0x4C444B0Du)
#define LDK_EDITOR_WINDOW_PROJECT ((LDKEditorWindowId)0x4C444B0Eu)
#define LDK_EDITOR_WINDOW_THEME_EDITOR ((LDKEditorWindowId)0x4C444B0Fu)
#define LDK_EDITOR_WINDOW_ANIMATION ((LDKEditorWindowId)0x4C444B10u)
#define LDK_EDITOR_WINDOW_TEXTURE_ATLAS ((LDKEditorWindowId)0x4C444B11u)

/* Mounts a physical .box file as a read-only root in Project Explorer. */
bool ldki_editor_file_explorer_package_mount(
    LDKEditorContext *editor, const XFSPath *package_path);
void ldki_editor_file_explorer_package_mounts_clear(void);
void ldki_editor_file_explorer_update(LDKEditorContext *editor);
void ldki_editor_file_explorer_delete_selected(LDKEditorContext *editor);
void ldki_editor_file_explorer_focus_runtree(LDKEditorContext *editor);
bool ldki_editor_file_explorer_reveal_asset(
    LDKEditorContext *editor, const char *asset_path);
float ldki_editor_file_explorer_zoom_get(void);
void ldki_editor_file_explorer_zoom_set(float zoom);
float ldki_editor_file_explorer_tree_width_get(void);
void ldki_editor_file_explorer_tree_width_set(float width);
bool ldki_editor_project_import_packages_reload(LDKEditorContext *editor);

#endif // LDK_EDITOR_INTERNAL
