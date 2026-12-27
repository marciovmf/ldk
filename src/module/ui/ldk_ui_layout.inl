#include <ldk_common.h>
#include <ldk_geom.h>
#include <ldk_ttf.h>
#include <module/ldk_ui.h>
#include <stdx/stdx_math.h>
#include <string.h>

static LDKUIId s_ui_id_make_in_scope(
    LDKUIContext *ctx, u32 item_type, u32 item_index)
{
  if (!ctx) return 0;
  LDKUIId hash = s_ui_scope_prefix(ctx);

  if (ctx->current_layout != NULL)
  {
    hash = s_ui_id_hash_u32(hash, ctx->current_layout->id);
  }

  hash = s_ui_id_hash_u32(hash, item_type);
  if (!ctx->stable_next_item_id) hash = s_ui_id_hash_u32(hash, item_index);
  ctx->stable_next_item_id = false;
  ctx->last_id = hash;

  return hash;
}

static LDKUILayoutRequest s_ui_layout_apply_next_hints(
    LDKUIContext *ctx, LDKUILayoutRequest request)
{
  bool main_axis_fixed = false;

  if (ctx == NULL)
  {
    return request;
  }

  if (ctx->has_next_min_size)
  {
    request.min_size.w = s_ui_maxf(request.min_size.w, ctx->next_min_size.w);
    request.min_size.h = s_ui_maxf(request.min_size.h, ctx->next_min_size.h);

    ctx->has_next_min_size = false;
    ctx->next_min_size = (LDKUISize){0};
  }

  if (ctx->has_next_width)
  {
    if (ctx->next_width.mode == LDK_UI_SIZE_FILL)
    {
      if (ctx->current_layout != NULL &&
          ctx->current_layout->direction == LDK_UI_LAYOUT_HORIZONTAL)
      {
        request.weight = 1.0f;
      }
    }
    else
    {
      request.width = ctx->next_width;
      request.has_width = true;

      if (ctx->current_layout != NULL &&
          ctx->current_layout->direction == LDK_UI_LAYOUT_HORIZONTAL)
      {
        main_axis_fixed = true;
      }
    }

    ctx->has_next_width = false;
    ctx->next_width = (LDKUILayoutSize){0};
  }

  if (ctx->has_next_height)
  {
    if (ctx->next_height.mode == LDK_UI_SIZE_FILL)
    {
      if (ctx->current_layout != NULL &&
          ctx->current_layout->direction == LDK_UI_LAYOUT_VERTICAL)
      {
        request.weight = 1.0f;
      }
    }
    else
    {
      request.height = ctx->next_height;
      request.has_height = true;

      if (ctx->current_layout != NULL &&
          ctx->current_layout->direction == LDK_UI_LAYOUT_VERTICAL)
      {
        main_axis_fixed = true;
      }
    }

    ctx->has_next_height = false;
    ctx->next_height = (LDKUILayoutSize){0};
  }

  if (ctx->has_next_weight)
  {
    request.weight = ctx->next_weight;

    ctx->has_next_weight = false;
    ctx->next_weight = 0.0f;
  }
  else if (main_axis_fixed)
  {
    request.weight = 0.0f;
  }

  return request;
}

//------------------------------------------------------------
// Rect helpers
//------------------------------------------------------------

static float s_ui_rect_right(LDKUIRect rect)
{
  return rect.x + rect.w;
}

static float s_ui_rect_bottom(LDKUIRect rect)
{
  return rect.y + rect.h;
}

static bool s_ui_rect_is_empty(LDKUIRect rect)
{
  return rect.w <= 0.0f && rect.h <= 0.0f;
}

static LDKUIRect s_ui_rect_union_bounds(LDKUIRect a, LDKUIRect b)
{
  if (s_ui_rect_is_empty(a))
  {
    return b;
  }

  if (s_ui_rect_is_empty(b))
  {
    return a;
  }

  float x0 = s_ui_minf(a.x, b.x);
  float y0 = s_ui_minf(a.y, b.y);
  float x1 = s_ui_maxf(s_ui_rect_right(a), s_ui_rect_right(b));
  float y1 = s_ui_maxf(s_ui_rect_bottom(a), s_ui_rect_bottom(b));

  return (LDKUIRect){x0, y0, x1 - x0, y1 - y0};
}

//------------------------------------------------------------
// Frame preparation
//------------------------------------------------------------

static u64 s_ui_layout_item_cache_key(LDKUIId layout_id, u32 item_index)
{
  return ((u64)layout_id << 32) | (u64)item_index;
}

static void s_ui_layout_item_cache_gc(LDKUIContext *ctx)
{
  u32 i = 0;

  if (ctx == NULL)
  {
    return;
  }

  while (i < x_array_ldk_ui_layout_item_cache_count(ctx->layout_item_cache))
  {
    LDKUILayoutItemCache *cache =
        x_array_ldk_ui_layout_item_cache_get(ctx->layout_item_cache, i);

    if (cache == NULL)
    {
      i += 1;
      continue;
    }

    if (ctx->frame_index - cache->last_frame_touched > 2 &&
        !s_ui_window_cache_retains_state(ctx, cache->owner_window_id))
    {
      u32 last_index =
          x_array_ldk_ui_layout_item_cache_count(ctx->layout_item_cache) - 1;
      u64 cache_key =
          s_ui_layout_item_cache_key(cache->layout_id, cache->item_index);

      if (i != last_index)
      {
        LDKUILayoutItemCache *last_cache =
            x_array_ldk_ui_layout_item_cache_get(
                ctx->layout_item_cache, last_index);

        if (last_cache == NULL)
        {
          i += 1;
          continue;
        }

        u64 last_cache_key = s_ui_layout_item_cache_key(
            last_cache->layout_id, last_cache->item_index);

        if (!x_hashtable_ldk_ui_layout_item_cache_index_set(
                ctx->layout_item_cache_index, last_cache_key, i))
        {
          i += 1;
          continue;
        }

        if (!x_hashtable_ldk_ui_layout_item_cache_index_remove(
                ctx->layout_item_cache_index, cache_key))
        {
          x_hashtable_ldk_ui_layout_item_cache_index_set(
              ctx->layout_item_cache_index, last_cache_key, last_index);
          i += 1;
          continue;
        }

        free(cache->virtual_row);
        *cache = *last_cache;
      }
      else if (!x_hashtable_ldk_ui_layout_item_cache_index_remove(
                   ctx->layout_item_cache_index, cache_key))
      {
        i += 1;
        continue;
      }
      else
      {
        free(cache->virtual_row);
      }

      x_array_ldk_ui_layout_item_cache_pop(ctx->layout_item_cache);
      continue;
    }

    i += 1;
  }
}

