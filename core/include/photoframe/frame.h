// Packed image in the panel's native order: it is what a v2 .pfr1 contains and what goes to the display.
#pragma once
#include "photoframe/panel.h"

namespace pf {

class Frame {
public:
  // Allocates a white frame for the panel.
  Status create(const Panel &panel);
  Status create(int width, int height, PixelFormat format);

  int width() const { return width_; }
  int height() const { return height_; }
  PixelFormat format() const { return format_; }
  size_t stride() const { return stride_; }
  size_t bytes() const { return data_.size(); }
  uint8_t *data() { return data_.data(); }
  const uint8_t *data() const { return data_.data(); }
  const uint8_t *row(int y) const { return data_.data() + stride_ * y; }

  void fill(uint8_t ink);
  void set(int x, int y, uint8_t ink) {
    uint8_t *row = data_.data() + stride_ * y;
    if (format_ == PixelFormat::Color4) {
      uint8_t &b = row[x >> 1];
      b = x & 1 ? (b & 0xF0) | ink : (b & 0x0F) | (ink << 4);
    } else {
      const uint8_t bit = 0x80 >> (x & 7);
      row[x >> 3] = ink == kBlack ? row[x >> 3] & ~bit : row[x >> 3] | bit;
    }
  }
  uint8_t get(int x, int y) const {
    const uint8_t *row = data_.data() + stride_ * y;
    if (format_ == PixelFormat::Color4)
      return x & 1 ? row[x >> 1] & 0x0F : row[x >> 1] >> 4;
    return row[x >> 3] & (0x80 >> (x & 7)) ? kWhite : kBlack;
  }

  static size_t stride_for(int width, PixelFormat format) {
    return format == PixelFormat::Color4 ? (width + 1) / 2 : (width + 7) / 8;
  }

private:
  Buffer<uint8_t> data_;
  size_t stride_ = 0;
  int width_ = 0, height_ = 0;
  PixelFormat format_ = PixelFormat::Color4;
};

// From viewer coordinates to native coordinates. Same convention as Adafruit_GFX::setRotation().
inline Point to_native(Point p, Size native, uint8_t rotation) {
  switch (rotation & 3) {
  case 1: return {native.w - 1 - p.y, p.x};
  case 2: return {native.w - 1 - p.x, native.h - 1 - p.y};
  case 3: return {p.y, native.h - 1 - p.x};
  default: return p;
  }
}

} // namespace pf
