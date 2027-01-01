#include "photoframe/exif.h"
#include "photoframe/pfr.h"
#include "photoframe/progressive.h"
#include "test_util.h"
#include <algorithm>

using namespace pf;

constexpr int kWidth = 97, kHeight = 61;

static std::vector<uint8_t> photo(const char *name) { return read_file(std::string(TEST_DATA "/jpeg/") + name); }

// The part of the photo inside the crop.
static Status decode(const std::vector<uint8_t> &file, int detail, Rect crop, std::vector<uint8_t> &rgb) {
  struct Rows {
    std::vector<uint8_t> &rgb;
    Rect crop;
  } rows = {rgb, crop};
  MemoryReader source(file.data(), file.size());
  ProgressiveJpeg jpeg;
  Status status = jpeg.open(source);
  if (status == Status::Ok && (status = jpeg.reserve(detail, crop)) == Status::Ok)
    status = jpeg.decode(
        [](void *context, const uint8_t *row) {
          Rows &to = *static_cast<Rows *>(context);
          to.rgb.insert(to.rgb.end(), row + to.crop.x * 3, row + (to.crop.x + to.crop.w) * 3);
        },
        &rows);
  return status;
}

// Size and orientation, without opening the photo.
static void test_shape() {
  const auto read = [](const std::vector<uint8_t> &file, PhotoShape &shape) {
    MemoryReader source(file.data(), file.size());
    return read_shape(source, shape);
  };
  PhotoShape shape;
  for (const char *name : {"full-color", "half-width-color", "half-color", "gray", "rgb", "not-progressive"}) {
    const std::vector<uint8_t> file = photo((std::string(name) + ".jpg").c_str());
    CHECK_MSG(read(file, shape) && (shape.stored == Size{kWidth, kHeight}), "%s", name);
    CHECK_MSG(shape.orientation == (std::strcmp(name, "full-color") ? 1 : 6), "%s", name);
    // Cut anywhere, or with a wrong byte anywhere: no crash, and never an impossible size.
    for (size_t length = 0; length < file.size() && length < 1000; length++) {
      if (read({file.begin(), file.begin() + length}, shape))
        CHECK((shape.stored == Size{kWidth, kHeight}));
      for (uint8_t wrong : {0x00, 0xFF, 0x80}) {
        std::vector<uint8_t> damaged = file;
        damaged[length] = wrong;
        if (read(damaged, shape))
          CHECK(shape.stored.w > 0 && shape.stored.h > 0 && shape.orientation >= 1 && shape.orientation <= 8);
      }
    }
  }
  CHECK(!read({}, shape) && !read({0x89, 'P', 'N', 'G'}, shape));
  std::vector<uint8_t> filling(1000000, 0xFF);
  filling[1] = 0xD8;
  CHECK(!read(filling, shape));
}

static void test_pixels() {
  // The difference allowed is larger where the colors have fewer pixels: libjpeg blends them, this decoder does not.
  // The CRCs must be the same on every machine: whole photo, and reduced to 5/8.
  const struct {
    const char *name;
    uint8_t orientation;
    int most;
    double average;
    uint32_t whole, reduced;
  } cases[] = {
      {"full-color", 6, 4, 0.6, 0x24F547EA, 0x8302FC76}, {"half-width-color", 1, 90, 3, 0x6D2494EF, 0x076372B1}, {"half-color", 1, 110, 4.5, 0x63B17933, 0x9563FD8A},
      {"gray", 1, 2, 0.3, 0x4B9A6691, 0xF4B96599},       {"rgb", 1, 2, 0.3, 0xAB539A3E, 0x19E6E86B},
  };
  for (const auto &c : cases) {
    const std::vector<uint8_t> file = photo((std::string(c.name) + ".jpg").c_str()), expected = photo((std::string(c.name) + ".rgb").c_str());
    MemoryReader source(file.data(), file.size());
    ProgressiveJpeg jpeg;
    CHECK(jpeg.open(source) == Status::Ok);
    CHECK((jpeg.size() == Size{kWidth, kHeight}));
    CHECK(jpeg.orientation() == c.orientation);
    CHECK((jpeg.scaled(5) == Size{61, 39}));

    std::vector<uint8_t> whole, reduced;
    CHECK(decode(file, 8, {0, 0, kWidth, kHeight}, whole) == Status::Ok);
    CHECK(decode(file, 5, {0, 0, 61, 39}, reduced) == Status::Ok);
    CHECK(whole.size() == expected.size() && reduced.size() == 61 * 39 * 3);
    if (whole.size() != expected.size())
      continue;
    int most = 0;
    double total = 0;
    for (size_t i = 0; i < whole.size(); i++) {
      const int difference = std::abs(whole[i] - expected[i]);
      most = std::max(most, difference), total += difference;
    }
    total /= double(whole.size());
    CHECK_MSG(most <= c.most && total <= c.average, "%s: at most %d, average %.2f", c.name, most, total);
    CHECK_MSG(crc32(whole.data(), whole.size()) == c.whole && crc32(reduced.data(), reduced.size()) == c.reduced,
              "%s: 0x%08X, 0x%08X", c.name, unsigned(crc32(whole.data(), whole.size())),
              unsigned(crc32(reduced.data(), reduced.size())));
  }
}

