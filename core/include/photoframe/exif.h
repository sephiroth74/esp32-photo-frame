// What can be known about a JPEG or PNG photo without decoding it: size, how to turn it upright and when it was taken.
#pragma once
#include "photoframe/reader.h"

namespace pf {

struct ExifInfo {
  uint8_t orientation = 1;         // 1..8
  int year = 0, month = 0, day = 0; // 0 = unknown date
};

// data: the start of a JPEG file. EXIF sits in the first 64 KB. Missing or damaged data leaves the default values.
ExifInfo read_exif(const uint8_t *data, size_t len);
// The same, when the EXIF data is already separated from the rest.
ExifInfo read_exif_block(const uint8_t *data, size_t len);

struct PhotoShape {
  Size stored;             // as it is in the file
  uint8_t orientation = 1; // EXIF, 1..8
};
// Reads only the start of the file, jumping over what is not needed. false if it cannot be opened.
bool read_shape(Reader &file, PhotoShape &shape);

} // namespace pf
