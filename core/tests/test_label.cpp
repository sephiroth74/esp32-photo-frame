#include "photoframe/label.h"
#include "photoframe/pfr.h"
#include "photoframe/screens.h"
#include "test_util.h"

using namespace pf;

static std::string date(const char *path) {
  const Date d = date_in_name(path);
  return d.year ? std::to_string(d.year) + "/" + std::to_string(d.month) + "/" + std::to_string(d.day) : "";
}

static void test_dates() {
  const struct {
    const char *path, *expected;
  } cases[] = {
      {"PXL_20250814_163000123.MP.jpg", "2025/8/14"},
      {"IMG-20230127-WA0001_833e5deb.pfr1", "2023/1/27"},
      {"IMG_20240614_102753_69aca804.pfr1", "2024/6/14"},
      {"trips/2019-01-01/Screenshot 2024-02-29 at 10.15.20.png", "2024/2/29"},
      {"WhatsApp Image 2023-01-27 at 10.15.20 (1).jpeg", "2023/1/27"},
      {"20250814183000.jpg", "2025/8/14"},
      {"2025.08.14.jpg", "2025/8/14"},
      {"12 2025_08_14.jpg", "2025/8/14"},
      {"20250814.jpg", "2025/8/14"},
      {"2019-01-01/sea.jpg", ""}, // only the name of the file
      {"DSC7088_dd98daa4.pfr1", ""},
      {"IMG_20251301.jpg", ""},
      {"IMG_20250230.jpg", ""},
      {"IMG_19000101.jpg", ""},
      {"1202508141.jpg", ""},
      {"202508141.jpg", ""},
      {"2025-08_14.jpg", ""},
      {"FB_IMG_1628933400000.jpg", ""},
      {"2025", ""},
      {"", ""},
  };
  for (const auto &c : cases)
    CHECK_MSG(date(c.path) == c.expected, "%s: %s", c.path, date(c.path).c_str());
  // The date in the photo comes first, unless it makes no sense.
  CHECK((label_for("IMG_20250814.jpg", {2020, 1, 2, 3}).taken == Date{2020, 1, 2, 0}));
  CHECK((label_for("IMG_20250814.jpg", {2020, 13, 2, 0}).taken == Date{2025, 8, 14, 0}));
  CHECK(label_for("sea.jpg", {}).taken.year == 0);
}

static void test_names() {
  const struct {
    const char *path, *expected;
  } cases[] = {
      {"trips/Casa in collina.jpg", "Casa in collina"},
      {"a.b.c.JPEG", "a.b.c"},
      {".jpg", ".jpg"},
      {"no extension", "no extension"},
      {"DSC7088_dd98daa4.pfr1", "DSC7088"},
      {"DSC7088_dd98daa4.jpg", "DSC7088_dd98daa4"},
      {"Trip_20230127.pfr1", "Trip_20230127"},
      {"DSC7088_20230127.pfr1", "DSC7088_20230127"},
      {"DSC7088_10148237.pfr1", "DSC7088"},
      {"IMG_10148237.pfr1", "IMG_10148237"},
      {"6c_IMG_20240109_105138_17e73c98__portrait.pfr1", "IMG_20240109_105138"},
      {"bw_Sea_17e73c98__landscape.pfr1", "Sea"},
      {"combined_6c_Sea_DSC7088_17e73c98.pfr1", "Sea_DSC7088"},
      {"combined_DSC7088_Sea_17e73c98.pfr1", "DSC7088_Sea"},
      {"6c_17e73c98.pfr1", "6c"},
      {"6c_Sea__portrait.pfr1", "6c_Sea__portrait"},
      {"_dd98daa4.pfr1", "_dd98daa4"},
      {"Citta\u0300 e perche\u0301.jpg", "Citt\u00E0 e perch\u00E9"}, // as written by a Mac
      {"Citt\u00E0.jpg", "Citt\u00E0"},
      {"x\u0300.jpg", "x\u0300"},
      {"\u0300.jpg", "\u0300"},
      {"Nin\u0303o A\u030A C\u0327.png", "Ni\u00F1o \u00C5 \u00C7"},
      {"Mare \U0001F3D6.jpg", "Mare \U0001F3D6"},
      {"", ""},
  };
  for (const auto &c : cases) {
    const PhotoLabel label = label_for(c.path, {});
    CHECK_MSG(std::string(label.name) == c.expected, "%s: %s", c.path, label.name);
  }
  // Cut at the end of a letter, never in the middle.
  for (const char *letter : {"x", "\u00E0", "a\u0300", "\u6D77", "\U0001F3D6"}) {
    std::string name;
    while (name.size() < 300)
      name += letter;
    const PhotoLabel label = label_for((name + ".jpg").c_str(), {});
    const size_t length = std::strlen(label.name);
    CHECK_MSG(length < PhotoLabel::kMostName && length > PhotoLabel::kMostName - 8, "%zu", length);
    for (const char *s = label.name; *s;)
      CHECK(next_codepoint(s) != '?');
  }
  // Any byte is accepted.
  for (int a = 1; a < 256; a++)
    for (int b = 1; b < 256; b++) {
      const char odd[] = {'e', char(a), char(b), 0};
      CHECK(std::strlen(label_for(odd, {}).name) <= 4);
    }
}

// What the fonts do not have: symbols are left out, a name in another alphabet is not written at all.
static void test_writing() {
  const Panel &panel = *find_panel("GDEP073E01");
  const auto drawn = [&](const char *path, const Date &taken) {
    PhotoOverlay overlay;
    overlay.locale = "en";
    overlay.labels.first = label_for(path, taken);
    Frame frame;
    CHECK(frame.create(panel) == Status::Ok);
    frame.fill(kBlack);
    CHECK(draw_photo_overlay(overlay, panel, 1, frame));
    return crc32(frame.data(), frame.bytes());
  };
  const uint32_t nothing = drawn(".", {}) == 0 ? 0 : drawn("\u6D77.jpg", {});
  const Date day = {2025, 8, 14, 0};
  CHECK(drawn("Mare \U0001F3D6\uFE0F.jpg", day) == drawn("Mare.jpg", day));
  CHECK(drawn("\U0001F3D6 Mare.jpg", day) == drawn("Mare.jpg", day));
  CHECK(drawn("\u6D77 2025.jpg", day) == drawn("\U0001F3D6.jpg", day));
  CHECK(drawn("Mare.jpg", day) != drawn("Mare.jpg", {}) && drawn("Mare.jpg", {}) != nothing);
  Frame black;
  CHECK(black.create(panel) == Status::Ok);
  black.fill(kBlack);
  CHECK(nothing == crc32(black.data(), black.bytes()));
}

int main() {
  test_dates();
  test_names();
  test_writing();
  return test_result();
}
