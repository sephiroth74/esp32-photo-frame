// Date and time. They go on during sleep, and are lost with RST or without power: then they come from the internet or from
// the phone.
#pragma once
#include "photoframe/screens.h"

namespace board_clock {

void start(const char *time_zone); // also when it changes
bool known();
bool stale(); // unknown, or not corrected for a day: during sleep the clock drifts by some minutes
void set(int64_t unix_time);
void ask_internet();
void doubt(); // as if the last correction were an old one // the home WiFi must be on; the answer arrives by itself

int minute_of_day(uint32_t from_now_s = 0); // -1 = unknown
void tell(pf::StatusBar &status);

} // namespace board_clock
