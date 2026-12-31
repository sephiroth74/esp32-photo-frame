#include "photoframe/frame.h"
#include <cstring>

namespace pf {

Status Frame::create(const Panel &panel) { return create(panel.width, panel.height, pixel_format(panel.mode)); }

Status Frame::create(int width, int height, PixelFormat format) {
  if (width <= 0 || height <= 0)
    return Status::BadArgument;
  width_ = width;
  height_ = height;
  format_ = format;
  stride_ = stride_for(width, format);
  if (!data_.resize(stride_ * height))
    return Status::OutOfMemory;
  fill(kWhite);
  return Status::Ok;
}

void Frame::fill(uint8_t ink) {
  const uint8_t value = format_ == PixelFormat::Color4 ? (ink << 4) | ink : (ink == kBlack ? 0x00 : 0xFF);
  std::memset(data_.data(), value, data_.size());
}

} // namespace pf
