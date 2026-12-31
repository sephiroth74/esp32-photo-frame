// Motore immagini: confronto con il codice Rust originale, geometria, coppie, memoria.
#include "test_util.h"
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
  std::printf("dithering identico al codice Rust\n");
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
        CHECK_MSG(different == 0, "%s: %d pixel diversi", name.c_str(), different);
#else
        // Senza la radice cambiano solo i casi di parità: pochi puntini spostati, stessa immagine.
        CHECK_MSG(different < picture.w * picture.h / 20, "%s: %d pixel diversi", name.c_str(), different);
#endif
      }
}

static void test_resample_matches_rust() {
  std::printf("Lanczos3 come il codice Rust\n");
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
    std::printf("  %dx%d -> %dx%d: differenza massima %d, valori diversi %zu su %zu\n", c.source.w, c.source.h, c.target.w,
                c.target.h, worst, off, expected.size());
    CHECK(worst <= 1);
  }
}

// Frazione di pixel bianchi = luce media, per un grigio uniforme.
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
  std::printf("luminosità media di un grigio al 50%% (attesa 0,216-0,220)\n");
  for (const char *id : {"GDEP073E01", "GDEY075T7"})
    for (int m = 0; m < 5; m++) {
      const double light = white_share(Dither(m), *find_panel(id), 128);
      std::printf("  %s %-16s %.3f\n", id, to_string(Dither(m)), light);
      if (Dither(m) == Dither::Atkinson)
        CHECK(light > 0.13 && light < 0.216); // più scuro per costruzione
      else
        CHECK(std::fabs(light - 0.2195) < 0.006);
    }
}

static void test_geometry() {
  std::printf("rotazioni ed EXIF\n");
  // Una foto con i quattro angoli di colore diverso deve apparire dritta in ogni combinazione.
  const Panel panel = {"T", "t", 40, 24, 100, ColorMode::SixColor, &kIdealSixColor, nullptr};
  const uint8_t corner_ink[4] = {kRed, kGreen, kBlue, kYellow}; // alto-sx, alto-dx, basso-sx, basso-dx
  const uint8_t rgb[7][3] = {{0, 0, 0}, {255, 255, 255}, {255, 255, 0}, {255, 0, 0}, {0, 0, 0}, {0, 0, 255}, {0, 255, 0}};
  for (uint8_t rotation = 0; rotation < 4; rotation++)
    for (uint8_t exif = 1; exif <= 8; exif++) {
      const Size viewer = panel.viewer(rotation);
      const Size stored = upright_size(viewer, exif); // lo scambio dei lati è simmetrico
      Picture photo(stored.w, stored.h);
      for (int y = 0; y < stored.h; y++)
        for (int x = 0; x < stored.w; x++) {
          // Definizione EXIF: dove si trova l'angolo (riga 0, colonna 0) salvato nella foto dritta.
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
        CHECK_MSG(frame.get(p.x, p.y) == corner_ink[i], "rotazione %d exif %d angolo %d", rotation, exif, i);
      }
    }
  // Rotazione 1: l'angolo in alto a sinistra di chi guarda è in alto a destra nel pannello, come in Adafruit_GFX.
  const Point p = to_native({0, 0}, {800, 480}, 1);
  CHECK(p.x == 799 && p.y == 0);
}

static void test_crop() {
  std::printf("ritaglio\n");
  CHECK((cover_crop({4000, 3000}, {800, 480}, {}) == Rect{0, 300, 4000, 2400}));
  CHECK((cover_crop({4000, 3000}, {480, 800}, {}) == Rect{1100, 0, 1800, 3000}));
  // Un volto in alto a sinistra sposta il ritaglio, che resta dentro la foto.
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
  std::printf("foto accoppiate\n");
  CHECK(wants_pair({800, 480}, {3000, 4000}) && !wants_pair({800, 480}, {4000, 3000}));
  CHECK(wants_pair({480, 800}, {4000, 3000}) && !wants_pair({480, 800}, {3000, 3000}));
  for (const char *id : {"GDEP073E01", "GDEB0709E01"})
    for (uint8_t rotation = 0; rotation < 4; rotation++) {
      const Panel &panel = *find_panel(id);
      const Size viewer = panel.viewer(rotation);
      const Rect a = pair_slot(viewer, 0, 6), b = pair_slot(viewer, 1, 6);
      CHECK(a.w == b.w && a.h == b.h);
      CHECK(viewer.w > viewer.h ? b.x - a.w == 6 && b.x + b.w == viewer.w : b.y - a.h == 6 && b.y + b.h == viewer.h);
      // Due foto piene di rosso e blu: il divisorio resta bianco e nessuna invade l'altra.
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

static void test_measured_palette() {
  std::printf("palette misurata\n");
  const Panel &panel = *find_panel("GDEB0709E01");
  // Bianco e nero puri restano puri, e un grigio medio dà la stessa luce relativa della palette ideale.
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
    CHECK(black + white == out.data.size()); // un grigio non deve contenere puntini colorati
    std::printf("  grigio %d: nero %.0f%%, bianco %.0f%%\n", gray, 100.0 * black / out.data.size(), 100.0 * white / out.data.size());
  }
}

// Media dei colori reali sul pannello contro il colore richiesto, per tinte che il pannello può riprodurre.
static void test_measured_average() {
  std::printf("colore medio con la palette misurata\n");
  const Palette &palette = *find_panel("GDEB0709E01")->measured;
  auto linear = [](uint8_t v) { return std::pow(v / 255.0, 2.2); };
  const InkColor black = palette.find(kBlack), white = palette.find(kWhite);
  auto relative = [&](const InkColor &c, int k) {
    const uint8_t v[3] = {c.r, c.g, c.b}, lo[3] = {black.r, black.g, black.b}, hi[3] = {white.r, white.g, white.b};
    return (linear(v[k]) - linear(lo[k])) / (linear(hi[k]) - linear(lo[k]));
  };
  // Miscele di inchiostri (bianco, nero, tinta), quindi sicuramente riproducibili.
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
    std::printf("  tinta %d: scarto massimo %.3f\n", ink, worst);
    CHECK(worst < 0.03);
  }
}

static void test_extreme_sizes() {
  std::printf("dimensioni estreme e memoria di picco\n");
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
    std::printf("  %4dx%-4d -> 1200x1600: picco %.2f MB (frame %.2f MB)\n", source.w, source.h, peak / 1048576.0,
                frame.bytes() / 1048576.0);
    CHECK(peak < 2 * 1048576);
  }
}

int main() {
  test_dither_matches_rust();
  test_resample_matches_rust();
  test_brightness();
  test_geometry();
  test_crop();
  test_contain();
  test_pairs();
  test_measured_palette();
  test_measured_average();
  test_extreme_sizes();
  return test_result();
}
