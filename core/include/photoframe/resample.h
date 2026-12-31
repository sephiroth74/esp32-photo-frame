// Ridimensionamento Lanczos3 a righe: la foto intera non sta mai in memoria.
#pragma once
#include "photoframe/base.h"

namespace pf {

class Resampler {
public:
  using Sink = void (*)(void *context, int y, const uint8_t *rgb);

  // Porta il ritaglio `crop` di un'immagine source alle dimensioni target.
  Status begin(Size source, Rect crop, Size target, Sink sink, void *context);
  // Tutte le righe della sorgente, dall'alto al basso; quelle fuori dal ritaglio sono ignorate.
  void push(const uint8_t *rgb);

private:
  struct Span {
    int first, count;
    uint32_t weights;
  };
  struct Window { // righe sorgente che servono per una riga di uscita
    int first, last;
    float center, scale, inverse_sum;
  };

  void squeeze(const uint8_t *rgb, float *out) const; // passata orizzontale
  float *slot(int i) { return rows_.data() + size_t(i % slots_) * target_.w * 3; }
  void emit(int y, const float *row, float scale);

  Rect crop_;
  Size target_;
  Sink sink_ = nullptr;
  void *context_ = nullptr;
  Buffer<Span> spans_;
  Buffer<float> weights_;
  Buffer<float> rows_; // riducendo: righe di uscita in costruzione; ingrandendo: ultime righe sorgente
  Buffer<float> line_;
  Buffer<uint8_t> out_;
  Buffer<Window> windows_;
  int slots_ = 0;
  int source_y_ = 0, next_ = 0, open_ = 0;
  bool enlarging_ = false, copy_ = false;
};

} // namespace pf
