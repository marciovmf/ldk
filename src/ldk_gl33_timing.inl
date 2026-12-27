/* Each slot owns its queries until all timestamps are available. Results
 * are published in a later CPU frame together with their source serial. */
enum { GL33_RING = 6, GL33_MARKERS = 96 };

typedef struct GL33Sample
{
  GLuint ids[GL33_MARKERS];
  GL33Stage stage[GL33_MARKERS];
  bool end[GL33_MARKERS];
  unsigned count;
  u64 serial;
  bool overflow;
} GL33Sample;

typedef struct GL33Timers
{
  GL33Sample samples[GL33_RING];
  unsigned head, pending;
  u64 serial;
  GL33Sample* writing;
  bool checked, supported;
  GLint bits;
} GL33Timers;

static void gl33_timers_destroy(GL33Timers* t)
{
  for (unsigned i = 0; i < GL33_RING; ++i)
    if (t->samples[i].ids[0])
      glDeleteQueries(GL33_MARKERS, t->samples[i].ids);
}

static void gl33_stamp(GL33Timers* t, GL33Stage stage, bool end)
{
  GL33Sample* s = t->writing;
  if (!s) return;
  if (s->count >= GL33_MARKERS)
  {
    s->overflow = true;
    return;
  }
  unsigned i = s->count++;
  s->stage[i] = stage;
  s->end[i] = end;
  glQueryCounter(s->ids[i], GL_TIMESTAMP);
}

static bool gl33_read_sample(GL33Timers* t, GL33Sample* s)
{
  for (unsigned i = s->count; i > 0; --i)
  {
    GLint ready = 0;
    glGetQueryObjectiv(s->ids[i - 1], GL_QUERY_RESULT_AVAILABLE, &ready);
    if (!ready) return false;
  }
  if (s->overflow)
  {
    LDK_PROFILE_COUNTER_ADD("GPU incomplete samples", 1);
    return true;
  }
  GLuint64 start[GL33_TIME_COUNT] = {0};
  double ms[GL33_TIME_COUNT] = {0};
  bool seen[GL33_TIME_COUNT] = {false};
  for (unsigned i = 0; i < s->count; ++i)
  {
    GLuint64 tick = 0;
    glGetQueryObjectui64v(s->ids[i], GL_QUERY_RESULT, &tick);
    GL33Stage stage = s->stage[i];
    if (!s->end[i])
      start[stage] = tick;
    else
    {
      GLuint64 elapsed = tick - start[stage];
      if (t->bits < 64)
        elapsed &= (((GLuint64)1 << t->bits) - 1);
      ms[stage] += (double)elapsed / 1000000.0;
      seen[stage] = true;
    }
  }
  LDK_PROFILE_COUNTER_SET("GPU source serial", (double)s->serial);
  LDK_PROFILE_COUNTER_SET("GPU delay (frames)", (double)(t->serial - s->serial));
  if (seen[GL33_TIME_FRAME])
  {
    LDK_PROFILE_COUNTER_SET("GPU Frame (ms)", ms[GL33_TIME_FRAME]);
  }
  if (seen[GL33_TIME_GAME])
  {
    LDK_PROFILE_COUNTER_SET("GPU Game View (ms)", ms[GL33_TIME_GAME]);
  }
  if (seen[GL33_TIME_OTHER])
  {
    LDK_PROFILE_COUNTER_SET("GPU Non-Game View (ms)", ms[GL33_TIME_OTHER]);
  }
  if (seen[GL33_TIME_SHADOW])
  {
    LDK_PROFILE_COUNTER_SET("GPU Shadow Pass (ms)", ms[GL33_TIME_SHADOW]);
  }
  if (seen[GL33_TIME_OPAQUE])
  {
    LDK_PROFILE_COUNTER_SET("GPU Opaque Pass (ms)", ms[GL33_TIME_OPAQUE]);
  }
  if (seen[GL33_TIME_TRANS])
  {
    LDK_PROFILE_COUNTER_SET("GPU Translucent Pass (ms)", ms[GL33_TIME_TRANS]);
  }
  if (seen[GL33_TIME_OVERLAY])
  {
    LDK_PROFILE_COUNTER_SET("GPU Overlay Pass (ms)", ms[GL33_TIME_OVERLAY]);
  }
  if (seen[GL33_TIME_DISPLAY])
  {
    LDK_PROFILE_COUNTER_SET("GPU Overlay Display (ms)", ms[GL33_TIME_DISPLAY]);
  }
  if (seen[GL33_TIME_DIRECT])
    LDK_PROFILE_COUNTER_SET("GPU Direct Scene sRGB (ms)", ms[GL33_TIME_DIRECT]);
  if (seen[GL33_TIME_AUTO_SRGB])
    LDK_PROFILE_COUNTER_SET("GPU Hardware sRGB (ms)", ms[GL33_TIME_AUTO_SRGB]);
  if (seen[GL33_TIME_MANUAL_SRGB])
    LDK_PROFILE_COUNTER_SET("GPU Manual sRGB (ms)", ms[GL33_TIME_MANUAL_SRGB]);
  if (seen[GL33_TIME_TONE])
    LDK_PROFILE_COUNTER_SET("GPU Tone (ms)", ms[GL33_TIME_TONE]);
  if (seen[GL33_TIME_BLUR_COLOR])
    LDK_PROFILE_COUNTER_SET("GPU Blur Color (ms)", ms[GL33_TIME_BLUR_COLOR]);
  if (seen[GL33_TIME_BLUR_TONE])
    LDK_PROFILE_COUNTER_SET("GPU Blur + Tone (ms)", ms[GL33_TIME_BLUR_TONE]);
  if (seen[GL33_TIME_COLOR])
    LDK_PROFILE_COUNTER_SET("GPU Post Color (ms)", ms[GL33_TIME_COLOR]);
  if (seen[GL33_TIME_COMPOSITE])
    LDK_PROFILE_COUNTER_SET("GPU Blur Composite (ms)", ms[GL33_TIME_COMPOSITE]);
  if (seen[GL33_TIME_DOF])
    LDK_PROFILE_COUNTER_SET("GPU DOF (ms)", ms[GL33_TIME_DOF]);
  if (seen[GL33_TIME_BLUR_X])
    LDK_PROFILE_COUNTER_SET("GPU Blur First (ms)", ms[GL33_TIME_BLUR_X]);
  if (seen[GL33_TIME_BLUR_Y])
    LDK_PROFILE_COUNTER_SET("GPU Blur Vertical (ms)", ms[GL33_TIME_BLUR_Y]);
  if (seen[GL33_TIME_POST])
  {
    LDK_PROFILE_COUNTER_SET("GPU Post Processing (ms)", ms[GL33_TIME_POST]);
  }
  if (seen[GL33_TIME_SSAO_RAW])
    LDK_PROFILE_COUNTER_SET("GPU SSAO Raw (ms)", ms[GL33_TIME_SSAO_RAW]);
  if (seen[GL33_TIME_SSAO_RESOLVE])
    LDK_PROFILE_COUNTER_SET("GPU SSAO Resolve (ms)", ms[GL33_TIME_SSAO_RESOLVE]);
  if (seen[GL33_TIME_SSAO])
  {
    LDK_PROFILE_COUNTER_SET("GPU SSAO Stage (ms)", ms[GL33_TIME_SSAO]);
  }
  if (seen[GL33_TIME_BLOOM])
  {
    LDK_PROFILE_COUNTER_SET("GPU BLOOM Stage (ms)", ms[GL33_TIME_BLOOM]);
  }
  if (seen[GL33_TIME_GAME_UI])
  {
    LDK_PROFILE_COUNTER_SET("GPU Game UI Rendering (ms)", ms[GL33_TIME_GAME_UI]);
  }
  if (seen[GL33_TIME_UI])
  {
    LDK_PROFILE_COUNTER_SET("GPU Window UI Rendering (ms)", ms[GL33_TIME_UI]);
  }
  if (seen[GL33_TIME_PRESENT])
  {
    LDK_PROFILE_COUNTER_SET("GPU Present Game (ms)", ms[GL33_TIME_PRESENT]);
  }
  if (seen[GL33_TIME_DEBUG])
  {
    LDK_PROFILE_COUNTER_SET("GPU Debug Texture Draw (ms)", ms[GL33_TIME_DEBUG]);
  }

  return true;
}

