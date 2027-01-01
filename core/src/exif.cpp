#include "photoframe/exif.h"
#include "photoframe/jpeg_writer.h"
#include "photoframe/png.h"
#include <cstring>

namespace pf {

namespace {

// TIFF block inside EXIF. Every read checks the limits: the file may be damaged or crafted on purpose.
struct Tiff {
  const uint8_t *data;
  size_t len;
  bool little;

  uint32_t get(size_t at, int bytes) const {
    if (at > len || len - at < size_t(bytes))
      return 0;
    uint32_t v = 0;
    for (int i = 0; i < bytes; i++)
      v |= uint32_t(data[at + i]) << (8 * (little ? i : bytes - 1 - i));
    return v;
  }
  // Position of entry tag in the table starting at ifd; 0 if missing.
  size_t find(size_t ifd, uint16_t tag) const {
    const int count = ifd ? int(get(ifd, 2)) : 0;
    for (int i = 0; i < count; i++) {
      const size_t entry = ifd + 2 + size_t(i) * 12;
      if (entry + 12 > len)
        return 0;
      if (get(entry, 2) == tag)
        return entry;
    }
    return 0;
  }
};

int digits(const uint8_t *s, int count) {
  int v = 0;
  for (int i = 0; i < count; i++) {
    if (s[i] < '0' || s[i] > '9')
      return 0;
    v = v * 10 + s[i] - '0';
  }
  return v;
}

void read_date(const Tiff &tiff, size_t entry, ExifInfo &info) {
  if (!entry || tiff.get(entry + 2, 2) != 2 || tiff.get(entry + 4, 4) < 10)
    return;
  const size_t at = tiff.get(entry + 8, 4); // "2025:08:14 18:30:00"
  if (at > tiff.len || tiff.len - at < 10)
    return;
  const uint8_t *s = tiff.data + at;
  const int year = digits(s, 4), month = digits(s + 5, 2), day = digits(s + 8, 2);
  if (year >= 1800 && month >= 1 && month <= 12 && day >= 1 && day <= 31)
    info.taken = {year, month, day, 0};
}

} // namespace

ExifInfo read_exif_block(const uint8_t *data, size_t len) {
  ExifInfo info;
  if (len < 8 || (std::memcmp(data, "II*\0", 4) != 0 && std::memcmp(data, "MM\0*", 4) != 0))
    return info;
  const Tiff tiff = {data, len, data[0] == 'I'};
  const size_t main = tiff.get(4, 4);
  if (const size_t entry = tiff.find(main, 0x0112)) {
    const uint32_t v = tiff.get(entry + 8, 2);
    if (v >= 1 && v <= 8)
      info.orientation = uint8_t(v);
  }
  if (const size_t entry = tiff.find(main, 0x8769)) // date taken; the modification date (0x0132) can be misleading
    read_date(tiff, tiff.find(tiff.get(entry + 8, 4), 0x9003), info);
  return info;
}

ExifInfo read_exif(const uint8_t *data, size_t len) {
  if (len < 4 || data[0] != 0xFF || data[1] != 0xD8)
    return {};
  size_t at = 2;
  while (at + 4 <= len && data[at] == 0xFF) {
    const uint8_t marker = data[at + 1];
    const size_t size = size_t(data[at + 2]) << 8 | data[at + 3];
    if (marker == 0xDA || size < 2) // the pixels start here, or damaged segment
      break;
    if (marker == 0xE1 && size >= 8 && at + 10 <= len && std::memcmp(data + at + 4, "Exif\0\0", 6) == 0) {
      const size_t end = at + 2 + size < len ? at + 2 + size : len;
      return read_exif_block(data + at + 10, end - at - 10);
    }
    at += 2 + size;
  }
  return {};
}

bool read_thumbnail(Reader &file, Buffer<uint8_t> &jpeg) {
  uint8_t head[10];
  if (!file.seek(0) || file.read(head, 2) != 2 || head[0] != 0xFF || head[1] != 0xD8)
    return false;
  for (size_t at = 2;;) {
    if (!file.seek(at) || file.read(head, 10) != 10 || head[0] != 0xFF)
      return false;
    const uint8_t marker = head[1];
    const size_t size = size_t(head[2]) << 8 | head[3];
    if (marker < 0xE0 || size < 8) // it comes before everything else
      return false;
    at += 2 + size;
    if (marker != 0xE1 || std::memcmp(head + 4, "Exif\0\0", 6) != 0)
      continue;
    Buffer<uint8_t> data;
    if (!data.resize(size - 8) || file.read(data.data(), data.size()) != data.size() || data.size() < 8)
      return false;
    const ExifInfo info = read_exif_block(data.data(), data.size());
    const Tiff tiff = {data.data(), data.size(), data[0] == 'I'};
    const size_t main = tiff.get(4, 4), second = tiff.get(main + 2 + size_t(tiff.get(main, 2)) * 12, 4);
    const size_t start = tiff.find(second, 0x0201), length = tiff.find(second, 0x0202);
    const size_t from = start ? tiff.get(start + 8, 4) : 0, bytes = length ? tiff.get(length + 8, 4) : 0;
    if (bytes < 4 || from > data.size() || data.size() - from < bytes || data[from] != 0xFF || data[from + 1] != 0xD8)
      return false;
    uint8_t turn[kTurnBytes];
    write_turn(info.orientation, turn);
    if (!jpeg.resize(bytes + kTurnBytes))
      return false;
    std::memcpy(jpeg.data(), data.data() + from, 2);
    std::memcpy(jpeg.data() + 2, turn, kTurnBytes);
    std::memcpy(jpeg.data() + 2 + kTurnBytes, data.data() + from + 2, bytes - 2);
    return true;
  }
}

bool read_info(Reader &file, PhotoInfo &info) {
  constexpr size_t kMostExif = 16 * 1024; // the orientation is at the start, before the thumbnail
  constexpr int kMostFilling = 64;         // bytes, in a good file there are none or very few
  int filling = 0;
  bool found = false; // only the first EXIF block counts
  info = {};
  if (is_png(file)) {
    Png png;
    if (png.open(file) != Status::Ok)
      return false;
    info = {png.size(), png.orientation(), png.taken()};
    return true;
  }
  uint8_t head[9];
  if (!file.seek(0) || file.read(head, 2) != 2 || head[0] != 0xFF || head[1] != 0xD8)
    return false;
  for (size_t at = 2;;) {
    if (!file.seek(at) || file.read(head, 4) != 4 || head[0] != 0xFF)
      return false;
    const uint8_t marker = head[1];
    if (marker == 0xFF) {
      if (++filling > kMostFilling)
        return false;
      at++;
      continue;
    }
    const size_t size = size_t(head[2]) << 8 | head[3];
    if (marker == 0xDA || marker == 0xD9 || size < 2) // the pixels start here, and the size was not there
      return false;
    if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
      if (size < 7 || file.read(head, 5) != 5)
        return false;
      info.stored = {head[3] << 8 | head[4], head[1] << 8 | head[2]};
      return info.stored.w > 0 && info.stored.h > 0;
    }
    if (marker == 0xE1 && !found && size > 8 && file.read(head, 6) == 6 && std::memcmp(head, "Exif\0\0", 6) == 0) {
      found = true;
      Buffer<uint8_t> data;
      if (data.resize(size - 8 < kMostExif ? size - 8 : kMostExif)) {
        const ExifInfo exif = read_exif_block(data.data(), file.read(data.data(), data.size()));
        info.orientation = exif.orientation, info.taken = exif.taken;
      }
    }
    at += 2 + size;
  }
}

} // namespace pf