// A part of the photo must have the same pixels as the whole photo.
static void test_crop() {
  for (const char *name : {"half-color.jpg", "half-width-color.jpg", "gray.jpg"}) {
    const std::vector<uint8_t> file = photo(name);
    for (int detail = 1; detail <= 8; detail++) {
      const int w = (kWidth * detail + 7) / 8, h = (kHeight * detail + 7) / 8;
      std::vector<uint8_t> whole;
      CHECK(decode(file, detail, {0, 0, w, h}, whole) == Status::Ok);
      for (const Rect crop : {Rect{w / 3, h / 4, w / 2, h / 2}, Rect{w - 1, h - 1, 1, 1}, Rect{0, h / 2, w, 1}}) {
        std::vector<uint8_t> part;
        CHECK(decode(file, detail, crop, part) == Status::Ok);
        bool same = part.size() == size_t(crop.w) * crop.h * 3;
        for (int y = 0; same && y < crop.h; y++)
          same = std::equal(&part[size_t(y) * crop.w * 3], &part[size_t(y) * crop.w * 3] + crop.w * 3,
                            &whole[(size_t(crop.y + y) * w + crop.x) * 3]);
        CHECK_MSG(same, "%s, detail %d, crop %d,%d %dx%d", name, detail, crop.x, crop.y, crop.w, crop.h);
      }
    }
  }
  std::vector<uint8_t> none;
  const std::vector<uint8_t> file = photo("gray.jpg");
  for (const Rect wrong : {Rect{0, 0, kWidth + 1, 1}, Rect{-1, 0, 5, 5}, Rect{}})
    CHECK(decode(file, 8, wrong, none) == Status::BadArgument);
  CHECK(decode(file, 9, {0, 0, 1, 1}, none) == Status::BadArgument);
  CHECK(decode(file, 0, {0, 0, 1, 1}, none) == Status::BadArgument);
}

static Status render(const std::vector<uint8_t> &file, const char *panel_id, uint8_t rotation, uint32_t &crc) {
  const Panel &panel = *find_panel(panel_id);
  RenderOptions options = suggested_options(panel);
  options.rotation = rotation;
  MemoryReader source(file.data(), file.size());
  Frame frame;
  Status status = frame.create(panel);
  if (status == Status::Ok)
    status = render_progressive(source, panel, options, frame);
  crc = status == Status::Ok ? crc32(frame.data(), frame.bytes()) : 0;
  return status;
}

// A photo turned the other way, with white borders: the same result as when someone else works out the place.
static void test_whole() {
  const std::vector<uint8_t> file = photo("half-color.jpg");
  const Panel &panel = *find_panel("GDEP073E01");
  ProgressiveJpeg jpeg;
  MemoryReader header(file.data(), file.size());
  CHECK(jpeg.open(header) == Status::Ok);
  const Size upright = upright_size(jpeg.size(), jpeg.orientation());
  int turned = 0;
  for (uint8_t rotation = 0; rotation < 2; rotation++) {
    RenderOptions options, placed, crop;
    options.rotation = placed.rotation = crop.rotation = rotation;
    options.whole_if_turned = true;
    const bool other_way = wants_pair(panel.viewer(rotation), upright);
    turned += other_way;
    if (other_way)
      placed.dest = contain_rect(panel.viewer(rotation), upright);
    uint32_t crc[3];
    const RenderOptions *all[3] = {&options, &placed, &crop};
    for (int i = 0; i < 3; i++) {
      MemoryReader source(file.data(), file.size());
      Frame frame;
      CHECK(frame.create(panel) == Status::Ok && render_progressive(source, panel, *all[i], frame) == Status::Ok);
      crc[i] = crc32(frame.data(), frame.bytes());
    }
    CHECK(crc[0] == crc[1] && (crc[0] != crc[2]) == other_way);
  }
  CHECK(turned == 1);
}

