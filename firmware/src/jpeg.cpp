#include "jpeg.h"

const char *to_string(JpegStatus status) {
  switch (status) {
  case JpegStatus::Ok: return "ok";
  case JpegStatus::Unreadable: return "damaged, or not a JPEG";
  case JpegStatus::TooLarge: return "too large for this board";
  case JpegStatus::OutOfMemory: return "not enough memory";
  case JpegStatus::Disabled: return "this board only shows .pfr1 files";
  }
  return "?";
}

#if JPEG_ENABLED
#include "photoframe/progressive.h"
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

struct Memory {
  const uint8_t *data;
  size_t left;
  static size_t read(void *context, uint8_t *to, size_t bytes) {
    Memory &self = *static_cast<Memory *>(context);
    bytes = std::min(bytes, self.left);
    memcpy(to, self.data, bytes);
    self.data += bytes, self.left -= bytes;
    return bytes;
  }
};

JpegStatus from(Status status) {
  if (status == Status::Ok)
    return JpegStatus::Ok;
  return status == Status::OutOfMemory ? JpegStatus::OutOfMemory : JpegStatus::Unreadable;
}

// Plain JPEGs, sent from top to bottom. Progressive ones are left to the other decoder.
JpegStatus render_plain(const uint8_t *data, size_t bytes, const Panel &panel, RenderOptions options, Frame &frame,
                        bool &progressive) {
  Decoder decoder;
  Rows rows;
  if (!decoder.jpeg)
    return JpegStatus::OutOfMemory;
  JPEGDEC &jpeg = *decoder.jpeg;
  if (!jpeg.openFLASH(data, int(bytes), Rows::draw))
    return JpegStatus::Unreadable;
  const Size stored = {jpeg.getWidth(), jpeg.getHeight()};
  if (int64_t(stored.w) * stored.h > JPEG_MOST_PIXELS)
    return JpegStatus::TooLarge;
  progressive = jpeg.getJPEGType() == JPEG_MODE_PROGRESSIVE;
  if (progressive)
    return JpegStatus::Ok;

  const int orientation = jpeg.getOrientation();
  options.exif = orientation >= 1 && orientation <= 8 ? uint8_t(orientation) : 1;
  const Size upright = upright_size(stored, options.exif);
  const Size target = options.dest.empty() ? panel.viewer(options.rotation) : Size{options.dest.w, options.dest.h};
  // Decoding at half size is much faster, and loses nothing visible when the photo has to shrink that much anyway.
  const bool half = upright.w >= target.w * 2 && upright.h >= target.h * 2;
  rows.width = half ? (stored.w + 1) / 2 : stored.w;
  rows.height = half ? (stored.h + 1) / 2 : stored.h;

  const Status status = rows.strip.resize(size_t(rows.width) * 3 * Rows::kMost)
                            ? rows.renderer.begin(panel, {rows.width, rows.height}, options, frame)
                            : Status::OutOfMemory;
  if (status != Status::Ok)
    return from(status);
  jpeg.setPixelType(RGB8888);
  jpeg.setUserPointer(&rows);
  const bool decoded = jpeg.decode(0, 0, half ? JPEG_SCALE_HALF : 0);
  jpeg.close();
  return decoded && rows.renderer.complete() ? JpegStatus::Ok : JpegStatus::Unreadable;
}

} // namespace

JpegStatus render_jpeg(const uint8_t *data, size_t bytes, const Panel &panel, RenderOptions options, Frame &frame) {
  if (bytes > JPEG_MOST_BYTES)
    return JpegStatus::TooLarge;
  bool progressive = false;
  const JpegStatus status = render_plain(data, bytes, panel, options, frame, progressive);
  if (!progressive)
    return status;
  Memory file = {data, bytes};
  return from(render_progressive(Memory::read, &file, panel, options, frame));
}

#else

JpegStatus render_jpeg(const uint8_t *, size_t, const pf::Panel &, pf::RenderOptions, pf::Frame &) { return JpegStatus::Disabled; }

#endif
