/* CPU wall time inside the GL backend, accumulated per frame across views.
 * No GL synchronization or profiler events inside the draw loop. */
#ifdef LDK_EDITOR
typedef struct GL33CPUCost
{
  u64 total, peak, calls;
} GL33CPUCost;

typedef struct GL33CPUPass
{
  GL33CPUCost upload, pipeline, bindings, layout, draw, fbo, clear;
  u64 markers, bytes;
} GL33CPUPass;

typedef struct GL33CPUFrame
{
  bool capture;
  GL33CPUPass shadow, opaque;
  GL33CPUPass* active;
} GL33CPUFrame;

static inline void gl33_cpu_stop(GL33CPUCost* cost, u64 start)
{
  u64 ticks = ldk_os_time_ticks_get() - start;
  cost->total += ticks;
  if (ticks > cost->peak) cost->peak = ticks;
  ++cost->calls;
}

#define GL33_CPU_START(b) \
  GL33CPUPass* const cpu_pass = (b)->cpu.active; \
  const u64 cpu_start = cpu_pass ? ldk_os_time_ticks_get() : 0
#define GL33_CPU_STOP(b, field) \
  do { if (cpu_pass) gl33_cpu_stop(&cpu_pass->field, cpu_start); } while (0)
#define GL33_CPU_BYTES(b, size) \
  do { if (cpu_pass) cpu_pass->bytes += (size); } while (0)

static void gl33_cpu_publish(const GL33CPUFrame* frame)
{
#define CPU_MS(ticks) ldk_os_time_ticks_interval_get_milliseconds(0, (ticks))
  LDK_PROFILE_COUNTER_SET("CPU Shadow upload ms", CPU_MS(frame->shadow.upload.total));
  LDK_PROFILE_COUNTER_SET("CPU Shadow peak upload ms", CPU_MS(frame->shadow.upload.peak));
  LDK_PROFILE_COUNTER_SET("CPU Shadow uploads", frame->shadow.upload.calls);
  LDK_PROFILE_COUNTER_SET("CPU Shadow bytes", frame->shadow.bytes);
  LDK_PROFILE_COUNTER_SET("CPU Shadow pipeline ms", CPU_MS(frame->shadow.pipeline.total));
  LDK_PROFILE_COUNTER_SET("CPU Shadow bindings ms", CPU_MS(frame->shadow.bindings.total));
  LDK_PROFILE_COUNTER_SET("CPU Shadow layout ms", CPU_MS(frame->shadow.layout.total));
  LDK_PROFILE_COUNTER_SET("CPU Shadow draw ms", CPU_MS(frame->shadow.draw.total));
  LDK_PROFILE_COUNTER_SET("CPU Shadow peak draw ms", CPU_MS(frame->shadow.draw.peak));
  LDK_PROFILE_COUNTER_SET("CPU Shadow draws", frame->shadow.draw.calls);
  LDK_PROFILE_COUNTER_SET("CPU Shadow markers ms", CPU_MS(frame->shadow.markers));
  LDK_PROFILE_COUNTER_SET("CPU Opaque upload ms", CPU_MS(frame->opaque.upload.total));
  LDK_PROFILE_COUNTER_SET("CPU Opaque peak upload ms", CPU_MS(frame->opaque.upload.peak));
  LDK_PROFILE_COUNTER_SET("CPU Opaque uploads", frame->opaque.upload.calls);
  LDK_PROFILE_COUNTER_SET("CPU Opaque bytes", frame->opaque.bytes);
  LDK_PROFILE_COUNTER_SET("CPU Opaque pipeline ms", CPU_MS(frame->opaque.pipeline.total));
  LDK_PROFILE_COUNTER_SET("CPU Opaque bindings ms", CPU_MS(frame->opaque.bindings.total));
  LDK_PROFILE_COUNTER_SET("CPU Opaque layout ms", CPU_MS(frame->opaque.layout.total));
  LDK_PROFILE_COUNTER_SET("CPU Opaque draw ms", CPU_MS(frame->opaque.draw.total));
  LDK_PROFILE_COUNTER_SET("CPU Opaque peak draw ms", CPU_MS(frame->opaque.draw.peak));
  LDK_PROFILE_COUNTER_SET("CPU Opaque draws", frame->opaque.draw.calls);
  LDK_PROFILE_COUNTER_SET("CPU Opaque markers ms", CPU_MS(frame->opaque.markers));
  LDK_PROFILE_COUNTER_SET("CPU Shadow FBO ms", CPU_MS(frame->shadow.fbo.total));
  LDK_PROFILE_COUNTER_SET("CPU Shadow clear ms", CPU_MS(frame->shadow.clear.total));
#undef CPU_MS
}
#else
#define GL33_CPU_START(b) ((void)0)
#define GL33_CPU_STOP(b, field) ((void)0)
#define GL33_CPU_BYTES(b, size) ((void)0)
#endif
