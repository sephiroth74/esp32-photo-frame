// Fingerprints of converted images: they must be the same on Mac, browser and board.
#pragma once
#include "photoframe/pfr.h"
#include "photoframe/render.h"

struct GoldenCase {
  const char *panel;
  uint8_t rotation;
  pf::Dither dither;
  bool adjusted, measured;
  pf::Size photo; // small photos are enlarged, large ones are reduced: two different paths in the resampler
  uint32_t crc;
};

// After an intended change to the engine: test_golden --print prints the new rows.
inline constexpr GoldenCase kGolden[] = {
    {"GDEP073E01", 0, pf::Dither::FloydSteinberg, false, false, {2101, 1733}, 0xFE752F01},
    {"GDEP073E01", 1, pf::Dither::Atkinson, true, false, {2101, 1733}, 0x3680CDF8},
    {"GDEP073E01", 2, pf::Dither::Stucki, false, false, {640, 420}, 0xD9C7C458},
    {"GDEP073E01", 3, pf::Dither::Jarvis, true, false, {2101, 1733}, 0x94FDF4A5},
    {"GDEP073E01", 0, pf::Dither::Ordered, false, false, {2101, 1733}, 0xDC8C94F4},
    {"GDEB0709E01", 1, pf::Dither::FloydSteinberg, true, false, {640, 420}, 0xDB115120},
    {"GDEB0709E01", 2, pf::Dither::Atkinson, false, true, {2101, 1733}, 0x0CF47AFA},
    {"GDEB0709E01", 3, pf::Dither::Stucki, true, false, {2101, 1733}, 0x403E98C9},
    {"GDEB0709E01", 0, pf::Dither::Jarvis, false, false, {640, 420}, 0xEBBCE58A},
    {"GDEB0709E01", 1, pf::Dither::Ordered, true, true, {2101, 1733}, 0x529A2595},
    {"GDEY075T7", 2, pf::Dither::FloydSteinberg, false, false, {2101, 1733}, 0xC1470F1B},
    {"GDEY075T7", 3, pf::Dither::Atkinson, true, false, {640, 420}, 0xAB2D0822},
    {"GDEY075T7", 0, pf::Dither::Stucki, false, false, {2101, 1733}, 0x80DEA8D5},
    {"GDEY075T7", 1, pf::Dither::Jarvis, true, false, {2101, 1733}, 0xB094BE72},
    {"GDEY075T7", 2, pf::Dither::Ordered, false, false, {640, 420}, 0x357A86A4},
};
inline constexpr int kGoldenCount = int(sizeof(kGolden) / sizeof(kGolden[0]));

// Converts the test picture one row at a time. 0 if something goes wrong.
inline uint32_t golden_crc(const GoldenCase &c) {
  using namespace pf;
  const int w = c.photo.w, h = c.photo.h;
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
  if (frame.create(*panel) != Status::Ok || renderer.begin(*panel, {w, h}, options, frame) != Status::Ok || !row.resize(size_t(w) * 3))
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