static void gl33_timers_begin(GL33Timers* t)
{
  t->writing = NULL;
  if (!ldk_profiler_capture_is_active())
  {
    /* No results from an earlier capture should enter a later one. */
    t->head = t->pending = 0;
    t->serial = 0;
    return;
  }
  if (!t->checked)
  {
    t->checked = true;
    if (glGetQueryiv && glGenQueries && glDeleteQueries && glQueryCounter &&
        glGetQueryObjectiv && glGetQueryObjectui64v)
    {
      glGetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &t->bits);
      t->supported = t->bits > 0 && t->bits <= 64;
    }
  }
  LDK_PROFILE_COUNTER_SET("GPU timer supported", t->supported ? 1 : 0);
  if (!t->supported) return;
  ++t->serial;
  LDK_PROFILE_COUNTER_SET("GL frame serial", (double)t->serial);
  if (t->pending && gl33_read_sample(t, &t->samples[t->head]))
  {
    t->head = (t->head + 1u) % GL33_RING;
    --t->pending;
  }
  if (t->pending == GL33_RING)
  {
    LDK_PROFILE_COUNTER_ADD("GPU samples skipped", 1);
    return;
  }
  GL33Sample* s = &t->samples[(t->head + t->pending) % GL33_RING];
  if (!s->ids[0])
  {
    glGenQueries(GL33_MARKERS, s->ids);
    if (!s->ids[0]) return;
  }
  s->serial = t->serial;
  s->count = 0;
  s->overflow = false;
  t->writing = s;
  gl33_stamp(t, GL33_TIME_FRAME, false);
}

static void gl33_timers_end(GL33Timers* t)
{
  if (!t->writing) return;
  gl33_stamp(t, GL33_TIME_FRAME, true);
  t->writing = NULL;
  ++t->pending;
}
