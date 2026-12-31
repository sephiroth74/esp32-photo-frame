// Fingerprints of converted images: they must be the same on Mac, browser and board.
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

// After an intended change to the engine: test_golden --print prints the new rows.
inline constexpr GoldenCase kGolden[] = {
    {"GDEP073E01", 0, pf::Dither::FloydSteinberg, false, false, 0x4416C688},
    {"GDEP073E01", 1, pf::Dither::Atkinson, true, false, 0xEC0E2BEE},
    {"GDEP073E01", 2, pf::Dither::Stucki, false, false, 0x7E22F470},
    {"GDEP073E01", 3, pf::Dither::Jarvis, true, false, 0x32BD5ED1},
    {"GDEP073E01", 0, pf::Dither::Ordered, false, false, 0x723149AD},
    {"GDEB0709E01", 1, pf::Dither::FloydSteinberg, true, false, 0xB198C567},
    {"GDEB0709E01", 2, pf::Dither::Atkinson, false, true, 0xC0748989},
    {"GDEB0709E01", 3, pf::Dither::Stucki, true, false, 0xF3685EC2},
    {"GDEB0709E01", 0, pf::Dither::Jarvis, false, false, 0x5EE67204},
    {"GDEB0709E01", 1, pf::Dither::Ordered, true, true, 0xA55FCE70},
    {"GDEY075T7", 2, pf::Dither::FloydSteinberg, false, false, 0xFC5CAEE8},
    {"GDEY075T7", 3, pf::Dither::Atkinson, true, false, 0x5E15BCD6},
    {"GDEY075T7", 0, pf::Dither::Stucki, false, false, 0x0C7644FF},
    {"GDEY075T7", 1, pf::Dither::Jarvis, true, false, 0xE73E9A83},
    {"GDEY075T7", 2, pf::Dither::Ordered, false, false, 0x23C2D1BB},
};
inline constexpr int kGoldenCount = int(sizeof(kGolden) / sizeof(kGolden[0]));

// Converts the test picture one row at a time. 0 if something goes wrong.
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
