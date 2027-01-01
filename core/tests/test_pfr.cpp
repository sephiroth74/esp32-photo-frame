// .pfr1 format: round trip, damaged files, version 1. Plus EXIF reading.
#include "photoframe/exif.h"
#include "photoframe/pfr.h"
#include "test_util.h"

using namespace pf;
using Bytes = std::vector<uint8_t>;

static const uint8_t kColors[] = {kBlack, kWhite, kYellow, kRed, kBlue, kGreen};

static void paint(Frame &frame) {
  for (int y = 0; y < frame.height(); y++)
    for (int x = 0; x < frame.width(); x++)
      frame.set(x, y, frame.format() == PixelFormat::Color4 ? kColors[(x * 7 + y * 3) % 6] : (x * y / 5) & 1);
}

static Bytes encode(const Frame &frame, uint8_t rotation) {
  Buffer<uint8_t> out;
  CHECK(pfr_encode(frame, pfr_header_for(frame, rotation), out));
  return Bytes(out.data(), out.data() + out.size());
}

// Reads a file in blocks of chunk bytes.
static Status decode(const Bytes &file, Frame &frame, size_t chunk = 4096, const Panel *panel = nullptr, PfrHeader *header = nullptr) {
  PfrReader reader(frame, panel);
  for (size_t at = 0; at < file.size(); at += chunk)
    if (reader.feed(&file[at], file.size() - at < chunk ? file.size() - at : chunk) != Status::Ok)
      break;
  if (header)
    *header = reader.header();
  return reader.finish();
}

static bool same(const Frame &a, const Frame &b) {
  return a.bytes() == b.bytes() && a.width() == b.width() && std::memcmp(a.data(), b.data(), a.bytes()) == 0;
}

// Fixes the header CRC after a change, to reach the checks that follow.
static void fix_header(Bytes &file, size_t header_len) {
  const uint32_t crc = crc32(file.data(), header_len - 4);
  for (int i = 0; i < 4; i++)
    file[header_len - 4 + i] = uint8_t(crc >> (8 * i));
}

static void test_round_trip() {
  CHECK(crc32(reinterpret_cast<const uint8_t *>("123456789"), 9) == 0xCBF43926);
  for (size_t p = 0; const Panel *panel = panel_at(p); p++) {
    Frame frame;
    CHECK(frame.create(*panel) == Status::Ok);
    paint(frame);
    const Bytes file = encode(frame, uint8_t(p + 1));
    CHECK(file.size() == 32 + frame.bytes() + 4);
    for (size_t chunk : {size_t(1), size_t(7), size_t(31), size_t(33), size_t(1000), file.size()}) {
      Frame copy;
      PfrHeader header;
      CHECK(decode(file, copy, chunk, panel, &header) == Status::Ok);
      CHECK(same(frame, copy) && header.rotation == p + 1 && header.version == 2);
    }
    for (size_t q = 0; const Panel *other = panel_at(q); q++) {
      Frame copy;
      const bool fits = other->width == panel->width && other->height == panel->height && other->mode == panel->mode;
      CHECK(decode(file, copy, 512, other) == (fits ? Status::Ok : Status::WrongPanel));
    }
  }
}

