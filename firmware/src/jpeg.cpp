#include "jpeg.h"
#include <JPEGDEC.h>
#include <algorithm>
#include <esp_heap_caps.h>
#include <new>

using namespace pf;

namespace {

// Collects the blocks given by the decoder into rows, and passes them on.
struct Rows {
  static constexpr int kMost = 16; // rows of the tallest block
  Renderer renderer;
  Buffer<uint8_t> strip;
  int width = 0, height = 0;

  static int draw(JPEGDRAW *block) {
    Rows &self = *static_cast<Rows *>(block->pUser);
    const auto *source = reinterpret_cast<const uint8_t *>(block->pPixels);
    const int columns = std::min(block->iWidthUsed, self.width - block->x), rows = std::min(block->iHeight, self.height - block->y);
    for (int y = 0; y < rows; y++) {
      const uint8_t *from = source + size_t(y) * block->iWidth * 4;
      uint8_t *to = self.strip.data() + (size_t(y) * self.width + block->x) * 3;
      for (int x = 0; x < columns; x++, from += 4, to += 3)
        to[0] = from[0], to[1] = from[1], to[2] = from[2];
    }
    if (block->x + columns >= self.width)
      for (int y = 0; y < rows; y++)
        self.renderer.push(self.strip.data() + size_t(y) * self.width * 3);
    return 1;
  }
};

// The decoder must stay in internal memory to be fast.
struct Decoder {
  JPEGDEC *jpeg = nullptr;
  Decoder() {
    if (void *block = heap_caps_malloc(sizeof(JPEGDEC), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT))
      jpeg = new (block) JPEGDEC();
  }
  ~Decoder() {
    if (jpeg)
      jpeg->~JPEGDEC();
    heap_caps_free(jpeg);
  }
};

} // namespace

JpegStatus render_jpeg(const uint8_t *data, size_t bytes, const Panel &panel, RenderOptions options, Frame &frame) {
  Decoder decoder;
  Rows rows;
  if (!decoder.jpeg)
    return JpegStatus::OutOfMemory;
  JPEGDEC &jpeg = *decoder.jpeg;
  if (!jpeg.openFLASH(data, int(bytes), Rows::draw))
    return JpegStatus::Unreadable;
  if (jpeg.getJPEGType() == JPEG_MODE_PROGRESSIVE)
    return JpegStatus::Progressive;

  const int orientation = jpeg.getOrientation();
  options.exif = orientation >= 1 && orientation <= 8 ? uint8_t(orientation) : 1;
  const Size stored = {jpeg.getWidth(), jpeg.getHeight()}, upright = upright_size(stored, options.exif);
  const Size target = options.dest.empty() ? panel.viewer(options.rotation) : Size{options.dest.w, options.dest.h};
  // Decoding at half size is much faster, and loses nothing visible when the photo has to shrink that much anyway.
  const bool half = upright.w >= target.w * 2 && upright.h >= target.h * 2;
  rows.width = half ? (stored.w + 1) / 2 : stored.w;
  rows.height = half ? (stored.h + 1) / 2 : stored.h;

  const Status status = rows.strip.resize(size_t(rows.width) * 3 * Rows::kMost)
                            ? rows.renderer.begin(panel, {rows.width, rows.height}, options, frame)
                            : Status::OutOfMemory;
  if (status != Status::Ok)
    return status == Status::OutOfMemory ? JpegStatus::OutOfMemory : JpegStatus::Unreadable;
  jpeg.setPixelType(RGB8888);
  jpeg.setUserPointer(&rows);
  const bool decoded = jpeg.decode(0, 0, half ? JPEG_SCALE_HALF : 0);
  jpeg.close();
  return decoded && rows.renderer.complete() ? JpegStatus::Ok : JpegStatus::Unreadable;
}
