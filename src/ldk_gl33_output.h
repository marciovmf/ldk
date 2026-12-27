#pragma once
#include <module/ldk_rhi.h>

/* 0 automatic, 1 manual sRGB, 2 hardware without direct rendering,
 * 3 original post shader. Set globally for comparison builds. */
#ifndef LDK_GL33_OUTPUT_MODE
#define LDK_GL33_OUTPUT_MODE 0
#endif
void ldki_gl33_output_init(LDKRHIContext*, const LDKRHIPipelineDesc*);
void ldki_gl33_output_free(LDKRHIContext*);
LDKRHITexture ldki_gl33_display_create(LDKRHIContext*, const LDKRHITextureDesc*);
bool ldki_gl33_direct(LDKRHIContext*, LDKRHITexture);
LDKRHIPipeline ldki_gl33_encode(LDKRHIContext*, LDKRHITexture, bool* hardware);
LDKRHIPipeline ldki_gl33_simple_post(LDKRHIContext*, LDKRHITexture,
    bool tone, bool blur, bool* hardware);

/* Set to 0 for an A/B comparison with the original two-pass SSAO. */
#ifndef LDK_GL33_CACHED_SSAO
#define LDK_GL33_CACHED_SSAO 1
#endif
void ldki_gl33_ssao_init(LDKRHIContext*, const LDKRHIPipelineDesc*);
LDKRHIPipeline ldki_gl33_ssao_pipeline(LDKRHIContext*, bool resolve);

/* Only the reduced-resolution path uses these settings. */
#ifndef LDK_GL33_FAST_HALF_SSAO
#define LDK_GL33_FAST_HALF_SSAO 1
#endif
#ifndef LDK_GL33_HALF_SSAO_SAMPLES
#define LDK_GL33_HALF_SSAO_SAMPLES 16
#endif
#ifndef LDK_GL33_HALF_SSAO_FP32
#define LDK_GL33_HALF_SSAO_FP32 1
#endif
#define LDK_GL33_HALF_SSAO_FORMAT (LDK_GL33_HALF_SSAO_FP32 ? LDK_RHI_FORMAT_RG32_FLOAT : LDK_RHI_FORMAT_RG16_FLOAT)
LDKRHIPipeline ldki_gl33_half_ssao_pipeline(LDKRHIContext*, bool resolve);
