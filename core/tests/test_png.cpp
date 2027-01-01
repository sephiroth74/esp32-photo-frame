// The files and the expected CRCs come from reference/png.py.
#include "photoframe/exif.h"
#include "photoframe/pfr.h"
#include "photoframe/png.h"
#include "test_util.h"

using namespace pf;

constexpr int kWidth = 97, kHeight = 61;

static std::vector<uint8_t> picture(const std::string &name) { return read_file(TEST_DATA "/png/" + name + ".png"); }

static Status decode(const std::vector<uint8_t> &file, std::vector<uint8_t> &rgb) {
  struct Rows {
    std::vector<uint8_t> &rgb;
    size_t width;
  };
  MemoryReader source(file.data(), file.size());
  Png png;
  rgb.clear();
  const Status status = png.open(source);
  if (status != Status::Ok)
    return status;
  Rows rows = {rgb, size_t(png.size().w)};
  return png.decode(
      [](void *context, const uint8_t *row) {
        Rows &to = *static_cast<Rows *>(context);
        if (to.rgb.size() < 10000000)
          to.rgb.insert(to.rgb.end(), row, row + to.width * 3);
      },
      &rows);
}

static uint32_t get32(const std::vector<uint8_t> &file, size_t at) {
  return uint32_t(file[at]) << 24 | uint32_t(file[at + 1]) << 16 | uint32_t(file[at + 2]) << 8 | file[at + 3];
}
static void put32(std::vector<uint8_t> &file, size_t at, uint32_t value) {
  for (int i = 0; i < 4; i++)
    file[at + size_t(i)] = uint8_t(value >> (24 - 8 * i));
}
// Makes the CRC of every chunk right again, so that damage is not found too early.
static void sign(std::vector<uint8_t> &file) {
  for (size_t at = 8; at + 12 <= file.size();) {
    const size_t length = get32(file, at);
    if (length > file.size() || at + 12 + length > file.size())
      return;
    put32(file, at + 8 + length, crc32(&file[at + 4], length + 4));
    at += 12 + length;
  }
}

static void test_pixels() {
  const struct {
    const char *name;
    uint32_t crc;
  } cases[] = {
      {"gray-1", 0x7A588128},
      {"gray-2", 0xAFEE5628},
      {"gray-4-key", 0xB4D14EAD},
      {"gray-8", 0xB4353F82},
      {"gray-16-key", 0xEF8606AF},
      {"gray-alpha-8", 0xDEC35E8B},
      {"gray-alpha-16", 0xDEC35E8B},
      {"rgb-8", 0x2F5BE4B5},
      {"rgb-8-stored", 0x2F5BE4B5},
      {"rgb-8-paeth", 0x2F5BE4B5},
      {"rgb-8-key", 0xE645B5E6},
      {"rgb-16", 0x2F5BE4B5},
      {"rgba-8", 0x254BB536},
      {"rgba-16", 0x254BB536},
      {"palette-1", 0x3D5099C5},
      {"palette-2", 0x9C5541FF},
      {"palette-4", 0xDBE72E20},
      {"palette-8", 0xC9665558},
  };
  for (const auto &c : cases) {
    const std::vector<uint8_t> file = picture(c.name);
    std::vector<uint8_t> rgb;
    const Status status = decode(file, rgb);
    CHECK_MSG(status == Status::Ok && rgb.size() == kWidth * kHeight * 3 && crc32(rgb.data(), rgb.size()) == c.crc, "%s: %s, 0x%08X", c.name,
              to_string(status), unsigned(crc32(rgb.data(), rgb.size())));
    MemoryReader source(file.data(), file.size());
    PhotoShape shape;
    CHECK(is_png(source) && read_shape(source, shape) && (shape.stored == Size{kWidth, kHeight}));
    CHECK(shape.orientation == (std::strcmp(c.name, "rgb-16") ? 1 : 6));
  }
  std::vector<uint8_t> rgb;
  CHECK(decode(picture("interlaced"), rgb) == Status::UnsupportedPhoto);
  const std::vector<uint8_t> jpeg = read_file(TEST_DATA "/jpeg/gray.jpg");
  MemoryReader source(jpeg.data(), jpeg.size());
  CHECK(!is_png(source) && decode(jpeg, rgb) == Status::BadPhoto && decode({}, rgb) == Status::BadPhoto);
}

