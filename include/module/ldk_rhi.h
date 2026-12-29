/**
 * # Render hardware interface
 *
 * Thin Render Hardware Interface used by the engine renderer.
 *
 * The RHI is the backend-agnostic layer that owns GPU-like resources and draw
 * commands. It knows nothing about engine systems, modules or anything else
 * except buffers, textures, samplers, shaders, pipelines, bindings, passes, and
 * draw calls.
 *
 * Typical frame flow:
 *
 * ```c
 * ldk_rhi_frame_begin(&rhi);
 *
 * ldk_rhi_pass_begin(&rhi, &pass);
 * ldk_rhi_pipeline_bind(&rhi, pipeline);
 * ldk_rhi_bindings_bind(&rhi, bindings);
 * ldk_rhi_vertex_buffer_bind(&rhi, vertex_buffer, 0);
 * ldk_rhi_index_buffer_bind(&rhi, index_buffer, 0, LDK_RHI_INDEX_TYPE_UINT32);
 * ldk_rhi_draw_indexed(&rhi, &draw_desc);
 * ldk_rhi_pass_end(&rhi);
 *
 * ldk_rhi_frame_end(&rhi);
 * ```
 *
 * The RHI is stateful during a pass. A draw call uses the currently bound
 * pipeline, bindings, vertex buffers, and index buffer.
 *
 * Common tasks:
 *
 * 1. Creating a vertex buffer:
 *
 * ```c
 * LDKRHIBufferDesc vertex_buffer_desc;
 * ldk_rhi_buffer_desc_defaults(&vertex_buffer_desc);
 * vertex_buffer_desc.size = vertex_data_size;
 * vertex_buffer_desc.usage = LDK_RHI_BUFFER_USAGE_VERTEX;
 * vertex_buffer_desc.memory_usage = LDK_RHI_MEMORY_USAGE_GPU;
 * vertex_buffer_desc.initial_data = vertex_data;
 *
 * LDKRHIBuffer vertex_buffer = ldk_rhi_buffer_create(&rhi, &vertex_buffer_desc);
 * ```
 *
 * 2. Creating an index buffer:
 *
 * ```c
 * LDKRHIBufferDesc index_buffer_desc;
 * ldk_rhi_buffer_desc_defaults(&index_buffer_desc);
 * index_buffer_desc.size = index_data_size;
 * index_buffer_desc.usage = LDK_RHI_BUFFER_USAGE_INDEX;
 * index_buffer_desc.memory_usage = LDK_RHI_MEMORY_USAGE_GPU;
 * index_buffer_desc.initial_data = index_data;
 *
 * LDKRHIBuffer index_buffer = ldk_rhi_buffer_create(&rhi, &index_buffer_desc);
 * ```
 *
 * 3. Creating a uniform buffer:
 *
 * ```c
 * LDKRHIBufferDesc uniform_buffer_desc;
 * ldk_rhi_buffer_desc_defaults(&uniform_buffer_desc);
 * uniform_buffer_desc.size = sizeof(MyUniformData);
 * uniform_buffer_desc.usage = LDK_RHI_BUFFER_USAGE_UNIFORM;
 * uniform_buffer_desc.memory_usage = LDK_RHI_MEMORY_USAGE_CPU_TO_GPU;
 * uniform_buffer_desc.initial_data = &uniform_data;
 *
 * LDKRHIBuffer uniform_buffer = ldk_rhi_buffer_create(&rhi, &uniform_buffer_desc);
 * ```
 *
 * Uniform buffers can be updated later:
 *
 * ```c
 * ldk_rhi_buffer_update(&rhi, uniform_buffer, 0, sizeof(MyUniformData), &uniform_data);
 * ```
 *
 * 4. Creating a texture:
 *
 * ```c
 * LDKRHITextureDesc texture_desc;
 * ldk_rhi_texture_desc_defaults(&texture_desc);
 * texture_desc.type = LDK_RHI_TEXTURE_TYPE_2D;
 * texture_desc.format = LDK_RHI_FORMAT_RGBA8_UNORM;
 * texture_desc.width = width;
 * texture_desc.height = height;
 * texture_desc.depth = 1;
 * texture_desc.mip_count = 1;
 * texture_desc.layer_count = 1;
 * texture_desc.usage = LDK_RHI_TEXTURE_USAGE_SAMPLED;
 * texture_desc.initial_data = pixels;
 * texture_desc.initial_data_size = pixel_data_size;
 *
 * LDKRHITexture texture = ldk_rhi_texture_create(&rhi, &texture_desc);
 * ```
 *
 * 5. Creating a render target texture:
 *
 * ```c
 * LDKRHITextureDesc color_desc;
 * ldk_rhi_texture_desc_defaults(&color_desc);
 * color_desc.type = LDK_RHI_TEXTURE_TYPE_2D;
 * color_desc.format = LDK_RHI_FORMAT_RGBA8_UNORM;
 * color_desc.width = framebuffer_width;
 * color_desc.height = framebuffer_height;
 * color_desc.depth = 1;
 * color_desc.mip_count = 1;
 * color_desc.layer_count = 1;
 * color_desc.usage = LDK_RHI_TEXTURE_USAGE_RENDER_TARGET | LDK_RHI_TEXTURE_USAGE_SAMPLED;
 *
 * LDKRHITexture color_target = ldk_rhi_texture_create(&rhi, &color_desc);
 * ```
 *
 * 6. Creating a depth attachment:
 *
 * ```c
 * LDKRHITextureDesc depth_desc;
 * ldk_rhi_texture_desc_defaults(&depth_desc);
 * depth_desc.type = LDK_RHI_TEXTURE_TYPE_2D;
 * depth_desc.format = LDK_RHI_FORMAT_D32_FLOAT;
 * depth_desc.width = framebuffer_width;
 * depth_desc.height = framebuffer_height;
 * depth_desc.depth = 1;
 * depth_desc.mip_count = 1;
 * depth_desc.layer_count = 1;
 * depth_desc.usage = LDK_RHI_TEXTURE_USAGE_DEPTH_STENCIL;
 *
 * LDKRHITexture depth_target = ldk_rhi_texture_create(&rhi, &depth_desc);
 * ```
 *
 * 7. Beginning a pass that renders to the default framebuffer:
 *
 * ```c
 * LDKRHIPassDesc pass;
 * ldk_rhi_pass_desc_defaults(&pass);
 * pass.color_attachment_count = 1;
 * pass.color_attachments[0].texture = LDK_RHI_INVALID_RESOURCE;
 * pass.color_attachments[0].load_op = LDK_RHI_LOAD_OP_CLEAR;
 * pass.color_attachments[0].store_op = LDK_RHI_STORE_OP_STORE;
 * pass.color_attachments[0].clear_color.r = 0.1f;
 * pass.color_attachments[0].clear_color.g = 0.1f;
 * pass.color_attachments[0].clear_color.b = 0.1f;
 * pass.color_attachments[0].clear_color.a = 1.0f;
 * pass.has_viewport = true;
 * pass.viewport.x = 0.0f;
 * pass.viewport.y = 0.0f;
 * pass.viewport.width = (float)framebuffer_width;
 * pass.viewport.height = (float)framebuffer_height;
 * pass.viewport.min_depth = 0.0f;
 * pass.viewport.max_depth = 1.0f;
 *
 * ldk_rhi_pass_begin(&rhi, &pass);
 * ```
 *
 * 8. Beginning a pass that renders to custom attachments:
 *
 * ```c
 * LDKRHIPassDesc pass;
 * ldk_rhi_pass_desc_defaults(&pass);
 * pass.color_attachment_count = 1;
 * pass.color_attachments[0].texture = color_target;
 * pass.color_attachments[0].load_op = LDK_RHI_LOAD_OP_CLEAR;
 * pass.color_attachments[0].store_op = LDK_RHI_STORE_OP_STORE;
 * pass.color_attachments[0].clear_color.r = 0.0f;
 * pass.color_attachments[0].clear_color.g = 0.0f;
 * pass.color_attachments[0].clear_color.b = 0.0f;
 * pass.color_attachments[0].clear_color.a = 1.0f;
 * pass.depth_attachment.valid = true;
 * pass.depth_attachment.texture = depth_target;
 * pass.depth_attachment.depth_load_op = LDK_RHI_LOAD_OP_CLEAR;
 * pass.depth_attachment.depth_store_op = LDK_RHI_STORE_OP_STORE;
 * pass.depth_attachment.clear_depth = 1.0f;
 * pass.has_viewport = true;
 * pass.viewport.width = (float)framebuffer_width;
 * pass.viewport.height = (float)framebuffer_height;
 * pass.viewport.min_depth = 0.0f;
 * pass.viewport.max_depth = 1.0f;
 *
 * ldk_rhi_pass_begin(&rhi, &pass);
 * ```
 *
 * 9. Creating a bindings layout:
 *
 * ```c
 * LDKRHIBindingsLayoutDesc layout_desc;
 * ldk_rhi_bindings_layout_desc_defaults(&layout_desc);
 * layout_desc.entry_count = 2;
 * layout_desc.entries[0].slot = 0;
 * layout_desc.entries[0].type = LDK_RHI_BINDING_TYPE_UNIFORM_BUFFER;
 * layout_desc.entries[0].stages = LDK_RHI_SHADER_STAGE_VERTEX;
 * layout_desc.entries[1].slot = 1;
 * layout_desc.entries[1].type = LDK_RHI_BINDING_TYPE_TEXTURE_SAMPLER;
 * layout_desc.entries[1].stages = LDK_RHI_SHADER_STAGE_FRAGMENT;
 *
 * LDKRHIBindingsLayout bindings_layout = ldk_rhi_bindings_layout_create(&rhi, &layout_desc);
 * ```
 *
 * 10. Creating bindings:
 *
 * ```c
 * LDKRHIBindingsDesc bindings_desc;
 * ldk_rhi_bindings_desc_defaults(&bindings_desc);
 * bindings_desc.layout = bindings_layout;
 * bindings_desc.binding_count = 2;
 * bindings_desc.bindings[0].slot = 0;
 * bindings_desc.bindings[0].buffer = uniform_buffer;
 * bindings_desc.bindings[0].buffer_offset = 0;
 * bindings_desc.bindings[0].buffer_size = sizeof(MyUniformData);
 * bindings_desc.bindings[1].slot = 1;
 * bindings_desc.bindings[1].texture = texture;
 * bindings_desc.bindings[1].sampler = sampler;
 *
 * LDKRHIBindings bindings = ldk_rhi_bindings_create(&rhi, &bindings_desc);
 * ```
 *
 * 11. Creating a pipeline:
 *
 * ```c
 * LDKRHIPipelineDesc pipeline_desc;
 * ldk_rhi_pipeline_desc_defaults(&pipeline_desc);
 * pipeline_desc.vertex_shader_module = vertex_shader;
 * pipeline_desc.fragment_shader_module = fragment_shader;
 * pipeline_desc.bindings_layout = bindings_layout;
 * pipeline_desc.topology = LDK_RHI_PRIMITIVE_TOPOLOGY_TRIANGLES;
 * pipeline_desc.color_attachment_count = 1;
 * pipeline_desc.color_formats[0] = LDK_RHI_FORMAT_RGBA8_UNORM;
 * pipeline_desc.depth_format = LDK_RHI_FORMAT_D32_FLOAT;
 * pipeline_desc.vertex_layout.stride = sizeof(MyVertex);
 * pipeline_desc.vertex_layout.attribute_count = 3;
 * pipeline_desc.vertex_layout.input_rate = LDK_RHI_VERTEX_INPUT_RATE_PER_VERTEX;
 * pipeline_desc.vertex_layout.attributes[0].location = 0;
 * pipeline_desc.vertex_layout.attributes[0].format = LDK_RHI_VERTEX_FORMAT_FLOAT3;
 * pipeline_desc.vertex_layout.attributes[0].offset = offsetof(MyVertex, position);
 * pipeline_desc.vertex_layout.attributes[1].location = 1;
 * pipeline_desc.vertex_layout.attributes[1].format = LDK_RHI_VERTEX_FORMAT_FLOAT3;
 * pipeline_desc.vertex_layout.attributes[1].offset = offsetof(MyVertex, normal);
 * pipeline_desc.vertex_layout.attributes[2].location = 2;
 * pipeline_desc.vertex_layout.attributes[2].format = LDK_RHI_VERTEX_FORMAT_FLOAT2;
 * pipeline_desc.vertex_layout.attributes[2].offset = offsetof(MyVertex, uv);
 *
 * LDKRHIPipeline pipeline = ldk_rhi_pipeline_create(&rhi, &pipeline_desc);
 * ```
 *
 * 12. Drawing non-indexed geometry:
 *
 * ```c
 * ldk_rhi_pipeline_bind(&rhi, pipeline);
 * ldk_rhi_bindings_bind(&rhi, bindings);
 * ldk_rhi_vertex_buffer_bind(&rhi, vertex_buffer, 0);
 *
 * LDKRHIDrawDesc draw_desc;
 * draw_desc.vertex_count = vertex_count;
 * draw_desc.first_vertex = 0;
 *
 * ldk_rhi_draw(&rhi, &draw_desc);
 * ```
 *
 * 13. Drawing indexed geometry:
 *
 * ```c
 * ldk_rhi_pipeline_bind(&rhi, pipeline);
 * ldk_rhi_bindings_bind(&rhi, bindings);
 * ldk_rhi_vertex_buffer_bind(&rhi, vertex_buffer, 0);
 * ldk_rhi_index_buffer_bind(&rhi, index_buffer, 0, LDK_RHI_INDEX_TYPE_UINT32);
 *
 * LDKRHIDrawIndexedDesc draw_desc;
 * draw_desc.index_count = index_count;
 * draw_desc.first_index = 0;
 * draw_desc.vertex_offset = 0;
 *
 * ldk_rhi_draw_indexed(&rhi, &draw_desc);
 * ```
 *
 * 14. Drawing instanced geometry:
 *
 * ```c
 * ldk_rhi_pipeline_bind(&rhi, pipeline);
 * ldk_rhi_bindings_bind(&rhi, bindings);
 * ldk_rhi_vertex_buffer_bind_at(&rhi, 0, vertex_buffer, 0);
 * ldk_rhi_vertex_buffer_bind_at(&rhi, 1, instance_buffer, 0);
 * ldk_rhi_index_buffer_bind(&rhi, index_buffer, 0, LDK_RHI_INDEX_TYPE_UINT32);
 *
 * LDKRHIDrawIndexedInstancedDesc draw_desc;
 * draw_desc.index_count = index_count;
 * draw_desc.instance_count = instance_count;
 * draw_desc.first_index = 0;
 * draw_desc.vertex_offset = 0;
 * draw_desc.first_instance = 0;
 *
 * ldk_rhi_draw_indexed_instanced(&rhi, &draw_desc);
 * ```
 *
 * Instanced rendering usually uses multiple vertex buffer layouts in the
 * pipeline: one layout with LDK_RHI_VERTEX_INPUT_RATE_PER_VERTEX and another
 * layout with LDK_RHI_VERTEX_INPUT_RATE_PER_INSTANCE.
 *
 * 15. Ending a pass and frame:
 *
 * ```c
 * ldk_rhi_pass_end(&rhi);
 * ldk_rhi_frame_end(&rhi);
 * ```
 *
 * Binding slots have no semantic meaning inside the RHI. The renderer defines
 * the ABI for built-in shaders. The RHI only sees slot, binding type, shader
 * stages, and resource handles.
 *
 * Texture swizzle can be used for single-channel font atlases. An R8 atlas that
 * stores glyph coverage in the red channel can be sampled as white RGB with
 * alpha from red by using swizzle { ONE, ONE, ONE, R }.
 *
 * Because different rendering APIs give things different names, here is how
 * this API calls things:
 *
 *  Attachments: Textures bound as outputs in a pass.
 *  Bindings Layout: Defines which resources a pipeline expects and in which slots.
 *  Bindings: Actual resources assigned to those slots.
 *  Blend State: How new pixels combine with existing ones.
 *  Buffers: Raw GPU memory used for vertex, index, or uniform data.
 *  Depth State: Controls depth testing and writing.
 *  Draw Call: Command that renders geometry using current state.
 *  Indexed Draw Call: Draw call that uses an index buffer to reuse vertices.
 *  Load/Store Ops: Control how attachments are treated before/after a pass.
 *  Pass: Defines where and how rendering happens.
 *  Pipeline: Preconfigured rendering state.
 *  Raster State: Controls culling and polygon rendering rules.
 *  Resources: GPU objects referenced by handles.
 *  Samplers: Define how textures are read.
 *  Scissor: Clipping region that discards pixels outside it.
 *  Shader Modules: Compiled shader code for a single stage.
 *  Textures: Image data used as shader input or render output.
 *  Topology: How vertices form primitives.
 *  Vertex Layout: Describes how vertex data is structured in a buffer.
 *  Viewport: Region of the render target used for drawing.
 */

