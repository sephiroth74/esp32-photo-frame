// Impronte di immagini convertite: devono essere uguali su Mac, browser e board.
#pragma once
#include "photoframe/pfr.h"
#include "photoframe/render.h"

struct GoldenCase {
  const char *panel;
  uint8_t rotation;
  pf::Dither dither;
  bool adjusted, measured;
  uint32_t crc;
};

extern const GoldenCase kGolden[];
extern const int kGoldenCount;

// Converte l'immagine di prova una riga alla volta. 0 se qualcosa non va.
inline uint32_t golden_crc(const GoldenCase &c) {
  using namespace pf;
  constexpr int w = 640, h = 420;
  const Panel *panel = find_panel(c.panel);
  RenderOptions options;
  options.rotation = c.rotation;
  options.exif = uint8_t(1 + (c.rotation * 3) % 8);
  options.dither = c.dither;
  options.palette = c.measured ? panel->measured : nullptr;
  if (c.adjusted)
    options.brightness = 1.07f, options.contrast = 1.21f, options.saturation = 1.33f, options.strength = 0.83f;
  Frame frame;
  Renderer renderer;
  Buffer<uint8_t> row;
  if (frame.create(*panel) != Status::Ok || renderer.begin(*panel, {w, h}, options, frame) != Status::Ok || !row.resize(w * 3))
    return 0;
  uint32_t seed = 12345;
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      seed = seed * 1664525u + 1013904223u;
      const int noise = int(seed >> 27);
      row[x * 3] = uint8_t(x * 224 / w + noise);
      row[x * 3 + 1] = uint8_t(y * 224 / h + noise);
      row[x * 3 + 2] = uint8_t(((x / 40 + y / 40) & 1) * 180 + noise);
    }
    renderer.push(row.data());
  }
  return renderer.complete() ? crc32(frame.data(), frame.bytes()) : 0;
}
