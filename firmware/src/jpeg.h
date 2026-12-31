// Converts JPEG photos on the board, a few rows at a time. platformio.ini sets, for every board and panel:
//
//   JPEG_ENABLED       0 where the memory is not enough: the frame then only shows .pfr1 files, already converted elsewhere
//   JPEG_MOST_BYTES    larger files and photos are skipped
//   JPEG_MOST_PIXELS
#pragma once
#include "photoframe/render.h"

constexpr bool kJpegEnabled = JPEG_ENABLED;

enum class JpegStatus : uint8_t {
  Ok,
  Unreadable, // damaged, or not a JPEG
  TooLarge,   // beyond the limits of the board
  OutOfMemory,
  Disabled,
};

const char *to_string(JpegStatus status);

// Draws the photo on a frame already created for the panel. The orientation written in the photo replaces options.exif.
// Whatever goes wrong, the photo has to be skipped and the frame drawn again.
JpegStatus render_jpeg(const uint8_t *data, size_t bytes, const pf::Panel &panel, pf::RenderOptions options, pf::Frame &frame);