#ifndef LDK_RHI_H
#define LDK_RHI_H

#ifdef __cplusplus
extern "C"
{
#endif

#include <ldk_common.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

  /** @group ldk.module.rhi */
  typedef uintptr_t LDKRHIResource; //untyped renderer resource
  /** @group ldk.module.rhi */
  typedef LDKRHIResource  LDKRHIBuffer;
  /** @group ldk.module.rhi */
  typedef LDKRHIResource  LDKRHITexture;
  /** @group ldk.module.rhi */
  typedef LDKRHIResource  LDKRHISampler;
  /** @group ldk.module.rhi */
  typedef LDKRHIResource  LDKRHIShaderModule;
  /** @group ldk.module.rhi */
  typedef LDKRHIResource  LDKRHIBindingsLayout;
  /** @group ldk.module.rhi */
  typedef LDKRHIResource  LDKRHIPipeline;
  /** @group ldk.module.rhi */
  typedef LDKRHIResource  LDKRHIBindings;

/** @group ldk.module.rhi */
#define LDK_RHI_INVALID_RESOURCE 0

  /** @group ldk.module.rhi */
  typedef struct LDKRHIContext LDKRHIContext;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIBackendType
  {
    LDK_RHI_BACKEND_NONE = 0,
    LDK_RHI_BACKEND_OPENGL33
  } LDKRHIBackendType;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIBufferUsage
  {
    LDK_RHI_BUFFER_USAGE_NONE = 0,
    LDK_RHI_BUFFER_USAGE_VERTEX = 1 << 0,
    LDK_RHI_BUFFER_USAGE_INDEX = 1 << 1,
    LDK_RHI_BUFFER_USAGE_UNIFORM = 1 << 2,
    LDK_RHI_BUFFER_USAGE_STORAGE = 1 << 3,
    LDK_RHI_BUFFER_USAGE_TRANSFER_SRC = 1 << 4,
    LDK_RHI_BUFFER_USAGE_TRANSFER_DST = 1 << 5
  } LDKRHIBufferUsage;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIMemoryUsage
  {
    LDK_RHI_MEMORY_USAGE_GPU = 0,
    LDK_RHI_MEMORY_USAGE_CPU_TO_GPU,
    LDK_RHI_MEMORY_USAGE_GPU_TO_CPU
  } LDKRHIMemoryUsage;

  /** Optional diagnostic classification for per-frame buffer upload statistics.
   * @group ldk.module.rhi
   */
  typedef enum LDKRHIBufferStatsClass
  {
    LDK_RHI_BUFFER_STATS_AUTO = 0,
    LDK_RHI_BUFFER_STATS_UNIFORM,
    LDK_RHI_BUFFER_STATS_VERTEX,
    LDK_RHI_BUFFER_STATS_INDEX,
    LDK_RHI_BUFFER_STATS_INSTANCE,
    LDK_RHI_BUFFER_STATS_OTHER
  } LDKRHIBufferStatsClass;

  /** @group ldk.module.rhi */
  typedef enum LDKRHITextureType
  {
    LDK_RHI_TEXTURE_TYPE_2D = 0,
    LDK_RHI_TEXTURE_TYPE_3D,
    LDK_RHI_TEXTURE_TYPE_CUBE
  } LDKRHITextureType;

  /** @group ldk.module.rhi */
  typedef enum LDKRHITextureUsage
  {
    LDK_RHI_TEXTURE_USAGE_NONE = 0,
    LDK_RHI_TEXTURE_USAGE_SAMPLED = 1 << 0,
    LDK_RHI_TEXTURE_USAGE_RENDER_TARGET = 1 << 1,
    LDK_RHI_TEXTURE_USAGE_DEPTH_STENCIL = 1 << 2,
    LDK_RHI_TEXTURE_USAGE_STORAGE = 1 << 3,
    LDK_RHI_TEXTURE_USAGE_TRANSFER_SRC = 1 << 4,
    LDK_RHI_TEXTURE_USAGE_TRANSFER_DST = 1 << 5
  } LDKRHITextureUsage;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIFormat
  {
    LDK_RHI_FORMAT_INVALID = 0,
    LDK_RHI_FORMAT_R8_UNORM,
    LDK_RHI_FORMAT_RG8_UNORM,
    LDK_RHI_FORMAT_RGBA8_UNORM,
    LDK_RHI_FORMAT_RGBA8_SRGB,
    LDK_RHI_FORMAT_BGRA8_UNORM,
    LDK_RHI_FORMAT_BGRA8_SRGB,
    LDK_RHI_FORMAT_R16_UNORM,
    LDK_RHI_FORMAT_RG16_UNORM,
    LDK_RHI_FORMAT_RGBA16_UNORM,
    LDK_RHI_FORMAT_R16_FLOAT,
    LDK_RHI_FORMAT_RG16_FLOAT,
    LDK_RHI_FORMAT_RGBA16_FLOAT,
    LDK_RHI_FORMAT_R32_FLOAT,
    LDK_RHI_FORMAT_RG32_FLOAT,
    LDK_RHI_FORMAT_RGBA32_FLOAT,
    LDK_RHI_FORMAT_D24S8,
    LDK_RHI_FORMAT_D32_FLOAT
  } LDKRHIFormat;

  /** @group ldk.module.rhi */
  typedef enum LDKRHITextureSwizzle
  {
    LDK_RHI_TEXTURE_SWIZZLE_IDENTITY = 0,
    LDK_RHI_TEXTURE_SWIZZLE_ZERO,
    LDK_RHI_TEXTURE_SWIZZLE_ONE,
    LDK_RHI_TEXTURE_SWIZZLE_R,
    LDK_RHI_TEXTURE_SWIZZLE_G,
    LDK_RHI_TEXTURE_SWIZZLE_B,
    LDK_RHI_TEXTURE_SWIZZLE_A
  } LDKRHITextureSwizzle;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIFilter
  {
    LDK_RHI_FILTER_NEAREST = 0,
    LDK_RHI_FILTER_LINEAR,
    /* Valid only for LDKRHISamplerDesc::mip_filter. */
    LDK_RHI_FILTER_NONE
  } LDKRHIFilter;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIWrap
  {
    LDK_RHI_WRAP_REPEAT = 0,
    LDK_RHI_WRAP_CLAMP_TO_EDGE,
    LDK_RHI_WRAP_MIRROR,
    LDK_RHI_WRAP_MIRRORED_REPEAT = LDK_RHI_WRAP_MIRROR
  } LDKRHIWrap;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIShaderStage
  {
    LDK_RHI_SHADER_STAGE_NONE = 0,
    LDK_RHI_SHADER_STAGE_VERTEX = 1 << 0,
    LDK_RHI_SHADER_STAGE_FRAGMENT = 1 << 1,
    LDK_RHI_SHADER_STAGE_COMPUTE = 1 << 2
  } LDKRHIShaderStage;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIShaderCodeFormat
  {
    LDK_RHI_SHADER_CODE_FORMAT_GLSL = 0,
    LDK_RHI_SHADER_CODE_FORMAT_SPIRV,
    LDK_RHI_SHADER_CODE_FORMAT_DXIL,
    LDK_RHI_SHADER_CODE_FORMAT_MSL
  } LDKRHIShaderCodeFormat;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIPrimitiveTopology
  {
    LDK_RHI_PRIMITIVE_TOPOLOGY_TRIANGLES = 0,
    LDK_RHI_PRIMITIVE_TOPOLOGY_LINES
  } LDKRHIPrimitiveTopology;

  /** @group ldk.module.rhi */
  typedef enum LDKRHICullMode
  {
    LDK_RHI_CULL_MODE_NONE = 0,
    LDK_RHI_CULL_MODE_FRONT,
    LDK_RHI_CULL_MODE_BACK
  } LDKRHICullMode;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIPolygonMode
  {
    LDK_RHI_POLYGON_MODE_FILL = 0,
    LDK_RHI_POLYGON_MODE_LINE
  } LDKRHIPolygonMode;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIFrontFace
  {
    LDK_RHI_FRONT_FACE_CCW = 0,
    LDK_RHI_FRONT_FACE_CW
  } LDKRHIFrontFace;

  /** @group ldk.module.rhi */
  typedef enum LDKRHICompareOp
  {
    LDK_RHI_COMPARE_OP_NEVER = 0,
    LDK_RHI_COMPARE_OP_LESS,
    LDK_RHI_COMPARE_OP_LESS_EQUAL,
    LDK_RHI_COMPARE_OP_EQUAL,
    LDK_RHI_COMPARE_OP_GREATER,
    LDK_RHI_COMPARE_OP_GREATER_EQUAL,
    LDK_RHI_COMPARE_OP_NOT_EQUAL,
    LDK_RHI_COMPARE_OP_ALWAYS
  } LDKRHICompareOp;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIBlendFactor
  {
    LDK_RHI_BLEND_FACTOR_ZERO = 0,
    LDK_RHI_BLEND_FACTOR_ONE,
    LDK_RHI_BLEND_FACTOR_SRC_COLOR,
    LDK_RHI_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
    LDK_RHI_BLEND_FACTOR_DST_COLOR,
    LDK_RHI_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
    LDK_RHI_BLEND_FACTOR_SRC_ALPHA,
    LDK_RHI_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
    LDK_RHI_BLEND_FACTOR_DST_ALPHA,
    LDK_RHI_BLEND_FACTOR_ONE_MINUS_DST_ALPHA
  } LDKRHIBlendFactor;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIBlendOp
  {
    LDK_RHI_BLEND_OP_ADD = 0,
    LDK_RHI_BLEND_OP_SUBTRACT,
    LDK_RHI_BLEND_OP_REVERSE_SUBTRACT
  } LDKRHIBlendOp;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIColorWriteMask
  {
    LDK_RHI_COLOR_WRITE_MASK_NONE = 0,
    LDK_RHI_COLOR_WRITE_MASK_R = 1 << 0,
    LDK_RHI_COLOR_WRITE_MASK_G = 1 << 1,
    LDK_RHI_COLOR_WRITE_MASK_B = 1 << 2,
    LDK_RHI_COLOR_WRITE_MASK_A = 1 << 3,
    LDK_RHI_COLOR_WRITE_MASK_ALL = LDK_RHI_COLOR_WRITE_MASK_R | LDK_RHI_COLOR_WRITE_MASK_G | LDK_RHI_COLOR_WRITE_MASK_B | LDK_RHI_COLOR_WRITE_MASK_A
  } LDKRHIColorWriteMask;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIVertexFormat
  {
    LDK_RHI_VERTEX_FORMAT_FLOAT = 0,
    LDK_RHI_VERTEX_FORMAT_FLOAT2,
    LDK_RHI_VERTEX_FORMAT_FLOAT3,
    LDK_RHI_VERTEX_FORMAT_FLOAT4,
    LDK_RHI_VERTEX_FORMAT_UBYTE4_NORM
  } LDKRHIVertexFormat;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIVertexInputRate
  {
    LDK_RHI_VERTEX_INPUT_RATE_PER_VERTEX = 0,
    LDK_RHI_VERTEX_INPUT_RATE_PER_INSTANCE
  } LDKRHIVertexInputRate;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIBindingType
  {
    LDK_RHI_BINDING_TYPE_UNIFORM_BUFFER = 0,
    LDK_RHI_BINDING_TYPE_STORAGE_BUFFER,
    LDK_RHI_BINDING_TYPE_TEXTURE,
    LDK_RHI_BINDING_TYPE_SAMPLER,
    LDK_RHI_BINDING_TYPE_TEXTURE_SAMPLER
  } LDKRHIBindingType;

  /** @group ldk.module.rhi */
  typedef enum LDKRHILoadOp
  {
    LDK_RHI_LOAD_OP_LOAD = 0,
    LDK_RHI_LOAD_OP_CLEAR,
    LDK_RHI_LOAD_OP_DONT_CARE
  } LDKRHILoadOp;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIStoreOp
  {
    LDK_RHI_STORE_OP_STORE = 0,
    LDK_RHI_STORE_OP_DONT_CARE
  } LDKRHIStoreOp;

  /** @group ldk.module.rhi */
  typedef enum LDKRHIIndexType
  {
    LDK_RHI_INDEX_TYPE_UINT16 = 0,
    LDK_RHI_INDEX_TYPE_UINT32
  } LDKRHIIndexType;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIColor
  {
    float r;
    float g;
    float b;
    float a;
  } LDKRHIColor;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIViewport
  {
    float x;
    float y;
    float width;
    float height;
    float min_depth;
    float max_depth;
  } LDKRHIViewport;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIRect
  {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
  } LDKRHIRect;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIBufferDesc
  {
    uint32_t size;
    uint32_t usage;
    LDKRHIMemoryUsage memory_usage;
    const void* initial_data;
    LDKRHIBufferStatsClass stats_class;
  } LDKRHIBufferDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHITextureDesc
  {
    LDKRHITextureType type;
    LDKRHIFormat format;
    uint32_t width;
    uint32_t height;
    uint32_t depth;
    uint32_t mip_count;
    uint32_t layer_count;
    uint32_t usage;
    const void* initial_data;
    uint32_t initial_data_size;
    LDKRHITextureSwizzle swizzle_r;
    LDKRHITextureSwizzle swizzle_g;
    LDKRHITextureSwizzle swizzle_b;
    LDKRHITextureSwizzle swizzle_a;
  } LDKRHITextureDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHISamplerDesc
  {
    LDKRHIFilter min_filter;
    LDKRHIFilter mag_filter;
    LDKRHIFilter mip_filter;
    LDKRHIWrap wrap_u;
    LDKRHIWrap wrap_v;
    LDKRHIWrap wrap_w;
    /* Zero or one disables anisotropic filtering. */
    uint32_t anisotropy;
  } LDKRHISamplerDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIShaderModuleDesc
  {
    uint32_t stage;
    LDKRHIShaderCodeFormat code_format;
    const void* code;
    uint32_t code_size;
    const char* entry_point;
  } LDKRHIShaderModuleDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIBlendState
  {
    bool enabled;
    LDKRHIBlendFactor src_color_factor;
    LDKRHIBlendFactor dst_color_factor;
    LDKRHIBlendOp color_op;
    LDKRHIBlendFactor src_alpha_factor;
    LDKRHIBlendFactor dst_alpha_factor;
    LDKRHIBlendOp alpha_op;
    uint32_t color_write_mask;
  } LDKRHIBlendState;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIDepthState
  {
    bool test_enabled;
    bool write_enabled;
    LDKRHICompareOp compare_op;
  } LDKRHIDepthState;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIRasterState
  {
    LDKRHICullMode cull_mode;
    LDKRHIPolygonMode polygon_mode;
    LDKRHIFrontFace front_face;
    bool scissor_enabled;
    // Positive bias moves depth away from the light for LESS/LESS_EQUAL.
    bool depth_bias_enabled;
    float depth_bias_slope_factor;
    float depth_bias_constant_factor;
  } LDKRHIRasterState;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIVertexAttributeDesc
  {
    uint32_t location;
    LDKRHIVertexFormat format;
    uint32_t offset;
  } LDKRHIVertexAttributeDesc;

/** @group ldk.module.rhi */
#define LDK_RHI_VERTEX_ATTRIBUTE_MAX 16
/** @group ldk.module.rhi */
#define LDK_RHI_VERTEX_BUFFER_LAYOUT_MAX 8
/** @group ldk.module.rhi */
#define LDK_RHI_COLOR_ATTACHMENT_MAX 8
/** @group ldk.module.rhi */
#define LDK_RHI_BINDING_MAX 16

  /** @group ldk.module.rhi */
  typedef struct LDKRHIVertexBufferLayoutDesc
  {
    uint32_t stride;
    uint32_t attribute_count;
    LDKRHIVertexAttributeDesc attributes[LDK_RHI_VERTEX_ATTRIBUTE_MAX];
    LDKRHIVertexInputRate input_rate;
  } LDKRHIVertexBufferLayoutDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIBindingLayoutEntry
  {
    uint32_t slot;
    LDKRHIBindingType type;
    uint32_t stages;
  } LDKRHIBindingLayoutEntry;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIBindingsLayoutDesc
  {
    uint32_t entry_count;
    LDKRHIBindingLayoutEntry entries[LDK_RHI_BINDING_MAX];
  } LDKRHIBindingsLayoutDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIPipelineDesc
  {
    LDKRHIShaderModule vertex_shader_module;
    LDKRHIShaderModule fragment_shader_module;
    LDKRHIBindingsLayout bindings_layout;
    LDKRHIPrimitiveTopology topology;
    LDKRHIBlendState blend_state;
    LDKRHIDepthState depth_state;
    LDKRHIRasterState raster_state;
    LDKRHIVertexBufferLayoutDesc vertex_layout;
    uint32_t vertex_buffer_layout_count;
    LDKRHIVertexBufferLayoutDesc vertex_buffer_layouts[LDK_RHI_VERTEX_BUFFER_LAYOUT_MAX];
    uint32_t color_attachment_count;
    LDKRHIFormat color_formats[LDK_RHI_COLOR_ATTACHMENT_MAX];
    LDKRHIFormat depth_format;
  } LDKRHIPipelineDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIBindingDesc
  {
    uint32_t slot;
    LDKRHIBuffer buffer;
    uint32_t buffer_offset;
    uint32_t buffer_size;
    LDKRHITexture texture;
    LDKRHISampler sampler;
  } LDKRHIBindingDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIBindingsDesc
  {
    LDKRHIBindingsLayout layout;
    uint32_t binding_count;
    LDKRHIBindingDesc bindings[LDK_RHI_BINDING_MAX];
  } LDKRHIBindingsDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIPassColorAttachmentDesc
  {
    LDKRHITexture texture;
    uint32_t mip_level;
    uint32_t layer;
    LDKRHILoadOp load_op;
    LDKRHIStoreOp store_op;
    LDKRHIColor clear_color;
  } LDKRHIPassColorAttachmentDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIPassDepthAttachmentDesc
  {
    bool valid;
    LDKRHITexture texture;
    uint32_t mip_level;
    uint32_t layer;
    LDKRHILoadOp depth_load_op;
    LDKRHIStoreOp depth_store_op;
    float clear_depth;
    uint32_t clear_stencil;
  } LDKRHIPassDepthAttachmentDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIPassDesc
  {
    uint32_t color_attachment_count;
    LDKRHIPassColorAttachmentDesc color_attachments[LDK_RHI_COLOR_ATTACHMENT_MAX];
    LDKRHIPassDepthAttachmentDesc depth_attachment;
    bool has_viewport;
    LDKRHIViewport viewport;
    bool has_scissor;
    LDKRHIRect scissor;
  } LDKRHIPassDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIContextDesc
  {
    LDKRHIBackendType backend_type;
    void* backend_api;
    void* backend_user_data;
  } LDKRHIContextDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIDrawIndexedDesc
  {
    uint32_t index_count;
    uint32_t first_index;
    int32_t vertex_offset;
  } LDKRHIDrawIndexedDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIDrawIndexedInstancedDesc
  {
    uint32_t index_count;
    uint32_t instance_count;
    uint32_t first_index;
    int32_t vertex_offset;
    uint32_t first_instance;
  } LDKRHIDrawIndexedInstancedDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIDrawDesc
  {
    uint32_t vertex_count;
    uint32_t first_vertex;
  } LDKRHIDrawDesc;

  /** Per-frame backend resource activity, useful for spotting resource churn.
   * @group ldk.module.rhi
   */
  typedef struct LDKRHIFrameStats
  {
    uint32_t buffer_create_count;
    uint32_t buffer_destroy_count;
    uint32_t buffer_update_count;
    uint64_t buffer_update_bytes;

    uint32_t uniform_buffer_update_count;
    uint64_t uniform_buffer_update_bytes;
    uint32_t vertex_buffer_update_count;
    uint64_t vertex_buffer_update_bytes;
    uint32_t index_buffer_update_count;
    uint64_t index_buffer_update_bytes;
    uint32_t instance_buffer_update_count;
    uint64_t instance_buffer_update_bytes;
    uint32_t other_buffer_update_count;
    uint64_t other_buffer_update_bytes;

    uint32_t texture_create_count;
    uint32_t texture_destroy_count;
    uint32_t framebuffer_create_count;
    uint32_t framebuffer_destroy_count;
  } LDKRHIFrameStats;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIDrawInstancedDesc
  {
    uint32_t vertex_count;
    uint32_t instance_count;
    uint32_t first_vertex;
    uint32_t first_instance;
  } LDKRHIDrawInstancedDesc;

  /** @group ldk.module.rhi */
  typedef struct LDKRHIFunctions
  {
    void (*shutdown)(void* backend_user_data);

    LDKRHIBuffer (*buffer_create)(void* backend_user_data, const LDKRHIBufferDesc* desc);
    void (*buffer_destroy)(void* backend_user_data, LDKRHIBuffer buffer);
    bool (*buffer_update)(void* backend_user_data, LDKRHIBuffer buffer, uint32_t offset, uint32_t size, const void* data);

    LDKRHITexture (*texture_create)(void* backend_user_data, const LDKRHITextureDesc* desc);
    void (*texture_destroy)(void* backend_user_data, LDKRHITexture texture);
    bool (*texture_update)(void* backend_user_data, LDKRHITexture texture, uint32_t mip_level, uint32_t layer, const void* data, uint32_t size);
    bool (*texture_update_region)(void* backend_user_data,
        LDKRHITexture texture, uint32_t x, uint32_t y,
        uint32_t width, uint32_t height, const void *data, uint32_t size);

    LDKRHISampler (*create_sampler)(void* backend_user_data, const LDKRHISamplerDesc* desc);
    void (*destroy_sampler)(void* backend_user_data, LDKRHISampler sampler);

    LDKRHIShaderModule (*shader_module_create)(void* backend_user_data, const LDKRHIShaderModuleDesc* desc);
    void (*shader_module_destroy)(void* backend_user_data, LDKRHIShaderModule shader_module);

    LDKRHIBindingsLayout (*bindings_layout_create)(void* backend_user_data, const LDKRHIBindingsLayoutDesc* desc);
    void (*bindings_layout_destroy)(void* backend_user_data, LDKRHIBindingsLayout bindings_layout);

    LDKRHIPipeline (*pipeline_create)(void* backend_user_data, const LDKRHIPipelineDesc* desc);
    void (*pipeline_destroy)(void* backend_user_data, LDKRHIPipeline pipeline);

    LDKRHIBindings (*bindings_create)(void* backend_user_data, const LDKRHIBindingsDesc* desc);
    void (*bindings_destroy)(void* backend_user_data, LDKRHIBindings bindings);

    void (*frame_begin)(void* backend_user_data);
    void (*frame_end)(void* backend_user_data);
    LDKRHIFrameStats (*frame_stats_get)(void* backend_user_data);

    void (*pass_begin)(void* backend_user_data, const LDKRHIPassDesc* desc);
    void (*pass_end)(void* backend_user_data);

    void (*pipeline_bind)(void* backend_user_data, LDKRHIPipeline pipeline);
    void (*bindings_bind)(void* backend_user_data, LDKRHIBindings bindings);
    void (*vertex_buffer_bind)(void* backend_user_data, LDKRHIBuffer buffer, uint32_t offset);
    void (*vertex_buffer_bind_at)(void* backend_user_data, uint32_t slot, LDKRHIBuffer buffer, uint32_t offset);
    void (*index_buffer_bind)(void* backend_user_data, LDKRHIBuffer buffer, uint32_t offset, LDKRHIIndexType index_type);

    void (*viewport_set)(void* backend_user_data, const LDKRHIViewport* viewport);
    void (*scissor_set)(void* backend_user_data, const LDKRHIRect* scissor);
    void (*line_width_set)(void* backend_user_data, float line_width);

    void (*draw)(void* backend_user_data, const LDKRHIDrawDesc* desc);
    void (*draw_instanced)(void* backend_user_data, const LDKRHIDrawInstancedDesc* desc);
    void (*draw_indexed)(void* backend_user_data, const LDKRHIDrawIndexedDesc* desc);
    void (*draw_indexed_instanced)(void* backend_user_data, const LDKRHIDrawIndexedInstancedDesc* desc);
    /* Synchronous readback of a complete 2D color texture into RGBA8.
     * Rows use the backend's native texture orientation. */
    bool (*texture_read_rgba8)(void* backend_user_data, LDKRHITexture texture,
        uint32_t width, uint32_t height, void* data, uint64_t size);
  } LDKRHIFunctions;

  /** @group ldk.module.rhi */
  struct LDKRHIContext
  {
    LDKRHIBackendType backend_type;
    void* backend_user_data;
    LDKRHIFunctions functions;
    uint64_t frame_index;
    void* deferred_deletes;
    uint32_t deferred_delete_count;
    uint32_t deferred_delete_capacity;
    bool frame_active;
    bool pass_active;
    LDKRHIPipeline bound_pipeline;
    LDKRHIBindings bound_bindings;
    LDKRHIBuffer bound_vertex_buffer;
    LDKRHIBuffer bound_vertex_buffers[LDK_RHI_VERTEX_BUFFER_LAYOUT_MAX];
    LDKRHIBuffer bound_index_buffer;
  };

  /**
   * @brief Initializes a buffer descriptor with default values.
   * @param desc Pointer to the descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_buffer_desc_defaults(LDKRHIBufferDesc* desc);

  /**
   * @brief Initializes a texture descriptor with default values.
   * @param desc Pointer to the descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_texture_desc_defaults(LDKRHITextureDesc* desc);

  /**
   * @brief Initializes a sampler descriptor with default values.
   * @param desc Pointer to the descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_sampler_desc_defaults(LDKRHISamplerDesc* desc);

  /**
   * @brief Initializes a shader module descriptor with default values.
   * @param desc Pointer to the descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_shader_module_desc_defaults(LDKRHIShaderModuleDesc* desc);

  /**
   * @brief Initializes a blend state with default values.
   * @param state Pointer to the state to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_blend_state_defaults(LDKRHIBlendState* state);

  /**
   * @brief Initializes a depth state with default values.
   * @param state Pointer to the state to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_depth_state_defaults(LDKRHIDepthState* state);

  /**
   * @brief Initializes a raster state with default values.
   * @param state Pointer to the state to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_raster_state_defaults(LDKRHIRasterState* state);

  /**
   * @brief Initializes a pipeline descriptor with default values.
   * @param desc Pointer to the descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_pipeline_desc_defaults(LDKRHIPipelineDesc* desc);

  /**
   * @brief Initializes a bindings layout descriptor with default values.
   * @param desc Pointer to the descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_bindings_layout_desc_defaults(LDKRHIBindingsLayoutDesc* desc);

  /**
   * @brief Initializes a bindings descriptor with default values.
   * @param desc Pointer to the descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_bindings_desc_defaults(LDKRHIBindingsDesc* desc);

  /**
   * @brief Initializes a pass descriptor with default values.
   * @param desc Pointer to the descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_pass_desc_defaults(LDKRHIPassDesc* desc);

  /**
   * @brief Initializes the RHI context.
   * @param context Pointer to the context to initialize.
   * @param desc Initialization descriptor.
   * @param functions Backend function table.
   * @return true if initialization succeeded, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_initialize(LDKRHIContext* context, const LDKRHIContextDesc* desc, const LDKRHIFunctions* functions);

  /**
   * @brief Terminates the RHI context.
   * @param context Pointer to the context to terminate.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_terminate(LDKRHIContext* context);

  /**
   * @brief Checks if a buffer handle is valid.
   * @param buffer Buffer handle.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_buffer(LDKRHIBuffer buffer);

  /**
   * @brief Checks if a texture handle is valid.
   * @param texture Texture handle.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_texture(LDKRHITexture texture);

  /**
   * @brief Checks if a sampler handle is valid.
   * @param sampler Sampler handle.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_sampler(LDKRHISampler sampler);

  /**
   * @brief Checks if a shader module handle is valid.
   * @param shader_module Shader module handle.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_shader_module(LDKRHIShaderModule shader_module);

  /**
   * @brief Checks if a bindings layout handle is valid.
   * @param bindings_layout Bindings layout handle.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_bindings_layout(LDKRHIBindingsLayout bindings_layout);

  /**
   * @brief Checks if a pipeline handle is valid.
   * @param pipeline Pipeline handle.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_pipeline(LDKRHIPipeline pipeline);

  /**
   * @brief Checks if a bindings handle is valid.
   * @param bindings Bindings handle.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_bindings(LDKRHIBindings bindings);

  /**
   * @brief Validates a buffer descriptor.
   * @param desc Descriptor to validate.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_buffer_desc(const LDKRHIBufferDesc* desc);

  /**
   * @brief Validates a texture descriptor.
   * @param desc Descriptor to validate.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_texture_desc(const LDKRHITextureDesc* desc);

  /**
   * @brief Validates a sampler descriptor.
   * @param desc Descriptor to validate.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_sampler_desc(const LDKRHISamplerDesc* desc);

  /**
   * @brief Validates a shader module descriptor.
   * @param desc Descriptor to validate.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_shader_module_desc(const LDKRHIShaderModuleDesc* desc);

  /**
   * @brief Validates a bindings layout descriptor.
   * @param desc Descriptor to validate.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_bindings_layout_desc(const LDKRHIBindingsLayoutDesc* desc);

  /**
   * @brief Validates a pipeline descriptor.
   * @param desc Descriptor to validate.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_pipeline_desc(const LDKRHIPipelineDesc* desc);

  /**
   * @brief Validates a bindings descriptor.
   * @param desc Descriptor to validate.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_bindings_desc(const LDKRHIBindingsDesc* desc);

  /**
   * @brief Validates a pass descriptor.
   * @param desc Descriptor to validate.
   * @return true if valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_pass_desc(const LDKRHIPassDesc* desc);

  /**
   * @brief Creates a GPU buffer.
   * @param context RHI context.
   * @param desc Buffer descriptor.
   * @return A valid buffer handle on success, or an invalid handle on failure.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHIBuffer ldk_rhi_buffer_create(LDKRHIContext* context, const LDKRHIBufferDesc* desc);

  /**
   * @brief Destroys a GPU buffer.
   * @param context RHI context.
   * @param buffer Buffer handle.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_buffer_destroy(LDKRHIContext* context, LDKRHIBuffer buffer);

  /**
   * @brief Updates a region of a buffer.
   * @param context RHI context.
   * @param buffer Buffer handle.
   * @param offset Byte offset within the buffer.
   * @param size Size in bytes.
   * @param data Pointer to source data.
   * @return true if the update succeeded, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_buffer_update(LDKRHIContext* context, LDKRHIBuffer buffer, uint32_t offset,
      uint32_t size, const void* data);

  /**
   * @brief Creates a GPU texture.
   * @param context RHI context.
   * @param desc Texture descriptor.
   * @return A valid texture handle on success, or an invalid handle on failure.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHITexture ldk_rhi_texture_create(LDKRHIContext* context, const LDKRHITextureDesc* desc);

  /**
   * @brief Destroys a GPU texture.
   * @param context RHI context.
   * @param texture Texture handle.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_texture_destroy(LDKRHIContext* context, LDKRHITexture texture);

  /**
   * @brief Updates a texture subresource.
   * @param context RHI context.
   * @param texture Texture handle.
   * @param mip_level Mip level to update.
   * @param layer Array layer to update.
   * @param data Pointer to source data.
   * @param size Size in bytes.
   * @return true if the update succeeded, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_texture_update(LDKRHIContext* context, LDKRHITexture texture, uint32_t mip_level,
      uint32_t layer, const void* data, uint32_t size);
  LDK_API bool ldk_rhi_texture_update_region(LDKRHIContext *context,
      LDKRHITexture texture, uint32_t x, uint32_t y,
      uint32_t width, uint32_t height, const void *data, uint32_t size);
  /** Synchronously read a complete 2D RGBA8 color texture outside a render pass. */
  LDK_API bool ldk_rhi_texture_read_rgba8(LDKRHIContext* context,
      LDKRHITexture texture, uint32_t width, uint32_t height,
      void* data, uint64_t size);

  /**
   * @brief Creates a sampler object.
   * @param context RHI context.
   * @param desc Sampler descriptor.
   *
   * @return A valid sampler handle on success, or an invalid handle on failure.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHISampler ldk_rhi_create_sampler(LDKRHIContext* context, const LDKRHISamplerDesc* desc);

  /**
   * @brief Destroys a sampler object.
   * @param context RHI context.
   * @param sampler Sampler handle.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_sampler_destroy(LDKRHIContext* context, LDKRHISampler sampler);

  /**
   * @brief Creates a shader module.
   * @param context RHI context.
   * @param desc Shader module descriptor.
   *
   * @return A valid shader module handle on success, or an invalid handle on failure.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHIShaderModule ldk_rhi_shader_module_create(LDKRHIContext* context, const LDKRHIShaderModuleDesc* desc);

  /**
   * @brief Destroys a shader module.
   * @param context RHI context.
   * @param shader_module Shader module handle.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_shader_module_destroy(LDKRHIContext* context, LDKRHIShaderModule shader_module);

  /**
   * @brief Creates a bindings layout.
   * @param context RHI context.
   * @param desc Layout descriptor.
   * @return A valid layout handle on success, or an invalid handle on failure.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHIBindingsLayout ldk_rhi_bindings_layout_create(LDKRHIContext* context,
      const LDKRHIBindingsLayoutDesc* desc);

  /**
   * @brief Destroys a bindings layout.
   * @param context RHI context.
   * @param bindings_layout Layout handle.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_bindings_layout_destroy(LDKRHIContext* context, LDKRHIBindingsLayout bindings_layout);

  /**
   * @brief Creates a pipeline.
   * @param context RHI context.
   * @param desc Pipeline descriptor.
   * @return A valid pipeline handle on success, or an invalid handle on failure.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHIPipeline ldk_rhi_pipeline_create(LDKRHIContext* context, const LDKRHIPipelineDesc* desc);

  /**
   * @brief Destroys a pipeline.
   * @param context RHI context.
   * @param pipeline Pipeline handle.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_pipeline_destroy(LDKRHIContext* context, LDKRHIPipeline pipeline);

  /**
   * @brief Creates a bindings object.
   * @param context RHI context.
   * @param desc Bindings descriptor.
   * @return A valid bindings handle on success, or an invalid handle on failure.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHIBindings ldk_rhi_bindings_create(LDKRHIContext* context, const LDKRHIBindingsDesc* desc);

  /**
   * @brief Destroys a bindings object.
   * @param context RHI context.
   * @param bindings Bindings handle.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_bindings_destroy(LDKRHIContext* context, LDKRHIBindings bindings);

  /**
   * @brief Begins a new frame.
   * @param context RHI context.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_frame_begin(LDKRHIContext* context);

  /**
   * @brief Ends the current frame.
   * @param context RHI context.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_frame_end(LDKRHIContext* context);

  /**
   * @brief Returns backend resource activity for the last completed RHI frame.
   * @param context RHI context.
   * @return Per-frame resource creation, destruction and upload counters.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHIFrameStats ldk_rhi_last_frame_stats_get(const LDKRHIContext* context);

  /**
   * @brief Begins a rendering pass.
   * @param context RHI context.
   * @param desc Pass descriptor.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_pass_begin(LDKRHIContext* context, const LDKRHIPassDesc* desc);

  /**
   * @brief Ends the current rendering pass.
   * @param context RHI context.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_pass_end(LDKRHIContext* context);

  /**
   * @brief Binds a pipeline.
   * @param context RHI context.
   * @param pipeline Pipeline handle.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_pipeline_bind(LDKRHIContext* context, LDKRHIPipeline pipeline);

  /**
   * @brief Binds resource bindings.
   * @param context RHI context.
   * @param bindings Bindings handle.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_bindings_bind(LDKRHIContext* context, LDKRHIBindings bindings);

  /**
   * @brief Binds a vertex buffer.
   * @param context RHI context.
   * @param buffer Buffer handle.
   * @param offset Byte offset.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_vertex_buffer_bind(LDKRHIContext* context, LDKRHIBuffer buffer, uint32_t offset);

  /**
   * @brief Binds a vertex buffer to a specific vertex buffer slot.
   * @param context RHI context.
   * @param slot Vertex buffer slot.
   * @param buffer Buffer handle.
   * @param offset Byte offset.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_vertex_buffer_bind_at(LDKRHIContext* context, uint32_t slot, LDKRHIBuffer buffer, uint32_t offset);

  /**
   * @brief Binds an index buffer.
   * @param context RHI context.
   * @param buffer Buffer handle.
   * @param offset Byte offset.
   * @param index_type Index type.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_index_buffer_bind(LDKRHIContext* context,
      LDKRHIBuffer buffer, uint32_t offset, LDKRHIIndexType index_type);

  /**
   * @brief Sets the viewport.
   * @param context RHI context.
   * @param viewport Viewport definition.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_viewport_set(LDKRHIContext* context, const LDKRHIViewport* viewport);

  /**
   * @brief Sets the scissor rectangle.
   * @param context RHI context.
   * @param scissor Rectangle definition.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_scissor_set(LDKRHIContext* context, const LDKRHIRect* scissor);

  /**
   * @brief Sets rasterized line width dynamically.
   * @param context RHI context.
   * @param line_width Requested line width in pixels. Backends may clamp it to
   * their supported range.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_line_width_set(
      LDKRHIContext* context, float line_width);

  /**
   * @brief Issues a non-indexed draw call.
   * @param context RHI context.
   * @param desc Draw descriptor.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_draw(LDKRHIContext* context, const LDKRHIDrawDesc* desc);

  /**
   * @brief Issues an instanced draw call.
   * @param context RHI context.
   * @param desc Draw descriptor.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_draw_instanced(LDKRHIContext* context, const LDKRHIDrawInstancedDesc* desc);

  /**
   * @brief Issues an indexed draw call.
   * @param context RHI context.
   * @param desc Draw descriptor.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_draw_indexed(LDKRHIContext* context, const LDKRHIDrawIndexedDesc* desc);

  /**
   * @brief Issues an indexed instanced draw call.
   * @param context RHI context.
   * @param desc Draw descriptor.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_draw_indexed_instanced(LDKRHIContext* context, const LDKRHIDrawIndexedInstancedDesc* desc);

  /**
   * @brief Fills a buffer descriptor with safe default values.
   *
   * @param desc Pointer to the buffer descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_buffer_desc_defaults(LDKRHIBufferDesc* desc);

  /**
   * @brief Fills a texture descriptor with safe default values.
   *
   * @param desc Pointer to the texture descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_texture_desc_defaults(LDKRHITextureDesc* desc);

  /**
   * @brief Fills a sampler descriptor with default filtering and wrapping state.
   *
   * @param desc Pointer to the sampler descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_sampler_desc_defaults(LDKRHISamplerDesc* desc);

  /**
   * @brief Fills a blend state with default disabled blending.
   *
   * @param state Pointer to the blend state to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_blend_state_defaults(LDKRHIBlendState* state);

  /**
   * @brief Fills a depth state with default depth testing configuration.
   *
   * @param state Pointer to the depth state to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_depth_state_defaults(LDKRHIDepthState* state);

  /**
   * @brief Fills a raster state with default culling, front-face, and scissor configuration.
   *
   * @param state Pointer to the raster state to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_raster_state_defaults(LDKRHIRasterState* state);

  /**
   * @brief Fills a pipeline descriptor with safe default values.
   *
   * @param desc Pointer to the pipeline descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_pipeline_desc_defaults(LDKRHIPipelineDesc* desc);

  /**
   * @brief Fills a bindings descriptor with no bindings.
   *
   * @param desc Pointer to the bindings descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_bindings_desc_defaults(LDKRHIBindingsDesc* desc);

  /**
   * @brief Fills a pass descriptor with no attachments and no dynamic viewport or scissor.
   *
   * @param desc Pointer to the pass descriptor to initialize.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_pass_desc_defaults(LDKRHIPassDesc* desc);

  /**
   * @brief Initializes an RHI context using the supplied backend functions.
   *
   * @param context Pointer to the context to initialize.
   * @param desc Pointer to the context initialization descriptor.
   * @param functions Pointer to the backend function table.
   *
   * @return true if the context was initialized successfully, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_initialize(LDKRHIContext* context,
      const LDKRHIContextDesc* desc, const LDKRHIFunctions* functions);

  /**
   * @brief Terminates an RHI context and calls backend shutdown if present.
   *
   * @param context Pointer to the context to terminate.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_terminate(LDKRHIContext* context);

  /**
   * @brief Checks whether a buffer handle is valid.
   *
   * @param buffer Buffer handle to check.
   *
   * @return true if the handle is not invalid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_buffer(LDKRHIBuffer buffer);

  /**
   * @brief Checks whether a texture handle is valid.
   *
   * @param texture Texture handle to check.
   *
   * @return true if the handle is not invalid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_texture(LDKRHITexture texture);

  /**
   * @brief Checks whether a sampler handle is valid.
   *
   * @param sampler Sampler handle to check.
   *
   * @return true if the handle is not invalid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_sampler(LDKRHISampler sampler);

  /**
   * @brief Checks whether a pipeline handle is valid.
   *
   * @param pipeline Pipeline handle to check.
   *
   * @return true if the handle is not invalid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_pipeline(LDKRHIPipeline pipeline);

  /**
   * @brief Checks whether a bindings handle is valid.
   *
   * @param bindings Bindings handle to check.
   *
   * @return true if the handle is not invalid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_bindings(LDKRHIBindings bindings);

  /**
   * @brief Validates a buffer descriptor before buffer creation.
   *
   * @param desc Pointer to the buffer descriptor to validate.
   *
   * @return true if the descriptor is valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_buffer_desc(const LDKRHIBufferDesc* desc);

  /**
   * @brief Validates a texture descriptor before texture creation.
   *
   * @param desc Pointer to the texture descriptor to validate.
   *
   * @return true if the descriptor is valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_texture_desc(const LDKRHITextureDesc* desc);

  /**
   * @brief Validates a sampler descriptor before sampler creation.
   *
   * @param desc Pointer to the sampler descriptor to validate.
   *
   * @return true if the descriptor is valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_sampler_desc(const LDKRHISamplerDesc* desc);

  /**
   * @brief Validates a pipeline descriptor before pipeline creation.
   *
   * @param desc Pointer to the pipeline descriptor to validate.
   *
   * @return true if the descriptor is valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_pipeline_desc(const LDKRHIPipelineDesc* desc);

  /**
   * @brief Validates a bindings descriptor before bindings creation.
   *
   * @param desc Pointer to the bindings descriptor to validate.
   *
   * @return true if the descriptor is valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_bindings_desc(const LDKRHIBindingsDesc* desc);

  /**
   * @brief Validates a pass descriptor before beginning a pass.
   *
   * @param desc Pointer to the pass descriptor to validate.
   *
   * @return true if the descriptor is valid, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_is_valid_pass_desc(const LDKRHIPassDesc* desc);

  /**
   * @brief Creates a GPU buffer using the active backend.
   *
   * @param context RHI context.
   * @param desc Pointer to the buffer descriptor.
   *
   * @return A valid buffer handle on success, or LDK_RHI_BUFFER_INVALID on failure.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHIBuffer ldk_rhi_buffer_create(LDKRHIContext* context, const LDKRHIBufferDesc* desc);

  /**
   * @brief Destroys a GPU buffer.
   *
   * Passing an invalid handle has no effect.
   *
   * @param context RHI context.
   * @param buffer Buffer handle to destroy.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_buffer_destroy(LDKRHIContext* context, LDKRHIBuffer buffer);

  /**
   * @brief Updates a byte range inside an existing buffer.
   *
   * @param context RHI context.
   * @param buffer Buffer handle to update.
   * @param offset Byte offset inside the buffer.
   * @param size Number of bytes to upload.
   * @param data Pointer to the source data.
   *
   * @return true if the buffer update succeeded, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_buffer_update(LDKRHIContext* context, LDKRHIBuffer buffer,
      uint32_t offset, uint32_t size, const void* data);

  /**
   * @brief Creates a GPU texture using the active backend.
   *
   * @param context RHI context.
   * @param desc Pointer to the texture descriptor.
   *
   * @return A valid texture handle on success, or LDK_RHI_TEXTURE_INVALID on failure.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHITexture ldk_rhi_texture_create(LDKRHIContext* context, const LDKRHITextureDesc* desc);

  /**
   * @brief Destroys a GPU texture.
   *
   * Passing an invalid handle has no effect.
   *
   * @param context RHI context.
   * @param texture Texture handle to destroy.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_texture_destroy(LDKRHIContext* context, LDKRHITexture texture);

  /**
   * @brief Updates texture data for a mip level and layer.
   *
   * @param context RHI context.
   * @param texture Texture handle to update.
   * @param mip_level Mip level to update.
   * @param layer Array layer, cube face, or texture layer to update.
   * @param data Pointer to the source texel data.
   * @param size Size of the source data in bytes.
   *
   * @return true if the texture update succeeded, false otherwise.
   * @group ldk.module.rhi
   */
  LDK_API bool ldk_rhi_texture_update(LDKRHIContext* context, LDKRHITexture texture,
      uint32_t mip_level, uint32_t layer, const void* data, uint32_t size);
  LDK_API bool ldk_rhi_texture_update_region(LDKRHIContext *context,
      LDKRHITexture texture, uint32_t x, uint32_t y,
      uint32_t width, uint32_t height, const void *data, uint32_t size);
  /** Synchronously read a complete 2D RGBA8 color texture outside a render pass. */
  LDK_API bool ldk_rhi_texture_read_rgba8(LDKRHIContext* context,
      LDKRHITexture texture, uint32_t width, uint32_t height,
      void* data, uint64_t size);

  /**
   * @brief Creates a sampler object from filtering and wrapping state.
   *
   * @param context RHI context.
   * @param desc Pointer to the sampler descriptor.
   *
   * @return A valid sampler handle on success, or LDK_RHI_SAMPLER_INVALID on failure.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHISampler ldk_rhi_sampler_create(LDKRHIContext* context, const LDKRHISamplerDesc* desc);

  /**
   * @brief Destroys a sampler object.
   *
   * Passing an invalid handle has no effect.
   *
   * @param context RHI context.
   * @param sampler Sampler handle to destroy.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_sampler_destroy(LDKRHIContext* context, LDKRHISampler sampler);

  /**
   * @brief Creates an immutable graphics pipeline.
   *
   * @param context RHI context.
   * @param desc Pointer to the pipeline descriptor.
   *
   * @return A valid pipeline handle on success, or LDK_RHI_PIPELINE_INVALID on failure.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHIPipeline ldk_rhi_pipeline_create(LDKRHIContext* context, const LDKRHIPipelineDesc* desc);

  /**
   * @brief Destroys a graphics pipeline.
   *
   * Passing an invalid handle has no effect.
   *
   * @param context RHI context.
   * @param pipeline Pipeline handle to destroy.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_pipeline_destroy(LDKRHIContext* context, LDKRHIPipeline pipeline);

  /**
   * @brief Creates a bindings object from buffer, texture, and sampler bindings.
   *
   * @param context RHI context.
   * @param desc Pointer to the bindings descriptor.
   *
   * @return A valid bindings handle on success, or LDK_RHI_BINDINGS_INVALID on failure.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHIBindings ldk_rhi_bindings_create(LDKRHIContext* context, const LDKRHIBindingsDesc* desc);

  /**
   * @brief Destroys a bindings object.
   *
   * Passing an invalid handle has no effect.
   *
   * @param context RHI context.
   * @param bindings Bindings handle to destroy.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_bindings_destroy(LDKRHIContext* context, LDKRHIBindings bindings);

  /**
   * @brief Begins a rendering frame.
   *
   * @param context RHI context.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_frame_begin(LDKRHIContext* context);

  /**
   * @brief Ends the current rendering frame.
   *
   * @param context RHI context.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_frame_end(LDKRHIContext* context);

  /**
   * @brief Returns backend resource activity for the last completed RHI frame.
   *
   * @param context RHI context.
   * @return Per-frame resource creation, destruction and upload counters.
   * @group ldk.module.rhi
   */
  LDK_API LDKRHIFrameStats ldk_rhi_last_frame_stats_get(const LDKRHIContext* context);

  /**
   * @brief Begins a render pass using the supplied pass descriptor.
   *
   * @param context RHI context.
   * @param desc Pointer to the pass descriptor.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_pass_begin(LDKRHIContext* context, const LDKRHIPassDesc* desc);

  /**
   * @brief Ends the current render pass.
   *
   * @param context RHI context.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_pass_end(LDKRHIContext* context);

  /**
   * @brief Binds a graphics pipeline for subsequent draw calls.
   *
   * @param context RHI context.
   * @param pipeline Pipeline handle to bind.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_pipeline_bind(LDKRHIContext* context, LDKRHIPipeline pipeline);

  /**
   * @brief Binds a resource bindings object for subsequent draw calls.
   *
   * @param context RHI context.
   * @param bindings Bindings handle to bind.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_bindings_bind(LDKRHIContext* context, LDKRHIBindings bindings);

  /**
   * @brief Binds a vertex buffer and byte offset for subsequent draw calls.
   *
   * @param context RHI context.
   * @param buffer Vertex buffer handle.
   * @param offset Byte offset inside the vertex buffer.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_vertex_buffer_bind(LDKRHIContext* context, LDKRHIBuffer buffer, uint32_t offset);

  /**
   * @brief Binds a vertex buffer to a specific vertex buffer slot.
   *
   * @param context RHI context.
   * @param slot Vertex buffer slot.
   * @param buffer Vertex buffer handle.
   * @param offset Byte offset inside the vertex buffer.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_vertex_buffer_bind_at(LDKRHIContext* context, uint32_t slot, LDKRHIBuffer buffer, uint32_t offset);

  /**
   * @brief Binds an index buffer, byte offset, and index type for indexed draw calls.
   *
   * @param context RHI context.
   * @param buffer Index buffer handle.
   * @param offset Byte offset inside the index buffer.
   * @param index_type Type of indices stored in the buffer.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_index_buffer_bind(LDKRHIContext* context, LDKRHIBuffer buffer,
      uint32_t offset, LDKRHIIndexType index_type);

  /**
   * @brief Sets the active viewport dynamically.
   *
   * @param context RHI context.
   * @param viewport Pointer to the viewport to apply.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_viewport_set(LDKRHIContext* context, const LDKRHIViewport* viewport);

  /**
   * @brief Sets the active scissor rectangle dynamically.
   *
   * @param context RHI context.
   * @param scissor Pointer to the scissor rectangle to apply.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_scissor_set(LDKRHIContext* context, const LDKRHIRect* scissor);

  /**
   * @brief Sets rasterized line width dynamically.
   *
   * @param context RHI context.
   * @param line_width Requested line width in pixels. Backends may clamp it to
   * their supported range.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_line_width_set(
      LDKRHIContext* context, float line_width);

  /**
   * @brief Issues a non-indexed draw call.
   *
   * @param context RHI context.
   * @param desc Pointer to the draw descriptor.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_draw(LDKRHIContext* context, const LDKRHIDrawDesc* desc);

  /**
   * @brief Issues an instanced draw call.
   * @param context RHI context.
   * @param desc Draw descriptor.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_draw_instanced(LDKRHIContext* context, const LDKRHIDrawInstancedDesc* desc);

  /**
   * @brief Issues an indexed draw call.
   *
   * @param context RHI context.
   * @param desc Pointer to the indexed draw descriptor.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_draw_indexed(LDKRHIContext* context, const LDKRHIDrawIndexedDesc* desc);

  /**
   * @brief Issues an indexed instanced draw call.
   *
   * @param context RHI context.
   * @param desc Pointer to the indexed instanced draw descriptor.
   * @group ldk.module.rhi
   */
  LDK_API void ldk_rhi_draw_indexed_instanced(LDKRHIContext* context, const LDKRHIDrawIndexedInstancedDesc* desc);

#ifdef __cplusplus
}
#endif

#endif // LDK_RHI_H
