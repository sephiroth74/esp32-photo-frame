#include "photoframe/resample.h"
#include <cmath>
#include <cstring>

namespace pf {

static constexpr float kSupport = 3.0f;

// sin(pi x) con un polinomio in doppia precisione: stesso risultato su Mac, browser e board,
// cosa che le librerie matematiche non garantiscono.
static double sin_pi(double x) {
  const double n = std::floor(x + 0.5);
  const double t = (x - n) * 3.14159265358979323846, t2 = t * t;
  double term = t, sum = t;
  for (int k = 1; k <= 8; k++) {
    term *= -t2 / double(2 * k * (2 * k + 1));
    sum += term;
  }
  return (long(n) & 1) ? -sum : sum;
}

static float lanczos3(float v) {
  const double x = v;
  if (x == 0.0)
    return 1.0f;
  if (x <= -3.0 || x >= 3.0)
    return 0.0f;
  const double px = 3.14159265358979323846 * x;
  return float(3.0 * sin_pi(x) * sin_pi(x / 3.0) / (px * px));
}

// Finestra di campionamento attorno al punto di uscita i, con gli estremi limitati all'immagine.
static void span_for(int i, int source, int target, int &first, int &last, float &center, float &scale) {
  const float ratio = float(source) / float(target);
  scale = ratio > 1.0f ? ratio : 1.0f;
  const float support = kSupport * scale;
  center = (i + 0.5f) * ratio;
  first = int(std::floor(center - support));
  first = first < 0 ? 0 : (first > source - 1 ? source - 1 : first);
  last = int(std::ceil(center + support));
  last = last < first + 1 ? first + 1 : (last > source ? source : last);
  center -= 0.5f;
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

  enlarging_ = target.h > crop.h;
  const float ratio_x = float(crop.w) / target.w;
  const size_t max_taps = size_t(std::ceil(2 * kSupport * (ratio_x > 1 ? ratio_x : 1.0f))) + 2;
  if (!spans_.resize(target.w) || !weights_.resize(max_taps * target.w) || !windows_.resize(target.h) ||
      !line_.resize(size_t(target.w) * 3) || !out_.resize(size_t(target.w) * 3))
    return Status::OutOfMemory;

  uint32_t used = 0;
  for (int x = 0; x < target.w; x++) {
    int first, last;
    float center, scale, sum = 0;
    span_for(x, crop.w, target.w, first, last, center, scale);
    spans_[x] = {first, last - first, used};
    for (int i = first; i < last; i++)
      sum += weights_[used + i - first] = lanczos3((i - center) / scale);
    for (int i = first; i < last; i++)
      weights_[used++] /= sum;
  }
  for (int y = 0; y < target.h; y++) {
    Window &w = windows_[y];
    float sum = 0;
    span_for(y, crop.h, target.h, w.first, w.last, w.center, w.scale);
    for (int i = w.first; i < w.last; i++)
      sum += lanczos3((i - w.center) / w.scale);
    w.inverse_sum = 1.0f / sum;
  }

  // Righe da tenere insieme, circa 8 in entrambi i casi: ingrandendo quelle sorgente di una finestra,
  // riducendo quelle di uscita aperte nello stesso momento.
  slots_ = 1;
  for (int y = 0, open = 0; y < target.h; y++) {
    while (open < target.h && windows_[open].first < windows_[y].last)
      open++;
    const int need = enlarging_ ? windows_[y].last - windows_[y].first : open - y;
    slots_ = need > slots_ ? need : slots_;
  }
  return rows_.resize(size_t(slots_) * target.w * 3) ? Status::Ok : Status::OutOfMemory;
}

void Resampler::squeeze(const uint8_t *rgb, float *out) const {
  for (int x = 0; x < target_.w; x++, out += 3) {
    const Span &span = spans_[x];
    const float *weight = weights_.data() + span.weights;
    const uint8_t *in = rgb + size_t(span.first) * 3;
    float r = 0, g = 0, b = 0;
    for (int i = 0; i < span.count; i++, in += 3) {
      r += in[0] * weight[i];
      g += in[1] * weight[i];
      b += in[2] * weight[i];
    }
    out[0] = r;
    out[1] = g;
    out[2] = b;
  }
}

void Resampler::emit(int y, const float *row, float scale) {
  for (int i = 0; i < target_.w * 3; i++) {
    const float v = row[i] * scale;
    out_[i] = v <= 0.0f ? 0 : (v >= 255.0f ? 255 : uint8_t(v + 0.5f));
  }
  sink_(context_, y, out_.data());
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

  const size_t length = size_t(target_.w) * 3;
  if (enlarging_) {
    squeeze(rgb, slot(y));
    while (next_ < target_.h && windows_[next_].last <= y + 1) {
      const Window &w = windows_[next_];
      std::memset(line_.data(), 0, length * sizeof(float));
      for (int i = w.first; i < w.last; i++) {
        const float weight = lanczos3((i - w.center) / w.scale);
        const float *in = slot(i);
        for (size_t k = 0; k < length; k++)
          line_[k] += in[k] * weight;
      }
      emit(next_++, line_.data(), w.inverse_sum);
    }
    return;
  }

  squeeze(rgb, line_.data());
  while (open_ < target_.h && windows_[open_].first <= y)
    std::memset(slot(open_++), 0, length * sizeof(float));
  for (int i = next_; i < open_; i++) {
    const Window &w = windows_[i];
    if (y >= w.last)
      continue;
    const float weight = lanczos3((y - w.center) / w.scale);
    float *out = slot(i);
    for (size_t k = 0; k < length; k++)
      out[k] += line_[k] * weight;
  }
  while (next_ < open_ && windows_[next_].last <= y + 1) {
    emit(next_, slot(next_), windows_[next_].inverse_sum);
    next_++;
  }
}

} // namespace pf