static size_t g_budget;
static void *limited(size_t bytes) { return memory_in_use() + bytes > g_budget ? nullptr : std::malloc(bytes); }

static void test_render() {
  const struct {
    const char *name, *panel;
    uint8_t rotation;
    uint32_t crc;
  } cases[] = {
      {"full-color.jpg", "GDEP073E01", 0, 0x6E2B1009},
      {"half-color.jpg", "GDEP073E01", 1, 0x08C98701},
      {"half-width-color.jpg", "GDEB0709E01", 0, 0x24D860C8},
      {"gray.jpg", "GDEY075T7", 2, 0xB2A4F072},
  };
  for (const auto &c : cases) {
    uint32_t crc;
    CHECK(render(photo(c.name), c.panel, c.rotation, crc) == Status::Ok);
    CHECK_MSG(crc == c.crc, "%s on %s: 0x%08X", c.name, c.panel, unsigned(crc));
  }

  // With less and less memory: first the best result, then less detail, then a clean failure.
  const std::vector<uint8_t> file = photo("half-color.jpg");
  const size_t before = memory_in_use();
  uint32_t best;
  memory_reset_peak();
  CHECK(render(file, "GDEP073E01", 0, best) == Status::Ok);
  const size_t peak = memory_peak();
  int full = 0, coarse = 0, failed = 0;
  set_allocator(limited, std::free);
  for (g_budget = peak + 1000; g_budget > 1000; g_budget -= 1000) {
    uint32_t crc;
    const Status status = render(file, "GDEP073E01", 0, crc);
    CHECK(status == Status::Ok || status == Status::OutOfMemory);
    (status != Status::Ok ? failed : crc == best ? full : coarse)++;
    CHECK(memory_in_use() == before);
  }
  set_allocator(nullptr, nullptr);
  CHECK_MSG(full > 0 && coarse > 0 && failed > 0, "%d full, %d with less detail, %d failed", full, coarse, failed);
}

// Whatever the file contains: no crash, no access outside the buffers (seen by the sanitizers), and an end.
static void test_damaged() {
  std::vector<uint8_t> rgb;
  CHECK(decode({}, 8, {0, 0, 1, 1}, rgb) == Status::BadPhoto);
  CHECK(decode({'P', 'K', 3, 4}, 8, {0, 0, 1, 1}, rgb) == Status::BadPhoto);
  CHECK(decode(photo("not-progressive.jpg"), 8, {0, 0, 1, 1}, rgb) == Status::UnsupportedPhoto);

  uint32_t seed = 1;
  const auto next = [&seed](size_t limit) {
    seed = seed * 1664525u + 1013904223u;
    return size_t((uint64_t(seed) * limit) >> 32);
  };
  for (const char *name : {"full-color.jpg", "half-color.jpg", "gray.jpg", "rgb.jpg"}) {
    const std::vector<uint8_t> file = photo(name);
    for (size_t length = 0; length < file.size() - 2; length += 7) { // without the end marker
      const Status status = decode({file.begin(), file.begin() + long(length)}, 8, {0, 0, kWidth, kHeight}, rgb);
      CHECK_MSG(status == Status::Truncated || status == Status::BadPhoto, "%s, %zu bytes: %s", name, length, to_string(status));
    }
    int read = 0;
    for (int i = 0; i < 1500; i++) {
      std::vector<uint8_t> damaged = file;
      for (size_t k = 0, count = 1 + next(4); k < count; k++)
        damaged[next(damaged.size())] = uint8_t(next(256));
      rgb.clear();
      read += decode(damaged, 1 + int(next(8)), {int(next(8)), int(next(5)), 3, 2}, rgb) == Status::Ok;
    }
    CHECK(read > 0 && read < 1500);
  }
}

int main() {
  test_shape();
  test_pixels();
  test_crop();
  test_render();
  test_whole();
  test_damaged();
  return test_result();
}
