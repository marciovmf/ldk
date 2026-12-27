#include "../ldk_editor_internal.h"
#include <component/ldk_camera.h>
#include "../ldk_editor_camera.h"
#include "../ldk_editor_gizmo.h"
#include "../ldk_editor_settings.h"
#include "../ldk_editor_console.h"
#include "../ldk_editor_hierarchy_viewer.h"
#include "ldk_editor_scene_viewer.h"
#include "../ldk_editor_terrain.h"
#include "../ldk_editor_ui.h"
#include "ldk_os.h"
#include <ldk.h>
#include <module/ldk_ui.h>
#include <math.h>

static void s_editor_gizmo_space_buttons(LDKEditorContext *editor)
{
  static const LDKEditorIcon items[] = {
    LDK_EDITOR_ICON_TOOL_MODE_GLOBAL,
    LDK_EDITOR_ICON_TOOL_MODE_LOCAL,
  };

  if (editor == NULL)
  {
    return;
  }

  LDKUIContext *ui = &editor->ui;
  u32 item_count = (u32)(sizeof(items) / sizeof(items[0]));
  u32 selected_index = editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_SCALE
                           ? (u32)LDK_EDITOR_GIZMO_SPACE_LOCAL
                           : (u32)editor->gizmo.space;

  if (selected_index >= item_count)
  {
    selected_index = (u32)LDK_EDITOR_GIZMO_SPACE_GLOBAL;
  }

  ldk_ui_push_id_cstr(ui, "gizmo-space");
  ldk_ui_begin_disabled(ui,
      editor->gizmo.dragging ||
          editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_SCALE ||
          editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_PAN);

  LDKUIIcon icon = {0};
  icon.color_role = LDK_UI_ICON_COLOR_DEFAULT;
  icon.texture = ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.size.w = icon.size.h = 24;

  for (u32 i = 0; i < item_count; ++i)
  {
    icon.uv = ldk_editor_icon_rects[items[i]];

    ldk_ui_set_next_width(ui, ldk_ui_px(24.0f + 2 * LDK_UI_DEFAULT_PADDING));
    bool selected = i == selected_index;
    if (ldk_ui_toggle_icon_button(ui, icon, NULL, selected) && !selected)
    {
      editor->gizmo.space = (LDKEditorGizmoSpace)i;
    }
  }

  ldk_ui_end_disabled(ui);
  ldk_ui_pop_id(ui);
}

