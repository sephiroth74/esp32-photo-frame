// The charge of the battery, if the board has a sensor.
#pragma once
#include "photoframe/flow.h"

namespace battery {

// It takes a few milliseconds. percent is -1 without a sensor, or if it does not respond.
pf::Charge read();

} // namespace battery