static void test_damaged() {
  Frame frame, copy;
  CHECK(frame.create(37, 11, PixelFormat::Color4) == Status::Ok); // odd width: half a byte of padding
  paint(frame);
  const Bytes good = encode(frame, 0);
  CHECK(decode(good, copy) == Status::Ok && same(frame, copy));

  for (size_t len = 0; len < good.size(); len++) // file cut at every point
    CHECK(decode(Bytes(good.begin(), good.begin() + len), copy) == Status::Truncated);
  for (size_t i = 0; i < good.size(); i++) // one damaged byte at every point
    for (uint8_t flip : {0x01, 0x80, 0xFF}) {
      Bytes bad = good;
      bad[i] ^= flip;
      CHECK_MSG(decode(bad, copy) != Status::Ok, "byte %zu", i);
    }

  Bytes bad = good;
  bad[0] ^= 1;
  CHECK(decode(bad, copy) == Status::BadMagic);
  bad = good, bad[4] = 3;
  CHECK(decode(bad, copy) == Status::BadVersion);
  bad = good, bad[9] ^= 1;
  CHECK(decode(bad, copy) == Status::BadHeaderCrc);
  bad = good, bad[11] = 4, fix_header(bad, 32);
  CHECK(decode(bad, copy) == Status::BadHeader);
  bad = good, bad[13] ^= 1, fix_header(bad, 32); // wrong data length
  CHECK(decode(bad, copy) == Status::BadHeader);
  bad = good, bad[17] = 0, fix_header(bad, 32); // colors declared as 1 bit
  CHECK(decode(bad, copy) == Status::BadHeader);
  bad = good, bad[7] = bad[8] = 0, fix_header(bad, 32);
  CHECK(decode(bad, copy) == Status::BadHeader);
  bad = good, bad[40] = 0x47; // 4 and 7 are not inks
  CHECK(decode(bad, copy) == Status::BadPixel);
  bad = good, bad.back() ^= 1;
  CHECK(decode(bad, copy) == Status::BadPayloadCrc);
  PfrHeader header;
  CHECK(pfr_read_header(good.data(), good.size(), header) == Status::Ok && header.origin == 0);
  header.origin = 0xC0FFEE42;
  uint8_t start[kPfrV2HeaderSize];
  pfr_write_header(header, start);
  CHECK(pfr_read_header(start, sizeof(start), header) == Status::Ok && header.origin == 0xC0FFEE42);
  bad = good, bad.push_back(0); // one extra byte at the end does no harm
  CHECK(decode(bad, copy) == Status::Ok);
}

