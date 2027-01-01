// Small copies of the photos, for the pages: a phone would take a minute to receive a whole one from the frame.
#pragma once
#include "photoframe/jpeg_writer.h"
#include "photoframe/reader.h"
#include "photoframe/resample.h"

namespace pf {

// The shortest side becomes 480 pixels: enough for a preview. Smaller photos stay as they are.
Size small_size(Size stored);

class SmallCopy {
public:
  // stored: the size of the photo; rows: that of the rows that will arrive, which the decoder may have already reduced.
  // orientation: EXIF. It is written in the copy, which is not turned.
  Status begin(Size stored, Size rows, uint8_t orientation);
  void push(const uint8_t *rgb) { resampler_.push(rgb); }
  static void push(void *self, const uint8_t *rgb) { static_cast<SmallCopy *>(self)->push(rgb); }
  Status finish() { return writer_.finish(); } // BadPhoto if some rows are missing
  const JpegWriter &file() const { return writer_; }

private:
  Resampler resampler_;
  JpegWriter writer_;
};

// From the file to the copy. Plain JPEG photos need the decoder of the board.
Status shrink_png(Reader &file, SmallCopy &copy);
Status shrink_progressive(Reader &file, SmallCopy &copy);

} // namespace pf
