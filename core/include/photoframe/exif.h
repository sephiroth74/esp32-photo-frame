// The two EXIF values we need: how to turn the photo upright and when it was taken.
#pragma once
#include "photoframe/base.h"

namespace pf {

struct ExifInfo {
  uint8_t orientation = 1;         // 1..8
  int year = 0, month = 0, day = 0; // 0 = unknown date
};

// data: the start of a JPEG file. EXIF sits in the first 64 KB. Missing or damaged data leaves the default values.
ExifInfo read_exif(const uint8_t *data, size_t len);

} // namespace pf
