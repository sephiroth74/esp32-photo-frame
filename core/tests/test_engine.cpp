// Image engine: comparison with the original Rust code, geometry, pairs, memory.
#include "test_util.h"
#include <algorithm>
#include <cmath>

using namespace pf;

struct Collect {
  int width;
  std::vector<uint8_t> data;
  std::vector<int> order;
};
static void collect_inks(void *context, int y, const uint8_t *inks) {
  auto &c = *static_cast<Collect *>(context);
  c.order.push_back(y);
  c.data.insert(c.data.end(), inks, inks + c.width);
}
static void collect_rgb(void *context, int y, const uint8_t *rgb) {
  auto &c = *static_cast<Collect *>(context);
  c.order.push_back(y);
  c.data.insert(c.data.end(), rgb, rgb + c.width * 3);
}

static void test_dither_matches_rust() {
  std::printf("dithering identical to the Rust code\n");
  const Picture picture = test_picture(160, 96);
  for (Dither method : {Dither::FloydSteinberg, Dither::Atkinson, Dither::Stucki, Dither::Jarvis})
    for (bool color : {true, false})
      for (int strength : {100, 70}) {
        const std::string name = std::string(to_string(method)) + (color ? "_6c_" : "_bw_") + std::to_string(strength) + ".bin";
        const std::vector<uint8_t> expected = read_file(std::string(TEST_DATA "/") + name);
        Collect out{picture.w, {}, {}};
        Ditherer ditherer;
        CHECK(ditherer.begin(picture.w, picture.h, color ? kIdealSixColor : kIdealBlackWhite, {method, strength / 100.0f, false},
                             collect_inks, &out) == Status::Ok);
        for (int y = 0; y < picture.h; y++)
          ditherer.push(picture.row(y));
        CHECK(expected.size() * 2 == out.data.size());
        int different = 0;
        for (size_t i = 0; i < out.data.size() && i / 2 < expected.size(); i++)
          different += out.data[i] != (i & 1 ? expected[i / 2] & 15 : expected[i / 2] >> 4);
#ifdef PF_DITHER_SQRT
        CHECK_MSG(different == 0, "%s: %d different pixels", name.c_str(), different);
#else
        // Without the square root only the ties change: a few dots move, same image.
        CHECK_MSG(different < picture.w * picture.h / 20, "%s: %d different pixels", name.c_str(), different);
#endif
      }
}

static void test_resample_matches_rust() {
  std::printf("Lanczos3 like the Rust code\n");
  const struct {
    Size source, target;
    const char *file;
  } cases[] = {{{500, 300}, {160, 120}, "/lanczos_500x300_160x120.rgb"}, {{100, 90}, {160, 96}, "/lanczos_100x90_160x96.rgb"}};
  for (const auto &c : cases) {
    const Picture picture = test_picture(c.source.w, c.source.h);
    const std::vector<uint8_t> expected = read_file(std::string(TEST_DATA) + c.file);
    Collect out{c.target.w, {}, {}};
    Resampler resampler;
    CHECK(resampler.begin(c.source, cover_crop(c.source, c.target, {}), c.target, collect_rgb, &out) == Status::Ok);
    for (int y = 0; y < picture.h; y++)
      resampler.push(picture.row(y));
    CHECK(out.data.size() == expected.size() && int(out.order.size()) == c.target.h);
    int worst = 0;
    size_t off = 0;
    for (size_t i = 0; i < out.data.size() && i < expected.size(); i++) {
      const int d = std::abs(int(out.data[i]) - int(expected[i]));
      worst = d > worst ? d : worst;
      off += d != 0;
    }
    std::printf("  %dx%d -> %dx%d: largest difference %d, %zu different values out of %zu\n", c.source.w, c.source.h, c.target.w,
                c.target.h, worst, off, expected.size());
    CHECK(worst <= 1);
  }
}

// Fraction of white pixels = average light, for a uniform gray.
static double white_share(Dither method, const Panel &panel, uint8_t gray) {
  const Picture picture = [&] {
    Picture p(200, 120);
    for (uint8_t &v : p.rgb)
      v = gray;
    return p;
  }();
  Collect out{picture.w, {}, {}};
  Ditherer ditherer;
  ditherer.begin(picture.w, picture.h, *panel.ideal, {method, 1.0f, panel.mode == ColorMode::BlackWhite}, collect_inks, &out);
  for (int y = 0; y < picture.h; y++)
    ditherer.push(picture.row(y));
  double light = 0;
  for (uint8_t ink : out.data) {
    const InkColor &c = panel.ideal->find(ink);
    light += (0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b) / 255.0;
  }
  return light / out.data.size();
}

