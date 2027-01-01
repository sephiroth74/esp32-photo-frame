// What the LED shows: the button while it is held, then the answers of the frame. Described in docs/DEVICE_UX.md.
#pragma once
#include "photoframe/flow.h"

namespace pf {

enum class Signal : uint8_t {
  None,
  Working, // pulses until the next signal: the display is about to change
  Ok,      // a blue flash
  Failure, // three red flashes
};

struct Rgb {
  uint8_t r = 0, g = 0, b = 0;
  bool operator==(const Rgb &o) const { return r == o.r && g == o.g && b == o.b; }
};

class Light {
public:
  void signal(Signal signal, uint32_t now_ms);
  // The button comes first: whoever holds it needs to know when to let go.
  Rgb color(Led button, uint32_t now_ms);
  bool active() const { return signal_ != Signal::None; } // false when the flashes are over

private:
  Signal signal_ = Signal::None;
  uint32_t since_ = 0;
};

} // namespace pf
