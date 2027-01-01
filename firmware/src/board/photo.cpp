#include "board/photo.h"

#if HAS_PHOTOS
#include "photoframe/exif.h"
#include "photoframe/png.h"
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

bool too_large(Size photo) { return int64_t(photo.w) * photo.h > PHOTO_MOST_PIXELS; }

int32_t read_file(JPEGFILE *file, uint8_t *to, int32_t bytes) {
  const size_t count = bytes > 0 ? static_cast<Reader *>(file->fHandle)->read(to, size_t(bytes)) : 0;
  file->iPos += int32_t(count);
  return int32_t(count);
}

int32_t seek_file(JPEGFILE *file, int32_t position) {
  if (position < 0 || !static_cast<Reader *>(file->fHandle)->seek(size_t(position)))
    return -1;
  return file->iPos = position;
}

void close_file(void *) {} // whoever opened the file closes it

// Plain JPEGs, sent from top to bottom. Progressive ones are left to the other decoder.
Status render_plain(Reader &file, const Panel &panel, RenderOptions options, Frame &frame, bool &progressive) {
  Decoder decoder;
  Rows rows;
  if (!decoder.jpeg)
    return Status::OutOfMemory;
  JPEGDEC &jpeg = *decoder.jpeg;
  if (!jpeg.open(&file, int(file.size()), close_file, read_file, seek_file, Rows::draw))
    return Status::BadPhoto;
  const Size stored = {jpeg.getWidth(), jpeg.getHeight()};
  if (too_large(stored))
    return Status::PhotoTooLarge;
  progressive = jpeg.getJPEGType() == JPEG_MODE_PROGRESSIVE;
  if (progressive)
    return Status::Ok;

  const int orientation = jpeg.getOrientation();
  options.exif = orientation >= 1 && orientation <= 8 ? uint8_t(orientation) : 1;
  const Size upright = upright_size(stored, options.exif);
  options.dest = photo_area(panel, stored, options); // now: the size of the reduced photo is rounded
  const Size target = {options.dest.w, options.dest.h};
  // Decoding at half size is much faster, and loses nothing visible when the photo has to shrink that much anyway.
  const bool half = upright.w >= target.w * 2 && upright.h >= target.h * 2;
  rows.width = half ? (stored.w + 1) / 2 : stored.w;
  rows.height = half ? (stored.h + 1) / 2 : stored.h;

  const Status status = rows.strip.resize(size_t(rows.width) * 3 * Rows::kMost)
                            ? rows.renderer.begin(panel, {rows.width, rows.height}, options, frame)
                            : Status::OutOfMemory;
  if (status != Status::Ok)
    return status;
  jpeg.setPixelType(RGB8888);
  jpeg.setUserPointer(&rows);
  const bool decoded = jpeg.decode(0, 0, half ? JPEG_SCALE_HALF : 0);
  jpeg.close();
  return decoded && rows.renderer.complete() ? Status::Ok : Status::BadPhoto;
}

} // namespace

Status render_photo(Reader &file, const Panel &panel, const RenderOptions &options, Frame &frame) {
  if (file.size() > PHOTO_MOST_BYTES)
    return Status::PhotoTooLarge;
  if (is_png(file)) {
    PhotoShape shape;
    return read_shape(file, shape) && too_large(shape.stored) ? Status::PhotoTooLarge : render_png(file, panel, options, frame);
  }
  bool progressive = false;
  const Status status = render_plain(file, panel, options, frame, progressive);
  if (!progressive)
    return status;
  return file.seek(0) ? render_progressive(file, panel, options, frame) : Status::ReadFailed;
}

#else

pf::Status render_photo(pf::Reader &, const pf::Panel &, const pf::RenderOptions &, pf::Frame &) {
  return pf::Status::UnsupportedPhoto;
}

#endif