static void test_brightness() {
  std::printf("average light of a 50%% gray (expected 0.216-0.220)\n");
  for (const char *id : {"GDEP073E01", "GDEY075T7"})
    for (int m = 0; m < 5; m++) {
      const double light = white_share(Dither(m), *find_panel(id), 128);
      std::printf("  %s %-16s %.3f\n", id, to_string(Dither(m)), light);
      if (Dither(m) == Dither::Atkinson)
        CHECK(light > 0.13 && light < 0.216); // darker by design
      else
        CHECK(std::fabs(light - 0.2195) < 0.006);
    }
}

// Average light of a flat color after the adjustments, from 0 to 1.
static double adjusted_light(int level, float brightness, float contrast) {
  const Panel &panel = *find_panel("GDEY075T7");
  Frame frame;
  frame.create(panel);
  RenderOptions options;
  options.brightness = brightness, options.contrast = contrast;
  Renderer renderer;
  CHECK(renderer.begin(panel, panel.native(), options, frame) == Status::Ok);
  Picture picture(panel.width, 1);
  std::fill(picture.rgb.begin(), picture.rgb.end(), uint8_t(level));
  for (int y = 0; y < panel.height; y++)
    renderer.push(picture.row(0));
  int white = 0;
  for (int y = 0; y < panel.height; y++)
    for (int x = 0; x < panel.width; x++)
      white += frame.get(x, y) == kWhite;
  return double(white) / (panel.width * panel.height);
}

static void test_tones() {
  std::printf("brightness and contrast\n");
  for (const float brightness : {0.0f, 0.5f, 1.0f, 2.2f, 4.0f})
    for (const float contrast : {0.0f, 0.5f, 1.0f, 1.6f, 4.0f}) {
      double last = -1;
      for (const int level : {0, 40, 90, 128, 180, 230, 255}) {
        const double light = adjusted_light(level, brightness, contrast);
        CHECK(light >= last); // lighter colors never become darker than the others
        last = light;
        if (level == 0)
          CHECK(light == 0); // black stays black and white stays white
        if (level == 255)
          CHECK(light == 1);
      }
    }
  CHECK(adjusted_light(230, 2.2f, 1.6f) < 0.99); // a light sky does not turn into flat white
  CHECK(adjusted_light(90, 2.2f, 1.6f) > adjusted_light(90, 1, 1) * 1.5);
  CHECK(adjusted_light(128, 0.5f, 1) < adjusted_light(128, 1, 1));
}

static void test_geometry() {
  std::printf("rotations and EXIF\n");
  // A photo with four corners of different colors must appear upright in every combination.
  const Panel panel = {"T", "t", 40, 24, 100, ColorMode::SixColor, &kIdealSixColor, nullptr};
  const uint8_t corner_ink[4] = {kRed, kGreen, kBlue, kYellow}; // top left, top right, bottom left, bottom right
  const uint8_t rgb[7][3] = {{0, 0, 0}, {255, 255, 255}, {255, 255, 0}, {255, 0, 0}, {0, 0, 0}, {0, 0, 255}, {0, 255, 0}};
  for (uint8_t rotation = 0; rotation < 4; rotation++)
    for (uint8_t exif = 1; exif <= 8; exif++) {
      const Size viewer = panel.viewer(rotation);
      const Size stored = upright_size(viewer, exif); // swapping the sides is symmetric
      Picture photo(stored.w, stored.h);
      for (int y = 0; y < stored.h; y++)
        for (int x = 0; x < stored.w; x++) {
          // EXIF definition: where the stored corner (row 0, column 0) sits in the upright photo.
          const int fx = x * 2 >= stored.w, fy = y * 2 >= stored.h;
          int right = 0, down = 0;
          switch (exif) {
          case 1: right = fx, down = fy; break;
          case 2: right = !fx, down = fy; break;
          case 3: right = !fx, down = !fy; break;
          case 4: right = fx, down = !fy; break;
          case 5: right = fy, down = fx; break;
          case 6: right = !fy, down = fx; break;
          case 7: right = !fy, down = !fx; break;
          case 8: right = fy, down = !fx; break;
          }
          std::memcpy(photo.at(x, y), rgb[corner_ink[down * 2 + right]], 3);
        }
      Frame frame;
      CHECK(frame.create(panel) == Status::Ok);
      RenderOptions options;
      options.rotation = rotation;
      options.exif = exif;
      Renderer renderer;
      CHECK(renderer.begin(panel, stored, options, frame) == Status::Ok);
      for (int y = 0; y < stored.h; y++)
        renderer.push(photo.row(y));
      CHECK(renderer.complete());
      const Point corners[4] = {{0, 0}, {viewer.w - 1, 0}, {0, viewer.h - 1}, {viewer.w - 1, viewer.h - 1}};
      for (int i = 0; i < 4; i++) {
        const Point p = to_native(corners[i], panel.native(), rotation);
        CHECK_MSG(frame.get(p.x, p.y) == corner_ink[i], "rotation %d exif %d corner %d", rotation, exif, i);
      }
    }
  // Rotation 1: the viewer's top left corner is at the top right of the panel, as in Adafruit_GFX.
  const Point p = to_native({0, 0}, {800, 480}, 1);
  CHECK(p.x == 799 && p.y == 0);
}