static void s_ui_layout_prepare_frame(LDKUIContext *ctx)
{
  if (ctx == NULL)
  {
    return;
  }

  if (ctx->layout_frame_index == ctx->frame_index)
  {
    return;
  }

  ctx->layout_frame_index = ctx->frame_index;
  ctx->current_layout = NULL;
  x_array_ldk_ui_layout_clear(ctx->layout_stack);
  x_array_ldk_ui_layout_item_clear(ctx->layout_items);
  x_array_ldk_ui_measure_entry_clear(ctx->measure_entries);
  ctx->root_item_count = 0;
  ctx->last_measure_entry_index = UINT32_MAX;
  ctx->has_next_width = false;
  ctx->has_next_height = false;
  ctx->has_next_min_size = false;
  ctx->has_next_weight = false;
  ctx->next_weight = 0.0f;
  ctx->next_width = (LDKUILayoutSize){LDK_UI_SIZE_PIXELS, 0.0f};
  ctx->next_height = (LDKUILayoutSize){LDK_UI_SIZE_PIXELS, 0.0f};
  ctx->next_min_size = (LDKUISize){0};

  s_ui_layout_item_cache_gc(ctx);
}

//------------------------------------------------------------
// Measurement
//------------------------------------------------------------

static u32 s_ui_measure_entry_add(
    LDKUIContext *ctx, LDKUILayout *layout, LDKUIRect rect)
{
  u32 index = 0;

  if (ctx == NULL || layout == NULL)
  {
    return UINT32_MAX;
  }

  index = x_array_ldk_ui_measure_entry_count(ctx->measure_entries);
  x_array_ldk_ui_measure_entry_push(
      ctx->measure_entries, (LDKUIMeasureEntry){layout, rect});

  return index;
}

static void s_ui_measure_entry_set_at(
    LDKUIContext *ctx, u32 index, LDKUIRect rect)
{
  if (ctx == NULL || index == UINT32_MAX)
  {
    return;
  }

  if (index >= x_array_ldk_ui_measure_entry_count(ctx->measure_entries))
  {
    return;
  }

  {
    LDKUIMeasureEntry *entry =
        x_array_ldk_ui_measure_entry_get(ctx->measure_entries, index);

    if (entry != NULL)
    {
      entry->rect = rect;
    }
  }
}

static LDKUISize s_ui_layout_text_size(LDKUIContext *ctx, char const *text)
{
  LDKTextSize text_size = {0};
  LDKUISize size = {0};

  if (ctx == NULL || ctx->font == NULL || text == NULL)
  {
    return size;
  }

  ctx->profile_text_measure_count += 1;
  ctx->profile_layout_text_measure_count += 1;
  text_size = ldk_ttf_measure_text_cstr(ctx->font, text);
  size.w = text_size.w;
  size.h = text_size.h;

  return size;
}

//------------------------------------------------------------
// Public size API
//------------------------------------------------------------

LDKUILayoutSize ldk_ui_px(float value)
{
  return (LDKUILayoutSize){LDK_UI_SIZE_PIXELS, value};
}

LDKUILayoutSize ldk_ui_percent(float value)
{
  return (LDKUILayoutSize){LDK_UI_SIZE_PERCENT, value};
}

LDKUILayoutSize ldk_ui_fill(void)
{
  return (LDKUILayoutSize){LDK_UI_SIZE_FILL, 0.0f};
}

void ldk_ui_set_next_width(LDKUIContext *ctx, LDKUILayoutSize width)
{
  if (ctx == NULL)
  {
    return;
  }

  s_ui_layout_prepare_frame(ctx);

  ctx->next_width = width;
  ctx->has_next_width = true;
}

void ldk_ui_set_next_height(LDKUIContext *ctx, LDKUILayoutSize height)
{
  if (ctx == NULL)
  {
    return;
  }

  s_ui_layout_prepare_frame(ctx);

  ctx->next_height = height;
  ctx->has_next_height = true;
}

void ldk_ui_set_next_size(
    LDKUIContext *ctx, LDKUILayoutSize width, LDKUILayoutSize height)
{
  if (ctx == NULL)
  {
    return;
  }

  s_ui_layout_prepare_frame(ctx);

  ctx->next_width = width;
  ctx->next_height = height;
  ctx->has_next_width = true;
  ctx->has_next_height = true;
}

void ldk_ui_set_next_min_size(LDKUIContext *ctx, float width, float height)
{
  if (ctx == NULL)
  {
    return;
  }

  s_ui_layout_prepare_frame(ctx);

  ctx->next_min_size = (LDKUISize){width, height};
  ctx->has_next_min_size = true;
}

void ldk_ui_set_next_weight(LDKUIContext *ctx, float weight)
{
  if (ctx == NULL)
  {
    return;
  }

  s_ui_layout_prepare_frame(ctx);

  ctx->next_weight = weight;
  ctx->has_next_weight = true;
}

static void s_ui_layout_apply_padding(LDKUILayout *layout, float padding)
{
  LDKUIRect rect = layout->unpadded_content_rect;
  layout->padding = isfinite(padding) && padding > 0.0f ? padding : 0.0f;
  layout->content_rect.x = rect.x + layout->padding;
  layout->content_rect.y = rect.y + layout->padding;
  layout->content_rect.w = s_ui_maxf(0.0f, rect.w - layout->padding * 2.0f);
  layout->content_rect.h = s_ui_maxf(0.0f, rect.h - layout->padding * 2.0f);
  layout->cursor = (LDKUIPoint){layout->content_rect.x, layout->content_rect.y};
  layout->content_used_right = layout->content_rect.x;
  layout->content_used_bottom = layout->content_rect.y;
}

