// The weather for the bar with the day, from Open-Meteo. The forecast of a whole week stays in the internal memory: on battery one
// request a day is enough, and a few days without internet do not matter.
//
// For the main task, except find().
#pragma once
#include "photoframe/drive.h"
#include "photoframe/settings.h"

namespace weather {

pf::Weather today(const pf::Settings &settings); // from memory. Unknown if there is no forecast, or the day is not known
// Whether the bar needs a forecast, and the last one is older than this or of another city. Not for an hour after it did not
// arrive.
bool due(const pf::Settings &settings, uint32_t seconds);
bool fetch(const pf::City &city); // the home WiFi must be on. It may take ten seconds
void forget();

// The cities with that name, for the page: see write_cities(). From any task with a stack of 16 KB.
pf::DriveAnswer find(const char *name, const char *language, pf::Buffer<char> &json);

} // namespace weather
