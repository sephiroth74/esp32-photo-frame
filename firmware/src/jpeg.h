// Converts JPEG photos on the board, a few rows at a time.
#pragma once
#include "photoframe/render.h"

enum class JpegStatus : uint8_t {
  Ok,
  Unreadable,  // damaged, or not a JPEG
  Progressive, // the decoder only reads plain JPEGs
  OutOfMemory,
};

// Draws the photo on a frame already created for the panel. The orientation written in the photo replaces options.exif.
JpegStatus render_jpeg(const uint8_t *data, size_t bytes, const pf::Panel &panel, pf::RenderOptions options, pf::Frame &frame);
