// Row by row Lanczos3 resizing: the whole photo is never in memory.
// Integer arithmetic: fast on the board, and the same result everywhere.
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
  struct Span { // source pixels needed for one output pixel
    int first, last;
    uint32_t weights;
  };

  Status plan(int source, int target, Buffer<Span> &spans, Buffer<int16_t> &weights) const;
  void squeeze(const uint8_t *rgb, int16_t *out) const; // horizontal pass
  void shrink();                                        // adds the pending rows to the output rows they belong to
  void enlarge(int y);
  void emit(int y, const int32_t *row);
  int16_t *kept(int y) { return kept_.data() + size_t(y % kept_rows_) * target_.w * 3; }
  int32_t *open_row(int y) { return sums_.data() + size_t(y % open_rows_) * target_.w * 3; }

  static constexpr int kBatch = 4; // source rows added together, to go through the output rows less often

  Rect crop_;
  Size target_;
  Sink sink_ = nullptr;
  void *context_ = nullptr;
  Buffer<Span> columns_, lines_;
  Buffer<int16_t> column_weights_, line_weights_;
  Buffer<int16_t> kept_; // source rows after the horizontal pass
  Buffer<int32_t> sums_; // output rows in progress
  Buffer<uint8_t> out_;
  int kept_rows_ = 0, open_rows_ = 0;
  int source_y_ = 0, next_ = 0, open_ = 0;
  bool enlarging_ = false, copy_ = false;
};

} // namespace pf
