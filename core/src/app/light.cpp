#include "photoframe/light.h"

namespace pf {

// Low on purpose: the LED is seen from close by, often in the evening.
static constexpr uint8_t kFull = 40, kDim = 3;
static constexpr Rgb kBlue = {0, 0, kFull}, kRed = {kFull, 0, 0}, kWhite = {kFull / 2, kFull / 2, kFull / 2};
static constexpr uint32_t kBlinkMs = 250, kPulseMs = 2000, kOkMs = 500, kFailureMs = 200;
static constexpr int kFailureFlashes = 3;

void Light::signal(Signal signal, uint32_t now_ms) {
  signal_ = signal;
  since_ = now_ms;
}

Rgb Light::color(Led button, uint32_t now_ms) {
  switch (button) {
  case Led::White: return kWhite;
  case Led::Blue: return kBlue;
  case Led::RedBlink: return now_ms / kBlinkMs % 2 ? Rgb{} : kRed;
  case Led::Red: return kRed;
  case Led::Off: break;
  }
  const uint32_t elapsed = now_ms - since_;
  switch (signal_) {
  case Signal::Working: {
    // Up and down, slower at the bottom: to the eye, a straight line would look like a flash.
    const uint32_t phase = elapsed % kPulseMs, half = kPulseMs / 2, up = phase < half ? phase : kPulseMs - phase;
    return {0, 0, uint8_t(kDim + (kFull - kDim) * up / half * up / half)};
  }
  case Signal::Ok:
    if (elapsed < kOkMs)
      return kBlue;
    break;
  case Signal::Failure:
    if (elapsed < kFailureMs * 2 * kFailureFlashes)
      return elapsed / kFailureMs % 2 ? Rgb{} : kRed;
    break;
  case Signal::None: break;
  }
  signal_ = Signal::None;
  return {};
}

} // namespace pf