static void test_details() {
  Frame frame, copy;
  CHECK(frame.create(37, 11, PixelFormat::Color4) == Status::Ok);
  paint(frame);
  PfrHeader header = pfr_header_for(frame, 1), read;
  header.drawn = kDateDrawn;
  PfrDetails details, found;
  const std::string longest = std::string(254, 'x') + "é.jpg"; // the accent would be cut in half
  CHECK(details.add("Città di mare.jpg", {2025, 8, 14, 4}) && details.add(longest.c_str(), {}) && !details.add("three.jpg", {}));
  for (int count = 0; count <= 2; count++) {
    details.count = count;
    Buffer<uint8_t> out;
    CHECK(pfr_encode(frame, header, out, details));
    const Bytes file(out.data(), out.data() + out.size());
    for (size_t chunk : {size_t(1), size_t(1000)})
      CHECK(decode(file, copy, chunk, nullptr, &read) == Status::Ok && same(frame, copy) && read.drawn == kDateDrawn);
    MemoryReader reader(file.data(), file.size());
    CHECK(pfr_read_info(reader, read, found) == Status::Ok && found.count == count && read.rotation == 1);
    for (int i = 0; i < count; i++)
      CHECK((found.photos[i].taken == Date{i ? 0 : 2025, i ? 0 : 8, i ? 0 : 14, 0}) &&
            (i ? std::string(found.photos[i].file) == std::string(254, 'x') : found.photos[i] == details.photos[i]));
    // Damaged or missing details do not prevent the photo from being seen.
    for (size_t at = read.file_size(); at < file.size(); at++) {
      Bytes bad = file;
      bad[at] ^= 0x11;
      MemoryReader damaged(bad.data(), bad.size()), cut(bad.data(), at);
      CHECK(decode(bad, copy) == Status::Ok && pfr_read_info(damaged, read, found) == Status::Ok && found.count == 0);
      CHECK(pfr_read_info(cut, read, found) == Status::Ok && found.count == 0);
    }
  }
  // The thumbnail comes after the details, if there are any.
  const Bytes jpeg = {0xFF, 0xD8, 1, 2, 3, 0xFF, 0xD9};
  for (int count = 0; count <= 2; count += 2) {
    details.count = count;
    Buffer<uint8_t> out, small;
    CHECK(pfr_encode(frame, header, out, details, {jpeg.data(), jpeg.size()}));
    CHECK(decode(Bytes(out.data(), out.data() + out.size()), copy) == Status::Ok && same(frame, copy));
    MemoryReader reader(out.data(), out.size()), cut(out.data(), out.size() - 1);
    CHECK(pfr_read_info(reader, read, found) == Status::Ok && found.count == count && read.thumbnail_len == jpeg.size());
    CHECK(pfr_read_thumbnail(reader, read, small) && Bytes(small.data(), small.data() + small.size()) == jpeg);
    CHECK(!pfr_read_thumbnail(cut, read, small) && small.size() == 0);
  }
  const Bytes large(70000, 0xFF); // it does not fit: the photo is written without
  Buffer<uint8_t> out, small;
  CHECK(pfr_encode(frame, header, out, details, {large.data(), large.size()}));
  MemoryReader without(out.data(), out.size());
  CHECK(pfr_read_info(without, read, found) == Status::Ok && found.count == 2 && !pfr_read_thumbnail(without, read, small));

  // Lengths that lead out of the block, with the right CRC.
  for (const Bytes &inside : {Bytes{1}, Bytes{1, 0, 0, 0, 0, 9, 'a'}, Bytes{2, 0, 0, 0, 0, 1, 'a'}, Bytes{3, 0, 0, 0, 0, 0}, Bytes{0, 0}}) {
    Bytes file = encode(frame, 0), last = inside;
    const uint32_t crc = crc32(last.data(), last.size());
    for (int i = 0; i < 4; i++)
      last.push_back(uint8_t(crc >> (8 * i)));
    file[23] = uint8_t(last.size());
    fix_header(file, 32);
    file.insert(file.end(), last.begin(), last.end());
    MemoryReader reader(file.data(), file.size());
    CHECK(pfr_read_info(reader, read, found) == Status::Ok && found.count == 0);
  }
  MemoryReader nothing(nullptr, 0);
  CHECK(pfr_read_info(nothing, read, found) != Status::Ok);
  const Bytes old = read_file(TEST_DATA "/default-v1.pfr1");
  MemoryReader first_version(old.data(), old.size());
  CHECK(pfr_read_info(first_version, read, found) == Status::Ok && read.version == 1 && !read.drawn && found.count == 0);
}

static void test_version_1() {
  // Small image built by hand: 1 byte per pixel, 21-byte header.
  const uint8_t values[] = {0x00, 0xFF, 0xFC, 0xE0, 0x03, 0x1C};
  Bytes file = {0x31, 0x52, 0x46, 0x50, 1, 21, 0, 6, 0, 2, 0, 3, 1, 12, 0, 0, 0, 0, 0, 0, 0};
  fix_header(file, 21);
  for (int i = 0; i < 12; i++)
    file.push_back(values[(i * 5) % 6]);
  const uint32_t crc = crc32(&file[21], 12);
  for (int i = 0; i < 4; i++)
    file.push_back(uint8_t(crc >> (8 * i)));
  for (size_t chunk : {size_t(1), size_t(5), size_t(100)}) {
    Frame frame;
    PfrHeader header;
    CHECK(decode(file, frame, chunk, nullptr, &header) == Status::Ok && header.version == 1 && header.rotation == 3);
    for (int i = 0; i < 12; i++)
      CHECK(frame.get(i % 6, i / 6) == kColors[(i * 5) % 6]);
  }
  Frame frame;
  Bytes bad = file;
  bad[25] = 0x42;
  CHECK(decode(bad, frame) == Status::BadPixel);

  // The image of the old firmware opens and becomes an identical v2 file, half the size.
  const Bytes old = read_file(TEST_DATA "/default-v1.pfr1");
  CHECK(old.size() == 384025);
  Frame first, second;
  PfrHeader header;
  const Panel *panel = find_panel("GDEP073E01");
  CHECK(decode(old, first, 1000, panel, &header) == Status::Ok && header.version == 1);
  const Bytes converted = encode(first, header.rotation);
  CHECK(converted.size() == 192036);
  CHECK(decode(converted, second, 1000, panel) == Status::Ok && same(first, second));
  int used[8] = {};
  for (int y = 0; y < first.height(); y++)
    for (int x = 0; x < first.width(); x++)
      used[first.get(x, y)]++;
  CHECK(used[kWhite] > 0 && used[kBlack] > 0);
}