void ldk_ui_set_padding(LDKUIContext *ctx, float padding)
{
  if (ctx == NULL || ctx->current_layout == NULL ||
      ctx->current_layout->item_count != 0)
  {
    return;
  }

  s_ui_layout_apply_padding(ctx->current_layout, padding);
}

LDKUIRect ldk_ui_last_rect(LDKUIContext *ctx)
{
  if (ctx == NULL)
  {
    return (LDKUIRect){0};
  }

  return ctx->last_rect;
}

LDKUIRect ldk_ui_last_bounding_rect(LDKUIContext *ctx)
{
  if (ctx == NULL)
  {
    return (LDKUIRect){0};
  }

  return ctx->last_bounding_rect;
}

LDKUIMark ldk_ui_mark(LDKUIContext *ctx)
{
  LDKUIMark mark = {0};

  if (ctx == NULL)
  {
    return mark;
  }

  s_ui_layout_prepare_frame(ctx);

  if (ctx->current_layout == NULL)
  {
    return mark;
  }

  mark.layout = ctx->current_layout;
  mark.measure_index = x_array_ldk_ui_measure_entry_count(ctx->measure_entries);

  return mark;
}

LDKUIRect ldk_ui_measure_from(LDKUIContext *ctx, LDKUIMark mark)
{
  LDKUIRect rect = {0};

  if (ctx == NULL || mark.layout == NULL)
  {
    return rect;
  }

  s_ui_layout_prepare_frame(ctx);

  if (mark.measure_index >
      x_array_ldk_ui_measure_entry_count(ctx->measure_entries))
  {
    return rect;
  }

  for (u32 i = mark.measure_index;
      i < x_array_ldk_ui_measure_entry_count(ctx->measure_entries); ++i)
  {
    LDKUIMeasureEntry *entry =
        x_array_ldk_ui_measure_entry_get(ctx->measure_entries, i);

    if (entry == NULL)
    {
      continue;
    }

    if (entry->layout != mark.layout)
    {
      continue;
    }

    rect = s_ui_rect_union_bounds(rect, entry->rect);
  }

  return rect;
}

static LDKUISize s_ui_layout_requested_content_size(
    LDKUIContext *ctx, LDKUILayout *layout);

//------------------------------------------------------------
// Layout core
//------------------------------------------------------------

static void s_ui_layout_expand_bounding_rect(
    LDKUILayout *layout, LDKUIRect rect)
{
  if (layout == NULL)
  {
    return;
  }

  layout->bounding_rect = s_ui_rect_union_bounds(layout->bounding_rect, rect);
  layout->content_used_right =
      s_ui_maxf(layout->content_used_right, s_ui_rect_right(rect));
  layout->content_used_bottom =
      s_ui_maxf(layout->content_used_bottom, s_ui_rect_bottom(rect));
}

static float s_ui_resolve_size(
    LDKUILayoutSize size, float parent_size, float remaining_size)
{
  if (size.mode == LDK_UI_SIZE_PIXELS)
  {
    return size.value;
  }

  if (size.mode == LDK_UI_SIZE_PERCENT)
  {
    return parent_size * (size.value / 100.0f);
  }

  return remaining_size;
}

static float s_ui_layout_request_width(
    LDKUILayout const *layout, LDKUILayoutRequest const *request)
{
  if (layout == NULL || request == NULL)
  {
    return 0.0f;
  }

  if (request->has_width)
  {
    return s_ui_resolve_size(
        request->width, layout->content_rect.w, layout->content_rect.w);
  }

  return request->min_size.w;
}

static float s_ui_layout_request_height(
    LDKUILayout const *layout, LDKUILayoutRequest const *request)
{
  if (layout == NULL || request == NULL)
  {
    return 0.0f;
  }

  if (request->has_height)
  {
    return s_ui_resolve_size(
        request->height, layout->content_rect.h, layout->content_rect.h);
  }

  return request->min_size.h;
}

static LDKUIRect s_ui_layout_next_rect(LDKUIContext *ctx,
    LDKUILayoutSize default_width, LDKUILayoutSize default_height)
{
  LDKUIRect rect = {0};
  LDKUILayout *layout;
  LDKUILayoutSize width;
  LDKUILayoutSize height;
  float parent_w;
  float parent_h;
  float remaining_w;
  float remaining_h;
  LDKUIRect bounding_rect;

  if (ctx == NULL)
  {
    return rect;
  }

  s_ui_layout_prepare_frame(ctx);

  if (ctx->current_layout == NULL)
  {
    return rect;
  }

  layout = ctx->current_layout;
  width = ctx->has_next_width ? ctx->next_width : default_width;
  height = ctx->has_next_height ? ctx->next_height : default_height;

  ctx->has_next_width = false;
  ctx->has_next_height = false;

  parent_w = layout->content_rect.w;
  parent_h = layout->content_rect.h;
  remaining_w = s_ui_maxf(
      0.0f, layout->content_rect.x + layout->content_rect.w - layout->cursor.x);
  remaining_h = s_ui_maxf(
      0.0f, layout->content_rect.y + layout->content_rect.h - layout->cursor.y);

  bounding_rect.x = layout->cursor.x;
  bounding_rect.y = layout->cursor.y;
  bounding_rect.w = s_ui_resolve_size(width, parent_w, remaining_w);
  bounding_rect.h = s_ui_resolve_size(height, parent_h, remaining_h);

  rect = bounding_rect;
  rect.w = s_ui_minf(rect.w, remaining_w);
  rect.h = s_ui_minf(rect.h, remaining_h);

  s_ui_layout_expand_bounding_rect(layout, bounding_rect);

  ctx->last_rect = rect;
  ctx->last_bounding_rect = bounding_rect;
  ctx->last_measure_entry_index =
      s_ui_measure_entry_add(ctx, layout, bounding_rect);

  if (layout->direction == LDK_UI_LAYOUT_VERTICAL)
  {
    layout->cursor.y += bounding_rect.h + layout->spacing;
  }
  else
  {
    layout->cursor.x += bounding_rect.w + layout->spacing;
  }

  layout->item_count += 1;

  return rect;
}

