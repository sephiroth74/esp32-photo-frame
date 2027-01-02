// The memory of the board: settings and photos sent from the phone. Files appear in the folder kFolder.
#pragma once
#include "photoframe/pfr.h"

namespace internal {

constexpr char kFolder[] = "/internal";
constexpr char kSettings[] = "/internal/settings.json";
constexpr char kState[] = "/internal/state.bin";
constexpr char kWeather[] = "/internal/weather.bin";
constexpr char kPhotos[] = "/internal/photos"; // those sent from the phone: to be used through storage/store.h

// The first time it is formatted. false if it is faulty: everything works with the default settings.
bool start();

bool start_photos(); // the same, and the folder kPhotos is there

// Kilobytes. Takes some milliseconds.
void usage(unsigned &used, unsigned &total);
// Bytes that photos can still take: what the frame needs for itself is left free. The same.
size_t room();

// The picture on the display, without texts, to draw it again without the card and to show it on the phone. look: the settings
// it was made with, see look_of(); when reading, 0 = any. These functions can be called from any task.
bool save_photo(const pf::Frame &frame, uint8_t rotation, uint32_t look);
bool read_photo(const pf::Panel &panel, uint32_t look, pf::Frame &frame);
bool read_photo(pf::Buffer<uint8_t> &file);
// Changes with the picture. 0 = there is none.
void forget_look(); // the copy is still good to see, but the photo must be converted again
uint32_t photo_tag(uint32_t &look);

// Full reset: nothing is left.
bool erase();

} // namespace internal
