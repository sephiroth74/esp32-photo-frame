// The photos of Google Drive, downloaded before their turn: see photoframe/drive_photos.h. Only for the main task.
#pragma once
#include "photoframe/drive_photos.h"
#include "photoframe/settings.h"

namespace supply {

// What is there, without asking Google. false if neither the card nor the memory of the frame can be used.
bool look(const pf::Settings &settings, const pf::DrivePhotos::Turn &turn, int ahead, pf::DrivePhotos::Stock &stock, bool count = false);
// Needs the home WiFi. again: also the list. go_on: called between one thing and the next; if it returns false the rest is left for
// another time.
pf::DrivePhotos::Outcome fetch(const pf::Settings &settings, const pf::DrivePhotos::Turn &turn, int ahead, bool again, bool (*go_on)());

} // namespace supply
