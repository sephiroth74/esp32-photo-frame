// Commands sent over the serial port, to try the board without touching it.
#pragma once
#include <cstdint>

namespace console {

// The next line received, or nullptr. It is valid until the next call.
char *line();

// As if the button were held for so many milliseconds. Returns at once.
void press(uint32_t ms);

} // namespace console
