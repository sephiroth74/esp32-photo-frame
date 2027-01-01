#include "board/photo.h"

#if HAS_PHOTOS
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
  void (*push)(void *, const uint8_t *) = nullptr;
  void *context = nullptr;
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
        self.push(self.context, self.strip.data() + size_t(y) * self.width * 3);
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
struct PlainJpeg {
  Decoder decoder;
  Rows rows;
  Size size;
  uint8_t orientation = 1;
  bool progressive = false;

  Status open(Reader &file) {
    if (!decoder.jpeg)
      return Status::OutOfMemory;
    JPEGDEC &jpeg = *decoder.jpeg;
    if (!jpeg.open(&file, int(file.size()), close_file, read_file, seek_file, Rows::draw))
      return Status::BadPhoto;
    size = {jpeg.getWidth(), jpeg.getHeight()};
    progressive = jpeg.getJPEGType() == JPEG_MODE_PROGRESSIVE;
    const int exif = jpeg.getOrientation();
    orientation = exif >= 1 && exif <= 8 ? uint8_t(exif) : 1;
    return Status::Ok;
  }
  Size reduced(int parts) const { return {(size.w + parts - 1) / parts, (size.h + parts - 1) / parts}; }

  // The rows are as wide as reduced(parts). parts: 1, 2, 4 or 8.
  Status decode(int parts, void (*push)(void *, const uint8_t *), void *context) {
    rows.width = reduced(parts).w, rows.height = reduced(parts).h;
    rows.push = push, rows.context = context;
    if (!rows.strip.resize(size_t(rows.width) * 3 * Rows::kMost))
      return Status::OutOfMemory;
    decoder.jpeg->setPixelType(RGB8888);
    decoder.jpeg->setUserPointer(&rows);
    const int scale = parts == 8 ? JPEG_SCALE_EIGHTH : (parts == 4 ? JPEG_SCALE_QUARTER : (parts == 2 ? JPEG_SCALE_HALF : 0));
    const bool decoded = decoder.jpeg->decode(0, 0, scale);
    decoder.jpeg->close();
    return decoded ? Status::Ok : Status::BadPhoto;
  }
};

Status render_plain(Reader &file, const Panel &panel, RenderOptions options, Frame &frame, bool &progressive) {
  PlainJpeg jpeg;
  Status status = jpeg.open(file);
  progressive = jpeg.progressive;
  if (status != Status::Ok || progressive)
    return status;
  options.exif = jpeg.orientation;
  const Size upright = upright_size(jpeg.size, options.exif);
  options.dest = photo_area(panel, jpeg.size, options); // now: the size of the reduced photo is rounded
  // Decoding at half size is much faster, and loses nothing visible when the photo has to shrink that much anyway.
  const int parts = upright.w >= options.dest.w * 2 && upright.h >= options.dest.h * 2 ? 2 : 1;
  Renderer renderer;
  status = renderer.begin(panel, jpeg.reduced(parts), options, frame);
  if (status == Status::Ok)
    status = jpeg.decode(parts, [](void *to, const uint8_t *rgb) { static_cast<Renderer *>(to)->push(rgb); }, &renderer);
  return status == Status::Ok && !renderer.complete() ? Status::BadPhoto : status;
}

Status shrink_plain(Reader &file, SmallCopy &copy, bool &progressive) {
  PlainJpeg jpeg;
  Status status = jpeg.open(file);
  progressive = jpeg.progressive;
  if (status != Status::Ok || progressive)
    return status;
  const Size target = copy.size_for(jpeg.size);
  int parts = 8;
  while (parts > 1 && (jpeg.reduced(parts).w < target.w || jpeg.reduced(parts).h < target.h))
    parts /= 2;
  status = copy.begin(jpeg.size, jpeg.reduced(parts), jpeg.orientation);
  if (status == Status::Ok)
    status = jpeg.decode(parts, SmallCopy::push, &copy);
  return status == Status::Ok ? copy.finish() : status;
}

} // namespace

Status render_photo(Reader &file, const Panel &panel, const RenderOptions &options, Frame &frame) {
  if (is_png(file))
    return render_png(file, panel, options, frame);
  bool progressive = false;
  const Status status = render_plain(file, panel, options, frame, progressive);
  if (!progressive)
    return status;
  return file.seek(0) ? render_progressive(file, panel, options, frame) : Status::ReadFailed;
}

Status shrink_photo(Reader &file, SmallCopy &copy) {
  if (is_png(file))
    return shrink_png(file, copy);
  bool progressive = false;
  const Status status = shrink_plain(file, copy, progressive);
  if (!progressive)
    return status;
  return file.seek(0) ? shrink_progressive(file, copy) : Status::ReadFailed;
}

#else

pf::Status render_photo(pf::Reader &, const pf::Panel &, const pf::RenderOptions &, pf::Frame &) {
  return pf::Status::UnsupportedPhoto;
}
pf::Status shrink_photo(pf::Reader &, pf::SmallCopy &) { return pf::Status::UnsupportedPhoto; }

#endif
