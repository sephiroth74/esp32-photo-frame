// The NEXT button and the LED. They work on their own, also while a photo is being converted or the display refreshes.
#pragma once
#include "photoframe/light.h"

namespace controls {

enum class Held : uint8_t {
  No,
  Woke,  // a press woke the board up: it counts even if the button has been released in the meantime
  Stuck, // it has been down for a long time: ignored until it is released
};

// light: false = the LED stays off, as chosen in the settings. Gestures work all the same.
void start(bool light, Held held = Held::No);
void use_light(bool light);

// After a short press, and after the request of a full reset, the LED starts with Signal::Working by itself: whoever reads
// the gesture has to send the next signal.
void signal(pf::Signal signal);

// The next gesture, if there is one. Gesture::None means that the button was released without a gesture: too short, or cancelled.
bool next(pf::Gesture &gesture);

// Nobody is pressing, and the LED has nothing more to say. A stuck button does not count.
bool idle();
// Before sleeping. True if the button is stuck: it must not wake the board up.
bool stop();

} // namespace controls
