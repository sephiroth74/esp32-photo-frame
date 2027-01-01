// The memory of the board: settings and photos sent from the phone. Files appear in the folder kFolder.
#pragma once

namespace internal {

constexpr char kFolder[] = "/internal";
constexpr char kSettings[] = "/internal/settings.json";
constexpr char kState[] = "/internal/state.bin";
constexpr char kPhoto[] = "/internal/photo.pfr1"; // the one on the display, to draw it again without the card
constexpr char kPhotoTemporary[] = "/internal/photo.tmp";

// The first time it is formatted. false if it is faulty: everything works with the default settings.
bool start();

// Kilobytes. Takes some milliseconds.
void usage(unsigned &used, unsigned &total);

// Full reset: nothing is left.
bool erase();

} // namespace internal