static void test_crop() {
  std::printf("crop\n");
  CHECK((cover_crop({4000, 3000}, {800, 480}, {}) == Rect{0, 300, 4000, 2400}));
  CHECK((cover_crop({4000, 3000}, {480, 800}, {}) == Rect{1100, 0, 1800, 3000}));
  // A face at the top left moves the crop, which stays inside the photo.
  const Rect left = cover_crop({4000, 3000}, {480, 800}, {0.05f, 0.1f, 0.1f, 0.1f});
  CHECK(left.x == 0 && left.w == 1800);
  const Rect right = cover_crop({4000, 3000}, {480, 800}, {0.6f, 0.1f, 0.2f, 0.2f});
  CHECK(right.x == 1900 && right.x + right.w <= 4000);
  CHECK((cover_crop({1, 1}, {800, 480}, {}) == Rect{0, 0, 1, 1}));
}

static void test_contain() {
  CHECK((contain_rect({480, 800}, {1200, 900}) == Rect{0, 220, 480, 360}));
  CHECK((contain_rect({800, 480}, {900, 1200}) == Rect{220, 0, 360, 480}));
  CHECK((contain_rect({480, 800}, {480, 800}) == Rect{0, 0, 480, 800}));
  CHECK((contain_rect({480, 800}, {100000, 1}) == Rect{0, 399, 480, 1}));
}

static void test_pairs() {
  std::printf("paired photos\n");
  CHECK(wants_pair({800, 480}, {3000, 4000}) && !wants_pair({800, 480}, {4000, 3000}));
  CHECK(wants_pair({480, 800}, {4000, 3000}) && !wants_pair({480, 800}, {3000, 3000}));
  for (const char *id : {"GDEP073E01", "GDEB0709E01"})
    for (uint8_t rotation = 0; rotation < 4; rotation++) {
      const Panel &panel = *find_panel(id);
      const Size viewer = panel.viewer(rotation);
      const Rect a = pair_slot(viewer, 0, 6), b = pair_slot(viewer, 1, 6);
      CHECK(a.w == b.w && a.h == b.h);
      CHECK(viewer.w > viewer.h ? b.x - a.w == 6 && b.x + b.w == viewer.w : b.y - a.h == 6 && b.y + b.h == viewer.h);
      // Two photos full of red and blue: the divider stays white and neither photo invades the other.
      Frame frame;
      CHECK(frame.create(panel) == Status::Ok);
      for (int i = 0; i < 2; i++) {
        Picture photo(30, 30);
        for (int k = 0; k < 900; k++)
          photo.rgb[k * 3 + (i ? 2 : 0)] = 255;
        RenderOptions options;
        options.rotation = rotation;
        options.dest = i ? b : a;
        Renderer renderer;
        CHECK(renderer.begin(panel, {30, 30}, options, frame) == Status::Ok);
        for (int y = 0; y < 30; y++)
          renderer.push(photo.row(y));
        CHECK(renderer.complete());
      }
      size_t count[16] = {};
      for (int y = 0; y < frame.height(); y++)
        for (int x = 0; x < frame.width(); x++)
          count[frame.get(x, y)]++;
      CHECK(count[kRed] == size_t(a.w) * a.h && count[kBlue] == size_t(b.w) * b.h);
      CHECK(count[kWhite] == size_t(viewer.w) * viewer.h - 2 * size_t(a.w) * a.h);
    }
}

