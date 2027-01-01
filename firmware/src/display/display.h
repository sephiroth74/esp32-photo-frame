// The e-paper display. There is one .cpp file per panel, and the file in boards/ chooses it.
#pragma once
#include "photoframe/frame.h"

namespace display {

struct Times {
  uint32_t start = 0, send = 0, refresh = 0, stop = 0; // milliseconds
};

// Shows a frame made for the panel. It powers the display on and then off again: the image stays without power.
// It takes as long as the refresh. False if the display does not respond.
bool show(const pf::Frame &frame, Times *times = nullptr);

// To be called when the board starts: the LED can switch on the same power, and the display must stay still.
void hold();

} // namespace display
