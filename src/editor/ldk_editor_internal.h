#ifndef LDK_EDITOR_INTERNAL
#define LDK_EDITOR_INTERNAL

#include <ldk_common.h>
#include <ldk_game.h>
#include <ldk_os.h>
#include <ldk_project.h>
#include <ldk_scene_systems.h>
#include <ldk_terrain.h>
#include <module/ldk_ui.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_renderer.h>
#include <editor/ldk_editor.h>
#include "ldk_editor_atlas.h"
#include "undo/ldk_editor_undo.h"
#include "../ldk_stdx.h"

#define LDK_EDITOR_COLOR_FILE 0xFFFFFFFF
//#define LDK_EDITOR_COLOR_FOLDER 0xFAD460FF
#define LDK_EDITOR_COLOR_FOLDER 0xFFFFFFFF
#define LDK_EDITOR_DEBUG_COLOR_DEFAULT 0xFFD060FFu
#define LDK_EDITOR_COLLIDER_COLOR_DEFAULT 0x308048FFu
#define LDK_EDITOR_COLLIDER_SELECTED_COLOR_DEFAULT 0x40FF60FFu
#define LDK_EDITOR_COLLIDER_DISABLED_COLOR_DEFAULT 0x808080FFu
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
  XArray *collider_previews;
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
  LDK_EDITOR_PROJECT_ACTION_PACKAGE,
  LDK_EDITOR_PROJECT_ACTION_SCRIPT_CODEGEN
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
  XFSPath script_source_path;
  bool script_codegen_configure;
} LDKEditorProjectAction;

typedef enum LDKEditorProjectBuildStage
{
  LDK_EDITOR_PROJECT_BUILD_STAGE_NONE = 0,
  LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CONFIGURE,
  LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_BUILD,
  LDK_EDITOR_PROJECT_BUILD_STAGE_GAME_CLEAN,
  LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_CONFIGURE,
  LDK_EDITOR_PROJECT_BUILD_STAGE_RELEASE_BUILD,
  LDK_EDITOR_PROJECT_BUILD_STAGE_PACKAGE,
  LDK_EDITOR_PROJECT_BUILD_STAGE_SCRIPT_CODEGEN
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
  XFSPath script_source_path;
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
  bool source_editor;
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

typedef struct LDKEditorThemeCatalog LDKEditorThemeCatalog;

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
  float ui_session_scale; /* Zero uses the persisted editor setting. */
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
  LDKAssetPath selected_script; /* Scene association, not an asset editor selection. */
  bool scene_properties_selected;
  /* Material selected in File Explorer, independent of scene entity fields. */
  LDKAssetMaterial selected_material_asset;
  XFSPath selected_material_file;
  bool selected_material_readonly;
  LDKEntity editor_camera;
  LDKRendererViewId scene_view;
  struct LDKEditorDebugViewState
  {
    LDKRendererDebugTargetId id;
    float range_min, range_max;
  } debug_view;
  LDKEditorCameraControllerState camera_controller;
  bool camera_navigation_enabled;
  bool camera_navigation_captured;
  bool camera_navigation_tab_consumed;
  LDKEditorGizmoState gizmo;
  XArray *hierarchy_expanded_entities;
  bool initialized;
  LDKEditorState editor_state;
  LDKOSBusyDialog *play_busy_dialog;
  bool play_busy_updated;
  bool exclusive_mode;
  bool game_view_expanded;
  bool game_only_active;
  bool game_screenshot_requested;
  u32 game_preview_aspect;
  bool use_game_view_resolution;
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
  rgba32 collider_color;
  rgba32 collider_selected_color;
  rgba32 collider_disabled_color;
  bool show_all_colliders;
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
  LDKEditorFileAssociation
      file_associations[LDK_EDITOR_FILE_ASSOCIATION_CAPACITY];
  u32 file_association_count;
} LDKEditorContext;

/* Launch a configured external program for a file and optional source line. */
const LDKEditorFileAssociation *ldki_editor_source_editor_get(
    const LDKEditorContext *editor);
bool ldki_editor_external_program_launch(LDKEditorContext *editor,
    const LDKEditorFileAssociation *association, const char *file, u32 line);

#endif // LDK_EDITOR_INTERNAL
