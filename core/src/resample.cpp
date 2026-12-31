#include "photoframe/resample.h"
#include <cmath>
#include <cstring>

namespace pf {

static constexpr float kSupport = 3.0f;
static constexpr int kWeightBits = 14; // the weights of a span add up to 1 << kWeightBits
static constexpr int kKeptBits = 6;    // fraction bits kept between the two passes

// sin(pi x) with a polynomial: same result on Mac, browser and board, which math libraries do not guarantee.
static float sin_pi(float x) {
  const float n = std::floor(x + 0.5f);
  const float t = (x - n) * 3.14159265f, t2 = t * t;
  const float sum = t * (1.0f + t2 * (-1.0f / 6 + t2 * (1.0f / 120 + t2 * (-1.0f / 5040 + t2 * (1.0f / 362880 - t2 / 39916800)))));
  return (int(n) & 1) ? -sum : sum;
}

static float lanczos3(float x) {
  if (x == 0.0f)
    return 1.0f;
  if (x <= -kSupport || x >= kSupport)
    return 0.0f;
  const float px = 3.14159265f * x;
  return 3.0f * sin_pi(x) * sin_pi(x / 3.0f) / (px * px);
}

// Source pixels and weights for each output pixel, along one axis.
Status Resampler::plan(int source, int target, Buffer<Span> &spans, Buffer<int16_t> &weights) const {
  const float ratio = float(source) / float(target), scale = ratio > 1.0f ? ratio : 1.0f, support = kSupport * scale;
  const size_t most = size_t(std::ceil(2 * support)) + 2;
  if (!spans.resize(target) || !weights.resize(most * target))
    return Status::OutOfMemory;
  uint32_t used = 0;
  for (int i = 0; i < target; i++) {
    const float center = (i + 0.5f) * ratio;
    int first = int(std::floor(center - support)), last = int(std::ceil(center + support));
    first = first < 0 ? 0 : (first > source - 1 ? source - 1 : first);
    last = last < first + 1 ? first + 1 : (last > source ? source : last);
    spans[i] = {first, last, used};
    float sum = 0;
    for (int k = first; k < last; k++)
      sum += lanczos3((k + 0.5f - center) / scale);
    int left = 1 << kWeightBits, largest = 0;
    int16_t *out = weights.data() + used;
    for (int k = first; k < last; k++) {
      const int weight = int(std::floor(lanczos3((k + 0.5f - center) / scale) / sum * (1 << kWeightBits) + 0.5f));
      out[k - first] = int16_t(weight);
      left -= weight;
      if (weight > out[largest])
        largest = k - first;
    }
    out[largest] = int16_t(out[largest] + left); // rounding must not change the brightness
    used += last - first;
  }
  return Status::Ok;
}

Status Resampler::begin(Size source, Rect crop, Size target, Sink sink, void *context) {
  if (crop.empty() || target.w <= 0 || target.h <= 0 || !sink || crop.x < 0 || crop.y < 0 || crop.x + crop.w > source.w ||
      crop.y + crop.h > source.h)
    return Status::BadArgument;
  crop_ = crop;
  target_ = target;
  sink_ = sink;
  context_ = context;
  source_y_ = next_ = open_ = 0;
  copy_ = crop.w == target.w && crop.h == target.h;
  if (copy_)
    return Status::Ok;

  if (plan(crop.w, target.w, columns_, column_weights_) != Status::Ok || plan(crop.h, target.h, lines_, line_weights_) != Status::Ok)
    return Status::OutOfMemory;
  enlarging_ = target.h > crop.h;
  // Enlarging: the source rows of one output row are kept. Shrinking: several output rows are open at the same time.
  kept_rows_ = enlarging_ ? 1 : kBatch;
  open_rows_ = 1;
  for (int y = 0, open = 0; y < target.h; y++) {
    while (open < target.h && lines_[open].first < lines_[y].last + kBatch)
      open++;
    if (enlarging_)
      kept_rows_ = lines_[y].last - lines_[y].first > kept_rows_ ? lines_[y].last - lines_[y].first : kept_rows_;
    else
      open_rows_ = open - y > open_rows_ ? open - y : open_rows_;
  }
  const size_t length = size_t(target.w) * 3;
  return kept_.resize(kept_rows_ * length) && sums_.resize(open_rows_ * length) && out_.resize(length) ? Status::Ok
                                                                                                       : Status::OutOfMemory;
}

void Resampler::squeeze(const uint8_t *rgb, int16_t *out) const {
  constexpr int shift = kWeightBits - kKeptBits, half = 1 << (shift - 1);
  const Span *span = columns_.data();
  for (int x = 0; x < target_.w; x++, span++, out += 3) {
    const int16_t *weight = column_weights_.data() + span->weights;
    const uint8_t *in = rgb + size_t(span->first) * 3, *const end = rgb + size_t(span->last) * 3;
    int32_t r = half, g = half, b = half;
    for (; in != end; in += 3) {
      const int32_t w = *weight++;
      r += in[0] * w;
      g += in[1] * w;
      b += in[2] * w;
    }
    out[0] = int16_t(r >> shift);
    out[1] = int16_t(g >> shift);
    out[2] = int16_t(b >> shift);
  }
}

void Resampler::emit(int y, const int32_t *row) {
  constexpr int shift = kWeightBits + kKeptBits, half = 1 << (shift - 1);
  for (int i = 0; i < target_.w * 3; i++) {
    const int32_t v = (row[i] + half) >> shift;
    out_[i] = uint8_t(v < 0 ? 0 : (v > 255 ? 255 : v));
  }
  sink_(context_, y, out_.data());
}

void Resampler::enlarge(int y) {
  const size_t length = size_t(target_.w) * 3;
  for (; next_ < target_.h && lines_[next_].last <= y + 1; next_++) {
    const Span &span = lines_[next_];
    const int16_t *weight = line_weights_.data() + span.weights;
    int32_t *sum = sums_.data();
    std::memset(sum, 0, length * sizeof(int32_t));
    for (int i = span.first; i < span.last; i++) {
      const int16_t *in = kept(i);
      const int32_t w = *weight++;
      for (size_t k = 0; k < length; k++)
        sum[k] += in[k] * w;
    }
    emit(next_, sum);
  }
}

void Resampler::shrink() {
  const int last = source_y_ - crop_.y, first = (last - 1) / kBatch * kBatch; // rows from first to last are pending
  const size_t length = size_t(target_.w) * 3;
  for (; open_ < target_.h && lines_[open_].first < last; open_++)
    std::memset(open_row(open_), 0, length * sizeof(int32_t));
  const int16_t *in[kBatch];
  for (int i = 0; i < kBatch; i++)
    in[i] = kept(first + i);
  for (int y = next_; y < open_; y++) {
    const Span &span = lines_[y];
    int32_t w[kBatch] = {};
    for (int i = 0; i < kBatch; i++)
      if (first + i >= span.first && first + i < span.last && first + i < last)
        w[i] = line_weights_[span.weights + first + i - span.first];
    int32_t *sum = open_row(y);
    for (size_t k = 0; k < length; k++)
      sum[k] += in[0][k] * w[0] + in[1][k] * w[1] + in[2][k] * w[2] + in[3][k] * w[3];
  }
  for (; next_ < open_ && lines_[next_].last <= last; next_++)
    emit(next_, open_row(next_));
}

void Resampler::push(const uint8_t *rgb) {
  const int y = source_y_++ - crop_.y;
  if (y < 0 || y >= crop_.h)
    return;
  rgb += size_t(crop_.x) * 3;
  if (copy_) {
    sink_(context_, y, rgb);
    return;
  }
  squeeze(rgb, kept(y));
  if (enlarging_)
    enlarge(y);
  else if (y % kBatch == kBatch - 1 || y == crop_.h - 1)
    shrink();
}

} // namespace pf
