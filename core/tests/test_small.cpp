// The small copies are opened with another decoder, and compared with what was written.
#include "photoframe/exif.h"
#include "photoframe/png.h"
#include "photoframe/render.h"
#include "photoframe/small.h"
#include "test_util.h"
#include <cmath>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include "stb_image.h"

using namespace pf;

struct Sample {
  Size size;
  std::vector<uint8_t> rgb;
  uint8_t *row(int y) { return rgb.data() + size_t(y) * size.w * 3; }
};

static Sample open(const uint8_t *data, size_t bytes) {
  Sample picture;
  int parts = 0;
  uint8_t *pixels = stbi_load_from_memory(data, int(bytes), &picture.size.w, &picture.size.h, &parts, 3);
  if (pixels)
    picture.rgb.assign(pixels, pixels + size_t(picture.size.w) * picture.size.h * 3);
  stbi_image_free(pixels);
  return picture;
}

// Soft colors with a sharp edge, as in a photo; or only its first corner.
static Sample scene(Size size, Size whole) {
  Sample picture = {size, std::vector<uint8_t>(size_t(size.w) * size.h * 3)};
  for (int y = 0; y < size.h; y++)
    for (int x = 0; x < size.w; x++) {
      uint8_t *p = picture.row(y) + x * 3;
      const float u = float(x) / float(whole.w), v = float(y) / float(whole.h);
      const bool inside = (u - 0.5f) * (u - 0.5f) + (v - 0.4f) * (v - 0.4f) < 0.06f;
      p[0] = uint8_t(inside ? 220 : 255 * u), p[1] = uint8_t(inside ? 60 : 255 * v), p[2] = uint8_t(inside ? 40 : 255 * (1 - u));
    }
  return picture;
}

static Sample scene(Size size) { return scene(size, size); }

static double difference(const Sample &a, const Sample &b) { // root mean square
  double sum = 0;
  for (size_t i = 0; i < a.rgb.size(); i++)
    sum += double(a.rgb[i] - b.rgb[i]) * (a.rgb[i] - b.rgb[i]);
  return std::sqrt(sum / double(a.rgb.size()));
}

static void test_writer() {
  for (const Size size : {Size{640, 480}, Size{37, 21}, Size{16, 16}, Size{1, 1}, Size{17, 48}, Size{2, 33}}) {
    Sample picture = scene(size, {640, 480});
    JpegWriter writer;
    CHECK(writer.begin(size, 6, 90) == Status::Ok);
    for (int y = 0; y < size.h; y++)
      writer.push(picture.row(y));
    CHECK(writer.finish() == Status::Ok);
    const Sample read = open(writer.data(), writer.bytes());
    CHECK(read.size == size && read_exif(writer.data(), writer.bytes()).orientation == 6);
    if (read.size == size)
      CHECK_MSG(difference(picture, read) < 4, "%dx%d: %.2f", size.w, size.h, difference(picture, read));
  }

  // Pure colors and noise: every kind of value, and nothing beyond the memory.
  for (const int quality : {1, 50, 100}) {
    const Size size = {64, 64};
    Sample noise = {size, std::vector<uint8_t>(64 * 64 * 3)};
    uint32_t seed = 1;
    for (uint8_t &value : noise.rgb)
      seed = seed * 1103515245 + 12345, value = seed >> 16 & 1 ? 255 : 0;
    JpegWriter writer;
    CHECK(writer.begin(size, 1, quality) == Status::Ok);
    for (int y = 0; y < 64; y++)
      writer.push(noise.row(y));
    const Status status = writer.finish();
    CHECK_MSG(status == Status::Ok || (quality == 100 && status == Status::OutOfMemory), "quality %d: %s", quality, to_string(status));
    CHECK(status != Status::Ok || open(writer.data(), writer.bytes()).size == size);
  }

  JpegWriter writer;
  CHECK(writer.begin({0, 5}) == Status::BadArgument && writer.begin({5, 5}, 1, 0) == Status::BadArgument);
  CHECK(writer.begin({8, 8}) == Status::Ok && writer.finish() == Status::BadPhoto);
}

static void test_size() {
  CHECK((small_size({4000, 3000}) == Size{640, 480}) && (small_size({3000, 4000}) == Size{480, 640}));
  CHECK((small_size({600, 480}) == Size{600, 480}) && (small_size({100, 50}) == Size{100, 50}));
  CHECK((small_size({10000, 1000}) == Size{1920, 192}) && (small_size({1, 30000}) == Size{1, 1920}));
}

static void test_copy() {
  Sample large = scene({1600, 1200}), expected = scene({640, 480});
  SmallCopy copy;
  CHECK(copy.begin({3200, 2400}, large.size, 3) == Status::Ok); // as if the decoder had halved it
  for (int y = 0; y < large.size.h; y++)
    copy.push(large.row(y));
  CHECK(copy.finish() == Status::Ok);
  const Sample read = open(copy.file().data(), copy.file().bytes());
  CHECK(read.size == expected.size && difference(read, expected) < 8);
  CHECK_MSG(copy.file().bytes() < 60000, "%zu bytes", copy.file().bytes());

  const std::vector<uint8_t> png = read_file(TEST_DATA "/png/rgb-8.png");
  MemoryReader source(png.data(), png.size());
  CHECK(!png.empty() && shrink_png(source, copy) == Status::Ok);
  CHECK((open(copy.file().data(), copy.file().bytes()).size == Size{97, 61}));
  MemoryReader half(png.data(), png.size() / 2);
  CHECK(shrink_png(half, copy) != Status::Ok);
}