static void s_editor_gizmo_mode_buttons(LDKEditorContext *editor)
{
  static const LDKEditorIcon items[] = {
      LDK_EDITOR_ICON_PANTOOL, LDK_EDITOR_ICON_MOVETOOL,
      LDK_EDITOR_ICON_ROTATETOOL, LDK_EDITOR_ICON_SCALETOOL};
  static const LDKEditorGizmoMode modes[] = {
      LDK_EDITOR_GIZMO_MODE_PAN, LDK_EDITOR_GIZMO_MODE_TRANSLATE,
      LDK_EDITOR_GIZMO_MODE_ROTATE, LDK_EDITOR_GIZMO_MODE_SCALE};

  if (editor == NULL)
  {
    return;
  }

  LDKUIContext *ui = &editor->ui;
  LDKUIIcon icon = {0};
  icon.color_role = LDK_UI_ICON_COLOR_DEFAULT;
  icon.texture = ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.size.w = icon.size.h = 24;

  /* While editing terrain, expose only Pan as a toggle. Clicking it again
   * returns to sculpting. Entity transform gizmos remain unavailable. */
  if (editor->terrain_editor.enabled)
  {
    bool pan = editor->gizmo.mode == LDK_EDITOR_GIZMO_MODE_PAN;
    icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_PANTOOL];
    ldk_ui_push_id_cstr(ui, "terrain-pan");
    ldk_ui_begin_disabled(ui, editor->camera_controller.panning ||
        editor->camera_controller.orbiting);
    ldk_ui_set_next_width(ui, ldk_ui_px(
        24.0f + 2 * LDK_UI_DEFAULT_PADDING));
    bool next = ldk_ui_toggle_icon_button(ui, icon, NULL, pan);
    if (next != pan)
    {
      editor->gizmo.mode = next ? LDK_EDITOR_GIZMO_MODE_PAN :
          LDK_EDITOR_GIZMO_MODE_TRANSLATE;
    }
    ldk_ui_end_disabled(ui);
    ldk_ui_pop_id(ui);
    return;
  }

  u32 item_count = (u32)(sizeof(items) / sizeof(items[0]));
  u32 selected_index = 1;
  for (u32 i = 0; i < item_count; ++i)
  {
    if (modes[i] == editor->gizmo.mode)
    {
      selected_index = i;
      break;
    }
  }

  ldk_ui_push_id_cstr(ui, "gizmo-mode");
  ldk_ui_begin_disabled(ui, editor->gizmo.dragging ||
      editor->camera_controller.panning || editor->camera_controller.orbiting);

  for (u32 i = 0; i < item_count; ++i)
  {
    icon.uv = ldk_editor_icon_rects[items[i]];
    ldk_ui_set_next_width(ui, ldk_ui_px(24.0f + 2 * LDK_UI_DEFAULT_PADDING));
    bool selected = i == selected_index;
    if (ldk_ui_toggle_icon_button(ui, icon, NULL, selected) && !selected)
    {
      editor->gizmo.mode = modes[i];
    }
  }

  ldk_ui_end_disabled(ui);
  ldk_ui_pop_id(ui);
}

static void s_editor_collider_visibility_button(LDKEditorContext *editor)
{
  LDKUIContext *ui = &editor->ui;
  LDKUIIcon icon = {0};
  icon.color_role = LDK_UI_ICON_COLOR_DEFAULT;
  icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.size.w = icon.size.h = 24;
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_COLLIDER];

  ldk_ui_push_id_cstr(ui, "show-all-colliders");
  ldk_ui_begin_disabled(ui, editor->terrain_editor.enabled);
  ldk_ui_set_next_width(ui, ldk_ui_px(24.0f + 2 * LDK_UI_DEFAULT_PADDING));
  bool next = ldk_ui_toggle_icon_button(
      ui, icon, NULL, editor->show_all_colliders);
  ldk_ui_end_disabled(ui);
  ldk_ui_pop_id(ui);

  if (next != editor->show_all_colliders)
  {
    editor->show_all_colliders = next;
    if (!ldki_editor_ini_bool_write(
            &editor->editor_config_path, "show_all_colliders", next))
    {
      ldki_editor_log_warning(
          editor, "Could not save the Collider visibility preference.");
    }
  }
}