static LDKUILayoutItemCache *s_ui_layout_item_cache_find(
    LDKUIContext *ctx, LDKUIId layout_id, u32 item_index,
    u32 *out_cache_array_index)
{
  u32 cache_array_index;
  LDKUILayoutItemCache *cache;

  if (out_cache_array_index != NULL)
  {
    *out_cache_array_index = UINT32_MAX;
  }

  if (ctx == NULL || layout_id == 0 || out_cache_array_index == NULL)
  {
    return NULL;
  }

  if (!x_hashtable_ldk_ui_layout_item_cache_index_get(
          ctx->layout_item_cache_index,
          s_ui_layout_item_cache_key(layout_id, item_index),
          &cache_array_index))
  {
    return NULL;
  }

  cache = x_array_ldk_ui_layout_item_cache_get(
      ctx->layout_item_cache, cache_array_index);

  if (cache == NULL || cache->layout_id != layout_id ||
      cache->item_index != item_index)
  {
    return NULL;
  }

  *out_cache_array_index = cache_array_index;
  return cache;
}

static LDKUILayoutItemCache *s_ui_layout_item_cache_get_or_create(
    LDKUIContext *ctx, LDKUIId layout_id, u32 item_index,
    u32 *cache_array_index)
{
  LDKUILayoutItemCache *cache;

  if (ctx == NULL || layout_id == 0 || cache_array_index == NULL)
  {
    return NULL;
  }

  if (*cache_array_index != UINT32_MAX)
  {
    cache = x_array_ldk_ui_layout_item_cache_get(
        ctx->layout_item_cache, *cache_array_index);

    if (cache != NULL && cache->layout_id == layout_id &&
        cache->item_index == item_index)
    {
      cache->owner_window_id =
          ctx->current_window != NULL ? ctx->current_window->id : 0;
      cache->last_frame_touched = ctx->frame_index;
      return cache;
    }

    *cache_array_index = UINT32_MAX;
  }

  *cache_array_index =
      x_array_ldk_ui_layout_item_cache_count(ctx->layout_item_cache);

  if (x_array_ldk_ui_layout_item_cache_push(
          ctx->layout_item_cache, (LDKUILayoutItemCache){0}) != XARRAY_OK)
  {
    *cache_array_index = UINT32_MAX;
    return NULL;
  }

  cache = x_array_ldk_ui_layout_item_cache_back(ctx->layout_item_cache);

  if (cache == NULL)
  {
    x_array_ldk_ui_layout_item_cache_pop(ctx->layout_item_cache);
    *cache_array_index = UINT32_MAX;
    return NULL;
  }

  cache->layout_id = layout_id;
  cache->owner_window_id =
      ctx->current_window != NULL ? ctx->current_window->id : 0;
  cache->item_index = item_index;
  cache->last_frame_touched = ctx->frame_index;

  if (!x_hashtable_ldk_ui_layout_item_cache_index_set(
          ctx->layout_item_cache_index,
          s_ui_layout_item_cache_key(layout_id, item_index),
          *cache_array_index))
  {
    x_array_ldk_ui_layout_item_cache_pop(ctx->layout_item_cache);
    *cache_array_index = UINT32_MAX;
    return NULL;
  }

  return cache;
}

static void s_ui_layout_item_record(LDKUIContext *ctx, LDKUILayout *layout,
    u32 item_index, LDKUILayoutRequest request, LDKUIRect fallback_rect,
    u32 cache_array_index)
{
  u32 item_array_index;
  u32 previous_item_array_index;
  LDKUILayoutItem new_item = {0};

  if (ctx == NULL || layout == NULL)
  {
    return;
  }

  item_array_index = x_array_ldk_ui_layout_item_count(ctx->layout_items);
  previous_item_array_index = layout->last_item_array_index;

  new_item.layout_id = layout->id;
  new_item.item_index = item_index;
  new_item.next_layout_item_array_index = UINT32_MAX;
  new_item.cache_array_index = cache_array_index;
  new_item.request = request;
  new_item.fallback_rect = fallback_rect;

  if (x_array_ldk_ui_layout_item_push(ctx->layout_items, new_item) != XARRAY_OK)
  {
    return;
  }

  if (previous_item_array_index != UINT32_MAX)
  {
    LDKUILayoutItem *previous_item = x_array_ldk_ui_layout_item_get(
        ctx->layout_items, previous_item_array_index);

    if (previous_item != NULL)
    {
      previous_item->next_layout_item_array_index = item_array_index;
    }
  }
  else
  {
    layout->first_item_array_index = item_array_index;
  }

  layout->last_item_array_index = item_array_index;
}

static void s_ui_layout_accept_rect(
    LDKUIContext *ctx, LDKUILayout *layout, LDKUIRect rect)
{
  if (ctx == NULL || layout == NULL)
  {
    return;
  }

  s_ui_layout_expand_bounding_rect(layout, rect);

  ctx->last_rect = rect;
  ctx->last_bounding_rect = rect;
  ctx->last_measure_entry_index = s_ui_measure_entry_add(ctx, layout, rect);

  if (layout->direction == LDK_UI_LAYOUT_VERTICAL)
  {
    layout->cursor.y = rect.y + rect.h + layout->spacing;
  }
  else
  {
    layout->cursor.x = rect.x + rect.w + layout->spacing;
  }

  layout->item_count += 1;
}

static LDKUIRect s_ui_layout_legacy_rect_from_request(
    LDKUIContext *ctx, LDKUILayoutRequest request)
{
  LDKUILayoutSize width;
  LDKUILayoutSize height;

  if (ctx == NULL || ctx->current_layout == NULL)
  {
    return (LDKUIRect){0};
  }

  if (ctx->current_layout->direction == LDK_UI_LAYOUT_HORIZONTAL)
  {
    width = request.has_width ? request.width : ldk_ui_px(request.min_size.w);
    height = request.has_height ? request.height : ldk_ui_fill();
  }
  else
  {
    width = request.has_width ? request.width : ldk_ui_fill();
    height =
        request.has_height ? request.height : ldk_ui_px(request.min_size.h);
  }

  return s_ui_layout_next_rect(ctx, width, height);
}