// --- EXIF ---

struct ExifWriter {
  bool little;
  Bytes tiff;
  void put(uint32_t v, int bytes) {
    for (int i = 0; i < bytes; i++)
      tiff.push_back(uint8_t(v >> (8 * (little ? i : bytes - 1 - i))));
  }
  void entry(uint16_t tag, uint16_t type, uint32_t count, uint32_t value) {
    put(tag, 2), put(type, 2), put(count, 4);
    if (type == 3)
      put(value, 2), put(0, 2);
    else
      put(value, 4);
  }
};

static Bytes jpeg_with_exif(bool little, int orientation, const char *date) {
  ExifWriter w{little, {}};
  w.tiff = little ? Bytes{'I', 'I', '*', 0} : Bytes{'M', 'M', 0, '*'};
  w.put(8, 4);
  w.put(2, 2); // main table at 8
  w.entry(0x0112, 3, 1, orientation);
  w.entry(0x8769, 4, 1, 38);
  w.put(0, 4);
  w.put(1, 2); // EXIF table at 38
  w.entry(0x9003, 2, 20, 56);
  w.put(0, 4);
  w.tiff.insert(w.tiff.end(), date, date + 20); // at 56
  Bytes jpeg = {0xFF, 0xD8, 0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0, 0xFF, 0xE1};
  const size_t size = 2 + 6 + w.tiff.size();
  jpeg.push_back(uint8_t(size >> 8)), jpeg.push_back(uint8_t(size));
  for (char c : {'E', 'x', 'i', 'f', '\0', '\0'})
    jpeg.push_back(uint8_t(c));
  jpeg.insert(jpeg.end(), w.tiff.begin(), w.tiff.end());
  jpeg.insert(jpeg.end(), {0xFF, 0xDA, 0, 2});
  return jpeg;
}

static void test_exif() {
  for (bool little : {true, false})
    for (int o = 1; o <= 8; o++) {
      const Bytes file = jpeg_with_exif(little, o, "2025:08:14 18:30:00");
      const ExifInfo info = read_exif(file.data(), file.size());
      CHECK(info.orientation == o && (info.taken == Date{2025, 8, 14, 0}));
    }
  const Bytes odd = jpeg_with_exif(true, 9, "    :  :     :  :  ");
  const ExifInfo info = read_exif(odd.data(), odd.size());
  CHECK(info.orientation == 1 && info.taken.year == 0);
  // Files cut or damaged at every point: AddressSanitizer shows whether it reads out of bounds.
  const Bytes good = jpeg_with_exif(false, 6, "2025:08:14 18:30:00");
  for (size_t len = 0; len <= good.size(); len++) {
    const Bytes cut(good.begin(), good.begin() + len);
    const ExifInfo i = read_exif(cut.data(), cut.size());
    CHECK(i.orientation >= 1 && i.orientation <= 8);
  }
  for (size_t at = 0; at < good.size(); at++)
    for (int v = 0; v < 256; v += 15) {
      Bytes bad = good;
      bad[at] = uint8_t(v);
      const ExifInfo i = read_exif(bad.data(), bad.size());
      CHECK(i.orientation >= 1 && i.orientation <= 8 && i.taken.month >= 0 && i.taken.month <= 12);
    }
}

int main() {
  test_round_trip();
  test_damaged();
  test_details();
  test_version_1();
  test_exif();
  return test_result();
}
