#include "photo.h"
#include <algorithm>
#include <fstream>
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

static std::vector<uint8_t> read_bytes(const std::filesystem::path &file, size_t limit) {
  std::ifstream in(file, std::ios::binary | std::ios::ate);
  if (!in)
    return {};
  std::vector<uint8_t> data(std::min(size_t(in.tellg()), limit));
  in.seekg(0);
  in.read(reinterpret_cast<char *>(data.data()), std::streamsize(data.size()));
  return data;
}

bool is_photo(const std::filesystem::path &file) {
  std::string ext = file.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
  return ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".bmp";
}

bool probe_photo(const std::filesystem::path &file, Photo &photo) {
  int channels;
  if (!stbi_info(file.string().c_str(), &photo.stored.w, &photo.stored.h, &channels))
    return false;
  const std::vector<uint8_t> start = read_bytes(file, 256 * 1024);
  photo.exif = pf::read_exif(start.data(), start.size()).orientation;
  return true;
}

bool load_photo(const std::filesystem::path &file, bool, Photo &photo) {
  const std::vector<uint8_t> data = read_bytes(file, SIZE_MAX);
  int channels;
  uint8_t *pixels = stbi_load_from_memory(data.data(), int(data.size()), &photo.stored.w, &photo.stored.h, &channels, 4);
  if (!pixels)
    return false;
  const pf::ExifInfo info = pf::read_exif(data.data(), data.size());
  photo.exif = info.orientation;
  photo.taken = info.taken;
  const size_t count = size_t(photo.stored.w) * photo.stored.h;
  photo.rgb.resize(count * 3);
  for (size_t i = 0; i < count; i++) // transparent parts become white
    for (int k = 0; k < 3; k++) {
      const uint8_t *p = pixels + i * 4;
      photo.rgb[i * 3 + k] = uint8_t((p[k] * p[3] + 255 * (255 - p[3]) + 127) / 255);
    }
  stbi_image_free(pixels);
  return true;
}