static LDKUIRect s_ui_layout_next_rect_from_request(
    LDKUIContext *ctx, LDKUILayoutRequest request)
{
  LDKUILayout *layout;
  u32 item_index;
  u32 cache_array_index = UINT32_MAX;
  LDKUILayoutItemCache *cache;
  LDKUIRect fallback_rect;

  if (ctx == NULL || ctx->current_layout == NULL)
  {
    return (LDKUIRect){0};
  }

  request = s_ui_layout_apply_next_hints(ctx, request);

  layout = ctx->current_layout;
  item_index = layout->item_count;
  cache = s_ui_layout_item_cache_find(
      ctx, layout->id, item_index, &cache_array_index);

  if (cache != NULL)
  {
    LDKUIRect rect = cache->rect;
    rect.x += layout->content_rect.x;
    rect.y += layout->content_rect.y;

    // Keep cached flexible sizes, but place items in the current sequence.
    if (layout->direction == LDK_UI_LAYOUT_VERTICAL)
    {
      rect.x = layout->content_rect.x;
      rect.y = layout->cursor.y;
      rect.w = layout->content_rect.w;
    }
    else
    {
      rect.x = layout->cursor.x;
      rect.y = layout->content_rect.y;
      rect.h = layout->content_rect.h;
    }
    if (request.has_width)
      rect.w = s_ui_layout_request_width(layout, &request);
    if (request.has_height)
      rect.h = s_ui_layout_request_height(layout, &request);

    s_ui_layout_accept_rect(ctx, layout, rect);
    s_ui_layout_item_record(
        ctx, layout, item_index, request, rect, cache_array_index);
    return rect;
  }

  fallback_rect = s_ui_layout_legacy_rect_from_request(ctx, request);
  s_ui_layout_item_record(ctx, layout, item_index, request, fallback_rect,
      cache_array_index);

  return fallback_rect;
}

static void s_ui_layout_solve_and_cache(LDKUIContext *ctx, LDKUILayout *layout)
{
  u32 item_count = 0;
  float min_total = 0.0f;
  float weight_total = 0.0f;
  float spacing_total;
  float available;
  float extra;
  float cursor;

  if (ctx == NULL || layout == NULL)
  {
    return;
  }

  for (u32 item_array_index = layout->first_item_array_index;
      item_array_index != UINT32_MAX;)
  {
    LDKUILayoutItem *item =
        x_array_ldk_ui_layout_item_get(ctx->layout_items, item_array_index);

    if (item == NULL)
    {
      break;
    }

    item_count += 1;

    if (layout->direction == LDK_UI_LAYOUT_HORIZONTAL)
    {
      min_total += s_ui_layout_request_width(layout, &item->request);
    }
    else
    {
      min_total += s_ui_layout_request_height(layout, &item->request);
    }

    if (item->request.weight > 0.0f)
    {
      weight_total += item->request.weight;
    }

    item_array_index = item->next_layout_item_array_index;
  }

  if (item_count == 0)
  {
    return;
  }

  spacing_total = layout->spacing * (float)(item_count - 1);
  available = layout->direction == LDK_UI_LAYOUT_HORIZONTAL
                  ? layout->content_rect.w
                  : layout->content_rect.h;
  extra = s_ui_maxf(0.0f, available - spacing_total - min_total);

  if (layout->disable_main_axis_expand)
  {
    extra = 0.0f;
  }

  cursor = layout->direction == LDK_UI_LAYOUT_HORIZONTAL
               ? layout->content_rect.x
               : layout->content_rect.y;

  for (u32 item_array_index = layout->first_item_array_index;
      item_array_index != UINT32_MAX;)
  {
    LDKUILayoutItem *item =
        x_array_ldk_ui_layout_item_get(ctx->layout_items, item_array_index);

    if (item == NULL)
    {
      break;
    }
    float main_size;
    LDKUIRect rect = {0};
    LDKUILayoutItemCache *cache;

    if (layout->direction == LDK_UI_LAYOUT_HORIZONTAL)
    {
      main_size = s_ui_layout_request_width(layout, &item->request);

      if (weight_total > 0.0f && item->request.weight > 0.0f)
      {
        main_size += extra * (item->request.weight / weight_total);
      }

      rect.x = cursor;
      rect.y = layout->content_rect.y;
      rect.w = main_size;
      rect.h = item->request.has_height
                   ? s_ui_layout_request_height(layout, &item->request)
                   : layout->content_rect.h;

      cursor += rect.w + layout->spacing;
    }
    else
    {
      main_size = s_ui_layout_request_height(layout, &item->request);

      if (weight_total > 0.0f && item->request.weight > 0.0f)
      {
        main_size += extra * (item->request.weight / weight_total);
      }

      rect.x = layout->content_rect.x;
      rect.y = cursor;
      rect.w = item->request.has_width
                   ? s_ui_layout_request_width(layout, &item->request)
                   : layout->content_rect.w;
      rect.h = main_size;

      cursor += rect.h + layout->spacing;
    }

    cache = s_ui_layout_item_cache_get_or_create(
        ctx, layout->id, item->item_index, &item->cache_array_index);

    if (cache != NULL)
    {
      LDKUIRect cached_rect = rect;
      cached_rect.x -= layout->content_rect.x;
      cached_rect.y -= layout->content_rect.y;
      cache->rect = cached_rect;
      cache->last_frame_touched = ctx->frame_index;
    }

    item_array_index = item->next_layout_item_array_index;
  }
}

