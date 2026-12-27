#pragma once
#include <module/ldk_renderer.h>

void ldki_renderer_render_frame_with_scene_view(
    LDKRenderer* renderer, LDKRendererFrameDesc const* desc,
    LDKRendererViewId scene_view);