static void test_thumbnail() {
  Sample picture = scene({160, 120});
  JpegWriter inner;
  CHECK(inner.begin(picture.size, 1) == Status::Ok);
  for (int y = 0; y < 120; y++)
    inner.push(picture.row(y));
  CHECK(inner.finish() == Status::Ok);

  // EXIF with the orientation in the first table, and the thumbnail in the second one.
  const auto make = [&](uint32_t from, uint32_t bytes) {
    std::vector<uint8_t> tiff = {'I', 'I', 42, 0, 8, 0, 0, 0};
    const auto number = [&](uint32_t v, int count) {
      for (int i = 0; i < count; i++)
        tiff.push_back(uint8_t(v >> (8 * i)));
    };
    const auto entry = [&](int tag, int kind, uint32_t value) { number(tag, 2), number(kind, 2), number(1, 4), number(value, 4); };
    number(1, 2), entry(0x0112, 3, 8), number(26, 4);
    number(2, 2), entry(0x0201, 4, from), entry(0x0202, 4, bytes), number(0, 4);
    tiff.insert(tiff.end(), inner.data(), inner.data() + inner.bytes());
    const size_t size = tiff.size() + 8;
    std::vector<uint8_t> file = {0xFF, 0xD8, 0xFF, 0xE0, 0, 10, 'J', 'F', 'I', 'F', 0, 0, 0, 0,
                                 0xFF, 0xE1, uint8_t(size >> 8), uint8_t(size), 'E', 'x', 'i', 'f', 0, 0};
    file.insert(file.end(), tiff.begin(), tiff.end());
    return file;
  };
  const uint32_t start = 26 + 2 + 2 * 12 + 4, bytes = uint32_t(inner.bytes());
  Buffer<uint8_t> found;
  const std::vector<uint8_t> good = make(start, bytes);
  MemoryReader source(good.data(), good.size());
  CHECK(read_thumbnail(source, found) && read_exif(found.data(), found.size()).orientation == 8);
  const Sample read = open(found.data(), found.size());
  CHECK(read.size == picture.size && difference(read, picture) < 8);

  // Damaged files: no thumbnail, and no reads beyond the end.
  for (const auto &[from, length] : {std::pair<uint32_t, uint32_t>{start + 1, bytes}, {start, bytes + 1}, {0xFFFFFFF0, bytes}, {start, 0xFFFFFFFF}, {start, 0}}) {
    const std::vector<uint8_t> bad = make(from, length);
    MemoryReader reader(bad.data(), bad.size());
    CHECK(!read_thumbnail(reader, found));
  }
  for (size_t size = 0; size < good.size(); size += 7) {
    const std::vector<uint8_t> cut(good.begin(), good.begin() + long(size));
    MemoryReader reader(cut.data(), cut.size());
    CHECK(!read_thumbnail(reader, found));
  }
}

// A screen divided into four parts, seen from the wall, whatever the way the frame is turned.
static void test_converted() {
  const uint8_t corners[] = {kWhite, kRed, kBlue, kBlack};
  for (const char *id : {"GDEP073E01", "GDEB0709E01", "GDEY075T7"})
    for (uint8_t rotation = 0; rotation < 4; rotation++) {
      const Panel &panel = *find_panel(id);
      const bool color = panel.mode == ColorMode::SixColor;
      const Size view = panel.viewer(rotation);
      Frame frame;
      CHECK(frame.create(panel) == Status::Ok);
      for (int y = 0; y < view.h; y++)
        for (int x = 0; x < view.w; x++) {
          const Point p = to_native({x, y}, panel.native(), rotation);
          const uint8_t ink = corners[(y * 2 / view.h) * 2 + x * 2 / view.w];
          frame.set(p.x, p.y, color ? ink : (ink == kWhite ? kWhite : ((x ^ y) & 1 ? kWhite : kBlack)));
        }
      JpegWriter copy;
      CHECK(shrink_frame(frame, rotation, panel, copy) == Status::Ok);
      Sample small = open(copy.data(), copy.bytes());
      const uint8_t turn = read_exif(copy.data(), copy.bytes()).orientation;
      const Size upright = upright_size(small.size, turn);
      CHECK(std::min(small.size.w, small.size.h) >= 160 && std::min(small.size.w, small.size.h) < 200 && (upright.w > upright.h) == (view.w > view.h));
      // The middle of each part, turned as EXIF says.
      for (int i = 0; i < 4; i++) {
        const int x = upright.w * (1 + 2 * (i % 2)) / 4, y = upright.h * (1 + 2 * (i / 2)) / 4;
        const Point at = turn == 1 ? Point{x, y} : turn == 3 ? Point{small.size.w - 1 - x, small.size.h - 1 - y}
                         : turn == 6 ? Point{y, small.size.h - 1 - x} : Point{small.size.w - 1 - y, x};
        const uint8_t *p = small.row(at.y) + at.x * 3;
        const int expected[4][3] = {{247, 247, 247}, {198, 44, 37}, {78, 116, 210}, {64, 41, 68}};
        for (int k = 0; k < 3; k++) {
          const int wanted = color ? expected[i][k] : (i ? 181 : 247);
          CHECK_MSG(std::abs(p[k] - wanted) < (color ? 14 : 18), // dots of two by two do not divide by three
                    "%s, rotation %d, part %d, %d: %d", id, rotation, i, k, p[k]);
        }
      }
    }
}

int main() {
  test_converted();
  test_writer();
  test_size();
  test_copy();
  test_thumbnail();
  return test_result();
}
