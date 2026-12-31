#include "photoframe/dither.h"
#include <cmath>
#include <cstring>

namespace pf {

static const float kGamma[256] = {
#include "gamma_table.inc"
};

struct Tap {
  int8_t dx, dy;
  float weight;
};

struct Kernel {
  uint8_t depth; // righe successive raggiunte dall'errore
  uint8_t count;
  Tap taps[12];
};

static constexpr float fs(float n) { return n / 16.0f; }
static constexpr float at(float n) { return n / 8.0f; }
static constexpr float st(float n) { return n / 42.0f; }
static constexpr float jj(float n) { return n / 48.0f; }

// Indicizzata da Dither.
static const Kernel kKernels[] = {
    {1, 4, {{1, 0, fs(7)}, {-1, 1, fs(3)}, {0, 1, fs(5)}, {1, 1, fs(1)}}},
    // Atkinson propaga 6/8 dell'errore: più contrasto, ombre più scure.
    {2, 6, {{1, 0, at(1)}, {2, 0, at(1)}, {-1, 1, at(1)}, {0, 1, at(1)}, {1, 1, at(1)}, {0, 2, at(1)}}},
    {2, 12, {{1, 0, st(8)},  {2, 0, st(4)}, {-2, 1, st(2)}, {-1, 1, st(4)}, {0, 1, st(8)}, {1, 1, st(4)},
             {2, 1, st(2)}, {-2, 2, st(1)}, {-1, 2, st(2)}, {0, 2, st(4)},  {1, 2, st(2)}, {2, 2, st(1)}}},
    {2, 12, {{1, 0, jj(7)},  {2, 0, jj(5)}, {-2, 1, jj(3)}, {-1, 1, jj(5)}, {0, 1, jj(7)}, {1, 1, jj(5)},
             {2, 1, jj(3)}, {-2, 2, jj(1)}, {-1, 2, jj(3)}, {0, 2, jj(5)},  {1, 2, jj(3)}, {2, 2, jj(1)}}},
};

static const char *const kNames[] = {"floyd-steinberg", "atkinson", "stucki", "jarvis", "ordered"};

const char *to_string(Dither method) { return kNames[size_t(method)]; }

bool parse_dither(const char *name, Dither &method) {
  for (size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); i++)
    if (std::strcmp(name, kNames[i]) == 0) {
      method = Dither(i);
      return true;
    }
  return false;
}

static float clamp255(float v) { return v < 0.0f ? 0.0f : (v > 255.0f ? 255.0f : v); }

Status Ditherer::begin(int width, int height, const Palette &palette, const Options &options, Sink sink, void *context) {
  if (width <= 0 || height <= 0 || palette.count < 2 || palette.count > 8 || !sink)
    return Status::BadArgument;
  width_ = width;
  height_ = height;
  options_ = options;
  sink_ = sink;
  context_ = context;
  pushed_ = done_ = 0;
  depth_ = options.method == Dither::Ordered ? 0 : kKernels[size_t(options.method)].depth;

  // I colori vengono riferiti al bianco e al nero del pannello: così una foto usa tutta la gamma disponibile.
  // Con la palette ideale la trasformazione non cambia nulla.
  colors_ = palette.count;
  const InkColor &black = palette.find(kBlack), &white = palette.find(kWhite);
  const float lo[3] = {kGamma[black.r], kGamma[black.g], kGamma[black.b]};
  const float hi[3] = {kGamma[white.r], kGamma[white.g], kGamma[white.b]};
  for (int i = 0; i < colors_; i++) {
    const InkColor &c = palette.colors[i], &pure = kIdealSixColor.find(c.ink);
    const float rgb[3] = {kGamma[c.r], kGamma[c.g], kGamma[c.b]};
    inks_[i] = c.ink;
    for (int k = 0; k < 3; k++)
      palette_[i][k] = (rgb[k] - lo[k]) / (hi[k] - lo[k]) * 255.0f;
    pure_[i][0] = pure.r;
    pure_[i][1] = pure.g;
    pure_[i][2] = pure.b;
  }

  if (!out_.resize(width) || (depth_ > 0 && !rows_.resize(size_t(width) * 9)))
    return Status::OutOfMemory;
  return Status::Ok;
}

void Ditherer::load(const uint8_t *rgb, float *out) const {
  for (int x = 0; x < width_; x++, rgb += 3, out += 3) {
    out[0] = kGamma[rgb[0]];
    out[1] = kGamma[rgb[1]];
    out[2] = kGamma[rgb[2]];
    if (options_.luminance)
      out[0] = out[1] = out[2] = 0.2126f * out[0] + 0.7152f * out[1] + 0.0722f * out[2];
  }
}

