#include "photoframe/small.h"
#include "photoframe/png.h"
#include "photoframe/progressive.h"
#include <algorithm>
#include <cmath>

namespace pf {

Size small_size(Size stored, int shortest) {
  const int longest = 4 * shortest; // for very long panoramas
  const int least = std::min(stored.w, stored.h), most = std::max(stored.w, stored.h);
  if (least <= 0 || (least <= shortest && most <= longest))
    return stored;
  const bool by_long = int64_t(most) * shortest > int64_t(least) * longest;
  const int to = by_long ? longest : shortest, from = by_long ? most : least;
  const auto scaled = [=](int side) { return std::max(1, int((int64_t(side) * to + from / 2) / from)); };
  return {scaled(stored.w), scaled(stored.h)};
}

Status SmallCopy::begin(Size stored, Size rows, uint8_t orientation) {
  const Size target = size_for(stored);
  const Status status = writer_.begin(target, orientation);
  return status != Status::Ok ? status
                              : resampler_.begin(rows, {0, 0, rows.w, rows.h}, target,
                                                 [](void *self, int, const uint8_t *rgb) { static_cast<JpegWriter *>(self)->push(rgb); }, &writer_);
}

Status shrink_png(Reader &file, SmallCopy &copy) {
  Png png;
  Status status = png.open(file);
  if (status == Status::Ok)
    status = copy.begin(png.size(), png.size(), png.orientation());
  if (status == Status::Ok)
    status = png.decode(SmallCopy::push, &copy);
  return status == Status::Ok ? copy.finish() : status;
}

Status shrink_progressive(Reader &file, SmallCopy &copy) {
  ProgressiveJpeg jpeg;
  Status status = jpeg.open(file);
  if (status != Status::Ok)
    return status;
  const Size target = copy.size_for(jpeg.size());
  int detail = 1;
  while (detail < 8 && (jpeg.scaled(detail).w < target.w || jpeg.scaled(detail).h < target.h))
    detail++;
  do {
    const Size size = jpeg.scaled(detail);
    if ((status = jpeg.reserve(detail, {0, 0, size.w, size.h})) == Status::Ok)
      status = copy.begin(jpeg.size(), size, jpeg.orientation());
  } while (status == Status::OutOfMemory && --detail > 0);
  if (status == Status::Ok)
    status = jpeg.decode(SmallCopy::push, &copy);
  return status == Status::Ok ? copy.finish() : status;
}

// ---- Photos already converted ----

static float to_linear(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }
static float from_linear(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f; }

Status shrink_frame(const Frame &frame, uint8_t rotation, const Panel &panel, JpegWriter &copy) {
  constexpr uint8_t kTurns[4] = {1, 8, 3, 6}; // EXIF, for the rotations of the frame
  constexpr int kSteps = 1024;
  // The paper of the panel is gray when measured, but the eye takes it as white.
  constexpr float kPaper = 0.93f;
  const Palette &palette = panel.measured ? *panel.measured : *panel.ideal;
  const InkColor &white = palette.find(kWhite);
  float inks[16][3] = {};
  for (int i = 0; i < palette.count; i++) {
    const InkColor &ink = palette.colors[i];
    const uint8_t from[3] = {ink.r, ink.g, ink.b}, paper[3] = {white.r, white.g, white.b};
    for (int k = 0; k < 3; k++)
      inks[ink.ink][k] = std::min(1.0f, to_linear(from[k] / 255.0f) / to_linear(paper[k] / 255.0f) * kPaper);
  }
  uint8_t shades[kSteps];
  for (int i = 0; i < kSteps; i++)
    shades[i] = uint8_t(from_linear(float(i) / (kSteps - 1)) * 255 + 0.5f);

  const int part = std::max(1, std::min(frame.width(), frame.height()) / kThumbnailSide);
  const Size size = {frame.width() / part, frame.height() / part};
  Buffer<float> sums;
  Buffer<uint8_t> row;
  if (!sums.resize(size_t(size.w) * 3) || !row.resize(sums.size()))
    return Status::OutOfMemory;
  const Status status = copy.begin(size, kTurns[rotation & 3], 80);
  if (status != Status::Ok)
    return status;
  const float scale = float(kSteps - 1) / float(part * part);
  for (int y = 0; y < size.h; y++) {
    std::fill(sums.data(), sums.data() + sums.size(), 0.0f);
    for (int dy = 0; dy < part; dy++)
      for (int x = 0; x < size.w * part; x++) {
        const float *ink = inks[frame.get(x, y * part + dy) & 15];
        float *sum = &sums[size_t(x / part) * 3];
        for (int k = 0; k < 3; k++)
          sum[k] += ink[k];
      }
    for (size_t i = 0; i < row.size(); i++)
      row[i] = shades[std::min(kSteps - 1, int(sums[i] * scale + 0.5f))];
    copy.push(row.data());
  }
  return copy.finish();
}

} // namespace pf
