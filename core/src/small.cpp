#include "photoframe/small.h"
#include "photoframe/png.h"
#include "photoframe/progressive.h"
#include <algorithm>

namespace pf {

Size small_size(Size stored) {
  constexpr int kShort = 480, kLong = 4 * kShort; // for very long panoramas
  const int least = std::min(stored.w, stored.h), most = std::max(stored.w, stored.h);
  if (least <= 0 || (least <= kShort && most <= kLong))
    return stored;
  const bool by_long = int64_t(most) * kShort > int64_t(least) * kLong;
  const int to = by_long ? kLong : kShort, from = by_long ? most : least;
  const auto scaled = [=](int side) { return std::max(1, int((int64_t(side) * to + from / 2) / from)); };
  return {scaled(stored.w), scaled(stored.h)};
}

Status SmallCopy::begin(Size stored, Size rows, uint8_t orientation) {
  const Size target = small_size(stored);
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
  const Size target = small_size(jpeg.size());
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

} // namespace pf