static LDKUISize s_ui_layout_requested_content_size(
    LDKUIContext *ctx, LDKUILayout *layout)
{
  LDKUISize size = {0};
  u32 item_count = 0;

  if (ctx == NULL || layout == NULL)
  {
    return size;
  }

  for (u32 item_array_index = layout->first_item_array_index;
      item_array_index != UINT32_MAX;)
  {
    LDKUILayoutItem *item =
        x_array_ldk_ui_layout_item_get(ctx->layout_items, item_array_index);

    if (item == NULL)
    {
      break;
    }
    float item_width;
    float item_height;

    item_width = s_ui_layout_request_width(layout, &item->request);
    item_height = s_ui_layout_request_height(layout, &item->request);

    if (layout->direction == LDK_UI_LAYOUT_HORIZONTAL)
    {
      size.w += item_width;
      size.h = s_ui_maxf(size.h, item_height);
    }
    else
    {
      size.w = s_ui_maxf(size.w, item_width);
      size.h += item_height;
    }

    item_count += 1;
    item_array_index = item->next_layout_item_array_index;
  }

  if (item_count > 1)
  {
    float spacing_total = layout->spacing * (float)(item_count - 1);

    if (layout->direction == LDK_UI_LAYOUT_HORIZONTAL)
    {
      size.w += spacing_total;
    }
    else
    {
      size.h += spacing_total;
    }
  }

  size.w += layout->padding * 2.0f;
  size.h += layout->padding * 2.0f;

  return size;
}

static LDKUILayout *s_ui_layout_push_with_id(LDKUIContext *ctx,
    LDKUILayoutDirection direction, LDKUIRect rect, LDKUIRect bounding_rect,
    u32 measure_entry_index, LDKUIId id)
{
  LDKUILayout *parent;
  LDKUILayout *layout;

  if (ctx == NULL)
  {
    return NULL;
  }

  s_ui_layout_prepare_frame(ctx);

  parent = ctx->current_layout;
  x_array_ldk_ui_layout_push(ctx->layout_stack, (LDKUILayout){0});
  layout = x_array_ldk_ui_layout_back(ctx->layout_stack);

  if (layout == NULL)
  {
    return NULL;
  }

  memset(layout, 0, sizeof(*layout));
  layout->id = id;
  layout->direction = direction;
  layout->rect = rect;
  layout->bounding_rect = bounding_rect;
  layout->unpadded_content_rect = rect;
  layout->spacing = LDK_UI_DEFAULT_SPACING;
  layout->first_item_array_index = UINT32_MAX;
  layout->last_item_array_index = UINT32_MAX;
  layout->parent_item_array_index =
      parent != NULL ? parent->last_item_array_index : UINT32_MAX;
  layout->parent = parent;
  s_ui_layout_apply_padding(layout,
      direction == LDK_UI_LAYOUT_VERTICAL ? LDK_UI_DEFAULT_PADDING : 0.0f);
  layout->measure_entry_index = measure_entry_index;
  layout->has_measure_entry = measure_entry_index != UINT32_MAX;

  s_ui_layout_expand_bounding_rect(layout, layout->bounding_rect);

  ctx->current_layout = layout;

  return layout;
}

static void s_ui_layout_pop(LDKUIContext *ctx)
{
  LDKUILayout *layout;
  LDKUILayout *parent;
  LDKUISize requested_size;

  if (ctx == NULL)
  {
    return;
  }

  s_ui_layout_prepare_frame(ctx);

  if (ctx->current_layout == NULL)
  {
    return;
  }

  layout = ctx->current_layout;
  parent = layout->parent;

  s_ui_layout_solve_and_cache(ctx, layout);

  requested_size = s_ui_layout_requested_content_size(ctx, layout);

  if (layout->has_requested_size_override)
  {
    requested_size = layout->requested_size_override;
  }

  if (!layout->skip_parent_item_min_size_update && parent != NULL &&
      layout->parent_item_array_index != UINT32_MAX)
  {
    LDKUILayoutItem *parent_item = x_array_ldk_ui_layout_item_get(
        ctx->layout_items, layout->parent_item_array_index);

    if (parent_item != NULL)
    {
      parent_item->request.min_size = requested_size;
    }
  }

  if (layout->has_measure_entry)
  {
    LDKUIRect measured_rect = layout->rect;
    measured_rect.w = requested_size.w;
    measured_rect.h = requested_size.h;
    s_ui_measure_entry_set_at(ctx, layout->measure_entry_index, measured_rect);
  }

  if (parent != NULL)
  {
    LDKUIRect measured_rect = layout->rect;
    measured_rect.w = requested_size.w;
    measured_rect.h = requested_size.h;
    s_ui_layout_expand_bounding_rect(parent, measured_rect);
  }

  ctx->last_rect = layout->rect;
  ctx->last_bounding_rect = layout->bounding_rect;
  ctx->last_measure_entry_index = layout->measure_entry_index;
  ctx->current_layout = parent;

  if (!x_array_ldk_ui_layout_is_empty(ctx->layout_stack))
  {
    u32 count = x_array_ldk_ui_layout_count(ctx->layout_stack);
    x_array_ldk_ui_layout_delete_at(ctx->layout_stack, count - 1);
  }
}

static LDKUILayoutRequest s_ui_layout_request_make(
    LDKUIItemType type, LDKUISize min_size, float weight, bool hit_test)
{
  LDKUILayoutRequest request = {0};

  request.type = type;
  request.min_size = min_size;
  request.weight = weight;
  request.hit_test = hit_test;

  return request;
}

static bool s_ui_layout_rect_from_request(LDKUIContext *ctx,
    LDKUILayoutRequest request, LDKUIRect *out_rect, LDKUIId *out_id)
{
  u32 item_index;
  LDKUIRect rect;
  LDKUIId id;

  if (ctx == NULL || out_rect == NULL || out_id == NULL)
  {
    return false;
  }

  s_ui_layout_prepare_frame(ctx);

  if (ctx->current_layout == NULL)
  {
    return false;
  }

  item_index = ctx->current_layout->item_count;
  id = s_ui_id_make_in_scope(ctx, (u32)request.type, item_index);
  rect = s_ui_layout_next_rect_from_request(ctx, request);

  *out_rect = rect;
  *out_id = id;

  return true;
}

//------------------------------------------------------------
// Fixed-height row virtualization
//------------------------------------------------------------

/* An open popup may be rendered outside the clipping rectangle of its
 * owner row. Do not virtualize ANY row while a popup is live; this also
 * preserves popup input, outside-click handling and Tab focus order. */