static void s_editor_scene_view_camera_buttons(LDKEditorContext *editor)
{
  LDKUIContext *ui;
  LDKECS *ecs;
  LDKCamera *camera;
  LDKEntity selected = x_handle_null();
  bool has_selection;
  static const char *projection_items[] = {
      "Perspective",
      "Orthographic",
  };

  if (editor == NULL)
  {
    return;
  }

  ui = &editor->ui;
  ecs = ldk_module_get(LDK_MODULE_ECS);
  camera = ldk_ecs_component_get(
      editor->editor_camera, LDK_COMPONENT_TYPE_CAMERA);
  has_selection = ecs != NULL &&
                  ldki_editor_selected_entity_get(editor, ecs, &selected) &&
                  !ldk_entity_internal_flags_has(
                      &ecs->entity, selected, LDK_ENTITY_INTERNAL_EDITOR);

  LDKUIIcon icon = {0};
  icon.color_role = LDK_UI_ICON_COLOR_DEFAULT;
  icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.size.w = icon.size.h = 24;

  ldk_ui_push_id_cstr(ui, "scene-camera");

  ldk_ui_begin_disabled(
      ui, !has_selection || editor->editor_state != LDK_EDITOR_STATE_STOPED);
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_VIEW_ALIGN];
  ldk_ui_set_next_width(ui, ldk_ui_px(24.0f + 2 * LDK_UI_DEFAULT_PADDING));
  if (ldk_ui_icon_button(ui, icon, NULL))
  {
    ldki_editor_selected_align_with_view(editor);
  }
  ldk_ui_end_disabled(ui);

  ldk_ui_begin_disabled(ui, !has_selection);
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_VIEW_SHOW];
  ldk_ui_set_next_width(ui, ldk_ui_px(24.0f + 2 * LDK_UI_DEFAULT_PADDING));
  if (ldk_ui_icon_button(ui, icon, NULL))
  {
    ldki_editor_camera_focus_selected(editor);
  }
  ldk_ui_end_disabled(ui);

  ldk_ui_begin_disabled(ui, camera == NULL || editor->gizmo.dragging ||
      editor->terrain_editor.stroke_active);
  icon.uv = ldk_editor_icon_rects[LDK_EDITOR_ICON_VIEW_NAVIGATE];
  ldk_ui_set_next_width(ui, ldk_ui_px(24.0f + 2 * LDK_UI_DEFAULT_PADDING));
  editor->camera_navigation_enabled = ldk_ui_toggle_icon_button(ui,
      icon, NULL, editor->camera_navigation_enabled);
  ldk_ui_end_disabled(ui);

  ldk_ui_begin_disabled(ui, camera == NULL);
  if (camera != NULL)
  {
    u32 projection_index =
        camera->projection == LDK_CAMERA_PROJECTION_ORTHOGRAPHIC ? 1u : 0u;
    ldk_ui_set_next_width(ui, ldk_ui_px(140.0f));
    u32 next_projection_index = ldk_ui_combo_box(ui, projection_items,
        (u32)(sizeof(projection_items) / sizeof(projection_items[0])),
        projection_index);
    if (next_projection_index != projection_index)
    {
      ldki_editor_camera_projection_toggle(editor);
    }
  }
  ldk_ui_end_disabled(ui);

  ldk_ui_pop_id(ui);
}

static void s_editor_scene_view_toolbar_show(LDKEditorContext *editor)
{
  if (editor == NULL)
  {
    return;
  }

  LDKUIContext *ui = &editor->ui;

  ldk_ui_set_next_height(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT + 2 * LDK_UI_DEFAULT_PADDING) );
  ldk_ui_begin_horizontal(ui);
  s_editor_gizmo_mode_buttons(editor);
  ldk_ui_set_next_width(ui, ldk_ui_px(LDK_UI_DEFAULT_SPACING * 2.0f));
  ldk_ui_spacer(ui);
  s_editor_gizmo_space_buttons(editor);
  s_editor_collider_visibility_button(editor);
  ldk_ui_set_next_width(ui, ldk_ui_px(LDK_UI_DEFAULT_SPACING * 2.0f));
  ldk_ui_spacer(ui);
  s_editor_scene_view_camera_buttons(editor);
  //ldk_ui_spacer(ui);
  ldk_ui_end_horizontal(ui);
}