static void test_whole() {
  std::printf("whole photos\n");
  const Panel &panel = *find_panel("GDEP073E01");
  const auto draw = [&](Size stored, const RenderOptions &options, Frame &frame) {
    const Picture photo = test_picture(stored.w, stored.h);
    Renderer renderer;
    CHECK(frame.create(panel) == Status::Ok && renderer.begin(panel, stored, options, frame) == Status::Ok);
    for (int y = 0; y < stored.h; y++)
      renderer.push(photo.row(y));
    CHECK(renderer.complete());
  };
  const auto same = [](const Frame &a, const Frame &b) { return std::memcmp(a.data(), b.data(), a.bytes()) == 0; };
  for (uint8_t rotation = 0; rotation < 4; rotation++)
    for (uint8_t exif : {1, 3, 6, 8})
      for (const Size stored : {Size{640, 480}, Size{480, 640}, Size{500, 500}}) {
        RenderOptions crop, whole;
        crop.rotation = whole.rotation = rotation;
        crop.exif = whole.exif = exif;
        whole.whole_if_turned = true;
        const Size viewer = panel.viewer(rotation), upright = upright_size(stored, exif);
        const Rect area = photo_area(panel, stored, whole);
        Frame a, b;
        draw(stored, crop, a);
        draw(stored, whole, b);
        if (!wants_pair(viewer, upright)) { // nothing changes, square photos included
          CHECK((area == Rect{0, 0, viewer.w, viewer.h}) && same(a, b));
          continue;
        }
        CHECK(area == contain_rect(viewer, upright) && !same(a, b));
        // White borders on two sides. Inside, the proportions are those of the photo: no more than one pixel is cut off.
        size_t outside = 0;
        for (int y = 0; y < viewer.h; y++)
          for (int x = 0; x < viewer.w; x++) {
            const Point p = to_native({x, y}, panel.native(), rotation);
            const bool inside = x >= area.x && x < area.x + area.w && y >= area.y && y < area.y + area.h;
            outside += !inside && b.get(p.x, p.y) != kWhite;
          }
        CHECK(outside == 0);
        const Rect cut = cover_crop(upright, {area.w, area.h}, {});
        CHECK(upright.w - cut.w <= 1 && upright.h - cut.h <= 1);
        whole.dest = {10, 20, 300, 200}; // a place chosen by others comes first
        CHECK((photo_area(panel, stored, whole) == Rect{10, 20, 300, 200}));
      }
}

// The photo leaves a part of the screen to the bar with the day: it fills all the rest, and nothing else.
static void test_room() {
  std::printf("room beside the bar\n");
  CHECK(day_bar_height(*find_panel("GDEP073E01")) == 81 && day_bar_height(*find_panel("GDEB0709E01")) == 178);
  for (const char *id : {"GDEP073E01", "GDEB0709E01"})
    for (uint8_t rotation = 0; rotation < 4; rotation++)
      for (bool low : {false, true})
        for (bool whole : {false, true})
          for (const Size stored : {Size{640, 480}, Size{480, 640}, Size{500, 500}}) {
            const Panel &panel = *find_panel(id);
            const Size viewer = panel.viewer(rotation);
            RenderOptions options;
            options.rotation = rotation, options.whole_if_turned = whole;
            options.room = room_beside_day_bar(panel, rotation, low);
            const Rect &room = options.room, area = photo_area(panel, stored, options);
            CHECK(room.w == viewer.w && room.h == viewer.h - day_bar_height(panel) && room.y == (low ? 0 : day_bar_height(panel)));
            CHECK(area.x >= room.x && area.y >= room.y && area.x + area.w <= room.x + room.w && area.y + area.h <= room.y + room.h);
            CHECK((area == room) == !(whole && wants_pair(viewer, stored)));
            CHECK(std::abs((area.x - room.x) - (room.x + room.w - area.x - area.w)) <= 1 && std::abs((area.y - room.y) - (room.y + room.h - area.y - area.h)) <= 1);
            const Rect a = pair_slot(room, 0, 6), b = pair_slot(room, 1, 6);
            CHECK(a.x == room.x && a.y == room.y && b.x + b.w == room.x + room.w && b.y + b.h == room.y + room.h && a.w == b.w && a.h == b.h);
            Frame frame;
            Renderer renderer;
            const std::vector<uint8_t> red = [&] { std::vector<uint8_t> row(size_t(stored.w) * 3); for (int x = 0; x < stored.w; x++) row[size_t(x) * 3] = 255; return row; }();
            CHECK(frame.create(panel) == Status::Ok && renderer.begin(panel, stored, options, frame) == Status::Ok);
            for (int y = 0; y < stored.h; y++)
              renderer.push(red.data());
            size_t inside = 0, all = 0;
            for (int y = 0; y < viewer.h; y++)
              for (int x = 0; x < viewer.w; x++) {
                const Point p = to_native({x, y}, panel.native(), rotation);
                const bool painted = frame.get(p.x, p.y) == kRed;
                all += painted, inside += painted && x >= area.x && x < area.x + area.w && y >= area.y && y < area.y + area.h;
              }
            CHECK(all == inside && inside == size_t(area.w) * area.h);
          }
}

