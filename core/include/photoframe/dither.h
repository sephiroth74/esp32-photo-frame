// Dithering a righe: un solo motore, cinque metodi.
#pragma once
#include "photoframe/panel.h"

namespace pf {

enum class Dither : uint8_t { FloydSteinberg, Atkinson, Stucki, Jarvis, Ordered };

const char *to_string(Dither method);
bool parse_dither(const char *name, Dither &method);

class Ditherer {
public:
  // Riceve gli inchiostri di una riga completata.
  using Sink = void (*)(void *context, int y, const uint8_t *inks);

  struct Options {
    Dither method = Dither::FloydSteinberg;
    float strength = 1.0f;   // 0..2, quanto errore viene propagato
    bool luminance = false;  // riduce prima a luminanza: giusto per i pannelli in bianco e nero
  };

  Status begin(int width, int height, const Palette &palette, const Options &options, Sink sink, void *context);
  // Righe RGB dall'alto al basso. La riga y esce quando sono note anche quelle su cui propaga l'errore.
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
  float palette_[8][3] = {}; // colori reali, riferiti al bianco e al nero del pannello
  float pure_[8][3] = {};
  uint8_t inks_[8] = {};
  Buffer<float> rows_;  // tre righe in luce lineare
  Buffer<uint8_t> out_;
};

} // namespace pf
