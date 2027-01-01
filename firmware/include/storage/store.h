// Where the photos are: on the SD card or in the memory of the frame. From start() to stop() the other tasks wait.
#pragma once
#include "photoframe/settings.h"
#include "storage/card.h"

namespace store {

const char *folder(pf::Source source);

// As card::start(). The memory of the frame is always there: if it is not Ready, it is faulty. If this task was using the
// other one, it leaves it.
card::State start(pf::Source source, uint32_t longest_ms = UINT32_MAX);
void stop();   // nothing happens if this task is not using it
bool wanted(); // another task is waiting: who can continue later should give it up

// Whether a new photo can be added. For the card, only who writes it can say.
bool fits(pf::Source source, size_t bytes);

} // namespace store