static void test_measured_palette() {
  std::printf("measured palette\n");
  const Panel &panel = *find_panel("GDEB0709E01");
  // Pure black and white stay pure, and a mid gray gives the same relative light as the ideal palette.
  for (int gray : {0, 128, 255}) {
    std::vector<uint8_t> line(120 * 3, uint8_t(gray));
    Collect out{120, {}, {}};
    Ditherer ditherer;
    ditherer.begin(120, 120, *panel.measured, {}, collect_inks, &out);
    for (int y = 0; y < 120; y++)
      ditherer.push(line.data());
    size_t black = 0, white = 0;
    for (uint8_t ink : out.data) {
      black += ink == kBlack;
      white += ink == kWhite;
    }
    if (gray == 0)
      CHECK(black == out.data.size());
    if (gray == 255)
      CHECK(white == out.data.size());
    CHECK(black + white == out.data.size()); // a gray must not contain colored dots
    std::printf("  gray %d: black %.0f%%, white %.0f%%\n", gray, 100.0 * black / out.data.size(), 100.0 * white / out.data.size());
  }
}

// Average of the real colors on the panel against the requested color, for hues the panel can reproduce.
static void test_measured_average() {
  std::printf("average color with the measured palette\n");
  const Palette &palette = *find_panel("GDEB0709E01")->measured;
  auto linear = [](uint8_t v) { return std::pow(v / 255.0, 2.2); };
  const InkColor black = palette.find(kBlack), white = palette.find(kWhite);
  auto relative = [&](const InkColor &c, int k) {
    const uint8_t v[3] = {c.r, c.g, c.b}, lo[3] = {black.r, black.g, black.b}, hi[3] = {white.r, white.g, white.b};
    return (linear(v[k]) - linear(lo[k])) / (linear(hi[k]) - linear(lo[k]));
  };
  // Mixes of inks (white, black, hue), so they can certainly be reproduced.
  for (uint8_t ink : {kRed, kYellow, kGreen, kBlue}) {
    uint8_t rgb[3];
    double wanted[3];
    for (int k = 0; k < 3; k++) {
      wanted[k] = 0.3 + 0.3 * relative(palette.find(ink), k);
      rgb[k] = uint8_t(std::lround(255 * std::pow(wanted[k], 1 / 2.2)));
    }
    std::vector<uint8_t> line;
    for (int x = 0; x < 240; x++)
      line.insert(line.end(), rgb, rgb + 3);
    Collect out{240, {}, {}};
    Ditherer ditherer;
    ditherer.begin(240, 240, palette, {}, collect_inks, &out);
    for (int y = 0; y < 240; y++)
      ditherer.push(line.data());
    double worst = 0;
    for (int k = 0; k < 3; k++) {
      double mean = 0;
      for (size_t i = 0; i < out.data.size(); i++)
        mean += relative(palette.find(out.data[i]), k);
      worst = std::fmax(worst, std::fabs(mean / out.data.size() - wanted[k]));
    }
    std::printf("  hue %d: largest deviation %.3f\n", ink, worst);
    CHECK(worst < 0.03);
  }
}

static void test_extreme_sizes() {
  std::printf("extreme sizes and peak memory\n");
  const Panel &panel = *find_panel("GDEB0709E01");
  for (Size source : {Size{1, 1}, Size{3, 5000}, Size{64, 48}, Size{1201, 1600}, Size{2016, 1512}, Size{4032, 3024}}) {
    memory_reset_peak();
    const size_t before = memory_in_use();
    Frame frame;
    CHECK(frame.create(panel) == Status::Ok);
    Renderer renderer;
    RenderOptions options;
    options.dither = Dither::Stucki;
    CHECK(renderer.begin(panel, source, options, frame) == Status::Ok);
    std::vector<uint8_t> line(size_t(source.w) * 3, 90);
    for (int y = 0; y < source.h; y++)
      renderer.push(line.data());
    CHECK_MSG(renderer.complete(), "%dx%d", source.w, source.h);
    const size_t peak = memory_peak() - before;
    std::printf("  %4dx%-4d -> 1200x1600: peak %.2f MB (frame %.2f MB)\n", source.w, source.h, peak / 1048576.0,
                frame.bytes() / 1048576.0);
    CHECK(peak < 2 * 1048576);
  }
}

int main() {
  test_dither_matches_rust();
  test_resample_matches_rust();
  test_brightness();
  test_tones();
  test_geometry();
  test_crop();
  test_contain();
  test_pairs();
  test_whole();
  test_room();
  test_measured_palette();
  test_measured_average();
  test_extreme_sizes();
  return test_result();
}
