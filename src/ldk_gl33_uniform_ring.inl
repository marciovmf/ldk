/* Private GL 3.3 dynamic uniform storage. 0 = original, 1 = mapped ring,
 * 2 = same ring with synchronized subdata for driver comparisons. */
#ifndef LDK_GL33_UBO_RING
#define LDK_GL33_UBO_RING 1
#endif

#ifdef LDK_EDITOR
#define GL33_RING_COUNT(b, field) (++(b)->field)
#else
#define GL33_RING_COUNT(b, field) ((void)0)
#endif

/* GL_COPY_WRITE_BUFFER is bound by the caller. Preserve the original
 * storage contract for mixed-use buffers and buffers with initial data. */
static bool gl33_uniform_ring_allocate(LDKRHIGL33Backend* b,
    LDKRHIGL33BufferInfo* info, const LDKRHIBufferDesc* desc)
{
  const uint32_t budget = 128u * 1024u;
  uint32_t align = b->uniform_alignment;
  if (!LDK_GL33_UBO_RING || !align || align > budget / 2 ||
      desc->usage != (LDK_RHI_BUFFER_USAGE_UNIFORM | LDK_RHI_BUFFER_USAGE_TRANSFER_DST) ||
      desc->memory_usage != LDK_RHI_MEMORY_USAGE_CPU_TO_GPU ||
      desc->initial_data || !desc->size || desc->size > 16384u)
    return false;

  uint32_t stride = ((uint32_t)desc->size + align - 1) / align * align;
  uint32_t count = budget / stride;
  if (count > 256u) count = 256u;
  if (count < 2) return false;
  uint32_t capacity = stride * count;
  glBufferData(GL_COPY_WRITE_BUFFER, capacity, NULL, GL_STREAM_DRAW);
  GLint actual = 0;
  glGetBufferParameteriv(GL_COPY_WRITE_BUFFER, GL_BUFFER_SIZE, &actual);
  if (actual != (GLint)capacity) return false;

  info->logical_size = (uint32_t)desc->size;
  info->stride = stride;
  info->capacity = capacity;
  info->mapped_cycle = LDK_GL33_UBO_RING == 1 && glMapBufferRange && glUnmapBuffer;
  return true;
}

static void gl33_uniform_apply(uint32_t index, LDKRHIBuffer buffer,
    uint32_t offset, uint32_t size, const LDKRHIGL33BufferInfo* info)
{
  if (info && info->stride)
  {
    /* A zero size previously meant glBindBufferBase (whole logical UBO). */
    if (!size) { offset = 0; size = info->logical_size; }
    offset += info->base;
  }
  if (size)
    glBindBufferRange(GL_UNIFORM_BUFFER, index, buffer, offset, size);
  else
    glBindBufferBase(GL_UNIFORM_BUFFER, index, buffer);
}

static void gl33_uniform_bind(LDKRHIGL33Backend* b, uint32_t index,
    LDKRHIBuffer buffer, uint32_t offset, uint32_t size)
{
  if (index >= LDK_RHI_BINDING_MAX) return;
  GL33UniformSlot* slot = &b->uniforms[index];
  if (slot->known && slot->buffer == buffer &&
      slot->offset == offset && slot->size == size)
  {
    ++b->skipped_bindings;
    return;
  }
  const LDKRHIGL33BufferInfo* info = buffer < b->buffer_capacity
      ? &b->buffers[buffer] : NULL;
  if (info && info->stride && size &&
      (offset > info->logical_size || size > info->logical_size - offset))
    return;
  gl33_uniform_apply(index, buffer, offset, size, info);
  slot->buffer = buffer;
  slot->offset = offset;
  slot->size = size;
  slot->known = true;
}

static bool gl33_uniform_write(LDKRHIGL33Backend* b, LDKRHIBuffer buffer,
    LDKRHIGL33BufferInfo* info, uint32_t offset, uint32_t size, const void* data)
{
  if (!data || offset > info->logical_size || size > info->logical_size - offset)
    return false;
  if (size != info->logical_size)
  {
    /* Partial writes must retain untouched bytes and synchronize normally. */
    glBufferSubData(GL_COPY_WRITE_BUFFER, info->base + offset, size, data);
    return true;
  }

  /* Never rewind at frame boundaries. Every unsynchronized mapping uses
   * untouched bytes of this store. Orphan before reusing the first range. */
  uint32_t next = info->base + info->stride;
  if (next >= info->capacity)
  {
    glBufferData(GL_COPY_WRITE_BUFFER, info->capacity, NULL, GL_STREAM_DRAW);
    next = 0;
    GL33_RING_COUNT(b, ring_wraps);
  }
  bool uploaded = false;
  if (info->mapped_cycle)
  {
    void* dst = glMapBufferRange(GL_COPY_WRITE_BUFFER, next, size,
        GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT | GL_MAP_INVALIDATE_RANGE_BIT);
    if (dst)
    {
      memcpy(dst, data, size);
      uploaded = glUnmapBuffer(GL_COPY_WRITE_BUFFER) == GL_TRUE;
    }
    if (!uploaded)
    {
      info->mapped_cycle = false;
      GL33_RING_COUNT(b, ring_fallbacks);
    }
  }
  if (!uploaded)
    glBufferSubData(GL_COPY_WRITE_BUFFER, next, size, data);

  info->base = next;
  GL33_RING_COUNT(b, ring_writes);
  for (uint32_t i = 0; i < LDK_RHI_BINDING_MAX; ++i)
  {
    GL33UniformSlot* slot = &b->uniforms[i];
    if (slot->known && slot->buffer == buffer)
    {
      gl33_uniform_apply(i, buffer, slot->offset, slot->size, info);
      GL33_RING_COUNT(b, ring_rebinds);
    }
  }
  return true;
}
#undef GL33_RING_COUNT
