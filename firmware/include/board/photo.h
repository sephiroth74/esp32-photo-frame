// Converts JPEG and PNG photos on the board, a few rows at a time. The section "photos" of the file in boards/ sets the limits:
// larger files and photos are skipped. Without that section the frame only shows .pfr1 files, already converted elsewhere.
#pragma once
#include "hardware.h"
#include "photoframe/reader.h"
#include "photoframe/render.h"

constexpr bool kConvertsPhotos = HAS_PHOTOS;

// Draws the photo on a frame already created for the panel. The orientation written in the photo replaces options.exif.
// Whatever goes wrong, the photo has to be skipped and the frame drawn again.
pf::Status render_photo(pf::Reader &file, const pf::Panel &panel, const pf::RenderOptions &options, pf::Frame &frame);
