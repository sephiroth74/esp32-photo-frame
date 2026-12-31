// Lettura delle foto. photo_mac.mm usa le librerie di sistema (HEIC, volti), photo_portable.cpp stb_image.
#pragma once
#include "photoframe/exif.h"
#include "photoframe/render.h"
#include <filesystem>
#include <vector>

struct Photo {
  pf::Size stored; // come nel file, prima di raddrizzarla
  uint8_t exif = 1;
  std::vector<uint8_t> rgb;
  pf::RectF faces; // zona che contiene tutti i volti; vuota se non ce ne sono
};

bool is_photo(const std::filesystem::path &file);
// Solo dimensioni e orientamento, senza decodificare.
bool probe_photo(const std::filesystem::path &file, Photo &photo);
bool load_photo(const std::filesystem::path &file, bool find_faces, Photo &photo);