int Ditherer::nearest(const float *color) const {
  // L'inchiostro si sceglie sui colori puri, l'errore si calcola su quelli reali. Scegliendo sui colori reali un
  // grigio verrebbe fatto di puntini verdi e blu, più vicini del nero ma ben visibili.
  // Troncare a intero riproduce il motore Rust originale.
  const float r = float(int(color[0])), g = float(int(color[1])), b = float(int(color[2]));
  int best = 0;
  float best_distance = 1e30f;
  for (int i = 0; i < colors_; i++) {
    const float dr = r - pure_[i][0], dg = g - pure_[i][1], db = b - pure_[i][2];
    float distance = dr * dr * 0.3f + dg * dg * 0.59f + db * db * 0.11f;
#ifdef PF_DITHER_SQRT // solo per il test di equivalenza: arrotondando, la radice crea qualche parità in più
    distance = sqrtf(distance);
#endif
    if (distance < best_distance) {
      best_distance = distance;
      best = i;
    }
  }
  return best;
}

void Ditherer::diffuse(int y) {
  const Kernel &kernel = kKernels[size_t(options_.method)];
  float *rows[3] = {row(y), row(y + 1), row(y + 2)};
  for (int x = 0; x < width_; x++) {
    const float *in = rows[0] + x * 3;
    const float color[3] = {clamp255(in[0]), clamp255(in[1]), clamp255(in[2])};
    const int index = nearest(color);
    out_[x] = inks_[index];
    const float error[3] = {(color[0] - palette_[index][0]) * options_.strength,
                            (color[1] - palette_[index][1]) * options_.strength,
                            (color[2] - palette_[index][2]) * options_.strength};
    const bool inside = x >= 2 && x < width_ - 2;
    for (int t = 0; t < kernel.count; t++) {
      const Tap &tap = kernel.taps[t];
      const int tx = x + tap.dx;
      if (y + tap.dy >= height_ || (!inside && (tx < 0 || tx >= width_)))
        continue;
      float *target = rows[tap.dy] + tx * 3;
      target[0] += error[0] * tap.weight;
      target[1] += error[1] * tap.weight;
      target[2] += error[2] * tap.weight;
    }
  }
}

void Ditherer::ordered(const uint8_t *rgb) {
  // Matrice di Bayer 8x8, applicata in luce lineare: il motore originale non lo faceva e schiariva troppo.
  static const uint8_t bayer[8][8] = {
      {0, 48, 12, 60, 3, 51, 15, 63}, {32, 16, 44, 28, 35, 19, 47, 31}, {8, 56, 4, 52, 11, 59, 7, 55},
      {40, 24, 36, 20, 43, 27, 39, 23}, {2, 50, 14, 62, 1, 49, 13, 61}, {34, 18, 46, 30, 33, 17, 45, 29},
      {10, 58, 6, 54, 9, 57, 5, 53}, {42, 26, 38, 22, 41, 25, 37, 21}};
  // Ogni canale diventa 0 o 1; ciano e magenta non esistono e vanno al colore più vicino, verde e rosso.
  static const uint8_t corners[8] = {kBlack, kBlue, kGreen, kGreen, kRed, kRed, kYellow, kWhite};
  const uint8_t *line = bayer[done_ & 7];
  for (int x = 0; x < width_; x++) {
    float color[3] = {kGamma[rgb[x * 3]], kGamma[rgb[x * 3 + 1]], kGamma[rgb[x * 3 + 2]]};
    const float threshold = (line[x & 7] + 0.5f) * (255.0f / 64.0f);
    if (colors_ == 2) {
      const float luma = 0.2126f * color[0] + 0.7152f * color[1] + 0.0722f * color[2];
      out_[x] = luma > threshold ? kWhite : kBlack;
    } else {
      out_[x] = corners[(color[0] > threshold) * 4 + (color[1] > threshold) * 2 + (color[2] > threshold)];
    }
  }
}

void Ditherer::push(const uint8_t *rgb) {
  if (pushed_ >= height_)
    return;
  if (depth_ == 0) {
    ordered(rgb);
    pushed_++;
    sink_(context_, done_++, out_.data());
    return;
  }
  load(rgb, row(pushed_++));
  while (done_ < pushed_ && (done_ + depth_ < pushed_ || pushed_ == height_)) {
    diffuse(done_);
    sink_(context_, done_++, out_.data());
  }
}

} // namespace pf
