// Small copies of the photos, for the pages: a phone would take a minute to receive a whole one from the frame.
#pragma once
#include "photoframe/frame.h"
#include "photoframe/jpeg_writer.h"
#include "photoframe/panel.h"
#include "photoframe/reader.h"
#include "photoframe/resample.h"

namespace pf {

constexpr int kPreviewSide = 480, kThumbnailSide = 160; // pixels, the shortest side

// Smaller photos stay as they are.
Size small_size(Size stored, int shortest = kPreviewSide);

class SmallCopy {
public:
  explicit SmallCopy(int shortest = kPreviewSide) : shortest_(shortest) {}
  Size size_for(Size stored) const { return small_size(stored, shortest_); }
  // stored: the size of the photo; rows: that of the rows that will arrive, which the decoder may have already reduced.
  // orientation: EXIF. It is written in the copy, which is not turned.
  Status begin(Size stored, Size rows, uint8_t orientation);
  void push(const uint8_t *rgb) { resampler_.push(rgb); }
  static void push(void *self, const uint8_t *rgb) { static_cast<SmallCopy *>(self)->push(rgb); }
  Status finish() { return writer_.finish(); } // BadPhoto if some rows are missing
  const JpegWriter &file() const { return writer_; }

private:
  int shortest_;
  Resampler resampler_;
  JpegWriter writer_;
};

// From the file to the copy. Plain JPEG photos need the decoder of the board.
Status shrink_png(Reader &file, SmallCopy &copy);
Status shrink_progressive(Reader &file, SmallCopy &copy);

// The thumbnail of a photo already converted, with the colors that the inks have next to a white wall. The same picture,
// smaller, as the eye sees it from far away: the dots of the inks become shades. rotation: as in the .pfr1 file.
Status shrink_frame(const Frame &frame, uint8_t rotation, const Panel &panel, JpegWriter &copy);

} // namespace pf