static bool s_ui_virtual_row_popup_blocked(LDKUIContext *ctx)
{
  return (ctx->open_popups && !x_array_ldk_ui_id_is_empty(ctx->open_popups)) ||
      (ctx->popup_stack &&
       !x_array_ldk_ui_popup_stack_entry_is_empty(ctx->popup_stack));
}

static u32 s_ui_virtual_row_popup_count(LDKUIContext *ctx)
{
  return ctx->popup_frame_entries
      ? x_array_ldk_ui_popup_frame_entry_count(ctx->popup_frame_entries) : 0;
}

static bool s_ui_virtual_row_interacting(
    LDKUIContext *ctx, const LDKUIVirtualRowCache *row, LDKUIId keep_alive_id)
{
  if (row->last_id && (row->last_id == ctx->hot_id ||
      row->last_id == ctx->active_id || row->last_id == ctx->focused_id ||
      row->last_id == ctx->input_box_id || row->last_id == ctx->tab_focus_id ||
      row->last_id == keep_alive_id))
    return true;
  for (u32 i = 0; i < row->focus_count; ++i)
  {
    LDKUIId id = row->focus_ids[i];
    if (id == ctx->hot_id || id == ctx->active_id ||
        id == ctx->focused_id || id == ctx->input_box_id ||
        id == ctx->tab_focus_id || id == ctx->slider_input.id ||
        id == keep_alive_id)
      return true;
  }
  return false;
}

static bool s_ui_virtual_row_cache_matches(
    const LDKUIVirtualRowCache *row, const LDKUIVirtualRowToken *token)
{
  const LDKUIVirtualRowToken *old = &row->token;
  return old->valid && token->frame_index - old->frame_index == 1u &&
      old->parent_id == token->parent_id && old->row_id == token->row_id &&
      old->item_index == token->item_index && old->revision == token->revision &&
      old->height == token->height && old->width == token->width &&
      old->font == token->font && old->line_height == token->line_height &&
      old->parent_disabled == token->parent_disabled &&
      row->focus_count <= LDK_UI_VIRTUAL_ROW_MAX_FOCUS;
}

LDK_API bool ldk_ui_virtual_row_begin(LDKUIContext *ctx, float height,
    u64 revision, LDKUIId keep_alive_id, LDKUIVirtualRowToken *token)
{
  if (!token) return true;
  memset(token, 0, sizeof(*token));
  if (!ctx || !(height > 0.0f) || !isfinite(height)) return true;

  s_ui_layout_prepare_frame(ctx);
  LDKUILayout *parent = ctx->current_layout;
  if (!parent || parent->direction != LDK_UI_LAYOUT_VERTICAL ||
      ctx->has_next_width || ctx->has_next_height ||
      ctx->has_next_weight || ctx->has_next_min_size ||
      ctx->stable_next_item_id || ctx->next_disabled ||
      ctx->next_focus || !ctx->tab_focus_entries ||
      s_ui_virtual_row_popup_blocked(ctx))
    return true;

  token->parent_id = parent->id;
  token->item_index = parent->item_count;
  /* Same ID as s_ui_id_make_in_scope for the normal horizontal layout,
   * without changing last_id or consuming any UI hints. */
  LDKUIId row_id = s_ui_id_hash_u32(s_ui_scope_prefix(ctx), parent->id);
  row_id = s_ui_id_hash_u32(row_id, LDK_UI_ITEM_LAYOUT_HORIZONTAL);
  token->row_id = s_ui_id_hash_u32(row_id, parent->item_count);
  token->tab_first = x_array_ldk_ui_tab_focus_entry_count(ctx->tab_focus_entries);
  token->frame_index = ctx->frame_index;
  token->popup_first = s_ui_virtual_row_popup_count(ctx);
  token->revision = revision;
  token->height = height;
  token->width = parent->content_rect.w;
  token->font = ctx->font;
  token->line_height = ldk_ttf_get_line_height(ctx->font);
  const bool *disabled = x_array_ldk_ui_bool_back(ctx->disabled_stack);
  token->parent_disabled = disabled && *disabled;
  token->valid = true;

  /* One row of overscan protects the transition at the viewport edge.
   * Only vertical clipping qualifies; side-by-side overflowing children
   * are not assumed to be clipped by their parent's rectangle. */
  float y = parent->cursor.y;
  LDKUIRect clip = s_ui_current_clip_rect(ctx);
  if (!(clip.h > 0.0f) ||
      !(y + height < clip.y - height ||
        y > clip.y + clip.h + height))
    return true;

  u32 cache_index;
  LDKUILayoutItemCache *cache = s_ui_layout_item_cache_find(
      ctx, parent->id, parent->item_count, &cache_index);
  if (!cache || !cache->virtual_row ||
      !s_ui_virtual_row_cache_matches(cache->virtual_row, token) ||
      s_ui_virtual_row_interacting(ctx, cache->virtual_row, keep_alive_id))
    return true;

  /* Copy before submission; no pointer into the cache is kept across
   * layout-array operations. Preserve the exact parent request and
   * measured extent that the real row produced in the previous frame. */
  LDKUIVirtualRowCache row = *cache->virtual_row;
  LDKUILayoutRequest request = s_ui_layout_request_make(
      LDK_UI_ITEM_LAYOUT_HORIZONTAL, row.requested_size, 0.0f, false);
  request.has_height = true;
  request.height = ldk_ui_px(height);
  LDKUIRect rect;
  LDKUIId id;
  if (!s_ui_layout_rect_from_request(ctx, request, &rect, &id))
    return true;

  LDKUIRect measured = rect;
  measured.w = row.requested_size.w;
  measured.h = row.requested_size.h;
  s_ui_measure_entry_set_at(ctx, ctx->last_measure_entry_index, measured);
  s_ui_layout_expand_bounding_rect(parent, measured);
  ctx->last_rect = rect;
  ctx->last_bounding_rect = row.relative_bounds;
  ctx->last_bounding_rect.x += rect.x;
  ctx->last_bounding_rect.y += rect.y;
  ctx->last_id = row.last_id;

  for (u32 i = 0; i < row.focus_count; ++i)
    s_ui_tab_focus_register(ctx, row.focus_ids[i]);

  /* The normal parent solver will also refresh the geometry cache. */
  cache = s_ui_layout_item_cache_find(
      ctx, token->parent_id, token->item_index, &cache_index);
  if (cache && cache->virtual_row)
  {
    row.token = *token;
    *cache->virtual_row = row;
    cache->last_frame_touched = ctx->frame_index;
  }
  ctx->profile_virtual_rows_skipped += 1;
  return false;
}

