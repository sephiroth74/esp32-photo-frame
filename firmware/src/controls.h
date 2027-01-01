// The NEXT button and the LED. They work on their own, also while a photo is being converted or the display refreshes.
#pragma once
#include "photoframe/light.h"

namespace controls {

// light: false = the LED stays off, as chosen in the settings. Gestures work all the same.
void start(bool light);
void use_light(bool light);

void signal(pf::Signal signal);

// The next gesture, if there is one. Gesture::None means that the button was released without a gesture: too short, or cancelled.
bool next(pf::Gesture &gesture);

} // namespace controls
