#pragma once
#include <module/ldk_rhi.h>

/* Internal markers only. No change to the RHI function table. */
#ifdef LDK_EDITOR
typedef enum GL33Stage
{
  GL33_TIME_FRAME,
  GL33_TIME_GAME,
  GL33_TIME_OTHER,
  GL33_TIME_SHADOW,
  GL33_TIME_OPAQUE,
  GL33_TIME_TRANS,
  GL33_TIME_OVERLAY,
  GL33_TIME_DISPLAY,
  GL33_TIME_POST,
  GL33_TIME_SSAO,
  GL33_TIME_SSAO_RAW,
  GL33_TIME_SSAO_RESOLVE,
  GL33_TIME_BLOOM,
  GL33_TIME_GAME_UI,
  GL33_TIME_UI,
  GL33_TIME_PRESENT,
  GL33_TIME_DEBUG,
  GL33_TIME_DIRECT,
  GL33_TIME_AUTO_SRGB,
  GL33_TIME_MANUAL_SRGB,
  GL33_TIME_TONE,
  GL33_TIME_BLUR_COLOR,
  GL33_TIME_BLUR_TONE,
  GL33_TIME_COLOR,
  GL33_TIME_COMPOSITE,
  GL33_TIME_DOF,
  GL33_TIME_BLUR_X,
  GL33_TIME_BLUR_Y,
  GL33_TIME_COUNT
} GL33Stage;
void ldki_gl33_stamp(LDKRHIContext* rhi, GL33Stage stage, bool end);
#define LDKI_GPU_MARK(rhi, stage, end) ldki_gl33_stamp((rhi), GL33_TIME_##stage, (end))
#else
#define LDKI_GPU_MARK(rhi, stage, end) ((void)0)
#endif
