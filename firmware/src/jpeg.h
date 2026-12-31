// Converts JPEG photos on the board, a few rows at a time. platformio.ini sets, for every board and panel:
//
//   JPEG_ENABLED       0 where the memory is not enough: the frame then only shows .pfr1 files, already converted elsewhere
//   JPEG_MOST_BYTES    larger files and photos are skipped
//   JPEG_MOST_PIXELS
#pragma once
#include "photoframe/reader.h"
#include "photoframe/render.h"

constexpr bool kJpegEnabled = JPEG_ENABLED;

// Draws the photo on a frame already created for the panel. The orientation written in the photo replaces options.exif.
// Whatever goes wrong, the photo has to be skipped and the frame drawn again.
pf::Status render_jpeg(pf::Reader &file, const pf::Panel &panel, const pf::RenderOptions &options, pf::Frame &frame);
