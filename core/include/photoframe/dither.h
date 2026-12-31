// Row by row dithering: one engine, five methods.
#pragma once
#include "photoframe/panel.h"

namespace pf {

enum class Dither : uint8_t { FloydSteinberg, Atkinson, Stucki, Jarvis, Ordered };

const char *to_string(Dither method);
bool parse_dither(const char *name, Dither &method);

class Ditherer {
public:
  // Receives the inks of a finished row.
  using Sink = void (*)(void *context, int y, const uint8_t *inks);

  struct Options {
    Dither method = Dither::FloydSteinberg;
    float strength = 1.0f;   // 0..2, how much error is propagated
    bool luminance = false;  // converts to luminance first: right for black and white panels
  };

  Status begin(int width, int height, const Palette &palette, const Options &options, Sink sink, void *context);
  // RGB rows from top to bottom. Row y comes out once the rows it spreads its error to are known too.
  void push(const uint8_t *rgb);

private:
  float *row(int y) { return rows_.data() + size_t(y % 3) * width_ * 3; }
  void load(const uint8_t *rgb, float *out) const;
  void diffuse(int y);
  void ordered(const uint8_t *rgb);
  int nearest(const float *color) const;

  Options options_;
  Sink sink_ = nullptr;
  void *context_ = nullptr;
  int width_ = 0, height_ = 0;
  int pushed_ = 0, done_ = 0, depth_ = 1;
  int colors_ = 0;
  float palette_[8][3] = {}; // real colors, relative to the panel's white and black
  float pure_[8][3] = {};
  uint8_t inks_[8] = {};
  Buffer<float> rows_;  // three rows in linear light
  Buffer<uint8_t> out_;
};

} // namespace pf