// The same frame as when the pixels are given directly, on every machine.
static void test_render() {
  const struct {
    const char *name, *panel;
    uint8_t rotation;
    uint32_t crc;
  } cases[] = {
      {"rgba-8", "GDEP073E01", 0, 0xFCE0F015},
      {"rgb-16", "GDEP073E01", 1, 0xE6DB9772},
      {"palette-8", "GDEB0709E01", 0, 0xF7FFA4D6},
      {"gray-2", "GDEY075T7", 2, 0xCB2D3C82},
  };
  for (const auto &c : cases) {
    const std::vector<uint8_t> file = picture(c.name);
    const Panel &panel = *find_panel(c.panel);
    RenderOptions options = suggested_options(panel);
    options.rotation = c.rotation;
    options.whole_if_turned = true;
    MemoryReader source(file.data(), file.size());
    Frame frame, expected;
    CHECK(frame.create(panel) == Status::Ok && expected.create(panel) == Status::Ok);
    CHECK(render_png(source, panel, options, frame) == Status::Ok);
    std::vector<uint8_t> rgb;
    CHECK(decode(file, rgb) == Status::Ok);
    Renderer renderer;
    options.exif = std::strcmp(c.name, "rgb-16") ? 1 : 6;
    CHECK(renderer.begin(panel, {kWidth, kHeight}, options, expected) == Status::Ok);
    for (int y = 0; y < kHeight; y++)
      renderer.push(&rgb[size_t(y) * kWidth * 3]);
    CHECK(!std::memcmp(frame.data(), expected.data(), frame.bytes()));
    CHECK_MSG(crc32(frame.data(), frame.bytes()) == c.crc, "%s: 0x%08X", c.name, unsigned(crc32(frame.data(), frame.bytes())));
  }
}

// Without enough memory: a clean failure.
static size_t g_budget;
static void *limited(size_t bytes) { return memory_in_use() + bytes > g_budget ? nullptr : std::malloc(bytes); }

static void test_memory() {
  const std::vector<uint8_t> file = picture("rgba-8");
  std::vector<uint8_t> rgb;
  const size_t before = memory_in_use();
  int good = 0, failed = 0;
  set_allocator(limited, std::free);
  for (g_budget = before + 60000; g_budget > before; g_budget -= 500) {
    const Status status = decode(file, rgb);
    CHECK(status == Status::Ok || status == Status::OutOfMemory);
    (status == Status::Ok ? good : failed)++;
    CHECK(memory_in_use() == before);
  }
  set_allocator(nullptr, nullptr);
  CHECK(good > 0 && failed > 0);
}

// Whatever the file contains: no crash, no access outside the buffers (seen by the sanitizers), and an end.
static void test_damaged() {
  std::vector<uint8_t> rgb;
  uint32_t seed = 1;
  const auto next = [&seed](size_t limit) {
    seed = seed * 1664525u + 1013904223u;
    return size_t((uint64_t(seed) * limit) >> 32);
  };
  for (const char *name : {"rgb-8", "rgb-8-stored", "rgb-8-paeth", "rgba-16", "palette-2", "gray-4-key"}) {
    const std::vector<uint8_t> file = picture(name);
    std::vector<uint8_t> whole;
    CHECK(decode(file, whole) == Status::Ok);
    for (size_t length = 0; length < file.size() - 12; length += 1 + file.size() / 500) { // without the last chunk, which is empty
      const Status status = decode({file.begin(), file.begin() + long(length)}, rgb);
      const bool only_the_end = length + 40 > file.size() && rgb == whole; // after the last row there is a checksum
      CHECK_MSG(status == Status::Truncated || status == Status::BadPhoto || (status == Status::Ok && only_the_end), "%s, %zu bytes: %s",
                name, length, to_string(status));
    }
    const std::string text(file.begin(), file.end());
    const size_t start = text.find("IDAT");
    int unsigned_good = 0, signed_good = 0;
    for (int i = 0; i < 600; i++) {
      std::vector<uint8_t> damaged = file;
      for (size_t k = 0, count = 1 + next(4); k < count; k++)
        damaged[start + next(damaged.size() - start)] = uint8_t(next(256));
      unsigned_good += decode(damaged, rgb) == Status::Ok && rgb != whole;
      if (i % 3 == 0) // the parts before the picture too
        damaged[8 + next(start)] = uint8_t(next(256));
      decode(damaged, rgb);
      sign(damaged);
      if (get32(damaged, 16) < 5000 && get32(damaged, 20) < 5000)
        signed_good += decode(damaged, rgb) == Status::Ok;
    }
    CHECK_MSG(unsigned_good == 0 && signed_good > 0 && signed_good < 600, "%s: %d, %d", name, unsigned_good, signed_good);
  }

  // Sizes that no board can open, and a picture that says it is larger than it is.
  for (const uint32_t side : {0u, 62u, 65536u, 0xFFFFFFFFu}) {
    std::vector<uint8_t> file = picture("rgb-8");
    put32(file, 20, side);
    sign(file);
    CHECK(decode(file, rgb) == (side == 65536 ? Status::PhotoTooLarge : side == 0xFFFFFFFF ? Status::PhotoTooLarge : Status::BadPhoto));
  }
  // The other way round: what follows the last row is not even read.
  std::vector<uint8_t> file = picture("rgb-8");
  put32(file, 20, 10);
  sign(file);
  CHECK(decode(file, rgb) == Status::Ok && rgb.size() == kWidth * 10 * 3);
}

int main() {
  test_pixels();
  test_render();
  test_memory();
  test_damaged();
  return test_result();
}
