#include "photoframe/render.h"

namespace pf {

Size upright_size(Size stored, uint8_t exif) { return exif >= 5 ? Size{stored.h, stored.w} : stored; }

static int clamp_int(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Position of the crop along one axis: center of the important area, or center of the photo.
static int crop_offset(int length, int crop, float focus_start, float focus_length, bool has_focus) {
  if (!has_focus)
    return (length - crop) / 2;
  const float middle = (focus_start + focus_length / 2) * length;
  return clamp_int(int(middle) - crop / 2, 0, length - crop);
}

Rect cover_crop(Size upright, Size target, const RectF &focus) {
  // Integer comparison and divisions: same result everywhere.
  const int64_t source_side = int64_t(upright.w) * target.h, target_side = int64_t(target.w) * upright.h;
  int w = upright.w, h = upright.h;
  if (source_side > target_side)
    w = int(target_side / target.h);
  else
    h = int(source_side / target.w);
  w = clamp_int(w, 1, upright.w);
  h = clamp_int(h, 1, upright.h);
  const bool has_focus = !focus.empty();
  return {crop_offset(upright.w, w, focus.x, focus.w, has_focus), crop_offset(upright.h, h, focus.y, focus.h, has_focus), w, h};
}

Rect contain_rect(Size viewer, Size upright) {
  const int64_t photo_side = int64_t(upright.w) * viewer.h, viewer_side = int64_t(viewer.w) * upright.h;
  int w = viewer.w, h = viewer.h;
  if (photo_side > viewer_side)
    h = clamp_int(int(viewer_side / upright.w), 1, viewer.h);
  else
    w = clamp_int(int(photo_side / upright.h), 1, viewer.w);
  return {(viewer.w - w) / 2, (viewer.h - h) / 2, w, h};
}

Rect photo_room(const Panel &panel, const RenderOptions &options) {
  const Size viewer = panel.viewer(options.rotation);
  return options.room.empty() ? Rect{0, 0, viewer.w, viewer.h} : options.room;
}

Rect photo_area(const Panel &panel, Size stored, const RenderOptions &options) {
  const Size viewer = panel.viewer(options.rotation), upright = upright_size(stored, options.exif);
  if (!options.dest.empty())
    return options.dest;
  const Rect room = photo_room(panel, options);
  if (!options.whole_if_turned || stored.w <= 0 || stored.h <= 0 || !wants_pair(viewer, upright))
    return room;
  const Rect whole = contain_rect({room.w, room.h}, upright);
  return {room.x + whole.x, room.y + whole.y, whole.w, whole.h};
}

// From the coordinates of the stored photo to those of the upright photo, up.w wide and up.h high.
static Point apply_exif(Point p, Size up, uint8_t exif) {
  switch (exif) {
  case 2: return {up.w - 1 - p.x, p.y};
  case 3: return {up.w - 1 - p.x, up.h - 1 - p.y};
  case 4: return {p.x, up.h - 1 - p.y};
  case 5: return {p.y, p.x};
  case 6: return {up.w - 1 - p.y, p.x};
  case 7: return {up.w - 1 - p.y, up.h - 1 - p.x};
  case 8: return {p.y, up.h - 1 - p.x};
  default: return p;
  }
}

// Inverse: where a crop chosen on the upright photo sits in the stored photo.
static Rect stored_rect(Rect r, Size up, uint8_t exif) {
  const int right = up.w - r.x - r.w, bottom = up.h - r.y - r.h;
  switch (exif) {
  case 2: return {right, r.y, r.w, r.h};
  case 3: return {right, bottom, r.w, r.h};
  case 4: return {r.x, bottom, r.w, r.h};
  case 5: return {r.y, r.x, r.h, r.w};
  case 6: return {r.y, right, r.h, r.w};
  case 7: return {bottom, right, r.h, r.w};
  case 8: return {bottom, r.x, r.h, r.w};
  default: return r;
  }
}

Rect source_crop(Size stored, Size target, const RenderOptions &options) {
  const Size upright = upright_size(stored, options.exif);
  return stored_rect(cover_crop(upright, target, options.focus), upright, options.exif);
}

RenderOptions suggested_options(const Panel &panel) {
  RenderOptions options;
  if (panel.mode == ColorMode::SixColor) // chosen on a real GDEP073E01: its inks are darker than those of a screen
    options.brightness = 2.2f, options.contrast = 1.6f, options.saturation = 1.2f;
  return options;
}

// Goes from 0 to 1 whatever the slope at the start is: more slope means lighter, and nothing is cut off.
// Only simple operations, so the result is the same everywhere.
static float bend(float x, float slope) { return slope * x / (1.0f + (slope - 1.0f) * x); }

// Black and white stay where they are: a simple multiplication would turn skies and snow into flat white.
static float tone(float x, float brightness, float contrast) {
  constexpr float kLeast = 0.01f;
  x = bend(x, brightness > kLeast ? brightness : kLeast);
  const float slope = 1.0f / (contrast > kLeast ? contrast : kLeast);
  return x < 0.5f ? 0.5f * bend(2.0f * x, slope) : 1.0f - 0.5f * bend(2.0f * (1.0f - x), slope);
}

Status Renderer::begin(const Panel &panel, Size stored, const RenderOptions &options, Frame &frame) {
  options_ = options;
  frame_ = &frame;
  native_ = panel.native();
  rows_ = 0;
  if (options_.exif < 1 || options_.exif > 8)
    options_.exif = 1; // invalid EXIF value: it happens, better to show the photo as it is
  options_.rotation &= 3;

  const Size viewer = panel.viewer(options_.rotation);
  options_.dest = photo_area(panel, stored, options_);
  const Rect &dest = options_.dest;
  if (stored.w <= 0 || stored.h <= 0 || dest.x < 0 || dest.y < 0 || dest.x + dest.w > viewer.w || dest.y + dest.h > viewer.h ||
      frame.width() != native_.w || frame.height() != native_.h || frame.format() != pixel_format(panel.mode))
    return Status::BadArgument;

  const Size target = {dest.w, dest.h};
  scan_ = options_.exif >= 5 ? Size{dest.h, dest.w} : target;

  if (adjusts() && !adjusted_.resize(size_t(scan_.w) * 3))
    return Status::OutOfMemory;
  for (int i = 0; i < 256; i++)
    tones_[i] = uint8_t(tone(i / 255.0f, options_.brightness, options_.contrast) * 255.0f + 0.5f);
  const Ditherer::Options dither = {options_.dither, options_.strength, panel.mode == ColorMode::BlackWhite};
  const Palette &palette = options_.palette ? *options_.palette : *panel.ideal;
  const Status status = ditherer_.begin(scan_.w, scan_.h, palette, dither, on_inks, this);
  if (status != Status::Ok)
    return status;
  return resampler_.begin(stored, source_crop(stored, target, options_), scan_, on_row, this);
}

Point Renderer::place(int x, int y) const {
  const Rect &dest = options_.dest;
  const Point p = apply_exif({x, y}, {dest.w, dest.h}, options_.exif);
  return to_native({p.x + dest.x, p.y + dest.y}, native_, options_.rotation);
}

static uint8_t to_byte(float v) { return v <= 0.0f ? 0 : (v >= 255.0f ? 255 : uint8_t(v)); }

void Renderer::on_row(void *self, int, const uint8_t *rgb) {
  Renderer &r = *static_cast<Renderer *>(self);
  if (r.adjusts()) {
    const RenderOptions &o = r.options_;
    uint8_t *out = r.adjusted_.data();
    for (int x = 0; x < r.scan_.w; x++, rgb += 3, out += 3) {
      const float c[3] = {float(r.tones_[rgb[0]]), float(r.tones_[rgb[1]]), float(r.tones_[rgb[2]])};
      const float luma = 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
      for (int k = 0; k < 3; k++)
        out[k] = to_byte(luma + (c[k] - luma) * o.saturation + 0.5f);
    }
    rgb = r.adjusted_.data();
  }
  r.ditherer_.push(rgb);
}

void Renderer::on_inks(void *self, int y, const uint8_t *inks) {
  Renderer &r = *static_cast<Renderer *>(self);
  // Along a row the step in the frame is constant.
  Point p = r.place(0, y);
  const Point next = r.place(1, y);
  const int dx = next.x - p.x, dy = next.y - p.y;
  for (int x = 0; x < r.scan_.w; x++, p.x += dx, p.y += dy)
    r.frame_->set(p.x, p.y, inks[x]);
  r.rows_++;
}

bool wants_pair(Size viewer, Size upright) {
  return viewer.w > viewer.h ? upright.h > upright.w : upright.w > upright.h;
}

int pair_gap(const Panel &panel) { return panel.ppi * 20 / 254; }

Rect pair_slot(const Rect &room, int index, int gap) {
  // The divider is taken from both halves: the original code only cut the second photo.
  if (room.w > room.h) {
    const int w = (room.w - gap) / 2;
    return {room.x + (index ? room.w - w : 0), room.y, w, room.h};
  }
  const int h = (room.h - gap) / 2;
  return {room.x, room.y + (index ? room.h - h : 0), room.w, h};
}

int day_bar_height(const Panel &panel) { return (panel.ppi * 160 + 127) / 254; }

Rect room_beside_day_bar(const Panel &panel, uint8_t rotation, bool bar_at_bottom) {
  const Size viewer = panel.viewer(rotation);
  const int bar = day_bar_height(panel);
  return {0, bar_at_bottom ? 0 : bar, viewer.w, viewer.h - bar};
}

} // namespace pf
