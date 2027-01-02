// Where the photos are: on the SD card or in the memory of the frame. From start() to stop() the other tasks wait.
#pragma once
#include "photoframe/library.h"
#include "photoframe/settings.h"
#include "storage/card.h"

namespace store {

// As card::start(). The memory of the frame is always there: if it is not Ready, it is faulty. If this task was using the
// other one, it leaves it. Photos of Google Drive are kept on the card, or without a card in the memory of the frame.
card::State start(pf::Source source, uint32_t longest_ms = UINT32_MAX);
void stop();   // nothing happens if this task is not using it
bool wanted(); // another task is waiting: who can continue later should give it up

// The next three are for when it is Ready. For the other sources the answer is always the same.
const char *folder(pf::Source source);
bool on_card(pf::Source source);
// The photos that settings choose. settings must stay where it is as long as the library is used.
pf::Library library(const pf::Settings &settings, pf::Library::Convert convert);

// Whether a new photo can be added. For the card, only who writes it can say.
bool fits(pf::Source source, size_t bytes);

// Photos of Google Drive are deleted, with what was made from them. everywhere: otherwise only from the memory of the frame.
void erase_drive(bool everywhere);

} // namespace store
