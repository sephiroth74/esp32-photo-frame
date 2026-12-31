// Row by row Lanczos3 resizing: the whole photo is never in memory.
#pragma once
#include "photoframe/base.h"

namespace pf {

class Resampler {
public:
  using Sink = void (*)(void *context, int y, const uint8_t *rgb);

  // Brings the `crop` of a source image to the target size.
  Status begin(Size source, Rect crop, Size target, Sink sink, void *context);
  // All the source rows, from top to bottom; those outside the crop are ignored.
  void push(const uint8_t *rgb);

private:
  struct Span {
    int first, count;
    uint32_t weights;
  };
  struct Window { // source rows needed for one output row
    int first, last;
    float center, scale, inverse_sum;
  };

  void squeeze(const uint8_t *rgb, float *out) const; // horizontal pass
  float *slot(int i) { return rows_.data() + size_t(i % slots_) * target_.w * 3; }
  void emit(int y, const float *row, float scale);

  Rect crop_;
  Size target_;
  Sink sink_ = nullptr;
  void *context_ = nullptr;
  Buffer<Span> spans_;
  Buffer<float> weights_;
  Buffer<float> rows_; // shrinking: output rows in progress; enlarging: latest source rows
  Buffer<float> line_;
  Buffer<uint8_t> out_;
  Buffer<Window> windows_;
  int slots_ = 0;
  int source_y_ = 0, next_ = 0, open_ = 0;
  bool enlarging_ = false, copy_ = false;
};

} // namespace pf