void ldki_editor_scene_viewer_show(LDKEditor *opaque_editor, void *data)
{
  LDKEditorContext *editor = (LDKEditorContext *)opaque_editor;
  LDKUIContext *ui = &editor->ui;
  LDKUIRect content_rect;
  LDKUIRect image_rect;
  LDKUITextureHandle texture;
  (void)data;

  s_editor_scene_view_toolbar_show(editor);
  if (ui->current_layout == NULL)
  {
    return;
  }
  const bool debugging = editor->debug_view.id != 0;
  texture = ldki_editor_debug_view_texture_get(editor, editor->scene_view);

  content_rect = ui->current_layout->content_rect;
  float content_bottom = content_rect.y + content_rect.h;
  content_rect.y = ui->current_layout->cursor.y;
  content_rect.h = content_bottom - content_rect.y;
  if (content_rect.w <= 0.0f || content_rect.h <= 0.0f)
  {
    return;
  }

  rgba32 panel_bg = ui->theme.colors[LDK_UI_COLOR_PANEL_BG];
  ui->theme.colors[LDK_UI_COLOR_PANEL_BG] = 0x000000FFu;
  ldk_ui_widget_panel(ui, 0x53434E42u, content_rect);
  ui->theme.colors[LDK_UI_COLOR_PANEL_BG] = panel_bg;

  image_rect = content_rect;
  if (texture != (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE)
  {
    ldk_ui_widget_image(ui, 0x53434E45u, texture,
        ldk_renderer_view_texture_uv_get(editor->renderer), image_rect);
    ldki_editor_gizmo_scene_view_set(editor, image_rect);

    /* Rendered after the scene but composed after component icons. */
    LDKUITextureHandle overlay = ldk_renderer_view_overlay_texture_request(
        editor->renderer, editor->scene_view);
    if (!debugging)
    {
      ldki_editor_terrain_view_update(editor, image_rect);
      if (!editor->terrain_editor.enabled)
        ldki_editor_gizmo_hover_update(editor);
      LDKEntity icon_entity = x_handle_null();
      bool icon_hovered = !editor->terrain_editor.enabled &&
          ldki_editor_component_icons_show(editor, &icon_entity);
      if (overlay != (LDKUITextureHandle)LDK_RHI_INVALID_RESOURCE)
      {
        ldk_ui_widget_image(&editor->ui, 0x47495A4Fu, overlay,
            ldk_ui_rect(0.0f, 1.0f, 1.0f, -1.0f), image_rect);
      }

      /* One MouseUP decision for scene selection. An icon hit takes priority
       * over mesh picking, so a second picker cannot overwrite its selection. */
      if (ui->mouse && ui->current_window && ui->active_id == 0 &&
          ui->hot_id == 0 &&
          ui->hovered_window_id == ui->current_window->id &&
          !editor->terrain_editor.enabled &&
          !editor->gizmo.dragging &&
          !editor->gizmo.drag_block_pick &&
          editor->gizmo.hovered_axis == LDK_EDITOR_GIZMO_AXIS_NONE &&
          ldk_os_mouse_button_up(
              (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT))
      {
        LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
        if (ldk_rectf_contains(
                &image_rect, (float)cursor.x, (float)cursor.y) &&
            ldk_rectf_contains(
                &ui->clip_rect, (float)cursor.x, (float)cursor.y))
        {
          if (icon_hovered)
          {
            editor->selected_entity = icon_entity;
          }
          else
          {
            ldki_editor_scene_view_pick(editor, cursor);
          }

          if (!x_handle_is_null(editor->selected_entity))
          {
            editor->selected_system_id = 0;
            editor->scene_properties_selected = false;
          }
        }
      }
    }
  }

  ldki_editor_debug_view_status_show(editor, editor->scene_view,
      texture, content_rect, 0x53434442u);

  /*
   * Keep the current render target while the user is dragging any resize
   * handle. The image above simply stretches during the interaction. Once the
   * mouse is released, request the final panel extent; the renderer applies it
   * on the next view submission before the UI consumes the new texture handle.
   */
  bool resize_interaction =
      ui->mouse &&
      ldk_os_mouse_button_is_pressed(
          (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT);
  if (!resize_interaction &&
      editor->scene_view != LDK_RENDERER_VIEW_INVALID)
  {
    float scale = editor->ui_frame_scale > 0.0f
        ? editor->ui_frame_scale
        : 1.0f;
    u32 width = (u32)lroundf(content_rect.w * scale);
    u32 height = (u32)lroundf(content_rect.h * scale);
    if (width == 0)
    {
      width = 1;
    }
    if (height == 0)
    {
      height = 1;
    }

    (void)ldk_renderer_view_extent_set(
        editor->renderer, editor->scene_view, width, height);
  }
}
