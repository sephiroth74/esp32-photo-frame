// The e-paper display. There is one .cpp file per panel, and the file in boards/ chooses it.
#pragma once
#include "photoframe/frame.h"

namespace display {

struct Times {
  uint32_t start = 0, send = 0, refresh = 0, stop = 0; // milliseconds
};

// Powers the display on, sends a frame made for the panel and starts the refresh, which takes half a minute. Meanwhile the
// frame can be used for something else: the panel has its own copy. False if the display does not respond.
// At the end the display powers itself off, whatever the board is doing in the meantime: the image stays.
bool begin(const pf::Frame &frame);
bool refreshing(); // until it is off
// Waits for the end. False if nothing was drawn.
bool finish();

// Everything in one go.
bool show(const pf::Frame &frame, Times *times = nullptr);

// To be called when the board starts: the LED can switch on the same power, and the display must stay still.
void hold();

} // namespace display