LDK_API void ldk_ui_virtual_row_end(
    LDKUIContext *ctx, const LDKUIVirtualRowToken *token)
{
  if (!ctx || !token || !token->valid ||
      token->frame_index != ctx->frame_index || !ctx->current_layout ||
      ctx->current_layout->id != token->parent_id ||
      ctx->current_layout->item_count != token->item_index + 1u)
    return;

  LDKUILayout *parent = ctx->current_layout;
  LDKUILayoutItem *item = x_array_ldk_ui_layout_item_get(
      ctx->layout_items, parent->last_item_array_index);
  if (!item || item->layout_id != token->parent_id ||
      item->item_index != token->item_index ||
      item->request.type != LDK_UI_ITEM_LAYOUT_HORIZONTAL ||
      !item->request.has_height || item->request.height.mode != LDK_UI_SIZE_PIXELS ||
      item->request.height.value != token->height || item->request.has_width ||
      item->request.weight != 0.0f)
    return;

  ctx->profile_virtual_rows_built += 1;

  /* A row which opened a popup and closed it in the same frame can have
   * collected popup-child focus IDs. Never replay those IDs as row IDs. */
  if (s_ui_virtual_row_popup_blocked(ctx) ||
      s_ui_virtual_row_popup_count(ctx) != token->popup_first)
    return;

  u32 tab_end = x_array_ldk_ui_tab_focus_entry_count(ctx->tab_focus_entries);
  if (tab_end < token->tab_first ||
      tab_end - token->tab_first > LDK_UI_VIRTUAL_ROW_MAX_FOCUS)
    return;

  LDKUIVirtualRowCache row = {0};
  row.token = *token;
  row.requested_size = item->request.min_size;
  row.relative_bounds = ctx->last_bounding_rect;
  row.relative_bounds.x -= ctx->last_rect.x;
  row.relative_bounds.y -= ctx->last_rect.y;
  row.last_id = ctx->last_id;
  row.focus_count = tab_end - token->tab_first;
  LDKUIId window_id = ctx->current_window ? ctx->current_window->id : 0;
  for (u32 i = 0; i < row.focus_count; ++i)
  {
    LDKUITabFocusEntry *entry = x_array_ldk_ui_tab_focus_entry_get(
        ctx->tab_focus_entries, token->tab_first + i);
    if (!entry || entry->window_id != window_id || !entry->item_id)
      return;
    row.focus_ids[i] = entry->item_id;
  }

  /* Allocate/update the usual layout cache now; the parent solver updates
   * its rect at end_layout, exactly like a nonvirtual row. */
  LDKUILayoutItemCache *cache = s_ui_layout_item_cache_get_or_create(
      ctx, token->parent_id, token->item_index, &item->cache_array_index);
  if (cache)
  {
    /* Keep opt-in state out of the hot geometry cache for ordinary
     * widgets. Allocate only when a row is first successfully recorded. */
    if (!cache->virtual_row)
      cache->virtual_row = malloc(sizeof(*cache->virtual_row));
    if (cache->virtual_row)
      *cache->virtual_row = row;
  }
}

//------------------------------------------------------------
// Layout public API
//------------------------------------------------------------

static void s_ui_begin_layout(LDKUIContext *ctx, LDKUILayoutDirection direction)
{
  LDKUIItemType item_type;

  if (ctx == NULL)
  {
    return;
  }

  s_ui_layout_prepare_frame(ctx);

  item_type = direction == LDK_UI_LAYOUT_VERTICAL
                  ? LDK_UI_ITEM_LAYOUT_VERTICAL
                  : LDK_UI_ITEM_LAYOUT_HORIZONTAL;

  if (ctx->current_layout == NULL)
  {
    LDKUIRect rect = ctx->viewport;
    LDKUIId id =
        s_ui_id_make_in_scope(ctx, (u32)item_type, ctx->root_item_count);
    ctx->root_item_count += 1;
    s_ui_layout_push_with_id(ctx, direction, rect, rect, UINT32_MAX, id);
    return;
  }

  LDKUISize min_size = {0.0f, 0.0f};

  if (direction == LDK_UI_LAYOUT_HORIZONTAL)
  {
    min_size.h = LDK_UI_DEFAULT_CONTROL_HEIGHT;
  }
  else
  {
    min_size.w = LDK_UI_DEFAULT_CONTROL_HEIGHT;
  }

  LDKUILayoutRequest request =
      s_ui_layout_request_make(item_type, min_size, 1.0f, false);
  LDKUIRect rect = {0};
  LDKUIId id = 0;
  u32 measure_entry_index;
  LDKUIRect bounding_rect;

  if (!s_ui_layout_rect_from_request(ctx, request, &rect, &id))
  {
    return;
  }

  measure_entry_index = ctx->last_measure_entry_index;
  bounding_rect = ctx->last_bounding_rect;

  s_ui_layout_push_with_id(
      ctx, direction, rect, bounding_rect, measure_entry_index, id);
}

void ldk_ui_begin_vertical(LDKUIContext *ctx)
{
  s_ui_begin_layout(ctx, LDK_UI_LAYOUT_VERTICAL);
}

void ldk_ui_begin_horizontal(LDKUIContext *ctx)
{
  s_ui_begin_layout(ctx, LDK_UI_LAYOUT_HORIZONTAL);
}

void ldk_ui_end(LDKUIContext *ctx)
{
  s_ui_layout_pop(ctx);
}

void ldk_ui_end_vertical(LDKUIContext *ctx)
{
  ldk_ui_end(ctx);
}

void ldk_ui_end_horizontal(LDKUIContext *ctx)
{
  ldk_ui_end(ctx);
}

