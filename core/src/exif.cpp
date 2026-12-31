#include "photoframe/exif.h"
#include <cstring>

namespace pf {

namespace {

// Blocco TIFF dentro l'EXIF. Ogni lettura controlla i limiti: il file può essere rovinato o costruito apposta.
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
  // Posizione della voce tag nella tabella che inizia in ifd; 0 se manca.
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
    info.year = year, info.month = month, info.day = day;
}

ExifInfo read_tiff(const uint8_t *data, size_t len) {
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
  if (const size_t entry = tiff.find(main, 0x8769)) // data dello scatto; quella di modifica (0x0132) può ingannare
    read_date(tiff, tiff.find(tiff.get(entry + 8, 4), 0x9003), info);
  return info;
}

} // namespace

ExifInfo read_exif(const uint8_t *data, size_t len) {
  if (len < 4 || data[0] != 0xFF || data[1] != 0xD8)
    return {};
  size_t at = 2;
  while (at + 4 <= len && data[at] == 0xFF) {
    const uint8_t marker = data[at + 1];
    const size_t size = size_t(data[at + 2]) << 8 | data[at + 3];
    if (marker == 0xDA || size < 2) // iniziano i pixel, o segmento rovinato
      break;
    if (marker == 0xE1 && size >= 8 && at + 10 <= len && std::memcmp(data + at + 4, "Exif\0\0", 6) == 0) {
      const size_t end = at + 2 + size < len ? at + 2 + size : len;
      return read_tiff(data + at + 10, end - at - 10);
    }
    at += 2 + size;
  }
  return {};
}

} // namespace pf
