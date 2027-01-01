// Reading photos. photo_mac.mm uses the system libraries (HEIC, faces), photo_portable.cpp uses stb_image.
#pragma once
#include "photoframe/exif.h"
#include "photoframe/render.h"
#include <filesystem>
#include <vector>

struct Photo {
  pf::Size stored; // as in the file, before turning it upright
  uint8_t exif = 1;
  std::vector<uint8_t> rgb;
  pf::Date taken; // year 0 = unknown
  pf::RectF faces; // area containing all the faces; empty if there are none
};

bool is_photo(const std::filesystem::path &file);
// Only size and orientation, without decoding.
bool probe_photo(const std::filesystem::path &file, Photo &photo);
bool load_photo(const std::filesystem::path &file, bool find_faces, Photo &photo);
