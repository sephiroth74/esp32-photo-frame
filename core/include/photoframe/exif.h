// What can be known about a JPEG or PNG photo without decoding it: size, how to turn it upright and when it was taken.
#pragma once
#include "photoframe/reader.h"

namespace pf {

struct ExifInfo {
  uint8_t orientation = 1; // 1..8
  Date taken;              // without the day of the week
};

// data: the start of a JPEG file. EXIF sits in the first 64 KB. Missing or damaged data leaves the default values.
ExifInfo read_exif(const uint8_t *data, size_t len);
// The same, when the EXIF data is already separated from the rest.
ExifInfo read_exif_block(const uint8_t *data, size_t len);

struct PhotoInfo {
  Size stored;             // as it is in the file
  uint8_t orientation = 1; // EXIF, 1..8
  Date taken;              // from EXIF, year 0 = unknown
};
// Reads only the start of the file, jumping over what is not needed. false if it cannot be opened.
bool read_info(Reader &file, PhotoInfo &info);

// The tiny picture that phones and cameras write inside their JPEG photos, as a file that says how to turn it. false if there
// is none. Its shape may be different, with black bands around.
bool read_thumbnail(Reader &file, Buffer<uint8_t> &jpeg);

} // namespace pf
